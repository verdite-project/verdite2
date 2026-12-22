using System.Reflection;
using System.Runtime.CompilerServices;
using RecompOne.Runtime.State;

namespace Kf2.SaveStates;

/// <summary>
/// Fails when the port remembers something no one has decided about. Every static field of
/// the port that can change is one of:
///
/// <list type="bullet">
/// <item><see cref="RememberedAttribute"/>: put back to its first value on a load;</item>
/// <item>in <c>config/state_census.txt</c>, under its type: read, and found to be a setting, a
/// probe's counter, a hook's bookkeeping, or handled by a listener the line names.</item>
/// </list>
///
/// A field in neither is new since the list was last read. The runtime's own state needs no
/// list: every field of a listed class is saved unless it is named as skipped
/// (<see cref="RecompOne.Runtime.State.MachineState"/>), and one that cannot be saved throws.
/// </summary>
static class StateCensus
{
    /// <summary>Prints what is wrong; true when nothing is.</summary>
    public static bool Run(string listPath)
    {
        var known = Read(listPath);
        var found = new HashSet<string>(StringComparer.Ordinal);
        int wrong = 0, remembered = 0;

        foreach (var f in Changing())
        {
            if (f.IsDefined(typeof(RememberedAttribute))) { remembered++; continue; }
            var name = NameOf(f);
            found.Add(name);
            if (known.Contains(name)) continue;
            wrong++;
            Console.Error.WriteLine($"[KF2] state audit: {name} can change and nothing says what a load does to it");
        }
        foreach (var gone in known.Except(found).Order(StringComparer.Ordinal))
        {
            wrong++;
            Console.Error.WriteLine($"[KF2] state audit: {gone} is listed and is no longer a field that is not [Remembered]");
        }
        Console.WriteLine($"[KF2] state audit: {remembered} remembered, {found.Count} listed, {wrong} wrong");
        return wrong == 0;
    }

    /// <summary><c>KF2_STATE_AUDIT</c>: "list" prints the fields no one has decided about, in the
    /// list's own form; anything else checks.</summary>
    public static bool Answer(string how)
    {
        var path = Path.Combine(AppContext.BaseDirectory, "config", "state_census.txt");
        if (!File.Exists(path)) path = Path.Combine("config", "state_census.txt");
        if (how != "list") return Run(path) & StateFormatCheck.Run();

        var known = File.Exists(path) ? Read(path) : [];
        foreach (var g in Changing()
                     .Where(f => !f.IsDefined(typeof(RememberedAttribute)) && !known.Contains(NameOf(f)))
                     .GroupBy(f => f.DeclaringType!.FullName!)
                     .OrderBy(g => g.Key, StringComparer.Ordinal))
            Console.WriteLine($"{g.Key}: {string.Join(' ', g.Select(ShortName).Distinct().Order(StringComparer.Ordinal))}");
        return true;
    }

    static HashSet<string> Read(string path)
    {
        var names = new HashSet<string>(StringComparer.Ordinal);
        foreach (var raw in File.ReadAllLines(path))
        {
            var line = raw.Split('#')[0].Trim();
            var colon = line.IndexOf(": ", StringComparison.Ordinal);
            if (colon < 0) continue;
            foreach (var field in line[(colon + 2)..].Split(' ', StringSplitOptions.RemoveEmptyEntries))
                names.Add($"{line[..colon]}.{field}");
        }
        return names;
    }

    static readonly string[] Ours = ["Kf2", "Verdite.Core", "RecompOne.Runtime"];

    /// <summary>The port, Verdite Core and the runtime, less the classes a state saves whole.</summary>
    static IEnumerable<FieldInfo> Changing()
        => typeof(StateCensus).Assembly.GetTypes().Concat(typeof(MachineState).Assembly.GetTypes())
            .Where(t => t.Namespace is { } n && Ours.Any(o => n == o || n.StartsWith(o + ".", StringComparison.Ordinal))
                        && !MachineState.Saves(t) && !t.IsDefined(typeof(CompilerGeneratedAttribute)))
            .SelectMany(t => t.GetFields(BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
            .Where(f => !f.IsLiteral && !(f.IsInitOnly && Fixed(f.FieldType)));

    /// <summary>A readonly field of one of these cannot change.</summary>
    static bool Fixed(Type t)
        => t == typeof(string) || t.IsPrimitive || t.IsEnum || t.IsValueType
           || typeof(Delegate).IsAssignableFrom(t) || typeof(MemberInfo).IsAssignableFrom(t)
           || t == typeof(RecompOne.Runtime.Modding.ModInfo) || t == typeof(object);

    static string NameOf(FieldInfo f) => $"{f.DeclaringType!.FullName}.{ShortName(f)}";

    /// <summary>An automatic property's field goes by the property's name.</summary>
    static string ShortName(FieldInfo f) => f.Name.StartsWith('<') ? f.Name[1..f.Name.IndexOf('>')] : f.Name;
}
