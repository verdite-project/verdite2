using Kf2.SaveStates;

namespace Kf2.Remaster;

/// <summary>
/// The tile block as the area's loader copied it in, in a save state. A load runs no
/// loader, and the live block is not the area's identity once a door or a lift has
/// rewritten some of it; without this, the area before the load would stand in for it.
/// </summary>
sealed class IdentityState : IStateCompanion
{
    public string Name => "remaster.identity";
    public int Version => 1;

    public byte[] Capture()
    {
        var (print, block) = Identity.Loaded;
        if (print is not { } fp || block == null) return [];
        return ByteBlock.Write(w => { w.Write(fp); w.Write(block); });
    }

    public void Restore(byte[]? data)
    {
        if (data is not { Length: 8 + (int)Identity.TileBytes }) { Identity.Loaded = (null, null); return; }
        using var r = ByteBlock.Read(data);
        ulong fp = r.ReadUInt64();
        Identity.Loaded = (fp, r.ReadBytes((int)Identity.TileBytes));
    }
}
