// twoplayer (tools/native/two_player.h): the session's link before the boot -- a host and a joiner on this machine's
// loopback, each in its own thread as the two copies are: the joiner pinned to the host's key, the host admitting only
// the joiner's; the host's card carried to the joiner's session folder (both the same bytes); then the lockstep's
// datagrams both ways over the transports. A wrong code, or another player's key: no session.
#include "test.h"

#include "two_player.h"
#include "two_player_gate.h"
#include "two_player_pair.h"
#include "language_plan.h"

#include <filesystem>
#include <map>
#include <tuple>
#include <thread>

using namespace b3native;

namespace {

std::string hex(const std::array<std::uint8_t, 32>& k) {
    static const char* x = "0123456789abcdef";
    std::string s;
    for (std::uint8_t b : k) { s += x[b >> 4]; s += x[b & 15]; }
    return s;
}
std::vector<std::uint8_t> read_all(const std::filesystem::path& p) {
    std::vector<std::uint8_t> v;
    if (std::FILE* f = std::fopen(p.string().c_str(), "rb")) {
        std::uint8_t b[4096];
        for (std::size_t n; (n = std::fread(b, 1, sizeof b, f)) > 0;) v.insert(v.end(), b, b + n);
        std::fclose(f);
    }
    return v;
}
struct Pair {
    online::PlayerKey hk, jk;
    std::filesystem::path root = std::filesystem::temp_directory_path() / ("b3_test_two_player_" + std::to_string(::getpid()));
    std::unique_ptr<twoplayer::LinkTransport> ht, jt;
    std::string hwhy, jwhy, hpeer, jpeer;
    void run(std::uint16_t port, const std::vector<std::uint8_t>& card, const std::string& hcode, const std::string& jcode, bool other_key = false) {
        online::make_key(&hk);
        online::make_key(&jk);
        online::PlayerKey admitted = jk;
        if (other_key) online::make_key(&admitted);
        twoplayer::Args h, j;
        h.host = true; h.port = port; h.peer_key = hex(admitted.pub); h.code = hcode; h.wait_s = other_key || hcode != jcode ? 3 : 15;
        j.host_ep = "127.0.0.1:" + std::to_string(port); j.pin = online::fingerprint_hex(online::key_fingerprint(hk.pub));
        j.port = static_cast<std::uint16_t>(port + 1); j.code = jcode; j.wait_s = h.wait_s;
        std::thread th([&] { ht = twoplayer::connect_link(h, hk, "Ann", card, root / "host", &hpeer, hwhy); });
        jt = twoplayer::connect_link(j, jk, "Ben", {}, root / "join", &jpeer, jwhy);
        th.join();
    }
    ~Pair() { std::error_code ec; std::filesystem::remove_all(root, ec); }
};

}  // namespace

