// online1: online play's lockstep layer (tools/native/net_lockstep.h): the framing, the input queue, resends over a
// lossy / late / reordering link, stalls instead of divergence, the state check catching a desync on its VBlank, a
// lost connection and a goodbye, and a datagram over the loopback interface (127.0.0.1 only).
#include "test.h"

#include "net_lockstep.h"

#include <array>
#include <functional>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {

using b3net::Record;
using b3net::Report;

Report report_of(int port, std::uint32_t v) {   // a deterministic "pad" per port and VBlank
    Report r{};
    r.fill(0xFF);
    std::uint32_t x = (v / 7) * 2654435761u ^ std::uint32_t(port) * 0x9E3779B9u;
    for (int k = 0; k < 8; ++k) r[std::size_t(k)] = std::uint8_t(x >> (k * 4));
    return r;
}
Record rec(std::uint32_t frame, int port, bool absent = false) {
    Record r;
    r.frame = frame;
    r.absent = absent;
    if (!absent) r.report = report_of(port, frame);
    return r;
}

TEST(framing_round_trip) {
    b3net::Packet p;
    p.type = b3net::Type::kInput;
    p.session = 0xDEADBEEF;
    p.ack = 1234;
    for (std::uint32_t f = 100; f < 100 + b3net::kMaxRecords; ++f) {
        Record r = rec(f, 0, f % 5 == 0);
        if (f % 3 == 0) r.hash = 0x0123456789ABCDEFull * f;
        p.records.push_back(r);
    }
    const auto d = b3net::encode(p);
    CHECK(!d.empty());
    CHECK(d.size() <= b3net::kMaxDatagram);
    b3net::Packet q;
    CHECK(b3net::decode(d.data(), d.size(), q));
    CHECK(q.type == b3net::Type::kInput && q.session == p.session && q.ack == p.ack);
    CHECK(q.records.size() == p.records.size());
    bool same = q.records.size() == p.records.size();
    for (std::size_t k = 0; same && k < p.records.size(); ++k) same = q.records[k] == p.records[k];
    CHECK(same);
    // a text packet
    b3net::Packet t;
    t.type = b3net::Type::kWelcome;
    t.session = 7;
    t.text = b3net::join({{"version", "0.1.0"}, {"set.delay", "3"}});
    const auto e = b3net::encode(t);
    CHECK(b3net::decode(e.data(), e.size(), q) && q.type == b3net::Type::kWelcome && q.text == t.text && q.session == 7);
    // an empty input packet (an acknowledgement only)
    b3net::Packet a;
    a.session = 1;
    a.ack = 9;
    const auto ad = b3net::encode(a);
    CHECK(b3net::decode(ad.data(), ad.size(), q) && q.records.empty() && q.ack == 9);
}

TEST(framing_rejects_damage) {
    b3net::Packet p;
    p.session = 42;
    p.ack = 3;
    p.records = {rec(10, 1), rec(11, 1, true), rec(12, 1)};
    p.records[2].hash = 99;
    const auto d = b3net::encode(p);
    b3net::Packet q;
    // every single flipped bit is caught (header fields by their checks, the payload by the checksum)
    int caught = 0, total = 0;
    for (std::size_t k = 0; k < d.size(); ++k)
        for (int b = 0; b < 8; ++b) {
            auto x = d;
            x[k] = std::uint8_t(x[k] ^ (1u << b));
            ++total;
            if (!b3net::decode(x.data(), x.size(), q)) ++caught;
        }
    CHECK(caught == total);
    // truncated, padded, not ours, another protocol version
    for (std::size_t n = 0; n < d.size(); ++n) CHECK(!b3net::decode(d.data(), n, q));
    auto longer = d;
    longer.push_back(0);
    CHECK(!b3net::decode(longer.data(), longer.size(), q));
    std::string why;
    const std::uint8_t junk[20] = {'H', 'T', 'T', 'P'};
    CHECK(!b3net::decode(junk, sizeof junk, q, &why) && why == "not a B3NL datagram");
    auto v2 = d;
    v2[4] = 2;
    CHECK(!b3net::decode(v2.data(), v2.size(), q, &why) && why == "another protocol version");
    // what encode refuses: too many records, frames not consecutive
    b3net::Packet big;
    for (std::uint32_t f = 0; f <= b3net::kMaxRecords; ++f) big.records.push_back(rec(f, 0));
    CHECK(b3net::encode(big).empty());
    b3net::Packet gap;
    gap.records = {rec(1, 0), rec(3, 0)};
    CHECK(b3net::encode(gap).empty());
}

