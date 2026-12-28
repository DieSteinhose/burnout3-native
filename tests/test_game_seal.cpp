// online M8 review (src/native/game_seal): the game's datagrams between players. A table address that never proves
// itself gets no game traffic, only rate-limited probes; a pair proves itself and its datagrams open; forged, foreign,
// replayed, reflected and misaddressed ones are dropped; both saying hello at once; a copy that comes back
#include "game_seal.h"
#include "test.h"

#include <chrono>
#include <set>

#include <algorithm>
#include <functional>

using namespace b3native::online;

namespace {
struct Copy {
    PlayerKey key;
    GameSeal seal;
    unsigned index;
    std::uint16_t port;
    std::vector<std::string> got;
};
constexpr std::uint32_t kIp = 0x7F000001u;
Addr A(std::uint32_t ip, std::uint16_t port) { return Addr::v4(ip, port); }
Addr V6(std::uint16_t port) { Addr a; parse_addr("::1", 0, &a); a.port = port; return a; }   // (IPv6 step d: the loopback)
void table(std::vector<Copy*> cs) {
    for (Copy* c : cs) {
        c->seal.set_me(&c->key, c->index);
        for (Copy* o : cs) if (o != c) c->seal.set_peer(o->index, A(kIp, o->port), o->key.pub);
    }
}
// datagrams delivered to whichever copy has that port (none: lost), answers delivered in turn
int deliver(std::vector<Copy*> cs, std::vector<GameSeal::Out> first, std::uint16_t from_port, std::uint64_t now) {
    int n = 0;
    std::vector<std::pair<GameSeal::Out, std::uint16_t>> q;   // (each datagram with its sender's port: finding 2's echoes
    for (auto& o : first) q.emplace_back(o, from_port);       //  interleave with the sender's own datagrams)
    while (!q.empty() && n < 100) {
        const auto [o, sender] = q.front();
        q.erase(q.begin());
        ++n;
        for (Copy* c : cs) {
            if (c->port != o.ep.port) continue;
            unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
            // (from the sender's address of the datagram's family: IPv6 step d)
            const Addr src = o.ep.is_v4() ? A(kIp, sender) : V6(sender);
            if (c->seal.receive(src, o.data, now, &f, &pl, &rep)) c->got.push_back(std::to_string(f) + ":" + pl);
            for (auto& r : rep) q.emplace_back(r, c->port);
        }
    }
    return n;
}
}  // namespace

TEST(unproven_address_gets_no_game_traffic) {
    Copy a{{}, {}, 1, 50001, {}};
    make_key(&a.key);
    PlayerKey victim;
    make_key(&victim);
    a.seal.set_me(&a.key, 1);
    a.seal.set_peer(2, A(0x0A000063u, 9999), victim.pub);   // a table entry pointing at a third party that never answers
    std::size_t sent = 0, probes = 0;
    for (std::uint64_t t = 0; t < 20000; t += 16) {      // 20 s of a game sending each frame
        for (const auto& o : a.seal.send(2, std::string(400, 'x'), t)) {
            sent += o.data.size();
            probes += o.data[0] == 'Q';
            CHECK(o.data[0] == 'Q');                      // nothing but probes
        }
    }
    CHECK(probes <= GameSeal::kFastProbes + 20000 / GameSeal::kSlowProbeMs + 1 && probes >= 8);
    CHECK(sent < 3000 && !a.seal.proven(2));             // about 2 KB in 20 s, not 400 bytes a frame
}

TEST(a_pair_proves_itself) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    deliver({&a, &b}, a.seal.send(2, "first", 0), a.port, 0);   // a probe; b answers; a is proven
    CHECK(a.seal.proven(2) && b.seal.proven(1) && b.got.empty());   // (the first payload was held back)
    deliver({&a, &b}, a.seal.send(2, "race update", 10), a.port, 10);
    deliver({&a, &b}, b.seal.send(1, "and back", 10), b.port, 10);
    CHECK(b.got.size() == 1 && b.got[0] == "1:race update" && a.got.size() == 1 && a.got[0] == "2:and back");
}

