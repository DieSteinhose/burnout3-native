// test_event_keys.cpp -- tools/native/event_keys.h (B3NATIVE_KEYS_ON, checks only): groups in order, each armed once the one
// before pressed its keys; '+' gaps; the n-th time of a moment; file= moments; keys held down and let go.
#include "event_keys.h"
#include "test.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {
struct Log { std::vector<std::string> v; void operator()(int k, bool d) { v.push_back(std::to_string(k) + (d ? "d" : "u")); } };
// run VBlanks [from, to): presses logged as "<vblank>:<key><d|u>"
void run(b3native::EventKeys& e, std::uint64_t from, std::uint64_t to, std::vector<std::string>* out) {
    for (std::uint64_t v = from; v < to; ++v)
        e.frame(v, [&](int k, bool d) { out->push_back(std::to_string(v) + ":" + std::to_string(k) + (d ? "d" : "u")); });
}
}  // namespace

TEST(a_group_waits_for_its_moment_and_chains_gaps) {
    b3native::EventKeys e;
    CHECK(e.parse("hub:10:81,+50:81,+100:29"));
    std::vector<std::string> out;
    run(e, 0, 100, &out);
    CHECK(out.empty());
    e.event("room", 100);   // (not its moment)
    e.event("hub", 100);
    run(e, 100, 400, &out);
    const std::vector<std::string> want = {"110:81d", "116:81u", "160:81d", "166:81u", "260:29d", "266:29u"};
    CHECK(out == want);
}

TEST(the_next_group_is_armed_only_after_the_last_press) {
    b3native::EventKeys e;
    CHECK(e.parse("hub:20:27,options:5:6"));
    std::vector<std::string> out;
    e.event("hub", 0);
    e.event("options", 5);    // (before the X was pressed: not this group's yet)
    run(e, 0, 30, &out);
    e.event("options", 30);
    run(e, 30, 60, &out);
    const std::vector<std::string> want = {"20:27d", "26:27u", "35:6d", "41:6u"};
    CHECK(out == want);
}

TEST(the_nth_time_and_held_keys) {
    b3native::EventKeys e;
    CHECK(e.parse("room#2:0:224:1,+20:25,+80:224:0"));
    std::vector<std::string> out;
    e.event("room", 10);
    run(e, 10, 50, &out);
    CHECK(out.empty());
    e.event("room", 50);
    run(e, 50, 200, &out);
    const std::vector<std::string> want = {"50:224d", "70:25d", "76:25u", "150:224u"};
    CHECK(out == want);
}

TEST(a_file_moment) {
    const std::string f = std::string(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "build") + "/test_event_keys.flag";
    std::remove(f.c_str());
    b3native::EventKeys e;
    CHECK(e.parse("file=" + f + ":30:40"));
    std::vector<std::string> out;
    run(e, 0, 100, &out);
    CHECK(out.empty());
    if (FILE* h = std::fopen(f.c_str(), "w")) std::fclose(h);
    run(e, 100, 300, &out);
    std::remove(f.c_str());
    CHECK(out.size() == 2);
    CHECK(!out.empty() && out[0].find(":40d") != std::string::npos);
}

TEST(bad_items_are_refused) {
    b3native::EventKeys e;
    std::string err;
    CHECK(!e.parse("+10:29", &err));   // (a gap with no group)
    CHECK(!err.empty());
    CHECK(!e.parse("hub:10", &err));
    CHECK(e.parse("car-select:60:29,message:30:29,car-select:60:29"));
}
TEST_MAIN("B3NATIVE_KEYS_ON: a step's presses on named moments")

// the hand set: a typed character (T<c>) -- a keyboard's text, as the OS makes it from a key: one press, no release,
// its key the character negated; the group after it armed as after any press
TEST(a_typed_character_is_one_press_of_its_negated_character) {
    b3native::EventKeys e;
    CHECK(e.parse("keypad:10:TA,+20:T4,+20:42,hub:5:81"));
    std::vector<std::string> out;
    e.event("keypad", 0);
    run(e, 0, 100, &out);
    const std::vector<std::string> want = {"10:-65d", "30:-52d", "50:42d", "56:42u"};
    CHECK(out == want);
    e.event("hub", 100);
    run(e, 100, 120, &out);
    CHECK(out.size() == 6 && out[4] == "105:81d");
}
