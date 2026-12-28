// The DirtySock IRX's services on a PS2 with no network (online 0a; docs/online-ea.md section 4.3).
//
// EA DirtySock's EE library (src/libs/ea) reaches its IOP module DRTYSCKF.IRX only through its RPC layer: RpcBind
// 0x4012A8 (look a service's function up once, into the stub's bind context) and the call func_004011E0 0x4011E0
// (bind, mode, handle, arg, send, sendlen, recv, recvlen, done, done_arg: the last two on the caller's stack at sp+0
// and sp+8), with RpcStartEE / RpcStopEE (load / stop the IRX), RpcSync (wait for the calls made so far), RpcDone
// (deliver the answered calls' callbacks; the game's CGtLobbyPS2DirtySock::Update 0x33B1B0 calls it too), RpcElapsed
// (the IRX's millisecond clock) and the library's debug printf func_00400530 beside them. These rows answer all of
// them, so the RPC layer itself (_RpcCall, its thread, alarm and SIF DMA) is never needed.
//
// The answers are those of a PS2 whose adaptor works and whose network does not [G: the IRX's reply values are read
// from the EE stubs only, not from the IRX]: the IRX loads; every service the stubs name binds; `netw crea` gives a
// handle; `netw star` fails (-1); every status is 0 (not online, no cable, no address); a network list is empty; a
// session, an HTTP transfer, a mangle or a ping session cannot be created (0); a name lookup is taken (a handle) and
// fails (`done` -1); nothing ever arrives, so no callback is ever made; a waited-for reply area is all zero.
//
// Not reached by native_play yet: the ea track is test-only (decomp2host PORT_TRACKS_TEST_ONLY), and with no PS2
// network adaptor (SMAP.IRX fails to load, platform_sif.cpp) the game greys ONLINE before any of DirtySock runs.
// tests/test_ea.cpp runs these rows under retail's stubs and the C ones (dirtysock_no_network).
#include "platform.h"
#include "online_lobby.h"
#include "online_link.h"
#include "race_clock.h"   // clocksync
#include "online_auth.h"
#include "two_player_pair.h"   // twoplayer: TWO-PLAYER MODES' pairing (its gate against guessing the code)
#include "link_end.h"
#include "game_seal.h"
#include "port_map.h"
#include "player_key.h"
#include "dht.h"
#include "online_rv.h"      // (the host's probes back to joiners: re-armed once expired)
#include "online_retry.h"   // (the timers on a network that fails and comes back)
#include "online_listcap.h"   // (how many ids a joiner's host can put into the game's lists)
#include "online_friends_look.h"   // (FRIENDS open: its offline friends looked up again, one at a time)
#include "friends.h"
#include "online_records.h"
#include "public_games.h"
#include "stun.h"
#include "online_code.h"
#include "lobby_client.h"
#include "lobby_http.h"
#include "../b3launcher/sign.h"
#include <atomic>
#include <mutex>
#include <thread>
#include "b3port/fileio.h"
#include "b3port/user_dir.h"
#include <filesystem>

#include "b3host/call.h"
#include "b3host/native_backend.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <random>
#include <tuple>
#include <deque>
#include <fstream>   // (netstack: the DHT node cache)
#include <map>
#include <vector>

namespace b3native::platform {
void two_player_arrived(const b3native::online::Addr& ep, const b3native::online::PairMsg& m);   // twoplayer (below)
void two_player_tick(std::uint64_t now);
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
inline void st(gaddr p, std::uint32_t v) { b3host::store<std::uint32_t>(p, v); }

constexpr std::uint32_t fourcc(const char (&s)[5]) {
    return static_cast<std::uint32_t>(s[0]) << 24 | static_cast<std::uint32_t>(s[1]) << 16 |
           static_cast<std::uint32_t>(s[2]) << 8 | static_cast<std::uint32_t>(s[3]);
}

// The functions of each service the EE stubs call [C src/libs/ea: every RpcBind of the stubs]; a binding's index is
// its place here, its serial 1 (the IRX is loaded once).
struct Binding {
    std::uint32_t service, function;
};
constexpr Binding kBindings[] = {
    {fourcc("netw"), fourcc("crea")}, {fourcc("netw"), fourcc("list")}, {fourcc("netw"), fourcc("star")},
    {fourcc("netw"), fourcc("stat")}, {fourcc("netw"), fourcc("shut")}, {fourcc("netw"), fourcc("dest")},
    {fourcc("strt"), fourcc("dump")},
    {fourcc("sess"), fourcc("crea")}, {fourcc("sess"), fourcc("dest")}, {fourcc("sess"), fourcc("conn")},
    {fourcc("sess"), fourcc("disc")}, {fourcc("sess"), fourcc("list")}, {fourcc("sess"), fourcc("unli")},
    {fourcc("sess"), fourcc("stat")}, {fourcc("sess"), fourcc("send")}, {fourcc("sess"), fourcc("recv")},
    {fourcc("sess"), fourcc("secu")}, {fourcc("sess"), fourcc("keys")},
    {fourcc("htps"), fourcc("crea")}, {fourcc("htps"), fourcc("dest")}, {fourcc("htps"), fourcc("get ")},
    {fourcc("htps"), fourcc("info")}, {fourcc("htps"), fourcc("data")}, {fourcc("htps"), fourcc("post")},
    {fourcc("mngl"), fourcc("crea")}, {fourcc("mngl"), fourcc("dest")}, {fourcc("mngl"), fourcc("conn")},
    {fourcc("mngl"), fourcc("cmpl")}, {fourcc("mngl"), fourcc("rept")},
    {fourcc("ping"), fourcc("crea")}, {fourcc("ping"), fourcc("dest")}, {fourcc("ping"), fourcc("requ")},
    {fourcc("ping"), fourcc("reqs")}, {fourcc("ping"), fourcc("resp")},
    {fourcc("name"), fourcc("look")}, {fourcc("name"), fourcc("done")}, {fourcc("name"), fourcc("addr")},
    {fourcc("name"), fourcc("free")},
};
constexpr std::uint32_t kSerial = 1;

constexpr gaddr kAlive = 0x004E1F48u;   // _alive: RpcStartEE's flag (func_00401BC0 reads it)

// The reply word of a waited-for call (done 1) on a PS2 with no network.
std::int32_t reply_word(std::uint32_t service, std::uint32_t function) {
    if (service == fourcc("netw")) {
        if (function == fourcc("crea")) return 1;    // the service runs: g_netw
        if (function == fourcc("star")) return -1;   // the network does not come up
        return 0;                                    // list: no configuration; stat: not online / no cable / none
    }
    if (service == fourcc("name")) {
        if (function == fourcc("look")) return 1;    // the request is taken (its handle)
        if (function == fourcc("done")) return -1;   // and fails: no name server
        return 0;
    }
    return 0;   // sess / htps / mngl / ping crea: no session; everything else: nothing
}

// ---- online 0b: `native_play --online` (platform_netcfg.cpp): the adaptor works and the local network is up, but no lobby
// answers. `netw` starts and reports the connection (the address of platform_netcfg.cpp's interface, a cable, broadband);
// `sess crea` gives a handle, `sess conn` is taken and then answered by the session's close frame (kind -1, code
// 0xFEFEFEFE: what LobbyApiUpdate turns into the disconnect "serv", the game's "cannot connect") put into the receive
// buffer when the game asks for it (`sess recv`, delivered by RpcDone like the IRX's callbacks); name lookups and the
// other services as before. [G: the IRX's reply values; the game reads only what is described here.]
std::uint32_t local_address() { return b3native::online::virtual_address(b3native::online::player_index()); }   // 192.168.0.(10 + index), host order
constexpr std::uint8_t kMac[6] = {0x02, 0xB3, 0x00, 0x00, 0x00, 0x01};
std::int32_t g_next_session = 1;
struct Session {
    bool close_frame = false;               // `conn` taken: the close frame is still to be delivered
    gaddr recv = 0, callback = 0, arg = 0;   // a `recv` waiting for a frame (the receive buffer, its callback and argument)
    std::uint32_t recvlen = 0;               // the waiting receive buffer's size
    // online 1 (--online-host): the embedded lobby's side of the session
    std::uint32_t peer_addr = 0;             // host order
    std::uint32_t peer_port = 0;
    bool connected = false;
    b3native::online::JoinerSessionGate gate;   // a joiner: its frames to the host only while connected; the host's 'G' only after its answer (link_end.h)
    std::string pending;                     // the frames (wire form) the lobby has answered, not yet in a receive buffer
    b3native::online::listcap::Lists lists;  // a joiner: the ids its host's lobby has put into the game's lists (online_listcap.h)
};
std::map<std::uint32_t, Session> g_sessions;
std::uint64_t g_link_reopen_since = 0;   // (a network change closed a joiner's link: when (online_link_holds_host); 0 none)
struct Delivery { gaddr callback; std::uint32_t length; gaddr arg; std::int32_t result = 0; };   // result: the http callbacks' fourth argument
std::deque<Delivery> g_deliveries;
// the close frame (kind -1, code 0xFEFEFEFE, total length 12) into the waiting receive buffer, its callback queued
void deliver_close(Session& se) {
    static const std::uint8_t frame[12] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFE, 0xFE, 0xFE, 0xFE, 0, 0, 0, 12};
    for (unsigned i = 0; i < 12; ++i) b3host::store<std::uint8_t>(se.recv + i, frame[i]);
    stub_note("sess recv", "the close frame delivered (cannot connect)");
    g_deliveries.push_back({se.callback, 12u, se.arg});
    se.close_frame = false;
    se.recv = 0;
}


