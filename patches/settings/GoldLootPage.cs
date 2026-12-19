using ImGuiNET;

namespace Kf2.Settings;

/// <summary>
/// <see cref="GoldLoot"/>'s switch, under Gameplay after the hit flash. See "Gold is
/// picked up without a press" in docs/PATCHES_AND_MODS.md.
/// </summary>
public sealed class GoldLootPage : IPatchPage
{
    public string Id => "goldloot";

    public string Title => "";

    public int Order => 47;

    public IReadOnlyList<string> Patches => [GoldLoot.OnKey];

    public void Draw()
    {
        bool on = GoldLoot.Enabled;
        if (ImGui.Checkbox("Pick up gold automatically", ref on))
        {
            GoldLoot.Enabled = on;
            PatchSettings.Set(GoldLoot.OnKey, on);
        }

        if (ImGui.IsItemHovered())
            ImGui.SetTooltip("Gold within reach goes straight into your purse. You still open chests yourself.");
    }
}
