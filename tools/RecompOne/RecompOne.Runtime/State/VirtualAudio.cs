namespace RecompOne.Runtime.State;

/// <summary>
/// 0134. The sound of a run on <see cref="GuestClock.Virtual"/>: no device and no
/// threads, a frame's worth of disc audio and mixing on the game's thread per present,
/// and a running hash of what would have been heard.
/// </summary>
public static class VirtualAudio
{
    private const int Rate = 44100;
    private static short[] _mix = [];

    /// <summary>FNV-1a over the samples of the last frame mixed.</summary>
    public static ulong FrameHash { get; private set; }

    internal static void Frame(Spu? spu)
    {
        Sdk.LibCd.PumpDiscAudioNow();
        if (spu == null) return;

        var frames = (int)(GuestClock.VirtualFrameMs * Rate / 1000.0);
        if (_mix.Length != frames * 2) _mix = new short[frames * 2];
        spu.Mix(_mix, frames);

        var hash = 14695981039346656037ul;
        foreach (var s in _mix) hash = (hash ^ (ushort)s) * 1099511628211ul;
        FrameHash = hash;
    }
}
