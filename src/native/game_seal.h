// The game's own datagrams between players, proven and sealed (online M8 review). The host's table (link_end.h 'P')
// says where each player's game socket is and whose key it holds; before a copy sends game traffic to such an address,
// the two copies prove themselves to each other with a signed X25519 handshake on their game sockets, under their
// player keys, and take a key for that pair. Until then nothing goes there but a few rate-limited signed probes (the
// handshake's hello), so a table pointing at a third party cannot turn the players into a flood. Every game datagram
// then carries its sender's and receiver's index and a counter in the clear and its payload encrypted with ChaCha20-
// Poly1305 under the pair's key (netstack, 2026-12-13; link_key.h): a datagram that does not open (forged, from
// elsewhere, replayed, reflected) is dropped, and no one on the path reads the race's data.
//
//   hello  'Q' 3 from(1) to(1) pub(32) eph(32) sig(64)                     sig over "B3PAIR2/hello" || bytes 1..
//   answer 'q' 3 from(1) to(1) pub(32) eph(32) their_eph(32) sig(64)      sig over "B3PAIR2/answer" || bytes 1..
//   data   'G' 3|h from(1) to(1) counter(8) ciphertext tag(16)           the header the AEAD's associated data; the
//                                                                          nonce 'G', from, to, the counter; h (0x80,
//                                                                          netstep7): the sender hears the receiver directly
//   key    BLAKE2b-256 keyed with the X25519 secret over "B3PAIR2/key" || hello eph || answer eph || hello pub ||
//          answer pub || from || to
// Both may say hello at once: the lower index's hello wins (the other answers it and drops its own).
#ifndef B3NATIVE_GAME_SEAL_H
#define B3NATIVE_GAME_SEAL_H

#include "link_key.h"
#include "online_auth.h"
#include "online_link.h"
#include "player_key.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace b3native::online {

class GameSeal {
public:
    static constexpr std::uint64_t kProbeMs = 250, kSlowProbeMs = 2000;   // probes: every 250 ms, after kFastProbes every 2 s
    static constexpr unsigned kFastProbes = 8, kBadToRekey = 50;
    // hardening: a pair is proven again only when kBadToRekey sealed datagrams in a row did not open AND none opened for
    // kRekeyQuietMs (junk from a forged address alone, while the player's own datagrams open, never unkeys it); a player's
    // signed hellos and answers are checked kVerifiesPerSec times a second at most (each costs a signature check)
    static constexpr std::uint64_t kRekeyQuietMs = 2000;
    static constexpr unsigned kVerifiesPerSec = 20;
    // netstep7 (relay -> direct): a pair going by the relay sends one of its datagrams directly every kDirectTryMs as well
    // (the duplicate is dropped by the counter window). Each data datagram says whether its sender hears the other
    // directly (a direct one opened within kDirectHoldMs: the version byte's top bit, authenticated). Each side sends
    // directly while the other says it hears it, by the relay when it stops saying so (a way that broke, or works one
    // way only), and keeps trying: each direction of a pair finds its own way
    static constexpr std::uint64_t kDirectTryMs = 5000, kDirectHoldMs = 2000;
    // IPv6 step (e): a pair proven elsewhere (IPv4 through routers, or the relay) that has an IPv6 candidate sends one of
    // its datagrams there as well every kV6TryMs (the duplicate dropped by the counter window); one that opens moves the
    // receiver's side there (as a LAN candidate does), and its datagrams back move this side: IPv6 preferred (no router's
    // mapping in the way, no relay hop) once it works both ways
    static constexpr std::uint64_t kV6TryMs = 1000;
    // finding 2 (review: a path that worked one way only -- a candidate the peer's datagrams came from, ours not reaching it
    // there -- took the pair's datagrams and blacked it out): a sealed datagram is taken from any of the player's known
    // addresses (the table's, its LAN and IPv6 candidates, where they go now: the pair's key proves who sent it), but
    // where its datagrams go moves only once a path is proven both ways -- a sealed challenge ('V', a nonce) to it, its
    // echo ('v') back from it -- or by the handshake's answer from it (my hello reached it there, its answer came back);
    // a challenge again every kValidateMs while one is due. IPv6 step e's tries are these challenges now
    static constexpr std::uint64_t kValidateMs = 250;
    static constexpr std::size_t kOverhead = 4 + 8 + 16;                  // 'G' 2 from to, the counter, the tag (netstack: Poly1305's)
    // relay: the datagram goes over the link to the host for player `to` (online: the pair could not reach each other
    // directly; the host or server passes it on: it cannot read or forge it, the seal is the pair's own)
    struct Out { Addr ep; std::string data; bool relay = false; unsigned to = 0; };
    struct Counts { std::uint64_t sealed = 0, opened = 0, refused = 0, held_back = 0, probes = 0, direct_tries = 0, direct_found = 0, direct_lost = 0, lan_found = 0, v6_found = 0, v6_tries = 0, validations = 0; };

