#include "online_link.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>   // (finding 10: GetAdaptersAddresses)
#include <objbase.h>    // (test 6: lan_profile_text -- the network's profile and the firewall, read only)
#include <oleauto.h>
#include <netlistmgr.h>
#include <netfw.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>   // (test 6: lan_broadcasts)
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace b3native::online {

namespace {
#ifdef _WIN32
struct WsaInit { WsaInit() { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); } };
void wsa() { static WsaInit w; (void)w; }
#else
void wsa() {}
#endif
}  // namespace

UdpSock::~UdpSock() { close(); }
void UdpSock::close() {
    if (fd_ < 0) return;
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(fd_));
#else
    ::close(static_cast<int>(fd_));
#endif
    fd_ = -1;
    port_ = 0;
    send_failing_ = false;
    v6_ = false;
}

bool UdpSock::set_broadcast() {
    if (fd_ < 0) return false;
#ifdef _WIN32
    BOOL on = TRUE;
    return setsockopt(static_cast<SOCKET>(fd_), SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof on) == 0;
#else
    int on = 1;
    return setsockopt(static_cast<int>(fd_), SOL_SOCKET, SO_BROADCAST, &on, sizeof on) == 0;
#endif
}

bool UdpSock::open(std::uint16_t port, bool loopback_only) { return open_at(port, loopback_only ? INADDR_LOOPBACK : INADDR_ANY); }
bool UdpSock::open_at(std::uint16_t port, std::uint32_t bind_ip) {
    wsa();
    const auto s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
    if (s == INVALID_SOCKET) return false;
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    BOOL off = FALSE;
    DWORD got = 0;
    WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12) /* SIO_UDP_CONNRESET */, &off, sizeof off, nullptr, 0, &got, nullptr, nullptr);
    BOOL excl = TRUE;   // (a port of ours: never shared with a program that binds it with SO_REUSEADDR)
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&excl), sizeof excl);
#else
    if (s < 0) return false;
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    fcntl(s, F_SETFD, FD_CLOEXEC);   // (twoplayer: a restart -- execv, relaunch.h -- binds the same port again)
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(bind_ip);
    if (::bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
#ifdef _WIN32
        closesocket(s);
#else
        ::close(s);
#endif
        return false;
    }
    socklen_t l = sizeof a;
    getsockname(s, reinterpret_cast<sockaddr*>(&a), &l);
    port_ = ntohs(a.sin_port);
    fd_ = static_cast<long long>(s);
    return true;
}

namespace {
std::atomic<bool> g_lan_blocked{false};
}  // namespace
bool lan_sends_blocked() { return g_lan_blocked.load(); }
// (the test 6: a Mac's every send to a copy on its own network failed "No route to host" while its internet sends
// worked -- macOS's Local Network permission, not given to what started the game): a send to a private address that
// fails so is said once, in words a player can act on; lan_sends_blocked() for the UI
void note_lan_unreachable(std::uint32_t ip, int err) {
#ifdef _WIN32
    (void)ip; (void)err;
#else
    const bool lan = (ip >> 24) == 10 || ((ip >> 24) == 172 && (ip >> 16 & 255) >= 16 && (ip >> 16 & 255) < 32) || ((ip >> 24) == 192 && (ip >> 16 & 255) == 168);
    if (!lan || err != EHOSTUNREACH || g_lan_blocked.exchange(true)) return;
#ifdef __APPLE__
    std::fprintf(stderr, "[online-host] udp: this computer may not reach others on its own network: macOS may be blocking local network access "
                         "for the game (System Settings > Privacy & Security > Local Network: allow it, or the app that started it)\n");
#else
    std::fprintf(stderr, "[online-host] udp: this computer cannot reach others on its own network (no route to a local address)\n");
#endif
#endif
}

bool UdpSock::send(std::uint32_t ip, std::uint16_t port, const std::string& data) {
    if (fd_ < 0) return false;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(ip);
    const bool ok = ::sendto(static_cast<decltype(::socket(0, 0, 0))>(fd_), data.data(), static_cast<int>(data.size()), 0, reinterpret_cast<const sockaddr*>(&a), sizeof a) >= 0;
#ifdef _WIN32
    const int err = ok ? 0 : WSAGetLastError();
#else
    const int err = ok ? 0 : errno;   // (taken at once: the log's calls may change errno)
#endif
    // netstep7 (the hotspot report: a socket bound to an address the computer no longer had failed every send, silently):
    // the first failure said with its error, and the first send that works again
    if (!ok && !send_failing_) {
#ifdef _WIN32
        std::fprintf(stderr, "[online-host] udp: a send from port %u to %s failed (WSA error %d); further failures not said\n", unsigned(port_),
                     addr_short(Addr::v4(ip, port)).c_str(), err);
#else
        std::fprintf(stderr, "[online-host] udp: a send from port %u to %s failed (%s); further failures not said\n", unsigned(port_),
                     addr_short(Addr::v4(ip, port)).c_str(), std::strerror(err));   // (review: where to: which network it was)
#endif
        send_failing_ = true;
    } else if (ok && send_failing_) {
        std::fprintf(stderr, "[online-host] udp: sends from port %u work again\n", unsigned(port_));
        send_failing_ = false;
    }
    if (!ok) note_lan_unreachable(ip, err);
    return ok;
}

bool UdpSock::recv(std::uint32_t* ip, std::uint16_t* port, std::string* data) {
    if (fd_ < 0) return false;
    char buf[65536];
    sockaddr_in from{};
    socklen_t fl = sizeof from;
    const auto n = ::recvfrom(static_cast<decltype(::socket(0, 0, 0))>(fd_), buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &fl);
    if (n < 0) return false;
    if (ip) *ip = ntohl(from.sin_addr.s_addr);
    if (port) *port = ntohs(from.sin_port);
    if (data) data->assign(buf, static_cast<std::size_t>(n));
    return true;
}

namespace {
#ifdef _WIN32
using SockT = SOCKET;
void close_sock(SockT s) { closesocket(s); }
#else
using SockT = int;
void close_sock(SockT s) { ::close(s); }
#endif
}  // namespace

bool UdpSock::open6(std::uint16_t port, const Addr& bind) {
    wsa();
    const auto s = ::socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
    if (s == INVALID_SOCKET) return false;
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    BOOL off = FALSE;
    DWORD got = 0;
    WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12) /* SIO_UDP_CONNRESET */, &off, sizeof off, nullptr, 0, &got, nullptr, nullptr);
    BOOL excl = TRUE;   // (a port of ours: never shared with a program that binds it with SO_REUSEADDR)
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&excl), sizeof excl);
    DWORD only = 1;
#else
    if (s < 0) return false;
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    fcntl(s, F_SETFD, FD_CLOEXEC);   // (twoplayer: a restart -- execv, relaunch.h -- binds the same port again)
    int only = 1;
#endif
    // (set on every system: Windows has it on by default, Linux and macOS off)
    if (setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&only), sizeof only) != 0) {
        close_sock(s);
        return false;
    }
    sockaddr_in6 a{};
    a.sin6_family = AF_INET6;
    a.sin6_port = htons(port);
    if (!bind.is_v4()) std::memcpy(&a.sin6_addr, bind.b.data(), 16);
    if (::bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
        close_sock(s);
        return false;
    }
    socklen_t l = sizeof a;
    getsockname(s, reinterpret_cast<sockaddr*>(&a), &l);
    port_ = ntohs(a.sin6_port);
    fd_ = static_cast<long long>(s);
    v6_ = true;
    return true;
}

