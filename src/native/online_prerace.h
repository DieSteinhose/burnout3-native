// online_prerace.h -- the pre-race band's data on the link (online-menu-redesign §8 stage 5, menus): the host's loaded
// list 'L' (platform_netcfg.cpp online_start_watch) read and extended. Display data only: nothing of a race reads it.
//   'L' n, then n x (id(4, big-endian) loaded(1))  -- the list every copy reads (online_ready_text)
//   then, optional (menus): the host's wait time-out still to run, whole seconds (1 byte; 255 not known)
// A copy that reads only the entries ignores the tail; a list without the tail reads as "not known".
#ifndef B3NATIVE_ONLINE_PRERACE_H
#define B3NATIVE_ONLINE_PRERACE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace b3native::online {

struct LoadedEntry { std::int32_t id = 0; bool loaded = false; };

// the entries and the tail's seconds (-1 not known); false: not an 'L' list
inline bool parse_loaded_list(const std::string& l, std::vector<LoadedEntry>* out, int* secs_left) {
    if (secs_left) *secs_left = -1;
    if (out) out->clear();
    if (l.size() < 2 || l[0] != 'L') return false;
    const std::size_t n = static_cast<std::uint8_t>(l[1]);
    std::size_t at = 2;
    for (std::size_t i = 0; i < n && at + 5 <= l.size(); ++i, at += 5) {
        std::uint32_t id = 0;
        for (int k = 0; k < 4; ++k) id = id << 8 | static_cast<std::uint8_t>(l[at + static_cast<std::size_t>(k)]);
        if (out) out->push_back({static_cast<std::int32_t>(id), l[at + 4] != 0});
    }
    if (at == 2 + 5 * n && at < l.size() && secs_left) {
        const int s = static_cast<std::uint8_t>(l[at]);
        *secs_left = s == 255 ? -1 : s;
    }
    return true;
}
// the tail: the seconds left (rounded up, at most 254), or 255 when not known (< 0)
inline void append_secs_left(std::string& l, float secs) {
    const int s = secs < 0 ? 255 : std::min(254, static_cast<int>(std::ceil(secs)));
    l += static_cast<char>(static_cast<std::uint8_t>(s));
}

}  // namespace b3native::online

#endif
