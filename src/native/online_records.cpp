// online_records.cpp -- RECORDS as this player's own online history (online_records.h).
#include "online_records.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include "b3port/fileio.h"   // saves160
#include <map>
#include <sstream>

namespace b3native::online {

namespace {
// a name in the file: spaces as "%20", '|' never in a name (clean_name keeps no '%'; '|' is dropped here; '=' may stay:
// a player's token is told by its '|')
std::string enc(const std::string& n) {
    std::string o;
    for (char c : n) o += c == ' ' ? std::string("%20") : c == '|' ? std::string() : std::string(1, c);
    return o.empty() ? "-" : o;
}
std::string dec(const std::string& n) {
    if (n == "-") return "";
    std::string o;
    for (std::size_t i = 0; i < n.size(); ++i) {
        if (n.compare(i, 3, "%20") == 0) { o += ' '; i += 2; }
        else o += n[i];
    }
    return o;
}
}  // namespace

namespace {
// the record from players with their places: shown by place, those not finished last (stable: the game's order kept)
RaceRecord with_places(std::vector<RaceEntry> ps, int mode, std::uint64_t when) {
    RaceRecord r;
    r.when = when;
    r.mode = mode;
    if (ps.size() > 8) ps.resize(8);
    std::stable_sort(ps.begin(), ps.end(), [](const RaceEntry& a, const RaceEntry& b) {
        const unsigned pa = a.p.place ? a.p.place : 0xFFFFu, pb = b.p.place ? b.p.place : 0xFFFFu;
        return pa < pb;
    });
    for (const RaceEntry& e : ps) {
        if (e.me) r.me = static_cast<int>(r.order.size());
        RaceRecord::Player p = e.p;
        if (e.me && p.name.empty()) p.name = "Player";
        if (e.me) p.fp.clear();
        r.order.push_back(p);
    }
    return r;
}
std::vector<RaceEntry> once(const std::vector<RaceEntry>& v) {   // (a player twice: the first kept)
    std::vector<RaceEntry> o;
    for (const RaceEntry& e : v) {
        bool dup = false;
        for (const RaceEntry& q : o) dup = dup || (q.p.name == e.p.name && q.p.fp == e.p.fp);
        if (!dup) o.push_back(e);
    }
    return o;
}
}  // namespace

RaceRecord race_by_order(const std::vector<RaceEntry>& in_order, int mode, std::uint64_t when) {
    std::vector<RaceEntry> ps = once(in_order);
    unsigned next = 1;
    for (RaceEntry& e : ps) e.p.place = e.finished ? next++ : 0;
    return with_places(ps, mode, when);
}

RaceRecord race_by_score(const std::vector<RaceEntry>& players, int mode, std::uint64_t when) {
    std::vector<RaceEntry> ps = once(players);
    for (RaceEntry& e : ps) {   // (a place: one more than the players with a higher score -- 1, 1, 3)
        e.p.place = 0;
        if (!e.finished) continue;
        unsigned higher = 0;
        for (const RaceEntry& o : ps) higher += o.finished && o.score > e.score;
        e.p.place = higher + 1;
    }
    return with_places(ps, mode, when);
}

RaceRecord race_by_team(const std::vector<RaceEntry>& players, TeamResult mine, int mode, std::uint64_t when) {
    std::vector<RaceEntry> ps = once(players);
    int my_team = -1;
    for (const RaceEntry& e : ps) if (e.me) my_team = e.p.team;
    for (RaceEntry& e : ps) {
        const bool mates = e.p.team == my_team;
        e.p.place = mine == TeamResult::kNotDecided ? 0u : mine == TeamResult::kEven ? 1u : (mates == (mine == TeamResult::kWon)) ? 1u : 2u;
    }
    return with_places(ps, mode, when);
}

RaceRecord race_from_results(const RaceEntry& me, unsigned my_place, const std::vector<RaceEntry>& finishers,
                             const std::vector<RaceEntry>& racing, std::uint64_t when) {
    // this player at its place among the finishers list (the game's own place: 0 or past the end, after them), then the
    // players still racing; the places from that order (race_by_order)
    std::vector<RaceEntry> in_order;
    const std::size_t nf = std::min<std::size_t>(finishers.size(), 7);
    const std::size_t mine = me.finished && my_place >= 1 && my_place <= nf + 1 ? my_place - 1 : nf;
    for (std::size_t i = 0, k = 0; i <= nf; ++i) {
        if (i == mine) { RaceEntry m = me; m.me = true; in_order.push_back(m); }
        else in_order.push_back(finishers[k++]);
    }
    for (const RaceEntry& e : racing) { RaceEntry n = e; n.finished = false; in_order.push_back(n); }
    return race_by_order(in_order, 0, when);
}

bool OnlineRecords::add(const RaceRecord& r) {
    if (r.me < 0 || static_cast<std::size_t>(r.me) >= r.order.size() || r.order.size() < 2) return false;
    races_.push_back(r);
    trim();
    return true;
}

void OnlineRecords::trim() {   // (at most kMaxRaces lines, races and kept ones together: the oldest go first)
    while (races_.size() + odd_.size() > kMaxRaces) {
        if (!odd_.empty() && odd_.front().before == 0) { odd_.erase(odd_.begin()); continue; }
        if (races_.empty()) break;
        races_.erase(races_.begin());
        for (Odd& o : odd_) --o.before;
    }
}

bool RaceLatch::note(int type, const std::string& me, int team, const std::vector<P>& others) {
    if (over_) *this = RaceLatch();
    const bool began = !driven;
    const auto team01 = [](int t) { return t < 0 ? -1 : t != 0 ? 1 : 0; };
    driven = true;
    if (type >= 0) kind = type;
    my_name = me;
    my_team = team01(team);
    for (const P& p : others) {
        if (p.name.empty()) continue;
        bool known = false;
        for (P& q : players)
            if (q.name == p.name) { q.team = team01(p.team); known = true; }
        if (!known && players.size() < 8) players.push_back({p.name, team01(p.team)});
    }
    return began;
}

int RaceLatch::team_of(const std::string& name) const {
    if (!name.empty() && name == my_name) return my_team;
    for (const P& p : players) if (p.name == name) return p.team;
    return -1;
}

std::int64_t TeamCrushPage::frame(unsigned state, std::int64_t total_at10) {
    if (state == 10) {
        if (!at10 || total_at10 != total) { at10 = true; total = total_at10; stable = 0; written = false; return -1; }
        if (++stable >= kHeld && !written) { written = true; return total; }
        return -1;
    }
    if (state == 13 || state < 7) return left();   // (Next Round, or a new round's start: the page left)
    return -1;
}

std::int64_t TeamCrushPage::left() {
    const std::int64_t t = at10 && !written ? total : -1;
    at10 = false;
    written = false;
    stable = 0;
    return t;
}

TeamResult road_rage_result(int decided, int my_team) {
    if ((decided != 1 && decided != 2) || (my_team != 0 && my_team != 1)) return TeamResult::kNotDecided;
    return (decided == 1) == (my_team == 0) ? TeamResult::kWon : TeamResult::kLost;
}

RaceRecord RoadRagePending::report(const std::vector<RaceEntry>& all, int decided, std::uint64_t at) {
    players = all;
    when = at;
    int my_team = -1;
    for (const RaceEntry& e : all) if (e.me) my_team = e.p.team;
    const TeamResult res = road_rage_result(decided, my_team);
    waiting = res == TeamResult::kNotDecided && (my_team == 0 || my_team == 1);
    return race_by_team(all, res, 2, at);
}

bool RoadRagePending::decide(int decided, RaceRecord* out) {
    if (!waiting) return false;
    int my_team = -1;
    for (const RaceEntry& e : players) if (e.me) my_team = e.p.team;
    const TeamResult res = road_rage_result(decided, my_team);
    if (res == TeamResult::kNotDecided) return false;
    waiting = false;
    if (out) *out = race_by_team(players, res, 2, when);
    return true;
}

void OnlineRecords::replace_last(const RaceRecord& r) {
    if (r.me < 0 || static_cast<std::size_t>(r.me) >= r.order.size() || r.order.size() < 2) return;
    if (races_.empty()) { add(r); return; }
    races_.back() = r;
}

std::vector<HeadToHead> OnlineRecords::head_to_head(bool (*is_friend)(const std::string& fp)) const {
    std::map<std::string, HeadToHead> by;
    for (const RaceRecord& r : races_) {
        const std::size_t me = static_cast<std::size_t>(r.me);
        for (std::size_t i = 0; i < r.order.size(); ++i) {
            if (i == me) continue;
            const auto& p = r.order[i];
            const std::string key = p.fp.empty() ? "name:" + p.name : p.fp;
            HeadToHead& h = by[key];
            h.name = p.name;
            h.fp = p.fp;
            ++h.races;
            // ahead: a better place (a place beats none); the same place (a tie, teammates, both not finished): neither
            const unsigned pm = r.order[me].place, pt = p.place;
            if (pm && (!pt || pm < pt)) ++h.ahead;
            else if (pt && (!pm || pt < pm)) ++h.behind;
        }
    }
    std::vector<HeadToHead> v;
    for (auto& [k, h] : by) v.push_back(h);
    std::stable_sort(v.begin(), v.end(), [is_friend](const HeadToHead& a, const HeadToHead& b) {
        const bool fa = is_friend && !a.fp.empty() && is_friend(a.fp), fb = is_friend && !b.fp.empty() && is_friend(b.fp);
        if (fa != fb) return fa;
        if (a.races != b.races) return a.races > b.races;
        return a.name < b.name;
    });
    return v;
}

namespace {
std::string race_line(const RaceRecord& r) {
    std::string t = "race " + std::to_string(r.when) + " me=" + std::to_string(r.me) + " mode=" + std::to_string(r.mode);
    for (const auto& p : r.order)
        t += " " + enc(p.name) + "|" + (p.fp.empty() ? "-" : p.fp) + "|" + std::to_string(p.place) + "|" + std::to_string(p.team);
    return t + "\n";
}
}  // namespace

std::string OnlineRecords::text() const {
    std::string t = "# Burnout 3 online records: the online races this player took part in, as this copy saw them\nversion 2\n";
    std::size_t k = 0;
    for (std::size_t i = 0; i <= races_.size(); ++i) {
        for (; k < odd_.size() && odd_[k].before == i; ++k) t += odd_[k].line + "\n";   // (kept lines, word for word, in place)
        if (i < races_.size()) t += race_line(races_[i]);
    }
    return t;
}

namespace {
bool digits(const std::string& s, std::size_t most) { return !s.empty() && s.size() <= most && s.find_first_not_of("0123456789") == std::string::npos; }
bool fp_ok(const std::string& fp) { return fp == "-" || (fp.size() == 16 && fp.find_first_not_of("0123456789abcdef") == std::string::npos); }
std::vector<std::string> fields(const std::string& tok) {
    std::vector<std::string> f;
    std::size_t at = 0;
    for (std::size_t bar; (bar = tok.find('|', at)) != std::string::npos; at = bar + 1) f.push_back(tok.substr(at, bar - at));
    f.push_back(tok.substr(at));
    return f;
}
// a line from before the version (test builds): "race <when> <me> <finished> name|fp ...": the first `finished` places 1, 2, ...
bool old_line(std::istringstream& ls, const std::string& when, RaceRecord& r) {
    std::string me, fin, tok;
    if (!(ls >> me >> fin) || !digits(when, 19) || !digits(me, 2) || !digits(fin, 2)) return false;
    r.when = std::stoull(when);
    r.me = std::stoi(me);
    const std::size_t finished = static_cast<std::size_t>(std::stoi(fin));
    while (ls >> tok) {
        const std::vector<std::string> f = fields(tok);
        if (f.size() != 2 || !fp_ok(f[1])) return false;
        r.order.push_back({dec(f[0]), f[1] == "-" ? std::string() : f[1], 0, -1});
    }
    if (finished > r.order.size()) return false;
    for (std::size_t i = 0; i < finished; ++i) r.order[i].place = static_cast<unsigned>(i + 1);
    return true;
}
// a version-2 line: "race <when>" and its tokens -- key=value (me, mode; others skipped) and players name|fp|place|team
// (fields past these skipped); a damaged player or me: the line skipped
bool v2_line(std::istringstream& ls, const std::string& when, RaceRecord& r) {
    if (!digits(when, 19)) return false;
    r.when = std::stoull(when);
    bool have_me = false;
    for (std::string tok; ls >> tok;) {
        if (tok.find('|') != std::string::npos) {
            const std::vector<std::string> f = fields(tok);
            if (f.size() < 3 || !fp_ok(f[1]) || !digits(f[2], 2)) return false;
            RaceRecord::Player p{dec(f[0]), f[1] == "-" ? std::string() : f[1], static_cast<unsigned>(std::stoi(f[2])), -1};
            if (f.size() >= 4 && digits(f[3], 2)) p.team = std::stoi(f[3]);
            r.order.push_back(p);
        } else if (tok.compare(0, 3, "me=") == 0) {
            if (!digits(tok.substr(3), 2)) return false;
            r.me = std::stoi(tok.substr(3));
            have_me = true;
        } else if (tok.compare(0, 5, "mode=") == 0) {
            const std::string m = tok.substr(5);
            r.mode = digits(m, 2) ? std::stoi(m) : -1;
        }   // (a token not known: skipped)
    }
    return have_me;
}
}  // namespace

std::size_t OnlineRecords::parse(const std::string& text, std::size_t* seen) {
    // a line's form by the line itself (review: a version-2 file whose "version" line is lost or damaged must not read
    // as the old form): a version-2 line has its me=; the old one its plain numbers. A line that does not read is kept
    // as it is (review: nobody loses a record through one odd line); the header, "version" and empty lines are written anew
    races_.clear();
    odd_.clear();
    damaged_ = 0;
    std::istringstream in(text);
    std::string line;
    std::size_t lines = 0;
    while (std::getline(in, line)) {
        bool text_ok = line.size() <= kMaxLine;
        for (char c : line) text_ok = text_ok && !((static_cast<unsigned char>(c) < 32 && c != '\t' && c != '\r') || c == 0x7F);
        if (!text_ok) { ++damaged_; continue; }
        std::istringstream ls(line);
        std::string kind, when;
        if (!(ls >> kind) || kind[0] == '#' || kind == "version") continue;
        if (kind == "race") ++lines;
        const bool v2 = (" " + line).find(" me=") != std::string::npos;
        RaceRecord r;
        const bool took = kind == "race" && ls >> when && (v2 ? v2_line(ls, when, r) : old_line(ls, when, r)) && r.order.size() <= 8 && add(r);
        if (!took) { odd_.push_back({races_.size(), line}); trim(); }   // (not read here, or not taken by add: as it is -- by add's own
                                                                         //  answer: past 500 a race taken leaves the size as it was)
    }
    if (seen) *seen = lines;
    return races_.size();
}

bool OnlineRecords::load(const std::filesystem::path& dir) {
    std::string text;   // saves160 (L4): a file there that could not be read is never written over (save refuses)
    const b3io::ReadText got = b3io::read_text(dir / kFile, text);
    unread_ = got == b3io::ReadText::kFailed;
    if (got != b3io::ReadText::kRead) return false;
    parse(text);
    if (!odd_.empty() || damaged_)
        std::fprintf(stderr, "[online-host] records: %s: %zu race(s) read; %zu line(s) of a form not read here, kept as they are; %zu damaged line(s)%s\n",
                     kFile, races_.size(), odd_.size(), damaged_, damaged_ ? " (the file copied aside before the next save)" : "");
    return true;
}

std::filesystem::path OnlineRecords::aside_name(const std::filesystem::path& dir) {
    // (review: each damage its own copy -- .damaged, then .damaged-2 ... -9; all taken: the oldest of them replaced)
    std::error_code ec;
    std::filesystem::path oldest;
    std::filesystem::file_time_type oldest_t{};
    for (int k = 1; k <= kAsideCopies; ++k) {
        const std::filesystem::path p = dir / (std::string(kFile) + ".damaged" + (k == 1 ? std::string() : "-" + std::to_string(k)));
        if (!std::filesystem::exists(p, ec)) return p;
        const auto t = std::filesystem::last_write_time(p, ec);
        if (oldest.empty() || (!ec && t < oldest_t)) { oldest = p; oldest_t = t; }
    }
    return oldest;
}

bool OnlineRecords::save(const std::filesystem::path& dir) {
    if (unread_) {   // saves160 (L4, review): its file did not read before: read it now, this session's races added to it
        OnlineRecords file;
        if (!file.load(dir) && file.unread_) return false;
        const std::vector<RaceRecord> mine = races_;
        races_ = file.races_;
        odd_ = file.odd_;
        damaged_ = file.damaged_;
        const std::string have = "\n" + file.text();
        for (const RaceRecord& r : mine)   // (a race already in the file, as its line: not added twice)
            if (have.find("\n" + race_line(r)) == std::string::npos) add(r);
        unread_ = false;
    }
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (damaged_ && !aside_done_) {   // (lines that are not text, or too long to keep: the file as it was copied aside once)
        aside_done_ = true;
        const std::filesystem::path aside = aside_name(dir);
        if (std::filesystem::exists(dir / kFile, ec))
            std::filesystem::copy_file(dir / kFile, aside, std::filesystem::copy_options::overwrite_existing, ec);
        std::fprintf(stderr, "[online-host] records: %s had %zu damaged line(s): copied aside as %s%s\n", kFile, damaged_, aside.filename().string().c_str(),
                     ec ? " (failed: not written over)" : "");
        if (ec) { aside_done_ = false; return false; }
    }
    return b3io::replace_file(dir / kFile, text());   // (whole or not at all, flushed to the disk)
}

}  // namespace b3native::online
