// Batch B (B2): direct input (tools/native/pad_service.h) under the retail input manager -- the ELF's own
// CGtInputManagerPS2Pad2::UpdatePort (0x214610) and libpad2's scePad2GetButtonInfo / scePad2SetButtonOrder run by
// tests/r5900_mini.h, libpad2's five socket calls answered by the service as native_play's hooks do. The ports' latches
// stand in for pad_vblank (platform_sif.h pad_latched / the latch listener); the charges are recorded and checked
// against the old path's call tree. Skips without the retail ELF (B3_RETAIL_ELF).
#include "b3host/call.h"
#include "mini_backend.h"
#include "test.h"

#include "../tools/native/pad_service.h"

#include <cstring>
#include <optional>
#include <string>
#include <vector>

using b3native::PadService;

// the platform's ports as the last "pad_vblank" latched them (the test's own model)
namespace {
struct Ports {
    bool plugged[2] = {true, false};
    unsigned char sample[2][32] = {};
    bool latched[2] = {false, false};
    unsigned char latched_report[2][32] = {};
    std::uint64_t serial = 0;
    void (*listener)() = nullptr;
    void vblank() {
        for (int p = 0; p < 2; ++p) { latched[p] = plugged[p]; std::memcpy(latched_report[p], sample[p], 32); }
        ++serial;
        if (listener) listener();
    }
} g_ports;
int (*g_direct)(int) = nullptr;
std::string g_charges;   // the charges since the last clear: "S" SyncDCache, "R" an RPC, "D"/"E" DIntr / EIntr, "c" "d" "n" "v" the rows
}  // namespace
namespace b3native::platform {
void charge(b3host::gaddr fn) {
    switch (fn) {
    case PadService::kSyncDCache: g_charges += 'S'; break;
    case PadService::kSifCallRpc: g_charges += 'R'; break;
    case PadService::kDbcCreate: g_charges += 'c'; break;
    case PadService::kDbcDelete: g_charges += 'd'; break;
    case PadService::kDbcDepNumber: g_charges += 'n'; break;
    case PadService::kDbcReceive: g_charges += 'v'; break;
    default: g_charges += '?'; break;
    }
}
}  // namespace b3native::platform
namespace b3native::platform::sif {
bool pad_latched(int port, unsigned char report[32], std::uint64_t* serial) {
    if (report) std::memcpy(report, g_ports.latched_report[port], 32);
    if (serial) *serial = g_ports.serial;
    return g_ports.latched[port];
}
bool pad_plugged_now(int port) { return g_ports.plugged[port]; }
void set_direct_pad_port(int (*port_of)(int)) { g_direct = port_of; }
void set_pad_latch_listener(void (*on_latch)()) { g_ports.listener = on_latch; }
}  // namespace b3native::platform::sif

namespace {

constexpr std::uint32_t kGp = 0x004E8670u;
constexpr std::uint32_t kSp = 0x01F00000u;
constexpr std::uint32_t kMgr = 0x00F00000u;      // CGtInputManagerPS2Pad2 (its sides at +0 / +0x100, 64-byte aligned)
constexpr std::uint32_t kUpdatePort = 0x00214610u, kGetButtonInfo = 0x00215B50u;
constexpr std::uint32_t kScratch = 0x00F10000u;

struct Rig {
    mini::R5900 cpu;
    mini::MiniBackend be{cpu, kSp};
    std::optional<b3host::BackendScope> scope;
    PadService svc;
    bool ok = false;
    Rig() {
#ifdef B3_RETAIL_ELF
        ok = cpu.load_elf(B3_RETAIL_ELF);
#endif
        if (!ok) return;   // (no retail ELF: the mini has no RAM; every case skips)
        cpu.set_gpr64(28, kGp);
        scope.emplace(be);
        g_ports = Ports{};
        for (int p = 0; p < 2; ++p) std::memcpy(g_ports.sample[p], b3native_neutral(), 32);
        svc.bind();
        cpu.hooks[PadService::kDIntr] = [](mini::R5900& m) { g_charges += 'D'; m.set_gpr64(2, 0); };
        cpu.hooks[PadService::kEIntr] = [](mini::R5900& m) { g_charges += 'E'; m.set_gpr64(2, 0); };
        for (const std::uint32_t fn : {PadService::kCreate, PadService::kDelete, PadService::kGetState, PadService::kProfile, PadService::kRead})
            cpu.hooks[fn] = [fn](mini::R5900& m) {
                b3host::CallArgs a;
                for (unsigned i = 0; i < 8; ++i) a.gpr[i] = m.gpr128(4 + i);
                a.n_gpr = 8;
                a.sp = static_cast<std::uint32_t>(m.gpr_lo(29));
                b3host::CallResult r;
                PadService::answer(fn, a, r);
                m.set_gpr128(2, r.v0);
            };
        for (std::uint32_t k = 0; k < 0x300; k += 4) cpu.poke32(kMgr + k, 0);
        cpu.poke32(kMgr + 0x258, 0xFFFFFFFFu);   // no sockets yet (Construct leaves -1)
        cpu.poke32(kMgr + 0x25C, 0xFFFFFFFFu);
        for (std::uint32_t s = 0; s < PadService::kCount; ++s) cpu.poke32(PadService::kSockets + s * PadService::kSocketSize, 0);
    }
    static const unsigned char* b3native_neutral() {
        static const unsigned char n[32] = {0xFF, 0xFF, 0x80, 0x7F, 0x80, 0x7F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                            0, 0, 0x80, 0x80, 0x80, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        return n;
    }
    std::uint32_t call(std::uint32_t entry, std::initializer_list<std::uint32_t> args) {
        unsigned i = 4;
        for (std::uint32_t a : args) cpu.set_gpr64(i++, static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int32_t>(a))));
        cpu.set_gpr64(29, kSp);
        cpu.run_nested(entry);
        return static_cast<std::uint32_t>(cpu.gpr_lo(2));
    }
    void update() { call(kUpdatePort, {kMgr, 0}); call(kUpdatePort, {kMgr, 1}); }   // one game update, both ports
    std::string port_update(int p) { g_charges.clear(); call(kUpdatePort, {kMgr, static_cast<std::uint32_t>(p)}); return g_charges; }
    int socket(int p) { return static_cast<int>(cpu.peek32(kMgr + 0x258 + 4 * p)); }
    std::uint32_t kind(int p) { return cpu.peek32(kMgr + 0x210 + 4 * p); }
    std::vector<unsigned char> slot(int p) { return {cpu.ram().data() + kMgr + 0x218 + 32 * p, cpu.ram().data() + kMgr + 0x218 + 32 * p + 32}; }
};

}  // namespace

