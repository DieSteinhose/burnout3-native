// test_online_screens.cpp -- the online screens' specs (tools/native/online_screens.h): the ROOM in style A
#include "online_screens.h"
#include "online_prerace.h"
#include "online_room_rules.h"
#include "filter_drop_log.h"
#include "online_msg_queue.h"
#include "online_rr_results.h"
#include "game_words_seen.h"
#include <map>
#include <limits>
#include "test.h"

using namespace b3native::online_screens;

namespace {
RoomView room(bool host) {
    RoomView v;
    v.title = "BEN'S GAME";
    v.we_host = host;
    v.players = {{"Ben", "hudtex:00001000:0", "Compact Type 1", 0, true, true, host},
                 {"Ann", "", "Coupe Type 1", 38, false, true, false},
                 {"Max", "", "", 164, false, false, !host}};
    v.race = {{"Mode", "Single Race"}, {"Code", "EJ6J-QXBE", 0xF2B233}};
    v.chat = {{"Ben", "go go go", "kBen"}, {"Ann", "gg", "kAnn"}};
    v.can_start = host;
    return v;
}
bool has(const std::string& s, const std::string& line) { return ("\n" + s + "\n").find("\n" + line + "\n") != std::string::npos; }
}  // namespace

TEST(room_host_spec) {
    RoomState st;
    RoomView v = room(true);
    st.fix_focus(v.players);
    const std::string s = room_a_spec(v, st, "");
    CHECK(s.rfind("BEN'S GAME\tscreenroom\nstyle\tA\nfullframe\n", 0) == 0);
    CHECK(has(s, "card\tPLAYERS  3 / 6"));
    CHECK(has(s, "head\tCAR|PLAYER|PING|READY"));
    CHECK(has(s, "player\thudtex:00001000:0\tBen  (host)\tCompact Type 1\thost\trfhm"));   // (host: ready, the focus, host, me)
    CHECK(has(s, "player\t\tAnn\tCoupe Type 1\t#3DDC5A:38 ms\tr"));
    CHECK(has(s, "player\t\tMax\tchoosing a car...\t#F2B233:164 ms\t"));   // (no car yet; amber ping; not ready: a dash)
    CHECK(has(s, "info\tCode\tEJ6J-QXBE\tF2B233"));
    CHECK(has(s, "info\tReady\t2 of 3"));
    CHECK(has(s, "msg\tAnn\tgg"));
    CHECK(has(s, "entry\tT: type a message"));
    CHECK(has(s, "key\ttriangle\tEsc\tLeave"));
    CHECK(has(s, "key\tcircle\tX\tOptions"));
    CHECK(has(s, "key\tr1\tT\tChat"));
    CHECK(s.find("\tEnter\t") == std::string::npos);   // (the host's own row focused: no card)
    st.move(+1, v.players);
    CHECK(has(room_a_spec(v, st, ""), "key\tcross\tEnter\tCard"));
    CHECK(has(s, "key\tstart\tSpace\tStart\tright"));
    CHECK(has(s, "key\tsquare\tV\tCopy code"));   // (the host is always ready: V copies the code)
    CHECK(has(s, "hint\tStart waits for everyone: Max is not ready"));   // (its own row focused: what the Start waits for)
    CHECK(has(room_a_spec(v, st, ""), "hint\tAnn's card: add as friend, mute, kick   -   Start waits for everyone: Max is not ready"));
    CHECK(s.find("note\t") == std::string::npos || has(s, "note\twaiting for players..."));
}

TEST(room_joiner_spec) {
    RoomState st;
    RoomView v = room(false);
    st.move(+1, v.players);   // (Ann focused)
    const std::string s = room_a_spec(v, st, "");
    CHECK(has(s, "key\tsquare\tV\tReady"));                           // (Max, not ready: V says Ready)
    CHECK(has(s, "key\tstart\tSpace\t~Start: Ben starts the race\tright"));   // (a joiner's Start: dimmed, its reason)
    CHECK(has(s, "hint\tAnn's card: add as friend, mute   -   When you're ready, tell the host"));
    v.players[2].ready = true;
    const std::string r = room_a_spec(v, st, "");
    CHECK(has(r, "key\tsquare\tV\tNot ready"));
    CHECK(has(r, "info\tReady\t3 of 3"));
}

TEST(room_alone_and_typing) {
    RoomState st;
    RoomView v = room(true);
    v.players.resize(1);
    v.can_start = false;
    std::string s = room_a_spec(v, st, "");
    CHECK(has(s, "key\tstart\tSpace\t~Start: waiting for players\tright"));
    CHECK(s.find("\tEnter\t") == std::string::npos);   // (no one else: no card)
    CHECK(s.find("info\tReady") == std::string::npos);
    CHECK(has(s, "note\twaiting for players..."));
    v.typing = true;
    v.typed = "hi\tthere";
    s = room_a_spec(v, st, "");
    CHECK(has(s, "entry\thi there_"));   // (a tab never splits the spec's fields)
    CHECK(has(s, "key\ttriangle\tEsc\tCancel") || s.find("key\ttriangle\tEsc\t") != std::string::npos);
    CHECK(s.find("\tSpace\t") == std::string::npos);
}

TEST(room_focus_and_mute) {
    RoomState st;
    RoomView v = room(true);
    st.move(+5, v.players);
    CHECK(st.focus == 2 && st.focus_name == "Max");
    v.players.erase(v.players.begin() + 1);   // (Ann leaves: the focus stays on Max)
    st.fix_focus(v.players);
    CHECK(st.focus == 1);
    st.toggle_mute("kBen");   // (by the player's key -- review)
    const std::string s = room_a_spec(v, st, "");
    CHECK(s.find("msg\tBen\t") == std::string::npos);   // (§7.5: a muted player's lines show nothing)
    {   // (another player of that name -- a later Ben, another key -- is not muted)
        RoomView w = v;
        w.chat.push_back({"Ben", "hello", "kBen2"});
        CHECK(room_a_spec(w, st, "").find("msg\tBen\thello") != std::string::npos);
    }
    st.toggle_mute("kBen");
    CHECK(room_a_spec(v, st, "").find("msg\tBen\tgo go go") != std::string::npos);
    v.song_corner = true;
    CHECK(has(room_a_spec(v, st, ""), "keyfree\t360"));
}

TEST(room_every_language) {
    for (const char* l : {"", "FR", "GE", "IT", "SP", "DU", "SW"}) {
        RoomState st;
        for (bool host : {true, false}) {
            const std::string s = room_a_spec(room(host), st, l);
            CHECK(s.find("{}") == std::string::npos);
            CHECK(s.find("\nhint\t") != std::string::npos);
        }
    }
}

TEST(prerace_band) {
    BandView v;
    v.players = {{"Ben", "hudtex:1:0", true, false}, {"Ann", "", true, true}, {"Max", "", false, false}};
    v.timeout_left_s = 7.2f;
    std::string s = band_spec(v, "");
    CHECK(s.rfind("GET READY\tscreenroom\nstyle\tP\n", 0) == 0);
    CHECK(has(s, "hint\tWAITING FOR MAX   -   at the latest in 0:08"));
    CHECK(has(s, "player\thudtex:1:0\tBen\tloaded\t\tr"));
    CHECK(has(s, "player\t\tAnn\tloaded\t\trm"));
    CHECK(has(s, "player\t\tMax\tloading...\t\t"));
    CHECK(s.find("\tEsc\t") == std::string::npos);   // (no Leave mid-load yet)
    v.can_leave = true;
    CHECK(has(band_spec(v, ""), "key\ttriangle\tEsc\tLeave\tright"));
    v.players[2].loaded = true;
    v.start_in_s = 0.4f;
    CHECK(has(band_spec(v, ""), "hint\tSTARTING   -   in 0:01"));
    {   // (never this player's own name: Ann still loading, Max loading too -- only Max named; Ann alone -- no waiting line)
        BandView w = v;
        w.start_in_s = -1;
        w.players[1].loaded = false;
        w.players[2].loaded = false;
        CHECK(has(band_spec(w, ""), "hint\tWAITING FOR MAX   -   at the latest in 0:08"));
        w.players[2].loaded = true;
        CHECK(band_spec(w, "").find("WAITING FOR") == std::string::npos && band_spec(w, "").find("ANN") == std::string::npos);
    }
    CHECK(mmss(61.0f) == "1:01" && mmss(-3) == "0:00");
}

