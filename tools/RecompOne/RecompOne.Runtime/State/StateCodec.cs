using System.Collections;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

namespace RecompOne.Runtime.State;

/// <summary>
/// 0134. Values to bytes and back. Writing goes by type; <see cref="Read"/> goes by the
/// <see cref="StateShape"/> stored beside the value, so it can read what another build
/// wrote; <see cref="Bind"/> then asks this build's types of it, by field name. None of
/// that touches a live value: <see cref="Assign"/> puts one in place once a state is
/// wholly read. Objects are updated where they stand, because the machine's parts hold
/// references to each other.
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

    public static bool IsCollection(Type t)
        => t.IsGenericType && t.GetGenericTypeDefinition() is var g
           && (g == typeof(Queue<>) || g == typeof(List<>) || g == typeof(Dictionary<,>) || g == typeof(SortedDictionary<,>));

    /// <summary>The machine's own nested classes and structs, and tuples.</summary>
    private static bool IsNode(Type t)
        => t.FullName!.StartsWith("System.ValueTuple`", StringComparison.Ordinal)
           || (t.Namespace?.StartsWith("RecompOne.Runtime", StringComparison.Ordinal) == true
               && !t.IsInterface && !t.IsAbstract);

    private static readonly Dictionary<Type, FieldInfo[]> _fields = new();

    /// <summary>An object's stored fields, in the order they are stored.</summary>
    public static FieldInfo[] FieldsOf(Type t)
    {
        if (_fields.TryGetValue(t, out var f)) return f;
        return _fields[t] =
        [
            .. t.GetFields(Instance)
                .Where(x => !IsHostOnly(x.FieldType) && !x.IsDefined(typeof(NotInStateAttribute)))
                .OrderBy(PlainName, StringComparer.Ordinal),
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

    /// <summary>A value as it was written; see <see cref="StoredMachine"/> for its form.</summary>
    public static object? Read(BinaryReader r, StateShape s)
    {
        if (s.Kind is ShapeKind.Scalar or ShapeKind.Enum) return ReadScalar(r, s.Scalar);
        if (!r.ReadBoolean()) return null;

        switch (s.Kind)
        {
            case ShapeKind.String: return r.ReadString();
            case ShapeKind.Array when s.Item!.Kind == ShapeKind.Scalar: return ReadScalars(r, s.Item.Scalar);
            case ShapeKind.Array or ShapeKind.List:
                var items = new object?[Count(r)];
                for (var i = 0; i < items.Length; i++) items[i] = Read(r, s.Item!);
                return items;
            case ShapeKind.Map:
                var pairs = new KeyValuePair<object?, object?>[Count(r)];
                for (var i = 0; i < pairs.Length; i++) pairs[i] = new(Read(r, s.Item!), Read(r, s.Value!));
                return pairs;
            default:
                var values = new object?[s.Fields.Length];
                for (var i = 0; i < values.Length; i++) values[i] = Read(r, s.Fields[i]);
                return new StoredObject(s.Names, values);
        }
    }

    private static Array ReadScalars(BinaryReader r, TypeCode element)
    {
        var a = Scalars(element, Count(r));
        r.BaseStream.ReadExactly(Bytes(a));
        return a;
    }

    /// <summary>An array of zeros of a scalar type.</summary>
    public static Array Scalars(TypeCode c, int length) => Array.CreateInstance(Type.GetType($"System.{c}", throwOnError: true)!, length);

    private static int Count(BinaryReader r)
    {
        var n = r.ReadInt32();
        if (n < 0 || n > MaxBytes) throw new InvalidDataException($"a length of {n}");
        return n;
    }

    private static object ReadScalar(BinaryReader r, TypeCode c) => c switch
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
        _ => throw new InvalidOperationException($"save state: no scalar {c}"),
    };

    // ---- this build's types ----------------------------------------------------

    /// <summary>A stored value as a value for this field of the live object, not yet in place.</summary>
    /// <param name="target">The object, or null when there is none to compare with.</param>
    /// <exception cref="InvalidDataException">The field is not in the state, or is another
    /// type there, or is a readonly array of another length.</exception>
    public static object? Bind(FieldInfo f, object? target, StoredObject from, string holder)
        => Bind(f, target, from, holder, 0);

    /// <param name="hint">The field's place in its type, where the state likely has it too.</param>
    private static object? Bind(FieldInfo f, object? target, StoredObject from, string holder, int hint)
    {
        if (!from.TryGetValue(PlainName(f), out var stored, hint)) throw OtherVersion(Path());

        // By far the most fields are these, and a state has a quarter of a million.
        var t = f.FieldType;
        if (t.IsPrimitive) return stored?.GetType() == t ? stored : throw OtherVersion(Path());

        var live = target != null || f.IsStatic ? f.GetValue(target) : null;
        if (f.IsInitOnly && live is Array have && ((stored as Array)?.Length ?? -1) != have.Length) throw OtherVersion(Path());
        return Bind(t, stored, live, Path());

        string Path() => $"{holder}.{PlainName(f)}";
    }

    private static object? Bind(Type t, object? stored, object? live, string path)
    {
        if (stored == null) return t.IsValueType ? throw OtherVersion(path) : null;
        if (t.IsEnum) return stored.GetType() == Enum.GetUnderlyingType(t) ? Enum.ToObject(t, stored) : throw OtherVersion(path);
        if (t.IsPrimitive || t == typeof(string)) return stored.GetType() == t ? stored : throw OtherVersion(path);
        if (t.IsArray) return BindArray(t.GetElementType()!, stored, live as Array, path);
        if (IsCollection(t)) return BindCollection(t.GetGenericArguments(), stored, path);

        if (stored is not StoredObject o) throw OtherVersion(path);
        var fields = FieldsOf(t);
        var values = new object?[fields.Length];
        for (var i = 0; i < values.Length; i++) values[i] = Bind(fields[i], live, o, path, i);
        var node = new Node(fields, values);
        return t.IsValueType ? Build(t, node) : node;
    }

    private static object BindArray(Type element, object stored, Array? live, string path)
    {
        if (element.IsPrimitive) return stored.GetType() == element.MakeArrayType() ? stored : throw OtherVersion(path);
        if (stored is not object?[] items) throw OtherVersion(path);

        // Kept apart from the live elements, which are updated in place.
        var made = new object?[items.Length];
        for (var i = 0; i < made.Length; i++)
            made[i] = Bind(element, items[i], live != null && i < live.Length ? live.GetValue(i) : null, path);
        return made;
    }

    private static (object?, object?)[] BindCollection(Type[] args, object stored, string path)
    {
        if (args.Length == 2 && stored is KeyValuePair<object?, object?>[] pairs)
            return [.. pairs.Select(p => (Bind(args[0], p.Key, null, path), Bind(args[1], p.Value, null, path)))];
        if (args.Length == 1 && stored is object?[] items)
            return [.. items.Select(v => (Bind(args[0], v, null, path), (object?)null))];
        throw OtherVersion(path);
    }

    private static InvalidDataException OtherVersion(string what) => new($"it was made by another version of the port ({what})");

    // ---- putting in place --------------------------------------------------------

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
