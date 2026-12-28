// online_test_clock.h -- checks only (honoured under --strict): the game's 16-bit frame clock at each online game's start,
// and what the network code does with the times it keeps from it.
//   B3NATIVE_ONLINE_TEST_CLOCK=<n>[,<n2>,...] -- this copy's clock (CB3NetworkManager::muFrameCount, 0x004E2A14: a 32-bit
//   counter, one a simulation tick; the network code reads its low 16 bits, wrapping every 65536) set before its 1st,
//   2nd, ... game with others, and only while this copy is alone: at CB3NetworkManager::PrepareForGameStart 0x26DF70
//   (entering online, a game made; before it reads the clock) with no other player, or at ClearAllPlayers 0x236940 (a game
//   left); after a value, the next waits until this copy has raced. Never at a join or in a room: a clock stepped while
//   another copy is linked holds the room's NAT data unfinalised, and its Start refused. Games past the list keep their
//   clock. Each copy reads its own: two copies can start from different clocks, as two PCs do. =log: nothing set, the
//   lines below only.
// With it set, every copy logs (the host too):
//   "online_test_clock: VBlank <v>: TEST CLOCK: game <k>: the clock set to <n> (was <m>)"   (each value applied)
//   "online_test_clock: VBlank <v>: race start: this copy's clock <c> (the race's base)"     (func_00392040, each race)
//   "online_test_clock: VBlank <v>: the reliable-message filter dropped one as older: ..."  (func_00235770: a message
//      whose stamp reads as older than the kept one for its sender and type; every one 300 or more apart -- another
//      sender's clock -- and of the near ones, a sender's own overtaken resends, the first 40, then every 100th:
//      filter_drop_log.h)
//   "online_test_clock: filter summary: <k> kept, <d> dropped as duplicates (the same stamp), <o> dropped as older, <f> of
//      them 300 or more apart"
//      (at the end of the run)
// The network code compares the 16-bit times wrap-aware within 0x5555 frames of each other: some go wrong only in part
// of the clock's range (past 0xAAAA, or across a wrap); a check starts an online step where it wants.
#ifndef B3NATIVE_ONLINE_TEST_CLOCK_H
#define B3NATIVE_ONLINE_TEST_CLOCK_H

#include "filter_drop_log.h"
#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"
#include "platform.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace b3native {

class OnlineTestClock {
public:
    // asked for (a check run with the variable set): the values (none for =log); false otherwise or when unreadable
    static bool requested(bool check_run, std::vector<std::uint16_t>& values) {
        const char* e = check_run ? std::getenv("B3NATIVE_ONLINE_TEST_CLOCK") : nullptr;
        if (!e || !*e) return false;
        values.clear();
        if (std::string(e) == "log") return true;
        const char* p = e;
        while (*p) {
            char* end = nullptr;
            const long n = std::strtol(p, &end, 0);
            if (end == p || n < 0 || n > 0xFFFE || (*end && *end != ',')) {
                std::fprintf(stderr, "online_test_clock: B3NATIVE_ONLINE_TEST_CLOCK=%s: not a list of 0..65534 (0xFFFF is read as 0) or log: ignored\n", e);
                return false;
            }
            values.push_back(static_cast<std::uint16_t>(n));
            p = *end ? end + 1 : end;
        }
        return true;
    }
    bool install(HookTable& hooks, const std::vector<std::uint16_t>& values) {
        values_ = values;
        std::vector<Hook> specs;
        const auto add = [&](b3host::gaddr a, HookEntry f, HookEntry* next) { if (hooks.has_row(a)) specs.push_back({a, HookLayer::kPort, f, next}); };
        add(kPrepareForGameStart, &prepare, &prepare_next_);
        add(kRaceSetup, &race_setup, &race_setup_next_);
        add(kFilter, &filter, &filter_next_);
        add(kClearAllPlayers, &clear_all, &clear_all_next_);
        if (specs.size() != 4) {
            std::fprintf(stderr, "online_test_clock: a function to watch has no row: off\n");
            return false;
        }
        std::string error;
        if (!hooks.install("port:online_test_clock", specs, &error)) {
            std::fprintf(stderr, "online_test_clock: %s\n", error.c_str());
            return false;
        }
        std::atexit([] {
            std::fprintf(stderr, "online_test_clock: filter summary: %u kept, %u dropped as duplicates (the same stamp), %u dropped as older, %u of them "
                         "300 or more apart\n", kept_, duplicates_, older_, far_);
            std::fflush(stderr);
        });
        std::string list;
        for (const std::uint16_t v : values_) list += (list.empty() ? "" : ",") + std::to_string(v);
        std::printf("online_test_clock: on (the clock at each online game's start: %s)\n", list.empty() ? "unchanged, logged" : list.c_str());
        std::fflush(stdout);
        return true;
    }

private:
    static constexpr b3host::gaddr kPrepareForGameStart = 0x0026DF70u, kRaceSetup = 0x00392040u, kFilter = 0x00235770u,
                                   kClearAllPlayers = 0x00236940u, kClock = 0x004E2A14u, kRaceBase = 0x01E654A0u, kPlayers = 0x01E32B08u;
    static inline HookEntry prepare_next_ = nullptr, race_setup_next_ = nullptr, filter_next_ = nullptr, clear_all_next_ = nullptr;
    static inline std::vector<std::uint16_t> values_;
    static inline unsigned next_ = 0, kept_ = 0, duplicates_ = 0, older_ = 0, near_ = 0, far_ = 0;
    static inline bool armed_ = true;   // (a value may be applied: none yet, or this copy has raced since the last)

