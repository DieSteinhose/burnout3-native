// test_dht.cpp -- the short code (online_code.h) and its host through the DHT (src/native/dht.h), against a fake DHT:
// in-memory nodes answering get_peers / announce_peer, no sockets, a simulated clock.
#include "dht.h"
#include "public_games.h"
#include "online_code.h"
#include "player_key.h"
#include "test.h"
#include <algorithm>
#include <deque>
#include <map>
#include <random>
#include <set>

using namespace b3native::online;
using namespace b3native::online::dht;

// (the walks' targets below: a code's keys, from a stand-in secret -- the code's bytes in place; the real secret is
// Argon2id of the code, online_code.h code_secret_of, checked in short_code_text_and_parse)
namespace {
std::array<std::uint8_t, 32> stand_in_secret(const ShortCode& c) {
    std::array<std::uint8_t, 32> s{};
    std::copy(c.begin(), c.end(), s.begin());
    return s;
}
}  // namespace
Id infohash_for(const ShortCode& c) { return b3native::online::dht::infohash_for(stand_in_secret(c)); }
Id rendezvous_hash(const ShortCode& c) { return b3native::online::dht::rendezvous_hash(stand_in_secret(c)); }
using Endpoint = b3native::online::Addr;   // (IPv6 step f1: the DHT's endpoints are Addrs)

namespace {
std::string id_str(const Id& id) { return std::string(reinterpret_cast<const char*>(id.data()), id.size()); }
std::string compact(const Endpoint& e) {
    std::string s;
    if (!e.is_v4()) {   // (BEP 32: 16 bytes and the port)
        s.assign(reinterpret_cast<const char*>(e.b.data()), 16);
    } else {
        for (int i = 3; i >= 0; --i) s += static_cast<char>(e.ip4() >> (8 * i) & 255);
    }
    s += static_cast<char>(e.port >> 8);
    s += static_cast<char>(e.port & 255);
    return s;
}
// a public-looking IPv6 address (2a00:1450::/32 and the index): f2's fake nodes and copies
Endpoint v6ep(std::uint32_t i, std::uint16_t port) {
    std::array<std::uint8_t, 16> b{0x2a, 0x00, 0x14, 0x50};
    for (int k = 0; k < 4; ++k) b[static_cast<std::size_t>(12 + k)] = static_cast<std::uint8_t>(i >> (24 - 8 * k));
    return Addr::v6(b, port);
}
bool closer(const Id& t, const Id& a, const Id& b) {
    for (std::size_t i = 0; i < 20; ++i) {
        const std::uint8_t x = a[i] ^ t[i], y = b[i] ^ t[i];
        if (x != y) return x < y;
    }
    return false;
}

// a fake DHT: nodes on public-looking addresses, each knowing some others; a router knowing more
struct FakeDht {
    struct Node {
        Id id{};
        Endpoint ep;
        std::vector<std::size_t> known;
        std::map<Id, std::vector<Endpoint>> store;
        std::vector<Endpoint> junk;   // given for every get_peers (a poisoning node)
        bool dead = false;
    };
    std::vector<Node> nodes;
    std::map<Endpoint, std::size_t> at;
    std::deque<std::tuple<Endpoint, Endpoint, std::string>> wire;   // from, to, data
    std::size_t sent_to_nodes = 0;
    std::size_t max_values = 0;   // (a get_peers reply's values: at most this many, a random choice; 0 all: real nodes cap them)
    std::mt19937 rng{7};

    // (f2: `six_in_ten` of every ten nodes on IPv6 -- node 0, the router, and node 1, an IPv6 router, aside)
    explicit FakeDht(std::size_t n, std::size_t know, unsigned six_in_ten = 0) {
        for (std::size_t i = 0; i < n; ++i) {
            Node x;
            for (auto& b : x.id) b = static_cast<std::uint8_t>(rng());
            const bool six = six_in_ten && (i == 1 || (i > 1 && rng() % 10 < six_in_ten));
            x.ep = six ? v6ep(static_cast<std::uint32_t>(i + 1), 6881) : Addr::v4(0x32000000u + static_cast<std::uint32_t>(i + 1), 6881);   // 50.0.0.x
            at[x.ep] = i;
            nodes.push_back(x);
        }
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t k = 0; k < know; ++k) nodes[i].known.push_back(rng() % n);
        for (std::size_t k = 0; k < n; k += 2) nodes[0].known.push_back(k);   // node 0: the router
        if (six_in_ten)
            for (std::size_t k = 1; k < n; k += 2) nodes[1].known.push_back(k);   // node 1: the IPv6 router
    }
    Endpoint router() const { return nodes[0].ep; }
    Endpoint router6() const { return nodes[1].ep; }
    std::size_t queries_v6 = 0, wants = 0;   // (f2: queries sent to IPv6 nodes; queries that asked for both families)
    // a datagram from a client to a node: its reply onto the wire
    void deliver(const Endpoint& from, const Endpoint& to, const std::string& data) {
        ++sent_to_nodes;
        auto it = at.find(to);
        if (it == at.end()) return;
        Node& n = nodes[it->second];
        if (n.dead) return;
        Value v;
        if (!decode(data, &v)) return;
        const Value* q = v.get("q");
        const Value* a = v.get("a");
        const Value* t = v.get("t");
        if (!q || !a || !t) return;
        CHECK(v.get("ro") && v.get("ro")->i == 1);   // (read-only, always)
        Value r;
        r.kind = Value::kDict;
        Value idv;
        idv.s = id_str(n.id);
        r.dict.emplace_back("id", idv);
        if (q->s == "get_peers") {
            const Value* ih = a->get("info_hash");
            if (!ih || ih->s.size() != 20) return;
            Id target{};
            std::copy(ih->s.begin(), ih->s.end(), target.begin());
            std::vector<std::size_t> ks = n.known;
            std::sort(ks.begin(), ks.end(), [&](std::size_t x, std::size_t y) { return closer(target, nodes[x].id, nodes[y].id); });
            ks.erase(std::unique(ks.begin(), ks.end()), ks.end());
            // (BEP 32: the nodes of the asked families -- the query's own family when it says none)
            bool w4 = from.is_v4(), w6 = !from.is_v4();
            if (const Value* w = a->get("want"); w && w->kind == Value::kList) {
                ++wants;
                w4 = w6 = false;
                for (const Value& x : w->list) { w4 = w4 || x.s == "n4"; w6 = w6 || x.s == "n6"; }
            }
            if (!from.is_v4()) ++queries_v6;
            Value ns, ns6;
            std::size_t n4 = 0, n6 = 0;
            for (std::size_t i = 0; i < ks.size(); ++i) {
                const Node& kn = nodes[ks[i]];
                if (kn.ep.is_v4() && w4 && n4 < 8) { ns.s += id_str(kn.id) + compact(kn.ep); ++n4; }
                if (!kn.ep.is_v4() && w6 && n6 < 8) { ns6.s += id_str(kn.id) + compact(kn.ep); ++n6; }
            }
            if (w4) r.dict.emplace_back("nodes", ns);
            if (w6) r.dict.emplace_back("nodes6", ns6);
            Value tok;
            tok.s = "tk" + addr_text(from);
            r.dict.emplace_back("token", tok);
            std::vector<Endpoint> vals = n.junk;
            if (auto s = n.store.find(target); s != n.store.end()) vals.insert(vals.end(), s->second.begin(), s->second.end());
            if (max_values && vals.size() > max_values) {
                std::shuffle(vals.begin(), vals.end(), rng);
                vals.resize(max_values);
            }
            if (!vals.empty()) {
                Value vl;
                vl.kind = Value::kList;
                for (const auto& e : vals) { Value x; x.s = compact(e); vl.list.push_back(x); }
                r.dict.emplace_back("values", vl);
            }
        } else if (q->s == "announce_peer") {
            const Value* ih = a->get("info_hash");
            const Value* tok = a->get("token");
            const Value* imp = a->get("implied_port");
            if (!ih || !tok || tok->s != "tk" + addr_text(from)) return;
            CHECK(imp && imp->i == 1);
            Id target{};
            std::copy(ih->s.begin(), ih->s.end(), target.begin());
            n.store[target].push_back(from);   // (implied_port: the sender's own port)
        } else {
            return;
        }
        Value m;
        m.kind = Value::kDict;
        m.dict.emplace_back("t", *t);
        Value ipv;   // (KRPC's "ip", BEP 42: how this node saw the asker)
        ipv.s = compact(from);
        m.dict.emplace_back("ip", ipv);
        Value y;
        y.s = "r";
        m.dict.emplace_back("y", y);
        m.dict.emplace_back("r", r);
        wire.emplace_back(to, from, encode(m));
    }
};