TEST(results_screen) {
    RoomState st;
    ResultsView v;
    v.rows = {{"Ann", "", "Coupe Type 1", 1, true, false, false, false, 151.5f},
              {"Ben", "", "Compact Type 1", 2, true, false, true, true, 153.75f},
              {"Max", "", "Sport Type 1", 3, false, false, false, false, 0, 2, 0.84f}};
    const std::string s = results_a_spec(v, st, "");
    CHECK(s.rfind("RESULTS\tscreenroom\nstyle\tA\nfullframe\n", 0) == 0);
    CHECK(has(s, "card\tTHE RACE: 2 OF 3 FINISHED"));
    CHECK(has(s, "head\tCAR|PLAYER|TIME|-"));   // (no READY / DONE column)
    CHECK(has(s, "player\t\t1  Ann\tCoupe Type 1\t#3DDC5A:2:31.50\t"));
    CHECK(has(s, "player\t\t2  Ben  (host)\tCompact Type 1\t#3DDC5A:2:33.75\thm"));
    CHECK(has(s, "player\t\t3  Max\tSport Type 1\t#F2B233:lap 2, 0.8 km\t"));
    CHECK(has(s, "card\tWAITING FOR \x01" "MAX\x02"));   // (the names marked: b3settings/title_lines.h wraps between them)
    CHECK(s.find("Time left") == std::string::npos && s.find("no limit") == std::string::npos);   // (the game has no limit: no line)
    CHECK(has(s, "info\tThen\tthe rematch room"));
    CHECK(s.find("\nhint\t") == std::string::npos);   // (someone still driving: no hint)
    CHECK(has(s, "key\tcross\tEnter\tTo the room\tright"));
    CHECK(race_time(151.5f) == "2:31.50");
    CHECK(race_time(151.4f) == "2:31.39");   // (cut from the float's exact value, 151.39999..., as the game's own pages: not rounded -- review)
    CHECK(race_time(89.999f) == "1:29.99");
    {   // (review: a player gone mid-race is shown as such, never waited for; no km before a lap length is known)
        ResultsView w = v;
        w.rows[2].left = true;
        const std::string l = results_a_spec(w, st, "");
        CHECK(has(l, "player\t\t3  Max\tSport Type 1\t#8696BE:left the race\t") && has(l, "card\tEVERYONE FINISHED"));
        w.rows[2].left = false;
        w.rows[2].km = -1;
        CHECK(has(results_a_spec(w, st, ""), "player\t\t3  Max\tSport Type 1\t#F2B233:lap 2\t"));
    }
    const std::string nt = results_a_spec(v, st, "");
    CHECK(nt.find("\tT\t") == std::string::npos);   // (no T where typing does not work)
    CHECK(nt.find("\nentry\t") == std::string::npos);   // (nor its 'T: type a message' line)
    v.rows[2].finished = true;
    v.rows[2].time_s = 160;
    const std::string a = results_a_spec(v, st, "");
    CHECK(has(a, "card\tEVERYONE FINISHED") && a.find("Time left") == std::string::npos);
    {   // (the host: who pressed To the room and waits for its press, named -- with the chat open too, in every language)
        ResultsView w = v;
        w.waiting_on_me = {"Ann", "Max"};
        CHECK(has(results_a_spec(w, st, ""), "info\tWaiting for you\tANN, MAX"));
        CHECK(has(results_a_spec(w, st, ""), "key\tcross\tEnter\tTo the room\tright"));   // (only its press goes on: the key stays)
        w.typing = true;
        w.typed = "gg";
        CHECK(has(results_a_spec(w, st, ""), "info\tWaiting for you\tANN, MAX"));
        for (const char* l : {"FR", "GE", "IT", "SP", "DU", "SW", "JA"}) {
            const std::string x = results_a_spec(w, st, l);
            CHECK(x.find("\tANN, MAX\n") != std::string::npos && x.find("Waiting for you") == std::string::npos);
        }
        w.host_left = "Ben left, so the game ended.";   // (a joiner's screen never: the host's words win)
        CHECK(results_a_spec(w, st, "").find("ANN, MAX") == std::string::npos);
        w = v;
        CHECK(results_a_spec(w, st, "").find("Waiting for you") == std::string::npos);   // (nobody waiting: no line)
    }
    {   // (a joiner who pressed To the room: the host's press awaited, no To the room key; Leave stays)
        ResultsView w = v;
        w.waiting_for_host = "Ben";
        const std::string h = results_a_spec(w, st, "");
        CHECK(has(h, "card\tWAITING FOR BEN") && h.find("EVERYONE FINISHED") == std::string::npos);
        CHECK(h.find("key\tcross\tEnter\tTo the room") == std::string::npos && has(h, "key\ttriangle\tEsc\tLeave"));
        CHECK(h.find("\nhint\t") == std::string::npos);   // (no hint naming a key that is gone)
        ResultsView g = v;   // (the host gone: its words in place of WAITING FOR / EVERYONE FINISHED, no hint, the keys stay)
        g.host_left = "Ben left, so the game ended.";
        const std::string hl = results_a_spec(g, st, "");
        CHECK(has(hl, "card\tBen left, so the game ended.") && hl.find("EVERYONE FINISHED") == std::string::npos && hl.find("\nhint\t") == std::string::npos);
        CHECK(has(hl, "key\ttriangle\tEsc\tLeave") && has(hl, "key\tcross\tEnter\tTo the room\tright"));
        ResultsView c = v;   // (the host's countdown: the game's own line, its key Cancel, no hint)
        c.countdown = "Exiting to lobby in 12 seconds";
        const std::string k = results_a_spec(c, st, "");
        CHECK(has(k, "card\tExiting to lobby in 12 seconds") && has(k, "key\tcross\tEnter\tCancel\tright"));
        CHECK(k.find("To the room") == std::string::npos && k.find("\nhint\t") == std::string::npos);
        w.rows[2].finished = false;   // (someone still racing: still the host awaited)
        CHECK(has(results_a_spec(w, st, ""), "card\tWAITING FOR BEN") && !has(results_a_spec(w, st, ""), "card\tWAITING FOR MAX"));
    }
}

TEST(leave_and_refuse_messages) {
    const Message k = leave_message(LeaveWhy::kKicked, "Ben", "");
    CHECK(k.title == "LEFT THE GAME" && k.line == "Ben removed you from the game." && !k.ask);
    const Message h = leave_message(LeaveWhy::kHostLeft, "Ben", "");
    CHECK(leave_message(LeaveWhy::kKicked, "", "").line == "You were removed from the game.");
    CHECK(host_left_plain("Ben", "").line == "Ben left, so the game ended." && !host_left_plain("Ben", "").ask);
    CHECK(h.title == "GAME CLOSED" && h.ask && h.line.find("Make your own?") != std::string::npos);
    CHECK(refuse_message(RefuseWhy::kFull, "Kai", "", 4, 4).line == "The game of Kai is full (4 of 4). It shows in FIND GAMES again when a place opens.");
    CHECK(refuse_message(RefuseWhy::kOtherMods, "Zed", "", 0, 0, "Traffic: Extreme").ask);
    for (const char* l : {"", "FR", "GE", "IT", "SP", "DU", "SW"})
        for (int w = 0; w < 6; ++w) CHECK(refuse_message(RefuseWhy(w), "Kai", l, 3, 4, "x").line.find("{}") == std::string::npos);
}

TEST(card_label_sentence_case) {   // a game word as the CREATE card's label (ROUNDS in the crash modes)
    CHECK(sentence_case("ROUNDS") == "Rounds" && sentence_case("MANCHES") == "Manches" && sentence_case("RUNDEN") == "Runden");
    CHECK(sentence_case("OMG\xC3\x85NGAR") == "Omg\xC3\xA5ngar");   // (Swedish: its \xC3\x85 lowered)
    CHECK(sentence_case("\xC3\x89TAPES") == "\xC3\x89tapes");   // (an accented first letter kept)
    CHECK(sentence_case("\xE3\x83\xA9\xE3\x82\xA6\xE3\x83\xB3\xE3\x83\x89") == "\xE3\x83\xA9\xE3\x82\xA6\xE3\x83\xB3\xE3\x83\x89");   // (Japanese as it is)
}