bool UdpSock::send(const Addr& to, const std::string& data) {
    if (fd_ < 0 || to.is_v4() == v6_) return false;
    if (!v6_) return send(to.ip4(), to.port, data);
    sockaddr_in6 a{};
    a.sin6_family = AF_INET6;
    a.sin6_port = htons(to.port);
    std::memcpy(&a.sin6_addr, to.b.data(), 16);
    return send_raw(&a, static_cast<int>(sizeof a), data);
}

bool UdpSock::send_raw(const void* sa, int sa_len, const std::string& data) {
    const bool ok = ::sendto(static_cast<SockT>(fd_), data.data(), static_cast<int>(data.size()), 0, static_cast<const sockaddr*>(sa),
                             static_cast<socklen_t>(sa_len)) >= 0;
    if (!ok && !send_failing_) {
#ifdef _WIN32
        std::fprintf(stderr, "[online-host] udp: a send from port %u (IPv6) failed (WSA error %d); further failures not said\n", unsigned(port_), WSAGetLastError());
#else
        std::fprintf(stderr, "[online-host] udp: a send from port %u (IPv6) failed (%s); further failures not said\n", unsigned(port_), std::strerror(errno));
#endif
        send_failing_ = true;
    } else if (ok && send_failing_) {
        std::fprintf(stderr, "[online-host] udp: sends from port %u (IPv6) work again\n", unsigned(port_));
        send_failing_ = false;
    }
    return ok;
}

bool UdpSock::recv(Addr* from, std::string* data) {
    if (fd_ < 0) return false;
    if (!v6_) {
        std::uint32_t ip = 0;
        std::uint16_t port = 0;
        if (!recv(&ip, &port, data)) return false;
        if (from) *from = Addr::v4(ip, port);
        return true;
    }
    char buf[65536];
    sockaddr_in6 a{};
    socklen_t fl = sizeof a;
    const auto n = ::recvfrom(static_cast<SockT>(fd_), buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&a), &fl);
    if (n < 0) return false;
    if (from) {
        std::array<std::uint8_t, 16> b{};
        std::memcpy(b.data(), &a.sin6_addr, 16);
        *from = Addr::v6(b, ntohs(a.sin6_port));
    }
    if (data) data->assign(buf, static_cast<std::size_t>(n));
    return true;
}

bool LinkSocks::open(std::uint16_t port, std::uint32_t bind_v4, bool want_v6, const Addr& bind_v6) {
    close();
    if (!v4_.open_at(port, bind_v4)) return false;
    bound6_ = Addr();
    if (want_v6 && !v6_.open6(v4_.port(), bind_v6))
        std::fprintf(stderr, "[online-host] link: no IPv6 socket on port %u (IPv4 only)\n", unsigned(v4_.port()));
    else if (want_v6 && !bind_v6.unspecified())
        bound6_ = with_port(bind_v6, v6_.port());   // (finding 10, the review's check: the address offered is this one)
    return true;
}

bool LinkSocks::rebind_v6(const Addr& bind) {
    v6_.close();
    bound6_ = Addr();
    if (!v4_.is_open() || bind.unspecified() || !v6_.open6(v4_.port(), bind)) return false;
    bound6_ = with_port(bind, v6_.port());
    return true;
}

V6Bound check_bound_v6(const Addr& bound, const std::vector<LocalV6>& list, const Addr& pick, Addr* to) {
    const Addr b = with_port(bound, 0), p = with_port(pick, 0);
    const auto move = [&] { if (to) *to = p; return V6Bound::kMove; };
    if (b.unspecified()) return p.unspecified() ? V6Bound::kKeep : move();
    if (list.empty()) return !p.unspecified() && p != b ? move() : V6Bound::kKeep;   // (a system that lists none: its pick)
    const LocalV6* at = nullptr;
    for (const LocalV6& l : list) if (with_port(l.addr, 0) == b) at = &l;
    if (!at) return p.unspecified() ? V6Bound::kGone : move();
    if (at->deprecated && !p.unspecified() && p != b) return move();
    return V6Bound::kKeep;
}

bool LinkSocks::recv(Addr* from, std::string* data) {
    UdpSock* order[2] = {&v4_, &v6_};
    if (v6_first_) std::swap(order[0], order[1]);
    v6_first_ = !v6_first_;
    for (UdpSock* s : order)
        if (s->is_open() && s->recv(from, data)) return true;
    return false;
}

bool LinkSocks::wait(int ms) const {
    if (!v6_.is_open()) return v4_.wait(ms);
    if (!v4_.is_open()) return v6_.wait(ms);
#ifdef _WIN32
    WSAPOLLFD p[2]{};
    p[0].fd = static_cast<SOCKET>(v4_.fd_);
    p[0].events = POLLRDNORM;
    p[1].fd = static_cast<SOCKET>(v6_.fd_);
    p[1].events = POLLRDNORM;
    return WSAPoll(p, 2, ms) > 0;
#else
    pollfd p[2] = {{static_cast<int>(v4_.fd_), POLLIN, 0}, {static_cast<int>(v6_.fd_), POLLIN, 0}};
    return ::poll(p, 2, ms) > 0;
#endif
}

bool UdpSock::wait(int ms) const {
    if (fd_ < 0) return false;
#ifdef _WIN32
    WSAPOLLFD p{};
    p.fd = static_cast<SOCKET>(fd_);
    p.events = POLLRDNORM;
    return WSAPoll(&p, 1, ms) > 0;
#else
    pollfd p{static_cast<int>(fd_), POLLIN, 0};
    return ::poll(&p, 1, ms) > 0;
#endif
}

bool parse_endpoint(const std::string& text, std::uint16_t def, std::uint32_t* ip, std::uint16_t* port) {
    std::string host = text;
    std::uint16_t p = def;
    const std::size_t c = text.rfind(':');
    if (c != std::string::npos) {
        host = text.substr(0, c);
        const long v = std::strtol(text.c_str() + c + 1, nullptr, 10);
        if (v <= 0 || v > 65535) return false;
        p = static_cast<std::uint16_t>(v);
    }
    unsigned a, b, cc, d;
    char tail;
    if (std::sscanf(host.c_str(), "%u.%u.%u.%u%c", &a, &b, &cc, &d, &tail) != 4 || a > 255 || b > 255 || cc > 255 || d > 255) return false;
    if (ip) *ip = a << 24 | b << 16 | cc << 8 | d;
    if (port) *port = p;
    return true;
}

