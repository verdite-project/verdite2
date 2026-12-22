using System.Reflection;
using RecompOne.Runtime.Assets.Textures;
using RecompOne.Runtime.Assets.Xa;
using RecompOne.Runtime.Bios;
using RecompOne.Runtime.Context;
using RecompOne.Runtime.Dispatch;
using RecompOne.Runtime.Events;
using RecompOne.Runtime.Hardware;
using RecompOne.Runtime.Memory;
using RecompOne.Runtime.Sdk;

namespace RecompOne.Runtime.State;

/// <summary>
/// 0134. The whole emulated machine as bytes, and back.
///
/// <para>It holds everything the game's run depends on: guest RAM, the scratchpad and
/// the hardware registers, the CPU and the GTE, VRAM, the sound unit, the drive, the
/// BIOS and library state the runtime keeps for the game, and which overlays are
/// resident. It does not hold the host's side (window, sound device, settings, memory
/// card files) or anything derived from the game, which is dropped on
/// <see cref="StateRestoredEvent"/>.</para>
///
/// <para>Every field is stored under its name with its shape, so a later build can still
/// read it: <see cref="StateUpgrades"/> says what became of the ones that changed.</para>
///
/// <para>**The caller owns the host stack.** Recompiled functions are C# calls, so a
/// state is only true at a place in the code the caller can come back to: take it and
/// put it back at the same one, on the game's thread, with <see cref="Busy"/> null.</para>
/// </summary>
public static class MachineState
{
    /// <summary>A state read whole and checked against this machine, not yet in place.</summary>
    public sealed class Parsed
    {
        internal readonly List<(StatePart Part, object? Target, object?[] Values)> Parts = [];
        internal double ClockMs;
        internal byte[] Ram = [], Scratchpad = [], HwRegs = [];
        internal ushort[] Vram = [];
        internal string[] Overlays = [];
    }

    /// <summary>What a machine's bytes begin with.</summary>
    private const string Mark = "machine";

    private static StatePart[]? _parts;

    /// <summary>Whether a state holds this class: every field of it that is not skipped by name.</summary>
    public static bool Saves(Type t) => Parts.Any(p => p.Type == t);

    // What is left out of each, and nothing is that is not named: host objects,
    // settings, constant tables, caches keyed on nothing the state holds, counters.
    internal static StatePart[] Parts => _parts ??=
    [
        new(typeof(CpuContext), () => Runtime.Cpu),
        new(typeof(Interrupts), Static,
            "_reported2 SlowPolls Turbo"),
        new(typeof(Host.FrameClock), Static,
            "_fpsAccumMs _fpsFrames _frameMark _presentStartMs _presentFrames VSync LastFrameMs Fps PresentFps " +
            "_nextFrameMs _targetFps LastWaitMs _nextRefreshMs"),
        new(typeof(Timers), () => Runtime.Timers),
        new(typeof(Dma), () => Memory.DmaUnit,
            "_mem _gpu _spu _mdec _cd"),
        new(typeof(Sio0), () => Memory.SioUnit),
        new(typeof(Mdec), () => Runtime.Mdec),
        new(typeof(Gte), Static,
            "Unr _snapRt _snapTr _snapView _snapSerial _snapDirty FastLighting LightCache LightCacheHits LightCacheMisses " +
            "_light _lightGen"),
        new(typeof(Gpu), () => Runtime.Gpu,
            "Shadow Coverage Owner CoverTag Fragments _fifo _fifoSrc _hleLoad _hleLoadActive _hleLoadPos _hlePiece _readBuf " +
            "_primOpacity _zbuf _zGen _zClipLeft _zClipRight _zClipTop _zClipBottom _lastDepthMean"),
        new(typeof(VramTracker), Static,
            "_gen _gpuDirty _clock"),
        new(typeof(Spu), () => Runtime.Spu,
            "Stats _voiceGain _xaGain _xaL _xaR _wet"),
        new(typeof(XaAudio), Static,
            "Pos Neg"),
        new(typeof(Cdrom.CdController), () => Runtime.Cd,
            "_fs _m _dbgEvents _runs _sectorsRead"),
        new(typeof(LibCd), Static,
            "NeedsLoc _xaRun SectorsPerFrame _cddaBlock"),
        new(typeof(LibCdStream), Static,
            "_run"),
        new(typeof(LibEtc), Static,
            "BlockingVSync VBlankFromPoll VSyncCalls CaptureNextStack CapturedStack _advancing"),
        new(typeof(LibGpu), Static,
            "AutoPresents _videoMode"),
        new(typeof(LibApi), Static),
        new(typeof(LibPad), Static,
            "_rumbleSent _rumbleSentAt"),
        new(typeof(LibMcrd), Static,
            "_openCard"),
        new(typeof(LibPress), Static),
        new(typeof(BiosA), Static,
            "_fs _cd _openFiles _cardFiles _ff _ffIdx _ffCard"),
        new(typeof(BiosB), Static,
            "_tcbs _current"),
    ];

