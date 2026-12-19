using System.Numerics;
using ImGuiNET;
using RecompOne.Runtime.Host;
using Silk.NET.Input;
using Kf2.Shortcuts;
using Sc = Kf2.Shortcuts.Shortcuts;

namespace Kf2.Settings;

/// <summary>
/// <see cref="Sc"/>'s settings, under Gameplay: the switch the mod had in the Mods panel,
/// the pad's buttons, the in-game labels, and a key for each hotkey and each hand.
/// Host thread. See "Shortcuts" in docs/PATCHES_AND_MODS.md.
/// </summary>
public sealed class ShortcutsPage : IPatchPage
{
    public string Id => "shortcuts";

    public string Title => "";

    public int Order => 28;

    public IReadOnlyList<string> Patches => ["kf2.shortcuts.port"];

    const float KeyWidth = 170f, NameColumn = 150f;

    public void Draw()
    {
        bool stoodDown = Sc.StoodDown;
        ImGui.BeginDisabled(stoodDown);

        bool on = Sc.Enabled;
        if (ImGui.Checkbox("Shortcuts", ref on))
        {
            Sc.Enabled = on;
            PatchSettings.Set(Sc.OnKey, on);
        }
        Tip(stoodDown
            ? "The Shortcuts mod is enabled in the Mods panel and does this itself."
            : "Souls-style hands and hotkeys: two weapons in the right hand, two attack spells in the left, five hotkeys, swapped with the d-pad.");

        if (on)
        {
            ImGui.Indent();
            DrawParts();
            ImGui.Unindent();
        }

        ImGui.EndDisabled();
    }

    static void DrawParts()
    {
        int pad = (int)PadLayout.Scheme;
        if (ImGui.Combo("Controller buttons", ref pad, "Original\0Modern\0Modern (triggers)\0"))
        {
            PadLayout.Scheme = (PadScheme)pad;
            PatchSettings.Set(Sc.PadKey, Sc.SchemeName(PadLayout.Scheme));
        }
        Tip("Original: the game's own buttons. Square attacks, Triangle casts, Select uses the current hotkey.\n" +
            "Modern: R1 attacks, L1 casts, Square uses the current hotkey.\n" +
            "Modern (triggers): R2 attacks, L2 casts, R1 is the action button (Cross too), L1 uses the current hotkey.\n" +
            "In the modern layouts the sticks move and look (3D controls are set aside).");
        PatchSettings.Note("In all three, d-pad Right and Left swap the weapon and the spell, and Down and Up step through the " +
                           "hotkeys. An empty slot is the bare hand, or no spell. Menus keep the pad as it was.");
        PatchSettings.Note("To assign: in Equipment, a weapon or an attack spell asks which of its hand's two slots it goes in " +
                           "after Yes; the Select button row (Hotkeys with keyboard labels) asks which hotkey. Hotkey 1 is the " +
                           "game's own Select shortcut.");

        int labels = Sc.KeyboardLabels ? 0 : 1;
        if (ImGui.Combo("In-game labels", ref labels, "Keyboard keys\0Controller buttons\0"))
        {
            Sc.KeyboardLabels = labels == 0;
            PatchSettings.Set(Sc.LabelsKey, Sc.KeyboardLabels ? "keyboard" : "controller");
        }
        Tip("Keyboard keys also renames the Equipment page's Select button row to Hotkeys.");

        bool fade = CrossFeedback.FadeWhenIdle;
        if (ImGui.Checkbox("Fade when idle", ref fade))
        {
            CrossFeedback.FadeWhenIdle = fade;
            PatchSettings.Set(Sc.FadeKey, fade);
        }
        Tip("The hands and hotkey cards fade to a quarter of their opacity after a few seconds without a press, " +
            "and come back at once on the next one.");

        TakeCapturedKey();
        for (int i = 0; i < Sc.KeyRows; i++) DrawKeyRow(i);
        PatchSettings.Note("The game's Select, on the pad or the keyboard, uses the current hotkey too.");

        string from = CardFiles.LastFile;
        PatchSettings.Note($"Hotkeys and hands are kept with each memory-card save. Loaded from: {(from.Length > 0 ? from : "nothing yet")}.");
    }

    /// <summary>A shortcut waiting for its key takes the first key down; Escape cancels,
    /// and a key another shortcut had moves over.</summary>
    static void TakeCapturedKey()
    {
        int capture = Sc.Capture;
        if (capture < 0) return;
        if (HostWindow.IsKeyDown(Key.Escape))
        {
            Sc.Capture = -1;
            return;
        }
        foreach (Key k in Enum.GetValues<Key>())
        {
            if (k == Key.Unknown || k == Key.Escape || !HostWindow.IsKeyDown(k)) continue;
            for (int j = 0; j < Sc.KeyRows; j++)
                if (j != capture && Sc.KeyOf(j) == k) SetKey(j, Key.Unknown);
            SetKey(capture, k);
            Sc.Capture = -1;
            return;
        }
    }

    static void SetKey(int row, Key k)
    {
        Sc.SetKey(row, k);
        PatchSettings.Set(Sc.KeyKeyOf(row), k.ToString());
    }

    static string RowName(int row) => row switch
    {
        Sc.WeaponRow => "Swap weapon:",
        Sc.WeaponRow2 => "Swap weapon (2nd):",
        Sc.SpellRow => "Swap spell:",
        Sc.SpellRow2 => "Swap spell (2nd):",
        Sc.NextHotkeyRow => "Next hotkey:",
        Sc.PreviousHotkeyRow => "Previous hotkey:",
        Sc.UseHotkeyRow => "Use hotkey:",
        _ => $"Hotkey {row + 1}:",
    };

    static void DrawKeyRow(int i)
    {
        ImGui.PushID(i);
        ImGui.Text(RowName(i));
        ImGui.SameLine(NameColumn);

        string keyText = Sc.Capture == i ? "Press a key (Esc cancels)" : Labels.KeyLabel(Sc.KeyOf(i));
        if (ImGui.Button(keyText + "##key", new Vector2(KeyWidth, 0f))) Sc.Capture = Sc.Capture == i ? -1 : i;
        ImGui.SameLine();
        if (ImGui.Button("No key")) SetKey(i, Key.Unknown);

        if (i < Sc.Count && Sc.Contents(i) is { Length: > 0 } holds)
        {
            ImGui.SameLine();
            ImGui.TextDisabled(holds);
            if (i > 0)
            {
                ImGui.SameLine();
                if (ImGui.SmallButton("Clear")) Sc.Clear(i);
            }
        }
        ImGui.PopID();
    }

    static void Tip(string text)
    {
        if (ImGui.IsItemHovered(ImGuiHoveredFlags.AllowWhenDisabled)) ImGui.SetTooltip(text);
    }
}