namespace {
const char* env(const char* n) { const char* v = std::getenv(n); return v && *v ? v : nullptr; }
}  // namespace
int bind_change(const char* cur, std::uint32_t lan, std::string* next) {
    if (!lan) return 0;   // (no network now: the last kept)
    char b[32];
    std::snprintf(b, sizeof b, "%u.%u.%u.%u", lan >> 24, lan >> 16 & 255, lan >> 8 & 255, lan & 255);
    if (cur && std::strcmp(cur, b) == 0) return 0;
    if (next) *next = b;
    return cur && *cur ? 2 : 1;
}
std::uint16_t lobby_port() {
    if (const char* p = env("B3NATIVE_ONLINE_PORT")) { const long v = std::strtol(p, nullptr, 10); if (v > 0 && v < 65535) return static_cast<std::uint16_t>(v); }
    if (env("B3NATIVE_ONLINE_JOIN")) return join_addr().port;
    return kDefaultLobbyPort;
}
bool joining() { return env("B3NATIVE_ONLINE_JOIN") != nullptr; }
// IPv6 step f2 (the live check: a host the DHT found at its IPv6 address was dialled at 127.0.0.1 -- the join was read
// as IPv4 only): the join's host, "a.b.c.d[:port]" or "[v6][:port]" (the lobby's default port when none); 127.0.0.1 on
// the default port when it does not read
Addr join_addr() {
    Addr a;
    if (const char* j = env("B3NATIVE_ONLINE_JOIN"); j && parse_addr(j, kDefaultLobbyPort, &a) && !a.unspecified()) return a;
    return Addr::v4(0x7F000001u, kDefaultLobbyPort);
}
std::uint32_t join_ip() { return join_addr().ip4(); }   // (0 for an IPv6 host)
// the host's link port: the join's own (B3NATIVE_ONLINE_JOIN host:port), whatever this copy binds (a check's
// B3NATIVE_ONLINE_PORT on the joiner made it dial its own port number at the host's address: no hello arrived)
std::uint16_t join_port() {
    if (env("B3NATIVE_ONLINE_JOIN")) return join_addr().port;
    return lobby_port();
}
namespace {
int g_given_index = -1;   // M8: from the host's answer
void (*g_index_hook)() = nullptr;
}  // namespace
void set_index_hook(void (*hook)()) { g_index_hook = hook; }
void index_hook_now() { if (g_index_hook) g_index_hook(); }
namespace { bool g_game_port_failed_flag = false; }
bool game_port_failed() { return g_game_port_failed_flag; }
void set_game_port_failed(bool failed) { g_game_port_failed_flag = failed; }
namespace {
bool g_online_on = false, g_in_section = false;
void (*g_leave_hook)() = nullptr;
}  // namespace
void set_online_on() { g_online_on = true; g_in_section = true; }
bool online_on() { return g_online_on; }
void set_in_online_section(bool in) { g_in_section = in; }
bool in_online_section() { return g_in_section; }
void set_leave_hook(void (*hook)()) { g_leave_hook = hook; }
std::string shorten_ips(const std::string& s) {
    std::string out;
    std::size_t i = 0;
    auto digits = [&](std::size_t at, std::size_t* end) {   // 1-3 digits at `at`
        std::size_t e = at;
        while (e < s.size() && e - at < 3 && s[e] >= '0' && s[e] <= '9') ++e;
        *end = e;
        return e > at;
    };
    while (i < s.size()) {
        // (IPv6 step f2: a bracketed IPv6 address, "[v6]" as an endpoint's text has it, kept to its first two groups as
        // addr_short does -- the rest may name the machine)
        if (s[i] == '[') {
            const std::size_t close = s.find(']', i);
            Addr a;
            if (close != std::string::npos && close - i <= 48 && parse_addr(s.substr(i + 1, close - i - 1), 0, &a) && !a.is_v4()) {
                out += "[" + addr_short(a) + "]";
                i = close + 1;
                continue;
            }
        }
        std::size_t e1, e2, e3, e4;
        const bool start = i == 0 || (!(s[i - 1] >= '0' && s[i - 1] <= '9') && s[i - 1] != '.');
        if (start && digits(i, &e1) && e1 < s.size() && s[e1] == '.' && digits(e1 + 1, &e2) && e2 < s.size() && s[e2] == '.' &&
            digits(e2 + 1, &e3) && e3 < s.size() && s[e3] == '.' && digits(e3 + 1, &e4) && (e4 >= s.size() || !(s[e4] >= '0' && s[e4] <= '9'))) {
            out += s.substr(i, e2 - i) + ".x.x";
            i = e4;
            continue;
        }
        out += s[i++];
    }
    return out;
}
namespace {
std::string (*g_code_fn)(bool*) = nullptr;
}  // namespace
void set_invite_code_source(std::string (*fn)(bool* internet)) { g_code_fn = fn; }
std::string my_invite_code(bool* internet) {
    if (internet) *internet = false;
    return g_code_fn ? g_code_fn(internet) : std::string();
}
void run_leave_hook() { if (g_leave_hook) g_leave_hook(); }
namespace {
void (*g_new_address_hook)() = nullptr;
}  // namespace
void set_new_address_hook(void (*hook)()) { g_new_address_hook = hook; }
void run_new_address_hook() { if (g_new_address_hook) g_new_address_hook(); }
void reset_player_index() { g_given_index = -1; }
void set_player_index(unsigned index) {
    if (index > kMaxPlayerIndex) return;
    g_given_index = static_cast<int>(index);
    if (g_index_hook) g_index_hook();
}
unsigned player_index() {
    // (the test 6: the index the host gave counts only while joining -- a copy that joined, then hosted in the same
    // run, hosted as player 1: its game socket on the wrong port, the joiners' race never started)
    if (g_given_index >= 0 && joining()) return static_cast<unsigned>(g_given_index);
    if (const char* i = env("B3NATIVE_ONLINE_INDEX")) { const long v = std::strtol(i, nullptr, 10); if (v >= 0 && v <= static_cast<long>(kMaxPlayerIndex)) return static_cast<unsigned>(v); }
    return joining() ? 1u : 0u;
}
std::uint32_t virtual_address(unsigned index) { return 0xC0A80000u | (10u + index); }
int virtual_index(std::uint32_t addr) {
    if ((addr & 0xFFFFFF00u) != 0xC0A80000u) return -1;
    const unsigned low = addr & 0xFF;
    return low >= 10 && low <= 10 + kMaxPlayerIndex ? static_cast<int>(low - 10) : -1;
}
std::uint16_t game_port(unsigned index) { return static_cast<std::uint16_t>(lobby_port() + 1 + index); }
std::uint32_t bind_ip() {
    std::uint32_t ip = 0x7F000001u; std::uint16_t port;
    if (const char* b = env("B3NATIVE_ONLINE_BIND")) if (!parse_endpoint(b, 1, &ip, &port)) ip = 0x7F000001u;
    return ip;
}
std::uint32_t lan_ip() {
    wsa();
    const auto s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
    if (s == INVALID_SOCKET) return 0;
#else
    if (s < 0) return 0;
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(9);
    a.sin_addr.s_addr = htonl(0xC0000201u);   // 192.0.2.1 (TEST-NET-1): only the route is looked up, no packet is sent
    std::uint32_t ip = 0;
    if (::connect(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0) {
        sockaddr_in me{};
        socklen_t l = sizeof me;
        if (getsockname(s, reinterpret_cast<sockaddr*>(&me), &l) == 0) ip = ntohl(me.sin_addr.s_addr);
    }
#ifdef _WIN32
    closesocket(s);
#else
    ::close(s);
#endif
    return ip;
}
std::uint32_t directed_broadcast(std::uint32_t ip, unsigned prefix) {
    if (prefix >= 32) return ip;
    const std::uint32_t host = prefix == 0 ? 0xFFFFFFFFu : (0xFFFFFFFFu >> prefix);
    return ip | host;
}
bool private_v4(std::uint32_t ip) {
    const unsigned a = ip >> 24, b = ip >> 16 & 255;
    return a == 10 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168);
}
bool share_lan_with(const Addr& host, std::initializer_list<Addr> own) {
    if (!host.is_v4()) return false;
    const std::uint32_t ip = host.ip4();
    if (private_v4(ip) || ip >> 24 == 127) return true;
    for (const Addr& o : own)
        if (o.is_v4() && o.ip4() == ip) return true;
    return false;
}
std::vector<std::uint32_t> lan_broadcasts() {
    std::vector<std::uint32_t> v;
    for (const LanNet& n : lan_networks()) {
        if (!private_v4(n.ip) || n.prefix < 8 || n.prefix > 30) continue;   // (a /31 or /32 has no broadcast to ask on)
        const std::uint32_t b = directed_broadcast(n.ip, n.prefix);
        if (std::find(v.begin(), v.end(), b) == v.end() && v.size() < 8) v.push_back(b);
    }
    return v;
}
std::vector<LanNet> lan_networks() {
    std::vector<LanNet> v;
    auto add = [&](std::uint32_t ip, unsigned prefix, std::string name) {
        if (v.size() < 16) v.push_back(LanNet{ip, prefix, std::move(name)});
    };
#if defined(_WIN32)
    wsa();
    ULONG len = 16 * 1024;
    std::vector<unsigned char> buf;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int tries = 0; tries < 3 && rc == ERROR_BUFFER_OVERFLOW; ++tries) {
        buf.resize(len);
        rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                  reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &len);
    }
    if (rc != NO_ERROR) return v;
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
            std::string name;
            if (a->FriendlyName) {
                char b[256] = {};
                WideCharToMultiByte(CP_UTF8, 0, a->FriendlyName, -1, b, static_cast<int>(sizeof b) - 1, nullptr, nullptr);
                name = b;
            }
            add(ntohl(reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr)->sin_addr.s_addr), u->OnLinkPrefixLength, name);
        }
    }
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return v;
    for (ifaddrs* i = list; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !i->ifa_netmask) continue;
        if (!(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_BROADCAST)) continue;
        const std::uint32_t ip = ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_addr)->sin_addr.s_addr);
        const std::uint32_t mask = ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_netmask)->sin_addr.s_addr);
        unsigned prefix = 0;
        for (std::uint32_t m = mask; m & 0x80000000u; m <<= 1) ++prefix;
        add(ip, prefix, i->ifa_name ? i->ifa_name : "");
    }
    freeifaddrs(list);
