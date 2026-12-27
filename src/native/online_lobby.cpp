// The embedded lobby host (online phase 1): see online_lobby.h and docs/online-native.md section 2.
#include "online_lobby.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace b3native::online {

std::string fcc_text(std::uint32_t v) {
    std::string s;
    bool ok = true;
    for (int i = 3; i >= 0; --i) {
        const unsigned c = (v >> (8 * i)) & 0xFF;
        if (c < 0x20 || c > 0x7E) ok = false;
        s += static_cast<char>(c);
    }
    if (ok) return s;
    char b[16];
    std::snprintf(b, sizeof b, "0x%08X", v);
    return b;
}

std::string encode_frame(const Frame& f) {
    std::string s(12, '\0');
    const std::uint32_t total = static_cast<std::uint32_t>(f.body.size()) + 12;
    for (int i = 0; i < 4; ++i) {
        s[i] = static_cast<char>(f.kind >> (24 - 8 * i));
        s[4 + i] = static_cast<char>(static_cast<std::uint32_t>(f.code) >> (24 - 8 * i));
        s[8 + i] = static_cast<char>(total >> (24 - 8 * i));
    }
    return s + f.body;
}

std::vector<Frame> decode_frames(const std::string& b, std::string* rest) {
    std::vector<Frame> v;
    std::size_t p = 0;
    auto rd = [&](std::size_t o) {
        return static_cast<std::uint32_t>(static_cast<unsigned char>(b[o])) << 24 | static_cast<std::uint32_t>(static_cast<unsigned char>(b[o + 1])) << 16 |
               static_cast<std::uint32_t>(static_cast<unsigned char>(b[o + 2])) << 8 | static_cast<std::uint32_t>(static_cast<unsigned char>(b[o + 3]));
    };
    while (b.size() - p >= 12) {
        const std::uint32_t total = rd(p + 8);
        if (total < 12 || b.size() - p < total) break;
        Frame f;
        f.kind = rd(p);
        f.code = static_cast<std::int32_t>(rd(p + 4));
        f.body = b.substr(p + 12, total - 12);
        while (!f.body.empty() && f.body.back() == '\0') f.body.pop_back();   // a request's text ends with its NUL
        v.push_back(std::move(f));
        p += total;
    }
    if (rest) *rest = b.substr(p);
    return v;
}

// ---- TagField text

namespace {
int hexv(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}
std::string decode_value(const std::string& s) {
    std::string r;
    std::size_t i = 0;
    if (!s.empty() && s[0] == '"') i = 1;
    for (; i < s.size(); ++i) {
        if (s[i] == '"') break;
        if (s[i] == '%' && i + 2 < s.size() + 0 && hexv(s[i + 1]) >= 0 && hexv(s[i + 2]) >= 0) {
            r += static_cast<char>(hexv(s[i + 1]) << 4 | hexv(s[i + 2]));
            i += 2;
        } else {
            r += s[i];
        }
    }
    return r;
}
}  // namespace

int clamp_size(int v, int lo) { lo = std::max(lo, 1); return std::max(lo, std::min(v, kMaxPlayers)); }

namespace {
// ---- frames into a game copy, rebuilt (hardening: for a joiner every frame comes from another player's copy, and the
// retail lobby client trusted its server). The body is read as the retail TagFieldFind reads it (a field is NAME=value or
// NAME:value after a control byte or the start; the text ends at a NUL) and written again from the fields below only:
// each of a known name and type, its value parsed and bounded, once, one to a line. Whatever else the body held is not
// passed on, so what the client finds in it is what was checked here.
enum class Ft : unsigned char { Num, Str, Addr, Flags, Bin, Names };
struct Rule {
    const char* name;
    Ft type;
    std::size_t max;   // Str: decoded bytes; Bin: bytes; Names: names (each kPersonaRowBytes - 1 at most)
    int copies;        // 0: the name itself; n: the name with an index 0..n-1 after it (a play record's players)
};
constexpr Rule kRules[] = {
    // the cipher, the redirector, the login, the persona
    {"TIC", Ft::Str, 32, 0}, {"ADDR", Ft::Addr, 0, 0}, {"PORT", Ft::Num, 0, 0}, {"SESS", Ft::Num, 0, 0}, {"MASK", Ft::Str, 32, 0},
    {"NAME", Ft::Str, kMaxName, 0}, {"MAIL", Ft::Str, 64, 0}, {"SPAM", Ft::Str, 8, 0}, {"PERSONAS", Ft::Names, kPersonaRows, 0},
    {"PERS", Ft::Str, kMaxName, 0}, {"LKEY", Ft::Str, 32, 0}, {"SKEY", Ft::Bin, 64, 0},
    // users, rooms and the room count (+who, +usr, +rom, +pop)
    {"I", Ft::Num, 0, 0}, {"N", Ft::Str, kMaxName, 0}, {"S", Ft::Num, 0, 0}, {"A", Ft::Addr, 0, 0}, {"RI", Ft::Num, 0, 0},
    {"RM", Ft::Str, kMaxName, 0}, {"RT", Ft::Num, 0, 0}, {"G", Ft::Num, 0, 0}, {"H", Ft::Str, kMaxName, 0}, {"D", Ft::Str, 64, 0},
    {"T", Ft::Str, kMaxField, 0}, {"L", Ft::Num, 0, 0}, {"Z", Ft::Str, 64, 0},
    // games (+gam, +agm, +mgm, +ses and the g... replies)
    {"IDENT", Ft::Num, 0, 0}, {"SELF", Ft::Str, kMaxName, 0}, {"HOST", Ft::Str, kMaxName, 0}, {"PARAMS", Ft::Str, kMaxField, 0},
    {"ROOM", Ft::Num, 0, 0}, {"CUSTFLAGS", Ft::Num, 0, 0}, {"SYSFLAGS", Ft::Num, 0, 0}, {"MINSIZE", Ft::Num, 0, 0},
    {"MAXSIZE", Ft::Num, 0, 0}, {"NUMPART", Ft::Num, 0, 0}, {"SEED", Ft::Num, 0, 0}, {"WHEN", Ft::Num, 0, 0}, {"COUNT", Ft::Num, 0, 0},
    {"OPID", Ft::Num, 0, kMaxPlayers}, {"OPPO", Ft::Str, kMaxName, kMaxPlayers}, {"ADDR", Ft::Addr, 0, kMaxPlayers},
    {"LADDR", Ft::Addr, 0, kMaxPlayers}, {"MADDR", Ft::Addr, 0, kMaxPlayers}, {"OPPART", Ft::Num, 0, kMaxPlayers},
    {"OPPARAM", Ft::Str, kMaxField, kMaxPlayers}, {"OPFLAG", Ft::Num, 0, kMaxPlayers},
    // messages (+msg)
    {"F", Ft::Flags, 0, 0},
    // the config, the stats page, the keepalive, the buddy server
    {"BUDDY_SERVER", Ft::Addr, 0, 0}, {"BUDDY_PORT", Ft::Num, 0, 0}, {"NEWS_URL", Ft::Str, kMaxField, 0}, {"TOSAC_URL", Ft::Str, kMaxField, 0},
    {"MORE", Ft::Num, 0, 0}, {"SLOTS", Ft::Num, 0, 0}, {"STATS", Ft::Num, 0, 0}, {"REF", Ft::Num, 0, 0},
    {"TITL", Ft::Str, 32, 0}, {"ID", Ft::Num, 0, 0}, {"SIZE", Ft::Num, 0, 0},
};
// the pushes (frames nobody asked for) the lobby sends; any other '+' kind is dropped (a reply's kind is its request's)
constexpr std::uint32_t kPushKinds[] = {fcc("+who"), fcc("+usr"), fcc("+rom"), fcc("+pop"), fcc("+gam"), fcc("+agm"), fcc("+mgm"), fcc("+ses"), fcc("+msg")};

const Rule* rule_for(const std::string& name) {
    for (const Rule& r : kRules)
        if (!r.copies && name == r.name) return &r;
    for (const Rule& r : kRules) {
        const std::size_t n = std::strlen(r.name);
        if (!r.copies || name.size() <= n || name.size() > n + 2 || name.compare(0, n, r.name) != 0) continue;
        if (name[n] == '0' && name.size() > n + 1) continue;   // (no leading zero)
        int idx = 0;
        bool digits = true;
        for (std::size_t i = n; i < name.size(); ++i) {
            if (name[i] < '0' || name[i] > '9') { digits = false; break; }
            idx = idx * 10 + (name[i] - '0');
        }
        if (digits && idx < r.copies) return &r;
    }
    return nullptr;
}
// TagFieldGetNumber's number ('+' or '-', then digits), saturated to an int
long long tag_number(const std::string& v) {
    std::size_t i = 0;
    long long sign = 1, x = 0;
    if (i < v.size() && (v[i] == '+' || v[i] == '-')) { sign = v[i] == '-' ? -1 : 1; ++i; }
    for (; i < v.size() && v[i] >= '0' && v[i] <= '9'; ++i) x = std::min<long long>(x * 10 + (v[i] - '0'), 0x80000000LL);
    return std::max<long long>(std::min<long long>(sign * x, 0x7FFFFFFFLL), -0x80000000LL);
}
bool dotted(const std::string& v, std::uint32_t* a) {   // "a.b.c.d", each 0..255, nothing else
    std::uint32_t r = 0;
    int parts = 0;
    std::size_t i = 0;
    while (parts < 4) {
        std::size_t d = i;
        unsigned x = 0;
        while (d < v.size() && d - i < 3 && v[d] >= '0' && v[d] <= '9') x = x * 10 + static_cast<unsigned>(v[d++] - '0');
        if (d == i || x > 255) return false;
        r = r << 8 | x;
        ++parts;
        i = d;
        if (parts < 4) { if (i >= v.size() || v[i] != '.') return false; ++i; }
    }
    if (i != v.size()) return false;
    *a = r;
    return true;
}
std::string printable(const std::string& v, std::size_t max) {   // control bytes taken out, then cut
    std::string r;
    for (char c : v) if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) r += c;
    if (r.size() > max) r.resize(max);
    return r;
}
// A body's fields as the retail TagFieldFind finds them, in order: (name upper-cased, raw value after one space)
std::vector<std::pair<std::string, std::string>> tag_fields(const std::string& body) {
    std::vector<std::pair<std::string, std::string>> v;
    const std::string text = body.substr(0, body.find('\0'));   // (the client's C text ends at a NUL)
    std::size_t p = 0;
    while (p < text.size()) {
        std::size_t e = p;
        while (e < text.size() && static_cast<unsigned char>(text[e]) >= 0x20) ++e;   // (any control byte divides fields)
        const std::string line = text.substr(p, e - p);
        p = e + 1;
        const std::size_t eq = line.find_first_of("=:");
        if (eq == std::string::npos || eq == 0 || eq > 32) continue;
        std::string name = line.substr(0, eq);
        bool ok = true;
        for (char& c : name) {
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
            ok &= (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        }
        if (!ok) continue;
        std::string val = line.substr(eq + 1);
        if (!val.empty() && val[0] == ' ') val.erase(0, 1);
        v.emplace_back(std::move(name), std::move(val));
    }
    return v;
}
}  // namespace

