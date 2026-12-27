// dht.cpp -- the short code's host through the public DHT: bencode, the get_peers / announce_peer walk, the joiner's
// probes (dht.h).
#include "dht.h"
#include "net_addr.h"
#include "sha256.h"
#include "player_key.h"
#include <algorithm>
#include <cstring>

namespace b3native::online::dht {

namespace { bool g_allow_private = false; }
void allow_private_for_checks(bool on) { g_allow_private = on; }

bool public_unicast(std::uint32_t ip) {   // (the classes: net_addr.h, shared with IPv6)
    return v4_public_unicast(ip, g_allow_private);
}
bool usable(const Addr& e) { return e.port != 0 && b3native::online::public_unicast(e, g_allow_private); }

namespace {
// "a.b.c.d:port" or "[v6]:port" exactly (a port given); false for anything else
bool parse_node_line(const std::string& t, Addr* e) {
    Addr a;
    if (t.empty() || !parse_addr(t, 0, &a) || !a.port) return false;
    if (t[0] != '[' && !a.is_v4()) return false;   // (a bare v6 has no port)
    *e = a;
    return true;
}
}  // namespace

std::vector<Addr> merge_nodes(const std::vector<Addr>& fresh, const std::vector<Addr>& old) {
    std::vector<Addr> out;
    for (const auto* list : {&fresh, &old})
        for (const Addr& e : *list) {
            if (out.size() >= kNodeCacheMax) return out;
            if (usable(e) && std::find(out.begin(), out.end(), e) == out.end()) out.push_back(e);
        }
    return out;
}
std::vector<Addr> parse_node_cache(const std::string& text) {
    std::vector<Addr> got;
    std::size_t a = 0;
    while (a < text.size() && got.size() < kNodeCacheMax) {
        std::size_t b = text.find('\n', a);
        if (b == std::string::npos) b = text.size();
        std::string line = text.substr(a, b - a);
        a = b + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line.size() > 47 || line[0] == '#') continue;   // (47: "[" 39 "]:" 5)
        Addr e;
        if (!parse_node_line(line, &e)) continue;
        if (usable(e) && std::find(got.begin(), got.end(), e) == got.end()) got.push_back(e);
    }
    return got;
}
std::string node_cache_text(const std::vector<Addr>& nodes) {
    std::string t = "# DHT nodes that answered (Burnout 3's online: a bootstrap kept between runs; safe to delete)\n";
    std::size_t n = 0;
    for (const Addr& e : nodes) {
        if (n++ >= kNodeCacheMax) break;
        t += addr_text(e) + "\n";
    }
    return t;
}

namespace {
Id labelled_hash(const char* label, const std::uint8_t* b, std::size_t n) {
    std::string m = "b3online/" + std::to_string(kOnlineDhtVersion) + "/" + label + "/";
    m.append(reinterpret_cast<const char*>(b), n);
    const auto h = b3native::sha256(m.data(), m.size());
    Id id{};
    std::copy(h.begin(), h.begin() + 20, id.begin());
    return id;
}
}  // namespace
Id infohash_for(const std::array<std::uint8_t, 32>& code_secret) { return labelled_hash("code-dht", code_secret.data(), code_secret.size()); }
Id rendezvous_hash(const std::array<std::uint8_t, 32>& code_secret) { return labelled_hash("code-join", code_secret.data(), code_secret.size()); }

Id presence_hash_for(const std::array<std::uint8_t, 16>& presence_id) {
    std::string m = "b3online/" + std::to_string(kOnlineDhtVersion) + "/presence-id/";
    m.append(reinterpret_cast<const char*>(presence_id.data()), presence_id.size());
    const auto h = b3native::sha256(m.data(), m.size());
    Id id{};
    std::copy(h.begin(), h.begin() + 20, id.begin());
    return id;
}

// ---- bencode
const Value* Value::get(const std::string& key) const {
    if (kind != kDict) return nullptr;
    for (const Entry& e : dict) if (e.key == key) return &e.value;
    return nullptr;
}

