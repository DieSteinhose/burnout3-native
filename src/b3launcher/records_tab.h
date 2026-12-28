// records_tab.h -- records4 (records / achievements plan, stage 4): the launcher's STATS > RECORDS tab, its data. Read
// only: a save file's records tables (src/native/save_stats.h: the game save's +0x0004, 0xE330 bytes, the layout of
// tools/native/records_board.h) and the records boards beside it (<saves root>/records/<slot>/*.b3rec), named with the
// game's own words (records/names.txt, written by the game: records_board.h board_names_parse). Standard library only
// (tests: tests/test_records_tab.cpp).
#ifndef B3LAUNCHER_RECORDS_TAB_H
#define B3LAUNCHER_RECORDS_TAB_H

#include "../../tools/native/records_board.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace b3launcher::records {

constexpr int kTracks = 36, kCrashes = 100, kTables = 4;   // a track's four tables: lap times, takedowns, drift, oncoming
constexpr std::uint32_t kTrackBytes = 0x230, kTableBytes = 0x8C, kCrashBytes = 0x17C;
constexpr std::size_t kSaveTablesOffset = 4;   // the game save's records tables (save_stats.h)

// One record, as the launcher shows it: "" name / value: an empty entry (the game's default: no name)
struct Entry {
    std::string name, name2, value, car, car2;   // name2 / car2: a TEAM CRUSH entry's second player
    bool empty = true;
};

// A record's car: its race index's name (names.txt), else (index 0xFF: an extra car or a traffic vehicle) "Other car"
inline std::string car_name(const b3native::BoardNames& n, std::uint8_t index) {
    if (index == b3native::kBoardNoCar) return "Other car";
    return index < n.cars.size() && !n.cars[index].empty() ? n.cars[index] : "Car " + std::to_string(int(index) + 1);
}
inline std::string group_digits(std::uint64_t v) {
    std::string s = std::to_string(v), out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (i && (s.size() - i) % 3 == 0) out.push_back(',');
        out.push_back(s[i]);
    }
    return out;
}
// The game's default entry's name (CB3Records' defaults, func_003D11D0: D_004A5240): an entry with it is empty (the game's
// page compares each name with it, func_003D0B60, and shows a dash)
constexpr const char* kDefaultName = "#@|^";
// The game's own lap time form (func_003B8750, in floats as it does): the minutes, the whole seconds of what is left, the
// hundredths of the rest -- each cut, not rounded -- "m:ss.cc"
inline std::string lap_time(float seconds) {
    if (!(seconds > 0) || seconds > 99 * 60) return "-";
    const int m = int(seconds / 60.0f);
    const float rem = seconds - 60.0f * float(m);
    const int sec = int(rem);
    const int cs = int(100.0f * (rem - float(sec)));
    char b[32];
    std::snprintf(b, sizeof b, "%d:%02d.%02d", m, sec, cs);
    return b;
}
inline std::string distance(float metres) {
    if (!(metres > 0)) return "-";
    return group_digits(std::uint64_t(std::lround(double(metres)))) + " m";
}

inline std::string entry_name(const std::uint8_t* e, std::uint32_t at) {
    std::u16string u;
    for (int i = 0; i < 9; ++i) {
        const char16_t c = char16_t(e[at + 2u * std::uint32_t(i)] | e[at + 2u * std::uint32_t(i) + 1] << 8);
        if (!c) break;
        u.push_back(c);
    }
    return b3native::board_utf8(u);
}
inline float f32_at(const std::uint8_t* p) { float f; std::memcpy(&f, p, 4); return f; }
inline std::uint32_t u32_at(const std::uint8_t* p) { return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24; }

