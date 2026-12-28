// online M8 (src/b3lobby): the lobby server with scripted clients, in-process on the loopback: many copies log in, each
// with its own player index and the others' places; one creates a game, another joins it (both get the two-player record);
// garbage and mutated packets change nothing for the others; too many hellos from one address are dropped; the log
// leaves addresses out
#include "server.h"
#include "test.h"

#include <chrono>
#include <memory>
#include <random>
#include <set>
#include <thread>

using namespace b3native::online;

namespace {
struct Client {
    PlayerKey key;
    LinkEnd link;
    std::string name;
    unsigned index = 0;
    std::map<unsigned, std::pair<std::uint32_t, std::uint16_t>> table;
    std::map<unsigned, Key32> keys;
    std::vector<Frame> got;
    std::uint16_t server_port = 0;
    void open(std::uint16_t port, const Fingerprint* pin) {
        make_key(&key);
        server_port = port;
        LinkEnd::Config c;
        c.host = false;
        c.key = &key;
        c.name = name;
        c.host_ep = Addr::v4(0x7F000001u, port);
        c.want_index = 0;
        if (pin) { c.pinned = true; c.pin = *pin; }
        c.confirmed = [this](unsigned i) { index = i; };
        c.table = [this](unsigned i, const Addr& ep, const Key32& k) { if (ep.ip4()) { table[i] = {ep.ip4(), ep.port}; keys[i] = k; } else table.erase(i); };
        link.open(c);
    }
    void say(std::uint32_t sess, const char (&kind)[5], const std::string& body) {
        link.send(Addr::v4(0x7F000001u, server_port), link_packet('F', sess, encode_frame(Frame{fcc(kind), 0, body, 0})));
    }
    void connect(std::uint32_t sess) {
        std::string body;
        for (int i = 3; i >= 0; --i) body += static_cast<char>(kLobbyAddr >> (8 * i));
        for (int i = 3; i >= 0; --i) body += static_cast<char>(static_cast<std::uint32_t>(kSlavePort) >> (8 * i));
        link.send(Addr::v4(0x7F000001u, server_port), link_packet('C', sess, body));
    }
    void turn() {
        link.tick();
        Addr ep; std::string d;
        while (link.recv(&ep, &d))
            if (d.size() > 5 && d[0] == 'F') for (const Frame& f : decode_frames(d.substr(5))) got.push_back(f);
    }
    bool has(const char (&kind)[5]) const { for (const Frame& f : got) if (f.kind == fcc(kind)) return true; return false; }
};
void run(b3lobby::Server& s, std::vector<std::unique_ptr<Client>>& cs, int ms) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        s.step();
        for (auto& c : cs) c->turn();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
b3lobby::Options quiet() {
    b3lobby::Options o;
    o.port = 0;
    o.log = [](const std::string&) {};
    return o;
}
}  // namespace

TEST(many_clients_a_game_between_two) {
    PlayerKey sk;
    make_key(&sk);
    b3lobby::Options o = quiet();
    o.hellos_per_s = 0;   // (every client here is 127.0.0.1: the per-address limit is the third test's)
    b3lobby::Server s;
    CHECK(s.open(o, sk));
    const Fingerprint pin = key_fingerprint(sk.pub);
    std::vector<std::unique_ptr<Client>> cs;
    const int n = 24;
    for (int i = 0; i < n; ++i) {
        cs.push_back(std::make_unique<Client>());
        cs.back()->name = "P" + std::to_string(i);
        cs.back()->open(s.port(), &pin);
    }
    run(s, cs, 1500);
    std::set<unsigned> idx;
    for (auto& c : cs) idx.insert(c->index);
    CHECK(s.players() == static_cast<std::size_t>(n) && idx.size() == static_cast<std::size_t>(n) && !idx.count(0));   // each its own index
    CHECK(cs[0]->table.size() == static_cast<std::size_t>(n) && cs[0]->table.count(cs[5]->index));                   // and where the others are
    CHECK(cs[0]->keys[cs[5]->index] == cs[5]->key.pub && cs[5]->keys[cs[0]->index] == cs[0]->key.pub);               // and whose keys
    CHECK(cs[5]->table[cs[0]->index].second == s.port() + 1 + cs[0]->index);
    for (auto& c : cs) {   // each logs in: a session, its address, the login, its persona, the room
        c->connect(1);
        c->say(1, "addr", "ADDR=" + std::to_string(192) + ".168.0." + std::to_string(10 + c->index) + "\nPORT=3658\n");
        c->say(1, "auth", "NAME=acct" + c->name + "\nPASS=x\n");
        c->say(1, "pers", "PERS=whatever\n");
        c->say(1, "move", "IDENT=1\n");
    }
    run(s, cs, 1500);
    bool all = true;
    for (auto& c : cs) all &= c->has("pers") && c->has("move");
    CHECK(all && s.sessions() == static_cast<std::size_t>(n));
    cs[0]->say(1, "gcre", "NAME=race1\nPASS=\nPARAMS=1,\nMINSIZE=2\nMAXSIZE=6\nSYSFLAGS=262464\nROOM=1\n");
    run(s, cs, 400);
    cs[1]->say(1, "gjoi", "NAME=race1\nPASS=\nUSERPARAMS=0\n");
    run(s, cs, 600);
    auto two = [](const Client& c) {
        for (const Frame& f : c.got)
            if (f.kind == fcc("+mgm") && Fields::parse(f.body).num("COUNT") == 2) return Fields::parse(f.body);
        return Fields{};
    };
    const Fields m0 = two(*cs[0]), m1 = two(*cs[1]);
    CHECK(m0.num("COUNT") == 2 && m1.num("COUNT") == 2);
    CHECK(m0.str("OPPO0") == "P0" && m0.str("OPPO1") == "P1");   // the players' own names
    CHECK(m1.str("ADDR0") == "192.168.0." + std::to_string(10 + cs[0]->index));   // the creator's game address: its index's
}

