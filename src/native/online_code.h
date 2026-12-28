// Invite codes (online M5 prep; docs/online-plan.md 4.2, "invite codes without a server"): the host's address(es) as a
// short text a player can read out or type. No server is asked for anything: the code holds the endpoints themselves
// (a LAN address and, when known, a public one), so a joiner reaches the host directly.
//
// Bytes: [0] version (3 bits, 1) << 5 | kind (1 bit: 0 an invite from a host, 1 a reply from a joiner, for hole punching
// later) << 4 | (endpoint count - 1) (2 bits) << 2; then each endpoint: an IPv4 address (4 bytes, first octet first) and
// a port (2 bytes, big end first); version 2 (online M7) then the host key's 8-byte fingerprint; then a 16-bit check (the low 16 bits of SipHash-2-4 of the bytes before it under a
// fixed key: a typo is caught 65535 times in 65536). Text: Crockford's base32 (0-9 A-Z without I L O U), in groups of four
// with dashes; read back case-blind, with I / L as 1, O as 0, and spaces and dashes ignored. One endpoint: 15 characters
// ("XXXX-XXXX-XXXX-XXX"); two: 24. Pinned (version 2): one endpoint 28 characters, two 37.
#ifndef B3NATIVE_ONLINE_CODE_H
#define B3NATIVE_ONLINE_CODE_H

#include <array>
#include <thread>
#include <mutex>
#include <deque>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace b3native::online {

struct CodeEndpoint {
    std::uint32_t ip = 0;     // host order
    std::uint16_t port = 0;
    bool operator==(const CodeEndpoint& o) const { return ip == o.ip && port == o.port; }
};
enum class CodeKind { kInvite = 0, kReply = 1 };   // kReply: a joiner's own endpoints back to the host (not used yet)
struct InviteCode {
    CodeKind kind = CodeKind::kInvite;
    std::vector<CodeEndpoint> endpoints;   // 1 to 4, the most likely to work first (a LAN address, then a public one)
    // online M7: the host's key pinned (version 2): the fingerprint of its player key (player_key.h key_fingerprint);
    // a joiner takes only an answer signed by that key. An address typed in pins nothing.
    bool pinned = false;
    std::array<std::uint8_t, 8> host_key{};
};

constexpr std::size_t kMaxCodeEndpoints = 4;
// "" when the code cannot be made (no endpoint, more than kMaxCodeEndpoints, an address or port that no one can reach)
std::string encode_invite(const InviteCode& code);
// a host's own invite code: its key pinned, its internet address (0: not known yet) and this network's (0: none), both
// on its link's port in use (online_link.h lobby_port: the player's own, or the next block when that was taken)
inline std::string invite_for(const std::array<std::uint8_t, 8>& key, std::uint32_t internet, std::uint32_t lan, std::uint16_t port) {
    InviteCode c;
    c.pinned = true;
    c.host_key = key;
    if (internet) c.endpoints.push_back({internet, port});
    if (lan) c.endpoints.push_back({lan, port});
    return c.endpoints.empty() ? std::string() : encode_invite(c);
}
// false with *why (a sentence for the player) when the text is not a valid code
bool decode_invite(const std::string& text, InviteCode* out, std::string* why);
// an endpoint a code may hold: not 0.0.0.0, not multicast / broadcast / reserved, not port 0
bool code_endpoint_ok(const CodeEndpoint& e);
// what a JOIN field holds: an invite code, or a typed address "a.b.c.d[:port]" (default_port when it has none)
bool parse_join_text(const std::string& text, std::uint16_t default_port, InviteCode* out, std::string* why);
// a JOIN field's text as typed or pasted: the whole of it when it parses, else its one space-separated word (9 characters at
// least) that does ("Invite code: XXXX-XXXX-..." pasted from a chat); *code_word that word (what goes on to the probe), out
// the code; false when none parses (*why the whole text's reason)
bool find_join_code(const std::string& text, std::uint16_t default_port, InviteCode* out, std::string* code_word, std::string* why);
std::string endpoint_text(const CodeEndpoint& e);   // "a.b.c.d:port"

