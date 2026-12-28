// One end of the overlay link between copies (online M8: taken out of platform_dirtysock.cpp so the embedded host, the
// b3lobby server and scripted test clients share it; no game code here). The link is UDP; each peer endpoint has a
// reliable, ordered channel (online_link.h ReliableChannel) whose packets are sealed with a session key from the signed
// X25519 handshake (online_auth.h). The host side answers hellos and gives each joiner its player index (1 ..
// kMaxPlayerIndex, kept for the same player key); it tells every joiner where each player's game socket is ('P' entries:
// index, address, port), so the game's datagrams go straight between players. Keepalives every kKeepaliveMs; a peer that
// is silent for ReliableChannel::kLostMs while a packet waits is gone (the host: take_lost; a joiner: a new handshake).
//
// Payloads (inside the channel): 'C' / 'F' / 'D' sess(4) ... the lobby sessions (RemoteSessions, below); 'K' a keepalive
// (dropped here); 'P' (index(1) ip(4) port(2) player key(32) LAN ip(4) port(2))* the host's table of players (the LAN
// address: netstep7, its game socket on its own network), at most 16 entries a payload (a joiner takes it here; ip 0:
// gone). The key lets two players prove themselves to each other (game_seal.h).
#ifndef B3NATIVE_LINK_END_H
#define B3NATIVE_LINK_END_H

#include "link_key.h"
#include "online_auth.h"
#include "online_link.h"
#include "online_lobby.h"
#include "online_version.h"
#include "player_key.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace b3native::online {

struct LinkPeer {
    ReliableChannel ch;
    LinkKey key;
    bool keyed = false;
    std::uint64_t next_keepalive = 0;
    std::uint64_t heard = 0;   // (when its last sealed packet came: keepalives every kKeepaliveMs)
    bool bye = false;          // (its goodbye came: gone at the next tick, as after kLostMs of silence)
    Key32 player{}, eph{};   // (the host's view of a joiner: its player key, its hello's fresh key)
    std::string name, answer;
    std::uint16_t number = 0;   // (its player number, from its hello / the host's answer)
    unsigned index = 0;      // (the host's view: the index it gave)
    Addr game;       // (the host's view: its game socket as its router shows it, from its registration; unspecified: none)
    Addr game_lan;   // (netstep7: its game socket on its own network, as its registration says: players behind the same
                     //  router reach each other there, not through the router)
    Addr game_v6;    // (IPv6 step d: its game socket's IPv6 address, as its registration says: no router between)
    std::uint64_t hello_time = 0;   // (finding 1: its taken hello's time, the joiner's clock: an older one is a replay)
    std::uint64_t reg_ctr = 0;
    // netstack (2026-12-13): the peer's link wire version ('X', sent once after the handshake), the sealed datagrams'
    // counters: mine (each 'E' and 'g' I send it takes the next) and the window of the peer's taken (link_key.h)
    std::uint8_t wire = 0;
    std::uint64_t tx = 0;
    // session10: the session's id (from its key: both ends the same; in every sealed datagram's header) and a move under
    // way -- the new endpoint, the challenge's nonce, when it went
    std::uint32_t sid = 0;
    Addr mig_to;
    std::uint64_t mig_at = 0;
    std::string mig_nonce;
    ReplayWindow rx;
};