TEST(garbage_changes_nothing) {
    PlayerKey sk;
    make_key(&sk);
    b3lobby::Options o = quiet();
    o.datagrams_per_s = 0;   // (the fuzzing below is fast: the limit is the next test's)
    b3lobby::Server s;
    CHECK(s.open(o, sk));
    std::vector<std::unique_ptr<Client>> cs;
    cs.push_back(std::make_unique<Client>());
    cs[0]->name = "Fuzz";
    cs[0]->open(s.port(), nullptr);
    run(s, cs, 300);
    CHECK(cs[0]->index != 0);
    std::mt19937 rng(11);
    UdpSock raw;
    CHECK(raw.open(0));
    for (int i = 0; i < 3000; ++i) {   // random datagrams, and random 'H' / 'h' ones, from an unkeyed endpoint
        std::string d(rng() % 300, '\0');
        for (char& c : d) c = static_cast<char>(rng());
        if (i % 3 == 1 && !d.empty()) d[0] = 'H';
        if (i % 3 == 2 && !d.empty()) d[0] = 'h';
        raw.send(0x7F000001u, s.port(), d);
        if (i % 50 == 0) s.step();
    }
    // a keyed client's sessions fed random frames and payloads (through its own sealed channel)
    for (int i = 0; i < 400; ++i) {
        std::string body(rng() % 200, '\0');
        for (char& c : body) c = static_cast<char>(32 + rng() % 95);
        const char kinds[][5] = {"auth", "pers", "gcre", "gjoi", "gset", "gsta", "move", "mesg", "glea", "rank", "news"};
        const int k = static_cast<int>(rng() % 11);
        if (i % 4 == 0) cs[0]->connect(1 + rng() % 6);
        else if (i % 7 == 0) cs[0]->link.send(Addr::v4(0x7F000001u, s.port()), std::string(1, "CFDPKZ"[rng() % 6]) + body);
        else cs[0]->link.send(Addr::v4(0x7F000001u, s.port()), link_packet('F', 1 + rng() % 6, encode_frame(Frame{fcc(kinds[k]), 0, body, 0})));
        if (i % 20 == 0) run(s, cs, 5);
    }
    run(s, cs, 800);
    CHECK(s.sessions() <= 4);   // (a copy's sessions are capped)
    // a new player still gets in and logs in
    cs.push_back(std::make_unique<Client>());
    cs[1]->name = "After";
    cs[1]->open(s.port(), nullptr);
    run(s, cs, 400);
    cs[1]->connect(1);
    cs[1]->say(1, "pers", "PERS=x\n");
    run(s, cs, 400);
    CHECK(cs[1]->index != 0 && cs[1]->has("pers"));
}

TEST(too_many_hellos_dropped) {
    PlayerKey sk;
    make_key(&sk);
    b3lobby::Options o = quiet();
    o.hellos_per_s = 3;
    b3lobby::Server s;
    CHECK(s.open(o, sk));
    PlayerKey k;
    make_key(&k);
    UdpSock raw;
    CHECK(raw.open(0));
    for (int i = 0; i < 40; ++i) {
        Ephemeral e;
        make_ephemeral(&e);
        raw.send(0x7F000001u, s.port(), make_hello(k, e, 0, "Flood"));
    }
    for (int i = 0; i < 20; ++i) { s.step(); std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
    CHECK(s.dropped() >= 30 && s.players() <= 1);
}

TEST(log_without_addresses) {
    CHECK(b3lobby::without_addresses("127.0.0.1:47100 is Ben#ABCD, player 2") == "<address> is Ben#ABCD, player 2");
    CHECK(b3lobby::without_addresses("from 10.0.0.2 and 192.168.1.20:5") == "from <address> and <address>");
    CHECK(b3lobby::without_addresses("version 1.5.2 and 1.2.3.4.5 kept") == "version 1.5.2 and 1.2.3.4.5 kept");
    CHECK(b3lobby::without_addresses("key 6bc76b4837bf1784") == "key 6bc76b4837bf1784");
}

TEST_MAIN("the lobby server (src/b3lobby)")