TEST(forged_and_foreign_dropped) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}}, eve{{}, {}, 1, 50003, {}};
    make_key(&a.key); make_key(&b.key); make_key(&eve.key);
    table({&a, &b});
    deliver({&a, &b}, a.seal.send(2, "x", 0), a.port, 0);
    const auto good = a.seal.send(2, "real", 20);
    unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
    std::string bad = good[0].data;
    bad[14] ^= 1;   // a changed payload byte
    CHECK(!b.seal.receive(A(kIp, a.port), bad, 20, &f, &pl, &rep));
    CHECK(!b.seal.receive(A(kIp, 50999), good[0].data, 20, &f, &pl, &rep));   // the right bytes from another endpoint
    CHECK(b.seal.receive(A(kIp, a.port), good[0].data, 20, &f, &pl, &rep) && pl == "real");
    CHECK(!b.seal.receive(A(kIp, a.port), good[0].data, 21, &f, &pl, &rep));   // the same again: a replay
    CHECK(!a.seal.receive(A(kIp, b.port), good[0].data, 21, &f, &pl, &rep));   // a's own sent back to it
    // eve, with its own key, says hello as player 1 from player 1's endpoint: the table's key for 1 is not hers
    eve.seal.set_me(&eve.key, 1);
    eve.seal.set_peer(2, A(kIp, b.port), b.key.pub);
    const auto probe = eve.seal.send(2, "x", 30);
    CHECK(!probe.empty() && !b.seal.receive(A(kIp, a.port), probe[0].data, 400, &f, &pl, &rep) && rep.empty());
    // a raw datagram, as the game's own before this: dropped
    CHECK(!b.seal.receive(A(kIp, a.port), std::string("\x01\x02raw game bytes", 16), 40, &f, &pl, &rep));
    // older ones within the window are taken once, out of order
    std::vector<std::string> later;
    for (int i = 0; i < 5; ++i) later.push_back(a.seal.send(2, "n" + std::to_string(i), 50)[0].data);
    CHECK(b.seal.receive(A(kIp, a.port), later[4], 50, &f, &pl, &rep) && b.seal.receive(A(kIp, a.port), later[1], 50, &f, &pl, &rep) &&
          !b.seal.receive(A(kIp, a.port), later[1], 50, &f, &pl, &rep));
    CHECK(b.seal.counts().refused >= 6);
}

TEST(both_say_hello_and_one_comes_back) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 3, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    const auto ha = a.seal.send(3, "x", 0), hb = b.seal.send(1, "y", 0);   // both at once
    deliver({&a, &b}, hb, b.port, 1);
    deliver({&a, &b}, ha, a.port, 1);
    CHECK(a.seal.proven(3) && b.seal.proven(1));
    deliver({&a, &b}, a.seal.send(3, "after", 300), a.port, 300);
    CHECK(!b.got.empty() && b.got.back() == "1:after");
    // b comes back (a new copy, the same key): it says hello again; a takes it
    Copy b2{{}, {}, 3, 50002, {}};
    b2.key = b.key;
    table({&a, &b2});
    a.seal.set_peer(3, A(kIp, b2.port), b2.key.pub);   // (unchanged: a keeps its old pair key until b2's hello)
    deliver({&a, &b2}, b2.seal.send(1, "z", 1000), b2.port, 1000);
    deliver({&a, &b2}, b2.seal.send(1, "back again", 1010), b2.port, 1010);
    CHECK(!a.got.empty() && a.got.back() == "3:back again");
}