    // this copy: its player key and index (a new index: every pair proven again)
    void set_me(const PlayerKey* key, unsigned index);
    // (the review's check: the pair hello's time from the clock kept beside the key, the link's too -- never back over a
    // restart; none: the wall clock and this copy's last)
    void set_hello_clock(HelloClock* c) { clock_ = c; }
    // a player as the host's table gives it (an unspecified address: forgotten); another address or key: proven again
    void set_peer(unsigned index, const Addr& ep, const Key32& pub);
    // netstep7: the player's game socket on its own network (the table's LAN candidate; unspecified: none). Its hellos go there too;
    // the first address that proves itself (a signed hello or answer, a sealed datagram) is where its datagrams go, the
    // LAN one taken over the table's (two players behind one router reach each other there, not through the router)
    void set_lan(unsigned index, const Addr& ep);
    // IPv6 step (d): the player's game socket's IPv6 candidate (unspecified: none): probed as the LAN one is, the first
    // address that proves itself carries the pair's datagrams
    void set_v6(unsigned index, const Addr& ep);
    // a game payload for player `to`: its sealed datagram once the pair is proven; before that a probe at most every
    // kProbeMs (then kSlowProbeMs) and the payload held back (dropped: the game sends again)
    std::vector<Out> send(unsigned to, const std::string& payload, std::uint64_t now);
    // a datagram that came to the game socket: true and the game payload with its sender's index when it is a sealed one
    // that opens; handshake answers to send go to *out
    bool receive(const Addr& src, const std::string& raw, std::uint64_t now, unsigned* from, std::string* payload,
                 std::vector<Out>* out);
    // a datagram the host passed on from player `from` (the relay): as receive, without the address check (the
    // handshake's signatures and the pair's key say who it is); its answers go back by the relay too
    bool receive_relayed(unsigned from, const std::string& raw, std::uint64_t now, unsigned* from_out, std::string* payload, std::vector<Out>* out);
    bool proven(unsigned index) const;
    std::uint64_t last_opened(unsigned index) const;   // the last sealed datagram from it that opened (the caller's clock; 0 none)
    bool relayed(unsigned index) const;   // the pair's datagrams go by the relay
    Addr endpoint(unsigned index) const;  // where its datagrams go now (IPv6 step d: the log says the family)
    const Counts& counts() const { return counts_; }
    // the pairs whose datagrams moved since the last call (a path proven both ways: its LAN or IPv6 candidate, or back to
    // the table's address), with where they go now -- for the log ("player N now over IPv6")
    std::vector<std::pair<unsigned, Addr>> take_moves() { std::vector<std::pair<unsigned, Addr>> v; v.swap(moves_); return v; }

private:
    struct Peer {
        Addr ep;                       // where its datagrams go (the table's, or the LAN one once proven: netstep7)
        Addr t, lan, v6;               // (netstep7: the table's address, and its LAN candidate; IPv6 step d: its IPv6 one;
                                       //  unspecified: none)
        Key32 pub{};
        Ephemeral mine;               // my hello's fresh key (when I said hello)
        std::string hello;            // my hello (resent as the probe)
        Key32 their_eph{};            // the hello I answered last, and my answer to it
        std::string answer;
        std::uint64_t next_probe = 0, last_hello_in = 0;
        unsigned probes = 0;
        LinkKey key;
        bool keyed = false;
        std::uint64_t ctr = 0, hi = 0, bits = 0;   // my counter; the highest counter taken and the 64 below it
        unsigned bad = 0;                          // sealed datagrams in a row that did not open (kBadToRekey: proven again)
        std::uint64_t last_open = 0;               // (hardening: the last sealed datagram that opened)
        std::uint64_t verify_from = 0;             // (hardening: this second's signature checks, from when, how many)
        unsigned verify_n = 0;
        bool relay = false;                        // after kFastProbes direct probes unanswered: by the relay
        bool heard_once = false;                   // (netstep7: it said once that it hears my direct datagrams)
        std::uint64_t next_direct = 0, last_direct_in = 0;   // (netstep7: the next direct try; the last direct datagram that opened)
        std::uint64_t next_v6 = 0;                           // (IPv6 step e: the next try at its IPv6 candidate)
        Addr val_to;                                         // (finding 2: the path being proven, its challenge's nonce, when sent)
        std::uint64_t val_nonce = 0, val_at = 0;
        std::uint64_t last_ep_in = 0;                        // (finding 2: the last sealed datagram from where its go now)
        Addr learnt;                                         // (a port learnt from its signed hello / answer: known too)
    };
    Peer* known(unsigned index, const Addr& src);
    bool take(Peer* p, unsigned f, bool moved, bool relayed, bool lan, const Addr& src, const std::string& raw, std::uint64_t now,
              unsigned* from, std::string* payload, std::vector<Out>* out);
    Out to_peer(const Peer& p, unsigned index, std::string data) const;
    std::string seal_kind(Peer& p, unsigned to, char kind, const std::string& body);   // (finding 2: 'G' / 'V' / 'v')
    bool open_counted(Peer* p, unsigned f, const std::string& raw, std::string* body, std::uint64_t now);
    static bool verify_budget(Peer& p, std::uint64_t now);
    void challenge(Peer& p, unsigned to, const Addr& at, std::uint64_t now, std::vector<Out>* out);
    // finding 2: a path's rank -- its IPv6 candidate 3, its LAN one 2, the table's (or a port it moved to) 1 -- and whether
    // `at` is worth moving to: a better one, or any proven one while where they go now has been silent kDirectHoldMs
    static int rank(const Peer& p, const Addr& at);
    bool worth(const Peer& p, const Addr& at, std::uint64_t now) const;
    std::string make_pair_hello(unsigned to, Peer& p);
    void keyed(Peer& p, const LinkKey& k);
    const PlayerKey* me_ = nullptr;
    HelloClock* clock_ = nullptr;
    std::vector<std::pair<unsigned, Addr>> moves_;
    unsigned index_ = 0;
    std::map<unsigned, Peer> peers_;
    std::uint64_t q_time_ = 0;                    // (finding 9: this copy's last pair hello's time)
    // (finding 9: per player key -- the review's check: by index, a player with a fast clock that left made the next player at
    // that index "older", a pair deadlocked -- the newest pair hello taken, kept over resets)
    std::map<Key32, std::uint64_t> q_taken_;
public:
    void set_hello_time_for_tests(std::uint64_t ms) { q_time_ = ms; }   // (tests: a copy whose clock runs ahead)
private:
    Counts counts_;
};

// the one the game's socket uses (platform_netcfg.cpp), told by the link (platform_dirtysock.cpp)
GameSeal& game_seal();
// the relay between them: the game socket's relayed datagrams go to the link's sender (set by the link); what the host
// passed on waits in the inbox until the game socket reads
void set_relay_sender(void (*send)(unsigned to, const std::string& raw));
bool relay_send(unsigned to, const std::string& raw);   // false: no link to send it by
void relay_push(unsigned from, std::string raw);
bool relay_pop(unsigned* from, std::string* raw);

}  // namespace b3native::online

#endif
