// The overlay link between two copies of the game (online phase 2, docs/online-native.md section 3.1): UDP datagrams over
// IPv4 between native_play processes. Two kinds of traffic share it, each on its own socket:
//  - the lobby link: a joiner's lobby sessions carried to the host's embedded lobby (kinds 'C' connect, 'F' frame, 'D' close),
//  - the game's own datagrams (CGtPS2LibNet's port 3658): virtual addresses 192.168.0.(10 + index), one real UDP port per
//    player (base + 1 + index), so two copies on one machine do not both need port 3658.
// POSIX sockets / Winsock, non-blocking; nothing here knows the game.
#ifndef B3NATIVE_ONLINE_LINK_H
#define B3NATIVE_ONLINE_LINK_H

#include "net_addr.h"

#include <cstdint>
#include <initializer_list>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace b3native::online {

// One non-blocking UDP socket on the IPv4 loopback / any interface.
class UdpSock {
public:
    UdpSock() = default;
    UdpSock(const UdpSock&) = delete;
    UdpSock& operator=(const UdpSock&) = delete;
    ~UdpSock();
    bool open(std::uint16_t port, bool loopback_only = true);   // port 0: any
    bool open_at(std::uint16_t port, std::uint32_t ip_host_order);   // M5 prep: bound to that address (bind_ip())
    bool is_open() const { return fd_ >= 0; }
    void close();   // (M8: a game socket bound again on its given index's port)
    bool set_broadcast();   // (public games' NEARBY: datagrams to a broadcast address allowed)
    std::uint16_t port() const { return port_; }
    bool send(std::uint32_t ip_host_order, std::uint16_t port, const std::string& data);
    // a waiting datagram: true and its source and bytes, false when there is none
    bool recv(std::uint32_t* ip_host_order, std::uint16_t* port, std::string* data);
    // netthread: up to ms milliseconds for a datagram to read (true: one waits)
    bool wait(int ms) const;
    // IPv6 step (b): an IPv6-only socket (IPV6_V6ONLY on: the IPv4 one beside it keeps IPv4), bound to `bind` (:: any)
    bool open6(std::uint16_t port, const Addr& bind);
    bool is_v6() const { return v6_; }
    // either family by the socket's: an IPv4 address to an IPv4 socket, an IPv6 one to an IPv6 socket (else false, not
    // said: the other socket's)
    bool send(const Addr& to, const std::string& data);
    bool recv(Addr* from, std::string* data);
private:
    friend class LinkSocks;
    long long fd_ = -1;
    std::uint16_t port_ = 0;
    bool send_failing_ = false;   // (netstep7: a failed send said once, and when sends work again)
    bool v6_ = false;
    bool send_raw(const void* sa, int sa_len, const std::string& data);
};

// IPv6 step (b): the link's two sockets on one port number -- the IPv4 one as before (bound as UdpSock::open_at: the
// network's own address when the bind is managed, netstep7) and an IPv6 one beside it, only when wanted and it binds
// (else the link is IPv4 only, as before). Datagrams go out on their address's family; both are read, in turn
class LinkSocks {
public:
    bool open(std::uint16_t port, std::uint32_t bind_v4, bool want_v6, const Addr& bind_v6 = Addr());
    void close() { v4_.close(); v6_.close(); }
    bool is_open() const { return v4_.is_open(); }
    bool has_v6() const { return v6_.is_open(); }
    // finding 10, the review's check: the IPv6 address its socket is bound to, with the port (unspecified: none, or bound to ::)
    // -- the one to offer, not a fresh local_v6(): the system's temporary address changes, the socket's does not
    Addr v6_addr() const { return v6_.is_open() ? bound6_ : Addr(); }
    // (the temporary address rotated: the IPv6 socket closed and opened again on the same port, bound to `bind`; false:
    // none opened -- IPv4 only)
    bool rebind_v6(const Addr& bind);
    std::uint16_t port() const { return v4_.port(); }
    bool send(const Addr& to, const std::string& data) { return to.is_v4() ? v4_.send(to, data) : v6_.is_open() && v6_.send(to, data); }
    bool recv(Addr* from, std::string* data);
    bool wait(int ms) const;   // a datagram on either within ms
    UdpSock& v4() { return v4_; }
    UdpSock& v6() { return v6_; }
private:
    UdpSock v4_, v6_;
    Addr bound6_;
    bool v6_first_ = false;   // (whose turn first: neither starves)
};

