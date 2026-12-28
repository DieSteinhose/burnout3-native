#include "online_auth.h"
#include "sha256.h"
#include "online_version.h"

#include "../b3launcher/sign.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace b3native::online {

namespace sg = b3launcher::sign;

namespace {
// netstack (2026-12-13): B3LINK3 and version 4 -- the link's packets encrypted (link_key.h), the key from BLAKE2b; a copy
// of version 3 and one of 4 never take each other's hellos, answers or probes
constexpr char kHelloCtx[] = "B3LINK3/hello", kAnswerCtx[] = "B3LINK3/answer", kKeyCtx[] = "B3LINK3/key";
// (the version: online_version.h auth() -- kAuth, or a check run's own)
void put16(std::string& s, std::uint16_t v) { s += static_cast<char>(v >> 8); s += static_cast<char>(v & 255); }
std::uint16_t get16(const std::string& s, std::size_t at) {
    return static_cast<std::uint16_t>(static_cast<unsigned char>(s[at]) << 8 | static_cast<unsigned char>(s[at + 1]));
}
void put(std::string& s, const Key32& k) { s.append(reinterpret_cast<const char*>(k.data()), k.size()); }
Key32 get(const std::string& s, std::size_t at) {
    Key32 k{};
    std::memcpy(k.data(), s.data() + at, 32);
    return k;
}
std::string signed_part(const char* ctx, const std::string& d, std::size_t end) { return std::string(ctx) + d.substr(1, end - 1); }
}  // namespace

