// online M7 (src/native/online_auth): the link's handshake -- both sides reach the same session key; a changed byte, a
// replayed answer, a swapped fresh key or another player's signature are refused
#include "online_auth.h"
#include "../src/b3launcher/sign.h"
#include "test.h"

using namespace b3native::online;

namespace {
struct Side { PlayerKey key; Ephemeral eph; };
Side side() { Side s; make_key(&s.key); make_ephemeral(&s.eph); return s; }
}  // namespace

TEST(handshake_both_sides_one_key) {
    const Side j = side(), h = side();
    const std::string hello = make_hello(j.key, j.eph, 1, "Ben");
    Hello got;
    CHECK(read_hello(hello, &got) && got.index == 1 && got.player == j.key.pub && got.eph == j.eph.pub && got.name == "Ben");
    const std::string answer = make_answer(h.key, h.eph, got.eph, 1, "Host#1");
    Answer a;
    CHECK(read_answer(answer, j.eph.pub, &a) && a.player == h.key.pub && a.eph == h.eph.pub && a.name == "Host1");   // the name, cleaned
    CHECK(read_answer(make_answer(h.key, h.eph, got.eph, 1), j.eph.pub, &a) && a.name.empty() && a.index == 1);
    CHECK(read_answer(make_answer(h.key, h.eph, got.eph, 7), j.eph.pub, &a) && a.index == 7);   // M8: the index the host gives
    CHECK(!read_answer(make_answer(h.key, h.eph, got.eph, kMaxPlayerIndex + 1), j.eph.pub, &a));
    // mods (2026-12-12): index 0 is the host's refusal of another mod set, with its set and names (signed)
    CHECK(judge_answer(make_answer(h.key, h.eph, got.eph, 0, "Host", {}, 0x1234, "Faster cars, Lua AI"), j.eph.pub, nullptr, &a) ==
              AnswerVerdict::kRefusedMods &&
          a.mods == 0x1234 && a.mod_names == "Faster cars, Lua AI");
    CHECK(judge_answer(make_answer(h.key, h.eph, got.eph, 2, "Host", {}, 0x1234, ""), j.eph.pub, nullptr, &a) == AnswerVerdict::kTaken && a.mods == 0x1234);
    {
        std::string forged = make_answer(h.key, h.eph, got.eph, 0, "Host", {}, 0x1234, "Faster cars");
        forged[forged.size() - 64 - 1] ^= 1;   // (its names changed: the signature fails)
        CHECK(judge_answer(forged, j.eph.pub, nullptr, &a) == AnswerVerdict::kInvalid);
        Hello hm;
        CHECK(read_hello(make_hello(j.key, j.eph, 1, "Joiner", 0xBEEF), &hm) && hm.mods == 0xBEEF);   // (the joiner's set, signed)
        std::string fh = make_hello(j.key, j.eph, 1, "Joiner", 0xBEEF);
        fh[fh.size() - 64 - 1] ^= 1;
        CHECK(!read_hello(fh, &hm));
    }
    LinkKey kj, kh;
    CHECK(session_key(j.eph, a.eph, j.eph.pub, a.eph, j.key.pub, a.player, &kj));
    CHECK(session_key(h.eph, got.eph, got.eph, h.eph.pub, got.player, h.key.pub, &kh));
    CHECK(kj == kh && kj.k != (std::array<std::uint8_t, 32>{}));
    // netstack: a datagram sealed by one side (the joiner's, 0) opens at the other with the same sender and counter
    const std::string sealed = kj.seal(std::string("E\x03", 2) + "header!!", 0, 0, 7, "Rdata");   // (a 10-byte header)
    std::string pk;
    CHECK(sealed.size() == 10 + 5 + LinkKey::kTag && sealed.find("Rdata") == std::string::npos);   // (encrypted)
    CHECK(kh.open(sealed, 10, 0, 0, 7, &pk) && pk == "Rdata");
    CHECK(!kh.open(sealed, 10, 1, 0, 7, &pk) && !kh.open(sealed, 10, 0, 0, 8, &pk));   // (another sender or counter: no)
    // another session (new fresh keys): another key
    const Side j2{j.key, side().eph};
    LinkKey k2;
    CHECK(session_key(j2.eph, h.eph.pub, j2.eph.pub, h.eph.pub, j.key.pub, h.key.pub, &k2) && !(k2 == kj));
}

