// public_games.cpp -- public games (public_games.h)
#include "public_games.h"
#include "sha256.h"
#include <algorithm>

namespace b3native::online {

dht::Id public_games_hash(std::uint8_t compat) {
    std::string m = "b3online/" + std::to_string(dht::kOnlineDhtVersion) + "/public/" + std::to_string(compat);
    const auto h = b3native::sha256(m.data(), m.size());
    dht::Id id{};
    std::copy(h.begin(), h.begin() + 20, id.begin());
    return id;
}

bool PublicGame::joinable(std::uint64_t my_mods) const {
    return game.mods == my_mods && (state & 0x7F) == kWhoHosting && !(state & kWhoNotForYou) && (game.flags & WhoGame::kGameOpen) && game.compat == kOnlineCompat &&
           game.max > 0 && game.players < game.max;
}

std::vector<std::size_t> find_rows(const std::vector<PublicGame>& games, int max_ping, std::size_t cap, int* over) {
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < games.size(); ++i) order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const std::uint64_t pa = games[a].ping_ms ? games[a].ping_ms : ~0ull, pb = games[b].ping_ms ? games[b].ping_ms : ~0ull;
        return pa < pb;
    });
    std::vector<std::size_t> rows;
    int left_out = 0;
    for (std::size_t i : order) {
        const PublicGame& g = games[i];
        if (!g.joinable(g.game.mods) || rows.size() >= cap) continue;
        if (max_ping > 0 && g.ping_ms > static_cast<std::uint64_t>(max_ping)) { ++left_out; continue; }
        rows.push_back(i);
    }
    if (over) *over = left_out;
    return rows;
}

int pick_best(const std::vector<PublicGame>& games, std::uint64_t my_mods) {
    int best = -1;
    for (std::size_t i = 0; i < games.size(); ++i) {
        const PublicGame& g = games[i];
        if (!g.joinable(my_mods)) continue;
        if (best < 0) { best = static_cast<int>(i); continue; }
        const PublicGame& b = games[static_cast<std::size_t>(best)];
        // longdist: nearby (under kNearMs) before far; among nearby the fullest (then the lower ping); among far the
        // lowest ping (then the fuller)
        const bool gn = g.ping_ms < kNearMs, bn = b.ping_ms < kNearMs;
        bool better;
        if (gn != bn) better = gn;
        else if (gn) better = g.game.players != b.game.players ? g.game.players > b.game.players : g.ping_ms < b.ping_ms;
        else better = g.ping_ms != b.ping_ms ? g.ping_ms < b.ping_ms : g.game.players > b.game.players;
        if (better) best = static_cast<int>(i);
    }
    return best;
}

void PublicFinder::start(std::uint64_t now) {
    *this = PublicFinder{};
    running_ = started_ = true;
    start_ = now;
}

void PublicFinder::add(const Addr& e, std::uint8_t source, const Key32* key) {
    if (!running_ || cand_.size() >= kMaxCandidates || (source == PublicGame::kFromDht && !dht::usable(e))) return;
    if (key) keys_.push_back({e, *key});
    for (auto& [c, s] : cand_)
        if (c == e) { s |= source; return; }
    // (friends and the LAN before the walk's: they are probed first)
    const auto at = source == PublicGame::kFromDht ? cand_.end()
                                                   : std::find_if(cand_.begin(), cand_.end(), [](const auto& c) { return c.second == PublicGame::kFromDht; });
    cand_.insert(at, {e, source});
}

void PublicFinder::tick(const std::vector<std::pair<Addr, unsigned>>& ranked, bool walk_done, std::uint64_t now, const Probe& probe) {
    if (!running_) return;
    for (const auto& [e, n] : ranked) add(e, PublicGame::kFromDht);
    if (now - start_ >= kFindMs) { running_ = false; return; }
    // longdist: QUICK MATCH stops early for nearby games only (4 of them, or 2 s after the first for a better one); a far
    // game found early waits the whole window, so a nearby one found later wins
    std::size_t near = 0;
    for (const PublicGame& g : games_) near += g.joinable() && g.ping_ms < kNearMs;
    if (quick_ && (near >= 4 || (near && now - first_near_ >= 2000))) { running_ = false; return; }
    // (the walk's endpoints once it is over or 3 s in: ranked by then; friends and the LAN's at once)
    const bool walk_ready = walk_done || now - start_ >= 3000;
    const Addr* next = nullptr;
    for (const auto& [e, s] : cand_) {
        if (std::find(probed_.begin(), probed_.end(), e) != probed_.end()) continue;
        if (s == PublicGame::kFromDht && !walk_ready) continue;
        next = &e;
        break;
    }
    if (next && probed_.size() < kMaxProbes && (probed_.empty() || now - last_probe_ >= 1000 / kProbesPerS)) {
        probed_.push_back(*next);
        last_probe_ = now;
        probe(*next);
        return;
    }
    if (walk_done && (!next || probed_.size() >= kMaxProbes) && (probed_.empty() || now - last_probe_ >= kProbeWaitMs)) running_ = false;
}

void PublicFinder::answered_lan(const Addr& from, const PublicGame& g) {
    if (!running_) return;
    std::size_t lan = 0;
    for (const PublicGame& x : games_) {
        if (x.ep == from) return;
        lan += x.source == PublicGame::kFromLan;
    }
    if (lan >= 16) return;
    PublicGame a = g;
    a.ep = from;
    a.source = PublicGame::kFromLan;
    games_.push_back(a);
    if (a.joinable() && !first_open_) first_open_ = std::max<std::uint64_t>(last_probe_, start_ + 1);
    if (a.joinable() && a.ping_ms < kNearMs && !first_near_) first_near_ = std::max<std::uint64_t>(last_probe_, start_ + 1);
}

void PublicFinder::answered(const Addr& from, const PublicGame& g) {
    if (!started_ || std::find(probed_.begin(), probed_.end(), from) == probed_.end()) return;
    for (const PublicGame& x : games_) if (x.ep == from) return;   // (one answer an endpoint)
    PublicGame a = g;
    a.ep = from;
    for (const auto& [c, s] : cand_) if (c == from) a.source = s;
    if (a.source == PublicGame::kFromLobby) {   // (the lobby's only: one of the keys listed there, or dropped; a stale
        bool listed = false, any = false;      // entry may list another key at the same address)
        for (const auto& [e, k] : keys_)
            if (e == from) { any = true; listed = listed || k == a.key; }
        if (any && !listed) return;
    }
    games_.push_back(a);
    if (a.joinable() && !first_open_) first_open_ = std::max<std::uint64_t>(last_probe_, 1);
    if (a.joinable() && a.ping_ms < kNearMs && !first_near_) first_near_ = std::max<std::uint64_t>(last_probe_, 1);
}

}  // namespace b3native::online