    /// <summary>What is no class's: the fields of the part <see cref="StoredMachine.Whole"/>.</summary>
    internal static readonly (string Name, Type Type)[] Whole =
    [
        ("Clock", typeof(double)), ("Ram", typeof(byte[])), ("Scratchpad", typeof(byte[])),
        ("HwRegs", typeof(byte[])), ("Vram", typeof(ushort[])), ("Overlays", typeof(string[])),
    ];

    private static object? Static() => null;
    private static PSMemory Memory => (PSMemory)Runtime.Mem!;

    /// <summary>Why the machine cannot be held just now, or null: something half done
    /// that lives on a host stack or thread, or a disc read that has not landed. It
    /// passes by itself; ask again a frame later.</summary>
    public static string? Busy()
    {
        if (Runtime.Cpu == null || Runtime.Mem is not PSMemory) return "no game is running";
        if (Interrupts.Busy) return "an interrupt is being served";
        if (BiosB.Threaded) return "a second thread of the game's is running";
        if (BiosA.FilesOpen) return "a file is open";
        if (Dispatcher.HasPending) return "code is being loaded";
        if (LibCdStream.Busy) return "a movie is playing";
        if (LibDs.Active) return "a disc stream is open";
        if (LibCd.Busy() is { } why) return why;
        if (Runtime.Cd is { Busy: true }) return "the drive is busy";
        if (Runtime.Gpu is { Busy: true }) return "a drawing command is half sent";
        return null;
    }

    /// <summary>Stop whatever the drive is in the middle of, for a program being left
    /// halfway for another that starts the drive afresh.</summary>
    public static void StopDrive()
    {
        LibCd.Reset();
        LibCdStream.Reset();
        XaRouter.Reset();
        XaAudio.Reset();
    }

    /// <summary>A hash of each part and of each 4 KB of RAM, to find where two runs part.</summary>
    public static IEnumerable<(string Name, ulong Hash)> Digest()
    {
        var mem = Memory;
        var found = new List<(string, ulong)>();
        var vram = new ushort[Gpu.VramWidth * Gpu.VramHeight];
        Runtime.Gpu!.ReadAllVram(vram);
        Still(() =>
        {
            foreach (var part in Parts)
            foreach (var f in part.Fields)
            {
                using var s = new MemoryStream();
                using var w = new BinaryWriter(s);
                StateCodec.Write(w, f.FieldType, f.GetValue(part.Target()));
                w.Flush();
                found.Add(($"{part.Name}.{StateCodec.PlainName(f)}", Hash(s.GetBuffer().AsSpan(0, (int)s.Length))));
            }
            for (var at = 0; at < mem.RamBuffer.Length; at += 0x1000)
                found.Add(($"ram.{at:X6}", Hash(mem.RamBuffer.AsSpan(at, 0x1000))));
            return true;
        });
        found.Add(("clock", Hash(BitConverter.GetBytes(GuestClock.NowMs))));
        found.Add(("scratchpad", Hash(mem.ScratchpadBuffer)));
        found.Add(("hwregs", Hash(mem.HwRegsBuffer)));
        found.Add(("vram", Hash(System.Runtime.InteropServices.MemoryMarshal.AsBytes(vram.AsSpan()))));
        found.Add(("overlays", Hash(System.Text.Encoding.UTF8.GetBytes(string.Join(' ', Dispatcher.ActiveNames)))));
        return found;

        static ulong Hash(ReadOnlySpan<byte> b) => BitConverter.ToUInt64(System.Security.Cryptography.SHA256.HashData(b));
    }

    /// <summary>Run with the threads that move the machine on (the mixer, the disc's
    /// audio) standing still.</summary>
    private static T Still<T>(Func<T> work)
    {
        lock (LibCd.DiscAudioGate)
        lock (Runtime.Spu!.Gate)
        lock (XaAudio.Gate)
            return work();
    }

    // ---- out -------------------------------------------------------------------

    public static byte[] Capture()
    {
        if (Busy() is { } why) throw new InvalidOperationException($"save state: {why}");
        var vram = new ushort[Gpu.VramWidth * Gpu.VramHeight];
        Runtime.Gpu!.ReadAllVram(vram);
        return Still(() => Write(vram));
    }

    private static byte[] Write(ushort[] vram)
    {
        var mem = Memory;
        using var s = new MemoryStream(mem.RamBuffer.Length + (4 << 20));
        using var w = new BinaryWriter(s);

        w.Write(Mark);
        w.Write(StateUpgrades.Version);
        w.Write(Parts.Length + 1);
        w.Write(StoredMachine.Whole);
        w.Write(Whole.Length);
        object[] whole = [GuestClock.NowMs, mem.RamBuffer, mem.ScratchpadBuffer, mem.HwRegsBuffer, vram, Dispatcher.ActiveNames];
        foreach (var ((name, type), v) in Whole.Zip(whole)) Field(w, name, type, v);
        foreach (var part in Parts)
        {
            var target = part.Target();
            w.Write(part.Name);
            w.Write(part.Fields.Length);
            foreach (var f in part.Fields) Field(w, StateCodec.PlainName(f), f.FieldType, f.GetValue(target));
        }
        w.Flush();
        return s.ToArray();

        static void Field(BinaryWriter w, string name, Type t, object? v)
        {
            w.Write(name);
            w.Write(StateShape.TextOf(t));
            StateCodec.Write(w, t, v);
        }
    }

