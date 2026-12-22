using RecompOne.Runtime.Memory;

namespace Kf2.SaveStates;

/// <summary>
/// What the port writes into the game's memory and leaves there: a translation's menu
/// strings, a remaster pack's tile edits. They are the player's settings and not the
/// game's state, so a state is made without them, and turning one off later cannot find
/// its writes in a state and no record of what was under them. On a load the owner first
/// forgets what it had written (<see cref="RecompOne.Runtime.Events.StateRestoredEvent"/>),
/// then writes it into the restored game before anything runs.
/// </summary>
static class GuestEdits
{
    /// <param name="Withdraw">Put back what was there.</param>
    /// <param name="Reapply">Write it again.</param>
    sealed record Edit(Action<IMemory> Withdraw, Action<IMemory> Reapply);

    static readonly List<Edit> _edits = [];

    public static void Register(Action<IMemory> withdraw, Action<IMemory> reapply) => _edits.Add(new Edit(withdraw, reapply));

    /// <summary>Do some work with none of the edits in memory.</summary>
    public static void Without(IMemory m, Action work)
    {
        foreach (var e in _edits) e.Withdraw(m);
        try { work(); }
        finally { Apply(m); }
    }

    /// <summary>Write them all, into a game that has none.</summary>
    public static void Apply(IMemory m)
    {
        for (var i = _edits.Count - 1; i >= 0; i--) _edits[i].Reapply(m);
    }
}
