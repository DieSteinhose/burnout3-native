// nat_resend.h -- the players' NAT rows sent again while the ROOM is up, so one lost message cannot hold a race's start.
//
// The game [C]: each player tells every other which players it has reached (its rows: their ids and NAT states) with ONE
// reliable message (CB3NetworkAllNATDataFinalisedMessage, id 9, 80 bytes, held at the entry +0xC6C). func_0023B500
// builds the rows each frame of the ROOM's UpdateNATData (0x00315940) and sends them only when they differ from the
// last ones sent (+0x540 / +0x560): nothing ever sends them again. The receiver's NATDataMessageArrivedCallback
// (0x0026E230) drops a message whose sender has no entry yet (acknowledged all the same), and func_0023F5B0 clears a
// prepared message that has not gone out; either way the receiver's rows of that player stay empty, func_0023B380 stays
// false, the ROOM's +0x13A4 with it, and a joiner's launch (mode 11) never leads out to the load: her copy waits until
// the host's race start is in her past and goes back to the front end (find M: random, more likely the longer a
// rematch's ROOM waits).
//
// Here, while the ROOM runs UpdateNATData (mode 11 included: on the joiner that is where it is stuck): once a second, and
// at once when the ROOM's launch begins (mode 17 / 11: a host's Start may lead his page out before the next second),
// each player's entry +0x540[0] is set to -2, so the game's own func_0023B500 sends its rows again by its own path
// (it still waits while the last one is pending, C6C bit 0, and only once the entry's NAT state is 2). The receiver
// overwrites its rows with the same values. A line only when a player's rows have been missing here for over 2 s.
//
// Checks (--strict only): B3NATIVE_TEST_DROP_NAT=joiner|host drops the first message 9 that arrives in each ROOM on
// that side (the lost message, every time); B3NATIVE_NAT_RESEND=0 turns the sending again off (the proof without it).
#ifndef B3NATIVE_NAT_RESEND_H
#define B3NATIVE_NAT_RESEND_H

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace b3native::nat_resend {

// the pure part (tests/test_nat_resend.cpp)
class Plan {
public:
    static constexpr unsigned long long kEvery = 60;      // VBlanks between two sends again (one second)
    static constexpr unsigned long long kMissingSay = 120;  // a player's rows missing this long: one line
    static constexpr unsigned long long kNewRoom = 30;      // no UpdateNATData this long: the next call is a new ROOM

    // a call of UpdateNATData at `now` with the ROOM's launch state (`launching`: mode 17 or 11, the Start taken): true
    // when the rows are to be sent again this time -- once a second, and at once when a launch begins (a host's early
    // Start may lead out before the next second: the game's send loop still sends what is prepared)
    bool frame(unsigned long long now, bool launching = false) {
        const bool fresh = !seen_ || now - last_call_ > kNewRoom;
        if (fresh) new_epoch();
        last_call_ = now;
        seen_ = true;
        const bool launch_began = launching && !launching_;
        launching_ = launching;
        if (fresh) {   // (a new ROOM: the missing clocks start again; the test drop is re-armed by drop_now)
            room_ = now;
            missing_.clear();
            last_send_ = now;   // (the game's own first send comes now; ours a second later)
            return launch_began;
        }
        if (!launch_began && now - last_send_ < kEvery) return false;
        last_send_ = now;
        return true;
    }
    // a player's rows here (`have`: func_0023B380 true) at `now`: true once when they have been missing over 2 s
    bool missing(std::uint32_t player, bool have, unsigned long long now) {
        if (have) { missing_.erase(player); said_.erase(player); return false; }
        auto it = missing_.find(player);
        if (it == missing_.end()) { missing_[player] = now; return false; }
        if (now - it->second <= kMissingSay || said_.count(player)) return false;
        said_[player] = true;
        return true;
    }
    unsigned long long missing_since(std::uint32_t player) const {
        auto it = missing_.find(player);
        return it == missing_.end() ? 0 : it->second;
    }
    // the test switch: true for the first message 9 of each ROOM on the side it names -- once: a ROOM is the time from a
    // pause in the calls (kNewRoom VBlanks without UpdateNATData, or none yet) to the next pause, its messages before its
    // first call included
    bool drop_now(bool side_matches, unsigned long long now) {
        if (!seen_ || now - last_call_ > kNewRoom) new_epoch();
        if (!side_matches || dropped_epoch_ == epoch_) return false;
        dropped_epoch_ = epoch_;
        return true;
    }

private:
    // (one epoch a pause: counted once, whether an arrival or the ROOM's first call sees it first)
    void new_epoch() {
        if (epoch_ != 0 && epoch_for_ == last_call_ && epoch_seen_) return;
        ++epoch_;
        epoch_for_ = last_call_;
        epoch_seen_ = true;
    }
    bool seen_ = false, launching_ = false, epoch_seen_ = false;
    unsigned long long epoch_ = 0, dropped_epoch_ = 0, epoch_for_ = 0;
    unsigned long long last_call_ = 0, last_send_ = 0, room_ = 0;
    std::map<std::uint32_t, unsigned long long> missing_;
    std::map<std::uint32_t, bool> said_;
};

}  // namespace b3native::nat_resend

