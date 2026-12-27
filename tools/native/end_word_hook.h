// end_word_hook.h -- onlscreens (W3): where the game picks Road Rage's end word online: its finished event,
// CB3MenuFinishedEvent::SetFinishedOnlineRoadRage (func_00430210, called by the finished page's set-up func_0042F0F0),
// which looks its heading up first (game_words_seen.h). A port-layer pass-through round it marks the call, so only that
// lookup is kept. (The offline banner's func_00435DB0 is not called online.)
#ifndef B3NATIVE_END_WORD_HOOK_H
#define B3NATIVE_END_WORD_HOOK_H

#include "game_words_seen.h"
#include "online_rr_results.h"
#include "hook_table.h"

#include <cstdio>
#include <string>

namespace b3native {

class EndWordHook {
public:
    static constexpr b3host::gaddr kPick = 0x00430210u;   // func_00430210(event): its title, then its two lines
    bool install(HookTable& hooks) {
        if (!hooks.has_row(kPick)) {
            std::fprintf(stderr, "end_word: Road Rage's finished event is not native: its RESULTS keeps RESULTS as its heading\n");
            return false;
        }
        std::string error;
        if (!hooks.install("port:end_word", {{kPick, HookLayer::kPort, &pick, &pick_()}}, &error)) {
            std::fprintf(stderr, "end_word: %s: Road Rage's RESULTS keeps RESULTS as its heading\n", error.c_str());
            return false;
        }
        return true;
    }

private:
    using Fn = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static Fn& pick_() { static Fn f = nullptr; return f; }
    static void pick(const b3host::CallArgs& a, b3host::CallResult& r) {
        struct Mark {   // (review: the mark cleared however the call is left -- else any later lookup would count as the end word)
            Mark() { game_words::picking().store(1); }
            ~Mark() { game_words::picking().store(0); }
        } mark;
        pick_()(a, r);
        std::printf("end_word: Road Rage's finished event picked its heading: string %u\n", game_words::end_word().load());
    }
};

// onlscreens W3: the race's teams, set once a race by the online Road Rage logic's OnWorldPrepared
// (func_0038EEE0: each player's car +0x1160 -- RED 1, BLUE 0 and its time limit +0x1390). A port-layer pass-through round
// it marks the moment (online_rr_results.h teams_set_serial), so OnlineUi takes each car's team once, after the game set it
class RrTeamsHook {
public:
    static constexpr b3host::gaddr kSet = 0x0038EEE0u;
    bool install(HookTable& hooks) {
        if (!hooks.has_row(kSet)) {
            std::fprintf(stderr, "rr_teams: Road Rage's team set-up is not native: the teams taken as the race starts\n");
            return false;
        }
        std::string error;
        if (!hooks.install("port:rr_teams", {{kSet, HookLayer::kPort, &set, &set_()}}, &error)) {
            std::fprintf(stderr, "rr_teams: %s: the teams taken as the race starts\n", error.c_str());
            return false;
        }
        return true;
    }

private:
    using Fn = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static Fn& set_() { static Fn f = nullptr; return f; }
    static void set(const b3host::CallArgs& a, b3host::CallResult& r) {
        set_()(a, r);
        online_rr::teams_set_serial().fetch_add(1);
    }
};

}  // namespace b3native

#endif