// a player behind a router: its datagrams come from another port of its address than the table's; its signed hello
// teaches the real one (and the answer goes there); another address cannot
TEST(a_port_learnt_from_a_signed_hello) {
    Copy a{{}, {}, 0, 50001, {}}, b{{}, {}, 1, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    auto hb = b.seal.send(0, "x", 0);   // b's hello leaves from port 61000 (its router's), not 50002
    unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
    CHECK(!a.seal.receive(A(0x0A000009u, 61000), hb[0].data, 1, &f, &pl, &rep) && rep.empty());   // another address: refused
    CHECK(!a.seal.receive(A(kIp, 61000), hb[0].data, 2, &f, &pl, &rep) && rep.size() == 1 && rep[0].ep.port == 61000);   // answered there
    std::vector<GameSeal::Out> rep2;
    CHECK(!b.seal.receive(A(kIp, a.port), rep[0].data, 3, &f, &pl, &rep2) && b.seal.proven(0) && a.seal.proven(1));
    const auto g = b.seal.send(0, "through the router", 4);
    CHECK(a.seal.receive(A(kIp, 61000), g[0].data, 5, &f, &pl, &rep) && pl == "through the router");
    // (finding 2: from the table's old port too -- the pair's key proves it -- but a's datagrams stay where b proved itself)
    rep.clear();
    CHECK(a.seal.receive(A(kIp, 50002), b.seal.send(0, "old port", 6)[0].data, 6, &f, &pl, &rep) && pl == "old port");
    CHECK(rep.empty());   // (no better than where they go, which is not quiet: not even challenged)
    const auto back = a.seal.send(1, "to b", 7);
    CHECK(back.size() == 1 && back[0].ep.port == 61000);   // a sends to where b really is
}

// netstep7: LAN candidates. Two players behind one router: the table's addresses (their router's outside, no
// hairpin) never answer; their LAN addresses (the table's netstep7 field) do: proven there, the datagrams go there; a
// table refresh with the same outside address keeps the pair; another LAN address sends it back to the table's
TEST(lan_candidate_proves_itself) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    a.seal.set_me(&a.key, 1);
    b.seal.set_me(&b.key, 2);
    a.seal.set_peer(2, A(0x0A000063u, 9999), b.key.pub);   // (the outside addresses: nobody there)
    b.seal.set_peer(1, A(0x0A000064u, 9998), a.key.pub);
    a.seal.set_lan(2, A(kIp, b.port));
    b.seal.set_lan(1, A(kIp, a.port));
    deliver({&a, &b}, a.seal.send(2, "first", 0), a.port, 0);
    CHECK(a.seal.proven(2) && b.seal.proven(1) && a.seal.counts().lan_found + b.seal.counts().lan_found >= 1);
    deliver({&a, &b}, a.seal.send(2, "race", 10), a.port, 10);
    deliver({&a, &b}, b.seal.send(1, "back", 10), b.port, 10);
    CHECK(b.got.size() == 1 && b.got[0] == "1:race" && a.got.size() == 1 && a.got[0] == "2:back");
    a.seal.set_peer(2, A(0x0A000063u, 9999), b.key.pub);   // (the table again, the same: kept)
    CHECK(a.seal.proven(2));
    deliver({&a, &b}, a.seal.send(2, "again", 20), a.port, 20);
    CHECK(b.got.size() == 2);
    a.seal.set_lan(2, A(kIp, 50009));   // (another LAN address: back to the table's, proven again)
    CHECK(!a.seal.proven(2));
}

// IPv6 step (d): the IPv6 candidate. The table's addresses (IPv4, behind routers that never answer) are dead; each side's
// IPv6 candidate answers: proven there, the datagrams go over IPv6; a stranger's IPv6 address is refused; another IPv6
// candidate sends the pair back to the table's, proven again
TEST(v6_candidate_proves_itself) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    a.seal.set_me(&a.key, 1);
    b.seal.set_me(&b.key, 2);
    a.seal.set_peer(2, A(0x0A000063u, 9999), b.key.pub);
    b.seal.set_peer(1, A(0x0A000064u, 9998), a.key.pub);
    a.seal.set_v6(2, V6(b.port));
    b.seal.set_v6(1, V6(a.port));
    const auto first = a.seal.send(2, "first", 0);
    bool v6_probe = false;
    for (const auto& o : first) v6_probe |= !o.ep.is_v4() && o.ep.port == b.port;
    CHECK(v6_probe);
    deliver({&a, &b}, first, a.port, 0);
    CHECK(a.seal.proven(2) && b.seal.proven(1) && a.seal.counts().v6_found + b.seal.counts().v6_found >= 1);
    const auto race = a.seal.send(2, "race", 10);
    CHECK(race.size() == 1 && !race[0].ep.is_v4() && race[0].ep.port == b.port);   // (over IPv6 now)
    deliver({&a, &b}, race, a.port, 10);
    deliver({&a, &b}, b.seal.send(1, "back", 10), b.port, 10);
    CHECK(b.got.size() == 1 && b.got[0] == "1:race" && a.got.size() == 1 && a.got[0] == "2:back");
    unsigned f; std::string pl; std::vector<GameSeal::Out> rep;   // a stranger's IPv6 address: refused
    CHECK(!b.seal.receive(V6(50999), a.seal.send(2, "x", 11)[0].data, 11, &f, &pl, &rep));
    a.seal.set_v6(2, V6(50009));   // (another IPv6 candidate: back to the table's, proven again)
    CHECK(!a.seal.proven(2));
}

