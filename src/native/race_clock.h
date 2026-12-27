// race_clock.h -- clocksync (netcode plan step 9): a joiner's race frame lined up with the host's. Header-only, no
// dependencies (tests/test_online_link.cpp).
//
// Each copy's race frame is CB3NetworkManager::muFrameCount (0x004E2A14, 16 bits) less the race's base (0x01E654A0),
// which func_00392040 takes from the counter when that copy's race is set up -- so the copies' frames differ by when each
// was set up (an offset for the session, -2..+4.5 frames measured). The host sends 'C' (the race's id and its race frame
// t_h at that moment) 0, 10 and 20 frames after its setup, as unreliable datagrams: each carries the frame of its own
// sending (never resent), so its lateness is in the arithmetic, not an error. A joiner hearing one at its counter `now`,
// with the link's lowest round trip / 2 as d frames, has the host's base at now - t_h - (the message's delay); the delay
// is at least d, so of the candidates now - t_h - d the earliest is the best (the least delayed message). RaceClockSync
// keeps that, per race id (the latest race heard).
#ifndef B3NATIVE_RACE_CLOCK_H
#define B3NATIVE_RACE_CLOCK_H

#include <cstdint>

namespace b3native::online {

class RaceClockSync {
public:
    // a 'C' heard: the host's race `race`, its race frame `t_host` when it sent, this copy's counter `now` when it came,
    // the one-way delay `delay` (frames)
    // `at`: when it came (any steady clock in frames, e.g. the VBlank count): a race's 'C's come within 20 frames, so one
    // heard more than kSameRace after the last is a new race whatever its id -- each host counts its races from 1, so
    // after another host (or the same one restarted) an id alone would keep the old session's base (review)
    void heard(std::uint8_t race, std::uint16_t t_host, std::uint16_t now, int delay, std::uint64_t at = 0) {
        const std::uint16_t base = static_cast<std::uint16_t>(now - t_host - delay);
        const bool stale = have_ && at > last_at_ + kSameRace;
        last_at_ = at;
        if (!have_ || race != race_ || stale) { have_ = true; race_ = race; base_ = base; ++version_; heard_ = 1; return; }
        ++heard_;
        if (static_cast<std::int16_t>(static_cast<std::uint16_t>(base - base_)) < 0) { base_ = base; ++version_; }   // (earlier: less delayed)
    }
    bool have() const { return have_; }
    std::uint8_t race() const { return race_; }
    std::uint16_t base() const { return base_; }
    unsigned heard() const { return heard_; }
    std::uint64_t version() const { return version_; }   // (changes with each better candidate)
    // a race frame's difference, wrap-aware: a - b
    static int diff(std::uint16_t a, std::uint16_t b) { return static_cast<std::int16_t>(static_cast<std::uint16_t>(a - b)); }

private:
    static constexpr std::uint64_t kSameRace = 600;   // (frames: 10 s)
    std::uint64_t last_at_ = 0;
    bool have_ = false;
    std::uint8_t race_ = 0;
    std::uint16_t base_ = 0;
    unsigned heard_ = 0;
    std::uint64_t version_ = 0;
};

}  // namespace b3native::online

#endif
