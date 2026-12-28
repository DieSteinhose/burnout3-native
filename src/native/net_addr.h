// IPv6 step (a) (the netcode's step 11): one address type for both families. An IPv4 address is kept
// as its IPv4-mapped IPv6 form (::ffff:a.b.c.d), as a dual-stack socket reports it, so one 16-byte value and a port name
// every endpoint the link, the game's datagrams, the DHT and the codes use. Pure (no sockets, no platform headers):
// classes, text (RFC 5952 for IPv6) and parsing, and which local IPv6 address to offer peers (RFC 4941's temporary one
// first). Header only.
#ifndef B3NATIVE_NET_ADDR_H
#define B3NATIVE_NET_ADDR_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace b3native::online {

struct Addr {
    std::array<std::uint8_t, 16> b{};   // network order; IPv4 as ::ffff:a.b.c.d
    std::uint16_t port = 0;
    // (not an aggregate: a brace pair "{ip, port}" left over from the IPv4-only code does not compile -- with the game's
    // -fpermissive it filled the address bytes with a truncated ip instead; Addr::v4(ip, port) says what is meant)
    Addr() = default;

    static Addr v4(std::uint32_t ip, std::uint16_t port) {   // ip in host order
        Addr a;
        a.b[10] = a.b[11] = 0xFF;
        a.b[12] = static_cast<std::uint8_t>(ip >> 24);
        a.b[13] = static_cast<std::uint8_t>(ip >> 16);
        a.b[14] = static_cast<std::uint8_t>(ip >> 8);
        a.b[15] = static_cast<std::uint8_t>(ip);
        a.port = port;
        return a;
    }
    static Addr v6(const std::array<std::uint8_t, 16>& bytes, std::uint16_t port) {
        Addr a;
        a.b = bytes;
        a.port = port;
        return a;
    }
    bool is_v4() const {
        for (int i = 0; i < 10; ++i)
            if (b[i]) return false;
        return b[10] == 0xFF && b[11] == 0xFF;
    }
    std::uint32_t ip4() const {   // host order; 0 for an IPv6 address
        return is_v4() ? std::uint32_t(b[12]) << 24 | std::uint32_t(b[13]) << 16 | std::uint32_t(b[14]) << 8 | b[15] : 0;
    }
    bool unspecified() const {    // 0.0.0.0 or ::
        if (is_v4()) return ip4() == 0;
        for (std::uint8_t x : b)
            if (x) return false;
        return true;
    }
    bool same_host(const Addr& o) const { return b == o.b; }
    bool operator==(const Addr& o) const { return b == o.b && port == o.port; }
    bool operator!=(const Addr& o) const { return !(*this == o); }
    bool operator<(const Addr& o) const { return b != o.b ? b < o.b : port < o.port; }
};
// the same host on another port (port 0: the host alone, as a per-address key)
inline Addr with_port(Addr a, std::uint16_t port) {
    a.port = port;
    return a;
}
struct AddrHash {
    std::size_t operator()(const Addr& a) const {
        std::uint64_t h = 1469598103934665603ull;   // FNV-1a
        for (std::uint8_t x : a.b) h = (h ^ x) * 1099511628211ull;
        h = (h ^ (a.port & 255)) * 1099511628211ull;
        h = (h ^ (a.port >> 8)) * 1099511628211ull;
        return static_cast<std::size_t>(h);
    }
};

enum class AddrKind {
    kUnspecified,   // 0.0.0.0/8, ::
    kLoopback,      // 127/8, ::1
    kPrivate,       // 10/8, 172.16/12, 192.168/16 (a home network's)
    kShared,        // 100.64/10 (a carrier's NAT)
    kLinkLocal,     // 169.254/16, fe80::/10 (needs a scope: never used)
    kUla,           // fc00::/7 (an IPv6 home network's own, not routed)
    kTeredo,        // 2001::/32 (a tunnel: deprecated, unreliable; Windows still makes one)
    k6to4,          // 2002::/16 (a tunnel: the same)
    kDoc,           // documentation and benchmark ranges (192.0.2/24, 198.51.100/24, 203.0.113/24, 198.18/15, 2001:db8::/32)
    kMulticast,     // 224/4, ff00::/8
    kReserved,      // 240/4 and broadcast, 192.0.0/24, ::/8 others, anything outside 2000::/3 not named above
    kPublic,        // a global unicast address
};

