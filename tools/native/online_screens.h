// online_screens.h -- the online redesign's screens in style A and the pre-race band (online-menu-redesign §8 stages 4-6):
// what each screen shows, as the host panel's spec text (src/b3replay/pcpage.cpp host_content_of; drawn by
// src/b3settings/menu_screens_a.h). Pure: online_ui.h gathers the data (the room's players, pings, cars, the race, the
// chat) and does the actions; these build the spec and keep the screens' own small state (the focused player, mutes).
//
// The ROOM (stage 4, style A): the players box -- a car picture, the name ("(host)"), the car, the ping or "host", READY
// (a tick, a dash while not) -- THE RACE card with labelled values (Ready: 2 of 3), the CHAT box, the hint line in the
// original ticker's place, the shared key strip: Esc Leave, X Options, V Ready, T Chat, Enter the focused player's card,
// Space / pad Start the Start (right; dimmed with its reason when it can't).
#ifndef B3NATIVE_ONLINE_SCREENS_H
#define B3NATIVE_ONLINE_SCREENS_H

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "online_texts.h"

namespace b3native::online_screens {

namespace tx = b3native::online_texts;

struct RoomPlayer {
    std::string name;   // as the room shows it
    std::string pic;    // "hudtex:<raster>:<palette>" (the car's picture in its paint), "" none yet
    std::string car;    // the car's name ("" while choosing)
    unsigned ping_ms = 0;   // 0: not known
    bool host = false, ready = false, me = false;
    int team = -1;            // (Road Rage: 0 BLUE, 1 RED -- the game's own, each player's lobby flag; -1 no teams)
};
struct RoomInfo { std::string label, value; std::uint32_t colour = 0; };   // (colour 0xRRGGBB, 0 the card's own)
struct RoomChat { std::string name, text, id; };   // (id: its player's identity -- the key -- for MUTE; "" not known)

struct RoomView {
    std::string title;                 // the heading: "BEN'S GAME"
    std::string team_word[2];          // (Road Rage: the game's BLUE TEAM / RED TEAM, shown on each player's row)
    std::string team_empty;            // (Road Rage with a team empty: the game's NEED MORE PLAYERS ON ... TEAM -- the hint, said by itself)
    std::vector<RoomPlayer> players;   // in the room's order (the host first)
    unsigned max_players = 6;
    std::vector<RoomInfo> race;        // THE RACE: mode, track, laps, cars, who can join, code (Ready added here)
    std::vector<RoomChat> chat;        // oldest first
    bool typing = false;               // a chat line being typed in place
    std::string typed;                 // (its text so far)
    bool we_host = false;              // this copy hosts
    bool can_start = false;            // (the host with a player to race, nothing over the room)
    bool ready_known = true;           // the players' ready flags are known (false: every joiner a dash, nothing asked)
    bool song_corner = false;          // EA TRAX's popup up: the key strip and the hint leave its corner
    bool streamer = false;             // (codes in chat hidden: done by the caller, the masked text given)
};

// the screens' own state, kept by online_ui (a member): the focused player, the players muted this session
struct RoomState {
    std::size_t focus = 0;             // index into RoomView::players
    std::set<std::string> muted;       // by the player's identity -- the key, never a name (review: two players, one name) -- for the ONLINE section's session
    std::string focus_name;            // (the focus follows its player when the list changes)
    void fix_focus(const std::vector<RoomPlayer>& ps) {
        if (ps.empty()) { focus = 0; return; }
        for (std::size_t i = 0; i < ps.size(); ++i) if (!focus_name.empty() && ps[i].name == focus_name) { focus = i; return; }
        focus = std::min(focus, ps.size() - 1);
        focus_name = ps[focus].name;
    }
    void move(int d, const std::vector<RoomPlayer>& ps) {
        if (ps.empty()) return;
        fix_focus(ps);
        const int n = static_cast<int>(ps.size());
        focus = static_cast<std::size_t>(std::clamp(static_cast<int>(focus) + d, 0, n - 1));
        focus_name = ps[focus].name;
    }
    bool is_muted(const std::string& id) const { return !id.empty() && muted.count(id) != 0; }
    void toggle_mute(const std::string& id) { if (id.empty()) return; if (!muted.erase(id)) muted.insert(id); }
};

// a text in capitals as the game's faces draw them: ASCII, the Latin-1 letters as UTF-8 (C3 A0..BE but B7 -> C3 80..9E),
// oe and y-diaeresis (C5 93 -> C5 92, C3 BF -> C5 B8) -- "Aleatoire" with its accent as ALEATOIRE's, never a lower-case
// letter left in a capitals line (the text-fit pass: ALeATOIRE in French)
inline std::string upper(std::string s) {
    std::string o;
    o.reserve(s.size() + 2);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const unsigned char d = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;
        if (c == 0xC3 && d >= 0xA0 && d <= 0xBE && d != 0xB7) { o += char(0xC3); o += char(d - 0x20); ++i; }
        else if (c == 0xC3 && d == 0xBF) { o += char(0xC5); o += char(0xB8); ++i; }
        else if (c == 0xC5 && d == 0x93) { o += char(0xC5); o += char(0x92); ++i; }
        else if (c >= 0xC0 && d) { o += char(c); o += char(d); ++i; }   // (another two-byte letter: as it is)
        else o += (c >= 'a' && c <= 'z') ? char(c - 32) : char(c);
    }
    return o;
}
// a game word in upper case ("ROUNDS", "OMG\xC3\x85NGAR") as a card's label: its first letter kept, the rest lower --
// ASCII and Latin-1's two-byte capitals (UTF-8 C3 80..9E but the multiplication sign); anything else as it is (Japanese)
inline std::string sentence_case(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    bool first = true;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const unsigned char d = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;
        if (c == 0xC3 && d >= 0x80 && d <= 0x9E && d != 0x97) { o += char(0xC3); o += char(first ? d : d + 0x20); ++i; first = false; continue; }
        if (c >= 0xC0 && d) { o += char(c); o += char(d); ++i; first = false; continue; }
        o += (!first && c >= 'A' && c <= 'Z') ? char(c + 32) : char(c);
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) first = false;
    }
    return o;
}
inline std::string clean(std::string s) { for (char& c : s) if (c == '\t' || c == '\n' || c == '\r' || c == '\x01' || c == '\x02' || c == '\x03') c = ' '; return s; }   // (\x01 / \x02 / \x03: a card title's list marks -- b3settings/title_lines.h)
inline std::string hex6(std::uint32_t c) { char b[8]; std::snprintf(b, sizeof b, "%06X", c & 0xFFFFFFu); return b; }

