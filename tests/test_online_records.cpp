// test_online_records.cpp -- RECORDS as this player's own online history (src/native/online_records.h)
#include <unistd.h>   // geteuid
#include "online_records.h"
#include "test.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <random>

using namespace b3native::online;

namespace {
// a race with its places (order as given; me its index)
RaceRecord race(std::uint64_t when, std::vector<RaceRecord::Player> order, int me) {
    RaceRecord r;
    r.when = when;
    r.order = std::move(order);
    r.me = me;
    return r;
}
RaceEntry fin(const std::string& n, std::int64_t score = 0, int team = -1) { return {{n, "", 0, team}, true, score, false}; }
RaceEntry out(const std::string& n, int team = -1) { return {{n, "", 0, team}, false, 0, false}; }
RaceEntry mine(RaceEntry e) { e.me = true; return e; }
const std::string kAnn = "00112233445566aa", kBob = "00112233445566bb";
bool ann_is_friend(const std::string& fp) { return fp == kAnn; }
// each player's place by name, from a copy's file as written and read back
std::map<std::string, unsigned> places_in_file(const RaceRecord& r) {
    OnlineRecords w, back;
    w.add(r);
    back.parse(w.text());
    std::map<std::string, unsigned> m;
    if (back.races().size() == 1)
        for (const auto& p : back.races()[0].order) m[p.name] = p.place;
    return m;
}
}  // namespace

TEST(w28_a_winner_who_leaves_while_the_other_drives_keeps_the_race) {
    // Ben finished first and ended the race on RESULTS; Ann was still driving: his finishers list is empty, she is racing
    const RaceRecord ben = race_from_results(fin("Ben"), 1, {}, {out("Ann")}, 1);
    CHECK(ben.order.size() == 2 && ben.me == 0 && ben.order[0].place == 1 && ben.order[1].name == "Ann" && ben.order[1].place == 0);
    // Ann's copy: she finished later (Ben in her list) -- or never: either way she is behind him
    const RaceRecord ann_later = race_from_results(fin("Ann"), 2, {fin("Ben")}, {}, 1);
    const RaceRecord ann_never = race_from_results(out("Ann"), 1, {fin("Ben")}, {}, 1);
    CHECK(ann_later.me == 1 && ann_later.order[1].place == 2 && ann_never.me == 1 && ann_never.order[1].place == 0);
    OnlineRecords rb, ra, rn;
    rb.add(ben); ra.add(ann_later); rn.add(ann_never);
    const auto hb = rb.head_to_head(), ha = ra.head_to_head(), hn = rn.head_to_head();
    CHECK(hb.size() == 1 && hb[0].ahead == 1 && hb[0].behind == 0);   // (stored now: before, < 2 players dropped it)
    CHECK(ha[0].behind == 1 && hn[0].behind == 1);                    // (both copies agree)
    // the two copies' files: the same place for each player (as the pair run left them: Ben 1, Ann not finished)
    CHECK(places_in_file(ben) == places_in_file(ann_never));
    CHECK((places_in_file(ben) == std::map<std::string, unsigned>{{"Ben", 1}, {"Ann", 0}}));
    // nobody finished (a race left by all): stored, nobody ahead
    OnlineRecords r0;
    r0.add(race_from_results(out("Ben"), 1, {}, {out("Ann")}, 1));
    CHECK(r0.races().size() == 1 && r0.head_to_head()[0].ahead == 0 && r0.head_to_head()[0].behind == 0);
    // a player in both lists counted once
    const RaceRecord d = race_from_results(fin("Ben"), 1, {fin("Cy")}, {out("Cy"), out("Ann")}, 1);
    CHECK(d.order.size() == 3 && d.order[1].name == "Cy" && d.order[1].place == 2 && d.order[2].place == 0);
}