namespace {
struct Reader {
    const std::string& d;
    std::size_t at = 0, items = 0;
    bool value(Value* v, std::size_t depth) {
        if (at >= d.size() || depth > kMaxDepth || ++items > kMaxItems) return false;
        const char c = d[at];
        if (c == 'i') {
            const std::size_t e = d.find('e', at);
            if (e == std::string::npos || e == at + 1 || e - at > 21) return false;
            v->kind = Value::kInt;
            char* end = nullptr;
            const std::string n = d.substr(at + 1, e - at - 1);
            v->i = std::strtoll(n.c_str(), &end, 10);
            if (!end || *end) return false;
            at = e + 1;
            return true;
        }
        if (c == 'l' || c == 'd') {
            ++at;
            v->kind = c == 'l' ? Value::kList : Value::kDict;
            while (at < d.size() && d[at] != 'e') {
                if (v->kind == Value::kList) {
                    v->list.emplace_back();
                    if (!value(&v->list.back(), depth + 1)) return false;
                } else {
                    Value k;
                    if (!str(&k)) return false;
                    v->dict.emplace_back(k.s, Value{});
                    if (!value(&v->dict.back().value, depth + 1)) return false;
                }
            }
            if (at >= d.size()) return false;
            ++at;
            return true;
        }
        return str(v);
    }
    bool str(Value* v) {
        std::size_t n = 0, p = at;
        while (p < d.size() && d[p] >= '0' && d[p] <= '9' && p - at < 5) n = n * 10 + static_cast<std::size_t>(d[p++] - '0');
        if (p == at || p >= d.size() || d[p] != ':' || n > d.size() - p - 1) return false;
        v->kind = Value::kStr;
        v->s = d.substr(p + 1, n);
        at = p + 1 + n;
        return true;
    }
};
void put_str(std::string& o, const std::string& s) { o += std::to_string(s.size()) + ":" + s; }
}  // namespace

bool decode(const std::string& data, Value* out) {
    if (data.size() > kMaxMessage) return false;
    Reader r{data};
    Value v;
    if (!r.value(&v, 0) || r.at != data.size()) return false;
    *out = std::move(v);
    return true;
}

std::string encode(const Value& v) {
    std::string o;
    switch (v.kind) {
    case Value::kInt: o += "i" + std::to_string(v.i) + "e"; break;
    case Value::kStr: put_str(o, v.s); break;
    case Value::kList:
        o += 'l';
        for (const auto& x : v.list) o += encode(x);
        o += 'e';
        break;
    case Value::kDict: {
        auto d = v.dict;
        std::sort(d.begin(), d.end(), [](const Entry& a, const Entry& b) { return a.key < b.key; });
        o += 'd';
        for (const auto& [k, x] : d) { put_str(o, k); o += encode(x); }
        o += 'e';
        break;
    }
    }
    return o;
}

// ---- BEP 32 compact forms (IPv6 step f)
std::string compact_peer(const Addr& a) {
    std::string o;
    if (a.is_v4()) {
        const std::uint32_t ip = a.ip4();
        for (int i = 3; i >= 0; --i) o += static_cast<char>(ip >> (8 * i));
    } else {
        o.append(reinterpret_cast<const char*>(a.b.data()), 16);
    }
    o += static_cast<char>(a.port >> 8);
    o += static_cast<char>(a.port & 255);
    return o;
}
bool parse_compact_peer(const std::string& s, Addr* out) {
    if (s.size() != 6 && s.size() != 18) return false;
    const auto u = [&](std::size_t i) { return static_cast<std::uint8_t>(s[i]); };
    Addr a;
    if (s.size() == 6) {
        a = Addr::v4(std::uint32_t(u(0)) << 24 | std::uint32_t(u(1)) << 16 | std::uint32_t(u(2)) << 8 | u(3), static_cast<std::uint16_t>(u(4) << 8 | u(5)));
    } else {
        std::array<std::uint8_t, 16> b{};
        for (std::size_t i = 0; i < 16; ++i) b[i] = u(i);
        a = Addr::v6(b, static_cast<std::uint16_t>(u(16) << 8 | u(17)));
        if (a.is_v4()) return false;   // (an IPv4-mapped one in the IPv6 form: not BEP 32's)
    }
    if (a.unspecified() || !a.port) return false;
    if (out) *out = a;
    return true;
}
bool parse_compact_node(const std::string& s, std::size_t at, bool v6, Id* id, Addr* ep) {
    const std::size_t n = v6 ? kNodeEntry6 : kNodeEntry4;
    if (at + n > s.size()) return false;
    if (id) std::memcpy(id->data(), s.data() + at, 20);
    return parse_compact_peer(s.substr(at + 20, n - 20), ep);
}