// Track `t`'s table `k` (0 lap times, 1 takedowns, 2 drift, 3 oncoming): its five entries
inline std::vector<Entry> track_table(const std::vector<std::uint8_t>& tables, const b3native::BoardNames& n, int t, int k) {
    std::vector<Entry> out;
    if (tables.size() != b3native::kBoardTablesBytes || t < 0 || t >= kTracks || k < 0 || k >= kTables) return out;
    for (int i = 0; i < 5; ++i) {
        const std::uint8_t* e = tables.data() + std::uint32_t(t) * kTrackBytes + std::uint32_t(k) * kTableBytes + std::uint32_t(i) * 0x1Cu;
        Entry r;
        r.name = entry_name(e, 0);
        r.empty = r.name.empty() || r.name == kDefaultName;
        if (!r.empty) {
            r.value = k == 0 ? lap_time(f32_at(e + 0x18)) : k == 1 ? group_digits(u32_at(e + 0x18)) : distance(f32_at(e + 0x18));
            r.car = car_name(n, e[0x12]);
        }
        out.push_back(r);
    }
    return out;
}
// Junction `c`'s CRASH table (team = false: its five crash damage records) or TEAM CRUSH table (true: two players each)
inline std::vector<Entry> crash_table(const std::vector<std::uint8_t>& tables, const b3native::BoardNames& n, int c, bool team) {
    std::vector<Entry> out;
    if (tables.size() != b3native::kBoardTablesBytes || c < 0 || c >= kCrashes) return out;
    for (int i = 0; i < 5; ++i) {
        const std::uint8_t* e = tables.data() + b3native::kBoardCrashBase + std::uint32_t(c) * kCrashBytes +
                                (team ? 0x8Cu + std::uint32_t(i) * 0x30u : std::uint32_t(i) * 0x1Cu);
        Entry r;
        r.name = entry_name(e, 0);
        r.empty = r.name.empty() || r.name == kDefaultName;
        if (!r.empty) {
            r.value = "$" + group_digits(u32_at(e + 0x18));
            r.car = car_name(n, e[0x12]);
            if (team) {
                r.name2 = entry_name(e, 0x1C);
                r.car2 = car_name(n, e[0x2E]);
            }
        }
        out.push_back(r);
    }
    return out;
}

inline std::string track_name(const b3native::BoardNames& n, int t) {
    return t >= 0 && std::size_t(t) < n.tracks.size() && !n.tracks[std::size_t(t)].empty() ? n.tracks[std::size_t(t)] : "Track " + std::to_string(t + 1);
}
inline std::string crash_name(const b3native::BoardNames& n, int c) {
    return c >= 0 && std::size_t(c) < n.crashes.size() && !n.crashes[std::size_t(c)].empty() ? n.crashes[std::size_t(c)] : "Junction " + std::to_string(c + 1);
}

// One save file's records: the card's tables and its boards (name, tables), read only. `note`: what could not be read
// (a file being written while the game runs reads as damaged: "try again", never a crash)
struct FileRecords {
    int slot = 1;
    std::vector<std::uint8_t> card;   // empty: not read
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> boards;
    std::vector<std::string> notes;
};
// The card's tables from a game save's bytes (save_stats.h decode checked it: its size, version and checksum)
inline std::vector<std::uint8_t> card_tables(const std::uint8_t* save, std::size_t size) {
    if (!save || size < kSaveTablesOffset + b3native::kBoardTablesBytes) return {};
    return std::vector<std::uint8_t>(save + kSaveTablesOffset, save + kSaveTablesOffset + b3native::kBoardTablesBytes);
}
// The boards of `slot` under `saves_root` (in the RECORDS page's order); a board that does not read is a note
inline void read_boards(const std::filesystem::path& saves_root, FileRecords& f) {
    const std::filesystem::path dir = saves_root / "records" / std::to_string(f.slot);
    std::error_code ec;
    std::vector<std::string> files;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) files.push_back(e.path().filename().string());
    for (const std::string& name : b3native::board_list(files)) {
        std::ifstream in(dir / (name + ".b3rec"), std::ios::binary);
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        // (readfix N17 / N18: titled by its full name -- a shortened board's is beside it, as the game's RECORDS page reads it)
        const std::string full = b3native::board_full_name(dir, name);
        if (auto b = b3native::board_decode(bytes)) f.boards.emplace_back(full, std::move(b->tables));
        else f.notes.push_back("The board " + b3native::board_title(full) + " could not be read (the game may be writing it): try again.");
    }
}
inline b3native::BoardNames read_names(const std::filesystem::path& saves_root) {
    std::ifstream in(saves_root / "records" / "names.txt", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return b3native::board_names_parse(text);
}

}  // namespace b3launcher::records

#endif
