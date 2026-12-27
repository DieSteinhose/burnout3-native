// dht.h -- the short code's host, through the public BitTorrent DHT (2026-12-11 / 12; docs/online-native.md):
// a minimal, read-only BEP 5 client of our own (no library). Only while the player is in the ONLINE section.
//
//   - The key: infohash = the first 20 bytes of SHA-256("b3online/<kOnlineDhtVersion>/" + the short code's 40 bits): a
//     constant string, the online version and the code (online_code.h ShortCode).
//   - A hosting copy announces its game there (announce_peer, implied_port 1: the DHT nodes take the port the link's
//     socket shows them through the router, the one hole punching uses). Nothing else is published: BEP 5 holds IP:port.
//   - A joiner looks it up (get_peers) and gets endpoints: untrusted. Only public unicast IPv4 endpoints are kept (no
//     private, loopback, link-local, CGNAT, multicast, broadcast or reserved address, no port 0), ranked by how many
//     DHT nodes gave each (a host announces to the 8 closest; a poisoning node gives its junk alone), and probed with the
//     link's signed 'W' only (HostFinder), 2 a second, 8 at most: the host is the one whose key's fingerprint starts with
//     the code's 40 bits. All within kFindMs: then "not found".
//   - Read-only (BEP 43 "ro": 1): no node adds this copy to its table, so it is asked nothing; incoming queries ignored.
// No sockets here: the caller sends (the link's socket) and feeds the replies in (receive), so the tests run it against a
// fake DHT (tests/test_dht.cpp).
#ifndef B3NATIVE_DHT_H
#define B3NATIVE_DHT_H
#include "net_addr.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace b3native::online::dht {

constexpr unsigned kOnlineDhtVersion = 2;   // (a new value when the link's handshake changes incompatibly; 2: netstack's AEAD)
using Id = std::array<std::uint8_t, 20>;
// (IPv6 step f1: an endpoint is an Addr, either family)

// a public unicast IPv4 address (the only ones taken from the DHT, and the only DHT nodes asked)
bool public_unicast(std::uint32_t ip);
// checks only (B3NATIVE_ONLINE_DHT_PRIVATE, --strict): a local stand-in DHT on one machine: private and loopback
// endpoints taken as public ones (never in a player's run)
void allow_private_for_checks(bool on);
// a public unicast endpoint (IPv4 as above; IPv6 a global one: no Teredo, 6to4, ULA, link-local or documentation
// address -- checks: loopback and ULA too) with a port
bool usable(const Addr& e);

// IPv6 step (f), BEP 32: a compact peer (6 bytes IPv4, 18 bytes IPv6: the address and the port, big end first) and a
// compact node entry (26 / 38 bytes: the 20-byte id, then the peer form); false for another size or an unusable one
std::string compact_peer(const Addr& a);
bool parse_compact_peer(const std::string& s, Addr* out);
bool parse_compact_node(const std::string& s, std::size_t at, bool v6, Id* id, Addr* ep);
constexpr std::size_t kNodeEntry4 = 26, kNodeEntry6 = 38;

// a short code's game: SHA-256("b3online/<v>/code-dht/" + the code's secret) -- the secret (online_code.h code_secret_of:
// Argon2id of the code), never the code's 40 bits, so the key seen on the DHT gives the code away only at Argon2id's
// cost a try
Id infohash_for(const std::array<std::uint8_t, 32>& code_secret);
// rendezvous (2026-12-12): where a joiner of that code announces its own link endpoint, for the code's host to probe it back
// (so both sides send first: a router that drops a stranger's first packet lets the other's in): SHA-256("b3online/<v>/
// code-join/" + the code's secret)
Id rendezvous_hash(const std::array<std::uint8_t, 32>& code_secret);
// a player's presence while in ONLINE (2026-12-12): SHA-256("b3online/<v>/presence-id/" + its presence id). Not
// from the short code (a leaked code finds its player only while it hosts, and a new code ends even that).
// item 8a: a player's presence is under its presence id (player_key.h PlayerKey::presence), which only its friends have
// -- no longer under its public key, which anyone who has seen it could look up
Id presence_hash_for(const std::array<std::uint8_t, 16>& presence_id);

