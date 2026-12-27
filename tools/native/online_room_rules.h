// online_room_rules.h -- onlscreens (the read-through's W21-W25): who can join a game the port makes by its own steps. One
// truth: the platform's flag (platform::online_friends_only(): what the link admits and the lobby lists), set when a game
// is made, by the ROOM's OPTIONS (WHO CAN JOIN) and by GAME SETTINGS' SAVE. A rematch makes the last game again as it
// stands now -- changed in the ROOM or not; INVITE makes a Friends only game, QUICK MATCH one for Anyone; anything not
// known is Friends only. (Before: the rematch read a copy taken when the game was made, so a change in the ROOM was undone
// at the next "To the room" (W22, W23), and the rematch flag, never cleared, made an INVITE's game from the hub with the
// last game's setting -- open to Anyone (W21).)
#ifndef B3NATIVE_ONLINE_ROOM_RULES_H
#define B3NATIVE_ONLINE_ROOM_RULES_H

#include <cstdint>
#include <string>
#include <vector>

namespace b3native::online_room {

enum class MadeBy { kRematch, kQuickMatch, kInvite };

// WHO CAN JOIN for a game made by the port's own steps: 1 Friends only, 0 Anyone. `known`: the platform's flag has been
// set for this session's last game (made, or changed in the ROOM); `friends_only_now`: that flag.
inline int who_can_join(MadeBy by, bool known, bool friends_only_now) {
    switch (by) {
    case MadeBy::kRematch: return !known || friends_only_now ? 1 : 0;
    case MadeBy::kQuickMatch: return 0;
    case MadeBy::kInvite: break;
    }
    return 1;
}

// Why a game is being made: handed over with the order to make it (a flag left set -- the rematch's
// -- must not decide who can join a game made for another reason, e.g. after the guard took a host from his rematch's
// ROOM to the hub past leave_room). kForm: the player's own CREATE GAME / GAME SETTINGS, its WHO CAN JOIN row his choice.
enum class Why { kNone, kRematch, kInvite, kQuickMatch, kForm };

// WHO CAN JOIN for a game made for `why`: 1 Friends only, 0 Anyone, -1 the form's own row (the player's choice)
inline int who_for(Why why, bool known, bool friends_only_now) {
    switch (why) {
    case Why::kRematch: return who_can_join(MadeBy::kRematch, known, friends_only_now);
    case Why::kQuickMatch: return who_can_join(MadeBy::kQuickMatch, known, friends_only_now);
    case Why::kForm: return -1;
    case Why::kInvite:
    case Why::kNone: break;
    }
    return who_can_join(MadeBy::kInvite, known, friends_only_now);
}

// TAKEDOWNS (online RACE) for a game made for `why`: 1 Easier, 0 Original (the game's rule), -1 kept -- a rematch's is
// its last game's, the form's the player's row (set as CREATE / SAVE takes it); QUICK MATCH and an invite's game: Original
inline int takedowns_for(Why why) {
    switch (why) {
    case Why::kRematch:
    case Why::kForm: return -1;
    case Why::kInvite:
    case Why::kQuickMatch:
    case Why::kNone: break;
    }
    return 0;
}

// A game made for `why` starts with an empty ROOM chat -- the host's last game's lines are not its (review: from RESULTS to
// his hub and a new game, the same lobby, neither online_leave nor leave_room cleared them); a rematch keeps the chat
inline bool new_game_clears_chat(Why why) { return why != Why::kRematch; }

// WHO CAN JOIN known: set when the player made or changed her own game's; forgotten the moment she joins another's game,
// so an earlier game of her own never speaks for a later one
struct WhoKnown {
    bool known = false;
    bool was_joining = false;
    void set() { known = true; }
    void frame(bool joining) {   // (every frame: joining() -- this copy's lobby another host's)
        if (joining && !was_joining) known = false;
        was_joining = joining;
    }
};

// Road Rage's Start with a team empty: refused, as the game's own room does [C CB3OnlineLobbyPage::RebuildList 0x312420:
// +0x13AB a BLUE player there, +0x13AA a RED one; neither: +0x13A5 off, no START; its prompt func_00312A60: BLUE first]
// -- the game's words: 3118 NEED MORE PLAYERS ON BLUE TEAM, 3119 ... ON RED TEAM; 0: it may start (5 against 1 may)
inline int road_rage_start_refusal(bool any_blue, bool any_red) {
    if (!any_blue) return 3118;
    if (!any_red) return 3119;
    return 0;
}

// The host's Start, against the game's own start conditions (CB3OnlineLobbyPage::Update's case 17, 0x316E80: it launches
// only with +0x13A4 -- every player's NAT data finalised, UpdateNATData -- and +0x13A5 -- every player with a car the room
// allows, func_00312420 -- and more than one player; otherwise it goes back to the listed room, mode 12, saying nothing).
// Both stay false from a player's join until that player has picked a car (and a frame or two after), so a Start pressed
// while someone is still on car select was refused in silence. What the Start says instead, and whom it names: the first
// joiner without a car; else, the NAT data missing, the first joiner not linked yet -- or, none found, the one joiner when
// there is exactly one (the NAT condition also asks the link layer itself); else a reason not known.
enum class StartBlock { kNone, kChoosingCar, kConnecting, kUnknown };
struct StartJoiner { std::string name; bool has_car = false, linked = false; };
inline StartBlock start_block(bool nat_done, bool cars_done, int players, const std::vector<StartJoiner>& joiners, std::string& name) {
    name.clear();
    if (nat_done && cars_done && players > 1) return StartBlock::kNone;
    if (!cars_done)
        for (const StartJoiner& j : joiners)
            if (!j.has_car) { name = j.name; return StartBlock::kChoosingCar; }
    if (!nat_done) {
        for (const StartJoiner& j : joiners)
            if (!j.linked) { name = j.name; return StartBlock::kConnecting; }
        if (cars_done && joiners.size() == 1) { name = joiners[0].name; return StartBlock::kConnecting; }
    }
    return StartBlock::kUnknown;
}

// A rematch's player params (rematch_params_hook.h): the flags the game built after car select -- its car and paint right,
// the row's other bits the new game's empty ones -- get the player's own low bits from their last real send (bit 1 the
// Road Rage team), bit 0 set as every such send has it
inline std::uint32_t rematch_flags(std::uint32_t built, std::uint32_t last) { return (built & 0xFF000000u) | (last & 0x00FFFFFEu) | 1u; }
// a real send: a car in it, and flags not the empty row's (-1's low bits)
inline bool real_send(std::uint32_t car_lo, std::uint32_t car_hi, std::uint32_t flags) {
    return !(car_lo == 0 && car_hi == 0) && !(car_lo == 0xFFFFFFFFu && car_hi == 0xFFFFFFFFu) && (flags & 0x00FFFFFFu) != 0x00FFFFFFu;
}

// A friend's invite holds -- its question may open, and its Yes joins -- only while: younger than its life (its own time
// in the item: online_leave empties the platform's list, so the item judges), not the game the player is already in,
// INVITES still on (Off drops them without a word) and its sender still a friend. Else it goes quietly, as a No does
struct InviteNow {
    std::uint64_t now = 0, at = 0, life = 0;
    bool same_game = false, invites_on = true, still_friend = true;
};
inline bool invite_holds(const InviteNow& i) {
    return i.now - i.at <= i.life && !i.same_game && i.invites_on && i.still_friend;
}

// the ROOM's OPTIONS actions (CHANGE CAR, GAME SETTINGS, SWITCH TEAMS) only while the room is listed -- its mode 1, no launch
// begun [C CB3OnlineLobbyPage +0x13AC: 0x11 / 0xB the launch]: the game's own OPTIONS list stops there, and an action's mode
// written over the launch's took the player to car select, out of the race the others load
inline bool room_options_allowed(unsigned room_mode) { return room_mode == 1; }
// a hosting friend's Join, answered Yes: into its game only while it still hosts (its game's endpoint known) -- a game gone
// while the question was up is said at once, never 30 s of CONNECTING to nobody
enum class FriendJoin { kJoin, kGameGone };
inline FriendJoin friend_join_on_yes(const std::string& endpoint) { return endpoint.empty() ? FriendJoin::kGameGone : FriendJoin::kJoin; }
}  // namespace b3native::online_room

#endif
