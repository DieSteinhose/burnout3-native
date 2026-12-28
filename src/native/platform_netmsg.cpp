// The game's own messages from another player, checked before its receive path reads them (hardening, online;
// platform.h B3NATIVE_FIRST). A file of its own: its rows call the generated functions at the same addresses (as
// platform_distortion.cpp's Update does), which only native_play links.
#include "platform.h"
#include "game_msg_guard.h"

#include "b3host/call.h"
#include "b3host/native_backend.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// the generated CGtPS2LibNet::ReceiveFrom, the acknowledgement and the player receive (gen/native/units)
int b3gen_0022EC60(b3host::gp<void> self, b3host::gp<void> a0, b3host::gp<void> a1, b3host::gp<void> a2);
void b3gen_0022FEF0(b3host::gp<void> a0, b3host::gp<void> a1);
void b3gen_0022FF90(b3host::gp<void> a0, b3host::gp<void> a1, int a2);
// (the NAT table's callbacks and the player's message types: the rows below look first, then call them)
void b3gen_002319D0(b3host::gp<void> a0, int a1, b3host::gp<void> a2);
void b3gen_00231AD0(b3host::gp<void> a0, int a1, b3host::gp<void> a2);
int b3gen_00230EE0(b3host::gp<void> a0, int a1, b3host::gp<void> a2);
void b3gen_00231920(bool a0, b3host::gp<void> a1, b3host::gp<void> a2);
void b3gen_00231A20(bool a0, b3host::gp<void> a1, b3host::gp<void> a2);
void b3gen_00240E20(b3host::gp<void> a0, b3host::gp<void> a1);
int b3gen_00235BB0(b3host::gp<void> a0, int a1, float a2, float a3);
void b3gen_00335DE0(b3host::gp<void>);
int b3gen_00336EA0(b3host::gp<void>, b3host::gp<void>);
void b3gen_00337870(b3host::gp<void>, b3host::gp<void>, int);
void b3gen_00337D60(b3host::gp<void>, b3host::gp<void>);
void b3gen_00337F90(b3host::gp<void>, b3host::gp<void>);
int b3gen_00338260(b3host::gp<void>, int, b3host::gp<void>);
void b3gen_00338C70(b3host::gp<void>, b3host::gp<void>, int);
void b3gen_00338D60(b3host::gp<void>);
void b3gen_00338E20(b3host::gp<void>);
void b3gen_00339C50(b3host::gp<void>, b3host::gp<void>);
void b3gen_00339F50(b3host::gp<void>, b3host::gp<void>);
void b3gen_0033A210(b3host::gp<void>);
void b3gen_0033A250(b3host::gp<void>, b3host::gp<void>, int);
void b3gen_0033A360(b3host::gp<void>, b3host::gp<void>, b3host::gp<void>, b3host::gp<void>);
void b3gen_0033A7C0(b3host::gp<void>, b3host::gp<void>);
void b3gen_0033A850(b3host::gp<void>, b3host::gp<void>);
void b3gen_0033A8F0(b3host::gp<void>, b3host::gp<void>);
void b3gen_0033AAB0(b3host::gp<void>, b3host::gp<void>, b3host::gp<void>);
void b3gen_0033AD10(b3host::gp<void>, b3host::gp<void>);
int b3gen_0033B5B0(b3host::gp<void>);