// one lookup run to its end on the fake DHT (and a HostFinder when `finder`): the simulated clock in 50 ms steps
struct Run {
    std::uint64_t now = 1000;
    std::vector<Endpoint> probed;
};
void run_lookup(FakeDht& net, Lookup& l, const Endpoint& me, HostFinder* finder, Run& run,
                const std::function<void(const Endpoint&)>& probe_answer, std::uint64_t limit_ms = 30000, const Endpoint& me6 = Endpoint()) {
    const std::uint64_t end = run.now + limit_ms;
    while (run.now < end) {
        l.tick(run.now);
        while (!net.wire.empty()) {
            auto [from, to, data] = net.wire.front();
            net.wire.pop_front();
            if (to == me || (!me6.unspecified() && to == me6)) l.receive(from, data, run.now);
        }
        if (finder) {
            finder->tick(l, run.now, [&](const Endpoint& e) {
                CHECK(usable(e));
                run.probed.push_back(e);
                probe_answer(e);
            });
            if (finder->state() == HostFinder::kFound || finder->state() == HostFinder::kNotFound) return;
        } else if (l.done()) {
            return;
        }
        run.now += 50;
    }
}
Lookup::Config config(const Id& target, const Endpoint& router, bool announce) {
    Lookup::Config c;
    c.target = target;
    for (std::size_t i = 0; i < 20; ++i) c.self[i] = static_cast<std::uint8_t>(i * 13 + (announce ? 1 : 2));
    c.bootstrap = {router};
    c.announce = announce;
    c.port = 47100;
    return c;
}
Lookup::Send sender(FakeDht& net, const Endpoint& me) {
    return [&net, me](const Endpoint& to, const std::string& d) { net.deliver(me, to, d); };
}
// (f2: a dual-stack copy -- each datagram from its socket of the destination's family, as LinkSocks sends)
Lookup::Send sender2(FakeDht& net, const Endpoint& me4, const Endpoint& me6) {
    return [&net, me4, me6](const Endpoint& to, const std::string& d) { net.deliver(to.is_v4() ? me4 : me6, to, d); };
}
const std::array<std::uint8_t, 8> kHostFp = {0x9C, 0x5A, 0x31, 0x07, 0xEE, 0x01, 0x02, 0x03};
// a test key's public half from a fingerprint's bytes, and its short code (salt zero unless given)
std::array<std::uint8_t, 32> pub_of(const std::array<std::uint8_t, 8>& fp) {
    std::array<std::uint8_t, 32> p{};
    std::copy(fp.begin(), fp.end(), p.begin());
    return p;
}
ShortCode code_of_fp(const std::array<std::uint8_t, 8>& fp, const CodeSalt& salt = {}) { return short_code_of(pub_of(fp), salt); }
}  // namespace

// the code from the key and its salt (2026-12-12): a new salt, a new code (the old one finds nobody: the host's
// answer gives the new); the presence from the whole key (the code's bits find no presence)
TEST(code_from_key_and_salt) {
    const CodeSalt s1{1, 2, 3, 4, 5, 6, 7, 8}, s2{1, 2, 3, 4, 5, 6, 7, 9};
    CHECK(code_of_fp(kHostFp, s1) == code_of_fp(kHostFp, s1));
    CHECK(code_of_fp(kHostFp, s1) != code_of_fp(kHostFp, s2));
    std::array<std::uint8_t, 8> other = kHostFp;
    other[7] ^= 1;
    CHECK(code_of_fp(other, s1) != code_of_fp(kHostFp, s1));
    const ShortCode old = code_of_fp(kHostFp, s1);
    HostFinder f;
    const Endpoint host(Addr::v4(0x51020304u, 47100));
    f.start(old, 0);
    f.verified(host, kHostFp, code_of_fp(kHostFp, s2));   // (not probed: ignored)
    CHECK(f.state() == HostFinder::kRunning);
    // the presence (item 8a: under a presence id): not the code's infohash, another id another hash
    CHECK(presence_hash_for(std::array<std::uint8_t, 16>{1, 2, 3}) != infohash_for(std::array<std::uint8_t, 32>{1, 2, 3}));
    CHECK(presence_hash_for(std::array<std::uint8_t, 16>{1, 2, 3}) != presence_hash_for(std::array<std::uint8_t, 16>{1, 2, 4}));
}

// test 6: JOIN WITH CODE's answer on the LAN -- the host by its code whether the lookup gave it or not; another code's not
TEST(finder_verified_on_the_lan) {
    const CodeSalt s1{1, 2, 3, 4, 5, 6, 7, 8}, s2{1, 2, 3, 4, 5, 6, 7, 9};
    HostFinder f;
    f.start(code_of_fp(kHostFp, s1), 0);
    const Endpoint lan_host(Addr::v4(0xC0A8010Au, 47100));
    f.verified_lan(Endpoint(Addr::v4(0xC0A8010Bu, 47100)), kHostFp, code_of_fp(kHostFp, s2));   // (another game on the network)
    CHECK(f.state() == HostFinder::kRunning);
    CHECK(f.verified_lan(lan_host, kHostFp, code_of_fp(kHostFp, s1)) && f.hosts_found() == 1);
    CHECK(f.state() == HostFinder::kRunning);   // (item 5: the others that answer the code, for kSettleMs)
    f.verified_lan(Endpoint(Addr::v4(0xC0A8010Cu, 47100)), kHostFp, code_of_fp(kHostFp, s1));   // (the same key: kept once)
    Lookup none;
    f.tick(none, HostFinder::kSettleMs + 10, [](const Addr&) {});
    CHECK(f.state() == HostFinder::kFound && f.host() == lan_host && f.hosts_found() == 1);
    // item 5: two keys that give one code (a forged one beside the real host): both listed, nothing joined
    const std::array<std::uint8_t, 8> other_fp{9, 9, 9, 9, 9, 9, 9, 9};
    const ShortCode shared = code_of_fp(kHostFp, s1);
    HostFinder g;
    g.start(shared, 0);
    CHECK(g.verified_lan(lan_host, kHostFp, shared) && g.verified_lan(Endpoint(Addr::v4(0xC0A8010Du, 47100)), other_fp, shared));
    g.tick(none, HostFinder::kSettleMs + 10, [](const Addr&) {});
    CHECK(g.state() == HostFinder::kAmbiguous && g.hosts_found() == 2);
}

TEST(short_code_text_and_parse) {
    const std::string t = short_code_text(code_of_fp(kHostFp));
    CHECK(t.size() == 9 && t[4] == '-');
    ShortCode c{};
    CHECK(parse_short_code(t, &c));
    CHECK(c == code_of_fp(kHostFp));
    std::string low = t;
    for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    ShortCode c2{};
    CHECK(parse_short_code(low, &c2) && c2 == c);   // lower case
    CHECK(!parse_short_code("ABCD-EFG", nullptr));        // seven
    CHECK(!parse_short_code("ABCD-EFGHJ", nullptr));      // nine
    CHECK(!parse_short_code("ABCD-EFG!", nullptr));
    CHECK(parse_short_code("0OIL-1111", &c2) && parse_short_code("0011-1111", &c) && c == c2);   // look-alikes
    std::array<std::uint8_t, 8> other = kHostFp;
    other[4] ^= 1;
    CHECK(parse_short_code(t, &c) && c != code_of_fp(other));
    // the DHT keys: from the code's secret (Argon2id), never the code's 40 bits -- one secret a code, another code another
    // secret; the game's key and the rendezvous key apart
    const CodeSecret sc = code_secret_of(c);
    ShortCode d = c;
    d[0] ^= 1;
    const CodeSecret sd = code_secret_of(d);
    CHECK(sc != CodeSecret{} && sc == code_secret_of(c) && sd != sc);
    CHECK(infohash_for(sc) == infohash_for(code_secret_of(c)) && infohash_for(sd) != infohash_for(sc));
    CHECK(rendezvous_hash(sc) != infohash_for(sc));
    std::array<std::uint8_t, 32> padded{};   // (the code's bytes alone in its place: not the code's key)
    std::copy(c.begin(), c.end(), padded.begin());
    CHECK(b3native::online::dht::infohash_for(padded) != infohash_for(sc));
}

TEST(bencode_round_trip_and_limits) {
    Value v;
    CHECK(decode("d1:ad2:id3:abce1:q9:get_peers1:t2:xy1:y1:qe", &v));
    CHECK(v.get("q") && v.get("q")->s == "get_peers" && v.get("a")->get("id")->s == "abc");
    CHECK(encode(v) == "d1:ad2:id3:abce1:q9:get_peers1:t2:xy1:y1:qe");
    CHECK(decode("li-42ei7ee", &v) && v.list.size() == 2 && v.list[0].i == -42);
    CHECK(!decode("d1:a", &v));                     // cut short
    CHECK(!decode("5:abc", &v));                    // a string past the end
    CHECK(!decode("i12", &v));
    CHECK(!decode("ie", &v));
    CHECK(!decode("i1ex", &v));                     // trailing bytes
    CHECK(!decode(std::string(20, 'l') + std::string(20, 'e'), &v));   // too deep
    std::string many = "l";
    for (int i = 0; i < 700; ++i) many += "i1e";
    CHECK(!decode(many + "e", &v));                 // too many items
    CHECK(!decode(std::string(3000, 'x'), &v));     // too big
}