TEST(link_card_and_datagrams) {
    // a card: the game's saves as the .sav format holds them (one file of 50 KB: pieces of 1000 bytes over the channel)
    save::Directories dirs;
    save::CardSaveDirectory d;
    d.name = "BASLUS-21050";
    save::CardFile f;
    f.name = "BASLUS-21050";
    for (int i = 0; i < 50000; ++i) f.content.push_back(static_cast<std::uint8_t>(i * 7 + 3));
    d.files.push_back(f);
    dirs.push_back(d);
    const std::vector<std::uint8_t> card = save::write_sav(dirs);
    // the host's session data (eudisc's "dmgrig": ~70 KB) and an empty one, sent before the card
    std::vector<std::uint8_t> rig;
    for (int i = 0; i < 70000; ++i) rig.push_back(static_cast<std::uint8_t>(i * 13 + 5));
    twoplayer::blob_providers().push_back([rig] { return twoplayer::SessionBlob{"dmgrig", rig}; });
    twoplayer::blob_providers().push_back([] { return twoplayer::SessionBlob{"empty", {}}; });
    twoplayer::blob_providers().push_back([] { return twoplayer::SessionBlob{"Bad/Name", {1, 2}}; });   // (not sent: its name)
    Pair p;
    p.run(47710, card, "SESSIONCODE", "SESSIONCODE");
    twoplayer::blob_providers().clear();
    CHECK(p.ht != nullptr);
    CHECK(p.jt != nullptr);
    if (!p.ht || !p.jt) { std::printf("  host: %s; joiner: %s\n", p.hwhy.c_str(), p.jwhy.c_str()); return; }
    const auto hs = read_all(p.root / "host" / "profile-1.sav"), js = read_all(p.root / "join" / "profile-1.sav");
    CHECK(!hs.empty() && hs == js);   // (the same card on both sides)
    CHECK(read_all(p.root / "join" / "session-dmgrig.bin") == rig && read_all(p.root / "host" / "session-dmgrig.bin") == rig);
    CHECK(std::filesystem::exists(p.root / "join" / "session-empty.bin") && read_all(p.root / "join" / "session-empty.bin").empty());
    CHECK(!std::filesystem::exists(p.root / "join" / "session-Bad/Name.bin"));
    // the lockstep's datagrams, both ways
    std::vector<std::uint8_t> a = {1, 2, 3, 4}, b = {9, 8, 7}, got;
    bool h_got = false, j_got = false;
    for (int i = 0; i < 300 && !(h_got && j_got); ++i) {
        if (i % 20 == 0) { p.ht->send(a); p.jt->send(b); }
        p.ht->wait(5);
        while (p.ht->recv(got)) h_got = h_got || got == b;
        p.jt->wait(5);
        while (p.jt->recv(got)) j_got = j_got || got == a;
    }
    CHECK(h_got);
    CHECK(j_got);
}

TEST(wrong_code_or_key_no_session) {
    {
        Pair p;
        p.run(47720, {}, "SESSIONCODE", "OTHERCODE");
        CHECK(p.ht == nullptr);
        CHECK(p.jt == nullptr);
    }
    {
        Pair p;
        p.run(47730, {}, "SESSIONCODE", "SESSIONCODE", true);
        CHECK(p.ht == nullptr);
        CHECK(p.jt == nullptr);
    }
}

TEST(session_args_taken_out) {
    const std::vector<std::string> a = {"--game", "g", "--two-player-host", "47100", "--two-player-peer", "ab", "--online-ready",
                                        "--two-player-code", "c"};
    const std::vector<std::string> want = {"--game", "g", "--online-ready"};
    CHECK(twoplayer::without_session_args(a) == want);
}

// the host against a sender trying codes: a wrong code refused up to the third of its sender (key or address), then no
// answer; the same request again answered once; no rule over all senders; the tables capped (a stranger's wrong code
// then neither kept nor answered; a known sender's still counted); reset()
TEST(pair_gate) {
    using online::PairGate;
    PairGate g;
    PairGate::Key a{}, b{};
    a[0] = 1; b[0] = 2;
    const auto proof = [](int n) { PairGate::Proof p{}; p[0] = static_cast<std::uint8_t>(n); p[1] = static_cast<std::uint8_t>(n >> 8); return p; };
    CHECK(g.wrong(a, proof(1), "10.0.0.1").answer && g.wrong(a, proof(1), "10.0.0.1").fresh == false);   // (resent: answered once)
    CHECK(!g.wrong(a, proof(1), "10.0.0.1").answer);
    CHECK(g.wrong(a, proof(2), "10.0.0.1").answer);    // (the second)
    CHECK(g.wrong(a, proof(3), "10.0.0.1").answer);    // (the third: still answered -- "wrong code", not "no answer")
    CHECK(!g.wrong(a, proof(4), "10.0.0.9").answer);   // (the fourth from that key, anywhere: no answer)
    CHECK(!g.wrong(b, proof(5), "10.0.0.1").answer);   // (that address, another key: no answer)
    CHECK(g.wrong(b, proof(6), "10.0.0.2").answer);    // (another sender: answered)
    PairGate h;   // (strangers, one wrong code each: every one answered -- no rule over all of them -- until the tables are full)
    for (unsigned i = 0; i < PairGate::kMaxEntries; ++i) {
        PairGate::Key k{};
        k[0] = static_cast<std::uint8_t>(i); k[1] = static_cast<std::uint8_t>(i >> 8); k[2] = 1;
        CHECK(h.wrong(k, proof(static_cast<int>(i)), "10." + std::to_string(i >> 8) + ".0." + std::to_string(i & 255)).answer);
    }
    PairGate::Key late{};
    late[0] = 9; late[2] = 2;
    const PairGate::Verdict full = h.wrong(late, proof(1), "10.200.0.1");
    CHECK(!full.answer && !full.fresh);   // (full: not kept, not answered)
    g.reset();
    CHECK(g.wrong(a, proof(7), "10.0.0.1").answer);
}