#endif
    return v;
}
#if defined(_WIN32)
namespace {
// (GUIDs written here: no libuuid or INITGUID needed)
const GUID kClsidNetworkListManager = {0xDCB00C01, 0x570F, 0x4A9B, {0x8D, 0x69, 0x19, 0x9F, 0xDB, 0xA5, 0x72, 0x3B}};
const GUID kIidNetworkListManager = {0xDCB00000, 0x570F, 0x4A9B, {0x8D, 0x69, 0x19, 0x9F, 0xDB, 0xA5, 0x72, 0x3B}};
const GUID kClsidNetFwPolicy2 = {0xE2B3C97F, 0x6AE1, 0x41AC, {0x81, 0x7A, 0xF6, 0xF9, 0x21, 0x66, 0xD7, 0xDD}};
const GUID kIidNetFwPolicy2 = {0x98325047, 0xC671, 0x4174, {0x8D, 0x81, 0xDE, 0xFC, 0xD3, 0xF0, 0x31, 0x86}};
const GUID kIidNetFwRule = {0xAF230D27, 0xBABA, 0x4E42, {0xAC, 0xED, 0xF5, 0x24, 0xF2, 0x2C, 0xFC, 0xE2}};
const GUID kIidEnumVariant = {0x00020404, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
std::string utf8(const wchar_t* w) {
    if (!w) return {};
    char b[512] = {};
    WideCharToMultiByte(CP_UTF8, 0, w, -1, b, static_cast<int>(sizeof b) - 1, nullptr, nullptr);
    return b;
}
std::string profiles_text(long p) {
    std::string t;
    if (p == NET_FW_PROFILE2_ALL || p == 0x7FFFFFFF) return "all";
    if (p & NET_FW_PROFILE2_DOMAIN) t += "Domain";
    if (p & NET_FW_PROFILE2_PRIVATE) t += t.empty() ? "Private" : "+Private";
    if (p & NET_FW_PROFILE2_PUBLIC) t += t.empty() ? "Public" : "+Public";
    return t.empty() ? "none" : t;
}
long g_fw_net_profiles = 0;          // (the connected networks' profiles: NET_FW_PROFILE2_* bits)
long g_fw_on_profiles = 0;           // (the firewall on for these)
long g_fw_allow = 0, g_fw_block = 0; // (this program's enabled inbound UDP / any rules: their profiles)
std::string profile_text_com() {
    std::string out;
    INetworkListManager* nlm = nullptr;
    if (SUCCEEDED(CoCreateInstance(kClsidNetworkListManager, nullptr, CLSCTX_ALL, kIidNetworkListManager, reinterpret_cast<void**>(&nlm))) && nlm) {
        IEnumNetworks* en = nullptr;
        if (SUCCEEDED(nlm->GetNetworks(NLM_ENUM_NETWORK_CONNECTED, &en)) && en) {
            INetwork* n = nullptr;
            ULONG got = 0;
            for (int k = 0; k < 8 && en->Next(1, &n, &got) == S_OK && n; ++k) {
                BSTR name = nullptr;
                NLM_NETWORK_CATEGORY cat = NLM_NETWORK_CATEGORY_PUBLIC;
                n->GetName(&name);
                n->GetCategory(&cat);
                g_fw_net_profiles |= cat == NLM_NETWORK_CATEGORY_PRIVATE ? NET_FW_PROFILE2_PRIVATE : cat == NLM_NETWORK_CATEGORY_DOMAIN_AUTHENTICATED ? NET_FW_PROFILE2_DOMAIN
                                                                                                                                   : NET_FW_PROFILE2_PUBLIC;
                out += std::string(out.empty() ? "" : "; ") + "network \"" + utf8(name) + "\": " +
                       (cat == NLM_NETWORK_CATEGORY_PRIVATE ? "Private" : cat == NLM_NETWORK_CATEGORY_DOMAIN_AUTHENTICATED ? "Domain" : "Public");
                if (name) SysFreeString(name);
                n->Release();
                n = nullptr;
            }
            en->Release();
        }
        nlm->Release();
    }
    INetFwPolicy2* fw = nullptr;
    if (SUCCEEDED(CoCreateInstance(kClsidNetFwPolicy2, nullptr, CLSCTX_INPROC_SERVER, kIidNetFwPolicy2, reinterpret_cast<void**>(&fw))) && fw) {
        std::string on;
        for (const auto& [p, nm] : {std::pair<NET_FW_PROFILE_TYPE2, const char*>{NET_FW_PROFILE2_PRIVATE, "Private"}, {NET_FW_PROFILE2_PUBLIC, "Public"}, {NET_FW_PROFILE2_DOMAIN, "Domain"}}) {
            VARIANT_BOOL e = VARIANT_FALSE, block = VARIANT_FALSE;
            if (SUCCEEDED(fw->get_FirewallEnabled(p, &e))) {
                if (e) g_fw_on_profiles |= p;
                fw->get_BlockAllInboundTraffic(p, &block);
                on += std::string(on.empty() ? "" : ", ") + nm + (e ? (block ? " on (all inbound blocked)" : " on") : " off");
            }
        }
        out += std::string(out.empty() ? "" : "; ") + "firewall " + on;
        wchar_t me[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, me, MAX_PATH);
        INetFwRules* rules = nullptr;
        std::string mine;
        if (SUCCEEDED(fw->get_Rules(&rules)) && rules) {
            IUnknown* u = nullptr;
            if (SUCCEEDED(rules->get__NewEnum(&u)) && u) {
                IEnumVARIANT* ev = nullptr;
                if (SUCCEEDED(u->QueryInterface(kIidEnumVariant, reinterpret_cast<void**>(&ev))) && ev) {
                    VARIANT var;
                    VariantInit(&var);
                    ULONG got = 0;
                    for (int k = 0; k < 4000 && ev->Next(1, &var, &got) == S_OK; ++k) {
                        INetFwRule* r = nullptr;
                        if (var.vt == VT_DISPATCH && var.pdispVal && SUCCEEDED(var.pdispVal->QueryInterface(kIidNetFwRule, reinterpret_cast<void**>(&r))) && r) {
                            BSTR app = nullptr;
                            if (SUCCEEDED(r->get_ApplicationName(&app)) && app && _wcsicmp(app, me) == 0) {
                                NET_FW_RULE_DIRECTION dir = NET_FW_RULE_DIR_IN;
                                NET_FW_ACTION act = NET_FW_ACTION_ALLOW;
                                long prof = 0, proto = 0;
                                VARIANT_BOOL en2 = VARIANT_FALSE;
                                r->get_Direction(&dir); r->get_Action(&act); r->get_Profiles(&prof); r->get_Protocol(&proto); r->get_Enabled(&en2);
                                if (dir == NET_FW_RULE_DIR_IN && en2 && (proto == 17 || proto == 256)) (act == NET_FW_ACTION_ALLOW ? g_fw_allow : g_fw_block) |= prof;
                                if (dir == NET_FW_RULE_DIR_IN && mine.size() < 400)
                                    mine += std::string(mine.empty() ? "" : ", ") + (act == NET_FW_ACTION_ALLOW ? "allow" : "block") + " " +
                                            (proto == 17 ? "UDP" : proto == 6 ? "TCP" : proto == 256 ? "any" : std::to_string(proto)) + " on " + profiles_text(prof) +
                                            (en2 ? "" : " (disabled)");
                            }
                            if (app) SysFreeString(app);
                            r->Release();
                        }
                        VariantClear(&var);
                    }
                    ev->Release();
                }
                u->Release();
            }
            rules->Release();
        }
        out += "; this program's inbound rules: " + (mine.empty() ? std::string("none") : mine);
        fw->Release();
    }
    return out;
}
}  // namespace
std::atomic<int> g_fw_verdict{-1};
std::mutex g_fw_m;            // (the profile's name and the rules' values while a reading changes them)
std::string g_fw_name;
std::mutex g_fw_name_m;       // (the name alone, held for a copy: the game's thread never waits on a reading)
std::atomic<bool> g_fw_reading{false};
int lan_firewall_blocked(std::string* profile) {
    std::unique_lock<std::mutex> lk(g_fw_m, std::try_to_lock);   // (a reading under way: the last answer, at once)
    std::atomic<int>& verdict = g_fw_verdict;
    std::string name;
    { std::lock_guard<std::mutex> nl(g_fw_name_m); name = g_fw_name; }
    if (lk.owns_lock() && verdict.load() < 0 && g_fw_net_profiles) {
        // blocked: a connected network's profile with this program's block rule on it. ("The firewall on
        // there and no allow rule of this program's" used to count as blocked too -- but on a first run the rules are read just after the
        // first socket's bind, while Windows' own "allow this app?" is still up: the player's Allow then came too late for
        // this once-a-run verdict, and every failed join said the firewall blocked a game it now let through. No rule yet:
        // not known, not blocked)
        int v = 0;
        for (const long p : {long(NET_FW_PROFILE2_PUBLIC), long(NET_FW_PROFILE2_PRIVATE), long(NET_FW_PROFILE2_DOMAIN)}) {
            if (!(g_fw_net_profiles & p)) continue;
            if (g_fw_block & p) {
                v = 1;
                name = p == NET_FW_PROFILE2_PUBLIC ? "Public" : p == NET_FW_PROFILE2_PRIVATE ? "Private" : "Domain";
            }
        }
        verdict.store(v);
        std::lock_guard<std::mutex> nl(g_fw_name_m);
        g_fw_name = name;
    }
    if (profile) *profile = name;
    return verdict.load();
}
// (the rules read again when a join is tried -- a player who clicked Block in Windows' box
//  hears it when that join fails, one who has allowed the game since no longer does; off the game's thread; a reading
//  that finds no network or fails keeps the last answer)
void lan_firewall_recheck() {
    if (g_fw_reading.exchange(true)) return;
    std::thread([] {
        long net = 0, on = 0, allow = 0, block = 0;
        {
            std::lock_guard<std::mutex> lk(g_fw_m);
            net = g_fw_net_profiles; on = g_fw_on_profiles; allow = g_fw_allow; block = g_fw_block;
            g_fw_net_profiles = g_fw_on_profiles = g_fw_allow = g_fw_block = 0;
        }
        bool read = false;
        if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
            std::string t;
            {
                std::lock_guard<std::mutex> lk(g_fw_m);
                t = profile_text_com();
                read = g_fw_net_profiles != 0;
                if (!read) { g_fw_net_profiles = net; g_fw_on_profiles = on; g_fw_allow = allow; g_fw_block = block; }
                else g_fw_verdict.store(-1);   // (recomputed from the new values at the next ask)
            }
            CoUninitialize();
        } else {
            std::lock_guard<std::mutex> lk(g_fw_m);
            g_fw_net_profiles = net; g_fw_on_profiles = on; g_fw_allow = allow; g_fw_block = block;
        }
        g_fw_reading.store(false);
    }).detach();
}
std::string lan_profile_text() {
    std::string out;
    std::thread t([&out] {   // (its own thread: COM in the multithreaded apartment, whatever the caller's is)
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
        {
            std::lock_guard<std::mutex> lk(g_fw_m);   // (a recheck's reading never at the same time)
            out = profile_text_com();
        }
        CoUninitialize();
    });
    t.join();
    return out;
}
#else
std::string lan_profile_text() { return {}; }
int lan_firewall_blocked(std::string* profile) { if (profile) profile->clear(); return 0; }
void lan_firewall_recheck() {}
#endif

