// revengecam.h -- TAKEDOWN CAMERA: Revenge (takedowncam.h is the glue to the feed and the view). The option follows
// Burnout Revenge's takedown camera: its shots, timings and screen effects are rebuilt in our own code, and every value
// is in `kTune`. Pure: no feed, no renderer, no guest -- the world, the cars and the lanes come in through `World` and
// `Input`, the camera goes out through `Output`, so tests drive it with made-up worlds.
//
// Conventions: a matrix is four rows right, up, at, pos (row vectors, world = local * M), y up, metres, angles in
// degrees unless a name says otherwise. Times: `real_dt` is the real (not slowed) time since the last step -- the
// stages' running time, the blends, the flashes and the FOV punch run on it; `world_dt` is the game world's time since
// the last step (slowed in slow motion, 0 while frozen) -- the cameras move on it.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace b3replay::revenge {

struct V3 {
    float x = 0, y = 0, z = 0;
};
struct Mat {
    V3 right{1, 0, 0}, up{0, 1, 0}, at{0, 0, 1}, pos{};
};

// ---------------------------------------------------------------------------------------------------------------------
// The tuning table: every value the cameras use, in one place -- Burnout Revenge's own, as the released game has them
// (checked against it: none differs). The few that are our own additions (not part of Revenge's behaviour) are grouped
// at the end and say so.
struct Tune {
    // The standard takedown: the establishing shot until 1.5 s, the drop shot until 2.5 s
    float establishing_end = 1.5f, action_end = 2.5f;
    float wide_lane = 5.0f;                       // the victim's lane segment wider than this: the camera car
    float lane_car_time = 1.8f, lane_car_distance = 30.0f;   // the camera car: 30 m from the victim, 1.8 s to reach it
    float lane_car_blend = 0.01f, mount_blend = 0.25f;     // the blends into the camera car / the camera on the attacker
    std::uint32_t seed = 0x02B9D6F8u;             // the random generators' seed (takedown, roadside camera, loose orbit)
    int drop_tries = 6;                           // the drop shot: up to 6 picks while the world hides the victim
    struct DropShot { float angle, distance, fov, dutch; bool car_relative; };
    DropShot drop[4] = {{45, 20, 60, 0, false}, {60, 10, 60, 0, false}, {320, 15, 60, 0, false}, {270, 20, 60, 0, false}};
    float ahead_k1 = 0.9f, ahead_k2 = 1.1f, ahead_div = 3.0f, ahead_add = 6.0f;   // ahead = speed * 0.9 * 1.1 / 3 + 6
    // The revenge takedown: each stage's end time (blend in, pass, turn back, pause, orbit, veer, back to the game)
    float revenge_stage[7] = {0.5f, 2.0f, 3.5f, 4.0f, 4.5f, 5.5f, 5.55f};
    float revenge_end_blend = 0.05f;              // the blend back to the game camera = [6] - [5]
    float revenge_blocked_blend = 0.01f;          // the turn back when the world is between the cars: a cut
    // The signature takedown
    float sig_blend_in = 0.5f, sig_polaroid[2] = {0.5f, 1.5f}, sig_end = 3.0f, sig_end_blend = 0.55f;

    // The drop shot, and the camera checks shared by the shots
    float drop_ground_offset = 0.25f;             // camera = ground + 0.25
    float drop_loa_turn = 2.0f;                   // the line of action turns to the velocity: normalise(velFlat) * 2 * dt
    float los_raise = 0.5f;                       // the line of sight's start raised 0.5 m per blocking vehicle
    float drop_pull_in = 0.5f;                    // a wall between the player and the camera: hit point + 0.5 x hit normal
    V3 drop_box_inf{-0.35f, -0.35f, -0.15f}, drop_box_sup{0.35f, 0.35f, 2.5f};   // the camera's box against the vehicles
    float snap_reach = 5.0f, snap_offset = 0.5f;  // the ground snaps: +-5 m along the camera's up, then 0.5 off
    float ground_up = 1.5f, ground_down = 150.0f;   // the ground under p: a ray (p.y + 1.5) .. (p.y - 150)
    float still_eps = 2.32831e-10f;               // 2^-32: "standing still" / zero-length tests
    V3 push_pad{0.75f, 0.5f, 0.75f};              // the push out of the walls: the padded near-plane corner
    float push_extra = 0.1f;                      // the push out of the walls: normal * (penetration + 0.1)

