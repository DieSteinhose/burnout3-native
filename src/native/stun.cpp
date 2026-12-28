#include "stun.h"

#include "online_link.h"
#include "player_key.h"

#include <array>
#include <chrono>
#include <cstring>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace b3native::stun {

namespace {
constexpr std::uint32_t kCookie = 0x2112A442u;
std::uint16_t be16(const std::string& d, std::size_t o) { return static_cast<std::uint16_t>(static_cast<unsigned char>(d[o]) << 8 | static_cast<unsigned char>(d[o + 1])); }
std::uint32_t be32(const std::string& d, std::size_t o) { return static_cast<std::uint32_t>(be16(d, o)) << 16 | be16(d, o + 2); }
}  // namespace

std::string binding_request(const std::uint8_t id[12]) {
    std::string d;
    d += '\x00'; d += '\x01';   // Binding request
    d += '\x00'; d += '\x00';   // no attributes
    for (int i = 3; i >= 0; --i) d += static_cast<char>(kCookie >> (8 * i));
    d.append(reinterpret_cast<const char*>(id), 12);
    return d;
}

bool parse_binding_response(const std::string& d, const std::uint8_t id[12], std::uint32_t* ip, std::uint16_t* port) {
    online::Addr a;
    if (!parse_binding_response(d, id, &a) || !a.is_v4()) return false;
    if (ip) *ip = a.ip4();
    if (port) *port = a.port;
    return true;
}

bool parse_binding_response(const std::string& d, const std::uint8_t id[12], online::Addr* mapped) {
    if (d.size() < 20 || be16(d, 0) != 0x0101 || be32(d, 4) != kCookie || std::memcmp(d.data() + 8, id, 12) != 0) return false;
    const std::size_t len = be16(d, 2);
    if (len % 4 || 20 + len > d.size()) return false;
    bool got = false, got_xor = false;
    online::Addr m;
    for (std::size_t o = 20; o + 4 <= 20 + len;) {
        const std::uint16_t type = be16(d, o), alen = be16(d, o + 2);
        const std::size_t v = o + 4;
        if (v + alen > 20 + len) return false;
        const unsigned family = alen >= 4 ? static_cast<unsigned char>(d[v + 1]) : 0;
        const bool xored = type == 0x0020;
        if ((xored || type == 0x0001) && !got_xor && ((family == 0x01 && alen >= 8) || (family == 0x02 && alen >= 20))) {
            std::uint16_t p = be16(d, v + 2);
            if (xored) p = static_cast<std::uint16_t>(p ^ (kCookie >> 16));
            online::Addr a;
            if (family == 0x01) {   // IPv4
                std::uint32_t x = be32(d, v + 4);
                if (xored) x ^= kCookie;
                a = online::Addr::v4(x, p);
            } else {                // IPv6 (IPv6 step g): XORed with the cookie and the transaction id
                std::array<std::uint8_t, 16> b{};
                for (std::size_t i = 0; i < 16; ++i) {
                    const std::uint8_t k = i < 4 ? static_cast<std::uint8_t>(kCookie >> (8 * (3 - i))) : id[i - 4];
                    b[i] = static_cast<std::uint8_t>(static_cast<unsigned char>(d[v + 4 + i]) ^ (xored ? k : 0));
                }
                a = online::Addr::v6(b, p);
            }
            m = a;   // (XOR-MAPPED-ADDRESS preferred: the first one taken, a MAPPED-ADDRESS only until one comes)
            got = true;
            got_xor = xored;
        }
        o = v + ((alen + 3u) & ~3u);
    }
    if (!got || m.unspecified() || !m.port) return false;
    if (mapped) *mapped = m;
    return true;
}

bool resolve_ipv4(const std::string& host, std::uint32_t* ip) {
    std::uint16_t p;
    if (online::parse_endpoint(host, 1, ip, &p)) return true;   // (already numbers)
    online::lan_ip();   // (Windows: the socket library started)
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) return false;
    bool ok = false;
    for (addrinfo* r = res; r && !ok; r = r->ai_next)
        if (r->ai_family == AF_INET) {
            *ip = ntohl(reinterpret_cast<const sockaddr_in*>(r->ai_addr)->sin_addr.s_addr);
            ok = *ip != 0;
        }
    freeaddrinfo(res);
    return ok;
}

