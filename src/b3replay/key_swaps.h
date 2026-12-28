// key_swaps.h -- a key the screen takes as another as it goes down (nativepad.cpp room_key: the title's Enter as Start,
// the ROOM's Space, T and Esc as the port's own), its key-up translated the same way though the screen has gone by then.
// Header-only (tests/test_key_swaps.cpp).
#ifndef B3REPLAY_KEY_SWAPS_H
#define B3REPLAY_KEY_SWAPS_H

#include <cstdint>
#include <utility>

namespace b3replay {

struct KeySwaps {
    std::pair<std::uint16_t, std::uint16_t> slot[4] = {};   // (a key down taken as another: its key, the key it went as)
    // a key down taken as `to`: kept for its key-up; false when four are held already (the caller leaves it untranslated)
    bool take(std::uint16_t from, std::uint16_t to) {
        for (auto& [f, t] : slot)
            if (f == 0) { f = from; t = to; return true; }
        return false;
    }
    // a key-up: as its key went down, the slot let go; a key not taken: itself
    std::uint16_t up(std::uint16_t sc) {
        for (auto& [f, t] : slot)
            if (f == sc) { f = 0; return t; }
        return sc;
    }
    // the window's focus gone: every key let go, no key-up will come -- each slot with it, or that key's next key-up
    // anywhere comes up as the other (Cross held, the next Enter no press)
    void clear() { for (auto& [f, t] : slot) f = t = 0; }
};

}  // namespace b3replay

#endif
