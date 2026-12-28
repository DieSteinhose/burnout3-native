// online (hole punching and the relay, src/native/game_seal): two players behind simulated routers (a NAT in the test,
// no sockets): each game socket's outside address as the server sees it (its registration), both sending at once; the
// cone kinds punch through and their datagrams go straight; a symmetric NAT does not, and the pair goes by the relay,
// which passes the sealed datagrams on without being able to read or forge them
#include "game_seal.h"
#include "test.h"

#include <map>
#include <set>
#include <tuple>

using namespace b3native::online;

namespace {
enum class Nat { kFullCone, kRestricted, kPortRestricted, kSymmetric };
struct NatBox {
    Nat type;
    std::uint32_t pub;
    std::uint16_t next = 40000;
    std::map<std::tuple<std::uint16_t, std::uint32_t, std::uint16_t>, std::uint16_t> map;   // (inside port, dest) -> outside port
    std::map<std::uint16_t, std::uint16_t> inner_of;                                       // outside port -> inside port
    std::map<std::uint16_t, std::set<std::pair<std::uint32_t, std::uint16_t>>> sent_to;     // outside port -> where it sent
    std::uint16_t out(std::uint16_t inner, std::uint32_t dip, std::uint16_t dport) {
        const auto k = type == Nat::kSymmetric ? std::make_tuple(inner, dip, dport) : std::make_tuple(inner, 0u, std::uint16_t{0});
        auto it = map.find(k);
        if (it == map.end()) { it = map.emplace(k, next++).first; inner_of[it->second] = inner; }
        sent_to[it->second].insert({dip, dport});
        return it->second;
    }
    bool in(std::uint16_t ext, std::uint32_t sip, std::uint16_t sport, std::uint16_t* inner) const {
        const auto it = inner_of.find(ext);
        if (it == inner_of.end()) return false;
        const auto& s = sent_to.at(ext);
        bool ok = type == Nat::kFullCone;
        for (const auto& d : s) ok |= (type == Nat::kRestricted && d.first == sip) || d == std::make_pair(sip, sport);
        if (ok) *inner = it->second;
        return ok;
    }
};
struct Player {
    PlayerKey key;
    GameSeal seal;
    unsigned index;
    std::uint16_t inner;
    NatBox nat;
    std::vector<std::string> got;
};
constexpr std::uint32_t kServer = 0x03030303u;
constexpr std::uint16_t kServerPort = 47100;
int relayed = 0;
bool tamper = false;
// a datagram out of `from` (direct through both routers, or by the relay through the server)
void route(Player& from, Player& to, const GameSeal::Out& o, std::uint64_t now);
void deliver_answers(Player& at, Player& other, const std::vector<GameSeal::Out>& rep, std::uint64_t now) {
    for (const auto& r : rep) route(at, other, r, now);
}
void route(Player& from, Player& to, const GameSeal::Out& o, std::uint64_t now) {
    unsigned f; std::string pl; std::vector<GameSeal::Out> rep;
    if (o.relay) {
        ++relayed;
        std::string d = o.data;
        if (tamper && d.size() > 20) d[d.size() / 2] ^= 1;
        if (to.seal.receive_relayed(from.index, d, now, &f, &pl, &rep)) to.got.push_back(pl);
    } else {
        if (o.ep.ip4() != to.nat.pub) return;
        const std::uint16_t ext = from.nat.out(from.inner, o.ep.ip4(), o.ep.port);
        std::uint16_t inner;
        if (!to.nat.in(o.ep.port, from.nat.pub, ext, &inner) || inner != to.inner) return;   // (the router drops it)
        if (to.seal.receive(Addr::v4(from.nat.pub, ext), o.data, now, &f, &pl, &rep)) to.got.push_back(pl);
    }
    deliver_answers(to, from, rep, now);
}
struct Result { bool proven, relayed; std::size_t a_got, b_got; };
Result play(Nat na, Nat nb) {
    relayed = 0;
    Player a{{}, {}, 1, 5000, NatBox{na, 0x01010101u}, {}}, b{{}, {}, 2, 6000, NatBox{nb, 0x02020202u}, {}};
    make_key(&a.key); make_key(&b.key);
    // each registers its game socket with the server: the table holds that outside address
    const std::uint16_t a_reg = a.nat.out(a.inner, kServer, kServerPort), b_reg = b.nat.out(b.inner, kServer, kServerPort);
    a.seal.set_me(&a.key, 1); b.seal.set_me(&b.key, 2);
    a.seal.set_peer(2, Addr::v4(b.nat.pub, b_reg), b.key.pub);
    b.seal.set_peer(1, Addr::v4(a.nat.pub, a_reg), a.key.pub);
    for (std::uint64_t t = 0; t < 8000; t += 33) {   // both games send each frame, at the same time
        for (const auto& o : a.seal.send(2, "from a", t)) route(a, b, o, t);
        for (const auto& o : b.seal.send(1, "from b", t + 1)) route(b, a, o, t + 1);
    }
    return {a.seal.proven(2) && b.seal.proven(1), a.seal.relayed(2) || b.seal.relayed(1), a.got.size(), b.got.size()};
}
}  // namespace

