using System.Text.Json;
using RecompOne.Runtime.State;

namespace Kf2.SaveStates;

/// <summary>
/// <c>KF2_STATE_AUDIT</c>: what can be known about save states without playing.
///
///     =1        check, and exit 0 when all of it holds
///     =list     the static fields <c>config/state_census.txt</c> does not account for
///     =layout   what a state holds, field by field, for the runtime's <c>State/layouts/N.txt</c>
/// </summary>
static class StateAudit
{
    const string Census = "config/state_census.txt", Port = "config/state_port.txt", Config = "config/kf2.json";
    const string Layouts = "tools/RecompOne/RecompOne.Runtime/State/layouts";

    public static bool Answer(string how)
    {
        switch (how)
        {
            case "list": StateCensus.List(Census); return true;
            case "layout": Console.Write(StateLayout.Text()); return true;
            default: return StateCensus.Run(Census) & StateFormatCheck.Run() & CheckLayouts();
        }
    }

    static bool CheckLayouts()
    {
        var wrong = StateLayout.Problems(Layouts).Concat(PortProblems()).ToList();
        foreach (var w in wrong) Console.Error.WriteLine($"[KF2] state audit: {w}");
        Console.WriteLine($"[KF2] state audit: older states, {wrong.Count} wrong");
        return wrong.Count == 0;
    }

    /// <summary>What a state needs of the port, against what the port last said it had.</summary>
    static IEnumerable<string> PortProblems()
    {
        var said = File.ReadAllLines(Port).Select(l => l.Split('#')[0].Trim()).Where(l => l.Length > 0).ToHashSet(StringComparer.Ordinal);
        var has = PortLines().ToHashSet(StringComparer.Ordinal);
        foreach (var l in said.Except(has)) yield return $"{Port} says '{l}', which is no longer so; read its notes on what that does to older states";
        foreach (var l in has.Except(said)) yield return $"'{l}' is not in {Port}; read its notes on what that does to older states";
    }

    static IEnumerable<string> PortLines()
    {
        yield return $"memory {PrimBuffer.Layout}";
        using var config = JsonDocument.Parse(File.ReadAllText(Config),
            new JsonDocumentOptions { CommentHandling = JsonCommentHandling.Skip, AllowTrailingCommas = true });
        foreach (var o in config.RootElement.GetProperty("overlays").EnumerateArray())
            yield return $"code {o.GetProperty("name").GetString()}";
        foreach (var c in SaveStates.Companions()) yield return $"block {c.Name} {c.Version}";
    }
}