TEST(room_options_and_friend_join) {
    namespace orr = b3native::online_room;
    CHECK(orr::room_options_allowed(1));   // (listed: CHANGE CAR, GAME SETTINGS, SWITCH TEAMS)
    for (unsigned m : {0u, 0xBu, 0xDu, 0x11u}) CHECK(!orr::room_options_allowed(m));   // (the launch begun, or already left for car select)
    CHECK(orr::friend_join_on_yes("172.31.0.5:22110") == orr::FriendJoin::kJoin);
    CHECK(orr::friend_join_on_yes("") == orr::FriendJoin::kGameGone);   // (no longer hosting when Yes came)
}

TEST(lost_message_reason_first) {   // a joiner's lost / gone game (box 2868): the refusal's words before CONNECTION LOST
    LostFacts f;
    f.host = "Ben";
    const std::string lost = leave_message(LeaveWhy::kConnectionLost, "Ben", "").line, left = leave_message(LeaveWhy::kHostLeft, "Ben", "").line;
    CHECK(lost_message(f, true, "").line == lost && lost_message(f, true, "").title == "CONNECTION LOST");   // (nothing known: the box's own)
    CHECK(lost_message(f, true, "").line.find("lost the connection to Ben") != std::string::npos);   // (a host only silent: the lost connection, by name)
    CHECK(lost_message(f, false, "").line == left);   // (the game gone: the host left)
    LostFacts v = f;   // another version: its line, whatever else is known
    v.version_line = "The host runs a newer version of the port (9.9). Update to join.";
    v.mods = "Traffic: Extreme";
    v.kicked = v.host_done = true;
    for (bool c : {true, false}) CHECK(lost_message(v, c, "").line == v.version_line && !lost_message(v, c, "").ask);
    LostFacts m = f;   // another mod set: the host's mods named
    m.mods = "Traffic: Extreme";
    m.kicked = true;
    CHECK(lost_message(m, true, "").line.find("Traffic: Extreme") != std::string::npos && lost_message(m, true, "").line != lost);
    {   // the host without mods: this player's own are named, never "none"
        LostFacts n;
        n.mods = "none";
        n.own_mods = "Aftertouch vs AI, Takedown Camera Tuning";
        CHECK(lost_message(n, false, "").line == "This game has no mods on. Turn yours off in the launcher: Aftertouch vs AI, Takedown Camera Tuning.");
        for (const char* l : {"", "fr", "de", "it", "es", "nl", "sv", "ja"})
            CHECK(lost_message(n, false, l).line.find(n.own_mods) != std::string::npos && lost_message(n, false, l).line.find("none") == std::string::npos);
        n.own_mods.clear();
        CHECK(lost_message(n, false, "").line.find("none") != std::string::npos);   // (its own not known: the plain line)
    }
    {   // the same mods on both sides, refused all the same: their gameplay settings differ (the names in another order too)
        LostFacts n;
        n.mods = "Grip, Takedown Camera Tuning";
        n.own_mods = "Takedown Camera Tuning, Grip";
        CHECK(lost_message(n, false, "").line == "This game's mod settings differ from yours: Grip, Takedown Camera Tuning. Set them as the host has them.");
        for (const char* l : {"FR", "GE", "IT", "SP", "DU", "SW", "JA"})
            CHECK(lost_message(n, false, l).line.find("Grip") != std::string::npos && lost_message(n, false, l).line.find("Set them as") == std::string::npos);
        n.own_mods = "Grip";   // (another set: the mods differ, as before)
        CHECK(lost_message(n, false, "").line.find("mod settings") == std::string::npos);
    }
    LostFacts k = f;   // put out: by whom
    k.kicked = true;
    k.kicker = "Ben";
    k.host_done = true;
    CHECK(lost_message(k, true, "").line == "Ben removed you from the game." && lost_message(k, false, "").line == "Ben removed you from the game.");
    LostFacts d = f;   // the host made no new game: the host's words, not CONNECTION LOST
    d.host_done = true;
    CHECK(lost_message(d, true, "").line == left);
    for (const char* l : {"", "FR", "GE", "IT", "SP", "DU", "SW", "JA"})
        for (const LostFacts* x : {&f, &m, &k, &d}) CHECK(lost_message(*x, true, l).line.find("{}") == std::string::npos && !lost_message(*x, true, l).line.empty());
}

TEST(loaded_list_tail) {   // the host's 'L' list: the entries every copy reads, the band's seconds after them (menus)
    using namespace b3native::online;
    std::string l = std::string("L") + char(2) + std::string("\0\0\0\x07\x01", 5) + std::string("\0\0\x01\x02\x00", 5);
    std::vector<LoadedEntry> e;
    int secs = 0;
    CHECK(parse_loaded_list(l, &e, &secs) && e.size() == 2 && e[0].id == 7 && e[0].loaded && e[1].id == 258 && !e[1].loaded && secs == -1);   // (an old list)
    std::string t = l;
    append_secs_left(t, 7.2f);
    CHECK(parse_loaded_list(t, &e, &secs) && e.size() == 2 && secs == 8);
    CHECK(t.compare(0, l.size(), l) == 0);   // (the entries unchanged: an old reader reads the same)
    std::string u = l;
    append_secs_left(u, -1);
    CHECK(parse_loaded_list(u, &e, &secs) && secs == -1);
    append_secs_left(u = l, 900);
    CHECK(parse_loaded_list(u, &e, &secs) && secs == 254);
    CHECK(!parse_loaded_list("C12", &e, &secs));
    CHECK(parse_loaded_list(std::string("L") + char(3) + std::string("\0\0\0\x01\x01", 5), &e, &secs) && e.size() == 1 && secs == -1);   // (cut short)
}

TEST(room_focus_none) {   // (review: the game's selected row empty -- a player gone from it -- no highlight, no card on anyone else)
    RoomState st;
    RoomView v = room(true);
    st.focus = static_cast<std::size_t>(-1);
    const std::string s = room_a_spec(v, st, "");
    CHECK(s.find("\tf\n") == std::string::npos && s.find("rfhm") == std::string::npos && s.find("rf\n") == std::string::npos);
    CHECK(s.find("\tEnter\t") == std::string::npos);
    CHECK(s.find("'s card") == std::string::npos);
}

TEST(room_not_ready_words) {   // (two or more not ready: "are"; one: "is")
    RoomState st;
    RoomView v = room(true);
    for (RoomPlayer& p : v.players) if (!p.host) p.ready = false;
    CHECK(room_a_spec(v, st, "").find(" are not ready") != std::string::npos);
    bool first = true;
    for (RoomPlayer& p : v.players) if (!p.host) { p.ready = !first; first = false; }
    const std::string one = room_a_spec(v, st, "");
    CHECK(one.find(" is not ready") != std::string::npos && one.find(" are not ready") == std::string::npos);
}

TEST(shown_names_one_rule) {   // (bare everywhere; the tag only when two players share a bare name -- rows and chat alike)
    RoomState st;
    RoomView v = room(true);
    v.players[1].name = "Maximilian#0427";
    v.chat = {{"Maximilian#0427", "hi", "k1"}};
    std::string s = room_a_spec(v, st, "");
    CHECK(s.find("#0427") == std::string::npos && has(s, "msg\tMaximilian\thi") && s.find("\tMaximilian\t") != std::string::npos);
    v.players[2].name = "Maximilian";   // (another Maximilian: both keep their tags)
    s = room_a_spec(v, st, "");
    CHECK(has(s, "msg\tMaximilian#0427\thi") && s.find("Maximilian#0427") != std::string::npos);
    ResultsView r;
    r.rows = {{"Ben#5283", "", "Coupe", 1, true, false, true, true, 90.0f}, {"Ann", "", "Coupe", 2, true, false, false, false, 91.0f}};
    r.chat = {{"Ben#5283", "gg", "k"}};
    const std::string rs = results_a_spec(r, st, "");
    CHECK(rs.find("#5283") == std::string::npos && has(rs, "msg\tBen\tgg"));
    BandView b;
    b.players = {{"Ben#0427", "", true, true}, {"Ben", "", false, false}};
    const std::string bs = band_spec(b, "");
    CHECK(bs.find("Ben#0427") != std::string::npos);   // (two Bens: told apart)
}

