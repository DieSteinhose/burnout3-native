// remotecar (netcode plan step 5): include/b3live/remote_smooth.h -- the remote cars' drawn smoothing
#include "test.h"

#include "b3live/remote_smooth.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using b3live::Pose34;
using b3live::RemoteSmooth;

namespace {
constexpr std::uint32_t kCar = 0x0065D930u;
Pose34 at(double x, double y = 0, double z = 0) { Pose34 p; p.r[3][0] = x; p.r[3][1] = y; p.r[3][2] = z; return p; }
// the poses of x(t) as shown, tick by tick (tick t fed, then tick t - 1 shown) and, `sub` per tick, between them (the
// game's path drawn straight between its ticks, as the renderer does)
void run(const std::vector<double>& x, std::vector<double>& shown, RemoteSmooth& s, int sub = 1) {
    shown.clear();
    for (std::size_t t = 0; t < x.size(); ++t) {
        s.tick(kCar, t, at(x[t]));
        if (t < 1) continue;
        for (int q = 0; q < sub; ++q) {
            if (t + 1 >= x.size() && q > 0) break;
            const double f = double(q) / sub, g = x[t - 1] + (x[t] - x[t - 1]) * f;
            Pose34 o;
            shown.push_back(s.shown(kCar, f / 60.0, o) ? o.r[3][0] : g);
        }
    }
}
double max_jump(const std::vector<double>& x) {   // the largest second difference, cm
    double m = 0;
    for (std::size_t i = 2; i < x.size(); ++i) m = std::max(m, std::fabs(x[i] - 2 * x[i - 1] + x[i - 2]) * 100.0);
    return m;
}
}  // namespace

TEST(steady_motion_untouched) {
    RemoteSmooth s(0.15);
    std::vector<double> x, shown;
    for (int t = 0; t < 120; ++t) x.push_back(0.5 * t + 0.0015 * t * t);   // (accelerating: 0.3 cm a tick more each tick)
    run(x, shown, s);
    CHECK(shown == std::vector<double>(x.begin(), x.end() - 1));
}

TEST(the_games_blend_eased) {
    // the game's correction: 60 cm blended in over 10 ticks (6 cm more a tick), the car at 0.5 m a tick
    RemoteSmooth s(0.15);
    std::vector<double> x, shown;
    for (int t = 0; t < 160; ++t) x.push_back(0.5 * t + (t < 30 ? 0.0 : t < 40 ? 0.06 * (t - 29) : 0.6));
    run(x, shown, s);
    std::printf("    blend: raw %.2f cm, shown %.2f cm\n", max_jump(x), max_jump(shown));
    CHECK(max_jump(x) > 5.9 && max_jump(shown) < 1.5);
    CHECK(std::fabs(shown.back() - x[x.size() - 2]) < 1e-3);   // back on the game's pose
}

TEST(a_step_eased) {
    RemoteSmooth s(0.15);
    std::vector<double> x, shown;
    for (int t = 0; t < 160; ++t) x.push_back(0.5 * t + (t >= 30 ? 0.5 : 0.0));
    run(x, shown, s);
    std::printf("    step: raw %.2f cm, shown %.2f cm, end %.5f\n", max_jump(x), max_jump(shown), std::fabs(shown.back() - x[x.size() - 2]));
    CHECK(max_jump(x) > 49.0 && max_jump(shown) < 6.0 && std::fabs(shown.back() - x[x.size() - 2]) < 1e-3);
}

TEST(a_reset_is_not_smoothed) {
    RemoteSmooth s(0.15);
    std::vector<double> x, shown;
    for (int t = 0; t < 40; ++t) x.push_back(0.5 * t + (t >= 20 ? 10.0 : 0.0));
    run(x, shown, s);
    CHECK(shown[20] == x[20] && shown[21] == x[21]);   // (10 m: past the cut, where the game has it)
    // a gap in the ticks starts the car again
    s.tick(kCar, 60, at(99.0));
    Pose34 o;
    CHECK(!s.shown(kCar, 0.0, o));
}

