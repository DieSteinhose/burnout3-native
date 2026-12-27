// online_box_guard.h -- repl-box (online replacement §9, 2026-12-16: the old online section gone -- no old
// page entered, drawn or heard): the game's message box, its front-end sounds and the guard check while ONLINE.
//
// The message box. Every box the game raises goes through CB3MessageBox::Prepare func_0032D080 (component D_01E898E8,
// (component, type, string id, ...)) -- CB3ErrorPage::Prepare 0x352290 (the "EA server connection timed out" of live 6c,
// func_0041E3C0) included [C retail asm: 283 call sites, 254 with a constant id; the other 29 take CB3NetworkManager's
// GetErrorString 0x26CFC0 / GetAdapterErrorString 0x26D1E0 / GetBuddyErrorString 0x26CCC0, three jump-table switches
// whose ids are all listed; 165 ids in all]. While ONLINE and not racing (a race's pause boxes stay the game's: §9.3):
//   - the game's Prepare still runs (the page's state as the game expects it) and the box is hidden at once: never drawn;
//   - a progress box (types 0 / 1 / 3: nothing to answer) is that alone;
//   - a box the table maps (kMap) shows our words: "leave" ones (the connection or the game gone) our message, then the
//     hub (online_ui's leave_to_hub); the sign-in's left to online_ui (its frame takes the box being up as the sign-in
//     refused: one message, not two); the others our message, and the box answered as its own button would;
//   - any other box is shown as OUR box carrying the game's own text (its string lookup) and its own choices, never
//     dropped (review §9.5.6), and logged "online guard: unmapped message box <type>/<id>" so it gets mapped;
//   - a box with a choice is asked in our popup and the player's answer fed back as the box's own code: its Update
//     func_0032B2C0 returns D_004A4A10[type][choice] on Confirm [C decomp func_0032B2C0.cpp, matching], so the wrapped
//     Update returns that code once the answer is in (15, "nothing yet", until then), and the page goes on as with the
//     game's box. With no popup at hand (mid-transit, or no ask function): NO, then the hub.
// The box's sound and the front end's page-transit sounds (CB3HUDSoundManager's FE* / GeneralPopup /
// FEOnlineUpdatePlayersInGame on D_01E7A800; StartLeadOut plays FEBack) are withheld while ONLINE and not racing, except
// on car select (the game's own page, kept). online_ui's own calls -- its message carrier (string 3997), its notes, its
// screens' sounds -- run inside a PortBox scope and pass untouched.
//
// The guard check (pkgcheck `guard <log>`): "online guard: old page %08X prepared" when a page other than car select is
// entered while ONLINE and not racing (CB3ErrorPage D_01E95B4C included: review §9.5.5), and "online guard: message box
// %u/%u shown" when the game's box becomes visible while ONLINE (online_ui's own carrier included: it goes too).
// Report-only until the rest of the replacement lands (GUARD=1 in tools/native/online_pkgcheck.sh collects them).
// Each line carries its VBlank ("... at VBlank N"), and the race's end is marked here ("online guard: mark race-end at
// VBlank N"; online_ui marks a leave and our hub's landing): the strict check (online_guard_strict.sh guard_strict, the
// acceptance steps) takes the window from each race's end / leave to the hub, with its two page lists.
//
// Installed under online_ui's hooks on the same functions (the port layer: the last installed is on top), so online_ui
// decides first and this guards what still reaches the game. Only while online play is on (native_play installs it with
// online_ui): offline runs never have it, the golden is untouched.
#ifndef B3NATIVE_ONLINE_BOX_GUARD_H
#define B3NATIVE_ONLINE_BOX_GUARD_H

#include "b3host/fiber_tls.h"
#include "hook_table.h"
#include "online_texts.h"
#include "platform.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace b3native {

