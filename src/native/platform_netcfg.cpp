// The network adaptor and its configuration, for `native_play --online` (online phase 0b; docs/online-native.md 4).
//
// A PS2 with a network adaptor and a configuration on its memory card: SMAP.IRX loads (platform_sif.cpp), the game's
// network start-up (CGtPS2LibNet's thread, 0x22DEF0 for the configuration list, 0x22DB20 for the interface) reaches
// the adaptor's IOP modules through Sony's libraries, and this file answers there, at the libraries' entry points
// (libnetcnfif, libnet, libinet, libinsck, libsif's DMA) and, for the two ezNetCnf / ezNetCtl modules the game calls
// through SIF RPC itself (the game's own ezNetCnf* / ezNetCtl* wrappers, 0x345250-0x345C20), at the RPC layer:
// sceSifSearchModuleByName / sceSifBindRpc / sceSifCallRpc / sceSifCheckStatRpc.
//
// What the PC offers: one configuration, "PC Network" (ethernet, usable), whose interface comes up at once with the
// address 192.168.0.10 / 255.255.255.0 (the game shows no address; the later phases carry its datagrams over the
// port's own overlay). Off (no `--online`), every row is fatal as before: nothing reaches them.
//
// Evidence: the callers' code [C decomp src/b3/_unclassified/func_0022DEF0.cpp, func_0022DB20.cpp, func_0022DA60.cpp,
// ezNetCnf_release_lib_*.cpp, src/nonmatching/ezNetCnf*.cpp, ezNetCtl*.cpp, the SelNetConfig page's Prepare and Update]:
// the reply layouts below are what those read. The IOP modules themselves are not read [G where marked].
#include "online_prerace.h"   // [menus hook] the pre-race band's data
#include "platform.h"
#include "online_link.h"
#include "game_seal.h"
#include <algorithm>
#include "platform_sif.h"

#include "b3host/call.h"
#include "b3host/native_backend.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <string>

