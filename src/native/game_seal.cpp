#include "game_seal.h"
#include "online_version.h"

#include <algorithm>
#include <chrono>

#include "../b3launcher/sign.h"

#include <cstring>
#include <deque>
#include <mutex>

namespace b3native::online {

namespace sg = b3launcher::sign;

namespace {
// netstack (2026-12-13): B3PAIR2, version 2 -- the game's datagrams encrypted (link_key.h), the pair's key from BLAKE2b
constexpr char kHelloCtx[] = "B3PAIR2/hello", kAnswerCtx[] = "B3PAIR2/answer", kKeyCtx[] = "B3PAIR2/key";
constexpr unsigned kVer = version::kSeal;   // (online_version.h)   // (finding 9: 4, the pair hello's time)   // (netstep7: 3, the data's "I hear you directly" bit, kHearsDirect)
constexpr unsigned kHearsDirect = 0x80;   // netstep7: in a data datagram's version byte (authenticated: the AEAD's header)
void put(std::string& s, const Key32& k) { s.append(reinterpret_cast<const char*>(k.data()), k.size()); }
Key32 get(const std::string& s, std::size_t at) {
    Key32 k{};
    std::memcpy(k.data(), s.data() + at, 32);
    return k;
}
std::string sign_tail(const PlayerKey& k, const char* ctx, const std::string& d) {
    const std::string m = std::string(ctx) + d.substr(1);
    std::uint8_t sig[64];
    sg::ed25519_sign(k.seed.data(), m.data(), m.size(), sig);
    return d + std::string(reinterpret_cast<const char*>(sig), 64);
}
bool verify_tail(const Key32& pub, const char* ctx, const std::string& d, std::size_t end) {
    const std::string m = std::string(ctx) + d.substr(1, end - 1);
    return sg::ed25519_verify(pub.data(), m.data(), m.size(), reinterpret_cast<const std::uint8_t*>(d.data()) + end);
}
bool pair_key(const Ephemeral& mine, const Key32& theirs, const Key32& hello_eph, const Key32& answer_eph, const Key32& hello_pub,
              const Key32& answer_pub, unsigned from, unsigned to, LinkKey* out) {
    std::uint8_t shared[32];
    if (!sg::x25519(shared, mine.secret.data(), theirs.data())) return false;
    std::string t;   // (netstack: BLAKE2b-256 keyed with the secret over the context and the handshake, link_key.h)
    put(t, hello_eph);
    put(t, answer_eph);
    put(t, hello_pub);
    put(t, answer_pub);
    t += static_cast<char>(from);
    t += static_cast<char>(to);
    *out = derive_link_key(shared, kKeyCtx, t);
    sg::wipe(shared, sizeof shared);
    return true;
}
}  // namespace

GameSeal& game_seal() {
    static GameSeal g;
    return g;
}

namespace {
void (*g_relay_sender)(unsigned, const std::string&) = nullptr;
std::mutex g_inbox_m;
std::deque<std::pair<unsigned, std::string>> g_inbox;
}  // namespace
void set_relay_sender(void (*send)(unsigned, const std::string&)) { g_relay_sender = send; }
bool relay_send(unsigned to, const std::string& raw) {
    if (!g_relay_sender) return false;
    g_relay_sender(to, raw);
    return true;
}
void relay_push(unsigned from, std::string raw) {
    std::lock_guard<std::mutex> lk(g_inbox_m);
    if (g_inbox.size() < 512) g_inbox.emplace_back(from, std::move(raw));   // (a bounded inbox: the game reads it each frame)
}
bool relay_pop(unsigned* from, std::string* raw) {
    std::lock_guard<std::mutex> lk(g_inbox_m);
    if (g_inbox.empty()) return false;
    *from = g_inbox.front().first;
    *raw = std::move(g_inbox.front().second);
    g_inbox.pop_front();
    return true;
}

void GameSeal::set_me(const PlayerKey* key, unsigned index) {
    if (me_ == key && index_ == index) return;
    me_ = key;
    index_ = index;
    for (auto& kv : peers_) {   // (every pair proven again under the new index)
        const Peer old = kv.second;
        kv.second = Peer{};
        kv.second.ep = kv.second.t = old.t;
        kv.second.lan = old.lan;
        kv.second.v6 = old.v6;
        kv.second.pub = old.pub;
    }
}

void GameSeal::set_peer(unsigned index, const Addr& ep, const Key32& pub) {
    if (ep.unspecified()) { peers_.erase(index); return; }
    Peer& p = peers_[index];
    if (p.t == ep && p.pub == pub) return;   // (netstep7: the table's, not where it went since)
    const Addr lan = p.lan, v6 = p.v6;
    p = Peer{};
    p.ep = p.t = ep;
    p.lan = lan;
    p.v6 = v6;
    p.pub = pub;
}

void GameSeal::set_lan(unsigned index, const Addr& ep) {
    const auto it = peers_.find(index);
    if (it == peers_.end()) return;
    Peer& p = it->second;
    if (p.lan == ep) return;
    p.lan = ep;
    if (p.ep != p.t) { p.ep = p.t; p.keyed = false; p.hello.clear(); }   // (gone: back to the table's)
}

void GameSeal::set_v6(unsigned index, const Addr& ep) {
    const auto it = peers_.find(index);
    if (it == peers_.end()) return;
    Peer& p = it->second;
    if (p.v6 == ep) return;
    p.v6 = ep;
    if (p.ep != p.t) { p.ep = p.t; p.keyed = false; p.hello.clear(); }   // (gone or another: back to the table's)
}

Addr GameSeal::endpoint(unsigned index) const {
    const auto it = peers_.find(index);
    return it != peers_.end() ? it->second.ep : Addr();
}

bool GameSeal::relayed(unsigned index) const {
    const auto it = peers_.find(index);
    return it != peers_.end() && it->second.relay;
}

GameSeal::Out GameSeal::to_peer(const Peer& p, unsigned index, std::string data) const {
    Out o{p.ep, std::move(data)};
    if (p.relay) { o.relay = true; o.to = index; }
    return o;
}

bool GameSeal::proven(unsigned index) const {
    const auto it = peers_.find(index);
    return it != peers_.end() && it->second.keyed;
}
std::uint64_t GameSeal::last_opened(unsigned index) const {
    const auto it = peers_.find(index);
    return it == peers_.end() ? 0 : it->second.last_open;
}

GameSeal::Peer* GameSeal::known(unsigned index, const Addr& src) {
    const auto it = peers_.find(index);
    if (it == peers_.end() || it->second.ep != src) return nullptr;
    return &it->second;
}

std::string GameSeal::make_pair_hello(unsigned to, Peer& p) {
    if (!make_ephemeral(&p.mine)) return "";
    std::string d(1, 'Q');
    d += static_cast<char>(kVer);
    d += static_cast<char>(index_);
    d += static_cast<char>(to);
    put(d, me_->pub);
    put(d, p.mine.pub);
    // finding 9 (review: a replayed old pair hello re-keyed a proven pair): its time, this copy's clock (never the same or
    // older than its last), signed; the other side takes only a newer one from this player than the last it took
    const std::uint64_t wall = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch()).count());
    q_time_ = clock_ ? clock_->next() : std::max(wall, q_time_ + 1);
    for (int i = 7; i >= 0; --i) d += static_cast<char>(q_time_ >> (8 * i));
    return sign_tail(*me_, kHelloCtx, d);
}

