// online_version.h -- the online protocol's version numbers, in one place (fixes153 / online, 2026-12-16), and the 'N'
// answer that tells a copy of another version what this one runs.
//
//   'N' auth(1) lowest(1) n(1) release(n) echo(8)
//                                              unsealed, nothing private: this copy's auth version, the lowest it takes,
//                                              its release ("1.6"; printable ASCII, at most 24), and the first 8 bytes of
//                                              SHA-256 of the hello it answers (hardening: the joiner takes only an 'N' for
//                                              its own hello, so a forged one from the host's address cannot stop it)
//
// A host sends it, rate-limited per address, to a hello whose version byte ([1], at the same place since version 3) is
// not its own; the joiner then stops its hellos and says "...runs a newer / older version (1.6). Update to join."
// (online-menu-redesign §7.2). A copy older than this one does not read 'N': it keeps the silence it had.
#ifndef B3NATIVE_ONLINE_VERSION_H
#define B3NATIVE_ONLINE_VERSION_H

#include <atomic>
#include <cstdint>
#include <string>

#include "sha256.h"

namespace b3native::online::version {

// 6 (2026-12-23): the short code's DHT keys and an ask's proof from the code's secret (online_code.h code_secret_of),
// a friend's new presence id ('Z'): a copy of 5 that reaches this one by its address (the LAN, a long code, an invite)
// is told the versions differ ('N'), not left with silence
// 7: TAKEDOWNS, the host's rule for online RACE in the game's record (online_lobby.h kPortEasierTakedowns) -- the victim's
// copy decides its own wreck, so a copy of 6, which never reads the rule, must not race with one that does
constexpr unsigned kAuth = 7;          // the hello's and every signed message's byte [1] (online_auth.cpp)
constexpr unsigned kAuthLowest = 7;    // the lowest auth version this copy takes (no older one: == kAuth)
constexpr std::uint8_t kLinkWire = 7;  // the link's sealed packets (link_end.h)
constexpr unsigned kSeal = 4;          // the game's sealed datagrams (game_seal.cpp)
constexpr std::size_t kReleaseMax = 24;

// checks only (B3NATIVE_ONLINE_TEST_AUTH=<n>, --strict runs: native_play sets it): this copy's version as another
// build's would be -- two copies that differ only in it. 0: kAuth
inline std::atomic<unsigned>& test_auth_store() { static std::atomic<unsigned> v{0}; return v; }
inline void set_test_auth(unsigned v) { test_auth_store().store(v < 256 ? v : 0); }
inline unsigned auth() { const unsigned t = test_auth_store().load(std::memory_order_relaxed); return t ? t : kAuth; }
inline unsigned auth_lowest() { const unsigned t = test_auth_store().load(std::memory_order_relaxed); return t ? t : kAuthLowest; }

constexpr std::size_t kEchoSize = 8;
inline std::string echo_of(const std::string& hello) {
    const auto h = b3native::sha256(hello.data(), hello.size());
    return std::string(reinterpret_cast<const char*>(h.data()), kEchoSize);
}
// (`hello`: the message answered -- a hello, or a friend's invite of another version: its echo the same)
inline std::string answer(const std::string& release, const std::string& hello, unsigned a = 0) {   // (a: checks only)
    if (!a) a = auth();
    std::string r;
    for (char c : release) if (c >= 32 && c < 127 && r.size() < kReleaseMax) r += c;
    std::string d(1, 'N');
    d += static_cast<char>(a);
    d += static_cast<char>(a == auth() ? auth_lowest() : a);
    d += static_cast<char>(r.size());
    return d + r + echo_of(hello);
}
// an 'N' for `hello` (the one this copy sent): false for any other (or one without the echo)
inline bool read_answer(const std::string& d, const std::string& hello, unsigned* auth, unsigned* lowest, std::string* release) {
    if (d.size() < 4 || d[0] != 'N') return false;
    const std::size_t n = static_cast<unsigned char>(d[3]);
    if (n > kReleaseMax || d.size() != 4 + n + kEchoSize) return false;
    for (std::size_t i = 4; i < 4 + n; ++i) if (d[i] < 32 || d[i] >= 127) return false;
    if (hello.empty() || d.compare(4 + n, kEchoSize, echo_of(hello)) != 0) return false;
    if (auth) *auth = static_cast<unsigned char>(d[1]);
    if (lowest) *lowest = static_cast<unsigned char>(d[2]);
    if (release) *release = d.substr(4, n);
    return true;
}
// a hello's version byte, or -1 when it is too short to have one
inline int hello_version(const std::string& raw) { return raw.size() >= 2 && raw[0] == 'H' ? static_cast<unsigned char>(raw[1]) : -1; }

}  // namespace b3native::online::version

#endif