bool persona_row(int count, const std::string& name, std::string* row) {
    if (count < 0 || count >= kPersonaRows) return false;
    *row = name.substr(0, std::min(name.find('\0'), kPersonaRowBytes - 1));
    return true;
}

bool rebuild_incoming(Frame& f, std::vector<std::string>* dropped) {
    if (f.body.size() > kMaxIncomingBody) return false;
    const std::uint32_t k = f.kind;
    if ((k >> 24) == '+' && std::find(std::begin(kPushKinds), std::end(kPushKinds), k) == std::end(kPushKinds)) return false;
    // the replies the lobby sends with no fields (the rankings' views: the client sizes a table by their N, statbook.cpp)
    if (k == fcc("sviw") || k == fcc("cate") || k == fcc("snap")) {
        if (dropped && !f.body.empty()) dropped->push_back("(all: a " + fcc_text(k) + " reply)");
        f.body.clear();
        return true;
    }
    Record out;
    std::vector<std::string> seen;
    for (const auto& kv : tag_fields(f.body)) {
        const std::string& name = kv.first;
        if (std::find(seen.begin(), seen.end(), name) != seen.end()) { if (dropped) dropped->push_back(name + " (again)"); continue; }   // (TagFieldFind finds the first)
        seen.push_back(name);
        const Rule* r = rule_for(name);
        if (!r) { if (dropped) dropped->push_back(name); continue; }
        const std::string& raw = kv.second;
        switch (r->type) {
        case Ft::Num: {
            long long x = tag_number(raw);
            // players and parts, in every kind: what a play record (and the race's arrays) hold
            if (name == "COUNT") x = std::max(0LL, std::min<long long>(x, kMaxPlayers));
            if (name == "NUMPART") x = std::max(0LL, std::min<long long>(x, kMaxRecordParts));
            if (name == "MINSIZE" || name == "MAXSIZE") x = clamp_size(static_cast<int>(x), 1);
            // (the ids -- games, users, rooms, the rows' player ids -- are never negative from the lobby;
            //  a negative one is a host's record that should never be: INT_MIN hashed to a bucket before the client's
            //  table, and emptying the table never ended)
            if (name == "IDENT" || name == "I" || name == "RI" || name == "ROOM" || name == "G" || name.rfind("OPID", 0) == 0)
                x = std::max(0LL, x);
            out.num(name.c_str(), static_cast<int>(x));
            break;
        }
        case Ft::Str:
            // (a game's PARAMS: in the form the client's two readers walk it, GetGameParams and ForAllGamesFound -- nine
            // strtok steps; canonical_params)
            out.str(name.c_str(), name == "PARAMS" ? canonical_params(printable(decode_value(raw), r->max)) : printable(decode_value(raw), r->max));
            break;
        case Ft::Addr: {
            std::uint32_t a = 0;
            if (dotted(raw, &a)) out.addr(name.c_str(), a);
            else if (dropped) dropped->push_back(name + " (not an address)");
            break;
        }
        case Ft::Flags: {
            Fields one;
            one.v.emplace_back(name, raw);
            out.flags(name.c_str(), one.flags(name) & 0x7FFFFFFFu);
            break;
        }
        case Ft::Bin: {
            if (raw.empty() || raw[0] != '$') break;
            std::string bytes;
            for (std::size_t i = 1; i + 1 < raw.size() && bytes.size() < r->max; i += 2) {
                const int hi = hexv(raw[i]), lo = hexv(raw[i + 1]);
                if (hi < 0 || lo < 0) break;
                bytes += static_cast<char>(hi << 4 | lo);
            }
            out.bin(name.c_str(), bytes);
            break;
        }
        case Ft::Names: {   // ForAllPersonas' table: kPersonaRows rows of 15 bytes and a NUL
            const std::string all = printable(decode_value(raw), kMaxField);
            std::string list;
            std::size_t n = 0;
            for (std::size_t p = 0; p < all.size() && n < r->max;) {
                std::size_t c = all.find(',', p);
                if (c == std::string::npos) c = all.size();
                const std::string one = all.substr(p, std::min(c - p, kPersonaRowBytes - 1));
                if (!one.empty()) { list += (list.empty() ? "" : ",") + one; ++n; }
                p = c + 1;
            }
            out.str(name.c_str(), list);
            break;
        }
        }
    }
    f.body = out.text();
    return true;
}

std::string canonical_params(const std::string& t) {
    // GetGameParams (0x337B10) and ForAllGamesFound (0x339480) copy PARAMS and take nine numbers from it, each step past
    // one strtok item: fewer than nine items, or empty ones, walk past the text's end. The numbers between commas (empty
    // items skipped, each as atoi reads it), at least kParamsWalked of them (0 for the missing), at most kMaxParams, all
    // within the client's 0x84 bytes -- "n1,...,n9," as the game itself writes it
    std::vector<long long> nums;
    for (std::size_t p = 0; p < t.size() && nums.size() < kMaxParams;) {
        std::size_t c = t.find(',', p);
        if (c == std::string::npos) c = t.size();
        if (c > p) {
            long long v = std::strtoll(t.substr(p, c - p).c_str(), nullptr, 10);
            v = std::max<long long>(std::min<long long>(v, 0x7FFFFFFFLL), -0x80000000LL);
            nums.push_back(v);
        }
        p = c + 1;
    }
    while (nums.size() < kParamsWalked) nums.push_back(0);
    std::string out;
    for (std::size_t i = 0; i < nums.size(); ++i) {
        const std::string item = std::to_string(nums[i]) + ",";
        if (i >= kParamsWalked && out.size() + item.size() > kMaxParamsText) break;
        out += item;
    }
    return out;
}

namespace {
std::vector<long long> params_numbers(const std::string& t) {   // (as canonical_params reads them)
    std::vector<long long> nums;
    for (std::size_t p = 0; p < t.size() && nums.size() < kMaxParams;) {
        std::size_t c = t.find(',', p);
        if (c == std::string::npos) c = t.size();
        if (c > p) nums.push_back(std::strtoll(t.substr(p, c - p).c_str(), nullptr, 10));
        p = c + 1;
    }
    return nums;
}
}  // namespace
std::string params_with_port_word(const std::string& params, std::uint32_t word) {
    if (!word && params_numbers(params).size() <= kParamsWalked) return params;   // (none: the text as the game wrote it)
    const std::string c = canonical_params(params);
    std::string out;
    std::size_t items = 0;
    for (std::size_t p = 0; p < c.size() && items < kParamsWalked; ++items) {   // (the game's own nine, as written)
        const std::size_t e = c.find(',', p);
        out += c.substr(p, e - p + 1);
        p = e + 1;
    }
    if (word) out += std::to_string(static_cast<std::int32_t>(word)) + ",";
    return out;
}
std::uint32_t params_port_word(const std::string& params) {
    const std::vector<long long> n = params_numbers(params);
    return n.size() > kParamsWalked ? static_cast<std::uint32_t>(n[kParamsWalked]) : 0u;
}

namespace {
std::vector<std::uint64_t> g_params_tracks, g_params_stages;   // (the game's track and crash stage ids: set_params_tables)
}
void set_params_tables(const std::vector<std::uint64_t>& tracks, const std::vector<std::uint64_t>& stages) {
    g_params_tracks = tracks;
    g_params_stages = stages;
}

std::string safe_params(const std::string& canonical, bool* unsafe) {
    std::vector<long long> n;
    for (std::size_t p = 0; p < canonical.size();) {
        std::size_t c = canonical.find(',', p);
        if (c == std::string::npos) c = canonical.size();
        if (c > p) n.push_back(std::strtoll(canonical.substr(p, c - p).c_str(), nullptr, 10));
        p = c + 1;
    }
    while (n.size() < kParamsWalked) n.push_back(0);
    bool bad = false;
    const auto pair = [](long long lo, long long hi) { return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(hi)) << 32) | static_cast<std::uint32_t>(lo); };
    const auto split = [&n](std::size_t lo, std::size_t hi, std::uint64_t id) {
        n[lo] = static_cast<std::int32_t>(static_cast<std::uint32_t>(id));
        n[hi] = static_cast<std::int32_t>(static_cast<std::uint32_t>(id >> 32));
    };
    if (n[2] < 0 || n[2] > 4) { n[2] = 0; bad = true; }   // (the mode: the 5-entry table)
    for (const std::size_t i : {std::size_t{3}, std::size_t{4}})   // (byte 1 of the flag words: the 2-entry table)
        if (((n[i] >> 8) & 0xFF) > 1) { n[i] = static_cast<std::int32_t>(static_cast<std::uint32_t>(n[i]) & ~0xFF00u); bad = true; }
    if (!g_params_tracks.empty() && std::find(g_params_tracks.begin(), g_params_tracks.end(), pair(n[0], n[5])) == g_params_tracks.end()) {
        split(0, 5, g_params_tracks.front());
        bad = true;
    }
    if (n[2] >= 2 && !g_params_stages.empty() && std::find(g_params_stages.begin(), g_params_stages.end(), pair(n[6], n[7])) == g_params_stages.end()) {
        split(6, 7, g_params_stages.front());
        bad = true;
    }
    if (unsafe) *unsafe = bad;
    if (!bad) return canonical;
    std::string out;
    for (const long long v : n) out += std::to_string(v) + ",";
    return out;
}