inline AddrKind v4_kind(std::uint32_t ip) {
    const unsigned a = ip >> 24, b = ip >> 16 & 255, c = ip >> 8 & 255;
    if (a == 0) return AddrKind::kUnspecified;
    if (a == 127) return AddrKind::kLoopback;
    if (a == 10 || (a == 172 && (b & 0xF0) == 16) || (a == 192 && b == 168)) return AddrKind::kPrivate;
    if (a == 100 && (b & 0xC0) == 64) return AddrKind::kShared;
    if (a == 169 && b == 254) return AddrKind::kLinkLocal;
    if ((a == 192 && b == 0 && c == 2) || (a == 198 && b == 51 && c == 100) || (a == 203 && b == 0 && c == 113) ||
        (a == 198 && (b & 0xFE) == 18))
        return AddrKind::kDoc;
    if (a >= 224 && a < 240) return AddrKind::kMulticast;
    if (a >= 240 || (a == 192 && b == 0 && c == 0)) return AddrKind::kReserved;
    return AddrKind::kPublic;
}
inline AddrKind addr_kind(const Addr& x) {
    if (x.is_v4()) return v4_kind(x.ip4());
    const auto& b = x.b;
    if (x.unspecified()) return AddrKind::kUnspecified;
    bool loop = b[15] == 1;
    for (int i = 0; i < 15; ++i) loop = loop && b[i] == 0;
    if (loop) return AddrKind::kLoopback;
    if (b[0] == 0xFF) return AddrKind::kMulticast;
    if (b[0] == 0xFE && (b[1] & 0xC0) == 0x80) return AddrKind::kLinkLocal;
    if ((b[0] & 0xFE) == 0xFC) return AddrKind::kUla;
    if ((b[0] & 0xE0) != 0x20) return AddrKind::kReserved;   // (outside 2000::/3)
    if (b[0] == 0x20 && b[1] == 0x01 && b[2] == 0x0D && b[3] == 0xB8) return AddrKind::kDoc;
    if (b[0] == 0x20 && b[1] == 0x01 && b[2] == 0 && b[3] == 0) return AddrKind::kTeredo;
    if (b[0] == 0x20 && b[1] == 0x02) return AddrKind::k6to4;
    return AddrKind::kPublic;
}
// the DHT's rule (dht::public_unicast): a public unicast address; `allow_private` (checks only: a local stand-in DHT on
// one machine) takes any IPv4 below 224 except 0/8, and IPv6 loopback and ULA
inline bool v4_public_unicast(std::uint32_t ip, bool allow_private) {
    const unsigned a = ip >> 24;
    if (allow_private && a != 0 && a < 224) return true;
    return v4_kind(ip) == AddrKind::kPublic;
}
inline bool public_unicast(const Addr& x, bool allow_private = false) {
    if (x.is_v4()) return v4_public_unicast(x.ip4(), allow_private);
    const AddrKind k = addr_kind(x);
    return k == AddrKind::kPublic || (allow_private && (k == AddrKind::kLoopback || k == AddrKind::kUla));
}

// who may be given a local address as a candidate (the privacy rule, netstep7; IPv6: 2026-12-14): a public
// one anyone in the room; a home network's (IPv4 private or carrier-shared, IPv6 ULA) only a peer behind the same router
// (the same public address); link-local, tunnels (Teredo, 6to4), loopback and the rest nobody
enum class Reach { kNobody, kSameRouter, kAnyone };
inline Reach candidate_reach(const Addr& x) {
    switch (addr_kind(x)) {
    case AddrKind::kPublic: return Reach::kAnyone;
    case AddrKind::kPrivate:
    case AddrKind::kShared:
    case AddrKind::kUla: return Reach::kSameRouter;
    default: return Reach::kNobody;
    }
}

