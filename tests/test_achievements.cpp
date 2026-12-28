// records5 (tools/native/achievement_rules.h): the port's achievements -- a test per rule (met, and not met), the
// PARTY MODES rule, the stage-6 ones left out, nothing awarded twice, and the file.
#include "test.h"

#include "achievement_rules.h"
#include "b3settings/i18n.h"   // achl10n: the titles and descriptions in every language

#include <cstring>

namespace {

using namespace b3native;

AchRace race() {
    AchRace r;
    r.before.assign(kAchProfileBytes, 0);
    r.after.assign(kAchProfileBytes, 0);
    for (int i = 0; i < kPfRaceEvents; ++i) r.before[kPfRaceMedals + std::size_t(i)] = r.after[kPfRaceMedals + std::size_t(i)] = 0xFF;
    for (int i = 0; i < kPfCrashEvents; ++i) r.before[kPfCrashMedals + std::size_t(i)] = r.after[kPfCrashMedals + std::size_t(i)] = 0xFF;
    r.event = AchEvent::kRace;
    return r;
}
void put32(std::vector<std::uint8_t>& p, std::uint32_t at, std::uint32_t v) { for (int i = 0; i < 4; ++i) p[at + std::uint32_t(i)] = std::uint8_t(v >> (8 * i)); }
void putf(std::vector<std::uint8_t>& p, std::uint32_t at, float f) { std::uint32_t v; std::memcpy(&v, &f, 4); put32(p, at, v); }
// Whether `id` is unlocked by the race (a fresh progress)
bool unlocks(const AchRace& r, const char* id, AchProgress p = {}) {
    const auto got = ach_judge(r, p, "2026-12-12");
    return std::find(got.begin(), got.end(), std::string(id)) != got.end();
}

TEST(the_table) {
    int base = 0, extras = 0;
    std::set<std::string> ids;
    for (const AchRule& r : ach_rules()) {
        (r.group == AchGroup::kBase ? base : extras) += 1;
        CHECK(ids.insert(r.id).second);   // (unique ids)
        CHECK(std::strlen(r.title) > 0 && std::strlen(r.description) > 0);
    }
    CHECK(base == 17 && extras == 16);
    // the 13 save-derived ids (save_stats.h) are not reused
    for (const char* old : {"first_gold", "tour_medals", "race_gold", "crash_gold", "tour_gold", "signature", "headlines", "takedowns_100",
                            "takedowns_1000", "crash_damage", "oncoming", "drift", "cars"})
        CHECK(!ids.count(old));
}

TEST(gameplay_mods_judge_none) {   // mods_apart.h: a race with gameplay mods (records word bit 55) unlocks nothing
    AchRace r = race();
    put32(r.after, kPfSeriesTakedowns + 8, 1);
    CHECK(unlocks(r, "first_takedown"));
    r.word |= 1ull << 55;
    CHECK(!unlocks(r, "first_takedown"));
}

// review: totals filled by a race that counted for the profile but was not judged (gameplay mods) do not earn every_series /
// tour_guide on the next normal race; a judged takedown in each such entry does; an old save's totals earn them as before
TEST(series_and_tracks_filled_unjudged) {
    AchProgress p;
    auto has = [&](const std::vector<std::string>& v, const char* id) { return std::find(v.begin(), v.end(), id) != v.end(); };
    // a race with gameplay mods fills every series' and track's takedowns from 0
    AchRace m = race();
    m.word = 0x8002ull | (1ull << 55);
    for (int i = 0; i < kPfSeries; ++i) put32(m.after, kPfSeriesTakedowns + 4u * std::uint32_t(i), 1);
    for (int i = 0; i < kPfTracks; ++i) put32(m.after, kPfTrackTakedowns + 4u * std::uint32_t(i), 1);
    CHECK(ach_judge(m, p, "d1").empty() && p.marked_series.size() == std::size_t(kPfSeries) && p.marked_tracks.size() == std::size_t(kPfTracks));
    // the marks are kept in the file, and an older file (none) still loads
    CHECK(ach_file_parse(ach_file_text(p)) == p);
    CHECK(ach_file_parse("{\"version\": 1, \"unlocked\": {}, \"traffic_takedowns\": 3, \"boards\": []}").marked_series.empty());
    {   // a damaged marks string: only clean numbers inside the tables are kept
        const AchProgress d = ach_file_parse("{\"marked_series\": \"1,x,-2,99,3a,,6, 4\", \"marked_tracks\": \"35,36,1000\"}");
        CHECK((d.marked_series == std::set<int>{1, 6}) && (d.marked_tracks == std::set<int>{35}));
    }
    // then a normal race with one takedown (series 0, track 0): every entry set, but the others are marked: none
    AchRace n = race();
    n.before = m.after;
    n.after = m.after;
    put32(n.after, kPfSeriesTakedowns, 2), put32(n.after, kPfTrackTakedowns, 2);
    auto got = ach_judge(n, p, "d2");
    CHECK(!has(got, "every_series") && !has(got, "tour_guide") && !p.marked_series.count(0) && !p.marked_tracks.count(0));
    // a judged takedown in each marked entry: earned
    AchRace j = race();
    j.before = n.after;
    j.after = n.after;
    for (int i = 0; i < kPfSeries; ++i) put32(j.after, kPfSeriesTakedowns + 4u * std::uint32_t(i), 3);
    for (int i = 0; i < kPfTracks; ++i) put32(j.after, kPfTrackTakedowns + 4u * std::uint32_t(i), 3);
    got = ach_judge(j, p, "d3");
    CHECK(has(got, "every_series") && has(got, "tour_guide") && p.marked_series.empty() && p.marked_tracks.empty());
    // an old save whose totals are all set already (no marks): earned on its next judged race, as today
    AchProgress old;
    AchRace o = race();
    for (int i = 0; i < kPfSeries; ++i) put32(o.before, kPfSeriesTakedowns + 4u * std::uint32_t(i), 5), put32(o.after, kPfSeriesTakedowns + 4u * std::uint32_t(i), 5);
    for (int i = 0; i < kPfTracks; ++i) put32(o.before, kPfTrackTakedowns + 4u * std::uint32_t(i), 5), put32(o.after, kPfTrackTakedowns + 4u * std::uint32_t(i), 5);
    got = ach_judge(o, old, "d4");
    CHECK(has(got, "every_series") && has(got, "tour_guide"));
}

TEST(takedowns) {   // first_takedown, rampage, every_series, tour_guide
    AchRace r = race();
    CHECK(!unlocks(r, "first_takedown"));
    put32(r.after, kPfSeriesTakedowns + 8, 1);
    CHECK(unlocks(r, "first_takedown") && !unlocks(r, "rampage"));
    put32(r.before, kPfSeriesTakedowns, 50);
    put32(r.after, kPfSeriesTakedowns, 59);
    CHECK(unlocks(r, "rampage"));   // 9 + 1
    put32(r.after, kPfSeriesTakedowns, 58);
    CHECK(!unlocks(r, "rampage"));
    for (int i = 0; i < kPfSeries; ++i) put32(r.after, kPfSeriesTakedowns + 4u * std::uint32_t(i), 3);
    CHECK(unlocks(r, "every_series"));
    put32(r.after, kPfSeriesTakedowns + 24, 0);
    CHECK(!unlocks(r, "every_series"));
    for (int i = 0; i < kPfTracks; ++i) put32(r.after, kPfTrackTakedowns + 4u * std::uint32_t(i), 1);
    CHECK(unlocks(r, "tour_guide"));
    put32(r.after, kPfTrackTakedowns + 4u * 35u, 0);
    CHECK(!unlocks(r, "tour_guide"));
}

TEST(medals) {   // road_rager, crash_course, hot_lap
    AchRace r = race();
    r.after[kPfRaceMedals + 5] = 3;
    CHECK(!unlocks(r, "road_rager"));   // (a race's gold, not a Road Rage)
    r.event = AchEvent::kRoadRage;
    CHECK(unlocks(r, "road_rager"));
    r.before[kPfRaceMedals + 5] = 3;   // (gold before: not new)
    CHECK(!unlocks(r, "road_rager"));
    AchRace b = race();
    b.event = AchEvent::kBurningLap;
    b.after[kPfRaceMedals + 9] = 3;
    CHECK(unlocks(b, "hot_lap") && !unlocks(b, "road_rager"));
    b.after[kPfRaceMedals + 9] = 2;
    CHECK(!unlocks(b, "hot_lap"));
    AchRace c = race();
    c.event = AchEvent::kCrash;
    c.after[kPfCrashMedals + 40] = 3;
    CHECK(unlocks(c, "crash_course"));
    c.after[kPfCrashMedals + 40] = 1;
    CHECK(!unlocks(c, "crash_course"));
}

TEST(afterlife_slam_fest_and_bytes) {   // afterlife, slam_fest, signature_move, extra_extra, face_off
    AchRace r = race();
    CHECK(!unlocks(r, "afterlife"));
    r.aftertouch_takedowns = 1;
    CHECK(unlocks(r, "afterlife"));
    put32(r.before, kPfSlamsOffline, 100);
    put32(r.after, kPfSlamsOffline, 124);
    CHECK(!unlocks(r, "slam_fest"));
    put32(r.after, kPfSlamsOffline, 125);
    CHECK(unlocks(r, "slam_fest"));
    CHECK(!unlocks(r, "signature_move"));
    r.after[kPfSignatures + 7] = 1;
    CHECK(unlocks(r, "signature_move"));
    r.before[kPfSignatures + 7] = 1;
    CHECK(!unlocks(r, "signature_move"));
    r.after[kPfHeadlines + 2] = 1;
    CHECK(unlocks(r, "extra_extra"));
    r.after[kPfCarsUnlocked + 30] = 1;
    CHECK(!unlocks(r, "face_off"));   // (not won)
    r.place = 1;
    CHECK(unlocks(r, "face_off"));
}

TEST(pile_up_and_record_breaker) {
    AchRace r = race();
    r.event = AchEvent::kCrash;
    put32(r.before, kPfCrashDamage, 1000);
    put32(r.after, kPfCrashDamage, 1000 + 4999999);
    CHECK(!unlocks(r, "pile_up"));
    put32(r.after, kPfCrashDamage, 1000 + 5000000);
    CHECK(unlocks(r, "pile_up"));
    r.event = AchEvent::kRace;
    CHECK(!unlocks(r, "pile_up"));
    AchRace n = race();
    n.new_record = true;
    CHECK(unlocks(n, "record_breaker"));
    n.board = "options-mirror";
    CHECK(!unlocks(n, "record_breaker"));
}

TEST(race_wins) {   // clean_sweep, comeback_kid, sideways_king
    AchRace r = race();
    r.place = 1;
    CHECK(unlocks(r, "clean_sweep") && !unlocks(r, "comeback_kid"));
    r.crashed = true;
    CHECK(!unlocks(r, "clean_sweep"));
    r.was_last = true;
    CHECK(unlocks(r, "comeback_kid"));
    r.place = 2;
    CHECK(!unlocks(r, "comeback_kid"));
    putf(r.after, kPfDrift + 4u * 10u, 499.0f);
    CHECK(!unlocks(r, "sideways_king"));
    putf(r.after, kPfDrift + 4u * 10u, 512.0f);
    CHECK(unlocks(r, "sideways_king"));
    putf(r.before, kPfDrift + 4u * 10u, 505.0f);
    CHECK(!unlocks(r, "sideways_king"));
}

TEST(extras_wins) {   // looking_glass, revenge_sweet, heavy_hitter, custom_job, tuk_tuk, crumple_zone, last_standing
    const struct { const char* id; std::uint64_t word; } k[] = {
        {"looking_glass", 1ull << 11}, {"revenge_sweet", 1ull << 39}, {"heavy_hitter", 1ull << 13}, {"custom_job", 1ull << 29},
        {"tuk_tuk", 1ull << 28}, {"crumple_zone", 4ull << 32}};
    for (const auto& e : k) {
        AchRace r = race();
        r.word = 0x8002u | e.word;
        CHECK(!unlocks(r, e.id));   // (not won)
        r.place = 1;
        CHECK(unlocks(r, e.id));
        r.word = 0x8002u;
        CHECK(!unlocks(r, e.id));   // (won without the option)
    }
    AchRace d = race();
    d.word = 3ull << 32;   // (DEFORMATION 150%)
    d.place = 1;
    CHECK(!unlocks(d, "crumple_zone"));
    AchRace e = race();
    e.word = 1ull << 14;
    e.place = 1;
    CHECK(!unlocks(e, "last_standing"));   // (not an Eliminator's logic)
    e.event = AchEvent::kEliminator;
    CHECK(unlocks(e, "last_standing"));
}

TEST(extras_counters) {   // backwards_signature, checkmate, extreme_measures, traffic_warden, breaker_breaker, loose_ends
    AchRace r = race();
    r.word = 1ull << 11;
    r.after[kPfSignatures] = 1;
    CHECK(unlocks(r, "backwards_signature"));
    AchRace t = race();
    t.tc_checks = 25;
    CHECK(!unlocks(t, "checkmate"));   // (no TRAFFIC CHECK in the word)
    t.word = 1ull << 26;
    CHECK(unlocks(t, "checkmate"));
    t.tc_checks = 24;
    CHECK(!unlocks(t, "checkmate"));
    t.tc_extreme_shots = 1;
    CHECK(!unlocks(t, "extreme_measures"));   // (Revenge)
    t.word = 2ull << 26;
    CHECK(unlocks(t, "extreme_measures"));
    AchProgress p;
    t.tc_takedowns = 6;
    CHECK(!unlocks(t, "traffic_warden", p));
    ach_judge(t, p, "d1");
    CHECK(p.traffic_takedowns == 6 && !p.unlocked.count("traffic_warden"));
    t.tc_takedowns = 4;
    ach_judge(t, p, "d2");
    CHECK(p.traffic_takedowns == 10 && p.unlocked.count("traffic_warden"));
    AchRace b = race();
    b.word = 1ull << 12;
    b.breaker_fired = 1;
    CHECK(!unlocks(b, "breaker_breaker"));
    put32(b.after, kPfSeriesTakedowns, 1);
    CHECK(unlocks(b, "breaker_breaker"));
    b.word = 0;
    CHECK(!unlocks(b, "breaker_breaker"));
    AchRace l = race();
    l.word = 1ull << 25;
    l.event = AchEvent::kRoadRage;
    CHECK(!unlocks(l, "loose_ends"));
    put32(l.after, kPfSeriesTakedowns + 4, 2);
    CHECK(unlocks(l, "loose_ends"));
}

TEST(board_collector) {
    AchProgress p;
    AchRace r = race();
    r.new_record = true;
    for (const char* b : {"options-a", "options-b", "options-a", "options-c", "options-d"}) {
        r.board = b;
        ach_judge(r, p, "d");
    }
    CHECK(p.boards.size() == 4 && !p.unlocked.count("board_collector"));
    r.board = "options-e";
    const auto got = ach_judge(r, p, "d5");
    CHECK(p.unlocked.count("board_collector") && p.unlocked["board_collector"] == "d5" && got.size() == 1);
}

TEST(party_later_and_once) {
    AchRace r = race();
    r.word = (1ull << 24) | (1ull << 11);   // PARTY MODES + MIRROR
    r.place = 1;
    put32(r.after, kPfSeriesTakedowns, 1);
    AchProgress p;
    const auto got = ach_judge(r, p, "d");
    CHECK(!party_modes_count_progress());   // (PARTY MODES PROGRESS off: the default)
    CHECK(!p.unlocked.count("first_takedown") && !p.unlocked.count("clean_sweep"));   // base: no
    CHECK(p.unlocked.count("looking_glass") && got.size() == 1);   // extras: yes
    AchRace n = race();   // (the nemesis ones are extras: a party race gives them)
    n.word = 1ull << 24;
    n.nemesis_takedowns = 1;
    n.nemesis_in_race = true;
    AchProgress q;
    ach_judge(n, q, "d");
    CHECK(q.unlocked.count("payback") && q.nemesis_streak == 1);
    AchRace w = race();
    w.place = 1;
    AchProgress o;
    CHECK(ach_judge(w, o, "first").size() == 1 && ach_judge(w, o, "second").empty() && o.unlocked["clean_sweep"] == "first");
}

TEST(payback) {   // 31: your nemesis taken down (nemesis.h's own count)
    AchRace r = race();
    r.nemesis_in_race = true;
    CHECK(!unlocks(r, "payback"));   // in the race, not taken down
    r.nemesis_takedowns = 1;
    CHECK(unlocks(r, "payback"));
    AchRace t = race();   // a rival's takedown is not the nemesis's
    put32(t.after, kPfSeriesTakedowns, 3);
    CHECK(!unlocks(t, "payback"));
}

TEST(grudge_match) {   // 32: three races in a row with your nemesis in them, it taken down in each
    AchProgress p;
    AchRace hit = race(), miss = race(), absent = race();
    hit.nemesis_in_race = true;
    hit.nemesis_takedowns = 2;
    miss.nemesis_in_race = true;
    CHECK(ach_judge(hit, p, "a").size() == 1 && p.nemesis_streak == 1);   // (payback)
    CHECK(ach_judge(absent, p, "b").empty() && p.nemesis_streak == 1);    // a race without it: the run goes on
    CHECK(ach_judge(hit, p, "c").empty() && p.nemesis_streak == 2);
    CHECK(ach_judge(miss, p, "d").empty() && p.nemesis_streak == 0);      // in it and not taken down: the run is broken
    ach_judge(hit, p, "e");
    ach_judge(hit, p, "f");
    CHECK(!p.unlocked.count("grudge_match") && p.nemesis_streak == 2);
    const auto got = ach_judge(hit, p, "g");
    CHECK(p.unlocked.count("grudge_match") && p.unlocked["grudge_match"] == "g" && got.size() == 1);
    AchProgress back = ach_file_parse(ach_file_text(p));   // the run is kept in the file
    CHECK(back.nemesis_streak == 3 && back == p);
}

// readfix (R8): a race run again (RETRY, the pause menu's RESTART, an event's next race) is judged on its own: its start
// is a new AchRace (achievements.h start_race: crashed / was_last cleared, the profile as the first left it, the counters
// taken again). Nothing is given twice -- an achievement once unlocked stays as it was, a gold already held is no new
// gold (a World Tour event not counted again) -- and a counter adds only the new race's own.
TEST(a_race_again_judged_on_its_own) {
    AchProgress p;
    AchRace first = race();
    first.event = AchEvent::kRoadRage;   // a World Tour Road Rage won with gold, with a crash, its traffic takedowns
    first.after[kPfRaceMedals + 5] = 3;
    first.place = 1;
    first.crashed = true;
    first.word = 1ull << 26;
    first.tc_takedowns = 6;
    const auto got1 = ach_judge(first, p, "d1");
    CHECK(std::find(got1.begin(), got1.end(), "road_rager") != got1.end() && std::find(got1.begin(), got1.end(), "clean_sweep") == got1.end());
    CHECK(p.traffic_takedowns == 6);
    // the RETRY: the profile as the first race left it, gold again, no crash this time, 3 traffic takedowns of its own
    AchRace again = race();
    again.event = AchEvent::kRoadRage;
    again.before = first.after;
    again.after = first.after;
    again.place = 1;
    again.word = 1ull << 26;
    again.tc_takedowns = 3;
    const auto got2 = ach_judge(again, p, "d2");
    CHECK(std::find(got2.begin(), got2.end(), "road_rager") == got2.end());   // (not given twice: the event's gold was there)
    CHECK(p.unlocked.at("road_rager") == "d1");                                // (its date kept)
    CHECK(p.traffic_takedowns == 9);                                           // (6 + the retry's own 3)
    CHECK(std::find(got2.begin(), got2.end(), "clean_sweep") == got2.end());   // (a Road Rage is no race: Clean Sweep is a race's)
    // a race's RESTART after a crash: the new attempt without one wins Clean Sweep; judged once more, nothing again
    AchRace crashed = race();
    crashed.place = 1;
    crashed.crashed = true;
    AchProgress q;
    CHECK(ach_judge(crashed, q, "d1").empty() || !q.unlocked.count("clean_sweep"));
    AchRace clean = race();
    clean.place = 1;
    const auto got3 = ach_judge(clean, q, "d2");
    CHECK(std::find(got3.begin(), got3.end(), "clean_sweep") != got3.end());
    CHECK(ach_judge(clean, q, "d3").empty() && q.unlocked.at("clean_sweep") == "d2");
}

// readfix (R8): the race's attempts by player 1's race clock and the game's "replay asked for" -- the first race never "the
// race again"; the pause menu's RESTART once (its load between two VBlanks: the clock alone); the game's replay never
// (its clock from 0 with the playback flag, the flag kept on the results after it); a RETRY after a replay once (the
// world's reset clears the flag before the race starts again), also after a replay stopped half-way; back to the menus
TEST(race_attempts_by_the_clock) {
    int starts = 0, again = 0;
    AchAttempts a;
    auto go = [&](bool racing, bool playback, bool car, float clock) {
        const AchAttempts::Step s = a.step(racing, playback, car, clock);
        starts += s == AchAttempts::kStart;
        again += s == AchAttempts::kAgain;
    };
    auto race = [&](bool playback, float from, float to) { for (float t = from; t <= to; t += 0.5f) go(true, playback, true, t); };
    go(false, false, false, 0.0f);    // the front end
    go(true, false, false, 0.0f);     // the race's load (the stage already the one-player one)
    race(false, -3.0f, 20.0f);        // the countdown, the race
    CHECK(starts == 1 && again == 0);
    go(true, false, false, 0.0f);     // RESTART (its load)
    race(false, -3.0f, 10.0f);
    CHECK(starts == 1 && again == 1);
    race(false, 10.0f, 10.0f);        // (the results: the clock still)
    // race, replay, RETRY: one new attempt
    race(true, 0.0f, 10.0f);          // the game's replay: its clock from 0, the playback flag on
    race(true, 10.0f, 10.0f);         // back on the results (the flag kept)
    CHECK(again == 1);
    go(true, false, false, 0.0f);     // RETRY: the world's reset (the flag off), the load
    race(false, -3.0f, 5.0f);
    CHECK(again == 2);
    // race, replay, back to the results, on to the menus: none
    race(false, 5.0f, 10.0f);
    race(true, 0.0f, 10.0f);
    race(true, 10.0f, 10.0f);
    go(false, true, false, 0.0f);     // on (the front end)
    CHECK(again == 2 && starts == 1);
    // a new race; replay stopped half-way, then RETRY: one new attempt
    go(true, false, false, 0.0f);
    race(false, -3.0f, 8.0f);
    CHECK(starts == 2);
    race(true, 0.0f, 4.0f);           // the replay, left at 4 s
    race(true, 8.0f, 8.0f);           // (the results again)
    go(true, false, false, 0.0f);
    race(false, -3.0f, 2.0f);         // RETRY
    CHECK(again == 3);
    // the pause (the clock still) and a frame with no car: nothing
    go(true, false, true, 2.0f), go(true, false, false, 0.0f), go(true, false, true, 2.0f);
    CHECK(again == 3 && starts == 2);
    // (review) a RETRY after a watched replay whose clock goes back while "playing" (D_00665E53) is still 1 in its load:
    // the step is given "asked" only (D_00665E52: 0, the RETRY's request cleared it) -- a new attempt
    race(false, 2.0f, 6.0f);
    go(true, false, true, 0.0f);   // (playing 1 in the game, asked 0: the RETRY's clock back)
    CHECK(again == 4);
}

// readfix2 [34]: the replay left in its countdown (its clock still 0: the reset was the replay's, then the world held),
// then RETRY: the clock never shows the RETRY's own reset -- the attempt is new when the clock runs with the flag off.
// Leaving it there and going on to the menus (or the flag cleared by the leave, the clock held at 0 on the results):
// nothing. A replay whose clock ran is the old path: one new attempt, not two
TEST(race_attempts_after_a_replay_left_in_its_countdown) {
    int starts = 0, again = 0;
    AchAttempts a;
    auto go = [&](bool racing, bool playback, bool car, float clock) {
        const AchAttempts::Step s = a.step(racing, playback, car, clock);
        starts += s == AchAttempts::kStart;
        again += s == AchAttempts::kAgain;
    };
    auto race = [&](bool playback, float from, float to) { for (float t = from; t <= to; t += 0.5f) go(true, playback, true, t); };
    go(true, false, false, 0.0f);
    race(false, 0.0f, 20.0f);         // the race (its countdown at 0)
    race(true, 0.0f, 0.0f);           // REPLAY: the world's prepare, the clock 0 with the flag on
    race(true, 0.0f, 0.0f);           // its countdown, then left (the world held)
    race(false, 0.0f, 0.0f);          // (the flag cleared by the leave: the results, the clock held at 0)
    CHECK(starts == 1 && again == 0);
    go(true, false, false, 0.0f);     // RETRY: the load
    race(false, 0.0f, 0.0f);          // its countdown (the clock 0, as it was)
    CHECK(again == 0);
    race(false, 0.5f, 12.0f);         // the race runs: a new attempt
    CHECK(again == 1);
    race(false, 12.0f, 12.0f);        // its results
    go(true, false, false, 0.0f);     // RETRY again: the old path
    race(false, 0.0f, 3.0f);
    CHECK(again == 2);
    // the same left replay, then on to the menus: none; the next race a start, not "again"
    race(true, 0.0f, 0.0f);
    race(false, 0.0f, 0.0f);
    go(false, false, false, 0.0f);
    go(true, false, false, 0.0f);
    race(false, 0.0f, 5.0f);
    CHECK(starts == 2 && again == 2);
    // a replay that ran past its countdown, then left, then RETRY: one new attempt (its clock back), not two
    race(true, 0.0f, 4.0f);
    race(false, 4.0f, 4.0f);
    go(true, false, false, 0.0f);
    race(false, 0.0f, 6.0f);
    CHECK(again == 3);
}

TEST(the_file) {
    AchProgress p;
    p.unlocked = {{"clean_sweep", "2026-12-12"}, {"record_breaker", "2026-12-11"}};
    p.traffic_takedowns = 7;
    p.boards = {"options-mirror", "options-trafficcars"};
    const std::string t = ach_file_text(p);
    CHECK(ach_file_parse(t) == p);
    CHECK(ach_file_parse(ach_file_text(AchProgress{})) == AchProgress{});
    CHECK(ach_file_parse("").unlocked.empty() && ach_file_parse("{\"unlocked\": {\"x\": \"d\"").unlocked.count("x"));   // (damaged: what reads)
    CHECK(ach_file_parse("{\"future\": 3, \"unlocked\": {\"a\": \"b\"}}").unlocked.count("a"));   // (an unknown key skipped)
}

TEST(party_modes_progress_on_gives_the_base_ones) {
    // achl10n: SETTINGS > EXTRAS > PROGRESS > PARTY MODES PROGRESS on (records_rules.h): a PARTY MODES race judges them all
    party_modes_count_flag() = true;
    AchRace r = race();
    r.word = 1ull << 24;
    r.place = 1;
    put32(r.after, kPfSeriesTakedowns, 1);
    AchProgress p;
    ach_judge(r, p, "d");
    CHECK(p.unlocked.count("first_takedown") && p.unlocked.count("clean_sweep"));
    party_modes_count_flag() = false;
}

TEST(every_title_and_description_translated) {
    // achl10n (1.6.0): the launcher's ACHIEVEMENTS tab and the game's popup look each one up whole (b3settings::translate_text)
    for (const b3settings::i18n::Table& t : b3settings::i18n::kTables)
        for (const AchRule& rule : ach_rules())
            for (const char* w : {rule.title, rule.description}) {
                bool found = false;
                for (std::size_t k = 0; k < t.count && !found; ++k) found = std::strcmp(t.entries[k].en, w) == 0 && t.entries[k].text[0] != 0;
                if (!found) std::printf("  %s lacks: %s\n", t.code, w);
                CHECK(found);
            }
}

}  // namespace

TEST_MAIN("records5: the port's achievements")
