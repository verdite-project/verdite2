using System.Reflection;

namespace RecompOne.Runtime.State;

/// <summary>
/// 0134. One type of the machine and which of its fields a save state holds. **Every
/// mutable field is held unless it is named here**, so a field added later is saved
/// without anyone remembering to, and one the serializer cannot hold stops the port at
/// boot instead of going missing.
/// </summary>
internal sealed class StatePart
{
    private const BindingFlags Any = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;

    public readonly string Name;
    public readonly Type Type;
    public readonly Func<object?> Target;
    public readonly FieldInfo[] Fields;

    /// <param name="target">The live object, or a null-returning function for a static class.</param>
    /// <param name="skip">Fields left out, separated by spaces: host objects, settings, caches, constant tables.</param>
    public StatePart(Type type, Func<object?> target, string skip = "")
    {
        Name = type.Name;
        Type = type;
        Target = target;

        var skipped = skip.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries).ToHashSet(StringComparer.Ordinal);
        var all = FieldsOf(type, type.IsAbstract && type.IsSealed);
        var known = all.Select(StateCodec.PlainName).ToHashSet(StringComparer.Ordinal);
        foreach (var name in skipped)
            if (!known.Contains(name))
                throw new InvalidOperationException($"save state: {type.Name} has no field '{name}'");

        Fields = [.. all.Where(f => !skipped.Contains(StateCodec.PlainName(f)))];
        foreach (var f in Fields) StateCodec.Check(f.FieldType, $"{type.Name}.{f.Name}");
    }

    private static FieldInfo[] FieldsOf(Type t, bool isStatic) =>
    [
        .. t.GetFields(Any | (isStatic ? BindingFlags.Static : BindingFlags.Instance))
            .Where(f => !f.IsLiteral && !StateCodec.IsHostOnly(f.FieldType))
            // An initonly scalar is a constant the compiler could not fold.
            .Where(f => !(f.IsInitOnly && (f.FieldType.IsPrimitive || f.FieldType == typeof(string))))
            .OrderBy(f => f.Name, StringComparer.Ordinal),
    ];
}
