// hud_words.h -- the race HUD's own words (racetime.cpp: TIMED ELIMINATION's lead-in, the manual gearbox's label) in the
// game's text languages (platform_disc.h language_text(): "" / unknown English, FR GE IT SP DU SW, JA the Japanese
// disc's). UTF-8; JA only in characters the Japanese disc's font has (kJA's). Kept apart so the word test
// (tests/test_race_time.cpp game_side_words) sees every language.
#ifndef B3REPLAY_HUD_WORDS_H
#define B3REPLAY_HUD_WORDS_H

#include <string>

namespace b3replay {

// (photolang: the speedrun panel's row labels, speedrunpanel.cpp, and the video skip hint's word, skiphint.cpp; the
// panel's words as each disc's own HUD and records pages have them: MEILLEUR TOUR, BESTE RUNDE, NUEVO RÉCORD, BÄSTA
// VARV, ベストラップ, レコード更新 ...)
enum class HudWord { kElimIn, kGear, kLap, kBestLap, kTime, kFinish, kNewBest, kBest, kSkip, kCount };
struct HudWords { const char* code; const char* word[static_cast<int>(HudWord::kCount)]; };
inline constexpr HudWords kHudWords[] = {
    {"", {"ELIMINATION IN", "GEAR", "LAP", "BEST LAP", "TIME", "FINISH", "NEW BEST", "BEST", "SKIP"}},
    {"FR", {"\xC3\x89LIMINATION DANS", "RAPPORT", "TOUR", "MEILLEUR TOUR", "TEMPS", "ARRIV\xC3\x89" "E", "NOUVEAU RECORD", "RECORD", "PASSER"}},
    {"GE", {"ELIMINIERUNG IN", "GANG", "RUNDE", "BESTE RUNDE", "ZEIT", "ZIEL", "NEUER REKORD", "REKORD", "\xC3\x9C" "BERSPRINGEN"}},
    {"IT", {"ELIMINAZIONE TRA", "MARCIA", "GIRO", "GIRO MIGLIORE", "TEMPO", "ARRIVO", "NUOVO RECORD", "RECORD", "SALTA"}},
    {"SP", {"ELIMINACI\xC3\x93N EN", "MARCHA", "VUELTA", "MEJOR VUELTA", "TIEMPO", "META", "NUEVO R\xC3\x89" "CORD", "R\xC3\x89" "CORD", "OMITIR"}},
    {"DU", {"ELIMINATIE OVER", "VERSNELLING", "RONDE", "BESTE RONDE", "TIJD", "FINISH", "NIEUW RECORD", "RECORD", "OVERSLAAN"}},
    {"SW", {"ELIMINERING OM", "V\xC3\x84XEL", "VARV", "B\xC3\x84STA VARV", "TID", "M\xC3\x85L", "NYTT REKORD", "REKORD", "HOPPA \xC3\x96VER"}},
    {"JA", {"エリミネーションまで", "ギア", "ラップ", "ベストラップ", "タイム", "ゴール", "レコード更新", "レコード", "とばす"}},   // jpgame
};
inline const HudWords& hud_words(const std::string& code) {
    for (const HudWords& w : kHudWords)
        if (code == w.code) return w;
    return kHudWords[0];
}
inline const char* hud_word(HudWord w, const std::string& code) { return hud_words(code).word[static_cast<int>(w)]; }

}  // namespace b3replay

#endif