// capitals with their accents (the text-fit pass: ALeATOIRE in French): Latin-1 letters, oe and y-diaeresis upper-cased,
// other two-byte letters and ASCII marks kept
TEST(upper_keeps_accents) {
    CHECK(upper("Al\xC3\xA9" "atoire") == "AL\xC3\x89" "ATOIRE");
    CHECK(upper("Jos\xC3\xA9, \xC3\xA0 bient\xC3\xB4t") == "JOS\xC3\x89, \xC3\x80 BIENT\xC3\x94T");
    CHECK(upper("\xC5\x93uvre \xC3\xBF") == "\xC5\x92UVRE \xC5\xB8");
    CHECK(upper("a\xC3\xB7" "b") == "A\xC3\xB7" "B");   // (the division sign: no capital)
    CHECK(upper("Max#4052: 1/6") == "MAX#4052: 1/6");
}

// (2026-12-24) rows by identity: A B C shown, the highlight on B; A goes -- B keeps its row, Enter there is B; B goes and D
// comes in the same refresh -- B's number names nothing (D takes a never used one); a freed number rests 3 s
TEST(list_rows_by_identity) {
    using b3native::online_screens::RowSlots;
    RowSlots r(8);
    const auto first = r.assign({"A", "B", "C"}, 100);
    CHECK(first == std::vector<int>({0, 1, 2}));
    const int b = first[1];
    const auto second = r.assign({"B", "C"}, 110);   // (A gone above it)
    CHECK(second[0] == b && r.key(b) == "B" && r.was_freed(0));
    const auto third = r.assign({"D", "C"}, 120);    // (B out, D in: one refresh)
    CHECK(r.key(b).empty() && third[0] != b && third[0] != 0 && r.key(third[0]) == "D" && r.was_freed(b));
    CHECK(r.key(-1).empty() && r.key(99).empty());
    RowSlots small(2);   // (all used: a freed number again only after its rest)
    small.assign({"A", "B"}, 100);
    CHECK(small.assign({"B", "C"}, 110) == std::vector<int>({1, -1}));
    CHECK(small.assign({"B", "C"}, 110 + RowSlots::kRest) == std::vector<int>({1, 0}));
}

// onlscreens W21-W23: who can join a game the port makes. A rematch makes the last game as it stands now -- WHO CAN JOIN
// changed in the ROOM (OPTIONS, GAME SETTINGS) is kept; not known: Friends only; an INVITE's game is Friends only and
// QUICK MATCH's for Anyone, whatever the last game was
TEST(who_can_join_one_truth) {
    using b3native::online_room::MadeBy;
    using b3native::online_room::who_can_join;
    CHECK(who_can_join(MadeBy::kRematch, true, true) == 1);    // (Friends only, chosen in the ROOM: kept)
    CHECK(who_can_join(MadeBy::kRematch, true, false) == 0);   // (opened to Anyone in the ROOM: kept)
    CHECK(who_can_join(MadeBy::kRematch, false, false) == 1);  // (not known: Friends only)
    for (bool fo : {false, true}) {
        CHECK(who_can_join(MadeBy::kInvite, true, fo) == 1);       // (after an Anyone game: still Friends only)
        CHECK(who_can_join(MadeBy::kQuickMatch, true, fo) == 0);   // (after a Friends only game: still listed)
    }
}

// who can join, by the reason handed over with the order to make the game -- every
// way of making one x a rematch flag left set (it must not matter) x the last game's setting
TEST(who_can_join_by_reason_table) {
    using b3native::online_room::Why;
    using b3native::online_room::who_for;
    struct Row { Why why; bool fo_now; int want; };
    const Row rows[] = {
        {Why::kRematch, true, 1},  {Why::kRematch, false, 0},     // (the last game as it stands now)
        {Why::kInvite, true, 1},   {Why::kInvite, false, 1},      // (an INVITE's game: Friends only, whatever came before)
        {Why::kQuickMatch, true, 0}, {Why::kQuickMatch, false, 0}, // (QUICK MATCH's: Anyone, listed)
        {Why::kForm, true, -1},    {Why::kForm, false, -1},       // (the player's own form: its own row)
        {Why::kNone, true, 1},     {Why::kNone, false, 1},        // (no reason given: Friends only)
    };
    int n = 0;
    for (bool rematch_left_set : {false, true})   // (not an input any more: the same answer either way)
        for (const Row& r : rows) {
            (void)rematch_left_set;
            CHECK(who_for(r.why, true, r.fo_now) == r.want);
            ++n;
        }
    CHECK(n == 20);
    CHECK(who_for(Why::kRematch, false, false) == 1);   // (not known: Friends only)
}

// TAKEDOWNS for a game made for each reason: QUICK MATCH and an invite's game the game's own rule, a rematch its last
// game's, the form the player's row (sent as CREATE / SAVE takes it)
TEST(takedowns_by_the_games_reason) {
    using namespace b3native::online_room;
    CHECK(takedowns_for(Why::kQuickMatch) == 0);
    CHECK(takedowns_for(Why::kInvite) == 0);
    CHECK(takedowns_for(Why::kNone) == 0);
    CHECK(takedowns_for(Why::kRematch) == -1);
    CHECK(takedowns_for(Why::kForm) == -1);
}

// onlscreens W5-W8: the messages asked while another popup is up -- each kept with its own buttons and action, in order
TEST(message_queue_keeps_each_message) {
    enum Act { kNone, kLeave, kSeries, kRemove };
    using Q = b3native::online_ui_msgs::MsgQueue<Act, int>;
    Q q;
    // 'Leave the game?' on screen (Yes / No); the cars change behind it, then REMOVE FRIEND asks: nothing overwritten (W7)
    q.push({"The cars for this game have changed", "CHANGE CAR", kSeries, 0, false});
    q.push({"Remove Ben from your friends?", "REMOVE FRIEND", kRemove, 7, true});
    CHECK(q.size() == 2);
    const Q::Item a = q.pop();
    CHECK(a.action == kSeries && !a.ask && a.title == "CHANGE CAR");   // (its own OK, not the question's Yes / No: W6)
    const Q::Item b = q.pop();
    CHECK(b.action == kRemove && b.ask && b.who == 7);
    CHECK(q.empty());
    // the same message twice: once
    q.push({"Firewall", "", kNone, 0, false});
    q.push({"Firewall", "", kNone, 0, false});
    CHECK(q.size() == 1);
    // the ROOM left: its car message dropped, the rest kept (W5)
    q.push({"The cars for this game have changed", "", kSeries, 0, false});
    CHECK(q.has(kSeries));
    q.drop(kSeries);
    CHECK(!q.has(kSeries) && q.size() == 1 && q.front().text == "Firewall");
    // full: a plain message makes room, never a question
    q.clear();
    q.push({"Leave?", "", kLeave, 0, true});
    for (int i = 0; i < 10; ++i) q.push({"note " + std::to_string(i), "", kNone, 0, false});
    CHECK(q.size() == Q::kMax && q.front().text == "Leave?" && q.front().ask);
}

// a game box's question keeps its own answer in the queue; a
// question dropped unasked -- the ROOM given up, ONLINE or the lobby left -- answers its box No; the message on screen is
// not queued again
TEST(message_queue_answers_and_drops) {
    enum Act { kNone, kGuard, kRoomLeave };
    using Q = b3native::online_ui_msgs::MsgQueue<int, int>;
    Q q;
    int first = -9, second = -9;
    q.push({"Overwrite the save?", "", kGuard, 0, true, [&](int c) { first = c; }});
    q.push({"Overwrite the save?", "", kGuard, 0, true, [&](int c) { second = c; }});   // (another box: kept, not merged)
    CHECK(q.size() == 2);
    Q::Item a = q.pop();
    a.done(1);                         // (the first box answered Yes)
    CHECK(first == 1 && second == -9);
    q.clear();                         // (ONLINE left: the second, never asked, answered No)
    CHECK(second == 0 && q.empty());
    int room = -9;
    q.push({"Leave the game?", "", kRoomLeave, 0, true, [&](int c) { room = c; }});
    q.push({"note", "", kNone, 0, false, nullptr});
    q.drop_if([](const Q::Item& m) { return m.action == kRoomLeave; });   // (the ROOM given up)
    CHECK(room == 0 && q.size() == 1 && q.front().text == "note");
    q.clear();
    q.push_unless_showing({"Firewall", "", kNone, 0, false, nullptr}, true, "Firewall", kNone);   // (the one on screen)
    CHECK(q.empty());
    q.push_unless_showing({"Firewall", "", kNone, 0, false, nullptr}, false, "Firewall", kNone);
    CHECK(q.size() == 1);
}

