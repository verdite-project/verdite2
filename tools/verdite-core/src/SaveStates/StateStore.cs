using System.Globalization;

namespace Verdite.Core;

/// <summary>Where a state is kept: one of the slots, or an entry of the history.</summary>
public readonly record struct StatePlace(bool InHistory, int Number)
{
    public static StatePlace Slot(int n) => new(false, n);
    public static StatePlace History(int n) => new(true, n);
}

/// <summary>
/// A folder of save states: numbered slots, and a history every save also goes into,
/// thinned by <see cref="StateHistory"/>. Files are packed and written on a thread of
/// its own, each to a temporary name and then moved over the old one, so a crash or a
/// full disk leaves the state that was there. The header fields it reads itself are
/// <c>time</c> (Unix seconds) and <c>map</c>.
/// </summary>
public sealed class StateStore(string folder)
{
    public const int Slots = 10;
    const string Extension = ".state";

    readonly object _gate = new();
    Task _writing = Task.CompletedTask;

    string HistoryFolder => Path.Combine(folder, "history");

    string PathOf(StatePlace p) => p.InHistory
        ? Path.Combine(HistoryFolder, $"{p.Number:000000}{Extension}")
        : Path.Combine(folder, $"slot{p.Number}{Extension}");

    /// <summary>Queue a state for a slot and the history. The file is the store's from
    /// here on. <paramref name="done"/> runs on the writing thread, with what went wrong
    /// or null.</summary>
    public void Save(int slot, StateFile file, Action<Exception?> done)
    {
        lock (_gate)
            _writing = _writing.ContinueWith(_ =>
            {
                try
                {
                    Write(slot, file.Pack());
                    done(null);
                }
                catch (Exception e)
                {
                    done(e);
                }
            }, TaskScheduler.Default);
    }

    void Write(int slot, byte[] bytes)
    {
        Directory.CreateDirectory(HistoryFolder);
        Replace(PathOf(StatePlace.Slot(slot)), bytes);

        var numbers = HistoryNumbers();
        Replace(PathOf(StatePlace.History(numbers.Count == 0 ? 1 : numbers[0] + 1)), bytes);
        Thin();
    }

    static void Replace(string path, byte[] bytes)
    {
        var part = path + ".part";
        using (var f = File.Create(part))
        {
            f.Write(bytes);
            f.Flush(flushToDisk: true);
        }
        File.Move(part, path, overwrite: true);
    }

    void Thin()
    {
        var numbers = HistoryNumbers();
        var keep = StateHistory.Keep([.. numbers.Select(n => EntryOf(StatePlace.History(n)))]);
        for (var i = 0; i < keep.Length; i++)
            if (!keep[i]) File.Delete(PathOf(StatePlace.History(numbers[i])));
    }

    StateHistory.Entry EntryOf(StatePlace p)
    {
        var info = StateFile.Peek(PathOf(p));
        long.TryParse(info?.GetValueOrDefault("time"), CultureInfo.InvariantCulture, out var time);
        return new StateHistory.Entry(time, info?.GetValueOrDefault("map") ?? "");
    }

    List<int> HistoryNumbers()
    {
        if (!Directory.Exists(HistoryFolder)) return [];
        return
        [
            .. Directory.EnumerateFiles(HistoryFolder, "*" + Extension)
                .Select(f => int.TryParse(Path.GetFileNameWithoutExtension(f), NumberStyles.None, CultureInfo.InvariantCulture, out var n) ? n : 0)
                .Where(n => n > 0).OrderDescending(),
        ];
    }

    /// <summary>The history's places, newest first.</summary>
    public IReadOnlyList<StatePlace> History() => [.. HistoryNumbers().Select(StatePlace.History)];

    /// <summary>The place's header, or null when it holds no state.</summary>
    public IReadOnlyDictionary<string, string>? Info(StatePlace p) => StateFile.Peek(PathOf(p));

    /// <summary>When the place's file last changed, to know a cached header is stale.</summary>
    public DateTime Changed(StatePlace p) => File.GetLastWriteTimeUtc(PathOf(p));

    /// <summary>Read a state whole, after any write under way.</summary>
    /// <exception cref="InvalidDataException">It is damaged or not a state.</exception>
    /// <exception cref="IOException">There is none, or it cannot be read.</exception>
    public StateFile Load(StatePlace p)
    {
        Finish();
        return StateFile.Unpack(File.ReadAllBytes(PathOf(p)));
    }

    /// <summary>Wait for the writes queued so far, as the program must before it ends.</summary>
    public void Finish()
    {
        Task writing;
        lock (_gate) writing = _writing;
        writing.Wait();
    }
}
