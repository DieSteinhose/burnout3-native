// incar.h -- the bonnet view (private branch `incar`; B3_INCAR=1 only, never in a package until approved in
// a window run). Drawn only: with B3_INCAR=1 the game's bumper view (the camera manager's slot 5,
// Camera::bumper) is drawn as a bonnet camera in the style asked for (the classic racing games' one): the eye
// OUTSIDE the car, centred, a little above the bonnet just ahead of the windscreen's base; the bonnet a smooth painted
// surface in the picture's bottom part, the horizon at about 40 % from the top, a fairly wide view. The own car is drawn
// as from outside, its body clipped behind the windscreen's base (the glass and the roof never in view). The rain: the
// lens drops on the camera (no wipers here: the windscreen pair, incar_wipers, waits for a true in-car view). The game's
// camera, physics and records are untouched.
//
// Pure functions (tests/test_incar.cpp): the car's windscreen and the eye from its model, the camera (and its world ->
// screen matrix, which sparks and the traffic fade read), the projection, the windscreen's pair of wipers.
#ifndef B3REPLAY_INCAR_H
#define B3REPLAY_INCAR_H

#include "capture.h"
#include "rain.h"

#include "b3asset/model.h"

#include <algorithm>
#include <array>
#include <functional>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace b3replay {

// The settings (SETTINGS > DISPLAY > CAMERA: BONNET CAMERA, REAR-VIEW MIRROR; live.cpp sets them); $B3_INCAR / $B3_INCAR_MIRROR win
inline bool& incar_setting() { static bool on = false; return on; }
inline int& incar_mirror_setting() { static int mode = 0; return mode; }   // 0 Off, 1 Bonnet camera, 2 All views
inline int incar_env_value() {   // $B3_INCAR: -1 unset, 0 off, 1 / 2 on
    static const int v = [] { const char* e = std::getenv("B3_INCAR"); return !e || !*e ? -1 : e[0] == '1' ? 1 : e[0] == '2' ? 2 : 0; }();
    return v;
}
inline bool incar_env() { return incar_env_value() >= 0 ? incar_env_value() > 0 : incar_setting(); }
// B3_INCAR=2 (a check's aid): the bonnet view in the chase cameras too, so a scripted race shows it without the CHANGE
// CAMERA button
inline bool incar_force() {
    static const bool on = [] { const char* e = std::getenv("B3_INCAR"); return e && e[0] == '2'; }();
    return on;
}
// The camera takes the bonnet view: the game's bumper view, or (B3_INCAR=2) a chase view
inline bool incar_view(const Camera& c) { return c.bumper > 0.5f || (incar_force() && c.chase > 0.5f); }

// B3_INCAR_DRAW=0 (a check): the view's own car not drawn at all (the camera alone)
inline bool incar_draw_own() {
    static const bool on = [] { const char* e = std::getenv("B3_INCAR_DRAW"); return !(e && e[0] == '0'); }();
    return on;
}

// One car's windscreen and eye, in the car's own space (x right, y up, z forward; the body's L0 frame)
struct IncarGeom {
    bool from_mesh = false;               // false: the vehicle box's proportions (no model yet)
    bool tried = false;                   // the model searched (once: a car without a windscreen found keeps its box's)
    int file = -1;                        // the car file it was measured from (another car in the same slot: measured again)
    bool flat_front = false;              // incar_flat_front: next to no bonnet ahead of the glass (a bus, a cab-over lorry)
    float base_y = 0, base_z = 0;         // the windscreen's bottom edge (its height, how far forward)
    float top_y = 0, top_z = 0;           // its top edge
    float half_w = 0.6f;                  // its half width
    float eye[3] = {0, 0, 0};
    // incar2: the bonnet's top surface ahead of the windscreen (z, y in the car's space): the highest point each 5 cm of z in
    // a centre band (|x| < 0.35 m), the body's and the panels' (the bonnet is a panel); incar_lift places the eye by it
    std::vector<std::array<float, 2>> profile;
};