class LinkEnd {
public:
    static constexpr std::uint64_t kKeepaliveMs = 2000;   // (channel: 2 s, within the channel's 10 s liveness)
    // netstack (2026-12-13): the link's wire version, 3. Every datagram after the handshake is sealed (link_key.h):
    // 'E' 3 counter(8) then the channel's packet ('R' / 'A') or an unreliable datagram ('U' payload: never resent, taken
    // in any order) encrypted with ChaCha20-Poly1305 under the session key, the header as associated data, the nonce the
    // kind, the sender's side (0 the joiner, 1 the host) and the counter; each counter taken once (a 64-wide window). Each
    // side says its version once after the handshake ('X' version, over the channel); send_unreliable uses 'U' only to a
    // peer that said 2 or more (all of this version: a copy before it never gets past the handshake, version 4)
    // IPv6 step (d), wire 7: every address 16 bytes (IPv4 as ::ffff:a.b.c.d) and its port; all zero: none
    static constexpr std::size_t kAddrBytes = 18;
    static constexpr std::size_t kTableEntry = 1 + kAddrBytes + 32 + kAddrBytes + kAddrBytes;   // ('P' entries: index, the
                                     // game socket's outside address, key, its LAN candidate, its IPv6 candidate)
    static constexpr std::uint8_t kLinkWire = version::kLinkWire;   // (online_version.h)   // (IPv6 step d: 7, every address 16 bytes and the IPv6 candidate; session10: 6, the session id in the sealed header)   // (channel 2026-12-14: 4, the channel's sack and segment fields; netstep7: 5, the
                                                   //  registration's and the table's LAN address)
    static constexpr std::size_t kSealHeader = 14;   // ('E', the version, the session id, the counter; session10: + the id)
    struct Config {
        bool host = true;
        std::uint32_t bind_ip = 0x7F000001u;
        // IPv6 step (d): an IPv6 socket beside the IPv4 one on the same port (only when it binds: else IPv4 only), bound
        // to bind_v6 (:: any; checks: ::1)
        bool v6 = false;
        Addr bind_v6;
        std::uint16_t port = 0;            // the host's link port; a joiner's own (0: any)
        const PlayerKey* key = nullptr;    // this copy's player key (none: the link stays shut)
        // (the review's check: the hello's time from the clock kept beside the key -- never back over a restart; none: this
        // link's own, from the wall clock and its last)
        HelloClock* hello_clock = nullptr;
        std::string name;                  // this player's name (clean_name)
        // a joiner
        Addr host_ep;
        unsigned want_index = 1;           // the index asked for (0: any)
        bool pinned = false;               // the invite code's host key
        Fingerprint pin{};
        // the host
        unsigned first_index = 1, last_index = 5;   // the indices it gives (b3lobby: 1 .. kMaxPlayerIndex)
        std::size_t max_peers = 64;                 // endpoints kept (hellos cannot grow it without end)
        std::size_t max_known = 4096;               // (the review's check: players remembered -- index, last hello's time)
        std::string sim;                            // NetSim text for the receiving side ("" off); with the word "cone" (checks:
                                                    // rendezvous) a router that drops a datagram from an endpoint this socket
                                                    // never sent to (a port-restricted cone NAT's filter)
        // M8 (a server open to the internet): at most this many hellos a second from one address (each costs a key
        // exchange and two signatures) and datagrams a second from one endpoint; past them they are dropped (0: no limit)
        unsigned hellos_per_s = 0, datagrams_per_s = 0;
        // (finding 6, the review's check: a keyed session's sealed datagrams have their own, higher ceiling -- a relayed race is
        // up to ~800 a second; 0: none)
        unsigned keyed_datagrams_per_s = 0;
        std::function<void(const std::string&)> log;                                   // a line (no prefix, no newline)
        std::function<void(const std::string&)> notice;                                // a joiner: the launcher's note
        std::function<void(unsigned index, const Addr& ep, const Key32& player)> table;
        // netstep7: a player's game socket on its own network (its LAN candidate; 0: none), after its table call
        std::function<void(unsigned index, const Addr& lan)> table_lan;   // a player's game socket (ip 0: gone): a joiner's from the host's table, the host's as it gives an index
        // IPv6 step (d): a player's game socket's IPv6 candidate (index 0: the host's own; unspecified: none)
        std::function<void(unsigned index, const Addr& v6)> table_v6;
        std::function<void(unsigned index)> confirmed;                                 // a joiner: the host's answer taken (its index)
        // the short code (dht.h): a datagram on the link's socket that is not the link's (a DHT node's KRPC: 'd'), and a
        // signed answer to probe() (the endpoint, the key that signed it, its name)
        std::function<void(const Addr& ep, const std::string& data)> foreign;
        struct WhoAnswer {
            Key32 key{};
            std::string name;
            std::uint16_t number = 0;
            std::uint8_t state = 0;
            std::array<std::uint8_t, 8> code_salt{};
            WhoGame game;
            std::uint64_t rtt_ms = 0;   // (the probe's send to its answer)
            bool lan = false;           // (test 6: an answer to the LAN's 'W' -- NEARBY's, or JOIN WITH CODE's on the LAN)
        };
        std::function<void(const Addr& ep, const WhoAnswer& a)> who;
        // public games: this copy's game for a 'W' (players, max, open) as the asker would be told; none: zeros
        std::function<WhoGame(const Key32& asker)> who_game;
        // mods (2026-12-12): this copy's online mod set and its names; a joiner with another set is refused by its host
        // (the host's names in the answer); `mods_refused` tells the joiner, once
        std::uint64_t mods = 0;
        std::string mod_names;
        std::function<void(const std::string& host_mod_names)> mods_refused;
        // the version answer (online_version.h): `release` this copy's ("1.6"), said in its 'N' to a hello of another
        // version (a host); `version_refused` tells a joiner, once, that its host runs another one (its auth version and release)
        std::string release;
        std::function<void(unsigned host_auth, const std::string& host_release)> version_refused;
        // (checks: a host that answers every hello as a newer version would -- its auth one above, release "9.9" -- so a
        //  joiner's refusal is tested between two copies of one build)
        bool test_newer = false;
        // a joiner (2026-12-12): its name and number taken at the host by another key: the caller sets a new
        // number in *key (none of `taken`) and keeps it; the link says hello again
        std::function<void(const std::vector<std::uint16_t>& taken)> renumber;
        // a player met through the link (the host: each joiner's hello; a joiner: the host's answer): recent players
        std::function<void(const Key32& player, const std::string& name, std::uint16_t number)> met;
        // FRIENDS: this copy's state for probes' answers (kWhoInLobby ...); a probed player's state; a friend's invite
        std::function<std::uint8_t()> who_state;
        // item 8b: whether an ask is answered -- `proof` (null: none) the ask's proof that it knows a code (who_proof
        // with its nonce), `asker` its signed key (zero: anonymous). Unset: every ask answered (b3lobby, the tests)
        std::function<bool(const Key32& asker, const WhoNonce& nonce, const WhoProof* proof)> who_allowed;
        std::function<void(const Addr& ep, const Key32& player, std::uint8_t state)> who_state_of;
        std::function<void(const Addr& ep, const Invite& invite)> invite;
        // a friend's invite of another version, its signature checked: true when the caller's gate takes it (a friend's,
        // fresh, once per friend per 10 s) -- then this copy's version is said back to its sender ('N', the invite's echo)
        std::function<bool(const Addr& ep, const Invite& invite)> invite_version;
        // an 'N' not for this copy's own hello (one that may answer an invite this copy sent): the caller matches its echo
        std::function<void(const Addr& ep, const std::string& raw)> version_answer;
        // a friend's new presence id, sent straight to this copy ('Z' its key(32), then the sealed 'y' with index 0:
        // online_auth.h seal_presence) -- after it removed one of its friends; the caller opens it from friends only.
        // Invites' budget a sending address
        std::function<void(const Addr& ep, const std::string& raw)> presence_raw;
        // twoplayer: TWO-PLAYER MODES' signed pairing message for this player (online_auth.h PairMsg; the caller judges it)
        std::function<void(const Addr& ep, const PairMsg& m)> two_player;
        std::function<void(const Addr& ep, const Key32& asker)> who_asked;   // a signed ping came from there
        // the host: a hello's player taken or not (WHO CAN JOIN: Friends only); none: every player
        std::function<bool(const Key32& player)> admit;
    };

