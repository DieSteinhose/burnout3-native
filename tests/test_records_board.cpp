// records2 (tools/native/records_board.h): a records board -- its file round trip, what a damaged one gives, and the side
// table of the cars the tables cannot name.
#include "test.h"

#include "records_board.h"

#include <cstring>
#include <vector>

namespace {

using namespace b3native;

std::vector<std::uint8_t> tables_of(std::uint8_t fill) {
    std::vector<std::uint8_t> t(kBoardTablesBytes, fill);
    for (const BoardEntry& e : board_entries()) t[e.offset + 0x14] = 0xFF;   // (no new-record marks)
    return t;
}
void put_entry(std::vector<std::uint8_t>& t, std::uint32_t at, char16_t letter, std::uint8_t car, std::uint32_t value, std::uint8_t mark = 0xFF) {
    std::memset(&t[at], 0, 0x12);
    t[at] = std::uint8_t(letter);
    t[at + 0x12] = car;
    t[at + 0x14] = mark;
    std::memcpy(&t[at + 0x18], &value, 4);
}

TEST(the_layout) {
    const std::vector<BoardEntry> e = board_entries();
    CHECK(kBoardTablesBytes == 0xE330u && kBoardCrashBase == 0x4EC0u);
    CHECK(e.size() == 36u * 4u * 5u + 100u * 10u);
    CHECK(e.back().offset + e.back().size == kBoardTablesBytes && e.back().size == 0x30u);
    CHECK(e[5].table == 5u * 0x1Cu && e[720].offset == 0x4EC0u && e[725].offset == 0x4EC0u + 0x8Cu);
}

TEST(round_trip) {
    Board b;
    b.tables = tables_of(0x41);
    b.side = {{0x1Cu, 0, 0x5B55839B95F5FE00ull}, {0x4EC0u + 0x8Cu, 1, 0x1234ull}};
    const std::vector<std::uint8_t> bytes = board_encode(b);
    CHECK(bytes.size() == 4u + 4u + 4u + kBoardTablesBytes + 4u + 2u * 16u + 4u);
    const auto back = board_decode(bytes);
    CHECK(back.has_value() && *back == b);
    Board empty;
    empty.tables = tables_of(0);
    CHECK(board_decode(board_encode(empty)) == empty);
}

TEST(a_damaged_file_is_not_read) {
    Board b;
    b.tables = tables_of(7);
    std::vector<std::uint8_t> bytes = board_encode(b);
    CHECK(!board_decode({}).has_value());
    std::vector<std::uint8_t> flipped = bytes;
    flipped[100] ^= 1;   // a byte of the tables: the checksum
    CHECK(!board_decode(flipped).has_value());
    std::vector<std::uint8_t> cut(bytes.begin(), bytes.end() - 1);
    CHECK(!board_decode(cut).has_value());
    std::vector<std::uint8_t> magic = bytes;
    magic[0] = 'X';
    CHECK(!board_decode(magic).has_value());
    Board small;
    small.tables.assign(16, 0);   // (not the game's tables' size)
    CHECK(!board_decode(board_encode(small)).has_value());
}

TEST(the_side_table_follows_an_entry_down_its_table) {
    // a table's first entry: an extra car's record (GtID X); a new record by player 0 in a traffic vehicle comes in above it
    const std::uint64_t kX = 0x5B55839B95F5FE00ull, kNew = 0x77001122334455ull;
    std::vector<std::uint8_t> before = tables_of(0);
    put_entry(before, 0, u'A', kBoardNoCar, 100);
    put_entry(before, 0x1C, u'B', 3, 200);   // a game car (race index 3): not in the side table
    const std::vector<BoardSide> side = {{0, 0, kX}};
    std::vector<std::uint8_t> after = before;
    put_entry(after, 0, u'N', kBoardNoCar, 90, 0);   // the new one, marked for player 0
    put_entry(after, 0x1C, u'A', kBoardNoCar, 100);  // A moved down
    put_entry(after, 0x38, u'B', 3, 200);
    const auto out = board_carry_side(before, side, after, [&](int p) { return p == 0 ? kNew : 0ull; });
    CHECK(out.size() == 2);
    CHECK(out.size() == 2 && out[0] == (BoardSide{0, 0, kNew}) && out[1] == (BoardSide{0x1C, 0, kX}));
    // an entry no longer 0xFF (another car's record over it) drops out; one with nothing to match keeps no GtID
    std::vector<std::uint8_t> later = after;
    put_entry(later, 0, u'C', 5, 80);
    put_entry(later, 0x1C, u'N', kBoardNoCar, 90);
    put_entry(later, 0x38, u'Z', kBoardNoCar, 95);   // (unmatched: never seen)
    const auto out2 = board_carry_side(after, out, later, [](int) { return 0ull; });
    CHECK(out2.size() == 1 && out2[0] == (BoardSide{0x1C, 0, kNew}));
}

TEST(a_two_player_entry_names_both_cars) {
    const std::uint32_t at = kBoardCrashBase + 0x8Cu;   // crash stage 0's first 0x30 entry
    std::vector<std::uint8_t> before = tables_of(0), after = tables_of(0);
    put_entry(after, at, u'T', kBoardNoCar, 5000, 1);   // player 1's new record, both cars outside the game's list
    after[at + 0x2E] = kBoardNoCar;
    const auto out = board_carry_side(before, {}, after, [](int p) { return p == 0 ? 0xA0ull : 0xA1ull; });
    CHECK(out.size() == 2 && out[0] == (BoardSide{at, 0, 0xA1ull}) && out[1] == (BoardSide{at, 1, 0xA0ull}));
}

TEST(a_replay_plays_with_boards_only_when_recorded_with_them) {
    CHECK(boards_on(false, nullptr));          // a live run
    CHECK(boards_on(true, "1"));               // recorded with boards
    CHECK(!boards_on(true, nullptr));          // an older recording: none (as it was recorded)
    CHECK(!boards_on(true, "") && !boards_on(true, "0") && !boards_on(true, "12"));
}

TEST(the_records_page_titles_and_order) {
    CHECK(board_title("options-traffic-off-laps-1") == "TRAFFIC OFF LAPS 1");
    CHECK(board_title("options-mirror-wreck-contact") == "MIRROR WRECK CONTACT");
    CHECK(board_title("options-trafficcars") == "TRAFFIC CARS" && board_title("options-extracars") == "EXTRA CARS");
    CHECK(board_title("options-trafficcheck-extreme") == "TRAFFIC CHECK EXTREME");
    CHECK(board_title("options-overtime") == "OVERTIME" && board_title("") == "");
    const std::vector<std::string> l = board_list({"options-trafficcars.b3rec", "x.txt", "options-mirror.b3rec",
                                                   "options-mirror.b3rec.tmp", "options-a.b3rec.bad", ".b3rec"});
    CHECK(l.size() == 2 && l[0] == "options-mirror" && l[1] == "options-trafficcars");
}

// readfix (N17 / N18): a board's long name shortened on disk; the earlier version's long-named file is left out of the
// list while its short one is there (one board, not two), and the title comes from <name>.name
TEST(long_board_names) {
    std::string word = "options";
    while (word.size() < 200) word += "-traffic-manners-polite-lanes";
    const std::string d = b3replay::records::disk_name(word);
    CHECK(d != word && d.size() <= b3replay::records::kDiskNameMax);
    // both there: the short one only; only the long one (an earlier version's, not seeded yet): it is listed
    const std::vector<std::string> both = board_list({word + ".b3rec", d + ".b3rec", "options-mirror.b3rec", d + ".name"});
    CHECK(both.size() == 2 && std::count(both.begin(), both.end(), d) == 1 && std::count(both.begin(), both.end(), word) == 0);
    const std::vector<std::string> old = board_list({word + ".b3rec", "options-mirror.b3rec"});
    CHECK(old.size() == 2 && std::count(old.begin(), old.end(), word) == 1);
    // the title: the full name from <name>.name; a board without one: its own name
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("b3boards-" + std::to_string(std::rand()));
    std::filesystem::create_directories(dir);
    { std::ofstream f(dir / (d + ".name"), std::ios::binary); f << word << "\n"; }
    CHECK(board_full_name(dir, d) == word);
    CHECK(board_full_name(dir, "options-mirror") == "options-mirror");
    CHECK(board_title(board_full_name(dir, d)).rfind("TRAFFIC MANNERS", 0) == 0);
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

}  // namespace

TEST_MAIN("records2: a records board")
