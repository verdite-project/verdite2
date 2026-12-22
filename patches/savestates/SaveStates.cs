using System.Collections.Concurrent;
using System.Diagnostics;
using RecompOne.Runtime.Context;
using RecompOne.Runtime.Events;
using RecompOne.Runtime.Host.Window;
using RecompOne.Runtime.Memory;
using RecompOne.Runtime.State;
using Silk.NET.Input;

namespace Kf2.SaveStates;

/// <summary>Player data the port keeps outside the game's memory and that belongs to the
/// moment a state is made (the Shortcuts' hands). It rides in the state as a block of
/// its own.</summary>
public interface IStateCompanion
{
    /// <summary>The block's name in the file. Never changes once shipped.</summary>
    string Name { get; }

    /// <summary>What <see cref="Capture"/> writes. Raise it when the bytes change.</summary>
    int Version { get; }

    byte[] Capture();

    /// <summary>The bytes of an older version as this one's, or null when they cannot be:
    /// the state then loads as one that has none. Touches nothing else.</summary>
    byte[]? Upgrade(byte[] data, int from) => null;

    /// <summary>Put it back, on the game's thread, after the machine. Null when the state
    /// has none: it was made before this existed, or without its mod.</summary>
    void Restore(byte[]? data);
}

/// <summary>
/// Save states: the whole emulated machine, held and put back at one point of the game's
/// main loop. See docs/SAVE_STATES.md for the four rules this keeps, which are why a
/// load cannot leave the player beside the minecart or under the floor:
///
/// <list type="number">
/// <item>a state is the whole machine or nothing, and a load runs none of the game's own
/// loading;</item>
/// <item>both happen only at the top of the main loop, on a world tick
/// (<see cref="SafePoint"/>);</item>
/// <item>nothing the port remembered from before a load survives it
/// (<see cref="RememberedAttribute"/>);</item>
/// <item>forgetting that for a new patch fails a check (<see cref="StateCensus"/>).</item>
/// </list>
///
///     KF2_STATES=0          off: no keys, no page, no hook
///     KF2_STATE_AUDIT=1     run the census at boot and exit, 0 when it passes
///
/// Requests may come from any thread; the work is the game thread's.
/// </summary>
public static class SaveStates
{
    /// <summary>How long a save waits for the game's loop before it says it cannot.</summary>
    const int SaveWaitMs = 1000;

    const string MachineBlock = "machine";
    const string SlotKey = "kf2.states.slot";

    sealed record SaveRequest(int Slot, long AtMs);
    sealed record LoadRequest(StatePlace Place, Task<StateFile> File, long AtMs) { public bool Told; }

    static readonly List<IStateCompanion> _companions = [];
    static volatile SaveRequest? _save;
    static volatile LoadRequest? _load;
    static string _waitingFor = "";

    /// <summary>The states on disk.</summary>
    public static readonly StateStore Store = new(Path.GetFullPath(Verdite.Core.Game.Env("STATES_DIR") is { Length: > 0 } d ? d : "states"));

    public static bool Enabled { get; private set; } = true;

    /// <summary>The slot the keys use.</summary>
    public static int Slot { get; private set; }

    /// <summary>The last thing that happened, for the page and the shell.</summary>
    public static string Status { get; private set; } = "";

    /// <summary>States made and put back this session, and requests that failed.</summary>
    public static int Saves { get; private set; }
    public static int Loads { get; private set; }
    public static int Failures { get; private set; }

    /// <summary>What the last capture and the last restore cost the game's thread.</summary>
    public static double CaptureMs { get; private set; }
    public static double RestoreMs { get; private set; }

    /// <summary>The state to go back to on death: the last one made or loaded, unless the
    /// memory card has been used since. Null when the card is newer.</summary>
    public static StatePlace? LastUsed { get; private set; }

    /// <summary>Whether a load is waiting, which <see cref="TitleLoad"/> answers from the title.</summary>
    internal static bool LoadWaiting => _load is { File.IsCompleted: true };

    public static void Configure(string? on)
    {
        if (on?.Trim().ToLowerInvariant() is "0" or "off" or "false" or "no") Enabled = false;
    }

    /// <summary>Carry some of the port's own player data in every state.</summary>
    public static void Register(IStateCompanion companion)
    {
        lock (_companions)
        {
            _companions.RemoveAll(c => c.Name == companion.Name);
            _companions.Add(companion);
        }
    }

