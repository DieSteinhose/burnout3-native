// records_board.h -- records2 (records / achievements plan, stage 2): a records board, the game's records tables for the
// races one set of options keeps apart, in a file of its own beside the card (records_router.h writes them).
//
// The tables are CB3Records 0x01EA7810's first kTablesBytes [C func_003D0C80, func_003D1090, func_003D11D0]: 36 tracks x
// 4 tables x 5 entries of 0x1C bytes, then 100 crash stages of 5 entries of 0x1C and 5 of 0x30. An entry: +0x00 the name
// (9 UTF-16), +0x12 the car's race index (func_003EB060; 0xFF for a car the game's list has not -- an extra car, a
// traffic vehicle), +0x13 its paint, +0x14 the player whose new record it is (0xFF none: every update clears it first),
// +0x15 a date code, +0x18 the value; a 0x30 entry (two players' result) adds a second name at +0x1C and car at +0x2E.
//
// The side table names the cars the tables cannot (race index 0xFF): an entry's car slot (0: +0x12, 1: +0x2E) -> its
// GtID. A new record takes the car its player raced in; an older entry keeps the GtID it had, found by its table, name(s)
// and value (an update shifts entries down a table as a new one comes in).
//
// The file (.b3rec): "B3RB", u32 version (1), u32 the tables' size, the tables, u32 the side table's count, each entry
// (u32 offset, u32 slot, u64 GtID), then u32 FNV-1a of every byte before it. Little-endian.
#ifndef B3NATIVE_RECORDS_BOARD_H
#define B3NATIVE_RECORDS_BOARD_H

#include "../../src/b3replay/records.h"   // readfix: disk_name (board_list)

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace b3native {

constexpr std::uint32_t kBoardTablesBytes = 36u * 4u * 5u * 0x1Cu + 100u * (5u * 0x1Cu + 5u * 0x30u);   // 0xE330
constexpr std::uint32_t kBoardCrashBase = 36u * 4u * 5u * 0x1Cu;                                     // 0x4EC0
constexpr std::uint32_t kBoardVersion = 1;
constexpr std::uint8_t kBoardNoCar = 0xFF;   // a race index the game's car list has not
// A replay recorded with boards has the header entry "records_boards" = "1" and plays with them (into its throwaway
// card); an older one plays without (the board's update runs guest code -- its stack locals -- that the recording did
// not, which the checkpoints would see)
constexpr const char* kBoardsEntry = "records_boards";
inline bool boards_on(bool replaying, const char* entry) { return !replaying || (entry && entry[0] == '1' && entry[1] == 0); }

struct BoardSide {
    std::uint32_t offset = 0;   // the entry's offset in the tables
    std::uint32_t slot = 0;     // 0 the car at +0x12, 1 the second at +0x2E (a 0x30 entry)
    std::uint64_t car = 0;      // its GtID
    bool operator==(const BoardSide&) const = default;
};
struct Board {
    std::vector<std::uint8_t> tables;   // kBoardTablesBytes
    std::vector<BoardSide> side;
    bool operator==(const Board&) const = default;
};

// Every entry of the tables: its offset, its size (0x1C or 0x30) and its table's first entry
struct BoardEntry { std::uint32_t offset, size, table; };
inline std::vector<BoardEntry> board_entries() {
    std::vector<BoardEntry> out;
    for (std::uint32_t t = 0; t < 36u * 4u; ++t)
        for (std::uint32_t k = 0; k < 5; ++k) out.push_back({t * 5u * 0x1Cu + k * 0x1Cu, 0x1Cu, t * 5u * 0x1Cu});
    for (std::uint32_t c = 0; c < 100; ++c) {
        const std::uint32_t base = kBoardCrashBase + c * (5u * 0x1Cu + 5u * 0x30u);
        for (std::uint32_t k = 0; k < 5; ++k) out.push_back({base + k * 0x1Cu, 0x1Cu, base});
        for (std::uint32_t k = 0; k < 5; ++k) out.push_back({base + 0x8Cu + k * 0x30u, 0x30u, base + 0x8Cu});
    }
    return out;
}

inline std::uint32_t board_fnv(const std::uint8_t* p, std::size_t n) {
    std::uint32_t h = 2166136261u;
    for (std::size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}

inline std::vector<std::uint8_t> board_encode(const Board& b) {
    std::vector<std::uint8_t> out;
    const auto u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(v >> (8 * i))); };
    const auto u64 = [&](std::uint64_t v) { for (int i = 0; i < 8; ++i) out.push_back(std::uint8_t(v >> (8 * i))); };
    out.insert(out.end(), {'B', '3', 'R', 'B'});
    u32(kBoardVersion);
    u32(std::uint32_t(b.tables.size()));
    out.insert(out.end(), b.tables.begin(), b.tables.end());
    u32(std::uint32_t(b.side.size()));
    for (const BoardSide& s : b.side) { u32(s.offset); u32(s.slot); u64(s.car); }
    u32(board_fnv(out.data(), out.size()));
    return out;
}

