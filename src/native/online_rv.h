// online_rv.h -- the host's probe back to the joiners a rendezvous walk finds under its code (platform_dirtysock.cpp
// rendezvous_tick): which endpoints get probed, and again. Pure: tests/test_online_rv.cpp.
//
// A joiner's endpoint found by a walk is probed 3 times (the host's router then lets its hello in). One that a later walk
// still reports, its probes spent and the last over kAgainMs ago, is probed 3 times again: a player who leaves and comes
// back by code, or whose first try came after the probes, reached the host's router after its opening had expired and
// was never let in. At most kMax kept; the oldest spent one makes room for a new one.
#pragma once
#include <cstdint>
#include <vector>

#include "net_addr.h"

namespace b3native::online::rv {

struct Probe { Addr ep; unsigned left = 3; std::uint64_t next = 0; std::uint64_t last = 0; };
constexpr std::size_t kMax = 16;
constexpr std::uint64_t kAgainMs = 30000;
enum class Noted { kNone, kNew, kAgain };

inline Noted note(std::vector<Probe>& v, const Addr& e, std::uint64_t now) {
    for (Probe& p : v) {
        if (!(p.ep == e)) continue;
        if (p.left == 0 && now >= p.last + kAgainMs) { p.left = 3; p.next = now; return Noted::kAgain; }
        return Noted::kNone;
    }
    if (v.size() >= kMax) {   // (full: the oldest spent entry goes; none spent: no room)
        std::size_t oldest = v.size();
        for (std::size_t i = 0; i < v.size(); ++i)
            if (v[i].left == 0 && (oldest == v.size() || v[i].last < v[oldest].last)) oldest = i;
        if (oldest == v.size()) return Noted::kNone;
        v.erase(v.begin() + static_cast<long>(oldest));
    }
    v.push_back({e, 3, now, now});
    return Noted::kNew;
}

// the next probe due (2 a second at most across all): the entry to send to, or nullptr
inline Probe* due(std::vector<Probe>& v, std::uint64_t now, std::uint64_t last_any) {
    if (now < last_any + 500) return nullptr;
    for (Probe& p : v)
        if (p.left && now >= p.next) return &p;
    return nullptr;
}
inline void sent(Probe& p, std::uint64_t now) { --p.left; p.next = now + 1000; p.last = now; }

}  // namespace b3native::online::rv
