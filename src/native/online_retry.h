// online_retry.h -- the online side's timers on a network that fails and comes back: how soon a failed
// step is tried again, how often an unacknowledged datagram is sent, and whether the first address reopens the link.
// Pure, a caller's clock: tests/test_online_retry.cpp.
#pragma once
#include <cstdint>

namespace b3native::online::retry {

// a step that can fail (the DHT routers' names looked up, an announce that reached no node): after each failure the
// next try waits base, doubling up to cap -- never a storm while it keeps failing; a success resets it
struct Backoff {
    std::uint64_t base = 5000, cap = 120000;
    unsigned misses = 0;
    std::uint64_t failed(std::uint64_t now) {
        if (misses < 30) ++misses;
        std::uint64_t wait = base;
        for (unsigned i = 1; i < misses && wait < cap; ++i) wait *= 2;
        return now + (wait < cap ? wait : cap);
    }
    void worked() { misses = 0; }
};

// a datagram owed with no acknowledgement (a new presence id to a friend online): sent `times` times, `gap` apart,
// then given up -- one lost datagram no longer loses it, and it never repeats past that
struct Repeat {
    unsigned times = 5, sent = 0;
    std::uint64_t gap = 1000, next = 0;
    bool due(std::uint64_t now) const { return sent < times && now >= next; }
    void did(std::uint64_t now) { ++sent; next = now + gap; }
    bool over() const { return sent >= times; }
};

// this player's presence id to one friend over the link ('Y' id, item 8a): sent until the friend acknowledges it (a bare
// 'Y'), every `gap` and `times` at most -- the friend drops it while this player is not its friend yet, or before its
// link knows our key; its own id coming re-arms ours (it is our friend now: what it dropped, it takes) unless ours was
// acknowledged
struct PresenceShare {
    Repeat rep{12, 0, 5000, 0};
    bool acked = false;
    bool due(std::uint64_t now) const { return !acked && rep.due(now); }
    void sent(std::uint64_t now) { rep.did(now); }
    void ack() { acked = true; }
    void their_id_came() { if (!acked) rep = Repeat{rep.times, 0, rep.gap, 0}; }
    bool given_up() const { return !acked && rep.over(); }
};

// the first network address seen while ONLINE: with the link already open -- bound to the loopback, ONLINE picked
// before the network came -- it is reopened there, unless players are joined over it (a host's keyed peers, a joiner's
// confirmed host: the loopback's own copies, which a reopen would cut off)
inline bool reopen_on_first_address(bool link_open, bool players_joined) { return link_open && !players_joined; }

// a public list's withdrawal owed: ONLINE left while this game's announce was under way, its entry listed once it lands
// (else up to 150 s as a game nobody answers in others' lists). Sent when that request is back and listed it, not
// sooner than kSpacing after it (the list takes one announce or withdraw in 10 s an address), again on a refusal at its
// time, at most kTries; a new announce replaces the entry and ends it
struct OwedWithdraw {
    static constexpr std::uint64_t kSpacing = 11000;
    static constexpr int kTries = 3;
    bool owed = false;
    std::uint64_t at = 0;
    int tries = 0;
    void arm() { owed = true; at = 0; tries = 0; }
    void request_back(bool listed, std::uint64_t now) { if (!listed) owed = false; else at = now + kSpacing; }
    bool due(std::uint64_t now) const { return owed && now >= at; }
    void answered(bool ok, std::uint64_t again_at) { if (ok || ++tries >= kTries) owed = false; else at = again_at; }
    void cancel() { owed = false; }
};

}  // namespace b3native::online::retry
