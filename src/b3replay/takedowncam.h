// takedowncam.h -- TAKEDOWN CAMERA: Original / Revenge (takedowncam, 1.6.0). With Revenge, a takedown you make is filmed
// with Burnout Revenge's takedown cameras (revengecam.h: its shot sequences, timings, shots and screen effects, rebuilt
// in our own code from their behaviour) instead of the game's. Original (the default) draws the game's camera.
//
// Drawn only: the game's camera, its takedown (CB3TakedownCameraManager::Update 0x394C30 [C decomp]: slow motion 5 to
// 2.8 s; at 2.5 s its camera event 10 (the end of its takedown shot) and the race HUD, the game's camera back on its
// race camera by 3.0 s; the manager's end at 4.8 s), the score and the replays are untouched; the renderer turns the
// frame it draws (Tick::cam, view2's for player 2). Revenge's sequences that end before the game is back on its race
// camera hold their last camera pose until it is (a still camera, the world moving); those that run longer (a revenge
// takedown, 5.55 s) go on drawn only over the game's race camera, then hand back to it.
//
// The input: native_play reads each player's takedown camera manager every VBlank while the row is on ('HTK1': active,
// the timer, the victim's and the attacker's race car, the kind latched at the start, the two cars' AI lane segments, the
// race cars crashing; for 2 s after the game's end the two cars still) and the route's AI lanes once ('HTN1'). The cars'
// frames, velocities and boxes are the feed's; the world is the drawn track (View::world_rays). Each view has its own
// director (split screen: player 2's takedowns film view 2).
#pragma once

#include "capture.h"
#include "revengecam.h"

#include <atomic>
#include <cstdint>
#include <functional>

namespace b3replay {

class TakedownCam {
public:
    static TakedownCam& instance();
    // the setting is ignored (held back for a later update): Original, unless a check run (--strict) asks for Revenge with
    // B3_TAKEDOWN_CAMERA=1 (takedown_camera_dev)
    void set_level(int level);
    int level() const { return level_.load(); }
    // the world's nearest-hit test (the renderer's View; render thread, as on_tick)
    void set_world(revenge::NearestHit nearest) { nearest_ = std::move(nearest); }
    // render thread (LiveFeed::push, every tick in order): Tick::takedown_cam
    void on_tick(Tick& t);

private:
    TakedownCam() = default;
    struct View {
        revenge::Director director;
        bool was_active = false, running = false;
        std::uint32_t victim = 0, attacker = 0;   // the cars of the takedown being filmed
        int kind = 0;
        float prev_timer = -1.0f;
        std::uint32_t prev_vblank = 0;
        float vblank_dt = 1.0f / 59.94f;          // the real time of one VBlank (from the manager's timer while it runs)
        float prev_now = 0;
        bool have_now = false;
        bool freezing = false;
        std::uint32_t freeze_poll = 0;
        bool left_race_cam = false, back_on_race_cam = false;   // the game's camera off its race camera, then back
        bool cut_at_race_cam = false;                            // (kRunFullLength false: the drawn sequence ended there)
        std::string logged;
    };
    std::atomic<int> level_{0};
    View view_[2];
    revenge::NearestHit nearest_;
    const void* lanes_seen_ = nullptr;   // a new route's lanes: a new race for the directors
};

// a check run (B3NATIVE_STRICT_RUN=1, native_play --strict) with B3_TAKEDOWN_CAMERA=1: Revenge's cameras for development
bool takedown_camera_dev();

// The view drawn between tick a's and tick b's takedown camera (u 0..1; b only within the same cut): Camera::m from the
// rows (eased between the two, kept orthonormal), the view window from the FOV against the game's
void takedown_camera(Camera& c, const Tick::TakedownCamTick& a, const Tick::TakedownCamTick& b, float u);

}  // namespace b3replay
