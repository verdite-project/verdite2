using System.Reflection;

namespace RecompOne.Runtime.State;

/// <summary>
/// 0134. The layout a state is written in, as text: a line for every field with its shape
/// and, for a readonly array, its length, then the numbers of every enum among them.
/// <c>layouts/N.txt</c> beside this file is the text of layout N, and
/// <see cref="Problems"/> holds the build to them: the newest must be what it writes, and a
/// state of each one before must still come through <see cref="StateUpgrades"/>. They hold
/// types and names, nothing of a game's.
/// </summary>
public static class StateLayout
{
    private const string EnumLine = "enum ";

    /// <summary>This build's. The machine's devices must exist, which a <c>PSMemory</c> sees to.</summary>
    public static string Text()
    {
        var whole = MachineState.Whole.Select(f => $"{StoredMachine.Whole}.{f.Name}: {StateShape.TextOf(f.Type)}");
        var fields = MachineState.Parts.SelectMany(p =>
        {
            var target = p.Target();
            return p.Fields.Select(f => $"{p.Name}.{StateCodec.PlainName(f)}: " +
                StateShape.TextOf(f.FieldType, target != null || f.IsStatic ? f.GetValue(target) : null, f.IsInitOnly));
        });
        var enums = MachineState.Parts.SelectMany(p => p.Fields).SelectMany(f => Enums(f.FieldType)).Distinct()
            .Select(t => $"{EnumLine}{t.Name}: " + string.Join(' ', t.GetFields(BindingFlags.Public | BindingFlags.Static)
                .Select(f => $"{f.Name}={f.GetRawConstantValue()}")));
        return string.Join('\n', whole.Concat(fields).Concat(enums.Order(StringComparer.Ordinal))) + "\n";
    }

    private static IEnumerable<Type> Enums(Type t)
    {
        if (t.IsEnum) return [t];
        if (t.IsPrimitive || t == typeof(string)) return [];
        if (t.IsArray) return Enums(t.GetElementType()!);
        return StateCodec.IsCollection(t)
            ? t.GetGenericArguments().SelectMany(Enums)
            : StateCodec.FieldsOf(t).SelectMany(f => Enums(f.FieldType));
    }

    /// <summary>What is wrong between this build and the committed layouts, or nothing.</summary>
    /// <param name="folder">Where they are.</param>
    public static IEnumerable<string> Problems(string folder)
    {
        var newest = PathOf(folder, StateUpgrades.Version);
        if (!File.Exists(newest)) yield return $"{newest} is missing: it is what this build's states are written in";
        else if (Difference(File.ReadAllText(newest), Text()) is { } what)
            yield return $"a state is no longer what {newest} says ({what}): it is a new layout, see StateUpgrades";

        for (var n = Math.Max(1, StateUpgrades.Oldest); n < StateUpgrades.Version; n++)
            if (Refusal(PathOf(folder, n), n) is { } why)
                yield return $"a state of layout {n} is refused: {why}";
    }

    private static string PathOf(string folder, int version) => Path.Combine(folder, $"{version}.txt");

    private static string? Difference(string committed, string now)
    {
        string[] was = Lines(committed), has = Lines(now);
        return was.Except(has).Select(l => "gone: " + l).Concat(has.Except(was).Select(l => "new: " + l)).FirstOrDefault();
    }

    private static string[] Lines(string text) => text.Split('\n', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);

    /// <summary>Put an empty state of a committed layout through the upgrades.</summary>
    private static string? Refusal(string path, int version)
    {
        try
        {
            var state = Empty(File.ReadAllText(path), version);
            StateUpgrades.Apply(state);
            MachineState.BindParts(state);
            return null;
        }
        catch (Exception e)
        {
            return e.Message;
        }
    }

    /// <summary>A state of this layout with nothing but zeros in it, and one element in every
    /// list, so that a step into one is taken.</summary>
    private static StoredMachine Empty(string layout, int version)
    {
        var state = new StoredMachine { Version = version };
        foreach (var line in Lines(layout).Where(l => !l.StartsWith(EnumLine, StringComparison.Ordinal)))
        {
            int dot = line.IndexOf('.'), colon = line.IndexOf(": ", StringComparison.Ordinal);
            if (!state.Parts.TryGetValue(line[..dot], out var part)) state.Parts[line[..dot]] = part = new StoredObject();
            part.Add(line[(dot + 1)..colon], Zero(StateShape.Parse(line[(colon + 2)..])));
        }
        return state;
    }

    private static object Zero(StateShape s)
    {
        var length = s.Length < 0 ? 1 : s.Length;
        switch (s.Kind)
        {
            case ShapeKind.Scalar or ShapeKind.Enum: return StateCodec.Scalars(s.Scalar, 1).GetValue(0)!;
            case ShapeKind.String: return "";
            case ShapeKind.Array when s.Item!.Kind == ShapeKind.Scalar: return StateCodec.Scalars(s.Item.Scalar, length);
            case ShapeKind.Array or ShapeKind.List: return Enumerable.Range(0, length).Select(object? (_) => Zero(s.Item!)).ToArray();
            case ShapeKind.Map: return new KeyValuePair<object?, object?>[] { new(Zero(s.Item!), Zero(s.Value!)) };
            default:
                return new StoredObject(s.Names, [.. s.Fields.Select(shape => Zero(shape))]);
        }
    }
}