// a local IPv6 address as the system lists it: RFC 4941's temporary (privacy) addresses change daily and carry nothing of
// the machine; the stable one may carry its network card's MAC (EUI-64) and stays for months
struct LocalV6 {
    Addr addr;
    bool temporary = false;
    bool deprecated = false;   // (its preferred lifetime over: kept for old connections, not for new ones)
};
// the IPv6 address to offer peers: a public one, not deprecated, a temporary one first; the first listed on a tie. false
// when there is none (a machine with only link-local, ULA or tunnel addresses has no IPv6 to offer)
inline bool pick_v6_candidate(const std::vector<LocalV6>& list, Addr* out) {
    const LocalV6* best = nullptr;
    for (const LocalV6& l : list) {
        if (l.deprecated || l.addr.is_v4() || addr_kind(l.addr) != AddrKind::kPublic) continue;
        if (!best || (l.temporary && !best->temporary)) best = &l;
    }
    if (best && out) *out = best->addr;
    return best != nullptr;
}

namespace net_addr_detail {
inline std::string v4_text(std::uint32_t ip) {
    return std::to_string(ip >> 24) + "." + std::to_string(ip >> 16 & 255) + "." + std::to_string(ip >> 8 & 255) + "." +
           std::to_string(ip & 255);
}
inline std::string v6_text(const std::array<std::uint8_t, 16>& b) {   // RFC 5952
    unsigned g[8];
    for (int i = 0; i < 8; ++i) g[i] = unsigned(b[2 * i]) << 8 | b[2 * i + 1];
    int best = -1, best_len = 0;
    for (int i = 0; i < 8;) {   // the longest run of zero groups (two or more; the first on a tie)
        if (g[i]) { ++i; continue; }
        int j = i;
        while (j < 8 && !g[j]) ++j;
        if (j - i > best_len && j - i >= 2) { best = i; best_len = j - i; }
        i = j;
    }
    std::string s;
    char h[8];
    for (int i = 0; i < 8; ++i) {
        if (i == best) {
            s += "::";
            i += best_len - 1;
            continue;
        }
        if (!s.empty() && s.back() != ':') s += ':';
        std::snprintf(h, sizeof h, "%x", g[i]);
        s += h;
    }
    return s;
}
inline int hexv(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
inline bool parse_v4(const std::string& s, std::uint32_t* ip) {   // exactly a.b.c.d, each 0-255, no leading +/-, 1-3 digits
    std::uint32_t v = 0;
    std::size_t i = 0;
    for (int part = 0; part < 4; ++part) {
        if (part) {
            if (i >= s.size() || s[i] != '.') return false;
            ++i;
        }
        unsigned n = 0, d = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9' && d < 4) { n = n * 10 + unsigned(s[i] - '0'); ++i; ++d; }
        if (d == 0 || d > 3 || n > 255) return false;
        v = v << 8 | n;
    }
    if (i != s.size()) return false;
    *ip = v;
    return true;
}
inline bool parse_v6(const std::string& s, std::array<std::uint8_t, 16>* out) {   // RFC 4291 text, a trailing a.b.c.d allowed
    std::vector<unsigned> head, tail;
    bool gap = false;
    std::size_t i = 0;
    if (s.compare(0, 2, "::") == 0) { gap = true; i = 2; }
    else if (!s.empty() && s[0] == ':') return false;
    bool v4_tail = false;
    std::uint32_t v4 = 0;
    while (i < s.size()) {
        std::size_t j = i;
        while (j < s.size() && s[j] != ':') ++j;
        const std::string part = s.substr(i, j - i);
        if (part.empty()) return false;
        auto& groups = gap ? tail : head;
        if (part.find('.') != std::string::npos) {   // (the last part only)
            if (j != s.size() || !parse_v4(part, &v4)) return false;
            v4_tail = true;
        } else {
            if (part.size() > 4) return false;
            unsigned v = 0;
            for (char c : part) {
                const int h = hexv(c);
                if (h < 0) return false;
                v = v << 4 | unsigned(h);
            }
            groups.push_back(v);
        }
        if (j == s.size()) break;
        if (s.compare(j, 2, "::") == 0) {
            if (gap) return false;
            gap = true;
            i = j + 2;
            if (i == s.size()) break;
        } else {
            i = j + 1;
            if (i == s.size()) return false;   // (a trailing single ':')
        }
    }
    if (v4_tail) {
        auto& groups = gap ? tail : head;
        groups.push_back(v4 >> 16);
        groups.push_back(v4 & 0xFFFF);
    }
    const std::size_t n = head.size() + tail.size();
    if (gap ? n > 7 : n != 8) return false;
    std::array<unsigned, 8> g{};
    for (std::size_t k = 0; k < head.size(); ++k) g[k] = head[k];
    for (std::size_t k = 0; k < tail.size(); ++k) g[8 - tail.size() + k] = tail[k];
    for (int k = 0; k < 8; ++k) {
        (*out)[2 * k] = static_cast<std::uint8_t>(g[k] >> 8);
        (*out)[2 * k + 1] = static_cast<std::uint8_t>(g[k]);
    }
    return true;
}
inline bool parse_port(const std::string& s, std::uint16_t* port) {   // 1-65535, digits only
    if (s.empty() || s.size() > 5) return false;
    unsigned v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + unsigned(c - '0');
    }
    if (v == 0 || v > 65535) return false;
    *port = static_cast<std::uint16_t>(v);
    return true;
}
}  // namespace net_addr_detail