// ---- the lookup
namespace {
std::string id_str(const Id& id) { return std::string(reinterpret_cast<const char*>(id.data()), id.size()); }
std::string tid_str(std::uint16_t t) { return std::string{static_cast<char>(t >> 8), static_cast<char>(t & 255)}; }
int fam(const Addr& a) { return a.is_v4() ? 0 : 1; }
}  // namespace

// a random transaction id per query (a reply is taken only when its id and its source match a query in flight)
std::uint16_t Lookup::new_tid() {
    std::uint16_t t = 0;
    if (!b3native::online::secure_random(&t, sizeof t)) t = static_cast<std::uint16_t>(next_tid_ * 40503u + 1);
    ++next_tid_;
    return t;
}

bool Lookup::closer(const Node& a, const Node& b) const {
    for (std::size_t i = 0; i < 20; ++i) {
        const std::uint8_t x = a.id[i] ^ c_.target[i], y = b.id[i] ^ c_.target[i];
        if (x != y) return x < y;
    }
    return false;
}

void Lookup::start(const Config& c, std::uint64_t now, Send send) {
    c_ = c;
    next_tid_ = 1;
    sec_start_ = now;
    sec_n_ = 0;
    send_ = std::move(send);
    started_ = true;
    done_ = false;
    start_ = now;
    nodes_.clear();
    peers_.clear();
    peer_from_.clear();
    vouched_.clear();
    seen_votes_.clear();
    queries_ = announces_ = replies_ = 0;
    announced_to_.clear();
    best_by_round_.clear();
    suspects_ = 0;
    turn_ = 0;
    for (const Addr& e : c.bootstrap)
        if (usable(e) && (c.v6 || e.is_v4())) { Node n; n.ep = e; nodes_.push_back(n); }
}

// the next node to ask: a router first; else the closest not asked yet, when it is among the k closest not known to be
// silent (Kademlia: a walk asks no farther; it is over when those k answered)
// (f2: per family -- each walks to its own k closest)
Lookup::Node* Lookup::pick(int f) {
    Node* best = nullptr;
    for (Node& n : nodes_) {
        if (n.st != Node::kNew || fam(n.ep) != f) continue;
        if (!n.id_known) return &n;
        if (!best || closer(n, *best)) best = &n;
    }
    if (!best) return nullptr;
    std::size_t nearer = 0;   // (suspects do not count among the k: a walk goes on past them to the real closest)
    for (const Node& x : nodes_)
        if (fam(x.ep) == f && x.id_known && x.st != Node::kFailed && !suspect(x.id) && &x != best && closer(x, *best) && ++nearer >= c_.k)
            return nullptr;
    return best;
}

// a family is done when no node of it is left to ask, or its k closest known all answered
bool Lookup::family_converged(int f) {
    if (!pick(f)) return true;
    std::vector<const Node*> known;
    for (const Node& n : nodes_) if (fam(n.ep) == f && n.id_known && n.st != Node::kFailed && !suspect(n.id)) known.push_back(&n);
    std::sort(known.begin(), known.end(), [this](const Node* a, const Node* b) { return closer(*a, *b); });
    bool done = !known.empty();
    for (std::size_t i = 0; i < known.size() && i < c_.k; ++i)
        if (known[i]->st != Node::kAnswered) done = false;
    return done;
}

void Lookup::tick(std::uint64_t now) {
    if (!started_ || done_) return;
    std::size_t in_flight = 0;
    for (Node& n : nodes_) {
        if (n.st == Node::kSent && now - n.sent_at >= c_.query_timeout_ms) n.st = Node::kFailed;
        if (n.st == Node::kSent) ++in_flight;
    }
    if (now - start_ >= c_.deadline_ms) { finish(now); return; }
    if (now - sec_start_ >= 1000) { sec_start_ = now; sec_n_ = 0; }
    while (in_flight < c_.alpha && queries_ < c_.max_queries && sec_n_ < c_.queries_per_s) {
        // (f2: the families take turns -- the one whose turn it is, else the other; IPv4 only: always IPv4)
        Node* n = pick(turn_);
        if (!n) n = pick(1 - turn_);
        if (!n) break;
        turn_ = 1 - fam(n->ep);
        n->tid = new_tid();
        n->st = Node::kSent;
        n->sent_at = now;
        ++in_flight;
        ++queries_;
        ++sec_n_;
        send_(n->ep, "d1:ad2:id20:" + id_str(c_.self) + "9:info_hash20:" + id_str(c_.target) + (c_.v6 ? "4:wantl2:n42:n6e" : "") +
                         "e1:q9:get_peers2:roi1e1:t2:" + tid_str(n->tid) + "1:y1:qe");
    }
    if (in_flight) return;
    // converged: the query budget spent, or each family done (no node of it left to ask, or its k closest known all
    // answered)
    const bool converged = queries_ >= c_.max_queries || (family_converged(0) && family_converged(1));
    if (converged) finish(now);
}