// a waiting message opens only where a popup of ours may (the one rule, shared with the invites'):
// never over a load, the race's stage, the band, RESULTS or a transit
TEST(popup_place_one_rule) {
    using b3native::online_ui_msgs::PopupPlace;
    using b3native::online_ui_msgs::popup_may_open;
    CHECK(popup_may_open(PopupPlace{}));   // (the hub, the ROOM: yes)
    PopupPlace p;
    p.loading = true; CHECK(!popup_may_open(p)); p = {};
    p.race_stage = true; CHECK(!popup_may_open(p)); p = {};
    p.band = true; CHECK(!popup_may_open(p)); p = {};
    p.results = true; CHECK(!popup_may_open(p)); p = {};
    p.transit = true; CHECK(!popup_may_open(p));
}

// an item is taken out only once its popup is open (it waits, unanswered, else); a friend's invite
// outlives a transit (it lives 10 minutes), the rest is taken out unanswered for the caller to answer after it
TEST(message_queue_waits_and_keeps_invites) {
    enum Act { kNone, kGuard, kInvite };
    using Q = b3native::online_ui_msgs::MsgQueue<int, int>;
    Q q;
    int answered = -9;
    q.push({"Overwrite?", "", kGuard, 0, true, [&](int c) { answered = c; }});
    std::function<void(int)> done;
    CHECK(!q.show_front([](const Q::Item&) { return false; }, &done));   // (no popup now: it stays, no answer)
    CHECK(q.size() == 1 && answered == -9 && !done);
    CHECK(q.show_front([](const Q::Item&) { return true; }, &done));     // (open: taken out, its answer handed over)
    CHECK(q.empty() && done);
    done(1);
    CHECK(answered == 1);
    q.push({"Ben invites you", "", kInvite, 3, true, nullptr});
    q.push({"Overwrite?", "", kGuard, 0, true, [&](int c) { answered = c; }});
    q.push({"a note", "", kNone, 0, false, nullptr});
    auto gone = q.take_if([](const Q::Item& m) { return m.action != kInvite; });   // (a transit begins)
    CHECK(gone.size() == 2 && q.size() == 1 && q.front().action == kInvite);
    CHECK(answered == 1);   // (not answered while the transit's pages act: the caller gives No once it is over)
}

// a kept invite waits for the hub while other messages are shown; one older than its
// 10 minutes goes quietly
TEST(kept_invite_waits_for_the_hub_and_expires) {
    enum Act { kNone, kInvite };
    using Q = b3native::online_ui_msgs::MsgQueue<int, int>;
    Q q;
    q.push({"Ben invites you", "", kInvite, 3, true, nullptr, 100, "1.2.3.4:5"});
    q.push({"a note", "", kNone, 0, false, nullptr});
    std::string shown;
    const auto open = [&](const Q::Item& m) { shown = m.text; return true; };
    bool on_hub = false;
    const auto may = [&](const Q::Item& m) { return m.action != kInvite || on_hub; };
    CHECK(q.show_first(may, open, nullptr) && shown == "a note");   // (in the ROOM: the invite waits, the note is shown)
    CHECK(q.size() == 1 && q.front().key == "1.2.3.4:5");
    const std::uint64_t now = 100 + 10ull * 60 * 60 + 1;               // (later than its 10 minutes)
    q.drop_if([&](const Q::Item& m) { return m.action == kInvite && now - m.at > 10ull * 60 * 60; });
    on_hub = true;
    shown.clear();
    CHECK(!q.show_first(may, open, nullptr) && shown.empty() && q.empty());   // (gone quietly)
}

// two invites waiting, each keeps its own game's endpoint, time and player -- the older one's
// question opens with the older one's address, never the newer's
TEST(two_invites_keep_their_own_game) {
    enum Act { kNone, kInvite };
    using Q = b3native::online_ui_msgs::MsgQueue<int, int>;
    Q q;
    q.push({"Ann invites you", "", kInvite, 1, true, nullptr, 100, "10.0.0.1:3658"});
    q.push({"Ben invites you", "", kInvite, 2, true, nullptr, 250, "10.0.0.2:3658"});
    std::string ep;
    std::uint64_t at = 0;
    int who = 0;
    const auto open = [&](const Q::Item& m) { ep = m.key; at = m.at; who = m.who; return true; };
    CHECK(q.show_front(open, nullptr) && ep == "10.0.0.1:3658" && at == 100 && who == 1);
    CHECK(q.show_front(open, nullptr) && ep == "10.0.0.2:3658" && at == 250 && who == 2);
}

// an invite holds only while young, not her own game, INVITES on and its sender a friend
TEST(invite_holds_by_its_own_item) {
    namespace orr = b3native::online_room;
    orr::InviteNow i;
    i.at = 100; i.life = 36000; i.now = 100 + 36000;
    CHECK(orr::invite_holds(i));                       // (10 minutes to the VBlank: still good)
    i.now += 1; CHECK(!orr::invite_holds(i));          // (older)
    i.now = 200;
    i.same_game = true; CHECK(!orr::invite_holds(i)); i.same_game = false;   // (the game she is in)
    i.invites_on = false; CHECK(!orr::invite_holds(i)); i.invites_on = true;  // (INVITES Off since)
    i.still_friend = false; CHECK(!orr::invite_holds(i));                     // (no longer a friend)
}

// WHO CAN JOIN known only for her own game -- forgotten as she joins another's
TEST(who_can_join_forgotten_at_a_join) {
    b3native::online_room::WhoKnown w;
    w.frame(false);
    w.set();
    CHECK(w.known);
    w.frame(false); CHECK(w.known);                 // (still her own game)
    w.frame(true);  CHECK(!w.known);                // (she joined another's game)
    w.frame(true);  CHECK(!w.known);
    w.frame(false); w.set(); CHECK(w.known);        // (her own again, made)
    namespace orr = b3native::online_room;
    CHECK(orr::who_for(orr::Why::kRematch, w.known, false) == 0);
    w.frame(true);
    CHECK(orr::who_for(orr::Why::kRematch, w.known, false) == 1);   // (not known: Friends only)
}

// a game box's question opens on the page that asked it even where a popup of ours may not
// (RESULTS' own question while its card was up); a plain message or invite only where the place rule allows
TEST(box_question_opens_on_its_own_page) {
    using b3native::online_ui_msgs::item_may_open;
    constexpr std::uint32_t kResults = 0x01E95950u, kHub = 0x01E8E0A0u;
    CHECK(item_may_open(true, kResults, kResults, false));    // (its page: opens)
    CHECK(!item_may_open(true, kResults, kHub, false));       // (another page, no place: waits)
    CHECK(!item_may_open(false, 0, kResults, false));         // (a plain message: the place rule)
    CHECK(!item_may_open(true, 0, 0, false));                 // (no page known: the place rule)
    CHECK(item_may_open(false, 0, kHub, true));
}

// a rematch's params: the game builds the car and paint right but the row's other bits from the new game's empty row
// (0xFFFFFF or 0); they become the player's own last real ones -- the Road Rage team raced, bit 0 set
TEST(rematch_params_flags) {
    namespace orr = b3native::online_room;
    CHECK(orr::rematch_flags(0x00FFFFFFu, 0x00000003u) == 0x00000003u);   // (host, raced RED: RED kept, not every bit)
    CHECK(orr::rematch_flags(0x00FFFFFFu, 0x00000001u) == 0x00000001u);   // (raced BLUE: BLUE, not RED by chance)
    CHECK(orr::rematch_flags(0x00000001u, 0x00000003u) == 0x00000003u);   // (a joiner's 0 row: its RED kept)
    CHECK(orr::rematch_flags(0x05FFFFFFu, 0x00000001u) == 0x05000001u);   // (the paint byte as built)
    CHECK(orr::real_send(0x95EB4000u, 0x5B55839Bu, 1) && orr::real_send(0x95EB4000u, 0x5B55839Bu, 3));
    CHECK(!orr::real_send(0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu) && !orr::real_send(0, 0, 0) && !orr::real_send(0x95EB4000u, 0x5B55839Bu, 0x00FFFFFFu));
}

