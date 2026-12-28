// The overlay link (src/native/online_link.cpp): UDP over the loopback, the endpoint text, the virtual addresses.
#include "online_link.h"
#include "race_clock.h"
#include "test.h"

#include <algorithm>
#include <chrono>
#include <thread>

using namespace b3native::online;

namespace {
bool wait_recv(UdpSock& s, std::uint32_t* ip, std::uint16_t* port, std::string* d) {
    for (int i = 0; i < 200; ++i) {
        if (s.recv(ip, port, d)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}
}  // namespace

TEST(udp_loopback) {
    UdpSock a, b;
    CHECK(a.open(0) && b.open(0) && a.port() != 0 && b.port() != 0 && a.port() != b.port());
    std::uint32_t ip = 0; std::uint16_t port = 0; std::string d;
    CHECK(!a.recv(&ip, &port, &d));   // nothing waits, and recv does not block
    CHECK(a.send(0x7F000001u, b.port(), std::string("hello\0x", 7)));
    CHECK(wait_recv(b, &ip, &port, &d) && d == std::string("hello\0x", 7) && ip == 0x7F000001u && port == a.port());
    CHECK(b.send(ip, port, "back") && wait_recv(a, &ip, &port, &d) && d == "back" && port == b.port());
    UdpSock c;
    CHECK(!c.send(0x7F000001u, 1, "x"));   // not open
}

// (2026-12-23) a port held by another socket on the same address: a second open on it fails, on every system (a host's
// link then moves on to another block). (Windows lets a bind on one address open over a holder on all of them; the
// traffic to that address then comes to the more specific one: not tested here)
TEST(udp_port_held) {
    UdpSock a, b, c, d;
    CHECK(a.open(0) && a.port() != 0);   // (the loopback)
    CHECK(!b.open(a.port()));
    CHECK(c.open_at(0, 0) && c.port() != 0);   // (every address)
    CHECK(!d.open_at(c.port(), 0));
}

namespace {
template <class S> bool wait_recv6(S& s, Addr* from, std::string* d) {
    for (int i = 0; i < 200; ++i) {
        if (s.recv(from, d)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}
}  // namespace

// IPv6 step (b): an IPv6-only socket over ::1, the family rule, and the link's pair on one port (both read, both waited on)
TEST(udp_v6_and_the_pair) {
    UdpSock a6, b6;
    const Addr loop6 = [] { Addr a; parse_addr("::1", 0, &a); return a; }();
    if (!a6.open6(0, loop6)) { t::skip("no IPv6 loopback here"); return; }
    CHECK(a6.is_v6() && b6.open6(0, loop6) && a6.port() != b6.port());
    Addr from;
    std::string d;
    CHECK(!a6.recv(&from, &d));
    Addr to = loop6;
    to.port = b6.port();
    CHECK(a6.send(to, "six") && wait_recv6(b6, &from, &d) && d == "six" && from.same_host(loop6) && from.port == a6.port());
    CHECK(!a6.send(Addr::v4(0x7F000001u, b6.port()), "x"));   // (an IPv4 address: not this socket's)
    a6.close();
    CHECK(!a6.is_open() && !a6.is_v6());

    // the pair: IPv4 on 127.0.0.1 and IPv6 on ::1, the same port number
    LinkSocks p, q;
    CHECK(p.open(0, 0x7F000001u, true, loop6) && p.has_v6() && p.v6().port() == p.port());
    CHECK(p.v6_addr() == with_port(loop6, p.port()));   // (finding 10, the review's check: the address it is bound to)
    // (IPv6 step f2: rebound -- the same port, the new address; none: IPv4 only, the IPv4 socket untouched)
    const std::uint16_t port_before = p.port();
    CHECK(p.rebind_v6(loop6) && p.has_v6() && p.v6_addr() == with_port(loop6, port_before) && p.v6().port() == port_before);
    CHECK(!p.rebind_v6(Addr()) && !p.has_v6() && p.v6_addr().unspecified() && p.port() == port_before);
    CHECK(p.rebind_v6(loop6) && p.has_v6());
    CHECK(q.open(0, 0x7F000001u, false) && !q.has_v6());   // (not wanted: IPv4 only, as before)
    CHECK(!q.send(to, "x"));                               // (no IPv6 socket: refused, not said)
    CHECK(!p.wait(0));
    CHECK(q.send(Addr::v4(0x7F000001u, p.port()), "four"));
    CHECK(p.wait(1000) && wait_recv6(p, &from, &d) && d == "four" && from == Addr::v4(0x7F000001u, q.port()));
    UdpSock r6;
    CHECK(r6.open6(0, loop6));
    Addr p6 = loop6;
    p6.port = p.port();
    CHECK(r6.send(p6, "over six") && p.wait(1000) && wait_recv6(p, &from, &d) && d == "over six" && !from.is_v4() && from.port == r6.port());
    CHECK(p.send(from, "back") && wait_recv6(r6, &from, &d) && d == "back" && from.port == p.port());
    // both waiting: each read in turn, nothing lost
    CHECK(q.send(Addr::v4(0x7F000001u, p.port()), "a") && r6.send(p6, "b") && q.send(Addr::v4(0x7F000001u, p.port()), "c"));
    std::string got;
    for (int i = 0; i < 3 && wait_recv6(p, &from, &d); ++i) got += d;
    std::sort(got.begin(), got.end());
    CHECK(got == "abc");
    // a port the IPv6 side can't take: the link still opens, IPv4 only
    UdpSock hold6;
    CHECK(hold6.open6(0, loop6));
    LinkSocks s;
    CHECK(s.open(hold6.port(), 0x7F000001u, true, loop6) && !s.has_v6() && s.port() == hold6.port());
}

// IPv6 step (d): this computer's IPv6 address to offer -- a public one or none (this machine may have none); the checks'
// override (the loopback, or off) and where the IPv6 sockets bind
// test 6: NEARBY asks each network's own broadcast address as well as 255.255.255.255
TEST(lan_broadcast_addresses) {
    using b3native::online::directed_broadcast;
    using b3native::online::private_v4;
    CHECK(directed_broadcast(0xC0A8010Au, 24) == 0xC0A801FFu);   // 192.168.1.10/24 -> 192.168.1.255
    CHECK(directed_broadcast(0x0A000105u, 8) == 0x0AFFFFFFu);    // 10.0.1.5/8 -> 10.255.255.255
    CHECK(directed_broadcast(0xAC10050Au, 20) == 0xAC100FFFu);   // 172.16.5.10/20 -> 172.16.15.255
    CHECK(directed_broadcast(0xC0A80181u, 25) == 0xC0A801FFu);   // 192.168.1.129/25 -> 192.168.1.255
    CHECK(directed_broadcast(0xC0A80101u, 32) == 0xC0A80101u);
    CHECK(private_v4(0xC0A80001u) && private_v4(0x0A000001u) && private_v4(0xAC1F0001u));
    // item 8c: this player's LAN address only to a host on a private address or at this network's own outside address
    using b3native::online::Addr;
    using b3native::online::share_lan_with;
    const Addr outside = Addr::v4(0x51020304u, 47100), mine = Addr::v4(0x51020304u, 50000), elsewhere = Addr::v4(0x08080808u, 47100);
    CHECK(share_lan_with(Addr::v4(0xC0A8010Au, 47100), {}) && share_lan_with(Addr::v4(0x7F000001u, 47100), {}));
    CHECK(share_lan_with(outside, {mine}) && !share_lan_with(elsewhere, {mine}) && !share_lan_with(outside, {}));
    CHECK(!share_lan_with(Addr(), {mine}));
    CHECK(!private_v4(0xAC200001u) && !private_v4(0x08080808u) && !private_v4(0x7F000001u));
    for (std::uint32_t b : b3native::online::lan_broadcasts()) CHECK(private_v4(b));   // (this computer's: private ones only)
}

TEST(local_v6_address) {
    unsetenv("B3NATIVE_ONLINE_BIND6");
    const Addr mine = local_v6();
    CHECK(mine.unspecified() || candidate_reach(mine) == Reach::kAnyone);
    CHECK(bind_v6() == local_v6());   // (finding 10: bound to the address offered)
    setenv("B3NATIVE_ONLINE_BIND6", "[::1]", 1);
    CHECK(addr_kind(local_v6()) == AddrKind::kLoopback && want_v6() && addr_kind(bind_v6()) == AddrKind::kLoopback);
    setenv("B3NATIVE_ONLINE_BIND6", "off", 1);
    CHECK(local_v6().unspecified() && !want_v6());
    setenv("B3NATIVE_ONLINE_BIND6", "1.2.3.4", 1);   // (not an IPv6 address: none)
    CHECK(local_v6().unspecified());
    unsetenv("B3NATIVE_ONLINE_BIND6");
}

// finding 10: the system's IPv6 list (Linux's /proc/net/if_inet6 lines) and the pick from it -- the temporary address
// before the stable (MAC-derived) one, never a deprecated or tentative one, nothing link-local / loopback / ULA / Teredo
TEST(local_v6_list_and_pick) {
    const std::string text =
        "fe8000000000000002155dfffe20988a 02 40 20 80     eth0\n"
        "2a020752000100020211223344556677 02 40 00 80     eth0\n"      // stable (EUI-64: the MAC's ff:fe)
        "2a0207520001000298c17e2a51d31b0c 02 40 00 81     eth0\n"      // temporary
        "2a02075200010002aaaaaaaaaaaaaaaa 02 40 00 a1     eth0\n"      // temporary, deprecated
        "2a02075200010002bbbbbbbbbbbbbbbb 02 40 00 c1     eth0\n"      // temporary, tentative
        "fd000000000000000000000000000007 02 40 00 80     eth0\n"      // ULA
        "20010000413600000000000000000001 03 40 00 80     teredo\n"
        "00000000000000000000000000000001 01 80 10 80       lo\n"
        "junk line\n";
    const auto list = parse_if_inet6(text);
    CHECK(list.size() == 8);
    Addr pick, want;
    CHECK(parse_addr("2a02:752:1:2:98c1:7e2a:51d3:1b0c", 0, &want));
    CHECK(pick_v6_candidate(list, &pick) && pick == want);
    // without the temporary ones: the stable one; with only link-local / ULA / Teredo / loopback: none
    std::vector<LocalV6> stable;
    for (const auto& l : list) if (!l.temporary) stable.push_back(l);
    CHECK(pick_v6_candidate(stable, &pick) && pick.b[15] == 0x77);
    std::vector<LocalV6> none;
    for (const auto& l : list) if (addr_kind(l.addr) != AddrKind::kPublic) none.push_back(l);
    CHECK(!pick_v6_candidate(none, &pick));
    // the review's check: the route's choice first, then a temporary address in its /64 -- another network's (a VPN's
    // 2001:db9::/64... here 2a05:...) is never taken, though it is temporary too
    std::vector<LocalV6> two = list;
    LocalV6 vpn;
    CHECK(parse_addr("2a05:1111:2222:3333:4444:5555:6666:7777", 0, &vpn.addr));
    vpn.temporary = true;
    two.insert(two.begin(), vpn);
    Addr route;
    CHECK(parse_addr("2a02:752:1:2:211:22ff:fe33:4455", 0, &route));   // (the route's: the stable one, on this network)
    CHECK(pick_v6_for_route(route, two) == want);                      // (its /64's temporary one)
    Addr vpn_route = vpn.addr;
    CHECK(pick_v6_for_route(vpn_route, list) == vpn_route);            // (no list entry in its /64: the route's own)
    std::vector<LocalV6> untold = list;                                 // (none marked temporary: the route's own)
    for (auto& l : untold) l.temporary = false;
    CHECK(pick_v6_for_route(route, untold) == route);
    Addr teredo;
    CHECK(parse_addr("2001:0:4136::1", 0, &teredo));
    CHECK(pick_v6_for_route(teredo, two).unspecified());               // (the route through a tunnel: none)
}

// IPv6 step f2: the temporary address rotates -- a fake system list: the bound one fine (kept), deprecated
// with a newer one picked (moved there), deprecated with nothing newer (kept: it still works), gone (moved, or kGone with
// nothing to take its place), none bound and one offered now (moved); a system that lists none: the pick changing
// IPv6 step f2 (the live check: a host found at its IPv6 address was dialled at 127.0.0.1): the join's host read in
// either family, its port (the lobby's default when none); 127.0.0.1 when it does not read
TEST(join_addr_either_family) {
    Addr six;
    CHECK(parse_addr("[2a02:752::5]:49300", 0, &six));
    setenv("B3NATIVE_ONLINE_JOIN", "[2a02:752::5]:49300", 1);
    CHECK(joining() && join_addr() == six && join_port() == 49300 && join_ip() == 0 && lobby_port() == 49300);
    setenv("B3NATIVE_ONLINE_JOIN", "10.1.2.3:47300", 1);
    CHECK(join_addr() == Addr::v4(0x0A010203u, 47300) && join_ip() == 0x0A010203u && join_port() == 47300);
    setenv("B3NATIVE_ONLINE_JOIN", "[2a02:752::5]", 1);
    CHECK(join_addr() == with_port(six, kDefaultLobbyPort));
    setenv("B3NATIVE_ONLINE_JOIN", "not an address", 1);
    CHECK(join_addr() == Addr::v4(0x7F000001u, kDefaultLobbyPort));
    unsetenv("B3NATIVE_ONLINE_JOIN");
    CHECK(!joining());
}

TEST(bound_v6_follows_the_rotation) {
    auto a = [](const char* t) { Addr x; CHECK(parse_addr(t, 0, &x)); return x; };
    const Addr t1 = a("2a02:752:1:2:aaaa:bbbb:cccc:1"), t2 = a("2a02:752:1:2:aaaa:bbbb:cccc:2"), stable = a("2a02:752:1:2:211:22ff:fe33:4455");
    std::vector<LocalV6> list(2);
    list[0].addr = t1; list[0].temporary = true;
    list[1].addr = stable;
    Addr to;
    CHECK(check_bound_v6(with_port(t1, 47100), list, t1, &to) == V6Bound::kKeep);
    list[0].deprecated = true;                        // (t1 deprecated, t2 made)
    LocalV6 n; n.addr = t2; n.temporary = true;
    list.push_back(n);
    CHECK(pick_v6_candidate(list, &to) && to == t2);   // (what local_v6 would pick now)
    to = Addr();
    CHECK(check_bound_v6(with_port(t1, 47100), list, t2, &to) == V6Bound::kMove && to == t2);
    CHECK(check_bound_v6(t1, list, t1, &to) == V6Bound::kKeep);                  // (deprecated, nothing newer: kept)
    std::vector<LocalV6> gone(list.begin() + 1, list.end());                    // (t1 removed)
    CHECK(check_bound_v6(t1, gone, t2, &to) == V6Bound::kMove && to == t2);
    CHECK(check_bound_v6(t1, gone, Addr(), &to) == V6Bound::kGone);
    CHECK(check_bound_v6(Addr(), list, t2, &to) == V6Bound::kMove && to == t2);  // (none bound: one offered now)
    CHECK(check_bound_v6(Addr(), list, Addr(), &to) == V6Bound::kKeep);
    CHECK(check_bound_v6(t1, {}, t2, &to) == V6Bound::kMove && check_bound_v6(t1, {}, t1, &to) == V6Bound::kKeep);   // (macOS)
}

TEST(endpoints_and_addresses) {
    std::uint32_t ip; std::uint16_t port;
    CHECK(parse_endpoint("127.0.0.1:47100", 1, &ip, &port) && ip == 0x7F000001u && port == 47100);
    CHECK(parse_endpoint("10.1.2.3", 9, &ip, &port) && ip == 0x0A010203u && port == 9);
    CHECK(!parse_endpoint("host:1", 1, &ip, &port) && !parse_endpoint("1.2.3:4", 1, &ip, &port) && !parse_endpoint("1.2.3.256", 1, &ip, &port) && !parse_endpoint("1.2.3.4:0", 1, &ip, &port));
    CHECK(virtual_address(0) == 0xC0A8000Au && virtual_address(1) == 0xC0A8000Bu);
    CHECK(virtual_index(0xC0A8000Bu) == 1 && virtual_index(0xC0A80009u) == -1 && virtual_index(0x0A420001u) == -1 && virtual_index(0xC0A8000Fu) == 5 && virtual_index(0xC0A80010u) == 6 &&
          virtual_index(0xC0A8000Au + kMaxPlayerIndex) == static_cast<int>(kMaxPlayerIndex) && virtual_index(0xC0A8000Bu + kMaxPlayerIndex) == -1);
}

TEST(roles_from_the_environment) {
    unsetenv("B3NATIVE_ONLINE_JOIN"); unsetenv("B3NATIVE_ONLINE_PORT"); unsetenv("B3NATIVE_ONLINE_INDEX");
    CHECK(!joining() && player_index() == 0 && lobby_port() == kDefaultLobbyPort && game_port(0) == kDefaultLobbyPort + 1);
    setenv("B3NATIVE_ONLINE_JOIN", "127.0.0.1:47200", 1);
    CHECK(joining() && player_index() == 1 && lobby_port() == 47200 && join_port() == 47200 && join_ip() == 0x7F000001u && game_port(1) == 47202);
    setenv("B3NATIVE_ONLINE_INDEX", "3", 1);
    CHECK(player_index() == 3);
    unsetenv("B3NATIVE_ONLINE_JOIN"); unsetenv("B3NATIVE_ONLINE_INDEX");
    setenv("B3NATIVE_ONLINE_PORT", "47300", 1);
    CHECK(!joining() && lobby_port() == 47300);
    // a joiner bound elsewhere (a check's own ports): it still dials the host's port, not its own
    setenv("B3NATIVE_ONLINE_PORT", "49100", 1);
    setenv("B3NATIVE_ONLINE_JOIN", "127.0.0.1:49300", 1);
    CHECK(lobby_port() == 49100 && join_port() == 49300 && join_ip() == 0x7F000001u);
    CHECK(peer_port(0) == 49301 && game_port(1) == 49102);   // (the host's game socket by its port; this copy's own by its)
    unsetenv("B3NATIVE_ONLINE_JOIN");
    unsetenv("B3NATIVE_ONLINE_PORT");
}

// netstep7: the bind address kept to the network's -- the first, the same (nothing), a change, no network (kept)
TEST(bind_change_follows_the_network) {
    std::string n;
    CHECK(bind_change(nullptr, 0xC0A80105u, &n) == 1 && n == "192.168.1.5");
    CHECK(bind_change("", 0xC0A80105u, &n) == 1);
    CHECK(bind_change("192.168.1.5", 0xC0A80105u, &n) == 0);
    CHECK(bind_change("192.168.1.5", 0xAC140A02u, &n) == 2 && n == "172.20.10.2");   // (home Wi-Fi -> a phone's hotspot)
    CHECK(bind_change("172.20.10.2", 0, &n) == 0);   // (no network for now: kept)
}

// online M4: the simulated network (loss, duplication, delay with jitter; seeded)
TEST(netsim_parse) {
    NetSim::Config c;
    CHECK(NetSim::parse("loss=5,dup=1,delay=60,jitter=20,seed=7", &c) && c.loss_pct == 5 && c.dup_pct == 1 && c.delay_ms == 60 && c.jitter_ms == 20 && c.seed == 7 && c.on());
    CHECK(NetSim::parse("", &c) && !c.on());
    CHECK(NetSim::parse("delay=30", &c) && c.delay_ms == 30 && c.loss_pct == 0 && c.on());
    // the checks' named profiles (netcode plan §12, §14: "far" ~200 ms +- 30 a round trip, 1 % loss)
    CHECK(NetSim::parse("far", &c) && c.delay_ms == 100 && c.jitter_ms == 15 && c.loss_pct == 1);
    CHECK(NetSim::parse("far150,seed=9", &c) && c.delay_ms == 75 && c.jitter_ms == 15 && c.loss_pct == 1 && c.seed == 9);
    CHECK(NetSim::parse("badwifi", &c) && c.delay_ms == 40 && c.jitter_ms == 75 && c.loss_pct == 2);
    CHECK(NetSim::parse("far300", &c) && c.delay_ms == 150 && c.jitter_ms == 20 && c.loss_pct == 1);
    CHECK(NetSim::parse("hotspot", &c) && c.delay_ms == 30 && c.jitter_ms == 10 && c.loss_pct == 0);
    CHECK(NetSim::parse("clean", &c) && !c.on() && !NetSim::parse("farther", &c));
    CHECK(!NetSim::parse("loss=101", &c) && !NetSim::parse("loss=-1", &c) && !NetSim::parse("speed=3", &c) && !NetSim::parse("loss", &c) && !NetSim::parse("delay=5x", &c));
}

// clocksync (race_clock.h): a joiner's base from the host's race frame in 'C'. The host set its base at its counter Bh;
// the joiner's counter runs K ahead of the host's (any K: the counters are each copy's own); a message sent at host race
// frame t arrives after D frames (D >= d, the estimate), at joiner counter Bh + t + K + D. The joiner's base lined up with
// the host's is Bh + K (its race frame then equals the host's at the same moment)
TEST(race_clock_base) {
    using b3native::online::RaceClockSync;
    const std::uint16_t Bh = 40000, K = 12345;
    const std::uint16_t want = static_cast<std::uint16_t>(Bh + K);
    const int d = 9;   // (far300: ~150 ms one way)
    auto arrive = [&](std::uint16_t t, int D) { return static_cast<std::uint16_t>(Bh + t + K + D); };
    RaceClockSync s;
    CHECK(!s.have());
    s.heard(1, 0, arrive(0, 11), d);    // the first: 2 frames late (jitter)
    CHECK(s.have() && s.race() == 1 && RaceClockSync::diff(s.base(), want) == 2);
    const std::uint64_t v1 = s.version();
    s.heard(1, 10, arrive(10, 9), d);   // the second: on time -- better, taken
    CHECK(s.base() == want && s.version() != v1 && s.heard() == 2);
    const std::uint64_t v2 = s.version();
    s.heard(1, 20, arrive(20, 9 + 15), d);   // the third: 15 frames late (a queue, a resend's worth): not taken
    CHECK(s.base() == want && s.version() == v2 && s.heard() == 3);
    // only a late one heard (the others lost): its lateness past d is the error (OnlineRace's bound is the sanity check)
    RaceClockSync late;
    late.heard(1, 20, arrive(20, 9 + 15), d);
    CHECK(RaceClockSync::diff(late.base(), want) == 15);
    // a sent frame's own lateness is in the arithmetic: a message sent later (t 20) and on time gives the exact base
    RaceClockSync lost;
    lost.heard(1, 20, arrive(20, 9), d);
    CHECK(lost.base() == want);
    // a new race replaces the last one's candidates
    s.heard(2, 0, static_cast<std::uint16_t>(arrive(0, 9) + 5000), d);
    CHECK(s.race() == 2 && s.heard() == 1 && RaceClockSync::diff(s.base(), want) == 5000);
    // review: the same id from another session (another host, or one restarted: each counts its races from 1)
    // heard long after the last is a new race, not a candidate against the old base
    RaceClockSync again;
    again.heard(1, 0, 1000, d, 5000);
    const std::uint16_t first = again.base();
    again.heard(1, 0, 30000, d, 5000 + 6000);   // (100 s later, the same id 1: another session's race)
    CHECK(again.base() == static_cast<std::uint16_t>(30000 - d) && again.base() != first && again.heard() == 1);
    again.heard(1, 10, static_cast<std::uint16_t>(30000 + 10 + 2), d, 5000 + 6010);   // (that race's next 'C', within 20 frames: a candidate)
    CHECK(again.heard() == 2);
    // the counters wrap (16 bits)
    RaceClockSync w;
    w.heard(3, 100, static_cast<std::uint16_t>(65530 + 100 + 9), d);
    CHECK(w.base() == 65530 && RaceClockSync::diff(static_cast<std::uint16_t>(w.base() + 10), w.base()) == 10);
}

// extrapcap: the stall (a hiccup): datagrams in a stall window held to its end, then all due at once, in order
TEST(netsim_stall) {
    NetSim::Config c;
    CHECK(NetSim::parse("stall", &c) && c.stall_ms == 3000 && c.delay_ms == 30 && c.stall_every_ms == 30000 && c.stall_after_ms == 60000 && c.on());
    CHECK(NetSim::parse("stall=500,stall_every=2000,stall_after=1000", &c) && c.stall_ms == 500 && c.stall_every_ms == 2000 && c.stall_after_ms == 1000);
    CHECK(!NetSim::parse("stall_every=10", &c) && !NetSim::parse("stall=70000", &c));
    NetSim s(c);
    s.arrive(1, "a", 0);      // the first: t0 = 0, before stall_after
    s.arrive(1, "b", 1100);   // in the window [1000, 1500): held to 1500
    s.arrive(1, "c", 1400);   // held to 1500
    s.arrive(1, "d", 1600);   // after it: at once
    int from = -1; std::string d;
    CHECK(s.take(0, &from, &d) && d == "a");
    CHECK(!s.take(1499, &from, &d));
    CHECK(s.take(1500, &from, &d) && d == "b" && s.take(1500, &from, &d) && d == "c" && !s.take(1599, &from, &d));
    CHECK(s.take(1600, &from, &d) && d == "d");
    CHECK(s.counts().stalled == 2);
}

TEST(netsim_delay_order_and_passthrough) {
    NetSim off;   // no settings: every datagram at once, in order
    off.arrive(1, "a", 100); off.arrive(1, "b", 100);
    int from = -1; std::string d;
    CHECK(off.take(100, &from, &d) && d == "a" && from == 1 && off.take(100, &from, &d) && d == "b" && !off.take(1000, &from, &d));
    NetSim::Config c; c.delay_ms = 50;
    NetSim s(c);
    s.arrive(0, "x", 1000); s.arrive(0, "y", 1010);
    CHECK(!s.take(1049, &from, &d) && s.take(1050, &from, &d) && d == "x" && !s.take(1059, &from, &d) && s.take(1060, &from, &d) && d == "y");
    CHECK(s.counts().arrived == 2 && s.counts().delivered == 2 && s.queued() == 0);
}

TEST(netsim_loss_dup_jitter_statistics_and_seed) {
    NetSim::Config c; c.loss_pct = 20; c.dup_pct = 10; c.delay_ms = 40; c.jitter_ms = 30; c.seed = 42;
    NetSim a(c), b(c);
    std::vector<std::string> got_a, got_b;
    bool reordered = false, in_range = true;
    std::uint64_t last_due_seq = 0;
    for (int i = 0; i < 2000; ++i) {
        const std::string d = std::to_string(i);
        a.arrive(0, d, static_cast<std::uint64_t>(i) * 5); b.arrive(0, d, static_cast<std::uint64_t>(i) * 5);
        int from; std::string t;
        while (a.take(static_cast<std::uint64_t>(i) * 5, &from, &t)) {
            const std::uint64_t seq = std::stoull(t);
            if (seq < last_due_seq) reordered = true;
            last_due_seq = seq;
            const std::uint64_t now = static_cast<std::uint64_t>(i) * 5, sent = seq * 5;
            if (now < sent + 10 || now > sent + 70 + 5) in_range = false;   // 40 +- 30 ms, taken at the next 5 ms step
            got_a.push_back(t);
        }
        while (b.take(static_cast<std::uint64_t>(i) * 5, &from, &t)) got_b.push_back(t);
    }
    const auto& n = a.counts();
    CHECK(n.arrived == 2000 && n.dropped > 300 && n.dropped < 500 && n.doubled > 100 && n.doubled < 220);   // ~400, ~160
    CHECK(reordered && in_range && got_a == got_b);   // jitter reorders; the same seed, the same fates
    NetSim::Config c2 = c; c2.seed = 43;
    NetSim other(c2);
    for (int i = 0; i < 200; ++i) other.arrive(0, std::to_string(i), 0);
    CHECK(other.counts().dropped != a.counts().dropped || other.counts().doubled != 0);
}

// M5 prep: the lobby link's reliable, ordered delivery
namespace {
std::string one(const std::vector<std::string>& v) { return v.size() == 1 ? v[0] : std::string(); }
std::string raw_packet(std::uint32_t seq, const std::string& payload) {   // 'R' seq ack(0) sack(0) frag(0) payload
    std::string p(1, 'R');
    for (int i = 3; i >= 0; --i) p += static_cast<char>(seq >> (8 * i));
    p += std::string(8, '\0');
    return p + std::string(1, '\0') + payload;
}
// two channels over two NetSims for `ms`: a sends `payloads` (spread over the first half), b answers; what b got
struct Pair {
    ReliableChannel a, b;
    NetSim ab, ba;
    std::vector<std::string> got_b, got_a;
    std::size_t biggest = 0;
    Pair(NetSim::Config c1, NetSim::Config c2) : ab(c1), ba(c2) {}
    void step(std::uint64_t t) {
        std::string reply, d;
        int from;
        for (const auto& p : a.tick(t)) put_ab(p, t);
        for (const auto& p : b.tick(t)) ba.arrive(0, p, t);
        while (ab.take(t, &from, &d)) { for (auto& x : b.receive(d, t, &reply)) got_b.push_back(x); if (!reply.empty()) ba.arrive(0, reply, t); }
        while (ba.take(t, &from, &d)) { for (auto& x : a.receive(d, t, &reply)) got_a.push_back(x); if (!reply.empty()) put_ab(reply, t); }
    }
    void put_ab(const std::string& p, std::uint64_t t) { biggest = std::max(biggest, p.size()); ab.arrive(0, p, t); }
    void send_a(const std::string& x, std::uint64_t t) { for (const auto& p : a.send(x, t)) put_ab(p, t); }
};
}  // namespace

TEST(reliable_in_order_duplicates_and_window) {
    ReliableChannel a, b;
    const std::string p0 = one(a.send("zero", 0)), p1 = one(a.send("one", 0)), p2 = one(a.send("two", 0));
    CHECK(p0.size() == 13 + 1 + 4 && p0[0] == 'R');
    std::string reply;
    CHECK(b.receive(p1, 0, &reply).empty() && reply.size() == 9 && reply[0] == 'A');   // held: "zero" is missing
    CHECK(static_cast<unsigned char>(reply[8]) == 1);                                    // (sack: seq 1 held)
    auto got = b.receive(p0, 0, &reply);
    CHECK(got.size() == 2 && got[0] == "zero" && got[1] == "one");
    CHECK(b.receive(p0, 0, &reply).empty() && b.counts().duplicates == 1);              // again: dropped, acknowledged
    CHECK(a.unacked() == 3);
    CHECK(a.receive(reply, 0, nullptr).empty() && a.unacked() == 1);                      // the ack takes "zero" and "one"
    got = b.receive(p2, 0, &reply);
    CHECK(got.size() == 1 && got[0] == "two");
    a.receive(reply, 0, nullptr);
    CHECK(a.unacked() == 0 && a.tick(100000).empty());
    // a packet far ahead of the window is dropped (its resend comes once the gap fills)
    ReliableChannel d;
    CHECK(d.receive(raw_packet(ReliableChannel::kWindow + 1, "x"), 0, &reply).empty() && d.counts().dropped == 1);
    CHECK(d.receive("Rxx", 0, &reply).empty() && d.receive("", 0, &reply).empty() && d.receive("A1234", 0, &reply).empty());   // short / junk
}

// channel (2026-12-14): the sender's window -- a burst waits in the channel, not on the wire: at most kBurst leave per
// millisecond (a game tick), never more in flight than the window, never more than kWindow past the oldest unacknowledged
TEST(channel_window_and_pacing) {
    ReliableChannel a, b;
    std::vector<std::string> wire;
    for (int i = 0; i < 200; ++i) for (auto& p : a.send("p" + std::to_string(i), 0)) wire.push_back(p);
    CHECK(wire.size() == ReliableChannel::kBurst && a.unacked() == 200);
    CHECK(a.tick(0).empty());   // (the same millisecond: paced)
    for (auto& p : a.tick(1)) wire.push_back(p);
    CHECK(wire.size() == ReliableChannel::kFirstCwnd && a.tick(2).empty());   // the window full: nothing more until acks
    std::vector<std::string> got;
    std::string reply;
    std::uint64_t t = 1;
    while (!wire.empty() && t < 10000) {   // a clean link 20 ms each way, one tick each 5 ms
        std::vector<std::string> next;
        for (auto& p : wire) { for (auto& x : b.receive(p, t, &reply)) got.push_back(x); a.receive(reply, t + 20, nullptr); }
        t += 25;
        for (auto& p : a.tick(t)) next.push_back(p);
        CHECK(next.size() <= ReliableChannel::kBurst && a.cwnd() <= ReliableChannel::kWindow);
        wire = next;
    }
    CHECK(got.size() == 200 && got[199] == "p199" && a.unacked() == 0 && a.counts().resent == 0 && a.cwnd() > ReliableChannel::kFirstCwnd);
}

// channel: RFC 6298's RTO from the measured round trip; a selective ack (sack) keeps the later packets from being resent,
// and a loss with 3 packets acknowledged after it is resent at once (fast retransmit), not after the RTO
TEST(channel_rto_sack_fast_retransmit) {
    ReliableChannel a, b;
    std::string reply;
    for (std::uint64_t t = 0; t < 2000; t += 100) {   // a steady 80 ms round trip
        for (auto& p : a.send("x", t)) b.receive(p, t, &reply);
        a.receive(reply, t + 80, nullptr);
    }
    CHECK(a.rtt_ms() == 80 && a.rtt_min_ms() == 80 && a.rto_ms() >= ReliableChannel::kMinRto && a.rto_ms() < 140);
    std::vector<std::string> pk;
    for (int i = 0; i < 6; ++i) pk.push_back(one(a.send("y" + std::to_string(i), 3000)));
    std::vector<std::string> got;
    for (int i = 1; i < 6; ++i) { for (auto& x : b.receive(pk[i], 3000, &reply)) got.push_back(x); a.receive(reply, 3010, nullptr); }   // y0 lost
    CHECK(got.empty() && a.counts().sacked == 5 && a.unacked() == 6);
    const auto due = a.tick(3010);   // (the RTO would be at ~3100)
    CHECK(due.size() == 1 && a.counts().fast_resent == 1 && a.counts().losses == 1);
    got = b.receive(due[0], 3020, &reply);
    CHECK(got.size() == 6 && got[0] == "y0" && got[5] == "y5");
    a.receive(reply, 3030, nullptr);
    CHECK(a.unacked() == 0 && a.counts().resent == 1);   // only the lost one went again
    // a time-out with no later acks: resent at the RTO, which doubles for the next try
    const std::string lone = one(a.send("z", 4000));
    CHECK(!lone.empty() && a.tick(4000 + a.rto_ms() - 1).empty() && a.tick(4000 + a.rto_ms()).size() == 1);
}

// longdist: a round trip over kFirstRto (280 ms, a long distance on a slow path): the first packets go again at the time-out,
// the RTO backs off for new ones (RFC 6298 5.5), so the round trip is sampled and the resends stop
TEST(channel_round_trip_over_the_first_rto) {
    NetSim::Config c; c.delay_ms = 140; c.seed = 3;
    NetSim::Config c2 = c; c2.seed = 4;
    Pair pr(c, c2);
    std::size_t n = 0;
    for (std::uint64_t t = 0; t < 20000; t += 5) {
        if (t % 100 == 0 && t < 19000) { pr.send_a("p" + std::to_string(n), t); ++n; }
        pr.step(t);
    }
    CHECK(pr.got_b.size() == n && pr.a.unacked() == 0 && !pr.a.lost());
    CHECK(pr.a.rtt_ms() >= 270 && pr.a.rtt_ms() <= 300 && pr.a.rtt_min_ms() >= 270);
    CHECK(pr.a.rto_ms() > 280);
    CHECK(pr.a.counts().resent < 20);   // (the first few only: ~200 sent)
}

// finding 8 (review: the first resend backed off x4, and the timer once a tick): a lone packet with no ack goes again at
// 250, 750, 1750 ms (its timer doubling: 250, 500, 1000), not 250, 1250; packets timing out on following ticks back the
// channel's timer off once, not once each
TEST(channel_backoff_once_per_round_trip) {
    ReliableChannel a;
    a.send("x", 0);
    std::vector<std::uint64_t> at;
    for (std::uint64_t t = 1; t < 2000; ++t) if (!a.tick(t).empty()) at.push_back(t);
    CHECK(at.size() >= 3 && at[0] == 250 && at[1] == 750 && at[2] == 1750);
    ReliableChannel b;
    for (int k = 0; k < 10; ++k) b.send("p" + std::to_string(k), std::uint64_t(k));   // (one a ms: they time out on 10 ticks)
    for (std::uint64_t t = 1; t < 300; ++t) b.tick(t);
    CHECK(b.rto_ms() == 2 * ReliableChannel::kFirstRto);   // (once: 500, not 2^10 capped)
}

// finding 5: one payload's segments gathered up to kMaxPayload; a bigger one is dropped whole (counted), the next delivered
TEST(channel_payload_cap) {
    NetSim::Config c;
    Pair pr(c, c);
    const std::string big(ReliableChannel::kMaxPayload + 5000, 'b');
    pr.send_a(big, 0);
    pr.send_a("after", 0);
    for (std::uint64_t t = 0; t < 20000 && pr.got_b.size() < 1; t += 5) pr.step(t);
    CHECK(pr.got_b.size() == 1 && pr.got_b[0] == "after" && pr.b.counts().too_big == 1);
    const std::string fits(ReliableChannel::kMaxPayload, 'f');   // (exactly the cap: delivered)
    pr.send_a(fits, 20000);
    for (std::uint64_t t = 20000; t < 40000 && pr.got_b.size() < 2; t += 5) pr.step(t);
    CHECK(pr.got_b.size() == 2 && pr.got_b[1] == fits);
}

// channel: payloads over kSegment bytes go as segments (no datagram over the path's usual MTU) and come out whole and in
// order between small ones, over a lossy, reordering link
TEST(channel_segments_large_payloads) {
    NetSim::Config c; c.loss_pct = 5; c.delay_ms = 30; c.jitter_ms = 20; c.seed = 7;
    NetSim::Config c2 = c; c2.seed = 8;
    Pair pr(c, c2);
    std::vector<std::string> sent;
    for (int i = 0; i < 40; ++i) {
        std::string big(static_cast<std::size_t>(500 + i * 397), static_cast<char>('a' + i % 26));
        big[0] = static_cast<char>(i);
        sent.push_back(i % 3 == 0 ? std::string("small") + std::to_string(i) : big);
    }
    for (std::uint64_t t = 0; t < 60000; t += 5) {
        if (t % 250 == 0 && t / 250 < sent.size()) pr.send_a(sent[t / 250], t);
        pr.step(t);
    }
    CHECK(pr.got_b == sent && pr.a.unacked() == 0 && !pr.a.lost());
    CHECK(pr.a.counts().segments > 40 && pr.biggest <= 13 + 1 + ReliableChannel::kSegment);
}

// the three link profiles of the online checks (clean; a phone's hotspot 30 +- 10 ms; bad Wi-Fi 40 +- 75 ms, 2% loss),
// with this test's harsher one (20% loss, 10% doubled): every payload once, in order, both ways
TEST(reliable_over_a_bad_network) {
    struct Prof { unsigned loss, dup, delay, jitter; };
    for (const Prof& pf : {Prof{0, 0, 0, 0}, Prof{0, 0, 30, 10}, Prof{2, 0, 40, 75}, Prof{20, 10, 30, 25}}) {
        for (std::uint64_t seed : {1ull, 2ull, 3ull}) {
            NetSim::Config bad; bad.loss_pct = pf.loss; bad.dup_pct = pf.dup; bad.delay_ms = pf.delay; bad.jitter_ms = pf.jitter; bad.seed = seed;
            NetSim::Config bad2 = bad; bad2.seed = seed + 100;
            Pair pr(bad, bad2);
            std::vector<std::string> sent_a, sent_b;
            for (std::uint64_t t = 0; t < 120000; t += 5) {
                if (t < 50000 && t % 100 == 0) {   // 500 payloads each way
                    sent_a.push_back("a" + std::to_string(t)); pr.send_a(sent_a.back(), t);
                    sent_b.push_back("b" + std::to_string(t)); for (auto& p : pr.b.send(sent_b.back(), t)) pr.ba.arrive(0, p, t);
                }
                pr.step(t);
            }
            CHECK(pr.got_b == sent_a && pr.got_a == sent_b);   // every payload once, in order, both ways
            CHECK(pr.a.unacked() == 0 && pr.b.unacked() == 0 && !pr.a.lost() && !pr.b.lost());
            if (pf.loss >= 20) CHECK(pr.a.counts().resent > 0 && pr.b.counts().duplicates > 0);
            if (pf.loss == 0) CHECK(pr.a.counts().resent == 0 && pr.b.counts().resent == 0);   // (no needless resends: the RTO follows the jitter)
            if (pf.loss == 2) CHECK(pr.a.counts().resent < 40 && pr.b.counts().resent < 40);
        }
    }
}

// channel: lost by time -- kLostMs (10 s) with nothing from the other end while a packet waits (it was ~34 s of tries); a peer that
// answers is never lost, however long
TEST(reliable_counts_a_silent_peer_as_lost) {
    ReliableChannel a;
    a.send("hello", 0);
    std::uint64_t t = 0;
    unsigned resends = 0;
    for (; t < 60000 && !a.lost(); t += 10) resends += static_cast<unsigned>(a.tick(t).size());
    CHECK(a.lost() && resends >= ReliableChannel::kMinTriesLost - 1 && t >= ReliableChannel::kLostMs && t < ReliableChannel::kLostMs + 3000);
    // keepalives every 2 s, answered after a pause just under kLostMs (a long load at the other end): not lost
    ReliableChannel c, d;
    std::string reply;
    bool lost = false;
    std::vector<std::string> waiting;
    for (t = 0; t < 120000; t += 10) {
        if (t % 2000 == 0) for (auto& p : c.send("K", t)) waiting.push_back(p);
        for (auto& p : c.tick(t)) waiting.push_back(p);
        const bool paused = (t / 1000) % 30 >= 21;   // (21..29 s of each 30, 9 s: the other end does not answer)
        if (!paused) {
            for (auto& p : waiting) { d.receive(p, t, &reply); c.receive(reply, t, nullptr); }
            waiting.clear();
        }
        lost |= c.lost();
    }
    CHECK(!lost);
}

// SipHash-2-4 (the invite code's check; the link's packets until netstack: link_key.h, tests/test_online_auth.cpp)
TEST(link_authentication) {
    // the SipHash paper's test vector: key 00..0f, message 00..0e -> 0xa129ca6149be45e5
    std::string m;
    for (int i = 0; i < 15; ++i) m += static_cast<char>(i);
    CHECK(siphash24(0x0706050403020100ULL, 0x0f0e0d0c0b0a0908ULL, m) == 0xa129ca6149be45e5ULL);
    CHECK(siphash24(0x0706050403020100ULL, 0x0f0e0d0c0b0a0908ULL, "") == 0x726fdb47dd0e0e31ULL);
}

TEST(bind_and_peer_addresses) {
    unsetenv("B3NATIVE_ONLINE_BIND"); unsetenv("B3NATIVE_ONLINE_JOIN");
    CHECK(bind_ip() == 0x7F000001u && peer_ip(0) == 0x7F000001u && peer_ip(3) == 0x7F000001u);   // the loopback runs
    setenv("B3NATIVE_ONLINE_BIND", "172.31.134.253", 1);
    setenv("B3NATIVE_ONLINE_JOIN", "172.31.128.1:47100", 1);
    CHECK(bind_ip() == 0xAC1F86FDu && peer_ip(0) == 0xAC1F8001u && peer_ip(1) == 0xAC1F86FDu);
    set_peer_ip(1, 0x0A000005u);
    CHECK(peer_ip(1) == 0x0A000005u && peer_ip(2) == 0xAC1F86FDu);
    set_peer_ip(1, 0); set_peer_ip(9, 1);
    setenv("B3NATIVE_ONLINE_BIND", "not an address", 1);
    CHECK(bind_ip() == 0x7F000001u);
    unsetenv("B3NATIVE_ONLINE_BIND"); unsetenv("B3NATIVE_ONLINE_JOIN");
    UdpSock s;
    CHECK(s.open_at(0, 0x7F000001u) && s.port() != 0);
}

// the test 6: a copy that joined (the host gave it index 1), then hosts in the same run, is player 0 again
TEST(a_host_after_a_join_is_player_0) {
    setenv("B3NATIVE_ONLINE_JOIN", "10.1.2.3:47100", 1);
    set_player_index(1);
    CHECK(joining() && player_index() == 1);
    unsetenv("B3NATIVE_ONLINE_JOIN");   // (left the join, hosting now)
    CHECK(!joining() && player_index() == 0);
    setenv("B3NATIVE_ONLINE_JOIN", "10.1.2.3:47100", 1);
    set_player_index(3);   // (joining again: the new host's index)
    CHECK(player_index() == 3);
    reset_player_index();  // (the review's check: left ONLINE -- the platform resets it there and when a host's link opens)
    CHECK(player_index() == 1);   // (still joining, nothing given yet: a joiner's default)
    unsetenv("B3NATIVE_ONLINE_JOIN");
    CHECK(player_index() == 0);
}

// the test 6: a send to an address on this computer's own network failing "No route to host" (macOS's Local
// Network permission) is noted once for the log and the UI; one to an internet address, or another error, is not
TEST(lan_unreachable_noted) {
#ifndef _WIN32
    CHECK(!lan_sends_blocked());
    note_lan_unreachable(0x08080808u, EHOSTUNREACH);   // (an internet address: not this)
    note_lan_unreachable(0xC0A80105u, ECONNREFUSED);   // (another error: not this)
    CHECK(!lan_sends_blocked());
    note_lan_unreachable(0xC0A80105u, EHOSTUNREACH);   // 192.168.1.5
    CHECK(lan_sends_blocked());
#endif
}

TEST_MAIN("overlay link (src/native/online_link)")
