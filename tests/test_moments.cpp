// tools/native/moments.h (batch B 6.2): scripted events tied to the game's moments -- the reference timeline, an event's
// anchor and its time in this run, drift reported, and every way a run must fail loudly (a moment out of order, an extra
// moment, a moment that comes while an earlier event still waits, an event whose moment never came).
#include "moments.h"
#include "test.h"

#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace b3native::moments;
[[noreturn]] void thrower(const std::string& m) { throw std::runtime_error(m); }
std::vector<Moment> ref3() {
    std::vector<Moment> r;
    const bool ok = parse("# b3moments 1\n100 40 page=00000000\n\n500 240 page=0055AA00\n900 440 page=00123400\n", r);
    if (!ok) throw std::runtime_error("parse");
    return r;
}
}  // namespace

TEST(parse_timeline) {
    std::vector<Moment> r;
    CHECK(parse("# c\n1 0 a\n2 1 b\n", r) && r.size() == 2 && r[1].name == "b" && r[1].vblank == 2 && r[1].poll == 1);
    std::vector<Moment> bad;
    std::string why;
    CHECK(!parse("1 0 a\nx y\n", bad, &why) && why.find("line 2") != std::string::npos);
    std::vector<Moment> back;
    CHECK(!parse("5 5 a\n4 6 b\n", back, &why) && why.find("before") != std::string::npos);   // (time goes forward)
}

TEST(anchor_is_the_last_moment_strictly_before) {
    Anchors a(ref3(), thrower);
    CHECK(a.anchor_of(50, Unit::kVblank) == -1);    // before every moment: from the boot
    CHECK(a.anchor_of(100, Unit::kVblank) == -1);   // on a moment's own VBlank: the one before it
    CHECK(a.anchor_of(101, Unit::kVblank) == 0);
    CHECK(a.anchor_of(500, Unit::kVblank) == 0);
    CHECK(a.anchor_of(501, Unit::kVblank) == 1);
    CHECK(a.anchor_of(5000, Unit::kVblank) == 2);
    CHECK(a.anchor_of(241, Unit::kPoll) == 1);      // shots by poll
}

TEST(identity_on_the_reference_build) {
    Anchors a(ref3(), thrower);
    std::uint64_t t = 0;
    CHECK(a.resolve(50, Unit::kVblank, t) && t == 50);   // from the boot: as written
    CHECK(!a.resolve(150, Unit::kVblank, t));            // its moment has not come
    a.on_moment("page=00000000", 100, 40, {});
    CHECK(a.resolve(150, Unit::kVblank, t) && t == 150);
    a.on_moment("page=0055AA00", 500, 240, {{500, Unit::kVblank}});   // an event on the moment's own VBlank: allowed (due now)
    a.on_moment("page=00123400", 900, 440, {});
    CHECK(a.resolve(1200, Unit::kVblank, t) && t == 1200 && a.resolve(445, Unit::kPoll, t) && t == 445);
    CHECK(a.drifted() == 0);
    CHECK(a.finish({}) == "moments: 3 of 3 reference moments seen, 0 drifted");
}

TEST(drift_moves_the_events_and_is_reported) {
    Anchors a(ref3(), thrower);
    a.on_moment("page=00000000", 100, 40, {});
    a.on_moment("page=0055AA00", 380, 180, {});   // 120 VBlanks / 60 polls early (a save made instant)
    std::uint64_t t = 0;
    CHECK(a.resolve(600, Unit::kVblank, t) && t == 480);   // 100 after the moment, as in the reference
    CHECK(a.resolve(250, Unit::kPoll, t) && t == 190);
    CHECK(a.drifted() == 1 && a.drift_lines().size() == 1 && a.drift_lines()[0].find("-120") != std::string::npos);
}

TEST(fails_loudly) {
    {   // another moment than the reference's next
        Anchors a(ref3(), thrower);
        a.on_moment("page=00000000", 100, 40, {});
        CHECK_THROWS(a.on_moment("page=0BADBAD0", 500, 240, {}));
    }
    {   // a moment past the reference's last
        Anchors a(ref3(), thrower);
        a.on_moment("page=00000000", 100, 40, {});
        a.on_moment("page=0055AA00", 500, 240, {});
        a.on_moment("page=00123400", 900, 440, {});
        CHECK_THROWS(a.on_moment("page=00000000", 950, 460, {}));
    }
    {   // the next moment comes while an event the reference had before it is still due in an earlier VBlank
        Anchors a(ref3(), thrower);
        a.on_moment("page=00000000", 100, 40, {});
        CHECK_THROWS(a.on_moment("page=0055AA00", 300, 140, {{450, Unit::kVblank}}));   // (450 due at 450, the moment at 300)
    }
    {   // the run ends with an event whose moment never came
        Anchors a(ref3(), thrower);
        a.on_moment("page=00000000", 100, 40, {});
        CHECK_THROWS(a.finish({{700, Unit::kVblank}}));
    }
    {   // a shot (poll) the same
        Anchors a(ref3(), thrower);
        a.on_moment("page=00000000", 100, 40, {});
        CHECK_THROWS(a.finish({{300, Unit::kPoll}}));
    }
}

