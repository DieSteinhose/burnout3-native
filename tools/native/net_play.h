// net_play.h -- native_play's side of online play (online1, docs/online.md): the options, the handshake that makes
// both games start from the same boot with the same settings, and the game-state hash both players compare. The
// lockstep itself (wire format, input queue, resends, stalls) is tools/native/net_lockstep.h.
//
//   native_play --net-host [--net-port P] [--net-bind A]   wait for the other player (port 1: player 1)
//   native_play --net-join <address>[:port]                join a host (port 2: player 2)
//   --net-delay N        input delay in VBlanks (the host's wins; default 3)
//   --net-check-every N  VBlanks between state checks (the host's wins; default 10; 1: every VBlank)
//   --net-wait S         how long to wait for the other player at the start (default 120 s)
//   --net-timeout S      a running session ends when nothing came from the other player this long (default 10 s)
//   --net-sim L,J,P[,D]  tests: this side's datagrams sent L ms late plus up to J ms jitter, P % lost, D % twice
//   --net-code C         the session code: the host's (made up and printed when not given), which the joiner must give.
//                        A hello without it is refused, and the host goes on waiting
// B3NATIVE_NET_DESYNC=<VBlank> (tests): this side gives the game the other player's report with Cross flipped on that
// VBlank (a deliberate desync, to prove the check catches it).
//
// Handshake (before the boot, on the game's thread): the joiner sends kHello (its identity) every 250 ms; the host
// compares it with its own and answers kRefuse (the differences) or kWelcome (its identity and the session's
// settings, "set." keys); the joiner checks the host's identity too, takes the settings and answers kReady. The host
// starts half a round trip after kReady came, the joiner when it sent it, so both boots begin at about the same time.
// The identity is what makes two games equal from the same inputs: the port's build, the game program, the options
// that change the game (idle skip, movie skip, strict, exploration stand-ins), the mod set, the memory card's
// contents. The settings are the host's game-side environment (replay_file.h kGameEnv: the console clock, the card's
// insertion VBlank, ...), its date format, rumble on / off, the input delay and the check interval.
#ifndef B3NATIVE_NET_PLAY_H
#define B3NATIVE_NET_PLAY_H

#include "b3host/host.h"
#include "net_lockstep.h"
#include "state_digest.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <thread>

namespace b3native::net {

struct Options {
    bool host = false;
    std::string join;                       // the host's address
    std::string bind = "0.0.0.0";           // the host's listening address
    std::uint16_t port = b3net::kDefaultPort;
    unsigned delay = 3, check_every = 10;
    double wait_s = 120, timeout_s = 10;
    std::string sim;                        // --net-sim
    std::string code;                       // --net-code (the host makes one up when it is empty)
    std::function<bool()> quit;             // this player quit (the window's close): a stalled frame stops waiting
    std::function<bool(double)> waiting;    // a stalled frame, waited this long (ms): true leaves (b3net::Config::waiting)
    bool on() const { return host || !join.empty(); }
};

// The game-side environment a session carries from the host to the joiner (replay_file.h kGameEnv, less the host-only
// and debugging ones: paths, failure injection, exploration, traces). Every other kGameEnv name is unset on both sides.
inline constexpr const char* kSessionEnv[] = {
    "B3NATIVE_RTC", "B3NATIVE_CARD_CLOCK", "B3NATIVE_CARD_FILE_TIME", "B3NATIVE_CARD_PRESENT_VBLANK", "B3NATIVE_CARD_MESSAGES",
    "B3NATIVE_DATE_FORMAT", "B3NATIVE_SPEED_UNITS", "B3NATIVE_MUSIC_OFF", "B3NATIVE_MUSIC_MODE", "B3NATIVE_MOVIE_STANDIN",
    "B3NATIVE_IPU_STANDIN", "B3NATIVE_MOVIE_IPU", "B3_VU0_AOT", "B3_VU0_FLOAT", "B3_VU0_TIMING", "B3_RWA_INSTANT_UPLOAD",
};
inline bool session_env(const std::string& name) {
    for (const char* n : kSessionEnv) if (name == n) return true;
    return false;
}
// A session setting's value as the joiner accepts it: short, and only letters, digits, spaces and - + . , : _
inline bool valid_setting_value(const std::string& v) {
    if (v.size() > 64) return false;
    for (const char c : v)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == ' ' || c == '-' || c == '+' || c == '.' || c == ',' || c == ':' || c == '_'))
            return false;
    return true;
}
// The code as the hello carries it (not the code itself): FNV-1a 64 of a prefix and the code, in hex
inline std::string code_proof(const std::string& code) {
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (const char c : std::string("b3net-session-code:") + code) h = (h ^ std::uint8_t(c)) * 0x100000001B3ull;
    char b[20];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(h));
    return b;
}
// A code for the host to print: 8 characters without look-alikes
inline std::string make_code() {
    static const char kAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    std::random_device rd;
    std::string c;
    for (int k = 0; k < 8; ++k) c += kAlphabet[rd() % (sizeof kAlphabet - 1)];
    return c;
}