// ---- the hub's pairing (src/native/two_player_pair.h): copies on a fake network, each datagram taken by its addressee
namespace {
struct Copy {
    online::PlayerKey key;
    online::Addr ep;
    std::unique_ptr<online::TwoPlayerPairing> p;
    std::int64_t clock_off = 0;   // (this copy's wall clock against the others')
};
struct Net {
    std::vector<Copy*> copies;
    std::vector<std::tuple<online::Addr, online::Addr, std::string>> out;   // (from, to, datagram)
    std::uint64_t now = 1000, wall = 1765000000000ull;
    std::map<std::uint32_t, int> sends;   // (every datagram each copy sent, by its address)
    int sent_by(const Copy& c) { return sends[c.ep.ip4()]; }
    Copy& add(std::uint32_t ip, const std::string& name, std::uint64_t build = 7, std::uint64_t text = 0) {
        auto* c = new Copy;
        online::make_key(&c->key);
        c->ep = online::Addr::v4(ip, 47100);
        online::TwoPlayerPairing::Me me;
        me.key = &c->key;
        me.name = name;
        me.build = build;
        me.text = text;
        c->p = std::make_unique<online::TwoPlayerPairing>(me, [this, c](const online::Addr& to, const std::string& d) { out.emplace_back(c->ep, to, d); ++sends[c->ep.ip4()]; });
        copies.push_back(c);
        return *c;
    }
    std::uint64_t wall_of(const Copy& c) const { return static_cast<std::uint64_t>(static_cast<std::int64_t>(wall) + c.clock_off); }
    void deliver() {   // every datagram out to its addressee (and the ones they send, until quiet)
        for (int round = 0; round < 8 && !out.empty(); ++round) {
            auto batch = std::move(out);
            out.clear();
            for (const auto& [from, to, d] : batch)
                for (Copy* c : copies)
                    if (c->ep == to) {
                        online::PairMsg m;
                        if (online::read_pair_msg(d, online::key_fingerprint(c->key.pub), &m)) c->p->arrived(from, m, now, wall_of(*c));
                    }
        }
    }
    void run(std::uint64_t ms) { for (std::uint64_t t = 0; t < ms; t += 100) { now += 100; wall += 100; for (Copy* c : copies) c->p->tick(now); deliver(); } }
    ~Net() { for (Copy* c : copies) delete c; }
};
const std::array<std::uint8_t, 4> kW = {1, 2, 3, 4};
std::array<std::uint8_t, 8> nn() {   // (each attempt its own nonce)
    static std::uint8_t c = 0;
    std::array<std::uint8_t, 8> a{};
    a[0] = ++c;
    a[7] = 0x5A;
    return a;
}
const std::array<std::uint8_t, 8> kSession = {9, 8, 7, 6, 5, 4, 3, 2};
}  // namespace

TEST(pairing_yes_both_go) {
    Net n;
    Copy& h = n.add(0x0A000001, "Ben");
    Copy& j = n.add(0x0A000002, "Ann");
    h.p->host("ABCD-EFGH", 2, kW);
    CHECK(h.p->code_text().size() == 14 && h.p->code_text().substr(0, 9) == "ABCD-EFGH");
    j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
    n.deliver();
    online::TwoPlayerPairing::Asker a;
    CHECK(h.p->asking(&a) && a.name == "Ann" && a.key == j.key.pub && a.number == j.key.number);   // (not taken on its own: the host is asked)
    CHECK(j.p->told_to_wait());
    n.run(20000);   // (the question may take a while: the joiner waits up to a minute once told)
    CHECK(j.p->state() == online::TwoPlayerPairing::kWaiting);
    CHECK(h.p->decide(a.id, true, n.now, n.wall, kSession));
    n.deliver();
    CHECK(h.p->state() == online::TwoPlayerPairing::kGo && j.p->state() == online::TwoPlayerPairing::kGo);
    CHECK(j.p->session_code() == kSession && h.p->session_code() == kSession && j.p->boot_to() == 2);
    CHECK(h.p->peer_key() == j.key.pub && j.p->peer_key() == h.key.pub);
    // the joiner's ack again until the restart (each 300 ms)
    const int before = n.sent_by(j);
    n.run(1000);
    CHECK(n.sent_by(j) - before >= 3);
}

