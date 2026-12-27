// revengecam.cpp -- TAKEDOWN CAMERA: Revenge (revengecam.h): the takedown cameras, following Burnout Revenge's
//
// The shape: one camera; the cameras that write it (the orbit, the loose orbit, the roadside camera, the camera on the
// attacker, the camera car, the drop shot, and the game's own race camera); a blend that mixes two of them; a wave
// that moves the camera (the FOV punch, the mount's wind shake); and a takedown sequence (standard, revenge,
// signature) whose step runs a small stage machine. A frame: the camera boxes against the vehicles, the sequence's
// step, then the active cameras in a fixed order, then the clocks. Every number is kTune's.
//
// What is not here: the game-side effects (clearing the player's crash, the score bonus events, every sound), the
// directional blur, the bloom write (Tune::wash_bloom_threshold is for the caller), and the hand-held camera for a car
// fallen through the world (B3 has no such surface).
#include "revengecam.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace b3replay::revenge {

const Tune kTune{};

namespace {

constexpr float kDegToRad = 0.0174533f;   // the rounded constants (kept for fidelity)
constexpr float kRadToDeg = 57.2958f;
constexpr float kPi = 3.14159f;           // the waves' pi (rounded, kept for fidelity)
constexpr float kFltMax = 3.40282e+38f;
const V3 kY{0, 1, 0};

// --- vectors and matrices (row vectors: world = local * M) -----------------------------------------------------------
V3 operator+(const V3& a, const V3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(const V3& a, const V3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator-(const V3& a) { return {-a.x, -a.y, -a.z}; }
V3 operator*(const V3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
V3& operator+=(V3& a, const V3& b) { a = a + b; return a; }
V3& operator-=(V3& a, const V3& b) { a = a - b; return a; }
float dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float len2(const V3& a) { return dot(a, a); }
float len(const V3& a) { return std::sqrt(len2(a)); }
// (a zero vector stays zero rather than going NaN as the PS2's would)
V3 norm(const V3& a) {
    const float l = len(a);
    return l > 1e-20f ? a * (1.0f / l) : a;
}
V3 lerp(const V3& a, const V3& b, float t) { return a + (b - a) * t; }
V3 flat(const V3& a) { return {a.x, 0, a.z}; }
bool finite(const V3& a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

V3 rotate(const Mat& m, const V3& v) { return m.right * v.x + m.up * v.y + m.at * v.z; }
V3 xform(const Mat& m, const V3& p) { return m.pos + rotate(m, p); }
// the inverse of a 3x4 (any invertible 3x3 part)
Mat inverse(const Mat& m) {
    const V3 &a = m.right, &b = m.up, &c = m.at;
    const V3 r0 = cross(b, c), r1 = cross(c, a), r2 = cross(a, b);
    const float det = dot(a, r0);
    Mat o;
    if (std::fabs(det) < 1e-20f) return o;
    const float k = 1.0f / det;
    // rows of the inverse: the columns of (r0 r1 r2) / det
    o.right = V3{r0.x, r1.x, r2.x} * k;
    o.up = V3{r0.y, r1.y, r2.y} * k;
    o.at = V3{r0.z, r1.z, r2.z} * k;
    o.pos = -rotate(o, m.pos);
    return o;
}
// look-at: at = normalise(target - pos), right = normalise(up x at), up' = at x right
Mat look_at(const V3& pos, const V3& target, const V3& up = kY) {
    Mat m;
    m.pos = pos;
    m.at = norm(target - pos);
    V3 r = cross(up, m.at);
    if (len2(r) < 1e-12f) r = cross(V3{0, 0, 1}, m.at);   // (straight up or down: any right; Revenge's would be NaN)
    m.right = norm(r);
    m.up = cross(m.at, m.right);
    return m;
}
Mat orthonormal(Mat m) {
    m.at = norm(m.at);
    m.right = norm(cross(m.up, m.at));
    if (len2(m.right) < 1e-12f) m.right = norm(cross(V3{0, 0, 1}, m.at));
    m.up = cross(m.at, m.right);
    return m;
}
// v turned about the unit axis k by a radians (right-handed)
V3 turn(const V3& v, const V3& k, float a) {
    const float c = std::cos(a), s = std::sin(a);
    return v * c + cross(k, v) * s + k * (dot(k, v) * (1.0f - c));
}
// R_Y(phi), the rotation about the y axis: rows right (cos, 0, -sin), up (0, 1, 0), at (sin, 0, cos)
Mat rot_y(float deg) {
    const float a = deg * kDegToRad, c = std::cos(a), s = std::sin(a);
    Mat m;
    m.right = {c, 0, -s};
    m.at = {s, 0, c};
    return m;
}
bool finite(const Mat& m) { return finite(m.right) && finite(m.up) && finite(m.at) && finite(m.pos); }

// --- quaternions (the camera's orientation; the blends slerp them) ----------------------------------------------------
struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};
Quat quat_of(const Mat& m) {   // the rotation that takes the local axes to the rows
    const float m00 = m.right.x, m10 = m.right.y, m20 = m.right.z;
    const float m01 = m.up.x, m11 = m.up.y, m21 = m.up.z;
    const float m02 = m.at.x, m12 = m.at.y, m22 = m.at.z;
    const float tr = m00 + m11 + m22;
    Quat q;
    if (tr > 0) {
        const float s = std::sqrt(tr + 1.0f) * 2.0f;
        q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s};
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q = {0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q = {(m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s};
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q = {(m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s};
    }
    return q;
}
Mat rows_of(Quat q, const V3& pos) {
    // Revenge's slerp result is not renormalised (its near-parallel branch is a plain lerp); a unit quaternion is used
    // here so the drawn matrix stays a rotation (the difference is below 1e-3 at the worst blend point)
    const float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (l > 1e-20f) q = {q.x / l, q.y / l, q.z / l, q.w / l};
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    Mat m;
    m.right = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)};
    m.up = {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)};
    m.at = {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)};
    m.pos = pos;
    return m;
}
// the blends' slerp (flip on a negative dot, plain lerp from 0.999, no renormalise, as Revenge's; the PS2's Taylor
// sine is the library sine here)
Quat slerp(const Quat& q0, const Quat& q1, float s) {
    float d = q0.x * q1.x + q0.y * q1.y + q0.z * q1.z + q0.w * q1.w;
    const bool flip = d < 0;
    if (flip) d = -d;
    float a, b;
    if (d < kTune.slerp_lerp) {
        const float w = std::acos(d), k = 1.0f / std::sin(w);
        a = std::sin((1 - s) * w) * k;
        b = std::sin(s * w) * k;
    } else {
        a = 1 - s;
        b = s;
    }
    if (flip) b = -b;
    return {a * q0.x + b * q1.x, a * q0.y + b * q1.y, a * q0.z + b * q1.z, a * q0.w + b * q1.w};
}

// --- oriented boxes: the camera boxes against the vehicles -------------------------------------------------------------
struct Obb {
    V3 c, ax[3];
    float h[3];
};
Obb obb(const Mat& m, const V3& inf, const V3& sup) {
    Obb o;
    const V3 rows[3] = {m.right, m.up, m.at};
    const float lo[3] = {inf.x, inf.y, inf.z}, hi[3] = {sup.x, sup.y, sup.z};
    for (int i = 0; i < 3; ++i) {
        const float l = len(rows[i]);
        o.ax[i] = l > 1e-20f ? rows[i] * (1.0f / l) : rows[i];
        o.h[i] = 0.5f * (hi[i] - lo[i]) * l;
    }
    o.c = xform(m, (inf + sup) * 0.5f);
    return o;
}
// The separating-axis test on the 15 axes. On an overlap: the depth and normal of the axis of least overlap, the normal
// pointing from box b to box a (the plainest reading: this sign makes the callers' "camera -= normal * 2 depth" push the
// camera out of the vehicle)
bool box_box(const Obb& a, const Obb& b, float* depth, V3* normal) {
    V3 axes[15];
    int n = 0;
    for (int i = 0; i < 3; ++i) axes[n++] = a.ax[i];
    for (int i = 0; i < 3; ++i) axes[n++] = b.ax[i];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            const V3 c = cross(a.ax[i], b.ax[j]);
            if (len2(c) > 1e-10f) axes[n++] = norm(c);
        }
    const V3 d = b.c - a.c;
    float best = kFltMax;
    V3 best_n{0, 1, 0};
    for (int k = 0; k < n; ++k) {
        const V3& l = axes[k];
        float ra = 0, rb = 0;
        for (int i = 0; i < 3; ++i) ra += a.h[i] * std::fabs(dot(a.ax[i], l)), rb += b.h[i] * std::fabs(dot(b.ax[i], l));
        const float dist = dot(d, l), overlap = ra + rb - std::fabs(dist);
        if (overlap < 0) return false;
        if (overlap < best) {
            best = overlap;
            best_n = dist > 0 ? -l : l;   // from b towards a
        }
    }
    if (depth) *depth = best;
    if (normal) *normal = best_n;
    return true;
}

// one vehicle against the line of sight (true: clear)
bool body_clear(const V3& a, const V3& b, const V3& dir, const Body& body) {
    const V3 v = body.m.pos - a;
    const float t = dot(v, dir);
    if (len2(dir * t - v) >= body.radius * body.radius) return true;   // the line misses the bounding sphere
    const Mat inv = inverse(body.m);
    const V3 la = xform(inv, a), lb = xform(inv, b), d = lb - la;
    // the segment's slab test, per-axis 1/d (FLT_MAX when |d| < ~1.5e-5)
    float t0 = 0, t1 = 1;
    const float o[3] = {la.x, la.y, la.z}, dd[3] = {d.x, d.y, d.z};
    const float lo[3] = {body.inf.x, body.inf.y, body.inf.z}, hi[3] = {body.sup.x, body.sup.y, body.sup.z};
    for (int k = 0; k < 3; ++k) {
        const float id = std::fabs(dd[k]) < 1.5e-5f ? kFltMax : 1.0f / dd[k];
        if (id == kFltMax) {
            if (o[k] < lo[k] || o[k] > hi[k]) return true;
            continue;
        }
        float e0 = (lo[k] - o[k]) * id, e1 = (hi[k] - o[k]) * id;
        if (e0 > e1) std::swap(e0, e1);
        t0 = std::max(t0, e0);
        t1 = std::min(t1, e1);
        if (t0 > t1) return true;
    }
    return false;
}

// the vehicles a camera box reacts to (AI cars, network cars, player cars, crashing traffic, checked traffic; plain
// traffic and the rest ignored)
bool camera_hits_type(BodyType t) {
    return t == BodyType::kAICar || t == BodyType::kNetworkCar || t == BodyType::kPlayerCar || t == BodyType::kCrashingTraffic ||
           t == BodyType::kCheckedTraffic;
}

// --- the screen effects ------------------------------------------------------------------------------------------------
// the flash (mode: 0 none, 2 the polaroid, 4 the revenge flash)
struct Flash {
    int mode = 0;
    float time = 0, length = 0;
    void polaroid() {   // a flash already running wins (this one is dropped)
        if (mode != 0) return;
        mode = 2, length = kTune.flash_len, time = 0;
    }
    void revenge() {    // the orange revenge flash
        if (mode != 0) return;
        mode = 4, length = kTune.flash_len, time = 0;
    }
    // the clock runs on real time (it keeps going through the simulation pause)
    float render(float real_dt, V3* rgb) {
        time += real_dt;
        if (mode != 2 && mode != 4) return 0;
        *rgb = flash_screen_rgb(mode == 2 ? kTune.polaroid_rgb : kTune.revenge_rgb);
        float a = flash_alpha(time, length);
        if (length <= time) mode = 0, a = 0;
        return a;
    }
};

// the cameras (updated in this order each frame). kGame is the game's race camera (Input::game); kHold is ours (the
// still pose of the hold rule).
enum Beh : int { kGame = 0, kOrbit = 2, kLooseOrbit = 3, kRoadside = 4, kMounted = 5, kLaneCar = 6, kDropShot = 15,
                 kHold = 16, kBlend = 23, kWave = 31 };
const char* beh_name(int b) {
    switch (b) {
    case kGame: return "game camera";
    case kOrbit: return "orbit";
    case kLooseOrbit: return "loose orbit";
    case kRoadside: return "roadside camera";
    case kMounted: return "camera on the attacker";
    case kLaneCar: return "camera car";
    case kDropShot: return "drop shot";
    case kHold: return "hold";
    default: return "?";
    }
}

struct Cam {   // a camera: the view transform and the FOV (degrees)
    Mat m;
    float fov = 60.0f;
};

enum class St { kOff, kTakedown, kRevenge, kSignature };
// the standard takedown's stages
enum TdMode { kTdOff, kTdBlendIn, kTdEstablish, kTdEstablishBlocked, kTdToDrop, kTdDrop, kTdDropBlocked,
              kTdEnd };
// the revenge takedown's stages
enum RvMode { kRvBlendIn, kRvPass, kRvTurnBack, kRvPause, kRvOrbit, kRvVeer, kRvEnd };
// the signature takedown's stages
enum SgMode { kSgOff, kSgBlendIn, kSgOrbit, kSgToPolaroid, kSgFrozen, kSgEnd };

const char* const kTdNames[] = {"inactive", "blend in", "establishing shot", "establishing shot (blocked)",
                                "to the drop shot", "drop shot", "drop shot (blocked)", "back to the game camera"};
const char* const kRvNames[] = {"blend in", "watch the pass", "turn back to the attacker", "pause", "orbit the attacker",
                                "veer", "back to the game camera"};
const char* const kSgNames[] = {"inactive", "blend in", "orbit", "to the polaroid", "polaroid (frozen)",
                                "back to the game camera"};

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// The pieces open for the tests
std::uint32_t Random::next() {
    a = std::uint32_t(std::int32_t(a) >> 16) + (a << 16);
    a += b;
    b += a;
    return a;
}

DropPlace drop_place(const Tune::DropShot& d, float speed) {   // one table row's placement
    DropPlace p;
    p.side = d.distance * std::sin(d.angle * kDegToRad);
    p.ahead = speed * kTune.ahead_k1 * kTune.ahead_k2 / kTune.ahead_div + kTune.ahead_add;
    p.angle = std::atan(p.side / p.ahead) * kRadToDeg;
    p.distance = p.ahead / std::cos(p.angle * kDegToRad);
    return p;
}

float ease(float t) {   // the blends' ease in and out: smoothstep applied twice
    float s = t * t * (3 - 2 * t);
    s = s * s * (3 - 2 * s);
    return s;
}

float apply_wave(float t, const Tune::Wave& w) {   // one camera wave (absolute t, half-cycles per second)
    if (t < w.start) return 0;
    float amp = w.amp;
    if (w.len > 0) {
        const float u = (t - w.start) / w.len;
        amp *= w.decay < 0 ? std::pow(u, -w.decay) : std::pow(1 - u, w.decay);
    }
    float v = amp * std::sin(w.freq * t * kPi);
    if (w.comb != 0) v *= std::sin(w.comb * t * kPi);
    return v;
}

float flash_alpha(float t, float len) {   // the polaroid / revenge flash: full, then a cubic fade
    if (t < kTune.flash_full) return 1.0f;
    const float u = (len - t) * (1.0f / len);
    return u * u * u;
}

V3 flash_screen_rgb(const V3& rgb) {   // the flash's colour on screen: RGB = min(rgb * 127.95, 255.9) truncated, of 255
    auto c = [](float v) { return std::floor(std::min(v * kTune.ps2_rgb_scale, kTune.ps2_rgb_cap)) / 255.0f; };
    return {c(rgb.x), c(rgb.y), c(rgb.z)};
}

// ---------------------------------------------------------------------------------------------------------------------
struct Director::Impl {
    // the frame's input, and the cars as last known (a car that left the feed keeps its last state)
    const Input* in = nullptr;
    const World* world = nullptr;
    Car vic, atk;

