using Kf2.SaveStates;
using System.Reflection;
using RecompOne.Runtime.Context;
using RecompOne.Runtime.Events;
using RecompOne.Runtime.Memory;
using RecompOne.Runtime.Modding;
using KingsField2 = Recompiled.KingsField2_game;

namespace Kf2;

/// <summary>
/// Gold in reach goes into the purse without pressing Cross for it, with the pickup's
/// own "N GOLD" message and whichever way the player faces. Holyland's *Auto-loot gold
/// drops*, made for this game: Holyland's gold falls from enemies, and none does here;
/// it lies in chests, or loose. A chest is still opened by hand, and its gold is then
/// taken without a second press.
///
/// Cross reaches an object through <c>func_800489FC</c> (the decomp's
/// <c>event_world_dispatch_interaction</c>): from the player's position
/// (<c>0x801994EC</c>) plus 500 on y, <c>func_80036EC8(first, probe, 800, 2500, yaw,
/// 512)</c> returns the next object in reach and in front, and an object whose
/// template's operation is item pickup goes to <c>func_8004831C(obj)</c>. For gold
/// (template kind <c>0x20</c>) that queues message 0x15, adds <c>obj+0x3A</c> to the
/// purse and clears the object; nothing modal. This runs the same two routines from a
/// post on main-loop stage 3 (the player's, where Cross is read) once a tick, with
/// the angle's tolerance a half turn.
///
/// A closed chest disarms its gold (<c>obj+0x38</c>) and the opening lid arms it, but
/// for the first tick of an area the gold is armed and the chest has not run yet, so
/// the chest that links to it is asked as well (<see cref="Contained"/>). See "Gold is
/// picked up without a press" in docs/PATCHES_AND_MODS.md.
/// </summary>
public static class GoldLoot
{
    public const string OnKey = "kf2.goldloot";

    const uint PlayerStage = 0x8002A550;        // main-loop stage 3

    // map_objects_slots (decomp: include/kf/game/map_object.h).
    const uint Templates = 0x80175914;          // 24 bytes each
    const uint TemplateStride = 0x18, OperationOff = 0, KindOff = 1;
    const uint Objects = Templates + 0x1E00;    // 0x44 bytes each
    const uint ObjectStride = 0x44;
    const uint IdOff = 0x06, PosOff = 0x14, ArmedOff = 0x38, AmountOff = 0x3A;
    const byte KindGold = 0x20, OpItemPickup = 0x40, Armed = 0xFF;
    const ushort NoObject = 0xFF;

    // A container: its state at obj+0x38 (0xFE once opened), the object inside at +0x3A.
    const uint LinkOff = 0x3A;
    const byte ContainerOpened = 0xFE;
    const byte OpAnimatedChest = 5, OpHingedChest = 8, OpSlidingChest = 22;
    const byte OpItemContainer = 9, OpHiddenItemContainer = 21;
    const int ObjectCount = 396, TemplateCount = 320;

    // cur_avatar_status (0x80199414).
    const uint Gold = 0x80199440;               // u32, the purse
    const uint MaxHp = 0x80199426;              // u16, 0 with no character
    const uint Reaction = 0x801994E1;           // u8, death_state
    const byte ReactionFollow = 1, ReactionDeath = 0x11;
    const uint Camera = 0x801994EC;             // VECTOR, the player's position
    const uint Yaw = 0x8019950E;                // s16, camera_rotation_target's yaw
    const uint Area = 0x8017E060;               // u8

    // The reach Cross takes an object from: event_world_dispatch_interaction's.
    const int ProbeDrop = 500, Reach = 800, ReachHeight = 2500, AnyFacing = 0x800;

    public static bool Enabled { get; set; }

    /// <summary>Piles picked up since boot, and the gold they gave, for the probe.</summary>
    public static long Looted { get; private set; }
    public static long GoldGiven { get; private set; }

    static bool _fromEnv, _probe, _queued, _hooked;
    [Remembered] static readonly uint[] _piles = new uint[ObjectCount];
    [Remembered] static long _lastFrame = -1;