// a player's name as shown, the same rule everywhere (the rows, the chat, the band, the hints): bare -- "Ben", not
// "Ben#0427" -- unless another player here shares the bare name; then both keep their tags, to be told apart
struct ShownNames {
    std::vector<std::string> all;   // (every name in view: the players', the chat's senders')
    static std::string bare(const std::string& n) { const std::size_t h = n.find('#'); return h == std::string::npos ? n : n.substr(0, h); }
    std::string operator()(const std::string& n) const {
        const std::string b = bare(n);
        for (const std::string& o : all) if (o != n && bare(o) == b) return n;
        return b;
    }
};
inline RoomView shown_view(RoomView v) {
    ShownNames ns;
    for (const RoomPlayer& p : v.players) ns.all.push_back(p.name);
    for (const RoomChat& c : v.chat) ns.all.push_back(c.name);
    for (RoomPlayer& p : v.players) p.name = ns(p.name);
    for (RoomChat& c : v.chat) c.name = ns(c.name);
    return v;
}
// who is not ready (the joiners only: the host's own Start says it), "" when all are; names joined with ", "
inline std::string not_ready_names(const RoomView& v0) {
    std::string o;
    if (!v0.ready_known) return o;
    const RoomView v = shown_view(v0);
    for (const RoomPlayer& p : v.players)
        if (!p.host && !p.ready) o += (o.empty() ? "" : ", ") + p.name;
    return o;
}

// the Start key's word: "Start", or "~Start: <reason>" (dimmed) when it can't
inline std::string start_word(const RoomView& v, const std::string& lang) {
    if (v.we_host && v.can_start) return tx::online_text(tx::kRoomStart, lang);
    if (v.we_host) return "~" + std::string(tx::online_text(tx::kMenusStartNoPlayers, lang));
    std::string host;
    for (const RoomPlayer& p : v.players) if (p.host) host = p.name;
    return "~" + tx::online_text_f(tx::kMenusStartByHost, lang, host.empty() ? std::string(tx::online_text(tx::kMenusTheHost, lang)) : host);
}

// the hint line (the original ticker's place): the focused player's card, then what the Start waits for
inline std::string room_hint(const RoomView& v, const RoomState& st, const std::string& lang) {
    std::string h;
    if (st.focus < v.players.size() && !v.players[st.focus].me)
        h = tx::online_text_f(v.we_host ? tx::kMenusHintCardHost : tx::kMenusHintCardJoin, lang, v.players[st.focus].name);
    std::string w;
    if (v.players.size() >= 2 && v.ready_known) {
        const std::string nr = not_ready_names(v);
        bool me_ready = true;
        for (const RoomPlayer& p : v.players) if (p.me && !p.host) me_ready = p.ready;
        if (!me_ready) w = tx::online_text(tx::kMenusHintYouReady, lang);
        else if (!nr.empty()) w = tx::online_text_f(nr.find(", ") == std::string::npos ? tx::kMenusHintWaits : tx::kMenusHintWaitsMany, lang, nr);   // (two or more: are)
        else w = tx::online_text(tx::kMenusHintAllReady, lang);
    }
    if (!h.empty() && !w.empty()) return h + "   -   " + w;
    return h.empty() ? w : h;
}