// The game state both players compare: guest RAM below MB 31 (that one holds the stack, which may differ harmlessly
// between hosts) and the scratchpad. Four interleaved FNV-style lanes (memory speed: ~3 ms for the 31 MB).
inline std::uint64_t state_hash() {
    const b3host::Windows& w = b3host::detail::g_windows;
    std::uint64_t h[4] = {0xCBF29CE484222325ull, 0x84222325CBF29CE4ull, 0x9E3779B97F4A7C15ull, 0xC2B2AE3D27D4EB4Full};
    constexpr std::uint64_t kPrime = 0x100000001B3ull;
    auto run = [&](const std::uint8_t* p, std::size_t n) {
        std::size_t k = 0;
        for (; k + 32 <= n; k += 32)
            for (int l = 0; l < 4; ++l) {
                std::uint64_t x;
                std::memcpy(&x, p + k + 8 * l, 8);
                h[l] = (h[l] ^ x) * kPrime;
            }
        for (; k < n; ++k) h[0] = (h[0] ^ p[k]) * kPrime;
    };
    if (w.ram) run(w.ram, std::min<std::size_t>(w.ram_size, 0x01F00000u));
    if (w.scratchpad) run(w.scratchpad, b3host::kScratchpadSize);
    std::uint64_t out = 0;
    for (int l = 0; l < 4; ++l) out = (out ^ h[l]) * kPrime + std::uint64_t(l);
    return out;
}

// eu2p: a cross-release session's check (disc_compat.h): the behaviour golden's items but the camera (state_digest.h)
inline std::uint64_t behaviour_state_hash() {
    static const state_digest::Read rd = [](std::uint32_t at, void* out, std::uint32_t n) {
        if (at >= state_digest::kRamEnd || n > state_digest::kRamEnd - at) return false;
        b3host::copy_from_guest(out, at, n);
        return true;
    };
    return state_digest::behaviour_hash(rd);
}

// A connected session: the socket, the optional bad-network wrapper, the lockstep peer, the host's settings
struct Session {
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    double now_ms() const { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }
    b3net::Udp udp;
    // twoplayer: a transport given to connect() (the online link's sealed datagrams, two_player.h) in place of the UDP
    // socket; the handshake and the lockstep run over it the same way
    std::unique_ptr<b3net::Transport> custom;
    b3net::Transport& transport() { return custom ? *custom : static_cast<b3net::Transport&>(udp); }
    std::unique_ptr<b3net::Impaired> sim;
    std::unique_ptr<b3net::Peer> peer;
    b3net::Fields settings;   // the host's "set." values, without the prefix
    b3net::Fields peer_identity;   // the other side's identity as it sent it (its "info.*" fields too: not compared)
    // eu2p: one of the other side's "info.*" fields ("release": US / EU, disc_compat.h), null when it sent none
    const std::string* info(const std::string& k) const { return b3net::field(peer_identity, "info." + k); }
    int port = 0;
    double rtt_ms = 0;
    std::string peer_text;
    const std::string* setting(const std::string& k) const { return b3net::field(settings, k); }
};

namespace detail {
inline void send_text(b3net::Transport& u, b3net::Type t, std::uint32_t session, const std::string& text) {
    b3net::Packet p;
    p.type = t;
    p.session = session;
    p.text = text;
    u.send(b3net::encode(p));
}
inline b3net::Fields identity_part(const b3net::Fields& f) {
    b3net::Fields out;
    for (const auto& kv : f)
        if (kv.first.rfind("set.", 0) != 0 && kv.first != "code") out.push_back(kv);
    return out;
}
inline std::string list(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& x : v) s += (s.empty() ? "" : "; ") + x;
    return s;
}
}  // namespace detail