std::string canonical_game_data(const std::string& t) {
    // ChatCallback (0x33C390) reads the list with strtok: a run of commas is one divider, so a count larger than the
    // numbers walks its reader past the text's end. The list as that reader takes it -- the numbers between commas, the
    // empty items skipped, each read as atoi does and kept as a byte -- written again as "n,b1,...,bn," with n no more
    // than the numbers it holds, the row's kMaxArbitraryBytes, and what fits the reader's 256 characters.
    std::vector<long> nums;
    for (std::size_t p = 0; p < t.size();) {
        std::size_t c = t.find(',', p);
        if (c == std::string::npos) c = t.size();
        if (c > p) {
            const std::string item = t.substr(p, c - p);
            errno = 0;
            long v = std::strtol(item.c_str(), nullptr, 10);
            if (errno == ERANGE) v = v < 0 ? -1 : 0x7FFFFFFF;
            nums.push_back(v);
        }
        p = c + 1;
    }
    const long have = nums.empty() ? 0 : static_cast<long>(nums.size()) - 1;
    long keep = nums.empty() ? 0 : std::max(0L, std::min({nums[0], have, static_cast<long>(kMaxArbitraryBytes)}));
    std::string out;
    for (;; --keep) {
        out = std::to_string(keep) + ",";
        for (long i = 1; i <= keep; ++i) out += std::to_string(nums[static_cast<std::size_t>(i)] & 255) + ",";
        if (out.size() <= kMaxGameDataText || keep == 0) return out;
    }
}

namespace {
long small_count(const std::string& v) { return std::max(0L, std::min(std::strtol(v.c_str(), nullptr, 10), 999L)); }
}  // namespace

std::string game_name_key(const std::string& name) {
    std::string k;
    for (char ch : name) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (c == 0 || k.size() >= 15) break;
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + 0x20);
        if (c >= 0x80) c = 0x80;
        k += static_cast<char>(c);
    }
    return k;
}

namespace {
// a game record's rows (OPIDn / OPPOn, n < COUNT): a row that repeats another's player id, or this copy's own row's (the
// game takes its own row by its name: SELF here), or another row's name as the game compares them, is cleared -- OPID 0,
// a row the game's walk (GtLobbyDirtySock 0x338EA0) skips. Otherwise the game would register a second player with this
// copy's own id, or take the host's row for its own and never register the host (GetPlayerByID: none, read through)
bool clear_clashing_rows(Frame& f, std::vector<std::string>* dropped) {
    const Fields in = Fields::parse(f.body);
    if (!in.has("OPID0") && !in.has("OPPO0")) return false;
    const std::string self = game_name_key(in.str("SELF"));
    std::vector<int> ids;
    std::vector<std::string> keys;
    int self_row = -1;
    for (int n = 0; n < kMaxPlayers; ++n) {
        const std::string i = "OPID" + std::to_string(n), p = "OPPO" + std::to_string(n);
        ids.push_back(in.has(i.c_str()) ? static_cast<int>(in.num(i.c_str())) : 0);
        keys.push_back(game_name_key(in.str(p.c_str())));
        if (self_row < 0 && !self.empty() && ids.back() != 0 && keys.back() == self) self_row = n;
    }
    std::vector<bool> clear(kMaxPlayers, false);
    for (int n = 0; n < kMaxPlayers; ++n) {
        if (ids[static_cast<std::size_t>(n)] == 0 || n == self_row) continue;
        bool bad = self_row >= 0 && (ids[static_cast<std::size_t>(n)] == ids[static_cast<std::size_t>(self_row)] || keys[static_cast<std::size_t>(n)] == self);
        for (int o = 0; o < n && !bad; ++o)
            if (!clear[static_cast<std::size_t>(o)] && ids[static_cast<std::size_t>(o)] != 0 &&
                (ids[static_cast<std::size_t>(o)] == ids[static_cast<std::size_t>(n)] || keys[static_cast<std::size_t>(o)] == keys[static_cast<std::size_t>(n)]))
                bad = true;
        clear[static_cast<std::size_t>(n)] = bad;
    }
    bool any = false;
    Record out;
    for (const auto& kv : in.v) {
        if (kv.first.rfind("OPID", 0) == 0 && kv.first.size() == 5 && kv.first[4] >= '0' && kv.first[4] < '0' + kMaxPlayers &&
            clear[static_cast<std::size_t>(kv.first[4] - '0')]) {
            out.num(kv.first.c_str(), 0);
            any = true;
            if (dropped) dropped->push_back(kv.first + " (its player id or name repeats another row's: cleared)");
            continue;
        }
        out.str(kv.first.c_str(), kv.second);
    }
    if (!any) return false;
    Frame tmp{f.kind, f.code, out.text(), f.to};
    if (rebuild_incoming(tmp)) f.body = tmp.body;
    return true;
}
}  // namespace

std::string canonical_player_params(const std::string& t) {
    // LoadFromString (0x33C8D0) always takes three steps over the row's 36-byte copy (strtok on ',' over a copy, atoi each,
    // then on past what it read): the car's id, another number, and flags with the paint in the top byte; the paint becomes
    // the frame of the car's icon in the room's table (func_0033F620: paint % the icon's frames, the paint itself when an
    // icon has none). A text with fewer numbers sends its later steps past the text's end -- into the record's zeros
    // (LobbyApiExtractPlayRecord clears the whole record before it reads), or, when the text fills the row, into the next
    // row's fields. Rebuilt as the game writes it: exactly three numbers and a comma after each ("a,b,c,"), a missing or
    // empty one 0, each read as a 32-bit number (a longer one clamped), the paint no more than kMaxCarPaint, nothing after.
    // Empty stays empty (the reader gives -1 for each); the game's own text comes out as it was
    if (t.empty()) return t;
    std::vector<std::string> items;
    for (std::size_t p = 0; items.size() < 3;) {
        std::size_t c = t.find(',', p);
        if (c == std::string::npos) c = t.size();
        items.push_back(p < t.size() ? t.substr(p, c - p) : std::string());
        if (c >= t.size()) { while (items.size() < 3) items.emplace_back(); break; }
        p = c + 1;
    }
    std::int32_t v[3];
    for (int i = 0; i < 3; ++i) {
        errno = 0;
        long long x = std::strtoll(items[static_cast<std::size_t>(i)].c_str(), nullptr, 10);
        if (errno == ERANGE) x = x < 0 ? INT32_MIN : INT32_MAX;
        v[i] = static_cast<std::int32_t>(std::max<long long>(INT32_MIN, std::min<long long>(INT32_MAX, x)));
    }
    std::uint32_t flags = static_cast<std::uint32_t>(v[2]);
    if ((flags >> 24) > kMaxCarPaint) flags = (flags & 0x00FFFFFFu) | (kMaxCarPaint << 24);
    return std::to_string(v[0]) + "," + std::to_string(v[1]) + "," + std::to_string(static_cast<std::int32_t>(flags)) + ",";
}

bool guard_incoming(Frame& f, std::vector<std::string>* dropped, bool* broken) {
    if (!rebuild_incoming(f, dropped)) return false;
    if (clear_clashing_rows(f, dropped) && broken) *broken = true;
    {   // (a game's PARAMS values the joiner's game uses as indexes and ids, made safe: safe_params)
        const Fields in = Fields::parse(f.body);
        if (in.has("PARAMS")) {
            bool unsafe = false;
            const std::string safe = safe_params(in.str("PARAMS"), &unsafe);
            if (unsafe) {
                Record out;   // (as the OPPARAM block below: every field written again, the record rebuilt)
                for (const auto& kv : in.v) out.str(kv.first.c_str(), kv.first == "PARAMS" ? safe : kv.second);
                Frame tmp{f.kind, f.code, out.text(), f.to};
                if (rebuild_incoming(tmp)) f.body = tmp.body;
                if (dropped) dropped->push_back("PARAMS (values the game cannot take: made safe)");
                if (broken) *broken = true;
            }
        }
    }
    {   // a player's car and paint (OPPARAMn): the game's three numbers, the paint bounded
        const Fields in = Fields::parse(f.body);
        bool any = false;
        Record out;
        for (const auto& kv : in.v) {
            if (kv.first.rfind("OPPARAM", 0) == 0) {
                const std::string b = canonical_player_params(kv.second);
                any = any || b != kv.second;
                out.str(kv.first.c_str(), b);
                continue;
            }
            out.str(kv.first.c_str(), kv.second);
        }
        if (any) {
            Frame tmp{f.kind, f.code, out.text(), f.to};
            if (rebuild_incoming(tmp)) f.body = tmp.body;
            if (dropped) dropped->push_back("OPPARAM (a player's car text rebuilt as the game's three numbers)");
        }
    }
    // a room's and a user's T, and the room counts' Z, are counts the client prints with "%d" into 4-byte places
    // (lobbyapi_update.cpp +rom / +usr, _LobbyApiPopul): 0..999 (+msg's T is text: not here)
    if (f.kind == fcc("+rom") || f.kind == fcc("+usr") || f.kind == fcc("+pop")) {
        const Fields in = Fields::parse(f.body);
        Record out;
        for (const auto& kv : in.v) {
            if (kv.first == "T" && f.kind != fcc("+pop")) { out.num("T", static_cast<int>(small_count(kv.second))); continue; }
            if (kv.first == "Z" && f.kind == fcc("+pop")) {   // "room:count," pairs
                std::string z;
                std::size_t p = 0;
                for (int pairs = 0; p < kv.second.size() && pairs < 16; ++pairs) {
                    std::size_t c = kv.second.find(',', p);
                    if (c == std::string::npos) c = kv.second.size();
                    const std::string item = kv.second.substr(p, c - p);
                    const std::size_t colon = item.find(':');
                    if (colon != std::string::npos)
                        z += std::to_string(small_count(item.substr(0, colon))) + ":" + std::to_string(small_count(item.substr(colon + 1))) + ",";
                    p = c + 1;
                }
                out.str("Z", z);
                continue;
            }
            out.str(kv.first.c_str(), kv.second);
        }
        // (only when something changed: the fields as the rebuild wrote them otherwise)
        Frame tmp{f.kind, f.code, out.text(), f.to};
        if (rebuild_incoming(tmp) && tmp.body != f.body) {
            const Fields was = Fields::parse(f.body), now = Fields::parse(tmp.body);
            if (was.str("T") != now.str("T") || was.str("Z") != now.str("Z")) f.body = tmp.body;
        }
    }
    if (f.kind == fcc("+msg")) {   // the game's data: ChatCallback copies T's count of bytes into a 64-byte row unchecked
        const Fields in = Fields::parse(f.body);
        if (in.flags("F") & kMsgArbitrary)   // (always in the reader's own form: with N, T and F, what ChatCallback reads)
            f.body = Record().str("N", in.str("N")).str("T", canonical_game_data(in.str("T"))).flags("F", in.flags("F")).text();
    }
    return true;
}

