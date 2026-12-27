// slow_notice.h -- tidy160 (the review): a two-player session's notice that the other player's game is running slowly.
// A copy on a PC that manages only a few frames a second never makes the other wait long enough at once to count toward
// the session's stall budget (net_lockstep.h: only what a wait lasts past 250 ms counts), so the other player just gets
// slow motion. This says why, on the copy that waits, and only as a notice: the session goes on.
//
// The rule, over the last kWindowMs of the session's frames (each VBlank of this copy: how long since the one before and
// how long it waited for the other's input):
//   - the session ran below kSlowFps (about two thirds of the normal 59.94: a game running visibly in slow motion, well
//     past a passing hitch or the ordinary few percent two PCs differ by), and
//   - this copy spent at least kWaitShare of that time waiting for the other player (so the slow one is the other copy:
//     a copy that is slow itself waits for nobody and never shows it), and
//   - no loading screen in it (a load is uneven on any PC: a slow disc on one side is not a slow game).
// Slow means many frames that each wait, never one long wait: a frame counts at most kFrameCapMs, both its time and its
// wait (slowfix: one wait of 3 s in the window made it "slow" for a hitch). A longer wait is a stall -- the stall budget
// and the wait's panel are for those -- and the window is kWindowMs of these counted times, so a stall followed by normal
// play is normal play.
// It goes off once the window no longer holds all three.
//
// The session's state is all here (slowfix: it was in statics, left over into a second session of the same run): the
// stall total already counted, the window, the notice and its fade. start() at each session's start; shown() says whether
// the notice is still on screen (the caller takes it down when the session ends, whatever the way out). Pure: no clock
// of its own (the caller's ms), so it is tested with a made-up clock.
#ifndef B3NATIVE_SLOW_NOTICE_H
#define B3NATIVE_SLOW_NOTICE_H

#include <algorithm>
#include <deque>

namespace b3native {

class SlowNotice {
public:
    static constexpr double kWindowMs = 5000.0;   // how long the session must stay slow (about 5 s of counted time)
    static constexpr double kSlowFps = 40.0;      // below this many frames a second (normal: 59.94)
    static constexpr double kWaitShare = 0.5;     // and at least half the time spent waiting for the other player
    static constexpr double kFrameCapMs = 250.0;  // the most one frame counts (net_lockstep.h's stall threshold)
    static constexpr int kFadeStep = 32;          // the notice's opacity change a frame (0..255)

    // A new session: nothing counted, no notice
    void start() { *this = SlowNotice{}; }

    // The wait of this frame from the session's running stall total (b3net::Stats::stall_ms); never below 0
    double waited_from_total(double stall_total_ms) {
        const double d = std::max(0.0, stall_total_ms - stall_before_);
        stall_before_ = std::max(stall_before_, stall_total_ms);
        return d;
    }

    // A frame of this copy: it ended at `now_ms`, after waiting `waited_ms` for the other's input; `loading`: the game's
    // loading screen is up. Returns whether the notice is on now.
    bool frame(double now_ms, double waited_ms, bool loading) {
        const double gap = have_last_ ? std::clamp(now_ms - last_at_, 0.0, kFrameCapMs) : 0.0;
        have_last_ = true;
        last_at_ = now_ms;
        if (loading) {   // (a load: the window starts again after it)
            frames_.clear();
            span_ = waited_ = 0;
            on_ = false;
            return on_;
        }
        const F f{gap, std::clamp(waited_ms, 0.0, kFrameCapMs)};
        frames_.push_back(f);
        span_ += f.gap;
        waited_ += f.waited;
        while (frames_.size() > 1 && span_ - frames_.front().gap >= kWindowMs) {
            span_ -= frames_.front().gap;
            waited_ -= frames_.front().waited;
            frames_.pop_front();
        }
        if (span_ < kWindowMs * 0.98) { on_ = false; return on_; }   // (not 5 s of frames yet)
        const double fps = double(frames_.size()) * 1000.0 / span_;
        on_ = fps < kSlowFps && waited_ >= kWaitShare * span_;
        return on_;
    }
    bool on() const { return on_; }

    // The notice's opacity after this frame (faded in while on, out after): 0 not shown
    int fade() {
        shown_ = on_ ? std::min(255, shown_ + kFadeStep) : std::max(0, shown_ - kFadeStep);
        return shown_;
    }
    bool shown() const { return shown_ > 0; }

private:
    struct F { double gap, waited; };
    std::deque<F> frames_;
    double span_ = 0, waited_ = 0;   // the window's counted time and wait
    double last_at_ = 0;
    bool have_last_ = false;
    double stall_before_ = 0;        // the session's stall total already counted
    bool on_ = false;
    int shown_ = 0;
};

}  // namespace b3native

#endif