void Lookup::finish(std::uint64_t) {
    if (done_) return;
    done_ = true;
    if (!c_.announce) return;
    // the k closest plausible of each family (f2: an IPv6 node keeps this copy's IPv6 source, an IPv4 one its IPv4
    // one), and at most kMaxSuspects suspects
    std::vector<Node*> ok, ok6, sus;
    for (Node& n : nodes_)
        if (n.st == Node::kAnswered && n.id_known && !n.token.empty()) (suspect(n.id) ? sus : fam(n.ep) ? ok6 : ok).push_back(&n);
    const auto by_distance = [this](const Node* a, const Node* b) { return closer(*a, *b); };
    std::sort(ok.begin(), ok.end(), by_distance);
    std::sort(ok6.begin(), ok6.end(), by_distance);
    std::sort(sus.begin(), sus.end(), by_distance);
    if (ok.size() > c_.k) ok.resize(c_.k);
    if (ok6.size() > c_.k) ok6.resize(c_.k);
    if (sus.size() > kMaxSuspects) sus.resize(kMaxSuspects);
    suspects_ = sus.size();
    ok.insert(ok.end(), ok6.begin(), ok6.end());
    ok.insert(ok.end(), sus.begin(), sus.end());
    for (std::size_t i = 0; i < ok.size(); ++i) {
        Node& n = *ok[i];
        announced_to_.push_back(n.ep);
        n.tid = new_tid();
        ++announces_;
        std::string m = "d1:ad2:id20:" + id_str(c_.self) + "12:implied_porti" + (c_.implied_port ? "1" : "0") + "e9:info_hash20:" + id_str(c_.target) +
                        "4:porti" + std::to_string(c_.port) + "e5:token";
        put_str(m, n.token);
        m += "e1:q13:announce_peer2:roi1e1:t2:" + tid_str(n.tid) + "1:y1:qe";
        send_(n.ep, m);
    }
    if (log) log("announced at " + std::to_string(announces_) + " of the closest nodes");
}

void Lookup::seed(const std::vector<Addr>& eps) {
    started_ = true;
    done_ = true;
    peers_.clear();
    for (const Addr& e : eps)
        if (e.port && !peers_.count(e)) { peers_.emplace(e, std::make_pair(1u, peers_.size())); vouched_[e] = true; }
}

