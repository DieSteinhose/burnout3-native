// net_lockstep.h -- online play's lockstep layer (online1, docs/online.md): the wire format, the input queue, the
// transports (UDP; an in-process loopback and a lossy / late wrapper for tests) and the session that turns two players'
// pad reports into one shared input stream. No game code here: native_play's glue is tools/native/net_play.h.
//
// The idea: the native game is deterministic (the same pad reports on the same VBlanks give the same game), so two
// PCs that start from the same boot and feed the game the same pair of reports on every VBlank play the same game.
// Each peer sends its own report for VBlank v + delay; a VBlank runs only once the other player's report for it is in
// (a late one stalls the game instead of letting the two diverge). Every check VBlank each peer also sends a hash of
// its game state, and both compare them: the first VBlank whose hashes differ is reported.
//
// Datagram (little endian):
//   0  "B3NL"  4 bytes
//   4  u8      protocol (kProtocol)
//   5  u8      type (Type)
//   6  u16     payload length
//   8  u32     session (0 in kHello)
//   12 u32     FNV-1a 32 of bytes 0-11 and the payload
//   16 payload
// kInput's payload: u32 ack (the sender has every frame of the receiver's below this one), u32 first frame, u8 count,
// then per frame (first, first + 1, ...): u8 flags (bit 0: a state hash follows, bit 1: no report this VBlank), the
// 32-byte report unless bit 1, the u64 hash if bit 0 (the sender's state at VBlank frame - delay). The other types
// carry "key=value" lines (kHello / kWelcome: the identity and the session's settings; kRefuse / kBye: a reason).
// Frames not yet acknowledged are sent again in every packet (oldest first, up to kMaxRecords), so a lost datagram
// costs nothing until a whole window of them is lost; the sender repeats its last packet while it waits.
#ifndef B3NATIVE_NET_LOCKSTEP_H
#define B3NATIVE_NET_LOCKSTEP_H

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace b3net {

using Report = std::array<std::uint8_t, 32>;
inline constexpr std::uint8_t kProtocol = 1;
inline constexpr std::size_t kHeader = 16;
inline constexpr std::size_t kMaxDatagram = 1400;
inline constexpr unsigned kMaxRecords = 24;   // 24 x 41 bytes at most: well under a 1500-byte MTU
inline constexpr std::uint16_t kDefaultPort = 47330;

enum class Type : std::uint8_t { kHello = 1, kWelcome = 2, kReady = 3, kRefuse = 4, kInput = 5, kBye = 6 };

struct Record {   // one player's input for one frame (VBlank)
    std::uint32_t frame = 0;
    bool absent = false;                 // no report this VBlank (the port's report not set, as a window without a pad)
    Report report{};
    std::optional<std::uint64_t> hash;   // the sender's state hash at VBlank frame - delay
    bool same_input(const Record& o) const { return absent == o.absent && (absent || report == o.report); }
    bool operator==(const Record& o) const { return frame == o.frame && same_input(o) && hash == o.hash; }
};

struct Packet {
    Type type = Type::kInput;
    std::uint32_t session = 0;
    std::uint32_t ack = 0;        // kInput
    std::vector<Record> records;  // kInput: consecutive frames
    std::string text;             // the other types: "key=value" lines
};

// ---- framing ----
inline std::uint32_t fnv32(const std::uint8_t* p, std::size_t n) {
    std::uint32_t h = 0x811C9DC5u;
    for (std::size_t k = 0; k < n; ++k) h = (h ^ p[k]) * 0x01000193u;
    return h;
}
// The datagram's checksum: FNV-1a 32 over the header's first 12 bytes and the payload (the checksum field skipped)
inline std::uint32_t checksum(const std::uint8_t* d, std::size_t n) {
    std::uint32_t h = 0x811C9DC5u;
    for (std::size_t k = 0; k < n; ++k)
        if (k < 12 || k >= 16) h = (h ^ d[k]) * 0x01000193u;
    return h;
}
namespace detail {
inline void put16(std::vector<std::uint8_t>& o, std::uint16_t v) { o.push_back(std::uint8_t(v)); o.push_back(std::uint8_t(v >> 8)); }
inline void put32(std::vector<std::uint8_t>& o, std::uint32_t v) { for (int k = 0; k < 4; ++k) o.push_back(std::uint8_t(v >> (8 * k))); }
inline void put64(std::vector<std::uint8_t>& o, std::uint64_t v) { for (int k = 0; k < 8; ++k) o.push_back(std::uint8_t(v >> (8 * k))); }
inline std::uint32_t get32(const std::uint8_t* p) { return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24; }
inline std::uint64_t get64(const std::uint8_t* p) { return std::uint64_t(get32(p)) | std::uint64_t(get32(p + 4)) << 32; }
}  // namespace detail

// The datagram for `p`; kInput records must be consecutive frames (at most kMaxRecords); empty on a misuse.
inline std::vector<std::uint8_t> encode(const Packet& p) {
    using namespace detail;
    std::vector<std::uint8_t> body;
    if (p.type == Type::kInput) {
        if (p.records.size() > kMaxRecords) return {};
        put32(body, p.ack);
        put32(body, p.records.empty() ? 0 : p.records.front().frame);
        body.push_back(std::uint8_t(p.records.size()));
        for (std::size_t k = 0; k < p.records.size(); ++k) {
            const Record& r = p.records[k];
            if (r.frame != p.records.front().frame + k) return {};
            body.push_back(std::uint8_t((r.hash ? 1 : 0) | (r.absent ? 2 : 0)));
            if (!r.absent) body.insert(body.end(), r.report.begin(), r.report.end());
            if (r.hash) put64(body, *r.hash);
        }
    } else {
        body.assign(p.text.begin(), p.text.end());
    }
    if (kHeader + body.size() > kMaxDatagram) return {};
    std::vector<std::uint8_t> out{'B', '3', 'N', 'L', kProtocol, std::uint8_t(p.type)};
    put16(out, std::uint16_t(body.size()));
    put32(out, p.session);
    put32(out, 0);
    out.insert(out.end(), body.begin(), body.end());
    const std::uint32_t sum = checksum(out.data(), out.size());
    for (int k = 0; k < 4; ++k) out[12 + std::size_t(k)] = std::uint8_t(sum >> (8 * k));
    return out;
}

// Parses a datagram; false (and why) for anything that is not one of ours, intact.
inline bool decode(const std::uint8_t* d, std::size_t n, Packet& p, std::string* why = nullptr) {
    using namespace detail;
    auto bad = [why](const char* w) { if (why) *why = w; return false; };
    if (n < kHeader || std::memcmp(d, "B3NL", 4) != 0) return bad("not a B3NL datagram");
    if (d[4] != kProtocol) return bad("another protocol version");
    const std::size_t len = std::size_t(d[6]) | std::size_t(d[7]) << 8;
    if (kHeader + len != n) return bad("wrong length");
    const std::uint8_t* b = d + kHeader;
    if (checksum(d, n) != get32(d + 12)) return bad("checksum");
    p = Packet{};
    p.session = get32(d + 8);
    switch (d[5]) {
    case std::uint8_t(Type::kInput): {
        p.type = Type::kInput;
        if (len < 9) return bad("short input");
        p.ack = get32(b);
        const std::uint32_t first = get32(b + 4);
        const unsigned count = b[8];
        if (count > kMaxRecords) return bad("too many records");
        std::size_t at = 9;
        for (unsigned k = 0; k < count; ++k) {
            if (at >= len) return bad("truncated record");
            const std::uint8_t flags = b[at++];
            if (flags & ~3u) return bad("unknown record flags");
            Record r;
            r.frame = first + k;
            r.absent = (flags & 2) != 0;
            if (!r.absent) {
                if (at + 32 > len) return bad("truncated report");
                std::memcpy(r.report.data(), b + at, 32);
                at += 32;
            }
            if (flags & 1) {
                if (at + 8 > len) return bad("truncated hash");
                r.hash = get64(b + at);
                at += 8;
            }
            p.records.push_back(r);
        }
        if (at != len) return bad("trailing bytes");
        return true;
    }
    case std::uint8_t(Type::kHello): case std::uint8_t(Type::kWelcome): case std::uint8_t(Type::kReady):
    case std::uint8_t(Type::kRefuse): case std::uint8_t(Type::kBye):
        p.type = Type(d[5]);
        p.text.assign(reinterpret_cast<const char*>(b), len);
        return true;
    default:
        return bad("unknown type");
    }
}

// "key=value" lines (the handshake's identity and settings)
using Fields = std::vector<std::pair<std::string, std::string>>;
inline std::string join(const Fields& f) {
    std::string s;
    for (const auto& [k, v] : f) s += k + "=" + v + "\n";
    return s;
}
inline Fields split(const std::string& s) {
    Fields f;
    std::size_t a = 0;
    while (a < s.size()) {
        std::size_t b = s.find('\n', a);
        if (b == std::string::npos) b = s.size();
        const std::string line = s.substr(a, b - a);
        const std::size_t eq = line.find('=');
        if (eq != std::string::npos) f.emplace_back(line.substr(0, eq), line.substr(eq + 1));
        a = b + 1;
    }
    return f;
}
inline const std::string* field(const Fields& f, const std::string& key) {
    for (const auto& [k, v] : f)
        if (k == key) return &v;
    return nullptr;
}
// The keys whose values differ between two identities (a key missing on one side counts), "key (ours / theirs)"
// (a field named "info.*" is sent, not compared: the other side reads it -- eudisc's "info.release", US or EU, chooses the
//  state hash's form -- Session::peer_identity)
inline std::vector<std::string> differences(const Fields& ours, const Fields& theirs) {
    std::vector<std::string> out;
    auto check = [&](const std::string& k) {
        if (k.rfind("info.", 0) == 0) return;
        const std::string* a = field(ours, k);
        const std::string* b = field(theirs, k);
        if (!a || !b || *a != *b) out.push_back(k + " (" + (a ? *a : "-") + " / " + (b ? *b : "-") + ")");
    };
    for (const auto& kv : ours) check(kv.first);
    for (const auto& kv : theirs)
        if (!field(ours, kv.first)) check(kv.first);
    return out;
}

// ---- the input queue: one player's records by frame, in any arrival order ----
class InputQueue {
public:
    enum class Put { kNew, kDuplicate, kConflict, kOld };
    // Frames below `implicit` are known without a record: no report (the first `delay` frames of a session)
    explicit InputQueue(std::uint32_t implicit = 0) : implicit_(implicit), next_(implicit), floor_(implicit) {}
    Put put(const Record& r) {
        if (r.frame < floor_) return Put::kOld;
        auto it = recs_.find(r.frame);
        if (it != recs_.end()) return it->second.same_input(r) && it->second.hash == r.hash ? Put::kDuplicate : Put::kConflict;
        recs_.emplace(r.frame, r);
        while (recs_.count(next_)) ++next_;
        return Put::kNew;
    }
    bool has(std::uint32_t f) const { return f < implicit_ || recs_.count(f) != 0; }
    // The record of frame f (has(f) first); the implicit frames give an absent record
    Record get(std::uint32_t f) const {
        if (f < implicit_) { Record r; r.frame = f; r.absent = true; return r; }
        auto it = recs_.find(f);
        return it == recs_.end() ? Record{} : it->second;
    }
    std::uint32_t contiguous() const { return next_; }   // every frame below this one is here
    void forget_below(std::uint32_t f) {   // frames done with (has() stays true for them)
        f = std::min(f, next_);
        while (!recs_.empty() && recs_.begin()->first < f) recs_.erase(recs_.begin());
        floor_ = std::max(floor_, f);
    }
    std::size_t held() const { return recs_.size(); }

private:
    std::uint32_t implicit_, next_, floor_;
    std::map<std::uint32_t, Record> recs_;
};

// ---- transports ----
struct Transport {
    virtual ~Transport() = default;
    virtual void send(const std::vector<std::uint8_t>& d) = 0;
    virtual bool recv(std::vector<std::uint8_t>& d) = 0;   // non-blocking: false when nothing is waiting
    virtual void wait(double ms) = 0;                      // until a datagram may be there or ms have passed
};

// Two ends of an in-process link (tests)
class Loopback {
public:
    struct End : Transport {
        std::deque<std::vector<std::uint8_t>>* in = nullptr;
        std::deque<std::vector<std::uint8_t>>* out = nullptr;
        void send(const std::vector<std::uint8_t>& d) override { out->push_back(d); }
        bool recv(std::vector<std::uint8_t>& d) override {
            if (in->empty()) return false;
            d = std::move(in->front());
            in->pop_front();
            return true;
        }
        void wait(double) override {}
    };
    Loopback() { a.in = &to_a; a.out = &to_b; b.in = &to_b; b.out = &to_a; }
    End a, b;

private:
    std::deque<std::vector<std::uint8_t>> to_a, to_b;
};

// A bad network on the sending side (tests, native_play --net-sim): each datagram dropped with `loss`, sent twice with
// `dup`, delivered after latency + a uniform jitter (so datagrams overtake each other), on the given clock.
struct Impairment {
    double latency_ms = 0, jitter_ms = 0, loss = 0, dup = 0;   // loss / dup: 0..1
    bool any() const { return latency_ms > 0 || jitter_ms > 0 || loss > 0 || dup > 0; }
};
inline bool parse_impairment(const std::string& s, Impairment& out) {   // "latency,jitter,loss%[,dup%]"
    double v[4] = {0, 0, 0, 0};
    const int n = std::sscanf(s.c_str(), "%lf,%lf,%lf,%lf", &v[0], &v[1], &v[2], &v[3]);
    if (n < 1) return false;
    for (double x : v)
        if (x < 0) return false;
    if (v[2] > 100 || v[3] > 100) return false;
    out = {v[0], v[1], v[2] / 100.0, v[3] / 100.0};
    return true;
}
class Impaired : public Transport {
public:
    Impaired(Transport& inner, Impairment imp, std::function<double()> now_ms, std::uint64_t seed)
        : inner_(inner), imp_(imp), now_(std::move(now_ms)), rng_(seed) {}
    void send(const std::vector<std::uint8_t>& d) override {
        ++sent_;
        if (unit() < imp_.loss) { ++dropped_; return; }
        queue(d);
        if (unit() < imp_.dup) { ++duplicated_; queue(d); }
        release();
    }
    bool recv(std::vector<std::uint8_t>& d) override { release(); return inner_.recv(d); }
    void wait(double ms) override {
        release();
        if (!q_.empty()) ms = std::max(0.0, std::min(ms, q_.begin()->first - now_()));
        inner_.wait(ms);
        release();
    }
    std::uint64_t dropped() const { return dropped_; }
    std::uint64_t duplicated() const { return duplicated_; }
    std::uint64_t sent() const { return sent_; }
    std::size_t in_flight() const { return q_.size(); }

private:
    double unit() { return std::uniform_real_distribution<double>(0.0, 1.0)(rng_); }
    void queue(const std::vector<std::uint8_t>& d) {
        const double due = now_() + imp_.latency_ms + (imp_.jitter_ms > 0 ? unit() * imp_.jitter_ms : 0.0);
        q_.emplace(due, d);
    }
    void release() {
        const double now = now_();
        while (!q_.empty() && q_.begin()->first <= now) {
            inner_.send(q_.begin()->second);
            q_.erase(q_.begin());
        }
    }
    Transport& inner_;
    Impairment imp_;
    std::function<double()> now_;
    std::mt19937_64 rng_;
    std::multimap<double, std::vector<std::uint8_t>> q_;
    std::uint64_t sent_ = 0, dropped_ = 0, duplicated_ = 0;
};

// UDP over IPv4 (POSIX sockets / Winsock). The host binds a port and learns the peer from its first datagram; the
// joiner sends to the host's address. Once the peer is known, datagrams from anywhere else are ignored.
class Udp : public Transport {
public:
    Udp() = default;
    Udp(const Udp&) = delete;
    Udp& operator=(const Udp&) = delete;
    ~Udp() override {
        if (ok_) {
#ifdef _WIN32
            closesocket(fd_);
            WSACleanup();
#else
            ::close(fd_);
#endif
        }
    }
    // "a.b.c.d[:port]" or "name[:port]" (resolved once, IPv4) into addr
    static bool resolve(const std::string& text, std::uint16_t default_port, sockaddr_in& addr, std::string* why) {
        std::string host = text;
        std::uint16_t port = default_port;
        if (const std::size_t c = text.rfind(':'); c != std::string::npos) {
            host = text.substr(0, c);
            const long p = std::strtol(text.c_str() + c + 1, nullptr, 10);
            if (p <= 0 || p > 65535) { if (why) *why = "bad port in '" + text + "'"; return false; }
            port = std::uint16_t(p);
        }
        if (host.empty()) host = "0.0.0.0";
        std::memset(&addr, 0, sizeof addr);
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) == 1) return true;
        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) { if (why) *why = "cannot resolve '" + host + "'"; return false; }
        addr.sin_addr = reinterpret_cast<const sockaddr_in*>(res->ai_addr)->sin_addr;
        freeaddrinfo(res);
        return true;
    }
    static std::string text(const sockaddr_in& a) {
        char b[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &a.sin_addr, b, sizeof b);
        return std::string(b) + ":" + std::to_string(ntohs(a.sin_port));
    }
    // bind to `local` (port 0: any); `peer` (optional) is where datagrams go until set_peer
    bool open(const sockaddr_in& local, std::string* why) {
#ifdef _WIN32
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { if (why) *why = "WSAStartup failed"; return false; }
#endif
        fd_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
        if (fd_ == INVALID_SOCKET) { WSACleanup(); if (why) *why = "no UDP socket"; return false; }
        u_long nb = 1;
        ioctlsocket(fd_, FIONBIO, &nb);
#else
        if (fd_ < 0) { if (why) *why = "no UDP socket"; return false; }
        ::fcntl(fd_, F_SETFL, ::fcntl(fd_, F_GETFL, 0) | O_NONBLOCK);
#endif
        ok_ = true;
#ifdef _WIN32
        {   // an ICMP "port unreachable" (the peer not listening yet) must not fail the next recvfrom
            BOOL off = FALSE;
            DWORD got = 0;
            WSAIoctl(fd_, _WSAIOW(IOC_VENDOR, 12) /* SIO_UDP_CONNRESET */, &off, sizeof off, nullptr, 0, &got, nullptr, nullptr);
        }
#endif
        if (::bind(fd_, reinterpret_cast<const sockaddr*>(&local), sizeof local) != 0) {
            if (why) *why = "cannot listen on " + text(local) + " (in use?)";
            return false;
        }
        return true;
    }
    void set_peer(const sockaddr_in& p) { peer_ = p; has_peer_ = true; }
    std::uint16_t local_port() const {   // the bound port (bound to port 0: the one the system picked)
        sockaddr_in a{};
        socklen_t n = sizeof a;
        return ::getsockname(fd_, reinterpret_cast<sockaddr*>(&a), &n) == 0 ? ntohs(a.sin_port) : 0;
    }
    bool has_peer() const { return has_peer_; }
    const sockaddr_in& peer() const { return peer_; }
    const sockaddr_in& last_from() const { return from_; }
    // accept datagrams only from the peer (after the handshake)
    void lock_peer() { locked_ = true; }
    void send(const std::vector<std::uint8_t>& d) override {
        if (!ok_ || !has_peer_ || d.empty()) return;
        ::sendto(fd_, reinterpret_cast<const char*>(d.data()), int(d.size()), 0, reinterpret_cast<const sockaddr*>(&peer_), sizeof peer_);
    }
    bool recv(std::vector<std::uint8_t>& d) override {
        if (!ok_) return false;
        for (;;) {
            std::uint8_t buf[2048];
            sockaddr_in from{};
            socklen_t fl = sizeof from;
            const auto n = ::recvfrom(fd_, reinterpret_cast<char*>(buf), int(sizeof buf), 0, reinterpret_cast<sockaddr*>(&from), &fl);
            if (n < 0) return false;   // EWOULDBLOCK (or an ICMP error: the peer's port not open yet)
            if (locked_ && (from.sin_addr.s_addr != peer_.sin_addr.s_addr || from.sin_port != peer_.sin_port)) continue;
            from_ = from;
            d.assign(buf, buf + n);
            return true;
        }
    }
    void wait(double ms) override {
        if (!ok_) return;
        fd_set rs;
        FD_ZERO(&rs);
        FD_SET(fd_, &rs);
        timeval tv{};
        const long us = long(std::max(0.0, ms) * 1000.0);
        tv.tv_sec = us / 1000000;
        tv.tv_usec = us % 1000000;
        ::select(int(fd_) + 1, &rs, nullptr, nullptr, &tv);
    }