// nullopt: not a board this version can read (another version, the wrong size, damaged)
inline std::optional<Board> board_decode(const std::vector<std::uint8_t>& in) {
    std::size_t at = 0;
    const auto need = [&](std::size_t n) { return at + n <= in.size(); };
    const auto u32 = [&]() { std::uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= std::uint32_t(in[at + std::size_t(i)]) << (8 * i); at += 4; return v; };
    const auto u64 = [&]() { std::uint64_t v = 0; for (int i = 0; i < 8; ++i) v |= std::uint64_t(in[at + std::size_t(i)]) << (8 * i); at += 8; return v; };
    if (in.size() < 4 + 4 + 4 + 4 + 4 || std::memcmp(in.data(), "B3RB", 4) != 0) return std::nullopt;
    if (board_fnv(in.data(), in.size() - 4) != (std::uint32_t(in[in.size() - 4]) | std::uint32_t(in[in.size() - 3]) << 8 |
                                                std::uint32_t(in[in.size() - 2]) << 16 | std::uint32_t(in[in.size() - 1]) << 24))
        return std::nullopt;
    at = 4;
    if (u32() != kBoardVersion) return std::nullopt;
    const std::uint32_t n = u32();
    if (n != kBoardTablesBytes || !need(n + 4)) return std::nullopt;
    Board b;
    b.tables.assign(in.begin() + std::ptrdiff_t(at), in.begin() + std::ptrdiff_t(at + n));
    at += n;
    const std::uint32_t count = u32();
    if (count > 2u * 3000u || !need(std::size_t(count) * 16u + 4)) return std::nullopt;
    for (std::uint32_t i = 0; i < count; ++i) {
        BoardSide s;
        s.offset = u32();
        s.slot = u32();
        s.car = u64();
        if (s.offset >= kBoardTablesBytes || s.slot > 1) return std::nullopt;
        b.side.push_back(s);
    }
    if (at + 4 != in.size()) return std::nullopt;
    return b;
}

// The side table after an update: `before` / `after` the tables, `side` before's; `car_of(player)` the GtID player
// (0 / 1) raced in. Each car slot that holds kBoardNoCar gets a GtID: a new record (+0x14 the player) its player's car (a
// 0x30 entry's second slot: the other player's), an older one the GtID of the entry before with the same table, name(s)
// and value
inline std::vector<BoardSide> board_carry_side(const std::vector<std::uint8_t>& before, const std::vector<BoardSide>& side,
                                               const std::vector<std::uint8_t>& after,
                                               const std::function<std::uint64_t(int)>& car_of) {
    std::vector<BoardSide> out;
    if (before.size() != kBoardTablesBytes || after.size() != kBoardTablesBytes) return out;
    const std::vector<BoardEntry> entries = board_entries();
    const auto same = [&](const BoardEntry& e, std::uint32_t old_offset) {
        // the name(s) and the value: everything but the car, paint, mark and date bytes (+0x12..+0x15) and a second car's
        return std::memcmp(&before[old_offset], &after[e.offset], 0x12) == 0 &&
               std::memcmp(&before[old_offset + 0x18], &after[e.offset + 0x18], 4) == 0 &&
               (e.size != 0x30u || std::memcmp(&before[old_offset + 0x1C], &after[e.offset + 0x1C], 0x12) == 0);
    };
    const auto side_of = [&](std::uint32_t offset, std::uint32_t slot) -> std::uint64_t {
        for (const BoardSide& s : side)
            if (s.offset == offset && s.slot == slot) return s.car;
        return 0;
    };
    for (const BoardEntry& e : entries)
        for (std::uint32_t slot = 0; slot < (e.size == 0x30u ? 2u : 1u); ++slot) {
            const std::uint32_t car_at = e.offset + (slot == 0 ? 0x12u : 0x2Eu);
            if (after[car_at] != kBoardNoCar) continue;
            std::uint64_t car = 0;
            const std::uint8_t player = after[e.offset + 0x14];
            if (player != 0xFF) {
                car = car_of ? car_of(slot == 0 ? int(player & 1u) : int((player & 1u) ^ 1u)) : 0;
            } else {
                for (std::uint32_t k = 0; k < 5 && !car; ++k) {   // the same entry before, anywhere in its table
                    const std::uint32_t old_offset = e.table + k * e.size;
                    if (before[old_offset + (slot == 0 ? 0x12u : 0x2Eu)] == kBoardNoCar && same(e, old_offset))
                        car = side_of(old_offset, slot);
                }
            }
            if (car) out.push_back({e.offset, slot, car});
        }
    return out;
}