// The bonnet camera's eye from the windscreen: centred, kBonnetLift above the glass's bottom edge and kBonnetAhead in
// front of it (outside the car, over the bonnet's rear)
constexpr float kBonnetLift = 0.12f, kBonnetAhead = 0.03f;   // m
constexpr float kIncarHorizonShare = 0.45f;   // the horizon's height from the picture's top (a share of it; 0.40
                                               // before the 2026-12-14 change: aimed up a little)
inline void incar_bonnet_eye(IncarGeom& g) {
    g.eye[0] = 0.0f;
    g.eye[1] = g.base_y + kBonnetLift;
    g.eye[2] = g.base_z + kBonnetAhead;
}

// The windscreen, from the body's (part "L0") glass. Sloped (cars): faces turned up and forward (normal y > 0.55, z >
// 0.2), within 0.5 m of the highest of them and 1 m forward of its top row (so not the headlights' glass on the nose: 67
// player cars checked, 2026-12-13); else upright (the heavyweights' buses and trucks): faces turned forward (normal z >
// 0.6) in the nose's last 1.2 m, above a third of the vehicle's height, at least 25 cm tall. The eye: incar_bonnet_eye
inline bool incar_from_model(const b3asset::Model& m, IncarGeom& g) {
    float bmax_y = -1e30f, bmax_z = -1e30f;
    for (const b3asset::Vertex& v : m.vertices) { bmax_y = std::max(bmax_y, v.pos[1]); bmax_z = std::max(bmax_z, v.pos[2]); }
    auto each = [&](auto&& keep, auto&& fn) {
        for (const b3asset::DrawRange& d : m.draws) {
            if (d.part != "L0" || (d.material & 0x300u) == 0) continue;
            for (std::uint32_t k = d.first_index; k < d.first_index + d.index_count && k < m.indices.size(); ++k) {
                const b3asset::Vertex& v = m.vertices[m.indices[k]];
                if (keep(v)) fn(v);
            }
        }
    };
    auto measure = [&](auto&& keep, float back, float min_span) {
        float ymin = 1e30f, ymax = -1e30f, xmax = 0;
        int n = 0;
        each(keep, [&](const b3asset::Vertex& v) { ++n; ymin = std::min(ymin, v.pos[1]); ymax = std::max(ymax, v.pos[1]); xmax = std::max(xmax, std::fabs(v.pos[0])); });
        if (n < 6 || !(ymax - ymin > min_span)) return false;
        float zbot = -1e30f, ztop = 1e30f;
        each(keep, [&](const b3asset::Vertex& v) {
            if (v.pos[1] < ymin + 0.08f) zbot = std::max(zbot, v.pos[2]);
            if (v.pos[1] > ymax - 0.08f) ztop = std::min(ztop, v.pos[2]);
        });
        g.from_mesh = true;
        g.base_y = ymin;
        g.top_y = ymax;
        g.base_z = zbot;
        g.top_z = std::min(ztop, zbot);
        g.half_w = std::max(xmax, 0.3f);
        (void)back;
        incar_bonnet_eye(g);
        return true;
    };
    auto sloped = [](const b3asset::Vertex& v) { return v.pos[2] > -0.3f && v.normal[2] > 0.2f && v.normal[1] > 0.55f; };
    float top = -1e30f;
    each(sloped, [&](const b3asset::Vertex& v) { top = std::max(top, v.pos[1]); });
    if (top > -1e29f) {
        float ztop = 1e30f;
        each(sloped, [&](const b3asset::Vertex& v) { if (v.pos[1] > top - 0.05f) ztop = std::min(ztop, v.pos[2]); });
        if (measure([&](const b3asset::Vertex& v) { return sloped(v) && v.pos[1] >= top - 0.5f && v.pos[2] <= ztop + 1.0f; }, 0.7f, 0.1f))
            return true;
    }
    return measure([&](const b3asset::Vertex& v) { return v.normal[2] > 0.6f && v.pos[2] > bmax_z - 1.2f && v.pos[1] > 0.35f * bmax_y; },
                   0.7f, 0.25f);
}