#ifndef B3NATIVE_NAT_RESEND_PURE   // (the unit test takes only the plan)
#include "b3host/call.h"
#include "hook_table.h"
#include "platform.h"

namespace b3native {

class NatResend {
public:
    static constexpr std::uint32_t kUpdateNat = 0x00315940u;   // CB3OnlineLobbyPage::UpdateNATData
    static constexpr std::uint32_t kArrived = 0x0026E230u;     // CB3NetworkManager::NATDataMessageArrivedCallback
    static constexpr std::uint32_t kMgr = 0x01E32AE0u;         // CB3NetworkManager
    static constexpr std::uint32_t kCount = 0x01E32B08u;       // its player count (+0x28)

    bool install(HookTable& hooks, bool check_run) {
        instance() = this;
        const char* r = check_run ? std::getenv("B3NATIVE_NAT_RESEND") : nullptr;
        resend_ = !(r && r[0] == '0');
        if (const char* d = check_run ? std::getenv("B3NATIVE_TEST_DROP_NAT") : nullptr; d && *d)
            drop_side_ = std::strcmp(d, "host") == 0 ? 2 : std::strcmp(d, "joiner") == 0 ? 1 : 0;
        std::vector<Hook> specs;
        if (hooks.has_row(kUpdateNat)) specs.push_back({kUpdateNat, HookLayer::kPort, &update, &update_});
        if (drop_side_ && hooks.has_row(kArrived)) specs.push_back({kArrived, HookLayer::kPort, &arrived, &arrived_});
        std::string error;
        if (specs.empty() || !hooks.install("port:nat_resend", specs, &error)) {
            std::fprintf(stderr, "native_play: the NAT rows' sending again not installed%s%s\n", error.empty() ? "" : ": ", error.c_str());
            return false;
        }
        return true;
    }

private:
    static NatResend*& instance() { static NatResend* p = nullptr; return p; }
    static unsigned long long now() { return static_cast<unsigned long long>(platform::vblank_count()); }
    static int id_of(std::uint32_t e) { return b3host::call_guest<int>(0x0022FBB0u, e); }

    static void update(const b3host::CallArgs& a, b3host::CallResult& r) {
        NatResend* p = instance();
        const unsigned long long v = now();
        const std::uint32_t page = a.gpr[0].w[0] & 0x01FFFFFFu;   // (the ROOM: its +0x13AC the launch's mode)
        const int mode = page ? static_cast<int>(b3host::load<std::int8_t>(page + 0x13ACu)) : 0;
        const bool again = p->plan_.frame(v, mode == 17 || mode == 11);
        const int n = static_cast<int>(b3host::load<std::uint32_t>(kCount));
        if (again && p->resend_)
            for (int i = 0; i < n && i < 8; ++i)   // (the game's own sender, func_0023B500, sends to each entry when +0x540 differs)
                if (const std::uint32_t e = b3host::call_guest<std::uint32_t>(0x002366D0u, kMgr, i) & 0x01FFFFFFu)
                    b3host::store<std::int32_t>(e + 0x540u, -2);
        p->update_(a, r);
        if (!again) return;   // (the rows' check once a second, after the game's own pass)
        for (int i = 0; i < n && i < 8; ++i) {
            const std::uint32_t e = b3host::call_guest<std::uint32_t>(0x002366D0u, kMgr, i) & 0x01FFFFFFu;
            if (!e) continue;
            const bool have = b3host::call_guest<int>(0x0023B380u, e) != 0;
            const unsigned long long since = p->plan_.missing_since(e);
            if (p->plan_.missing(e, have, v))
                std::printf("native_play: VBlank %llu: online: player %d's NAT rows missing here for %llu VBlanks (since %llu)%s\n", v,
                            id_of(e), v - since, since, p->resend_ ? "; every player's sent again each second" : "; not sent again (B3NATIVE_NAT_RESEND=0)");
        }
    }
    // checks: the first message 9 of a ROOM dropped on the side B3NATIVE_TEST_DROP_NAT names
    static void arrived(const b3host::CallArgs& a, b3host::CallResult& r) {
        NatResend* p = instance();
        const bool host = b3host::call_guest<int>(0x0026F410u, kMgr) != 0;   // AmIHost
        if (p->plan_.drop_now(p->drop_side_ == (host ? 2 : 1), now())) {
            const std::uint32_t m = a.gpr[0].w[0] & 0x01FFFFFFu;
            std::printf("native_play: VBlank %llu: online: TEST the NAT rows from player %d dropped (B3NATIVE_TEST_DROP_NAT)\n", now(),
                        b3host::load<std::int32_t>(m + 4u));
            r = b3host::CallResult{};
            return;
        }
        p->arrived_(a, r);
    }

    nat_resend::Plan plan_;
    bool resend_ = true;
    int drop_side_ = 0;   // 1 the joiner, 2 the host
    void (*update_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*arrived_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
};

}  // namespace b3native
#endif

#endif
