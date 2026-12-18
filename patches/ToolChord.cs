using Silk.NET.Input;
using HostWindow = RecompOne.Runtime.Host.HostWindow;

namespace Kf2;

/// <summary>
/// The chord that opens one of the port's tool windows: Ctrl+Shift and a letter
/// (Ctrl+Shift+F the frame viewer, Ctrl+Shift+E the remaster editor). Shift alone
/// was the chord once, and it is held in play: the shipped layout puts Select on
/// Right Shift and Use on F, so Select then Use opened the frame viewer, and a
/// player who runs on Shift opened the editor with Shift+E (#82). No layout binds
/// Ctrl and Shift together. See "Tool windows take Ctrl+Shift" in
/// docs/PATCHES_AND_MODS.md.
/// </summary>
public static class ToolChord
{
    /// <summary>Both modifiers are down, either side of the keyboard.</summary>
    public static bool Held() =>
        (HostWindow.IsKeyDown(Key.ShiftLeft) || HostWindow.IsKeyDown(Key.ShiftRight)) &&
        (HostWindow.IsKeyDown(Key.ControlLeft) || HostWindow.IsKeyDown(Key.ControlRight));
}