// IPv6 step (e): IPv6 preferred. A pair proven over IPv4 that then learns each other's IPv6 candidate keeps its key and
// its datagrams, tries IPv6 alongside (one a kV6TryMs), and both sides move there once it works; a pair without one
// never tries
TEST(v6_preferred_once_it_works) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    deliver({&a, &b}, a.seal.send(2, "first", 0), a.port, 0);
    CHECK(a.seal.proven(2) && b.seal.proven(1) && a.seal.endpoint(2).is_v4());
    deliver({&a, &b}, a.seal.send(2, "v4", 10), a.port, 10);
    CHECK(a.seal.counts().v6_tries == 0 && b.got.size() == 1);   // (no candidate: no tries)
    a.seal.set_v6(2, V6(b.port));
    b.seal.set_v6(1, V6(a.port));
    CHECK(a.seal.proven(2) && b.seal.proven(1));   // (the pair kept)
    for (std::uint64_t t = 100; t < 3000; t += 100) {
        deliver({&a, &b}, a.seal.send(2, "a" + std::to_string(t), t), a.port, t);
        deliver({&a, &b}, b.seal.send(1, "b" + std::to_string(t), t), b.port, t);
    }
    CHECK(!a.seal.endpoint(2).is_v4() && !b.seal.endpoint(1).is_v4() && a.seal.counts().v6_found + b.seal.counts().v6_found >= 1);
    const auto now6 = a.seal.send(2, "over six", 3000);
    CHECK(now6.size() == 1 && !now6[0].ep.is_v4());   // (no more tries: it is there)
    deliver({&a, &b}, now6, a.port, 3000);
    // every payload once (the tries' duplicates dropped by the counter window)
    std::set<std::string> seen(b.got.begin(), b.got.end());
    CHECK(seen.size() == b.got.size() && !b.got.empty() && b.got.back() == "1:over six" && b.got.size() == 2 + 29);
    // finding 2: the IPv6 path stays (no flip-flop back to the IPv4 one that also works)
    for (std::uint64_t t = 3100; t < 4000; t += 100) {
        deliver({&a, &b}, a.seal.send(2, "a", t), a.port, t);
        deliver({&a, &b}, b.seal.send(1, "b", t), b.port, t);
    }
    CHECK(!a.seal.endpoint(2).is_v4() && !b.seal.endpoint(1).is_v4());
}

// IPv6 step (e): a pair on the relay (IPv4 shut both ways between the two routers) that learns IPv6 candidates leaves
// the relay for IPv6 (no router mapping needed), the game's datagrams coming all along
TEST(relay_to_v6) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    std::uint64_t now = 0;
    std::size_t got_a = 0, got_b = 0;
    std::function<void(Copy&, Copy&, const std::vector<GameSeal::Out>&)> route = [&](Copy& from, Copy& to, const std::vector<GameSeal::Out>& q) {
        for (const auto& o : q) {
            unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
            bool ok;
            if (o.relay) ok = to.seal.receive_relayed(from.index, o.data, now, &f, &pl, &rep);
            else if (o.ep.is_v4()) continue;   // (IPv4 shut: lost)
            else ok = to.seal.receive(V6(from.port), o.data, now, &f, &pl, &rep);
            if (ok && !pl.empty()) ++(&to == &a ? got_a : got_b);
            if (!rep.empty()) route(to, from, rep);
        }
    };
    const auto run = [&](std::uint64_t until) {
        for (; now < until; now += 16) {
            route(a, b, a.seal.send(2, "a", now));
            route(b, a, b.seal.send(1, "b", now));
        }
    };
    run(6000);
    CHECK(a.seal.relayed(2) && b.seal.relayed(1));
    const std::size_t ga = got_a, gb = got_b;
    a.seal.set_v6(2, V6(b.port));
    b.seal.set_v6(1, V6(a.port));
    run(6000 + 3 * GameSeal::kV6TryMs);
    CHECK(!a.seal.relayed(2) && !b.seal.relayed(1) && !a.seal.endpoint(2).is_v4() && !b.seal.endpoint(1).is_v4());
    CHECK(got_a - ga > 150 && got_b - gb > 150);   // (the game's datagrams all along: ~187 a side in 3 s)
}

