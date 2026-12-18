using ImGuiNET;

namespace Kf2.Settings;

/// <summary>
/// <see cref="HitFlash"/>'s switch, under Gameplay beside the enemy turn speed. Dimmed
/// without the C# object walk, which draws the flash. See "Enemies flash when hit" in
/// docs/PATCHES_AND_MODS.md.
/// </summary>
public sealed class HitFlashPage : IPatchPage
{
    public string Id => "hitflash";

    public string Title => "";

    public int Order => 46;

    public IReadOnlyList<string> Patches => ["kf2.modelwalk"];

    public void Draw()
    {
        bool walk = ModelWalk.Enabled && ModelWalk.SubmitEnabled;
        ImGui.BeginDisabled(!walk);

        bool on = HitFlash.Enabled;
        if (ImGui.Checkbox("Enemies flash when hit", ref on))
        {
            HitFlash.Enabled = on;
            PatchSettings.Set(HitFlash.OnKey, on);
        }

        if (ImGui.IsItemHovered(ImGuiHoveredFlags.AllowWhenDisabled))
            ImGui.SetTooltip(walk
                ? "An enemy flashes white for a moment when it takes damage, as in King's Field III."
                : "Needs the object walk in C# (KF2_MODELWALK), which is off.");

        ImGui.EndDisabled();
    }
}
