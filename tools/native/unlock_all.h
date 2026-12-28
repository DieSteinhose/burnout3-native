// unlock_all.h -- unlockall (1.6.0): SETTINGS > EXTRAS > PROGRESS > UNLOCK
// EVERYTHING (off by default). Every car, event and track open; the player's own progress untouched.
//
// What the game has [C]: the save holds the profile (CB3Profile, 0x49C bytes: medals, the cars unlocked outright, the
// stats the unlocks come from). What the menus read is a derived global, D_0051BFA0 (0x162 bytes, not in the save), which
// CB3Profile::Evaluate (0x139C00) clears and rebuilds from the profile at load and after each race that counts:
//   +0x000 cars[67] (IsCarUnlocked), +0x057 race events[73], +0x0A0 crash events[100], +0x104 tracks[36] (IsTrackUnlocked,
//   EvaluateTrackUnlocking), +0x128 the ten special events open [10] (func_001372B0: their event open), +0x15A the
//   event kinds with an open event [5] (func_00137F20, from +0x057); the rest are things done or won (signature takedowns
//   +0x043 / +0x13C, crash headlines +0x150, the special events' golds +0x132 -- IsCheatUnlocked -- and +0x15F), left as
//   they are. gCalculatedData +0x11C (0x0051C220) is the table's snapshot (func_00139F20): the results flow announces NEW
//   CAR / NEW EVENT by comparing the two.
//
// The port, with the switch on:
// - after the game's own Evaluate, the unlock bytes above set (as the game's own debug unlock-all, func_00139790, sets
//   them -- without its writes to the profile) and the snapshot taken, so nothing is announced. The counts and the
//   completion % (gCalculatedData +0x24..) are worked out inside Evaluate, before: STATS and World Tour's % stay real.
// - a race does not count for the profile: the "this race counts" test (0x136F30, records_router.h never_counts) answers
//   no -- no totals, no Evaluate, the snapshot only -- and the event's medal (func_00136E10, which writes the pending
//   result the next Evaluate would apply) is not recorded. The port's achievements are not judged (records word bit 46).
// - its races' records on a board of their own (bit 46, "-unlock-everything").
// Turned on in the menus: the game's own table kept, the overlay at once. Turned off: the kept table (the last Evaluate's,
// from the untouched profile) put back, then the snapshot. No guest call from the host side. Never in an online session
// (set_hold) or with the game's own online flag.
#ifndef B3NATIVE_UNLOCK_ALL_H
#define B3NATIVE_UNLOCK_ALL_H

