// online_ui_words.h -- the ONLINE hub's own rows and its no-name message (tools/native/online_ui.h) in the game's text
// languages (platform::disc::language_text(): "" / EN / unknown English, FR GE IT SP DU SW, JA the Japanese disc's).
// UTF-8; JA only in characters the Japanese disc's font has (kJA's). Apart from online_ui.h so the word test
// (tests/test_online_texts.cpp game_side_words) sees every language.
#ifndef B3NATIVE_ONLINE_UI_WORDS_H
#define B3NATIVE_ONLINE_UI_WORDS_H

#include <string>

namespace b3native {

// the hub rows the port names itself (QUICK MATCH, CREATE GAME and RECORDS are the game's)
enum class HubWord { kFindGames, kJoinWithCode, kFriends, kMyProfile, kNoName, kCount };
struct HubWords { const char* code; const char* word[static_cast<int>(HubWord::kCount)]; };
inline constexpr HubWords kHubWords[] = {
    {"", {"FIND GAMES", "JOIN WITH CODE", "FRIENDS", "MY PROFILE", "Set your player name on the launcher's ONLINE page to play online."}},
    {"FR", {"TROUVER DES PARTIES", "REJOINDRE PAR CODE", "AMIS", "MON PROFIL",
            "Choisissez votre nom de joueur sur la page EN LIGNE du lanceur pour jouer en ligne."}},
    {"GE", {"SPIELE SUCHEN", "MIT CODE BEITRETEN", "FREUNDE", "MEIN PROFIL",
            "Lege deinen Spielernamen auf der ONLINE-Seite des Launchers fest, um online zu spielen."}},
    {"IT", {"CERCA PARTITE", "ENTRA CON CODICE", "AMICI", "IL MIO PROFILO",
            "Scegli il tuo nome giocatore nella pagina ONLINE del launcher per giocare online."}},
    {"SP", {"BUSCAR PARTIDAS", "UNIRSE CON C\xC3\x93" "DIGO", "AMIGOS", "MI PERFIL",
            "Elige tu nombre de jugador en la p\xC3\xA1gina EN L\xC3\x8DNEA del lanzador para jugar en l\xC3\xADnea."}},
    {"DU", {"SPELLEN ZOEKEN", "MET CODE MEEDOEN", "VRIENDEN", "MIJN PROFIEL",
            "Kies je spelersnaam op de ONLINE-pagina van de launcher om online te spelen."}},
    {"SW", {"HITTA SPEL", "G\xC3\x85 MED MED KOD", "V\xC3\x84NNER", "MIN PROFIL",
            "V\xC3\xA4lj ditt spelarnamn p\xC3\xA5 startprogrammets ONLINE-sida f\xC3\xB6r att spela online."}},
    {"JA", {"ゲームをさがす", "コードで参加", "フレンド", "マイプロフィール",   // jpgame
            "オンラインでプレイするには、ランチャーのオンラインページでプレイヤー名を設定してください。"}},
};
inline const HubWords& hub_words(const std::string& code) {
    for (const HubWords& w : kHubWords)
        if (code == w.code) return w;
    return kHubWords[0];
}
inline const char* hub_word(HubWord w, const std::string& code) { return hub_words(code).word[static_cast<int>(w)]; }

}  // namespace b3native

#endif
