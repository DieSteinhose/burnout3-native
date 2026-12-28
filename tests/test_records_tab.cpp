// records4 (src/b3launcher/records_tab.h): the launcher's STATS > RECORDS tab, its data -- the values as the game's page
// shows them, the default entries, the game's names file, the boards read beside a save.
#include "test.h"

#include "../src/b3launcher/records_tab.h"

#include <cstring>
#include <filesystem>
#include <fstream>

namespace {

namespace R = b3launcher::records;

void put(std::vector<std::uint8_t>& t, std::uint32_t at, const char* name, std::uint8_t car, const void* value) {
    std::memset(&t[at], 0, 0x12);
    for (int i = 0; name[i]; ++i) t[at + 2u * std::uint32_t(i)] = std::uint8_t(name[i]);
    t[at + 0x12] = car;
    t[at + 0x14] = 0xFF;
    std::memcpy(&t[at + 0x18], value, 4);
}

TEST(the_values_as_the_game_shows_them) {
    CHECK(R::lap_time(89.0f) == "1:29.00");
    CHECK(R::lap_time(6.665f) == "0:06.66");   // (the hundredths cut, as the game's page)
    CHECK(R::lap_time(103.775f) == "1:43.77");   // (Waterfront Eastbound's, the game's page: 1:43.77)
    CHECK(R::lap_time(0.0f) == "-" && R::lap_time(-1.0f) == "-");
    CHECK(R::distance(396.4f) == "396 m" && R::distance(12345.0f) == "12,345 m" && R::distance(0.0f) == "-");
    CHECK(R::group_digits(1234567) == "1,234,567" && R::group_digits(12) == "12");
}

TEST(a_track_and_a_junction) {
    std::vector<std::uint8_t> t(b3native::kBoardTablesBytes, 0);
    const float lap = 89.0f, drift = 396.4f;
    const std::uint32_t downs = 29, damage = 1234567;
    put(t, 3 * 0x230 + 0 * 0x8C, "Dwarf", 0, &lap);         // track 3, lap times, first
    put(t, 3 * 0x230 + 0 * 0x8C + 0x1C, "#@|^", 0, &lap);   // the game's default entry: empty
    put(t, 3 * 0x230 + 1 * 0x8C, "Dwarf", 5, &downs);
    put(t, 3 * 0x230 + 2 * 0x8C, "Dwarf", b3native::kBoardNoCar, &drift);   // an extra car's
    b3native::BoardNames n;
    n.cars = {"Compact Type 1", "", "", "", "", "Classic Hotrod"};
    const auto laps = R::track_table(t, n, 3, 0);
    CHECK(laps.size() == 5 && !laps[0].empty && laps[0].name == "Dwarf" && laps[0].value == "1:29.00" && laps[0].car == "Compact Type 1");
    CHECK(laps.size() == 5 && laps[1].empty && laps[4].empty);
    const auto tds = R::track_table(t, n, 3, 1);
    CHECK(tds.size() == 5 && tds[0].value == "29" && tds[0].car == "Classic Hotrod");
    const auto dr = R::track_table(t, n, 3, 2);
    CHECK(dr.size() == 5 && dr[0].value == "396 m" && dr[0].car == "Other car");
    CHECK(R::track_table(t, n, 36, 0).empty() && R::track_table({}, n, 0, 0).empty());
    // a junction's TEAM CRUSH entry: two players
    const std::uint32_t at = b3native::kBoardCrashBase + 7 * 0x17C + 0x8C;
    put(t, at, "Anna", 1, &damage);
    for (int i = 0; "Ben"[i]; ++i) t[at + 0x1C + 2u * std::uint32_t(i)] = std::uint8_t("Ben"[i]);
    t[at + 0x2E] = 5;
    const auto team = R::crash_table(t, n, 7, true);
    CHECK(team.size() == 5 && team[0].name == "Anna" && team[0].name2 == "Ben" && team[0].value == "$1,234,567" && team[0].car2 == "Classic Hotrod");
    CHECK(R::car_name(n, 40) == "Car 41");
}

TEST(the_names_file_and_the_names) {
    b3native::BoardNames n;
    n.tracks = {"Waterfront Westbound", "Waterfront Eastbound"};
    n.crashes = {"TRAILER TRASH"};
    n.cars = {"Compact Type 1"};
    const std::string text = b3native::board_names_text(n);
    CHECK(b3native::board_names_parse(text) == n);
    CHECK(b3native::board_names_parse("# x\ntrack 2 Downtown\r\nbad line\ncar x y\n").tracks.size() == 3);
    CHECK(R::track_name(n, 1) == "Waterfront Eastbound" && R::track_name(n, 5) == "Track 6");
    CHECK(R::crash_name(n, 0) == "TRAILER TRASH" && R::crash_name(n, 9) == "Junction 10");
    CHECK(b3native::board_utf8(u"Été") == "\xC3\x89t\xC3\xA9");
    // the game's text never splits a line: CR, LF, other control characters a space; padding trimmed
    b3native::BoardNames odd;
    odd.cars = {"Tuned Compact ", "Two\r\nlines", std::string("Tab\there\x01!")};
    const std::string t2 = b3native::board_names_text(odd);
    const b3native::BoardNames back = b3native::board_names_parse(t2);
    CHECK(back.cars.size() == 3 && back.cars[0] == "Tuned Compact" && back.cars[1] == "Two  lines" && back.cars[2] == "Tab here !");
    CHECK(back.tracks.empty() && back.crashes.empty());
}

TEST(the_boards_beside_a_save_read_only) {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "b3_test_records_tab";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "records" / "2");
    b3native::Board b;
    b.tables.assign(b3native::kBoardTablesBytes, 0);
    const std::vector<std::uint8_t> bytes = b3native::board_encode(b);
    { std::ofstream(root / "records" / "2" / "options-mirror.b3rec", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())); }
    { std::ofstream(root / "records" / "2" / "options-half.b3rec", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), 100); }   // (half written)
    R::FileRecords f;
    f.slot = 2;
    R::read_boards(root, f);
    CHECK(f.boards.size() == 1 && f.boards[0].first == "options-mirror" && f.boards[0].second.size() == b3native::kBoardTablesBytes);
    CHECK(f.notes.size() == 1 && f.notes[0].find("try again") != std::string::npos);
    std::filesystem::remove_all(root);
    // a save's tables: from +4 (save_stats.h's checked bytes)
    std::vector<std::uint8_t> save(61772, 0);
    save[4] = 0x41;
    const auto t = R::card_tables(save.data(), save.size());
    CHECK(t.size() == b3native::kBoardTablesBytes && t[0] == 0x41);
    CHECK(R::card_tables(save.data(), 100).empty());
}

}  // namespace

TEST_MAIN("records4: the launcher's RECORDS tab")
