// takedowncam.cpp -- TAKEDOWN CAMERA: Revenge (takedowncam.h): the feed's ticks to Revenge's director and back
#include "takedowncam.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace b3replay {

// A drawn sequence that outlives the game's own takedown camera (a revenge takedown runs 5.55 s; the game is back on its
// race camera at 3.0 s, at full speed, slow motion over at 2.8 s): true runs Revenge's whole length (exact: the player
// drives some 2.5 s without seeing their car, a pause included -- in Revenge the game was paused or slowed then), false
// ends the drawn sequence when the game is back on its race camera. To be judged in a window run;
// B3_TAKEDOWN_FULL=0 / 1 wins. Both moments are logged either way.
constexpr bool kRunFullLength = true;

namespace {

constexpr std::uint32_t kRaceCars = 0x522660u + 0x12AD50u, kRaceCarSize = 0x27D0u;
// Road Rage's logics (finishcam.cpp: __vt__23CB3OfflineRoadRageLogic, __vt__26CB3OnlineRoadRageRaceLogic)
constexpr std::uint32_t kRoadRageLogic = 0x4DEE00u, kOnlineRoadRageLogic = 0x4DEAA0u;

int race_car_index(std::uint32_t id) {
    if (id < kRaceCars || (id - kRaceCars) % kRaceCarSize != 0 || (id - kRaceCars) / kRaceCarSize >= 8) return -1;
    return int((id - kRaceCars) / kRaceCarSize);
}

revenge::V3 v3(const float* f) { return {f[0], f[1], f[2]}; }
revenge::Mat mat(const Mat34& m) { return {v3(m.r[0]), v3(m.r[1]), v3(m.r[2]), v3(m.r[3])}; }

// a vehicle's box in its own frame: the vehicle data's (+0xE80 / +0xE90, the shadow box), else a box from its radius
void box_of(const Vehicle& v, revenge::V3& inf, revenge::V3& sup) {
    if (v.shadow.sup[0] > v.shadow.inf[0] && v.shadow.sup[2] > v.shadow.inf[2]) {
        inf = v3(v.shadow.inf);
        sup = v3(v.shadow.sup);
        return;
    }
    const float r = v.radius > 0 ? v.radius : 2.5f;   // (no box captured: a car's proportions in its radius)
    inf = {-0.4f * r, 0.0f, -0.9f * r};
    sup = {0.4f * r, 0.6f * r, 0.9f * r};
}

const Vehicle* race_car(const Tick& t, std::uint32_t id) {
    if (id == 0) return nullptr;
    for (const Vehicle& v : t.vehicles)
        if (v.id == id && v.kind == VehicleKind::kRaceCar) return &v;
    return nullptr;
}

revenge::Car car_of(const Tick& t, std::uint32_t id, std::uint16_t lane, std::uint16_t seg) {
    revenge::Car c;
    const Vehicle* v = race_car(t, id);
    if (!v) return c;
    c.known = true;
    c.index = race_car_index(id);
    c.m = mat(v->main);
    c.vel = v3(v->motion);
    c.crashing = c.index >= 0 && (t.takedown.crashing >> c.index & 1u) != 0;
    if (lane != 0xFFFF) c.lane = revenge::LaneSeg{lane, seg, 1};
    box_of(*v, c.inf, c.sup);
    return c;
}

}  // namespace

TakedownCam& TakedownCam::instance() {
    static TakedownCam* c = new TakedownCam();   // never destroyed (the game thread may outlive static destruction)
    return *c;
}

// TAKEDOWN CAMERA is held back for a later update: hidden from the settings, always Original whatever
// the ini says (`takedown_camera` stays reserved); for its development only, a check run (native_play --strict:
// B3NATIVE_STRICT_RUN=1) with B3_TAKEDOWN_CAMERA=1 films with Revenge's cameras. Off, nothing of it runs: native_play
// publishes no takedown records or lanes (b3r_takedown_camera 0) and the world grid is never built
bool takedown_camera_dev() {
    const char* strict = std::getenv("B3NATIVE_STRICT_RUN");
    const char* e = std::getenv("B3_TAKEDOWN_CAMERA");
    return strict && *strict == '1' && e && *e == '1';
}