// ---- online 1: `native_play --online-host`: the embedded lobby (online_lobby.cpp) answers the sessions in-process. The game's
// frames (`sess send`) go to the lobby; its replies wait in the session until a receive is waiting (`sess recv`) and are
// then put into the game's buffer, the callback queued for RpcDone like the IRX's. Every frame each way is logged.
b3native::online::Lobby g_lobby;
bool trace() { static const bool on = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TRACE"); return e && *e == '1'; }(); return on; }   // every `sess` call
std::string g_last_stage;
void lobby_log() {
    for (const std::string& l : g_lobby.take_log()) std::fprintf(stderr, "[online-host] %llu %s\n", static_cast<unsigned long long>(vblank_count()), l.c_str());
    if (g_lobby.stage() != g_last_stage) {
        g_last_stage = g_lobby.stage();
        std::fprintf(stderr, "[online-host] stage: %s\n", g_last_stage.c_str());
    }
}
void lobby_flush(Session& se) {
    if (!se.recv || se.pending.empty() || se.recvlen < 12) return;
    // one frame per receive: ProtoAriesPeek ends a body with a NUL written over the next byte, the first byte of the next
    // frame if they were packed (retail's IRX hands over one frame at a time)
    std::size_t n = 0;
    while (se.pending.size() - n >= 12 && n == 0) {
        const std::size_t total = static_cast<std::size_t>(static_cast<std::uint8_t>(se.pending[n + 8])) << 24 | static_cast<std::size_t>(static_cast<std::uint8_t>(se.pending[n + 9])) << 16 |
                                  static_cast<std::size_t>(static_cast<std::uint8_t>(se.pending[n + 10])) << 8 | static_cast<std::uint8_t>(se.pending[n + 11]);
        // (strictly smaller than the buffer: ProtoAriesPeek writes a NUL at rbuf[size], the byte after the frame)
        if (total < 12 || n + total >= se.recvlen || n + total > se.pending.size()) break;
        n += total;
    }
    if (!n) {   // a frame the receive buffer cannot hold (or a broken header): dropped, so the session goes on
        const std::size_t total = static_cast<std::size_t>(static_cast<std::uint8_t>(se.pending[8])) << 24 | static_cast<std::size_t>(static_cast<std::uint8_t>(se.pending[9])) << 16 |
                                  static_cast<std::size_t>(static_cast<std::uint8_t>(se.pending[10])) << 8 | static_cast<std::uint8_t>(se.pending[11]);
        if (total >= 12 && total > se.pending.size() && total < se.recvlen) return;   // (only part of it queued yet)
        std::fprintf(stderr, "[online-host] a frame of %zu bytes dropped (the receive buffer holds %u)\n", total, se.recvlen);
        se.pending.erase(0, total >= 12 && total <= se.pending.size() ? total : se.pending.size());
        lobby_flush(se);
        return;
    }
    for (std::size_t i = 0; i < n; ++i) b3host::store<std::uint8_t>(se.recv + static_cast<gaddr>(i), static_cast<std::uint8_t>(se.pending[i]));
    if (trace()) std::fprintf(stderr, "[online-host-trace] deliver %zu bytes, %zu left\n", n, se.pending.size() - n);
    g_deliveries.push_back({se.callback, static_cast<std::uint32_t>(n), se.arg});
    se.pending.erase(0, n);
    se.recv = 0;
}
// A frame into a session's queue, through the guard (online_lobby.h guard_incoming: the body rebuilt from known, bounded
// fields; oversized frames and unknown pushes dropped): every frame that reaches a game copy, from the embedded lobby or
// over the link, comes this way
bool g_launched_early = false;   // (set by enqueue below, before g_launched's own definition: the same flag)
b3native::online::TakedownsLatch g_takedowns;   // (TAKEDOWNS: the room's rule and the race's, from the game's records)
constexpr std::size_t kMaxPendingBytes = 256 * 1024;   // a session's frames not yet in a receive buffer
bool g_record_broken = false;   // (a joiner: its host's game record repeated a player's id or name -- the joiner leaves)
int g_joined_max_players = 0;   // (a joiner: the MAXSIZE of the game it is in, from the host's game record; 0 not known)
unsigned g_list_answers = 0;   // (the lobby's answers to a game list search, gsea, handed to the game: a list really came)
void enqueue(Session& se, b3native::online::Frame f) {
    if (f.kind == b3native::online::fcc("gsea")) ++g_list_answers;
    std::vector<std::string> dropped;
    bool broken = false;
    if (!b3native::online::guard_incoming(f, &dropped, &broken)) {
        std::fprintf(stderr, "[online-host] %llu a frame %s of %zu bytes dropped (too long, or a kind the lobby never sends)\n", static_cast<unsigned long long>(vblank_count()),
                     b3native::online::fcc_text(f.kind).c_str(), f.body.size());
        return;
    }
    if (!dropped.empty()) {   // (the lobby's own frames lose nothing: a line here is another copy's frame, or a lobby to fix)
        static unsigned said = 0;
        if (said++ < 50) {
            std::string t;
            for (const std::string& d : dropped) t += (t.empty() ? "" : ", ") + d.substr(0, 40);
            std::fprintf(stderr, "[online-host] %llu a frame %s: fields not passed on: %s\n", static_cast<unsigned long long>(vblank_count()),
                         b3native::online::fcc_text(f.kind).c_str(), t.substr(0, 300).c_str());
        }
    }
    if (broken && b3native::online::joining() && !g_record_broken) {   // (rows cleared: the game never sees them; this joiner leaves as when kicked)
        g_record_broken = true;
        std::fprintf(stderr, "[online-host] %llu a game record from the host repeats a player's id or name (rows cleared): leaving the game\n",
                     static_cast<unsigned long long>(vblank_count()));
    }
    if (b3native::online::joining() && !se.lists.admit(f.kind, b3native::online::Fields::parse(f.body))) {   // (another copy's lobby)
        static unsigned capped = 0;
        if (capped++ % 1000 == 0)
            std::fprintf(stderr, "[online-host] %llu a frame %s dropped: %zu ids of its kind in the game's list already (%u so far)\n",
                         static_cast<unsigned long long>(vblank_count()), b3native::online::fcc_text(f.kind).c_str(), b3native::online::listcap::kMaxIds, capped);
        return;
    }
    if (f.kind == b3native::online::fcc("+mgm") && b3native::online::joining())   // (a joiner: the seats its host chose, for the ROOM's count)
        g_joined_max_players = static_cast<int>(b3native::online::Fields::parse(f.body).num("MAXSIZE", 0));
    if (f.kind == b3native::online::fcc("+mgm")) {   // TAKEDOWNS: the room's rule from its record; the race's latched at its launch
        const b3native::online::Fields in = b3native::online::Fields::parse(f.body);
        if (g_takedowns.on_record(in.num("IDENT", 0), in.str("PARAMS"), (in.num("SYSFLAGS") & b3native::online::kSysLaunched) != 0))
            std::fprintf(stderr, "[online-host] %llu: the race's takedown rule: %s\n", static_cast<unsigned long long>(vblank_count()),
                         g_takedowns.race ? "Easier (a slammed player crashes as easily as in Road Rage)" : "Original");
    }
    if (f.kind == b3native::online::fcc("+mgm") && (b3native::online::Fields::parse(f.body).num("SYSFLAGS") & b3native::online::kSysLaunched))
        g_launched_early = true;   // (racestart: the game's play record says launched -- read from the rebuilt body)
    if (se.pending.size() > kMaxPendingBytes) {   // (hardening: a session that does not take its frames, or a flood of them)
        static unsigned dropped = 0;
        if (dropped++ % 1000 == 0)
            std::fprintf(stderr, "[online-host] %llu a frame %s dropped: %zu bytes wait for the game already (%u so far)\n",
                         static_cast<unsigned long long>(vblank_count()), b3native::online::fcc_text(f.kind).c_str(), se.pending.size(), dropped);
        return;
    }
    se.pending += b3native::online::encode_frame(f);
}
// The overlay link (link_end.h, M8: shared with b3lobby): the host's lobby port, where joiners' sessions arrive; a joiner's
// socket to it. A joiner's lobby session is a host lobby session numbered from RemoteSessions::kRemoteBase up.
b3native::online::LinkEnd g_link;
b3native::online::Addr g_own_game_v6;   // (IPv6 step d, the host: its game socket's IPv6 candidate, for the link's table)
// netthread (step 8): the link served on its own thread while it is open -- datagrams taken as they come, acknowledged at
// once, the resends and keepalives on time whatever the game thread does (a load, a hitch); the rest of the online state
// stays on the game thread (link_end.h set_threaded). B3NATIVE_ONLINE_NETTHREAD=0: off (served once a VBlank, as before)
struct NetThread {
    std::thread th;
    std::atomic<bool> run{false};
    static bool wanted() { static const bool w = [] { const char* e = std::getenv("B3NATIVE_ONLINE_NETTHREAD"); return !(e && *e == '0'); }(); return w; }
    void start() {
        if (th.joinable() || !g_link.threaded()) return;
        run = true;
        th = std::thread([this] { while (run) g_link.pump(2); });
        std::fprintf(stderr, "[online-host] link: served on a network thread\n");
    }
    void stop() {
        run = false;
        if (th.joinable()) th.join();
    }
    ~NetThread() { stop(); }   // (before g_link goes: declared after it)
};
NetThread g_net;
// an invite (2026-12-15: one datagram had been lost in a check): the same signed invite sent again at 0.5, 1, 2 and 4 s --
// the friend's gate takes the first that comes and drops the others (one per friend per 10 s); B3NATIVE_ONLINE_TEST_DROP_INVITE=1
// (checks): the first one not sent, as if lost
struct InviteOut { b3native::online::Addr to; std::string dgram; int sent = 0; std::uint64_t next = 0; };
std::vector<InviteOut> g_invites_out;
// an invite across versions: the invites this copy sent in the last minute (a friend of another version answers one with
// its version, the invite's echo), and the notes for the screens (platform.h OnlineVersionNote)
struct InviteSent { std::array<std::uint8_t, 32> to_key{}; std::string dgram; std::uint64_t at = 0; };
std::vector<InviteSent> g_invites_sent;
std::vector<b3native::platform::OnlineVersionNote> g_version_notes;
void invites_out_tick(std::uint64_t now) {
    for (auto it = g_invites_out.begin(); it != g_invites_out.end();) {
        if (now < it->next) { ++it; continue; }
        g_link.send_raw(it->to, it->dgram);
        ++it->sent;
        if (it->sent >= 5) { it = g_invites_out.erase(it); continue; }
        it->next = now + (it->sent == 2 ? 500u : it->sent == 3 ? 1000u : 2000u);
        ++it;
    }
}
// twoplayer (tools/native/two_player.h): TWO-PLAYER MODES' pairing over the hub's link (src/native/two_player_pair.h):
// made at the first wait or join, with this player's key, name, release and language
std::unique_ptr<b3native::online::TwoPlayerPairing> g_pair;
bool g_link_tried = false;
bool g_link_failed = false;          // (a host's link: no port at all -- said on the ONLINE page)
bool g_link_net_later = false;   // (link_open: its network thread not started -- the caller starts it, its state set first)
bool g_port_env_kept = false;        // (B3NATIVE_ONLINE_PORT as it was before a taken port moved it: back at the way out)
std::string g_port_env;
b3native::online::RelayHub g_hub;                   // (the host: pairs of players' datagrams passed on: game_seal.h)
b3native::online::RemoteSessions g_remote{4, 32};   // (a copy opens three sessions at once at most: redirector, slave, buddy)
b3native::online::Lobby g_ticker;                    // a joiner's keepalives for its own sessions (its game clock, not the host's)
using b3native::online::link_packet;
// this copy's player name ($B3NATIVE_ONLINE_NAME: the launcher's --online-name), cleaned as the lobby keeps names
std::string my_player_name() {
    static const std::string n = [] {
        const char* e = std::getenv("B3NATIVE_ONLINE_NAME");
        return e ? b3native::online::clean_name(e) : std::string();
    }();
    return n;
}
// this copy's player key (player_key.h): $B3NATIVE_ONLINE_KEY_DIR, else the user data folder; made the first time
std::filesystem::path my_key_dir() {
    const char* e = std::getenv("B3NATIVE_ONLINE_KEY_DIR");
    return e && *e ? std::filesystem::path(e) : b3io::user_dir();
}
b3native::online::PlayerKey g_my_key;
// the short codes (online_code.h: Argon2id, made on CodeWorker's thread): this player's own, and the answering hosts'
b3native::online::CodeWorker g_codes;
// (the review's check: the signed hellos' time, the link's and the pair's, kept beside the key: never back over a restart)
b3native::online::HelloClock g_hello_clock;
std::string g_number_notice;   // (a new number taken: the line the player is shown once, online_take_notice)
const b3native::online::PlayerKey* my_player_key() {
    b3native::online::PlayerKey& k = g_my_key;
    static const bool ok = [&] {
        const std::filesystem::path dir = my_key_dir();
        std::string why;
        const bool got = !dir.empty() && b3native::online::load_or_create_key(dir, &k, &why);
        if (got) g_hello_clock.start(b3native::online::load_hello_time(dir));
        if (got) g_codes.get(k.pub, k.code_salt, nullptr);   // (this player's short code: made now, on the code thread)
        if (got) std::fprintf(stderr, "[online-host] player key: %s\n", b3native::online::display_name(my_player_name(), k.number).c_str());
        else std::fprintf(stderr, "[online-host] player key: none (%s): the link cannot be opened\n", why.c_str());
        return got;
    }();
    return ok ? &k : nullptr;
}
// the player's FRIENDS and recent players (friends.h), beside the key; loaded once
b3native::online::FriendList& my_friends() {
    static b3native::online::FriendList l;
    static const bool loaded = (l.load(my_key_dir()), true);
    (void)loaded;
    return l;
}
void friends_save() {
    if (!my_friends().save(my_key_dir())) std::fprintf(stderr, "[online-host] friends: not saved\n");
}
// a new number for this player (none of `taken`), kept in the key's file (2026-12-12)
std::uint16_t renumber_me(const std::vector<std::uint16_t>& taken) {
    if (!my_player_key()) return 0;
    std::vector<std::uint16_t> t = taken;
    t.push_back(g_my_key.number);
    g_my_key.number = b3native::online::random_number(t);
    std::string why;
    if (!b3native::online::save_key(my_key_dir(), g_my_key, &why)) std::fprintf(stderr, "[online-host] the new number not kept: %s\n", why.c_str());
    std::fprintf(stderr, "[online-host] this player's number is now #%s\n", b3native::online::number_text(g_my_key.number).c_str());
    return g_my_key.number;
}
// the joiner: the host's key fingerprint from the invite code ($B3NATIVE_ONLINE_HOST_KEY, 16 hex digits: native_play
// --online-host-key, which the launcher passes for a code that has it). Unset: an address was typed, nothing is pinned.
// (read at each link's opening: JOIN WITH CODE sets it in the run)
bool pinned_host_key(b3native::online::Fingerprint* f) {
    b3native::online::Fingerprint pin{};
    const char* e = std::getenv("B3NATIVE_ONLINE_HOST_KEY");
    if (!e || !*e) return false;
    if (!b3native::online::parse_fingerprint_hex(e, &pin)) {
        std::fprintf(stderr, "[online-host] B3NATIVE_ONLINE_HOST_KEY=%s is not 16 hex digits: no host can be taken\n", e);
        pin.fill(0xFF);   // (a fingerprint no key has, as far as anyone can find)
    }
    if (f) *f = pin;
    return true;
}
// a note for the launcher's ONLINE page (online_notice.txt in the key's folder: the user data folder), read and removed
// there the next time it opens
void write_online_notice(const std::string& text) {
    const char* e = std::getenv("B3NATIVE_ONLINE_KEY_DIR");
    const std::filesystem::path dir = e && *e ? std::filesystem::path(e) : b3io::user_dir();
    if (dir.empty()) return;
    std::FILE* f = b3io::fopen(dir / b3native::online::kNoticeFile, "wb");   // (a wide name on Windows: a user folder with "José" in it)
    if (!f) return;
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
}
// the router's ports while this copy hosts (port_map.h HostMapping): from --online-map at the link's opening, or (online on
// demand) when the player's own game sends CREATE GAME's gcre; stopped when the player leaves ONLINE, removed at exit.
// Not with "Router port: Off" (B3NATIVE_ONLINE_MAP_ALLOWED=0), not for a joiner, not on the loopback.
b3native::portmap::HostMapping& host_mapping() {
    static b3native::portmap::HostMapping m;
    static const bool at_exit = (std::atexit([] { host_mapping().stop(); }), true);
    (void)at_exit;
    return m;
}
bool g_mapping_on = false;
void start_host_mapping() {
    namespace on = b3native::online;
    const char* allowed = std::getenv("B3NATIVE_ONLINE_MAP_ALLOWED");
    if (g_mapping_on || on::joining() || (allowed && *allowed == '0') || on::bind_ip() == 0x7F000001u) return;
    g_mapping_on = true;
    host_mapping().start(on::bind_ip(), {on::lobby_port(), on::game_port(0)}, 3600,
                         [](const std::string& t) { std::fprintf(stderr, "[online-host] %s\n", t.c_str()); });
}
// the hosting player's invite code as a chat line in its waiting room (the game's own chat: a +msg to its session), when
// its game is made, and again once the internet address is known
std::uint32_t g_code_session = 0;
std::uint32_t g_join_session = 0;   // (a joiner: the session its game was joined on -- the ROOM's chat sends there)
int g_code_said = 0;   // 1: said with this network's address only, 2: with the internet one
std::uint32_t g_code_said_session = 0;   // (2026-12-23: once per game -- its waiting room prepared again after GAME SETTINGS
std::string g_code_said_text;            //  wrote it into everyone's chat once more each time; again only for a new code)
// a line of this player's own in the waiting room's chat (the game finds the sender among the room's players)
void say_in_room(const std::string& text) {
    auto it = g_sessions.find(g_code_session);
    if (!g_code_session || it == g_sessions.end() || my_player_name().empty()) return;
    b3native::online::Frame f{b3native::online::fcc("+msg"), 0,
                              b3native::online::Record().str("N", my_player_name().substr(0, 15)).str("T", text).flags("F", 0x40000080u).text(), 0};
    enqueue(it->second, f);
    lobby_flush(it->second);
}
void say_invite_code() {
    if (!g_code_session || g_code_said == 2 || my_player_name().empty()) return;   // (the game finds the sender among the room's
                                                                                // players: the line is the player's own)
    const bool internet = true;   // (the short code: the same wherever the host is; the long one is under Options)
    const std::string code = online_short_code();
    if (code.empty()) return;
    if (g_code_said_session == g_code_session && g_code_said_text == code) { g_code_said = 2; return; }   // (this game's: said already)
    auto it = g_sessions.find(g_code_session);
    if (it == g_sessions.end()) return;
    b3native::online::Frame f{b3native::online::fcc("+msg"), 0,
                              b3native::online::Record().str("N", my_player_name().substr(0, 15))
                                  .str("T", g_my_key.streamer ? std::string("Code: hidden (Options > COPY CODE)") : "Code: " + code)   // (STREAMER MODE)
                                  .flags("F", 0x40000080u).text(), 0};
    enqueue(it->second, f);
    lobby_flush(it->second);
    g_code_said = internet ? 2 : 1;
    g_code_said_session = g_code_session;
    g_code_said_text = code;
    std::fprintf(stderr, "[online-host] the code in the waiting room: %s\n", b3native::online::code_for_log(code).c_str());
}
// a game made: its rank limit (the low byte of PARAMS' fifth value) none. The port's CREATE GAME has WHO CAN JOIN in that
// row (online_ui.h: odd, friends only; kept by the host's link, by key); left in, the game lists would grey the game for
// every player without an EA rank [C the rank limit's values 0 none, 1-3 within 1000 / 2000 / 5000]
// online redesign (CREATE GAME's PLAYERS): the game's seats as the player chose them (0: the game's own), its MAXSIZE
// written into the game's frames that carry one (its gcre; a settings change)
int g_max_players = 0;
std::string with_max_players(const std::string& body) {
    int n = g_max_players;
    // (checks, --strict: B3NATIVE_ONLINE_TEST_PLAYERS=<n> -- a game made with n seats whatever its PLAYERS row: pkgcheck
    //  step full, a join refused as the game is full)
    if (const char* e = std::getenv("B3NATIVE_ONLINE_TEST_PLAYERS"); e && *e) n = std::atoi(e);
    if (n < 2 || n > b3native::online::kMaxPlayers) return body;
    const std::size_t at = body.find("MAXSIZE=");
    if (at == std::string::npos || (at != 0 && body[at - 1] != '\n')) return body;
    const std::size_t end = std::min(body.find('\n', at), body.size());
    return body.substr(0, at + 8) + std::to_string(n) + body.substr(end);
}
std::string no_rank_limit(const std::string& body) {
    const std::size_t at = body.find("PARAMS=");
    if (at == std::string::npos || (at != 0 && body[at - 1] != '\n')) return body;
    const std::size_t end = std::min(body.find('\n', at), body.size());
    std::string v = body.substr(at + 7, end - at - 7);
    std::size_t s = 0;
    for (int k = 0; k < 4 && s != std::string::npos; ++k) { s = v.find(',', s); if (s != std::string::npos) ++s; }
    if (s == std::string::npos || s >= v.size()) return body;
    const std::size_t e = std::min(v.find(',', s), v.size());
    const long x = std::strtol(v.substr(s, e - s).c_str(), nullptr, 10);
    v = v.substr(0, s) + std::to_string(x & ~0xFFL) + v.substr(e);
    return body.substr(0, at + 7) + v + body.substr(end);
}
// ---- the short code's host through the public DHT (dht.h; 2026-12-12): only in the ONLINE section, from
// the link's own socket. A hosting copy announces its game (CREATE GAME) and again every 15 minutes while in ONLINE; a
// joiner's JOIN WITH CODE looks it up and probes. B3NATIVE_ONLINE_DHT=0: never (the checks); B3NATIVE_ONLINE_DHT_BOOT:
// "ip:port,..." in place of the three routers; B3NATIVE_ONLINE_DHT_LOG=1: each datagram sent, logged.
namespace dhtns = b3native::online::dht;
struct DhtState {
    std::atomic<bool> quitting{false};   // (review: set at exit -- a detached lookup touches nothing after its getaddrinfo)
    std::mutex m;
    std::vector<b3native::online::Addr> boot;   // (resolved in a thread: the routers' names)
    bool resolving = false, resolved = false;
    std::uint64_t retry_at = 0;   // (a lookup that found nothing -- no network or DNS yet -- tried again from then)
    b3native::online::retry::Backoff retry;   // (5 s, doubling to 2 min while it keeps finding nothing)
    std::thread th;
};
DhtState& dht_state() {
    // (review: quitting while the routers' names are still being looked up -- getaddrinfo can take many seconds
    //  with no network -- must not wait for it: the thread is left behind then, its state never destroyed (kept on the heap)
    //  so it can finish safely; a finished lookup is joined as before)
    static DhtState* s = new DhtState;
    static const bool at_exit = (std::atexit([] {
        DhtState& d = *s;
        d.quitting = true;
        bool done;
        { std::lock_guard<std::mutex> lk(d.m); done = d.resolved || !d.resolving; }
        if (d.th.joinable()) { if (done) d.th.join(); else d.th.detach(); }
    }), true);
    (void)at_exit;
    return *s;
}
dhtns::Lookup g_announce, g_find, g_presence, g_status;   // (g_presence, g_status: FRIENDS, below)
dhtns::Lookup g_recheck;   // (checks, B3NATIVE_ONLINE_DHT_RECHECK=1: the game's announce looked up again from another node id)
void friends_tick(std::uint64_t now, const std::vector<b3native::online::Addr>* boot);
bool presence_on();
bool friends_want_dht(std::uint64_t now);
extern bool g_dht_boot_seen;
dhtns::HostFinder g_finder;
bool g_announce_want = false, g_find_want = false;
int g_find_tries = 0;                     // netstep7: the code lookup's walks again (none answered)
std::uint64_t g_find_retry_at = 0, g_find_started = 0;
bool g_find_silent = false;               // netstep7: the last lookup ended with no node answering (online_find_dht_silent)
b3native::online::Addr g_own_outside4, g_own_outside6;   // (the test 6: this network's outside address, one per family: dht.h Lookup::Config::own / own6)
b3native::online::Addr g_own_seen;      // (item 8c: this player's game socket as its host's table shows it)
std::vector<b3native::online::Addr> g_live_nodes;   // netstep7: the DHT nodes that answered this session (dht_keep_nodes)
std::uint64_t g_next_announce = 0;
// (an announce whose walk reached no node -- the network just up or changed, a short drop -- tried again
//  soon, 5 s doubling to 2 min, not after its 15 min; a walk that announced resets it)
b3native::online::retry::Backoff g_announce_retry, g_pub_announce_retry, g_presence_retry;
dhtns::Id g_dht_self{};
bool g_dht_self_made = false;
std::string g_found_name, g_found_plain;
std::vector<std::string> g_found_names;   // (item 5: every host that gave the code, its name and number)
bool g_found_refused = false;   // (the host found: its game Friends only, this player not one)
std::array<std::uint8_t, 32> g_found_pub{};
std::uint16_t g_found_number = 0;
dhtns::Id g_find_target{};
b3native::online::ShortCode g_find_code{};   // (item 8b: the code looked for: its asks prove they know it)
// the code's secret (online_code.h code_secret_of: Argon2id, on g_codes' thread): the DHT keys and the asks' proofs come
// from it; JOIN WITH CODE's walks and asks wait for it (a tenth of a second or so after the code is typed)
b3native::online::CodeSecret g_find_secret{};
bool g_find_have_secret = false, g_find_rv_pending = false;
std::mutex g_secret_m;   // (the secrets are read by the link's thread too: who_allowed)
bool find_secret() {
    std::lock_guard<std::mutex> lk(g_secret_m);
    if (!g_find_have_secret) g_find_have_secret = g_codes.get_secret(g_find_code, &g_find_secret);
    return g_find_have_secret;
}
// an ask's proof against the code looked for (false while its secret is being made)
bool find_proof_ok(const b3native::online::WhoProof& p, const b3native::online::WhoNonce& n) {
    std::lock_guard<std::mutex> lk(g_secret_m);
    return g_find_have_secret && p == b3native::online::who_proof(g_find_secret, n);
}
// this player's own short code: false while it is being made (asked for at the key's load and at each new salt)
bool my_short_code(b3native::online::ShortCode* out) { return g_codes.get(g_my_key.pub, g_my_key.code_salt, out); }
// and its secret: false while either is being made; made once a code and kept here (g_codes' cache is shared with the
// codes of answering hosts, which could push it out)
bool my_code_secret(b3native::online::CodeSecret* out) {
    static b3native::online::ShortCode kept_for{};
    static b3native::online::CodeSecret kept{};
    static bool have = false;
    b3native::online::ShortCode c;
    if (!my_short_code(&c)) return false;
    std::lock_guard<std::mutex> lk(g_secret_m);
    if (!have || kept_for != c) {
        if (!g_codes.get_secret(c, &kept)) return false;
        kept_for = c;
        have = true;
    }
    *out = kept;
    return true;
}
// JOIN WITH CODE: the hosts' signed answers wait here for their codes (CodeWorker), then go to the finder as they did at
// once before; at most kMaxCodeAnswers wait (a probed endpoint answers once a probe: the finder probes kMaxProbes)
std::string ep_short(const b3native::online::Addr& e);
struct CodeAnswer { b3native::online::Addr ep; b3native::online::LinkEnd::Config::WhoAnswer w; };
std::vector<CodeAnswer> g_code_answers;
constexpr std::size_t kMaxCodeAnswers = 16;
void finder_answer_queue(const b3native::online::Addr& ep, const b3native::online::LinkEnd::Config::WhoAnswer& w) {
    for (const CodeAnswer& a : g_code_answers) if (a.ep == ep && a.w.key == w.key && a.w.code_salt == w.code_salt) return;
    if (g_code_answers.size() >= kMaxCodeAnswers) return;
    g_code_answers.push_back({ep, w});
}
void finder_answers_tick() {
    namespace on = b3native::online;
    for (auto it = g_code_answers.begin(); it != g_code_answers.end();) {
        if (g_finder.state() != dhtns::HostFinder::kRunning) { g_code_answers.clear(); return; }
        on::ShortCode code;
        bool full = false;
        if (!g_codes.get(it->w.key, it->w.code_salt, &code, &full)) { if (full) it = g_code_answers.erase(it); else ++it; continue; }
        const on::Addr ep = it->ep;
        const auto w = it->w;
        it = g_code_answers.erase(it);
        const auto fp = on::key_fingerprint(w.key);
        const std::size_t before = g_finder.hosts_found();
        const bool match = w.lan ? g_finder.verified_lan(ep, fp, code) : g_finder.verified(ep, fp, code);
        if (!match) {
            if (!w.lan) std::fprintf(stderr, "[online-host] dht: %s answered as %s: not the host of this code (refused)\n", ep_short(ep).c_str(),
                                     on::display_name(w.name, w.number).c_str());
            continue;
        }
        if (g_finder.hosts_found() > before) {   // (a host of the code: the first one is the one joined; each one listed)
            if (before == 0) {
                g_found_name = on::display_name(w.name, w.number); g_found_pub = w.key; g_found_plain = w.name; g_found_number = w.number;
                g_found_refused = (w.state & on::kWhoNotForYou) != 0;
                g_found_names.clear();
            }
            g_found_names.push_back(on::display_name(w.name, w.number));
            if (before == 0 && w.lan) std::fprintf(stderr, "[online-host] JOIN WITH CODE: the host is on this network: %s\n", ep_short(ep).c_str());
            std::fprintf(stderr, "[online-host] JOIN WITH CODE: a host of the code: %s%s (%zu so far)\n", ep_short(ep).c_str(),
                         w.lan ? " (on this network)" : "", g_finder.hosts_found());
        }
    }
}
bool dht_allowed() {
    const char* e = std::getenv("B3NATIVE_ONLINE_DHT");
    return !(e && *e == '0') && b3native::online::in_online_section();
}
bool dht_log_on() {
    const char* e = std::getenv("B3NATIVE_ONLINE_DHT_LOG");
    return e && *e == '1';
}
std::string ep_text(const b3native::online::Addr& e) { return b3native::online::LinkEnd::endpoint(e); }
// another player's or a DHT node's address in the log (a bug report): its first two numbers only ("a.b.x.x:port")
std::string ep_short(const b3native::online::Addr& e) { return b3native::online::addr_short(e); }
// the routers' addresses, looked up once (in a thread: a name lookup may take seconds); false while not yet known
bool dht_bootstrap(std::vector<b3native::online::Addr>* out) {
    static const bool priv = [] {   // (checks: a local stand-in DHT, its endpoints on this machine)
        const char* e = std::getenv("B3NATIVE_ONLINE_DHT_PRIVATE");
        const bool on = e && *e == '1';
        dhtns::allow_private_for_checks(on);
        if (on) std::fprintf(stderr, "[online-host] dht: private and loopback endpoints taken (B3NATIVE_ONLINE_DHT_PRIVATE: checks)\n");
        return on;
    }();
    (void)priv;
    DhtState& s = dht_state();
    std::lock_guard<std::mutex> lk(s.m);
    if (s.resolved) {
        *out = s.boot;
        // netstep7 (the hotspot report): the nodes that answered this session first (a walk that starts from the
        // routers alone, four of them, ends at once when they do not answer: one presence announce had found 39)
        if (!g_live_nodes.empty()) *out = dhtns::merge_nodes(g_live_nodes, *out);
        return true;
    }
    if (!s.resolving && b3native::online::LinkEnd::now_ms() >= s.retry_at) {
        s.resolving = true;
        if (s.th.joinable()) s.th.join();
        s.th = std::thread([] {
            std::vector<b3native::online::Addr> b;
            if (const char* o = std::getenv("B3NATIVE_ONLINE_DHT_BOOT"); o && *o) {
                std::string t = o;
                for (std::size_t a = 0; a < t.size();) {
                    const std::size_t c = std::min(t.find(',', a), t.size());
                    b3native::online::Addr ep;   // (IPv6 step f1: "a.b.c.d[:port]" or "[v6][:port]")
                    if (b3native::online::parse_addr(t.substr(a, c - a), 6881, &ep)) b.push_back(ep);
                    a = c + 1;
                }
            } else {
                // netstack (2026-12-13): the nodes that answered in earlier runs first (dht.h kNodeCacheFile), then the
                // routers (four: a walk no longer hangs on the routers alone)
                std::size_t cached = 0;
                {
                    std::ifstream f(my_key_dir() / dhtns::kNodeCacheFile, std::ios::binary);
                    if (f) {
                        const std::string t((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                        b = dhtns::parse_node_cache(t.substr(0, 8192));
                        cached = b.size();
                    }
                }
                const std::vector<dhtns::Router> routers = dhtns::bootstrap_routers();   // (a copy: nothing static read after a lookup)
                for (const dhtns::Router& r : routers) {
                    std::uint32_t ip = 0;
                    const bool got = b3native::stun::resolve_ipv4(r.host, &ip);
                    if (dht_state().quitting) return;   // (quitting meanwhile: the statics may be gone -- nothing more done)
                    if (got) b.push_back(b3native::online::Addr::v4(ip, r.port));
                    b3native::online::Addr a6;   // (IPv6 step f2: its IPv6 address too -- a walk without IPv6 skips it)
                    const bool got6 = b3native::stun::resolve_ipv6(r.host, &a6);
                    if (dht_state().quitting) return;
                    if (got6) b.push_back(b3native::online::with_port(a6, r.port));
                }
                std::fprintf(stderr, "[online-host] dht: %zu node(s) from earlier runs\n", cached);
            }
            if (dht_state().quitting) return;
            DhtState& st = dht_state();
            std::lock_guard<std::mutex> l2(st.m);
            st.boot = b;
            if (b.empty()) {   // (nothing found -- no network or DNS yet: not final -- the run's DHT would stay dead -- asked again)
                st.resolving = false;
                const std::uint64_t t = b3native::online::LinkEnd::now_ms();
                st.retry_at = st.retry.failed(t);
                std::fprintf(stderr, "[online-host] dht: no bootstrap node or router found: asked again in %llu s\n", static_cast<unsigned long long>((st.retry_at - t) / 1000));
                return;
            }
            st.retry.worked();
            st.resolved = true;
            std::fprintf(stderr, "[online-host] dht: %zu bootstrap node(s) and router(s)\n", b.size());
        });
    }
    return false;
}
dhtns::Lookup::Send dht_sender() {
    return [](const b3native::online::Addr& to, const std::string& d) {
        if (dht_log_on()) std::fprintf(stderr, "[online-host] dht: -> %s %s\n", ep_short(to).c_str(), d.find("announce_peer") != std::string::npos ? "announce_peer" : "get_peers");
        g_link.send_raw(to, d);
    };
}
void dht_make_self() {
    if (g_dht_self_made) return;
    b3native::online::secure_random(g_dht_self.data(), g_dht_self.size());   // (a fresh node id: nothing of the player in it)
    g_dht_self_made = true;
}
void dht_start_announce() {
    if (!dht_allowed() || b3native::online::joining() || !my_player_key()) return;
    g_announce_want = true;
    g_next_announce = 0;
}
// ---- public games (2026-12-12; public_games.h): an Anyone game announced under the public key while it is
// hosted, not started, in ONLINE; QUICK MATCH and FIND GAMES walk that key (and take friends hosting, the LAN's answers,
// and in checks B3NATIVE_ONLINE_PUBLIC_AT), probe the candidates (the link's signed 'W'), and pick
bool g_friends_only = false;    // (CREATE GAME's WHO CAN JOIN: Friends only)
dhtns::Lookup g_pub_announce, g_pub_find;
bool g_find_probed = false;   // (the last host lookup: an endpoint under its key was probed; online_find_probed)
std::vector<std::pair<std::string, std::string>> g_listed;   // (endpoint, fingerprint) by listed index
b3native::online::PublicFinder g_pub;
std::uint64_t g_next_pub_announce = 0;
bool g_pub_want = false;
// mods (2026-12-12): this copy's online mod set (b3mod online_mod_set: gameplay mods and data files; 0 none) and its names:
// in the hello, the probe's answer, a refusal's words
std::uint64_t g_online_mods = 0;
std::string g_online_mod_names;
bool g_online_tuned = false;          // (a live tuning edit this run: a set nobody else has)
std::string g_mods_refused;           // (a joiner refused for its mods: the host's names; "" none)
std::uint64_t g_text_parts = 0;   // twoplayer: what the language settings decide (native_play: online_set_text_identity)
std::string g_text_setting;        // ... this player's LANGUAGE and VOICES (a host says them when refusing another language)
int g_text_voices = 1;
std::function<std::uint64_t(const std::string&, int)> g_language_planner;   // ... another setting's text (language_plan.h)
std::string g_release;                // (this copy's release, "1.6": said to a copy of another version -- online_version.h)
std::string g_version_refused;        // (a joiner: its host runs another version: "newer|1.7" / "older|1.5"; "" none)
bool g_mods_refused_set = false;
std::uint64_t g_pub_lan_until = 0, g_pub_lan_next = 0;   // (NEARBY: the broadcasts' window, the next one)
std::uint64_t g_code_lan_next = 0;                       // (test 6: JOIN WITH CODE's next ask on the LAN)
unsigned g_beacon_said = 0, g_lan_answers_said = 0;      // (test 6's log lines: the beacon's 'W's, the LAN's answers, a few each)
unsigned g_lan_only_searches = 0;                        // (FIND GAMES' LAN asks every 3 s: logged the first two, then every 20th)
bool g_pub_quiet = false;
bool g_pub_dht_ = true;   // (the search walks the public key: ALL, QUICK MATCH)
bool public_listed() {
    const auto st = g_lobby.hosted_game();
    return st.any && !st.started && !g_friends_only && !b3native::online::joining() && my_player_key();
}
// this copy hosts a game now, made and not started, its "no new game" not set (the 'w' state: hosting from the game's making)
bool hosts_unstarted_game() {
    if (b3native::online::joining() || !g_link.is_open() || g_link.no_new_game()) return false;
    const auto st = g_lobby.hosted_game();
    return st.any && !st.started;
}
// the 'W' answer's game (players, size, open for this asker)
b3native::online::WhoGame my_who_game(const b3native::online::Key32& asker) {
    b3native::online::WhoGame g;
    const auto st = g_lobby.hosted_game();
    if (!st.any || b3native::online::joining()) return g;
    g.players = static_cast<std::uint8_t>(std::clamp(st.players, 0, 255));
    g.max = static_cast<std::uint8_t>(std::clamp(st.max, 0, 255));
    const bool friend_ok = !g_friends_only || (asker != b3native::online::Key32{} && my_friends().is_friend(asker));
    // (checks, --strict: B3NATIVE_ONLINE_TEST_FULL_OPEN=1 -- a full game answered as open, so a join reaches the lobby and
    //  its own refusal: pkgcheck step full)
    static const bool full_open = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_FULL_OPEN"); return e && *e == '1'; }();
    if (!st.started && (st.players < st.max || full_open) && friend_ok) g.flags |= b3native::online::WhoGame::kGameOpen;
    if (full_open && st.players >= st.max) g.max = static_cast<std::uint8_t>(std::clamp(st.players + 1, 0, 255));   // (the finder's own seats test passed too: the lobby, with the real seats, refuses)
    g.mods = g_online_mods;
    g.sysflags = static_cast<std::uint32_t>(st.sysflags);
    for (std::size_t a = 0; a < st.params.size() && g.params.size() < 12;) {   // ("n,n,...,": the game's own numbers)
        const std::size_t b = std::min(st.params.find(',', a), st.params.size());
        if (b > a) g.params.push_back(static_cast<std::int32_t>(std::strtol(st.params.substr(a, b - a).c_str(), nullptr, 10)));
        a = b + 1;
    }
    return g;
}
void public_answered(const b3native::online::Addr& ep, const b3native::online::LinkEnd::Config::WhoAnswer& w) {
    if (!g_pub.running()) return;
    b3native::online::PublicGame g;
    g.key = w.key;
    g.name = w.name;
    g.number = w.number;
    g.state = w.state;
    g.game = w.game;
    g.ping_ms = w.rtt_ms;
    if (g_pub_lan_until && !g_pub.probed(ep)) g_pub.answered_lan(ep, g);   // (NEARBY's: the link checked its nonce)
    else g_pub.answered(ep, g);
}
// NEARBY: a hosting copy's beacon (0.0.0.0:kBeaconPort, while it hosts in ONLINE) takes the LAN's 'W' and answers from its
// link; a search with NEARBY broadcasts one at once and again after 1 and 2 s
// (checks, --strict: B3NATIVE_ONLINE_BEACON_PORT another one, so two sets of check copies on one machine do not meet)
const std::uint16_t kBeaconPort = [] {
    const char* e = std::getenv("B3NATIVE_ONLINE_BEACON_PORT");
    const int p = e && *e ? std::atoi(e) : 0;
    return static_cast<std::uint16_t>(p > 0 && p < 65536 ? p : 47199);
}();
b3native::online::UdpSock g_beacon;
void beacon_tick() {
    // (twoplayer: TWO-PLAYER MODES' host waiting too -- a friend on this network finds it by its code)
    const bool tp_hosting = g_pair && g_pair->host_role() && g_pair->state() != b3native::online::TwoPlayerPairing::kGo;
    const bool host = (g_lobby.hosted_game().any || tp_hosting) && !b3native::online::joining() &&
                      b3native::online::in_online_section() && g_link.is_open();
    if (host && !g_beacon.is_open()) {
        if (g_beacon.open(kBeaconPort, false)) std::fprintf(stderr, "[online-host] public: the LAN beacon open (port %u)\n", kBeaconPort);
    } else if (!host && g_beacon.is_open()) {
        g_beacon.close();
    }
    if (!g_beacon.is_open()) return;
    std::uint32_t ip; std::uint16_t port; std::string d;
    for (int n = 0; n < 16 && g_beacon.recv(&ip, &port, &d); ++n) {
        if (d.empty() || d[0] != 'W') continue;
        const bool lan = b3native::online::private_v4(ip) || (ip >> 24) == 127;
        if (g_beacon_said < 12) {   // (test 6: whether the LAN's asks reach this host at all)
            ++g_beacon_said;
            std::fprintf(stderr, "[online-host] public: the LAN beacon: a 'W' from %s%s\n", ep_short(b3native::online::Addr::v4(ip, port)).c_str(),
                         lan ? " (answered from the link)" : " (not a LAN address: not answered)");
        }
        if (lan) g_link.answer_who(b3native::online::Addr::v4(ip, port), d);
    }
}
// test 6: the LAN asked -- 255.255.255.255 and each network's own broadcast (Windows sends the first out of one adapter
// only, with WSL / Hyper-V's not always the Wi-Fi); B3NATIVE_ONLINE_LAN_AT (checks): one address in place of them
void lan_ask(const char* why, bool say, const b3native::online::CodeSecret* code = nullptr) {
    const char* to = std::getenv("B3NATIVE_ONLINE_LAN_AT");
    std::vector<std::uint32_t> at;
    std::uint16_t port = kBeaconPort;
    if (to && *to) {
        std::uint32_t ip = 0;
        if (b3native::online::parse_endpoint(to, kBeaconPort, &ip, &port)) at.push_back(ip);
    } else {
        at.push_back(0xFFFFFFFFu);
        for (std::uint32_t b : b3native::online::lan_broadcasts()) at.push_back(b);
    }
    g_link.probe_lan(at, port, code);
    if (!say) return;
    std::string list;
    for (std::uint32_t ip : at) list += (list.empty() ? "" : ", ") + std::to_string(ip >> 24) + "." + std::to_string(ip >> 16 & 255) + "." + std::to_string(ip >> 8 & 255) + "." + std::to_string(ip & 255);
    std::fprintf(stderr, "[online-host] public: %s: the LAN asked on %s (port %u)\n", why, list.c_str(), port);
}

// ---- rendezvous (2026-12-12): a host behind a router that drops a stranger's first packet. The joiner announces its own
// link endpoint under the code's rendezvous key (dht.h rendezvous_hash) as it looks the host up; the hosting copy walks that
// key (every 5 s for a minute after its game is made, then every 15 s while it has free seats; each walk from the nodes the
// last one found closest) and probes each new joiner endpoint back (a signed 'W', 3 times a second apart; 16 a game, 2 a
// second), so both sides have sent first and each router lets the other's packets in
dhtns::Lookup g_rv_announce, g_rv_find;
std::vector<b3native::online::Addr> g_rv_nodes;   // (the last walk's closest nodes: the next walk starts there)
std::uint64_t g_rv_since = 0, g_rv_next = 0, g_rv_last_probe = 0;
std::vector<b3native::online::rv::Probe> g_rv_probes;   // (this game's joiners found: online_rv.h -- at most 16, probed again later)
void rendezvous_tick(std::uint64_t now) {
    namespace on = b3native::online;
    static const bool off = [] { const char* e = std::getenv("B3NATIVE_ONLINE_RV"); return e && *e == '0'; }();   // (checks: rendezvous off)
    if (!dht_allowed() || off) return;
    g_rv_announce.tick(now);
    const auto st = g_lobby.hosted_game();
    const bool hosting = st.any && !st.started && st.players < st.max && !on::joining() && my_player_key();
    if (!hosting) { g_rv_since = 0; g_rv_probes.clear(); g_rv_find = dhtns::Lookup{}; return; }
    if (!g_rv_since) { g_rv_since = now; g_rv_next = now + 3000; }   // (the first walk once the game's own announce is out)
    if (now >= g_rv_next && !g_rv_find.running()) {
        std::vector<b3native::online::Addr> boot = g_rv_nodes;
        if (boot.empty() && !dht_bootstrap(&boot)) return;
        dht_make_self();
        dhtns::Lookup::Config c;
        c.self = g_dht_self;
        b3native::online::CodeSecret sec;
        if (!my_code_secret(&sec)) return;   // (this player's code or its secret still being made: the walk at the next tick)
        c.target = dhtns::rendezvous_hash(sec);
        c.bootstrap = boot;
        c.own = g_own_outside4; c.own6 = g_own_outside6;   // (endpoints at this network's own outside addresses: last)
        c.v6 = g_link.has_v6();   // (IPv6 step f2: BEP 32, both families)
        c.deadline_ms = 4000;
        g_rv_find = dhtns::Lookup{};
        g_rv_find.start(c, now, dht_sender());
        g_rv_next = now + (now - g_rv_since < dhtns::kRvFirstForMs ? dhtns::kRvWalkFirstMs : dhtns::kRvWalkMs);   // (dht.h: a joiner's search outlasts it)
    }
    const bool was = g_rv_find.running();
    g_rv_find.tick(now);
    if (was && g_rv_find.done()) {
        static const bool say = [] { const char* e = std::getenv("B3NATIVE_ONLINE_DHT_LOG"); return e && *e == '1'; }();
        if (say) std::fprintf(stderr, "[online-host] rendezvous: walk over: %zu replies, %zu joiner(s) under the code, %zu left out (untrusted)\n",
                              static_cast<std::size_t>(g_rv_find.replies()), g_rv_find.ranked_peers().size(), g_rv_find.untrusted_peers());
        const auto near = g_rv_find.closest_answered_endpoints(8);
        if (!near.empty()) g_rv_nodes = near;
        // (the test 6: trusted ones only -- dht.h ranked_peers -- and at most 4 new a walk, most reported first: a
        // node handing out made-up values can no longer have this copy probe strangers)
        std::size_t added = 0;
        for (const auto& [e, n] : g_rv_find.ranked_peers()) {
            if (added >= 4 || !dhtns::usable(e)) continue;
            const auto noted = b3native::online::rv::note(g_rv_probes, e, now);   // (new, or back after its probes expired)
            if (noted == b3native::online::rv::Noted::kNone) continue;
            ++added;
            std::fprintf(stderr, "[online-host] rendezvous: a joiner at %s: probed back%s\n", ep_short(e).c_str(),
                         noted == b3native::online::rv::Noted::kAgain ? " again (its last probes long expired)" : "");
        }
    }
    if (b3native::online::rv::Probe* p = b3native::online::rv::due(g_rv_probes, now, g_rv_last_probe)) {   // (2 a second at most)
        b3native::online::CodeSecret mine;   // (the probe back proves this host knows its own code: the joiner looks for it)
        g_link.probe(p->ep, true, my_code_secret(&mine) ? &mine : nullptr);
        b3native::online::rv::sent(*p, now);
        g_rv_last_probe = now;
    }
}

// ---- the b3-lobby Worker (services/b3-lobby README "Client spec"; lobby_client.h): a second source of public games
// next to the DHT, off unless B3NATIVE_ONLINE_LOBBY_URL names it (until it is deployed). A host's open Anyone game
// announced (signed with the player key; re-announced as the answer says, 60 s; withdrawn when it starts, fills or
// closes); QUICK MATCH / FIND GAMES' ALL ask its list once, its entries candidates probed as the DHT's are. Every failure
// is silent: the DHT goes on alone. In checks (--strict) B3NATIVE_ONLINE_LOBBY_TEST_IP="<public>=<real>": a host says
// it is <public> (X-Test-Client-IP, to a local `wrangler dev` only) and a search reads <public> as <real>.
namespace lobbysvc {
namespace lb = b3native::online::lobby;
struct Pending {
    std::mutex m;
    bool done = false;
    lb::HttpResult r;
};
// 1.6.0 (the Worker deployed, 2026-12-16): the list's address built in (kDefaultUrl, filled once it is deployed);
// launcher.ini's online_lobby (native_play --online-lobby) or B3NATIVE_ONLINE_LOBBY_URL in its place; "off" none
constexpr const char* kDefaultUrl = "https://b3-lobby.b3native.workers.dev";
std::string base_url() {
    static const std::string u = [] {
        const char* e = std::getenv("B3NATIVE_ONLINE_LOBBY_URL");
        std::string s = e ? e : kDefaultUrl;
        if (s == "off" || s == "0") s.clear();
        while (!s.empty() && s.back() == '/') s.pop_back();
        return s;
    }();
    return u;
}
std::pair<std::string, std::uint32_t> test_ip() {   // (<public> as text, <real>)
    static const std::pair<std::string, std::uint32_t> t = [] {
        const char* e = std::getenv("B3NATIVE_ONLINE_LOBBY_TEST_IP");
        std::string s = e ? e : "";
        const std::size_t eq = s.find('=');
        std::uint32_t real = 0;
        std::uint16_t port;
        if (eq == std::string::npos || !b3native::online::parse_endpoint(s.substr(eq + 1), 1, &real, &port)) return std::pair<std::string, std::uint32_t>{};
        return std::pair<std::string, std::uint32_t>{s.substr(0, eq), real};
    }();
    return t;
}
std::shared_ptr<Pending> send(const std::string& method, const std::string& path, const std::string& body, int timeout_ms) {
    auto p = std::make_shared<Pending>();
    std::thread([p, method, url = base_url() + path, body, timeout_ms, tip = test_ip().first] {
        lb::HttpResult r = lb::http_request(method, url, body, timeout_ms, tip);
        std::lock_guard<std::mutex> l(p->m);
        p->r = std::move(r);
        p->done = true;
    }).detach();
    return p;
}
bool take(std::shared_ptr<Pending>& p, lb::HttpResult* out) {   // a request's answer once it is in (p reset)
    if (!p) return false;
    // (an owner of its own, made before the lock and gone after it: p may be the last reference -- the request's thread
    //  has ended -- and p.reset() under the lock freed the mutex the lock_guard then unlocked)
    const std::shared_ptr<Pending> keep = p;
    std::lock_guard<std::mutex> l(keep->m);
    if (!keep->done) return false;
    *out = std::move(keep->r);
    p.reset();
    return true;
}
std::string how(const lb::HttpResult& r) {   // the log's words for a request's path (the Worker's address: its first two numbers)
    std::string a = r.remote;
    const std::size_t d = a.find('.'), d2 = d == std::string::npos ? d : a.find('.', d + 1);
    if (d2 != std::string::npos) a = a.substr(0, d2) + ".x.x";
    else if (a.find(':') != std::string::npos) a = "IPv6 " + a.substr(0, a.find(':')) + ":...";
    return (a.empty() ? std::string("an unknown address") : a) + (r.ipv4_forced ? ", IPv4 forced" : ", IPv4 not forced (this system lacks it)");
}
std::string why(const lb::HttpResult& r) {
    if (!r.ok) return r.error;
    const std::string e = lb::json_string(r.body, "error");
    return "status " + std::to_string(r.status) + (e.empty() ? std::string() : " (" + e + ")");
}
// the host's side
std::shared_ptr<Pending> g_host_req;
// ONLINE left with an announce under way: the withdrawal owed once it is back (online_retry.h OwedWithdraw)
std::shared_ptr<Pending> g_owed_announce, g_owed_req;
b3native::online::retry::OwedWithdraw g_owed;
bool g_listed = false, g_withdrawing = false, g_off = false, g_clock_retried = false;
int g_fails = 0, g_players = -1, g_max = -1;
std::uint64_t g_next = 0, g_last_sent = 0, g_last_ts = 0;
long long g_skew = 0;   // (the Worker's clock less this one's, seconds: a 'clock' answer's server_time)
std::uint64_t ts_now() {
    std::uint64_t t = static_cast<std::uint64_t>(static_cast<long long>(std::time(nullptr)) + g_skew);
    if (t <= g_last_ts) t = g_last_ts + 1;   // (a ts not newer than this key's last is refused: stale_ts)
    return g_last_ts = t;
}
void announce(const b3native::online::Lobby::GameStatus& st, std::uint64_t now) {
    lb::Announce a;
    a.compat = b3native::online::kOnlineCompat;
    a.port = g_link.port();   // (a router's mapping keeps the number: port_map.h open_ports)
    a.players = static_cast<std::uint8_t>(std::clamp(st.players, 0, 8));
    a.max = static_cast<std::uint8_t>(std::clamp(st.max, 1, 8));
    a.joinable = st.players < st.max;
    a.mods = g_online_mods;
    a.name = my_player_name();
    a.number = g_my_key.number == b3native::online::PlayerKey::kNoNumber ? 0 : g_my_key.number;
    a.pub = g_my_key.pub;
    a.ts = ts_now();
    const std::string bytes = lb::announce_bytes(a);
    if (bytes.empty()) {   // (a name the lobby cannot take: no announce this visit)
        std::fprintf(stderr, "[online-host] lobby: not announced (the name is not 1..15 Latin-1 characters)\n");
        g_off = true;
        return;
    }
    std::array<std::uint8_t, 64> sig{};
    b3launcher::sign::ed25519_sign(g_my_key.seed.data(), bytes.data(), bytes.size(), sig.data());
    g_host_req = send("POST", "/v1/announce", lb::announce_json(a, sig), 10000);
    g_owed.cancel();   // (this announce's entry replaces the old one)
    g_owed_announce.reset();
    g_owed_req.reset();   // (an owed withdrawal's answer still to come: never taken for a later one's)
    g_withdrawing = false;
    g_players = st.players;
    g_max = st.max;
    g_last_sent = now;
}
std::shared_ptr<Pending> withdraw_send() {
    const std::uint64_t ts = ts_now();
    const std::string bytes = lb::withdraw_bytes(1, b3native::online::kOnlineCompat, ts, g_my_key.pub);
    std::array<std::uint8_t, 64> sig{};
    b3launcher::sign::ed25519_sign(g_my_key.seed.data(), bytes.data(), bytes.size(), sig.data());
    return send("POST", "/v1/withdraw", lb::withdraw_json(1, b3native::online::kOnlineCompat, ts, g_my_key.pub, sig), 10000);
}
void owed_tick(std::uint64_t now) {   // (each service, in ONLINE or not)
    if (!g_owed.owed) return;
    lb::HttpResult r;
    if (g_owed_announce) { if (take(g_owed_announce, &r)) g_owed.request_back(r.ok && r.status == 200, now); return; }
    if (g_owed_req) {
        if (!take(g_owed_req, &r)) return;
        const long long after = r.ok && r.status == 429 ? (r.retry_after > 0 ? r.retry_after : 10) : 60;
        g_owed.answered(r.ok && r.status == 200, now + static_cast<std::uint64_t>(std::clamp(after, 1LL, 600LL)) * 1000);
        std::fprintf(stderr, "[online-host] lobby: the withdrawal owed since ONLINE was left: %s\n",
                     r.ok && r.status == 200 ? "withdrawn" : g_owed.owed ? "refused, again later" : "given up (its entry runs out)");
        return;
    }
    if (g_owed.due(now)) g_owed_req = withdraw_send();
}
void withdraw(std::uint64_t now) {
    g_host_req = withdraw_send();
    g_withdrawing = true;
    g_listed = false;
    g_last_sent = now;
}
void host_tick(std::uint64_t now) {
    if (base_url().empty() || !my_player_key()) return;
    lb::HttpResult r;
    if (take(g_host_req, &r)) {
        const char* what = g_withdrawing ? "withdraw" : "announce";
        if (r.ok && r.status == 200) {
            g_fails = 0;
            g_clock_retried = false;
            if (!g_withdrawing) {
                g_listed = true;
                g_next = now + static_cast<std::uint64_t>(std::clamp(lb::json_int(r.body, "reannounce", 60), 10LL, 600LL)) * 1000;
                std::fprintf(stderr, "[online-host] lobby: announced (listed: %s; via %s)\n", r.body.find("\"listed\":true") != std::string::npos ? "yes" : "no",
                             how(r).c_str());
            } else {
                std::fprintf(stderr, "[online-host] lobby: withdrawn (via %s)\n", how(r).c_str());
            }
        } else if (r.ok && r.status == 400 && lb::json_string(r.body, "error") == "clock" && !g_clock_retried) {
            g_clock_retried = true;   // (once, with the Worker's time)
            g_skew = lb::json_int(r.body, "server_time", static_cast<long long>(std::time(nullptr))) - static_cast<long long>(std::time(nullptr));
            g_last_ts = 0;
            g_next = now;
            std::fprintf(stderr, "[online-host] lobby: %s: the clocks differ by %lld s: again\n", what, g_skew);
            if (g_withdrawing) g_listed = true;   // (the withdraw sent again)
        } else if (r.ok && r.status == 429) {   // (1 announce or withdraw in 10 s an address: again after Retry-After)
            const long long after = r.retry_after > 0 ? r.retry_after : lb::json_int(r.body, "retry_after", 10);
            g_next = now + static_cast<std::uint64_t>(std::clamp(after, 1LL, 3600LL)) * 1000;
            if (g_withdrawing) g_listed = true;   // (the withdraw sent again then)
            std::fprintf(stderr, "[online-host] lobby: %s: too soon: again in %lld s\n", what, after);
        } else {
            ++g_fails;
            g_next = now + 60000;
            std::fprintf(stderr, "[online-host] lobby: %s failed: %s (via %s)%s\n", what, why(r).c_str(), how(r).c_str(),
                         g_fails >= 3 ? "; the lobby left alone for this ONLINE visit" : "");
            if (g_fails >= 3) g_off = true;
            if (g_withdrawing) g_listed = !g_off;   // (sent again at the next interval; given up: its entry runs out in 150 s)
        }
    }
    if (g_host_req || g_off) return;
    const auto st = g_lobby.hosted_game();
    const bool open = public_listed() && st.players < st.max;
    if (open) {
        const bool changed = st.players != g_players || st.max != g_max;
        if (now >= g_next || (g_listed && changed && now - g_last_sent >= 10000)) announce(st, now);
    } else if (g_listed && (!g_withdrawing || now >= g_next)) {
        withdraw(now);   // (the race starts, the room fills or closes; a refused withdraw again at its time)
    } else if (!g_listed && !g_fails) {   // (listed and its withdraw refused: not before its time -- else every frame, a storm)
        g_next = 0;   // (open again: announced at once)
    }
}
// leaving ONLINE: withdrawn (the answer not waited for), the state cleared
void leave() {
    const bool announcing = g_host_req && !g_withdrawing;   // (its entry listed once it lands, after this leave)
    if (!base_url().empty() && (g_listed || announcing) && !g_off && my_player_key()) {
        if (!g_host_req) withdraw(b3native::online::LinkEnd::now_ms());
        else if (announcing) { g_owed.arm(); g_owed_announce = g_host_req; g_owed_req.reset(); }
        std::fprintf(stderr, "[online-host] lobby: leaving ONLINE: %s\n", announcing ? "withdrawn once its announce is back" : "withdrawn");
    }
    g_host_req.reset();
    g_listed = g_withdrawing = g_off = g_clock_retried = false;
    g_fails = 0;
    g_players = g_max = -1;
    g_next = g_last_sent = 0;
}
// a search's list (QUICK MATCH, FIND GAMES' ALL): asked once as it starts (at most once in 2 s), 3 s to answer
std::shared_ptr<Pending> g_list_req;
std::uint64_t g_list_at = 0;
std::uint64_t g_list_due = 0;   // (QUICK MATCH's last look: a fetch it asked too soon after the last one, sent at its time)
bool g_list_off = false;
int g_list_fails = 0;
void list_start(std::uint64_t now) {
    g_list_req.reset();
    g_list_due = 0;
    if (base_url().empty() || g_list_off || (g_list_at && now - g_list_at < 2000)) return;
    g_list_at = now;
    g_list_req = send("GET", "/v1/games?compat=" + std::to_string(b3native::online::kOnlineCompat), std::string(), 3000);
}
// the last look's fetch when list_start left it out (once in 2 s): sent once those 2 s are over, pending till then
void list_wait_its_time(std::uint64_t now) {
    if (g_list_req || base_url().empty() || g_list_off || !g_list_at || now - g_list_at >= 2000) return;
    g_list_due = g_list_at + 2000;
}
bool list_pending() { return g_list_req != nullptr || g_list_due != 0; }
void list_tick() {
    if (g_list_due && b3native::online::LinkEnd::now_ms() >= g_list_due) list_start(b3native::online::LinkEnd::now_ms());
    lb::HttpResult r;
    if (!take(g_list_req, &r)) return;
    std::vector<lb::Listed> games;
    if (!r.ok || r.status != 200 || !lb::parse_list(r.body, &games)) {
        std::fprintf(stderr, "[online-host] lobby: no list: %s (via %s)%s\n", why(r).c_str(), how(r).c_str(),
                     ++g_list_fails >= 3 ? "; the lobby left alone for this ONLINE visit" : "");
        if (g_list_fails >= 3) g_list_off = true;
        return;
    }
    g_list_fails = 0;
    std::size_t added = 0;
    for (const lb::Listed& g : games) {
        b3native::online::Addr e = b3native::online::Addr::v4(g.ip, g.port);
        const auto t = test_ip();
        std::uint32_t pub_ip = 0;
        std::uint16_t pp;
        if (!t.first.empty() && b3native::online::parse_endpoint(t.first, 1, &pub_ip, &pp) && pub_ip == g.ip) e = b3native::online::Addr::v4(t.second, e.port);   // (checks)
        else if (!dhtns::public_unicast(g.ip)) continue;
        if (g.pub == g_my_key.pub) continue;   // (this player's own game)
        b3native::online::Key32 k;
        std::copy(g.pub.begin(), g.pub.end(), k.begin());
        g_pub.add(e, b3native::online::PublicGame::kFromLobby, &k);
        ++added;
    }
    std::fprintf(stderr, "[online-host] lobby: the list: %zu games, %zu candidates (via %s)\n", games.size(), added, how(r).c_str());
    if (dht_log_on()) std::fprintf(stderr, "[online-host] lobby: the list's answer: %s\n", b3native::online::shorten_ips(r.body.substr(0, 400)).c_str());
}
void list_leave() {
    g_list_req.reset();
    g_list_at = 0;
    g_list_off = false;
    g_list_fails = 0;
}
}  // namespace lobbysvc

// a search's probes (the DHT or not: friends, the LAN, the checks' endpoints need no walk), each tick in ONLINE
void public_tick() {
    beacon_tick();
    rendezvous_tick(b3native::online::LinkEnd::now_ms());
    lobbysvc::host_tick(b3native::online::LinkEnd::now_ms());
    lobbysvc::list_tick();
    if (g_finder.state() == dhtns::HostFinder::kRunning && !g_pub_want) {   // test 6: JOIN WITH CODE asks the LAN too (every 2 s while it looks)
        const std::uint64_t t = b3native::online::LinkEnd::now_ms();
        if (t >= g_code_lan_next && find_secret()) { lan_ask("JOIN WITH CODE", g_code_lan_next == 0, &g_find_secret); g_code_lan_next = t + 2000; }
    }
    if (!g_pub_want) return;
    const std::uint64_t now = b3native::online::LinkEnd::now_ms();
    if (g_pub_lan_until && now >= g_pub_lan_next && now < g_pub_lan_until) {   // NEARBY: the LAN asked (3 times, a second apart)
        lan_ask("NEARBY", g_pub_lan_next == 0 && !g_pub_quiet);
        g_pub_lan_next = now + 1000;
    }
    // (the walk counts as over only once NEARBY's answers have had their time: the LAN's broadcasts and half a second more)
    const bool walk_done = (!dht_allowed() || !g_pub_dht_ || g_pub_find.done()) && (!g_pub_lan_until || now >= g_pub_lan_until + 500) &&
                           !lobbysvc::list_pending();   // (and the lobby's list in, or given up)
    if (dht_allowed() && g_pub_dht_) g_pub_find.tick(now);
    g_pub.tick(g_pub_find.ranked_peers(), walk_done, now, [](const b3native::online::Addr& e) {
        if (dht_log_on()) std::fprintf(stderr, "[online-host] public: probe -> %s\n", ep_short(e).c_str());
        g_link.probe(e, true);   // (signed: a Friends only host says whether this player would be taken)
    });
    if (!g_pub.running()) {
        g_pub_want = false;
        g_pub_lan_until = 0;
        std::size_t open = 0;
        for (const auto& g : g_pub.games()) open += g.joinable(g_online_mods);
        if (!g_pub_quiet || !g_pub.games().empty())
        std::fprintf(stderr, "[online-host] public: search over: %zu candidates, %zu probed, %zu answered, %zu open%s\n", g_pub.candidates(),
                     g_pub.probes_sent(), g_pub.games().size(), open,
                     !dht_allowed() ? "" : !g_pub_dht_ ? " (no walk: a NEARBY / FRIENDS search)"
                     : (" (the walk: " + std::to_string(g_pub_find.queries_sent()) + " queries, " + std::to_string(g_pub_find.replies()) + " replies)").c_str());
    }
}

// a datagram on the link's socket for the DHT (a node's reply)
void dht_receive(const b3native::online::Addr& from, const std::string& d) {   // (either family: IPv6 step f2)
    const std::uint64_t now = b3native::online::LinkEnd::now_ms();
    for (dhtns::Lookup* l : {&g_announce, &g_find, &g_presence, &g_status, &g_recheck, &g_pub_announce, &g_pub_find, &g_rv_announce, &g_rv_find})
        if (l->receive(from, d, now)) {
            // (the test 6: this network's outside address, as the nodes see it -- endpoints there ranked last)
            // (one per family: replies of both families alternating no longer flip it, and each is said once a change)
            if (const b3native::online::Addr a = l->seen_as(); !a.unspecified() && a != (a.is_v4() ? g_own_outside4 : g_own_outside6)) {
                (a.is_v4() ? g_own_outside4 : g_own_outside6) = a;
                std::fprintf(stderr, "[online-host] dht: this network's outside address as the DHT sees it: %s\n", ep_short(a).c_str());
            }
            return;
        }
}
// netstack (2026-12-13): each finished walk's closest answering nodes kept for the next run (dht.h kNodeCacheFile: merged
// newest first, written when it changed, at most once a minute); checks' stand-in DHTs (B3NATIVE_ONLINE_DHT_BOOT) not kept
void dht_keep_nodes(std::uint64_t now) {
    std::vector<b3native::online::Addr>& kept = g_live_nodes;   // (netstep7: kept for this session's walks too, dht_bootstrap)
    static std::map<const dhtns::Lookup*, std::size_t> seen;   // (each walk's replies when last taken)
    static std::uint64_t next_save = 0;
    static bool dirty = false;
    if (const char* o = std::getenv("B3NATIVE_ONLINE_DHT_BOOT"); o && *o) return;
    for (const dhtns::Lookup* l : {&g_announce, &g_find, &g_presence, &g_status, &g_pub_announce, &g_pub_find, &g_rv_announce, &g_rv_find}) {
        if (!l->done() || seen[l] == l->replies()) continue;
        seen[l] = l->replies();
        const std::vector<b3native::online::Addr> fresh = l->closest_answered_endpoints(16);
        if (fresh.empty()) continue;
        kept = dhtns::merge_nodes(fresh, kept);
        dirty = true;
    }
    if (!dirty || now < next_save) return;
    std::ofstream f(my_key_dir() / dhtns::kNodeCacheFile, std::ios::binary | std::ios::trunc);
    if (f) f << dhtns::node_cache_text(kept);
    dirty = false;
    next_save = now + 60000;
}
// JOIN WITH CODE's rendezvous: this joiner's own endpoint under the code's rendezvous key, once, as the walk starts (the
// code's secret made); the host walks that key and probes the joiner back
void find_rendezvous_start(const std::vector<b3native::online::Addr>& boot) {
    dht_make_self();
    dhtns::Lookup::Config rc;
    rc.self = g_dht_self;
    rc.target = dhtns::rendezvous_hash(g_find_secret);
    rc.bootstrap = boot;
    rc.own = g_own_outside4; rc.own6 = g_own_outside6;   // (endpoints at this network's own outside addresses: last)
    rc.v6 = g_link.has_v6();   // (IPv6 step f2: BEP 32, both families)
    rc.announce = true;
    rc.deadline_ms = dhtns::kRvAnnounceMs;   // (dht.h: the search outlasts it plus the host's slowest cycle)
    rc.port = g_link.port();
    rc.implied_port = true;
    g_rv_announce = dhtns::Lookup{};
    g_rv_announce.start(rc, b3native::online::LinkEnd::now_ms(), dht_sender());
}
void dht_tick() {
    const std::uint64_t now = b3native::online::LinkEnd::now_ms();
    dht_keep_nodes(now);
    if (!dht_allowed()) {   // (no DHT walk; a long code's probes, which need none, go on)
        g_announce_want = false;
        if (!(g_find.done() && g_find_want && b3native::online::in_online_section())) {
            g_find_want = false;
            if (g_finder.state() == dhtns::HostFinder::kRunning) g_finder = dhtns::HostFinder{};
            return;
        }
    }
    std::vector<b3native::online::Addr> boot;
    if ((g_announce_want && now >= g_next_announce && !g_announce.running()) || (g_find_want && !g_find.running() && !g_find.done())) {
        if (dht_bootstrap(&boot)) {
            dht_make_self();
            b3native::online::ShortCode code;
            b3native::online::CodeSecret sec;
            if (g_announce_want && now >= g_next_announce && !g_announce.running() && my_short_code(&code) && my_code_secret(&sec)) {   // (the code and its secret made)
                dhtns::Lookup::Config c;
                c.self = g_dht_self;
                c.target = dhtns::infohash_for(sec);
                c.bootstrap = boot;
                c.own = g_own_outside4; c.own6 = g_own_outside6;   // (endpoints at this network's own outside addresses: last)
                c.v6 = g_link.has_v6();   // (IPv6 step f2: BEP 32, both families)
                c.announce = true;
                c.deadline_ms = 15000;   // (nobody waits for it)
                c.port = g_link.port();
                c.implied_port = true;
                g_announce.log = [](const std::string& t) { std::fprintf(stderr, "[online-host] dht: %s\n", t.c_str()); };
                g_announce.start(c, now, dht_sender());
                g_next_announce = now + 15 * 60 * 1000;
                std::fprintf(stderr, "[online-host] dht: announcing this game under the short code %s\n", b3native::online::code_for_log(b3native::online::short_code_text(code)).c_str());
            }
            if (g_find_want && !g_find.running() && !g_find.done() && find_secret()) {   // (the code's secret made)
                g_find_target = dhtns::infohash_for(g_find_secret);
                if (g_find_rv_pending) { g_find_rv_pending = false; find_rendezvous_start(boot); }
                dhtns::Lookup::Config c;
                c.self = g_dht_self;
                c.target = g_find_target;
                c.bootstrap = boot;
                c.own = g_own_outside4; c.own6 = g_own_outside6;   // (endpoints at this network's own outside addresses: last)
                c.v6 = g_link.has_v6();   // (IPv6 step f2: BEP 32, both families)
                g_find.start(c, now, dht_sender());
            }
        }
    }
    {   // public games: an Anyone game announced (every 15 minutes while listed); a search's walk
        std::vector<b3native::online::Addr> b3;
        const bool announce = public_listed() && now >= g_next_pub_announce && !g_pub_announce.running();
        const bool walk = g_pub_want && g_pub_dht_ && !g_pub_find.running() && !g_pub_find.done();
        if ((announce || walk) && dht_bootstrap(&b3)) {
            dht_make_self();
            dhtns::Lookup::Config c;
            c.self = g_dht_self;
            c.target = b3native::online::public_games_hash();
            c.vouch_values = dhtns::Lookup::kPublicVouch;   // (a key that holds many games: a lone node with many is believed)
            c.bootstrap = b3;
            c.own = g_own_outside4; c.own6 = g_own_outside6;   // (endpoints at this network's own outside addresses: last)
            c.v6 = g_link.has_v6();   // (IPv6 step f2: BEP 32, both families)
            if (announce) {
                c.announce = true;
                c.deadline_ms = 15000;
                c.port = g_link.port();
                c.implied_port = true;
                g_pub_announce.log = [](const std::string& t) { std::fprintf(stderr, "[online-host] dht: public: %s\n", t.c_str()); };
                g_pub_announce.start(c, now, dht_sender());
                g_next_pub_announce = now + 15 * 60 * 1000;
                std::fprintf(stderr, "[online-host] dht: announcing this game as a public game (Anyone)\n");
            }
            if (walk) {
                c.announce = false;
                g_pub_find.start(c, now, dht_sender());
            }
        }
        if (!public_listed()) g_next_pub_announce = 0;   // (listed again: announced at once)
        const bool was = g_pub_announce.running();
        g_pub_announce.tick(now);
        if (was && g_pub_announce.done()) {
            std::fprintf(stderr, "[online-host] dht: public announce over: %zu queries, %zu replies, %zu announces\n", g_pub_announce.queries_sent(),
                         g_pub_announce.replies(), g_pub_announce.announces_sent());
            if (g_pub_announce.announces_sent() == 0) g_next_pub_announce = g_pub_announce_retry.failed(now);
            else g_pub_announce_retry.worked();
        }
    }
    {   // FRIENDS: presence, friends looked up, pings
        std::vector<b3native::online::Addr> b2;
        const bool have = friends_want_dht(now) && dht_bootstrap(&b2);
        if (have) { dht_make_self(); g_dht_boot_seen = true; }
        friends_tick(now, have ? &b2 : nullptr);
    }
    const bool was_announcing = g_announce.running();
    g_announce.tick(now);
    if (dht_log_on() && (g_announce.running() || g_find.running())) {   // (a line every 2 s while a walk runs)
        static std::uint64_t next = 0;
        if (now >= next) {
            next = now + 2000;
            const dhtns::Lookup& l = g_announce.running() ? g_announce : g_find;
            std::fprintf(stderr, "[online-host] dht: %s: %zu queries, %zu replies, %zu endpoints\n", g_announce.running() ? "announce" : "lookup", l.queries_sent(), l.replies(),
                         l.ranked_peers().size());
        }
    }
    if (was_announcing && g_announce.done()) {
        std::fprintf(stderr, "[online-host] dht: announce over: %zu queries, %zu replies, %zu announces; %s\n", g_announce.queries_sent(), g_announce.replies(),
                     g_announce.announces_sent(), g_announce.summary().c_str());
        if (g_announce.announces_sent() == 0) {
            g_next_announce = g_announce_retry.failed(now);
            std::fprintf(stderr, "[online-host] dht: the announce reached no node: again in %llu s\n", static_cast<unsigned long long>((g_next_announce - now) / 1000));
        } else g_announce_retry.worked();
        if (const char* rc = std::getenv("B3NATIVE_ONLINE_DHT_RECHECK"); rc && *rc == '1') {   // (checks: does the entry come back?)
            std::vector<b3native::online::Addr> b2;
            if (dht_bootstrap(&b2)) {
                dhtns::Lookup::Config c;
                b3native::online::secure_random(c.self.data(), c.self.size());
                b3native::online::CodeSecret sec;
                my_code_secret(&sec);   // (made: the announce it checks was made with it)
                c.target = dhtns::infohash_for(sec);
                c.bootstrap = b2;
                c.own = g_own_outside4; c.own6 = g_own_outside6;   // (endpoints at this network's own outside addresses: last)
                c.v6 = g_link.has_v6();   // (IPv6 step f2: BEP 32, both families)
                g_recheck.start(c, now, dht_sender());
                std::fprintf(stderr, "[online-host] dht: re-check: the announce looked up from another node id\n");
            }
        }
    }
    {
        const bool was = g_recheck.running();
        g_recheck.tick(now);
        if (was && g_recheck.done()) {
            std::string counts;
            for (const auto& [e, n] : g_recheck.ranked_peers()) counts += " " + ep_short(e) + "x" + std::to_string(n);
            std::fprintf(stderr, "[online-host] dht: re-check over: %zu queries, %zu replies, %zu endpoints (%s);%s\n", g_recheck.queries_sent(),
                         g_recheck.replies(), g_recheck.ranked_peers().size(), g_recheck.summary().c_str(), counts.c_str());
        }
    }
    if (g_find_want) {
        g_find.tick(now);
        // netstep7 (the hotspot report): a walk that no node answered at all is walked again (twice, a second apart)
        // before the host counts as not found: a network that has just come up, or a router slow to answer
        if (g_find.done() && g_find.replies() == 0 && g_find_tries < 2 && now < g_find_started + 10000) {   // (within 10 s of the start:
                                                                                                          //  a silent DHT is not waited out three times)
            if (!g_find_retry_at) g_find_retry_at = now + 1000;
            if (now >= g_find_retry_at) {
                ++g_find_tries;
                g_find_retry_at = 0;
                g_find = dhtns::Lookup{};   // (dht_tick starts it again, from the bootstrap and this session's nodes)
                std::fprintf(stderr, "[online-host] dht: no node answered the lookup: walking again (%d of 2; %.1f s in)\n", g_find_tries,
                             double(now - g_find_started) / 1000.0);
            }
            return;
        }
        finder_answers_tick();   // (answers whose codes are made: to the finder)
        g_finder.tick(g_find, now, [](const b3native::online::Addr& e) {
            if (dht_log_on()) std::fprintf(stderr, "[online-host] dht: probe -> %s\n", ep_short(e).c_str());
            g_link.probe(e, true, find_secret() ? &g_find_secret : nullptr);   // (signed: a Friends only host says whether this player would be taken; item 8b: with the code's proof)
        });
        if (g_finder.state() == dhtns::HostFinder::kFound || g_finder.state() == dhtns::HostFinder::kNotFound || g_finder.state() == dhtns::HostFinder::kAmbiguous) {
            g_find_want = false;
            g_find_probed = g_finder.probes_sent() > 0;   // (kept: the finder may be reset before the UI asks)
            std::fprintf(stderr, "[online-host] dht: lookup over: %zu queries, %zu replies, %zu endpoints (%zu untrusted left out), %zu probed, %zu refused (%s): %s\n",
                         g_find.queries_sent(), g_find.replies(), g_find.ranked_peers().size(), g_find.untrusted_peers(), g_finder.probes_sent(), g_finder.refused(), g_find.summary().c_str(),
                         g_finder.state() == dhtns::HostFinder::kFound ? ("the host is " + ep_short(g_finder.host())).c_str() :
                         g_finder.state() == dhtns::HostFinder::kAmbiguous ? "more than one host answers this code (nothing joined)" : "not found");
            g_find_silent = g_finder.state() == dhtns::HostFinder::kNotFound && g_find.replies() == 0;   // (netstep7: the DHT never answered)
            if (g_find_silent)
                std::fprintf(stderr, "[online-host] dht: no node answered (%d walks, %.1f s): this network may block the DHT\n", g_find_tries + 1,
                             double(now - g_find_started) / 1000.0);
        }
    }
}
// ---- RECORDS (2026-12-12): this player's own online history. As the game reports a race to the lobby (`rank`,
// after its RESULTS), its finishers list is read [C CB3NetworkManager +0x323E0: 8 player records of 0x50 bytes, the count
// at +0x32660; reset at the game's start (PrepareForGameStart / OnGameStart), one added as each player finishes
// (func_0026E800: +0 the player's id, +4 its name, 16 bytes)]; the names to keys through the players met (recent players,
// friends); kept in online_records.txt beside the key
b3native::online::OnlineRecords& my_records() {
    static b3native::online::OnlineRecords r;
    static const bool loaded = (r.load(my_key_dir()), true);
    (void)loaded;
    // (a file with lines of a form not read here: online_records.cpp's load says so, each time it reads it)
    return r;
}
// the name as the lobby gave it ("Ben", "Ben#0427"): its key from the players met (a recent player, a friend)
std::string record_key_of(const std::string& name) {
    namespace on = b3native::online;
    std::string base = name;
    std::uint16_t number = 0xFFFF;
    if (const std::size_t h = name.find('#'); h != std::string::npos && name.size() - h == 5) {
        base = name.substr(0, h);
        number = static_cast<std::uint16_t>(std::atoi(name.c_str() + h + 1));
    }
    std::string fp;
    for (const auto* list : {&my_friends().recent(), &my_friends().friends()})
        for (const auto& f : *list)
            if (fp.empty() && f.name == base && (number == 0xFFFF || f.number == number)) fp = on::fingerprint_hex(on::key_fingerprint(f.pub));
    return fp;
}
// (names from the lobby, another copy's: kept and logged as printable ASCII only; '#' stays, "Ben#0427")
std::string record_clean_name(std::string name) {
    name.erase(std::remove_if(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126 || c == '|'; }), name.end());
    return name;
}
// onlrecords: the race as it was driven (online_ui's note_race, once a driven VBlank): the race logic's type [C its
// vfunc_9C, as func_003F7150 picks the results page by it: 0 Race, 2 Road Rage, 3 Party Crash, 4 Double Impact, 5 Team
// Crush -- the pair runs: Party Crash's logic 0x0051B7FC gave 3, Team Crush's 5, Road Rage's 2], this player's name [C 0x01E3D558, the results pages' own] and team, the others seen and their teams [C the car's
// +0x1160, Road Rage's logic func_0038F830]. By the report the stage has moved on and the cars are gone: these are what it
// uses. A new one at the launch from the ROOM (review: whichever way the last race ended); ended where online_ui's race
// latch ends, kept for its report
b3native::online::RaceLatch g_race;   // (online_records.h)
struct TeamCrushGame {
    bool open = false;          // this game's line written (updated in place at each later round)
    std::uint64_t when = 0;
    b3native::online::TeamCrushPage page;   // (the score page's total, settled: online_records.h)
};
TeamCrushGame g_team_crush;
b3native::online::RoadRagePending g_road_rage;   // (a Road Rage line waiting for the game's outcome: online_records.h)
int g_rr_decided = 0;                            // (the outcome as online_ui last passed it: 0 not decided, 1 BLUE, 2 RED)
constexpr gaddr kOnlineStage = 0x0051B088u;   // [C RequestOnlineGameMode 0x30BB70] the online game's stage record: +0x1B4 its logic
std::string guest_name(gaddr at) {
    std::string n;
    for (gaddr k = 0; at && k < 16; ++k) { const char c = static_cast<char>(b3host::load<std::uint8_t>(at + k)); if (!c) break; n += c; }
    return n;
}
int latched_team(const std::string& name) { return g_race.team_of(name); }
void record_online_race(const std::string& report) {
    namespace on = b3native::online;
    constexpr gaddr kMgr = 0x01E32AE0u, kRecords = kMgr + 0x323E0u, kCount = kMgr + 0x32660u;
    constexpr gaddr kLocalCar = 0x0064D3B0u;   // the player's own race car [C func_003230A0: SetFinished(&D_0064D3B0)]
    const int n = static_cast<int>(b3host::load<std::uint32_t>(kCount));
    if (n < 0 || n > 8) { std::fprintf(stderr, "[online-host] records: the race's finishers list holds %d (not recorded)\n", n); return; }
    const auto key_of = record_key_of;
    const auto clean = record_clean_name;
    // onlrecords (W29): the race logic's type, latched while the race was driven (RaceLatch); none latched: as a race.
    // One report a race (review: a second 'rank' for it, or one with no race driven since, is not recorded twice)
    if (!g_race.take_report()) {
        std::fprintf(stderr, "[online-host] records: not recorded: this race's report already taken\n");
        return;
    }
    const int mode = g_race.kind;
    // the game's own report ('rank'): NAME0..NAME7 / TEAM0..TEAM7 every player of the game (the lobby's names: within a
    // game they differ -- a second "Ben" is "Ben2", online_lobby.cpp), REPT this player, CRASHDAMAGE this player's
    // crash-mode score (the one STANDINGS shows)
    const on::Fields rf = on::Fields::parse(report);
    const std::string rept = clean(rf.str("REPT"));
    const std::string me_name = rept.empty() ? my_player_name() : rept;
    const auto team_of = [&](const std::string& name) {   // (the car's team as latched; else the report's TEAMn)
        if (const int t = latched_team(name); t >= 0) return t;
        for (int k = 0; k < 8 && rf.has("NAME" + std::to_string(k)); ++k)
            if (clean(rf.str("NAME" + std::to_string(k))) == name) return rf.num("TEAM" + std::to_string(k), -1);
        return -1;
    };
    // this player: its car's CB3Score (+0x10C0: place +0, the finish state +8 [C SetFinished]: 1 finished, 2 out of time
    // [C func_0019A550], 3 retired [C func_003230A0, the pause menu's RETIRE], 4 / 5 lost / won, 6 a crash mode's end)
    const unsigned my_place = b3host::load<std::uint16_t>(kLocalCar + 0x10C0u);
    const unsigned my_state = b3host::load<std::uint32_t>(kLocalCar + 0x10C8u);
    // the finishers list: the other players the game was told had ended, in that order [C func_0026E800: +4 the name, +0x18
    // its finish state, +0x40 its score]; this player is never in it
    std::vector<on::RaceEntry> finishers, racing;
    std::vector<unsigned> states;
    std::string said;
    for (int i = 0; i < n; ++i) {
        const gaddr e = kRecords + 0x50u * static_cast<gaddr>(i);
        std::string name;
        for (gaddr k = 0; k < 16; ++k) { const char c = static_cast<char>(b3host::load<std::uint8_t>(e + 4 + k)); if (!c) break; name += c; }
        name = clean(name);
        const unsigned st = b3host::load<std::uint32_t>(e + 0x18u);
        const std::int64_t score = static_cast<std::int32_t>(b3host::load<std::uint32_t>(e + 0x40u));
        on::RaceEntry x;
        x.p = {name, key_of(name), 0, team_of(name)};
        x.finished = mode <= 0 ? st == 1 : st != 0 && st != 3;   // (a race: crossed the line; out of time or retired: not)
        x.score = score;
        finishers.push_back(x);
        states.push_back(st);
        said += " '" + name + "' state " + std::to_string(st) + " score " + std::to_string(score) + " team " + std::to_string(x.p.team) + ";";
    }
    // W28: the players still racing at the report -- in the game's list but not the finishers list: not finished. A player
    // who left mid-race is not in the game's list by the report and is not counted (the rule before this change too: the
    // finishers list never held them)
    std::string still;
    for (int k = 0; k < 8 && rf.has("NAME" + std::to_string(k)); ++k) {
        const std::string nm = clean(rf.str("NAME" + std::to_string(k)));
        if (nm.empty() || nm == me_name) continue;
        bool listed = false;
        for (const on::RaceEntry& f : finishers) listed = listed || f.p.name == nm;
        if (listed) continue;
        racing.push_back({{nm, key_of(nm), 0, team_of(nm)}, false, 0, false});
        still += " '" + nm + "'";
    }
    on::RaceEntry me;
    me.p = {me_name, std::string(), 0, team_of(me_name)};
    me.me = true;
    me.score = rf.num("CRASHDAMAGE", 0);
    const std::uint64_t when = static_cast<std::uint64_t>(std::time(nullptr));
    on::RaceRecord r;
    std::string how;
    if (mode == 3 || mode == 4) {   // Party Crash (3), Double Impact (4): by the score STANDINGS shows, ties kept
        me.finished = my_state != 3;   // (its own state is back to 0 by the report -- Party Crash's run: 0, the others' 6)
        std::vector<on::RaceEntry> all{me};
        all.insert(all.end(), finishers.begin(), finishers.end());
        all.insert(all.end(), racing.begin(), racing.end());
        r = on::race_by_score(all, mode, when);
        how = "by score";
    } else if (mode == 2) {   // Road Rage: the teams; the winner the game's own (online_rr_results.h decided(), BLUE team 0)
        // -- as a rule not known yet at the report: every place 0 until it is, then the line updated in place (online_records_frame)
        std::vector<on::RaceEntry> all{me};
        all.insert(all.end(), finishers.begin(), finishers.end());
        all.insert(all.end(), racing.begin(), racing.end());
        r = g_road_rage.report(all, g_rr_decided, when);
        how = g_road_rage.waiting ? "teams: not decided yet (the line updated once it is)"
              : g_rr_decided == 1 ? "teams: BLUE won" : g_rr_decided == 2 ? "teams: RED won" : "teams: not decided (no team known)";
    } else if (mode == 5) {   // Team Crush: recorded at each round's end (online_records_team_crush_state), not here
        std::fprintf(stderr, "[online-host] records: this race: mode 5, a Team Crush game's report (its line written at its score pages, not here)\n");
        return;
    } else {   // a race (or a mode not known: as a race)
        me.finished = my_state == 1;
        r = on::race_from_results(me, my_place, finishers, racing, when);
        r.mode = mode;
        how = "by order";
    }
    if (mode != 2)   // (a team only in Road Rage: the car's +0x1160 is 0 for everyone in the other modes, the report's TEAMn a seat)
        for (auto& p : r.order) p.team = -1;
    std::string places;
    for (const auto& p : r.order) places += " " + p.name + " " + std::to_string(p.place) + ";";
    std::fprintf(stderr, "[online-host] records: this race: mode %d, this player '%s' place %u state %u score %lld team %d; the finishers list:%s still racing:%s; places (%s):%s\n",
                 mode, me_name.c_str(), my_place, my_state, static_cast<long long>(me.score), me.p.team, said.empty() ? " none;" : said.c_str(),
                 still.empty() ? " none" : still.c_str(), how.c_str(), places.c_str());
    if (r.order.size() < 2) return;
    my_records().add(r);
    if (!my_records().save(my_key_dir())) std::fprintf(stderr, "[online-host] records: not saved\n");
}
// ---- FRIENDS: presence, their state, pings, invites (2026-12-12; dht.h). While in ONLINE: this copy announces
// its presence (every 15 minutes); FRIENDS looks its friends up (one walk at a time, each friend at most once a minute)
// and asks the endpoints found who they are (the friend's own key answers: Online / In a game, and where); every 20 s each
// friend seen is asked again (the routers' holes kept open both ways; three unanswered: offline). Invites: signed, to a
// friend's endpoint, taken from friends only, one per friend per 10 s, at most 3 waiting.
struct FriendSeen { int state = 0; b3native::online::Addr ep; std::uint64_t asked = 0, looked = 0; int missed = 0;   // (ep: either family)
                    std::uint64_t answered = 0; };   // (its last answer, the link's steady clock: an invite held through a race waits for one)
std::map<std::array<std::uint8_t, 32>, FriendSeen> g_seen;
void presence_raw_came(const std::string& d);   // (a friend's new presence id sent straight here: below)
std::array<std::uint8_t, 32> g_status_of{};
std::uint64_t g_next_presence = 0, g_next_ping = 0, g_status_until = 0;
std::vector<std::array<std::uint8_t, 32>> g_status_queue;
b3native::online::InviteGate g_invites;
std::uint8_t g_who_state = 0;   // (this copy: in the lobby, hosting, racing)
bool g_racing = false;          // (a race driven now: the state byte says racing)
bool g_race_stage = false;      // (2026-12-23: in a race's stage -- its load to its results, the pause menu and the intro included)
std::string g_host_name_kept;   // (the joined host's name, from its welcome: online_host_name once its link has closed)
std::uint32_t g_results_wait_bits = 0;   // (the host: joiners who pressed To the room on RESULTS, by link index)
std::uint32_t g_ready_bits = 0, g_ready_mask = 1, g_ready_sent = 0;   // (stage 4: READY -- the host's joiners', a joiner's mask, the last told)
bool g_ready_me = false;
bool g_kicked = false;           // (§7: this joiner's host put it out of the game: its 'k' came)
std::string g_kicked_by;
bool& g_launched = g_launched_early;   // (racestart: the game's start sequence began (its play record launched), until its room again)
// (2026-12-24) the invites held through a race: the race over -- its stage, load to results -- each starts its 2 minutes,
// its host asked again, its card once it answers as hosting; another race first: held again. Each service tick with the
// link open, the DHT on or not
void held_invites_tick() {
    namespace on = b3native::online;
    if (!my_player_key()) return;
    // (2026-12-24: the pings: every friend seen, every 20 s -- their state, "In a game", hosting, gone after three
    //  unanswered -- were in friends_tick, the DHT's: with the search off a friend seen on the LAN or in a game stayed as
    //  last seen. Here, with the link open, the DHT on or not)
    if (const std::uint64_t now = on::LinkEnd::now_ms(); now >= g_next_ping && on::in_online_section()) {
        g_next_ping = now + 20000;
        for (auto& [pub, s] : g_seen) {
            if (s.ep.unspecified() || s.state < 2) continue;
            if (++s.missed > 3) { s.state = 1; continue; }
            g_link.probe(s.ep, true);
        }
    }
    if (g_racing || g_race_stage) { g_invites.hold_released(); return; }
    if (!on::in_online_section()) return;
    for (const auto& w : g_invites.release(on::LinkEnd::now_ms())) {
        g_link.probe(w.ep, true);
        std::fprintf(stderr, "[online-host] an invite from %s held through the race: its host asked again\n", on::display_name(w.name, w.number).c_str());
    }
}
// (the last frame FRIENDS or the ROOM's invite list was open, and when that watch began: online_friends_watched -- the
//  UI's frame and friends_tick both on the game thread; atomic all the same)
std::atomic<std::uint64_t> g_friends_watched{0}, g_friends_watch_began{0};
bool g_dht_boot_seen = false;   // (a DHT node to ask was had this run: else a friend's first lookup never comes)
void friends_tick(std::uint64_t now, const std::vector<b3native::online::Addr>* boot) {
    namespace on = b3native::online;
    if (!my_player_key()) return;
    // this copy's presence
    if (boot && presence_on() && !g_my_key.hidden && now >= g_next_presence && !g_presence.running()) {   // (item 8a: SHOW ME ONLINE)
        dhtns::Lookup::Config c;
        c.self = g_dht_self;
        c.target = dhtns::presence_hash_for(g_my_key.presence);
        c.bootstrap = *boot;
        c.own = g_own_outside4; c.own6 = g_own_outside6;   // (endpoints at this network's own outside addresses: last)
        c.v6 = g_link.has_v6();   // (IPv6 step f2: BEP 32, both families)
        c.announce = true;
        c.deadline_ms = 15000;
        c.port = g_link.port();
        g_presence.start(c, now, dht_sender());
        g_next_presence = now + 15 * 60 * 1000;
        std::fprintf(stderr, "[online-host] dht: announcing this player's presence\n");
    }
    {
        const bool was_presence = g_presence.running();
        g_presence.tick(now);
        if (was_presence && g_presence.done()) {
            std::fprintf(stderr, "[online-host] dht: presence announced: %zu queries, %zu replies, %zu announces; %s\n", g_presence.queries_sent(), g_presence.replies(),
                         g_presence.announces_sent(), g_presence.summary().c_str());
            if (g_presence.announces_sent() == 0) g_next_presence = g_presence_retry.failed(now);
            else g_presence_retry.worked();
        }
    }
    // FRIENDS or the ROOM's invite list open (online_friends_watched, each frame): a friend shown offline looked up again,
    // one at a time, each at most every 30 s -- one who comes online while the list is up is seen without closing it
    if (boot && now - g_friends_watched < 1500 && !g_status.running() && g_status_queue.empty() && now >= g_status_until) {
        std::vector<on::LookAgain> v;
        std::vector<on::Key32> keys;
        for (const auto& f : my_friends().friends()) {
            const auto it = g_seen.find(f.pub);
            v.push_back({f.presence != std::array<std::uint8_t, 16>{}, it == g_seen.end() ? 0 : it->second.state, it == g_seen.end() ? 0 : it->second.looked});
            keys.push_back(f.pub);
        }
        if (const int k = on::next_look_again(v, now, 30000); k >= 0) g_status_queue.push_back(keys[static_cast<std::size_t>(k)]);
    }
    // a friend looked up: its presence's endpoints asked who they are (the friend answers with its state)
    if (boot && !g_status.running() && !g_status_queue.empty() && now >= g_status_until) {
        g_status_of = g_status_queue.front();
        g_status_queue.erase(g_status_queue.begin());
        const on::Friend* fr = my_friends().get(g_status_of);
        const std::array<std::uint8_t, 16> pid = fr ? fr->presence : std::array<std::uint8_t, 16>{};
        dhtns::Lookup::Config c;
        c.self = g_dht_self;
        c.target = dhtns::presence_hash_for(pid);   // (online_refresh_friends queues only friends whose id this player has)
        c.bootstrap = *boot;
        c.own = g_own_outside4; c.own6 = g_own_outside6;   // (endpoints at this network's own outside addresses: last)
        c.v6 = g_link.has_v6();   // (IPv6 step f2: BEP 32, both families)
        g_status = dhtns::Lookup{};
        g_status.start(c, now, dht_sender());
        g_seen[g_status_of].looked = now;
        g_status_until = now + 12000;
        static const bool check_run = [] { const char* e = std::getenv("B3NATIVE_STRICT_RUN"); return e && *e == '1'; }();
        if (check_run)   // (check runs only: the friend's key's tag)
            std::fprintf(stderr, "[online-host] FRIENDS: a friend looked up (key %s; its id %s)\n", on::fingerprint_hex(on::key_fingerprint(g_status_of)).substr(0, 8).c_str(),
                         pid == std::array<std::uint8_t, 16>{} ? "none" : "kept");
    }
    const bool was = g_status.running();
    g_status.tick(now);
    if (was && g_status.done()) {
        unsigned n = 0;
        for (const auto& [e, cnt] : g_status.ranked_peers())
            if (n++ < 4) g_link.probe(e, true);   // (the friend's own key answers: who_state_of; it learns where we are)
        static const bool check_run = [] { const char* e = std::getenv("B3NATIVE_STRICT_RUN"); return e && *e == '1'; }();
        if (check_run)   // (check runs only: counts, never where)
            std::fprintf(stderr, "[online-host] FRIENDS: the lookup done: %zu queries, %zu replies, %zu endpoint(s) believed, %zu not; %u asked who they are\n", g_status.queries_sent(),
                         g_status.replies(), g_status.ranked_peers().size(), g_status.untrusted_peers(), std::min(n, 4u));
        FriendSeen& s = g_seen[g_status_of];
        if (s.state == 0) s.state = 1;   // (offline until it answers)
        g_status_until = now + 2000;
    }
}
void friend_answered(const b3native::online::Addr& ep, const b3native::online::Key32& k, std::uint8_t state) {
    if (!my_friends().is_friend(k)) return;
    FriendSeen& s = g_seen[k];
    const int was = s.state;
    s.state = state == b3native::online::kWhoInLobby ? 2 : state == b3native::online::kWhoHosting ? 4 : 3;   // (4: hosting: FRIENDS' Join)
    static const bool check_run = [] { const char* e = std::getenv("B3NATIVE_STRICT_RUN"); return e && *e == '1'; }();
    if (check_run && s.state != was)   // (check runs only -- native_play --strict; its key's tag, never where it is)
        std::fprintf(stderr, "[online-host] FRIENDS: a friend answered: %s (key %s)\n", s.state == 2 ? "online" : s.state == 4 ? "hosting" : "in a game",
                     b3native::online::fingerprint_hex(b3native::online::key_fingerprint(k)).substr(0, 8).c_str());
    s.ep = ep;
    s.missed = 0;
    s.answered = b3native::online::LinkEnd::now_ms();
}
bool presence_on() {   // (B3NATIVE_ONLINE_PRESENCE=0: no presence announce: a check's one lookup)
    const char* e = std::getenv("B3NATIVE_ONLINE_PRESENCE");
    return !(e && *e == '0');
}
bool friends_want_dht(std::uint64_t now) {
    return (presence_on() && now >= g_next_presence && !g_presence.running()) || (!g_status.running() && !g_status_queue.empty() && now >= g_status_until) ||
           (now - g_friends_watched < 1500 && !g_status.running() && now >= g_status_until);   // (a list open: its offline friends looked up again)
}
void invite_arrived(const b3native::online::Addr& ep, const b3native::online::Invite& v) {
    b3native::online::InviteGate::Waiting w;
    w.from = v.from;
    w.name = v.name;
    w.number = v.number;
    w.ep = ep;
    g_invites.set_accepting(!(my_player_key() && g_my_key.invites_off));   // (INVITES Off: dropped without a word)
    const bool is_friend = my_friends().is_friend(v.from), in_section = b3native::online::in_online_section();
    const std::uint64_t wall = static_cast<std::uint64_t>(std::time(nullptr)) * 1000;
    const bool racing = g_racing || g_race_stage;
    if (!g_invites.offer(w, v.when, is_friend, in_section, racing, b3native::online::LinkEnd::now_ms(), wall)) {
        // (not a friend's, an old one, too soon, or too many: silently to the player; the log says why it might be)
        std::fprintf(stderr, "[online-host] an invite from %s not taken (friend %d, in ONLINE %d, racing %d, %lld s old)\n",
                     b3native::online::display_name(v.name, v.number).c_str(), is_friend ? 1 : 0, in_section ? 1 : 0, g_racing ? 1 : 0,
                     static_cast<long long>((static_cast<std::int64_t>(wall) - static_cast<std::int64_t>(v.when)) / 1000));
        return;
    }
    friend_answered(ep, v.from, b3native::online::kWhoHosting);
    std::fprintf(stderr, "[online-host] an invite from %s%s\n", b3native::online::display_name(v.name, v.number).c_str(),
                 racing ? " -- held: this player races (shown on the hub once its host answers, 2 minutes from the race's end)" : "");
}
// [menus hook] a player whose link went during this room's games (the link table's "gone"): their key -- RESULTS shows
// their car as left the race (the game keeps the player in its list until it gives up on them, minutes later)
std::array<b3native::online::Key32, 8> g_menus_seat_key{};
std::vector<b3native::online::Key32> g_menus_gone;
bool link_open() {
    // (2026-12-23: never out of ONLINE -- the way out closed the link, and the next service tick of the same VBlank opened
    //  it again: the port bound in the offline menus, a joiner's hello to its old host possible. Not tried either: the
    //  next ONLINE opens it as before)
    if (!b3native::online::in_online_section()) return false;
    if (g_link_tried) return g_link.is_open();
    g_link_tried = true;
    namespace on = b3native::online;
    on::LinkEnd::Config c;
    c.host = !on::joining();
    if (c.host) on::reset_player_index();
    g_ready_bits = 0; g_ready_mask = 1; g_ready_sent = 0; g_ready_me = false;
    g_results_wait_bits = 0;
    g_takedowns = {};   // (a new link: another host's games, their ids its own)
    g_kicked = false; g_kicked_by.clear();   // (§7: a new link: not kicked)
    g_record_broken = false;
    g_joined_max_players = 0;   // (a new link: the last host's seats not shown)
    g_menus_gone.clear(); g_menus_seat_key = {};   // [menus hook] (a new link: nobody gone)   // (stage 4: a new room's READY; the test 6: a host is player 0)
    c.bind_ip = on::bind_ip();
    // rendezvous: a joiner keeps the port its own link had (its router's mapping, and the hole its host punched toward
    // it, are that port's); another one only when that port is taken
    static std::uint16_t own_port = 0;
    c.port = on::joining() ? own_port : on::lobby_port();
    c.key = my_player_key();
    c.hello_clock = &g_hello_clock;
    c.name = my_player_name();
    c.host_ep = on::join_addr();   // (either family: IPv6 step f2)
    c.want_index = on::player_index();
    c.pinned = pinned_host_key(&c.pin);
    c.first_index = 1;
    c.last_index = 5;   // (a game holds six: the host and five)
    c.max_peers = 64;
    // finding 6 (review: the in-game host had no limits, b3lobby 5 / 400): at most 5 hellos a second from one address (each
    // costs a key exchange and two signatures) and 400 datagrams a second from one endpoint (a joiner relaying a whole
    // race through this host sends ~300: five others x 60), as b3lobby's defaults (src/b3lobby/server.h)
    c.hellos_per_s = 5;
    c.datagrams_per_s = 400;
    c.keyed_datagrams_per_s = 2000;   // (the review's check: a keyed session's own ceiling, past a relayed race's ~800)
    const char* sim = std::getenv("B3NATIVE_ONLINE_LINK_SIM");
    c.sim = sim ? sim : "";
    c.log = [](const std::string& t) { std::fprintf(stderr, "[online-host] link: %s\n", on::shorten_ips(t).c_str()); };
    c.notice = write_online_notice;
    c.table = [](unsigned i, const on::Addr& ep, const on::Key32& player) {   // where each player's game socket is, and whose
        // (the review of dht6: a player whose address is IPv6 -- it joined over IPv6 -- was logged "gone" and its port
        // cleared: present is any address; peer_ip stays the IPv4 one, 0 for IPv6: the address rule kept for its tests)
        const bool here = !ep.unspecified();
        if (i == on::player_index()) g_own_seen = ep;   // (item 8c: this player's game socket as the host sees it)
        on::set_peer_ip(i, ep.ip4());
        on::set_peer_port(i, here ? ep.port : 0);
        on::game_seal().set_peer(i, ep, player);   // (game traffic there only once that player has proven itself: game_seal.h)
        // (a seat gone -- a kick, a crash, a time-out: no 'R' 0 first -- or taken by another key: its READY goes, so whoever
        //  is given the index next is not shown READY without pressing it)
        if (i < 32 && (!here || (i < g_menus_seat_key.size() && g_menus_seat_key[i] != on::Key32{} && g_menus_seat_key[i] != player))) { g_ready_bits &= ~(1u << i); g_results_wait_bits &= ~(1u << i); }
        if (i < g_menus_seat_key.size()) {   // [menus hook] (a seat's key kept; its going: that key gone, its coming back: not)
            if (here) {
                g_menus_seat_key[i] = player;
                g_menus_gone.erase(std::remove(g_menus_gone.begin(), g_menus_gone.end(), player), g_menus_gone.end());
            } else if (g_menus_seat_key[i] != on::Key32{}) {
                g_menus_gone.push_back(g_menus_seat_key[i]);
            }
        }
        std::fprintf(stderr, "[online-host] link: table: player %u %s\n", i + 1, here ? (on::shorten_ips(on::LinkEnd::endpoint(ep)) + " (key " + on::fingerprint_hex(on::key_fingerprint(player)).substr(0, 8) + ")").c_str() : "gone");
    };
    c.v6 = on::want_v6();        // (IPv6 step d: an IPv6 socket beside the link's)
    c.bind_v6 = on::bind_v6();
    c.table_v6 = [](unsigned i, const on::Addr& ep) {   // IPv6 step d: that player's IPv6 candidate (0: the host's)
        on::game_seal().set_v6(i, ep);
        if (!ep.unspecified()) std::fprintf(stderr, "[online-host] link: table: player %u over IPv6 at %s\n", i + 1, on::shorten_ips(on::addr_short(ep)).c_str());
    };
    c.table_lan = [](unsigned i, const on::Addr& ep) {   // netstep7: that player's LAN candidate
        on::game_seal().set_lan(i, ep);
        if (ep.ip4()) std::fprintf(stderr, "[online-host] link: table: player %u on its network at %s\n", i + 1, on::shorten_ips(on::LinkEnd::endpoint(ep)).c_str());
    };
    c.confirmed = [](unsigned i) {   // the index the host gave this joiner (the game socket follows: the hook); the host's game as player 1
        on::set_player_index(i);
        on::game_seal().set_me(my_player_key(), i);
        on::game_seal().set_hello_clock(&g_hello_clock);
        if (const on::LinkPeer* h = g_link.peer(on::join_addr()))
            on::game_seal().set_peer(0, on::with_port(on::join_addr(), on::peer_port(0)), h->player);   // (the host's link port + 1, not this copy's)
    };
    c.foreign = [](const on::Addr& ep, const std::string& d) { dht_receive(ep, d); };   // (the DHT's replies on this socket, either family)
    // (racing first; then a game this copy hosts, made and not started, answers as hosting from its making on -- CREATE
    //  GAME and QUICK MATCH make it before the host's SELECT CAR, and it is listed then: answered "in the lobby" until the
    //  waiting room, FIND GAMES showed it as one that can't be joined and QUICK MATCH passed it by. A join in that car
    //  select is taken (the game made clears "no new game"); a host back on its hub ("no new game" set) answers its own state)
    c.who_state = [] {
        namespace on = b3native::online;
        if ((g_racing || g_race_stage) && on::in_online_section()) return std::uint8_t{on::kWhoRacing};
        if (g_who_state == on::kWhoInLobby && hosts_unstarted_game()) return std::uint8_t{on::kWhoHosting};
        return g_who_state;
    };
    c.who_game = my_who_game;   // (public games: players, size, open)
    c.mods = g_online_mods;      // (mods, 2026-12-12: another set refused at the hello, the host's names said)
    c.mod_names = g_online_mod_names.substr(0, on::kMaxModNames);
    c.mods_refused = [](const std::string& names) {
        g_mods_refused = names.empty() ? std::string("none") : names;
        g_mods_refused_set = true;
    };
    c.release = g_release;
    // (checks, --strict: B3NATIVE_ONLINE_TEST_NEWER=1 -- this host answers every hello as a newer version: pkgcheck vr)
    c.test_newer = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_NEWER"); return e && *e == '1'; }();
    c.version_refused = [](unsigned auth, const std::string& release) {   // (§7.2: the host runs another version)
        g_version_refused = std::string(auth > on::version::auth() ? "newer" : "older") + "|" + release;
    };
    // item 8b (2026-12-22): an ask is answered when it proves it knows this player's code (or, a joiner's, the
    // code it looks for: the host's probe back), when a friend signed it, or while this player lists a public game; a
    // stranger who only has this player's address or key gets nothing (no key, no name, no state)
    c.who_allowed = [](const on::Key32& asker, const on::WhoNonce& n, const on::WhoProof* proof) {
        if (proof) {
            on::CodeSecret mine;   // (made once a code: the check itself a hash)
            if (my_code_secret(&mine) && *proof == on::who_proof(mine, n)) return true;
            if (g_finder.state() == dhtns::HostFinder::kRunning && find_proof_ok(*proof, n)) return true;
        }
        if (asker != on::Key32{} && !g_my_key.hidden && my_friends().is_friend(asker)) return true;   // (item 8a: SHOW ME ONLINE Off: not to friends either)
        return public_listed();
    };
    c.admit = [](const on::Key32& player) { return !g_friends_only || (player != on::Key32{} && my_friends().is_friend(player)); };
    c.who_state_of = [](const on::Addr& ep, const on::Key32& k, std::uint8_t state) {
        // (JOIN WITH CODE's own: finder_answers_tick, from the answer itself, once its code is made)
        friend_answered(ep, k, state & 3);
    };
    c.invite = [](const on::Addr& ep, const on::Invite& v) { invite_arrived(ep, v); };
    c.invite_version = [](const on::Addr&, const on::Invite& v) {   // (a friend's of another version: the same gate, never joinable)
        g_invites.set_accepting(!(my_player_key() && g_my_key.invites_off));
        const std::uint64_t wall = static_cast<std::uint64_t>(std::time(nullptr)) * 1000;
        const bool ok = g_invites.admit_other_version(v.from, v.when, my_friends().is_friend(v.from), on::in_online_section(), on::LinkEnd::now_ms(), wall);
        std::fprintf(stderr, "[online-host] an invite from %s of version %u (this copy's %u): %s\n", on::display_name(v.name, v.number).c_str(), v.version,
                     on::version::auth(), ok ? "its friend told the versions differ, its version said back" : "not taken (not a friend's, old, too soon or INVITES off)");
        if (ok && g_version_notes.size() < 8) g_version_notes.push_back({1, on::display_name(v.name, v.number), v.version > on::version::auth(), std::string()});
        return ok;
    };
    c.version_answer = [](const on::Addr&, const std::string& raw) {   // (an invite's answer: matched by its echo to one sent)
        const std::uint64_t now = on::LinkEnd::now_ms();
        for (auto it = g_invites_sent.begin(); it != g_invites_sent.end(); ++it) {
            unsigned a = 0, lo = 0;
            std::string rel;
            if (now - it->at > 60000 || !on::version::read_answer(raw, it->dgram, &a, &lo, &rel) || a == on::version::auth()) continue;
            const on::Friend* f = my_friends().get(it->to_key);
            const std::string n = f && !f->name.empty() ? f->name : std::string("?");
            std::fprintf(stderr, "[online-host] the invite to %s answered: their copy runs version %u (%s; this copy's %u)\n", n.c_str(), a, rel.c_str(), on::version::auth());
            if (g_version_notes.size() < 8) g_version_notes.push_back({2, n, a > on::version::auth(), rel});
            g_invites_sent.erase(it);
            return;
        }
    };
    c.presence_raw = [](const on::Addr&, const std::string& d) { presence_raw_came(d); };
    c.two_player = [](const on::Addr& ep, const on::PairMsg& m) { two_player_arrived(ep, m); };   // twoplayer
    c.who_asked = [](const on::Addr& ep, const on::Key32& k) {   // a friend's ping: where its router lets us in
        if (g_finder.suggest(ep))   // (rendezvous: a host's probe back from another port of its address: probed too)
            std::fprintf(stderr, "[online-host] rendezvous: a probe from %s (the host's address): probed back\n", ep_short(ep).c_str());
        if (!my_friends().is_friend(k)) return;
        FriendSeen& s = g_seen[k];
        s.ep = ep;
        if (s.state < 2) s.state = 2;
        s.missed = 0;
    };
    c.met = [](const on::Key32& player, const std::string& name, std::uint16_t number) {   // (recent players; a friend's name brought up to date)
        on::Friend f;
        f.pub = player;
        f.name = name;
        f.number = number;
        f.seen = static_cast<std::uint64_t>(std::time(nullptr));
        if (my_player_key()) { my_friends().met(f, g_my_key.pub); friends_save(); }
    };
    c.renumber = [](const std::vector<std::uint16_t>& taken) {   // (a joiner: its name and number taken at the host by another key)
        renumber_me(taken);
        g_number_notice = on::number_text(g_my_key.number);   // (online_ui says it, in the game's language)
    };
    c.who = [](const on::Addr& ep, const on::LinkEnd::Config::WhoAnswer& w) {   // a probed endpoint's signed answer
        if (w.lan && g_lan_answers_said < 12) {
            ++g_lan_answers_said;
            std::fprintf(stderr, "[online-host] public: a LAN answer from %s (%s, %llu ms)\n", ep_short(ep).c_str(), on::display_name(w.name, w.number).c_str(),
                         static_cast<unsigned long long>(w.rtt_ms));
        }
        public_answered(ep, w);   // (public games: QUICK MATCH, FIND GAMES)
        if (g_finder.state() != dhtns::HostFinder::kRunning) return;
        finder_answer_queue(ep, w);   // (its code made on the code thread first: finder_answers_tick)
    };
    if (NetThread::wanted()) g_link.set_threaded();   // (netthread: the callbacks above then run on the game thread, from recv)
    // (a host's block is its link's port and its game socket's, the next one: both free, or the block is taken)
    auto game_port_free = [](std::uint16_t p) {
        if (!p) return false;
        on::UdpSock t;
        const bool f = t.open_at(p, on::bind_ip());
        t.close();
        return f;
    };
    auto open_block = [&]() {
        if (!g_link.open(c)) return false;
        if (c.host && !game_port_free(static_cast<std::uint16_t>(g_link.port() + 1))) { g_link.close(); return false; }
        return true;
    };
    bool ok = open_block();
    if (!ok && on::joining() && c.port) { c.port = 0; ok = g_link.open(c); }   // (its own port taken: any)
    // (2026-12-23: a host's port taken -- another copy, a program left running, the system's own outgoing ports on Linux:
    //  the next blocks (+100, five times), then ones the system picks, each with its game socket's port free too; the link's port block moved with it (the game
    //  sockets follow lobby_port), the code, invites and the router's mapping carrying the port in use. None: said on the
    //  ONLINE page (online_link_failed), tried again at the next ONLINE)
    if (!ok && !on::joining()) {
        const std::uint16_t want = c.port;
        if (!g_port_env_kept) { const char* e = std::getenv("B3NATIVE_ONLINE_PORT"); g_port_env = e ? e : ""; g_port_env_kept = true; }
        for (int k = 1; k <= 10 && !ok; ++k) {   // (five blocks up, then up to five the system picks)
            c.port = k <= 5 ? static_cast<std::uint16_t>(want + 100 * k) : 0;
            if (k <= 5 && c.port < want) continue;   // (past the top of the range)
            ok = open_block();
        }
        if (ok) {
            const std::string np = std::to_string(g_link.port());
#ifdef _WIN32
            _putenv_s("B3NATIVE_ONLINE_PORT", np.c_str());
#else
            setenv("B3NATIVE_ONLINE_PORT", np.c_str(), 1);
#endif
            std::fprintf(stderr, "[online-host] link: port %u or %u taken (another program): port %u used instead%s\n", want, want + 1u, g_link.port(),
                         g_port_env.empty() ? "" : " (the launcher's port setting not free)");
        }
    }
    g_link_failed = !ok && !on::joining();
    if (ok && !g_link_net_later) g_net.start();   // (a network change's reopen starts it itself, after its carry_over)
    static bool lan_said = false;   // test 6: once a run, what the LAN's asks go out on, and (Windows) the network's profile and firewall
    const bool lan_read_before = lan_said;   // (a later join's link reads the rules again, below)
    if (ok && !lan_said) {
        lan_said = true;
        std::string t;
        for (const auto& n : on::lan_networks()) {
            const bool priv = on::private_v4(n.ip);
            t += std::string(t.empty() ? "" : "; ") + (n.name.empty() ? "?" : n.name) + " " + std::to_string(n.ip >> 24) + "." + std::to_string(n.ip >> 16 & 255) + "." +
                 std::to_string(n.ip >> 8 & 255) + ".x/" + std::to_string(n.prefix) + (priv && n.prefix >= 8 && n.prefix <= 30 ? " (asked)" : " (not asked)");
        }
        std::fprintf(stderr, "[online-host] LAN: %s\n", t.empty() ? "no IPv4 network found (NEARBY asks 255.255.255.255 only)" : t.c_str());
        const std::string pf = on::lan_profile_text();
        if (!pf.empty()) std::fprintf(stderr, "[online-host] LAN: %s\n", pf.c_str());
    }
    // (test 6's regression: a copy back in its own lobby after a joiner's leave -- the game's socket kept, its real one closed
    // out of ONLINE, and the game binds nothing again: bound here on player 0's port, as a host's)
    // (a join tried -- the firewall's rules read again off this thread, so its failure, if it comes, says
    //  what holds now: Block clicked since the first reading, or Allow)
    if (ok && on::joining() && lan_read_before) on::lan_firewall_recheck();
    if (ok && !on::joining()) on::index_hook_now();
    if (ok && !on::joining()) g_link.set_own_game_v6(g_own_game_v6);   // (IPv6 step d: a game socket opened before the link)
    if (ok && !on::joining()) own_port = g_link.port();
    on::game_seal().set_me(my_player_key(), on::player_index());
    on::game_seal().set_hello_clock(&g_hello_clock);
    if (const char* fa = std::getenv("B3NATIVE_ONLINE_FRIEND_AT"); fa && *fa) {   // (checks, the DHT off: "pubhex@ip:port[/h],...": friends seen
                                                                                  // there; /h: hosting)
        std::string t = fa;
        for (std::size_t a = 0; a < t.size();) {
            const std::size_t b = std::min(t.find(',', a), t.size());
            std::string item = t.substr(a, b - a);
            const bool hosting = item.size() > 2 && item.compare(item.size() - 2, 2, "/h") == 0;
            if (hosting) item.resize(item.size() - 2);
            const std::size_t at = item.find('@');
            std::array<std::uint8_t, 32> pub{};
            std::uint32_t ip; std::uint16_t port;
            bool good = at == 64 && on::parse_endpoint(item.substr(at + 1), 47100, &ip, &port);
            for (std::size_t i = 0; good && i < 32; ++i) {
                const std::string h = item.substr(2 * i, 2);
                good = h.find_first_not_of("0123456789abcdef") == std::string::npos;
                if (good) pub[i] = static_cast<std::uint8_t>(std::stoi(h, nullptr, 16));
            }
            if (good) { FriendSeen& s = g_seen[pub]; s.state = hosting ? 4 : 2; s.ep = b3native::online::Addr::v4(ip, port); std::fprintf(stderr, "[online-host] a friend seen at %s (checks)\n", item.substr(at + 1).c_str()); }
            a = b + 1;
        }
    }
    on::set_relay_sender([](unsigned to, const std::string& raw) {   // a pair's datagram by the relay: over the link
        // netstack: unreliable ('U' when the other copy speaks wire 2, else the channel as before): a race datagram is
        // worth nothing late, and a resend would hold the ones behind it
        if (on::joining()) {
            g_link.send_unreliable(g_link.host_endpoint(), std::string(1, 'V') + static_cast<char>(to) + raw);
            return;
        }
        on::Addr ep;
        if (g_link.endpoint_of(to, &ep)) g_link.send_unreliable(ep, std::string(1, 'V') + static_cast<char>(0) + raw);
    });
    // the router's ports while this copy hosts (2026-12-11; the launcher's setting, on unless the player turned it
    // off: --online-map): the link's and the game socket's UDP ports on this computer's network address, an hour's lease
    // renewed while hosting, removed as the game ends (a crash: the lease runs out)
    const char* map = std::getenv("B3NATIVE_ONLINE_MAP");
    if (ok && map && *map == '1') start_host_mapping();
    if (ok) {   // (the program's orderly end while online -- its window closed, QUIT GAME: a goodbye as the others' way out)
        static const bool at_exit = (std::atexit([] { if (g_link.is_open() && b3native::online::in_online_section()) g_link.say_goodbye(); }), true);
        (void)at_exit;
    }
    std::fprintf(stderr, "[online-host] link: %s (%s, player %u, %u.%u.x.x port %u)\n", ok ? "open" : "FAILED to open", on::joining() ? "joiner" : "host", on::player_index(),
                 on::bind_ip() >> 24, on::bind_ip() >> 16 & 255, g_link.port());
    return ok;
}
// a joiner's to its host: where the host's link is now (session10)
void link_send_host(const std::string& payload) { g_link.send(g_link.host_endpoint(), payload); }
// Frames of the lobby to their sessions: the requester's (frames with no `to`) and others'. A local session's go to its
// receive queue, a remote one's over the link. Returns after flushing every local queue touched.
void route(std::uint32_t requester, const std::vector<b3native::online::Frame>& fr) {
    std::vector<Session*> touched;
    for (const auto& f : fr) {
        const std::uint32_t sid = f.to ? f.to : requester;
        if (g_remote.is_remote(sid)) {
            g_remote.send(g_link, sid, f);
            continue;
        }
        auto it = g_sessions.find(sid);
        if (it == g_sessions.end()) continue;
        enqueue(it->second, f);
        touched.push_back(&it->second);
    }
    for (Session* t : touched) lobby_flush(*t);
}
// The host: what the joiners sent (a lobby session opened, a frame, a close)
std::uint32_t ready_mask_now() {   // (online_room_ready_mask's, here in the file's own namespace)
    if (b3native::online::joining()) return g_ready_mask;
    std::uint32_t m = 1u;
    for (unsigned i = 1; i <= 5; ++i) {
        b3native::online::Addr ep;
        if ((g_ready_bits >> i & 1u) && g_link.endpoint_of(i, &ep)) m |= 1u << i;
    }
    return m;
}
void ready_relay() {   // (the host: the mask to every joiner when it changed)
    const std::uint32_t m = ready_mask_now();
    if (m == g_ready_sent) return;
    g_ready_sent = m;
    std::string d(1, 'M');
    for (int k = 0; k < 4; ++k) d += static_cast<char>(m >> (24 - 8 * k));
    for (unsigned i = 1; i <= 5; ++i) {
        b3native::online::Addr ep;
        if (g_link.endpoint_of(i, &ep)) g_link.send(ep, d);
    }
    std::fprintf(stderr, "[online-host] %llu: READY mask %02X told to the joiners\n", static_cast<unsigned long long>(vblank_count()), m);
}

// item 8a (2026-12-22): presence ids go to friends only, over the authenticated link -- 'Y' id(16) -- to each
// keyed peer whose verified key is this player's friend, once a link session (presence_tick); one that comes from a
// friend's key is kept with that friend (FRIENDS then finds it online)
std::vector<b3native::online::Key32> g_presence_sent;   // (the sealed ones, through a host)
std::map<b3native::online::Key32, b3native::online::retry::PresenceShare> g_presence_share;   // (the direct 'Y' to each friend: until acknowledged)
void presence_tick() {
    if (!my_player_key() || g_my_key.hidden || !link_open()) return;
    static std::uint64_t next = 0;
    const std::uint64_t now = b3native::online::LinkEnd::now_ms();
    if (now < next) return;
    next = now + 5000;
    for (const auto& [ep, key] : g_link.keyed_players()) {
        if (!my_friends().is_friend(key)) continue;
        b3native::online::retry::PresenceShare& sh = g_presence_share[key];
        if (!sh.due(now)) continue;   // (acknowledged, given up, or not yet again)
        g_link.send(ep, std::string(1, 'Y') + std::string(reinterpret_cast<const char*>(g_my_key.presence.data()), g_my_key.presence.size()));
        sh.sent(now);
        std::fprintf(stderr, "[online-host] presence: this player's id sent to a friend (key %s)%s\n", b3native::online::fingerprint_hex(b3native::online::key_fingerprint(key)).substr(0, 8).c_str(),
                     sh.rep.sent > 1 ? (" again, not acknowledged yet (" + std::to_string(sh.rep.sent) + ")").c_str() : "");
    }
    // a joiner: to its friends among the room's other joiners, through the host, sealed to each one's key (the host's
    // table: online_auth.h seal_presence) -- the host passes it on and cannot read it
    if (!b3native::online::joining()) return;
    for (unsigned i = 1; i < g_menus_seat_key.size(); ++i) {
        const b3native::online::Key32 key = g_menus_seat_key[i];
        if (i == b3native::online::player_index() || key == b3native::online::Key32{} || !my_friends().is_friend(key) ||
            std::find(g_presence_sent.begin(), g_presence_sent.end(), key) != g_presence_sent.end())
            continue;
        const std::string m = b3native::online::seal_presence(g_my_key, key, i, g_my_key.presence);
        if (m.empty()) continue;
        g_link.send(g_link.host_endpoint(), m);
        g_presence_sent.push_back(key);
        std::fprintf(stderr, "[online-host] presence: this player's id sent sealed to a friend through the host (player %u)\n", i + 1);
    }
}
// the sealed id for this player (a host: from its joiner; a joiner: from another, through the host): kept when it opens
// from a friend's key
void presence_sealed_came(const b3native::online::Key32& from, const std::string& d) {
    if (from == b3native::online::Key32{} || !my_friends().is_friend(from)) return;
    b3native::online::PresenceId id{};
    if (!b3native::online::open_presence(g_my_key, from, d, &id) || id == b3native::online::PresenceId{}) return;
    if (my_friends().set_presence(from, id)) {
        friends_save();
        std::fprintf(stderr, "[online-host] presence: a friend's sealed id kept (key %s)\n", b3native::online::fingerprint_hex(b3native::online::key_fingerprint(from)).substr(0, 8).c_str());
    }
}
// the host: a joiner's sealed id for another joiner, passed on as it came (the recipient's index made the sender's), at
// most 4 every 10 s from one joiner, only between players of this link
std::map<unsigned, std::pair<std::uint64_t, unsigned>> g_seal_rate;
void presence_relay(const b3native::online::Addr& ep, std::string d) {
    const b3native::online::LinkPeer* p = g_link.peer(ep);
    if (!p || !p->keyed || !p->index || d.size() != b3native::online::kSealedPresenceSize) return;
    const unsigned to = static_cast<unsigned char>(d[1]);
    if (to == 0) { presence_sealed_came(p->player, d); return; }   // (for this host itself)
    const std::uint64_t now = b3native::online::LinkEnd::now_ms();
    auto& [since, n] = g_seal_rate[p->index];
    if (now - since > 10000) { since = now; n = 0; }
    b3native::online::Addr tep;
    if (++n > 4 || to == p->index || !g_link.endpoint_of(to, &tep)) return;
    d[1] = static_cast<char>(p->index);
    g_link.send(tep, d);
}
// the review (2026-12-22): a friend removed -- a new presence id (the removed one can no longer find this player), sent
// to every remaining friend: at once to those seen online ('Z': this player's key, then the id sealed to the friend's key
// and signed), the others when next seen online this run, or played with ('Y' over the link, as always)
std::vector<b3native::online::Key32> g_presence_owed;
// (kept beside the key, so a restart before they are seen loses none: one friend's key a line, 64 hex digits; never in
// a bug report -- bug_report.h's list of files)
constexpr const char* kPresenceOwedFile = "presence_owed.txt";
void presence_owed_save() {   // (written beside, then renamed over it: a cut-off write never leaves half a list)
    std::error_code ec;
    const std::filesystem::path p = my_key_dir() / kPresenceOwedFile;
    if (g_presence_owed.empty()) { std::filesystem::remove(p, ec); return; }
    if (!b3io::replace_file(p, b3native::online::presence_owed_text(g_presence_owed)))
        std::fprintf(stderr, "[online-host] presence: the friends still owed the new id not kept\n");
}
void presence_owed_load_once() {
    static bool done = false;
    if (done || !my_player_key()) return;
    done = true;
    // (read with limits, friends.h parse_presence_owed: at most its size, a line no longer than its limit; a broken file --
    //  too big, a long line, a line that is no key -- ignored whole, said without the folder: the log goes into reports)
    std::ifstream f(my_key_dir() / kPresenceOwedFile, std::ios::binary);
    if (!f) return;
    std::string text(b3native::online::kOwedMaxBytes + 1, '\0');
    f.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(f.gcount()));
    std::vector<b3native::online::Key32> keys;
    if (!b3native::online::parse_presence_owed(text, &keys)) {
        std::fprintf(stderr, "[online-host] presence: the kept list of friends owed the new id is broken: ignored\n");
        return;
    }
    for (const auto& k : keys)
        if (my_friends().is_friend(k) && std::find(g_presence_owed.begin(), g_presence_owed.end(), k) == g_presence_owed.end()) g_presence_owed.push_back(k);
    if (!g_presence_owed.empty())
        std::fprintf(stderr, "[online-host] presence: %zu friends still to be sent the new id (kept from before)\n", g_presence_owed.size());
}
void presence_owed_tick() {
    presence_owed_load_once();
    if (g_presence_owed.empty() || !my_player_key() || g_my_key.hidden || !g_link.is_open()) return;
    const std::size_t was = g_presence_owed.size();
    for (auto it = g_presence_owed.begin(); it != g_presence_owed.end();) {
        const auto s = g_seen.find(*it);
        if (!my_friends().is_friend(*it)) { it = g_presence_owed.erase(it); continue; }
        if (s == g_seen.end() || s->second.state < 2 || s->second.ep.unspecified()) { ++it; continue; }
        // (one unacknowledged datagram, then forgotten -- lost, or the friend just gone, its copy kept the old
        //  id and no longer found this player: sent 5 times, a second apart, as invites are)
        static std::map<b3native::online::Key32, b3native::online::retry::Repeat> sends;   // (online_retry.h: 5 times, 1 s apart)
        b3native::online::retry::Repeat& rep = sends[*it];
        const std::uint64_t now = b3native::online::LinkEnd::now_ms();
        if (!rep.due(now)) { ++it; continue; }
        const std::string sealed = b3native::online::seal_presence(g_my_key, *it, 0, g_my_key.presence);
        if (!sealed.empty()) {
            g_link.send_raw(s->second.ep, std::string(1, 'Z') + std::string(reinterpret_cast<const char*>(g_my_key.pub.data()), 32) + sealed);
            if (rep.sent == 0)
                std::fprintf(stderr, "[online-host] presence: this player's new id sent to a friend online (key %s; 5 times, a second apart)\n",
                             b3native::online::fingerprint_hex(b3native::online::key_fingerprint(*it)).substr(0, 8).c_str());
        }
        rep.did(now);
        if (!rep.over()) { ++it; continue; }
        sends.erase(*it);
        it = g_presence_owed.erase(it);
    }
    if (g_presence_owed.size() != was) presence_owed_save();
}
void presence_raw_came(const std::string& d) {   // ('Z' key(32) sealed(130): from a friend's key only)
    if (d.size() != b3native::online::LinkEnd::kPresenceRawSize) return;
    b3native::online::Key32 from{};
    std::copy(d.begin() + 1, d.begin() + 33, from.begin());
    presence_sealed_came(from, d.substr(33));
}
void presence_renew_after_removal() {
    if (!my_player_key() || !b3native::online::new_presence_id(&g_my_key)) return;
    std::string why;
    if (!b3native::online::save_key(my_key_dir(), g_my_key, &why)) std::fprintf(stderr, "[online-host] the new presence id not kept: %s\n", why.c_str());
    g_presence_sent.clear();   // (each friend met again gets the new one over the link)
    g_presence_share.clear();
    g_presence_owed.clear();
    for (const auto& f : my_friends().friends()) g_presence_owed.push_back(f.pub);
    presence_owed_save();
    g_next_presence = 0;   // (announced under the new id at the next walk)
    std::fprintf(stderr, "[online-host] presence: a friend removed: a new presence id, for the %zu remaining friends\n", g_presence_owed.size());
    presence_owed_tick();
}
bool presence_payload(const b3native::online::Addr& ep, const std::string& d) {
    if (d.empty() || d[0] != 'Y') return false;
    const b3native::online::LinkPeer* p = g_link.peer(ep);
    if (d.size() == 1) {   // (our id acknowledged by this friend: not sent again this link)
        if (p && p->keyed) {
            auto it = g_presence_share.find(p->player);
            if (it != g_presence_share.end() && !it->second.acked) {
                it->second.ack();
                std::fprintf(stderr, "[online-host] presence: this player's id acknowledged by a friend (key %s)\n", b3native::online::fingerprint_hex(b3native::online::key_fingerprint(p->player)).substr(0, 8).c_str());
            }
        }
        return true;
    }
    if (d.size() != 17 || !p || !p->keyed || !my_friends().is_friend(p->player)) return true;   // (a friend's only: anyone else's dropped, unacknowledged -- sent again)
    g_link.send(ep, std::string(1, 'Y'));   // (taken: acknowledged -- a bare 'Y', which a copy without acknowledgements drops as any short 'Y')
    g_presence_share[p->player].their_id_came();   // (it is our friend and has us: ours to it again, if it never acknowledged)
    std::array<std::uint8_t, 16> id{};
    for (std::size_t i = 0; i < id.size(); ++i) id[i] = static_cast<std::uint8_t>(d[1 + i]);
    if (id != std::array<std::uint8_t, 16>{} && my_friends().set_presence(p->player, id)) {
        friends_save();
        std::fprintf(stderr, "[online-host] presence: a friend's id kept (key %s)\n", b3native::online::fingerprint_hex(b3native::online::key_fingerprint(p->player)).substr(0, 8).c_str());
    }
    return true;
}
void link_poll_host() {
    if (!link_open()) return;
    b3native::online::Addr ep; std::string d;
    while (g_link.recv(&ep, &d)) {
        // (finding 3, the review's check: a move made by this recv's own reads -- NETTHREAD=0 -- applied before its payloads)
        for (const auto& [from, to] : g_link.take_moved()) g_remote.peer_moved(from, to);
        if (g_hub.on_payload(g_link, ep, d, 0, [](unsigned f, std::string raw) { b3native::online::relay_push(f, std::move(raw)); })) continue;
        if (presence_payload(ep, d)) continue;   // item 8a: a friend's presence id
        if (!d.empty() && d[0] == 'y') { presence_relay(ep, d); continue; }   // item 8a: a sealed one between joiners, passed on
        if (d.size() == 2 && d[0] == 'R') {   // stage 4: a joiner's READY
            for (unsigned i = 1; i <= 5; ++i) {
                b3native::online::Addr e;
                if (g_link.endpoint_of(i, &e) && e == ep) g_ready_bits = d[1] ? (g_ready_bits | 1u << i) : (g_ready_bits & ~(1u << i));
            }
            continue;
        }
        if (d.size() == 2 && d[0] == 'J') {   // RESULTS: a joiner's To the room (1) or its leaving RESULTS (0)
            // (the sender by its link's own index -- as the relay finds it: after a race the seats' endpoint table may not
            //  name it yet)
            const b3native::online::LinkPeer* from = g_link.peer(ep);
            const unsigned i = from && from->keyed ? from->index : 0;
            if (i >= 1 && i < 32) {
                const std::uint32_t was = g_results_wait_bits;
                g_results_wait_bits = d[1] ? (g_results_wait_bits | 1u << i) : (g_results_wait_bits & ~(1u << i));
                if (g_results_wait_bits != was)
                    std::fprintf(stderr, "[online-host] %llu: RESULTS: player %u %s\n", static_cast<unsigned long long>(vblank_count()), i, d[1] ? "pressed To the room: waits for this host" : "no longer waits");
            } else {
                std::fprintf(stderr, "[online-host] %llu: RESULTS: a To the room from a peer with no index (dropped)\n", static_cast<unsigned long long>(vblank_count()));
            }
            continue;
        }
        g_remote.on_payload(g_link, g_lobby, ep, d, route);
        lobby_log();
    }
    // the players in this host's games: a player's share of the link's receive queue, the rest a stranger's (link_end.h)
    static std::vector<std::string> in_game_was;
    std::vector<std::string> now = g_lobby.players_in_games();
    std::sort(now.begin(), now.end());
    if (now != in_game_was || !g_link.in_game_set()) {   // (and once as a host's link opens: until a joiner is seated, every keyed peer a stranger)
        std::set<b3native::online::Key32> keys;
        for (const std::string& w : now)
            if (w.size() == 32) {
                b3native::online::Key32 k{};
                std::copy(w.begin(), w.end(), k.begin());
                keys.insert(k);
            }
        g_link.set_in_game(std::move(keys));
        in_game_was = std::move(now);
    }
}
// clocksync (platform.h online_send_race_base, race_clock.h): the host's race base as this joiner's counter has it
b3native::online::RaceClockSync g_clock;
std::string g_ready_list;   // (the pre-race data: the host's last 'L' list, a joiner's)
int g_clock_delay = 0;
std::uint64_t g_clock_rtt = 0, g_clock_vb = 0;
void race_base_came(const std::string& d) {   // 'C' race(1) t_host(2)
    std::uint64_t rtt = 0;
    for (const auto& [n, ms] : g_link.pings_min()) if (ms && (!rtt || ms < rtt)) rtt = ms;   // (a joiner: its one peer, the host)
    std::uint16_t now = b3host::load<std::uint16_t>(0x004E2A14u);   // (CB3NetworkManager::muFrameCount; 0xFFFF read as 0, as the game does)
    if (now == 0xFFFF) now = 0;
    const int delay = static_cast<int>(double(rtt) * 59.94 / 2000.0 + 0.5);
    const std::uint8_t race = static_cast<std::uint8_t>(d[1]);
    const std::uint16_t t_host = static_cast<std::uint16_t>(static_cast<std::uint8_t>(d[2]) << 8 | static_cast<std::uint8_t>(d[3]));
    g_clock.heard(race, t_host, now, delay, vblank_count());
    g_clock_delay = delay;
    g_clock_rtt = rtt;
    g_clock_vb = vblank_count();
    std::fprintf(stderr, "[online-host] %llu: clocksync: the host's race %u at its frame %u came (counter %u here, the link's lowest round trip "
                 "%llu ms: %d frames one way) -> base %u (best of %u: %u)\n", static_cast<unsigned long long>(vblank_count()), unsigned(race),
                 unsigned(t_host), unsigned(now), static_cast<unsigned long long>(rtt), delay,
                 unsigned(static_cast<std::uint16_t>(now - t_host - delay)), g_clock.heard(), unsigned(g_clock.base()));
}
// The joiner: what the host sent (a frame for one of its sessions)
void link_poll_join() {
    if (!link_open()) return;
    if (std::string n = g_link.host_name(); !n.empty() && n != g_host_name_kept) g_host_name_kept = n;   // (kept from its welcome on: the words after its game has gone)
    b3native::online::Addr ep; std::string d;
    while (g_link.recv(&ep, &d)) {
        // only the host's link speaks: where it is now (session10: the session follows a host whose address changed)
        if (ep != g_link.host_endpoint()) continue;
        if (d.size() >= 2 && d[0] == 'V') { b3native::online::relay_push(static_cast<unsigned char>(d[1]), d.substr(2)); continue; }   // the relay
        if (presence_payload(ep, d)) continue;   // item 8a: a friend's presence id
        if (d.size() == b3native::online::kSealedPresenceSize && d[0] == 'y') {   // item 8a: another joiner's, sealed, through the host
            const unsigned from = static_cast<unsigned char>(d[1]);
            if (from < g_menus_seat_key.size()) presence_sealed_came(g_menus_seat_key[from], d);
            continue;
        }
        if (d.size() == 4 && d[0] == 'C') { race_base_came(d); continue; }   // clocksync: the host's race frame (race_clock.h)
        if (d.size() == 1 && d[0] == 'k' && !g_kicked) {   // §7: put out of the host's game (kicked): leave at once
            g_kicked = true;
            g_kicked_by = g_link.host_name();
            std::fprintf(stderr, "[online-host] %llu: put out of the game by its host (%s)\n", static_cast<unsigned long long>(vblank_count()), g_kicked_by.c_str());
            continue;
        }
        if (d.size() == 5 && d[0] == 'M') {   // stage 4: the host's READY mask
            g_ready_mask = static_cast<std::uint32_t>(static_cast<std::uint8_t>(d[1])) << 24 | static_cast<std::uint32_t>(static_cast<std::uint8_t>(d[2])) << 16 |
                           static_cast<std::uint32_t>(static_cast<std::uint8_t>(d[3])) << 8 | static_cast<std::uint8_t>(d[4]);
            continue;
        }
        if (d.size() >= 2 && d[0] == 'L') {   // the pre-race data: the host's players' loaded list
            const bool same = online_ready_text(d) == online_ready_text(g_ready_list);   // [menus hook] (logged when an entry changes: the tail's seconds every second)
            g_ready_list = d;
            if (!same) std::fprintf(stderr, "[online-host] %llu: the players' loaded list from the host: %s\n", static_cast<unsigned long long>(vblank_count()), online_ready_text(d).c_str());
            continue;
        }
        if (d.size() == 5 && d[0] == 'G') {   // (the host has no such session -- this copy's network changed in
            // its ROOM and the host retired the old endpoint with its seat: the session closed here, so the game raises its own
            // DISCONNECTED and the player is told and back on the hub, never left in a ROOM that no longer reaches anyone)
            const std::uint32_t gs = static_cast<std::uint8_t>(d[1]) << 24 | static_cast<std::uint8_t>(d[2]) << 16 | static_cast<std::uint8_t>(d[3]) << 8 | static_cast<std::uint8_t>(d[4]);
            auto gi = g_sessions.find(gs);
            if (gi != g_sessions.end() && gi->second.connected && !gi->second.gate.g_closes()) {
                std::fprintf(stderr, "[online-host] %llu: a 'G' for lobby session %u before the host answered on it: an answer to something sent before its "
                                     "connection, kept open\n", static_cast<unsigned long long>(vblank_count()), gs);
            } else if (gi != g_sessions.end() && gi->second.connected) {
                std::fprintf(stderr, "[online-host] %llu: the host has no lobby session %u any more (its seat dropped): closed here, the game told\n",
                             static_cast<unsigned long long>(vblank_count()), gs);
                gi->second.connected = false;
                gi->second.gate.close();   // (with connected: nothing more sent on it)
                gi->second.pending.clear();
                g_ticker.close(gs);
                gi->second.close_frame = true;
                if (gi->second.recv) deliver_close(gi->second);
            }
            continue;
        }
        if (d.size() < 5 || d[0] != 'F') continue;
        const std::uint32_t sess = static_cast<std::uint8_t>(d[1]) << 24 | static_cast<std::uint8_t>(d[2]) << 16 | static_cast<std::uint8_t>(d[3]) << 8 | static_cast<std::uint8_t>(d[4]);
        auto it = g_sessions.find(sess);
        if (it == g_sessions.end() || !it->second.connected) continue;
        it->second.gate.heard();
        for (const auto& f : b3native::online::decode_frames(d.substr(5))) {
            std::fprintf(stderr, "[online-host] %llu (from the host, session %u) -> %s %s\n", static_cast<unsigned long long>(vblank_count()), sess, b3native::online::fcc_text(f.kind).c_str(), b3native::online::fcc_text(static_cast<std::uint32_t>(f.code)).c_str());
            enqueue(it->second, f);
        }
        lobby_flush(it->second);
    }
}
// resends due and keepalives; a joiner gone for good: its players leave their games and its sessions close (as a dropped
// TCP connection on EA's server); a joiner whose host is gone says hello again (link_end.h)
// IPv6 step f2 (a long-running host's DHT entry must not go stale): every 30 s the link's IPv6 address checked
// against the system's list (check_bound_v6); when the temporary address rotated (the bound one deprecated and a newer
// one picked, or gone) the link's and the game socket's IPv6 sides are bound again, the new one offered, and every
// announce made again at once. A deprecated one still works: not mid-race (the pairs would lose that path); a gone one
// at once. Not in checks that fix the address (B3NATIVE_ONLINE_BIND6)
void (*g_game_v6_rebinder)(const b3native::online::Addr&) = nullptr;
void v6_follow(std::uint64_t now) {
    namespace on = b3native::online;
    static std::uint64_t next = 0;
    if (now < next || std::getenv("B3NATIVE_ONLINE_BIND6")) return;
    next = now + 30000;
    const on::Addr bound = g_link.v6_addr();
    const std::vector<on::LocalV6> list = on::local_v6_list();
    on::Addr to;
    const on::V6Bound v = on::check_bound_v6(bound, list, on::local_v6(), &to);
    if (v == on::V6Bound::kKeep) return;
    if (v == on::V6Bound::kGone) {
        static bool said = false;
        if (!said) std::fprintf(stderr, "[online-host] IPv6: %s is gone and nothing takes its place (IPv4 only)\n", on::addr_short(bound).c_str());
        said = true;
        return;
    }
    bool listed = false;
    for (const on::LocalV6& l : list) listed = listed || l.addr.same_host(bound);
    if (g_racing && listed) { next = now + 5000; return; }   // (deprecated, still working: after the race)
    g_link.rebind_v6(to);
    if (g_game_v6_rebinder) g_game_v6_rebinder(to);
    g_next_announce = 0;       // (the code's host entry, the public list's and the presence: announced again now, from the
    g_next_pub_announce = 0;   //  new address)
    g_next_presence = 0;
    std::fprintf(stderr, "[online-host] IPv6: the address rotated (%s -> %s): bound again, announced again\n", on::addr_short(bound).c_str(),
                 on::addr_short(to).c_str());
}
void link_tick() {
    presence_tick();   // (item 8a)
    presence_owed_tick();   // (a new presence id: to friends as they are seen online)
    g_link.tick();
    {   // (checks, --strict: B3NATIVE_ONLINE_TEST_KICK_AT=<n>: the host puts its first joiner out n VBlanks after it came in --
        //  pkgcheck step kick; on the moment, not a fixed VBlank)
        static const std::uint64_t after = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_KICK_AT"); return e && *e ? std::strtoull(e, nullptr, 10) : 0ull; }();
        static bool done = false;
        static std::uint64_t in_at = 0;
        b3native::online::Key32 k{};
        if (after && !done && !b3native::online::joining() && g_link.player_of(1, &k)) {
            if (!in_at) in_at = vblank_count();
            else if (vblank_count() >= in_at + after) { done = true; online_kick(k); }
        }
    }
    if (!b3native::online::joining()) {   // stage 4: READY -- the room's, cleared as a race starts; the mask relayed when it changes
        if (g_racing) { g_ready_bits = 0; g_results_wait_bits = 0; }
        ready_relay();
    }
    v6_follow(b3native::online::LinkEnd::now_ms());
    // (the hellos' time reserved a day ahead: its own file, written on a thread of its own -- never the game thread's
    // disk wait, a race may be running; the review's check)
    if (const std::uint64_t keep = g_hello_clock.to_keep(); keep && my_player_key()) {
        std::thread([dir = my_key_dir(), keep] {
            if (!b3native::online::save_hello_time(dir, keep)) std::fprintf(stderr, "[online-host] the hello time not kept\n");
        }).detach();
    }
    for (const auto& [from, to] : g_link.take_moved()) g_remote.peer_moved(from, to);   // (finding 3: its sessions follow a move)
    for (const b3native::online::Addr& lost : g_link.take_lost()) g_remote.peer_lost(g_lobby, lost, route);
}
// `htps` (online 1): a transfer is a URL asked for (`get`) and the port's own short text for it, handed over by `data` in the
// receive buffer: a delivery with the bytes and result 0, then one with none and result -1 (the end). Nothing comes from EA's
// servers (docs/online-native.md 2.3): the terms and the news are the port's words.
struct Http { std::string url; std::string body; std::uint32_t total = 0; bool sent = false; };
std::map<std::uint32_t, Http> g_http;
std::uint32_t g_next_http = 1;
std::string http_text(const std::string&) {
    // the game's page reader (func_0043FF50) takes the text between "%}" and "%{" [C strings 0x4D2180, 0x4D2188]
    return "%}\nBurnout 3 online play on this computer.\nThe lobby runs inside the game you started; no server of any company is used.\n%{";
}
// `name` (online 1): EA's host names and dotted addresses resolve (the names to the lobby's address); nothing else does
std::uint32_t g_next_mangle = 1;
std::map<std::uint32_t, std::string> g_lookups;
std::uint32_t g_next_lookup = 1;
std::uint32_t resolve_name(const std::string& n) {
    unsigned a, b, c, d;
    char tail;
    if (std::sscanf(n.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) == 4 && a < 256 && b < 256 && c < 256 && d < 256) return a << 24 | b << 16 | c << 8 | d;
    if (n.size() > 7 && n.compare(n.size() - 7, 7, ".ea.com") == 0) return b3native::online::kLobbyAddr;
    return 0;
}
// the bytes of a send list: pairs {length, address} up to a zero pair
std::string read_list(gaddr list) {
    std::string bytes;
    for (unsigned i = 0; i < 8; ++i) {
        const std::uint32_t len = ld(list + 8 * i), at = ld(list + 8 * i + 4);
        if (!len && !at) break;
        if (len > 0x10000u) break;
        for (std::uint32_t k = 0; k < len; ++k) bytes += static_cast<char>(b3host::load<std::uint8_t>(at + k));
    }
    return bytes;
}

// The reply word of a waited-for `netw` call with the selector in the call's fourth word (online)
std::int32_t online_reply(std::uint32_t service, std::uint32_t function, std::uint32_t sel, gaddr recv, std::uint32_t recvlen) {
    if (service == fourcc("netw")) {
        if (function == fourcc("crea")) return 1;
        if (function == fourcc("star")) return 0;   // the network is up
        if (function == fourcc("stat")) {
            if (sel == fourcc("host") || sel == fourcc("addr")) return static_cast<std::int32_t>(local_address());
            if (sel == fourcc("plug")) return 1;    // the cable
            if (sel == fourcc("type")) return 4;    // bit 2: broadband (ethernet)
            if (sel == fourcc("macx") && recv && recvlen >= 6)
                for (unsigned i = 0; i < 6; ++i) b3host::store<std::uint8_t>(recv + i, kMac[i]);
            return 0;
        }
        return 0;
    }
    if (service == fourcc("sess") && function == fourcc("crea")) return g_next_session++;
    return reply_word(service, function);
}

}  // namespace

