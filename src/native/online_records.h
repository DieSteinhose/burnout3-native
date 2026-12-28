// online_records.h -- RECORDS as this player's own online history (2026-12-12): only the online races this
// copy took part in, as it saw them, kept beside the player key (online_records.txt): each player's place as the game
// decided it. Per opponent: the races together and who placed ahead (head to head). Opponents go by their key's
// fingerprint when the link knew it, else by name. No game memory here (tests/test_online_records.cpp).
//
// The file (version 2): a line "version 2", then a line a race: "race <when> me=<i> mode=<m> <name>|<fp>|<place>|<team> ...".
// A token of a kind not known is skipped (a later version may add some; so may a player's fields past these). Lines
// from before the version (test builds: "race <when> <me> <finished> <name>|<fp> ...") read as their order gave them.
#ifndef B3NATIVE_ONLINE_RECORDS_H
#define B3NATIVE_ONLINE_RECORDS_H
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace b3native::online {

struct RaceRecord {
    std::uint64_t when = 0;                 // Unix seconds
    // place: 1, 2, ... as the game decided it, the same place for a tie (1, 1, 3); 0 not finished (still driving at the
    // report, out of time or retired). team: the game's team (Road Rage, Team Crush), -1 none
    struct Player { std::string name, fp; unsigned place = 0; int team = -1; };   // fp: 16 hex digits, or "" (not known)
    std::vector<Player> order;              // for the display: by place, those not finished last
    int me = -1;                            // this player's index in `order`
    int mode = -1;                          // the race logic's type: 0 Race, 2 Road Rage, 3 Party Crash, 4 Double Impact, 5 Team Crush; -1 not known
};

struct HeadToHead {
    std::string name, fp;
    unsigned races = 0, ahead = 0, behind = 0;   // ahead: a better place than theirs (a place beats none); the same place: neither
};

// onlrecords (W29): one player of a race as this copy saw it at the end, for the places below. `finished`: really
// finished (the game's finish state 1 in a race; a player out of time or retired is not); `score` the crash modes' score
// as STANDINGS shows it
struct RaceEntry { RaceRecord::Player p; bool finished = false; std::int64_t score = 0; bool me = false; };
// A race (mode 0) in finishing order: place 1, 2, ... to those who finished, 0 the rest
RaceRecord race_by_order(const std::vector<RaceEntry>& in_order, int mode, std::uint64_t when);
// A crash mode (Party Crash, Double Impact): by score, highest first; an equal score the same place (1, 1, 3); 0 for a
// player not `finished` (no score of the game's)
RaceRecord race_by_score(const std::vector<RaceEntry>& players, int mode, std::uint64_t when);
// A team mode (Road Rage, Team Crush): this player's team's result as the game decided it -- every player of the winning
// team place 1, the others 2; even: 1 for all; not decided (the game's decision not seen): 0 for all (played together)
enum class TeamResult { kWon, kLost, kEven, kNotDecided };
RaceRecord race_by_team(const std::vector<RaceEntry>& players, TeamResult mine, int mode, std::uint64_t when);
// W28 (race): the finishers list (in its order, `finished` false for one out of time or retired) with this player put at
// its place, then the players still racing at the report (not finished)
RaceRecord race_from_results(const RaceEntry& me, unsigned my_place, const std::vector<RaceEntry>& finishers,
                             const std::vector<RaceEntry>& racing, std::uint64_t when);

// The race as it was driven, for its report (by then the stage has moved on and the cars are gone): the race logic's
// type, this player's name and team, the others seen and their teams. launch(): the ROOM, a race to come -- what the
// last one latched let go, whichever way it ended. note(): a driven VBlank (after over(): a new race without the ROOM,
// as a new one). take_report(): true once a race -- a second report for it is not recorded (one with nothing latched:
// as a race, once)
struct RaceLatch {
    struct P { std::string name; int team = -1; };
    int kind = -1;
    std::string my_name;
    int my_team = -1;
    std::vector<P> players;   // (one who left stays known: the report decides who is counted)
    bool driven = false, over_ = false, reported = false;
    void launch() { if (driven || reported) *this = RaceLatch(); }
    void over() { over_ = true; }
    // (true: a new race began here -- the first driven VBlank after the launch or after over(); the teams taken 0 / 1,
    // as online_ui reads the car's +0x1160: anything but 0 is RED)
    bool note(int type, const std::string& me, int team, const std::vector<P>& others);
    bool take_report() { if (reported) return false; reported = true; return true; }
    int team_of(const std::string& name) const;
};

// Team Crush's score page as RECORDS reads it: frame() once a VBlank with the logic's state and, at state 10, its
// total; it gives the total to write once it has held `kHeld` VBlanks there, or as the page is left (13, a new round's
// start: state < 7) if not written yet; left() the same as the rounds are left (the stage gone). A page never reached
// (no 10): nothing. -1: nothing to write
struct TeamCrushPage {
    static constexpr int kHeld = 30;
    bool at10 = false, written = false;
    std::int64_t total = -1;
    int stable = 0;
    std::int64_t frame(unsigned state, std::int64_t total_at10);
    std::int64_t left();
};

// Road Rage's outcome as the game decides it (online_rr_results.h decided(): 0 not decided, 1 BLUE, 2 RED; BLUE is
// team 0, the car's +0x1160) -- known only once this copy is on its second results page, after its report as a rule.
// report(): the line at the report, with the outcome if known, else every place 0 (played, not decided) and waiting;
// decide(): once a VBlank while it waits, and at the next launch (the last answer, before the next race clears it) --
// the line to write in place, once, when it is decided; end(): waiting over (decided or not: a line never decided
// stays without an outcome)
TeamResult road_rage_result(int decided, int my_team);
struct RoadRagePending {
    bool waiting = false;
    std::vector<RaceEntry> players;
    std::uint64_t when = 0;
    RaceRecord report(const std::vector<RaceEntry>& all, int decided, std::uint64_t at);
    bool decide(int decided, RaceRecord* out);
    void end() { waiting = false; }
};

class OnlineRecords {
public:
    static constexpr std::size_t kMaxRaces = 500;
    static constexpr const char* kFile = "online_records.txt";
    bool add(const RaceRecord& r);   // (false: not taken -- fewer than 2 players, or this player not in it)
    void replace_last(const RaceRecord& r);   // (Team Crush: its game's line at each round's end; none yet: add)
    const std::vector<RaceRecord>& races() const { return races_; }
    // per opponent, most races first (friends first when `is_friend` says so)
    std::vector<HeadToHead> head_to_head(bool (*is_friend)(const std::string& fp) = nullptr) const;
    std::string text() const;
    std::size_t parse(const std::string& text, std::size_t* seen = nullptr);
    // parse: the races read; `seen` (if given) the race lines there, read or not. A line that does not read here (a later
    // version's form, a damaged line) is kept word for word in its place and written back -- never shown or counted,
    // counted in the kMaxRaces (the oldest lines go first, of either kind). A line past kMaxLine bytes or not text
    // (control bytes) is not kept: the file is copied aside once (kFile + ".damaged", or the next free of -2 ... -9; all
    // taken: the oldest replaced) before the next save.
    // load: false when there is no file or it could not be read (unread: never written over); save: after a load that
    // could not read, the file read again first and this list's entries added to it; still not read: false, nothing
    // written -- never a partial list over the one there (saves160 L4)
    bool load(const std::filesystem::path& dir);
    bool save(const std::filesystem::path& dir);   // (review: a file that did not read is read again first, and merged)
    bool unread() const { return unread_; }        // (the file there could not be read: never written over)
    std::size_t kept_lines() const { return odd_.size(); }   // (lines of a form not read here, kept as they are)
    std::size_t damaged_lines() const { return damaged_; }
    static constexpr std::size_t kMaxLine = 4096;
    static constexpr int kAsideCopies = 9;   // (a damaged file's copies aside: .damaged, .damaged-2 ... -9)
    static std::filesystem::path aside_name(const std::filesystem::path& dir);
private:
    struct Odd { std::size_t before; std::string line; };   // (a kept line: in front of races_[before])
    void trim();
    std::vector<RaceRecord> races_;
    std::vector<Odd> odd_;
    std::size_t damaged_ = 0;
    bool aside_done_ = false;
    bool unread_ = false;
};

}  // namespace b3native::online

#endif