// extrapcap: a stall's catch-up (an 18 m step, the car not crashed: its records' crash flag 0) glided over ~2.5 s, never
// snapped; the same step with the flag set within kCrashHoldS before it (a respawn) cut; the flag not known: cut, as before
void run_crash(const std::vector<double>& x, const std::vector<int>& crash, std::vector<double>& shown, RemoteSmooth& s) {
    shown.clear();
    for (std::size_t t = 0; t < x.size(); ++t) {
        s.tick(kCar, t, at(x[t]), crash[t]);
        if (t < 1) continue;
        Pose34 o;
        shown.push_back(s.shown(kCar, 0.0, o) ? o.r[3][0] : x[t - 1]);
    }
}
TEST(a_stall_glided_a_respawn_cut) {
    std::vector<double> x, shown;
    for (int t = 0; t < 400; ++t) x.push_back(0.5 * t + (t >= 100 ? 18.0 : 0.0));   // (shown[i]: tick i)
    {
        RemoteSmooth s(0.25);
        run_crash(x, std::vector<int>(x.size(), 0), shown, s);
        double worst = 0;   // the most the shown car moves in a tick past the game's own 0.5 m
        for (std::size_t i = 1; i < shown.size(); ++i) worst = std::max(worst, std::fabs(shown[i] - shown[i - 1] - 0.5));
        const double after1s = std::fabs(shown[160] - x[160]), end = std::fabs(shown.back() - x[shown.size() - 1]);
        std::printf("    18 m stall: shown at most %.3f m a tick off the game's speed, %.2f m behind 1 s on, %.4f m at 5 s; glides %llu, cuts %llu\n",
                    worst, after1s, end, static_cast<unsigned long long>(s.counts().glides), static_cast<unsigned long long>(s.counts().cuts));
        CHECK(worst < 0.25 && after1s > 3.0 && end < 0.05 && s.counts().glides == 1 && s.counts().cuts == 0);
    }
    {
        RemoteSmooth s(0.25);
        std::vector<int> crash(x.size(), 0);
        for (int t = 40; t < 95; ++t) crash[std::size_t(t)] = 1;   // crashing, then reset to the track at 100 (flag clear)
        run_crash(x, crash, shown, s);
        CHECK(shown[100] == x[100] && shown[101] == x[101] && s.counts().cuts >= 1 && s.counts().glides == 0);
    }
    {
        RemoteSmooth s(0.25);   // the crash long before (past kCrashHoldS): a stall's catch-up again
        std::vector<int> crash(x.size(), 0);
        for (int t = 0; t < 5; ++t) crash[std::size_t(t)] = 1;
        run_crash(x, crash, shown, s);
        CHECK(shown[100] != x[100] && s.counts().glides == 1);
    }
    {
        RemoteSmooth s(0.25);   // past kGlideMaxM (60 m), no crash: cut as well
        std::vector<double> y;
        for (int t = 0; t < 400; ++t) y.push_back(0.5 * t + (t >= 100 ? 60.0 : 0.0));
        run_crash(y, std::vector<int>(y.size(), 0), shown, s);
        CHECK(shown[100] == y[100] && s.counts().glides == 0 && s.counts().cuts >= 1);
    }
    {
        RemoteSmooth s(0.25);   // not known (-1): cut
        run_crash(x, std::vector<int>(x.size(), -1), shown, s);
        CHECK(shown[100] == x[100] && s.counts().glides == 0);
    }
}