    LinkEnd() = default;
    LinkEnd(const LinkEnd&) = delete;
    LinkEnd& operator=(const LinkEnd&) = delete;
    // netthread (step 8; docs/online-native.md): served on a network thread. Set before open(): every public call takes
    // the link's lock; pump() (the network thread) reads the socket as datagrams come and takes the sealed channel ones
    // ('E': acknowledged at once, their payloads queued for recv) and runs the timers (resends, keepalives); every other
    // kind (hellos, answers, registrations, probes, the DHT's) waits for recv() on the game thread, and so do the
    // callbacks (the log aside), in order -- the game's and the lobby's state is touched on the game thread only
    void set_threaded() { threaded_ = true; }
    // session10 (checks): the socket opened again on another port, the sessions kept -- as a router that maps this copy
    // to another outside port (a NAT rebinding) looks to the other end
    bool rebind_for_tests(std::uint16_t port);
    // the payloads not yet taken by the game thread (the review, 2026-12-22): each peer has its own share of them, so a peer
    // that floods -- or a long stall of the game thread -- crowds out only that peer. A player in one of this host's games
    // (set_in_game; a joiner's host always) kPlayerShare; any other keyed peer kStrangerShare, and the strangers at one
    // address kStrangerPerAddress together (several keys from one machine); kMaxReady all together. A peer's unreliable
    // datagrams fill at most three quarters of its share (768 of a player's 1024) and past it are dropped, so the rest stays for its reliable
    // payloads (a join, a leave, a start): a stall's game data never shuts them out. Past its whole share a peer's
    // reliable packets are neither kept nor acknowledged (its channel sends them again later) -- nothing acknowledged is
    // ever dropped; its channel's keepalives are taken whatever (they hold no payload), so a stall never ends the link
    static constexpr std::size_t kPresenceRawSize = 1 + 32 + 130;   // ('Z' key, the sealed id: online_auth.h kSealedPresenceSize)
    static constexpr std::size_t kMaxReady = 8192, kPlayerShare = 1024, kStrangerShare = 32, kStrangerPerAddress = 64;
    // the host: the players in its games (their keys), from the lobby on the game thread; until it is first called every
    // keyed peer counts as a player (a dedicated lobby, the tests)
    void set_in_game(std::set<Key32> players) { const auto lk_ = lock(); in_game_ = std::move(players); in_game_set_ = true; }
    bool in_game_set() const { const auto lk_ = lock(); return in_game_set_; }   // (false from the link's open until the first set_in_game)
    void push_ready_for_tests(const Addr& from, std::string payload, bool reliable) { const auto lk_ = lock(); push_ready(from, std::move(payload), reliable); }
    std::size_t ready_for_tests() const { const auto lk_ = lock(); return ready_.size(); }
    std::size_t ready_refused_for_tests() const { const auto lk_ = lock(); return ready_refused_; }
    // IPv6 step f2 (the temporary address rotated): the IPv6 socket bound again to `bind` on the same port -- done by the
    // thread that reads the sockets, before its next read (never while the other waits on them); v6_addr: where it is
    // bound now
    void rebind_v6(const Addr& bind);
    Addr v6_addr() const { return sock_.v6_addr(); }
    bool threaded() const { return threaded_; }
    void pump(int wait_ms);
    // the lock, held across several calls on the game thread (a peer() pointer used, the relay hub's turn)
    std::unique_lock<std::recursive_mutex> lock() const { return std::unique_lock<std::recursive_mutex>(m_); }
    bool open(const Config& c);
    bool is_open() const { return sock_.is_open(); }
    void close();   // the socket closed and every peer forgotten (open() again later)
    std::uint16_t port() const { return sock_.port(); }
    bool has_v6() const { return sock_.has_v6(); }   // (IPv6 step f2: the DHT walks over IPv6 too when the link can)