TEST(fields_and_differences) {
    const b3net::Fields a = {{"version", "1"}, {"elf", "790a"}, {"card", "1,abcd"}};
    const b3net::Fields b = b3net::split("version=1\nelf=790a\ncard=1,ffff\nmods=x\n");
    CHECK(b.size() == 4 && *b3net::field(b, "mods") == "x");
    const auto d = b3net::differences(a, b);
    CHECK(d.size() == 2);
    CHECK(d.size() == 2 && d[0] == "card (1,abcd / 1,ffff)" && d[1] == "mods (- / x)");
    CHECK(b3net::differences(a, b3net::split(b3net::join(a))).empty());
    b3net::Impairment imp;
    CHECK(b3net::parse_impairment("40,10,5", imp) && imp.latency_ms == 40 && imp.jitter_ms == 10 && imp.loss == 0.05 && imp.dup == 0);
    CHECK(b3net::parse_impairment("0,0,0,2", imp) && imp.dup == 0.02 && imp.any());
    CHECK(!b3net::parse_impairment("x", imp) && !b3net::parse_impairment("1,1,101", imp));
}

TEST(input_queue_order_duplicates_conflicts) {
    b3net::InputQueue q(3);   // delay 3: frames 0..2 have no report on either side
    CHECK(q.has(0) && q.has(2) && q.get(1).absent && !q.has(3));
    CHECK(q.contiguous() == 3);
    CHECK(q.put(rec(5, 1)) == b3net::InputQueue::Put::kNew);   // early: held, not contiguous
    CHECK(q.contiguous() == 3 && q.has(5) && !q.has(4));
    CHECK(q.put(rec(3, 1)) == b3net::InputQueue::Put::kNew);
    CHECK(q.contiguous() == 4);
    CHECK(q.put(rec(4, 1)) == b3net::InputQueue::Put::kNew);
    CHECK(q.contiguous() == 6);
    CHECK(q.put(rec(4, 1)) == b3net::InputQueue::Put::kDuplicate);
    Record other = rec(4, 0);   // the same frame, another report
    CHECK(q.put(other) == b3net::InputQueue::Put::kConflict);
    CHECK(q.get(4).report == report_of(1, 4));
    q.forget_below(5);
    CHECK(q.held() == 1 && q.put(rec(3, 1)) == b3net::InputQueue::Put::kOld);
    q.forget_below(100);   // never past what is here
    CHECK(q.contiguous() == 6 && q.put(rec(6, 1)) == b3net::InputQueue::Put::kNew && q.contiguous() == 7);
}