// remotediag (a live test): a car the game simulates (its physics on: `sim` 1) is drawn at the game's pose -- the
// collision body -- however its path bends; and no car's drawn rotation takes the offset (a tilt the game's car has not)
TEST(a_simulated_car_drawn_where_the_game_has_it) {
    RemoteSmooth s(0.25);
    Pose34 shown;
    for (int t = 0; t < 120; ++t) {
        Pose34 g = at(0.5 * t + (t >= 60 ? 1.5 : 0.0));   // (a 1.5 m correction at tick 60)
        s.tick(kCar, std::uint64_t(t), g, 0, 1);
        if (t >= 3) {
            CHECK(s.shown(kCar, 0.0, shown));
            CHECK(std::fabs(shown.r[3][0] - (0.5 * (t - 1) + (t - 1 >= 60 ? 1.5 : 0.0))) < 1e-9);   // (the tick before: the game's)
        }
    }
}
// review: a car simulated (near: its pose changing every tick) and then far (a record each 5 ticks, the game's
// gap in a 5-player race): the record interval is learnt afresh when it goes far -- not 1 from the near ticks -- so the
// far car is dead-reckoned smoothly, no sawtooth of "stalls"
TEST(near_then_far_learns_the_far_gap) {
    RemoteSmooth s(0.25);
    std::vector<double> shown;
    double x = 0;
    for (int t = 0; t < 400; ++t) {
        const bool simulated = t < 100;
        x = 0.5 * t;
        const double held = simulated ? x : 0.5 * double((t / 5) * 5);   // (far: the game stands the car at each record)
        s.tick(kCar, std::uint64_t(t), at(held), 0, simulated ? 1 : 0);
        Pose34 o;
        if (t >= 2 && s.shown(kCar, 0.0, o)) shown.push_back(o.r[3][0]);
    }
    double worst = 0;   // the shown car's jump a tick past 120 (the far part, after its learning): small, steady
    for (std::size_t i = 120; i + 1 < shown.size(); ++i) worst = std::max(worst, std::fabs(shown[i + 1] - shown[i] - 0.5));
    std::printf("    near then far: the far car's steps off its speed at most %.3f m a tick\n", worst);
    CHECK(worst < 0.2);
}
// review: the residual case -- the first far tick's pose changes and a record lands the next tick, so the first interval is
// 1; the intervals of 5 after it look like stalls until 3 in a row relearn the gap from them
TEST(a_wrong_first_gap_relearnt) {
    RemoteSmooth s(0.25);
    std::vector<double> shown;
    for (int t = 0; t < 400; ++t) {
        const bool simulated = t < 100;
        double held;
        if (simulated) held = 0.5 * t;
        else if (t == 100) held = 50.0;                              // (the first far tick: the pose changed)
        else held = 0.5 * double(((t - 1) / 5) * 5 + 1);             // (records at 101, 106, 111, ...: an interval of 1, then 5s)
        s.tick(kCar, std::uint64_t(t), at(held), 0, simulated ? 1 : 0);
        Pose34 o;
        if (t >= 2 && s.shown(kCar, 0.0, o)) shown.push_back(o.r[3][0]);
    }
    double worst = 0;   // past the relearning (3 intervals of 5 and the spring's settling): steady
    for (std::size_t i = 160; i + 1 < shown.size(); ++i) worst = std::max(worst, std::fabs(shown[i + 1] - shown[i] - 0.5));
    std::printf("    a wrong first gap relearnt: the far car's steps off its speed at most %.3f m a tick\n", worst);
    CHECK(worst < 0.05);
}
TEST(no_rotation_offset) {
    RemoteSmooth s(0.25);
    for (int t = 0; t < 80; ++t) {
        Pose34 g = at(0.5 * t);
        if (t >= 40) {   // a pitch kink: the game's car turned 20 degrees about x at tick 40
            const double a = 20.0 / 57.29578;
            g.r[1][1] = std::cos(a); g.r[1][2] = std::sin(a); g.r[2][1] = -std::sin(a); g.r[2][2] = std::cos(a);
        }
        s.tick(kCar, std::uint64_t(t), g, 0, 0);
        Pose34 o;
        if (t >= 42 && s.shown(kCar, 0.0, o)) {
            // the drawn rotation is the game's (the tick before's), not lagging behind it
            const double a = 20.0 / 57.29578;
            CHECK(std::fabs(o.r[1][1] - std::cos(a)) < 1e-6 && std::fabs(o.r[1][2] - std::sin(a)) < 1e-6);
        }
    }
}

