namespace Verdite.Core;

/// <summary>
/// Which of the earlier save states to keep, so that one made at a bad moment (HP low,
/// poisoned, falling) never leaves the player with no way back, and pressing the key
/// again and again replaces only the newest few. Verdite1's rule (its
/// <c>quick_history.h</c>), which is Holyland's:
/// <list type="bullet">
/// <item>the newest <see cref="Newest"/>, however close together;</item>
/// <item>the newest of each fixed stretch of <see cref="SpanSeconds"/>, for the last
/// <see cref="Spans"/> stretches that have one;</item>
/// <item>the last on a map before one on another, for the last <see cref="MapLeaves"/>
/// of those older than the newest.</item>
/// </list>
/// </summary>
public static class StateHistory
{
    public const int Newest = 3, Spans = 6, MapLeaves = 4;
    public const long SpanSeconds = 600;

    public readonly record struct Entry(long TimeSeconds, string Map);

    /// <summary>One flag for each entry, given newest first.</summary>
    public static bool[] Keep(IReadOnlyList<Entry> newestFirst)
    {
        var keep = new bool[newestFirst.Count];
        for (var i = 0; i < Math.Min(Newest, keep.Length); i++) keep[i] = true;

        var spans = new HashSet<long>();
        for (var i = 0; i < keep.Length && spans.Count < Spans; i++)
            if (spans.Add(newestFirst[i].TimeSeconds / SpanSeconds)) keep[i] = true;

        var leaves = 0;
        for (var i = Newest; i < keep.Length && leaves < MapLeaves; i++)
        {
            if (newestFirst[i].Map == newestFirst[i - 1].Map) continue;
            leaves++;
            keep[i] = true;
        }
        return keep;
    }
}