// The short code (2026-12-12): "XXXX-XXXX", eight Crockford base32 characters: the first 40 bits of
// Argon2id("b3online/code/" || the host's public key, its code salt) (2026-12-22: a slow hash -- about
// 0.1 s and 64 MiB a try on a PC, so finding a key and salt that give another player's code takes years of tries even on
// many graphics cards; it was SHA-256, about a minute on one). The salt is kept with the key; MY PROFILE's Get a new code
// makes a new one, and the old code then finds nobody (friends go by the key, not the code). It holds no address: the
// host is found through the public DHT (dht.h) and taken only if its signed 'w' answer's key and salt give this code.
using ShortCode = std::array<std::uint8_t, 5>;
using CodeSalt = std::array<std::uint8_t, 8>;
constexpr std::uint32_t kCodeArgonKiB = 64 * 1024, kCodeArgonPasses = 2;
// slow on purpose: never on the game thread (CodeWorker); all zero when the work area could not be had
ShortCode short_code_of(const std::array<std::uint8_t, 32>& pub, const CodeSalt& salt);
// The code's secret (the review, 2026-12-22): what the public DHT and a probe see of a short code -- its DHT keys (dht.h
// infohash_for, rendezvous_hash) and an ask's proof that it knows the code (online_auth.h who_proof) -- comes from this,
// never from the code's 40 bits themselves: Argon2id of the code under a fixed, versioned salt, the same cost as the code
// (kCodeArgonKiB, kCodeArgonPasses). Someone who sees a DHT key or a probe can only try codes at that cost each -- a
// plain hash of 40 bits is minutes to hours on graphics cards. Made once a code, on CodeWorker's thread; all zero when
// the work area could not be had.
using CodeSecret = std::array<std::uint8_t, 32>;
CodeSecret code_secret_of(const ShortCode& code);

// The short codes made on a thread of their own, one at a time (one 64 MiB work area at once), the last kCached kept.
// Nothing waits: get() says whether a key and salt's code is made, and queues it when not -- at most kMaxQueued wait,
// so a flood of answers cannot take a joiner's CPU or memory (the finder asks for each answering host once).
class CodeWorker {
public:
    static constexpr std::size_t kMaxQueued = 16, kCached = 64;
    CodeWorker() = default;
    CodeWorker(const CodeWorker&) = delete;
    CodeWorker& operator=(const CodeWorker&) = delete;
    ~CodeWorker();
    // true and *out: made; false: queued now or already (or, *full set, not queued: kMaxQueued wait)
    bool get(const std::array<std::uint8_t, 32>& pub, const CodeSalt& salt, ShortCode* out, bool* full = nullptr);
    ShortCode wait(const std::array<std::uint8_t, 32>& pub, const CodeSalt& salt);   // (made at once if not yet: tests)
    // a code's secret (code_secret_of), the same way: true and *out made; false queued (or, *full, not queued)
    bool get_secret(const ShortCode& code, CodeSecret* out, bool* full = nullptr);
    std::size_t made() const;   // (codes and secrets made so far)
private:
    struct Job {
        bool secret = false;   // (a code's secret: `code`; else a key's code: `pub`, `salt`)
        std::array<std::uint8_t, 32> pub{};
        CodeSalt salt{};
        ShortCode code{};
        bool operator==(const Job& o) const { return secret == o.secret && pub == o.pub && salt == o.salt && code == o.code; }
    };
    bool get_job(const Job& job, std::array<std::uint8_t, 32>* out, bool* full);
    void run();
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::deque<Job> queue_;
    std::deque<std::pair<Job, std::array<std::uint8_t, 32>>> done_;
    std::thread t_;
    bool stop_ = false;
    std::size_t made_ = 0;
};
std::string short_code_text(const ShortCode& code);
// exactly eight symbols (dashes and spaces ignored; lower case, O for 0, I / L for 1 taken); false otherwise
bool parse_short_code(const std::string& text, ShortCode* out);
// streamer mode in chat (§7.3): each word of the text that reads as a code -- an invite code or a short code, its trailing
// punctuation aside -- replaced by `hidden` ("Code: EJ6J-QXBE" -> "Code: (hidden)"); the rest as it was
std::string mask_codes(const std::string& text, const std::string& hidden);

// A room's code as the run log prints it: logs go into bug reports, and a code lets anyone into that game, so the log
// shows only a tag that tells rooms apart within one run ("tag 3FA2": 16 bits of SipHash of the code's text under a key
// made at random for this run and never written anywhere -- the review, 2026-12-22: a hash of the code alone gave away 16
// of its 40 bits); the whole code only with B3NATIVE_ONLINE_LOG_CODES=1, a check's switch (native_play clears it unless
// --strict: online_pkgcheck reads codes).
std::string code_for_log(const std::string& code);

}  // namespace b3native::online

#endif
