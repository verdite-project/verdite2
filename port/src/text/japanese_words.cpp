// The port's own words in Japanese, main's (its patches/japanese/JapanesePortText.cs):
// written in what the Japanese menu font has, so with few kanji.
#include <kf/text/japanese_words.h>

#include <algorithm>
#include <array>

namespace kf::text {
namespace {
struct PortWords {
    std::u16string_view english, japanese;
};
// clang-format off
constexpr std::array<PortWords, 98> port_words = {{
    {u"PORT SETTINGS", u"PCせってい"},
    {u"SAVE CHANGES", u"へんこうをほぞん"},
    {u"DISCARD CHANGES", u"へんこうを捨てる"},
    {u"RUN SETUP", u"セットアップ"},
    {u"DISPLAY", u"ディスプレイ"},
    {u"GRAPHICS", u"グラフィック"},
    {u"WORLD", u"ワールド"},
    {u"GAMEPLAY", u"ゲームプレイ"},
    {u"CONTROLS", u"そうさ"},
    {u"SOUND", u"サウンド"},
    {u"WINDOWED", u"ウィンドウ"},
    {u"FULLSCREEN", u"フルスクリーン"},
    {u"BORDERLESS", u"ボーダーレス"},
    {u"RESOLUTION", u"かいぞうど"},
    {u"SCREEN FILTER", u"がめんフィルタ"},
    {u"DOWNSAMPLE", u"ダウンサンプル"},
    {u"CRT", u"CRT"},
    {u"ASPECT", u"アスペクト"},
    {u"HUD AT EDGES", u"HUDをはしに"},
    {u"FRAME RATE", u"フレームレート"},
    {u"UNCAPPED", u"むげん"},
    {u"NO SMOOTH", u"ほかんなし"},
    {u"TEXTURE FILTER", u"フィルタリング"},
    {u"PER-PIXEL LIGHT", u"ピクセルごとの光"},
    {u"TRILINEAR", u"トライリニア"},
    {u"NO MIPMAPS", u"ミップなし"},
    {u"AMB. OCCLUSION", u"AOシェーディング"},
    {u"LOW", u"ロー"},
    {u"MEDIUM", u"ミドル"},
    {u"HIGH", u"ハイ"},
    {u"SHADING", u"シェーディング"},
    {u"DITHER", u"ディザ"},
    {u"NONE", u"なし"},
    {u"SMOOTH", u"スムーズ"},
    {u"RENDER DISTANCE", u"表示はんい"},
    {u"FOG", u"霧"},
    {u"CORNERS", u"ポリゴン"},
    {u"PIXEL DEPTH", u"ピクセルの深さ"},
    {u"DISTANCE", u"カメラから"},
    {u"WATER", u"水"},
    {u"ENHANCED", u"かいぜん"},
    {u"FULL", u"フル"},
    {u"CUSTOM", u"カスタム"},
    {u"ORIGINAL", u"オリジナル"},
    {u"RELOAD ON DEATH", u"しんだらロード"},
    {u"COMPARE GEAR", u"装備のひかく"},
    {u"CURSOR MEMORY", u"カーソルきおく"},
    {u"NPC DIALOGUE", u"NPCかいわ"},
    {u"ENEMY TURN", u"てきのふりむき"},
    {u"LANGUAGE", u"げんご"},
    {u"ENGLISH", u"えいご"},
    {u"RETRANSLATION", u"しんやく"},
    {u"JAPANESE, RESTART", u"にほんご"},
    {u"FONT", u"フォント"},
    {u"CLASSIC", u"クラシック"},
    {u"MODERN", u"モダン"},
    {u"2D ACCEL", u"2D かそく"},
    {u"INVERTED CAMERA", u"カメラはんてん"},
    {u"STICK SENS", u"スティックかんど"},
    {u"MOUSE SENS", u"マウスかんど"},
    {u"GYRO", u"ジャイロ"},
    {u"RUMBLE", u"しんどう"},
    {u"SHORTCUTS", u"ショートカット"},
    {u"TRIGGERS", u"トリガー"},
    {u"3D AUDIO", u"3Dサウンド"},
    {u"SPEAKERS", u"スピーカー"},
    {u"HEADPHONES", u"ヘッドホン"},
    {u"ON", u"On"},
    {u"OFF", u"Off"},
    {u"STR POWER", u"体力"},
    {u"MAG POWER", u"魔力"},
    {u"SLASH", u"切る"},
    {u"CHOP", u"打つ"},
    {u"STAB", u"刺す"},
    {u"HOLY MAGIC", u"聖の魔法"},
    {u"FIRE MAGIC", u"炎の魔法"},
    {u"EARTH MAGIC", u"土の魔法"},
    {u"WIND MAGIC", u"風の魔法"},
    {u"WATER MAGIC", u"水の魔法"},
    {u"POISON", u"毒"},
    {u"DARK MAGIC", u"魔の魔法"},
    {u"TOTAL", u"ごうけい"},
    {u"NOW", u"いま"},
    {u"NEW", u"あと"},
    {u"NO CHANGE", u"へんかなし"},
    {u"STR", u"体力"},
    {u"MAG", u"魔力"},
    {u"SLA", u"切る"},
    {u"CHP", u"打つ"},
    {u"STB", u"刺す"},
    {u"HLY", u"聖"},
    {u"FIR", u"炎"},
    {u"ERT", u"土"},
    {u"WND", u"風"},
    {u"WTR", u"水"},
    {u"PSN", u"毒"},
    {u"DRK", u"魔"},
    {u"TOT", u"けい"},
}};
// clang-format on

std::optional<std::u16string_view> whole_phrase(std::u16string_view english) {
    const auto at = std::ranges::find(port_words, english, &PortWords::english);
    return at != port_words.end() ? std::optional(at->japanese) : std::nullopt;
}

// "60", "4X", "16/9", "HD": the same in Japanese.
bool stays_latin(std::u16string_view word) {
    return word == u"HD" || std::ranges::any_of(word, [](char16_t c) { return c >= u'0' && c <= u'9'; });
}

struct Phrase {
    std::u16string_view japanese;
    std::size_t length = 0; // of the English it is for
};
// The longest phrase at the front of english that ends with a word.
std::optional<Phrase> first_phrase(std::u16string_view english) {
    for (std::size_t length = english.size(); length > 0;) {
        if (const auto japanese = whole_phrase(english.substr(0, length)))
            return Phrase{*japanese, length};
        const std::size_t space = english.substr(0, length).rfind(u' ');
        length = space == std::u16string_view::npos ? 0 : space;
    }
    const std::size_t word = std::min(english.find(u' '), english.size());
    return stays_latin(english.substr(0, word)) ? std::optional(Phrase{english.substr(0, word), word}) : std::nullopt;
}
} // namespace

std::optional<std::u16string> japanese_words(std::u16string_view english) {
    std::u16string japanese;
    while (!english.empty()) {
        const auto phrase = first_phrase(english);
        if (!phrase)
            return std::nullopt;
        if (!japanese.empty())
            japanese += u' ';
        japanese += phrase->japanese;
        english.remove_prefix(phrase->length);
        english.remove_prefix(std::min(english.find_first_not_of(u' '), english.size()));
    }
    return japanese.empty() ? std::nullopt : std::optional(japanese);
}
} // namespace kf::text