// replies taken only from the node asked, with the transaction id of its query in flight (a random one); a node's own
// query ("y":"q") never answered nor taken; bencode fuzz: cut short, 1000 deep, huge lengths, random bytes changed
TEST(replies_matched_and_bencode_fuzzed) {
    FakeDht net(30, 8);
    ShortCode code{};
    parse_short_code(short_code_text(code_of_fp(kHostFp)), &code);
    const Endpoint me(Addr::v4(0x52020304u, 51000));
    Lookup l;
    std::vector<std::pair<Endpoint, std::string>> sent;
    Run run;
    Lookup::Config c = config(infohash_for(code), net.router(), false);
    l.start(c, run.now, [&](const Endpoint& to, const std::string& d) { sent.emplace_back(to, d); });
    l.tick(run.now);
    CHECK(sent.size() == 1);
    Value q;
    CHECK(decode(sent[0].second, &q) && q.get("t") && q.get("t")->s.size() == 2);
    const std::string tid = q.get("t")->s;
    const std::string id20(20, 'x');
    const std::string reply = "d1:rd2:id20:" + id20 + "e1:t2:" + tid + "1:y1:re";
    CHECK(!l.receive(Addr::v4(0x0B000001u, 6881), reply, run.now));                        // (another source: not taken)
    std::string wrong = tid;
    wrong[0] ^= 1;
    CHECK(!l.receive(sent[0].first, "d1:rd2:id20:" + id20 + "e1:t2:" + wrong + "1:y1:re", run.now));   // (another id)
    CHECK(!l.receive(sent[0].first, "d1:ad2:id20:" + id20 + "e1:q4:ping1:t2:" + tid + "1:y1:qe", run.now));   // (a query)
    CHECK(l.receive(sent[0].first, reply, run.now) && l.replies() == 1);
    CHECK(l.receive(sent[0].first, reply, run.now) && l.replies() == 1);           // (once)
    // ids differ query to query (random)
    std::set<std::string> ids;
    for (int i = 0; i < 20; ++i) {
        Lookup m;
        std::string got;
        m.start(c, run.now, [&](const Endpoint&, const std::string& d) { got = d; });
        m.tick(run.now);
        Value v;
        if (decode(got, &v) && v.get("t")) ids.insert(v.get("t")->s);
    }
    CHECK(ids.size() >= 15);
    // fuzz
    Value v;
    CHECK(!decode(std::string(1000, 'l') + std::string(1000, 'e'), &v));         // 1000 deep
    CHECK(!decode(std::string(1000, 'd'), &v));
    CHECK(!decode("99999999999:x", &v) && !decode("4294967296:abc", &v) && !decode("2:a", &v));   // huge / past the end
    CHECK(!decode("i99999999999999999999999e", &v));
    CHECK(!decode("d3:abc", &v) && !decode("d1:a1:bi", &v));                       // cut short
    std::mt19937 rng(11);
    for (int i = 0; i < 5000; ++i) {   // (random bytes changed in a real reply: never a crash, never more than the limits)
        std::string d = reply + "";
        const int edits = 1 + static_cast<int>(rng() % 4);
        for (int e = 0; e < edits; ++e) d[rng() % d.size()] = static_cast<char>(rng());
        if (rng() % 3 == 0) d.resize(rng() % d.size());
        Value x;
        if (decode(d, &x)) CHECK(encode(x).size() <= kMaxMessage * 2);
        l.receive(sent[0].first, d, run.now);
    }
    CHECK(l.replies() == 1);
}

TEST(only_public_unicast_endpoints) {
    auto ip = [](unsigned a, unsigned b, unsigned c, unsigned d) { return a << 24 | b << 16 | c << 8 | d; };
    for (std::uint32_t bad : {ip(10, 1, 2, 3), ip(172, 16, 0, 1), ip(172, 31, 255, 254), ip(192, 168, 1, 20), ip(127, 0, 0, 1),
                              ip(169, 254, 3, 4), ip(100, 64, 0, 1), ip(100, 127, 255, 255), ip(224, 0, 0, 1), ip(239, 1, 2, 3),
                              ip(255, 255, 255, 255), ip(240, 0, 0, 1), ip(0, 0, 0, 0), ip(0, 1, 2, 3), ip(192, 0, 2, 7),
                              ip(198, 51, 100, 1), ip(203, 0, 113, 9), ip(198, 18, 0, 1), ip(192, 0, 0, 9)})
        CHECK(!public_unicast(bad));
    for (std::uint32_t good : {ip(8, 8, 8, 8), ip(1, 1, 1, 1), ip(100, 63, 255, 255), ip(100, 128, 0, 1), ip(172, 15, 0, 1),
                               ip(172, 32, 0, 1), ip(192, 169, 0, 1), ip(223, 255, 255, 254), ip(203, 0, 114, 1)})
        CHECK(public_unicast(good));
    CHECK(!usable(Addr::v4(ip(8, 8, 8, 8), 0)));
    CHECK(usable(Addr::v4(ip(8, 8, 8, 8), 47100)));
    // a lookup never asks a bad node, nor gives a bad endpoint
    FakeDht net(40, 10);
    ShortCode code{};
    parse_short_code(short_code_text(code_of_fp(kHostFp)), &code);
    const Id target = infohash_for(code);
    net.nodes[0].junk = {Addr::v4(ip(192, 168, 1, 1), 47100), Addr::v4(ip(127, 0, 0, 1), 47100), Addr::v4(ip(8, 8, 8, 8), 0), Addr::v4(ip(100, 64, 1, 1), 47100),
                         Addr::v4(ip(224, 0, 0, 251), 5353), Addr::v4(ip(10, 0, 0, 1), 47100)};
    Lookup l;
    const Endpoint me(Addr::v4(ip(60, 0, 0, 1), 47100));
    Run run;
    l.start(config(target, Addr::v4(ip(192, 168, 0, 1), 6881), false), run.now, sender(net, me));   // (a private router: not asked)
    run_lookup(net, l, me, nullptr, run, nullptr);
    CHECK(l.done() && l.queries_sent() == 0);
    l.start(config(target, net.router(), false), run.now, sender(net, me));
    run_lookup(net, l, me, nullptr, run, nullptr);
    CHECK(l.done() && l.queries_sent() > 1 && l.ranked_peers().empty());   // (every junk endpoint refused)
}

TEST(announce_then_find_the_host) {
    FakeDht net(150, 30);
    ShortCode code{};
    parse_short_code(short_code_text(code_of_fp(kHostFp)), &code);
    const Id target = infohash_for(code);
    const Endpoint host(Addr::v4(0x51020304u, 47100)), joiner(Addr::v4(0x52020304u, 51000));
    Run run;
    Lookup a;
    a.start(config(target, net.router(), true), run.now, sender(net, host));
    run_lookup(net, a, host, nullptr, run, nullptr);
    CHECK(a.done() && a.announces_sent() >= 4 && a.queries_sent() <= 150);
    Lookup l;
    HostFinder f;
    l.start(config(target, net.router(), false), run.now, sender(net, joiner));
    f.start(code, run.now);
    const std::uint64_t t0 = run.now;
    run_lookup(net, l, joiner, &f, run, [&](const Endpoint& e) { if (e == host) f.verified(e, kHostFp, code_of_fp(kHostFp)); });
    CHECK(f.state() == HostFinder::kFound && f.host() == host && f.host_fingerprint() == kHostFp);
    CHECK(run.probed.size() == 1);                   // (the host first: given by the most nodes)
    CHECK(run.now - t0 <= HostFinder::kFindMs);
}

// the test 6: a hosting copy probed back 16 strangers its rendezvous key gave, all on its own port -- nodes that
// hand out made-up values for any key. Only trusted endpoints are ranked: given by two nodes or more, or by one that is not
// a suspect and gave at most vouch_values; a lone node's single value (the checks' stand-in DHT) is still believed
TEST(made_up_values_left_out) {
    FakeDht net(300, 30);
    const Id target = rendezvous_hash(ShortCode{7, 7, 7, 7, 7});
    const Endpoint joiner(Addr::v4(0x52020304u, 51000)), host(Addr::v4(0x51020304u, 47100));
    // the joiner's real announce at the 8 closest nodes (as an announce goes); three poisoning nodes among the next
    // closest (the walk asks them): 60 made-up endpoints each on the host's own port, whatever the key
    std::vector<std::size_t> idx(net.nodes.size());
    for (std::size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) { return closer(target, net.nodes[a].id, net.nodes[b].id); });
    for (std::size_t i = 0; i < 8; ++i) net.nodes[idx[i]].store[target].push_back(joiner);
    for (std::size_t n : {idx[1], idx[5], idx[9]})
        for (std::uint32_t i = 0; i < 60; ++i) net.nodes[n].junk.push_back(Addr::v4(0x5A000000u + i * 7919u + std::uint32_t(n), 47100));
    Run run;
    Lookup l;
    l.start(config(target, net.router(), false), run.now, sender(net, host));
    run_lookup(net, l, host, nullptr, run, nullptr);
    const auto ranked = l.ranked_peers();
    CHECK(l.done() && ranked.size() == 1 && ranked[0].first == joiner && ranked[0].second >= 2);
    CHECK(l.untrusted_peers() >= 60);   // (the poisoners' made-up endpoints: left out)
    // the checks' stand-in: one node, one value -- believed
    Lookup s1;
    std::vector<std::pair<Endpoint, std::string>> sent;
    Lookup::Config c1 = config(target, Addr::v4(0x32000001u, 6881), false);
    s1.start(c1, 1000, [&](const Endpoint& to, const std::string& d) { sent.emplace_back(to, d); });
    s1.tick(1000);
    Value qv;
    CHECK(!sent.empty() && decode(sent[0].second, &qv) && qv.get("t"));
    Id nid{};
    nid.fill(0x33);
    const std::string reply = "d1:rd2:id20:" + id_str(nid) + "5:nodes0:5:token2:tk6:valuesl6:" + compact(joiner) + "ee1:t2:" + qv.get("t")->s + "1:y1:re";
    CHECK(s1.receive(Addr::v4(0x32000001u, 6881), reply, 1010));
    CHECK(s1.ranked_peers().size() == 1 && s1.ranked_peers()[0].first == joiner);
}