// int RpcBind(RpcBindCtx *bind, int service, int function): 1 when bound now, 0 when the context already held the
// binding, -1 (index and serial 0, as retail's miss) for a function the IRX does not have.
void dirtysock_bind(const CallArgs& a, CallResult& r) {
    const gaddr bind = u32(a, 0);
    const std::uint32_t service = u32(a, 1), function = u32(a, 2);
    std::int32_t k = -1;
    for (std::size_t i = 0; i < sizeof kBindings / sizeof kBindings[0]; ++i)
        if (kBindings[i].service == service && kBindings[i].function == function) k = static_cast<std::int32_t>(i + 1);
    if (k < 0) {
        st(bind + 8, function);
        st(bind + 4, service);
        st(bind + 0xC, 0);
        st(bind, 0);
        ret(r, -1);
        return;
    }
    if (ld(bind + 4) == service && ld(bind + 8) == function && ld(bind) == static_cast<std::uint32_t>(k) &&
        ld(bind + 0xC) == kSerial) {
        ret(r, 0);
        return;
    }
    st(bind + 8, function);
    st(bind + 4, service);
    st(bind, static_cast<std::uint32_t>(k));
    st(bind + 0xC, kSerial);
    ret(r, 1);
}

// The call: a waited-for one (done 1) gets its reply word at done_arg and its reply area (recv, recvlen) cleared; a
// callback (done another address) is never made, since nothing arrives. Returns 0.
void dirtysock_call(const CallArgs& a, CallResult& r) {
    const gaddr bind = u32(a, 0);
    const std::uint32_t recv = u32(a, 6), recvlen = u32(a, 7);
    const std::uint32_t done = ld(a.sp), done_arg = ld(a.sp + 8);
    const std::uint32_t service = ld(bind + 4), function = ld(bind + 8);
    const bool online = online_enabled();
    if (done == 1) {
        if (recv && recvlen && recvlen < 0x10000u)
            for (std::uint32_t i = 0; i < recvlen; ++i) b3host::store<std::uint8_t>(recv + i, 0);
        std::int32_t reply = online ? online_reply(service, function, u32(a, 3), recv, recvlen) : reply_word(service, function);
        if (online_host_enabled() && service == fourcc("mngl")) {
            // EA's NAT helper (section 2.3): a handle, and `cmpl` reports at once that the peer was found: the adaptor's address, port 3658
            if (function == fourcc("crea")) {
                reply = static_cast<std::int32_t>(g_next_mangle++);
                std::fprintf(stderr, "[online-host] mngl create %d\n", reply);
            } else if (function == fourcc("cmpl")) {
                reply = 1;
                if (recv && recvlen >= 8) { st(recv, local_address()); st(recv + 4, 3658u); }
            }
        }
        if (online_host_enabled() && service == fourcc("name")) {
            if (function == fourcc("look")) {   // the name text is the send block; the handle goes to the lookup's id word
                std::string n;
                for (unsigned i = 0; i < 0x100 && b3host::load<std::uint8_t>(u32(a, 4) + i); ++i) n += static_cast<char>(b3host::load<std::uint8_t>(u32(a, 4) + i));
                reply = static_cast<std::int32_t>(g_next_lookup++);
                g_lookups[static_cast<std::uint32_t>(reply)] = n;
                std::fprintf(stderr, "[online-host] name lookup %s -> %08x\n", n.c_str(), resolve_name(n));
            } else if (function == fourcc("done")) {   // 1 resolved, -1 not
                reply = resolve_name(g_lookups[u32(a, 2)]) ? 1 : -1;
            } else if (function == fourcc("addr")) {
                reply = static_cast<std::int32_t>(resolve_name(g_lookups[u32(a, 2)]));
            } else if (function == fourcc("free")) {
                g_lookups.erase(u32(a, 2));
            }
        }
        if (online_host_enabled() && service == fourcc("htps")) {
            if (function == fourcc("info")) {   // 'body': the page's length (the poll func_00335FD0 reads it); 'code' [G]: 200
                const Http& h = g_http[u32(a, 2)];
                reply = u32(a, 3) == fourcc("body") ? static_cast<std::int32_t>(h.total) : u32(a, 3) == fourcc("code") ? 200 : 0;
            } else if (function == fourcc("crea")) {
                reply = static_cast<std::int32_t>(g_next_http++);
                g_http[static_cast<std::uint32_t>(reply)] = Http{};
            } else if (function == fourcc("get ") || function == fourcc("post")) {
                Http& h = g_http[u32(a, 2)];
                h = Http{};
                const gaddr at = function == fourcc("get ") ? u32(a, 4) : ld(u32(a, 4) + 4);
                for (unsigned i = 0; i < 0x200 && b3host::load<std::uint8_t>(at + i); ++i) h.url += static_cast<char>(b3host::load<std::uint8_t>(at + i));
                h.body = http_text(h.url);
                h.total = static_cast<std::uint32_t>(h.body.size());
                stub_note("htps get", "the port's own text for a page (no request leaves the process)");
                std::fprintf(stderr, "[online-host] htps %s %s\n", function == fourcc("get ") ? "get" : "post", h.url.c_str());
            }
        }
        if (online && service == fourcc("sess") && function == fourcc("crea")) g_sessions[static_cast<std::uint32_t>(reply)] = Session{};
        if (online_host_enabled() && service == fourcc("sess") && function == fourcc("stat") && recv && recvlen >= 0x30) {
            // the session's state block: +0 state, +4 output space, +8 secure, +0xC crypto, +0x10 the peer's sockaddr, +0x20 the
            // local one (family, port, address; big end first as ProtoAriesStatus reads them) [G: the IRX's state words]
            const Session& se = g_sessions[u32(a, 2)];
            auto sa = [&](gaddr at, std::uint32_t addr, std::uint32_t port) {
                b3host::store<std::uint8_t>(at, 2);
                b3host::store<std::uint8_t>(at + 2, static_cast<std::uint8_t>(port >> 8));
                b3host::store<std::uint8_t>(at + 3, static_cast<std::uint8_t>(port));
                for (unsigned i = 0; i < 4; ++i) b3host::store<std::uint8_t>(at + 4 + i, static_cast<std::uint8_t>(addr >> (24 - 8 * i)));
            };
            st(recv, se.connected ? 2u : 0u);
            st(recv + 4, 0x8000u);
            if (se.connected) {
                sa(recv + 0x10, se.peer_addr, se.peer_port);
                sa(recv + 0x20, local_address(), 0xC000u + u32(a, 2));
            }
        }
        if (done_arg) st(done_arg, static_cast<std::uint32_t>(reply));
    } else if (online_host_enabled() && service == fourcc("htps")) {
        Http& h = g_http[u32(a, 2)];
        if (function == fourcc("data") && done > 1 && recv && recvlen) {
            if (!h.sent && !h.body.empty()) {
                const std::uint32_t n = static_cast<std::uint32_t>(std::min<std::size_t>(h.body.size(), recvlen));
                for (std::uint32_t i = 0; i < n; ++i) b3host::store<std::uint8_t>(recv + i, static_cast<std::uint8_t>(h.body[i]));
                h.body.erase(0, n);
                g_deliveries.push_back({done, n, done_arg, 0});
            } else {
                h.sent = true;
                g_deliveries.push_back({done, 0, done_arg, -1});   // the transfer is complete
            }
        } else if (function == fourcc("dest")) {
            g_http.erase(u32(a, 2));
        }
    } else if (online && service == fourcc("sess") && online_host_enabled()) {
        const std::uint32_t handle = u32(a, 2);
        Session& se = g_sessions[handle];
        if (trace()) std::fprintf(stderr, "[online-host-trace] sess %.4s h=%u done=%x\n", reinterpret_cast<const char*>(&(const std::uint32_t&)(__builtin_bswap32(function))), handle, done);
        if (function == fourcc("conn")) {
            // the list: {0x10, the address block}, {the name's length, the name}
            const gaddr list = u32(a, 4);
            const gaddr blk = ld(list + 4), nm = ld(list + 12);
            std::string name;
            if (nm && ld(list + 8) < 0x100u) for (std::uint32_t i = 0; i + 1 < ld(list + 8); ++i) name += static_cast<char>(b3host::load<std::uint8_t>(nm + i));
            se.peer_port = static_cast<std::uint32_t>(b3host::load<std::uint8_t>(blk + 2)) << 8 | b3host::load<std::uint8_t>(blk + 3);
            se.peer_addr = 0;
            for (unsigned i = 0; i < 4; ++i) se.peer_addr = se.peer_addr << 8 | b3host::load<std::uint8_t>(blk + 4 + i);
            if (!se.peer_addr) se.peer_addr = b3native::online::kLobbyAddr;   // a name: the lobby's address (the name rows map EA's names to it)
            se.connected = true;
            se.gate.connect();
            stub_note("sess conn", "taken; the embedded lobby answers (online-host)");
            if (b3native::online::joining()) {   // the host's lobby, over the link; the keepalives are this copy's own
                if (link_open()) {
                    std::string body;
                    for (int i = 3; i >= 0; --i) body += static_cast<char>(se.peer_addr >> (8 * i));
                    for (int i = 3; i >= 0; --i) body += static_cast<char>(se.peer_port >> (8 * i));
                    link_send_host(link_packet('C', handle, body + name));
                    g_ticker.connect(handle, se.peer_addr, static_cast<int>(se.peer_port), name);
                    g_ticker.take_log();
                }
            } else {
                auto fr = g_lobby.connect(handle, se.peer_addr, static_cast<int>(se.peer_port), name);
                if (!my_player_name().empty())
                    g_lobby.set_player_name(handle, my_player_name(), my_player_key() ? g_my_key.number : 0xFFFF);   // online M7: this player's name
                route(handle, fr);
                lobby_log();
            }
        } else if (function == fourcc("send")) {
            const std::string bytes = read_list(u32(a, 4));
            if (b3native::online::joining() && !se.gate.may_send()) {
                // (a frame on a session not connected -- the game's DISC on its buddy session as it signs in, before connecting
                //  it: kept here. On the link, the host -- without the session -- answered 'G', and a round trip later that
                //  closed the session connected meanwhile: every join over a slower link failed)
                for (const auto& f : b3native::online::decode_frames(bytes))
                    std::fprintf(stderr, "[online-host] %llu (session %u, not connected) %s: not sent\n", static_cast<unsigned long long>(vblank_count()), handle,
                                 b3native::online::fcc_text(f.kind).c_str());
            } else if (b3native::online::joining()) {
                if (link_open()) link_send_host(link_packet('F', handle, bytes));
                for (const auto& f : b3native::online::decode_frames(bytes)) {
                    if (f.kind == b3native::online::fcc("gjoi")) g_join_session = handle;   // (the ROOM's chat: the game's own session)
                    if (f.kind == b3native::online::fcc("rank")) record_online_race(f.body);   // (RECORDS: this race, as this copy saw it)
                    if (f.kind == b3native::online::fcc("move")) g_launched = false;   // (racestart: a room again)
                }
                for (const auto& f : b3native::online::decode_frames(bytes))
                    std::fprintf(stderr, "[online-host] %llu (to the host, session %u) <- %s\n", static_cast<unsigned long long>(vblank_count()), handle, b3native::online::fcc_text(f.kind).c_str());
            } else {
                for (auto f : b3native::online::decode_frames(bytes)) {
                    const bool made = f.kind == b3native::online::fcc("gcre");
                    if (made) { start_host_mapping(); dht_start_announce(); }   // this player hosts: the router's ports, the DHT
                    // (a game made: "no new game" cleared now -- the ONLINE page sets it on every arrival, and it was cleared only in
                    //  the waiting room: a player joining while this host still chose its car was told the game was over)
                    if (made && g_link.is_open() && g_link.no_new_game()) g_link.set_no_new_game(false);
                    if (made) f.body = no_rank_limit(f.body);
                    f.body = with_max_players(f.body);   // (CREATE GAME's PLAYERS)
                    if (f.kind == b3native::online::fcc("rank")) record_online_race(f.body);   // (RECORDS: this race, as this copy saw it)
                    if (f.kind == b3native::online::fcc("move")) g_launched = false;   // (racestart: a room again)
                    route(handle, g_lobby.receive(handle, f));
                    if (made) { g_code_session = handle; g_code_said = 0; g_code_said_session = 0; }   // (its code said in its waiting room: online_waiting_room -- a new game: once more, its chat new)
                }
                lobby_log();
            }
        } else if (function == fourcc("disc") || function == fourcc("unli") || function == fourcc("dest")) {
            se.connected = false;
            se.gate.close();
            se.pending.clear();
            se.lists.clear();   // (the game's lists start again with its next connection)
            if (function == fourcc("dest") && se.arg) {   // (the game frees its ProtoAries right after 'dest' [0x402C08]: a
                // delivery still queued for it would write its count, offset and pending into that freed block at the next
                // RpcDone -- or into the next session given the same block)
                const std::size_t before = g_deliveries.size();
                g_deliveries.erase(std::remove_if(g_deliveries.begin(), g_deliveries.end(), [&](const Delivery& d) { return d.arg == se.arg; }), g_deliveries.end());
                if (g_deliveries.size() != before) std::fprintf(stderr, "[online-host] a session destroyed: %zu delivery(ies) queued for it dropped\n", before - g_deliveries.size());
            }
            if (function == fourcc("dest")) se.recv = 0;   // a waiting receive survives a disconnect (the game's ProtoAries keeps its `pending` flag set until a frame comes)
            if (b3native::online::joining()) {
                if (link_open()) link_send_host(link_packet('D', handle, ""));
                g_ticker.close(handle);
            } else {
                g_lobby.close(handle);
            }
        } else if (function == fourcc("recv") && done > 1 && recv && recvlen >= 12) {
            se.recv = recv;
            se.recvlen = recvlen;
            se.callback = done;
            se.arg = done_arg;
            if (se.close_frame) deliver_close(se);   // (a session its host no longer has: the close frame)
            else lobby_flush(se);
        }
    } else if (online && service == fourcc("sess")) {
        const std::uint32_t handle = u32(a, 2);
        if (function == fourcc("conn")) {
            stub_note("sess conn", "taken; the session's close frame (cannot connect) follows");
            Session& se = g_sessions[handle];
            se.close_frame = true;
            if (se.recv) deliver_close(se);   // a receive was already waiting
        } else if (function == fourcc("disc") || function == fourcc("unli") || function == fourcc("dest")) {
            g_sessions[handle].close_frame = false;
        } else if (function == fourcc("recv") && done > 1 && recv && recvlen >= 12) {
            Session& se = g_sessions[handle];
            stub_note("sess recv", "a receive waiting");
            se.recv = recv;
            se.callback = done;
            se.arg = done_arg;
            if (se.close_frame) deliver_close(se);
        }
    }
    ret(r, 0);
}

