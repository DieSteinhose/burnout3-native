// The camera of a race begun from the track showroom (src/b3replay/seamstart.h): the swing begins on the showroom's view
// and ends on the chase camera, moves evenly and keeps the car in the picture on the way whatever the side it starts
// from; the chase camera's springs settle behind the car; the picture's clock never runs back and is level before GO.
#include "test.h"

#include "seamstart.h"

#include <cmath>

// (capture.cpp's, without the rest of it)
b3replay::Mat34 b3replay::mul(const Mat34& a, const Mat34& b) {
    Mat34 o;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 3; ++j) o.r[i][j] = a.r[i][0] * b.r[0][j] + a.r[i][1] * b.r[1][j] + a.r[i][2] * b.r[2][j] + (i == 3 ? b.r[3][j] : 0.0f);
    return o;
}

namespace {

using namespace b3replay;
namespace ss = b3replay::seamstart;

// a level view from `angle` (from straight behind), `r` away and `h` up, the car `aside` radians off its middle
Mat34 view(float angle, float r, float h, float aside, float down) {
    Mat34 m;
    m.r[3][0] = r * std::sin(angle);
    m.r[3][1] = h;
    m.r[3][2] = -r * std::cos(angle);
    const float yaw = -angle + aside;   // (from behind: ahead)
    const float right[3] = {std::cos(yaw), 0, -std::sin(yaw)};
    const float at[3] = {std::sin(yaw) * std::cos(down), -std::sin(down), std::cos(yaw) * std::cos(down)};
    for (int k = 0; k < 3; ++k) { m.r[0][k] = right[k]; m.r[2][k] = at[k]; }
    ss::cross(at, right, m.r[1]);
    return m;
}
float off(const Mat34& a, const Mat34& b) {
    float e = 0;
    for (int i = 0; i < 4; ++i) for (int k = 0; k < 3; ++k) e = std::max(e, std::fabs(a.r[i][k] - b.r[i][k]));
    return e;
}

}  // namespace

TEST(swing_ends_and_way) {
    const Mat34 chase = view(0.0f, 5.1f, 1.52f, 0.0f, 0.0346f);
    for (float angle = -3.1f; angle <= 3.1f; angle += 0.31f) {
        const Mat34 from = view(angle, 7.5f, 0.83f, 0.15f, 0.12f);
        CHECK(ss::right_handed(from) && ss::right_handed(chase));
        CHECK(off(ss::swing(from, chase, 0.0f), from) < 2e-3f);
        CHECK(off(ss::swing(from, chase, 1.0f), chase) < 2e-3f);
        Mat34 last = from;
        for (int i = 1; i <= 200; ++i) {
            const Mat34 m = ss::swing(from, chase, float(i) / 200.0f);
            CHECK(ss::right_handed(m));
            CHECK(off(m, last) < 0.2f);          // no jump
            CHECK(m.r[1][1] > 0.9f);             // no tilt: up stays up
            // the car's middle ahead of the eye, inside a 90-degree picture's middle half
            const float d[3] = {-m.r[3][0], 0.6f - m.r[3][1], -m.r[3][2]};
            const float z = ss::dot(d, m.r[2]);
            CHECK(z > 3.0f && std::fabs(ss::dot(d, m.r[0]) / z) < 0.5f && std::fabs(ss::dot(d, m.r[1]) / z) < 0.5f);
            last = m;
        }
    }
}

TEST(chase_settles_behind) {
    ChaseSpec spec{true, {0.0f, 0.95f, -6.8f}, {0.0f, 0.35f, 2.0f}, {0.06f, 0.1f}, 0.0314f};
    Mat34 car;   // turned a radian, 5 degrees up the hill
    const float y = 1.0f, p = 0.0873f;
    car.r[2][0] = std::sin(y) * std::cos(p); car.r[2][1] = std::sin(p); car.r[2][2] = std::cos(y) * std::cos(p);
    car.r[0][0] = std::cos(y); car.r[0][1] = 0; car.r[0][2] = -std::sin(y);
    ss::cross(car.r[2], car.r[0], car.r[1]);
    car.r[3][0] = 100; car.r[3][1] = 20; car.r[3][2] = -50;
    ss::Chase c;
    for (int i = 0; i < 200; ++i) c = ss::chase_step(c, spec, car, 22.0f, 1);
    CHECK(std::fabs(c.yaw - y) < 1e-3f && std::fabs(c.pitch - p) < 1e-3f);
    // two steps at once are two steps
    const ss::Chase one = ss::chase_step(ss::chase_step({}, spec, car, 22.0f, 1), spec, car, 22.0f, 1), two = ss::chase_step({}, spec, car, 22.0f, 2);
    CHECK(std::fabs(one.yaw - two.yaw) < 1e-5f && std::fabs(one.pitch - two.pitch) < 1e-5f);
    Camera game;
    game.fov = 60.0f;
    game.half_w = 0.57735f;
    game.half_h = 0.433f;
    const Camera o = ss::chase_camera(game, spec, car, c);
    const Mat34 rel = mul(o.m, inverse_affine(car));
    CHECK(std::fabs(rel.r[3][0]) < 0.01f && std::fabs(rel.r[3][1] - 1.30f) < 0.01f && std::fabs(rel.r[3][2] + 4.80f) < 0.01f);
    CHECK(std::fabs(rel.r[2][1] + std::sin(spec.tilt)) < 1e-3f && ss::right_handed(o.m));
    CHECK(std::fabs(o.half_w - 1.0f) < 1e-3f && std::fabs(o.half_h - 0.75f) < 1e-3f && o.chase == 1.0f);
}

TEST(display_clock) {
    double last = 0;
    for (double s = 0; s < 400; s += 0.25) {
        const double x = s - ss::display_lag(s);
        CHECK(x >= last && x <= s + 1e-9 && x - last < 0.25 * 1.25);   // never back, never over a quarter faster
        last = x;
    }
    CHECK(ss::display_lag(1.0) > 0.98 && ss::display_lag(double(ss::kCaughtUp)) == 0.0 && ss::kCaughtUp < ss::kSwingTo);
}

TEST_MAIN("the showroom's race start (seamless)")
