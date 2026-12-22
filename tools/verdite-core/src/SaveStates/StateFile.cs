using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;

namespace Verdite.Core;

/// <summary>
/// One save state on disk: a short text header a menu can read alone, then named
/// blocks, then a hash of everything before it. It knows nothing of what the blocks
/// hold. Layout, little-endian:
///
/// <code>
///     "VERDSTAT"  u32 format
///     u32 n       n bytes of UTF-8, one key=value a line
///     u32 blocks  each: string name, u32 length, u32 packed, packed bytes (Deflate)
///     32 bytes    SHA-256 of all of the above
/// </code>
/// </summary>
public sealed class StateFile
{
    const int Format = 1;
    const int HashBytes = 32, MaxHeader = 1 << 16, MaxBlocks = 64, MaxBlock = 64 << 20;
    static readonly byte[] Magic = "VERDSTAT"u8.ToArray();

    public readonly Dictionary<string, string> Header = new(StringComparer.Ordinal);
    public readonly Dictionary<string, byte[]> Blocks = new(StringComparer.Ordinal);

    /// <summary>The file's bytes. Packs the blocks, so not for the game's thread.</summary>
    public byte[] Pack()
    {
        using var s = new MemoryStream();
        using (var w = new BinaryWriter(s, Encoding.UTF8, leaveOpen: true))
        {
            w.Write(Magic);
            w.Write(Format);
            var header = Encoding.UTF8.GetBytes(string.Join('\n', Header.Select(p => $"{p.Key}={OneLine(p.Value)}")));
            w.Write(header.Length);
            w.Write(header);
            w.Write(Blocks.Count);
            foreach (var (name, data) in Blocks)
            {
                var packed = Deflate(data);
                w.Write(name);
                w.Write(data.Length);
                w.Write(packed.Length);
                w.Write(packed);
            }
        }
        s.Write(SHA256.HashData(s.GetBuffer().AsSpan(0, (int)s.Length)));
        return s.ToArray();
    }

    /// <exception cref="InvalidDataException">It is not a state, is damaged, or is a
    /// later format's.</exception>
    public static StateFile Unpack(byte[] bytes)
    {
        try
        {
            using var s = new MemoryStream(bytes);
            using var r = new BinaryReader(s, Encoding.UTF8);
            var file = new StateFile();
            ReadHeader(r, file.Header);

            // Before anything is unpacked: a changed byte is a refusal, not a strange game.
            if (bytes.Length < HashBytes || !SHA256.HashData(bytes.AsSpan(0, bytes.Length - HashBytes))
                    .AsSpan().SequenceEqual(bytes.AsSpan(bytes.Length - HashBytes)))
                throw new InvalidDataException("the file is damaged");

            var blocks = r.ReadInt32();
            if (blocks is < 0 or > MaxBlocks) throw new InvalidDataException("the file is damaged");
            for (var i = 0; i < blocks; i++)
            {
                var name = r.ReadString();
                int length = r.ReadInt32(), packed = r.ReadInt32();
                if (length is < 0 or > MaxBlock || packed < 0 || packed > s.Length - s.Position)
                    throw new InvalidDataException("the file is damaged");
                file.Blocks[name] = Inflate(r.ReadBytes(packed), length);
            }
            return file;
        }
        catch (Exception e) when (e is EndOfStreamException or FormatException or ArgumentException)
        {
            throw new InvalidDataException("the file is damaged", e);
        }
    }

    /// <summary>The header alone, or null when the file is missing or not a state.</summary>
    public static IReadOnlyDictionary<string, string>? Peek(string path)
    {
        try
        {
            using var r = new BinaryReader(File.OpenRead(path), Encoding.UTF8);
            var header = new Dictionary<string, string>(StringComparer.Ordinal);
            ReadHeader(r, header);
            return header;
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException)
        {
            return null;
        }
    }

    static void ReadHeader(BinaryReader r, Dictionary<string, string> into)
    {
        if (!r.ReadBytes(Magic.Length).AsSpan().SequenceEqual(Magic)) throw new InvalidDataException("it is not a save state");
        var format = r.ReadInt32();
        if (format != Format) throw new InvalidDataException($"it was made by another version (format {format}, not {Format})");
        var length = r.ReadInt32();
        if (length is < 0 or > MaxHeader) throw new InvalidDataException("the file is damaged");
        foreach (var line in Encoding.UTF8.GetString(r.ReadBytes(length)).Split('\n'))
            if (line.IndexOf('=') is > 0 and var at) into[line[..at]] = line[(at + 1)..];
    }

    static string OneLine(string v) => v.Replace('\n', ' ').Replace('\r', ' ');

    static byte[] Deflate(byte[] data)
    {
        using var s = new MemoryStream();
        using (var z = new DeflateStream(s, CompressionLevel.Fastest, leaveOpen: true)) z.Write(data);
        return s.ToArray();
    }

    static byte[] Inflate(byte[] packed, int length)
    {
        var data = new byte[length];
        using var z = new DeflateStream(new MemoryStream(packed), CompressionMode.Decompress);
        z.ReadExactly(data);
        if (z.ReadByte() >= 0) throw new InvalidDataException("the file is damaged");
        return data;
    }
}
