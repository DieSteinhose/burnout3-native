// lobby_client.h -- the b3-lobby Worker's client side (services/b3-lobby README "Client spec"), the pure part: the
// announce's and the withdraw's signed bytes, their JSON, a list's games read, base64. A second source of public games
// next to the DHT (docs/online-native.md 4.12): a host's open Anyone game announced, signed with its player key; a list's
// entries only candidates, each probed with the link's signed `w` (PublicFinder) before it counts. Off unless
// B3NATIVE_ONLINE_LOBBY_URL is set (platform_dirtysock.cpp), until the Worker is deployed. No game memory here
// (tests/test_lobby_client.cpp).
#ifndef B3NATIVE_LOBBY_CLIENT_H
#define B3NATIVE_LOBBY_CLIENT_H

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace b3native::online::lobby {

struct Announce {
    std::uint8_t v = 1, compat = 1;
    std::uint16_t port = 0;           // the UDP port the host's link answers on (the router's mapped port, else its own)
    std::uint8_t players = 1, max = 6;
    bool joinable = true;             // the waiting room takes players (kGameOpen)
    std::uint64_t mods = 0;           // the gameplay mod set's hash (0: none: "")
    std::string name;                 // 1..15 printable Latin-1 (the persona name; UTF-8 here, Latin-1 on the wire)
    std::uint16_t number = 0;         // 0..9999
    std::uint64_t ts = 0;             // Unix seconds
    std::array<std::uint8_t, 32> pub{};
};

// the name as Latin-1 bytes, or "" when it is not 1..15 printable Latin-1 characters (no announce then)
std::string latin1_name(const std::string& utf8);
// "b3lobby/1/announce" 0, v, compat, port (be16), players, max, joinable, mods (8 bytes, be), name_len, name (Latin-1),
// number (be16), ts (be64), pub (32): the README's layout ("" when the name is not valid)
std::string announce_bytes(const Announce& a);
// "b3lobby/1/withdraw" 0, v, compat, ts (be64), pub (32)
std::string withdraw_bytes(std::uint8_t v, std::uint8_t compat, std::uint64_t ts, const std::array<std::uint8_t, 32>& pub);
std::string base64(const std::uint8_t* p, std::size_t n);
std::string announce_json(const Announce& a, const std::array<std::uint8_t, 64>& sig);
std::string withdraw_json(std::uint8_t v, std::uint8_t compat, std::uint64_t ts, const std::array<std::uint8_t, 32>& pub,
                          const std::array<std::uint8_t, 64>& sig);

// a list's game: a candidate only (probed before it counts)
struct Listed {
    std::uint32_t ip = 0;             // host order
    std::uint16_t port = 0;
    std::array<std::uint8_t, 32> pub{};
    std::string name;
    std::uint16_t number = 0;
    int players = 0, max = 0;
    std::uint64_t mods = 0;
};
// `{"ttl":150,"games":[{"ip":"81.2.69.160","port":3658,"pub":"<b64>","name":"Ben","number":427,"players":1,"max":6,
// "mods_hash":""},...]}`: its games (entries with a bad address, port or key skipped); false when it is not that shape
bool parse_list(const std::string& json, std::vector<Listed>* out);
// a JSON answer's integer field (`"server_time":1765500000`, `"reannounce":60`), or `def`
long long json_int(const std::string& json, const std::string& field, long long def);
// a JSON answer's string field (`"error":"clock"`), or ""
std::string json_string(const std::string& json, const std::string& field);

}  // namespace b3native::online::lobby

#endif