// the ROOM's spec (style A, over the game's framing)
inline std::string room_a_spec(const RoomView& v0, const RoomState& st, const std::string& lang) {
    const RoomView v = shown_view(v0);   // (the names as shown: ShownNames)
    namespace t = tx;
    const auto T = [&](t::T k) { return std::string(t::online_text(k, lang)); };
    std::string s = clean(v.title) + "\tscreenroom";
    s += "\nstyle\tA\nfullframe";
    s += "\ncard\t" + T(t::kScreenPlayers) + "  " + std::to_string(v.players.size()) + " / " + std::to_string(v.max_players);
    s += "\nhead\t" + T(t::kMenusColCar) + "|" + T(t::kColPlayer) + "|" + T(t::kScreenPing) + "|" + T(t::kMenusColReady);
    for (std::size_t i = 0; i < v.players.size(); ++i) {
        const RoomPlayer& p = v.players[i];
        std::string right;
        if (p.host) right = T(t::kMenusPingHost);
        else if (p.ping_ms) right = std::string(p.ping_ms > 250 ? "#E5534B:" : p.ping_ms > 150 ? "#F2B233:" : "#3DDC5A:") + std::to_string(p.ping_ms) + " ms";
        std::string flags;
        if (p.host || p.ready) flags += 'r';   // (own READY shown even before the network flags are known)
        if (i == st.focus) flags += 'f';
        if (p.host) flags += 'h';
        if (p.me) flags += 'm';
        // (Road Rage: the player's team before the car, in its colour and its word -- never by colour alone)
        const std::string team = (p.team == 0 || p.team == 1) && !v.team_word[p.team].empty()
                                     ? std::string(p.team == 0 ? "#6FB0DA:" : "#E5534B:") + clean(v.team_word[p.team]) + "  " : std::string();
        s += "\nplayer\t" + p.pic + "\t" + clean(p.name) + (p.host ? "  " + T(t::kRoomHost) : std::string()) + "\t" +
             team + clean(p.car.empty() ? T(t::kRoomChoosing) : p.car) + "\t" + right + "\t" + flags;
    }
    if (v.players.size() < v.max_players) s += "\nnote\t" + T(t::kRoomWaiting);
    s += "\ncard\t" + T(t::kRoomRace);
    for (const RoomInfo& r : v.race) s += "\ninfo\t" + clean(r.label) + "\t" + clean(r.value) + (r.colour ? "\t" + hex6(r.colour) : std::string());
    if (v.players.size() >= 2 && v.ready_known) {
        std::size_t ready = 0;
        for (const RoomPlayer& p : v.players) ready += p.host || p.ready;
        s += "\ninfo\t" + T(t::kMenusReadyL) + "\t" + t::online_text_n(t::kMenusReadyCount, lang, {std::to_string(ready), std::to_string(v.players.size())});
    }
    s += "\ncard\t" + T(t::kChatTitle);
    const std::size_t from = v.chat.size() > 12 ? v.chat.size() - 12 : 0;
    for (std::size_t k = from; k < v.chat.size(); ++k) {
        if (st.is_muted(v.chat[k].id)) continue;   // (§7.5: a muted player's lines show nothing)
        s += "\nmsg\t" + (v.chat[k].name.empty() ? std::string("-") : clean(v.chat[k].name)) + "\t" + clean(v.chat[k].text);
    }
    s += "\nentry\t" + (v.typing ? clean(v.typed) + "_" : T(t::kMenusChatHintT));
    if (v.typing) {   // (typing: Esc gives up, Enter sends -- nothing else)
        s += "\nkey\ttriangle\tEsc\t" + T(t::kChatCancel);
        s += "\nkey\tcross\tEnter\t" + T(t::kChatSend) + "\tright";
    } else {
        const std::string hint = v.team_empty.empty() ? room_hint(v, st, lang) : v.team_empty;   // (Start would be refused: why, at once)
        if (!hint.empty()) s += "\nhint\t" + clean(hint);
        bool me_ready = true;
        for (const RoomPlayer& p : v.players) if (p.me && !p.host) me_ready = p.ready;
        s += "\nkey\ttriangle\tEsc\t" + T(t::kRoomLeave);
        s += "\nkey\tcircle\tX\t" + T(t::kOptions);
        // (V: a joiner's READY; the host is always ready -- its V copies the code, as before)
        s += "\nkey\tsquare\tV\t" + (v.we_host ? T(t::kRoomCopyCode) : T(me_ready ? t::kMenusKeyNotReady : t::kMenusKeyReady));
        s += "\nkey\tr1\tT\t" + T(t::kRoomChat);
        if (st.focus < v.players.size() && !v.players[st.focus].me) s += "\nkey\tcross\tEnter\t" + T(t::kMenusKeyCard);   // (another player focused)
        s += "\nkey\tstart\tSpace\t" + start_word(v, lang) + "\tright";
    }
    if (v.song_corner) s += "\nkeyfree\t360";
    return s;
}