// netstack (2026-12-13): the bootstrap's routers (each resolved; port 6881 unless given), and a cache of DHT nodes that
// answered, kept between runs in the user data folder (kNodeCacheFile, one "a.b.c.d:port" or "[v6]:port" a line, newest first), tried
// before the routers: a walk no longer depends on the routers alone (some networks block them; one may go down), and the
// first lookup of a visit starts from nodes that answered last time. Only public unicast endpoints are read or kept
struct Router { const char* host; std::uint16_t port; };
inline const std::vector<Router>& bootstrap_routers() {
    static const std::vector<Router> r = {{"router.bittorrent.com", 6881}, {"dht.transmissionbt.com", 6881}, {"router.utorrent.com", 6881},
                                          {"dht.libtorrent.org", 25401}};
    return r;
}
constexpr const char* kNodeCacheFile = "dht_nodes.txt";
constexpr std::size_t kNodeCacheMax = 64;
std::vector<Addr> parse_node_cache(const std::string& text);   // usable endpoints, in order, duplicates and junk skipped, kNodeCacheMax at most
std::string node_cache_text(const std::vector<Addr>& nodes);   // kNodeCacheMax at most
// `fresh` (this run's answering nodes, best first) ahead of `old`, each endpoint once, usable ones only, kNodeCacheMax at most
std::vector<Addr> merge_nodes(const std::vector<Addr>& fresh, const std::vector<Addr>& old);

// bencode (BEP 3), with limits: a value of at most kMaxItems items, kMaxDepth deep
// A dict's entry is its own struct, not std::pair<std::string, Value>: a pair of the type being defined is refused by
// clang with libstdc++ 15 (std::pair's traits want the type complete); a vector of a declared struct is allowed.
struct Entry;
struct Value {
    enum Kind { kInt, kStr, kList, kDict } kind = kStr;
    std::int64_t i = 0;
    std::string s;
    std::vector<Value> list;
    std::vector<Entry> dict;   // (in the order read; encode sorts)
    const Value* get(const std::string& key) const;
};
struct Entry {
    std::string key;
    Value value;
    Entry() = default;
    Entry(std::string k, Value v) : key(std::move(k)), value(std::move(v)) {}
};
constexpr std::size_t kMaxItems = 600, kMaxDepth = 8, kMaxMessage = 2048;
bool decode(const std::string& data, Value* out);
std::string encode(const Value& v);

