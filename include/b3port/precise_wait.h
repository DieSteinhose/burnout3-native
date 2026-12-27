// precise_wait.h -- audit25 (architecture audit §2.5): the pacer's wait for a VBlank's wall-clock time on Windows.
//
// Windows' plain sleeps end on the scheduler's tick (1 ms with timeBeginPeriod(1), else 15.6 ms), so up to 1.5.x the
// pacer slept to 2 ms before the time and spun on yield() for the rest (mac5: the car shook in a race when the VBlanks
// came in bursts): up to 2 ms of a core busy each VBlank. Here the wait sleeps on a high-resolution waitable timer
// (CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, Windows 10 1803 and later: the one the sampler already uses) to a short margin
// before the time, and yields only that margin. Where the timer cannot be made (older Windows): the old wait.
//   B3_PACE_TIMER=0          the old wait (sleep to 2 ms before, then yield): before / after measurements
//   B3_PACE_SPIN_US=<n>      the margin yielded at the end (default 500 us; 0..2000)
//   B3_PACE_STATS=1          a line every 600 waits: how late they woke (p50 / p99 / max), the time yielded and the
//                            process's CPU use over them (% of a core, all threads)
// Elsewhere (Linux, macOS) sleep_until is already precise: the caller sleeps as before.
#ifndef B3PORT_PRECISE_WAIT_H
#define B3PORT_PRECISE_WAIT_H

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <ctime>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace b3port {

class PreciseWait {
public:
    using clock = std::chrono::steady_clock;

    PreciseWait() {
        const char* t = std::getenv("B3_PACE_TIMER");
        use_timer_ = !(t && t[0] == '0' && !t[1]);
        if (const char* s = std::getenv("B3_PACE_SPIN_US")) {
            const long us = std::strtol(s, nullptr, 10);
            if (us >= 0 && us <= 2000) margin_ = std::chrono::microseconds(us);
        }
#ifdef _WIN32
        if (use_timer_)
            timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
#endif
    }
    ~PreciseWait() {
#ifdef _WIN32
        if (timer_) CloseHandle(timer_);
#endif
    }
    PreciseWait(const PreciseWait&) = delete;
    PreciseWait& operator=(const PreciseWait&) = delete;

    // true: the high-resolution timer is in use (else the old wait)
    bool timer() const {
#ifdef _WIN32
        return timer_ != nullptr;
#else
        return false;
#endif
    }

    // B3_PACE_STATS=1: every 600 waits, one line: how late the waits woke (p50 / p99 / max, us) and the time yielded (avg, us)
    void until(clock::time_point due) {
        const bool stats = stats_on();
        clock::time_point spun{};
#ifdef _WIN32
        if (timer_) {
            const auto left = due - margin_ - clock::now();
            if (left > std::chrono::microseconds(100)) {
                LARGE_INTEGER rel;
                rel.QuadPart = -std::chrono::duration_cast<std::chrono::nanoseconds>(left).count() / 100;   // relative, 100 ns
                if (SetWaitableTimer(timer_, &rel, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer_, INFINITE);
                else std::this_thread::sleep_until(due - std::chrono::milliseconds(2));
            }
        } else if (due - clock::now() > std::chrono::milliseconds(2)) {
            std::this_thread::sleep_until(due - std::chrono::milliseconds(2));
        }
        if (stats) spun = clock::now();
        while (clock::now() < due) std::this_thread::yield();
#else
        std::this_thread::sleep_until(due);
        if (stats) spun = clock::now();
#endif
        if (stats) note(due, spun);
    }

private:
    static bool stats_on() {
        static const bool on = [] { const char* e = std::getenv("B3_PACE_STATS"); return e && e[0] == '1'; }();
        return on;
    }
    void note(clock::time_point due, clock::time_point spun) {
        const auto now = clock::now();
        if (n_ == 0) {   // (the window's start: the process's CPU time and the clock)
            t0_ = now;
            cpu0_ = cpu_ms();
        }
        late_[n_] = static_cast<long>(std::chrono::duration_cast<std::chrono::microseconds>(now - due).count());
        if (spun < due) spin_us_ += std::chrono::duration_cast<std::chrono::microseconds>(now - spun).count();   // (the yield loop)
        if (++n_ < kWindow) return;
        std::sort(late_, late_ + kWindow);
        const double wall = std::chrono::duration<double, std::milli>(now - t0_).count(), cpu = cpu_ms() - cpu0_;
        std::fprintf(stderr, "[pace] %s: %d waits woke late by p50 %ld us, p99 %ld us, max %ld us; yielded avg %lld us; the process %.0f%% of a core\n",
#ifdef _WIN32
                     timer() ? "high-resolution timer" : "sleep + yield",
#else
                     "sleep_until",
#endif
                     kWindow, late_[kWindow / 2], late_[kWindow * 99 / 100],
                     late_[kWindow - 1], static_cast<long long>(spin_us_ / kWindow), wall > 0 && cpu >= 0 ? 100.0 * cpu / wall : -1.0);
        n_ = 0;
        spin_us_ = 0;
    }
    static double cpu_ms() {   // the process's CPU time, all threads (-1: unknown)
#ifdef _WIN32
        FILETIME c, e, k, u;
        if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return -1;
        auto ms = [](FILETIME f) { return (double(f.dwHighDateTime) * 4294967296.0 + f.dwLowDateTime) / 10000.0; };
        return ms(k) + ms(u);
#else
        timespec t{};
        if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t) != 0) return -1;
        return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
#endif
    }
    clock::time_point t0_{};
    double cpu0_ = 0;
    static constexpr int kWindow = 600;
    long late_[kWindow] = {};
    int n_ = 0;
    long long spin_us_ = 0;
    bool use_timer_ = true;
    clock::duration margin_ = std::chrono::microseconds(500);
#ifdef _WIN32
    HANDLE timer_ = nullptr;
#endif
};

}  // namespace b3port

#endif
