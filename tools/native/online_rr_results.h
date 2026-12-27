// online_rr_results.h -- onlscreens (the read-through's W3): Road Rage's own results, for our RESULTS. The game's second
// results page (CB3RoadRageResultsPage, 0x01E958E0; Prepare 0x3BA5E0, AddRaceTime 0x3BA4E0, its table 0x3B9880 /
// 0x3B9B60 / 0x3B90E0) shows the two teams (BLUE first), each player's SURVIVED / ELIMINATED or time, and a bonus; our
// RESULTS covers it, so it shows the same from the same records. Pure: the caller reads the game's memory.
#ifndef B3NATIVE_ONLINE_RR_RESULTS_H
#define B3NATIVE_ONLINE_RR_RESULTS_H

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace b3native::online_rr {

// One of the game's sorted results records (0x01EA5470, 8 x 56 bytes): +0 used, +1 team (0 BLUE, 1 RED: the car's
// +0x1160), +2 eliminated (the score's +0xA1: a BLUE car's finish state 2 out of time or 3 retired, func_00155A40), +3 a
// time shown (+0xA2: a BLUE car's state 1, the goal reached), +8 the time, +0x10 the player's takedowns (the score's
// +0x68, counted by CB3Score::OnTakeDown 0x001553F0 -- its page draws an icon for it, capped at 5; here the count as it
// is), +0x2C the bonus, +0x34 the name's address -- the player's own
// (AddRaceTimes 0x3F8040 / 0x3F7AE0: this copy's result &D_01E3D558, another player's &record->field_4 of its network
// player record). +0xC differs between copies: not read.
struct Record {
    bool used = false, eliminated = false, has_time = false;
    int team = 0;
    float time_s = 0;
    int bonus = 0;
    int takedowns = 0;
    std::uint32_t name_at = 0;
    bool gone = false;   // (the caller's: the player left -- no car for the record, or its player gone from the race)
};
constexpr std::uint32_t kOwnName = 0x01E3D558u;   // (this copy's own result's name)

// A race car of the list: its address, whether it is this copy's own, and its network player's id (who+8; 0: none)
struct Car {
    std::uint32_t car = 0;
    bool me = false;
    std::uint32_t player_id = 0;
};

// The car a record belongs to -- by the name's address, never its text (two players may share a name): this copy's own
// at kOwnName; else the network player record the address is in (address - 4), whose +0 is the player's id
// (GetPlayerRecordByID 0x26DDC0), matched against each car's network player. `id_at(address)`: the game's u32 there.
// 0: none.
template <class Load>
std::uint32_t car_of(const Record& r, const std::vector<Car>& cars, Load id_at) {
    if (!r.used || !r.name_at) return 0;
    if (r.name_at == kOwnName) {
        for (const Car& c : cars)
            if (c.me) return c.car;
        return 0;
    }
    const std::uint32_t id = id_at(r.name_at - 4);
    for (const Car& c : cars)
        if (!c.me && c.player_id && c.player_id == id) return c.car;
    return 0;
}

enum class Status { kNone, kTime, kSurvived, kEliminated, kTakedowns };
// What the game's table shows in a row's status column (0x3B90E0): a BLUE row (team 0) its time if +3, else
// ELIMINATED (+2) or SURVIVED; a RED row its takedowns (the game's icon for them: here TAKEDOWNS and the count, 882)
inline Status status_of(const Record& r) {
    if (!r.used) return Status::kNone;
    if (r.team != 0) return Status::kTakedowns;
    if (r.has_time) return Status::kTime;
    return r.eliminated ? Status::kEliminated : Status::kSurvived;
}

// Who won -- the game's own rule (the online Road Rage update, func_0038F830): a BLUE car at the goal (its time shown, not
// eliminated) wins it for BLUE -- the REDs then lose (state 4) and the BLUEs still open survive (5); every BLUE car
// eliminated, retired or gone wins it for RED. Anything else, or no BLUE car known at all: still open. One function for the
// heading and for the records (mods), so the two never differ. What it must be given:
//   `recs`: the used records of the results page (0x01EA5470: +0 used, +1 team, +2 eliminated, +3 has_time), each with
//           `gone` set when its player left the race (by who the caller saw leave -- our latch, rr_latched_ / the rows'
//           left -- never from a record's absence);
//   `blue_driving`: the BLUE cars of the race that have NO record yet and did not leave. A MISSING RECORD MEANS STILL
//           DRIVING: the page adds a player only once finished (func_003F7AE0: the own score's +8 != 0, another's network
//           record +0x4C set and +0x4D not), so a BLUE car with no record keeps the match open; one that left without a
//           record counts as gone (not in this count);
//   `blue_known`: every BLUE car of the race, gone ones included -- the team taken once per race, when the game sets it
//           (the car's +0x1160, written by CB3OnlineRoadRageRaceLogic's OnWorldPrepared func_0038EEE0: RED 1, BLUE 0).
//           BLUE known and none open: RED won (a lone BLUE who quit without a record); no BLUE known at all: open.
// `by_gone` (when given): whether a "left" took part in the answer -- a RED win that counts a BLUE player out only because
// they left (a record marked gone, or a BLUE car known with no record and not driving). Finished and retired cars do not
// go back; a "left" can be a moment's misreading (a car list torn down), so the gate wants two reads for those
enum class Winner { kOpen, kBlue, kRed };
inline Winner winner(const std::vector<Record>& recs, int blue_driving, int blue_known, bool* by_gone = nullptr) {
    bool any_blue = blue_driving > 0 || blue_known > 0, blue_open = blue_driving > 0, gone = false;
    int blue_recs = 0;
    if (by_gone) *by_gone = false;
    for (const Record& r : recs) {
        if (!r.used || r.team != 0) continue;
        any_blue = true;
        ++blue_recs;
        if (r.has_time && !r.eliminated) return Winner::kBlue;
        if (!r.eliminated && !r.gone) blue_open = true;
        if (!r.eliminated && r.gone) gone = true;
    }
    if (blue_known > blue_recs + blue_driving) gone = true;   // (a BLUE car known, with no record, not driving: it left)
    const Winner w = any_blue && !blue_open ? Winner::kRed : Winner::kOpen;
    if (by_gone) *by_gone = w == Winner::kRed && gone;
    return w;
}
// The heading for a player of `team`: the game's own word while the match is open (`game_word`: what its finished event
// picked -- Timed Out, RETIRED, RESULTS, YOU WON / YOU LOST); once decided YOU WON (876) / YOU LOST (877) by the
// player's team, but RETIRED (858) stays for who retired; 0: nothing to show
constexpr std::uint32_t kWordWon = 876, kWordLost = 877, kWordRetired = 858;
inline std::uint32_t heading_word(Winner w, int team, std::uint32_t game_word) {
    if (game_word == kWordRetired || w == Winner::kOpen || (team != 0 && team != 1)) return game_word;
    return (w == Winner::kBlue) == (team == 0) ? kWordWon : kWordLost;
}

// The race's decided answer (BLUE or RED; kOpen: not decided), kept once decided while its cars were there -- at the
// report they are gone, and every record would read as gone -- and cleared as the next race begins (online_ui.h
// rr_race_frame). A copy that left before the decision has none. mods reads it with decided()
inline std::atomic<int>& decided_store() {
    static std::atomic<int> w{0};
    return w;
}
inline Winner decided() { return static_cast<Winner>(decided_store().load()); }
// keep `w` if it decides and nothing was decided yet; once decided, it stays
inline void keep_decided(Winner w) {
    int open = static_cast<int>(Winner::kOpen);
    if (w != Winner::kOpen) decided_store().compare_exchange_strong(open, static_cast<int>(w));
}
// Whether a read may decide (one rule for every caller): only a read taken while it may (the results page in its state
// 5, this copy not leaving, its host there and its link up -- cars and their "left" flags go then, and a read between
// "some gone" and "all gone" would take an open race for RED). An answer from finished and retired cars alone (`by_gone`
// false: those do not go back) is kept at once; one a "left" took part in only when two counted reads in a row, 30
// VBlanks or more apart, agree. What a screen shows may use the present read at once
// Whether a read may go to the gate: the results page in its state 5 and this copy not leaving; with the host gone, done
// or not heard (the player list may empty, every other car then "left" for good) only an answer from finished and
// retired cars alone -- those records are not torn down with the list, and the game never marks a dropped player's car
// retired (SetFinished's callers: the player's own finish message, its car packet, the time-out)
inline bool may_read(bool page5, bool leaving, bool host_lost, bool by_gone) {
    return page5 && !leaving && (!by_gone || !host_lost);
}
struct DecideGate {
    Winner prev = Winner::kOpen;
    std::uint64_t prev_at = 0;
    bool have = false;
    void clear() { *this = DecideGate{}; }
    void read(Winner w, std::uint64_t now, bool may, bool by_gone = true) {
        if (!may) return;
        if (w != Winner::kOpen && !by_gone) { keep_decided(w); prev = w; prev_at = now; have = true; return; }
        if (have && now < prev_at + 30) return;
        if (have && w == prev) keep_decided(w);
        prev = w;
        prev_at = now;
        have = true;
    }
};
// bumped each time the game sets the race's teams (end_word_hook.h RrTeamsHook round func_0038EEE0)
inline std::atomic<unsigned>& teams_set_serial() {
    static std::atomic<unsigned> n{0};
    return n;
}

// The game's words as shown: a trailing space cut (Italian's team names end in one)
inline std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    return s;
}

}  // namespace b3native::online_rr

#endif
