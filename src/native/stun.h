// STUN (RFC 5389): this computer's public address as a server on the internet sees it, for an invite code (online;
// docs/online-plan.md 4.2). Only a Binding request is sent (20 bytes: the type, length 0, the magic cookie and a random
// transaction id); the answer's XOR-MAPPED-ADDRESS (or MAPPED-ADDRESS) is read, after its type, cookie, transaction id
// and source are checked. Asked only when the player makes an invite code (the launcher's ONLINE page), never in the
// background. The servers are well-known free ones (kStunServers); the first that answers is taken.
#ifndef B3NATIVE_STUN_H
#define B3NATIVE_STUN_H

#include "net_addr.h"

#include <cstdint>
#include <string>
#include <vector>

namespace b3native::stun {

struct Server {
    std::string host;      // a name (resolved, IPv4) or a.b.c.d
    std::uint16_t port = 3478;
};
inline const std::vector<Server>& default_servers() {
    static const std::vector<Server> s = {{"stun.l.google.com", 19302}, {"stun.cloudflare.com", 3478}, {"stun1.l.google.com", 19302}};
    return s;
}

struct Result {
    bool ok = false;
    std::uint32_t ip = 0;       // the public address (host order)
    std::uint16_t port = 0;     // the public port of the socket that asked
    std::string server;         // the one that answered ("host:port")
    std::string why;            // all failed: a sentence
};

// a Binding request (the transaction id: 12 bytes) and its answer read; pure, for the tests
std::string binding_request(const std::uint8_t id[12]);
bool parse_binding_response(const std::string& d, const std::uint8_t id[12], std::uint32_t* ip, std::uint16_t* port);
// a name's IPv4 address (getaddrinfo); false when it has none
bool resolve_ipv4(const std::string& host, std::uint32_t* ip);

// IPv6 step (g): the answer's mapped address of either family (XOR-MAPPED-ADDRESS preferred; an IPv6 one XORed with the
// cookie and the transaction id, RFC 5389 15.2), and a name's IPv6 address (the port 0)
bool parse_binding_response(const std::string& d, const std::uint8_t id[12], online::Addr* mapped);
bool resolve_ipv6(const std::string& host, online::Addr* out);
// the servers' IPv6 addresses asked in turn from an IPv6 socket bound to `bind` (:: any): the address this computer is
// seen at over IPv6 (no NAT on IPv6 as a rule: its own; what it confirms is that IPv6 reaches the internet)
struct Result6 {
    bool ok = false;
    online::Addr mapped;
    std::string server, why;
};
Result6 query_v6(const std::vector<Server>& servers, int timeout_ms, const online::Addr& bind = online::Addr());

// netstep7: how this computer's router maps one socket to the internet -- the same socket asked by two servers: the same
// outside address and port for both (1: endpoint-independent, so other players' datagrams can be let in by punching),
// another one per server (2: it depends on the destination, "symmetric": direct races need a relay), or not known (0:
// fewer than two servers answered)
struct Mapping { int kind = 0; std::uint32_t ip2 = 0; std::uint16_t port2 = 0; std::string server2; };
int mapping_kind(std::uint32_t ip1, std::uint16_t port1, std::uint32_t ip2, std::uint16_t port2);
const char* mapping_text(int kind);   // a line for the log / the page

// the servers asked in turn, each up to timeout_ms (two tries), from a UDP socket on local_port (0: any). `mapping`
// (netstep7): after the first answer, the next server that answers is asked from the same socket and compared
Result query(const std::vector<Server>& servers, int timeout_ms, std::uint16_t local_port = 0, Mapping* mapping = nullptr);

}  // namespace b3native::stun

#endif