Fields Fields::parse(const std::string& body) {
    Fields f;
    std::size_t p = 0;
    while (p < body.size()) {
        std::size_t e = body.find('\n', p);
        if (e == std::string::npos) e = body.size();
        const std::string line = body.substr(p, e - p);
        p = e + 1;
        const std::size_t eq = line.find_first_of("=:");
        if (eq == std::string::npos || eq == 0) continue;
        std::string name = line.substr(0, eq);
        for (char& c : name) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
        std::string val = line.substr(eq + 1);
        if (!val.empty() && val[0] == ' ') val.erase(0, 1);
        std::string dv = decode_value(val);
        if (dv.size() > kMaxField) dv.resize(kMaxField);   // no field the game sends is longer (hardening: a copy's frames are untrusted)
        f.v.emplace_back(std::move(name), std::move(dv));
    }
    return f;
}
bool Fields::has(const std::string& n) const {
    for (auto& kv : v) if (kv.first == n) return true;
    return false;
}
std::string Fields::str(const std::string& n, const std::string& def) const {
    for (auto& kv : v) if (kv.first == n) return kv.second;
    return def;
}
namespace {
constexpr char kFlagLetters[] = "@ABCDEFGHIJKLMNOPQRSTUVWXYZ0123";   // flag_encode (0x4D03C0): bit k -> letter k
}  // namespace
std::uint32_t Fields::flags(const std::string& n) const {
    const std::string t = str(n);
    std::uint32_t bits = 0;
    for (const char c : t) {
        const char* q = c ? std::strchr(kFlagLetters, c) : nullptr;
        if (!q) break;   // (TagFieldGetFlags stops at the first other byte)
        bits |= 1u << (q - kFlagLetters);
    }
    return bits;
}
Record& Record::flags(const char* name, std::uint32_t bits) {
    std::string t;
    for (int k = 0; k < 31; ++k) if (bits >> k & 1) t += kFlagLetters[k];
    return raw(name, t);
}
int Fields::num(const std::string& n, int def) const {
    for (auto& kv : v)
        if (kv.first == n) return kv.second.empty() ? def : std::atoi(kv.second.c_str());
    return def;
}

Record& Record::raw(const char* name, const std::string& text) {
    s_ += name;
    s_ += '=';
    s_ += text;
    s_ += '\n';
    return *this;
}
Record& Record::str(const char* name, const std::string& v) {
    std::string t;
    const bool quote = v.find(' ') != std::string::npos;
    if (quote) t += '"';
    for (unsigned char c : v) {
        if (c < 0x20 || c == 0x7F || c == '=' || c == '"' || c == ':' || c == '%' || c == '^') {
            char b[4];
            std::snprintf(b, sizeof b, "%%%02X", c);
            t += b;
        } else {
            t += static_cast<char>(c);
        }
    }
    if (quote) t += '"';
    return raw(name, t);
}
Record& Record::num(const char* name, int v) { return raw(name, std::to_string(v)); }
Record& Record::addr(const char* name, std::uint32_t a) {
    return raw(name, std::to_string(a >> 24) + "." + std::to_string((a >> 16) & 255) + "." + std::to_string((a >> 8) & 255) + "." + std::to_string(a & 255));
}
Record& Record::token(const char* name, const char* four) { return raw(name, std::string(four, strnlen(four, 4))); }
Record& Record::bin(const char* name, const std::string& bytes) {
    std::string t = "$";
    char b[3];
    for (unsigned char c : bytes) {
        std::snprintf(b, sizeof b, "%02X", c);
        t += b;
    }
    return raw(name, t);
}

// ---- the lobby

std::string Lobby::who_record(const Member& m, int game_id) const {
    return Record().num("I", m.id).str("N", m.name).num("S", 0).addr("A", m.addr).num("RI", 1).str("RM", "Lobby").num("RT", 1).num("G", game_id).text();
}
std::string Lobby::game_record(const Game& g, const std::string& self, bool with_self) const {
    Record r;
    r.num("IDENT", g.id).str("NAME", g.name);
    if (with_self) r.str("SELF", self);
    r.str("HOST", g.host).str("PARAMS", g.params).num("ROOM", g.room).num("CUSTFLAGS", g.custflags).num("SYSFLAGS", g.sysflags)
        .num("MINSIZE", g.minsize).num("MAXSIZE", g.maxsize).num("NUMPART", 0).num("SEED", g.seed).num("WHEN", static_cast<int>(g.when))
        .num("COUNT", static_cast<int>(g.members.size()));
    for (std::size_t i = 0; i < g.members.size(); ++i) {
        const Member& m = g.members[i];
        const std::string n = std::to_string(i);
        r.num(("OPID" + n).c_str(), m.id).str(("OPPO" + n).c_str(), m.name).addr(("ADDR" + n).c_str(), m.addr).addr(("LADDR" + n).c_str(), m.addr)
            .addr(("MADDR" + n).c_str(), m.addr).num(("OPPART" + n).c_str(), 0).str(("OPPARAM" + n).c_str(), m.param).num(("OPFLAG" + n).c_str(), m.flag);
    }
    return r.text();
}
Lobby::Game* Lobby::game_of(std::uint32_t session) {
    // (find S: the newest game holding the session -- a rematch's host is in the old game until its last player leaves
    //  it, and his glea / gsta / gset are the new one's)
    for (auto it = games_.rbegin(); it != games_.rend(); ++it)
        for (const Member& m : it->second.members)
            if (m.session == session) return &it->second;
    return nullptr;
}
Lobby::Game* Lobby::game_by(const Fields& in) {
    if (in.has("IDENT")) { auto it = games_.find(in.num("IDENT")); if (it != games_.end()) return &it->second; }
    const std::string n = in.str("NAME");
    for (auto& kv : games_) if (kv.second.name == n) return &kv.second;
    return nullptr;
}
// the play record to every member (each with its own SELF), the game to the room (+gam: no SELF)
void Lobby::leave_other_games(std::vector<Frame>& v, std::uint32_t session, int except) {
    // (find S: a player making a game is out of the games it holds alone -- a rematch's host never sent the last one's
    //  glea, and the joiner's gjoi gives up her seat there. A game another player is still in -- on its results, or
    //  still driving -- is left as it is for him: it goes once its last player leaves, or at the next game made)
    const std::string who = sessions_.count(session) ? sessions_[session].who : std::string();
    const bool local = !(sessions_.count(session) && sessions_[session].remote);
    // (this copy's own player: a seat under its name whose session has closed -- a game closes its lobby sessions as
    //  its race launches, and the rematch's gcre comes on a new one)
    const std::string me = sessions_.count(session) && !sessions_[session].persona.empty() ? sessions_[session].persona : persona_;   // (as receive() names it)
    std::vector<int> ids;
    int newest_launched = 0;
    for (const auto& kv : games_) {
        ids.push_back(kv.first);
        if ((kv.second.sysflags & kSysLaunched) && kv.first != except) newest_launched = std::max(newest_launched, kv.first);
    }
    for (const int id : ids) {
        if (id == except) continue;
        auto it = games_.find(id);
        const Game& g = it->second;
        // (a launched game older than the newest launched one: a newer race has started since, so nobody is still on
        //  its results -- a player who walked out after it never took his seat out: the launch had closed his session)
        if ((g.sysflags & kSysLaunched) && id < newest_launched) {
            log_.push_back("game " + std::to_string(id) + ": a newer race launched since: dropped");
            games_.erase(it);
            to_room(v, 1, fcc("+agm"), Record().num("IDENT", id).text());
            to_room(v, 1, fcc("+gam"), Record().num("IDENT", id).text());
            continue;
        }
        bool mine = false, others = false;
        for (const Member& m : g.members) {
            const bool own_closed = local && !me.empty() && m.name == me && m.who.empty() && !sessions_.count(m.session);
            if (m.session == session || (!who.empty() && m.who == who) || own_closed) mine = true;
            else others = true;
        }
        if (!mine || others) continue;
        log_.push_back("game " + std::to_string(id) + " left by its last player making a new one: dropped");
        games_.erase(it);
        to_room(v, 1, fcc("+agm"), Record().num("IDENT", id).text());
        to_room(v, 1, fcc("+gam"), Record().num("IDENT", id).text());
    }
}