// finding 2 (review: a path that worked one way only blacked out the pair): a's IPv6 candidate reaches a (b hears a over
// IPv6), but b's datagrams to a's IPv6 address never arrive (a's firewall). b keeps sending where a proved itself (the
// table's IPv4); a's challenges over IPv6 are never answered, so nothing moves; every datagram arrives both ways
TEST(one_way_path_never_taken) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    deliver({&a, &b}, a.seal.send(2, "first", 0), a.port, 0);
    CHECK(a.seal.proven(2) && b.seal.proven(1));
    a.seal.set_v6(2, V6(b.port));
    b.seal.set_v6(1, V6(a.port));
    std::size_t to_a = 0, to_b = 0;
    std::uint64_t now = 0;
    // the network: everything gets through except IPv6 datagrams to a
    std::function<void(Copy&, Copy&, const std::vector<GameSeal::Out>&)> route = [&](Copy& from, Copy& to, const std::vector<GameSeal::Out>& q) {
        for (const auto& o : q) {
            if (!o.ep.is_v4() && &to == &a) continue;   // (a's IPv6 firewall)
            unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
            const Addr src = o.ep.is_v4() ? A(kIp, from.port) : V6(from.port);
            if (to.seal.receive(src, o.data, now, &f, &pl, &rep) && !pl.empty()) ++(&to == &a ? to_a : to_b);
            if (!rep.empty()) route(to, from, rep);
        }
    };
    for (now = 100; now < 5000; now += 16) {
        route(a, b, a.seal.send(2, "a", now));
        route(b, a, b.seal.send(1, "b", now));
    }
    CHECK(b.seal.endpoint(1).is_v4() && to_a > 300 && to_b > 300);   // (b's datagrams stay on the way that reaches a)
}

// finding 7: 50 sealed datagrams in a row that do not open (the other copy has another key: it came back) prove the pair
// again -- from the table's address, its LAN and IPv6 candidates kept (they were dropped: the proof again could only go
// where the last datagrams went)
TEST(rekey_keeps_the_candidates) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    a.seal.set_me(&a.key, 1);
    b.seal.set_me(&b.key, 2);
    a.seal.set_peer(2, A(0x0A000063u, 9999), b.key.pub);   // (the outside address: nobody there)
    b.seal.set_peer(1, A(0x0A000064u, 9998), a.key.pub);
    a.seal.set_lan(2, A(kIp, b.port));
    b.seal.set_lan(1, A(kIp, a.port));
    a.seal.set_v6(2, V6(50777));
    deliver({&a, &b}, a.seal.send(2, "first", 0), a.port, 0);
    CHECK(a.seal.proven(2) && a.seal.endpoint(2).port == b.port);
    const std::string junk = std::string("G\x04\x02\x01", 4) + std::string(8, '\x01') + std::string(40, 'x');   // (another key's)
    unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
    for (unsigned k = 0; k < GameSeal::kBadToRekey; ++k) a.seal.receive(A(kIp, b.port), junk, 10, &f, &pl, &rep);
    CHECK(!a.seal.proven(2));
    const auto probes = a.seal.send(2, "again", 20);   // the proof again: the hello to the table's, the LAN and IPv6 ones
    std::set<std::uint16_t> ports;
    for (const auto& o : probes) ports.insert(o.ep.port);
    CHECK(ports.count(9999) && ports.count(b.port) && ports.count(50777));
}

// hardening: junk from a player's address while its own sealed datagrams open never unkeys the pair (it took 50 before);
// once nothing opens for kRekeyQuietMs, 50 in a row prove it again as before
TEST(junk_does_not_unkey_a_live_pair) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    deliver({&a, &b}, a.seal.send(2, "first", 0), a.port, 0);
    deliver({&a, &b}, b.seal.send(1, "live", 100), b.port, 100);   // (b's datagram opens at a)
    CHECK(a.seal.proven(2) && b.seal.proven(1));
    const std::string junk = std::string("G\x04\x02\x01", 4) + std::string(8, '\x01') + std::string(40, 'x');
    unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
    for (unsigned k = 0; k < 3 * GameSeal::kBadToRekey; ++k) a.seal.receive(A(kIp, b.port), junk, 200 + k, &f, &pl, &rep);
    CHECK(a.seal.proven(2));
    deliver({&a, &b}, b.seal.send(1, "still", 400), b.port, 400);
    CHECK(!a.got.empty() && a.got.back() == "2:still");
    const std::uint64_t quiet = 400 + GameSeal::kRekeyQuietMs;
    for (unsigned k = 0; k < GameSeal::kBadToRekey; ++k) a.seal.receive(A(kIp, b.port), junk, quiet + k, &f, &pl, &rep);
    CHECK(!a.seal.proven(2));
}

