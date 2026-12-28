// b3lobby (online M8; docs/online-plan.md 4.2 option 3): the game's lobby on its own, for a community to run. Every copy
// joins it as it would join a player's hosted game (link_end.h: the signed handshake, the reliable link, the lobby
// sessions over it); the lobby (online_lobby.h) is the one the hosting copy embeds, with its rooms, games and players.
// The server is no player: it gives each copy its own player index (1 .. kMaxPlayerIndex) and tells every copy where
// the others' game sockets are, so the races go straight between the players' copies. Nothing here contacts anything:
// it answers what comes to its port.
//
// Logging policy: what the server prints is its start, the players who come and go (Name#TAG) and its counts; addresses
// are left out unless the operator asks for them (log_addresses), and nothing is written to disk by the server itself.
#ifndef B3LOBBY_SERVER_H
#define B3LOBBY_SERVER_H

#include "link_end.h"
#include "online_lobby.h"
#include "player_key.h"

#include <cstdint>
#include <functional>
#include <string>

namespace b3lobby {

struct Options {
    std::uint32_t bind_ip = 0x7F000001u;   // 127.0.0.1 unless the operator chooses an address
    std::uint16_t port = b3native::online::kDefaultLobbyPort;
    std::string name = "b3lobby";          // the server's name (in its answers: the copies log it as Name#TAG)
    unsigned max_players = b3native::online::kMaxPlayerIndex;   // copies at once (each its own index)
    unsigned hellos_per_s = 5, datagrams_per_s = 400;            // per address / endpoint (link_end.h)
    bool log_addresses = false;
    bool verbose = false;                  // every lobby frame (the lobby's own log)
    std::string sim;                       // a simulated bad network on the receiving side (tests)
    std::function<void(const std::string&)> log;   // a line (default: stderr)
};

class Server {
public:
    bool open(const Options& o, const b3native::online::PlayerKey& key);
    std::uint16_t port() const { return link_.port(); }
    // one turn: the link's datagrams in, the lobby's frames out, keepalives and resends, the gone players' leaving
    void step();
    std::size_t players() const { return link_.keyed_peers(); }
    std::size_t sessions() const { return remote_.count(); }
    std::uint64_t dropped() const { return link_.dropped(); }
    const b3native::online::Lobby& lobby() const { return lobby_; }
    // checks (--test-invite): a raw datagram from the link's socket (a friend's invite, as a copy sends it)
    void send_raw(std::uint32_t ip, std::uint16_t port, const std::string& d) { link_.send_raw(b3native::online::Addr::v4(ip, port), d); }

private:
    void say(const std::string& s) const;
    Options opt_;
    b3native::online::PlayerKey key_;
    b3native::online::LinkEnd link_;
    b3native::online::Lobby lobby_;
    b3native::online::RemoteSessions remote_{4, 4 * b3native::online::kMaxPlayerIndex, false};
    b3native::online::RelayHub hub_;   // (pairs that cannot reach each other: their sealed datagrams passed on, per-pair limits)
};

// a log line with its IPv4 addresses (a.b.c.d, with or without :port) as "<address>" (the default logging policy)
std::string without_addresses(const std::string& line);

}  // namespace b3lobby

#endif
