// pcpage.h -- the PC SETTINGS page in the native renderer (mac5, 2026-11-09; docs/pc-settings.md).
//
// native_play's SETTINGS rows (main menu and race pause menu, tools/native/pc_menu.h) ask the renderer to open the page
// (b3r_settings_open); while it is open the game sees a neutral pad and the page reads the window's (NativePad::last).
// The page model, rows, edits and ini are src/b3settings (the one model the launcher's page uses too); this class only
// runs it here: input from the DS2 report, the items laid out as host-UI quads in the game's own 2D fonts (the capture's
// 'HFN1' record + the fonts' captured HUD textures), edits applied at once, the ini saved when the page closes.
#ifndef B3REPLAY_PCPAGE_H
#define B3REPLAY_PCPAGE_H

#include "b3settings/page.h"
#include "b3settings/settings.h"
#include "b3settings/safemode.h"
#include "../native/input_bindings.h"
#include "hud.h"
#include "menumouse.h"
#include "prompts.h"
#include "settings_pub.h"   // readfix2 [1]
#include "b3mod/codemod.h"   // sdk2b: the code mods' settings rows (MODS tab)

#include <SDL3/SDL.h>   // (B3_PROMPT_TRACE: the caps' names)

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>

namespace b3replay {

// Our own UTF-8 text as the game's font `f` draws it (its 16-bit codes; a Latin-1 letter the font lacks as its base
// letter), as the PC SETTINGS page lays it out (todrace: the track page's label too)
std::u16string host_font_text(const HostFont& f, std::string_view utf8);

// save1: the native game's save card (native_play, b3r_set_save_hooks): the SAVES tab's rows and its export / import.
//   info(folder, n)        the active profile (0: no card this run) and the saves folder
//   request(kind, path)    1 export the profile to `path`, 2 import `path` into it (run on the game's thread)
//   status(text, n)        the serial of the last request's result (0: none yet) and its text
struct SaveHooks {
    int (*info)(char* folder, int n) = nullptr;
    void (*request)(int kind, const char* path) = nullptr;
    int (*status)(char* text, int n) = nullptr;
};

class PcPage {
    std::mutex cars_m_;   // chooserivals (set_game_dir / set_car_unlocked from other threads)
    std::string disc_language_;   // eudisc: the European disc's default language (language.h disc_default), "" the US disc
    std::string game_dir_;
    bool car_names_tried_ = false;
    std::vector<std::string> car_names_;
    std::vector<std::uint8_t> car_unlocked_;
public:
    // chooserivals: the game folder (the RIVAL rows' car names, the game's own, read once) and the profile's unlocked cars
    // (native_play, from the game: one byte a car of the race vehicle list; empty: not known)
    void set_game_dir(const std::string& dir) { std::lock_guard<std::mutex> l(cars_m_); if (dir != game_dir_) { game_dir_ = dir; car_names_tried_ = false; languages_scanned_ = false; } }   // (eudisc: languages_scanned_: its languages)
    void set_car_unlocked(const std::uint8_t* bytes, int n) { std::lock_guard<std::mutex> l(cars_m_); car_unlocked_.assign(bytes, bytes + std::max(0, n)); }
    void fill_cars(b3settings::Env& env);
    static PcPage& instance();
    void set_save_hooks(const SaveHooks& h) { save_ = h; }
    // fsrobust: the window's thread, once a frame: a failed save's status text (native_play's card: it begins
    // "SAVE FAILED", save_store.h ProfileCard::kSaveFailed) the first time it is seen, for the notice; else empty.
    // saveflow: also "NOT SAVED", "SAVE WARNING" and "SAVED" (each a small bubble in the window's corner)
    std::string save_alert();
    // A file dialog's answer (any thread): the path chosen, or none (error: no dialog on this system; else cancelled).
    void dialog_done(int kind, const char* path, const char* error);
    // mac5: the HD pack folder dialog's answer (any thread): applied at the next frame
    void hd_folder_done(const char* path, const char* error);
    // the custom soundtrack's folder dialog's answer (any thread): applied at the next frame
    void music_folder_done(const char* path, const char* error);
    // Any thread (native_play's game thread, b3r_music): the playlist mode and the music folder as the page last had
    // them (published at each frame)
    int music(char* folder, int n);
    int music_volume();   // musicvol1: CUSTOM MUSIC VOLUME in percent, as the page last had it (any thread, b3r_music_volume)
    int music_loudness();   // musicloud: CUSTOM MUSIC LOUDNESS (0 Off, 1 Even out), as the page last had it (any thread)
    int sound_output();   // audioq: SOUND OUTPUT (0 Clean, 1 Original, 2 Enhanced), as the page last had it (any thread, b3r_sound_output)
    // nowplaying1: what OTHER MUSIC APPS detects (any thread: native_play's game thread), shown in its description
    void set_now_playing(const std::string& line) {
        std::lock_guard<std::mutex> lock(music_m_);
        now_playing_ = line;
    }