// hardening: a player's signed hellos are checked kVerifiesPerSec times a second at most (each costs a signature check,
// on the game's thread): past that, even a good one waits for the next second
TEST(hello_signature_checks_are_budgeted) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    const auto q = a.seal.send(2, "first", 0);
    CHECK(!q.empty() && q[0].data[0] == 'Q');
    std::string forged = q[0].data;
    forged[forged.size() - 1] ^= 1;   // (the signature no longer holds)
    unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
    for (unsigned k = 0; k < GameSeal::kVerifiesPerSec; ++k) b.seal.receive(A(kIp, a.port), forged, 10, &f, &pl, &rep);
    rep.clear();
    b.seal.receive(A(kIp, a.port), q[0].data, 20, &f, &pl, &rep);
    CHECK(rep.empty() && !b.seal.proven(1));   // (this second's checks spent: not answered)
    b.seal.receive(A(kIp, a.port), q[0].data, 1100, &f, &pl, &rep);
    CHECK(!rep.empty() && rep[0].data[0] == 'q');   // (the next second: answered)
}

// finding 9 (review: a replayed old pair hello re-keyed a proven pair): the pair proven, a's first hello replayed later --
// dropped, the pair's key kept (a's datagrams still open at b); a's next hello (newer: it proves the pair again, e.g.
// after another index) is taken
TEST(a_replayed_pair_hello_is_dropped) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    const auto q1 = a.seal.send(2, "first", 0);   // (a's first pair hello)
    CHECK(!q1.empty() && q1[0].data[0] == 'Q');
    deliver({&a, &b}, q1, a.port, 0);
    CHECK(a.seal.proven(2) && b.seal.proven(1));
    // a comes back (a new copy, the same key and index): its newer hello proves the pair again
    Copy a2{a.key, {}, 1, 50001, {}};
    a2.seal.set_me(&a2.key, 1);
    a2.seal.set_peer(2, A(kIp, b.port), b.key.pub);
    // (its clock past a's last hello: a copy made in the same millisecond said the same time, a copy's, and was refused
    // -- the game's restarted copy has the hello clock kept beside its key)
    a2.seal.set_hello_time_for_tests(static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::system_clock::now().time_since_epoch()).count()) + 1);
    deliver({&a2, &b}, a2.seal.send(2, "back", 100), a2.port, 100);
    deliver({&a2, &b}, a2.seal.send(2, "keyed", 110), a2.port, 110);
    CHECK(b.seal.proven(1) && !b.got.empty() && b.got.back() == "1:keyed");
    // the old hello replayed later: dropped (before: b took it, its key no longer a2's, a2's datagrams refused)
    unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
    const std::uint64_t refused = b.seal.counts().refused;
    CHECK(!b.seal.receive(A(kIp, a.port), q1[0].data, 5000, &f, &pl, &rep) && rep.empty() && b.seal.counts().refused == refused + 1);
    deliver({&a2, &b}, a2.seal.send(2, "still", 5010), a2.port, 5010);
    CHECK(!b.got.empty() && b.got.back() == "1:still");   // (the pair's key as a2 has it)
}

// finding 9, the review's check: the newest pair hello taken is kept by the player's key, not its index -- a player whose clock
// ran ahead leaves and another takes its index: the newcomer's hello is taken (by index it was "older", and the pair
// deadlocked); and an unkeyed pair takes an older hello (the same player back with its clock set right)
TEST(pair_hello_time_by_key_not_index) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    a.seal.set_hello_time_for_tests(4000000000000ull);   // (a's clock far ahead)
    table({&a, &b});
    deliver({&a, &b}, a.seal.send(2, "x", 0), a.port, 0);
    CHECK(a.seal.proven(2) && b.seal.proven(1));
    // a leaves; c (another player, a normal clock) takes index 1
    b.seal.set_peer(1, Addr(), a.key.pub);
    Copy c{{}, {}, 1, 50003, {}};
    make_key(&c.key);
    c.seal.set_me(&c.key, 1);
    c.seal.set_peer(2, A(kIp, b.port), b.key.pub);
    b.seal.set_peer(1, A(kIp, c.port), c.key.pub);
    deliver({&c, &b}, c.seal.send(2, "c", 100), c.port, 100);
    deliver({&c, &b}, c.seal.send(2, "from c", 110), c.port, 110);
    CHECK(b.seal.proven(1) && c.seal.proven(2) && !b.got.empty() && b.got.back() == "1:from c");
    // c leaves, a comes back with its clock set right (older than its last): the pair unkeyed, taken
    b.seal.set_peer(1, Addr(), c.key.pub);
    Copy a2{a.key, {}, 1, 50004, {}};
    a2.seal.set_me(&a2.key, 1);
    a2.seal.set_peer(2, A(kIp, b.port), b.key.pub);
    b.seal.set_peer(1, A(kIp, a2.port), a2.key.pub);
    deliver({&a2, &b}, a2.seal.send(2, "a", 200), a2.port, 200);
    deliver({&a2, &b}, a2.seal.send(2, "from a2", 210), a2.port, 210);
    CHECK(b.seal.proven(1) && !b.got.empty() && b.got.back() == "1:from a2");
}

