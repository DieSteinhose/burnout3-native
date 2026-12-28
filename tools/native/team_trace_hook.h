// team_trace_hook.h -- development only (B3NATIVE_RR_TEAM_TRACE=1; nothing installed without it): who changes a Road
// Rage team. A player's team is bit 1 of their lobby flags; this copy sends its own with UpdatePlayerParams (0x337F90:
// CGtLobbyJoinGameParams +0x14 the flags) and takes everyone's from the lobby's list in ForEachNetworkOpponent (0x26F4C0:
// a0 the name, a2 this copy's own, t1 the flags). Both logged with the current page, the room page's mode, and the code
// addresses found on the guest's stack (the callers' saved return addresses: the caller is among them).
#ifndef B3NATIVE_TEAM_TRACE_HOOK_H
#define B3NATIVE_TEAM_TRACE_HOOK_H

#include "hook_table.h"
#include "platform.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace b3native {

class TeamTraceHook {
public:
    static constexpr b3host::gaddr kSend = 0x00337F90u, kTake = 0x0026F4C0u;
    bool install(HookTable& hooks) {
        const char* e = std::getenv("B3NATIVE_RR_TEAM_TRACE");
        if (!e || *e != '1') return false;
        std::string error;
        if (!hooks.has_row(kSend) || !hooks.has_row(kTake) ||
            !hooks.install("port:team_trace", {{kTake, HookLayer::kPort, &take, &take_()}}, &error)) {   // (the sends: rematch_params_hook.h logs them)
            std::fprintf(stderr, "team_trace: not installed %s\n", error.c_str());
            return false;
        }
        std::printf("team_trace: on (UpdatePlayerParams, ForEachNetworkOpponent)\n");
        return true;
    }

private:
    using Fn = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static Fn& send_() { static Fn f = nullptr; return f; }
    static Fn& take_() { static Fn f = nullptr; return f; }
    static std::string callers(b3host::gaddr sp) {   // (code addresses on the stack's first 0x200 bytes)
        std::string o;
        int n = 0;
        for (b3host::gaddr k = 0; k < 0x200 && n < 8; k += 4) {
            const std::uint32_t w = b3host::load<std::uint32_t>((sp & 0x01FFFFFFu) + k);
            if (w >= 0x00100000u && w < 0x00500000u && (w & 3) == 0) {
                char b[16];
                std::snprintf(b, sizeof b, " %08X", w);
                o += b;
                ++n;
            }
        }
        return o;
    }
    static std::string where() {
        char b[64];
        std::snprintf(b, sizeof b, "page %08X room mode %u", b3host::load<std::uint32_t>(0x01E90430u) & 0x01FFFFFFu, b3host::load<std::uint8_t>(0x01E98490u + 0x13ACu));
        return b;
    }
    static void send(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr p = static_cast<b3host::gaddr>(a.gpr[1].w[0]) & 0x01FFFFFFu;
        const std::uint32_t f = p ? b3host::load<std::uint32_t>(p + 0x14) : 0;
        std::printf("team_trace: VBlank %llu: sent this player's params %08X,%08X,%08X (team %s); %s; car select +8 %08X +C %08X +28 %08X +20 %08X +24 %08X\n",
                    static_cast<unsigned long long>(platform::vblank_count()), p ? b3host::load<std::uint32_t>(p + 0xC) : 0, p ? b3host::load<std::uint32_t>(p + 0x10) : 0,
                    f, (f & 2) ? "RED" : "BLUE", where().c_str(), b3host::load<std::uint32_t>(0x01E94EF8u), b3host::load<std::uint32_t>(0x01E94EFCu),
                    b3host::load<std::uint32_t>(0x01E94F18u), b3host::load<std::uint32_t>(0x01E94F10u), b3host::load<std::uint32_t>(0x01E94F14u));
        send_()(a, r);
    }
    static void take(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr nm = static_cast<b3host::gaddr>(a.gpr[0].w[0]) & 0x01FFFFFFu;
        std::string name;
        for (b3host::gaddr k = 0; nm && k < 16; ++k) { const char c = static_cast<char>(b3host::load<std::uint8_t>(nm + k)); if (!c) break; name += c; }
        const std::uint32_t f = a.gpr[5].w[0];
        std::printf("team_trace: VBlank %llu: the lobby's list: %s%s flags %u (team %s); %s\n", static_cast<unsigned long long>(platform::vblank_count()),
                    name.c_str(), a.gpr[2].w[0] ? " (this copy)" : "", f, (f & 2) ? "RED" : "BLUE", where().c_str());
        take_()(a, r);
    }
};

}  // namespace b3native

#endif