// "a.b.c.d:port" or "[v6]:port" (RFC 5952: lower case, the longest zero run as ::); the address alone when port is 0
inline std::string addr_text(const Addr& x) {
    namespace d = net_addr_detail;
    if (x.is_v4()) return d::v4_text(x.ip4()) + (x.port ? ":" + std::to_string(x.port) : std::string());
    return x.port ? "[" + d::v6_text(x.b) + "]:" + std::to_string(x.port) : d::v6_text(x.b);
}
// for logs (as shorten_ips): IPv4 "a.b.x.x:port", IPv6 its first two groups "[2001:db8:…]:port" (the rest may name the
// machine)
inline std::string addr_short(const Addr& x) {
    if (x.is_v4()) {
        const std::uint32_t ip = x.ip4();
        return std::to_string(ip >> 24) + "." + std::to_string(ip >> 16 & 255) + ".x.x" + (x.port ? ":" + std::to_string(x.port) : std::string());
    }
    char h[24];
    std::snprintf(h, sizeof h, "%x:%x:", unsigned(x.b[0]) << 8 | x.b[1], unsigned(x.b[2]) << 8 | x.b[3]);
    const std::string a = std::string(h) + "\xE2\x80\xA6";   // (…)
    return x.port ? "[" + a + "]:" + std::to_string(x.port) : a;
}
// what a field, a setting or an environment variable holds: "a.b.c.d[:port]", "[v6][:port]" or a bare v6 (no port);
// default_port when none is given (0: none needed). An IPv4-mapped v6 is read as its IPv4 address
inline bool parse_addr(const std::string& text, std::uint16_t default_port, Addr* out) {
    namespace d = net_addr_detail;
    std::string host = text;
    std::uint16_t port = default_port;
    std::array<std::uint8_t, 16> b6{};
    std::uint32_t ip = 0;
    Addr r;
    if (!text.empty() && text[0] == '[') {
        const std::size_t close = text.find(']');
        if (close == std::string::npos) return false;
        host = text.substr(1, close - 1);
        const std::string rest = text.substr(close + 1);
        if (!rest.empty() && (rest[0] != ':' || !d::parse_port(rest.substr(1), &port))) return false;
        if (!d::parse_v6(host, &b6)) return false;
        r = Addr::v6(b6, port);
    } else if (text.find(':') != text.rfind(':')) {   // (two colons or more: a bare v6)
        if (!d::parse_v6(text, &b6)) return false;
        r = Addr::v6(b6, port);
    } else {
        const std::size_t c = text.find(':');
        if (c != std::string::npos) {
            host = text.substr(0, c);
            if (!d::parse_port(text.substr(c + 1), &port)) return false;
        }
        if (!d::parse_v4(host, &ip)) return false;
        r = Addr::v4(ip, port);
    }
    if (out) *out = r;
    return true;
}

}  // namespace b3native::online

template <> struct std::hash<b3native::online::Addr> : b3native::online::AddrHash {};

#endif