// incar2: the bonnet's profile from the model. `to_car` puts a vertex of a part ("L0", "A0".."A5") into the car's space
// (the panels' own frames); false: not used (the wheels, the payloads)
inline void incar_profile(const b3asset::Model& m, IncarGeom& g, const std::function<bool(const std::string&, const float*, float*)>& to_car) {
    constexpr float kBin = 0.05f, kBand = 0.35f;
    std::vector<float> top;
    for (const b3asset::DrawRange& d : m.draws) {
        if ((d.material & 0x300u) != 0) continue;   // (not the glass)
        for (std::uint32_t k = d.first_index; k < d.first_index + d.index_count && k < m.indices.size(); ++k) {
            float p[3];
            if (!to_car(d.part, m.vertices[m.indices[k]].pos, p)) continue;
            if (std::fabs(p[0]) > kBand || p[2] <= g.base_z) continue;
            const std::size_t b = std::size_t((p[2] - g.base_z) / kBin);
            if (b > 200) continue;
            if (top.size() <= b) top.resize(b + 1, -1e30f);
            top[b] = std::max(top[b], p[1]);
        }
    }
    g.profile.clear();
    for (std::size_t b = 0; b < top.size(); ++b)
        if (top[b] > -1e29f) g.profile.push_back({g.base_z + (float(b) + 0.5f) * kBin, top[b]});
}

// incar2: the eye's height so the bonnet's silhouette (the profile's point seen highest from the eye) sits kBonnetEdge down
// the picture, with the view tipped so the horizon is at kIncarHorizon (`half_h`: the view window's half height at 1 m, as
// drawn); between kBonnetLiftMin and kBonnetLiftMax above the glass's bottom edge. Without a profile: kBonnetLift
constexpr float kBonnetEdge = 0.80f, kBonnetLiftMin = 0.08f, kBonnetLiftMax = 0.9f;
constexpr float kFlatFront = 0.4f, kFlatFrontAhead = 0.25f, kFlatFrontLift = 0.25f;   // (incar_flat_front, below)
// `min_lift`: the eye's lowest (kBonnetLiftMin; ultrawide's kBonnetLiftMinWide: a narrower view needs the eye lower,
// near the bonnet, to keep its edge where it is)
constexpr float kBonnetLiftMinWide = -0.15f;
inline float incar_lift(const IncarGeom& g, float half_h, float min_lift = kBonnetLiftMin) {
    if (g.flat_front) return g.base_y + kFlatFrontLift;
    if (g.profile.empty() || !(half_h > 0.0f)) return g.base_y + kBonnetLift;
    const float pitch = std::atan((0.5f - kIncarHorizonShare) * 2.0f * half_h);
    const float want = pitch + std::atan((kBonnetEdge - 0.5f) * 2.0f * half_h);   // the silhouette's angle below level
    auto silhouette = [&](float ye) {
        float a = 1e30f;
        for (const auto& q : g.profile)
            if (q[0] > g.eye[2] + 0.05f) a = std::min(a, std::atan2(ye - q[1], q[0] - g.eye[2]));
        return a;
    };
    float lo = g.base_y + min_lift, hi = g.base_y + kBonnetLiftMax;
    if (silhouette(lo) >= want) return lo;   // (the bonnet low enough already: the eye at its lowest)
    if (silhouette(hi) <= want) return hi;
    for (int i = 0; i < 30; ++i) {
        const float mid = 0.5f * (lo + hi);
        (silhouette(mid) < want ? lo : hi) = mid;
    }
    return 0.5f * (lo + hi);
}

// incar (the contact sheet's outliers): a vehicle with less than kFlatFront of bonnet ahead of its windscreen (a flat front:
// a bus, a cab-over lorry, whose glass is at its nose) has its eye kFlatFrontAhead ahead of its nose, kFlatFrontLift above
// the glass's bottom edge -- outside everything (its bars, its mirrors), as a front camera -- not at the glass
inline void incar_flat_front(IncarGeom& g) {
    const float nose = g.profile.empty() ? g.base_z : g.profile.back()[0];
    g.flat_front = nose - g.base_z < kFlatFront;
    if (g.flat_front) {
        g.eye[2] = nose + kFlatFrontAhead;
        g.eye[1] = g.base_y + kFlatFrontLift;
    }
}