// netstep7: the bind address kept to the network's (online_network_check): `cur` the address bound now (null or "": none
// yet), `lan` the computer's address now (0: no network). 0: nothing to do; 1: the first (*next it); 2: changed (*next)
int bind_change(const char* cur, std::uint32_t lan, std::string* next);

// "a.b.c.d[:port]" -> address (host order) and port
bool parse_endpoint(const std::string& text, std::uint16_t default_port, std::uint32_t* ip, std::uint16_t* port);

// The run's role (environment: B3NATIVE_ONLINE_PORT, _JOIN, _INDEX; the command line sets them)
constexpr std::uint16_t kDefaultLobbyPort = 47100;
// M8: player indices 0 .. kMaxPlayerIndex (0: the hosting copy; a joiner's is given by the host in its answer). A game
// holds six players; a b3lobby server gives each copy its own index across its rooms. Virtual addresses
// 192.168.0.(10 + index), the game sockets' real ports lobby_port() + 1 + index (or as the host's table says).
constexpr unsigned kMaxPlayerIndex = 48;
std::uint16_t lobby_port();       // the host's lobby link port
bool joining();                   // B3NATIVE_ONLINE_JOIN is set: this copy's lobby is the host's
// the test 6: a send to an address on this computer's own network failed "No route to host" (macOS: the Local
// Network permission not given) -- said once in the log; the UI may say it too
bool lan_sends_blocked();
// the test 6 (the review's check): the index the host gave, forgotten when the copy leaves ONLINE and when a host's
// link opens -- a copy that joined, then hosts, is player 0
void reset_player_index();
void note_lan_unreachable(std::uint32_t ip_host_order, int err);   // (UdpSock's sends; tests)
Addr join_addr();                 // the join's host and its link port, either family (IPv6 step f2)
std::uint32_t join_ip();          // the host's address (host order; 0 for an IPv6 host) and port
std::uint16_t join_port();
unsigned player_index();          // 0 for the host; a joiner's: the host's answer's, before it B3NATIVE_ONLINE_INDEX (default 1)
void set_player_index(unsigned index);   // M8: the index the host gave (the answer); then the hook below
bool game_port_failed();               // a joiner's game socket bound nowhere (platform_netcfg sets it; platform's online_game_port_failed)
void set_game_port_failed(bool failed);
void set_index_hook(void (*hook)());     // M8: called when the index is given (platform_netcfg: the game socket bound again)
void index_hook_now();                   // (test 6's regression: a host's link open -- the game socket bound again on its port)
// online on demand (2026-12-11): turned on by the main menu's ONLINE (for the run); "in the ONLINE section" until the
// player is back on the main menu; leaving runs the leave hook (platform_netcfg: the game socket closed)
void set_online_on();
bool online_on();
void set_in_online_section(bool in);
bool in_online_section();
void set_leave_hook(void (*hook)());
// a log line with every IPv4 address in it shortened to its first two numbers ("a.b.x.x", a port kept): bug reports get
// shared; the counts carry the debugging (2026-12-12)
std::string shorten_ips(const std::string& line);
// online redesign: this player's invite code as now known (online_ui: its key, this network's address, the internet one
// once STUN found it; asking starts the check when none ran); "" when there is none. `internet`: it holds the internet one
void set_invite_code_source(std::string (*fn)(bool* internet));
std::string my_invite_code(bool* internet);
void run_leave_hook();
// netstep7: the game socket bound again at bind_ip() when the computer's network changed (platform_netcfg sets it)
void set_new_address_hook(void (*hook)());
void run_new_address_hook();
std::uint32_t virtual_address(unsigned index);          // 192.168.0.(10 + index), host order
int virtual_index(std::uint32_t addr);                  // its index, -1 when it is not one
std::uint16_t game_port(unsigned index);                // the real UDP port of player `index`'s game socket
// M5 prep: the address this copy's link and game sockets are bound to (B3NATIVE_ONLINE_BIND, a dotted IPv4 address; the
// loopback when unset), and where each player is: player 0 (the host) at the joined address on a joiner, a joiner where
// its hello came from on the host; any other player (not known yet) at this copy's own address (the loopback runs)
std::uint32_t bind_ip();
// this computer's address on its own network (the one its default route goes out of; 0 when it has none): asked of the
// system with a UDP socket aimed at a documentation address, which sends nothing
std::uint32_t lan_ip();
// test 6 (2026-12-16: a Windows PC with WSL / Hyper-V adapters sent 255.255.255.255 out of one adapter, not always the
// Wi-Fi): each IPv4 network this computer is on (up, not the loopback) as its directed broadcast address (192.168.1.255
// for 192.168.1.20/24), private ranges only -- NEARBY's beacon answers only those. Windows GetAdaptersAddresses, else
// getifaddrs; empty where neither answers
std::vector<std::uint32_t> lan_broadcasts();
struct LanNet { std::uint32_t ip = 0; unsigned prefix = 0; std::string name; };   // (an adapter's IPv4 address and its network)
std::vector<LanNet> lan_networks();   // (every one up, not the loopback, private or not: the log's)
// test 6: what the start-up log says of the LAN on Windows -- each connected network's profile (Public / Private /
// Domain), whether the firewall is on for it, and this program's own rules (inbound UDP: allowed, on which profiles).
// Read only (INetworkListManager, INetFwPolicy2): nothing changed. "" elsewhere or when the system does not answer
std::string lan_profile_text();
// test 6: after lan_profile_text has run (Windows): 1 when the firewall blocks this program on a connected network's profile
// (a block rule of its own: no rule yet is not known, not blocked), 0 not, -1 not known yet; *profile
// that profile ("Public" / "Private" / "Domain"). Elsewhere 0
int lan_firewall_blocked(std::string* profile);
// the rules read again off the game's thread (Windows; a join tried: its failure says what holds now); the last answer kept
// when the reading finds no network or fails. Elsewhere nothing
void lan_firewall_recheck();
std::uint32_t directed_broadcast(std::uint32_t ip_host_order, unsigned prefix_len);   // (pure: tests; prefix 0..32)
bool private_v4(std::uint32_t ip_host_order);   // 10/8, 172.16/12, 192.168/16 (pure)
// item 8c: whether this player's LAN address may go to the host at `host`: one on a private or loopback address, or at
// one of `own` (this network's own outside address as the host's table or the DHT shows it); no other host (pure)
bool share_lan_with(const Addr& host, std::initializer_list<Addr> own);
// IPv6 step (d): this computer's IPv6 address to offer players -- the source the system takes toward a public IPv6
// address (only the route is looked up, nothing is sent; RFC 6724 picks a temporary one where the system prefers
// them), if it is a public one (candidate_reach: not link-local, a tunnel, a home network's); unspecified: none.
// B3NATIVE_ONLINE_BIND6 (checks): "[::1]" the loopback, "off" none. Looked up again at most every 30 s
Addr local_v6();
// finding 10 (review: local_v6 took the system's choice -- on Linux often the stable address, MAC-derived on some -- and
// sent it to everyone): the computer's IPv6 addresses as the system lists them, with their temporary (RFC 4941) and
// deprecated flags -- Linux /proc/net/if_inet6, Windows GetAdaptersAddresses; empty where neither (macOS: the system's
// choice, which prefers a temporary address by default) -- and local_v6 picks from them with pick_v6_candidate
std::vector<LocalV6> local_v6_list();
std::vector<LocalV6> parse_if_inet6(const std::string& text);   // (pure: /proc/net/if_inet6's lines; tests)
// finding 10, the review's check (the pick ignored the route's interface: a VPN's or another network card's address could be
// offered): the route's own choice (`route`: the system's source toward a public address) first, then from `list` a
// temporary address in its /64 (pick_v6_candidate over those); the route's choice itself when the list has none there;
// none when the route's choice is not a public address. Pure (tests)
Addr pick_v6_for_route(const Addr& route, const std::vector<LocalV6>& list);
// IPv6 step f2 (a long-running host's DHT entry must not go stale): the address an IPv6 socket is bound to
// (`bound`, unspecified: none) checked against the system's list now and the address it would pick now (`pick`, as
// local_v6). kKeep: still listed and preferred (or deprecated with nothing newer: it still works); kMove (to `*to`): it
// went deprecated and a newer one is picked, it is no longer listed, or none was bound and one is offered now -- on a
// system that lists none (macOS) the pick changing; kGone: no longer listed and nothing to take its place. Pure (tests)
enum class V6Bound { kKeep, kMove, kGone };
V6Bound check_bound_v6(const Addr& bound, const std::vector<LocalV6>& list, const Addr& pick, Addr* to);
inline bool want_v6() { return !local_v6().unspecified(); }
Addr bind_v6();   // where the IPv6 sockets bind: :: (any), or the loopback in checks
void set_peer_ip(unsigned index, std::uint32_t ip_host_order);
std::uint32_t peer_ip(unsigned index);
// M8: a player's game socket port as the host's table says (0: forget it); unset: game_port(index)
void set_peer_port(unsigned index, std::uint16_t port);
std::uint16_t peer_port(unsigned index);