    // ---- in --------------------------------------------------------------------

    /// <summary>Read a state whole, from this build or an older one, and check that it fits.
    /// Touches nothing.</summary>
    /// <param name="fit">What the game's port has to change in it first: its own memory,
    /// laid out otherwise by the build that wrote it.</param>
    /// <exception cref="InvalidDataException">It is damaged or another machine's.</exception>
    public static Parsed Parse(byte[] bytes, Action<StoredMachine>? fit = null)
    {
        try
        {
            var stored = Read(bytes);
            StateUpgrades.Apply(stored);
            fit?.Invoke(stored);
            return Bind(stored);
        }
        catch (Exception e) when (e is EndOfStreamException or IOException or FormatException or ArgumentException
                                      or InvalidCastException or NullReferenceException or KeyNotFoundException)
        {
            throw new InvalidDataException($"the state is damaged ({e.Message})", e);
        }
    }

    private static StoredMachine Read(byte[] bytes)
    {
        using var s = new MemoryStream(bytes);
        using var r = new BinaryReader(s);
        if (r.ReadString() != Mark) throw new InvalidDataException("the state is damaged (it is no machine)");
        var state = new StoredMachine { Version = r.ReadInt32() };

        var shapes = new Dictionary<string, StateShape>(StringComparer.Ordinal);
        for (var parts = r.ReadInt32(); parts > 0; parts--)
        {
            var part = new StoredObject();
            state.Parts.Add(r.ReadString(), part);
            for (var fields = r.ReadInt32(); fields > 0; fields--)
            {
                string name = r.ReadString(), text = r.ReadString();
                if (!shapes.TryGetValue(text, out var shape)) shapes[text] = shape = StateShape.Parse(text);
                part.Add(name, StateCodec.Read(r, shape));
            }
        }
        if (s.Position != s.Length) throw new InvalidDataException("there is more in it than there should be");
        return state;
    }

    /// <summary>The stored values as this build's, every one of which must be there.</summary>
    private static Parsed Bind(StoredMachine from)
    {
        var state = BindParts(from);
        var mem = Memory;
        var whole = from.Parts[StoredMachine.Whole];
        state.ClockMs = (double)whole["Clock"]!;
        if (!double.IsFinite(state.ClockMs)) throw new InvalidDataException("its clock is not a time");
        state.Ram = Sized<byte>("Ram", mem.RamBuffer.Length);
        state.Scratchpad = Sized<byte>("Scratchpad", mem.ScratchpadBuffer.Length);
        state.HwRegs = Sized<byte>("HwRegs", mem.HwRegsBuffer.Length);
        state.Vram = Sized<ushort>("Vram", Gpu.VramWidth * Gpu.VramHeight);
        state.Overlays = from.Overlays;
        foreach (var name in state.Overlays)
            if (!Dispatcher.IsRegistered(name)) throw new InvalidDataException($"it needs code this build does not have ({name})");
        return state;

        T[] Sized<T>(string field, int length)
            => whole[field] is T[] a && a.Length == length ? a : throw new InvalidDataException($"its {field} is the wrong size");
    }

    /// <summary>The classes' half of <see cref="Bind"/>, which needs no game running.</summary>
    internal static Parsed BindParts(StoredMachine from)
    {
        var state = new Parsed();
        foreach (var part in Parts)
        {
            if (!from.Parts.TryGetValue(part.Name, out var stored))
                throw new InvalidDataException($"it was made by another version of the port ({part.Name})");
            var target = part.Target();
            state.Parts.Add((part, target, [.. part.Fields.Select(f => StateCodec.Bind(f, target, stored, part.Name))]));
        }
        return state;
    }

    /// <summary>Put a state in place of the running machine and tell everyone.</summary>
    public static void Restore(Parsed state)
    {
        if (Busy() is { } why) throw new InvalidOperationException($"save state: {why}");
        var mem = Memory;

        var added = Still(() =>
        {
            GuestClock.Set(state.ClockMs);
            state.Ram.CopyTo(mem.RamBuffer, 0);
            state.Scratchpad.CopyTo(mem.ScratchpadBuffer, 0);
            state.HwRegs.CopyTo(mem.HwRegsBuffer, 0);
            foreach (var (part, target, values) in state.Parts)
                for (var i = 0; i < values.Length; i++)
                {
                    var f = part.Fields[i];
                    StateCodec.Assign(f, target, values[i]);
                }
            XaRouter.Reset();
            return Dispatcher.Restore(state.Overlays);
        });

        Runtime.Gpu!.WriteAllVram(state.Vram);
        Gte.ForgetCaches();
        GteVertexMap.Forget();
        LibCd.AfterRestore();

        foreach (var name in added) Dispatcher.RaiseLoaded(name);
        Event.Dispatch(new StateRestoredEvent { Context = Runtime.Cpu!, Memory = mem });
    }
}