// a launched game a session has no seat in (by the session, or its verified player's key): not listed to it, not joined
bool Lobby::launched_not_yours(const Game& g, std::uint32_t session) const {
    if (!(g.sysflags & kSysLaunched)) return false;
    const auto it = sessions_.find(session);
    const std::string who = it != sessions_.end() ? it->second.who : std::string();
    for (const Member& m : g.members)
        if (m.session == session || (!who.empty() && m.who == who)) return false;
    return true;
}

void Lobby::push_mgm(std::vector<Frame>& v, const Game& g) {
    for (const Member& m : g.members) {
        // the member's own user record says which game it is in (G): the game polls it (func_0033BAE0, 200 frames) or drops out
        out(v, fcc("+who"), 0, who_record(m, g.id)); v.back().to = m.session;
        out(v, fcc("+mgm"), 0, game_record(g, m.name, true)); v.back().to = m.session;
        // the game itself reads its play record from the 'play' event, which is `+ses` (EventStatusCallback 0x33C620)
        out(v, fcc("+ses"), 0, game_record(g, m.name, true)); v.back().to = m.session;
    }
    // the game by its IDENT (list 5, which the game waits on after gcre: CheckGameAttribsHaveArrived) and in the room's list (4)
    to_room(v, g.room, fcc("+agm"), game_record(g, "", false));
    to_room(v, g.room, fcc("+gam"), game_record(g, "", false));
}
// a frame to every session that is in `room` (the requester's own included: it is one of them)
void Lobby::to_room(std::vector<Frame>& v, int room, std::uint32_t kind, const std::string& body, std::uint32_t except) {
    for (auto& kv : sessions_) {
        if (kv.second.room != room || kv.second.buddy || kv.first == except) continue;
        out(v, kind, 0, body);
        v.back().to = kv.first;
    }
}

void Lobby::note(const char* dir, const Frame& f) {
    std::string t = std::string(dir) + " " + fcc_text(f.kind) + " " + fcc_text(static_cast<std::uint32_t>(f.code));
    // printable text only (a body comes from another copy: no terminal escapes into the log), at most kMaxLogBody bytes
    std::string b;
    for (std::size_t i = 0; i < f.body.size() && b.size() < kMaxLogBody; ++i) {
        const unsigned char c = static_cast<unsigned char>(f.body[i]);
        if (c == '\n') b += ' ';
        else if (c >= 0x20 && c < 0x7F) b += static_cast<char>(c);
        else { char h[5]; std::snprintf(h, sizeof h, "\\x%02X", c); b += h; }
    }
    if (f.body.size() > b.size() && b.size() >= kMaxLogBody) b += "...";
    if (!b.empty()) t += " " + b;
    log_.push_back(std::move(t));
}
std::vector<std::string> Lobby::take_log() {
    std::vector<std::string> v;
    v.swap(log_);
    return v;
}
bool Lobby::is_slave(std::uint32_t s) const {
    auto it = sessions_.find(s);
    return it != sessions_.end() && it->second.slave;
}
void Lobby::out(std::vector<Frame>& v, std::uint32_t kind, std::int32_t code, const std::string& body) {
    Frame f{kind, code, body};
    note("->", f);
    v.push_back(std::move(f));
}

std::vector<Frame> Lobby::connect(std::uint32_t session, std::uint32_t addr, int port, const std::string& name) {
    Session s;
    s.addr = addr;
    s.port = port;
    // the redirector is reached by name (ps2burnout05) at port 21800 (+1 when secure); the slave by the address @dir gave
    s.slave = addr == kLobbyAddr && port == kSlavePort;
    s.buddy = addr == kLobbyAddr && port == kBuddyPort;
    sessions_[session] = s;
    char b[96];
    std::snprintf(b, sizeof b, "connect session %u to %u.%u.%u.%u:%d '%s' (%s)", session, addr >> 24, (addr >> 16) & 255, (addr >> 8) & 255,
                  addr & 255, port, name.c_str(), s.slave ? "slave" : s.buddy ? "buddy" : "redirector");
    log_.push_back(b);
    if (stage_ == "none") stage_ = s.slave ? "slave" : "redirector";
    if (s.buddy && stage_ == "persona") stage_ = "buddy";
    std::vector<Frame> v;
    out(v, kKindSession, -1, "");
    return v;
}

std::vector<Frame> Lobby::tick(std::uint32_t session, std::uint32_t now_ms, std::uint32_t epoch_s) {
    std::vector<Frame> v;
    auto it = sessions_.find(session);
    if (it == sessions_.end()) return v;
    Session& s = it->second;
    for (std::size_t i = 0; i < listed_push_.size();) {   // (FIND GAMES' list as it changed: this session's frames)
        if (listed_push_[i].to == session) { v.push_back(listed_push_[i]); listed_push_.erase(listed_push_.begin() + static_cast<long>(i)); }
        else ++i;
    }
    if (listed_push_.size() > 512) listed_push_.clear();
    if (!s.pinged) {   // the first ping kPingMs after the session began
        s.pinged = true;
        s.last_ping_ms = now_ms;
        return v;
    }
    if (now_ms - s.last_ping_ms >= kPingMs) {
        s.last_ping_ms = now_ms;
        if (s.buddy)   // the buddy server's own keepalive: PING, which BuddyApiUpdate answers with the same frame
            out(v, fcc("PING"), 0, "");
        else
            out(v, fcc("~png"), 0, Record().num("REF", static_cast<int>(epoch_s)).text());
    }
    return v;
}

namespace {
// What a joiner's game sends to its host's lobby (a remote session, set_remote) and the lobby acts on: the login, the
// room, joining a game and playing in it (hardening: its requests come from another player's copy). A game of its own
// (gcre) is refused: it is made on its own copy's lobby, never on the host's. Any other kind is answered as the lobby
// answers one it does not know (empty), and changes nothing.
constexpr std::uint32_t kJoinerKinds[] = {
    fcc("DISC"), fcc("~png"), fcc("@tic"), fcc("@dir"), fcc("acct"), fcc("auth"), fcc("pers"), fcc("cper"), fcc("dper"),
    fcc("cate"), fcc("snap"), fcc("sviw"), fcc("move"), fcc("gsea"), fcc("gjoi"), fcc("gset"), fcc("gsta"), fcc("glea"),
    fcc("gdel"), fcc("mesg"), fcc("addr"), fcc("skey"), fcc("news"), fcc("sele"),
};
}  // namespace