// the test 6 (two copies behind one router that does not loop back): a walk learns this copy's outside address
// from the nodes (seen_as); a later walk given it (Config::own) ranks endpoints at that address last -- tried after the
// others, though more nodes gave it
TEST(own_outside_address_ranked_last) {
    FakeDht net(300, 30);
    const Id target = infohash_for(ShortCode{4, 4, 4, 4, 4});
    const Endpoint me(Addr::v4(0xCA90AED8u, 47100));                 // (this copy: 202.144.174.216)
    const Endpoint same_router(Addr::v4(0xCA90AED8u, 47101));        // (another copy behind the same router)
    const Endpoint elsewhere(Addr::v4(0x51020304u, 47100));
    std::vector<std::size_t> idx(net.nodes.size());
    for (std::size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) { return closer(target, net.nodes[a].id, net.nodes[b].id); });
    for (std::size_t i = 0; i < 8; ++i) net.nodes[idx[i]].store[target].push_back(same_router);   // (given by 8)
    for (std::size_t i = 0; i < 3; ++i) net.nodes[idx[i]].store[target].push_back(elsewhere);     // (given by 3)
    Run run;
    Lookup first;
    first.start(config(target, net.router(), false), run.now, sender(net, me));
    run_lookup(net, first, me, nullptr, run, nullptr);
    CHECK(first.seen_as() == with_port(me, 0));
    auto r1 = first.ranked_peers();
    CHECK(r1.size() == 2 && r1[0].first == same_router);   // (not known yet: the most given first)
    Lookup second;
    Lookup::Config c = config(target, net.router(), false);
    c.own = first.seen_as();
    second.start(c, run.now, sender(net, me));
    run_lookup(net, second, me, nullptr, run, nullptr);
    auto r2 = second.ranked_peers();
    CHECK(r2.size() == 2 && r2[0].first == elsewhere && r2[1].first == same_router);
    // (one per family: the IPv4 address given as own6's partner -- an unrelated IPv6 address in own6, the IPv4 one in own --
    //  still ranks the router's endpoint last; and given in own6's place alone, an IPv6 own leaves the IPv4 order alone)
    Lookup third;
    Lookup::Config c3 = config(target, net.router(), false);
    c3.own = first.seen_as();
    c3.own6 = v6ep(9, 0);
    third.start(c3, run.now, sender(net, me));
    run_lookup(net, third, me, nullptr, run, nullptr);
    auto r3 = third.ranked_peers();
    CHECK(r3.size() == 2 && r3[0].first == elsewhere && r3[1].first == same_router);
}

// IPv6 step f2 (BEP 32): a copy with IPv6 asks both families (want n4 n6) and takes nodes6 and 18-byte values (a tie:
// the IPv6 endpoint first); one without IPv6 asks as before, ignores both, and never queries an IPv6 node
TEST(bep32_query_and_reply) {
    const Endpoint r4 = Addr::v4(0x32000001u, 6881), r6 = v6ep(2, 6881);
    Id node_id{};
    node_id[0] = 0x77;
    for (const bool v6 : {true, false}) {
        Lookup::Config c = config(Id{}, r4, false);
        c.bootstrap = {r4, r6};
        c.v6 = v6;
        std::vector<std::pair<Endpoint, std::string>> sent;
        Lookup l;
        l.start(c, 1000, [&](const Endpoint& to, const std::string& d) { sent.emplace_back(to, d); });
        l.tick(1000);
        CHECK(sent.size() == (v6 ? 2u : 1u));
        bool to6 = false;
        for (const auto& [to, d] : sent) {
            to6 = to6 || !to.is_v4();
            CHECK((d.find("4:wantl2:n42:n6e") != std::string::npos) == v6);
        }
        CHECK(to6 == v6);
        // the IPv4 router's reply: a node in nodes6, an IPv4 and an IPv6 value
        const auto& [to0, q0] = sent[0];
        CHECK(to0 == r4);
        Value qv;
        CHECK(decode(q0, &qv) && qv.get("t"));
        const Endpoint v4peer = Addr::v4(0x51020304u, 47100), v6peer = v6ep(0x51, 47100), v6node = v6ep(9, 6881);
        std::string reply = "d1:rd2:id20:" + id_str(node_id) + "6:nodes638:" + id_str(node_id) + compact(v6node) + "5:token2:tk6:valuesl6:" +
                            compact(v4peer) + "18:" + compact(v6peer) + "ee1:t2:" + qv.get("t")->s + "1:y1:re";
        CHECK(l.receive(r4, reply, 1010));
        const auto ranked = l.ranked_peers();
        CHECK(ranked.size() == (v6 ? 2u : 1u));
        if (v6) CHECK(ranked[0].first == v6peer && ranked[1].first == v4peer);   // (a tie: IPv6 first)
        else CHECK(ranked[0].first == v4peer);
        sent.clear();
        for (std::uint64_t t = 1020; t < 4000; t += 50) l.tick(t);
        bool asked_node6 = false;
        for (const auto& [to, d] : sent) asked_node6 = asked_node6 || to == v6node;
        CHECK(asked_node6 == v6);
    }
}

// the review of f2: each family keeps its own share of max_nodes -- a burst of close IPv4 nodes (one reply's 40, the
// list holding 20) leaves the far IPv6 ones in the walk: they are still asked
TEST(each_family_keeps_its_share_of_the_list) {
    const Endpoint r4 = Addr::v4(0x32000001u, 6881);
    Id target{};
    Lookup::Config c = config(target, r4, false);
    c.v6 = true;
    c.max_nodes = 20;
    std::vector<std::pair<Endpoint, std::string>> sent;
    Lookup l;
    l.start(c, 1000, [&](const Endpoint& to, const std::string& d) { sent.emplace_back(to, d); });
    l.tick(1000);
    CHECK(sent.size() == 1);
    Value qv;
    CHECK(decode(sent[0].second, &qv) && qv.get("t"));
    std::string n4, n6;
    for (std::uint32_t i = 0; i < 40; ++i) {   // (close to the target: ids 00 00 ..i)
        Id id{};
        id[19] = static_cast<std::uint8_t>(i + 1);
        n4 += id_str(id) + compact(Addr::v4(0x33000000u + i, 6881));
    }
    for (std::uint32_t i = 0; i < 5; ++i) {    // (far: ids ff ..)
        Id id{};
        id.fill(0xFF);
        id[19] = static_cast<std::uint8_t>(i);
        n6 += id_str(id) + compact(v6ep(0x100 + i, 6881));
    }
    Id rid{};
    rid.fill(0x80);
    const std::string reply = "d1:rd2:id20:" + id_str(rid) + "5:nodes" + std::to_string(n4.size()) + ":" + n4 + "6:nodes6" +
                              std::to_string(n6.size()) + ":" + n6 + "5:token2:tke1:t2:" + qv.get("t")->s + "1:y1:re";
    CHECK(l.receive(r4, reply, 1010));
    std::size_t to6 = 0;
    for (std::uint64_t t = 1020; t < 9000 && !l.done(); t += 50) {
        sent.clear();
        l.tick(t);
        for (const auto& [to, d] : sent) to6 += !to.is_v4();
    }
    CHECK(to6 == 5);   // (every IPv6 node asked: none pushed out by the IPv4 burst)
}

// review: the host's rendezvous walk every kRvWalkMs, each from the last walk's closest nodes, as
// rendezvous_tick does -- the queries one such walk sends, on a 3000-node fake DHT with a quarter of its nodes silent.
// Measured (2026-12-16): the first walk 14 (IPv4) / 20 (both families), then 10 / 16 each (about 1.3 / 2 a second at
// one walk every 8 s). Kept as a bound, not capped (agreed with online): a steady walk starts from the last walk's
// closest answering nodes; it asks k per family plus the few new closer nodes they return -- a tighter walk would only
// risk missing a joiner whose announce landed on a node one step out
TEST(rendezvous_walk_queries_measured) {
    for (const unsigned six : {0u, 5u}) {
        FakeDht net(3000, 30, six);
        for (std::size_t i = 2; i < net.nodes.size(); i += 4) net.nodes[i].dead = true;
        const Id target = rendezvous_hash(ShortCode{3, 1, 4, 1, 5});
        const Endpoint h4 = Addr::v4(0x51020304u, 47100), h6 = v6ep(0x51, 47100);
        std::vector<Endpoint> boot = {net.router()};
        if (six) boot.push_back(net.router6());
        for (int walk = 0; walk < 5; ++walk) {
            Run run;
            Lookup l;
            Lookup::Config c = config(target, net.router(), false);
            c.bootstrap = boot;
            c.v6 = six != 0;
            c.deadline_ms = 4000;
            l.start(c, run.now, sender2(net, h4, h6));
            run_lookup(net, l, h4, nullptr, run, nullptr, 30000, h6);
            const auto near = l.closest_answered_endpoints(8);
            if (!near.empty()) boot = near;
            if (walk > 0) CHECK(l.queries_sent() <= (six ? 20u : 12u));
        }
    }
}