namespace {
constexpr char kWhoCtx[] = "B3LINK2/who";
// checks only (--strict: B3NATIVE_ONLINE_TEST_RUN=<id>, pkgcheck: its port block): a 'W' ask carries the run's id in its
// padding's last 4 bytes, and a copy takes only its own run's -- two check runs on one machine never see each other's games
// (2026-12-17: concurrent pairs' discovery crossing). 0: every 'W' as before
std::uint32_t test_run_id() {
    static const std::uint32_t id = [] { const char* e = std::getenv("B3NATIVE_ONLINE_TEST_RUN"); return e && *e ? static_cast<std::uint32_t>(std::strtoul(e, nullptr, 10)) : 0u; }();
    return id;
}
}  // namespace
WhoProof who_proof(const std::array<std::uint8_t, 32>& code_secret, const WhoNonce& nonce) {
    std::string m = "b3online/who-proof/v2/";
    m.append(reinterpret_cast<const char*>(code_secret.data()), code_secret.size());
    m.append(reinterpret_cast<const char*>(nonce.data()), nonce.size());
    const auto h = b3native::sha256(m.data(), m.size());
    WhoProof p{};
    for (std::size_t i = 0; i < p.size(); ++i) p[i] = h[i];
    return p;
}
std::string make_who(const WhoNonce& nonce, const PlayerKey* me, const WhoProof* proof) {
    std::string d(1, 'W');
    d += static_cast<char>(version::auth());
    d.append(reinterpret_cast<const char*>(nonce.data()), nonce.size());
    if (me) {   // (a friend's ping: who asks, signed over the nonce)
        d += '\1';
        put(d, me->pub);
        const std::string m = signed_part(kWhoCtx, d, d.size());
        std::uint8_t sig[64];
        sg::ed25519_sign(me->seed.data(), m.data(), m.size(), sig);
        d.append(reinterpret_cast<const char*>(sig), 64);
    }
    d.resize(kWhoSize, '\0');
    if (proof) {
        d[kWhoProofAt] = '\1';
        for (std::size_t i = 0; i < proof->size(); ++i) d[kWhoProofAt + 1 + i] = static_cast<char>((*proof)[i]);
    }
    if (const std::uint32_t id = test_run_id())
        for (int i = 0; i < 4; ++i) d[kWhoSize - 4 + i] = static_cast<char>(id >> (8 * i));
    return d;
}
bool read_who(const std::string& d, WhoNonce* nonce, Key32* asker, WhoProof* proof, bool* has_proof) {
    if (d.size() != kWhoSize || d[0] != 'W' || static_cast<unsigned char>(d[1]) != version::auth()) return false;
    if (const std::uint32_t id = test_run_id()) {   // (checks: another run's ask -- not answered)
        std::uint32_t got = 0;
        for (int i = 0; i < 4; ++i) got |= static_cast<std::uint32_t>(static_cast<unsigned char>(d[kWhoSize - 4 + i])) << (8 * i);
        if (got != id) return false;
    }
    std::memcpy(nonce->data(), d.data() + 2, nonce->size());
    if (asker) {
        *asker = Key32{};
        if (d[18] == '\1') {
            const std::string m = signed_part(kWhoCtx, d, 19 + 32);
            const Key32 k = get(d, 19);
            if (sg::ed25519_verify(k.data(), m.data(), m.size(), reinterpret_cast<const std::uint8_t*>(d.data()) + 19 + 32)) *asker = k;
        }
    }
    if (has_proof) *has_proof = d[kWhoProofAt] == '\1';
    if (proof)
        for (std::size_t k = 0; k < proof->size(); ++k) (*proof)[k] = static_cast<std::uint8_t>(d[kWhoProofAt + 1 + k]);
    return true;
}
std::string make_who_answer(const PlayerKey& host, const WhoNonce& nonce, const std::string& name, std::uint8_t state, const WhoGame& game) {
    const std::string n = clean_name(name);
    std::string d(1, 'w');
    d += static_cast<char>(version::auth());
    put(d, host.pub);
    d.append(reinterpret_cast<const char*>(nonce.data()), nonce.size());
    d += static_cast<char>(n.size());
    d += n;
    put16(d, host.number);
    d += static_cast<char>(state);
    d.append(reinterpret_cast<const char*>(host.code_salt.data()), host.code_salt.size());   // (the short code's: the asker checks it)
    d += static_cast<char>(game.players);
    d += static_cast<char>(game.max);
    d += static_cast<char>(game.flags);
    d += static_cast<char>(game.compat);
    for (int i = 7; i >= 0; --i) d += static_cast<char>(game.mods >> (8 * i));
    for (int i = 3; i >= 0; --i) d += static_cast<char>(game.sysflags >> (8 * i));
    const std::size_t np = std::min<std::size_t>(game.params.size(), 12);
    d += static_cast<char>(np);
    for (std::size_t k = 0; k < np; ++k)
        for (int i = 3; i >= 0; --i) d += static_cast<char>(static_cast<std::uint32_t>(game.params[k]) >> (8 * i));
    const std::string m = signed_part(kWhoCtx, d, d.size());
    std::uint8_t sig[64];
    sg::ed25519_sign(host.seed.data(), m.data(), m.size(), sig);
    d.append(reinterpret_cast<const char*>(sig), 64);
    return d;
}
bool read_who_answer(const std::string& d, const WhoNonce& nonce, Key32* host, std::string* name, std::uint16_t* number, std::uint8_t* state,
                     std::array<std::uint8_t, 8>* salt, WhoGame* game) {
    if (d.size() < 2 + 32 + 16 + 1 + 3 + 8 + 4 + 13 + 64 || d.size() > kWhoSize || d[0] != 'w' || static_cast<unsigned char>(d[1]) != version::auth()) return false;
    const std::size_t nl = static_cast<unsigned char>(d[50]);
    if (nl > 15 || d.size() < 51 + nl + 3 + 8 + 4 + 13 + 64) return false;
    const std::size_t np = static_cast<unsigned char>(d[51 + nl + 3 + 8 + 4 + 12]);
    if (np > 12) return false;
    const std::size_t end = 51 + nl + 3 + 8 + 4 + 13 + 4 * np;
    if (d.size() != end + 64 || std::memcmp(d.data() + 34, nonce.data(), 16) != 0) return false;
    const Key32 k = get(d, 2);
    const std::string m = signed_part(kWhoCtx, d, end);
    if (!sg::ed25519_verify(k.data(), m.data(), m.size(), reinterpret_cast<const std::uint8_t*>(d.data()) + end)) return false;
    // (the name and number as every other signed reader takes them -- a line break or a tab in
    //  a public host's name became layout lines of FIND GAMES' screen)
    if (clean_name(d.substr(51, nl)) != d.substr(51, nl) || get16(d, 51 + nl) > 9999) return false;
    if (host) *host = k;
    if (name) *name = d.substr(51, nl);
    if (number) *number = get16(d, 51 + nl);
    if (state) *state = static_cast<std::uint8_t>(d[51 + nl + 2]);
    if (salt) std::memcpy(salt->data(), d.data() + 51 + nl + 3, 8);
    if (game) {
        const std::size_t g = 51 + nl + 3 + 8;
        game->players = static_cast<std::uint8_t>(d[g]);
        game->max = static_cast<std::uint8_t>(d[g + 1]);
        game->flags = static_cast<std::uint8_t>(d[g + 2]);
        game->compat = static_cast<std::uint8_t>(d[g + 3]);
        auto u = [&](std::size_t at, int n) { std::uint64_t v = 0; for (int i = 0; i < n; ++i) v = v << 8 | static_cast<unsigned char>(d[at + i]); return v; };
        game->mods = u(g + 4, 8);
        game->sysflags = static_cast<std::uint32_t>(u(g + 12, 4));
        game->params.clear();
        for (std::size_t k = 0; k < np; ++k) game->params.push_back(static_cast<std::int32_t>(static_cast<std::uint32_t>(u(g + 17 + 4 * k, 4))));
    }
    return true;
}