std::vector<Frame> Lobby::receive(std::uint32_t session, const Frame& f) {
    note("<-", f);
    std::vector<Frame> v;
    if (f.body.size() > kMaxRequestBody) {   // no request of the game is this long: dropped unanswered
        log_.push_back("dropped: a request of " + std::to_string(f.body.size()) + " bytes");
        return v;
    }
    const Fields in = Fields::parse(f.body);
    const bool remote = sessions_.count(session) && sessions_[session].remote;
    // (a joiner's session before its persona: a name of its own, never this copy's)
    const std::string me = sessions_.count(session) && !sessions_[session].persona.empty() ? sessions_[session].persona : remote ? std::string(kNoPersona) : persona_;
    // this session's own address (its `addr` frame: 192.168.0.(10 + the copy's index)), 192.168.0.10 before it says
    const std::uint32_t self = sessions_.count(session) && sessions_[session].laddr ? sessions_[session].laddr : 0xC0A8000Au;
    auto sit = sessions_.find(session);
    if (sit != sessions_.end() && sit->second.buddy) {   // the buddy server: the login is accepted, every other request answered empty
        if (f.kind == fcc("DISC") || f.kind == fcc("~png") || f.kind == fcc("PING")) return v;
        if (f.kind == fcc("AUTH")) {
            stage_ = "buddy";
            out(v, f.kind, 0, Record().str("TITL", "Burnout3").text());
        } else if (f.kind == fcc("RGET")) {   // a roster list (B blocked, I buddies): none in it
            out(v, f.kind, 0, Record().num("ID", in.num("ID", 0)).num("SIZE", 0).text());
        } else {
            out(v, f.kind, 0, "");
        }
        return v;
    }
    if (remote && f.kind == fcc("gcre")) {
        out(v, f.kind, static_cast<std::int32_t>(fcc("deny")), "");
        log_.push_back("refused: gcre from a joiner's session (a joiner's game is made on its own copy)");
        return v;
    }
    if (remote && std::find(std::begin(kJoinerKinds), std::end(kJoinerKinds), f.kind) == std::end(kJoinerKinds)) {
        out(v, f.kind, 0, "");
        log_.push_back("(a joiner's " + fcc_text(f.kind) + ": answered empty, nothing done)");
        return v;
    }
    auto up = [&](const char* s) { if (stage_ != "persona" && stage_ != "buddy" && stage_ != "room") stage_ = s; };
    // the persona list of this session's account (a joiner's its session's own, whatever account name it gave)
    auto personas = [&]() -> std::vector<std::string>& {
        const std::string& a = sessions_[session].account.empty() ? account_ : sessions_[session].account;
        return personas_[remote ? "#" + std::to_string(session) : a];
    };
    std::vector<int> gone;   // (find S: games left empty by this request)
    switch (f.kind) {
    case fcc("DISC"):   // the buddy session's own disconnect (BuddyApi, upper-case kinds): no reply
    case fcc("~png"):   // the client's answer to a keepalive: nothing to say
        break;
    case fcc("@tic"):   // the cipher: the reply's body goes to `sess keys`, which the port ignores
        out(v, f.kind, 0, Record().raw("TIC", "B3PORTLOBBY").text());
        break;
    case fcc("@dir"):   // the slave's address (ADDR / PORT), the session number and the scrambling mask
        up("dir");
        out(v, f.kind, 0, Record().addr("ADDR", kLobbyAddr).num("PORT", kSlavePort).num("SESS", 1).str("MASK", "b3portmask").text());
        break;
    case fcc("acct"):   // a new account (the PASS field is scrambled: any password is accepted)
        up("acct");
        sessions_[session].account = in.str("NAME").substr(0, kMaxName);
        if (!remote) account_ = sessions_[session].account;   // (this copy's own; a joiner's stays its session's)
        personas() = {sessions_[session].account};   // DEFPER=1: a default persona with the account's name
        out(v, f.kind, 0, "");
        break;
    case fcc("auth"): {   // the login: any name and password; the reply lists the personas (the game reads NAME, MAIL, SPAM, PERSONAS)
        up("auth");
        sessions_[session].account = in.str("NAME").substr(0, kMaxName);
        if (!remote) account_ = sessions_[session].account;   // (this copy's own; a joiner's stays its session's)
        auto& ps = personas();
        if (ps.empty()) ps = {sessions_[session].account};
        std::string list;
        const std::string& pl = sessions_[session].player;
        if (!pl.empty()) list = pl;   // online M7: the player's own name first (the game's persona page shows it)
        int listed = pl.empty() ? 0 : 1;
        for (const auto& p : ps)   // (the game reads four names)
            if (p != pl && listed < 4) { list += (list.empty() ? "" : ",") + p; ++listed; }
        {   // (checks only, --strict: B3NATIVE_ONLINE_TEST_AUTH_FAIL=1: the sign-in refused, as a server's error would)
            const char* tf = std::getenv("B3NATIVE_ONLINE_TEST_AUTH_FAIL");
            if (tf && *tf == '1') { out(v, f.kind, 0x70617373, Record().text()); break; }   // ("pass": a wrong password)
            // (=2, a host's: a joiner's sign-in refused -- its session's own address not this copy's 192.168.0.10; test 6's
            //  failed join, pkgcheck step 5f)
            if (tf && *tf == '2' && sessions_[session].laddr && sessions_[session].laddr != 0xC0A8000Au) { out(v, f.kind, 0x70617373, Record().text()); break; }
            // (=3, a host's: the host quits as a joiner signs in -- its copy ends there, as a player closing the game would;
            //  the joiner's "game closed", not "couldn't connect": pkgcheck step 5f)
            if (tf && *tf == '3' && sessions_[session].laddr && sessions_[session].laddr != 0xC0A8000Au) {
                std::fprintf(stderr, "[online-host] (check) the host quits as a joiner signs in\n");
                std::fflush(nullptr);
                std::_Exit(0);
            }
        }
        out(v, f.kind, 0, Record().str("NAME", account_).str("MAIL", "").str("SPAM", "NN").addr("ADDR", self).str("PERSONAS", list).text());
        break;
    }
    case fcc("pers"): {   // a persona chosen: its key, then the user's own record and the room list
        // online M7: the player's own name when it has one; a joiner's session without one (no name in its signed hello) the
        // name its game gave, within a persona row, never this copy's, and made unique as the players' own are
        const bool own_name = !sessions_[session].player.empty();
        // (the name as every joiner's guard will show it -- printable(), the control bytes out -- so the
        //  lobby's one-name test and theirs compare the same text: "Be\x01n" beside Ben was two names here, one there)
        std::string pn = own_name ? sessions_[session].player : printable(in.str("PERS"), remote ? kPersonaRowBytes - 1 : kMaxName);
        if (remote && pn.empty()) pn = kNoPersona;
        if (own_name || remote) {   // online M7: one name per player in the lobby, as EA's server kept personas
            const std::string base = pn;            // (the game knows a room's users by name): a second Ben is Ben#0427 (its
            auto taken_now = [&] {                  // number; owner, 2026-12-12), else Ben2
                bool taken = false;
                for (const auto& kv : sessions_) taken |= kv.first != session && !kv.second.buddy && game_name_key(kv.second.persona) == game_name_key(pn);
                return taken;
            };
            if (taken_now() && sessions_[session].number <= 9999) {
                char num[8];
                std::snprintf(num, sizeof num, "#%04u", static_cast<unsigned>(sessions_[session].number));
                pn = base.substr(0, std::min<std::size_t>(base.size(), 10)) + num;
            }
            for (int n = 2; n < 100 && taken_now(); ++n) pn = base.substr(0, std::min<std::size_t>(base.size(), n < 10 ? 14 : 13)) + std::to_string(n);
        }
        sessions_[session].persona = pn;
        if (!remote) persona_ = pn;   // (this copy's own: a joiner's never becomes it)
        stage_ = "persona";
        out(v, f.kind, 0, Record().str("PERS", pn).str("LKEY", "B3PORTLKEY").text());
        out(v, fcc("+who"), 0, Record().num("I", 1).str("N", pn).num("S", 0).addr("A", self).text());
        out(v, fcc("+rom"), 0, Record().num("I", 1).str("N", "Lobby").str("H", pn).str("D", "The lobby of this game").num("T", 0).num("L", 6).text());
        out(v, fcc("+pop"), 0, Record().str("Z", "1:1,").text());
        break;
    }
    case fcc("cate"):   // the rankings' category tree (VIEW=PS2.en): none here, said as EA's "unknown view" (the game's
    case fcc("snap"):   // records page then reports it and goes back: an empty answer left it waiting for good); a board's rows: none
        out(v, f.kind, static_cast<int>(fcc("uviw")), "");
        break;
    case fcc("sviw"):   // the client's view of the lobby (VIEW=PS2)
        out(v, f.kind, 0, "");
        break;
    case fcc("move"): {   // into a room: the reply, then the user's own record in it and the room's users
        stage_ = "room";
        sessions_[session].room = in.num("IDENT", 1);
        out(v, f.kind, 0, "");
        out(v, fcc("+who"), 0, Record().num("I", 1).str("N", me).num("S", 0).addr("A", self).num("RI", in.num("IDENT", 1)).str("RM", "Lobby").num("RT", 1).text());
        out(v, fcc("+usr"), 0, Record().num("I", 1).str("N", me).num("S", 0).addr("A", self).text());
        // the others in the room and the newcomer: each hears of the other (another user's I: 100 + its session number,
        // so it never takes the 1 that every copy gives its own user)
        for (auto& kv : sessions_) {
            const Session& o = kv.second;
            if (kv.first == session || o.room != sessions_[session].room || o.persona.empty() || o.buddy) continue;
            out(v, fcc("+usr"), 0, Record().num("I", 100 + static_cast<int>(kv.first)).str("N", o.persona).num("S", 0).addr("A", o.laddr ? o.laddr : 0xC0A8000Au).text());
            out(v, fcc("+usr"), 0, Record().num("I", 100 + static_cast<int>(session)).str("N", me).num("S", 0).addr("A", self).text());
            v.back().to = kv.first;
        }
        // the room's games already made (a newcomer hears of them as the room heard of each when it was made: the game
        // list's rows; a player who comes in after the host made its game saw none)
        for (const auto* m : {&games_, &listed_})
            for (const auto& kv : *m)
                if (kv.second.room == sessions_[session].room && (m != &games_ || !launched_not_yours(kv.second, session))) {
                    out(v, fcc("+agm"), 0, game_record(kv.second, "", false));
                    out(v, fcc("+gam"), 0, game_record(kv.second, "", false));
                }
        break;
    }
    case fcc("gsea"): {   // a search of the room's games: COUNT of them in the reply, each as a +gam
        std::vector<const Game*> found;
        const int want = in.num("COUNT", 8);
        for (const auto* m : {&games_, &listed_})
            for (const auto& kv : *m)
                if (static_cast<int>(found.size()) < want && (!in.has("ROOM") || in.num("ROOM") == kv.second.room) &&
                    (m != &games_ || !launched_not_yours(kv.second, session))) found.push_back(&kv.second);
        out(v, f.kind, 0, Record().num("COUNT", static_cast<int>(found.size())).text());
        for (const Game* g : found) out(v, fcc("+gam"), 0, game_record(*g, "", false));
        break;
    }
    case fcc("gcre"): {   // a game: the creator is its host and first player (this copy's own sessions only: kJoinerKinds)
        // (find S: out of its other games first -- a rematch's host never sent the last one's glea; their records said
        //  after this request's own answer)
        std::vector<Frame> left;
        leave_other_games(left, session, 0);
        if (games_.size() >= max_games_) {
            out(v, f.kind, static_cast<std::int32_t>(fcc("full")), "");
            v.insert(v.end(), left.begin(), left.end());
            log_.push_back("gcre refused: the lobby holds " + std::to_string(games_.size()) + " games");
            break;
        }
        Game g;
        g.id = next_game_++;
        g.name = in.str("NAME").substr(0, kMaxName);
        g.pass = in.str("PASS").substr(0, kMaxName);
        g.params = with_port_word(in.str("PARAMS"));
        g.room = in.num("ROOM", 1);
        g.maxsize = clamp_size(in.num("MAXSIZE", kMaxPlayers), 1);
        g.minsize = std::min(clamp_size(in.num("MINSIZE", 2), 1), g.maxsize);
        g.sysflags = in.num("SYSFLAGS", 0);
        // a name another game has (games are joined by name): the creator's own (one per player in the lobby: Ben#0427
        // when two are Ben), else a number after it
        auto name_taken = [this](const std::string& n) { for (const auto& kv : games_) if (kv.second.name == n) return true; return false; };
        if (name_taken(g.name) && !name_taken(me.substr(0, kMaxName))) g.name = me.substr(0, kMaxName);
        for (int n = 2; n < 100 && name_taken(g.name); ++n) g.name = g.name.substr(0, std::min<std::size_t>(g.name.size(), kMaxName - 2)) + std::to_string(n);
        g.host = me;
        g.seed = 0x1B30 + g.id * 7919;
        g.when = 1700000000u;
        Member m;
        m.name = me;
        m.session = session;
        if (sessions_[session].laddr) m.addr = sessions_[session].laddr;
        g.members.push_back(m);
        const int id = g.id;
        games_[id] = g;
        stage_ = "game";
        out(v, f.kind, 0, Record().num("IDENT", id).str("NAME", g.name).text());
        push_mgm(v, games_[id]);
        v.insert(v.end(), left.begin(), left.end());
        break;
    }
    case fcc("gjoi"): {   // a player joins a game (the second copy, phase 2): a record of its own, the game's list grows
        {   // (FIND GAMES: another host's game, by its IDENT or its NAME as the game list sends it: its host joined by the UI)
            // (this copy's own sessions only: a joiner's gjoi never moves this copy to another host)
            int listed = !remote && in.has("IDENT") && listed_.count(in.num("IDENT")) ? in.num("IDENT") : 0;
            // (by its name without the list's live parts: " 9ms" when the list was drawn may be " 10ms" by now, and
            // " MODDED"; the exact name first)
            const auto base = [](std::string n) {
                if (n.size() > 7 && n.compare(n.size() - 7, 7, " MODDED") == 0) n.resize(n.size() - 7);
                std::size_t e = n.size();
                if (e > 3 && n.compare(e - 2, 2, "ms") == 0) {
                    std::size_t d = e - 2;
                    while (d > 0 && n[d - 1] >= '0' && n[d - 1] <= '9') --d;
                    if (d < e - 2 && d > 0 && n[d - 1] == ' ') n.resize(d - 1);
                }
                return n;
            };
            for (const auto& kv : listed_)
                if (!remote && !listed && in.has("NAME") && kv.second.name == in.str("NAME")) listed = kv.first;
            for (const auto& kv : listed_)
                if (!remote && !listed && in.has("NAME") && base(kv.second.name) == base(in.str("NAME"))) listed = kv.first;
            if (listed) {
                listed_join_ = listed;
                break;
            }
        }
        Game* g = game_by(in);
        if (!g) { out(v, f.kind, static_cast<std::int32_t>(fcc("ngam")), ""); break; }
        // (a game with a password: joined with it -- the lobby's games have none today)
        if (!g->pass.empty() && in.str("PASS") != g->pass) { out(v, f.kind, static_cast<std::int32_t>(fcc("pass")), ""); break; }
        bool member = false;
        for (const Member& m : g->members) member |= m.session == session;
        // one seat per verified player (hardening): a joiner back from another session takes its own seat again, and
        // gives up one it holds in another game
        const std::string who = sessions_.count(session) ? sessions_[session].who : std::string();
        if (!member && !who.empty()) {
            for (auto& kv : games_) {
                Game& o = kv.second;
                for (std::size_t i = 0; i < o.members.size(); ++i) {
                    if (o.members[i].who != who) continue;
                    if (&o == g) {
                        o.members[i].session = session;
                        if (sessions_[session].laddr) o.members[i].addr = sessions_[session].laddr;
                        if (in.has("USERPARAMS")) o.members[i].param = canonical_player_params(in.str("USERPARAMS"));
                        member = true;
                        log_.push_back("a joiner back from another session: its own seat again");
                    } else if (i > 0) {   // (never another game's host; quietly: a rematch's join leaves the last game's
                        o.members.erase(o.members.begin() + static_cast<long>(i));   //  seat, and its record is not sent again)
                        log_.push_back("a joiner's seat in another game given up");
                        // (find S: a launched game left with its host's seat alone, that session closed -- the host is
                        //  in his new game: nobody is in it, it goes)
                        if (o.members.size() == 1 && (o.sysflags & kSysLaunched) && !sessions_.count(o.members.front().session))
                            gone.push_back(o.id);
                    }
                    break;
                }
            }
        }
        // (a launched game is no newcomer's: after a race somebody left it stays, and a player who was not in it would be
        //  seated in a race already run -- refused as a game that is gone; a player with a seat in it is not refused)
        if (!member && (g->sysflags & kSysLaunched)) {
            out(v, f.kind, static_cast<std::int32_t>(fcc("ngam")), "");
            log_.push_back("gjoi of a launched game by a player not in it: refused");
            break;
        }
        if (member) {   // already in it (a repeated join): the game as it is, no second seat
            out(v, f.kind, 0, Record().num("IDENT", g->id).str("NAME", g->name).text());
            push_mgm(v, *g);
            break;
        }
        if (static_cast<int>(g->members.size()) >= std::min(g->maxsize, kMaxPlayers)) { out(v, f.kind, static_cast<std::int32_t>(fcc("full")), ""); break; }
        Member m;
        m.id = ++next_user_ + 1;
        m.name = me;
        for (int n = 2; n < 10; ++n) {   // online M7: a name already in the game gets a number ("Ben2")
            bool taken = false;
            for (const Member& o : g->members) taken |= game_name_key(o.name) == game_name_key(m.name);   // (as the game compares: case and past 15 ignored)
            if (!taken) break;
            m.name = me.substr(0, std::min<std::size_t>(me.size(), 14)) + std::to_string(n);   // (within 15)
        }
        m.addr = sessions_[session].laddr ? sessions_[session].laddr : 0xC0A8000Au + static_cast<std::uint32_t>(g->members.size());
        m.param = canonical_player_params(in.str("USERPARAMS"));
        m.session = session;
        m.who = who;
        g->members.push_back(m);
        out(v, f.kind, 0, Record().num("IDENT", g->id).str("NAME", g->name).text());
        push_mgm(v, *g);
        break;
    }
    case fcc("gset"): {   // options and the player's own parameters
        Game* g = game_of(session);
        if (!g) g = game_by(in);
        out(v, f.kind, 0, "");
        if (!g) break;
        if (!g->members.empty() && g->members.front().session == session) {   // the game's options: its host's only
            if (in.has("PARAMS")) g->params = with_port_word(in.str("PARAMS"));
            // never below the players already in it, never above kMaxPlayers (the play record holds 8, the race 6)
            if (in.has("MAXSIZE")) g->maxsize = clamp_size(in.num("MAXSIZE"), static_cast<int>(g->members.size()));
            if (in.has("MINSIZE")) g->minsize = std::min(clamp_size(in.num("MINSIZE"), 1), g->maxsize);
            // the launched bit is the lobby's: the host's game rewrites SYSFLAGS from its own copy of the record (the
            // unlock func_00335E90 right after gsta, before the launched record reaches it), which would clear it.
            // [G: EA's server's rule is not known; the game's only clearing call, LaunchComplete 0x338D60, has no caller]
            if (in.has("SYSFLAGS")) g->sysflags = in.num("SYSFLAGS") | (g->sysflags & kSysLaunched);
            if (in.has("ROOM")) g->room = in.num("ROOM");
            // the host's game puts a player out (KICK=<name>: its own kick, or a player it cannot reach -- a joiner whose
            // game socket could not bind, menus' m2 run): done here, once -- that member out of the game's record, told so
            // -- not left in it (the game then asked again every 2 VBlanks, 1026 times)
            if (in.has("KICK")) {
                const std::string who = in.str("KICK");
                for (std::size_t i = 1; i < g->members.size(); ++i)
                    if (g->members[i].name == who) {
                        const Member m = g->members[i];
                        std::fprintf(stderr, "[online-host] lobby: the host's game put %s out of its game\n", who.c_str());
                        out(v, fcc("+who"), 0, who_record(m, 0));
                        v.back().to = m.session;
                        g->members.erase(g->members.begin() + static_cast<long>(i));
                        break;
                    }
            }
        }
        for (Member& m : g->members)
            if (m.session == session && in.has("USERPARAMS")) m.param = canonical_player_params(in.str("USERPARAMS"));
        push_mgm(v, *g);
        break;
    }
    case fcc("gsta"): {   // the host starts the game: the play record says it has launched
        // (SYSFLAGS bit 0x80000: CGtLobbyPS2DirtySock::HasLaunched 0x338DF0 reads it from every copy's record, and
        // UpdateLaunchGame 0x314A30 then sets the race up; it stays for the game's life: see gset)
        Game* g = game_of(session);
        const bool host = g && !g->members.empty() && g->members.front().session == session;
        out(v, f.kind, 0, "");
        if (host) { g->sysflags |= kSysLaunched; stage_ = "start"; push_mgm(v, *g); }
        break;
    }
    case fcc("glea"):
    case fcc("gdel"): {   // leaving, or deleting a game: its record is dropped from the room
        Game* g = game_of(session);
        out(v, f.kind, 0, "");
        if (!g) break;
        const int id = g->id;
        const std::vector<Member> was = g->members;
        // (a game is deleted by its host only: another member's gdel is its leaving -- hardening, a joiner's requests
        //  come from another player's copy)
        const bool del = f.kind == fcc("gdel") && !was.empty() && was.front().session == session;
        if (f.kind == fcc("gdel") && !del) log_.push_back("gdel from a member that is not the game's host: taken as its leaving");
        for (const Member& m : was) if (del || m.session == session) { out(v, fcc("+who"), 0, who_record(m, 0)); v.back().to = m.session; }
        if (del || g->members.size() <= 1 || g->members.front().session == session) games_.erase(id);
        else {
            for (std::size_t i = 0; i < g->members.size(); ++i) if (g->members[i].session == session) { g->members.erase(g->members.begin() + static_cast<long>(i)); break; }
        }
        auto it = games_.find(id);
        if (it != games_.end()) push_mgm(v, it->second);
        else { to_room(v, 1, fcc("+agm"), Record().num("IDENT", id).text()); to_room(v, 1, fcc("+gam"), Record().num("IDENT", id).text()); }
        break;
    }
    case fcc("mesg"): {   // a message: chat, or the game's own data between its players
        // F is the sender's ATTR (ChatCallback reads it as the event's code: 0x8000000 the game's data, 0x40000000 chat,
        // 0x80 in a game). To the game's players when ATTR has 0x80, else to the room's; chat comes back to its sender too
        // (the game shows it from the echo), the game's data does not. [G: EA's server's echo rules are not known]
        out(v, f.kind, 0, "");
        const std::uint32_t attr = in.flags("ATTR");
        const bool own = (attr & kMsgArbitrary) == 0;
        // the game's data in the form its readers take it (ChatCallback's strtok: canonical_game_data), rebuilt here before
        // it is checked or passed on (hardening, review Q1: empty items could make the check and the readers see two ids)
        const std::string text = own ? in.str("TEXT") : canonical_game_data(in.str("TEXT"));
        if (!own) {   // (review Q3: each length of the game's data seen, once)
            const std::size_t n = static_cast<std::size_t>(std::strtol(text.c_str(), nullptr, 10));
            if (std::find(data_lengths_.begin(), data_lengths_.end(), n) == data_lengths_.end() && data_lengths_.size() < 64) {
                data_lengths_.push_back(n);
                log_.push_back("game data of " + std::to_string(n) + " bytes (the first of this length)");
            }
        }
        const std::string body = Record().str("N", me).str("T", text).flags("F", attr).text();
        // the game's own data (NAT data, the session key: CB3NetworkManager func_0026EEC0) names its sender by the player
        // id at bytes 16..19, which the game takes as given -- an address set for that player, the host's key. From a
        // joiner's session it must be the sender's own seat in its game (hardening: else one player could speak as another)
        if (!own && remote && !game_data_is_own(text, session)) {
            log_.push_back("game data from a joiner's session " + std::to_string(session) + " that names another player: not passed on");
            break;
        }
        if (attr & kMsgInGame) {
            if (const Game* g = game_of(session))
                for (const Member& m : g->members) {
                    if (m.session == session && !own) continue;
                    out(v, fcc("+msg"), 0, body);
                    v.back().to = m.session == session ? 0 : m.session;
                }
        } else {
            const int room = sessions_.count(session) ? sessions_[session].room : 0;
            if (room != 0) to_room(v, room, fcc("+msg"), body, own ? 0 : session);
            else if (own) out(v, fcc("+msg"), 0, body);   // in no room yet: the echo only
        }
        break;
    }
    case fcc("cper"): {   // a persona made (to this session's account)
        auto& ps = personas();
        const std::string n = in.str("PERS").substr(0, kPersonaRowBytes - 1);
        bool have = false;
        for (const auto& p : ps) have |= p == n;
        if (!have && ps.size() < static_cast<std::size_t>(kPersonaRows)) ps.push_back(n);   // (the login page shows four)
        out(v, f.kind, 0, Record().str("PERS", n).text());
        break;
    }
    case fcc("dper"): {   // a persona deleted
        auto& ps = personas();
        const std::string n = in.str("PERS");
        for (std::size_t i = 0; i < ps.size(); ++i) if (ps[i] == n) { ps.erase(ps.begin() + static_cast<long>(i)); break; }
        out(v, f.kind, 0, "");
        break;
    }
    case fcc("addr"): {   // the session's own address (its adaptor's), which its game record carries
        std::uint32_t a = 0;
        unsigned o[4];
        if (std::sscanf(in.str("ADDR").c_str(), "%u.%u.%u.%u", &o[0], &o[1], &o[2], &o[3]) == 4) a = o[0] << 24 | o[1] << 16 | o[2] << 8 | o[3];
        // a joiner's is its player's own virtual address (hardening: not another player's, which every game's record of
        // this player would then carry)
        if (remote && sessions_.count(session) && sessions_[session].fixed_laddr && a != sessions_[session].fixed_laddr) {
            log_.push_back("a joiner's session " + std::to_string(session) + " gave another address than its player's: its own kept");
            a = sessions_[session].fixed_laddr;
        }
        if (sessions_.count(session)) sessions_[session].laddr = a;
        out(v, f.kind, 0, "");
        break;
    }
    case fcc("skey"):
        up("skey");
        out(v, f.kind, 0, Record().bin("SKEY", std::string("B3PORTLOBBYKEY!!", 16)).text());
        break;
    case fcc("news"):
        if (in.num("NAME", 0) == 7) {   // the config (reply code 'new7')
            up("config");
            out(v, f.kind, static_cast<std::int32_t>(fcc("new7")),
                Record().addr("BUDDY_SERVER", kLobbyAddr).num("BUDDY_PORT", kBuddyPort).str("NEWS_URL", "").str("TOSAC_URL", "").text());   // (the game reads BUDDY_SERVER unchecked: leaving it out crashes Connect 0x360800)
        } else {
            out(v, f.kind, 0, "");
        }
        break;
    case fcc("sele"):
        up("sele");
        out(v, f.kind, 0, Record().num("MORE", 0).num("SLOTS", 0).num("STATS", 0).text());
        break;
    default:
        out(v, f.kind, 0, "");
        log_.push_back("(a frame the lobby has no answer for: " + fcc_text(f.kind) + "; answered with an empty code 0)");
        break;
    }
    for (const int id : gone) {   // (games nobody is in any more: dropped after the request's own answer)
        if (!games_.erase(id)) continue;
        log_.push_back("game " + std::to_string(id) + ": its last player gone to a new game: dropped");
        to_room(v, 1, fcc("+agm"), Record().num("IDENT", id).text());
        to_room(v, 1, fcc("+gam"), Record().num("IDENT", id).text());
    }
    (void)session;
    return v;
}

