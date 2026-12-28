// achievement_rules.h -- records5 (records / achievements plan, stage 5): the port's achievements, each rule in one table
// (tests/test_achievements.cpp: a test per rule), the facts of a race they are judged on, and what is kept between races
// (the profile's file, <saves root>/achievements/<slot>-p<n>.json: achievements.h writes it, the launcher reads it).
//
// The list is the records plan's, 17 base + 16 extras, with three swaps
// where the plan's source could not be read reliably (records5's report): 6 Air Mail (a Vertical Takedown: no takedown
// kind the port can read) -> Slam Fest (25 slams in a race: the profile's slams), 8 Globetrotter (a gold in every region:
// the game's event-to-region table is not the port's) -> Crash Course (a gold in a Crash event), 14 Chain Reaction (5
// Burnout chains: no counter found) -> Comeback Kid (win a race after being last). 31 / 32 (the nemesis: records6) count
// the takedowns NEMESIS (nemesis.h) itself counts against the nemesis. The 13 achievements save_stats.h works out from the save (first_gold, ...) keep
// their ids and are not here.
//
// Base achievements are not awarded in a race with PARTY MODES while they do not count for progress
// (records_rules.h party_modes_count_progress: PARTY MODES PROGRESS); a replay never awards (achievements.h).
#ifndef B3NATIVE_ACHIEVEMENT_RULES_H
#define B3NATIVE_ACHIEVEMENT_RULES_H