    // --- the camera and the active cameras ----------------------------------------------------------------------------
    Cam cam;                        // the camera on screen
    std::uint32_t active = 0;       // bit b: camera b is active
    int main = kGame;               // the camera shown
    float cam_time = 0;             // the blends' clock (real time)
    std::uint32_t cut = 0;
    bool wants_cut[32] = {};        // per camera: it asks for a cut away (its view is blocked)
    Mat last_good;
    float last_good_fov = 60.0f;

    // --- the cameras' state --------------------------------------------------------------------------------------------
    Cam hold;                       // kHold's pose

    struct DropCam {                // the drop shot
        Mat m;                      // its camera
        V3 loa, prev_look;          // the line of action, the last look-at
        V3 los_a, los_b;            // the last line of sight cleared of vehicles
        float angle = 0, distance = 0, fov = 0, dutch = 0, running = 0;
        int side = 2;               // the side picked: left 0, right 1, none yet 2
        bool car_relative = true, refresh = true, los = false, occluded = false, dead_stop = false;
    } dropcam;

    struct LaneCar {                // the camera car
        Mat rig;
        V3 focus, old_track;        // the lagging aim point, the victim's last position
        V3 start, left_target, right_target;
        LaneSeg seg;
        float itime = 0, total = 0, speed = 0, placement = 0.5f, closest_z = kFltMax, displacement = 0;
        int last_push_side = 2;     // the side of the last dodge (2 at the start; a new shot leaves it)
        std::uint32_t last_push_body = 0;
        bool have_last_push = false, collided = false;
        int dir = -1;               // the direction along the lane (+1 / -1)
    } lanecar;

    struct Mount {                  // the camera on the attacker (mounts set on the attacker's car)
        Mat m;
        V3 point;                   // the mount in use (car-local)
        V3 points[5];               // left, left control, centre, right control, right
        int current = 2;
        bool shake = true;
    } mount;

    struct Roadside {               // the roadside camera
        Mat m;
        V3 focus, old;
        float time_for_pass = 1.0f, distance = 5.0f;
        Random rng;
        bool paused = false;        // written by the revenge takedown, read by nobody (kept for fidelity)
    } roadside;

    struct Orbit {                  // the orbit
        Mat rig;
        float rotation = 0, start = 0, direction = 1, speed = 0, height = 0, radius = 0, focus_y = 0;
        bool paused = false;
    } orbit;

    struct Loose {                  // the loose orbit
        Mat rig, cam_m;             // the rig, the camera (its box's frame)
        V3 focus;
        Random rng;
        float rotation = 0, start = 0, direction = 1, speed = 0, height = 0, radius = 0, focus_y = 0;
        float bank = 0, bank_min = 0, bank_max = 0, bank_speed = 0, time_to_change = 0, time = 0, veer_scale = 1;
        bool paused = false, veer = false;
    } loose;

    struct Blend {                  // the blend (eased in and out, on real time)
        Cam c[2];
        int from = kGame, to = kGame;
        float start = 0, length = 0;
    } blend;

    struct WaveFx {                 // the wave (type 1: the FOV punch, 7: the wind shake)
        int type = 1;
        bool real_time = false;     // on real time (else world time)
        float time = 0, length = 0, scale = 1;
    } fx;

    // --- the state ------------------------------------------------------------------------------------------------------
    St st = St::kOff;
    int mode = 0;
    bool changed = false;           // the stage has just changed (its entry runs next)
    float running = 0;              // the sequence's running time (real time)
    Random rng;                     // the drop shots' generator
    Kind kind = Kind::kTakedown;
    bool road_rage = false;
    // the end (our rule): Revenge's return to the race camera waits for the game's race camera
    bool ending = false;            // the sequence is over (its return, or a car that left the feed)
    bool holding = false;
    float hold_len = 0;             // the return to do once the race camera is back (0: a cut)
    int hold_from = kHold;

    // --- the screen effects ---------------------------------------------------------------------------------------------
    Flash flash;
    int wash_state = 0;             // the wash: 0 none, 1 fading in, 2 fading out, 3 full
    bool paused = false;            // the simulation pause (asked for by the revenge / signature takedowns)

    mutable std::string name;

    // ======================================================================================================================
    // The world (World::nearest stands in for every line test against the track; the surface types the camera checks
    // skip can't be told apart in B3's drawn track: none skipped)
    bool world_hit(const V3& a, const V3& b, Hit* h = nullptr) const {
        if (!world || !world->nearest) return false;
        Hit tmp;
        return world->nearest(a, b, h ? h : &tmp);
    }
    // the ground under p (p unchanged when nothing is hit)
    V3 ground_under(V3 p) const {
        Hit h;
        if (world_hit({p.x, p.y + kTune.ground_up, p.z}, {p.x, p.y - kTune.ground_down, p.z}, &h)) p.y = h.point.y;
        return p;
    }
    // the world between a and b, tested both ways
    bool world_between(const V3& a, const V3& b) const { return world_hit(a, b) || world_hit(b, a); }
    Viewport viewport() const { return world ? world->viewport : Viewport{}; }