bool Lobby::game_data_is_own(const std::string& text, std::uint32_t session) {
    std::vector<long> b;   // "n,b1,...,bn,": the count, then the bytes
    for (std::size_t p = 0; p < text.size() && b.size() < 21;) {
        std::size_t c = text.find(',', p);
        if (c == std::string::npos) c = text.size();
        b.push_back(std::strtol(text.substr(p, c - p).c_str(), nullptr, 10));
        p = c + 1;
    }
    if (b.size() < 21 || b[0] < 20) return false;   // (no id in it: the reader would take an old row's)
    const long id = (b[17] & 255) | (b[18] & 255) << 8 | (b[19] & 255) << 16 | (b[20] & 255) << 24;
    if (const Game* g = game_of(session))
        for (const Member& m : g->members)
            if (m.session == session) return id == m.id;
    return false;
}

std::vector<Frame> Lobby::set_hosted_seats(int n) {
    std::vector<Frame> v;
    if (games_.empty()) return v;
    Game* pick = nullptr;   // (the same game as hosted_game: the newest not launched, else the newest)
    for (auto& kv : games_) if (!(kv.second.sysflags & kSysLaunched)) pick = &kv.second;
    if (!pick) pick = &games_.rbegin()->second;
    Game& g = *pick;
    const int seats = clamp_size(n, static_cast<int>(g.members.size()));
    if (seats == g.maxsize) return v;
    g.maxsize = seats;
    g.minsize = std::min(g.minsize, g.maxsize);
    push_mgm(v, g);
    return v;
}