// A simulated bad network on the receiving side (online M4: the game's own datagrams; B3NATIVE_ONLINE_SIM, e.g.
// "loss=5,dup=1,delay=60,jitter=20,seed=7"): each datagram taken off the socket is dropped (loss %), doubled (dup %) and
// held for delay +- jitter milliseconds (uniform) before the game gets it, so it can arrive out of order. The draws come
// from its own generator (seed): one run's datagram fates repeat with the same arrivals. Nothing here knows the game.
class NetSim {
public:
    struct Config {
        unsigned loss_pct = 0, dup_pct = 0, delay_ms = 0, jitter_ms = 0;
        // stall (extrapcap, a live test's hotspot hiccup): from stall_after ms after the first datagram, every stall_every
        // ms, a window of stall ms in which everything that arrives is held to the window's end (then comes all at once)
        unsigned stall_ms = 0, stall_every_ms = 30000, stall_after_ms = 60000;
        std::uint64_t seed = 1;
        bool on() const { return loss_pct || dup_pct || delay_ms || jitter_ms || stall_ms; }
    };
    // "loss=5,dup=1,delay=60,jitter=20,seed=7" (any subset; percentages at most 100); false on anything else
    static bool parse(const std::string& text, Config* out);
    NetSim() = default;
    explicit NetSim(const Config& c) : cfg_(c), rng_(c.seed ? c.seed : 1) {}
    const Config& config() const { return cfg_; }
    // a datagram that arrived at now_ms (from the peer `from`): queued, doubled or dropped
    void arrive(int from, const std::string& d, std::uint64_t now_ms);
    // the next datagram due at now_ms (in due order, arrival order among equals): true and it, false when none is due
    bool take(std::uint64_t now_ms, int* from, std::string* d);
    std::size_t queued() const { return q_.size(); }
    struct Counts { std::uint64_t arrived = 0, dropped = 0, doubled = 0, delivered = 0, stalled = 0; };
    const Counts& counts() const { return n_; }
private:
    struct Item { std::uint64_t due, order; int from; std::string d; };
    std::uint64_t next();   // xorshift64*
    unsigned pct() { return static_cast<unsigned>(next() % 100); }
    Config cfg_;
    std::uint64_t rng_ = 1, order_ = 0, first_ms_ = 0;
    bool first_ = true;
    std::vector<Item> q_;
    Counts n_;
};