TEST(pairing_refusals) {
    using P = online::TwoPlayerPairing;
    {   // No
        Net n;
        Copy& h = n.add(0x0A000001, "Ben");
        Copy& j = n.add(0x0A000002, "Ann");
        h.p->host("ABCD-EFGH", 0, kW);
        j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
        n.deliver();
        CHECK(h.p->decide(h.p->ask_id(), false, n.now, n.wall, kSession));
        n.deliver();
        CHECK(j.p->state() == P::kFailed && j.p->why() == "said-no");
        CHECK(h.p->state() == P::kWaiting);
        const int sent = n.sent_by(h);   // (a refusal is never sent again)
        n.run(2000);
        CHECK(n.sent_by(h) == sent);
    }
    {   // an earlier wait's code: not this wait's
        Net n;
        Copy& h = n.add(0x0A000001, "Ben");
        Copy& j = n.add(0x0A000002, "Ann");
        h.p->host("ABCD-EFGH", 0, kW);
        const std::string old = h.p->code_text();
        h.p->host("ABCD-EFGH", 0, {5, 6, 7, 8});
        j.p->join(h.ep, online::key_fingerprint(h.key.pub), old, n.now, n.wall, nn());
        n.deliver();
        CHECK(j.p->state() == P::kFailed && j.p->why() == "refused");
        CHECK(!h.p->asking(nullptr));
    }
    {   // another version, another language, a clock two minutes off
        Net n;
        Copy& h = n.add(0x0A000001, "Ben", 7, 0xF0);
        Copy& v = n.add(0x0A000002, "Ann", 8, 0xF0);
        Copy& l = n.add(0x0A000003, "Max", 7, 0x0E);
        Copy& c = n.add(0x0A000004, "Eve", 7, 0xF0);
        c.clock_off = 120000;
        h.p->host("ABCD-EFGH", 0, kW);
        v.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall_of(v), nn());
        l.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall_of(l), nn());
        c.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall_of(c), nn());
        n.deliver();
        CHECK(v.p->why() == "differs");
        CHECK(l.p->state() != P::kFailed);   // (eudisc: another language alone is no refusal: each keeps their own)
        CHECK(c.p->why() == "clock");
        CHECK(h.p->asking(nullptr));         // (Max's request: the host asked)
    }
    {   // three wrong codes from a sender, then its right one: still taken (the host asked) -- a right code always goes on
        Net n;
        Copy& h = n.add(0x0A000001, "Ben");
        Copy& j = n.add(0x0A000002, "Ann");
        h.p->host("ABCD-EFGH", 0, kW);
        for (const char* wrong : {"ABCD-EFGH-0000", "ABCD-EFGH-1111", "ABCD-EFGH-2222", "ABCD-EFGH-3333"}) {
            j.p->join(h.ep, online::key_fingerprint(h.key.pub), wrong, n.now, n.wall, nn());
            n.deliver();
        }
        CHECK(j.p->state() == P::kWaiting);   // (the fourth: no answer)
        j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
        n.deliver();
        CHECK(h.p->asking(nullptr));
    }
    {   // the language settings' parts said apart: only the voices differ, only the disc differs
        Net n;
        const std::uint64_t base = P::text_parts("text=FR", "voice=FR;dj=FR", "eu=1");
        Copy& h = n.add(0x0A000001, "Ben", 7, base);
        Copy& v = n.add(0x0A000002, "Ann", 7, P::text_parts("text=FR", "voice=;dj=", "eu=1"));
        Copy& d = n.add(0x0A000003, "Max", 7, P::text_parts("text=FR", "voice=FR;dj=FR", "eu=0"));
        Copy& same = n.add(0x0A000004, "Eve", 7, P::text_parts("text=FR", "voice=FR;dj=FR", "eu=1"));
        h.p->host("ABCD-EFGH", 0, kW);
        v.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
        n.deliver();
        d.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
        n.deliver();
        CHECK(v.p->state() != P::kFailed);   // (eudisc: other voices alone are no refusal)
        CHECK(d.p->why() == "disc");
        CHECK(P::text_differs(base, P::text_parts("text=FR", "voice=FR;dj=FR", "eu=1")) == 0u);
        CHECK(P::text_differs(base, P::text_parts("text=GE", "voice=;dj=", "eu=1")) == (P::kTextLanguage | P::kTextVoices));
        CHECK(!P::text_refused(base, P::text_parts("text=GE", "voice=;dj=", "eu=1")) && P::text_refused(base, P::text_parts("text=FR", "x", "eu=0")));
        CHECK(h.p->asking(nullptr));   // (Ann's request, other voices: asked)
        (void)same;
    }
    {   // a proof seen on the network, sent by another key: not this key's
        Net n;
        Copy& h = n.add(0x0A000001, "Ben");
        Copy& j = n.add(0x0A000002, "Ann");
        Copy& k = n.add(0x0A000003, "Max");
        h.p->host("ABCD-EFGH", 0, kW);
        online::PairMsg m;
        m.when = n.wall;
        m.kind = online::PairMsg::kRequest;
        const auto ann_nonce = nn();
        m.token = P::proof(h.p->code_text(), j.key.pub, ann_nonce);   // (Ann's proof)
        m.echo = ann_nonce;
        m.build = 7;
        m.name = "Max";
        online::PairMsg got;
        CHECK(online::read_pair_msg(online::make_pair_msg(k.key, online::key_fingerprint(h.key.pub), m), online::key_fingerprint(h.key.pub), &got));
        h.p->arrived(k.ep, got, n.now, n.wall);
        CHECK(!h.p->asking(nullptr));
    }
}

