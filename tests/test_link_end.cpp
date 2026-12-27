// online M8 (src/native/link_end): one end of the link, in-process on the loopback: a host and joiners. The handshake,
// the indices the host gives (asked, taken, kept for a player who comes back), the table of players, payloads both ways,
// a pinned host refused, a joiner's lobby sessions in the host's lobby (RemoteSessions)
#include "link_end.h"
#include "online_code.h"
#include "test.h"

#include <atomic>
#include <memory>

#include <chrono>
#include <thread>

using namespace b3native::online;

namespace {
struct Copy {
    PlayerKey key;
    LinkEnd link;
    std::string name;
    std::map<unsigned, std::pair<std::uint32_t, std::uint16_t>> table;
    std::map<unsigned, Key32> keys;   // (the table's player keys)
    std::map<unsigned, std::pair<std::uint32_t, std::uint16_t>> lan;   // (netstep7: the table's LAN candidates)
    std::map<unsigned, Addr> v6;    // (IPv6 step d: the table's IPv6 candidates; index 0 the host's own)
    std::thread::id table_thread;   // (netthread: where the table callback ran last)
    std::vector<std::string> said;  // (session10: the link's log lines)
    unsigned confirmed = 0;
    std::string notice;
    std::uint64_t mods = 0;         // (its online mod set)
    std::string mod_names;
    std::string refused;            // (a joiner: the host's mod names when refused; "-" before)
    std::string sim;                // (the link's sim: "cone" a router that drops a stranger's first datagram)
    HelloClock* clock = nullptr;    // (the hellos' time kept beside the key)
    bool test_newer = false;        // (a host: every hello answered as a newer version would -- checks)
    std::string version_told;       // (a joiner: "auth|release" when its host runs another version; "" none)
};
void open_host(Copy& h, unsigned first = 1, unsigned last = 5, unsigned datagrams_per_s = 0, unsigned keyed_per_s = 0,
               std::uint16_t port = 0) {   // (port: given -- the same host again on its own port, its key kept)
    if (!port) { make_key(&h.key); new_code_salt(&h.key); }
    LinkEnd::Config c;
    if (port) c.port = port;
    c.host = true;
    c.key = &h.key;
    c.name = h.name;
    c.first_index = first;
    c.last_index = last;
    c.mods = h.mods;
    c.mod_names = h.mod_names;
    c.sim = h.sim;
    c.table = [&h](unsigned i, const Addr& ep, const Key32&) { h.table_thread = std::this_thread::get_id(); if (ep.ip4()) h.table[i] = {ep.ip4(), ep.port}; else h.table.erase(i); };
    c.table_lan = [&h](unsigned i, const Addr& ep) { h.lan[i] = {ep.ip4(), ep.ip4() ? ep.port : std::uint16_t(0)}; };
    c.table_v6 = [&h](unsigned i, const Addr& ep) { if (ep.unspecified()) h.v6.erase(i); else h.v6[i] = ep; };
    c.log = [&h](const std::string& t) { h.said.push_back(t); };
    c.datagrams_per_s = datagrams_per_s;
    c.keyed_datagrams_per_s = keyed_per_s;
    c.release = "1.6-test";
    c.test_newer = h.test_newer;
    CHECK(h.link.open(c));
}
void open_join(Copy& j, const Copy& h, unsigned want, const Fingerprint* pin = nullptr, bool new_key = true, std::uint32_t bind = 0,
               std::uint16_t host_port = 0) {
    if (new_key) make_key(&j.key);
    LinkEnd::Config c;
    if (bind) c.bind_ip = bind;   // (netstep7: another loopback address: another outside address as the host sees it)
    c.host = false;
    c.key = &j.key;
    c.name = j.name;
    c.host_ep = Addr::v4(0x7F000001u, host_port ? host_port : h.link.port());   // (host_port: a relay in between)
    c.want_index = want;
    c.hello_clock = j.clock;
    if (pin) { c.pinned = true; c.pin = *pin; }
    c.table = [&j](unsigned i, const Addr& ep, const Key32& k) { j.table_thread = std::this_thread::get_id(); if (ep.ip4()) { j.table[i] = {ep.ip4(), ep.port}; j.keys[i] = k; } else j.table.erase(i); };
    c.table_lan = [&j](unsigned i, const Addr& ep) { j.lan[i] = {ep.ip4(), ep.ip4() ? ep.port : std::uint16_t(0)}; };
    c.table_v6 = [&j](unsigned i, const Addr& ep) { if (ep.unspecified()) j.v6.erase(i); else j.v6[i] = ep; };
    c.confirmed = [&j](unsigned i) { j.confirmed = i; };
    c.notice = [&j](const std::string& t) { j.notice = t; };
    c.mods = j.mods;
    j.refused = "-";
    c.mods_refused = [&j](const std::string& names) { j.refused = names; };
    c.version_refused = [&j](unsigned a, const std::string& r) { j.version_told = std::to_string(a) + "|" + r; };
    CHECK(j.link.open(c));
}
// every copy's link turned for a while; payloads gathered per copy
void run(std::vector<Copy*> cs, int ms, std::map<Copy*, std::vector<std::string>>* got = nullptr) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        for (Copy* c : cs) {
            c->link.tick();
            std::uint32_t ip; std::uint16_t port; std::string d; Addr ep_;
            while (c->link.recv(&ep_, &d)) if (got) (*got)[c].push_back(d);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}
}  // namespace

TEST(indices_table_and_payloads) {
    Copy h, a, b;
    h.name = "Host"; a.name = "Ann"; b.name = "Bob";
    open_host(h);
    open_join(a, h, 1);
    open_join(b, h, 1);   // asks for 1 too: it gets another
    run({&h, &a, &b}, 400);
    CHECK(a.link.host_confirmed() && b.link.host_confirmed());
    CHECK(a.confirmed == 1 && b.confirmed == 2);
    CHECK(h.table.size() == 2 && h.table[2].second == h.link.port() + 3);
    CHECK(a.keys[2] == b.key.pub && b.keys[1] == a.key.pub);   // (the players' keys: game_seal proves them)
    CHECK(a.table.count(2) && a.table[2].first == 0x7F000001u && a.table[2].second == h.link.port() + 3 && b.table.count(1));   // each knows the other
    const LinkPeer* pa = h.link.peer(Addr::v4(0x7F000001u, a.link.port()));
    CHECK(pa && pa->keyed && pa->name == "Ann" && pa->index == 1);
    a.link.send(Addr::v4(0x7F000001u, h.link.port()), link_packet('F', 7, "hello host"));
    h.link.send(Addr::v4(0x7F000001u, b.link.port()), link_packet('F', 9, "hello Bob"));
    std::map<Copy*, std::vector<std::string>> got;
    run({&h, &a, &b}, 300, &got);
    CHECK(got[&h].size() == 1 && got[&h][0] == link_packet('F', 7, "hello host"));
    CHECK(got[&b].size() == 1 && got[&b][0] == link_packet('F', 9, "hello Bob") && got[&a].empty());
}

// a joiner's two-byte room messages -- READY ('R') and RESULTS' To the room ('J') -- reach its host's game thread as sent
// (RESULTS' was 'Q' once: "Q\x01" is the link's own kGameOver, taken by the link and never handed on)
TEST(a_joiners_room_messages_reach_the_host) {
    Copy h, a;
    h.name = "Host"; a.name = "Ann";
    open_host(h);
    open_join(a, h, 1);
    run({&h, &a}, 400);
    CHECK(a.link.host_confirmed());
    const Addr host = Addr::v4(0x7F000001u, h.link.port());
    CHECK(std::string(LinkEnd::kGameOver) == std::string("Q") + char(1));
    a.link.send(host, std::string("J") + char(1));
    a.link.send(host, std::string("R") + char(1));
    std::map<Copy*, std::vector<std::string>> got;
    run({&h, &a}, 300, &got);
    CHECK(got[&h].size() == 2 && got[&h][0] == std::string("J") + char(1) && got[&h][1] == std::string("R") + char(1));
}

TEST(full_and_coming_back) {
    Copy h, a, b, c;
    open_host(h, 1, 2);   // two places
    open_join(a, h, 2);
    open_join(b, h, 0);
    run({&h, &a, &b}, 300);
    CHECK(a.confirmed == 2 && b.confirmed == 1);
    open_join(c, h, 1);   // a third: no index left, no answer
    run({&h, &a, &b, &c}, 300);
    CHECK(!c.link.host_confirmed());
    // a comes back from another port (a new copy, the same key): its index again
    Copy a2;
    a2.key = a.key;
    a2.name = "Ann";
    open_join(a2, h, 1, nullptr, false);
    run({&h, &b, &a2}, 300);
    CHECK(a2.link.host_confirmed() && a2.confirmed == 2);   // the same player key: its index again (its old endpoint times out)
}

// finding 1 (review: a replayed signed hello re-pointed a player's table entry, and the old session's "gone" later erased
// the index the new one held): a copy of a player's older hello from elsewhere changes nothing; one for another host is
// refused; the player back from elsewhere with a newer hello retires its old session at once and keeps its index, and
// the others' table follows it there without a "gone"
TEST(a_replayed_hello_changes_nothing) {
    Copy h, a, b;
    h.name = "Host"; a.name = "Ann"; b.name = "Bob";
    open_host(h);
    open_join(a, h, 1);
    open_join(b, h, 2);
    run({&h, &a, &b}, 500);
    CHECK(a.confirmed == 1 && b.confirmed == 2 && h.link.keyed_peers() == 2 && b.table.count(1));
    const auto a_entry = b.table[1];
    UdpSock x;   // the replayer: Ann's key signed these, but long ago (time 1) or for another host
    CHECK(x.open(0));
    Ephemeral e;
    CHECK(make_ephemeral(&e));
    x.send(0x7F000001u, h.link.port(), make_hello(a.key, e, 1, "Ann", 0, 1));
    Fingerprint other{};
    other[0] = 7;
    Ephemeral e2;
    CHECK(make_ephemeral(&e2));
    x.send(0x7F000001u, h.link.port(), make_hello(a.key, e2, 1, "Ann", 0, ~0ull >> 1, other));
    run({&h, &a, &b}, 300);
    CHECK(h.link.keyed_peers() == 2 && !h.link.peer(Addr::v4(0x7F000001u, x.port())) && b.table.count(1) && b.table[1] == a_entry);
    bool said_copy = false, said_other = false;
    for (const auto& t : h.said) { said_copy |= t.find("a copy of") != std::string::npos; said_other |= t.find("for another host") != std::string::npos; }
    CHECK(said_copy && said_other);
    // Ann back from another port (a new copy, the same key, a newer hello): the old session retired now, index 1 kept
    const Addr old_a = Addr::v4(0x7F000001u, a.link.port());
    Copy a2;
    a2.key = a.key;
    a2.name = "Ann";
    open_join(a2, h, 1, nullptr, false);
    run({&h, &b, &a2}, 400);
    CHECK(a2.confirmed == 1 && !h.link.peer(old_a) && h.link.keyed_peers() == 2);
    CHECK(b.table.count(1) && b.table[1] == a_entry);   // (its game socket's place: the same port for its index; never "gone")
    run({&h, &b, &a2}, 400);
    CHECK(b.table.count(1) && a2.link.host_confirmed());
}

// finding 1, gap 1 (the review's check): a replay is refused when the player has no live session here too -- its newest taken
// hello's time is kept beyond the session; a newer hello is taken
TEST(a_replay_after_the_session_ended) {
    Copy h, a;
    h.name = "Host";
    open_host(h);
    make_key(&a.key);
    UdpSock x, y;   // (x: a's copy that never answers -- its session times out; y: the replayer)
    CHECK(x.open(0) && y.open(0));
    Ephemeral e;
    CHECK(make_ephemeral(&e));
    const std::string old = make_hello(a.key, e, 1, "Ann", 0, 1000);
    x.send(0x7F000001u, h.link.port(), old);
    run({&h}, 200);
    CHECK(h.link.keyed_peers() == 1);
    run({&h}, int(ReliableChannel::kLostMs) + 2500);   // (x never acks: its session is lost)
    CHECK(h.link.keyed_peers() == 0);
    y.send(0x7F000001u, h.link.port(), old);
    run({&h}, 200);
    CHECK(h.link.keyed_peers() == 0 && !h.link.peer(Addr::v4(0x7F000001u, y.port())));   // (the copy: refused)
    Ephemeral e2;
    CHECK(make_ephemeral(&e2));
    y.send(0x7F000001u, h.link.port(), make_hello(a.key, e2, 1, "Ann", 0, 2000));   // (newer: taken)
    run({&h}, 200);
    CHECK(h.link.keyed_peers() == 1);
}