// The lobby link's reliable, ordered delivery (M5 prep; docs/online-plan.md 4.1): the lobby's frames are a TCP stream to
// the game, so each peer's link packets travel numbered, are acknowledged and resent until they are, and come out in
// order and once. Pure (no sockets, the caller's clock in ms), so it is unit-tested over a simulated bad network.
//
// channel (2026-12-14: modern recovery, as QUIC's / TCP's own):
//   wire  'R' seq(4) ack(4) sack(4) frag(1) segment   a packet;   'A' ack(4) sack(4)   an acknowledgement alone.
//         ack: the next sequence number the sender of it expects (all below arrived); sack: bit i set when ack + 1 + i
//         arrived too (selective acknowledgement: a lost packet's later ones are not resent).
//   frag  a payload over kSegment bytes travels as segments (frag 1: more follow; 0: its last), released whole and in
//         order: no datagram larger than the path's usual MTU (no IP fragmentation).
//   RTO   RFC 6298: SRTT and RTTVAR from packets sent once (Karn), RTO = SRTT + 4 RTTVAR within [kMinRto, kMaxRto]
//         (kFirstRto before the first sample), doubled for each resend of a packet; a time-out also doubles the RTO new
//         packets start with (5.5: kept until the next sample), so a round trip over kFirstRto still gets sampled.
//   loss  a packet is resent at once when kDupThresh later ones were acknowledged (fast retransmit), else at its RTO.
//   window a congestion window (AIMD: +1 packet per window acknowledged, halved on a loss, once per round trip; kMinCwnd
//         .. kWindow): packets beyond it wait in the channel, and at most kBurst new ones leave per tick (paced).
//   lost  the channel is lost when nothing valid arrived from the other end for kLostMs while a packet waits for its
//         acknowledgement (sent at least kMinTriesLost times): time, not a count of tries (15 s instead of the ~34 s
//         before; LinkEnd's keepalives every 2 s keep an idle channel asking); kMaxTries a backstop.
class ReliableChannel {
public:
    static constexpr std::uint32_t kWindow = 64;          // packets held ahead of the next expected one (and the window's cap)
    static constexpr std::size_t kSegment = 1150;         // a packet's most payload bytes
    static constexpr std::uint64_t kFirstRto = 250, kMinRto = 100, kMaxRto = 2000;   // ms
    static constexpr unsigned kDupThresh = 3, kMinCwnd = 4, kFirstCwnd = 16, kBurst = 8;
    static constexpr std::uint64_t kLostMs = 10000;   // (netthread: 10 s -- the link served on its own thread, a load or a
                                                      // hitch on the game thread no longer reads as silence; it was 15 s
                                                      // while the game thread served it)
    static constexpr unsigned kMinTriesLost = 4, kMaxTries = 30;
    // a payload to send: the packets to put on the wire now (none while the window is full: they leave from tick); each
    // is kept and resent until acknowledged
    std::vector<std::string> send(const std::string& payload, std::uint64_t now_ms);
    // a packet that arrived: the payloads it releases, in order (none for an ack, a duplicate or one held for later);
    // *reply: an acknowledgement to send back (empty when none is due). take_data false (the receiver has no room for it):
    // the packet's acknowledgements of ours are taken, its own data is not -- not kept, not acknowledged, so the other end
    // sends it again later
    std::vector<std::string> receive(const std::string& packet, std::uint64_t now_ms, std::string* reply, bool take_data = true);
    // the packets due at now_ms: resends (their RTO, or a fast retransmit), then new ones the window lets out
    std::vector<std::string> tick(std::uint64_t now_ms);
    bool lost() const { return lost_; }
    std::size_t unacked() const { return out_.size() + pending_.size(); }
    // the round trip (online room ping, 2026-12-13): SRTT (RFC 6298's smoothing, 7/8 old, 1/8 new), only from packets
    // sent once (a resent one's ack could be either send's); 0 before the first
    std::uint64_t rtt_ms() const { return static_cast<std::uint64_t>(srtt_ + 0.5); }
    // the lowest sample so far (onlinelag: the network's round trip with the least of the two ends' once-a-VBlank service
    // added; the smoothed one carries ~17 ms of it on average)
    std::uint64_t rtt_min_ms() const { return rtt_min_; }
    // the worst of the last kRecent samples (the race start's margin: a spike counts, the smoothing would hide it); 0 none
    static constexpr unsigned kRecent = 8;
    std::uint64_t rtt_recent_max_ms() const { std::uint64_t m = 0; for (std::uint64_t r : recent_) m = std::max(m, r); return m; }
    std::uint64_t rto_ms() const { return rto_; }
    unsigned cwnd() const { return static_cast<unsigned>(cwnd_); }
    struct Counts {
        std::uint64_t sent = 0, resent = 0, delivered = 0, duplicates = 0, held = 0, dropped = 0;
        std::uint64_t fast_resent = 0, sacked = 0, segments = 0, losses = 0;   // (channel)
        std::uint64_t too_big = 0;   // (finding 5: payloads over kMaxPayload, dropped whole)
        std::uint64_t refused = 0;   // (packets whose data the receiver had no room for: not acknowledged)
    };
    const Counts& counts() const { return n_; }
private:
    struct Out {
        std::uint32_t seq;
        std::string seg;           // frag byte + segment
        std::uint64_t first = 0, last = 0, due = 0, rto = 0;
        unsigned tries = 0;
        bool sacked = false, fast = false;
    };
    std::string packet(std::uint32_t seq, const std::string& seg) const;
    std::string ack_fields() const;
    void sample(std::uint64_t r);                        // an RTT sample
    void on_loss(std::uint32_t seq);                     // a loss event (the window halved once per round trip)
    std::vector<std::string> release(std::uint64_t now_ms);   // new packets the window lets out (kBurst a millisecond)
    double srtt_ = 0, rttvar_ = 0;
    std::uint64_t rto_ = kFirstRto, rtt_min_ = 0;
    std::uint64_t backoff_at_ = 0;   // (finding 8: when the timer last backed off: once a round trip)
    std::uint64_t recent_[kRecent] = {};   // (the last samples, a ring)
    unsigned recent_at_ = 0;
    double cwnd_ = kFirstCwnd;
    std::uint32_t recovery_ = 0;                         // a loss within the packets sent before this one: the same event
    bool in_recovery_ = false;
    std::uint32_t next_send_ = 0, next_recv_ = 0;
    std::uint64_t last_heard_ = 0;                       // the last valid packet's arrival (0: none yet)
    std::uint64_t burst_at_ = ~0ull;                     // (pacing: the time new packets last left, and how many)
    unsigned burst_n_ = 0;
    std::deque<std::string> pending_;                    // segments waiting for the window
    std::vector<Out> out_;
    std::map<std::uint32_t, std::string> held_;
    std::string partial_;                                // a payload's segments so far (in order)
    bool partial_over_ = false;                          // (finding 5: this payload went over kMaxPayload: dropped to its end)
public:
    // finding 5 (review: a payload's segments were gathered without end): one payload at most this big (the lobby's
    // largest are a few KB); past it the rest of that payload is dropped, the payload not delivered
    static constexpr std::size_t kMaxPayload = 256 * 1024;
private:
    bool lost_ = false;
    Counts n_;
};

// SipHash-2-4 (the invite code's check, online_code.cpp). The link's packets were sealed with it until netstack
// (2026-12-13): now ChaCha20-Poly1305, link_key.h LinkKey.
std::uint64_t siphash24(std::uint64_t k0, std::uint64_t k1, const std::string& msg);

}  // namespace b3native::online

#endif