std::vector<LocalV6> parse_if_inet6(const std::string& text) {
    std::vector<LocalV6> v;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        // "<32 hex> <ifindex> <prefix> <scope> <flags> <name>": the flags IFA_F_TEMPORARY 0x01, IFA_F_DADFAILED 0x08,
        // IFA_F_DEPRECATED 0x20, IFA_F_TENTATIVE 0x40 (not usable yet / any more: taken as deprecated)
        if (line.size() < 32) continue;
        std::array<std::uint8_t, 16> b{};
        bool ok = true;
        for (std::size_t i = 0; i < 16 && ok; ++i) {
            const auto hv = [&](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
            const int hi = hv(line[2 * i]), lo = hv(line[2 * i + 1]);
            ok = hi >= 0 && lo >= 0;
            b[i] = static_cast<std::uint8_t>(hi << 4 | lo);
        }
        unsigned ifx = 0, prefix = 0, scope = 0, flags = 0;
        if (!ok || std::sscanf(line.c_str() + 32, "%x %x %x %x", &ifx, &prefix, &scope, &flags) != 4) continue;
        LocalV6 l;
        l.addr = Addr::v6(b, 0);
        l.temporary = (flags & 0x01) != 0;
        l.deprecated = (flags & (0x08 | 0x20 | 0x40)) != 0;
        v.push_back(l);
    }
    return v;
}

