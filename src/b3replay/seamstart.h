// seamstart.h -- the camera of a race begun from the track showroom (seamless; docs/remaster-features.md §62): one swing
// from SELECT CAR's view of the car to the game's own chase camera, over the race's opening seconds.
//
// The pure part (tests: test_seamstart). Everything is relative to the player's car, so the car keeps its place in the
// picture however it drives:
// - chase_*: the game's chase camera worked out from the car alone (CB3BehaviourRaceCarFollow::Update 0x2E3440 [L]: the
//   attributes at the behaviour's +0x8, a yaw and a pitch that follow the car's by a spring each 1/60 s), as the game does
//   not run it during its own intro shots. The swing ends on it, so the game's takes over unseen.
// - swing: the view `e` of the way from the showroom's to that camera: the eye on an orbit round the car, the car's place
//   in the picture moved evenly between the two (never out of the frame on the way).
// - lane: the car drawn from where the showroom had it (the middle of the road) into its real place (the first grid spot).
// - display time: the race starts with the cars already at 50 mph; the picture's clock runs up from standstill over
//   kRamp ticks and makes the lost ticks up well before GO.
// Drawn only: the guest, the replays and the records never see any of it.
#ifndef B3REPLAY_SEAMSTART_H
#define B3REPLAY_SEAMSTART_H

#include <algorithm>
#include <cmath>

#include "capture.h"