    // a payload to a peer, reliable and in order (before the handshake it waits in the channel)
    void send(const Addr& ep, const std::string& payload);
    // netstack: a payload that may be lost or come out of order (relayed race datagrams: a late one is worth nothing, and
    // resending it would hold the ones behind it): a 'U' datagram when the peer is keyed and speaks wire 2; else the
    // reliable send above (a copy from before 'U'). recv() gives it as any payload. True when it went as 'U'
    bool send_unreliable(const Addr& ep, const std::string& payload);
    std::uint64_t unreliable_sent() const { return u_sent_; }
    std::uint64_t unreliable_taken() const { return u_taken_; }
    // the next payload delivered (each peer's in order; handshakes, keepalives and the table are taken here)
    bool recv(Addr* ep, std::string* payload);
    // hellos (a joiner), keepalives, resends; a lost peer: the host lists it (take_lost), a joiner starts again
    void tick();
    std::vector<Addr> take_lost();
    // finding 3 (review: a session that moved -- session10 -- kept its lobby sessions keyed by the old endpoint): each move
    // since the last call, {old, new} (the host: RemoteSessions::peer_moved follows it)
    std::vector<std::pair<Addr, Addr>> take_moved();
    // the host: a player put out (the waiting room's KICK): dropped as a lost peer is (take_lost: the lobby lets it go, the
    // others forget it) and its hellos not answered again in this game; false: no such player here
    bool kick(const Key32& player);   // (the kicks end with the game: set_no_new_game(true) lifts them)
    // a joiner: its pinned host's address answered with another key (not the code's host)
    bool told_other_host() const { const auto lk = lock(); return told_other_host_; }
    // the host: one player's kick lifted -- this host invites it
    void forgive(const Key32& player);
    // the short code: a datagram of another protocol from the link's socket (the DHT's: its NAT mapping is the link's)
    void send_raw(const Addr& ep, const std::string& data) { const auto lk = lock(); send_to(ep, data); }
    // the short code: "who are you?" to an endpoint (the answer, signed, to Config::who); a host answers any (4 a second
    // from one address)
    // say_who: a friend's ping (signed: who asks); code_secret: the secret of the code whose host is looked for (the ask
    // proves it knows the code: online_auth.h who_proof)
    void probe(const Addr& ep, bool say_who = false, const std::array<std::uint8_t, 32>* code_secret = nullptr);
    // the waiting room's ping (2026-12-13): each keyed peer's name and its channel's round trip (ms; 0 not yet known)
    std::vector<std::pair<std::string, std::uint64_t>> pings() const;
    std::vector<std::pair<std::string, std::uint64_t>> pings_min() const;   // (onlinelag: the lowest sample each)
    std::uint64_t rtt_recent_max(const Addr& ep) const;   // (one peer's worst recent sample; 0 none or no such peer)
    // public games' NEARBY: a signed 'W' to the LAN's beacon port (`to`: the broadcast address; a check: an address); for
    // 3 s answers carrying its nonce are taken from private addresses (the hosts' links answer: who)
    void probe_lan(std::uint32_t to, std::uint16_t beacon_port);
    // test 6: the same 'W' (one nonce) to each of `to` (255.255.255.255 and each network's own broadcast)
    void probe_lan(const std::vector<std::uint32_t>& to, std::uint16_t beacon_port, const std::array<std::uint8_t, 32>* code_secret = nullptr);
    // a host's beacon socket got a LAN 'W' (from the asker's link): answered from this link, as a 'W' here is
    void answer_who(const Addr& ep, const std::string& raw);