// the band between rounds sits over the score page's held picture: its prompt line (Quit To Lobby, Next Round -- a page
// not current) covered, so the band's Leave, the key that acts, is the only one shown
TEST(band_over_score_page_covers_its_prompts) {
    BandView v;
    v.players = {{"Ben", "", true, true}, {"Ann", "", false, false}};
    v.can_leave = true;
    CHECK(band_spec(v, "US").find("\ncoverprompts") == std::string::npos);
    v.cover_prompts = true;
    CHECK(band_spec(v, "US").find("\ncoverprompts") != std::string::npos);
}

// onlscreens (SWITCH TEAMS): Road Rage's room shows each player's team -- the game's word in its colour before the car --
// and its Start is refused with a team empty, as the game's own room does (BLUE checked first; 5 against 1 may start)
TEST(road_rage_room_teams) {
    RoomView v;
    v.team_word[0] = "BLUE TEAM"; v.team_word[1] = "RED TEAM";
    RoomPlayer ben; ben.name = "Ben"; ben.car = "Compact Type 1"; ben.host = true; ben.team = 0;
    RoomPlayer ann; ann.name = "Ann"; ann.car = "Coupe Type 1"; ann.team = 1;
    v.players = {ben, ann};
    const std::string sp = room_a_spec(v, RoomState{}, "US");
    CHECK(sp.find("\t#6FB0DA:BLUE TEAM  Compact Type 1\t") != std::string::npos);
    CHECK(sp.find("\t#E5534B:RED TEAM  Coupe Type 1\t") != std::string::npos);
    RoomView plain = v;   // (another mode: no team words, the car alone)
    plain.team_word[0].clear(); plain.team_word[1].clear();
    CHECK(room_a_spec(plain, RoomState{}, "US").find("\tCompact Type 1\t") != std::string::npos);
    v.team_empty = "NEED MORE PLAYERS ON RED TEAM";   // (a team empty: the ROOM says so by itself, in the hint's place)
    CHECK(room_a_spec(v, RoomState{}, "US").find("\nhint\tNEED MORE PLAYERS ON RED TEAM") != std::string::npos);
    namespace orr = b3native::online_room;
    CHECK(orr::road_rage_start_refusal(false, true) == 3118 && orr::road_rage_start_refusal(true, false) == 3119);
    CHECK(orr::road_rage_start_refusal(false, false) == 3118 && orr::road_rage_start_refusal(true, true) == 0);
}

// the test clock's filter drop lines (filter_drop_log.h): every drop 300 or more apart written, however many near ones
// (a slow link's overtaken resends) came first; the near ones the first 40, then every 100th
TEST(filter_drop_log_writes_every_far_drop) {
    namespace fdl = b3native::filter_drop_log;
    CHECK(fdl::written(-5, 1) && fdl::written(-60, 40) && !fdl::written(-60, 41) && !fdl::written(30, 99) && fdl::written(-30, 100));
    CHECK(fdl::written(-31730, 500) && fdl::written(-300, 41) && fdl::written(300, 999) && fdl::written(32000, 12345));
    CHECK(!fdl::written(-299, 41) && fdl::far_apart(-300) && fdl::far_apart(300) && !fdl::far_apart(299) && !fdl::far_apart(-299));
}

// the host's Start against the game's own start conditions (case 17 of CB3OnlineLobbyPage::Update: +0x13A4 NAT data,
// +0x13A5 cars, more than one player): what it says and whom it names
TEST(start_block_names_who_the_start_waits_for) {
    namespace orr = b3native::online_room;
    using SB = orr::StartBlock;
    std::string n;
    const std::vector<orr::StartJoiner> none;
    // all true: the start goes (the players' Ready is the room's own question, not this)
    CHECK(orr::start_block(true, true, 2, {{"Ann", true, true}}, n) == SB::kNone && n.empty());
    // a joiner still choosing a car (both flags false then: the car first)
    CHECK(orr::start_block(false, false, 2, {{"Ann", false, false}}, n) == SB::kChoosingCar && n == "Ann");
    CHECK(orr::start_block(true, false, 2, {{"Ann", false, true}}, n) == SB::kChoosingCar && n == "Ann");
    // the NAT data alone: the first joiner not linked
    CHECK(orr::start_block(false, true, 2, {{"Ann", true, false}}, n) == SB::kConnecting && n == "Ann");
    // several players: the first without a car, before anyone merely not linked
    CHECK(orr::start_block(false, false, 4, {{"Ann", true, false}, {"Max", false, false}, {"Zoe", false, true}}, n) == SB::kChoosingCar && n == "Max");
    CHECK(orr::start_block(false, true, 4, {{"Ann", true, true}, {"Max", true, false}, {"Zoe", true, false}}, n) == SB::kConnecting && n == "Max");
    // a flag false with nobody to name: the cars -- not known
    CHECK(orr::start_block(true, false, 2, {{"Ann", true, true}}, n) == SB::kUnknown && n.empty());
    // the NAT condition false, every joiner linked by what we read (it also asks the link layer itself): the one joiner
    // named; with several, not known
    CHECK(orr::start_block(false, true, 2, {{"Ann", true, true}}, n) == SB::kConnecting && n == "Ann");
    CHECK(orr::start_block(false, true, 3, {{"Ann", true, true}, {"Max", true, true}}, n) == SB::kUnknown && n.empty());
    // ... but not while a car is also missing and nobody lacks one by what we read (a car the room refuses): not known
    CHECK(orr::start_block(false, false, 2, {{"Ann", true, true}}, n) == SB::kUnknown && n.empty());
    // alone: not known (the room's own checks refuse it first)
    CHECK(orr::start_block(true, true, 1, none, n) == SB::kUnknown);
}

// onlscreens W3: Road Rage's records tied to their cars by the name's address, never its text -- two players both
// called "Ben" stay apart; the status column as the game's; its heading as the game decides it
TEST(road_rage_records_and_words) {
    namespace rr = b3native::online_rr;
    const std::map<std::uint32_t, std::uint32_t> ids = {{0x01E64EC0u, 7u}, {0x01E64F10u, 9u}};   // (two network player records)
    const auto id_at = [&](std::uint32_t at) { const auto i = ids.find(at); return i == ids.end() ? 0u : i->second; };
    const std::vector<rr::Car> cars = {{0x0064D3B0u, true, 0}, {0x0065D930u, false, 9}, {0x0065FD90u, false, 7}};
    rr::Record own;  own.used = true;  own.name_at = rr::kOwnName;
    rr::Record ben1; ben1.used = true; ben1.name_at = 0x01E64EC4u;   // ("Ben", player 7)
    rr::Record ben2; ben2.used = true; ben2.name_at = 0x01E64F14u;   // ("Ben" too, player 9)
    CHECK(rr::car_of(own, cars, id_at) == 0x0064D3B0u);
    CHECK(rr::car_of(ben1, cars, id_at) == 0x0065FD90u);
    CHECK(rr::car_of(ben2, cars, id_at) == 0x0065D930u);
    rr::Record unused;
    CHECK(rr::car_of(unused, cars, id_at) == 0);
    rr::Record b; b.used = true; b.team = 0; b.has_time = true;
    CHECK(rr::status_of(b) == rr::Status::kTime);
    b.has_time = false; CHECK(rr::status_of(b) == rr::Status::kSurvived);
    b.eliminated = true; CHECK(rr::status_of(b) == rr::Status::kEliminated);
    b.team = 1; CHECK(rr::status_of(b) == rr::Status::kTakedowns);   // (a RED row: its takedowns, the game's icon for them)
    {   // (the heading: the first word the finished event looks up -- only inside it)
        namespace gw = b3native::game_words;
        gw::end_word().store(0);
        gw::seen(876);
        CHECK(gw::end_word().load() == 0);   // (outside the event: not kept)
        gw::picking().store(1);
        gw::seen(620); gw::seen(879); gw::seen(4005);
        gw::picking().store(0);
        CHECK(gw::end_word().load() == 620);   // (its first: the title, not its two lines)
        gw::end_word().store(0);
    }
    CHECK(rr::trimmed("SQ. BLU ") == "SQ. BLU");
    // the spec: the heading, BLUE's card before RED's, each player under its own team
    ResultsView v;
    v.road_rage = true;
    v.rr_heading = "YOU WON";
    v.rr_team[0] = "BLUE TEAM"; v.rr_team[1] = "RED TEAM"; v.rr_status_head = "STATUS"; v.rr_bonus_head = "BONUS";
    ResultRow r1; r1.name = "Ann"; r1.team = 1; r1.bonus = 520; r1.finished = true; r1.status = "TAKEDOWNS 0"; r1.neutral = true;
    ResultRow r2; r2.name = "Ben"; r2.team = 0; r2.status = "SURVIVED"; r2.bonus = 3535; r2.finished = true; r2.me = true;
    v.rows = {r1, r2};
    const std::string sp = results_a_spec(v, RoomState{}, "US");
    const std::size_t blue = sp.find("\nplayer\t\tBLUE TEAM\t"), red = sp.find("\nplayer\t\tRED TEAM\t");
    CHECK(blue != std::string::npos && red != std::string::npos && blue < red);
    const std::size_t ben = sp.find("\tBen\t"), ann = sp.find("\tAnn\t");
    CHECK(ben > blue && ben < red && ann > red);
    CHECK(sp.find("SURVIVED") != std::string::npos && sp.find("BONUS 3535") != std::string::npos && sp.find("BONUS 520") != std::string::npos);
    CHECK(sp.find("#6FB0DA:\tt") != std::string::npos && sp.find("#E5534B:\tt") != std::string::npos);   // (the teams' lines, in their colours)
    CHECK(sp.find("\tAnn\tBONUS 520\t#B0C4E4:TAKEDOWNS 0\t") != std::string::npos);   // (a RED row: its takedowns, 0 too, neutral)
}