namespace b3native::platform {
namespace {

using b3host::CallArgs;
using b3host::CallResult;
using b3host::gaddr;

inline std::uint32_t u32(const CallArgs& a, unsigned i) { return a.gpr[i].w[0]; }
inline std::int32_t s32(const CallArgs& a, unsigned i) { return static_cast<std::int32_t>(a.gpr[i].w[0]); }
inline void ret(CallResult& r, std::int32_t v) {
    r = CallResult{};
    r.v0 = b3host::detail::gpr64(b3host::detail::sext32(static_cast<std::uint32_t>(v)));
}
inline std::uint32_t ld(gaddr p) { return b3host::load<std::uint32_t>(p); }
inline void st(gaddr p, std::uint32_t v) { b3host::store<std::uint32_t>(p, v); }
void put_text(gaddr p, const char* s, std::uint32_t max) {   // a NUL-terminated text, the rest of `max` zeroed
    for (std::uint32_t i = 0; i < max; ++i) b3host::store<std::uint8_t>(p + i, i < std::strlen(s) ? static_cast<std::uint8_t>(s[i]) : 0);
}
void zero(gaddr p, std::uint32_t n) {
    for (std::uint32_t i = 0; i < n; ++i) b3host::store<std::uint8_t>(p + i, 0);
}
std::string hex_(std::uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%08X", v);
    return b;
}
std::string cstr(gaddr p, std::size_t max) {
    std::string s;
    while (p && s.size() < max) {
        const char c = static_cast<char>(b3host::load<std::uint8_t>(p++));
        if (!c) break;
        s += c;
    }
    return s;
}

// The adaptor's address (a local network) [G]
// (192.168.0.(10 + the player's index): the host's is 10; a second copy on the overlay link is 11 ...)
struct IpBytes { std::uint8_t b[4]; std::uint8_t operator[](int i) const { return b[i]; } };
IpBytes local_ip() { const std::uint32_t a = b3native::online::virtual_address(b3native::online::player_index()); return IpBytes{{static_cast<std::uint8_t>(a >> 24), static_cast<std::uint8_t>(a >> 16), static_cast<std::uint8_t>(a >> 8), static_cast<std::uint8_t>(a)}}; }
constexpr std::uint8_t kMask[4] = {255, 255, 255, 0};

// The two RPC servers the game binds [C ezNetCnfInit 0x345250 / ezNetCtlInit 0x345660]
constexpr std::uint32_t kSidCnf = 0x75499128u;   // module "eznetcnf"
constexpr std::uint32_t kSidCtl = 0x75488909u;   // module "eznetctl_inet"

// ezNetCtl's state: the properties' IOP buffer, the interface's state and the events waiting for ezNetCtlWaitEventTO
constexpr std::uint32_t kCtlBuffer = 0x00180000u;   // the IOP address `fn 0` gives (any nonzero)
constexpr std::int32_t kEventProperties = 1;        // the properties are set [C ezNetCtlSetProperties: 1 = done]
constexpr std::int32_t kEventDown = 11;             // the interface is down [C func_0022DA60 waits for 11]
struct Ctl {
    bool up = false;
    unsigned polls = 0;            // status polls since the interface was brought up
    std::deque<std::int32_t> events;
};
Ctl g_ctl;
std::map<gaddr, std::uint32_t> g_clients;   // a bound client -> its server id
std::map<std::string, std::int32_t> g_modules;   // a module found by name -> its id

}  // namespace

// online on demand (2026-12-11): native_play --online-ready (the launcher's Play) starts with online off, as an offline
// run (no network adapter at boot, no socket, fast loading as set); the main menu's ONLINE turns it on for the rest of
// the run (tools/native/online_ui.h), and "in the ONLINE section" lasts until the player is back on the main menu
void online_turn_on() { b3native::online::set_online_on(); }
void online_set_in_section(bool in) { b3native::online::set_in_online_section(in); }
bool online_in_section() { return b3native::online::in_online_section(); }

// B3NATIVE_ONLINE=1 (native_play --online; B3NATIVE_NET_ADAPTER=1 is the name before phase 0b), read at each use so the
// unit test can switch it
bool online_enabled() {
    if (b3native::online::online_on()) return true;
    const char* a = std::getenv("B3NATIVE_ONLINE");
    if (a && *a == '1') return true;
    const char* b = std::getenv("B3NATIVE_NET_ADAPTER");
    return b && *b == '1';
}

// B3NATIVE_ONLINE_HOST=1 (native_play --online-host); read at each use
bool online_host_enabled() {
    if (b3native::online::online_on()) return true;   // (on demand: this copy's own lobby, as --online-host)
    const char* a = std::getenv("B3NATIVE_ONLINE_HOST");
    return online_enabled() && a && *a == '1';
}

namespace {

void need_online(const char* row) {
    if (!online_enabled()) stub_unexpected(row, "a network call with the network adaptor off (native_play --online)");
}

// ======================================================================================================== ezNetCnf
// fn 1, ezNetCnfGetCombinationList(path, flags, buffer): the send block (0x180 bytes) is {+0 the EE buffer, +4 the
// flags, +0x10 the path of the configuration file}; the IOP DMAs the list into the buffer (0x800 bytes) and answers
// the count (> 0), or an error (-15 no configuration file, -14 / -1 not usable) [C func_0022DEF0's switch]. The list:
// +0 the count, +4 the default entry (1-based) [C the SelNetConfig page's Prepare via func_0022E6B0], then from +0x30
// entries of 0xC8 bytes: +0 an int, 0 = usable, +4 the type (3 is hidden, 3 and 4 are flagged), +8 the combination's
// name (0x40, what GetProperties is given), +0x48 the shown name (0x40), +0x88 the help text (0x40).
constexpr std::int32_t kCnfEntries = 1;
void cnf_get_list(gaddr send, gaddr recv) {
    const gaddr list = ld(send);
    zero(list, 0x800);
    st(list + 0, kCnfEntries);
    st(list + 4, 1);
    const gaddr e = list + 0x30;
    st(e + 0, 0);   // usable
    st(e + 4, 1);   // ethernet
    put_text(e + 0x08, "pcnet", 0x40);
    put_text(e + 0x48, "PC Network", 0x40);
    put_text(e + 0x88, "The network of this computer", 0x40);
    if (recv) st(recv, kCnfEntries);
}
// fn 2, ezNetCnfGetProperties(path, name, buffer): {+0 the EE buffer, +0x10 the path, +0x110 the combination's name};
// the IOP DMAs the 0x1340-byte property block (the network configuration ezNetCtl is given) and answers >= 0.
void cnf_get_properties(gaddr send, gaddr recv) {
    const gaddr props = ld(send);
    zero(props, 0x1340);
    put_text(props + 0x10, cstr(send + 0x110, 0x6F).c_str(), 0x70);   // [G] the block only returns to ezNetCtl
    if (recv) st(recv, 0);
}

// ======================================================================================================== ezNetCtl
// fn 0 the properties' IOP buffer, fn 1 apply them (queues event 1), fn 3 the status (below), fn 4 wait for an event
// (the timeout in the send word; -1: none), fn 5 interface up, fn 6 interface down (queues event 11).
// The status reply (0x180 bytes): +0 the result (0), +0x10 the interface's text (empty: nothing to recreate), +0x110
// a 0x38-byte block the game copies [C ezNetCtlGetStatus]: +0x28 / +0x2C the text's kind and error (0), +0x30 the
// state [C func_0022DB20: 3 connected, 5 connected with an error word, 0 failed; others wait], +0x34 the kind
// (0 ethernet: a 30 s limit on the wait). First poll: 2 (starting); then 3.
void ctl_call(std::int32_t fn, gaddr send, gaddr recv, std::uint32_t recvlen) {
    switch (fn) {
    case 0:
        if (recv && recvlen >= 4) st(recv, kCtlBuffer);
        break;
    case 1:
        g_ctl.events.push_back(kEventProperties);
        if (recv && recvlen >= 4) st(recv, 0);
        break;
    case 3:
        if (recv && recvlen >= 0x180) {
            zero(recv, 0x180);
            // (connected at the first poll: the PC's network is up already; a "starting" answer first cost the game's
            // status loop a whole second, its next look 60 VBlanks later [C func_0022DB20: ezNetCtlGetStatus each 60])
            const std::uint32_t state = !g_ctl.up ? 0u : (++g_ctl.polls, 3u);
            st(recv + 0x110 + 0x30, state);
            st(recv + 0x110 + 0x34, 0);
        }
        break;
    case 4:
        if (recv && recvlen >= 4) {
            std::int32_t ev = -1;
            if (!g_ctl.events.empty()) { ev = g_ctl.events.front(); g_ctl.events.pop_front(); }
            st(recv, static_cast<std::uint32_t>(ev));
        }
        (void)send;
        break;
    case 5:
        g_ctl.up = true;
        g_ctl.polls = 0;
        if (recv && recvlen >= 4) st(recv, 0);
        break;
    case 6:
        g_ctl.up = false;
        g_ctl.events.push_back(kEventDown);
        if (recv && recvlen >= 4) st(recv, 0);
        break;
    default:
        stub_unexpected("sceSifCallRpc", "ezNetCtl function " + std::to_string(fn));
    }
}

}  // namespace

// ======================================================================================================== the SIF RPC layer
// A module the game searches for: eznetcnf and eznetctl_inet exist (the ids count up from 0x40); any other is not found
std::int32_t netcfg_search_module(const std::string& name) {
    need_online("sceSifSearchModuleByName");
    if (name != "eznetcnf" && name != "eznetctl_inet")
        stub_unexpected("sceSifSearchModuleByName", "\"" + name + "\" (the network configuration modules are eznetcnf and eznetctl_inet)");
    const auto it = g_modules.find(name);
    if (it != g_modules.end()) return it->second;
    const std::int32_t id = 0x40 + static_cast<std::int32_t>(g_modules.size());
    g_modules[name] = id;
    return id;
}
bool netcfg_module_known(std::int32_t id) {
    for (const auto& [n, i] : g_modules) if (i == id) return true;
    return false;
}

// sceSifBindRpc(client, sid, mode): the client's server field (+0x24, `sceSifClientData.serve`) set, 0
bool netcfg_bind_rpc(gaddr client, std::uint32_t sid) {
    if (!online_enabled() || (sid != kSidCnf && sid != kSidCtl)) return false;
    g_clients[client] = sid;
    st(client + 0x04, 0);          // (the header's packet address: none)
    st(client + 0x24, 0x00100000u | (sid & 0xFFFFu));   // the server: any nonzero
    stub_note("sceSifBindRpc", sid == kSidCnf ? "ezNetCnf server bound" : "ezNetCtl server bound");
    return true;
}
// sceSifCallRpc(client, fn, mode, send, ssize, recv, rsize, endfunc, endparam): served at once (mode 0, and no end
// function: the game's wrappers call it so)
bool netcfg_call_rpc(const CallArgs& a) {
    const auto it = g_clients.find(u32(a, 0));
    if (it == g_clients.end()) return false;
    const std::int32_t fn = s32(a, 1);
    const gaddr send = u32(a, 3), recv = u32(a, 5);
    const std::uint32_t recvlen = u32(a, 6);
    if (u32(a, 7) != 0) stub_unexpected("sceSifCallRpc", "an end function on a network configuration call");
    sif::next_dma_id();
    if (it->second == kSidCnf) {
        switch (fn) {
        case 1: cnf_get_list(send, recv); break;
        case 2: cnf_get_properties(send, recv); break;
        default: stub_unexpected("sceSifCallRpc", "ezNetCnf function " + std::to_string(fn));
        }
    } else {
        ctl_call(fn, send, recv, recvlen);
    }
    return true;
}
bool netcfg_bound(gaddr client) { return g_clients.count(client) != 0; }

// ======================================================================================================== libsif DMA
// sceSifSetDma's transfers to ezNetCtl's buffer (its properties: nothing on the IOP keeps them) are taken; the row is
// B3ROUTE's (sif_set_dma, platform_distortion.cpp), which asks here first
bool netcfg_sif_dma(std::uint32_t iop_addr) { return online_enabled() && iop_addr == kCtlBuffer; }

// ======================================================================================================== libnetcnfif
// sceNetcnfifInit(buffer) / sceNetcnfifTerm(): libnetcnfif's RPC binding to the NETCNF module: nothing is bound
void netcfg_netcnfif_init(const CallArgs&, CallResult& r) { need_online("sceNetcnfifInit"); r = CallResult{}; }
void netcfg_netcnfif_term(const CallArgs&, CallResult& r) { need_online("sceNetcnfifTerm"); r = CallResult{}; }
// int sceNetcnfifCreateMc2Thread(int priority): the thread that serves NETCNF's memory card requests: a handle (> 0, as
// a thread id); sceNetcnfifDeleteMc2Thread(id): gone. The port answers the configuration without the card.
void netcfg_create_mc2_thread(const CallArgs&, CallResult& r) { need_online("sceNetcnfifCreateMc2Thread"); ret(r, 1); }
void netcfg_delete_mc2_thread(const CallArgs&, CallResult& r) { need_online("sceNetcnfifDeleteMc2Thread"); r = CallResult{}; }

// ======================================================================================================== libnet / libinet / libinsck
// void sceSifMInitRpc(int mode): libsif's multi-client RPC start-up (libinsck / libnet's): nothing to set up
void netcfg_sif_minit_rpc(const CallArgs&, CallResult& r) { need_online("sceSifMInitRpc"); r = CallResult{}; }
// int sceLibnetInitialize(ctx, sendbuf, recvbuf, ...) / sceLibnetTerminate(ctx): 0
void netcfg_libnet_initialize(const CallArgs&, CallResult& r) { need_online("sceLibnetInitialize"); ret(r, 0); }
void netcfg_libnet_terminate(const CallArgs&, CallResult& r) { need_online("sceLibnetTerminate"); ret(r, 0); }
// int func_003D41B8(ctx, handler) = sceLibnetRegisterHandler, sceLibnetUnregisterHandler(ctx, handler): 0
void netcfg_libnet_register(const CallArgs&, CallResult& r) { need_online("sceLibnetRegisterHandler"); ret(r, 0); }
void netcfg_libnet_unregister(const CallArgs&, CallResult& r) { need_online("sceLibnetUnregisterHandler"); ret(r, 0); }
// int sceLibnetWaitGetAddress(ctx, handler, int *id, int count, sceInetAddress *addr, int flags): the first interface
// (1) and its address [the 0x1C-byte address blocks hold the four octets first: the other rows read them back]
void netcfg_libnet_wait_get_address(const CallArgs& a, CallResult& r) {
    need_online("sceLibnetWaitGetAddress");
    if (u32(a, 2)) st(u32(a, 2), 1);
    if (u32(a, 4)) { zero(u32(a, 4), 0x1C); for (int i = 0; i < 4; ++i) b3host::store<std::uint8_t>(u32(a, 4) + i, local_ip()[i]); }
    ret(r, 0);
}
// int sceInetGetInterfaceList(ctx, handler, int *ids, int max): one interface, id 1
void netcfg_inet_get_interface_list(const CallArgs& a, CallResult& r) {
    need_online("sceInetGetInterfaceList");
    if (u32(a, 2) && s32(a, 3) > 0) st(u32(a, 2), 1);
    ret(r, 1);
}
// int sceInetInterfaceControl(ctx, handler, id, code, void *buf, int len): code 9 the address, 13 the netmask [C the
// calls of func_0022DB20, sceInetCC_GET_ADDRESS / sceInetCC_GET_NETMASK, SDK inet.h], as a 16-byte address block
void netcfg_inet_interface_control(const CallArgs& a, CallResult& r) {
    need_online("sceInetInterfaceControl");
    const std::int32_t code = s32(a, 3);
    const gaddr buf = u32(a, 4);
    const std::uint32_t len = u32(a, 5);
    if (code != 9 && code != 13) stub_unexpected("sceInetInterfaceControl", "control code " + std::to_string(code));
    if (buf && len >= 4) {
        zero(buf, len);
        for (int i = 0; i < 4; ++i) b3host::store<std::uint8_t>(buf + i, code == 9 ? local_ip()[i] : kMask[i]);
    }
    ret(r, 0);
}
// int sceInetAddress2String(ctx, handler, char *buf, int len, sceInetAddress *addr): the dotted text
void netcfg_inet_address2string(const CallArgs& a, CallResult& r) {
    need_online("sceInetAddress2String");
    char t[20];
    const gaddr p = u32(a, 4);
    std::snprintf(t, sizeof t, "%u.%u.%u.%u", b3host::load<std::uint8_t>(p), b3host::load<std::uint8_t>(p + 1),
                  b3host::load<std::uint8_t>(p + 2), b3host::load<std::uint8_t>(p + 3));
    const std::uint32_t len = u32(a, 3);
    if (len < std::strlen(t) + 1) { ret(r, -1); return; }
    put_text(u32(a, 2), t, len);
    ret(r, 0);
}
// unsigned sceInsockInetAddr(const char *) / int sceInsockInetAton(const char *, in_addr *): the dotted text to the
// address in network order (the first octet is the first byte), as the BSD functions: Addr gives 0xFFFFFFFF for a text
// that is not one; Aton 1 / 0
bool parse_dotted(const std::string& s, std::uint8_t out[4]) {
    unsigned v[4];
    char tail = 0;
    if (std::sscanf(s.c_str(), "%u.%u.%u.%u%c", &v[0], &v[1], &v[2], &v[3], &tail) != 4) return false;
    for (int i = 0; i < 4; ++i) { if (v[i] > 255) return false; out[i] = static_cast<std::uint8_t>(v[i]); }
    return true;
}
void netcfg_insock_inet_addr(const CallArgs& a, CallResult& r) {
    std::uint8_t o[4];
    if (!parse_dotted(cstr(u32(a, 0), 32), o)) { ret(r, -1); return; }
    ret(r, static_cast<std::int32_t>(static_cast<std::uint32_t>(o[0]) | static_cast<std::uint32_t>(o[1]) << 8 |
                                      static_cast<std::uint32_t>(o[2]) << 16 | static_cast<std::uint32_t>(o[3]) << 24));
}
void netcfg_insock_inet_aton(const CallArgs& a, CallResult& r) {
    std::uint8_t o[4];
    if (!parse_dotted(cstr(u32(a, 0), 32), o)) { ret(r, 0); return; }
    for (int i = 0; i < 4; ++i) b3host::store<std::uint8_t>(u32(a, 1) + i, o[i]);
    ret(r, 1);
}
// int sceInsockTerminate(int): 0
void netcfg_insock_terminate(const CallArgs&, CallResult& r) { need_online("sceInsockTerminate"); ret(r, 0); }
// htonl / htons (the EE is little endian, the network big): the byte swaps libinsck keeps at 0x2372F8 / 0x237320
void netcfg_insock_swap32(const CallArgs& a, CallResult& r) {
    const std::uint32_t v = u32(a, 0);
    ret(r, static_cast<std::int32_t>(v << 24 | (v & 0xFF00u) << 8 | (v >> 8 & 0xFF00u) | v >> 24));
}
void netcfg_insock_swap16(const CallArgs& a, CallResult& r) {
    const std::uint32_t v = u32(a, 0);
    ret(r, static_cast<std::int32_t>((v << 8 & 0xFF00u) | (v >> 8 & 0xFFu)));
}
// The datagram socket CGtPS2LibNet makes once the interface is up [C func_0022E110 case 6: sceInsockSocket(2, 2, 0)
// then sceInsockBind(socket, {family 2, port 3658, the interface's address}, 16)]: a socket number, and the bind taken.
// Nothing is sent or received yet (phase 3 carries the game's datagrams). sceInsockShutdown(socket, 2): 0
// M1b (hardening): which player a datagram on the game socket is from, or -1 when it is to be dropped: only from that
// player's address (online_link.h peer_ip: the loopback for copies on one machine; the joined host, or where a joiner's
// authenticated hello came from), from that player's real port, and whole: at most kMaxGameDatagram bytes (the game's largest message: a race update with 24 traffic cars is
// 0x240 + 16, a replay chunk 1000 + 0x18 + 16) and no more than the game's receive buffer holds. A datagram is dropped,
// never cut: the game's parsers trust the lengths inside it. (netstep7: the game socket now takes the sender from the
// pair key that opened the datagram -- game_seal, its table address, LAN candidate or moved port alike -- with the same
// size rules; this address rule is kept for its tests.)
constexpr std::size_t kMaxGameDatagram = 1472;   // one Ethernet frame's UDP payload
int game_datagram_from(std::uint32_t ip, std::uint16_t port, std::size_t size, std::uint32_t buflen) {
    if (size > kMaxGameDatagram || size > buflen) return -1;
    for (unsigned i = 0; i <= b3native::online::kMaxPlayerIndex; ++i)   // (M8: that player's address and port: the host's table, else
        if (port == b3native::online::peer_port(i) && ip == b3native::online::peer_ip(i)) return static_cast<int>(i);   // game_port(i))
    return -1;
}
// Phase 2: the bound datagram socket is a real UDP socket on the overlay link (online_link.h): port 3658 of the virtual address
// 192.168.0.(10 + index) is the real port game_port(index) on the loopback. sendto maps the destination's virtual address to
// its real port (an address that is no player's, such as the SSDP multicast group, is dropped: UPnP finds no gateway);
// recvfrom gives the sender's virtual address and port 3658. Without a bound real socket the old answers stay.
b3native::online::LinkSocks g_game_sock;   // (IPv6 step d: an IPv6 one beside it when this computer has an address to offer)
// IPv6 step f2 (the temporary address rotated): the game socket's IPv6 side bound again on its port; the host offers the
// new address in its table (a joiner's registration, every 2 s, carries it on its own)
void game_sock_rebind_v6(const b3native::online::Addr& bind) {
    namespace on = b3native::online;
    if (!g_game_sock.is_open()) return;
    g_game_sock.rebind_v6(bind);
    if (!on::joining()) online_set_own_game_v6(g_game_sock.v6_addr());
}
// IPv6 step (d): the game socket (both of its sockets) bound on `port`; the host tells its link its IPv6 candidate
bool game_sock_open(std::uint16_t port) {
    namespace on = b3native::online;
    bool ok = g_game_sock.open(port, on::bind_ip(), on::want_v6(), on::bind_v6());
    // (checks, --strict: B3NATIVE_ONLINE_TEST_NO_PORT=1 -- a joiner's every bind fails once it has a player index: pkgcheck
    //  step port's refusal; =once: the first join's only -- step port2b, the next join must work)
    static const char* no_port_e = std::getenv("B3NATIVE_ONLINE_TEST_NO_PORT");
    static const bool no_port_once = no_port_e && std::string(no_port_e) == "once";
    static bool no_port = no_port_e != nullptr;
    if (no_port && on::joining() && on::player_index() > 0) {
        if (no_port_once) no_port = false;
        g_game_sock.close();
        std::fprintf(stderr, "[online-host] game socket: port %u taken: no other port either: the join refused (check)\n", unsigned(port));
        on::set_game_port_failed(true);
        return false;
    }
    if (!ok && port && on::joining()) {
        // a joiner's port taken (another program, another copy): a port the system picks -- its registration with the host
        // (game_register, every 2 s, from this socket) gives the host and the others the port it has (2026-12-17)
        ok = g_game_sock.open(0, on::bind_ip(), on::want_v6(), on::bind_v6());
        std::fprintf(stderr, "[online-host] game socket: port %u taken: %s\n", unsigned(port),
                     ok ? ("another one the system gave, real port " + std::to_string(g_game_sock.port())).c_str() : "no other port either: the join refused");
    }
    if (on::joining()) on::set_game_port_failed(!ok);
    online_set_game_v6_rebinder(&game_sock_rebind_v6);
    if (ok && g_game_sock.has_v6())
        std::fprintf(stderr, "[online-host] game socket: IPv6 too, real port %u\n", unsigned(g_game_sock.port()));
    if (!on::joining()) online_set_own_game_v6(ok ? g_game_sock.v6_addr() : on::Addr());   // (the review's check: the bound one)
    return ok;
}
std::int32_t g_game_sock_num = -1;
// M4: a simulated bad network for the game's datagrams (online_link.h NetSim), from B3NATIVE_ONLINE_SIM ("loss=5,dup=1,
// delay=60,jitter=20,seed=7"); read once. A text that does not parse stops the run (a test asked for it).
struct NetSimState { bool on = false; b3native::online::NetSim sim; };
NetSimState& net_sim() {
    static NetSimState st = [] {
        NetSimState s;
        const char* e = std::getenv("B3NATIVE_ONLINE_SIM");
        if (!e || !*e) return s;
        b3native::online::NetSim::Config c;
        if (!b3native::online::NetSim::parse(e, &c)) stub_unexpected("B3NATIVE_ONLINE_SIM", std::string("not loss=,dup=,delay=,jitter=,seed= or a profile (clean, hotspot, badwifi, far, far150): ") + e);
        s.on = c.on();
        s.sim = b3native::online::NetSim(c);
        std::fprintf(stderr, "[online-host] udp sim: loss %u%%, dup %u%%, delay %u ms +- %u, seed %llu (the game's datagrams as they arrive)\n",
                     c.loss_pct, c.dup_pct, c.delay_ms, c.jitter_ms, static_cast<unsigned long long>(c.seed));
        return s;
    }();
    return st;
}
std::uint64_t wall_ms() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
std::uint64_t online_game_clock_ms() { return wall_ms(); }
std::int64_t online_game_peer_heard_ms(std::uint32_t game_addr, std::uint64_t not_before) {
    const int index = b3native::online::virtual_index(game_addr);
    if (index < 0) return -1;
    const std::uint64_t at = b3native::online::game_seal().last_opened(static_cast<unsigned>(index)), now = wall_ms();
    if (!at || at < not_before) return -1;
    return static_cast<std::int64_t>(now > at ? now - at : 0);
}
bool g_host_in_wait = false;   // (the pre-race data: the host's own copy has loaded -- its wait state runs)
std::uint64_t g_start_drop_until = 0;   // (the checks' B3NATIVE_ONLINE_TEST_START_DROP_MS: the game's datagrams dropped until then)
// M3: the game's datagrams on stderr ("[online-host] udp <VBlank> -> player n: size, the 16-byte header in hex"): the
// first kUdpLogFirst each way, then every kUdpLogEvery-th with the counts so far, the first 200 of 100 bytes or more and
// the first of each size
constexpr std::uint64_t kUdpLogFirst = 40, kUdpLogEvery = 500;
std::uint64_t g_udp_bytes[2] = {0, 0}, g_udp_count[2] = {0, 0};   // remotecar (step 4): the game's datagrams, received / sent
void udp_log(bool out, int peer, const std::string& d) {
    g_udp_bytes[out ? 1 : 0] += d.size();
    ++g_udp_count[out ? 1 : 0];
    static std::uint64_t n[2] = {0, 0}, big[2] = {0, 0};
    const std::uint64_t k = ++n[out ? 1 : 0];
    const bool large = d.size() >= 100 && ++big[out ? 1 : 0] <= 200;   // M4: the first 200 large ones each way too (replay chunks)
    static std::map<std::size_t, std::uint64_t> sizes[2];               // and the first of each size each way
    const bool first_size = sizes[out ? 1 : 0][d.size()]++ == 0;
    if (k > kUdpLogFirst && k % kUdpLogEvery != 0 && !large && !first_size) return;
    char hex[3 * 16 + 1] = {};
    for (std::size_t i = 0; i < d.size() && i < 16; ++i) std::snprintf(hex + 3 * i, 4, "%02x ", static_cast<unsigned char>(d[i]));
    std::fprintf(stderr, "[online-host] udp %llu %s player %d: %zu bytes (#%llu %s; %llu %s): %s\n", static_cast<unsigned long long>(vblank_count()),
                 out ? "->" : "<-", peer, d.size(), static_cast<unsigned long long>(k), out ? "sent" : "received",
                 static_cast<unsigned long long>(n[out ? 0 : 1]), out ? "received" : "sent", hex);
}
void netcfg_insock_socket(const CallArgs& a, CallResult& r) {
    need_online("sceInsockSocket");
    static std::int32_t next = 1;
    if (s32(a, 0) != 2 || s32(a, 1) != 2 || s32(a, 2) != 0)
        stub_unexpected("sceInsockSocket", "domain " + std::to_string(s32(a, 0)) + " type " + std::to_string(s32(a, 1)) + " protocol " + std::to_string(s32(a, 2)) + " (a UDP socket is 2, 2, 0)");
    ret(r, next++);
}
void netcfg_insock_bind(const CallArgs& a, CallResult& r) {
    need_online("sceInsockBind");
    if (s32(a, 2) != 16 || b3host::load<std::uint8_t>(u32(a, 1) + 1) != 2)
        stub_unexpected("sceInsockBind", "an address that is not a 16-byte IPv4 one");
    // (2026-12-24: never out of ONLINE, as the link -- a late bind of the game's would hold the port in the offline menus)
    if (online_host_enabled() && !g_game_sock.is_open() && !b3native::online::in_online_section()) {
        g_game_sock_num = s32(a, 0);   // (noted all the same: the next ONLINE's link binds it -- the game binds only once)
        std::fprintf(stderr, "[online-host] game socket %d: the game's bind out of ONLINE: no real port until ONLINE\n", s32(a, 0));
    }
    if (online_host_enabled() && !g_game_sock.is_open() && b3native::online::in_online_section()) {
        const unsigned idx = b3native::online::player_index();
        const bool ok = game_sock_open(b3native::online::game_port(idx));
        g_game_sock_num = s32(a, 0);
        std::fprintf(stderr, "[online-host] game socket %d (virtual %s:3658): %s, real port %u\n", g_game_sock_num, "192.168.0.x", ok ? "open" : "FAILED", g_game_sock.port());
    }
    ret(r, 0);
}
// online: game_seal's datagrams out: by the game socket, or by the relay (over the link, through the host)
void game_out(const std::vector<b3native::online::GameSeal::Out>& outs) {
    for (const auto& o : outs) {
        if (o.relay) b3native::online::relay_send(o.to, o.data);
        else g_game_sock.send(o.ep, o.data);
    }
}
// online (hole punching): a joiner's game socket registers with the host every 2 s (its router's outside address for it,
// which the host puts in the table for the others to punch to; it also keeps that address alive in the router)
void game_register() {
    static std::uint64_t next = 0;
    if (!b3native::online::joining() || !g_game_sock.is_open() || wall_ms() < next) return;
    next = wall_ms() + 2000;
    // netstep7: with the socket's own address (its LAN candidate: players behind the same router reach it there); IPv6
    // step d: and its IPv6 one (no router between: anyone can reach it there)
    namespace on = b3native::online;
    const on::Addr v6 = g_game_sock.v6_addr();   // (finding 10, the review's check: the address its socket is bound to)
    const std::string reg = online_game_registration(on::bind_ip(), g_game_sock.port(), v6);
    if (!reg.empty()) g_game_sock.send(on::join_addr(), reg);   // (either family: the host the join named)
}
// connection messages (2026-12-13): pairs proven by the relay, for the room's line (online_take_relayed)
std::vector<unsigned> g_relayed_new;
bool g_said_proven[b3native::online::kMaxPlayerIndex + 1] = {};   // (each seat's "proven" said once a game: the socket's close clears it)
// M8 review: a pair proven (game_seal.h), said once per player
// a pair's datagrams moved to a path proven both ways (finding 2's challenge, or its answered hello there): said each time
// -- the "proven" line above is said when the pair proves, often before its datagrams move to the better path
void say_moves() {
    for (const auto& [index, at] : b3native::online::game_seal().take_moves())
        std::fprintf(stderr, "[online-host] game: player %u now %s (%s)\n", index + 1, at.is_v4() ? "direct over IPv4" : "over IPv6",
                     b3native::online::addr_short(at).c_str());
}
void say_proven(unsigned index) {
    if (index > b3native::online::kMaxPlayerIndex || g_said_proven[index] || !b3native::online::game_seal().proven(index)) return;
    g_said_proven[index] = true;
    const auto& c = b3native::online::game_seal().counts();
    std::fprintf(stderr, "[online-host] game: player %u proven: its datagrams sealed%s (%llu probes sent, %llu held back before)\n", index + 1,
                 b3native::online::game_seal().relayed(index) ? ", by the relay"
                 : b3native::online::game_seal().endpoint(index).is_v4() ? "" : ", over IPv6",   // (IPv6 step d)
                 static_cast<unsigned long long>(c.probes),
                 static_cast<unsigned long long>(c.held_back));
    if (b3native::online::game_seal().relayed(index)) g_relayed_new.push_back(index);
}
std::vector<unsigned> online_take_relayed() {
    std::vector<unsigned> v;
    v.swap(g_relayed_new);
    return v;
}
// M8: the host gave this copy another player index than the one its game socket was bound for (the game binds it before
// the link's handshake is through): bound again on that index's port, as the table tells the others
void online_game_socket_rebind() {
    if (g_game_sock_num < 0) return;   // (the game has not bound it yet: it binds on the given index then)
    const std::uint16_t want = b3native::online::game_port(b3native::online::player_index());
    if (g_game_sock.is_open() && g_game_sock.port() == want) return;   // (a first bind that failed is tried again here)
    const std::uint16_t was = g_game_sock.port();
    g_game_sock.close();
    const bool ok = game_sock_open(want);
    std::fprintf(stderr, "[online-host] game socket %d: player %u: bound again on real port %u (was %u)%s\n", g_game_sock_num,
                 b3native::online::player_index() + 1, want, was, ok ? "" : ": FAILED");
}
// netstep7: the game socket bound again on its port at bind_ip() (the computer's network changed: online_network_check)
void online_game_socket_new_address() {
    if (!g_game_sock.is_open()) return;
    const std::uint16_t port = g_game_sock.port();
    g_game_sock.close();
    const bool ok = game_sock_open(port);
    std::fprintf(stderr, "[online-host] game socket %d: bound again on the new network, real port %u: %s\n", g_game_sock_num, unsigned(port), ok ? "open" : "FAILED");
}
// online on demand: the game socket closed as the player leaves the ONLINE section (bound again when the game binds it)
void online_game_socket_close() {
    if (g_game_sock.is_open()) std::fprintf(stderr, "[online-host] game socket %d: closed (out of ONLINE)\n", g_game_sock_num);
    g_game_sock.close();
    // (second read, a note: a seat's "linked through the host" line and its "proven" line said again in the next game --
    //  once a run, only each seat's first player was ever announced)
    std::fill(std::begin(g_said_proven), std::end(g_said_proven), false);
    g_relayed_new.clear();
    // (a join whose game socket bound nowhere is over -- the flag went with it, or every later join of the
    //  run was refused at once with the same "no port" words, the ports free again)
    b3native::online::set_game_port_failed(false);
}
const bool g_rebind_hooked = (b3native::online::set_index_hook(&online_game_socket_rebind), true);
const bool g_leave_hooked = (b3native::online::set_leave_hook(&online_game_socket_close), true);
const bool g_new_address_hooked = (b3native::online::set_new_address_hook(&online_game_socket_new_address), true);   // (netstep7)
void netcfg_insock_shutdown(const CallArgs&, CallResult& r) { need_online("sceInsockShutdown"); ret(r, 0); }
// The receive thread (func_0022E300) and the send thread poll the socket every frame: nothing arrives yet, so
// sceInsockRecvfrom gives -1 with errno 0x71 (the receive timeout the thread sets with sceInsockSetRecvTimeout), at the
// word __sceInsockErrnoLoc returns (libinsck's own fallback `enomem` word, 0x4AB6A4: its per-thread ones are not kept).
// sceInsockSendto takes the datagram and drops it (the length returned). Phase 3 carries them.
constexpr gaddr kErrnoWord = 0x004AB6A4u;
void netcfg_insock_errno_loc(const CallArgs&, CallResult& r) { need_online("__sceInsockErrnoLoc"); ret(r, static_cast<std::int32_t>(kErrnoWord)); }
void netcfg_insock_recvfrom(const CallArgs& a, CallResult& r) {
    need_online("sceInsockRecvfrom");
    if (g_game_sock.is_open() && s32(a, 0) == g_game_sock_num) {
        b3native::online::Addr src; std::string d;
        NetSimState& sim = net_sim();
        int from = -1;
        // M8 review: a datagram opened (game_seal.h: a proven player's sealed datagram; handshakes answered here), then
        // checked as before (that player's address and port, whole in the game's buffer)
        auto open = [&](const b3native::online::Addr& from_ep, const std::string& raw, std::string* pl) -> int {
            const std::uint16_t fport = from_ep.port;
            if (raw.size() > kMaxGameDatagram + b3native::online::GameSeal::kOverhead) return -1;
            // (checks: B3NATIVE_ONLINE_BLOCK_DIRECT=1 drops every datagram that comes straight, as a symmetric router
            // would: the pairs then go by the relay)
            // (IPv6 step d: "4" drops only IPv4 ones -- the pairs then prove themselves over IPv6, the loopback in checks)
            static const char block = [] { const char* e = std::getenv("B3NATIVE_ONLINE_BLOCK_DIRECT"); return e && (*e == '1' || *e == '4') ? *e : '\0'; }();
            if (block == '1' || (block == '4' && from_ep.is_v4())) return -1;
            unsigned f = 0;
            std::vector<b3native::online::GameSeal::Out> rep;
            const bool got = b3native::online::game_seal().receive(from_ep, raw, wall_ms(), &f, pl, &rep);
            static const bool trace = [] { const char* e = std::getenv("B3NATIVE_ONLINE_SEAL_TRACE"); return e && *e == '1'; }();
            static int traced = 0;
            if (trace && traced < 40 && (!got || !rep.empty()) && ++traced)
                std::fprintf(stderr, "[online-host] seal: in %c %zu bytes from port %u: %s, %zu answers (refused %llu)\n", raw.empty() ? '-' : raw[0], raw.size(), fport,
                             got ? "opened" : "not a game payload", rep.size(), static_cast<unsigned long long>(b3native::online::game_seal().counts().refused));
            game_out(rep);
            say_moves();
            if (fport >= b3native::online::game_port(0)) say_proven(fport - b3native::online::game_port(0));
            if (!got) return -1;
            // netstep7: the sender is the one whose pair key opened it (game_seal: from the table's address, its LAN
            // candidate or a port it moved to); whole in the game's buffer, never cut
            if (pl->size() > kMaxGameDatagram || pl->size() > u32(a, 2) || f > b3native::online::kMaxPlayerIndex) return -1;
            return static_cast<int>(f);
        };
        auto open_relayed = [&](unsigned rf, const std::string& raw, std::string* pl) -> int {
            unsigned f = 0;
            std::vector<b3native::online::GameSeal::Out> rep;
            const bool got = b3native::online::game_seal().receive_relayed(rf, raw, wall_ms(), &f, pl, &rep);
            game_out(rep);
            say_proven(rf);
            if (!got || pl->size() > u32(a, 2) || pl->size() > kMaxGameDatagram) return -1;
            return static_cast<int>(f);
        };
        game_register();
        auto next = [&]() -> bool {
            if (!sim.on) {
                std::string raw;
                while (g_game_sock.recv(&src, &raw)) {
                    from = open(src, raw, &d);
                    if (from >= 0) return true;   // not a player's, not sealed by it, or not whole in the game's buffer: dropped (never cut)
                }
                unsigned rf;
                while (b3native::online::relay_pop(&rf, &raw)) {   // (what the host passed on: the relay)
                    from = open_relayed(rf, raw, &d);
                    if (from >= 0) return true;
                }
                return false;
            }
            // M4: B3NATIVE_ONLINE_SIM: what arrived goes through the simulated network first; the game gets what is due
            const std::uint64_t now = wall_ms();
            std::string raw;
            while (g_game_sock.recv(&src, &raw)) {
                const int f = open(src, raw, &d);
                if (f >= 0) sim.sim.arrive(f, d, now);
            }
            unsigned rf;
            while (b3native::online::relay_pop(&rf, &raw)) {
                const int f = open_relayed(rf, raw, &d);
                if (f >= 0) sim.sim.arrive(f, d, now);
            }
            if (!sim.sim.take(now, &from, &d)) return false;
            if (d.size() > u32(a, 2)) return false;   // (a smaller buffer this call: dropped, never cut)
            const auto& n = sim.sim.counts();
            if (n.delivered % 1000 == 0)
                std::fprintf(stderr, "[online-host] udp sim: %llu arrived, %llu dropped, %llu doubled, %llu delivered, %zu held\n",
                             static_cast<unsigned long long>(n.arrived), static_cast<unsigned long long>(n.dropped),
                             static_cast<unsigned long long>(n.doubled), static_cast<unsigned long long>(n.delivered), sim.sim.queued());
            return true;
        };
        while (next()) {
            udp_log(false, from, d);
            const std::uint32_t n = static_cast<std::uint32_t>(d.size());
            for (std::uint32_t i = 0; i < n; ++i) b3host::store<std::uint8_t>(u32(a, 1) + i, static_cast<std::uint8_t>(d[i]));
            if (u32(a, 4)) {   // sockaddr_in: len, family 2, port 3658 (big end first), the sender's virtual address
                const std::uint32_t va = b3native::online::virtual_address(static_cast<unsigned>(from));
                zero(u32(a, 4), 16);
                b3host::store<std::uint8_t>(u32(a, 4), 16);
                b3host::store<std::uint8_t>(u32(a, 4) + 1, 2);
                b3host::store<std::uint8_t>(u32(a, 4) + 2, 3658 >> 8);
                b3host::store<std::uint8_t>(u32(a, 4) + 3, 3658 & 255);
                for (int i = 0; i < 4; ++i) b3host::store<std::uint8_t>(u32(a, 4) + 4 + i, static_cast<std::uint8_t>(va >> (24 - 8 * i)));
                if (u32(a, 5)) st(u32(a, 5), 16);
            }
            ret(r, static_cast<std::int32_t>(n));
            return;
        }
    }
    st(kErrnoWord, 0x71);
    ret(r, -1);
}
void netcfg_insock_sendto(const CallArgs& a, CallResult& r) {
    need_online("sceInsockSendto");
    if (g_game_sock.is_open() && s32(a, 0) == g_game_sock_num && u32(a, 4)) {
        std::uint32_t dst = 0;
        for (int i = 0; i < 4; ++i) dst = dst << 8 | b3host::load<std::uint8_t>(u32(a, 4) + 4 + i);
        const int to = b3native::online::virtual_index(dst);
        if (to >= 0 && g_start_drop_until && wall_ms() < g_start_drop_until) {   // (the checks' start drop: the datagram lost)
            static int said = 0;
            if (said++ < 3) std::fprintf(stderr, "[online-host] TEST: a game datagram to player %d dropped (the start drop)\n", to + 1);
            ret(r, s32(a, 2));
            return;
        }
        if (to >= 0) {
            std::string d;
            for (std::uint32_t i = 0; i < u32(a, 2) && i < 1500; ++i) d += static_cast<char>(b3host::load<std::uint8_t>(u32(a, 1) + i));
            // M8 review: sealed for that player once the pair has proven itself (game_seal.h); before that only a probe
            const auto outs = b3native::online::game_seal().send(static_cast<unsigned>(to), d, wall_ms());
            game_out(outs);
            game_register();
            static const bool trace = [] { const char* e = std::getenv("B3NATIVE_ONLINE_SEAL_TRACE"); return e && *e == '1'; }();
            static int traced = 0;
            if (trace && traced < 40 && !outs.empty() && outs[0].data[0] != 'G' && ++traced)
                std::fprintf(stderr, "[online-host] seal: out to player %d: %c %zu bytes to port %u\n", to + 1, outs[0].data[0], outs[0].data.size(), outs[0].ep.port);
            say_proven(static_cast<unsigned>(to));
            udp_log(true, to, d);
        } else {
            static int dropped = 0;
            if (dropped++ < 5)
                std::fprintf(stderr, "[online-host] udp %llu -> %u.%u.%u.%u:%u: %u bytes dropped (no player's address)\n", static_cast<unsigned long long>(vblank_count()),
                             dst >> 24, dst >> 16 & 255, dst >> 8 & 255, dst & 255, b3host::load<std::uint8_t>(u32(a, 4) + 2) << 8 | b3host::load<std::uint8_t>(u32(a, 4) + 3), u32(a, 2));
        }
    }
    ret(r, s32(a, 2));
}
void netcfg_insock_set_timeout(const CallArgs&, CallResult& r) { need_online("sceInsockSetRecvTimeout"); ret(r, 0); }

// ======================================================================================================== DNAS
// The game authenticates with Sony's DNAS before the lobby [C CB3NetworkManager::Prepare 0x2714C0 -> func_0026D2A0: the
// module file is read from the disc (func_0026C190), func_0026C0A0 starts it: DirtyDnasInit(image, size) patches it in
// and _dnasexports(&args, 1) begins; func_0026BEE0 / func_0026BE90 then poll func_0041BE30(mode) (nonzero: still busy)
// and take func_0041BE38(&result) (result +0 an int, < 0 a failure with texts after it; success writes only the first 8 bytes), then DirtyDnasShutdown]. The
// port has no DNAS server and no use for the module: the check is passed at once. DirtyDnasInit (ahead of the ea track's C,
// which would parse and relocate the module for nothing) answers 0 (loaded), the module's three exports are rows
// (they are 8-byte stubs the loader patches in retail): start, poll (0, finished) and result (0, success).
void netcfg_dnas_init(const CallArgs&, CallResult& r) { need_online("DirtyDnasInit"); ret(r, 0); }
void netcfg_dnas_shutdown(const CallArgs&, CallResult& r) { need_online("DirtyDnasShutdown"); r = CallResult{}; }
void netcfg_dnas_exports(const CallArgs&, CallResult& r) { need_online("_dnasexports"); ret(r, 0); }
void netcfg_dnas_poll(const CallArgs&, CallResult& r) { need_online("DNAS poll"); ret(r, 0); }
void netcfg_dnas_result(const CallArgs& a, CallResult& r) {
    need_online("DNAS result");
    if (u32(a, 0)) zero(u32(a, 0), 8);   // the err word and its pad: the caller's frame is shorter than its texts' full size
    ret(r, 0);
}

// ======================================================================================================== headsets
// CB3NetworkManager's voice layer (CGtLogitechHeadset, 0x2C2270-0x2C26D0) asks Logitech's USB headset library; the PC has
// no headset: lgAudInit does nothing, lgAudEnumHint says nothing changed (the hint word 0, result 0), lgAudEnumerate finds
// no device (0x80000004), lgAudClose closes nothing. Reached only by the online screens.
void netcfg_lgaud_init(const CallArgs&, CallResult& r) { r = CallResult{}; }
void netcfg_lgaud_enum_hint(const CallArgs& a, CallResult& r) {
    if (u32(a, 0)) st(u32(a, 0), 0);
    ret(r, 0);
}
void netcfg_lgaud_enumerate(const CallArgs&, CallResult& r) { ret(r, static_cast<std::int32_t>(0x80000004u)); }
void netcfg_lgaud_close(const CallArgs&, CallResult& r) { r = CallResult{}; }

// ======================================================================================================== the game's allocator
// CGtMalloc (0x3BB1D0 Free, 0x3BB210 Malloc) is a dlmalloc over the pool CGtMalloc::Create is given (mpBuffer 0x4E2ED0,
// mnPoolSize 0x4E1E94, mnPoolOffset 0x4E2ECC: the bytes taken so far); only the online code uses it (LobbyAlloc / LobbyFree
// and RpcAlloc: DirtySock's memory). Its _int_malloc (func_003BB7A0) is a decomp draft whose structs hold host-sized
// pointers: run natively it reads the arena's 32-bit links as 64-bit and faults on the first call. So Malloc and Free are
// rows over the same pool with a simple allocator (first fit, 16-byte headers {size, used}, 16-byte aligned results,
// neighbours merged on free) [G: retail's block layout is not kept; nothing reads it]. mnPoolOffset is the allocator's
// "started" mark: 0 (Create and the arena reset func_003BB270 leave it 0) starts the pool afresh at the next Malloc.
constexpr gaddr kPoolOffset = 0x004E2ECCu, kPoolBuffer = 0x004E2ED0u, kPoolSize = 0x004E1E94u;
constexpr std::uint32_t kHdr = 16;
void pool_start() {
    const gaddr base = ld(kPoolBuffer);
    const std::uint32_t size = ld(kPoolSize) & ~15u;
    st(base, size);       // one free block
    st(base + 4, 0);
    st(kPoolOffset, size);   // [taken: everything is the allocator's now]
}
void netcfg_gt_malloc(const CallArgs& a, CallResult& r) {
    need_online("CGtMalloc::Malloc");
    const std::uint32_t bytes = u32(a, 1);
    const gaddr base = ld(kPoolBuffer);
    if (!base || ld(kPoolSize) < 64) stub_unexpected("CGtMalloc::Malloc", "no pool (CGtMalloc::Create not called)");
    if (ld(kPoolOffset) == 0) pool_start();
    if (bytes >= 0xFFFFFFE0u) { ret(r, 0); return; }
    const std::uint32_t need = (bytes + kHdr + 15) & ~15u;
    const gaddr end = base + (ld(kPoolSize) & ~15u);
    for (gaddr p = base; p < end;) {
        const std::uint32_t size = ld(p);
        if (size < kHdr || p + size > end) stub_unexpected("CGtMalloc::Malloc", "a corrupt block header at " + hex_(p));
        if (!ld(p + 4) && size >= need) {
            if (size - need >= 2 * kHdr) {   // split
                st(p + need, size - need);
                st(p + need + 4, 0);
                st(p, need);
            }
            st(p + 4, 1);
            ret(r, static_cast<std::int32_t>(p + kHdr));
            return;
        }
        p += size;
    }
    ret(r, 0);   // the pool is full
}
void netcfg_gt_free(const CallArgs& a, CallResult& r) {
    need_online("CGtMalloc::Free");
    r = CallResult{};
    const gaddr mem = u32(a, 1);
    if (!mem) return;
    const gaddr base = ld(kPoolBuffer), end = base + (ld(kPoolSize) & ~15u);
    if (mem < base + kHdr || mem >= end || (mem & 15)) stub_unexpected("CGtMalloc::Free", "a pointer outside the pool: " + hex_(mem));
    const gaddr blk = mem - kHdr;
    if (!ld(blk + 4)) stub_unexpected("CGtMalloc::Free", "a block freed twice: " + hex_(mem));
    st(blk + 4, 0);
    // merge with the following free blocks, then with the preceding one (found by walking from the start)
    gaddr prev = 0;
    for (gaddr p = base; p < end; p += ld(p)) {
        if (p == blk) break;
        prev = p;
    }
    gaddr cur = blk;
    for (;;) {
        const gaddr nxt = cur + ld(cur);
        if (nxt >= end || ld(nxt + 4)) break;
        st(cur, ld(cur) + ld(nxt));
    }
    if (prev && !ld(prev + 4)) st(prev, ld(prev) + ld(cur));
}

// ======================================================================================================== sscanf
// int sscanf(const char *s, const char *fmt, ...) 0x126BD8: the online code parses address texts ("%d.%d.%d.%d", the NAT
// data's and the network manager's) and numbers with it. The conversions used there and the usual ones, for int-sized
// results: %d %i %u %x %c %s, `*` (skip), a field width, literal text and white space, %%; the count of conversions
// stored, or -1 (EOF) when the text ended before the first one. Anything else (floats, %[, %n, h / l / ll sizes) is
// fatal. The varargs: arguments from a2 on, 8-byte slots (a2, a3, t0-t3, then the stack).
void netcfg_sscanf(const CallArgs& a, CallResult& r) {
    gaddr in = u32(a, 0), fmt = u32(a, 1);
    unsigned next = 2;
    gaddr stack = a.sp;
    auto arg = [&]() -> std::uint32_t {
        if (next < 8) return u32(a, next++);
        const std::uint32_t v = ld(stack);
        stack += 8;
        return v;
    };
    auto peek = [&] { return static_cast<int>(b3host::load<std::uint8_t>(in)); };
    auto space = [](int c) { return c == ' ' || (c >= 9 && c <= 13); };
    int stored = 0;
    bool any = false;
    for (;;) {
        const int f = b3host::load<std::uint8_t>(fmt);
        if (!f) break;
        if (space(f)) { while (space(peek())) ++in; ++fmt; continue; }
        if (f != '%') {
            if (peek() != f) { if (!peek() && !any) { ret(r, -1); return; } break; }
            ++in; ++fmt; continue;
        }
        ++fmt;
        bool skip = false;
        if (b3host::load<std::uint8_t>(fmt) == '*') { skip = true; ++fmt; }
        unsigned width = 0;
        while (b3host::load<std::uint8_t>(fmt) >= '0' && b3host::load<std::uint8_t>(fmt) <= '9') width = width * 10 + (b3host::load<std::uint8_t>(fmt++) - '0');
        const int c = b3host::load<std::uint8_t>(fmt++);
        if (c == '%') { while (space(peek())) ++in; if (peek() != '%') break; ++in; continue; }
        if (c != 'c') while (space(peek())) ++in;
        if (!peek()) { if (!any) { ret(r, -1); return; } break; }
        if (c == 'd' || c == 'i' || c == 'u' || c == 'x' || c == 'X') {
            unsigned base = (c == 'x' || c == 'X') ? 16 : 10;
            bool neg = false;
            unsigned used = 0;
            auto room = [&] { return width == 0 || used < width; };
            if ((peek() == '-' || peek() == '+') && room()) { neg = peek() == '-'; ++in; ++used; }
            if (c == 'i' && peek() == '0' && room()) base = 8;   // (0x... : not modelled: %i is decimal / octal here)
            std::uint32_t v = 0;
            unsigned digits = 0;
            for (;;) {
                const int d = peek();
                unsigned x;
                if (d >= '0' && d <= '9') x = static_cast<unsigned>(d - '0');
                else if (base == 16 && d >= 'a' && d <= 'f') x = static_cast<unsigned>(d - 'a' + 10);
                else if (base == 16 && d >= 'A' && d <= 'F') x = static_cast<unsigned>(d - 'A' + 10);
                else break;
                if (x >= base || !room()) break;
                v = v * base + x; ++in; ++used; ++digits;
            }
            if (!digits) break;   // a matching failure
            if (!skip) { st(arg(), neg ? 0u - v : v); ++stored; }
        } else if (c == 's') {
            const gaddr out = skip ? 0 : arg();
            unsigned n = 0;
            while (peek() && !space(peek()) && (width == 0 || n < width)) { if (out) b3host::store<std::uint8_t>(out + n, static_cast<std::uint8_t>(peek())); ++in; ++n; }
            if (out) { b3host::store<std::uint8_t>(out + n, 0); ++stored; }
        } else if (c == 'c') {
            const gaddr out = skip ? 0 : arg();
            for (unsigned n = 0; n < (width ? width : 1); ++n) { if (out) b3host::store<std::uint8_t>(out + n, static_cast<std::uint8_t>(peek())); if (peek()) ++in; }
            if (out) ++stored;
        } else {
            stub_unexpected("sscanf", std::string("the conversion %") + static_cast<char>(c) + " (not modelled)");
        }
        any = true;
    }
    ret(r, stored);
}

// ======================================================================================================== the lobby's connection callback
// func_0033C670 (CGtLobbyPS2DirtySock's type-3 event callback, registered by Prepare): on a `disc` event it clears the
// lobby object's connection fields and records the error [C asm 0x33C670: a0 = the event's code word (the four-character
// reason: 'time', 'serv', 'down', ...), a1 = the event unchanged, into ConvertDirtySockError 0x336F10]. The decomp types
// that call as a method of the code word, which the native build checks as an object pointer and refuses ('time' is no
// address), so the callback is a row with the asm's own steps. `st` is the lobby object (a2), `ev` {+8 kind, +0xC code,
// +0x10 data}.
void netcfg_lobby_conn_callback(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    const gaddr ev = u32(a, 1), self = u32(a, 2);
    if (ld(ev + 8) != 0x64697363u) return;   // 'disc'
    auto b = [&](std::uint32_t off, std::uint8_t v) { b3host::store<std::uint8_t>(self + off, v); };
    b(0x110, 0); b(0x111, 0); b(0x112, 0); b(0x11C, 0);
    st(self + 0x12C, 0xFFFFFFFFu);
    b(0x11E, 0); st(self + 0x134, 0); b(0x121, 0); st(self + 0x124, 0); st(self + 0x128, 0); st(self + 0x130, 0);
    b(0x11F, 0); b(0x120, 1);
    const std::uint32_t code = ld(ev + 0xC);
    const std::int32_t err = b3host::call_guest<int>(0x00336F10u, code);
    b(0x112, 1); b(0x110, 0);
    st(self + 0x114, static_cast<std::uint32_t>(err));
    if (code == 0x646F776Eu) {   // 'down': the server's reason text
        const gaddr text = ld(ev + 0x10);
        bool end = false;
        for (std::uint32_t i = 0; i < 0x100; ++i) {
            const std::uint8_t c = end ? 0 : b3host::load<std::uint8_t>(text + i);
            if (!c) end = true;
            b(0x4 + i, c);
        }
    }
}

// func_00360B00 (retail 0x360B00): `CB3SFIOCallbacks::gmeLastOperation = 0; return 0` -- the decomp's file has it, the generator
// dropped it (a store to a static member). It is `ourGlobals.field_134`, which func_00360AE0 tail-calls as the save-file
// layer's allocator, reached by the login pages' account retrieval (SharedNetworkLoginUpdate). gmeLastOperation: 0x004E2E08.
// ---- M1b: the crash replay a player shares after a crash (CB3NetworkManager's replay header / body messages, types 0x12 /
// 0x13). The arrival callbacks copy into the buffers at D_0051B85C (the header, 96 bytes) and D_0051B860 (the stream) at
// an offset and a length that come from the packet, unchecked [C ReplayBodyMessageArrivedCallback 0x26E380, func_0026E400,
// CB3NetworkReplayBodyMessage::Retrieve 0x3753F0, CB3NetworkReplayHeaderMessage::Retrieve 0x3754C0]; the online stage
// then copies the header's stream length (+0x14) of bytes from the receive buffer to the replay stream (0x390990). Party
// Crash's logic stores the two buffer pointers (func_00393260: memory block 1's entries 1 and 2, 0x72000 bytes each in the
// online layout; seen at run time: theMemMgr +0x12C size, +0x130 address = D_0051B860's), and a peer controls the offset,
// the lengths and the header's length, so the rows check them: a chunk is at most kReplayChunk bytes at a multiple of
// kReplayChunk inside the header's length, and the header's length is at most kReplayShareMax, the replay stream's own
// capacity. Within those the rows do what retail does; a refused chunk is taken without a copy and leaves the player's
// position (a bogus offset cannot hold back the real chunks after it).
namespace {
constexpr std::int32_t kReplayChunk = 1000;          // func_0023B6E0: the sender's chunks
// the replay stream (CB3ReplaySystem +0x60, the CGtByteStream at 0x55EF48) is CGtByteStream::Create'd on memory block 8
// with that block's size [C CB3ReplaySystem::Construct 0x155210], 0x4000 at run time (its +0x10, 0x55EF58): no replay a
// peer can send is longer, and UpdateSyncReplay copies a received one into it. Below the receive buffer's 0x72000.
constexpr std::int32_t kReplayShareMax = 0x4000;
constexpr gaddr kReplayHeaderPtr = 0x0051B85Cu, kReplayStreamPtr = 0x0051B860u;
constexpr gaddr kGetPlayerById = 0x002366E0u;        // CGtNetworkPlayerManager::GetPlayerByID(int) const
}  // namespace
// void func_0026E400(msg, int, CGtNetworkPlayerManager*): the header arrived
void online_replay_header_arrived(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    const gaddr self = u32(a, 0);
    const gaddr pl = static_cast<gaddr>(b3host::call_guest<int>(kGetPlayerById, u32(a, 2), static_cast<std::int32_t>(ld(self + 4))));
    if (!pl) return;
    const gaddr hdr = ld(kReplayHeaderPtr);
    if (!hdr) return;
    if ((ld(self) & 1) == 1) {   // Retrieve: the 96-byte header out, the message taken
        for (std::uint32_t i = 0; i < 96; ++i) b3host::store<std::uint8_t>(hdr + i, b3host::load<std::uint8_t>(self + 0x10 + i));
        st(self, ld(self) & ~1u);
        const std::int32_t len = static_cast<std::int32_t>(ld(hdr + 0x14));
        if (len < 0 || len > kReplayShareMax) st(hdr + 0x14, len < 0 ? 0u : static_cast<std::uint32_t>(kReplayShareMax));
    }
    b3host::store<std::uint8_t>(pl + 0x4F8, 1);
}
// void ReplayBodyMessageArrivedCallback(msg, int, CGtNetworkPlayerManager*): a chunk arrived
void online_replay_body_arrived(const CallArgs& a, CallResult& r) {
    r = CallResult{};
    const gaddr self = u32(a, 0);
    const gaddr pl = static_cast<gaddr>(b3host::call_guest<int>(kGetPlayerById, u32(a, 2), static_cast<std::int32_t>(ld(self + 4))));
    const gaddr buf = ld(kReplayStreamPtr);
    if (!buf || !pl) return;
    const std::int32_t t = static_cast<std::int32_t>(ld(self + 0x14));
    if (t <= static_cast<std::int32_t>(ld(pl + 0x4FC))) return;
    const std::int32_t len = static_cast<std::int32_t>(ld(self + 0x10));
    const gaddr hdr = ld(kReplayHeaderPtr);
    const std::int32_t total = hdr ? std::min(static_cast<std::int32_t>(ld(hdr + 0x14)), kReplayShareMax) : 0;
    if ((ld(self) & 1) == 1) {   // Retrieve, when the chunk is one the sender could have sent
        if (t % kReplayChunk != 0 || len < 0 || len > kReplayChunk || t > total - len) {
            st(self, ld(self) & ~1u);   // taken, not copied
            return;
        }
        for (std::int32_t i = 0; i < len; ++i)
            b3host::store<std::uint8_t>(buf + static_cast<gaddr>(t + i), b3host::load<std::uint8_t>(self + 0x18 + static_cast<gaddr>(i)));
        st(self, ld(self) & ~1u);
    }
    st(pl + 0x4FC, static_cast<std::uint32_t>(t));
}

// online M4: CB3OnlineTurnBasedCrashLogic::StartReplay (retail 0x392740, Party Crash's logic, vtable slot 0x2C): `field_68 = 6`,
// then a tail jump to CB3OnlineStageLogic::StartReplay (0x3906A0, which returns 1): retail's v0 is that one's
// [C 0x392740: addiu v0, 6; j StartReplay__19CB3OnlineStageLogicFv; sw v0, 0x68(a0)]. The decomp's draft is void (its class
// is declared in a shared header), so natively CB3OnlineStage::StartReplay (0x1353C0) got 0 and never set D_00665E52:
// the stage restarted each attempt live instead of in its replay, and the round never ended. A row as retail.
constexpr gaddr kOnlineStageLogicStartReplay = 0x003906A0u;
void online_turn_based_start_replay(const CallArgs& a, CallResult& r) {
    st(u32(a, 0) + 0x68, 6);
    ret(r, b3host::call_guest<int>(kOnlineStageLogicStartReplay, u32(a, 0)));
}

// online quick win (2026-12-15): CB3OnlineStageLogic::UpdateWaitInitCountdownHost (retail 0x391820, the host's state
// on the race's intro page once the race is loaded). Retail [C asm 0x391820..0x391B10]: when every player says it has
// loaded (D_01E6549C == the active players; or after 10 s -- 45 with +0x5E, 60 when vt+0xA0 says so) it sets the start
// at the network clock (D_01E65458) + 5 s (10 when vt+0xB8(players) says so), tells each player (func_001A85C0 on its
// +0xBBC: a message type 11) and keeps it (D_01E654A4 / A8 / AC); every copy's intro (func_00391630) leads out when its
// clock reaches it. The 5 s was the PS2's margin for that message reaching every console: here it is
// max(1 s, 3 worst round trips + 0.5 s) of this host's links -- each link's worst of its last 8 samples, not the smoothed
// one -- (5 s while a round trip is not known yet); the 10 s case as retail. Only the host runs this: a joiner waits for
// the time it is told (any build). The rest as retail, row for row. The time goes as the game sends it: its own
// CB3NetworkPlayerStartCountdownMessage (type 11), Prepare'd guaranteed (its +2 set: the game's acknowledgement and
// resend), in the game's sealed datagrams -- not this link's channel: a joiner's handler (func_0026E460) settles competing
// starts and leaves a race whose start has passed, so the message is not duplicated around it. A joiner logs how early it
// came (online_start_watch); the checks' B3NATIVE_ONLINE_TEST_START_DROP_MS (strict) drops the host's game datagrams for
// that long once the start is set (the first send of the message lost: its resend must still come in time).
namespace {
constexpr gaddr kNetPlayers = 0x01E32AE0u, kNetPlayerCount = 0x01E32B08u, kStartHolder = 0x01E654A8u,
                kStartTime = 0x01E654A4u, kStartSet = 0x01E654ACu, kPlayersLoaded = 0x01E6549Cu, kNetClock = 0x01E65458u,
                kGameSeconds = 0x004F50A0u;
inline float ldf(gaddr p) { const std::uint32_t b = ld(p); float f; std::memcpy(&f, &b, 4); return f; }
inline void stf(gaddr p, float f) { std::uint32_t b; std::memcpy(&b, &f, 4); st(p, b); }
int net_active_players() {
    const int n = static_cast<std::int32_t>(ld(kNetPlayerCount));
    int c = 0;
    for (int i = 0; i < n; ++i) c += ld(kNetPlayers + 8 + 4u * static_cast<unsigned>(i)) != 0;
    return c;
}
}  // namespace
// the pre-race screen's data: each network player's race-ready flag as this copy has it [C RaceReadyMessageArrivedCallback
// 0x26EC50: the player (GetPlayerByID) +0x4F4 byte set once, the count D_01E6549C up]; by index (func_002366D0, as the
// host's start loop): bit j set when player j has loaded; *players the count. (Measured first: whether a joiner sees the
// others' flags or only the host does -- the log line below on each copy.)
std::uint32_t online_loaded_mask(int* players) {
    const int n = std::min(8, static_cast<std::int32_t>(ld(kNetPlayerCount)));
    std::uint32_t mask = 0;
    int c = 0;
    for (int j = 0; j < n; ++j) {
        const gaddr p = static_cast<gaddr>(b3host::call_guest<int>(0x002366D0u, kNetPlayers, j));
        if (!p) continue;
        ++c;
        if (b3host::load<std::uint8_t>(p + 0x4F4) != 0) mask |= 1u << j;
    }
    if (players) *players = c;
    return mask;
}
// ---- menus (§8 stage 5): the pre-race band's data (online_prerace.h; display only: no race decision reads it)
namespace {
// (review: display code makes no guest calls during the load or the race -- they charge the virtual clock. The
//  network player manager's getters are plain fields [C CGtNetworkPlayerManager: GetPlayer(i) its +0x8 + 4 i (the local
//  player's entry null), GetMyPlayerID +0x78; a player's id its +0x8 (func_0022FBB0)], read directly)
gaddr menus_player(int i) { return ld(kNetPlayers + 8u + 4u * static_cast<unsigned>(i)) & 0x01FFFFFFu; }
int menus_my_id() { return static_cast<std::int32_t>(ld(kNetPlayers + 0x78u)); }
int menus_player_id(gaddr p) { return static_cast<std::int32_t>(ld(p + 8u)); }
float g_menus_wait_limit = -1, g_menus_wait_from = 0;   // (the host's wait: its time-out and its start, game seconds)
float menus_wait_left() {
    if (g_menus_wait_limit < 0 || !g_host_in_wait) return -1;
    return std::max(0.0f, g_menus_wait_limit - (ldf(kGameSeconds) - g_menus_wait_from));
}
}  // namespace
bool online_prerace(OnlinePrerace* out) {
    const int n = std::min(8, static_cast<std::int32_t>(ld(kNetPlayerCount)));
    if (n <= 0 || !out) return false;
    out->players.clear();
    const bool joiner = b3native::online::joining();
    std::vector<b3native::online::LoadedEntry> list;
    int secs = -1;
    if (joiner) b3native::online::parse_loaded_list(online_ready_list(), &list, &secs);
    const int my_id = menus_my_id();
    bool me_seen = false;
    for (int j = 0; j < n; ++j) {
        const gaddr p = menus_player(j);
        if (!p) continue;
        OnlinePrerace::P e;
        for (gaddr k = 0; k < 16; ++k) { const char c = static_cast<char>(b3host::load<std::uint8_t>(p + 0x4B8 + k)); if (!c) break; e.name += c; }   // (the room's names too)
        const int id = menus_player_id(p);
        e.me = id == my_id;
        me_seen = me_seen || e.me;
        if (!joiner) e.loaded = e.me ? g_host_in_wait : b3host::load<std::uint8_t>(p + 0x4F4) != 0;
        else for (const auto& le : list) if (le.id == id) e.loaded = le.loaded;
        out->players.push_back(e);
    }
    if (!me_seen) {   // (this copy not among the network's players: its own entry first, its name the caller's)
        OnlinePrerace::P e;
        e.me = true;
        if (!joiner) e.loaded = g_host_in_wait;
        else for (const auto& le : list) if (le.id == my_id) e.loaded = le.loaded;
        out->players.insert(out->players.begin(), e);
    }
    out->timeout_left_s = joiner ? static_cast<float>(secs) : menus_wait_left();
    out->start_in_s = b3host::load<std::uint8_t>(kStartSet) != 0 ? std::max(0.0f, ldf(kStartTime) - ldf(kNetClock)) : -1.0f;
    return true;
}
// stage 6: the standings (menus 2026-12-17; the link read from the game, m3 / m5): the race's cars are the walk list
// (gWorld 0x522660 +0x12AD28, count +0x12AD1C); a remote car's network player at the car's +0x1A88 (the player's +0x6DC the
// car again -- found by a scan of both copies' cars, each its own player); this copy's car has none (it is 0x0064D3B0).
// Each car's CB3Score at +0x10C0: place s16 +0, finished +8, the race clock (its finish time once finished) +0xC, metres
// driven +0x10, laps done +0x14. A remote car's name is its player's (+0x4B8); the finishers list (the network manager
// +0x323E0, 0x50 each, count +0x32660: name +4, finish time +0x1C) checks it -- a finisher whose time is another name's
// is logged (guessed: never expected)
// the race's start reached (direct reads: the start set and its time not ahead of the network clock) -- the band's end,
// RESULTS' arming; cheap enough for every VBlank
bool online_start_reached() { return b3host::load<std::uint8_t>(kStartSet) != 0 && ldf(kStartTime) <= ldf(kNetClock); }
bool online_standings(OnlineStandings* out) {
    if (!out) return false;
    constexpr gaddr kWorld = 0x00522660u;
    const int n = std::min(8, static_cast<std::int32_t>(ld(kWorld + 0x12AD1Cu)));
    if (n <= 0) return false;
    out->players.clear();
    out->laps = 0;
    out->guessed = false;
    std::vector<gaddr> players;   // (the network players' objects, the local one left out: GetPlayer null)
    const int np = std::min(8, static_cast<std::int32_t>(ld(kNetPlayerCount)));
    for (int i = 0; i < np; ++i)
        if (const gaddr p = menus_player(i)) players.push_back(p);
    std::vector<std::pair<std::string, float>> fin;   // (the finishers list: a remote finisher's name and time -- the check)
    const int f = std::min(8, static_cast<std::int32_t>(ld(kNetPlayers + 0x32660u)));
    for (int i = 0; i < f; ++i) {
        const gaddr e = kNetPlayers + 0x323E0u + 0x50u * static_cast<gaddr>(i);
        std::string nm;
        for (gaddr k = 0; k < 16; ++k) { const char c = static_cast<char>(b3host::load<std::uint8_t>(e + 4 + k)); if (!c) break; nm += c; }
        fin.emplace_back(nm, ldf(e + 0x1C));
    }
    float lap_m = 0;
    for (int i = 0; i < n; ++i) {
        const gaddr car = ld(kWorld + 0x12AD28u + 4u * static_cast<unsigned>(i)) & 0x01FFFFFFu;
        if (!car) continue;
        const gaddr who = ld(car + 0x1A88u) & 0x01FFFFFFu;
        bool remote = false;
        for (gaddr p : players) remote = remote || (who != 0 && who == p);
        OnlineStandings::P e;
        e.car = car;
        e.me = car == 0x0064D3B0u;   // (this copy's own car: the car array's first -- review: never 'not matched')
        e.left = !e.me && !remote;   // (a remote car whose player is gone from the network list: left mid-race)
        e.host = e.me ? !b3native::online::joining() : (remote && who == menus_player(0));   // (the host: the network's player 0)
        if (remote)
            for (gaddr k = 0; k < 16; ++k) { const char c = static_cast<char>(b3host::load<std::uint8_t>(who + 0x4B8 + k)); if (!c) break; e.name += c; }
        if (remote && !e.name.empty() && online_player_left(e.name)) e.left = true;   // (gone from the link: the game keeps them listed for minutes)
        const gaddr sc = car + 0x10C0u;
        e.place = static_cast<std::int16_t>(b3host::load<std::uint16_t>(sc));
        e.finished = ld(sc + 8) != 0;
        const float dist = ldf(sc + 0x10);
        const int done = static_cast<std::int32_t>(ld(sc + 0x14));
        if (e.finished) {
            e.time_s = ldf(sc + 0xC);
            if (done > 0 && dist > 0) { out->laps = done; lap_m = dist / static_cast<float>(done); }
            for (const auto& [nm, t] : fin)   // (the check: the finisher with this car's own time is its player)
                if (!e.me && t == e.time_s && nm != e.name) {
                    out->guessed = true;
                    static int said = 0;
                    if (said++ < 4) std::printf("[online-host] standings: a car finished at %.2f -- the finishers list has %s at that time, its player %s\n",
                                                static_cast<double>(t), nm.c_str(), e.name.c_str());
                }
        }
        e.lap = std::max(1, done + 1);   // (a car not over the start line yet: laps done -1 -- lap 1, nothing into it)
        e.into_m = done < 0 ? 0.0f : dist;
        out->players.push_back(e);
    }
    for (OnlineStandings::P& e : out->players)   // (the distance into its lap, once a finisher gives the lap's length; not known before)
        if (!e.finished) e.into_m = lap_m <= 0 ? -1.0f : e.into_m > 0 ? std::max(0.0f, e.into_m - lap_m * static_cast<float>(e.lap - 1)) : 0.0f;
    return true;
}
// ---- menus end
void online_start_watch() {   // (once a VBlank: the start's flag 0 -> 1, here or from the host's message)
    {   // (the players' race-ready flags: logged when they change)
        static std::uint32_t mask_was = 0;
        static int n_was = 0;
        int n = 0;
        const std::uint32_t mask = online_loaded_mask(&n);
        if (mask != mask_was || n != n_was) {
            std::printf("[online-host] the players' race-ready flags here: %d of %d (mask %02X; the game's count %d; %s)\n", __builtin_popcount(mask), n, mask,
                        static_cast<std::int32_t>(ld(kPlayersLoaded)), b3native::online::joining() ? "a joiner" : "the host");
            std::fflush(stdout);
            mask_was = mask;
            n_was = n;
        }
    }
    {   // the pre-race data on every copy: the host's list (each player's id and loaded) sent to the joiners when it changes
        // ('L' n, then id(4) loaded(1) each; the host's own entry loaded once its wait state runs)
        static std::string sent;
        if (!b3native::online::joining()) {
            const int n = std::min(8, static_cast<std::int32_t>(ld(kNetPlayerCount)));
            std::string l(2, '\0');
            l[0] = 'L';
            int count = 0;
            const auto add = [&](std::int32_t id, bool loaded) {
                for (int k = 0; k < 4; ++k) l += static_cast<char>(static_cast<std::uint32_t>(id) >> (24 - 8 * k));
                l += static_cast<char>(loaded ? 1 : 0);
                ++count;
            };
            if (n > 0) {
                add(b3host::call_guest<int>(0x00236790u, kNetPlayers), g_host_in_wait);   // (the host itself: GetMyPlayerID)
                for (int j = 0; j < n; ++j) {
                    const gaddr p = static_cast<gaddr>(b3host::call_guest<int>(0x002366D0u, kNetPlayers, j));
                    if (p) add(b3host::call_guest<int>(0x0022FBB0u, p), b3host::load<std::uint8_t>(p + 0x4F4) != 0);   // (its id, RaceReady's flag)
                }
            } else {
                g_host_in_wait = false;   // (no race's players: the next race's wait to come)
            }
            l[1] = static_cast<char>(count);
            if (count > 0) b3native::online::append_secs_left(l, menus_wait_left());   // [menus hook] the band's time-out (online_prerace.h)
            if (count > 0 && l != sent) {
                const int told = online_send_ready_list(l);
                static std::string logged;   // [menus hook] (logged when an entry changes -- the tail's seconds change every second: review)
                const std::string entries = l.substr(0, 2 + 5 * static_cast<std::size_t>(count));
                if (entries != logged) {
                    logged = entries;
                    std::printf("[online-host] the players' loaded list (%d players) told to %d joiner(s): %s\n", count, told, online_ready_text(l).c_str());
                }
                std::fflush(stdout);
            }
            sent = count > 0 ? l : std::string();
        }
    }
    static bool was = false;
    const bool now_set = b3host::load<std::uint8_t>(kStartSet) != 0;
    if (now_set && !was) {
        const float start = ldf(kStartTime), clock = ldf(kNetClock);
        std::printf("[online-host] the race's start came: early by %.2f s (start %.2f, network clock %.2f; %s)\n", static_cast<double>(start - clock),
                    static_cast<double>(start), static_cast<double>(clock), b3native::online::joining() ? "the host's message" : "set here");
        std::fflush(stdout);
    }
    was = now_set;
}
float online_start_margin_s(unsigned* worst_ms) {
    bool known = false;
    const unsigned worst = online_players_worst_rtt(&known);   // (the game's players only: review)
    if (worst_ms) *worst_ms = known ? worst : 0;
    if (!known) return 5.0f;
    return std::min(5.0f, std::max(1.0f, 3.0f * static_cast<float>(worst) / 1000.0f + 0.5f));
}
void online_wait_init_countdown_host(const CallArgs& a, CallResult& r) {
    const gaddr self = u32(a, 0);
    g_host_in_wait = true;
    b3host::call_guest<void>(0x00270880u, kNetPlayers, 1);
    b3host::call_guest<void>(0x0026FAA0u, kNetPlayers, 1);
    const int n = static_cast<std::int32_t>(ld(kNetPlayerCount));
    const int id = b3host::call_guest<int>(0x00236790u, kNetPlayers);   // GetMyPlayerID
    if (b3host::load<std::uint8_t>(kStartSet) != 0) {
        stf(self + 0x58, ldf(kStartTime));
        if (b3host::call_guest<int>(0x0026CA50u, kNetPlayers, id, static_cast<std::int32_t>(ld(kStartHolder))) != 0) { ret(r, 1); return; }
    } else {
        st(self + 0x58, 0xBF800000u);   // -1.0f
    }
    const auto vfn = [&](unsigned slot) { return ld((ld(self) & 0x01FFFFFFu) + slot); };
    float limit;
    if (b3host::load<std::uint8_t>(self + 0x5E) != 0) limit = 45.0f;
    else limit = b3host::call_guest<int>(vfn(0xA0), self) != 0 ? 60.0f : 10.0f;
    g_menus_wait_limit = limit;   // [menus hook] (the band's time-out: online_prerace)
    g_menus_wait_from = ldf(self + 0x54);
    if (static_cast<std::int32_t>(ld(kPlayersLoaded)) != net_active_players() && ldf(kGameSeconds) - ldf(self + 0x54) <= limit) {
        ret(r, 0);
        return;
    }
    const int players = net_active_players();
    // (review: the measured margin only when everyone has loaded; a start on the 10 / 45 / 60 s time-out, with a
    //  player still loading, keeps the game's 5 s)
    const bool all_loaded = static_cast<std::int32_t>(ld(kPlayersLoaded)) == players;
    const bool long_lead = b3host::call_guest<int>(vfn(0xB8), self, players) != 0;
    unsigned worst = 0;
    const float lead = long_lead ? 10.0f : all_loaded ? online_start_margin_s(&worst) : 5.0f;
    const float now = ldf(kNetClock);
    stf(self + 0x58, lead + now);
    {
        b3host::GuestStackFrame arr(8 * 4);
        for (unsigned i = 0; i < 8; ++i) st(arr.addr() + 4 * i, 0xFFFFFFFFu);
        for (int j = 0; j < n; ++j) {
            const gaddr p = static_cast<gaddr>(b3host::call_guest<int>(0x002366D0u, kNetPlayers, j));
            if (p) b3host::call_guest<int>(0x001A85C0u, p + 0xBBC, id, arr.addr(), ldf(self + 0x58));
        }
    }
    st(kStartHolder, static_cast<std::uint32_t>(id));
    stf(kStartTime, ldf(self + 0x58));
    b3host::store<std::uint8_t>(kStartSet, 1);
    static const long drop_ms = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_START_DROP_MS"); return e ? std::strtol(e, nullptr, 10) : 0L; }();
    if (drop_ms > 0) {
        g_start_drop_until = wall_ms() + static_cast<std::uint64_t>(drop_ms);
        std::printf("[online-host] TEST: the game's datagrams dropped for %ld ms from the start's setting (its first send lost)\n", drop_ms);
    }
    std::printf("[online-host] the race's start: %.2f s from now (network clock %.2f; %d players; worst round trip %u ms; the "
                "game's %s)\n", static_cast<double>(lead), static_cast<double>(now), players, worst,
                long_lead ? "10 s, kept" : all_loaded ? "5 s" : "5 s, kept: a player still loading at the time-out");
    std::fflush(stdout);
    ret(r, 1);
}

void sfio_clear_last_operation(const CallArgs&, CallResult& r) {
    st(0x004E2E08u, 0);
    ret(r, 0);
}

// func_00335FD0 (CGtLobbyPS2DirtySock's page-fetch poll, called once a frame while a `htps` transfer runs): the decomp has it
// (hand-written, _unclassified) but the generator does not make it, so it is a row following that C. self +0x638 the transfer,
// +0x63C bytes read, +0x640 the page's length (`info 'body'`), +0x644 the buffer (CGtMalloc), +0x648 the polls left (a short).
// Returns the length when the page is complete, 0 while it goes on, < 0 on a time-out, an error or an HTML error page.
void netcfg_http_poll(const CallArgs& a, CallResult& r) {
    const gaddr self = u32(a, 0);
    const std::int16_t t = static_cast<std::int16_t>(b3host::load<std::uint16_t>(self + 0x648) - 1);
    b3host::store<std::uint16_t>(self + 0x648, static_cast<std::uint16_t>(t));
    if (t <= 0) { ret(r, -1); return; }
    b3host::call_guest<void>(0x004038A0u, ld(self + 0x638));
    if (static_cast<std::int32_t>(ld(self + 0x640)) <= 0) {
        st(self + 0x640, static_cast<std::uint32_t>(b3host::call_guest<int>(0x00403950u, ld(self + 0x638), 0x626F6479u)));   // 'body'
        if (static_cast<std::int32_t>(ld(self + 0x640)) <= 0) { ret(r, 0); return; }
    }
    if (ld(self + 0x644) == 0)
        st(self + 0x644, static_cast<std::uint32_t>(b3host::call_guest<int>(0x003BB210u, 0x004E2DA4u, ld(self + 0x640) + 1)));
    const std::int32_t got = b3host::call_guest<int>(0x004039E0u, ld(self + 0x638), ld(self + 0x644) + ld(self + 0x63C), 1,
                                                     static_cast<std::int32_t>(ld(self + 0x640) - ld(self + 0x63C)));
    if (got < 0) { ret(r, got); return; }
    st(self + 0x63C, ld(self + 0x63C) + static_cast<std::uint32_t>(got));
    if (static_cast<std::int32_t>(ld(self + 0x63C) + 1) < static_cast<std::int32_t>(ld(self + 0x640))) { ret(r, 0); return; }
    auto starts = [&](const char* s) {
        for (unsigned i = 0; s[i]; ++i) {
            const char c = static_cast<char>(b3host::load<std::uint8_t>(ld(self + 0x644) + i));
            if ((c | 0x20) != (s[i] | 0x20)) return false;
        }
        return true;
    };
    if (starts("<!DOCTYPE") || starts("<html>")) { ret(r, -1); return; }   // an HTML error page [G: func_00127520 compared as a case-blind prefix]
    b3host::store<std::uint8_t>(ld(self + 0x644) + ld(self + 0x63C), 0);
    ret(r, static_cast<std::int32_t>(ld(self + 0x63C)));
}

// func_00398470 (CB3OnlineOpenLobbyPage::Prepare, retail 0x398470): the decomp has it (hand-written), the generator refuses it
// (its externs name D_01E3D390_ for CGtBuddies, no address), so it is a row following the asm step by step: the page base,
// eleven menu strings, the heading (the persona's name), background, prompts, chat display and its callback, the keyboard
// component, the table, and the presence text ("in the lobby") sent to the buddies. D_01E3CD44 is CGtLobbyPS2DirtySock
// (virtual +0xD4 gives the persona's name, +0xCC sets the chat callback), D_01E3D390 CGtBuddiesPS2DirtySock.
void netcfg_open_lobby_prepare(const CallArgs& a, CallResult& r) {
    using b3host::call_guest;
    const gaddr self = u32(a, 0), lobby = 0x01E3CD44u;
    auto vcall = [&](std::uint32_t off, auto... args) { return call_guest<int>(ld(ld(lobby) + off), lobby, args...); };
    call_guest<int>(0x00318530u, self, 0);   // Prepare__15CB3MenuPageBaseFb
    for (unsigned i = 0; i < 9; ++i) st(self + 0x430 + 4 * i, static_cast<std::uint32_t>(call_guest<int>(0x003B88E0u, 0x01E90438u, 0x20)));   // AllocUTF16String
    st(self + 0x454, static_cast<std::uint32_t>(call_guest<int>(0x003B88E0u, 0x01E90438u, 0x20)));
    st(self + 0x458, static_cast<std::uint32_t>(call_guest<int>(0x003B88E0u, 0x01E90438u, 0x20)));
    call_guest<int>(0x00213BE0u, static_cast<std::uint32_t>(vcall(0xD4)), ld(self + 0x458), 0x20);   // ConvertUTF8toUTF16Fast(the persona's name)
    call_guest<int>(0x00319A90u, 0x01E89518u, ld(self + 0x458), 0xE);   // CB3HeadingComponent::Prepare
    call_guest<int>(0x0031D930u, 0x01E88A80u, 0);                       // CB3BackgroundComponent::Prepare
    call_guest<int>(0x0031ECD0u, 0x01E89800u, 0x145, 3);
    call_guest<int>(0x0038AD80u, 0x01E894FCu);                          // CB3PromptBarComponent::Prepare
    call_guest<int>(0x00332570u, 0x01E8CBE0u, 1);                       // CB3ChatDisplayComponent::Prepare
    vcall(0xCC, 0x00396A40u, self);                                     // the chat callback: ChatMessageCallback
    call_guest<int>(0x003517F0u, 0x01E899C0u);
    call_guest<int>(0x0034D8D0u, 0x01E899C0u);                          // RegisterKeyboardCallbacks
    call_guest<int>(0x00396E50u, self);
    call_guest<int>(0x00396900u, self);                                 // SetupTable
    b3host::GuestLocalArray<char, 0xCC> b110;
    b3host::GuestLocalArray<char, 100> bA0, b30;
    b3host::GuestLocal<std::uint32_t> presence;
    *presence = static_cast<std::uint32_t>(vcall(0xD4));
    call_guest<int>(0x00310180u, b110.addr(), static_cast<std::uint32_t>(call_guest<int>(0x00271A00u, 0x0051BA44u, 0xC06)), presence.addr());
    call_guest<int>(0x00213CB0u, b110.addr(), bA0.addr(), 100);         // ConvertUTF16toUTF8Fast
    call_guest<int>(0x00213CB0u, static_cast<std::uint32_t>(call_guest<int>(0x00271A00u, 0x0051BA44u, 0xC08)), b30.addr(), 100);
    call_guest<int>(0x0035F0A0u, 0x01E3D390u, bA0.addr(), b30.addr(), ld(0x004D1B70u + 4 * ld(0x004E2918u)));   // SetPresenceDetail
    call_guest<int>(0x003606E0u, 0x01E3D390u, 1, 0);                    // SetPresence(EGtBuddyPresence 1, false)
    ret(r, 1);
}

// func_00338BE0 (retail 0x338BE0, the second entry of func_00338BD0.cpp: the generator drops it): `strcpy(src, self->field_578);
// return 2` -- the lobby object's text at +0x578 copied into the caller's buffer (the decomp names the buffer `src`; strcpy's
// first argument is the destination), the status 2.
void netcfg_lobby_copy_text(const CallArgs& a, CallResult& r) {
    const gaddr self = u32(a, 0), dst = u32(a, 1);
    std::uint32_t i = 0;
    for (;; ++i) {
        const std::uint8_t c = b3host::load<std::uint8_t>(self + 0x578 + i);
        b3host::store<std::uint8_t>(dst + i, c);
        if (!c) break;
    }
    ret(r, 2);
}

// func_00339AB0 (retail 0x339AB0, the second entry of func_00339AA0.cpp): leaving or deleting the game the lobby object holds.
// A `gdel` (IDENT-less: NAME and a flag) when vfunc_AC says this player hosts it, else a `glea`; both with GameLeaveCallback.
// +0x134 the game record (its name at +4), +0x104 the LobbyApi, +0x110..+0x114 the request's status bytes.
void netcfg_lobby_leave_game(const CallArgs& a, CallResult& r) {
    using b3host::call_guest;
    const gaddr self = u32(a, 0);
    if (ld(self + 0x104) == 0) {   // (its lobby closed already -- the teardown 0x33BE00 cleared the handle: left, nothing to ask)
        static bool said = false;
        if (!said) { said = true; std::fprintf(stderr, "[online-host] %llu the game's lobby client: its game left with its lobby closed (not asked)\n", static_cast<unsigned long long>(vblank_count())); }
        r = CallResult{};
        return;
    }
    auto vcall = [&](std::uint32_t off) { return call_guest<int>(ld(ld(self) + off), self); };
    const gaddr buf = ld(0x004E2DACu);
    vcall(0x14);
    b3host::store<std::uint8_t>(buf, 0);
    call_guest<int>(0x0040FD88u, buf, 1024, 0x004C5850u, ld(self + 0x134) + 4);   // TagFieldSetString(NAME, the game's name)
    if (vcall(0xAC) != 0) {
        call_guest<int>(0x0040FD88u, buf, 1024, 0x004C5910u, 0x004C5918u);
        call_guest<int>(0x00406430u, ld(self + 0x104), 0x6764656Cu, buf, 0x00339BC0u, self);   // 'gdel'
    } else {
        call_guest<int>(0x0040FD88u, buf, 1024, 0x004C5A28u, 0x004C5918u);
        call_guest<int>(0x00406430u, ld(self + 0x104), 0x676C6561u, buf, 0x00339BC0u, self);   // 'glea'
    }
    b3host::store<std::uint8_t>(self + 0x110, 1);
    b3host::store<std::uint8_t>(self + 0x111, 0);
    b3host::store<std::uint8_t>(self + 0x112, 0);
    b3host::store<std::uint8_t>(self + 0x120, 0);
    st(self + 0x114, 0);
    vcall(0x14);
    r = CallResult{};
}

// The same decomp slip in three more one-shot callbacks of CGtLobbyPS2DirtySock (they run when LobbyApiDisconnect cancels the
// requests a lobby had in flight): 0x33A2E0 (the `sele` request's), 0x33AC60 (a numbered reply's), JoinGameCallback 0x339E70.
// In each the event's code word (+0xC) is the request's own result 0 or the error reason; non-zero is converted with
// ConvertDirtySockError (0x336F10) and recorded in the lobby object (a2: +0x112 1, +0x110 0, +0x114 the result).
namespace {
void lobby_record_error(gaddr self, std::uint32_t code) {
    const std::int32_t e = b3host::call_guest<int>(0x00336F10u, code);
    b3host::store<std::uint8_t>(self + 0x112, 1);
    b3host::store<std::uint8_t>(self + 0x110, 0);
    st(self + 0x114, static_cast<std::uint32_t>(e));
}
}  // namespace
void netcfg_lobby_cb_sele(const CallArgs& a, CallResult& r) {   // func_0033A2E0(n0, ev, self)
    r = CallResult{};
    const gaddr ev = u32(a, 1), self = u32(a, 2);
    if (ld(ev + 0xC) == 0) {
        b3host::call_guest<void>(0x00406430u, ld(self + 0x104), 0x73656C65u, 0x004C5A40u, 0x00339F00u, self);   // LobbyApiRequestCB(.., 'sele', .., DefaultCallback, self)
        b3host::store<std::uint8_t>(self + 0x11F, 1);
    } else {
        lobby_record_error(self, ld(ev + 0xC));
        b3host::store<std::uint8_t>(self + 0x11F, 0);
    }
}
void netcfg_lobby_cb_number(const CallArgs& a, CallResult& r) {   // func_0033AC60(n0, ev, self)
    r = CallResult{};
    const gaddr ev = u32(a, 1), self = u32(a, 2);
    if (ld(ev + 0xC) == 0) {
        const std::uint32_t tag = b3host::call_guest<unsigned>(0x0040F280u, ld(ev + 0x10), 0x004C59A8u);
        st(self + 0x260, b3host::call_guest<unsigned>(0x00410D20u, tag, 0xFFFFFFFFu));
        b3host::store<std::uint8_t>(self + 0x111, 1);
    } else {
        lobby_record_error(self, ld(ev + 0xC));
    }
}
void netcfg_lobby_cb_join(const CallArgs& a, CallResult& r) {   // JoinGameCallback(this, ev, self, arg)
    r = CallResult{};
    const gaddr ev = u32(a, 1), self = u32(a, 2);
    if (ld(ev + 0xC) == 0) {
        b3host::store<std::uint8_t>(self + 0x11C, 1);
        b3host::store<std::uint8_t>(self + 0x121, 0);
        st(self + 0x128, 0);
        const std::uint32_t tag = b3host::call_guest<unsigned>(0x0040F280u, ld(ev + 0x10), 0x004C5850u);
        b3host::call_guest<void>(0x00411170u, tag, self + 0x444, 32u, 0x004C5968u);   // TagFieldGetString
    } else {
        lobby_record_error(self, ld(ev + 0xC));
    }
}

// remotecar (step 4): the game's datagrams since the last call, received (out false) or sent: their count and bytes
void online_udp_take(bool out, std::uint64_t* count, std::uint64_t* bytes) {
    *count = g_udp_count[out ? 1 : 0];
    *bytes = g_udp_bytes[out ? 1 : 0];
    g_udp_count[out ? 1 : 0] = g_udp_bytes[out ? 1 : 0] = 0;
}
}  // namespace b3native::platform
