// lobbyfix: the game's lobby client with its lobby closed (src/native/platform_netmsg.cpp): +0x104 clear, none of its 20
// functions sent; what each tells its caller through the request flags GetLobbyStatus 0x33BC20 reads (+0x110 busy,
// +0x111 done, +0x112 failed, +0x114 the error): a request retail fails as one it cannot send (failed, JoinLobby's own
// failure; JoinLobby / PrepareRanking return 1), a leave done, the ROOM's two parameter updates not busy, the rest not
// told. The
// lobby left busy by a request the teardown cut short: before, every caller polling it waited for ever.
#include "test.h"

#include "b3host/call.h"
#include "platform.h"

#include <string>
#include <vector>

using b3host::gaddr;

// the generated functions the open lobby's path calls (never reached with it closed)
int b3gen_0022EC60(b3host::gp<void>, b3host::gp<void>, b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_0022EC60"); }
void b3gen_0022FEF0(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_0022FEF0"); }
void b3gen_0022FF90(b3host::gp<void>, b3host::gp<void>, int) { b3host::fatal("the closed lobby ran b3gen_0022FF90"); }
void b3gen_002319D0(b3host::gp<void>, int, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_002319D0"); }
void b3gen_00231AD0(b3host::gp<void>, int, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00231AD0"); }
int b3gen_00230EE0(b3host::gp<void>, int, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00230EE0"); }
void b3gen_00231920(bool, b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00231920"); }
void b3gen_00231A20(bool, b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00231A20"); }
void b3gen_00240E20(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00240E20"); }
int b3gen_00235BB0(b3host::gp<void>, int, float, float) { b3host::fatal("the closed lobby ran b3gen_00235BB0"); }
void b3gen_00335DE0(b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00335DE0"); }
int b3gen_00336EA0(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00336EA0"); }
void b3gen_00337870(b3host::gp<void>, b3host::gp<void>, int) { b3host::fatal("the closed lobby ran b3gen_00337870"); }
void b3gen_00337D60(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00337D60"); }
void b3gen_00337F90(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00337F90"); }
int b3gen_00338260(b3host::gp<void>, int, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00338260"); }
void b3gen_00338C70(b3host::gp<void>, b3host::gp<void>, int) { b3host::fatal("the closed lobby ran b3gen_00338C70"); }
void b3gen_00338D60(b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00338D60"); }
void b3gen_00338E20(b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00338E20"); }
void b3gen_00339C50(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00339C50"); }
void b3gen_00339F50(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_00339F50"); }
void b3gen_0033A210(b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_0033A210"); }
void b3gen_0033A250(b3host::gp<void>, b3host::gp<void>, int) { b3host::fatal("the closed lobby ran b3gen_0033A250"); }
void b3gen_0033A360(b3host::gp<void>, b3host::gp<void>, b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_0033A360"); }
void b3gen_0033A7C0(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_0033A7C0"); }
void b3gen_0033A850(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_0033A850"); }
void b3gen_0033A8F0(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_0033A8F0"); }
void b3gen_0033AAB0(b3host::gp<void>, b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_0033AAB0"); }
void b3gen_0033AD10(b3host::gp<void>, b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_0033AD10"); }
int b3gen_0033B5B0(b3host::gp<void>) { b3host::fatal("the closed lobby ran b3gen_0033B5B0"); }
namespace b3native::platform {
std::uint64_t vblank_count() { return 0; }
void logical_wait_for_event() {}
}  // namespace b3native::platform

namespace {

class RamBackend final : public b3host::Backend {
public:
    std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(32u << 20);
    b3host::Windows windows() override { return {ram.data(), static_cast<std::uint32_t>(ram.size()), nullptr, false}; }
    void read_slow(gaddr a, void*, std::uint32_t) override { b3host::fatal("slow read " + std::to_string(a)); }
    void write_slow(gaddr a, const void*, std::uint32_t) override { b3host::fatal("slow write " + std::to_string(a)); }
    void record_store(gaddr, std::uint32_t) override {}
    gaddr stack_pointer() override { return sp_; }
    void set_stack_pointer(gaddr sp) override { sp_ = sp; }
    void call(gaddr f, const b3host::CallArgs&, b3host::CallResult&) override { b3host::fatal("the closed lobby called " + std::to_string(f)); }
    gaddr sp_ = 0x01F00000u;
};

constexpr gaddr kLobby = 0x01E3CD44u;
enum Told { kFailed, kDone, kNotBusy, kNotTold };
struct Row {
    const char* name;
    void (*fn)(const b3host::CallArgs&, b3host::CallResult&);
    Told told;
    int returns;   // -1: no value
    int self_arg;
};
// GetLobbyStatus 0x33BC20 as the game reads the flags (+0x10C clear here)
int lobby_status() {
    if (b3host::load<std::uint8_t>(kLobby + 0x111)) return 2;
    if (b3host::load<std::uint8_t>(kLobby + 0x112)) return 1;
    return b3host::load<std::uint8_t>(kLobby + 0x110) ? 0 : 2;
}

}  // namespace

TEST(closed_lobby_requests_tell_their_callers) {
    namespace p = b3native::platform;
    const Row rows[] = {
        {"LeaveGameImmediately", p::online_lobby_LeaveGameImmediately, kDone, -1, 0},
        {"PrepareRanking", p::online_lobby_PrepareRanking, kFailed, 1, 0},
        {"JoinLobby", p::online_lobby_JoinLobby, kFailed, 1, 0},
        {"ConnectToServer", p::online_lobby_ConnectToServer, kFailed, -1, 0},
        {"LogInToServer", p::online_lobby_LogInToServer, kFailed, -1, 0},
        {"CreateGame", p::online_lobby_CreateGame, kFailed, -1, 0},
        {"JoinGame", p::online_lobby_JoinGame, kFailed, -1, 0},
        {"DeletePersona", p::online_lobby_DeletePersona, kFailed, -1, 0},
        {"CreatePersona", p::online_lobby_CreatePersona, kFailed, -1, 0},
        {"SelectPersona", p::online_lobby_SelectPersona, kFailed, -1, 0},
        {"RegisterAccount", p::online_lobby_RegisterAccount, kFailed, -1, 0},
        {"UpdatePlayerParams", p::online_lobby_UpdatePlayerParams, kNotBusy, -1, 0},
        {"UpdateGameParams", p::online_lobby_UpdateGameParams, kNotBusy, -1, 0},
        {"KickPlayer", p::online_lobby_KickPlayer, kNotTold, -1, 0},
        {"BroadcastLaunch", p::online_lobby_BroadcastLaunch, kNotTold, -1, 0},
        {"LaunchComplete", p::online_lobby_LaunchComplete, kNotTold, -1, 0},
        {"BroadcastArbitaryMessage", p::online_lobby_BroadcastArbitaryMessage, kNotTold, -1, 0},
        {"DisconnectFromServer", p::online_lobby_DisconnectFromServer, kNotTold, -1, 0},
        {"PersonaLoggedInCallback", p::online_lobby_PersonaLoggedInCallback, kNotTold, -1, 2},
        {"CheckGameAttribsHaveArrived", p::online_lobby_CheckGameAttribsHaveArrived, kNotTold, 0, 0},
    };
    for (const Row& row : rows) {
        RamBackend be;
        b3host::bind(&be);
        b3host::store<std::uint8_t>(kLobby + 0x110, 1);   // busy: a request the teardown cut short (+0x104 clear)
        b3host::CallArgs a{};
        a.gpr[row.self_arg].w[0] = kLobby;
        b3host::CallResult r{};
        r.v0.w[0] = 0xBADu;
        row.fn(a, r);
        const int status = lobby_status();
        bool ok = false;
        switch (row.told) {
        case kFailed:
            ok = status == 1 && static_cast<std::int32_t>(b3host::load<std::uint32_t>(kLobby + 0x114)) == -1 &&
                 b3host::load<std::uint8_t>(kLobby + 0x110) == 0;
            break;
        case kDone: ok = status == 2 && b3host::load<std::uint8_t>(kLobby + 0x110) == 0; break;
        case kNotBusy:   // (busy cleared, the rest as it was: idle, 2, no failure)
            ok = status == 2 && b3host::load<std::uint8_t>(kLobby + 0x111) == 0 && b3host::load<std::uint8_t>(kLobby + 0x112) == 0;
            break;
        case kNotTold: ok = status == 0; break;   // (as before: the flags untouched)
        }
        if (row.returns >= 0) ok = ok && static_cast<int>(r.v0.w[0]) == row.returns;
        if (!ok) std::printf("  %s: status %d, +0x114 %d, returned %d\n", row.name, status,
                             static_cast<int>(b3host::load<std::uint32_t>(kLobby + 0x114)), static_cast<int>(r.v0.w[0]));
        CHECK(ok);
        b3host::bind(nullptr);
    }
}

TEST_MAIN("lobbyfix: the game's lobby client with its lobby closed (platform_netmsg.cpp)")