void GameSeal::keyed(Peer& p, const LinkKey& k) {
    p.key = k;
    p.keyed = true;
    p.ctr = 0;
    p.hi = 0;
    p.bits = 0;
    p.hello.clear();
    p.probes = 0;
}

std::vector<GameSeal::Out> GameSeal::send(unsigned to, const std::string& payload, std::uint64_t now) {
    std::vector<Out> out;
    const auto it = peers_.find(to);
    if (it == peers_.end() || !me_) { ++counts_.held_back; return out; }
    Peer& p = it->second;
    if (p.keyed) {
        std::string d(1, 'G');
        const bool hears = p.last_direct_in && now < p.last_direct_in + kDirectHoldMs;   // netstep7: I hear it directly
        d += static_cast<char>(kVer | (hears ? kHearsDirect : 0u));
        d += static_cast<char>(index_);
        d += static_cast<char>(to);
        const std::uint64_t c = ++p.ctr;
        for (int i = 7; i >= 0; --i) d += static_cast<char>(c >> (8 * i));
        // netstack: the payload encrypted, the 12-byte header its associated data; from and to in the nonce (one key for the
        // pair's two directions)
        std::string sealed = p.key.seal(d, static_cast<std::uint8_t>(index_), static_cast<std::uint8_t>(to), c, payload);
        if (p.relay) {
            if (now >= p.next_direct) {   // (netstep7: the same datagram directly too: a way that opened since is found)
                p.next_direct = now + kDirectTryMs;
                out.push_back(Out{p.ep, sealed});
                ++counts_.direct_tries;
            }
        }
        if (!p.v6.unspecified() && p.ep != p.v6 && now >= p.next_v6) {   // (IPv6 step e: IPv6 preferred once it works --
            p.next_v6 = now + kV6TryMs;                                      //  finding 2: proven both ways first)
            challenge(p, to, p.v6, now, &out);
            ++counts_.v6_tries;
        }
        out.push_back(to_peer(p, to, std::move(sealed)));
        ++counts_.sealed;
        return out;
    }
    ++counts_.held_back;   // not proven: the payload is not sent; a probe when one is due
    if (now >= p.next_probe) {
        if (p.hello.empty()) p.hello = make_pair_hello(to, p);
        if (p.probes >= kFastProbes) p.relay = true;   // (no answer to the direct probes: the pair goes by the relay)
        if (!p.hello.empty()) {
            out.push_back(to_peer(p, to, p.hello));
            ++counts_.probes;
            if (!p.lan.unspecified() && p.lan != p.ep) out.push_back(Out{p.lan, p.hello});   // (netstep7: its LAN candidate)
            if (!p.v6.unspecified() && p.v6 != p.ep) out.push_back(Out{p.v6, p.hello});      // (IPv6 step d: its IPv6 one)
        }
        ++p.probes;
        p.next_probe = now + (p.probes < kFastProbes ? kProbeMs : kSlowProbeMs);
    }
    return out;
}

