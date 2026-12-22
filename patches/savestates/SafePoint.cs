using System.Reflection;
using RecompOne.Runtime.Context;
using RecompOne.Runtime.Events;
using RecompOne.Runtime.Memory;
using RecompOne.Runtime.Modding;

namespace Kf2.SaveStates;

/// <summary>
/// The one place in the game a state can be true: the top of <c>func_8001369C</c>'s loop
/// (<c>0x80013918</c>), as it calls stage 1. The recompiled functions are C# calls with
/// the game's registers in <see cref="CpuContext"/> and its locals in guest memory, so a
/// place in the code is all the host's stack holds; here that is always the same few
/// calls (the stub, the program, the loop), with nothing of a menu, a cutscene or a
/// disc wait above them. Before every other hook on stage 1, so what they do to the
/// frame is not in the state either.
/// </summary>
static class SafePoint
{
    const uint Stage1 = 0x8002C944;

    /// <summary>What <c>$ra</c> is when the loop makes the call; the setup before the
    /// loop makes another.</summary>
    const uint LoopReturn = 0x80013920;

    static readonly ModInfo _self = new()
    {
        Id = "kf2.states",
        Name = "Save states",
        Version = "1.0",
        Description = "Holds and puts back the whole machine at the top of the main loop.",
    };

    static Action<CpuContext, IMemory> _atLoopTop = (_, _) => { };
    static bool _queued;
    static long _lastMs;

    /// <summary>GAME.EXE's loop is running, under a menu or not; false at the title.</summary>
    public static bool InGame { get; private set; }

    /// <summary>The loop's top has been reached in the last quarter of a second: nothing
    /// is nested in it.</summary>
    public static bool Fresh => InGame && Environment.TickCount64 - _lastMs < 250;

    public static ModInfo Self => _self;

    public static void Install(Action<CpuContext, IMemory> atLoopTop)
    {
        _atLoopTop = atLoopTop;
        Event.AddListener<OverlayLoadedEvent>(e =>
        {
            if (e.Name is "open" or "game" or "end") InGame = false;
        });
        HookAttach.OnOverlayLoad("save states", Attach);
    }

    static bool Attach()
    {
        SymbolRegistry.Build();
        var target = SymbolRegistry.Resolve("game", null, Stage1);
        if (target == null) return false;
        _queued |= HookManager.AddPre(_self, target,
            typeof(SafePoint).GetMethod(nameof(BeforeStage1), BindingFlags.Public | BindingFlags.Static)!, int.MinValue);
        HookManager.Commit();
        return _queued && HookAttach.Installed(target);
    }

    public static void BeforeStage1(CpuContext c, IMemory m)
    {
        if (c.RA != LoopReturn) return;
        InGame = true;
        _lastMs = Environment.TickCount64;
        _atLoopTop(c, m);
    }
}