// Two peers on one virtual clock, each "VBlank" a step: submit this VBlank's input (and the state hash), then run it
// once both inputs are in. The state is a chain over the inputs used, so a different input shows on the next hash.
struct Sim {
    double now = 0;
    b3net::Loopback link;
    std::unique_ptr<b3net::Impaired> ia, ib;
    std::unique_ptr<b3net::Peer> pa, pb;
    struct Side {
        b3net::Peer* peer = nullptr;
        std::uint32_t v = 1;
        bool submitted = false;
        std::uint64_t state = 0x1234;
        std::vector<std::pair<Record, Record>> used;   // per VBlank from 1: port 1's and port 2's inputs
        std::uint64_t waits = 0;                       // steps spent waiting (the stalls)
        std::uint32_t corrupt_at = 0;                  // flip the other player's input at this VBlank (a desync)
        bool ended = false;
    } a, b;
    Sim(unsigned delay, unsigned check_every, b3net::Impairment imp, std::uint64_t seed = 1) {
        auto clock = [this] { return now; };
        b3net::Transport* ta = &link.a;
        b3net::Transport* tb = &link.b;
        if (imp.any()) {
            ia = std::make_unique<b3net::Impaired>(link.a, imp, clock, seed);
            ib = std::make_unique<b3net::Impaired>(link.b, imp, clock, seed + 1);
            ta = ia.get();
            tb = ib.get();
        }
        b3net::Config ca;
        ca.port = 0;
        ca.session = 77;
        ca.delay = delay;
        ca.check_every = check_every;
        b3net::Config cb = ca;
        cb.port = 1;
        pa = std::make_unique<b3net::Peer>(*ta, ca, clock);
        pb = std::make_unique<b3net::Peer>(*tb, cb, clock);
        a.peer = pa.get();
        b.peer = pb.get();
    }
    void step(Side& s, int port, std::uint32_t end) {
        b3net::Peer& p = *s.peer;
        if (s.ended || s.v > end) { p.pump(); return; }   // done: still answering (the other side may need our last frames)
        if (!s.submitted) {
            const std::optional<std::uint64_t> h = s.v % p.config().check_every == 0 ? std::optional<std::uint64_t>(s.state) : std::nullopt;
            p.submit(s.v, rec(s.v, port, s.v < 20), h);   // (no report for the first VBlanks, as a window starting up)
            s.submitted = true;
        }
        p.pump();
        if (p.state() != b3net::Peer::State::kRunning) { s.ended = true; return; }
        if (!p.ready(s.v)) { ++s.waits; return; }
        Record r0 = p.input(s.v, 0), r1 = p.input(s.v, 1);
        if (s.corrupt_at == s.v) {
            Record& other = port == 0 ? r1 : r0;
            other.report[1] ^= 0x40;
        }
        s.used.emplace_back(r0, r1);
        for (const Record& r : {r0, r1}) {
            s.state = (s.state ^ (r.absent ? 0xABull : 0)) * 0x100000001B3ull;
            for (std::uint8_t x : r.report) s.state = (s.state ^ x) * 0x100000001B3ull;
        }
        p.consumed(s.v);
        ++s.v;
        s.submitted = false;
    }
    // runs both to VBlank `end`, 1 ms of virtual time per round (the faster side waits for the other)
    void run(std::uint32_t end, std::uint32_t max_rounds = 1000000) {
        for (std::uint32_t k = 0; k < max_rounds && ((a.v <= end && !a.ended) || (b.v <= end && !b.ended)); ++k) {
            step(a, 0, end);
            step(b, 1, end);
            now += 1.0;
        }
    }
};

bool expected_inputs(const Sim::Side& s, unsigned delay) {   // VBlank v uses each port's input sampled at v - delay
    for (std::size_t k = 0; k < s.used.size(); ++k) {
        const std::uint32_t v = std::uint32_t(k + 1);
        for (int port = 0; port < 2; ++port) {
            const Record& r = port == 0 ? s.used[k].first : s.used[k].second;
            const bool absent = v < delay + 1 || v - delay < 20;
            if (r.absent != absent) return false;
            if (!absent && r.report != report_of(port, v - delay)) return false;
        }
    }
    return true;
}

TEST(lockstep_clean_link) {
    Sim s(3, 1, {});
    s.run(2000);
    CHECK(s.a.used.size() == 2000 && s.b.used.size() == 2000);
    bool same = s.a.used.size() == s.b.used.size();
    for (std::size_t k = 0; same && k < s.a.used.size(); ++k)
        same = s.a.used[k].first.same_input(s.b.used[k].first) && s.a.used[k].second.same_input(s.b.used[k].second);
    CHECK(same);
    CHECK(expected_inputs(s.a, 3));
    CHECK(s.a.state == s.b.state);
    CHECK(!s.a.peer->desync() && !s.b.peer->desync());
    CHECK(s.a.peer->stats().checks >= 1990 && s.b.peer->stats().checks >= 1990);
    CHECK(s.a.peer->stats().bad == 0 && s.a.peer->stats().resent == 0);
}