    // the view cleared of the world: the near plane's four corners cast towards the look-at's depth; blocked: the camera
    // slides forward along its view axis. The corners share one t: the nearest hit's parameter on corner -> end (min),
    // then the furthest's on end -> corner (max), with Hit::t as the parameter (the plainest reading). The furthest hit
    // along end -> corner is the nearest along corner -> end, at 1 - t: one World::nearest per corner gives both.
    bool clear_view(Cam& c, const V3& look) const {
        const Viewport vp = viewport();
        const Mat m = c.m;
        const float depth = dot(look - m.pos, m.at) - vp.near_clip;
        const float hx = vp.near_clip * std::tan(vp.fov * 0.5f * kDegToRad) * vp.view_window;
        const float hy = hx / vp.aspect;
        const float cx[4] = {hx, -hx, -hx, hx}, cy[4] = {hy, hy, -hy, -hy};
        float t = 1.0f;
        for (int k = 0; k < 4; ++k) {
            const V3 s = m.pos + m.right * cx[k] + m.up * cy[k] + m.at * vp.near_clip;
            const V3 e = s + m.at * depth;
            Hit h;
            if (world_hit(s, e, &h)) {
                t = std::min(t, h.t);          // the nearest
                t = std::max(t, 1.0f - h.t);   // the furthest, on end -> corner
            }
        }
        if (t == 1.0f) return false;
        c.m.pos += norm(m.at) * ((1.0f - t) * depth);
        c.m = orthonormal(c.m);
        return true;
    }
    // the same with the focus d metres along the view axis
    bool clear_view_d(Cam& c, float d) const { return clear_view(c, c.m.pos + c.m.at * d); }

    // the push out of the walls: four padded near-plane corner lines from the camera; each hit pushes it out along the
    // hit's normal by the penetration + 0.1 (later corners start from the pushed point)
    bool push_out(Mat& m) const {
        const Viewport vp = viewport();
        const float hx = vp.near_clip * std::tan(vp.fov * 0.5f * kDegToRad) * vp.view_window;
        V3 c{hx + kTune.push_pad.x, hx / vp.aspect + kTune.push_pad.y, vp.near_clip + kTune.push_pad.z};
        bool hit = false;
        for (int i = 0; i < 4; ++i) {
            if (i == 2) c.y = -c.y;
            if (i == 1 || i == 3) c.x = -c.x;
            Hit h;
            if (world_hit(m.pos, m.pos + m.right * c.x + m.up * c.y + m.at * c.z, &h)) {
                m.pos += h.normal * (h.penetration + kTune.push_extra);
                hit = true;
            }
        }
        return hit;
    }
    // the ground snap (the drop shot's vehicle push, the camera car's step): +-5 m along the matrix's up
    void snap(Mat& m) const {
        Hit h;
        if (world_hit(m.pos + m.up * kTune.snap_reach, m.pos - m.up * kTune.snap_reach, &h))
            m.pos = h.point + h.normal * kTune.snap_offset;
    }
    // a vehicle's push on a camera against the ground normal under the body (a ray straight down): the projection is
    // returned only when it is ~0 (a push straight into the ground is cancelled); any other push is returned unchanged
    // (quirk, kept for fidelity)
    V3 ground_push(const Body& b, const V3& n) const {
        Hit h;
        V3 g{};
        if (world_hit(b.m.pos, b.m.pos - kY * kTune.ground_ray, &h)) g = h.normal;
        const float d = dot(-g, n);
        if (!(d > 0)) return n;
        const V3 r = n - (-g) * d;
        return len2(r) < kTune.still_eps ? r : n;
    }

    // ======================================================================================================================
    // The AI lanes (B3's lanes: segment s from rung s to rung s + 1)
    const Lanes* lanes() const { return world && world->lanes && !world->lanes->empty() ? world->lanes : nullptr; }
    bool seg_ok(const LaneSeg& s) const {
        const Lanes* L = lanes();
        if (!L || !(s.flags & 1) || s.lane < 0 || s.lane >= int(L->lanes.size())) return false;
        const Lanes::Lane& l = L->lanes[std::size_t(s.lane)];
        if (s.seg < 0 || s.seg >= int(l.segments)) return false;
        const std::size_t rungs = l.loops ? l.segments : std::size_t(l.segments) + 1;
        return l.rungs.size() >= rungs * 2 && l.type.size() >= l.segments;
    }
    const Lanes::Lane& lane_of(const LaneSeg& s) const { return lanes()->lanes[std::size_t(s.lane)]; }
    int type_of(const LaneSeg& s) const { return lane_of(s).type[std::size_t(s.seg)] & 7; }   // the segment's type
    static bool driveable(int type) { return type != 5 && type != 7; }                     // not a no-go segment
    V3 node(std::uint16_t i) const {
        const Lanes* L = lanes();
        return i < L->nodes.size() ? L->nodes[i] : V3{};
    }
    int rung_end(const LaneSeg& s) const {
        const Lanes::Lane& l = lane_of(s);
        return l.loops ? (s.seg + 1) % int(l.segments) : s.seg + 1;
    }
    V3 rung_left(const Lanes::Lane& l, int r) const { return node(l.rungs[std::size_t(r) * 2]); }
    V3 rung_right(const Lanes::Lane& l, int r) const { return node(l.rungs[std::size_t(r) * 2 + 1]); }
    V3 left_rung(const LaneSeg& s) const { return rung_left(lane_of(s), s.seg); }
    V3 right_rung(const LaneSeg& s) const { return rung_right(lane_of(s), s.seg); }
    // the segment's width: its wider end, edge to edge
    float seg_width(const LaneSeg& s) const {
        if (!seg_ok(s)) return 0;
        const Lanes::Lane& l = lane_of(s);
        const int e = rung_end(s);
        return std::max(len(rung_left(l, s.seg) - rung_right(l, s.seg)), len(rung_left(l, e) - rung_right(l, e)));
    }
    V3 centre(const LaneSeg& s) const {
        const Lanes::Lane& l = lane_of(s);
        const int e = rung_end(s);
        return (rung_left(l, s.seg) + rung_right(l, s.seg) + rung_left(l, e) + rung_right(l, e)) * 0.25f;
    }
    // the segment's direction: its start rung centre to its end rung centre
    V3 seg_forward(const LaneSeg& s) const {
        const Lanes::Lane& l = lane_of(s);
        const int e = rung_end(s);
        return norm((rung_left(l, e) + rung_right(l, e)) * 0.5f - (rung_left(l, s.seg) + rung_right(l, s.seg)) * 0.5f);
    }
    // the lane's direction about a segment: from the previous segment's centre to the next's, in the same lane (clamped
    // at a lane's ends)
    V3 avg_forward(const LaneSeg& s) const {
        const Lanes::Lane& l = lane_of(s);
        const int n = int(l.segments);
        LaneSeg p = s, q = s;
        p.seg = l.loops ? (s.seg + n - 1) % n : std::max(0, s.seg - 1);
        q.seg = l.loops ? (s.seg + 1) % n : std::min(n - 1, s.seg + 1);
        const V3 f = centre(q) - centre(p);
        return len2(f) > kTune.still_eps ? norm(f) : seg_forward(s);
    }
    LaneSeg neighbour(const LaneSeg& s, int side) const {   // the neighbour lane's segment (0 left, 1 right)
        const Lanes::Lane& l = lane_of(s);
        LaneSeg o;
        const std::size_t k = std::size_t(s.seg) * 2 + std::size_t(side);
        if (k >= l.next_lane.size() || k >= l.next_seg.size() || l.next_lane[k] == 0xFF) return o;
        o.lane = l.next_lane[k];
        o.seg = l.next_seg[k];
        o.flags = 1;
        return seg_ok(o) ? o : LaneSeg{};
    }
    // n segments along the lanes (the plainest reading): a step runs on in its lane (a looping lane wraps); off the
    // lane's end it continues from a neighbour lane's matching segment (left, then right); a step that lands on a no-go
    // segment, or can't go on, leaves the segment invalid
    LaneSeg walk(LaneSeg s, int n) const {
        const int dir = n < 0 ? -1 : 1;
        for (int i = 0; i < std::abs(n); ++i) {
            if (!seg_ok(s)) return LaneSeg{};
            const Lanes::Lane& l = lane_of(s);
            const int segs = int(l.segments);
            LaneSeg next = s;
            next.seg = s.seg + dir;
            if (l.loops) next.seg = (next.seg + segs) % segs;
            if (!seg_ok(next)) {
                next = LaneSeg{};
                for (int side = 0; side < 2 && !seg_ok(next); ++side) {
                    LaneSeg nb = neighbour(s, side);
                    if (!seg_ok(nb)) continue;
                    nb.seg += dir;
                    const Lanes::Lane& nl = lane_of(nb);
                    if (nl.loops) nb.seg = (nb.seg + int(nl.segments)) % int(nl.segments);
                    if (seg_ok(nb)) next = nb;
                }
                if (!seg_ok(next)) return LaneSeg{};
            }
            if (!driveable(type_of(next))) return LaneSeg{};
            s = next;
        }
        return s;
    }
    // the nearest driveable segment: of the segment, its lane's segments either side and its two
    // neighbour lanes' segments, the driveable one whose centre is nearest p (the segment unchanged if none is)
    LaneSeg nearest_driveable(const LaneSeg& s, const V3& p) const {
        if (!seg_ok(s)) return s;
        LaneSeg cand[5] = {s, s, s, neighbour(s, 0), neighbour(s, 1)};
        cand[1].seg -= 1;
        cand[2].seg += 1;
        const Lanes::Lane& l = lane_of(s);
        if (l.loops) for (int k = 1; k < 3; ++k) cand[k].seg = (cand[k].seg + int(l.segments)) % int(l.segments);
        LaneSeg best = s;
        float best_d = kFltMax;
        for (const LaneSeg& c : cand) {
            if (!seg_ok(c) || !driveable(type_of(c))) continue;
            const float d = len2(centre(c) - p);
            if (d < best_d) best_d = d, best = c;
        }
        return best;
    }
    // where p is on the segment: along (0 start rung .. 1 end rung) and across (0 left .. 1 right), unclamped
    void seg_coords(const LaneSeg& s, const V3& p, float* along, float* across, V3* left = nullptr, V3* right = nullptr) const {
        const Lanes::Lane& l = lane_of(s);
        const int e = rung_end(s);
        const V3 l0 = rung_left(l, s.seg), r0 = rung_right(l, s.seg), l1 = rung_left(l, e), r1 = rung_right(l, e);
        const V3 m0 = (l0 + r0) * 0.5f, m1 = (l1 + r1) * 0.5f, ax = m1 - m0;
        const float a = len2(ax) > kTune.still_eps ? dot(p - m0, ax) / len2(ax) : 0.0f;
        const V3 lp = lerp(l0, l1, a), rp = lerp(r0, r1, a), w = rp - lp;
        *along = a;
        *across = len2(w) > kTune.still_eps ? dot(p - lp, w) / len2(w) : 0.5f;
        if (left) *left = lp;
        if (right) *right = rp;
    }
    // the car's point on its lane: the point of the car's lane segment under it (along and across clamped to the
    // segment); with no lane, the ground under the car
    V3 lane_point(const Car& c) const {
        if (!seg_ok(c.lane)) return ground_under(c.m.pos);
        float a, x;
        V3 lp, rp;
        seg_coords(c.lane, c.m.pos, &a, &x);
        a = std::clamp(a, 0.0f, 1.0f);
        const Lanes::Lane& l = lane_of(c.lane);
        const int e = rung_end(c.lane);
        lp = lerp(rung_left(l, c.lane.seg), rung_left(l, e), a);
        rp = lerp(rung_right(l, c.lane.seg), rung_right(l, e), a);
        return lerp(lp, rp, std::clamp(x, 0.0f, 1.0f));
    }
    // where p is across the whole road (the leftmost neighbour lane's
    // left edge 0 .. the rightmost's right edge 1), at p's place along its own segment
    float road_across(const LaneSeg& s, const V3& p) const {
        float a, x;
        seg_coords(s, p, &a, &x);
        LaneSeg lm = s, rm = s;
        for (int k = 0; k < 8; ++k) { const LaneSeg n = neighbour(lm, 0); if (!seg_ok(n)) break; lm = n; }
        for (int k = 0; k < 8; ++k) { const LaneSeg n = neighbour(rm, 1); if (!seg_ok(n)) break; rm = n; }
        const Lanes::Lane& ll = lane_of(lm);
        const Lanes::Lane& rl = lane_of(rm);
        const V3 le = lerp(rung_left(ll, lm.seg), rung_left(ll, rung_end(lm)), a);
        const V3 re = lerp(rung_right(rl, rm.seg), rung_right(rl, rung_end(rm)), a);
        const V3 w = re - le;
        return len2(w) > kTune.still_eps ? dot(p - le, w) / len2(w) : 0.5f;
    }
    // the car's lane frame at its track point (the rows not orthogonal on a slope: kept for fidelity)
    Mat track_matrix(const Car& c) const {
        const V3 f = seg_ok(c.lane) ? seg_forward(c.lane) : c.m.at;   // (no lane: the car's forward; ours)
        Mat m;
        m.pos = lane_point(c);
        if (std::fabs(f.y) > 0.9f || len2(f) < kTune.still_eps) return m;
        m.right = norm(cross(kY, f));
        m.up = norm(cross(f, m.right));
        m.at = norm(flat(f));
        return m;
    }