void TakedownCam::set_level(int /*the setting: ignored*/) {
    level_.store(takedown_camera_dev() ? 1 : 0);
}

void TakedownCam::on_tick(Tick& t) {
    t.takedown_cam[0] = t.takedown_cam[1] = Tick::TakedownCamTick{};
    if (level_.load() != 1 || t.fe_car != 0) {   // (Original; the front end: the next race is a new one)
        for (View& v : view_) {
            if (v.running) v.director.new_race();
            v.was_active = v.running = v.freezing = false;
            v.logged.clear();
        }
        lanes_seen_ = nullptr;
        return;
    }
    if (t.lanes.get() != lanes_seen_) {   // a new route: a new race (Revenge seeds its generator once per camera manager)
        lanes_seen_ = t.lanes.get();
        for (View& v : view_) v.director.new_race();
    }
    revenge::World world;
    bool world_built = false;
    for (int p = 0; p < 2; ++p) {
        View& v = view_[p];
        const HostTakedown::Player& h = t.takedown.p[p];
        const bool active = t.takedown.valid && h.active && (p == 0 || t.split);
        const bool start = active && !v.was_active;
        v.was_active = active;
        if (start) {
            v.left_race_cam = v.back_on_race_cam = v.cut_at_race_cam = false;
            v.running = true;
            v.victim = h.victim;
            v.attacker = h.attacker;
            // (B3_TAKEDOWN_KIND=1 / 2, a check aid: film every takedown as a revenge / signature takedown; no save stands at a
            // real signature takedown, and a revenge takedown takes a rival who took you down first)
            static const int forced = [] { const char* e = std::getenv("B3_TAKEDOWN_KIND"); return e && (*e == '1' || *e == '2') ? *e - '0' : -1; }();
            v.kind = forced >= 0 ? forced : h.kind;
            v.prev_timer = h.timer;
            v.prev_vblank = t.vblank;
            v.have_now = false;
        }
        if (!v.running) continue;
        // the times: real (the manager's timer while it runs, then the VBlanks at its rate) and the world's (gWorld's
        // clock, slowed in slow motion; 0 while Revenge's simulation pause holds the frame)
        float real_dt = 0;
        if (active && h.timer >= 0.0f && v.prev_timer >= 0.0f) {
            real_dt = std::clamp(h.timer - v.prev_timer, 0.0f, 0.25f);
            if (t.vblank > v.prev_vblank && real_dt > 0)
                v.vblank_dt = std::clamp(real_dt / float(t.vblank - v.prev_vblank), 1.0f / 70.0f, 1.0f / 40.0f);
        } else if (t.vblank > v.prev_vblank) {
            real_dt = std::min(0.25f, v.vblank_dt * float(t.vblank - v.prev_vblank));
        }
        v.prev_timer = active ? h.timer : -1.0f;
        v.prev_vblank = t.vblank;
        float world_dt = v.have_now ? std::clamp(t.now - v.prev_now, 0.0f, 0.25f) : 0.0f;
        v.prev_now = t.now;
        v.have_now = true;
        if (v.freezing) world_dt = 0;
        if (!world_built) {   // the world, once a tick (both views share it)
            world_built = true;
            world.nearest = nearest_ ? nearest_ : revenge::NearestHit([](const revenge::V3&, const revenge::V3&, revenge::Hit*) { return false; });
            world.lanes = t.lanes.get();
            for (const Vehicle& w : t.vehicles) {
                revenge::Body b;
                b.id = w.id;
                b.m = mat(w.main);
                box_of(w, b.inf, b.sup);
                b.radius = w.radius > 0 ? w.radius : std::sqrt(b.sup.x * b.sup.x + b.sup.y * b.sup.y + b.sup.z * b.sup.z);
                b.vel = v3(w.motion);
                if (w.kind == VehicleKind::kRaceCar) {
                    b.race_car = race_car_index(w.id);
                    const bool player = w.id == kPlayerRaceCar || (t.split && w.id == kPlayerRaceCar + kRaceCarSize);
                    b.type = player ? revenge::BodyType::kPlayerCar : revenge::BodyType::kAICar;
                    b.crashing = b.race_car >= 0 && (t.takedown.crashing >> b.race_car & 1u) != 0;
                } else if (w.kind == VehicleKind::kCrashed) {
                    b.type = revenge::BodyType::kCrashingTraffic;
                    b.crashing = true;
                } else {
                    b.type = revenge::BodyType::kTraffic;
                }
                world.bodies.push_back(b);
            }
        }
        const Camera& gc = p == 0 ? t.cam : t.view2.cam;
        // the game's camera "back" for Revenge's return: no longer its takedown camera (its takedown share 0) -- the race
        // camera, or another of its own (a crash camera: the player's own crash, which Revenge's hold must not hide);
        // while its takedown camera still has a share, the chase share says how far it is back (view 2: its own)
        const float game_chase = gc.takedown > 0.0f ? (p == 0 ? gc.chase : t.view2.chase) : 1.0f;
        world.viewport.near_clip = gc.znear > 0 ? gc.znear : 0.1f;
        world.viewport.fov = gc.fov > 0 ? gc.fov : 60.0f;
        world.viewport.aspect = gc.half_h > 0 ? gc.half_w / gc.half_h : 4.0f / 3.0f;
        revenge::Input in;
        in.start = start;
        in.kind = revenge::Kind(std::min(v.kind, 2));
        in.road_rage = t.score.valid && (t.score.logic == kRoadRageLogic || t.score.logic == kOnlineRoadRageLogic);
        in.split = t.split;
        in.real_dt = real_dt;
        in.world_dt = world_dt;
        const bool same = h.victim == v.victim && h.attacker == v.attacker;   // (the record's lanes are these cars')
        in.victim = car_of(t, v.victim, same ? h.victim_lane : 0xFFFF, h.victim_seg);
        in.attacker = car_of(t, v.attacker, same ? h.attacker_lane : 0xFFFF, h.attacker_seg);
        in.game.valid = gc.valid;
        in.game.m = mat(gc.m);
        in.game.fov = gc.fov;
        in.game.chase = game_chase;
        in.world = &world;
        revenge::Output o = v.director.step(in);
        const bool revenge_on = o.on;   // (the director's own answer, before a cut at the race camera)
        // the game's camera off its race camera (its takedown camera), then back on it: logged; kRunFullLength false ends
        // the drawn sequence there
        if (gc.takedown > 0.0f) v.left_race_cam = true;
        else if (v.left_race_cam && !v.back_on_race_cam) {
            v.back_on_race_cam = true;
            static const bool full = [] { const char* e = std::getenv("B3_TAKEDOWN_FULL"); return e && (*e == '0' || *e == '1') ? *e == '1' : kRunFullLength; }();
            std::printf("[takedowncam] poll %u: view %d: the game off its takedown camera (timer %.2f s); Revenge's sequence %s\n", t.poll, p,
                        double(h.timer), !o.on ? "already handed back" : full ? "goes on (full length)" : "ends here (TAKEDOWN_FULL off)");
            std::fflush(stdout);
            if (o.on && !full) v.cut_at_race_cam = true;
        }
        if (v.cut_at_race_cam && o.on) {   // (the director still steps, so the log says where Revenge's own end would come)
            o.on = false;
            o.freeze = false;
        }
        if (v.logged != v.director.mode_name()) {
            v.logged = v.director.mode_name();
            std::printf("[takedowncam] poll %u: view %d: %s (%s, timer %.2f s, chase %.2f)\n", t.poll, p, v.logged.c_str(),
                        v.kind == 2 ? "signature takedown" : v.kind == 1 ? "revenge takedown" : in.road_rage ? "Road Rage takedown" : "takedown",
                        double(h.timer), double(game_chase));
            std::fflush(stdout);
        }
        // Revenge's simulation pause: the drawn frame held at the pause's first tick
        if (o.freeze && !v.freezing) {
            v.freeze_poll = t.poll;
            std::printf("[takedowncam] poll %u: view %d: Revenge's pause: the frame held\n", t.poll, p);
            std::fflush(stdout);
        } else if (!o.freeze && v.freezing) {
            std::printf("[takedowncam] poll %u: view %d: the pause over (%u polls held): the live frame again\n", t.poll, p, t.poll - v.freeze_poll);
            std::fflush(stdout);
        }
        v.freezing = o.freeze;
        static const bool trace = [] { const char* e = std::getenv("B3_TAKEDOWNCAM_TRACE"); return e && *e == '1'; }();
        if (trace)
            std::printf("[takedowncam] trace poll %u view %d: on %d flash %.3f (%.2f %.2f %.2f) wash %.2f freeze %d fov %.1f real %.4f world %.4f\n", t.poll, p,
                        o.on ? 1 : 0, double(o.flash), double(o.flash_rgb.x), double(o.flash_rgb.y), double(o.flash_rgb.z), double(o.wash),
                        o.freeze ? 1 : 0, double(o.fov), double(real_dt), double(world_dt));
        if (!o.on) {
            if (!active && !revenge_on) {   // (Revenge's sequence handed back and the game's manager done)
                if (v.cut_at_race_cam) {
                    std::printf("[takedowncam] poll %u: view %d: Revenge's own end would have come here\n", t.poll, p);
                    std::fflush(stdout);
                }
                v.running = false;
            }
            continue;
        }
        Tick::TakedownCamTick& c = t.takedown_cam[p];
        c.on = true;
        c.cut = o.cut;
        const revenge::V3* rows[4] = {&o.cam.right, &o.cam.up, &o.cam.at, &o.cam.pos};
        for (int r = 0; r < 4; ++r) c.m[r][0] = rows[r]->x, c.m[r][1] = rows[r]->y, c.m[r][2] = rows[r]->z;
        c.fov = o.fov;
        c.flash = o.flash;
        c.flash_rgb[0] = o.flash_rgb.x, c.flash_rgb[1] = o.flash_rgb.y, c.flash_rgb[2] = o.flash_rgb.z;
        c.wash = o.wash;
        c.freeze_poll = o.freeze ? v.freeze_poll : 0;
        if (o.roll != 0.0f) {   // (a roll not in the matrix: about the view axis)
            const float a = o.roll * 3.14159265f / 180.0f, cs = std::cos(a), sn = std::sin(a);
            for (int k = 0; k < 3; ++k) {
                const float r0 = c.m[0][k], u0 = c.m[1][k];
                c.m[0][k] = r0 * cs + u0 * sn;
                c.m[1][k] = u0 * cs - r0 * sn;
            }
        }
    }
}