namespace b3replay::seamstart {

// ticks (1/60 s) from the race's first: GO comes at about 270
constexpr float kSwingFrom = 10.0f, kSwingTo = 240.0f;
constexpr float kLaneTo = 170.0f;    // the car in its real lane
constexpr float kRamp = 45.0f;       // the picture's clock from standstill to the game's speed
constexpr float kCaughtUp = 215.0f;  // ... and level with the game again

inline float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline void cross(const float* a, const float* b, float* o) {
    const float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    o[0] = x; o[1] = y; o[2] = z;
}
inline void norm(float* v) { const float l = std::sqrt(dot(v, v)); if (l > 1e-6f) for (int k = 0; k < 3; ++k) v[k] /= l; }
inline float smooth(float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * x * (x * (6.0f * x - 15.0f) + 10.0f); }
inline float wrap(float a) { return std::remainder(a, 6.2831853f); }

// How many ticks the picture is behind the game `s` ticks after the race's first (0 at the start and from kCaughtUp on)
inline double display_lag(double s) {
    if (s <= 0.0 || s >= double(kCaughtUp)) return 0.0;
    if (s < double(kRamp)) return s - s * s / (2.0 * double(kRamp));
    const double x = (s - double(kRamp)) / double(kCaughtUp - kRamp);
    return 0.5 * double(kRamp) * (1.0 - x * x * (3.0 - 2.0 * x));
}

// The chase camera's own state, a tick at a time
struct Chase { float yaw = 0.0f, pitch = 0.0f; };   // radians
inline Chase chase_of(const Mat34& car) { return {std::atan2(car.r[2][0], car.r[2][2]), std::asin(std::clamp(car.r[2][1], -1.0f, 1.0f))}; }
// `n` 1/60 s steps towards the car's, its speed in m/s (the pitch's spring is loose below 50 mph)
inline Chase chase_step(Chase c, const ChaseSpec& spec, const Mat34& car, float speed, int n) {
    const Chase to = chase_of(car);
    const float px = (1.0f - spec.spring[0]) * std::min(1.0f, 0.02f * 2.236936f * speed), py = 1.0f - spec.spring[1];
    c.pitch += (1.0f - std::pow(px, float(n))) * (to.pitch - c.pitch);
    c.yaw = wrap(c.yaw + (1.0f - std::pow(py, float(n))) * wrap(to.yaw - c.yaw));
    return c;
}
// The camera there, on `game` (its projection's size, its clip planes)
inline Camera chase_camera(const Camera& game, const ChaseSpec& spec, const Mat34& car, const Chase& c) {
    const float sy = std::sin(c.yaw), cy = std::cos(c.yaw), sp = std::sin(c.pitch), cp = std::cos(c.pitch);
    const float right[3] = {cy, 0.0f, -sy}, at[3] = {sy * cp, sp, cy * cp};
    float up[3];
    cross(at, right, up);
    const float st = std::sin(spec.tilt), ct = std::cos(spec.tilt);
    Camera o = game;
    for (int k = 0; k < 3; ++k) {
        const float target = car.r[3][k] + spec.target[0] * car.r[0][k] + spec.target[1] * car.r[1][k] + spec.target[2] * car.r[2][k];
        o.m.r[0][k] = right[k];
        o.m.r[1][k] = up[k] * ct + at[k] * st;
        o.m.r[2][k] = at[k] * ct - up[k] * st;
        o.m.r[3][k] = target + spec.pos[0] * right[k] + spec.pos[1] * up[k] + spec.pos[2] * at[k];
        o.lod_pos[k] = o.m.r[3][k];
    }
    if (game.fov > 1.0f && game.fov < 170.0f) {   // (the game's view window at the chase camera's 90 degrees)
        const float z = 1.0f / std::tan(game.fov * 0.0087266463f);
        o.half_w = game.half_w * z;
        o.half_h = game.half_h * z;
        o.fov = 90.0f;
    }
    o.chase = 1.0f;
    o.bumper = o.crash = o.takedown = 0.0f;
    return o;
}

struct Quat { float w = 1, x = 0, y = 0, z = 0; };
inline Quat quat_of(const float (*m)[3]) {   // of three orthonormal rows
    const float t = m[0][0] + m[1][1] + m[2][2];
    Quat q;
    if (t > 0) {
        const float s = std::sqrt(t + 1.0f) * 2.0f;
        q = {0.25f * s, (m[1][2] - m[2][1]) / s, (m[2][0] - m[0][2]) / s, (m[0][1] - m[1][0]) / s};
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const float s = std::sqrt(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2.0f;
        q = {(m[1][2] - m[2][1]) / s, 0.25f * s, (m[1][0] + m[0][1]) / s, (m[2][0] + m[0][2]) / s};
    } else if (m[1][1] > m[2][2]) {
        const float s = std::sqrt(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2.0f;
        q = {(m[2][0] - m[0][2]) / s, (m[1][0] + m[0][1]) / s, 0.25f * s, (m[2][1] + m[1][2]) / s};
    } else {
        const float s = std::sqrt(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2.0f;
        q = {(m[0][1] - m[1][0]) / s, (m[2][0] + m[0][2]) / s, (m[2][1] + m[1][2]) / s, 0.25f * s};
    }
    return q;
}
inline void rows_of(const Quat& q, float (*m)[3]) {
    const float w = q.w, x = q.x, y = q.y, z = q.z;
    m[0][0] = 1 - 2 * (y * y + z * z); m[0][1] = 2 * (x * y + w * z); m[0][2] = 2 * (x * z - w * y);
    m[1][0] = 2 * (x * y - w * z); m[1][1] = 1 - 2 * (x * x + z * z); m[1][2] = 2 * (y * z + w * x);
    m[2][0] = 2 * (x * z + w * y); m[2][1] = 2 * (y * z - w * x); m[2][2] = 1 - 2 * (x * x + y * y);
}
inline Quat slerp(const Quat& a, Quat b, float e) {
    float d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (d < 0) { b = {-b.w, -b.x, -b.y, -b.z}; d = -d; }
    float ka = 1.0f - e, kb = e;
    if (d < 0.9995f) { const float t = std::acos(d), s = std::sin(t); ka = std::sin(ka * t) / s; kb = std::sin(kb * t) / s; }
    Quat q{ka * a.w + kb * b.w, ka * a.x + kb * b.x, ka * a.y + kb * b.y, ka * a.z + kb * b.z};
    const float n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    return {q.w / n, q.x / n, q.y / n, q.z / n};
}
inline void rot_mul(const float (*a)[3], const float (*b)[3], float (*o)[3]) {   // row vectors: a, then b
    float t[3][3];
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) t[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    std::copy(&t[0][0], &t[0][0] + 9, &o[0][0]);
}
inline bool right_handed(const Mat34& m) { float c[3]; cross(m.r[0], m.r[1], c); return dot(c, m.r[2]) > 0.5f; }

// A rigid frame `e` of the way from `a` to `b`
inline Mat34 frame_mix(const Mat34& a, const Mat34& b, float e) {
    Mat34 o;
    rows_of(slerp(quat_of(a.r), quat_of(b.r), e), o.r);
    for (int k = 0; k < 3; ++k) o.r[3][k] = a.r[3][k] + (b.r[3][k] - a.r[3][k]) * e;
    return o;
}

// The view `e` (0..1, eased already) of the way from `a` to `b`, both in the car's frame (x right, y up, z ahead). `reach`
// (<= 1): the share of the eye's distance a wall leaves
inline Mat34 swing(const Mat34& a, const Mat34& b, float e, float reach = 1.0f) {
    const float pivot[3] = {0.0f, 0.6f, 0.0f};   // about the car's middle
    const auto cyl = [&](const Mat34& m, float* c) {   // angle from straight behind, distance, height
        c[0] = std::atan2(m.r[3][0], -m.r[3][2]);
        c[1] = std::sqrt(m.r[3][0] * m.r[3][0] + m.r[3][2] * m.r[3][2]);
        c[2] = m.r[3][1] - pivot[1];
    };
    // the view straight at the pivot from an eye there, level
    const auto look = [&](const float* eye, float (*o)[3]) {
        const float up[3] = {0.0f, 1.0f, 0.0f};
        for (int k = 0; k < 3; ++k) o[2][k] = pivot[k] - eye[k];
        norm(o[2]);
        cross(up, o[2], o[0]);
        norm(o[0]);
        cross(o[2], o[0], o[1]);
    };
    // how the view stands to that one: the car's place in the picture
    const auto aside = [&](const Mat34& m) {
        float l[3][3], t[3][3], d[3][3];
        look(m.r[3], l);
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) t[j][i] = l[i][j];
        rot_mul(m.r, t, d);
        return quat_of(d);
    };
    float ca[3], cb[3];
    cyl(a, ca);
    cyl(b, cb);
    const float ang = ca[0] + wrap(cb[0] - ca[0]) * e;
    const float r = (ca[1] + (cb[1] - ca[1]) * e) * reach, h = (ca[2] + (cb[2] - ca[2]) * e) * reach;
    Mat34 o;
    o.r[3][0] = r * std::sin(ang);
    o.r[3][1] = pivot[1] + h;
    o.r[3][2] = -r * std::cos(ang);
    float l[3][3], d[3][3];
    look(o.r[3], l);
    rows_of(slerp(aside(a), aside(b), e), d);
    rot_mul(d, l, o.r);
    return o;
}

}  // namespace b3replay::seamstart
#endif