    const LinkPeer* peer(const Addr& ep) const;
    std::size_t keyed_peers() const;
    std::size_t peers_for_tests() const { const auto lk_ = lock(); return peers_.size(); }   // (every entry, keyed or not)
    std::vector<std::pair<Addr, Key32>> keyed_players() const;   // (item 8a: each keyed peer and its verified player key)
    bool host_confirmed() const { const auto lk = lock(); return confirmed_; }
    bool hellos_stopped() const { const auto lk = lock(); return hellos_stopped_; }
    // (2026-12-24) a joiner's link opened again where the computer's address changed: what the last one knew of its host
    // kept -- gone (lost), its game over (done), no more hellos (stopped: it said goodbye, or went silent after its game
    // was over). had: it had a host; its silence then counts from now -- or from asked_since, an earlier change's own wait
    // still running (two changes in a row: the 10 s from the first) -- no answer for kLostMs, the host gone
    void carry_over(bool had, bool lost, bool done, bool stopped, std::uint64_t asked_since = 0);
    std::uint64_t rehello_since() const { const auto lk = lock(); return rehello_since_; }   // (asked again, waiting since)
    // a joiner: its host was lost (no acknowledgement) and has not answered a hello since (the host quit: its game and
    // lobby are gone)
    bool host_lost() const { const auto lk = lock(); return host_lost_; }
    // after a race (2026-12-23): "no new game" -- a state of the host's link. Set (the host to its hub, not on to a new
    // game: RESULTS' Leave, its after-race path, a rematch that ends without a room), each keyed peer is told "this game
    // is over, no new one" (kGameOver, reliable) once, and a peer keyed while it is set is told at its welcome; set again
    // while set sends nothing; a new game of the host's clears it. A joiner takes kGameOver only from its keyed host, as
    // exactly those bytes. Its flag ends a joiner's search for the host's new game at once; it clears when the link
    // opens again, the host welcomes this copy again (the host's state follows the welcome), or a new game is joined
    static constexpr char kGameOver[] = "Q\x01";
    static constexpr std::size_t kGameOverSize = 2;
    void set_no_new_game(bool on);
    // (2026-12-24) a player that really leaves (out of a race, out of the room, out of ONLINE, the program's end) says so
    // before its link closes: a sealed 'B' (its own kind, outside the channel, so never held behind a lost packet), twice,
    // to the host (a joiner) or every keyed player (the host); its byte 1 when this host's game is over ("no new game"
    // once more). The other side takes it exactly as kLostMs of silence, at once. Never sent by close() itself: a network
    // change closes and opens the link and keeps its player
    void say_goodbye();
    bool no_new_game() const { const auto lk = lock(); return no_new_game_; }
    bool host_done() const { const auto lk = lock(); return host_done_; }
    bool host_said_bye() const { const auto lk = lock(); return host_bye_; }   // [menus hook] (a joiner: its host's goodbye came)
    void clear_host_done() { const auto lk = lock(); host_done_ = false; }
    // a joiner: how long its host has said nothing (keepalives every kKeepaliveMs; 0 before the handshake; no host peer
    // left: since it was lost)
    std::uint64_t host_silent_ms() const;
    // a joiner: its game socket's registration for the host ('g' index counter, sealed with this link's key: sent from
    // the game socket, so the host sees that socket's outside address and puts it in the table for the others to punch
    // to); "" before the handshake. netstep7: its sealed body the socket's own address on its network (`lan`;
    // unspecified: none), which the table passes on as that player's LAN candidate
    std::string game_registration(const Addr& lan = Addr(), const Addr& v6 = Addr());
    // IPv6 step (d), the host: its own game socket's IPv6 candidate (unspecified: none), told to every player (the table's
    // index 0 entry)
    void set_own_game_v6(const Addr& v6);
    // the host: where player `index`'s link is
    bool endpoint_of(unsigned index, Addr* ep) const;
    bool player_of(unsigned index, Key32* player) const;   // (the player key at that index: the checks' kick)
    // a joiner: where its host's link is now (the configured one, or where the session moved since: session10)
    Addr host_endpoint() const { const auto lk = lock(); return cfg_.host_ep; }
    // a joiner: the host's display name as its welcome gave it ("" before one; stage 6's messages, menus)
    std::string host_name() const;
    std::uint64_t dropped() const { const auto lk = lock(); return dropped_; }   // datagrams over the limits
    unsigned given_index() const { const auto lk = lock(); return given_; }
    static std::uint64_t now_ms();
    static std::string endpoint(const Addr& ep) { return addr_text(ep); }

private:
    void say(const std::string& s) const { if (cfg_.log) cfg_.log(s); }
    mutable std::recursive_mutex m_;   // (netthread)
    bool threaded_ = false;
    Addr rebind6_;          // (rebind_v6: the address asked for, applied by apply_rebind)
    bool rebind6_want_ = false;
    void apply_rebind();
    std::deque<std::pair<Addr, std::string>> slow_;
    static constexpr std::size_t kMaxSlow = 4096;   // (finding 5: slow_ at most this long)
    std::uint64_t slow_dropped_ = 0;   // (netthread: for the game thread's recv)
    std::vector<std::function<void()>> deferred_;                               // (netthread: the callbacks, in order)
    void drain(std::uint64_t now);   // the socket read (and the link sim), each datagram taken or kept for recv
    void run_deferred();
    void key_session(LinkPeer& p);   // session10: its session id, from its key
    // session10: a sealed datagram from an endpoint no session has: a known session moving there (its id, and it opens
    // under that session's key): challenged there; moved when the answer comes from there
    bool take_moving(const Addr& from, const std::string& raw, std::uint64_t now);
    void take(const Addr& ep, const std::string& raw);
    void on_hello(const Addr& ep, const std::string& raw);
    void on_answer(const Addr& ep, const std::string& raw);
    void new_handshake();
    unsigned give_index(const Key32& player, unsigned want) const;
    void on_registration(const Addr& ep, const std::string& raw);
    std::uint64_t reg_ctr_ = 0;
    // (netstep7: `to_ip`: the recipient's outside address -- the LAN candidate only when it is p's own, `ip`: a peer
    // behind the same router; a stranger never sees another player's private address)
    std::string table_entry(const LinkPeer& p, const Addr& ep, const Addr& to = Addr()) const;
    std::string own_entry_for(const Addr& to) const;   // (IPv6 step d: the host's index 0 entry -- its key and IPv6 candidate)
    Addr own_v6_;
    void send_entry_to_all(const LinkPeer& p, const Addr& ep, const Addr& except);
    void send_gone_to_all(const std::string& entry);   // (a gone player's entry: no address in it, the same for all)
    void send_table_to(const Addr& ep);

