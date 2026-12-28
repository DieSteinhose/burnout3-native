// online_seats.h -- twoplayer: a game's seats by its mode, as the original has it. The original's CREATE GAME takes 2 to 8
// players (CB3OnlineGameCreateOptionsPage::Prepare, func_00399130: +0x94 = 2, +0x96 = 8), and its options page locks the
// modes by that count (func_003A03B0, +0x98..+0x9C): Team Crush and Double Impact only with 2, Race and Road Rage only
// up to 6, Party Crash always -- the two crash modes are two-player games (their score page a two-column table, their
// totals "theirs + mine"). Ours: 2 to 6 (the lobby's kMaxPlayers). One rule for CREATE GAME, GAME SETTINGS and START: a
// two-player mode has 2 seats, whatever the host's PLAYERS; any other mode the host's own choice. Pure (no game memory):
// tests/test_online_seats.cpp.
#ifndef B3NATIVE_ONLINE_SEATS_H
#define B3NATIVE_ONLINE_SEATS_H

namespace b3native::online_seats {

// the CREATE GAME mode index (the game options page's +0x6E4; the room's +0x14): 0 Race, 1 Road Rage, 2 Team Crush,
// 3 Double Impact, 4 Party Crash
inline bool two_player_mode(int mode) { return mode == 2 || mode == 3; }

// the game's seats for `mode` with the host's own PLAYERS `chosen` (2..6; outside: 6)
inline int seats_for(int mode, int chosen) {
    if (two_player_mode(mode)) return 2;
    return chosen >= 2 && chosen <= 6 ? chosen : 6;
}

// the options page's per-mode locks for a game of `players` (func_003A03B0's own rule): bit i set, mode i locked
inline unsigned locks_for(int players) {
    unsigned l = 0;
    if (players >= 7) l |= 1u << 0 | 1u << 1;
    if (players != 2) l |= 1u << 2 | 1u << 3;
    return l;
}

// GAME SETTINGS' SAVE with `in_room` players in the room: a two-player mode refused with three or more (the game's own
// "not for a game of this size" line); anything else allowed
inline bool settings_allowed(int mode, int in_room) { return !two_player_mode(mode) || in_room <= 2; }

// the host's START: a two-player mode with more than two in the room (one who joined as the mode changed: the lobby
// never sets the seats below its players) refused
inline bool start_allowed(int mode, int in_room) { return !two_player_mode(mode) || in_room <= 2; }

}  // namespace b3native::online_seats

#endif
