// two_player.h -- twoplayer (stage 1 of the rollback study, its §14): the game's local
// two-player modes between two PCs. Both copies restart into a session (relaunch.h) that runs the whole game in lockstep
// from the same boot (net_play.h, net_lockstep.h): the host's pad is player 1's, the joiner's player 2's. The session
// goes over the online link (link_end.h: its NAT traversal as the hub found it, its sealed datagrams), not a socket of
// its own; before the boot the host's memory card travels to the joiner, and both run on that card in a temporary saves
// folder, so the identity's card is equal and nothing of the session is written to either player's own save.
//
//   native_play --two-player-host <link port> --two-player-peer <the joiner's player key, 64 hex> --two-player-code <c>
//   native_play --two-player-join <the host's link endpoint> --two-player-pin <its key's fingerprint, 16 hex>
//               --two-player-port <this copy's link port> --two-player-code <c>
//
// Before the boot (connect_link): the joiner says hello to the host's link (pinned to the host's key; the host admits
// only the paired player's key), then "2H" + the code's proof over the channel; the host answers "2h" and sends its card
// ("2c" size, "2C" + bytes, in pieces), the joiner stores it and answers "2K". (Every payload of the session's starts
// with "2": the link keeps a payload "K" -- its keepalive --, 'X' and 'P' for itself.) The lockstep's datagrams: "2L". Then the lockstep's own handshake
// (net::connect with the LinkTransport) and the boot. Any failure here: false and `why` (native_play then starts again
// as a normal game, with the message for the ONLINE page).
#ifndef B3NATIVE_TWO_PLAYER_H
#define B3NATIVE_TWO_PLAYER_H

#include "b3port/fileio.h"
#include "b3port/user_dir.h"
#include "link_end.h"
#include "net_lockstep.h"
#include "net_play.h"
#include "player_key.h"
#include "relaunch.h"
#include "run_log.h"
#include "save_store.h"
#include "save_formats.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <chrono>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace b3native::twoplayer {

struct Args {
    bool host = false;
    std::uint16_t port = 0;        // this copy's link port (the hub's: its router's mapping kept)
    std::string peer_key;          // the host: the joiner's player key, 64 hex (only it is admitted)
    std::string peer_ep;           // the host: the joiner's link endpoint as the hub saw it (sent to, so its router lets the joiner in)
    std::string host_ep;           // the joiner: the host's link endpoint
    std::string pin;               // the joiner: the host key's fingerprint, 16 hex
    std::string code;              // the session's code (both)
    double wait_s = 30;            // the other copy's restart and the link's handshake
    bool adopt = false;            // the joiner: the host's LANGUAGE / VOICES for this session (--two-player-lang / -voices)
    std::string adopt_setting;
    int adopt_voices = 1;
    bool on() const { return host || !host_ep.empty(); }
};