#include "records_rules.h"   // party_modes_count_progress

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace b3native {

// ---- the profile (save_stats.h's offsets) ----
constexpr std::size_t kAchProfileBytes = 0x49C;
constexpr std::uint32_t kPfCrashDamage = 0x44, kPfSeriesTakedowns = 0x154, kPfTrackTakedowns = 0x170, kPfSlamsOffline = 0x204,
                        kPfDrift = 0x2A0, kPfRaceMedals = 0x386, kPfCrashMedals = 0x3CF, kPfSignatures = 0x433,
                        kPfHeadlines = 0x447, kPfCarsUnlocked = 0x451;
constexpr int kPfSeries = 7, kPfTracks = 36, kPfRaceEvents = 73, kPfCrashEvents = 100, kPfSignatureCount = 20, kPfHeadlineCount = 10,
              kPfCars = 67;

// ---- the race's kind (its stage logic's vtable, achievements.h) ----
enum class AchEvent : std::uint8_t { kOther, kRace, kBurningLap, kEliminator, kRoadRage, kCrash };

// ---- what a race leaves (achievements.h gathers it) ----
struct AchRace {
    std::vector<std::uint8_t> before, after;   // the profile (kAchProfileBytes) at the race's start and after its post-race update
    std::uint64_t word = 0;                    // the race's records word (src/b3replay/records.h; test_bit_owners.cpp)
    AchEvent event = AchEvent::kOther;
    int place = 0;                             // the player's place at the end (1 first; 0 none: a Crash)
    bool crashed = false;                      // the player's car crashed at least once
    bool was_last = false;                     // the player was last at some point (after the start)
    int aftertouch_takedowns = 0;              // the player's Aftertouch takedowns (UpdateTakeDownStats' flag)
    bool new_record = false;                   // the records update set a new record (records_router.h)
    std::string board;                         // ... on this board ("" the card's own records)
    // module counters, this race's
    std::uint64_t tc_checks = 0, tc_extreme_shots = 0, tc_takedowns = 0, breaker_fired = 0;
    std::uint64_t nemesis_takedowns = 0;       // records6: your nemesis taken down (nemesis.h's own count: beaten / dethroned)
    bool nemesis_in_race = false;              // ... your nemesis was in this race
};

// ---- what is kept between races (the file) ----
struct AchProgress {
    std::map<std::string, std::string> unlocked;   // id -> when ("YYYY-MM-DD")
    std::uint64_t traffic_takedowns = 0;           // 23: summed over races
    int nemesis_streak = 0;                        // 32: races in a row, of those with your nemesis in them, with it taken down
    std::set<std::string> boards;                  // 33: the boards with a new record
    // every_series / tour_guide: the series' and tracks' takedown totals (the profile's) that went from 0 to some in a race
    // that counted for the profile but was not judged (gameplay mods, UNLOCK EVERYTHING, PARTY MODES without their
    // progress): such an entry is not one of the achievement's until a judged race adds a takedown to it. An older file
    // (none marked) and an old save's totals earn them as before.
    std::set<int> marked_series, marked_tracks;
    bool operator==(const AchProgress&) const = default;
};

namespace ach_detail {
inline std::uint32_t u32(const std::vector<std::uint8_t>& p, std::uint32_t at) {
    return at + 4 <= p.size() ? std::uint32_t(p[at]) | std::uint32_t(p[at + 1]) << 8 | std::uint32_t(p[at + 2]) << 16 | std::uint32_t(p[at + 3]) << 24 : 0;
}
inline float f32(const std::vector<std::uint8_t>& p, std::uint32_t at) { const std::uint32_t v = u32(p, at); float f; std::memcpy(&f, &v, 4); return f; }
inline std::int8_t s8(const std::vector<std::uint8_t>& p, std::uint32_t at) { return at < p.size() ? std::int8_t(p[at]) : 0; }
inline std::uint64_t sum32(const std::vector<std::uint8_t>& p, std::uint32_t at, int n) {
    std::uint64_t s = 0;
    for (int i = 0; i < n; ++i) s += u32(p, at + 4u * std::uint32_t(i));
    return s;
}
inline std::uint64_t delta32(const AchRace& r, std::uint32_t at, int n) {
    const std::uint64_t a = sum32(r.after, at, n), b = sum32(r.before, at, n);
    return a > b ? a - b : 0;
}
inline bool any_new_byte(const AchRace& r, std::uint32_t at, int n) {   // a byte 0 before, set after
    for (int i = 0; i < n; ++i)
        if (at + std::uint32_t(i) < r.after.size() && r.after[at + std::uint32_t(i)] != 0 && (at + std::uint32_t(i) >= r.before.size() || r.before[at + std::uint32_t(i)] == 0))
            return true;
    return false;
}
inline bool new_gold(const AchRace& r, std::uint32_t at, int n) {   // a medal newly gold (3)
    for (int i = 0; i < n; ++i) {
        const std::uint32_t o = at + std::uint32_t(i);
        if (s8(r.after, o) == 3 && s8(r.before, o) != 3) return true;
    }
    return false;
}
inline bool all_set32(const std::vector<std::uint8_t>& p, std::uint32_t at, int n) {
    if (at + 4u * std::uint32_t(n) > p.size()) return false;
    for (int i = 0; i < n; ++i)
        if (u32(p, at + 4u * std::uint32_t(i)) == 0) return false;
    return true;
}
// (every one set after the race: a profile that had them all before the port kept achievements gets it at its first judged race)
inline bool all_set32_after(const AchRace& r, std::uint32_t at, int n) { return all_set32(r.after, at, n); }
// the entries of a total that an unjudged race filled from 0 (marked), and those a judged race added to (cleared)
inline void mark_entries(const AchRace& r, std::uint32_t at, int n, std::set<int>& marked, bool judged) {
    for (int i = 0; i < n; ++i) {
        const std::uint32_t b = u32(r.before, at + 4u * std::uint32_t(i)), a = u32(r.after, at + 4u * std::uint32_t(i));
        if (!judged && b == 0 && a != 0) marked.insert(i);
        else if (judged && a > b) marked.erase(i);
    }
}
inline bool bit(std::uint64_t w, int b) { return (w >> b & 1u) != 0; }
inline std::uint64_t takedowns(const AchRace& r) { return delta32(r, kPfSeriesTakedowns, kPfSeries); }
inline bool won(const AchRace& r) {   // place 1 in a race, or a gold where the event gives medals
    return r.place == 1 || new_gold(r, kPfRaceMedals, kPfRaceEvents) || new_gold(r, kPfCrashMedals, kPfCrashEvents);
}
}  // namespace ach_detail

enum class AchGroup : std::uint8_t { kBase, kExtras };
struct AchRule {
    const char* id;
    const char* title;
    const char* description;
    AchGroup group;
    bool (*met)(const AchRace&, AchProgress&);
};

// The table: each rule judged once per race (a cumulative one reads, or keeps, its total in the progress)
inline const std::vector<AchRule>& ach_rules() {
    using namespace ach_detail;
    static const std::vector<AchRule> rules = {
        // base (17)
        {"first_takedown", "Takedown!", "Take down a rival for the first time.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return takedowns(r) > 0; }},
        {"rampage", "Rampage", "Take down 10 rivals in one race.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return takedowns(r) >= 10; }},
        {"road_rager", "Road Rager", "Win gold in a World Tour Road Rage.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return r.event == AchEvent::kRoadRage && new_gold(r, kPfRaceMedals, kPfRaceEvents); }},
        {"every_series", "Full Garage Brawler", "Take down a rival with a car of every series.", AchGroup::kBase,
         [](const AchRace& r, AchProgress& p) { return all_set32_after(r, kPfSeriesTakedowns, kPfSeries) && p.marked_series.empty(); }},
        {"afterlife", "Afterlife", "Take down a rival with Aftertouch, after your own crash.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return r.aftertouch_takedowns > 0; }},
        {"slam_fest", "Slam Fest", "Slam rivals 25 times in one race.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return delta32(r, kPfSlamsOffline, 1) >= 25; }},
        {"signature_move", "Signature Move", "Make a Signature Takedown you had not made before.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return any_new_byte(r, kPfSignatures, kPfSignatureCount); }},
        {"crash_course", "Crash Course", "Win gold in a World Tour Crash event.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return new_gold(r, kPfCrashMedals, kPfCrashEvents); }},
        {"pile_up", "Pile-Up", "Cause $5,000,000 of crash damage at one Crash junction.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return r.event == AchEvent::kCrash && delta32(r, kPfCrashDamage, 1) >= 5000000; }},
        {"extra_extra", "Extra! Extra!", "Make a crash headline you had not made before.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return any_new_byte(r, kPfHeadlines, kPfHeadlineCount); }},
        {"record_breaker", "Record Breaker", "Set a new record on your own records.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return r.new_record && r.board.empty(); }},
        {"clean_sweep", "Clean Sweep", "Win a race without crashing once.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return r.event == AchEvent::kRace && r.place == 1 && !r.crashed; }},
        {"sideways_king", "Sideways King", "Drift 500 m in one go.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) {
             for (int i = 0; i < kPfTracks; ++i) {
                 const std::uint32_t o = kPfDrift + 4u * std::uint32_t(i);
                 if (f32(r.after, o) >= 500.0f && f32(r.before, o) < 500.0f) return true;
             }
             return false;
         }},
        {"comeback_kid", "Comeback Kid", "Win a race after being in last place.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return r.event == AchEvent::kRace && r.place == 1 && r.was_last; }},
        {"hot_lap", "Hot Lap", "Win gold in a World Tour Burning Lap.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return r.event == AchEvent::kBurningLap && new_gold(r, kPfRaceMedals, kPfRaceEvents); }},
        {"face_off", "Face-Off Winner", "Win a car in a Face-Off.", AchGroup::kBase,
         [](const AchRace& r, AchProgress&) { return won(r) && any_new_byte(r, kPfCarsUnlocked, kPfCars); }},
        {"tour_guide", "Tour Guide", "Take down a rival on every track.", AchGroup::kBase,
         [](const AchRace& r, AchProgress& p) { return all_set32_after(r, kPfTrackTakedowns, kPfTracks) && p.marked_tracks.empty(); }},
        // extras (16)
        {"looking_glass", "Through the Looking Glass", "Win a race in MIRROR MODE.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return bit(r.word, 11) && r.place == 1; }},
        {"backwards_signature", "Backwards Signature", "Make a new Signature Takedown in MIRROR MODE.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return bit(r.word, 11) && any_new_byte(r, kPfSignatures, kPfSignatureCount); }},
        {"revenge_sweet", "Revenge Is Sweet", "Win a race with WRECK CONTACT Revenge.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return bit(r.word, 39) && r.place == 1; }},
        {"checkmate", "Checkmate", "Check 25 cars out of your way in one race (TRAFFIC CHECK).", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return (r.word >> 26 & 3u) != 0 && r.tc_checks >= 25; }},
        {"extreme_measures", "Extreme Measures", "Make an Extreme shot with TRAFFIC CHECK Extreme.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return (r.word >> 26 & 3u) == 2 && r.tc_extreme_shots > 0; }},
        {"traffic_warden", "Traffic Warden", "Take down 10 rivals with cars you checked (TRAFFIC CHECK).", AchGroup::kExtras,
         [](const AchRace& r, AchProgress& p) {
             if ((r.word >> 26 & 3u) != 0) p.traffic_takedowns += r.tc_takedowns;
             return p.traffic_takedowns >= 10;
         }},
        {"heavy_hitter", "Heavy Hitter", "Win a race in a HEAVYWEIGHT.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return bit(r.word, 13) && r.place == 1; }},
        {"custom_job", "Custom Job", "Win a race in an extra car (CUSTOM or BETA).", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return bit(r.word, 29) && r.place == 1; }},
        {"tuk_tuk", "Tuk-Tuk Champion", "Win a race in a traffic vehicle.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return bit(r.word, 28) && r.place == 1; }},
        {"last_standing", "Last One Standing", "Win a Single Event ELIMINATOR.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return bit(r.word, 14) && r.event == AchEvent::kEliminator && r.place == 1; }},
        {"breaker_breaker", "Breaker Breaker", "Fire CRASHBREAKER and take down a rival.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return bit(r.word, 12) && r.breaker_fired > 0 && takedowns(r) > 0; }},
        {"crumple_zone", "Crumple Zone", "Win a race with DEFORMATION at 200%.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return (r.word >> 32 & 7u) == 4 && r.place == 1; }},
        {"loose_ends", "Loose Ends", "Take down a rival with ROAD RAGE PARTS on.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return bit(r.word, 25) && r.event == AchEvent::kRoadRage && takedowns(r) > 0; }},
        {"payback", "Payback", "Take down your NEMESIS.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress&) { return r.nemesis_takedowns > 0; }},
        {"grudge_match", "Grudge Match", "Take down your NEMESIS in 3 races in a row.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress& p) {   // (a race without your nemesis in it neither counts nor breaks the run)
             if (r.nemesis_in_race || r.nemesis_takedowns > 0) p.nemesis_streak = r.nemesis_takedowns > 0 ? p.nemesis_streak + 1 : 0;
             return p.nemesis_streak >= 3;
         }},
        {"board_collector", "Board Collector", "Set a record on 5 different records boards.", AchGroup::kExtras,
         [](const AchRace& r, AchProgress& p) {
             if (r.new_record && !r.board.empty()) p.boards.insert(r.board);
             return p.boards.size() >= 5;
         }},
    };
    return rules;
}

// The race judged: the achievements it unlocks now (ids, in the table's order), each recorded in `p` with `when`. Base ones
// not in a race with PARTY MODES (records word bit 24) while those do not count for progress; none in a race with UNLOCK
// EVERYTHING (bit 46)
// readfix (R8): a race's attempts, each judged on its own (achievements.h tick, once a VBlank): the race's start (the
// one-player stage with a race logic: kStart), and a new attempt at it -- RESTART in the pause menu, RETRY on its results,
// an event's next race: the stage and its logic stay, the race reloads and player 1's race clock starts again (kAgain).
// The clock is the sign, not the game's state (func_00132600's 7 / 8 / 9: the load runs between two of our VBlanks, so
// those states may never be seen): an attempt is new once the clock ran (`ran`) and then went back (to 0 or below, the
// countdown, or a second back). The game's own replay of the race runs the clock again too: whether that is it is the
// game's "replay asked for" at that moment (D_00665E52: 1 while a replay's world is prepared, 0 for every real attempt
// -- a RETRY's request clears it; achievements.h), never a kept flag of ours, nor "playing" (D_00665E53, still 1
// through a RETRY's load after a watched replay).
// readfix2 [34]: a replay left in its countdown took the clock's reset and never ran it (the world then held, the clock
// at 0): the RETRY's reset after it is not seen, so the attempt is new when the clock next runs with the flag off
// (`replay_held`: the reset was the replay's and its clock has not run since). Never on the results themselves: a
// skipped replay with no RETRY is nothing
struct AchAttempts {
    enum Step { kNone, kStart, kAgain };
    bool in_race = false, ran = false, replay_held = false;
    float last = 0.0f;
    // `racing`: the race's stage and logic; `playback`: the game's replay asked for (D_00665E52); `car`: player 1's car
    // found; `clock` its race clock
    Step step(bool racing, bool playback, bool car, float clock) {
        if (!racing) { in_race = false; return kNone; }
        if (!in_race) {
            in_race = true;
            ran = replay_held = false;
            last = 0.0f;
            return kStart;
        }
        if (!car) return kNone;
        if (ran && (clock <= 0.0f || clock + 1.0f < last)) {
            ran = false;
            last = clock;
            replay_held = playback;
            return playback ? kNone : kAgain;
        }
        if (clock > 0.0f) {
            ran = true;
            last = clock;
            if (replay_held) {
                replay_held = false;
                if (!playback) return kAgain;
            }
        }
        return kNone;
    }
};

inline std::vector<std::string> ach_judge(const AchRace& r, AchProgress& p, const std::string& when) {
    std::vector<std::string> out;
    const bool none = ach_detail::bit(r.word, 46)      // unlockall: UNLOCK EVERYTHING (unlock_all.h): none judged
                      || ach_detail::bit(r.word, 55);  // gameplay mods (mods_apart.h): none judged
    const bool party = ach_detail::bit(r.word, 24) && !party_modes_count_progress();
    // the totals' entries such a race filled are marked (every_series, tour_guide), a judged race's takedowns clear them
    ach_detail::mark_entries(r, kPfSeriesTakedowns, kPfSeries, p.marked_series, !none && !party);
    ach_detail::mark_entries(r, kPfTrackTakedowns, kPfTracks, p.marked_tracks, !none && !party);
    if (none) return out;
    for (const AchRule& rule : ach_rules()) {
        if (party && rule.group == AchGroup::kBase) continue;
        const bool met = rule.met(r, p);   // (a cumulative rule keeps its total even once unlocked)
        if (met && !p.unlocked.count(rule.id)) {
            p.unlocked[rule.id] = when;
            out.push_back(rule.id);
        }
    }
    return out;
}
inline const AchRule* ach_rule(const std::string& id) {
    for (const AchRule& r : ach_rules())
        if (id == r.id) return &r;
    return nullptr;
}

// ---- the file (JSON, flat: what the launcher reads) ----
//   {"version": 1, "unlocked": {"<id>": "<YYYY-MM-DD>", ...}, "traffic_takedowns": N, "nemesis_streak": N, "boards": ["..."]}
inline std::string ach_json_escape(const std::string& s) {
    std::string o;
    for (const char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(c); }
        else if (static_cast<unsigned char>(c) < 0x20) o.push_back(' ');
        else o.push_back(c);
    }
    return o;
}
inline std::string ach_file_text(const AchProgress& p) {
    std::string t = "{\n  \"version\": 1,\n  \"unlocked\": {";
    bool first = true;
    for (const auto& [id, when] : p.unlocked) {
        t += std::string(first ? "\n" : ",\n") + "    \"" + ach_json_escape(id) + "\": \"" + ach_json_escape(when) + "\"";
        first = false;
    }
    t += std::string(first ? "" : "\n  ") + "},\n";
    t += "  \"traffic_takedowns\": " + std::to_string(p.traffic_takedowns) + ",\n";
    t += "  \"nemesis_streak\": " + std::to_string(p.nemesis_streak) + ",\n  \"boards\": [";
    first = true;
    for (const std::string& b : p.boards) {
        t += std::string(first ? "" : ", ") + "\"" + ach_json_escape(b) + "\"";
        first = false;
    }
    t += "]";
    // (marked entries, as strings of numbers: an older reader skips an unknown string)
    const auto list = [](const std::set<int>& m) { std::string l; for (const int i : m) l += (l.empty() ? "" : ",") + std::to_string(i); return l; };
    if (!p.marked_series.empty()) t += ",\n  \"marked_series\": \"" + list(p.marked_series) + "\"";
    if (!p.marked_tracks.empty()) t += ",\n  \"marked_tracks\": \"" + list(p.marked_tracks) + "\"";
    t += "\n}\n";
    return t;
}
// A tolerant reader of what ach_file_text writes (an unknown key skipped; a damaged file: what could be read)
inline AchProgress ach_file_parse(const std::string& t) {
    AchProgress p;
    std::size_t i = 0;
    const auto skip = [&] { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t' || t[i] == ',' || t[i] == ':')) ++i; };
    const auto str = [&](std::string& out) -> bool {
        skip();
        if (i >= t.size() || t[i] != '"') return false;
        ++i;
        out.clear();
        while (i < t.size() && t[i] != '"') {
            if (t[i] == '\\' && i + 1 < t.size()) ++i;
            out.push_back(t[i++]);
        }
        if (i >= t.size()) return false;
        ++i;
        return true;
    };
    const auto num = [&]() -> std::uint64_t {
        skip();
        std::uint64_t v = 0;
        while (i < t.size() && t[i] >= '0' && t[i] <= '9') v = v * 10 + std::uint64_t(t[i++] - '0');
        return v;
    };
    skip();
    if (i >= t.size() || t[i] != '{') return p;
    ++i;
    std::string key;
    while (str(key)) {
        skip();
        if (key == "unlocked" && i < t.size() && t[i] == '{') {
            ++i;
            std::string id, when;
            while (str(id) && str(when)) p.unlocked[id] = when;
            skip();
            if (i < t.size() && t[i] == '}') ++i;
        } else if (key == "boards" && i < t.size() && t[i] == '[') {
            ++i;
            std::string b;
            while (str(b)) p.boards.insert(b);
            skip();
            if (i < t.size() && t[i] == ']') ++i;
        } else if (key == "traffic_takedowns") {
            p.traffic_takedowns = num();
        } else if (key == "nemesis_streak") {
            p.nemesis_streak = int(num());
        } else if (key == "marked_series" || key == "marked_tracks") {
            // (only clean numbers inside the table: a damaged entry is dropped, so it can never hold an achievement back)
            const bool series = key == "marked_series";
            const int limit = series ? kPfSeries : kPfTracks;
            std::string l;
            if (str(l))
                for (std::size_t a = 0; a <= l.size();) {
                    std::size_t e = l.find(',', a);
                    if (e == std::string::npos) e = l.size();
                    const std::string n = l.substr(a, e - a);
                    if (!n.empty() && n.size() <= 3 && n.find_first_not_of("0123456789") == std::string::npos) {
                        const int v = std::atoi(n.c_str());
                        if (v < limit) (series ? p.marked_series : p.marked_tracks).insert(v);
                    }
                    a = e + 1;
                }
        } else {   // (an unknown key: a number or a string)
            std::string dummy;
            if (!str(dummy)) num();
        }
        skip();
    }
    return p;
}

}  // namespace b3native

#endif
