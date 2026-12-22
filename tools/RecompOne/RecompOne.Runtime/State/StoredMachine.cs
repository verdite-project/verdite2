namespace RecompOne.Runtime.State;

/// <summary>0134. An object as a state holds it: its fields by name, whatever build's they
/// are. The names are shared by all the objects of one shape, of which there are tens of
/// thousands, and are replaced and never changed.</summary>
internal sealed class StoredObject
{
    private string[] _names;
    private object?[] _values;

    public StoredObject() : this([], []) { }

    public StoredObject(string[] names, object?[] values) => (_names, _values) = (names, values);

    /// <param name="hint">Where it is in an object of this build's own.</param>
    public bool TryGetValue(string name, out object? value, int hint = 0)
    {
        var at = hint < _names.Length && _names[hint] == name ? hint : Array.IndexOf(_names, name);
        value = at < 0 ? null : _values[at];
        return at >= 0;
    }

    public object? this[string name]
    {
        get => TryGetValue(name, out var v) ? v : throw new KeyNotFoundException($"no {name}");
        set
        {
            var at = Array.IndexOf(_names, name);
            if (at < 0) Add(name, value);
            else _values[at] = value;
        }
    }

    public void Add(string name, object? value)
    {
        if (_names.Contains(name)) throw new ArgumentException($"{name} is there already");
        (_names, _values) = ([.. _names, name], [.. _values, value]);
    }

    public bool Remove(string name, out object? value)
    {
        if (!TryGetValue(name, out value)) return false;
        var at = Array.IndexOf(_names, name);
        (_names, _values) = ([.. _names[..at], .. _names[(at + 1)..]], [.. _values[..at], .. _values[(at + 1)..]]);
        return true;
    }
}

/// <summary>
/// 0134. A state as it was written, before this build's types are asked of it. Values are
/// plain: a boxed scalar (an enum's is its integer), a string, an array of scalars, an
/// <c>object?[]</c> for any other array or list, pairs for a map, a
/// <see cref="StoredObject"/>.
///
/// <para>Paths are <c>Part.field.field</c>. An array, a list or a map on the way means each
/// of its elements.</para>
/// </summary>
public sealed class StoredMachine
{
    /// <summary>The part that holds what is no class's: RAM, VRAM, the clock.</summary>
    internal const string Whole = "Machine";

    internal readonly Dictionary<string, StoredObject> Parts = new(StringComparer.Ordinal);

    /// <summary>Which layout the state was written in (<see cref="StateUpgrades"/>).</summary>
    internal int Version;

    /// <summary>Guest RAM, as large as the build that wrote it had.</summary>
    public byte[] Ram
    {
        get => Parts[Whole]["Ram"] as byte[] ?? throw new InvalidDataException("it has no RAM");
        set => Parts[Whole]["Ram"] = value;
    }

    /// <summary>The code resident, by overlay name.</summary>
    public string[] Overlays
    {
        get => [.. (Parts[Whole]["Overlays"] as object?[] ?? []).Cast<string>()];
        set => Parts[Whole]["Overlays"] = value.ToArray<object?>();
    }

    // ---- what an upgrade is made of ----------------------------------------------

    internal void Rename(string path, string name)
    {
        foreach (var (o, field) in At(path))
        {
            if (!o.Remove(field, out var v)) throw Missing(path);
            o.Add(name, v);
        }
    }

    /// <summary>Give a field that is new the value the older build behaved as if it had.</summary>
    internal void Add(string path, Func<object?> value)
    {
        foreach (var (o, field) in At(path)) o.Add(field, value());
    }

    /// <summary>A field whose type or meaning changed.</summary>
    internal void Convert(string path, Func<object?, object?> how)
    {
        foreach (var (o, field) in At(path))
            o[field] = o.TryGetValue(field, out var v) ? how(v) : throw Missing(path);
    }

    private static InvalidDataException Missing(string path) => new($"it has no {path}");

    private IEnumerable<(StoredObject Holder, string Field)> At(string path)
    {
        var names = path.Split('.');
        if (names.Length < 2 || !Parts.TryGetValue(names[0], out var part)) throw Missing(path);
        IEnumerable<StoredObject> holders = [part];
        foreach (var name in names[1..^1])
            holders = holders.SelectMany(o => Objects(o.TryGetValue(name, out var v) ? v : throw Missing(path)));
        return [.. holders.Select(o => (o, names[^1]))];
    }

    private static IEnumerable<StoredObject> Objects(object? v) => v switch
    {
        StoredObject o => [o],
        object?[] items => items.SelectMany(Objects),
        KeyValuePair<object?, object?>[] pairs => pairs.SelectMany(p => Objects(p.Value)),
        _ => [],
    };
}