// B3NATIVE_MOMENTS_REBASE (re-recording a timeline): a departure is noted, not failed; later events keep the last
// matched moment's shift, and an event whose moment never came does not fail the end
TEST(rebase_keeps_the_last_shift) {
    Anchors a(ref3(), thrower);
    a.set_rebase(true);
    a.on_moment("page=00000000", 110, 45, {});   // #1 matched, +10 VBlanks / +5 polls
    std::uint64_t t = 0;
    CHECK(!a.resolve(600, Unit::kVblank, t));     // (its moment #2 still to come)
    a.on_moment("page=00999900", 300, 140, {});  // not the reference's #2: departs after #1
    CHECK(a.departed() && a.seen() == 1);
    CHECK(a.resolve(600, Unit::kVblank, t) && t == 610);   // #2's event, with #1's shift
    CHECK(a.resolve(1000, Unit::kVblank, t) && t == 1010);
    CHECK(a.resolve(300, Unit::kPoll, t) && t == 305);
    a.on_moment("page=0055AA00", 520, 250, {});  // (nothing matched after the departure)
    CHECK(a.seen() == 1);
    CHECK(a.finish({{1000, Unit::kVblank}}).find("1 of 3") != std::string::npos);   // no failure
    Anchors strict(ref3(), thrower);              // without it the same departure fails
    strict.on_moment("page=00000000", 110, 45, {});
    bool threw = false;
    try { strict.on_moment("page=00999900", 300, 140, {}); } catch (const std::exception&) { threw = true; }
    CHECK(threw && !strict.departed());
}

// B3NATIVE_MOMENTS_OPEN_END (race_check, a Crash test stage: the crash timeline cut after the race shots): the run's
// moments after the reference's last pass, and events after it keep its shift; without the switch the same run fails;
// a moment out of order before the reference's end fails either way
TEST(open_end_takes_the_moments_after_the_last) {
    Anchors a(ref3(), thrower);
    a.set_open_end(true);
    a.on_moment("page=00000000", 110, 45, {});
    a.on_moment("page=0055AA00", 520, 250, {});
    a.on_moment("page=00123400", 930, 455, {});   // the reference's last (#3): +30 VBlanks / +15 polls
    a.on_moment("page=0BADBAD0", 990, 480, {});   // after the last: another junction's results pages
    a.on_moment("page=00000000", 1200, 580, {});
    std::uint64_t t = 0;
    CHECK(a.resolve(1000, Unit::kVblank, t) && t == 1030);   // an event after the last: the last moment's shift
    CHECK(a.resolve(500, Unit::kPoll, t) && t == 515);
    CHECK(a.finish({{1000, Unit::kVblank}}).find("3 of 3") != std::string::npos);   // no failure
    Anchors strict(ref3(), thrower);              // without the switch: the moment after the last fails
    strict.on_moment("page=00000000", 110, 45, {});
    strict.on_moment("page=0055AA00", 520, 250, {});
    strict.on_moment("page=00123400", 930, 455, {});
    CHECK_THROWS(strict.on_moment("page=0BADBAD0", 990, 480, {}));
    Anchors early(ref3(), thrower);               // with it: out of order before the reference's end still fails
    early.set_open_end(true);
    early.on_moment("page=00000000", 110, 45, {});
    CHECK_THROWS(early.on_moment("page=0BADBAD0", 300, 140, {}));
    Anchors waiting(ref3(), thrower);             // ... and so does a moment ahead of an event the reference had before it
    waiting.set_open_end(true);
    waiting.on_moment("page=00000000", 100, 40, {});
    CHECK_THROWS(waiting.on_moment("page=0055AA00", 300, 140, {{450, Unit::kVblank}}));
}

TEST_MAIN("scripted events on the game's moments (tools/native/moments.h)")
