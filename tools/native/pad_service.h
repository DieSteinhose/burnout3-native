// pad_service.h -- batch B (B2): direct input. The game's input manager
// (CGtInputManagerPS2Pad2::UpdatePort 0x214610, once per port per update) asks libpad2 for a socket, its state, the
// pad's button profile and its 32-byte report. On the old path those go through libdbc's pad sockets (the host answers
// libdbc's rows; each pad_vblank writes a plugged port's report into the socket's DMA side, which libpad2 reads back).
// Here libpad2's five calls are answered directly: no libdbc pad socket is made and no DMA side is written.
//
// What the game gets is today's, call for call: the socket ids (libpad2's lowest free), GetState's 1 / 0, the
// profile's 5 bytes and the 32 report bytes on the same updates, libpad2's channel descriptors (scePad2SetButtonOrder's
// logic, which scePad2GetButtonInfo reads). For that the service keeps what decides each call's path today: per socket
// id libpad2's "linked" flag and last DMA counter (+4, +8: kept across a reused id, as libpad2's table), and libdbc's
// status word; per socket the DMA side writes pad_vblank would make (on_latch: plugged -> a report, state 1; pulled
// after a report -> state 0).
//
// Virtual time (2026-12-19: the old costs charged): the old path's nested calls are charged in their order
// (platform_charge.h): SyncDCache for each GetSide / GetSide2, sceDbcGetDepNumber's status read (SyncDCache, DIntr,
// EIntr) and RPC, sceDbcReceiveData's / CreateSocket's / DeleteSocket's RPC, each row's own cost at its return -- so
// virtual time, and where events are delivered, are the old path's. libpad2's own entry costs are the dispatcher's (the
// hooked rows keep them); its calls inside its own unit (GetSide, CheckDma, SetButtonOrder ...) cost nothing today.
//   - rumble: libvib's requests on a direct socket go to its port's actuator channel (platform_dbc set_direct_pad_port);
//     libvib's own profile query (func_002174A0: sceDbcReceiveData on the pad's socket; no game code calls it today) is
//     answered there too, from the port's latch.
//   - socket ids: libpad2's lowest free among the pads' own sockets. On the old path libdbc numbered them among all its
//     sockets (the card's too), so an id may differ where a card socket sat below it: the game uses them only as handles
//     into libpad2's table, so this shows in RAM only (as the sockets and DMA sides no longer written).
//   - B3NATIVE_PAD_DEVICE=1: not installed (the old path; native_play also keeps it for a replay recorded before B2).
#ifndef B3NATIVE_PAD_SERVICE_H
#define B3NATIVE_PAD_SERVICE_H

#include "hook_table.h"
#include "platform_charge.h"
#include "platform_sif.h"

#include "b3host/call.h"
#include "b3host/host.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace b3native {

class PadService {
public:
    // libpad2 (retail; src/libs/sce/libpad2.cpp)
    static constexpr b3host::gaddr kCreate = 0x00215708u, kDelete = 0x00215810u, kGetState = 0x00215A10u,
                                   kProfile = 0x00215940u, kRead = 0x00215868u;
    static constexpr b3host::gaddr kSockets = 0x00676480u;   // libpad2's 16 sockets, 0x334 bytes each
    static constexpr std::uint32_t kSocketSize = 0x334u, kCount = 16;
    static constexpr std::uint8_t kProfileBytes[5] = {0xFF, 0xFF, 0xFF, 0xFF, 0x78};   // a DualShock 2's channels
    // what the old path's nested calls charge (platform_dbc.cpp's rows and their libsif / kernel calls)
    static constexpr b3host::gaddr kSyncDCache = 0x0010C718u, kSifCallRpc = 0x0010F1E8u, kDIntr = 0x00114E60u,
                                   kEIntr = 0x00114EB8u, kDbcCreate = 0x00216268u, kDbcDelete = 0x00216340u,
                                   kDbcDepNumber = 0x002163C8u, kDbcReceive = 0x00216D20u;