bool Lookup::receive(const Addr& from, const std::string& data, std::uint64_t) {
    if (!started_) return false;
    Value v;
    if (!decode(data, &v) || v.kind != Value::kDict) return false;
    const Value* t = v.get("t");
    const Value* y = v.get("y");
    if (!t || t->kind != Value::kStr || t->s.size() != 2 || !y || y->kind != Value::kStr) return false;
    if (y->s != "r" && y->s != "e") return false;   // (a node's query, "y":"q": read-only, never answered)
    const std::uint16_t tid = static_cast<std::uint16_t>(static_cast<unsigned char>(t->s[0]) << 8 | static_cast<unsigned char>(t->s[1]));
    Node* n = nullptr;
    for (Node& x : nodes_) if (x.ep == from && x.tid == tid) n = &x;
    if (!n) return false;
    if (n->st != Node::kSent) return true;   // (an announce's reply, or a late one)
    if (y->s != "r") { n->st = Node::kFailed; return true; }
    const Value* r = v.get("r");
    const Value* id = r ? r->get("id") : nullptr;
    if (!r || !id || id->kind != Value::kStr || id->s.size() != 20) { n->st = Node::kFailed; return true; }
    n->st = Node::kAnswered;
    ++replies_;
    if (const Value* ipv = v.get("ip"); ipv && ipv->kind == Value::kStr) {   // (how this node saw us: seen_as)
        Addr me;
        if (parse_compact_peer(ipv->s, &me) && seen_votes_.size() < 64) ++seen_votes_[with_port(me, 0)];
    }
    if (replies_ % 8 == 0) {   // (the walk's progress, for the log: the best prefix reached so far)
        unsigned best = 0;
        for (const Node& x : nodes_)
            if (x.st == Node::kAnswered && x.id_known && !suspect(x.id)) best = std::max(best, prefix_bits(x.id, c_.target));   // (plausible)
        best_by_round_.push_back(best);
    }
    std::memcpy(n->id.data(), id->s.data(), 20);
    const bool from_suspect = suspect(n->id);   // (n may move as nodes_ grows below)
    n->id_known = true;
    if (const Value* tok = r->get("token"); tok && tok->kind == Value::kStr && tok->s.size() <= 64) n->token = tok->s;
    const Addr me = n->ep;   // (n may move as nodes_ grows)
    for (const bool six : {false, true}) {   // (f2: nodes6, BEP 32, only when this copy has IPv6)
        if (six && !c_.v6) break;
        const std::size_t entry = six ? kNodeEntry6 : kNodeEntry4;
        const Value* ns = r->get(six ? "nodes6" : "nodes");
        if (!ns || ns->kind != Value::kStr || ns->s.size() % entry != 0) continue;
        for (std::size_t at = 0; at + entry <= ns->s.size(); at += entry) {
            Addr e;
            if (!parse_compact_node(ns->s, at, six, nullptr, &e) || !usable(e) || e == me) continue;
            add_node(e, ns->s.data() + at);
        }
    }
    if (const Value* vs = r->get("values"); vs && vs->kind == Value::kList) {
        std::size_t taken = 0, given = 0;
        for (const Value& x : vs->list) given += x.kind == Value::kStr && (x.s.size() == 6 || x.s.size() == 18);   // (either family: f2)
        // (a node believed alone: not a suspect, and no more values than the key can honestly hold)
        const bool vouches = !from_suspect && given <= c_.vouch_values;
        for (const Value& x : vs->list) {
            if (x.kind != Value::kStr || (x.s.size() != 6 && (x.s.size() != 18 || !c_.v6)) || ++taken > 100) continue;
            Addr e;   // (f2: an 18-byte one, BEP 32, only when this copy has IPv6)
            if (!parse_compact_peer(x.s, &e) || !usable(e)) continue;
            auto it = peers_.find(e);
            if (it == peers_.end()) {
                if (peers_.size() >= c_.max_peers) continue;
                it = peers_.emplace(e, std::make_pair(0u, peers_.size())).first;
            }
            auto& from_list = peer_from_[e];
            if (std::find(from_list.begin(), from_list.end(), from) != from_list.end()) continue;
            from_list.push_back(from);
            ++it->second.first;
            if (vouches) vouched_[e] = true;
        }
    }
    return true;
}

void Lookup::add_node(const Addr& e, const char* id20) {
    for (const Node& x : nodes_) if (x.ep == e) return;
    Node nn;
    nn.ep = e;
    std::memcpy(nn.id.data(), id20, 20);
    nn.id_known = true;
    // (the review of f2: each family its own share of max_nodes -- half each with IPv6, all without -- so a burst of
    // close nodes of one family cannot push every node of the other out)
    const int f = fam(e);
    const std::size_t share = c_.v6 ? c_.max_nodes / 2 : c_.max_nodes;
    std::size_t mine = 0;
    for (const Node& x : nodes_) mine += fam(x.ep) == f;
    if (mine >= share || nodes_.size() >= c_.max_nodes) {   // full: the farthest node of its family not asked yet makes
        Node* far = nullptr;                                 // room for a closer one (a full list that took no more nodes
        for (Node& x : nodes_)                               // kept the walk from ever getting closer)
            if (fam(x.ep) == f && x.st == Node::kNew && x.id_known && (!far || closer(*far, x))) far = &x;
        if (!far || !closer(nn, *far)) return;
        *far = nn;
        return;
    }
    nodes_.push_back(nn);
}

