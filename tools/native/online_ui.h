// online_ui.h -- the game's ONLINE pages as the port wants them (online redesign, approved 2026-12-11): main menu
// ONLINE straight to the ONLINE hub, signed in as the launcher's name and key; the hub's rows the port's; no EA account
// pages. Hooks on the hook table's port layer (hook_table.h), installed only when online play is on: offline runs never
// reach these functions with them (the golden stays byte-identical).
//
// Stage 0 (the map): B3NATIVE_ONLINE_TRACE_SCENES=1 logs the menu FSM's scene lookups (GetStateFromID 0x217690 on the menu
// FSM D_01EA2970: each new state's id and the functions of its vtable) and the online pages' message box (func_0032D080:
// its type and GLOBALUS.BIN string id), to map the path from the main menu to the hub.
#ifndef B3NATIVE_ONLINE_UI_H
#define B3NATIVE_ONLINE_UI_H

#include <atomic>
#include <chrono>
#include "guest_utf16.h"   // readfix (R17)
#include "test_events.h"   // (checks: the moments a step's key waits for)
#include "hook_table.h"
#include "platform.h"
#include "online_link.h"
#include "online_code.h"
#include "online_lobby.h"   // (set_params_tables: the game's track and crash stage ids for a host's PARAMS)
#include "player_key.h"
#include "port_map.h"
#include "stun.h"
#include "online_texts.h"
#include "online_ui_words.h"   // jpgame: the hub's own rows and the no-name message, every language
#include "online_create.h"   // perf: CREATE GAME without its pages
#include "online_after.h"    // perf: after a race without its pages
#include "platform_disc.h"    // (language_text: lost_message's words)
#include "online_screens.h"   // [menus hook] the screens in style A / the pre-race band (§8 stages 4-6)
#include "public_games.h"
#include "b3port/fileio.h"   // twoplayer: b3io::setenv (the session's note taken)
#include "b3asset/language.h"   // twoplayer: the host's language named on the joiner's keypad
#include "game_options.h"   // onlscreens: game_race_stage_now(), where a popup of ours may open
#include "rematch_params_hook.h"   // onlscreens: a rematch's params
#include "game_words_seen.h"   // onlscreens W3: the game's own end-of-race word
#include "online_rr_results.h"   // onlscreens W3: Road Rage's own results on our RESULTS
#include "online_msg_queue.h"   // onlscreens: the messages asked while a popup is up, each with its own buttons
#include "online_room_rules.h"   // onlscreens: who can join a game the port makes (one truth: the platform's flag)
#include "online_seats.h"   // twoplayer: a game's seats by its mode (Team Crush, Double Impact: two players)
#include "online_box_guard.h"   // polish (repl-box): PortBox / port_call for online_ui's own box and sound calls

#include <functional>
#include <memory>
#include <mutex>
#include <thread>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <functional>   // [menus hook] (menus_results_cancel)
#include <map>          // [menus hook] (menus_car_names_)
#include <string>

namespace b3native {
// twoplayer (two_player.h): TWO-PLAYER MODES' go -- native_play ends this run as APPLY AND RESTART does and starts the
// game again with these arguments (and B3NATIVE_BOOT_TO the host's START AT); g_start_at: this copy's START AT
inline bool g_two_player_restart = false;
inline std::vector<std::string> g_two_player_args;
inline int g_two_player_boot_to = 0;
inline int (*g_start_at)() = nullptr;

class OnlineUi {
public:
    static constexpr b3host::gaddr kGetState = 0x00217690u;      // CGtFSM::GetStateFromID(fsm, id)
    static constexpr b3host::gaddr kMenuFsm = 0x01EA2970u;
    static constexpr b3host::gaddr kOnlineBox = 0x0032D080u;     // the online pages' message box: (component, type, string id, ...)
    static constexpr b3host::gaddr kMainMenuPage = 0x003181E0u;  // the main menu page's input (row 3: ONLINE)
    static constexpr b3host::gaddr kPalShown = 0x01E3D595u;      // the PAL notice's "shown once" flag
    static constexpr b3host::gaddr kAdapter = 0x01E3D597u;       // "a network adapter": PrepareHardware's, from SMAP.IRX's load
    static constexpr b3host::gaddr kLoginState = 0x0034A4E0u;    // CB3OnlineLoginToLobbyState's handler (self, action, ...)
    static constexpr b3host::gaddr kCurrentState = 0x01EA2974u;  // the menu FSM's current state
    static constexpr b3host::gaddr kNetConfigList = 0x003464B0u; // CB3OnlineSelNetConfigPage::Update (the network settings list)
    static constexpr b3host::gaddr kMenuConfirm = 0x0022CFE0u;   // CB3InputManager::GetMenuConfirm(pad)
    static constexpr b3host::gaddr kFindGateway = 0x00233C50u;   // CGtNATDataManager::FindGatewayDevice (the game's UPnP search)
    static constexpr b3host::gaddr kBoxAnswer = 0x0032B2C0u;     // the online message box's answer (component, pad, 1): 4 yes / OK
    static constexpr std::uint32_t kLogoutText = 0x74;           // the ONLINE page's "log out?" (its Back)
    static constexpr b3host::gaddr kHubPrepare = 0x00323A10u;    // the ONLINE page's Prepare (its rows)
    static constexpr b3host::gaddr kHubEvents = 0x00323E30u;
    static constexpr b3host::gaddr kHubUpdate = 0x00323740u;      // CB3OnlineMenuPage::Update     // CB3OnlineMenuState::HandleMainMenuEvents(self, event)
    static constexpr b3host::gaddr kVSelectPrepare = 0x00321470u;   // CB3VSelectComponent::Prepare(component, selection, entries, width)
    static constexpr b3host::gaddr kVSelect = 0x01E89544u;
    static constexpr b3host::gaddr kHubSelected = 0x01E99844u;   // the ONLINE page's row (its selection data: row, count)
    static constexpr b3host::gaddr kLookup = 0x00271A00u;        // the string lookup (table, id) -> UTF-16 text
    static constexpr b3host::gaddr kStrings = 0x0051BA44u;       // GLOBALUS.BIN's table
    static constexpr std::uint32_t kCardCheckText = 120;          // "checking the memory card for the network settings" (a progress box)
    static constexpr std::uint64_t kMainMenuId = 0x94413FC035B0F871ull, kOpenConnId = 0x94414018F847A2EAull, kLoginId = 0x94414018F8506BD2ull,
                                   kHubId = 0x94414018F8512871ull;
    static OnlineUi*& instance() { static OnlineUi* p = nullptr; return p; }
    // a name as shown (2026-12-12): bare, its #number only when another in view has the same name (case ignored)
    static std::string shown_name(const std::vector<platform::OnlinePlayer>& view, const platform::OnlinePlayer& x) {
        return b3native::online::shown_name(x.name, x.number, [&] {
            std::vector<std::string> n;
            for (const auto& o : view) if (!(o.pub == x.pub)) n.push_back(o.name);
            return n;
        }());
    }
    // the player's account for the silent sign-in (the launcher's name and key: player_key.h account_fields), the
    // persona its name; empty: the game's own pages
    void set_account(const std::string& account, const std::string& password, const std::string& persona) {
        account_ = account;
        password_ = password;
        persona_ = persona;
    }
    bool install(HookTable& hooks);
    // MY PROFILE: the player's Name#TAG and key fingerprint (its invite code pins it); may the router be asked
    void set_identity(const std::string& display, const b3native::online::Fingerprint& fp, bool map_allowed) {
        display_ = display;
        fp_ = fp;
        map_allowed_ = map_allowed;
    }
    ~OnlineUi() { if (job_th_.joinable()) job_th_.join(); }
    // the disc's language pack ("" English), asked when a text is first written (it is known once the disc is read)
    void set_language(std::string (*fn)()) { language_ = fn; }
    void set_clipboard(void (*fn)(const char*)) { clipboard_ = fn; }   // (the renderer's, for COPY CODE)
    // the code keypad's typing (native_play: menu_mouse's port_text, the VBlank's typed characters, the renderer's paste)
    void set_typing(void (*on)(bool), std::string (*take)(), void (*paste)()) { typing_on_ = on; typed_ = take; paste_ = paste; }
    // online3: the renderer's host panel (pcpage.h host_panel_*: QUICK OPTIONS, FRIENDS: OPTIONS); `opened` at its opening
    // (native_play withholds the pad from the game from that VBlank, as for the paint panel)
    struct PanelFns {
        int (*open)(const char*) = nullptr;
        void (*rows)(const char*) = nullptr;
        int (*take)(char*, int) = nullptr;
        void (*close)() = nullptr;
        void (*opened)() = nullptr;
        void (*base)(const char*) = nullptr;   // online redesign: a screen drawn dimmed under the popup ("" none)
        void (*overlay)(const char*) = nullptr;   // the ROOM: a screen over the game's page, the game keeping the input ("" none)
        void (*old_page)(int) = nullptr;   // §9 phase A: an old online page current (the renderer: its framing only)
    };
    void set_panel(const PanelFns& f) { panel_ = f; }
    // QUICK OPTIONS' ROUTER PORT (Auto / Off): native_play's (the game's switch, and launcher.ini's online_map)
    void set_router(void (*fn)(bool allowed)) { router_ = fn; }
    // FRIENDS' status dots (native_play: gameview_native.h set_friend_dots): a colour per list row, empty for none
    void set_dots(void (*fn)(const std::vector<std::uint8_t>&)) { dots_ = fn; }
    // the waiting room's host Start prompt, drawn by the renderer (gameview_native set_start_prompt)
    void set_start_prompt(void (*fn)(bool)) { start_prompt_ = fn; }
    // each VBlank (native_play): the hidden ways in, the popups, FRIENDS' dots, a game made for the player (no presses:
    // the pages' own actions)
    // checks only: the moments a pkgcheck step's key waits for (test_events.h; native_play's B3NATIVE_KEYS_ON) -- car select
    // up and ready, once a visit
    bool car_said_ = false, song_said_ = false;
    void test_event_frame() {
        const bool car = (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kCarSelectPage && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5;
        if (car && !car_said_) b3native::test_events::fire("car-select");
        car_said_ = car;
        // [menus hook] "song": EA TRAX's now-playing popup coming up while signed in (a shot of a screen with its corner kept free)
        const bool song = !account_.empty() && song_popup_up();
        if (song && !song_said_) b3native::test_events::fire("song");
        song_said_ = song;
    }
    // phase B's first item (2026-12-17): a joiner whose host has gone -- its kick ('k'), its goodbye, or 10 s of
    // silence -- goes to its own lobby at once, the message over its hub (not the game's own wait for its lobby sessions,
    // ~3500 VBlanks, then its DISCONNECTED box; nor a sign-in's 30 s give-up). Not while racing (the race's own "lost
    // connection")
    bool host_gone_done_ = false, own_hub_now_ = false;
public:
    // phase B (menus' band, Esc Leave): this player out of an online race still loading -- the others told, the load stopped,
    // our hub. STUB until it is built: false (nothing done), so the band's key can be wired now
    // phase B (menus' band, Esc Leave): this player out of an online race still loading -- latched here; on the game's first
    // in-game tick (CB3Game state 5: RequestNewGameMode acts only there -- fixes153's reading of the decomp) the pause menu's
    // own QUIT sequence runs (CB3PauseState::Action 5 / 11), the front end opening on the sign-in to this player's own lobby
    // (SetInitialMenu: the open-connection scene), the link closed and the join cleared first: the others see this player
    // gone; the display held to our hub
    bool midload_leave_ = false;
    // a race's own stage (2026-12-23): the current stage record a race's [C 0x0051BA88: not the front end 0x0051A6A8] --
    // from its load to its results, its intro, pause and results pages included; online_racing() is only "the
    // accelerator read in the last few VBlanks", false on the intro, in the pause menu and while the controls are off
    static constexpr b3host::gaddr kIntroPage = 0x01E9584Cu, kPausePage = 0x01E94C94u;
    bool race_stage() const {
        const b3host::gaddr st = b3host::load<std::uint32_t>(0x0051BA88u) & 0x01FFFFFFu;
        return b3native::online::in_online_section() && st != 0 && st != 0x0051A6A8u;
    }
    // a join that cannot go on (refused, its game gone): this player's own lobby at once, the words kept for its hub
    void join_ended(const char* why) {
        join_reset();
        std::fprintf(stderr, "[online-ui] VBlank %llu: the join ended (%s): this player's own lobby\n", static_cast<unsigned long long>(platform::vblank_count()), why);
        set_wait("");
        online_create::release_current_page("the join ended");   // (the game list released, as the failed sign-in's way does)
        own_lobby_ = true;
        quick_in_ = 0;
        rejoin_scene();
    }
    bool leave_mid_load() {
        if (midload_leave_ || account_.empty() || !b3native::online::in_online_section()) return false;
        const bool loading = (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == 0x01E9583Cu;
        // (the race's intro page too -- the wait for the others under the band, which shows the key: the controls are off
        //  there, so online_racing() -- the accelerator read in the last VBlanks -- is false after its first few VBlanks)
        const bool intro = (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kIntroPage && race_stage();
        if (!loading && !intro && !platform::online_racing()) return false;
        midload_leave_ = true;
        midload_asked_at_ = platform::vblank_count();
        std::fprintf(stderr, "[online-ui] VBlank %llu: leave mid-load: asked (the race's first tick leaves; %s)\n", static_cast<unsigned long long>(platform::vblank_count()),
                     loading ? "the loading page" : intro ? "the race's intro page" : "the race driven");
        return true;
    }
    // midleave (2026-12-20): the front end asked for by the leave below can be taken back by the race itself -- the online
    // race's own first steps (CB3OnlineSingleRaceLogic::Update 0x38A6C0, its stage 1: the launch hold, func_00391B80) set
    // CB3Game's next state to 4 when they run after the leave's frame (which they do on some routes: EU/P1_V2), and the
    // race then went on with its online side gone (a crash ~50 VBlanks later). The requested mode (+0x2DA4C, the front
    // end) is still there then: the front end is asked for again at each in-game tick until the game takes it.
    bool midload_pending_ = false;
    std::uint64_t midload_tick_ = 0;   // (the load's first in-game tick, while waiting for the launch hold)
    bool midload_seen5_ = false, midload_held_ = false;
    int midload_after_ = 0;                  // (in-game ticks since the hold)
    std::string midload_words_, midload_title_;   // (the host gone while loading: its words for the hub)
    std::uint64_t midload_asked_at_ = 0;     // (checks: the VBlank the leave was asked)
    int midload_asks_ = 0;
    std::uint64_t midload_at_ = 0;
    void midload_frame() {
        static constexpr b3host::gaddr kGame = 0x004EE040u, kFrontEnd = 0x0051A6A8u;
        if (midload_pending_) {
            const std::uint32_t state = b3host::load<std::uint32_t>(kGame + 0x2DA90u), next = b3host::load<std::uint32_t>(kGame + 0x2DA8Cu);
            const std::uint32_t mode = b3host::load<std::uint32_t>(kGame + 0x2DA48u);
            const std::uint64_t v = platform::vblank_count();
            if (mode == kFrontEnd || state == 6 || state == 7 || next == 6) {
                if (mode == kFrontEnd || state != 5) {
                    midload_pending_ = false;
                    if (midload_asks_ > 1)
                        std::fprintf(stderr, "[online-ui] VBlank %llu: leave mid-load: the front end taken (asked %d times: the race's launch hold had taken it back)\n",
                                     static_cast<unsigned long long>(v), midload_asks_);
                }
            } else if (state == 5) {
                if (++midload_asks_ <= 4)   // (the log: the first few)
                    std::fprintf(stderr, "[online-ui] VBlank %llu: leave mid-load: the race took the front end back (next state %u): asked again\n",
                                 static_cast<unsigned long long>(v), next);
                b3host::call_guest<void>(0x00131F10u, kGame, kFrontEnd);   // RequestNewGameMode: the front end
            }
            if (midload_pending_ && v > midload_at_ + 600) {   // (never seen: the player still taken to the hub, told)
                midload_pending_ = false;
                std::fprintf(stderr, "[online-ui] VBlank %llu: leave mid-load: the front end not taken in 600 VBlanks (state %u, next %u, asked %d times): to the hub\n",
                             static_cast<unsigned long long>(v), state, next, midload_asks_);
                after_hub_message_ = tx(online_texts::kLeftRace);
                leave_to_hub();
            }
        }
        if (!midload_leave_) return;
        const std::uint32_t state = b3host::load<std::uint32_t>(kGame + 0x2DA90u);
        const b3host::gaddr cur_mode = b3host::load<std::uint32_t>(kGame + 0x2DA48u) & 0x01FFFFFFu;
        const bool loading_page = (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == 0x01E9583Cu;
        // midleave M2: the load ended another way (the host gone, this copy out of ONLINE): the leave is no longer asked --
        // never carried into a later race (an offline one included)
        if (!b3native::online::in_online_section() || (cur_mode == kFrontEnd && state == 5 && !loading_page && !platform::online_racing())) {
            midload_leave_ = false;
            midload_seen5_ = midload_held_ = false;
            midload_words_.clear();   // (the host's words kept for that leave: never said at a later one of this player's own)
            midload_title_.clear();
            std::fprintf(stderr, "[online-ui] VBlank %llu: leave mid-load: no longer asked (the load ended another way)\n",
                         static_cast<unsigned long long>(platform::vblank_count()));
            return;
        }
        // midleave M1: every online race logic holds its launch on one of its first in-game ticks (func_00391B80: next state 4)
        // -- the leave waits for that hold (a state 4 after the load's first in-game tick) and goes at the second in-game tick
        // after it (the logic's own update runs after this hook in a frame: at the first one it has not yet moved past its
        // hold, and the race's page comes up there), so the race does not take the front end back and no race page is
        // prepared after the leave; 120 VBlanks at most (then the re-ask above covers it)
        if (state != 5) {
            if (midload_seen5_ && state == 4) { midload_held_ = true; midload_after_ = 0; }
            return;   // (the load not over, or the hold's own tick)
        }
        const std::uint64_t now = platform::vblank_count();
        if (!midload_seen5_) { midload_seen5_ = true; midload_tick_ = now; return; }
        if (midload_held_ && ++midload_after_ < 2 && now < midload_tick_ + 120) return;
        if (!midload_held_ && now < midload_tick_ + 120) return;
        {
            const b3host::gaddr logic = cur_mode ? b3host::load<std::uint32_t>(cur_mode + 0x1B4u) & 0x01FFFFFFu : 0;
            const b3host::gaddr vt = logic ? b3host::load<std::uint32_t>(logic) & 0x01FFFFFFu : 0;
            std::fprintf(stderr, "[online-ui] VBlank %llu: leave mid-load: %s (the logic's Update %08X)\n", static_cast<unsigned long long>(now),
                         midload_held_ ? "after the race's launch hold" : "no launch hold in 120 VBlanks", vt ? b3host::load<std::uint32_t>(vt + 0x10u) : 0u);
        }
        midload_seen5_ = midload_held_ = false;
        midload_leave_ = false;
        leave_race_now("leave mid-load");
    }
    // out of an online race at once (a mid-load leave at its safe tick; the pause menu's QUIT): the others told, this
    // copy's link closed, its own lobby next, the race counted as ended with the choice "not the room" -- the pause
    // menu's own QUIT sequence, the front end opening on the sign-in to this player's own lobby
    void leave_race_now(const char* why) {
        static constexpr b3host::gaddr kGame = 0x004EE040u, kFrontEnd = 0x0051A6A8u;
        if (midload_pending_) {   // (a leave already under way -- the band's Leave, then the pause menu's QUIT: once)
            std::fprintf(stderr, "[online-ui] VBlank %llu: %s: a leave already under way (nothing more)\n", static_cast<unsigned long long>(platform::vblank_count()), why);
            return;
        }
        midload_leave_ = false;   // (asked by the band too: not done a second time at the race's tick)
        midload_seen5_ = midload_held_ = false;
        if (!b3native::online::joining()) b3native::platform::online_set_no_new_game(true);   // (the host: its players told first)
        std::fprintf(stderr, "online guard: mark leave joiner at VBlank %llu\n", static_cast<unsigned long long>(platform::vblank_count()));
        std::fprintf(stderr, "[online-ui] VBlank %llu: %s: out of the race, to this player's own lobby\n", static_cast<unsigned long long>(platform::vblank_count()), why);
        // (this player's own lobby next, the link closed: the others see this player gone -- as rejoin_scene's own_lobby_ path)
        b3native::platform::online_leave();
        set_env("B3NATIVE_ONLINE_JOIN", "");
        set_env("B3NATIVE_ONLINE_HOST_KEY", "");
        set_env("B3NATIVE_ONLINE_INDEX", "");
        joined_by_code_ = false;
        auto_join_ = auto_create_ = rejoin_find_ = rejoin_now_ = false;
        hub_mode_ = kMain;
        b3native::online::set_in_online_section(true);
        b3host::store<std::uint8_t>(0x01E6549Au, 1);
        b3host::store<std::uint32_t>(0x01E900B4u, 3);
        // (the way back is the after-race chain's -- its sign-in, behind its held display, to the ONLINE page: the race left
        //  counts as one ended, the results' choice "not the room" -- as step 8's way to the hub)
        raced_ = true;
        after_race_to_room_ = false;
        after_hub_message_ = midload_words_.empty() ? tx(online_texts::kLeftRace) : midload_words_;   // (over our hub when it comes, as the kick's notice; the host's words when it left)
        after_hub_title_ = midload_title_;
        midload_words_.clear();
        midload_title_.clear();
        // (the pause menu's QUIT: CB3PauseState::Action, action 5, its 11)
        b3host::call_guest<void>(0x0042F790u, 0x01ECD9F0u);
        set_scene(0x94413FA737AAA797ull);
        b3host::call_guest<void>(0x00130C20u, kFrontEnd, static_cast<b3host::ps2_ulong>(kOpenConnId));   // SetInitialMenu: the sign-in
        b3host::call_guest<void>(0x00131F10u, kGame, kFrontEnd);   // RequestNewGameMode: the front end
        if (b3host::call_guest<int>(0x00131E40u, kGame) != 0) b3host::store<std::uint8_t>(0x00665F2Bu, 1);
        midload_pending_ = true;   // (midleave: until the game has taken it, above)
        midload_asks_ = 1;
        midload_at_ = platform::vblank_count();
    }
    // checks only (--strict): B3NATIVE_ONLINE_TEST_LEAVE_MIDLOAD=<n> -- leave_mid_load() n VBlanks into the race's loading screen
    std::uint64_t midload_since_ = 0;
    bool midload_done_ = false;
    void test_midload_frame() {
        // checks only (midleave M2): B3NATIVE_ONLINE_TEST_MIDLOAD_HOSTGONE=<n> -- n VBlanks after a leave was asked during a
        // load, this copy's host taken as gone (host_gone_frame's own way to this player's own lobby): the load ends another
        // way, and the leave asked must be dropped
        static const int hg = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_MIDLOAD_HOSTGONE"); return e && *e ? std::atoi(e) : 0; }();
        if (hg > 0 && midload_leave_ && midload_asked_at_ && platform::vblank_count() >= midload_asked_at_ + static_cast<std::uint64_t>(hg)) {
            midload_asked_at_ = 0;
            own_hub_now_ = true;
            std::fprintf(stderr, "[online-ui] VBlank %llu: TEST: the host taken as gone while the race loads (B3NATIVE_ONLINE_TEST_MIDLOAD_HOSTGONE)\n",
                         static_cast<unsigned long long>(platform::vblank_count()));
        }
        static const int n = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_LEAVE_MIDLOAD"); return e && *e ? std::atoi(e) : 0; }();
        if (n <= 0 || midload_done_ || !b3native::online::in_online_section()) return;
        const bool loading = (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == 0x01E9583Cu;
        if (!loading) { midload_since_ = 0; return; }
        const std::uint64_t v = platform::vblank_count();
        if (!midload_since_) midload_since_ = v;
        else if (v >= midload_since_ + static_cast<std::uint64_t>(n)) { midload_done_ = true; leave_mid_load(); }
    }
    // polish's guard: a game box of the leaving kind (the host's game gone, the connection lost) for a joiner -- its words
    // already said: this copy's own lobby at once (next frame, outside the box's hook), not the game list's lead-out
    void guard_to_hub() {
        if (quick_in_) transit_by_guard_ = true;   // (lobbyfix: a transit under way ends at once -- quick_in_frame)
        if (b3native::online::joining()) { own_hub_now_ = true; return; }
        leave_to_hub();
    }
private:
    // a joiner's host gone, in words by what is known: its "no new game" or its goodbye came --
    // "<host> left, so the game ended."; only silence (its program closed, its network or this one's gone) -- the lost
    // connection, true in every case, with where to look
    void host_gone_words(std::string* title, std::string* line) const {
        const std::string host = b3native::platform::online_host_name();
        if (b3native::platform::online_host_done() || b3native::platform::online_host_said_bye()) {
            if (host_left_words()) host_left_words()(host, title, line);
            return;
        }
        const online_screens::Message m = online_screens::leave_message(online_screens::LeaveWhy::kConnectionLost, host.substr(0, host.find('#')), lang());
        if (title) *title = m.title;
        if (line) *line = m.line;
    }
    void host_gone_frame() {
        namespace on = b3native::online;
        if (!on::joining()) { host_gone_done_ = false; own_hub_now_ = false; return; }
        if (host_gone_done_ || account_.empty() || !on::in_online_section() || platform::online_racing()) return;   // (a sign-in to it too: not its 30 s give-up)
        // (2026-12-23: on the race's results pages RESULTS takes it -- the results still to read, its words there, on at a
        //  press or 10 s after its standings; the loading branch below took them away 2 s after they came)
        // (armed counts too: on RESULTS' first VBlank this runs before menus_results_frame puts it up)
        if (race_results_page(b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) && (menus_results_on_ || menus_results_armed_)) return;
        // (a running race's pause menu: the race goes on after it -- online_racing() is false there, the accelerator not read;
        //  its end and RESULTS deal with a host who has gone, as they do while driving)
        if ((b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kPausePage && race_stage() && platform::online_start_reached()) return;
        const bool port = b3native::platform::online_game_port_failed();
        if (!own_hub_now_ && !port && !b3native::platform::online_host_gone()) return;
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if (cur == 0 || cur == 0x01E94C40u) return;   // (an online page only: never the main menu's -- its page released there stops the game)
        // midleave: the host gone while this copy's race loads -- the lobby scene now crashed the game (its scene switched in
        // the middle of the load: OpenViewport, a VBlank later). The race's load ends without the host, so the copy leaves
        // it as a mid-load leave does, at its safe in-game tick, the host's words over the hub
        // (dropload, 2026-12-23: also once the track is loaded and the players wait for each other on the race's intro page
        //  -- the race's stage the game's mode, not yet racing: the lobby switched at once there, then the game's own leave
        //  of its game [C 0x339AB0] went through the closed lobby: a crash on every joiner when the host's copy died there)
        {
            const std::uint32_t gs = b3host::load<std::uint32_t>(0x004EE040u + 0x2DA90u);
            const b3host::gaddr mode = b3host::load<std::uint32_t>(0x004EE040u + 0x2DA48u) & 0x01FFFFFFu;
            if (cur == 0x01E9583Cu || gs == 4 || gs == 6 || gs == 7 || (mode != 0 && mode != 0x0051A6A8u /* the front end */)) {
                own_hub_now_ = false;
                host_gone_done_ = true;
                std::string title, line;
                if (b3native::platform::online_was_kicked(nullptr)) line = tx(online_texts::kGuardRemoved);
                else host_gone_words(&title, &line);
                midload_words_ = line.empty() ? tx(online_texts::kGuardGameGone) : line;
                midload_title_ = title;
                if (!midload_leave_) {
                    midload_leave_ = true;
                    midload_asked_at_ = 0;
                }
                std::fprintf(stderr, "[online-ui] VBlank %llu: the host has left while the race loads: out of it at its first safe tick\n",
                             static_cast<unsigned long long>(platform::vblank_count()));
                return;
            }
        }
        const bool by_guard = own_hub_now_;
        const bool in_game = quick_in_ == 0;   // (in the host's lobby or game, not a sign-in to it)
        own_hub_now_ = false;
        host_gone_done_ = true;
        const std::uint64_t v = platform::vblank_count();
        std::string by;
        const bool kicked = b3native::platform::online_was_kicked(&by);
        std::fprintf(stderr, "online guard: mark leave host-left at VBlank %llu\n", static_cast<unsigned long long>(v));
        std::fprintf(stderr, "[online-ui] VBlank %llu: %s: to this player's own lobby at once\n", static_cast<unsigned long long>(v),
                     kicked ? "put out of the game by its host" : "the host has left");
        std::string title, line;
        if (port) line = version_text();   // (no port for its game socket: why)
        else if (kicked) line = tx(online_texts::kGuardRemoved);
        else host_gone_words(&title, &line);
        if (!by_guard || after_hub_message_.empty()) {   // (the guard's own words, kept for the hub, stay)
            after_hub_title_ = title;
            after_hub_message_ = line.empty() ? tx(online_texts::kGuardGameGone) : line;
        }
        if (popup_ == kMessagePopup && after_hub_message_.empty() && !box_text_.empty()) {   // (a message of ours up -- the guard's words: kept)
            after_hub_message_ = box_text_;
            after_hub_title_ = msg_title_;
        }
        hide_box();
        set_wait("");
        if (popup_ != kNoPopup && panel_.close) panel_.close();
        host_left_box_ = false;
        quick_in_ = 0;
        hub_mode_ = kMain;   // (the hub's own rows, not a list an invite or FRIENDS left it on)
        hub_friends_after_ = to_hub_ = false;
        if (in_game) {   // (the game's lobby left as the room's Leave leaves it -- its sessions closed by the game: no late DISCONNECTED
                         //  from them ~3600 VBlanks on, over our hub: the kick's / host-left's run, 2026-12-17)
            const b3host::gaddr lobby = 0x01E3CD44u, vt = b3host::load<std::uint32_t>(lobby) & 0x01FFFFFFu;
            if (vt) b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0x3C) & 0x01FFFFFFu, lobby);
        }
        // (the game's lobby client disconnected by rejoin_scene, as every way to this player's own lobby is)
        b3host::store<std::uint8_t>(0x01EA2F0Cu, 0);
        b3host::store<std::uint8_t>(0x01EA2F0Eu, 0);
        auto_join_ = auto_create_ = rejoin_find_ = rejoin_now_ = false;   // (an invite's join under way: not taken up again on the own hub)
        online_create::release_current_page("the join refused");   // (the current page released, as the failed join's way does)
        own_lobby_ = true;
        rejoin_scene();   // (own_lobby_: the sign-in again to this player's own lobby, the hub its end)
        if (raced_) {   // (2026-12-23: just after a race -- its after-race pages come next (LOBBY SELECT, the room menu): their own
            //  Backs to the hub as for a joiner whose host has gone, never left on the hidden room menu)
            raced_ = false;
            after_race_ = true;
            after_race_joiner_ = after_race_host_gone_ = true;
            race_to_room_ = false;
            awards_from_ = 0;
            awards_done_ = false;
            back_page_ = 0;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the host gone just after a race: its after-race pages taken to the hub\n", static_cast<unsigned long long>(platform::vblank_count()));
        }
        raced_ = false;   // (its own lobby now: an after-race path started later never takes this copy for the race's host)
        platform::online_records_race_over();
    }
    void frame(bool player_input) {
        (void)player_input;
        host_gone_frame();
        test_midload_frame();
        midload_frame();
        old_page_frame();
        platform::online_records_frame(static_cast<int>(b3native::online_rr::decided()));   // (onlrecords: Road Rage's outcome for its line)
        test_event_frame();
        after_race_frame();
        quick_in_frame();
        screen_frame();
        room_ping_frame();
        const bool can_start = !account_.empty() && popup_ == kNoPopup && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kWaitingRoomPage &&
                               (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5 && b3host::call_guest<int>(0x0026F410u, 0x01E32AE0u) != 0 &&
                               platform::online_hosted_players() >= 2 && b3host::load<std::uint8_t>(kKeyboard + 0xA) == 0;
        room_screen_frame(can_start);
        room_team_frame();   // (onlscreens: this copy's Road Rage team, logged as it changes)
        menus_band_frame();   // [menus hook] §8 stage 5: the pre-race band
        menus_results_frame();   // [menus hook] §8 stage 6: RESULTS
        menus_results_dump();   // [menus hook] (development: B3NATIVE_MENUS_RESULTS_DUMP=1)
        if (start_prompt_) start_prompt_(can_start && !room_overlay_on_);   // (the host in its waiting room with a player to race, nothing over it: Start;
                                                                           // the ROOM screen has its own Start key)
        kp_frame();
        two_player_frame();
        popup_frame();
        dots_frame();
        create_step();
        for (unsigned i : platform::online_take_relayed()) {   // (a pair linked through the host: said once, in the room)
            std::fprintf(stderr, "[online-ui] VBlank %llu: player %u is linked through the host (the room told)\n",
                         static_cast<unsigned long long>(platform::vblank_count()), i + 1);
            platform::online_say_in_room(tx(online_texts::kLinkedViaHost));
        }
    }

private:
    // the no-name message (main menu ONLINE with no player name set in the launcher), in the game's language
    std::string lang() const { return language_ ? language_() : std::string(); }
    std::string tx(online_texts::T t) const { return online_texts::online_text(t, lang()); }
    std::string txf(online_texts::T t, const std::string& a) const { return online_texts::online_text_f(t, lang(), a); }
    static const char* no_name_text(const std::string& code) { return hub_word(HubWord::kNoName, code); }   // (online_ui_words.h)
    // UTF-8 text written as UTF-16 at `at` (within `max` bytes, its 0 included): the address, 0 when the room is in use
    static b3host::gaddr write_text(b3host::gaddr at, std::size_t max, const std::string& text, bool again = false) {
        for (b3host::gaddr k = 0; k < max && !again; k += 4)
            if (b3host::load<std::uint32_t>(at + k) != 0) return 0;
        return write_utf16(at, max, text);   // (readfix R17: 3-byte UTF-8 too -- its Japanese)
    }
    std::string (*language_)() = nullptr;
    b3host::gaddr no_name_at_ = 0;   // the no-name text (written at the first use)
    bool no_name_box_ = false;       // the main menu's box is the no-name one
    static void get_state(const b3host::CallArgs& a, b3host::CallResult& r);
    static void box(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*get_state_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*box_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void main_menu(const b3host::CallArgs& a, b3host::CallResult& r);
    static void login_state(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*main_menu_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*login_state_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void net_config_list(const b3host::CallArgs& a, b3host::CallResult& r);
    static void menu_confirm(const b3host::CallArgs& a, b3host::CallResult& r);
    static void find_gateway(const b3host::CallArgs& a, b3host::CallResult& r);
    static void lookup(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*lookup_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void box_answer(const b3host::CallArgs& a, b3host::CallResult& r);
    static void hub_prepare(const b3host::CallArgs& a, b3host::CallResult& r);
    static void hub_events(const b3host::CallArgs& a, b3host::CallResult& r);
    static void hub_update(const b3host::CallArgs& a, b3host::CallResult& r);
    bool hub_choose(unsigned row);   // hubdirect: a main row's own action (the HUB screen's choice, the page's Cross); false: not ours
    void (*hub_update_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*hub_prepare_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*hub_events_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    // the ONLINE page's rows (the design): the game's text where it has one (in the disc's language), the port's
    // otherwise; what each does (the game's row it stands for, or an event: 0x24 its Buddies)
    // the ONLINE page's rows (2026-12-12: MY PROFILE folded into Circle's Options); the list keeps 7 row objects (the
    // FRIENDS list's), the main rows 6 of them
    enum HubRow { kQuickMatch, kCreateGame, kFindGames, kJoinWithCode, kFriends, kRecords, kMainRows, kHubRows = 7 };
    static constexpr std::uint64_t kHubPromptFlags = 0x1000044u;   // (Back, Options on Circle, Select: no Change)
    b3host::gaddr hub_entries_ = 0;   // the rows' table in the port's region (written at the first ONLINE page)
    // MY PROFILE: the game's OK box with the port's text (string 3997, the PAL notice's, never shown on the port, carries
    // it), its connection check (STUN and the router, asked when MY PROFILE is opened) filled in when it is done
    static constexpr std::uint32_t kProfileText = 3997;
    static constexpr b3host::gaddr kHubPage = 0x01E99840u;   // the ONLINE page (its state at +0x38: 2 a box up)
    struct ProfileJob {
        std::mutex m;
        std::atomic<bool> done{false};   // (review: read without the mutex on the game thread -- set last, after the results)
        b3native::stun::Result st;
        bool asked_router = false, router_ok = false;
        std::string router_how, router_why;
        std::uint32_t lan = 0;
        int nat = 0;   // netstep7: the router's mapping (stun::Mapping kind: 1 one outside port, 2 one per destination, 0 not known)
    };
    std::shared_ptr<ProfileJob> job_;
    std::thread job_th_;
    bool profile_box_ = false, profile_final_ = false;
    int main_row_ = kFriends;   // (Back to the main rows: the row they were left from)
    // online3: the popups (the renderer's host panel): QUICK OPTIONS (the ONLINE page's Circle) and FRIENDS: OPTIONS
    // (FRIENDS' Square)
    enum Popup { kNoPopup, kQuickPopup, kFriendsPopup, kRoomPlayerPopup, kMessagePopup, kConnectingPopup, kRoomPopup, kInvitePickPopup, kKeypadPopup, kCreatePopup, kScreenPopup, kFindScreenPopup, kFriendsScreenPopup, kRecordsScreenPopup, kTwoPlayerPopup };
    // messages and questions (2026-12-12): the port's panel in place of the game's message box: the text in its
    // description, YES / NO or OK; the answer acted on once the panel has closed (msg_choice_: 1 yes / OK, 0 no or Back,
    // -1 closed by the port: nothing)
    int msg_choice_ = 0;
    bool msg_ask_ = false;
    // (onlscreens W5-W8: the messages asked while another popup is up, shown after it in order -- each with its own text,
    //  title, action, player and buttons; one slot lost the first and gave it the second's buttons. msg_ask_ is the
    //  message on screen's only)
    online_ui_msgs::MsgQueue<int, platform::OnlinePlayer> msgq_;
    using QueuedMsg = online_ui_msgs::MsgQueue<int, platform::OnlinePlayer>::Item;
    // a message for after the popup on screen -- not when it is the very one on screen (review: it came twice)
    void queue_msg(QueuedMsg m) {
        msgq_.push_unless_showing(std::move(m), popup_ == kMessagePopup, box_text_, static_cast<int>(box_action_));
    }
    // onlscreens W3: Road Rage's own table on our RESULTS -- read from the game's records once its second page
    // (0x01E958E0) is ready (state 5), each record tied to its car by the name's address (online_rr_results.h car_of),
    // the words the game's own (765 / 766 teams, 764 STATUS, 768 BONUS, 767 / 2861, 876 / 877 / 622 the heading)
    std::vector<std::uint32_t> rr_row_cars_;   // (the rows' cars, in rv.rows' order, while it is built)
    std::string rr_said_;
    // (each car's place in the table, latched while its record is there: a player who leaves keeps their team and bonus --
    //  cleared as a race begins, with the end word)
    struct RrLatched { int team = -1; int bonus = 0; std::string status; bool out = false, neutral = false, record = false, team_fixed = false; };
    // the race's cars (0x0064D388: 6 slots, its count at 0x0064D37C), each with its network player's id
    static std::vector<b3native::online_rr::Car> rr_cars() {
        std::vector<b3native::online_rr::Car> cars;
        const int n = std::min(6, static_cast<int>(b3host::load<std::uint32_t>(0x0064D37Cu)));
        for (int i = 0; i < n; ++i) {
            b3native::online_rr::Car c;
            c.car = b3host::load<std::uint32_t>(0x0064D388u + 4u * static_cast<std::uint32_t>(i)) & 0x01FFFFFFu;
            c.me = c.car == 0x0064D3B0u;
            const std::uint32_t who = c.car ? b3host::load<std::uint32_t>(c.car + 0x1A88u) & 0x01FFFFFFu : 0u;
            c.player_id = who ? b3host::load<std::uint32_t>(who + 8u) : 0u;
            if (c.car) cars.push_back(c);
        }
        return cars;
    }
    // each car's team, taken ONCE a race, after the game set it: CB3OnlineRoadRageRaceLogic's
    // OnWorldPrepared (func_0038EEE0) writes every player's car +0x1160 (RED 1, BLUE 0) -- end_word_hook.h RrTeamsHook marks
    // it; without that hook, the first frame the player drives. Never changed again in that race (a leaver's slot reused
    // or cleared changes nothing); a record's +1 that differs wins, with a log line. Cleared as the race stage begins
    bool rr_stage_was_ = false, rr_pending_ = false, rr_taken_ = false, rr_hooked_ = false, rr_page_this_race_ = false;
    unsigned rr_serial_seen_ = 0;
    std::uint64_t rr_decide_next_ = 0;
    b3native::online_rr::DecideGate rr_gate_;   // (every decision goes through it: rr_race_frame and rr_fill)
    // a read may decide only on the results page in its state 5 and while this copy is not leaving -- RESULTS' Leave, a
    // lead-out of the page (the way to the ROOM too), a transit, the pause's QUIT or a mid-load leave, ONLINE's end
    // -- and while its host is there and its link up (a joiner: the host gone, done, or not heard; the host-left box):
    // then the game's player list may empty and every other car read "left". `at_lead_out`: the read taken as our own
    // lead-out is asked, before its flags are set
    bool rr_may_decide(bool by_gone, bool at_lead_out = false) const {
        const bool page = (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == 0x01E958E0u && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5;
        const bool leaving = (!at_lead_out && (menus_results_left_ || lead_out_pending_)) || quick_in_ != 0 || midload_pending_ || leaving_ ||
                             !b3native::online::in_online_section();
        const bool host_lost = host_left_box_ || results_host_left_ || b3native::platform::online_host_gone() ||
                               (b3native::online::joining() && (b3native::platform::online_host_done() || !b3native::platform::online_host_reachable()));
        return b3native::online_rr::may_read(page, leaving, host_lost, by_gone);   // (the host lost: only answers no "left" took part in)
    }
    // a read for the gate: the records now (left: the platform's standings), its answer and whether a "left" took part
    void rr_gate_read(bool at_lead_out) {
        if (!rr_page_this_race_ || !rr_taken_) return;
        std::vector<std::uint32_t> left;
        platform::OnlineStandings stn;
        if (platform::online_standings(&stn))
            for (const auto& p : stn.players) if (p.left) left.push_back(p.car);
        const RrRead r = rr_read(left);
        bool by_gone = true;
        const b3native::online_rr::Winner w = b3native::online_rr::winner(r.recs, r.blue_driving, r.blue_known, &by_gone);
        rr_gate_feed(w, !r.cars.empty() && rr_may_decide(by_gone, at_lead_out), by_gone);
    }
    // a read into the gate (both readers); the moment an answer is kept, logged once (the checks' line)
    void rr_gate_feed(b3native::online_rr::Winner w, bool may, bool by_gone) {
        namespace rr = b3native::online_rr;
        const bool before = rr::decided() != rr::Winner::kOpen;
        rr_gate_.read(w, platform::vblank_count(), may, by_gone);
        if (!before && rr::decided() != rr::Winner::kOpen)
            std::fprintf(stderr, "[online-ui] VBlank %llu: Road Rage: decided %s (kept; a player who left took part: %s)\n",
                         static_cast<unsigned long long>(platform::vblank_count()), rr::decided() == rr::Winner::kBlue ? "BLUE" : "RED", by_gone ? "yes" : "no");
    }
    void rr_clear(const char* why) {
        rr_latched_.clear();
        b3native::online_rr::decided_store().store(0);
        rr_taken_ = rr_pending_ = rr_page_this_race_ = false;
        rr_gate_.clear();
        std::fprintf(stderr, "[online-ui] VBlank %llu: Road Rage: the teams and the decided answer cleared (%s)\n",
                     static_cast<unsigned long long>(platform::vblank_count()), why);
    }
    void rr_take_teams() {
        const auto cars = rr_cars();
        if (cars.empty()) return;   // (not there yet: the next frame)
        std::string said;
        for (const auto& c : cars) {
            RrLatched& l = rr_latched_[c.car];
            l.team = b3host::load<std::uint8_t>(c.car + 0x1160u) != 0 ? 1 : 0;
            char b[32];
            std::snprintf(b, sizeof b, "%s%08X %s", said.empty() ? "" : ", ", c.car, l.team ? "RED" : "BLUE");
            said += b;
        }
        rr_taken_ = true;
        rr_pending_ = false;
        std::fprintf(stderr, "[online-ui] VBlank %llu: Road Rage: the teams taken (%s): %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                     rr_hooked_ ? "after the game set them" : "as the race runs", said.c_str());
    }
    void rr_race_frame() {
        const bool st = race_stage();
        if (st && !rr_stage_was_) { rr_clear("the race stage begins"); rr_hooked_ = false; }
        rr_stage_was_ = st;
        if (const unsigned n = b3native::online_rr::teams_set_serial().load(); n != rr_serial_seen_) {   // (the game set the teams)
            rr_serial_seen_ = n;
            if (rr_taken_) rr_clear("the game set the teams again");
            rr_pending_ = rr_hooked_ = true;
        }
        if (!st) return;
        if (!rr_taken_ && (rr_pending_ || (!rr_hooked_ && platform::online_racing()))) rr_take_teams();
        // (the records are this race's only from this copy's second results page on -- EnterSecondResultsPage 0x003F7150
        //  fills them as it comes, then 0x003F7550 each frame adds a later finisher (func_003F7AE0); before it they still
        //  hold the last Road Rage race's)
        if ((b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == 0x01E958E0u) rr_page_this_race_ = true;
        const std::uint64_t v = platform::vblank_count();
        if (!rr_page_this_race_ || !rr_taken_ || v < rr_decide_next_) return;
        rr_decide_next_ = v + 30;
        rr_gate_read(false);
    }
    // the records as they are now, each tied to its car (gone: no car, or its player in `left`); this copy's team; the
    // BLUE cars known for the race (the latch) and those still driving (no record, not left)
    struct RrRead {
        std::vector<b3native::online_rr::Car> cars;
        std::vector<b3native::online_rr::Record> recs;
        std::vector<std::uint32_t> rec_car;   // (each record's car, 0 none)
        int own_team = 0, blue_driving = 0, blue_known = 0;
    };
    RrRead rr_read(const std::vector<std::uint32_t>& left) {
        namespace rr = b3native::online_rr;
        RrRead out;
        out.cars = rr_cars();
        const auto own = rr_latched_.find(0x0064D3B0u);
        out.own_team = own != rr_latched_.end() && own->second.team >= 0 ? own->second.team : b3host::load<std::uint8_t>(0x0064D3B0u + 0x1160u) != 0 ? 1 : 0;
        const auto is_left = [&](std::uint32_t car) { return std::find(left.begin(), left.end(), car) != left.end(); };
        for (int i = 0; i < 8; ++i) {
            const std::uint32_t a = 0x01EA5470u + 56u * static_cast<std::uint32_t>(i);
            rr::Record r;
            r.used = b3host::load<std::uint8_t>(a) != 0;
            if (!r.used) continue;
            r.team = b3host::load<std::uint8_t>(a + 1) != 0 ? 1 : 0;
            r.eliminated = b3host::load<std::uint8_t>(a + 2) != 0;
            r.has_time = b3host::load<std::uint8_t>(a + 3) != 0;
            r.time_s = b3host::load<float>(a + 8);
            r.bonus = static_cast<std::int32_t>(b3host::load<std::uint32_t>(a + 0x2C));
            r.takedowns = static_cast<std::int32_t>(b3host::load<std::uint32_t>(a + 0x10));
            r.name_at = b3host::load<std::uint32_t>(a + 0x34) & 0x01FFFFFFu;
            if (r.name_at == rr::kOwnName) out.own_team = r.team;
            const std::uint32_t car = rr::car_of(r, out.cars, [](std::uint32_t at) { return b3host::load<std::uint32_t>(at); });
            r.gone = !car || is_left(car);
            if (car) {   // (a record's team wins over the latch: logged once)
                RrLatched& l = rr_latched_[car];
                if (l.team >= 0 && l.team != r.team && !l.team_fixed)
                    std::fprintf(stderr, "[online-ui] VBlank %llu: Road Rage: car %08X's record says %s, its team taken %s: the record's\n",
                                 static_cast<unsigned long long>(platform::vblank_count()), car, r.team ? "RED" : "BLUE", l.team ? "RED" : "BLUE");
                l.team = r.team;
                l.team_fixed = true;
            }
            out.recs.push_back(r);
            out.rec_car.push_back(car);
        }
        for (const auto& [car, l] : rr_latched_) {
            if (l.team != 0) continue;
            ++out.blue_known;
            const bool present = std::any_of(out.cars.begin(), out.cars.end(), [&](const rr::Car& c) { return c.car == car; });
            if (present && !is_left(car) && std::find(out.rec_car.begin(), out.rec_car.end(), car) == out.rec_car.end()) ++out.blue_driving;
        }
        return out;
    }
    std::map<std::uint32_t, RrLatched> rr_latched_;
    void rr_fill(online_screens::ResultsView& rv) {
        namespace rr = b3native::online_rr;
        const std::uint32_t cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if (cur != 0x01E958E0u || (b3host::load<std::uint32_t>(kPageState) & 0xFF) != 5) return;
        std::vector<std::uint32_t> left;   // (the rows' players who left: by our rows, as the table shows them)
        for (std::size_t k = 0; k < rv.rows.size() && k < rr_row_cars_.size(); ++k) if (rv.rows[k].left) left.push_back(rr_row_cars_[k]);
        const RrRead rd = rr_read(left);
        const int own_team = rd.own_team;
        for (std::size_t i = 0; i < rd.recs.size(); ++i) {
            const rr::Record& r = rd.recs[i];
            const std::uint32_t car = rd.rec_car[i];
            if (!car) continue;
            RrLatched& l = rr_latched_[car];
            l.record = true;
            l.bonus = r.bonus;
            const rr::Status st = rr::status_of(r);
            l.out = st == rr::Status::kEliminated;
            l.neutral = st == rr::Status::kTakedowns;
            l.status = st == rr::Status::kTime ? online_screens::race_time(r.time_s)
                     : st == rr::Status::kSurvived ? rr::trimmed(game_text_utf8(767, "SURVIVED"))
                     : st == rr::Status::kEliminated ? rr::trimmed(game_text_utf8(2861, "ELIMINATED"))
                     : st == rr::Status::kTakedowns ? rr::trimmed(game_text_utf8(882, "TAKEDOWNS")) + " " + std::to_string(r.takedowns) : std::string();
        }
        // (each row from its car's latch; one no record ever tied -- gone before the game listed them -- stays in the table,
        //  after the teams, as the Race table shows one who left)
        bool any = false;
        for (std::size_t k = 0; k < rv.rows.size() && k < rr_row_cars_.size(); ++k) {
            const auto it = rr_latched_.find(rr_row_cars_[k]);
            if (it == rr_latched_.end()) continue;
            rv.rows[k].team = it->second.team;
            rv.rows[k].bonus = it->second.bonus;
            rv.rows[k].status = it->second.status;
            rv.rows[k].out = it->second.out;
            rv.rows[k].neutral = it->second.neutral;
            rv.rows[k].driving = !it->second.record && !rv.rows[k].left;   // (no record yet: still driving -- the page lists the finished)
            any = true;
        }
        if (!any) return;   // (no record tied yet: as before)
        rv.road_rage = true;
        rv.rr_team[0] = rr::trimmed(game_text_utf8(765, "BLUE TEAM"));
        rv.rr_team[1] = rr::trimmed(game_text_utf8(766, "RED TEAM"));
        rv.rr_status_head = rr::trimmed(game_text_utf8(764, "STATUS"));
        rv.rr_bonus_head = rr::trimmed(game_text_utf8(768, "BONUS"));
        {   // the heading: while the match is open, the game's own pick -- the title its finished event chose for this player
            // as they finished (SetFinishedOnlineRoadRage, func_00430210: end_word_hook.h / game_words_seen.h): YOU WON /
            // YOU LOST, Timed Out, RETIRED, or RESULTS while a teammate still drives; it picks once and never again. Once the
            // final records decide it (online_rr_results.h winner: the game's own rule), YOU WON / YOU LOST by this player's
            // team (RETIRED stays); none at all: RESULTS' own word
            const std::uint32_t game = b3native::game_words::end_word().load();
            bool by_gone = true;
            const rr::Winner now = rr::winner(rd.recs, rd.blue_driving, rd.blue_known, &by_gone);
            if (rr_page_this_race_ && rr_taken_) rr_gate_feed(now, !rd.cars.empty() && rr_may_decide(by_gone), by_gone);   // (the one way to keep it)
            const rr::Winner w = rr::decided() != rr::Winner::kOpen ? rr::decided() : now;   // (shown: the present read at once)
            const std::uint32_t id = rr::heading_word(w, own_team, game);
            rv.rr_heading = id ? rr::trimmed(game_text_utf8(id, "")) : std::string();
            const char* wn = w == rr::Winner::kBlue ? "BLUE" : w == rr::Winner::kRed ? "RED" : "open";
            const std::string said = std::to_string(id) + wn + std::to_string(game);
            if (said != rr_said_) {
                rr_said_ = said;
                std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: Road Rage's own table (heading %u \"%s\"; the game's word %u; the records: %s, this player %s)\n",
                             static_cast<unsigned long long>(platform::vblank_count()), id, rv.rr_heading.c_str(), game, wn, own_team == 0 ? "BLUE" : "RED");
                if ((game == rr::kWordWon || game == rr::kWordLost) && w != rr::Winner::kOpen && id != game)
                    std::fprintf(stderr, "[online-ui] CHECK: Road Rage's heading: the game said %u, the final records say %u\n", game, id);
            }
        }
    }
    // checks only (--strict; onlscreens W3): B3NATIVE_RR_TEST_TIME_LIMIT=<seconds> -- this copy's BLUE car (team +0x1160 0) gets that
    // race time limit: its score's limit (+0x10C0 + 0x2D0 = car +0x1390) lowered, so the game's own score update
    // (CB3Score::Update) ends it out of time, SetFinished(2), which marks a BLUE car ELIMINATED (func_00155A40: +0xA1) --
    // the game's own path to it, only sooner. Nothing else changes; ignored without the variable
    void rr_test_time_limit() {
        static const float limit = [] {   // (--strict only: it changes a race -- never in a player's game)
            const char* st = std::getenv("B3NATIVE_STRICT_RUN");
            const char* e = std::getenv("B3NATIVE_RR_TEST_TIME_LIMIT");
            return st && *st == '1' && e && *e ? static_cast<float>(std::atof(e)) : 0.0f;
        }();
        if (limit <= 0.0f) return;
        constexpr std::uint32_t car = 0x0064D3B0u;
        if (b3host::load<std::uint8_t>(car + 0x1160u) != 0 || b3host::load<std::uint32_t>(car + 0x10C8u) != 0) return;   // (RED, or done)
        const float t = b3host::load<float>(car + 0x10CCu);
        if (t <= 1.0f || b3host::load<float>(car + 0x1390u) == limit) return;   // (not racing yet; or set)
        std::fprintf(stderr, "[online-ui] VBlank %llu: TEST: this BLUE car's time limit %.1f s (was %.1f; B3NATIVE_RR_TEST_TIME_LIMIT)\n",
                     static_cast<unsigned long long>(platform::vblank_count()), static_cast<double>(limit), static_cast<double>(b3host::load<float>(car + 0x1390u)));
        b3host::store<float>(car + 0x1390u, limit);
    }
    std::string rr_word(std::uint32_t id, const char* fb) { return b3native::online_rr::trimmed(game_text_utf8(id, fb)); }
    static bool room_own_action(int a) {   // (the ROOM's own questions and messages)
        return a == kRoomLeaveAction || a == kRoomSeriesAction || a == kMenusStartAnywayAction || a == kMenusRoomRemoveAction;
    }
    // the oldest waiting message shown, with its own buttons, action, player and answer; the ROOM's own dropped (and a
    // box's question answered No) when the ROOM is no longer current -- given up whichever way
    void show_queued() {
        if (popup_ != kNoPopup || msgq_.empty() || !panel_.open) return;
        const bool place_ok = popup_place_ok();   // (review: a plain message or an invite only where a popup of ours may open;
                                                  //  a box's question also on its own page: online_msg_queue.h item_may_open)
        if ((b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) != kWaitingRoomPage)
            msgq_.drop_if([](const QueuedMsg& m) { return room_own_action(m.action); });
        if (msgq_.empty()) return;
        // (review: the item taken out only once its popup is open -- it waits, unanswered, if it cannot open now)
        {   // (review: a friend's invite kept over a transit -- asked again only while it holds: younger than its 10 minutes,
            //  not the game just joined; else it goes quietly, as a No does: a declined invite sends nothing)
            const std::uint64_t v = platform::vblank_count();
            (void)v;
            msgq_.drop_if([&](const QueuedMsg& m) { return m.action == kJoinInviteAction && !invite_ok(m.key, m.at, m.who); });
        }
        const std::uint32_t cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        const bool on_hub = cur == kHubPage;
        msgq_.show_first([on_hub, cur, place_ok](const QueuedMsg& m) {
            return online_ui_msgs::item_may_open(static_cast<bool>(m.done), m.page, cur, place_ok) && (m.action != kJoinInviteAction || on_hub);   // (an invite: on the hub only)
        },
                         [this](const QueuedMsg& m) {
            box_action_ = static_cast<BoxAction>(m.action);   // (the panel, wherever it was asked: its question's action and player kept)
            box_player_ = m.who;
            if (m.action == kJoinInviteAction) { invite_from_ep_ = m.key; invite_at_ = m.at; }   // (its Yes: this invite's game, its own time)
            if (msg_popup(m.text, m.ask, m.title)) return true;
            box_action_ = kNoAction;
            return false;
        }, &guard_done_);
    }
    // where a popup of ours may open now: online_msg_queue.h popup_may_open (the one rule)
    bool popup_place_ok() const {
        online_ui_msgs::PopupPlace at;
        const std::uint32_t cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        at.loading = cur == 0x01E9583Cu;
        at.race_stage = race_stage();   // (review: online's own -- the race's stage record, 0x0051B088 online; game_race_stage_now() knows only the offline ones)
        at.band = menus_band_on_;
        at.results = menus_results_on_;
        at.transit = quick_in_ != 0;
        return online_ui_msgs::popup_may_open(at);
    }
    // a game box's answer No for a question dropped when a transit began -- given once the transit is over, not while
    // its pages act (review): the guard's callback answers its box only if that box is still the one held
    std::vector<std::function<void(int)>> dropped_answers_;
    static constexpr std::uint64_t kInviteLife = 10ull * 60ull * 60ull;   // (a friend's invite: 10 minutes of VBlanks)
    bool msg_popup(const std::string& text, bool ask, const std::string& title = std::string());
    std::string msg_title_;
    void close_msg();
    void msg_answer(int choice);
    enum PopupRow : int { kRowFindGame0 = 121, kRowScreenFriend0 = 101, kRowScreen0 = 91, kRowCreateBase = 71, kRowCreateWho = 80, kRowCreateGo = 81, kRowCreatePlayers = 82, kRowCreateTakedowns = 83, kRowRoomCode = 51, kRowRoomLong, kRowRoomInvite, kRowRoomSettings, kRowRoomWho, kRowRoomCar, kRowRoomTeam, kRowPick = 61, kRowYes = 31, kRowNo, kRowOk, kRowInfo, kRowCopyCode = 1, kRowStreamer, kRowInvites, kRowRouter, kRowCheck, kRowNumber, kRowNewCode, kRowShowOnline, kRowAddRecent = 11, kRowAddByCode, kRowRemove, kRowMyCode,
                          kRowFriendToggle = 21, kRowKick, kRowMenusMute /* [menus hook] the card's MUTE */ };
    Popup popup_ = kNoPopup;
    b3host::gaddr popup_page_ = 0;   // (the page it opened over: closed when that page goes)
    PanelFns panel_;
    void (*router_)(bool) = nullptr;
    void (*dots_)(const std::vector<std::uint8_t>&) = nullptr;
    // FRIENDS' status dots, one before each friend's name: green online, amber in a game (racing or hosting), red offline
    // (or not seen yet); shown only on the FRIENDS list with no box up
    void dots_frame() {
        if (!dots_) return;
        std::vector<std::uint8_t> d;
        const bool shown = !account_.empty() && hub_mode_ == kFriendsList && !profile_box_ && b3host::load<std::uint8_t>(0x01E898F2u) == 0 &&
                           (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kHubPage && b3host::load<std::uint32_t>(kHubPage + 0x38) == 1;
        if (shown)
            for (const auto& f : list_) d.push_back(f.state == 2 ? 1 : f.state >= 3 ? 2 : 3);
        dots_(d);
    }
    bool code_copied_ = false, checking_ = false;
    std::string check_result_, popup_spec_;
    std::string popup_spec();
    std::string screen_spec();
    std::string find_screen_spec();
    void find_screen_search();
    // §8 stage 2: FRIENDS (tabs FRIENDS / RECENT PLAYERS) and RECORDS as our screens in C (the game's FRIENDS page never entered)
    std::string friends_screen_spec();
    std::string records_screen_spec();
    // twoplayer (stage 1 of the rollback study): TWO-PLAYER MODES -- the game's local two-player
    // modes between two PCs on the lockstep layer (both games restart together into a session from the same boot, the
    // host's save on a temporary card). Its screen: HOST / JOIN WITH CODE; the host's wait (its code, COPY CODE, CANCEL)
    std::string two_player_spec();
    void two_player_event(const std::string& line);
    static constexpr int kRowTwoPlayer0 = 200;   // (HOST, JOIN WITH CODE; the wait's COPY CODE, CANCEL)
    int tp_state_ = 0;                           // 0 the choice, 1 the host waits
    bool tp_hosting_ = false;                    // (the host's wait under way: its pairing polled, whatever is up)
    bool tp_question_ = false;                   // (the host asked whether a player may join: its screen closed for it, the wait on)
    unsigned tp_question_id_ = 0;                // (that question's id: an answer decides only it)
    void open_two_player_wait();
    bool kp_tp_ = false, kp_tp_asking_ = false;  // (the keypad for TWO-PLAYER MODES' JOIN WITH CODE; the host asked)
    std::string kp_tp_code_;                     // (the host's code as typed)
    void two_player_go(const platform::TwoPlayerGo& go);   // both games restart into the session (native_play: g_two_player_*)
    void two_player_frame();
    void friends_screen_event(const std::string& line);
    void open_friends_screen(unsigned tab);
    unsigned friends_tab_ = 0;
    bool friends_back_ = false;   // (a question asked from FRIENDS: the screen again once it is answered)
    bool friends_opts_next_ = false;   // (FRIENDS' OPTIONS: opened once the FRIENDS screen has closed -- a popup opens only over none)
    std::vector<platform::OnlinePlayer> friends_shown_;
    unsigned find_screen_tab_ = 0;
    bool find_screen_searching_ = false;
    std::uint64_t find_screen_done_ = 0;   // (test 6: the VBlank the last search ended: reused for 60 s when the screen opens again)
    // (test 6: while the screen is up, the LAN asked again every 3 s -- a game made on this network after the search shows
    // under NEARBY at once; its answers join the search's games, the earlier LAN ones replaced)
    bool find_screen_lan_ = false;
    bool find_screen_failed_ = false;   // (stage 2: the last full search's walk had no answer -- kept through the LAN's asks again)
    std::uint64_t find_screen_lan_next_ = 0;
    std::vector<platform::OnlinePublicGame> find_screen_base_;
    std::vector<platform::OnlinePublicGame> find_screen_games_, find_screen_shown_;
    std::string popup_spec_body();
    void open_popup(Popup which);
    void popup_frame();
    void popup_event(const std::string& line);
    bool hub_prompts_ = false;      // (the ONLINE page's prompt bar being made: its Logout read as Back, Buddies as Options)
    // QUICK MATCH (public games): searching (its box up: OK cancels), an Anyone game made when none was found
    bool quick_searching_ = false, quick_create_ = false;
    // QUICK MATCH's last look (its "make one?" Yes): 1.5 s of its search again before a game is made -- another player
    // who pressed with this one, or a moment before, may have made one since (from_box: the Yes on the game's own box)
    bool quick_last_ = false, quick_last_box_ = false;
    std::chrono::steady_clock::time_point quick_last_end_{};
    static constexpr int kLastLookMs = 1500;
    void quick_last_look(bool from_box);
    void quick_make(bool from_box);
    bool find_searching_ = false;    // FIND GAMES: a search for the list (its box up: OK cancels)
    bool hub_friends_after_ = false;   // (the game list's Circle: FRIENDS once the ONLINE page is back)
    void find_start(unsigned sources);
    bool opts_prep_ = false, streamer_default_done_ = false;   // (CREATE GAME's options being made; streamer mode's Friends only set once)
    void quick_start();
    void quick_frame();
    std::string cross_word_;        // FRIENDS' Cross prompt: Invite, or Join for a friend hosting (prompts made again when it changes)
    // FRIENDS (2026-12-12): the ONLINE page's own list, its rows only the friends (kShownFriends a page; Cross: invite,
    // or join one hosting); Square its Options (kFriendsOptions: ADD FROM RECENT PLAYERS, ADD BY CODE, REMOVE A FRIEND, MY
    // CODE); recent players; a friend to remove. MY PROFILE's own rows (kProfileMenu: NAME AND CONNECTION, CHANGE NUMBER,
    // STREAMER MODE, GET A NEW CODE). Back: one level up
    enum HubMode { kMain, kFriendsList, kRecentList, kRemoveList, kFriendsOptions, kProfileMenu, kFindMenu, kRecordsList };
    static constexpr int kShownFriends = 7;
    enum OptionRow { kOptAddRecent, kOptAddByCode, kOptRemove, kOptMyCode, kProfDetails, kProfNumber, kProfStreamer, kProfNewCode };
    std::vector<OptionRow> option_rows_;   // (kFriendsOptions / kProfileMenu: what each row does)
    std::uint64_t prompts_ = 0;            // the prompt bar's flags as last set (0: the page's own)
    void set_prompts(std::uint64_t flags);
    std::string my_code_text(bool copied);   // the short code as shown (STREAMER MODE: hidden), copied first when it can be
    HubMode hub_mode_ = kMain;
    int page_ = 0;                 // FRIENDS' page (kShownFriends a page; Left / Right)
    std::string title_;            // the page's title while FRIENDS (183 "ONLINE" said so: "FRIENDS 2/3"); "" the game's
    void set_title(const std::string& t);
    b3host::gaddr main_text_[7] = {};
    std::vector<platform::OnlinePlayer> list_;
    int list_rows_ = 0;
    enum BoxAction { kNoAction, kInviteAction, kAddAction, kRemoveAction, kJoinInviteAction, kChangeNumberAction, kNewCodeAction, kJoinFriendAction, kQuickCreateAction, kLeaveOnlineAction, kRoomLeaveAction, kRoomSeriesAction, kMenusStartAnywayAction, kMenusRoomRemoveAction /* [menus hook] the card's REMOVE FRIEND, asked */,
                     kGuardAction, kTwoPlayerAcceptAction };   // polish: a game box's question (online_box_guard.h ask_message)
    std::string invite_from_ep_;
    std::uint64_t invite_at_ = 0;   // (the shown invite's own time -- with its endpoint and its player, its item's)
    // an invite holds -- its question opens, its Yes joins -- only while online_room_rules.h invite_holds says so
    bool invite_ok(const std::string& ep, std::uint64_t at, const platform::OnlinePlayer& who) const {
        online_room::InviteNow i;
        i.now = platform::vblank_count();
        i.at = at;
        i.life = kInviteLife;
        i.same_game = !ep.empty() && ep == rejoin_endpoint_ && b3native::online::joining();
        i.invites_on = b3native::platform::online_invites();
        bool f = false;
        for (const auto& p : b3native::platform::online_friends()) f = f || p.pub == who.pub;
        i.still_friend = f;
        return online_room::invite_holds(i);
    }
    BoxAction box_action_ = kNoAction;
    platform::OnlinePlayer box_player_;
    void show_list(HubMode mode, bool keep_row = false);
    std::uint64_t list_refresh_ = 0;     // (FRIENDS' rows again every 2 s: their states as found)
    std::array<std::uint8_t, 32> invite_pub_{};   // a friend to invite once this player's game is made (auto_create_)
    bool invite_pending_ = false, auto_create_ = false, auto_join_ = false;
    std::uint64_t join_empty_since_ = 0;   // (a join's list came empty at)
    unsigned join_answers_at_ask_ = 0;      // (the game list answers when it was asked for: a later one is its answer)
    int join_empty_stage_ = 0;              // (0: no empty answer yet, 1: one came -- 5 s, 2: asked once more)
    void list_confirm(unsigned row);
    void ask(const std::string& text, BoxAction action, const platform::OnlinePlayer& who, const std::string& ep = std::string());
    bool code_add_ = false;   // ADD BY CODE: JOIN WITH CODE's keyboard, the code's player added (not joined)
    bool to_hub_ = false;      // the game list led out to the ONLINE page (its FRIENDS), not the lobby's room
    bool transit_by_guard_ = false;   // (lobbyfix) the box guard's "ours, then the hub" came during a transit: it ends at once
    std::string after_hub_message_;
    std::string after_hub_title_;   // (its title; empty: ONLINE)
    bool after_hub_friends_ = false;   // (ADD BY CODE's: over FRIENDS; every other: over the hub's own rows)
public:
    // §7 (menus' words): a join that ended because its host left mid-sign-in -- the title and line for "game closed"
    // (online_screens.h leave_message(kHostLeft, host)); unset: polish's "That game is no longer available."
    static std::function<void(const std::string& host, std::string* title, std::string* line)>& host_left_words() {
        static std::function<void(const std::string&, std::string*, std::string*)> f;
        return f;
    }
private:
    void leave_to_hub();
    void hub_rejoin();
    void rejoin_scene();   // (the sign-in again with rejoin_endpoint_: join_action / hub_events, on event 3)
    // a message over the ONLINE page in MY PROFILE's box (its words in place of MY PROFILE's; its OK closes it): a new
    // number (MY PROFILE's Change number, or taken in a clash)
    std::string box_text_;
    void show_message(const std::string& text, const std::string& title = std::string());
    // polish (repl-box, online_box_guard.h): a game box's question asked in our popup; `done` gets 1 yes / OK, 0 no or
    // Back, -1 closed by the port. Queued (as ask's) while another popup is up; false: no popup can be shown now
    bool ask_message(const std::string& text, const std::string& title, std::function<void(int)> done);
    std::function<void(int)> guard_done_;   // polish: ask_message's callback
    // the online pages' message box hidden, as the game does it: only while it is shown (its +0xA) [C func_00316210]
    static void hide_box() {
        if (b3host::load<std::uint8_t>(0x01E898F2u) == 0) return;
        const b3host::gaddr vt = b3host::load<std::uint32_t>(0x01E898E8u) & 0x01FFFFFFu;
        b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0xC) & 0x01FFFFFFu, 0x01E898E8u);
    }
    // the list (CB3VSelectComponent) released before it is prepared again, as the game's own pages do [C func_00316210,
    // CB3CrashNavPage::Update: vfunc_C when +0xA is set]: a second Prepare over a live list leaves its selection bar and
    // row texts in the menu's 2D scene for good (its object pool of 100, shared by every page: the ONLINE page's list made
    // twice took 6 a visit, until a later page could not make its own objects)
    static void release_list() {
        if (instance()) instance()->bars_hidden_.clear();   // (a popup's hidden bar: gone with the list)
        if (b3host::load<std::uint8_t>(kVSelect + 0xAu) == 0) return;
        const b3host::gaddr vt = b3host::load<std::uint32_t>(kVSelect) & 0x01FFFFFFu;
        b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0xC) & 0x01FFFFFFu, kVSelect);
    }
    std::string display_;
    b3native::online::Fingerprint fp_{};
    bool map_allowed_ = true;
    void open_profile();
    static void set_env(const char* name, const char* value);
    void start_check();
    std::string profile_text();
    // a game string (its table: the player's language) as UTF-8 (the BMP); `fallback` when it has none
    std::string game_text_utf8(std::uint32_t id, const char* fallback) {
        const b3host::gaddr at = b3host::call_guest<std::uint32_t>(kLookup, kStrings, id) & 0x01FFFFFFu;
        std::string out;
        for (int i = 0; at && i < 128; ++i) {
            const std::uint32_t c = b3host::load<std::uint16_t>(at + 2u * static_cast<b3host::gaddr>(i));
            if (!c) break;
            if (c < 0x80) out += static_cast<char>(c);
            else if (c < 0x800) { out += static_cast<char>(0xC0 | c >> 6); out += static_cast<char>(0x80 | (c & 0x3F)); }
            else { out += static_cast<char>(0xE0 | c >> 12); out += static_cast<char>(0x80 | (c >> 6 & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
        }
        return out.empty() ? std::string(fallback) : out;
    }
    // a listed game's mode and track (its PARAMS: [2] the mode -- named as CREATE GAME's own MODE row names it, once the
    // game has built that page; [0] / [5] the track's id -- named as the game's list names it: FindTrack, GetTrackString)
    std::string game_mode_name(const std::vector<std::int32_t>& p) {
        // (the mode's name as the CREATE options page's MODE row lists it -- func_0039D900: its values are the game's
        // static table at 0x004C9B30, 5 of them -- read from there: the page's own row is only set once CREATE opens)
        if (p.size() < 3) return std::string();
        const int m = p[2];
        if (m < 0 || m >= 5) return std::string();
        const std::uint32_t id = b3host::load<std::uint32_t>(0x004C9B30u + 4u * static_cast<b3host::gaddr>(m));
        return id && id < 0x2000u ? game_text_utf8(id, "") : std::string();
    }
    // FIND GAMES' details line, as the mock: "Ben's game: Single Race, Coastal Dream Southbound, 3 laps, any cars. Anyone can
    // join." -- from the game's PARAMS ([4]: laps in its top byte, the car class in byte 1: 0 any, 1 the host's, 2.. a
    // class -- the CREATE page's list, func_003A03B0; a point-to-point track is one lap); "anyone" for a game the
    // search, the lobby or the LAN found (a host lists its game there only when anyone may join)
    std::string game_details(const platform::OnlinePublicGame& g, const std::string& name) {
        namespace t = online_texts;
        std::vector<std::string> parts;
        if (std::string m = game_mode_name(g.params); !m.empty()) parts.push_back(m);
        if (std::string tr = game_track_name(g.params); !tr.empty()) parts.push_back(tr);
        if (g.params.size() >= 5) {
            const std::uint32_t w = static_cast<std::uint32_t>(g.params[4]);
            const unsigned laps = w >> 24, cls = (w >> 8) & 0xFFu;
            const int mode = g.params.size() >= 3 ? g.params[2] : -1;
            if ((mode == 0 || mode == 1) && laps >= 1 && laps <= 9) parts.push_back(laps == 1 ? tx(t::kScreenOneLap) : txf(t::kScreenLaps, std::to_string(laps)));
            if (cls == 0) parts.push_back(tx(t::kScreenAnyCars));
            else if (cls == 1) parts.push_back(tx(t::kScreenHostClass));
            else if (cls <= 7) {
                std::string c = game_text_utf8(b3host::load<std::uint32_t>(0x004C9B50u + 4u * cls), "");
                if (!c.empty()) parts.push_back(txf(t::kScreenClassCars, title_case(c)));
            }
        }
        if (parts.empty()) return txf(t::kScreenGameLine, name);
        std::string list;
        for (std::size_t i = 0; i < parts.size(); ++i) list += (i ? ", " : "") + parts[i];
        std::string line = online_texts::online_text_n(t::kScreenGameDetails, lang(), {name, list});
        if (g.source & (b3native::online::PublicGame::kFromDht | b3native::online::PublicGame::kFromLan | b3native::online::PublicGame::kFromLobby)) line += " " + tx(t::kScreenAnyoneJoins);
        return line;
    }
    // "COMPACT" -> "Compact" (ASCII and the Latin-1 letters the game's languages use: the class names are capitals)
    static std::string title_case(const std::string& s) {
        std::string o = s;
        bool first = true;
        for (std::size_t i = 0; i < o.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(o[i]);
            if (c == ' ' || c == '-') { first = true; continue; }
            if (c == 0xC3 && i + 1 < o.size()) {   // (U+00C0..U+00DE, not U+00D7: lower is +0x20)
                const unsigned char d = static_cast<unsigned char>(o[i + 1]);
                if (!first && d >= 0x80 && d <= 0x9E && d != 0x97) o[i + 1] = static_cast<char>(d + 0x20);
                ++i;
                first = false;
                continue;
            }
            if (!first && c >= 'A' && c <= 'Z') o[i] = static_cast<char>(c + 32);
            first = false;
        }
        return o;
    }
    std::string game_track_name(const std::vector<std::int32_t>& p) {
        if (p.size() < 6) return std::string();
        const std::uint64_t id = static_cast<std::uint32_t>(p[0]) | static_cast<std::uint64_t>(static_cast<std::uint32_t>(p[5])) << 32;
        if (!id) return std::string();
        const int t = b3host::call_guest<int>(0x003EAB90u, id);   // FindTrack
        if (t < 0) return std::string();
        return game_text_utf8(b3host::call_guest<std::uint32_t>(0x003EAB10u, t, 0), "");   // GetTrackString
    }
    // the game's header (CB3HeadingComponent 0x01E89518, func_00319C80 with style 14 as the online pages set it) titled for
    // our screen: the id kScreenTitleId (past the table's end) answered by the lookup with screen_title_
    static constexpr std::uint32_t kScreenTitleId = 4080u;
    std::string screen_title_;
    void set_heading(const std::string& title) {
        screen_title_ = title;
        // (Release first: Prepare makes the bar and the text again without freeing the ones there, which stayed drawn
        // under the new title and on the pages after it)
        b3host::call_guest<void>(0x003193D0u, 0x01E89518u);
        b3host::call_guest<void>(0x00319C80u, 0x01E89518u, title.empty() ? 183u : kScreenTitleId, 14u);
    }
    // the hub rows the port names itself (FIND GAMES, JOIN WITH CODE, FRIENDS) in the player's language
    std::string own_hub_text(int k) { return hub_word(static_cast<HubWord>(k), lang()); }   // (online_ui_words.h: FIND GAMES, JOIN WITH CODE, FRIENDS)
    std::string records_text() {
        std::string t = tx(online_texts::kRecordsTitle) + "\n\n";
        const auto h = platform::online_head_to_head();
        if (h.empty()) return t + tx(online_texts::kRecordsNone);
        for (std::size_t i = 0; i < h.size() && i < 6; ++i)
            t += (h[i].races == 1   // (one race: the line's own singular)
                      ? online_texts::online_text_n(online_texts::kRecordsLineOne, lang(), {h[i].name.empty() ? std::string("Player") : h[i].name,
                                                                                            std::to_string(h[i].ahead), std::to_string(h[i].behind)})
                      : online_texts::online_text_n(online_texts::kRecordsLine, lang(), {h[i].name.empty() ? std::string("Player") : h[i].name, std::to_string(h[i].races),
                                                                                         std::to_string(h[i].ahead), std::to_string(h[i].behind)})) + "\n";
        return t;
    }
    std::string profile_status();
    std::string invite_code(bool* internet);
    void (*box_answer_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void host_left_answer(const b3host::CallResult& r);
    bool logout_yes_ = false;   // the ONLINE page's Back: its "log out?" not shown, answered yes
    bool signing_in_ = false;   // from the login state's entry to the ONLINE page
    // ONLINE at once (2026-12-12): from main menu ONLINE (or a rejoin) to the ONLINE page, the sign-in's pages never
    // drawn (the page manager's alpha 0) and each fade over at once (its timer at its end), no press made for the player;
    // over at the ONLINE page taking input, at a message box of the game's (an error: shown), or after 30 s
    std::uint64_t quick_in_ = 0;
    // instant hub (2026-12-13: the ONLINE page within a few frames of the press): a transit on this copy alone (the
    // sign-in to its own lobby, CREATE GAME's and FIND GAMES' pages, the way back) holds the display on the frame before
    // and native_play runs its VBlanks unpaced, muted, the pad neutral (holding()); not ready in kHoldMs of wall time:
    // CONNECTING shown and the transit paced, as before. Transits to another host's game (QUICK MATCH, an invite, a
    // rejoin) keep the CONNECTING note from their first frame.
    static constexpr int kHoldMs = 700;
    static int hold_ms() {   // (checks, --strict: B3NATIVE_ONLINE_HOLD_MS, e.g. 1 to see the fallback)
        static const int ms = [] { const char* e = std::getenv("B3NATIVE_ONLINE_HOLD_MS"); return e && *e ? std::atoi(e) : kHoldMs; }();
        return ms;
    }
    bool hold_ = false, hold_note_ = false;
    std::chrono::steady_clock::time_point hold_from_{};
    bool fail_shown_ = false, leaving_ = false, box_ok_once_ = false, fail_msg_ = false;
    // JOIN WITH CODE / ADD BY CODE (the design): the port's code keypad over the ONLINE page: the code's eight
    // symbols (0-9 and the code letters: no I, L, O, U), capitals, the dash after four, look-alikes taken (O 0, I L 1);
    // the window types into it, Ctrl+V or PASTE pastes; DONE looks the code's host up (the DHT), then its game joined (or
    // the friend added)
    void (*typing_on_)(bool) = nullptr;
    void (*start_prompt_)(bool) = nullptr;
    std::string (*typed_)() = nullptr;
    void (*paste_)() = nullptr;
    std::string kp_code_;          // (the symbols typed, no dash)
    std::string kp_note_;          // (the description: the rules, or how the look-up went)
    bool kp_add_ = false, kp_finding_ = false;
    static constexpr const char* kCodeKeys = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    enum : int { kKeyBase = 100, kKeyDelete = 90, kKeyPaste = 91, kKeyDone = 92 };
    static constexpr std::uint32_t kGridDeleteId = 0x7FFFFF00u, kGridDoneId = 0x7FFFFF01u;   // (b3settings kGridDelete / kGridDone)
    bool kp_open_next_ = false;   // (ADD BY CODE from FRIENDS' Options: the keypad after that popup closes)
    bool kp_tp_next_ = false;
    // twoplayer: back from a two-player session (B3NATIVE_TWO_PLAYER_NOTE, taken at install): the main menu's ONLINE as
    // the player's pick does it, without a press -- the page's chosen row (its +4, the flow reads it; the cursor +0x14 not
    // touched) and the flow's event 0 (lead_out), the display held from the main menu's Prepare (it is never drawn) to
    // the ONLINE page; then why, in a message there (none for a session left to go online)
    bool tp_back_ = false;
    std::string tp_back_msg_;     // (twoplayer: JOIN WITH CODE from TWO-PLAYER MODES: its keypad after that screen closes)
    static char code_char(char c) {   // (a typed character as a code symbol, 0 when it is none)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        if (c == 'O') c = '0';
        if (c == 'I' || c == 'L') c = '1';
        for (const char* k = kCodeKeys; *k; ++k) if (*k == c) return c;
        return 0;
    }
    // (twoplayer: TWO-PLAYER MODES' code has twelve symbols -- the host's short code and its wait's four)
    std::size_t kp_len() const { return kp_tp_ ? 12 : 8; }
    std::string kp_entry() const {
        std::string e;
        if (!kp_long_word_.empty()) {   // (a long code taken: its first symbols in the boxes -- not left looking empty)
            std::string w;
            for (const char c : kp_long_word_) if (const char k = code_char(c); k && w.size() < kp_len()) w += k;
            for (std::size_t i = 0; i < kp_len(); ++i) {
                if (i == 4 || i == 8) e += '-';
                e += i < w.size() ? w[i] : '_';
            }
            return e;
        }
        for (std::size_t i = 0; i < kp_len(); ++i) {
            if (i == 4 || i == 8) e += kp_code_.size() >= i ? '-' : ' ';   // (the dash once its part is typed: not a mid-height dash over the blanks)
            e += i < kp_code_.size() ? kp_code_[i] : '_';
        }
        return e;
    }
    void open_keypad(bool add, bool two_player = false) {
        kp_add_ = add;
        kp_tp_ = two_player;
        kp_tp_asking_ = false;
        kp_code_.clear();
        kp_long_word_.clear();   // (a long code pasted before: not joined from a new keypad)
        kp_finding_ = false;
        kp_back_ = kp_enter_ = false;
        kp_note_ = tx(online_texts::kCodeRules);
        open_popup(kKeypadPopup);
        if (popup_ == kKeypadPopup && typing_on_) typing_on_(true);
        if (const char* typed = std::getenv("B3NATIVE_ONLINE_UI_TYPED"))   // (the tours: the code as pasted -- a long code taken as one)
            kp_type(typed);
    }
    void kp_type(const std::string& s) {
        if (s.size() > 1 && !kp_add_ && !kp_tp_) {   // (a pasted long code -- its host's addresses and key: joined there, key pinned)
            b3native::online::InviteCode jc;
            std::string word, why;
            if (b3native::online::find_join_code(s, 47100, &jc, &word, &why) && jc.pinned && !jc.endpoints.empty() &&
                !b3native::online::parse_short_code(word, nullptr)) {
                kp_long_ = jc;
                kp_long_word_ = word;
                kp_code_.clear();
                kp_note_ = tx(online_texts::kLongCode);
                return;
            }
        }
        if (s.size() > 1) {   // (a paste: the word in it that is a code, if one is: "Code: jhb4-0fmd")
            for (std::size_t a = 0; a < s.size();) {
                std::size_t b = a;
                while (b < s.size() && s[b] != ' ' && s[b] != ',' && s[b] != ':' && s[b] != ';' && s[b] != '\n') ++b;
                std::string w;
                bool ok = true;
                for (std::size_t i = a; i < b && ok; ++i) {
                    if (s[i] == '-') continue;
                    const char k = code_char(s[i]);
                    if (k) w += k; else ok = false;
                }
                if (ok && w.size() == kp_len()) { kp_code_ = w; kp_long_word_.clear(); return; }   // (a short code pasted over a long one)
                a = b + 1;
            }
        }
        for (char c : s) {
            if (c == 27) { kp_back_ = true; continue; }                 // (Esc: Back)
            if (c == '\n' || c == '\r') { kp_enter_ = true; continue; }   // (Enter: DONE)
            if (!kp_long_word_.empty()) {   // (a key typed or deleted over a taken long code: it goes, the boxes as typed)
                kp_long_word_.clear();
                kp_note_ = tx(online_texts::kCodeRules);
            }
            if (c == 8 || c == 127) { if (!kp_code_.empty()) kp_code_.pop_back(); continue; }
            if (const char k = code_char(c); k && kp_code_.size() < kp_len()) kp_code_ += k;
        }
    }
    bool kp_back_ = false, kp_enter_ = false;   // (the keyboard's Esc / Enter, typed: kp_frame)
    b3native::online::InviteCode kp_long_;   // (a pasted long code, joined at DONE; kp_long_word_ "" none)
    std::string kp_long_word_;
    void kp_done() {
        if (kp_finding_) return;
        if (!kp_long_word_.empty()) {   // (a long code -- its address joined with the key pinned, no lookup)
            const std::string word = kp_long_word_;
            kp_long_word_.clear();
            if (kp_long_.host_key == fp_) { kp_note_ = tx(online_texts::kOwnCodeHost); return; }
            const std::uint32_t me = b3native::online::lan_ip();
            b3native::online::CodeEndpoint h = kp_long_.endpoints[0];   // (this network's address first, as the keyboard's way takes it)
            for (const auto& e : kp_long_.endpoints)
                if (e.ip == 0x7F000001u || (me && (e.ip & 0xFFFFFF00u) == (me & 0xFFFFFF00u))) { h = e; break; }
            std::fprintf(stderr, "[online-ui] VBlank %llu: JOIN WITH CODE: a long code (%s): its host's address joined, the key pinned\n",
                         static_cast<unsigned long long>(platform::vblank_count()), b3native::online::code_for_log(word).c_str());
            if (panel_.close) panel_.close();
            rejoin_endpoint_ = b3native::online::endpoint_text(h);
            rejoin_key_ = b3native::online::fingerprint_hex(kp_long_.host_key);
            auto_join_ = true;
            hub_rejoin();
            return;
        }
        if (kp_code_.size() < kp_len()) { kp_note_ = tx(online_texts::kCodeIncomplete); return; }   // (said, not silent)
        const std::string full = kp_entry();
        const std::string code = full.substr(0, 9);   // (the short code: finds the host; TWO-PLAYER MODES' whole code proves the wait)
        if (code == b3native::platform::online_short_code()) { kp_note_ = tx(kp_add_ ? online_texts::kOwnCodeFriend : online_texts::kOwnCodeHost); return; }
        if (!b3native::platform::online_find_host(code)) { kp_note_ = tx(online_texts::kHostNotFound); return; }
        kp_tp_code_ = full;
        kp_finding_ = true;
        kp_note_ = tx(kp_add_ ? online_texts::kLookingFriend : online_texts::kLookingHost);
        std::fprintf(stderr, "[online-ui] VBlank %llu: %s: looking for %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                     kp_add_ ? "ADD BY CODE" : "JOIN WITH CODE", b3native::online::code_for_log(code).c_str());   // (a tag: logs go into bug reports)
    }
    // the waiting room's RANK column (no ranks here) shows each player's ping in ms, from the link's round trips (the
    // host: its joiners'; a joiner: its host's) [C CB3OnlineLobbyPage::SetupTableData: column 2's text objects at +0x550
    // (0x50 each, the text at +0x48), the names' at +0x370, the header's at +0x780]
    std::uint64_t ping_next_ = 0;
    std::uint64_t ping_ms_[6] = {};   // (longdist: each row's ping as last written, for its colour)
    bool ping_colour_said_ = false;
    // online redesign phase 4: the ROOM -- our screen over the game's waiting room (an overlay: the game keeps the input,
    // so Enter starts, Esc leaves and the chat types as before); hidden while the game's chat keyboard is up
    bool room_overlay_on_ = false;
    std::uint64_t room_overlay_next_ = 0;
    std::string room_overlay_last_, room_heading_;
    unsigned room_sub_seen_ = 0xFFFFu;
    // the game's EA TRAX now-playing popup (D_01ECDE90: +0x40 its text while shown, its text object (+0x34) +0x28 while it
    // fades; now_playing_popup.h) is up: our screens' key strip leaves its corner (live test 5: the strip covered it)
    static bool song_popup_up() {
        if (b3host::load<std::uint32_t>(0x01ECDE90u + 0x40) != 0) return true;
        const b3host::gaddr t = b3host::load<std::uint32_t>(0x01ECDE90u + 0x34) & 0x01FFFFFFu;
        return t && b3host::load<std::uint32_t>(t + 0x28) != 0;
    }
    // (the popup's box: x 26..356, y 373..433 of the picture in 4:3, measured; widescreen re-anchors it left: 360 clears both)
    static std::string song_corner() { return song_popup_up() ? std::string("\nkeyfree\t360") : std::string(); }
    // [menus hook] EA TRAX's popup under RESULTS over a race frame (test shots, 2026-12-18: the panel without its song):
    // the display shows it whole (its text object's slide +0x30 at 1.25, its words set) yet the HUD frame drawn has the panel
    // and not its words. RESULTS hands the renderer the words the text object holds (+0x24 artist, +0x28 title, +0x2C album)
    // while the panel shows; the screen draws them in the panel only when the frame drawn lacks the game's own
    // (View::hud_trax.text), or hides the panel when it holds none. The game is never touched. B3NATIVE_TRAX_TRACE=1
    // (checks) logs the game clock and the display (the clock runs there: not a stall)
    float song_clock_ = -1.0f;
    std::uint64_t song_clock_since_ = 0;
    void song_stall_sample() {
        const float c = b3host::load<float>(0x004F50A0u);
        const std::uint64_t v = platform::vblank_count();
        if (c != song_clock_) { song_clock_ = c; song_clock_since_ = v; }
        static const bool trace = [] { const char* e = std::getenv("B3NATIVE_TRAX_TRACE"); return e && *e == '1'; }();
        if (trace && v % 30 == 0) {
            const b3host::gaddr t = b3host::load<std::uint32_t>(0x01ECDE90u + 0x34) & 0x01FFFFFFu;
            std::fprintf(stderr, "[online-ui] VBlank %llu: trax clock %.3f (still %llu VBlanks), display +3C %.3f +40 %08X, text +28 %08X +30 %.3f\n",
                         static_cast<unsigned long long>(v), static_cast<double>(c), static_cast<unsigned long long>(v - song_clock_since_),
                         static_cast<double>(b3host::load<float>(0x01ECDE90u + 0x3C)), b3host::load<std::uint32_t>(0x01ECDE90u + 0x40),
                         t ? b3host::load<std::uint32_t>(t + 0x28) : 0u, t ? static_cast<double>(b3host::load<float>(t + 0x30)) : 0.0);
            std::fprintf(stderr, "[online-ui] VBlank %llu: trax spec '%s'\n", static_cast<unsigned long long>(v), song_stall_spec().c_str() + (song_stall_spec().empty() ? 0 : 1));
        }
    }
    // the spec's song lines: the last popup's words ("songtext\t<artist>\t<title>\t<album>", kept after it has gone -- the
    // frame drawn may be older than now: the screen draws them only while the drawn frame has the panel without them), or
    // "songhide" while a popup shows and no words were ever known
    mutable std::string song_words_;
    std::string song_stall_spec() const {
        const b3host::gaddr t = b3host::load<std::uint32_t>(0x01ECDE90u + 0x34) & 0x01FFFFFFu;
        if (t) {
            const auto word = [&](unsigned off) { const b3host::gaddr p = b3host::load<std::uint32_t>(t + off) & 0x01FFFFFFu; return p ? read_u16(p, 48) : std::string(); };
            const std::string a = word(0x24), ti = word(0x28), al = word(0x2C);
            const auto clean = [](std::string x) { for (char& ch : x) if (ch == '\t' || ch == '\n') ch = ' '; return x; };
            if (!a.empty() || !ti.empty() || !al.empty()) song_words_ = "\nsongtext\t" + clean(a) + "\t" + clean(ti) + "\t" + clean(al);
        }
        if (!song_words_.empty()) return song_words_;
        return t && b3host::load<float>(t + 0x30) > 0.0f ? std::string("\nsonghide") : std::string();
    }
    // an invite sent from a room: no one in 60 s -- our message once ("No answer from Ann yet ..."); a player in: forgotten
    std::string invite_wait_name_;
    std::uint64_t invite_wait_at_ = 0;
    std::size_t invite_wait_players_ = 0;
    bool invite_wait_up_ = false;   // (the ROOM up since the invite: its 60 s counted from then)
    void invite_wait(const std::string& name) {
        invite_wait_name_ = name;
        invite_wait_up_ = false;
        invite_wait_at_ = platform::vblank_count();
        invite_wait_players_ = static_cast<std::size_t>(std::max(1, platform::online_hosted_players()));
    }
    void invite_wait_frame(bool room) {
        if (!invite_wait_at_) return;
        // (counted from the ROOM's being up, and dropped once that ROOM is left -- not while its page still fades in: an invite
        //  sent as the room opened, from FRIENDS or the ONLINE page, was dropped on its first VBlank)
        const std::uint64_t now = platform::vblank_count();
        if (static_cast<std::size_t>(platform::online_hosted_players()) > invite_wait_players_) { invite_wait_at_ = 0; return; }
        if (!room) {
            if (invite_wait_up_ || now - invite_wait_at_ > 600) { invite_wait_at_ = 0; invite_wait_up_ = false; return; }   // (left, or never up)
            return;
        }
        if (!invite_wait_up_) { invite_wait_up_ = true; invite_wait_at_ = now; }
        if (now - invite_wait_at_ < 3600 || popup_ != kNoPopup || chat_typing_) return;
        invite_wait_at_ = 0;
        invite_wait_up_ = false;
        show_message(txf(online_texts::kInviteNoAnswer, invite_wait_name_), tx(online_texts::kInviteFriend));
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: no answer to the invite in 60 s\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    // an invite across versions (platform.h OnlineVersionNote): the invited player told who invited them and which copy
    // must update; the inviter answered so -- its room's 60 s wait for that invite over. One a time, on the hub or in the
    // room (show_message queues it behind a popup: the HUB screen's, an open question)
    void version_note_frame() {
        if (chat_typing_) return;
        platform::OnlineVersionNote n;
        if (!platform::online_take_version_note(&n)) return;
        namespace t = online_texts;
        const std::string rel = n.release.empty() ? std::string("?") : n.release;
        std::string text;
        if (n.kind == 1) text = n.newer ? txf(t::kInviteFromNewer, n.name) : t::online_text_n(t::kInviteFromOlder, lang(), {n.name, n.name});
        else text = n.newer ? t::online_text_n(t::kInvitedNewer, lang(), {n.name, rel}) : t::online_text_n(t::kInvitedOlder, lang(), {n.name, rel, n.name});
        if (n.kind == 2) { invite_wait_at_ = 0; invite_wait_up_ = false; }   // (answered: no "no answer" after it)
        show_message(text, tx(n.kind == 1 ? t::kInviteWord : t::kInviteFriend));
        std::fprintf(stderr, "[online-ui] VBlank %llu: an invite across versions: %s\n", static_cast<unsigned long long>(platform::vblank_count()), text.c_str());
    }
    bool chat_typing_ = false;   // (the ROOM's chat: a line being typed in place)
    std::string chat_line_;
    void chat_stop() {
        if (!chat_typing_) return;
        chat_typing_ = false;
        chat_line_.clear();
        chat_cont_ = 0;
        if (typing_on_) typing_on_(false);
        room_overlay_next_ = 0;
    }
    // §7.2: a join refused for another version: "The host runs a newer version of the port (1.7). Update to join."; "" none
    // test 6: the Windows Firewall blocking this program on the network it is on (online_link's read of the profile and the
    // rules, never changed by us): its words, "" when not blocked or not known
    std::string firewall_text() const {
        std::string prof;
        if (b3native::online::lan_firewall_blocked(&prof) != 1) return {};
        const std::string w = tx(prof == "Private" ? online_texts::kNetPrivate : prof == "Domain" ? online_texts::kNetDomain : online_texts::kNetPublic);
        return online_texts::online_text_n(online_texts::kFirewallBlocked, lang(), {w, w});
    }
    bool firewall_said_ = false;
    std::string version_text() const {   // (the join's refusal, said: its game socket bound nowhere, or another version)
        if (b3native::platform::online_game_port_failed()) return tx(online_texts::kNoGamePort);
        if (b3native::platform::online_join_other_host()) return tx(online_texts::kCodeWrongHost);   // (a long code's address, another key)
        const std::string v = b3native::platform::online_version_refused();
        if (v.empty()) return std::string();
        const std::size_t bar = v.find('|');
        const std::string rel = bar == std::string::npos || bar + 1 >= v.size() ? std::string("?") : v.substr(bar + 1);
        return txf(v.compare(0, 5, "newer") == 0 ? online_texts::kVersionNewer : online_texts::kVersionOlder, rel);
    }
    void chat_frame() {   // the typed keys: Enter sends, Esc gives up, Backspace takes one back
        if (!chat_typing_ || !typed_) return;
        const std::string in = typed_();
        if (in.empty()) return;
        for (char c : in) {
            if (c == 27) { chat_stop(); std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: chat given up\n", static_cast<unsigned long long>(platform::vblank_count())); return; }
            if (c == '\n' || c == '\r') {
                if (chat_cont_ > 0) {   // (a sequence cut short: its lead and what came of it dropped)
                    while (!chat_line_.empty() && (static_cast<unsigned char>(chat_line_.back()) & 0xC0) == 0x80) chat_line_.pop_back();
                    if (!chat_line_.empty() && static_cast<unsigned char>(chat_line_.back()) >= 0xC0) chat_line_.pop_back();
                    chat_cont_ = 0;
                }
                if (!chat_line_.empty()) {
                    b3native::platform::online_room_chat_send(chat_line_);
                    std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: chat sent (%zu bytes)\n", static_cast<unsigned long long>(platform::vblank_count()), chat_line_.size());
                }
                chat_stop();
                return;
            }
            // (review: whole UTF-8 characters only -- a lead byte taken when its whole sequence fits in the 60, its
            //  continuation bytes only after it; no DEL, no control characters)
            const unsigned char u = static_cast<unsigned char>(c);
            if (c == 8) {
                while (!chat_line_.empty() && (static_cast<unsigned char>(chat_line_.back()) & 0xC0) == 0x80) chat_line_.pop_back();
                if (!chat_line_.empty()) chat_line_.pop_back();
                chat_cont_ = 0;
            } else if (u >= 0x80 && u < 0xC0) {   // a continuation byte
                if (chat_cont_ > 0) { chat_line_ += c; --chat_cont_; }
            } else if (u >= 0xC2 && u <= 0xF4) {   // a lead byte: 2, 3 or 4 bytes
                const int n = u >= 0xF0 ? 4 : u >= 0xE0 ? 3 : 2;
                if (chat_cont_ == 0 && chat_line_.size() + static_cast<std::size_t>(n) <= 60) { chat_line_ += c; chat_cont_ = n - 1; }
            } else if (u >= 32 && u < 0x7F && chat_cont_ == 0 && chat_line_.size() < 60) {
                chat_line_ += c;
            }
        }
        room_overlay_next_ = 0;
    }
    int chat_cont_ = 0;   // (the chat line's UTF-8 continuation bytes still to come)
    bool room_note_ = false;   // (our corner note for a room's progress box up: gone once the room is listed again, or left)
    // the room OPTIONS' own actions, done here (CB3OnlineLobbyPage func_00315560): 1 CHANGE VEHICLE (lead-out event
    // 0x1E: car select), 2 GAME OPTIONS (the host's, 0x23: the options page) -- the player's options written through the
    // lobby (vtable +0xB8 / +0xB0, +0x131C's +0x14 bit 0 off), the page waiting (mode 0xD) on the game's box, which is
    // never drawn (hidden; the corner note instead)
    // onlscreens (SWITCH TEAMS): the game's room type (its lobby settings' +0x14: 1 Road Rage -- the room OPTIONS offer
    // SWITCH TEAMS only then [C func_00316210]); a row's player's team: their lobby flag's bit 1 as the game keeps it -- a
    // network player's record +0x4EA, this copy's own 0x01E3D58A [C ForEachNetworkOpponent 0x26F4C0] -- 0 BLUE, 1 RED
    std::int32_t room_type_ = -1;
    std::string room_facts_said_;   // (the ROOM's race facts last logged)
    std::map<std::string, std::string> friends_row_said_;   // (FRIENDS' rows last logged, by name)
    static int room_team(unsigned row) {
        const b3host::gaddr who = b3host::load<std::uint32_t>(0x01E32AE0u + 8u + 4u * row) & 0x01FFFFFFu;   // (null: this copy)
        return (who ? b3host::load<std::uint8_t>(who + 0x4EA) : b3host::load<std::uint8_t>(0x01E3D58Au)) != 0 ? 1 : 0;
    }
    int own_team_seen_ = -1;
    bool rematch_latch_ = false;
    // the last page before a load (the band between rounds sits over a score page's held picture)
    b3host::gaddr last_page_ = 0;
    static bool score_page(b3host::gaddr p) { return race_results_page(p) || p == 0x01E95968u || p == 0x01EA0780u; }
    void room_team_frame() {   // (this copy's team as the game has it: logged when it changes -- the checks' line)
        if (const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu; cur && cur != 0x01E9583Cu) last_page_ = cur;
        {   // (rematch_params_hook.h: a rematch's params made right -- from the rematch's start to its race; the hub ends it)
            const b3host::gaddr pg = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
            if (rematch_) rematch_latch_ = true;
            if (pg == kHubPage || menus_band_on_) rematch_latch_ = false;
            b3native::rematch_params::rematch_now().store(rematch_latch_);
        }
        if ((b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) != kWaitingRoomPage || room_type_ != 1) { own_team_seen_ = -1; return; }
        const int t = b3host::load<std::uint8_t>(0x01E3D58Au) != 0 ? 1 : 0;
        if (t != own_team_seen_)
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: this player's team %s (Road Rage)\n", static_cast<unsigned long long>(platform::vblank_count()), t ? "RED" : "BLUE");
        own_team_seen_ = t;
    }
    // Road Rage's Start with a team empty: the game's own refusal (online_room_rules.h), its words; false: refused
    // twoplayer: Team Crush / Double Impact with more than two in the room (one joined as the mode changed: the lobby never
    // sets the seats below its players) -- not started, the game's own "not for a game of this size" line
    bool room_size_ok(const char* why) {
        const int n = platform::online_hosted_players();
        if (b3native::online_seats::start_allowed(room_type_, n)) return true;
        show_message(tx(online_texts::kModeNotNow));
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: Start (%s) refused: a two-player mode with %d in the room\n", static_cast<unsigned long long>(platform::vblank_count()), why, n);
        return false;
    }
    bool room_teams_ok(const char* why) {
        if (room_type_ != 1) return true;
        const int w = b3native::online_room::road_rage_start_refusal(b3host::load<std::uint8_t>(kWaitingRoomPage + 0x13AB) != 0,
                                                                     b3host::load<std::uint8_t>(kWaitingRoomPage + 0x13AA) != 0);
        if (!w) return true;
        show_message(game_text_utf8(static_cast<std::uint32_t>(w), w == 3118 ? "NEED MORE PLAYERS ON BLUE TEAM" : "NEED MORE PLAYERS ON RED TEAM"));
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: Start (%s) refused: a team empty (string %d)\n", static_cast<unsigned long long>(platform::vblank_count()), why, w);
        return false;
    }
    void room_action(int act) {
        const b3host::gaddr self = kWaitingRoomPage, lobby = 0x01E3CD44u;
        const b3host::gaddr vt = b3host::load<std::uint32_t>(lobby) & 0x01FFFFFFu;
        if (!vt) return;
        // (only while the room is listed, no launch begun -- as the game's own OPTIONS, whose list stops at the launch: its mode
        //  overwritten here took this copy to car select and out of the race the others load)
        if (const unsigned mode = b3host::load<std::uint8_t>(self + 0x13AC); !online_room::room_options_allowed(mode)) {
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: OPTIONS' %s not now (the room's mode %u: the launch begun)\n",
                         static_cast<unsigned long long>(platform::vblank_count()), act == 1 ? "CHANGE CAR" : act == 2 ? "GAME SETTINGS" : "SWITCH TEAMS", mode);
            return;
        }
        if (act == 2) b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0xBC) & 0x01FFFFFFu, lobby, self + 0x12E0);
        b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0xB8) & 0x01FFFFFFu, lobby, self + 0x131C);
        b3native::rematch_params::own_switch().store(act == 3);   // (the player's own choice: never held back)
        if (act == 3) {   // SWITCH TEAMS [C func_00315560 case 3: bit 1 of this player's lobby flags turned, READY kept; then as 1 / 2]
            const std::uint32_t f = b3host::load<std::uint32_t>(self + 0x131C + 0x14);
            b3host::store<std::uint32_t>(self + 0x131C + 0x14, b3host::load<std::uint8_t>(0x01E3D58Au) != 0 ? (f & ~2u) : (f | 2u));
        } else
        b3host::store<std::uint32_t>(self + 0x131C + 0x14, b3host::load<std::uint32_t>(self + 0x131C + 0x14) & ~1u);
        b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0xB0) & 0x01FFFFFFu, lobby, self + 0x131C);
        b3native::rematch_params::own_switch().store(false);
        b3host::store<std::uint8_t>(self + 0x13AC, 0xD);
        OnlineBoxGuard::port_call(kOnlineBox, 0x01E898E8u, 0, 0x3B3, 0xF, 0);
        hide_box();
        if (act == 2) {   // GAME SETTINGS (perf): our CREATE GAME screen on the game's block, no options page (create_edit_begin)
            create_edit_begin();
        } else {
            b3host::store<std::uint32_t>(self + 0x13A0, act == 3 ? 0x4Eu : 0x1Eu);
            set_wait(tx(online_texts::kRoomUpdating));
            room_note_ = true;
        }
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: %s\n", static_cast<unsigned long long>(platform::vblank_count()), act == 1 ? "CHANGE CAR" : act == 3 ? "SWITCH TEAMS" : "GAME OPTIONS");
    }
    // Leave, yes: what the room's leave question's yes does (UpdateConfirmLeave 0x314720): its LEAVING THE GAME box (the
    // lookup's 951 starts leave_room: never drawn), mode 10, the lobby left (vtable +0x3C), the voice stopped
    void room_leave() {
        const b3host::gaddr self = kWaitingRoomPage, lobby = 0x01E3CD44u;
        const b3host::gaddr vt = b3host::load<std::uint32_t>(lobby) & 0x01FFFFFFu;
        if (!vt || (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) != kWaitingRoomPage) return;
        // (phase B: the leave started here -- not through the game's LEAVING THE GAME box 951, raised unseen only to start it:
        //  a game box shown, guard_strict's FAIL; the lookup's 951 hook stays for a leave the game itself raises)
        leave_room("LEAVING THE GAME");
        b3host::store<std::uint8_t>(self + 0x13AC, 10);
        b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0x3C) & 0x01FFFFFFu, lobby);
        fe_select();   // FESelect
        if (b3host::call_guest<int>(0x0041E8A0u, 0x01E33A8Cu) || b3host::call_guest<int>(0x0041E8B0u, 0x01E33A8Cu)) b3host::call_guest<void>(0x0041E9A0u, 0x01E33A8Cu);
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: Leave\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    void room_screen_frame(bool can_start) {
        // (the game's own room pieces drawn on its page -- its OPTIONS list (the vertical select 0x01E89544, shown while
        // +0xA is set), a message box, the chat keyboard -- come up with the screen hidden: the page's mode,
        // CB3OnlineLobbyPage +0x13AC, is 1 while the room is just listed (func_00316640 sets it; 0 its OPTIONS list, 2 the
        // chat keyboard, 9 the leave question) [C B3OnlineLobbyPage::Update's cases])
        const bool room = !account_.empty() && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kWaitingRoomPage &&
                          (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5;
        const unsigned sub = room ? b3host::load<std::uint8_t>(kWaitingRoomPage + 0x13AC) : 0xFFFFu;
        const std::uint64_t v = platform::vblank_count();
        {   // [menus hook] §8 stage 4's budget: car select -> the ROOM <= 200 ms (wall) -- the moment car select is left
            const bool cs = (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kCarSelectPage;
            if (cs) menus_cs_ = true;
            else if (menus_cs_) { menus_cs_ = false; menus_cs_left_ = std::chrono::steady_clock::now(); menus_cs_timed_ = true; }
        }
        if (room_note_ && (!room || sub == 1)) {
            room_note_ = false;
            set_wait("");
        }
        if (sub != room_sub_seen_) {
            // (our START GAME refused by the game after all -- its conditions turned false in the 8 VBlanks case 17 waits,
            //  someone joining then: 17 -> 12; said, never silent. 11: launched)
            if (start_watch_ && room && room_sub_seen_ == 17 && sub == 12) {
                start_watch_ = false;
                std::string name;
                online_room::StartBlock b = start_block_now(name);
                if (b == online_room::StartBlock::kNone) b = online_room::StartBlock::kUnknown;
                show_message(start_block_text(b, name));
                std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: the game refused the start (mode 17 -> 12): said\n", static_cast<unsigned long long>(v));
            } else if (sub == 11 || !room) {
                start_watch_ = false;
            }
            room_sub_seen_ = sub;
            if (room) std::fprintf(stderr, "[online-ui] VBlank %llu: the waiting room's mode %u\n", static_cast<unsigned long long>(v), sub);
        }
        // (live test 5: the game's room flashed before ours -- its first modes (13: an update, its box ours) drawn
        // bare: the screen is up in every mode now but the game's own keyboard's (2), the room's pieces all being ours)
        const bool in = room && sub != 2 && b3host::load<std::uint8_t>(kKeyboard + 0xA) == 0;
        if ((!in && !menus_results_on_) || popup_ != kNoPopup) chat_stop();   // [menus hook] (RESULTS types in place too: menus_results_frame)
        else if (in) chat_frame();
        invite_wait_frame(room);
        version_note_frame();
        if (!in) {
            if (room_overlay_on_) {
                room_overlay_on_ = false;
                menus_focus_seen_ = false;   // [menus hook] (the next ROOM's first focus is no move)
                room_focus_ = -1;            // roominput (the next ROOM's focus: the game's row again, once)
                if (menus_ready_) b3native::platform::online_room_set_ready(false);   // [menus hook] (READY: this room's only)
                menus_ready_ = false;
                if (!b3native::online::in_online_section()) menus_room_.muted.clear();   // (§7.5: MUTE lasts this ONLINE visit)
                room_heading_.clear();
                room_overlay_last_.clear();
                if (panel_.overlay) panel_.overlay("");
                std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM screen closed\n", static_cast<unsigned long long>(v));
            }
            return;
        }
        // (the game's ticker of the game's options, CB3OnlineLobbyPage +0x1384: blanked under the screen -- it runs past the
        // screen's sides on a wide window; the race card has it all)
        if (const b3host::gaddr tk = b3host::load<std::uint32_t>(kWaitingRoomPage + 0x1384) & 0x01FFFFFFu) b3host::store<std::uint16_t>(tk, 0);
        if (room_overlay_on_ && v < room_overlay_next_) return;
        room_overlay_next_ = v + 15;
        const std::string s = room_screen_spec(can_start);
        const std::string title = s.substr(0, s.find('\t'));
        if (!title.empty() && title != room_heading_) {   // (the heading: the game's name)
            room_heading_ = title;
            set_heading(title);
        }
        if (s != room_overlay_last_) {
            const auto card_of = [](const std::string& x) { const std::size_t a = x.find("\ncard\t"); return a == std::string::npos ? std::string() : x.substr(a + 6, x.find('\n', a + 1) - a - 6); };
            if (card_of(s) != card_of(room_overlay_last_))
                std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM screen: %s\n", static_cast<unsigned long long>(v), card_of(s).c_str());
            room_overlay_last_ = s;
            if (panel_.overlay) panel_.overlay(s.c_str());
        }
        if (!room_overlay_on_) {
            room_overlay_on_ = true;
            room_up_at_ = v;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM screen up\n", static_cast<unsigned long long>(v));
            b3native::test_events::fire("room");   // [menus hook] (checks: a key that waits for the ROOM)
            if (menus_cs_timed_) {   // [menus hook] (the wall time from car select's end)
                menus_cs_timed_ = false;
                std::fprintf(stderr, "[online-ui] the transit's stages (car select -> the ROOM), wall ms: the ROOM up %lld\n",
                             static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - menus_cs_left_).count()));
            }
        }
    }
    // the room table's car icon of player row r (func_0033F620's cell: the car's GtID and paint, its texture by name in the
    // game's list) as a picture path and the car's name; false while the player is still choosing
    bool room_car(unsigned r, std::string* pic, std::string* car) {
        const b3host::gaddr cell = kWaitingRoomPage + 0x11C + ((r + 1) * 6 + 4) * 12;
        if (b3host::load<std::uint32_t>(cell) != 0x0033F620u) return false;
        const b3host::gaddr d = b3host::load<std::uint32_t>(cell + 8) & 0x01FFFFFFu;
        if (!d) return false;
        const std::uint64_t id = b3host::load<std::uint64_t>(d);
        const b3host::gaddr out = GuestArena::kOnlineRoom.address + 0x1F0;   // (13 bytes, free)
        b3host::call_guest<void>(0x0021AB40u, id, out);
        std::string nm;
        for (int k = 0; k < 13; ++k) { const char c = static_cast<char>(b3host::load<std::uint8_t>(out + k)); if (!c) break; nm += c; }
        const b3host::gaddr lst = b3host::load<std::uint32_t>(0x0051A868u) & 0x01FFFFFFu;
        const int n = lst ? b3host::load<std::int32_t>(lst + 8) : 0;
        const b3host::gaddr arr = lst ? b3host::load<std::uint32_t>(lst + 0xC) & 0x01FFFFFFu : 0;
        b3host::gaddr tex = 0;
        for (int k = 0; arr && k < n && k < 4096 && !tex; ++k) {
            const b3host::gaddr t = b3host::load<std::uint32_t>(arr + 0x10u * static_cast<b3host::gaddr>(k) + 8) & 0x01FFFFFFu;
            std::string tn;
            for (int c = 0; t && c < 32; ++c) { const char ch = static_cast<char>(b3host::load<std::uint8_t>(t + 0xA8 + c)); if (!ch) break; tn += ch; }
            if (!tn.empty() && strcasecmp(tn.c_str(), nm.c_str()) == 0) tex = t;
        }
        if (tex) {
            const unsigned frames = b3host::load<std::uint8_t>(tex + 0xA0);
            char b[48];
            std::snprintf(b, sizeof b, "hudtex:%08x:%u", tex, frames ? b3host::load<std::uint32_t>(d + 8) % frames : 0u);
            *pic = b;
        }
        const int idx = b3host::call_guest<int>(0x003EB060u, id);
        *car = idx >= 0 ? title_case(game_text_utf8(b3host::call_guest<std::uint32_t>(0x003EAE40u, idx, 1), "")) : std::string();
        return true;
    }
    // [menus hook] development (§8 stage 6's data, to be decoded): B3NATIVE_MENUS_RESULTS_DUMP=1 logs, once a second while
    // an online race runs or its results are up, each race car's score block (+0x10C0, 0x80 bytes), its player index
    // (+0x27C0), its finish word (+0x133C), and the finishers list (the network manager +0x323E0, 0x50 each; count +0x32660)
    void menus_results_dump() {
        static const bool on = [] { const char* e = std::getenv("B3NATIVE_MENUS_RESULTS_DUMP"); return e && *e == '1'; }();
        if (!on) return;
        const std::uint64_t v = platform::vblank_count();
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if (!(platform::online_racing() || race_results_page(cur)) || v % 60 != 0) return;
        const auto hex = [](b3host::gaddr a, unsigned n) {
            std::string o;
            char b[4];
            for (unsigned k = 0; k < n; ++k) { std::snprintf(b, sizeof b, "%02X", b3host::load<std::uint8_t>(a + k)); o += b; if (k % 4 == 3) o += ' '; }
            return o;
        };
        constexpr b3host::gaddr kWorld = 0x00522660u;
        const int n = b3host::load<std::int32_t>(kWorld + 0x12AD1Cu);
        std::fprintf(stderr, "[menus-dump] VBlank %llu: page %08X, %d cars, game time %.2f\n", static_cast<unsigned long long>(v), cur, n,
                     static_cast<double>(b3host::load<float>(kWorld + 0x20u)));
        for (int i = 0; i < n && i < 8; ++i) {
            const b3host::gaddr car = b3host::load<std::uint32_t>(kWorld + 0x12AD28u + 4u * static_cast<std::uint32_t>(i)) & 0x01FFFFFFu;
            if (!car) continue;
            std::fprintf(stderr, "[menus-dump]   car %d %08X: player %d finish %08X score %s\n", i, car, b3host::load<std::int32_t>(car + 0x27C0u),
                         b3host::load<std::uint32_t>(car + 0x133Cu), hex(car + 0x10C0u, 0x80).c_str());
        }
        constexpr b3host::gaddr kMgr = 0x01E32AE0u;
        {   // (the car-to-player link, looked for: a walk car's field holding a network player's address, and the reverse)
            static bool scanned = false;
            const int np = b3host::load<std::int32_t>(kMgr + 0x28u);
            if (!scanned && n >= 2 && np >= 2) {
                scanned = true;
                for (int j = 0; j < np && j < 8; ++j) {
                    const b3host::gaddr p = static_cast<b3host::gaddr>(b3host::call_guest<int>(0x002366D0u, kMgr, j)) & 0x01FFFFFFu;
                    std::string nm;
                    for (b3host::gaddr k = 0; p && k < 16; ++k) { const char ch = static_cast<char>(b3host::load<std::uint8_t>(p + 0x4B8 + k)); if (!ch) break; nm += ch; }
                    std::fprintf(stderr, "[menus-dump]   player %d %08X '%s' id %d\n", j, p, nm.c_str(), p ? b3host::call_guest<int>(0x0022FBB0u, p) : -1);
                    for (int i = 0; p && i < n && i < 8; ++i) {
                        const b3host::gaddr car = b3host::load<std::uint32_t>(kWorld + 0x12AD28u + 4u * static_cast<std::uint32_t>(i)) & 0x01FFFFFFu;
                        for (b3host::gaddr o = 0; car && o < 0x2800; o += 4)
                            if ((b3host::load<std::uint32_t>(car + o) & 0x01FFFFFFu) == p) std::fprintf(stderr, "[menus-dump]   car %d +0x%X -> player %d\n", i, o, j);
                        for (b3host::gaddr o = 0; car && o < 0x800; o += 4)
                            if ((b3host::load<std::uint32_t>(p + o) & 0x01FFFFFFu) == car) std::fprintf(stderr, "[menus-dump]   player %d +0x%X -> car %d\n", j, o, i);
                        for (b3host::gaddr o = 0; car && o < 0x2800; o += 4) {   // (one pointer deeper: car +o -> q, q +o2 == p)
                            const b3host::gaddr q = b3host::load<std::uint32_t>(car + o) & 0x01FFFFFFu;
                            if (q < 0x00100000u || q >= 0x01F00000u || (q & 3)) continue;
                            for (b3host::gaddr o2 = 0; o2 < 0x200; o2 += 4)
                                if ((b3host::load<std::uint32_t>(q + o2) & 0x01FFFFFFu) == p)
                                    std::fprintf(stderr, "[menus-dump]   car %d +0x%X -> +0x%X -> player %d\n", i, o, o2, j);
                        }
                    }
                }
            }
        }
        const int f = b3host::load<std::int32_t>(kMgr + 0x32660u);
        for (int i = 0; i < f && i < 8; ++i)
            std::fprintf(stderr, "[menus-dump]   finisher %d: %s\n", i, hex(kMgr + 0x323E0u + 0x50u * static_cast<std::uint32_t>(i), 0x50).c_str());
    }
    // [menus hook] §8 stage 5: the pre-race band over the game's loading page, after a launch from the ROOM (an overlay,
    // the loading page's own art kept): each player's load (online_prerace), the time-out, the start. Display only.
    bool menus_band_armed_ = false, menus_band_on_ = false, menus_all_loaded_ = false;
    std::uint64_t menus_band_next_ = 0;
    std::chrono::steady_clock::time_point menus_loaded_at_{};
    std::string menus_band_last_;
    std::vector<std::pair<std::string, std::string>> menus_pics_;   // (each player's car picture, as the ROOM last showed it)
    void menus_band_frame() {
        const std::uint64_t v = platform::vblank_count();
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        // (a launch can only come from the ROOM: the band and RESULTS armed there -- review: RESULTS armed at the launch, never
        //  on a VBlank the band happens to be drawable)
        if (room_overlay_on_) { menus_band_armed_ = true; menus_results_armed_ = true; menus_results_left_ = false; menus_car_names_.clear();
                                race_joiner_ = b3native::online::joining();   // (the role at the launch, from the ROOM: latched for the race)
                                platform::online_records_launch(static_cast<int>(b3native::online_rr::decided())); }   // (onlrecords: a new race latch, whichever way the last one ended; Road Rage's last answer first)
        if (cur == kHubPage || !b3native::online::in_online_section() || cur == kCrashResultsPage) menus_band_armed_ = false;   // (the score page: no round's start to wait for)
        // (a Crash mode's next round: its load comes from the round's score page, not the ROOM -- armed by the load itself
        //  while the online race's stage is the game's, so the players waiting for a slower one see who has loaded, not a
        //  still frame)
        if (!menus_band_armed_ && cur == 0x01E9583Cu && b3native::online::in_online_section() && crash_mode_now() &&
            (b3host::load<std::uint32_t>(kStageNow) & 0x01FFFFFFu) == 0x0051B088u)
            menus_band_armed_ = true;
        // (the band: over the race's loading page and then the race's own wait for the others -- no menu page, the race's
        //  scene up before its start -- until the start comes; the start reached ends it. A popup of ours keeps it up,
        //  dimmed under the popup: the old page is never what shows)
        const bool where = menus_band_armed_ && !room_overlay_on_ &&
                           (cur == 0x01E9583Cu /* the loading screen */ || cur == 0 || cur == 0x01E9584Cu /* the race's intro page: the wait for the others */);
        if (where && platform::online_start_reached()) {   // (the start reached: §8 stage 5's budget -- the race running <= 1.5 s after all loaded, wall)
            menus_band_armed_ = false;
            if (menus_all_loaded_)
                std::fprintf(stderr, "[online-ui] the transit's stages (all loaded -> the race), wall ms: the race %lld\n",
                             static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - menus_loaded_at_).count()));
            menus_all_loaded_ = false;
        }
        const bool in = where && menus_band_armed_;
        if (!in) {
            if (menus_band_on_) {
                menus_band_on_ = false;
                menus_band_last_.clear();
                if (panel_.overlay) panel_.overlay("");
                std::fprintf(stderr, "[online-ui] VBlank %llu: the pre-race band closed\n", static_cast<unsigned long long>(v));
            }
            return;
        }
        if (menus_band_on_ && v < menus_band_next_) return;
        menus_band_next_ = v + 15;
        platform::OnlinePrerace pr;   // (the race's players: direct reads, behind the throttle)
        if (!platform::online_prerace(&pr)) return;
        online_screens::BandView bv;
        for (const auto& p : pr.players) {
            std::string nm = p.me ? menus_my_name() : p.name;   // (the room's names, whole: band_spec shows them by one rule -- ShownNames)
            online_screens::BandPlayer b{nm, "", p.loaded, p.me};
            for (const auto& [n, pic] : menus_pics_) if (n == b.name) b.pic = pic;
            bv.players.push_back(b);
        }
        bool all = !bv.players.empty();
        for (const auto& b : bv.players) all = all && b.loaded;
        if (all && !menus_all_loaded_) { menus_all_loaded_ = true; menus_loaded_at_ = std::chrono::steady_clock::now(); }
        bv.timeout_left_s = pr.timeout_left_s;
        bv.start_in_s = pr.start_in_s;
        bv.song_corner = song_popup_up();
        bv.can_leave = menus_band_can_leave();
        bv.cover_prompts = score_page(last_page_);   // (between rounds: over the score page's held picture)
        const std::string s = online_screens::band_spec(bv, lang());
        if (s != menus_band_last_) {
            const std::size_t h = s.find("\nhint\t");
            const std::string line = h == std::string::npos ? std::string() : s.substr(h + 6, s.find('\n', h + 1) - h - 6);
            const std::size_t lh = menus_band_last_.find("\nhint\t");
            if (lh == std::string::npos || menus_band_last_.substr(lh + 6, menus_band_last_.find('\n', lh + 1) - lh - 6) != line)
                std::fprintf(stderr, "[online-ui] VBlank %llu: the pre-race band: %s\n", static_cast<unsigned long long>(v), line.c_str());
            menus_band_last_ = s;
            if (panel_.overlay) panel_.overlay(s.c_str());
        }
        if (!menus_band_on_) {
            menus_band_on_ = true;
            if (const char* e = std::getenv("B3NATIVE_ONLINE_TEST_RACE_MESSAGE"), *st = std::getenv("B3NATIVE_STRICT_RUN");
                e && *e == '1' && st && *st == '1') {   // checks only (--strict:
                // a message waiting as the race begins opens only after it -- online_msg_queue.h popup_may_open, race_stage())
                std::fprintf(stderr, "[online-ui] VBlank %llu: TEST: a message queued at the band (B3NATIVE_ONLINE_TEST_RACE_MESSAGE)\n",
                             static_cast<unsigned long long>(platform::vblank_count()));
                queue_msg({"test: a message from the band", std::string(), kNoAction, platform::OnlinePlayer{}, false, nullptr});
            }
            b3native::game_words::end_word().store(0);   // (onlscreens W3: a race begins -- no end-of-race word from the last)
            std::fprintf(stderr, "[online-ui] VBlank %llu: the pre-race band up (%zu players)\n", static_cast<unsigned long long>(v), bv.players.size());
            b3native::test_events::fire("band");   // (checks)
        }
    }
    // [menus hook] §8 stage 6: RESULTS in A over the race's own results (0x01E95950) and its wait for the others (0x01E95858,
    // the game's box 774 hidden by polish's guard): the standings (online_standings), the chat, Esc Leave (perf's
    // after_race_choice(false), then the hidden box's CANCEL: menus_results_cancel), Enter / Space the game's own continue
    // (the rematch room: after_race_choice's default). An overlay: the race's pages keep their own input until phase B
    bool menus_results_armed_ = false, menus_results_on_ = false, menus_results_left_ = false;
    std::uint64_t menus_results_next_ = 0;
    std::string menus_results_last_, menus_host_name_, menus_results_key_;
    std::string menus_settle_key_;          // (RESULTS: the standings waited for until they hold still)
    std::uint64_t menus_settle_from_ = 0;
    bool menus_results_settled_ = false;
    bool menus_results_cross_ = false;   // (the page's Cross last VBlank: its edge)
    std::string menus_my_room_name_;     // (this player's name in the room -- the lobby's: "Ben", or "Ben#0427" when another Ben was there first)
    std::string menus_my_name() const { return !menus_my_room_name_.empty() ? menus_my_room_name_ : display_; }
    // a chat line's player (the room's unique name, as the lobby gives it) as their key: MUTE by identity. The key as last
    // seen in this room (a line from one who left keeps theirs; a later player of that name is someone else's key)
    std::map<std::string, std::string> menus_chat_keys_;
    std::map<std::string, int> menus_seat_seen_;   // (the ROOM's rows' seats as last logged, +1: 0 none yet)
    static std::string menus_key_id(const std::array<std::uint8_t, 32>& k) {   // (a player's key as MUTE's id: hex)
        static const char* h = "0123456789abcdef";
        std::string o;
        bool any = false;
        for (std::uint8_t c : k) { o += h[c >> 4]; o += h[c & 15]; any = any || c; }
        return any ? o : std::string();
    }
    std::string menus_chat_id(const std::string& name) {
        platform::OnlinePlayer who;
        if (b3native::platform::online_room_player(name, &who) && !menus_key_id(who.pub).empty()) menus_chat_keys_[name] = menus_key_id(who.pub);
        const auto it = menus_chat_keys_.find(name);
        return it == menus_chat_keys_.end() ? std::string() : it->second;
    }
    std::map<std::uint32_t, std::string> menus_car_names_;   // (each race car's player as last seen: one who leaves keeps their name)
public:
    std::function<bool()> menus_results_cancel;   // (online_msgs.h: polish's answer_results_wait(0); unset without the guard)
    // (polish's guard: our RESULTS up -- every game page under it checked as old, its sounds withheld)
    static bool menus_results_up() { const OnlineUi* p = instance(); return p && p->menus_results_on_; }
    // [menus hook] (f) the band's Leave: Esc and a pad's Triangle ours over the race's load (native_play: nativepad's mode 6),
    // online's leave_mid_load() asked. Its key shown once that is built (online: phase B; the stub says no)
    static constexpr bool menus_band_can_leave() { return true; }   // (online's leave_mid_load built: the band's Esc Leave on)
    bool menus_band_page() const { return menus_band_on_ && popup_ == kNoPopup; }
    // the rematch's longer search (a joiner waiting for a host still on his score page): Esc and Triangle leave it
    static constexpr std::uint64_t kRematchWaitMax = 18000;   // (5 min: only a copy that hangs -- Back always leaves, a host making no new game says so, one gone is noticed in 10 s)
    bool rematch_waiting_ = false, rematch_left_ = false;
    // each end of the wait that keeps its transit -- found (car select, then the ROOM), Back, the host gone, the limit: the
    // transit's own 30 s counted again from here, not from the after-race start (else "given up" at once after a long wait)
    void rematch_wait_end(std::uint64_t v) {
        if (quick_in_) quick_in_ = v;
        rematch_waiting_ = rematch_left_ = false;
        set_wait("");
    }
    bool rematch_wait_page() const { return rematch_ && rematch_waiting_ && !rematch_left_ && popup_ == kNoPopup; }
    void menus_band_leave() {
        if (rematch_wait_page()) {
            rematch_left_ = true;   // (the search's own frame ends it: the ONLINE page)
            std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: the search left (Back)\n", static_cast<unsigned long long>(platform::vblank_count()));
            menus_sound(0x002852A0u, "back", "the rematch's search");
            return;
        }
        if (!menus_band_on_ || popup_ != kNoPopup) return;
        const bool gone = leave_mid_load();
        std::fprintf(stderr, "[online-ui] VBlank %llu: the pre-race band: Leave %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                     gone ? "(out of the race's load: the hub)" : "(not done: the load goes on)");
        if (gone) { menus_sound(0x002852A0u, "back", "the band"); menus_band_armed_ = false; menus_results_armed_ = false; }   // (FEBack)
    }
    bool menus_results_page() const {   // (native_play: the results pages' keys -- Esc as Leave)
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        return menus_results_on_ && popup_ == kNoPopup && (race_results_page(cur));   // (a popup of ours up: its keys)
    }
private:
public:
    // [menus hook] (d) the chat typed with a pad: online's code keypad (kKeypadPopup, its grid) as a chat keyboard -- the
    // letters (Aa their case: a line's first capital, then small), the digits, . , ! ?, SPACE; Square DELETE, Start SEND,
    // Triangle gives up; a keyboard types into it too. Opened by a pad's R1 in the ROOM and on RESULTS
    bool kp_chat_ = false, kp_chat_upper_ = true;
    std::string kp_chat_line_;
    static constexpr const char* kChatKeys = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,!?";   // (40: five rows of 8; the last row's 4 wide keys)
    enum : int { kChatKeyCase = 93, kChatKeySpace = 94 };
    void menus_chat_keypad(const char* where) {
        if (popup_ != kNoPopup || chat_typing_) return;
        kp_chat_ = true;
        kp_chat_upper_ = true;
        kp_chat_line_.clear();
        kp_back_ = kp_enter_ = false;
        open_popup(kKeypadPopup);
        if (popup_ != kKeypadPopup) { kp_chat_ = false; return; }
        if (typed_) (void)typed_();   // (anything typed before: dropped)
        if (typing_on_) typing_on_(true);
        fe_select();
        std::fprintf(stderr, "[online-ui] VBlank %llu: %s: the chat keyboard (a pad)\n", static_cast<unsigned long long>(platform::vblank_count()), where);
        b3native::test_events::fire("chat-keys");   // (checks)
    }
    void menus_chat_add(char c) {
        if (kp_chat_line_.size() >= 60) return;
        const bool letter = c >= 'A' && c <= 'Z';
        if (letter && !kp_chat_upper_) c = static_cast<char>(c - 'A' + 'a');
        kp_chat_line_ += c;
        if (letter) kp_chat_upper_ = false;
        if (c == ' ' && kp_chat_line_.size() >= 2) { const char e = kp_chat_line_[kp_chat_line_.size() - 2]; if (e == '.' || e == '!' || e == '?') kp_chat_upper_ = true; }
    }
    void menus_chat_send() {
        while (!kp_chat_line_.empty() && kp_chat_line_.back() == ' ') kp_chat_line_.pop_back();
        if (!kp_chat_line_.empty()) {
            b3native::platform::online_room_chat_send(kp_chat_line_);
            std::fprintf(stderr, "[online-ui] VBlank %llu: the chat keyboard: chat sent (%zu bytes)\n", static_cast<unsigned long long>(platform::vblank_count()), kp_chat_line_.size());
        }
        kp_chat_line_.clear();
        if (panel_.close) panel_.close();
    }
    void menus_chat_key(int id) {
        if (id == kChatKeyCase) kp_chat_upper_ = !kp_chat_upper_;
        else if (id == kChatKeySpace) menus_chat_add(' ');
        else if (id == kKeyDelete || static_cast<std::uint32_t>(id) == kGridDeleteId) { if (!kp_chat_line_.empty()) kp_chat_line_.pop_back(); if (kp_chat_line_.empty()) kp_chat_upper_ = true; }
        else if (id == kKeyDone || static_cast<std::uint32_t>(id) == kGridDoneId) menus_chat_send();
        else if (id > kKeyBase + 32 && id < kKeyBase + 127) menus_chat_add(static_cast<char>(id - kKeyBase));
    }
    void menus_chat_typed() {   // (a keyboard's keys in the chat keyboard: printable ASCII, Backspace, Enter sends, Esc gives up)
        if (!typed_) return;
        for (char c : typed_()) {
            if (c == 27) {
                std::fprintf(stderr, "[online-ui] VBlank %llu: the chat keyboard: Esc (given up)\n", static_cast<unsigned long long>(platform::vblank_count()));
                if (panel_.close) panel_.close();
                return;
            }
            if (c == '\n' || c == '\r') { menus_chat_send(); return; }
            if (c == 8) { if (!kp_chat_line_.empty()) kp_chat_line_.pop_back(); continue; }
            if (c >= 32 && c < 127 && kp_chat_line_.size() < 60) { kp_chat_line_ += c; kp_chat_upper_ = false; }   // (as typed: its own case)
        }
    }
    std::string menus_chat_spec() {
        namespace t = online_texts;
        std::string e = kp_chat_line_.size() > 26 ? ".." + kp_chat_line_.substr(kp_chat_line_.size() - 24) : kp_chat_line_;
        std::string s = tx(t::kChatTitle) + "\tkeypad\t" + e + "_\t" + tx(t::kTypeWord) + "\t" + tx(t::kDeleteWord) + "\t" + tx(t::kChatSend);
        const std::string d = std::to_string(kp_chat_line_.size()) + " / 60";
        for (const char* k = kChatKeys; *k; ++k) {
            const char c = *k >= 'A' && *k <= 'Z' && !kp_chat_upper_ ? static_cast<char>(*k - 'A' + 'a') : *k;
            s += "\n" + std::to_string(kKeyBase + *k) + "\ta\t0\t" + std::string(1, c) + "\t\t" + d;
        }
        s += "\n" + std::to_string(kChatKeyCase) + "\ta\t0\t" + std::string(kp_chat_upper_ ? "aA" : "Aa") + "\t\t" + d;
        s += "\n" + std::to_string(kChatKeySpace) + "\ta\t0\t" + tx(t::kMenusSpaceKey) + "\t\t" + d;
        s += "\n" + std::to_string(kKeyDelete) + "\ta\t0\t" + tx(t::kDeleteWord) + "\t\t" + d;
        s += "\n" + std::to_string(kKeyDone) + "\ta\t0\t" + tx(t::kChatSend) + "\t\t" + d;
        s += "\nkey\ttriangle\tEsc\t" + tx(t::kScreenBackKey);
        s += "\nkey\tsquare\tBackspace\t" + tx(t::kDeleteWord);
        s += "\nkey\tstart\tEnter\t" + tx(t::kChatSend) + "\tright";
        s += song_corner();
        s += "\nstyle\tC\nfullframe\nnoglobe";   // (a screen of its own over the game's framing, as the code keypad: nothing read through its keys)
        if (menus_results_on_) s += "\nwash";   // (over RESULTS: the race's scene behind it, no framing -- RESULTS' wash)
        return s + menus_heading(tx(t::kChatTitle));
    }
    // the keyboard's T in the ROOM (native_play: nativepad's modes 1 / 2 -- ours, the hidden page never sees it): the
    // chat line typed in place (a pad's R1: the chat keyboard)
    void menus_room_chat() {
        if (!room_overlay_on_ || chat_typing_ || !typing_on_ || !typed_ || popup_ != kNoPopup) return;
        fe_select();   // FESelect
        (void)typed_();   // (anything typed before: dropped)
        chat_line_.clear();
        chat_cont_ = 0;
        chat_typing_ = true;
        typing_on_(true);
        room_overlay_next_ = 0;
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: chat typing\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    // RESULTS' T (native_play: nativepad's room keys mode 5 -- ours): the chat line typed in place, as in the ROOM
    void menus_results_chat() {
        if (!menus_results_on_ || chat_typing_ || !typing_on_ || !typed_ || popup_ != kNoPopup) return;
        (void)typed_();   // (anything typed before: dropped)
        chat_line_.clear();
        chat_cont_ = 0;
        chat_typing_ = true;
        typing_on_(true);
        menus_results_next_ = 0;
        menus_sound(0x00285340u, "select", "RESULTS");
        std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: chat typing\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    // RESULTS' Esc (native_play: nativepad's room keys mode 5 -- ours, the page never sees it): Leave, back to the hub after
    // the race -- perf's after_race_choice(false), then the hidden wait box's CANCEL (polish's answer_results_wait)
    void menus_results_leave() {
        if (!menus_results_on_ || menus_results_left_) return;
        rr_gate_read(true);   // (Road Rage: a read as the lead-out is asked -- the page's last moment, its flags not set yet)
        const std::uint64_t v = platform::vblank_count();
        menus_results_left_ = true;
        menus_sound(0x002852A0u, "back", "RESULTS");   // (Leave: FEBack)
        std::fprintf(stderr, "online guard: mark leave %s at VBlank %llu\n", b3native::online::joining() ? "joiner" : "host", static_cast<unsigned long long>(v));   // (pkgcheck landed())
        menus_choice(*this, false);
        if (!b3native::online::joining()) {   // (the host: no new game -- its players told now, not at its after-race start)
            b3native::platform::online_set_no_new_game(true);
            std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: Leave, no new game: the players told\n", static_cast<unsigned long long>(v));
        }
        const bool answered = menus_results_cancel && menus_results_cancel();
        std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: Leave (back to the hub after the race%s)\n", static_cast<unsigned long long>(v),
                     answered ? "; the wait's box answered CANCEL" : "");
        if (answered) std::fprintf(stderr, "online guard: hidden press: the results wait box's CANCEL (RESULTS' Leave) at VBlank %llu\n", static_cast<unsigned long long>(v));
        menus_results_next_ = 0;
        results_lead_out("Leave");
    }
    // (2026-12-23) the race results pages led out as the game's own leave does [C the results page's YES to its question
    // 312: StartLeadOut(66) -- CB3OnlineEndOfRaceState, event 0x42: the front end, the players not kept together]: our
    // Leave set only the choice, and the page stayed until the host's press or its own 115 s. This copy only: a joiner's
    // leaving moves nobody else; the after-race path then goes on as the choice says
    // (asked here, done by results_lead_out_frame once this race's post-race setup has run [C 0x42F0F0: the profile's
    //  counts, the autosave the front end then takes] and the page is ready: led out before it -- a Leave the moment
    //  RESULTS came up -- the front end skipped the after-race path and sat on its first page)
    const char* lead_out_pending_ = nullptr;
    bool results_host_left_ = false, results_host_press_ = false;
    std::uint64_t results_standings_at_ = 0, results_up_at_ = 0;
    std::uint64_t post_race_at_ = 0;
    void results_lead_out(const char* why) {
        if (!lead_out_pending_ && !menus_results_left_) rr_gate_read(true);   // (Road Rage: the read at the lead-out's asking)
        if (!lead_out_pending_) std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: %s: the results page to lead out (once ready)\n", static_cast<unsigned long long>(platform::vblank_count()), why);
        lead_out_pending_ = why;
    }
    std::uint64_t lead_out_ready_at_ = 0;   // (the page ready with a lead-out asked, the post-race setup not seen: since)
    void results_lead_out_frame() {
        if (!lead_out_pending_) { lead_out_ready_at_ = 0; return; }
        if (!race_results_page(b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu)) {   // (no results page: the request gone)
            lead_out_pending_ = nullptr;
            lead_out_ready_at_ = 0;
            return;
        }
        if ((b3host::load<std::uint32_t>(kPageState) & 0xFF) != 5) return;
        if (!post_race_at_) {   // (the post-race hook not installed, or not called: after 5 s with the page ready, led out anyway)
            const std::uint64_t v = platform::vblank_count();
            if (!lead_out_ready_at_) lead_out_ready_at_ = v;
            if (v < lead_out_ready_at_ + 300) return;
            std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: no post-race setup seen in 5 s: led out without it (CHECK)\n", static_cast<unsigned long long>(v));
        }
        lead_out_ready_at_ = 0;
        const char* why = lead_out_pending_;
        lead_out_pending_ = nullptr;
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if (!race_results_page(cur)) return;
        // (a lead-out already under way -- the host's go-on in the same moment: StartLeadOut would replace its event and
        //  start it again; the page leaves anyway, the choice taking this copy where it chose)
        if (b3host::load<std::uint32_t>(0x01E90240u + 0x1E4u) == 3) {
            std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: %s: the results page already leading out (event %u): nothing more\n",
                         static_cast<unsigned long long>(platform::vblank_count()), why, b3host::load<std::uint32_t>(0x01E90240u + 0x1E8u));
            return;
        }
        // (anything of ours over RESULTS goes with it: a popup -- the chat keypad, a message -- and a chat line being typed)
        if (popup_ != kNoPopup && panel_.close) panel_.close();
        if (chat_typing_) chat_stop();
        b3host::call_guest<void>(0x0030D560u, 0x01E90240u, 0x42u, 0u);   // StartLeadOut(66)
        std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: %s: the results page led out (the game's own leave, event 66)\n", static_cast<unsigned long long>(platform::vblank_count()), why);
    }
private:
    // our heading (fedesign's shared game heading, dev a5e99fc5: 'logo' / 'heading' lines on a full screen -- drawn as the
    // game draws its own; the game's heading text under it withheld): the game's ONLINE (183) red, the title steel
    std::string menus_heading(const std::string& title) {
        std::string t = title;
        for (char& c : t) if (c == '\t' || c == '\n') c = ' ';
        return "\nlogo\t" + game_text_utf8(183u, "ONLINE") + (t.empty() ? std::string() : "\nheading\t" + t);
    }
    template <class U> static void menus_choice(U& u, bool to_room) {   // (perf's after_race_choice where the branch has it)
        if constexpr (requires { u.after_race_choice(to_room); }) u.after_race_choice(to_room);
    }
    void menus_results_frame() {
        const std::uint64_t v = platform::vblank_count();
        if (menus_results_on_) song_stall_sample();
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if (cur == kHubPage || !b3native::online::in_online_section()) { menus_results_armed_ = false; menus_results_left_ = false; }
        // (armed at the launch from the ROOM -- menus_band_frame; up over both of the race's results pages, a popup of ours
        //  included: dimmed under it, the old page never what shows)
        const bool in = menus_results_armed_ && (race_results_page(cur));
        if (!in) {
            menus_results_settled_ = false;
            menus_settle_from_ = 0;
            menus_settle_key_.clear();
            if (menus_results_on_) {
                menus_results_on_ = false;
                menus_results_last_.clear();
                if (panel_.overlay) panel_.overlay("");
                std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS closed\n", static_cast<unsigned long long>(v));
                post_race_at_ = 0;   // (the next race's setup awaited again)
                results_host_left_ = results_host_press_ = false;
                results_standings_at_ = results_up_at_ = 0;   // (the next RESULTS timed from its own opening, never this one's)
                menus_results_key_.clear();   // (the next race's standings logged and timed as new)
                lead_out_pending_ = nullptr;
            }
            return;
        }
        {   // (the player's Cross / Enter / Space reaches the race's page: its own continue -- a hidden press, phase B §9.6 item 8)
            const std::int8_t pad = b3host::load<std::int8_t>(0x004F6061u);
            const b3host::gaddr blk = 0x004F50C0u + 0x12Cu * static_cast<std::uint32_t>(pad < 0 ? 0 : pad) + 0xD48u;
            const bool cross = b3host::load<std::uint16_t>(blk + 0x44) != 0;   // (its press's edge only -- review: not each VBlank it is held)
            const bool ready = b3native::online::joining() && results_page_state_ == 4 && v - results_page_seen_ < 10;   // (pressed already: withheld, no sound)
            if (cross && !menus_results_cross_ && results_host_left_ && popup_ == kNoPopup && !chat_typing_) results_host_press_ = true;   // (To the room with the host gone: on at once)
            if (cross && !menus_results_cross_ && !menus_results_left_ && popup_ == kNoPopup && !ready) {
                std::fprintf(stderr, "online guard: hidden press: the race results page's Cross (RESULTS' To the room) at VBlank %llu\n", static_cast<unsigned long long>(v));
                menus_sound(0x00285340u, "select", "RESULTS");   // (To the room: FESelect -- the hidden page's own withheld)
            }
            menus_results_cross_ = cross;
        }
        // (a joiner whose host has said "no new game" or has gone: nothing more comes here, the host's press neither. Her
        //  RESULTS stays at least 10 s after its standings came, the host's words in place of WAITING FOR; her Leave or
        //  To the room takes her on at once, else she is led out at the 10 s -- at once if she had read them that long)
        const bool host_left = b3native::online::joining() && (b3native::platform::online_host_done() || b3native::platform::online_host_gone());
        if (host_left && !menus_results_left_) {
            if (!results_host_left_) {
                results_host_left_ = true;
                std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: the host made no new game or has gone: its words here, on at a press or 10 s after the standings\n", static_cast<unsigned long long>(v));
            }
            const std::uint64_t read_from = results_standings_at_ ? results_standings_at_ : results_up_at_;   // (no standings ever: from RESULTS' opening)
            if (results_host_press_ || (read_from && v >= read_from + 600)) {
                menus_results_left_ = true;
                results_lead_out("the host made no new game");
            }
        }
        results_lead_out_frame();
        if (chat_typing_) { chat_frame(); menus_results_next_ = 0; }   // (the line typed in place: Enter sends, Esc gives up -- shown at once)
        if (menus_results_on_ && v < menus_results_next_) return;
        menus_results_next_ = v + 15;
        platform::OnlineStandings st;   // (the race's cars: direct reads, behind the throttle)
        if (!platform::online_standings(&st)) return;
        namespace os = online_screens;
        os::ResultsView rv;
        std::sort(st.players.begin(), st.players.end(), [](const auto& a, const auto& b) {
            if (a.finished != b.finished) return a.finished;
            return a.place < b.place;
        });
        for (const auto& p : st.players) {
            std::string nm = p.me ? menus_my_name() : p.name;   // (whole: results_a_spec shows them by one rule -- ShownNames)
            if (!p.me && !p.left) menus_car_names_[p.car] = nm;   // (a car's player, kept: shown by name if they leave mid-race)
            if (p.left && nm.empty()) { const auto it = menus_car_names_.find(p.car); nm = it != menus_car_names_.end() ? it->second : std::string("?"); }   // (the game's name first: it keeps the player listed)
            os::ResultRow r;
            r.name = nm;
            for (const auto& [n2, pic] : menus_pics_) if (n2 == nm) r.pic = pic;
            r.place = p.place;
            r.finished = p.finished;
            r.me = p.me;
            r.left = p.left;
            r.host = p.host;   // (the network's player 0 -- not a name match: two players may share one)
            r.time_s = p.time_s;
            r.lap = p.lap;
            r.km = p.into_m < 0 ? -1.0f : p.into_m / 1000.0f;
            rv.rows.push_back(r);
            rr_row_cars_.push_back(p.car);
        }
        rr_fill(rv);   // (onlscreens W3: Road Rage's teams, status, bonus and heading, once its own page is ready)
        rr_row_cars_.clear();
        {   // the standings shown once they hold still: a finish still on its way from another copy (its message a few
            // VBlanks behind) made the first rows wrong for a moment -- the winner second, a finisher still "racing". The
            // rows wait until one update (15 VBlanks) finds them as the last did, 30 VBlanks at least, 2 s at most
            std::string key;
            for (const os::ResultRow& r : rv.rows) key += std::to_string(r.place) + r.name + (r.finished ? "f" : r.left ? "l" : "r") + ";";
            if (!menus_results_settled_) {
                if (!menus_settle_from_) menus_settle_from_ = v;
                if ((key == menus_settle_key_ && v >= menus_settle_from_ + 30) || v >= menus_settle_from_ + 120) menus_results_settled_ = true;
                menus_settle_key_ = key;
            }
            if (!menus_results_settled_) rv.rows.clear();
        }
        const bool streamer = b3native::platform::online_streamer();
        for (const auto& l : b3native::platform::online_room_chat())
            rv.chat.push_back({l.name, streamer ? b3native::online::mask_codes(l.text, tx(online_texts::kHidden)) : l.text, menus_chat_id(l.name)});
        rv.song_corner = song_popup_up();
        rv.chat_typing_ok = typing_on_ && typed_;
        if (results_host_left_) {   // (the host gone or making no new game: its words, not WAITING FOR)
            std::string title, line;
            host_gone_words(&title, &line);
            rv.host_left = line.empty() ? tx(online_texts::kGuardGameGone) : line;
        } else if (b3native::online::joining() && results_page_state_ == 4 && v - results_page_seen_ < 10) {   // (ready: whom it waits for)
            std::string h = b3native::platform::online_host_name();
            if (const std::size_t t = h.find('#'); t != std::string::npos) h.resize(t);
            rv.waiting_for_host = h.empty() ? tx(online_texts::kMenusTheHost) : h;
        }
        if (!b3native::online::joining() && !results_host_left_) {   // (the host: who pressed To the room and waits for its press)
            const std::uint32_t wm = b3native::platform::online_results_wait_mask();
            for (const os::ResultRow& r : rv.rows) {
                if (r.me || !wm) continue;
                const int seat = b3native::platform::online_seat_of_shown(r.name);
                if (seat > 0 && (wm >> seat & 1u)) rv.waiting_on_me.push_back(r.name);
            }
            std::string said;
            for (const std::string& n : rv.waiting_on_me) said += (said.empty() ? "" : ", ") + n;
            if (said != results_waiting_said_) {
                results_waiting_said_ = said;
                std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: waiting for this host's To the room: %s\n", static_cast<unsigned long long>(v), said.empty() ? "nobody" : said.c_str());
            }
        }
        if (!b3native::online::joining() && results_page_state_ == 3 && results_page_ && v - results_page_seen_ < 10) {   // (the host's countdown: the page's own line)
            const b3host::gaddr line = b3host::load<std::uint32_t>(results_page_ + 0x30) & 0x01FFFFFFu;
            if (line) rv.countdown = read_u16(line, 96);
        }
        rv.typing = chat_typing_;
        rv.typed = chat_line_;
        // (onlscreens W3: Road Rage's heading the game's own end word -- YOU WON / YOU LOST / its even word -- as its page's)
        const std::string head = rv.road_rage && !rv.rr_heading.empty() ? rv.rr_heading : game_text_utf8(598u, "RESULTS");
        const std::string s = os::results_a_spec(rv, menus_room_, lang()) + menus_heading(head) + song_stall_spec();
        if (s != menus_results_last_) {
            std::string line;   // (the standings as shown, logged on a change: each copy's own place checks the others' tables)
            os::ShownNames ns;   // (the names as the screen shows them: one rule)
            for (const os::ResultRow& r : rv.rows) ns.all.push_back(r.name);
            for (const os::RoomChat& c : rv.chat) ns.all.push_back(c.name);
            for (os::ResultRow r : rv.rows) {
                r.name = ns(r.name);
                char b[96];
                if (r.finished) std::snprintf(b, sizeof b, "%s%d %s finished %s", line.empty() ? "" : ", ", r.place, r.name.c_str(), os::race_time(r.time_s).c_str());
                else if (r.left) std::snprintf(b, sizeof b, "%s%d %s left", line.empty() ? "" : ", ", r.place, r.name.c_str());
                else if (r.km < 0) std::snprintf(b, sizeof b, "%s%d %s lap %d", line.empty() ? "" : ", ", r.place, r.name.c_str(), r.lap);   // (no lap length yet: as the screen, no distance)
                else std::snprintf(b, sizeof b, "%s%d %s lap %d %.2f km", line.empty() ? "" : ", ", r.place, r.name.c_str(), r.lap, static_cast<double>(r.km));
                line += b;
            }
            std::string key;   // (logged when a place or a finish changes, not each distance)
            for (const os::ResultRow& r : rv.rows) key += std::to_string(r.place) + r.name + (r.finished ? "f" : r.left ? "l" : "r") + ";";
            if (key != menus_results_key_) {
                if (!results_standings_at_) results_standings_at_ = v;   // (its standings up: read from here)
                menus_results_key_ = key;
                std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS standings: %s%s\n", static_cast<unsigned long long>(v), line.c_str(),
                             st.guessed ? " (CHECK: the finishers list names a car otherwise than the grid)" : "");
            }
            const std::size_t c = s.find("\ncard\t");
            const std::string card = c == std::string::npos ? std::string() : s.substr(c + 6, s.find('\n', c + 1) - c - 6);
            if (menus_results_last_.find("\ncard\t" + card + "\n") == std::string::npos)
                std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: %s\n", static_cast<unsigned long long>(v), card.c_str());
            menus_results_last_ = s;
            if (panel_.overlay) panel_.overlay(s.c_str());
        }
        if (!menus_results_on_) {
            menus_results_on_ = true;
            results_up_at_ = v;
            std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS up (%zu players)\n", static_cast<unsigned long long>(v), rv.rows.size());
            b3native::test_events::fire("results");   // (checks)
        }
    }
    // [menus hook] §8 stage 4: the ROOM in style A -- the data gathered here (the room's names, cars, pings, the race, the
    // chat), the spec built by online_screens.h (room_a_spec); its focus and mutes kept in menus_room_
    online_screens::RoomState menus_room_;
    bool menus_focus_seen_ = false;   // [menus hook] (the ROOM's focus known: a change of it plays the move sound)
    int menus_sel_prev_ = -1;         // (the game's table row last VBlank)
    void menus_sound(b3host::gaddr fn, const char* kind, const char* screen) {   // (the game's menu sound for our screen, through the guard, logged)
        OnlineBoxGuard::port_call(fn, 0x01E7A800u);
        std::fprintf(stderr, "[online-ui] VBlank %llu: sound %s (%s)\n", static_cast<unsigned long long>(platform::vblank_count()), kind, screen);
    }
    bool menus_cs_ = false, menus_cs_timed_ = false;   // [menus hook] (car select seen / left: the ROOM's wall time from it)
    std::chrono::steady_clock::time_point menus_cs_left_{};
    bool menus_ready_ = false;
    bool menus_asks_ = false;          // [menus hook] the host's room with a player not ready: Space asks first
    bool menus_can_start_ = false;     // (the host with a player to race, nothing over the room)
    std::string menus_not_ready_;
    bool start_watch_ = false;         // (our START GAME sent: the room's mode watched for the game's own refusal, 17 -> 12)
    std::vector<std::pair<std::string, std::string>> room_names_shown_;   // (the room's rows: each name as read, as shown)
public:
    // [menus hook] §7: CREATE GAME from the hub, as its row does (the host left: 'Make your own?' Yes) -- taken once the hub is up
    void menus_open_create() {
        screen_pending_ = kCreateGame;
        screen_pending_until_ = platform::vblank_count() + 600;
        std::fprintf(stderr, "[online-ui] VBlank %llu: §7: CREATE GAME (make your own)\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    // the host's Space in the ROOM (native_play: nativepad's mode 2 -- ours, the hidden page never sees it): with a player
    // not ready our question first; else the room's own START GAME, called -- review: no synthesized press
    // find S: why the host's Start is not taken now, in words for the log (each condition can_start asks; built at the
    // press only, on the game thread as the press is)
    std::string start_refusal() const {
        std::string w;
        auto add = [&w](const std::string& s) { w += (w.empty() ? "" : ", ") + s; };
        if (account_.empty()) add("no player name");
        if (popup_ != kNoPopup) add("a popup up");
        const std::uint32_t cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if (cur != kWaitingRoomPage) { char b[40]; std::snprintf(b, sizeof b, "the page %08X, not the room", cur); add(b); }
        if (const unsigned st = b3host::load<std::uint32_t>(kPageState) & 0xFF; st != 5) add("the page not taking input (state " + std::to_string(st) + ")");
        if (b3host::call_guest<int>(0x0026F410u, 0x01E32AE0u) == 0) add("this copy not the game's host (AmIHost)");
        if (const int n = platform::online_hosted_players(); n < 2) add("players " + std::to_string(n) + " (2 needed)");
        if (b3host::load<std::uint8_t>(kKeyboard + 0xA) != 0) add("the on-screen keyboard up");
        return w.empty() ? std::string("no reason found (a change within the VBlank)") : w;
    }
    // the game's own start conditions now: CB3OnlineLobbyPage::Update's case 17 (0x316E80) launches only with +0x13A4 (every
    // player's NAT data finalised) and +0x13A5 (every player with a car the room allows) set and more than one player
    // (D_01E32B08); else back to the listed room, in silence. Read only while the waiting room is the page taking input;
    // each joiner from the network's player list (func_002366D0; 0: this copy): its name (+0x4B8), its car -- come
    // (+0x4B8 +0x31, 0 until then) and one the room allows (func_00311EA0 on +0x20 / +0x32, as func_00312420 asks: the
    // host's CARS changed, that player is sent to car select by their own copy's message) -- and its link, both ways, as
    // UpdateNATData asks: this copy's NAT state with it done (+0x4F0 == 2, AllNATDataIsFinalised) and its own list saying
    // this copy and every other player done (+0x580 / +0x5A0, func_0023B380)
    online_room::StartBlock start_block_now(std::string& name) const {
        name.clear();
        if ((b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) != kWaitingRoomPage || (b3host::load<std::uint32_t>(kPageState) & 0xFF) != 5)
            return online_room::StartBlock::kNone;   // (not the room taking input: the other checks say why)
        const bool nat = b3host::load<std::uint8_t>(kWaitingRoomPage + 0x13A4) != 0, cars = b3host::load<std::uint8_t>(kWaitingRoomPage + 0x13A5) != 0;
        const int n = b3host::load<std::int32_t>(0x01E32B08u);
        std::vector<online_room::StartJoiner> js;
        if (!nat || !cars)
            for (int i = 0; i < n && i < 8; ++i) {
                const std::uint32_t p = b3host::call_guest<std::uint32_t>(0x002366D0u, 0x01E32AE0u, i);
                if (p == 0) continue;
                online_room::StartJoiner j;
                for (unsigned k = 0; k < 0x20; ++k) {
                    const char c = static_cast<char>(b3host::load<std::uint8_t>(p + 0x4B8u + k));
                    if (!c) break;
                    j.name += c;
                }
                j.has_car = b3host::load<std::uint8_t>(p + 0x4B8u + 0x31u) != 0 &&
                            b3host::call_guest<int>(0x00311EA0u, kWaitingRoomPage, static_cast<b3host::ps2_ulong>(b3host::load<std::uint64_t>(p + 0x4B8u + 0x20u)),
                                                    static_cast<int>(b3host::load<std::uint8_t>(p + 0x4B8u + 0x32u))) != 0;
                j.linked = b3host::load<std::int32_t>(p + 0x4F0u) == 2 && b3host::call_guest<int>(0x0023B380u, p) != 0;
                js.push_back(j);
            }
        return online_room::start_block(nat, cars, n, js, name);
    }
    std::string start_block_text(online_room::StartBlock b, const std::string& raw) const {
        namespace t = online_texts;
        std::string name = online_screens::ShownNames::bare(raw);   // (the network list's name, as the room's row shows it)
        for (const auto& [r, shown] : room_names_shown_)
            if (r == raw) { name = shown; break; }
        if (b == online_room::StartBlock::kChoosingCar) return t::online_text_f(t::kStartChoosingCar, lang(), name);
        if (b == online_room::StartBlock::kConnecting) return t::online_text_f(t::kStartConnecting, lang(), name);
        return t::online_text(t::kStartCouldNot, lang());
    }
    // the Start (and the question's Yes: someone can join while it is open) against those conditions: false, said why
    bool room_start_conditions_ok(const char* why) {
        std::string name;
        const online_room::StartBlock b = start_block_now(name);
        if (b == online_room::StartBlock::kNone) return true;
        show_message(start_block_text(b, name));
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: Start (%s) refused: the game's own conditions (%s%s%s)\n", static_cast<unsigned long long>(platform::vblank_count()), why,
                     b == online_room::StartBlock::kChoosingCar ? "a car not chosen" : b == online_room::StartBlock::kConnecting ? "not linked" : "not known",
                     name.empty() ? "" : ": ", name.c_str());
        return false;
    }
    void menus_room_space() {
        if (!room_overlay_on_ || popup_ != kNoPopup || chat_typing_ || !menus_can_start_) {
            std::string why;
            if (!room_overlay_on_) why = "the ROOM screen not up";
            else if (chat_typing_) why = "the chat being typed";
            else if (popup_ != kNoPopup) why = "a popup up";
            else why = start_refusal();
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: Start (Space) refused: %s\n", static_cast<unsigned long long>(platform::vblank_count()), why.c_str());
            return;
        }
        fe_select();
        if (!room_teams_ok("Space") || !room_size_ok("Space") || !room_start_conditions_ok("Space")) return;
        if (menus_asks_) {
            ask(online_texts::online_text_f(online_texts::kMenusStartAsk, lang(), menus_not_ready_), kMenusStartAnywayAction, platform::OnlinePlayer{});
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: Start asked (not ready: %s)\n", static_cast<unsigned long long>(platform::vblank_count()), menus_not_ready_.c_str());
            return;
        }
        menus_room_start("Space");
    }
    // the room's own START GAME [C CB3OnlineLobbyPage::func_00315560, its OPTIONS' action 0 (START GAME, string 954; §3d):
    // the lobby's LeaveGameImmediately (0x335DE0) -- the game out of the lobby's list, to the race -- and the page's mode
    // 0x11, its launch], as its own row does; the room page current and listed (mode 1)
    void menus_room_start(const char* why) {
        if ((b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) != kWaitingRoomPage || b3host::load<std::uint8_t>(kWaitingRoomPage + 0x13AC) != 1) {
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: Start (%s) not now (the room not listed)\n", static_cast<unsigned long long>(platform::vblank_count()), why);
            return;
        }
        if (!room_teams_ok(why) || !room_size_ok(why) || !room_start_conditions_ok(why)) return;
        b3host::call_guest<void>(0x00335DE0u, 0x01E3CD44u);   // LeaveGameImmediately
        b3host::store<std::uint8_t>(kWaitingRoomPage + 0x13AC, 0x11);
        start_watch_ = true;
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: Start (%s): the room's own START GAME\n", static_cast<unsigned long long>(platform::vblank_count()), why);
    }
private:   // (this joiner's own READY, V; the network's flags: online's)
    std::string room_screen_spec(bool can_start) {
        namespace t = online_texts;
        namespace os = online_screens;
        const b3host::gaddr page = kWaitingRoomPage;
        std::vector<std::string> names;
        for (unsigned r = 0; r < 6; ++r) names.push_back(read_u16(b3host::load<std::uint32_t>(page + 0x370 + r * 0x50 + 0x48) & 0x01FFFFFFu, 32));
        os::RoomView v;
        v.we_host = platform::online_hosted_players() > 0;
        v.max_players = v.we_host ? static_cast<unsigned>(b3native::platform::online_max_players())
                        : b3native::platform::online_joined_max_players() > 0 ? static_cast<unsigned>(b3native::platform::online_joined_max_players()) : 6u;   // (a joiner: its host's seats)
        v.title = names[0].empty() ? std::string() : txf(t::kRoomTitle, names[0]);
        v.title = online_screens::upper(v.title);
        const std::uint32_t ready_mask = b3native::platform::online_room_ready_mask();
        // (the focus: the ROOM's own (roominput: room_focus -- Up / Down move it, Cross opens the card on it; no press reaches
        //  the game's table))
        const int sel = room_focus();
        // (the focus: the game's own row -- the one its Cross opens the card for -- and nothing when that row is empty: a
        //  player gone from it leaves no highlight on whoever moved up -- review. The move sound on the row's change only:
        //  the player's input, not a join or a leave)
        if (menus_focus_seen_ && sel != menus_sel_prev_) menus_sound(0x002853F0u, "move", "the ROOM");   // (FEVerticalMove)
        menus_focus_seen_ = true;
        menus_sel_prev_ = sel;
        menus_room_.focus = static_cast<std::size_t>(-1);
        menus_room_.focus_name.clear();
        std::vector<unsigned> row_of;   // (each shown player's row: its network player for the team)
        for (unsigned r = 0; r < 6; ++r) {
            if (names[r].empty()) continue;
            row_of.push_back(r);
            if (static_cast<int>(r) == sel) {
                menus_room_.focus = v.players.size();
                menus_room_.focus_name = names[r];
            }
            os::RoomPlayer p;
            p.name = names[r];
            if (!room_car(r, &p.pic, &p.car)) p.car.clear();
            p.ping_ms = static_cast<unsigned>(ping_ms_[r]);
            p.host = r == 0;
            // (this player's row: the host's the first; a joiner's the row whose network player is the local one -- the
            //  manager's entry null [C GetPlayer, +0x8 + 4 i], as the card's Cross reads a row's player; a room name is the
            //  lobby's, never the account's tagged one, so a name match never found a joiner's row)
            p.me = v.we_host ? r == 0 : (b3host::load<std::uint32_t>(0x01E32AE0u + 8u + 4u * r) & 0x01FFFFFFu) == 0;
            // (READY's bits are the link's seats, not the room's rows: a player who left keeps their seat from the next one --
            //  the row's seat from its network player's address; not known yet: its row, as before)
            const int seat = p.host ? 0 : b3native::platform::online_seat_of_shown(p.name);
            if (!p.me && !p.host && menus_seat_seen_[p.name] != seat + 1) {   // (each row's seat, as it is first known or changes)
                menus_seat_seen_[p.name] = seat + 1;
                std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: %s at seat %d (row %u)\n", static_cast<unsigned long long>(platform::vblank_count()), p.name.c_str(), seat, r);
            }
            p.ready = p.host || (p.me && menus_ready_) || (ready_mask >> (seat >= 0 ? static_cast<unsigned>(seat) : r) & 1u);
            v.players.push_back(p);
        }
        v.ready_known = true;   // (the link's READY: online_room_ready_mask, the host's relayed mask on a joiner)
        // the race: the game's settings as the room's own ticker has them (CB3OnlineLobbyPage::BuildGameOptionsText: the
        // lobby's vtable +0xBC fills 0x40 bytes -- mode +0x14, track +0xC / +0x20, laps and cars +0x1C -- on the host and
        // on a joiner alike), the host's own choice of who can join, its code
        const b3host::gaddr q = GuestArena::kOnlineRoom.address + 0x200;
        b3host::gaddr fill = b3host::load<std::uint32_t>(0x01E3CD44u) & 0x01FFFFFFu;
        fill = fill ? b3host::load<std::uint32_t>(fill + 0xBC) & 0x01FFFFFFu : 0;
        if (fill) {
            for (unsigned k = 0; k < 0x40; k += 4) b3host::store<std::uint32_t>(q + k, 0);
            b3host::call_guest<void>(fill, 0x01E3CD44u, q);
            const std::vector<std::int32_t> p = {static_cast<std::int32_t>(b3host::load<std::uint32_t>(q + 0xC)), 0, static_cast<std::int32_t>(b3host::load<std::uint32_t>(q + 0x14)), 0,
                                                 static_cast<std::int32_t>(b3host::load<std::uint32_t>(q + 0x1C)), static_cast<std::int32_t>(b3host::load<std::uint32_t>(q + 0x20))};
            if (p[2] != room_type_)   // (the room's mode as this copy's game has it: logged when it changes -- checks: gm)
                std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: its mode %d\n", static_cast<unsigned long long>(platform::vblank_count()), p[2]);
            room_type_ = p[2];
            if (const std::string m = game_mode_name(p); !m.empty()) v.race.push_back({tx(t::kRoomModeL), m});
            if (const std::string tr = game_track_name(p); !tr.empty()) v.race.push_back({tx(t::kRoomTrackL), tr});
            const std::uint32_t w = static_cast<std::uint32_t>(p[4]);
            const unsigned laps = w >> 24, cls = (w >> 8) & 0xFFu;
            if ((p[2] == 0 || p[2] == 1) && laps >= 1 && laps <= 9) v.race.push_back({tx(t::kRoomLapsL), std::to_string(laps)});
            std::string cars = cls == 0 ? tx(t::kRoomAnyCars) : cls == 1 ? tx(t::kRoomHostClass) : std::string();
            if (cls >= 2 && cls <= 7) cars = title_case(game_text_utf8(b3host::load<std::uint32_t>(0x004C9B50u + 4u * cls), ""));
            if (!cars.empty()) v.race.push_back({tx(t::kRoomCarsL), cars});
            if (p[2] == 0)   // TAKEDOWNS: the room's rule as this copy's game heard it (the host's record) -- joiners see it before READY
                v.race.push_back({tx(t::kRoomTakedownsL), tx(b3native::platform::online_room_takedowns() ? t::kTakedownsEasier : t::kTakedownsOriginal)});
            std::string facts;   // (THE RACE as this copy shows it, and the seats: logged when it changes -- checks: hand h1)
            for (const auto& f : v.race) facts += (facts.empty() ? "" : "; ") + f.label + " " + f.value;
            facts += "; seats " + std::to_string(v.max_players);
            if (facts != room_facts_said_) {
                room_facts_said_ = facts;
                std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM's race: %s\n", static_cast<unsigned long long>(platform::vblank_count()), facts.c_str());
            }
        }
        if (v.we_host) {   // (the host's own: who can join, its code)
            v.race.push_back({tx(t::kRoomWhoL), tx(b3native::platform::online_friends_only() ? t::kRoomFriendsOnly : t::kRoomAnyone)});   // (onlscreens W22: as admitted now)
            const std::string code = b3native::platform::online_short_code();
            if (!code.empty()) v.race.push_back({tx(t::kRoomCodeL), b3native::platform::online_streamer() ? tx(t::kHidden) : code, 0xF2B233u});
        }
        const bool streamer = b3native::platform::online_streamer();
        for (const auto& l : b3native::platform::online_room_chat())   // (§7.3: a code in the chat hidden on a streamer's screen)
            v.chat.push_back({l.name, streamer ? b3native::online::mask_codes(l.text, tx(t::kHidden)) : l.text, menus_chat_id(l.name)});
        v.typing = chat_typing_;
        v.typed = chat_line_;
        if (room_type_ == 1) {   // Road Rage: each player's team, as the game's own room table colours it [C RebuildList 0x312420]
            v.team_word[0] = rr_word(765, "BLUE TEAM");
            v.team_word[1] = rr_word(766, "RED TEAM");
            bool any[2] = {false, false};
            for (std::size_t k = 0; k < v.players.size() && k < row_of.size(); ++k) {
                v.players[k].team = room_team(row_of[k]);
                any[v.players[k].team] = true;
            }
            // (a team empty -- after a rematch only some came back, or everyone on one side: the game's own refusal words,
            //  said by the ROOM itself, before anyone presses Start)
            if (v.players.size() >= 2)
                if (const int w = b3native::online_room::road_rage_start_refusal(any[0], any[1]))
                    v.team_empty = game_text_utf8(static_cast<std::uint32_t>(w), w == 3118 ? "NEED MORE PLAYERS ON BLUE TEAM" : "NEED MORE PLAYERS ON RED TEAM");
        }
        v.can_start = can_start;
        v.song_corner = song_popup_up();
        menus_pics_.clear();
        for (const os::RoomPlayer& q : v.players) menus_pics_.emplace_back(q.name, q.pic);   // (the band's and RESULTS' pictures)
        for (const os::RoomPlayer& q : v.players) if (q.me) menus_my_room_name_ = q.name;   // (this player's name as the room knows it)
        if (!v.players.empty()) menus_host_name_ = v.players.front().name;
        menus_not_ready_ = os::not_ready_names(v);
        {   // (each player's name as the rows show it -- bare, or tagged where two share it -- for the Start's messages)
            const os::RoomView sv = os::shown_view(v);
            room_names_shown_.clear();
            for (std::size_t i = 0; i < v.players.size() && i < sv.players.size(); ++i) room_names_shown_.emplace_back(v.players[i].name, sv.players[i].name);
        }
        menus_asks_ = v.we_host && v.can_start && !menus_not_ready_.empty();
        menus_can_start_ = v.we_host && v.can_start;
        // [menus hook] checks only: B3NATIVE_MENUS_SAMPLE=band|band_trax|results|results_all shows a sample of a screen not
        // hooked yet in the ROOM's place (the room's own players, pictures and chat), for its shots; roadrage | roadrage15
        // (onlscreens W3): Road Rage's RESULTS, 3 + 3 or 1 + 5 players a team, its game words as the real one's;
        // B3NATIVE_MENUS_SAMPLE_NAMES=short: short neutral made-up names (the player's pictures) instead of the long ones
        static const std::string sample = [] { const char* e = std::getenv("B3NATIVE_MENUS_SAMPLE"); return std::string(e ? e : ""); }();
        if (!sample.empty()) {
            // (B3NATIVE_MENUS_SAMPLE_N: the players in it, 3 to 6 -- review's layout checks: long names, a long chat line)
            static const std::size_t want = [] { const char* e = std::getenv("B3NATIVE_MENUS_SAMPLE_N"); const int n = e ? std::atoi(e) : 3; return static_cast<std::size_t>(std::clamp(n, 3, 6)); }();
            std::vector<os::RoomPlayer> ps = v.players;
            static const bool short_names = [] { const char* e = std::getenv("B3NATIVE_MENUS_SAMPLE_NAMES"); return e && std::string(e) == "short"; }();
            const char* extra[] = {"Ann", "Kai", "Maximilian#0427", "Jo", "Alexandrina"};
            if (short_names) { extra[2] = "Sam"; extra[3] = "Ida"; extra[4] = "Noa"; }
            static const bool long_names = [] { const char* e = std::getenv("B3NATIVE_MENUS_SAMPLE_NAMES"); return e && std::string(e) == "long"; }();
            if (long_names) { extra[0] = "WWWWWWWWWWWWWWW"; extra[1] = "MMMMMMMMMMMMMMM"; extra[2] = "WMWMWMWMWMWMWMW"; extra[3] = "MWMWMWMWMWMWMWM"; extra[4] = "WWWWWWWMMMMMMMM"; }   // (the 15 characters a name may have, the widest letters)
            for (int k = 0; k < 5 && ps.size() < want; ++k) { os::RoomPlayer q = ps.front(); q.name = extra[k]; q.host = false; q.me = false; q.ready = k % 2 == 0; ps.push_back(q); }
            if (want > 3) {
                v.chat.push_back({extra[2], "anyone up for a rematch after this one? same track, reversed please", ""});   // (the sample's own players)
                v.chat.push_back({extra[3], "gg", ""});
            }
            if (sample == "room") {
                v.players = ps;
                return os::room_a_spec(v, menus_room_, lang()) + menus_heading(v.title);
            }
            if (sample.rfind("band", 0) == 0) {
                os::BandView bv;
                for (std::size_t k = 0; k < ps.size(); ++k) bv.players.push_back({ps[k].name, ps[k].pic, k + 1 < ps.size(), ps[k].me});
                bv.timeout_left_s = 8.0f;
                bv.song_corner = v.song_corner || sample == "band_trax";   // (band_trax: EA TRAX's corner kept free, as while it shows)
                bv.can_leave = menus_band_can_leave();   // (as the real band: its Leave key)
                return os::band_spec(bv, lang());
            }
            os::ResultsView rv;
            const float times[6] = {151.4f, 153.95f, 160.2f, 161.5f, 170.25f, 171.0f};
            for (std::size_t k = 0; k < ps.size() && k < 6; ++k) {
                os::ResultRow rr{ps[k].name, ps[k].pic, ps[k].car, static_cast<int>(k) + 1, true, false, ps[k].host, ps[k].me, times[k]};
                if (k >= 2 && sample == "results") { rr.finished = false; rr.lap = 2; rr.km = 0.84f; }
                if (k >= 1 && sample == "resultswait") { rr.finished = false; rr.lap = 2; rr.km = 0.84f; }   // (five still racing: WAITING FOR's longest)
                if (k == 3 && sample == "results") rr.left = true;
                rv.rows.push_back(rr);
            }
            rv.chat = v.chat;
            rv.song_corner = v.song_corner;
            rv.chat_typing_ok = typing_on_ && typed_;   // (as the real RESULTS: R1 Chat where typing works)
            if (sample == "roadragewait" || sample == "roadragecount") {   // (onlscreens W3: the match still open -- BLUE: one out,
                // one still driving; RED still driving (no record yet); the heading the game's RESULTS; the waiting card, or the
                // host's early-leave countdown with its Cancel)
                for (std::size_t k = 0; k < rv.rows.size(); ++k) {
                    os::ResultRow& r = rv.rows[k];
                    r.team = k < 3 ? 0 : 1;
                    r.finished = k == 0 || k == 2;
                    if (k == 0) { r.status = rr_word(2861, "ELIMINATED"); r.out = true; r.bonus = 120; }
                    else if (k == 2) { r.status = rr_word(2861, "ELIMINATED"); r.out = true; r.bonus = 80; }
                    else r.driving = true;
                }
                if (sample == "roadragecount") {
                    std::string c = rr_word(315, "Leaving in %1 seconds");
                    if (const std::size_t p = c.find("%1"); p != std::string::npos) c.replace(p, 2, "23");
                    rv.countdown = c;
                }
                rv.road_rage = true;
                rv.rr_team[0] = rr_word(765, "BLUE TEAM");
                rv.rr_team[1] = rr_word(766, "RED TEAM");
                rv.rr_status_head = rr_word(764, "STATUS");
                rv.rr_bonus_head = rr_word(768, "BONUS");
                rv.rr_heading = rr_word(900, "RESULTS");
                return os::results_a_spec(rv, menus_room_, lang()) + menus_heading(rv.rr_heading);
            }
            if (sample.rfind("roadrage", 0) == 0) {   // (onlscreens W3: the teams, BLUE's three statuses, each row's bonus)
                const std::size_t blue = sample == "roadrage15" ? 1 : 3;
                for (std::size_t k = 0; k < rv.rows.size(); ++k) {
                    os::ResultRow& r = rv.rows[k];
                    r.team = k < blue ? 0 : 1;
                    r.bonus = 4250 - 500 * static_cast<int>(k);
                    if (r.team == 0) r.status = k == 0 ? os::race_time(r.time_s) : k == 1 ? rr_word(767, "SURVIVED") : rr_word(2861, "ELIMINATED");
                    r.out = r.team == 0 && k == 2;
                    if (r.team == 1) { r.status = rr_word(882, "TAKEDOWNS") + " " + std::to_string((k * 3) % 5); r.neutral = true; }   // (3, 1, 4, 2, 0 ...)
                }
                rv.road_rage = true;
                rv.rr_team[0] = rr_word(765, "BLUE TEAM");
                rv.rr_team[1] = rr_word(766, "RED TEAM");
                rv.rr_status_head = rr_word(764, "STATUS");
                rv.rr_bonus_head = rr_word(768, "BONUS");
                rv.rr_heading = rr_word(876, "YOU WON");
                return os::results_a_spec(rv, menus_room_, lang()) + menus_heading(rv.rr_heading);
            }
            return os::results_a_spec(rv, menus_room_, lang());
        }
        return os::room_a_spec(v, menus_room_, lang()) + menus_heading(v.title);
    }
    void room_ping_frame() {
        if (account_.empty() || (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) != kWaitingRoomPage) return;
        const std::uint64_t v = platform::vblank_count();
        const b3host::gaddr page = kWaitingRoomPage, base = GuestArena::kOnlineRoom.address;
        if (v >= ping_next_) {   // (the texts made again twice a second; the pointers set every frame: the page's rebuild)
            ping_next_ = v + 30;
            write_text(base, 0x20, tx(online_texts::kPingWord), true);
            const auto pings = platform::online_pings();
            for (unsigned r = 0; r < 6; ++r) {
                const std::string name = read_u16(b3host::load<std::uint32_t>(page + 0x370 + r * 0x50 + 0x48) & 0x01FFFFFFu, 32);
                std::string t;
                ping_ms_[r] = 0;
                for (const auto& [n, ms] : pings)
                    if (!name.empty() && n == name && ms) { t = std::to_string(ms) + " ms"; ping_ms_[r] = ms; }
                write_text(base + 0x20 + 0x30 * r, 0x30, t.empty() ? std::string("-") : t, true);
            }
        }
        b3host::store<std::uint32_t>(page + 0x780 + 0x48, base);
        for (unsigned r = 0; r < 6; ++r) {
            b3host::store<std::uint32_t>(page + 0x550 + r * 0x50 + 0x48, base + 0x20 + 0x30 * r);
            // longdist: a high ping in the friends' dots' colours -- amber over 150 ms, red over 250 -- else the row's own
            // text colour (its name cell's: the page's colour, set by the game's SetupTableData) [C the table's text cell:
            // its colour 4 floats at +0x20, as the name column's at +0x370]
            const b3host::gaddr cell = page + 0x550 + r * 0x50 + 0x20, ref = page + 0x370 + r * 0x50 + 0x20;
            float c[4];
            for (int k = 0; k < 4; ++k) c[k] = b3host::load<float>(ref + 4 * k);
            const float m = std::max({c[0], c[1], c[2]}) > 0.0f ? std::max({c[0], c[1], c[2]}) : 128.0f;   // (the page's scale: 1 or 128)
            if (!ping_colour_said_) {
                ping_colour_said_ = true;
                std::fprintf(stderr, "[online-ui] VBlank %llu: the room's text colour %.3g %.3g %.3g %.3g (the ping colours on that scale)\n",
                             static_cast<unsigned long long>(v), double(c[0]), double(c[1]), double(c[2]), double(c[3]));
            }
            const std::uint64_t ms = ping_ms_[r];
            // (the row under the selection bar too: the game draws that row's text brighter, the bar is an outline, and a
            // joiner's selection starts on the host's row, the one ping it sees -- the colour holds there; live 2026-12-15)
            const float* rgb = ms > 250 ? kPingRed : ms > 150 ? kPingAmber : nullptr;
            for (int k = 0; k < 3; ++k) b3host::store<float>(cell + 4 * k, rgb ? rgb[k] * m : c[k]);
            b3host::store<float>(cell + 12, c[3]);
        }
    }
    static constexpr float kPingAmber[3] = {0.94f, 0.71f, 0.16f};   // (the friends' dots' amber, 0xF0B428)
    static constexpr float kPingRed[3] = {0.86f, 0.24f, 0.24f};     // (and red, 0xDC3C3C)
    void kp_frame() {
        if (popup_ != kKeypadPopup) return;
        if (kp_chat_) { menus_chat_typed(); return; }   // [menus hook] (d) the chat keyboard: a keyboard types into it too
        if (typed_) kp_type(typed_());
        if (kp_enter_) { kp_enter_ = false; kp_done(); }
        if (kp_back_) {   // (Esc: closed, as its Back)
            kp_back_ = false;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the keypad: Esc (Back)\n", static_cast<unsigned long long>(platform::vblank_count()));
            if (panel_.close) panel_.close();
            return;
        }
        if (!kp_finding_) return;
        std::string ep, fp, name;
        const int st = b3native::platform::online_find_status(&ep, &fp, &name);
        if (st == 0) return;
        kp_finding_ = false;
        platform::OnlinePlayer found;
        const std::uint64_t v = platform::vblank_count();
        if (st == 3) {   // (item 5: more than one host answers the code: each listed, nothing joined)
            std::fprintf(stderr, "[online-ui] VBlank %llu: %s: more than one host answers the code (%s): nothing joined\n", static_cast<unsigned long long>(v),
                         kp_add_ ? "ADD BY CODE" : "JOIN WITH CODE", name.c_str());
            kp_note_ = txf(online_texts::kCodeManyHosts, name);
            return;
        }
        if ((st == 1 || st == 2) && kp_tp_) {   // twoplayer: the host found: asked (its answer in two_player_frame)
            std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: the host is %s at %s: asking\n", static_cast<unsigned long long>(v), name.c_str(),
                         b3native::online::shorten_ips(ep).c_str());
            if (b3native::platform::online_two_player_join(ep, fp, kp_tp_code_)) { kp_tp_asking_ = true; kp_note_ = tx(online_texts::kTwoPlayerAsking); }
            else kp_note_ = tx(online_texts::kHostUnreachable);
        } else if ((st == 1 || st == 2) && kp_add_ && b3native::platform::online_found_player(&found)) {   // ADD BY CODE: added
            b3native::platform::online_add_friend(found);
            if (panel_.close) panel_.close();
            show_message(txf(online_texts::kAdded, found.name.empty() ? std::string("Player") : found.name), tx(online_texts::kAddByCode));
        } else if (st == 2) {
            kp_note_ = tx(online_texts::kFriendsOnlyGame);
        } else if (st == 1) {   // its host: its game joined (the sign-in again, not drawn, to car select)
            std::fprintf(stderr, "[online-ui] VBlank %llu: JOIN WITH CODE: the host is %s at %s\n", static_cast<unsigned long long>(v), name.c_str(),
                         b3native::online::shorten_ips(ep).c_str());
            if (panel_.close) panel_.close();
            rejoin_endpoint_ = ep;
            rejoin_key_ = fp;
            auto_join_ = true;
            hub_rejoin();
        } else {
            // (seen under its key but no answer: a router or a firewall in the way, said so; nothing there: not in ONLINE)
            const bool seen = b3native::platform::online_find_probed();
            std::fprintf(stderr, "[online-ui] VBlank %llu: %s: not found%s\n", static_cast<unsigned long long>(v), kp_add_ ? "ADD BY CODE" : "JOIN WITH CODE",
                         seen ? " (seen, no answer: a router or firewall)" : "");
            kp_note_ = tx(seen ? (kp_add_ ? online_texts::kFriendUnreachable : online_texts::kHostUnreachable)
                               : (kp_add_ ? online_texts::kFriendNotFound : online_texts::kHostNotFound));
        }
    }
    // FIND GAMES' tabs on the game list (the design): ALL, NEARBY, FRIENDS on L1 / R1, Square a new search; each
    // search's games into the lobby's list (Lobby::set_listed tells the room), the page's title the tab
    int find_tab_ = 0;
    bool find_tabs_ = false, find_tab_searching_ = false;
    static unsigned find_sources(int tab) {
        namespace on = b3native::online;
        return tab == 0 ? on::PublicGame::kFromDht | on::PublicGame::kFromLan | on::PublicGame::kFromFriend
               : tab == 1 ? on::PublicGame::kFromLan : on::PublicGame::kFromFriend;
    }
    std::string find_tab_title() const {
        const online_texts::T k[3] = {online_texts::kFindAll, online_texts::kFindNearby, online_texts::kFindFriends};
        std::string s = tx(online_texts::kFindTitle) + ": " + tx(k[find_tab_]);
        s = online_screens::upper(s);
        return s;
    }
    void find_tabs_frame(b3host::gaddr page) {
        if (!find_tabs_ || page != kJoinPage || (b3host::load<std::uint32_t>(kPageState) & 0xFF) != 5) return;
        set_title(find_tab_title());
        const std::int8_t pad = b3host::load<std::int8_t>(0x004F6061u);
        const b3host::gaddr blk = 0x004F50C0u + 0x12Cu * static_cast<std::uint32_t>(pad < 0 ? 0 : pad) + 0xD48u;
        static constexpr unsigned kL1[] = {0xA4, 0xD4}, kR1[] = {0xB0, 0xE0}, kSq[] = {0x68, 0xEC, 0xF8, 0x104, 0x11C};
        auto take = [&](const auto& offs) {
            bool on = false;
            for (unsigned o : offs) on = on || b3host::load<std::uint16_t>(blk + o) != 0;
            if (on) for (unsigned o : offs) { b3host::store<std::uint16_t>(blk + o, 0); b3host::store<std::uint16_t>(blk + o + 2, 0); }
            return on;
        };
        const bool l1 = take(kL1), r1 = take(kR1), sq = take(kSq);
        if ((l1 || r1 || sq) && !find_tab_searching_ && b3native::platform::online_public_start(false, find_sources(l1 ? (find_tab_ + 2) % 3 : r1 ? (find_tab_ + 1) % 3 : find_tab_))) {
            if (l1) find_tab_ = (find_tab_ + 2) % 3;
            if (r1) find_tab_ = (find_tab_ + 1) % 3;
            find_tab_searching_ = true;
            fe_select();
            std::fprintf(stderr, "[online-ui] VBlank %llu: %s\n", static_cast<unsigned long long>(platform::vblank_count()), find_tab_title().c_str());
        }
        if (find_tab_searching_ && b3native::platform::online_public_status() != 0) {
            find_tab_searching_ = false;
            const int n = b3native::platform::online_public_list();
            std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES: %d open games in the list\n", static_cast<unsigned long long>(platform::vblank_count()), n);
        }
    }
    std::vector<platform::OnlinePlayer> pick_;   // (INVITE A FRIEND's rows)
    bool pick_next_ = false, room_prompts_ = false, find_prompts_ = false;
    // the waiting room (the design): Square Copy code, R1 the chat keyboard (Enter on a keyboard), Circle the port's
    // Options; the game's own pad block read by its Update [C CB3OnlineLobbyPage::Update 0x316E80: D_004F50C0 + pad * 0x12C
    // + 0xD48, a control each 12 bytes: pressed at +0, held at +2; found at run time: Square +0x68 (and +0xEC, +0xF8,
    // +0x104, +0x11C), R1 +0xB0 (+0xE0), Circle +0x8C (+0x98, +0x110)]
    static constexpr b3host::gaddr kRoomUpdate = 0x00316E80u, kSetPrompts = 0x0031E140u;
    // the room's list: no headset column (2026-12-13: the port has no voice chat) [C CB3OnlineLobbyPage::
    // SetupTableData 0x313B30: a 7 x 6 table of cells at +0x11C, 12 bytes each (render, size, data); column 3 the headset]
    static constexpr b3host::gaddr kRoomTable = 0x00313B30u;
    // FIND GAMES' list: TRACK in place of SERIES (the design) [C CB3OnlineJoinGamePage::BuildListOfGames 0x329330:
    // row i's cells at +0x1F0 + 0x190 i (0x50 each, the text at +0x28; cell 3 the series), its game at +0x1870 + 0x48 i
    // (+0 the track's id: ForEachNetworkGame); the header's words: SetupTable's ids at 0x004C55B0]
    static constexpr b3host::gaddr kJoinList = 0x00329330u;
    // its columns made wider for the track (a player picks by it) [C CB3OnlineJoinGamePage::SetupTable 0x327AF0: the
    // column descriptions at +0x1310, 12 bytes each, the width at +4: 11, 238, 105, 78, 70]: NAME 128, MODE 88, TRACK 205,
    // PLAYERS 70 (the same 502 in all)
    static constexpr b3host::gaddr kJoinTable = 0x00327AF0u;
    void (*join_table_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void join_table(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineUi* p = instance();
        p->join_table_(a, r);
        if (p->account_.empty() || !p->find_tabs_) return;
        const b3host::gaddr page = a.gpr[0].w[0] & 0x01FFFFFFu;
        static constexpr float kWidths[5] = {11.0f, 128.0f, 88.0f, 205.0f, 70.0f};
        for (int c = 0; c < 5; ++c) b3host::store<float>(page + 0x1310 + 12 * c + 4, kWidths[c]);
    }
    void (*join_list_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void join_list(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineUi* p = instance();
        p->join_list_(a, r);
        if (p->account_.empty() || !p->find_tabs_) return;
        const b3host::gaddr page = a.gpr[0].w[0] & 0x01FFFFFFu;
        for (unsigned i = 0; i < 8; ++i) {
            const std::uint64_t id = b3host::load<std::uint64_t>(page + 0x1870 + 0x48 * i);
            if (!id) continue;
            const int t = b3host::call_guest<int>(0x003EAB90u, id);   // FindTrack
            if (t < 0) continue;
            const std::uint32_t sid = b3host::call_guest<std::uint32_t>(0x003EAB10u, t, 0);   // GetTrackString
            const b3host::gaddr txt = b3host::call_guest<std::uint32_t>(kLookup, kStrings, sid) & 0x01FFFFFFu;
            if (txt) b3host::store<std::uint32_t>(page + 0x1F0 + 0x190 * i + 0x50 * 3 + 0x28, txt);
        }
    }
    void (*room_table_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void room_table(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineUi* p = instance();
        p->room_table_(a, r);
        if (p->account_.empty()) return;
        const b3host::gaddr page = a.gpr[0].w[0] & 0x01FFFFFFu;
        for (unsigned row = 0; row < 7; ++row) {
            const b3host::gaddr cell = page + 0x11C + (row * 6 + 3) * 12;
            b3host::store<std::uint32_t>(cell, 0);
            b3host::store<std::uint32_t>(cell + 4, 0);
        }
    }
    // phase B's acceptance (2026-12-17): every press synthesized for, or routed into, a hidden game page -- a
    // forced Confirm, the hidden ONLINE page's lead-out, the hidden room page's pad read and acted on -- logged, so the
    // count can be watched to zero (pkgcheck: WARN now, FAIL with HIDDEN_STRICT=1 once phase B lands)
    static void hidden_press(const std::string& where) {
        std::fprintf(stderr, "online guard: hidden press: %s at VBlank %llu\n", where.c_str(), static_cast<unsigned long long>(platform::vblank_count()));
    }
    // hubdirect (phase B, 2026-12-17): an event for the menu FSM, as a page's lead-out ends with it -- no lead-out: the
    // page's 0.4 s lead-out (and its FESelect: our screens play their own sounds) is not run, its end is, at once [C
    // CB3MenuPageManager::Update 0x30D7C0, the lead-out done: ReleaseCurrentMenu 0x30DD70 (the page and its components
    // released, the string buffer made again), then CB3MenuFlowFSM::ApplyEvent 0x30ED70 (D_01EA2970, the event, the pad
    // StartLeadOut kept for events below 3: D_004F6060)]. Queued: applied at the start of the page manager's next Update
    // (pages_update), never inside a page's own Update (most callers are its hooks) and before the page could take a
    // press of its own. hub_events and the states' own handlers take the event from there, as they did the lead-out's.
    static void lead_out(unsigned event) {
        OnlineUi* p = instance();
        if (p->event_pending_ && p->trace_)
            std::fprintf(stderr, "[online-ui] VBlank %llu: event %u replaces event %u not yet applied\n", static_cast<unsigned long long>(platform::vblank_count()), event, p->event_);
        p->event_ = event;
        p->event_pending_ = true;
    }
    bool event_pending_ = false;
    unsigned event_ = 0;
    static constexpr b3host::gaddr kPagesUpdate = 0x0030D7C0u, kApplyEvent = 0x0030ED70u;
    static void pages_update(const b3host::CallArgs& a, b3host::CallResult& r);
    // B3NATIVE_GLOBE_TRACE=1: the front end's globe (CB3GlobeComponent, its one instance D_01E8E7E0) at each step --
    // its prepares, its globe object's Prepare (0: block 19 not given), its Update while it has no globe, its release
    // -- with the page manager's state and current page, to find which page change releases it before its globe is made
    static constexpr b3host::gaddr kGlobeSpin = 0x003B7830u, kGlobePrep = 0x003B78D0u, kGlobeRelease = 0x003B6280u,
                                   kGlobeUpdate = 0x003B63F0u, kGlobeObjPrepare = 0x003B55A0u;
    static bool globe_trace() { static const bool on = [] { const char* e = std::getenv("B3NATIVE_GLOBE_TRACE"); return e && *e == '1'; }(); return on; }
    static void globe_say(const char* what, b3host::gaddr self, const char* extra = "") {
        const std::uint32_t g = self ? b3host::load<std::uint32_t>(self + 0x20) : 0;
        std::fprintf(stderr, "[globe] VBlank %llu: %s: component %08X globe %08X active %u; pages state %u, page %08X%s\n",
                     static_cast<unsigned long long>(platform::vblank_count()), what, self, g, self ? b3host::load<std::uint8_t>(self + 0xA) : 0u,
                     b3host::load<std::uint32_t>(kPageState) & 0xFF, b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu, extra);
    }
    void (*globe_spin_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*globe_prep_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*globe_release_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*globe_update_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*globe_obj_prepare_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    bool globe_none_said_ = false;
    static void globe_spin(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        globe_say("PrepareSpinning, before", self);
        instance()->globe_spin_(a, r);
        globe_say("PrepareSpinning, after", self);
        instance()->globe_none_said_ = false;
    }
    static void globe_prep(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        globe_say("Prepare (003B78D0), before", self);
        instance()->globe_prep_(a, r);
        globe_say("Prepare (003B78D0), after", self);
        instance()->globe_none_said_ = false;
    }
    // The globe's release (func_003B6280) with its globe not made: the game's own steps, its DestructObject of the
    // missing globe left out. Its Prepare fails while memory block 19 is not yet given back (a few VBlanks after the last
    // globe's release), and its Update makes it again each VBlank until it is (Update__17CB3GlobeComponentFf); a page
    // released in those VBlanks -- after a quick transit, its lead-out at once -- had the release destroy a null object
    // (CGt2dScene::DestructObject: RemoveLink of the link 8 bytes before it). In ONLINE only; anything else as the game's
    static bool globe_row_off() { static const bool off = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_GLOBE_ROW_OFF"); return e && *e == '1'; }(); return off; }
    static void globe_release(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        const bool none = self && b3host::load<std::uint32_t>(self + 0x20) == 0;
        if (globe_trace())
            globe_say("release, before", self, !none ? "" : globe_row_off()
                      ? " -- NO GLOBE: DestructObject of 0 next (the checks' switch: the row off). Its link, 8 bytes below guest 0, faults in the host with no foreign pointer formed: a crash report's last foreign pointer is an older one (FFFFD8F1 is the race's debris' -9999)"
                      : " -- NO GLOBE: its DestructObject left out");
        if (none && !globe_row_off() && b3native::online::in_online_section()) {
            r = b3host::CallResult{};
            b3host::store<std::uint8_t>(self + 0xA, 0);   // CB3MenuComponentBase::Release
            b3host::call_guest<void>(0x003B5420u, 0u);     // Release__16CB3Globe2dObjectFv: block 19 given back if held (its argument not read)
            const int layer = b3host::load<std::int16_t>(self + 8);
            for (std::uint32_t off = 0x30; off <= 0x50; off += 4) {   // (its other objects, as the release destroys them)
                const std::uint32_t obj = b3host::load<std::uint32_t>(self + off);
                if (!obj) continue;
                b3host::call_guest<void>(0x001D7560u, 0x01E903E0u, layer + (off == 0x30 ? 1 : 2), obj);   // CGt2dScene::DestructObject
                b3host::store<std::uint32_t>(self + off, 0u);
            }
            std::fprintf(stderr, "[online-ui] VBlank %llu: the globe released before its globe was made: its DestructObject of none left out\n",
                         static_cast<unsigned long long>(platform::vblank_count()));
        } else {
            instance()->globe_release_(a, r);
        }
        if (globe_trace()) globe_say("release, after", self);
    }
    static void globe_update(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineUi* p = instance();
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        const bool none = b3host::load<std::uint32_t>(self + 0x20) == 0;
        if (none) globe_say("Update with no globe (made again now)", self);
        p->globe_update_(a, r);
        if (none) globe_say("Update with no globe, after", self);
    }
    static void globe_obj_prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
        instance()->globe_obj_prepare_(a, r);
        const std::uint32_t ok = static_cast<std::uint32_t>(r.v0.w[0]);
        std::fprintf(stderr, "[globe] VBlank %llu: the globe object %08X's Prepare: %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                     a.gpr[0].w[0] & 0x01FFFFFFu, ok ? "made" : "FAILED (block 19 not given): its component has no globe until an Update makes it");
    }
    void (*pages_update_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    // RESULTS' wait for the host (2026-12-23): the race results page's Update [C func_003C1390, its state +0x24]. A
    // joiner's To the room takes it to state 4 (its note 1371: the host's continue awaited -- only the host's press goes
    // on); a second Cross there took that back to state 0, and a press by accident left the player waiting until the
    // page's own end. Once ready a player stays ready: the page's Cross (its pad's +0x44) withheld in state 4 alone
    // (Leave is ours: it still works). The state seen here also tells our RESULTS to say whom it waits for
    static constexpr b3host::gaddr kResultsPageUpdate = 0x003C1390u;
    // the race logic taking the host's end-of-race messages [C func_00390610(logic, from, bits): 1 the countdown, 2 go
    // on, 4 the countdown cancelled] -- a Cancel noted for countdown_frame
    static constexpr b3host::gaddr kRaceLogicMessage = 0x00390610u;
    // the pause menu's QUIT [C func_003230A0, its event 0xB: the front end with the game's own initial menu]: online,
    // this copy's leave of the race (leave_race_now): its own lobby, "not the room", the others told -- not a rematch
    static constexpr b3host::gaddr kRaceStateEvent = 0x003230A0u;
    static void race_state_event(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineUi* p = instance();
        if (a.gpr[3].w[0] == 0xBu && !p->account_.empty() && p->race_stage()) {
            r = b3host::CallResult{};
            b3host::store<std::uint8_t>(0x01EA2F0Eu, 0);
            p->leave_race_now("the pause menu's QUIT");
            return;
        }
        p->race_state_event_(a, r);
    }
    void (*race_state_event_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void race_logic_message(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineUi* p = instance();
        p->race_logic_message_(a, r);
        if ((static_cast<std::int8_t>(a.gpr[2].w[0]) & 4) && b3native::online::joining()) p->countdown_cancelled_ = true;
    }
    void (*race_logic_message_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    // a join refused by the lobby (the game full, gone, a wrong password ...): the game list page's own error box
    // [C func_0032A930(page, error), from CB3OnlineJoinGamePage::Update 0x00327F10 on the lobby's status 1: the page's
    // state +0x1B15 = 4, its boxes hidden, the box 0x01E898E8 shown with string 3250 (error -38) or GetErrorString; state
    // 4 waits for a press on it]. Under a join of ours (join_sent_: its JoinGame called -- a rematch's too) the list is
    // hidden under our display: that box was never seen and only the transit's limit ended the join. Here: the words kept,
    // the box not shown, the page held in its state 4; the join ended at join_update's next call (not inside the page's own
    // Update)
    static constexpr b3host::gaddr kJoinRefused = 0x0032A930u;
    static void join_refused(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineUi* p = instance();
        const b3host::gaddr page = a.gpr[0].w[0] & 0x01FFFFFFu;
        if (!p->join_sent_ || !b3native::online::joining() || page != kJoinPage) { p->join_refused_(a, r); return; }
        const int err = static_cast<int>(a.gpr[1].w[0]);
        const std::uint32_t id = err == -38 ? 3250u : b3host::call_guest<std::uint32_t>(0x0026CFC0u, online_create::kNet, err);   // GetErrorString
        p->join_refused_words_ = game_text(id);
        if (p->join_refused_words_.empty()) p->join_refused_words_ = p->tx(online_texts::kGuardGameGone);
        p->join_refused_pending_ = true;
        b3host::store<std::uint8_t>(page + 0x1B15, 4);
        std::fprintf(stderr, "[online-ui] VBlank %llu: the join refused by the lobby (error %d, string %u): \"%s\"\n",
                     static_cast<unsigned long long>(platform::vblank_count()), err, id, p->join_refused_words_.substr(0, 80).c_str());
    }
    void (*join_refused_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    bool join_refused_pending_ = false;
    std::string join_refused_words_;
    // (2026-12-24: the list screens' rows by identity -- online_screens::RowSlots: FIND GAMES by the host's key, FRIENDS
    //  and the HUB screen's friends by the player's key; a row's number names the entry the player saw, or nothing)
    online_screens::RowSlots find_slots_{64}, friends_slots_{160}, hub_friend_slots_{16};
    std::uint64_t hub_settled_at_ = 0;    // (the ONLINE page settled since -- a friend's card only a second after, no transit under way)
    int panel_focus_ = -1;                     // (the panel's focused row, from its "f <id>" events -- in panel_focus_popup_)
    int panel_focus_popup_ = -1;               // (FIND GAMES and FRIENDS share their rows' base: a focus counts in its own popup only)
    std::uint64_t list_moved_focus_at_ = 0;    // (when a list's change took the focused entry away: the panel moved the focus)
    // (an Enter just after the list itself moved the focus -- the player aimed at another entry: not taken)
    bool enter_after_list_moved(const char* what) const {
        if (!list_moved_focus_at_ || platform::vblank_count() > list_moved_focus_at_ + 40 || panel_focus_popup_ != popup_) return false;
        std::fprintf(stderr, "[online-ui] VBlank %llu: %s: Enter just after the list moved the highlight: not taken\n", static_cast<unsigned long long>(platform::vblank_count()), what);
        return true;
    }
    void note_list_change(const online_screens::RowSlots& r, int base) {   // (the focused entry gone with this assign)
        if (panel_focus_popup_ == popup_ && panel_focus_ >= base && r.was_freed(panel_focus_ - base)) list_moved_focus_at_ = platform::vblank_count();
    }
    static std::string player_key_of(const platform::OnlinePlayer& f) { return std::string(reinterpret_cast<const char*>(f.pub.data()), f.pub.size()); }
    int find_index_of_row(int id) const {   // (FIND GAMES: the shown game a row names, -1 none)
        const std::string key = find_slots_.key(id - kRowFindGame0);
        for (std::size_t i = 0; !key.empty() && i < find_screen_shown_.size(); ++i) if (find_screen_shown_[i].fingerprint_hex == key) return static_cast<int>(i);
        return -1;
    }
    bool join_sent_ = false;   // (our join's JoinGame called: its answer awaited -- cleared on its arrival, its end, a new transit)
    void join_reset() { join_sent_ = join_refused_pending_ = false; join_refused_words_.clear(); }
    static void results_page_update(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*results_page_update_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    std::uint32_t results_page_state_ = 0;
    std::string results_waiting_said_;   // (the host's RESULTS: the waiting names as last logged)
    b3host::gaddr results_page_ = 0;   // (the page its Update was given: its countdown line at +0x30)
    std::uint64_t results_page_seen_ = 0, results_cross_held_ = 0;
    std::uint32_t results_go_seen_ = ~0u;
    std::uint16_t results_back_last_ = 0;
    int results_back_said_ = 0;
    // (hubdirect end)
    // (2026-12-17): our screens play the game's menu sounds themselves -- the hidden old pages' are withheld
    // (polish's guard). Each panel event: a focus move, a value or a tab: FEVerticalMove; an action, OPTIONS or the extra:
    // FESelect; Back: FEBack; the keypad's own: FEKeyboardMove / FEKeyboardSel. Logged for pkgcheck (step 1's sounds)
    void ui_event_sound(const std::string& line) {
        const char c = line[0];
        const bool keypad = popup_ == kKeypadPopup;
        b3host::gaddr fn = 0;
        const char* kind = nullptr;
        if (c == 'f' || c == 'v' || c == '<' || c == '>') { fn = keypad ? 0x002854E0u : 0x002853F0u; kind = "move"; }
        else if (c == 'a' || c == 'o' || c == 's') { fn = keypad ? 0x002854A0u : 0x00285340u; kind = "select"; }
        else if (c == 'b' || c == 'k') { fn = 0x002852A0u; kind = "back"; }
        if (!fn) return;
        if (c == 'a' && popup_ == kScreenPopup) return;   // (the HUB screen's rows: their actions play FESelect themselves, fe_select)
        if (c == 'a' && popup_ == kFindScreenPopup) {   // (2026-12-24: a game that can't be joined -- FULL, FRIENDS, MODS, VERSION,
            const int id = std::atoi(line.c_str() + 2);   //  RACING -- or gone: its Enter does nothing, so no FESelect; the game has no refusal sound)
            const int at = id >= kRowFindGame0 ? find_index_of_row(id) : 0;
            if (id >= kRowFindGame0 && (at < 0 || !find_screen_shown_[static_cast<std::size_t>(at)].joinable)) {
                std::fprintf(stderr, "[online-ui] VBlank %llu: sound none (FIND GAMES (screen): a game that can't be joined)\n", static_cast<unsigned long long>(platform::vblank_count()));
                return;
            }
        }
        OnlineBoxGuard::port_call(fn, 0x01E7A800u);
        std::fprintf(stderr, "[online-ui] VBlank %llu: sound %s (%s)\n", static_cast<unsigned long long>(platform::vblank_count()), kind, popup_name(popup_));
    }
    void fe_select() {   // (FESelect from an action's own code: logged as the central ones are)
        OnlineBoxGuard::port_call(0x00285340u, 0x01E7A800u);
        std::fprintf(stderr, "[online-ui] VBlank %llu: sound select (%s)\n", static_cast<unsigned long long>(platform::vblank_count()),
                     popup_ != kNoPopup ? popup_name(popup_) : room_overlay_on_ ? "the ROOM" : "the ONLINE page");
    }
    static const char* popup_name(int which) {
        return which == kScreenPopup ? "the HUB screen" : which == kFindScreenPopup ? "FIND GAMES (screen)" : which == kFriendsScreenPopup ? "FRIENDS (screen)"
             : which == kRecordsScreenPopup ? "RECORDS (screen)" : which == kTwoPlayerPopup ? "TWO-PLAYER MODES" : which == kQuickPopup ? "QUICK OPTIONS" : which == kRoomPlayerPopup ? "a player's popup"
             : which == kMessagePopup ? "a message" : which == kConnectingPopup ? "CONNECTING" : which == kRoomPopup ? "the room's OPTIONS"
             : which == kInvitePickPopup ? "INVITE A FRIEND" : which == kKeypadPopup ? "the code keypad" : which == kCreatePopup ? "CREATE GAME" : "FRIENDS: OPTIONS";
    }
    // roominput (phase B, §9.6 items 2-4): the ROOM takes its own buttons -- native_play takes Cross, Circle, Triangle, R1
    // and Square off the game's pad report while room_takes_pad() (the pad's, the keys bound to them, the mouse's clicks on
    // the ROOM's key strip alike; the keyboard's Esc counted as Leave by the renderer) and hands each press here: the
    // hidden room page never sees them, so nothing of its is pressed [the old way: the page's pad block read and cleared
    // in room_update, its table's Cross in room_list_input]. Up / Down stay the page's table (the focused player: its row)
    enum RoomPad { kRoomCross, kRoomCircle, kRoomTriangle, kRoomR1, kRoomSquare, kRoomUp, kRoomDown, kRoomStart };
    // the ROOM's focus: a row of the page's player table (0-5, its names at +0x370 + 0x50 r + 0x48), the ROOM's own -- set
    // from the game's row once as the ROOM comes up, then moved by Up / Down over the rows with a player (no press reaches the
    // table); menus' highlight and the card read it. -1: not set yet
    int room_focus_ = -1;
    std::string room_row_name(unsigned r) const {
        return r < 6 ? read_u16(b3host::load<std::uint32_t>(kWaitingRoomPage + 0x370 + r * 0x50 + 0x48) & 0x01FFFFFFu, 32) : std::string();
    }
    int room_focus() {
        if (room_focus_ < 0)   // (the game's own row, read once: its table's +0x1390 and +4)
            room_focus_ = static_cast<int>(b3host::load<std::uint32_t>(kWaitingRoomPage + 0x1390)) + static_cast<std::int16_t>(b3host::load<std::uint16_t>(kWaitingRoomPage + 4));
        return room_focus_;
    }
    void room_focus_move(int d) {
        const int from = std::clamp(room_focus(), 0, 5);
        for (int r = from + d; r >= 0 && r < 6; r += d)
            if (!room_row_name(static_cast<unsigned>(r)).empty()) {
                room_focus_ = r;
                room_overlay_next_ = 0;   // (the screen made again now: its highlight)
                return;
            }
    }
    bool room_takes_pad() const {
        return !account_.empty() && room_overlay_on_ && popup_ == kNoPopup &&
               (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kWaitingRoomPage && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5 &&
               b3host::load<std::uint8_t>(kKeyboard + 0xA) == 0 && b3host::load<std::uint8_t>(0x01E898F2u) == 0;
    }
    void room_pad(RoomPad k) {
        const std::uint64_t v = platform::vblank_count();
        switch (k) {
        case kRoomTriangle:   // Leave (Triangle, Esc): our question (the game's leave box never drawn)
            fe_select();
            ask(tx(online_texts::kRoomLeaveAsk), kRoomLeaveAction, platform::OnlinePlayer{});
            std::fprintf(stderr, "[online-ui] VBlank %llu: the waiting room: Leave asked\n", static_cast<unsigned long long>(v));
            break;
        case kRoomCircle:   // Options (Circle, X): our room OPTIONS
            fe_select();
            open_popup(kRoomPopup);
            break;
        case kRoomSquare:
            if (platform::online_hosted_players() <= 0) {   // [menus hook] §8 stage 4: a joiner's V / Square: READY
                fe_select();
                menus_ready_ = !menus_ready_;
                b3native::platform::online_room_set_ready(menus_ready_);
                room_overlay_next_ = 0;
                std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: %s\n", static_cast<unsigned long long>(v), menus_ready_ ? "ready" : "not ready");
            } else {   // the host's Copy code
                fe_select();
                b3native::platform::online_say_in_room(my_code_text(true));
                std::fprintf(stderr, "[online-ui] VBlank %llu: the waiting room: Square: the code copied\n", static_cast<unsigned long long>(v));
            }
            break;
        case kRoomR1:   // [menus hook] (d) a pad's R1: the chat keyboard (the keyboard's T is ours: menus_room_chat)
            if (!chat_typing_) menus_chat_keypad("the ROOM");
            break;
        case kRoomUp: room_focus_move(-1); break;   // (the move sound: menus' highlight, on the focus's change)
        case kRoomDown: room_focus_move(1); break;
        case kRoomStart:   // a pad's Start: the host's Start as the keyboard's Space ([menus hook] menus_room_space); a joiner's: nothing
            if (platform::online_hosted_players() > 0) menus_room_space();
            break;
        case kRoomCross: {   // Cross (Enter) on the focused player: our player popup, not the EA menu [the player at a table
            // (half a second after the ROOM came up -- by the host's press from RESULTS, say -- a Cross is the one meant for
            //  the screen before: ignored, so a card does not open under it, MUTE on its cursor for the next press)
            if (v < room_up_at_ + 30) {
                std::fprintf(stderr, "[online-ui] VBlank %llu: the waiting room: a Cross %llu VBlanks after it came up: not taken\n", static_cast<unsigned long long>(v),
                             static_cast<unsigned long long>(v - room_up_at_));
                break;
            }
                             // row as C func_00315170 takes it: func_002366D0 0x01E32AE0, the name at +0x4B8]
            const int row = room_focus();   // (the ROOM's focus: the row menus highlights)
            const b3host::gaddr e = b3host::call_guest<std::uint32_t>(0x002366D0u, 0x01E32AE0u, row) & 0x01FFFFFFu;
            std::string name;
            for (b3host::gaddr i = 0; e && i < 16; ++i) { const char c = static_cast<char>(b3host::load<std::uint8_t>(e + 0x4B8 + i)); if (!c) break; name += c; }
            platform::OnlinePlayer who;
            if (e && !name.empty() && b3native::platform::online_room_player(name, &who)) {
                fe_select();
                room_player_ = who;
                open_popup(kRoomPlayerPopup);
                std::fprintf(stderr, "[online-ui] VBlank %llu: the waiting room: %s's popup\n", static_cast<unsigned long long>(v),
                             b3native::online::display_name(who.name, who.number).c_str());
            }   // (this player's own row, or one not known: nothing)
            break;
        }
        }
    }
    // (roominput end)
    void (*room_update_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*set_prompts_hook_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void room_update(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineUi* p = instance();
        const b3host::gaddr page = a.gpr[0].w[0] & 0x01FFFFFFu;
        (void)page;   // roominput (phase B): the ROOM's buttons are taken before the game's pad (room_pad): none reach this page
        p->room_update_(a, r);
    }
    // the waiting room's prompt bar: its own, Chat's Square prompt out, Square Copy code in [C CB3PromptsComponent::
    // Prepare 0x31ECD0: 0x2000000000 the corner's Chat, 0x20 Square (string 0x158)]
    static void set_prompts_hook(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineUi* p = instance();
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        const bool room = cur == kWaitingRoomPage, find = cur == kJoinPage && p->find_tabs_;
        if (p->account_.empty() || (!room && !find)) { p->set_prompts_hook_(a, r); return; }
        b3host::CallArgs b = a;
        std::uint64_t f = static_cast<std::uint64_t>(a.gpr[1].w[1]) << 32 | a.gpr[1].w[0];
        if (room) f = (f & ~(0x2000000000ull | 0x100u)) | 0x20u;   // (Change's d-pad out: Copy code's room)
        else f = (f & ~(0x40ull | 0x1000000000ull | 0x100u)) | 0x20u;   // (FIND GAMES: no Friends, no Change; Square Refresh)
        p->find_prompts_ = find;
        b.gpr[1].w[0] = static_cast<std::uint32_t>(f);
        b.gpr[1].w[1] = static_cast<std::uint32_t>(f >> 32);
        p->room_prompts_ = true;
        p->set_prompts_hook_(b, r);
        p->room_prompts_ = false;
    }
    std::uint32_t last_box_type_ = 0;
    static constexpr b3host::gaddr kPagesRender = 0x0030D6E0u;   // CB3MenuPageManager::Render (the page and its components)
    // (the online race's own hooks, the frame-rate cap and the remote cars' watch: online_race.h)

    // (poolfix: the selection bar's old hook -- the list's previous bar hidden each time a new one came -- is gone: those
    //  were the bars of the list made twice, left in the 2D scene; with the list released first (release_list) the old bar
    //  is freed, and a write to it would land on whatever object the pool hands out next)
    std::vector<std::pair<b3host::gaddr, float>> bars_hidden_;
    b3host::gaddr bars_page_ = 0;   // (the page they were hidden on)
    // a popup over the ONLINE page: its selection bar's alpha 0 (the page does not update it while it is up, so its
    // end-caps stayed where the selected row was) [CB3SelectionBar2dObject at the list's +0x5C; CGt2dObject alpha +0x1C];
    // back as it was when the popup closes -- only into the same list's same bar: the list released or made again in
    // between (release_list, another page) has a new bar or none, and the old one's place may be another object's
    void popup_bars(bool hide) {
        if (hide) {
            const b3host::gaddr x = b3host::load<std::uint32_t>(kVSelect + 0x5C) & 0x01FFFFFFu;
            if (!bars_hidden_.empty() || !x) return;
            bars_hidden_.push_back({x, b3host::load<float>(x + 0x1C)});
            bars_page_ = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
            b3host::store<float>(x + 0x1C, 0.0f);
        } else {
            const bool same_page = (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == bars_page_;
            const b3host::gaddr now = same_page && b3host::load<std::uint8_t>(kVSelect + 0xAu) ? b3host::load<std::uint32_t>(kVSelect + 0x5C) & 0x01FFFFFFu : 0;
            for (const auto& [x, al] : bars_hidden_)
                if (x == now) b3host::store<float>(x + 0x1C, al);
            bars_hidden_.clear();
        }
    }
    // the main menu's rows made [C the main menu state's entry 0x30E930: its rows' greyed flags 0x01E94C48.., ONLINE's
    // (0x01E94C4B) set when no network adapter was found, then the page's Prepare 0x318340]: ONLINE never greyed
    // (2026-12-13: a PC game has no adapter to miss; online itself still starts only as ONLINE is picked)
    static constexpr b3host::gaddr kMainMenuPrepare = 0x00318340u;
    void (*main_menu_prepare_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void main_menu_prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
        b3host::store<std::uint8_t>(0x01E94C4Bu, 0);
        OnlineUi* p = instance();
        if (p->tp_back_ && !p->quick_in_) {   // twoplayer: the main menu never drawn on the way back to ONLINE
            p->quick_in_start("two-player: back to ONLINE", {kHubPage}, false, true);
            std::fprintf(stderr, "[online-ui] VBlank %llu: two-player: back to ONLINE: the main menu not drawn, the display held\n",
                         static_cast<unsigned long long>(platform::vblank_count()));
        }
        p->main_menu_prepare_(a, r);
    }
    void (*pages_render_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void pages_render(const b3host::CallArgs& a, b3host::CallResult& r) {   // (the sign-in's pages: not drawn)
        OnlineUi* p = instance();
        if (p->quick_in_) { r = b3host::CallResult{}; return; }
        p->pages_render_(a, r);
    }
    // stage 4: the same for the pages the port goes through itself (LOBBY SELECT, the room menu, a rejoin's game list), up
    // to the page the player sees next (`to`: car select or the waiting room for a join, the game list for FIND GAMES, the
    // options page for CREATE GAME; none: the first page past the sign-in)
    std::vector<b3host::gaddr> quick_to_;
    static constexpr b3host::gaddr kCarSelectPage = 0x01E94EF0u, kWaitingRoomPage = 0x01E98490u, kCreateOptionsPage = 0x01E9987Cu;
    // quick win 4 (the join's speed): each transit's stages in wall time, one line at its end -- where the seconds go
    struct StageClock {
        std::chrono::steady_clock::time_point t0;
        bool on = false;
        std::string why, marks;
        void start(const char* w) { t0 = std::chrono::steady_clock::now(); on = true; why = w; marks.clear(); }
        long long ms() const { return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()); }
        void mark(const char* what) { if (on && marks.find(what) == std::string::npos) marks += std::string(marks.empty() ? "" : ", ") + what + " " + std::to_string(ms()); }
        void end(const char* where) {
            if (!on) return;
            on = false;
            std::fprintf(stderr, "[online-ui] the transit's stages (%s), wall ms: %s%s%s %lld\n", why.c_str(), marks.c_str(), marks.empty() ? "" : ", ", where, ms());
        }
    } stages_;
    bool list_asked_ = false;   // (quick win 4: this join's list asked for at once)
    void quick_in_start(const char* why, std::vector<b3host::gaddr> to = {}, bool note = true, bool hold = false) {
        join_reset();   // (a new transit: an earlier join's answer not waited for)
        if (rematch_waiting_) {   // (another transit -- an invite, a search of the player's, the own lobby: the rematch's longer search not left behind)
            std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: the search ended by another transit (%s)\n", static_cast<unsigned long long>(platform::vblank_count()), why);
            rematch_ = rematch_waiting_ = rematch_left_ = false;
            after_race_ = false;   // (the after-race steps not taken on the new transit's pages)
        }
        stages_.start(why);
        {   // (review: the messages waiting behind a popup belong to the screen being left -- all but a friend's invite, which
            //  lives 10 minutes and is asked again once the transit is over; a box's question dropped is answered No after it.
            //  What a player must be told after a transit takes another way: after_hub_message_ / after_hub_title_, the
            //  words kept for the hub -- the host's words, removed by the host, another version, the Firewall warning on
            //  the way in -- not this queue)
            for (auto& m : msgq_.take_if([](const QueuedMsg& q) { return q.action != kJoinInviteAction; }))
                if (m.done) dropped_answers_.push_back(std::move(m.done));
        }
        if (!rematch_) b3native::platform::online_room_chat_clear();   // (review: another game -- joined, or made -- starts with its own chat)
        quick_to_ = std::move(to);
        fail_shown_ = false;
        transit_by_guard_ = false;
        quick_in_ = platform::vblank_count();
        const bool want_note = note && (quick_to_.empty() || quick_to_.front() == kCarSelectPage);
        hold_ = hold;
        hold_note_ = want_note;
        hold_from_ = std::chrono::steady_clock::now();
        // (2026-12-14: no centred CONNECTING panel: the display held on the page before, and where the wait is
        // not short -- a transit to another host's game, or a local one past kHoldMs -- the small corner indicator)
        if (!hold && want_note) set_wait(tx(online_texts::kConnectingWord));
        std::fprintf(stderr, "[online-ui] VBlank %llu: ONLINE at once (%s): the sign-in's pages not drawn; the display held%s\n", static_cast<unsigned long long>(quick_in_), why,
                     hold ? ", the VBlanks unpaced" : want_note ? ", the corner indicator" : "");
    }
    void set_wait(const std::string& t) {
        if (t == wait_text_) return;
        wait_text_ = t;
        if (wait_) wait_(t);
        std::fprintf(stderr, "[online-ui] VBlank %llu: the corner indicator %s%s\n", static_cast<unsigned long long>(platform::vblank_count()),
                     t.empty() ? "hidden" : "shown: ", t.c_str());
    }
    std::string wait_text_;
    void (*wait_)(const std::string&) = nullptr;
public:
    // native_play: every transit holds the display on the page before, the pad neutral (none while a port popup is up
    // over it: CREATE GAME's); fast(): a transit on this copy alone, within kHoldMs: its VBlanks unpaced and muted
    // §9 phase A: the display held whenever an old online page is current and no screen of ours is up -- never a game page
    // shown, never a blank frame (the last frame of ours, the corner indicator over it)
    // menus' RESULTS (after an online race, over the race's own results pages 0x01E95950 / 0x01E95858): up -- those pages are
    // old pages too (their 2D withheld, the guard's draw check there), and RESULTS is a screen of ours (nothing held)
    static std::function<bool()>& results_up() { static std::function<bool()> f; return f; }
    static bool results_on() { return results_up() && results_up()(); }
    bool holding() const { return (quick_in_ != 0 && popup_ == kNoPopup) || (old_page_ && popup_ == kNoPopup && !room_overlay_on_ && !results_on()); }
    bool old_page_ = false, old_page_said_ = false, gap_wait_ = false;
    // the Crash modes' score page after a round [C CB3OnlineEndOfRaceState 0x3F7750 / 0x3F68E0, the page 0x01E95968 -- the
    // offline Crash modes' own]: the game's page, drawn and taking the pad. Team Crush moves on only by the host's Cross
    // there (its logic 0x38E6F0, state 10: the second results page's continue, +0x4A), Party Crash after the game's own
    // 60 s / 120 s; held as an old page, no press reached it and each round sat about two minutes behind CONNECTING...
    static constexpr b3host::gaddr kStageNow = 0x0051BA88u, kCrashResultsPage = 0x01E95968u;
    static constexpr b3host::gaddr kTeamCrush = 0x0051B714u, kDoubleImpact = 0x0051B788u, kPartyCrash = 0x0051B7FCu;   // (RequestOnlineGameMode 0x30BB70: modes 2, 3, 4)
    static b3host::gaddr online_mode_logic() {
        const b3host::gaddr st = b3host::load<std::uint32_t>(kStageNow) & 0x01FFFFFFu;
        return st ? b3host::load<std::uint32_t>(st + 0x1B4) & 0x01FFFFFFu : 0;
    }
    static bool crash_mode_now() {
        const b3host::gaddr m = online_mode_logic();
        return m == kTeamCrush || m == kDoubleImpact || m == kPartyCrash;
    }
    static bool crash_results_page(b3host::gaddr cur) {
        if (cur != kCrashResultsPage || !b3native::online::in_online_section()) return false;
        const b3host::gaddr m = online_mode_logic();
        return m == kTeamCrush || m == kDoubleImpact || m == kPartyCrash;
    }
    // the stage trace (mods' gameplay-mods mark, 2026-12-22): the current stage record through an online race and its
    // results (one line a change), and whether the post-race setup [C func_0042F0F0] runs after it and lets the race count
    // for the profile (its +0x6D: func_00136F30's answer -- the profile's takedowns and records written)
    static constexpr b3host::gaddr kPostRace = 0x0042F0F0u;
    void (*post_race_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void post_race(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineUi* p = instance();
        p->post_race_(a, r);
        if (!b3native::online::in_online_section()) return;
        p->post_race_at_ = platform::vblank_count();   // (RESULTS' lead-out may go now)
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        std::fprintf(stderr, "[online-ui] VBlank %llu: the post-race setup ran after an online race: the stage %08X, counts for the profile %u\n",
                     static_cast<unsigned long long>(platform::vblank_count()), static_cast<unsigned>(b3host::load<std::uint32_t>(kStageNow)),
                     self ? static_cast<unsigned>(b3host::load<std::uint8_t>(self + 0x6D)) : 0u);
    }
    std::uint32_t stage_seen_ = 0;
    // the network's host id and this player's id [C GtNetworkPlayerManager +0x80 / +0x78; func_0026FAA0 moves the host],
    // one line a change
    std::uint64_t host_ids_seen_ = ~0ull;
    void host_ids_frame() {
        if (!b3native::online::in_online_section()) { host_ids_seen_ = ~0ull; return; }
        const std::uint64_t ids = std::uint64_t{b3host::load<std::uint32_t>(0x01E32AE0u + 0x80)} << 32 | b3host::load<std::uint32_t>(0x01E32AE0u + 0x78);
        if (ids == host_ids_seen_) return;
        host_ids_seen_ = ids;
        std::fprintf(stderr, "[online-ui] VBlank %llu: the network's host id %d, this player's id %d\n", static_cast<unsigned long long>(platform::vblank_count()),
                     static_cast<int>(ids >> 32), static_cast<int>(ids & 0xFFFFFFFFu));
    }
    // a load in an online game: the host migration's grace held [C +0x329A8, as PrepareForGameStart 0x26DF70
    // does at the game's start: func_0026FAA0 then waits 500 / 600 of its clock for the host's next message]. Its clock
    // (D_004E2A14) runs on while a load holds the game thread and no host message can be read -- fast loading's unpaced
    // VBlanks the more so -- so a joiner in a load (each Team Crush round's second one: 272 VBlanks, 0.3 s
    // wall) found the host silent past the 60 / 72 it allows and made itself the host: the host's own copy then took that
    // claim, and its score page never offered the host's continue
    bool was_loading_ = false, grace_held_ = false, results_grace_ = false;
    void load_end_frame(b3host::gaddr cur) {
        const bool loading = cur == 0x01E9583Cu;
        const bool online = b3native::online::in_online_section() && b3host::load<std::uint32_t>(0x01E32AE0u + 0x28) > 0;
        // (held each VBlank from a load's start until the race runs: fast loading runs the clock many times faster than
        //  the host's messages come -- 136 of it in 0.25 s wall -- and a host whose PC loads slower is still loading, not
        //  sending, after this copy is done. A host really gone: the race's start wait gives up -- 10 / 45 / 60 s, the
        //  game's -- the race runs, and the grace's 500 / 600 of the clock run out after it)
        if (!online) grace_held_ = false;
        else if (loading && !grace_held_) {
            grace_held_ = true;
            post_race_at_ = 0;   // (a race's post-race setup counts for its own RESULTS only: a Crash round has none to close)
            lead_out_pending_ = nullptr;   // (nor a lead-out asked before, never carried into the next race's results)
            std::fprintf(stderr, "[online-ui] VBlank %llu: a load began: the host migration's grace held until the race runs\n", static_cast<unsigned long long>(platform::vblank_count()));
        } else if (grace_held_ && !loading && platform::online_racing()) {
            grace_held_ = false;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the race runs: the host migration's grace no longer held\n", static_cast<unsigned long long>(platform::vblank_count()));
        } else if (grace_held_ && !loading && (b3host::load<std::uint32_t>(kStageNow) & 0x01FFFFFFu) == 0x0051A6A8u) {
            grace_held_ = false;   // (a load no race follows: the way back to the front end -- RESULTS, the rematch's room)
            std::fprintf(stderr, "[online-ui] VBlank %llu: back in the front end: the host migration's grace no longer held\n", static_cast<unsigned long long>(platform::vblank_count()));
        }
        // (2026-12-23: also while a joiner's race results pages are up -- the host's press there takes his copy on first,
        //  out of the race session; the joiner, still on RESULTS, heard no host and the game's own migration made it
        //  host. The race is over there: a host really gone is our link's to notice, in 10 s)
        const bool results_page = race_results_page(cur);
        if (online && b3native::online::joining() && results_page && !results_grace_) {
            results_grace_ = true;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the race results: the host migration's grace held\n", static_cast<unsigned long long>(platform::vblank_count()));
        } else if (results_grace_ && !(online && results_page)) {
            results_grace_ = false;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the race results left: the host migration's grace no longer held\n", static_cast<unsigned long long>(platform::vblank_count()));
        }
        if (grace_held_ || results_grace_ || (online && was_loading_ && !loading)) b3host::store<std::uint8_t>(0x01E32AE0u + 0x329A8u, 1);
        was_loading_ = loading;
    }
    void stage_frame() {
        host_ids_frame();
        if (!b3native::online::in_online_section()) { stage_seen_ = 0; return; }
        const std::uint32_t st = b3host::load<std::uint32_t>(kStageNow);
        if (st == stage_seen_) return;
        stage_seen_ = st;
        const b3host::gaddr s = st & 0x01FFFFFFu;
        std::fprintf(stderr, "[online-ui] VBlank %llu: the current stage record %08X (its mode logic %08X)%s\n", static_cast<unsigned long long>(platform::vblank_count()), st,
                     s ? static_cast<unsigned>(b3host::load<std::uint32_t>(s + 0x1B4)) : 0u, platform::online_racing() ? ", racing" : "");
    }
    std::uint32_t crash_round_seen_ = 0xFFFFFFFFu;
    bool crash_page_said_ = false;
    std::uint64_t crash_page_flags_seen_ = ~0ull;
    void crash_round_frame(b3host::gaddr cur) {   // (one line a change: the round's state, the page's continue, the others' replies)
        if (crash_results_page(cur) && !crash_page_said_) {
            crash_page_said_ = true;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the Crash score page: the game's own, drawn, the pad reaching it (mode logic %08X)\n",
                         static_cast<unsigned long long>(platform::vblank_count()), static_cast<unsigned>(online_mode_logic()));
            b3native::test_events::fire("crash-score");   // (checks: B3NATIVE_KEYS_ON)
        } else if (!crash_results_page(cur) && crash_page_said_) {
            crash_page_said_ = false;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the Crash score page left\n", static_cast<unsigned long long>(platform::vblank_count()));
        }
        if (crash_results_page(cur) && b3native::online::in_online_section()) {   // (the page's buttons: its flags +0x30, Triangle +0x49, Cross +0x4A; everyone done [C func_0026C8C0])
            const std::uint64_t f = b3host::load<std::uint32_t>(cur + 0x30);
            const std::uint32_t done = b3host::call_guest<int>(0x0026C8C0u, 0x01E32AE0u) != 0;
            // (the end-of-race state's stage, +0x10 [C CB3OnlineEndOfRaceState 0x3F7750, the game FSM's current state
            //  0x01EA2974]: 0 the page's own, 1 pressed -- waiting for the others, or the last round)
            const b3host::gaddr eor = b3host::load<std::uint32_t>(0x01EA2974u) & 0x01FFFFFFu;
            const std::uint32_t stage = eor ? b3host::load<std::uint32_t>(eor + 0x10) : 0xFFu;
            const std::uint64_t seen = (f << 8 | std::uint64_t{b3host::load<std::uint8_t>(cur + 0x49)} << 2 | std::uint64_t{b3host::load<std::uint8_t>(cur + 0x4A)} << 1 | done) ^ (std::uint64_t{stage & 0xFF} << 48);
            if (seen != crash_page_flags_seen_)
                std::fprintf(stderr, "[online-ui] VBlank %llu: the Crash score page: flags %08llX, Triangle %u, Cross %u, everyone done %u, its state %u, the end-of-race stage %u\n",
                             static_cast<unsigned long long>(platform::vblank_count()), static_cast<unsigned long long>(f), b3host::load<std::uint8_t>(cur + 0x49),
                             b3host::load<std::uint8_t>(cur + 0x4A), done, b3host::load<std::uint32_t>(cur + 0x38), stage);
            crash_page_flags_seen_ = seen;
        }
        const b3host::gaddr m = online_mode_logic();
        if (m != kTeamCrush || !b3native::online::in_online_section()) {
            if (crash_round_seen_ != 0xFFFFFFFFu) platform::online_records_team_crush_frame(0, 0);   // (onlrecords: the rounds left)
            crash_round_seen_ = 0xFFFFFFFFu;
            return;
        }
        const std::uint32_t now = b3host::load<std::uint32_t>(m + 0x60) | (std::uint32_t{b3host::load<std::uint8_t>(m + 0x4A)} << 16) |
                                  (std::uint32_t{b3host::load<std::uint8_t>(m + 0x70)} << 24);
        platform::online_records_team_crush_frame(m, now & 0xFFFFu);   // (onlrecords: its game in RECORDS, the total settled at each score page)
        if (now != crash_round_seen_) {
            crash_round_seen_ = now;
            std::fprintf(stderr, "[online-ui] VBlank %llu: Team Crush: its state %u, the score page's continue %u, the round's end message %u (the stage %08X)\n",
                         static_cast<unsigned long long>(platform::vblank_count()), now & 0xFFFFu, (now >> 16) & 0xFFu, now >> 24,
                         static_cast<unsigned>(b3host::load<std::uint32_t>(kStageNow)));
        }
    }
    // the host's "leave although not all have finished" countdown on a joiner (2026-12-23): the host's YES starts 20 s
    // [C func_003905B0: message type 20, code 1 -> the race logic's +0x5C on every copy: the race's own banner "exiting
    // to lobby in n seconds"]; at its end the host's go-on [func_00390550, code 2 -> +0x5D] ends everyone's race. A host
    // gone in it, or saying "no new game", sends no go-on: the banner stopped and the joiner drove on alone. Her copy
    // keeps the countdown's start; with the host gone or making no new game, at its end it sets its own go-on -- her race
    // ends and counts as the original's countdown run out; her after-race path then takes her to the hub with the host's
    // words. On RESULTS already: RESULTS' own lead-out does it. A cancel (code 4, the host still there): nothing
    std::uint64_t countdown_from_ = 0;
    bool countdown_cancelled_ = false;   // (a code 4 taken by the race logic: race_logic_message)
    bool countdown_host_went_ = false, countdown_done_ = false;
    void countdown_frame(b3host::gaddr cur) {
        const b3host::gaddr st = b3host::load<std::uint32_t>(kStageNow) & 0x01FFFFFFu;
        const bool racing = b3native::online::joining() && race_stage() && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) != 0x01E9583Cu;   // (in the race, paused too)
        if (!racing) { countdown_from_ = 0; countdown_cancelled_ = countdown_host_went_ = countdown_done_ = false; return; }   // (this race's only)
        const b3host::gaddr logic = b3host::load<std::uint32_t>(st + 0x1B4) & 0x01FFFFFFu;
        if (!logic) return;
        const bool on = b3host::load<std::uint8_t>(logic + 0x5C) != 0;
        const std::uint64_t v = platform::vblank_count();
        const bool host_went = b3native::platform::online_host_done() || b3native::platform::online_host_gone();
        if (on && !countdown_from_) {
            countdown_from_ = v;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the host's countdown: its banner up here\n", static_cast<unsigned long long>(v));
        }
        if (!countdown_from_ || countdown_done_) return;
        // (the host's Cancel is its own message, code 4 [only the countdown pages send it: func_003C0D90, func_003C4C70],
        //  seen where the race logic takes it -- a banner that goes down without one (the host left, its copy killed, the
        //  race's own host change) is no Cancel)
        if (countdown_cancelled_) {
            countdown_cancelled_ = false;
            countdown_from_ = 0;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the host's countdown: cancelled by the host (its code 4)\n", static_cast<unsigned long long>(v));
            return;
        }
        if (host_went && !countdown_host_went_) {
            countdown_host_went_ = true;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the host's countdown: the host has gone or makes no new game: its end here\n", static_cast<unsigned long long>(v));
        }
        if (!countdown_host_went_ || v < countdown_from_ + 1200) return;   // (20 s)
        countdown_done_ = true;
        if (race_results_page(cur)) {   // (her RESULTS: its own lead-out takes her on)
            std::fprintf(stderr, "[online-ui] VBlank %llu: the host's countdown: its time up on RESULTS (RESULTS' own way on)\n", static_cast<unsigned long long>(v));
            return;
        }
        b3host::store<std::uint8_t>(logic + 0x5D, 1);   // (the host's go-on, as the original's countdown run out)
        std::fprintf(stderr, "[online-ui] VBlank %llu: the host's countdown: its time up: the race's go-on set here\n", static_cast<unsigned long long>(v));
    }
    void old_page_frame() {
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        crash_round_frame(cur);
        load_end_frame(cur);
        platform::online_set_race_stage(race_stage() && cur != 0x01E9583Cu);   // (invites wait, friends see "racing": the race's stage, not only driving)
        stage_frame();
        countdown_frame(cur);
        // (2026-12-23: not while the stage is a race's -- its intro, pause and results pages are the race's own, drawn and
        //  taking the pad; online_racing() alone went false there: a frozen picture, CONNECTING..., no button)
        const bool old = (b3native::online::in_online_section() && !platform::online_racing() && !race_stage() && cur != 0 && cur != kCarSelectPage &&
                          cur != 0x01E9583Cu /* the loading screen (fast_load.h kLoadingScreenPage) */ && !crash_results_page(cur)) ||
                         (results_on() && cur != 0);   // (the race's results pages under RESULTS)
        if (old != old_page_) {
            old_page_ = old;
            if (panel_.old_page) panel_.old_page(old ? 1 : 0);
            if (!old_page_said_ || !old || crash_mode_now()) {   // (in a Crash mode every held page said, with its address)
                old_page_said_ = true;
                std::fprintf(stderr, "[online-ui] VBlank %llu: §9 guard: %s (the page %08X)\n", static_cast<unsigned long long>(platform::vblank_count()),
                             old ? "an old online page current: its 2D withheld, a screen of ours or the held frame" : "no old online page",
                             static_cast<unsigned>(cur));
            }
        }
        // (a gap -- an old page, none of ours up, no transit of ours: held, with the corner indicator)
        const bool gap = old_page_ && popup_ == kNoPopup && !room_overlay_on_ && !results_on() && quick_in_ == 0;
        if (gap && !gap_wait_) { gap_wait_ = true; set_wait(tx(online_texts::kConnectingWord)); }
        else if (!gap && gap_wait_) { gap_wait_ = false; if (quick_in_ == 0) set_wait(""); }
    }
    bool fast() const { return hold_ && holding(); }
    void set_wait_fn(void (*fn)(const std::string&)) { wait_ = fn; }
    // native_play: an online race is being driven (the post-race transit starts only after one)
    void note_race() {
        raced_ = true;   // (the role: race_joiner_, latched at the launch -- nothing on RESULTS changes it)
        after_race_to_room_ = true;   // (each race's RESULTS chooses afresh: an earlier Leave whose after-race path never ran stays there)
        std::vector<platform::OnlineRaceCar> cars;   // (onlrecords: the mode, the players and their teams, for RECORDS at the report)
        if (platform::OnlineStandings st; platform::online_standings(&st))
            for (const auto& c : st.players)
                if (!c.me && c.car && !c.name.empty()) cars.push_back({c.name, b3host::load<std::uint8_t>(c.car + 0x1160u)});   // [C the car's team: func_0038F830]
        platform::online_records_note_race(cars);
    }
    bool race_joiner_ = false;
    // perf (for menus' RESULTS): what leaving the race's results leads to -- true: the rematch room (the host's game made
    // again, the joiner's join), the default; false: back to the hub (the lobby pages' own Back after the awards). Set
    // before or while the results are left; reset to true at each race's after-race path
    void after_race_choice(bool to_room) { after_race_to_room_ = to_room; }
    // leaving a room: the ONLINE page at once, the lobby's pages (LEAVING THE GAME..., the room menu, Leaving Lobby, LOBBY
    // SELECT) not drawn and not waited on -- each page's own Back, as CREATE GAME's Back does (create_back_)
    void leave_room(const char* why) {
        if (quick_in_ || account_.empty() || !b3native::online::in_online_section()) return;
        b3native::platform::online_room_chat_clear();   // (the ROOM's chat: this room's only)
        rematch_ = rematch_car_ = false;   // (onlscreens W21 / W25: the next game made from the hub is not a rematch)
        msgq_.drop_if([](const QueuedMsg& m) { return room_own_action(m.action); });   // (onlscreens W5 / W6: this ROOM's own no longer apply)
        auto_step_ = 0;
        auto_create_ = false;
        auto_join_ = false;
        create_back_ = true;
        create_back_page_ = 0;
        leaving_room_ = true;
        std::fprintf(stderr, "online guard: mark leave %s at VBlank %llu\n", b3native::online::joining() ? "joiner" : "host",   // (polish's guard_strict window)
                     static_cast<unsigned long long>(platform::vblank_count()));
        own_lobby_next_ = b3native::online::joining();   // (test 6's regression: a joiner's lobby is the host's -- its own again on the hub)
        quick_in_start(why, {kHubPage}, true, !b3native::online::joining());
    }
    // test 6's regression (2026-12-16): a joiner that left the host's room stayed routed to the host's lobby (the join's
    // B3NATIVE_ONLINE_JOIN was cleared only out of ONLINE or when the host went): its next game, hosted, had no lobby of
    // its own and its joiners' sign-in was never answered. On the hub after such a leave: signed out of the host's lobby
    // and in again to this copy's own, as a rejoin does (held, the hub its end)
    bool own_lobby_next_ = false, own_lobby_ = false;
    bool link_fail_said_ = false;   // (this ONLINE's "no port": said once; again at the next ONLINE)
    bool safety_net_menu_ = false;   // (the safety net's main-menu way under way: its last stop, not given up again)
    bool safety_net_hub_ = false;   // (the safety net's own-hub way under way: given up again, the main menu)
    int safety_nets_ = 0;
    void own_lobby_again() {
        own_lobby_next_ = false;
        own_lobby_ = true;
        rejoin_endpoint_.clear();
        if (popup_ == kMessagePopup && after_hub_message_.empty() && !box_text_.empty()) {   // (a message up -- the host's words: shown again on the own hub)
            after_hub_message_ = box_text_;
            after_hub_title_ = msg_title_;
        }
        close_msg();
        profile_box_ = false;
        box_text_.clear();
        b3host::store<std::uint8_t>(0x01E6549Au, 0);
        b3host::call_guest<void>(0x0026CA00u, 0x01E32AE0u);
        b3host::store<std::uint8_t>(0x01EA2F0Cu, 0);
        b3host::store<std::uint8_t>(0x01EA2F0Eu, 0);
        rejoin_now_ = true;
        b3host::call_guest<void>(0x0030D500u, 0x01E90240u, 3, 0);
        std::fprintf(stderr, "[online-ui] VBlank %llu: the host's room left: this player's own lobby again\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
private:
    // after a race (2026-12-14): the game signs in again (CONNECTING, ACCESSING NETWORK, the account, the persona),
    // shows UPDATE RANKINGS (its `rank` answered here), LOBBY SELECT, then the race's awards (BURNOUT POINTS, TAKEDOWN
    // BREAKDOWN, CRASH $, unlocks) and its lobby: none of it drawn -- the display held from the loading screen's frame,
    // the host's VBlanks unpaced (its lobby is its own), a joiner's corner indicator at once. At the awards' first page,
    // the ONLINE page (the scene set as join_action does). Any sign-in page taking the screen outside a transit of ours
    // starts it.
    static constexpr b3host::gaddr kRankingsPage = 0x01EA07D0u;
    static constexpr b3host::gaddr kAwardPages[] = {0x01E98414u, 0x01E98418u, 0x01E98404u};   // BURNOUT POINTS (and its kin), an award, a car
    bool raced_ = false, room_was_ = false, leaving_room_ = false;
    // online redesign phase 2: the HUB screen (kScreenPopup) -- its pending choice, the VBlank before which it is not opened
    // again
    static constexpr int kScreenNextNone = -1, kScreenNextOptions = -2, kScreenNextBack = -3, kScreenNextFriend = -4, kScreenNextRejoin = -5;
    platform::OnlinePlayer screen_friend_;
    int screen_next_ = kScreenNextNone, screen_pending_ = kScreenNextNone;
    static constexpr int kScreenRowProfile = 6;
    static constexpr int kScreenRowTwoPlayer = 7;   // twoplayer: TWO-PLAYER MODES, below RECORDS
    int hub_focus_ = 0;   // (the hub's row last chosen: focused when the hub opens again; 0 the first)   // (the hub's MY PROFILE row: kRowScreen0 + 6, after the game page's six)
    bool screen_base_ = false;   // (the HUB screen drawn dimmed under the popup now open)
    bool screen_invite_ = false;   // (a friend's invite taken while the HUB screen was up: asked once it has closed)
    platform::OnlinePlayer screen_invite_from_;
    std::string screen_invite_ep_;
    std::vector<platform::OnlinePlayer> screen_friends_;   // (the HUB screen's friend rows)
    std::uint64_t screen_pending_until_ = 0;   // (hubdirect: screen_confirm_, the forced Cross, gone)
    std::uint64_t screen_wait_ = 0;
    bool release_no_globe_done_ = false;   // (checks: B3NATIVE_ONLINE_TEST_RELEASE_NO_GLOBE, once)
    std::uint64_t gap_since_ = 0;   // (the gap's CONNECTING held since: its 10 s line)
    bool screen_closed_over_hub_ = false;   // (one of our screens over the ONLINE page just closed: a list left under it put back)
    bool gap_said_ = false;
    static bool screens_on() { static const bool on = [] { const char* e = std::getenv("B3NATIVE_ONLINE_SCREENS"); return !(e && *e == '0'); }(); return on; }
    void screen_frame() {   // the HUB screen open on the ONLINE page's main rows with nothing else over it
        if (!screens_on()) return;
        const std::uint64_t v = platform::vblank_count();
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        const bool ready = (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5;
        // (checks, --strict: B3NATIVE_ONLINE_TEST_RELEASE_NO_GLOBE=1 -- once, the ONLINE page taking input with its globe
        //  not made yet: released as the HUB screen's Back releases it, the main menu next -- the globe's release then
        //  meets a missing globe for certain)
        static const bool release_no_globe = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_RELEASE_NO_GLOBE"); return e && *e == '1'; }();
        if (release_no_globe && !release_no_globe_done_ && cur == kHubPage && ready && b3host::load<std::uint8_t>(0x01E8E7E0u + 0xA) &&
            b3host::load<std::uint32_t>(0x01E8E7E0u + 0x20) == 0) {
            release_no_globe_done_ = true;
            std::fprintf(stderr, "[online-ui] VBlank %llu: TEST: the ONLINE page released with its globe not made yet\n", static_cast<unsigned long long>(v));
            quick_in_start("back to the main menu", {0x01E94C40u}, false, true);
            online_create::release_current_page("a check: its globe not made yet");
            set_scene(kMainMenuId);
            return;
        }
        if (screen_pending_ != kScreenNextNone) {   // the choice made on the page itself, again every few VBlanks while the page is still
            // up (its rows made again first); taken once anything moves on (another page, a popup, a transit, a list)
            if (cur != kHubPage || v > screen_pending_until_ || popup_ != kNoPopup || quick_in_ || hub_mode_ != kMain) { screen_pending_ = kScreenNextNone; return; }
            if (ready && v % 6 == 0) {
                if (screen_pending_ == kScreenNextBack) {   // (the main menu, as a refused sign-in goes back: its way not drawn --
                    // the game's Back is not read through the hooked call; ReleaseCurrentMenu, the main menu's scene)
                    screen_pending_ = kScreenNextNone;
                    quick_in_start("back to the main menu", {0x01E94C40u}, false, true);
                    online_create::release_current_page("back to the main menu");
                    set_scene(kMainMenuId);
                }
                else if (screen_pending_ == kCreateGame) {
                    // createpopup: CREATE GAME's popup over this (dimmed) page at once -- no lead-out; the lobby's pages only
                    // once its CREATE is chosen (create_go)
                    b3host::store<std::uint16_t>(kHubSelected, static_cast<std::uint16_t>(screen_pending_));
                    screen_pending_ = kScreenNextNone;
                    create_open_hub();
                } else if (b3host::load<std::uint32_t>(kHubPage + 0x38) == 1 && !profile_box_) {
                    // hubdirect (phase B): the port's own rows -- QUICK MATCH, FIND GAMES, JOIN WITH CODE, FRIENDS, RECORDS --
                    // what hub_update's Cross does for each, called (no Cross forced into the hidden page); the page's row
                    // kept as the choice (its cursor, read back when the page is up again)
                    b3host::store<std::uint16_t>(kHubSelected, static_cast<std::uint16_t>(screen_pending_));
                    const unsigned row = static_cast<unsigned>(screen_pending_);
                    screen_pending_ = kScreenNextNone;
                    if (!hub_choose(row)) lead_out(1);   // (a row of the game's: its event 1, as its Cross leads out)
                }
            }
            return;
        }
        {   // (a held page with none of ours over it -- the gap's CONNECTING -- for 10 s: why the HUB screen is not opened,
            //  said once, each condition it waits on)
            if (gap_wait_ && !gap_since_) gap_since_ = v;
            if (!gap_wait_) { gap_since_ = 0; gap_said_ = false; }
            if (gap_since_ && v - gap_since_ >= 600 && !gap_said_) {
                gap_said_ = true;
                std::fprintf(stderr, "[online-ui] VBlank %llu: held 600 VBlanks with no screen of ours: the HUB screen waits on -- popup %d, transit %d, "
                                     "no account %d, the hub's list %d (main %d), the profile box %d, wait %lld, page %08X (the ONLINE page %d), state %u, a box of the game's %u\n",
                             static_cast<unsigned long long>(v), static_cast<int>(popup_), quick_in_ ? 1 : 0, account_.empty() ? 1 : 0, static_cast<int>(hub_mode_),
                             static_cast<int>(kMain), profile_box_ ? 1 : 0, static_cast<long long>(screen_wait_) - static_cast<long long>(v), static_cast<unsigned>(cur),
                             cur == kHubPage ? 1 : 0, static_cast<unsigned>(b3host::load<std::uint32_t>(kPageState) & 0xFF), static_cast<unsigned>(b3host::load<std::uint8_t>(0x01E898F2u)));
                // (the safety net: when the page's list is all that keeps the HUB away -- nothing of ours up, no transit, the
                //  page ready, no box of the game's -- the hub's own rows back, the HUB opened next)
                if (popup_ == kNoPopup && !quick_in_ && !account_.empty() && !profile_box_ && cur == kHubPage && ready &&
                    b3host::load<std::uint8_t>(0x01E898F2u) == 0 && hub_mode_ != kMain) {
                    std::fprintf(stderr, "[online-ui] VBlank %llu: the safety net: the ONLINE page's list %d held the HUB screen away: the hub's own rows back\n",
                                 static_cast<unsigned long long>(v), static_cast<int>(hub_mode_));
                    show_list(kMain);
                }
            }
        }
        // (one of our screens over the ONLINE page closed, nothing else of ours up: a list the page was left on under it --
        //  FRIENDS' No set it -- put back to the hub's own rows, or the HUB screen never opens again)
        if (popup_ != kNoPopup) screen_closed_over_hub_ = false;
        else if (screen_closed_over_hub_ && !quick_in_ && cur == kHubPage && ready && !profile_box_ && hub_mode_ != kMain && after_hub_message_.empty()) {
            screen_closed_over_hub_ = false;
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ONLINE page's list %d left behind under a closed screen: the hub's own rows back\n",
                         static_cast<unsigned long long>(v), static_cast<int>(hub_mode_));
            show_list(kMain);
        } else if (popup_ == kNoPopup && !quick_in_ && cur == kHubPage) screen_closed_over_hub_ = false;
        if (popup_ != kNoPopup || quick_in_ || account_.empty() || hub_mode_ != kMain || profile_box_) return;
        if (v < screen_wait_) return;
        if (cur != kHubPage || !ready) return;
        if (b3host::load<std::uint8_t>(0x01E898F2u) != 0) return;   // (a box of the game's up)
        if (!firewall_said_) {   // (test 6: the firewall blocking this program here -- said once a run, over the hub)
            // (onlscreens W8: said before the HUB opens -- queued behind it, it was lost when a row closed the HUB, or came
            //  with another question's buttons; said only once it is on screen; the HUB opens after its OK)
            const std::string fw = firewall_text();
            if (!fw.empty()) {
                box_action_ = kNoAction;
                if (msg_popup(fw, false, tx(online_texts::kOnlineTitle))) {
                    firewall_said_ = true;
                    std::fprintf(stderr, "[online-ui] VBlank %llu: the Windows Firewall blocks this program on this network: said\n", static_cast<unsigned long long>(v));
                    return;
                }
            }
        }
        open_popup(kScreenPopup);
        std::fprintf(stderr, "online guard: mark hub at VBlank %llu\n", static_cast<unsigned long long>(v));   // (polish's guard_strict: our hub up)
    }   // (an online race since the last post-race transit; the waiting room the last VBlank)
    bool after_race_to_room_ = true, race_to_room_ = true;   // (after_race_choice; latched for this after-race path)
    bool after_race_joiner_ = false, after_race_host_gone_ = false;   // (the after-race path's role, latched; its host gone or no new game)
    bool after_race_ = false, awards_led_ = false, awards_done_ = false, create_after_ = false, rematch_ = false, rematch_car_ = false;
    std::uint64_t create_after_hub_ = 0, create_after_wait_ = 0;
    std::uint64_t rematch_from_ = 0;
    bool car_page_was_ = false, have_last_car_ = false, have_last_q_ = false;
    static constexpr int kQCount = 7;
    std::uint32_t last_car_[5] = {}, last_q_[kQCount] = {};
    // car select: the car (a 64-bit id: +0x8 and +0xC [C func_00318A80: ps2_long field_8]), its list entry, the paint. Kept
    // as 32-bit words the id lost its high word at the rematch: the next race's cars had ids no picture is named after
    // (func_00371670 found none and the game crashed at the host's Start)
    static constexpr b3host::gaddr kCarFields[5] = {0x8u, 0xCu, 0x28u, 0x20u, 0x24u};
    // car select's list (D_01E8EC30) [C func_00318A80, its Cross: func_0042B700(list, i) the i-th car's id (0 past the end),
    // func_0042B5F0 its list entry, func_0042B6A0 whether the player may drive it, func_0042BC70 the selected index,
    // func_0042BC80 / func_0042DF40(id, 0) the paint]
    static constexpr b3host::gaddr kCarList = 0x01E8EC30u;
    static int car_index(std::uint64_t id) {   // (this car's index in the list, -1: not offered)
        for (int i = 0; i < 512; ++i) {
            const std::uint64_t c = b3host::call_guest<std::uint64_t>(0x0042B700u, kCarList, i);
            if (c == 0) return -1;
            if (c == id) return i;
        }
        return -1;
    }
    static bool car_usable(b3host::gaddr page, int i) {   // (as the Cross tests it: a page with +0x10 set takes any)
        return b3host::load<std::uint64_t>(page + 0x10) != 0 || b3host::call_guest<int>(0x0042B6A0u, kCarList, i) != 0;   // (+0x10: a long)
    }
    // the page's own pick, as its Cross takes it: the selected entry's id, list entry and paint; false (nothing written)
    // when the selected car is none or not usable
    static bool car_take_selected(b3host::gaddr page, std::uint64_t* id) {
        const int i = b3host::call_guest<int>(0x0042BC70u, kCarList);
        *id = b3host::call_guest<std::uint64_t>(0x0042B700u, kCarList, i);
        if (*id == 0 || !car_usable(page, i)) return false;
        b3host::store<std::uint64_t>(page + 0x8, *id);
        b3host::store<std::uint32_t>(page + 0x28, static_cast<std::uint32_t>(b3host::call_guest<int>(0x0042B5F0u, kCarList, i)));
        if (b3host::call_guest<int>(0x0042B6A0u, kCarList, i) != 0) {
            b3host::store<std::uint32_t>(page + 0x20, static_cast<std::uint32_t>(b3host::call_guest<int>(0x0042BC80u, kCarList)));
            b3host::store<std::uint32_t>(page + 0x24, static_cast<std::uint32_t>(b3host::call_guest<int>(0x0042DF40u, *id, 0)));
        }
        return true;
    }
    static constexpr b3host::gaddr kQFields[kQCount] = {0xCu, 0x14u, 0x18u, 0x1Cu, 0x20u, 0x24u, 0x28u};   // the game's settings block: track, mode, flags, track, stage
    std::uint64_t box_since_ = 0, awards_from_ = 0;   // (a box up since; the awards' first page: after a race)
    int awards_pages_ = 0, points_at_ = 0;
    b3host::gaddr back_page_ = 0;
    // the profile's total points [func_0013B660] (a review's check: the awards' pages add none)
    static int points_now() {
        const b3host::gaddr prof = b3host::load<std::uint32_t>(0x0051BF9Cu) & 0x01FFFFFFu;
        return prof ? b3host::call_guest<int>(0x0013B660u, prof) : -1;
    }
    void after_race_frame() {
        after_.frame(platform::vblank_count(), [](const std::string& w) { if (instance()) instance()->show_message(w); });
        if (after_.take_awards_done() && after_race_ && !awards_done_) {   // perf: the awards walked with no page, their data applied
            awards_done_ = true;
            awards_from_ = platform::vblank_count();
            std::fprintf(stderr, "[online-ui] VBlank %llu: after a race: the awards ended by themselves (no page shown; the profile's points %d)\n",
                         static_cast<unsigned long long>(platform::vblank_count()), points_now());
        }
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if (car_page_was_ && cur != kCarSelectPage && !rematch_)   // (the player's own pick: kept for a rematch)
            for (int i = 0; i < 5; ++i) last_car_[i] = b3host::load<std::uint32_t>(kCarSelectPage + kCarFields[i]), have_last_car_ = true;
        if (car_page_was_ && cur != kCarSelectPage)   // (the rematch's check: the car each time car select is left)
            std::fprintf(stderr, "[online-ui] VBlank %llu: car chosen: %08X%08X, paint %08X %08X\n", static_cast<unsigned long long>(platform::vblank_count()),
                         b3host::load<std::uint32_t>(kCarSelectPage + 0xC), b3host::load<std::uint32_t>(kCarSelectPage + 0x8), b3host::load<std::uint32_t>(kCarSelectPage + 0x20),
                         b3host::load<std::uint32_t>(kCarSelectPage + 0x24));
        car_page_was_ = cur == kCarSelectPage;
        const bool ready = (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5;
        const std::uint64_t v = platform::vblank_count();
        if (after_race_) {
            if (!quick_in_) {   // (the transit over: the ONLINE page, a message, given up -- or the rematch's ROOM)
                after_race_ = false;
                rematch_waiting_ = rematch_left_ = false;
                rematch_ = rematch_car_ = false;   // (onlscreens W21 / W25: a game made later from the hub is not a rematch; a car picked in this ROOM kept)
                return;
            }
            bool award = false;
            for (b3host::gaddr g : kAwardPages) award = award || cur == g;
            if (award && !awards_from_) {   // (the awards' first page: the profile's points then)
                awards_from_ = v;
                awards_led_ = false;
                awards_pages_ = 0;
                points_at_ = points_now();
                std::fprintf(stderr, "[online-ui] VBlank %llu: after a race: the awards (%08X) not drawn, each led out as its Cross does (the profile's points %d)\n",
                             static_cast<unsigned long long>(v), cur, points_at_);
            }
            if (award && v - awards_from_ < 600) {
                // the awards [C func_003C8A30 / func_003C82E0: unlocks, BURNOUT POINTS, TAKEDOWN BREAKDOWN, CRASH $, one page
                // after another, several on one page object]: each page, once in (state 5), led out with the event its own
                // Cross makes [C func_00453CF0, func_004546B0: StartLeadOut(2)] -- their Updates' confirm read does not come
                // through the port's hook; they only show what the race's results granted (no profile write in any of them);
                // the awards state then walks its list to its own end. The movie award page goes on by itself (its movie).
                if (!ready) awards_led_ = false;
                else if (!awards_led_ && cur != 0x01E98418u) {
                    awards_led_ = true;
                    ++awards_pages_;
                    lead_out(2);
                    std::fprintf(stderr, "[online-ui] VBlank %llu: after a race: award page %d (%08X) led out (event 2, as its Cross)\n", static_cast<unsigned long long>(v),
                                 awards_pages_, cur);
                }
                return;
            }
            if (award && ready) {   // (10 s and still there: the ONLINE page, the scene set)
                after_race_ = false;
                std::fprintf(stderr, "[online-ui] VBlank %llu: after a race: the awards not left in 10 s: the ONLINE page\n", static_cast<unsigned long long>(v));
                set_scene(kHubId);
                return;
            }
            if (awards_from_ && !awards_done_ && !award && ready) {
                awards_done_ = true;
                const int now = points_now();
                std::fprintf(stderr, "[online-ui] VBlank %llu: after a race: the awards ended by themselves after %d pages (page %08X; the profile's points %d, "
                             "%+d; the race's award as BURNOUT POINTS shows it: %d)\n", static_cast<unsigned long long>(v), awards_pages_, cur, now, now - points_at_,
                             points_at_ - static_cast<int>(b3host::load<std::uint32_t>(0x01ECD9F0u + 0x78u)));
            }
            // the rematch (2026-12-14: B+A): the awards' own end is the room menu -- the host's CREATE GAME (the same
            // game: its pages as last set, WHO CAN JOIN as the last game's), a joiner's JOIN GAME (the host's lobby's one
            // game, joined at once), by the room menu's step 2 as INVITE / QUICK MATCH make and join one; car select led out
            // with the same car; everyone in the waiting room again. A joiner whose host's game is not there in 10 s, or the
            // checks' B3NATIVE_ONLINE_TEST_NO_REMATCH: the lobby pages' own Back to the ONLINE page.
            // (2026-12-23: the role latched at the after-race start -- a joiner whose host had gone was taken to its own
            //  lobby, and asked again here counted as the host: it made "the same game" itself, open to Anyone. A joiner
            //  whose host has gone or made no new game: no rematch at all, the lobby pages' own Back to the hub, the
            //  host's words there)
            const bool host = !after_race_joiner_;
            if (after_race_joiner_ && !after_race_host_gone_ &&
                (!b3native::online::joining() || b3native::platform::online_host_done() || b3native::platform::online_host_gone())) {
                after_race_host_gone_ = true;
                if (after_hub_message_.empty()) {
                    std::string title, line;
                    host_gone_words(&title, &line);
                    after_hub_title_ = title;
                    after_hub_message_ = line.empty() ? tx(online_texts::kGuardGameGone) : line;
                }
                std::fprintf(stderr, "[online-ui] VBlank %llu: after a race: the host's game gone or no new game: no rematch, the hub\n", static_cast<unsigned long long>(v));
            }
            const bool no_rematch = (std::getenv("B3NATIVE_ONLINE_TEST_NO_REMATCH") != nullptr && host) || !race_to_room_ || after_race_host_gone_;
            if (awards_done_ && !rematch_ && !no_rematch && cur == kRoomMenuPage && ready) {
                rematch_ = true;
                rematch_from_ = v;
                rematch_car_ = false;
                auto_step_ = 2;
                auto_until_ = v + 1800;
                quick_to_ = {kWaitingRoomPage};
                if (host) {
                    invite_pending_ = false;
                    quick_create_ = false;
                    create_for(b3native::online_room::Why::kRematch);
                    auto_create_ = true;
                    create_since_ = v;
                    auto_row_ = 0;
                } else {
                    auto_row_ = 1;
                    auto_join_ = true;
                }
                std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: %s\n", static_cast<unsigned long long>(v),
                             host ? (create_who_now() == 1 ? "the same game made again (Friends only)" : "the same game made again (Anyone)") : "the host's new game looked for");
                return;
            }
            if (rematch_) {
                if (rematch_waiting_ && cur != kJoinPage) {   // (the longer search over: its game found)
                    rematch_wait_end(v);
                    std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: the host's new game found after %llu VBlanks\n", static_cast<unsigned long long>(v), static_cast<unsigned long long>(v - rematch_from_));
                }
                if (cur == kCarSelectPage && ready && !rematch_car_ && static_cast<int>(b3host::load<std::uint32_t>(cur + 0x30)) > 0) {
                    // car select's own Cross [C func_00318A80: the car and its paint into the page's fields (+0x8, +0x28,
                    // +0x20, +0x24), lead-out event 0] -- its confirm read does not come through the port's hook: the fields
                    // as the player's own pick left them (the car and paint raced), then its lead-out
                    const std::uint64_t kept = std::uint64_t(last_car_[1]) << 32 | last_car_[0];
                    const int ki = have_last_car_ ? car_index(kept) : -1;
                    std::uint64_t pick = 0;
                    if (ki >= 0 && car_usable(cur, ki)) {   // (the car and paint raced: still offered and usable here)
                        rematch_car_ = true;
                        for (int i = 0; i < 5; ++i) b3host::store<std::uint32_t>(cur + kCarFields[i], last_car_[i]);
                        lead_out(0);
                        std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: car select led out with the same car (%08X%08X)\n", static_cast<unsigned long long>(v), last_car_[1], last_car_[0]);
                    } else if (car_take_selected(cur, &pick)) {
                        // (the raced car not offered or not usable here -- another class of cars since, a car locked --:
                        //  never into the game; the page's own pick, as its Cross takes it)
                        rematch_car_ = true;
                        lead_out(0);
                        std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: the raced car (%08X%08X) %s: car select's own pick %016llX\n",
                                     static_cast<unsigned long long>(v), last_car_[1], last_car_[0], !have_last_car_ ? "unknown" : ki < 0 ? "not in its list" : "not usable",
                                     static_cast<unsigned long long>(pick));
                    } else {   // (nothing it may take: car select left to the player, the display released, no corner)
                        rematch_car_ = true;
                        quick_to_ = {kCarSelectPage};
                        std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: no car to take (the raced %08X%08X, the selected %016llX): car select left to the player\n",
                                     static_cast<unsigned long long>(v), last_car_[1], last_car_[0], static_cast<unsigned long long>(pick));
                    }
                } else if (!host && cur == kJoinPage && ready && (v - rematch_from_ > 600 || b3native::platform::online_host_done())) {
                    // (2026-12-23: a host still on the score page makes the new game only once it is left -- by the host's
                    //  Continue or the page's own end, up to ~80 s after a Party Crash, ~115 s on RESULTS: while the host's
                    //  copy is heard the search goes on, up to 5 min, "WAITING FOR <host>" in the corner, Back leaving it; a host gone
                    //  ends it at 10 s as before, with the game-closed words on the ONLINE page)
                    const bool alive = b3native::platform::online_host_reachable();
                    if (alive && v - rematch_from_ <= kRematchWaitMax && !rematch_left_) {
                        if (!rematch_waiting_) {
                            rematch_waiting_ = true;
                            {   // ("WAITING FOR BEN": the band's own words, the host's name without its tag; no name yet: "Looking for a game...")
                                std::string h = b3native::platform::online_host_name();
                                if (const std::size_t t = h.find('#'); t != std::string::npos) h.resize(t);
                                set_wait(h.empty() ? tx(online_texts::kLookingGame) : txf(online_texts::kMenusBandWaiting, online_screens::upper(h)));
                            }
                            std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: no new game yet, the host's copy still heard: waiting up to 5 min (Back leaves)\n", static_cast<unsigned long long>(v));
                            b3native::test_events::fire("rematch-wait");   // (the checks' keys: a Back in the wait)
                        }
                        if (static_cast<int>(b3host::load<std::uint32_t>(cur + 0x1B0C)) <= 0 && (v - rematch_from_) % 120 == 0) list_asked_ = false;   // (the list asked for again)
                        return;
                    }
                    rematch_ = false;
                    auto_join_ = false;
                    quick_to_ = {kHubPage};
                    after_hub_title_.clear();
                    if (rematch_left_) {
                        after_hub_message_.clear();
                    } else if (!alive) {
                        std::string title, line;
                        host_gone_words(&title, &line);
                        after_hub_title_ = title;
                        after_hub_message_ = line.empty() ? tx(online_texts::kGuardGameGone) : line;
                    } else {
                        after_hub_message_ = tx(online_texts::kFindNone);
                    }
                    std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: the host's new game not found (%s, %llu VBlanks): the ONLINE page\n", static_cast<unsigned long long>(v),
                                 rematch_left_ ? "left by the player" : alive ? "the host's copy still there, 5 min up" :
                                 b3native::platform::online_host_done() ? "the host: this game is over, no new one" : "the host gone", static_cast<unsigned long long>(v - rematch_from_));
                    rematch_wait_end(v);
                    leave_to_hub();
                }
                return;
            }
            if (awards_done_ && ready && cur != kHubPage && (cur == kRoomMenuPage || cur == kLobbySelectPage)) {
                // (the awards' own end leads to the lobby's pages: each one's own Back, to the ONLINE page, as create_back_)
                if (cur != back_page_) {
                    back_page_ = cur;
                    b3host::call_guest<void>(0x0030D500u, 0x01E90240u, 3, 0);   // StartLeadOutFore(Back)
                    std::fprintf(stderr, "[online-ui] VBlank %llu: after a race: page %08X's own Back\n", static_cast<unsigned long long>(v), cur);
                }
            }
            return;
        }
        if (create_after_ && !quick_in_ && cur == kHubPage && ready && !create_after_hub_) create_after_hub_ = v;
        if (create_after_ && !quick_in_ && cur == kHubPage && ready && v - create_after_hub_ >= create_after_wait_) {
            // (checks, B3NATIVE_ONLINE_TEST_CREATE_AFTER: the host's CREATE GAME from the ONLINE page after a race, as INVITE
            // makes one -- the awards must not come again)
            create_after_ = false;
            invite_pending_ = false;
            quick_create_ = true;
            create_for(b3native::online_room::Why::kQuickMatch);
            auto_create_ = true;
            create_since_ = v;
            quick_in_start("check: CREATE GAME after a race", {kCarSelectPage, kWaitingRoomPage});
            show_list(kMain);
            b3host::store<std::uint16_t>(kHubSelected, kCreateGame);
            lead_out(1);
            std::fprintf(stderr, "[online-ui] VBlank %llu: after a race: CREATE GAME from the ONLINE page (check)\n", static_cast<unsigned long long>(v));
            return;
        }
        // leaving a room (live test 4: the game's Leaving Lobby, LOBBY SELECT and the room menu drawn, then waited on):
        // the waiting room giving way to the lobby's pages outside a transit of ours: the ONLINE page, none of them drawn
        if (room_was_ && !quick_in_ && !after_race_ && (cur == kRoomMenuPage || cur == kLobbySelectPage || cur == kJoinPage))
            leave_room("the waiting room left");
        room_was_ = cur == kWaitingRoomPage;
        if (quick_in_ || account_.empty() || !b3native::online::in_online_section() || !raced_) return;
        static constexpr b3host::gaddr kAgain[] = {0x01E9B690u, 0x01E9B6B4u, 0x01E9B4C0u, 0x01EA2960u, 0x01E9B740u, 0x01EA2870u, kRankingsPage, kLobbySelectPage};
        bool again = false;
        for (b3host::gaddr g : kAgain) again = again || cur == g;
        if (!again) return;
        raced_ = false;
        platform::online_records_race_over();   // (onlrecords: what the race latched stays for its report; the next race latches anew)
        after_race_ = true;
        race_to_room_ = after_race_to_room_;   // (the results' choice, latched; the next race's default again)
        if (!b3native::online::joining() && (!race_to_room_ || std::getenv("B3NATIVE_ONLINE_TEST_NO_REMATCH"))) {
            // (the host to its hub, no new game: its players' searches for one end at once -- the link's state, told once)
            b3native::platform::online_set_no_new_game(true);
            std::fprintf(stderr, "[online-ui] VBlank %llu: after a race: to the hub, no new game: the players told\n", static_cast<unsigned long long>(platform::vblank_count()));
        }
        after_race_to_room_ = true;
        rematch_ = false;
        rematch_waiting_ = rematch_left_ = false;
        create_after_ = !b3native::online::joining() && std::getenv("B3NATIVE_ONLINE_TEST_CREATE_AFTER");
        create_after_hub_ = 0;   // (=N: N VBlanks on the ONLINE page first; =1: at once)
        create_after_wait_ = create_after_ ? std::strtoull(std::getenv("B3NATIVE_ONLINE_TEST_CREATE_AFTER"), nullptr, 10) : 0;
        awards_from_ = 0;
        awards_done_ = false;
        back_page_ = 0;
        const bool host = !b3native::online::joining();
        after_race_joiner_ = race_joiner_ || !host;   // (the role in the race just driven, as latched when it was driven -- a joiner whose host goes, its own lobby next, is still no host here)
        // (2026-12-23: a joiner whose after-race path ends on the hub -- its Leave, no rematch, the host gone -- signs in to its
        //  own lobby there: still in the host's, its own CREATE GAME, INVITE and QUICK MATCH were refused as a joiner's)
        own_lobby_next_ = !host;
        after_race_host_gone_ = false;
        quick_in_start("after a race", {kHubPage}, true, host);
        hold_note_ = true;   // (the host: the corner indicator if it takes longer than kHoldMs; a joiner's lobby is the host's: at once)
        if (!host) set_wait(tx(online_texts::kConnectingWord));
    }
    void quick_in_frame() {
        if (!quick_in_) return;
        if (hold_ && (fail_shown_ || std::chrono::steady_clock::now() - hold_from_ > std::chrono::milliseconds(hold_ms()))) {
            hold_ = false;   // (not ready in time: paced from here, the display still held, the corner indicator)
            std::fprintf(stderr, "[online-ui] VBlank %llu: ONLINE at once: not there in %d ms: paced, the display held%s\n",
                         static_cast<unsigned long long>(platform::vblank_count()), hold_ms(), hold_note_ && !fail_shown_ ? " (the corner indicator)" : "");
            if (hold_note_ && !fail_shown_) set_wait(tx(online_texts::kConnectingWord));
        }
        if (popup_ == kCreatePopup) quick_in_ = platform::vblank_count();   // (the player choosing: no time limit)
        constexpr b3host::gaddr kTimer = 0x01E9041Cu, kAlpha = 0x01E90420u, kFadeState = 0x01E90424u, kTwice = 0x01E91C3Fu;
        const std::uint64_t v = platform::vblank_count();
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        const std::uint32_t st = b3host::load<std::uint32_t>(kFadeState);
        bool box = b3host::load<std::uint8_t>(0x01E898F2u) != 0;
        // (after a race: the rankings page's own box goes down on its own as LOBBY SELECT comes; a box only when it stays 2 s --
        // the host gone: the game's DISCONNECTED message)
        if (box && (after_race_ || leaving_room_)) {   // (leaving a room: the game's own LEAVING THE GAME... box, up while
            if (!box_since_) box_since_ = v;            // the game is left: not a failure; up to 10 s)
            if (v - box_since_ < (leaving_room_ ? 600u : 120u)) box = false;
        } else if (!box) box_since_ = 0;
        // (the sign-in's pages: RetrieveConfigs, SelNetConfig, Connecting, DNAS, LoginToLobby, SelectPersona; the first other
        // page taking input ends it: the ONLINE page, or a rejoin's game list)
        static constexpr b3host::gaddr kSignIn[] = {0x01E9B690u, 0x01E9B6B4u, 0x01E9B4C0u, 0x01EA2960u, 0x01E9B740u, 0x01EA2870u};
        bool signin = cur == 0;
        for (b3host::gaddr g : kSignIn) signin = signin || cur == g;
        bool there = !signin && st == 5;
        if (!quick_to_.empty()) {
            there = false;
            for (b3host::gaddr g : quick_to_) there = there || (cur == g && st == 5);
        }
        if (box && quick_in_ && !leaving_ && b3native::online::joining() && !own_lobby_) {
            // (test 6: a join's sign-in to its host failed -- the hub of this player's own lobby, not the main menu, and why)
            std::fprintf(stderr, "[online-ui] VBlank %llu: ONLINE at once: a join's sign-in failed (the game's message hidden): back to this player's own lobby, then Couldn't connect\n",
                         static_cast<unsigned long long>(v));
            set_wait("");
            if (popup_ == kConnectingPopup && panel_.close) panel_.close();
            hide_box();
            online_create::release_current_page("the sign-in ended");   // (the sign-in's page released, as the main menu's way does)
            const std::string ver = version_text(), fw = firewall_text();
            // (the host left mid-sign-in -- its DISC came, the game's 2868: "game closed", not "couldn't connect": the reason
            //  is known; 2026-12-17)
            const bool host_left = host_left_box_ || b3native::platform::online_host_gone();
            if (host_left && !host_left_box_)   // (2868's lookup marks it when that box came first)
                std::fprintf(stderr, "online guard: mark leave host-left at VBlank %llu\n", static_cast<unsigned long long>(v));
            host_left_box_ = false;   // (the box hidden, never answered: this copy's own lobby next, as its Yes would)
            after_hub_title_.clear();
            if (host_left && ver.empty()) {
                std::string title, line;
                host_gone_words(&title, &line);
                after_hub_title_ = title;
                after_hub_message_ = line.empty() ? tx(online_texts::kGuardGameGone) : line;
                std::fprintf(stderr, "[online-ui] VBlank %llu: the join ended: its host left mid-sign-in (game closed)\n", static_cast<unsigned long long>(v));
            } else {
                after_hub_message_ = (ver.empty() ? tx(online_texts::kCouldNotConnect) : ver) + (fw.empty() ? std::string() : "\n" + fw);
                if (!fw.empty()) firewall_said_ = true;
            }
            own_lobby_ = true;
            quick_in_ = 0;
            rejoin_scene();   // (own_lobby_: the sign-in again to this player's own lobby, the hub its end)
            return;
        }
        if (box && quick_in_ && !leaving_) {   // (the sign-in refused: the game's error box never shown)
            if (fail_shown_) return;
            fail_shown_ = true;
            std::fprintf(stderr, "[online-ui] VBlank %llu: ONLINE at once: the sign-in failed (the game's message hidden): back to the main menu, then Couldn't connect\n", static_cast<unsigned long long>(v));
            set_wait("");   // (the corner indicator gone)
            if (popup_ == kConnectingPopup && panel_.close) panel_.close();
            // (the main menu first, its way back not drawn: the message then over it, not over an empty picture)
            quick_in_start("back to the main menu", {0x01E94C40u}, false, true);
            leaving_ = true;
            fail_msg_ = true;
            hide_box();
            online_create::release_current_page("the sign-in failed");
            set_scene(kMainMenuId);
            return;
        }
        if (fail_shown_) return;   // (its OK leads out: msg_answer)
        if (there || (box && !leaving_) || transit_by_guard_ || (v - quick_in_ > 1800 && !(rematch_waiting_ && rematch_ && after_race_))) {   // (the rematch's longer search: its own limit)
            const bool by_guard = transit_by_guard_;   // (its own way to the hub is under way: the safety net below never adds a second)
            if (transit_by_guard_) {   // (lobbyfix: the box guard's message, the hub next: the transit given up now, not after
                // its 1800 VBlanks -- the message closed lands on a hub that answers -- and nothing of it left armed for later:
                // LOBBY SELECT's step, QUICK MATCH's / an invite's room CREATE GAME -- as create_step's watchdog clears it, else
                // auto_create_ stays and the hub asks no friend's invite --, a join's or rejoin's)
                transit_by_guard_ = false;
                auto_step_ = 0;
                create_since_ = 0;
                create_done_ = 0;
                auto_create_ = false;
                create_popup_ = create_opened_ = create_go_ = false;
                create_edit_ = false;
                quick_create_ = false;
                invite_pending_ = false;
                auto_join_ = rejoin_find_ = rejoin_now_ = false;
                std::fprintf(stderr, "[online-ui] VBlank %llu: ONLINE at once: the box guard's message: the transit given up\n", static_cast<unsigned long long>(v));
            }
            leaving_ = false;
            if (!tp_back_msg_.empty() && there && cur == kHubPage) {   // twoplayer: why the session did not start or ended
                box_action_ = kNoAction;
                msg_popup(tp_back_msg_, false, online_screens::upper(tx(online_texts::kTwoPlayerTitle)));
                tp_back_msg_.clear();
            }
            if (fail_msg_ && there) {   // (back on the main menu after a failed sign-in: the message over it)
                fail_msg_ = false;
                box_action_ = kNoAction;
                const std::string ver = version_text();   // (§7.2: the host runs another version -- said, not "couldn't connect")
                msg_popup(ver.empty() ? tx(online_texts::kCouldNotConnect) : ver, false, tx(online_texts::kOnlineTitle));
            }
            b3host::store<float>(kAlpha, 1.0f);
            if (hold_)
                std::fprintf(stderr, "[online-ui] VBlank %llu: ONLINE at once: the display held %lld ms\n", static_cast<unsigned long long>(v),
                             static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - hold_from_).count()));
            hold_ = false;
            stages_.end(box ? "a message" : there ? (cur == kHubPage ? "the ONLINE page" : cur == kCarSelectPage ? "car select" : cur == kWaitingRoomPage ? "the waiting room" :
                                                       cur == kJoinPage ? "the game list" : "its first page") : "given up");
            std::fprintf(stderr, "[online-ui] VBlank %llu: ONLINE at once: %s after %llu VBlanks\n", static_cast<unsigned long long>(v),
                         box ? "a message of the game's (shown)" : there ? (cur == kHubPage ? "the ONLINE page" : cur == kCarSelectPage ? "car select" :
                                                                             cur == kWaitingRoomPage ? "the waiting room" : cur == kJoinPage ? "the game list" :
                                                                             cur == kCreateOptionsPage ? "CREATE GAME's options" : "its first page") : "given up",
                         static_cast<unsigned long long>(v - quick_in_));
            quick_in_ = 0;
            leaving_room_ = false;
            set_wait("");   // (the corner indicator gone)
            if (popup_ == kConnectingPopup && panel_.close) panel_.close();
            if (own_lobby_next_ && there && cur == kHubPage) own_lobby_again();   // (a joiner's leave: its own lobby again)
            if (there && cur == kHubPage && b3native::platform::online_link_failed() && !link_fail_said_) {   // (no port at all: said, not silence)
                link_fail_said_ = true;
                show_message(tx(online_texts::kNoGamePort), tx(online_texts::kOnlineTitle));
                std::fprintf(stderr, "[online-ui] VBlank %llu: the link has no port: said on the ONLINE page\n", static_cast<unsigned long long>(v));
            }
            // the safety net (2026-12-23): a transit given up, left on a page that is not its end -- never a held page with no
            // way out: this player's own hub, the words it had (else "couldn't connect"); given up on that way too: the
            // main menu
            if (!there && !by_guard && !(box && !leaving_) && cur != kHubPage && b3native::online::in_online_section() && !safety_net_menu_) {
                ++safety_nets_;
                std::fprintf(stderr, "[online-ui] VBlank %llu: the safety net: a transit given up on page %08X: %s\n", static_cast<unsigned long long>(v), cur,
                             safety_net_hub_ ? "the main menu" : "this player's own hub");
                after_race_ = rematch_ = rematch_waiting_ = false;
                auto_join_ = auto_create_ = rejoin_find_ = false;
                if (safety_net_hub_) {   // (its own hub not reached either: the main menu, its last stop -- never round again)
                    safety_net_hub_ = false;
                    safety_net_menu_ = true;
                    quick_in_start("back to the main menu", {0x01E94C40u}, false, true);
                    leaving_ = true;
                    hide_box();
                    online_create::release_current_page("back to the main menu, leaving");
                    set_scene(kMainMenuId);
                    return;
                }
                if (after_hub_message_.empty()) after_hub_message_ = tx(online_texts::kCouldNotConnect);
                safety_net_hub_ = true;
                online_create::release_current_page("the safety net");
                own_lobby_ = true;
                rejoin_scene();
                return;
            }
            if (there) safety_net_hub_ = false;
            if (there && cur != kJoinPage) join_reset();   // (a transit at its end -- car select, a room, the hub: a join's answer come or not wanted)
            if (there && cur == 0x01E94C40u) safety_net_menu_ = false;   // (the main menu reached)
            return;
        }
        if (st == 0 || st == 2) b3host::store<float>(kTimer, 0.4f);                                       // (a fade in: over)
        if (st == 1 || st == 3 || st == 4) { b3host::store<float>(kTimer, 0.0f); b3host::store<std::uint8_t>(kTwice, 0); }   // (out)
        b3host::store<float>(kAlpha, 0.0f);
    }
    void (*net_config_list_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*menu_confirm_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
                                     // PROFILE, +0x600 the rows' table, +0x640 the keyboard's words, +0x780 its line)
    // JOIN WITH CODE: the game list (as FIND GAMES) with the game's on-screen keyboard over it, as its password's [C
    // CB3OnlineJoinGamePage::Update: its state 5 (+0x1B15) runs the keyboard; Done comes as OnKeyboardDone]
    static constexpr b3host::gaddr kKeyboard = 0x01E899C0u, kKeyboardText = 0x01E8CA94u, kKeyboardMax = 0x01E8CBCCu;
    static constexpr b3host::gaddr kJoinPage = 0x01E999A0u, kJoinUpdate = 0x00327F10u, kKeyboardDone = 0x003275A0u, kJoinAction = 0x0032ADF0u;
    bool code_mode_ = false, code_kb_ = false;
    static void join_update(const b3host::CallArgs& a, b3host::CallResult& r);
    static void keyboard_done_hook(const b3host::CallArgs& a, b3host::CallResult& r);
    static void join_action(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*join_update_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*keyboard_done_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*join_action_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void open_keyboard(const std::string& title);
    void keyboard_title(const std::string& title);
    void start_rejoin();
    bool finding_ = false;   // a short code's host being looked for (the DHT)
    std::string refill_;
    void keyboard_done();
    bool rejoin_now_ = false;   // the code taken: the join page's lead-out goes to the sign-in again (logged out)
    // a code taken: ONLINE left and entered again with the code's host as the lobby (the reconnect: the session is the
    // host's from the sign-in on), then its game list
    std::string rejoin_endpoint_, rejoin_key_;
    bool rejoin_find_ = false, joined_by_code_ = false;
    bool host_left_box_ = false;   // (the DISCONNECTED question said as "the host has left")
    static void set_scene(std::uint64_t id);
    // CREATE GAME / FIND GAMES: the game's own way there, taken for the player: LOBBY SELECT's one room, then the room
    // menu's CREATE GAME (row 0) or JOIN GAME (row 1), each a Cross once that page is the active one
    static constexpr b3host::gaddr kCurrentPage = 0x01E90430u, kPageState = 0x01E90424u;   // (5: the page takes input)
    static constexpr b3host::gaddr kRoomMenu = 0x00397FA0u;    // the room menu's input (CB3OnlineOpenLobbyPage, its state 0 / 9)
    static constexpr b3host::gaddr kStartLeadOut = 0x0030D560u;
    static void room_menu(const b3host::CallArgs& a, b3host::CallResult& r);
    static constexpr b3host::gaddr kWaitingRoom = 0x00317D20u; // CB3OnlineLobbyPage::Prepare (the game's waiting room)
    static void waiting_room(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*waiting_room_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    // the waiting room's Options (2026-12-12): one more row for the host, LONG CODE: the long invite code (its
    // addresses: no internet lookup) said in the room's chat [C func_00316210 builds the rows: entries +0x1288 (8 bytes),
    // actions +0x12C0 (ints), count +0x12DC, the list's row / count +0x1284 / +0x1286, at most 7; func_00315560 takes
    // Cross by the action; func_00316640 closes the list as Back does]
    static constexpr b3host::gaddr kRoomOptions = 0x00316210u, kRoomOptionsInput = 0x00315560u;
    // the waiting room's player list (its input: mode 1 of CB3OnlineLobbyPage::Update [C func_00315170: Cross on a player:
    // the player at row +0x1390 + table +4 (func_002366D0 0x01E32AE0, its name at +0x4B8; none: this player), then the
    // EA player menu, func_00315CE0]): Cross on another player opens the port's popup instead (ADD AS FRIEND / REMOVE
    // FRIEND, KICK for the host); the game never sees that Cross
    static constexpr b3host::gaddr kRoomList = 0x00315170u;
    static void room_list_input(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*room_list_input_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    platform::OnlinePlayer room_player_;   // (the popup's player)
    static constexpr int kLongCodeAction = 7, kCopyCodeAction = 8, kInviteFriendAction = 9, kRoomBackAction = 99, kRoomFriendAction = 100;
    std::vector<platform::OnlinePlayer> room_friends_;   // INVITE FRIEND's rows: the friends online (action kRoomFriendAction + i)
    unsigned room_rows_ = 0;                             // (the Options list's row objects, as last prepared)
    void (*clipboard_)(const char*) = nullptr;
    // a game made for the player (QUICK MATCH's "create one", an invite's): CREATE GAME's two pages taken by their own
    // Continue, no press [C the options page's Cross func_00398DE0: +4 its name buffer (+0xAC), +8 its password (+0xCC),
    // +0xC its max players (+0xE8), +0x20's low byte WHO CAN JOIN (+0xE4), StartLeadOut 1; the game options page's (a race,
    // mode 0) func_003A0050: its rows into the params (+0xF0), StartLeadOut 1]; car select after them the player's
    std::uint64_t create_since_ = 0;
    b3host::gaddr create_done_ = 0;   // (the page last continued: once each)
    // CREATE GAME's popup (the design) over the game's own game options page (never drawn): its rows as the page
    // has them [C the page's row table at +8 + 0x14 r: +0 the label, +8 the values, +0xC the count, +0xD the kind, +0xE
    // greyed; a value's words: kind 4 a string id each, 5 the number, 6 on / off, 3 a text each, 1 / 2 one text], the
    // value written to the page's own field, then what its Left / Right do after a change [C func_0039F490 / 0039F090:
    // a mode's rows built again (0x39E5F0 race, 0x39DE20 road rage, 0x39D900 the crash modes); a region: its tracks
    // listed again (unlocked ones of that region, Random first)]; CREATE its Continue (func_003A0050 / 0039FA70 /
    // 0039FD90 by mode); Back the pages' own Back (StartLeadOutFore 3) to the ONLINE page
    static constexpr b3host::gaddr kGameOptionsPage = 0x01EA0070u, kRoomMenuPage = 0x01E9FC00u, kLobbySelectPage = 0x01E9C870u;
    // the race results pages after an online race [C CB3OnlineEndOfRaceState: func_003F7350 the first, 0x01E95950;
    // func_003F7150 the second -- a Race's 0x01E95858, Road Rage's own 0x01E958E0 (CB3RoadRageResultsPage), both
    // updated by func_003C1390]: our RESULTS over each, one list (2026-12-23: Road Rage's was missed -- held as an old
    // page, its Cross never reaching it, both players kept for the page's own 115 s)
    static bool race_results_page(b3host::gaddr p) { return p == 0x01E95950u || p == 0x01E95858u || p == 0x01E958E0u; }
    bool create_popup_ = false, create_opened_ = false, create_go_ = false, create_back_ = false;
    b3host::gaddr create_back_page_ = 0;
    std::string create_note_;
    static std::string read_u16(b3host::gaddr p, std::size_t max = 64) {   // (a game text, as UTF-8)
        std::string t;
        for (std::size_t i = 0; p && i < max; ++i, p += 2) {
            const std::uint16_t c = b3host::load<std::uint16_t>(p);
            if (!c) break;
            if (c < 0x80) t += static_cast<char>(c);
            else if (c < 0x800) { t += static_cast<char>(0xC0 | c >> 6); t += static_cast<char>(0x80 | (c & 0x3F)); }
            else { t += static_cast<char>(0xE0 | c >> 12); t += static_cast<char>(0x80 | (c >> 6 & 0x3F)); t += static_cast<char>(0x80 | (c & 0x3F)); }
        }
        return t;
    }
    static std::string game_text(std::uint32_t id) { return read_u16(b3host::call_guest<std::uint32_t>(kLookup, kStrings, id) & 0x01FFFFFFu); }
    static int create_mode(b3host::gaddr pg) { return static_cast<int>(b3host::load<std::uint32_t>(pg + 0x6E4)); }
    // twoplayer (online_seats.h): the host's own PLAYERS (0: not chosen, 6), kept while a two-player mode holds the seats at
    // 2 -- another mode brings it back. The game's own count (its block's +8) and the page's locks follow the seats, so
    // the game's rule (func_003A03B0) and ours never differ; `commit`: the lobby's MAXSIZE too (a new game's: not GAME
    // SETTINGS before its SAVE)
    int chosen_players_ = 0;
    int create_seats(b3host::gaddr pg) const { return b3native::online_seats::seats_for(create_mode(pg), chosen_players_); }
    void seats_to_page(b3host::gaddr pg, bool commit) {
        const int n = create_seats(pg);
        const b3host::gaddr q = b3host::load<std::uint32_t>(pg + 0xF0) & 0x01FFFFFFu;
        if (q) b3host::store<std::uint32_t>(q + 8, static_cast<std::uint32_t>(n));
        const unsigned l = b3native::online_seats::locks_for(n);
        for (unsigned m = 0; m < 5; ++m) b3host::store<std::uint8_t>(pg + 0x98 + m, (l >> m) & 1u);
        if (commit) b3native::platform::online_set_max_players(n);
    }
    static int create_rows(b3host::gaddr pg) { const int m = create_mode(pg); return m == 0 ? 5 : m == 1 ? 7 : 4; }
    static b3host::gaddr create_field(b3host::gaddr pg, int r) {
        static constexpr unsigned kRace[7] = {0x6E4, 0x6E8, 0x6EC, 0x6F0, 0x6F4, 0x6F8, 0x6FC}, kCrash[4] = {0x6E4, 0x6EC, 0x6F0, 0x6F4};
        return pg + (create_mode(pg) <= 1 ? kRace[r] : kCrash[r]);
    }
    static int laps_row(b3host::gaddr pg) { return create_mode(pg) <= 1 ? 3 : 2; }
    void create_region(b3host::gaddr pg) {   // (mode 0 / 1: the region's tracks listed again, Random first)
        const std::uint32_t v = b3host::load<std::uint32_t>(pg + 0x6E8);
        b3host::store<std::uint32_t>(pg + 0x6EC, 0);
        std::uint64_t first;
        std::uint32_t region = 0;
        if (v == 0) first = b3host::call_guest<std::uint64_t>(0x0039EF40u, pg);
        else { region = b3host::load<std::uint32_t>(pg + 0xFC + 4 * v); first = b3host::call_guest<std::uint64_t>(0x0039EDB0u, pg, region); }
        b3host::store<std::uint64_t>(pg + 0x120, first);
        b3host::store<std::uint32_t>(pg + 0x1C0, 0x2E0);
        std::uint32_t n = 1;
        if (v != 0) {
            const std::uint32_t count = b3host::load<std::uint32_t>(0x005196A4u), profile = b3host::load<std::uint32_t>(0x0051BF9Cu);
            for (std::uint32_t i = 0; i < count && n < 20; ++i) {
                const std::uint64_t id = b3host::load<std::uint64_t>(0x00519AA8u + 8 * i);
                if (!b3host::call_guest<int>(0x0013A760u, profile, id) || b3host::call_guest<std::uint32_t>(0x00251870u, 0x005196A0u, id) != region) continue;
                b3host::store<std::uint64_t>(pg + 0x120 + 8 * n, id);
                b3host::store<std::uint32_t>(pg + 0x1C0 + 4 * n, b3host::call_guest<std::uint32_t>(0x003EAB10u, b3host::call_guest<std::uint32_t>(0x003EAB90u, id), 0));
                ++n;
            }
        }
        b3host::store<std::uint32_t>(pg + 0x210, n);
    }
    static void create_build(b3host::gaddr pg) { online_create::build(pg); }
    // checks only (midleave, 2026-12-20): B3NATIVE_ONLINE_TEST_TRACK=<64-bit hex id> -- an invite's / QUICK MATCH's race on
    // that track (TRACK's row as if chosen: the id the second entry of its list, picked), not the page's Random;
    // =list: the game's tracks logged (id, route) once
    // checks only (midleave M1): B3NATIVE_ONLINE_TEST_MODE=<n> -- an invite's / QUICK MATCH's game in that mode (MODE's row
    // as if chosen; 0 / 1 race kinds on a track, 2+ crash kinds on a stage) instead of the race those make
    void test_mode(b3host::gaddr pg) {
        const char* m = std::getenv("B3NATIVE_ONLINE_TEST_MODE");
        if (!m || !*m) return;
        b3host::store<std::uint32_t>(pg + 0x6E4, static_cast<std::uint32_t>(std::atoi(m)));
        if (create_mode(pg) <= 1) create_region(pg);
        create_build(pg);
        const int md = create_mode(pg);
        const std::uint32_t id = md >= 0 && md < 5 ? b3host::load<std::uint32_t>(0x004C9B30u + 4u * static_cast<b3host::gaddr>(md)) : 0u;
        std::fprintf(stderr, "[online-ui] VBlank %llu: TEST MODE: %d, %s (B3NATIVE_ONLINE_TEST_MODE)\n", static_cast<unsigned long long>(platform::vblank_count()), md,
                     id && id < 0x2000u ? game_text_utf8(id, "?").c_str() : "?");
    }
    static void test_track(b3host::gaddr pg) {
        const char* t = std::getenv("B3NATIVE_ONLINE_TEST_TRACK");
        if (!t || !*t || create_mode(pg) > 1) return;
        if (std::string(t) == "list") {
            static bool done = false;
            if (done) return;
            done = true;
            const std::uint32_t count = b3host::load<std::uint32_t>(0x005196A4u);
            b3host::GuestStackFrame f(0x100);
            for (std::uint32_t i = 0; i < count; ++i) {
                const std::uint64_t id = b3host::load<std::uint64_t>(0x00519AA8u + 8 * i);
                b3host::fill_guest(f.addr(), 0, 0x100);
                b3host::call_guest<void>(0x00251A30u, 0x005196A0u, static_cast<int>(i), f.addr(), 0x100);
                std::string path;
                for (std::uint32_t k = 0; k < 0x100; ++k) { const char c = static_cast<char>(b3host::load<std::uint8_t>(f.addr() + k)); if (!c) break; path += c; }
                std::fprintf(stderr, "[online-ui] TEST TRACK list: %u %016llX %s\n", i, static_cast<unsigned long long>(id), path.c_str());
            }
            return;
        }
        const std::uint64_t id = std::strtoull(t, nullptr, 16);
        b3host::store<std::uint64_t>(pg + 0x128, id);
        if (b3host::load<std::uint32_t>(pg + 0x210) < 2) b3host::store<std::uint32_t>(pg + 0x210, 2);
        b3host::store<std::uint32_t>(pg + 0x6EC, 1);
        std::fprintf(stderr, "[online-ui] VBlank %llu: TEST TRACK: %016llX (B3NATIVE_ONLINE_TEST_TRACK)\n",
                     static_cast<unsigned long long>(platform::vblank_count()), static_cast<unsigned long long>(id));
    }   // perf: the rows' data half, no screen component touched
    void create_change(int r, int value) {
        const b3host::gaddr pg = kGameOptionsPage;
        if (r == laps_row(pg)) value += b3host::load<std::uint16_t>(pg + 0x94);   // (laps: the value is the number)
        const int was_mode = create_mode(pg);
        b3host::store<std::uint32_t>(create_field(pg, r), static_cast<std::uint32_t>(value));
        if (r == laps_row(pg))   // (checks: hand h1 -- the choice, and the LAPS row's range as offered)
            std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: row %d (LAPS) now %d (offered %d to %d)\n", static_cast<unsigned long long>(platform::vblank_count()), r, value,
                         b3host::load<std::uint16_t>(pg + 0x94), b3host::load<std::uint16_t>(pg + 0x96));
        else
            std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: row %d now %d%s\n", static_cast<unsigned long long>(platform::vblank_count()), r, value, r == 0 ? " (MODE)" : "");
        if (r == 0) seats_to_page(pg, !create_edit_);   // (twoplayer: Team Crush / Double Impact two seats; another mode the host's PLAYERS again)
        if (r == 0) {   // a mode: its rows again (a race after a crash mode: its tracks again)
            if (create_mode(pg) <= 1 && was_mode >= 2) create_region(pg);
            // (a race to a crash mode: +0x6EC is the track's index, not a junction's -- past the junctions' end, or another
            //  junction than shown: Random, as its row says)
            if (create_mode(pg) >= 2 && was_mode <= 1) b3host::store<std::uint32_t>(pg + 0x6EC, 0);
            create_build(pg);
            std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: mode %d: track / junction %u of %u\n", static_cast<unsigned long long>(platform::vblank_count()), create_mode(pg),
                         b3host::load<std::uint32_t>(pg + 0x6EC), create_mode(pg) >= 2 ? b3host::load<std::uint32_t>(pg + 0x6E0) : b3host::load<std::uint32_t>(pg + 0x210));
        } else if (r == 1 && create_mode(pg) <= 1) {   // a region: its tracks
            create_region(pg);
            create_build(pg);
        } else if ((r == 2 && create_mode(pg) <= 1) || (r == 1 && create_mode(pg) >= 2)) {
            create_build(pg);
        }
    }
    void create_continue(b3host::gaddr cur, bool last = false) {   // CREATE: the block written, then the game made directly (create_send)
        create_write(cur, last);
        std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: mode %d, made (no page: the lobby asked directly)\n", static_cast<unsigned long long>(platform::vblank_count()),
                     create_mode(cur));
        create_send();
    }
    // GAME SETTINGS (the room's, perf): the game's block 0x01E99770 edited on our screen -- no options page. The lobby
    // state's own steps around it kept [C CB3OnlineLobbyState: HandleInLobbyEvents 35 prepared the options page on the
    // block (skipped: its data half is online_create::prepare); func_0030F620 sub-state 2 -- SAVE (events 0/1/2): the
    // race setup's mode / track / stage, the room page prepared again, D_01E98498 = 1; Back (3): the lobby client's
    // +0xB8 on the room's +0x131C, its +0x14 bit 0, D_01E99838 = 1, the room page prepared again]; the room page stays
    // current throughout (its sub-state stays 1)
    void create_edit_begin() {
        online_create::prepare(kGameOptionsPage, online_create::kRoomParams, false);
        // (twoplayer: the room's seats are the host's PLAYERS unless its mode holds them at 2 -- then the size before stays)
        if (!b3native::online_seats::two_player_mode(create_mode(kGameOptionsPage))) chosen_players_ = b3native::platform::online_max_players();
        seats_to_page(kGameOptionsPage, false);
        if (create_mode(kGameOptionsPage) == 0) create_takedowns_ = b3native::platform::online_room_takedowns();   // (TAKEDOWNS as the room has it)
        {   // (onlscreens W23: WHO CAN JOIN opens as admitted now -- changed in the ROOM's OPTIONS since the game was made or not)
            const std::uint32_t f = b3host::load<std::uint32_t>(kCreateOptionsPage + 0xE4);
            b3host::store<std::uint32_t>(kCreateOptionsPage + 0xE4, (f & ~1u) | (b3native::platform::online_friends_only() ? 1u : 0u));
        }
        create_edit_ = true;
        create_popup_ = true;
        create_go_ = false;
        create_done_ = 0;
        create_note_.clear();
        create_for(b3native::online_room::Why::kForm);
        auto_create_ = true;
        create_since_ = platform::vblank_count();
        create_opened_ = false;   // (opened by create_step once the room's OPTIONS, which called this, has closed)
        std::fprintf(stderr, "[online-ui] VBlank %llu: GAME SETTINGS: no options page (the game's block on our screen)\n", static_cast<unsigned long long>(platform::vblank_count()));
        {   // (checks: the rows it opens on -- the game's own choice, not Random, after a rematch)
            const b3host::gaddr pg = kGameOptionsPage;
            std::fprintf(stderr, "[online-ui] VBlank %llu: GAME SETTINGS: opened on mode %d, region %u, track / junction %u of %u, %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                         create_mode(pg), b3host::load<std::uint32_t>(pg + 0x6E8), b3host::load<std::uint32_t>(pg + 0x6EC),
                         create_mode(pg) >= 2 ? b3host::load<std::uint32_t>(pg + 0x6E0) : b3host::load<std::uint32_t>(pg + 0x210), b3native::platform::online_friends_only() ? "Friends only" : "Anyone");
        }
    }
    // the room page prepared again after GAME SETTINGS, as the game does after its options page -- but there the options
    // page has led out (the page manager released it and its components) before the room's Prepare; here the room page is
    // still current, so it is released first, the game's own guard [C func_0030F620 case 5, func_0026DA60: `if (D_01E90430)
    // ReleaseCurrentMenu`]. Prepared over itself it kept its background, heading, help bar and two more components' objects
    // (10 of the menus' 2D pool a visit) and the second visit crashed in CB3HeadingComponent::Prepare.
    static void room_prepare_again(b3host::gaddr params) {
        online_create::release_current_page("the ROOM prepared again");
        b3host::call_guest<void>(kWaitingRoom, kWaitingRoomPage, params);   // Prepare__18CB3OnlineLobbyPage (its base: SetMenuPage)
    }
    void create_edit_save() {
        const b3host::gaddr q = online_create::kRoomParams;
        create_write(kGameOptionsPage, false);
        b3native::platform::online_set_takedowns(create_takedowns_);   // (TAKEDOWNS as saved: the room's players told)
        {   // twoplayer: the room's seats by the mode saved -- two for Team Crush / Double Impact, else the host's PLAYERS again
            const int n = create_seats(kGameOptionsPage);
            b3native::platform::online_set_max_players(n);
            b3native::platform::online_set_game_seats(n);
        }
        // onlscreens: WHO CAN JOIN as saved -- the link and the lobby follow it, the card shows it, a rematch keeps it (W23);
        // the game as saved is the one a rematch makes again (mode, track, laps: W24)
        set_who(b3host::load<std::uint32_t>(kCreateOptionsPage + 0xE4) & 1);
        for (int i = 0; i < kQCount; ++i) last_q_[i] = b3host::load<std::uint32_t>(q + kQFields[i]);
        have_last_q_ = true;
        std::fprintf(stderr, "[online-ui] VBlank %llu: GAME SETTINGS: saved, %s, kept for a rematch (mode %u)\n", static_cast<unsigned long long>(platform::vblank_count()),
                     friends_only_ ? "Friends only" : "Anyone", b3host::load<std::uint32_t>(q + 0x14));
        b3host::store<std::uint32_t>(0x01E900C0u, b3host::load<std::uint32_t>(q + 0x14));
        b3host::store<std::uint64_t>(0x01E90198u, std::uint64_t(b3host::load<std::uint32_t>(q + 0xC)) | std::uint64_t(b3host::load<std::uint32_t>(q + 0x20)) << 32);
        b3host::store<std::uint64_t>(0x01E901F0u, std::uint64_t(b3host::load<std::uint32_t>(q + 0x24)) | std::uint64_t(b3host::load<std::uint32_t>(q + 0x28)) << 32);
        room_prepare_again(b3host::load<std::uint32_t>(q) & 0x01FFFFFFu);
        b3host::store<std::uint8_t>(0x01E98498u, 1);
        create_edit_ = false;
        // (the popup's flags with it: left set, the next game made -- a rematch, INVITE, QUICK MATCH -- took create_popup_ for a
        //  CREATE of the player's and kept the old WHO CAN JOIN; as GAME SETTINGS' Back clears them)
        create_popup_ = create_opened_ = create_go_ = false;
        auto_create_ = false;
        create_since_ = 0;
        std::fprintf(stderr, "[online-ui] VBlank %llu: GAME SETTINGS: saved (mode %u), the room prepared again\n", static_cast<unsigned long long>(platform::vblank_count()),
                     b3host::load<std::uint32_t>(q + 0x14));
    }
    void create_edit_back() {
        const b3host::gaddr lobby = online_create::kLobby, vt = b3host::load<std::uint32_t>(lobby) & 0x01FFFFFFu;
        if (vt) b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0xB8) & 0x01FFFFFFu, lobby, 0x01E997ACu);
        b3host::store<std::uint32_t>(0x01E997C0u, b3host::load<std::uint32_t>(0x01E997C0u) | 1u);
        b3host::store<std::uint8_t>(0x01E99838u, 1);
        room_prepare_again(b3host::load<std::uint32_t>(online_create::kRoomParams) & 0x01FFFFFFu);
        create_edit_ = false;
        std::fprintf(stderr, "[online-ui] VBlank %llu: GAME SETTINGS: back, the room prepared again\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    void create_write(b3host::gaddr cur, bool last) {   // the page's Continue for its mode, its writes [C func_003A0050 / 0039FA70 /
                                                    // 0039FD90]; last: a rematch's, the last game's settings as it sent them
        const int mode = create_mode(cur);
        const b3host::gaddr q = b3host::load<std::uint32_t>(cur + 0xF0) & 0x01FFFFFFu;
        if (!last) {   // (the rows' Random choice -- a rematch's rows are fresh, all Random: the last real CREATE / GAME SETTINGS choice
                       //  kept, so GAME SETTINGS after a rematch opens on its track and saving keeps it)
            b3host::store<std::uint8_t>(cur + 0x701, mode >= 2 ? 0 : b3host::load<std::uint32_t>(cur + 0x6E8) == 0);
            b3host::store<std::uint8_t>(cur + 0x702, b3host::load<std::uint32_t>(cur + 0x6EC) == 0);
        }
        b3host::store<std::uint32_t>(q + 0x14, static_cast<std::uint32_t>(mode));
        std::uint32_t laps = b3host::load<std::uint32_t>(cur + 0x6F0);
        if (mode <= 1) {
            const std::uint64_t track = b3host::load<std::uint64_t>(cur + 0x120 + 8 * b3host::load<std::uint32_t>(cur + 0x6EC));
            b3host::store<std::uint32_t>(q + 0xC, static_cast<std::uint32_t>(track));
            b3host::store<std::uint32_t>(q + 0x20, static_cast<std::uint32_t>(track >> 32));
            if (b3host::call_guest<int>(0x002519B0u, 0x005196A0u, track)) laps = 1;   // (point to point: one lap)
        } else {
            const std::uint64_t stage = b3host::load<std::uint64_t>(cur + 0x218 + 8 * b3host::load<std::uint32_t>(cur + 0x6EC));
            b3host::store<std::uint32_t>(q + 0x24, static_cast<std::uint32_t>(stage));
            b3host::store<std::uint32_t>(q + 0x28, static_cast<std::uint32_t>(stage >> 32));
            const std::uint64_t track = b3host::call_guest<std::uint64_t>(0x003E8FC0u, stage);
            b3host::store<std::uint32_t>(q + 0xC, static_cast<std::uint32_t>(track));
            b3host::store<std::uint32_t>(q + 0x20, static_cast<std::uint32_t>(track >> 32));
        }
        std::uint32_t w = b3host::load<std::uint32_t>(q + 0x1C);
        w = (w & 0x00FFFFFFu) | laps << 24;
        w = (w & 0xFFFF00FFu) | (b3host::load<std::uint32_t>(cur + 0xC4 + 4 * b3host::load<std::uint32_t>(cur + 0x6F4)) & 0xFFu) << 8;
        b3host::store<std::uint32_t>(q + 0x1C, w);
        std::uint32_t x = b3host::load<std::uint32_t>(q + 0x18);
        x = (x & 0x00FFFFFFu) | static_cast<std::uint32_t>(b3host::load<std::uint8_t>(0x004E2918u)) << 24;
        if (mode == 1) {
            x = (x & 0xFFFF00FFu) | (b3host::load<std::uint32_t>(cur + 0xC4 + 4 * b3host::load<std::uint32_t>(cur + 0x6F8)) & 0xFFu) << 8;
            x = (x & 0xFF00FFFFu) | (b3host::load<std::uint32_t>(cur + 0x6FC) == 1 ? 0x10000u : 0u);
        }
        b3host::store<std::uint32_t>(q + 0x18, x);
        if (last && have_last_q_)   // (the options page builds its lists afresh: its own rows could name another track)
            for (int i = 0; i < kQCount; ++i) b3host::store<std::uint32_t>(q + kQFields[i], last_q_[i]);
        {   // twoplayer: the game as written -- its seats by its mode (a rematch's last game, QUICK MATCH's, an invite's alike)
            const int n = b3native::online_seats::seats_for(static_cast<int>(b3host::load<std::uint32_t>(q + 0x14)), chosen_players_);
            b3host::store<std::uint32_t>(q + 8, static_cast<std::uint32_t>(n));
            if (!create_edit_) b3native::platform::online_set_max_players(n);
        }
    }
    // perf (online replacement §9.2 item 4, 2026-12-16): CREATE GAME's state and its three pages never entered. The room
    // menu's CREATE GAME (auto_step 2, row 0) starts it here instead of its lead-out: the state's entry, the two option
    // pages' data (online_create.h: their objects as storage), then our CREATE screen (the player's own game) or the game
    // made at once (QUICK MATCH, an invite's, a rematch); CREATE writes the block (create_continue) and asks the lobby
    // (create_send); create_step follows it to the game joined, then car select's scene.
    online_create::CreateDirect create_run_;
    online_after::AfterRace after_;   // perf: the after-race path's pieces (online_after.h)
    bool create_running_ = false;
    // createpopup (2026-12-17, perf's split): the player's own game -- CREATE GAME's popup over our hub, its data made there
    // (the WHO CAN JOIN default, the names, the options' rows on the pages' objects as storage: online_create.h); nothing
    // of the lobby's until CREATE (create_go): the block written, then the hub's own way to the room menu (event 1, row
    // CREATE GAME: LOBBY SELECT, room 1, the room menu), where create_begin sends it (create_pending_). Back: the popup
    // closed on the hub, nothing to undo
    bool create_pending_ = false;
    void create_open_hub() {
        create_popup_ = true;
        create_opened_ = true;
        create_go_ = false;
        create_pending_ = false;
        create_done_ = 0;
        create_note_.clear();
        create_for(b3native::online_room::Why::kForm);
        auto_create_ = true;
        create_since_ = platform::vblank_count();
        create_defaults();
        std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: our popup over the ONLINE page (no page entered)\n", static_cast<unsigned long long>(platform::vblank_count()));
        open_popup(kCreatePopup);   // (the hub's own heading stays under it: no game heading set -- it drew over the hub's)
    }
    void create_go() {   // the popup's CREATE: the block from its rows, then the hub's way to the room menu
        create_write(kGameOptionsPage, false);
        b3native::platform::online_set_takedowns(create_takedowns_);   // (the lobby puts it in a RACE game's record only)
        create_pending_ = true;
        create_done_ = kGameOptionsPage;
        if (!quick_in_) quick_in_start("CREATE GAME", {kCarSelectPage, kWaitingRoomPage}, false);
        b3host::store<std::uint16_t>(kHubSelected, kCreateGame);
        lead_out(1);   // (row CREATE GAME, as its row: hub_events -- LOBBY SELECT, its room, the room menu: create_begin)
        std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: chosen, to the lobby's room menu\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    // WHO CAN JOIN [was create_options' hook on the first options page's Prepare]: an invite's game Friends only, QUICK
    // MATCH's Anyone, a rematch the last game's; STREAMER MODE Friends only at first; else as last set -- then the names and
    // the options' rows (the pages' objects as their storage)
    void create_defaults() {
        const b3host::gaddr opts = online_create::kCreatePage;
        int who = -1;
        if (auto_create_ && !create_popup_) who = create_who_now();   // (onlscreens W21 / W22: online_room_rules.h)
        else if (!streamer_default_done_ && b3native::platform::online_streamer()) who = 1;
        streamer_default_done_ = true;
        if (who >= 0) b3host::store<std::uint32_t>(opts + 0x20, (b3host::load<std::uint32_t>(opts + 0x20) & ~0xFFu) | static_cast<std::uint32_t>(who));
        online_create::prepare_names();
        opts_page_ = opts;
        online_create::prepare(kGameOptionsPage, online_create::kParams, true);
        seats_to_page(kGameOptionsPage, true);   // (twoplayer: the game's count and its locks from the seats)
    }
    void create_begin() {
        const std::uint64_t v = platform::vblank_count();
        online_create::CreateDirect::enter();
        if (create_pending_) {   // createpopup: the player's own game, chosen on the hub (its block written by create_go): sent
            create_pending_ = false;
            std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: mode %d, made (no page: the lobby asked directly)\n", static_cast<unsigned long long>(v),
                         create_mode(kGameOptionsPage));
            create_send();
            return;
        }
        create_defaults();
        create_done_ = 0;
        std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: its pages not entered (the room menu's CREATE GAME taken)\n", static_cast<unsigned long long>(v));
        // (createpopup: the player's own game is chosen on the hub -- create_open_hub, create_go -- and sent above)
        if (rematch_ && have_last_q_) { create_continue(kGameOptionsPage, true); return; }   // a rematch: the last game, whatever its mode
        // QUICK MATCH's, an invite's: a race (a crash mode's game is the player's to choose: race instead)
        if (create_mode(kGameOptionsPage) != 0) {
            b3host::store<std::uint32_t>(kGameOptionsPage + 0x6E4, 0);
            create_region(kGameOptionsPage);
            create_build(kGameOptionsPage);
        }
        if (const char* l = std::getenv("B3NATIVE_ONLINE_TEST_LAPS"); l && *l)   // (checks: a shorter race, LAPS as the page's row)
            b3host::store<std::uint32_t>(kGameOptionsPage + 0x6F0, static_cast<std::uint32_t>(std::atoi(l)));
        test_mode(kGameOptionsPage);
        test_track(kGameOptionsPage);
        create_continue(kGameOptionsPage);
    }
    void create_send() {   // the block finished as the first options page's Cross and the creating page's Prepare would, then 'gcre'
        online_create::names_continue();
        const b3host::gaddr q = online_create::kParams;
        // [was game_create's hook on the creating page's Prepare] WHO CAN JOIN as chosen; the settings kept for a rematch;
        // a name left empty: the player's
        set_who(b3host::load<std::uint32_t>(online_create::kCreatePage + 0xE4) & 1);
        if (b3native::online_room::new_game_clears_chat(create_why_)) b3native::platform::online_room_chat_clear();   // (review: a new game, the same lobby: its own chat)
        if (!rematch_) {
            for (int i = 0; i < kQCount; ++i) last_q_[i] = b3host::load<std::uint32_t>(q + kQFields[i]);
            have_last_q_ = true;
        }
        std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME settings: mode %u track %08X %08X flags %08X %08X, %s\n",
                     static_cast<unsigned long long>(platform::vblank_count()), b3host::load<std::uint32_t>(q + 0x14), b3host::load<std::uint32_t>(q + 0xC),
                     b3host::load<std::uint32_t>(q + 0x20), b3host::load<std::uint32_t>(q + 0x18), b3host::load<std::uint32_t>(q + 0x1C),
                     friends_only_ ? "Friends only" : "Anyone");
        std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: %s\n", static_cast<unsigned long long>(platform::vblank_count()), friends_only_ ? "friends only" : "anyone can join");
        const b3host::gaddr name = b3host::load<std::uint32_t>(q) & 0x01FFFFFFu;
        if (!persona_.empty() && name && b3host::load<std::uint8_t>(name) == 0) {
            const std::string n = persona_.substr(0, 15);
            for (std::size_t i = 0; i < n.size(); ++i) b3host::store<std::uint8_t>(name + static_cast<b3host::gaddr>(i), static_cast<std::uint8_t>(n[i]));
            b3host::store<std::uint8_t>(name + static_cast<b3host::gaddr>(n.size()), 0);
        }
        create_run_.start(GuestArena::kOnlineCreate.address);
        create_running_ = true;
    }
    void create_run_frame() {
        if (!create_running_ || !create_run_.frame()) return;
        create_running_ = false;
        const std::uint64_t v = platform::vblank_count();
        if (create_run_.state() == online_create::CreateDirect::State::kDone) {
            std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: the game made and joined; car select\n", static_cast<unsigned long long>(v));
            // the room menu's components released [C ReleaseCurrentMenu 0x0030DD70] before car select's scene. Not the page
            // itself as a lead-out's end does it: released without its lead-out having run, car select's Prepare then
            // called a null function (pkgcheck 1, 2026-12-16)
            online_create::release_current_page("the room menu before CREATE's car select");
            set_scene(online_create::kCarSelectScene);
            return;
        }
        std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: the lobby refused it (error %d): the ONLINE page\n", static_cast<unsigned long long>(v), create_run_.error());
        create_since_ = 0;
        auto_create_ = false;
        create_popup_ = create_opened_ = create_go_ = false;
        invite_pending_ = quick_create_ = false;   // (no game made: no invite sent from a later room, friends' invites asked again)
        rematch_ = false;
        const std::uint32_t txt = b3host::call_guest<std::uint32_t>(0x0026CFC0u, online_create::kNet, create_run_.error());   // GetErrorString
        leave_to_hub();
        show_message(txt ? game_text(txt) : std::string());   // (GetErrorString gives a string id [C EGlobalStrings], not a text)
    }
    void create_back_step() {   // Back from the popup: each page's own Back, to the ONLINE page
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if ((b3host::load<std::uint32_t>(kPageState) & 0xFF) != 5 || cur == create_back_page_) return;
        if (cur == kHubPage || (create_edit_ && cur == kWaitingRoomPage)) { create_back_ = false; create_edit_ = false; return; }   // (GAME SETTINGS: the room)
        if (cur == kJoinPage) { create_back_page_ = cur; leave_to_hub(); return; }   // (the game list's own way back)
        if (cur == kGameOptionsPage || cur == kCreateOptionsPage || cur == kRoomMenuPage || cur == kLobbySelectPage) {
            create_back_page_ = cur;
            b3host::call_guest<void>(0x0030D500u, 0x01E90240u, 3, 0);   // StartLeadOutFore(Back)
        }
    }
    bool create_edit_ = false;   // (the ROOM's GAME SETTINGS: our CREATE popup editing the game it is in)
    void create_step() {
        create_run_frame();
        if (create_back_) { create_back_step(); return; }
        if (!create_since_ || !auto_create_) return;
        const std::uint64_t v = platform::vblank_count();
        if (popup_ == kCreatePopup) create_since_ = v;   // (the player choosing: no time limit)
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if (v - create_since_ > 1800 || ((cur == kCarSelectPage || cur == kWaitingRoomPage) && !create_edit_)) {
            if (v - create_since_ > 1800) {
                std::fprintf(stderr, "[online-ui] VBlank %llu: the game for the player: given up\n", static_cast<unsigned long long>(v));
                invite_pending_ = quick_create_ = false;   // (no game made: as the lobby's refusal)
            }
            create_since_ = 0;
            create_done_ = 0;
            auto_create_ = false;
            create_popup_ = create_opened_ = create_go_ = false;
            create_edit_ = false;
            return;
        }
        // perf: CREATE on our screen -- the block written and the lobby asked (no options page: its object is the rows'
        // storage); the room's GAME SETTINGS (create_edit_): the game's block written, the lobby state's SAVE steps
        if (create_running_ || b3host::load<std::uint8_t>(0x01E898F2u) != 0) return;
        // (createpopup: the player's own game's CREATE is create_go -- the block written there, sent at the room menu)
        if (create_edit_ && create_popup_ && !create_opened_ && !create_go_ && popup_ == kNoPopup) {   // GAME SETTINGS: our screen
            create_opened_ = true;
            open_popup(kCreatePopup);
            // (no heading of its own: it opens over the ROOM, whose heading -- the game's name -- stays the one heading; titled
            //  here, the game's heading said GAME SETTINGS under the ROOM's, both drawn the whole time it was open. Its panel
            //  says GAME SETTINGS)
            return;
        }
        if (create_popup_ && create_go_ && popup_ == kNoPopup && create_done_ != kGameOptionsPage && create_edit_) {
            create_done_ = kGameOptionsPage;
            create_edit_save();
        }
    }
    // the pages the Cross is pressed on besides CREATE GAME's options (opts_page_): the game's own, found in the checks
    static void room_options(const b3host::CallArgs& a, b3host::CallResult& r);
    static void room_options_input(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*room_options_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*room_options_input_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    // CREATE GAME's options page (CB3OnlineGameCreateOptionsPage: Prepare 0x399130 builds its rows; row 2 RANK LIMIT's
    // values are string ids at 0x4C99A0, four, stepped by Left / Right into +0xE4 [C func_00398850]): WHO CAN JOIN, Anyone /
    // Friends only (the four values: Anyone, Friends only, Anyone, Friends only; odd: friends only)
    static constexpr b3host::gaddr kCreateOptions = 0x00399130u, kRankValues = 0x004C99A0u;
    static void create_options(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*create_options_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    b3host::gaddr opts_page_ = 0;
    bool friends_only_ = false;   // (the platform's flag as last set by us: the log lines; online_friends_only() is the truth)
    b3native::online_room::WhoKnown who_known_;   // (onlscreens: set for her last game of her own -- made, or changed in the ROOM; forgotten as she joins another's)
    // WHO CAN JOIN set: the platform's flag (what the link admits, what the lobby lists), our copy, known
    void set_who(std::uint32_t friends_only) {
        friends_only_ = friends_only != 0;
        who_known_.set();
        b3native::platform::online_set_friends_only(friends_only_);
    }
    // why the game being made is made: set with the order to make it (review: no flag left set decides it)
    b3native::online_room::Why create_why_ = b3native::online_room::Why::kNone;
    // the order to make a game, with its reason; any other reason than a rematch ends a rematch left set
    // TAKEDOWNS (online RACE): the form's row, the host's choice this run (CREATE / SAVE send it; a game made for another
    // reason has its own: online_room_rules.h takedowns_for)
    bool create_takedowns_ = false;
    std::uint64_t room_up_at_ = 0;   // (the ROOM screen's last coming up: a Cross in its first half second not taken)
    void create_for(b3native::online_room::Why why) {
        create_why_ = why;
        if (const int k = b3native::online_room::takedowns_for(why); k >= 0) {
            // (checks only: B3NATIVE_ONLINE_TEST_TAKEDOWNS=1 -- QUICK MATCH's / an invite's game with Easier, as if the row chosen)
            const char* e = std::getenv("B3NATIVE_ONLINE_TEST_TAKEDOWNS");
            const bool test = e && *e == '1';
            if (test) std::fprintf(stderr, "[online-ui] VBlank %llu: TEST TAKEDOWNS: Easier (B3NATIVE_ONLINE_TEST_TAKEDOWNS)\n", static_cast<unsigned long long>(platform::vblank_count()));
            b3native::platform::online_set_takedowns(k != 0 || test);
        }
        if (why != b3native::online_room::Why::kRematch) rematch_ = rematch_car_ = false;
    }
    // WHO CAN JOIN for a game our own steps make now (1 Friends only, 0 Anyone): online_room_rules.h, by the reason given
    int create_who_now() const {
        const int w = b3native::online_room::who_for(create_why_, who_known_.known, b3native::platform::online_friends_only());
        return w < 0 ? 1 : w;   // (the form's own row is the player's: create_defaults asks only for our own steps)
    }
    static constexpr b3host::gaddr kGameCreate = 0x00327310u;  // CB3OnlineGameCreatePage::Prepare(page, params): params +0 its name
    static void game_create(const b3host::CallArgs& a, b3host::CallResult& r);
    void (*game_create_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*room_menu_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    int auto_step_ = 0;
    unsigned auto_row_ = 0;
    b3host::gaddr auto_from_ = 0;
    std::uint64_t auto_until_ = 0;
    std::string account_, password_, persona_;
    b3host::gaddr main_state_ = 0;   // the main menu's state record (seen when it is looked up)
    b3host::gaddr hub_state_ = 0;    // the ONLINE page's
    bool trace_ = false;
    std::uint64_t last_id_ = 0;
};

inline bool OnlineUi::install(HookTable& hooks) {
    // twoplayer: back from a session -- to ONLINE (the toast's words in a message there instead: the note taken)
    if (const char* n = std::getenv("B3NATIVE_TWO_PLAYER_NOTE"); n && *n && !account_.empty()) {
        namespace t = online_texts;
        const std::string note = n, code = note.substr(note.find(':') + 1);
        tp_back_ = true;
        if (note.rfind("go:", 0) != 0) {
            const t::T why = code == "noanswer" ? t::kTwoPlayerNoAnswer : code == "differs" ? t::kTwoPlayerDiffers
                           : code == "language" ? t::kTwoPlayerLanguage : code == "left" ? t::kTwoPlayerLeft
                           : code == "desync" ? t::kTwoPlayerDesync : t::kTwoPlayerLost;
            tp_back_msg_ = txf(note.rfind("end:", 0) == 0 ? t::kTwoPlayerEnded : t::kTwoPlayerFailed, tx(why));
        }
        b3io::setenv("B3NATIVE_TWO_PLAYER_NOTE", "");
        std::fprintf(stderr, "online_ui: back from a two-player session (%s): to the ONLINE page\n", note.c_str());
    }
    const char* t = std::getenv("B3NATIVE_ONLINE_TRACE_SCENES");
    trace_ = t && *t == '1';
    if (!hooks.has_row(kGetState) || !hooks.has_row(kOnlineBox) || !hooks.has_row(kMainMenuPage) || !hooks.has_row(kLoginState) ||
        !hooks.has_row(kNetConfigList) || !hooks.has_row(kMenuConfirm)) {
        std::fprintf(stderr, "online_ui: the online pages' functions are not native: the game's own pages\n");
        return false;
    }
    {   // (a host's PARAMS checked against the game's own track and crash stage lists -- 36 and 100 ids,
        //  kaB3HardCodedTrackList 0x004CC460 and kaB3HardCodedCrashStageList 0x004CAF50, as FindTrack / FindCrashStage
        //  walk them)
        std::vector<std::uint64_t> tracks, stages;
        for (b3host::gaddr i = 0; i < 36; ++i) tracks.push_back(b3host::load<std::uint64_t>(0x004CC460u + 8 * i));
        for (b3host::gaddr i = 0; i < 100; ++i) stages.push_back(b3host::load<std::uint64_t>(0x004CAF50u + 8 * i));
        b3native::online::set_params_tables(tracks, stages);
        std::uint64_t h = 1469598103934665603ull;   // (FNV-1a of both lists: the same on every copy, whatever its disc)
        for (const auto* v : {&tracks, &stages}) for (const std::uint64_t x : *v) for (int b = 0; b < 8; ++b) h = (h ^ ((x >> (8 * b)) & 0xFF)) * 1099511628211ull;
        std::fprintf(stderr, "online_ui: a host's PARAMS checked against %zu tracks and %zu crash stages (lists %016llx)\n",
                     tracks.size(), stages.size(), static_cast<unsigned long long>(h));
    }
    std::vector<Hook> specs = {{kGetState, HookLayer::kPort, &get_state, &get_state_}, {kOnlineBox, HookLayer::kPort, &box, &box_},
                               {kMainMenuPage, HookLayer::kPort, &main_menu, &main_menu_}, {kLoginState, HookLayer::kPort, &login_state, &login_state_},
                               {kNetConfigList, HookLayer::kPort, &net_config_list, &net_config_list_}, {kMenuConfirm, HookLayer::kPort, &menu_confirm, &menu_confirm_}};
    if (hooks.has_row(kFindGateway)) specs.push_back({kFindGateway, HookLayer::kPort, &find_gateway, nullptr});
    if (hooks.has_row(kPagesRender)) specs.push_back({kPagesRender, HookLayer::kPort, &pages_render, &pages_render_});
    if (hooks.has_row(kPagesUpdate)) specs.push_back({kPagesUpdate, HookLayer::kPort, &pages_update, &pages_update_});   // hubdirect: lead_out's event
    if (hooks.has_row(kGlobeRelease)) specs.push_back({kGlobeRelease, HookLayer::kPort, &globe_release, &globe_release_});   // (its row; the trace's too)
    if (globe_trace()) {   // (a trace only: each calls the game's own)
        if (hooks.has_row(kGlobeSpin)) specs.push_back({kGlobeSpin, HookLayer::kPort, &globe_spin, &globe_spin_});
        if (hooks.has_row(kGlobePrep)) specs.push_back({kGlobePrep, HookLayer::kPort, &globe_prep, &globe_prep_});
        if (hooks.has_row(kGlobeUpdate)) specs.push_back({kGlobeUpdate, HookLayer::kPort, &globe_update, &globe_update_});
        if (hooks.has_row(kGlobeObjPrepare)) specs.push_back({kGlobeObjPrepare, HookLayer::kPort, &globe_obj_prepare, &globe_obj_prepare_});
    }
    if (hooks.has_row(kResultsPageUpdate)) specs.push_back({kResultsPageUpdate, HookLayer::kPort, &results_page_update, &results_page_update_});
    if (hooks.has_row(kRaceLogicMessage)) specs.push_back({kRaceLogicMessage, HookLayer::kPort, &race_logic_message, &race_logic_message_});
    if (hooks.has_row(kJoinRefused)) specs.push_back({kJoinRefused, HookLayer::kPort, &join_refused, &join_refused_});
    if (hooks.has_row(kRaceStateEvent)) specs.push_back({kRaceStateEvent, HookLayer::kPort, &race_state_event, &race_state_event_});
    if (hooks.has_row(kMainMenuPrepare)) specs.push_back({kMainMenuPrepare, HookLayer::kPort, &main_menu_prepare, &main_menu_prepare_});
    if (hooks.has_row(kRoomUpdate)) specs.push_back({kRoomUpdate, HookLayer::kPort, &room_update, &room_update_});
    if (hooks.has_row(kRoomTable)) specs.push_back({kRoomTable, HookLayer::kPort, &room_table, &room_table_});
    if (hooks.has_row(kJoinList)) specs.push_back({kJoinList, HookLayer::kPort, &join_list, &join_list_});
    if (hooks.has_row(kJoinTable)) specs.push_back({kJoinTable, HookLayer::kPort, &join_table, &join_table_});
    if (hooks.has_row(kSetPrompts)) specs.push_back({kSetPrompts, HookLayer::kPort, &set_prompts_hook, &set_prompts_hook_});
    if (hooks.has_row(kLookup)) specs.push_back({kLookup, HookLayer::kPort, &lookup, &lookup_});
    if (hooks.has_row(kBoxAnswer)) specs.push_back({kBoxAnswer, HookLayer::kPort, &box_answer, &box_answer_});
    if (hooks.has_row(kHubPrepare) && hooks.has_row(kHubEvents) && hooks.has_row(kVSelectPrepare)) {
        specs.push_back({kHubPrepare, HookLayer::kPort, &hub_prepare, &hub_prepare_});
        specs.push_back({kHubEvents, HookLayer::kPort, &hub_events, &hub_events_});
        if (hooks.has_row(kHubUpdate)) specs.push_back({kHubUpdate, HookLayer::kPort, &hub_update, &hub_update_});
        if (hooks.has_row(kRoomMenu)) specs.push_back({kRoomMenu, HookLayer::kPort, &room_menu, &room_menu_});
        if (hooks.has_row(kGameCreate)) specs.push_back({kGameCreate, HookLayer::kPort, &game_create, &game_create_});
        if (hooks.has_row(kCreateOptions)) specs.push_back({kCreateOptions, HookLayer::kPort, &create_options, &create_options_});
        if (hooks.has_row(kJoinUpdate)) specs.push_back({kJoinUpdate, HookLayer::kPort, &join_update, &join_update_});
        if (hooks.has_row(kRoomOptions)) specs.push_back({kRoomOptions, HookLayer::kPort, &room_options, &room_options_});
        if (hooks.has_row(kRoomOptionsInput)) specs.push_back({kRoomOptionsInput, HookLayer::kPort, &room_options_input, &room_options_input_});
        if (hooks.has_row(kRoomList)) specs.push_back({kRoomList, HookLayer::kPort, &room_list_input, &room_list_input_});
        if (hooks.has_row(kKeyboardDone)) specs.push_back({kKeyboardDone, HookLayer::kPort, &keyboard_done_hook, &keyboard_done_});
        if (hooks.has_row(kJoinAction)) specs.push_back({kJoinAction, HookLayer::kPort, &join_action, &join_action_});
        if (hooks.has_row(kWaitingRoom)) specs.push_back({kWaitingRoom, HookLayer::kPort, &waiting_room, &waiting_room_});
    }
    std::string error;
    if (specs.empty() || !hooks.install("port:online_ui", specs, &error)) {
        std::fprintf(stderr, "online_ui: not installed (%s)\n", error.c_str());
        return false;
    }
    // the post-race setup's hook (its own install: never in the way of the rest) -- the stage trace's line, and RESULTS'
    // lead-out waits for it; not installed: said loudly (the lead-out then goes after 5 s without it)
    std::string e2 = "not a native row";
    if (!hooks.has_row(kPostRace) || !hooks.install("port:online_stage_trace", {{kPostRace, HookLayer::kPort, &post_race, &post_race_}}, &e2))
        std::fprintf(stderr, "online_ui: the post-race setup's hook NOT installed (%s): RESULTS' lead-out waits 5 s instead (CHECK)\n", e2.c_str());
    after_.install(hooks);   // perf: after a race without the UPDATE RANKINGS and award pages (online_after.h)
    instance() = this;
    b3native::online::set_invite_code_source([](bool* internet) { return instance()->invite_code(internet); });
    std::printf("online_ui: main menu ONLINE straight to the ONLINE page%s%s\n", account_.empty() ? " (no player name: a message to set one)" : "",
                trace_ ? "; tracing the menu's scenes" : "");
    return true;
}

inline void OnlineUi::get_state(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    const b3host::gaddr fsm = a.gpr[0].w[0] & 0x01FFFFFFu;
    std::uint64_t id = static_cast<std::uint64_t>(a.gpr[1].w[1]) << 32 | a.gpr[1].w[0];
    const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentState) & 0x01FFFFFFu;
    p->get_state_(a, r);
    if (fsm == kMenuFsm && id == kMainMenuId) p->main_state_ = r.v0.w[0] & 0x01FFFFFFu;
    if (fsm == kMenuFsm && id == kHubId) { p->signing_in_ = false; p->hub_state_ = r.v0.w[0] & 0x01FFFFFFu; }
    if (fsm == kMenuFsm && id == kMainMenuId && cur && cur == p->hub_state_)
        std::fprintf(stderr, "[online-ui] VBlank %llu: back to the main menu\n", static_cast<unsigned long long>(platform::vblank_count()));
    if (fsm == kMenuFsm && id == kMainMenuId && cur && cur != p->main_state_ && b3native::online::in_online_section()) {
        // (2026-12-23: the game's own lobby session too -- disconnected as a rejoin does from the hub: else its client
        //  went on pinging the lobby in the offline menus. First, while the link is open: a joiner's 'D' reaches its host)
        b3host::store<std::uint8_t>(0x01E6549Au, 0);
        b3host::call_guest<void>(0x0026CA00u, 0x01E32AE0u);
        b3native::platform::online_leave();   // (out of ONLINE: fast loading as set, the sockets closed)
        b3native::platform::online_drop_invites();   // (invites only while in ONLINE -- a rejoin's online_leave keeps them)
        p->have_last_car_ = false;            // (the raced car is this visit's: never carried into the next one's rematch)
        p->midload_words_.clear();            // (a host's words kept for a leave: this visit's only)
        p->friends_back_ = p->friends_opts_next_ = false;   // (FRIENDS to come back to: this visit's only)
        p->invite_pending_ = p->quick_create_ = false;   // (an invite or QUICK MATCH still to make: this visit's only)
        p->midload_title_.clear();
        std::fprintf(stderr, "[online-ui] VBlank %llu: out of ONLINE\n", static_cast<unsigned long long>(platform::vblank_count()));
        b3native::test_events::fire("online-out");   // (checks: keys from the main menu after each way out)
        p->link_fail_said_ = false;
        p->safety_net_menu_ = p->safety_net_hub_ = false;
        p->join_reset();
        if (p->joined_by_code_) {      // (ONLINE left after a join by code: this copy's own lobby next time)
            set_env("B3NATIVE_ONLINE_JOIN", "");
            set_env("B3NATIVE_ONLINE_HOST_KEY", "");
            set_env("B3NATIVE_ONLINE_INDEX", "");
            p->joined_by_code_ = false;
        }
    }
    if (fsm == kMenuFsm && id == kHubId && cur != (r.v0.w[0] & 0x01FFFFFFu)) {   // (braces: the line was logged at every lookup)
        instance()->stages_.mark("signed in (the ONLINE page)");
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ONLINE page\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    if (!p->trace_ || fsm != kMenuFsm || id == p->last_id_) return;
    p->last_id_ = id;
    const b3host::gaddr st = r.v0.w[0] & 0x01FFFFFFu;
    std::string fns;
    if (st) {
        const b3host::gaddr vt = b3host::load<std::uint32_t>(st) & 0x01FFFFFFu;
        for (unsigned k = 0; k < 8 && vt; ++k) {
            const b3host::gaddr f = b3host::load<std::uint32_t>(vt + 4 * k) & 0x01FFFFFFu;
            if (f) fns += " " + b3host::describe_function(f);
        }
    }
    std::fprintf(stderr, "[online-ui] VBlank %llu: scene %016llX -> state %08X:%s\n", static_cast<unsigned long long>(platform::vblank_count()),
                 static_cast<unsigned long long>(id), st, fns.c_str());
}

// the main menu page's input: the PAL notice ("European players ... a different television standard") does not apply to
// the port: marked as shown before the page reads the ONLINE row
inline void OnlineUi::main_menu(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
    const bool ready = !b3native::online::online_on();   // (online on demand: not turned on yet)
    // the ONLINE row as a normal row from the start (2026-12-13: never a console's no-adapter grey; online itself
    // still turned on only as ONLINE is picked, below) [C the main menu's rows: +0x18 + 8 * row, +4 its greyed flag]
    b3host::store<std::uint8_t>(self + 0x18 + 8 * 3 + 4, 0);
    if (p->tp_back_ && ready && !p->account_.empty()) {   // twoplayer: ONLINE as the player's pick does it, no press
        p->tp_back_ = false;
        b3host::store<std::int32_t>(self + 4, 3);   // (the row taken [C func_003181E0: self->field_4 = row; the flow reads it])
        b3host::store<std::uint8_t>(kPalShown, 1);
        b3native::platform::online_turn_on();
        b3native::platform::online_network_check(true);
        b3host::store<std::uint8_t>(kAdapter, 1);
        if (!p->quick_in_) p->quick_in_start("two-player: back to ONLINE", {kHubPage}, false, true);
        lead_out(0);   // (StartLeadOut's event 0, as the row's pick: applied at the page manager's next Update)
        std::fprintf(stderr, "[online-ui] VBlank %llu: two-player: back to ONLINE (online turned on; the main menu's ONLINE without a press)\n",
                     static_cast<unsigned long long>(platform::vblank_count()));
        r = b3host::CallResult{};
        r.v0.w[0] = 1;
        return;
    }
    if (!p->account_.empty()) {
        // (the PAL notice's flag only as ONLINE is picked: nothing else of the game's memory changes in an offline run)
        if (b3host::load<std::uint16_t>(self + 0x14) == 3 && b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0)
            b3host::store<std::uint8_t>(kPalShown, 1);
        // online on demand: picking ONLINE turns online on now (the run started as an offline one: no adapter, so the
        // row was greyed): the adapter, the row, the network's rows; fast loading off while in the ONLINE section
        if (ready && b3host::load<std::uint16_t>(self + 0x14) == 3 && b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {
            b3native::platform::online_turn_on();
            // (this computer's network address: players on its network can reach it; netstep7: kept to it while online,
            // the link and the game socket bound again when it changes)
            b3native::platform::online_network_check(true);
            b3host::store<std::uint8_t>(kAdapter, 1);
            b3host::store<std::uint8_t>(self + 0x18 + 8 * 3 + 4, 0);
            std::fprintf(stderr, "[online-ui] VBlank %llu: online turned on (main menu ONLINE)\n", static_cast<unsigned long long>(platform::vblank_count()));
            p->quick_in_start("main menu ONLINE", {}, true, true);
        } else if (!ready && !b3native::online::in_online_section() && b3host::load<std::uint16_t>(self + 0x14) == 3 &&
                   b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {
            b3native::online::set_in_online_section(true);   // (ONLINE again: real time again)
            p->quick_in_start("main menu ONLINE again", {}, true, true);
        }
        if (!ready && b3host::load<std::uint16_t>(self + 0x14) == 3) {   // (the row as it was turned on: a logout greys it again)
            b3host::store<std::uint8_t>(kAdapter, 1);
            b3host::store<std::uint8_t>(self + 0x18 + 8 * 3 + 4, 0);
        }
    } else if (b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {
        // no player name: ONLINE shows one message box (the game's own, as for a row it cannot take) saying where to set
        // it, and the main menu stays [C func_003181E0: a row it cannot take shows box 105 and waits in its state 2]
        const unsigned row = b3host::load<std::uint16_t>(self + 0x14);
        if (row == 3 && p->panel_.open && p->popup_ == kNoPopup) {   // (the port's panel, as every message)
            p->box_action_ = kNoAction;
            p->msg_popup(no_name_text(p->language_ ? p->language_() : std::string()), false, p->tx(online_texts::kSetNameTitle));
            std::fprintf(stderr, "[online-ui] VBlank %llu: no player name: the message to set one on the launcher's ONLINE page\n",
                         static_cast<unsigned long long>(platform::vblank_count()));
            r = b3host::CallResult{};
            return;
        }
        if (row == 3 && (ready || b3host::load<std::uint8_t>(self + 0x18 + 8 * row + 4) == 0)) {
            if (!p->no_name_at_)
                p->no_name_at_ = write_text(GuestArena::kOnlineUi.address, GuestArena::kOnlineUi.size, no_name_text(p->language_ ? p->language_() : std::string()));
            p->no_name_box_ = p->no_name_at_ != 0;
            OnlineBoxGuard::port_call(kOnlineBox, 0x01E898E8u, 2, 105, 15, 0);
            std::fprintf(stderr, "[online-ui] VBlank %llu: no player name: the message to set one on the launcher's ONLINE page\n",
                         static_cast<unsigned long long>(platform::vblank_count()));
            b3host::store<std::uint32_t>(self + 0x10, 2);
            r = b3host::CallResult{};
            r.v0.w[0] = 1;
            return;
        }
    }
    p->main_menu_(a, r);
}

// the login state: on entering it, its own automatic login is set up [C func_0034A4E0 / HandleConnectingEvents case 1 /
// HandleLoggingIntoServerEvents case 19: with +0xAC set, connected -> CB3OnlineLoginToLobbyPage::Prepare(+0x10 the
// account, +0x42 its password); logged in -> CB3OnlineSelectPersonaPage::Prepare(+0x74 the persona), which selects it at
// once]: the player's account and persona, so no account or persona page is shown
inline void OnlineUi::login_state(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (!p->account_.empty() && a.gpr[1].w[0] == 3) p->signing_in_ = true;   // (before: the Connecting page reads its texts on entry)
    p->login_state_(a, r);
    if (p->account_.empty() || a.gpr[1].w[0] != 3) return;
    const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
    auto put = [](b3host::gaddr at, const std::string& v, std::size_t max) {
        const std::size_t n = std::min(v.size(), max - 1);
        for (std::size_t i = 0; i < n; ++i) b3host::store<std::uint8_t>(at + static_cast<b3host::gaddr>(i), static_cast<std::uint8_t>(v[i]));
        b3host::store<std::uint8_t>(at + static_cast<b3host::gaddr>(n), 0);
    };
    put(self + 0x10, p->account_, 0x32);
    put(self + 0x42, p->password_, 0x32);
    put(self + 0x74, p->persona_, 0x20);
    b3host::store<std::uint8_t>(self + 0xAC, 1);
    p->signing_in_ = true;
    std::fprintf(stderr, "[online-ui] signing in as %s (persona %s)\n", p->account_.c_str(), p->persona_.c_str());
}

// the network settings list: the port has one setting (its own network), taken as a press of Cross on it would
inline void OnlineUi::net_config_list(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
    // the port's one setting taken as the page's own Cross does it, no press [C CB3OnlineSelNetConfigPage::Update 0x3464B0:
    // its row's config + 1 at +4, StartLeadOut(event 1)], when the page takes input and its row is a usable one
    const unsigned row = b3host::load<std::uint16_t>(self + 0x78);
    if (!p->account_.empty() && b3host::load<std::uint8_t>(self + 0x88) == 0 && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5 && row < 8 &&
        static_cast<int>(b3host::load<std::uint32_t>(self + 0x84)) != static_cast<int>(row) && b3host::load<std::uint8_t>(self + 0x38 + row) != 0) {
        b3host::store<std::uint32_t>(self + 4, static_cast<std::uint32_t>(static_cast<int>(static_cast<std::int8_t>(b3host::load<std::uint8_t>(self + 0x7C + row))) + 1));
        lead_out(1);
        r = b3host::CallResult{};
        return;
    }
    p->net_config_list_(a, r);
}
inline void OnlineUi::menu_confirm(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (p->auto_step_ && platform::vblank_count() > p->auto_until_) p->auto_step_ = 0;   // (a page that never came: given up)
    if (p->trace_ && p->auto_step_ == 2) {
        static int n = 0;
        if (n++ % 120 == 0)
            std::fprintf(stderr, "[online-ui] step 2 poll: state %08X page %08X\n", b3host::load<std::uint32_t>(kPageState), b3host::load<std::uint32_t>(kCurrentPage));
    }
    if (p->auto_step_ && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5) {
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if (cur && (cur != p->auto_from_ || p->auto_step_ == 2)) {   // (LOBBY SELECT and the room menu are one page: step 2 goes by its rows)
            // LOBBY SELECT: its room joined as the page's own Cross does it, no press [C CB3OnlineLobbySelectPage::Update 0x382FC0:
            // the selected row's room id at +4, JoinLobby (lobby vt+0xA0, 0x338260), its sub-state 2 (+0x178C) then waits
            // for the join (GetLobbyStatus 2) and leads out with event 1]
            constexpr b3host::gaddr kLobbySelect = 0x01E9C870u;
            if (p->auto_step_ == 1) {
                static b3host::gaddr said = 0;
                if (said != cur) { said = cur; std::fprintf(stderr, "[online-ui] VBlank %llu: step 1 on page %08X (rooms %d, sub-state %u)\n", static_cast<unsigned long long>(platform::vblank_count()), cur,
                                                            static_cast<int>(b3host::load<std::uint32_t>(cur + 0x1780)), b3host::load<std::uint8_t>(cur + 0x178C)); }
            }
            if (p->auto_step_ == 1 && cur == kLobbySelect && static_cast<int>(b3host::load<std::uint32_t>(kLobbySelect + 0x1780)) > 0 &&
                b3host::load<std::uint8_t>(kLobbySelect + 0x178C) == 1) {   // (1: its list, taking Cross)
                const unsigned row = b3host::load<std::uint16_t>(kLobbySelect + 0x177C);
                const std::uint32_t id = b3host::load<std::uint32_t>(kLobbySelect + row * 0x30 + 8);
                b3host::store<std::uint32_t>(kLobbySelect + 4, id);
                b3host::call_guest<void>(0x00338260u, 0x01E3CD44u, id, 0);
                b3host::store<std::uint8_t>(kLobbySelect + 0x178C, 2);
                p->auto_step_ = 2;
                p->auto_from_ = cur;
                instance()->stages_.mark("room joined");
                std::fprintf(stderr, "[online-ui] VBlank %llu: LOBBY SELECT: room %u joined (the page's own call)\n", static_cast<unsigned long long>(platform::vblank_count()), id);
                r = b3host::CallResult{};
                return;
            }
        }
    }
    const b3host::gaddr cur_page = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
    (void)cur_page;
    // (hubdirect, phase B: no Cross forced here any more -- the HUB screen's choice and a rejoin's FIND GAMES are direct calls)
    p->menu_confirm_(a, r);
}

// while signing in, every step reads as one: the title "CONNECTING" (85) and the line "ACCESSING NETWORK..." (88), in
// place of the steps' own (EA server, account, persona, ISP, DNAS)
inline void OnlineUi::lookup(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if ((a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == kScreenTitleId) {   // (our screen's header)
        r = b3host::CallResult{};
        r.v0.w[0] = write_text(GuestArena::kOnlineRoom.address + 0x180, 0x40, p->screen_title_, true);
        return;
    }
    if ((a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == 951 && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kWaitingRoomPage)
        p->leave_room("LEAVING THE GAME");   // (the room's own leave: from its box on, not drawn)
    if (p->profile_box_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == kProfileText) {   // MY PROFILE's words (as they are now)
        r = b3host::CallResult{};
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0x300, 0x280, p->box_text_.empty() ? p->profile_text() : p->box_text_, true);
        return;
    }
    if (p->no_name_box_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == 105) {   // the no-name box's words
        r = b3host::CallResult{};
        r.v0.w[0] = p->no_name_at_;
        return;
    }
    // the waiting room's line for the host (0xC03, "PRESS START BUTTON TO START GAME"): the bar has Start (no
    // console's wording)
    if (!p->account_.empty() && platform::online_in_section() && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == 0xC03) {
        r = b3host::CallResult{};
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0xD40, 0x80, p->tx(online_texts::kStartWhenIn), true);
        return;
    }
    if (p->room_prompts_ && !p->find_prompts_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && (a.gpr[1].w[0] == 0xC10 || a.gpr[1].w[0] == 0x152)) {   // the room's Triangle: Leave
        r = b3host::CallResult{};
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0xDC0, 0x40, p->tx(online_texts::kLeaveWord), true);
        return;
    }
    if (p->room_prompts_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == 0x158) {   // the room's Square: Copy code
        r = b3host::CallResult{};
        std::string w = p->find_prompts_ ? p->tx(online_texts::kRefreshWord) : p->tx(online_texts::kCopyCode);   // (as the bar's other words)
        for (std::size_t i = 1; i < w.size(); ++i) if (static_cast<unsigned char>(w[i]) < 0x80) w[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(w[i])));
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0xD00, 0x40, w, true);
        return;
    }
    // the ONLINE page's prompt bar (the design), while it is made (its Prepare, set_prompts): Logout (115) is Back
    // (the game's 338: Triangle leaves ONLINE), Buddies (3, on Circle) is Options (QUICK OPTIONS); FRIENDS' Cross (0x154,
    // Select) Invite or Join
    if (!p->account_.empty() && p->hub_prompts_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings &&
        (a.gpr[1].w[0] == 115 || a.gpr[1].w[0] == 3 || (a.gpr[1].w[0] == 0x154 && p->prompts_ == 0x1000024u && !p->cross_word_.empty()))) {
        if (a.gpr[1].w[0] == 115) {
            b3host::CallArgs b = a;
            b.gpr[1].w[0] = 338;
            p->lookup_(b, r);
            return;
        }
        r = b3host::CallResult{};
        r.v0.w[0] = a.gpr[1].w[0] == 3 ? write_text(GuestArena::kOnlineUi.address + 0x700, 0x80, p->tx(online_texts::kOptions), true)
                                       : write_text(GuestArena::kOnlineUi.address + 0xCC0, 0x40, p->cross_word_, true);
        return;
    }
    // the game's DISCONNECTED question (2868: "The EA server connection has timed out. Would you like to reconnect?") for a
    // joiner: its lobby is the host's (in the host's copy), so the host has left or cannot be reached: said as it is; its Yes
    // then back to this player's own ONLINE page (box_answer), not the host's lobby again. (The link's own view of the host
    // comes too late after a race: it is not ticked while racing, so the host's last packets are read only then.)
    if ((a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == 2868 && b3native::online::joining()) {
        if (!p->host_left_box_) std::fprintf(stderr, "online guard: mark leave host-left at VBlank %llu\n", static_cast<unsigned long long>(platform::vblank_count()));
        if (!p->host_left_box_) std::fprintf(stderr, "[online-ui] VBlank %llu: the host has left: its game and lobby are gone\n",
                                             static_cast<unsigned long long>(platform::vblank_count()));
        p->host_left_box_ = true;
        r = b3host::CallResult{};
        // (the reason, in the order the box guard's words take it -- online_screens.h lost_message: another version, another
        //  mod set, a kick (by whom), the host's "no new game", else the host left)
        online_screens::LostFacts f;
        f.version_line = p->version_text();   // (§7.2: refused: the host runs another version)
        f.mods = f.version_line.empty() ? b3native::platform::online_mods_refused() : std::string();   // (refused: another mod set: the host's names)
        f.own_mods = b3native::platform::online_mod_names();
        std::string by;
        f.kicked = b3native::platform::online_was_kicked(&by);
        f.kicker = by.substr(0, by.find('#'));
        f.host_done = b3native::platform::online_host_done();
        const std::string host = b3native::platform::online_host_name();
        f.host = host.substr(0, host.find('#'));
        const online_screens::Message m = online_screens::lost_message(f, false, b3native::platform::disc::language_text());
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0xE40, 0x1C0, m.line, true);   // (the region's end)
        return;
    }
    // CREATE GAME's info panel (its last words, 734): the Anyone line after them
    if (p->opts_prep_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == 734) {
        p->lookup_(a, r);
        std::string t;
        for (b3host::gaddr at = r.v0.w[0] & 0x01FFFFFFu; at; at += 2) {   // (the game's words: UTF-16, Latin-1 here)
            const std::uint16_t c = b3host::load<std::uint16_t>(at);
            if (!c || t.size() > 200) break;
            if (c < 0x80) t += static_cast<char>(c);
            else { t += static_cast<char>(0xC0 | (c >> 6)); t += static_cast<char>(0x80 | (c & 0x3F)); }
        }
        r = b3host::CallResult{};
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0xD00, 0x100, t + "\n" + p->tx(online_texts::kAnyoneNotice), true);
        return;
    }
    // the game's Buddies prompt (3) on the ONLINE section's other pages (the game list): Friends (its Circle: FRIENDS)
    if (!p->account_.empty() && !p->hub_prompts_ && platform::online_in_section() && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == 3) {
        r = b3host::CallResult{};
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0xE00, 0x40, p->tx(online_texts::kFriendsTitle), true);
        return;
    }
    // FRIENDS' Options on Square (0x158, the prompt set_prompts asks for)
    if (p->prompts_ == 0x1000024u && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == 0x158) {
        r = b3host::CallResult{};
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0xBC0, 0x40, p->tx(online_texts::kOptions), true);
        return;
    }
    // FRIENDS' title in place of the ONLINE page's (183)
    if (!p->title_.empty() && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == 183) {
        r = b3host::CallResult{};
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0xB40, 0x40, p->title_, true);
        return;
    }
    if (!p->account_.empty() && p->find_tabs_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == b3host::load<std::uint32_t>(0x004C55B0u + 3 * 4)) {
        r = b3host::CallResult{};   // (FIND GAMES' column header: TRACK in place of SERIES)
        r.v0.w[0] = write_text(GuestArena::kOnlineRoom.address + 0x140, 0x40, p->tx(online_texts::kTrackWord), true);
        return;
    }
    // the game list's "RETRIEVING LIST OF GAMES FROM EA SERVER" (95): no EA server here
    if (!p->account_.empty() && platform::online_in_section() && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == 95) {
        r = b3host::CallResult{};
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0xAC0, 0x80, p->tx(p->find_tabs_ ? online_texts::kFindTabsHint : online_texts::kRetrievingGames), true);
        return;
    }
    // CREATE GAME's options: RANK LIMIT (976) is WHO CAN JOIN, its values Anyone (979) / Friends only (980) [create_options]
    if (p->opts_page_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == p->opts_page_ &&
        (a.gpr[1].w[0] == 976 || a.gpr[1].w[0] == 979 || a.gpr[1].w[0] == 980)) {
        const std::uint32_t id = a.gpr[1].w[0];
        const unsigned k = id == 976 ? 0 : id == 979 ? 1 : 2;
        const online_texts::T kEn[3] = {online_texts::kWhoCanJoin, online_texts::kAnyone, online_texts::kFriendsOnly};
        r = b3host::CallResult{};
        r.v0.w[0] = write_text(GuestArena::kOnlineUi.address + 0x800 + 0x40 * k, 0x40, p->tx(kEn[k]), true);
        return;
    }
    if (p->signing_in_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings) {
        const std::uint32_t id = a.gpr[1].w[0];
        if (p->trace_) {   // (the texts the sign-in shows)
            static std::uint32_t last = ~0u;
            if (id != last) std::fprintf(stderr, "[online-ui] VBlank %llu: string %u\n", static_cast<unsigned long long>(platform::vblank_count()), id);
            last = id;
        }
        // titles: LOGGING IN 82, SELECT EA PERSONA 0x420, AUTHENTICATION 1070 -> CONNECTING 85; lines: CONNECTING TO ISP 86,
        // Initializing network adaptor 87, CONNECTING TO EA SERVER 89, LOGGING INTO EA SERVER 0x50, VERIFYING ACCOUNT 189,
        // SUBMITTING ACCOUNT NAME 190, AUTHENTICATING DNAS DATA 1071, the DNAS logo's notice 1072 -> ACCESSING NETWORK 88
        const std::uint32_t to = id == 82 || id == 0x420 || id == 1070 ? 85u
                                 : id == 86 || id == 87 || id == 89 || id == 0x50 || id == 189 || id == 190 || id == 1071 || id == 1072 ? 88u : id;
        if (to != id) {
            b3host::CallArgs b = a;
            b.gpr[1].w[0] = to;
            p->lookup_(b, r);
            return;
        }
    }
    p->lookup_(a, r);
}

// the ONLINE page's rows: the game's Prepare first (its title, globe, prompts, list), then the list again with seven rows
// from the port's table (the page's own row and count kept: its Update moves the row within the count; the table holds
// the texts). Texts: QUICK MATCH (3163), CREATE GAME (1068), RECORDS (94) are the game's; the others the port's.
inline void OnlineUi::hub_prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    p->title_.clear();   // (the page's own title: FRIENDS' gone with its list)
    p->prompts_ = 0;     // (and its own prompts)
    p->streamer_default_done_ = false;   // (the next CREATE GAME: streamer mode's Friends only again)
    if (!p->find_searching_) { p->find_tabs_ = false; p->find_tab_searching_ = false; }   // (FIND GAMES' tabs: its list's only)
    p->hub_prompts_ = true;
    p->hub_prepare_(a, r);
    p->hub_prompts_ = false;
    if (p->account_.empty()) return;
    const b3host::gaddr page = a.gpr[0].w[0] & 0x01FFFFFFu;
    const b3host::gaddr base = GuestArena::kOnlineUi.address;
    if (!p->hub_entries_) {
        const std::string lang = p->language_ ? p->language_() : std::string();
        auto own = [&](int k) -> std::string { return hub_word(static_cast<HubWord>(k), lang); };   // (online_ui_words.h)
        auto game = [](std::uint32_t id) { return b3host::call_guest<std::uint32_t>(kLookup, kStrings, id) & 0x01FFFFFFu; };
        b3host::gaddr text[kHubRows] = {};
        text[kQuickMatch] = game(3163);
        text[kCreateGame] = game(1068);
        text[kRecords] = game(94);
        text[kMainRows] = write_text(base + 0x8C0, 0x40, " ", true);   // (the 7th row object: blank on the main rows)
        const int owned[3] = {kFindGames, kJoinWithCode, kFriends};
        for (int k = 0; k < 3; ++k) {
            text[owned[k]] = write_text(base + 0x100 + 0x80 * k, 0x80, own(k));
            if (!text[owned[k]]) return;   // (the region in use: the game's rows)
        }
        const b3host::gaddr table = base + 0x600;
        for (int i = 0; i < kHubRows; ++i) {
            b3host::store<std::uint32_t>(table + 8 * i, text[i]);
            b3host::store<std::uint32_t>(table + 8 * i + 4, 0);
            p->main_text_[i] = text[i];
        }
        p->hub_entries_ = table;
    }
    for (int i = 0; i < kHubRows; ++i) b3host::store<std::uint32_t>(p->hub_entries_ + 8 * i, p->main_text_[i]);   // (the main rows: FRIENDS' gone)
    p->hub_mode_ = kMain;
    platform::online_set_my_state(0);
    // (the host on its ONLINE page makes no game: "no new game" -- every way there, a failed or given-up rematch, a
    //  guard's message, a Back, ends here; RESULTS' Leave says it earlier; its waiting room clears it)
    if (!b3native::online::joining()) platform::online_set_no_new_game(true);
    b3host::store<std::uint16_t>(page + 4, 0);
    b3host::store<std::uint16_t>(page + 6, kHubRows);
    release_list();   // (the game's Prepare above made its own list: released before ours)
    b3host::call_guest<void>(kVSelectPrepare, kVSelect, page + 4, p->hub_entries_, 640.0f);
    b3host::store<std::uint16_t>(page + 6, kMainRows);   // (7 row objects made; Up / Down within the 6 main rows)
    p->set_prompts(kHubPromptFlags);
}

// a row chosen on the ONLINE page: what it does, as the game's row (or event) it stands for [C HandleMainMenuEvents: event
// 1 with the row: 0 PLAY NOW, 2 LOBBY SELECT, 3 RECORDS, 4 NEWS; event 0x24: Buddies]
inline void OnlineUi::hub_events(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (p->rejoin_now_ && a.gpr[1].w[0] == 3) {   // (a friend's invite taken: the sign-in again, not the main menu)
        p->rejoin_scene();
        r = b3host::CallResult{};
        return;
    }
    if (p->account_.empty() || !p->hub_entries_ || a.gpr[1].w[0] != 1) { p->hub_events_(a, r); return; }
    const unsigned row = b3host::load<std::uint16_t>(kHubSelected);
    b3host::CallArgs b = a;
    unsigned game_row = 0;
    switch (row) {
    case kQuickMatch: game_row = 0; break;      // the game's PLAY NOW: a game anywhere, or one made
    case kCreateGame:                           // LOBBY SELECT, then (auto_step) its room and the room's CREATE GAME
    case kFindGames:                            // ... and the room's JOIN GAME (the game list)
        game_row = 2;
        // (createpopup: the player's own CREATE GAME comes here chosen -- create_go, its transit started, create_pending_ for
        //  the room menu's create_begin; its popup is opened on the hub, create_open_hub)
        if (!p->quick_in_) p->quick_in_start(row == kCreateGame ? "CREATE GAME" : "FIND GAMES", {row == kCreateGame ? kCreateOptionsPage : kJoinPage}, true, true);
        p->code_mode_ = false;
        p->code_add_ = false;
        p->auto_step_ = 1;
        p->auto_row_ = row == kCreateGame ? 0 : 1;
        p->auto_from_ = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        p->auto_until_ = platform::vblank_count() + 1800;
        if (p->trace_) std::fprintf(stderr, "[online-ui] step 1 set: page %08X state %08X\n", p->auto_from_, b3host::load<std::uint32_t>(kPageState));
        break;
    case kJoinWithCode:                         // the game list (as FIND GAMES), the keyboard over it (join_update)
        game_row = 2;
        p->auto_step_ = 1;
        p->auto_row_ = 1;
        p->auto_from_ = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        p->auto_until_ = platform::vblank_count() + 1800;
        p->code_mode_ = true;
        break;
    case kFriends: b.gpr[1].w[0] = 0x24; break; // the game's Buddies
    case kRecords: game_row = 3; break;
    default: break;
    }
    std::fprintf(stderr, "[online-ui] VBlank %llu: ONLINE page row %u\n", static_cast<unsigned long long>(platform::vblank_count()), row);
    // (left as the game's row: its LOBBY SELECT reads it again when its step completes; the page sets row 0 when it is
    // back)
    b3host::store<std::uint16_t>(kHubSelected, static_cast<std::uint16_t>(game_row));
    p->hub_events_(b, r);
}

inline void OnlineUi::box_answer(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (p->host_left_box_) {   // (2868 on a joiner: its answer first, whatever else is up)
        p->box_answer_(a, r);
        host_left_answer(r);
        return;
    }
    if (p->box_ok_once_) {   // (the sign-in failed: the port's popup answered OK: the game's own box, never drawn, answered so too,
        p->box_ok_once_ = false;   // and its page goes where the game sends it)
        p->box_answer_(a, r);
        r = b3host::CallResult{};
        r.v0.w[0] = p->last_box_type_ == 7 ? 4 : 0;
        return;
    }
    if (p->profile_box_) {   // MY PROFILE's No / a message's OK: the ONLINE page's "no" (its box hidden, its rows again)
        p->box_answer_(a, r);
        if (p->box_action_ != kNoAction && (r.v0.w[0] == 4 || r.v0.w[0] == 5)) {   // FRIENDS' questions: Yes does it
            const BoxAction act = p->box_action_;
            p->box_action_ = kNoAction;
            p->profile_box_ = false;
            p->box_text_.clear();
            if (r.v0.w[0] == 4) {
                if (act == kAddAction) b3native::platform::online_add_friend(p->box_player_);
                if (act == kRemoveAction) b3native::platform::online_remove_friend(p->box_player_.pub);
                const bool stale = act == kJoinInviteAction && !p->invite_ok(p->invite_from_ep_, p->invite_at_, p->box_player_);
                if (stale)   // (review: it no longer holds -- gone quietly, as a No)
                    std::fprintf(stderr, "[online-ui] VBlank %llu: an invite's Yes: it no longer holds (old, this game, INVITES off or no friend): not joined\n",
                                 static_cast<unsigned long long>(platform::vblank_count()));
                if ((act == kJoinInviteAction && !stale) || act == kJoinFriendAction) {   // a friend's invite taken, or a hosting friend joined:
                    p->rejoin_endpoint_ = act == kJoinInviteAction ? p->invite_from_ep_    // into its game (the reconnect, then its game list)
                                                                   : b3native::platform::online_friend_endpoint(p->box_player_.pub);
                    if (act == kJoinFriendAction && online_room::friend_join_on_yes(p->rejoin_endpoint_) == online_room::FriendJoin::kGameGone) {   // (the friend's game gone while the question was up: said, not joined)
                        std::fprintf(stderr, "[online-ui] VBlank %llu: Join's Yes: the friend's game is gone (no longer hosting): not joined\n", static_cast<unsigned long long>(platform::vblank_count()));
                        p->show_message(p->tx(online_texts::kGuardGameGone));
                        r.v0.w[0] = 5;   // (the game's box: as a No -- nothing of its own done)
                        return;
                    }
                    p->rejoin_key_ = b3native::online::fingerprint_hex(b3native::online::key_fingerprint(p->box_player_.pub));
                    p->auto_join_ = true;
                    p->hub_rejoin();
                    r.v0.w[0] = 0xD;
                    return;
                }
                if (act == kChangeNumberAction || act == kNewCodeAction) {   // MY PROFILE's: done, and said in a box
                    std::string said;
                    if (act == kChangeNumberAction) {
                        const std::uint16_t n = b3native::platform::online_change_number();
                        said = p->txf(online_texts::kNumberNow, b3native::online::number_text(n));
                    } else {
                        b3native::platform::online_new_code();
                        said = p->tx(online_texts::kNewCodeMade) + "\n" + p->my_code_text(false);
                    }
                    std::fprintf(stderr, "[online-ui] VBlank %llu: MY PROFILE: %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                                 act == kChangeNumberAction ? "a new number" : "a new code");
                    hide_box();
                    p->show_message(said);
                    r.v0.w[0] = 0xD;
                    return;
                }
                if (act == kQuickCreateAction) {   // QUICK MATCH found none: its last look, then a game made (or the one found joined)
                    hide_box();
                    p->quick_last_look(true);
                    r.v0.w[0] = 0xD;
                    return;
                }
                if (act == kInviteAction) {   // a game made for it first (Friends only), the invite sent once the waiting room is up
                    p->invite_pub_ = p->box_player_.pub;
                    p->invite_pending_ = true;
                    p->create_for(b3native::online_room::Why::kInvite);
                    p->auto_create_ = true;
                    p->create_since_ = platform::vblank_count();
                    hide_box();
                    p->show_list(kMain);
                    b3host::store<std::uint16_t>(kHubSelected, kCreateGame);
                    b3host::store<std::uint32_t>(kHubPage + 0x38, 1);
                    lead_out(1);   // (CREATE GAME, as its row: hub_events)
                    std::fprintf(stderr, "[online-ui] VBlank %llu: INVITE: a Friends only game made first\n", static_cast<unsigned long long>(platform::vblank_count()));
                    r.v0.w[0] = 0xD;
                    return;
                }
                if (act == kInviteAction) {
                    const std::string said = b3native::platform::online_invite(p->box_player_.pub);
                    hide_box();
                    p->show_message(said);
                    r.v0.w[0] = 0xD;
                    return;
                }
            }
            p->show_list(act == kAddAction ? kFriendsList : p->hub_mode_ == kRemoveList ? kFriendsList : p->hub_mode_, p->hub_mode_ == kProfileMenu);
            r.v0.w[0] = 5;
            return;
        }
        if (r.v0.w[0] == 0) {   // (its OK: a type-2 box answers 0 [C the RetrieveConfigs page's error box])
            p->profile_box_ = false;
            p->box_text_.clear();
            r.v0.w[0] = 5;
        }
        return;
    }
    if (p->logout_yes_) {
        p->logout_yes_ = false;
        r = b3host::CallResult{};
        r.v0.w[0] = 4;
        return;
    }
    p->box_answer_(a, r);
    host_left_answer(r);
}

// 2868's answer for a joiner whose host has gone (the guard's YES through the game, or the player's): this copy's own lobby
// from now on -- ahead of every other branch of box_answer (a message of ours up must not keep it: the kick's loop, step kick)
inline void OnlineUi::host_left_answer(const b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (p->host_left_box_ && (r.v0.w[0] == 4 || r.v0.w[0] == 5)) {   // the host gone: this copy's own lobby from now on
        p->host_left_box_ = false;
        // (the host that went: the one being joined -- 2868 is the game's own lobby connection, to B3NATIVE_ONLINE_JOIN)
        const char* je = std::getenv("B3NATIVE_ONLINE_JOIN");
        const std::string gone = je ? je : "";
        set_env("B3NATIVE_ONLINE_JOIN", "");
        set_env("B3NATIVE_ONLINE_HOST_KEY", "");
        set_env("B3NATIVE_ONLINE_INDEX", "");
        p->joined_by_code_ = false;
        // (every join still under way to that host goes with it: an invite or a code taken as the host left was still
        //  bound for its game list on the next hub -- FIND GAMES led out in this player's own lobby, its list asked for a
        //  game that is gone, the player held on the hidden list until the safety net. A join taken to another player
        //  since -- an invite or a code not yet signed in to (rejoin_endpoint_) -- stays; so does a game this player is
        //  making itself)
        const bool other = !p->rejoin_endpoint_.empty() && p->rejoin_endpoint_ != gone;
        if (p->rejoin_find_ || p->auto_join_ || (p->rejoin_now_ && !other))
            std::fprintf(stderr, "[online-ui] VBlank %llu: the host gone: the join under way to it dropped (find %d, rejoin %d, join %d)\n",
                         static_cast<unsigned long long>(platform::vblank_count()), int(p->rejoin_find_), int(p->rejoin_now_ && !other), int(p->auto_join_));
        if (other)
            std::fprintf(stderr, "[online-ui] VBlank %llu: the host gone: a join taken to another player kept (%s)\n",
                         static_cast<unsigned long long>(platform::vblank_count()), b3native::online::shorten_ips(p->rejoin_endpoint_).c_str());
        p->rejoin_find_ = p->auto_join_ = false;
        p->list_asked_ = false;
        if (!other) {
            p->rejoin_now_ = false;
            p->rejoin_endpoint_.clear();
        }
        if (r.v0.w[0] == 4) {   // Yes: the game's reconnect, now to this player's own lobby (ONLINE as entered from the main menu)
            b3native::platform::online_leave();
            b3native::online::set_in_online_section(true);
            // (a join's transit under way -- bound for car select or the ROOM -- now ends on this player's own ONLINE page:
            //  it ran out 30 s later, no HUB of ours meanwhile, every key dead -- the hub masher, step ik)
            if (p->quick_in_) p->quick_to_ = {kHubPage};
        }
        std::fprintf(stderr, "[online-ui] VBlank %llu: the host gone: %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                     r.v0.w[0] == 4 ? "back to this player's own ONLINE" : "to the main menu");
    }
}

// the game's own UPnP search for the router (four SSDP searches of 120 polls each, about 1000 VBlanks before the lobby
// connects): "no gateway" at once [C its state 9]. The port asks the router itself (port_map.h) when a game is hosted.
inline void OnlineUi::find_gateway(const b3host::CallArgs& a, b3host::CallResult& r) {
    b3host::store<std::uint32_t>((a.gpr[0].w[0] & 0x01FFFFFFu) + 0x598, 9);
    r = b3host::CallResult{};
    r.v0.w[0] = 9;
}

// the ONLINE page's input: MY PROFILE opens over the page (a box), not as a page change [C CB3OnlineMenuPage::Update:
// Cross in its state 1 leads out with event 1; its state 2 waits for a box's answer]
// hubdirect (phase B): what a main row does when chosen -- the HUB screen's choice (screen_frame) and the page's own Cross
// (hub_update) both call it: QUICK MATCH public games (not the game's PLAY NOW: its own lobby only); FIND GAMES the game
// list at once, ALL (its tabs on L1 / R1 there); JOIN WITH CODE the port's code keypad over this page (the panel open:
// else the game's way, hub_events); FRIENDS its list; RECORDS this player's own online history (head to head, friends
// first: not the game's EA boards, none here). FESelect as each did on the Cross. false: a row of the game's (CREATE GAME)
inline bool OnlineUi::hub_choose(unsigned row) {
    switch (row) {
    case kQuickMatch: fe_select(); quick_start(); return true;
    case kFindGames:
        fe_select();
        find_tab_ = 0;
        find_tabs_ = true;
        find_start(find_sources(0));
        return true;
    case kJoinWithCode:
        if (!panel_.open) return false;
        fe_select();
        open_keypad(false);
        return true;
    case kFriends: fe_select(); page_ = 0; show_list(kFriendsList); return true;
    case kRecords: fe_select(); show_list(kRecordsList); return true;
    default: return false;
    }
}

inline void OnlineUi::hub_update(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    const b3host::gaddr page = a.gpr[0].w[0] & 0x01FFFFFFu;
    // (2026-12-24: a card only on a hub settled a second, no transit under way -- an invite held through a race was ready
    //  the frame the hub was prepared, its join's lead-out started over the after-race pages' own: a crash in the page
    //  manager; and the host's words, said first, then the card)
    const bool hub_up = !p->account_.empty() && p->hub_entries_ && b3host::load<std::uint32_t>(page + 0x38) == 1 && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5;
    if (!hub_up || p->quick_in_) p->hub_settled_at_ = 0;
    else if (!p->hub_settled_at_) p->hub_settled_at_ = platform::vblank_count();
    // (checks, --strict: B3NATIVE_ONLINE_TEST_CARD_AT_ONCE=1 -- no settle wait: a card on the hub's first frame, to trace
    //  the page change it starts)
    static const bool card_at_once = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_CARD_AT_ONCE"); return e && *e == '1'; }();
    if (hub_up && p->hub_settled_at_ && platform::vblank_count() >= p->hub_settled_at_ + (card_at_once ? 0 : 60)) {
        p->version_note_frame();   // (an invite across versions: its words, on the hub too)
        if (!p->profile_box_ && p->hub_mode_ == kMain && !p->invite_pending_ && !p->auto_create_ && (p->popup_ == kNoPopup || p->popup_ == kScreenPopup)) {   // a friend's invite: asked
            platform::OnlinePlayer from;
            std::string ep;
            bool got = false;
            if (p->screen_invite_) {   // (one taken while the HUB screen was up: asked now that it has closed)
                if (p->popup_ != kNoPopup) { p->hub_update_(a, r); return; }
                from = p->screen_invite_from_;
                ep = p->screen_invite_ep_;
                p->screen_invite_ = false;
                got = true;
            } else if (b3native::platform::online_take_invite(&from, &ep)) {
                got = true;
                if (p->popup_ == kScreenPopup) {   // (the HUB screen up: it closes first -- not opened again for a moment -- then the question)
                    p->screen_invite_ = true;
                    p->screen_invite_from_ = from;
                    p->screen_invite_ep_ = ep;
                    p->screen_wait_ = platform::vblank_count() + 30;
                    if (p->panel_.close) p->panel_.close();
                    p->hub_update_(a, r);
                    return;
                }
            }
            if (got) {   // (its endpoint goes with its question -- never over the one an open question holds)
                if (const char* ta = std::getenv("B3NATIVE_ONLINE_TEST_ACCEPT"); ta && *ta == '1') {   // (checks: the popup's Join, at once)
                    std::fprintf(stderr, "[online-ui] VBlank %llu: an invite from %s: joined (checks)\n", static_cast<unsigned long long>(platform::vblank_count()),
                                 b3native::online::display_name(from.name, from.number).c_str());
                    p->rejoin_endpoint_ = ep;
                    p->rejoin_key_ = b3native::online::fingerprint_hex(b3native::online::key_fingerprint(from.pub));
                    p->auto_join_ = true;
                    p->hub_rejoin();
                    r = b3host::CallResult{};
                    return;
                }
                p->ask(p->txf(online_texts::kInvitesYou, from.name.empty() ? std::string("Player") : from.name), kJoinInviteAction, from, ep);
                std::fprintf(stderr, "[online-ui] VBlank %llu: an invite from %s (%s)\n", static_cast<unsigned long long>(platform::vblank_count()),
                             b3native::online::display_name(from.name, from.number).c_str(), b3native::online::shorten_ips(ep).c_str());
                r = b3host::CallResult{};
                return;
            }
        }
        if (p->hub_mode_ == kFriendsList && !p->profile_box_) {   // the Cross prompt: Join on a friend hosting, else Invite
            const unsigned sel = b3host::load<std::uint16_t>(page + 4);
            const bool join = sel < p->list_.size() && p->list_[sel].state == 4;
            const std::string word = p->list_.empty() ? std::string() : p->tx(join ? online_texts::kJoinWord : online_texts::kInviteWord);
            if (word != p->cross_word_) {
                p->cross_word_ = word;
                p->prompts_ = 1;   // (made again: set_prompts compares the flags)
                p->set_prompts(0x1000024u);
            }
        }
        if (p->hub_mode_ == kFriendsList && !p->profile_box_ && p->popup_ == kNoPopup && platform::vblank_count() >= p->list_refresh_) {
            p->list_refresh_ = platform::vblank_count() + 120;
            p->show_list(kFriendsList, true);
        }
        if (p->hub_mode_ != kMain) {   // FRIENDS' lists: Cross a row, Back the main rows (or FRIENDS' own), Up / Down the page's
            if (b3host::call_guest<int>(0x0022CF60u, 0x004F50C0u, 0) != 0) {
                OnlineBoxGuard::port_call(0x002852A0u, 0x01E7A800u);   // FEBack: one level up
                const HubMode up = p->hub_mode_ == kFriendsList || p->hub_mode_ == kProfileMenu || p->hub_mode_ == kFindMenu || p->hub_mode_ == kRecordsList
                                       ? kMain : kFriendsList;
                p->main_row_ = p->hub_mode_ == kFindMenu ? kFindGames : p->hub_mode_ == kRecordsList ? kRecords : kFriends;   // (the row left)
                p->show_list(up);
                p->main_row_ = kFriends;
                r = b3host::CallResult{};
                return;
            }
            if (p->hub_mode_ == kFriendsList && b3host::call_guest<int>(0x0022CCE0u, 0x004F50C0u, 0) != 0) {   // Square [C GetMenuBuddies:
                p->fe_select();   // the DualShock's control 1, the car page's paint]: Options
                p->open_popup(kFriendsPopup);
                r = b3host::CallResult{};
                return;
            }
            if (b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {
                p->fe_select();   // FESelect
                p->list_confirm(b3host::load<std::uint16_t>(page + 4));
                r = b3host::CallResult{};
                return;
            }
            if (b3host::call_guest<int>(0x0022CBE0u, 0x004F50C0u, 0) != 0) { r = b3host::CallResult{}; return; }   // (Circle: nothing here)
            if (p->hub_mode_ == kFriendsList || p->hub_mode_ == kRemoveList) {   // Left / Right: FRIENDS' pages
                const bool left = b3host::call_guest<int>(0x0022CDE0u, 0x004F50C0u, 0) != 0;
                const bool right = !left && b3host::call_guest<int>(0x0022CD60u, 0x004F50C0u, 0) != 0;
                if (left || right) {
                    const int n = static_cast<int>(b3native::platform::online_friends().size());
                    const int per = p->hub_mode_ == kRemoveList ? 7 : kShownFriends;
                    const int pages = std::max(1, (n + per - 1) / per);
                    if (pages > 1) {
                        p->page_ = (p->page_ + (right ? 1 : pages - 1)) % pages;
                        OnlineBoxGuard::port_call(0x002853F0u, 0x01E7A800u, 1);   // FEVerticalMove
                        p->show_list(p->hub_mode_, false);
                    }
                    r = b3host::CallResult{};
                    return;
                }
            }
        } else if (b3host::load<std::uint16_t>(page + 4) == kJoinWithCode && p->panel_.open && b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {
            p->hub_choose(kJoinWithCode);   // JOIN WITH CODE (hubdirect: hub_choose)
            r = b3host::CallResult{};
            return;
        } else if (b3host::load<std::uint16_t>(page + 4) == kFindGames && b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {   // FIND GAMES
            p->hub_choose(kFindGames);
            r = b3host::CallResult{};
            return;
        } else if (b3host::load<std::uint16_t>(page + 4) == kFriends && b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {   // FRIENDS
            p->hub_choose(kFriends);
            r = b3host::CallResult{};
            return;
        } else if (b3host::call_guest<int>(0x0022CBE0u, 0x004F50C0u, 0) != 0) {   // Circle (the game's Buddies): QUICK OPTIONS
            p->fe_select();
            p->open_popup(kQuickPopup);
            r = b3host::CallResult{};
            return;
        }
    }
    if (p->quick_searching_) p->quick_frame();
    if (p->find_searching_) {   // FIND GAMES: the search over (or its box's OK: cancelled): the game's list, with what was found
        if (!p->profile_box_) {
            p->find_searching_ = false;
            b3native::platform::online_public_stop();
            std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES: cancelled\n", static_cast<unsigned long long>(platform::vblank_count()));
        } else if (b3native::platform::online_public_status() != 0) {
            p->find_searching_ = false;
            const int n = b3native::platform::online_public_list();
            p->close_msg();
            p->profile_box_ = false;
            p->box_text_.clear();
            std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES: %d open games: the game list\n", static_cast<unsigned long long>(platform::vblank_count()), n);
            p->main_row_ = kFindGames;
            p->show_list(kMain);
            p->main_row_ = kFriends;
            b3host::store<std::uint16_t>(kHubSelected, kFindGames);
            b3host::store<std::uint32_t>(kHubPage + 0x38, 1);
            lead_out(1);   // (FIND GAMES, as its row: hub_events: the room's game list)
            p->quick_in_start("FIND GAMES", {kJoinPage}, true, true);
            r = b3host::CallResult{};
            return;
        }
    }
    if (p->hub_friends_after_ && !p->profile_box_ && b3host::load<std::uint32_t>(page + 0x38) == 1 && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5) {
        p->hub_friends_after_ = false;   // (the game list's Circle: FRIENDS)
        p->page_ = 0;
        p->show_list(kFriendsList);
    }
    if (!p->account_.empty() && p->hub_entries_ && b3host::load<std::uint32_t>(page + 0x38) == 1 && p->hub_mode_ == kMain && !p->profile_box_ &&
        b3host::load<std::uint16_t>(page + 4) == kQuickMatch && b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {
        p->hub_choose(kQuickMatch);   // QUICK MATCH (hubdirect: hub_choose)
        r = b3host::CallResult{};
        return;
    }
    if (!p->account_.empty() && p->hub_entries_ && b3host::load<std::uint32_t>(page + 0x38) == 1 && p->hub_mode_ == kMain &&
        b3host::load<std::uint16_t>(page + 4) == kRecords && b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {
        p->hub_choose(kRecords);   // RECORDS (hubdirect: hub_choose)
        r = b3host::CallResult{};
        return;
    }
    if (!p->account_.empty() && p->hub_entries_ && !p->profile_box_ && b3host::load<std::uint32_t>(page + 0x38) == 1 &&
        (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5) {   // a new number taken in a clash: said once (before all else)
        const std::string n = b3native::platform::online_take_notice();
        if (!n.empty()) {
            p->show_message(p->txf(online_texts::kNumberClash, n));
            p->hub_update_(a, r);
            return;
        }
    }
    if (!p->after_hub_message_.empty() && !p->profile_box_ && b3host::load<std::uint32_t>(page + 0x38) == 1 && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5) {
        if (p->after_hub_friends_) p->show_list(kFriendsList);   // (back from ADD BY CODE: FRIENDS, and what happened)
        p->after_hub_friends_ = false;
        p->show_message(p->after_hub_message_, p->after_hub_title_);
        p->after_hub_message_.clear();
        p->after_hub_title_.clear();
        p->hub_update_(a, r);
        return;
    }
    if (p->rejoin_find_ && !p->profile_box_ && b3host::load<std::uint32_t>(page + 0x38) == 1 && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5) {
        // hubdirect (phase B): in the host's lobby, its game list as FIND GAMES -- the event the page's Cross leads out with,
        // under the same check, no Cross forced [C CB3OnlineMenuPage::Update 0x323740: GetMenuConfirm and the lobby's
        // slot 0x14 (D_01E3CD44), StartLeadOut(1); hub_events takes row FIND GAMES]; the lobby not ready: again next update
        const b3host::gaddr lobby = 0x01E3CD44u, vt = b3host::load<std::uint32_t>(lobby) & 0x01FFFFFFu;
        if (vt && b3host::call_guest<int>(b3host::load<std::uint32_t>(vt + 0x14) & 0x01FFFFFFu, lobby) != 0) {
            p->rejoin_find_ = false;
            b3host::store<std::uint16_t>(page + 4, kFindGames);
            lead_out(1);
        }
    }
    if (p->profile_box_ && !p->profile_final_ && p->job_) {   // the check done: the box shown again with its result
        bool done;
        { std::lock_guard<std::mutex> lk(p->job_->m); done = p->job_->done; }
        if (done) {   // (the first box hidden first, as the game does between its boxes: its slot 0xC)
            p->profile_final_ = true;
            hide_box();
            OnlineBoxGuard::port_call(kOnlineBox, 0x01E898E8u, 2, kProfileText, 15, 0);   // (OK: MY PROFILE's rows do the rest)
        }
    }
    p->hub_update_(a, r);
}

// the room menu (step 2): its CREATE GAME (row 0) or JOIN GAME (row 1) taken as its Cross does [C func_00397FA0: rows 0
// and 1 lead out with event 1; the state reads the row] (its Cross is read through the input class directly, past
// dispatch, so it is taken here)
inline void OnlineUi::room_menu(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (p->auto_step_ == 2 && platform::vblank_count() <= p->auto_until_ && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5) {
        const b3host::gaddr page = a.gpr[0].w[0] & 0x01FFFFFFu;
        b3host::store<std::uint16_t>(page + 0x2C, static_cast<std::uint16_t>(p->auto_row_));
        p->auto_step_ = 0;
        std::fprintf(stderr, "[online-ui] VBlank %llu: %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                     p->auto_row_ ? "the game list" : "the game's CREATE GAME");
        if (p->auto_row_ == 0) p->create_begin();   // perf: CREATE GAME's state and pages not entered (create_begin)
        else lead_out(1);
        r = b3host::CallResult{};
        return;
    }
    if (p->popup_ == kCreatePopup || p->create_running_ || (p->create_popup_ && p->create_go_)) { r = b3host::CallResult{}; return; }   // (perf: ours over it)
    p->room_menu_(a, r);
}

// the game being made: a name left empty is the player's name (the waiting room's title, the game lists' host)
inline void OnlineUi::create_options(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (!p->account_.empty()) {
        static const std::uint32_t kValues[4] = {979, 980, 979, 980};
        for (int i = 0; i < 4; ++i) b3host::store<std::uint32_t>(kRankValues + 4 * i, kValues[i]);
        p->opts_page_ = a.gpr[0].w[0] & 0x01FFFFFFu;
    }
    p->opts_prep_ = true;   // (its info panel: the Anyone line after the game's words, lookup)
    p->create_options_(a, r);
    p->opts_prep_ = false;
    // WHO CAN JOIN: an invite's game Friends only, QUICK MATCH's Anyone; STREAMER MODE: Friends only at first (the player can
    // still choose Anyone); else as last set. (Continue taken by menu_confirm for the made ones)
    int who = -1;
    if (p->auto_create_ && !p->create_popup_) who = p->create_who_now();   // (a rematch: the last game's as it stands now)
    else if (!p->account_.empty() && !p->streamer_default_done_ && b3native::platform::online_streamer()) who = 1;
    p->streamer_default_done_ = true;
    if (who >= 0) {
        b3host::store<std::uint32_t>(p->opts_page_ + 0xE4, static_cast<std::uint32_t>(who));
        b3host::call_guest<void>(0x003BC5B0u, 0x01E8961Cu, 2, static_cast<std::uint32_t>(who));   // SetOptionText(row 2, value)
    }
}

inline void OnlineUi::game_create(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (p->opts_page_) {   // WHO CAN JOIN as chosen (the options page's row 2: odd, friends only)
        p->set_who(b3host::load<std::uint32_t>(p->opts_page_ + 0xE4) & 1);
        {   // (the rematch's check: the game's settings as sent -- the options page's settings block: mode, track, laps and flags)
            const b3host::gaddr q = b3host::load<std::uint32_t>(0x01EA0070u + 0xF0u) & 0x01FFFFFFu;
            if (q && !p->rematch_) {   // (the player's own game: kept for a rematch, as sent)
                for (int i = 0; i < kQCount; ++i) p->last_q_[i] = b3host::load<std::uint32_t>(q + kQFields[i]);
                p->have_last_q_ = true;
            }
            if (q)
                std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME settings: mode %u track %08X %08X flags %08X %08X, %s\n",
                             static_cast<unsigned long long>(platform::vblank_count()), b3host::load<std::uint32_t>(q + 0x14), b3host::load<std::uint32_t>(q + 0xC),
                             b3host::load<std::uint32_t>(q + 0x20), b3host::load<std::uint32_t>(q + 0x18), b3host::load<std::uint32_t>(q + 0x1C),
                             p->friends_only_ ? "Friends only" : "Anyone");
        }
        std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: %s\n", static_cast<unsigned long long>(platform::vblank_count()), p->friends_only_ ? "friends only" : "anyone can join");
    }
    const b3host::gaddr params = a.gpr[1].w[0] & 0x01FFFFFFu;
    const b3host::gaddr name = params ? b3host::load<std::uint32_t>(params) & 0x01FFFFFFu : 0;
    if (!p->persona_.empty() && name && b3host::load<std::uint8_t>(name) == 0) {
        const std::string n = p->persona_.substr(0, 15);   // (the player's name: the number only where names clash)
        for (std::size_t i = 0; i < n.size(); ++i) b3host::store<std::uint8_t>(name + static_cast<b3host::gaddr>(i), static_cast<std::uint8_t>(n[i]));
        b3host::store<std::uint8_t>(name + static_cast<b3host::gaddr>(n.size()), 0);
    }
    p->game_create_(a, r);
}

inline void OnlineUi::waiting_room(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    p->waiting_room_(a, r);
    if (p->account_.empty()) return;
    platform::online_waiting_room();
    platform::online_set_my_state(1);
    platform::online_set_no_new_game(false);   // (a new game of the host's: "no new game" cleared)
    p->auto_create_ = false;   // (its room: no more Continue pressed)
    p->quick_create_ = false;
    p->create_since_ = 0;
    if (p->invite_pending_) {   // the invite's game is up: the invite sent (or why not, in the chat)
        p->invite_pending_ = false;
        std::string name = "Player";
        for (const auto& f : platform::online_friends()) if (f.pub == p->invite_pub_ && !f.name.empty()) name = f.name;
        const bool sent = platform::online_send_invite(p->invite_pub_);
        if (!sent) platform::online_refresh_friends();
        if (sent) p->invite_wait(name);
        platform::online_say_in_room(p->txf(sent ? online_texts::kInviteSent : online_texts::kNotOnline, name));
    }
}

inline void OnlineUi::set_env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    if (*value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

// JOIN WITH CODE's keyboard over the game list: its letters and digits (the code's dashes are optional), its line empty
// (or, in the tours, the code as typed); the words above it in the page's text panel [C the page's func_00351E40 call]
inline void OnlineUi::open_keyboard(const std::string& title) {
    b3host::call_guest<void>(0x00350F80u, kKeyboard, 1, 0);                 // Show(true, false)
    b3host::call_guest<void>(0x0034CED0u, kKeyboard, 3160u);                 // SetAllowableCharacters (letters, digits)
    b3host::store<std::uint32_t>(kKeyboardMax, 60);   // (its line holds 64: a pasted "Invite code: ..." fits)
    const char* typed = std::getenv("B3NATIVE_ONLINE_UI_TYPED");
    const b3host::gaddr line = write_text(GuestArena::kOnlineUi.address + 0x780, 0x80, typed ? std::string(typed).substr(0, 60) : std::string(), true);
    b3host::call_guest<void>(0x0034CEF0u, kKeyboard, line, 0);               // SetDisplayText (the line's text, not a hint)
    keyboard_title(title);
}

inline void OnlineUi::keyboard_title(const std::string& title) {
    const b3host::gaddr t = write_text(GuestArena::kOnlineUi.address + 0x640, 0xC0, title, true);
    if (b3host::load<std::uint8_t>(0x01E8D4BAu) != 0) {   // (the panel's words before: hidden first, as the page does)
        const b3host::gaddr vt = b3host::load<std::uint32_t>(0x01E8D4B0u) & 0x01FFFFFFu;
        b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0xC) & 0x01FFFFFFu, 0x01E8D4B0u);
    }
    b3host::call_guest<void>(0x0031B770u, 0x01E89788u, t, 0, 0, 80.0f);   // (and the help bar)
    b3host::call_guest<int>(0x00351E40u, 0x01E8D4B0u, 0x004C5540u, 0x004C5548u, 0x004C5550u, 0x004C5558u, 0x004C5560u, t, 3, 1, 103, 0, 32.0f, 496.0f);
}

inline void OnlineUi::join_update(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    const b3host::gaddr page = a.gpr[0].w[0] & 0x01FFFFFFu;
    if (!p->code_kb_ && !p->auto_join_) p->find_tabs_frame(page);
    // quick win 4: a join of a known game (an invite, a code, a rematch, a pick) asks for the list at once -- the page
    // fetches it only when its counter (+0x1B00) reaches 0x3D, ~2 s after it opens [C BuildListOfGames 0x329330; the
    // page's own scroll sets it to 0x3D for an immediate fetch]: set once per page, while nothing is listed yet
    if (p->auto_join_ && !p->list_asked_ && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5 &&
        static_cast<int>(b3host::load<std::uint32_t>(page + 0x1B0C)) <= 0 && static_cast<int>(b3host::load<std::uint32_t>(page + 0x1B00)) < 0x3D) {
        b3host::store<std::uint32_t>(page + 0x1B00, 0x3D);
        p->list_asked_ = true;
        p->join_answers_at_ask_ = b3native::platform::online_list_answers();
        p->join_empty_stage_ = 0;
        std::fprintf(stderr, "[online-ui] VBlank %llu: the game list asked for at once (a known game to join)\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    if (!p->auto_join_) p->list_asked_ = false;
    if (p->join_refused_pending_) {   // (the lobby refused the join: join_refused)
        const bool ours = p->join_sent_ && b3native::online::joining();
        const std::string words = p->join_refused_words_;
        p->join_reset();
        if (ours) {
            p->after_hub_message_ = words;
            p->after_hub_title_.clear();
            p->auto_join_ = false;
            p->after_race_ = p->rematch_ = p->rematch_waiting_ = false;   // (a rematch's join refused: no more search)
            p->auto_step_ = 0;   // (its JOIN GAME step not pressed on a later page)
            p->join_empty_since_ = 0;
            p->join_empty_stage_ = 0;
            p->join_ended("refused by the lobby");
            return;
        }
    }
    // (2026-12-23: a join whose game is no longer there -- its host saying "no new game", or a list that really came empty,
    //  5 s, asked once more and empty again: this player's own lobby, the game-gone words. No answer at all: the
    //  transit's own limit. A rematch's search has its own wait)
    {
        const std::uint64_t v = platform::vblank_count();
        if (p->auto_join_ && !p->rematch_ && p->quick_in_ && p->list_asked_ && b3native::online::joining() &&
            (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5 && static_cast<int>(b3host::load<std::uint32_t>(page + 0x1B0C)) <= 0) {
            const bool answered = b3native::platform::online_list_answers() > p->join_answers_at_ask_;
            bool gone = b3native::platform::online_host_done();
            if (!gone && answered && p->join_empty_stage_ == 0) { p->join_empty_stage_ = 1; p->join_empty_since_ = v; }
            if (!gone && p->join_empty_stage_ == 1 && v - p->join_empty_since_ > 300) {   // (asked once more)
                p->join_empty_stage_ = 2;
                p->join_answers_at_ask_ = b3native::platform::online_list_answers();
                if (static_cast<int>(b3host::load<std::uint32_t>(page + 0x1B00)) < 0x3D) b3host::store<std::uint32_t>(page + 0x1B00, 0x3D);
                std::fprintf(stderr, "[online-ui] VBlank %llu: the join's list came empty: asked once more\n", static_cast<unsigned long long>(v));
            } else if (!gone && p->join_empty_stage_ == 2 && answered) gone = true;
            if (gone) {
                std::string title, line;
                if (b3native::platform::online_host_done() && host_left_words()) host_left_words()(b3native::platform::online_host_name(), &title, &line);
                p->after_hub_title_ = title;
                p->after_hub_message_ = line.empty() ? p->tx(online_texts::kGuardGameGone) : line;
                p->auto_join_ = false;
                p->join_empty_since_ = 0;
                p->join_empty_stage_ = 0;
                p->join_ended("its game not listed");
                return;
            }
        } else if (p->join_empty_stage_ && static_cast<int>(b3host::load<std::uint32_t>(page + 0x1B0C)) > 0) p->join_empty_stage_ = 0;   // (listed: the rule starts over)
    }
    if (p->auto_join_) {   // (the join's stages: which of its conditions came when)
        p->stages_.mark("the game list");
        if ((b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5) p->stages_.mark("its page settled");
        if (static_cast<int>(b3host::load<std::uint32_t>(page + 0x1B0C)) > 0) p->stages_.mark("the game listed");
        if (b3host::call_guest<int>(0x00270EB0u, 0x01E32AE0u) == 2) p->stages_.mark("the game's network ready");
    }
    // a join the player asked for (QUICK MATCH, an invite, a friend's game, a code): the list's one game joined by the page's
    // own call, no Cross [C CB3OnlineJoinGamePage::Update, the list fetched (status 2), a row's Cross: JoinGame(row) 0x329210,
    // then its state 1 (+0x1B15) waits for the join]; car select after it is the player's
    if (p->auto_join_ && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5 && b3host::load<std::uint8_t>(page + 0x1B15) == 0 &&
        static_cast<int>(b3host::load<std::uint32_t>(page + 0x1B0C)) > 0 && b3host::call_guest<int>(0x00270EB0u, 0x01E32AE0u) == 2) {
        p->auto_join_ = false;
        if (b3host::call_guest<int>(0x00329210u, page, 0) != 0) {
            p->join_sent_ = true;
            b3host::store<std::uint8_t>(page + 0x1B15, 1);
            p->stages_.mark("JoinGame");
            b3native::platform::online_clear_host_done();   // (a new game joined: an earlier "game over" not kept)
            std::fprintf(stderr, "[online-ui] VBlank %llu: the inviter's game joined\n", static_cast<unsigned long long>(platform::vblank_count()));
        } else {
            std::fprintf(stderr, "[online-ui] VBlank %llu: the inviter's game: not joined (the page's JoinGame refused)\n", static_cast<unsigned long long>(platform::vblank_count()));
            p->after_hub_message_ = p->tx(online_texts::kGuardGameGone);   // (nothing else would end it: the transit's limit only)
            p->after_hub_title_.clear();
            p->after_race_ = p->rematch_ = p->rematch_waiting_ = false;
            p->auto_step_ = 0;
            p->join_ended("the page's JoinGame refused");
            return;
        }
    }
    if (p->code_mode_ && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5 && b3host::load<std::uint8_t>(page + 0x1B15) == 0 &&
        b3host::call_guest<int>(0x00270EB0u, 0x01E32AE0u) == 2) {   // (the list fetched: its panel's words are the page's no more)
        p->code_mode_ = false;
        p->code_kb_ = true;
        b3host::store<std::uint8_t>(page + 0x1B15, 5);
        p->open_keyboard(p->tx(p->code_add_ ? online_texts::kTypeFriendCode : online_texts::kTypeHostCode));
        std::fprintf(stderr, "[online-ui] VBlank %llu: JOIN WITH CODE: the keyboard\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    if (p->code_kb_ && b3host::load<std::uint8_t>(page + 0x1B15) != 5) p->code_kb_ = false;   // (its Back: the list)
    if (!p->code_kb_) p->finding_ = false;
    if (p->code_kb_ && p->finding_) {   // the short code's host: found (joined as by a long code) or not
        std::string ep, fp, name;
        const int st = b3native::platform::online_find_status(&ep, &fp, &name);
        if (st != 0) {
            p->finding_ = false;
            platform::OnlinePlayer found;
            if (st == 3) {   // (item 5: more than one host answers the code: each listed, nothing joined)
                std::fprintf(stderr, "[online-ui] VBlank %llu: JOIN WITH CODE: more than one host answers the code (%s): nothing joined\n",
                             static_cast<unsigned long long>(platform::vblank_count()), name.c_str());
                p->keyboard_title(p->txf(online_texts::kCodeManyHosts, name));
            } else if (st == 2 && !p->code_add_) {   // (a Friends only game, this player not one of the host's friends)
                p->keyboard_title(p->tx(online_texts::kFriendsOnlyGame));
            } else if ((st == 1 || st == 2) && p->code_add_ && b3native::platform::online_found_player(&found)) {   // ADD BY CODE: added
                b3native::platform::online_add_friend(found);
                p->after_hub_friends_ = true;
                p->after_hub_message_ = p->txf(online_texts::kAdded, found.name.empty() ? std::string("Player") : found.name);
                p->leave_to_hub();
            } else if (st == 1) {
                std::fprintf(stderr, "[online-ui] VBlank %llu: JOIN WITH CODE: the host is %s at %s\n", static_cast<unsigned long long>(platform::vblank_count()), name.c_str(), b3native::online::shorten_ips(ep).c_str());
                p->rejoin_endpoint_ = ep;
                p->rejoin_key_ = fp;
                p->auto_join_ = true;   // (its game joined at once: car select next)
                p->start_rejoin();
            } else if (st == -1) {
                const bool seen = b3native::platform::online_find_probed();   // (seen, no answer: a router or a firewall)
                std::fprintf(stderr, "[online-ui] VBlank %llu: JOIN WITH CODE: the host was not found%s\n", static_cast<unsigned long long>(platform::vblank_count()),
                             seen ? " (seen, no answer: a router or firewall)" : "");
                p->keyboard_title(p->tx(seen ? (p->code_add_ ? online_texts::kFriendUnreachable : online_texts::kHostUnreachable)
                                             : (p->code_add_ ? online_texts::kFriendNotFound : online_texts::kHostNotFound)));
            }
        }
    }
    {   // FIND GAMES: another host's game chosen in the list (the lobby handed its join over): that host joined
        std::string ep, fp;
        if (!p->code_kb_ && b3native::platform::online_take_listed_join(&ep, &fp)) {
            std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES: joining the game at %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                         b3native::online::shorten_ips(ep).c_str());
            p->rejoin_endpoint_ = ep;
            p->rejoin_key_ = fp;
            p->auto_join_ = true;
            p->start_rejoin();
            r = b3host::CallResult{};
            return;
        }
        if (!p->code_kb_ && !p->account_.empty() && (b3host::load<std::uint32_t>(kPageState) & 0xFF) == 5 &&
            b3host::call_guest<int>(0x0022CBE0u, 0x004F50C0u, 0) != 0) {   // the list's Circle (the game's Buddies): the ONLINE page's FRIENDS
            p->fe_select();
            p->hub_friends_after_ = true;
            p->leave_to_hub();
            r = b3host::CallResult{};
            return;
        }
    }
    if (p->code_kb_ && !p->refill_.empty()) {
        b3host::call_guest<void>(0x0034CEF0u, kKeyboard, write_text(GuestArena::kOnlineUi.address + 0x780, 0x80, p->refill_, true), 0);
        p->refill_.clear();
    }
    p->join_update_(a, r);
}

inline void OnlineUi::keyboard_done_hook(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (!p->code_kb_) { p->keyboard_done_(a, r); return; }
    p->keyboard_done();
    r = b3host::CallResult{};
}

// the sign-in again with the code's / inviter's host as the lobby (the page led out with event 3): ONLINE left (the link
// and game socket closed), the host made the lobby, as the main menu's ONLINE starts it [C func_0030E340 row 3]
inline void OnlineUi::rejoin_scene() {
    rejoin_now_ = false;
    join_reset();   // (an earlier join's answer never ends this one)
    if (own_lobby_) {
        // (every way to this player's own lobby -- a join ended or refused, a sign-in that failed or whose host left, the
        //  box guard, the safety net: the game's lobby client disconnected first, as an invite's rejoin does from the hub.
        //  Left on a refused or half-made session, the game's own receive timeout raised its "connection lost" question
        //  over the hub a minute later; still connected to a gone host's lobby, the sign-in next found it signed in.
        //  Before online_leave, while the link is open: a joiner's 'D' reaches its host. A second disconnect does nothing
        //  more: DisconnectFromServer's LobbyApiDisconnect raises its 'disc' only once, the session's close repeats)
        b3host::store<std::uint8_t>(0x01E6549Au, 0);
        b3host::call_guest<void>(0x0026CA00u, 0x01E32AE0u);
    }
    b3native::platform::online_leave();
    if (own_lobby_) {   // (test 6's regression: this copy's own lobby again, after a joiner's leave: the hub its end)
        own_lobby_ = false;
        own_lobby_next_ = false;   // (this way is the own lobby already: not signed in again on its hub)
        auto_join_ = auto_create_ = rejoin_find_ = false;   // (a join that failed: not taken up again on the own hub -- its hidden game list)
        set_env("B3NATIVE_ONLINE_JOIN", "");
        set_env("B3NATIVE_ONLINE_HOST_KEY", "");
        set_env("B3NATIVE_ONLINE_INDEX", "");
        joined_by_code_ = false;
        b3native::online::set_in_online_section(true);
        b3host::store<std::uint8_t>(0x01E6549Au, 1);
        b3host::store<std::uint32_t>(0x01E900B4u, 3);
        quick_in_start("this player's own lobby again", {kHubPage});
        set_scene(kOpenConnId);
        return;
    }
    b3native::platform::online_forget_host_name();   // (a join to a host: its own name from its welcome, never the last host's)
    set_env("B3NATIVE_ONLINE_JOIN", rejoin_endpoint_.c_str());
    set_env("B3NATIVE_ONLINE_HOST_KEY", rejoin_key_.c_str());
    set_env("B3NATIVE_ONLINE_INDEX", "1");
    joined_by_code_ = true;
    rejoin_find_ = true;
    b3native::online::set_in_online_section(true);
    b3host::store<std::uint8_t>(0x01E6549Au, 1);
    b3host::store<std::uint32_t>(0x01E900B4u, 3);
    std::fprintf(stderr, "[online-ui] VBlank %llu: ONLINE again, joining %s\n", static_cast<unsigned long long>(platform::vblank_count()), b3native::online::shorten_ips(rejoin_endpoint_).c_str());
    rejoin_endpoint_.clear();
    quick_in_start("a rejoin", {kCarSelectPage, kWaitingRoomPage});
    set_scene(kOpenConnId);
}

// hubdirect (phase B): a queued event (lead_out) applied as a lead-out's end applies it, at the start of the page
// manager's Update -- the page released (if one is up), then the FSM's event; the Update then runs on (the next state's
// page, if its entry set one, updated in the same frame)
inline void OnlineUi::pages_update(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (p->event_pending_) {
        p->event_pending_ = false;
        const unsigned e = p->event_;
        online_create::release_current_page("a flow event");
        const int pad = e < 3 ? static_cast<int>(b3host::load<std::int8_t>(0x004F6060u)) : 0;
        std::fprintf(stderr, "[online-ui] VBlank %llu: event %u applied (no lead-out)\n", static_cast<unsigned long long>(platform::vblank_count()), e);
        b3host::call_guest<void>(kApplyEvent, kMenuFsm, e, pad);
    }
    p->pages_update_(a, r);
}

// the menu FSM's scene change, as the states make it [C CB3OnlineJoinGameState's SetScene: the state looked up, entered
// (FSM slot 0x18), made current, its time from the scene, the one before left (slot 0x1C)]
inline void OnlineUi::set_scene(std::uint64_t id) {
    const b3host::gaddr st = b3host::call_guest<std::uint32_t>(0x00217690u, kMenuFsm, static_cast<b3host::ps2_ulong>(id)) & 0x01FFFFFFu;
    const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentState) & 0x01FFFFFFu;
    if (!st || st == cur) return;
    const b3host::gaddr vt = b3host::load<std::uint32_t>(kMenuFsm) & 0x01FFFFFFu;
    b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0x18) & 0x01FFFFFFu, kMenuFsm, st, 0);
    b3host::store<std::uint32_t>(kCurrentState, st);
    const b3host::gaddr sc = b3host::load<std::uint32_t>(0x01EA2980u) & 0x01FFFFFFu;
    if (sc) {
        const std::uint32_t v = b3host::load<std::uint32_t>(sc + 0x20);
        b3host::store<std::uint32_t>(0x01EA2984u, v);
        b3host::store<std::uint32_t>(st + 8, v);
    }
    b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0x1C) & 0x01FFFFFFu, kMenuFsm, cur, 0);
}

// the join page's lead-out after a code was taken: ONLINE left (the link and game socket closed), the code's host made
// the lobby, and the sign-in again at once, as the main menu's ONLINE starts it [C func_0030E340 row 3: D_01E6549A = 1,
// D_01E900B4 = 3, the open-connection scene] -- no main menu between: one CONNECTING step
// a rejoin from the ONLINE page (a friend's invite): logged out as its Back does, the page led out with event 3, taken
// by hub_events to the sign-in again (as join_action does from the game list)
inline void OnlineUi::hub_rejoin() {
    close_msg();
    profile_box_ = false;
    box_text_.clear();
    b3host::store<std::uint8_t>(0x01E6549Au, 0);
    b3host::call_guest<void>(0x0026CA00u, 0x01E32AE0u);
    b3host::store<std::uint8_t>(0x01EA2F0Cu, 0);
    b3host::store<std::uint8_t>(0x01EA2F0Eu, 0);
    rejoin_now_ = true;
    b3host::call_guest<void>(0x0030D500u, 0x01E90240u, 3, 0);
    std::fprintf(stderr, "[online-ui] VBlank %llu: an invite taken: joining %s\n", static_cast<unsigned long long>(platform::vblank_count()), b3native::online::shorten_ips(rejoin_endpoint_).c_str());
}

inline void OnlineUi::leave_to_hub() {
    b3host::call_guest<void>(0x00350F80u, kKeyboard, 0, 0);
    b3host::store<std::uint8_t>(kJoinPage + 0x1B15, 0);
    code_kb_ = false;
    to_hub_ = true;
    b3host::call_guest<void>(0x0030D500u, 0x01E90240u, 3, 0);   // StartLeadOutFore(event 3): join_action takes it to the ONLINE page
}

inline void OnlineUi::results_page_update(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    const b3host::gaddr page = a.gpr[0].w[0] & 0x01FFFFFFu, pad = a.gpr[1].w[0] & 0x01FFFFFFu;
    const bool online = !p->account_.empty() && b3native::online::in_online_section();
    const std::uint32_t before = page ? b3host::load<std::uint32_t>(page + 0x24) : 0;
    std::uint16_t cross = 0, back = 0;
    // (2026-12-23: its Triangle -- a keyboard's C too -- withheld from the page while online: RESULTS' Leave is ours (Esc,
    //  Triangle) and asks nothing; the page's own [C func_003C0950: field_5C -> its question 312 "quit?", YES -> leave
    //  event 66] came over it, the same press answering NO and opening the question again, and its YES kept the
    //  after-race choice "the room": a new game)
    if (online && pad) {
        back = b3host::load<std::uint16_t>(pad + 0x5C);
        if (back) {
            b3host::store<std::uint16_t>(pad + 0x5C, 0);
            if (back != p->results_back_last_ && p->results_back_said_++ < 8)
                std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: Triangle withheld from the page (its question 312 not asked)\n", static_cast<unsigned long long>(platform::vblank_count()));
        }
        p->results_back_last_ = back;
    }
    if (online && b3native::online::joining() && before == 4 && pad) {   // (ready: its Cross withheld, given back after)
        cross = b3host::load<std::uint16_t>(pad + 0x44);
        if (cross) {
            b3host::store<std::uint16_t>(pad + 0x44, 0);
            if (p->results_cross_held_++ < 8)
                std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: ready, waiting for the host: To the room pressed again (withheld)\n", static_cast<unsigned long long>(platform::vblank_count()));
        }
    }
    p->results_page_update_(a, r);
    if (cross) b3host::store<std::uint16_t>(pad + 0x44, cross);
    if (back) b3host::store<std::uint16_t>(pad + 0x5C, back);
    // (a safety line: the page's own leave, event 66, never ours -- its question's YES, should one still come up -- is our
    //  Leave: the choice "not the room", the host's "no new game")
    if (online && !p->menus_results_left_ && b3host::load<std::uint32_t>(0x01E90240u + 0x1E4u) == 3 && b3host::load<std::uint32_t>(0x01E90240u + 0x1E8u) == 0x42u) {
        p->menus_results_left_ = true;
        menus_choice(*p, false);
        if (!b3native::online::joining()) b3native::platform::online_set_no_new_game(true);
        std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: the page's own leave (event 66): taken as Leave (no new game)\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    const std::uint32_t after = page ? b3host::load<std::uint32_t>(page + 0x24) : 0;
    if (online && after != p->results_page_state_)
        std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: the results page's state %u -> %u\n", static_cast<unsigned long long>(platform::vblank_count()), p->results_page_state_, after);
    if (online && b3native::online::joining() && after != p->results_page_state_) {   // (its host told: To the room pressed, or RESULTS left)
        if (after == 4) b3native::platform::online_results_set_waiting(true);
        else if (p->results_page_state_ == 4) b3native::platform::online_results_set_waiting(false);
    }
    p->results_page_state_ = after;
    p->results_page_seen_ = platform::vblank_count();
    p->results_page_ = page;
    if (online) {   // (what moves the page on: the race logic's "go on" [C func_003904E0: +0x5D], set by the host's press)
        const b3host::gaddr st = b3host::load<std::uint32_t>(kStageNow) & 0x01FFFFFFu;
        const b3host::gaddr logic = st ? b3host::load<std::uint32_t>(st + 0x1B4) & 0x01FFFFFFu : 0;
        const std::uint32_t go = logic ? b3host::load<std::uint8_t>(logic + 0x5D) : 0;
        const std::uint32_t host = b3host::call_guest<int>(0x0026F410u, 0x01E32AE0u) != 0;   // AmIHost
        const std::uint32_t seen = go | host << 1;
        if (seen != p->results_go_seen_) {
            std::fprintf(stderr, "[online-ui] VBlank %llu: RESULTS: the race logic's go-on %u, this copy the host %u\n", static_cast<unsigned long long>(platform::vblank_count()), go, host);
            if (go) b3native::test_events::fire("go-on");   // (checks: a key in the page's lead-out after its go-on -- rlgo)
        }
        p->results_go_seen_ = seen;
    }
}

inline void OnlineUi::join_action(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    if (p->to_hub_ && a.gpr[1].w[0] == 5 && a.gpr[3].w[0] == 3) {
        p->to_hub_ = false;
        p->code_add_ = false;
        set_scene(kHubId);
        r = b3host::CallResult{};
        return;
    }
    if (p->rejoin_now_ && a.gpr[1].w[0] == 5 && a.gpr[3].w[0] == 3) {
        p->rejoin_scene();
        r = b3host::CallResult{};
        return;
    }
    p->join_action_(a, r);
}

// the keyboard's Done: the code read; one that holds a reachable host: ONLINE left and entered again with it as the lobby
inline void OnlineUi::keyboard_done() {
    const b3host::gaddr buf = b3host::load<std::uint32_t>(kKeyboardText) & 0x01FFFFFFu;
    std::string typed;
    for (b3host::gaddr i = 0; buf && i < 64; ++i) {
        const std::uint16_t c = b3host::load<std::uint16_t>(buf + 2 * i);
        if (!c) break;
        typed += c < 0x80 ? static_cast<char>(c) : '?';
    }
    for (char& c : typed) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    if (finding_) return;   // (the code's host being looked for: Done again waits)
    // a short code (eight symbols; or a pasted line's one word of eight): its host looked for through the DHT
    std::string short_text;
    if (b3native::online::parse_short_code(typed, nullptr)) short_text = typed;
    for (std::size_t a = 0; short_text.empty() && a < typed.size();) {
        const std::size_t b = std::min(typed.find(' ', a), typed.size());
        if (b3native::online::parse_short_code(typed.substr(a, b - a), nullptr) && b - a <= 9) short_text = typed.substr(a, b - a);
        a = b + 1;
    }
    if (!short_text.empty()) {
        b3native::online::ShortCode sc{};
        b3native::online::parse_short_code(short_text, &sc);
        refill_ = typed.substr(0, 60);
        if (b3native::online::short_code_text(sc) == b3native::platform::online_short_code()) {
            keyboard_title(tx(code_add_ ? online_texts::kOwnCodeFriend : online_texts::kOwnCodeHost));
            return;
        }
        if (!b3native::platform::online_find_host(short_text)) {
            keyboard_title(tx(online_texts::kHostNotFound));
            return;
        }
        finding_ = true;
        keyboard_title(tx(code_add_ ? online_texts::kLookingFriend : online_texts::kLookingHost));
        std::fprintf(stderr, "[online-ui] VBlank %llu: JOIN WITH CODE: looking for the host of %s\n", static_cast<unsigned long long>(platform::vblank_count()), b3native::online::code_for_log(short_text).c_str());
        return;
    }
    b3native::online::InviteCode jc;
    std::string why;
    std::string code_word;   // (review: the code itself, not the pasted line round it, goes on to the probe)
    const bool ok = b3native::online::find_join_code(typed, 47100, &jc, &code_word, &why);   // (a pasted "Invite code: ..." line: its word)
    if (!ok) {
        std::fprintf(stderr, "[online-ui] VBlank %llu: JOIN WITH CODE: %s not taken: %s\n", static_cast<unsigned long long>(platform::vblank_count()), b3native::online::code_for_log(typed).c_str(), why.c_str());   // (a tag, not the text: a code or an address)
        keyboard_title(tx(why.find("typo") != std::string::npos ? online_texts::kCodeTypo
                          : why.find("version") != std::string::npos ? online_texts::kCodeVersion : online_texts::kCodeIncomplete));   // (the keyboard stays, the text kept to fix)
        refill_ = typed.substr(0, 60);   // (put back in the next frame: the keyboard empties its line after Done)
        return;
    }
    if (code_add_) {   // ADD BY CODE with a long code: its addresses asked who they are (the key: the friend)
        refill_ = typed.substr(0, 60);
        if (jc.pinned && jc.host_key == fp_) { keyboard_title(tx(online_texts::kOwnCodeFriend)); return; }
        if (!jc.pinned || !b3native::platform::online_probe_code(code_word)) { keyboard_title(tx(online_texts::kNoPlayerInCode)); return; }
        finding_ = true;
        keyboard_title(tx(online_texts::kLookingFriend));
        return;
    }
    if (jc.pinned && jc.host_key == fp_) {
        keyboard_title(tx(online_texts::kOwnCodeHost));
        return;
    }
    if (jc.pinned && b3native::platform::online_probe_code(code_word)) {   // (its host asked first: a Friends only game says so)
        refill_ = typed.substr(0, 60);
        finding_ = true;
        keyboard_title(tx(online_texts::kLookingHost));
        return;
    }
    // the code's endpoint on this computer's own network if it has one (players at the same place), else the first
    const std::uint32_t me = b3native::online::lan_ip();
    b3native::online::CodeEndpoint h = jc.endpoints[0];
    for (const auto& e : jc.endpoints)
        if (e.ip == 0x7F000001u || (me && (e.ip & 0xFFFFFF00u) == (me & 0xFFFFFF00u))) { h = e; break; }
    rejoin_endpoint_ = b3native::online::endpoint_text(h);
    rejoin_key_ = jc.pinned ? b3native::online::fingerprint_hex(jc.host_key) : std::string();
    std::fprintf(stderr, "[online-ui] VBlank %llu: JOIN WITH CODE: the host at %s%s\n", static_cast<unsigned long long>(platform::vblank_count()),
                 b3native::online::shorten_ips(rejoin_endpoint_).c_str(), jc.pinned ? (" (key " + b3native::online::fingerprint_hex(jc.host_key) + ")").c_str() : " (an address: no key pinned)");
    start_rejoin();
}

// the code's host known (rejoin_endpoint_, rejoin_key_): the keyboard closed; logged out as the ONLINE page's Back does
inline void OnlineUi::start_rejoin() {
    // the keyboard closed; logged out as the ONLINE page's Back does [C CB3OnlineMenuPage::Update, its box's yes]; the page
    // led out (join_action: the sign-in again)
    b3host::call_guest<void>(0x00350F80u, kKeyboard, 0, 0);
    b3host::store<std::uint8_t>(kJoinPage + 0x1B15, 0);
    code_kb_ = false;
    b3host::store<std::uint8_t>(0x01E6549Au, 0);
    b3host::call_guest<void>(0x0026CA00u, 0x01E32AE0u);
    b3host::store<std::uint8_t>(0x01EA2F0Cu, 0);
    b3host::store<std::uint8_t>(0x01EA2F0Eu, 0);
    rejoin_now_ = true;
    b3host::call_guest<void>(0x0030D500u, 0x01E90240u, 3, 0);   // StartLeadOutFore(event 3)
}

inline void OnlineUi::room_list_input(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
    if (!p->account_.empty() && p->popup_ == kNoPopup && b3host::load<std::uint8_t>(0x01E898F2u) == 0 &&
        b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {   // Cross on a player: the port's popup, not the EA menu
        // roominput: the ROOM takes Cross itself (room_pad); one that still reached the table is dropped -- the EA menu never
        // opens, and nothing is chosen through the hidden page
        (void)self;
        std::fprintf(stderr, "[online-ui] VBlank %llu: the waiting room: a Cross on the table dropped (the ROOM takes its own)\n", static_cast<unsigned long long>(platform::vblank_count()));
        r = b3host::CallResult{};
        return;
    }
    p->room_list_input_(a, r);
}

inline void OnlineUi::room_options(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    p->room_options_(a, r);
    const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
    unsigned n = b3host::load<std::uint8_t>(self + 0x12DC);
    if (p->account_.empty() || n == 0 || n >= 7 || b3host::call_guest<int>(0x0026F410u, 0x01E32AE0u) == 0) return;   // (the host's only)
    // COPY CODE (the short code to the clipboard: the first time with a new friend), then LONG CODE when there is room
    auto add = [&](b3host::gaddr text_at, const std::string& text, int action) {
        const b3host::gaddr label = write_text(text_at, 0x40, text, true);
        b3host::store<std::uint32_t>(self + 0x1288 + 8 * n, label);
        b3host::store<std::uint8_t>(self + 0x1288 + 8 * n + 4, 0);
        b3host::store<std::uint8_t>(self + 0x1288 + 8 * n + 5, 0);
        b3host::store<std::uint32_t>(self + 0x12C0 + 4 * n, static_cast<std::uint32_t>(action));
        ++n;
    };
    {   // INVITE FRIEND in place of the game's BUDDIES (its EA buddies: none here), else added
        bool replaced = false;
        for (unsigned i = 0; i < n; ++i)
            if (b3host::load<std::uint32_t>(self + 0x12C0 + 4 * i) == 5) {
                b3host::store<std::uint32_t>(self + 0x1288 + 8 * i, write_text(GuestArena::kOnlineUi.address + 0xB80, 0x40, p->tx(online_texts::kInviteFriend), true));
                b3host::store<std::uint32_t>(self + 0x12C0 + 4 * i, kInviteFriendAction);
                replaced = true;
            }
        if (!replaced) add(GuestArena::kOnlineUi.address + 0xB80, p->tx(online_texts::kInviteFriend), kInviteFriendAction);
    }
    if (n < 7) add(GuestArena::kOnlineUi.address + 0x580, p->tx(online_texts::kCopyCode), kCopyCodeAction);
    if (n < 7) add(GuestArena::kOnlineUi.address + 0x5C0, p->tx(online_texts::kLongCode), kLongCodeAction);
    b3host::store<std::uint8_t>(self + 0x12DC, static_cast<std::uint8_t>(n));
    b3host::store<std::uint16_t>(self + 0x1286, static_cast<std::uint16_t>(n));
    // the list again with its new count, as the game lays out 7 rows or fewer: the one just made hidden first (its rows'
    // objects released), as the builder itself does [C func_00316210: vfunc_C when +0xA is set; Prepare; func_00320E20]
    release_list();
    const bool seven = n == 7;
    p->room_rows_ = n;
    b3host::call_guest<void>(0x003210D0u, 0x01E89544u, 0, 320.0f, 280.0f, seven ? 22.0f : 26.0f, seven ? 30.0f : 34.0f, self + 0x1284, self + 0x1288, 1, 640.0f);
    b3host::call_guest<void>(0x00320E20u, 0x01E89544u, 0x004C4FD0u, 0x004C4FD8u, 0x004C4FE0u);
}

inline void OnlineUi::room_options_input(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
    const unsigned row = b3host::load<std::uint16_t>(self + 0x1284);
    const int action = row < 7 ? static_cast<int>(b3host::load<std::uint32_t>(self + 0x12C0 + 4 * row)) : -1;
    if (!p->account_.empty() && (action == kInviteFriendAction || action == kRoomBackAction || action >= kRoomFriendAction) &&
        b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {
        p->fe_select();   // FESelect
        if (action == kInviteFriendAction) {   // the list's rows: the friends online, then BACK (texts changed in place)
            p->room_friends_.clear();
            for (const auto& f : platform::online_friends())
                if (f.state >= 2 && p->room_friends_.size() + 1 < std::max(2u, p->room_rows_)) p->room_friends_.push_back(f);
            platform::online_refresh_friends();
            std::vector<std::string> rows;
            for (const auto& f : p->room_friends_) rows.push_back(f.name.empty() ? std::string("Player") : f.name);
            if (rows.empty()) rows.push_back(p->tx(online_texts::kNoFriendsOnline));
            rows.push_back(p->tx(online_texts::kBack));
            const unsigned objs = p->room_rows_ ? p->room_rows_ : 7;
            const b3host::gaddr blank = write_text(GuestArena::kOnlineUi.address + 0x8C0, 0x40, " ", true);
            for (unsigned i = 0; i < objs; ++i) {
                const bool used = i < rows.size();
                b3host::store<std::uint32_t>(self + 0x1288 + 8 * i, used ? write_text(GuestArena::kOnlineUi.address + 0x900 + 0x40 * i, 0x40, rows[i], true) : blank);
                b3host::store<std::uint8_t>(self + 0x1288 + 8 * i + 4, 0);
                const int act = i < p->room_friends_.size() ? kRoomFriendAction + static_cast<int>(i) : kRoomBackAction;
                b3host::store<std::uint32_t>(self + 0x12C0 + 4 * i, static_cast<std::uint32_t>(act));
            }
            const unsigned count = static_cast<unsigned>(std::min<std::size_t>(rows.size(), objs));
            b3host::store<std::uint16_t>(self + 0x1284, 0);
            b3host::store<std::uint16_t>(self + 0x1286, static_cast<std::uint16_t>(count));
            float x;
            const std::uint32_t xb = b3host::load<std::uint32_t>(kVSelect + 0xBC);
            std::memcpy(&x, &xb, 4);
            for (unsigned i = 0; i < objs; ++i) b3host::call_guest<void>(0x00320EB0u, kVSelect, i, x, i == 0);
        } else if (action >= kRoomFriendAction && static_cast<std::size_t>(action - kRoomFriendAction) < p->room_friends_.size()) {
            const auto& f = p->room_friends_[static_cast<std::size_t>(action - kRoomFriendAction)];
            const bool sent = platform::online_send_invite(f.pub);
            if (sent) p->invite_wait(f.name.empty() ? std::string("Player") : f.name);
            b3host::call_guest<void>(0x00316640u, self);   // (the list closed, as Back)
            platform::online_say_in_room(p->txf(sent ? online_texts::kInviteSent : online_texts::kNotOnline, f.name.empty() ? std::string("Player") : f.name));
        } else {
            b3host::call_guest<void>(0x00316640u, self);
        }
        r = b3host::CallResult{};
        return;
    }
    if (!p->account_.empty() && (action == kLongCodeAction || action == kCopyCodeAction) && b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {
        p->fe_select();   // FESelect
        b3host::call_guest<void>(0x00316640u, self);          // the list closed (as Back)
        if (action == kLongCodeAction && b3native::platform::online_streamer() && p->clipboard_) {   // (STREAMER MODE: to the clipboard, not
            const std::string code = b3native::platform::online_long_code();                          // the chat)
            p->clipboard_(code.c_str());
            b3native::platform::online_say_in_room(p->tx(online_texts::kLongCodeCopied));
        } else if (action == kLongCodeAction) {
            b3native::platform::online_say_long_code();
        } else {
            b3native::platform::online_say_in_room(p->my_code_text(true));
        }
        std::fprintf(stderr, "[online-ui] VBlank %llu: %s\n", static_cast<unsigned long long>(platform::vblank_count()), action == kLongCodeAction ? "LONG CODE" : "COPY CODE");
        r = b3host::CallResult{};
        return;
    }
    if (!p->account_.empty() && b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0 && b3host::load<std::uint8_t>(self + 0x128C + 8 * row) == 0)   // (onlscreens: a confirm
        std::fprintf(stderr, "[online-ui] VBlank %llu: the game's own room OPTIONS take a confirm: row %u, its action %d (the room's mode %u)\n",   //  the game's own list acts on)
                     static_cast<unsigned long long>(platform::vblank_count()), row, action, b3host::load<std::uint8_t>(self + 0x13AC));
    p->room_options_input_(a, r);
}

// FRIENDS' lists on the ONLINE page: its rows again (up to 7: the table at +0x600, the texts at +0x900), the list made
// again as the page's own Prepare makes it (the one before hidden first)
inline void OnlineUi::show_list(HubMode mode, bool keep_row) {
    unsigned kept = b3host::load<std::uint16_t>(kHubPage + 4);
    // (review: FRIENDS' refresh keeps the selected friend, by key -- not its row, which moves when another comes online)
    std::array<std::uint8_t, 32> kept_key{};
    const bool by_key = keep_row && mode == kFriendsList && hub_mode_ == kFriendsList && kept < list_.size();
    if (by_key) kept_key = list_[kept].pub;
    if (mode == kFriendsList && !keep_row) b3native::platform::online_refresh_friends();
    const b3host::gaddr base = GuestArena::kOnlineUi.address;
    std::vector<std::string> rows;
    hub_mode_ = mode;
    list_.clear();
    auto shown = [](const std::vector<platform::OnlinePlayer>& v, const platform::OnlinePlayer& x) { return shown_name(v, x); };
    auto upper = [](std::string s) {   // (ASCII, and the Latin-1 letters as UTF-8: C3 A0..BE but F7 -> C3 80..9E)
        for (std::size_t i = 0; i < s.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == 0xC3 && i + 1 < s.size()) {
                const unsigned char d = static_cast<unsigned char>(s[i + 1]);
                if (d >= 0xA0 && d <= 0xBE && d != 0xB7) s[i + 1] = static_cast<char>(d - 0x20);
                ++i;
            } else if (c < 0x80) {
                s[i] = static_cast<char>(std::toupper(c));
            }
        }
        return s;
    };
    if (mode == kFriendsList || mode == kRemoveList) {
        auto all = b3native::platform::online_friends();
        std::stable_sort(all.begin(), all.end(), [](const platform::OnlinePlayer& a, const platform::OnlinePlayer& b) {   // (online first, then by name)
            const bool ao = a.state >= 2, bo = b.state >= 2;
            if (ao != bo) return ao;
            std::string x = a.name, y = b.name;
            for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            for (char& c : y) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return x < y;
        });
        const int per = mode == kRemoveList ? 7 : kShownFriends;
        const int pages = std::max(1, (static_cast<int>(all.size()) + per - 1) / per);
        if (page_ >= pages) page_ = pages - 1;
        if (page_ < 0) page_ = 0;
        set_title(pages > 1 ? upper(tx(online_texts::kFriendsTitle)) + " " + std::to_string(page_ + 1) + "/" + std::to_string(pages)
                            : upper(tx(online_texts::kFriendsTitle)));
        for (std::size_t k = static_cast<std::size_t>(page_ * per); k < all.size(); ++k) {
            const auto& f = all[k];
            if (static_cast<int>(list_.size()) >= per) break;
            list_.push_back(f);
            // (FRIENDS: the name alone, indented for its status dot: dots_frame; the remove list: the name)
            rows.push_back((mode == kFriendsList ? std::string("   ") : std::string()) + upper(shown(all, f)));
        }
        if (mode == kFriendsList && all.empty()) rows.push_back(tx(online_texts::kNoFriendsYet));   // (Cross there: the Options)
    } else if (mode == kFindMenu) {
        rows = {tx(online_texts::kFindAll), tx(online_texts::kFindNearby), tx(online_texts::kFindFriends)};
        set_title(upper(tx(online_texts::kFindTitle)));
    } else if (mode == kFriendsOptions || mode == kProfileMenu) {
        option_rows_.clear();
        if (mode == kFriendsOptions) {
            option_rows_ = {kOptAddRecent, kOptAddByCode};
            if (!b3native::platform::online_friends().empty()) option_rows_.push_back(kOptRemove);
            option_rows_.push_back(kOptMyCode);
            set_title(upper(tx(online_texts::kFriendsTitle)) + ": " + upper(tx(online_texts::kOptions)));
        } else {
            option_rows_ = {kProfDetails, kProfNumber, kProfNewCode};   // (STREAMER MODE: QUICK OPTIONS, one place per setting)
            set_title(upper(tx(online_texts::kMyProfileTitle)));
        }
        for (OptionRow o : option_rows_) {
            const bool streamer = b3native::platform::online_streamer();
            const online_texts::T t = o == kOptAddRecent ? online_texts::kAddRecent : o == kOptAddByCode ? online_texts::kAddByCode
                                      : o == kOptRemove  ? online_texts::kRemoveFriend : o == kOptMyCode ? online_texts::kMyCodeRow
                                      : o == kProfDetails ? online_texts::kDetailsRow : o == kProfNumber ? online_texts::kChangeNumberRow
                                      : o == kProfStreamer ? (streamer ? online_texts::kStreamerOn : online_texts::kStreamerOff)
                                                           : online_texts::kNewCodeRow;
            rows.push_back(tx(t));
        }
    } else if (mode == kRecordsList) {   // RECORDS: one row per opponent (head to head, friends first)
        set_title(upper(tx(online_texts::kRecordsTitle)));
        const auto h = platform::online_head_to_head();
        for (std::size_t i = 0; i < h.size() && rows.size() < 7; ++i)
            rows.push_back(upper(h[i].races == 1
                                     ? online_texts::online_text_n(online_texts::kRecordsLineOne, lang(), {h[i].name.empty() ? std::string("Player") : h[i].name,
                                                                   std::to_string(h[i].ahead), std::to_string(h[i].behind)})
                                     : online_texts::online_text_n(online_texts::kRecordsLine, lang(), {h[i].name.empty() ? std::string("Player") : h[i].name,
                                                                   std::to_string(h[i].races), std::to_string(h[i].ahead), std::to_string(h[i].behind)})));
        if (rows.empty()) rows.push_back(tx(online_texts::kRecordsNone));
    } else if (mode == kRecentList) {
        const auto all = b3native::platform::online_recent_players();
        for (const auto& f : all) {
            if (list_.size() >= 7) break;
            list_.push_back(f);
            rows.push_back(upper(shown(all, f)));
        }
        if (rows.empty()) rows.push_back(tx(online_texts::kNoRecent));
    }
    // the list's 7 rows kept (its row objects made by the page's Prepare: a Prepare again leaves the old ones drawn, a
    // hide first releases them under its Update): only their texts change, the rows past the list's blank; its count the
    // list's (the page's Up / Down move within it)
    if (mode == kMain || mode == kRecentList) set_title(mode == kMain ? std::string() : upper(tx(online_texts::kFriendsTitle)));
    // the prompt bar: the page's own on the main rows (Back, Friends on Circle, Change, Select); FRIENDS' list Back, Options on
    // Square, Select (no Change: Square's prompt sits where it would); the rest Back, Change, Select [C CB3PromptsComponent::
    // Prepare 0x31ECD0: 0x1000000 Triangle 115, 0x4 Cross, 0x100 the d-pad, 0x40 Circle 3, 0x20 Square 0x158 (Options: lookup)]
    set_prompts(mode == kMain ? kHubPromptFlags : mode == kFriendsList ? 0x1000024u : mode == kRecordsList ? 0x1000000u : 0x1000104u);
    const b3host::gaddr table = base + 0x600;
    const b3host::gaddr blank = write_text(base + 0x8C0, 0x40, " ", true);
    if (mode == kMain) {
        for (int i = 0; i < kHubRows; ++i) b3host::store<std::uint32_t>(table + 8 * i, main_text_[i]);
        list_rows_ = kMainRows;
    } else {
        list_rows_ = static_cast<int>(std::min<std::size_t>(rows.size(), 7));
        for (int i = 0; i < kHubRows; ++i) {
            const b3host::gaddr t = i < list_rows_ ? write_text(base + 0x900 + 0x40 * i, 0x40, rows[static_cast<std::size_t>(i)], true) : blank;
            b3host::store<std::uint32_t>(table + 8 * i, t);
            b3host::store<std::uint32_t>(table + 8 * i + 4, 0);
        }
    }
    const unsigned was = b3host::load<std::uint16_t>(kHubPage + 4);
    if (by_key)
        for (std::size_t k = 0; k < list_.size(); ++k)
            if (list_[k].pub == kept_key) { kept = static_cast<unsigned>(k); break; }
    b3host::store<std::uint16_t>(kHubPage + 4, static_cast<std::uint16_t>(keep_row && kept < static_cast<unsigned>(list_rows_) ? kept : mode == kMain ? main_row_ : 0));
    b3host::store<std::uint16_t>(kHubPage + 6, static_cast<std::uint16_t>(list_rows_));
    // each row's text object made again from its entry, as the list's Prepare does [C func_00320EB0(list, row, x, selected)]
    float x;
    const std::uint32_t xb = b3host::load<std::uint32_t>(kVSelect + 0xBC);   // (its rows' place at rest: +0xAC is where they slide in from)
    std::memcpy(&x, &xb, 4);
    const unsigned sel = b3host::load<std::uint16_t>(kHubPage + 4);
    for (unsigned i = 0; i < kHubRows; ++i) b3host::call_guest<void>(0x00320EB0u, kVSelect, i, x, i == sel);
    (void)was;
    if (keep_row) return;
    std::fprintf(stderr, "[online-ui] VBlank %llu: %s (%d rows)\n", static_cast<unsigned long long>(platform::vblank_count()),
                 mode == kMain ? "the ONLINE page's rows" : mode == kFriendsList ? "FRIENDS" : mode == kRecentList ? "FRIENDS: recent players" :
                 mode == kFriendsOptions ? "FRIENDS: Options" : mode == kProfileMenu ? "MY PROFILE" : mode == kFindMenu ? "FIND GAMES" :
                 mode == kRecordsList ? "RECORDS" : "FRIENDS: remove", list_rows_);
}

// the page's title (the game's call: its title component with the ONLINE string, 183, read again through lookup)
inline void OnlineUi::set_title(const std::string& t) {
    if (t == title_) return;
    title_ = t;
    if (b3host::load<std::uint8_t>(0x01E89518u + 0xA) != 0) {   // (the title shown: hidden first, its object released, as pages do)
        const b3host::gaddr vt = b3host::load<std::uint32_t>(0x01E89518u) & 0x01FFFFFFu;
        b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0xC) & 0x01FFFFFFu, 0x01E89518u);
    }
    b3host::call_guest<void>(0x00319C80u, 0x01E89518u, 183, 14);
}

// the prompt bar again with these flags (0: the ONLINE page's own, 0x1000144), hidden first as the title is
inline void OnlineUi::set_prompts(std::uint64_t flags) {
    if (flags == prompts_) return;
    prompts_ = flags;
    constexpr b3host::gaddr kPrompts = 0x01E89800u;
    if (b3host::load<std::uint8_t>(kPrompts + 0xA) != 0) {
        const b3host::gaddr vt = b3host::load<std::uint32_t>(kPrompts) & 0x01FFFFFFu;
        b3host::call_guest<void>(b3host::load<std::uint32_t>(vt + 0xC) & 0x01FFFFFFu, kPrompts);
    }
    hub_prompts_ = true;
    b3host::call_guest<void>(0x0031ECD0u, kPrompts, flags ? flags : 0x1000144u, 3);
    hub_prompts_ = false;
}

// FIND GAMES: a search for the list (sources: PublicGame bits), its box (OK: cancelled)
inline void OnlineUi::find_start(unsigned sources) {
    if (!b3native::platform::online_public_start(false, sources)) {
        show_message(tx(online_texts::kNotOnline));
        return;
    }
    find_searching_ = true;
    show_message(tx(online_texts::kLookingGames), tx(online_texts::kFindTitle));
    std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES: looking (sources %u)\n", static_cast<unsigned long long>(platform::vblank_count()), sources);
}

// QUICK MATCH: public games looked for (the DHT's public key, friends hosting); a box says so (its OK: cancelled)
inline void OnlineUi::quick_start() {
    if (!b3native::platform::online_public_start(true)) {
        show_message(tx(online_texts::kNotOnline));
        return;
    }
    quick_searching_ = true;
    quick_last_ = false;   // (a new search, never a last look left over from one cut short -- its end time would end this at once)
    show_message(tx(online_texts::kLookingGame), tx(online_texts::kQuickMatchTitle));
    std::fprintf(stderr, "[online-ui] VBlank %llu: QUICK MATCH: looking for a game\n", static_cast<unsigned long long>(platform::vblank_count()));
}

// QUICK MATCH's last look: its search again, the "Looking for a game..." message up as for the first; its box's OK (or
// Back) cancels it as it does the first; at kLastLookMs (wall) it ends with what has answered -- a list not reached or
// late never holds the game's making past it
inline void OnlineUi::quick_last_look(bool from_box) {
    if (!b3native::platform::online_public_last_look()) { quick_make(from_box); return; }   // (no link to search with: made as before)
    quick_last_ = true;
    quick_last_box_ = from_box;
    quick_last_end_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(kLastLookMs);
    quick_searching_ = true;
    show_message(tx(online_texts::kLookingGame), tx(online_texts::kQuickMatchTitle));
    std::fprintf(stderr, "[online-ui] VBlank %llu: QUICK MATCH: the last look before a game is made (%d ms)\n", static_cast<unsigned long long>(platform::vblank_count()), kLastLookMs);
}

// QUICK MATCH found none, its last look none either: an Anyone game, the last settings, to its waiting room (from_box:
// the Yes was the game's own box's -- its ONLINE page's row state as that answer set it)
inline void OnlineUi::quick_make(bool from_box) {
    const std::uint64_t v = platform::vblank_count();
    quick_create_ = true;
    create_for(b3native::online_room::Why::kQuickMatch);
    auto_create_ = true;
    create_since_ = v;
    if (!from_box) quick_in_start("QUICK MATCH", {kCarSelectPage, kWaitingRoomPage});
    show_list(kMain);
    b3host::store<std::uint16_t>(kHubSelected, kCreateGame);
    if (from_box) b3host::store<std::uint32_t>(kHubPage + 0x38, 1);
    lead_out(1);   // (CREATE GAME, as its row: hub_events)
    std::fprintf(stderr, "[online-ui] VBlank %llu: QUICK MATCH: an Anyone game made\n", static_cast<unsigned long long>(v));
}

inline void OnlineUi::quick_frame() {
    if (!profile_box_) {   // (its box's OK: cancelled)
        quick_searching_ = false;
        quick_last_ = false;
        b3native::platform::online_public_stop();
        std::fprintf(stderr, "[online-ui] VBlank %llu: QUICK MATCH: cancelled\n", static_cast<unsigned long long>(platform::vblank_count()));
        return;
    }
    if (quick_last_) {
        const bool timed_out = std::chrono::steady_clock::now() >= quick_last_end_;
        if (!timed_out && b3native::platform::online_public_status() == 0) return;
        quick_searching_ = false;
        quick_last_ = false;
        const auto games = b3native::platform::online_public_games();
        const int best = b3native::platform::online_public_best();
        b3native::platform::online_public_stop();
        close_msg();
        profile_box_ = false;
        box_text_.clear();
        if (best >= 0) {
            const auto& g = games[static_cast<std::size_t>(best)];
            std::fprintf(stderr, "[online-ui] VBlank %llu: QUICK MATCH: the last look: %zu games answered; joining %s's (%d of %d players, %llu ms) at %s\n",
                         static_cast<unsigned long long>(platform::vblank_count()), games.size(), b3native::online::display_name(g.name, g.number).c_str(), g.players,
                         g.max, static_cast<unsigned long long>(g.ping_ms), b3native::online::shorten_ips(g.endpoint).c_str());
            rejoin_endpoint_ = g.endpoint;
            rejoin_key_ = g.fingerprint_hex;
            auto_join_ = true;
            hub_rejoin();
            return;
        }
        std::fprintf(stderr, "[online-ui] VBlank %llu: QUICK MATCH: the last look: no open game (%zu answered%s)\n", static_cast<unsigned long long>(platform::vblank_count()),
                     games.size(), timed_out ? ", its time up" : "");
        quick_make(quick_last_box_);
        return;
    }
    if (b3native::platform::online_public_status() == 0) return;
    quick_searching_ = false;
    const auto games = b3native::platform::online_public_games();
    const int best = b3native::platform::online_public_best();
    close_msg();
    profile_box_ = false;
    box_text_.clear();
    if (best >= 0) {
        const auto& g = games[static_cast<std::size_t>(best)];
        std::fprintf(stderr, "[online-ui] VBlank %llu: QUICK MATCH: %zu games answered; joining %s's (%d of %d players, %llu ms) at %s\n",
                     static_cast<unsigned long long>(platform::vblank_count()), games.size(), b3native::online::display_name(g.name, g.number).c_str(), g.players,
                     g.max, static_cast<unsigned long long>(g.ping_ms), b3native::online::shorten_ips(g.endpoint).c_str());
        rejoin_endpoint_ = g.endpoint;
        rejoin_key_ = g.fingerprint_hex;
        auto_join_ = true;
        hub_rejoin();
        return;
    }
    std::fprintf(stderr, "[online-ui] VBlank %llu: QUICK MATCH: no open game (%zu answered)\n", static_cast<unsigned long long>(platform::vblank_count()), games.size());
    ask(tx(online_texts::kNoPublicQ), kQuickCreateAction, platform::OnlinePlayer{});
}

// online3: the popups' rows for the renderer's host panel (pcpage.h host_panel_open: a title, then a row a line)
// online redesign phase 2: the HUB screen (ours; the game's ONLINE page emptied under it)
inline std::string OnlineUi::screen_spec() {
    namespace t = online_texts;
    const bool streamer = b3native::platform::online_streamer();
    const std::string code = b3native::platform::online_short_code();
    const std::string code_value = code_copied_ ? tx(t::kCopied) : streamer ? tx(t::kHidden) : code;
    std::string s;
    s = game_text_utf8(183u, "ONLINE");
    s += "\tscreen";
    // (2026-12-17: not ONLINE / ONLINE -- our own heading, as the game draws one: ONLINE its red word, the player's
    //  own name on the right; the game's heading texts withheld under it, pcpage own_heading)
    s += "\nlogo\t" + game_text_utf8(183u, "ONLINE") + "\nheading\t" + b3native::platform::online_display_name();
    const auto friends = b3native::platform::online_friends();
    int on = 0, in_game = 0;
    for (const auto& f : friends) { on += f.state == 2; in_game += f.state >= 3; }
    const std::string labels[6] = {game_text_utf8(3163u, "QUICK MATCH"), game_text_utf8(1068u, "CREATE GAME"), own_hub_text(0), own_hub_text(1),
                                   own_hub_text(2), game_text_utf8(94u, "RECORDS")};
    const std::string descs[6] = {tx(t::kScreenDescQuick), tx(t::kScreenDescCreate), tx(t::kScreenDescFind), tx(t::kScreenDescCode),
                                  online_texts::online_text_n(t::kScreenDescFriends, lang(), {std::to_string(on), std::to_string(in_game)}), tx(t::kScreenDescRecords)};
    for (int i = 0; i < 6; ++i) {
        if (i == 5) {   // MY PROFILE (the redesign, §8: a first-time player's place to set a name -- it opens Options, where they are)
            std::string mp = tx(t::kMyProfileTitle);
            mp = online_screens::upper(mp);
            s += "\n" + std::to_string(kRowScreen0 + kScreenRowProfile) + "\ta\t0\t" + mp + "\t\t" + tx(t::kScreenDescProfile);
        }
        s += "\n" + std::to_string(kRowScreen0 + i) + "\ta\t0\t" + labels[i] + "\t\t" + descs[i];
    }
    s += "\n" + std::to_string(kRowScreen0 + kScreenRowTwoPlayer) + "\ta\t0\t" + online_screens::upper(tx(t::kTwoPlayerTitle)) + "\t\t" + tx(t::kScreenDescTwoPlayer);
    std::string me = display_.empty() ? tx(t::kQuickTitle) : display_;
    me = online_screens::upper(me);
    s += "\ncard\t" + me;
    const bool good = !check_result_.empty() && check_result_ == tx(t::kGood);
    // (the redesign: "Checking..." until the check says, then a plain result -- a "not checked yet" in a highlight read as a fault)
    s += "\ninfo\t" + tx(t::kScreenConnection) + "\t" + (check_result_.empty() ? tx(t::kChecking) : check_result_) + "\t" + (good ? "3DDC5A" : "");
    s += "\ninfo\t" + tx(t::kScreenYourCode) + "\t" + (code_value.empty() ? std::string("...") : code_value) + "\tFEAF20";   // (stage 1 polish: "..." until the key is in)
    s += "\ninfo\t" + tx(t::kScreenInvites) + "\t" + (b3native::platform::online_invites() ? tx(t::kScreenFromFriends) : tx(t::kOff));
    s += "\nnote\t" + tx(t::kScreenOptionsNote);
    s += "\ncard\t" + tx(t::kScreenFriendsOnline) + "\trows";
    screen_friends_.clear();   // (the friends shown: rows 101.., in a game first, then online; Enter: join or invite)
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& f : friends)
            if (screen_friends_.size() < 4 && ((pass == 0 && f.state >= 3) || (pass == 1 && f.state == 2))) screen_friends_.push_back(f);
    std::vector<std::string> hub_keys;
    for (const auto& f : screen_friends_) hub_keys.push_back(player_key_of(f));
    const std::vector<int> hub_rows = hub_friend_slots_.assign(hub_keys, platform::vblank_count());
    if (popup_ == kScreenPopup) note_list_change(hub_friend_slots_, kRowScreenFriend0);
    for (std::size_t i = 0; i < screen_friends_.size(); ++i) {
        const auto& f = screen_friends_[i];
        if (hub_rows[i] < 0) continue;   // (no free number now: not drawn -- never a number of the hub's own rows)
        s += "\n" + std::to_string(kRowScreenFriend0 + hub_rows[i]) + "\ta\t0\t" + (f.name.empty() ? std::string("Player") : f.name) + "\t" +
             (f.state >= 3 ? "F2B233" : "3DDC5A") + "\t" + tx(f.state >= 3 ? t::kStateInGame : t::kStateOnline);
    }
    if (screen_friends_.empty()) s += "\nnote\t" + tx(t::kScreenNoneOnline);
    s += "\nkey\ttriangle\tEsc\t" + tx(t::kScreenMainMenu);
    s += "\nkey\tcircle\tX\t" + tx(t::kOptions);
    s += "\nkey\tcross\tEnter\t" + tx(t::kScreenSelect) + "\tright";
    s += song_corner();
    if (hub_focus_) s += "\nfocus\t" + std::to_string(hub_focus_);
    s += "\nstyle\tC\nfullframe";   // (the redesign, §8 stage 1: the original ONLINE page's layout over the game's framing and globe)
    return s;
}

// online redesign phase 3: FIND GAMES as our screen -- the games the search found (no game page: a pick joins as a code does)
// test 6 (2026-12-16): one search for the three tabs -- the walk, the LAN and friends -- each tab showing its own of what it
// found; a tab switch searches nothing (each switch used to start again, dropping NEARBY's answers before they came), and
// Refresh while it looks is not a new search
inline void OnlineUi::find_screen_search() {
    namespace on = b3native::online;
    if (find_screen_searching_ && !find_screen_lan_ && b3native::platform::online_public_status() == 0) {
        std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES (screen): already looking\n", static_cast<unsigned long long>(platform::vblank_count()));
        return;
    }
    const unsigned src = on::PublicGame::kFromDht | on::PublicGame::kFromLan | on::PublicGame::kFromFriend;
    find_screen_lan_ = false;
    find_screen_base_.clear();
    find_screen_lan_next_ = platform::vblank_count() + 180;
    find_screen_searching_ = b3native::platform::online_public_start(false, src);
    find_screen_games_.clear();   // (stage 2: "Looking for games..." in the table's middle, not in the corner too)
    std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES (screen): looking (tab %u)\n", static_cast<unsigned long long>(platform::vblank_count()), find_screen_tab_);
}

inline std::string OnlineUi::find_screen_spec() {
    namespace t = online_texts;
    if (!find_screen_searching_ && popup_ == kFindScreenPopup && find_screen_lan_next_ && platform::vblank_count() >= find_screen_lan_next_) {   // (the LAN's ask again)
        find_screen_base_.clear();
        std::vector<platform::OnlinePublicGame> again;   // (a row that can't be joined asked again: a host still in its car
        for (const auto& g : find_screen_games_)         //  select, a seat freed, a race over -- its first answer was kept)
            if (g.source != b3native::online::PublicGame::kFromLan) {
                find_screen_base_.push_back(g);
                if (!g.joinable) again.push_back(g);
            }
        find_screen_lan_ = true;
        find_screen_lan_next_ = platform::vblank_count() + 180;
        find_screen_searching_ = b3native::platform::online_public_start(false, b3native::online::PublicGame::kFromLan);
        if (find_screen_searching_ && !again.empty()) b3native::platform::online_public_reask(again);
    }
    const bool over = find_screen_searching_ && b3native::platform::online_public_status() != 0;
    if (find_screen_searching_) {   // (its games so far while it looks -- NEARBY's come in a moment, the walk's in up to 25 s -- then all, nearest first)
        if (over) {
            find_screen_searching_ = false;
            if (!find_screen_lan_) { set_wait(""); find_screen_done_ = platform::vblank_count(); find_screen_failed_ = b3native::platform::online_public_unanswered(); }
            find_screen_lan_next_ = platform::vblank_count() + 180;
        }
        find_screen_games_ = b3native::platform::online_public_games();
        std::stable_sort(find_screen_games_.begin(), find_screen_games_.end(), [](const platform::OnlinePublicGame& a, const platform::OnlinePublicGame& b) { return a.ping_ms < b.ping_ms; });
        // (one host found twice -- its LAN address and its outside one, a router that loops back -- listed once, the nearest;
        //  a host this search answered again keeps that answer over the kept one of an earlier search, their sources joined)
        std::vector<platform::OnlinePublicGame> one;
        for (const auto& g : find_screen_games_) {
            bool seen = false;
            for (auto& o : one)
                if (o.fingerprint_hex == g.fingerprint_hex) { seen = true; o.source |= g.source; }
            if (!seen) one.push_back(g);
        }
        for (const auto& g : find_screen_base_) {
            bool seen = false;
            for (auto& o : one)
                if (o.fingerprint_hex == g.fingerprint_hex) {
                    seen = true;
                    o.source |= g.source;
                    if (over && o.joinable && !g.joinable)   // (said once, at the search's end)
                        std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES (screen): %s's game asked again: joinable now\n",
                                     static_cast<unsigned long long>(platform::vblank_count()), o.name.c_str());
                }
            if (!seen) one.push_back(g);
        }
        std::stable_sort(one.begin(), one.end(), [](const platform::OnlinePublicGame& a, const platform::OnlinePublicGame& b) { return a.ping_ms < b.ping_ms; });
        find_screen_games_ = std::move(one);
        static std::size_t lan_said = ~std::size_t(0);
        if (over && (!find_screen_lan_ || find_screen_games_.size() != lan_said))   // (the LAN's asks again: said when the count changes)
            std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES (screen): %zu games%s\n", static_cast<unsigned long long>(platform::vblank_count()), find_screen_games_.size(),
                         find_screen_lan_ ? " (the LAN asked again)" : "");
        if (over && !find_screen_games_.empty() && (!find_screen_lan_ || find_screen_games_.size() != lan_said))   // (a tab's search over, or the LAN's again with more)
            b3native::test_events::fire("games");   // (checks: FIND GAMES lists a game -- a step's pick waits for it)
        if (over) lan_said = find_screen_games_.size();
    }
    std::string s = own_hub_text(0) + "\tscreenwide";
    s += "\ntabs\t" + tx(t::kFindAll) + "|" + tx(t::kFindNearby) + "|" + tx(t::kFindFriends) + "\t" + std::to_string(find_screen_tab_);
    s += "\ntabsright\t" + tx(t::kScreenMaxPing) + ": " + ((b3native::platform::online_max_ping() ? std::to_string(b3native::platform::online_max_ping()) + " ms" : tx(t::kScreenAny)));
    s += "\ncols\t-150|-270|510|606";
    s += "\nhead\t" + tx(t::kScreenHost) + "|" + tx(t::kScreenMode) + "|" + tx(t::kTrackWord) + "|" + tx(t::kScreenPlayers) + "|" + tx(t::kScreenPing);
    find_screen_shown_.clear();
    const unsigned tab_src = find_screen_tab_ == 1 ? static_cast<unsigned>(b3native::online::PublicGame::kFromLan) : find_screen_tab_ == 2 ? static_cast<unsigned>(b3native::online::PublicGame::kFromFriend) : 0u;
    for (std::size_t j = 0; j < find_screen_games_.size() && find_screen_shown_.size() < 24; ++j)
        if ((!tab_src || (find_screen_games_[j].source & tab_src)) &&
            (!b3native::platform::online_max_ping() || find_screen_games_[j].ping_ms <= static_cast<std::uint64_t>(b3native::platform::online_max_ping())))
            find_screen_shown_.push_back(find_screen_games_[j]);
    std::vector<std::string> find_keys;
    for (const auto& g : find_screen_shown_) find_keys.push_back(g.fingerprint_hex);
    const std::vector<int> find_rows = find_slots_.assign(find_keys, platform::vblank_count());
    if (popup_ == kFindScreenPopup) note_list_change(find_slots_, kRowFindGame0);
    for (std::size_t i = 0; i < find_screen_shown_.size(); ++i) {
        const auto& g = find_screen_shown_[i];
        if (find_rows[i] < 0) continue;
        const std::string name = g.name.empty() ? std::string("Player") : g.name;
        const char* col = g.ping_ms == 0 ? "#8CA0C0:" : g.ping_ms > 250 ? "#E5534B:" : g.ping_ms > 150 ? "#F2B233:" : "#3DDC5A:";
        // (stage 2: a game that can't be joined says why after its host's name -- the row dimmed, the tag amber)
        const t::T tag = g.why == 'F' ? t::kFindTagFull : g.why == 'R' ? t::kFindTagFriends : g.why == 'M' ? t::kFindTagMods : g.why == 'V' ? t::kFindTagVersion : t::kFindTagRacing;
        s += "\n" + std::to_string(kRowFindGame0 + find_rows[i]) + "\ta\t0\t" + name + (g.joinable ? std::string() : " [" + tx(tag) + "]") + "\t" +
             game_mode_name(g.params) + "|" + game_track_name(g.params) + "|" + std::to_string(g.players) + "/" + std::to_string(g.max) + "|" + col +
             (g.ping_ms ? std::to_string(g.ping_ms) + " ms" : std::string("--")) + "\t" + game_details(g, name) + (g.joinable ? std::string() : " " + tx(t::kScreenNotJoinable));
    }
    if (find_screen_shown_.empty()) {   // (stage 2: looking / none / no answer -- two lines in the table's middle)
        const bool failed = (!find_screen_searching_ || find_screen_lan_) && find_screen_failed_ && find_screen_tab_ != 1;
        s += "\ncard\t";
        if (find_screen_searching_ && !find_screen_lan_) s += "\nnote\t" + tx(t::kLookingGames) + "\nnote\t" + tx(t::kFindLookingSub);
        else if (failed) s += "\nnote\t" + tx(t::kFindFailed) + "\nnote\t" + tx(t::kFindFailedSub);
        else s += "\nnote\t" + tx(t::kFindNone) + "\nnote\t" + online_texts::online_text_n(t::kFindNoneSub, lang(), {game_text_utf8(1068u, "CREATE GAME"), game_text_utf8(3163u, "QUICK MATCH")});
    }
    s += "\nkey\ttriangle\tEsc\t" + tx(t::kScreenBackKey);
    s += "\nkey\tsquare\tV\t" + tx(t::kScreenRefresh);
    s += "\nkey\tr1\tQ / R\t" + tx(t::kScreenTabs);
    s += "\nkey\tcircle\tX\t" + tx(t::kScreenMaxPing);
    s += "\nkey\tcross\tEnter\t" + tx(t::kJoinWord) + "\tright";
    s += song_corner();
    s += "\nstyle\tC\nfullframe\nnoglobe";   // (§8 stage 2: the original game list's box and columns over the game's framing; no globe here)
    return s;
}

// §8 stage 2: FRIENDS -- the friends (in a game first, then online, then offline: a status each) and the recent players, in
// the C table; Enter joins a hosting friend / invites an online one / adds a recent player, V removes a friend, X FRIENDS'
// OPTIONS (ADD BY CODE, MY CODE); each question asked over it comes back to it
inline void OnlineUi::open_friends_screen(unsigned tab) {
    friends_tab_ = tab;
    platform::online_refresh_friends();   // (its friends looked up as it opens, as the game's list did: else each one stayed Offline)
    open_popup(kFriendsScreenPopup);
    set_heading(own_hub_text(2));
}

inline std::string OnlineUi::friends_screen_spec() {
    namespace t = online_texts;
    std::string s = own_hub_text(2) + "\tscreenwide";
    s += "\ntabs\t" + own_hub_text(2) + "|" + tx(t::kTabRecent) + "\t" + std::to_string(friends_tab_);
    s += "\nhead\t" + tx(t::kColPlayer) + (friends_tab_ == 0 ? "|" + tx(t::kColStatus) : std::string());
    s += "\nccols\t352";
    friends_shown_.clear();
    if (friends_tab_ == 0) {
        const auto all = b3native::platform::online_friends();
        for (int pass = 0; pass < 3; ++pass)   // (in a game, online, offline)
            for (const auto& f : all)
                if ((pass == 0 && f.state >= 3) || (pass == 1 && f.state == 2) || (pass == 2 && f.state < 2)) friends_shown_.push_back(f);
    } else {
        friends_shown_ = b3native::platform::online_recent_players();
    }
    std::vector<std::string> friend_keys;
    for (std::size_t i = 0; i < friends_shown_.size() && i < 64; ++i) friend_keys.push_back(player_key_of(friends_shown_[i]));
    const std::vector<int> friend_rows = friends_slots_.assign(friend_keys, platform::vblank_count());
    if (popup_ == kFriendsScreenPopup) note_list_change(friends_slots_, kRowFindGame0);
    for (std::size_t i = 0; i < friends_shown_.size() && i < 64; ++i) {
        const auto& f = friends_shown_[i];
        if (friend_rows[i] < 0) continue;
        const std::string name = f.name.empty() ? std::string("Player") : b3native::online::display_name(f.name, f.number);
        std::string status, desc;
        if (friends_tab_ == 0) {
            const bool hosting = f.state == 4 && !b3native::platform::online_friend_endpoint(f.pub).empty();
            const bool looking = f.shared && f.state == 0;   // (its first lookup not over yet: never "offline" before it is)
            status = f.state >= 3 ? "#F2B233:" + tx(t::kStateInGame) : f.state == 2 ? "#3DDC5A:" + tx(t::kStateOnline)
                   : !f.shared ? "#8CA0C0:" + tx(t::kStateNotShared) : looking ? "#8CA0C0:" + tx(t::kChecking) : "#8CA0C0:" + tx(t::kStateOffline);   // (item 8a: no presence id yet: said so)
            desc = looking ? tx(t::kLookingFriend)
                           : online_texts::online_text_n(hosting ? t::kDescFriendHosting : f.state >= 3 ? t::kDescFriendInGame : f.state == 2 ? t::kDescFriendOnline
                                                         : !f.shared ? t::kDescFriendNotShared : t::kDescFriendOffline,
                                                         lang(), {name});
        } else {
            status.clear();   // (no status: someone raced with)
            desc = online_texts::online_text_n(t::kDescRecentAdd, lang(), {name});
        }
        s += "\n" + std::to_string(kRowFindGame0 + friend_rows[i]) + "\ta\t0\t" + name + "\t" + status + "\t" + desc;
        // (check runs only -- native_play --strict: a friend's row as shown, logged when it changes, its colour left out;
        //  never in a player's log: a friend's name and when they play stay out of bug reports)
        static const bool check_run = [] { const char* e = std::getenv("B3NATIVE_STRICT_RUN"); return e && *e == '1'; }();
        if (check_run && friends_tab_ == 0) {
            const std::string shown = (status.size() > 8 && status[0] == '#' ? status.substr(8) : status) + " | " + desc;
            std::string& said = friends_row_said_[name];
            if (said != shown) {
                said = shown;
                std::fprintf(stderr, "[online-ui] VBlank %llu: FRIENDS' row %s: %s\n", static_cast<unsigned long long>(platform::vblank_count()), name.c_str(), shown.c_str());
            }
        }
    }
    if (friends_shown_.empty()) {
        s += "\ncard\t";
        if (friends_tab_ == 0) s += "\nnote\t" + tx(t::kFriendsNone) + "\nnote\t" + tx(t::kFriendsNoneSub);
        else s += "\nnote\t" + tx(t::kRecentNone) + "\nnote\t" + tx(t::kRecentNoneSub);
    }
    s += "\nkey\ttriangle\tEsc\t" + tx(t::kScreenBackKey);
    s += "\nkey\tcircle\tX\t" + tx(t::kOptions);
    if (friends_tab_ == 0 && !friends_shown_.empty()) s += "\nkey\tsquare\tV\t" + tx(t::kWordRemove);
    s += "\nkey\tr1\tQ / R\t" + tx(t::kScreenTabs);
    if (!friends_shown_.empty()) {   // (Cross's word as Enter acts on the focused friend: JOIN on one hosting, none on one not met yet)
        t::T word = friends_tab_ == 0 ? t::kInviteWord : t::kWordAdd;
        bool shown = true;
        if (friends_tab_ == 0 && panel_focus_popup_ == popup_ && panel_focus_ >= kRowFindGame0) {
            const std::string key = friends_slots_.key(panel_focus_ - kRowFindGame0);
            for (const auto& f : friends_shown_)
                if (!key.empty() && player_key_of(f) == key) {
                    if (f.state == 4 && !b3native::platform::online_friend_endpoint(f.pub).empty()) word = t::kJoinWord;
                    else if (!f.shared) shown = false;
                    break;
                }
        }
        if (shown) s += "\nkey\tcross\tEnter\t" + tx(word) + "\tright";
    }
    s += song_corner();
    s += "\nextraid\nstyle\tC\nfullframe\nnoglobe";
    return s;
}

// RECORDS: the head-to-head records (each player raced: races, ahead, behind) in the C table
inline std::string OnlineUi::records_screen_spec() {
    namespace t = online_texts;
    std::string s = game_text_utf8(94u, "RECORDS") + "\tscreenwide";
    s += "\nhead\t" + tx(t::kColPlayer) + "|" + tx(t::kColRaces) + "|" + tx(t::kColAhead) + "|" + tx(t::kColBehind);
    s += "\nccols\t420|503|586";
    const auto h = platform::online_head_to_head();
    for (std::size_t i = 0; i < h.size() && i < 64; ++i) {
        const std::string name = h[i].name.empty() ? std::string("Player") : h[i].name;
        s += "\n" + std::to_string(kRowFindGame0 + static_cast<int>(i)) + "\ta\t0\t" + name + "\t" + std::to_string(h[i].races) + "|#3DDC5A:" +
             std::to_string(h[i].ahead) + "|#F2B233:" + std::to_string(h[i].behind) + "\t" +
             (h[i].races == 1 ? online_texts::online_text_n(t::kRecordsLineOne, lang(), {name, std::to_string(h[i].ahead), std::to_string(h[i].behind)})   // (one race: its singular)
                              : online_texts::online_text_n(t::kRecordsLine, lang(), {name, std::to_string(h[i].races), std::to_string(h[i].ahead), std::to_string(h[i].behind)}));
    }
    if (h.empty()) s += "\ncard\t\nnote\t" + tx(t::kRecordsNone) + "\nnote\t" + tx(t::kRecordsNoneSub);
    s += "\nkey\ttriangle\tEsc\t" + tx(t::kScreenBackKey);
    s += song_corner();
    s += "\nstyle\tC\nfullframe\nnoglobe";
    return s;
}

// twoplayer: TWO-PLAYER MODES (the hub's style C: its rows large, the player's line under them, a card at the globe's
// bracket, the focused row's words in the ticker's place). The choice: HOST, JOIN WITH CODE; HOST's wait: COPY CODE,
// CANCEL, the code at the bracket
inline std::string OnlineUi::two_player_spec() {
    namespace t = online_texts;
    const std::string title = online_screens::upper(tx(t::kTwoPlayerTitle));
    std::string s = title + "\tscreen";
    s += "\nlogo\t" + game_text_utf8(183u, "ONLINE") + "\nheading\t" + title;
    const auto row = [&](int k, const std::string& label, const std::string& desc) {
        s += "\n" + std::to_string(kRowTwoPlayer0 + k) + "\ta\t0\t" + label + "\t\t" + desc;
    };
    if (tp_state_ == 0) {
        row(0, tx(t::kTwoPlayerHost), tx(t::kTwoPlayerDescHost));
        row(1, online_screens::upper(tx(t::kJoinWithCodeTitle)), tx(t::kTwoPlayerDescJoin));
    } else {
        row(2, online_screens::upper(tx(t::kCopyCode)), tx(t::kTwoPlayerWaitHint));
        row(3, tx(t::kCancelRow), tx(t::kTwoPlayerWaitHint));
    }
    std::string me = display_.empty() ? tx(t::kQuickTitle) : display_;
    s += "\ncard\t" + online_screens::upper(me);
    s += "\ninfo\t" + tx(t::kTwoPlayerSaveL) + "\t" + tx(t::kTwoPlayerSaveHost) + "\tFEAF20";
    s += "\ninfo\t" + tx(t::kTwoPlayerYoursL) + "\t" + tx(t::kTwoPlayerUntouched) + "\t3DDC5A";
    if (tp_state_ == 0) {
        s += "\ncard\t" + tx(t::kTwoPlayerHow);
        for (const t::T k : {t::kTwoPlayerHow1, t::kTwoPlayerHow2, t::kTwoPlayerHow3, t::kTwoPlayerHow4}) s += "\nnote\t" + tx(k);
    } else {
        const bool streamer = b3native::platform::online_streamer();
        const std::string code = b3native::platform::online_two_player_code();   // (this wait's: the short code and four new symbols)
        s += "\ncard\t" + tx(t::kTwoPlayerWaiting);
        s += "\ninfo\t" + tx(t::kScreenYourCode) + "\t" + (code.empty() ? std::string("...") : streamer ? tx(t::kHidden) : code) + "\tFEAF20";
        s += "\nnote\t" + tx(t::kTwoPlayerHow1);
        s += "\nnote\t" + tx(t::kTwoPlayerHow2);
    }
    s += "\nkey\ttriangle\tEsc\t" + tx(tp_state_ == 0 ? t::kScreenBackKey : t::kChatCancel);
    s += "\nkey\tcross\tEnter\t" + tx(t::kScreenSelect) + "\tright";
    s += song_corner();
    s += "\nstyle\tC\nfullframe";
    return s;
}

inline void OnlineUi::two_player_event(const std::string& line) {
    const std::uint64_t v = platform::vblank_count();
    if (line == "b") {   // Back: the host's wait back to the choice; the choice back to the hub
        if (tp_state_ == 1) { tp_state_ = 0; tp_hosting_ = false; b3native::platform::online_two_player_host(false, 0); std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: the wait cancelled\n", static_cast<unsigned long long>(v)); return; }
        if (panel_.close) panel_.close();
        return;
    }
    if (line[0] != 'a') return;
    const int k = std::atoi(line.c_str() + 2) - kRowTwoPlayer0;
    if (k == 0) {   // HOST: the wait; a friend's request answered (platform: the pairing), then both restart
        tp_state_ = 1;
        tp_hosting_ = true;
        const char* tb = std::getenv("B3NATIVE_TWO_PLAYER_BOOT_TO");   // (checks: the session's START AT, not the ini's)
        b3native::platform::online_two_player_host(true, tb && *tb ? std::atoi(tb) : g_start_at ? g_start_at() : 0);
        std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: HOST (waiting for a friend)\n", static_cast<unsigned long long>(v));
        b3native::test_events::fire("twoplayer-host");
    } else if (k == 1) {   // JOIN WITH CODE: the code keypad, titled TWO-PLAYER MODES
        std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: JOIN WITH CODE\n", static_cast<unsigned long long>(v));
        kp_tp_next_ = true;
        if (panel_.close) panel_.close();
    } else if (k == 2) {   // COPY CODE: this wait's code to the clipboard
        if (clipboard_) clipboard_(b3native::platform::online_two_player_code().c_str());
        std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: the code copied\n", static_cast<unsigned long long>(v));
    } else if (k == 3) {
        tp_state_ = 0;
        tp_hosting_ = false;
        b3native::platform::online_two_player_host(false, 0);
        std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: the wait cancelled\n", static_cast<unsigned long long>(v));
    }
}

// twoplayer: the pairing's answer polled (the host waiting, or a joiner asking); go: both games restart into the session
inline void OnlineUi::two_player_frame() {
    namespace t = online_texts;
    if (g_two_player_restart) return;
    std::string name;
    bool is_friend = false;
    unsigned qid = 0;
    if (tp_hosting_ && !tp_question_ && popup_ == kTwoPlayerPopup && b3native::platform::online_two_player_asking(&name, &is_friend, &qid)) {
        tp_question_ = true;   // (the wait screen closed for the question; the wait goes on)
        tp_question_id_ = qid;
        if (panel_.close) panel_.close();
        ask(txf(is_friend ? t::kTwoPlayerJoinQFriend : t::kTwoPlayerJoinQ, name), kTwoPlayerAcceptAction, platform::OnlinePlayer{});
        std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: %s asks to join: the host asked\n",
                     static_cast<unsigned long long>(platform::vblank_count()), name.c_str());
        b3native::test_events::fire("twoplayer-ask");
        return;
    }
    const bool asking = popup_ == kKeypadPopup && kp_tp_ && kp_tp_asking_;
    if (!tp_hosting_ && !asking) return;
    if (asking) {   // (the joiner's line: joining in the host's language, when taken; then waiting for the host's answer)
        std::string adopted, note;
        if (b3native::platform::online_two_player_adopted(&adopted))
            note = txf(t::kTwoPlayerAdopting, adopted.empty() ? std::string("-") : b3asset::language::name_of(b3asset::language::normalise(adopted)));
        if (b3native::platform::online_two_player_told_to_wait()) note += (note.empty() ? "" : " ") + tx(t::kTwoPlayerWaitingHost);
        if (!note.empty() && note != kp_note_) {
            kp_note_ = note;
            std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: %s\n", static_cast<unsigned long long>(platform::vblank_count()), note.c_str());
        }
    }
    platform::TwoPlayerGo go;
    std::string why;
    const int st = b3native::platform::online_two_player_status(&go, &why);
    if (st == 1) { tp_hosting_ = false; two_player_go(go); return; }
    if (st == -1 && asking) {
        kp_tp_asking_ = false;
        const t::T w = why == "differs" ? t::kTwoPlayerDiffers : why == "language" ? t::kTwoPlayerDiffLanguage : why == "voices" ? t::kTwoPlayerDiffVoices
                     : why == "disc" ? t::kTwoPlayerDiffDisc : why == "text" ? t::kTwoPlayerLanguage : why == "said-no" ? t::kTwoPlayerSaidNo
                     : why == "busy" ? t::kTwoPlayerBusy : why == "cancelled" ? t::kTwoPlayerHostStopped : why == "clock" ? t::kTwoPlayerClock
                     : why == "refused" ? t::kTwoPlayerNotHosting : t::kTwoPlayerNoAnswer;
        kp_note_ = txf(t::kTwoPlayerFailed, tx(w));
        std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: not started (%s)\n", static_cast<unsigned long long>(platform::vblank_count()), why.c_str());
    }
}
inline void OnlineUi::open_two_player_wait() {   // TWO-PLAYER MODES' host's wait again (after a No to a request)
    tp_state_ = 1;
    open_popup(kTwoPlayerPopup);
    set_heading(online_screens::upper(tx(online_texts::kTwoPlayerTitle)));
}
inline void OnlineUi::two_player_go(const platform::TwoPlayerGo& go) {
    std::vector<std::string> a;
    if (go.host)
        a = {"--two-player-host", std::to_string(go.port), "--two-player-peer", go.peer_key_hex, "--two-player-peer-ep", go.peer_ep};
    else
        a = {"--two-player-join", go.peer_ep, "--two-player-pin", go.pin_hex, "--two-player-port", std::to_string(go.port)};
    a.push_back("--two-player-code");
    a.push_back(go.code);
    if (go.adopt) {   // (the host's LANGUAGE / VOICES for this session: this install gives the same text with them)
        a.insert(a.end(), {"--two-player-lang", go.adopt_setting.empty() ? std::string("-") : go.adopt_setting, "--two-player-voices",
                           std::to_string(go.adopt_voices)});
    }
    g_two_player_args = a;
    g_two_player_boot_to = go.boot_to;
    g_two_player_restart = true;
    std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: both games restart into the session (%s, START AT %d)\n",
                 static_cast<unsigned long long>(platform::vblank_count()), go.host ? "the host" : "the joiner", go.boot_to);
    show_message(tx(online_texts::kTwoPlayerStarting), online_screens::upper(tx(online_texts::kTwoPlayerTitle)));
}

inline void OnlineUi::friends_screen_event(const std::string& line) {
    namespace t = online_texts;
    if (line == "b") { friends_back_ = friends_opts_next_ = false; if (panel_.close) panel_.close(); return; }
    if (popup_ != kFriendsScreenPopup) return;   // (RECORDS: Back only)
    if (line == "<" || line == ">") { friends_tab_ ^= 1u; return; }
    if (line == "o") {   // FRIENDS' OPTIONS (ADD BY CODE, MY CODE): in place of FRIENDS, back to it after -- the screen closed
        friends_back_ = true;   //  first, the Options opened on its close ("x"), as the keypad and the invite pick are
        friends_opts_next_ = true;
        if (panel_.close) panel_.close();
        return;
    }
    const bool act = line[0] == 'a', remove = line[0] == 's' && line.size() > 2;
    if (!act && !remove) return;
    // (by identity: the player the row named when it was drawn -- REMOVE never on another one; gone: nothing)
    if (enter_after_list_moved("FRIENDS (screen)")) return;
    const std::string key = friends_slots_.key(std::atoi(line.c_str() + 2) - kRowFindGame0);
    std::size_t k = friends_shown_.size();
    for (std::size_t i = 0; !key.empty() && i < friends_shown_.size(); ++i) if (player_key_of(friends_shown_[i]) == key) { k = i; break; }
    if (k >= friends_shown_.size()) {
        std::fprintf(stderr, "[online-ui] VBlank %llu: FRIENDS (screen): the player on that row is gone: nothing done\n", static_cast<unsigned long long>(platform::vblank_count()));
        return;
    }
    const platform::OnlinePlayer f = friends_shown_[k];
    const std::string name = f.name.empty() ? std::string("Player") : f.name;
    friends_back_ = true;
    // (the question waits for this screen to close -- ask() queues it behind an open popup -- then FRIENDS again after it)
    if (remove) { if (friends_tab_ == 0) ask(txf(t::kRemoveQ, name), kRemoveAction, f); else friends_back_ = false; }
    else if (friends_tab_ == 1) ask(txf(t::kAddQ, name), kAddAction, f);
    else if (f.state == 4 && !b3native::platform::online_friend_endpoint(f.pub).empty()) ask(txf(t::kJoinQ, name), kJoinFriendAction, f);
    else if (!f.shared) {   // (not met yet: no invite can reach them -- the row's own line, not a question)
        show_message(online_texts::online_text_n(t::kDescFriendNotShared, lang(), {b3native::online::display_name(f.name, f.number)}));
        std::fprintf(stderr, "[online-ui] VBlank %llu: FRIENDS (screen): Enter on a friend not met yet: the row's line said\n", static_cast<unsigned long long>(platform::vblank_count()));
    }
    else ask(txf(t::kInviteQ, name), kInviteAction, f);
    if (friends_back_ && panel_.close) panel_.close();   // (online, or not seen yet: the invite is resent for a while -- a friend
                                                          //  whose presence has not come yet is still invited, as the old list did)
}

inline std::string OnlineUi::popup_spec() {
    if (popup_ == kScreenPopup) return screen_spec();
    if (popup_ == kFindScreenPopup) return find_screen_spec();
    if (popup_ == kFriendsScreenPopup) return friends_screen_spec();
    if (popup_ == kRecordsScreenPopup) return records_screen_spec();
    if (popup_ == kTwoPlayerPopup) return two_player_spec();
    std::string spec = popup_spec_body();
    if (popup_ == kCreatePopup && screen_base_) {   // createpopup: CREATE GAME over the hub (a full screen over a drawn base): the
        // hub's own heading as its own too, drawn where the dimmed one is -- the game's heading texts then withheld (pcpage
        // own_heading counts a screen's own lines, not a base under a screen)
        const std::size_t nl = spec.find('\n');
        spec.insert(nl == std::string::npos ? spec.size() : nl,
                    "\nlogo\t" + game_text_utf8(183u, "ONLINE") + "\nheading\t" + b3native::platform::online_display_name());
    }
    if (screen_base_) {   // (over the HUB screen: opaque, so the screen's rows never read through it)
        const std::size_t nl = spec.find('\n');
        if (spec.substr(0, nl).find('\t') == std::string::npos) spec.insert(nl == std::string::npos ? spec.size() : nl, "\topaque");
    }
    return spec;
}

inline std::string OnlineUi::popup_spec_body() {
    namespace t = online_texts;
    auto row = [&](int id, bool action, std::size_t value, t::T label, const std::vector<std::string>& values, t::T desc) {
        std::string v;
        for (std::size_t i = 0; i < values.size(); ++i) v += (i ? "|" : "") + values[i];
        return "\n" + std::to_string(id) + "\t" + (action ? "a" : "c") + "\t" + std::to_string(value) + "\t" + tx(label) + "\t" + v + "\t" + tx(desc);
    };
    const bool streamer = b3native::platform::online_streamer();
    const std::string code = b3native::platform::online_short_code();
    const std::string code_value = code_copied_ ? tx(t::kCopied) : streamer ? tx(t::kHidden) : code;
    std::string s;

    if (popup_ == kQuickPopup) {   // Options (MY PROFILE folded in): titled with this player's Name#number, its own number shown
        s = display_.empty() ? tx(t::kQuickTitle) : display_;
        s = online_screens::upper(s);
        s += row(kRowCopyCode, true, 0, t::kMyCodeRow, {code_value}, t::kDescCopy);
        s += row(kRowStreamer, false, streamer ? 1 : 0, t::kStreamerRow, {tx(t::kOff), tx(t::kOn)}, t::kDescStreamer);
        s += row(kRowInvites, false, b3native::platform::online_invites() ? 0 : 1, t::kInvitesRow, {tx(t::kOn), tx(t::kOff)}, t::kDescInvites);
        s += row(kRowRouter, false, map_allowed_ ? 0 : 1, t::kRouterRow, {tx(t::kAuto), tx(t::kOff)}, t::kDescRouter);
        s += row(kRowCheck, true, 0, t::kCheckRow, {checking_ ? tx(t::kChecking) : check_result_}, t::kDescCheck);
        s += row(kRowNumber, true, 0, t::kChangeNumberRow, {""}, t::kDescNumber);
        s += row(kRowNewCode, true, 0, t::kNewCodeRow, {""}, t::kDescNewCode);
        s += row(kRowShowOnline, false, b3native::platform::online_show_online() ? 0 : 1, t::kShowOnlineRow, {tx(t::kOn), tx(t::kOff)}, t::kDescShowOnline);   // (item 8a: last, the rows above as they were)
    } else if (popup_ == kRoomPopup) {   // the waiting room's Circle (the design): its code, a friend invited, the host's settings
        s = tx(t::kOptions);
        s = online_screens::upper(s);
        s += "\topaque";
        const bool host = b3host::call_guest<int>(0x0026F410u, 0x01E32AE0u) != 0;
        s += row(kRowRoomCar, true, 0, t::kChangeCarRow, {""}, t::kDescChangeCar);
        if (room_type_ == 1) {   // Road Rage: SWITCH TEAMS, as the game's room OPTIONS offer it -- its own words (348; the team
            const bool red = b3host::load<std::uint8_t>(0x01E3D58Au) != 0;   //  as the value, "You are on the ... team" as its line)
            s += "\n" + std::to_string(kRowRoomTeam) + "\ta\t0\t" + game_text_utf8(348u, "SWITCH TEAMS") + "\t" + rr_word(red ? 766 : 765, red ? "RED TEAM" : "BLUE TEAM") +
                 "\t" + game_text_utf8(red ? 966u : 965u, red ? "You are on the red team" : "You are on the blue team");
        }
        s += row(kRowRoomCode, true, 0, t::kCopyCode, {code_value}, t::kDescRoomCode);
        s += row(kRowRoomLong, true, 0, t::kLongCode, {""}, t::kDescLongCode);
        s += row(kRowRoomInvite, true, 0, t::kInviteFriend, {""}, t::kDescInviteRoom);
        if (host) {
            s += row(kRowRoomSettings, true, 0, t::kGameSettingsRow, {""}, t::kDescGameSettings);
            s += row(kRowRoomWho, false, b3native::platform::online_friends_only() ? 1 : 0, t::kWhoCanJoin, {tx(t::kAnyone), tx(t::kFriendsOnly)}, t::kDescWhoCanJoin);
        }
    } else if (popup_ == kInvitePickPopup) {   // INVITE A FRIEND: the friends seen online
        s = tx(t::kInviteFriend);
        s = online_screens::upper(s);
        s += "\topaque";
        for (const auto& f : b3native::platform::online_friends()) {   // (one seen online while it is open: added below the others)
            bool in = false;
            for (const auto& q : pick_) in = in || q.pub == f.pub;
            if (!in && f.state >= 2 && pick_.size() < 6) pick_.push_back(f);
        }
        if (pick_.empty()) s += "\n" + std::to_string(kRowInfo) + "\ta\t0\t" + tx(t::kNoFriendsOnline) + "\t\t" + tx(t::kDescInviteRoom);
        for (std::size_t i = 0; i < pick_.size(); ++i)
            s += "\n" + std::to_string(kRowPick + static_cast<int>(i)) + "\ta\t0\t" + shown_name(pick_, pick_[i]) + "\t\t" + tx(t::kDescInviteRoom);
    } else if (popup_ == kCreatePopup) {   // CREATE GAME: the game options page's rows, WHO CAN JOIN, CREATE
        const b3host::gaddr pg = kGameOptionsPage;
        s = create_edit_ ? tx(t::kGameSettingsRow) : game_text(1068);   // (CREATE GAME, the game's own words; the ROOM's GAME SETTINGS)
        s = online_screens::upper(s);
        s += "\tscreenform";   // (phase 5: a full screen -- the rows a form, the track's card beside it)
        std::string form_mode, form_region, form_track, form_laps, form_laps_label;
        bool form_laps_fixed = false;
        const int n = create_rows(pg);
        for (int r = 0; r < n; ++r) {
            const b3host::gaddr e = pg + 8 + 0x14 * r;
            const std::string label = read_u16(b3host::load<std::uint32_t>(e) & 0x01FFFFFFu);
            const b3host::gaddr vals = b3host::load<std::uint32_t>(e + 8) & 0x01FFFFFFu;
            const unsigned count = b3host::load<std::uint8_t>(e + 0xC), kind = b3host::load<std::uint8_t>(e + 0xD);
            int value = static_cast<int>(b3host::load<std::uint32_t>(create_field(pg, r)));
            std::vector<std::string> words;
            if (r == laps_row(pg) && kind == 5) {
                const int lo = b3host::load<std::uint16_t>(pg + 0x94), hi = b3host::load<std::uint16_t>(pg + 0x96);
                for (int k = lo; k <= hi && k - lo < 12; ++k) words.push_back(std::to_string(k));
                value -= lo;
            } else if (kind == 4) {   // (the crash junctions: every one the row has -- Random and up to 100 -- as the game's own page steps)
                for (unsigned k = 0; k < count; ++k) words.push_back(game_text(b3host::load<std::uint32_t>(vals + 4 * k)));
            } else if (kind == 3) {
                for (unsigned k = 0; k < count && k < 24; ++k) words.push_back(read_u16(b3host::load<std::uint32_t>(vals + 4 * k) & 0x01FFFFFFu));
            } else if (kind == 6) {
                words = {game_text(0x1BB), game_text(0x1BC)};
            } else if (kind == 5) {
                for (unsigned k = 0; k < count && k < 24; ++k) words.push_back(std::to_string(k));
            } else {
                words.push_back(read_u16(vals));
            }
            if (words.empty() || label.empty()) continue;
            if (value < 0 || static_cast<std::size_t>(value) >= words.size()) value = 0;
            std::string v;
            for (std::size_t k = 0; k < words.size(); ++k) v += (k ? "|" : "") + words[k];
            // (its line under it: the row's meaning, or why CREATE was refused)
            const int m = create_mode(pg);
            const online_texts::T d = r == 0 ? t::kDescMode : r == laps_row(pg) ? t::kDescLaps
                                      : m <= 1 && r == 1 ? t::kDescRegion : (m <= 1 && r == 2) || (m >= 2 && r == 1) ? t::kDescTrack
                                      : m == 1 && r >= 5 ? t::kDescTeams : t::kDescSeries;
            s += "\n" + std::to_string(kRowCreateBase + r) + "\tc\t" + std::to_string(value) + "\t" + label + "\t" + v + "\t" + (create_note_.empty() ? tx(d) : create_note_);
            const std::string shown = words[static_cast<std::size_t>(value)];
            if (d == t::kDescMode) form_mode = shown;
            else if (d == t::kDescRegion) form_region = shown;
            else if (d == t::kDescTrack) form_track = shown;
            else if (d == t::kDescLaps) { form_laps = shown; form_laps_label = label; form_laps_fixed = words.size() <= 1; }
        }
        const int who = b3host::load<std::uint32_t>(kCreateOptionsPage + 0xE4) & 1;
        s += row(kRowCreateWho, false, static_cast<std::size_t>(who), t::kWhoCanJoin, {tx(t::kAnyone), tx(t::kFriendsOnly)}, t::kDescWhoCanJoin);
        if (b3native::online_seats::two_player_mode(create_mode(kGameOptionsPage)))   // (twoplayer: Team Crush / Double Impact: two, not raised)
            s += row(kRowCreatePlayers, false, 0, t::kScreenPlayers, {"2"}, t::kDescPlayers);
        else
            s += row(kRowCreatePlayers, false, static_cast<std::size_t>(create_seats(kGameOptionsPage) - 2), t::kScreenPlayers, {"2", "3", "4", "5", "6"},
                     t::kDescPlayers);   // (the game's seats: the host's MAXSIZE)
        if (create_mode(kGameOptionsPage) == 0)   // TAKEDOWNS: RACE's alone (Road Rage's slams are its own rule)
            s += row(kRowCreateTakedowns, false, create_takedowns_ ? 1 : 0, t::kTakedownsRow, {tx(t::kTakedownsOriginal), tx(t::kTakedownsEasier)}, t::kDescTakedowns);
        s += "\n" + std::to_string(kRowCreateGo) + "\ta\t0\t" + (create_edit_ ? tx(t::kSaveRow) : game_text(1068)) + "\t\t" +
             (!create_note_.empty() ? create_note_ : tx(create_edit_ ? t::kDescSave : t::kAnyoneNotice));
        {   // the track's card: its name, the race as chosen so far
            std::string ct = form_track.empty() ? game_text(1068) : form_track;
            ct = online_screens::upper(ct);
            s += "\ncard\t" + ct;
            if (!form_mode.empty()) s += "\ninfo\t" + tx(t::kRoomModeL) + "\t" + form_mode;
            if (!form_region.empty()) s += "\ninfo\t" + tx(t::kRegionWord) + "\t" + form_region;
            // (the laps row's value -- in a crash mode its rounds, under the row's own word; a row with nothing to say, none)
            if (!form_laps.empty() && !(create_mode(kGameOptionsPage) >= 2 && form_laps_fixed))   // (Team Crush's one fixed mark: no line)
                s += "\ninfo\t" + (create_mode(kGameOptionsPage) >= 2 && !form_laps_label.empty() ? online_screens::sentence_case(form_laps_label) : tx(t::kRoomLapsL)) + "\t" + form_laps;
            if (create_mode(kGameOptionsPage) == 0)   // (TAKEDOWNS: a Race's, as THE RACE card says it)
                s += "\ninfo\t" + tx(t::kRoomTakedownsL) + "\t" + tx(create_takedowns_ ? t::kTakedownsEasier : t::kTakedownsOriginal);
            s += "\ninfo\t" + tx(t::kRoomWhoL) + "\t" + tx(who ? t::kRoomFriendsOnly : t::kRoomAnyone);
            s += "\ninfo\t" + tx(t::kPlayersWord) + "\t" + std::to_string(create_seats(kGameOptionsPage));
        }
        s += "\nkey\ttriangle\tEsc\t" + tx(t::kScreenBackKey);
        s += "\nkey\tdpad-lr\tArrows\t" + tx(t::kFormKeys);
        s += "\nkey\tcross\tEnter\t" + tx(t::kScreenSelect) + "\tright";
        s += song_corner();
    } else if (popup_ == kKeypadPopup && kp_chat_) {   // [menus hook] (d) the chat keyboard: online's keypad, the chat's keys
        return menus_chat_spec();
    } else if (popup_ == kKeypadPopup) {   // the code keypad (b3settings grid): its entry, the keys, DELETE / PASTE / DONE
        s = kp_tp_ ? online_screens::upper(tx(t::kTwoPlayerTitle)) : tx(kp_add_ ? t::kAddByCode : t::kJoinWithCodeTitle);
        s = online_screens::upper(s);
        const std::string title = s;
        s += "\tkeypad\t" + kp_entry() + "\t" + tx(t::kTypeWord) + "\t" + tx(t::kDeleteWord) + "\t" + tx(t::kDoneWord);
        // (our own heading: ONLINE, the keypad's title -- over the hub the game's heading is withheld: menus' owner shots)
        s += "\nlogo\t" + game_text_utf8(183u, "ONLINE") + "\nheading\t" + title;
        for (const char* k = kCodeKeys; *k; ++k)
            s += "\n" + std::to_string(kKeyBase + *k) + "\ta\t0\t" + std::string(1, *k) + "\t\t" + kp_note_;
        s += "\n" + std::to_string(kKeyDelete) + "\ta\t0\t" + tx(t::kDeleteWord) + "\t\t" + kp_note_;
        s += "\n" + std::to_string(kKeyPaste) + "\ta\t0\t" + tx(t::kPasteWord) + "\t\t" + kp_note_;
        s += "\n" + std::to_string(kKeyDone) + "\ta\t0\t" + tx(t::kDoneWord) + "\t\t" + kp_note_;
        // (§8 stage 2: in C over the game's framing, the screen's title in the heading; the shared key strip)
        s += "\nkey\ttriangle\tEsc\t" + tx(t::kScreenBackKey);
        s += "\nkey\tsquare\tBackspace\t" + tx(t::kDeleteWord);
        s += "\nkey\tstart\tEnter\t" + tx(t::kDoneWord) + "\tright";
        s += song_corner();
        s += "\nstyle\tC\nfullframe\nnoglobe";
        {
            std::string h = kp_tp_ ? online_screens::upper(tx(t::kTwoPlayerTitle)) : tx(kp_add_ ? t::kAddByCode : t::kJoinWithCodeTitle);
            h = online_screens::upper(h);
            if (screen_title_ != h) set_heading(h);   // (once: the spec is built each VBlank)
        }
        return s;   // (no "opaque": nothing of the hub under it)
    } else if (popup_ == kConnectingPopup) {   // ONLINE at once: the sign-in behind it (no rows to choose: one line)
        s = tx(t::kOnlineTitle) + "\tnote";
        s += "\n" + std::to_string(kRowInfo) + "\ta\t0\t" + tx(t::kConnectingWord) + "\t\t" + display_;
    } else if (popup_ == kMessagePopup) {   // a message: the text as the rows' description (the panel wraps it)
        std::string d = box_text_;
        for (char& c : d) if (c == '\n') c = ' ';
        s = msg_title_ + "\tbig";
        auto msg_row = [&](int id, t::T label) { return "\n" + std::to_string(id) + "\ta\t0\t" + tx(label) + "\t\t" + d; };
        if (msg_ask_) s += msg_row(kRowYes, t::kYesWord) + msg_row(kRowNo, t::kNoWord);
        else s += msg_row(kRowOk, t::kOkWord);
    } else if (popup_ == kRoomPlayerPopup) {
        s = room_player_.name.empty() ? std::string("Player") : room_player_.name;   // (the room's names are bare: the lobby's personas)
        s = online_screens::upper(s);
        s += "\topaque";
        const bool is_friend = room_player_.state == 1;
        // [menus hook] the card (§7.5): ADD AS FRIEND first (one press); MUTE (this session: the player's chat lines show
        // nothing; online_screens.h RoomState); KICK (the host's); REMOVE FRIEND last and asked first (never the default row:
        // a stray Enter unfriended in a check)
        if (!is_friend) s += row(kRowFriendToggle, true, 0, t::kAddAsFriend, {""}, t::kMenusDescAddFriend);
        s += row(kRowMenusMute, true, 0, menus_room_.is_muted(menus_key_id(room_player_.pub)) ? t::kMenusUnmute : t::kMenusMute, {""}, t::kMenusDescMute);
        if (b3host::call_guest<int>(0x0026F410u, 0x01E32AE0u) != 0) s += row(kRowKick, true, 0, t::kKick, {""}, t::kDescKick);   // (the host's)
        if (is_friend) s += row(kRowFriendToggle, true, 0, t::kRemoveAsFriend, {""}, t::kDescRemove);
    } else {
        s = std::string(online_texts::online_text(t::kFriendsTitle, lang())) + ": " + tx(t::kOptions);
        s = online_screens::upper(s);
        if (!friends_back_) s += row(kRowAddRecent, true, 0, t::kAddRecent, {""}, t::kDescAddRecent);   // (over FRIENDS: its tab and V do these)
        s += row(kRowAddByCode, true, 0, t::kAddByCode, {""}, t::kDescAddCode);
        if (!friends_back_ && !b3native::platform::online_friends().empty()) s += row(kRowRemove, true, 0, t::kRemoveFriend, {""}, t::kDescRemove);
        s += row(kRowMyCode, true, 0, t::kMyCodeRow, {code_value}, t::kDescCopy);
    }
    return s;
}

inline void OnlineUi::open_popup(Popup which) {
    if (!panel_.open || popup_ != kNoPopup) return;
    popup_ = which;
    code_copied_ = false;
    // (online redesign: a popup over the ONLINE page's main rows has the HUB screen dimmed under it, as the mocks)
    screen_base_ = which != kScreenPopup && which != kFindScreenPopup && screens_on() && hub_mode_ == kMain && !account_.empty() &&
                   (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kHubPage;   // (createpopup: CREATE GAME's popup too -- the hub is still up)
    popup_spec_ = popup_spec();
    if (panel_.base) panel_.base(screen_base_ ? screen_spec().c_str() : "");
    if (panel_.open(popup_spec_.c_str()) != 1) {
        popup_ = kNoPopup;
        if (screen_base_ && panel_.base) panel_.base("");
        screen_base_ = false;
        return;
    }
    if (panel_.opened) panel_.opened();
    if (screen_base_)   // (our hub under the popup, dimmed: a landing on it -- polish's guard_strict, pkgcheck's landed)
        std::fprintf(stderr, "online guard: mark hub at VBlank %llu\n", static_cast<unsigned long long>(platform::vblank_count()));
    popup_page_ = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
    if (!popup_page_) popup_page_ = kHubPage;   // (between pages, as after a row's event: the ONLINE page's)
    if (popup_page_ == kHubPage && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kHubPage && which != kConnectingPopup)
        set_prompts(which == kScreenPopup ? 0u : 0x1000004u);   // (the page's bar while it is up: no Options; Back closes it; a screen: none, its own strip)
    if (popup_page_ == kHubPage && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kHubPage) {   // the ONLINE page's own rows blank while it is open (they showed through the panel), back at its close
        const b3host::gaddr table = GuestArena::kOnlineUi.address + 0x600;
        const b3host::gaddr blank = write_text(GuestArena::kOnlineUi.address + 0x8C0, 0x40, " ", true);
        for (int i = 0; i < kHubRows; ++i) {
            b3host::store<std::uint32_t>(table + 8 * i, blank);
            b3host::store<std::uint32_t>(table + 8 * i + 4, 0);
        }
        float x;
        const std::uint32_t xb = b3host::load<std::uint32_t>(kVSelect + 0xBC);
        std::memcpy(&x, &xb, 4);
        const unsigned sel = b3host::load<std::uint16_t>(kHubPage + 4);
        for (unsigned i = 0; i < kHubRows; ++i) b3host::call_guest<void>(0x00320EB0u, kVSelect, i, x, i == sel);
        popup_bars(true);   // (its selection bar's end-caps: not left beside the blank rows)
    }
    if (which != kMessagePopup)   // (checks: the moment a step's key waits for -- a message's is msg_popup's: ask / message / searching)
        b3native::test_events::fire(which == kScreenPopup ? "hub" : which == kFindScreenPopup ? "find" : which == kFriendsScreenPopup ? "friends"
                                    : which == kRecordsScreenPopup ? "records" : which == kTwoPlayerPopup ? "twoplayer" : which == kQuickPopup ? "options" : which == kRoomPlayerPopup ? "player"
                                    : which == kConnectingPopup ? "connecting" : which == kRoomPopup ? "room-options" : which == kInvitePickPopup ? "invite-pick"
                                    : which == kKeypadPopup ? "keypad" : which == kCreatePopup ? "create" : "friend-options");
    std::fprintf(stderr, "[online-ui] VBlank %llu: %s opened\n", static_cast<unsigned long long>(platform::vblank_count()),
                 which == kScreenPopup ? "the HUB screen" : which == kFindScreenPopup ? "FIND GAMES (screen)" : which == kFriendsScreenPopup ? "FRIENDS (screen)" : which == kRecordsScreenPopup ? "RECORDS (screen)" : which == kTwoPlayerPopup ? "TWO-PLAYER MODES" : which == kQuickPopup ? "QUICK OPTIONS" : which == kRoomPlayerPopup ? "a player's popup" : which == kMessagePopup ? "a message" : which == kConnectingPopup ? "CONNECTING" : which == kRoomPopup ? "the room's OPTIONS" : which == kInvitePickPopup ? "INVITE A FRIEND" : which == kKeypadPopup ? "the code keypad" : which == kCreatePopup ? "CREATE GAME" : "FRIENDS: OPTIONS");
    if (which == kScreenPopup) std::fprintf(stderr, "[online-ui] VBlank %llu: the HUB screen: row %d focused at its opening\n", static_cast<unsigned long long>(platform::vblank_count()), hub_focus_ ? hub_focus_ : kRowScreen0);
}

// each VBlank: the popup's events (its rows' changes and actions, its close), its rows again when they changed
inline void OnlineUi::popup_frame() {
    if (!quick_in_ && !dropped_answers_.empty()) {   // (the transit over: the dropped questions' No given now)
        auto answers = std::move(dropped_answers_);
        dropped_answers_.clear();
        for (auto& d : answers) d(0);
    }
    show_queued();   // (review: a popup the port closed without an 'x' -- the waiting message shown all the same)
    rr_test_time_limit();
    rr_race_frame();   // (onlscreens W3: Road Rage's teams once a race, the decided answer kept)
    who_known_.frame(b3native::online::joining());   // (her own game's WHO CAN JOIN forgotten as she joins another's)
    if (popup_ == kNoPopup || !panel_.take) return;
    {   // (its page gone; a message is the ONLINE page's: through its page made again, as after a row's event, it stays)
        const b3host::gaddr cur = b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu;
        if (popup_ != kConnectingPopup && cur != popup_page_ && cur != 0 && panel_.close) {
            std::fprintf(stderr, "[online-ui] VBlank %llu: the popup's page gone (%08X, was %08X): closed\n", static_cast<unsigned long long>(platform::vblank_count()), cur, popup_page_);
            panel_.close();
        }
    }
    if (checking_ && job_) {   // CONNECTION CHECK: its result in its row
        std::lock_guard<std::mutex> lk(job_->m);
        if (job_->done) {
            checking_ = false;
            check_result_ = tx(job_->st.ok && job_->router_ok ? online_texts::kGood : online_texts::kLimited);
            std::fprintf(stderr, "[online-ui] VBlank %llu: QUICK OPTIONS: the connection check: %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                         job_->st.ok && job_->router_ok ? "good" : "limited");
        }
    }
    char buf[512];
    const int n = panel_.take(buf, sizeof buf);
    if (n > 0) {
        std::string all(buf, static_cast<std::size_t>(n));
        for (std::size_t a = 0; a < all.size();) {
            std::size_t b = all.find('\n', a);
            if (b == std::string::npos) b = all.size();
            popup_event(all.substr(a, b - a));
            a = b + 1;
            if (popup_ == kNoPopup) break;
        }
    }
    if (popup_ == kNoPopup) return;
    if (popup_ == kFriendsScreenPopup || popup_ == kInvitePickPopup) platform::online_friends_watched();   // (open: its offline friends looked up again)
    const std::string s = popup_spec();
    if (s != popup_spec_ && panel_.rows) {
        popup_spec_ = s;
        panel_.rows(s.c_str());
    }
}

inline void OnlineUi::popup_event(const std::string& line) {
    if (line.empty()) return;
    if (line[0] == 'f' && line.size() > 2) { panel_focus_ = std::atoi(line.c_str() + 2); panel_focus_popup_ = popup_; }   // (the focused row: a list's change may take it away)
    ui_event_sound(line);
    if (line[0] == 'f' || line[0] == 'k') return;   // ("f <id>" the focus moved; "k" closed by Back: their sounds only)
    if (popup_ == kTwoPlayerPopup && line != "x") { two_player_event(line); return; }
    if ((popup_ == kFriendsScreenPopup || popup_ == kRecordsScreenPopup) && line != "x") { friends_screen_event(line); return; }
    if (popup_ == kFindScreenPopup && line != "x") {   // online redesign: FIND GAMES -- a game joined, the tabs, search again, Back
        if (line[0] == 'a') {
            if (enter_after_list_moved("FIND GAMES (screen)")) return;
            const int at = find_index_of_row(std::atoi(line.c_str() + 2));
            if (at < 0) {   // (the game the player saw is gone: no join; the list as it is now drawn)
                std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES (screen): the game on that row is gone: no join\n", static_cast<unsigned long long>(platform::vblank_count()));
                return;
            }
            if (!find_screen_shown_[static_cast<std::size_t>(at)].joinable) return;
            const auto& g = find_screen_shown_[static_cast<std::size_t>(at)];
            rejoin_endpoint_ = g.endpoint;
            rejoin_key_ = g.fingerprint_hex;
            if (find_screen_searching_) {   // (test 6: a game picked while the walk still looks -- NEARBY's, say: the search ends here)
                b3native::platform::online_public_stop();
                find_screen_searching_ = false;
                set_wait("");
            }
            auto_join_ = true;   // (its game joined at once: car select next; the way a code joins)
            std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES (screen): joining %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                         b3native::online::shorten_ips(g.endpoint).c_str());
            screen_next_ = kScreenNextRejoin;
            if (panel_.close) panel_.close();
        } else if (line == "<" || line == ">") {
            find_screen_tab_ = (find_screen_tab_ + (line == ">" ? 1u : 2u)) % 3u;   // (test 6: the same search's games, this tab's)
            std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES (screen): tab %u%s\n", static_cast<unsigned long long>(platform::vblank_count()), find_screen_tab_,
                         find_screen_searching_ ? " (the search goes on)" : "");
        } else if (line == "s") {
            find_screen_search();
        } else if (line == "o") {   // (X: MAX PING, Any -> 100 -> 150 -> 200 ms, kept in the player's key file)
            const int m = b3native::platform::online_max_ping();
            b3native::platform::online_set_max_ping(m == 0 ? 100 : m == 100 ? 150 : m == 150 ? 200 : 0);
        } else if (line == "b") {
            b3native::platform::online_public_stop();
            find_screen_searching_ = false;
            find_screen_lan_next_ = 0;   // (no LAN asks with the screen closed)
            set_wait("");
            if (panel_.close) panel_.close();
        }
        return;
    }
    if (popup_ == kCreatePopup && (line == "b" || line == "o" || line == "s" || line == "<" || line == ">")) {   // (CREATE GAME's screen: Back
        if (line == "b" && panel_.close) panel_.close();                                                             // closes it -- its own Back path)
        return;
    }
    if (popup_ == kScreenPopup && line != "x") {   // online redesign: the HUB screen's row, OPTIONS, Back -- it closes, then acts
        if (line[0] == 'a' && std::atoi(line.c_str() + 2) >= kRowScreenFriend0) {   // a friend: its question (join a game it hosts, else invite)
            if (enter_after_list_moved("the HUB screen")) return;
            const std::string key = hub_friend_slots_.key(std::atoi(line.c_str() + 2) - kRowScreenFriend0);
            std::size_t k = screen_friends_.size();   // (by identity: the friend the row named when it was drawn; gone: nothing)
            for (std::size_t i = 0; !key.empty() && i < screen_friends_.size(); ++i) if (player_key_of(screen_friends_[i]) == key) { k = i; break; }
            std::fprintf(stderr, "[online-ui] VBlank %llu: the HUB screen: friend row %d chosen%s\n", static_cast<unsigned long long>(platform::vblank_count()),
                         std::atoi(line.c_str() + 2) - kRowScreenFriend0, k >= screen_friends_.size() ? " (gone: nothing done)" : "");
            if (k >= screen_friends_.size()) return;
            screen_friend_ = screen_friends_[k];
            screen_next_ = kScreenNextFriend;
        } else if (line[0] == 'a') {
            std::fprintf(stderr, "[online-ui] VBlank %llu: the HUB screen: row %d chosen\n", static_cast<unsigned long long>(platform::vblank_count()), std::atoi(line.c_str() + 2));
            hub_focus_ = std::atoi(line.c_str() + 2);   // (stage 2: back on the hub, this row focused again)
            screen_next_ = std::atoi(line.c_str() + 2) - kRowScreen0;
            if (screen_next_ == kScreenRowProfile) screen_next_ = kScreenNextOptions;   // (MY PROFILE: the Options, where the name is)
        }
        else if (line == "o") screen_next_ = kScreenNextOptions;
        else if (line == "b") {   // (out to the main menu: the first row next time)
            // (checks only, --strict: B3NATIVE_TEST_HUB_NO_BACK=1 -- the HUB's own Back held, so a masher on the HUB and its
            //  screens keeps every key, Back included, and never leaves ONLINE that way)
            static const bool no_back = [] { const char* e = std::getenv("B3NATIVE_TEST_HUB_NO_BACK"); return e && *e == '1'; }();
            if (no_back) {
                std::fprintf(stderr, "[online-ui] VBlank %llu: TEST: the HUB's Back held (B3NATIVE_TEST_HUB_NO_BACK)\n", static_cast<unsigned long long>(platform::vblank_count()));
                return;
            }
            screen_next_ = kScreenNextBack; hub_focus_ = 0;
        }
        else return;
        if (panel_.close) panel_.close();
        return;
    }
    if (line == "x") {   // closed (Back, Circle, or by us)
        const Popup was = popup_;
        if (was == kFriendsScreenPopup || was == kFindScreenPopup || was == kRecordsScreenPopup || was == kTwoPlayerPopup ||
            was == kKeypadPopup || was == kQuickPopup || was == kMessagePopup)
            screen_closed_over_hub_ = true;   // (screen_frame: a list left behind on the ONLINE page under it, the hub's rows back)
        std::fprintf(stderr, "[online-ui] VBlank %llu: %s closed\n", static_cast<unsigned long long>(platform::vblank_count()),
                     popup_ == kScreenPopup ? "the HUB screen" : popup_ == kFindScreenPopup ? "FIND GAMES (screen)" : popup_ == kFriendsScreenPopup ? "FRIENDS (screen)" : popup_ == kRecordsScreenPopup ? "RECORDS (screen)" : popup_ == kTwoPlayerPopup ? "TWO-PLAYER MODES" : popup_ == kQuickPopup ? "QUICK OPTIONS" : popup_ == kRoomPlayerPopup ? "a player's popup" : popup_ == kMessagePopup ? "a message" : popup_ == kConnectingPopup ? "CONNECTING" : popup_ == kRoomPopup ? "the room's OPTIONS" : popup_ == kInvitePickPopup ? "INVITE A FRIEND" : popup_ == kKeypadPopup ? "the code keypad" : popup_ == kCreatePopup ? "CREATE GAME" : "FRIENDS: OPTIONS");
        popup_ = kNoPopup;
        if ((was == kFindScreenPopup || was == kKeypadPopup || was == kFriendsScreenPopup || was == kRecordsScreenPopup || was == kTwoPlayerPopup) && !screen_title_.empty() &&
            (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kHubPage)
            set_heading("");   // (the page's own title)
        if (screen_base_ && panel_.base) panel_.base("");   // (the screen under it gone with it)
        screen_base_ = false;
        popup_bars(false);   // (the ONLINE page's selection bar back)
        if ((b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kHubPage) show_list(hub_mode_, true);   // (the rows' texts back)
        if (was == kMessagePopup) msg_answer(msg_choice_);
        if (was == kMessagePopup && friends_back_ && popup_ == kNoPopup) {   // (FRIENDS again -- after any message still waiting)
            if (!msgq_.empty()) { show_queued(); if (popup_ != kNoPopup) return; }
            friends_back_ = false;
            open_friends_screen(friends_tab_);
            return;
        }
        if (was == kKeypadPopup) { if (typing_on_) typing_on_(false); kp_finding_ = false; kp_chat_ = false; }   // [menus hook] (kp_chat_)
        if (((was == kKeypadPopup && kp_tp_) || was == kTwoPlayerPopup) && !tp_question_) {   // twoplayer: the wait or the asking ended with its screen
            if (!g_two_player_restart) b3native::platform::online_two_player_host(false, 0);
            kp_tp_ = kp_tp_asking_ = false;
            tp_state_ = 0;
            tp_hosting_ = false;
        }
        {   // FRIENDS' OPTIONS asked on the FRIENDS screen: opened now that the screen is closed (on the ONLINE page only)
            const bool opts = was == kFriendsScreenPopup && friends_opts_next_;
            friends_opts_next_ = false;
            if (opts && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kHubPage) {
                open_popup(kFriendsPopup);
                if (popup_ == kFriendsPopup) return;
                friends_back_ = false;   // (not opened: nothing to come back from)
            } else if (opts) {
                friends_back_ = false;   // (the ONLINE page left meanwhile: no FRIENDS to come back to)
            }
        }
        if ((was == kKeypadPopup || was == kFriendsPopup) && friends_back_ && !kp_open_next_ && popup_ == kNoPopup) {   // (FRIENDS again --
            if (!msgq_.empty()) { show_queued(); if (popup_ != kNoPopup) return; }   //  ADD BY CODE's "added" first: its OK then reopens it)
            friends_back_ = false;
            open_friends_screen(friends_tab_);
            return;
        }
        if (was == kCreatePopup && !create_go_ && create_edit_) {   // GAME SETTINGS' Back (perf): the lobby state's Back steps, the room
            create_popup_ = create_opened_ = false;
            auto_create_ = false;
            create_since_ = 0;
            create_edit_back();
        } else if (was == kCreatePopup && !create_go_) {   // Back (createpopup): no game; closed on the hub -- nothing entered, nothing to undo
            create_popup_ = create_opened_ = false;
            create_pending_ = false;
            auto_create_ = false;
            create_since_ = 0;
            create_done_ = 0;
            std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: back to the ONLINE page\n", static_cast<unsigned long long>(platform::vblank_count()));
        }
        if (was == kFindScreenPopup && screen_next_ == kScreenNextRejoin) {   // FIND GAMES' game: the sign-in again to its host, as a code
            screen_next_ = kScreenNextNone;
            hub_rejoin();
            return;
        }
        if (was == kScreenPopup && screen_next_ != kScreenNextNone) {   // the HUB screen's choice, as the ONLINE page's own
            const int next = screen_next_;
            const std::uint64_t v = platform::vblank_count();
            screen_next_ = kScreenNextNone;
            screen_wait_ = v + 20;   // (not opened again before its action has taken the page on)
            if (next == kScreenNextOptions) { open_popup(kQuickPopup); return; }
            if (next == kFindGames) {   // (phase 3: FIND GAMES, our screen; it searches at once -- or shows a search under a minute old)
                find_screen_tab_ = 0;
                open_popup(kFindScreenPopup);
                set_heading(own_hub_text(0));
                if (!find_screen_searching_ && find_screen_done_ && v < find_screen_done_ + 3600 && !find_screen_games_.empty()) {
                    find_screen_lan_next_ = v;   // (the LAN asked again at once)
                    std::fprintf(stderr, "[online-ui] VBlank %llu: FIND GAMES (screen): the last search's %zu games (%llu s old)\n", static_cast<unsigned long long>(v),
                                 find_screen_games_.size(), static_cast<unsigned long long>((v - find_screen_done_) / 60));
                } else find_screen_search();
                return;
            }
            if (next == kFriends) { open_friends_screen(0); return; }   // (§8 stage 2: our screens, the game's pages never entered)
            if (next == kScreenRowTwoPlayer) {   // twoplayer: TWO-PLAYER MODES, our screen
                tp_state_ = 0;
                open_popup(kTwoPlayerPopup);
                set_heading(online_screens::upper(tx(online_texts::kTwoPlayerTitle)));
                return;
            }
            if (next == kRecords) {
                open_popup(kRecordsScreenPopup);
                set_heading(game_text_utf8(94u, "RECORDS"));
                return;
            }
            if (next == kScreenNextFriend) {   // (as FRIENDS' own list asks)
                const platform::OnlinePlayer f = screen_friend_;
                const std::string name = f.name.empty() ? std::string("Player") : f.name;
                if (f.state == 4 && !b3native::platform::online_friend_endpoint(f.pub).empty())
                    ask(name + ": " + tx(online_texts::kStateInGame) + ".\n" + txf(online_texts::kJoinQ, name), kJoinFriendAction, f);
                else
                    ask(name + ": " + tx(f.state >= 3 ? online_texts::kStateInGame : online_texts::kStateOnline) + ".\n" + txf(online_texts::kInviteQ, name), kInviteAction, f);
                return;
            }
            if (next == kScreenNextBack || (next >= 0 && next < kMainRows)) {   // the page's own Back or row and Cross (screen_frame)
                screen_pending_ = next;
                screen_pending_until_ = v + 120;
                std::fprintf(stderr, "[online-ui] VBlank %llu: the HUB screen: %s\n", static_cast<unsigned long long>(v),
                             next == kScreenNextBack ? "Back (the main menu)" : ("row " + std::to_string(next)).c_str());
            }
            return;
        }
        if (kp_open_next_) { kp_open_next_ = false; open_keypad(true); return; }
        if (kp_tp_next_) { kp_tp_next_ = false; open_keypad(false, true); return; }
        if (was == kRoomPopup && pick_next_) { pick_next_ = false; open_popup(kInvitePickPopup); return; }
        show_queued();   // (one asked while this was up: the oldest, with its own buttons)
        return;
    }
    if (line.size() < 3) return;
    const bool action = line[0] == 'a';
    const int id = std::atoi(line.c_str() + 2);
    const std::size_t sp = line.find(' ', 2);
    const int value = action || sp == std::string::npos ? 0 : std::atoi(line.c_str() + sp + 1);
    const std::uint64_t v = platform::vblank_count();
    auto close_then = [&](HubMode mode) {   // an action that leaves the popup for a list (or ADD BY CODE's keyboard)
        if (panel_.close) panel_.close();
        if (mode == kRemoveList) page_ = 0;
        if (mode != kMain) show_list(mode);
    };
    if (popup_ == kCreatePopup) {   // CREATE GAME's rows: the page's fields; CREATE: its Continue (create_step)
        if ((id >= kRowCreateBase && id < kRowCreateBase + 7 && !action) || (id == kRowCreateWho && !action))
            create_note_.clear();   // (a refusal said for the last CREATE: not over a new choice)
        if (id >= kRowCreateBase && id < kRowCreateBase + 7 && !action) create_change(id - kRowCreateBase, value);
        else if (id == kRowCreateWho && !action) {
            b3host::store<std::uint32_t>(kCreateOptionsPage + 0xE4, static_cast<std::uint32_t>(value));
            const b3host::gaddr q = b3host::load<std::uint32_t>(kGameOptionsPage + 0xF0) & 0x01FFFFFFu;
            if (q) b3host::store<std::uint32_t>(q + 0x1C, (b3host::load<std::uint32_t>(q + 0x1C) & ~0xFFu) | static_cast<std::uint32_t>(value));
        } else if (id == kRowCreatePlayers && !action) {
            if (!b3native::online_seats::two_player_mode(create_mode(kGameOptionsPage))) {   // (twoplayer: a two-player mode's row is 2 alone)
                chosen_players_ = value + 2;
                seats_to_page(kGameOptionsPage, !create_edit_);
            }
            std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: PLAYERS now %d\n", static_cast<unsigned long long>(platform::vblank_count()), create_seats(kGameOptionsPage));
        } else if (id == kRowCreateTakedowns && !action) {
            create_takedowns_ = value != 0;
            std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: TAKEDOWNS now %s\n", static_cast<unsigned long long>(platform::vblank_count()), create_takedowns_ ? "Easier" : "Original");
        } else if (id == kRowCreateGo) {
            const int m = create_mode(kGameOptionsPage);
            if (create_edit_ && !b3native::online_seats::settings_allowed(m, b3native::platform::online_hosted_players())) {
                create_note_ = tx(online_texts::kModeNotNow);   // (twoplayer: Team Crush / Double Impact with three or more in the room)
                std::fprintf(stderr, "[online-ui] VBlank %llu: GAME SETTINGS: mode %d refused (%d in the room: a two-player mode)\n",
                             static_cast<unsigned long long>(platform::vblank_count()), m, b3native::platform::online_hosted_players());
                return;
            }
            if (b3host::load<std::uint8_t>(kGameOptionsPage + 0x98 + m) != 0) {   // (a mode this game's players cannot have)
                create_note_ = tx(online_texts::kModeNotNow);
                std::fprintf(stderr, "[online-ui] VBlank %llu: CREATE GAME: mode %d refused (the game's players cannot have it now)\n", static_cast<unsigned long long>(platform::vblank_count()), m);
                return;
            }
            create_go_ = true;
            if (panel_.close) panel_.close();
            if (!create_edit_) create_go();   // createpopup: the block, then the hub's way to the room menu
        }
        return;
    }
    if (popup_ == kKeypadPopup && kp_chat_) { menus_chat_key(id); return; }   // [menus hook] (d) the chat keyboard's keys
    if (popup_ == kKeypadPopup) {   // the keypad's keys (Square: kGridDelete, Start: kGridDone)
        if (id >= kKeyBase + '0' && id <= kKeyBase + 'Z' && !kp_finding_) kp_type(std::string(1, static_cast<char>(id - kKeyBase)));
        else if ((id == kKeyDelete || static_cast<std::uint32_t>(id) == kGridDeleteId) && !kp_finding_) kp_type(std::string(1, '\b'));   // (as a typed Backspace: a taken long code goes too)
        else if (id == kKeyPaste && paste_ && !kp_finding_) paste_();
        else if (id == kKeyDone || static_cast<std::uint32_t>(id) == kGridDoneId) kp_done();
        return;
    }
    if (popup_ == kInvitePickPopup && id >= kRowPick && id < kRowPick + static_cast<int>(pick_.size())) {
        const auto f = pick_[static_cast<std::size_t>(id - kRowPick)];
        if (panel_.close) panel_.close();
        const bool sent = b3native::platform::online_send_invite(f.pub);
        if (sent) invite_wait(f.name.empty() ? std::string("Player") : f.name);
        b3native::platform::online_say_in_room(txf(sent ? online_texts::kInviteSent : online_texts::kNotOnline, f.name.empty() ? std::string("Player") : f.name));
        return;
    }
    switch (id) {
    case kRowRoomCode:
    case kRowRoomLong:
        if (id == kRowRoomCode) {
            const std::string code = b3native::platform::online_short_code();
            if (clipboard_ && !code.empty()) { clipboard_(code.c_str()); code_copied_ = true; }
        } else {
            const std::string lc = b3native::platform::online_long_code();
            if (clipboard_ && !lc.empty()) clipboard_(lc.c_str());
            std::fprintf(stderr, "[online-host] the long code copied: %s\n", b3native::online::code_for_log(lc).c_str());   // (a tag: logs go into bug reports)
            b3native::platform::online_say_in_room(tx(online_texts::kLongCodeCopied));
        }
        break;
    case kRowRoomInvite:   // the friends seen online, to pick one
        pick_.clear();
        for (const auto& f : b3native::platform::online_friends()) if (f.state >= 2 && pick_.size() < 6) pick_.push_back(f);
        b3native::platform::online_refresh_friends();   // (and looked up again: one who came online since is in the next pick)
        pick_next_ = true;
        if (panel_.close) panel_.close();
        break;
    case kRowRoomSettings:   // the game's options page (the room OPTIONS' GAME OPTIONS, done here: its list never drawn)
    case kRowRoomCar:        // car select again (its CHANGE VEHICLE)
        room_action(id == kRowRoomCar ? 1 : 2);
        if (panel_.close) panel_.close();
        break;
    case kRowRoomTeam:       // Road Rage: SWITCH TEAMS (the room OPTIONS' action 3), its page then waiting on its update
        if (b3host::load<std::uint8_t>(kWaitingRoomPage + 0x13AC) != 1) {   // (only while the room is listed: no launch begun --
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: SWITCH TEAMS not now (the room's mode %u)\n",   //  as the game's OPTIONS)
                         static_cast<unsigned long long>(platform::vblank_count()), b3host::load<std::uint8_t>(kWaitingRoomPage + 0x13AC));
            if (panel_.close) panel_.close();
            break;
        }
        room_action(3);
        if (panel_.close) panel_.close();
        break;
    case kRowRoomWho:
        set_who(value == 1 ? 1u : 0u);   // (onlscreens W22: the card and the rematch follow it)
        break;
    case kRowYes:
    case kRowOk:
    case kRowNo:
        msg_choice_ = id == kRowNo ? 0 : 1;
        if (panel_.close) panel_.close();   // (acted on at its close: msg_answer)
        break;
    case kRowCopyCode:
    case kRowMyCode: {
        const std::string code = b3native::platform::online_short_code();
        if (clipboard_ && !code.empty()) { clipboard_(code.c_str()); code_copied_ = true; }
        std::fprintf(stderr, "[online-ui] VBlank %llu: the code copied (%s)\n", static_cast<unsigned long long>(v), clipboard_ ? "the clipboard" : "no clipboard");
        break;
    }
    case kRowStreamer: b3native::platform::online_set_streamer(value == 1); break;
    case kRowInvites: b3native::platform::online_set_invites(value == 0); break;
    case kRowShowOnline: b3native::platform::online_set_show_online(value == 0); break;
    case kRowRouter:
        map_allowed_ = value == 0;
        if (router_) router_(map_allowed_);
        std::fprintf(stderr, "[online-ui] VBlank %llu: ROUTER PORT %s\n", static_cast<unsigned long long>(v), map_allowed_ ? "Auto" : "Off");
        break;
    case kRowCheck:
        if (!checking_) {
            if (job_ && job_->done) job_.reset();   // (a new check: start_check runs one when none or the last is done)
            start_check();
            checking_ = true;
            check_result_.clear();
        }
        break;
    case kRowFriendToggle:   // the waiting room's player: a friend now, or not one
        if (room_player_.state == 1) {   // [menus hook] REMOVE FRIEND: asked first
            if (panel_.close) panel_.close();
            ask(txf(online_texts::kRemoveQ, room_player_.name.empty() ? std::string("Player") : room_player_.name), kMenusRoomRemoveAction, room_player_);
            break;
        }
        b3native::platform::online_add_friend(room_player_);
        if (panel_.close) panel_.close();
        b3native::platform::online_say_in_room(room_player_.state == 1 ? tx(online_texts::kRemovedWord) + ": " + room_player_.name
                                                                        : txf(online_texts::kAdded, room_player_.name.empty() ? std::string("Player") : room_player_.name));
        break;
    case kRowMenusMute:   // [menus hook] §7.5: the card's MUTE / UNMUTE (session only)
        menus_room_.toggle_mute(menus_key_id(room_player_.pub));   // (by the player's key: review)
        if (panel_.close) panel_.close();
        room_overlay_next_ = 0;
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: %s %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                     menus_room_.is_muted(menus_key_id(room_player_.pub)) ? "muted" : "unmuted", room_player_.name.c_str());
        break;
    case kRowKick:
        if (panel_.close) panel_.close();
        if (b3native::platform::online_kick(room_player_.pub))
            b3native::platform::online_say_in_room(txf(online_texts::kKicked, room_player_.name.empty() ? std::string("Player") : room_player_.name));
        break;
    case kRowNumber:   // (the question: the message box, then the Options again at the next Circle)
        close_then(kMain);
        ask(tx(online_texts::kChangeNumberQ), kChangeNumberAction, platform::OnlinePlayer{});
        break;
    case kRowNewCode:
        close_then(kMain);
        ask(tx(online_texts::kNewCodeQ), kNewCodeAction, platform::OnlinePlayer{});
        break;
    case kRowAddRecent: close_then(kRecentList); break;
    case kRowRemove: close_then(kRemoveList); break;
    case kRowAddByCode:   // ADD BY CODE: the code keypad (once this popup has closed), the code's player added
        kp_open_next_ = true;
        if (panel_.close) panel_.close();
        break;
    default: break;
    }
}

inline std::string OnlineUi::my_code_text(bool copy) {
    const std::string code = b3native::platform::online_short_code();
    const bool copied = copy && clipboard_ && !code.empty();
    if (copied) clipboard_(code.c_str());
    if (b3native::platform::online_streamer()) return tx(copied ? online_texts::kCodeCopiedHidden : online_texts::kCodeHidden);
    return copied ? txf(online_texts::kCodeCopied, code) : txf(online_texts::kCode, code);
}

inline void OnlineUi::list_confirm(unsigned row) {
    if (hub_mode_ == kFriendsList) {
        const unsigned nf = static_cast<unsigned>(list_.size());
        if (row < nf) {
            const online_texts::T kState[5] = {online_texts::kStateOffline, online_texts::kStateOffline, online_texts::kStateOnline, online_texts::kStateInGame,
                                               online_texts::kStateInGame};
            const auto& f = list_[row];
            if (f.state == 4 && !b3native::platform::online_friend_endpoint(f.pub).empty()) {   // hosting: Join its game
                ask(shown_name(list_, f) + ": " + tx(online_texts::kStateInGame) + ".\n" +
                        txf(online_texts::kJoinQ, f.name.empty() ? std::string("Player") : f.name),
                    kJoinFriendAction, f);
                return;
            }
            ask(shown_name(list_, f) + (f.state > 0 && f.state <= 4 ? ": " + tx(kState[f.state]) + "." : std::string()) + "\n" +
                    txf(online_texts::kInviteQ, f.name.empty() ? std::string("Player") : f.name),
                kInviteAction, f);
        } else {
            open_popup(kFriendsPopup);   // (no friends yet: the Options)
        }
    } else if (hub_mode_ == kFindMenu && row < 3) {   // ALL GAMES (the DHT, the LAN, friends), NEARBY (the LAN), FRIENDS' GAMES
        namespace on = b3native::online;
        find_start(row == 0 ? on::PublicGame::kFromDht | on::PublicGame::kFromLan | on::PublicGame::kFromFriend
                   : row == 1 ? on::PublicGame::kFromLan : on::PublicGame::kFromFriend);
    } else if ((hub_mode_ == kFriendsOptions || hub_mode_ == kProfileMenu) && row < option_rows_.size()) {
        switch (option_rows_[row]) {
        case kOptAddRecent: show_list(kRecentList); break;
        case kOptAddByCode:   // ADD BY CODE: JOIN WITH CODE's keyboard (the game list as FIND GAMES), the code's player added
            code_add_ = true;   // (the page's row as JOIN WITH CODE: hub_events takes it from there)
            b3host::store<std::uint16_t>(kHubSelected, kJoinWithCode);
            lead_out(1);
            break;
        case kOptRemove: page_ = 0; show_list(kRemoveList); break;
        case kOptMyCode: show_message(my_code_text(true)); break;
        case kProfDetails: open_profile(); break;
        case kProfNumber: ask(tx(online_texts::kChangeNumberQ), kChangeNumberAction, platform::OnlinePlayer{}); break;
        case kProfStreamer:
            b3native::platform::online_set_streamer(!b3native::platform::online_streamer());
            show_list(kProfileMenu, true);
            break;
        case kProfNewCode: ask(tx(online_texts::kNewCodeQ), kNewCodeAction, platform::OnlinePlayer{}); break;
        }
    } else if (hub_mode_ == kRecentList && row < list_.size()) {
        const auto& f = list_[row];
        ask(txf(online_texts::kAddQ, shown_name(list_, f)), kAddAction, f);
    } else if (hub_mode_ == kRemoveList && row < list_.size()) {
        const auto& f = list_[row];
        ask(txf(online_texts::kRemoveQ, shown_name(list_, f)), kRemoveAction, f);
    }
}

inline bool OnlineUi::msg_popup(const std::string& text, bool ask, const std::string& title) {
    namespace t = online_texts;
    {   // (its words in the log, one line -- checks tell one message from another)
        std::string one = text.substr(0, 160);
        for (char& c : one) if (c == '\n' || c == '\t') c = ' ';
        std::fprintf(stderr, "[online-ui] VBlank %llu: a message%s: \"%s\"\n", static_cast<unsigned long long>(platform::vblank_count()), ask ? " (a question)" : "", one.c_str());
    }
    // the subject as its title (2026-12-13): the question's action, else the caller's, else ONLINE
    const BoxAction act = ask ? box_action_ : kNoAction;
    msg_title_ = !title.empty() ? title : act == kChangeNumberAction ? tx(t::kChangeNumberRow) : act == kNewCodeAction ? tx(t::kNewCodeRow)
               : act == kQuickCreateAction ? tx(t::kQuickMatchTitle) : act == kAddAction ? tx(t::kAddAsFriend) : act == kRemoveAction ? tx(t::kRemoveFriend)
               : act == kInviteAction ? tx(t::kInviteFriend) : act == kJoinInviteAction || act == kJoinFriendAction ? tx(t::kJoinWord)
               : act == kRoomLeaveAction ? tx(t::kRoomLeave) : tx(t::kOnlineTitle);
    msg_title_ = online_screens::upper(msg_title_);
    box_text_ = text;
    msg_ask_ = ask;
    msg_choice_ = 0;
    profile_box_ = true;   // (a message up: the page's own messages and lists wait, as for the game's box)
    profile_final_ = true;
    open_popup(kMessagePopup);
    if (popup_ == kMessagePopup) {   // (checks: the moment a step's key waits for -- a question, a search's wait, a message)
        b3native::test_events::fire(ask ? "ask" : text == tx(t::kLookingGame) || text == tx(t::kLookingGames) ? "searching" : "message");
        return true;
    }
    profile_box_ = false;
    return false;
}

// a message closed by the port (a search over, a rejoin): its answer not acted on
inline void OnlineUi::close_msg() {
    if (popup_ == kMessagePopup) {
        std::fprintf(stderr, "[online-ui] VBlank %llu: a message closed by the port\n", static_cast<unsigned long long>(platform::vblank_count()));
        msg_choice_ = -1;
        if (panel_.close) panel_.close();
    }
    hide_box();
}

// the message's answer (the panel closed): YES does the question's action, as the game box's Yes did (box_answer)
inline void OnlineUi::msg_answer(int choice) {
    const BoxAction act = box_action_;
    if (choice == 1 && (act == kInviteAction || act == kJoinFriendAction || act == kJoinInviteAction)) friends_back_ = false;   // (FRIENDS left: into a game)
    profile_box_ = false;
    box_text_.clear();
    box_action_ = kNoAction;
    if (act == kGuardAction) { auto d = std::move(guard_done_); guard_done_ = nullptr; if (d) d(choice); return; }   // polish: ask_message's answer
    if (act == kTwoPlayerAcceptAction) {   // twoplayer: the host's Yes / No to a player's request (closed: No)
        tp_question_ = false;
        b3native::platform::online_two_player_decide(tp_question_id_, choice == 1);
        if (choice < 0) {   // (the port closed the question -- its page gone: no wait reopened over another page; the wait ends)
            b3native::platform::online_two_player_host(false, 0);
            tp_hosting_ = false;
            tp_state_ = 0;
            std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: the question closed by the port: the wait ended\n",
                         static_cast<unsigned long long>(platform::vblank_count()));
            return;
        }
        std::fprintf(stderr, "[online-ui] VBlank %llu: TWO-PLAYER MODES: the host said %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                     choice == 1 ? "yes" : "no");
        // (the wait's screen again whatever the answer: a Yes waits there for the joiner's ack -- the restart then; none in
        //  3 s, or the joiner gone while asked: the wait goes on, its screen up, later players asked as before)
        open_two_player_wait();
        return;
    }
    if (act == kRoomSeriesAction) {   // (the ROOM: the cars changed, OK or closed: car select, as the room's mode 15 on its box's OK)
        if ((b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) != kWaitingRoomPage || quick_in_) {
            // (onlscreens W5: the ROOM already gone -- its host left, a leave, a sign-in under way: no car select event into
            //  whatever page is current now)
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: the cars-changed message closed with the ROOM gone: nothing done\n",
                         static_cast<unsigned long long>(platform::vblank_count()));
            return;
        }
        hide_box();
        lead_out(0x1E);
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: the cars changed, to car select\n", static_cast<unsigned long long>(platform::vblank_count()));
        return;
    }
    if (choice < 0) return;
    const std::uint64_t v = platform::vblank_count();
    if (act == kLeaveOnlineAction) {   // the sign-in failed: back to the main menu (its pages, as the way in, not drawn)
        // (the game's box, never drawn, hidden; its page released and the main menu's scene entered, as the game's Back
        // to it does [C ReleaseCurrentMenu 0x30DD70, then SetScene]: get_state's main menu leaves ONLINE)
        quick_in_start("back to the main menu", {0x01E94C40u}, true, true);
        leaving_ = true;
        hide_box();
        online_create::release_current_page("back to the main menu (ONLINE left)");
        set_scene(kMainMenuId);
        return;
    }
    if (choice == 1 && act != kNoAction) {
        switch (act) {
        case kAddAction: b3native::platform::online_add_friend(box_player_); if (!friends_back_) show_list(kFriendsList); return;
        case kRoomLeaveAction: room_leave(); return;
        case kMenusStartAnywayAction:   // [menus hook] Start with a player not ready, its Yes: the room's own START GAME, called
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: Start anyway (not ready: %s)\n", static_cast<unsigned long long>(v), menus_not_ready_.c_str());
            menus_room_start("Start anyway? Yes");
            return;
        case kMenusRoomRemoveAction:   // [menus hook] the card's REMOVE FRIEND, its Yes
            b3native::platform::online_remove_friend(box_player_.pub);
            b3native::platform::online_say_in_room(tx(online_texts::kRemovedWord) + ": " + box_player_.name);
            std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: %s removed from the friends (asked)\n", static_cast<unsigned long long>(v), box_player_.name.c_str());
            return;
        case kRemoveAction: b3native::platform::online_remove_friend(box_player_.pub); if (!friends_back_) show_list(kFriendsList); return;
        case kJoinInviteAction:
            if (!invite_ok(invite_from_ep_, invite_at_, box_player_)) {   // (review: it no longer holds -- gone quietly, as a No)
                std::fprintf(stderr, "[online-ui] VBlank %llu: an invite's Yes: it no longer holds (old, this game, INVITES off or no friend): not joined\n",
                             static_cast<unsigned long long>(v));
                return;
            }
            [[fallthrough]];
        case kJoinFriendAction:   // a friend's invite taken, or a hosting friend joined: into its game
            rejoin_endpoint_ = act == kJoinInviteAction ? invite_from_ep_ : b3native::platform::online_friend_endpoint(box_player_.pub);
            if (act == kJoinFriendAction && online_room::friend_join_on_yes(rejoin_endpoint_) == online_room::FriendJoin::kGameGone) {   // (the friend's game gone while the question was up: said now, not 30 s of CONNECTING)
                std::fprintf(stderr, "[online-ui] VBlank %llu: Join's Yes: the friend's game is gone (no longer hosting): not joined\n", static_cast<unsigned long long>(platform::vblank_count()));
                show_message(tx(online_texts::kGuardGameGone));
                return;
            }
            rejoin_key_ = b3native::online::fingerprint_hex(b3native::online::key_fingerprint(box_player_.pub));
            auto_join_ = true;
            hub_rejoin();
            return;
        case kChangeNumberAction:
        case kNewCodeAction: {
            std::string said;
            if (act == kChangeNumberAction) said = txf(online_texts::kNumberNow, b3native::online::number_text(b3native::platform::online_change_number()));
            else { b3native::platform::online_new_code(); said = tx(online_texts::kNewCodeMade) + " " + my_code_text(false); }
            std::fprintf(stderr, "[online-ui] VBlank %llu: OPTIONS: %s\n", static_cast<unsigned long long>(v), act == kChangeNumberAction ? "a new number" : "a new code");
            show_message(said, tx(act == kChangeNumberAction ? online_texts::kChangeNumberRow : online_texts::kNewCodeRow));
            return;
        }
        case kQuickCreateAction:   // QUICK MATCH found none: its last look, then a game made (or the one found joined)
            quick_last_look(false);
            return;
        case kInviteAction:        // a game made for it first (Friends only), the invite sent once the waiting room is up
            invite_pub_ = box_player_.pub;
            invite_pending_ = true;
            create_for(b3native::online_room::Why::kInvite);
            auto_create_ = true;
            create_since_ = v;
            quick_in_start("INVITE", {kCarSelectPage, kWaitingRoomPage});
            show_list(kMain);
            b3host::store<std::uint16_t>(kHubSelected, kCreateGame);
            lead_out(1);   // (CREATE GAME, as its row: hub_events)
            std::fprintf(stderr, "[online-ui] VBlank %llu: INVITE: a Friends only game made first\n", static_cast<unsigned long long>(v));
            return;
        default: break;
        }
    }
    // (No: the friends' list again -- on the ONLINE page's own lists only; asked from FRIENDS (screen), FRIENDS opens again
    //  itself (friends_back_): the page's list then left behind kept the HUB screen from ever opening again)
    if ((act == kAddAction || act == kRemoveAction) && !friends_back_) show_list(kFriendsList);
}

inline void OnlineUi::ask(const std::string& text, BoxAction action, const platform::OnlinePlayer& who, const std::string& ep) {
    if (panel_.open && (popup_ != kNoPopup || (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kHubPage ||
                        (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kWaitingRoomPage)) {   // (the ROOM's asks: ours too)
        if (popup_ != kNoPopup) {   // (a friend's invite: when, and its game, kept with it)
            queue_msg({text, std::string(), action, who, true, nullptr, platform::vblank_count(), action == kJoinInviteAction ? ep : std::string()});
            return;
        }
        box_action_ = action;
        box_player_ = who;
        if (action == kJoinInviteAction) { invite_from_ep_ = ep; invite_at_ = platform::vblank_count(); }   // (review: set only as its own question opens)
        if (msg_popup(text, true)) return;
    }
    box_text_ = text;
    box_action_ = action;
    box_player_ = who;
    if (action == kJoinInviteAction) { invite_from_ep_ = ep; invite_at_ = platform::vblank_count(); }
    profile_box_ = true;
    profile_final_ = true;
    OnlineBoxGuard::port_call(kOnlineBox, 0x01E898E8u, 7, kProfileText, 5, 0);
    b3host::store<std::uint32_t>(kHubPage + 0x38, 2);
}

inline void OnlineUi::show_message(const std::string& text, const std::string& title) {
    if (panel_.open && (popup_ != kNoPopup || (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kHubPage ||
                        (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kWaitingRoomPage)) {   // (the ROOM's messages: ours too)
        if (popup_ != kNoPopup) { queue_msg({text, title, kNoAction, platform::OnlinePlayer{}, false, nullptr}); return; }
        box_action_ = kNoAction;
        if (msg_popup(text, false, title)) return;
    }
    if (panel_.open && b3native::online::in_online_section()) {
        // (an old page current -- the error page of a host gone, a sign-in: the message over our hub when it comes, not in the
        //  game's box as a carrier: that box stays up unseen and the hub never opens -- the kick's / 5f2's landing, 2026-12-17)
        after_hub_message_ = text;
        after_hub_title_ = title;
        std::fprintf(stderr, "[online-ui] VBlank %llu: a message kept for the hub\n", static_cast<unsigned long long>(platform::vblank_count()));
        return;
    }
    box_text_ = text;
    profile_box_ = true;
    profile_final_ = true;
    OnlineBoxGuard::port_call(kOnlineBox, 0x01E898E8u, 2, kProfileText, 15, 0);
    b3host::store<std::uint32_t>(kHubPage + 0x38, 2);
}

// polish (repl-box): a game box's question in our popup (online_box_guard.h), queued as ask()'s while another popup is up
inline bool OnlineUi::ask_message(const std::string& text, const std::string& title, std::function<void(int)> done) {
    if (!panel_.open) return false;
    if (popup_ != kNoPopup) {   // (review: its answer kept with it -- a second box's question no longer takes the first's)
        queue_msg({text, title, kGuardAction, platform::OnlinePlayer{}, true, std::move(done), platform::vblank_count(), std::string(),
                   b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu});   // (review: the page that asked: it opens there)
        return true;
    }
    guard_done_ = std::move(done);
    box_action_ = kGuardAction;
    if (msg_popup(text, true, title)) return true;
    box_action_ = kNoAction;
    guard_done_ = nullptr;
    return false;
}

inline void OnlineUi::open_profile() {
    start_check();
    profile_box_ = true;
    profile_final_ = false;
    box_text_.clear();
    OnlineBoxGuard::port_call(kOnlineBox, 0x01E898E8u, 2, kProfileText, 15, 0);   // (OK: MY PROFILE's rows do the rest)
    b3host::store<std::uint32_t>(kHubPage + 0x38, 2);   // (the page waits for the box: its state 2)
    std::fprintf(stderr, "[online-ui] VBlank %llu: MY PROFILE\n", static_cast<unsigned long long>(platform::vblank_count()));
}

// the connection check (STUN, and the router if allowed): when MY PROFILE opens or a game is made, once (again after the
// last one is done)
inline void OnlineUi::start_check() {
    if (!job_ || job_->done) {   // the connection check: STUN, and the router (asked, nothing mapped: pcp's probe_router) if allowed
        if (job_th_.joinable()) job_th_.join();
        auto job = std::make_shared<ProfileJob>();
        job->lan = b3native::online::lan_ip();
        job_ = job;
        const bool map = map_allowed_;
        const char* chk = std::getenv("B3NATIVE_ONLINE_CHECK");   // (0: no STUN and no router: the checks' tours)
        const bool check = !(chk && *chk == '0');
        job_th_ = std::thread([job, map, check] {
            b3native::stun::Mapping mapping;   // (netstep7: the same socket asked by a second server: how the router maps it)
            const b3native::stun::Result st = check ? b3native::stun::query(b3native::stun::default_servers(), 1500, 0, &mapping) : b3native::stun::Result{};
            if (check && st.ok) std::fprintf(stderr, "[online-ui] connection check: %s\n", b3native::stun::mapping_text(mapping.kind));
            bool ok = false;
            std::string how, why;
            if (map && check && job->lan) {
                // pcp (2026-12-14): read only -- PCP's ANNOUNCE, NAT-PMP's external address, UPnP's GetExternalIPAddress; it
                // no longer writes a one-minute mapping to the router each time MY PROFILE opens
                const b3native::portmap::Probe pr = b3native::portmap::probe_router(job->lan, 1500);
                ok = pr.proto != 0;
                how = b3native::portmap::proto_name(pr.proto);
                why = pr.why;
            }
            std::lock_guard<std::mutex> lk(job->m);
            job->st = st;
            job->asked_router = map && check && job->lan;
            job->router_ok = ok;
            job->router_how = how;
            job->router_why = why;
            job->nat = mapping.kind;
            job->done = true;
        });
    }
}

// this player's invite code: its key, the internet address once STUN found it, this network's address
inline std::string OnlineUi::invite_code(bool* internet) {
    if (internet) *internet = false;
    if (display_.empty()) return "";
    if (!job_) start_check();
    std::lock_guard<std::mutex> lk(job_->m);
    // (the link's port in use -- the player's own, or the next block when it was taken; the router is asked for the same
    //  port outside, so the internet endpoint carries it too)
    const bool wan = job_->done && job_->st.ok;
    if (internet) *internet = wan;
    return b3native::online::invite_for(fp_, wan ? job_->st.ip : 0, job_->lan, b3native::online::lobby_port());
}

inline std::string OnlineUi::profile_text() { return profile_status(); }

inline std::string OnlineUi::profile_status() {
    std::string t = b3native::platform::online_display_name() + "\n\n";
    if (!job_) start_check();
    t += my_code_text(false) + "\n\n";   // (STREAMER MODE: hidden; the long one, with addresses: under the waiting room's Options)
    std::lock_guard<std::mutex> lk(job_->m);
    if (!job_->done) return t + tx(online_texts::kConnChecking);
    // (Windows: a firewall that was told Block keeps players out even with the router's ports open: said under it)
#ifdef _WIN32
    const std::string fw = "\n" + tx(online_texts::kFirewallLine);
#else
    const std::string fw;
#endif
    if (job_->st.ok && job_->router_ok) return t + tx(online_texts::kConnGood) + fw;
    if (job_->st.ok && !job_->asked_router)
        return t + online_texts::with_ports(tx(online_texts::kConnNoRouter), b3native::online::lobby_port()) + fw;
    if (job_->st.ok) return t + online_texts::with_ports(tx(online_texts::kConnRouterFailed), b3native::online::lobby_port()) + fw;
    return t + tx(online_texts::kConnNoAddress);
}

inline void OnlineUi::box(const b3host::CallArgs& a, b3host::CallResult& r) {
    OnlineUi* p = instance();
    p->last_box_type_ = a.gpr[1].w[0];   // (its kind: 2 an OK box, 7 a yes / no one)
    if (!p->account_.empty() && a.gpr[2].w[0] == kCardCheckText) {   // (the card check's progress box: not shown, the page goes on)
        r = b3host::CallResult{};
        return;
    }
    if (!p->account_.empty() && a.gpr[2].w[0] == kLogoutText) {   // Back on the ONLINE page: to the main menu, no question
        p->logout_yes_ = true;
        r = b3host::CallResult{};
        return;
    }
    if (p->trace_) std::fprintf(stderr, "[online-ui] VBlank %llu: message box type %u string %u (0x%X)\n", static_cast<unsigned long long>(platform::vblank_count()),
                 a.gpr[1].w[0], a.gpr[2].w[0], a.gpr[2].w[0]);
    const unsigned text = a.gpr[2].w[0];
    if (!p->account_.empty() && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kWaitingRoomPage && (text == 946 || text == 947 || text == 952)) {
        // the ROOM (R4): the room's progress notes -- UPDATING GAME / PLAYER OPTIONS, the race about to start -- made as
        // the game makes them (its steps go on: none waits on the box) and hidden at once, our corner note instead
        { OnlineBoxGuard::PortBox own; p->box_(a, r); }   // polish: online_ui's own (repl-box's guard passes it)
        hide_box();
        p->set_wait(p->tx(text == 952 ? online_texts::kRoomLaunching : online_texts::kRoomUpdating));
        p->room_note_ = true;
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: the game's note %u, ours in the corner\n", static_cast<unsigned long long>(platform::vblank_count()), text);
        return;
    }
    if (!p->account_.empty() && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kWaitingRoomPage && text == 949 && p->panel_.open) {
        // the ROOM (R4): CAR SERIES HAVE CHANGED -- its OK box made (the room's mode 15 waits on it) and hidden, our message
        // instead; its OK does the box's: car select (msg_answer, kRoomSeriesAction)
        { OnlineBoxGuard::PortBox own; p->box_(a, r); }   // polish: online_ui's own (repl-box's guard passes it)
        hide_box();
        if (p->popup_ != kNoPopup) {   // (a popup up -- a player's, the Options: the message next, once it closes, its action kept)
            p->queue_msg({p->tx(online_texts::kRoomSeriesChanged), p->tx(online_texts::kChangeCarRow), kRoomSeriesAction, platform::OnlinePlayer{}, false, nullptr});
        } else {
            p->box_action_ = kRoomSeriesAction;
            p->msg_popup(p->tx(online_texts::kRoomSeriesChanged), false, p->tx(online_texts::kChangeCarRow));
        }
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: the cars changed, our message\n", static_cast<unsigned long long>(platform::vblank_count()));
        return;
    }
    if (!p->account_.empty() && (b3host::load<std::uint32_t>(kCurrentPage) & 0x01FFFFFFu) == kWaitingRoomPage && text != 951)
        std::fprintf(stderr, "[online-ui] VBlank %llu: the ROOM: the game's box %u (type %u) still drawn\n", static_cast<unsigned long long>(platform::vblank_count()), text,
                     a.gpr[1].w[0]);
    p->box_(a, r);
}

}  // namespace b3native

#endif