    bool install(HookTable& hooks) {
        if (const char* e = std::getenv("B3NATIVE_PAD_DEVICE"); e && e[0] == '1' && !e[1]) return false;
        for (const b3host::gaddr at : {kCreate, kDelete, kGetState, kProfile, kRead})
            if (!hooks.has_row(at)) { std::fprintf(stderr, "pad_service: %08X has no native entry: the pads' old path\n", at); return false; }
        std::string error;
        if (!hooks.install("port:pad_service", {{kCreate, HookLayer::kPort, &on_create, &next_[0]},
                                                {kDelete, HookLayer::kPort, &on_delete, &next_[1]},
                                                {kGetState, HookLayer::kPort, &on_get_state, &next_[2]},
                                                {kProfile, HookLayer::kPort, &on_profile, &next_[3]},
                                                {kRead, HookLayer::kPort, &on_read, &next_[4]}}, &error)) {
            std::fprintf(stderr, "pad_service: %s: the pads' old path\n", error.c_str());
            return false;
        }
        bind();
        std::printf("pad_service: the pads answered directly (B3NATIVE_PAD_DEVICE=1: libdbc's pad sockets)\n");
        return true;
    }
    ~PadService() {
        if (instance() == this) {
            instance() = nullptr;
            platform::sif::set_direct_pad_port(nullptr);
            platform::sif::set_pad_latch_listener(nullptr);
        }
    }
    // (tests: tests/test_pad_service.cpp) the service without a hook table
    void bind() {
        instance() = this;
        platform::sif::set_direct_pad_port(&port_of);
        platform::sif::set_pad_latch_listener(&on_latch);
    }
    static bool answer(b3host::gaddr fn, const b3host::CallArgs& a, b3host::CallResult& r) {
        switch (fn) {
        case kCreate: on_create(a, r); return true;
        case kDelete: on_delete(a, r); return true;
        case kGetState: on_get_state(a, r); return true;
        case kProfile: on_profile(a, r); return true;
        case kRead: on_read(a, r); return true;
        default: return false;
        }
    }
    // a direct socket's port, or -1 (rumble: platform_dbc's sceDbcSendData2)
    static int port_of(int socket) {
        const PadService* s = instance();
        if (!s || socket < 0 || socket >= static_cast<int>(kCount) || !s->socks_[socket].used) return -1;
        return s->socks_[socket].port;
    }
    // pad_vblank's DMA side writes for the direct sockets (the platform's latch, once libdbc's work area is set)
    static void on_latch() {
        PadService* p = instance();
        if (!p) return;
        for (std::uint32_t id = 0; id < kCount; ++id) {
            Sock& s = p->socks_[id];
            if (!s.used) continue;
            unsigned char report[32];
            const bool plugged = platform::sif::pad_latched(s.port, report, nullptr);
            if (!plugged && !s.reported) continue;
            p->status_[id] = plugged ? 1u : 0u;
            s.counter = s.counter == 0x7FFFFFFF ? 1 : s.counter + 1;
            s.side_state = plugged ? 1 : 0;
            s.side_data = plugged;
            if (plugged) std::memcpy(s.report, report, 32);
            s.reported = plugged;
        }
    }

private:
    struct Sock {
        bool used = false;
        int port = 0;
        std::int32_t counter = 0;     // the newest side's DMA counter (0: no side written)
        std::uint8_t side_state = 0;  // its state byte
        bool side_data = false;       // its data / profile lengths nonzero (a plugged port's write)
        bool reported = false;        // pad_vblank's "reported" (its last write was plugged)
        unsigned char report[32] = {};
    };
    static PadService*& instance() { static PadService* p = nullptr; return p; }
    static std::uint32_t u32(const b3host::CallArgs& a, int i) { return a.gpr[i].w[0]; }
    static void ret(b3host::CallResult& r, int v) {
        r = b3host::CallResult{};
        r.v0.w[0] = static_cast<std::uint32_t>(v);
        r.v0.w[1] = v < 0 ? 0xFFFFFFFFu : 0u;
    }
    static b3host::gaddr entry(int s) { return kSockets + kSocketSize * static_cast<std::uint32_t>(s); }
    static bool plugged_now(int port) { return platform::sif::pad_plugged_now(port); }