// Without the model: the vehicle box's proportions (a compact's measured ones: the eye 81 % up, 55 % forward; a vehicle
// over 2 m tall its cab at the nose)
inline IncarGeom incar_from_box(const float sup[3], const float inf[3]) {
    IncarGeom g;
    const float h = sup[1] - inf[1], l = sup[2] - inf[2];
    g.base_y = inf[1] + 0.62f * h;
    g.top_y = inf[1] + 0.95f * h;
    g.base_z = inf[2] + 0.70f * l;
    g.top_z = inf[2] + 0.52f * l;
    g.half_w = 0.38f * (sup[0] - inf[0]);
    if (h > 2.0f) {   // (a tall vehicle -- a bus, a truck: the cab at the nose)
        g.base_y = inf[1] + 0.55f * h;
        g.base_z = sup[2] - 0.4f;
        g.top_z = sup[2] - 0.5f;
    }
    incar_bonnet_eye(g);
    return g;
}

// The camera: the car's own axes (as the game's bumper view: CB3BehaviourOffset type 0 copies the car's matrix), the eye
// at g.eye, the view kIncarZoom of the bumper view's, tipped down so the horizon sits kIncarHorizon from the picture's
// top; the near plane close. Then its world -> screen matrix (incar_screen), as the game's viewport keeps it
constexpr float kIncarNear = 0.05f;      // m
constexpr float kIncarZoom = 0.85f;      // the view window x this (the bumper view's 90 degrees about 80)
constexpr float kIncarHorizon = kIncarHorizonShare;

// Camera::screen as the game's viewport holds it (capture.cpp; hud.cpp / sparks.cpp / trafficfade.cpp read it): rows x,
// y, z, translation of a row-vector product, its x / z and y / z the picture's 0..1 (x from the left, y from the top),
// z the depth along the view. The RW camera's right row points to the screen's left, so x grows against it
inline void incar_screen(Camera& c) {
    const float* r = c.m.r[0]; const float* u = c.m.r[1]; const float* a = c.m.r[2]; const float* p = c.m.r[3];
    const float hw = c.half_w > 1e-6f ? c.half_w : 1.0f, hh = c.half_h > 1e-6f ? c.half_h : 1.0f;
    for (int i = 0; i < 3; ++i) {
        c.screen[i][0] = 0.5f * a[i] - 0.5f * r[i] / hw;
        c.screen[i][1] = 0.5f * a[i] - 0.5f * u[i] / hh;
        c.screen[i][2] = a[i];
        c.screen[i][3] = 0.0f;
    }
    auto dot = [](const float* x, const float* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
    c.screen[3][0] = -(0.5f * dot(p, a) - 0.5f * dot(p, r) / hw);
    c.screen[3][1] = -(0.5f * dot(p, a) - 0.5f * dot(p, u) / hh);
    c.screen[3][2] = -dot(p, a);
    c.screen[3][3] = 1.0f;
}

inline void incar_camera(Camera& c, const Mat34& car, const IncarGeom& g) {
    float r[3], u[3], a[3];
    for (int k = 0; k < 3; ++k) { r[k] = car.r[0][k]; u[k] = car.r[1][k]; a[k] = car.r[2][k]; }
    auto norm = [](float* v) { const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 1e-6f) for (int k = 0; k < 3; ++k) v[k] /= l; };
    norm(r); norm(u); norm(a);
    if (c.half_w > 0.0f && c.half_h > 0.0f) {
        c.half_w *= kIncarZoom;
        c.half_h *= kIncarZoom;
    }
    // the horizon (a direction level with the car) at kIncarHorizon from the top: tipped down by atan((0.5 - h) 2 half_h)
    const float pitch = std::atan((0.5f - kIncarHorizon) * 2.0f * (c.half_h > 0.0f ? c.half_h : 1.0f));
    const float cp = std::cos(pitch), sp = std::sin(pitch);
    float a2[3], u2[3];
    for (int k = 0; k < 3; ++k) { a2[k] = a[k] * cp - u[k] * sp; u2[k] = u[k] * cp + a[k] * sp; }
    for (int k = 0; k < 3; ++k) {
        c.m.r[0][k] = r[k];
        c.m.r[1][k] = u2[k];
        c.m.r[2][k] = a2[k];
        c.m.r[3][k] = car.r[3][k] + g.eye[0] * car.r[0][k] + g.eye[1] * car.r[1][k] + g.eye[2] * car.r[2][k];
        c.lod_pos[k] = c.m.r[3][k];
    }
    c.znear = std::min(c.znear > 0.0f ? c.znear : kIncarNear, kIncarNear);
    incar_screen(c);
}