    // The camera car (a camera driving down the victim's lane towards it)
    float lane_car_placement = 0.5f;               // where across the lane (0 left rung .. 1 right rung)
    float lane_car_height = 0.5f;                  // height above the lane (0, 0.5, 0)
    int lane_car_max_segments = 30;                // the walk along the lane gives up at 30 segments
    V3 lane_car_reaction_inf{-0.2f, -0.3f, -1.0f}, lane_car_reaction_sup{0.2f, 0.2f, 15.0f};   // vehicles in it: dodged
    V3 lane_car_body_inf{-0.2f, -0.1f, -0.2f}, lane_car_body_sup{0.2f, 0.15f, 0.4f};           // the camera's box
    float lane_car_side_speed = 7.5f;              // the dodge: |displacement| <= dt * 7.5
    float lane_car_push_min = 0.3f;                // the dodge: clamp(1 - z / reach, 0.3, 1)
    float lane_car_place_min = -0.1f, lane_car_place_max = 1.1f;
    float lane_car_escape = 5.0f;                  // a vehicle moving sideways faster than 5 m/s flips the dodge
    float lane_car_follow = 0.8f;                  // the lagging aim point: focus += movement * 0.8

    // The camera on the attacker (a mount on the attacker's car, looking at the victim)
    float mount_side_out = 0.6f, mount_side_height = 0.5f, mount_front = 0.9f, mount_roof = 0.4f;
    float mount_cube = 0.35f;                     // the +-0.35 m camera box
    V3 mount_safe{0, 3, 7};                       // the fallback mount (car-local)
    float mount_fov = 60.0f;
    float mount_shake_range = 3.0f, mount_shake_k = 2.0f, mount_shake_min = 0.1f;   // k = 1 - min(d, 3) / 3; max(2k, 0.1)
    float mount_block_side = 0.5f, mount_block_up = 0.5f, mount_block_down = 0.2f;  // the world check around the lens

    // The camera waves (start, length, amplitude, frequency, combine frequency, decay)
    struct Wave { float start, len, amp, freq, comb, decay; };
    Wave sig_fov{0, 0.25f, 60, 8, 0, 0};          // the signature takedown polaroid's FOV punch
    float sig_punch_len = 0.25f;                  // the FOV punch's length
    Wave wind_x{0, 1, 1, 9, 12, 0}, wind_y{0, 1, 0.7f, 10, 17, 0}, wind_z{0, 1, 0, 0, 0.5f, 0};   // the wind shake, per axis
    float wind_shake_len = 1.0f;                  // the wind shake's length (restarted while the mount is on)

    // The flashes (full for 0.125 s, then ((L - t) / L)^3 to L)
    float flash_len = 0.8f, flash_full = 0.125f;
    V3 polaroid_rgb{1.0f, 1.6f, 2.0f}, revenge_rgb{2.0f, 1.6f, 1.0f};   // the flash colours (blend: additive)
    float ps2_rgb_scale = 127.95f, ps2_rgb_cap = 255.9f;                // screen colour: min(rgb * 127.95, 255.9)
    // The revenge wash (for the caller's drawing of Output::wash)
    V3 wash_rgb{0.56f, 0.38f, 0.23f};             // the wash's colour
    float wash_alpha = 0.3f;                      // its alpha at full (normal blend)
    float wash_bloom_threshold = 0.13f;           // the bloom threshold while it is on

