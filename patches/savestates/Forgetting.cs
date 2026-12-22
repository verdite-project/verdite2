using System.Collections;
using System.Reflection;
using RecompOne.Runtime.Events;

namespace Kf2.SaveStates;

/// <summary>
/// On a static field that remembers something about the running game from one frame to
/// the next: a position to smooth from, a model's cached mesh, who was hit last. A load
/// replaces the game, so the field goes back to what it was when the port started: a
/// value to its first value, a collection to empty, an array to its first contents.
/// Not for settings, nor for what the game's memory does not decide.
/// </summary>
[AttributeUsage(AttributeTargets.Field)]
public sealed class RememberedAttribute : Attribute;

/// <summary>Puts every <see cref="RememberedAttribute"/> field back when a state is
/// loaded, before any other listener or hook runs.</summary>
static class Forgetting
{
    const BindingFlags Statics = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;

    static readonly List<Action> _resets = [];

    public static void Install()
    {
        foreach (var f in Fields(typeof(Forgetting).Assembly)) _resets.Add(ResetOf(f));
        Event.AddListener<StateRestoredEvent>(_ =>
        {
            foreach (var reset in _resets) reset();
        });
    }

    public static IEnumerable<FieldInfo> Fields(Assembly a)
        => a.GetTypes().SelectMany(t => t.GetFields(Statics)).Where(f => f.IsDefined(typeof(RememberedAttribute)));

    static Action ResetOf(FieldInfo f)
    {
        var first = f.GetValue(null);
        if (!f.IsInitOnly && first is not Array) return () => f.SetValue(null, first);

        switch (first)
        {
            case Array live when f.FieldType.GetElementType()!.IsValueType:
                var was = (Array)live.Clone();
                return () =>
                {
                    f.SetValueIfOpen(live);
                    Array.Copy(was, live, was.Length);
                };
            case IDictionary d: return d.Clear;
            case IList l and not Array: return l.Clear;
            case not null when f.FieldType.GetMethod("Clear", Type.EmptyTypes) is { } clear:
                return () => clear.Invoke(first, null);
            default:
                throw new InvalidOperationException($"{f.DeclaringType}.{f.Name}: a {f.FieldType.Name} cannot be [Remembered]");
        }
    }

    /// <summary>An array field that may have been given a larger array since.</summary>
    static void SetValueIfOpen(this FieldInfo f, Array first)
    {
        if (!f.IsInitOnly) f.SetValue(null, first);
    }
}