TEST(pairing_busy_other_and_cancel) {
    using P = online::TwoPlayerPairing;
    Net n;
    Copy& h = n.add(0x0A000001, "Ben");
    Copy& j = n.add(0x0A000002, "Ann");
    Copy& k = n.add(0x0A000003, "Max");
    h.p->host("ABCD-EFGH", 0, kW);
    j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
    n.deliver();
    k.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
    n.deliver();
    CHECK(k.p->why() == "busy");   // (the host is answering Ann)
    // the host says yes; Ann's ack never comes (she went away): after 1 s another player's request is taken
    j.p->cancel(n.wall);   // (Ann gives up: the host told)
    n.deliver();
    CHECK(h.p->state() == P::kWaiting);
    j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
    n.deliver();
    CHECK(h.p->decide(h.p->ask_id(), true, n.now, n.wall, kSession));
    n.out.clear();   // (the answer lost, and Ann gone)
    j.p->cancel(n.wall);
    n.out.clear();
    k.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
    n.deliver();
    CHECK(k.p->why() == "busy");   // (within the first second: still Ann's)
    n.now += 1200;
    k.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
    n.deliver();
    online::TwoPlayerPairing::Asker a;
    CHECK(h.p->asking(&a) && a.name == "Max");
    // the host cancels while asking: Max is told
    h.p->cancel(n.wall);
    n.deliver();
    CHECK(k.p->state() == P::kFailed && k.p->why() == "cancelled");
}

