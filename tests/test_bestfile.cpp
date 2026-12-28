// test_bestfile.cpp -- src/b3replay/bestfile.h and the best-lap / best-time saves (ghost.cpp, speedrun.cpp): a file that
// cannot be read now is told from a missing one, a damaged one is kept beside under another name (never over one),
// and a save that fails leaves the old file as it was
#include "bestfile.h"
#include "ghost.h"
#include "speedrun.h"
#include "test.h"

#include <chrono>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace b3replay;

namespace {
fs::path scratch() {
    const fs::path d = fs::temp_directory_path() / ("b3bestfile_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(d);
    return d;
}
void put(const fs::path& p, const std::string& s) { std::ofstream f(p, std::ios::binary); f << s; }
std::string get(const fs::path& p) { std::ifstream f(p, std::ios::binary); return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); }
}  // namespace

TEST(read_tells_missing_from_held) {
    const fs::path d = scratch();
    std::string out;
    CHECK(bestfile::read((d / "none.b3best").string(), out) == bestfile::Old::kNone);
    put(d / "a.b3best", "abc");
    CHECK(bestfile::read((d / "a.b3best").string(), out) == bestfile::Old::kRead && out == "abc");
    fs::create_directories(d / "b.b3best");   // (something there that does not read: not "none")
    CHECK(bestfile::read((d / "b.b3best").string(), out) == bestfile::Old::kHeld);
    std::error_code ec;
    fs::remove_all(d, ec);
}

TEST(set_aside_never_over_another) {
    const fs::path d = scratch();
    const std::string p = (d / "x.b3ghost").string();
    put(p, "one");
    std::string where;
    CHECK(bestfile::set_aside(p, &where) && where == p + ".unread" && !fs::exists(p) && get(where) == "one");
    put(p, "two");
    CHECK(bestfile::set_aside(p, &where) && where == p + ".unread2" && get(p + ".unread") == "one" && get(where) == "two");
    CHECK(!bestfile::set_aside((d / "none").string(), &where));   // (nothing there: nothing moved)
    std::error_code ec;
    fs::remove_all(d, ec);
}

TEST(failed_save_keeps_the_old_best) {
    const fs::path d = scratch();
    speedrun::Best b;
    b.key = "RACE US/C1_V1 COMP/CAR1.BGV 3";
    b.time = 100;
    b.best_lap = 30;
    const std::string p = (d / "best.b3best").string();
    CHECK(speedrun::save(p, b));
    const std::string before = get(p);
    fs::create_directories(p + ".tmp");   // (its .tmp cannot be written: the save fails)
    speedrun::Best faster = b;
    faster.time = 90;
    CHECK(!speedrun::save(p, faster));
    CHECK(get(p) == before);
    speedrun::Best back;
    CHECK(speedrun::load(p, back) && back.time == 100);
    fs::remove_all(p + ".tmp");
    CHECK(speedrun::save(p, faster) && speedrun::load(p, back) && back.time == 90 && !fs::exists(p + ".tmp"));
    std::error_code ec;
    fs::remove_all(d, ec);
}

TEST(set_aside_all_names_taken_lets_the_oldest_go) {
    const fs::path d = scratch();
    const std::string p = (d / "x.b3best").string();
    const auto now = fs::file_time_type::clock::now();
    for (int k = 1; k <= 99; ++k) {
        const std::string n = p + ".unread" + (k == 1 ? std::string() : std::to_string(k));
        put(n, "old" + std::to_string(k));
        fs::last_write_time(n, now - std::chrono::hours(k == 40 ? 500 : k));   // (the 40th the oldest)
    }
    put(p, "new");
    std::string where;
    CHECK(bestfile::set_aside(p, &where) && where == p + ".unread40" && get(where) == "new" && !fs::exists(p));
    CHECK(get(p + ".unread") == "old1" && get(p + ".unread99") == "old99");   // (the others kept)
    std::error_code ec;
    fs::remove_all(d, ec);
}

TEST_MAIN("best-lap / best-time files (src/b3replay/bestfile.h)")
