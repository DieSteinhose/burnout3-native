// TAKEDOWN CAMERA (takedowncam; src/b3replay/takedowncam.h): the glue between the feed and Revenge's director -- the row's
// gate (Original changes nothing), a takedown filmed from the game's start to the hand-back, the view drawn from a tick's
// camera (the rows, the FOV), the held frame of a pause.
#include "test.h"

#include "takedowncam.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {

using b3replay::Camera;
using b3replay::TakedownCam;
using b3replay::Tick;
using b3replay::Vehicle;

constexpr std::uint32_t kVictim = b3replay::kPlayerRaceCar + 0x27D0;

// the camera on (1) or off (0) as a check run asks for it (native_play --strict: B3NATIVE_STRICT_RUN=1, and
// B3_TAKEDOWN_CAMERA=1): the setting itself is ignored while the option is held back
void level(int on) {
    setenv("B3NATIVE_STRICT_RUN", "1", 1);
    setenv("B3_TAKEDOWN_CAMERA", on ? "1" : "0", 1);
    TakedownCam::instance().set_level(on);
}

Tick tick_at(std::uint32_t poll, bool active, float timer, float chase = 0.0f) {
    Tick t;
    t.poll = t.vblank = poll;
    t.now = float(poll) / 60.0f;
    t.cam.valid = true;
    t.cam.fov = 60.0f;
    t.cam.half_w = 0.577f;
    t.cam.half_h = 0.433f;
    t.cam.znear = 0.1f;
    t.cam.chase = chase;
    t.cam.takedown = active && chase < 1.0f ? 1.0f - chase : 0.0f;   // (the game's takedown camera's share)
    t.takedown.valid = true;
    t.takedown.p[0].active = active;
    t.takedown.p[0].timer = active ? timer : -1.0f;
    t.takedown.p[0].victim = kVictim;
    t.takedown.p[0].attacker = b3replay::kPlayerRaceCar;
    for (std::uint32_t id : {b3replay::kPlayerRaceCar, kVictim}) {
        Vehicle v;
        v.id = id;
        v.kind = b3replay::VehicleKind::kRaceCar;
        v.main.r[3][2] = id == kVictim ? 10.0f + float(poll) * 0.3f : float(poll) * 0.3f;   // both driving down +z
        v.motion[2] = 18.0f;
        v.motion_known = true;
        t.vehicles.push_back(v);
    }
    return t;
}

// held back for a later update: an ini with takedown_camera = 1 gives Original in a normal run (no --strict), and the
// environment switch alone does nothing either
TEST(the_setting_alone_gives_original) {
    unsetenv("B3NATIVE_STRICT_RUN");
    unsetenv("B3_TAKEDOWN_CAMERA");
    TakedownCam& c = TakedownCam::instance();
    c.set_level(1);
    CHECK(c.level() == 0);
    setenv("B3_TAKEDOWN_CAMERA", "1", 1);   // (without --strict)
    c.set_level(1);
    CHECK(c.level() == 0);
    setenv("B3NATIVE_STRICT_RUN", "1", 1);   // (a check run with the switch: on)
    c.set_level(0);
    CHECK(c.level() == 1);
    unsetenv("B3_TAKEDOWN_CAMERA");   // (a check run without it: off)
    c.set_level(1);
    CHECK(c.level() == 0);
    unsetenv("B3NATIVE_STRICT_RUN");
    Tick t = tick_at(1, true, 0.1f);
    c.on_tick(t);
    CHECK(!t.takedown_cam[0].on && !t.takedown_cam[1].on);
}

TEST(original_changes_nothing) {
    TakedownCam& c = TakedownCam::instance();
    level(0);
    for (std::uint32_t p = 1; p < 100; ++p) {
        Tick t = tick_at(p, true, float(p) / 60.0f);
        c.on_tick(t);
        CHECK(!t.takedown_cam[0].on && !t.takedown_cam[1].on);
    }
}

