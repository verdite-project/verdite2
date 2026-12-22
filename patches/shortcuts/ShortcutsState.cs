using Kf2.SaveStates;

namespace Kf2.Shortcuts;

/// <summary>The hands' slots put away, the hotkeys and the one selected, in a save state:
/// the game's memory holds only what is out.</summary>
sealed class ShortcutsState : IStateCompanion
{
    public string Name => "shortcuts";
    public int Version => 1;

    public byte[] Capture()
    {
        var (slots, hotkey) = Shortcuts.Kept();
        return ByteBlock.Write(w =>
        {
            w.Write((byte)slots.Length);
            foreach (var s in slots) { w.Write(s.Spell); w.Write(s.Item); }
            foreach (var hand in new[] { Hands.Right, Hands.Left }) { w.Write((byte)hand.Out); w.Write(hand.Away); }
            w.Write((byte)hotkey);
            w.Write(HandsIcons.Held());
        });
    }

    public void Restore(byte[]? data)
    {
        if (data == null) return;   // made without them: what is assigned now stays
        using var r = ByteBlock.Read(data);
        var slots = new Shortcuts.Slot[r.ReadByte()];
        for (int i = 0; i < slots.Length; i++) slots[i] = new Shortcuts.Slot { Spell = r.ReadByte(), Item = r.ReadByte() };
        var right = new Hands.Hand { Out = r.ReadByte() & 1, Away = r.ReadByte() };
        var left = new Hands.Hand { Out = r.ReadByte() & 1, Away = r.ReadByte() };
        Shortcuts.Keep(slots, r.ReadByte());
        Hands.Restore(right, left);
        HandsIcons.Hold(RecompOne.Runtime.Runtime.Mem!, r.ReadBytes(HandsIcons.SlotCount));
    }
}