// finding 2: a sealed datagram of a pair's own kinds -- 'G' (the game's), 'V' / 'v' (a path's challenge and its echo) --
// with the pair's counter (one window for all three)
std::string GameSeal::seal_kind(Peer& p, unsigned to, char kind, const std::string& body) {
    std::string d(1, kind);
    d += static_cast<char>(kVer);
    d += static_cast<char>(index_);
    d += static_cast<char>(to);
    const std::uint64_t c = ++p.ctr;
    for (int i = 7; i >= 0; --i) d += static_cast<char>(c >> (8 * i));
    return p.key.seal(d, static_cast<std::uint8_t>(index_), static_cast<std::uint8_t>(to), c, body);
}
bool GameSeal::verify_budget(Peer& p, std::uint64_t now) {
    if (now >= p.verify_from + 1000 || now < p.verify_from) { p.verify_from = now; p.verify_n = 0; }
    return ++p.verify_n <= kVerifiesPerSec;
}
bool GameSeal::open_counted(Peer* p, unsigned f, const std::string& raw, std::string* body, std::uint64_t now) {
    if (!p->keyed || raw.size() < kOverhead) return false;
    std::uint64_t c = 0;
    for (int i = 0; i < 8; ++i) c = c << 8 | static_cast<unsigned char>(raw[4 + static_cast<std::size_t>(i)]);
    if (c == 0 || !p->key.open(raw, 12, static_cast<std::uint8_t>(f), static_cast<std::uint8_t>(index_), c, body)) {
        // (many in a row: the other copy has another key, e.g. it came back: prove the pair again)
        // (finding 7: what set_me keeps -- the table's address, the LAN and IPv6 candidates, the key -- so the proof again can
        // reach the player where it is; it starts from the table's, as the first one did)
        if (++p->bad >= kBadToRekey && (!p->last_open || now >= p->last_open + kRekeyQuietMs)) {
            const Peer keep = *p;
            *p = Peer{};
            p->ep = p->t = keep.t.unspecified() ? keep.ep : keep.t;
            p->lan = keep.lan;
            p->v6 = keep.v6;
            p->pub = keep.pub;
        }
        return false;
    }
    p->bad = 0;
    p->last_open = std::max<std::uint64_t>(now, 1);
    if (c > p->hi) {   // a later one: the window moves
        const std::uint64_t shift = c - p->hi;
        p->bits = shift >= 64 ? 0 : p->bits << shift;
        p->bits |= 1;
        p->hi = c;
    } else {
        const std::uint64_t back = p->hi - c;
        if (back >= 64 || (p->bits >> back & 1)) return false;   // replayed, or too old
        p->bits |= 1ull << back;
    }
    return true;
}
int GameSeal::rank(const Peer& p, const Addr& at) {
    if (!p.v6.unspecified() && at == p.v6) return 3;
    if (!p.lan.unspecified() && at == p.lan) return 2;
    return 1;
}
bool GameSeal::worth(const Peer& p, const Addr& at, std::uint64_t now) const {
    if (rank(p, at) > rank(p, p.ep)) return true;
    return p.relay || !p.last_ep_in || now >= p.last_ep_in + kDirectHoldMs;   // (where they go now: gone quiet)
}
// finding 2: a challenge to `at` (a path not proven both ways yet), at most one every kValidateMs per path
void GameSeal::challenge(Peer& p, unsigned to, const Addr& at, std::uint64_t now, std::vector<Out>* out) {
    if (!p.keyed || at.unspecified() || at == p.ep || !out) return;
    if (p.val_to == at && p.val_at && now < p.val_at + kValidateMs) return;
    std::uint64_t n = 0;
    if (!secure_random(&n, sizeof n) || n == 0) n = (p.ctr + 1) * 0x9E3779B97F4A7C15ull | 1;
    p.val_to = at;
    p.val_nonce = n;
    p.val_at = std::max<std::uint64_t>(now, 1);
    std::string body;
    for (int i = 7; i >= 0; --i) body += static_cast<char>(n >> (8 * i));
    out->push_back(Out{at, seal_kind(p, to, 'V', body)});
    ++counts_.validations;
}

