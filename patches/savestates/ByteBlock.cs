using System.IO;

namespace Kf2.SaveStates;

/// <summary>A companion's block, written and read with one small vocabulary.</summary>
static class ByteBlock
{
    public static byte[] Write(Action<BinaryWriter> body)
    {
        var s = new MemoryStream();
        using (var w = new BinaryWriter(s)) body(w);
        return s.ToArray();
    }

    public static BinaryReader Read(byte[] data) => new(new MemoryStream(data));
}