private:
#ifdef _WIN32
    SOCKET fd_ = INVALID_SOCKET;
#else
    int fd_ = -1;
#endif
    bool ok_ = false, has_peer_ = false, locked_ = false;
    sockaddr_in peer_{}, from_{};
};

// ---- the session: two players' inputs in lockstep ----
struct Config {
    int port = 0;                   // this player's port: 0 (port 1, the host) or 1 (port 2, the joiner)
    std::uint32_t session = 0;
    unsigned delay = 3;             // frames (VBlanks) between a report's sampling and its use
    unsigned check_every = 10;      // VBlanks between state hashes (1: every VBlank)
    double resend_ms = 8;           // the last packet again while frames are unacknowledged this long
    double keepalive_ms = 200;      // a packet at least this often
    double timeout_ms = 10000;      // nothing from the peer this long: the connection is lost
    double stall_limit_ms = 0;      // one frame's wait at most this long, keepalives or not (0: timeout_ms)
    std::uint32_t max_ahead = 600;  // the peer's records more than this many frames past ours are dropped
    bool stop_on_desync = true;
    std::function<bool()> quit;     // checked while a frame is awaited: true ends the session (this player quit)
    // checked while a frame is awaited, with how long it has waited (ms): true ends the session (this player left the
    // wait; native_play offers it on screen after a few seconds)
    std::function<bool(double)> waiting;
    // a cumulative bound on the long waits (0: none): each wait adds what it lasted past stall_free_ms, and the sum
    // drains at half the clock's pace, so a peer that keeps this side waiting long and often ends the session once the
    // sum passes this. The ordinary waits of two PCs at slightly different speeds (the faster one waits most of every
    // frame once the input delay's margin is used up: milliseconds each) add nothing; one long wait (a slow disc)
    // drains again
    double stall_budget_ms = 0;
    double stall_free_ms = 250;
};
struct Stats {
    std::uint64_t sent = 0, received = 0, resent = 0, bad = 0, duplicates = 0, out_of_order = 0, old = 0;
    std::uint64_t stalls = 0;           // VBlanks that waited for the other player's input
    double stall_ms = 0, max_stall_ms = 0;
    std::uint64_t checks = 0;           // state hashes compared
    std::uint64_t last_equal = 0;       // the last check VBlank whose hashes matched
};

