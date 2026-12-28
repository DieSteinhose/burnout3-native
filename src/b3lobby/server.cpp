#include "server.h"

#include <cctype>
#include <cstdio>

namespace b3lobby {

namespace on = b3native::online;

std::string without_addresses(const std::string& line) {
    std::string out;
    std::size_t i = 0;
    while (i < line.size()) {
        // four numbers of 1-3 digits with dots, then an optional :port
        std::size_t j = i;
        int parts = 0;
        bool ok = !(i > 0 && (std::isalnum(static_cast<unsigned char>(line[i - 1])) || line[i - 1] == '.'));
        while (ok && parts < 4) {
            std::size_t d = 0;
            while (j < line.size() && std::isdigit(static_cast<unsigned char>(line[j])) && d < 4) { ++j; ++d; }
            if (d == 0 || d > 3) { ok = false; break; }
            ++parts;
            if (parts < 4) {
                if (j < line.size() && line[j] == '.') ++j;
                else { ok = false; break; }
            }
        }
        if (ok && parts == 4 && !(j < line.size() && (std::isdigit(static_cast<unsigned char>(line[j])) || line[j] == '.'))) {
            if (j < line.size() && line[j] == ':' && j + 1 < line.size() && std::isdigit(static_cast<unsigned char>(line[j + 1]))) {
                ++j;
                while (j < line.size() && std::isdigit(static_cast<unsigned char>(line[j]))) ++j;
            }
            out += "<address>";
            i = j;
            continue;
        }
        out += line[i++];
    }
    return out;
}

void Server::say(const std::string& s) const {
    const std::string t = opt_.log_addresses ? s : without_addresses(s);
    if (opt_.log) opt_.log(t);
    else std::fprintf(stderr, "[b3lobby] %s\n", t.c_str());
}

bool Server::open(const Options& o, const on::PlayerKey& key) {
    opt_ = o;
    key_ = key;
    if (opt_.max_players < 1) opt_.max_players = 1;
    if (opt_.max_players > on::kMaxPlayerIndex) opt_.max_players = on::kMaxPlayerIndex;
    on::LinkEnd::Config c;
    c.host = true;
    c.bind_ip = o.bind_ip;
    c.port = o.port;
    c.key = &key_;
    c.name = on::clean_name(o.name);
    c.first_index = 1;
    c.last_index = opt_.max_players;
    c.max_peers = 2 * static_cast<std::size_t>(opt_.max_players) + 8;
    c.sim = o.sim;
    c.hellos_per_s = o.hellos_per_s;
    c.datagrams_per_s = o.datagrams_per_s;
    c.keyed_datagrams_per_s = o.datagrams_per_s ? std::max(2000u, o.datagrams_per_s) : 0;   // (a keyed session's ceiling)
    c.log = [this](const std::string& t) { say(t); };
    remote_ = on::RemoteSessions(4, 4 * static_cast<std::size_t>(opt_.max_players), false);   // (clients: each makes its own games here)
    lobby_.set_max_games(opt_.max_players);
    remote_.log = [this](const std::string& t) { say(t); };
    if (!link_.open(c)) {
        say("cannot open port " + std::to_string(o.port) + " on " + on::LinkEnd::endpoint(on::Addr::v4(o.bind_ip, o.port)));
        return false;
    }
    say("open: port " + std::to_string(link_.port()) + ", up to " + std::to_string(opt_.max_players) + " players; this server is " +
        on::display_name(c.name, key_.number) + " (key " + on::fingerprint_hex(on::key_fingerprint(key_.pub)) + ")");
    return true;
}

void Server::step() {
    auto route = [this](std::uint32_t sid, const std::vector<on::Frame>& fr) {
        for (const on::Frame& f : fr) remote_.send(link_, f.to ? f.to : sid, f);
    };
    on::Addr ep;
    std::string d;
    while (link_.recv(&ep, &d)) {
        // (finding 3, the review's check: a move made by this very recv's reads -- no network thread -- is applied before its
        // payloads from the new endpoint reach the sessions; else they found none there and were lost)
        for (const auto& [from, to] : link_.take_moved()) remote_.peer_moved(from, to);
        if (hub_.on_payload(link_, ep, d, -1, nullptr)) continue;   // a pair's datagrams passed on (the relay)
        remote_.on_payload(link_, lobby_, ep, d, route);
    }
    link_.tick();
    for (const auto& [from, to] : link_.take_moved()) remote_.peer_moved(from, to);   // (finding 3)
    for (const on::Addr& lost : link_.take_lost()) remote_.peer_lost(lobby_, lost, route);
    for (const std::string& l : lobby_.take_log())   // (drained each turn: the lobby keeps nothing it has logged)
        if (opt_.verbose) say(l);
}

}  // namespace b3lobby