    static unsigned long long vblank() { return static_cast<unsigned long long>(platform::vblank_count()); }

    // the next value, if one is due and this copy has no other player
    static void apply_if_alone() {
        if (!armed_ || next_ >= values_.size() || b3host::load<std::int32_t>(kPlayers) > 1) return;
        const unsigned k = next_++;
        armed_ = false;
        const std::uint16_t was = b3host::load<std::uint16_t>(kClock);
        b3host::store<std::uint16_t>(kClock, values_[k]);   // (the low half: the 32-bit counter moves at most 65535)
        std::fprintf(stderr, "online_test_clock: VBlank %llu: TEST CLOCK: game %u: the clock set to %u (was %u)\n", vblank(), k + 1,
                     static_cast<unsigned>(values_[k]), static_cast<unsigned>(was));
        std::fflush(stderr);
    }
    static void prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
        apply_if_alone();
        prepare_next_(a, r);
    }
    static void clear_all(const b3host::CallArgs& a, b3host::CallResult& r) {
        clear_all_next_(a, r);
        apply_if_alone();
    }
    static void race_setup(const b3host::CallArgs& a, b3host::CallResult& r) {
        race_setup_next_(a, r);
        armed_ = true;
        std::fprintf(stderr, "online_test_clock: VBlank %llu: race start: this copy's clock %u (the race's base)\n", vblank(),
                     static_cast<unsigned>(b3host::load<std::uint32_t>(kRaceBase) & 0xFFFFu));
        std::fflush(stderr);
    }
    // func_00235770(player manager, message): 1 = dropped. Its ring of 10 (sender +0, stamp +4, type +8) at +0x324; the
    // message's type +3 (s8), sender +4, stamp +0xC (u16)
    static void filter(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr self = a.gpr[0].w[0], m = a.gpr[1].w[0];
        const bool reliable = (b3host::load<std::uint8_t>(m + 2u) & 1u) != 0;
        const std::int32_t sender = b3host::load<std::int32_t>(m + 4u), type = b3host::load<std::int8_t>(m + 3u);
        const std::uint16_t stamp = b3host::load<std::uint16_t>(m + 0xCu);
        int kept_stamp = -1;
        bool same = false;
        for (unsigned i = 0; i < 10; ++i) {
            const b3host::gaddr e = self + 0x324u + 12u * i;
            if (b3host::load<std::int32_t>(e) != sender || b3host::load<std::int32_t>(e + 8u) != type) continue;
            const std::int32_t s = b3host::load<std::int32_t>(e + 4u);
            if (s == stamp) same = true;
            else kept_stamp = s;
        }
        filter_next_(a, r);
        if (!reliable) return;
        if (r.v0.w[0] == 0) { ++kept_; return; }
        if (same) { ++duplicates_; return; }
        ++older_;
        const int apart = static_cast<std::int16_t>(static_cast<std::uint16_t>(stamp - static_cast<std::uint16_t>(kept_stamp)));
        const bool is_far = filter_drop_log::far_apart(apart);
        const unsigned near_count = is_far ? near_ : ++near_;
        if (is_far) ++far_;
        if (filter_drop_log::written(apart, near_count)) {
            std::fprintf(stderr, "online_test_clock: VBlank %llu: the reliable-message filter dropped one as older: sender %d type %d, its stamp %u, the kept "
                         "one's %d (%d apart, as int16)%s\n", vblank(), sender, type, static_cast<unsigned>(stamp), kept_stamp, apart,
                         !is_far && near_count == 40 ? " (near ones from here every 100th; every one 300 or more apart still)" : "");
            std::fflush(stderr);
        }
    }
};

}  // namespace b3native

#endif
