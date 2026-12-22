using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using RecompOne.Runtime.Context;
using RecompOne.Runtime.Memory;
using RecompOne.Runtime.Modding;
using RecompOne.Runtime.State;

namespace Kf2.SaveStates;

/// <summary>
/// The shell's <c>states</c> verb, and the trace <c>scripts/state_check.py</c>
/// compares runs with.
///
///     KF2_STATE_TRACE=FILE      a line for each world tick: its number and a hash of every
///                               part of the machine, at the loop's top
///     KF2_STATE_WATCH=A,B       and these words of guest RAM, by hex address
///     KF2_STATE_LOAD=SLOT       load this from the title, and count ticks from there
///     KF2_STATE_SCRIPT=...      requests at given ticks, "0:hold:Up 90:hold:
///                               200:save:2 300:end"
/// </summary>
static class StateShell
{
    /// <summary>One scripted step, at the first loop top on or after its tick.</summary>
    readonly record struct Step(long Tick, string What, string Arg);

    const uint SpellByte = 0x801994AB, MaxMp = 0x8019942A, Mp = 0x8019942C;

    static readonly Queue<Step> _script = new();
    static StreamWriter? _trace;
    static uint[] _watch = [];   // words written out in the trace as they are
    static long _tick = -1;
    static bool _afterLoad;   // ticks count from KF2_STATE_LOAD's, not from the new game under it
    static int _warp = -1;
    static bool _queued;
    static ushort _held;   // Controller bits the script holds down

    /// <summary>Frames a pulsed button is down, then up, or the pad reads that count as one:
    /// some menus wait for a release without drawing. And how many frames without the main
    /// loop mean the pulse has opened something.</summary>
    const int PulseFrames = 12, ReadsAFrame = 500, AwayFrames = 3;
    static ushort _pulse;
    static long _pulseFrame, _loopFrame, _reads;
    static bool _away;

    public static void Install()
    {
        AgentServer.FastVerbs["states"] = Verb;
        foreach (var part in (Verdite.Core.Game.Env("STATE_SCRIPT") ?? "").Split(' ', StringSplitOptions.RemoveEmptyEntries))
        {
            var p = part.Split(':');
            _script.Enqueue(new Step(long.Parse(p[0], CultureInfo.InvariantCulture), p[1], p.Length > 2 ? p[2] : ""));
        }
        if (Verdite.Core.Game.Env("STATE_TRACE") is { Length: > 0 } path) _trace = new StreamWriter(path);
        _watch = [.. (Verdite.Core.Game.Env("STATE_WATCH") ?? "").Split(',', StringSplitOptions.RemoveEmptyEntries).Select(a => Convert.ToUInt32(a, 16))];
        AskAtStart();
        if (_script.Count == 0) return;
        HookAttach.OnOverlayLoad("state script", Attach);
        FramePacing.Boundary += () => { if (_pulse != 0) PulseOn(); };
        RecompOne.Runtime.Events.Event.AddListener<RecompOne.Runtime.Events.PadReadEvent>(e =>
        {
            if (_pulse != 0 && ++_reads % ReadsAFrame == 0) PulseOn();
            // Active low, the two button bytes swapped from Controller's layout.
            var down = _pulseFrame / PulseFrames % 2 == 0 ? (ushort)(_held | _pulse) : _held;
            if (e.Port == 0) e.Buttons &= (ushort)~(ushort)((down >> 8) | (down << 8));
        });
    }

    static void PulseOn()
    {
        _pulseFrame++;
        _away |= _pulseFrame - _loopFrame > AwayFrames;
    }

    /// <summary>Ask for KF2_STATE_LOAD's state, once the store and the title's hooks are up.</summary>
    static void AskAtStart()
    {
        if (!int.TryParse(Verdite.Core.Game.Env("STATE_LOAD"), CultureInfo.InvariantCulture, out var slot)) return;
        _afterLoad = true;
        SaveStates.RequestLoad(StatePlace.Slot(slot));
    }

    /// <summary>The loop's top, after any request is answered.</summary>
    public static void AtLoopTop(IMemory m)
    {
        if (!FramePacing.TickedThisFrame || (_trace == null && _script.Count == 0)) return;
        if (_afterLoad && SaveStates.Loads == 0) return;
        _tick++;
        _loopFrame = _pulseFrame;
        if (_away) { _pulse = 0; _away = false; Console.WriteLine($"[KF2] states: tick {_tick}: back in the loop"); }
        Trace();
        while (_script.TryPeek(out var step) && step.Tick <= _tick)
        {
            _script.Dequeue();
            try
            {
                Run(step, m);
            }
            catch (Exception e)
            {
                Console.Error.WriteLine($"[KF2] states: tick {_tick}: {step.What} {step.Arg} failed: {e}");
                Environment.Exit(3);
            }
        }
    }

    static void Trace()
    {
        if (_trace == null) return;
        var m = RecompOne.Runtime.Runtime.Mem!;
        var words = _watch.Select(a => $"@{a:X8}={m.ReadU32(a):x8}");
        var parts = MachineState.Digest().Select(d => $"{d.Name}={d.Hash:x}");
        _trace.WriteLine($"{_tick} {string.Join(' ', words.Concat(parts))}");
    }

