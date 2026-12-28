// two_player_menu.h -- twoplayer (two_player.h): the main menu's ONLINE in a two-player session. A session's copies run
// offline (each copy's online stack would answer the game differently), so ONLINE cannot go online in it; the row is not
// greyed (a PC game: owner, 2026-12-13), and picking it asks, in the game's own yes / no box, "Leave the two-player game
// and go online?" [C func_003181E0: a row it cannot take shows box 105 and waits in its state 2; Update 0x318100's
// state 2 polls the box's answer 0x32B2C0 until 0, then closes it]. Yes (4): both games agree to end the session there
// (leave_agreed(): native_play ends it on that VBlank on both copies; player 1's -- the main menu is player 1's pad --
// lands on ONLINE, player 2's starts as a normal game, "the other player left"); No (5): the menu as before. Everything
// here is game-side and the same on both copies (the hooks run on each, from the same inputs): nothing local.
#ifndef B3NATIVE_TWO_PLAYER_MENU_H
#define B3NATIVE_TWO_PLAYER_MENU_H

#include "guest_utf16.h"   // readfix (R17)
#include "hook_table.h"
#include "online_box_guard.h"
#include "online_screens.h"
#include "online_texts.h"
#include "platform.h"
#include "test_events.h"   // (checks: the session's moments)

#include <cstdio>
#include <string>

namespace b3native {

class TwoPlayerMenu {
public:
    bool leave_agreed() const { return leave_; }   // Yes to leaving: the session ends (native_play), on both copies at once
    static TwoPlayerMenu*& instance() { static TwoPlayerMenu* p = nullptr; return p; }
    bool install(HookTable& hooks, std::string (*language)()) {
        if (!hooks.has_row(kMainMenuPage) || !hooks.has_row(kMenuConfirm) || !hooks.has_row(kLookup) || !hooks.has_row(kOnlineBox)) {
            std::fprintf(stderr, "two-player: the main menu's functions are not native: ONLINE as an offline run's\n");
            return false;
        }
        language_ = language;
        instance() = this;
        std::vector<Hook> specs = {{kMainMenuPage, HookLayer::kPort, &main_menu, &main_menu_}, {kLookup, HookLayer::kPort, &lookup, &lookup_}};
        if (hooks.has_row(kBoxAnswer)) specs.push_back({kBoxAnswer, HookLayer::kPort, &box_answer, &box_answer_});
        if (hooks.has_row(kMainMenuPrepare)) specs.push_back({kMainMenuPrepare, HookLayer::kPort, &main_menu_prepare, &main_menu_prepare_});
        std::string why;
        if (!hooks.install("two_player_menu", specs, &why)) { std::fprintf(stderr, "two-player: the main menu hooks: %s\n", why.c_str()); return false; }
        return true;
    }

private:
    static constexpr b3host::gaddr kMainMenuPage = 0x003181E0u;     // the main menu page's input (row 3: ONLINE)
    static constexpr b3host::gaddr kMainMenuPrepare = 0x00318340u;  // its Prepare (ONLINE's greyed flag 0x01E94C4B set before it)
    static constexpr b3host::gaddr kMenuConfirm = 0x0022CFE0u;      // CB3InputManager::GetMenuConfirm(pad)
    static constexpr b3host::gaddr kLookup = 0x00271A00u;           // the string lookup (table, id) -> UTF-16 text
    static constexpr b3host::gaddr kStrings = 0x0051BA44u;          // GLOBALUS.BIN's table
    static constexpr b3host::gaddr kOnlineBox = 0x0032D080u;        // the message box: (component, type, string id, ...)
    static constexpr std::uint32_t kBoxText = 105;                  // the box's string (the no-name box's)
    static constexpr b3host::gaddr kBoxAnswer = 0x0032B2C0u;        // the box's answer (component, pad, 1): 4 yes, 5 no; 0 an OK box's
    std::string (*language_)() = nullptr;
    bool box_ = false;   // the main menu's box is this one (its string 105 ours)
    bool menu_seen_ = false;
    bool leave_ = false;
    void (*box_answer_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*main_menu_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*lookup_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*main_menu_prepare_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;

    // the text as UTF-16 in the online pages' arena (online_ui is not made in a session: its room is free)
    static b3host::gaddr write_text(const std::string& text) {   // (readfix R17: 3-byte UTF-8 too -- its Japanese)
        return write_utf16(GuestArena::kOnlineUi.address, 0x400, text);
    }
    static void main_menu_prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
        b3host::store<std::uint8_t>(0x01E94C4Bu, 0);   // (ONLINE not greyed)
        instance()->main_menu_prepare_(a, r);
    }
    static void main_menu(const b3host::CallArgs& a, b3host::CallResult& r) {
        TwoPlayerMenu* p = instance();
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        b3host::store<std::uint8_t>(self + 0x18 + 8 * 3 + 4, 0);   // (the row's greyed flag)
        if (b3host::load<std::uint32_t>(self + 0x10) != 2) p->box_ = false;   // (the box closed: string 105 the game's again)
        if (!p->menu_seen_) { p->menu_seen_ = true; b3native::test_events::fire("main-menu"); }   // (checks: keys from here)
        if (b3host::load<std::uint16_t>(self + 0x14) == 3 && b3host::call_guest<int>(kMenuConfirm, 0x004F50C0u, 0) != 0) {
            const std::string lang = p->language_ ? p->language_() : std::string();
            write_text(online_texts::online_text(online_texts::kTwoPlayerInSession, lang));
            p->box_ = true;
            OnlineBoxGuard::port_call(kOnlineBox, 0x01E898E8u, 7, kBoxText, 15, 0);   // (7: yes / no)
            std::fprintf(stderr, "[two-player] VBlank %llu: main menu ONLINE in a session: asked whether to leave it\n",
                         static_cast<unsigned long long>(platform::vblank_count()));
            b3host::store<std::uint32_t>(self + 0x10, 2);
            b3native::test_events::fire("twoplayer-online");
            r = b3host::CallResult{};
            r.v0.w[0] = 1;
            return;
        }
        p->main_menu_(a, r);
    }
    // the box's answer as the main menu polls it: Yes / No both close it (0, as an OK box's), Yes agreeing to leave
    static void box_answer(const b3host::CallArgs& a, b3host::CallResult& r) {
        TwoPlayerMenu* p = instance();
        p->box_answer_(a, r);
        if (!p->box_ || (a.gpr[0].w[0] & 0x01FFFFFFu) != 0x01E898E8u) return;
        const std::uint32_t ans = r.v0.w[0];
        if (ans != 4 && ans != 5) return;
        p->box_ = false;
        if (ans == 4) p->leave_ = true;
        std::fprintf(stderr, "[two-player] VBlank %llu: leave the two-player game and go online? %s\n",
                     static_cast<unsigned long long>(platform::vblank_count()), ans == 4 ? "Yes: the session ends on both" : "No");
        b3native::test_events::fire(ans == 4 ? "twoplayer-leave" : "twoplayer-stay");
        r = b3host::CallResult{};
        r.v0.w[0] = 0;
    }
    static void lookup(const b3host::CallArgs& a, b3host::CallResult& r) {
        TwoPlayerMenu* p = instance();
        if (p->box_ && (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings && a.gpr[1].w[0] == kBoxText) {
            r = b3host::CallResult{};
            r.v0.w[0] = GuestArena::kOnlineUi.address;
            return;
        }
        p->lookup_(a, r);
    }
};

}  // namespace b3native

#endif