TEST(lockstep_loss_reorder_duplicates_latency) {
    // 30 ms one way, up to 25 ms jitter (datagrams overtake each other), 25 % lost, 10 % sent twice; delay 3 frames
    b3net::Impairment imp{30, 25, 0.25, 0.10};
    Sim s(3, 1, imp, 7);
    s.run(3000);
    CHECK(s.a.used.size() == 3000 && s.b.used.size() == 3000);
    bool same = s.a.used.size() == s.b.used.size();
    for (std::size_t k = 0; same && k < s.a.used.size(); ++k)
        same = s.a.used[k].first.same_input(s.b.used[k].first) && s.a.used[k].second.same_input(s.b.used[k].second);
    CHECK(same);
    CHECK(expected_inputs(s.a, 3) && expected_inputs(s.b, 3));
    CHECK(s.a.state == s.b.state);
    CHECK(!s.a.peer->desync() && !s.b.peer->desync());
    // the link was bad and both sides waited instead of guessing
    CHECK(s.ia->dropped() > 100 && s.ia->duplicated() > 20);
    CHECK(s.a.peer->stats().old + s.a.peer->stats().duplicates > 1000);   // (records come again: redundancy, resends, duplicates)
    CHECK(s.a.peer->stats().resent > 0);
    CHECK(s.a.waits > 1000 && s.b.waits > 1000);
    std::printf("    (3000 VBlanks over 30+25 ms, 25 %% loss: %llu / %llu rounds waited, %llu / %llu resends, %llu dropped)\n",
                static_cast<unsigned long long>(s.a.waits), static_cast<unsigned long long>(s.b.waits),
                static_cast<unsigned long long>(s.a.peer->stats().resent), static_cast<unsigned long long>(s.b.peer->stats().resent),
                static_cast<unsigned long long>(s.ia->dropped() + s.ib->dropped()));
}

TEST(lockstep_zero_delay) {
    b3net::Impairment imp{2, 2, 0.1, 0};
    Sim s(0, 1, imp, 3);
    s.run(500);
    CHECK(s.a.used.size() == 500 && expected_inputs(s.a, 0) && expected_inputs(s.b, 0) && s.a.state == s.b.state);
}

TEST(desync_found_on_its_vblank) {
    for (const unsigned check : {1u, 10u}) {
        b3net::Impairment imp{5, 5, 0.1, 0.05};
        Sim s(3, check, imp, 11);
        s.b.corrupt_at = 1234;   // side b gives its game port 1's input with a bit flipped at VBlank 1234
        s.run(3000);
        // the states differ from VBlank 1235 on (the hash at v is taken before v's inputs): the first check there
        const std::uint64_t want = check == 1 ? 1235 : 1240;
        CHECK(s.a.peer->desync() && *s.a.peer->desync() == want);
        CHECK(s.b.peer->desync() && *s.b.peer->desync() == want);
        CHECK(s.a.peer->state() == b3net::Peer::State::kDesync && s.b.peer->state() == b3net::Peer::State::kDesync);
        CHECK(s.a.peer->stats().last_equal == want - check);
        // both stop within the input delay of the check
        CHECK(s.a.v <= want + 3 + 1 && s.b.v <= want + 3 + 1);
    }
}

TEST(lost_connection_and_goodbye) {
    {   // b stops answering: a waits, then calls the connection lost after the timeout
        Sim s(2, 10, {});
        s.run(100);
        CHECK(s.a.v == 101);
        for (int k = 0; k < 15000 && !s.a.ended; ++k) { s.step(s.a, 0, 1000); s.now += 1.0; }
        CHECK(s.a.ended && s.a.peer->state() == b3net::Peer::State::kLost);
        CHECK(s.a.v <= 103);   // never past the last input b sent
    }
    {   // b leaves: a learns it at once
        Sim s(2, 10, {});
        s.run(100);
        s.b.peer->bye("the window was closed");
        for (int k = 0; k < 50 && !s.a.ended; ++k) { s.step(s.a, 0, 1000); s.now += 1.0; }
        CHECK(s.a.ended && s.a.peer->state() == b3net::Peer::State::kLeft && s.a.peer->reason() == "the window was closed");
    }
}

TEST(settled_once_the_other_side_has_everything) {
    // over a lossy link the side that ends first stays until the other has every frame it sent (the other may need
    // them to reach the same end): settled() turns true only then
    b3net::Impairment imp{3, 3, 0.3, 0};
    Sim s(3, 1, imp, 5);
    s.run(400);
    CHECK(s.a.v == 401 && s.b.v == 401);
    int rounds = 0;
    for (; rounds < 5000 && !(s.a.peer->settled() && s.b.peer->settled()); ++rounds) {
        s.a.peer->pump();
        s.b.peer->pump();
        s.now += 1.0;
    }
    CHECK(s.a.peer->settled() && s.b.peer->settled());
    CHECK(s.a.peer->peer_ack() == 400 + 3 + 1 && s.b.peer->peer_ack() == 400 + 3 + 1);
}