class Peer {
public:
    enum class State { kRunning, kDesync, kLost, kLeft, kError, kQuit };
    Peer(Transport& t, Config c, std::function<double()> now_ms)
        : t_(t), c_(c), now_(std::move(now_ms)), remote_(c.delay) {
        local_base_ = next_local_ = consumed_ = c.delay;
        last_recv_ = last_send_ = now_();
    }
    const Config& config() const { return c_; }
    State state() const { return state_; }
    const std::string& reason() const { return reason_; }
    const Stats& stats() const { return st_; }
    std::optional<std::uint64_t> desync() const { return desync_; }   // the first check VBlank whose hashes differed
    std::uint64_t ours_at_desync() const { return desync_ours_; }
    std::uint64_t theirs_at_desync() const { return desync_theirs_; }

    // VBlank v's local input (this player's), used at frame v + delay; `hash`: this peer's state at v (check VBlanks).
    // Frames skipped since the last call (the session's first VBlank, or a caller that missed one) are sent as no
    // report, the same way on both sides.
    void submit(std::uint32_t v, const Record& input, std::optional<std::uint64_t> hash) {
        const std::uint32_t f = v + c_.delay;
        if (f < next_local_) return;   // (already submitted)
        while (next_local_ < f) {
            Record gap;
            gap.frame = next_local_++;
            gap.absent = true;
            local_.push_back(gap);
        }
        Record r = input;
        r.frame = f;
        r.hash = hash;
        local_.push_back(r);
        ++next_local_;
        if (hash) { own_[v] = *hash; compare(); }
        send_now();
    }
    // Whether both players' inputs for frame f are here (frames below delay: no report on either side)
    bool ready(std::uint32_t f) const { return remote_.has(f) && local_has(f); }
    // Port p's input for frame f (ready(f) first)
    Record input(std::uint32_t f, int p) const { return p == c_.port ? local_get(f) : remote_.get(f); }
    // Done with frames below f: their records may go (input() then gives no report for them)
    void consumed(std::uint32_t f) {
        consumed_ = std::max(consumed_, f);
        remote_.forget_below(consumed_);
        trim();
    }

