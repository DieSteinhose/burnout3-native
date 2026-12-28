// test_slow_notice.cpp -- tools/native/slow_notice.h: the two-player "running slowly" notice's rule, on a made-up clock
#include "slow_notice.h"
#include "test.h"

namespace {
// `seconds` of frames, each `frame_ms` long, of which `wait_ms` waited; `loading` every frame. Returns the notice at the end
bool run(b3native::SlowNotice& n, double& now, double seconds, double frame_ms, double wait_ms, bool loading = false) {
    bool on = false;
    for (double end = now + seconds * 1000.0; now < end;) {
        now += frame_ms;
        on = n.frame(now, wait_ms, loading);
    }
    return on;
}
}  // namespace

TEST(normal_session_never) {   // 59.94 fps, the faster copy waiting most of each frame (two PCs a little apart)
    b3native::SlowNotice n;
    double now = 0;
    CHECK(!run(n, now, 60, 1000.0 / 59.94, 12.0));
    CHECK(!run(n, now, 60, 1000.0 / 56.9, 15.0));   // (the other at 95 %)
}

TEST(crawling_peer_after_about_5_s) {   // the other at 4 frames a second: this copy waits ~240 ms a frame
    b3native::SlowNotice n;
    double now = 0;
    CHECK(!run(n, now, 4.5, 250.0, 240.0));   // (not 5 s yet)
    CHECK(run(n, now, 1.0, 250.0, 240.0));
    CHECK(run(n, now, 30, 250.0, 240.0));      // (stays on)
    CHECK(!run(n, now, 6, 1000.0 / 59.94, 8.0));   // (the other recovered: off within the window)
}

TEST(own_slowness_not_shown) {   // this copy itself slow (it waits for nobody): never
    b3native::SlowNotice n;
    double now = 0;
    CHECK(!run(n, now, 20, 250.0, 0.0));
}

TEST(not_during_a_load) {
    b3native::SlowNotice n;
    double now = 0;
    CHECK(!run(n, now, 20, 250.0, 240.0, true));   // (a slow load on the other side)
    CHECK(!run(n, now, 3, 250.0, 240.0));           // (just after it: the window starts again)
    CHECK(run(n, now, 3, 250.0, 240.0));
}

TEST(moderately_slow_not_shown) {   // the session at 45 fps: slower, not slow motion
    b3native::SlowNotice n;
    double now = 0;
    CHECK(!run(n, now, 20, 1000.0 / 45.0, 15.0));
}

// slowfix: one long wait is a stall, not slowness -- a frame counts at most kFrameCapMs
TEST(one_long_stall_never) {
    b3native::SlowNotice n;
    double now = 0;
    CHECK(!run(n, now, 2, 1000.0 / 59.94, 8.0));
    now += 3000.0;                               // one frame that waited 3 s for the other
    CHECK(!n.frame(now, 3000.0, false));
    CHECK(!run(n, now, 2.9, 1000.0 / 59.94, 8.0));   // (inside the same 5 s of real time: still normal)
    CHECK(!run(n, now, 10, 1000.0 / 59.94, 8.0));
}

TEST(steady_20_fps_with_waits_shown) {   // the other at 20 frames a second: this copy waits 35 ms of each 50
    b3native::SlowNotice n;
    double now = 0;
    CHECK(!run(n, now, 4.5, 50.0, 35.0));
    CHECK(run(n, now, 1.0, 50.0, 35.0));
    CHECK(n.on());
}

TEST(a_hitch_then_normal_play) {   // a few stalls and a slow second, then normal: never shown
    b3native::SlowNotice n;
    double now = 0;
    CHECK(!run(n, now, 3, 1000.0 / 59.94, 8.0));
    for (int k = 0; k < 3; ++k) { now += 1500.0; CHECK(!n.frame(now, 1500.0, false)); }
    CHECK(!run(n, now, 1, 100.0, 90.0));        // (a second at 10 fps: not 5 s of it)
    CHECK(!run(n, now, 20, 1000.0 / 59.94, 8.0));
}

TEST(the_session_state_and_a_second_session) {
    b3native::SlowNotice n;
    double now = 0;
    // the stall total: each frame's wait the difference, never below 0
    CHECK(n.waited_from_total(0) == 0);
    CHECK(n.waited_from_total(40) == 40);
    CHECK(n.waited_from_total(100) == 60);
    CHECK(n.waited_from_total(90) == 0);        // (a total that went back: nothing, not a negative wait)
    // the notice on, faded in; the session ends while it is up
    CHECK(run(n, now, 6, 250.0, 240.0));
    int shown = 0;
    for (int k = 0; k < 10; ++k) shown = n.fade();
    CHECK(shown == 255 && n.shown());
    // a second session in the same run: its peer's total starts at 0 again
    n.start();
    CHECK(!n.on() && !n.shown());
    CHECK(n.waited_from_total(0) == 0 && n.waited_from_total(12) == 12);
    CHECK(!run(n, now, 2, 250.0, 240.0));       // (its own 5 s first: nothing carried over)
    CHECK(!run(n, now, 2, 1000.0 / 59.94, 8.0));
    CHECK(!n.shown() && n.fade() == 0);
    // the fade: in by kFadeStep a frame, out the same way
    CHECK(run(n, now, 6, 250.0, 240.0));
    CHECK(n.fade() == b3native::SlowNotice::kFadeStep);
    CHECK(!run(n, now, 6, 1000.0 / 59.94, 8.0));
    CHECK(n.fade() == 0 && !n.shown());
}

TEST_MAIN("slow_notice: the two-player \"running slowly\" notice (tools/native/slow_notice.h)")
