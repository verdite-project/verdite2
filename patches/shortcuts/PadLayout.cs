using RecompOne.Runtime.Hardware;
using RecompOne.Runtime.Host;
using RecompOne.Runtime.Memory;

namespace Kf2.Shortcuts;

/// <summary>Which pad buttons act in the world while Shortcuts is on.</summary>
public enum PadScheme
{
    /// <summary>The game's own buttons, but for the d-pad, which is the hands'. Holyland's default.</summary>
    Original,
    /// <summary>R1 swings, L1 casts, Square uses the current hotkey.</summary>
    Modern,
    /// <summary>R2 swings, L2 casts, R1 is the action button (Cross too), L1 uses the current hotkey.</summary>
    ModernTriggers,
}

/// <summary>
/// The pad while Shortcuts is on, in the world. In every scheme the d-pad swaps hands and
/// cycles hotkeys (<see cref="Shortcuts"/> and <see cref="Hands"/> act on the presses
/// counted here) and Select uses the current hotkey, which <see cref="Shortcuts"/> does
/// for every device. <see cref="PadScheme.Original"/> leaves every other button the game's,
/// and the sticks to <see cref="Analog"/>'s own settings. In <see cref="PadScheme.Modern"/>
/// R1 swings (the game's Square, held as R1 is held, so a bow still draws), L1 casts (the
/// game's Triangle), Square uses the current hotkey, L2 and R2 do nothing, and Analog runs
/// twin-stick, since the shoulders no longer strafe or look. <see cref="PadScheme.ModernTriggers"/>
/// is the same idea with R2 to swing, L2 to cast, R1 as the game's Cross and L1 for the
/// hotkey; Square and Triangle do nothing there, as in Holyland.
///
/// Only the physical pad: its buttons are watched, unchanged, where the runtime polls
/// them (<see cref="HostWindow.PadButtons"/>, chained after whatever was there), and
/// only a real button counts: the default bindings put the left stick on the d-pad's
/// bits too, and a bit only a stick holds (<see cref="HostWindow.PadStickButtons"/>,
/// RecompOne 0125) is neither a press nor taken from the game, so the stick reads as it
/// does without Shortcuts. The game's pad word is rewritten in player control's pre-hook,
/// which runs only in the world. So menus, the keyboard (Space still attacks, A and D still
/// strafe), the mouse and every button the port presses itself keep their meaning.
///
/// Threads: <see cref="Observe"/> runs wherever the runtime polls (the game thread's
/// pad read and the host's present); <see cref="Rewrite"/> and <see cref="Take"/> on
/// the game thread; <see cref="Scheme"/> is set on either.
/// </summary>
static class PadLayout
{
    // The game's action masks, in the game's byte order.
    const uint MaskCross = 0x8006E568, MaskSquare = 0x8006E570, MaskTriangle = 0x8006E574;
    const uint MaskR1 = 0x8006E580, MaskR2 = 0x8006E584, MaskL1 = 0x8006E588, MaskL2 = 0x8006E58C;
    const uint MaskUp = 0x8006E590, MaskDown = 0x8006E594, MaskRight = 0x8006E598, MaskLeft = 0x8006E59C;
    const uint PadNow = 0x80199554;

    /// <summary>A press the layout gives a meaning of its own.</summary>
    public enum Press { UseHotkey, SwapWeapon, SwapSpell, NextHotkey, PreviousHotkey }

    /// <summary>One scheme: the buttons whose presses are the port's, the buttons the game
    /// never sees in the world, and the buttons that stand for another of the game's. The
    /// words are the action masks'.</summary>
    sealed record Layout((ushort Bit, Press Press)[] Presses, (ushort Bit, uint Mask)[] Taken, (ushort Bit, uint Mask)[] Given);

    static readonly (ushort Bit, Press Press)[] DpadPresses =
    [
        (Controller.Right, Press.SwapWeapon), (Controller.Left, Press.SwapSpell),
        (Controller.Down, Press.NextHotkey), (Controller.Up, Press.PreviousHotkey),
    ];