// incar2: the bonnet camera's rear-view mirror (B3_INCAR_MIRROR=0: none). A picture in the picture at the top centre
// (incar_mirror_rect: a slim 4.8 : 1 window ~0.48 picture heights wide, below the HUD's top-centre banner), drawn from the
// windscreen's top edge looking back along the car (the own car not drawn in it), 50 degrees across, reversed left to
// right as a mirror shows it.
// kMirrorFar: the track drawn in it to this distance (a box's nearest point; a small picture); kMirrorRate: in a window
// it is drawn at most this often (its last picture placed again between: the cost at a high frame rate)
constexpr float kMirrorFar = 300.0f, kMirrorRate = 60.0f;
// (2026-12-13: slimmer; 2026-12-14, Galaxias's ask: level with POS and LAP, the SCORE banner moved below it --
// View::hud_score_dy, kScoreTop the banner's top in the HUD's 448 lines, kScoreGap its gap under the mirror)
constexpr float kMirrorAspect = 4.8f, kMirrorTop = 0.035f, kMirrorFov = 55.0f;
constexpr float kScoreTop = 22.0f, kScoreGap = 6.0f;
constexpr std::uint32_t kScoreComponentP1 = 0x0066ACC0u;   // _gScoreComponentP1 (native-renderer.md §17's components)
// (the report, 2026-12-14: DAMAGE CRITICAL and CONCRETE KISS on top of each other with the mirror on: SCORE moved
// alone onto the game's award messages) -- the whole top-centre stack moves down together: every top-centre component
// (EHUDAlign 0: SCORE, the crash timer, D_0066C3F0) and the award / prompt messages' (_gPrimaryMessageComponentP1, absolute)
constexpr std::uint32_t kPrimaryMessageP1 = 0x0066B350u;
// ultrawide (2026-12-14, 32:9: "the bonnet doesn't spread out"): wider than this the bonnet view keeps this
// aspect's horizontal field (its view window's height scaled down) so the bonnet spans the picture's width as at 16:9
constexpr float kIncarMaxAspect = 16.0f / 9.0f;
// The mirror's mode now: 0 none, 1 with the bonnet view, 2 (2026-12-14) in the chase and bumper views too.
// $B3_INCAR_MIRROR=0|1|2 wins; else $B3_INCAR set (the checks): 1; else the setting
inline int incar_mirror_mode() {
    static const char* e = std::getenv("B3_INCAR_MIRROR");
    if (e && *e) return e[0] == '2' ? 2 : e[0] == '0' ? 0 : 1;
    if (incar_env_value() > 0) return std::max(1, incar_mirror_setting());
    return std::clamp(incar_mirror_setting(), 0, 2);
}
inline bool incar_mirror_on() { return incar_env() && incar_mirror_mode() >= 1; }   // (with the bonnet view)
inline bool incar_mirror_all() { return incar_mirror_mode() == 2; }                // (every chase / bumper view)
// rect: x0, y0, x1, y1 as shares of the output (`aspect`: its width / height as drawn)
inline void incar_mirror_rect(float aspect, float rect[4]) {
    const float a = aspect > 0.1f ? aspect : 4.0f / 3.0f;
    const float wf = std::min(0.32f, 0.48f / a), hf = wf * a / kMirrorAspect;
    rect[0] = 0.5f - 0.5f * wf;
    rect[1] = kMirrorTop;
    rect[2] = 0.5f + 0.5f * wf;
    rect[3] = kMirrorTop + hf;
}
// `c`: the mirror's camera for the car `car` (its rows) with the windscreen `g`; `aspect`: the mirror's own width / height
inline void incar_mirror_camera(Camera& c, const Mat34& car, const IncarGeom& g, float aspect) {
    Mat34 back = car;   // the car turned round: forward and right reversed
    for (int k = 0; k < 3; ++k) {
        back.r[0][k] = -car.r[0][k];
        back.r[2][k] = -car.r[2][k];
    }
    IncarGeom gb = g;
    gb.eye[0] = 0.0f;
    gb.eye[1] = g.top_y;
    gb.eye[2] = -g.top_z;   // (in the turned axes: the windscreen's top edge)
    c.half_w = std::tan(0.5f * kMirrorFov * 3.14159265f / 180.0f) / kIncarZoom;   // (incar_camera's zoom undone)
    c.half_h = c.half_w / (aspect > 0.1f ? aspect : kMirrorAspect);
    c.bumper = 0.0f;
    c.chase = 0.0f;
    incar_camera(c, back, gb);
}