    static readonly ModInfo _self = new()
    {
        Id = OnKey,
        Name = "Gold auto-pickup",
        Version = "1.0",
        Description = "Gold in reach is picked up without a press.",
    };

    public static void Configure(string? env, string? probe)
    {
        _probe = probe == "1";
        if (string.IsNullOrWhiteSpace(env)) return;
        if (env is "0" or "1")
        {
            Enabled = env == "1";
            _fromEnv = true;
        }
        else Console.WriteLine($"[KF2] gold pickup: KF2_GOLDLOOT is 0 or 1, not '{env}'; ignored");
    }

    public static void Install()
    {
        Event.AddListener<RuntimeReadyEvent>(_ =>
        {
            if (!_fromEnv) Enabled = RecompOne.Runtime.Runtime.View.GetBool(OnKey, Enabled);
        });
        HookAttach.OnOverlayLoad("gold pickup", Attach);
    }

    static bool Attach()
    {
        SymbolRegistry.Build();
        var stage = SymbolRegistry.Resolve("game", null, PlayerStage);
        if (stage == null) return false;
        // Queued once: Installed() is true for a function any patch has hooked
        // (FramePacing gates stage 3), so it cannot say whether this one is on it.
        if (!_queued)
        {
            _queued = true;
            HookManager.AddPost(_self, stage,
                typeof(GoldLoot).GetMethod(nameof(AfterPlayerStage), BindingFlags.Public | BindingFlags.Static)!);
        }
        HookManager.Commit();
        _hooked = HookAttach.Installed(stage);
        Console.WriteLine($"[KF2] gold pickup: {(_hooked ? Enabled ? "on" : "off" : "not hooked")}");
        return _hooked;
    }

    /// <summary>End of main-loop stage 3, once a tick: every armed gold pile in reach
    /// to the pickup, as Cross would hand it, but in any direction.</summary>
    public static void AfterPlayerStage(CpuContext c, IMemory m)
    {
        if (!FramePacing.FirstWalkOfTick(ref _lastFrame) || m is not PSMemory mem) return;
        if (m.ReadU16(MaxHp) == 0) return;
        if (_probe) WatchPiles(m);
        if (!Enabled) return;
        byte reaction = m.ReadU8(Reaction);
        if (reaction is ReactionFollow or ReactionDeath) return;

        var saved = c.Snapshot();
        try
        {
            // The probe VECTOR sits below the stack the stage returned on, and the
            // calls' frame (with the two stack arguments at +0x10, +0x14) below it.
            uint probe = (c.SP - 0x20) & ~7u;
            c.SP = probe - 0x40;
            m.WriteU32(probe, m.ReadU32(Camera));
            m.WriteU32(probe + 4, (uint)((int)m.ReadU32(Camera + 4) + ProbeDrop));
            m.WriteU32(probe + 8, m.ReadU32(Camera + 8));
            m.WriteU32(probe + 12, 0);
            int yaw = (short)m.ReadU16(Yaw);

            int first = 0;
            while (first < ObjectCount)
            {
                c.A0 = (uint)first;
                c.A1 = probe;
                c.A2 = Reach;
                c.A3 = ReachHeight;
                m.WriteU32(c.SP + 0x10, (uint)yaw);
                m.WriteU32(c.SP + 0x14, AnyFacing);
                KingsField2.func_80036EC8(c, mem);
                int index = (int)c.V0;
                if (index < 0 || index >= ObjectCount) break;
                TryPickUp(c, mem, Objects + (uint)index * ObjectStride);
                first = index + 1;
            }
        }
        finally { c.Restore(saved); }
    }