namespace b3native::platform {
namespace {
using b3host::CallArgs;
using b3host::CallResult;
using b3host::gaddr;
inline std::uint32_t u32(const CallArgs& a, unsigned i) { return a.gpr[i].w[0]; }
inline void ret(CallResult& r, std::int32_t v) {
    r = CallResult{};
    r.v0 = b3host::detail::gpr64(b3host::detail::sext32(static_cast<std::uint32_t>(v)));
}
inline std::uint32_t ld(gaddr p) { return b3host::load<std::uint32_t>(p); }
}  // namespace

// CGtPS2LibNet's player receive (func_0022FF90) hands a message of a registered type (the player's table at +0x26C: type,
// size, receive buffer, arrived and delivered callbacks, their argument; 0x18 bytes a row, func_0022FE10) to the arrived
// callback when its reliable bit is set, else copies it whole into the type's receive buffer [C func_0022FF90]: the length,
// the bit and the counts inside are the sender's, unchecked. The rows below check them (game_msg_guard.h) and leave the
// generated code to do the rest as retail does: a message refused is not taken (an unreliable type's buffer keeps the last
// good one). An acknowledgement runs the delivered callbacks of the player its +8 names [C func_00235F80 -> func_0022FEF0]:
// it is taken only from that player's own address (the address the receive ring gave with it, ReceiveFrom below).
namespace {
constexpr gaddr kMsgTypes = 0x26C, kMsgTypeRow = 0x18, kMsgTypeCount = 0x4AC;
constexpr int kMsgTypesMax = (0x4AC - 0x26C) / 0x18;   // the table's rows
constexpr std::uint32_t kGameMsgBufferMax = 0x400;       // a receive buffer kept to restore (the largest type's, 19: 1024)
struct RxLast { gaddr msg = 0; std::int32_t ip = 0; };
RxLast g_rx_last;                                        // (the last message the receive ring gave, and from where)
unsigned g_msg_refused = 0;
void msg_refused(int type, std::size_t len, const char* why) {
    ++g_msg_refused;
    if (g_msg_refused <= 20 || g_msg_refused % 1000 == 0)
        std::fprintf(stderr, "[online-host] %llu a game message refused (type %d, %zu bytes): %s (%u so far)\n",
                     static_cast<unsigned long long>(vblank_count()), type, len, why, g_msg_refused);
}
}  // namespace

// int CGtPS2LibNet::ReceiveFrom(void** msg, int* ip, int* port): as generated; the message and its address kept
void online_net_receive_from(const CallArgs& a, CallResult& r) {
    const gaddr self = u32(a, 0), pmsg = u32(a, 1), pip = u32(a, 2), pport = u32(a, 3);
    const int n = b3gen_0022EC60(b3host::gp<void>::from_raw(self), b3host::gp<void>::from_raw(pmsg), b3host::gp<void>::from_raw(pip),
                                 b3host::gp<void>::from_raw(pport));
    g_rx_last = n > 0 && pmsg && pip ? RxLast{ld(pmsg), static_cast<std::int32_t>(ld(pip))} : RxLast{};
    ret(r, n);
}

// void func_0022FEF0(player, msg): an acknowledgement for the player its +8 named -- from that player's address only
void online_net_ack(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    const gaddr player = u32(a, 0), msg = u32(a, 1);
    static bool said = false;
    if (!said && msg && msg == g_rx_last.msg) { said = true; std::fprintf(stderr, "[online-host] %llu the game's acknowledgements: checked against their sender\n", static_cast<unsigned long long>(vblank_count())); }
    if (msg && msg == g_rx_last.msg && static_cast<std::int32_t>(ld(player + 0x24)) != g_rx_last.ip) {
        msg_refused(static_cast<std::int8_t>(b3host::load<std::uint8_t>(msg + 3)), 0, "an acknowledgement for another player than its sender");
        return;
    }
    b3gen_0022FEF0(b3host::gp<void>::from_raw(player), b3host::gp<void>::from_raw(msg));
}

// void func_0022FF90(player, msg, len): a message for the player, by its type
void online_net_player_receive(const CallArgs& a, CallResult& r) {
    namespace on = b3native::online;
    r = CallResult{};
    const gaddr self = u32(a, 0), msg = u32(a, 1);
    const std::int32_t len = static_cast<std::int32_t>(u32(a, 2));
    const int type = static_cast<std::int8_t>(b3host::load<std::uint8_t>(msg + 3));
    const int n = std::min<int>(static_cast<std::int32_t>(ld(self + kMsgTypeCount)), kMsgTypesMax);
    gaddr row = 0;
    for (int i = 0; i < n && !row; ++i)
        if (static_cast<std::int32_t>(ld(self + kMsgTypes + static_cast<gaddr>(i) * kMsgTypeRow)) == type) row = self + kMsgTypes + static_cast<gaddr>(i) * kMsgTypeRow;
    if (!row) return;   // (retail: a type not registered is not taken)
    static bool said = false;   // (once: the checks are in the path -- the checks' logs read it)
    if (!said) { said = true; std::fprintf(stderr, "[online-host] %llu the game's messages from players: checked (the first: type %d, %d bytes)\n", static_cast<unsigned long long>(vblank_count()), type, len); }
    const on::GameMsgType t{type, ld(row + 4), ld(row + 8) != 0, ld(row + 0xC) != 0};
    const bool reliable = (b3host::load<std::uint8_t>(msg + 2) & 1) != 0;
    const on::GameMsgVerdict v = on::game_msg_check(t, len < 0 ? 0 : static_cast<std::size_t>(len), reliable);
    if (v != on::GameMsgVerdict::Ok) { msg_refused(type, static_cast<std::size_t>(std::max(len, 0)), on::game_msg_verdict_text(v)); return; }
    // an unreliable message is copied into its buffer, decrypted: its contents checked there, the last good one put back
    // when they do not hold
    const gaddr buf = reliable ? 0 : ld(row + 8);
    const std::uint32_t keep = std::min<std::uint32_t>(t.size, kGameMsgBufferMax);
    std::uint8_t before[kGameMsgBufferMax];
    if (buf && (type == 8 || type == 2)) b3host::copy_from_guest(before, buf, keep);
    b3gen_0022FF90(b3host::gp<void>::from_raw(self), b3host::gp<void>::from_raw(msg), len);
    if (!buf || (type != 8 && type != 2)) return;
    std::uint8_t got[0x40] = {};
    b3host::copy_from_guest(got, buf, std::min<std::uint32_t>(sizeof got, keep));
    if (on::game_msg_body_ok(type, got, static_cast<std::size_t>(len)) != on::GameMsgVerdict::Ok) {
        for (std::uint32_t i = 0; i < keep; ++i) b3host::store<std::uint8_t>(buf + i, before[i]);
        msg_refused(type, static_cast<std::size_t>(len), on::game_msg_verdict_text(on::GameMsgVerdict::BadContents));
        return;
    }
    // (a contact with a car this copy does not have: online_race.h's row on func_0023B000, where the record is read)
}


// ---- the NAT table's callbacks (review of the audit, 2026-12-22): each looks its entry up by the sender's player id in
// an 8-entry table (0x90 bytes a row, the id at +0x14) and writes through it, or reads it, unchecked when there is none
// [C func_002319D0, func_00231AD0, func_00230EE0, func_00231920, func_00231A20]: an entry that is not there now does
// nothing (a sender this copy never had in its table, or gone) -- the generated code runs only when it is
namespace {
bool nat_has(gaddr table, std::int32_t key) {
    if (!table) return false;
    for (gaddr i = 0; i < 8; ++i)
        if (static_cast<std::int32_t>(ld(table + i * 0x90u + 0x14u)) == key) return true;
    return false;
}
void nat_missing(const char* what) {
    static unsigned n = 0;
    if (n++ < 10) std::fprintf(stderr, "[online-host] %llu NAT: %s for a player not in the table: nothing done\n", static_cast<unsigned long long>(vblank_count()), what);
}
}  // namespace
// void func_002319D0(self, int, table) / func_00231AD0: an arrived NAT message's flag on the sender's entry (self +4: its id)
void online_nat_arrived_a(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (!nat_has(u32(a, 2), static_cast<std::int32_t>(ld(u32(a, 0) + 4)))) { nat_missing("a NAT message"); return; }
    b3gen_002319D0(b3host::gp<void>::from_raw(u32(a, 0)), static_cast<std::int32_t>(u32(a, 1)), b3host::gp<void>::from_raw(u32(a, 2)));
}
void online_nat_arrived_b(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (!nat_has(u32(a, 2), static_cast<std::int32_t>(ld(u32(a, 0) + 4)))) { nat_missing("a NAT message"); return; }
    b3gen_00231AD0(b3host::gp<void>::from_raw(u32(a, 0)), static_cast<std::int32_t>(u32(a, 1)), b3host::gp<void>::from_raw(u32(a, 2)));
}
// int func_00230EE0(table, key, unused): the entry's state (0 when there is no entry: not ready)
void online_nat_state(const CallArgs& a, CallResult& r) {
    if (!nat_has(u32(a, 0), static_cast<std::int32_t>(u32(a, 1)))) { nat_missing("a state asked"); ret(r, 0); return; }
    ret(r, b3gen_00230EE0(b3host::gp<void>::from_raw(u32(a, 0)), static_cast<std::int32_t>(u32(a, 1)), b3host::gp<void>::from_raw(u32(a, 2))));
}
// void func_00231920(bool, msg, table) / func_00231A20: a NAT message delivered (the entry by the message's +8)
void online_nat_delivered_a(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (!u32(a, 1) || !nat_has(u32(a, 2), static_cast<std::int32_t>(ld(u32(a, 1) + 8)))) { nat_missing("a delivery"); return; }
    b3gen_00231920((u32(a, 0) & 0xFF) != 0, b3host::gp<void>::from_raw(u32(a, 1)), b3host::gp<void>::from_raw(u32(a, 2)));
}
void online_nat_delivered_b(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (!u32(a, 1) || !nat_has(u32(a, 2), static_cast<std::int32_t>(ld(u32(a, 1) + 8)))) { nat_missing("a delivery"); return; }
    b3gen_00231A20((u32(a, 0) & 0xFF) != 0, b3host::gp<void>::from_raw(u32(a, 1)), b3host::gp<void>::from_raw(u32(a, 2)));
}
// void func_00240E20(names, player): a player's own message types registered -- none for no player (the null-pointer
// triage, item 10: a host this copy dropped or never had, announced by another player; as func_00240DD0 already does)
void online_register_player_types(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (!u32(a, 1)) {
        static unsigned n = 0;
        if (n++ < 10) std::fprintf(stderr, "[online-host] %llu a host's message types: no such player here (not registered)\n", static_cast<unsigned long long>(vblank_count()));
        return;
    }
    b3gen_00240E20(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)));
}