class OnlineBoxGuard {
public:
    static constexpr b3host::gaddr kPrepare = 0x0032D080u;   // CB3MessageBox::Prepare(component, type, string id, ...)
    static constexpr b3host::gaddr kUpdate = 0x0032B2C0u;    // its Update(component, pad, ...): 15 nothing, else the answer
    static constexpr b3host::gaddr kBox = 0x01E898E8u;       // the box (D_01E898E8): +0xA shown, +0xC the choice
    static constexpr b3host::gaddr kAnswers = 0x004A4A10u;   // D_004A4A10: per type 8 bytes, the code of choice 0 / 1
    static constexpr b3host::gaddr kCurrentPage = 0x01E90430u, kCarSelectPage = 0x01E94EF0u, kErrorPage = 0x01E95B4Cu;
    // the main menu (D_01E94C40, pc_menu.h kMainMenu): the page the player sees when ONLINE is pressed (its select sound is
    // that press's) and back on leaving: its sounds are the player's, never withheld (menus' m4: withheld at VBlank 18300)
    static constexpr b3host::gaddr kMainMenuPage = 0x01E94C40u;
    static constexpr b3host::gaddr kInRace = 0x0064D370u;    // non-zero in a race (custom_soundtrack.h)
    static constexpr b3host::gaddr kLookup = 0x00271A00u, kStrings = 0x0051BA44u;   // the string lookup, GLOBALUS.BIN's table
    static constexpr std::uint32_t kNothing = 15;
    // CB3HUDSoundManager's front-end sounds [C decomp names, config/symbol_addrs_b3names.txt]
    // CB3HUDSoundManager::PlayHudSound(id, bank, ...) [C 0x2858C0, B3SoundHUDManager.cpp]: every HUD sound, the FE ones'
    // and the others' (the results' and awards' jingles); the catch-all behind kSounds (logged by its 64-bit id). The
    // music stream and EA TRAX are RW Audio streams, not this: they play on.
    static constexpr b3host::gaddr kPlayHud = 0x002858C0u;
    // Every other sound path, at the sound engine (every path; fixes153's behaviour digest hooks the same):
    // CGtSoundVirtualVoice::Start(params) [C 0x387A90] -- every sample voice (the HUD's, a page's jingle, a voice line);
    // CGtSoundStream::AttachMedia(path) [C 0x386790, bool] -- every stream's file: the music (tracks\_EATrax*.rws: EA
    // TRAX, the custom soundtrack in its place; tracks\_femain.rws: the front end's) plays on; any other (a DJ bank, a stinger, a page's stream) is not
    // attached while a hidden page is up (false: "not attached", as for a missing file: nothing plays)
    static constexpr b3host::gaddr kVoiceStart = 0x00387A90u, kAttachMedia = 0x00386790u;
    // CB3MessageBoxComponent::Release [C 0x0032B530]: its two scene objects (+0x80, +0x84) destroyed with no check, then
    // zeroed. A note hidden here (hide(): the box's own Release right after its Prepare) is taken down again by its page
    // (RESULTS' second Cross: func_003C1390, state 4 -> 0; about thirty pages do the same): a second Release destroyed null
    // objects -- a crash. A box with neither object is released already: nothing done
    static constexpr b3host::gaddr kRelease = 0x0032B530u;
    static constexpr b3host::gaddr kSounds[] = {0x002851A0u, 0x002851E0u, 0x002852A0u, 0x00285340u, 0x002853F0u, 0x002854A0u,
                                                0x002854E0u, 0x00285520u, 0x00285BC0u, 0x002870C0u};

    // What a mapped box stands for
    // kQuiet: online_ui's -- the game's box left to it untouched: its frame takes the box being up as the sign-in refused
    // (hides it, answers it OK, says "Couldn't connect", back to the main menu); one message, not two
    // kLeaveYes: as kLeave, but no hub of ours: the box answered YES (its first button) through its Update once the
    // message is out -- online_ui's hook on that Update takes the answer (2868 DISCONNECTED on a joiner: the host gone ->
    // this player's own lobby again; its cleanup runs on that answer)
    enum Kind : std::uint8_t { kLeave, kMessage, kAsk, kQuiet, kLeaveYes };
    struct Entry { std::uint16_t id; Kind kind; online_texts::T text; };

    // online_ui's side (native_play sets it): our message (OK), our question (its answer to `done`: 1 yes / OK, 0 no or
    // Back, -1 closed by the port; false: no popup can be shown now), back to the hub, the language
    struct Ui {
        std::function<void(const std::string& text, const std::string& title)> show;
        std::function<bool(const std::string& text, const std::string& title, std::function<void(int)> done)> ask;
        std::function<void()> to_hub;
        std::function<std::string()> language;
    };

    // online_ui's own calls of the box and of the sounds: passed untouched (thread-local depth)
    struct PortBox {
        PortBox() { ++depth(); }
        ~PortBox() { --depth(); }
        PortBox(const PortBox&) = delete;
        PortBox& operator=(const PortBox&) = delete;
        static int& depth() { thread_local int d = 0; return d; }
        // fibersd: the depth is the running guest thread's (a guest call inside a PortBox can be preempted under fibers)
        static inline const bool slot_ = b3host::fiber_tls::add({"portbox_depth", sizeof(int), [](void* s){ *static_cast<int*>(s) = 0; },
                                                                 [](void* s){ std::swap(depth(), *static_cast<int*>(s)); }, nullptr});
    };

    // online_ui's own call of the box or a sound (polish): the call inside a PortBox scope
    template <class R = void, class... A>
    static R port_call(b3host::gaddr fn, const A&... args) { PortBox own; return b3host::call_guest<R>(fn, args...); }
    // (PortBox covers both: the box's Prepare / Update and the front-end sounds; online_ui's screens play their own select /
    // back sounds through port_call or inside a PortBox)

    bool install(HookTable& hooks);
    void set_ui(Ui ui) { ui_ = std::move(ui); }
    // menus (§7, online_screens.h: leave_message / refuse_message): the event's own words where more is known than the
    // box says (who kicked, the host's name, the game's player count). Asked for each leave and message box with its id
    // and the guard's generic text; false: the guard's text stays. A leave with ask: a Yes / No after the hub, its answer
    // to after_leave (the host-left "Make your own?" YES: CREATE GAME); an OK message's ask is ignored.
    struct Words { std::string title, line; bool ask = false; };
    void set_words(std::function<bool(std::uint32_t id, online_texts::T generic, Words& out)> f) { words_ = std::move(f); }
    void set_after_leave(std::function<void(std::uint32_t id, bool yes)> f) { after_leave_ = std::move(f); }
    // menus (2026-12-17: old pages' sounds were heard underneath): while `hidden` says so (menus' RESULTS
    // over the in-race results 0x01E95950 and the waiting page 0x01E95858, kInRace still set) the front-end sounds are
    // withheld as on any old online page; each withheld sound logged "online guard: old sound: ..." (FAIL in strict)
    void set_hidden(std::function<bool()> f) { hidden_ = std::move(f); }
    void vblank();   // the guard's page / box watch (native_play, each VBlank)
    ~OnlineBoxGuard() { if (instance() == this) instance() = nullptr; }
    friend struct OnlineBoxGuardTest;   // (tests/test_online_box_guard.cpp: an answer asked for twice in a frame)