// FRIENDS (2026-12-12): two friends in ONLINE behind routers. Each one's presence endpoint is what its router
// shows the DHT (the link socket's mapping toward a DHT node); each pings the other's presence endpoint every 20 s, signed
// (who asks), so a friend whose ping got through is answered at that ping's source, where its own router lets packets
// in; then one sends an invite. Printed: which pairs of routers let the pings and the invite through (the
// question: how often it fails). A symmetric router maps each destination apart: its presence endpoint is the DHT's.
TEST(friend_pings_and_invites_through_routers) {
    const char* kName[4] = {"full cone", "restricted", "port restr", "symmetric"};
    const Nat kAll[4] = {Nat::kFullCone, Nat::kRestricted, Nat::kPortRestricted, Nat::kSymmetric};
    int pairs = 0, both_ways = 0, invite_ab = 0;
    std::printf("  friends' pings and an invite A -> B (presence endpoints from the DHT, pings every 20 s):\n");
    for (Nat na : kAll)
        for (Nat nb : kAll) {
            NatBox a{na, 0x01010101u}, b{nb, 0x02020202u};
            const std::uint16_t ai = 5000, bi = 6000;
            const std::uint32_t dht = 0x09090909u;
            const std::uint16_t a_pres = a.out(ai, dht, 6881), b_pres = b.out(bi, dht, 6881);   // (the presence announce)
            auto send = [](NatBox& from, std::uint16_t fi, NatBox& to, std::uint16_t to_port) {
                const std::uint16_t ext = from.out(fi, to.pub, to_port);
                std::uint16_t inner;
                return to.in(to_port, from.pub, ext, &inner);
            };
            bool ab = false, ba = false;
            for (int round = 0; round < 3; ++round) {   // (both ping at once, each round)
                ab = send(a, ai, b, b_pres);
                ba = send(b, bi, a, a_pres);
            }
            // the invite: to where B's own signed ping came from when one got through (B's router lets A in there), else
            // to B's presence endpoint
            const std::uint16_t b_back = ba ? b.out(bi, a.pub, a_pres) : b_pres;
            const bool invite = send(a, ai, b, b_back);
            ++pairs;
            both_ways += ab && ba;
            invite_ab += invite;
            std::printf("    A %-10s B %-10s: pings %s, invite %s\n", kName[static_cast<int>(na)], kName[static_cast<int>(nb)],
                        ab && ba ? "both ways" : ab ? "A to B only" : ba ? "B to A only" : "none", invite ? "through" : "dropped");
            const bool sym = na == Nat::kSymmetric || nb == Nat::kSymmetric;
            if (!sym) CHECK(ab && ba && invite);                       // (no symmetric router: always)
            if (ba) CHECK(invite);                                     // (B's ping got to A: A's invite gets back to B)
        }
    std::printf("    %d pairs: pings both ways %d, invite through %d (%d%% fail)\n", pairs, both_ways, invite_ab, 100 * (pairs - invite_ab) / pairs);
    CHECK(both_ways >= 9);
}