// IPv6 step f2: one walk over both families, on an IPv4-heavy and an IPv6-heavy fake DHT: it converges well before its
// deadline, the families take turns (each queried), the announce goes to the k closest that answered of each family
// (an IPv6 node keeps the host's IPv6 source, an IPv4 node its IPv4 one), and a dual-stack joiner finds both
TEST(dual_family_walk_converges) {
    for (const unsigned six : {2u, 8u}) {
        FakeDht net(300, 30, six);
        const Id target = infohash_for(ShortCode{1, 2, 3, 4, 5});
        const Endpoint h4 = Addr::v4(0x51020304u, 47100), h6 = v6ep(0x51, 47100);
        Run run;
        Lookup a;
        Lookup::Config c = config(target, net.router(), true);
        c.bootstrap = {net.router(), net.router6()};
        c.v6 = true;
        a.start(c, run.now, sender2(net, h4, h6));
        const std::uint64_t t0 = run.now;
        run_lookup(net, a, h4, nullptr, run, nullptr, 30000, h6);
        CHECK(a.done() && run.now - t0 < c.deadline_ms);   // (converged, not cut off)
        CHECK(net.queries_v6 > 0 && net.queries_v6 < a.queries_sent() && net.wants == a.queries_sent());
        std::vector<Endpoint> want = a.closest_answered_endpoints(c.k), got = a.announced_to();
        std::sort(want.begin(), want.end());
        std::sort(got.begin(), got.end());
        CHECK(got == want);
        std::size_t got6 = 0;
        for (const Endpoint& e : got) got6 += !e.is_v4();
        CHECK(got6 == c.k && got.size() == 2 * c.k);   // (k of each)
        std::size_t stored4 = 0, stored6 = 0;
        for (const auto& n : net.nodes)
            if (auto it = n.store.find(target); it != n.store.end())
                for (const Endpoint& e : it->second) { CHECK(e.is_v4() == n.ep.is_v4()); (e.is_v4() ? stored4 : stored6) += 1; }
        CHECK(stored4 == c.k && stored6 == c.k);
        // a dual-stack joiner: both of the host's endpoints
        Lookup l;
        Lookup::Config cj = config(target, net.router(), false);
        cj.bootstrap = {net.router(), net.router6()};
        cj.v6 = true;
        const Endpoint j4 = Addr::v4(0x52020304u, 51000), j6 = v6ep(0x52, 51000);
        l.start(cj, run.now, sender2(net, j4, j6));
        run_lookup(net, l, j4, nullptr, run, nullptr, 30000, j6);
        bool f4 = false, f6 = false;
        for (const auto& [e, n] : l.ranked_peers()) { f4 = f4 || e == h4; f6 = f6 || e == h6; }
        CHECK(l.done() && f4 && f6);
    }
}

// IPv6 step f2: a host only IPv6 nodes hold is found by a joiner with IPv6; one without asks no IPv6 node and finds none
TEST(a_host_only_v6_nodes_hold) {
    FakeDht net(200, 30, 5);
    const Id target = infohash_for(ShortCode{9, 8, 7, 6, 5});
    const Endpoint h6 = v6ep(0x51, 47100);
    for (auto& n : net.nodes) if (!n.ep.is_v4()) n.store[target].push_back(h6);
    for (const bool v6 : {true, false}) {
        net.queries_v6 = 0;
        Run run;
        Lookup l;
        Lookup::Config c = config(target, net.router(), false);
        c.bootstrap = {net.router(), net.router6()};
        c.v6 = v6;
        const Endpoint j4 = Addr::v4(0x52020304u, 51000), j6 = v6ep(0x52, 51000);
        l.start(c, run.now, sender2(net, j4, j6));
        run_lookup(net, l, j4, nullptr, run, nullptr, 30000, j6);
        const auto ranked = l.ranked_peers();
        CHECK(l.done());
        if (v6) CHECK(!ranked.empty() && ranked[0].first == h6);
        else CHECK(ranked.empty() && net.queries_v6 == 0);
    }
}

TEST(junk_ahead_of_the_host_and_forged_hosts) {
    FakeDht net(150, 30);
    ShortCode code{};
    parse_short_code(short_code_text(code_of_fp(kHostFp)), &code);
    const Id target = infohash_for(code);
    const Endpoint host(Addr::v4(0x51020304u, 47100)), joiner(Addr::v4(0x52020304u, 51000));
    Run run;
    Lookup a;
    a.start(config(target, net.router(), true), run.now, sender(net, host));
    run_lookup(net, a, host, nullptr, run, nullptr);
    // 60 dead endpoints from each of a few nodes (and a forged host among them, answering with another key)
    const Endpoint forged(Addr::v4(0x53000001u, 47100));
    for (std::size_t n = 0; n < net.nodes.size(); n += 37) {
        for (std::uint32_t i = 0; i < 60; ++i) net.nodes[n].junk.push_back(Addr::v4(0x5A000000u + i, 47100));
        net.nodes[n].junk.insert(net.nodes[n].junk.begin(), forged);
    }
    std::array<std::uint8_t, 8> forged_fp = kHostFp;
    forged_fp[3] ^= 0x40;   // (another key: another code)
    Lookup l;
    HostFinder f;
    l.start(config(target, net.router(), false), run.now, sender(net, joiner));
    f.start(code, run.now);
    const std::uint64_t t0 = run.now;
    run_lookup(net, l, joiner, &f, run, [&](const Endpoint& e) {
        if (e == host) f.verified(e, kHostFp, code_of_fp(kHostFp));
        if (e == forged) f.verified(e, forged_fp, code_of_fp(forged_fp));
    });
    CHECK(f.state() == HostFinder::kFound || f.state() == HostFinder::kNotFound);   // never a hang
    CHECK(f.state() == HostFinder::kFound && f.host() == host);                     // (here: found)
    CHECK(l.ranked_peers().size() > 50);                                            // (the junk did come)
    CHECK(l.ranked_peers().front().first == host);
    CHECK(run.probed.size() <= HostFinder::kMaxProbes);
    CHECK(run.now - t0 <= HostFinder::kFindMs);
    // a host gone (its entries stale), the forged one still there: not found, within the time, at most 8 probes, 2 a second
    for (auto& n : net.nodes) n.store.clear();
    Lookup l2;
    HostFinder f2;
    Run run2;
    run2.now = run.now;
    l2.start(config(target, net.router(), false), run2.now, sender(net, joiner));
    f2.start(code, run2.now);
    const std::uint64_t t1 = run2.now;
    run_lookup(net, l2, joiner, &f2, run2, [&](const Endpoint& e) { if (e == forged) f2.verified(e, forged_fp, code_of_fp(forged_fp)); });
    CHECK(f2.state() == HostFinder::kNotFound);
    // (each endpoint up to kTries sends, kMaxProbes endpoints; the forged one refused once, never probed again)
    std::vector<Endpoint> distinct = run2.probed;
    std::sort(distinct.begin(), distinct.end());
    distinct.erase(std::unique(distinct.begin(), distinct.end()), distinct.end());
    CHECK(f2.refused() == 1 && distinct.size() <= HostFinder::kMaxProbes && run2.probed.size() <= HostFinder::kMaxProbes * HostFinder::kTries);
    CHECK(std::count(run2.probed.begin(), run2.probed.end(), forged) == 1);
    CHECK(run2.now - t1 <= HostFinder::kFindMs);
}

// as the real DHT is: many nodes silent (gone, or behind a router); the walk must still reach the host's closest
// nodes within the deadline (one real announce and lookup found 16 replies to 29 queries in 8 s)
TEST(found_with_many_silent_nodes) {
    unsigned found = 0;
    for (unsigned seed = 1; seed <= 10; ++seed) {
        FakeDht net(400, 16);
        net.rng.seed(seed);
        for (std::size_t i = 1; i < net.nodes.size(); ++i) net.nodes[i].dead = net.rng() % 100 < 45;
        ShortCode code{};
        std::array<std::uint8_t, 8> fp = kHostFp;
        fp[0] = static_cast<std::uint8_t>(seed);
        parse_short_code(short_code_text(code_of_fp(fp)), &code);
        const Id target = infohash_for(code);
        const Endpoint host(Addr::v4(0x51020304u, 47100)), joiner(Addr::v4(0x52020304u, 51000));
        Run run;
        Lookup a;
        a.start(config(target, net.router(), true), run.now, sender(net, host));
        run_lookup(net, a, host, nullptr, run, nullptr);
        Lookup l;
        HostFinder f;
        l.start(config(target, net.router(), false), run.now, sender(net, joiner));
        f.start(code, run.now);
        // (a reply takes 100-300 ms here, as on the internet)
        const std::uint64_t t0 = run.now, end = run.now + 20000;
        std::deque<std::tuple<std::uint64_t, Endpoint, Endpoint, std::string>> late;
        while (run.now < end && f.state() == HostFinder::kRunning) {
            l.tick(run.now);
            while (!net.wire.empty()) {
                auto [from, to, d] = net.wire.front();
                net.wire.pop_front();
                late.emplace_back(run.now + 100 + net.rng() % 200, from, to, d);
            }
            for (auto it = late.begin(); it != late.end();)
                if (std::get<0>(*it) <= run.now) { if (std::get<2>(*it) == joiner) l.receive(std::get<1>(*it), std::get<3>(*it), run.now); it = late.erase(it); }
                else ++it;
            f.tick(l, run.now, [&](const Endpoint& e) { if (e == host) f.verified(e, fp, code_of_fp(fp)); });
            run.now += 20;
        }
        CHECK(run.now - t0 <= HostFinder::kFindMs + 20);
        if (f.state() == HostFinder::kFound) ++found;
    }
    CHECK(found >= 9);
}

