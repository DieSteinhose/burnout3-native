// test_state_digest.cpp -- the behaviour golden's game-state digest (tools/native/state_digest.h) over a fake guest RAM:
// a line per race frame, each item's hash moving with its own bytes only, pointers not counted.
#include "state_digest.h"
#include "test.h"
#include <cstring>
#include <vector>

using namespace b3native::state_digest;

namespace {
struct Ram {
    std::vector<std::uint8_t> m = std::vector<std::uint8_t>(kRamEnd, 0);
    Read reader() {
        return [this](std::uint32_t a, void* out, std::uint32_t n) {
            if (a >= m.size() || n > m.size() - a) return false;
            std::memcpy(out, m.data() + a, n);
            return true;
        };
    }
    void put32(std::uint32_t a, std::uint32_t v) { std::memcpy(m.data() + a, &v, 4); }
    void putf(std::uint32_t a, float v) { std::memcpy(m.data() + a, &v, 4); }
};
std::string field(const std::string& line, const std::string& name) {
    const std::size_t at = line.find(" " + name + "=");
    return at == std::string::npos ? std::string() : line.substr(at + name.size() + 2, 16);
}
// a race with two cars: their objects at 0x01000000 and 0x01010000, slots filled
void race(Ram& r) {
    r.put32(kWorld + 0x12AD1Cu, 2);
    r.put32(race_car_slot(0), 0x01000000u);
    r.put32(race_car_slot(1), 0x01010000u);
    r.putf(0x01000000u + 0x30, 100.f);   // (car 0's position)
}
}  // namespace

// a line per game tick, keyed by the digest's own count: "s<segment> t<tick>" between races, "r<race> t<tick>" in one (a
// race begins when the race-car count becomes non-zero, ends when it is zero again); the next tick's key for a sound request
TEST(a_line_per_tick_keyed_by_race) {
    Ram r;
    TickSampler s;
    CHECK(s.next_key() == "s1 t0");
    CHECK(s.tick(r.reader(), 100).rfind("s1 t0 v100 all=", 0) == 0);
    CHECK(s.tick(r.reader(), 101).rfind("s1 t1 v101 ", 0) == 0);
    CHECK(s.next_key() == "s1 t2");
    race(r);   // (two cars: the race begins)
    std::string line = s.tick(r.reader(), 102);
    CHECK(line.rfind("r1 t0 v102 ", 0) == 0 && s.racing() && s.race() == 1 && s.ticks() == 0);
    for (const char* n : {"random", "timer", "worldtime", "game", "cars", "traffic", "crashed", "camera", "crashmode", "flow"}) CHECK(field(line, n).size() == 16);
    CHECK(s.tick(r.reader(), 104).rfind("r1 t1 ", 0) == 0);   // (two VBlanks later: still the next tick)
    r.put32(kWorld + 0x12AD1Cu, 0);   // (the race over)
    CHECK(s.tick(r.reader(), 105).rfind("s2 t0 ", 0) == 0);
    race(r);
    CHECK(s.tick(r.reader(), 106).rfind("r2 t0 ", 0) == 0);
}

// each item moves with its own bytes only; the VBlank is not in any hash
TEST(items_move_with_their_own_bytes) {
    Ram r;
    race(r);
    const Read rd = r.reader();
    const std::string a = state_line(rd, "r1 t5", 100), b = state_line(rd, "r1 t5", 999);
    CHECK(field(a, "all") == field(b, "all"));
    r.putf(0x01000000u + 0x30, 100.5f);   // car 0 moved
    const std::string c = state_line(rd, "r1 t5", 100);
    CHECK(field(c, "cars") != field(a, "cars") && field(c, "traffic") == field(a, "traffic") && field(c, "all") != field(a, "all"));
    r.put32(kRandom, 0x12345678u);        // the random numbers moved
    const std::string d = state_line(rd, "r1 t5", 100);
    CHECK(field(d, "random") != field(c, "random") && field(d, "cars") == field(c, "cars"));
    // a traffic vehicle becomes active: its matrix counts from then
    const std::uint32_t tv = kWorld + 0x4DE0u + 0x127D0u + 0x180u * 3;
    r.putf(tv + 0x70 + 0x30, 7.f);
    CHECK(field(state_line(rd, "r1 t5", 100), "traffic") == field(d, "traffic"));   // (inactive: its matrix not read)
    r.m[tv + 0x174] = 1;
    CHECK(field(state_line(rd, "r1 t5", 100), "traffic") != field(d, "traffic"));
}