// int RpcStartEE(int flags): the IRX loads (_alive 1), 0.
void dirtysock_start(const CallArgs&, CallResult& r) {
    st(kAlive, 1);
    ret(r, 0);
}
// int RpcStopEE(void): _alive 0, 0.
void dirtysock_stop(const CallArgs&, CallResult& r) {
    st(kAlive, 0);
    ret(r, 0);
}
// int RpcSync(void): every call is answered at once, 0.
void dirtysock_sync(const CallArgs&, CallResult& r) { ret(r, 0); }
// void RpcDone(void): no call completes later (online: the close frames queued by `sess recv` are delivered, the
// callback as the RPC layer calls it: the received length in the eighth argument, the call's done_arg in the ninth)
// the online side's work: the link (its keepalives, the hellos, the channel's resends), the DHT, the lobby's frames and
// keepalives. From RpcDone, and (racestart, 2026-12-12) once a VBlank from native_play when RpcDone did not run in it: the
// game calls RpcDone only while its lobby code runs, and stops at a race's launch, so a host that entered its race (or a
// joiner still loading) went silent to the other copies (no keepalives, no acknowledgements); a joiner slower to load than
// its host then took the host for gone. Guest memory is written (a frame into a waiting receive buffer) but the game is
// called back only from RpcDone (its deliveries).
std::uint64_t g_serviced_vblank = ~0ull;
std::uint64_t g_service_ns = 0;   // onlinelag: the service's wall time since native_play last took it (online_service_ns_take)
void online_service_body();
std::uint64_t online_service_ns_take() { const std::uint64_t n = g_service_ns; g_service_ns = 0; return n; }
void online_service() {
    const auto t0 = std::chrono::steady_clock::now();
    lobbysvc::owed_tick(b3native::online::LinkEnd::now_ms());
    online_service_body();
    g_service_ns += static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
}
void online_network_check(bool now) {
    namespace on = b3native::online;
    static const bool given = [] { const char* e = std::getenv("B3NATIVE_ONLINE_BIND"); return e && *e; }();   // (at start: kept)
    if (given) return;
    // (the address is kept to the network only once ONLINE was picked in the menu, `now`, which binds it; a copy started
    // online from the command line -- the checks: their copies on the loopback -- keeps the bind it started with)
    static bool managed = false;
    static std::uint64_t managed_at = 0;
    if (now && !managed) managed_at = on::LinkEnd::now_ms();
    if (now) managed = true;
    if (!managed) return;
    static std::uint64_t next = 0;
    const std::uint64_t t = on::LinkEnd::now_ms();
    if (!now && t < next) return;
    next = t + 2000;
    const char* cur = std::getenv("B3NATIVE_ONLINE_BIND");
    std::string nb;
    // (checks only, --strict: B3NATIVE_TEST_LAN_LATE_MS=<ms> -- no network address for that long after ONLINE is picked, then
    //  the real one: ONLINE picked before the network came)
    static const std::uint64_t lan_late = [] { const char* e = std::getenv("B3NATIVE_TEST_LAN_LATE_MS"); return e ? std::strtoull(e, nullptr, 10) : 0ull; }();
    // (=_SWAP_MS=<ms>: after that long the address becomes 127.0.0.1 -- a network change while in a ROOM)
    static const std::uint64_t lan_swap = [] { const char* e = std::getenv("B3NATIVE_TEST_LAN_SWAP_MS"); return e ? std::strtoull(e, nullptr, 10) : 0ull; }();
    std::uint32_t lan = lan_late && t < managed_at + lan_late ? 0u : on::lan_ip();
    if (lan_swap && t >= managed_at + lan_swap) lan = 0x7F000001u;
    const int ch = on::bind_change(cur, lan, &nb);   // (no network now: the last address kept until one comes)
    if (ch == 0) return;
    const bool first = ch == 1;
    const std::string was = first ? std::string() : on::shorten_ips(cur);
    const char* b = nb.c_str();
#ifdef _WIN32
    _putenv_s("B3NATIVE_ONLINE_BIND", b);
#else
    setenv("B3NATIVE_ONLINE_BIND", b, 1);
#endif
    // (ONLINE picked: the link and the game socket open there -- unless the link is already open: ONLINE was picked with no
    //  network, the link bound to 127.0.0.1, and this first address must reopen it, the game socket and the announces)
    const bool joined = g_link.keyed_peers() > 0 || g_link.host_confirmed();
    if (first && g_link.is_open() && joined)
        std::fprintf(stderr, "[online-host] network: the first address %s: the link kept on the loopback (players joined over it)\n", on::shorten_ips(b).c_str());
    if (first && !b3native::online::retry::reopen_on_first_address(g_link.is_open(), joined)) return;
    std::fprintf(stderr, "[online-host] network changed: this computer's address %s -> %s%s\n", was.c_str(), on::shorten_ips(b).c_str(),
                 g_racing ? " (mid-race: the race's own connection ends; bound again for what follows)" : "");
    // the link opened again there (a joiner says hello to its host again; a host still there keeps its index for the same
    // player key), the game socket on its port there, and this computer's presence and games announced again
    if (g_link.is_open()) {
        // (2026-12-24: a joiner's knowledge of its host kept over the reopen -- else a host that had left came back as a
        //  fresh one: hellos to it again, its own lobby taking this copy back, "host gone" lost mid-race)
        g_net.stop();   // (netthread: stopped before the link closes -- and before what it knew is read: no answer in between)
        if (on::joining()) g_link_reopen_since = b3native::online::LinkEnd::now_ms();   // (the link closed by the change: still holding its host until it is open again, 10 s at most)
        const std::uint64_t asked = g_link.rehello_since();   // (an earlier change's wait for the host, still running)
        const bool had = g_link.host_confirmed() || g_link.host_lost() || asked;
        const bool lost = g_link.host_lost(), done = g_link.host_done(), stopped = g_link.hellos_stopped();
        // (a host's joiners' lobby sessions and seats ended with the old link -- its peers go with the
        //  close, so none could be reported lost later; one who comes back signs in afresh)
        if (!on::joining()) g_remote.drop_all(g_lobby, route);
        g_link.close();
        g_link_tried = false;
        g_link_net_later = true;   // (the new link's thread only once its state is set: its first tick no hello to a host that left)
        link_open();
        g_link_net_later = false;
        if (on::joining() && g_link.is_open()) g_link.carry_over(had, lost, done, stopped, asked);
        if (g_link.is_open()) g_net.start();
    }
    on::run_new_address_hook();   // (platform_netcfg: online_game_socket_new_address)
    if (g_mapping_on) {   // (review: the router's ports asked again at the new address -- not renewed for the old one at
                          //  the old gateway; the old mappings left to expire there, that router being behind)
        host_mapping().stop(false);
        g_mapping_on = false;
        start_host_mapping();
        std::fprintf(stderr, "[online-host] network changed: the router's ports asked again from %s\n", on::shorten_ips(b).c_str());
    }
    dht_start_announce();
    g_next_pub_announce = 0;
}