    // ======================================================================================================================
    // The active cameras
    bool is_active(int b) const { return (active >> b) & 1u; }
    // the cameras that own a camera box now: the active ones and the two inside a running blend
    bool live(int b) const { return is_active(b) || (is_active(kBlend) && (blend.from == b || blend.to == b)); }

    void prepare(int b, Cam& c) {
        switch (b) {
        case kGame: game_update(c); break;
        case kHold: hold = c; break;
        case kOrbit: orbit_prepare(c); break;
        case kLooseOrbit: loose_prepare(c); break;
        case kRoadside: roadside_prepare(c); break;
        case kMounted: mount_prepare(c); break;
        case kLaneCar: wants_cut[kLaneCar] = false; break;   // (set up by lanecar_set)
        case kDropShot: drop_prepare(c); break;
        case kBlend: blend_prepare(c); break;
        case kWave: wave_prepare(); break;
        default: break;
        }
    }
    void update(int b, Cam& c, float wdt, float rdt) {
        switch (b) {
        case kGame: game_update(c); break;
        case kHold: c = hold; break;
        case kOrbit: orbit_update(c, wdt); break;
        case kLooseOrbit: loose_update(c, wdt); break;
        case kRoadside: roadside_update(c, wdt); break;
        case kMounted: mount_update(c, wdt); break;
        case kLaneCar: lanecar_update(c, wdt); break;
        case kDropShot: drop_update(c, wdt); break;
        case kBlend: blend_update(c, wdt, rdt); break;
        case kWave: wave_update(c, wdt, rdt); break;
        default: break;
        }
    }
    void release(int b) {   // (its cut request cleared; its box goes with live())
        wants_cut[b] = false;
    }
    void activate(int b) { prepare(b, cam); active |= 1u << b; }
    void deactivate(int b) { release(b); active &= ~(1u << b); }
    void deactivate_all() {
        for (int b = 0; b < 32; ++b) if (is_active(b)) deactivate(b);
    }
    // a hard cut to b
    void switch_to(int b, bool is_cut = true) {
        for (int i = 0; i < 32; ++i) if (is_active(i) && i != b) deactivate(i);
        activate(b);
        main = b;
        if (is_cut) ++cut;
    }

    // a blend from one camera to another over `length` s (eased, real time)
    void blend_to(int from, int to, float length) {
        if (!is_active(from)) { switch_to(to); return; }               // nothing on screen to blend from: a cut
        if (std::fabs(length) < kTune.blend_instant) { activate(to); return; }   // (from left on, main unchanged)
        if (from == to) return;
        blend.from = from, blend.to = to, blend.length = length;
        blend.start = cam_time;
        active &= ~(1u << from);                                        // (off without a release: the blend runs it)
        activate(kBlend);
    }
    void blend_prepare(Cam& c) {   // both from the camera on screen; the target places its camera
        blend.c[0] = c;
        blend.c[1] = c;
        prepare(blend.to, blend.c[1]);
    }
    float blend_scale() const { return (cam_time - blend.start) / blend.length; }   // 0..1 through the blend (unclamped)
    void blend_update(Cam& c, float wdt, float rdt) {
        const float t = blend_scale();
        update(blend.to, blend.c[1], wdt, rdt);                       // the target first, on its own camera
        if (t >= 1.0f) {                                                // the end: exactly the target's camera
            c = blend.c[1];
            deactivate(blend.from);
            active |= 1u << blend.to;                                  // (on without a new set-up)
            main = blend.to;
            deactivate(kBlend);
            if (blend.length < kTune.cut_blend) ++cut;                 // (a "0.01 s blend" is a cut)
            return;
        }
        const float s = ease(t);
        update(blend.from, blend.c[0], wdt, rdt);                     // the source keeps moving during the blend
        const V3 pos = blend.c[0].m.pos + (blend.c[1].m.pos - blend.c[0].m.pos) * s;
        c.m = rows_of(slerp(quat_of(blend.c[0].m), quat_of(blend.c[1].m), s), pos);
        c.fov = blend.c[0].fov + (blend.c[1].fov - blend.c[0].fov) * s;
    }