    Config cfg_;
    LinkSocks sock_;
    std::map<Addr, LinkPeer> peers_;
    struct Ready { Addr from; std::string d; bool stranger, reliable; };
    std::deque<Ready> ready_;
    std::map<Addr, std::size_t> ready_of_;          // (each peer's payloads waiting)
    std::map<Addr, std::size_t> ready_unreliable_;  // (of them, its unreliable ones)
    std::map<Addr, std::size_t> ready_strangers_;   // (the strangers' waiting, by address without the port)
    std::set<Key32> in_game_;
    bool in_game_set_ = false;
    std::uint64_t ready_dropped_ = 0, ready_refused_ = 0;
    bool stranger(const Addr& from, const LinkPeer& p) const;
    bool room_for(const Addr& from, const LinkPeer& p, bool reliable) const;   // (its share has room for one more of that kind)
    void push_ready(const Addr& from, std::string payload, bool reliable);
    std::vector<Addr> lost_;
    std::vector<std::pair<Addr, Addr>> moved_;   // (finding 3)
    std::vector<Key32> kicked_;
    std::uint64_t bad_ = 0;
    // a joiner
    Ephemeral eph_;
    std::string hello_;
    bool told_version_ = false;   // (a joiner: the host's 'N' taken once)
    bool hellos_stopped_ = false; // (a joiner refused -- another version, another mod set: no more hellos, fresh ones neither)
    bool confirmed_ = false, told_other_host_ = false;
    bool host_lost_ = false;
    bool host_done_ = false;   // (a joiner: its host said this game is over, no new one)
    bool host_bye_ = false;    // [menus hook] (a joiner: its host left by its goodbye -- not silence)
    bool no_new_game_ = false;   // (the host: its state "no new game", told to each keyed peer)
    std::uint64_t lost_at_ = 0;
    std::uint64_t rehello_since_ = 0;   // (carry_over: hellos again to a host it had -- no answer by kLostMs: gone)
    unsigned renumbered_ = 0;
    std::uint64_t next_hello_ = 0;
    std::uint64_t hello_time_ = 0;   // (finding 1: this copy's last hello's time)
    unsigned given_ = 0;
    // the host: the index each player key had (kept when it comes back)
    std::map<Key32, unsigned> index_of_;
    // finding 1, gap 1 (the review's check: with no live session the time check had nothing to compare with -- five captured
    // hellos replayed every 10 s filled every index): each player's newest taken hello's time, kept as index_of_ is
    // (beyond its session); a same-or-older one is refused
    std::map<Key32, std::uint64_t> hello_time_of_;
    // (the review's check: both per player key, they grew with every key seen -- a long-running b3lobby: at most
    // Config::max_known, the one heard from longest ago and not in forgotten first)
    std::map<Key32, std::uint64_t> heard_of_;
    void forget_oldest_known();
public:
    std::size_t known_players() const { return hello_time_of_.size(); }
private:
    std::uint64_t hello_made_ = 0;   // (finding 1, gap 2: when this copy's hello was made: a fresh one after kFreshHelloMs)
public:
    // finding 1, gap 2 (the review's check: a raced copy of the current hello took the session and the joiner's identical resends
    // were dropped as copies for 10 s): a joiner unanswered this long makes a fresh hello (newer time, new key), which
    // retires a copy's session
    static constexpr std::uint64_t kFreshHelloMs = 2500;
private:
    // the limits (M8): per address / endpoint, the second's start and its count
    bool over(std::map<Addr, std::pair<std::uint64_t, unsigned>>& m, const Addr& k, unsigned limit, std::uint64_t now);
    std::map<Addr, std::pair<std::uint64_t, unsigned>> hello_rate_, datagram_rate_, who_rate_, keyed_rate_;   // (hellos, who: by host, port 0)
    std::map<Addr, std::pair<std::uint64_t, unsigned>> invite_rate_;
    // a dropped invite said in the log at most 5 times in 10 s (review: a flood must not flood the log); the rest counted
    // and said with the next line
    void say_invite_drop(const Addr& from, const char* why, std::uint64_t now);
    std::uint64_t invite_log_from_ = 0;
    unsigned invite_log_n_ = 0, invite_log_hidden_ = 0;   // (invites: their own, by host -- a friend's pings must not crowd them out)
    struct Probe { WhoNonce nonce{}; std::uint64_t sent = 0; };
    Probe lan_probe_;   // (NEARBY's: its nonce, when sent)
    std::map<Addr, Probe> probes_;
    std::uint64_t dropped_ = 0, next_prune_ = 0;
    std::uint64_t u_sent_ = 0, u_taken_ = 0;   // (netstack: 'U'; a double or a replay is refused by the envelope's window)
    void say_wire(const Addr& ep);       // ('X' to a peer just keyed)
    std::uint8_t my_side() const { return cfg_.host ? 1 : 0; }
    std::string seal_for(LinkPeer& p, const std::string& plain) const;   // an 'E' datagram to that peer (its next counter)
    bool open_from(LinkPeer& p, const std::string& raw, std::string* plain) const;   // an 'E' from that peer (its window)
    // the receiving side's simulated network
    bool sim_on_ = false;
    bool cone_ = false;                    // ("cone": only from endpoints sent to)
    std::set<Addr> sent_to_;
    std::uint64_t cone_dropped_ = 0;
    void send_to(const Addr& ep, const std::string& data) {
        if (cone_) sent_to_.insert(ep);
        sock_.send(ep, data);
    }
    NetSim sim_;
    std::map<Addr, int> sim_id_;
    std::vector<Addr> sim_key_;
};