TEST(retired_is_not_a_finish) {
    // the pause menu's RETIRE: the game marks the car finished (retired) and the finishers list holds her -- place 0,
    // behind every player who really finished, on both copies
    const RaceRecord ben = race_from_results(fin("Ben"), 2, {out("Ann"), fin("Cy")}, {}, 1);   // (Ann retired first)
    const RaceRecord ann = race_from_results(out("Ann"), 1, {fin("Ben"), fin("Cy")}, {}, 1);
    const RaceRecord cy = race_from_results(fin("Cy"), 3, {out("Ann"), fin("Ben")}, {}, 1);
    const std::map<std::string, unsigned> want{{"Ben", 1}, {"Cy", 2}, {"Ann", 0}};
    CHECK(places_in_file(ben) == want && places_in_file(ann) == want && places_in_file(cy) == want);
    CHECK(ben.order.back().name == "Ann");   // (shown last)
    OnlineRecords ra;
    ra.add(ann);
    const auto h = ra.head_to_head();
    CHECK(h.size() == 2 && h[0].behind == 1 && h[1].behind == 1 && h[0].ahead == 0);
}

TEST(crash_modes_by_score_ties_kept) {
    // Party Crash: both scored 76242 (STANDINGS) -- the same place on both copies, neither ahead
    const RaceRecord ben = race_by_score({mine(fin("Ben", 76242)), fin("Ann", 76242)}, 3, 1);
    const RaceRecord ann = race_by_score({mine(fin("Ann", 76242)), fin("Ben", 76242)}, 3, 1);
    CHECK(places_in_file(ben) == places_in_file(ann));
    CHECK(ben.order[0].place == 1 && ben.order[1].place == 1 && ben.mode == 3);
    OnlineRecords r;
    r.add(ben);
    CHECK(r.head_to_head()[0].races == 1 && r.head_to_head()[0].ahead == 0 && r.head_to_head()[0].behind == 0);
    // Double Impact: Ann 163328, Ben 85304; a partial tie with three: 1, 1, 3; one with no score: 0
    const RaceRecord di = race_by_score({mine(fin("Ben", 85304)), fin("Ann", 163328)}, 4, 1);
    CHECK(di.order[0].name == "Ann" && di.order[0].place == 1 && di.order[1].place == 2 && di.me == 1);
    const RaceRecord three = race_by_score({fin("A", 50), mine(fin("B", 90)), fin("C", 90), out("D")}, 4, 1);
    CHECK((places_in_file(three) == std::map<std::string, unsigned>{{"A", 3}, {"B", 1}, {"C", 1}, {"D", 0}}));
}

TEST(team_modes_the_winning_team_first) {
    // Road Rage / Team Crush: the winning team 1, the others 2; even 1 for all; teammates never count against each other
    const std::vector<RaceEntry> ben{mine(fin("Ben", 0, 0)), fin("Cy", 0, 0), fin("Ann", 0, 1), fin("Dee", 0, 1)};
    const RaceRecord won = race_by_team(ben, TeamResult::kWon, 2, 1);
    const std::vector<RaceEntry> ann{mine(fin("Ann", 0, 1)), fin("Dee", 0, 1), fin("Ben", 0, 0), fin("Cy", 0, 0)};
    const RaceRecord lost = race_by_team(ann, TeamResult::kLost, 2, 1);
    CHECK(places_in_file(won) == places_in_file(lost));
    CHECK((places_in_file(won) == std::map<std::string, unsigned>{{"Ben", 1}, {"Cy", 1}, {"Ann", 2}, {"Dee", 2}}));
    OnlineRecords r;
    r.add(won);
    unsigned ahead = 0, behind = 0, none = 0;
    for (const auto& h : r.head_to_head()) { ahead += h.ahead; behind += h.behind; none += h.ahead == 0 && h.behind == 0; }
    CHECK(ahead == 2 && behind == 0 && none == 1);   // (Cy, his teammate: neither)
    const RaceRecord even = race_by_team(ben, TeamResult::kEven, 2, 1);
    for (const auto& p : even.order) CHECK(p.place == 1);
    CHECK(even.order[2].team == 1 && places_in_file(even).size() == 4);
    // Road Rage with the game's word not seen: played, not decided -- 0 for all, nobody ahead
    const RaceRecord open = race_by_team(ben, TeamResult::kNotDecided, 2, 1);
    for (const auto& p : open.order) CHECK(p.place == 0);
    OnlineRecords ro;
    ro.add(open);
    for (const auto& h : ro.head_to_head()) CHECK(h.races == 1 && h.ahead == 0 && h.behind == 0);
}

