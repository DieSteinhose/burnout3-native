// TAKEDOWN CAMERA: Revenge (revengecam; src/b3replay/revengecam.h): the takedown cameras on made-up worlds -- the
// generator, the drop shot's maths and side, the three sequences' timelines with the hold for the race camera, the
// screen effects, the camera car's lane walk and the camera on the attacker's mounts.
#include "test.h"

#include "revengecam.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

using namespace b3replay::revenge;

constexpr float kDt = 1.0f / 60.0f;
constexpr double kPi = 3.14159265358979;

V3 add(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 mul(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dist(V3 a, V3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }
float dotv(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// planes n.p = d (unit n), optionally limited in z: the nearest hit on a..b
struct Plane { V3 n; float d; };
NearestHit planes(std::vector<Plane> ps) {
    return [ps](const V3& a, const V3& b, Hit* h) {
        bool hit = false;
        float best = 2.0f;
        for (const Plane& p : ps) {
            const float da = dotv(p.n, a) - p.d, db = dotv(p.n, b) - p.d;
            if (da * db > 0 || da == db) continue;
            const float t = da / (da - db);
            if (t < 0 || t > 1 || t >= best) continue;
            best = t;
            hit = true;
            h->t = t;
            h->point = add(a, mul({b.x - a.x, b.y - a.y, b.z - a.z}, t));
            h->normal = da > 0 ? p.n : mul(p.n, -1);
            h->penetration = (1 - t) * dist(a, b);
        }
        return hit;
    };
}

Car car(V3 pos, V3 vel, int index) {
    Car c;
    c.known = true;
    c.index = index;
    c.m.pos = pos;
    c.vel = vel;
    c.inf = {-1, 0, -2};
    c.sup = {1, 1.4f, 2};
    return c;
}

// a straight lane along +z, rungs every 5 m, `width` wide, from z = 0
Lanes straight_lane(int segments, float width) {
    Lanes L;
    Lanes::Lane lane;
    lane.segments = std::uint16_t(segments);
    for (int r = 0; r <= segments; ++r) {
        L.nodes.push_back({-width / 2, 0, 5.0f * r});
        L.nodes.push_back({width / 2, 0, 5.0f * r});
        lane.rungs.push_back(std::uint16_t(2 * r));
        lane.rungs.push_back(std::uint16_t(2 * r + 1));
    }
    lane.type.assign(std::size_t(segments), 0);
    lane.next_lane.assign(std::size_t(segments) * 2, 0xFF);
    lane.next_seg.assign(std::size_t(segments) * 2, 0);
    L.lanes.push_back(lane);
    return L;
}

// one view's run: the cars move on the world's time; the world stops while the director asks for its pause
struct Sim {
    Director d;
    World w;
    Car vic, atk;
    GameCamera game;
    Kind kind = Kind::kTakedown;
    bool road_rage = false, split = false;
    float t = 0;                         // the real time of the next step, from the start
    float chase_from = -1;               // chase 0 before this time, 1 after (-1: always 1)
    Output o;
    std::string name;
    Sim() {
        w.nearest = planes({{{0, 1, 0}, 0}});   // flat ground
        game.valid = true;
        game.m.pos = {0, 3, -8};
        game.fov = 60;
        game.chase = 1;
    }
    Output step(bool start = false) {
        const float wdt = o.freeze ? 0.0f : kDt;
        Input in;
        in.start = start;
        in.kind = kind;
        in.road_rage = road_rage;
        in.split = split;
        in.real_dt = kDt;
        in.world_dt = wdt;
        in.victim = vic;
        in.attacker = atk;
        game.chase = chase_from < 0 || t >= chase_from - 1e-3f ? 1.0f : 0.5f;
        in.game = game;
        in.world = &w;
        o = d.step(in);
        name = d.mode_name();
        t += kDt;
        vic.m.pos = add(vic.m.pos, mul(vic.vel, wdt));
        atk.m.pos = add(atk.m.pos, mul(atk.vel, wdt));
        return o;
    }
    bool in_mode(const char* m) const { return name.find(m) != std::string::npos; }
    // runs until the mode name holds `m` (or `limit` s); the step's start time, -1 if never
    float until(const char* m, float limit = 8.0f) {
        while (t < limit) {
            const float at = t;
            step();
            if (in_mode(m)) return at;
        }
        return -1;
    }
};

// t is within `frames` steps after `when` (a mode's entry runs the step after the mode is set, as in Revenge, so each
// stage starts a step or two after its time, and a blend that waits for the one before adds its own)
bool soon_after(float t, float when, int frames) { return t >= when - 1e-3f && t <= when + float(frames) * kDt + 1e-3f; }

struct Rec {
    float t;
    Output o;
    std::string name;
};
std::vector<Rec> record(Sim& s, float until) {
    std::vector<Rec> r;
    r.push_back({s.t, s.step(true), s.name});
    while (s.t < until) {
        const float at = s.t;
        s.step();
        r.push_back({at, s.o, s.name});
    }
    return r;
}
const Rec* first(const std::vector<Rec>& r, const char* m, std::size_t from = 0) {
    for (std::size_t i = from; i < r.size(); ++i)
        if (r[i].name.find(m) != std::string::npos) return &r[i];
    return nullptr;
}

}  // namespace

TEST(generator_sequence) {
    Random r;
    r.seed(kTune.seed);
    CHECK(r.a == ~0x02B9D6F8u && r.b == 0x02B9D6F8u);
    CHECK(r.next() == 0x2BC0D43Eu);
    CHECK(r.next() == 0x02B8D6F6u);
    CHECK(r.next() == 0x082984E4u);
    CHECK(r.next() == 0xBE410F39u);
    CHECK(r.next() == 0x06D6D48Au);
    // the first three drop shots of a race: rows 2, 2, 0
    Random s;
    s.seed(kTune.seed);
    CHECK((s.next() & 3) == 2 && (s.next() & 3) == 2 && (s.next() & 3) == 0);
}

TEST(drop_shot_maths_per_row) {
    const float speed = 30.0f;
    const float ahead = 30.0f * 0.9f * 1.1f / 3.0f + 6.0f;   // 15.9
    const double sides[4] = {20 * std::sin(45 * kPi / 180), 10 * std::sin(60 * kPi / 180), 15 * std::sin(320 * kPi / 180),
                             -20.0};
    for (int i = 0; i < 4; ++i) {
        const DropPlace p = drop_place(kTune.drop[i], speed);
        CHECK_NEAR(p.ahead, ahead, 1e-4);
        CHECK_NEAR(p.side, sides[i], 2e-3);
        CHECK_NEAR(p.angle, std::atan(sides[i] / ahead) * 180 / kPi, 2e-3);
        // the camera sits `ahead` along the line of action and `side` across it
        CHECK_NEAR(p.distance * std::cos(p.angle * kPi / 180), ahead, 2e-3);
        CHECK_NEAR(p.distance * std::sin(p.angle * kPi / 180), sides[i], 2e-3);
    }
    CHECK_NEAR(drop_place(kTune.drop[0], speed).distance, 21.2797, 2e-3);
    CHECK_NEAR(drop_place(kTune.drop[3], speed).angle, -51.5153, 2e-3);
    CHECK_NEAR(drop_place(kTune.drop[1], 0.0f).ahead, 6.0, 1e-6);   // standing still: 6 m ahead
}

// The first drop shot of a race is row 2 (320 degrees: a negative side). A wall on the +x ("Left", cross(Y, line of
// action)) side: the Left probe hits, Right is picked, and the negative side puts the camera on +x -- the wall's side
// (a quirk, kept for fidelity). The wall on -x: Left is picked, the camera goes to -x.
TEST(drop_shot_side_with_a_wall) {
    for (int wall = 0; wall < 2; ++wall) {
        Sim s;
        const float wx = wall == 0 ? 6.0f : -6.0f;
        s.w.nearest = planes({{{0, 1, 0}, 0}, {{1, 0, 0}, wx}});
        s.vic = car({0, 0.5f, 0}, {0, 0, 20}, 1);
        s.atk = car({-1, 0.5f, -10}, {0, 0, 20}, 0);
        s.step(true);
        CHECK(s.in_mode("camera on the attacker"));   // no lanes
        const float at = s.until("[drop shot]");
        CHECK(soon_after(at, 1.5f, 2));
        const DropPlace p = drop_place(kTune.drop[2], 20.0f);
        CHECK_NEAR(s.o.cam.pos.z - s.vic.m.pos.z + 20.0f * kDt, p.ahead, 0.02);   // (the car moved after the step)
        CHECK_NEAR(s.o.cam.pos.x, wall == 0 ? -p.side : p.side, 0.02);        // +9.64 with the wall at +6, -9.64 at -6
        CHECK_NEAR(s.o.cam.pos.y, 0.25, 1e-3);                                // the ground + 0.25
        CHECK(s.o.cam.at.z < 0);                                              // looking back at the car
    }
}

// Establishing until 1.5 s, the drop shot until 2.5 s, then the hold: Revenge's last pose kept still (the cars moving)
// while the game's frame is not yet all its race camera; the cut to the race camera when it is
TEST(takedown_timeline_hold_and_cut) {
    Sim s;
    s.vic = car({0, 0.5f, 0}, {0, 0, 20}, 1);
    s.atk = car({-1, 0.5f, -10}, {0, 0, 20}, 0);
    s.chase_from = 3.0f;
    s.step(true);
    CHECK(s.o.on);
    CHECK(s.in_mode("blend in"));
    CHECK(s.until("establishing shot") > 0);
    CHECK_NEAR(s.until("drop shot"), 1.5, kDt + 1e-3);
    const float end = s.until("back to the game camera");
    CHECK_NEAR(end, 2.5, kDt + 1e-3);
    s.step();   // its entry: the hold
    CHECK(s.in_mode("holding"));
    CHECK(s.o.on);
    const V3 held = s.o.cam.pos;
    const std::uint32_t cut = s.o.cut;
    const V3 victim = s.vic.m.pos;
    while (s.t < 3.0f - 1e-4f) {
        s.step();
        CHECK(s.o.on);
        CHECK_NEAR(dist(s.o.cam.pos, held), 0, 1e-6);   // a still camera
    }
    CHECK(dist(s.vic.m.pos, victim) > 5);               // the world moved on
    s.step();                                           // chase 1: Revenge's cut to the race camera
    CHECK(!s.o.on);
    CHECK(s.o.cut != cut);
    CHECK(s.in_mode("off"));
    for (int i = 0; i < 30; ++i) CHECK(!s.step().on);
}

TEST(road_rage_ends_at_1_5) {
    Sim s;
    s.road_rage = true;
    s.vic = car({0, 0.5f, 0}, {0, 0, 20}, 1);
    s.atk = car({-1, 0.5f, -10}, {0, 0, 20}, 0);
    s.step(true);
    float off = -1;
    bool dropped = false;
    while (s.t < 4.0f) {
        const float at = s.t;
        s.step();
        dropped = dropped || s.in_mode("drop shot");
        if (!s.o.on && off < 0) off = at;
    }
    CHECK(!dropped);
    CHECK(soon_after(off, 1.5f, 2));
    // with the race camera not back yet: held until it is
    Sim h;
    h.road_rage = true;
    h.chase_from = 2.0f;
    h.vic = s.vic, h.atk = s.atk;
    h.vic.m.pos = {0, 0.5f, 0}, h.atk.m.pos = {-1, 0.5f, -10};
    h.step(true);
    CHECK(soon_after(h.until("holding"), 1.5f, 2));
    while (h.t < 2.0f - 1e-4f) CHECK(h.step().on);
    CHECK(!h.step().on);
}

// The revenge takedown: 0.5 blend to the roadside camera, the pass to 2.0, the 1.5 s blend to the loose orbit, frozen
// 3.5 - 4.0 with the orange flash, orbit to 4.5, veer to 5.5, a 0.05 s blend back: 5.55 s, run in full
TEST(revenge_stages) {
    Sim s;
    s.kind = Kind::kRevenge;
    s.vic = car({3, 0.5f, 4}, {0, 0, 20}, 1);
    s.vic.crashing = true;
    s.atk = car({0, 0.5f, 0}, {0, 0, 25}, 0);
    const std::vector<Rec> r = record(s, 7.0f);
    CHECK(r[0].name.find("blend in [blend to roadside camera]") != std::string::npos);
    CHECK(r[0].o.on);
    const Rec* watch = first(r, "watch the pass");
    const Rec* reverse = first(r, "turn back to the attacker");
    const Rec* reverse_blend = first(r, "blend to loose orbit");
    const Rec* pause = first(r, "pause");
    const Rec* rotate = first(r, "orbit the attacker");
    const Rec* veer = first(r, "veer");
    const Rec* end = first(r, "back to the game camera");
    const Rec* off = first(r, "off");
    CHECK(watch && reverse && reverse_blend && pause && rotate && veer && end && off);
    if (!(watch && reverse && reverse_blend && pause && rotate && veer && end && off)) return;
    CHECK(soon_after(watch->t, 0.5f, 2));
    CHECK(soon_after(reverse->t, 2.0f, 1));
    CHECK(soon_after(reverse_blend->t, 2.0f, 2));
    CHECK(soon_after(pause->t, 3.5f, 4));
    CHECK(soon_after(rotate->t, 4.0f, 1));
    CHECK(soon_after(veer->t, 4.5f, 1));
    CHECK(soon_after(end->t, 5.5f, 1));
    CHECK(soon_after(off->t, 5.55f, 3));   // run in full: 5.55 s (the end blend 0.05 s)
    CHECK(!off->o.on && off->o.wash == 0.0f);
    // the pause: frozen from the pause's entry to the orbit's, with the orange revenge flash at its start
    const Rec* f0 = nullptr;
    const Rec* f1 = nullptr;
    for (const Rec& x : r) {
        if (x.o.freeze && !f0) f0 = &x;
        if (f0 && !x.o.freeze && !f1) f1 = &x;
    }
    CHECK(f0 && f1);
    if (!(f0 && f1)) return;
    CHECK(f0 == pause + 1);
    CHECK(f1 == rotate + 1);
    // (it starts when the turn-back blend ends, a few steps after 3.5 s, and ends on the 4.0 s test, as in Revenge)
    CHECK(soon_after(f0->t, 3.5f, 5) && soon_after(f1->t, 4.0f, 2));
    CHECK(f0->o.flash == 1.0f);
    CHECK_NEAR(f0->o.flash_rgb.x, 1.0, 1e-6);
    CHECK_NEAR(f0->o.flash_rgb.y, 204.0 / 255, 1e-6);
    CHECK_NEAR(f0->o.flash_rgb.z, 127.0 / 255, 1e-6);
    CHECK_NEAR((f0 + 12)->o.flash, flash_alpha(13 * kDt, 0.8f), 1e-4);   // the cubic fade, on real time through the pause
    // the wash: in with the first blend, held, out with the last
    CHECK(watch->o.wash == 1.0f && (pause + 5)->o.wash == 1.0f);
    CHECK(r[10].o.wash > 0.0f && r[10].o.wash < 1.0f);
}

// The signature takedown: a 0.5 s blend into the orbit; frozen 0.5 - 1.5 s with a blue-white polaroid and the FOV punch
// at each end; at 3.0 s a 0.55 s blend from the orbit to the live race camera
TEST(signature_freezes_and_end_blend) {
    for (int split = 0; split < 2; ++split) {
        Sim s;
        s.kind = Kind::kSignature;
        s.split = split == 1;
        s.vic = car({0, 0.5f, 0}, {0, 0, 20}, 1);
        s.atk = car({-1, 0.5f, -10}, {0, 0, 20}, 0);
        s.step(true);
        CHECK(s.in_mode("blend to orbit"));
        float first = -1, second = -1;
        float max_flash = 0;
        while (s.t < 3.0f) {
            const float at = s.t;
            const bool was = s.o.freeze;
            s.step();
            max_flash = std::max(max_flash, s.o.flash);
            if (s.o.freeze && !was) {
                first = at;
                if (!s.split) {
                    CHECK(s.o.flash == 1.0f);
                    CHECK_NEAR(s.o.flash_rgb.x, 127.0 / 255, 1e-6);
                    CHECK_NEAR(s.o.flash_rgb.y, 204.0 / 255, 1e-6);
                    CHECK_NEAR(s.o.flash_rgb.z, 1.0, 1e-6);
                }
                CHECK_NEAR(s.o.fov, 60 + 60 * std::sin(8 * 3.14159 * kDt), 1e-3);   // the punch's first step
            }
            if (!s.o.freeze && was) {
                second = at;
                if (!s.split) CHECK(s.o.flash == 1.0f);
                CHECK_NEAR(s.o.fov, 60 + 60 * std::sin(8 * 3.14159 * kDt), 1e-3);
            }
        }
        CHECK(soon_after(first, 0.5f, 2));
        CHECK(soon_after(second, 1.5f, 1));
        if (s.split) CHECK(max_flash == 0.0f);   // no polaroid flash in split screen
        // the end blend: 0.55 s from the orbit to the race camera, then off
        const float blend = s.until("back to the game camera [blend to game camera]");
        CHECK(soon_after(blend, 3.0f, 2));
        V3 last{};
        float off = -1;
        while (s.t < 4.5f) {
            const float at = s.t;
            s.step();
            if (s.o.on) last = s.o.cam.pos;
            else if (off < 0) off = at;
        }
        CHECK(soon_after(off, blend + 0.55f, 1));
        CHECK(dist(last, s.game.m.pos) < 0.05f);   // the blend's last step is all but the race camera
    }
}

TEST(ease_curve) {
    CHECK_NEAR(ease(0), 0, 1e-7);
    CHECK_NEAR(ease(1), 1, 1e-7);
    CHECK_NEAR(ease(0.5f), 0.5, 1e-7);
    CHECK_NEAR(ease(0.25f), 0.065612793, 1e-6);   // smoothstep(smoothstep(0.25)) = smoothstep(0.15625)
    CHECK_NEAR(ease(0.75f), 1 - 0.065612793, 1e-6);
    float prev = 0;
    for (int i = 1; i <= 100; ++i) {
        const float v = ease(i / 100.0f);
        CHECK(v >= prev);
        prev = v;
    }
}

TEST(fov_punch_wave) {
    const Tune::Wave& w = kTune.sig_fov;
    CHECK_NEAR(apply_wave(1.0f / 16, w), 60, 1e-3);    // +60 at 1/16 s
    CHECK_NEAR(apply_wave(3.0f / 16, w), -60, 1e-3);   // -60 at 3/16 s
    CHECK_NEAR(apply_wave(0.125f, w), 0, 1e-3);
    CHECK_NEAR(apply_wave(0.2f, w), 60 * std::sin(8 * 3.14159 * 0.2), 1e-3);
    CHECK_NEAR(kTune.sig_punch_len, 0.25, 0);
}

TEST(flash_curve_and_colours) {
    CHECK(flash_alpha(0.0f, 0.8f) == 1.0f);
    CHECK(flash_alpha(0.124f, 0.8f) == 1.0f);
    CHECK_NEAR(flash_alpha(0.125f, 0.8f), 0.6006775, 1e-6);   // ((0.8 - 0.125) / 0.8)^3
    CHECK_NEAR(flash_alpha(0.4f, 0.8f), 0.125, 1e-6);
    CHECK_NEAR(flash_alpha(0.8f, 0.8f), 0, 1e-7);
    const V3 pol = flash_screen_rgb(kTune.polaroid_rgb), rev = flash_screen_rgb(kTune.revenge_rgb);
    CHECK_NEAR(pol.x, 127.0 / 255, 1e-6);
    CHECK_NEAR(pol.y, 204.0 / 255, 1e-6);
    CHECK_NEAR(pol.z, 1.0, 1e-6);
    CHECK_NEAR(rev.x, 1.0, 1e-6);
    CHECK_NEAR(rev.z, 127.0 / 255, 1e-6);
}

// a wide straight lane: the camera car starts ~30 m ahead along the victim's lane (0.5 m up, lane centre) and drives
// back towards it at 30 / 1.8 m/s, looking at it
TEST(camera_car_on_a_straight_lane) {
    Sim s;
    const Lanes lanes = straight_lane(20, 10);
    s.w.lanes = &lanes;
    s.vic = car({0, 0.5f, 12.5f}, {0, 0, 10}, 1);
    s.vic.lane = {0, 2, 1};
    s.atk = car({-1, 0.5f, 0}, {0, 0, 10}, 0);
    s.step(true);
    CHECK(s.in_mode("blend to camera car"));
    s.step();   // the 0.01 s blend is a cut: the camera car's view from the second step
    CHECK(s.in_mode("[camera car]"));
    const float speed = 30.0f / 1.8f;
    CHECK_NEAR(s.o.cam.pos.z, 12.5 + 30 - 2 * speed * kDt, 0.1);
    CHECK_NEAR(s.o.cam.pos.x, 0, 1e-3);
    CHECK(s.o.cam.pos.y > 0.45f && s.o.cam.pos.y < 0.95f);   // 0.5 off the road (then pushed out of it a little)
    CHECK(s.o.cam.at.z < -0.9f);                             // looking back down the lane at the victim
    const float z0 = s.o.cam.pos.z;
    for (int i = 0; i < 30; ++i) s.step();
    CHECK_NEAR(z0 - s.o.cam.pos.z, 30 * speed * kDt, 0.1);
    // too short a lane (it ends before 30 m): the camera on the attacker instead
    Sim t;
    const Lanes short_lane = straight_lane(6, 10);
    t.w.lanes = &short_lane;
    t.vic = s.vic;
    t.vic.m.pos = {0, 0.5f, 12.5f};
    t.atk = car({-1, 0.5f, 0}, {0, 0, 10}, 0);
    t.step(true);
    CHECK(t.in_mode("blend to camera on the attacker"));
    // a narrow lane (not wider than 5 m): the camera on the attacker
    Sim n;
    const Lanes narrow = straight_lane(20, 4.5f);
    n.w.lanes = &narrow;
    n.vic = t.vic;
    n.atk = t.atk;
    n.step(true);
    CHECK(n.in_mode("blend to camera on the attacker"));
}

// the camera on the attacker: its mount, chosen once from where the victim is (the attacker's box: x -1..1, y 0..1.4,
// z -2..2)
TEST(mount_choice) {
    struct Case { V3 victim; bool turned; V3 cam; };
    const Case cases[] = {
        {{3, 0.5f, -20}, false, {1.6f, 0.7f, 1.8f}},      // behind on the right, within half the FOV of straight back: Right
        {{0.5f, 0.5f, -10}, false, {0, 1.8f, 1.8f}},      // within the attacker's half-width: Centre
        {{5, 0.5f, 10}, false, {-1.2f, 1.525f, 1.8f}},    // ahead on the right: the opposite upper control point
        // facing -z, the victim straight behind on the left: the world back axis against a local vector (a quirk,
        // kept for fidelity) gives the right control point, not the left mount
        {{3, 0.5f, 20}, true, {-1.2f, 1.525f, -1.8f}},
    };
    for (const Case& c : cases) {
        Sim s;
        s.vic = car(c.victim, {0, 0, 0}, 1);
        s.atk = car({0, 0.5f, 0}, {0, 0, 0}, 0);
        s.atk.m.pos = {0, 0, 0};
        if (c.turned) s.atk.m.right = {-1, 0, 0}, s.atk.m.at = {0, 0, -1};
        s.step(true);
        CHECK(s.in_mode("blend to camera on the attacker"));
        for (int i = 0; i < 20; ++i) s.step();
        CHECK(s.in_mode("establishing shot [camera on the attacker]"));
        CHECK_NEAR(s.o.cam.pos.x, c.cam.x, 1e-4);
        CHECK_NEAR(s.o.cam.pos.y, c.cam.y, 1e-4);
        CHECK_NEAR(s.o.cam.pos.z, c.cam.z, 1e-4);
        CHECK_NEAR(s.o.fov, 60, 1e-4);
    }
}

// a takedown whose victim leaves the feed: the last pose held, then the return once the race camera is back
TEST(victim_lost_holds_then_returns) {
    Sim s;
    s.vic = car({0, 0.5f, 0}, {0, 0, 20}, 1);
    s.atk = car({-1, 0.5f, -10}, {0, 0, 20}, 0);
    s.chase_from = 1.0f;
    s.step(true);
    for (int i = 0; i < 20; ++i) s.step();
    s.vic.known = false;
    s.step();
    CHECK(s.o.on);
    CHECK(s.in_mode("car lost"));
    const V3 held = s.o.cam.pos;
    while (s.t < 1.0f - 1e-4f) {
        s.step();
        CHECK(s.o.on);
        CHECK_NEAR(dist(s.o.cam.pos, held), 0, 1e-6);
    }
    CHECK(!s.step().on);
    // a new takedown starts again from the race camera
    s.vic.known = true;
    s.step(true);
    CHECK(s.o.on);
    CHECK(s.in_mode("blend in"));
}

TEST_MAIN("revengecam: TAKEDOWN CAMERA: Revenge")