    public static void Unregister(IStateCompanion companion)
    {
        lock (_companions) _companions.Remove(companion);
    }

    public static void Install()
    {
        if (!Enabled) return;
        SafePoint.Install(AtLoopTop);
        TitleLoad.Install();
        CardWatch.Install(() => LastUsed = null);
        Forgetting.Install();
        StateShell.Install();
        Event.AddListener<RuntimeReadyEvent>(_ =>
            Slot = Math.Clamp(RecompOne.Runtime.Runtime.View.GetInt(SlotKey, 0), 0, StateStore.Slots - 1));
        Event.AddListener<KeyboardEvent>(OnKey);
        FramePacing.Boundary += WhileWaiting;
        AppDomain.CurrentDomain.ProcessExit += (_, _) => Store.Finish();
    }

    static void OnKey(KeyboardEvent e)
    {
        if (!e.Pressed || e.Repeat || PopupManager.AnyOpen || HotkeyGate.Typing || Shifted()) return;
        if (e.Key == (int)Key.F2) RequestSave(Slot);
        else if (e.Key == (int)Key.F4) RequestLoad(StatePlace.Slot(Slot));
    }

    /// <summary>Shift with these keys belongs to the debug mod.</summary>
    static bool Shifted() => ImGuiNET.ImGui.GetCurrentContext() != nint.Zero && ImGuiNET.ImGui.GetIO().KeyShift;

    public static void SetSlot(int slot)
    {
        Slot = Math.Clamp(slot, 0, StateStore.Slots - 1);
        Settings.PatchSettings.Set(SlotKey, Slot);
    }

    // ---- asking ----------------------------------------------------------------

    /// <summary>Make a state in a slot at the next chance. One is refused, with a message,
    /// when none comes within a second: a menu or a conversation is open.</summary>
    public static void RequestSave(int slot)
    {
        if (!Enabled) return;
        if (!SafePoint.InGame) { Fail("Save state", "There is nothing to save yet."); return; }
        _save = new SaveRequest(slot, Environment.TickCount64);
    }

    /// <summary>Put a state back at the next chance, however long that takes. The file is
    /// read and checked meanwhile; one that will not do leaves the game as it is.</summary>
    public static void RequestLoad(StatePlace place)
    {
        if (!Enabled) return;
        if (Store.Info(place) == null)
        {
            // It may be the one being written.
            Store.Finish();
            if (Store.Info(place) == null) { Fail("Load state", $"{Name(place)} is empty."); return; }
        }
        _save = null;
        _load = new LoadRequest(place, Task.Run(() => Store.Load(place)), Environment.TickCount64);
    }

    static string Name(StatePlace p) => p.InHistory ? "That earlier save" : $"Slot {p.Number}";

    // ---- at the safe point --------------------------------------------------------

    /// <summary>The top of the main loop, before anything else runs there.</summary>
    static void AtLoopTop(CpuContext c, IMemory m)
    {
        Answer(m);
        StateShell.AtLoopTop(m);
    }

    static void Answer(IMemory m)
    {
        if (_save == null && _load == null) return;
        // An in-between frame has nothing the game computed: a state is a tick's.
        if (!FramePacing.TickedThisFrame) { _waitingFor = "the world is paused"; return; }
        if (MachineState.Busy() is { } why) { _waitingFor = why; return; }

        if (_load is { File.IsCompleted: true } load)
        {
            _load = null;
            Load(load, m);
        }
        else if (_save is { } save)
        {
            _save = null;
            Save(save.Slot, m);
        }
    }

    /// <summary>For the check, which is already at the safe point: at once, or a throw.</summary>
    internal static void SaveNow(int slot, IMemory m)
    {
        if (MachineState.Busy() is { } why) throw new InvalidOperationException(why);
        Save(slot, m);
    }

    internal static void LoadNow(int slot, IMemory m)
    {
        if (MachineState.Busy() is { } why) throw new InvalidOperationException(why);
        var place = StatePlace.Slot(slot);
        _load = null;   // a death's, asked for a moment ago
        Load(new LoadRequest(place, Task.Run(() => Store.Load(place)), 0), m);
    }