    // Receive what is there, answer, resend when due
    void pump() {
        std::vector<std::uint8_t> d;
        bool owe_ack = false;
        while (t_.recv(d)) {
            Packet p;
            if (!decode(d.data(), d.size(), p) || p.session != c_.session) { ++st_.bad; continue; }
            last_recv_ = now_();
            ++st_.received;
            switch (p.type) {
            case Type::kInput:
                take(p);
                if (!p.records.empty()) owe_ack = true;
                break;
            case Type::kWelcome:   // the host did not get our kReady: again
                if (c_.port == 1 && on_welcome) on_welcome();
                break;
            case Type::kBye:
                if (state_ == State::kRunning) { state_ = State::kLeft; reason_ = p.text; }
                peer_bye_ = true;
                break;
            default:
                break;
            }
        }
        const double now = now_();
        if (state_ == State::kRunning && now - last_recv_ > c_.timeout_ms) {
            state_ = State::kLost;
            reason_ = "nothing from the other player for " + std::to_string(int(c_.timeout_ms / 1000)) + " s";
        }
        const bool unacked = peer_ack_ < next_local_;
        if (owe_ack || (unacked && now - last_send_ >= c_.resend_ms) || now - last_send_ >= c_.keepalive_ms) {
            if (!owe_ack && unacked) ++st_.resent;
            send_now();
        }
    }
    // Wait (pumping) until frame f is ready; false if the session ended meanwhile (state()). Counts a stall when it
    // had to wait.
    bool await(std::uint32_t f) {
        pump();
        if (ready(f)) return true;
        const double t0 = now_();
        if (debt_at_ >= 0) stall_debt_ = std::max(0.0, stall_debt_ - 0.5 * (t0 - debt_at_));   // (the budget's drain)
        // an absolute deadline for this frame: the peer's keepalives renew the connection's time-out, not this wait
        const double limit = c_.stall_limit_ms > 0 ? c_.stall_limit_ms : c_.timeout_ms;
        while (!ready(f) && state_ == State::kRunning) {
            t_.wait(std::max(0.5, std::min(c_.resend_ms, 4.0)));
            pump();
            if (state_ != State::kRunning || ready(f)) break;
            const double waited = now_() - t0;
            if (c_.quit && c_.quit()) {
                state_ = State::kQuit;
                reason_ = "this player quit";
            } else if (c_.waiting && c_.waiting(waited)) {
                state_ = State::kQuit;
                reason_ = "this player left while waiting for the other";
            } else if (waited > limit) {
                state_ = State::kLost;
                reason_ = "the other player's input for frame " + std::to_string(f) + " did not come in " + std::to_string(int(limit / 1000)) + " s";
            } else if (c_.stall_budget_ms > 0 && stall_debt_ + std::max(0.0, waited - c_.stall_free_ms) > c_.stall_budget_ms) {
                state_ = State::kLost;
                reason_ = "the other player's game keeps this one waiting (" +
                          std::to_string(int((stall_debt_ + waited - c_.stall_free_ms) / 1000)) + " s of long waits)";
            }
        }
        const double ms = now_() - t0;
        stall_debt_ += std::max(0.0, ms - c_.stall_free_ms);   // (only what a wait lasted past the free part counts)
        debt_at_ = now_();
        ++st_.stalls;
        st_.stall_ms += ms;
        st_.max_stall_ms = std::max(st_.max_stall_ms, ms);
        return ready(f);
    }
    // The end of this player's session: the other player may still need our last frames to reach the same end, so
    // wait (at most ms, pumping) until it has them all (settled()), then say goodbye.
    bool settled() const { return peer_bye_ || peer_ack_ >= next_local_ || state_ == State::kLost; }
    void bye(const std::string& reason) {
        b3net::Packet p;
        p.type = Type::kBye;
        p.session = c_.session;
        p.text = reason;
        const auto d = encode(p);
        for (int k = 0; k < 3; ++k) t_.send(d);
    }
    void finish(const std::string& reason, double ms) {
        const double t0 = now_();
        while (now_() - t0 < ms && !settled()) {
            t_.wait(2);
            pump();
        }
        bye(reason);
    }
    bool peer_left() const { return peer_bye_; }
    std::uint32_t peer_ack() const { return peer_ack_; }
    std::uint32_t remote_contiguous() const { return remote_.contiguous(); }
    std::function<void()> on_welcome;   // the joiner's answer to a repeated kWelcome (its kReady)