// FRIENDS' presence (2026-12-12): its own key (not the short code's), announced while in ONLINE, found by a friend
TEST(presence_announced_and_found) {
    FakeDht net(150, 30);
    ShortCode code{};
    parse_short_code(short_code_text(code_of_fp(kHostFp)), &code);
    CHECK(presence_hash_for(std::array<std::uint8_t, 16>{1, 2, 3}) != infohash_for(code));
    const Endpoint friend_ep(Addr::v4(0x51020304u, 47100)), me(Addr::v4(0x52020304u, 51000));
    Run run;
    Lookup a;
    a.start(config(presence_hash_for(std::array<std::uint8_t, 16>{1, 2, 3}), net.router(), true), run.now, sender(net, friend_ep));
    run_lookup(net, a, friend_ep, nullptr, run, nullptr);
    CHECK(a.announces_sent() >= 4);
    Lookup l;
    l.start(config(presence_hash_for(std::array<std::uint8_t, 16>{1, 2, 3}), net.router(), false), run.now, sender(net, me));
    run_lookup(net, l, me, nullptr, run, nullptr);
    CHECK(!l.ranked_peers().empty() && l.ranked_peers().front().first == friend_ep);
    Lookup other;   // (the short code's key: not the presence)
    other.start(config(infohash_for(code), net.router(), false), run.now, sender(net, me));
    run_lookup(net, other, me, nullptr, run, nullptr);
    CHECK(other.ranked_peers().empty());
}

// a DHT of 50000 nodes with Kademlia-like tables (each node: up to 8 contacts per shared-prefix length), no sockets: a
// walk from one router reaches the true 8 closest to the target within about 60 queries (2026-12-12: the real
// walks did not converge)
namespace {
unsigned prefix_bits(const Id& a, const Id& b) {
    for (unsigned i = 0; i < 20; ++i) {
        const std::uint8_t x = a[i] ^ b[i];
        if (x) { unsigned n = i * 8; for (int bit = 7; bit >= 0 && !(x >> bit & 1); --bit) ++n; return n; }
    }
    return 160;
}
struct BigDht {
    std::vector<Id> ids;
    std::vector<std::vector<std::uint32_t>> contacts;
    std::vector<bool> silent;
    explicit BigDht(std::size_t n, unsigned silent_pct, std::uint32_t seed) {
        std::mt19937 rng(seed);
        ids.resize(n);
        for (auto& id : ids) for (auto& b : id) b = static_cast<std::uint8_t>(rng());
        std::sort(ids.begin(), ids.end());
        contacts.resize(n);
        silent.resize(n);
        for (std::size_t i = 1; i < n; ++i) silent[i] = rng() % 100 < silent_pct;
        for (std::size_t i = 0; i < n; ++i) {
            for (unsigned b = 0; b < 24; ++b) {   // the nodes sharing exactly b bits with i: one sorted range
                Id lo = ids[i];
                lo[b / 8] ^= static_cast<std::uint8_t>(0x80 >> (b % 8));
                for (unsigned k = b + 1; k < 160; ++k) lo[k / 8] &= static_cast<std::uint8_t>(~(0x80 >> (k % 8)));
                Id hi = lo;
                for (unsigned k = b + 1; k < 160; ++k) hi[k / 8] |= static_cast<std::uint8_t>(0x80 >> (k % 8));
                const auto a = std::lower_bound(ids.begin(), ids.end(), lo), z = std::upper_bound(ids.begin(), ids.end(), hi);
                const std::size_t cnt = static_cast<std::size_t>(z - a);
                for (std::size_t t = 0; t < std::min<std::size_t>(8, cnt); ++t)
                    contacts[i].push_back(static_cast<std::uint32_t>((a - ids.begin()) + static_cast<std::ptrdiff_t>(cnt <= 8 ? t : rng() % cnt)));
            }
        }
    }
    Endpoint ep(std::size_t i) const { return Addr::v4(0x0A000000u + 0x01000000u + static_cast<std::uint32_t>(i + 1), 6881); }   // (11.x.x.x)
    std::size_t at(const Endpoint& e) const { return e.ip4() - 0x0B000001u; }
};
}  // namespace

TEST(converges_on_a_large_dht) {
    for (unsigned silent : {0u, 30u}) {
        BigDht net(50000, silent, 1234 + silent);
        unsigned exact = 0, runs = 0;
        std::size_t most = 0;
        for (std::uint32_t r = 0; r < 6; ++r) {
            Id target{};
            std::mt19937 rng(r * 77 + silent);
            for (auto& b : target) b = static_cast<std::uint8_t>(rng());
            std::deque<std::pair<Endpoint, std::string>> wire;
            const Endpoint me(Addr::v4(0x52020304u, 51000));
            Lookup l;
            Lookup::Config c;
            c.target = target;
            c.self[0] = 1;
            c.bootstrap = {net.ep(0)};
            std::uint64_t now = 1000;
            l.start(c, now, [&](const Endpoint& to, const std::string& d) {
                const std::size_t i = net.at(to);
                if (i >= net.ids.size() || net.silent[i]) return;
                Value v;
                if (!decode(d, &v)) return;
                const Value* t = v.get("t");
                std::vector<std::uint32_t> ks = net.contacts[i];
                std::sort(ks.begin(), ks.end(), [&](std::uint32_t x, std::uint32_t y) { return closer(target, net.ids[x], net.ids[y]); });
                std::string nodes;
                for (std::size_t k = 0; k < ks.size() && k < 8; ++k) nodes += id_str(net.ids[ks[k]]) + compact(net.ep(ks[k]));
                wire.emplace_back(to, "d1:rd2:id20:" + id_str(net.ids[i]) + "5:nodes" + std::to_string(nodes.size()) + ":" + nodes + "e1:t2:" + t->s + "1:y1:re");
            });
            while (!l.done() && now < 1000 + 20000) {
                l.tick(now);
                while (!wire.empty()) { auto [f, d] = wire.front(); wire.pop_front(); l.receive(f, d, now); }
                now += 50;
            }
            // the true 8 closest answering nodes against the walk's 8 closest answered
            std::vector<std::uint32_t> all;
            for (std::uint32_t i = 0; i < net.ids.size(); ++i) if (!net.silent[i]) all.push_back(i);
            std::partial_sort(all.begin(), all.begin() + 8, all.end(), [&](std::uint32_t x, std::uint32_t y) { return closer(target, net.ids[x], net.ids[y]); });
            const auto got = l.closest_answered(8);
            unsigned same = 0;
            for (std::size_t k = 0; k < 8; ++k)
                for (const auto& g : got) same += g == net.ids[all[k]];
            exact += same >= 7;
            ++runs;
            most = std::max(most, l.queries_sent());
            std::printf("    %u%% silent: %zu queries, %u of the true 8 closest reached, best prefix %u bits\n", silent, l.queries_sent(), same,
                        got.empty() ? 0u : prefix_bits(got.front(), target));
        }
        CHECK(exact >= runs - 1);
        CHECK(most <= 60);   // (Kademlia's walk: the 8 closest asked, then over)
    }
}

// (2026-12-12) 20 made-up nodes with ids next to the target (a live DHT has them: the real run's closest 8 held
// six with 80-126 prefix bits): the walk still reaches the real 8 closest and announces to them, and to at most 4 suspects
TEST(sybils_next_to_the_target) {
    BigDht net(50000, 0, 99);
    Id target{};
    std::mt19937 rng(5);
    for (auto& b : target) b = static_cast<std::uint8_t>(rng());
    const std::size_t n = net.ids.size();
    for (int k = 0; k < 20; ++k) {   // the sybils: the target's first 15 bytes, then random
        Id id = target;
        for (std::size_t b = 15; b < 20; ++b) id[b] = static_cast<std::uint8_t>(rng());
        net.ids.push_back(id);
        net.silent.push_back(false);
        net.contacts.emplace_back();
    }
    std::vector<std::uint32_t> real(n);
    for (std::uint32_t i = 0; i < n; ++i) real[i] = i;
    std::partial_sort(real.begin(), real.begin() + 60, real.end(), [&](std::uint32_t x, std::uint32_t y) { return closer(target, net.ids[x], net.ids[y]); });
    for (std::size_t r = 0; r < 60; ++r)   // the real nodes near the target know a few sybils each (a node's 8 a bucket: the sybils
        for (int k = 0; k < 3; ++k)        // that got in), and give them out as their closest
            net.contacts[real[r]].push_back(static_cast<std::uint32_t>(n + rng() % 20));
    for (std::uint32_t k = 0; k < 20; ++k) {   // and the sybils give each other (and two real ones)
        for (std::uint32_t j = 0; j < 20; ++j) net.contacts[n + k].push_back(static_cast<std::uint32_t>(n + j));
        net.contacts[n + k].push_back(real[30]);
        net.contacts[n + k].push_back(real[40]);
    }
    std::deque<std::pair<Endpoint, std::string>> wire;
    std::vector<Endpoint> announced;
    const Endpoint me(Addr::v4(0x52020304u, 51000));
    Lookup l;
    Lookup::Config c;
    c.target = target;
    c.self[0] = 2;
    c.bootstrap = {net.ep(0)};
    c.announce = true;
    std::uint64_t now = 1000;
    l.start(c, now, [&](const Endpoint& to, const std::string& d) {
        const std::size_t i = net.at(to);
        if (i >= net.ids.size()) return;
        Value v;
        if (!decode(d, &v)) return;
        if (v.get("q") && v.get("q")->s == "announce_peer") { announced.push_back(to); return; }
        const Value* t = v.get("t");
        std::vector<std::uint32_t> ks = net.contacts[i];
        std::sort(ks.begin(), ks.end(), [&](std::uint32_t x, std::uint32_t y) { return closer(target, net.ids[x], net.ids[y]); });
        ks.erase(std::unique(ks.begin(), ks.end()), ks.end());
        std::string nodes;
        for (std::size_t k = 0; k < ks.size() && k < 8; ++k) nodes += id_str(net.ids[ks[k]]) + compact(net.ep(ks[k]));
        wire.emplace_back(to, "d1:rd2:id20:" + id_str(net.ids[i]) + "5:nodes" + std::to_string(nodes.size()) + ":" + nodes + "5:token2:tke1:t2:" + t->s + "1:y1:re");
    });
    while (!l.done() && now < 1000 + 20000) {
        l.tick(now);
        while (!wire.empty()) { auto [f, d] = wire.front(); wire.pop_front(); l.receive(f, d, now); }
        now += 50;
    }
    unsigned real8 = 0, sybils = 0;
    for (const Endpoint& e : announced) {
        const std::size_t i = net.at(e);
        if (i >= n) { ++sybils; continue; }
        for (std::size_t k = 0; k < 8; ++k) real8 += i == real[k];
    }
    std::printf("    %zu queries; announced to %u of the real 8 closest and %u sybils; %s\n", l.queries_sent(), real8, sybils, l.summary().c_str());
    CHECK(real8 >= 7);
    CHECK(sybils <= Lookup::kMaxSuspects);
    CHECK(l.queries_sent() <= 100);
}