// A point of the car's space on the picture: x across from the centre in picture heights (x the aspect: the drops'
// units), y down from the top in picture heights; false behind the eye
inline bool incar_project(const Camera& c, const Mat34& car, const float p_car[3], float& x, float& y) {
    float w[3], d[3];
    for (int k = 0; k < 3; ++k) w[k] = car.r[3][k] + p_car[0] * car.r[0][k] + p_car[1] * car.r[1][k] + p_car[2] * car.r[2][k];
    for (int k = 0; k < 3; ++k) d[k] = w[k] - c.m.r[3][k];
    auto dot = [](const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const float z = dot(d, c.m.r[2]);
    if (!(z > 0.01f) || !(c.half_h > 0.0f)) return false;
    x = -dot(d, c.m.r[0]) / z / (2.0f * c.half_h);   // (the RW camera's right row points to the screen's left; half_h: the
                                                     // view window's half height at distance 1)
    y = 0.5f - dot(d, c.m.r[1]) / z / (2.0f * c.half_h);
    return true;
}

// A windscreen wiper's motion (the bumper view's lens wiper's, rain.h before it was taken out of dev for 1.6.0; kept here
// for the later in-car view's windscreen pair, incar_wipers): an arm at (pivot_x, pivot_y) `length` long sweeping from
// `rest` by `sweep` and back each cycle (Auto: every third one when slow), by the game's time. Unused by the bonnet view.
struct Wiper {
    static constexpr double kWipeCycle = 1.4, kWipeCycleFast = 0.9;
    static constexpr float kWipeRunSpeed = 5.0f;              // m/s
    static constexpr float kRestAngle = 3.2812f, kSweep = 3.4208f;   // rad: 188 deg (parked left), 196 deg of sweep
    static constexpr float kPivotY = 1.06f, kLength = 1.02f, kRubberFrom = 0.3f;   // (x 0 at the centre)
    int mode = 1;      // 0 Off, 1 Auto, 2 Fast
    float speed = 0;   // m/s (the followed car's)
    // incar (B3_INCAR, the bonnet view): the blade's own pivot, length and sweep (a windscreen's pair: two of these)
    float pivot_x = 0.0f, pivot_y = kPivotY, length = kLength, rest = kRestAngle, sweep = kSweep, rubber_from = kRubberFrom;

    double cycle() const { return mode == 2 ? kWipeCycleFast : kWipeCycle; }
    bool sweeps(long c) const {   // whether cycle c sweeps
        if (mode == 0) return false;
        if (mode == 2 || speed >= kWipeRunSpeed) return true;
        return ((c % 3) + 3) % 3 == 0;
    }
    static float ease(float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }
    // the blade's place at time t (0: parked)
    float g(double t) const {
        if (mode == 0) return 0.0f;
        const double P = cycle(), x = t / P;
        const long c = long(std::floor(x));
        if (!sweeps(c)) return 0.0f;
        const float ph = float(x - double(c));
        return ph < 0.5f ? ease(2.0f * ph) : ease(2.0f - 2.0f * ph);
    }
    float angle(double t) const { return rest - g(t) * sweep; }
    // the last time <= t the blade stood at place `at` (0 < at <= 1); -1e30 if not within the last few cycles
    double last_pass(double t, float at) const {
        if (mode == 0 || !(at > 0.0f)) return -1e30;
        const double P = cycle();
        // the phase within a sweeping cycle at which g = at, going out (ph < 0.5) and coming back (1 - that)
        float lo = 0.0f, hi = 1.0f;
        for (int i = 0; i < 24; ++i) { const float m = 0.5f * (lo + hi); (ease(m) < at ? lo : hi) = m; }
        const double out = 0.5 * double(0.5f * (lo + hi)), back = 1.0 - out;
        const long c0 = long(std::floor(t / P));
        for (long c = c0; c > c0 - 8; --c) {
            if (!sweeps(c)) continue;
            const double s = double(c) * P;
            if (s + back * P <= t) return s + back * P;
            if (s + out * P <= t) return s + out * P;
        }
        return -1e30;
    }
    // the place a point stands at (its angle round the pivot as g), and whether the rubber reaches it; false: never wiped
    bool place(float x, float y, float& at) const {
        const float dx = x - pivot_x, dy = pivot_y - y;   // (up positive)
        const float r = std::sqrt(dx * dx + dy * dy);
        if (r < rubber_from * length || r > length) return false;
        const float a = std::atan2(dy, dx);
        at = (rest - (a < -0.5f ? a + 6.2831853f : a)) / sweep;
        return at > 0.0f && at <= 1.0f;
    }
    static bool place_of(float x, float y, float& at) { return Wiper{}.place(x, y, at); }   // (the lens wiper's)
};

// The windscreen's pair of wipers (tandem, both parked lying left along the glass's bottom edge, sweeping up ~110
// degrees), from the edge's ends on the picture; false: the edge is not in view
inline bool incar_wipers(const Camera& c, const Mat34& car, const IncarGeom& g, int mode, float speed, Wiper out[2]) {
    const float l[3] = {-g.half_w * 0.95f, g.base_y + 0.03f, g.base_z}, rr[3] = {g.half_w * 0.95f, g.base_y + 0.03f, g.base_z};
    const float t[3] = {0.0f, g.top_y - 0.03f, g.top_z};
    float lx, ly, rx, ry, tx, ty;
    if (!incar_project(c, car, l, lx, ly) || !incar_project(c, car, rr, rx, ry) || !incar_project(c, car, t, tx, ty)) return false;
    if (lx > rx) { std::swap(lx, rx); std::swap(ly, ry); }   // (the car's -x end is the picture's right: the RW right row)
    const float width = rx - lx, height = std::max(ly, ry) - ty;
    if (!(width > 0.05f) || !(height > 0.05f)) return false;
    for (int k = 0; k < 2; ++k) {
        Wiper& w = out[k];
        w = Wiper{};
        w.mode = mode;
        w.speed = speed;
        w.pivot_x = lx + width * (k == 0 ? 0.12f : 0.58f);
        w.pivot_y = (ly + ry) * 0.5f + 0.01f;
        w.length = std::min(height * 0.95f, width * 0.48f);
        w.rest = 3.0543f;    // 175 deg: lying left, a little above the edge
        w.sweep = 1.9199f;   // 110 deg
        w.rubber_from = 0.12f;
    }
    return true;
}

}  // namespace b3replay

#endif