// ---- CGtPS2LibNet's network thread (func_0022F800, the entry D_0022F890 starts): while its socket's state is 2, 3, 5 or
// 6 it serves the socket (func_0022E110) again at once, and while that socket's +0x14 is 3 it loops with no call at all
// [C func_0022F800: `if (s->field_14 == 3) continue;`] -- on the PS2 a spin the other threads preempt; here a poll with no
// wait, which the logical schedule's spin guard caught as ONLINE turned on (onlinehub). The same loop, with the game's own
// wait (CGtThreadMgr::SleepThreadTillVBlank) where it spun, and after each serve the clock to the next event (a known
// poll wait, logical_wait_for_event): on the PS2 the other threads preempted it there.
void online_net_thread(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    constexpr gaddr kSleepTillVBlank = 0x00237120u, kServe = 0x0022E110u;
    const gaddr s = ld(u32(a, 0)) & 0x01FFFFFFu;
    std::fprintf(stderr, "[online-host] %llu the network thread: its loop waits for the next event where it spun\n", static_cast<unsigned long long>(vblank_count()));
    for (;;) {
        const std::int32_t st = static_cast<std::int32_t>(ld(s + 0x48));
        if (st == 2 || st == 3 || st == 5 || st == 6) {
            if (static_cast<std::int32_t>(ld(s + 0x14)) == 3) { b3host::call_guest<void>(kSleepTillVBlank); continue; }
            b3host::call_guest<void>(kServe, s);
            logical_wait_for_event();   // (served: the other threads run before it serves again, as the PS2's preemption had it)
            continue;
        }
        b3host::call_guest<void>(kSleepTillVBlank);
    }
}