void online_service_body() {
    g_serviced_vblank = vblank_count();
    if (online_host_enabled()) online_network_check(false);   // (netstep7; before the lock below: it may stop the network thread)
    const auto link_lock = g_link.lock();   // (netthread: the game thread's turn with the link, whole)
    if (online_host_enabled() && g_code_said == 1) say_invite_code();   // (the internet code once STUN found it)
    if (online_host_enabled()) {   // online 1: the lobby's keepalives, in the game's own time
        const std::uint32_t now = static_cast<std::uint32_t>(vblank_count() * 16683ull / 1000ull);
        const std::uint32_t epoch = static_cast<std::uint32_t>(std::time(nullptr));
        if (link_open()) { link_tick(); dht_tick(); public_tick(); invites_out_tick(b3native::online::LinkEnd::now_ms()); held_invites_tick(); two_player_tick(b3native::online::LinkEnd::now_ms()); }   // (an invite's resends: DHT or not)
        // (gone, or refused: another mod set; never once the game's start sequence began: the race's own "Lost connection")
        if ((online_host_gone() || ((g_mods_refused_set || !g_version_refused.empty() || online_game_port_failed()) && b3native::online::joining())) && !g_racing && !g_launched) {
            // the host quit (robustness pass, 2026-12-12): its lobby is gone with it; the joiner's lobby sessions say so (not
            // connected: the game's own DISCONNECTED question, said as "the host has left" by online_ui.h), not a room
            // that stays up with nobody behind it
            static std::uint64_t said = 0;
            bool any = false;
            // (phase B: online_ui takes this joiner to its own lobby at once -- online_host_gone; the game's own wait for these
            //  sessions, ~3500 VBlanks, then only a fallback)
            for (auto& kv : g_sessions) if (kv.second.connected) { kv.second.connected = false; kv.second.gate.close(); any = true; }
            if (any && vblank_count() > said + 600) {
                said = vblank_count();
                std::fprintf(stderr, "[online-host] %llu: the host is gone: this joiner's lobby sessions closed\n", static_cast<unsigned long long>(vblank_count()));
            }
        }
        if (b3native::online::joining()) {
            link_poll_join();
            for (auto& kv : g_sessions)
                if (kv.second.connected) for (const auto& f : g_ticker.tick(kv.first, now, epoch)) { enqueue(kv.second, f); lobby_flush(kv.second); }
        } else {
            link_poll_host();
            for (auto& kv : g_sessions)
                if (kv.second.connected) route(kv.first, g_lobby.tick(kv.first, now, epoch));
            // the joiners' sessions get no keepalive from here: each joiner keeps its own (its game clock may run faster)
            lobby_log();
        }
    }
}
void dirtysock_done(const CallArgs&, CallResult& r) {
    online_service();
    while (!g_deliveries.empty()) {
        const Delivery d = g_deliveries.front();
        g_deliveries.pop_front();
        if (trace()) std::fprintf(stderr, "[online-host-trace] RpcDone callback len %u\n", d.length);
        b3host::call_guest<int>(d.callback, 0, 0, 0, d.result, 0, 0, 0, d.length, d.arg);
    }
    ret(r, 0);
}
// unsigned RpcElapsed(void): milliseconds of the EE clock (retail: COP0 Count with its overflows / 0x48000, i.e.
// 294.912 MHz / 1000), here the platform's virtual EE cycles / 0x48000 [L: retail counts from the IRX's start].
std::uint64_t g_elapsed_calls = 0;   // onlinelag: RpcElapsed calls (a guest loop waiting on it: thousands a VBlank)
std::uint64_t online_elapsed_calls_take() { const std::uint64_t n = g_elapsed_calls; g_elapsed_calls = 0; return n; }
void dirtysock_elapsed(const CallArgs&, CallResult& r) {
    ++g_elapsed_calls;
    // online 0b: the lobby's time-outs (120 s to connect, 60 s without a frame) are seconds of the game's own time, which the
    // virtual EE cycles do not follow (a run that idles between VBlanks counts few of them): the VBlank count, 16.683 ms each
    if (online_enabled()) {
        ret(r, static_cast<std::int32_t>(static_cast<std::uint32_t>(vblank_count() * 16683ull / 1000ull)));
        return;
    }
    std::uint64_t cycles;
    if (auto* n = dynamic_cast<b3host::NativeBackend*>(&b3host::backend()); n && n->virtual_cycles)
        cycles = n->virtual_cycles();
    else
        cycles = b3host::backend().cop0_count();
    ret(r, static_cast<std::int32_t>(static_cast<std::uint32_t>(cycles / 0x48000u)));
}
// int func_00400530(const char *fmt, ...): the library's debug printf; prints nothing, 0 [G: the value is never used].
void dirtysock_debug_printf(const CallArgs&, CallResult& r) { ret(r, 0); }

