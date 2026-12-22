using System.Globalization;
using ImGuiNET;
using Kf2.SaveStates;
using RecompOne.Runtime.Host.Window;
using Verdite.Core;
using States = Kf2.SaveStates.SaveStates;

namespace Kf2.Settings;

/// <summary>
/// Save states, under Gameplay: the slot the keys use with what it holds, Save and Load,
/// and the earlier saves the history kept. See docs/SAVE_STATES.md.
/// </summary>
public sealed class SaveStatesPage : IPatchPage
{
    public string Id => "savestates";

    public string Title => "";

    /// <summary>Between the pause in the background and the reload on death.</summary>
    public int Order => 18;

    public IReadOnlyList<string> Patches => ["kf2.states"];

    /// <summary>How long a reading of the folder is shown before it is read again.</summary>
    const long ReadEveryMs = 1000;

    static readonly string[] _slots = new string[StateStore.Slots];
    static readonly bool[] _full = new bool[StateStore.Slots];
    static (StatePlace Place, string Label)[] _earlier = [];
    static long _readAt = long.MinValue / 2;
    static int _pick;

    static string T(string key) => Localization.T($"kf2.states.{key}");

    public void Draw()
    {
        if (!States.Enabled) return;
        if (Environment.TickCount64 - _readAt > ReadEveryMs) ReadFolder();

        ImGui.TextUnformatted(T("title"));
        int slot = States.Slot;
        if (ImGui.Combo(T("slot"), ref slot, _slots, _slots.Length)) States.SetSlot(slot);
        Tip("slot.tip");

        if (ImGui.Button(T("save"))) { States.RequestSave(slot); _readAt = long.MinValue / 2; }
        Tip("save.tip");
        ImGui.SameLine();
        ImGui.BeginDisabled(!_full[slot]);
        if (ImGui.Button(T("load"))) States.RequestLoad(StatePlace.Slot(slot));
        ImGui.EndDisabled();

        if (_earlier.Length == 0) return;
        _pick = Math.Clamp(_pick, 0, _earlier.Length - 1);
        ImGui.Combo(T("earlier"), ref _pick, [.. _earlier.Select(e => e.Label)], _earlier.Length);
        Tip("earlier.tip");
        if (ImGui.Button(T("earlier.load"))) States.RequestLoad(_earlier[_pick].Place);
    }

    static void Tip(string key)
    {
        if (ImGui.IsItemHovered()) ImGui.SetTooltip(T(key));
    }

    static void ReadFolder()
    {
        _readAt = Environment.TickCount64;
        for (int i = 0; i < _slots.Length; i++)
        {
            var info = States.Store.Info(StatePlace.Slot(i));
            _full[i] = info != null;
            _slots[i] = $"{i}: {(info == null ? T("empty") : Describe(info))}";
        }
        _earlier = [.. States.Store.History().Select(p => (p, Describe(States.Store.Info(p))))];
    }

    static string Describe(IReadOnlyDictionary<string, string>? h)
    {
        if (h == null) return T("unreadable");
        string Of(string key) => h.GetValueOrDefault(key, "?");
        return string.Format(CultureInfo.InvariantCulture, T("holds"), Of("map"), Of("level"), Of("hp"), Of("maxhp"), Age(Of("time")));
    }

    static string Age(string time)
    {
        if (!long.TryParse(time, CultureInfo.InvariantCulture, out var at)) return "?";
        var age = TimeSpan.FromSeconds(Math.Max(0, DateTimeOffset.UtcNow.ToUnixTimeSeconds() - at));
        return age.TotalMinutes < 1 ? T("age.now")
             : string.Format(CultureInfo.InvariantCulture,
                             T(age.TotalHours < 1 ? "age.minutes" : age.TotalDays < 1 ? "age.hours" : "age.days"),
                             (int)(age.TotalHours < 1 ? age.TotalMinutes : age.TotalDays < 1 ? age.TotalHours : age.TotalDays));
    }

    /// <summary>The page's words, for <see cref="PatchSettings.Install"/>.</summary>
    internal const string Strings = """
    {
      "strings": {
        "kf2.states.title": { "en": "Save states", "pt-BR": "Estados salvos", "es-419": "Estados guardados" },
        "kf2.states.slot": { "en": "Slot", "pt-BR": "Espaço", "es-419": "Ranura" },
        "kf2.states.slot.tip": {
          "en": "The slot F2 saves to and F4 loads. The game's own saves are separate and not touched.",
          "pt-BR": "O espaço em que F2 salva e que F4 carrega. Os saves do próprio jogo são separados e não são alterados.",
          "es-419": "La ranura en la que F2 guarda y que F4 carga. Las partidas del propio juego son aparte y no se tocan." },
        "kf2.states.save": { "en": "Save", "pt-BR": "Salvar", "es-419": "Guardar" },
        "kf2.states.save.tip": {
          "en": "Not while a menu, sign or conversation of the game's is open.",
          "pt-BR": "Não enquanto um menu, placa ou conversa do jogo estiver aberto.",
          "es-419": "No mientras esté abierto un menú, letrero o conversación del juego." },
        "kf2.states.load": { "en": "Load", "pt-BR": "Carregar", "es-419": "Cargar" },
        "kf2.states.earlier": { "en": "Earlier save", "pt-BR": "Save anterior", "es-419": "Guardado anterior" },
        "kf2.states.earlier.tip": {
          "en": "Kept by themselves as you save: the newest few, some from the last hour of play and the last in each recent area.",
          "pt-BR": "Mantidos sozinhos conforme você salva: os mais novos, alguns da última hora de jogo e o último de cada área recente.",
          "es-419": "Se conservan solos al guardar: los más nuevos, algunos de la última hora de juego y el último de cada área reciente." },
        "kf2.states.earlier.load": { "en": "Load earlier save", "pt-BR": "Carregar save anterior", "es-419": "Cargar guardado anterior" },
        "kf2.states.empty": { "en": "empty", "pt-BR": "vazio", "es-419": "vacía" },
        "kf2.states.unreadable": { "en": "cannot be read", "pt-BR": "não pode ser lido", "es-419": "no se puede leer" },
        "kf2.states.holds": { "en": "area {0}, level {1}, HP {2}/{3}, {4}", "pt-BR": "área {0}, nível {1}, HP {2}/{3}, {4}", "es-419": "área {0}, nivel {1}, HP {2}/{3}, {4}" },
        "kf2.states.age.now": { "en": "just now", "pt-BR": "agora mesmo", "es-419": "ahora mismo" },
        "kf2.states.age.minutes": { "en": "{0} min ago", "pt-BR": "há {0} min", "es-419": "hace {0} min" },
        "kf2.states.age.hours": { "en": "{0} h ago", "pt-BR": "há {0} h", "es-419": "hace {0} h" },
        "kf2.states.age.days": { "en": "{0} d ago", "pt-BR": "há {0} d", "es-419": "hace {0} d" }
      }
    }
    """;
}