// onlscreens W3: an eliminated car's time is the game's FLT_MAX: shown as no time, never an overflow's digits
TEST(race_time_without_a_time) {
    CHECK(race_time(150.5f) == "2:30.50");
    CHECK(race_time(3.4028235e+38f) == "-:--.--");
    CHECK(race_time(std::numeric_limits<float>::infinity()) == "-:--.--");
    CHECK(race_time(std::numeric_limits<float>::quiet_NaN()) == "-:--.--");
    // (a Race's RESULTS: a car out of time -- finished with the game's FLT_MAX -- shown as a DNF, greyed)
    ResultsView v;
    ResultRow r; r.name = "Ann"; r.finished = true; r.time_s = 3.4028235e+38f;
    v.rows = {r};
    const std::string sp = results_a_spec(v, RoomState{}, "US");
    CHECK(sp.find("#8696BE:" + std::string(tx::online_text(tx::kMenusDnf, "US"))) != std::string::npos);
    CHECK(sp.find("-:--.--") == std::string::npos);
}

// onlscreens W3: who won Road Rage, from the final records -- the game's own rule (func_0038F830): a BLUE car at the goal
// wins it for BLUE; every BLUE car out (eliminated, retired) or gone wins it for RED; else still open. The heading follows
// it once decided (RETIRED stays), the game's own word while open
TEST(road_rage_winner_from_the_records) {
    namespace rr = b3native::online_rr;
    const auto rec = [](int team, bool time, bool out, bool gone = false) {
        rr::Record r; r.used = true; r.team = team; r.has_time = time; r.eliminated = out; r.gone = gone; return r;
    };
    // 1 + 1, both ways
    CHECK(rr::winner({rec(0, true, false), rec(1, false, false)}, 0, 1) == rr::Winner::kBlue);
    CHECK(rr::winner({rec(0, false, true), rec(1, false, false)}, 0, 1) == rr::Winner::kRed);
    // 3 + 3: one BLUE at the goal, two eliminated -- BLUE
    CHECK(rr::winner({rec(0, false, true), rec(0, true, false), rec(0, false, true), rec(1, false, false), rec(1, false, false), rec(1, false, false)}, 0, 3) == rr::Winner::kBlue);
    // all BLUE out -- RED
    CHECK(rr::winner({rec(0, false, true), rec(0, false, true), rec(0, false, true), rec(1, false, false)}, 0, 3) == rr::Winner::kRed);
    // a BLUE who left (with a record) counts as out: the other BLUE eliminated -- RED
    CHECK(rr::winner({rec(0, false, false, true), rec(0, false, true), rec(1, false, false)}, 0, 2) == rr::Winner::kRed);
    // a player still driving has NO record: 2 BLUE, one eliminated, the other driving -- open
    CHECK(rr::winner({rec(0, false, true)}, 1, 2) == rr::Winner::kOpen);
    // ... the second left without a record (not counted as driving) -- RED
    CHECK(rr::winner({rec(0, false, true)}, 0, 2) == rr::Winner::kRed);
    // ... the second then at the goal (its record now in) -- BLUE
    CHECK(rr::winner({rec(0, false, true), rec(0, true, false)}, 0, 2) == rr::Winner::kBlue);
    // 3 + 3 with only RED records missing: decided by BLUE alone
    CHECK(rr::winner({rec(0, true, false), rec(0, false, true), rec(0, false, true)}, 0, 3) == rr::Winner::kBlue);
    CHECK(rr::winner({rec(0, false, true), rec(0, false, true), rec(0, false, true)}, 0, 3) == rr::Winner::kRed);
    // still open: one BLUE out, one with a record but neither at the goal nor out; no BLUE known at all
    CHECK(rr::winner({rec(0, false, true), rec(0, false, false), rec(1, false, false)}, 0, 2) == rr::Winner::kOpen);
    CHECK(rr::winner({}, 0, 0) == rr::Winner::kOpen);
    CHECK(rr::winner({rec(1, false, false)}, 0, 0) == rr::Winner::kOpen);
    // BLUE known for the race: a lone BLUE who quit mid-race without a record -- RED, not open
    CHECK(rr::winner({rec(1, false, false)}, 0, 1) == rr::Winner::kRed);
    CHECK(rr::winner({}, 0, 1) == rr::Winner::kRed);
    CHECK(rr::winner({}, 0, 0) == rr::Winner::kOpen);                          // (no BLUE known at all: open)
    CHECK(rr::winner({rec(0, false, true)}, 1, 2) == rr::Winner::kOpen);       // (the other BLUE still driving)
    // the decided answer kept: open never kept, the first decision stays until cleared (the next race)
    rr::decided_store().store(0);
    rr::keep_decided(rr::Winner::kOpen);
    CHECK(rr::decided() == rr::Winner::kOpen);
    rr::keep_decided(rr::Winner::kRed);
    rr::keep_decided(rr::Winner::kBlue);   // (later reads -- the cars gone at the report -- change nothing)
    rr::keep_decided(rr::Winner::kOpen);
    CHECK(rr::decided() == rr::Winner::kRed);
    rr::decided_store().store(0);
    CHECK(rr::decided() == rr::Winner::kOpen);
    // a late finisher: this copy on its second results page, the second BLUE still driving -- open, nothing kept; its
    // record comes in a later frame (0x003F7550 adds it) at the goal -- BLUE, kept once; then gone at the report -- kept
    rr::keep_decided(rr::winner({rec(0, false, true), rec(1, false, false)}, 1, 2));
    CHECK(rr::decided() == rr::Winner::kOpen);
    rr::keep_decided(rr::winner({rec(0, false, true), rec(1, false, false), rec(0, true, false)}, 0, 2));
    CHECK(rr::decided() == rr::Winner::kBlue);
    rr::keep_decided(rr::winner({rec(0, false, true, true), rec(1, false, false, true), rec(0, true, false, true)}, 0, 2));
    CHECK(rr::decided() == rr::Winner::kBlue);
    rr::decided_store().store(0);
    // the gate every decision goes through: a read counts only while it may and 30 VBlanks after the last counted one;
    // kept only when two counted reads in a row agree
    {
        rr::DecideGate g;
        g.read(rr::Winner::kOpen, 100, true);
        g.read(rr::Winner::kRed, 130, true);    // (one bad read -- a car list torn down half-way)
        g.read(rr::Winner::kOpen, 160, true);
        CHECK(rr::decided() == rr::Winner::kOpen);   // (a bad read between good ones keeps nothing)
        g.read(rr::Winner::kBlue, 190, true);
        g.read(rr::Winner::kBlue, 200, true);   // (sooner than 30 VBlanks: not counted)
        CHECK(rr::decided() == rr::Winner::kOpen);
        g.read(rr::Winner::kBlue, 220, true);   // (two equal reads in a row: kept)
        CHECK(rr::decided() == rr::Winner::kBlue);
        rr::decided_store().store(0);
        g.clear();
        g.read(rr::Winner::kRed, 300, true);
        g.read(rr::Winner::kRed, 330, false);   // (a read after this copy's leave began: ignored)
        g.read(rr::Winner::kRed, 360, false);
        CHECK(rr::decided() == rr::Winner::kOpen);
        rr::decided_store().store(0);
    }
    // (review of the gate) an answer from finished and retired cars alone is kept from one read -- the time-out: the last
    // BLUE retired and the page led out in the same frame; one a "left" took part in needs two; a read with the host gone
    // (the gate closed) keeps nothing, even with every other car "left"
    {
        rr::DecideGate g;
        bool by_gone = true;
        const rr::Winner out = rr::winner({rec(0, false, true), rec(0, false, true), rec(1, false, false)}, 0, 2, &by_gone);
        CHECK(out == rr::Winner::kRed && !by_gone);
        g.read(out, 500, true, by_gone);   // (the lead-out's read: the only one)
        CHECK(rr::decided() == rr::Winner::kRed);
        rr::decided_store().store(0);
        g.clear();
        const rr::Winner left = rr::winner({rec(0, false, true), rec(0, false, false, true), rec(1, false, false)}, 0, 2, &by_gone);
        CHECK(left == rr::Winner::kRed && by_gone);   // (one BLUE counted out only because they left)
        g.read(left, 500, true, by_gone);
        CHECK(rr::decided() == rr::Winner::kOpen);   // (one read: not kept)
        g.read(left, 530, true, by_gone);
        CHECK(rr::decided() == rr::Winner::kRed);    // (two: kept)
        rr::decided_store().store(0);
        g.clear();
        const rr::Winner lost = rr::winner({rec(0, false, true)}, 0, 3, &by_gone);   // (the host gone: every other BLUE "left")
        CHECK(lost == rr::Winner::kRed && by_gone);
        g.read(lost, 600, false, by_gone);
        g.read(lost, 630, false, by_gone);
        CHECK(rr::decided() == rr::Winner::kOpen);   // (the gate closed: nothing kept)
        rr::decided_store().store(0);
    }
    // the host lost (gone, done or not heard) closes the gate only for answers a "left" took part in
    {
        rr::DecideGate g;
        bool by_gone = true;
        // host done, a BLUE finish afterwards: kept from one read
        const rr::Winner fin = rr::winner({rec(0, true, false), rec(1, false, false)}, 0, 1, &by_gone);
        g.read(fin, 700, rr::may_read(true, false, true, by_gone), by_gone);
        CHECK(fin == rr::Winner::kBlue && !by_gone && rr::decided() == rr::Winner::kBlue);
        rr::decided_store().store(0);
        g.clear();
        // host done, the last BLUE "left": nothing kept
        const rr::Winner lft = rr::winner({rec(0, false, true), rec(0, false, false, true), rec(1, false, false)}, 0, 2, &by_gone);
        g.read(lft, 700, rr::may_read(true, false, true, by_gone), by_gone);
        g.read(lft, 730, rr::may_read(true, false, true, by_gone), by_gone);
        CHECK(lft == rr::Winner::kRed && by_gone && rr::decided() == rr::Winner::kOpen);
        g.clear();
        // host gone, every BLUE retired by record: kept
        const rr::Winner ret = rr::winner({rec(0, false, true), rec(0, false, true), rec(1, false, false)}, 0, 2, &by_gone);
        g.read(ret, 800, rr::may_read(true, false, true, by_gone), by_gone);
        CHECK(ret == rr::Winner::kRed && !by_gone && rr::decided() == rr::Winner::kRed);
        rr::decided_store().store(0);
        // leaving or the page not ready close it for every answer
        CHECK(!rr::may_read(false, false, false, false) && !rr::may_read(true, true, false, false) && rr::may_read(true, false, false, true));
    }
    // the heading
    CHECK(rr::heading_word(rr::Winner::kOpen, 0, 900) == 900);                 // (open: the game's word, RESULTS)
    CHECK(rr::heading_word(rr::Winner::kBlue, 0, 900) == rr::kWordWon);        // (decided later: BLUE won)
    CHECK(rr::heading_word(rr::Winner::kBlue, 1, 0) == rr::kWordLost);
    CHECK(rr::heading_word(rr::Winner::kRed, 0, 620) == rr::kWordLost);        // (Timed Out -> YOU LOST once decided)
    CHECK(rr::heading_word(rr::Winner::kRed, 1, 876) == rr::kWordWon);
    CHECK(rr::heading_word(rr::Winner::kRed, 0, rr::kWordRetired) == rr::kWordRetired);   // (RETIRED stays)
}