// m:ss of a count of seconds (rounded up: "0:01" until it is over)
inline std::string mmss(float secs) {
    const int t = secs <= 0 ? 0 : static_cast<int>(secs + 0.999f);
    char b[16];
    std::snprintf(b, sizeof b, "%d:%02d", t / 60, t % 60);
    return b;
}

// ---- stage 5: the pre-race band (style C's LOADING band, A's per-player content) over the game's loading page
struct BandPlayer { std::string name, pic; bool loaded = false, me = false; };
struct BandView {
    std::vector<BandPlayer> players;
    float timeout_left_s = -1;   // the host's wait time-out still to run (-1 not known)
    float start_in_s = -1;       // the start, once set (-1 not yet)
    bool song_corner = false;
    bool can_leave = false;      // (Esc Leave at the band's end: once a clean exit mid-load exists)
    bool cover_prompts = false;  // (over a score page's held picture between rounds: its own prompt line -- Quit To Lobby,
                                 //  Next Round -- covered; that page is not current, the band's Leave is what acts)
};
// "PRERACE\tscreenroom" + style P: the band's line ("WAITING FOR MAX - at the latest in 0:08" / "STARTING - in 0:01")
// as the hint, a player line each (flags: r loaded, m me), Esc Leave at the band's end
inline std::string band_spec(const BandView& v0, const std::string& lang) {
    BandView v = v0;   // (the names as shown: ShownNames)
    {
        ShownNames ns;
        for (const BandPlayer& p : v.players) ns.all.push_back(p.name);
        for (BandPlayer& p : v.players) p.name = ns(p.name);
    }
    namespace t = tx;
    std::string s = std::string(t::online_text(t::kMenusBandTitle, lang)) + "\tscreenroom\nstyle\tP";   // (the title: the heading, when one is set)
    std::string waiting;   // (the others still loading -- never this player's own name on its own screen)
    bool me_loading = false;
    for (const BandPlayer& p : v.players) {
        if (p.loaded) continue;
        if (p.me) { me_loading = true; continue; }
        waiting += (waiting.empty() ? "" : ", ") + p.name;
    }
    waiting = upper(waiting);
    std::string line;
    if (waiting.empty() && me_loading && v.start_in_s < 0) {
        // (only this copy still loading: no waiting line -- the others wait for it, not it for anyone)
    } else if (!waiting.empty() && v.start_in_s < 0) {
        line = t::online_text_f(t::kMenusBandWaiting, lang, waiting);
        if (v.timeout_left_s >= 0) line += "   -   " + t::online_text_f(t::kMenusBandLatest, lang, mmss(v.timeout_left_s));
    } else {
        line = t::online_text(t::kMenusBandStarting, lang);
        if (v.start_in_s >= 0) line += "   -   " + t::online_text_f(t::kMenusBandStartIn, lang, mmss(v.start_in_s));
    }
    if (!line.empty()) s += "\nhint\t" + clean(line);
    if (v.cover_prompts) s += "\ncoverprompts";
    s += "\ncard\t";
    for (const BandPlayer& p : v.players)
        s += "\nplayer\t" + p.pic + "\t" + clean(p.name) + "\t" + t::online_text(p.loaded ? t::kMenusBandLoaded : t::kMenusBandLoading, lang) + "\t\t" +
             (p.loaded ? "r" : "") + (p.me ? "m" : "");
    // (no Leave yet: there is no clean exit while the race loads -- online's phase B adds it; then "key\ttriangle\tEsc\tLeave")
    if (v.can_leave) s += "\nkey\ttriangle\tEsc\t" + std::string(t::online_text(t::kRoomLeave, lang)) + "\tright";
    if (v.song_corner) s += "\nkeyfree\t360";
    return s;
}