TEST(no_dht_answers_ends_in_time) {
    FakeDht net(10, 5);
    for (auto& n : net.nodes) n.dead = true;
    ShortCode code{};
    parse_short_code(short_code_text(code_of_fp(kHostFp)), &code);
    const Endpoint joiner(Addr::v4(0x52020304u, 51000));
    Lookup l;
    HostFinder f;
    Run run;
    l.start(config(infohash_for(code), net.router(), false), run.now, sender(net, joiner));
    f.start(code, run.now);
    const std::uint64_t t0 = run.now;
    run_lookup(net, l, joiner, &f, run, [](const Endpoint&) {});
    CHECK(f.state() == HostFinder::kNotFound && run.probed.empty());
    CHECK(run.now - t0 <= 3000);   // (the router silent: over at its query's timeout, not at the 10 s)
    CHECK(l.queries_sent() == 1);
}

// public games (public_games.h): 200 hosts announce an Anyone game under the public key (each node gives at most 50
// of the values it holds, a random choice, as real nodes cap theirs), some nodes add junk (private addresses, dead public
// ones); QUICK MATCH walks the key and probes (6 a second, 24 at most) with answers after each host's ping: it stops
// within its time with an open game, the one of lowest ping among those that answered, never probing a private address
TEST(public_games_on_the_dht) {
    FakeDht net(300, 30);
    net.max_values = 50;
    const Id target = b3native::online::public_games_hash();
    Run run;
    std::vector<Endpoint> hosts;
    for (std::uint32_t i = 0; i < 200; ++i) {
        const Endpoint h(Addr::v4(0x51000000u + i, 47100));
        hosts.push_back(h);
        Lookup a;
        Lookup::Config c = config(target, net.router(), true);
        c.self[19] = static_cast<std::uint8_t>(i);
        a.start(c, run.now, sender(net, h));
        run_lookup(net, a, h, nullptr, run, nullptr);
    }
    for (std::size_t n = 0; n < net.nodes.size(); n += 29)
        for (std::uint32_t i = 0; i < 20; ++i) {
            net.nodes[n].junk.push_back(Addr::v4(0x0A000000u + i, 47100));   // (private)
            net.nodes[n].junk.push_back(Addr::v4(0x5A000000u + i, 47100));   // (public, nobody there)
        }
    auto ping_of = [](std::uint32_t idx) { return std::uint64_t(20 + (idx * 37) % 200); };
    const Endpoint joiner(Addr::v4(0x52020304u, 51000));
    Lookup l;
    b3native::online::PublicFinder f;
    Lookup::Config pc = config(target, net.router(), false);
    pc.vouch_values = Lookup::kPublicVouch;   // (the public games' key holds many: as the platform's public walk)
    l.start(pc, run.now, sender(net, joiner));
    f.start(run.now);
    f.quick(true);
    const std::uint64_t t0 = run.now;
    std::vector<std::tuple<std::uint64_t, Endpoint, std::uint64_t>> pending;   // (due, from, sent)
    std::vector<Endpoint> probed;
    while (f.running() && run.now < t0 + 30000) {
        l.tick(run.now);
        while (!net.wire.empty()) {
            auto [from, to, d] = net.wire.front();
            net.wire.pop_front();
            if (to == joiner) l.receive(from, d, run.now);
        }
        f.tick(l.ranked_peers(), l.done(), run.now, [&](const Endpoint& e) {
            CHECK(usable(e));
            probed.push_back(e);
            if (e.ip4() >= 0x51000000u && e.ip4() < 0x51000000u + 200) pending.emplace_back(run.now + ping_of(e.ip4() - 0x51000000u), e, run.now);
        });
        for (auto it = pending.begin(); it != pending.end();) {
            const auto [due, e, sent] = *it;
            if (due > run.now) { ++it; continue; }
            const std::uint32_t idx = e.ip4() - 0x51000000u;
            b3native::online::PublicGame g;
            g.state = b3native::online::kWhoHosting;
            g.game.players = static_cast<std::uint8_t>(1 + idx % 6);   // (idx % 6 == 5: full)
            g.game.max = 6;
            g.game.flags = idx % 5 == 0 ? 0 : b3native::online::WhoGame::kGameOpen;   // (every fifth started)
            g.ping_ms = run.now - sent;
            f.answered(e, g);
            it = pending.erase(it);
        }
        run.now += 10;
    }
    CHECK(f.done() && run.now - t0 <= b3native::online::PublicFinder::kFindMs + 20);
    CHECK(probed.size() <= b3native::online::PublicFinder::kMaxProbes && !f.games().empty());
    const int best = b3native::online::pick_best(f.games());
    CHECK(best >= 0 && f.games()[std::size_t(best)].joinable());
    for (const auto& g : f.games())
        if (g.joinable()) CHECK(g.ping_ms >= f.games()[std::size_t(best)].ping_ms);
    std::printf("    (public games: %zu candidates, %zu probed, %zu answered, the pick's ping %llu ms, %llu ms in all)\n", f.candidates(),
                probed.size(), f.games().size(), static_cast<unsigned long long>(f.games()[std::size_t(best)].ping_ms),
                static_cast<unsigned long long>(run.now - t0));
}

// rendezvous (2026-12-12): a host behind a router that drops a stranger's first packet answers only after it has probed
// the joiner back; the joiner probes each endpoint again (kTries, kRetryMs apart) within kFindMs, so the host is found on a
// later try; the rendezvous key is the code's own and differs from its lookup key
TEST(host_answers_on_a_later_try) {
    FakeDht net(150, 30);
    ShortCode code{};
    parse_short_code(short_code_text(code_of_fp(kHostFp)), &code);
    CHECK(rendezvous_hash(code) != infohash_for(code) && rendezvous_hash(code) == rendezvous_hash(code));
    const Id target = infohash_for(code);
    const Endpoint host(Addr::v4(0x51020304u, 47100)), joiner(Addr::v4(0x52020304u, 51000));
    Run run;
    Lookup a;
    a.start(config(target, net.router(), true), run.now, sender(net, host));
    run_lookup(net, a, host, nullptr, run, nullptr);
    Lookup l;
    HostFinder f;
    l.start(config(target, net.router(), false), run.now, sender(net, joiner));
    f.start(code, run.now);
    const std::uint64_t t0 = run.now;
    std::uint64_t punched = 0;   // (the host's probe back arrives 4 s in: from then its router lets the joiner's in)
    unsigned sends = 0;
    run_lookup(net, l, joiner, &f, run, [&](const Endpoint& e) {
        if (!(e == host)) return;
        ++sends;
        if (!punched && run.now - t0 >= 4000) punched = run.now;
        if (punched) f.verified(e, kHostFp, code_of_fp(kHostFp));
    });
    CHECK(f.state() == HostFinder::kFound && f.host() == host && sends >= 2 && run.now - t0 <= HostFinder::kFindMs);
}

// rendezvous, the worst case (2026-12-16): the host's probe back comes only at its next walk -- the joiner's announce out,
// a full walk gap, the walk, the probe back: 15.5 s in; the joiner still probing then (it gave up at ~7.5 s before)
Endpoint ep(std::uint32_t ip, std::uint16_t port) { return Endpoint(Addr::v4(ip, port)); }
TEST(host_answers_at_its_next_walk_worst_case) {
    FakeDht net(150, 32);
    ShortCode code{};
    parse_short_code(short_code_text(code_of_fp(kHostFp)), &code);
    const Id target = infohash_for(code);
    const Endpoint host = ep(0x51020304u, 47100), joiner = ep(0x52020304u, 51000);
    Run run;
    Lookup a;
    a.start(config(target, net.router(), true), run.now, sender(net, host));
    run_lookup(net, a, host, nullptr, run, nullptr);
    Lookup l;
    HostFinder f;
    l.start(config(target, net.router(), false), run.now, sender(net, joiner));
    f.start(code, run.now);
    const std::uint64_t t0 = run.now, at = kRvAnnounceMs + kRvWalkMs + kRvWalkMaxMs + kRvProbeBackMs;
    run_lookup(net, l, joiner, &f, run, [&](const Endpoint& e) {
        if (e == host && run.now - t0 >= at) f.verified(e, kHostFp, code_of_fp(kHostFp));   // (the router lets it in from then)
    });
    CHECK(f.state() == HostFinder::kFound && f.host() == host && run.now - t0 <= HostFinder::kFindMs);
}

