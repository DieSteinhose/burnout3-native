// public_games.h -- public games (decided 2026-12-12): a game with WHO CAN JOIN = Anyone announces its link
// endpoint under one shared DHT key per compatible build (public_games_hash); QUICK MATCH and FIND GAMES' ALL walk that
// key, FIND GAMES' NEARBY asks the LAN, its FRIENDS the friends hosting. Every candidate is then asked who it is (the
// link's signed 'W' / 'w': its key, name, players, max players, whether its waiting room takes players, its online
// compatibility) and timed (the ping); the DHT itself holds only endpoints. PublicFinder paces those probes (6 a second,
// 24 at most, candidates kept to 48) and pick_best chooses (longdist, 2026-12-14: nearby players first) an open game
// under kNearMs, the fullest of those (games fill up; a lower ping on a tie), and only when there is none the lowest-ping
// open game beyond. QUICK MATCH stops early only for a nearby game (a far one found early waits the whole window, so a
// nearby one found later wins). No sockets here (tests/test_public_games.cpp).
#ifndef B3NATIVE_PUBLIC_GAMES_H
#define B3NATIVE_PUBLIC_GAMES_H
#include "dht.h"
#include "online_auth.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace b3native::online {

// the public games' key: SHA-256("b3online/<dht version>/public/" + the compatibility number)[0:20]
dht::Id public_games_hash(std::uint8_t compat = kOnlineCompat);

struct PublicGame {
    Addr ep;
    Key32 key{};
    std::string name;
    std::uint16_t number = 0;
    std::uint8_t state = 0;    // (the 'w' state byte: kWhoHosting; kWhoNotForYou: Friends only, this player not one)
    WhoGame game;
    std::uint64_t ping_ms = 0;
    std::uint8_t source = 0;   // kFromDht / kFromLan / kFromFriend / kFromLobby (FIND GAMES' list)
    // (kFromLobby: the b3-lobby Worker's list, src/native/lobby_client.h; asked with the DHT's walk, off by default)
    enum : std::uint8_t { kFromDht = 1, kFromLan = 2, kFromFriend = 4, kFromLobby = 8 };
    // joinable: hosting, its waiting room open (not started, not full), not Friends only for this player, this build's
    bool joinable(std::uint64_t my_mods = 0) const;   // (and its mod set this player's: another set is refused)
};

// the best game to join (QUICK MATCH): an index into `games`, -1 none joinable (`my_mods`: this player's online mod set)
constexpr std::uint64_t kNearMs = 100;   // (longdist: a game this close is "nearby": a race at this ping plays as at home)
int pick_best(const std::vector<PublicGame>& games, std::uint64_t my_mods = 0);
// FIND GAMES' rows (longdist): indexes into `games`, the open ones (joinable under their own mods: another mod set is
// listed, marked MODDED), nearest first, a game not timed after the timed ones (the found order kept on a tie); max_ping
// (0 any): a timed game over it left out (*over counts them), a game not timed kept (its ping isn't known to be over);
// `cap` rows at most
std::vector<std::size_t> find_rows(const std::vector<PublicGame>& games, int max_ping, std::size_t cap, int* over = nullptr);

class PublicFinder {
public:
    static constexpr unsigned kProbesPerS = 6, kMaxProbes = 24;
    static constexpr std::size_t kMaxCandidates = 48;
    static constexpr std::uint64_t kFindMs = 10000, kProbeWaitMs = 1500;
    using Probe = std::function<void(const Addr& to)>;
    void start(std::uint64_t now);
    // candidates: a walk's ranked endpoints (`walk_done` when it is over), a LAN answer's or a friend's endpoint
    // `key`: the player key a list says hosts there (the lobby's): an answer from a key no list entry gave for that
    // endpoint is dropped when the list was its only source
    void add(const Addr& e, std::uint8_t source, const Key32* key = nullptr);
    void tick(const std::vector<std::pair<Addr, unsigned>>& ranked, bool walk_done, std::uint64_t now, const Probe& probe);
    // a probed endpoint's signed answer (the link's 'w'); an endpoint not probed in this search is ignored
    void answered(const Addr& from, const PublicGame& g);
    // NEARBY: an answer to the LAN's broadcast 'W' (its nonce checked by the link): a game from the LAN, at most 16
    void answered_lan(const Addr& from, const PublicGame& g);
    bool running() const { return running_; }
    bool done() const { return started_ && !running_; }
    const std::vector<PublicGame>& games() const { return games_; }
    std::size_t probes_sent() const { return probed_.size(); }
    std::size_t candidates() const { return cand_.size(); }
    bool probed(const Addr& e) const { return std::find(probed_.begin(), probed_.end(), e) != probed_.end(); }
    // QUICK MATCH stops early: an open game answered and 2 s since the first, or 4 open games
    void quick(bool on) { quick_ = on; }
private:
    bool running_ = false, started_ = false, quick_ = false;
    std::uint64_t start_ = 0, last_probe_ = 0, first_open_ = 0;
    std::uint64_t first_near_ = 0;   // (longdist: the first open game under kNearMs: QUICK MATCH's early stop)
    std::vector<std::pair<Addr, std::uint8_t>> cand_;   // (in order: friends and the LAN's first, then the walk's ranking)
    std::vector<Addr> probed_;
    std::vector<std::pair<Addr, Key32>> keys_;   // (add's `key`)
    std::vector<PublicGame> games_;
};

}  // namespace b3native::online

#endif