// online M7: CREATE NEW ACCOUNT's "every field right?" check (func_0037E440, the page's own; called when the page opens and
// after each field typed). With a player name (--online-name) and a key, a new account's empty page is first filled from
// them (player_key.h account_fields: the account name, the password and its confirmation, an e-mail), shown as the page
// shows typed text; then the check as the decomp has it. With no name it is the game's check alone.
// The page [func_0037F640]: +0x4 the confirmation (char[32]), +0xB0 / +0xB4 / +0xB8 / +0xBC the shown name, password,
// confirmation, e-mail (UTF-16), +0xC4 the account (D_01EA3078: +0xC name[32], +0x2C password[32], +0x4C e-mail[64]),
// +0xC9 1 when an account is edited (not new).
namespace {
std::string gstr(gaddr p, std::size_t max) {
    std::string s;
    for (std::size_t i = 0; i < max; ++i) {
        const char c = static_cast<char>(b3host::load<std::uint8_t>(p + static_cast<gaddr>(i)));
        if (!c) break;
        s += c;
    }
    return s;
}
void gput(gaddr p, const std::string& s, std::size_t max) {   // with its 0, within max
    const std::size_t n = std::min(s.size(), max - 1);
    for (std::size_t i = 0; i < n; ++i) b3host::store<std::uint8_t>(p + static_cast<gaddr>(i), static_cast<std::uint8_t>(s[i]));
    b3host::store<std::uint8_t>(p + static_cast<gaddr>(n), 0);
}
void gput16(gaddr p, const std::string& s, std::size_t max) {   // ASCII as UTF-16, with its 0
    const std::size_t n = std::min(s.size(), max - 1);
    for (std::size_t i = 0; i < n; ++i) b3host::store<std::uint16_t>(p + static_cast<gaddr>(2 * i), static_cast<std::uint8_t>(s[i]));
    b3host::store<std::uint16_t>(p + static_cast<gaddr>(2 * n), 0);
}
bool same_nocase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}
}  // namespace

