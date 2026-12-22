using System.Diagnostics;

namespace RecompOne.Runtime.State;

/// <summary>
/// 0134. The time the emulated machine lives in: the vblank grid, the root counters and
/// the CD's audio pacing all read this one clock and keep deadlines on it. It runs with
/// the host's, and it is part of the machine: a save state holds it and a load sets it
/// back, so every deadline in the state is as far off as it was. Nothing of the host's
/// own (the present's pace, the window) may be kept on it.
///
/// <para><see cref="Virtual"/> replaces it with one that moves only when the game does
/// (a present, an interrupt poll), which makes a run repeatable: the same input gives
/// the same machine, tick for tick. For tests; nothing about it is real time.</para>
/// </summary>
public static class GuestClock
{
    private static readonly Stopwatch _host = Stopwatch.StartNew();
    private static double _virtualMs;
    private static double _baseMs;

    /// <summary>Set before the machine is made, or never.</summary>
    public static bool Virtual;

    /// <summary>What one present is worth in virtual time.</summary>
    public static double VirtualFrameMs = 1000.0 / 15.0;

    /// <summary>What one slow interrupt poll is worth: enough for a loop that waits
    /// for time without presenting to see it pass.</summary>
    private const double VirtualPollMs = 0.05;

    public static double NowMs => Virtual ? _virtualMs : _baseMs + _host.Elapsed.TotalMilliseconds;
    public static double NowSeconds => NowMs / 1000.0;

    /// <summary>Make it this time now.</summary>
    internal static void Set(double ms)
    {
        if (Virtual) _virtualMs = ms;
        else _baseMs = ms - _host.Elapsed.TotalMilliseconds;
    }

    internal static void Presented()
    {
        if (Virtual) _virtualMs += VirtualFrameMs;
    }

    internal static void Polled()
    {
        if (Virtual) _virtualMs += VirtualPollMs;
    }
}