TEST(team_crush_one_line_a_game) {
    // one team (the players' crashes together): every one place 1; the game's line updated at each round's end, never a
    // second one -- a player who left after a round stays in it (no name missing)
    OnlineRecords r;
    const std::vector<RaceEntry> round1{mine(fin("Ben", 192528, 0)), fin("Ann", 192528, 0), fin("Cy", 192528, 0)};
    r.add(race_by_team(round1, TeamResult::kWon, 5, 7));
    r.replace_last(race_by_team(round1, TeamResult::kWon, 5, 7));   // (round 2, Cy gone from the game: still latched)
    CHECK(r.races().size() == 1 && r.races()[0].order.size() == 3 && r.races()[0].mode == 5);
    for (const auto& p : r.races()[0].order) CHECK(p.place == 1);
    for (const auto& h : r.head_to_head()) CHECK(h.races == 1 && h.ahead == 0 && h.behind == 0);
    OnlineRecords alone;
    alone.replace_last(race_by_team({mine(fin("Ben"))}, TeamResult::kWon, 5, 7));   // (alone: nothing)
    CHECK(alone.races().empty());
}

TEST(head_to_head_from_places) {
    OnlineRecords r;
    r.add(race(1, {{"Ben", "", 1}, {"Ann", kAnn, 2}, {"Bob", kBob, 3}}, 0));   // won
    r.add(race(2, {{"Ann", kAnn, 1}, {"Ben", "", 2}}, 1));                    // Ann ahead
    r.add(race(3, {{"Bob", kBob, 1}, {"Ben", "", 0}, {"Ann", kAnn, 0}}, 1));  // only Bob finished: Bob ahead; Ann neither
    r.add(race(4, {{"Ben", "", 1}}, 0));                                      // (alone: not kept)
    r.add(race(5, {{"Ben", "", 1}, {"Zed", "", 2}}, 0));                      // a name only
    r.add(race(6, {{"Ben", "", 1}, {"Ann", kAnn, 1}}, 0));                    // a tie: neither
    CHECK(r.races().size() == 5);
    const auto h = r.head_to_head(ann_is_friend);
    CHECK(h.size() == 3 && h[0].name == "Ann");   // (the friend first)
    CHECK(h[0].races == 4 && h[0].ahead == 1 && h[0].behind == 1);
    CHECK(h[1].name == "Bob" && h[1].races == 2 && h[1].ahead == 1 && h[1].behind == 1);
    CHECK(h[2].name == "Zed" && h[2].races == 1 && h[2].ahead == 1 && h[2].fp.empty());
}

// as the two-copy race left it at its `rank` report (tools/native/online_link_check.sh RACE=full, 2026-12-12): the host's car
// place 1, its finishers list [b3guest]; the joiner's car place 2, its list [b3player]
TEST(the_race_as_reported) {
    OnlineRecords host, join;
    host.add(race_from_results(fin("b3player"), 1, {fin("b3guest")}, {}, 1797025518));
    join.add(race_from_results(fin("b3guest"), 2, {fin("b3player")}, {}, 1797025518));
    CHECK(host.races()[0].me == 0 && host.races()[0].order[1].name == "b3guest");
    CHECK(join.races()[0].me == 1 && join.races()[0].order[0].name == "b3player");
    const auto hh = host.head_to_head(), jh = join.head_to_head();
    CHECK(hh.size() == 1 && hh[0].name == "b3guest" && hh[0].ahead == 1 && hh[0].behind == 0);
    CHECK(jh.size() == 1 && jh[0].name == "b3player" && jh[0].ahead == 0 && jh[0].behind == 1);
    // four players, this one third; a place the game did not set (0) or past the end: after the finishers
    const RaceRecord r = race_from_results(fin("Me"), 3, {fin("A"), fin("B"), fin("C")}, {}, 1);
    CHECK(r.me == 2 && r.order[0].name == "A" && r.order[1].name == "B" && r.order[3].name == "C" && r.order[2].place == 3);
    CHECK(race_from_results(fin("Me"), 0, {fin("A")}, {}, 1).me == 1 && race_from_results(fin("Me"), 9, {fin("A")}, {}, 1).me == 1);
    CHECK(race_from_results(fin(""), 1, {}, {}, 1).order.size() == 1);   // (alone: add() keeps none)
}