// rendezvous: the host's probe back from another port of an address already probed (a router that maps each destination
// apart) is probed next; another address, or past kMaxSuggested, is not
TEST(probe_back_from_another_port_is_probed) {
    FakeDht net(150, 31);
    ShortCode code{};
    parse_short_code(short_code_text(code_of_fp(kHostFp)), &code);
    const Id target = infohash_for(code);
    const Endpoint host(Addr::v4(0x51020304u, 47100)), other_port(Addr::v4(0x51020304u, 40999)), joiner(Addr::v4(0x52020304u, 51000));
    Run run;
    Lookup a;
    a.start(config(target, net.router(), true), run.now, sender(net, host));
    run_lookup(net, a, host, nullptr, run, nullptr);
    Lookup l;
    HostFinder f;
    l.start(config(target, net.router(), false), run.now, sender(net, joiner));
    f.start(code, run.now);
    CHECK(!f.suggest(other_port));                                   // (nothing probed yet: no address known)
    bool suggested = false;
    run_lookup(net, l, joiner, &f, run, [&](const Endpoint& e) {
        if (e == host && !suggested) {                               // (the DHT's endpoint: dropped; the probe back comes in)
            suggested = true;
            CHECK(!f.suggest(Addr::v4(0x61020304u, 40999)));         // (another address)
            CHECK(f.suggest(other_port) && !f.suggest(other_port));
        }
        if (e == other_port) f.verified(e, kHostFp, code_of_fp(kHostFp));
    });
    CHECK(f.state() == HostFinder::kFound && f.host() == other_port);
}

// netstack (2026-12-13): the node cache: read back as written, newest first, public unicast only, junk lines and
// duplicates skipped, kNodeCacheMax kept; merge puts this run's nodes first; the routers include a fourth
TEST(node_cache) {
    using namespace b3native::online::dht;
    const Endpoint a(Addr::v4(0x5DB8D822u, 6881)), b(Addr::v4(0x08080808u, 51413));   // 93.184.216.34, 8.8.8.8
    const std::string t = node_cache_text({a, b});
    const std::vector<Endpoint> back = parse_node_cache(t);
    CHECK(back.size() == 2 && back[0] == a && back[1] == b);
    CHECK(t.find("93.184.216.34:6881") != std::string::npos);
    // junk: private, loopback, port 0, a name, a missing port, too long a part, spaces inside, a duplicate, a comment
    const std::string junk = "10.0.0.1:6881\n127.0.0.1:6881\n93.184.216.34:0\nrouter.bittorrent.com:6881\n8.8.8.8\n8.8.8.888:1\n"
                             "8.8.8.8 :1\n# a comment\n8.8.8.8:51413\r\n8.8.8.8:51413\n1.1.1.1:65536\n";
    const std::vector<Endpoint> j = parse_node_cache(junk);
    CHECK(j.size() == 1 && j[0] == b);
    std::vector<Endpoint> many;
    for (std::uint32_t i = 0; i < 100; ++i) many.push_back(Addr::v4(0x5DB80000u + i, 6881));
    CHECK(parse_node_cache(node_cache_text(many)).size() == kNodeCacheMax);
    const std::vector<Endpoint> m = merge_nodes({b, a}, {a, Addr::v4(0x0A000001u, 1), Addr::v4(0x01020304u, 5)});
    CHECK(m.size() == 3 && m[0] == b && m[1] == a && m[2] == (Addr::v4(0x01020304u, 5)));
    CHECK(merge_nodes(many, many).size() == kNodeCacheMax);
    bool libtorrent = false;
    for (const Router& r : bootstrap_routers()) libtorrent = libtorrent || (std::string(r.host) == "dht.libtorrent.org" && r.port == 25401);
    CHECK(bootstrap_routers().size() >= 4 && libtorrent);
}

// IPv6 step f1: the node cache keeps "[v6]:port" lines beside the IPv4 ones; only a global IPv6 address is taken (no
// link-local, documentation, Teredo, 6to4, ULA or loopback one; a bare v6 has no port)
TEST(node_cache_v6) {
    using namespace b3native::online::dht;
    Addr g6, g6b;
    CHECK(parse_addr("[2001:4860:4860::8888]:6881", 0, &g6) && parse_addr("[2a01:4f8:1:2::3]:25401", 0, &g6b));
    const Endpoint v4(Addr::v4(0x5DB8D822u, 6881));
    const std::string t = node_cache_text({g6, v4, g6b});
    CHECK(t.find("[2001:4860:4860::8888]:6881") != std::string::npos && t.find("93.184.216.34:6881") != std::string::npos);
    const std::vector<Endpoint> back = parse_node_cache(t);
    CHECK(back.size() == 3 && back[0] == g6 && back[1] == v4 && back[2] == g6b);
    const std::string junk = "[fe80::1]:6881\n[2001:db8::1]:6881\n[2001:0:4136:e378::1]:6881\n[2002:c000:204::1]:6881\n[fd00::1]:6881\n"
                             "[::1]:6881\n2001:4860:4860::8888\n[2001:4860:4860::8888]\n[2001:4860:4860::8888]:0\n[2001:4860:4860::8888:6881\n"
                             "[2001:4860:4860::8888]:6881\n";
    const std::vector<Endpoint> j = parse_node_cache(junk);
    CHECK(j.size() == 1 && j[0] == g6);
    CHECK(merge_nodes({g6}, {v4, g6}).size() == 2);
}

// IPv6 step f1: usable() for each IPv6 class; the checks' mode (a local stand-in DHT) takes loopback and ULA ones too
TEST(usable_v6) {
    using namespace b3native::online::dht;
    auto a = [](const char* t) { Addr x; CHECK(parse_addr(t, 0, &x)); return x; };
    CHECK(usable(a("[2001:4860:4860::8888]:6881")) && usable(a("[2a05:d014::1]:47100")));
    CHECK(!usable(with_port(a("[2001:4860:4860::8888]:6881"), 0)));   // (no port)
    for (const char* bad : {"[fe80::1]:6881", "[2001:db8::5]:6881", "[2001:0:4136:e378::1]:6881",
                            "[2002:c000:204::1]:6881", "[fd12:3456::1]:6881", "[::1]:6881", "[ff02::1]:6881", "[::]:6881"})
        CHECK(!usable(a(bad)));
    allow_private_for_checks(true);
    CHECK(usable(a("[::1]:6881")) && usable(a("[fd12:3456::1]:6881")) && !usable(a("[fe80::1]:6881")));
    allow_private_for_checks(false);
    CHECK(!usable(a("[::1]:6881")));
}

// IPv6 step (f), BEP 32: the compact peer and node forms of both families, round trips and refusals
TEST(bep32_compact_forms) {
    using b3native::online::Addr;
    Addr v4 = Addr::v4(0x5DB8D822u, 6881), v6;
    CHECK(b3native::online::parse_addr("[2a02:752::5]:25401", 0, &v6));
    const std::string c4 = compact_peer(v4), c6 = compact_peer(v6);
    CHECK(c4.size() == 6 && c6.size() == 18 && c4 == std::string("\x5d\xb8\xd8\x22\x1a\xe1", 6));
    Addr r;
    CHECK(parse_compact_peer(c4, &r) && r == v4 && parse_compact_peer(c6, &r) && r == v6);
    CHECK(!parse_compact_peer(std::string(6, '\0'), &r) && !parse_compact_peer(c4.substr(0, 5), &r) && !parse_compact_peer(c6 + "x", &r));
    CHECK(!parse_compact_peer(compact_peer(Addr::v4(0x01020304u, 0)), &r));                         // (port 0)
    std::string mapped(10, '\0');
    mapped += std::string("\xff\xff\x01\x02\x03\x04\x00\x50", 8);
    CHECK(!parse_compact_peer(mapped, &r));                                                           // (IPv4-mapped in the IPv6 form)
    Id id{};
    for (std::size_t i = 0; i < 20; ++i) id[i] = static_cast<std::uint8_t>(i + 1);
    const std::string node6 = std::string(reinterpret_cast<const char*>(id.data()), 20) + c6, node4 = std::string(reinterpret_cast<const char*>(id.data()), 20) + c4;
    Id got{};
    CHECK(node6.size() == kNodeEntry6 && parse_compact_node("xx" + node6, 2, true, &got, &r) && got == id && r == v6);
    CHECK(node4.size() == kNodeEntry4 && parse_compact_node(node4, 0, false, &got, &r) && r == v4);
    CHECK(!parse_compact_node(node6.substr(0, 37), 0, true, &got, &r) && !parse_compact_node(node4, 0, true, &got, &r));
}

TEST_MAIN("the short code's host through the DHT (dht.h, against a fake DHT)")