// finding 1, gap 2 (the review's check: a raced copy of the current hello took the session and the joiner's identical resends
// were dropped as copies): unanswered kFreshHelloMs, the joiner's hello is a fresh one -- another key, a newer time
// online §7.2 (the version answer, online_version.h): a hello of another version gets this copy's version and release back
// (unsealed, at most 4 a second from one address); a joiner told so stops its hellos and says it once
TEST(another_versions_hello_is_answered_with_ours) {
    Copy h;
    h.name = "Ben";
    open_host(h);
    UdpSock old;
    CHECK(old.open(0));
    std::string hello(1, 'H');
    hello += static_cast<char>(version::kAuth - 1);   // (an older copy's hello: its version byte at [1])
    hello += std::string(120, '\x5A');
    for (int k = 0; k < 8; ++k) old.send(0x7F000001u, h.link.port(), hello);
    std::vector<std::string> answers;
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
    while (std::chrono::steady_clock::now() < end) {
        h.link.tick();
        { Addr e; std::string x; while (h.link.recv(&e, &x)) {} }   // (the link's datagrams taken: recv drains them)
        std::uint32_t ip; std::uint16_t port; std::string d;
        while (old.recv(&ip, &port, &d)) answers.push_back(d);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(!answers.empty() && answers.size() <= 4);   // (rate-limited per address)
    if (answers.empty()) { for (const std::string& t : h.said) std::printf("    host said: %s\n", t.c_str()); return; }
    unsigned a = 0, lo = 0;
    std::string rel;
    CHECK(version::read_answer(answers[0], hello, &a, &lo, &rel) && a == version::kAuth && lo == version::kAuthLowest && rel == "1.6-test");
    CHECK(!version::read_answer(answers[0], hello + "x", &a, &lo, &rel));   // (the answer is for that hello only: its echo)
    CHECK(h.table.empty());   // (nobody taken)

    // the joiner's side: its host answers 'N' (a newer copy); the joiner told once, its hellos stop
    UdpSock newer;
    CHECK(newer.open(0));
    Copy j;
    j.name = "Ann";
    make_key(&j.key);
    LinkEnd::Config c;
    c.host = false;
    c.key = &j.key;
    c.name = j.name;
    c.host_ep = Addr::v4(0x7F000001u, newer.port());
    unsigned told_auth = 0, told_n = 0;
    std::string told_rel;
    c.version_refused = [&](unsigned au, const std::string& r) { told_auth = au; told_rel = r; ++told_n; };
    CHECK(j.link.open(c));
    std::string n(1, 'N');
    n += static_cast<char>(version::kAuth + 1);
    n += static_cast<char>(version::kAuth + 1);
    n += static_cast<char>(3);
    n += "1.7";
    int hellos_after = 0, forged = 0;
    bool answered = false;
    const auto end2 = std::chrono::steady_clock::now() + std::chrono::milliseconds(int(LinkEnd::kFreshHelloMs) + 1500);
    while (std::chrono::steady_clock::now() < end2) {
        j.link.tick();
        { Addr e; std::string x; while (j.link.recv(&e, &x)) {} }
        std::uint32_t ip; std::uint16_t port; std::string d;
        while (newer.recv(&ip, &port, &d))
            if (!d.empty() && d[0] == 'H') {
                if (answered) ++hellos_after;
                if (forged < 1) {   // (hardening: an 'N' that does not echo this hello -- forged from the host's address -- is not taken)
                    newer.send(ip, port, n);
                    newer.send(ip, port, n + std::string(version::kEchoSize, '\x11'));
                    ++forged;
                    continue;
                }
                const std::string nn = n + version::echo_of(d);
                newer.send(ip, port, nn);
                newer.send(ip, port, nn);   // (said twice: taken once)
                answered = true;
            }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    j.link.tick();
    { Addr e; std::string x; while (j.link.recv(&e, &x)) {} }
    CHECK(answered && told_n == 1 && told_auth == version::kAuth + 1 && told_rel == "1.7");
    CHECK(hellos_after <= 1);   // (at most one already on its way when the answer came)
}

// the checks' newer host (B3NATIVE_ONLINE_TEST_NEWER: pkgcheck vr): a joiner of the same build is told "a newer version,
// 9.9" once and never joins; without the switch the same pair joins
TEST(a_test_newer_host_is_a_newer_version_to_its_joiner) {
    Copy h;
    h.name = "Ben";
    h.test_newer = true;
    open_host(h);
    Copy j;
    j.name = "Ann";
    open_join(j, h, 2);
    run({&h, &j}, 1500);
    CHECK(j.version_told == std::to_string(version::kAuth + 1) + "|9.9");
    CHECK(j.confirmed == 0 && h.table.count(2) == 0);
    Copy h2;
    h2.name = "Ben";
    open_host(h2);
    Copy j2;
    j2.name = "Ann";
    open_join(j2, h2, 2);
    run({&h2, &j2}, 1500);
    CHECK(j2.version_told.empty() && j2.confirmed == 2);
}

// auth 6 against 7 (online, the review): a copy of this version (kAuth) and one of the next meet, both ways round. Each is
// told the other's version and release in an 'N' and says which is newer (platform_dirtysock: "newer" / "older", the
// message "The host runs a newer / an older version ..."); the joiner's hellos stop -- nothing waits for an answer that
// cannot come
namespace {
const char* newer_or_older(unsigned theirs, unsigned mine) { return theirs > mine ? "newer" : "older"; }   // (as the platform says it)
}  // namespace
TEST(auth_this_and_the_next_version_meet_both_ways) {
    const unsigned mine = version::kAuth, next = version::kAuth + 1;
    // 1. a joiner of the next version at this copy's host: the host says its version back; that joiner reads "older"
    Copy h;
    h.name = "Ben";
    open_host(h);
    UdpSock nj;
    CHECK(nj.open(0));
    std::string hello(1, 'H');
    hello += static_cast<char>(next);
    hello += std::string(140, '\x33');
    nj.send(0x7F000001u, h.link.port(), hello);
    std::string got;
    for (auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(800); got.empty() && std::chrono::steady_clock::now() < end;) {
        h.link.tick();
        { Addr e; std::string x; while (h.link.recv(&e, &x)) {} }
        std::uint32_t ip; std::uint16_t port; std::string d;
        while (nj.recv(&ip, &port, &d)) if (got.empty()) got = d;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    unsigned a = 0, lo = 0;
    std::string rel;
    CHECK(version::read_answer(got, hello, &a, &lo, &rel) && a == mine && lo == version::kAuthLowest && rel == "1.6-test");
    CHECK(std::string(newer_or_older(a, next)) == "older");   // (the next version's joiner: "the host runs an older version")
    bool host_said = false;
    for (const auto& t : h.said) host_said |= t.find("a hello of version " + std::to_string(next)) != std::string::npos;
    CHECK(host_said && h.table.empty());

    // 2. this copy's joiner at a host of the next version: told once, "newer", its hellos stop
    UdpSock nh;
    CHECK(nh.open(0));
    Copy j;
    j.name = "Ann";
    make_key(&j.key);
    LinkEnd::Config c;
    c.host = false;
    c.key = &j.key;
    c.name = j.name;
    c.host_ep = Addr::v4(0x7F000001u, nh.port());
    unsigned told_auth = 0, told_n = 0;
    std::string told_rel;
    c.version_refused = [&](unsigned au, const std::string& r) { told_auth = au; told_rel = r; ++told_n; };
    CHECK(j.link.open(c));
    int hellos_after = 0;
    bool answered = false;
    const auto start = std::chrono::steady_clock::now();
    for (auto end = start + std::chrono::milliseconds(int(LinkEnd::kFreshHelloMs) + 1500); std::chrono::steady_clock::now() < end;) {
        j.link.tick();
        { Addr e; std::string x; while (j.link.recv(&e, &x)) {} }
        std::uint32_t ip; std::uint16_t port; std::string d;
        while (nh.recv(&ip, &port, &d))
            if (!d.empty() && d[0] == 'H') {
                CHECK(version::hello_version(d) == static_cast<int>(mine));
                if (answered) { ++hellos_after; continue; }
                std::string n(1, 'N');
                n += static_cast<char>(next);
                n += static_cast<char>(next);   // (the next version takes no older one)
                n += static_cast<char>(3);
                n += "1.7";
                nh.send(ip, port, n + version::echo_of(d));
                answered = true;
            }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    j.link.tick();
    { Addr e; std::string x; while (j.link.recv(&e, &x)) {} }
    CHECK(answered && told_n == 1 && told_auth == next && told_rel == "1.7");
    CHECK(std::string(newer_or_older(told_auth, mine)) == "newer");   // ("the host runs a newer version (1.7)")
    CHECK(hellos_after <= 1);   // (stopped: at most one already on its way)
}

TEST(an_unanswered_joiner_says_a_fresh_hello) {
    UdpSock silent;   // (a "host" that never answers)
    CHECK(silent.open(0));
    Copy j;
    j.name = "Ann";
    make_key(&j.key);
    LinkEnd::Config c;
    c.host = false;
    c.key = &j.key;
    c.name = j.name;
    c.host_ep = Addr::v4(0x7F000001u, silent.port());
    CHECK(j.link.open(c));
    std::vector<Hello> seen;
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(int(LinkEnd::kFreshHelloMs) + 1200);
    while (std::chrono::steady_clock::now() < end) {
        j.link.tick();
        std::uint32_t ip; std::uint16_t port; std::string d;
        while (silent.recv(&ip, &port, &d)) { Hello hh; if (read_hello(d, &hh)) seen.push_back(hh); }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(seen.size() >= 4);
    bool fresh = false;
    for (const Hello& hh : seen) fresh |= hh.eph != seen[0].eph && hh.time_ms > seen[0].time_ms;
    CHECK(fresh);
}

// the review's check of finding 1: the hello's time is kept beside the key (HelloClock, hello_time.txt): a joiner
// restarting with its clock an hour back joins at once; without the kept time its hellos are older than the host's last
// from it, refused
TEST(a_clock_set_back_over_a_restart) {
    Copy h;
    h.name = "Host";
    open_host(h);
    HelloClock c1;
    Copy j;
    j.name = "Ann";
    j.clock = &c1;
    open_join(j, h, 1);
    run({&h, &j}, 400);
    CHECK(j.confirmed == 1);
    const std::uint64_t keep = c1.to_keep();   // (what the game keeps in its file beside the key)
    CHECK(keep >= HelloClock::kReserveMs);
    j.link.close();
    // restarted, its clock an hour back, the time kept: joins at once
    HelloClock c2;
    c2.set_offset_for_tests(-3600000);
    c2.start(keep);
    Copy j2;
    j2.name = "Ann";
    j2.key = j.key;
    j2.clock = &c2;
    open_join(j2, h, 1, nullptr, false);
    run({&h, &j2}, 400);
    CHECK(j2.confirmed == 1);
    j2.link.close();
    // without it: refused (the host's last from this player is newer)
    HelloClock c3;
    c3.set_offset_for_tests(-3600000);
    Copy j3;
    j3.name = "Ann";
    j3.key = j.key;
    j3.clock = &c3;
    open_join(j3, h, 1, nullptr, false);
    run({&h, &j3}, 400);
    CHECK(j3.confirmed == 0);
}

// the review's check: the host's memory of players (their index, their last hello's time) is capped -- the one heard from
// longest ago and not in is forgotten first (max_known 8 here; 20 players come and are put out)
TEST(known_players_capped) {
    Copy h;
    h.name = "Host";
    make_key(&h.key);
    new_code_salt(&h.key);
    LinkEnd::Config c;
    c.host = true;
    c.key = &h.key;
    c.name = h.name;
    c.max_known = 8;
    CHECK(h.link.open(c));
    for (int n = 0; n < 20; ++n) {
        Copy j;
        j.name = "P" + std::to_string(n);
        open_join(j, h, 1);
        run({&h, &j}, 150);
        CHECK(j.confirmed != 0);
        CHECK(h.link.kick(j.key.pub));
        j.link.close();
        CHECK(h.link.known_players() <= 8);
    }
    CHECK(h.link.known_players() == 8);
}

// IPv6 step f2 (the temporary address rotated): the link's IPv6 socket bound again on the same port, said in the log; a
// joiner over IPv4 keeps its session (a threaded link does it between its waits: the same apply_rebind)
TEST(link_rebinds_its_v6_socket) {
    Addr loop6;
    CHECK(parse_addr("::1", 0, &loop6));
    UdpSock probe6;
    if (!probe6.open6(0, loop6)) { t::skip("no IPv6 loopback here"); return; }
    probe6.close();
    Copy h, j;
    h.name = "Host"; j.name = "Ann";
    make_key(&h.key);
    new_code_salt(&h.key);
    LinkEnd::Config c;
    c.host = true;
    c.key = &h.key;
    c.name = h.name;
    c.v6 = true;
    c.bind_v6 = loop6;
    c.log = [&h](const std::string& t) { h.said.push_back(t); };
    CHECK(h.link.open(c));
    const std::uint16_t port = h.link.port();
    CHECK(h.link.has_v6() && h.link.v6_addr() == with_port(loop6, port));
    open_join(j, h, 1);
    run({&h, &j}, 400);
    CHECK(j.confirmed == 1);
    h.link.rebind_v6(loop6);   // (one thread: at once)
    CHECK(h.link.has_v6() && h.link.v6_addr() == with_port(loop6, port) && h.link.port() == port);
    bool said = false;
    for (const std::string& l : h.said) said = said || l.find("IPv6: ") == 0;
    CHECK(said);
    run({&h, &j}, 300);
    CHECK(h.link.keyed_peers() == 1);   // (the IPv4 session untouched)
    h.link.rebind_v6(Addr());           // (nothing to bind: IPv4 only)
    CHECK(!h.link.has_v6() && h.link.port() == port);
}

TEST(pinned_host_refused) {
    Copy h, j, other;
    open_host(h);
    make_key(&other.key);
    const Fingerprint pin = key_fingerprint(other.key.pub);
    open_join(j, h, 1, &pin);
    run({&h, &j}, 400);
    CHECK(!j.link.host_confirmed() && j.notice.compare(0, 9, "host-key\n") == 0);
    Copy k;
    const Fingerprint right = key_fingerprint(h.key.pub);
    open_join(k, h, 1, &right);
    run({&h, &k}, 400);
    CHECK(k.link.host_confirmed() && k.notice.empty());
}

// the short code's probe: a host answers "who are you?" with its key, signed for the nonce, without taking the prober as
// a player; a joiner does not answer; an answer to no probe (or a replayed one) is not taken; the DHT's datagrams ('d')
// go to Config::foreign
TEST(who_probe_and_foreign_datagrams) {
    Copy h, j;
    h.name = "Hosty";
    open_host(h);
    open_join(j, h, 1);
    PlayerKey pk;
    make_key(&pk);
    LinkEnd prober;
    LinkEnd::Config c;
    c.host = true;   // (as the joiner's own lobby is, while it looks for the code's host)
    c.key = &pk;
    std::vector<std::pair<Key32, std::string>> who;
    std::vector<CodeSalt> salts;
    std::vector<std::string> foreign;
    c.who = [&](const Addr&, const LinkEnd::Config::WhoAnswer& w) { who.emplace_back(w.key, w.name); salts.push_back(w.code_salt); };
    c.foreign = [&](const Addr&, const std::string& d) { foreign.push_back(d); };
    CHECK(prober.open(c));
    run({&h, &j}, 300);   // (the joiner in)
    prober.probe(Addr::v4(0x7F000001u, h.link.port()));
    for (int i = 0; i < 100 && who.empty(); ++i) { run({&h, &j}, 5); prober.tick(); Addr ep_; std::string d; while (prober.recv(&ep_, &d)) {} }
    CHECK(who.size() == 1 && who[0].first == h.key.pub && who[0].second == "Hosty");
    // the host's answer gives its code salt: its key and salt make its short code (2026-12-12: a new code)
    CHECK(salts.size() == 1 && salts[0] == h.key.code_salt && salts[0] != CodeSalt{});   // (the code from them: test_dht)
    CHECK(h.link.keyed_peers() == 1);                  // (the prober not taken as a player)
    prober.probe(Addr::v4(0x7F000001u, j.link.port()));          // a joiner answers too (FRIENDS asks friends wherever they are)
    for (int i = 0; i < 100 && who.size() < 2; ++i) { run({&h, &j}, 5); Addr ep_; std::string d; while (prober.recv(&ep_, &d)) {} }
    CHECK(who.size() == 2 && who[1].first == j.key.pub);
    // an answer for another nonce (a replay) is not taken
    WhoNonce n1{}, n2{};
    n2[0] = 1;
    const std::string ans = make_who_answer(h.key, n1, "x");
    Key32 k;
    CHECK(read_who_answer(ans, n1, &k, nullptr) && k == h.key.pub);
    CodeSalt salt{};
    CHECK(read_who_answer(ans, n1, &k, nullptr, nullptr, nullptr, &salt) && salt == h.key.code_salt);
    std::string other_salt = ans;   // (the salt is signed: another one in the answer, not taken)
    other_salt[ans.size() - 64 - 4 - 1] ^= 1;
    CHECK(!read_who_answer(other_salt, n1, &k, nullptr));
    CHECK(!read_who_answer(ans, n2, &k, nullptr));
    std::string bad = ans;
    bad[40] ^= 1;
    CHECK(!read_who_answer(bad, n1, &k, nullptr));
    CHECK(make_who(n1).size() == kWhoSize && make_who_answer(h.key, n1, "fifteen chars!!").size() <= kWhoSize);
    {   // public games: the game's players, max, open flag and compatibility, signed with the rest
        WhoGame g;
        g.players = 3;
        g.max = 6;
        g.flags = WhoGame::kGameOpen;
        const std::string a = make_who_answer(h.key, n1, "fifteen chars!!", kWhoHosting, g);
        WhoGame r;
        std::uint8_t st = 0;
        CHECK(a.size() <= kWhoSize && read_who_answer(a, n1, &k, nullptr, nullptr, &st, nullptr, &r));
        CHECK(r.players == 3 && r.max == 6 && r.flags == WhoGame::kGameOpen && r.compat == kOnlineCompat && st == kWhoHosting);
        std::string forged = a;
        forged[a.size() - 64 - 3] = 1;   // (players changed: the signature fails)
        CHECK(!read_who_answer(forged, n1, &k, nullptr));
    }
    // a DHT datagram on the link's socket: to `foreign`, not the link
    UdpSock s;
    CHECK(s.open(0));
    s.send(0x7F000001u, prober.port(), "d1:t2:aa1:y1:re");
    for (int i = 0; i < 40 && foreign.empty(); ++i) { prober.tick(); Addr ep_; std::string d; while (prober.recv(&ep_, &d)) {} std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
    CHECK(foreign.size() == 1 && foreign[0] == "d1:t2:aa1:y1:re");
}

// (2026-12-12) two keys with one name and number in one lobby: the joiner takes a new number (none its name has
// there), keeps it, says hello again and is in with it; the host never changes; another name with that number: no change
TEST(number_clash_makes_the_joiner_renumber) {
  for (const bool threaded : {false, true}) {   // (finding 4: on a network thread too -- the new hello had the old number)
    Copy h, j, other;
    if (threaded) { h.link.set_threaded(); j.link.set_threaded(); other.link.set_threaded(); }
    std::atomic<bool> run_net{threaded};   // (the network thread: the links' sockets read there)
    std::thread net([&] { while (run_net) { h.link.pump(2); j.link.pump(2); other.link.pump(2); } });
    h.name = "Ben";
    open_host(h);
    j.name = "ben";   // (names compare as the lobby shows them: case aside)
    make_key(&j.key);
    j.key.number = h.key.number;
    std::vector<std::uint16_t> taken_seen;
    {
        LinkEnd::Config c;
        c.host = false;
        c.key = &j.key;
        c.name = j.name;
        c.host_ep = Addr::v4(0x7F000001u, h.link.port());
        c.renumber = [&](const std::vector<std::uint16_t>& taken) { taken_seen = taken; j.key.number = random_number(taken); };
        c.confirmed = [&j](unsigned i) { j.confirmed = i; };
        CHECK(j.link.open(c));
    }
    const std::uint16_t host_number = h.key.number;
    run({&h, &j}, 600);
    CHECK(j.link.host_confirmed());
    CHECK(taken_seen.size() == 1 && taken_seen[0] == host_number);
    CHECK(j.key.number != host_number && h.key.number == host_number);
    bool seen = false;
    for (std::uint32_t ip : {0x7F000001u})
        for (std::uint16_t port = 1; port && !seen; ++port)
            if (const LinkPeer* p = h.link.peer(Addr::v4(ip, port)); p && p->player == j.key.pub) { seen = true; CHECK(p->number == j.key.number); }
    CHECK(seen);
    // another name with the host's number: no clash
    other.name = "Ann";
    make_key(&other.key);
    other.key.number = host_number;
    open_join(other, h, 2, nullptr, false);
    run({&h, &j, &other}, 400);
    CHECK(other.link.host_confirmed() && other.key.number == host_number);
    run_net = false;
    net.join();
  }
}

// a friend's invite (2026-12-12): signed by the inviter, for this player only; to the link's `invite` with where it
// came from; another player's, a changed one, a replayed copy for someone else: dropped
TEST(invites_signed_and_for_one_player) {
    PlayerKey a, b, c;
    make_key(&a); make_key(&b); make_key(&c);
    const std::string inv = make_invite(a, key_fingerprint(b.pub), 1700000000123ull, "Ann");
    Invite v;
    CHECK(read_invite(inv, key_fingerprint(b.pub), &v) && v.from == a.pub && v.name == "Ann" && v.number == a.number && v.when == 1700000000123ull);
    CHECK(!read_invite(inv, key_fingerprint(c.pub), &v));   // (for b only)
    std::string bad = inv;
    bad[45] ^= 1;                                            // (its time changed)
    CHECK(!read_invite(bad, key_fingerprint(b.pub), &v));
    // over the link: b's link takes it, c's does not
    Copy hb, hc;
    hb.key = b;
    hc.key = c;
    LinkEnd lb, lc, la;
    std::vector<Invite> got_b, got_c;
    LinkEnd::Config cb;
    cb.host = true;
    cb.key = &hb.key;
    cb.invite = [&](const Addr&, const Invite& x) { got_b.push_back(x); };
    LinkEnd::Config cc = cb;
    cc.key = &hc.key;
    cc.invite = [&](const Addr&, const Invite& x) { got_c.push_back(x); };
    LinkEnd::Config ca;
    ca.host = true;
    ca.key = &a;
    CHECK(lb.open(cb) && lc.open(cc) && la.open(ca));
    la.send_raw(Addr::v4(0x7F000001u, lb.port()), inv);
    la.send_raw(Addr::v4(0x7F000001u, lc.port()), inv);
    for (int i = 0; i < 50 && got_b.empty(); ++i) {
        Addr ep_; std::string d;
        while (lb.recv(&ep_, &d)) {}
        while (lc.recv(&ep_, &d)) {}
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(got_b.size() == 1 && got_b[0].from == a.pub && got_c.empty());
}

// an invite across versions: read and checked in the same shape whatever its version (kInviteShapeSince on); its version
// is signed with it; a friend's of another version is answered with this copy's version ('N', the invite's echo) -- only
// when the caller's gate takes it -- and never handed on as an invite to join
TEST(an_invite_of_another_version) {
    PlayerKey a, b, c;
    make_key(&a); make_key(&b); make_key(&c);
    version::set_test_auth(version::kAuth + 1);
    const std::string inv = make_invite(a, key_fingerprint(b.pub), 1700000000123ull, "Ann");
    version::set_test_auth(0);
    Invite v;
    CHECK(read_invite(inv, key_fingerprint(b.pub), &v) && v.version == version::kAuth + 1 && v.from == a.pub && v.name == "Ann");
    CHECK(!read_invite(inv, key_fingerprint(c.pub), &v));                 // (another player's: not taken, whatever its version)
    std::string bad = inv;
    bad[bad.size() - 5] ^= 1;                                              // (a wrong signature, another version)
    CHECK(!read_invite(bad, key_fingerprint(b.pub), &v));
    bad = inv;
    bad[1] = static_cast<char>(version::kAuth);                            // (its version changed: signed with it)
    CHECK(!read_invite(bad, key_fingerprint(b.pub), &v));
    for (int missing : {0, 1, 2}) {                                        // (no version, or one before the shape)
        bad = inv;
        bad[1] = static_cast<char>(missing);
        CHECK(!read_invite(bad, key_fingerprint(b.pub), &v));
    }
    CHECK(!read_invite("I", key_fingerprint(b.pub), &v) && !read_invite(inv.substr(0, 60), key_fingerprint(b.pub), &v));
    // over the link: b's copy (this version) takes no invite to join from it; its gate says yes once -- its version said back
    for (bool gate : {true, false}) {
        Copy hb;
        hb.key = b;
        LinkEnd lb, la;
        std::vector<Invite> joinable, other;
        std::vector<std::string> answers;
        LinkEnd::Config cb;
        cb.host = true;
        cb.key = &hb.key;
        cb.release = "1.6-test";
        cb.invite = [&](const Addr&, const Invite& x) { joinable.push_back(x); };
        cb.invite_version = [&](const Addr&, const Invite& x) { other.push_back(x); return gate; };
        LinkEnd::Config ca;
        ca.host = true;
        ca.key = &a;
        ca.version_answer = [&](const Addr&, const std::string& raw) { answers.push_back(raw); };
        CHECK(lb.open(cb) && la.open(ca));
        la.send_raw(Addr::v4(0x7F000001u, lb.port()), inv);
        for (int i = 0; i < 100 && (other.empty() || (gate && answers.empty())); ++i) {
            Addr ep_; std::string d;
            while (lb.recv(&ep_, &d)) {}
            while (la.recv(&ep_, &d)) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        unsigned au = 0, lo = 0;
        std::string rel;
        CHECK(joinable.empty() && other.size() == 1 && other[0].version == version::kAuth + 1);
        if (gate) CHECK(answers.size() == 1 && version::read_answer(answers[0], inv, &au, &lo, &rel) && au == version::kAuth && rel == "1.6-test");
        else CHECK(answers.empty());
    }
}

// the review (2026-12-22): a friend removed, the player's new presence id goes straight to a remaining friend online --
// 'Z' its key, then the id sealed to the friend and signed: the link hands it on whole; only the friend opens it, and
// only from that key; a datagram of another size is not taken
TEST(a_new_presence_id_sent_straight_to_a_friend) {
    PlayerKey a, b;
    make_key(&a); make_key(&b);
    PresenceId id{};
    id[0] = 9; id[15] = 4;
    const std::string z = std::string(1, 'Z') + std::string(reinterpret_cast<const char*>(a.pub.data()), 32) + seal_presence(a, b.pub, 0, id);
    CHECK(z.size() == LinkEnd::kPresenceRawSize);
    Copy hb;
    hb.key = b;
    LinkEnd lb, la;
    std::vector<std::string> got;
    LinkEnd::Config cb;
    cb.host = true;
    cb.key = &hb.key;
    cb.presence_raw = [&](const Addr&, const std::string& r) { got.push_back(r); };
    LinkEnd::Config ca;
    ca.host = true;
    ca.key = &a;
    CHECK(lb.open(cb) && la.open(ca));
    la.send_raw(Addr::v4(0x7F000001u, lb.port()), z.substr(0, z.size() - 1));   // (short: not taken)
    la.send_raw(Addr::v4(0x7F000001u, lb.port()), z);
    for (int i = 0; i < 100 && got.empty(); ++i) {
        Addr ep_; std::string d;
        while (lb.recv(&ep_, &d)) {}
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(got.size() == 1 && got[0] == z);
    Key32 from{};
    std::copy(got[0].begin() + 1, got[0].begin() + 33, from.begin());
    PresenceId out{};
    CHECK(from == a.pub && open_presence(b, from, got[0].substr(33), &out) && out == id);
    PlayerKey c;
    make_key(&c);
    CHECK(!open_presence(b, c.pub, got[0].substr(33), &out));   // (said to be from another key: refused)
}

// WHO CAN JOIN: Friends only: the host answers its friends' hellos only (another player is not taken)
TEST(friends_only_host) {
    Copy h, friend_, other;
    make_key(&h.key);
    make_key(&friend_.key);
    LinkEnd::Config c;
    c.host = true;
    c.key = &h.key;
    const Key32 ok = friend_.key.pub;
    c.admit = [ok](const Key32& p) { return p == ok; };
    CHECK(h.link.open(c));
    open_join(friend_, h, 1, nullptr, false);
    open_join(other, h, 2);
    run({&h, &friend_, &other}, 500);
    CHECK(friend_.link.host_confirmed() && !other.link.host_confirmed());
    // the probe first (JOIN WITH CODE): a non-friend's answer says "not for you", a friend's does not
    for (int who = 0; who < 2; ++who) {
        PlayerKey asker = who ? friend_.key : other.key;
        LinkEnd pl;
        LinkEnd::Config pc;
        pc.host = true;
        pc.key = &asker;
        int got = -1;
        pc.who_state_of = [&](const Addr&, const Key32&, std::uint8_t st) { got = st; };
        CHECK(pl.open(pc));
        pl.probe(Addr::v4(0x7F000001u, h.link.port()), true);
        for (int i = 0; i < 100 && got < 0; ++i) { run({&h}, 5); pl.tick(); Addr ep_; std::string d; while (pl.recv(&ep_, &d)) {} }
        CHECK(got >= 0 && ((got & kWhoNotForYou) != 0) == (who == 0));
    }
}

// log lines with addresses shortened (bug reports get shared): a.b.x.x, the port kept; versions and counts left alone
TEST(addresses_shortened_in_logs) {
    CHECK(shorten_ips("172.31.134.253:58525 is Ann#3049, player 2") == "172.31.x.x:58525 is Ann#3049, player 2");
    CHECK(shorten_ips("the host at 8.8.4.4:47100 (and 10.0.0.1)") == "the host at 8.8.x.x:47100 (and 10.0.x.x)");
    CHECK(shorten_ips("version 1.5.2, 3 queries, 1.2.3") == "version 1.5.2, 3 queries, 1.2.3");
    // (IPv6 step f2: a bracketed IPv6 address kept to its first two groups; not an address: as it was)
    CHECK(shorten_ips("player 2 [2a02:752:1:2:aaaa:bbbb:cccc:1]:49100 (key ab)") == "player 2 [2a02:752:\xE2\x80\xA6]:49100 (key ab)");
    CHECK(shorten_ips("[::1]:49300 and [not v6] and [7]") == "[0:0:\xE2\x80\xA6]:49300 and [not v6] and [7]");
    CHECK(shorten_ips("1.2.3.4.5") == "1.2.3.4.5" || shorten_ips("1.2.3.4.5").find(".x.x") != std::string::npos);
    CHECK(shorten_ips("") == "");
}

// a host's remote sessions all ended when its link closes with joiners still there (drop_all),
// and a joiner's frame for a session the host no longer has answered 'G' (its copy then closes it: the game told)
TEST(remote_sessions_dropped_and_an_unknown_one_told) {
    Copy h, j;
    h.name = "Host"; j.name = "Ben";
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 300);
    Lobby lobby;
    RemoteSessions rs;
    std::vector<std::string> got;
    std::string body;
    for (int i = 3; i >= 0; --i) body += static_cast<char>(kLobbyAddr >> (8 * i));
    for (int i = 3; i >= 0; --i) body += static_cast<char>(kSlavePort >> (8 * i));
    auto route = [&](std::uint32_t sid, const std::vector<Frame>& fr) { for (const Frame& f : fr) rs.send(h.link, f.to ? f.to : sid, f); };
    auto pump = [&](int ms) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < end) {
            h.link.tick(); j.link.tick();
            std::string d; Addr ep_;
            while (h.link.recv(&ep_, &d)) rs.on_payload(h.link, lobby, ep_, d, route);
            while (j.link.recv(&ep_, &d)) got.push_back(d);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    j.link.send(Addr::v4(0x7F000001u, h.link.port()), link_packet('C', 5, body));
    pump(300);
    CHECK(rs.count() == 1);
    rs.drop_all(lobby, route);   // (the host's link about to close with Ben still in)
    CHECK(rs.count() == 0);
    got.clear();
    j.link.send(Addr::v4(0x7F000001u, h.link.port()), link_packet('F', 5, encode_frame(Frame{fcc("pers"), 0, "PERS=x\n", 0})));
    pump(400);
    bool told = false;
    for (const std::string& d : got) told |= d.size() == 5 && d[0] == 'G' && d[4] == 5;
    CHECK(told);   // (session 5 named: Ben's copy closes it)
    // a DISC alone on a session the host does not have (a joiner's game says it on its buddy session before connecting
    // it): no 'G' -- a round trip later it closed the session connected meanwhile
    got.clear();
    j.link.send(Addr::v4(0x7F000001u, h.link.port()), link_packet('F', 7, encode_frame(Frame{fcc("DISC"), 0, "", 0})));
    pump(400);
    bool told7 = false;
    for (const std::string& d : got) told7 |= d.size() == 5 && d[0] == 'G' && d[4] == 7;
    CHECK(!told7);
    // ... and a real frame with it after all: told (a really retired session still closes)
    got.clear();
    j.link.send(Addr::v4(0x7F000001u, h.link.port()),
                link_packet('F', 7, encode_frame(Frame{fcc("DISC"), 0, "", 0}) + encode_frame(Frame{fcc("pers"), 0, "PERS=x\n", 0})));
    pump(400);
    for (const std::string& d : got) told7 |= d.size() == 5 && d[0] == 'G' && d[4] == 7;
    CHECK(told7);
}

// a joiner's lobby session (JoinerSessionGate): a DISC before its connection is not sent; with a slow link the host's
// 'G' for an earlier frame comes after the connect but before the host's answer -- kept open; after the answer, a 'G'
// (a session the host really retired) closes it; a close and a new connection start again
TEST(joiner_session_gate) {
    JoinerSessionGate g;
    CHECK(!g.may_send() && !g.g_closes());   // (the game's DISC as it signs in: kept here)
    g.heard();                               // (nothing heard counts before the connection)
    g.connect();
    CHECK(g.may_send() && !g.g_closes());    // (a 'G' a round trip after a pre-connect frame: before the host's answer)
    g.heard();
    CHECK(g.g_closes());                     // (the host answered: a 'G' now means the session is gone there)
    g.close();
    CHECK(!g.may_send() && !g.g_closes());   // (after its 'D': nothing sent)
    g.connect();
    CHECK(g.may_send() && !g.g_closes());    // (the same handle connected again: a fresh start)
}

// the host migration's question (link_holds_host): a joiner whose host is not gone, a host with a game; a network
// change's closed link still holds for 10 s from the close, not after; a host gone, or no game: not
TEST(link_holds_host_through_a_network_change) {
    CHECK(link_holds_host(true, true, false, false, 0, 1000));      // a joiner, its host there
    CHECK(!link_holds_host(true, true, true, false, 0, 1000));      // ... gone (a goodbye, a kick, 10 s silent)
    CHECK(link_holds_host(true, false, false, true, 0, 1000));      // the host with a game
    CHECK(!link_holds_host(true, false, false, false, 0, 1000));    // no game
    CHECK(link_holds_host(false, true, false, false, 5000, 5000 + 9999));    // the link closed by a network change: still
    CHECK(!link_holds_host(false, true, false, false, 5000, 5000 + 10000));  // ... 10 s at most
    CHECK(!link_holds_host(false, true, false, false, 0, 1000));             // closed, no change: not
    CHECK(!link_holds_host(false, false, false, true, 5000, 5001));           // a host's link closed: not
}

TEST(remote_sessions_in_the_lobby) {
    Copy h, j;
    h.name = "Host"; j.name = "Ben";
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 300);
    Lobby lobby;
    RemoteSessions rs;
    std::map<Copy*, std::vector<std::string>> got;
    std::string body;
    for (int i = 3; i >= 0; --i) body += static_cast<char>(kLobbyAddr >> (8 * i));
    for (int i = 3; i >= 0; --i) body += static_cast<char>(kSlavePort >> (8 * i));
    j.link.send(Addr::v4(0x7F000001u, h.link.port()), link_packet('C', 5, body));
    j.link.send(Addr::v4(0x7F000001u, h.link.port()), link_packet('F', 5, encode_frame(Frame{fcc("pers"), 0, "PERS=x\n", 0})));
    auto route = [&](std::uint32_t sid, const std::vector<Frame>& fr) { for (const Frame& f : fr) rs.send(h.link, f.to ? f.to : sid, f); };
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
    while (std::chrono::steady_clock::now() < end) {
        h.link.tick(); j.link.tick();
        std::uint32_t ip; std::uint16_t port; std::string d; Addr ep_;
        while (h.link.recv(&ep_, &d)) rs.on_payload(h.link, lobby, ep_, d, route);
        while (j.link.recv(&ep_, &d)) got[&j].push_back(d);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(rs.count() == 1);
    bool pers = false;
    for (const std::string& d : got[&j])
        if (d.size() > 5 && d[0] == 'F')
            for (const Frame& f : decode_frames(d.substr(5))) pers |= f.kind == fcc("pers") && Fields::parse(f.body).str("PERS") == "Ben";
    CHECK(pers);   // the persona is the joiner's own name from its signed hello
    // finding 3: j's address changes (session10 moves the session): its lobby session follows it -- the next answer reaches
    // j at its new port (before: RemoteSessions kept the old endpoint and sent there)
    UdpSock other;
    CHECK(other.open(0));
    const std::uint16_t new_port = other.port();
    other.close();
    CHECK(j.link.rebind_for_tests(new_port));
    got[&j].clear();
    std::size_t moves = 0;
    // one ask only (a payload lost to the move is never sent again: the channel delivered it)
    j.link.send(Addr::v4(0x7F000001u, h.link.port()), link_packet('F', 5, encode_frame(Frame{fcc("pers"), 0, "PERS=x\n", 0})));
    {
        // (the host reads only every 300 ms, j ticking all along: its echo of the move's challenge and the channel's resend
        // of the ask pile up and are read in one recv -- the move and a payload from the new endpoint in the same loop)
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(2400);
        auto next_host = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() < until) {
            j.link.tick();
            std::string d; Addr ep_;
            if (std::chrono::steady_clock::now() >= next_host) {
                next_host = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
                h.link.tick();
            // (the review's check: the moves applied inside the loop, before each payload -- a move made by this recv's reads
            // comes with payloads from the new endpoint in the same loop)
            while (h.link.recv(&ep_, &d)) {
                for (const auto& [from, to] : h.link.take_moved()) { rs.peer_moved(from, to); ++moves; }
                rs.on_payload(h.link, lobby, ep_, d, route);
            }
            }
            while (j.link.recv(&ep_, &d)) got[&j].push_back(d);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    bool pers_again = false;
    for (const std::string& d : got[&j])
        if (d.size() > 5 && d[0] == 'F')
            for (const Frame& f : decode_frames(d.substr(5))) pers_again |= f.kind == fcc("pers");
    CHECK(moves == 1 && rs.count() == 1 && pers_again);
    // hardening: a joiner's session may do what a joiner's game does -- join the host's game -- and nothing this copy's
    // own does (a game of its own here is refused); its 'D' closes the session, its player still in the game (a game
    // closes its lobby sessions as its race launches)
    lobby.connect(1, kLobbyAddr, kSlavePort, "");
    lobby.receive(1, Frame{fcc("pers"), 0, "PERS=Host\n", 0});
    lobby.receive(1, Frame{fcc("gcre"), 0, "NAME=g\nMAXSIZE=6\n", 0});
    got[&j].clear();
    j.link.send(Addr::v4(0x7F000001u, h.link.port()), link_packet('F', 5, encode_frame(Frame{fcc("gjoi"), 0, "NAME=g\n", 0})));
    j.link.send(Addr::v4(0x7F000001u, h.link.port()), link_packet('F', 5, encode_frame(Frame{fcc("gcre"), 0, "NAME=evil\n", 0})));
    auto pump = [&](int ms) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < until) {
            h.link.tick(); j.link.tick();
            std::string d; Addr ep_;
            while (h.link.recv(&ep_, &d)) rs.on_payload(h.link, lobby, ep_, d, route);
            while (j.link.recv(&ep_, &d)) got[&j].push_back(d);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    pump(400);
    bool denied = false;
    for (const std::string& d : got[&j])
        if (d.size() > 5 && d[0] == 'F')
            for (const Frame& f : decode_frames(d.substr(5))) denied |= f.kind == fcc("gcre") && f.code == static_cast<std::int32_t>(fcc("deny"));
    CHECK(denied && lobby.hosted_game().any && lobby.hosted_game().players == 2);
    j.link.send(Addr::v4(0x7F000001u, h.link.port()), link_packet('D', 5, ""));
    pump(400);
    CHECK(rs.count() == 0 && lobby.hosted_game().players == 2);
}

// item 8b: a host with who_allowed answers an ask that proves its code (or a friend's, or while public) and no other
TEST(who_answers_only_asks_that_prove_the_code) {
    PlayerKey hk, pk;
    make_key(&hk);
    make_key(&pk);
    std::array<std::uint8_t, 32> code{}, wrong{};   // (the codes' secrets: online_code.h code_secret_of)
    code.fill(4);
    wrong = code;
    wrong[31] = 5;
    LinkEnd host, prober;
    LinkEnd::Config hc;
    hc.host = true;
    hc.key = &hk;
    hc.name = "Hosty";
    hc.who_allowed = [&](const Key32&, const WhoNonce& n, const WhoProof* p) { return p && *p == who_proof(code, n); };
    CHECK(host.open(hc));
    LinkEnd::Config c;
    c.host = true;
    c.key = &pk;
    int answers = 0;
    c.who = [&](const Addr&, const LinkEnd::Config::WhoAnswer&) { ++answers; };
    CHECK(prober.open(c));
    auto pump = [&](int ms) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < until) {
            host.tick(); prober.tick();
            Addr e; std::string d;
            while (host.recv(&e, &d)) {}
            while (prober.recv(&e, &d)) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    prober.probe(Addr::v4(0x7F000001u, host.port()), true);           // (no proof: a stranger with the address)
    pump(300);
    CHECK(answers == 0);
    prober.probe(Addr::v4(0x7F000001u, host.port()), true, &wrong);   // (another code's proof)
    pump(300);
    CHECK(answers == 0);
    prober.probe(Addr::v4(0x7F000001u, host.port()), true, &code);    // (this host's code)
    pump(300);
    CHECK(answers == 1);
}

// review Q2: a reliable payload the channel has acknowledged is kept whatever (a join, a leave or a start must not vanish);
// an unreliable one from no keyed peer is not
TEST(full_ready_queue_keeps_reliable_payloads) {
    LinkEnd l;
    const Addr a = Addr::v4(0x7F000001u, 1234);
    for (std::size_t i = 0; i < LinkEnd::kMaxReady; ++i) l.push_ready_for_tests(a, "r", true);
    CHECK(l.ready_for_tests() == LinkEnd::kMaxReady);
    l.push_ready_for_tests(a, "u", false);
    CHECK(l.ready_for_tests() == LinkEnd::kMaxReady);   // (unreliable: dropped)
    l.push_ready_for_tests(a, "join", true);
    CHECK(l.ready_for_tests() == LinkEnd::kMaxReady + 1);   // (reliable: kept)
}

// the review (2026-12-22): each peer its own share of the payloads the game thread has not taken yet. The host's game
// thread stalls (a track load) while a keyed stranger -- through the handshake, in no game -- floods it with unreliable
// and reliable payloads and two players in its game keep playing: once the game thread takes them again, every payload of
// the two players is there; the stranger's unreliable ones past its small share are dropped, and its reliable ones are
// not lost either -- refused unacknowledged while its share was full, sent again by its channel, taken later in order
TEST(a_flooding_peer_crowds_out_only_itself) {
    Copy h, a, b, c;
    h.name = "Host"; a.name = "Flood"; b.name = "Ben"; c.name = "Cat";
    for (Copy* x : {&h, &a, &b, &c}) x->link.set_threaded();
    open_host(h);
    open_join(a, h, 1);
    open_join(b, h, 2);
    open_join(c, h, 3);
    std::atomic<bool> run_net{true};
    std::thread net([&] { while (run_net) for (Copy* x : {&h, &a, &b, &c}) x->link.pump(1); });
    std::vector<std::pair<std::uint16_t, std::string>> at_host;   // (the sender's port, the payload)
    bool host_polls = true;
    const auto poll = [&](int ms) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < end) {
            for (Copy* x : {&h, &a, &b, &c}) {
                if (x == &h && !host_polls) continue;
                std::string d; Addr ep;
                while (x->link.recv(&ep, &d)) if (x == &h) at_host.emplace_back(ep.port, d);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };
    poll(1200);
    CHECK(a.confirmed == 1 && b.confirmed == 2 && c.confirmed == 3);
    CHECK(!h.link.in_game_set());                 // (until the host's lobby first says who plays: every keyed peer a player)
    h.link.set_in_game({b.key.pub, c.key.pub});   // (the flooder: in no game)
    CHECK(h.link.in_game_set());
    at_host.clear();
    host_polls = false;   // the stall
    const Addr host = Addr::v4(0x7F000001u, h.link.port());
    for (int k = 0; k < 100; ++k) {
        for (int f = 0; f < 30; ++f) a.link.send_unreliable(host, "fu" + std::to_string(k * 30 + f));
        for (int f = 0; f < 10; ++f) b.link.send_unreliable(host, "bf" + std::to_string(k * 10 + f));   // (Ben's own game data: 1000)
        if (k % 4 == 0) a.link.send(host, "fr" + std::to_string(k / 4));
        b.link.send(host, "br" + std::to_string(k));
        c.link.send(host, "cr" + std::to_string(k));
        b.link.send_unreliable(host, "bu" + std::to_string(k));
        c.link.send_unreliable(host, "cu" + std::to_string(k));
        poll(10);
    }
    poll(500);
    host_polls = true;
    poll(8000);   // (the stranger's refused packets: its channel's resend timer, backed off)
    run_net = false;
    net.join();
    std::map<std::string, int> n;   // (by kind: br, bu, cr, cu, fr, fu)
    std::vector<int> fr_order;
    for (const auto& [port, d] : at_host) {
        const std::string k = d.substr(0, 2);
        ++n[k];
        if (k == "fr") fr_order.push_back(std::atoi(d.c_str() + 2));
        if (k[0] == 'b') CHECK(port == b.link.port());
        if (k[0] == 'c') CHECK(port == c.link.port());
    }
    CHECK(n["br"] == 100 && n["cr"] == 100);   // (the players' reliable payloads: nothing lost -- Ben's own flood of
                                               //  game data fills only three quarters of his share)
    CHECK(n["cu"] == 100);                      // (Cat, who sent only her own: all of it)
    CHECK(n["bf"] + n["bu"] <= static_cast<int>(LinkEnd::kPlayerShare * 3 / 4) + 5 && n["bf"] + n["bu"] >= 700);   // (Ben's unreliable ones: his three quarters)
    CHECK(n["fu"] <= static_cast<int>(LinkEnd::kStrangerShare * 3 / 4) + 5);   // (the flood: dropped past its share, give or take what was taken as it ran)
    CHECK(n["fr"] == 25);   // (its reliable ones: none lost, in order)
    bool in_order = true;
    for (std::size_t i = 0; i < fr_order.size(); ++i) in_order = in_order && fr_order[i] == static_cast<int>(i);
    CHECK(in_order);
    CHECK(h.link.ready_refused_for_tests() > 0);   // (refused while its share was full)
    h.link.close();
    CHECK(!h.link.in_game_set());   // (a new link starts again: the platform sets it as the link opens -- link_poll_host)
}

// online (hole punching): a joiner's game socket registers with the host (sealed with its link key); the others' tables
// move to that socket's address as the host sees it; a forged or old registration changes nothing. The relay hub passes
// a pair's datagrams on over the links, within the pair's limits
// netstep7 (the privacy rule): a player's LAN address goes only to players whose outside address is its own (behind
// the same router); a stranger in the game (another outside address: here a joiner on 127.0.0.2) sees zeros, as does
// the table a newcomer gets
// netthread (step 8): host and joiner each served on a network thread (pump) while their "game thread" (this one) polls
// only every 50 ms, as a slow game would: the handshake goes through, payloads flow both ways, every callback runs on
// the polling thread, and the channel's round trip is the network's (loopback: a few ms), not the polls' 50
// session10: a joiner's address changes mid-session (its router maps it to another port: here its socket opened again on
// another one): the host takes the session's id, challenges the new address, and moves the session there on the answer
// -- the same player index, one peer, payloads both ways after it, nothing "gone"; a stranger's datagram with that id
// does not open (dropped, nothing moved)
TEST(a_session_moves_to_a_new_address) {
    Copy h, j;
    h.name = "Host"; j.name = "Ann";
    open_host(h);
    open_join(j, h, 1);
    std::map<Copy*, std::vector<std::string>> got;
    run({&h, &j}, 400, &got);
    CHECK(j.confirmed == 1 && h.link.keyed_peers() == 1);
    const std::uint16_t old_port = j.link.port();
    UdpSock other;   // (a port free for it)
    CHECK(other.open(0));
    const std::uint16_t new_port = other.port();
    other.close();
    CHECK(j.link.rebind_for_tests(new_port) && j.link.port() == new_port && new_port != old_port);
    for (int k = 0; k < 10; ++k) {
        j.link.send(Addr::v4(0x7F000001u, h.link.port()), "after " + std::to_string(k));
        run({&h, &j}, 60, &got);
    }
    run({&h, &j}, 600, &got);
    const LinkPeer* moved = h.link.peer(Addr::v4(0x7F000001u, new_port));
    CHECK(moved && moved->keyed && moved->index == 1 && h.link.keyed_peers() == 1 && !h.link.peer(Addr::v4(0x7F000001u, old_port)));
    int after = 0;
    for (const auto& d : got[&h]) after += d.rfind("after ", 0) == 0;
    CHECK(after == 10);   // (every one: the channel sent again what came before the move)
    h.link.send(Addr::v4(0x7F000001u, new_port), "to the new address");
    run({&h, &j}, 300, &got);
    bool back = false;
    for (const auto& d : got[&j]) back |= d == "to the new address";
    CHECK(back);
    bool said_moved = false, said_gone = false;
    for (const auto& t : h.said) { said_moved |= t.find("moved to") != std::string::npos; said_gone |= t.find("gone") != std::string::npos; }
    CHECK(said_moved && !said_gone);
    // a stranger: a datagram that claims the session's id but is not sealed with its key changes nothing
    UdpSock stranger;
    CHECK(stranger.open(0));
    std::string fake(1, 'E');
    fake += static_cast<char>(LinkEnd::kLinkWire);
    fake += std::string(4, '\0');   // (an id: not this session's, or this session's -- either way no key)
    fake += std::string(8, '\1') + std::string(40, 'x');
    stranger.send(0x7F000001u, h.link.port(), fake);
    run({&h, &j}, 200, &got);
    CHECK(h.link.peer(Addr::v4(0x7F000001u, new_port)) && !h.link.peer(Addr::v4(0x7F000001u, stranger.port())) && h.link.keyed_peers() == 1);
}

// session10: the host's address changes (its router maps it to another port): the joiner challenges, moves the session,
// and host_endpoint() follows -- what the joiner's platform keeps as "the host's link" (link_poll_join), so the moved
// host's frames are still taken
TEST(the_host_moves_and_the_joiner_follows) {
    Copy h, j;
    h.name = "Host"; j.name = "Ann";
    open_host(h);
    open_join(j, h, 1);
    std::map<Copy*, std::vector<std::string>> got;
    run({&h, &j}, 400, &got);
    CHECK(j.confirmed == 1 && j.link.host_endpoint() == Addr::v4(0x7F000001u, h.link.port()));
    UdpSock other;
    CHECK(other.open(0));
    const std::uint16_t new_port = other.port();
    other.close();
    CHECK(h.link.rebind_for_tests(new_port));
    for (int k = 0; k < 10; ++k) {
        h.link.send(Addr::v4(0x7F000001u, j.link.port()), "host " + std::to_string(k));
        run({&h, &j}, 60, &got);
    }
    run({&h, &j}, 600, &got);
    CHECK(j.link.host_endpoint() == Addr::v4(0x7F000001u, new_port) && j.link.peer(Addr::v4(0x7F000001u, new_port)) &&
          j.link.peer(Addr::v4(0x7F000001u, new_port))->keyed);
    int n = 0;
    for (const auto& d : got[&j]) n += d.rfind("host ", 0) == 0;
    CHECK(n == 10 && !j.link.host_lost());
    // what the joiner sends goes to the host's new address
    j.link.send(j.link.host_endpoint(), "to the moved host");
    run({&h, &j}, 300, &got);
    bool there = false;
    for (const auto& d : got[&h]) there |= d == "to the moved host";
    CHECK(there);
}

// finding 5: with the network thread, what waits for the game thread (datagrams that are not the sealed channel's) is
// capped: a flood of strangers' datagrams before the game thread reads is dropped past kMaxSlow, and said
TEST(the_game_threads_queue_is_capped) {
    Copy h;
    h.name = "Host";
    h.link.set_threaded();
    open_host(h);
    UdpSock x;
    CHECK(x.open(0));
    for (int k = 0; k < 6000; ++k) {   // (a DHT-like reply: not the link's; the network thread reading, no game thread)
        x.send(0x7F000001u, h.link.port(), "d1:t2:xx1:y1:re");
        if (k % 50 == 49) h.link.pump(1);
    }
    for (int k = 0; k < 20; ++k) h.link.pump(1);
    bool full = false;
    for (const auto& t : h.said) full |= t.find("the game thread's queue is full") != std::string::npos;
    CHECK(full);
    Addr ep; std::string d;
    while (h.link.recv(&ep, &d)) {}   // (the game thread takes what was kept)
}

// finding 6, the review's check: the per-endpoint limit does not count a keyed session's sealed datagrams (a joiner relaying a
// whole race), only a stranger's -- 50 a second here: the joiner's 300 in under a second all arrive, a stranger's
// junk past 50 is dropped
TEST(the_limit_spares_a_keyed_session) {
    Copy h, j;
    h.name = "Host"; j.name = "Ann";
    open_host(h, 1, 5, 50, 400);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    CHECK(j.confirmed == 1);
    std::size_t got = 0;
    for (int k = 0; k < 300; ++k) {
        j.link.send_unreliable(Addr::v4(0x7F000001u, h.link.port()), std::string("V") + char(0) + "datagram");
        if (k % 30 == 29) {
            std::string d; Addr ep_;
            while (h.link.recv(&ep_, &d)) got += d.rfind("V", 0) == 0;
        }
    }
    run({&h, &j}, 100);
    std::string d; Addr ep_;
    while (h.link.recv(&ep_, &d)) got += d.rfind("V", 0) == 0;
    CHECK(got >= 290);   // (all of them, but for a datagram the loopback may drop)
    const std::uint64_t before = h.link.dropped();
    UdpSock x;
    CHECK(x.open(0));
    for (int k = 0; k < 300; ++k) {   // (read as they come: the socket's buffer would drop a burst before the limit sees it)
        x.send(0x7F000001u, h.link.port(), std::string("E") + std::string(60, 'x'));
        if (k % 20 == 19) { std::string dd; Addr e2; while (h.link.recv(&e2, &dd)) {} }
    }
    run({&h}, 200);
    CHECK(h.link.dropped() - before >= 200);   // (the stranger's past 50: dropped)
    // the keyed session's own ceiling (400 here): 1000 in well under a second, at most ~400 arrive
    run({&h, &j}, 1100);
    std::size_t got2 = 0;
    for (int k = 0; k < 1000; ++k) {
        j.link.send_unreliable(Addr::v4(0x7F000001u, h.link.port()), std::string("V") + char(0) + "datagram");
        if (k % 30 == 29) { std::string dd; Addr e2; while (h.link.recv(&e2, &dd)) got2 += dd.rfind("V", 0) == 0; }
    }
    { std::string dd; Addr e2; while (h.link.recv(&e2, &dd)) got2 += dd.rfind("V", 0) == 0; }
    CHECK(got2 >= 300 && got2 <= 820);   // (one or two seconds' worth)
}

TEST(served_on_a_network_thread) {
    Copy h, j;
    h.name = "Host"; j.name = "Ann";
    const std::thread::id game = std::this_thread::get_id();
    h.link.set_threaded();
    j.link.set_threaded();
    open_host(h);
    open_join(j, h, 1);
    std::atomic<bool> run_net{true};
    std::thread net([&] { while (run_net) { h.link.pump(2); j.link.pump(2); } });
    std::map<Copy*, std::vector<std::string>> got;
    const auto poll = [&](int ms) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < end) {
            for (Copy* c : {&h, &j}) {
                std::uint32_t ip; std::uint16_t port; std::string d; Addr ep_;
                while (c->link.recv(&ep_, &d)) got[c].push_back(d);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    };
    poll(800);
    CHECK(j.confirmed == 1 && h.table.count(1));
    CHECK(h.table_thread == game);   // (the host's table callback ran here, from recv: never on the network thread)
    for (int k = 0; k < 20; ++k) {
        j.link.send(Addr::v4(0x7F000001u, h.link.port()), "to host " + std::to_string(k));
        h.link.send(Addr::v4(0x7F000001u, j.link.port()), "to joiner " + std::to_string(k));
        poll(100);
    }
    run_net = false;
    net.join();
    int to_host = 0, to_joiner = 0;
    for (const auto& d : got[&h]) to_host += d.rfind("to host", 0) == 0;
    for (const auto& d : got[&j]) to_joiner += d.rfind("to joiner", 0) == 0;
    CHECK(to_host == 20 && to_joiner == 20);
    const auto pj = h.link.pings();
    CHECK(!pj.empty() && pj[0].second > 0 && pj[0].second < 15);   // (acknowledged as they came, not at the 50 ms polls)
}

TEST(lan_candidate_only_behind_the_same_router) {
    Copy h, a, b, c;
    h.name = "Host"; a.name = "Ann"; b.name = "Bob"; c.name = "Cat";
    open_host(h);
    open_join(a, h, 1);
    open_join(b, h, 2);
    open_join(c, h, 3, nullptr, true, 0x7F000002u);
    run({&h, &a, &b, &c}, 500);
    CHECK(c.confirmed == 3);
    UdpSock game;
    CHECK(game.open(0));
    game.send(0x7F000001u, h.link.port(), a.link.game_registration(Addr::v4(0xC0A80105u, 47102)));
    run({&h, &a, &b, &c}, 300);
    CHECK(b.lan[1] == std::make_pair(0xC0A80105u, std::uint16_t(47102)));   // (behind the same router: its LAN address)
    CHECK(c.table.count(1) && (!c.lan.count(1) || c.lan[1].first == 0));    // (a stranger: the outside address only)
    CHECK(!h.lan.count(1));                                                  // (the hosting copy's own: none)
    Copy d;   // a newcomer behind the same router as a gets it in its first table; one elsewhere does not
    d.name = "Dee";
    open_join(d, h, 4);
    run({&h, &a, &b, &c, &d}, 400);
    CHECK(d.lan[1] == std::make_pair(0xC0A80105u, std::uint16_t(47102)));
}

// IPv6 step (d): a player's IPv6 candidate in the table -- a public one to every player, the loopback (a home network's
// rule: checks on one machine) only behind the same router; Teredo and link-local never; the host's own (index 0) the same
TEST(v6_candidates_in_the_table) {
    Copy h, a, b, c;
    h.name = "Host"; a.name = "Ann"; b.name = "Bob"; c.name = "Cat";
    open_host(h);
    open_join(a, h, 1);
    open_join(b, h, 2);
    open_join(c, h, 3, nullptr, true, 0x7F000002u);   // (another outside address)
    run({&h, &a, &b, &c}, 500);
    CHECK(c.confirmed == 3);
    Addr pub, loop, teredo, ll;
    CHECK(parse_addr("[2a02:752::5]:47102", 0, &pub) && parse_addr("[::1]:47102", 0, &loop) && parse_addr("[2001:0:4136::1]:47102", 0, &teredo) &&
          parse_addr("[fe80::1]:47102", 0, &ll));
    UdpSock game;
    CHECK(game.open(0));
    game.send(0x7F000001u, h.link.port(), a.link.game_registration(Addr(), pub));
    run({&h, &a, &b, &c}, 300);
    CHECK(b.v6.count(1) && b.v6[1] == pub && c.v6.count(1) && c.v6[1] == pub);   // (public: everyone)
    CHECK(h.v6.count(1) && h.v6[1] == pub);                                       // (the hosting copy's own game too)
    game.send(0x7F000001u, h.link.port(), a.link.game_registration(Addr(), loop));
    run({&h, &a, &b, &c}, 300);
    CHECK(b.v6.count(1) && b.v6[1] == loop && !c.v6.count(1));                   // (the loopback: the same router only)
    for (const Addr& bad : {teredo, ll}) {
        game.send(0x7F000001u, h.link.port(), a.link.game_registration(Addr(), bad));
        run({&h, &a, &b, &c}, 300);
        CHECK(!b.v6.count(1) && !c.v6.count(1));                                 // (tunnels, link-local: nobody)
    }
    h.link.set_own_game_v6(pub);   // the host's own game socket
    run({&h, &a, &b, &c}, 300);
    CHECK(a.v6.count(0) && a.v6[0] == pub && c.v6.count(0) && c.v6[0] == pub);
    h.link.set_own_game_v6(loop);
    run({&h, &a, &b, &c}, 300);
    CHECK(a.v6.count(0) && a.v6[0] == loop);   // (its link comes from the loopback: this side of the router)
    Copy d;                                    // a newcomer gets the host's in its first table
    d.name = "Dee";
    open_join(d, h, 4);
    run({&h, &a, &b, &c, &d}, 400);
    CHECK(d.v6.count(0) && d.v6[0] == loop);
}

TEST(game_socket_registration_and_relay) {
    Copy h, a, b;
    h.name = "Host"; a.name = "Ann"; b.name = "Bob";
    open_host(h);
    open_join(a, h, 1);
    open_join(b, h, 2);
    run({&h, &a, &b}, 400);
    UdpSock game;   // a's game socket (another port than its link)
    CHECK(game.open(0));
    const std::string reg = a.link.game_registration(Addr::v4(0x0A000005u, 40123));   // (netstep7: with its socket's own address)
    CHECK(!reg.empty() && reg[0] == 'g');
    game.send(0x7F000001u, h.link.port(), reg);
    run({&h, &a, &b}, 300);
    CHECK(b.table[1].second == game.port() && h.table[1].second == game.port());   // the others punch to a's game socket
    // netstep7: and its LAN candidate goes with it, sealed (the host reads it), into the tables of the players behind the
    // same outside address (here b: both on 127.0.0.1) -- not the hosting copy's own (see lan_candidate_only_behind_the_same_router)
    CHECK(b.lan[1] == std::make_pair(0x0A000005u, std::uint16_t(40123)) && !h.lan.count(1));
    std::string forged = a.link.game_registration();
    forged[1] = 2;   // as player 2: its seal is a's, not b's
    UdpSock other;
    CHECK(other.open(0));
    other.send(0x7F000001u, h.link.port(), forged);
    other.send(0x7F000001u, h.link.port(), reg);   // an old one again, from elsewhere
    run({&h, &a, &b}, 300);
    CHECK(b.table[1].second == game.port() && a.table[2].second != other.port());
    // the relay: a's datagram for b through the host's hub
    RelayHub hub(5, 100000);
    std::vector<std::pair<unsigned, std::string>> local;
    a.link.send(Addr::v4(0x7F000001u, h.link.port()), std::string("V") + char(2) + "sealed bytes");
    a.link.send(Addr::v4(0x7F000001u, h.link.port()), std::string("V") + char(0) + "for the host");
    std::map<Copy*, std::vector<std::string>> got;
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
    while (std::chrono::steady_clock::now() < end) {
        for (Copy* c : {&h, &a, &b}) c->link.tick();
        std::uint32_t ip; std::uint16_t port; std::string d; Addr ep_;
        while (h.link.recv(&ep_, &d)) hub.on_payload(h.link, ep_, d, 0, [&](unsigned f, std::string r) { local.emplace_back(f, r); });
        while (b.link.recv(&ep_, &d)) got[&b].push_back(d);
        while (a.link.recv(&ep_, &d)) got[&a].push_back(d);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(got[&b].size() == 1 && got[&b][0] == std::string("V") + char(1) + "sealed bytes");
    CHECK(local.size() == 1 && local[0].first == 1 && local[0].second == "for the host");
    CHECK(h.link.unreliable_sent() == 1 && b.link.unreliable_taken() == 1);   // (netstack: the hub passed it on as 'U')
    // the pair's limits: 5 a second here
    RelayHub lim(5, 1000);
    int ok = 0;
    for (int i = 0; i < 20; ++i) ok += lim.allow(1, 2, 10, 5000);
    CHECK(ok == 5 && lim.allow(2, 1, 10, 5000) && lim.allow(1, 2, 10, 6001));   // (another pair; the next second)
    CHECK(lim.allow(3, 4, 900, 7000) && !lim.allow(3, 4, 200, 7000) && lim.dropped() == 16);   // (bytes too)
}

// public games' NEARBY: the asker's link sends a signed 'W' to the LAN's beacon port; the host's beacon socket hands it to
// its link, which answers from the link's own socket; the asker takes it for 3 s (its nonce, a private address), with the
// game and a ping; an answer to another nonce is not taken
TEST(nearby_through_the_beacon) {
    Copy h;
    h.name = "Hosty";
    open_host(h);
    PlayerKey pk;
    make_key(&pk);
    LinkEnd asker;
    LinkEnd::Config c;
    c.host = true;
    c.key = &pk;
    std::vector<LinkEnd::Config::WhoAnswer> got;
    c.who = [&](const Addr& from, const LinkEnd::Config::WhoAnswer& w) { if (from.port == h.link.port()) got.push_back(w); };
    CHECK(asker.open(c));
    UdpSock beacon;
    CHECK(beacon.open(0));
    asker.probe_lan(0x7F000001u, beacon.port());
    for (int i = 0; i < 200 && got.empty(); ++i) {
        std::uint32_t ip; std::uint16_t port; std::string d; Addr ep_;
        while (beacon.recv(&ip, &port, &d)) if (!d.empty() && d[0] == 'W') h.link.answer_who(Addr::v4(ip, port), d);
        h.link.tick();
        while (h.link.recv(&ep_, &d)) {}
        asker.tick();
        while (asker.recv(&ep_, &d)) {}
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(got.size() == 1 && got[0].key == h.key.pub && got[0].name == "Hosty");
}

// a probe of the host's address that was never answered (a friend's ping while it was away) must not
// keep NEARBY's answer from that address out: the asker's earlier probe gets no answer -- nothing listens there yet --
// then the host opens on that very port and answers the LAN ask; it is taken
TEST(a_stale_probe_does_not_block_the_lan_answer) {
    std::uint16_t port = 0;
    { UdpSock s; CHECK(s.open(0)); port = s.port(); }   // (a free port, closed again)
    PlayerKey pk;
    make_key(&pk);
    LinkEnd asker;
    LinkEnd::Config c;
    c.host = true;
    c.key = &pk;
    std::vector<LinkEnd::Config::WhoAnswer> got;
    c.who = [&](const Addr& from, const LinkEnd::Config::WhoAnswer& w) { if (from.port == port) got.push_back(w); };
    CHECK(asker.open(c));
    asker.probe(Addr::v4(0x7F000001u, port), true);   // (nobody there: never answered)
    for (int i = 0; i < 20; ++i) { asker.tick(); std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
    Copy h;
    h.name = "Hosty";
    make_key(&h.key);
    new_code_salt(&h.key);
    open_host(h, 1, 5, 0, 0, port);
    CHECK(h.link.port() == port);
    UdpSock beacon;
    CHECK(beacon.open(0));
    asker.probe_lan(0x7F000001u, beacon.port());
    for (int i = 0; i < 200 && got.empty(); ++i) {
        std::uint32_t ip; std::uint16_t bport; std::string d; Addr ep_;
        while (beacon.recv(&ip, &bport, &d)) if (!d.empty() && d[0] == 'W') h.link.answer_who(Addr::v4(ip, bport), d);
        h.link.tick();
        while (h.link.recv(&ep_, &d)) {}
        asker.tick();
        while (asker.recv(&ep_, &d)) {}
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(got.size() == 1 && got[0].lan && got[0].key == h.key.pub);
}

// mods (2026-12-12): a joiner with the host's online mod set joins; with another set (or none against a modded host) it is
// refused at its hello, told the host's mod names, never a player there
TEST(mod_sets_join_or_refused) {
    Copy h, same, other, plain;
    h.name = "Hosty";
    h.mods = 0xABCD;
    h.mod_names = "Fast handling, Faster cars";
    open_host(h);
    same.mods = 0xABCD;
    other.mods = 0x1111;
    open_join(same, h, 1);
    open_join(other, h, 2);
    open_join(plain, h, 3);
    run({&h, &same, &other, &plain}, 600);
    CHECK(same.confirmed == 1 && same.refused == "-");
    CHECK(other.confirmed == 0 && other.refused == "Fast handling, Faster cars");
    CHECK(plain.confirmed == 0 && plain.refused == "Fast handling, Faster cars");
    CHECK(h.link.keyed_peers() == 1);
}

// the waiting room's KICK: the host drops a player as a lost one (the lobby lets it go) and does not take its hellos again
// (2026-12-24) a hello refused while every index is in use leaves no entry behind: many new endpoints refused, the table
// stays at its players; one of them, once an index is free, gets in
TEST(a_refused_hello_leaves_no_entry) {
    Copy h, a, b;
    h.name = "Hosty";
    a.name = "Ann";
    b.name = "Bea";
    open_host(h, 1, 2);   // (two indices)
    open_join(a, h, 1);
    open_join(b, h, 2);
    run({&h, &a, &b}, 400);
    CHECK(h.link.keyed_peers() == 2 && h.link.peers_for_tests() == 2);
    std::vector<std::unique_ptr<Copy>> more;
    for (int i = 0; i < 6; ++i) {   // (six more players, each at its own endpoint: all refused)
        more.push_back(std::make_unique<Copy>());
        more.back()->name = "More" + std::to_string(i);
        open_join(*more.back(), h, 0);
    }
    std::vector<Copy*> all = {&h, &a, &b};
    for (auto& m : more) all.push_back(m.get());
    run(all, 600);
    CHECK(h.link.keyed_peers() == 2);
    CHECK(h.link.peers_for_tests() == 2);   // (no entry of a refused hello left)
    for (auto& m : more) CHECK(m->confirmed == 0);
    // an index free again (Bea put out): a refused one's next hello is taken
    CHECK(h.link.kick(b.key.pub));
    run(all, 1500);
    unsigned in = 0;
    for (auto& m : more) in += m->confirmed != 0;
    CHECK(in == 1 && h.link.keyed_peers() == 2 && h.link.peers_for_tests() == 2);
}

// (2026-12-24) a goodbye: the leaving player gone at once, as after kLostMs of silence; a host's tells its game is over
std::size_t said_count(const Copy& c, const std::string& t) {
    std::size_t n = 0;
    for (const auto& l : c.said) n += l.find(t) != std::string::npos;
    return n;
}
TEST(a_joiners_goodbye_drops_it_at_once) {
    Copy h, j;
    h.name = "Hosty";
    j.name = "Joe";
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    CHECK(h.link.keyed_peers() == 1);
    j.link.say_goodbye();
    j.link.close();
    run({&h}, 100);   // (not 10 s)
    CHECK(h.link.keyed_peers() == 0 && h.link.take_lost().size() == 1 && !h.table.count(1));
    CHECK(said_count(h, "gone (its goodbye)") == 1);
}
TEST(a_hosts_goodbye_ends_its_game_at_once) {
    Copy h, j;
    h.name = "Hosty";
    j.name = "Joe";
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    CHECK(j.link.host_confirmed() && !j.link.host_lost());
    h.link.set_no_new_game(true);
    h.link.say_goodbye();
    h.link.close();
    run({&j}, 100);
    CHECK(j.link.host_lost() && j.link.host_done());
}
// a host that left by its goodbye and opens its own lobby at once on the same port: its joiner, still racing, does not
// say hello to it again (her "host gone" kept), and is not in its new table
TEST(a_joiner_does_not_follow_its_host_after_its_goodbye) {
    Copy h, j;
    h.name = "Hosty";
    j.name = "Joe";
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    CHECK(j.link.host_confirmed());
    const std::uint16_t port = h.link.port();
    h.link.set_no_new_game(true);
    h.link.say_goodbye();
    h.link.close();
    h.table.clear();   // (the first link's table)
    open_host(h, 1, 5, 0, 0, port);   // (its own lobby: the same key, the same port)
    CHECK(h.link.port() == port);
    run({&h, &j}, 2000);   // (no hello within 2 s)
    CHECK(j.link.host_lost() && j.link.host_done() && !j.link.host_confirmed());
    CHECK(h.link.keyed_peers() == 0 && h.table.empty());
}
// a host silent after its "no new game" (its goodbyes lost): the same -- no hello to it again; silence alone (a stall, a
// network change): asked again, and taken by a host still there
TEST(after_game_over_silence_no_hello_silence_alone_asks_again) {
    for (const bool over : {true, false}) {
        Copy h, j;
        h.name = "Hosty";
        j.name = "Joe";
        open_host(h);
        open_join(j, h, 1);
        run({&h, &j}, 400);
        CHECK(j.link.host_confirmed());
        if (over) {
            h.link.set_no_new_game(true);
            run({&h, &j}, 300);
            CHECK(j.link.host_done());
        }
        const std::uint16_t port = h.link.port();
        h.link.close();   // (no goodbye)
        open_host(h, 1, 5, 0, 0, port);   // (a link on the same port that would take her)
        // (the joiner's silence runs out -- 10 s and its resends' tries; the host not turned meanwhile)
        for (int k = 0; k < 60 && !j.link.host_lost(); ++k) run({&j}, 500);
        CHECK(j.link.host_lost());
        run({&h, &j}, 2000);
        if (over) CHECK(h.link.keyed_peers() == 0 && !j.link.host_confirmed());
        else CHECK(h.link.keyed_peers() == 1 && j.link.host_confirmed());
    }
}

// a network change of the joiner's (its link closed and opened again, as platform_dirtysock's online_network_check does)
// after its host is gone: what it knew kept (carry_over) -- no hello to a host that said goodbye, its own lobby on the
// same port never taking it back; a host that was lost stays lost; a host that dies with the change counts as gone
// after kLostMs without an answer
namespace {
void network_change(Copy& j, const Copy& h, std::uint16_t host_port) {   // (as online_network_check does)
    const std::uint64_t asked = j.link.rehello_since();
    const bool had = j.link.host_confirmed() || j.link.host_lost() || asked;
    const bool lost = j.link.host_lost(), done = j.link.host_done(), stopped = j.link.hellos_stopped();
    j.link.close();
    open_join(j, h, 1, nullptr, false, 0, host_port);
    j.link.carry_over(had, lost, done, stopped, asked);
}
}  // namespace
TEST(a_network_change_keeps_a_host_that_left_gone) {
    Copy h, j;
    h.name = "Hosty";
    j.name = "Joe";
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    const std::uint16_t port = h.link.port();
    h.link.set_no_new_game(true);
    h.link.say_goodbye();
    h.link.close();
    run({&j}, 100);
    CHECK(j.link.host_lost() && j.link.hellos_stopped());
    h.table.clear();
    open_host(h, 1, 5, 0, 0, port);   // (its own lobby on the same port)
    network_change(j, h, port);
    CHECK(j.link.host_lost() && j.link.host_done() && j.link.hellos_stopped());
    run({&h, &j}, 2000);
    CHECK(h.link.keyed_peers() == 0 && j.link.host_lost() && !j.link.host_confirmed());
}
// two changes in a row (the network gone, then back at a new address) with the host silent: gone 10 s after the first,
// not 10 s after the second; and a host still there whose game is over says so again to a joiner back after a change
TEST(two_network_changes_count_from_the_first) {
    Copy h, j;
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    const std::uint16_t port = h.link.port();
    h.link.close();
    const auto first = std::chrono::steady_clock::now();
    network_change(j, h, port);
    run({&j}, 3000);
    network_change(j, h, port);
    CHECK(!j.link.host_lost());
    while (!j.link.host_lost() && std::chrono::steady_clock::now() - first < std::chrono::milliseconds(ReliableChannel::kLostMs + 4000)) run({&j}, 200);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - first).count();
    CHECK(j.link.host_lost() && took < static_cast<long long>(ReliableChannel::kLostMs) + 1500);
}
TEST(a_live_hosts_game_over_comes_back_after_a_change) {
    Copy h, j;
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    h.link.set_no_new_game(true);
    run({&h, &j}, 300);
    CHECK(j.link.host_done());
    network_change(j, h, h.link.port());   // (the host there: her hello answered, its "no new game" told again)
    run({&h, &j}, 800);
    CHECK(j.link.host_confirmed() && j.link.host_done());
}
TEST(a_network_change_after_silence_or_with_a_dying_host_ends_gone) {
    {   // (lost before the change: still lost at once after it)
        Copy h, j;
        open_host(h);
        open_join(j, h, 1);
        run({&h, &j}, 400);
        const std::uint16_t port = h.link.port();
        h.link.close();
        for (int k = 0; k < 60 && !j.link.host_lost(); ++k) run({&j}, 500);
        CHECK(j.link.host_lost());
        network_change(j, h, port);
        CHECK(j.link.host_lost());
        run({&j}, 1000);
        CHECK(j.link.host_lost());
    }
    {   // (the host there at the change, gone with it: no answer for kLostMs -- gone, never "waiting" for ever)
        Copy h, j;
        open_host(h);
        open_join(j, h, 1);
        run({&h, &j}, 400);
        const std::uint16_t port = h.link.port();
        h.link.close();
        network_change(j, h, port);
        CHECK(!j.link.host_lost());
        run({&j}, static_cast<int>(ReliableChannel::kLostMs) + 1000);
        CHECK(j.link.host_lost() && !j.link.host_confirmed());
    }
}

// the same player back at once (its leave, then a new hello within a second): taken as before
TEST(a_quick_return_after_a_goodbye_gets_in) {
    Copy h, j;
    h.name = "Hosty";
    j.name = "Joe";
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    j.link.say_goodbye();
    j.link.close();
    open_join(j, h, 1, nullptr, false);   // (the same key, a new session)
    run({&h, &j}, 600);
    CHECK(j.confirmed == 1 && h.link.keyed_peers() == 1);
}
// a network change (the link closed and opened again, no goodbye): nobody dropped, the same index kept
TEST(a_network_change_drops_nobody) {
    Copy h, j;
    h.name = "Hosty";
    j.name = "Joe";
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    j.link.close();
    open_join(j, h, 1, nullptr, false);
    run({&h, &j}, 600);
    CHECK(j.confirmed == 1 && said_count(h, "its goodbye") == 0);   // (its index kept: the same player back)
    CHECK(said_count(h, "came back from") == 1);   // (its old session retired as before, not dropped by a goodbye)
}
// through a relay (one endpoint for the host to see): an old session's goodbye replayed into the new session, and an
// unsealed one, end nothing
TEST(a_replayed_or_unsealed_goodbye_ends_nothing) {
    Copy h, j;
    h.name = "Hosty";
    j.name = "Joe";
    open_host(h);
    UdpSock relay;
    CHECK(relay.open(0));
    std::uint16_t jport = 0;
    std::vector<std::string> from_j;   // (what the joiner sent through the relay)
    const auto pump = [&](int ms, bool record) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < end) {
            for (Copy* c : {&h, &j}) {
                c->link.tick();
                Addr e; std::string d;
                while (c->link.recv(&e, &d)) {}
            }
            std::uint32_t ip; std::uint16_t port; std::string d;
            while (relay.recv(&ip, &port, &d)) {
                if (port == h.link.port()) { if (jport) relay.send(0x7F000001u, jport, d); }
                else { jport = port; if (record) from_j.push_back(d); relay.send(0x7F000001u, h.link.port(), d); }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    open_join(j, h, 1, nullptr, true, 0, relay.port());
    pump(400, false);
    CHECK(j.confirmed == 1 && h.link.keyed_peers() == 1);
    from_j.clear();
    j.link.say_goodbye();   // (recorded on its way)
    pump(100, true);
    CHECK(h.link.keyed_peers() == 0 && from_j.size() >= 2);
    const std::vector<std::string> bye = from_j;
    j.link.close();
    open_join(j, h, 1, nullptr, false, 0, relay.port());   // (back at once, at the same endpoint for the host)
    pump(600, false);
    CHECK(j.confirmed == 1 && h.link.keyed_peers() == 1);
    for (const auto& d : bye) relay.send(0x7F000001u, h.link.port(), d);   // (the old session's goodbye again)
    relay.send(0x7F000001u, h.link.port(), std::string("B\x01", 2));   // (and an unsealed one)
    pump(200, false);
    CHECK(h.link.keyed_peers() == 1);
    CHECK(said_count(h, "its goodbye") == 1);   // (the first, real one only)
}

TEST(host_kicks_a_player) {
    Copy h, j;
    h.name = "Hosty";
    j.name = "Joe";
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    CHECK(j.confirmed == 1 && h.link.keyed_peers() == 1);
    CHECK(h.link.kick(j.key.pub) && !h.link.kick(j.key.pub));
    CHECK(h.link.take_lost().size() == 1 && h.link.keyed_peers() == 0 && !h.table.count(1));
    run({&h, &j}, 1500);   // (the joiner says hello again: not taken)
    CHECK(h.link.keyed_peers() == 0);
}

// a kick holds for its game only -- the host's invite lifts it (forgive), and so does the game's end
// ("no new game": its next game takes the kicked player's hellos again); until then the hellos are not taken
TEST(a_kick_holds_for_its_game_only) {
    Copy h, j;
    h.name = "Hosty";
    j.name = "Joe";
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    // (a kicked player's copy leaves; joining again is a new link with the same key -- as an invite's Yes or a search)
    const auto join_again = [&] { j.link.close(); open_join(j, h, 1, nullptr, false); run({&h, &j}, 2500); };
    CHECK(h.link.kick(j.key.pub));
    h.link.take_lost();
    join_again();
    CHECK(h.link.keyed_peers() == 0);   // (kicked: not taken)
    h.link.forgive(j.key.pub);          // (the host invites Joe)
    join_again();
    CHECK(h.link.keyed_peers() == 1);
    CHECK(h.link.kick(j.key.pub));
    h.link.take_lost();
    join_again();
    CHECK(h.link.keyed_peers() == 0);
    h.link.set_no_new_game(true);       // (the host's game over, back to its hub)
    h.link.set_no_new_game(false);      // (its next game)
    join_again();
    CHECK(h.link.keyed_peers() == 1);
}

// after a race: the host going to its hub tells its players "this game is over, no new one" -- taken only from the
// keyed host, as exactly that message; cleared when the link opens again
TEST(the_hosts_game_over_ends_only_from_the_host) {
    Copy h, a, b;
    h.name = "Hosty"; a.name = "Ann"; b.name = "Bob";
    open_host(h);
    open_join(a, h, 1);
    open_join(b, h, 1);
    run({&h, &a, &b}, 400);
    CHECK(a.confirmed && b.confirmed && !a.link.host_done() && !b.link.host_done());
    const Addr hep = Addr::v4(0x7F000001u, h.link.port()), aep = Addr::v4(0x7F000001u, a.link.port());
    const std::string over(LinkEnd::kGameOver, LinkEnd::kGameOverSize);
    // (another player's: a joiner's to the host, and the host's message with the wrong length -- neither taken)
    b.link.send(hep, over);
    h.link.send(aep, over + std::string(1, '\0'));
    h.link.send(aep, over.substr(0, 1));
    std::map<Copy*, std::vector<std::string>> got;
    run({&h, &a, &b}, 300, &got);
    CHECK(!a.link.host_done() && !b.link.host_done() && !h.link.host_done());
    CHECK(got[&a].size() == 2);   // (the wrong lengths: ordinary payloads, as before)
    CHECK(got[&h].empty());       // (a joiner's game over: the host takes it from nobody)
    // (a stranger's copy, not keyed with Ann: dropped by the link before any payload)
    Copy s;
    s.name = "Stranger";
    open_host(s);
    s.link.send(aep, over);
    run({&h, &a, &b, &s}, 300);
    CHECK(!a.link.host_done());
    // (the host's state: every keyed player told, once; not a payload)
    got.clear();
    const auto told = [&h] { std::size_t n = 0; for (const auto& l : h.said) n += l.find("this game is over, no new one: told to") != std::string::npos; return n; };
    h.link.set_no_new_game(true);
    h.link.set_no_new_game(true);   // (set twice: sent once)
    run({&h, &a, &b}, 300, &got);
    CHECK(a.link.host_done() && b.link.host_done() && got[&a].empty() && got[&b].empty() && told() == 1 && h.link.no_new_game());
    // (the link opened again: cleared on the joiner -- and told again after its new welcome, the state still set)
    a.link.close();
    open_join(a, h, 1, nullptr, false);
    CHECK(!a.link.host_done());
    run({&h, &a, &b}, 600);
    CHECK(a.link.host_confirmed() && a.link.host_done() && b.link.host_done());
    // (a player keyed while the state is set: told at its welcome)
    Copy c;
    c.name = "Cat";
    open_join(c, h, 1);
    run({&h, &a, &b, &c}, 600);
    CHECK(c.link.host_confirmed() && c.link.host_done());
    // (a new game: the state cleared; a player keyed after it is not told)
    h.link.set_no_new_game(false);
    CHECK(!h.link.no_new_game());
    Copy d;
    d.name = "Dot";
    open_join(d, h, 1);
    run({&h, &a, &b, &c, &d}, 600);
    CHECK(d.link.host_confirmed() && !d.link.host_done());
    b.link.clear_host_done();
    CHECK(!b.link.host_done());
    // (a joiner's own set: nothing -- only a host has the state)
    a.link.set_no_new_game(true);
    CHECK(!a.link.no_new_game());
}

// rendezvous: a host behind a router that drops a stranger's first datagram (the link sim's "cone") does not answer a
// joiner's probe; once the host has probed the joiner back (the rendezvous key gave it the joiner's endpoint), the joiner's
// next probe gets in and is answered
TEST(rendezvous_through_a_cone_router) {
    Copy h;
    h.name = "Hosty";
    h.sim = "cone";
    open_host(h);
    PlayerKey pk;
    make_key(&pk);
    LinkEnd joiner;
    LinkEnd::Config c;
    c.host = true;
    c.key = &pk;
    std::vector<Key32> who;
    c.who = [&](const Addr& from, const LinkEnd::Config::WhoAnswer& w) { if (from.port == h.link.port()) who.push_back(w.key); };
    CHECK(joiner.open(c));
    auto turn = [&](int ms) {
        for (int k = 0; k < ms / 2; ++k) {
            std::uint32_t ip; std::uint16_t port; std::string d; Addr ep_;
            h.link.tick();
            while (h.link.recv(&ep_, &d)) {}
            joiner.tick();
            while (joiner.recv(&ep_, &d)) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    joiner.probe(Addr::v4(0x7F000001u, h.link.port()));
    turn(300);
    CHECK(who.empty());                                   // (dropped by the host's router)
    h.link.probe(Addr::v4(0x7F000001u, joiner.port()), true);       // the host probes the joiner back
    turn(300);
    joiner.probe(Addr::v4(0x7F000001u, h.link.port()));             // the joiner's next probe
    turn(300);
    CHECK(who.size() == 1 && who[0] == h.key.pub);
}

// netstack (2026-12-13): unreliable datagrams ('U', wire 2). Each side says its wire version after the handshake; a
// payload then goes once, sealed, in any order: doubled on the way it is taken once; lost it is not sent again (the
// channel's resends do not move); delayed out of order every one is taken. Before the handshake (or to a copy from before
// 'U') send_unreliable goes by the channel
std::vector<std::string> unreliable_round(const std::string& sim, int n, Copy& h, Copy& j) {
    h.name = "Host"; j.name = "Ann"; h.sim = sim;
    open_host(h);
    open_join(j, h, 1);
    run({&h, &j}, 400);
    std::vector<std::string> got;
    const std::uint64_t sent0 = j.link.peer(Addr::v4(0x7F000001u, h.link.port()))->ch.counts().sent;
    for (int i = 0; i < n; ++i) {
        CHECK(j.link.send_unreliable(Addr::v4(0x7F000001u, h.link.port()), std::string("V") + char(0) + "datagram " + std::to_string(i)));
        h.link.tick();
        std::uint32_t ip; std::uint16_t port; std::string d; Addr ep_;
        while (h.link.recv(&ep_, &d)) got.push_back(d);
    }
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(600);
    while (std::chrono::steady_clock::now() < end) {
        for (Copy* c : {&h, &j}) c->link.tick();
        std::uint32_t ip; std::uint16_t port; std::string d; Addr ep_;
        while (h.link.recv(&ep_, &d)) got.push_back(d);
        while (j.link.recv(&ep_, &d)) {}
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(j.link.unreliable_sent() == static_cast<std::uint64_t>(n));
    // (none of them went by the channel: its own packets in that time, keepalives, are a handful)
    CHECK(j.link.peer(Addr::v4(0x7F000001u, h.link.port()))->ch.counts().sent - sent0 < 5);
    return got;
}
TEST(unreliable_datagrams) {
    {   // doubled: each taken once
        Copy h, j;
        const std::vector<std::string> got = unreliable_round("dup=100", 50, h, j);
        CHECK(got.size() == 50 && h.link.unreliable_taken() == 50);   // (the doubles: refused by the envelope's window)
        std::set<std::string> once(got.begin(), got.end());
        CHECK(once.size() == 50);
    }
    {   // lost: some never come, none comes twice
        Copy h, j;
        const std::vector<std::string> got = unreliable_round("loss=50,seed=3", 100, h, j);
        CHECK(got.size() > 10 && got.size() < 90 && std::set<std::string>(got.begin(), got.end()).size() == got.size());
    }
    {   // delayed out of order: every one taken (the window takes an older one it has not seen)
        Copy h, j;
        const std::vector<std::string> got = unreliable_round("delay=40,jitter=35,seed=5", 40, h, j);
        CHECK(got.size() == 40);
        bool reordered = false;
        for (std::size_t i = 1; i < got.size(); ++i) reordered = reordered || got[i] < got[i - 1];
        CHECK(reordered);
    }
    {   // before the handshake: by the channel (and so delivered once it is keyed)
        Copy h, j;
        h.name = "Host"; j.name = "Ann";
        open_host(h);
        open_join(j, h, 1);
        CHECK(!j.link.send_unreliable(Addr::v4(0x7F000001u, h.link.port()), std::string("V") + char(0) + "early"));
        std::map<Copy*, std::vector<std::string>> got;
        run({&h, &j}, 600, &got);
        CHECK(got[&h].size() == 1 && got[&h][0] == std::string("V") + char(0) + "early" && j.link.unreliable_sent() == 0);
    }
}

TEST_MAIN("one end of the link (src/native/link_end)")