// the review's check of finding 2 (2): moved to a better proven path, the pair does not flap back to the other one that also
// works (the move counts as heard there)
TEST(a_move_does_not_flap_back) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});   // (the table's addresses work: both proven there)
    deliver({&a, &b}, a.seal.send(2, "x", 0), a.port, 0);
    CHECK(a.seal.proven(2) && b.seal.proven(1));
    // a learns b's LAN candidate (the same socket here: another address for the same copy) -- the better path
    a.seal.set_lan(2, A(0x7F000002u, b.port));
    unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
    // a datagram from b's LAN address: taken, challenged; its echo from there: a moves to it
    CHECK(a.seal.receive(A(0x7F000002u, b.port), b.seal.send(1, "via lan", 10)[0].data, 10, &f, &pl, &rep) && pl == "via lan");
    CHECK(rep.size() == 1 && rep[0].data[0] == 'V');
    std::vector<GameSeal::Out> echo;
    CHECK(!b.seal.receive(A(kIp, a.port), rep[0].data, 11, &f, &pl, &echo) && echo.size() == 1 && echo[0].data[0] == 'v');
    std::vector<GameSeal::Out> none;
    a.seal.receive(A(0x7F000002u, b.port), echo[0].data, 12, &f, &pl, &none);
    CHECK(a.seal.endpoint(2) == A(0x7F000002u, b.port));
    // b's datagrams still come from the table's address: taken, but no challenge back to it (no flap)
    for (std::uint64_t t = 20; t < 200; t += 16) {
        std::vector<GameSeal::Out> r;
        CHECK(a.seal.receive(A(kIp, b.port), b.seal.send(1, "via table", t)[0].data, t, &f, &pl, &r) && r.empty());
    }
    CHECK(a.seal.endpoint(2) == A(0x7F000002u, b.port));
}