bool GameSeal::receive(const Addr& src, const std::string& raw, std::uint64_t now, unsigned* from, std::string* payload,
                       std::vector<Out>* out) {
    auto refuse = [&]() { ++counts_.refused; return false; };
    if (raw.size() < 4 || (static_cast<unsigned char>(raw[1]) & ~kHearsDirect) != kVer || !me_) return refuse();
    if (raw[0] != 'G' && static_cast<unsigned char>(raw[1]) != kVer) return refuse();   // (the bit on data only)
    const unsigned f = static_cast<unsigned char>(raw[2]), t = static_cast<unsigned char>(raw[3]);
    if (t != index_ || f == index_) return refuse();   // (not to me, or my own sent back)
    // only from where the table says that player is; a signed hello or answer from that address on another port (the
    // player's router gave its game socket another one) moves the port there once it holds (only the same address: a
    // table cannot be turned on a third party this way)
    Peer* p = known(f, src);
    const auto pi = peers_.find(f);
    // netstep7: from its LAN candidate (a signed hello or answer, or a datagram sealed with the pair's key, proves it)
    // (IPv6 step d: or its IPv6 candidate, proven the same way)
    // (finding 2: or the table's own, while its datagrams go elsewhere)
    Peer* lan = !p && pi != peers_.end() && ((!pi->second.lan.unspecified() && pi->second.lan == src) ||
                                              (!pi->second.v6.unspecified() && pi->second.v6 == src) ||
                                              (!pi->second.t.unspecified() && pi->second.t == src) ||
                                              (!pi->second.learnt.unspecified() && pi->second.learnt == src)) ? &pi->second : nullptr;
    Peer* moved = !p && !lan && pi != peers_.end() && pi->second.ep.same_host(src) && (raw[0] == 'Q' || raw[0] == 'q') ? &pi->second : nullptr;
    if (!p && !moved && !lan) return refuse();
    if (lan) p = lan;
    if (moved) p = moved;
    return take(p, f, moved != nullptr, false, lan != nullptr, src, raw, now, from, payload, out);
}

