// language_plan.h -- twoplayer: what a LANGUAGE / VOICES setting gives on this install, without setting anything: the
// game's text (the European disc's own or an imported language, else the disc's), the race training's narration and its
// pictures, the DJ's voice and its banks, the disc. The same decisions native_play's start makes (its "1.0.1 LANGUAGE"
// block applies them); every start checks the plan for its own settings against what it applied (a difference is said:
// "language plan DIFFERS"), so the two cannot drift apart unseen.
//
// Its use: TWO-PLAYER MODES' joiner, refused for another language, voices or disc, asks whether its own install would
// give exactly the host's with the host's settings (identity_parts' hash equal to the host's); if so it joins with those
// settings for the session only (--two-player-lang / --two-player-voices: the restarted game's LANGUAGE and VOICES, its
// ini untouched; the way back restores its own).
#ifndef B3NATIVE_LANGUAGE_PLAN_H
#define B3NATIVE_LANGUAGE_PLAN_H

#include "b3asset/discfs.h"
#include "b3asset/language.h"
#include "b3asset/usprogram.h"
#include "b3port/fileio.h"
#include "disc_compat.h"
#include "platform_disc.h"

#include <algorithm>
#include <string>
#include <vector>

namespace b3native {

struct LanguagePlan {
    std::string text_code = "disc";   // the game's text: a language's code, or the disc's own
    std::string setting;              // LANGUAGE as the start leaves it (a European disc: the one it uses)
    std::string voice;                // the training's narration ("" English)
    bool pictures = false;            // the training's pictures imported
    std::string dj;                   // the DJ's voice ("" English)
    std::string banks;                // the DJ's banks (dj_banks' text; "" none)
    std::string djfiles;              // what the DJ plays, wherever from (dj_content's text; "" the English DJ)
    bool eu = false;                  // a European disc
    // the session identity's parts (native_play's tid_language / tid_voices / tid_disc)
    // the language of the game's text, as it reads: English the same on the US disc (its own table) and a European one
    // (GLOBALEN): eudisc showed the text display-only in races (a US run with the UK table equal to plain US every tick)
    // -- other languages equal as they are. (The setting itself not: what it changes beyond the text is the voices' part.)
    std::string part_language() const { return "text=" + text_language(text_code); }
    static std::string text_language(const std::string& code) { return code == "disc" || code == "US" ? std::string("EN") : code; }
    std::string part_voices() const { return "voice=" + voice + ";pictures=" + (pictures ? "1" : "0") + ";dj=" + dj + ";djfiles=" + djfiles; }
    // (the disc's part: disc_compat.h's -- eudisc's -- for this start's disc, the same function the start applies)
    std::string part_disc() const { return disc_session_part(disc_info_now()); }
    std::string identity() const { return part_language() + ";" + part_voices() + ";" + part_disc(); }
};

// A LANGUAGE / VOICES pair another player may give (the host's, adopted for a session): an empty setting (the disc's own)
// or a known language the game can show, voices 0 or 1 -- anything else is not taken
inline bool adoptable_setting(const std::string& setting, int voices) {
    namespace L = b3asset::language;
    if (voices != 0 && voices != 1) return false;
    if (setting.empty()) return true;
    const std::string c = L::normalise(setting);
    return L::name_of(c) != c && L::supported(c);
}
// set_language's own test (platform_disc.cpp): both of a language's text files there, a language the game can show, and
// (discfix D1) tables the game can take (language.h game_tables; `japanese_font`: as set_japanese_font has it)
inline bool language_files_ok(const std::string& root, const std::string& code, bool japanese_font = false) {
    namespace L = b3asset::language;
    if (root.empty() || code.empty()) return false;
    const auto off = b3io::getenv("B3NATIVE_LANG_IDS");
    return !L::file(b3io::u8path(root), code, false).empty() && !L::file(b3io::u8path(root), code, true).empty() &&
           L::supported(L::normalise(code), L::japanese_program(b3io::u8path(root))) &&
           L::game_tables(b3io::u8path(root), L::normalise(code), japanese_font, off && *off == "0");
}

// discfix (D1): the languages a European or Japanese disc's start tries for the game's text, in order, until one is taken
// (platform_disc set_language; the plan: language_files_ok): `code` (the setting's when the disc or the imported folder
// has it, else the disc's default -- decided before), then UK English, then the disc's default, then the disc's other
// languages; each once, each on the disc (`from_disc`) or imported in `lroot` (on the Japanese disc, `jp`, an imported
// fallback only when its font draws all of it, as for the setting's own)
struct TextTry {
    std::string code;
    bool from_disc = false;
};
inline std::vector<TextTry> text_tries(const std::string& game, const std::string& lroot, const std::vector<std::string>& disc_codes,
                                       const std::string& code, bool jp) {
    namespace L = b3asset::language;
    std::vector<std::string> order{code, "EN", L::disc_default(b3io::u8path(game))};
    order.insert(order.end(), disc_codes.begin(), disc_codes.end());
    std::vector<TextTry> out;
    for (std::size_t k = 0; k < order.size(); ++k) {
        const std::string& c = order[k];
        if (c.empty() || std::any_of(out.begin(), out.end(), [&](const TextTry& t) { return t.code == c; })) continue;
        const bool from_disc = std::find(disc_codes.begin(), disc_codes.end(), c) != disc_codes.end();
        if (!from_disc && (lroot.empty() || L::file(b3io::u8path(lroot), c, false).empty() ||
                           (k > 0 && jp && !L::drawable(b3io::u8path(lroot), c, b3asset::jp::menu_font_chars(b3io::u8path(game))))))
            continue;
        out.push_back({c, from_disc});
    }
    return out;
}

// `game`: the disc folder or image; `lroot`: the imported languages' folder (""); `pref`: the user data folder (the DJ's
// imported banks); `settings_path`: there is a settings file's place (the voices follow the settings then); `have_settings`:
// it was read (no file: the game's own text); `language`, `voices`: the settings' LANGUAGE and VOICES (0 the language's,
// 1 English); `disc_env`: B3_DISC_ROOT when set (the DJ banks' disc)
inline LanguagePlan plan_language(const std::string& game, const std::string& lroot, const std::filesystem::path& pref,
                                  bool settings_path, bool have_settings, std::string language, int voices, const std::string& disc_env) {
    namespace L = b3asset::language;
    LanguagePlan p;
    // (jpdisc: the Japanese disc as a European one: its own text, DJ and movies, no US text)
    const std::string release = game.empty() ? std::string() : b3asset::usprogram::release_of(b3asset::usprogram::program_on(b3io::u8path(game)));
    p.eu = release == "EU" || release == "JP";
    if (p.eu) {
        std::vector<std::string> codes;
        for (const auto& l : L::on_disc(b3io::u8path(game)))
            if (l.supported) codes.push_back(l.code);
        const std::string want = have_settings ? L::normalise(language) : std::string();
        const bool on_disc = std::find(codes.begin(), codes.end(), want) != codes.end();
        // (jpdisc: on the Japanese disc an imported language only when its font draws all of it, as native_play decides)
        const bool imported = !on_disc && !want.empty() && !lroot.empty() && !L::file(b3io::u8path(lroot), want, false).empty() &&
                              (release != "JP" || L::drawable(b3io::u8path(lroot), want, b3asset::jp::menu_font_chars(b3io::u8path(game))));
        std::string code = want;
        if (!on_disc && !imported) code = L::disc_default(b3io::u8path(game));
        language = code;
        for (const TextTry& t : text_tries(game, lroot, codes, code, release == "JP"))   // (discfix D1: as the start tries them)
            if (language_files_ok(t.from_disc ? game : lroot, t.code, release == "JP")) {
                p.text_code = language = t.code;
                break;
            }
    } else if (have_settings && !lroot.empty() && !language.empty()) {
        if (language_files_ok(lroot, language)) p.text_code = L::normalise(language);
    }
    p.setting = L::normalise(language);
    p.voice = settings_path && voices == 0 && L::dj_letter(language) ? L::normalise(language) : std::string();
    p.dj = p.voice;
    std::vector<L::DjVoice> disc_dj;
    if (p.eu) {
        disc_dj = L::dj_on_disc(b3io::u8path(game));
        const bool disc_english_dj = !b3asset::disc::resolve_ci(b3io::u8path(game), "TRACKS/E_DJGEN.RWS").empty();
        auto has = [&](const std::string& c) { return std::any_of(disc_dj.begin(), disc_dj.end(), [&](const L::DjVoice& v) { return v.code == c; }); };
        if (!disc_english_dj && (p.dj.empty() || !has(p.dj)) && !disc_dj.empty()) p.dj = has(L::normalise(language)) ? L::normalise(language) : disc_dj.front().code;
    }
    if (!p.voice.empty()) p.pictures = b3native::platform::disc::training_pictures_in(lroot, p.voice);
    if (!p.dj.empty()) {
        const bool dj_on_disc = std::any_of(disc_dj.begin(), disc_dj.end(), [&](const L::DjVoice& v) { return v.code == p.dj; });
        const std::string droot = dj_on_disc ? game : pref.empty() ? std::string() : b3io::u8string(L::dj_root(pref, p.dj));
        p.banks = b3native::platform::disc::dj_banks_for(droot, p.dj, disc_env.empty() ? game : disc_env);
        p.djfiles = b3native::platform::disc::dj_content_for(droot, p.dj, disc_env.empty() ? game : disc_env);
    }
    return p;
}

}  // namespace b3native

#endif