TEST(udp_loopback_datagram) {
    // two sockets on 127.0.0.1 (this machine only)
    b3net::Udp a, b;
    sockaddr_in la{}, lb{};
    std::string why;
    CHECK(b3net::Udp::resolve("127.0.0.1:0", 0, la, &why) == false);   // port 0 is not a port to join
    la.sin_family = AF_INET;
    la.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    la.sin_port = 0;
    lb = la;
    CHECK(a.open(la, &why) && b.open(lb, &why));
    sockaddr_in to_b = lb, to_a = la;
    to_b.sin_port = htons(b.local_port());
    to_a.sin_port = htons(a.local_port());
    CHECK(b.local_port() != 0 && a.local_port() != 0);
    a.set_peer(to_b);
    b.set_peer(to_a);
    b.lock_peer();
    b3net::Packet p;
    p.session = 5;
    p.records = {rec(1, 0)};
    a.send(b3net::encode(p));
    std::vector<std::uint8_t> d;
    bool got = false;
    for (int k = 0; k < 100 && !got; ++k) { b.wait(10); got = b.recv(d); }
    b3net::Packet q;
    CHECK(got && b3net::decode(d.data(), d.size(), q) && q.session == 5 && q.records.size() == 1 && q.records[0] == p.records[0]);
    CHECK(b3net::Udp::text(b.last_from()) == "127.0.0.1:" + std::to_string(a.local_port()));
}

}  // namespace

// Hardening: a frame's wait has an absolute deadline (the other player's keepalives do not extend it), the window's
// close ends a wait, and records far past this side's frames are dropped.
struct Ticking : b3net::Transport {   // a loopback end whose wait() moves the clock on and lets the other side pump
    b3net::Transport* end = nullptr;
    double* now = nullptr;
    std::function<void()> other;
    void send(const std::vector<std::uint8_t>& d) override { end->send(d); }
    bool recv(std::vector<std::uint8_t>& d) override { return end->recv(d); }
    void wait(double ms) override { *now += ms; if (other) other(); }
};
TEST(await_deadline_quit_and_far_ahead) {
    for (int mode = 0; mode < 2; ++mode) {   // 0: the deadline, 1: this player quits
        double now = 0;
        b3net::Loopback link;
        Ticking ta;
        ta.end = &link.a;
        ta.now = &now;
        b3net::Config ca;
        ca.port = 0;
        ca.session = 77;
        ca.delay = 2;
        ca.timeout_ms = 10000;
        ca.stall_limit_ms = 3000;
        if (mode == 1) ca.quit = [&now] { return now > 500; };
        b3net::Config cb = ca;
        cb.port = 1;
        cb.quit = nullptr;
        auto clock = [&now] { return now; };
        b3net::Peer a(ta, ca, clock), b(link.b, cb, clock);
        ta.other = [&b] { b.pump(); };   // b is alive (keepalives) but never sends an input
        a.submit(1, rec(1, 0), std::nullopt);
        CHECK(!a.await(3));
        if (mode == 0) {
            CHECK(a.state() == b3net::Peer::State::kLost && a.reason().find("did not come") != std::string::npos);
            CHECK(now >= 3000 && now < 3100);   // the deadline, not the 10 s time-out the keepalives renew
        } else {
            CHECK(a.state() == b3net::Peer::State::kQuit && now < 600);
        }
    }
    {   // a record far past this side's frames: dropped (counted bad), never held
        b3net::Loopback link;
        double now = 0;
        b3net::Config c;
        c.port = 0;
        c.session = 77;
        c.delay = 2;
        b3net::Peer a(link.a, c, [&now] { return now; });
        b3net::Packet p;
        p.type = b3net::Type::kInput;
        p.session = 77;
        p.records.push_back(rec(5000, 1));
        link.b.send(b3net::encode(p));
        p.records[0] = rec(3, 1);
        link.b.send(b3net::encode(p));
        a.pump();
        CHECK(a.stats().bad == 1 && a.stats().received == 2);
        CHECK(a.remote_contiguous() == 2 || a.remote_contiguous() == 4);
    }
    {   // hardening: a peer sending one frame after another far past what this side has used is held only up to
        // max_ahead past this side's own progress (the bound once moved along with the peer's contiguous records)
        b3net::Loopback link;
        double now = 0;
        b3net::Config c;
        c.port = 0;
        c.session = 77;
        c.delay = 2;
        c.max_ahead = 50;
        b3net::Peer a(link.a, c, [&now] { return now; });
        for (std::uint32_t f = 2; f < 400; ++f) {
            b3net::Packet p;
            p.type = b3net::Type::kInput;
            p.session = 77;
            p.records.push_back(rec(f, 1));
            link.b.send(b3net::encode(p));
            a.pump();
        }
        CHECK(a.remote_contiguous() <= 2 + 50 && a.stats().bad >= 400 - 2 - 50);
    }
}

