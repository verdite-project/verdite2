using System.Collections;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

namespace RecompOne.Runtime.State;

/// <summary>
/// 0134. Values to bytes and back, by type. Reading builds the value without touching
/// the live one; <see cref="Assign"/> then puts it in place, so a state is wholly read
/// before any of it takes effect. Objects are updated where they stand, because the
/// machine's parts hold references to each other.
/// </summary>
internal static class StateCodec
{
    private const BindingFlags Instance = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance;

    /// <summary>The largest array a state may ask for: guest RAM's 8 MB window.</summary>
    private const int MaxBytes = 16 << 20;

    /// <summary>An object's fields, read but not yet put in place.</summary>
    private sealed record Node(FieldInfo[] Fields, object?[] Values);

    public static string PlainName(FieldInfo f)
        => f.Name.StartsWith('<') ? f.Name[1..f.Name.IndexOf('>')] : f.Name;

    /// <summary>Threads, locks, clocks and delegates: the host's by their type.</summary>
    public static bool IsHostOnly(Type t)
        => t == typeof(object) || t == typeof(Thread) || t == typeof(System.Diagnostics.Stopwatch)
           || t == typeof(SemaphoreSlim) || t == typeof(ManualResetEventSlim)
           || typeof(Delegate).IsAssignableFrom(t) || typeof(Events.IEvent).IsAssignableFrom(t);

    private static bool IsCollection(Type t)
        => t.IsGenericType && t.GetGenericTypeDefinition() is var g
           && (g == typeof(Queue<>) || g == typeof(List<>) || g == typeof(Dictionary<,>) || g == typeof(SortedDictionary<,>));

    /// <summary>The machine's own nested classes and structs, and tuples.</summary>
    private static bool IsNode(Type t)
        => t.FullName!.StartsWith("System.ValueTuple`", StringComparison.Ordinal)
           || (t.Namespace?.StartsWith("RecompOne.Runtime", StringComparison.Ordinal) == true
               && !t.IsInterface && !t.IsAbstract);

    private static readonly Dictionary<Type, FieldInfo[]> _fields = new();

    private static FieldInfo[] FieldsOf(Type t)
    {
        if (_fields.TryGetValue(t, out var f)) return f;
        return _fields[t] =
        [
            .. t.GetFields(Instance)
                .Where(x => !IsHostOnly(x.FieldType) && !x.IsDefined(typeof(NotInStateAttribute)))
                .OrderBy(x => x.Name, StringComparer.Ordinal),
        ];
    }

    /// <summary>Throws, naming the field, when a type cannot be held.</summary>
    public static void Check(Type t, string where, int depth = 0)
    {
        if (depth > 8) throw new InvalidOperationException($"save state: {where} nests too deep");
        if (t.IsPrimitive || t.IsEnum || t == typeof(string)) return;
        if (t.IsArray) Check(t.GetElementType()!, where, depth + 1);
        else if (IsCollection(t))
            foreach (var a in t.GetGenericArguments()) Check(a, where, depth + 1);
        else if (IsNode(t))
            foreach (var f in FieldsOf(t)) Check(f.FieldType, $"{where}.{f.Name}", depth + 1);
        else throw new InvalidOperationException($"save state: {where} is a {t}, which a state cannot hold");
    }

    /// <summary>A type's shape as text; two builds with the same signature read each other.</summary>
    public static string Signature(Type t)
    {
        if (t.IsEnum) return "e";
        if (t.IsPrimitive || t == typeof(string)) return t.Name;
        if (t.IsArray) return Signature(t.GetElementType()!) + "[]";
        if (IsCollection(t)) return $"{t.Name}<{string.Join(',', t.GetGenericArguments().Select(Signature))}>";
        return $"{t.Name}{{{string.Join(';', FieldsOf(t).Select(f => $"{f.Name}:{Signature(f.FieldType)}"))}}}";
    }

    // ---- writing ---------------------------------------------------------------

