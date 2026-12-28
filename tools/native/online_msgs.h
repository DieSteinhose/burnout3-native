// online_msgs.h -- §7's messages (online-menu-redesign §7.1 / 7.2; lead, 2026-12-16): polish's box guard
// (online_box_guard.h) is the one place that decides to show a forced leave or a refused join; it asks this for the words
// where they can say more than its own generic text (online_screens.h leave_message / refuse_message: the host's name, a
// question). One message per event. Installed by native_play once the guard and online_ui exist (menus_install_words);
// inert on a branch without the guard.
#ifndef B3NATIVE_ONLINE_MSGS_H
#define B3NATIVE_ONLINE_MSGS_H

#if __has_include("online_box_guard.h")
#include "online_box_guard.h"
#include "online_screens.h"
#include "online_texts.h"
#include "online_ui.h"

#include <cstdio>
#include <string>

namespace b3native {

// the guard's generic text for a box -> ours: removed -> kicked, the game gone -> the host left (asked: make your own?),
// the connection lost on a joiner -> lost to the host's game. The rest keep the guard's text (false)
inline bool menus_words(std::uint32_t id, online_texts::T generic, const std::string& host, const std::string& kicker, const std::string& lang,
                        bool joining, OnlineBoxGuard::Words& out) {
    namespace os = online_screens;
    const auto bare = [](const std::string& n) { const std::size_t h = n.find('#'); return h == std::string::npos ? n : n.substr(0, h); };   // ("Ben#0465": Ben)
    const std::string host_b = bare(host), kicker_b = bare(kicker);
    os::Message m;
    if (generic == online_texts::kGuardRemoved) m = os::leave_message(os::LeaveWhy::kKicked, kicker_b, lang);
    else if (generic == online_texts::kGuardGameGone) m = os::leave_message(os::LeaveWhy::kHostLeft, host_b, lang);
    else if (generic == online_texts::kGuardConnLost && joining) m = os::leave_message(os::LeaveWhy::kConnectionLost, host_b, lang);
    else return false;
    (void)id;
    out.title = m.title;
    out.line = m.line;
    out.ask = m.ask;
    return true;
}

// online's own hooks (online_ui.h): RESULTS up (old_page_frame, holding, polish's set_hidden via results_on), and the
// game-closed words of a join whose host left mid-sign-in
inline void menus_install_ui() {
    OnlineUi::results_up() = [] { return OnlineUi::menus_results_up(); };
    OnlineUi::host_left_words() = [](const std::string& host, std::string* title, std::string* line) {
        const std::size_t h = host.find('#');
        const online_screens::Message m = online_screens::host_left_plain(h == std::string::npos ? host : host.substr(0, h), std::string(platform::disc::language_text()));
        if (title) *title = m.title;
        if (line) *line = m.line;
    };
}

inline void menus_install_words(OnlineBoxGuard& guard, OnlineUi* ui) {
    guard.set_words([ui](std::uint32_t id, online_texts::T generic, OnlineBoxGuard::Words& w) {
        std::string by;   // (the host's kick notice names who put this copy out: online_was_kicked)
        const bool kicked = platform::online_was_kicked(&by);
        if (!kicked) by.clear();
        // a joiner's lost / gone game (box 2868 among them): its most specific reason first -- a refused join (another
        // version, another mod set), put out, the host's "no new game" -- as online_ui.h's lookup of 2868 says them
        // (online_screens.h lost_message)
        if (ui && online::joining() && (generic == online_texts::kGuardConnLost || generic == online_texts::kGuardGameGone)) {
            online_screens::LostFacts f;
            f.version_line = ui->version_text();
            f.mods = f.version_line.empty() ? platform::online_mods_refused() : std::string();
            f.own_mods = platform::online_mod_names();
            f.kicked = kicked;
            // ("left" only when it is known: its "no new game" or its goodbye; silence -- its program closed, its network or
            //  this one's gone -- is the lost connection, true in every case, and says where to look)
            f.host_done = platform::online_host_done() || platform::online_host_said_bye();
            f.kicker = by.substr(0, by.find('#'));
            const std::string host = platform::online_host_name();
            f.host = host.substr(0, host.find('#'));
            const online_screens::Message m = online_screens::lost_message(f, generic == online_texts::kGuardConnLost, std::string(platform::disc::language_text()));
            w.title = m.title;
            w.line = m.line;
            w.ask = m.ask;
            std::fprintf(stderr, "[online-ui] VBlank %llu: §7: box %u in our words: %s (%s)\n", static_cast<unsigned long long>(platform::vblank_count()), id, w.title.c_str(),
                         !f.version_line.empty() ? "the join's refusal: another version" : !f.mods.empty() ? "the join's refusal: another mod set" : f.kicked ? "put out"
                         : f.host_done ? "the host made no new game" : generic == online_texts::kGuardConnLost ? "the connection lost" : "the game gone");
            return true;
        }
        const bool done = menus_words(id, generic, platform::online_host_name(), by, std::string(platform::disc::language_text()), online::joining(), w);
        if (done) std::fprintf(stderr, "[online-ui] VBlank %llu: §7: box %u in our words: %s\n", static_cast<unsigned long long>(platform::vblank_count()), id, w.title.c_str());
        return done;
    });
    if (ui) ui->menus_results_cancel = [] { return OnlineBoxGuard::answer_results_wait(0); };   // (RESULTS' Leave: the wait's CANCEL)
    guard.set_after_leave([ui](std::uint32_t id, bool yes) {   // (the host left, asked: make your own? -- Yes: CREATE GAME)
        std::fprintf(stderr, "[online-ui] VBlank %llu: §7: box %u's question answered %s\n", static_cast<unsigned long long>(platform::vblank_count()), id, yes ? "Yes" : "No");
        if (yes && ui) ui->menus_open_create();
    });
}

}  // namespace b3native
#endif
#endif