// replies carry the request's proof: an old refusal (a request with another code) or a cancel replayed is no answer;
// a cancel from another key, or for another request, changes nothing; an answer to an earlier question decides nothing
TEST(pairing_echo_cancel_question_id) {
    using P = online::TwoPlayerPairing;
    {   // an earlier request's refusal, replayed to the same joiner's new request: ignored
        Net n;
        Copy& h = n.add(0x0A000001, "Ben");
        Copy& j = n.add(0x0A000002, "Ann");
        h.p->host("ABCD-EFGH", 0, kW);
        j.p->join(h.ep, online::key_fingerprint(h.key.pub), "ABCD-EFGH-ZZZZ", n.now, n.wall, nn());
        n.deliver();
        CHECK(j.p->why() == "refused");
        j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());   // (Ann again, the right code)
        n.out.clear();
        // replay: a refusal signed by the host for her first request (its echo the first proof) -- built as the host does
        online::PairMsg m;
        m.when = n.wall; m.kind = online::PairMsg::kRefuse; m.token[0] = 'c'; m.build = 7;
        m.echo = P::proof("ABCD-EFGH-ZZZZ", j.key.pub);
        m.name = "Ben";
        online::PairMsg got;
        CHECK(online::read_pair_msg(online::make_pair_msg(h.key, online::key_fingerprint(j.key.pub), m), online::key_fingerprint(j.key.pub), &got));
        j.p->arrived(h.ep, got, n.now, n.wall);
        CHECK(j.p->state() == P::kWaiting);   // (not hers now: ignored)
    }
    {   // a cancel from another key, or with another request's echo: the host still asks
        Net n;
        Copy& h = n.add(0x0A000001, "Ben");
        Copy& j = n.add(0x0A000002, "Ann");
        Copy& k = n.add(0x0A000003, "Max");
        h.p->host("ABCD-EFGH", 0, kW);
        j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
        n.deliver();
        online::PairMsg c;
        c.when = n.wall; c.kind = online::PairMsg::kCancel; c.build = 7; c.name = "Max";
        c.echo = P::proof(h.p->code_text(), j.key.pub);   // (Ann's proof, sent by Max)
        online::PairMsg got;
        CHECK(online::read_pair_msg(online::make_pair_msg(k.key, online::key_fingerprint(h.key.pub), c), online::key_fingerprint(h.key.pub), &got));
        h.p->arrived(k.ep, got, n.now, n.wall);
        CHECK(h.p->asking(nullptr));
        c.name = "Ann";
        c.echo = P::proof("ABCD-EFGH-ZZZZ", j.key.pub);   // (Ann's key, another request's echo)
        CHECK(online::read_pair_msg(online::make_pair_msg(j.key, online::key_fingerprint(h.key.pub), c), online::key_fingerprint(h.key.pub), &got));
        h.p->arrived(j.ep, got, n.now, n.wall);
        CHECK(h.p->asking(nullptr));
    }
    {   // Ann asks (question 1) and gives up; Max asks (question 2): the host's Yes to question 1 decides nothing
        Net n;
        Copy& h = n.add(0x0A000001, "Ben");
        Copy& j = n.add(0x0A000002, "Ann");
        Copy& k = n.add(0x0A000003, "Max");
        h.p->host("ABCD-EFGH", 0, kW);
        j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
        n.deliver();
        const unsigned q1 = h.p->ask_id();
        j.p->cancel(n.wall);
        n.deliver();
        CHECK(h.p->state() == P::kWaiting);
        k.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
        n.deliver();
        CHECK(h.p->ask_id() != q1);
        CHECK(!h.p->decide(q1, true, n.now, n.wall, kSession));
        P::Asker a;
        CHECK(h.p->asking(&a) && a.name == "Max");
    }
}

// a join attempt is taken once: its request replayed (the same nonce) after the host's No asks nothing; a new attempt does
TEST(pairing_attempt_replay) {
    using P = online::TwoPlayerPairing;
    Net n;
    Copy& h = n.add(0x0A000001, "Ben");
    Copy& j = n.add(0x0A000002, "Ann");
    h.p->host("ABCD-EFGH", 0, kW);
    j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
    const auto request = n.out;   // (Ann's request, as sent)
    n.deliver();
    CHECK(h.p->asking(nullptr));
    CHECK(h.p->decide(h.p->ask_id(), false, n.now, n.wall, kSession));
    n.deliver();
    CHECK(h.p->state() == P::kWaiting);
    n.out = request;   // (the same request again: a replay)
    n.deliver();
    CHECK(!h.p->asking(nullptr));
    j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());   // (a new attempt of hers)
    n.deliver();
    CHECK(h.p->asking(nullptr));
}