    // Any thread: open (from b3r_settings_open); true while open.
    void request_open() { open_requested_.store(true); }
    bool active() const { return active_.load(); }
    // the redesign (§8): a full-frame screen is up -- the game's 2D page content withheld under it, its framing kept
    // (View::hud_list); read from the screen's spec ("fullframe") when asked -- not from ui(), which runs after the game's 2D
    // in a frame (a run's first shot drew the whole page)
    // §9 phase A (2026-12-16: no old online page ever drawn): an old online page is current (native_play, each
    // VBlank): the game's own 2D withheld but the framing, whatever screen of ours is up -- or none
    void set_old_page(bool on) { old_page_.store(on); }
    // issue #20 (tools/native/dj_modes.h): the game's AUDIO > DJ option as native_play sees it (1 on, 0 off; -1 no game),
    // and the page's request to change it (DJ TALKS Never / back): -1 none, 0 off, 1 on -- taken once
    void set_game_dj(int on) { game_dj_.store(on); }
    // hdr (GitHub #44): the window's HDR (Env::hdr, hdr_output, the Auto values), every frame
    void set_hdr_state(int system_on, int output, int paper, int peak) {
        hdr_state_.store(system_on | (output << 1) | (std::clamp(paper, 0, 4095) << 3) | (std::clamp(peak, 0, 16383) << 15));
    }
    int take_dj_request() { return dj_request_.exchange(-1); }
    bool old_page() const { return old_page_.load(); }
    bool game_2d_hidden() const {
        if (old_page_.load()) return true;
        std::lock_guard<std::mutex> l(host_mu_);
        const std::string& s = host_open_.load() ? host_spec_ : host_overlay_spec_;
        return (host_open_.load() || !host_overlay_spec_.empty()) && s.find("\nfullframe") != std::string::npos;
    }
    // [menus hook] EA TRAX's popup stalled under RESULTS with no words to show ("songhide", online_ui song_stall_spec): its
    // panel not drawn (view.cpp's framing filter)
    bool song_hidden() const {
        std::lock_guard<std::mutex> l(host_mu_);
        return !host_open_.load() && host_overlay_spec_.find("\nsonghide") != std::string::npos;
    }
    // semodern: a full-frame screen that draws its own heading ("logo" / "heading" in its spec): the game's heading texts
    // (a page's logo and title left from before) withheld under it -- the heading's bar stays
    bool own_heading() const {
        std::lock_guard<std::mutex> l(host_mu_);
        const std::string& s = host_open_.load() ? host_spec_ : host_overlay_spec_;
        const auto own = [](const std::string& x) { return x.find("\nlogo\t") != std::string::npos || x.find("\nheading\t") != std::string::npos; };
        // (and a popup over a screen that draws its own heading -- the hub dimmed under a message: that heading is drawn, so
        //  the game's stays withheld; the shots, 2026-12-17: two headings over each other)
        // (the base only under a popup -- a full screen over it (FRIENDS, RECORDS: "\tscreen" on its first line) hides that
        //  base's heading, so the game's stays)
        const bool screen = host_open_.load() && host_spec_.substr(0, host_spec_.find('\n')).find("\tscreen") != std::string::npos;
        return ((host_open_.load() || !host_overlay_spec_.empty()) && own(s)) || (host_open_.load() && !screen && !host_base_spec_.empty() && own(host_base_spec_));
    }
    bool globe_hidden() const {   // (stage 2: a screen over the hub page that is not the hub -- FIND GAMES: the globe not drawn)
        std::lock_guard<std::mutex> l(host_mu_);
        const std::string& s = host_open_.load() ? host_spec_ : host_overlay_spec_;
        return (host_open_.load() || !host_overlay_spec_.empty()) && s.find("\nnoglobe") != std::string::npos;
    }
    // the online ROOM's overlay as ui() last laid it: its key strip's spans (the mouse's targets: menumouse overlay_targets);
    // *shown false when no overlay is drawn (the game's own page takes the mouse then)
    std::vector<OverlayKey> overlay_keys(bool* shown) const {
        std::lock_guard<std::mutex> l(host_mu_);
        if (shown) *shown = overlay_drawn_;
        return overlay_keys_;
    }
    bool drawn() const { return active_.load() || overlay_on_.load(); }   // (active, or the ROOM's overlay up: ui() has something)
    // paintsel (tools/native/paint_select.h): the car paint panel on SELECT CAR -- the CAR tab's paint rows of the page's
    // player (b3settings::paint_panel_content) in a small box over the page (Menu::panel_items), opened and closed by
    // native_play at the VBlank of the CAR PAINT PANEL button (paint_toggle; the presses: NativePad::take_paint_presses,
    // P or a controller's menus Circle while SELECT CAR takes input), closed by Back too and when the page goes. While it
    // is open active() is true as for the page (the game sees a neutral pad); it reads the pad's reports queued on the
    // VBlank grid (NativePad::panel_feed); its edits apply at once (frame() returns true) and the ini is saved when it
    // closes, as the page's.
    bool panel_open() const { return paint_open_.load(); }
    // Any thread (native_play's game thread, b3r_paint_game): the game's own colour changed on SELECT CAR for `player`
    // (0 / 1): that player's CAR PAINT goes back to Game at the next frame (saved), so the car shows the colour chosen
    void paint_game(int player) { if (player == 0 || player == 1) paint_game_pending_.fetch_or(1 << player); }
    // eightcol (review): any thread (the renderer's View::eight_track): player `player`'s SELECT CAR paint through 8 for
    // car `car` (its "CLASS/CARn") in the game's paint `game` is `shown`; kept in the settings' eight_paints and saved at the
    // next frame (an open page or panel: when it closes)
    void eight_pick(int player, const std::string& car, int game, int shown) {
        std::lock_guard<std::mutex> lk(eight_m_);
        eight_pending_.push_back({player, car, game, shown});
    }
    // Any thread (native_play's game thread, b3r_paint_toggle, at the VBlank of the panel's button): opens the panel for
    // `player` at once (1: active() from now; the render thread lays it out at its next frame; the pad's reports are
    // queued for it from this VBlank: NativePad::panel_feed), or asks an open one to close (0); -1 while PC SETTINGS is open
    int paint_toggle(int player);
    // online3 (2026-12-12): a host panel -- the ONLINE page's QUICK OPTIONS and FRIENDS: OPTIONS (tools/native/online_ui.h)
    // in the paint panel's look (Menu::panel_items), its rows from the game thread. `spec`: the title on the first line,
    // then a row a line: "<id>\t<c|a>\t<value>\t<label>\t<values, '|' between>\t<description>" (c: a choice, Left / Right
    // change it; a: an action, Cross; its value text the one value). Opened at once as the paint panel is (the pad
    // withheld from the game, its reports queued: NativePad::panel_feed); closed by Back, Circle or Start, or by the game.
    // Events for the game thread (host_panel_take): "v <id> <value>" a choice changed, "a <id>" an action, "x" closed; a screen's (online redesign) "o" OPTIONS, "s" its extra, "b" Back (it stays open: the game thread leaves it).
    int host_panel_open(const std::string& spec);   // game thread: 1 opened, -1 another page or panel is open
    void host_panel_rows(const std::string& spec);  // game thread: the rows again (a value changed, a check's result)
    std::string host_panel_take();                  // game thread: the events since the last take, a line each
    void host_panel_close();                        // game thread: closed (its page gone)
    // online redesign: a screen's spec drawn dimmed under the panel while one is open ("" none: the screen's own panel)
    void host_panel_base(const std::string& spec);
    // online redesign (the ROOM): a screen drawn with no panel open (the game keeps the input), dimmed under a popup
    // that opens over it; "" none
    void host_panel_overlay(const std::string& spec);
    bool host_panel_is_open() const { return host_open_.load(); }