// ---- stage 6: RESULTS in A (the race's end, the wait for the others: no DONE column, the time left large)
struct ResultRow {
    std::string name, pic, car;
    int place = 0;               // 1.. (0: not placed yet)
    bool finished = false, dnf = false, host = false, me = false;
    float time_s = 0;            // the finish time (finished)
    int lap = 0;                 // (still racing: the lap, the distance into it)
    float km = 0;                // (< 0: not known yet -- no lap length)
    bool left = false;           // (gone mid-race: never waited for)
    // onlscreens W3 (Road Rage, the game's own table once its page is ready): the team (-1 not known, 0 BLUE, 1 RED), the
    // status column as the game's (a time, SURVIVED / ELIMINATED, or nothing on a RED row) and the bonus
    int team = -1;
    std::string status;          // (already in the game's words, or a time)
    bool out = false;            // (ELIMINATED: greyed as the Race table's DNF, not a finisher's green)
    bool neutral = false;        // (a RED row's TAKEDOWNS n: the table's own neutral text colour)
    bool driving = false;        // (Road Rage: under their team, no record yet -- still driving: "racing", no bonus yet)
    int bonus = 0;
};
struct ResultsView {
    std::vector<ResultRow> rows;   // in place order, the finished first
    // onlscreens W3: Road Rage's own results -- its heading (YOU WON / YOU LOST / the even word), its teams' and columns'
    // names, all the game's own words; on only once its table is ready (every row's team known)
    bool road_rage = false;
    std::string rr_heading, rr_team[2], rr_status_head, rr_bonus_head;
    std::vector<RoomChat> chat;
    bool typing = false;
    std::string typed;
    bool song_corner = false;
    bool chat_typing_ok = false;   // (T shown only where typing works)
    std::string waiting_for_host;   // (a joiner who pressed To the room: the host's name -- only the host's press goes on; "" not)
    std::string countdown;   // (the host who said YES to leaving before all finished: the page's own countdown line; "" none)
    std::string host_left;   // (a joiner whose host has gone or makes no new game: its words; "" not)
    std::vector<std::string> waiting_on_me;   // (the host: the players who pressed To the room and wait for its press; none: empty)
};
inline std::string race_time(float s) {
    if (s < 0) s = 0;
    // (no time: the game's FLT_MAX for a car out of the race -- SetFinishState 2 / 3, func_00155A40 -- or anything past
    //  100 hours, never an int overflow's digits; onlscreens W3)
    if (!(s < 360000.0f)) return "-:--.--";
    const int cs = static_cast<int>(static_cast<double>(s) * 100.0);   // (hundredths cut, not rounded, from the float's exact value: as the game's own pages)
    char b[24];
    std::snprintf(b, sizeof b, "%d:%02d.%02d", cs / 6000, cs / 100 % 60, cs % 100);
    return b;
}
inline std::string results_a_spec(const ResultsView& v0, const RoomState& st, const std::string& lang) {
    ResultsView v = v0;   // (the names as shown: ShownNames)
    {
        ShownNames ns;
        for (const ResultRow& r : v.rows) ns.all.push_back(r.name);
        for (const RoomChat& c : v.chat) ns.all.push_back(c.name);
        for (ResultRow& r : v.rows) r.name = ns(r.name);
        for (RoomChat& c : v.chat) c.name = ns(c.name);
    }
    namespace t = tx;
    const auto T = [&](t::T k) { return std::string(t::online_text(k, lang)); };
    std::string s = T(t::kMenusResultsTitle) + "\tscreenroom";   // (onlscreens W3: Road Rage's heading is set by the caller: menus_heading)
    s += "\nstyle\tA\nfullframe";
    s += "\nwash";   // (over the race's own scene, not the front end's framing: a dark wash under the boxes)
    std::size_t done = 0;
    std::string waiting;
    for (const ResultRow& r : v.rows) {
        done += r.finished || r.dnf || r.left;
        if (!r.finished && !r.dnf && !r.left) waiting += (waiting.empty() ? "" : ", ") + r.name;
    }
    s += "\ncard\t" + t::online_text_n(t::kMenusResultsFinished, lang, {std::to_string(done), std::to_string(v.rows.size())});
    if (v.road_rage) {   // (onlscreens W3: the game's two teams in the one table, BLUE first, each under its own name, as its page)
        s += "\nhead\t" + T(t::kMenusColCar) + "|" + T(t::kColPlayer) + "|" + clean(v.rr_status_head) + "|-";
        const auto row = [&](const ResultRow& r) {
            std::string flags;
            if (r.host) flags += 'h';
            if (r.me) flags += 'm';
            // (gone mid-race: greyed as the Race table's -- its words in its status column; under its team when known)
            const std::string right = r.left ? "#8696BE:" + T(t::kMenusLeftRace) : r.driving ? "#F2B233:" + T(t::kMenusRacing)
                                    : r.status.empty() ? std::string() : (r.out ? "#8696BE:" : r.neutral ? "#B0C4E4:" : "#3DDC5A:") + clean(r.status);
            s += "\nplayer\t" + r.pic + "\t" + clean(r.name) + (r.host ? "  " + T(t::kRoomHost) : std::string()) + "\t" +
                 ((r.team == 0 || r.team == 1) && !r.driving ? clean(v.rr_bonus_head) + " " + std::to_string(r.bonus) : std::string()) + "\t" + right + "\t" + flags;
        };
        for (int team = 0; team < 2; ++team) {
            // (the team's own line: a low heading in its colour -- its name always there, never the colour alone)
            s += "\nplayer\t\t" + clean(v.rr_team[team]) + "\t\t" + (team == 0 ? "#6FB0DA:" : "#E5534B:") + "\tt";
            for (const ResultRow& r : v.rows)
                if (r.team == team) row(r);
        }
        for (const ResultRow& r : v.rows)   // (a player no record ties to a team -- gone before the game listed them: last)
            if (r.team != 0 && r.team != 1) row(r);
    } else
    s += "\nhead\t" + T(t::kMenusColCar) + "|" + T(t::kColPlayer) + "|" + T(t::kMenusColTime) + "|-";
    for (const ResultRow& r : v.rows) {
        if (v.road_rage) break;
        std::string right;
        if (r.finished && r.time_s < 360000.0f) right = "#3DDC5A:" + race_time(r.time_s);
        else if (r.finished) right = "#8696BE:" + T(t::kMenusDnf);   // (out of time: the game's FLT_MAX, no time -- as a DNF; onlscreens W3)
        else if (r.left) right = "#8696BE:" + T(t::kMenusLeftRace);   // (gone mid-race: never waited for)
        else if (r.dnf) right = "#8696BE:" + T(t::kMenusDnf);
        else if (r.lap > 0 && r.km < 0) right = "#F2B233:" + t::online_text_f(t::kMenusLapOnly, lang, std::to_string(r.lap));   // (no lap length yet: no km)
        else if (r.lap > 0) {
            char km[16];
            std::snprintf(km, sizeof km, "%.1f", static_cast<double>(r.km));
            right = "#F2B233:" + t::online_text_n(t::kMenusLapAt, lang, {std::to_string(r.lap), km});
        } else right = "#F2B233:" + T(t::kMenusRacing);
        std::string flags;
        if (r.host) flags += 'h';
        if (r.me) flags += 'm';
        s += "\nplayer\t" + r.pic + "\t" + (r.place > 0 ? std::to_string(r.place) + "  " : std::string()) + clean(r.name) +
             (r.host ? "  " + T(t::kRoomHost) : std::string()) + "\t" + clean(r.car) + "\t" + right + "\t" + flags;
    }
    std::string wl = clean(waiting);   // (players' names: never the spec's tabs or lines)
    wl = upper(wl);
    if (!v.host_left.empty()) {   // (the host gone or making no new game: its words, the results still to read)
        s += "\ncard\t" + clean(v.host_left);
    } else if (!v.countdown.empty()) {   // (the game's own line, its seconds: the others' race ends at its end; Cross cancels it)
        s += "\ncard\t" + clean(v.countdown);
        s += "\ninfo\t" + T(t::kMenusThenL) + "\t" + T(t::kMenusThenRoom);
    } else if (!v.waiting_for_host.empty()) {   // (ready: the host's continue awaited -- the page goes on only by it)
        s += "\ncard\t" + t::online_text_f(t::kMenusBandWaiting, lang, upper(clean(v.waiting_for_host)));
        s += "\ninfo\t" + T(t::kMenusThenL) + "\t" + T(t::kMenusThenRoom);
    } else if (!waiting.empty()) {
        std::string marked;   // (the names marked, each from the next by \x03 -- a name may hold a comma: the card's title wraps between them)
        for (const ResultRow& r : v.rows)
            if (!r.finished && !r.dnf && !r.left) marked += (marked.empty() ? "" : "\x03") + upper(clean(r.name));
        s += "\ncard\t" + t::online_text_f(t::kMenusBandWaiting, lang, "\x01" + marked + "\x02");
        s += "\ninfo\t" + T(t::kMenusFinishedL) + "\t" + t::online_text_n(t::kMenusReadyCount, lang, {std::to_string(done), std::to_string(v.rows.size())});
        // (the game has no time limit on this wait -- CB3OnlineSingleRaceLogic::Update's state 6 waits for every car's finish,
        //  or the player's own CANCEL: no time line -- 'no limit' is noise)
        s += "\ninfo\t" + T(t::kMenusThenL) + "\t" + T(t::kMenusThenRoom);
    } else {
        s += "\ncard\t" + T(t::kMenusAllFinished);
        s += "\ninfo\t" + T(t::kMenusThenL) + "\t" + T(t::kMenusThenRoom);
    }
    if (v.host_left.empty() && !v.waiting_on_me.empty()) {   // (the host: who waits for its To the room -- only its press goes on)
        std::string names;
        for (const std::string& n : v.waiting_on_me) names += (names.empty() ? "" : ", ") + upper(clean(n));
        s += "\ninfo\t" + T(t::kMenusWaitingYouL) + "\t" + names;
    }
    s += "\ncard\t" + T(t::kChatTitle);
    const std::size_t from = v.chat.size() > 12 ? v.chat.size() - 12 : 0;
    for (std::size_t k = from; k < v.chat.size(); ++k) {
        if (st.is_muted(v.chat[k].id)) continue;
        s += "\nmsg\t" + (v.chat[k].name.empty() ? std::string("-") : clean(v.chat[k].name)) + "\t" + clean(v.chat[k].text);
    }
    if (v.typing || v.chat_typing_ok) s += "\nentry\t" + (v.typing ? clean(v.typed) + "_" : T(t::kMenusChatHintT));   // (no 'T: type' line where typing does not work)
    if (v.typing) {
        s += "\nkey\ttriangle\tEsc\t" + T(t::kChatCancel);
        s += "\nkey\tcross\tEnter\t" + T(t::kChatSend) + "\tright";
    } else {
        // (someone still driving: no hint -- the host's press asks the game's own question, which ends their race; a
        //  joiner's waits on RESULTS for the host. Everyone finished: the rematch with the same players)
        if (waiting.empty() && v.waiting_for_host.empty() && v.countdown.empty() && v.host_left.empty()) s += "\nhint\t" + clean(T(t::kMenusResultsHintAll));   // (pressed: its key gone, "Then" says it)
        s += "\nkey\ttriangle\tEsc\t" + T(t::kRoomLeave);
        if (v.chat_typing_ok) s += "\nkey\tr1\tT\t" + T(t::kRoomChat);   // (typing here: once the chat's path takes the results)
        if (!v.countdown.empty()) s += "\nkey\tcross\tEnter\t" + T(t::kChatCancel) + "\tright";   // (the countdown's own button: it stops it)
        else if (v.waiting_for_host.empty()) s += "\nkey\tcross\tEnter\t" + T(t::kMenusToRoomKey) + "\tright";   // (pressed: nothing more to press)
    }
    if (v.song_corner) s += "\nkeyfree\t360";
    return s;
}

