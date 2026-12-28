// card_words.h -- audit26 (architecture audit §2.6: nothing the player sees names PS2 hardware): the game's card
// messages in PC words. card_silence.h already keeps the card's progress boxes and its load / save reports from showing;
// the rest -- its questions and errors -- came up as the game has them: "memory card (PS2) in MEMORY CARD slot 1",
// "Format", "the console's browser". The card pages raise them through func_00449F10(component, type, string id) [C
// retail asm: 51 call sites], and the box asks the string lookup func_00271A00 (CB3Strings::GetString) for the id when it
// draws. This wrapper on the lookup answers the ids below with the port's words in the player's language (the disc's or
// a language pack's: platform_disc.h language_text()), each as UTF-16 in its own slot of free guest RAM
// (GuestArena::kCardWords, written the first time the id is looked up); every other id is the game's, untouched.
//   168 / 171 / 175   checking / saving / setting up (progress: hidden by card_silence; B3NATIVE_CARD_MESSAGES=1 shows them)
//   170 / 172 / 176   load / save / setup failed
//   173               not set up: set it up? (the PS2's "unformatted: Format?")
//   179 / 180 / 206   damaged data, a save file error, damaged data: continue anyway? (the launcher restores a backup)
//   202               too little disk space for the network settings: start? (the online pages' file)
// batch B (B2): the controller messages too (their slots in GuestArena::kPadWords), the same way --
//   1                 "Please insert a DUALSHOCK(R)2 analog controller to controller port %1" (the pause on a pulled controller)
//   133               no DUALSHOCK(R)2 controller in port 1 or port 2
//   2251              "Please reconnect the controller to controller port %1"
// and (B2) one more card question, after them (its slot in kPadWords too: kCardWords is full) --
//   187               damaged data: overwrite it with a new save? (worded as 179; the launcher restores a backup)
// (%1 stays: the game puts the port's number there.) The game's pause and its logic stay as they are: only the words.
// The questions keep their buttons and meaning: only the words. A disc text a mod rewrote is still replaced (these ids
// say "memory card" on every disc). B3NATIVE_CARD_WORDS=0: the game's words (comparisons). Wrapped only while it is
// installed (native_play, every run): the lookup's other ids, and every run that never meets these messages, are as
// before (the golden).
#ifndef B3NATIVE_CARD_WORDS_H
#define B3NATIVE_CARD_WORDS_H

#include "hook_table.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace b3native {

class CardWords {
public:
    static constexpr b3host::gaddr kLookup = 0x00271A00u;   // func_00271A00(string table, id) -> UTF-16 text
    // GLOBALUS.BIN's table, func_00271A00's a0 [C func_00271A00(&D_0051BA44, id)]: only its ids are answered -- another
    // table's id 1 or 133 (a crash junction's text) is that table's (B2: ids that small are in other tables too)
    static constexpr b3host::gaddr kStrings = 0x0051BA44u;
    static constexpr std::uint32_t kIds[] = {168, 170, 171, 172, 173, 175, 176, 179, 180, 202, 206, 1, 133, 2251, 187};
    static constexpr std::size_t kCount = sizeof kIds / sizeof kIds[0];
    static constexpr std::size_t kCardCount = 11;             // in kCardWords; the rest (the controllers', 187) in kPadWords
    static constexpr std::uint32_t kSlot = 0x200u;            // bytes per text (255 UTF-16 units and the end)
    static constexpr b3host::gaddr kAt = GuestArena::kCardWords.address;
    static_assert(kCardCount * kSlot <= GuestArena::kCardWords.size, "every card text has its slot");
    static_assert((kCount - kCardCount) * kSlot <= GuestArena::kPadWords.size, "every other text has its slot");
    static constexpr b3host::gaddr slot_at(std::size_t k) {
        return k < kCardCount ? kAt + static_cast<b3host::gaddr>(k) * kSlot
                              : GuestArena::kPadWords.address + static_cast<b3host::gaddr>(k - kCardCount) * kSlot;
    }

    bool install(HookTable& hooks);
    void set_language(std::string code) { language_ = std::move(code); }
    ~CardWords() { if (instance() == this) instance() = nullptr; }

