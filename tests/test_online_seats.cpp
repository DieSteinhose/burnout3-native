// test_online_seats.cpp -- a game's seats by its mode (tools/native/online_seats.h): Team Crush and Double Impact are
// two-player games, as the original has them
#include "online_seats.h"
#include "test.h"

using namespace b3native::online_seats;

TEST(two_player_modes_have_two_seats) {
    for (int chosen = 2; chosen <= 6; ++chosen) {
        CHECK(seats_for(2, chosen) == 2 && seats_for(3, chosen) == 2);                 // (Team Crush, Double Impact)
        CHECK(seats_for(0, chosen) == chosen && seats_for(1, chosen) == chosen && seats_for(4, chosen) == chosen);
    }
    CHECK(seats_for(0, 0) == 6 && seats_for(4, 9) == 6);   // (not chosen, or out of range: 6)
    // a two-player mode and back: the host's own number again (the seats say 2 only while the mode holds them)
    const int chosen = 4;
    CHECK(seats_for(2, chosen) == 2 && seats_for(0, chosen) == 4);
}

TEST(the_games_own_locks) {
    // func_003A03B0: Team Crush / Double Impact only with 2; Race / Road Rage locked at 7+; Party Crash never
    CHECK(locks_for(2) == 0);
    for (int n = 3; n <= 6; ++n) CHECK(locks_for(n) == (1u << 2 | 1u << 3));
    CHECK(locks_for(7) == 0xFu && locks_for(8) == 0xFu);
    // the seats our rule gives always leave the mode chosen free
    for (int mode = 0; mode < 5; ++mode)
        for (int chosen = 2; chosen <= 6; ++chosen) CHECK((locks_for(seats_for(mode, chosen)) >> mode & 1u) == 0);
    // PLAYERS 2 by hand: all five modes free
    for (int mode = 0; mode < 5; ++mode) CHECK((locks_for(seats_for(mode, 2)) >> mode & 1u) == 0 && locks_for(2) == 0);
}

TEST(game_settings_and_start) {
    for (int in_room = 1; in_room <= 6; ++in_room) {
        CHECK(settings_allowed(2, in_room) == (in_room <= 2) && settings_allowed(3, in_room) == (in_room <= 2));
        CHECK(start_allowed(2, in_room) == (in_room <= 2) && start_allowed(3, in_room) == (in_room <= 2));
        CHECK(settings_allowed(0, in_room) && settings_allowed(1, in_room) && settings_allowed(4, in_room));
        CHECK(start_allowed(0, in_room) && start_allowed(4, in_room));
    }
    CHECK(two_player_mode(2) && two_player_mode(3) && !two_player_mode(0) && !two_player_mode(1) && !two_player_mode(4) && !two_player_mode(-1));
}

TEST_MAIN("a game's seats by its mode (online_seats.h)")
