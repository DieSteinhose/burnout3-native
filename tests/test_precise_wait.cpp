// audit25 (architecture audit §2.5): b3port/precise_wait.h -- the pacer's wait never returns before its time, a time
// already past returns at once, and B3_PACE_TIMER=0 / B3_PACE_SPIN_US are read (the timer itself: Windows only; here
// sleep_until).
#include "test.h"

#include "b3port/precise_wait.h"

#include <chrono>
#include <cstdlib>

using clk = b3port::PreciseWait::clock;

TEST(never_early) {
    b3port::PreciseWait w;
    for (int i = 0; i < 20; ++i) {
        const auto due = clk::now() + std::chrono::microseconds(2000 + 397 * i);
        w.until(due);
        CHECK(clk::now() >= due);
    }
}

TEST(past_time_at_once) {
    b3port::PreciseWait w;
    const auto t0 = clk::now();
    w.until(t0 - std::chrono::milliseconds(5));
    CHECK(clk::now() - t0 < std::chrono::milliseconds(5));
}

TEST(old_wait_by_env) {
    setenv("B3_PACE_TIMER", "0", 1);
    setenv("B3_PACE_SPIN_US", "9999", 1);   // (out of range: the default margin)
    b3port::PreciseWait w;
    CHECK(!w.timer());   // (never on Linux; on Windows B3_PACE_TIMER=0 keeps the old wait)
    const auto due = clk::now() + std::chrono::milliseconds(3);
    w.until(due);
    CHECK(clk::now() >= due);
    unsetenv("B3_PACE_TIMER");
    unsetenv("B3_PACE_SPIN_US");
}

TEST_MAIN("test_precise_wait: the pacer's wait (audit25)")