namespace {
constexpr char kInviteCtx[] = "B3LINK2/invite";
void put64(std::string& s, std::uint64_t v) { for (int i = 7; i >= 0; --i) s += static_cast<char>(v >> (8 * i)); }
std::uint64_t get64(const std::string& s, std::size_t at) {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = v << 8 | static_cast<unsigned char>(s[at + i]);
    return v;
}
}  // namespace
std::string make_invite(const PlayerKey& from, const Fingerprint& to, std::uint64_t when, const std::string& name) {
    const std::string n = clean_name(name);
    std::string d(1, 'I');
    d += static_cast<char>(version::auth());
    put(d, from.pub);
    d.append(reinterpret_cast<const char*>(to.data()), to.size());
    put64(d, when);
    d += static_cast<char>(n.size());
    d += n;
    put16(d, from.number);
    const std::string m = signed_part(kInviteCtx, d, d.size());
    std::uint8_t sig[64];
    sg::ed25519_sign(from.seed.data(), m.data(), m.size(), sig);
    d.append(reinterpret_cast<const char*>(sig), 64);
    return d;
}
namespace {
constexpr char kPairCtx[] = "B3LINK2/twoplayer";
constexpr std::size_t kPairFixed = 2 + 32 + 8 + 8 + 1 + 8 + 8 + 1 + 8 + 8 + 1;   // (to the name)
}  // namespace
std::string make_pair_msg(const PlayerKey& from, const Fingerprint& to, const PairMsg& m) {
    const std::string n = clean_name(m.name);
    std::string d(1, 'T');
    d += static_cast<char>(version::auth());
    put(d, from.pub);
    d.append(reinterpret_cast<const char*>(to.data()), to.size());
    put64(d, m.when);
    d += static_cast<char>(m.kind);
    d.append(reinterpret_cast<const char*>(m.token.data()), m.token.size());
    put64(d, m.build);
    d += static_cast<char>(m.boot_to);
    put64(d, m.text);
    d.append(reinterpret_cast<const char*>(m.echo.data()), m.echo.size());
    d += static_cast<char>(n.size());
    d += n;
    put16(d, from.number);
    const std::string sm = signed_part(kPairCtx, d, d.size());
    std::uint8_t sig[64];
    sg::ed25519_sign(from.seed.data(), sm.data(), sm.size(), sig);
    d.append(reinterpret_cast<const char*>(sig), 64);
    return d;
}
bool read_pair_msg(const std::string& d, const Fingerprint& me, PairMsg* out) {
    if (d.size() < kPairFixed + 2 + 64 || d.size() > kPairFixed + 15 + 2 + 64 || d[0] != 'T' || static_cast<unsigned char>(d[1]) != version::auth())
        return false;
    if (std::memcmp(d.data() + 34, me.data(), me.size()) != 0) return false;
    const std::size_t nl = static_cast<unsigned char>(d[kPairFixed - 1]);
    if (nl > 15 || d.size() != kPairFixed + nl + 2 + 64) return false;
    const std::size_t end = kPairFixed + nl + 2;
    PairMsg m;
    m.from = get(d, 2);
    m.when = get64(d, 42);
    m.kind = static_cast<std::uint8_t>(d[50]);
    std::memcpy(m.token.data(), d.data() + 51, 8);
    m.build = get64(d, 59);
    m.boot_to = static_cast<std::uint8_t>(d[67]);
    m.text = get64(d, 68);
    std::memcpy(m.echo.data(), d.data() + 76, 8);
    m.name = d.substr(kPairFixed, nl);
    m.number = get16(d, kPairFixed + nl);
    if (m.kind < PairMsg::kRequest || m.kind > PairMsg::kWait || clean_name(m.name) != m.name || m.number > 9999 || m.boot_to > 4) return false;
    const std::string sm = signed_part(kPairCtx, d, end);
    if (!sg::ed25519_verify(m.from.data(), sm.data(), sm.size(), reinterpret_cast<const std::uint8_t*>(d.data()) + end)) return false;
    if (out) *out = m;
    return true;
}
bool read_invite(const std::string& d, const Fingerprint& me, Invite* out) {
    // (any version from kInviteShapeSince: the same shape and domain -- the signature checked before the version is read)
    if (d.size() < 2 + 32 + 8 + 8 + 1 + 2 + 64 || d.size() > 2 + 32 + 8 + 8 + 1 + 15 + 2 + 64 || d[0] != 'I' || static_cast<unsigned char>(d[1]) < kInviteShapeSince)
        return false;
    if (std::memcmp(d.data() + 34, me.data(), me.size()) != 0) return false;   // (to another player: not taken)
    const std::size_t nl = static_cast<unsigned char>(d[50]);
    if (nl > 15 || d.size() != 51 + nl + 2 + 64) return false;
    const std::size_t end = 51 + nl + 2;
    Invite v;
    v.version = static_cast<unsigned char>(d[1]);
    v.from = get(d, 2);
    v.when = get64(d, 42);
    v.name = d.substr(51, nl);
    v.number = get16(d, 51 + nl);
    if (clean_name(v.name) != v.name || v.number > 9999) return false;
    const std::string m = signed_part(kInviteCtx, d, end);
    if (!sg::ed25519_verify(v.from.data(), m.data(), m.size(), reinterpret_cast<const std::uint8_t*>(d.data()) + end)) return false;
    if (out) *out = v;
    return true;
}