bool GameSeal::receive_relayed(unsigned from_index, const std::string& raw, std::uint64_t now, unsigned* from, std::string* payload, std::vector<Out>* out) {
    if (raw.size() < 4 || (static_cast<unsigned char>(raw[1]) & ~kHearsDirect) != kVer || !me_ ||
        (raw[0] != 'G' && static_cast<unsigned char>(raw[1]) != kVer)) { ++counts_.refused; return false; }
    const unsigned f = static_cast<unsigned char>(raw[2]), t = static_cast<unsigned char>(raw[3]);
    const auto pi = peers_.find(f);
    if (f != from_index || t != index_ || f == index_ || pi == peers_.end()) { ++counts_.refused; return false; }
    if (!pi->second.keyed) pi->second.relay = true;   // (the handshake reached me by the relay: my answers go back the same way;
                                                      //  netstep7: once proven, the data's bit decides, take())
    return take(&pi->second, f, false, true, false, Addr::v4(0, 0), raw, now, from, payload, out);
}

bool GameSeal::take(Peer* p, unsigned f, bool moved, bool relayed, bool lan, const Addr& src, const std::string& raw,
                    std::uint64_t now, unsigned* from, std::string* payload, std::vector<Out>* out) {
    auto refuse = [&]() { ++counts_.refused; return false; };
    // netstep7: proven at its LAN candidate: its datagrams go there from now on
    // (IPv6 step e: a pair on the relay that proves a candidate directly leaves the relay for it -- the other side, hearing
    // it there, says so in its datagrams' bit; if it stops hearing it, the relay again: the netstep7 logic below)
    const auto take_lan = [&]() {
        if (lan && p->ep != src) {
            p->ep = src;
            p->relay = false;
            p->last_ep_in = std::max<std::uint64_t>(now, 1);   // (the review's check: a move: not "quiet" at once)
            ++(src.is_v4() ? counts_.lan_found : counts_.v6_found);
            if (moves_.size() < 64) moves_.emplace_back(f, src);   // (the log's: taken each receive)
        }
    };
    if (raw[0] == 'V' || raw[0] == 'v') {   // finding 2: a path's challenge, or its echo
        if (static_cast<unsigned char>(raw[1]) != kVer) return refuse();
        std::string body;
        if (!open_counted(p, f, raw, &body, now) || body.size() != 8) return refuse();
        if (raw[0] == 'V') {   // echoed back where it came from (relayed: by the relay)
            out->push_back(relayed ? to_peer(*p, f, seal_kind(*p, f, 'v', body)) : Out{src, seal_kind(*p, f, 'v', body)});
            return false;
        }
        std::uint64_t n = 0;
        for (int i = 0; i < 8; ++i) n = n << 8 | static_cast<unsigned char>(body[static_cast<std::size_t>(i)]);
        if (relayed || n != p->val_nonce || src != p->val_to) return false;   // (not this path's: nothing moves)
        if (p->ep != src && worth(*p, src, now)) {   // proven both ways (and better, or where they go went quiet): there
            p->ep = src;
            p->relay = false;
            p->last_ep_in = std::max<std::uint64_t>(now, 1);   // (the review's check: else "quiet" at once, and it flapped back)
            ++(src.is_v4() ? counts_.lan_found : counts_.v6_found);
            if (moves_.size() < 64) moves_.emplace_back(f, src);   // (the log's: taken each receive)
        }
        p->val_to = Addr();
        p->val_nonce = 0;
        return false;
    }
    if (raw[0] == 'G') {
        std::string d;
        if (!open_counted(p, f, raw, &d, now)) return refuse();
        if (from) *from = f;
        if (payload) *payload = std::move(d);
        ++counts_.opened;
        // finding 2: from a known address that is not where its datagrams go: taken (the key proves it), that path challenged
        // when worth it (a better one, or where they go went quiet)
        if (!relayed && src == p->ep) p->last_ep_in = std::max<std::uint64_t>(now, 1);
        if (lan && !relayed && src != p->ep && worth(*p, src, now)) challenge(*p, f, src, now, out);
        // netstep7: each side's own way from what the other says it hears -- direct while my direct datagrams reach it
        // (its bit), the relay once they stop (it heard them before: a way that broke, or works one way only)
        if (!relayed) p->last_direct_in = std::max<std::uint64_t>(now, 1);
        const bool heard = (static_cast<unsigned char>(raw[1]) & kHearsDirect) != 0;
        if (heard) {
            p->heard_once = true;
            if (p->relay) { p->relay = false; ++counts_.direct_found; }
        } else if (p->heard_once && !p->relay) {
            p->relay = true;
            p->next_direct = now + kDirectTryMs;
            ++counts_.direct_lost;
        }
        return true;
    }
    if (raw[0] == 'Q') {   // a hello: checked against the table's key for that player
        if (raw.size() != 4 + 64 + 8 + 64 || get(raw, 4) != p->pub || !verify_budget(*p, now) || !verify_tail(p->pub, kHelloCtx, raw, 76)) return refuse();
        const Key32 their = get(raw, 36);
        if (p->keyed && their == p->their_eph && !p->answer.empty()) { out->push_back(relayed ? to_peer(*p, f, p->answer) : Out{src, p->answer}); return false; }   // (again: the same answer)
        // finding 9: a hello older than (or as old as) the last taken from this player is a copy: dropped, nothing reset
        std::uint64_t qt = 0;
        for (int i = 0; i < 8; ++i) qt = qt << 8 | static_cast<unsigned char>(raw[68 + static_cast<std::size_t>(i)]);
        // (by its key; only while the pair is keyed -- an unkeyed pair has nothing to protect, and a copy taken then is healed
        // by the 50-bad proof again; a player back with its clock set back is taken)
        std::uint64_t& last = q_taken_[p->pub];
        if (p->keyed && qt <= last) return refuse();
        if (moved) { p->ep.port = src.port; p->learnt = p->ep; p->keyed = false; p->hello.clear(); }   // (its real port: proven again there)
        if (now - p->last_hello_in < 100 && p->last_hello_in) return false;   // (at most ten new hellos a second per player: each costs signatures)
        p->last_hello_in = now;
        if (!p->hello.empty() && !p->keyed && index_ < f) return false;   // both said hello: the lower index's wins (it will be answered)
        Ephemeral e;
        LinkKey k;
        if (!make_ephemeral(&e) || !pair_key(e, their, their, e.pub, p->pub, me_->pub, f, index_, &k)) return refuse();
        std::string d(1, 'q');
        d += static_cast<char>(kVer);
        d += static_cast<char>(index_);
        d += static_cast<char>(f);
        put(d, me_->pub);
        put(d, e.pub);
        put(d, their);
        p->answer = sign_tail(*me_, kAnswerCtx, d);
        p->their_eph = their;
        last = qt;   // (finding 9: taken)
        keyed(*p, k);
        // (finding 2: answered where it came from; where my datagrams go moves only once that path is proven both ways)
        out->push_back(relayed ? to_peer(*p, f, p->answer) : Out{src, p->answer});
        return false;
    }
    if (raw[0] == 'q') {   // the answer to my hello
        if (raw.size() != 4 + 96 + 64 || p->hello.empty() || get(raw, 4) != p->pub || get(raw, 68) != p->mine.pub ||
            !verify_budget(*p, now) || !verify_tail(p->pub, kAnswerCtx, raw, 100))
            return refuse();
        if (moved) { p->ep.port = src.port; p->learnt = p->ep; }
        LinkKey k;
        if (!pair_key(p->mine, get(raw, 36), p->mine.pub, get(raw, 36), me_->pub, p->pub, index_, f, &k)) return refuse();
        keyed(*p, k);
        take_lan();
        return false;
    }
    return refuse();
}

}  // namespace b3native::online