    // libpad2's +4 (linked) and +8 (the last DMA counter seen) live in its table (guest memory) as today
    static bool linked(int s) { return b3host::load<std::uint32_t>(entry(s) + 0x4) != 0; }
    // scePad2LinkDriver -> sceDbcGetDepNumber (its row: the status read, then an RPC when the status is 1): the result
    bool link(int s) {
        platform::charge(kSyncDCache);   // read_status: the status words' cache lines, interrupts off and on
        b3host::call_guest<int>(kDIntr);
        b3host::call_guest<int>(kEIntr);
        bool ok = false;
        if (status_[s] == 1) {
            ok = socks_[s].used && plugged_now(socks_[s].port);
            platform::charge(kSifCallRpc);
        }
        platform::charge(kDbcDepNumber);
        if (ok) {
            b3host::store<std::uint32_t>(entry(s) + 0xC, 0);
            b3host::store<std::uint32_t>(entry(s) + 0x4, 1);
        }
        return ok;
    }
    // scePad2CheckDma (GetSide: SyncDCache): a side newer than the last one seen
    bool check_dma(int s) {
        platform::charge(kSyncDCache);
        const std::int32_t c = socks_[s].counter;
        const std::int32_t seen = static_cast<std::int32_t>(b3host::load<std::uint32_t>(entry(s) + 0x8));
        if (c != 0 && c != seen) {
            b3host::store<std::uint32_t>(entry(s) + 0x8, static_cast<std::uint32_t>(c));
            return true;
        }
        return false;
    }
    // scePad2GetState's body (also run inside GetButtonProfile)
    int get_state(int s) {
        if (!linked(s) && !link(s)) return 0;
        if (check_dma(s)) {
            platform::charge(kSyncDCache);   // GetSide2 (the side's +4 is set once written: no relink)
            return socks_[s].side_state;
        }
        // sceDbcReceiveData: the newest side's state (before the first one, the device's own: 1)
        platform::charge(kSifCallRpc);
        platform::charge(kDbcReceive);
        return socks_[s].counter != 0 ? socks_[s].side_state : 1;
    }
    // libpad2's channel descriptors from the profile (scePad2SetButtonOrder's logic; it costs nothing today: a call
    // inside libpad2's unit)
    static void set_button_order(int s) {
        const b3host::gaddr desc0 = entry(s) + 0x14u;
        int bit = 0, byte = 0, dbit = 0;
        const std::uint8_t* mask = kProfileBytes;
        for (int ch = 0; ch < 40; ++ch) {
            const b3host::gaddr d = desc0 + 16u * static_cast<std::uint32_t>(ch);
            if ((*mask >> bit) & 1) {
                b3host::store<std::uint32_t>(d + 0x0, 1);
                b3host::store<std::uint32_t>(d + 0x8, static_cast<std::uint32_t>(byte));
                b3host::store<std::uint32_t>(d + 0xC, static_cast<std::uint32_t>(dbit));
                if (static_cast<unsigned>(ch - 16) < 16u || static_cast<unsigned>(ch - 35) < 4u) {
                    b3host::store<std::uint32_t>(d + 0x4, 8);
                    ++byte;
                } else {
                    ++dbit;
                    b3host::store<std::uint32_t>(d + 0x4, 1);
                    if ((dbit & 7) == 0) { ++byte; dbit = 0; }
                }
            } else {
                b3host::store<std::uint32_t>(d + 0x0, 0);
                b3host::store<std::uint32_t>(d + 0x8, 0);
                b3host::store<std::uint32_t>(d + 0xC, 0);
            }
            if ((++bit & 7) == 0) { ++mask; bit = 0; }
        }
    }