// int func_00235BB0(manager, id, t, dt): a player's NAT progress, written into that player -- found by its id among the
// manager's players, none for this copy's own id (+0x78). Retail writes through it unchecked once the NAT state answers
// for that id: a host's record that listed this copy's own id as another player's registered a second player with it
// (the null-pointer group 6). Such an id: no progress (0, as "still going"), nothing written; the record's guard
// (online_lobby.cpp clear_clashing_rows) keeps it from coming at all, this is the second line
void online_nat_progress(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    const gaddr self = u32(a, 0);
    const std::int32_t id = static_cast<std::int32_t>(u32(a, 1));
    bool found = false;
    if (self && id != static_cast<std::int32_t>(ld(self + 0x78))) {
        const std::int32_t n = std::min<std::int32_t>(static_cast<std::int32_t>(ld(self + 0x28)), 64);
        for (std::int32_t i = 0; i < n && !found; ++i) {
            const gaddr pl = ld(self + 8 + static_cast<gaddr>(i) * 4);
            found = pl && static_cast<std::int32_t>(ld(pl + 8)) == id;
        }
    }
    if (!found) {
        static unsigned said = 0;
        if (said++ < 5) std::fprintf(stderr, "[online-host] %llu a player's NAT progress: id %d is no other player here (nothing written)\n", static_cast<unsigned long long>(vblank_count()), id);
        ret(r, 0);
        return;
    }
    float t, dt;
    std::memcpy(&t, &a.fpr[0], 4);
    std::memcpy(&dt, &a.fpr[1], 4);
    ret(r, b3gen_00235BB0(b3host::gp<void>::from_raw(self), id, t, dt));
}