void takedown_camera(Camera& c, const Tick::TakedownCamTick& a, const Tick::TakedownCamTick& b, float u) {
    float m[4][3];
    for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 3; ++k) m[r][k] = a.m[r][k] + (b.m[r][k] - a.m[r][k]) * u;
    auto norm = [](float* v) {
        const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (l > 1e-8f) v[0] /= l, v[1] /= l, v[2] /= l;
    };
    // (the eased rows kept orthonormal: at, then right from up x at, then up from at x right)
    float* right = m[0];
    float* up = m[1];
    float* at = m[2];
    norm(at);
    right[0] = up[1] * at[2] - up[2] * at[1], right[1] = up[2] * at[0] - up[0] * at[2], right[2] = up[0] * at[1] - up[1] * at[0];
    norm(right);
    up[0] = at[1] * right[2] - at[2] * right[1], up[1] = at[2] * right[0] - at[0] * right[2], up[2] = at[0] * right[1] - at[1] * right[0];
    for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 3; ++k) c.m.r[r][k] = m[r][k];
    for (int k = 0; k < 3; ++k) c.lod_pos[k] = m[3][k];
    const float fov = a.fov + (b.fov - a.fov) * u;
    constexpr float kHalfRad = 3.14159265f / 360.0f;
    if (fov > 0.5f && fov < 170.0f && c.fov > 0.5f && c.fov < 170.0f) {
        const float z = std::tan(fov * kHalfRad) / std::tan(c.fov * kHalfRad);
        c.half_w *= z;
        c.half_h *= z;
        c.fov = fov;
    }
    c.chase = 0.0f;   // (not the game's chase camera: the drawn-only chase offsets stay off)
    c.takedown = 1.0f;   // (a takedown camera: the HUD's world-anchored markers hidden)
    c.crash = 0.0f;
    c.bumper = 0.0f;
}

}  // namespace b3replay