bool resolve_ipv6(const std::string& host, online::Addr* out) {
    online::Addr a;
    if (online::parse_addr(host, 0, &a) && !a.is_v4()) { a.port = 0; *out = a; return true; }   // (already numbers)
    online::lan_ip();   // (Windows: the socket library started)
    addrinfo hints{};
    hints.ai_family = AF_INET6;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) return false;
    bool ok = false;
    for (addrinfo* r = res; r && !ok; r = r->ai_next)
        if (r->ai_family == AF_INET6) {
            std::array<std::uint8_t, 16> b{};
            std::memcpy(b.data(), &reinterpret_cast<const sockaddr_in6*>(r->ai_addr)->sin6_addr, 16);
            a = online::Addr::v6(b, 0);
            ok = !a.is_v4() && !a.unspecified();   // (not an IPv4-mapped one: that is IPv4)
            if (ok) *out = a;
        }
    freeaddrinfo(res);
    return ok;
}

Result6 query_v6(const std::vector<Server>& servers, int timeout_ms, const online::Addr& bind) {
    Result6 r;
    online::UdpSock s;
    if (!s.open6(0, bind)) { r.why = "No IPv6 socket could be opened (no IPv6 on this computer)."; return r; }
    int resolved = 0;
    for (const Server& sv : servers) {
        online::Addr to;
        if (!resolve_ipv6(sv.host, &to)) continue;
        ++resolved;
        to.port = sv.port;
        std::uint8_t id[12];
        if (!online::secure_random(id, sizeof id)) { r.why = "This computer gave no random numbers."; return r; }
        const std::string req = binding_request(id);
        for (int attempt = 0; attempt < 2; ++attempt) {
            s.send(to, req);
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms / 2);
            while (std::chrono::steady_clock::now() < end) {
                online::Addr from;
                std::string d;
                while (s.recv(&from, &d))
                    if (from == to && parse_binding_response(d, id, &r.mapped) && !r.mapped.is_v4()) {
                        r.ok = true;
                        r.server = online::addr_text(to);
                        return r;
                    }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
    }
    r.why = resolved ? "No public address server answered over IPv6 (STUN)." : "No public address server has an IPv6 address that could be looked up.";
    return r;
}

int mapping_kind(std::uint32_t ip1, std::uint16_t port1, std::uint32_t ip2, std::uint16_t port2) {
    return ip1 == ip2 && port1 == port2 ? 1 : 2;
}
const char* mapping_text(int kind) {
    return kind == 1 ? "the router keeps one outside port for this computer (players can connect directly)"
           : kind == 2 ? "the router gives another outside port for each destination (direct races between players need the relay)"
                       : "the router's mapping is not known (fewer than two servers answered)";
}

Result query(const std::vector<Server>& servers, int timeout_ms, std::uint16_t local_port, Mapping* mapping) {
    Result r;
    online::UdpSock s;
    if (!s.open(local_port, false)) { r.why = "No UDP socket could be opened."; return r; }
    int resolved = 0;
    // one server asked (two tries): its answer's address and port
    const auto ask = [&](const Server& sv, std::uint32_t* out_ip, std::uint16_t* out_port, bool* random_failed) {
        std::uint32_t ip = 0;
        if (!resolve_ipv4(sv.host, &ip)) return false;
        ++resolved;
        std::uint8_t id[12];
        if (!online::secure_random(id, sizeof id)) { *random_failed = true; return false; }
        const std::string req = binding_request(id);
        for (int attempt = 0; attempt < 2; ++attempt) {
            s.send(ip, sv.port, req);
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms / 2);
            while (std::chrono::steady_clock::now() < end) {
                std::uint32_t fi; std::uint16_t fp; std::string d;
                while (s.recv(&fi, &fp, &d))
                    if (fi == ip && fp == sv.port && parse_binding_response(d, id, out_ip, out_port)) return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        return false;
    };
    bool random_failed = false;
    for (std::size_t i = 0; i < servers.size(); ++i) {
        if (!ask(servers[i], &r.ip, &r.port, &random_failed)) {
            if (random_failed) { r.why = "This computer gave no random numbers."; return r; }
            continue;
        }
        r.ok = true;
        r.server = servers[i].host + ":" + std::to_string(servers[i].port);
        if (mapping) {   // netstep7: another server, from the same socket
            *mapping = Mapping{};
            for (std::size_t j = i + 1; j < servers.size(); ++j) {
                const std::string other = servers[j].host + ":" + std::to_string(servers[j].port);
                if (other == r.server) continue;
                std::uint32_t ip2 = 0;
                std::uint16_t port2 = 0;
                if (!ask(servers[j], &ip2, &port2, &random_failed)) continue;
                mapping->kind = mapping_kind(r.ip, r.port, ip2, port2);
                mapping->ip2 = ip2;
                mapping->port2 = port2;
                mapping->server2 = other;
                break;
            }
        }
        return r;
    }
    r.why = resolved ? "No public address server answered (STUN)." : "The public address servers' names could not be looked up: is this computer on the internet?";
    return r;
}

}  // namespace b3native::stun