Ephemeral::~Ephemeral() { sg::wipe(secret.data(), secret.size()); }   // (netstack)

bool make_ephemeral(Ephemeral* e) {
    if (!secure_random(e->secret.data(), e->secret.size())) return false;
    sg::x25519_public(e->pub.data(), e->secret.data());
    return true;
}

std::string make_hello(const PlayerKey& me, const Ephemeral& eph, unsigned index, const std::string& name, std::uint64_t mods,
                       std::uint64_t time_ms, const Fingerprint& host) {
    const std::string n = clean_name(name);
    std::string d(1, 'H');
    d += static_cast<char>(version::auth());
    d += static_cast<char>(index);
    put(d, me.pub);
    put(d, eph.pub);
    d += static_cast<char>(n.size());
    d += n;
    put16(d, me.number);
    for (int i = 7; i >= 0; --i) d += static_cast<char>(mods >> (8 * i));
    for (int i = 7; i >= 0; --i) d += static_cast<char>(time_ms >> (8 * i));   // (finding 1)
    d.append(reinterpret_cast<const char*>(host.data()), host.size());
    const std::string m = signed_part(kHelloCtx, d, d.size());
    std::uint8_t sig[64];
    sg::ed25519_sign(me.seed.data(), m.data(), m.size(), sig);
    d.append(reinterpret_cast<const char*>(sig), 64);
    if (d.size() < kHelloSize) d.resize(kHelloSize, '\0');   // (netstack: the padding, after the signature)
    return d;
}

bool read_hello(const std::string& d, Hello* out) {
    if (d.size() < 3 + 32 + 32 + 1 + 64 || d[0] != 'H' || static_cast<unsigned char>(d[1]) != version::auth()) return false;
    const unsigned index = static_cast<unsigned char>(d[2]);
    const std::size_t nl = static_cast<unsigned char>(d[67]);
    const std::size_t whole = 68 + nl + 2 + 8 + 8 + 8 + 64;
    if (index > kMaxPlayerIndex || nl > 15 || d.size() != kHelloSize || whole > kHelloSize) return false;
    for (std::size_t i = whole; i < d.size(); ++i)   // (netstack: the padding: zeros only)
        if (d[i] != '\0') return false;
    const std::size_t end = 68 + nl + 2 + 8 + 8 + 8;
    Hello h;
    h.index = index;
    h.player = get(d, 3);
    h.eph = get(d, 35);
    h.name = d.substr(68, nl);
    h.number = get16(d, 68 + nl);
    if (h.number > 9999) return false;
    for (int i = 0; i < 8; ++i) h.mods = h.mods << 8 | static_cast<unsigned char>(d[68 + nl + 2 + static_cast<std::size_t>(i)]);
    for (int i = 0; i < 8; ++i) h.time_ms = h.time_ms << 8 | static_cast<unsigned char>(d[68 + nl + 10 + static_cast<std::size_t>(i)]);
    for (std::size_t i = 0; i < 8; ++i) h.host[i] = static_cast<std::uint8_t>(d[68 + nl + 18 + i]);
    if (clean_name(h.name) != h.name) return false;
    const std::string m = signed_part(kHelloCtx, d, end);
    if (!sg::ed25519_verify(h.player.data(), m.data(), m.size(), reinterpret_cast<const std::uint8_t*>(d.data()) + end)) return false;
    if (out) *out = h;
    return true;
}