// The lockstep's datagrams over the link: "2L" + the packet as an unreliable sealed datagram to the one peer. The link is
// served on a network thread of its own (review 2026-12-20: on the game thread alone, a copy stalled for 10 s -- a slow
// disc, a debugger -- lost its link, keepalives and acks unanswered): its datagrams taken and its timers run while the
// game waits; the game thread only sends and takes the queued payloads. A peer that moved (a router's new mapping:
// take_moved) is followed.
class LinkTransport : public b3net::Transport {
public:
    LinkTransport(std::unique_ptr<online::LinkEnd> link, const online::Addr& peer) : link_(std::move(link)), peer_(peer) {
        run_ = true;
        net_ = std::thread([this] { while (run_) link_->pump(2); });
    }
    ~LinkTransport() override {
        run_ = false;
        if (net_.joinable()) net_.join();
    }
    void send(const std::vector<std::uint8_t>& d) override {
        std::string p = "2L";   // (the session's own payloads start "2": the link keeps "K", 'X' and 'P' for itself)
        p.append(reinterpret_cast<const char*>(d.data()), d.size());
        link_->send_unreliable(peer_, p);
    }
    bool recv(std::vector<std::uint8_t>& d) override {
        service();
        if (in_.empty()) return false;
        d = std::move(in_.front());
        in_.pop_front();
        return true;
    }
    void wait(double ms) override {   // (the link is served on this thread: it is read here, a millisecond at a time)
        const auto end = std::chrono::steady_clock::now() + std::chrono::microseconds(static_cast<long long>(ms * 1000.0));
        do {
            service();
            if (!in_.empty()) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while (std::chrono::steady_clock::now() < end);
    }
    online::LinkEnd& link() { return *link_; }
private:
    void service() {
        for (const auto& [from, to] : link_->take_moved())
            if (from == peer_) {
                std::printf("native_play: two-player: the other player's endpoint moved: %s -> %s\n", online::LinkEnd::endpoint(from).c_str(),
                            online::LinkEnd::endpoint(to).c_str());
                peer_ = to;
            }
        online::Addr ep;
        std::string p;
        while (link_->recv(&ep, &p))
            if (p.size() >= 2 && p[0] == '2' && p[1] == 'L' && ep == peer_) in_.emplace_back(p.begin() + 2, p.end());
    }
    std::unique_ptr<online::LinkEnd> link_;
    online::Addr peer_;
    std::deque<std::vector<std::uint8_t>> in_;
    std::atomic<bool> run_{false};
    std::thread net_;
};

namespace detail {
inline bool parse_key_hex(const std::string& s, online::Key32* out) {
    if (s.size() != 64) return false;
    for (std::size_t i = 0; i < 32; ++i) {
        unsigned v = 0;
        if (std::sscanf(s.c_str() + 2 * i, "%2x", &v) != 1) return false;
        (*out)[i] = static_cast<std::uint8_t>(v);
    }
    return true;
}
inline double now_ms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
// the session's card: slot 1 of a fresh temporary saves folder, holding `sav` (a .sav file's bytes)
inline bool store_card(const std::filesystem::path& root, const std::vector<std::uint8_t>& sav, std::string* why) {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    if (ec) { *why = "no temporary saves folder (" + ec.message() + ")"; return false; }
    save::Directories dirs;
    if (!sav.empty()) {
        const auto d = save::read_sav(sav, why);
        if (!d) return false;
        dirs = *d;
    }
    if (!save::store_profile(root, 1, dirs, why)) return false;
    if (std::FILE* f = b3io::fopen(root / "active-slot.txt", "w")) { std::fputs("1\n", f); std::fclose(f); }
    return true;
}
}  // namespace detail

// The environment a session sets or clears (its saves root, its one view, the online stack off) and what it was: every
// way back restores it -- the game after a session is the player's own (review 2026-12-20: the session's temporary card
// and its one view had stayed for the next start)
namespace session_env {
struct Saved { std::string name; std::optional<std::string> was; };
inline std::vector<Saved>& saved() { static std::vector<Saved> v; return v; }
inline void unset_os(const char* name) {
#ifdef _WIN32
    const std::wstring w(name, name + std::strlen(name));
    ::SetEnvironmentVariableW(w.c_str(), nullptr);
    ::_wputenv_s(w.c_str(), L"");
#else
    ::unsetenv(name);
#endif
}
inline void remember(const char* name) {
    for (const Saved& s : saved()) if (s.name == name) return;
    saved().push_back({name, b3io::getenv(name)});
}
inline void set(const char* name, const std::string& v) { remember(name); b3io::setenv(name, v); }
inline void unset(const char* name) { remember(name); unset_os(name); }
inline void restore() {
    for (const Saved& s : saved()) {
        if (s.was) b3io::setenv(s.name.c_str(), *s.was);
        else unset_os(s.name.c_str());
    }
    saved().clear();
}
// the session's own folder (its temporary card), gone with the session
inline std::filesystem::path& root() { static std::filesystem::path p; return p; }
inline void drop_root() {
    if (root().empty()) return;
    std::error_code ec;
    std::filesystem::remove_all(root(), ec);
    std::printf("native_play: two-player: the session's card folder %s\n", ec ? ("not removed (" + ec.message() + ")").c_str() : "removed");
    root().clear();
}
}  // namespace session_env

// The host's data for the session, sent before the boot after its card (eudisc: "dmgrig", its cars' damage fields):
// each provider gives {name, bytes}; both copies keep them as <session root>/session-<name>.bin, the session's
// B3NATIVE_TWO_PLAYER_DATA naming that folder (restored on the way back). Names: lower-case letters, digits, '-', '_'
// (1-32); at most 8 of at most 1 MiB each
using SessionBlob = std::pair<std::string, std::vector<std::uint8_t>>;
inline std::vector<std::function<SessionBlob()>>& blob_providers() {
    static std::vector<std::function<SessionBlob()>> v;
    return v;
}
namespace detail {
constexpr std::size_t kMaxBlobs = 8, kMaxBlob = 1u << 20;
inline bool blob_name_ok(const std::string& n) {
    if (n.empty() || n.size() > 32) return false;
    return std::all_of(n.begin(), n.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
}
inline bool write_blobs(const std::filesystem::path& root, const std::vector<SessionBlob>& blobs, std::string* why) {
    for (const auto& [name, bytes] : blobs) {
        std::FILE* f = b3io::fopen(root / ("session-" + name + ".bin"), "wb");
        if (!f) { *why = "the session's " + name + " could not be kept"; return false; }
        const bool ok = bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        std::fclose(f);
        if (!ok) { *why = "the session's " + name + " could not be kept"; return false; }
    }
    return true;
}
}  // namespace detail

// The link to the other copy, the card exchanged and stored at `session_root`: the transport for net::connect, or null
// and `why`. `my_card`: the host's own card (.sav bytes; empty: a fresh card); the joiner's is ignored.
inline std::unique_ptr<LinkTransport> connect_link(const Args& a, const online::PlayerKey& key, const std::string& name,
                                                   const std::vector<std::uint8_t>& my_card, const std::filesystem::path& session_root,
                                                   std::string* peer_text, std::string& why) {
    namespace on = online;
    auto link = std::make_unique<on::LinkEnd>();
    on::LinkEnd::Config c;
    c.host = a.host;
    c.bind_ip = 0;   // (every address: the hub's link was)
    c.port = a.port;
    c.key = &key;
    c.name = name;
    c.log = [](const std::string& l) { std::printf("native_play: two-player: link: %s\n", l.c_str()); };
    on::Key32 peer_key{};
    if (a.host) {
        if (!detail::parse_key_hex(a.peer_key, &peer_key)) { why = "the other player's key is not readable"; return nullptr; }
        c.first_index = c.last_index = 1;
        c.admit = [peer_key](const on::Key32& p) { return p == peer_key; };
    } else {
        if (!on::parse_addr(a.host_ep, 47100, &c.host_ep)) { why = "the host's address is not readable"; return nullptr; }
        if (!on::parse_fingerprint_hex(a.pin, &c.pin)) { why = "the host's key is not readable"; return nullptr; }
        c.pinned = true;
        c.want_index = 1;
    }
    // (the link outlives this function -- the session's transport: its callback's flag shared, not on this stack)
    const auto confirmed = std::make_shared<bool>(false);
    if (!a.host) c.confirmed = [confirmed](unsigned) { *confirmed = true; };
    link->set_threaded();   // (served on a network thread once the session runs: LinkTransport; until then pump() here)
    // (the port the hub's link had: on Windows the game before the restart may still be closing it -- tried for 5 s)
    for (int tries = 0; !link->open(c); ++tries) {
        if (tries >= 50) { why = "the link could not open its port"; return nullptr; }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    const std::string proof = net::code_proof(a.code);
    const double t0 = detail::now_ms();
    on::Addr peer;
    bool said = false, have_peer = false, card_ok = false;
    std::vector<std::uint8_t> card;
    std::vector<SessionBlob> my_blobs, got_blobs;   // (the host's session data: its own, and the joiner's copies)
    std::size_t blobs_expected = 0, blobs_done = 0, blob_size = 0;
    bool blobs_known = false;
    std::size_t card_size = 0, card_got = 0;
    bool card_size_known = false;
    on::Addr punch;
    const bool punching = a.host && on::parse_addr(a.peer_ep, 0, &punch);
    double punch_at = -1e9;
    while (detail::now_ms() - t0 < a.wait_s * 1000.0) {
        link->pump(1);   // (the socket read and the timers run: threaded, recv only takes what pump kept)
        if (punching && !have_peer && detail::now_ms() - punch_at >= 500) {   // (the host's router: the joiner's endpoint let in)
            link->send_raw(punch, "p");
            punch_at = detail::now_ms();
        }
        if (!a.host && *confirmed && !said) {   // (the joiner: the host's answer taken -- the session's code over the channel)
            link->send(c.host_ep, "2H" + proof);
            said = true;
            std::printf("native_play: two-player: the host's link answered; the session's code sent\n");
        }
        on::Addr ep;
        std::string p;
        while (link->recv(&ep, &p)) {
            if (p.size() < 2 || p[0] != '2') continue;   // (the session's own: "2" and a letter)
            p.erase(0, 1);
            if (a.host) {
                if (p[0] == 'H' && !have_peer) {
                    if (p.substr(1) != proof) { std::printf("native_play: two-player: a hello with another code (ignored)\n"); continue; }
                    peer = ep;
                    have_peer = true;
                    link->send(peer, "2h");
                    // the session's data (blob_providers), then the card -- the channel keeps their order
                    for (const auto& provide : blob_providers()) {
                        SessionBlob b = provide();
                        if (!detail::blob_name_ok(b.first) || b.second.size() > detail::kMaxBlob || my_blobs.size() >= detail::kMaxBlobs) {
                            std::printf("native_play: two-player: the session's data %s not sent (its name or size)\n", b.first.c_str());
                            continue;
                        }
                        my_blobs.push_back(std::move(b));
                    }
                    link->send(peer, "2n" + std::to_string(my_blobs.size()));
                    for (const auto& [name, bytes] : my_blobs) {
                        link->send(peer, "2d" + name + ":" + std::to_string(bytes.size()));
                        for (std::size_t off = 0; off < bytes.size(); off += 1000) {
                            const std::size_t n = std::min<std::size_t>(1000, bytes.size() - off);
                            link->send(peer, "2e" + std::string(reinterpret_cast<const char*>(bytes.data() + off), n));
                        }
                    }
                    // the card: its size, then pieces of at most 1000 bytes (the channel orders them)
                    char hdr[24];
                    std::snprintf(hdr, sizeof hdr, "2c%zu", my_card.size());
                    link->send(peer, hdr);
                    for (std::size_t off = 0; off < my_card.size(); off += 1000) {
                        const std::size_t n = std::min<std::size_t>(1000, my_card.size() - off);
                        link->send(peer, "2C" + std::string(reinterpret_cast<const char*>(my_card.data() + off), n));
                    }
                    std::printf("native_play: two-player: %s joined; the card sent (%zu bytes)\n", on::LinkEnd::endpoint(peer).c_str(), my_card.size());
                } else if (p[0] == 'K' && have_peer && ep == peer) {
                    card_ok = true;
                }
            } else {
                if (p[0] == 'h') { have_peer = true; peer = ep; }
                else if (p[0] == 'n') {   // (how many data the host sends before its card)
                    blobs_expected = std::strtoull(p.c_str() + 1, nullptr, 10);
                    if (blobs_expected > detail::kMaxBlobs) { why = "the host sent too much session data"; return nullptr; }
                    blobs_known = true;
                } else if (p[0] == 'd' && blobs_known && got_blobs.size() < blobs_expected) {
                    const std::size_t colon = p.find(':');
                    const std::string name = colon == std::string::npos ? std::string() : p.substr(1, colon - 1);
                    const std::size_t size = colon == std::string::npos ? 0 : std::strtoull(p.c_str() + colon + 1, nullptr, 10);
                    if (!detail::blob_name_ok(name) || size > detail::kMaxBlob) { why = "the host's session data is not readable"; return nullptr; }
                    got_blobs.push_back({name, {}});
                    blob_size = size;
                    if (blob_size == 0) ++blobs_done;
                } else if (p[0] == 'e' && !got_blobs.empty() && got_blobs.back().second.size() < blob_size) {
                    auto& b = got_blobs.back().second;
                    const std::size_t n = std::min<std::size_t>(p.size() - 1, blob_size - b.size());
                    b.insert(b.end(), p.begin() + 1, p.begin() + 1 + static_cast<std::ptrdiff_t>(n));
                    if (b.size() == blob_size) ++blobs_done;
                }
                else if (p[0] == 'c') {
                    card_size = std::strtoull(p.c_str() + 1, nullptr, 10);
                    if (card_size > (1u << 20)) { why = "the host's card is too large"; return nullptr; }   // (the game's saves: about 80 KB)
                    card_size_known = true;
                    card.clear();
                    card_got = 0;
                }
                else if (p[0] == 'C' && card_size_known && card.size() < card_size) {   // (pieces past the size said: not taken)
                    const std::size_t n = std::min<std::size_t>(p.size() - 1, card_size - card.size());
                    card.insert(card.end(), p.begin() + 1, p.begin() + 1 + static_cast<std::ptrdiff_t>(n));
                    card_got = card.size();
                }
                if (card_size_known && card_got >= card_size && !card_ok && blobs_known && blobs_done == blobs_expected) {
                    if (!detail::store_card(session_root, card, &why)) return nullptr;
                    if (!detail::write_blobs(session_root, got_blobs, &why)) return nullptr;
                    card_ok = true;
                    link->send(peer, "2K");
                    std::printf("native_play: two-player: the host's card taken (%zu bytes)", card.size());
                    for (const auto& [name, bytes] : got_blobs) std::printf("; its %s (%zu bytes)", name.c_str(), bytes.size());
                    std::printf("\n");
                }
            }
        }
        if (card_ok && have_peer) {
            if (a.host && (!detail::store_card(session_root, my_card, &why) || !detail::write_blobs(session_root, my_blobs, &why))) return nullptr;
            *peer_text = on::LinkEnd::endpoint(peer);
            return std::make_unique<LinkTransport>(std::move(link), peer);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    why = a.host ? (have_peer ? "the other player did not take the card" : "the other player did not answer")
                 : (*confirmed ? "the host did not send its card" : "the host did not answer");
    return nullptr;
}

// A session's own arguments taken out (a restart after the session: a normal game)
inline std::vector<std::string> without_session_args(const std::vector<std::string>& a) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].rfind("--two-player-", 0) == 0) { ++i; continue; }   // (each with its value)
        out.push_back(a[i]);
    }
    return out;
}

// The way back (no session before the boot, or the session ended): the game started again as a normal start, on the
// player's own save, with B3NATIVE_BOOT_TO as the session's (the host's START AT) and B3NATIVE_TWO_PLAYER_NOTE the reason
// (said to the player once the game is up). B3NATIVE_TWO_PLAYER_NO_RELAUNCH=1 (checks): the run only ends (2).
// The way back's note for why a session did not start: a code the game says in the player's language -- start:noanswer,
// start:language (the identity's "text": what the language settings decide), start:differs, start:lost
inline std::string note_for(const std::string& why) {
    const bool silent = why.find("did not answer") != std::string::npos || why.find("nobody joined") != std::string::npos ||
                        why.find("did not confirm") != std::string::npos || why.find("did not take") != std::string::npos ||
                        why.find("did not send") != std::string::npos || why.find("no answer") != std::string::npos;
    const bool text = why.find("language") != std::string::npos || why.find("text (") != std::string::npos;
    return silent ? "start:noanswer" : text ? "start:language" : why.find("differs") != std::string::npos ? "start:differs" : "start:lost";
}

inline int back_to_normal(const std::string& argv0, const std::vector<std::string>& args, const std::string& why) {
    session_env::restore();   // (the player's own saves, both views, online as it was)
    session_env::drop_root();
    const char* nr = std::getenv("B3NATIVE_TWO_PLAYER_NO_RELAUNCH");
    if (nr && *nr == '1') return 2;
    const char* bt = std::getenv("B3NATIVE_BOOT_TO");
    const int boot = bt && *bt ? std::atoi(bt) : 1;
    b3io::setenv("B3NATIVE_TWO_PLAYER_NOTE", note_for(why));
    std::printf("native_play: two-player: back to a normal start (%s)\n", why.c_str());
    std::fflush(stdout);
    runlog::finish();
    if (!relaunch(argv0, without_session_args(relaunch_args(args)), boot)) {
        std::fprintf(stderr, "native_play: two-player: the game could not be started again: start it from the launcher\n");
        return 2;
    }
    return 0;   // (Windows: the new process runs; this one ends)
}

}  // namespace b3native::twoplayer

#endif