// ---- §7: the messages (title, line; ask: a Yes / No question) -- given to online_ui's show_message / ask
struct Message { std::string title, line; bool ask = false; };
enum class LeaveWhy { kKicked, kHostLeft, kConnectionLost };
inline Message leave_message(LeaveWhy why, const std::string& host, const std::string& lang) {
    namespace t = tx;
    const std::string h = host.empty() ? std::string(tx::online_text(tx::kMenusTheHost, lang)) : host;
    switch (why) {
    case LeaveWhy::kKicked:   // (no name: a kicked copy is not told who did it yet -- online_was_kicked)
        return {t::online_text(t::kMenusLeftTitle, lang), host.empty() ? std::string(t::online_text(t::kMenusKickedNoName, lang)) : t::online_text_f(t::kMenusKickedYou, lang, host), false};
    case LeaveWhy::kHostLeft: return {t::online_text(t::kMenusGameClosedTitle, lang), t::online_text_f(t::kMenusHostLeftLine, lang, h), true};
    default: return {t::online_text(t::kMenusConnLostTitle, lang), host.empty() ? std::string(t::online_text(t::kGuardConnLost, lang)) : t::online_text_f(t::kMenusConnLostLine, lang, h), false};   // (no name: a sentence of its own)
    }
}
// a joiner's game lost or gone (the guard's CONNECTION LOST / game gone, box 2868 among them): the most specific reason
// known, first -- a refused join (another version: `version_line`, online_ui's version_text; another mod set: the
// host's `mods`), put out by the host (`kicker`), the host's "no new game" or its goodbye (`host_done`) -- else the box's
// own: the connection lost, or the game gone. The refusal state lives only while its link is open (closed on leaving the game), so a later real loss
// says CONNECTION LOST
struct LostFacts {
    std::string version_line, mods;   // ("" none; mods "none": the host plays without any)
    std::string own_mods;             // (this player's: named when the host has none)
    bool kicked = false, host_done = false;
    std::string kicker, host;
};
inline Message lost_message(const LostFacts& f, bool conn_lost, const std::string& lang) {
    namespace t = tx;
    if (!f.version_line.empty()) return {t::online_text(t::kOnlineTitle, lang), f.version_line, false};
    if (f.mods == "none" && !f.own_mods.empty()) return {t::online_text(t::kOnlineTitle, lang), t::online_text_f(t::kModsHostNone, lang, f.own_mods), false};
    {   // (the same mods on both sides, the set still refused: their gameplay settings differ -- the names in any order)
        const auto names = [](const std::string& l) {
            std::vector<std::string> v;
            for (std::size_t a = 0; a <= l.size();) {
                const std::size_t b = std::min(l.find(", ", a), l.size());
                if (b > a) v.push_back(l.substr(a, b - a));
                a = b + 2;
            }
            std::sort(v.begin(), v.end());
            return v;
        };
        if (!f.mods.empty() && f.mods != "none" && names(f.mods) == names(f.own_mods))
            return {t::online_text(t::kOnlineTitle, lang), t::online_text_f(t::kModsSettingsDiffer, lang, f.mods), false};
    }
    if (!f.mods.empty()) return {t::online_text(t::kOnlineTitle, lang), t::online_text_f(t::kModsDiffer, lang, f.mods), false};
    if (f.kicked) return leave_message(LeaveWhy::kKicked, f.kicker, lang);
    if (f.host_done) return leave_message(LeaveWhy::kHostLeft, f.host, lang);
    return leave_message(conn_lost ? LeaveWhy::kConnectionLost : LeaveWhy::kHostLeft, f.host, lang);
}
// the host left while this player was joining (online's host_left_words: an OK message over the hub -- no question)
inline Message host_left_plain(const std::string& host, const std::string& lang) {
    namespace t = tx;
    return {t::online_text(t::kMenusGameClosedTitle, lang), t::online_text_f(t::kMenusHostLeftPlain, lang, host.empty() ? std::string(tx::online_text(tx::kMenusTheHost, lang)) : host), false};
}
enum class RefuseWhy { kFull, kFriendsOnly, kOtherMods, kNoAnswer, kStarted, kLocalNetwork };
inline Message refuse_message(RefuseWhy why, const std::string& host, const std::string& lang, int players = 0, int max = 0,
                              const std::string& mods = std::string()) {
    namespace t = tx;
    const std::string h = host.empty() ? std::string(tx::online_text(tx::kMenusTheHost, lang)) : host, title = t::online_text(t::kMenusRefusedTitle, lang);
    switch (why) {
    case RefuseWhy::kFull: return {title, t::online_text_n(t::kMenusRefusedFull, lang, {h, std::to_string(players), std::to_string(max)}), false};
    case RefuseWhy::kFriendsOnly: return {title, t::online_text_f(t::kMenusRefusedFriends, lang, h), false};
    case RefuseWhy::kOtherMods: return {title, t::online_text_n(t::kMenusRefusedMods, lang, {h, mods}), true};
    case RefuseWhy::kNoAnswer: return {title, t::online_text_f(t::kMenusRefusedNoAnswer, lang, h), false};
    case RefuseWhy::kStarted: return {title, t::online_text_f(t::kMenusRefusedStarted, lang, h), false};
    default: return {title, t::online_text(t::kMenusMacLocalNet, lang), false};
    }
}