Addr pick_v6_for_route(const Addr& route, const std::vector<LocalV6>& list) {
    if (route.is_v4() || candidate_reach(route) != Reach::kAnyone) return Addr();
    // (only an entry known to be temporary is taken over the route's own: where the list cannot tell -- Windows' stable
    // address is random too, and its lifetimes may match -- the route's choice, which prefers a temporary one by default)
    std::vector<LocalV6> same;
    for (const LocalV6& l : list)
        if (!l.addr.is_v4() && l.temporary && std::equal(l.addr.b.begin(), l.addr.b.begin() + 8, route.b.begin())) same.push_back(l);
    Addr a;
    if (pick_v6_candidate(same, &a)) return a;
    return with_port(route, 0);
}

std::vector<LocalV6> local_v6_list() {
    std::vector<LocalV6> v;
#if defined(_WIN32)
    ULONG len = 16 * 1024;
    std::vector<unsigned char> buf;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int tries = 0; tries < 3 && rc == ERROR_BUFFER_OVERFLOW; ++tries) {
        buf.resize(len);
        rc = GetAdaptersAddresses(AF_INET6, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                  reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &len);
    }
    if (rc != NO_ERROR) return v;
    // (the review's check: Windows makes its stable address random too -- RandomizeIdentifiers, on by default -- so a random
    // suffix alone does not say temporary: among the random ones in one /64, those whose preferred lifetime is shorter
    // than the longest are the temporary ones; a lone random one is taken as stable)
    std::vector<ULONG> preferred;
    std::vector<bool> random;
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp) continue;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET6) continue;
            std::array<std::uint8_t, 16> b{};
            std::memcpy(b.data(), &reinterpret_cast<const sockaddr_in6*>(u->Address.lpSockaddr)->sin6_addr, 16);
            LocalV6 l;
            l.addr = Addr::v6(b, 0);
            l.deprecated = u->DadState != IpDadStatePreferred;
            v.push_back(l);
            preferred.push_back(u->PreferredLifetime);
            random.push_back(u->SuffixOrigin == IpSuffixOriginRandom);
        }
    }
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (!random[i]) continue;
        ULONG longest = preferred[i];
        for (std::size_t k = 0; k < v.size(); ++k)
            if (random[k] && std::equal(v[k].addr.b.begin(), v[k].addr.b.begin() + 8, v[i].addr.b.begin())) longest = std::max(longest, preferred[k]);
        v[i].temporary = preferred[i] < longest;
    }
#elif defined(__linux__)
    if (std::FILE* f = std::fopen("/proc/net/if_inet6", "rb")) {
        std::string text;
        char b[4096];
        for (std::size_t n; (n = std::fread(b, 1, sizeof b, f)) > 0;) text.append(b, n);
        std::fclose(f);
        v = parse_if_inet6(text);
    }
#endif
    return v;
}

Addr local_v6() {
    static Addr cached;
    static std::uint64_t at = 0;
    static bool have = false;
    const std::uint64_t now = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::steady_clock::now().time_since_epoch()).count());
    if (const char* e = env("B3NATIVE_ONLINE_BIND6")) {   // (checks)
        Addr a;
        if (std::strcmp(e, "off") == 0 || !parse_addr(e, 0, &a) || a.is_v4()) return Addr();
        a.port = 0;
        return a;
    }
    if (have && now - at < 30000) return cached;
    have = true;
    at = now;
    cached = Addr();
    // finding 10 (the review's check: the route first): the system's own source toward a public address (below), then a
    // temporary address in its /64 from the system's list (pick_v6_for_route; macOS lists none: the route's choice,
    // which prefers a temporary address by default)
    const std::vector<LocalV6> list = local_v6_list();
    wsa();
    const auto s = ::socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
    if (s == INVALID_SOCKET) return cached;
#else
    if (s < 0) return cached;
#endif
    sockaddr_in6 a{};
    a.sin6_family = AF_INET6;
    a.sin6_port = htons(9);
    const std::uint8_t to[16] = {0x20, 0x01, 0x48, 0x60, 0x48, 0x60, 0, 0, 0, 0, 0, 0, 0, 0, 0x88, 0x88};   // (a public address)
    std::memcpy(&a.sin6_addr, to, 16);
    if (::connect(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0) {
        sockaddr_in6 me{};
        socklen_t l = sizeof me;
        if (getsockname(s, reinterpret_cast<sockaddr*>(&me), &l) == 0) {
            std::array<std::uint8_t, 16> b{};
            std::memcpy(b.data(), &me.sin6_addr, 16);
            const Addr mine = Addr::v6(b, 0);
            cached = pick_v6_for_route(mine, list);   // (a tunnel, link-local, a home network's: none)
        }
    }
#ifdef _WIN32
    closesocket(s);
#else
    ::close(s);
#endif
    return cached;
}
Addr bind_v6() {   // (finding 10: bound to the address offered, so it is the one the others see -- a socket on :: would
    return local_v6();   //  send from the system's own choice, maybe the stable address, which no one was told)
}

namespace {
std::uint32_t g_peer_ips[kMaxPlayerIndex + 1] = {};
std::uint16_t g_peer_ports[kMaxPlayerIndex + 1] = {};
}  // namespace
void set_peer_ip(unsigned index, std::uint32_t ip) { if (index <= kMaxPlayerIndex) g_peer_ips[index] = ip; }
void set_peer_port(unsigned index, std::uint16_t port) { if (index <= kMaxPlayerIndex) g_peer_ports[index] = port; }
std::uint16_t peer_port(unsigned index) {
    if (index <= kMaxPlayerIndex && g_peer_ports[index]) return g_peer_ports[index];
    if (index == 0 && joining()) return static_cast<std::uint16_t>(join_port() + 1);   // (the host's game socket: its link port + 1)
    return game_port(index);
}
std::uint32_t peer_ip(unsigned index) {
    if (index <= kMaxPlayerIndex && g_peer_ips[index]) return g_peer_ips[index];
    if (index == 0 && joining()) return join_ip();
    return bind_ip();
}