    public static void Write(BinaryWriter w, Type t, object? v)
    {
        if (t.IsPrimitive || t.IsEnum) { WriteScalar(w, t.IsEnum ? Enum.GetUnderlyingType(t) : t, v!); return; }

        w.Write(v != null);
        if (v == null) return;

        if (t == typeof(string)) w.Write((string)v);
        else if (t.IsArray) WriteArray(w, t.GetElementType()!, (Array)v);
        else if (IsCollection(t)) WriteCollection(w, t, (ICollection)v);
        else foreach (var f in FieldsOf(t)) Write(w, f.FieldType, f.GetValue(v));
    }

    private static void WriteArray(BinaryWriter w, Type element, Array a)
    {
        w.Write(a.Length);
        if (element.IsPrimitive) { w.Write(Bytes(a)); return; }
        foreach (var v in a) Write(w, element, v);
    }

    private static void WriteCollection(BinaryWriter w, Type t, ICollection items)
    {
        var args = t.GetGenericArguments();
        w.Write(items.Count);
        if (items is IDictionary d)
        {
            foreach (DictionaryEntry e in d)
            {
                Write(w, args[0], e.Key);
                Write(w, args[1], e.Value);
            }
            return;
        }
        foreach (var v in items) Write(w, args[0], v);
    }

    private static void WriteScalar(BinaryWriter w, Type t, object v)
    {
        switch (Type.GetTypeCode(t))
        {
            case TypeCode.Boolean: w.Write((bool)v); break;
            case TypeCode.Byte: w.Write((byte)v); break;
            case TypeCode.SByte: w.Write((sbyte)v); break;
            case TypeCode.Int16: w.Write((short)v); break;
            case TypeCode.UInt16: w.Write((ushort)v); break;
            case TypeCode.Int32: w.Write((int)v); break;
            case TypeCode.UInt32: w.Write((uint)v); break;
            case TypeCode.Int64: w.Write((long)v); break;
            case TypeCode.UInt64: w.Write((ulong)v); break;
            case TypeCode.Single: w.Write((float)v); break;
            case TypeCode.Double: w.Write((double)v); break;
            default: throw new InvalidOperationException($"save state: no scalar {t}");
        }
    }

    /// <summary>A primitive array's own bytes.</summary>
    private static Span<byte> Bytes(Array a)
        => MemoryMarshal.CreateSpan(ref MemoryMarshal.GetArrayDataReference(a), Buffer.ByteLength(a));

    // ---- reading ---------------------------------------------------------------

    public static object? Read(BinaryReader r, Type t)
    {
        if (t.IsEnum) return Enum.ToObject(t, ReadScalar(r, Enum.GetUnderlyingType(t)));
        if (t.IsPrimitive) return ReadScalar(r, t);
        if (!r.ReadBoolean()) return null;

        if (t == typeof(string)) return r.ReadString();
        if (t.IsArray) return ReadArray(r, t.GetElementType()!);
        if (IsCollection(t)) return ReadCollection(r, t);

        var fields = FieldsOf(t);
        var node = new Node(fields, [.. fields.Select(f => Read(r, f.FieldType))]);
        return t.IsValueType ? Build(t, node) : node;
    }

    private static object ReadArray(BinaryReader r, Type element)
    {
        var n = Count(r);
        if (element.IsPrimitive)
        {
            var a = Array.CreateInstance(element, n);
            r.BaseStream.ReadExactly(Bytes(a));
            return a;
        }

        // Of nodes: kept as read, since the live elements are updated in place.
        var items = new object?[n];
        for (var i = 0; i < n; i++) items[i] = Read(r, element);
        return items;
    }

    private static object ReadCollection(BinaryReader r, Type t)
    {
        var args = t.GetGenericArguments();
        var items = new (object? Key, object? Value)[Count(r)];
        for (var i = 0; i < items.Length; i++)
            items[i] = (Read(r, args[0]), args.Length == 2 ? Read(r, args[1]) : null);
        return items;
    }

    private static int Count(BinaryReader r)
    {
        var n = r.ReadInt32();
        if (n < 0 || n > MaxBytes) throw new InvalidDataException($"a length of {n}");
        return n;
    }