// JOIN WITH CODE (rendezvous, 2026-12-12): the host's link endpoint is what its router shows the DHT (its game's announce);
// the joiner probes that endpoint (4 tries). Before rendezvous only a router that lets a stranger in passes the first
// probe. With rendezvous the joiner also announces its own endpoint (its router's mapping toward the DHT) under the
// code's rendezvous key; the host probes it back from its link (opening its router toward the joiner) and the joiner's
// next try gets in. A probe back that reached the joiner from another port of the host's address (a router that maps each
// destination apart) is probed in turn (HostFinder::suggest), and its signed answer is taken as any. The link stage only:
// the game sockets after it go as in the tests above (punched, or by the relay).
TEST(join_by_code_through_routers) {
    const char* kName[4] = {"full cone", "restricted", "port restr", "symmetric"};
    const Nat kAll[4] = {Nat::kFullCone, Nat::kRestricted, Nat::kPortRestricted, Nat::kSymmetric};
    auto send = [](NatBox& from, std::uint16_t fi, NatBox& to, std::uint16_t to_port) {
        const std::uint16_t ext = from.out(fi, to.pub, to_port);
        std::uint16_t inner;
        return to.in(to_port, from.pub, ext, &inner);
    };
    int before = 0, after = 0;
    std::printf("  JOIN WITH CODE: host H, joiner J (link stage; before / with rendezvous):\n");
    for (Nat nh : kAll)
        for (Nat nj : kAll) {
            bool ok[2] = {false, false};
            for (int rv = 0; rv < 2; ++rv) {
                NatBox h{nh, 0x01010101u}, j{nj, 0x02020202u};
                const std::uint16_t hi = 47300, ji = 47100;
                const std::uint32_t dht = 0x09090909u;
                const std::uint16_t h_dht = h.out(hi, dht, 6881);                // (the game's announce: the endpoint J finds)
                bool in = send(j, ji, h, h_dht);                                 // the first probe
                std::uint16_t h_back = 0;                                        // (where the host's probe back came from)
                if (rv) {
                    const std::uint16_t j_dht = j.out(ji, dht, 6882);            // (J's announce under the rendezvous key)
                    const std::uint16_t src = h.out(hi, j.pub, j_dht);
                    if (send(h, hi, j, j_dht) && src != h_dht) h_back = src;     // the host's probe back (dropped or not, the
                                                                                 // host's router is open toward J now)
                }
                std::uint16_t at = h_dht;
                for (int t = 1; t < 4 && !in; ++t) in = send(j, ji, h, at);      // the later tries
                if (!in && h_back) in = send(j, ji, h, at = h_back);             // the probe back's source, probed
                // its answer, to where the probe came from (J's router: J sent to that endpoint)
                ok[rv] = in && send(h, hi, j, j.out(ji, h.pub, at));
            }
            before += ok[0];
            after += ok[1];
            std::printf("    H %-10s J %-10s: %s / %s\n", kName[static_cast<int>(nh)], kName[static_cast<int>(nj)], ok[0] ? "joins" : "not found",
                        ok[1] ? "joins" : "not found");
            CHECK(!ok[0] || ok[1]);                                                  // (never worse)
            const bool needs_relay = (nh == Nat::kPortRestricted && nj == Nat::kSymmetric) ||
                                     (nh == Nat::kSymmetric && (nj == Nat::kPortRestricted || nj == Nat::kSymmetric));
            CHECK(ok[1] == !needs_relay);
        }
    std::printf("    16 pairs: %d join before rendezvous, %d with it\n", before, after);
    CHECK(before == 4 && after == 13);
}

TEST(cone_routers_punch_through) {
    for (auto [na, nb] : {std::make_pair(Nat::kFullCone, Nat::kFullCone), std::make_pair(Nat::kRestricted, Nat::kPortRestricted),
                          std::make_pair(Nat::kPortRestricted, Nat::kPortRestricted), std::make_pair(Nat::kFullCone, Nat::kSymmetric)}) {
        const Result r = play(na, nb);
        CHECK(r.proven && !r.relayed && relayed == 0 && r.a_got > 100 && r.b_got > 100);
    }
}

TEST(symmetric_routers_go_by_the_relay) {
    for (auto [na, nb] : {std::make_pair(Nat::kSymmetric, Nat::kSymmetric), std::make_pair(Nat::kSymmetric, Nat::kPortRestricted)}) {
        const Result r = play(na, nb);
        CHECK(r.proven && r.relayed && relayed > 100 && r.a_got > 100 && r.b_got > 100);
    }
}

TEST(a_relay_cannot_forge) {
    tamper = true;   // the relay changes a byte of everything it passes on: nothing it passes is taken
    const Result r = play(Nat::kSymmetric, Nat::kSymmetric);
    tamper = false;
    CHECK(!r.proven && r.a_got == 0 && r.b_got == 0);
}

TEST_MAIN("hole punching and the relay, behind simulated routers (src/native/game_seal)")
