using System.Globalization;
using System.Security.Cryptography;
using RecompOne.Runtime.Memory;

namespace Kf2.SaveStates;

/// <summary>
/// A state's label: what the menu shows of it, and what this game must be for it to be
/// loaded at all. A state holds addresses on the disc, so it is for one pressing of the
/// game; the port's settings and its version may differ.
/// </summary>
static class StateHeader
{
    const uint Area = 0x8017E060, Level = 0x8019941C, MaxHp = 0x80199426, Hp = 0x80199428;
    const string Program = "GAME.EXE";

    static string? _disc;

    public static void Fill(Dictionary<string, string> h, IMemory m)
    {
        h["game"] = Verdite.Core.Game.Id;
        h["disc"] = Disc;
        h["layout"] = Layout;
        h["time"] = DateTimeOffset.UtcNow.ToUnixTimeSeconds().ToString(CultureInfo.InvariantCulture);
        h["map"] = m.ReadU8(Area).ToString(CultureInfo.InvariantCulture);
        h["level"] = m.ReadU8(Level).ToString(CultureInfo.InvariantCulture);
        h["hp"] = m.ReadU16(Hp).ToString(CultureInfo.InvariantCulture);
        h["maxhp"] = m.ReadU16(MaxHp).ToString(CultureInfo.InvariantCulture);
    }

    /// <exception cref="InvalidDataException">It is another game's or disc's.</exception>
    public static void Check(IReadOnlyDictionary<string, string> h)
    {
        Same("game", Verdite.Core.Game.Id, "it is another game's");
        Same("disc", Disc, "it was made with a different disc image");

        void Same(string key, string now, string otherwise)
        {
            if (h.GetValueOrDefault(key) != now) throw new InvalidDataException(otherwise);
        }
    }

    /// <summary>Whether the build that made it kept the port's own memory where this one does.</summary>
    public static bool SameLayout(IReadOnlyDictionary<string, string> h) => h.GetValueOrDefault("layout") == Layout;

    static string Layout => PrimBuffer.Relocated ? PrimBuffer.Layout : $"{RecompOne.Runtime.Runtime.RamSize:X}-stock";

    /// <summary>The game's program and where it is on the disc: the same program mastered
    /// elsewhere has its files at other places.</summary>
    static string Disc => _disc ??= ReadDisc();

    static string ReadDisc()
    {
        var fs = RecompOne.Runtime.Runtime.Cd!.Fs;
        var entry = fs.Enumerate().First(e => e.Path.Contains(Program, StringComparison.OrdinalIgnoreCase));
        return $"{entry.Lba}-{Convert.ToHexString(SHA256.HashData(fs.ReadFile(entry.Path)))[..16]}";
    }
}