// the review's check of finding 2 (1): b's port learnt from its signed hello (its router's: 61000, not the table's 50002); a's
// datagrams then move to b's LAN candidate (proven both ways); b's datagrams from the learnt port are still taken
TEST(a_learnt_port_stays_known) {
    Copy a{{}, {}, 0, 50001, {}}, b{{}, {}, 1, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    a.seal.set_lan(1, A(0x7F000002u, 61000));   // (b's LAN candidate, known before)
    auto hb = b.seal.send(0, "x", 0);
    unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
    CHECK(!a.seal.receive(A(kIp, 61000), hb[0].data, 1, &f, &pl, &rep) && rep.size() == 1);   // (learnt: answered there)
    std::vector<GameSeal::Out> rep2;
    b.seal.receive(A(kIp, a.port), rep[0].data, 2, &f, &pl, &rep2);
    CHECK(a.seal.proven(1) && b.seal.proven(0) && a.seal.endpoint(1) == A(kIp, 61000));
    // b's datagram from its LAN address: challenged, echoed: a's datagrams go there now
    rep.clear();
    CHECK(a.seal.receive(A(0x7F000002u, 61000), b.seal.send(0, "lan", 10)[0].data, 10, &f, &pl, &rep) && rep.size() == 1);
    std::vector<GameSeal::Out> echo;
    b.seal.receive(A(kIp, a.port), rep[0].data, 11, &f, &pl, &echo);
    std::vector<GameSeal::Out> none;
    a.seal.receive(A(0x7F000002u, 61000), echo[0].data, 12, &f, &pl, &none);
    CHECK(a.seal.endpoint(1) == A(0x7F000002u, 61000));
    const auto moves = a.seal.take_moves();   // (the log's "player 2 now ...": the move, once)
    CHECK(!moves.empty() && moves.back().first == 1 && moves.back().second == A(0x7F000002u, 61000) && a.seal.take_moves().empty());
    // from the learnt port again: still known, taken (before: refused once the datagrams had moved on)
    CHECK(a.seal.receive(A(kIp, 61000), b.seal.send(0, "learnt", 20)[0].data, 20, &f, &pl, &none) && pl == "learnt");
}

// netstep7: relay -> direct. Two copies whose direct way is shut go by the relay; when it opens they find it (one
// datagram a side sent directly every kDirectTryMs; each says whether it hears the other directly) and both go direct;
// when it shuts one way (a -> b), a goes back by the relay and b stays direct (its way to a still works); when it opens
// again a finds it again; the game's datagrams keep coming through all of it (a gap at most the hold)
TEST(relay_then_direct_then_back) {
    Copy a{{}, {}, 1, 50001, {}}, b{{}, {}, 2, 50002, {}};
    make_key(&a.key); make_key(&b.key);
    table({&a, &b});
    bool ab_open = false, ba_open = false;   // the direct way, each direction
    std::uint64_t now = 0;
    std::vector<std::uint64_t> got_at[2];
    std::function<void(Copy&, Copy&, const std::vector<GameSeal::Out>&)> route = [&](Copy& from, Copy& to, const std::vector<GameSeal::Out>& q) {
        for (const auto& o : q) {
            unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
            bool ok;
            if (o.relay) ok = to.seal.receive_relayed(from.index, o.data, now, &f, &pl, &rep);
            else {
                if (!(&from == &a ? ab_open : ba_open)) continue;   // (the direct way shut: lost)
                ok = to.seal.receive(A(kIp, from.port), o.data, now, &f, &pl, &rep);
            }
            if (ok && !pl.empty()) got_at[&to == &a ? 0 : 1].push_back(now);
            if (!rep.empty()) route(to, from, rep);
        }
    };
    const auto run = [&](std::uint64_t until) {
        for (; now < until; now += 16) {
            route(a, b, a.seal.send(2, "a", now));
            route(b, a, b.seal.send(1, "b", now));
        }
    };
    const auto relayed = [&](Copy& c, unsigned to) { return c.seal.relayed(to); };
    const auto longest_gap = [&](int k, std::uint64_t from, std::uint64_t to) {
        std::uint64_t last = from, gap = 0;
        for (std::uint64_t t : got_at[k]) if (t >= from && t <= to) { gap = std::max(gap, t - last); last = t; }
        return std::max(gap, to - last);
    };
    run(10000);   // the direct way shut: proven and going by the relay
    CHECK(a.seal.proven(2) && b.seal.proven(1) && relayed(a, 2) && relayed(b, 1));
    CHECK(longest_gap(0, 4000, 10000) < 100 && longest_gap(1, 4000, 10000) < 100);
    ab_open = ba_open = true;   // it opens: both direct within one try's period
    run(10000 + GameSeal::kDirectTryMs + 1000);
    CHECK(!relayed(a, 2) && !relayed(b, 1) && a.seal.counts().direct_found >= 1 && b.seal.counts().direct_found >= 1);
    run(20000);
    CHECK(!relayed(a, 2) && !relayed(b, 1));
    CHECK(longest_gap(0, 10000, 20000) < 100 && longest_gap(1, 10000, 20000) < 100);   // (no gap while switching)
    ab_open = false;   // shut one way (a -> b): b stops hearing a directly, so a goes by the relay; b stays direct
    run(20000 + 3 * GameSeal::kDirectHoldMs);
    CHECK(relayed(a, 2) && !relayed(b, 1) && a.seal.counts().direct_lost >= 1 && b.seal.counts().direct_lost == 0);
    run(40000);
    CHECK(longest_gap(1, 20000 + 3 * GameSeal::kDirectHoldMs, 40000) < 100);   // (b hears a again, by the relay)
    CHECK(longest_gap(1, 20000, 40000) <= GameSeal::kDirectHoldMs + 200);         // (the gap at most the hold)
    // and it keeps trying: the way opening again is found again
    ab_open = true;
    run(40000 + 2 * GameSeal::kDirectTryMs);
    CHECK(!relayed(a, 2) && !relayed(b, 1));
}

TEST_MAIN("the game's datagrams between players (src/native/game_seal)")