// the way back's note: the identity's "text" (what the language settings decide) said as the language's
TEST(note_for_reasons) {
    CHECK(twoplayer::note_for("the host's game differs from this one: text (text=FR;setting=FR / text=disc;setting=EN)") == "start:language");
    CHECK(twoplayer::note_for("the other player's game differs from yours: version (1.6 / 1.5)") == "start:differs");
    CHECK(twoplayer::note_for("nobody joined") == "start:noanswer");
    CHECK(twoplayer::note_for("the link could not open its port") == "start:lost");
}

// the host's language taken: refused for another language, a joiner whose install gives the host's text with the host's
// LANGUAGE / VOICES joins with them (the session's only); one whose install cannot is refused as before
// eudisc (lead-approved): each player keeps their own language and voices -- a host in French and a joiner in German are
// asked and joined as they are (nothing adopted); only another disc part is refused
TEST(pairing_keeps_each_language) {
    using P = online::TwoPlayerPairing;
    const std::uint64_t host_text = P::text_parts("text=FR;setting=FR", "voice=FR;pictures=0;dj=FR;djfiles=30:ab", "eu=1");
    const std::uint64_t ann_text = P::text_parts("text=GE;setting=GE", "voice=GE;pictures=0;dj=GE;djfiles=30:cd", "eu=1");
    Net n;
    Copy& h = n.add(0x0A000001, "Ben", 7, host_text);
    Copy& j = n.add(0x0A000002, "Ann", 7, ann_text);
    h.p->host("ABCD-EFGH", 0, kW);
    j.p->join(h.ep, online::key_fingerprint(h.key.pub), h.p->code_text(), n.now, n.wall, nn());
    n.deliver();
    CHECK(h.p->asking(nullptr));
    CHECK(!j.p->adopted(nullptr, nullptr));
    CHECK(h.p->decide(h.p->ask_id(), true, n.now, n.wall, kSession));
    n.deliver();
    CHECK(j.p->state() == P::kGo && h.p->state() == P::kGo);
    // another disc part: refused, said
    Net m;
    Copy& h2 = m.add(0x0A000001, "Ben", 7, host_text);
    Copy& j2 = m.add(0x0A000002, "Ann", 7, P::text_parts("text=FR;setting=FR", "voice=FR;pictures=0;dj=FR;djfiles=30:ab", "eu=0"));
    h2.p->host("ABCD-EFGH", 0, kW);
    j2.p->join(h2.ep, online::key_fingerprint(h2.key.pub), h2.p->code_text(), m.now, m.wall, nn());
    m.deliver();
    CHECK(!h2.p->asking(nullptr));
    CHECK(j2.p->state() == P::kFailed && j2.p->why() == "disc");
}

// what a host may give to be taken: an empty setting or a known language the game shows, voices 0 or 1
TEST(adoptable_settings) {
    CHECK(adoptable_setting("", 1) && adoptable_setting("FR", 0) && adoptable_setting("fr", 1) && adoptable_setting("SW", 0));
    CHECK(!adoptable_setting("JA", 0));    // (the game cannot show it)
    CHECK(!adoptable_setting("XX", 0));    // (no such language)
    CHECK(!adoptable_setting("FR", 2));    // (voices 0 or 1)
    CHECK(!adoptable_setting("FR", -1));
}

// a session's identity: "info.*" fields sent, never compared (eudisc's info.release); English the same language on the US
// disc (its own table) and a European one (GLOBALEN); other languages as they are
TEST(identity_info_and_english) {
    const b3net::Fields us = {{"version", "1.6"}, {"text", "text=EN"}, {"info.release", "US"}};
    const b3net::Fields eu = {{"version", "1.6"}, {"text", "text=EN"}, {"info.release", "EU"}};
    CHECK(b3net::differences(us, eu).empty());
    const b3net::Fields fr = {{"version", "1.6"}, {"text", "text=FR"}, {"info.release", "EU"}};
    CHECK(b3net::differences(us, fr).size() == 1);
    CHECK(LanguagePlan::text_language("disc") == "EN" && LanguagePlan::text_language("EN") == "EN" && LanguagePlan::text_language("FR") == "FR");
}

TEST_MAIN("the two-player session's link before the boot (tools/native/two_player.h)")