std::string make_answer(const PlayerKey& host, const Ephemeral& eph, const Key32& joiner_eph, unsigned index, const std::string& name,
                        const std::vector<std::uint16_t>& clash, std::uint64_t mods, const std::string& mod_names) {
    const std::string n = clean_name(name);
    std::string d(1, 'h');
    d += static_cast<char>(version::auth());
    put(d, host.pub);
    put(d, eph.pub);
    put(d, joiner_eph);
    d += static_cast<char>(index);
    d += static_cast<char>(n.size());
    d += n;
    put16(d, host.number);
    const std::size_t nc = std::min<std::size_t>(clash.size(), kMaxClash);
    d += static_cast<char>(nc);
    for (std::size_t i = 0; i < nc; ++i) put16(d, clash[i]);
    for (int i = 7; i >= 0; --i) d += static_cast<char>(mods >> (8 * i));
    const std::string mn = mod_names.substr(0, kMaxModNames);
    d += static_cast<char>(mn.size());
    d += mn;
    const std::string m = signed_part(kAnswerCtx, d, d.size());
    std::uint8_t sig[64];
    sg::ed25519_sign(host.seed.data(), m.data(), m.size(), sig);
    d.append(reinterpret_cast<const char*>(sig), 64);
    return d;
}

bool read_answer(const std::string& d, const Key32& my_eph, Answer* out) {
    if (d.size() < 2 + 96 + 2 + 64 || d[0] != 'h' || static_cast<unsigned char>(d[1]) != version::auth()) return false;
    const unsigned index = static_cast<unsigned char>(d[98]);
    const std::size_t nl = static_cast<unsigned char>(d[99]);
    if (index > kMaxPlayerIndex || nl > 15 || d.size() < 100 + nl + 3 + 64) return false;   // (index 0: refused, mods)
    const std::size_t nc = static_cast<unsigned char>(d[100 + nl + 2]);
    if (nc > kMaxClash || d.size() < 100 + nl + 3 + 2 * nc + 9 + 64) return false;
    const std::size_t mo = 100 + nl + 3 + 2 * nc;
    const std::size_t nm = static_cast<unsigned char>(d[mo + 8]);
    if (nm > kMaxModNames || d.size() != mo + 9 + nm + 64) return false;
    if (get(d, 66) != my_eph) return false;   // an answer to another hello
    Answer a;
    a.player = get(d, 2);
    a.eph = get(d, 34);
    a.index = index;
    a.name = d.substr(100, nl);
    if (clean_name(a.name) != a.name) return false;
    a.number = get16(d, 100 + nl);
    if (a.number > 9999) return false;
    for (std::size_t i = 0; i < nc; ++i) a.clash.push_back(get16(d, 100 + nl + 3 + 2 * i));
    for (int i = 0; i < 8; ++i) a.mods = a.mods << 8 | static_cast<unsigned char>(d[mo + static_cast<std::size_t>(i)]);
    a.mod_names.clear();   // (the host's mod names shown in a message -- printable characters only)
    for (const char c : d.substr(mo + 9, nm)) if (c >= 32 && c < 127) a.mod_names += c;
    const std::size_t end = mo + 9 + nm;
    const std::string m = signed_part(kAnswerCtx, d, end);
    if (!sg::ed25519_verify(a.player.data(), m.data(), m.size(), reinterpret_cast<const std::uint8_t*>(d.data()) + end)) return false;
    if (out) *out = a;
    return true;
}

AnswerVerdict judge_answer(const std::string& d, const Key32& my_eph, const Fingerprint* pin, Answer* out) {
    Answer a;
    if (!read_answer(d, my_eph, &a)) return AnswerVerdict::kInvalid;
    if (out) *out = a;
    if (pin && key_fingerprint(a.player) != *pin) return AnswerVerdict::kOtherHost;
    return a.index == 0 ? AnswerVerdict::kRefusedMods : AnswerVerdict::kTaken;
}