    private static object ReadScalar(BinaryReader r, Type t) => Type.GetTypeCode(t) switch
    {
        TypeCode.Boolean => r.ReadBoolean(),
        TypeCode.Byte => r.ReadByte(),
        TypeCode.SByte => r.ReadSByte(),
        TypeCode.Int16 => r.ReadInt16(),
        TypeCode.UInt16 => r.ReadUInt16(),
        TypeCode.Int32 => r.ReadInt32(),
        TypeCode.UInt32 => r.ReadUInt32(),
        TypeCode.Int64 => r.ReadInt64(),
        TypeCode.UInt64 => r.ReadUInt64(),
        TypeCode.Single => r.ReadSingle(),
        TypeCode.Double => r.ReadDouble(),
        _ => throw new InvalidOperationException($"save state: no scalar {t}"),
    };

    // ---- putting in place --------------------------------------------------------

    /// <summary>Whether a value read for this field fits the live one: a readonly array
    /// has the length it was made with.</summary>
    public static string? Misfit(FieldInfo f, object? target, object? value)
    {
        if (!f.IsInitOnly) return null;
        var live = f.GetValue(target);
        if (live == null || value == null) return live == null && value == null ? null : "is missing";
        if (live is Array a && value is Array b && a.Length != b.Length) return $"has {b.Length} entries, not {a.Length}";
        return null;
    }

    public static void Assign(FieldInfo f, object? target, object? value)
    {
        var placed = Place(f.FieldType, f.GetValue(target), value);
        if (!f.IsInitOnly) f.SetValue(target, placed);
    }

    /// <summary>The live value brought to the read one: updated where it stands when it
    /// can be, a new one otherwise.</summary>
    private static object? Place(Type t, object? live, object? value)
    {
        if (value == null || t.IsPrimitive || t.IsEnum || t == typeof(string)) return value;
        if (t.IsArray) return PlaceArray(t.GetElementType()!, (Array?)live, (Array)value);
        if (IsCollection(t)) return PlaceCollection(t, live, ((object?, object?)[])value);
        if (value is not Node node) return value;   // a struct, already whole

        live ??= RuntimeHelpers.GetUninitializedObject(t);
        for (var i = 0; i < node.Fields.Length; i++) SetField(node.Fields[i], live, node.Values[i]);
        return live;
    }

    private static object Build(Type t, Node node)
    {
        var made = RuntimeHelpers.GetUninitializedObject(t);
        for (var i = 0; i < node.Fields.Length; i++) SetField(node.Fields[i], made, node.Values[i]);
        return made;
    }

    // An object made here has none of its readonly fields yet, and reflection may set
    // an instance one; a live object's keep the reference and take the contents.
    private static void SetField(FieldInfo f, object target, object? value)
    {
        var live = f.GetValue(target);
        var placed = Place(f.FieldType, live, value);
        if (!f.IsInitOnly || live == null || !ReferenceEquals(live, placed)) f.SetValue(target, placed);
    }

    private static Array PlaceArray(Type element, Array? live, Array value)
    {
        if (live == null || live.Length != value.Length) live = Array.CreateInstance(element, value.Length);
        if (element.IsPrimitive)
        {
            Bytes(value).CopyTo(Bytes(live));
            return live;
        }

        for (var i = 0; i < value.Length; i++)
            live.SetValue(Place(element, live.GetValue(i), value.GetValue(i)), i);
        return live;
    }

    private static object PlaceCollection(Type t, object? live, (object? Key, object? Value)[] items)
    {
        live ??= Activator.CreateInstance(t)!;
        t.GetMethod("Clear", Type.EmptyTypes)!.Invoke(live, null);
        var args = t.GetGenericArguments();
        var add = t.GetMethod(t.GetGenericTypeDefinition() == typeof(Queue<>) ? "Enqueue" : "Add", args)!;
        foreach (var (key, value) in items)
            add.Invoke(live, args.Length == 2
                ? [Place(args[0], null, key), Place(args[1], null, value)]
                : [Place(args[0], null, key)]);
        return live;
    }
}

/// <summary>0134. On an instance field of a class a save state holds: an alias of
/// something held elsewhere, or a cache.</summary>
[AttributeUsage(AttributeTargets.Field)]
internal sealed class NotInStateAttribute : Attribute;