TEST(revenge_films_the_takedown_then_hands_back) {
    TakedownCam& c = TakedownCam::instance();
    level(1);
    bool filmed = false, back = false;
    std::uint32_t poll = 1000;
    for (int k = 0; k < 6 * 60; ++k, ++poll) {
        const float timer = float(k) / 60.0f;
        const bool active = timer < 4.8f;
        // the game's race camera back from 3.0 s (its blend 2.5 .. 3.0 s)
        const float chase = timer < 2.5f ? 0.0f : timer < 3.0f ? (timer - 2.5f) / 0.5f : 1.0f;
        Tick t = tick_at(poll, active, timer, chase);
        c.on_tick(t);
        if (t.takedown_cam[0].on) {
            filmed = true;
            CHECK(timer < 3.2f);   // (a takedown: Revenge's 2.5 s, held until the game is back on its race camera)
        } else if (filmed && timer > 3.0f) {
            back = true;
        }
        CHECK(!t.takedown_cam[1].on);   // (one view: no view 2)
    }
    CHECK(filmed && back);
    level(0);
    Tick t = tick_at(poll, false, 0);
    c.on_tick(t);
}

// the game on another camera after its takedown (its own crash camera: chase 0, takedown share 0): Revenge's hold hands
// back at once, never hiding the game's crash camera
TEST(a_crash_camera_after_the_takedown_is_the_games) {
    TakedownCam& c = TakedownCam::instance();
    level(1);
    std::uint32_t poll = 3000;
    bool filmed = false;
    for (int k = 0; k < 4 * 60; ++k, ++poll) {
        const float timer = float(k) / 60.0f;
        Tick t = tick_at(poll, timer < 2.5f, timer, 0.0f);
        if (timer >= 2.5f) t.cam.takedown = 0.0f;   // (the game's takedown camera over at 2.5 s; its crash camera on)
        c.on_tick(t);
        if (t.takedown_cam[0].on) {
            filmed = true;
            CHECK(timer < 2.5f + 4.0f / 60.0f);   // (Revenge's own end a frame or two after; no hold)
        }
    }
    CHECK(filmed);
    level(0);
    Tick t = tick_at(poll, false, 0);
    c.on_tick(t);
}

TEST(the_view_from_the_tick) {
    Tick::TakedownCamTick a;
    a.on = true;
    const float m[4][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {5, 2, 7}};
    std::memcpy(a.m, m, sizeof m);
    a.fov = 90.0f;
    Camera c;
    c.valid = true;
    c.fov = 60.0f;
    c.half_w = std::tan(30.0f * 3.14159265f / 180.0f);
    c.half_h = c.half_w * 0.75f;
    c.chase = 1.0f;
    b3replay::takedown_camera(c, a, a, 0.0f);
    CHECK_NEAR(c.m.r[3][0], 5.0, 1e-6);
    CHECK_NEAR(c.m.r[3][2], 7.0, 1e-6);
    CHECK_NEAR(c.m.r[2][2], 1.0, 1e-6);
    CHECK_NEAR(c.half_w, 1.0, 1e-4);   // (90 degrees: tan 45)
    CHECK_NEAR(c.fov, 90.0, 1e-6);
    CHECK(c.chase == 0.0f);
    // between two ticks of one cut: the rows eased and kept orthonormal
    Tick::TakedownCamTick b = a;
    const float r = 0.5f;
    b.m[0][0] = std::cos(r), b.m[0][2] = -std::sin(r);
    b.m[2][0] = std::sin(r), b.m[2][2] = std::cos(r);
    Camera d = c;
    d.fov = 60.0f;
    b3replay::takedown_camera(d, a, b, 0.5f);
    const float* at = d.m.r[2];
    CHECK_NEAR(at[0] * at[0] + at[1] * at[1] + at[2] * at[2], 1.0, 1e-5);
    CHECK_NEAR(d.m.r[0][0] * at[0] + d.m.r[0][1] * at[1] + d.m.r[0][2] * at[2], 0.0, 1e-5);
}

}  // namespace

TEST_MAIN("takedowncam")