// One lookup of an infohash (get_peers walking toward it), and the announce after it when asked.
class Lookup {
public:
    static constexpr std::size_t kPublicVouch = 200;
    struct Config {
        Id target{};
        Id self{};                         // this copy's node id (random per ONLINE visit)
        std::vector<Addr> bootstrap;   // the routers (resolved)
        bool announce = false;
        std::uint16_t port = 0;            // (announce: ignored by the nodes with implied_port)
        bool implied_port = true;
        // (the real DHT: millions of nodes, many silent: 8 in flight with a 1 s timeout reach the closest in a few
        // seconds; one real walk at 3 in flight and 1.5 s had not converged in 8 s)
        std::size_t alpha = 8, k = 8, max_queries = 150, max_nodes = 400, max_peers = 200;
        std::uint64_t deadline_ms = 8000, query_timeout_ms = 1000;
        unsigned queries_per_s = 40;
        // (ranked_peers: a lone node is believed only with this many values or fewer; the public games' key holds many:
        // its walk believes a lone node that is not a suspect, kPublicVouch)
        std::size_t vouch_values = 8;
        // (the test 6: two copies behind one router that does not loop back -- each found the other at the
        // router's own outside address, unreachable from inside) this network's outside address (port 0) when known
        // (seen_as of an earlier walk): its endpoints are ranked last -- tried only after the others (a router that
        // loops back still reaches them; the LAN search is the way in). One per family: an IPv4 and an IPv6
        Addr own, own6;
        // IPv6 step f2 (BEP 32): this copy has an IPv6 socket -- its queries ask for both families (want n4 n6), the
        // replies' nodes6 and 18-byte values are taken, and the walk covers both: one keyspace, but each family's k
        // closest must answer before it ends, the families take turns for the queries in flight, and the announce goes
        // to the k closest of each. Without it: IPv4 only, byte for byte as before
        bool v6 = false;
    };
    using Send = std::function<void(const Addr& to, const std::string& data)>;
    void start(const Config& c, std::uint64_t now, Send send);
    // a datagram that may be a reply to this lookup (true: it was)
    bool receive(const Addr& from, const std::string& data, std::uint64_t now);
    void tick(std::uint64_t now);
    bool running() const { return started_ && !done_; }
    // no walk: these endpoints as if a walk had given them (a long code's addresses), and done
    void seed(const std::vector<Addr>& eps);
    bool done() const { return done_; }
    // the endpoints found (usable only), each with the number of DHT nodes that gave it, most first (ties: an IPv6 one first -- no NAT in its way -- then the first found).
    // Only trusted ones (the test 6: a host probed back 16 strangers its rendezvous key gave -- nodes that hand
    // out made-up values for any key): given by two nodes or more, or by one that is not a suspect and gave at most
    // Config::vouch_values values in its reply (a code's key holds one host, a rendezvous key a few joiners)
    std::vector<std::pair<Addr, unsigned>> ranked_peers() const;
    std::size_t untrusted_peers() const;   // (the log: the endpoints left out)
    // this copy's outside address as the nodes saw it (KRPC's "ip", BEP 42: most nodes say it), port 0: the one at least
    // two nodes agreed on, the most said; unspecified when none did
    Addr seen_as() const;
    std::size_t queries_sent() const { return queries_; }
    std::size_t announces_sent() const { return announces_; }
    std::size_t replies() const { return replies_; }
    // the ids of the k closest nodes that answered (closest first); the common-prefix bits with the target of the best one
    std::vector<Id> closest_answered(std::size_t k) const;   // (plausible ones only)
    // the k closest that answered of each family, IPv4's first (closest first in each): a later walk's bootstrap
    std::vector<Addr> closest_answered_endpoints(std::size_t k) const;
    std::vector<Addr> announced_to() const { return announced_to_; }
    static unsigned prefix_bits(const Id& a, const Id& b);
    // (2026-12-12) a node whose id shares more than kSuspectBits with the target: made up next to it (a live
    // DHT of millions puts the closest real nodes about 24 bits in). Asked (it may hold values), never one of the k that
    // end a walk; an announce goes to the k closest plausible nodes and at most kMaxSuspects suspects
    static constexpr unsigned kSuspectBits = 40;
    static constexpr std::size_t kMaxSuspects = 4;
    bool suspect(const Id& id) const { return prefix_bits(id, c_.target) > kSuspectBits; }
    // the walk as it went, for the log: the best prefix bits reached each 8 replies, the prefix bits of the final k
    std::string summary() const;
    std::function<void(const std::string&)> log;
private:
    struct Node {
        Addr ep;
        Id id{};
        bool id_known = false;
        enum State { kNew, kSent, kAnswered, kFailed } st = kNew;
        std::uint64_t sent_at = 0;
        std::string token;
        std::uint16_t tid = 0;
    };
    Node* pick(int family);              // (0 IPv4, 1 IPv6)
    bool family_converged(int family);
    void add_node(const Addr& ep, const char* id20);
    std::uint16_t new_tid();
    void finish(std::uint64_t now);
    bool closer(const Node& a, const Node& b) const;
    Config c_;
    Send send_;
    bool started_ = false, done_ = false;
    std::uint64_t start_ = 0, sec_start_ = 0;
    unsigned sec_n_ = 0;
    std::uint16_t next_tid_ = 1;
    int turn_ = 0;   // (f2: the family whose turn it is to send a query)
    std::vector<Node> nodes_;
    std::map<Addr, std::pair<unsigned, std::size_t>> peers_;   // endpoint -> (nodes that gave it, order found)
    std::map<Addr, std::vector<Addr>> peer_from_;           // (each node counted once per endpoint)
    std::map<Addr, bool> vouched_;                          // (given by a node believed alone: ranked_peers)
    std::map<Addr, unsigned> seen_votes_;                   // (seen_as: each answering node's "ip")
    std::size_t queries_ = 0, announces_ = 0, replies_ = 0;
    std::vector<unsigned> best_by_round_;
    std::vector<Addr> announced_to_;
    std::size_t suspects_ = 0;
};

