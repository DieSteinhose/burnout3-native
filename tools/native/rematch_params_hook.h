// rematch_params_hook.h -- onlscreens: a rematch's player params as the game's own send after car select has them.
// After car select the game builds this player's lobby params in CB3OnlineLobbyState::HandleSelectCarEvents (0x30F490,
// event 0): its lobby row read (vtable +0xB8 into 0x01E997AC), the car (car select +8 / +C) and the paint (car select
// +0x28, the flags' top byte) put in, bit 0 set, the row's other 23 flag bits kept -- bit 1 the Road Rage team. In a
// rematch our lead-out comes before the new game's row has anything of this player's (-1, or 0s), so those bits went
// out as 0xFFFFFF or 0: the team turned by chance. Fixed there, once: in a rematch, the low bits are this player's own
// from their last real send (UpdatePlayerParams 0x337F90, a car in it) -- the team raced, or chosen since. Port-layer
// pass-throughs; development only besides: B3NATIVE_RR_TEAM_TRACE=1 logs every params sent.
#ifndef B3NATIVE_REMATCH_PARAMS_HOOK_H
#define B3NATIVE_REMATCH_PARAMS_HOOK_H

#include "b3host/call.h"
#include "hook_table.h"
#include "online_room_rules.h"
#include "platform.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace b3native::rematch_params {

inline std::atomic<bool>& rematch_now() { static std::atomic<bool> r{false}; return r; }   // (online_ui: in a rematch, to its race)
inline std::atomic<bool>& own_switch() { static std::atomic<bool> s{false}; return s; }    // (online_ui: SWITCH TEAMS being sent)
inline std::atomic<std::uint32_t>& last_flags() { static std::atomic<std::uint32_t> f{0}; return f; }
inline std::atomic<bool>& have_last() { static std::atomic<bool> h{false}; return h; }
using online_room::rematch_flags;   // (online_room_rules.h: the pure rules)
using online_room::real_send;

class Hook {
public:
    static constexpr b3host::gaddr kSend = 0x00337F90u, kSelectCar = 0x0030F490u, kParams = 0x01E997ACu;
    bool install(HookTable& hooks) {
        std::string error;
        if (!hooks.has_row(kSend) || !hooks.has_row(kSelectCar) ||
            !hooks.install("port:rematch_params", {{kSend, HookLayer::kPort, &send, &send_()}, {kSelectCar, HookLayer::kPort, &select, &select_()}}, &error)) {
            std::fprintf(stderr, "rematch_params: not installed %s: a rematch's params as the game builds them\n", error.c_str());
            return false;
        }
        return true;
    }

private:
    using Fn = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static Fn& send_() { static Fn f = nullptr; return f; }
    static Fn& select_() { static Fn f = nullptr; return f; }
    static void send(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr p = static_cast<b3host::gaddr>(a.gpr[1].w[0]) & 0x01FFFFFFu;
        // (in a rematch the room page balances the teams again on entering -- CB3OnlineLobbyPage::Update's func_0026C950:
        //  RED when fewer than half are RED -- over the team raced: there the team bit stays the player's own last one,
        //  unless the send is their own SWITCH TEAMS)
        if (p && rematch_now().load() && have_last().load() && !own_switch().load()) {
            const std::uint32_t f = b3host::load<std::uint32_t>(p + 0x14), keep = (f & ~2u) | (last_flags().load() & 2u);
            if (keep != f && b3host::load<std::uint32_t>(p + 0xC) != 0xFFFFFFFFu) {
                b3host::store<std::uint32_t>(p + 0x14, keep);
                std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: this player's team kept over the room's balancing (flags %08X, sent %08X)\n",
                             static_cast<unsigned long long>(platform::vblank_count()), f, keep);
            }
        }
        if (p) {
            const std::uint32_t lo = b3host::load<std::uint32_t>(p + 0xC), hi = b3host::load<std::uint32_t>(p + 0x10), f = b3host::load<std::uint32_t>(p + 0x14);
            if (real_send(lo, hi, f)) { last_flags().store(f); have_last().store(true); }
            static const bool trace = [] { const char* e = std::getenv("B3NATIVE_RR_TEAM_TRACE"); return e && *e == '1'; }();
            if (trace) {   // (with the native call chain: who sent them)
                std::string chain;
                const unsigned d = b3host::native_chain::t_depth;
                for (unsigned k = d > 8 ? d - 8 : 0; k < d && k < b3host::native_chain::kMax; ++k) {
                    char c[16];
                    std::snprintf(c, sizeof c, " > %08X ", b3host::native_chain::t_chain[k]);
                    chain += c + b3host::describe_function(b3host::native_chain::t_chain[k]);
                }
                std::printf("team_trace: VBlank %llu: sent this player's params %08X,%08X,%08X (team %s); chain%s\n", static_cast<unsigned long long>(platform::vblank_count()),
                            lo, hi, f, (f & 2) ? "RED" : "BLUE", chain.c_str());
            }
        }
        send_()(a, r);
    }
    static void select(const b3host::CallArgs& a, b3host::CallResult& r) {
        select_()(a, r);
        if (a.gpr[1].w[0] != 0 || !rematch_now().load() || !have_last().load()) return;   // (event 0: a car taken; a rematch only)
        const std::uint32_t built = b3host::load<std::uint32_t>(kParams + 0x14);
        const std::uint32_t want = rematch_flags(built, last_flags().load());
        if (want == built) return;
        b3host::store<std::uint32_t>(kParams + 0x14, want);
        std::fprintf(stderr, "[online-ui] VBlank %llu: REMATCH: this player's params as their last real ones (flags %08X, now %08X)\n",
                     static_cast<unsigned long long>(platform::vblank_count()), built, want);
    }
};

}  // namespace b3native::rematch_params

#endif