    static void Save(int slot, IMemory m)
    {
        try
        {
            var file = Capture(m);
            Store.Save(slot, file, e =>
            {
                if (e == null) Tell("Save state", $"Saved to slot {slot}.");
                else Fail("Save state", $"The file could not be written: {e.Message}");
            });
            if (AutoReload.Alive(m)) LastUsed = StatePlace.Slot(slot);
            Saves++;
        }
        catch (Exception e)
        {
            Console.Error.WriteLine($"[KF2] states: {e}");
            Fail("Save state", $"That did not work: {e.Message}");
        }
    }

    /// <summary>The machine as the game left it, without what the port has written into it.</summary>
    internal static StateFile Capture(IMemory m)
    {
        var from = Stopwatch.GetTimestamp();
        var file = new StateFile();
        StateHeader.Fill(file.Header, m);
        GuestEdits.Without(m, () => file.Blocks[MachineBlock] = MachineState.Capture());
        foreach (var c in Companions()) file.Blocks[c.Name] = [.. BitConverter.GetBytes(c.Version), .. c.Capture()];
        CaptureMs = Stopwatch.GetElapsedTime(from).TotalMilliseconds;
        return file;
    }

    static void Load(LoadRequest load, IMemory m)
    {
        StateFile file;
        MachineState.Parsed machine;
        (IStateCompanion, byte[]?)[] companions;
        try
        {
            // Everything that can refuse, before anything is touched.
            file = load.File.GetAwaiter().GetResult();
            StateHeader.Check(file.Header);
            if (!file.Blocks.TryGetValue(MachineBlock, out var bytes)) throw new InvalidDataException("the file is damaged");
            machine = MachineState.Parse(bytes, StateHeader.SameLayout(file.Header) ? null : PrimBuffer.Fit);
            companions = [.. Companions().Select(c => (c, BlockOf(c, file)))];
        }
        catch (Exception e)
        {
            if (LastUsed == load.Place) LastUsed = null;
            Fail("Load state", $"{Name(load.Place)} was not loaded: {e.Message}.");
            return;
        }

        Restore(machine, companions, m);
        LastUsed = AutoReload.Alive(m) ? load.Place : null;
        Loads++;
        Tell("Load state", $"{Name(load.Place)} loaded.");
    }

    /// <summary>A companion's bytes as its present version reads them, or null.</summary>
    static byte[]? BlockOf(IStateCompanion c, StateFile file)
    {
        if (!file.Blocks.TryGetValue(c.Name, out var block)) return null;
        int version = BitConverter.ToInt32(block);
        var data = block[sizeof(int)..];
        if (version == c.Version) return data;
        return version < c.Version ? c.Upgrade(data, version) : null;
    }

    static void Restore(MachineState.Parsed machine, (IStateCompanion Owner, byte[]? Data)[] companions, IMemory m)
    {
        var from = Stopwatch.GetTimestamp();
        MachineState.Restore(machine);   // raises StateRestoredEvent, where the port forgets
        FramePacing.RestartOnTick();
        foreach (var (owner, data) in companions) owner.Restore(data);
        GuestEdits.Apply(m);
        RestoreMs = Stopwatch.GetElapsedTime(from).TotalMilliseconds;
    }

    internal static IStateCompanion[] Companions()
    {
        lock (_companions) return [.. _companions];
    }

    // ---- while waiting -----------------------------------------------------------

    /// <summary>Every frame, menus included: a save that cannot happen says so, and a
    /// load that has to wait says what for.</summary>
    static void WhileWaiting()
    {
        var now = Environment.TickCount64;
        if (_save is { } save && now - save.AtMs > SaveWaitMs)
        {
            _save = null;
            Fail("Save state", SafePoint.Fresh ? $"Not now: {_waitingFor}." : "Not now: close this first.");
        }
        if (_load is { Told: false } load && now - load.AtMs > SaveWaitMs && SafePoint.InGame && !SafePoint.Fresh)
        {
            load.Told = true;
            Tell("Load state", "It loads when you close this.");
        }
    }

    static void Tell(string title, string text)
    {
        Status = text;
        Console.WriteLine($"[KF2] states: {text}");
        ToastNotifications.ShowText(title, text);
    }

    static void Fail(string title, string text)
    {
        Failures++;
        Tell(title, text);
    }
}
