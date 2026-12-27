// b3lobby: the game's lobby as a server of its own (online M8; src/b3lobby/server.h). A community runs it; copies join it
// with the launcher's server list or `native_play --online-join <address>:<port>` (its invite code pins its key).
//
//   b3lobby [--bind ADDRESS] [--port N] [--name NAME] [--key-dir DIR] [--max-players N] [--hellos-per-s N]
//           [--datagrams-per-s N] [--log-addresses] [--verbose] [--seconds N]
//
// --bind: the address to answer on (default 127.0.0.1: this computer only; 0.0.0.0 for every interface). --key-dir: the
// server's own key (made there the first time; default ./b3lobby-key): copies that pin it know it is this server.
// --seconds: stop after that long (checks). Stops on Ctrl+C.
#include "server.h"

#include "online_code.h"

#include <atomic>
#include <chrono>
#include <ctime>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

namespace {
std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }
}  // namespace

int main(int argc, char** argv) {
    namespace on = b3native::online;
    b3lobby::Options o;
    std::string key_dir = "b3lobby-key";
    double seconds = 0;
    std::string test_invite;
    for (int i = 1; i < argc; ++i) {
        const std::string s = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) { std::fprintf(stderr, "b3lobby: %s needs a value\n", s.c_str()); std::exit(2); }
            return argv[++i];
        };
        if (s == "--bind") {
            std::uint16_t p;
            if (!on::parse_endpoint(next(), 1, &o.bind_ip, &p)) { std::fprintf(stderr, "b3lobby: --bind takes an IPv4 address\n"); return 2; }
        } else if (s == "--port") o.port = static_cast<std::uint16_t>(std::strtoul(next().c_str(), nullptr, 10));
        else if (s == "--name") o.name = next();
        else if (s == "--key-dir") key_dir = next();
        else if (s == "--max-players") o.max_players = static_cast<unsigned>(std::strtoul(next().c_str(), nullptr, 10));
        else if (s == "--hellos-per-s") o.hellos_per_s = static_cast<unsigned>(std::strtoul(next().c_str(), nullptr, 10));
        else if (s == "--datagrams-per-s") o.datagrams_per_s = static_cast<unsigned>(std::strtoul(next().c_str(), nullptr, 10));
        else if (s == "--log-addresses") o.log_addresses = true;
        else if (s == "--verbose") o.verbose = true;
        else if (s == "--seconds") seconds = std::strtod(next().c_str(), nullptr);
        else if (s == "--test-invite") test_invite = next();   // checks: IP:PORT/FINGERPRINT, a friend's invite every 12 s
        else if (s == "--help" || s == "-h") {
            std::printf("b3lobby [--bind ADDRESS] [--port N] [--name NAME] [--key-dir DIR] [--max-players N] [--hellos-per-s N]\n"
                        "        [--datagrams-per-s N] [--log-addresses] [--verbose] [--seconds N]\n");
            return 0;
        } else {
            std::fprintf(stderr, "b3lobby: unknown option %s (--help)\n", s.c_str());
            return 2;
        }
    }
    on::PlayerKey key;
    std::string why;
    if (!on::load_or_create_key(key_dir, &key, &why)) { std::fprintf(stderr, "b3lobby: no key in %s: %s\n", key_dir.c_str(), why.c_str()); return 1; }
    b3lobby::Server server;
    if (!server.open(o, key)) return 1;
    if (o.bind_ip != 0 && o.bind_ip != 0x7F000001u) {   // the code copies paste (it pins this server's key)
        on::InviteCode c;
        c.endpoints = {{o.bind_ip, server.port()}};
        c.pinned = true;
        c.host_key = on::key_fingerprint(key.pub);
        std::fprintf(stderr, "[b3lobby] invite code: %s\n", on::encode_invite(c).c_str());
    }
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    const auto start = std::chrono::steady_clock::now();
    auto next_count = start + std::chrono::seconds(60);
    auto next_invite = start + std::chrono::seconds(12);
    while (!g_stop) {
        server.step();
        const auto now = std::chrono::steady_clock::now();
        if (!test_invite.empty() && now >= next_invite) {   // (checks: this server as a friend inviting a copy)
            next_invite = now + std::chrono::seconds(12);
            const std::size_t sl = test_invite.find('/');
            std::uint32_t ip; std::uint16_t port; on::Fingerprint to;
            if (sl != std::string::npos && on::parse_endpoint(test_invite.substr(0, sl), 47100, &ip, &port) && on::parse_fingerprint_hex(test_invite.substr(sl + 1), &to)) {
                const std::uint64_t when = static_cast<std::uint64_t>(std::time(nullptr)) * 1000;
                server.send_raw(ip, port, on::make_invite(key, to, when, o.name));
                std::fprintf(stderr, "[b3lobby] test invite sent to %s\n", test_invite.substr(0, sl).c_str());
            }
        }
        if (seconds > 0 && now - start >= std::chrono::duration<double>(seconds)) break;
        if (now >= next_count) {
            next_count = now + std::chrono::seconds(60);
            std::fprintf(stderr, "[b3lobby] %zu players, %zu lobby sessions, %llu datagrams over the limits\n", server.players(), server.sessions(),
                         static_cast<unsigned long long>(server.dropped()));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    std::fprintf(stderr, "[b3lobby] stopped: %zu players, %zu lobby sessions\n", server.players(), server.sessions());
    return 0;
}