TEST(the_file_versions) {
    // a line from a test build before the version: its order and `finished` give the places
    OnlineRecords old;
    old.parse("# Burnout 3 online records\nrace 5 1 1 Ann|00112233445566aa Ben|- Cy|-\n");
    CHECK(old.races().size() == 1 && old.races()[0].me == 1 && old.races()[0].mode == -1);
    CHECK(old.races()[0].order[0].place == 1 && old.races()[0].order[1].place == 0 && old.races()[0].order[2].place == 0);
    CHECK(old.head_to_head()[0].behind == 1);   // (Ann: ahead of him)
    // version 2: a token not known skipped, and a player's fields past these; a damaged player or no me: the line skipped
    OnlineRecords v;
    v.parse("version 2\nrace 7 me=0 mode=3 laps=2 Ben|-|1|-1|x Ann|00112233445566aa|2|1 future\n"
            "race 8 mode=3 Ben|-|1|0 Ann|-|2|0\nrace 9 me=0 Ben|-|x|0 Ann|-|2|0\nrace 10 me=0 Ben|- Ann|-\n");
    CHECK(v.races().size() == 1 && v.races()[0].when == 7 && v.races()[0].mode == 3 && v.races()[0].order[1].team == 1);
    // written as version 2 and read back the same
    OnlineRecords back;
    back.parse(v.text());
    CHECK(back.text() == v.text() && v.text().find("\nversion 2\n") != std::string::npos);
}

TEST(a_line_read_by_its_own_form) {
    // review: a version-2 file without its "version" line, or with a damaged one, reads as version 2 (its me=)
    const std::string body = "race 7 me=0 mode=3 Ben|-|1|-1 Ann|00112233445566aa|1|-1\nrace 8 me=1 mode=0 Ann|-|1|-1 Ben|-|2|-1\n";
    for (const std::string head : {std::string(), std::string("versoin 2\n"), std::string("version x\n"), std::string("version 1\n")}) {
        OnlineRecords r;
        CHECK(r.parse(head + body) == 2 && r.races()[1].order[1].place == 2);
    }
    // old and new lines in one file: each by its own form
    OnlineRecords mixed;
    CHECK(mixed.parse("race 5 1 1 Ann|- Ben|-\n" + body) == 3);
}

