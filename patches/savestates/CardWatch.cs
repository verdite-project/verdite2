using System.Reflection;
using RecompOne.Runtime.Context;
using RecompOne.Runtime.Memory;
using RecompOne.Runtime.Modding;

namespace Kf2.SaveStates;

/// <summary>Knows when the game saves to or loads from the memory card, which makes that
/// the save a death goes back to in place of the last state.</summary>
static class CardWatch
{
    const uint CardLoad = 0x80023638, CardSave = 0x80023764;   // both return 0 when they worked

    static Action _used = () => { };
    static bool _queued;

    public static void Install(Action used)
    {
        _used = used;
        HookAttach.OnOverlayLoad("save states' card watch", Attach);
    }

    static bool Attach()
    {
        SymbolRegistry.Build();
        var load = SymbolRegistry.Resolve("game", null, CardLoad);
        var save = SymbolRegistry.Resolve("game", null, CardSave);
        if (load == null || save == null) return false;
        if (!_queued)
        {
            var after = typeof(CardWatch).GetMethod(nameof(AfterCard), BindingFlags.Public | BindingFlags.Static)!;
            _queued = HookManager.AddPost(SafePoint.Self, load, after) && HookManager.AddPost(SafePoint.Self, save, after);
        }
        HookManager.Commit();
        return _queued && HookAttach.Installed(load) && HookAttach.Installed(save);
    }

    public static void AfterCard(CpuContext c, IMemory m)
    {
        if (c.V0 == 0) _used();
    }
}