    // int scePad2CreateSocket(unsigned int *param, side *buf): the buffer 64-byte aligned (else -1). libdbc's create
    // (an RPC; "connected" published at once for a plugged port), then libpad2's entry: created, not linked yet.
    static void on_create(const b3host::CallArgs& a, b3host::CallResult& r) {
        PadService* p = instance();
        const b3host::gaddr param = u32(a, 0), buf = u32(a, 1);
        if (buf & 0x3Fu) { ret(r, -1); return; }
        int s = 0;
        while (s < static_cast<int>(kCount) && p->socks_[s].used) ++s;
        const int port = param ? static_cast<int>(b3host::load<std::uint32_t>(param + 4) & 1u) : 0;
        if (s < static_cast<int>(kCount)) {
            p->socks_[s] = Sock{};
            p->socks_[s].used = true;
            p->socks_[s].port = port;
            if (plugged_now(port)) p->status_[s] = 1;
        }
        platform::charge(kSifCallRpc);
        platform::charge(kDbcCreate);
        if (s == static_cast<int>(kCount)) { ret(r, -1); return; }
        const b3host::gaddr e = entry(s);
        b3host::store<std::uint32_t>(e + 0x10, buf);   // the two sides (never written)
        b3host::store<std::uint32_t>(e + 0x0, 1);      // created (+4 linked and +8 as the id's table holds them: today's)
        ret(r, s);
    }
    static void on_delete(const b3host::CallArgs& a, b3host::CallResult& r) {
        PadService* p = instance();
        const int s = static_cast<int>(u32(a, 0));
        int res = -1;
        if (s >= 0 && s < static_cast<int>(kCount) && p->socks_[s].used) {
            if (p->socks_[s].reported) p->status_[s] = 0;
            p->socks_[s] = Sock{};
            res = 1;
        }
        platform::charge(kSifCallRpc);
        platform::charge(kDbcDelete);
        if (res >= 0) {
            b3host::store<std::uint32_t>(entry(s) + 0x0, 0);
            b3host::store<std::uint32_t>(entry(s) + 0x4, 0);
            b3host::store<std::uint32_t>(entry(s) + 0xC, 0);
        }
        ret(r, res);
    }
    static bool used(int s) { const PadService* p = instance(); return p && s >= 0 && s < static_cast<int>(kCount) && p->socks_[s].used; }
    static void on_get_state(const b3host::CallArgs& a, b3host::CallResult& r) {
        const int s = static_cast<int>(u32(a, 0));
        ret(r, used(s) ? instance()->get_state(s) : 0);
    }
    // int scePad2GetButtonProfile(int socket, unsigned char *dst): GetState first, then the newest side's profile
    static void on_profile(const b3host::CallArgs& a, b3host::CallResult& r) {
        PadService* p = instance();
        const int s = static_cast<int>(u32(a, 0));
        if (!used(s)) { ret(r, -1); return; }
        p->get_state(s);
        if (!linked(s) && !p->link(s)) { ret(r, -1); return; }
        platform::charge(kSyncDCache);   // GetSide2
        const Sock& k = p->socks_[s];
        if (k.side_data) {
            b3host::copy_to_guest(u32(a, 1), kProfileBytes, sizeof kProfileBytes);
            set_button_order(s);
        }
        ret(r, k.counter == 0 ? -1 : k.side_data ? static_cast<int>(sizeof kProfileBytes) : 0);
    }
    // int scePad2Read(int socket, unsigned char *dst): the newest side's report
    static void on_read(const b3host::CallArgs& a, b3host::CallResult& r) {
        PadService* p = instance();
        const int s = static_cast<int>(u32(a, 0));
        if (!used(s)) { ret(r, -1); return; }
        if (!linked(s) && !p->link(s)) { ret(r, -1); return; }
        platform::charge(kSyncDCache);   // GetSide
        const Sock& k = p->socks_[s];
        if (k.side_data) {
            b3host::copy_to_guest(u32(a, 1), k.report, 32);
            set_button_order(s);
        }
        ret(r, k.counter == 0 ? -1 : k.side_data ? 32 : 0);
    }

    void (*next_[5])(const b3host::CallArgs&, b3host::CallResult&) = {};   // (the rows below: never called)
    Sock socks_[kCount];
    std::uint32_t status_[kCount] = {};   // libdbc's status words for these ids (published as today)
};

}  // namespace b3native

#endif