// The joiner's side: the lookup's endpoints probed (the caller's `probe`: the link's 'W' to that endpoint, nothing
// else), most-reported first, kProbesPerS a second, kMaxProbes at most; `verified` feeds the signed answers in (the
// caller checked the signature: the fingerprint of the key that signed). Found: the first whose fingerprint starts with
// the code; not found: kFindMs passed, or the lookup over and every probe unanswered for kProbeWaitMs.
// rendezvous (2026-12-12): each endpoint is probed again (kTries in all, kRetryMs apart, new ones first): a host behind a
// router that drops a first packet from a stranger answers once it has probed this joiner back (rendezvous_hash), which
// takes it up to a few seconds. Each endpoint is probed again until kFindMs (kTries: as many retries as fit), so the
// search outlasts the host's slowest walk cycle -- its next walk, the walk itself, its probe back and one retry here
// (2026-12-16: it stopped after 4 tries, ~7.5 s, while a host up for a minute walked every 15 s: half the joins behind a
// cone router missed it; static_assert below)
class HostFinder {
public:
    static constexpr std::uint64_t kFindMs = 25000, kProbeWaitMs = 1500, kRetryMs = 2000;
    // (test 6: never "not found" before the LAN's asks -- at 0 and 2 s, online JOIN WITH CODE -- have had their answers)
    static constexpr std::uint64_t kLanWaitMs = 3000;
    static constexpr unsigned kProbesPerS = 2, kMaxProbes = 8, kTries = static_cast<unsigned>(kFindMs / kRetryMs);
    // item 5 (2026-12-22): every host that answers the code is listed -- once one has, the finder goes on
    // kSettleMs for others before it says found (one host) or kAmbiguous (more: the player is told, nothing joined)
    static constexpr std::uint64_t kSettleMs = 1500;
    static constexpr std::size_t kMaxFound = 4;
    using Probe = std::function<void(const Addr& to)>;
    void start(const std::array<std::uint8_t, 5>& code, std::uint64_t now);
    void tick(const Lookup& lookup, std::uint64_t now, const Probe& probe);
    // a probed endpoint's signed answer: its key's fingerprint and the short code its key and salt give
    // (true: this answer gives the code -- a host of it, kept)
    bool verified(const Addr& from, const std::array<std::uint8_t, 8>& fingerprint, const std::array<std::uint8_t, 5>& its_code);
    // the host's probe back came from `e` (a router that maps each destination apart shows another port than the DHT's):
    // probed next, when its address is one already probed (kMaxSuggested at most; the signed answer decides as for any)
    static constexpr unsigned kMaxSuggested = 2;
    bool suggest(const Addr& e);
    // test 6 (two copies behind one router that does not loop back: the DHT's endpoint, the router's outside address, never
    // answered): an answer to the LAN's 'W' (online JOIN WITH CODE asks the LAN beside the lookup) -- the host when its
    // key and salt make this code, whether or not the lookup gave it; another code's answer is no one's business here
    bool verified_lan(const Addr& from, const std::array<std::uint8_t, 8>& fingerprint, const std::array<std::uint8_t, 5>& its_code);
    enum State { kIdle, kRunning, kFound, kNotFound, kAmbiguous };
    std::size_t hosts_found() const { return found_.size(); }   // (distinct keys that gave the code so far)
    State state() const { return st_; }
    Addr host() const { return host_; }
    std::array<std::uint8_t, 8> host_fingerprint() const { return host_fp_; }
    std::size_t probes_sent() const { return probed_.size(); }   // (endpoints probed: each up to kTries times)
    std::size_t refused() const { return refused_; }
private:
    std::array<std::uint8_t, 5> code_{};
    State st_ = kIdle;
    std::uint64_t start_ = 0, last_probe_ = 0;
    std::vector<Addr> probed_;
    std::vector<std::pair<unsigned, std::uint64_t>> tries_;   // (per probed_: the sends, the last one's time)
    std::vector<Addr> suggested_;
    Addr host_;
    std::array<std::uint8_t, 8> host_fp_{};
    std::size_t refused_ = 0;
    std::vector<std::array<std::uint8_t, 8>> found_;   // (the keys that gave the code; host_ / host_fp_ the first's)
    std::uint64_t found_at_ = 0, now_ = 0;
    bool take(const Addr& from, const std::array<std::uint8_t, 8>& fp);
};

// the host's rendezvous walks (platform_dirtysock rendezvous_tick): kRvWalkFirstMs apart for its first kRvFirstForMs of
// hosting, then kRvWalkMs (not 15 s: see HostFinder); a walk takes kRvWalkMaxMs at most, its probe back kRvProbeBackMs,
// and a joiner's rendezvous announce -- a walk of its own, announcing when it ends -- is out within kRvAnnounceMs of its
// search's start (its deadline: platform_dirtysock)
inline constexpr std::uint64_t kRvWalkFirstMs = 5000, kRvWalkMs = 8000, kRvFirstForMs = 60000, kRvWalkMaxMs = 4000, kRvProbeBackMs = 500,
                               kRvAnnounceMs = 8000;
static_assert(HostFinder::kFindMs >= kRvAnnounceMs + kRvWalkMs + kRvWalkMaxMs + kRvProbeBackMs + HostFinder::kRetryMs,
              "a joiner's search must outlast the host's slowest rendezvous cycle");

}  // namespace b3native::online::dht

#endif