TEST(rotation_stays_orthonormal) {
    // a car turning, its heading's rotation corrected by a kink: the shown rows stay unit and at right angles
    RemoteSmooth s(0.15);
    auto yaw = [](double a, double x) { Pose34 p; p.r[0][0] = std::cos(a); p.r[0][2] = -std::sin(a); p.r[2][0] = std::sin(a); p.r[2][2] = std::cos(a); p.r[3][0] = x; return p; };
    for (int t = 0; t < 40; ++t) {
        const double a = 0.02 * t + (t >= 20 ? 0.2 : 0.0), x = 0.5 * t + (t >= 20 ? 0.3 : 0.0);
        const Pose34 m = yaw(a, x);
        s.tick(kCar, std::uint64_t(t), m);
        Pose34 o;
        if (!s.shown(kCar, 0.0, o)) continue;
        for (int i = 0; i < 3; ++i) {
            const double l = std::sqrt(o.r[i][0] * o.r[i][0] + o.r[i][1] * o.r[i][1] + o.r[i][2] * o.r[i][2]);
            CHECK(std::fabs(l - 1.0) < 1e-9);
        }
        CHECK(std::fabs(o.r[0][0] * o.r[2][0] + o.r[0][1] * o.r[2][1] + o.r[0][2] * o.r[2][2]) < 1e-9);
    }
}

TEST(between_ticks_smooth) {
    // the blend drawn at 4 frames a tick (a 240 Hz window): the drawn path's kinks eased the same way
    RemoteSmooth s(0.15);
    std::vector<double> x, shown, raw;
    for (int t = 0; t < 160; ++t) x.push_back(0.5 * t + (t < 30 ? 0.0 : t < 40 ? 0.06 * (t - 29) : 0.6));
    run(x, shown, s, 4);
    RemoteSmooth off(0.0);
    run(x, raw, off, 4);
    std::printf("    between ticks: raw %.2f cm, shown %.2f cm\n", max_jump(raw), max_jump(shown));
    CHECK(max_jump(shown) < 0.4 * max_jump(raw));
}

TEST(a_far_car_dead_reckoned) {
    // past 125 m the game holds a remote car at each record: still for 4 ticks, then a 7.3 m step (the game's gap of 5 at
    // ~88 m/s); drawn carried on along its records' motion, it moves smoothly
    RemoteSmooth s(0.15);
    std::vector<double> x, shown;
    for (int t = 0; t < 200; ++t) x.push_back(1.46 * double(t - t % 5));
    run(x, shown, s, 4);
    RemoteSmooth off(0.0);
    std::vector<double> raw;
    run(x, raw, off, 4);
    std::printf("    far car: the game's %.1f cm, drawn %.2f cm (4 frames a tick)\n", max_jump(raw), max_jump(std::vector<double>(shown.begin() + 80, shown.end())));
    CHECK(max_jump(raw) > 100.0 && max_jump(std::vector<double>(shown.begin() + 80, shown.end())) < 2.0);
    // the records arriving with jitter (every 5 sender frames, here 4 to 7 ticks apart): still smooth
    RemoteSmooth sj(0.15);
    std::vector<double> xj, sjv;
    {
        const int arrive[] = {0, 1, 2, 1, 0, 2, 1, 1};   // extra ticks of delay per record (cycled)
        double held = 0;
        int next_rec = 0, r = 0;
        for (int t = 0; t < 400; ++t) {
            if (t >= next_rec + arrive[r % 8]) { held = 1.46 * double(5 * r); ++r; next_rec = 5 * r; }
            xj.push_back(held);
        }
    }
    run(xj, sjv, sj, 1);
    std::printf("    far car with jitter: the game's %.1f cm, drawn %.2f cm\n", max_jump(xj), max_jump(std::vector<double>(sjv.begin() + 80, sjv.end())));
    CHECK(max_jump(std::vector<double>(sjv.begin() + 80, sjv.end())) < 0.15 * max_jump(xj));
    // a car that really stands still stays still
    RemoteSmooth st(0.15);
    std::vector<double> y(60, 12.0), ys;
    run(y, ys, st, 1);
    CHECK(*std::max_element(ys.begin(), ys.end()) == 12.0 && *std::min_element(ys.begin(), ys.end()) == 12.0);
}

TEST(network_car_slots) {
    CHECK(b3live::is_network_car(0x0065D930u) && b3live::is_network_car(0x0065D930u + 4 * 0x1AA0u));
    CHECK(!b3live::is_network_car(0x0064D3B0u) && !b3live::is_network_car(0x0065D930u + 5 * 0x1AA0u) && !b3live::is_network_car(0x00652350u));
}

TEST_MAIN("remotecar: the remote cars drawn without the network corrections' kinks (include/b3live/remote_smooth.h)")