// netstack (2026-12-13): the hello padded to kHelloSize, never smaller than the largest answer (no amplification toward a
// spoofed source); an unpadded hello (a copy from before) still read; padding that is not zeros refused
// netstack (2026-12-13): link_key.h -- the nonce keeps kinds, senders and counters apart; a changed byte of the header
// (the associated data), the ciphertext or the tag refused; the replay window takes each counter once, in any order
TEST(link_key_aead_and_window) {
    LinkKey k;
    for (int i = 0; i < 32; ++i) k.k[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(i * 3);
    const std::string a = k.seal("Ehdr", 1, 0, 1, "the room's chat");
    const std::string b = k.seal("Ehdr", 0, 0, 1, "the room's chat");   // (the other side, the same counter)
    const std::string c = k.seal("ghdr", 1, 0, 1, "the room's chat");   // (another kind)
    CHECK(a.substr(4) != b.substr(4) && a.substr(4) != c.substr(4));   // (three nonces: three ciphertexts)
    std::string out;
    CHECK(k.open(a, 4, 1, 0, 1, &out) && out == "the room's chat");
    for (std::size_t at = 0; at < a.size(); ++at) {
        std::string bad = a;
        bad[at] ^= 0x20;
        CHECK(!k.open(bad, 4, 1, 0, 1, &out));
    }
    CHECK(!k.open(a.substr(0, 4 + 15), 4, 1, 0, 1, &out));   // (shorter than a tag)
    ReplayWindow w;
    CHECK(!w.fresh(0));
    for (std::uint64_t n : {5u, 3u, 9u, 4u}) { CHECK(w.fresh(n)); w.take(n); }
    CHECK(!w.fresh(5) && !w.fresh(3) && !w.fresh(9) && w.fresh(8) && w.fresh(1));
    w.take(200);
    CHECK(!w.fresh(9) && !w.fresh(136) && w.fresh(137) && w.fresh(199) && !w.fresh(200));   // (64 below the newest)
}

TEST(hello_padded) {
    const Side j = side(), h = side();
    const std::string hello = make_hello(j.key, j.eph, 3, "Fifteen_chars_x", 0xFEEDu);
    CHECK(hello.size() == kHelloSize);
    Hello got;
    CHECK(read_hello(hello, &got) && got.index == 3 && got.name == "Fifteen_chars_x" && got.mods == 0xFEEDu);
    std::vector<std::uint16_t> clash;
    for (unsigned i = 0; i < kMaxClash; ++i) clash.push_back(static_cast<std::uint16_t>(1000 + i));
    const std::string biggest = make_answer(h.key, h.eph, got.eph, 3, "Fifteen_chars_x", clash, ~0ull, std::string(kMaxModNames, 'm'));
    CHECK(biggest.size() <= kHelloSize);
    {   // finding 1: the hello's time and host, signed
        Fingerprint host{};
        host[3] = 9;
        Hello th;
        const std::string t = make_hello(j.key, j.eph, 1, "Ann", 0, 1765850000000ull, host);
        CHECK(read_hello(t, &th) && th.time_ms == 1765850000000ull && th.host == host);
        std::string bad = t;
        bad[68 + 3 + 2 + 8 + 7] ^= 1;   // (a second later: the signature no longer holds)
        CHECK(!read_hello(bad, &th));
    }
    const std::size_t whole = 68 + 15 + 2 + 8 + 8 + 8 + 64;   // (the hello without its padding; finding 1: its time and host)
    // hardening: the unpadded hello is refused (its answer would be larger than it, to a source nobody proved)
    CHECK(!read_hello(hello.substr(0, whole), &got));
    std::string bad = hello;
    bad[kHelloSize - 1] = 1;
    CHECK(!read_hello(bad, &got));
    CHECK(!read_hello(hello + std::string(1, '\0'), &got));   // (only the padded size)
}

TEST(handshake_refusals) {
    const Side j = side(), h = side(), mallory = side();
    const std::string hello = make_hello(j.key, j.eph, 2, "Ann");
    Hello got;
    for (std::size_t i = 1; i < hello.size(); ++i) {   // every byte changed: refused
        std::string t = hello;
        t[i] = static_cast<char>(t[i] ^ 0x01);
        CHECK(!read_hello(t, &got));
    }
    // a party on the path swapping the joiner's fresh key for its own: the signature no longer holds
    std::string swapped = hello;
    swapped.replace(35, 32, reinterpret_cast<const char*>(mallory.eph.pub.data()), 32);
    CHECK(!read_hello(swapped, &got));
    CHECK(read_hello(make_hello(j.key, j.eph, 0, "x"), &got) && !read_hello(make_hello(j.key, j.eph, kMaxPlayerIndex + 1, "x"), &got));   // 0: any index (M8); past the last: refused
    CHECK(!read_hello(hello.substr(0, hello.size() - 1), &got) && !read_hello("H", &got));
    const std::string answer = make_answer(h.key, h.eph, j.eph.pub, 1, "Ben");
    Answer a;
    CHECK(!read_answer(answer, mallory.eph.pub, &a));   // an answer to another hello (a replay into a new session)
    for (std::size_t i = 1; i < answer.size(); ++i) {
        std::string t = answer;
        t[i] = static_cast<char>(t[i] ^ 0x80);
        CHECK(!read_answer(t, j.eph.pub, &a));
    }
    // a name the lobby would not keep is refused as it stands
    std::string badname = make_hello(j.key, j.eph, 1, "Bob");
    CHECK(read_hello(badname, &got) && got.name == "Bob");
    CHECK(make_hello(j.key, j.eph, 1, "a=b#c").find("abc") != std::string::npos);   // cleaned before it is signed
    // a low-order fresh key gives no secret
    LinkKey k;
    CHECK(!session_key(j.eph, Key32{}, j.eph.pub, Key32{}, j.key.pub, h.key.pub, &k));
}

// online M7: the invite code pins the host: its own answer taken, another host's (valid) refused, nothing pinned takes any
TEST(pinned_host) {
    const Side j = side(), h = side(), other = side();
    const Fingerprint pin = key_fingerprint(h.key.pub);
    Answer a;
    CHECK(judge_answer(make_answer(h.key, h.eph, j.eph.pub, 1, "Ben"), j.eph.pub, &pin, &a) == AnswerVerdict::kTaken && a.name == "Ben");
    CHECK(judge_answer(make_answer(other.key, other.eph, j.eph.pub, 1, "Eve"), j.eph.pub, &pin, &a) == AnswerVerdict::kOtherHost &&
          a.name == "Eve" && a.player == other.key.pub);   // (told: who answered)
    CHECK(judge_answer(make_answer(other.key, other.eph, j.eph.pub, 1), j.eph.pub, nullptr, &a) == AnswerVerdict::kTaken);   // an address
    std::string bad = make_answer(h.key, h.eph, j.eph.pub, 1, "Ben");
    bad[5] ^= 1;
    CHECK(judge_answer(bad, j.eph.pub, &pin, &a) == AnswerVerdict::kInvalid);
    CHECK(judge_answer(make_answer(h.key, h.eph, other.eph.pub, 1), j.eph.pub, &pin, &a) == AnswerVerdict::kInvalid);   // another hello's
}

// hardening: the link's signed messages mutated (a fixed seed): the parsers never read past what they were given, and a
// message changed anywhere -- its signed part, its signature, its length -- is refused
TEST(signed_message_fuzz_fixed_seed) {
    const Side j = side(), h = side();
    const std::string hello = make_hello(j.key, j.eph, 2, "Ann", 7, 1765850000000ull);
    const std::string answer = make_answer(h.key, h.eph, j.eph.pub, 2, "Ben", {3, 4}, 7, "a mod");
    WhoNonce n{};
    n[0] = 9;
    const std::string who_answer = make_who_answer(h.key, n, "Ben", kWhoInLobby);
    Fingerprint me = key_fingerprint(j.key.pub);
    const std::string invite = make_invite(h.key, me, 1765850000000ull, "Ben");
    const std::string signed_who = make_who(n, &j.key);
    std::uint32_t seed = 0x61757468u;
    auto rnd = [&](std::uint32_t k) { seed = seed * 1664525u + 1013904223u; return k ? (seed >> 8) % k : 0u; };
    bool ok = true;
    int changed = 0;
    for (int round = 0; round < 6000; ++round) {
        const int which = static_cast<int>(rnd(5));
        const std::string& base = which == 0 ? hello : which == 1 ? answer : which == 2 ? who_answer : which == 3 ? invite : signed_who;
        std::string m = base;
        const int muts = 1 + static_cast<int>(rnd(3));
        for (int k = 0; k < muts; ++k) {
            switch (rnd(4)) {
            case 0: if (!m.empty()) m[rnd(static_cast<std::uint32_t>(m.size()))] ^= static_cast<char>(1 + rnd(255)); break;
            case 1: m.resize(rnd(static_cast<std::uint32_t>(m.size()) + 1)); break;
            case 2: m.insert(rnd(static_cast<std::uint32_t>(m.size()) + 1), 1, static_cast<char>(rnd(256))); break;
            case 3: m += std::string(rnd(40), static_cast<char>(rnd(256))); break;
            }
        }
        if (m == base) continue;
        ++changed;
        Hello hh; Answer aa; Key32 k; std::string nm; Invite iv; WhoNonce wn;
        switch (which) {
        case 0: ok &= !read_hello(m, &hh); break;
        case 1: ok &= !read_answer(m, j.eph.pub, &aa); break;
        case 2: ok &= !read_who_answer(m, n, &k, &nm); break;
        case 3: ok &= !read_invite(m, me, &iv); break;
        case 4: {   // (an ask's nonce is not signed; its asker is only when its signature holds)
            Key32 asker{};
            if (read_who(m, &wn, &asker) && asker != Key32{}) ok &= m.compare(19, 32, signed_who, 19, 32) == 0 || asker == j.key.pub;
            break;
        }
        }
    }
    CHECK(ok && changed > 5000);
}

// item 8b: an ask for a code's host carries a proof that it knows the code (who_proof over the code's secret and the ask's own
// nonce): read back as made; another code's or another nonce's proof differs; an ask without one says so
TEST(who_asks_prove_the_code) {
    const Side j = side();
    WhoNonce n{};
    n[3] = 7;
    const std::array<std::uint8_t, 32> code{1, 2, 3, 4, 5}, other{1, 2, 3, 4, 6};   // (codes' secrets: online_code.h code_secret_of)
    const WhoProof p = who_proof(code, n);
    const std::string w = make_who(n, &j.key, &p);
    WhoNonce got{};
    Key32 asker{};
    WhoProof gp{};
    bool has = false;
    CHECK(read_who(w, &got, &asker, &gp, &has) && has && gp == p && asker == j.key.pub && got == n);
    CHECK(who_proof(other, n) != p);
    WhoNonce n2 = n;
    n2[0] ^= 1;
    CHECK(who_proof(code, n2) != p);   // (a proof seen once is no proof for another ask)
    const std::string plain = make_who(n, nullptr);
    CHECK(read_who(plain, &got, &asker, &gp, &has) && !has && asker == Key32{});
}

// item 8a's relay: a presence id sealed by one joiner to another's player key opens only there, only from that sender --
// not at the host passing it on, not changed, not from another key
TEST(presence_id_sealed_through_the_host) {
    const Side ann = side(), max = side(), host = side();
    PresenceId id{};
    for (std::size_t i = 0; i < id.size(); ++i) id[i] = static_cast<std::uint8_t>(i * 7 + 1);
    const std::string m = seal_presence(ann.key, max.key.pub, 3, id);
    CHECK(m.size() == kSealedPresenceSize && m[0] == 'y' && m[1] == 3);
    CHECK(m.find(std::string(reinterpret_cast<const char*>(id.data()), id.size())) == std::string::npos);   // (not in the clear)
    PresenceId got{};
    CHECK(open_presence(max.key, ann.key.pub, m, &got) && got == id);
    CHECK(!open_presence(host.key, ann.key.pub, m, &got));   // (the host: cannot)
    CHECK(!open_presence(max.key, host.key.pub, m, &got));   // (from another key: refused)
    std::string relayed = m;
    relayed[1] = 2;   // (the host makes the index the sender's: not signed, harmless)
    CHECK(open_presence(max.key, ann.key.pub, relayed, &got) && got == id);
    for (std::size_t at : {std::size_t(2), std::size_t(40), std::size_t(70), m.size() - 1}) {
        std::string bad = m;
        bad[at] ^= 1;
        CHECK(!open_presence(max.key, ann.key.pub, bad, &got));
    }
    CHECK(!open_presence(max.key, ann.key.pub, m.substr(0, m.size() - 1), &got));
    CHECK(seal_presence(ann.key, max.key.pub, 3, id) != m);   // (a fresh key each time)
}

TEST_MAIN("the link's handshake (src/native/online_auth)")

// twoplayer: TWO-PLAYER MODES' pairing message -- signed by its sender, taken only by the player it is for, every field
// back as sent; one changed byte, another recipient, a bad kind or a long name: not taken
TEST(two_player_pair_msg) {
    const Side a = side(), b = side();
    PairMsg m;
    m.when = 1765000000000ull;
    m.kind = PairMsg::kAccept;
    for (std::size_t i = 0; i < 8; ++i) m.token[i] = static_cast<std::uint8_t>(0xA0 + i);
    m.build = 0x0123456789ABCDEFull;
    m.boot_to = 2;
    m.name = "Ben";
    const std::string d = make_pair_msg(a.key, key_fingerprint(b.key.pub), m);
    PairMsg r;
    CHECK(read_pair_msg(d, key_fingerprint(b.key.pub), &r));
    CHECK(r.from == a.key.pub && r.when == m.when && r.kind == PairMsg::kAccept && r.token == m.token && r.build == m.build);
    CHECK(r.boot_to == 2 && r.name == "Ben" && r.number == a.key.number);
    CHECK(!read_pair_msg(d, key_fingerprint(a.key.pub), &r));   // (for b only)
    for (std::size_t i = 0; i < d.size(); i += 7) {
        std::string t = d;
        t[i] = static_cast<char>(t[i] ^ 0x40);
        CHECK(!read_pair_msg(t, key_fingerprint(b.key.pub), &r));
    }
    CHECK(!read_pair_msg(d.substr(0, d.size() - 1), key_fingerprint(b.key.pub), &r));
    m.kind = 9;
    CHECK(!read_pair_msg(make_pair_msg(a.key, key_fingerprint(b.key.pub), m), key_fingerprint(b.key.pub), &r));
    m.kind = PairMsg::kRequest;
    m.boot_to = 7;
    CHECK(!read_pair_msg(make_pair_msg(a.key, key_fingerprint(b.key.pub), m), key_fingerprint(b.key.pub), &r));
    // (an invite is not a pairing message, nor the other way)
    m.boot_to = 0;
    CHECK(!read_invite(make_pair_msg(a.key, key_fingerprint(b.key.pub), m), key_fingerprint(b.key.pub), nullptr));
    CHECK(!read_pair_msg(make_invite(a.key, key_fingerprint(b.key.pub), m.when, "Ben"), key_fingerprint(b.key.pub), &r));
}

// a public host's 'w' answer is taken only with a name and number as the other signed readers
// take them -- a line break or tab in its name, forged and signed by the host's own key, became layout lines of FIND
// GAMES' screen; a number over 9999 likewise refused. An honest answer (its name cleaned by make_who_answer) passes
TEST(a_who_answer_with_a_dirty_name_is_refused) {
    const Side h = side();
    WhoNonce n{};
    for (std::size_t i = 0; i < n.size(); ++i) n[i] = static_cast<std::uint8_t>(i + 1);
    const std::string honest = make_who_answer(h.key, n, "Ben");
    Key32 k; std::string nm;
    CHECK(read_who_answer(honest, n, &k, &nm) && nm == "Ben");
    // the same answer with its 3-byte name replaced, signed again by the host's key (as a changed copy can)
    const auto forge = [&](const std::string& name3, std::uint16_t number) {
        std::string d = honest.substr(0, honest.size() - 64);
        d.replace(51, 3, name3);
        d[51 + 3] = static_cast<char>(number >> 8);
        d[51 + 4] = static_cast<char>(number & 0xFF);
        const std::string m = std::string("B3LINK2/who") + d.substr(1);
        std::uint8_t sig[64];
        b3launcher::sign::ed25519_sign(h.key.seed.data(), m.data(), m.size(), sig);
        return d + std::string(reinterpret_cast<const char*>(sig), 64);
    };
    CHECK(read_who_answer(forge("Bxn", h.key.number), n, &k, &nm) && nm == "Bxn");   // (the forge itself is sound)
    CHECK(!read_who_answer(forge("B\nn", h.key.number), n, &k, &nm));
    CHECK(!read_who_answer(forge("B\tn", h.key.number), n, &k, &nm));
    CHECK(!read_who_answer(forge("Ben", 10000), n, &k, &nm));
}