namespace {
void put32(std::string& s, std::uint32_t v) { for (int i = 3; i >= 0; --i) s += static_cast<char>(v >> (8 * i)); }
std::uint32_t get32(const std::string& s, std::size_t at) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(s[at])) << 24 | static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + 1])) << 16 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + 2])) << 8 | static_cast<unsigned char>(s[at + 3]);
}
}  // namespace
std::string ReliableChannel::ack_fields() const {
    std::string a;
    put32(a, next_recv_);
    std::uint32_t sack = 0;   // (bit i: next_recv_ + 1 + i is held)
    for (const auto& kv : held_) {
        const std::uint32_t d = kv.first - next_recv_ - 1;
        if (d < 32) sack |= 1u << d;
    }
    put32(a, sack);
    return a;
}
std::string ReliableChannel::packet(std::uint32_t seq, const std::string& seg) const {
    std::string p(1, 'R');
    put32(p, seq);
    return p + ack_fields() + seg;
}
void ReliableChannel::sample(std::uint64_t r) {
    r = std::max<std::uint64_t>(r, 1);
    rtt_min_ = rtt_min_ ? std::min(rtt_min_, r) : r;
    recent_[recent_at_++ % kRecent] = r;
    const double R = static_cast<double>(r);
    if (srtt_ <= 0) {   // RFC 6298 2.2
        srtt_ = R;
        rttvar_ = R / 2;
    } else {            // 2.3
        rttvar_ = 0.75 * rttvar_ + 0.25 * (srtt_ > R ? srtt_ - R : R - srtt_);
        srtt_ = 0.875 * srtt_ + 0.125 * R;
    }
    const double rto = srtt_ + std::max(10.0, 4 * rttvar_);
    rto_ = std::clamp(static_cast<std::uint64_t>(rto + 0.5), kMinRto, kMaxRto);
}
void ReliableChannel::on_loss(std::uint32_t seq) {
    if (in_recovery_ && static_cast<std::int32_t>(seq - recovery_) < 0) return;   // (the same round trip's loss)
    cwnd_ = std::max<double>(kMinCwnd, cwnd_ / 2);
    in_recovery_ = true;
    recovery_ = next_send_;   // (a loss among the packets sent before this one belongs to this event)
    ++n_.losses;
}
std::vector<std::string> ReliableChannel::release(std::uint64_t now_ms) {
    std::vector<std::string> out;
    if (burst_at_ != now_ms) burst_at_ = now_ms, burst_n_ = 0;
    while (!pending_.empty() && burst_n_ < kBurst) {
        std::size_t flight = 0;
        for (const Out& o : out_) flight += !o.sacked;
        if (flight >= static_cast<std::size_t>(cwnd_) || out_.size() >= kWindow) break;   // (the receiver holds kWindow ahead)
        Out o;
        o.seq = next_send_++;
        o.seg = std::move(pending_.front());
        pending_.pop_front();
        o.first = o.last = now_ms;
        o.rto = rto_;
        o.due = now_ms + rto_;
        o.tries = 1;
        out.push_back(packet(o.seq, o.seg));
        out_.push_back(std::move(o));
        ++n_.sent;
        ++burst_n_;
    }
    return out;
}
std::vector<std::string> ReliableChannel::send(const std::string& payload, std::uint64_t now_ms) {
    if (payload.size() <= kSegment) {
        pending_.push_back(std::string(1, '\0') + payload);
    } else {
        for (std::size_t at = 0; at < payload.size(); at += kSegment) {
            const bool more = at + kSegment < payload.size();
            pending_.push_back(std::string(1, more ? '\1' : '\0') + payload.substr(at, kSegment));
            ++n_.segments;
        }
    }
    return release(now_ms);
}
std::vector<std::string> ReliableChannel::receive(const std::string& pk, std::uint64_t now_ms, std::string* reply, bool take_data) {
    std::vector<std::string> got;
    if (reply) reply->clear();
    if (pk.size() < 9 || (pk[0] != 'R' && pk[0] != 'A') || (pk[0] == 'R' && pk.size() < 14)) { ++n_.dropped; return got; }
    last_heard_ = std::max<std::uint64_t>(now_ms, 1);
    const std::size_t at = pk[0] == 'R' ? 5 : 1;
    const std::uint32_t ack = get32(pk, at), sack = get32(pk, at + 4);
    // acknowledged: everything below ack, and the sack's (sequence numbers compared as a window, so they may wrap)
    std::uint32_t highest = ack;   // (the highest acknowledged + 1: the fast retransmit's reference)
    bool any_new = false;
    for (std::size_t i = 0; i < out_.size();) {
        Out& o = out_[i];
        const std::uint32_t d = o.seq - ack - 1;
        const bool cum = static_cast<std::int32_t>(ack - o.seq) > 0;
        const bool sel = !cum && d < 32 && (sack >> d & 1);
        if (sel && static_cast<std::int32_t>(o.seq + 1 - highest) > 0) highest = o.seq + 1;
        if (!cum && !sel) { ++i; continue; }
        if (o.tries == 1 && now_ms >= o.first && !o.sacked) sample(now_ms - o.first);   // (Karn: sent once)
        if (!o.sacked) {
            any_new = true;
            cwnd_ = std::min<double>(kWindow, cwnd_ + 1.0 / cwnd_);   // (additive increase: +1 a window)
        }
        if (cum) {
            out_.erase(out_.begin() + static_cast<long>(i));
        } else {
            if (!o.sacked) ++n_.sacked;
            o.sacked = true;
            ++i;
        }
    }
    if (in_recovery_ && static_cast<std::int32_t>(ack - recovery_) >= 0) in_recovery_ = false;   // (recovered)
    if (any_new)   // fast retransmit: an unacknowledged packet with kDupThresh acknowledged after it
        for (Out& o : out_)
            if (!o.sacked && !o.fast && static_cast<std::int32_t>(highest - o.seq - 1) >= static_cast<std::int32_t>(kDupThresh)) {
                o.fast = true;
                o.due = now_ms;   // (tick sends it now)
                on_loss(o.seq);
            }
    if (pk[0] == 'A') return got;
    if (!take_data) { ++n_.refused; return got; }   // (no room: not kept, not acknowledged -- sent again)
    const std::uint32_t seq = get32(pk, 1);
    const std::int32_t ahead = static_cast<std::int32_t>(seq - next_recv_);
    if (ahead < 0) ++n_.duplicates;   // already delivered: acknowledged again below
    else if (static_cast<std::uint32_t>(ahead) >= kWindow) ++n_.dropped;   // too far ahead: its resend will come
    else if (held_.count(seq)) ++n_.duplicates;
    else {
        held_[seq] = pk.substr(13);   // (the frag byte and the segment)
        if (ahead > 0) ++n_.held;
        for (auto it = held_.find(next_recv_); it != held_.end(); it = held_.find(next_recv_)) {
            const std::string& seg = it->second;
            if (!seg.empty()) {
                if (!partial_over_ && partial_.size() + seg.size() - 1 > kMaxPayload) {   // (finding 5: too big: dropped)
                    partial_over_ = true;
                    partial_.clear();
                    partial_.shrink_to_fit();
                    ++n_.too_big;
                }
                if (!partial_over_) partial_.append(seg, 1, std::string::npos);
                if (seg[0] == '\0') {   // (its last segment: the payload whole -- or, too big, its end)
                    if (!partial_over_) {
                        got.push_back(std::move(partial_));
                        ++n_.delivered;
                    }
                    partial_.clear();
                    partial_over_ = false;
                }
            }
            held_.erase(it);
            ++next_recv_;
        }
    }
    if (reply) *reply = std::string(1, 'A') + ack_fields();
    return got;
}
std::vector<std::string> ReliableChannel::tick(std::uint64_t now_ms) {
    std::vector<std::string> due;
    // finding 8 (review: the first resend backed off x4 -- the timer doubled, then the packet's doubled from it -- and the
    // timer doubled once a tick): each packet's resend doubles from the timer as it was before this backoff, and the timer
    // itself backs off at most once a round trip (once per its own period)
    const std::uint64_t rto_before = rto_;
    for (Out& o : out_) {
        if (o.sacked || o.due > now_ms) continue;
        const std::uint64_t quiet_since = std::max(o.first, last_heard_);   // (silence while this packet waits)
        if ((now_ms >= quiet_since + kLostMs && o.tries >= kMinTriesLost) || o.tries >= kMaxTries) { lost_ = true; continue; }
        const bool fast = o.fast && o.tries == 1;
        if (!fast) {
            on_loss(o.seq);   // (a time-out: a loss)
            // RFC 6298 5.5: the timer backed off for new packets too (longdist, live 2026-12-15: at a 280 ms round trip
            // every packet went again at kFirstRto before its ack, none was ever sampled, the ping never shown)
            if (!backoff_at_ || now_ms >= backoff_at_ + rto_before) {
                rto_ = std::min<std::uint64_t>(rto_ * 2, kMaxRto);
                backoff_at_ = std::max<std::uint64_t>(now_ms, 1);
            }
        } else {
            ++n_.fast_resent;
        }
        ++o.tries;
        o.rto = std::min<std::uint64_t>(std::max(o.rto, rto_before) * 2, kMaxRto);
        o.due = now_ms + o.rto;
        o.last = now_ms;
        ++n_.resent;
        due.push_back(packet(o.seq, o.seg));
    }
    for (auto& p : release(now_ms)) due.push_back(std::move(p));
    return due;
}