// (2026-12-24) a list screen's rows by identity: each shown entry (a game's host key, a player's key) keeps its own row
// number while it is shown, whatever comes or goes above it -- the panel's focus follows the row number, so the highlight
// stays on the same entry and an Enter names the entry the player saw. A number freed (its entry gone) rests kRest frames
// before another entry may take it (the panel may still show it, an Enter may be on its way), and new entries take
// numbers never used first: a number names the entry it was drawn for, or nothing
struct RowSlots {
    static constexpr std::uint64_t kRest = 180;   // (frames: 3 s)
    std::vector<std::string> keys;         // (slot -> its entry's key; "" free)
    std::vector<std::uint64_t> freed_at;   // (when its entry went; 0: never used)
    std::vector<int> freed;                // (the slots the last assign freed)
    explicit RowSlots(std::size_t n = 24) : keys(n), freed_at(n, 0) {}
    // the slots of these entries, in their order (an entry not shown any more frees its own; a new one takes a never
    // used slot, else one rested kRest; -1 none free)
    std::vector<int> assign(const std::vector<std::string>& shown, std::uint64_t now) {
        freed.clear();
        for (std::size_t i = 0; i < keys.size(); ++i)
            if (!keys[i].empty() && std::find(shown.begin(), shown.end(), keys[i]) == shown.end()) {
                keys[i].clear();
                freed_at[i] = now ? now : 1;
                freed.push_back(static_cast<int>(i));
            }
        std::vector<int> out;
        for (const auto& want : shown) {
            int at = -1;
            for (std::size_t i = 0; i < keys.size() && at < 0; ++i) if (keys[i] == want) at = static_cast<int>(i);
            for (std::size_t i = 0; i < keys.size() && at < 0; ++i) if (keys[i].empty() && freed_at[i] == 0) at = static_cast<int>(i);
            for (std::size_t i = 0; i < keys.size() && at < 0; ++i) if (keys[i].empty() && now >= freed_at[i] + kRest) at = static_cast<int>(i);
            if (at >= 0) keys[static_cast<std::size_t>(at)] = want;
            out.push_back(at);
        }
        return out;
    }
    bool was_freed(int slot) const { return std::find(freed.begin(), freed.end(), slot) != freed.end(); }
    std::string key(int slot) const { return slot >= 0 && static_cast<std::size_t>(slot) < keys.size() ? keys[static_cast<std::size_t>(slot)] : std::string(); }
    void clear() { for (auto& k : keys) k.clear(); std::fill(freed_at.begin(), freed_at.end(), 0); freed.clear(); }
};

}  // namespace b3native::online_screens

#endif
