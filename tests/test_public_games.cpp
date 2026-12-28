// test_public_games.cpp -- public games: the pick (QUICK MATCH) and the probes' pacing (src/native/public_games.h)
#include "public_games.h"
#include "test.h"

using namespace b3native::online;
using Endpoint = b3native::online::Addr;   // (IPv6 step f1: the DHT's endpoints are Addrs)
using b3native::online::Addr;

namespace {
PublicGame game(std::uint8_t players, std::uint8_t max, std::uint64_t ping, std::uint8_t flags = WhoGame::kGameOpen, std::uint8_t state = kWhoHosting) {
    PublicGame g;
    g.state = state;
    g.game.players = players;
    g.game.max = max;
    g.game.flags = flags;
    g.ping_ms = ping;
    return g;
}
}  // namespace

TEST(pick_open_then_ping_then_players) {
    std::vector<PublicGame> v;
    CHECK(pick_best(v) == -1);
    v.push_back(game(6, 6, 10));                                   // full
    v.push_back(game(2, 6, 5, 0));                                 // started (not open)
    v.push_back(game(2, 6, 5, WhoGame::kGameOpen, kWhoHosting | kWhoNotForYou));   // Friends only, not for this player
    v.push_back(game(2, 6, 5, WhoGame::kGameOpen, kWhoInLobby));   // not hosting
    PublicGame other = game(1, 6, 1);
    other.game.compat = kOnlineCompat + 1;                         // another build's
    v.push_back(other);
    CHECK(pick_best(v) == -1);                                     // (none joinable)
    v.push_back(game(1, 6, 120));
    v.push_back(game(3, 6, 40));
    v.push_back(game(5, 6, 40));                                   // (the same ping: the fuller game)
    v.push_back(game(4, 6, 90));
    CHECK(pick_best(v) == 7);
    CHECK(v[7].joinable() && !v[0].joinable() && !v[4].joinable());
}

// longdist item 5: FIND GAMES' rows -- nearest first, a game not timed last (found order kept on a tie), closed ones out,
// another mod set listed; MAX PING leaves out only the timed games over it (ANY none), counted; the cap
TEST(find_rows_by_ping_and_max_ping) {
    using V = std::vector<std::size_t>;
    std::vector<PublicGame> v;
    int over = -1;
    CHECK(find_rows(v, 0, 32, &over).empty() && over == 0);
    v.push_back(game(2, 6, 0));      // 0: not timed
    v.push_back(game(2, 6, 180));    // 1
    v.push_back(game(6, 6, 5));      // 2: full (not listed)
    v.push_back(game(2, 6, 40));     // 3
    v.push_back(game(2, 6, 0));      // 4: not timed (after 0: the found order)
    v.push_back(game(2, 6, 260));    // 5
    v.push_back(game(2, 6, 40));     // 6: the same ping as 3 (after it)
    PublicGame modded = game(2, 6, 100);
    modded.game.mods = 0x5;          // 7: another mod set: listed (marked MODDED by the caller)
    v.push_back(modded);
    v.push_back(game(2, 6, 150));    // 8: exactly at 150 (kept by MAX PING 150)
    CHECK(find_rows(v, 0, 32, &over) == V({3, 6, 7, 8, 1, 5, 0, 4}) && over == 0);           // (ANY: none left out)
    CHECK(find_rows(v, 100, 32, &over) == V({3, 6, 7, 0, 4}) && over == 3);                  // (180, 260, 150 out; not timed kept)
    CHECK(find_rows(v, 150, 32, &over) == V({3, 6, 7, 8, 0, 4}) && over == 2);
    CHECK(find_rows(v, 200, 32, &over) == V({3, 6, 7, 8, 1, 0, 4}) && over == 1);
    CHECK(find_rows(v, 0, 3, &over) == V({3, 6, 7}) && over == 0);                           // (the cap: the nearest kept)
    CHECK(find_rows(v, 100, 32) == V({3, 6, 7, 0, 4}));                                      // (no count wanted)
}

// longdist: nearby (under 100 ms) first, the fullest of those; only when none, the lowest ping beyond
TEST(pick_nearby_fullest_then_far_lowest) {
    std::vector<PublicGame> v;
    v.push_back(game(5, 6, 95));    // nearby, fuller
    v.push_back(game(2, 6, 20));    // nearby, closer
    v.push_back(game(5, 6, 160));   // far, as full
    CHECK(pick_best(v) == 0);       // (nearby: the fullest wins over the closest)
    v.push_back(game(5, 6, 60));
    CHECK(pick_best(v) == 3);       // (the same players: the lower ping)
    std::vector<PublicGame> far;
    far.push_back(game(5, 6, 300));
    far.push_back(game(1, 6, 150));
    far.push_back(game(3, 6, 150));
    CHECK(pick_best(far) == 2);     // (none nearby: the lowest ping, then the fuller)
}

// longdist: a far game found early does not stop QUICK MATCH: it waits on, and a nearby one found later wins; with only
// a far one it asks every candidate first (stopping only when nothing more can be found)
TEST(quick_waits_for_a_nearby_game) {
    for (int round = 0; round < 2; ++round) {
        PublicFinder f;
        f.start(0);
        f.quick(true);
        std::vector<std::pair<Endpoint, unsigned>> ranked;
        for (std::uint32_t i = 0; i < 10; ++i) ranked.push_back({Addr::v4(0x51000000u + i, 47100), 10 - i});
        std::vector<Endpoint> probed;
        std::uint64_t now = 0;
        for (; f.running() && now < 20000; now += 10) {
            f.tick(ranked, true, now, [&](const Endpoint& e) { probed.push_back(e); });
            if (probed.size() == 1 && f.games().empty()) f.answered(probed[0], game(4, 6, 180));             // far, at once
            if (round == 0 && probed.size() == 6 && f.games().size() == 1) f.answered(probed[5], game(2, 6, 45));   // nearby, later
        }
        if (round == 0) {
            CHECK(f.games().size() == 2 && now < PublicFinder::kFindMs && probed.size() >= 6);   // (on past the far one, stopped for the nearby)
            CHECK(pick_best(f.games()) == 1);
        } else {
            CHECK(f.games().size() == 1 && probed.size() == 10);           // (only a far one: every candidate asked first)
            CHECK(pick_best(f.games()) == 0);
        }
    }
}

