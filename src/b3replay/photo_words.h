// photo_words.h -- photolang: photo mode's own words (photohud.cpp: the controls strip's labels and chips, the readouts'
// labels and values) in the PC SETTINGS languages (b3settings::ui_language: "" / unknown English, FR GE IT SP DU SW,
// JA). Upper case, UTF-8: the stroke font (glyphdraw.h) draws the European languages' accented capitals; Japanese is
// drawn in the game's own font (gameface.h). The terms are
// the controls page's for the same photo actions (include/b3settings/i18n.h "PHOTO: ..."); FOV, DOF and ZOOM stay
// where players of the language use them too. Kept apart so the word test (tests/test_photomode.cpp) sees every language.
#ifndef B3REPLAY_PHOTO_WORDS_H
#define B3REPLAY_PHOTO_WORDS_H

#include <string>
#include <string_view>

namespace b3replay {

enum class PhotoWord {
    // the strip's group labels
    kMove, kUpDown, kLook, kFastSlow, kFast, kZoom, kRoll, kDof, kBlur, kFocus, kFocusOn, kMotion, kShutter, kReset, kHideUi,
    kPhoto, kExit,
    // the strip's text chips
    kMouse, kArrows, kWheel,
    // the readouts: the header, the labels, the values ("{}": the blur level)
    kPhotoMode, kHide, kFov, kOff, kBlurLevel, kCar, kCentre, kTrack, kPan, kStatic,
    kCount
};
struct PhotoWords { const char* code; const char* word[static_cast<int>(PhotoWord::kCount)]; };
inline constexpr PhotoWords kPhotoWords[] = {
    {"", {"MOVE", "UP/DOWN", "LOOK", "FAST/SLOW", "FAST", "ZOOM", "ROLL", "DOF", "BLUR", "FOCUS", "FOCUS ON", "MOTION", "SHUTTER", "RESET",
          "HIDE UI", "PHOTO", "EXIT",
          "MOUSE", "ARROWS", "WHEEL",
          "PHOTO MODE", "HIDE", "FOV", "OFF", "BLUR {}", "CAR", "CENTRE", "TRACK", "PAN", "STATIC"}},
    {"FR", {"DÉPLACER", "HAUT/BAS", "REGARD", "VITE/FIN", "VITE", "ZOOM", "ROTATION", "DOF", "FLOU", "MISE AU POINT", "CIBLE",
            "MOUVEMENT", "OBTURATEUR", "RÉINITIALISER", "MASQUER", "PHOTO", "QUITTER",
            "SOURIS", "FLÈCHES", "MOLETTE",
            "MODE PHOTO", "MASQUER", "FOV", "NON", "FLOU {}", "VOITURE", "CENTRE", "SUIVI", "PANO", "FIXE"}},
    {"GE", {"BEWEGEN", "AUF/AB", "BLICK", "SCHNELL/FEIN", "SCHNELL", "ZOOM", "NEIGUNG", "DOF", "UNSCHÄRFE", "FOKUS", "FOKUS AUF",
            "BEWEGUNG", "VERSCHLUSS", "ZURÜCKSETZEN", "AUSBLENDEN", "FOTO", "VERLASSEN",
            "MAUS", "PFEILE", "MAUSRAD",
            "FOTOMODUS", "AUSBLENDEN", "FOV", "AUS", "STUFE {}", "AUTO", "MITTE", "FOLGEN", "SCHWENK", "STATISCH"}},
    {"IT", {"MUOVI", "SU/GIÙ", "GUARDA", "VELOCE/FINE", "VELOCE", "ZOOM", "ROLLIO", "DOF", "SFOCATURA", "FUOCO", "FUOCO SU",
            "MOVIMENTO", "OTTURATORE", "RIPRISTINA", "NASCONDI", "FOTO", "ESCI",
            "MOUSE", "FRECCE", "ROTELLINA",
            "MODALITÀ FOTO", "NASCONDI", "FOV", "NO", "LIVELLO {}", "AUTO", "CENTRO", "SEGUI", "PANORAMICA", "FISSO"}},
    {"SP", {"MOVER", "SUBIR/BAJAR", "MIRAR", "RÁPIDO/PRECISO", "RÁPIDO", "ZOOM", "GIRO", "DOF", "DESENFOQUE", "ENFOQUE", "ENFOCAR",
            "MOVIMIENTO", "OBTURADOR", "RESTABLECER", "OCULTAR", "FOTO", "SALIR",
            "RATÓN", "FLECHAS", "RUEDA",
            "MODO FOTO", "OCULTAR", "FOV", "NO", "NIVEL {}", "COCHE", "CENTRO", "SEGUIR", "BARRIDO", "FIJO"}},
    {"DU", {"BEWEGEN", "OP/NEER", "KIJKEN", "SNEL/FIJN", "SNEL", "ZOOM", "ROLLEN", "DOF", "VERVAGING", "FOCUS", "FOCUS OP",
            "BEWEGING", "SLUITER", "HERSTELLEN", "VERBERGEN", "FOTO", "VERLATEN",
            "MUIS", "PIJLEN", "WIEL",
            "FOTOMODUS", "VERBERGEN", "FOV", "UIT", "NIVEAU {}", "AUTO", "MIDDEN", "VOLGEN", "PANNEN", "STATISCH"}},
    {"SW", {"FLYTTA", "UPP/NED", "TITTA", "SNABB/FIN", "SNABB", "ZOOM", "RULLA", "DOF", "OSKÄRPA", "FOKUS", "FOKUS PÅ",
            "RÖRELSE", "SLUTARE", "ÅTERSTÄLL", "DÖLJ", "FOTO", "LÄMNA",
            "MUS", "PILAR", "HJUL",
            "FOTOLÄGE", "DÖLJ", "FOV", "AV", "NIVÅ {}", "BIL", "MITTEN", "FÖLJ", "PANORERA", "STILLA"}},
    // (Japanese: drawn in the game's own font, gameface.h; only letters the JA table has, which the Japanese disc's font
    // draws -- a letter it lacks: the words in English)
    {"JA", {"動く", "上/下", "向き", "速く/細かく", "速く", "ズーム", "回転", "DOF", "ボケ", "ピント", "ピント先",
            "モーション", "シャッター", "リセット", "UI オフ", "フォト", "終了",
            "マウス", "方向キー", "ホイール",
            "フォトモード", "UI オフ", "視界", "オフ", "ボケ {}", "クルマ", "まん中", "追う", "パン", "動かない"}},
};
inline const PhotoWords& photo_words(std::string_view code) {
    for (const PhotoWords& w : kPhotoWords)
        if (code == w.code) return w;
    return kPhotoWords[0];
}
inline const char* photo_word(PhotoWord w, std::string_view code) { return photo_words(code).word[static_cast<int>(w)]; }
// The word with its `{}` filled
inline std::string photo_word_f(PhotoWord w, std::string_view code, const std::string& value) {
    std::string s = photo_word(w, code);
    if (const std::size_t at = s.find("{}"); at != std::string::npos) s.replace(at, 2, value);
    return s;
}

}  // namespace b3replay

#endif