    // The roadside camera (the revenge takedown's pass: the victim drives past it; 0.3 s ahead, 5 m off)
    float pass_time = 0.3f, pass_distance = 5.0f;
    float pass_airborne = 2.0f, pass_low = 0.6f, pass_up = 1.0f;   // height > 2 ? y -= 0.6 height : y += 1
    float pass_back = 0.1f, pass_focus = 0.4f, pass_cam = 0.2f;    // the drift (per frame)
    float pass_fov_k = 3.0f, pass_fov_d = 6.0f, pass_fov_min = 60.0f, pass_fov_max = 100.0f;
    float pass_jitter = 0.02f;                    // the hand-held jitter: unit random * 0.02 - 0.01 per axis
    float pass_approach = 8.0f;                   // beyond 2 x distance, it closes at 8 m/s
    float pass_fov = 60.0f;

    // The orbit (the signature takedown's circle round the victim)
    float orbit_height = 2.0f, orbit_radius = 6.0f, orbit_offset = 35.0f, orbit_offset_nogo = 90.0f, orbit_speed = 60.0f;
    float orbit_max_height = 5.5f;                // the rig's height: min(car.y - t.y, 5.5 - height)
    float orbit_fov = 60.0f;
    // The loose orbit (the revenge takedown's banking circle round the attacker)
    float loose_speed = 10.0f, loose_height = 10.0f, loose_radius = 5.0f;
    float loose_bank_min = 0.3f, loose_bank_max = 0.6f, loose_bank_speed = 150.0f, loose_time_to_change = 0.6f;
    float loose_speed2 = 80.0f, loose_bank_speed2 = 100.0f;   // from the orbit stage on
    float loose_veer_decay = 0.95f;               // the veer: its coast *= 0.95 per frame
    float loose_retry = 90.0f;                    // a blocked view: up to four 90-degree jumps
    V3 loose_box_inf{-1.0f, -0.35f, -1.0f}, loose_box_sup{1.0f, 0.35f, 1.0f};   // the camera's box
    float loose_bump = 0.2f;                      // a vehicle touching the camera raises the orbit 0.2 m

    // The blends
    float blend_instant = 3.0517578e-05f;         // 2^-15: a length below it is no blend
    float slerp_lerp = 0.999f;                    // the slerp: plain lerp when the dot is >= 0.999

    // Ours (not part of Revenge's behaviour)
    float cut_blend = 0.02f;                      // a blend this short is a cut (Output::cut)
    float ground_ray = 50.0f;                     // the ray down for a body's "distance to the world" / ground normal
    int orbit_search_cap = 3600;                  // the orbit's search round the circle: at most this many steps
};
extern const Tune kTune;

// ---------------------------------------------------------------------------------------------------------------------
// The world
struct Hit {
    V3 point, normal;
    float t = 1.0f;            // 0..1 along the segment
    float penetration = 0.0f;  // the segment's length past the hit, (1 - t) * |b - a|
};
// The track (the drawn route's opaque triangles: walls, road, kerbs, buildings), the nearest hit on a..b
using NearestHit = std::function<bool(const V3& a, const V3& b, Hit* hit)>;

enum class BodyType : std::uint8_t { kAICar = 0, kNetworkCar = 1, kPlayerCar = 2, kTraffic = 3, kCrashingTraffic = 4,
                                     kCheckedTraffic = 5, kOther = 6 };
struct Body {
    std::uint32_t id = 0;      // the feed's vehicle id (guest address)
    BodyType type = BodyType::kOther;
    Mat m;                     // its frame (pos: its origin)
    V3 inf, sup;               // its box in its own frame
    float radius = 0;          // its bounding sphere about pos (|sup| when not known)
    V3 vel;                    // world m/s
    bool crashing = false;
    int race_car = -1;         // a race car's index 0..7, -1 not a race car
};