unsigned Lookup::prefix_bits(const Id& a, const Id& b) {
    for (unsigned i = 0; i < 20; ++i) {
        const std::uint8_t x = a[i] ^ b[i];
        if (!x) continue;
        unsigned n = i * 8;
        for (int bit = 7; bit >= 0 && !(x >> bit & 1); --bit) ++n;
        return n;
    }
    return 160;
}

std::vector<Id> Lookup::closest_answered(std::size_t k) const {
    std::vector<const Node*> v;
    for (const Node& n : nodes_) if (n.st == Node::kAnswered && n.id_known && !suspect(n.id)) v.push_back(&n);
    std::sort(v.begin(), v.end(), [this](const Node* a, const Node* b) { return closer(*a, *b); });
    std::vector<Id> out;
    for (std::size_t i = 0; i < v.size() && i < k; ++i) out.push_back(v[i]->id);
    return out;
}

std::vector<Addr> Lookup::closest_answered_endpoints(std::size_t k) const {
    std::vector<Addr> out;
    for (int f = 0; f < 2; ++f) {   // (f2: each family's own k)
        std::vector<const Node*> v;
        for (const Node& n : nodes_) if (fam(n.ep) == f && n.st == Node::kAnswered && n.id_known && !suspect(n.id)) v.push_back(&n);
        std::sort(v.begin(), v.end(), [this](const Node* a, const Node* b) { return closer(*a, *b); });
        for (std::size_t i = 0; i < v.size() && i < k; ++i) out.push_back(v[i]->ep);
    }
    return out;
}

std::string Lookup::summary() const {
    std::string s = "best prefix bits every 8 replies:";
    for (unsigned b : best_by_round_) s += " " + std::to_string(b);
    s += "; the final 8 (plausible):";
    for (const Id& id : closest_answered(c_.k)) s += " " + std::to_string(prefix_bits(id, c_.target));
    std::size_t sus = 0;
    for (const Node& n : nodes_) sus += n.st == Node::kAnswered && n.id_known && suspect(n.id);
    s += "; suspects answered " + std::to_string(sus) + (c_.announce ? ", announced to " + std::to_string(suspects_) : std::string());
    return s;
}

std::vector<std::pair<Addr, unsigned>> Lookup::ranked_peers() const {
    std::vector<std::tuple<unsigned, std::size_t, Addr>> v;
    for (const auto& [e, cn] : peers_)
        if (cn.first >= 2 || vouched_.count(e)) v.emplace_back(cn.first, cn.second, e);
    const Addr own = with_port(c_.own, 0), own6 = with_port(c_.own6, 0);
    const auto mine = [&](const Addr& e) { return (!own.unspecified() && e.same_host(own)) || (!own6.unspecified() && e.same_host(own6)); };
    std::sort(v.begin(), v.end(), [&mine](const auto& a, const auto& b) {
        const bool ao = mine(std::get<2>(a)), bo = mine(std::get<2>(b));
        if (ao != bo) return bo;   // (this network's own outside address: last)
        if (std::get<0>(a) != std::get<0>(b)) return std::get<0>(a) > std::get<0>(b);
        const bool a6 = !std::get<2>(a).is_v4(), b6 = !std::get<2>(b).is_v4();   // (f2: a tie, IPv6 first)
        if (a6 != b6) return a6;
        return std::get<1>(a) < std::get<1>(b);
    });
    std::vector<std::pair<Addr, unsigned>> out;
    for (const auto& [n, order, e] : v) out.emplace_back(e, n);
    return out;
}

Addr Lookup::seen_as() const {
    Addr best;
    unsigned n = 1;
    for (const auto& [a, k] : seen_votes_)
        if (k > n) { n = k; best = a; }
    return best;
}

std::size_t Lookup::untrusted_peers() const {
    std::size_t n = 0;
    for (const auto& [e, cn] : peers_) n += cn.first < 2 && !vouched_.count(e);
    return n;
}

// ---- the joiner's probes
void HostFinder::start(const std::array<std::uint8_t, 5>& code, std::uint64_t now) {
    *this = HostFinder{};
    code_ = code;
    st_ = kRunning;
    start_ = now;
}

