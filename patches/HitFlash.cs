using Kf2.SaveStates;
using System.Diagnostics;
using RecompOne.Runtime;
using RecompOne.Runtime.Events;
using RecompOne.Runtime.Memory;

namespace Kf2;

/// <summary>
/// A creature that takes a hit flushes red for a moment, as King's Field III's do
/// (issue #74), the way Verdite1 does it (`port/ext/creature_feedback_rule.cpp` and
/// `render_draw_actor_as` in verdite1-decomp). No hooks of its own: <see cref="ModelWalk"/> calls <see cref="Scan"/>
/// as the walk begins and <see cref="Apply"/> once a creature's model is lit, so it
/// needs the C# object walk. The hit is read off the creature's HP (`u16` at
/// `rec+0x1A`, which `func_8003A9CC` lowers), so a blow, a spell and a trap all
/// count, and a heal does not. The flash is the GTE's light colour matrix blended
/// toward King's Field's damage red for that one submit, all of it at the blow and
/// none of it 300 ms on: the lit assembler and the GPU world's instances both read
/// the matrix as the model is drawn, so both paths show it. Timed on the
/// wall clock, so it lasts as long at any frame rate. See "Enemies flash when hit"
/// in docs/PATCHES_AND_MODS.md.
/// </summary>
public static class HitFlash
{
    public const string OnKey = "kf2.hitflash";

    /// <summary>How long a flash takes to fade out, in milliseconds: Verdite1's
    /// `hit_flash_vblanks`, 18 vblanks at 60 Hz.</summary>
    public const int FlashMs = 300;

    /// <summary>The colour matrix a flash starts at, row-major (rows R, G, B; a
    /// column per light; 4096 = 1.0): King's Field's `KF_GAME_COLOR_DAMAGE`, the
    /// matrix that game lights the world with when the player is hurt, which is
    /// what Verdite1 flushes a struck monster toward. King's Field II has no such
    /// matrix (its hurt is a screen wash), so the first game's is taken as it is.</summary>
    static readonly short[] DamageRed = { 3000, 1000, 4000, 200, 70, 400, 200, 70, 400 };

    // The creature table, as ModelWalk walks it.
    const uint Creatures = 0x8016C544, Stride = 0x7C;
    const int Count = 200;
    const uint LiveOff = 0x9, HpOff = 0x1A;

    public static bool Enabled { get; set; }

    /// <summary>Hits seen since boot, for the probe and the shell.</summary>
    public static long Hits { get; private set; }

    [Remembered] static readonly ushort[] _hp = new ushort[Count];
    [Remembered] static readonly bool[] _live = new bool[Count];
    [Remembered] static readonly long[] _hitAt = new long[Count];
    static bool _fromEnv, _probe;

    public static void Configure(string? env, string? probe)
    {
        _probe = probe == "1";
        if (string.IsNullOrWhiteSpace(env)) return;
        if (env is "0" or "1")
        {
            Enabled = env == "1";
            _fromEnv = true;
        }
        else Console.WriteLine($"[KF2] hit flash: KF2_HITFLASH is 0 or 1, not '{env}'; ignored");
    }

    public static void Install()
    {
        Event.AddListener<RuntimeReadyEvent>(_ =>
        {
            if (!_fromEnv) Enabled = RecompOne.Runtime.Runtime.View.GetBool(OnKey, Enabled);
            Console.WriteLine($"[KF2] hit flash: {(Enabled ? "on" : "off")}");
        });
        // An area's creatures reuse the table's records: forget the last area's.
        Event.AddListener<OverlayLoadedEvent>(_ => Array.Clear(_live));
    }

    /// <summary>Note each creature whose HP fell since the last walk. A record that
    /// has just come alive is only read, so a spawn does not flash.</summary>
    public static void Scan(PSMemory mem)
    {
        if (!Enabled) return;
        long now = Stopwatch.GetTimestamp();
        for (int i = 0; i < Count; i++)
        {
            uint rec = Creatures + (uint)i * Stride;
            bool live = mem.ReadU8(rec + LiveOff) == 1;
            ushort hp = mem.ReadU16(rec + HpOff);
            if (live && _live[i] && hp < _hp[i])
            {
                _hitAt[i] = now;
                Hits++;
                if (_probe) Console.WriteLine($"[KF2] hit flash: creature {i} hp {_hp[i]} -> {hp}");
            }
            _live[i] = live;
            _hp[i] = hp;
        }
    }

    /// <summary>Blend the GTE's light colour matrix toward <see cref="DamageRed"/> for
    /// a creature hit within the last <see cref="FlashMs"/>, linearly from all of it
    /// to none (Verdite1's `matrix_interpolate` by `red_q12`). Called with the
    /// model's light already set; the next model's light sets the matrix again.</summary>
    public static void Apply(uint record)
    {
        if (!Enabled || record < Creatures) return;
        uint index = (record - Creatures) / Stride;
        if (index >= Count || Creatures + index * Stride != record) return;

        long at = _hitAt[index];
        if (at == 0) return;
        double ms = Stopwatch.GetElapsedTime(at).TotalMilliseconds;
        if (ms >= FlashMs) return;

        int blend = (int)((1.0 - ms / FlashMs) * 4096);
        Span<short> lcm = stackalloc short[9];
        for (int e = 0; e < 9; e++) lcm[e] = (short)(Gte.ReadControl(16 + e / 2) >> ((e & 1) * 16));
        for (int e = 0; e < 9; e++) lcm[e] = (short)(lcm[e] + (((DamageRed[e] - lcm[e]) * blend) >> 12));
        for (int reg = 16; reg <= 19; reg++)
        {
            int e = (reg - 16) * 2;
            Gte.WriteControl(reg, (ushort)lcm[e] | ((uint)(ushort)lcm[e + 1] << 16));
        }
        Gte.WriteControl(20, (uint)(int)lcm[8]);
    }
}
