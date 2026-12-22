namespace RecompOne.Runtime.State;

/// <summary>
/// 0134. What became of the machine's fields between one layout and the next, so that a
/// state outlives the build that made it.
///
/// <para>**Any change to what a state holds is a new layout**: a field added, removed,
/// renamed or retyped, an enum's numbers moved, or a value that means something else than
/// it did. Raise <see cref="Version"/>, write <c>layouts/N.txt</c>
/// (<c>StateLayout.Text</c>), and add a step that says what an older state's values become.
/// A removed field needs nothing said: nobody asks for it.</para>
///
/// <para>**A field no step accounts for refuses the state.** It is never left as the
/// running game has it, which would mix two moments, and never guessed. When an older
/// state cannot be given a true value, raise <see cref="Oldest"/>.</para>
///
/// <para>Layout 0 is no build's: <c>scripts/state_check.py</c> makes it, so that a rename,
/// a new type and a new field are carried through a real load before a release needs one.</para>
/// </summary>
internal static class StateUpgrades
{
    /// <summary>The layout this build writes.</summary>
    public const int Version = 1;

    /// <summary>The oldest it still reads.</summary>
    public const int Oldest = 0;

    /// <summary>Each makes layout <c>To</c> of the one before it.</summary>
    private static readonly (int To, Action<StoredMachine> Step)[] Steps =
    [
        (1, m =>
        {
            m.Rename("Interrupts._pollsLeft", "_countdown");
            m.Convert("CpuContext.HI", v => (uint)(ulong)v!);
            m.Add("LibPad._aligned", () => false);
        }),
    ];

    /// <exception cref="InvalidDataException">It is newer than this build, or too old for it.</exception>
    public static void Apply(StoredMachine m)
    {
        if (m.Version > Version) throw new InvalidDataException("it was made by a newer version of the port");
        if (m.Version < Oldest) throw new InvalidDataException("it was made by a version of the port too old to go on from");
        foreach (var (to, step) in Steps)
            if (to > m.Version) step(m);
        m.Version = Version;
    }
}