void online_account_page_check(const CallArgs& a, CallResult& r) {
    const gaddr self = u32(a, 0);
    const gaddr rec = ld(self + 0xC4);
    if (!my_player_name().empty() && b3host::load<std::uint8_t>(self + 0xC9) == 0 && gstr(rec + 0xC, 32).empty() &&
        gstr(rec + 0x2C, 32).empty() && gstr(self + 0x4, 32).empty()) {
        if (const b3native::online::PlayerKey* k = my_player_key()) {
            const b3native::online::AccountFields f = b3native::online::account_fields(my_player_name(), *k);
            gput(rec + 0xC, f.account, 32);
            gput(rec + 0x2C, f.password, 32);
            gput(self + 0x4, f.password, 32);
            gput(rec + 0x4C, f.mail, 64);
            const std::string stars(f.password.size(), '*');
            if (ld(self + 0xB0)) gput16(ld(self + 0xB0), f.account, 32);
            if (ld(self + 0xB4)) gput16(ld(self + 0xB4), stars, 32);
            if (ld(self + 0xB8)) gput16(ld(self + 0xB8), stars, 32);
            if (ld(self + 0xBC)) gput16(ld(self + 0xBC), f.mail, 64);
            std::fprintf(stderr, "[online-host] account page filled: %s\n", f.account.c_str());
        }
    }
    const std::string name = gstr(rec + 0xC, 32), pass = gstr(rec + 0x2C, 32), conf = gstr(self + 0x4, 32), mail = gstr(rec + 0x4C, 64);
    const bool ok = name.size() >= 4 && name.size() <= 16 && !(name[0] >= '0' && name[0] <= '9') && pass.size() <= 16 && pass.size() >= 4 &&
                    conf.size() <= 16 && conf.size() >= 4 && same_nocase(pass, conf) && mail.size() >= 6 &&
                    mail.find('.') != std::string::npos && mail.find('@') != std::string::npos && mail.back() != '.' && mail.back() != '@';
    ret(r, ok ? 1 : 0);
}

// online M7: CB3OnlineLoginToLobbyPage::ForAllPersonas (0x34CD00; the callback for each name in the `auth` reply's PERSONAS):
// retail copies the name into the page's table of 16-byte names (+0x4 + 16 * count, the count a byte at +0x52) and counts
// it [C: strcpy(self + 4 + self->count * 16, name); ++count; return 1]. The generated draft types the table char[16][1],
// so a second name (count 1: past that array) trips the host's strcpy check and the game aborts. A row as retail, in
// guest memory. (The lobby gives at most the four names the game reads.) Hardening: the list comes from the lobby, which
// for a joiner is another player's copy, so the table is bounded here: a name is cut to 15 bytes and its NUL, and a name
// past the table's four rows (or with the count out of range) is not taken.
void online_for_all_personas(const CallArgs& a, CallResult& r) {
    const gaddr name = u32(a, 0), self = u32(a, 1);
    const int n = static_cast<std::int8_t>(b3host::load<std::uint8_t>(self + 0x52));
    std::string given;   // (no more than a row's bytes read: what is past them is cut anyway)
    for (gaddr i = 0; i < static_cast<gaddr>(b3native::online::kPersonaRowBytes); ++i) {
        const std::uint8_t c = b3host::load<std::uint8_t>(name + i);
        if (!c) break;
        given += static_cast<char>(c);
    }
    std::string row;
    if (!b3native::online::persona_row(n, given, &row)) {
        std::fprintf(stderr, "[online-host] a persona name past the login page's %d rows not taken\n", b3native::online::kPersonaRows);
        ret(r, 1);
        return;
    }
    const gaddr to = self + 4 + static_cast<gaddr>(n * b3native::online::kPersonaRowBytes);
    gput(to, row, b3native::online::kPersonaRowBytes);
    b3host::store<std::uint8_t>(self + 0x52, static_cast<std::uint8_t>(n + 1));
    ret(r, 1);
}

// online (hole punching): this joiner's game socket registration for the host (link_end.h), "" before the handshake
// item 8c (2026-12-22): this player's LAN address goes only to a host on a private address (a LAN join) or at
// this network's own outside address (behind the same router, as the host's table or the DHT shows it): any other host
// gets none -- it could not use it, and it says something about this player's network
bool lan_for_host() { return b3native::online::share_lan_with(g_link.host_endpoint(), {g_own_seen, g_own_outside4, g_own_outside6}); }
std::string online_game_registration(std::uint32_t lan_ip, std::uint16_t lan_port, const b3native::online::Addr& v6) {
    if (lan_ip && !lan_for_host()) lan_ip = 0;
    return g_link.is_open() ? g_link.game_registration(lan_ip ? b3native::online::Addr::v4(lan_ip, lan_port) : b3native::online::Addr(), v6) : std::string();
}
// IPv6 step (d), the host: its game socket's IPv6 candidate (the table's index 0 entry); kept for a link opened later
void online_set_game_v6_rebinder(void (*rebind)(const b3native::online::Addr& bind)) { g_game_v6_rebinder = rebind; }
void online_set_own_game_v6(const b3native::online::Addr& v6) {
    g_own_game_v6 = v6;
    if (g_link.is_open()) g_link.set_own_game_v6(v6);
}