// records3: a board's title on the RECORDS page from its name ("options-traffic-off-laps-1" -> "TRAFFIC OFF LAPS 1"; the
// folder words of src/b3replay/records.h options_folder, a few run together there spelt out); "" the card's own records
inline std::string board_title(const std::string& name) {
    if (name.empty()) return {};
    std::string s = name.rfind("options-", 0) == 0 ? name.substr(8) : name;
    static const char* const kSpelt[][2] = {{"trafficcars", "traffic cars"}, {"extracars", "extra cars"},
                                            {"trafficcheck", "traffic check"}, {"roadrage", "road rage"}};
    std::string out;
    std::size_t at = 0;
    while (at <= s.size()) {
        const std::size_t dash = s.find('-', at);
        std::string word = s.substr(at, dash == std::string::npos ? std::string::npos : dash - at);
        for (const auto& k : kSpelt)
            if (word == k[0]) word = k[1];
        if (!word.empty()) out += (out.empty() ? "" : " ") + word;
        if (dash == std::string::npos) break;
        at = dash + 1;
    }
    for (char& c : out)
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    return out;
}

// records3: the boards to show, in the RECORDS page's order: the file names (without ".b3rec") sorted, ".tmp" / ".bad"
// and anything else left out
// (readfix N17 / N18: a board an earlier version saved under its long name is left out while its shortened one --
// records.h disk_name -- is there: it seeded that one, so it would be the same board twice)
inline std::vector<std::string> board_list(std::vector<std::string> files) {
    std::vector<std::string> out;
    for (const std::string& f : files) {
        constexpr const char* kExt = ".b3rec";
        if (f.size() <= 6 || f.compare(f.size() - 6, 6, kExt) != 0) continue;
        out.push_back(f.substr(0, f.size() - 6));
    }
    std::sort(out.begin(), out.end());
    std::vector<std::string> kept;
    for (const std::string& n : out) {
        const std::string d = b3replay::records::disk_name(n);
        if (d != n && std::binary_search(out.begin(), out.end(), d)) continue;
        kept.push_back(n);
    }
    return kept;
}
// readfix (N17 / N18): a board's full name for its title -- a shortened one's is in <name>.name beside it (records_router.h);
// any other's is its file name
inline std::string board_full_name(const std::filesystem::path& dir, const std::string& name) {
    std::ifstream in(dir / (name + ".name"), std::ios::binary);
    std::string line;
    if (in && std::getline(in, line) && !line.empty()) return line;
    return name;
}

// records4: the game's names for the records (native_play writes them, records_view.h; the launcher reads them): the
// file <saves root>/records/names.txt, UTF-8 lines "track <i> <name>", "crash <i> <name>", "car <i> <name>" (i: the
// tables' track / junction index, the race car index of an entry's +0x12), other lines ignored
struct BoardNames {
    std::vector<std::string> tracks, crashes, cars;
    bool operator==(const BoardNames&) const = default;
};
inline std::string board_utf8(const std::u16string& u) {
    std::string out;
    for (const char16_t c16 : u) {
        const std::uint32_t c = c16 >= 0xD800 && c16 < 0xE000 ? 0xFFFDu : c16;
        if (c < 0x80) out.push_back(char(c));
        else if (c < 0x800) { out.push_back(char(0xC0 | c >> 6)); out.push_back(char(0x80 | (c & 0x3F))); }
        else { out.push_back(char(0xE0 | c >> 12)); out.push_back(char(0x80 | (c >> 6 & 0x3F))); out.push_back(char(0x80 | (c & 0x3F))); }
    }
    return out;
}
inline std::string board_names_text(const BoardNames& n) {
    std::string t = "# Burnout 3 port: the game's names for the records (written by the game for the launcher's RECORDS tab)\n";
    const auto put = [&](const char* kind, const std::vector<std::string>& v) {
        for (std::size_t i = 0; i < v.size(); ++i) {
            std::string name = v[i];
            // (one line each, whatever the game's text holds: CR, LF and every other control character a space; the ends
            // trimmed -- the game pads some names, "Tuned Compact ")
            for (char& c : name)
                if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) c = ' ';
            while (!name.empty() && name.back() == ' ') name.pop_back();
            while (!name.empty() && name.front() == ' ') name.erase(name.begin());
            t += std::string(kind) + " " + std::to_string(i) + " " + name + "\n";
        }
    };
    put("track", n.tracks);
    put("crash", n.crashes);
    put("car", n.cars);
    return t;
}
inline BoardNames board_names_parse(const std::string& text) {
    BoardNames n;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t s1 = line.find(' '), s2 = s1 == std::string::npos ? s1 : line.find(' ', s1 + 1);
        if (s2 == std::string::npos) continue;
        const std::string kind = line.substr(0, s1);
        std::vector<std::string>* v = kind == "track" ? &n.tracks : kind == "crash" ? &n.crashes : kind == "car" ? &n.cars : nullptr;
        if (!v) continue;
        char* e = nullptr;
        const unsigned long i = std::strtoul(line.c_str() + s1 + 1, &e, 10);
        if (e != line.c_str() + s2 || i > 200) continue;
        if (v->size() <= i) v->resize(i + 1);
        (*v)[i] = line.substr(s2 + 1);
    }
    return n;
}

}  // namespace b3native

#endif