// The game's lobby client [C CGtLobbyPS2DirtySock, 0x01E3CD44] keeps its LobbyApi handle at +0x104; its teardown
// (0x33BE00) destroys it and clears the field. Every one of these hands the handle straight to a LobbyApi call, which
// reads through it: one called after the teardown (a leave racing our own-lobby switch, a callback late) read through
// address 0. While the handle is clear none of them is sent, one log line each.
//
// What the request's caller is then told (lobbyfix). The game polls a request through GetLobbyStatus (0x33BC20: busy
// +0x110 -> 0, done +0x111 -> 2 once, failed +0x112 -> 1, idle -> 2) and GetLastError (0x338E80: +0x114). Retail's
// requests set busy first (+0x110 1, +0x111 / +0x112 / +0x114 cleared); the teardown leaves the flags as they were, so a
// request it cut short stays busy for ever, and an idle lobby answers done for a request that never went:
//  - failed, as retail fails a request it cannot send (JoinLobby's own failure: +0x112 1, +0x110 0, +0x114 the error,
//    1 returned): JoinLobby and PrepareRanking (1), ConnectToServer, LogInToServer, the personas, RegisterAccount,
//    CreateGame, JoinGame. Their pages take 1 as a failed request [C LOBBY SELECT 0x382FC0: ShowError, the game's own
//    answer to a refused join; the sign-in pages under ONLINE's quick sign-in: their box not shown, online_ui's
//    "sign-in refused"; GAME CREATE / JOIN: online_ui's own message from GetErrorString]; error -1, the network's
//    general one (GetErrorString 0x26CFC0: string 0x6D, as for 0), which the box guard says as the connection lost and
//    takes to the hub -- true here: the lobby is gone. (JoinLobby's own refused-room code, -23, is string 1117, the
//    guard's "game gone": menus asks it as the host left, make your own?, in a popup that closes with LOBBY SELECT; the
//    guard's "can't join" strings are OKs answered in place, no hub);
//  - done: LeaveGameImmediately -- a leave with no lobby has nothing left to do, and its waiters take only done (the
//    room's leave, mode 10 of 0x316E80, returns on 1 and would wait for ever; 0x315560 goes on at 2);
//  - not busy, nothing else: UpdatePlayerParams, UpdateGameParams -- the ROOM's own requests (0x316E80, 0x315560,
//    0x314E50), which set busy first in retail: a busy left by the teardown cleared, so the status reads idle / done (2),
//    no failure: the ROOM's status switch takes 1 to HandleError, the game's error box over our ROOM / hub, and the
//    lobby is only closed there while we take the room away (our own-lobby switch, a leave);
//  - nothing (quiet): KickPlayer, BroadcastLaunch, LaunchComplete, BroadcastArbitaryMessage (the ROOM's others: retail
//    sets no flag for them); DisconnectFromServer (retail sets no flag);
//    PersonaLoggedInCallback (a callback: it is the one that would set them); CheckGameAttribsHaveArrived (0: not yet).
//    Its 600 calls are counted in it (+0x128; the 601st disconnects through the handle and returns 0), so none are
//    counted here -- but its one caller, the lobby's Update 0x33B1B0, runs only with the handle set (its body under
//    +0x104 != 0): the game never calls it closed, the guard is for a caller of ours.
namespace {
bool lobby_closed(gaddr self, const char* what) {
    if (!self || ld(self + 0x104) != 0) return false;
    static std::vector<std::string> said;
    if (std::find(said.begin(), said.end(), what) == said.end()) {
        said.emplace_back(what);
        std::fprintf(stderr, "[online-host] %llu the game's lobby client: %s with its lobby closed (not done)\n", static_cast<unsigned long long>(vblank_count()), what);
    }
    return true;
}
constexpr std::int32_t kClosedLobbyError = -1;   // (above: the network's general error)
void lobby_failed(gaddr self, std::int32_t error = kClosedLobbyError) {   // a request with no lobby: failed, as retail fails one it cannot send
    b3host::store<std::uint8_t>(self + 0x110, 0);
    b3host::store<std::uint8_t>(self + 0x111, 0);
    b3host::store<std::uint8_t>(self + 0x112, 1);
    b3host::store<std::int32_t>(self + 0x114, error);
}
void lobby_not_busy(gaddr self) {   // the ROOM's own requests with no lobby: not busy, nothing else (above)
    b3host::store<std::uint8_t>(self + 0x110, 0);
}
void lobby_done(gaddr self) {   // a leave with no lobby: done
    b3host::store<std::uint8_t>(self + 0x110, 0);
    b3host::store<std::uint8_t>(self + 0x112, 0);
    b3host::store<std::int32_t>(self + 0x114, 0);
    b3host::store<std::uint8_t>(self + 0x111, 1);
}
}  // namespace