#include "hook_table.h"
#include "records_router.h"
#include "b3host/call.h"
#include "b3host/host.h"

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace b3native {

constexpr std::uint64_t kUnlockAllRecordBit = 1ull << 46;

class UnlockAll {
public:
    static constexpr b3host::gaddr kEvaluate = 0x00139C00u, kMedal = 0x00136E10u;
    static constexpr b3host::gaddr kTable = 0x0051BFA0u, kSnapshot = 0x0051C220u, kProfilePtr = 0x0051BF9Cu;
    static constexpr b3host::gaddr kGameOnline = 0x01E65499u, kCurrentMode = 0x0051BA88u;   // D_01E65499: the game's own online flag
    static constexpr std::uint32_t kTableBytes = 0x162u;
    struct Span { std::uint32_t at, n; };
    static constexpr Span kOpen[] = {{0x000u, 67u}, {0x057u, 73u}, {0x0A0u, 100u}, {0x104u, 36u}, {0x128u, 10u}};
    static_assert(0x15Au + 5u <= kTableBytes);

    bool install(HookTable& hooks) {
        for (b3host::gaddr a : {kEvaluate, kMedal})
            if (!hooks.has_row(a)) {
                std::fprintf(stderr, "unlock_all: %08X is not native: UNLOCK EVERYTHING off\n", a);
                return false;
            }
        std::string error;
        const std::vector<Hook> set = {{kEvaluate, HookLayer::kPort, &evaluate, &next_evaluate_},
                                       {kMedal, HookLayer::kPort, &medal, &next_medal_}};
        if (!hooks.install("port:unlock_all", set, &error)) {
            std::fprintf(stderr, "unlock_all: %s\n", error.c_str());
            return false;
        }
        instance() = this;
        RecordsRule rule;
        rule.name = "unlock_all";
        rule.apart = [this] { return race_on_; };   // (EXTRAS COUNT FOR PROGRESS does not bring these back)
        rule.held_old = rule.apart;
        rule.never_counts = rule.apart;
        rule.never_log = [] {
            std::printf("unlock_all: a race with UNLOCK EVERYTHING: the profile's progress, medals and unlocks left as they were\n");
            std::fflush(stdout);
        };
        rule.kept = [](std::uint64_t, const b3host::CallResult&) {
            std::printf("unlock_all: a race with UNLOCK EVERYTHING: its records on its own board\n");
            std::fflush(stdout);
        };
        RecordsRouter::get().add(std::move(rule));
        return true;
    }

    // The online session's hold (the online code: on while a session is up): off then, the player's own unlocks
    void set_hold(std::function<bool()> f) { hold_ = std::move(f); }
    // The setting (native_play: the renderer's b3r_unlock_everything, or a replay's header), each VBlank it is asked
    void set_wanted(bool on) {
        wanted_ = on;
        sync();
    }
    // A race's stage first seen (and through it): a race with it on at any time keeps its records apart, does not count
    void race_seen(bool racing) {
        if (racing && !racing_) race_on_ = false;
        const bool started = racing && !racing_;
        racing_ = racing;
        if (racing && active_) race_on_ = true;
        if (started) told_kind_ = false;
        if (racing && race_on_ && !told_kind_) {   // the event's kind, once its stage has its logic (achievements.h's vtables)
            const std::uint32_t stage = b3host::load<std::uint32_t>(kCurrentMode) & 0x01FFFFFFu;
            const std::uint32_t logic = stage ? b3host::load<std::uint32_t>(stage + 0x1B4u) & 0x01FFFFFFu : 0;
            const std::uint32_t vt = logic ? b3host::load<std::uint32_t>(logic) : 0;
            const char* kind = vt == 0x004DE980u ? "a race" : vt == 0x004DEBC0u ? "a Burning Lap" : vt == 0x004DECE0u ? "an Eliminator"
                             : vt == 0x004DEE00u ? "a Road Rage" : vt == 0x004DF360u ? "a Crash junction" : nullptr;
            if (kind) {
                told_kind_ = true;
                std::printf("unlock_all: a race with UNLOCK EVERYTHING: %s\n", kind);
                std::fflush(stdout);
            }
        }
    }
    bool race_on() const { return race_on_; }
    bool active() const { return active_; }
    std::uint64_t record_word(std::uint64_t w) const { return race_on_ ? (w ? w : 0x8002ull) | kUnlockAllRecordBit : w; }

private:
    static UnlockAll*& instance() { static UnlockAll* p = nullptr; return p; }
    bool held() const { return (hold_ && hold_()) || b3host::load<std::uint8_t>(kGameOnline) != 0; }
    static std::uint32_t profile() { return b3host::load<std::uint32_t>(kProfilePtr) & 0x01FFFFFFu; }

    // the wanted state put in place: on, the overlay now; off, the game's own tables again
    void sync() {
        const bool want = wanted_ && !held();
        if (want == active_) return;
        active_ = want;
        if (racing_ && active_) race_on_ = true;
        const std::uint32_t p = profile();
        std::printf("unlock_all: UNLOCK EVERYTHING %s%s\n", active_ ? "on" : "off",
                    p ? (active_ ? ": every car, event and track open" : ": the profile's own unlocks again") : " (no profile yet)");
        std::fflush(stdout);
        if (!p) return;
        if (active_) {
            keep();
            overlay();
        } else {
            for (std::uint32_t i = 0; i < kTableBytes; ++i) b3host::store<std::uint8_t>(kTable + i, own_[i]);
            snapshot();
        }
    }
    void keep() { for (std::uint32_t i = 0; i < kTableBytes; ++i) own_[i] = b3host::load<std::uint8_t>(kTable + i); }
    static void snapshot() {
        for (std::uint32_t i = 0; i < kTableBytes; ++i) b3host::store<std::uint8_t>(kSnapshot + i, b3host::load<std::uint8_t>(kTable + i));
    }
    void overlay() {
        for (const Span& s : kOpen)
            for (std::uint32_t i = 0; i < s.n; ++i) b3host::store<std::uint8_t>(kTable + s.at + i, 1);
        for (std::uint32_t k = 1; k <= 4; ++k) b3host::store<std::uint8_t>(kTable + 0x15Au + k, 1);   // the event kinds 1..4 with an
        // open event (func_00137F20 from +0x057: every event open, every kind)
        snapshot();
        ++overlays_;
    }

    static void evaluate(const b3host::CallArgs& a, b3host::CallResult& r) {
        UnlockAll& m = *instance();
        m.next_evaluate_(a, r);
        m.keep();   // (the game's own table, from the profile)
        if (m.active_) m.overlay();
    }
    static void medal(const b3host::CallArgs& a, b3host::CallResult& r) {
        UnlockAll& m = *instance();
        if (!m.active_ && !m.race_on_) { m.next_medal_(a, r); return; }
        std::printf("unlock_all: a race with UNLOCK EVERYTHING: its medal (%d) not recorded\n", int(a.gpr[1].w[0]));
        std::fflush(stdout);
    }

    HookEntry next_evaluate_ = nullptr, next_medal_ = nullptr;
    std::function<bool()> hold_;
    bool wanted_ = false, active_ = false, racing_ = false, race_on_ = false, told_kind_ = false;
    std::uint64_t overlays_ = 0;
    std::uint8_t own_[kTableBytes] = {};
};

}  // namespace b3native

#endif