TEST(pad_service_boot_and_reads) {
    Rig r;
    if (!r.ok) { t::skip("no retail ELF (B3_RETAIL_ELF)"); return; }
    // sockets made (libdbc's create: an RPC): port 1 id 0, port 2 id 1
    CHECK(r.port_update(0) == "Rc" && r.port_update(1) == "Rc");
    CHECK(r.socket(0) == 0 && r.socket(1) == 1);
    // before any report: port 1 links (status "connected" since its creation: the read, an RPC) and reads state 1 from
    // the device (no side yet: ReceiveData); its profile has no side yet (-1: kind stays 0). Port 2: the link fails.
    CHECK(r.port_update(0) == "SDERnSRv" "SRvS");
    CHECK(r.socket(0) == 0 && r.kind(0) == 0);
    CHECK(r.port_update(1) == "SDEn" "Rd" && r.socket(1) == -1);
    g_ports.vblank();
    // a side written: GetState from it (two SyncDCache), then the profile (its GetState: no newer side, ReceiveData)
    CHECK(r.port_update(0) == "SS" "SRvS" && r.kind(0) == 4);
    CHECK(r.port_update(1) == "Rc" && r.socket(1) == 1);
    const std::vector<unsigned char> neutral(Rig::b3native_neutral(), Rig::b3native_neutral() + 32);
    g_ports.vblank();
    CHECK(r.port_update(0) == "SS" "S");          // GetState from the new side, then Read (GetSide)
    CHECK(r.slot(0) == neutral);
    r.port_update(1);
    unsigned char rep[32];
    std::memcpy(rep, Rig::b3native_neutral(), 32);
    rep[1] = 0xBF;                                 // Cross down (active low)
    rep[12] = 0xFF;                                // its pressure
    std::memcpy(g_ports.sample[0], rep, 32);
    CHECK(r.port_update(0) == "SRv" "S");         // no latch since: no newer side (ReceiveData); the read the side's
    CHECK(r.slot(0) == neutral);
    g_ports.vblank();
    r.update();                                   // latched: read on this update
    CHECK(r.slot(0) == std::vector<unsigned char>(rep, rep + 32));
    // libpad2's descriptors as its own SetButtonOrder makes them: Cross through the retail GetButtonInfo
    std::memcpy(r.cpu.ram().data() + kScratch, rep, 32);
    int down = 0, pressure = -1;
    for (std::uint32_t ch = 0; ch < 40; ++ch) {
        const int v = static_cast<int>(r.call(kGetButtonInfo, {0, kScratch, ch}));
        if (ch < 16 && v == 1) ++down;
        if (ch >= 16 && ch < 32 && v == 0xFF) pressure = static_cast<int>(ch);
    }
    CHECK(down == 1 && pressure >= 16);
    // rumble: the socket names its port
    CHECK(g_direct && g_direct(r.socket(0)) == 0 && g_direct(9) < 0);
    CHECK(r.socket(1) < 0 || g_direct(r.socket(1)) == 1);
}

TEST(pad_service_hot_plug) {
    Rig r;
    if (!r.ok) { t::skip("no retail ELF (B3_RETAIL_ELF)"); return; }
    r.update();
    g_ports.vblank();
    r.update();
    r.update();
    CHECK(r.socket(0) == 0 && r.kind(0) == 4);
    // pulled: at the first update after the latch, state 0 -> deleted; the empty ports' sockets churn
    g_ports.plugged[0] = false;
    g_ports.vblank();
    r.update();
    CHECK(r.socket(0) == -1 && r.kind(0) == 0);
    r.update();                                   // both made again: the lowest free ids
    CHECK(r.socket(0) >= 0 && r.socket(1) >= 0 && r.socket(0) != r.socket(1));
    // put back: stable at the first update after a latch (made before it), its profile, then reads
    g_ports.plugged[0] = true;
    g_ports.vblank();
    r.update();
    CHECK(r.socket(0) >= 0 && r.kind(0) == 4);
    const int s = r.socket(0);
    unsigned char rep[32];
    std::memcpy(rep, Rig::b3native_neutral(), 32);
    rep[0] = 0xF7;                                 // Start down
    std::memcpy(g_ports.sample[0], rep, 32);
    g_ports.vblank();
    r.update();
    CHECK(r.socket(0) == s && r.slot(0) == std::vector<unsigned char>(rep, rep + 32));
    CHECK(g_direct && g_direct(s) == 0);
}

TEST_MAIN("test_pad_service: batch B (B2) -- direct input under the retail input manager")