// robust: the process ends without its atexit handlers (native_play: a game that stopped responding): the router's ports
// asked off first, waited for max_ms at most (the removal goes on its own thread; the process does not wait past that)
void online_mapping_stop_bounded(int max_ms) {
    if (!g_mapping_on) return;
    auto done = std::make_shared<std::atomic<bool>>(false);
    try {
        std::thread([done] {
            host_mapping().stop();
            *done = true;
        }).detach();
    } catch (const std::system_error&) {
        return;
    }
    for (int k = 0; k < max_ms / 10 && !*done; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

// online on demand: the player is back on the main menu: out of the ONLINE section (fast loading as set again), the link
// and the game socket closed (both open again at the next ONLINE)
void online_leave() {
    // (2026-12-24: every way that really leaves comes here -- out of a race, the room, the host's lobby, ONLINE: the others
    //  told now, not by 10 s of silence. A network change closes the link elsewhere and says nothing)
    if (g_link.is_open()) g_link.say_goodbye();
    b3native::online::set_in_online_section(false);
    online_room_chat_clear();   // (onlscreens W27: the last game's chat not carried into the next friend's ROOM or RESULTS)
    g_joined_max_players = 0;   // (the game left: its seats not shown in the next ROOM)
    g_own_seen = b3native::online::Addr{};
    g_presence_sent.clear();
    g_presence_share.clear();
    if (g_mapping_on) host_mapping().stop();   // (the router's ports removed: no game hosted out of ONLINE)
    g_announce = dhtns::Lookup{};               // (the DHT: nothing more out of ONLINE; a new node id next time)
    g_presence = dhtns::Lookup{};
    g_status = dhtns::Lookup{};
    g_status_queue.clear();
    g_next_presence = 0;
    // (2026-12-24: the invites not cleared here -- every rejoin comes here too, the way from a race to this player's own
    //  lobby among them, and an invite held through the race went with it; cleared out of ONLINE: online_drop_invites)
    g_find = dhtns::Lookup{};
    g_finder = dhtns::HostFinder{};
    g_announce_want = g_find_want = false;
    g_pub_announce = dhtns::Lookup{};   // (public games: nothing announced or looked for out of ONLINE)
    g_pub_find = dhtns::Lookup{};
    g_pub = b3native::online::PublicFinder{};
    g_pub_want = false;
    g_next_pub_announce = 0;
    g_pub_lan_until = 0;
    lobbysvc::leave();   // (the lobby: this game withdrawn, a search's list dropped)
    lobbysvc::list_leave();
    g_beacon.close();
    g_rv_announce = dhtns::Lookup{};   // (rendezvous: nothing out of ONLINE)
    g_rv_find = dhtns::Lookup{};
    g_rv_nodes.clear();
    g_rv_probes.clear();
    g_rv_since = 0;
    g_lobby.set_listed({});   // (FIND GAMES' list: gone with ONLINE)
    g_mods_refused.clear();
    g_mods_refused_set = false;
    g_version_refused.clear();
    g_launched = false;
    g_listed.clear();
    g_dht_self_made = false;
    g_mapping_on = false;
    // (a host leaving before its joiners' goodbyes came: their lobby sessions and seats ended now -- the
    //  close takes the link's peers, so nothing could report them lost later; a returning joiner was renamed, then refused)
    if (!b3native::online::joining() && g_remote.count()) {
        std::fprintf(stderr, "[online-host] %zu remote lobby session(s) ended with the link\n", g_remote.count());
        g_remote.drop_all(g_lobby, route);
    }
    if (g_link.is_open()) std::fprintf(stderr, "[online-host] link: closed (out of ONLINE)\n");
    g_net.stop();   // (netthread)
    g_link.close();
    g_link_tried = false;
    g_link_failed = false;
    if (g_port_env_kept) {   // (the port as set before a taken one moved it: tried first again next time)
#ifdef _WIN32
        _putenv_s("B3NATIVE_ONLINE_PORT", g_port_env.c_str());   // (an empty value removes it)
#else
        if (g_port_env.empty()) unsetenv("B3NATIVE_ONLINE_PORT"); else setenv("B3NATIVE_ONLINE_PORT", g_port_env.c_str(), 1);
#endif
        g_port_env_kept = false;
    }
    b3native::online::reset_player_index();   // (the test 6: a join's index ends with it)
    b3native::online::run_leave_hook();   // (platform_netcfg: the game socket closed)
}

// the waiting room shown (tools/native/online_ui.h, CB3OnlineLobbyPage::Prepare): the hosting player's invite code in its
// chat (the game shows chat only there)
void online_waiting_room() {
    if (!g_code_session) return;
    g_code_said = 0;
    say_invite_code();
}

// online: CB3OnlineLobbyPage::ChatMessageCallback (0x316E30; a chat line for the waiting room's chat list): retail
// converts the line (UTF-8, up to 128 characters) into a local UTF-16 buffer and adds it [C: ConvertUTF8toUTF16Fast
// 0x213BE0 (text, buffer, 128); CB3ChatComponent::AddNewMessage 0x331FE0 (D_01E8CBE0, page, buffer)]. The generated
// draft sizes that local up to its frame's top (5037 bytes), which ran past the end of guest RAM when the callback came
// deep in the network update: every chat line in a waiting room ended the game. A row as retail, a 0x110-byte buffer.
std::vector<OnlineChatLine> g_room_chat;   // (the ROOM's chat card: the lines as the game's chat box got them)
std::vector<OnlineChatLine> online_room_chat() { return g_room_chat; }
void online_room_chat_clear() { g_room_chat.clear(); }
void online_lobby_chat_message(const CallArgs& a, CallResult& r) {
    const gaddr self = u32(a, 0), text = u32(a, 1);
    {   // (from, text: the lobby's chat callback's, read as bytes)
        auto str = [](gaddr p, std::size_t n) { std::string s; for (std::size_t k = 0; p && k < n; ++k) { const char c = static_cast<char>(b3host::load<std::uint8_t>(p + k)); if (!c) break; s += c; } return s; };
        g_room_chat.push_back({str(self & 0x01FFFFFFu, 32), str(text & 0x01FFFFFFu, 128)});
        if (g_room_chat.size() > 30) g_room_chat.erase(g_room_chat.begin());
        std::fprintf(stderr, "[online-host] %llu: the room's chat: a line from %s (%zu bytes)\n", static_cast<unsigned long long>(vblank_count()),   // [menus hook] (checks: its length, not its words)
                     g_room_chat.back().name.c_str(), g_room_chat.back().text.size());
    }
    b3host::GuestStackFrame frame(0x110);
    const gaddr buf = frame.addr();
    b3host::call_guest<int>(0x00213BE0u, text, buf, 128);
    b3host::call_guest<void>(0x00331FE0u, 0x01E8CBE0u, self, buf);
    ret(r, 1);
}

// the short code (online_ui.h): this player's ("" without a key); a host looked for by its code, and how that went
std::string online_short_code() {
    b3native::online::ShortCode c;
    return my_player_key() && my_short_code(&c) ? b3native::online::short_code_text(c) : std::string();   // ("" while being made)
}
bool online_find_host(const std::string& code_text) {
    b3native::online::ShortCode c;
    if (!b3native::online::parse_short_code(code_text, &c) || !g_link.is_open()) return false;
    g_found_pub = {};
    g_found_refused = false;
    g_find = dhtns::Lookup{};
    g_find_target = {};   // (the code's secret first: dht_tick walks once it is made)
    {
        std::lock_guard<std::mutex> lk(g_secret_m);
        g_find_code = c;
        g_find_have_secret = false;
    }
    find_secret();   // (queued on g_codes' thread; made at once when this code was looked for before)
    g_find_probed = false;
    g_finder.start(c, b3native::online::LinkEnd::now_ms());
    g_code_lan_next = 0;   // (test 6: its LAN ask at once)
    g_find_tries = 0;   // (netstep7)
    g_find_retry_at = 0;
    g_find_started = b3native::online::LinkEnd::now_ms();
    g_find_silent = false;
    g_found_name.clear();
    g_find_want = dht_allowed();
    if (!g_find_want) g_finder = dhtns::HostFinder{};
    g_find_rv_pending = g_find_want;   // rendezvous: this joiner's own endpoint under the code's key, once (the host probes it back)
    std::fprintf(stderr, "[online-host] dht: looking for the host of %s%s\n", b3native::online::code_for_log(code_text).c_str(), g_find_want ? " (and this joiner announced for its host to probe back)" : " (the DHT is off: not found)");
    return true;
}
// a find that ended without the host: whether any endpoint under its key was probed (found there, but no answer: a
// router or a firewall in the way) or none was announced (not in ONLINE, or another code)
bool online_find_probed() { return g_find_probed || g_finder.probes_sent() > 0; }
// netstep7: the last find ended with no DHT node answering (three walks): the network may block the DHT, or is down
bool online_find_dht_silent() { return g_find_silent; }
int online_find_status(std::string* endpoint, std::string* fingerprint_hex, std::string* name) {
    if (g_finder.state() == dhtns::HostFinder::kAmbiguous) {   // (more than one host gave the code: their names, nothing joined)
        std::string all;
        for (const std::string& n : g_found_names) all += (all.empty() ? "" : ", ") + n;
        if (name) *name = all;
        return 3;
    }
    if (g_finder.state() == dhtns::HostFinder::kFound && g_found_refused) return 2;
    if (g_finder.state() == dhtns::HostFinder::kFound) {
        if (endpoint) *endpoint = ep_text(g_finder.host());
        if (fingerprint_hex) *fingerprint_hex = b3native::online::fingerprint_hex(g_finder.host_fingerprint());
        if (name) *name = g_found_name;
        return 1;
    }
    return g_finder.state() == dhtns::HostFinder::kRunning ? 0 : -1;
}

// the waiting room's Options > LONG CODE (online_ui.h): the long invite code (this network's address, the internet one
// once known: no internet lookup needed) said in the room's chat
void online_say_long_code() {
    const std::string code = b3native::online::my_invite_code(nullptr);
    say_in_room(code.empty() ? std::string("Long code: none (no network address)") : "Long code: " + code);
    std::fprintf(stderr, "[online-host] the long code in the waiting room: %s\n", b3native::online::code_for_log(code).c_str());
}

// the player's name and number (MY PROFILE: "Ben#0427"), a new number (MY PROFILE's Change number), the one line to show
// once after a new number was taken in a clash
int online_hosted_players() {
    // (a joiner hosts nothing: its own launched game from an earlier race outlives it in the lobby -- hosted_game() falls back
    //  to it -- and made a joiner in another player's ROOM take itself for the host: no READY, its own code shown)
    if (b3native::online::joining()) return 0;
    const auto st = g_lobby.hosted_game();
    return st.any ? st.players : 0;
}
int online_send_ready_list(const std::string& l) {
    if (!g_link.is_open() || b3native::online::joining()) return 0;
    int n = 0;
    const auto lk = g_link.lock();
    for (unsigned i = 1; i <= 5; ++i) {   // (reliable: the channel's, in order)
        b3native::online::Addr ep;
        if (g_link.endpoint_of(i, &ep)) { g_link.send(ep, l); ++n; }
    }
    return n;
}
std::string online_ready_list() { return g_ready_list; }
std::string online_ready_text(const std::string& l) {   // ('L' list -> "id 1 loaded, id 2 loading")
    std::string t;
    if (l.size() < 2 || l[0] != 'L') return t;
    const int n = static_cast<std::uint8_t>(l[1]);
    for (int i = 0; i < n && 2 + 5 * static_cast<std::size_t>(i) + 5 <= l.size(); ++i) {
        const std::size_t o = 2 + 5 * static_cast<std::size_t>(i);
        std::int32_t id = 0;
        for (int k = 0; k < 4; ++k) id = static_cast<std::int32_t>(static_cast<std::uint32_t>(id) << 8 | static_cast<std::uint8_t>(l[o + k]));
        t += (t.empty() ? "" : ", ") + std::string("id ") + std::to_string(id) + (l[o + 4] ? " loaded" : " loading");
    }
    return t;
}
// clocksync (platform.h; race_clock.h)
void online_send_race_base(std::uint8_t race, std::uint16_t t_host) {
    if (!g_link.is_open() || b3native::online::joining()) return;
    std::string c(1, 'C');
    c += static_cast<char>(race);
    c += static_cast<char>(t_host >> 8);
    c += static_cast<char>(t_host & 0xFF);
    int n = 0;
    const auto lk = g_link.lock();   // (the network thread's peers held still across the loop)
    for (unsigned i = 1; i <= 5; ++i) {   // (unreliable: never resent, so each carries its own sending's frame)
        b3native::online::Addr ep;
        if (g_link.endpoint_of(i, &ep)) { g_link.send_unreliable(ep, c); ++n; }
    }
    std::fprintf(stderr, "[online-host] %llu: clocksync: race %u at frame %u told to %d joiner(s)\n", static_cast<unsigned long long>(vblank_count()),
                 unsigned(race), unsigned(t_host), n);
}
bool online_race_base(std::uint8_t* race, std::uint16_t* base, std::uint64_t* version, int* delay_frames, std::uint64_t* rtt_ms,
                      std::uint64_t* heard_vblank) {
    if (!g_clock.have()) return false;
    if (race) *race = g_clock.race();
    if (base) *base = g_clock.base();
    if (version) *version = g_clock.version();
    if (delay_frames) *delay_frames = g_clock_delay;
    if (rtt_ms) *rtt_ms = g_clock_rtt;
    if (heard_vblank) *heard_vblank = g_clock_vb;
    return true;
}
// onlinelag: "Name 70/52" per peer (the round trip smoothed / its lowest sample, ms), for the log
std::string online_ping_text() {
    std::string t;
    if (!g_link.is_open()) return t;
    const auto mins = g_link.pings_min();
    for (const auto& [n, ms] : g_link.pings()) {
        std::uint64_t lo = 0;
        for (const auto& [m, l] : mins) if (m == n) lo = l;
        t += (t.empty() ? "" : ", ") + n + " " + std::to_string(ms) + "/" + std::to_string(lo);
    }
    return t;
}
std::vector<std::pair<std::string, unsigned>> online_pings() {
    std::vector<std::pair<std::string, unsigned>> v;
    if (!g_link.is_open()) return v;
    for (const auto& [n, ms] : g_link.pings()) v.emplace_back(n, static_cast<unsigned>(ms));
    return v;
}
// the race start's margin (review): the game's players only -- the link's peers at the players' indexes (as the
// clocksync and loaded-list sends), not every keyed peer (a friend's ping, a stranger's probe); *known false when one of
// them has no sample yet, or no player is linked
unsigned online_players_worst_rtt(bool* known) {
    unsigned worst = 0;
    int n = 0;
    bool all = true;
    if (g_link.is_open() && !b3native::online::joining()) {
        const auto lk = g_link.lock();
        for (unsigned i = 1; i <= 5; ++i) {
            b3native::online::Addr ep;
            if (!g_link.endpoint_of(i, &ep)) continue;
            ++n;
            const std::uint64_t r = g_link.rtt_recent_max(ep);
            if (r == 0) all = false;
            worst = std::max(worst, static_cast<unsigned>(r));
        }
    }
    if (known) *known = n > 0 && all;
    return worst;
}
std::string online_display_name() {
    return my_player_key() ? b3native::online::display_name(my_player_name(), g_my_key.number) : my_player_name();
}
std::uint16_t online_change_number() { return renumber_me({}); }
bool online_streamer() { return my_player_key() && g_my_key.streamer; }
// longdist: FIND GAMES' MAX PING (0 any; 100 / 150 / 200), kept in the key file as streamer mode is
int online_max_ping() { return my_player_key() ? g_my_key.max_ping : 0; }
void online_set_max_ping(int ms) {
    if (!my_player_key()) return;
    g_my_key.max_ping = static_cast<std::uint16_t>(ms == 100 || ms == 150 || ms == 200 ? ms : 0);
    std::string why;
    if (!b3native::online::save_key(my_key_dir(), g_my_key, &why)) std::fprintf(stderr, "[online-host] max ping not kept: %s\n", why.c_str());
    std::fprintf(stderr, "[online-host] FIND GAMES max ping %s\n", g_my_key.max_ping ? (std::to_string(g_my_key.max_ping) + " ms").c_str() : "any");
}
void online_set_streamer(bool on) {
    if (!my_player_key()) return;
    g_my_key.streamer = on;
    std::string why;
    if (!b3native::online::save_key(my_key_dir(), g_my_key, &why)) std::fprintf(stderr, "[online-host] streamer mode not kept: %s\n", why.c_str());
    std::fprintf(stderr, "[online-host] streamer mode %s\n", on ? "on" : "off");
}
std::string online_new_code() {
    if (!my_player_key() || !b3native::online::new_code_salt(&g_my_key)) return std::string();
    g_codes.get(g_my_key.pub, g_my_key.code_salt, nullptr);   // (made on the code thread)
    std::string why;
    if (!b3native::online::save_key(my_key_dir(), g_my_key, &why)) std::fprintf(stderr, "[online-host] the new code not kept: %s\n", why.c_str());
    if (g_announce_want) g_next_announce = 0;   // (a game hosted: announced again, under the new code, once this walk is done)
    std::fprintf(stderr, "[online-host] a new short code (a new salt): the old one finds nobody now\n");
    return online_short_code();   // ("" for the moment it takes to make: the pages show it once made)
}
std::string online_long_code() { return b3native::online::my_invite_code(nullptr); }
std::string online_take_notice() {
    std::string t;
    t.swap(g_number_notice);
    return t;
}

void online_say_in_room(const std::string& text) { say_in_room(text); }
// the ROOM's chat in place (online redesign): a line as the game's own chat sends it -- 'mesg', ATTR chat in a game
// (online_lobby.cpp: to the game's players, the sender's echo too, each copy's ChatMessageCallback then shows it) --
// from the host's own session into its lobby, or a joiner's over the link
void online_room_chat_send(const std::string& text) {
    const b3native::online::Frame f{b3native::online::fcc("mesg"), 0,
                                    b3native::online::Record().str("TEXT", text.substr(0, 60)).flags("ATTR", 0x40000080u).text(), 0};
    if (b3native::online::joining()) {
        if (g_join_session && link_open() && g_sessions.count(g_join_session) && g_sessions[g_join_session].gate.may_send())
            link_send_host(link_packet('F', g_join_session, b3native::online::encode_frame(f)));
    } else if (g_code_session && g_sessions.count(g_code_session)) {
        route(g_code_session, g_lobby.receive(g_code_session, f));
    }
}

// CREATE GAME's WHO CAN JOIN (online_ui.h): friends only, the host's link takes hellos from its friends' keys only
void online_set_friends_only(bool on) { g_friends_only = on; }
void online_set_max_players(int n) { g_max_players = n >= 2 && n <= b3native::online::kMaxPlayers ? n : 0; }   // (the lobby's seats)
int online_max_players() { return g_max_players ? g_max_players : b3native::online::kMaxPlayers; }
void online_set_game_seats(int n) {
    if (b3native::online::joining()) return;   // (a joiner's game is its host's)
    const auto fr = g_lobby.set_hosted_seats(n);
    std::fprintf(stderr, "[online-host] the hosted game's seats: %d asked, now %d (%s)\n", n, g_lobby.hosted_game().max, fr.empty() ? "unchanged" : "its players told");
    if (!fr.empty()) route(0, fr);
}
void online_set_takedowns(bool easier) {
    if (b3native::online::joining()) return;   // (a joiner's game is its host's)
    const std::uint32_t w = easier ? b3native::online::kPortEasierTakedowns : 0u;
    if (w == g_lobby.port_word()) return;
    const auto fr = g_lobby.set_port_word(w);
    std::fprintf(stderr, "[online-host] the host's takedowns: %s (%s)\n", easier ? "Easier" : "Original", fr.empty() ? "no game in the room yet" : "its players told");
    if (!fr.empty()) route(0, fr);
}
bool online_room_takedowns() { return g_takedowns.room; }
bool online_take_version_note(OnlineVersionNote* out) {
    if (g_version_notes.empty()) return false;
    if (out) *out = g_version_notes.front();
    g_version_notes.erase(g_version_notes.begin());
    return true;
}
bool online_race_takedowns() { return g_takedowns.race && b3native::online::in_online_section(); }
int online_joined_max_players() {
    const int n = g_joined_max_players;
    return b3native::online::joining() && n >= 2 && n <= b3native::online::kMaxPlayers ? n : 0;
}
bool online_friends_only() { return g_friends_only; }

// FRIENDS (online_ui.h): the list, recent players, added / removed by key
std::vector<OnlinePlayer> online_friends() {
    std::vector<OnlinePlayer> v;
    for (const auto& f : my_friends().friends()) {
        const auto it = g_seen.find(f.pub);
        int st = it == g_seen.end() ? 0 : it->second.state;
        const bool shared = f.presence != std::array<std::uint8_t, 16>{} || st >= 2;
        if (st == 0 && shared) {   // (not known yet -- FRIENDS: Checking... -- only while a lookup of it is coming: else offline)
            const std::uint64_t now = b3native::online::LinkEnd::now_ms();
            // (a lookup of it under way, or waiting its turn with a DHT node to ask; else the list's first 20 s -- with no
            //  node at all, no lookup ever comes: offline after them)
            const bool queued = std::find(g_status_queue.begin(), g_status_queue.end(), f.pub) != g_status_queue.end();
            if (!b3native::online::still_looking(g_status.running() && g_status_of == f.pub, queued, g_dht_boot_seen, now, g_friends_watch_began.load())) st = 1;
        }
        v.push_back({f.pub, f.name, f.number, st, shared});
    }
    return v;
}
std::vector<OnlinePlayer> online_recent_players() {
    std::vector<OnlinePlayer> v;
    for (const auto& f : my_friends().recent())
        if (!my_friends().is_friend(f.pub)) v.push_back({f.pub, f.name, f.number, 0});
    return v;
}
bool online_add_friend(const OnlinePlayer& p) {
    b3native::online::Friend f;
    f.pub = p.pub;
    f.name = p.name;
    f.number = p.number;
    f.seen = static_cast<std::uint64_t>(std::time(nullptr));
    const bool ok = my_friends().add(f);
    if (ok) friends_save();
    if (ok) g_presence_share.erase(p.pub);   // (a friend added in a game -- the card's ADD AS FRIEND: our id to it at once while the link is up)
    std::fprintf(stderr, "[online-host] friends: %s %s\n", b3native::online::display_name(p.name, p.number).c_str(), ok ? "added" : "not added (already, or the list full)");
    return ok;
}
bool online_remove_friend(const std::array<std::uint8_t, 32>& pub) {
    const bool ok = my_friends().remove(pub);
    if (ok) {
        friends_save();
        presence_renew_after_removal();
    }
    return ok;
}

// FRIENDS > a friend > Invite (step 4: presence and the invite itself); what the player is told
std::string online_invite(const std::array<std::uint8_t, 32>& pub) {
    const b3native::online::Friend* f = my_friends().get(pub);
    const std::string n = f && !f->name.empty() ? f->name : std::string("Your friend");
    if (online_send_invite(pub)) return "Invite sent to " + n + ".";
    online_refresh_friends();
    return n + " is not online (or not found yet: try again in a moment).";
}

// a long code's player (ADD BY CODE): its addresses probed as the short code's DHT endpoints are (the link's 'W')
bool online_probe_code(const std::string& code_text) {
    b3native::online::InviteCode jc;
    if (!b3native::online::parse_join_text(code_text, 47100, &jc, nullptr) || jc.endpoints.empty() || !jc.pinned || !g_link.is_open()) return false;
    b3native::online::ShortCode c{jc.host_key[0], jc.host_key[1], jc.host_key[2], jc.host_key[3], jc.host_key[4]};
    std::vector<b3native::online::Addr> eps;
    for (const auto& e : jc.endpoints) eps.push_back(b3native::online::Addr::v4(e.ip, e.port));
    g_found_pub = {};
    g_found_refused = false;
    g_find = dhtns::Lookup{};
    g_find.seed(eps);
    g_find_probed = false;
    g_finder.start(c, b3native::online::LinkEnd::now_ms());
    g_code_lan_next = 0;   // (test 6: its LAN ask at once)
    g_find_tries = 0;   // (netstep7)
    g_find_retry_at = 0;
    g_find_started = b3native::online::LinkEnd::now_ms();
    g_find_silent = false;
    g_found_name.clear();
    g_find_want = true;
    return true;
}
bool online_found_player(OnlinePlayer* out) {
    if (g_finder.state() != dhtns::HostFinder::kFound) return false;
    out->pub = g_found_pub;
    out->name = g_found_plain;
    out->number = g_found_number;
    return true;
}

// FRIENDS' state (online_friends fills it), friends looked up again (FRIENDS opened), this copy's state for its friends
void online_friends_watched() {
    const std::uint64_t now = b3native::online::LinkEnd::now_ms();
    if (now - g_friends_watched.load() >= 1500) g_friends_watch_began = now;   // (a new watch: the lists' first look)
    g_friends_watched = now;
}
void online_refresh_friends() {
    const std::uint64_t now = b3native::online::LinkEnd::now_ms();
    for (const auto& f : my_friends().friends()) {
        if (f.presence == std::array<std::uint8_t, 16>{}) continue;   // (item 8a: not shared yet: nothing to look up)
        const FriendSeen& s = g_seen[f.pub];
        if (s.looked && now - s.looked < 60000) continue;
        if (std::find(g_status_queue.begin(), g_status_queue.end(), f.pub) == g_status_queue.end() && g_status_queue.size() < 8) g_status_queue.push_back(f.pub);
    }
}
void online_set_my_state(std::uint8_t s) { g_who_state = s; }
bool online_take_invite(OnlinePlayer* from, std::string* endpoint) {
    b3native::online::InviteGate::Waiting w;
    const std::uint64_t wall = static_cast<std::uint64_t>(std::time(nullptr)) * 1000;
    // (one held through a race: shown only once its host has answered since the race was over -- a host gone: no card)
    const auto ready = [](const b3native::online::InviteGate::Waiting& x) {
        const auto it = g_seen.find(x.from);
        return it != g_seen.end() && it->second.state == 4 && it->second.answered >= x.released_ms;
    };
    if (!g_invites.take(&w, b3native::online::LinkEnd::now_ms(), wall, ready)) return false;
    from->pub = w.from;
    from->name = w.name;
    from->number = w.number;
    from->state = 3;
    *endpoint = b3native::online::LinkEnd::endpoint(w.ep);
    return true;
}
bool online_send_invite(const std::array<std::uint8_t, 32>& pub) {
    const auto it = g_seen.find(pub);
    if (!my_player_key() || it == g_seen.end() || it->second.ep.unspecified() || it->second.state < 2) return false;
    const std::uint64_t when = static_cast<std::uint64_t>(std::time(nullptr)) * 1000;
    const b3native::online::Addr to = it->second.ep;
    InviteOut o;
    o.to = to;
    o.dgram = b3native::online::make_invite(g_my_key, b3native::online::key_fingerprint(pub), when, my_player_name());
    g_link.forgive(pub);   // (this host's invite lifts a kick of that player's)
    static const bool drop_first = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_DROP_INVITE"); return e && *e == '1'; }();
    if (drop_first) std::fprintf(stderr, "[online-host] an invite's first datagram not sent (check: as if lost)\n");
    else g_link.send_raw(to, o.dgram);
    o.sent = 1;
    o.next = b3native::online::LinkEnd::now_ms() + 500;
    g_invites_out.push_back(o);
    {   // (kept a minute: a friend of another version answers it with its version)
        const std::uint64_t now = b3native::online::LinkEnd::now_ms();
        std::erase_if(g_invites_sent, [now](const InviteSent& s) { return now - s.at > 60000; });
        if (g_invites_sent.size() >= 8) g_invites_sent.erase(g_invites_sent.begin());
        g_invites_sent.push_back({pub, o.dgram, now});
    }
    std::fprintf(stderr, "[online-host] an invite sent to %s (again at 0.5, 1, 2, 4 s)\n", b3native::online::shorten_ips(b3native::online::LinkEnd::endpoint(to)).c_str());
    return true;
}

// public games (online_ui.h QUICK MATCH, FIND GAMES): a search started (quick: stops early with an open game); its
// sources: the public key's walk (the DHT allowed), friends hosting, and in checks B3NATIVE_ONLINE_PUBLIC_AT ("ip:port,...")
bool online_public_start(bool quick, unsigned sources) {
    namespace on = b3native::online;
    if (!g_link.is_open() || !my_player_key()) return false;
    g_pub.start(on::LinkEnd::now_ms());
    g_pub.quick(quick);
    g_pub_find = dhtns::Lookup{};
    g_pub_want = true;
    if (sources & on::PublicGame::kFromFriend)
        for (const auto& [k, s] : g_seen)
            if (s.state == 4 && !s.ep.unspecified()) g_pub.add(s.ep, on::PublicGame::kFromFriend);
    if (const char* pa = std::getenv("B3NATIVE_ONLINE_PUBLIC_AT"); pa && *pa) {   // (checks, the DHT off: candidates as the walk would give)
        std::string t = pa;
        for (std::size_t a = 0; a < t.size();) {
            const std::size_t b = std::min(t.find(',', a), t.size());
            std::uint32_t ip; std::uint16_t port;
            if (on::parse_endpoint(t.substr(a, b - a), 47100, &ip, &port)) g_pub.add(b3native::online::Addr::v4(ip, port), on::PublicGame::kFromLan);
            a = b + 1;
        }
    }
    if (!(sources & on::PublicGame::kFromDht)) g_pub_find = dhtns::Lookup{};
    g_pub_lan_until = (sources & on::PublicGame::kFromLan) ? on::LinkEnd::now_ms() + 2500 : 0;   // (broadcasts at 0, 1 and 2 s)
    g_pub_lan_next = 0;
    g_pub_dht_ = (sources & on::PublicGame::kFromDht) != 0;
    if (g_pub_dht_) lobbysvc::list_start(on::LinkEnd::now_ms());   // (the lobby's list with the walk: ALL, QUICK MATCH)
    else { lobbysvc::g_list_req.reset(); lobbysvc::g_list_due = 0; }
    g_pub_quiet = false;
    if (sources == on::PublicGame::kFromLan && !quick) {
        ++g_lan_only_searches;
        g_pub_quiet = g_lan_only_searches > 2 && g_lan_only_searches % 20 != 0;
    }
    if (!g_pub_quiet)
        std::fprintf(stderr, "[online-host] public: a search (%s%s)%s\n", quick ? "QUICK MATCH" : "FIND GAMES", sources == on::PublicGame::kFromLan ? ": the LAN" : "",
                     dht_allowed() ? "" : " (the DHT off: no walk)");
    return true;
}
int online_public_status() { return g_pub.running() ? 0 : g_pub.done() ? 1 : -1; }
bool online_public_unanswered() { return dht_allowed() && g_pub_dht_ && g_pub_find.queries_sent() > 0 && g_pub_find.replies() == 0; }
void online_public_reask(const std::vector<OnlinePublicGame>& rows) {
    namespace on = b3native::online;
    if (!g_pub.running() || rows.empty()) return;
    // (4 an ask, taken in turn from one ask to the next: more than four greyed rows -- near games full or racing -- would
    //  otherwise keep a fifth, a host still in its car select, from ever being asked again)
    static std::size_t next = 0;
    std::size_t n = 0;
    const std::size_t m = rows.size(), from = next % m;
    for (std::size_t i = 0; i < m && n < 4; ++i) {
        const auto& r = rows[(from + i) % m];
        on::Addr a;
        if (!on::parse_addr(r.endpoint, 0, &a)) continue;
        const on::Key32 k = r.pub;
        g_pub.add(a, r.source, &k);   // (its key: a list's own entry is answered only by the key the list gave)
        ++n;
    }
    next = from + std::min<std::size_t>(4, m);
    static std::size_t said = 0;   // (said when the count changes: every 3 s otherwise)
    if (n != said) std::fprintf(stderr, "[online-host] public: FIND GAMES: %zu row(s) that can't be joined asked again\n", n);
    said = n;
}
std::vector<OnlinePublicGame> online_public_games() {
    std::vector<OnlinePublicGame> v;
    for (const auto& g : g_pub.games()) {
        OnlinePublicGame o;
        o.endpoint = ep_text(g.ep);
        o.fingerprint_hex = b3native::online::fingerprint_hex(b3native::online::key_fingerprint(g.key));
        o.pub = g.key;
        o.name = g.name;
        o.number = g.number;
        o.players = g.game.players;
        o.max = g.game.max;
        o.ping_ms = g.ping_ms;
        o.joinable = g.joinable(g_online_mods);
        if (!o.joinable) {
            namespace on = b3native::online;
            o.why = g.game.compat != on::kOnlineCompat ? 'V' : g.game.mods != g_online_mods ? 'M' : (g.state & on::kWhoNotForYou) ? 'R'
                    : g.game.max > 0 && g.game.players >= g.game.max ? 'F' : 'S';
        }
        o.source = g.source;
        o.params = g.game.params;
        v.push_back(o);
    }
    return v;
}
int online_public_best() { return b3native::online::pick_best(g_pub.games(), g_online_mods); }
// FIND GAMES: the search's open games in this copy's lobby list (the game's own JOIN GAME page shows them); a join of one
// (the lobby hands it over) taken here: its host's endpoint and key fingerprint
int online_public_list() {
    std::vector<b3native::online::Lobby::Listed> l;
    g_listed.clear();
    // longdist: the rows by ping, the nearest first (a game not timed last), within FIND GAMES' MAX PING
    const int max_ping = online_max_ping();
    int over = 0;
    const auto& games = g_pub.games();
    for (std::size_t i : b3native::online::find_rows(games, max_ping, 32, &over)) {
        const auto& g = games[i];
        b3native::online::Lobby::Listed x;
        std::vector<std::string> others;   // (the #number only where two hosts share a name: the lobby joins by NAME, so it differs)
        for (const auto& o : g_pub.games()) if (!(o.key == g.key)) others.push_back(o.name);
        // (its ping from this copy's probe, and MODDED when its mods differ: the list's name column, the lobby's 31)
        const std::string ping = g.ping_ms ? " " + std::to_string(g.ping_ms) + "ms" : std::string();
        x.name = (b3native::online::shown_name(g.name, g.number, others) + ping + (g.game.mods != g_online_mods ? " MODDED" : "")).substr(0, 31);
        x.sysflags = static_cast<int>(g.game.sysflags);
        for (std::int32_t v : g.game.params) x.params += std::to_string(v) + ",";
        x.host = g.name.empty() ? std::string("Player") : g.name;
        x.players = g.game.players;
        x.max = g.game.max;
        l.push_back(x);
        g_listed.emplace_back(ep_text(g.ep), b3native::online::fingerprint_hex(b3native::online::key_fingerprint(g.key)));
    }
    g_lobby.set_listed(l);
    std::fprintf(stderr, "[online-host] public: %zu games listed for FIND GAMES (by ping%s)\n", l.size(),
                 max_ping ? (", " + std::to_string(over) + " over " + std::to_string(max_ping) + " ms left out").c_str() : "");
    return static_cast<int>(l.size());
}
bool online_take_listed_join(std::string* endpoint, std::string* fingerprint_hex) {
    const int id = g_lobby.take_listed_join();
    const int k = id - b3native::online::Lobby::kListedBase;
    if (!id || k < 0 || k >= static_cast<int>(g_listed.size())) return false;
    *endpoint = g_listed[static_cast<std::size_t>(k)].first;
    *fingerprint_hex = g_listed[static_cast<std::size_t>(k)].second;
    return true;
}
void online_public_stop() { g_pub = b3native::online::PublicFinder{}; g_pub_want = false; lobbysvc::g_list_due = 0; }
// QUICK MATCH's last look (its "make one?" answered Yes): QUICK MATCH's own search again -- the list asked again, and
// if its last fetch is under 2 s old (list_start's limit) the fetch waits for its time instead of being left out; its
// end is the caller's (it reads the games, then online_public_stop)
bool online_public_last_look() {
    if (!online_public_start(true)) return false;
    if (g_pub_dht_) lobbysvc::list_wait_its_time(b3native::online::LinkEnd::now_ms());
    std::fprintf(stderr, "[online-host] public: QUICK MATCH's last look%s\n", lobbysvc::g_list_due ? " (the list asked again once its 2 s are over)" : "");
    return true;
}

// QUICK OPTIONS' INVITES (On / Off: do-not-disturb), kept with the key
bool online_invites() { return !(my_player_key() && g_my_key.invites_off); }
void online_set_invites(bool on) {
    if (!my_player_key()) return;
    g_my_key.invites_off = !on;
    g_invites.set_accepting(on);
    std::string why;
    if (!b3native::online::save_key(my_key_dir(), g_my_key, &why)) std::fprintf(stderr, "[online-host] INVITES not kept: %s\n", why.c_str());
    std::fprintf(stderr, "[online-host] invites %s\n", on ? "on" : "off (do-not-disturb)");
}
// a quick exit (std::_Exit: no destructors -- the hang path): the router's ports asked off first, `ms` at most
void online_release_router(int ms) {
    if (!g_mapping_on) return;
    const bool done = host_mapping().stop_and_wait(ms);
    g_mapping_on = false;
    std::fprintf(stderr, "[online-host] router: the ports %s before the exit\n", done ? "asked off" : "not confirmed off in time");
}
// item 8a: SHOW ME ONLINE TO FRIENDS (On by default): Off, no presence announced and friends' pings not answered
bool online_show_online() { return !(my_player_key() && g_my_key.hidden); }
void online_set_show_online(bool on) {
    if (!my_player_key()) return;
    g_my_key.hidden = !on;
    if (on) g_next_presence = 0;   // (announced again now)
    std::string why;
    if (!b3native::online::save_key(my_key_dir(), g_my_key, &why)) std::fprintf(stderr, "[online-host] SHOW ME ONLINE not kept: %s\n", why.c_str());
    std::fprintf(stderr, "[online-host] show me online to friends: %s\n", on ? "on" : "off");
}

// (gone: the link lost it, or 10 s without a word from it: keepalives come every 3 s)
// the waiting room's players (online_ui.h: Cross on a player): a player of this game by the name the room shows ("Ben",
// "Ben#0427"), its key from the players met here (recent players, friends); false: not known. The host's KICK.
// [menus hook] the player of that room name gone from the link during this room's games (RESULTS: left the race)
bool online_player_left(const std::string& shown) {
    OnlinePlayer who;
    if (g_menus_gone.empty() || !online_room_player(shown, &who)) return false;
    return std::find(g_menus_gone.begin(), g_menus_gone.end(), who.pub) != g_menus_gone.end();
}
// [menus hook] the link seat of the player shown under that room name: the game's network players [C
// CGtNetworkPlayerManager 0x01E32AE0: +0x8 + 4 i, their count +0x28; the local one not among them], each with the lobby's
// name for it (+0x4B8, ForEachNetworkOpponent's) and its virtual address (+0x4C8: "192.168.0.(10 + seat)", online_link.h).
// A name alone is not a player: two players of one name are "Ben" and "Ben#0427", and the lobby cuts a long one
int online_seat_of_shown(const std::string& shown) {
    if (shown.empty()) return -1;
    const b3host::gaddr mgr = 0x01E32AE0u;
    const int n = b3host::load<std::int32_t>(mgr + 0x28u);
    const auto text = [](b3host::gaddr at) { std::string t; for (unsigned k = 0; k < 16; ++k) { const char c = static_cast<char>(b3host::load<std::uint8_t>(at + k)); if (!c) break; t += c; } return t; };
    for (int i = 0; i < n && i < 8; ++i) {
        const b3host::gaddr pl = b3host::load<std::uint32_t>(mgr + 8u + 4u * static_cast<unsigned>(i)) & 0x01FFFFFFu;
        if (!pl || text(pl + 0x4B8u) != shown) continue;
        unsigned a = 0, b = 0, c = 0, d = 0;
        if (std::sscanf(text(pl + 0x4C8u).c_str(), "%u.%u.%u.%u", &a, &b, &c, &d) == 4 && a == 192 && b == 168 && c == 0 && d >= 10 && d < 10 + g_menus_seat_key.size())
            return static_cast<int>(d - 10);
    }
    return -1;
}
bool online_room_player(const std::string& shown, OnlinePlayer* out) {
    std::string base = shown;
    std::uint16_t number = 0xFFFF;
    if (const std::size_t hsh = shown.find('#'); hsh != std::string::npos && shown.size() - hsh == 5) {
        base = shown.substr(0, hsh);
        number = static_cast<std::uint16_t>(std::atoi(shown.c_str() + hsh + 1));
    }
    // [menus hook] by its seat first: the key the link holds for it (the card's KICK / MUTE / ADD FRIEND, RESULTS' left the
    // race act on that player, never on another of the same name -- or on nobody, for a joiner the other joiners never met)
    if (const int seat = online_seat_of_shown(shown); seat >= 0 && g_menus_seat_key[static_cast<std::size_t>(seat)] != b3native::online::Key32{}) {
        const auto& key = g_menus_seat_key[static_cast<std::size_t>(seat)];
        out->pub = key;
        out->name = base;
        out->number = number == 0xFFFF ? 0 : number;
        for (const auto* list : {&my_friends().recent(), &my_friends().friends()})
            for (const auto& f : *list)
                if (f.pub == key) { out->name = f.name; out->number = f.number; }
        out->state = my_friends().is_friend(key) ? 1 : 0;
        return true;
    }
    for (const auto* list : {&my_friends().recent(), &my_friends().friends()})
        for (const auto& f : *list)
            if (f.name == base && (number == 0xFFFF || f.number == number)) {
                out->pub = f.pub;
                out->name = f.name;
                out->number = f.number;
                out->state = my_friends().is_friend(f.pub) ? 1 : 0;   // (here: 1 already a friend)
                return true;
            }
    return false;
}
bool online_kick(const std::array<std::uint8_t, 32>& pub) {
    const bool ok = !b3native::online::joining() && g_link.is_open() && g_link.kick(pub);
    std::fprintf(stderr, "[online-host] KICK: %s\n", ok ? "the player put out of this game" : "no such player in this game");
    return ok;
}

// racestart: once a VBlank (native_play), the online side's work when RpcDone did not do it this VBlank (a race, a load)
void online_vblank() {
    if (online_host_enabled() && g_serviced_vblank != vblank_count()) online_service();
}

// a joiner whose host's copy is still heard (its link open, nothing saying it has gone)
bool online_host_reachable() { return b3native::online::joining() && g_link.is_open() && !online_host_gone() && !g_link.host_done(); }
bool online_host_done() { return b3native::online::joining() && g_link.is_open() && g_link.host_done(); }
bool online_host_said_bye() { return b3native::online::joining() && g_link.host_said_bye(); }   // [menus hook] (its goodbye came)
// a joiner whose code pins a key, and its address answered with another (not the code's host)
bool online_join_other_host() { return b3native::online::joining() && g_link.is_open() && g_link.told_other_host(); }
void online_clear_host_done() { g_link.clear_host_done(); }
void online_set_no_new_game(bool on) {   // (the host: to its hub after a race, no new game -- or a new game made)
    if (!g_link.is_open() || b3native::online::joining()) return;
    g_link.set_no_new_game(on);
}
bool online_host_gone() { return b3native::online::joining() && g_link.is_open() && (g_kicked || g_record_broken || g_link.host_lost() || g_link.host_silent_ms() > 10000); }
bool online_link_holds_host() {   // (link_end.h link_holds_host: a network change's reopen counts as holding, 10 s at most)
    const bool open = g_link.is_open();
    if (open) g_link_reopen_since = 0;
    return b3native::online::link_holds_host(open, b3native::online::joining(), open && online_host_gone(), online_hosted_players() > 0,
                                             g_link_reopen_since, b3native::online::LinkEnd::now_ms());
}
// mods (2026-12-12): this copy's online mod set (native_play: b3mod online_mod_set at the start); a live tuning edit makes
// it a set nobody else has (its words say so); a joiner refused by its host for another set: the host's mod names
void online_set_mods(std::uint64_t hash, const std::string& names) {
    g_online_mods = hash;
    g_online_mod_names = names;
    if (g_online_tuned) online_note_tuning_edit();
}
void online_note_tuning_edit() {
    if (g_online_tuned && g_online_mod_names.find("live tuning edits") != std::string::npos) return;
    g_online_tuned = true;
    std::uint64_t r = 0;
    b3native::online::secure_random(&r, sizeof r);
    g_online_mods ^= r | 1;
    g_online_mod_names += g_online_mod_names.empty() ? "live tuning edits" : ", live tuning edits";
}
std::string online_mod_names() { return g_online_mod_names.substr(0, b3native::online::kMaxModNames); }
std::string online_mods_refused() { return g_mods_refused_set ? g_mods_refused : std::string(); }
std::string online_version_refused() { return g_version_refused; }
bool online_game_port_failed() { return b3native::online::game_port_failed() && b3native::online::joining(); }
// twoplayer: the hub's pairing (two_player_pair.h) given the link's datagrams and the clocks
namespace {
std::uint64_t two_player_wall() { return static_cast<std::uint64_t>(std::time(nullptr)) * 1000; }
b3native::online::TwoPlayerPairing& two_player_pairing() {
    namespace on = b3native::online;
    on::TwoPlayerPairing::Me me;
    me.key = &g_my_key;
    me.name = my_player_name();
    std::uint64_t h = 1469598103934665603ull;   // (the release: both must match; a session runs without mods)
    for (unsigned char c : g_release) h = (h ^ c) * 1099511628211ull;
    me.build = h;
    me.text = g_text_parts;   // (the language settings' outcome, native_play's: both must match)
    me.setting = g_text_setting;
    me.voices = g_text_voices;
    me.plan_text = g_language_planner;
    me.new_nonce = [] { std::array<std::uint8_t, 8> n{}; b3native::online::secure_random(n.data(), n.size()); return n; };
    g_pair = std::make_unique<on::TwoPlayerPairing>(me, [](const on::Addr& to, const std::string& d) { g_link.send_raw(to, d); });
    g_pair->log_line = [](const std::string& l) { std::fprintf(stderr, "[online-host] two-player: %s\n", l.c_str()); };
    return *g_pair;
}
}  // namespace
void two_player_arrived(const b3native::online::Addr& ep, const b3native::online::PairMsg& m) {
    if (g_pair) g_pair->arrived(ep, m, b3native::online::LinkEnd::now_ms(), two_player_wall());
}
void two_player_tick(std::uint64_t now) { if (g_pair) g_pair->tick(now); }
void online_two_player_host(bool on, int boot_to) {
    if (g_pair) g_pair->cancel(two_player_wall());
    if (!on || !my_player_key()) return;
    std::array<std::uint8_t, 4> w{};
    if (!b3native::online::secure_random(w.data(), w.size())) return;
    two_player_pairing().host(online_short_code(), static_cast<std::uint8_t>(boot_to < 0 || boot_to > 4 ? 0 : boot_to), w);
    std::fprintf(stderr, "[online-host] two-player: hosting (START AT %d), the code %s\n", g_pair->boot_to(), b3native::online::code_for_log(g_pair->code_text()).c_str());
}
std::string online_two_player_code() { return g_pair && g_pair->host_role() ? g_pair->code_text() : std::string(); }
bool online_two_player_join(const std::string& endpoint, const std::string& fingerprint_hex, const std::string& code) {
    namespace on = b3native::online;
    if (g_pair) g_pair->cancel(two_player_wall());
    on::Addr ep;
    on::Fingerprint pin;
    if (!my_player_key() || !g_link.is_open() || !on::parse_addr(endpoint, 0, &ep) || !on::parse_fingerprint_hex(fingerprint_hex, &pin)) return false;
    std::array<std::uint8_t, 8> nonce{};   // (this attempt's own: its replay is nothing to the host)
    if (!on::secure_random(nonce.data(), nonce.size())) return false;
    two_player_pairing().join(ep, pin, code, on::LinkEnd::now_ms(), two_player_wall(), nonce);
    std::fprintf(stderr, "[online-host] two-player: asking %s\n", on::shorten_ips(endpoint).c_str());
    return true;
}
bool online_two_player_asking(std::string* shown, bool* is_friend, unsigned* id) {
    b3native::online::TwoPlayerPairing::Asker a;
    if (!g_pair || !g_pair->asking(&a)) return false;
    if (shown) *shown = b3native::online::display_name(a.name.empty() ? std::string("Player") : a.name, a.number);
    if (is_friend) *is_friend = my_friends().is_friend(a.key);
    if (id) *id = a.id;
    return true;
}
void online_two_player_decide(unsigned id, bool yes) {
    std::array<std::uint8_t, 8> code{};
    if (!g_pair || (yes && !b3native::online::secure_random(code.data(), code.size()))) return;
    if (!g_pair->decide(id, yes, b3native::online::LinkEnd::now_ms(), two_player_wall(), code))
        std::fprintf(stderr, "[online-host] two-player: the host's answer came after its question ended (nothing decided)\n");
}
int online_two_player_phase() { return g_pair ? static_cast<int>(g_pair->state()) : 0; }
bool online_two_player_told_to_wait() { return g_pair && g_pair->told_to_wait(); }
bool online_two_player_adopted(std::string* setting) { return g_pair && g_pair->adopted(setting, nullptr); }
int online_two_player_status(TwoPlayerGo* out, std::string* why) {
    namespace on = b3native::online;
    if (!g_pair) return 0;
    if (g_pair->state() == on::TwoPlayerPairing::kFailed) {
        if (why) *why = g_pair->why();
        g_pair.reset();
        return -1;
    }
    if (g_pair->state() != on::TwoPlayerPairing::kGo) return 0;
    if (out) {
        static const char* x = "0123456789abcdef";
        out->host = g_pair->host_role();
        out->peer_ep = on::LinkEnd::endpoint(g_pair->peer());
        out->peer_key_hex.clear();
        for (std::uint8_t b : g_pair->peer_key()) { out->peer_key_hex += x[b >> 4]; out->peer_key_hex += x[b & 15]; }
        out->pin_hex = on::fingerprint_hex(g_pair->host_role() ? on::key_fingerprint(g_pair->peer_key()) : g_pair->pin());
        out->code.clear();
        for (std::uint8_t b : g_pair->session_code()) { out->code += x[b >> 4]; out->code += x[b & 15]; }
        out->boot_to = g_pair->boot_to();
        out->port = g_link.port();
        out->adopt = g_pair->adopted(&out->adopt_setting, &out->adopt_voices);
    }
    return 1;
}
void online_set_text_identity(const std::string& language, const std::string& voices, const std::string& disc,
                              const std::string& setting, int voices_setting) {
    g_text_parts = b3native::online::TwoPlayerPairing::text_parts(language, voices, disc);
    g_text_setting = setting;
    g_text_voices = voices_setting;
}
void online_set_language_planner(std::function<std::uint64_t(const std::string& setting, int voices)> plan) { g_language_planner = std::move(plan); }
void online_set_release(const std::string& release) { g_release = release.substr(0, release.find('+')); }

// FRIENDS' Join (a friend hosting): where its link answered ("" not seen hosting)
std::string online_friend_endpoint(const std::array<std::uint8_t, 32>& pub) {
    const auto it = g_seen.find(pub);
    if (it == g_seen.end() || it->second.ep.unspecified() || it->second.state != 4) return std::string();
    return b3native::online::LinkEnd::endpoint(it->second.ep);
}

void online_set_racing(bool racing) { g_racing = racing; }
void online_set_race_stage(bool on) { g_race_stage = on; }
bool online_racing() { return g_racing; }
// stage 4 (the ROOM's READY): a joiner's 'R' ready(1) to the host on the reliable channel; the host's mask ('M' mask(4), the
// host's bit always set, a joiner's while it is linked and said ready) relayed to every joiner when it changes; cleared as a
// race starts (the next room starts unready). Display and the Start's reason only: no race state reads it (rollback-ready)
// RECORDS (online_ui.h): this player's head to head, friends first
namespace {
// Team Crush's game as RECORDS keeps it: its line written once a round's total has settled on the score page
void write_team_crush(std::int64_t total) {
    namespace on = b3native::online;
    if (!g_team_crush.open) g_team_crush.when = static_cast<std::uint64_t>(std::time(nullptr));
    std::vector<on::RaceEntry> all;
    all.push_back({{g_race.my_name, std::string(), 0, 0}, true, total, true});
    std::string names = " '" + g_race.my_name + "'";
    for (const b3native::online::RaceLatch::P& p : g_race.players) {
        all.push_back({{p.name, record_key_of(p.name), 0, 0}, true, total, false});
        names += " '" + p.name + "'";
    }
    const on::RaceRecord r = on::race_by_team(all, on::TeamResult::kWon, 5, g_team_crush.when);
    std::fprintf(stderr, "[online-host] records: Team Crush: the score page's total %lld, the players%s (every one place 1)%s\n",
                 static_cast<long long>(total), names.c_str(), r.order.size() < 2 ? ", alone: not recorded" : g_team_crush.open ? ", the game's line updated" : ", recorded");
    if (r.order.size() < 2) return;
    const auto& had = my_records().races();   // (the game's own line only: the last one, this game's)
    if (g_team_crush.open && !had.empty() && had.back().mode == 5 && had.back().when == g_team_crush.when) my_records().replace_last(r);
    else my_records().add(r);
    g_team_crush.open = true;
    if (!my_records().save(my_key_dir())) std::fprintf(stderr, "[online-host] records: not saved\n");
}
}  // namespace

namespace {
void on_road_rage_decided(int rr_decided) {   // (a Road Rage line waiting: its places once the game has decided)
    b3native::online::RaceRecord r;
    if (!g_road_rage.decide(rr_decided, &r)) return;
    const auto& had = my_records().races();   // (its own line only: the last one, this race's)
    const bool there = !had.empty() && had.back().mode == 2 && had.back().when == g_road_rage.when;
    std::string places;
    for (const auto& p : r.order) places += " " + p.name + " " + std::to_string(p.place) + ";";
    std::fprintf(stderr, "[online-host] records: Road Rage decided (%s won): places%s%s\n", rr_decided == 1 ? "BLUE" : "RED", places.c_str(),
                 there ? " (the race's line updated)" : " (its line not the last: left as it was)");
    if (!there) return;
    my_records().replace_last(r);
    if (!my_records().save(my_key_dir())) std::fprintf(stderr, "[online-host] records: not saved\n");
}
}  // namespace
void online_records_note_race(const std::vector<OnlineRaceCar>& others) {
    const gaddr logic = b3host::load<std::uint32_t>(kOnlineStage + 0x1B4u) & 0x01FFFFFFu;
    std::vector<b3native::online::RaceLatch::P> cars;
    for (const OnlineRaceCar& p : others) cars.push_back({record_clean_name(p.name), p.team});
    if (g_race.note(logic ? b3host::vcall<int>(logic, 0, 0x9Cu) : -1, record_clean_name(guest_name(0x01E3D558u)),
                    b3host::load<std::uint8_t>(0x0064D3B0u + 0x1160u), cars))
        g_road_rage.end();   // (review: a new race began -- even one with no ROOM frame before it -- the last race's open line waits no more)
}
void online_records_frame(int rr_decided) {
    g_rr_decided = rr_decided;
    on_road_rage_decided(rr_decided);
}
void online_records_launch(int rr_decided) {
    on_road_rage_decided(rr_decided);   // (the last answer, before the next race's stage clears it)
    g_road_rage.end();                  // (not decided by now: the line stays without an outcome)
    if (!g_race.driven && !g_race.reported) return;   // (already new: the ROOM is up for many VBlanks)
    if (const std::int64_t t = g_team_crush.page.left(); t >= 0 && g_race.kind == 5) write_team_crush(t);
    g_race.launch();
    g_team_crush = TeamCrushGame();   // (review: a Team Crush game ends at the latest with the next launch)
}
void online_records_race_over() {
    g_race.over();
    if (const std::int64_t t = g_team_crush.page.left(); t >= 0 && g_race.kind == 5) write_team_crush(t);
    g_team_crush = TeamCrushGame();   // (a Team Crush game ends with the race's own latch: the next is a new game)
}

void online_records_team_crush_frame(std::uint32_t logic, std::uint32_t state) {
    // [C CB3OnlineCoOpCrashLogic, func_0038E6F0]: no rounds count -- each round's score page (state 7 -> 8 -> 10) ends
    // with the host's Next Round (13, a new round) or Quit To Lobby (the race stage left, no 13). Its total [C vfunc_F0:
    // all the players' crashes together] is the one team's: every player place 1 (a game together, neither ahead). The
    // total read at state 10 (in round 1 the joiner's own entry was still 0 at state 7), written once it has held 30
    // VBlanks, or at the latest as the page is left (13, or the stage gone: the last one read): TeamCrushPage. One line a
    // game, updated in place at each later round; a round broken off before its score page: not counted, the earlier stay
    std::int64_t t = -1;
    if (!logic) t = g_team_crush.page.left();   // (the rounds left)
    else if (g_race.kind == 5) t = g_team_crush.page.frame(state, state == 10 ? b3host::vcall<int>(logic, 0, 0xF0u) : 0);
    if (t >= 0) write_team_crush(t);
}
std::vector<OnlineHeadToHead> online_head_to_head() {
    std::vector<OnlineHeadToHead> v;
    static auto is_friend = [](const std::string& fp) {
        for (const auto& f : my_friends().friends())
            if (b3native::online::fingerprint_hex(b3native::online::key_fingerprint(f.pub)) == fp) return true;
        return false;
    };
    for (const auto& h : my_records().head_to_head(+is_friend)) v.push_back({h.name, h.races, h.ahead, h.behind});
    return v;
}
std::uint32_t online_room_ready_mask() { return ready_mask_now(); }
// (2026-12-23: the host's name kept from its welcome -- the words after its game has gone name it: its link closed by then
//  left only "The host's game" inside a sentence; kept each poll of the host's link, link_poll_join)
std::string online_host_name() {
    if (b3native::online::joining() && g_link.is_open()) {
        std::string n = g_link.host_name();
        if (!n.empty()) g_host_name_kept = n;
        if (!n.empty()) return n;
    }
    return g_host_name_kept;
}
void online_forget_host_name() { g_host_name_kept.clear(); }
bool online_link_failed() { return g_link_failed; }
void online_drop_invites() { g_invites.clear(); }   // (out of ONLINE: invites only while in ONLINE)
unsigned online_list_answers() { return g_list_answers; }
bool online_was_kicked(std::string* by) { if (by) *by = g_kicked ? g_kicked_by : std::string(); return g_kicked; }
void online_results_set_waiting(bool on) {
    if (!b3native::online::joining() || !link_open()) return;
    link_send_host(std::string(1, 'J') + static_cast<char>(on ? 1 : 0));   // (not 'Q': "Q\x01" is the link's own kGameOver)
    std::fprintf(stderr, "[online-host] %llu: RESULTS: To the room %s told to the host\n", static_cast<unsigned long long>(vblank_count()), on ? "pressed" : "left");
}
std::uint32_t online_results_wait_mask() { return g_results_wait_bits; }
void online_room_set_ready(bool ready) {
    g_ready_me = ready;
    if (!b3native::online::joining() || !link_open()) return;
    link_send_host(std::string(1, 'R') + static_cast<char>(ready ? 1 : 0));
    std::fprintf(stderr, "[online-host] %llu: READY %s told to the host\n", static_cast<unsigned long long>(vblank_count()), ready ? "on" : "off");
}

}  // namespace b3native::platform