// Connects (host: waits for the joiner; joiner: finds the host) and agrees on the session. `identity`: this game's;
// `settings`: the host's session settings (ignored on the joiner, which gets the host's in the result). Null and
// `why` when there is no session (no other player in time, a refusal, a different game).
inline std::unique_ptr<Session> connect(const Options& o, const b3net::Fields& identity, const b3net::Fields& settings, std::string& why,
                                        std::unique_ptr<b3net::Transport> custom = nullptr, const std::string& custom_peer = std::string()) {
    using b3net::Type;
    auto s = std::make_unique<Session>();
    s->port = o.host ? 0 : 1;
    sockaddr_in local{}, remote{};
    const bool own = custom != nullptr;   // (twoplayer: the link given -- no socket of this layer's own, its peer fixed)
    s->custom = std::move(custom);
    if (own) {
        s->peer_text = custom_peer;
    } else if (o.host) {
        if (!b3net::Udp::resolve(o.bind + ":" + std::to_string(o.port), o.port, local, &why)) return nullptr;
    } else {
        if (!b3net::Udp::resolve(o.join, o.port, remote, &why)) return nullptr;
        local.sin_family = AF_INET;   // any address, a port the system picks
        local.sin_addr.s_addr = htonl(INADDR_ANY);
        local.sin_port = 0;
    }
    if (!own && !s->udp.open(local, &why)) return nullptr;
    b3net::Transport& T = s->transport();
    const auto sleep_ms = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
    std::uint32_t session = 0;
    b3net::Fields welcome;
    std::vector<std::uint8_t> d;
    if (o.host) {
        const std::string code = o.code.empty() ? make_code() : o.code;
        const std::string proof = code_proof(code);
        std::printf("native_play: online: waiting for the other player on %s (up to %.0f s); session code %s\n", own ? s->peer_text.c_str() : b3net::Udp::text(local).c_str(), o.wait_s, code.c_str());
        std::fflush(stdout);
        bool have_joiner = false;
        double welcome_at = -1e9, first_welcome = 0;
        std::string text = b3net::join(identity);
        for (const auto& [k, v] : settings) text += "set." + k + "=" + v + "\n";
        while (s->now_ms() < o.wait_s * 1000.0) {
            if (have_joiner && s->now_ms() - welcome_at >= 250) {   // kWelcome again until kReady comes
                detail::send_text(T, Type::kWelcome, session, text);
                welcome_at = s->now_ms();
                if (welcome_at - first_welcome > 10000) { why = "the other player did not confirm the session"; return nullptr; }
            }
            T.wait(20);
            while (T.recv(d)) {
                b3net::Packet p;
                if (!b3net::decode(d.data(), d.size(), p)) continue;
                if (p.type == Type::kHello && !have_joiner) {
                    const b3net::Fields theirs = b3net::split(p.text);
                    if (!own) s->udp.set_peer(s->udp.last_from());
                    // refused (and the host waits on): a hello without the session code, or from a different game
                    const std::string* their_proof = b3net::field(theirs, "code");
                    if (!their_proof || *their_proof != proof) {
                        std::printf("native_play: online: %s refused: not this session's code\n", own ? s->peer_text.c_str() : b3net::Udp::text(s->udp.last_from()).c_str());
                        std::fflush(stdout);
                        detail::send_text(T, Type::kRefuse, 0, "not the host's session code");
                        continue;
                    }
                    const std::vector<std::string> diff = b3net::differences(identity, detail::identity_part(theirs));
                    if (!diff.empty()) {
                        std::printf("native_play: online: %s refused: its game differs from this one: %s\n", own ? s->peer_text.c_str() : b3net::Udp::text(s->udp.last_from()).c_str(), detail::list(diff).c_str());
                        std::fflush(stdout);
                        detail::send_text(T, Type::kRefuse, 0, "the host's game differs from yours: " + detail::list(diff));
                        continue;
                    }
                    s->peer_identity = detail::identity_part(theirs);   // (its info.* fields readable: Session::peer_identity)
                    if (!own) {
                        s->udp.lock_peer();
                        s->peer_text = b3net::Udp::text(s->udp.peer());
                    }
                    std::random_device rd;
                    session = (std::uint32_t(rd()) ^ std::uint32_t(std::chrono::steady_clock::now().time_since_epoch().count())) | 1u;
                    have_joiner = true;
                    detail::send_text(T, Type::kWelcome, session, text);
                    welcome_at = first_welcome = s->now_ms();
                    std::printf("native_play: online: %s joined; session %08x\n", s->peer_text.c_str(), session);
                    std::fflush(stdout);
                } else if (have_joiner && p.session == session && (p.type == Type::kReady || p.type == Type::kInput)) {
                    s->rtt_ms = p.type == Type::kReady ? s->now_ms() - welcome_at : 0;
                    s->settings = settings;
                    goto started;
                }
            }
        }
        why = have_joiner ? "the other player did not confirm the session" : "nobody joined";
        return nullptr;
    } else {
        if (!own) {
            s->udp.set_peer(remote);
            s->udp.lock_peer();
            s->peer_text = b3net::Udp::text(remote);
        }
        std::printf("native_play: online: joining %s (up to %.0f s)\n", s->peer_text.c_str(), o.wait_s);
        std::fflush(stdout);
        if (o.code.empty()) { why = "joining needs the host's session code (--net-code)"; return nullptr; }
        const std::string hello = b3net::join(identity) + "code=" + code_proof(o.code) + "\n";
        double hello_at = -1e9;
        while (s->now_ms() < o.wait_s * 1000.0) {
            if (s->now_ms() - hello_at >= 250) { detail::send_text(T, Type::kHello, 0, hello); hello_at = s->now_ms(); }
            T.wait(20);
            while (T.recv(d)) {
                b3net::Packet p;
                if (!b3net::decode(d.data(), d.size(), p)) continue;
                if (p.type == Type::kRefuse) { why = p.text; return nullptr; }
                if (p.type != Type::kWelcome) continue;
                welcome = b3net::split(p.text);
                const std::vector<std::string> diff = b3net::differences(identity, detail::identity_part(welcome));
                if (!diff.empty()) {
                    why = "the host's game differs from this one: " + detail::list(diff);
                    for (int k = 0; k < 3; ++k) detail::send_text(T, Type::kRefuse, p.session, "the other player's game differs from yours: " + detail::list(diff));
                    return nullptr;
                }
                session = p.session;
                s->peer_identity = detail::identity_part(welcome);
                for (const auto& [k, v] : welcome) {
                    if (k.rfind("set.", 0) != 0) continue;
                    const std::string key = k.substr(4);
                    // the host's settings: only the session's (its delay and checks, the allow-listed environment), checked
                    const bool known = key == "delay" || key == "check_every" || key == "date_format" || key == "rumble" || key == "extra_particles" ||
                                       (key.rfind("env.", 0) == 0 && session_env(key.substr(4)));
                    if (!known || !valid_setting_value(v)) {
                        why = "the host sent a setting this side does not take: " + key;
                        for (int k2 = 0; k2 < 3; ++k2) detail::send_text(T, Type::kRefuse, p.session, "a setting the joiner does not take: " + key);
                        return nullptr;
                    }
                    s->settings.emplace_back(key, v);
                }
                s->rtt_ms = s->now_ms() - hello_at;
                detail::send_text(T, Type::kReady, session, "");
                goto started;
            }
        }
        why = "no answer from " + s->peer_text;
        return nullptr;
    }
started:
    b3net::Config c;
    c.port = s->port;
    c.session = session;
    auto num = [&](const char* k, unsigned dflt) {
        const std::string* v = s->setting(k);
        return v ? unsigned(std::strtoul(v->c_str(), nullptr, 10)) : dflt;
    };
    c.delay = std::min(num("delay", o.delay), 60u);   // (native_play refuses more on the host)
    c.quit = o.quit;
    c.check_every = std::max(1u, num("check_every", o.check_every));
    c.timeout_ms = o.timeout_s * 1000.0;
    c.waiting = o.waiting;
    c.stall_budget_ms = 2.0 * c.timeout_ms;   // (a peer that keeps this side waiting most of the time: b3net::Config)
    b3net::Transport* t = &T;
    b3net::Impairment imp;
    if (!o.sim.empty() && b3net::parse_impairment(o.sim, imp) && imp.any()) {
        Session* self = s.get();
        s->sim = std::make_unique<b3net::Impaired>(T, imp, [self] { return self->now_ms(); }, 0x5EED0000ull + std::uint64_t(s->port));
        t = s->sim.get();
    }
    Session* self = s.get();
    s->peer = std::make_unique<b3net::Peer>(*t, c, [self] { return self->now_ms(); });
    if (!o.host)   // the host did not get kReady and says kWelcome again: kReady again
        s->peer->on_welcome = [self, session] { detail::send_text(self->transport(), b3net::Type::kReady, session, ""); };
    else if (s->rtt_ms > 0)   // both boots at about the same moment: the joiner started when it sent kReady
        sleep_ms(int(s->rtt_ms / 2));
    return s;
}

}  // namespace b3native::net

#endif