namespace {
std::string file_text(const std::filesystem::path& f) {
    std::ifstream in(f, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
std::filesystem::path new_dir(const char* tag) {
    const std::filesystem::path d = std::filesystem::temp_directory_path() / (std::string(tag) + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(d);
    return d;
}
}  // namespace

TEST(odd_lines_kept_word_for_word) {
    // review: a line this build does not read (a later version's, or a damaged one) is kept as it is, in its place,
    // through saves -- never shown or counted
    const std::filesystem::path dir = new_dir("b3orecm");
    const std::string odd1 = "race 3 who=0 Ben/-/1 Ann/-/2", odd2 = "race 9 me=0 mode=3 Ben|-|x|0 Ann|-|2|0", odd3 = "game 4 something=new";
    { std::ofstream f(dir / OnlineRecords::kFile, std::ios::binary);
      f << "version 3\n" << odd1 << "\nrace 7 me=0 mode=3 Ben|-|1|-1 Ann|00112233445566aa|2|-1\n" << odd2 << "\n" << odd3 << "\n"; }
    OnlineRecords r;
    CHECK(r.load(dir) && r.races().size() == 1 && r.kept_lines() == 3);
    CHECK(r.head_to_head().size() == 1 && r.head_to_head()[0].races == 1);   // (the odd ones never counted)
    r.add(race(8, {{"Ben", "", 1}, {"Cy", "", 2}}, 0));
    CHECK(r.save(dir));
    OnlineRecords again;
    CHECK(again.load(dir) && again.races().size() == 2 && again.kept_lines() == 3);
    again.add(race(10, {{"Ben", "", 2}, {"Dee", "", 1}}, 0));
    CHECK(again.save(dir));
    const std::string t = file_text(dir / OnlineRecords::kFile);
    // (in their places: odd1 before the first race, odd2 and odd3 after it, the new races after them; word for word)
    const std::size_t p1 = t.find("\n" + odd1 + "\n"), pr = t.find("race 7 me=0"), p2 = t.find("\n" + odd2 + "\n"), p3 = t.find("\n" + odd3 + "\n"),
                      p8 = t.find("race 8 me=0"), p10 = t.find("race 10 me=0");
    CHECK(p1 != std::string::npos && pr != std::string::npos && p2 != std::string::npos && p3 != std::string::npos && p8 != std::string::npos && p10 != std::string::npos);
    CHECK(p1 < pr && pr < p2 && p2 < p3 && p3 < p8 && p8 < p10);
    std::filesystem::remove_all(dir);
}

TEST(a_file_none_of_whose_lines_reads_takes_a_new_race) {
    // review: such a file loads as "no races to show" and the next race is added to it (no longer refused for ever)
    const std::filesystem::path dir = new_dir("b3orecn");
    const std::string theirs = "version 9\nrace 1 who=0 Ben/-/1 Ann/-/2\nrace 2 who=1 Ann/-/1 Ben/-/2\n";
    { std::ofstream f(dir / OnlineRecords::kFile, std::ios::binary); f << theirs; }
    OnlineRecords r;
    std::size_t seen = 0;
    CHECK(r.parse(theirs, &seen) == 0 && seen == 2 && r.kept_lines() == 2);
    CHECK(r.load(dir) && r.races().empty() && !r.unread());
    r.add(race(3, {{"Ben", "", 1}, {"Ann", kAnn, 2}}, 0));
    CHECK(r.save(dir));
    const std::string t = file_text(dir / OnlineRecords::kFile);
    CHECK(t.find("\nrace 1 who=0 Ben/-/1 Ann/-/2\nrace 2 who=1 Ann/-/1 Ben/-/2\nrace 3 me=0") != std::string::npos);
    std::filesystem::remove_all(dir);
}

TEST(the_limit_counts_both_kinds) {
    // 500 lines at most, races and kept lines together: the oldest go first, of either kind
    std::string text = "version 2\nrace 1 future=1\n";
    for (int i = 0; i < 498; ++i) text += "race " + std::to_string(100 + i) + " me=0 mode=0 Ben|-|1|-1 Ann|-|2|-1\n";
    text += "race 2 future=2\n";
    OnlineRecords r;
    CHECK(r.parse(text) == 498 && r.kept_lines() == 2);
    r.add(race(9000, {{"Ben", "", 1}, {"Ann", "", 2}}, 0));     // (501: the oldest -- the first kept line -- goes)
    CHECK(r.races().size() == 499 && r.kept_lines() == 1);
    r.add(race(9001, {{"Ben", "", 1}, {"Ann", "", 2}}, 0));     // (501 again: now the oldest race)
    CHECK(r.races().size() == 499 && r.kept_lines() == 1 && r.races().front().when == 101);
    CHECK(r.text().find("race 2 future=2\n") != std::string::npos && r.text().find("race 1 future=1") == std::string::npos);
}

TEST(a_file_past_500_lines) {
    // review: past 500 a race read is taken (add says so) and the oldest goes -- never kept a second time as an odd line
    std::string text = "version 2\n";
    for (int i = 0; i < 510; ++i) text += "race " + std::to_string(1000 + i) + " me=0 mode=0 Ben|-|1|-1 Ann|-|2|-1\n";
    OnlineRecords r;
    CHECK(r.parse(text) == 500 && r.kept_lines() == 0);
    CHECK(r.races().front().when == 1010 && r.races().back().when == 1509);   // (the newest last)
    // 505 lines with a few odd ones among them: 500 in all, the oldest gone of either kind, the odd ones in their place
    std::string mixed = "version 2\nrace 1 future=1\n";
    for (int i = 0; i < 500; ++i) {
        mixed += "race " + std::to_string(2000 + i) + " me=0 mode=0 Ben|-|1|-1 Ann|-|2|-1\n";
        if (i == 250 || i == 499) mixed += "race " + std::to_string(i) + " future=" + std::to_string(i) + "\n";
    }
    mixed += "race 3 future=end\n";
    OnlineRecords m;
    m.parse(mixed);
    CHECK(m.races().size() + m.kept_lines() == 500 && m.kept_lines() == 3);
    const std::string t = m.text();
    CHECK(t.find("race 1 future=1") == std::string::npos && t.find("race 2000 me=0") == std::string::npos);   // (the oldest went)
    CHECK(t.find("race 2250 me=0") < t.find("race 250 future=250") && t.find("race 250 future=250") < t.find("race 2251 me=0"));
    CHECK(t.find("race 499 future=499") < t.find("race 3 future=end"));
    OnlineRecords again;
    again.parse(t);
    CHECK(again.text() == t);   // (read back the same: nothing twice)
}

TEST(a_damaged_file_copied_aside) {
    // a line that is not text (or past 4 KB) is not kept: the file as it was copied aside once before the next save
    const std::filesystem::path dir = new_dir("b3orecd");
    std::string bad = "race 7 me=0 mode=3 Ben|-|1|-1 Ann|-|2|-1\nrace \x01\x02 junk\n" + std::string(5000, 'x') + "\n";
    bad += std::string("race 8 me=0 mode=3 Ben|-|2|-1 Ann|-|1|-1\n");
    { std::ofstream f(dir / OnlineRecords::kFile, std::ios::binary); f << bad; }
    OnlineRecords r;
    CHECK(r.load(dir) && r.races().size() == 2 && r.damaged_lines() == 2 && r.kept_lines() == 0);
    CHECK(r.save(dir));
    CHECK(file_text(dir / (std::string(OnlineRecords::kFile) + ".damaged")) == bad);   // (as it was, byte for byte)
    r.add(race(9, {{"Ben", "", 1}, {"Ann", "", 2}}, 0));
    CHECK(r.save(dir));
    CHECK(file_text(dir / (std::string(OnlineRecords::kFile) + ".damaged")) == bad);   // (once: not copied again)
    OnlineRecords back;
    CHECK(back.load(dir) && back.races().size() == 3 && back.damaged_lines() == 0);
    // review: a second damage later is copied to a name of its own (.damaged-2), the first copy kept
    const std::string bad2 = "race 11 me=0 mode=0 Ben|-|1|-1 Ann|-|2|-1\n\x07" "bell\n";
    { std::ofstream f(dir / OnlineRecords::kFile, std::ios::binary); f << bad2; }
    OnlineRecords d2;
    CHECK(d2.load(dir) && d2.damaged_lines() == 1 && d2.save(dir));
    CHECK(file_text(dir / (std::string(OnlineRecords::kFile) + ".damaged")) == bad);
    CHECK(file_text(dir / (std::string(OnlineRecords::kFile) + ".damaged-2")) == bad2);
    // all nine names taken: the oldest copy replaced
    for (int k = 3; k <= OnlineRecords::kAsideCopies; ++k) { std::ofstream f(dir / (std::string(OnlineRecords::kFile) + ".damaged-" + std::to_string(k))); f << "x"; }
    std::filesystem::last_write_time(dir / (std::string(OnlineRecords::kFile) + ".damaged-5"), std::filesystem::file_time_type::clock::now() - std::chrono::hours(48));
    CHECK(OnlineRecords::aside_name(dir).filename() == std::string(OnlineRecords::kFile) + ".damaged-5");
    std::filesystem::remove_all(dir);
}

TEST(the_race_latch) {
    // review: one report a race -- a second one for the same latch is not taken
    RaceLatch l;
    l.launch();
    l.note(3, "Ben", 0, {{"Ann", 0}});
    CHECK(l.take_report() && !l.take_report());
    // a race left open (no way out marked) and a new launch with other players: none of the old ones kept
    RaceLatch o;
    o.note(5, "Ben", 0, {{"Ann", 0}, {"Cy", 0}});
    o.launch();
    o.note(5, "Ben", 0, {{"Dee", 0}});
    CHECK(o.players.size() == 1 && o.players[0].name == "Dee" && o.take_report());
    // a report with nothing latched: as a race, once
    RaceLatch n;
    CHECK(n.kind == -1 && n.take_report() && !n.take_report());
    // after over() (the race's own latch ended): kept for its report; the next driven VBlank a new race
    RaceLatch v;
    v.note(2, "Ben", 0, {{"Ann", 1}});
    v.over();
    CHECK(v.kind == 2 && v.team_of("Ann") == 1 && v.take_report());
    v.note(0, "Ben", 0, {{"Cy", 0}});
    CHECK(v.kind == 0 && v.team_of("Ann") == -1 && v.take_report());
    // the launch twice (the ROOM's many VBlanks) keeps a fresh latch fresh
    RaceLatch f;
    f.launch(); f.launch();
    CHECK(!f.driven && !f.reported);
}

TEST(team_crush_score_page_settling) {
    // the total changing at state 10: written only once it has held 30 VBlanks
    TeamCrushPage p;
    CHECK(p.frame(7, 0) == -1 && p.frame(8, 0) == -1);
    CHECK(p.frame(10, 0) == -1);                       // (the joiner's own still 0)
    for (int i = 0; i < 10; ++i) CHECK(p.frame(10, 0) == -1);
    CHECK(p.frame(10, 192528) == -1);                  // (it changes: counted again)
    std::int64_t got = -1;
    int n = 0;
    for (int i = 0; i < 40 && got < 0; ++i, ++n) got = p.frame(10, 192528);
    CHECK(got == 192528 && n == TeamCrushPage::kHeld);
    CHECK(p.frame(10, 192528) == -1 && p.frame(13, 0) == -1);   // (written once; Next Round: nothing more)
    // left 5 VBlanks after reaching 10 (Quit To Lobby: the stage gone): the last total read
    TeamCrushPage q;
    q.frame(10, 148263);
    for (int i = 0; i < 4; ++i) q.frame(10, 148263);
    CHECK(q.left() == 148263 && q.left() == -1);
    // 13 without a 10 (a round broken off before its score page): nothing; nor a new round's start
    TeamCrushPage r;
    CHECK(r.frame(7, 0) == -1 && r.frame(13, 0) == -1 && r.frame(0, 0) == -1 && r.left() == -1);
    // the page left by a new round's start (state < 7) before it settled: written then
    TeamCrushPage s2;
    s2.frame(10, 5);
    CHECK(s2.frame(0, 0) == 5);
}

TEST(road_rage_its_outcome_when_the_game_decides_it) {
    // Ben BLUE (team 0) with Cy, Ann RED (team 1); decided(): 0 not decided, 1 BLUE, 2 RED
    const std::vector<RaceEntry> ben{mine(fin("Ben", 0, 0)), fin("Cy", 0, 0), fin("Ann", 0, 1)};
    const std::vector<RaceEntry> ann{mine(fin("Ann", 0, 1)), fin("Ben", 0, 0), fin("Cy", 0, 0)};
    // 1. at the report, not decided yet: the line with every place 0, waiting
    RoadRagePending p;
    const RaceRecord open = p.report(ben, 0, 5);
    CHECK(p.waiting && open.mode == 2 && open.order.size() == 3);
    for (const auto& q : open.order) CHECK(q.place == 0);
    // 2. decided later (BLUE): the line once, BLUE 1 and RED 2; nothing more after
    RaceRecord done;
    CHECK(!p.decide(0, &done) && p.waiting);
    CHECK(p.decide(1, &done) && !p.waiting && done.when == 5);
    CHECK((places_in_file(done) == std::map<std::string, unsigned>{{"Ben", 1}, {"Cy", 1}, {"Ann", 2}}));
    CHECK(!p.decide(1, &done) && !p.decide(2, &done));
    // the same race on Ann's copy, decided at once (already known at her report): the same places
    RoadRagePending pa;
    const RaceRecord at_once = pa.report(ann, 1, 5);
    CHECK(!pa.waiting && places_in_file(at_once) == places_in_file(done));
    // 3. left before it was decided (RESULTS or ONLINE left; the next launch with no answer): stays without an outcome
    RoadRagePending l;
    l.report(ben, 0, 6);
    CHECK(!l.decide(0, nullptr));
    l.end();
    CHECK(!l.waiting && !l.decide(2, nullptr));   // (a later answer is another race's)
    OnlineRecords r;
    r.add(open);
    for (const auto& h : r.head_to_head()) CHECK(h.ahead == 0 && h.behind == 0);   // (counted neither way)
    // 4. the next launch takes the last answer first (RED: Ann's team won), then ends the waiting
    RoadRagePending n;
    n.report(ben, 0, 7);
    RaceRecord red;
    CHECK(n.decide(2, &red));
    n.end();
    CHECK((places_in_file(red) == std::map<std::string, unsigned>{{"Ben", 2}, {"Cy", 2}, {"Ann", 1}}));
    // no team known for this player: not decided, nothing to wait for
    RoadRagePending u;
    u.report({mine(fin("Ben")), fin("Ann", 0, 1)}, 1, 8);
    CHECK(!u.waiting);
    CHECK(road_rage_result(1, 0) == TeamResult::kWon && road_rage_result(2, 0) == TeamResult::kLost &&
          road_rage_result(2, 1) == TeamResult::kWon && road_rage_result(0, 1) == TeamResult::kNotDecided);
}

TEST(the_latch_teams_and_a_new_race) {
    // review: the team byte as online_ui reads it -- anything but 0 is RED (1)
    RaceLatch l;
    CHECK(l.note(2, "Ben", 0, {{"Ann", 7}, {"Cy", 0}}));   // (the first driven VBlank: a new race)
    CHECK(l.my_team == 0 && l.team_of("Ann") == 1 && l.team_of("Cy") == 0);
    CHECK(!l.note(2, "Ben", 255, {{"Ann", 1}}) && l.my_team == 1);   // (the same race: no new one)
    // review: a waiting Road Rage line ends with the next race's start, tied to that race (not to the answer's 0):
    // the answer still 0 in the same race keeps it waiting; a new race ends it, with no ROOM frame between
    const std::vector<RaceEntry> ben{mine(fin("Ben", 0, 0)), fin("Ann", 0, 1)};
    RoadRagePending p;
    p.report(ben, 0, 5);
    CHECK(!l.note(2, "Ben", 0, {}) && p.waiting);   // (still this race: waiting)
    l.over();
    if (l.note(0, "Ben", 0, {{"Dee", 0}})) p.end();   // (the next race's first driven VBlank, no launch before it)
    CHECK(!p.waiting && !p.decide(2, nullptr));       // (its answer never written into the old line)
    RaceLatch f;
    f.launch();
    CHECK(f.note(5, "Ben", 0, {}) && !f.note(5, "Ben", 0, {}));
}

TEST(kept_beside_the_key) {
    OnlineRecords r;
    r.add(race(1700000000, {{"Ann Lee", kAnn, 1}, {"Ben", "", 2}}, 1));
    OnlineRecords back;
    back.parse(r.text());
    CHECK(back.races().size() == 1 && back.races()[0].order[0].name == "Ann Lee" && back.races()[0].order[0].fp == kAnn && back.races()[0].me == 1);
    back.parse("version 2\nrace x me=0 a|-|1|-1\nrace 1 me=0 a|-|1|-1 b|zz|2|-1\nnonsense\nrace 5 me=1 a|-|1|-1 b|-|2|-1\n");
    CHECK(back.races().size() == 1 && back.races()[0].when == 5);   // (damaged lines skipped)
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("b3orec" + std::to_string(std::random_device{}()));
    CHECK(r.save(dir));
    OnlineRecords l;
    CHECK(l.load(dir) && l.races().size() == 1);
    // saves160 (L4): a history file there that does not read is never written over (the race kept out of it)
    if (::geteuid() != 0) {
        const std::filesystem::path f = dir / OnlineRecords::kFile;
        std::filesystem::permissions(f, std::filesystem::perms::none);
        OnlineRecords u;
        CHECK(!u.load(dir));
        u.add(race(1700000100, {{"Ben", "", 1}, {"Ann", kAnn, 2}}, 1));
        CHECK(!u.save(dir));
        std::filesystem::permissions(f, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
        CHECK(u.save(dir));   // (review: read again before the next save: the history kept, this session's race added)
        OnlineRecords again;
        CHECK(again.load(dir) && again.races().size() == 2);
    }
    std::filesystem::remove_all(dir);
}

TEST_MAIN("RECORDS: this player's online history (online_records.h)")