void online_lobby_LeaveGameImmediately(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "LeaveGameImmediately")) { lobby_done(u32(a, 0)); return; }
    b3gen_00335DE0(b3host::gp<void>::from_raw(u32(a, 0)));
}
void online_lobby_PrepareRanking(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "PrepareRanking")) { lobby_failed(u32(a, 0)); ret(r, 1); return; }
    ret(r, b3gen_00336EA0(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1))));
}
void online_lobby_KickPlayer(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "KickPlayer")) { return; }
    b3gen_00337870(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)), static_cast<int>(u32(a, 2)));
}
void online_lobby_UpdateGameParams(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "UpdateGameParams")) { lobby_not_busy(u32(a, 0)); return; }
    b3gen_00337D60(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)));
}
void online_lobby_UpdatePlayerParams(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "UpdatePlayerParams")) { lobby_not_busy(u32(a, 0)); return; }
    b3gen_00337F90(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)));
}
void online_lobby_JoinLobby(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    // (tests: B3NATIVE_ONLINE_TEST_JOINLOBBY_CLOSED=N -- the first N JoinLobby calls answered as with its lobby closed,
    //  the lobby kept: what the player sees of a refused join under the hub, and that the next join works)
    static int test_closed = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_JOINLOBBY_CLOSED"); return e ? std::atoi(e) : 0; }();
    const bool test_refuse = test_closed > 0 && u32(a, 0);
    if (test_refuse) {
        --test_closed;
        std::fprintf(stderr, "[online-host] %llu the game's lobby client: JoinLobby answered as with its lobby closed (test)\n", static_cast<unsigned long long>(vblank_count()));
    }
    if (lobby_closed(u32(a, 0), "JoinLobby") || test_refuse) { lobby_failed(u32(a, 0)); ret(r, 1); return; }
    ret(r, b3gen_00338260(b3host::gp<void>::from_raw(u32(a, 0)), static_cast<int>(u32(a, 1)), b3host::gp<void>::from_raw(u32(a, 2))));
}
// BroadcastArbitaryMessage(data, n) [C 0x338C70]: the game's data to the room as "n,b1,...,bn," in a 'mesg' TEXT,
// ATTR 0x8004080. Built here as retail builds it: the decomp's draft passes sprintf no count for the first "%d," (retail
// passes n in a2), so its count was whatever stood there -- right only while nothing else ran between (a row in front of
// it made it 0, and the lobby's guard then took the message as naming no player). The text kept within the retail
// buffer's 400 bytes
void online_lobby_BroadcastArbitaryMessage(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    const gaddr self = u32(a, 0), data = u32(a, 1);
    const int n = static_cast<std::int32_t>(u32(a, 2));
    if (lobby_closed(self, "BroadcastArbitaryMessage")) return;
    std::string text = std::to_string(n) + ",";
    for (int i = 0; i < n && data; ++i) {
        const std::string item = std::to_string(static_cast<int>(static_cast<std::int8_t>(b3host::load<std::uint8_t>(data + static_cast<gaddr>(i))))) + ",";
        if (text.size() + item.size() > 399) {
            static bool said = false;
            if (!said) { said = true; std::fprintf(stderr, "[online-host] %llu the room's game data cut at %d of its %d bytes (the game's 400-byte text)\n", static_cast<unsigned long long>(vblank_count()), i, n); }
            break;
        }
        text += item;
    }
    b3host::GuestStackFrame f(400);
    for (std::size_t i = 0; i < text.size(); ++i) b3host::store<std::uint8_t>(f.addr() + static_cast<gaddr>(i), static_cast<std::uint8_t>(text[i]));
    b3host::store<std::uint8_t>(f.addr() + static_cast<gaddr>(text.size()), 0);
    const gaddr buf = ld(0x004E2DACu);
    b3host::store<std::uint8_t>(buf, 0);
    b3host::call_guest<int>(0x0040FD88u, buf, 1024, 0x004C5978u, f.addr());       // TagFieldSetString(TEXT)
    b3host::call_guest<int>(0x0040FB30u, buf, 1024, 0x004C5980u, 0x8004080u);     // TagFieldSetFlags(ATTR)
    b3host::call_guest<int>(0x00406430u, ld(self + 0x104), 0x6D657367u, buf, 0u, 0u);   // LobbyApiRequestCB 'mesg'
}
void online_lobby_LaunchComplete(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "LaunchComplete")) { return; }
    b3gen_00338D60(b3host::gp<void>::from_raw(u32(a, 0)));
}
void online_lobby_BroadcastLaunch(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "BroadcastLaunch")) { return; }
    b3gen_00338E20(b3host::gp<void>::from_raw(u32(a, 0)));
}
void online_lobby_JoinGame(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "JoinGame")) { lobby_failed(u32(a, 0)); return; }
    b3gen_00339C50(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)));
}
void online_lobby_CreateGame(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "CreateGame")) { lobby_failed(u32(a, 0)); return; }
    b3gen_00339F50(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)));
}
void online_lobby_DisconnectFromServer(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "DisconnectFromServer")) { return; }
    b3gen_0033A210(b3host::gp<void>::from_raw(u32(a, 0)));
}
void online_lobby_ConnectToServer(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "ConnectToServer")) { lobby_failed(u32(a, 0)); return; }
    b3gen_0033A250(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)), static_cast<int>(u32(a, 2)));
}
void online_lobby_LogInToServer(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "LogInToServer")) { lobby_failed(u32(a, 0)); return; }
    b3gen_0033A360(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)), b3host::gp<void>::from_raw(u32(a, 2)), b3host::gp<void>::from_raw(u32(a, 3)));
}
void online_lobby_DeletePersona(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "DeletePersona")) { lobby_failed(u32(a, 0)); return; }
    b3gen_0033A7C0(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)));
}
void online_lobby_CreatePersona(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "CreatePersona")) { lobby_failed(u32(a, 0)); return; }
    b3gen_0033A850(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)));
}
void online_lobby_SelectPersona(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "SelectPersona")) { lobby_failed(u32(a, 0)); return; }
    b3gen_0033A8F0(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)));
}
void online_lobby_PersonaLoggedInCallback(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 2), "PersonaLoggedInCallback")) { return; }
    b3gen_0033AAB0(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)), b3host::gp<void>::from_raw(u32(a, 2)));
}
void online_lobby_RegisterAccount(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "RegisterAccount")) { lobby_failed(u32(a, 0)); return; }
    b3gen_0033AD10(b3host::gp<void>::from_raw(u32(a, 0)), b3host::gp<void>::from_raw(u32(a, 1)));
}
void online_lobby_CheckGameAttribsHaveArrived(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    if (lobby_closed(u32(a, 0), "CheckGameAttribsHaveArrived")) { ret(r, 0); return; }
    ret(r, b3gen_0033B5B0(b3host::gp<void>::from_raw(u32(a, 0))));
}

}  // namespace b3native::platform