bool session_key(const Ephemeral& mine, const Key32& theirs, const Key32& joiner_eph, const Key32& host_eph, const Key32& joiner_player,
                 const Key32& host_player, LinkKey* out) {
    std::uint8_t shared[32];
    if (!sg::x25519(shared, mine.secret.data(), theirs.data())) return false;
    // netstack: BLAKE2b-256 keyed with the secret over the context and both fresh and player keys (link_key.h)
    std::string t;
    put(t, joiner_eph);
    put(t, host_eph);
    put(t, joiner_player);
    put(t, host_player);
    const LinkKey k = derive_link_key(shared, kKeyCtx, t);
    sg::wipe(shared, sizeof shared);   // (the secret's copy)
    if (out) *out = k;
    return true;
}


namespace {
constexpr char kPresenceSealCtx[] = "b3online/presence-seal/1";
void presence_key(std::uint8_t k[32], const std::uint8_t shared[32], const std::uint8_t eph[32], const Key32& from, const Key32& to) {
    std::string m(kPresenceSealCtx);
    m.append(reinterpret_cast<const char*>(eph), 32);
    m.append(reinterpret_cast<const char*>(from.data()), 32);
    m.append(reinterpret_cast<const char*>(to.data()), 32);
    sg::blake2b_keyed(k, 32, shared, 32, m.data(), m.size());
}
std::string presence_signed(const std::string& eph_ct, const Key32& from, const Key32& to) {
    std::string m(kPresenceSealCtx);
    m += eph_ct;
    m.append(reinterpret_cast<const char*>(from.data()), 32);
    m.append(reinterpret_cast<const char*>(to.data()), 32);
    return m;
}
}  // namespace

std::string seal_presence(const PlayerKey& me, const Key32& to, unsigned index, const PresenceId& id) {
    std::uint8_t eph_secret[32], eph[32], to_x[32], shared[32], k[32];
    if (!secure_random(eph_secret, sizeof eph_secret)) return std::string();
    sg::x25519_public(eph, eph_secret);
    sg::ed25519_public_to_x25519(to_x, to.data());
    const bool ok = sg::x25519(shared, eph_secret, to_x);
    sg::wipe(eph_secret, sizeof eph_secret);
    if (!ok) return std::string();
    presence_key(k, shared, eph, me.pub, to);
    sg::wipe(shared, sizeof shared);
    const std::uint8_t nonce[12] = {};   // (a fresh key each message: one nonce)
    const std::string ct = sg::aead_seal(k, nonce, to.data(), 32, id.data(), id.size());
    sg::wipe(k, sizeof k);
    const std::string eph_ct = std::string(reinterpret_cast<const char*>(eph), 32) + ct;
    const std::string m = presence_signed(eph_ct, me.pub, to);
    std::uint8_t sig[64];
    sg::ed25519_sign(me.seed.data(), m.data(), m.size(), sig);
    return std::string(1, 'y') + static_cast<char>(index) + eph_ct + std::string(reinterpret_cast<const char*>(sig), 64);
}

bool open_presence(const PlayerKey& me, const Key32& from, const std::string& d, PresenceId* id) {
    if (d.size() != kSealedPresenceSize || d[0] != 'y') return false;
    const std::string eph_ct = d.substr(2, 32 + 32);
    const std::string m = presence_signed(eph_ct, from, me.pub);
    if (!sg::ed25519_verify(from.data(), m.data(), m.size(), reinterpret_cast<const std::uint8_t*>(d.data()) + 2 + 64)) return false;
    std::uint8_t my_x[32], shared[32], k[32];
    sg::ed25519_seed_to_x25519(my_x, me.seed.data());
    const bool ok = sg::x25519(shared, my_x, reinterpret_cast<const std::uint8_t*>(eph_ct.data()));
    sg::wipe(my_x, sizeof my_x);
    if (!ok) return false;
    presence_key(k, shared, reinterpret_cast<const std::uint8_t*>(eph_ct.data()), from, me.pub);
    sg::wipe(shared, sizeof shared);
    const std::uint8_t nonce[12] = {};
    std::string plain;
    const bool opened = sg::aead_open(k, nonce, me.pub.data(), 32, eph_ct.data() + 32, 32, &plain);
    sg::wipe(k, sizeof k);
    if (!opened || plain.size() != 16) return false;
    if (id) for (std::size_t i = 0; i < 16; ++i) (*id)[i] = static_cast<std::uint8_t>(plain[i]);
    return true;
}

}  // namespace b3native::online