namespace {
inline std::uint64_t rotl(std::uint64_t x, int b) { return x << b | x >> (64 - b); }
inline void sipround(std::uint64_t& v0, std::uint64_t& v1, std::uint64_t& v2, std::uint64_t& v3) {
    v0 += v1; v1 = rotl(v1, 13); v1 ^= v0; v0 = rotl(v0, 32);
    v2 += v3; v3 = rotl(v3, 16); v3 ^= v2;
    v0 += v3; v3 = rotl(v3, 21); v3 ^= v0;
    v2 += v1; v1 = rotl(v1, 17); v1 ^= v2; v2 = rotl(v2, 32);
}
std::uint64_t le64(const std::string& s, std::size_t at, std::size_t n) {
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < n; ++i) v |= static_cast<std::uint64_t>(static_cast<unsigned char>(s[at + i])) << (8 * i);
    return v;
}
}  // namespace
std::uint64_t siphash24(std::uint64_t k0, std::uint64_t k1, const std::string& m) {
    std::uint64_t v0 = 0x736f6d6570736575ULL ^ k0, v1 = 0x646f72616e646f6dULL ^ k1, v2 = 0x6c7967656e657261ULL ^ k0,
                  v3 = 0x7465646279746573ULL ^ k1;
    const std::size_t n = m.size(), full = n & ~static_cast<std::size_t>(7);
    for (std::size_t i = 0; i < full; i += 8) {
        const std::uint64_t mi = le64(m, i, 8);
        v3 ^= mi; sipround(v0, v1, v2, v3); sipround(v0, v1, v2, v3); v0 ^= mi;
    }
    const std::uint64_t b = static_cast<std::uint64_t>(n) << 56 | le64(m, full, n - full);
    v3 ^= b; sipround(v0, v1, v2, v3); sipround(v0, v1, v2, v3); v0 ^= b;
    v2 ^= 0xff;
    for (int i = 0; i < 4; ++i) sipround(v0, v1, v2, v3);
    return v0 ^ v1 ^ v2 ^ v3;
}
bool NetSim::parse(const std::string& text, Config* out) {
    Config c;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find(',', at);
        if (end == std::string::npos) end = text.size();
        const std::string kv = text.substr(at, end - at);
        at = end + 1;
        // netcode plan §12 / §14: the checks' profiles by name (each copy delays what it receives: the round trip is twice
        // the delay); a name sets its values, keys after it change them ("far,seed=7")
        if (kv == "clean") { c.loss_pct = c.dup_pct = c.delay_ms = c.jitter_ms = 0; continue; }
        if (kv == "hotspot") { c.delay_ms = 30; c.jitter_ms = 10; c.loss_pct = 0; continue; }
        if (kv == "badwifi") { c.delay_ms = 40; c.jitter_ms = 75; c.loss_pct = 2; continue; }
        if (kv == "far") { c.delay_ms = 100; c.jitter_ms = 15; c.loss_pct = 1; continue; }      // ~200 ms +- 30 a round trip
        if (kv == "far150") { c.delay_ms = 75; c.jitter_ms = 15; c.loss_pct = 1; continue; }   // ~150 ms +- 30
        if (kv == "far300") { c.delay_ms = 150; c.jitter_ms = 20; c.loss_pct = 1; continue; }  // ~300 ms +- 40 (the longest links: Australia - Europe)
        if (kv == "stall") { c.delay_ms = 30; c.jitter_ms = 10; c.loss_pct = 0; c.stall_ms = 3000; continue; }   // hotspot + a 3 s hiccup every 30 s
        const std::size_t eq = kv.find('=');
        if (eq == std::string::npos || eq + 1 >= kv.size()) return false;
        const std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
        char* e = nullptr;
        const unsigned long long n = std::strtoull(v.c_str(), &e, 10);
        if (!e || *e || v[0] == '-') return false;
        if (k == "loss" && n <= 100) c.loss_pct = static_cast<unsigned>(n);
        else if (k == "dup" && n <= 100) c.dup_pct = static_cast<unsigned>(n);
        else if (k == "delay" && n <= 10000) c.delay_ms = static_cast<unsigned>(n);
        else if (k == "jitter" && n <= 10000) c.jitter_ms = static_cast<unsigned>(n);
        else if (k == "seed") c.seed = n;
        else if (k == "stall" && n <= 60000) c.stall_ms = static_cast<unsigned>(n);
        else if (k == "stall_every" && n >= 1000 && n <= 3600000) c.stall_every_ms = static_cast<unsigned>(n);
        else if (k == "stall_after" && n <= 3600000) c.stall_after_ms = static_cast<unsigned>(n);
        else return false;
    }
    if (out) *out = c;
    return true;
}
std::uint64_t NetSim::next() {
    rng_ ^= rng_ >> 12;
    rng_ ^= rng_ << 25;
    rng_ ^= rng_ >> 27;
    return rng_ * 0x2545F4914F6CDD1DULL;
}
void NetSim::arrive(int from, const std::string& d, std::uint64_t now_ms) {
    ++n_.arrived;
    if (first_) { first_ = false; first_ms_ = now_ms; }
    if (cfg_.loss_pct && pct() < cfg_.loss_pct) { ++n_.dropped; return; }
    std::uint64_t held = 0;   // a stall window's end (0: none)
    if (cfg_.stall_ms && now_ms >= first_ms_ + cfg_.stall_after_ms) {
        const std::uint64_t in = (now_ms - first_ms_ - cfg_.stall_after_ms) % cfg_.stall_every_ms;
        if (in < cfg_.stall_ms) { held = now_ms + (cfg_.stall_ms - in); ++n_.stalled; }
    }
    const int copies = cfg_.dup_pct && pct() < cfg_.dup_pct ? 2 : 1;
    if (copies == 2) ++n_.doubled;
    for (int i = 0; i < copies; ++i) {
        std::uint64_t due = now_ms + cfg_.delay_ms;
        if (cfg_.jitter_ms) {
            const std::uint64_t j = next() % (2ull * cfg_.jitter_ms + 1);   // -jitter .. +jitter
            due = due + j >= cfg_.jitter_ms ? due + j - cfg_.jitter_ms : 0;
        }
        q_.push_back(Item{std::max(due, held), order_++, from, d});
    }
}
bool NetSim::take(std::uint64_t now_ms, int* from, std::string* d) {
    std::size_t best = q_.size();
    for (std::size_t i = 0; i < q_.size(); ++i)
        if (q_[i].due <= now_ms && (best == q_.size() || q_[i].due < q_[best].due || (q_[i].due == q_[best].due && q_[i].order < q_[best].order)))
            best = i;
    if (best == q_.size()) return false;
    if (from) *from = q_[best].from;
    if (d) *d = std::move(q_[best].d);
    q_.erase(q_.begin() + static_cast<long>(best));
    ++n_.delivered;
    return true;
}

}  // namespace b3native::online