    static bool Attach()
    {
        SymbolRegistry.Build();
        var stage3 = SymbolRegistry.Resolve("game", null, 0x8002A550);
        if (stage3 == null) return false;
        _queued |= HookManager.AddPost(SafePoint.Self, stage3, typeof(StateShell).GetMethod(nameof(AfterPlayerStage))!);
        HookManager.Commit();
        return _queued && HookAttach.Installed(stage3);
    }

    /// <summary>A scripted warp, where the game itself may change area.</summary>
    public static void AfterPlayerStage(CpuContext c, IMemory m)
    {
        if (_warp < 0) return;
        if (AreaWarp.TryRun(c, m, _warp) is { } why) Console.Error.WriteLine($"[KF2] states: no warp: {why}");
        _warp = -1;
    }

    static void Run(Step step, IMemory m)
    {
        Console.WriteLine($"[KF2] states: tick {_tick}: {step.What} {step.Arg}");
        var parts = step.Arg.Split(',');
        switch (step.What)
        {
            case "save": SaveStates.RequestSave(int.Parse(step.Arg, CultureInfo.InvariantCulture)); break;
            case "load": SaveStates.RequestLoad(StatePlace.Slot(int.Parse(step.Arg, CultureInfo.InvariantCulture))); break;
            case "hold": _held = (ushort)parts.Sum(b => AgentServer.ButtonBit(b)); break;
            // Pressed again and again until it has opened something and closed it: a menu holds
            // the main loop, so no step of the script runs in one.
            case "pulse": _pulse = AgentServer.ButtonBit(step.Arg); _pulseFrame = _loopFrame = 0; _away = false; break;
            case "spell":
                m.WriteU8(SpellByte, byte.Parse(step.Arg, CultureInfo.InvariantCulture));
                m.WriteU16(Mp, m.ReadU16(MaxMp));
                break;
            // Done here and now, for a check that counts ticks.
            case "savenow": SaveStates.SaveNow(int.Parse(step.Arg, CultureInfo.InvariantCulture), m); break;
            case "loadnow":
                var loads = SaveStates.Loads;
                SaveStates.LoadNow(int.Parse(step.Arg, CultureInfo.InvariantCulture), m);
                if (SaveStates.Loads == loads) break;   // refused: the game goes on, and so does its trace
                _trace?.WriteLine("mark");
                Trace();
                break;
            case "warp": _warp = int.Parse(step.Arg, CultureInfo.InvariantCulture); break;
            case "goto": Console.WriteLine($"[KF2] states: {AgentServer.DoGoto(step.Arg.Replace(',', ' '))}"); break;
            case "freeze": AgentServer.DoPause("on"); break;   // for a picture of this tick
            case "kill": AutoReload.Simulate(); break;
            case "ram": File.WriteAllBytes(step.Arg, ((PSMemory)m).Snapshot()); break;
            case "poke":
                m.WriteU32(Convert.ToUInt32(parts[0], 16), Convert.ToUInt32(parts[1], 16));
                break;
            case "end":
                _trace?.Flush();
                SaveStates.Store.Finish();
                Environment.Exit(0);
                break;
            default: Console.Error.WriteLine($"[KF2] states: no step '{step.What}'"); break;
        }
    }

    static string Verb(string arg)
    {
        var a = arg.Split(' ', StringSplitOptions.RemoveEmptyEntries);
        var slot = a.Length > 1 && int.TryParse(a[1], out var n) ? Math.Clamp(n, 0, StateStore.Slots - 1) : SaveStates.Slot;
        switch (a.FirstOrDefault() ?? "info")
        {
            case "info": break;
            case "save": SaveStates.RequestSave(slot); break;
            case "load": SaveStates.RequestLoad(StatePlace.Slot(slot)); break;
            case "earlier":
                var history = SaveStates.Store.History();
                if (slot >= history.Count) return "{\"ok\":false,\"error\":\"no such earlier save\"}";
                SaveStates.RequestLoad(history[slot]);
                break;
            default: return "{\"ok\":false,\"error\":\"states [info|save [slot]|load [slot]|earlier [n]]\"}";
        }
        return new StringBuilder("{\"ok\":true")
            .Append(CultureInfo.InvariantCulture, $",\"slot\":{SaveStates.Slot},\"saves\":{SaveStates.Saves},\"loads\":{SaveStates.Loads}")
            .Append(CultureInfo.InvariantCulture, $",\"failures\":{SaveStates.Failures},\"captureMs\":{SaveStates.CaptureMs:0.0},\"restoreMs\":{SaveStates.RestoreMs:0.0}")
            .Append(CultureInfo.InvariantCulture, $",\"history\":{SaveStates.Store.History().Count},\"inGame\":{(SafePoint.InGame ? "true" : "false")}")
            .Append(",\"status\":\"").Append(SaveStates.Status.Replace("\\", "\\\\").Replace("\"", "\\\"")).Append("\"}").ToString();
    }
}