// pointers are not behaviour, but only the fields the decomp names are taken as pointers (review): a named one
// (the race car's +0x1918) is not counted; a value that merely looks like an address -- a Crash mode dollar total of
// 6,636,320, a score -- is; a car object moved elsewhere in memory, the same contents, the same digest
TEST(named_pointers_only) {
    Ram r;
    race(r);
    const Read rd = r.reader();
    const std::string a = state_line(rd, "r1 t1", 1);
    r.put32(0x01000000u + 0x1918, 0x00654320u);           // (a named pointer: not counted)
    CHECK(field(state_line(rd, "r1 t1", 1), "cars") == field(a, "cars"));
    r.put32(0x01000000u + 0x10C0 + 0x40, 0x00654320u);    // (a score of 6,636,320 in car 0's CB3Score: counted)
    const std::string b = state_line(rd, "r1 t1", 1);
    CHECK(field(b, "cars") != field(a, "cars"));
    r.put32(kWorld + 0x125B40u + 0x100, 0x00200000u);     // (a Crash mode total of $2,097,152: counted)
    CHECK(field(state_line(rd, "r1 t1", 1), "crashmode") != field(b, "crashmode"));
    r.put32(kWorld + 0x125B40u + 0x100, 0);
    r.put32(kWorld + 0x125B40u + 0x56C, 0x00700000u);     // (CB3GameData's +0x56C pointer: not counted)
    CHECK(field(state_line(rd, "r1 t1", 1), "crashmode") == field(b, "crashmode"));
    // car 0's object copied to another address, its slot pointing there: the same digest
    std::memcpy(r.m.data() + 0x01020000u, r.m.data() + 0x01000000u, 0x27D0);
    r.put32(race_car_slot(0), 0x01020000u);
    CHECK(field(state_line(rd, "r1 t1", 1), "cars") == field(b, "cars"));
}

// (e) the flow item: the current stage's, its logic's and the menu page's types (their vtables) and the message box -- a
// page of another type changes it, the same type at another address does not
TEST(flow_by_type_not_address) {
    Ram r;
    const Read rd = r.reader();
    r.put32(kGame + 0x8u, 0x01100000u);        // the stage object
    r.put32(0x01100000u, 0x004D0000u);         // (its vtable)
    r.put32(0x01100000u + 0x1B4, 0x01110000u); // its logic
    r.put32(0x01110000u, 0x004D1000u);
    r.put32(kMenuCurrentPage, 0x01120000u);    // the current page
    r.put32(0x01120000u, 0x004D2000u);
    const std::string a = state_line(rd, "s1 t0", 1);
    r.put32(0x01130000u, 0x004D2000u);         // another page object of the same type, current now
    r.put32(kMenuCurrentPage, 0x01130000u);
    CHECK(field(state_line(rd, "s1 t0", 1), "flow") == field(a, "flow"));
    r.put32(0x01130000u, 0x004D3000u);         // a page of another type
    const std::string b = state_line(rd, "s1 t0", 1);
    CHECK(field(b, "flow") != field(a, "flow"));
    r.m[kMessageShown] = 1;                    // a message box
    CHECK(field(state_line(rd, "s1 t0", 1), "flow") != field(b, "flow"));
}

TEST_MAIN("the behaviour golden's state digest (tools/native/state_digest.h)")