    static const Entry* find(std::uint32_t id);
    static const std::vector<Entry>& map();
    // the box's answer code for `choice` (0 the first button: OK / YES, 1 the second: NO) [C D_004A4A10, read from RAM]
    static std::uint32_t answer_code(std::uint32_t type, std::uint32_t choice) {
        if (type > 9 || choice > 1) return kNothing;
        return b3host::load<std::uint32_t>(kAnswers + 8u * type + 4u * choice);
    }
    static bool progress(std::uint32_t type) { return type == 0 || type == 1 || type == 3; }   // nothing to answer
    // menus (stage 6, RESULTS over the in-race results): the game's "WAITING FOR OTHER PLAYERS / CANCEL" box (string 774,
    // type 0) is held hidden as a note, its Update the game's own (the wait runs out by itself when the others finish),
    // and while it is up menus' Leave feeds its CANCEL back: answer_results_wait(0) -> its next Update returns
    // D_004A4A10[type][0] once, as the button would. The pad stays menus' (its screen withholds it from the game).
    static constexpr std::uint32_t kResultsWait = 774;
    static bool results_waiting() { const OnlineBoxGuard* p = instance(); return p && p->waiting_ && !p->wait_answered_; }
    static bool answer_results_wait(std::uint32_t choice) {
        OnlineBoxGuard* p = instance();
        if (!p || !p->waiting_ || p->wait_answered_) return false;
        p->wait_code_ = answer_code(p->wait_type_, choice);
        p->wait_answered_ = true;
        std::fprintf(stderr, "[online-guard] VBlank %llu: the game's box %u answered %u (menus' Leave)\n",
                     static_cast<unsigned long long>(platform::vblank_count()), kResultsWait, p->wait_code_);
        return true;
    }
    static bool two_choices(std::uint32_t type) { return type >= 4 && type <= 7; }

private:
    static OnlineBoxGuard*& instance() { static OnlineBoxGuard* p = nullptr; return p; }
    // ONLINE and not racing; "racing" is the race itself: from the moment our RESULTS is up after an online race
    // (results(): online_ui's results_on, menus' screen) the pages the game prepares and the sounds they play are
    // checked as any old page's, though kInRace is still set
    bool results() const { return hidden_ && hidden_(); }
    bool active() const {
        return platform::online_in_section() && (b3host::load<std::uint64_t>(kInRace) == 0 || results());
    }
    std::string text(online_texts::T t) const { return online_texts::online_text(t, ui_.language ? ui_.language() : std::string()); }
    std::string game_text(std::uint32_t id) const;
    static void hide() {   // the box hidden as the game does it, only while shown [C func_00316210]
        if (b3host::load<std::uint8_t>(kBox + 0xAu) == 0) return;
        const b3host::gaddr vt = b3host::load<std::uint32_t>(kBox) & 0x01FFFFFFu;
        b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0xC) & 0x01FFFFFFu, kBox);
    }
    void answer_no_then_hub(std::uint32_t type, const char* why);
    // online_ui called inside a PortBox scope: its own box calls (its message carrier) are not taken for the game's
    void say(const std::string& words, const std::string& title = std::string()) { PortBox own; if (ui_.show) ui_.show(words, title); }
    void hub() { PortBox own; if (ui_.to_hub) ui_.to_hub(); }

    static void prepare(const b3host::CallArgs& a, b3host::CallResult& r);
    static void update(const b3host::CallArgs& a, b3host::CallResult& r);
    static void sound(const b3host::CallArgs& a, b3host::CallResult& r, std::size_t k);
    static void play_hud(const b3host::CallArgs& a, b3host::CallResult& r);
    static void voice_start(const b3host::CallArgs& a, b3host::CallResult& r);
    static void attach_media(const b3host::CallArgs& a, b3host::CallResult& r);
    static void release(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*release_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    std::uint64_t released_again_ = 0;
    // an answer given (2026-12-23): a page may ask its box twice in one frame -- the race results page's state 2
    // [C func_003C1090] tests "== 5" (NO) then "== 4" (YES); given to the first call only, a YES went to the test for NO
    // and was lost. As the game's own box, every call of that VBlank gets it, until the page releases or prepares the
    // box again (then the game's own answer: 15 for a released box)
    bool given_ = false;
    std::uint32_t given_code_ = 0;
    std::uint64_t given_at_ = 0;
    bool given_now() const { return given_ && given_at_ == platform::vblank_count(); }
    void give(std::uint32_t code) { given_ = true; given_code_ = code; given_at_ = platform::vblank_count(); }
    bool hidden_sound(b3host::gaddr page) const {
        return active() && PortBox::depth() == 0 && page != kCarSelectPage && page != kMainMenuPage;
    }
    bool first_said(std::uint64_t id, b3host::gaddr page);   // (once per sound and page)
    template <std::size_t K>
    static void sound_k(const b3host::CallArgs& a, b3host::CallResult& r) { sound(a, r, K); }

    void (*prepare_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*update_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*sounds_[sizeof kSounds / sizeof kSounds[0]])(const b3host::CallArgs&, b3host::CallResult&) = {};
    void (*play_hud_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*voice_start_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*attach_media_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    std::vector<std::uint64_t> hud_said_;   // (the HUD sounds logged on sound_page_)
    Ui ui_;
    std::function<bool(std::uint32_t, online_texts::T, Words&)> words_;   // menus' §7 words (none: the guard's)
    std::function<void(std::uint32_t, bool)> after_leave_;
    std::function<bool()> hidden_;   // menus' RESULTS up (none: only ONLINE and not racing)
    b3host::gaddr sound_page_ = 0;   // (the page the "old sound" lines were said for: once per sound and page)
    // the box the guard holds: its kind, and the code its Update gives once answered (kNothing until then)
    bool held_ = false, answered_ = false;
    std::uint32_t held_type_ = 0, held_id_ = 0, code_ = kNothing;
    // where code_ came from, for the hidden press's line (checks tell the player's answers from ours): "the player's",
    // "closed by us", "no popup", "the box's OK", "not here", "the leave's YES"
    const char* source_ = "";
    std::uint64_t held_serial_ = 0;   // (a later box replaces an earlier one's pending answer)
    // the watch
    std::uint32_t last_type_ = 0, last_id_ = 0;
    bool last_port_ = false;
    b3host::gaddr last_page_ = 0;
    bool box_was_shown_ = false, was_active_ = false, was_racing_ = false;
    // the results' wait box (kResultsWait): up since its Prepare on wait_page_; menus' answer to give once
    bool waiting_ = false, wait_answered_ = false;
    // phase B's acceptance (online: zero hidden presses): each answer fed to the game's hidden box through its
    // Update, one line in online_pkgcheck's form ("online guard: hidden press: <where> at VBlank N")
    void hidden_press(std::uint32_t id, const char* which, std::uint32_t code, const char* source = "") const {
        std::fprintf(stderr, "online guard: hidden press: box %u's %s (code %u%s%s) through the game at VBlank %llu\n", id, which, code,
                     *source ? "; " : "", source, static_cast<unsigned long long>(platform::vblank_count()));
    }
    std::uint32_t wait_type_ = 0, wait_code_ = 0;
    b3host::gaddr wait_page_ = 0;
    std::uint64_t sounds_withheld_ = 0;
    std::uint32_t sound_said_ = 0;   // (a bit per sound: withheld once logged)
};

// ---- the table: the ids the online flow can meet, our words or the action [retail asm call sites, see the header] ----
inline const std::vector<OnlineBoxGuard::Entry>& OnlineBoxGuard::map() {
    namespace t = online_texts;
    static const std::vector<Entry> m = [] {
        std::vector<Entry> v;
        auto add = [&v](std::initializer_list<std::uint16_t> ids, Kind k, t::T text) { for (auto i : ids) v.push_back({i, k, text}); };
        // the connection gone (the lobby / DirtySock error paths, CB3ErrorPage's DISCONNECTED, the EA server timeout of
        // live 6c, GetErrorString's timeout / not connected, "unable to open communications"): our message, the hub
        add({2870, 110, 109, 1152, 1167, 962, 108}, kLeave, t::kGuardConnLost);
        add({2868}, kLeaveYes, t::kGuardConnLost);   // (online_ui's cleanup on its YES)
        // the game gone (no longer exists, unknown room / host / game id, not in the game): our message, the hub
        add({83, 1117, 1125, 1168, 1130, 1129, 1170}, kLeave, t::kGuardGameGone);
        add({1124}, kLeave, t::kGuardRemoved);   // kicked out of the room
        // a join refused: our message (the page goes where its OK sends it)
        add({1145, 1180}, kMessage, t::kGuardGameFull);
        add({3250, 1192, 1189, 1126, 1131, 26, 99, 1111, 1144, 1135}, kMessage, t::kGuardCantJoin);
        add({2876, 2877}, kMessage, t::kGuardOtherHz);
        add({949}, kMessage, t::kRoomSeriesChanged);   // (the room's CAR SERIES HAVE CHANGED: its OK to car select)
        // the sign-in (the lobby server's login, the authentication, the adapter, the server busy): online_ui's own (its
        // frame sees the box up: "the sign-in failed", Couldn't connect, back to the main menu); untouched here
        add({111, 112, 113, 182, 1106, 1107, 1109, 1110, 1115, 1136, 1137, 1138, 1139, 1164, 1195, 1196, 1206, 89, 105, 107, 1119, 1120,
             1121, 1118, 1127, 1128, 1165, 1169, 1174, 1175, 1176, 1179, 1181, 1182},
            kQuiet, t::kGuardSignInFailed);
        // the PS2's EA account, persona, buddies, mail, memory card, network configuration, rankings, profile and feedback
        // pages' messages: not part of the port's online play (their pages are never entered; said if one ever comes)
        add({25, 27, 28, 33, 35, 36, 37, 39, 40, 41, 43, 44, 45, 47, 48, 49, 51, 52, 53, 55, 56, 57, 58, 59, 60, 64, 65, 66, 67, 207, 208,
             972, 1261, 1262, 1263, 2462, 2535, 3137, 3138, 3139, 77, 79, 130, 181, 190, 1001, 1002, 1003, 1004, 1005, 1006, 1058, 1059,
             1060, 1063, 1064, 117, 120, 121, 171, 175, 3691, 104, 106, 100, 986, 3997},
            kMessage, t::kGuardNotHere);
        // questions of those pages: answered NO (their action never wanted), said as above
        add({34, 38, 42, 46, 50, 54, 3136, 1061, 1077, 1080, 103, 122, 125, 116, 3445}, kAsk, t::kGuardNotHere);
        // the room's own questions (our ROOM asks its own: if the game's ever comes, asked in our words)
        add({84, 950}, kAsk, t::kGuardLeaveQ);
        add({953}, kAsk, t::kGuardKickQ);
        return v;
    }();
    return m;
}

inline const OnlineBoxGuard::Entry* OnlineBoxGuard::find(std::uint32_t id) {
    for (const Entry& e : map())
        if (e.id == id) return &e;
    return nullptr;
}

inline std::string OnlineBoxGuard::game_text(std::uint32_t id) const {   // the game's string (the player's language) as UTF-8
    const b3host::gaddr at = b3host::call_guest<std::uint32_t>(kLookup, kStrings, id) & 0x01FFFFFFu;
    std::string out;
    for (int i = 0; at && i < 512; ++i) {
        const std::uint32_t c = b3host::load<std::uint16_t>(at + 2u * static_cast<b3host::gaddr>(i));
        if (!c) break;
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) { out += static_cast<char>(0xC0 | c >> 6); out += static_cast<char>(0x80 | (c & 0x3F)); }
        else { out += static_cast<char>(0xE0 | c >> 12); out += static_cast<char>(0x80 | (c >> 6 & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    }
    return out.empty() ? text(online_texts::kGuardProblem) : out;
}

inline bool OnlineBoxGuard::install(HookTable& hooks) {
    if (!hooks.has_row(kPrepare) || !hooks.has_row(kUpdate)) {
        std::fprintf(stderr, "online_box_guard: the message box is not native: off\n");
        return false;
    }
    std::vector<Hook> specs = {{kPrepare, HookLayer::kPort, &prepare, &prepare_}, {kUpdate, HookLayer::kPort, &update, &update_}};
    using Fn = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static constexpr Fn kSoundFns[] = {&sound_k<0>, &sound_k<1>, &sound_k<2>, &sound_k<3>, &sound_k<4>,
                                       &sound_k<5>, &sound_k<6>, &sound_k<7>, &sound_k<8>, &sound_k<9>};
    static_assert(sizeof kSoundFns / sizeof kSoundFns[0] == sizeof kSounds / sizeof kSounds[0], "a handler per sound");
    for (std::size_t k = 0; k < sizeof kSounds / sizeof kSounds[0]; ++k)
        if (hooks.has_row(kSounds[k])) specs.push_back({kSounds[k], HookLayer::kPort, kSoundFns[k], &sounds_[k]});
    if (hooks.has_row(kPlayHud)) specs.push_back({kPlayHud, HookLayer::kPort, &play_hud, &play_hud_});
    if (hooks.has_row(kVoiceStart)) specs.push_back({kVoiceStart, HookLayer::kPort, &voice_start, &voice_start_});
    if (hooks.has_row(kAttachMedia)) specs.push_back({kAttachMedia, HookLayer::kPort, &attach_media, &attach_media_});
    if (hooks.has_row(kRelease)) specs.push_back({kRelease, HookLayer::kPort, &release, &release_});
    std::string error;
    if (!hooks.install("port:online_box_guard", specs, &error)) {
        std::fprintf(stderr, "online_box_guard: %s: off\n", error.c_str());
        return false;
    }
    instance() = this;
    std::fprintf(stderr, "online_box_guard: the game's message box and front-end sounds guarded while ONLINE (%zu ids mapped, %zu sounds)\n",
                 map().size(), specs.size() - 2);
    return true;
}

inline void OnlineBoxGuard::answer_no_then_hub(std::uint32_t type, const char* why) {
    code_ = two_choices(type) ? answer_code(type, 1) : answer_code(type, 0);
    source_ = "no popup";
    answered_ = true;
    std::fprintf(stderr, "[online-guard] VBlank %llu: box %u/%u answered %u with no popup (%s): the hub\n",
                 static_cast<unsigned long long>(platform::vblank_count()), held_type_, held_id_, code_, why);
    hub();
}

inline void OnlineBoxGuard::release(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineBoxGuard* p = instance();
    const b3host::gaddr box = a.gpr[0].w[0] & 0x01FFFFFFu;
    if (box == kBox) p->given_ = false;   // (released: an answer given this frame no longer stands)
    if (box && b3host::load<std::uint32_t>(box + 0x80u) == 0 && b3host::load<std::uint32_t>(box + 0x84u) == 0) {
        if (p->released_again_++ < 8)
            std::fprintf(stderr, "[online-guard] VBlank %llu: the game's box %08X released again (already released: nothing done; page %08X)\n",
                         static_cast<unsigned long long>(platform::vblank_count()), box, b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu);
        r = b3host::CallResult{};
        return;
    }
    p->release_(a, r);
}

inline void OnlineBoxGuard::prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineBoxGuard* p = instance();
    const std::uint32_t type = a.gpr[1].w[0], id = a.gpr[2].w[0];
    p->given_ = false;   // (a new box: an answer given to the last no longer stands)
    p->last_type_ = type;
    p->last_id_ = id;
    p->last_port_ = PortBox::depth() > 0;
    if (!p->last_port_) p->waiting_ = p->wait_answered_ = false;   // (another box: the wait's over)
    if (!p->active() || p->last_port_) {   // (not ONLINE, a race, or online_ui's own box: the game's)
        p->prepare_(a, r);
        return;
    }
    if (const Entry* q = find(id); q && q->kind == kQuiet) {   // online_ui's: the game's box, untouched (online_ui hides and answers it)
        p->prepare_(a, r);
        std::fprintf(stderr, "[online-guard] VBlank %llu: the game's box %u (type %u): online_ui's (a failed sign-in)\n",
                     static_cast<unsigned long long>(platform::vblank_count()), id, type);
        return;
    }
    p->prepare_(a, r);   // the game's Prepare: the box's state, its choice, as the page expects them
    hide();              // never drawn
    const std::uint64_t serial = ++p->held_serial_;
    p->held_ = true;
    p->answered_ = false;
    p->code_ = kNothing;
    p->source_ = "";
    p->held_type_ = type;
    p->held_id_ = id;
    const std::uint64_t v = platform::vblank_count();
    if (id == kResultsWait) {   // menus' RESULTS: held hidden, its Update the game's, its CANCEL menus' to give
        p->held_ = false;
        p->waiting_ = true;
        p->wait_type_ = type;
        p->wait_page_ = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        std::fprintf(stderr, "[online-guard] VBlank %llu: the game's wait box %u (type %u) held for the results (page %08X)\n",
                     static_cast<unsigned long long>(v), id, type, p->wait_page_);
        return;
    }
    if (progress(type)) {   // a note: nothing to answer, nothing shown
        p->held_ = false;
        std::fprintf(stderr, "[online-guard] VBlank %llu: the game's note %u (type %u) not shown\n", static_cast<unsigned long long>(v), id, type);
        return;
    }
    const std::uint32_t first = b3host::load<std::uint16_t>(kBox + 0xCu);   // its default button
    const Entry* e = find(id);
    if (!e) std::fprintf(stderr, "online guard: unmapped message box %u/%u (shown as ours with the game's text)\n", type, id);
    std::string words = e ? p->text(e->text) : p->game_text(id), title;
    Words mw;   // menus' §7 words for a leave or a message, where it knows more
    const bool theirs = e && (e->kind == kLeave || e->kind == kLeaveYes || e->kind == kMessage) && p->words_ && p->words_(id, e->text, mw) && !mw.line.empty();
    if (theirs) {
        words = mw.line;
        title = mw.title;
    }
    if (e && e->kind == kLeaveYes) {   // ours, then YES through the game's path (online_ui's hook takes it)
        p->code_ = answer_code(type, 0);
        p->source_ = "the leave's YES";
        p->answered_ = true;
        std::fprintf(stderr, "[online-guard] VBlank %llu: the game's box %u (type %u): ours%s, answered YES (%u) through the game\n",
                     static_cast<unsigned long long>(v), id, type, theirs ? (mw.ask ? " (menus' question)" : " (menus' words)") : "", p->code_);
        if (theirs && mw.ask && p->ui_.ask) {
            PortBox mine;
            if (p->ui_.ask(words, title, [p, id](int choice) {
                    std::fprintf(stderr, "[online-guard] VBlank %llu: the player answered %s to menus' question after box %u\n",
                                 static_cast<unsigned long long>(platform::vblank_count()), choice == 1 ? "YES" : "NO", id);
                    if (p->after_leave_) p->after_leave_(id, choice == 1);
                }))
                return;
        }
        p->say(words, title);
        return;
    }
    if (e && e->kind == kLeave) {   // the connection or the game gone: our message, the hub (the page left as it is)
        p->held_ = false;
        std::fprintf(stderr, "[online-guard] VBlank %llu: the game's box %u (type %u): ours%s, then the hub\n", static_cast<unsigned long long>(v), id, type,
                     theirs ? (mw.ask ? " (menus' question)" : " (menus' words)") : "");
        p->hub();
        if (theirs && mw.ask && p->ui_.ask) {   // menus' question after the hub: its answer to after_leave (none: the hub)
            PortBox mine;
            const bool asked = p->ui_.ask(words, title, [p, id](int choice) {
                std::fprintf(stderr, "[online-guard] VBlank %llu: the player answered %s to menus' question after box %u\n",
                             static_cast<unsigned long long>(platform::vblank_count()), choice == 1 ? "YES" : "NO", id);
                if (p->after_leave_) p->after_leave_(id, choice == 1);
            });
            if (asked) return;
        }
        p->say(words, title);
        return;
    }
    const bool ask = two_choices(type) || (e && e->kind == kAsk);
    if (!ask) {   // an OK: ours shown, the box answered as its OK (its default button) would at once
        p->code_ = answer_code(type, first <= 1 ? first : 0);
        p->source_ = "the box's OK";
        p->answered_ = true;
        std::fprintf(stderr, "[online-guard] VBlank %llu: the game's box %u (type %u): ours%s, answered %u\n", static_cast<unsigned long long>(v), id, type,
                     theirs ? " (menus' words)" : "", p->code_);
        p->say(words, title);
        return;
    }
    if (e && e->kind == kAsk && e->text == online_texts::kGuardNotHere) {   // a page the port has none of: NO, said
        p->code_ = answer_code(type, 1);
        p->source_ = "not here";
        p->answered_ = true;
        p->say(words);
        std::fprintf(stderr, "[online-guard] VBlank %llu: the game's question %u: answered NO (not part of the port's online play)\n",
                     static_cast<unsigned long long>(v), id);
        return;
    }
    // a question: ours, the player's answer fed back as the box's own (YES the first button, NO the second)
    PortBox own;   // (online_ui's popup: its own box calls pass)
    const bool asked = p->ui_.ask && p->ui_.ask(words, std::string(), [p, serial, type](int choice) {
        if (p->held_serial_ != serial || !p->held_) return;   // (a later box took its place)
        p->code_ = answer_code(type, choice == 1 ? 0 : 1);
        p->source_ = choice < 0 ? "closed by us" : "the player's";   // (-1: the popup closed by the port, close_msg)
        p->answered_ = true;
        std::fprintf(stderr, "[online-guard] VBlank %llu: the player answered %s: the box's code %u\n",
                     static_cast<unsigned long long>(platform::vblank_count()), choice == 1 ? "YES" : "NO", p->code_);
    });
    if (!asked) p->answer_no_then_hub(type, p->ui_.ask ? "no popup now" : "no question popup");
    else std::fprintf(stderr, "[online-guard] VBlank %llu: the game's question %u (type %u): asked as ours\n", static_cast<unsigned long long>(v), id, type);
}

inline void OnlineBoxGuard::update(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineBoxGuard* p = instance();
    if ((a.gpr[0].w[0] & 0x01FFFFFFu) == kBox && PortBox::depth() == 0 && p->given_now()) {   // (the answer given this VBlank: again)
        r = b3host::CallResult{};
        r.v0.w[0] = p->given_code_;
        return;
    }
    if (p->waiting_ && p->wait_answered_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kBox && PortBox::depth() == 0) {
        r = b3host::CallResult{};
        r.v0.w[0] = p->wait_code_;   // menus' Leave: the box's CANCEL, given for this VBlank
        p->hidden_press(kResultsWait, "CANCEL", p->wait_code_);
        p->give(p->wait_code_);
        p->waiting_ = p->wait_answered_ = false;
        return;
    }
    if (!p->held_ || (a.gpr[0].w[0] & 0x01FFFFFFu) != kBox || PortBox::depth() > 0) {
        p->update_(a, r);
        return;
    }
    r = b3host::CallResult{};
    if (!p->answered_) {   // (our popup still up: nothing yet, as the game's box gives while no button is pressed)
        r.v0.w[0] = kNothing;
        return;
    }
    r.v0.w[0] = p->code_;   // the page takes it as its box's answer (every call of this VBlank: give)
    p->hidden_press(p->held_id_, p->code_ == answer_code(p->held_type_, 0) ? "first button (OK / YES)" : "second button (NO)", p->code_, p->source_);
    p->give(p->code_);
    p->held_ = false;
    p->answered_ = false;
}

inline void OnlineBoxGuard::sound(const b3host::CallArgs& a, b3host::CallResult& r, std::size_t k) {
    OnlineBoxGuard* p = instance();
    const b3host::gaddr page = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
    const bool results = p->results();   // menus' RESULTS up (kInRace may still be set)
    if (!p->hidden_sound(page)) {
        p->sounds_[k](a, r);
        return;
    }
    r = b3host::CallResult{};   // withheld: an old page's or box's sound
    ++p->sounds_withheld_;
    if (page != p->sound_page_) {   // (once per sound and page)
        p->sound_page_ = page;
        p->sound_said_ = 0;
        p->hud_said_.clear();
    }
    if (!(p->sound_said_ & (1u << k))) {
        p->sound_said_ |= 1u << k;
        std::fprintf(stderr, "online guard: old sound: %08X on page %08X%s at VBlank %llu\n", kSounds[k], page, results ? " (under menus' RESULTS)" : "",
                     static_cast<unsigned long long>(platform::vblank_count()));
    }
}

inline bool OnlineBoxGuard::first_said(std::uint64_t id, b3host::gaddr page) {
    if (page != sound_page_) {
        sound_page_ = page;
        sound_said_ = 0;
        hud_said_.clear();
    }
    if (std::find(hud_said_.begin(), hud_said_.end(), id) != hud_said_.end()) return false;
    hud_said_.push_back(id);
    return true;
}

inline void OnlineBoxGuard::voice_start(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineBoxGuard* p = instance();
    const b3host::gaddr page = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
    if (!p->hidden_sound(page)) {
        p->voice_start_(a, r);
        return;
    }
    r = b3host::CallResult{};   // withheld: a voice of a hidden page (never started)
    ++p->sounds_withheld_;
    std::uint32_t h = 0x811C9DC5u;   // (the voice's parameters, 0x40 bytes: fixes153's digest names a start the same way)
    const std::uint32_t params = a.gpr[1].w[0];
    if (b3host::host_pointer(params, 0x40))
        for (std::uint32_t k = 0; k < 0x40; ++k) h = (h ^ b3host::load<std::uint8_t>(params + k)) * 0x01000193u;
    if (p->first_said((1ull << 63) | h, page))
        std::fprintf(stderr, "online guard: old sound: voice %08X on page %08X%s at VBlank %llu\n", h, page, p->results() ? " (under menus' RESULTS)" : "",
                     static_cast<unsigned long long>(platform::vblank_count()));
}

inline void OnlineBoxGuard::attach_media(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineBoxGuard* p = instance();
    const b3host::gaddr page = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
    char name[96] = {};
    const std::uint32_t at = a.gpr[1].w[0];
    for (std::uint32_t k = 0; k + 1 < sizeof name && b3host::host_pointer(at + k, 1); ++k)
        if (!(name[k] = static_cast<char>(b3host::load<std::uint8_t>(at + k)))) break;
    std::string up = name;
    for (char& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    // (EA TRAX -- the custom soundtrack plays in its place -- and the front end's music: music only goes through a stream,
    // never a voice: fixes153's sound digest)
    const bool music = up.find("_EATRAX") != std::string::npos || up.find("_FEMAIN") != std::string::npos;
    if (music || !p->hidden_sound(page)) {
        p->attach_media_(a, r);
        if (platform::online_in_section())   // (every stream attached while ONLINE, listed; music kept by name)
            std::fprintf(stderr, "[online-guard] VBlank %llu: stream %s attached on page %08X (%s)\n", static_cast<unsigned long long>(platform::vblank_count()),
                         name, page, music ? "music: kept" : p->hidden_sound(page) ? "?" : "not a hidden page: the race / car select / ours");
        return;
    }
    r = b3host::CallResult{};   // withheld: not attached (false), nothing plays
    ++p->sounds_withheld_;
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (char c : up) h = (h ^ static_cast<unsigned char>(c)) * 0x100000001B3ull;
    if (p->first_said(h | (1ull << 62), page))
        std::fprintf(stderr, "online guard: old sound: stream %s on page %08X%s at VBlank %llu\n", name, page, p->results() ? " (under menus' RESULTS)" : "",
                     static_cast<unsigned long long>(platform::vblank_count()));
}

inline void OnlineBoxGuard::play_hud(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineBoxGuard* p = instance();
    const b3host::gaddr page = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
    if (!p->hidden_sound(page)) {
        p->play_hud_(a, r);
        return;
    }
    r = b3host::CallResult{};   // withheld: a HUD sound of an old page (a jingle, a menu sound)
    ++p->sounds_withheld_;
    const std::uint64_t id = (static_cast<std::uint64_t>(a.gpr[1].w[1]) << 32) | a.gpr[1].w[0];
    if (p->first_said(id, page)) {
        std::fprintf(stderr, "online guard: old sound: HUD %016llX on page %08X%s at VBlank %llu\n", static_cast<unsigned long long>(id), page,
                     p->results() ? " (under menus' RESULTS)" : "", static_cast<unsigned long long>(platform::vblank_count()));
    }
}

inline void OnlineBoxGuard::vblank() {
    const bool act = active();
    const b3host::gaddr page = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
    const bool shown = b3host::load<std::uint8_t>(kBox + 0xAu) != 0;
    const unsigned long long v = platform::vblank_count();
    // strict windows (pkgcheck guard_strict): each line at its VBlank; the race's end marked here (online_ui marks a
    // leave and the hub's landing: "online guard: mark leave|hub at VBlank N")
    const bool racing = platform::online_in_section() && b3host::load<std::uint64_t>(kInRace) != 0 && !results();   // (our RESULTS up: the race over)
    if (was_racing_ && !racing && platform::online_in_section()) std::fprintf(stderr, "online guard: mark race-end at VBlank %llu\n", v);
    was_racing_ = racing;
    if (act && page != last_page_ && page != 0 && page != kCarSelectPage)
        std::fprintf(stderr, "online guard: old page %08X prepared at VBlank %llu%s\n", page, v, page == kErrorPage ? " (CB3ErrorPage)" : "");
    if (act && shown && !box_was_shown_)
        std::fprintf(stderr, "online guard: message box %u/%u shown at VBlank %llu%s\n", last_type_, last_id_, v, last_port_ ? " (online_ui's carrier)" : "");
    if (was_active_ && !act && sounds_withheld_)
        std::fprintf(stderr, "[online-guard] VBlank %llu: left ONLINE: %llu front-end sounds withheld\n",
                     static_cast<unsigned long long>(platform::vblank_count()), static_cast<unsigned long long>(sounds_withheld_));
    if (waiting_ && page != wait_page_) waiting_ = wait_answered_ = false;   // (the wait ran out: the page went on)
    last_page_ = page;
    box_was_shown_ = shown;
    was_active_ = act;
}

}  // namespace b3native

#endif