// The host's side of the joiners' lobby sessions: a joiner's 'C' (a session opened: address, port, name), 'F' (frames)
// and 'D' (closed) into the lobby; the lobby's frames for those sessions back over the link. A joiner's session is a lobby
// session numbered from kRemoteBase up. `route` takes the lobby's answers (the embedded host routes its own sessions'
// itself; send_frames below takes the remote ones).
// A joiner's side of one lobby session over the link (platform_dirtysock.cpp's Session): its frames go to the host only
// while it is connected -- the game says a DISC on its buddy session as it signs in, before connecting it, and nothing of
// a session before its 'C' or after its 'D' is any use to the host -- and the host's 'G' ("no such session") closes it
// only once the host has answered on it: a 'G' arriving before that answers something sent before the 'C' (a host that
// answered a pre-connect DISC), and the link being in order, the host's answer to the 'C' comes after it
struct JoinerSessionGate {
    bool connected = false, host_heard = false;
    void connect() { connected = true; host_heard = false; }
    void close() { connected = false; host_heard = false; }
    void heard() { if (connected) host_heard = true; }   // (a frame from the host on this session)
    bool may_send() const { return connected; }
    bool g_closes() const { return connected && host_heard; }
};

// Whether this copy's link still holds the game's host (the host migration waits on it: func_0026FAA0's port row): a
// joiner whose host has not gone by the link's own rule (a goodbye, a kick, 10 s of silence), or a host with a game. A
// network change closes a joiner's link and opens it again at the new address; while it is not open again -- 10 s at
// most from the close -- it still holds its host. `reopen_since`: the close's time (0 none), `now`: the same clock
inline bool link_holds_host(bool open, bool joining, bool host_gone, bool hosting, std::uint64_t reopen_since, std::uint64_t now) {
    if (!open) return joining && reopen_since && now - reopen_since < 10000;
    return joining ? !host_gone : hosting;
}