// tidy160: this player leaves a long wait (Config::waiting), and the stall budget ends a session whose peer keeps this
// side waiting most of the time, each frame just inside the one-frame limit -- a normal peer never meets it
TEST(await_leave_and_stall_budget) {
    // 0: leave; 1: a slow peer, no budget; 2: the slow peer, the budget; 3: a normal peer, the budget; 4: a peer at about
    // 95 % speed for 6000 frames (this side waits most of each frame), the budget: never ends
    for (int mode = 0; mode < 5; ++mode) {
        double now = 0;
        b3net::Loopback link;
        Ticking ta;
        ta.end = &link.a;
        ta.now = &now;
        b3net::Config ca;
        ca.port = 0;
        ca.session = 78;
        ca.delay = 2;
        ca.timeout_ms = 10000;
        ca.stall_limit_ms = 3000;
        ca.stall_budget_ms = mode >= 2 ? 6000 : 0;
        if (mode == 0) ca.waiting = [](double ms) { return ms > 1000; };
        b3net::Config cb = ca;
        cb.port = 1;
        cb.waiting = nullptr;
        auto clock = [&now] { return now; };
        b3net::Peer a(ta, ca, clock), b(link.b, cb, clock);
        const double gap = mode == 0 ? 1e9 : mode == 3 ? 10 : mode == 4 ? 16.0 / 0.95 : 2500;   // (the peer's time between its frames)
        std::uint32_t nb = 0;
        double last = 0;
        ta.other = [&] {
            if (now - last >= gap) { b.submit(nb, rec(nb, 1), std::nullopt); ++nb; last += gap; }
            b.pump();
        };
        const std::uint32_t frames = mode == 3 ? 300 : mode == 4 ? 6000 : 12;
        std::uint32_t done = 0;
        for (std::uint32_t v = 0; v < frames; ++v) {
            now += 16;   // (this side's own frame)
            a.submit(v, rec(v, 0), std::nullopt);
            if (!a.await(v)) break;
            a.consumed(v);
            ++done;
        }
        if (mode == 0) {
            CHECK(a.state() == b3net::Peer::State::kQuit && a.reason().find("left") != std::string::npos);
            CHECK(done == 2);   // (frames 0 and 1: below the delay)
        } else if (mode == 1) {
            CHECK(a.state() == b3net::Peer::State::kRunning && done == frames);   // (each frame inside the 3 s limit)
        } else if (mode == 2) {
            CHECK(a.state() == b3net::Peer::State::kLost && a.reason().find("keeps this one waiting") != std::string::npos);
            CHECK(done >= 3 && done < 6);
        } else if (mode == 3) {
            CHECK(a.state() == b3net::Peer::State::kRunning && done == frames);
            CHECK(a.stats().max_stall_ms < 50);
        } else {
            CHECK(a.state() == b3net::Peer::State::kRunning && done == frames);
            CHECK(a.stats().stalls > frames / 2);   // (it did wait, most frames)
        }
    }
}

TEST_MAIN("net_lockstep: framing, input queue, resends, stalls, desync check (tools/native/net_lockstep.h)")