    // Compare the hashes both sides have (also called on arrival)
    void compare() {
        while (!own_.empty() && !theirs_.empty()) {
            const auto a = own_.begin();
            const auto b = theirs_.begin();
            if (a->first < b->first) { own_.erase(a); continue; }
            if (b->first < a->first) { theirs_.erase(b); continue; }
            ++st_.checks;
            if (a->second == b->second) {
                st_.last_equal = std::max<std::uint64_t>(st_.last_equal, a->first);
            } else if (!desync_ || a->first < *desync_) {
                desync_ = a->first;
                desync_ours_ = a->second;
                desync_theirs_ = b->second;
                if (c_.stop_on_desync && state_ == State::kRunning) state_ = State::kDesync;
            }
            own_.erase(a);
            theirs_.erase(b);
        }
    }

private:
    double stall_debt_ = 0, debt_at_ = -1;   // (await: the stall budget's sum and when it was last updated)
    bool local_has(std::uint32_t f) const { return f < next_local_; }
    Record local_get(std::uint32_t f) const {
        if (f < c_.delay || f < local_base_ || f >= next_local_) { Record r; r.frame = f; r.absent = true; return r; }
        return local_[f - local_base_];
    }
    void take(const Packet& p) {
        if (p.ack > peer_ack_) { peer_ack_ = std::min(p.ack, next_local_); trim(); }
        for (const Record& r : p.records) {
            // far ahead of what this side has used: no honest peer sends it (hardening: measured from this side's own
            // progress only -- from the peer's contiguous records, a peer could move the bound along with its own sending)
            if (r.frame >= consumed_ + c_.max_ahead) { ++st_.bad; continue; }
            if (r.frame > remote_.contiguous() && !remote_.has(r.frame)) ++st_.out_of_order;
            switch (remote_.put(r)) {
            case InputQueue::Put::kNew:
                if (r.hash && r.frame >= c_.delay) { theirs_[r.frame - c_.delay] = *r.hash; compare(); }
                break;
            case InputQueue::Put::kDuplicate: ++st_.duplicates; break;
            case InputQueue::Put::kOld: ++st_.old; break;
            case InputQueue::Put::kConflict:
                if (state_ == State::kRunning) {
                    state_ = State::kError;
                    reason_ = "the other player's input for frame " + std::to_string(r.frame) + " changed after it was sent";
                }
                break;
            }
        }
    }
    void trim() {   // our records that the peer has and that this side has used
        const std::uint32_t limit = std::min(peer_ack_, consumed_);
        while (!local_.empty() && local_base_ < limit) { local_.pop_front(); ++local_base_; }
    }
    void send_now() {
        Packet p;
        p.type = Type::kInput;
        p.session = c_.session;
        p.ack = remote_.contiguous();
        const std::uint32_t from = std::max(peer_ack_, local_base_);
        for (std::uint32_t f = from; f < next_local_ && p.records.size() < kMaxRecords; ++f) p.records.push_back(local_[f - local_base_]);
        t_.send(encode(p));
        ++st_.sent;
        last_send_ = now_();
    }

    Transport& t_;
    Config c_;
    std::function<double()> now_;
    State state_ = State::kRunning;
    std::string reason_;
    Stats st_;
    InputQueue remote_;
    std::deque<Record> local_;          // our records from local_base_ to next_local_ - 1
    std::uint32_t local_base_ = 0, next_local_ = 0, peer_ack_ = 0, consumed_ = 0;
    double last_recv_ = 0, last_send_ = 0;
    bool peer_bye_ = false;
    std::map<std::uint64_t, std::uint64_t> own_, theirs_;   // check VBlank -> state hash, not yet compared
    std::optional<std::uint64_t> desync_;
    std::uint64_t desync_ours_ = 0, desync_theirs_ = 0;
};

}  // namespace b3net

#endif