    static void TryPickUp(CpuContext c, PSMemory mem, uint obj)
    {
        ushort id = mem.ReadU16(obj + IdOff);
        if (id == NoObject) return;
        uint template = Templates + id * TemplateStride;
        if (mem.ReadU8(template + KindOff) != KindGold) return;
        if (mem.ReadU8(template + OperationOff) != OpItemPickup) return;
        if (mem.ReadU8(obj + ArmedOff) != Armed || mem.ReadU8(obj) == 0) return;
        if (Contained(mem, (obj - Objects) / ObjectStride)) return;

        uint before = mem.ReadU32(Gold);
        ushort amount = mem.ReadU16(obj + AmountOff);
        uint sp = c.SP;
        c.A0 = obj;
        KingsField2.func_8004831C(c, mem);
        c.SP = sp;
        uint after = mem.ReadU32(Gold);
        if (mem.ReadU16(obj + IdOff) == NoObject)
        {
            Looted++;
            GoldGiven += after - before;
        }
        if (_probe)
            Console.WriteLine($"[KF2] gold pickup: object {(obj - Objects) / ObjectStride} ({amount} gold), purse {before} -> {after}");
    }

    /// <summary>Is this object inside something the player has not opened? An item
    /// container hands its content over itself, so what it holds is never taken here.</summary>
    static bool Contained(IMemory m, uint index)
    {
        for (int i = 0; i < ObjectCount; i++)
        {
            uint box = Objects + (uint)i * ObjectStride;
            ushort id = m.ReadU16(box + IdOff);
            if (id == NoObject || id >= TemplateCount || m.ReadU16(box + LinkOff) != index) continue;
            switch (m.ReadU8(Templates + id * TemplateStride + OperationOff))
            {
                case OpAnimatedChest or OpHingedChest or OpSlidingChest:
                    if (m.ReadU8(box + ArmedOff) != ContainerOpened) return true;
                    break;
                case OpItemContainer or OpHiddenItemContainer:
                    return true;
            }
        }
        return false;
    }

    /// <summary>Probe only: what links to an object, and where it stands.</summary>
    static string Links(IMemory m, int index)
    {
        for (int i = 0; i < ObjectCount; i++)
        {
            uint box = Objects + (uint)i * ObjectStride;
            ushort id = m.ReadU16(box + IdOff);
            if (id == NoObject || id >= TemplateCount || m.ReadU16(box + LinkOff) != index) continue;
            byte op = m.ReadU8(Templates + id * TemplateStride + OperationOff);
            if (op is not (OpAnimatedChest or OpHingedChest or OpSlidingChest or OpItemContainer or OpHiddenItemContainer)) continue;
            return $"box {i} op {op} state 0x{m.ReadU8(box + ArmedOff):X2} yaw {m.ReadU16(box + 0x26)} at " +
                   $"{(int)m.ReadU32(box + PosOff)} {(int)m.ReadU32(box + PosOff + 4)} {(int)m.ReadU32(box + PosOff + 8)}";
        }
        return "loose";
    }

    /// <summary>Probe only: a line for each gold pile whenever its state changes, as
    /// when a save is restored, a chest hides or shows its gold, or a pile is taken.</summary>
    static void WatchPiles(IMemory m)
    {
        for (int i = 0; i < ObjectCount; i++)
        {
            uint obj = Objects + (uint)i * ObjectStride;
            ushort id = m.ReadU16(obj + IdOff);
            uint template = Templates + id * TemplateStride;
            bool gold = id != NoObject && id < TemplateCount && m.ReadU8(template + KindOff) == KindGold;
            uint state = gold ? 0x10000u | (uint)m.ReadU8(obj + ArmedOff) << 8 | m.ReadU8(obj) : 0;
            if (state == _piles[i]) continue;
            _piles[i] = state;
            if (!gold)
            {
                Console.WriteLine($"[KF2] gold pickup: area {m.ReadU8(Area)} pile {i}: gone, purse {m.ReadU32(Gold)}");
                continue;
            }
            Console.WriteLine($"[KF2] gold pickup: area {m.ReadU8(Area)} pile {i}: {m.ReadU16(obj + AmountOff)} gold at " +
                              $"{(int)m.ReadU32(obj + PosOff)} {(int)m.ReadU32(obj + PosOff + 4)} {(int)m.ReadU32(obj + PosOff + 8)}, " +
                              $"armed 0x{m.ReadU8(obj + ArmedOff):X2}, layer {m.ReadU8(obj)}, {(Contained(m, (uint)i) ? "closed" : "takeable")}, {Links(m, i)}");
        }
    }
}
