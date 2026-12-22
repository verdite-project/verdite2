using Verdite.Core;

namespace Kf2.SaveStates;

/// <summary>The parts of save states that need no game: the file's refusals and the
/// history's rule. Run with the census by <c>KF2_STATE_AUDIT=1</c>.</summary>
static class StateFormatCheck
{
    public static bool Run()
    {
        var wrong = Problems().ToList();
        foreach (var w in wrong) Console.Error.WriteLine($"[KF2] state audit: {w}");
        Console.WriteLine($"[KF2] state audit: file format and history rule, {wrong.Count} wrong");
        return wrong.Count == 0;
    }

    static IEnumerable<string> Problems()
    {
        var file = new StateFile();
        file.Header["map"] = "3";
        file.Blocks["a"] = [.. Enumerable.Range(0, 5000).Select(i => (byte)(i * i))];
        file.Blocks["empty"] = [];
        var bytes = file.Pack();

        var back = StateFile.Unpack(bytes);
        if (back.Header["map"] != "3" || !back.Blocks["a"].SequenceEqual(file.Blocks["a"]) || back.Blocks["empty"].Length != 0)
            yield return "a file does not read back as it was written";

        for (int at = 0; at < bytes.Length; at++)
            if (!Refused(Changed(bytes, at))) { yield return $"byte {at} of {bytes.Length} changed and the file was accepted"; break; }
        for (int length = 0; length < bytes.Length; length++)
            if (!Refused(bytes[..length])) { yield return $"cut to {length} of {bytes.Length} bytes and the file was accepted"; break; }

        // Ten seconds apart in one area: the newest three, and one a stretch before them.
        const long Now = 1_700_000_400;
        var steady = Kept(Enumerable.Range(0, 200).Select(i => new StateHistory.Entry(Now - i * 10, "1")));
        if (!steady.SequenceEqual([0, 1, 2, 61, 121, 181])) yield return $"a steady run keeps {string.Join(",", steady)}";
        // Hours apart: six stretches with a save in them, however long ago.
        if (Kept(Enumerable.Range(0, 20).Select(i => new StateHistory.Entry(Now - i * 7200, "1"))).Count != StateHistory.Spans)
            yield return "saves hours apart do not keep one a stretch";
        // The last in an area survives a burst of saves in the next.
        if (!Kept(Enumerable.Range(0, 9).Select(i => new StateHistory.Entry(Now - i, i < 8 ? "2" : "1"))).Contains(8))
            yield return "the last save in the area before is dropped";
    }

    static List<int> Kept(IEnumerable<StateHistory.Entry> newestFirst)
        => [.. StateHistory.Keep([.. newestFirst]).Index().Where(k => k.Item).Select(k => k.Index)];

    static byte[] Changed(byte[] bytes, int at)
    {
        var b = (byte[])bytes.Clone();
        b[at] ^= 0x40;
        return b;
    }

    static bool Refused(byte[] bytes)
    {
        try { StateFile.Unpack(bytes); return false; }
        catch (InvalidDataException) { return true; }
    }
}