// onlscreens W3: a player who left stays in Road Rage's table -- under their team when it was known
// (latched while their record was there), else after the teams -- greyed as the Race table's, never dropped
TEST(road_rage_keeps_who_left) {
    ResultsView v;
    v.road_rage = true;
    v.rr_team[0] = "BLUE TEAM"; v.rr_team[1] = "RED TEAM"; v.rr_status_head = "STATUS"; v.rr_bonus_head = "BONUS";
    ResultRow a; a.name = "Ann"; a.team = 0; a.status = "ELIMINATED"; a.out = true; a.bonus = 100; a.finished = true;
    ResultRow c; c.name = "Cid"; c.team = 1; c.left = true; c.bonus = 40;     // (left: their team known)
    ResultRow d; d.name = "Dee"; d.team = -1; d.left = true;                  // (left before a record tied them)
    v.rows = {d, c, a};
    const std::string sp = results_a_spec(v, RoomState{}, "US");
    const std::size_t blue = sp.find("\nplayer\t\tBLUE TEAM\t"), red = sp.find("\nplayer\t\tRED TEAM\t");
    const std::size_t pa = sp.find("\tAnn\t"), pc = sp.find("\tCid\t"), pd = sp.find("\tDee\t");
    CHECK(blue < pa && pa < red && red < pc && pc < pd && pd != std::string::npos);
    const std::string left = "#8696BE:" + std::string(tx::online_text(tx::kMenusLeftRace, "US"));
    CHECK(sp.find("\tCid\tBONUS 40\t" + left) != std::string::npos);
    CHECK(sp.find("\tDee\t\t" + left) != std::string::npos);   // (no team: no bonus either)
    CHECK(sp.find("#8696BE:ELIMINATED") != std::string::npos);   // (out of the race: greyed, not a finisher's green)
    // (a player still driving -- no record yet -- stands under their team from the start, racing, no bonus)
    ResultRow e; e.name = "Eve"; e.team = 0; e.driving = true;
    v.rows = {e, c, a};
    const std::string sp2 = results_a_spec(v, RoomState{}, "US");
    const std::size_t blue2 = sp2.find("\nplayer\t\tBLUE TEAM\t"), red2 = sp2.find("\nplayer\t\tRED TEAM\t"), pe = sp2.find("\tEve\t");
    CHECK(blue2 < pe && pe < red2);
    CHECK(sp2.find("\tEve\t\t#F2B233:" + std::string(tx::online_text(tx::kMenusRacing, "US"))) != std::string::npos);
    CHECK(sp2.find(tx::online_text_f(tx::kMenusBandWaiting, "US", "\x01" "EVE\x02")) != std::string::npos);   // (the waiting card with the teams)
    CHECK(sp.find(tx::online_text_n(tx::kMenusResultsFinished, "US", {"3", "3"})) != std::string::npos);   // (all counted: two left)
}

// a new game starts with its own ROOM chat; a rematch keeps it
TEST(new_game_clears_the_chat) {
    using b3native::online_room::Why;
    using b3native::online_room::new_game_clears_chat;
    for (Why w : {Why::kInvite, Why::kQuickMatch, Why::kForm, Why::kNone}) CHECK(new_game_clears_chat(w));
    CHECK(!new_game_clears_chat(Why::kRematch));
}

TEST_MAIN("the online screens' specs (online_screens.h)")