    // The run ending (the window closed, Alt+F4, Cmd+Q; render thread, after the last frame): the page, an unanswered
    // next-start question (as KEEP) or the paint panel left open, or edits not yet written -- saved as the page's close
    // saves them, so a quit does not lose that visit's changes. Nothing to do: nothing written
    void flush_at_exit(const std::string& ini);
    // Render thread, once per frame: opens on request, runs the model on `pad` (a DS2 report), returns true when the
    // settings changed (the caller applies `settings()`). Saves `ini` when the page closes.
    // mac5: `mouse` (optional) the window's pointer this frame (MenuMouse::page_pointer: fractions of an output of
    // `aspect`, mapped to the page's 640 x 448 picture, the 4:3 box the page is drawn in); a right click is Back.
    bool frame(const std::array<std::uint8_t, 32>& pad, float seconds, const std::string& ini,
               const MenuMouse::PagePointer* mouse = nullptr, float aspect = 4.0f / 3.0f) {
        const bool changed = frame_body(pad, seconds, ini, mouse, aspect);
        publish_settings();   // (readfix2 [1]: after each frame's edits, the safe copy and the game thread's snapshot)
        return changed;
    }
    // The settings applied (render thread: it owns them). In safe mode the page shows and saves the file's values (the
    // player can turn the culprit off there), while the run keeps safe values over them: safe_settings of the page's,
    // so closing the page brings nothing unsafe back for this run (include/b3settings/safemode.h: safe settings for that
    // run only). readfix2 [1]: the safe copy is made when the settings change (publish_settings), never on a read
    const b3settings::Settings& settings() const { return safe_ ? applied_ : settings_; }
    // Any thread (native_play's game thread: the b3r_* getters): the settings as last published -- an immutable snapshot
    // kept alive by the pointer while it is read (null before load_settings)
    std::shared_ptr<const b3settings::Settings> settings_snapshot() const { return pub_.get(); }
    // The settings as read from the ini at the start (settingsui: the page then writes only the keys it changed, merged
    // into the file as it is at the close: the launcher's edits meanwhile stay)
    void load_settings(const b3settings::Settings& s, bool safe = false) {
        safe_ = safe;
        settings_ = saved_ = s;
        if (!started_set_) started_ = s, started_set_ = true;   // nextstart: the values this run started with
        publish_music();
        pub_any_ = false;     // (safe_ may have changed with the same values)
        publish_settings();   // (before loaded(): a getter that sees it loaded finds a snapshot)
        loaded_.store(true);
    }
    void publish_music();   // (pcpage.cpp: the custom soundtrack's values for the game's thread)
    // extrastart: the renderer has loaded the settings (before that, settings() holds the defaults)
    bool loaded() const { return loaded_.load(); }
    // nextstart: PC SETTINGS' APPLY AND RESTART chosen (once: taken by native_play through b3r_restart_requested)
    bool take_restart() { return restart_requested_.exchange(false); }
    // nextstart: the question box's context, from the window's frame: a race on (APPLY AND RESTART ends it: said), a
    // replay file playing (no APPLY AND RESTART: its settings are the recording's)
    void set_context(bool in_race, bool replay_playback) { in_race_ = in_race, replay_playback_ = replay_playback; }
    // hdkey (1.2): the language our own text is shown in ("" English): LANGUAGE when the disc has it (render thread; hdkey's notice)
    std::string ui_language();
    // mac5: the tab buttons' labels follow the prompts' device (L1 / R1, LB / RB, L / R, the bound keys)
    void set_prompts(PromptDevice d, const PromptKeys& keys) {
        // (B3_PROMPT_TRACE, check runs only: the keyboard caps our screens' key strips draw, said as they change)
        static const bool trace = std::getenv("B3_PROMPT_TRACE") != nullptr;
        if (trace && d == PromptDevice::kKeyboard && !(keys == prompt_keys_)) {
            std::string caps;
            for (int b = 0; b < kPadButtons; ++b)
                if (const std::uint16_t sc = keys.scancode[std::size_t(b)])
                    caps += std::string(caps.empty() ? "" : ", ") + pad_button_name(PadButton(b)) + "=" + SDL_GetScancodeName(SDL_Scancode(sc));
            std::printf("prompts: keyboard caps: %s\n", caps.c_str());
            std::fflush(stdout);
        }
        prompt_device_ = d;
        prompt_keys_ = keys;
    }
    // Offscreen shots: the page's animation clock in game time (b3settings::Menu::set_clock)
    void set_clock(float seconds) { menu_.set_clock(seconds); paint_menu_.set_clock(seconds); }
    // glyphs (2026-12-17): the window the page is drawn in (View::host_ui_list's out_h and aspect), so its button icons
    // are made at their size on screen and put on whole pixels; 0: unknown (the icons scaled from 64 px)
    void set_output(int out_h, float aspect) {
        const float fh = aspect > 0 ? std::min(1.0f, aspect / (4.0f / 3.0f)) : 1.0f;
        out_ppy_ = out_h > 0 ? float(out_h) * fh / 448.0f : 0.0f;
    }
    // the render thread, before ui(): the output's aspect and the wide layout (View::hud_wide) the page is drawn at -- the
    // online screens leave EA TRAX's popup's corner free where it lands (b3settings::frame::song_corner)
    // (song: EA TRAX's popup in the HUD frame drawn under the page, its box -- View::hud_trax)
    void set_view(float aspect, bool wide, bool song = false, float sx0 = 0, float sy0 = 0, float sx1 = 0, float sy1 = 0, bool song_text = true) {
        host_menu_.set_view(aspect, wide, song, sx0, sy0, sx1, sy1, song_text);
        host_base_menu_.set_view(aspect, wide, song, sx0, sy0, sx1, sy1, song_text);
    }
    // sdk2b, any thread (native_play through b3r_mod_*): the code mods' settings rows (b3mod::rows_to_text; the MODS
    // tab), a value changed by the game side (a script, a replay), and the page's changes for the game, one at a time
    // ("<mod>.<key>=<value>"; 0: none), which native_play applies at its next VBlank
    void set_mod_rows(const std::string& text);
    void set_mod_value(const std::string& qualified, const std::string& value);
    int take_mod_change(char* out, int n);
    // remap1 (src/native/input_bindings.h): the control bindings from controls.ini at `path` (empty or no file: the
    // defaults; an empty path saves nothing), handed to NativePad. CONTROLS > BINDINGS edits them: each change is
    // handed on and saved at once.
    void controls_start(const std::string& path);