    static int index_of(std::uint32_t id) {
        for (std::size_t k = 0; k < kCount; ++k)
            if (kIds[k] == id) return static_cast<int>(k);
        return -1;
    }
    // The port's words for id kIds[k] in a language code ("" / unknown: English); UTF-8 (Latin-1 letters, and JA's in the
    // Japanese disc's font's characters)
    static const char* text(std::size_t k, const std::string& code) {
        static const char* const kText[kCount][8] = {   // EN, FR, GE, IT, SP, DU, SW, JA (jpgame)
            {"Checking the save file. Do not quit the game.", "V\xC3\xA9rification du fichier de sauvegarde. Ne quittez pas le jeu.",
             "Speicherdatei wird gepr\xC3\xBC" "ft. Beende das Spiel nicht.", "Verifica del file di salvataggio. Non uscire dal gioco.",
             "Comprobando el archivo de guardado. No salgas del juego.", "Opslagbestand wordt gecontroleerd. Sluit het spel niet af.",
             "Kontrollerar sparfilen. Avsluta inte spelet.", "セーブファイルを確認しています。ゲームを終了しないでください。"},
            {"Load failed. An error occurred while loading game data from the save file.",
             "\xC3\x89" "chec du chargement. Une erreur s'est produite lors du chargement des donn\xC3\xA9" "es depuis le fichier de sauvegarde.",
             "Laden fehlgeschlagen. Beim Laden der Spieldaten aus der Speicherdatei ist ein Fehler aufgetreten.",
             "Caricamento non riuscito. Si \xC3\xA8 verificato un errore durante il caricamento dei dati dal file di salvataggio.",
             "Error al cargar. Se ha producido un error al cargar los datos del archivo de guardado.",
             "Laden mislukt. Er is een fout opgetreden bij het laden van de gegevens uit het opslagbestand.",
             "Laddningen misslyckades. Ett fel uppstod n\xC3\xA4r speldata l\xC3\xA4stes fr\xC3\xA5n sparfilen.", "ロードできませんでした。セーブファイルからゲームデータをロード中にエラーが発生しました。"},
            {"Saving game data to the save file. Do not quit the game.",
             "Sauvegarde des donn\xC3\xA9" "es dans le fichier de sauvegarde. Ne quittez pas le jeu.",
             "Spieldaten werden in die Speicherdatei gespeichert. Beende das Spiel nicht.",
             "Salvataggio dei dati nel file di salvataggio. Non uscire dal gioco.",
             "Guardando los datos en el archivo de guardado. No salgas del juego.",
             "Gegevens worden opgeslagen in het opslagbestand. Sluit het spel niet af.",
             "Sparar speldata i sparfilen. Avsluta inte spelet.", "セーブファイルにゲームデータをセーブしています。ゲームを終了しないでください。"},
            {"Save failed. An error occurred while saving game data to the save file. Check the free disk space and the save folder.",
             "\xC3\x89" "chec de la sauvegarde. Une erreur s'est produite lors de l'enregistrement des donn\xC3\xA9" "es. V\xC3\xA9rifiez l'espace disque libre et le dossier de sauvegarde.",
             "Speichern fehlgeschlagen. Beim Speichern der Spieldaten ist ein Fehler aufgetreten. Pr\xC3\xBC" "fe den freien Speicherplatz und den Speicherordner.",
             "Salvataggio non riuscito. Si \xC3\xA8 verificato un errore durante il salvataggio dei dati. Controlla lo spazio libero su disco e la cartella dei salvataggi.",
             "Error al guardar. Se ha producido un error al guardar los datos. Comprueba el espacio libre en disco y la carpeta de guardado.",
             "Opslaan mislukt. Er is een fout opgetreden bij het opslaan van de gegevens. Controleer de vrije schijfruimte en de opslagmap.",
             "Sparningen misslyckades. Ett fel uppstod n\xC3\xA4r speldata sparades. Kontrollera det lediga diskutrymmet och sparmappen.", "セーブできませんでした。セーブファイルにゲームデータをセーブ中にエラーが発生しました。ディスクの空き容量とセーブフォルダーを確認してください。"},
            {"The save file is not set up. Do you want to set it up?", "Le fichier de sauvegarde n'est pas pr\xC3\xA9par\xC3\xA9. Voulez-vous le pr\xC3\xA9parer ?",
             "Die Speicherdatei ist nicht eingerichtet. M\xC3\xB6" "chtest du sie einrichten?", "Il file di salvataggio non \xC3\xA8 predisposto. Vuoi predisporlo?",
             "El archivo de guardado no est\xC3\xA1 preparado. \xC2\xBFQuieres prepararlo?", "Het opslagbestand is niet ingesteld. Wil je het instellen?",
             "Sparfilen \xC3\xA4r inte f\xC3\xB6rberedd. Vill du f\xC3\xB6rbereda den?", "セーブファイルが設定されていません。設定しますか?"},
            {"Setting up the save file. Do not quit the game.", "Pr\xC3\xA9paration du fichier de sauvegarde. Ne quittez pas le jeu.",
             "Die Speicherdatei wird eingerichtet. Beende das Spiel nicht.", "Predisposizione del file di salvataggio. Non uscire dal gioco.",
             "Preparando el archivo de guardado. No salgas del juego.", "Opslagbestand wordt ingesteld. Sluit het spel niet af.",
             "F\xC3\xB6rbereder sparfilen. Avsluta inte spelet.", "セーブファイルを設定しています。ゲームを終了しないでください。"},
            {"Setup failed. An error occurred while setting up the save file.",
             "\xC3\x89" "chec de la pr\xC3\xA9paration. Une erreur s'est produite lors de la pr\xC3\xA9paration du fichier de sauvegarde.",
             "Einrichten fehlgeschlagen. Beim Einrichten der Speicherdatei ist ein Fehler aufgetreten.",
             "Predisposizione non riuscita. Si \xC3\xA8 verificato un errore durante la predisposizione del file di salvataggio.",
             "Error al preparar. Se ha producido un error al preparar el archivo de guardado.",
             "Instellen mislukt. Er is een fout opgetreden bij het instellen van het opslagbestand.",
             "F\xC3\xB6rberedelsen misslyckades. Ett fel uppstod n\xC3\xA4r sparfilen f\xC3\xB6rbereddes.", "設定できませんでした。セーブファイルの設定中にエラーが発生しました。"},
            {"The saved game data appears to be damaged. The launcher can restore a backup.",
             "Les donn\xC3\xA9" "es sauvegard\xC3\xA9" "es semblent endommag\xC3\xA9" "es. Le lanceur peut restaurer une copie de sauvegarde.",
             "Die gespeicherten Spieldaten scheinen besch\xC3\xA4" "digt zu sein. Der Launcher kann eine Sicherung wiederherstellen.",
             "I dati salvati sembrano danneggiati. Il launcher pu\xC3\xB2 ripristinare una copia di sicurezza.",
             "Los datos guardados parecen da\xC3\xB1" "ados. El lanzador puede restaurar una copia de seguridad.",
             "De opgeslagen gegevens lijken beschadigd. De launcher kan een reservekopie terugzetten.",
             "Den sparade speldatan verkar vara skadad. Startprogrammet kan \xC3\xA5terst\xC3\xA4lla en s\xC3\xA4kerhetskopia.", "セーブしたゲームデータが破損しているようです。ランチャーでバックアップに戻せます。"},
            {"Save file error! Please check the save folder in the launcher.",
             "Erreur du fichier de sauvegarde ! V\xC3\xA9rifiez le dossier de sauvegarde dans le lanceur.",
             "Fehler der Speicherdatei! Bitte pr\xC3\xBC" "fe den Speicherordner im Launcher.",
             "Errore del file di salvataggio! Controlla la cartella dei salvataggi nel launcher.",
             "\xC2\xA1" "Error del archivo de guardado! Comprueba la carpeta de guardado en el lanzador.",
             "Fout in het opslagbestand! Controleer de opslagmap in de launcher.",
             "Fel i sparfilen! Kontrollera sparmappen i startprogrammet.", "セーブファイルのエラーです！ランチャーでセーブフォルダーを確認してください。"},
            {"There is not enough free disk space to save the network settings. Do you want to start?",
             "L'espace disque libre est insuffisant pour enregistrer les param\xC3\xA8tres r\xC3\xA9seau. Voulez-vous commencer ?",
             "Nicht genug freier Speicherplatz, um die Netzwerkeinstellungen zu speichern. M\xC3\xB6" "chtest du beginnen?",
             "Lo spazio libero su disco non basta per salvare le impostazioni di rete. Vuoi iniziare?",
             "No hay suficiente espacio libre en disco para guardar la configuraci\xC3\xB3n de red. \xC2\xBFQuieres empezar?",
             "Er is niet genoeg vrije schijfruimte om de netwerkinstellingen op te slaan. Wil je beginnen?",
             "Det finns inte tillr\xC3\xA4" "ckligt med ledigt diskutrymme f\xC3\xB6r att spara n\xC3\xA4tverksinst\xC3\xA4llningarna. Vill du b\xC3\xB6rja?", "ネットワーク設定をセーブするためのディスクの空き容量が足りません。スタートしますか?"},
            {"Damaged data found in the save file. The launcher can restore a backup. Continue anyway?",
             "Donn\xC3\xA9" "es endommag\xC3\xA9" "es dans le fichier de sauvegarde. Le lanceur peut restaurer une copie de sauvegarde. Continuer quand m\xC3\xAA" "me ?",
             "Besch\xC3\xA4" "digte Daten in der Speicherdatei gefunden. Der Launcher kann eine Sicherung wiederherstellen. Trotzdem fortfahren?",
             "Trovati dati danneggiati nel file di salvataggio. Il launcher pu\xC3\xB2 ripristinare una copia di sicurezza. Continuare comunque?",
             "Se han encontrado datos da\xC3\xB1" "ados en el archivo de guardado. El lanzador puede restaurar una copia de seguridad. \xC2\xBF" "Continuar de todos modos?",
             "Beschadigde gegevens gevonden in het opslagbestand. De launcher kan een reservekopie terugzetten. Toch doorgaan?",
             "Skadad data hittades i sparfilen. Startprogrammet kan \xC3\xA5terst\xC3\xA4lla en s\xC3\xA4kerhetskopia. Forts\xC3\xA4tt \xC3\xA4nd\xC3\xA5?", "セーブファイルに破損したデータがあります。ランチャーでバックアップに戻せます。このまま続けますか?"},
            // (batch B, B2) the controller messages
            {"Controller %1 is disconnected. Reconnect it to continue.", "La manette %1 est d\xC3\xA9" "connect\xC3\xA9" "e. Reconnectez-la pour continuer.",
             "Controller %1 ist getrennt. Schlie\xC3\x9F" "e ihn wieder an, um fortzufahren.", "Il controller %1 \xC3\xA8 scollegato. Ricollegalo per continuare.",
             "El mando %1 est\xC3\xA1 desconectado. Vuelve a conectarlo para continuar.",
             "Controller %1 is losgekoppeld. Sluit hem opnieuw aan om verder te gaan.",
             "Handkontroll %1 \xC3\xA4r fr\xC3\xA5nkopplad. Anslut den igen f\xC3\xB6r att forts\xC3\xA4tta.", "コントローラ%1が外れています。続けるにはもう一度接続してください。"},
            {"No controller is connected. Connect a controller to continue.",
             "Aucune manette n'est connect\xC3\xA9" "e. Connectez une manette pour continuer.",
             "Kein Controller angeschlossen. Schlie\xC3\x9F" "e einen Controller an, um fortzufahren.",
             "Nessun controller collegato. Collega un controller per continuare.",
             "No hay ning\xC3\xBAn mando conectado. Conecta un mando para continuar.",
             "Er is geen controller verbonden. Verbind een controller om verder te gaan.",
             "Ingen handkontroll \xC3\xA4r ansluten. Anslut en handkontroll f\xC3\xB6r att forts\xC3\xA4tta.", "コントローラが接続されていません。続けるにはコントローラを接続してください。"},
            {"Please reconnect controller %1.", "Veuillez reconnecter la manette %1.", "Bitte schlie\xC3\x9F" "e Controller %1 wieder an.",
             "Ricollega il controller %1.", "Vuelve a conectar el mando %1.", "Sluit controller %1 opnieuw aan.", "Anslut handkontroll %1 igen.", "コントローラ%1をもう一度接続してください。"},
            // (batch B, B2) 187: damaged data, overwrite it?
            {"The saved game data appears to be damaged. The launcher can restore a backup. Overwrite it with a new save?",
             "Les donn\xC3\xA9" "es sauvegard\xC3\xA9" "es semblent endommag\xC3\xA9" "es. Le lanceur peut restaurer une copie de sauvegarde. Les remplacer par une nouvelle sauvegarde ?",
             "Die gespeicherten Spieldaten scheinen besch\xC3\xA4" "digt zu sein. Der Launcher kann eine Sicherung wiederherstellen. Mit einem neuen Spielstand \xC3\xBC" "berschreiben?",
             "I dati salvati sembrano danneggiati. Il launcher pu\xC3\xB2 ripristinare una copia di sicurezza. Sovrascriverli con un nuovo salvataggio?",
             "Los datos guardados parecen da\xC3\xB1" "ados. El lanzador puede restaurar una copia de seguridad. \xC2\xBF" "Sobrescribirlos con una nueva partida guardada?",
             "De opgeslagen gegevens lijken beschadigd. De launcher kan een reservekopie terugzetten. Overschrijven met een nieuwe opslag?",
             "Den sparade speldatan verkar vara skadad. Startprogrammet kan \xC3\xA5terst\xC3\xA4lla en s\xC3\xA4kerhetskopia. Skriva \xC3\xB6ver den med en ny sparfil?", "セーブしたゲームデータが破損しているようです。ランチャーでバックアップに戻せます。新しいセーブで上書きしますか?"},
        };
        static const char* const kLang[7] = {"FR", "GE", "IT", "SP", "DU", "SW", "JA"};
        int l = 0;
        for (int i = 0; i < 7; ++i)
            if (code == kLang[i]) l = i + 1;
        return k < kCount ? kText[k][l] : "";
    }

private:
    static CardWords*& instance() { static CardWords* p = nullptr; return p; }
    static void lookup(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*lookup_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    std::string language_;
    std::uint32_t written_ = 0;   // (a bit per id: its slot written)
};

inline bool CardWords::install(HookTable& hooks) {
    if (const char* e = std::getenv("B3NATIVE_CARD_WORDS"); e && e[0] == '0' && !e[1]) return false;
    if (!hooks.has_row(kLookup)) return false;
    std::string error;
    if (!hooks.install("port:card_words", {{kLookup, HookLayer::kPort, &lookup, &lookup_}}, &error)) {
        std::fprintf(stderr, "card_words: %s: off\n", error.c_str());
        return false;
    }
    instance() = this;
    return true;
}

inline void CardWords::lookup(const b3host::CallArgs& a, b3host::CallResult& r) {
    CardWords* p = instance();
    const int k = (a.gpr[0].w[0] & 0x1FFFFFFFu) == kStrings ? index_of(a.gpr[1].w[0]) : -1;
    if (k < 0) {
        p->lookup_(a, r);
        return;
    }
    const b3host::gaddr at = slot_at(static_cast<std::size_t>(k));
    if (!(p->written_ & (1u << k))) {   // UTF-8 -> UTF-16 (the BMP), once
        const char* s = text(static_cast<std::size_t>(k), p->language_);
        std::uint32_t n = 0;
        for (std::size_t i = 0; s[i] && n + 1 < kSlot / 2;) {
            std::uint32_t c = static_cast<unsigned char>(s[i]);
            if (c >= 0xE0 && s[i + 1] && s[i + 2]) { c = (c & 0x0F) << 12 | (static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6 | (static_cast<unsigned char>(s[i + 2]) & 0x3F); i += 3; }
            else if (c >= 0xC0 && s[i + 1]) { c = (c & 0x1F) << 6 | (static_cast<unsigned char>(s[i + 1]) & 0x3F); i += 2; }
            else ++i;
            b3host::store<std::uint16_t>(at + 2u * n++, static_cast<std::uint16_t>(c));
        }
        b3host::store<std::uint16_t>(at + 2u * n, 0);
        p->written_ |= 1u << k;
    }
    r = b3host::CallResult{};
    r.v0.w[0] = at;
}

}  // namespace b3native

#endif
