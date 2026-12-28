// online_friends_look.h -- FRIENDS (or the ROOM's invite list) open: its friends shown offline looked up again while it
// stays open, one at a time, each at most every gap -- a friend who comes online while the list is up is seen without
// closing it. Pure: tests/test_online_friends_look.cpp.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace b3native::online {

struct LookAgain {
    bool shared = false;     // its presence id kept (a friend not met yet has none: nothing to look up)
    int state = 0;           // 0 not known, 1 offline, 2+ online / in a game (asked by the 20 s pings already)
    std::uint64_t looked = 0;  // its last lookup's start (0 never)
};
// the next friend to look up again: shared, shown offline or not known (state <= 1), its last lookup at least gap_ms
// ago -- the one looked up longest ago first (never looked: first of all); -1 none
inline int next_look_again(const std::vector<LookAgain>& f, std::uint64_t now, std::uint64_t gap_ms) {
    int best = -1;
    for (std::size_t i = 0; i < f.size(); ++i) {
        const LookAgain& x = f[i];
        if (!x.shared || x.state > 1) continue;
        if (x.looked && now - x.looked < gap_ms) continue;
        if (best < 0 || x.looked < f[static_cast<std::size_t>(best)].looked) best = static_cast<int>(i);
    }
    return best;
}

// a friend not known yet (state 0, its id kept) shown as being looked for (FRIENDS: Checking...) only while a lookup of
// it is under way, or waits its turn with a DHT node to ask, or within the list's first 20 s; else offline -- with no
// node at all (no internet, UDP blocked) no lookup ever comes, and the row must not look for ever
inline bool still_looking(bool looked_now, bool queued, bool node_seen, std::uint64_t now, std::uint64_t watch_began) {
    return looked_now || (queued && node_seen) || now - watch_began < 20000;
}

}  // namespace b3native::online