    // The page as host-UI quads (hud.h HostUi; font texture paths "hudtex:<raster hex>"), for View::host_ui_list.
    // Null while closed or before the fonts are captured.
    std::shared_ptr<const HostUi> ui(const std::shared_ptr<const HostFonts>& fonts,
                                     const std::map<std::uint64_t, std::shared_ptr<const HudTexture>>& textures);

private:
    std::atomic<bool> old_page_{false};
    std::atomic<int> game_dj_{-1}, dj_request_{-1};   // issue #20
    std::atomic<int> hdr_state_{-1};                  // hdr: set_hdr_state's, packed (-1: no window)
    void save_action(std::uint32_t id, const b3settings::Env& env);
    // remap1: the CONTROLS section (frame(): the rows' texts, their edits, the rebind's popup and its input)
    void controls_env(b3settings::Env& env) const;
    bool controls_edit(const b3settings::Edit& e);
    void controls_flow(const std::array<std::uint8_t, 32>& pad, float seconds, const MenuMouse::PagePointer* mouse);
    void controls_changed(const std::string& what, const std::string& shown = {});   // shown: `what` translated (polish122)
    void controls_family();   // padlayout: each player's pad family (the layout Auto shows) from the window's pads
    // rebind2: the shortcuts the page lists for a device (the keyboard: all; a controller: the ones that take a button)
    static std::vector<b3native::input::PortAction> port_list(b3native::input::Device d);
    // photoblur: a port action's own CONTROLS row id (b3settings kActionCtlPhotoFirst..; 0: positional from kActionCtlFirst)
    static std::uint32_t port_row_id(b3native::input::PortAction a);
    bool reset_all_armed_ = false;   // RESET ALL CONTROLS asks first
    b3native::input::PadStyle pad_style() const;
    void set_local_status(std::string s);