std::string Lobby::with_port_word(const std::string& params) const {
    const std::vector<long long> n = params_numbers(params);
    const bool race = n.size() > 2 && n[2] == 0;   // (the mode: 0 a race -- the word's settings are RACE's)
    return params_with_port_word(params, race ? port_word_ : 0u);
}

std::vector<Frame> Lobby::set_port_word(std::uint32_t word) {
    std::vector<Frame> v;
    port_word_ = word;
    Game* pick = nullptr;   // (the hosted game not launched: a launched one's race keeps the rule it was set up with)
    for (auto& kv : games_) if (!(kv.second.sysflags & kSysLaunched)) pick = &kv.second;
    if (!pick) return v;
    const std::string p = with_port_word(pick->params);
    if (p == pick->params) return v;
    pick->params = p;
    push_mgm(v, *pick);
    return v;
}

Lobby::GameStatus Lobby::hosted_game() const {
    GameStatus st;
    if (games_.empty()) return st;
    // (find S: the game this copy hosts NOW -- the newest not launched, else the newest. The lowest id was a rematch's
    //  launched game 1 while game 2 was the room's: its one member counted, the host's Start refused)
    const Game* pick = nullptr;
    for (const auto& kv : games_) if (!(kv.second.sysflags & kSysLaunched)) pick = &kv.second;
    if (!pick) pick = &games_.rbegin()->second;
    const Game& g = *pick;
    st.any = true;
    st.players = static_cast<int>(g.members.size());
    st.max = g.maxsize;
    st.started = (g.sysflags & kSysLaunched) != 0;
    st.params = g.params;
    st.sysflags = g.sysflags;
    return st;
}

void Lobby::set_listed(const std::vector<Listed>& l) {
    // (FIND GAMES' tabs, 2026-12-13: a list changed while players are in the room: the games gone said gone, the new ones
    // said, as a game's own end and start are; handed out by tick)
    for (const auto& kv : listed_) {
        to_room(listed_push_, 1, fcc("+agm"), Record().num("IDENT", kv.first).text());
        to_room(listed_push_, 1, fcc("+gam"), Record().num("IDENT", kv.first).text());
    }
    listed_.clear();
    int id = kListedBase;
    for (const Listed& x : l) {
        Game g;
        g.id = id;
        g.name = x.name.substr(0, 31);
        g.host = x.host.substr(0, 15);
        g.room = 1;
        g.maxsize = x.max;
        g.params = x.params;
        g.sysflags = x.sysflags & ~kSysLaunched;
        for (int k = 0; k < x.players && k < x.max; ++k) {   // (the host first; the others as seats taken)
            Member m;
            m.id = k + 1;
            m.name = k == 0 ? g.host : "-";
            g.members.push_back(m);
        }
        to_room(listed_push_, 1, fcc("+agm"), game_record(g, "", false));
        to_room(listed_push_, 1, fcc("+gam"), game_record(g, "", false));
        listed_[id++] = g;
    }
}

}  // namespace b3native::online