void HostFinder::tick(const Lookup& lookup, std::uint64_t now, const Probe& probe) {
    if (st_ != kRunning) return;
    now_ = now;
    if (!found_.empty() && !found_at_) found_at_ = std::max<std::uint64_t>(now, 1);
    if (!found_.empty() && (now - found_at_ >= kSettleMs || now - start_ >= kFindMs)) { st_ = found_.size() > 1 ? kAmbiguous : kFound; return; }
    if (now - start_ >= kFindMs) { st_ = kNotFound; return; }
    // (the first probe once the lookup is over or 3 s in: the endpoints ranked by then)
    const bool ready = lookup.done() || now - start_ >= 3000;
    Addr cand{};
    bool next = false;   // (a new endpoint: `cand`)
    std::size_t retry = probed_.size();
    // the host's probe back first (beyond kMaxProbes), then the lookup's endpoints (kMaxProbes of them at most)
    std::size_t from_lookup = 0;
    for (const Addr& e : probed_) from_lookup += std::find(suggested_.begin(), suggested_.end(), e) == suggested_.end();
    for (const Addr& e : suggested_)
        if (std::find(probed_.begin(), probed_.end(), e) == probed_.end()) { cand = e; next = true; break; }
    const bool sug = next;
    if (!next && from_lookup < kMaxProbes)
        for (const auto& [e, n] : lookup.ranked_peers())
            if (std::find(probed_.begin(), probed_.end(), e) == probed_.end()) { cand = e; next = true; break; }
    if (!next)   // (none new: one probed already, again, when its turn comes)
        for (std::size_t k = 0; k < probed_.size(); ++k)
            if (tries_[k].first < kTries && now - tries_[k].second >= kRetryMs) { retry = k; break; }
    const bool can = probed_.empty() || now - last_probe_ >= 1000 / kProbesPerS;
    if ((ready || sug) && can && next) {
        probed_.push_back(cand);
        tries_.emplace_back(1, now);
        last_probe_ = now;
        probe(probed_.back());
        return;
    }
    if (ready && can && retry < probed_.size()) {
        ++tries_[retry].first;
        tries_[retry].second = now;
        last_probe_ = now;
        probe(probed_[retry]);
        return;
    }
    bool spent = true;
    for (const auto& t : tries_) spent = spent && t.first >= kTries;
    if (lookup.done() && !next && spent && (probed_.empty() || now - last_probe_ >= kProbeWaitMs) && now - start_ >= kLanWaitMs)
        st_ = found_.empty() ? kNotFound : found_.size() > 1 ? kAmbiguous : kFound;
}

bool HostFinder::suggest(const Addr& e) {
    if (st_ != kRunning || suggested_.size() >= kMaxSuggested || !usable(e)) return false;
    if (std::find(probed_.begin(), probed_.end(), e) != probed_.end() || std::find(suggested_.begin(), suggested_.end(), e) != suggested_.end())
        return false;
    bool same_ip = false;
    for (const Addr& p : probed_) same_ip = same_ip || p.same_host(e);
    if (!same_ip) return false;
    suggested_.push_back(e);
    return true;
}

bool HostFinder::take(const Addr& from, const std::array<std::uint8_t, 8>& fp) {
    const auto k = static_cast<std::size_t>(std::find(probed_.begin(), probed_.end(), from) - probed_.begin());
    if (k < tries_.size()) tries_[k].first = kTries;   // (answered: not probed again)
    if (std::find(found_.begin(), found_.end(), fp) != found_.end()) return true;
    if (found_.size() >= kMaxFound) return true;
    if (found_.empty()) { host_ = from; host_fp_ = fp; found_at_ = now_ ? now_ : 1; }
    found_.push_back(fp);
    return true;
}

bool HostFinder::verified(const Addr& from, const std::array<std::uint8_t, 8>& fp, const std::array<std::uint8_t, 5>& its_code) {
    if (st_ != kRunning || std::find(probed_.begin(), probed_.end(), from) == probed_.end()) return false;
    if (its_code != code_) {   // (another host: refused, and not probed again)
        ++refused_;
        const auto k = static_cast<std::size_t>(std::find(probed_.begin(), probed_.end(), from) - probed_.begin());
        if (k < tries_.size()) tries_[k].first = kTries;
        return false;
    }
    return take(from, fp);
}

bool HostFinder::verified_lan(const Addr& from, const std::array<std::uint8_t, 8>& fp, const std::array<std::uint8_t, 5>& its_code) {
    if (st_ != kRunning || its_code != code_) return false;
    return take(from, fp);
}

}  // namespace b3native::online::dht