    const HostFont* font_for(std::uint8_t flags, const HostFonts& fonts,
                             const std::map<std::uint64_t, std::shared_ptr<const HudTexture>>& textures) const;

    std::atomic<bool> open_requested_{false}, active_{false};
    // paintsel: the car paint panel (its own menu model: the page's focus memory stays the page's)
    std::atomic<bool> paint_open_{false};
    std::atomic<int> paint_game_pending_{0};   // a bit per player: the game's colour changed (b3r_paint_game)
    struct EightPick { int player; std::string car; int game, shown; };   // eightcol
    std::mutex eight_m_;
    std::vector<EightPick> eight_pending_;
    std::atomic<bool> paint_close_asked_{false};
    std::atomic<int> paint_player_{0};
    bool paint_laid_ = false;   // the render thread has opened the panel's menu (paint_menu_.open)
    b3settings::Menu paint_menu_;
    std::uint64_t paint_edits_ = 0;
    bool paint_step(const std::string& ini);   // the game's colour, the panel laid out, the page's going: true when settings changed
    bool paint_frame(const std::array<std::uint8_t, 32>& pad, float seconds, const std::string& ini, const MenuMouse::PagePointer* mouse);
    bool paint_step_report(const std::array<std::uint8_t, 32>& pad, float seconds, const MenuMouse::PagePointer* mouse);
    std::array<std::uint8_t, 32> paint_last_ = b3native::input::neutral_sample();   // the last report taken (held keys repeat)
    bool paint_back_ = false;   // Back taken from a report: the panel closes after this frame's reports
    int paint_layer_ = 0;       // paint2: the layer the panel's colour rows edit (b3settings kLayerBody ..)
    b3settings::ColourPicker paint_picker_;   // paint2: the colour picker (on: it takes the pad)
    int paint_saved_custom_ = 0;               // the layer's switch when the picker opened (BACK puts it back)
    float paint_aspect_ = 4.0f / 3.0f;
    void paint_close(const std::string& ini, const char* why);
    // online3: the host panel
    std::atomic<bool> host_open_{false}, host_close_asked_{false};
    bool host_laid_ = false, host_back_ = false;
    int host_frames_ = 0;   // (frames since it opened: the click that opened it does not act in it)
    // semsound: the focused row, told to the game as "f <id>" when it moves within a screen (its move sound); not on an
    // open or when the game replaces the rows (a new screen: the game plays its own sound for that)
    std::uint32_t host_focus_last_ = 0;
    std::atomic<bool> host_focus_primed_{false};
    bool host_armed_ = false;   // (Back taken only after a report with Circle, Triangle and Start up: Circle also opens it)
    b3settings::Menu host_menu_;
    mutable std::mutex host_mu_;
    std::string host_spec_, host_events_;
    std::array<std::uint8_t, 32> host_last_ = b3native::input::neutral_sample();
    b3settings::Content host_content();
    b3settings::Content host_content_of(const std::string& spec);
    b3settings::Menu host_base_menu_;
    bool overlay_drawn_ = false;           // (ui(): the ROOM's overlay laid this frame -- guarded by host_mu_)
    std::vector<OverlayKey> overlay_keys_;  // (its key strip's spans then)
    std::string host_base_spec_, host_base_laid_, host_overlay_spec_;
    std::atomic<bool> overlay_on_{false};
    void host_step();
    void host_frame(float seconds, const MenuMouse::PagePointer* mouse);
    void host_close(const char* why);
    bool save_now(const std::string& ini, std::string& why);   // the merged save (as the page's close); true when saved
    // readfix2 [1]: render thread, after each frame's edits: when settings_ changed, the safe copy remade (safe mode)
    // and the game thread's snapshot published (one compare a frame otherwise)
    void publish_settings() {
        if (pub_any_ && pub_src_ == settings_) return;
        pub_src_ = settings_, pub_any_ = true;
        if (safe_) applied_ = b3settings::safe_settings(settings_);
        pub_.publish(safe_ ? applied_ : settings_);
    }
    bool frame_body(const std::array<std::uint8_t, 32>& pad, float seconds, const std::string& ini, const MenuMouse::PagePointer* mouse,
                    float aspect);
    SettingsPub pub_;
    b3settings::Settings pub_src_;   // (settings_ as last published)
    bool pub_any_ = false;
    b3settings::Settings settings_;
    bool safe_ = false;              // safe mode: settings_ the file's values, settings() safe ones over them
    b3settings::Settings applied_;   // (safe mode: settings()'s copy)
    b3settings::Settings saved_;   // settingsui: what the ini held when last read or written by the page
    // nextstart: the question box (page.h restart_ask_content) when the page closes with a next-start row changed
    b3settings::Settings started_, visit_;   // the values at this run's start and at the page's opening
    bool started_set_ = false;
    std::atomic<bool> loaded_{false};   // extrastart: load_settings has run
    int visit_next_profile_ = 0;             // SAVE FILE AT START (active-slot.txt) at the page's opening
    bool visit_capture_ = false;             // (taken with the first rows after the opening)
    bool ask_open_ = false;
    b3settings::Menu ask_menu_;
    std::vector<b3settings::PendingChange> ask_changes_;   // translated
    std::atomic<bool> restart_requested_{false};
    bool in_race_ = false, replay_playback_ = false;
    bool ask_frame(const b3settings::Input& in, const b3settings::Env& env, const std::string& ini);
    // langask (2026-12-20): LANGUAGE picked on a language that is not imported: the box says it needs the
    // European disc and offers IMPORT LANGUAGES (the system's file dialog for a disc image; the language chosen once the
    // import brings it) or CANCEL. ask_language_: that language's code while the box is up (the box is ask_menu_)
    std::string ask_language_;
    bool language_ask_frame(const b3settings::Input& in, const b3settings::Env& env);
    void language_disc_done(const char* path, const char* error);   // the dialog's answer (any thread)
    bool lang_pending_ = false;                    // (save_m_) a disc chosen, imported on the page's thread
    std::string lang_pending_path_, lang_wanted_;  // its path; the language picked
    bool lang_test_done_ = false;                  // (B3_LANGASK_TEST: the checks' question, once)
    bool close_page(const std::string& ini);   // the page's close: the controls flushed, the ini merged and saved
    b3settings::Menu menu_;
    std::uint64_t edits_ = 0, serial_ = 0, built_serial_ = ~0ull;
    std::shared_ptr<const HostUi> built_;
    std::uint32_t built_fonts_ = 0;
    bool warned_ = false;
    // textfit (1.4.1, a check): $B3_TEXT_AUDIT=<file> lays every tab, row, value and description of the page (and the
    // paint panel) out once in every language, with the game's fonts, and writes each text wider than its box there
    b3settings::Env audit_env_;
    bool audit_env_ready_ = false, audit_done_ = false;
    // `lacks`: the characters of a text its font has no glyph for (jpdisc: the Japanese disc's font; "" all there)
    void text_audit(const char* path, const b3settings::Measure& measure,
                    const std::function<std::u16string(std::string_view, std::uint8_t)>& lacks);
    PromptDevice prompt_device_ = PromptDevice::kPlayStation;
    PromptKeys prompt_keys_{};
    // settingsui: the prompt bar's and the tab bar's button glyphs (prompts.h paint_prompt_glyph, and the D-pad / arrow
    // keys drawn here), one picture for the device in use; a cell per name (b3settings kGlyphPrefix names)
    // icon: the set's (drawn untinted); tint_dv: > 0, its today's-blue parts are apart, white, that far down the picture
    // (drawn in the item's colour)
    // grow: the cell's height over its row's (keyweights: the arrow-key cluster drawn taller than the row, centred)
    struct GlyphCell { float u0 = 0, v0 = 0, u1 = 0, v1 = 0, aspect = 1; int w_px = 0, h_px = 0; bool icon = false; float tint_dv = 0; float grow = 1; };
    std::map<std::string, GlyphCell> glyph_cells_;
    // glyphs: the same at the heights the page draws them at in pixels (a row each), and those heights
    std::map<std::pair<std::string, int>, GlyphCell> glyph_px_;
    std::set<int> glyph_heights_;
    float out_ppy_ = 0;
    std::shared_ptr<const HostUi::Image> glyph_image_;
    PromptDevice glyph_device_ = PromptDevice::kPlayStation;
    PromptKeys glyph_keys_{};
    std::uint32_t glyph_serial_ = 0;
    PromptKeys page_prompt_keys() const;   // the keyboard: the menus' keys, the section keys on L2 / R2
    void build_glyphs(const std::set<int>& heights);
    SaveHooks save_;
    std::mutex save_m_;
    std::string save_local_;     // a dialog's own result (no file chosen, no dialog), until the next request's result
    int save_serial_seen_ = 0;
    int alert_serial_seen_ = 0;   // fsrobust: save_alert's
    int save_profile_ = 0;
    std::string save_folder_;
    bool hd_pending_ = false;    // mac5: a folder chosen (hd_pending_dir_), to apply on the page's thread
    std::string hd_pending_dir_, hd_status_;
    bool music_pending_ = false;  // the music folder chosen (music_pending_dir_), to apply on the page's thread
    std::string music_pending_dir_, music_status_;
    std::mutex music_m_;         // the published music settings (music_folder_pub_, playlist_mode_pub_)
    // remap1 (render thread)
    std::string controls_path_;
    bool controls_unsynced_ = false;   // fsrobust: controls.ini written since the page opened, not yet flushed to the disk
    // 1.0.1 LANGUAGE: the imported languages (<preferences>/languages, beside controls.ini), scanned once
    std::vector<std::pair<std::string, std::string>> languages_;
    bool languages_scanned_ = false;
    std::filesystem::path languages_root_;   // where they are (langask: where an import writes)
    void scan_languages();   // languages_, once
    // portable mode (1.3.0): the PORTABLE MODE row's state (found once: a write probe of the install folder), shown
    // only when the page edits the player's own data folder (controls.ini there: a window run of the native game)
    bool portable_known_ = false;
    b3settings::Env::Portable portable_;
    std::string portable_dir_;   // the data folder the request goes into (UTF-8)
    void portable_scan();
    b3native::input::Controls controls_ = b3native::input::default_controls();
    bool controls_unread_ = false;   // saves160 (L4): controls.ini is there but did not read: never written over
    std::size_t ctl_player_ = 0, ctl_device_ = 0, ctl_view_ = 0;
    b3native::input::RebindFlow flow_;
    bool flow_left_ = true, flow_right_ = true, flow_confirm_ = true, flow_back_ = true;   // the conflict's edges
    std::string ctl_status_;
    std::string music_folder_pub_;
    std::string now_playing_;   // nowplaying1 (music_m_)
    int playlist_mode_pub_ = 0;
    int music_volume_pub_ = 100;   // musicvol1: CUSTOM MUSIC VOLUME
    int sound_output_pub_ = 0;     // audioq: SOUND OUTPUT
    int music_loudness_pub_ = 1;   // musicloud: CUSTOM MUSIC LOUDNESS
    std::mutex mod_m_;            // sdk2b: the code mods' rows and the changes made here
    std::vector<b3mod::SettingRow> mod_rows_;
    std::deque<std::string> mod_changes_;
};

}  // namespace b3replay

#endif