    static readonly (ushort Bit, uint Mask)[] Dpad =
    [
        (Controller.Up, MaskUp), (Controller.Down, MaskDown), (Controller.Left, MaskLeft), (Controller.Right, MaskRight),
    ];

    static readonly Layout Original = new(DpadPresses, Dpad, []);

    /// <summary>What both modern schemes take: the d-pad, Square and the shoulders.</summary>
    static readonly (ushort Bit, uint Mask)[] ModernTaken =
    [
        .. Dpad, (Controller.Square, MaskSquare), (Controller.L1, MaskL1), (Controller.R1, MaskR1),
        (Controller.L2, MaskL2), (Controller.R2, MaskR2),
    ];

    static readonly Layout Modern = new(
        [.. DpadPresses, (Controller.Square, Press.UseHotkey)],
        ModernTaken,
        [(Controller.R1, MaskSquare), (Controller.L1, MaskTriangle)]);

    static readonly Layout ModernTriggers = new(
        [.. DpadPresses, (Controller.L1, Press.UseHotkey)],
        [.. ModernTaken, (Controller.Triangle, MaskTriangle)],
        [(Controller.R2, MaskSquare), (Controller.L2, MaskTriangle), (Controller.R1, MaskCross)]);

    static Func<int, ushort, ushort>? _next;
    static volatile int _held;                       // port 0's real buttons held, active high, Controller's layout
    static readonly int[] _pressed = new int[Enum.GetValues<Press>().Length];

    static volatile PadScheme _scheme = PadScheme.Original;
    public static PadScheme Scheme { get => _scheme; set => _scheme = value; }

    static Layout Current => _scheme switch
    {
        PadScheme.Modern => Modern,
        PadScheme.ModernTriggers => ModernTriggers,
        _ => Original,
    };

    /// <summary>The shoulders are off movement, so it takes both sticks.</summary>
    public static bool NeedsBothSticks => _scheme != PadScheme.Original && Shortcuts.Live;

    public static void Install()
    {
        _next = HostWindow.PadButtons;
        HostWindow.PadButtons = Observe;
    }

    /// <summary>Counts each new press of a layout button; returns the buttons unchanged.</summary>
    static ushort Observe(int port, ushort buttons)
    {
        if (_next != null) buttons = _next(port, buttons);
        if (port != 0) return buttons;
        int held = ~buttons & 0xFFFF & ~HostWindow.PadStickButtons(port);
        int was = _held;
        _held = held;
        foreach (var (bit, press) in Current.Presses)
            if ((held & bit) != 0 && (was & bit) == 0) Interlocked.Increment(ref _pressed[(int)press]);
        return buttons;
    }

    /// <summary>The presses of <paramref name="press"/> since the last take; game thread.</summary>
    public static int Take(Press press) => Interlocked.Exchange(ref _pressed[(int)press], 0);

    /// <summary>Drops every counted press: a menu or a scene was in between.</summary>
    public static void Forget()
    {
        for (int i = 0; i < _pressed.Length; i++) Interlocked.Exchange(ref _pressed[i], 0);
    }

    /// <summary>The pad's buttons, in the game's pad word for this tick: the scheme's
    /// taken ones out, then the ones it gives another meaning in. Player control's pre-hook; game thread.</summary>
    public static void Rewrite(IMemory m)
    {
        int held = _held;
        if (held == 0) return;
        ushort now = m.ReadU16(PadNow), was = now;
        var layout = Current;
        foreach (var (bit, mask) in layout.Taken)
            if ((held & bit) != 0) now &= (ushort)~m.ReadU32(mask);
        foreach (var (bit, mask) in layout.Given)
            if ((held & bit) != 0) now |= (ushort)m.ReadU32(mask);
        if (now != was) m.WriteU16(PadNow, now);
    }
}