// The route's AI lanes (B3's lane network: rungs of node pairs, segment s from rung s to s + 1)
struct Lanes {
    struct Lane {
        std::uint16_t segments = 0;
        bool loops = false;
        std::vector<std::uint16_t> rungs;     // 2 per rung (left, right node), segments + 1 rungs (looping: segments)
        std::vector<std::uint8_t> type;       // per segment: the type flags (& 7: the segment's type; 5 and 7 no-go)
        std::vector<std::uint8_t> next_lane;  // per segment x2: the neighbour lanes (left, right), 0xFF none
        std::vector<std::uint16_t> next_seg;  // per segment x2: their segments
    };
    std::vector<V3> nodes;
    std::vector<Lane> lanes;
    bool empty() const { return lanes.empty(); }
};
struct LaneSeg {
    int lane = -1;
    int seg = 0;
    std::uint8_t flags = 0;    // bit 0: valid
};

struct Viewport {
    float near_clip = 0.1f;    // m
    float fov = 60.0f;         // degrees (horizontal, as the camera's)
    float view_window = 1.0f;  // the view window's scale
    float aspect = 4.0f / 3.0f;
};

struct World {
    NearestHit nearest;              // never null in use (tests: a flat ground, a wall)
    std::vector<Body> bodies;        // every vehicle (race cars, traffic, crashed vehicles)
    const Lanes* lanes = nullptr;    // null or empty: no lanes (the lane cameras then fall back)
    Viewport viewport;
};

struct Car {
    bool known = false;
    int index = -1;                  // race car index
    Mat m;
    V3 vel;
    bool crashing = false;           // the car's crashing flag (B3: race car +0x18EA)
    LaneSeg lane;                    // its current AI lane segment (B3: race car +0x18B4 / +0x18B8)
    V3 inf, sup;                     // its box
};

struct GameCamera {
    bool valid = false;
    Mat m;
    float fov = 60.0f;
    float chase = 1.0f;              // the share of the game's race (chase) camera in its frame now, 0..1
};

enum class Kind : std::uint8_t { kTakedown = 0, kRevenge = 1, kSignature = 2 };

struct Input {
    bool start = false;              // the game's takedown camera started this step (a new takedown)
    Kind kind = Kind::kTakedown;
    bool road_rage = false;          // Road Rage
    bool split = false;              // two views (no polaroid flashes in split screen)
    float real_dt = 0, world_dt = 0;
    Car victim, attacker;
    GameCamera game;
    const World* world = nullptr;
};

struct Output {
    bool on = false;                 // false: draw the game's camera
    Mat cam;
    float fov = 60.0f;               // degrees
    float roll = 0;                  // degrees, about the view axis (dutch), when not already in `cam`
    std::uint32_t cut = 0;           // changes where the view jumps (a frame never blends across it)
    // the screen effects (drawn over the frame)
    float flash = 0;                 // the flash's alpha 0..1
    V3 flash_rgb;                    // its additive colour at alpha 1 (0..1 screen units)
    float wash = 0;                  // the revenge wash's share 0..1 (30% brown at 1, the bloom threshold pulled)
    bool freeze = false;             // the simulation pause: hold the drawn frame (world and camera) this step
};

// One view's Revenge takedown camera
class Director {
public:
    Director();
    ~Director();
    Director(Director&&) noexcept;
    Director& operator=(Director&&) noexcept;
    void new_race();                 // a new race (the generators are seeded once per race)
    Output step(const Input& in);
    const char* mode_name() const;   // for the log: "<kind>: <stage> [<camera>]"

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

// ---------------------------------------------------------------------------------------------------------------------
// Pieces open for the tests
struct Random {                      // the random generator
    std::uint32_t a = 0, b = 0;
    void seed(std::uint32_t u) { b = u; a = ~u; }
    std::uint32_t next();
    float unit() { return float(next()) * 2.32831e-10f; }             // 0..1
};
struct DropPlace { float side, ahead, angle, distance; };
DropPlace drop_place(const Tune::DropShot& d, float speed);            // the drop shot's placement for one table row
float ease(float t);                                                    // the blends' ease in and out: smoothstep twice
float apply_wave(float t, const Tune::Wave& w);                         // one camera wave's value at t
float flash_alpha(float t, float len);                                  // a flash's alpha (polaroid / revenge)
V3 flash_screen_rgb(const V3& rgb);                                     // a flash's colour, 0..1 screen units

}  // namespace b3replay::revenge
