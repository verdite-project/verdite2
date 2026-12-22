using System.Collections;
using System.Reflection;
using System.Text;

namespace RecompOne.Runtime.State;

internal enum ShapeKind { Scalar, Enum, String, Array, List, Map, Object }

/// <summary>
/// 0134. What a stored value looks like, as text beside it in the state, so that a build
/// whose own types have changed can still read it. The text is whole: an enum names the
/// integer it is kept in, an object names its fields. Type names are not in it, since a
/// renamed class holds what it held.
///
/// <code>
///     Int32   eInt32   String   Byte[]   List&lt;T&gt;   Map&lt;K,V&gt;   {field:T;field:T}
/// </code>
///
/// An array may be followed by <c>xN</c>, the length it always has. Only a committed
/// layout (<see cref="StateLayout"/>) says that; a state does not need it.
/// </summary>
internal sealed class StateShape
{
    private const int MaxDepth = 16;

    private static readonly Dictionary<string, TypeCode> _scalars = new[]
    {
        TypeCode.Boolean, TypeCode.Byte, TypeCode.SByte, TypeCode.Int16, TypeCode.UInt16, TypeCode.Int32,
        TypeCode.UInt32, TypeCode.Int64, TypeCode.UInt64, TypeCode.Single, TypeCode.Double,
    }.ToDictionary(c => c.ToString(), StringComparer.Ordinal);

    public ShapeKind Kind { get; private init; }

    /// <summary>A scalar's type, or the integer an enum is kept in.</summary>
    public TypeCode Scalar { get; private init; }

    /// <summary>An array's or a list's element, or a map's key.</summary>
    public StateShape? Item { get; private init; }

    /// <summary>A map's value.</summary>
    public StateShape? Value { get; private init; }

    /// <summary>An object's fields, in the order they are stored.</summary>
    public StateShape[] Fields { get; private init; } = [];

    /// <summary>Their names.</summary>
    public string[] Names { get; private init; } = [];

    /// <summary>The length an array always has, or -1.</summary>
    public int Length { get; private init; } = -1;

    // ---- of a type -------------------------------------------------------------

    /// <param name="live">A value of the type, for the lengths of the arrays it can never
    /// replace; null leaves them out.</param>
    /// <param name="pinned">Whether the value is in a readonly field.</param>
    public static string TextOf(Type t, object? live = null, bool pinned = false)
    {
        if (t.IsEnum) return "e" + Enum.GetUnderlyingType(t).Name;
        if (t.IsPrimitive || t == typeof(string)) return t.Name;
        if (t.IsArray)
        {
            var a = live as Array;
            var first = a is { Length: > 0 } && !t.GetElementType()!.IsPrimitive ? a.GetValue(0) : null;
            return TextOf(t.GetElementType()!, first) + "[]" + (pinned && a != null ? $"x{a.Length}" : "");
        }
        if (StateCodec.IsCollection(t))
        {
            var args = t.GetGenericArguments();
            return $"{(args.Length == 2 ? "Map" : "List")}<{string.Join(',', args.Select(a => TextOf(a)))}>";
        }
        return "{" + string.Join(';', StateCodec.FieldsOf(t).Select(f =>
            $"{StateCodec.PlainName(f)}:{TextOf(f.FieldType, live == null ? null : f.GetValue(live), f.IsInitOnly)}")) + "}";
    }

    // ---- of a text -------------------------------------------------------------

    /// <exception cref="FormatException">It is not a shape.</exception>
    public static StateShape Parse(string text)
    {
        var at = 0;
        var shape = Parse(text, ref at, 0);
        return at == text.Length ? shape : throw new FormatException($"a shape with more after it: {text}");
    }

    private static StateShape Parse(string s, ref int at, int depth)
    {
        if (depth > MaxDepth) throw new FormatException("a shape nests too deep");
        var shape = Take(s, ref at, '{') ? ParseFields(s, ref at, depth) : ParseNamed(s, ref at, depth);
        while (Take(s, ref at, '['))
        {
            Need(s, ref at, ']');
            shape = new StateShape { Kind = ShapeKind.Array, Item = shape, Length = Take(s, ref at, 'x') ? Number(s, ref at) : -1 };
        }
        return shape;
    }

    private static StateShape ParseFields(string s, ref int at, int depth)
    {
        var names = new List<string>();
        var fields = new List<StateShape>();
        while (!Take(s, ref at, '}'))
        {
            if (fields.Count > 0) Need(s, ref at, ';');
            names.Add(Word(s, ref at));
            Need(s, ref at, ':');
            fields.Add(Parse(s, ref at, depth + 1));
        }
        return new StateShape { Kind = ShapeKind.Object, Names = [.. names], Fields = [.. fields] };
    }

    private static StateShape ParseNamed(string s, ref int at, int depth)
    {
        var word = Word(s, ref at);
        if (word == "String") return new StateShape { Kind = ShapeKind.String };
        if (_scalars.TryGetValue(word, out var code)) return new StateShape { Kind = ShapeKind.Scalar, Scalar = code };
        if (word.StartsWith('e') && _scalars.TryGetValue(word[1..], out code)) return new StateShape { Kind = ShapeKind.Enum, Scalar = code };
        if (word is not ("List" or "Map")) throw new FormatException($"no shape is called '{word}'");

        Need(s, ref at, '<');
        var item = Parse(s, ref at, depth + 1);
        StateShape? value = null;
        if (word == "Map")
        {
            Need(s, ref at, ',');
            value = Parse(s, ref at, depth + 1);
        }
        Need(s, ref at, '>');
        return new StateShape { Kind = value == null ? ShapeKind.List : ShapeKind.Map, Item = item, Value = value };
    }

    private static bool Take(string s, ref int at, char c)
    {
        if (at >= s.Length || s[at] != c) return false;
        at++;
        return true;
    }

    private static void Need(string s, ref int at, char c)
    {
        if (!Take(s, ref at, c)) throw new FormatException($"a shape without its '{c}'");
    }

    private static string Word(string s, ref int at)
    {
        var from = at;
        while (at < s.Length && (char.IsLetterOrDigit(s[at]) || s[at] == '_')) at++;
        return at > from ? s[from..at] : throw new FormatException("a shape with a name missing");
    }

    private static int Number(string s, ref int at)
    {
        var from = at;
        while (at < s.Length && char.IsAsciiDigit(s[at])) at++;
        return int.Parse(s.AsSpan(from, at - from), System.Globalization.CultureInfo.InvariantCulture);
    }
}