class RemoteSessions {
public:
    static constexpr std::uint32_t kRemoteBase = 1000;
    using Route = std::function<void(std::uint32_t sid, const std::vector<Frame>& frames)>;
    // joiners: the sessions are joiners of this copy's own game (a host's embedded lobby: they may do what a joiner's game
    // does, Lobby::set_remote); false for a lobby server's clients (b3lobby: each makes and joins games there)
    RemoteSessions(std::size_t per_peer = 4, std::size_t max = 32, bool joiners = true) : per_peer_(per_peer), max_(max), joiners_(joiners) {}
    void on_payload(LinkEnd& link, Lobby& lobby, const Addr& ep, const std::string& d, const Route& route);
    bool is_remote(std::uint32_t sid) const { return sid >= kRemoteBase; }
    // a frame for a remote session over the link (false: no such session)
    bool send(LinkEnd& link, std::uint32_t sid, const Frame& f);
    // a peer gone: its players leave their games as on a dropped TCP connection (the lobby's `glea`: the room and the
    // other players hear it), then its sessions close
    void peer_lost(Lobby& lobby, const Addr& ep, const Route& route);
    // every remote session left (its players out of their games, then closed): a host whose link closes with joiners still
    // there -- ONLINE left before their goodbyes came, its network changed -- keeps none of them
    void drop_all(Lobby& lobby, const Route& route);
    void peer_moved(const Addr& from, const Addr& to);   // (finding 3: its sessions follow a session that moved)
    std::size_t count() const { return remote_.size(); }
    std::function<void(const std::string&)> log;

private:
    struct Remote { Addr ep; std::uint32_t sess; };
    void leave(Lobby& lobby, std::uint32_t sid, const Route& route);   // its players out of their games, then closed
    std::map<std::uint32_t, Remote> remote_;
    std::uint32_t next_ = kRemoteBase;
    std::size_t per_peer_, max_;
    bool joiners_ = true;
};

// The relay (online: a pair whose game sockets cannot reach each other): 'V' to(1) datagram from a player, passed on as
// 'V' from(1) datagram to player `to` over its link, within per-pair limits; for this copy's own index, to `local`. The
// datagrams are the pair's sealed ones (game_seal.h): the relay can neither read nor forge them.
class RelayHub {
public:
    RelayHub(unsigned datagrams_per_s = 200, unsigned bytes_per_s = 64 * 1024) : max_n_(datagrams_per_s), max_b_(bytes_per_s) {}
    // true when `d` was a relay payload (passed on, given to `local`, or dropped over the limits)
    bool on_payload(LinkEnd& link, const Addr& ep, const std::string& d, int my_index,
                    const std::function<void(unsigned from, std::string raw)>& local);
    // the pair's limits alone (tests)
    bool allow(unsigned from, unsigned to, std::size_t bytes, std::uint64_t now);
    std::uint64_t passed() const { return passed_; }
    std::uint64_t dropped() const { return dropped_; }
private:
    unsigned max_n_, max_b_;
    std::map<std::pair<unsigned, unsigned>, std::tuple<std::uint64_t, unsigned, std::size_t>> rate_;
    std::uint64_t passed_ = 0, dropped_ = 0;
};

// a link payload: kind, session (4 bytes, big end first), body
std::string link_packet(char kind, std::uint32_t sess, const std::string& body);

}  // namespace b3native::online

#endif
