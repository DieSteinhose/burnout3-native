// boostmusic (src/audio/boost_music.h): BOOST MUSIC's filter -- exact while idle, its lift at full amount (the low shelf,
// the presence peak, the gain), the attack and the release, and back to exact once released.
#include "test.h"

#include "../src/audio/boost_music.h"

#include <cmath>

namespace {

using b3audio::BoostMusic;

// The output / input RMS ratio in dB of a sine at `hz` through `f` (amount held at full), after it has settled
double gain_db(BoostMusic& f, double hz) {
    const double pi = 3.14159265358979323846;
    double in2 = 0, out2 = 0;
    const int settle = 48000, n = 48000;
    for (int i = 0; i < settle + n; ++i) {
        const double x = 1000.0 * std::sin(2 * pi * hz * i / BoostMusic::kRate);
        double l = x, r = x;
        f.step(l, r);
        if (i >= settle) { in2 += x * x; out2 += l * l; }
    }
    return 10.0 * std::log10(out2 / in2);
}

}  // namespace

TEST(idle_is_exact) {
    BoostMusic f;
    CHECK(f.idle());
    double l = 1234.5, r = -987.25;
    f.step(l, r);
    CHECK(l == 1234.5 && r == -987.25);
    f.set_target(0);
    CHECK(f.idle());
}

TEST(the_lift_at_full) {   // bass: the shelf's full +5 dB and the +1.5 dB gain; 3 kHz: the peak's +2 and the gain; mids: the gain
    BoostMusic a, b, c, d;
    for (BoostMusic* f : {&a, &b, &c, &d}) f->set_target(1);
    const double low = gain_db(a, 40), shelf = gain_db(b, 120), pres = gain_db(c, 3000), mid = gain_db(d, 800);
    CHECK(std::fabs(low - 6.5) < 0.6);
    CHECK(shelf > 3.0 && shelf < 6.5);     // (the shelf's middle: about half its lift)
    CHECK(std::fabs(pres - 3.5) < 0.6);
    CHECK(mid > 1.4 && mid < 2.6);
}

TEST(attack_and_release) {
    BoostMusic f;
    f.set_target(1);
    double l = 0, r = 0;
    for (int i = 0; i < int(0.15 * BoostMusic::kRate); ++i) { l = r = 0; f.step(l, r); }
    CHECK(f.amount() > 0.9 && f.amount() < 1.0);
    for (int i = 0; i < int(0.5 * BoostMusic::kRate); ++i) { l = r = 0; f.step(l, r); }
    CHECK(f.amount() > 0.99);
    f.set_target(0);
    for (int i = 0; i < int(0.40 * BoostMusic::kRate); ++i) { l = r = 0; f.step(l, r); }
    CHECK(f.amount() < 0.1 && f.amount() > 0.0);
    for (int i = 0; i < int(2.0 * BoostMusic::kRate) && !f.idle(); ++i) { l = r = 0; f.step(l, r); }
    CHECK(f.idle());   // released: exact again
    double x = 555.0, y = -1.0;
    f.step(x, y);
    CHECK(x == 555.0 && y == -1.0);
}

TEST_MAIN("boost music")