    // (re)starts the one wave with this type
    void start_wave(int type, bool real_time) {
        fx.type = type;
        fx.real_time = real_time;
        activate(kWave);
    }
    void wave_prepare() {
        fx.time = 0;
        fx.scale = 1;
        fx.length = fx.type == 1 ? kTune.sig_punch_len : kTune.wind_shake_len;
    }
    // the waves (degrees) about the camera's local Z, then Y, then X (successive rotations about the running matrix's
    // rows: the plainest reading), then the FOV wave added
    void wave_update(Cam& c, float wdt, float rdt) {
        fx.time += fx.real_time ? rdt : wdt;
        if (fx.time >= fx.length) { deactivate(kWave); return; }   // (no write this frame)
        const float t = fx.time;
        float ax = 0, ay = 0, az = 0, fov = 0;
        if (fx.type == 1) {
            fov = apply_wave(t, kTune.sig_fov);
        } else {
            ax = apply_wave(t, kTune.wind_x), ay = apply_wave(t, kTune.wind_y), az = apply_wave(t, kTune.wind_z);
        }
        ax *= fx.scale, ay *= fx.scale, az *= fx.scale, fov *= fx.scale;
        if (ax != 0 || ay != 0 || az != 0) {
            V3 r[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
            const float ang[3] = {ax, ay, az};
            for (int k = 2; k >= 0; --k) {
                if (ang[k] == 0) continue;
                const V3 axis = norm(r[k]);
                for (V3& row : r) row = turn(row, axis, ang[k] * kDegToRad);
            }
            Mat m = c.m;   // C' = M (x) C: the shake's rows in the camera's axes
            m.right = rotate(c.m, r[0]);
            m.up = rotate(c.m, r[1]);
            m.at = rotate(c.m, r[2]);
            c.m = orthonormal(m);
        }
        c.fov += fov;   // (no clamp here, as in Revenge)
    }

    // the game's race camera : Input::game, live
    void game_update(Cam& c) const {
        if (!in->game.valid) return;
        c.m = in->game.m;
        c.fov = in->game.fov;
    }

    // ======================================================================================================================
    // The drop shot
    void drop_set(float angle, float distance, bool car_relative, float fov, float dutch) {   // a new drop shot
        dropcam.angle = angle, dropcam.distance = distance, dropcam.car_relative = car_relative;
        dropcam.fov = fov, dropcam.dutch = dutch;
        dropcam.refresh = true;
        dropcam.los = false;
        dropcam.m = Mat{};
        ++cut;   // a cut
    }
    void drop_prepare(Cam& c) {
        dropcam.running = 0;
        dropcam.dead_stop = false;
        dropcam.side = 2;
        drop_aim(c, 0, true);
        // The occlusion test is not made here: the flag keeps the last refresh's value, which the drop shot's retry loop
        // reads (the plainest reading). The pull-in: the world between the player's car and the camera -> just in front
        // of the wall. (The first update's refresh places the camera again from scratch, so the pull-in is never seen:
        // kept for fidelity.)
        Hit h;
        if (world_hit(atk.m.pos, dropcam.m.pos, &h)) dropcam.m.pos = h.point + h.normal * kTune.drop_pull_in;
        wants_cut[kDropShot] = false;
    }
    // the placement along the victim's line of action
    void drop_aim(Cam& c, float dt, bool initial) {
        DropCam& s = dropcam;
        s.m = Mat{};
        const V3 car = vic.m.pos, vel = flat(vic.vel);
        if (initial) {
            s.loa = vel;
            s.prev_look = car;
            if (dot(vel, vel) < kTune.still_eps) {
                s.dead_stop = true;
                s.loa = flat(vic.m.at);
            } else {
                s.loa = norm(s.loa);
            }
        } else if (dot(vel, vel) >= kTune.still_eps) {
            s.loa = norm(s.loa + norm(vel) * (kTune.drop_loa_turn * dt));   // turns towards the velocity, 2 / s
        }
        // the yaw of the line of action: R_Y(theta) takes the z axis onto it
        const V3 l = norm(s.loa);
        float a = std::acos(std::clamp(dot(l, V3{0, 0, 1}), -1.0f, 1.0f)) * kRadToDeg;
        if (dot(cross(l, V3{0, 0, 1}), kY) < 0) a = 360.0f - a;
        const float theta = -a;
        float phi = theta;
        switch (s.side) {
        case 2: {   // none yet: chosen once (at the set-up). Quirk, kept for fidelity: the probes test pure +-90 degree
                    // points, so the table's negative-side shots (320, 270) land opposite the side tested clear
            const Mat r = rot_y(theta);
            const V3 off_a = r.right * s.distance, off_b = -r.right * s.distance;
            Hit ha, hb;
            const bool hit_a = world_hit(car, ground_under(car + off_a), &ha);
            const bool hit_b = !hit_a ? false : world_hit(car, ground_under(car + off_b), &hb);
            if (!hit_a) phi = theta + s.angle, s.side = 0;
            else if (!hit_b) phi = theta - s.angle, s.side = 1;
            else if (len2(car - hb.point) < len2(car - ha.point)) phi = theta + s.angle, s.side = 0;
            else phi = theta - s.angle, s.side = 1;
            break;
        }
        case 0: phi = theta + s.angle; break;
        default: phi = theta - s.angle; break;
        }
        const V3 raw = car + rot_y(phi).at * s.distance;
        const V3 ground = ground_under(raw);
        V3 pos{raw.x, ground.y + kTune.drop_ground_offset, raw.z};
        V3 look = car;   // the look-at is the victim's position, undamped
        s.prev_look = car;
        if (!s.los) s.los_a = pos, s.los_b = look;
        V3 ma, mb;
        if (!vehicles_clear(s.los_a, s.los_b, vic.index, &ma, &mb)) {
            pos = ma, look = mb;
            s.los_a = ma, s.los_b = mb;
            s.los = true;   // latched until the next drop shot
        }
        Mat m = look_at(pos, look);
        if (s.dutch != 0) {   // the dutch: a roll about the view axis (D x rotation)
            const float d = s.dutch * kDegToRad, cd = std::cos(d), sd = std::sin(d);
            const V3 r = m.right, u = m.up;
            m.right = r * cd + u * sd;
            m.up = r * -sd + u * cd;
        }
        s.m = m;
        c.m = m;
        c.fov = s.fov;
    }
    // the vehicles (not the world) on the line of sight; each blocking one raises the line's start 0.5 m. Three groups
    // on World::bodies (the plainest reading: the crashing bodies when the player's car is crashing, then the traffic,
    // then the race cars but the victim)
    bool vehicles_clear(V3 a, V3 b, int ignore, V3* out_a, V3* out_b) const {
        if (!world) return true;
        V3 dir = norm(b - a);
        bool clear = true;
        auto test = [&](const Body& body) {
            if (!body_clear(a, b, dir, body)) {
                clear = false;
                a.y += kTune.los_raise;
                dir = norm(b - a);
            }
        };
        if (atk.crashing) for (const Body& body : world->bodies) if (body.crashing) test(body);
        for (const Body& body : world->bodies) if (body.race_car < 0) test(body);
        for (const Body& body : world->bodies) if (body.race_car >= 0 && body.race_car != ignore) test(body);
        if (!clear) *out_a = a, *out_b = b;
        return clear;
    }
    void drop_update(Cam& c, float dt) {
        if (dropcam.refresh || dropcam.car_relative) {
            drop_aim(c, dt, false);
            dropcam.occluded = world_hit(c.m.pos, vic.m.pos);   // the world between the camera and the victim
            // (the view clearing would run before the camera write, so its push is discarded: skipped)
            c.m = dropcam.m;
            dropcam.refresh = false;
            dropcam.running += dt;
            return;
        }
        c.m = dropcam.m;   // frozen: only the world near-plane resolve towards the frozen look-at moves the drawn camera
        clear_view(c, dropcam.prev_look);
    }
    void drop_collide(const Body& b) {   // a vehicle against the camera's box
        float depth;
        V3 n;
        if (!box_box(obb(b.m, b.inf, b.sup), obb(dropcam.m, kTune.drop_box_inf, kTune.drop_box_sup), &depth, &n)) return;
        n = ground_push(b, n);
        dropcam.m.pos -= n * (depth + depth);
        snap(dropcam.m);
    }

    // ======================================================================================================================
    // The camera car: a camera driving down the victim's lane towards it, looking at a lagging point on it
    bool lanecar_set(float time, float distance, bool positive) {
        LaneCar& k = lanecar;
        k.speed = distance / time;
        k.placement = kTune.lane_car_placement;
        k.closest_z = kFltMax;
        k.dir = positive ? 1 : -1;
        k.have_last_push = false;
        const V3 victim = vic.m.pos;
        if (!seg_ok(vic.lane)) return false;
        k.seg = nearest_driveable(vic.lane, victim);   // (whether it found one is not checked: kept for fidelity)
        int n = 0;
        float dist = 0;
        V3 L, R;
        for (;;) {
            k.seg = walk(k.seg, -k.dir);
            if (!seg_ok(k.seg)) return false;
            L = left_rung(k.seg), R = right_rung(k.seg);
            ++n;
            dist = len(victim - lerp(L, R, k.placement));
            if (dist < distance) {
                if (n >= kTune.lane_car_max_segments) return false;
                continue;
            }
            if (n >= kTune.lane_car_max_segments) return false;
            break;
        }
        const V3 P = lerp(L, R, k.placement);
        k.seg = walk(k.seg, k.dir);   // one back towards the victim
        if (!seg_ok(k.seg)) return false;
        k.left_target = left_rung(k.seg);
        k.right_target = right_rung(k.seg);
        const V3 T = lerp(k.left_target, k.right_target, k.placement);
        const float step = len(P - T);
        const float f = step > 1e-6f ? (dist - distance) / step : 0.0f;   // the overshoot as a share of the step
        const V3 up{0, kTune.lane_car_height, 0};
        const V3 L2 = lerp(L, k.left_target, f) + up, R2 = lerp(R, k.right_target, f) + up;
        k.left_target += up;
        k.right_target += up;
        k.rig.pos = k.start = lerp(L2, R2, k.placement);
        const V3 fwd = avg_forward(k.seg) * float(k.dir);
        k.rig = look_at(k.rig.pos, k.rig.pos + fwd);
        lanecar_new_leg();
        k.focus = k.old_track = victim;   // the aim point starts on the victim
        return true;
    }
    void lanecar_new_leg() {   // a new leg: the time to the target at the car's speed
        LaneCar& k = lanecar;
        const V3 T = lerp(k.left_target, k.right_target, k.placement);
        k.itime = 0;
        k.start = k.rig.pos;
        k.total = len(k.rig.pos - T) / k.speed;
    }
    // the next target, two segments on. Off the lane: a cut is requested and the last targets are kept (the sequence
    // leaves the shot the next frames anyway)
    void lanecar_next_target() {
        LaneCar& k = lanecar;
        k.start = k.rig.pos;
        const LaneSeg n = walk(k.seg, 2 * k.dir);
        if (!seg_ok(n)) {
            wants_cut[kLaneCar] = true;
            return;
        }
        k.seg = n;
        k.left_target = left_rung(k.seg) + V3{0, kTune.lane_car_height, 0};
        k.right_target = right_rung(k.seg) + V3{0, kTune.lane_car_height, 0};
    }
    void lanecar_update(Cam& c, float dt) {
        LaneCar& k = lanecar;
        if (!wants_cut[kLaneCar]) {   // once a cut is requested the rig stops
            // the drive: the rig faces its target segment's lane direction and drives on
            k.itime += dt;
            const float t = k.itime / k.total;
            if (t >= 1.0f) {
                lanecar_next_target();
                lanecar_new_leg();
                k.itime = dt;
            }
            const V3 fwd = avg_forward(k.seg) * float(k.dir);   // orientation only
            const V3 p = k.rig.pos;
            k.rig = look_at(p, p + fwd);
            k.rig.pos += k.rig.at * (k.speed * dt);
            // the dodge
            if (k.collided) {
                const float reach = k.closest_z > 0 ? kTune.lane_car_reaction_sup.z : kTune.lane_car_reaction_inf.z;
                k.displacement *= std::clamp(1.0f - k.closest_z / reach, kTune.lane_car_push_min, 1.0f);
                k.displacement = std::clamp(k.displacement, -dt * kTune.lane_car_side_speed, dt * kTune.lane_car_side_speed);
                const float w = seg_width(k.seg);
                if (w > 0) k.placement += k.displacement / w;
                k.placement = std::clamp(k.placement, kTune.lane_car_place_min, kTune.lane_car_place_max);
                k.rig.pos += k.rig.right * k.displacement;   // always (also when clamped)
            }
            k.collided = false;
            k.closest_z = kFltMax;
        }
        k.focus += (vic.m.pos - k.old_track) * kTune.lane_car_follow;   // the lagging aim point
        k.old_track = vic.m.pos;
        snap(k.rig);        // 0.5 m off the surface found within +-5 m along the rig's up
        push_out(k.rig);    // out of the walls (no cut)
        c.m = look_at(k.rig.pos, k.focus);   // (the FOV is left as it is)
    }
    void lanecar_collide(const Body& b) {   // a vehicle near the camera car
        LaneCar& k = lanecar;
        float depth;
        V3 n;
        const Obb body = obb(b.m, b.inf, b.sup);
        if (wants_cut[kLaneCar]) {   // a cut already requested: shove the frozen camera out of the car
            if (!box_box(body, obb(k.rig, kTune.lane_car_body_inf, kTune.lane_car_body_sup), &depth, &n)) return;
            n = ground_push(b, n);
            k.rig.pos -= n * (depth + depth);
            return;
        }
        if (!box_box(body, obb(k.rig, kTune.lane_car_reaction_inf, kTune.lane_car_reaction_sup), &depth, &n)) return;
        if (box_box(body, obb(k.rig, kTune.lane_car_body_inf, kTune.lane_car_body_sup), nullptr, nullptr))
            wants_cut[kLaneCar] = true;
        k.collided = true;
        const V3 d = b.m.pos - k.rig.pos;   // from the body's origin
        const float z = dot(d, k.rig.at);
        if (k.closest_z < z) return;
        k.closest_z = z;
        const float x = dot(d, k.rig.right);
        k.displacement = x > 0 ? (kTune.lane_car_reaction_sup.x - x) * 2.0f : (kTune.lane_car_reaction_inf.x + x) * 2.0f;
        if (!k.have_last_push || k.last_push_body != b.id) {   // the first frame with this body
            k.have_last_push = true;
            k.last_push_body = b.id;
            const float side = dot(b.vel, k.rig.right);
            if (std::fabs(side) > kTune.lane_car_escape && (side > 0 ? k.displacement > 0 : k.displacement < 0))
                k.displacement = -k.displacement;
            k.last_push_side = k.displacement > 0 ? 0 : 1;
        } else if ((k.last_push_side == 0 && k.displacement < 0) || (k.last_push_side == 1 && k.displacement > 0)) {
            k.displacement = -k.displacement;   // the same body again: keep the side chosen
        }
    }

    // ======================================================================================================================
    // The camera on the attacker: a mount on the attacker's car, looking at the victim
    void mount_set() {
        Mount& a = mount;
        a.point = V3{};
        const V3 sup = atk.sup, inf = atk.inf;
        // (the mounts from the attacker's box)
        const V3 left{inf.x - kTune.mount_side_out, sup.y * kTune.mount_side_height, sup.z * kTune.mount_front};
        const V3 centre{0.0f, sup.y + kTune.mount_roof, sup.z * kTune.mount_front};
        const V3 ctrl{left.x, centre.y, (left.z + centre.z) * 0.5f};
        const V3 left_control = lerp(lerp(left, ctrl, 0.5f), lerp(ctrl, centre, 0.5f), 0.5f);   // the Bezier at 0.5
        a.points[0] = left;
        a.points[1] = left_control;
        a.points[2] = centre;
        a.points[3] = {-left_control.x, left_control.y, left_control.z};
        a.points[4] = {-left.x, left.y, left.z};
        mount_choose();   // with the FOV on screen now (the game camera's)
        cam.fov = kTune.mount_fov;   // the camera's FOV: 60
        a.shake = true;
        wants_cut[kMounted] = false;
    }
    // which mount. Quirk, kept for fidelity: the angle test compares the attacker's WORLD backwards axis with a vector in
    // the attacker's LOCAL space (right only while the attacker faces along world +z)
    void mount_choose() {
        Mount& a = mount;
        const float half_fov = cam.fov * 0.5f;
        const Mat& w = atk.m;
        const V3 local = xform(inverse(w), vic.m.pos);
        const float x = local.x;
        if (std::fabs(x) < atk.sup.x) {
            a.current = 2, a.point = a.points[2];
            return;
        }
        const V3 back = norm(-w.at);
        if (x < 0) {
            const float ang = std::acos(std::clamp(dot(back, norm(local - a.points[0])), -1.0f, 1.0f)) * kRadToDeg;
            a.current = ang < half_fov ? 0 : 3;
        } else {
            const float ang = std::acos(std::clamp(dot(back, norm(local - a.points[4])), -1.0f, 1.0f)) * kRadToDeg;
            a.current = ang < half_fov ? 4 : 1;
        }
        a.point = a.points[a.current];
    }
    void mount_prepare(Cam& c) {   // the set-up: FOV 60
        wants_cut[kMounted] = false;
        c.fov = kTune.mount_fov;
    }
    void mount_update(Cam& c, float dt) {
        (void)dt;
        Mount& a = mount;
        a.m.pos = xform(atk.m, a.point);   // rigid mount, every frame
        a.m = look_at(a.m.pos, vic.m.pos);  // world up, no roll, no smoothing
        if (a.shake) {   // the wind shake (full 2.0 at 0 m falling to 0.1 at 3 m)
            const float k = 1.0f - std::min(len(vic.m.pos - a.m.pos), kTune.mount_shake_range) / kTune.mount_shake_range;
            if (!is_active(kWave)) start_wave(7, false);   // the wind shake, on world time
            fx.scale = std::max(k * kTune.mount_shake_k, kTune.mount_shake_min);
        }
        // the world check around the lens, every frame (blocked: a cut)
        const V3 r = a.m.right * kTune.mount_block_side, u = a.m.up;
        const V3 p = a.m.pos;
        if (world_between(p - r, p + r) || world_between(p + u * kTune.mount_block_up, p - u * kTune.mount_block_down))
            wants_cut[kMounted] = true;
        c.m = a.m;   // (no FOV write in this mode)
    }
    void mount_collide(const Body& b) {   // HandleObjectCollision: a hit steps the mount up (no cut)
        if (b.race_car >= 0 && b.race_car == atk.index) return;   // our own car
        const float h = kTune.mount_cube;
        if (!box_box(obb(b.m, b.inf, b.sup), obb(mount.m, V3{-h, -h, -h}, V3{h, h, h}), nullptr, nullptr)) return;
        Mount& a = mount;
        switch (a.current) {
        case 0: a.current = 3, a.point = a.points[3]; break;
        case 1:
        case 3: a.current = 2, a.point = a.points[2]; break;
        case 4: a.current = 1, a.point = a.points[1]; break;
        default: a.point = kTune.mount_safe; break;   // centre -> the fallback mount (the index stays centre)
        }
    }

    // ======================================================================================================================
    // The roadside camera: the victim drives past it
    float height_above_world(const Car& c) const {   // the height above the ground
        Hit h;
        return world_hit(c.m.pos, c.m.pos - kY * kTune.ground_ray, &h) ? c.m.pos.y - h.point.y : 0.0f;
    }
    void roadside_prepare(Cam& c) {
        Roadside& p = roadside;
        wants_cut[kRoadside] = false;
        const float height = height_above_world(vic);
        const V3 to_victim = vic.m.pos - atk.m.pos;
        V3 dir = vic.vel;
        if (len2(dir) < kTune.still_eps) dir = vic.m.at;
        p.focus = vic.m.pos + vic.vel * p.time_for_pass;   // where the victim will be (raw velocity)
        V3 side = cross(kY, dir);
        if (len2(side) < kTune.still_eps) side = vic.m.right;
        if (dot(side, to_victim) > 0) side = -side;        // the attacker's side of the victim
        side = norm(side) * p.distance;
        V3 pos = p.focus + side;
        if (height > kTune.pass_airborne) pos.y -= height * kTune.pass_low;
        else pos.y += kTune.pass_up;
        if (dot(p.focus - pos, vic.m.pos - pos) < 0) p.focus = vic.m.pos;
        p.m = look_at(pos, p.focus);
        c.fov = kTune.pass_fov;
        c.m = p.m;
        p.old = vic.m.pos;
        clear_view_d(c, len(pos - p.focus));
    }
    void roadside_update(Cam& c, float dt) {
        Roadside& p = roadside;
        const V3 delta = vic.m.pos - p.old;
        V3 pos = p.m.pos;
        // the drift (per frame, not dt-scaled)
        if (len2(p.focus + delta - p.old) > len2(p.focus - p.old)) {
            p.focus -= delta * kTune.pass_back;   // the car still coming: the focus slides back towards it
        } else {
            p.focus += delta * kTune.pass_focus;  // it has passed: focus 40 %, camera 20 %
            pos += delta * kTune.pass_cam;
        }
        // the FOV (per frame): narrows while the car is near the focus, widens as it leaves
        const float d = len(p.focus - vic.m.pos);
        const float k = kTune.pass_fov_k - std::min(d, kTune.pass_fov_d) * kTune.pass_fov_k * 0.5f;
        c.fov = std::min(std::max(c.fov - k, kTune.pass_fov_min), kTune.pass_fov_max);
        // the hand-held jitter: a random walk on the position (x, y, z drawn in that order)
        const float jx = p.rng.unit() * kTune.pass_jitter - kTune.pass_jitter * 0.5f;
        const float jy = p.rng.unit() * kTune.pass_jitter - kTune.pass_jitter * 0.5f;
        const float jz = p.rng.unit() * kTune.pass_jitter - kTune.pass_jitter * 0.5f;
        pos += V3{jx, jy, jz};
        if (dot(p.focus - pos, vic.m.pos - pos) < 0) p.focus = vic.m.pos;
        p.m = look_at(pos, p.focus);   // the orientation before the distance keeping
        const V3 fwd = p.m.at;
        const float cur = len(pos - p.focus);
        if (cur < p.distance) pos -= fwd * ((p.distance - cur) * dt);
        else if (p.distance * 2 < cur) pos += fwd * (kTune.pass_approach * dt);
        p.m.pos = pos;
        c.m = p.m;
        p.old = vic.m.pos;
        clear_view_d(c, len(pos - p.focus));
    }

    // ======================================================================================================================
    // The orbit's and the loose orbit's shared pieces
    // the camera's place on the circle at `rotation`: the rig follows the car's lane point; the camera is snapped 1 m
    // above the first surface below it
    V3 orbit_position(Mat& rig, float rotation, float height, float radius, const Car& car) const {
        const V3 t = lane_point(car), p = car.m.pos;
        const float a = rotation * kDegToRad;
        rig.pos = {p.x, t.y + std::min(p.y - t.y, kTune.orbit_max_height - height), p.z};
        const V3 c = xform(rig, {radius * std::sin(a), height, radius * std::cos(a)});
        return ground_under(c - kY) + kY;
    }
    // the first placement (angle 0, no ground snap; car.y here where the update uses the track's y)
    void orbit_first(Cam& c, Mat& rig, float height, float radius, float focus_y, const Car& car) const {
        rig = track_matrix(car);
        const V3 t = rig.pos, p = car.m.pos;
        rig.pos = {p.x, p.y + std::min(p.y - t.y, kTune.orbit_max_height - height), p.z};
        const V3 pos = xform(rig, {0, height, radius});
        c.m = look_at(pos, p + V3{0, focus_y, 0});
    }

    // the orbit's set-up for the signature takedown: round the victim
    void orbit_setup() {
        Orbit& r = orbit;
        r.focus_y = 0;
        r.height = kTune.orbit_height;
        r.radius = kTune.orbit_radius;
        const bool lane = seg_ok(vic.lane);
        const bool normal = !lane || driveable(type_of(vic.lane));
        const float offset = normal ? kTune.orbit_offset : kTune.orbit_offset_nogo;
        r.speed = kTune.orbit_speed;
        // the side: from the lane-change neighbours (no lane data: as if there were none -- ours)
        bool flag = false;
        if (lane) {
            const bool has_left = seg_ok(neighbour(vic.lane, 0)), has_right = seg_ok(neighbour(vic.lane, 1));
            if (!has_left) flag = false;
            else if (!has_right) flag = true;
            else {
                const float f = road_across(vic.lane, vic.m.pos);
                flag = normal ? f > 0.5f : f < 0.5f;
            }
        }
        if (flag) r.direction = 1.0f, r.start = 180.0f - offset;
        else r.direction = -1.0f, r.start = 180.0f + offset;
    }
    void orbit_prepare(Cam& c) {
        Orbit& r = orbit;
        wants_cut[kOrbit] = false;
        c.fov = kTune.orbit_fov;
        r.rotation = r.start;
        orbit_first(c, r.rig, r.height, r.radius, r.focus_y, vic);   // the rig's rows are fixed for the whole shot
        r.paused = false;
    }
    void orbit_update(Cam& c, float dt) {
        Orbit& r = orbit;
        c.fov = kTune.orbit_fov;
        const V3 focus = vic.m.pos + V3{0, r.focus_y, 0};
        if (!r.paused) r.rotation += r.direction * (r.speed * dt);
        V3 p = orbit_position(r.rig, r.rotation, r.height, r.radius, vic);
        c.m = look_at(p, focus);
        if (clear_view_d(c, len(p - focus))) {
            r.direction = -r.direction;   // a permanent reversal, then a search round the circle for a clear spot
            const float step = r.direction * (r.speed * dt);
            const int n = step != 0 ? int(std::min(std::fabs(360.0f / step), float(kTune.orbit_search_cap))) : 0;
            for (int i = 0; i < n; ++i) {
                r.rotation += step;
                p = orbit_position(r.rig, r.rotation, r.height, r.radius, vic);
                c.m = look_at(p, focus);
                if (!clear_view_d(c, len(p - focus))) break;
            }
            if (n > 0) ++cut;
        }
    }

    // The loose orbit: a banking circle round the attacker in the revenge takedown
    void loose_new_bank() {   // a new bank period
        Loose& l = loose;
        l.time_to_change = l.bank_min + (l.bank_max - l.bank_min) * l.rng.unit();
    }
    void loose_prepare(Cam& c) {
        Loose& l = loose;
        wants_cut[kLooseOrbit] = false;
        c.fov = kTune.orbit_fov;
        l.rotation = l.start;
        orbit_first(c, l.rig, l.height, l.radius, l.focus_y, atk);
        l.bank = 0;
        l.time = 0;
        l.focus = atk.m.pos + V3{0, l.focus_y, 0};
        l.cam_m = c.m;
        l.veer_scale = 1.0f;
        l.paused = l.veer = false;
        loose_new_bank();
    }
    // a look-at rolled about the view axis (the y axis turned by the bank about the view direction)
    static Mat banked_look_at(const V3& pos, const V3& focus, float bank_deg) {
        const float b = bank_deg * kDegToRad, s = std::sin(b), k = std::cos(b), t = 1 - k;
        const V3 d = norm(pos - focus);
        const V3 up_hint{t * d.x * d.y - s * d.z, k + t * d.y * d.y, t * d.y * d.z + s * d.x};
        return look_at(pos, focus, norm(up_hint));
    }
    void loose_update(Cam& c, float dt) {
        Loose& l = loose;
        c.fov = kTune.orbit_fov;
        if (!l.veer) {
            l.focus = atk.m.pos;
        } else {   // the veer: the aim point coasts on, the coast decaying per frame
            l.veer_scale *= kTune.loose_veer_decay;
            l.focus += atk.vel * (dt * l.veer_scale);
        }
        l.focus.y += l.focus_y;
        if (!l.paused) {
            l.rotation += l.direction * (l.speed * dt);
            float k = std::cos((l.time / l.time_to_change * 360.0f + 90.0f) * kDegToRad);
            k = k < 0 ? k * -k : k * k;   // signed square
            l.bank += l.bank_speed * dt * k;
            l.time += dt;
            if (l.time > l.time_to_change) {
                l.time -= l.time_to_change;
                loose_new_bank();
            }
        }
        V3 p = orbit_position(l.rig, l.rotation, l.height, l.radius, atk);
        c.m = banked_look_at(p, l.focus, l.bank);
        l.cam_m = c.m;
        if (clear_view_d(c, len(p - l.focus))) {
            for (int i = 0; i < 4; ++i) {   // jump 90 degrees at a time, up to four tries; no direction flip
                l.rotation += kTune.loose_retry;
                p = orbit_position(l.rig, l.rotation, l.height, l.radius, atk);
                c.m = banked_look_at(p, l.focus, l.bank);
                l.cam_m = c.m;
                ++cut;
                if (!clear_view_d(c, len(p - l.focus))) break;
            }
        }
    }
    void loose_collide(const Body& b) {   // a car touching the camera raises the orbit
        if (box_box(obb(b.m, b.inf, b.sup), obb(loose.cam_m, kTune.loose_box_inf, kTune.loose_box_sup), nullptr, nullptr))
            loose.height += kTune.loose_bump;
    }

    // the live cameras' boxes against the vehicles (part of the simulation: not while paused)
    void physics() {
        if (!world) return;
        for (const Body& b : world->bodies) {
            if (!camera_hits_type(b.type)) continue;
            if (live(kDropShot)) drop_collide(b);
            if (live(kLaneCar)) lanecar_collide(b);
            if (live(kMounted)) mount_collide(b);
            if (live(kLooseOrbit)) loose_collide(b);
        }
    }

    // ======================================================================================================================
    // The end (our rule): Revenge's return to the race camera goes to the game's live camera once the game's frame is
    // wholly its race camera again; until then Revenge's last camera pose is held (a still camera, the world moving)
    bool game_ready() const { return in->game.valid && in->game.chase >= 1.0f; }
    void do_return(float length, int from) {
        if (length <= 0) switch_to(kGame);   // a hard cut to the race camera
        else blend_to(from, kGame, length);
    }
    void return_to_game(float length, int from) {
        if (game_ready()) {
            do_return(length, from);
            return;
        }
        holding = true;
        hold_len = length;
        hold_from = kHold;
        if (main != kHold || is_active(kBlend)) switch_to(kHold, false);   // the pose on screen, still
    }
    float kind_return() const {
        return st == St::kRevenge ? kTune.revenge_end_blend : st == St::kSignature ? kTune.sig_end_blend : 0.0f;
    }
    void finish() {   // the sequence is over
        if (st == St::kTakedown) deactivate_all();   // (the standard takedown's cameras off)
        if (st == St::kRevenge) wash_state = 0;
        st = St::kOff;
        ending = holding = false;
        paused = false;
        if (!is_active(kGame)) active |= 1u << kGame;
        main = kGame;
    }
    void set_mode(int m) { mode = m, changed = true; }

    // ======================================================================================================================
    // The standard takedown
    void choose_establishing() {   // the camera car on a wide lane, else the camera on the attacker
        const bool lane = seg_ok(vic.lane);
        const bool wide = lane && driveable(type_of(vic.lane)) && seg_width(vic.lane) > kTune.wide_lane;
        // (a car fallen through the world never happens in B3)
        if (wide && lanecar_set(kTune.lane_car_time, kTune.lane_car_distance, false)) {
            blend_to(main, kLaneCar, kTune.lane_car_blend);
        } else {
            mount_set();   // on the attacker, at the victim
            blend_to(main, kMounted, kTune.mount_blend);
        }
    }
    void choose_drop_shot() {   // a random row of the table (another while the world hides the victim)
        const float speed = len(vic.vel);
        for (int attempt = 0; attempt < kTune.drop_tries; ++attempt) {
            const Tune::DropShot& d = kTune.drop[rng.next() & 3];
            const DropPlace p = drop_place(d, speed);
            if (is_active(kDropShot)) deactivate(kDropShot);
            drop_set(p.angle, p.distance, d.car_relative, d.fov, d.dutch);
            switch_to(kDropShot);   // its set-up places the camera
            if (!dropcam.occluded) break;
        }
    }
    void start_drop_shot() {   // (the fallen-through-the-world camera left out)
        deactivate(main);
        choose_drop_shot();
    }
    void takedown_enter() {
        running = 0;
        set_mode(kTdBlendIn);
    }
    void takedown_update() {
        const bool entry = changed;
        changed = false;
        switch (mode) {
        case kTdBlendIn:
            if (entry) {
                choose_establishing();
                wash_state = 1;
            }
            if (!is_active(kBlend)) set_mode(kTdEstablish);
            break;
        case kTdEstablish:
            if (entry) wash_state = 3;
            if (wants_cut[main] && !road_rage) { set_mode(kTdEstablishBlocked); break; }
            if (running > kTune.establishing_end) set_mode(road_rage ? kTdEnd : kTdToDrop);
            break;
        case kTdEstablishBlocked:   // straight on to the drop shot
            if (entry) wash_state = 3;
            set_mode(kTdToDrop);
            break;
        case kTdToDrop:
            if (entry) {
                start_drop_shot();
                wash_state = 3;
            }
            if (!is_active(kBlend)) {
                set_mode(kTdDrop);
                wash_state = 3;
            }
            break;
        case kTdDrop:
            if (entry) wash_state = 3;
            if (running > kTune.action_end) set_mode(kTdEnd);
            break;
        case kTdDropBlocked:
            set_mode(kTdDrop);
            break;
        case kTdEnd:
            if (entry) {   // a hard cut to the race camera (clearing the player's crash: left out)
                return_to_game(0.0f, main);
                wash_state = 2;
                ending = true;
            }
            if (!is_active(kBlend) && !holding) finish();
            break;
        default: break;
        }
    }

    // The revenge takedown
    void revenge_enter() {
        running = 0;
        // (Revenge swaps the roles when the car it is given is not crashing; here the input names both cars, so they are
        // used as given)
        set_mode(kRvBlendIn);
    }
    void revenge_update() {
        const bool entry = changed;
        changed = false;
        const float* stage = kTune.revenge_stage;
        switch (mode) {
        case kRvBlendIn:
            if (is_active(kWave)) deactivate(kWave);
            if (entry) {
                roadside.time_for_pass = kTune.pass_time;
                roadside.distance = kTune.pass_distance;
                if (!is_active(main)) {   // nothing on screen to blend from: a cut
                    switch_to(kRoadside);
                    set_mode(kRvPass);
                    break;
                }
                blend_to(main, kRoadside, stage[0]);
                wash_state = 1;
                roadside.paused = true;
            }
            if (!is_active(kBlend)) set_mode(kRvPass);
            break;
        case kRvPass:
            if (entry) {
                roadside.paused = false;
                wash_state = 3;
            }
            if (running > stage[1]) set_mode(atk.crashing ? kRvEnd : kRvTurnBack);
            break;
        case kRvTurnBack:
            if (entry) {
                // the loose orbit set up round the ATTACKER (an orbit set-up made just before is overwritten but for a
                // track offset nothing reads: left out). Start angle: the bearing of the victim from the attacker's back
                const V3 d = vic.m.pos - atk.m.pos;
                const V3 dn = norm(d), back = norm(-atk.m.at);
                float ang = std::acos(std::clamp(dot(back, dn), -1.0f, 1.0f)) * kRadToDeg;
                if (dot(cross(back, dn), kY) < 0) ang = 360.0f - ang;
                Loose& l = loose;
                l.speed = kTune.loose_speed;
                l.height = kTune.loose_height;
                l.radius = kTune.loose_radius;
                l.focus_y = 0;
                l.start = ang;
                l.direction = std::clamp(dot(d, atk.m.right), -1.0f, 1.0f);   // metres, not normalised (kept for fidelity)
                l.bank_min = kTune.loose_bank_min;
                l.bank_max = kTune.loose_bank_max;
                l.bank_speed = kTune.loose_bank_speed;
                l.bank = 0;
                l.time_to_change = kTune.loose_time_to_change;
                const float reverse = stage[2] - stage[1];
                if (!world_between(atk.m.pos, vic.m.pos)) {
                    blend_to(main, kLooseOrbit, reverse);
                } else {   // the world blocks the view: a cut, the clock jumped so later stages keep their times
                    blend_to(main, kLooseOrbit, kTune.revenge_blocked_blend);
                    running += reverse;
                }
            }
            if (!is_active(kBlend)) set_mode(kRvPause);
            break;
        case kRvPause:
            if (entry) {   // the score bonus message: left out
                paused = true;           // the simulation pause
                loose.paused = true;
                flash.revenge();         // the orange flash
            }
            if (running > stage[3]) set_mode(kRvOrbit);
            break;
        case kRvOrbit:
            if (entry) {
                paused = false;          // the simulation runs again
                loose.speed = kTune.loose_speed2;
                loose.bank_speed = kTune.loose_bank_speed2;
                loose.veer_scale = 1.0f;
                loose.veer = false;      // no veer yet
                loose.paused = false;
            }
            if (running > stage[4]) set_mode(kRvVeer);
            break;
        case kRvVeer:
            if (entry) {
                loose.veer = true;
                loose.veer_scale = 1.0f;
            }
            if (running > stage[5]) set_mode(kRvEnd);
            break;
        case kRvEnd:
            if (entry) {
                return_to_game(kTune.revenge_end_blend, main);
                wash_state = 2;
                ending = true;
            }
            if (!is_active(kBlend) && !holding) finish();   // (clearing the player's crash: left out)
            break;
        default: break;
        }
    }

    // The signature takedown
    void signature_enter() {
        running = 0;
        set_mode(kSgBlendIn);
    }
    void polaroid() {   // no flash in two-player split screen
        if (!in->split) flash.polaroid();
    }
    void signature_update() {
        const bool entry = changed;
        changed = false;
        switch (mode) {
        case kSgBlendIn:   // one frame, no entry test
            if (is_active(kWave)) deactivate(kWave);
            orbit_setup();
            blend_to(main, kOrbit, kTune.sig_blend_in);
            set_mode(kSgToPolaroid);
            break;
        case kSgToPolaroid:
            if (!is_active(kBlend) && running > kTune.sig_polaroid[0]) {
                paused = true;           // the simulation pause
                orbit.paused = true;
                start_wave(1, true);   // the FOV punch, real time
                polaroid();
                set_mode(kSgFrozen);
            }
            break;
        case kSgFrozen:
            if (running > kTune.sig_polaroid[1]) {
                paused = false;          // the simulation runs again
                orbit.paused = false;
                start_wave(1, true);
                polaroid();
                set_mode(kSgOrbit);
            }
            break;
        case kSgOrbit:
            if (running > kTune.sig_end) set_mode(kSgEnd);
            break;
        case kSgEnd:
            if (entry) {   // always back to the race camera, from the orbit (clearing the player's crash: left out)
                return_to_game(kTune.sig_end_blend, kOrbit);
                ending = true;
            }
            if (!is_active(kBlend) && !holding) finish();
            break;
        default: break;
        }
    }

    // ======================================================================================================================
    void start(const Input& i) {
        // a takedown during a running sequence: the old sequence ends, the new one starts
        if (st == St::kTakedown) deactivate_all();   // (the standard takedown's cameras off)
        ending = holding = false;
        paused = false;
        kind = i.kind;
        road_rage = i.road_rage;
        st = kind == Kind::kRevenge ? St::kRevenge : kind == Kind::kSignature ? St::kSignature : St::kTakedown;
        if (st == St::kTakedown) takedown_enter();
        else if (st == St::kRevenge) revenge_enter();
        else signature_enter();
    }
    void action(float real_dt) {
        if (st == St::kOff) return;
        if (holding && game_ready()) {   // the race camera is back: Revenge's return now
            holding = false;
            do_return(hold_len, hold_from);
        }
        if (mode < 0) {   // a car lost: only the return runs
            if (!is_active(kBlend) && !holding) finish();
        } else if (st == St::kTakedown) {
            takedown_update();
        } else if (st == St::kRevenge) {
            revenge_update();
        } else {
            signature_update();
        }
        running += real_dt;   // the game timer's step: real time, running through the pause
    }
};

// ---------------------------------------------------------------------------------------------------------------------
Director::Director() : p_(std::make_unique<Impl>()) { new_race(); }
Director::~Director() = default;
Director::Director(Director&&) noexcept = default;
Director& Director::operator=(Director&&) noexcept = default;

void Director::new_race() {
    Impl& d = *p_;
    d = Impl{};
    d.rng.seed(kTune.seed);        // the drop shots'
    d.roadside.rng.seed(kTune.seed);   // the roadside camera's
    d.loose.rng.seed(kTune.seed);  // the loose orbit's
    d.active = 1u << kGame;
    d.main = kGame;
}

Output Director::step(const Input& in) {
    Impl& d = *p_;
    d.in = &in;
    d.world = in.world;
    if (in.victim.known) d.vic = in.victim;
    if (in.attacker.known) d.atk = in.attacker;
    // the race camera's last frame is what is on screen before a takedown (the race camera ran last frame)
    if (d.st == St::kOff && in.game.valid) {
        d.cam.m = in.game.m;
        d.cam.fov = in.game.fov;
    }
    if (in.start && in.victim.known) d.start(in);
    // a car the sequence films left the feed: hold the last pose, then Revenge's return once the race camera is back
    const bool lost = !in.victim.known || (d.st == St::kRevenge && !in.attacker.known);
    if (d.st != St::kOff && lost && !d.ending) {
        d.ending = true;
        d.mode = -1;
        d.changed = false;
        d.paused = false;
        d.holding = true;
        d.hold_len = d.kind_return();
        d.hold_from = kHold;
        d.switch_to(kHold, false);
    }
    if (in.world_dt > 0) d.physics();   // the simulation (paused: no callbacks)
    d.action(in.real_dt);
    // the active cameras, in their fixed order, all on the one camera
    for (int b = 0; b < 32; ++b)
        if (d.is_active(b)) d.update(b, d.cam, in.world_dt, in.real_dt);
    d.cam_time += in.real_dt;

    Output o;
    o.on = d.st != St::kOff && !(d.main == kGame && !d.is_active(kBlend));
    if (finite(d.cam.m) && std::isfinite(d.cam.fov)) {
        d.last_good = d.cam.m;
        d.last_good_fov = d.cam.fov;
    }
    o.cam = d.last_good;
    o.fov = d.last_good_fov;
    o.cut = d.cut;
    o.flash = d.flash.render(in.real_dt, &o.flash_rgb);
    // the revenge wash (drawn while the revenge takedown runs; a standard takedown gets it only when it avenges, which is
    // the revenge kind here). With no blend running, state 1 is the full wash and state 2 none (the plainest reading)
    if (d.st == St::kRevenge) {
        const bool blending = d.is_active(kBlend);
        const float s = blending ? std::clamp(d.blend_scale(), 0.0f, 1.0f) : 0.0f;
        switch (d.wash_state) {
        case 1: o.wash = blending ? s : 1.0f; break;
        case 2: o.wash = blending ? 1.0f - s : 0.0f; break;
        case 3: o.wash = 1.0f; break;
        default: o.wash = 0; break;
        }
    }
    o.freeze = d.paused;
    return o;
}

const char* Director::mode_name() const {
    const Impl& d = *p_;
    std::string& s = d.name;
    switch (d.st) {
    case St::kOff: s = "off"; return s.c_str();
    case St::kTakedown: s = d.road_rage ? "Road Rage takedown: " : "takedown: "; break;
    case St::kRevenge: s = "revenge takedown: "; break;
    case St::kSignature: s = "signature takedown: "; break;
    }
    if (d.mode < 0) s += "car lost";
    else if (d.st == St::kTakedown) s += kTdNames[d.mode];
    else if (d.st == St::kRevenge) s += kRvNames[d.mode];
    else s += kSgNames[d.mode];
    s += " [";
    s += d.is_active(kBlend) ? std::string("blend to ") + beh_name(d.blend.to) : std::string(beh_name(d.main));
    s += "]";
    if (d.holding) s += " (holding for the race camera)";
    return s.c_str();
}

}  // namespace b3replay::revenge