TEST(probes_paced_and_capped) {
    PublicFinder f;
    f.start(1000);
    std::vector<std::pair<Endpoint, unsigned>> ranked;
    for (std::uint32_t i = 0; i < 200; ++i) ranked.push_back({Addr::v4(0x51000000u + i, 47100), 200 - i});
    ranked.push_back({Addr::v4(0x0A000001u, 47100), 999});   // (a private address from the DHT: never a candidate)
    std::vector<std::pair<Endpoint, std::uint64_t>> sent;
    std::uint64_t now = 1000;
    f.add(Addr::v4(0xC0A80105u, 47100), PublicGame::kFromLan);   // (the LAN's and a friend's: probed first, without the walk)
    f.add(Addr::v4(0x52000001u, 47100), PublicGame::kFromFriend);
    for (; f.running() && now < 30000; now += 10)
        f.tick(ranked, now >= 4000, now, [&](const Endpoint& e) { sent.emplace_back(e, now); });
    CHECK(f.done() && now - 1000 <= PublicFinder::kFindMs + 10);
    CHECK(f.candidates() <= PublicFinder::kMaxCandidates);
    CHECK(sent.size() == PublicFinder::kMaxProbes);
    CHECK(sent[0].first.ip4() == 0xC0A80105u && sent[1].first.ip4() == 0x52000001u);   // (before the walk is ready, 3 s in)
    CHECK(sent[2].second >= 4000);
    for (std::size_t i = 1; i < sent.size(); ++i) CHECK(sent[i].second - sent[i - 1].second >= 1000 / PublicFinder::kProbesPerS);
    for (const auto& [e, t] : sent) CHECK(e.ip4() != 0x0A000001u);
}

TEST(answers_only_from_probed_quick_stop) {
    PublicFinder f;
    f.start(0);
    f.quick(true);
    std::vector<std::pair<Endpoint, unsigned>> ranked;
    for (std::uint32_t i = 0; i < 10; ++i) ranked.push_back({Addr::v4(0x51000000u + i, 47100), 10 - i});
    std::vector<Endpoint> probed;
    std::uint64_t now = 0;
    f.answered(Addr::v4(0x51000009u, 47100), game(1, 6, 1));   // (not probed: a forged answer, ignored)
    CHECK(f.games().empty());
    for (; f.running() && now < 20000; now += 10) {
        f.tick(ranked, true, now, [&](const Endpoint& e) { probed.push_back(e); });
        if (probed.size() == 1 && f.games().empty()) f.answered(probed[0], game(2, 6, 30));
    }
    CHECK(f.games().size() == 1 && f.games()[0].ep == probed[0] && f.games()[0].source == PublicGame::kFromDht);
    CHECK(now <= 2000 + 400);   // (QUICK MATCH: an open game, then 2 s more for a better one)
    CHECK(pick_best(f.games()) == 0);
}

// the b3-lobby's list (lobby_client.h): its entries probed before the walk's, at once; an answer from another key than
// the listed one dropped when the list was the only source
TEST(lobby_candidates_first_and_their_keys) {
    PublicFinder f;
    f.start(0);
    Key32 k1{}, k2{};
    k1[0] = 1;
    k2[0] = 2;
    f.add(Addr::v4(0x51000001u, 47100), PublicGame::kFromLobby, &k1);
    f.add(Addr::v4(0x51000002u, 47100), PublicGame::kFromLobby, &k2);
    std::vector<std::pair<Endpoint, unsigned>> ranked{{Addr::v4(0x52000000u, 47100), 1}};
    std::vector<Endpoint> probed;
    std::uint64_t now = 0;
    for (; now < 1000; now += 10) f.tick(ranked, false, now, [&](const Endpoint& e) { probed.push_back(e); });
    CHECK(probed.size() == 2 && probed[0].ip4() == 0x51000001u && probed[1].ip4() == 0x51000002u);   // (the walk's: not before 3 s)
    PublicGame a = game(1, 6, 20), b = game(1, 6, 30);
    a.key = k1;
    b.key = k1;   // (the second endpoint answers with another key than its listing's)
    f.answered(probed[0], a);
    f.answered(probed[1], b);
    CHECK(f.games().size() == 1 && f.games()[0].ep.ip4() == 0x51000001u && f.games()[0].source == PublicGame::kFromLobby);
    // a stale entry at the same endpoint (another key, listed first) does not hide the live host's
    PublicFinder g;
    g.start(0);
    g.add(Addr::v4(0x51000003u, 47100), PublicGame::kFromLobby, &k2);
    g.add(Addr::v4(0x51000003u, 47100), PublicGame::kFromLobby, &k1);
    std::vector<Endpoint> p2;
    for (std::uint64_t t = 0; t < 500; t += 10) g.tick({}, false, t, [&](const Endpoint& e) { p2.push_back(e); });
    CHECK(p2.size() == 1);
    g.answered(p2[0], a);   // (key k1)
    CHECK(g.games().size() == 1);
}

TEST_MAIN("public games (public_games.h)")
