// online_race.h -- the online race's own port hooks, on whenever online play is (the ONLINE section, or a check run's
// --online-host), apart from the ONLINE pages' UI (online_ui.h, which the two-copy checks run without):
//
// 1. onlinelag (live tests 2026-12-13): the game's frame-rate manager capped. Its frames ran 3-4 ticks a render from
//    ~35 s into a race, the chase camera moved only at each render while the car moved every tick: the car jumped
//    against the camera [C CGtFramerateManager::UpdatePostRenderWait 0x376570(self, min, max) -> the ticks of the next
//    frame: `min`, more when its clock (the port's virtual PS2 time: the PS2's cost of the work, not the host's) says the
//    frames ran late, plus the net catch-up's one (+0x30, func_0023E3E0: the remote 5+ frames ahead)]. The port's
//    pacer keeps the ticks in real time (one a VBlank) and the renderer draws every tick, so online the manager's own
//    late frames are not the host's: capped at min + the net catch-up's tick (its own count of the frame's ticks, +0x28,
//    kept to it). Offline: as the game. B3NATIVE_ONLINE_FR_CAP=0 (checks, --strict): off.
// 2. rcar (netcode plan step 2): a remote car's received update [C func_0023E3E0(self, frame, data): self +0x6DC the
//    network car its update moves]: the cars seen (native_play measures their jump from smooth motion a tick) and, per
//    update (remotecar, 2026-12-14): func_0023E3E0 only unpacks the record (the car is moved later, by
//    CB3NetworkCarPhysics::Update 0x268970: a blend from the car's matrix to the record's +0x19B0 over 10 steps, the
//    record first caught up by its age; func_0023B000 only plays the record's events: crash, score, contact) -- so after
//    the call the correction is the distance from the car's position (+0x30) to the record's (+0x19B0's translation,
//    +0x19E0), cm; the record's age in frames (+0x1A86, the sender's frame stamp against ours: Update catches the record up
//    by up to 8 of them, the rest shows as the car behind); and the gap since the car's previous update (VBlanks).
// 3. remotecar (netcode plan step 4, §3a): the send gap. Each network player object sends its car's state to its peer
//    when the frame % gap == the peer's index (IsOurTurnToSend func_0023BD20; index 5 is the sender's own), the gap
//    (+0x6D6) set to 5 by func_0023F4B0 for each object at the race's start (func_00392040: one per network player,
//    D_01E32B08 of them) -- an update a peer every 5 frames, ~12 a second. Online the gap is clamp(players, 2, 5): 30
//    updates a second a peer in a two-player race, 20 with three, the game's 12 from five on (the gap must stay at least
//    the players' count, or a peer whose index is past it would never be sent to). The rules are the game's: only fresher
//    data. B3NATIVE_ONLINE_SEND_GAP=<2..5>: that gap (5: the game's; a check switch: --strict runs only, native_play drops it otherwise).
// 4. extrapcap (netcode plan §14 item 2, owner 2026-12-14: try it online only): a new record is caught up by
//    LightweightUpdate(dt, min(age - 1, 8)) [C CB3NetworkCarPhysics::Update 0x268970, LightweightUpdate 0x1C44E0: its only
//    caller], and only while the car does physics (WeWantToDoPhysics: within 125 m; past it the car stands at each record).
//    B3NATIVE_ONLINE_EXTRAP_CAP=<8..30> raises the 8 online (--strict only while it is measured); offline nothing calls it
//    (no network cars). Measured with it: each copy's remote car against its sender's own position at the same frame (the
//    records stamped either side, interpolated: OnlineRace::truth), the frames caught up past 8, the records past the cap.
#ifndef B3NATIVE_ONLINE_RACE_H
#define B3NATIVE_ONLINE_RACE_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "game_msg_guard.h"   // (contact_ok)
#include "hook_table.h"
#include "online_link.h"   // (clocksync: joining)
#include "platform.h"      // (clocksync: online_send_race_base / online_race_base)
#include "race_clock.h"   // (clocksync)

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace b3native {

class OnlineRace {
public:
    static constexpr b3host::gaddr kFramerateWait = 0x00376570u, kNetCarUpdate = 0x0023E3E0u;
    static constexpr b3host::gaddr kSetSendGap = 0x0023F4B0u, kNetPlayers = 0x01E32B08u;   // remotecar (step 4)
    static constexpr b3host::gaddr kLightweight = 0x001C44E0u;   // extrapcap: CB3RaceCarPhysics::LightweightUpdate(float, int)
    static constexpr b3host::gaddr kRecordEvents = 0x0023B000u;  // extrapcap: a record's events (func_0023B000(self, record))
    static constexpr b3host::gaddr kOnSlam = 0x00155580u;        // extrapcap: CB3Score::OnSlam(slammer physics, slammed, impulse, shunt)
    static constexpr b3host::gaddr kStartCrashing = 0x001AF450u; // extrapcap: CB3CrashActionDirector::StartRaceCarCrashing(this, physics, i, pair, info)
    static constexpr b3host::gaddr kRaceNetSetup = 0x00392040u;  // clocksync: the race's network setup (sets the race base 0x01E654A0)
    static constexpr b3host::gaddr kRaceBase = 0x01E654A0u, kFrameCount = 0x004E2A14u;
    // `online`: online play now; `vblank`: the VBlank count (the log)
    bool install(HookTable& hooks, std::function<bool()> online, std::function<std::uint64_t()> vblank) {
        online_ = std::move(online);
        vblank_ = std::move(vblank);
        std::vector<Hook> specs;
        if (hooks.has_row(kFramerateWait)) specs.push_back({kFramerateWait, HookLayer::kPort, &framerate_wait, &framerate_wait_});
        if (hooks.has_row(kNetCarUpdate)) specs.push_back({kNetCarUpdate, HookLayer::kPort, &net_car_update, &net_car_update_});
        if (hooks.has_row(kSetSendGap)) specs.push_back({kSetSendGap, HookLayer::kPort, &set_send_gap, &set_send_gap_});
        if (hooks.has_row(kLightweight)) specs.push_back({kLightweight, HookLayer::kPort, &lightweight, &lightweight_});
        if (hooks.has_row(kRecordEvents)) specs.push_back({kRecordEvents, HookLayer::kPort, &record_events, &record_events_});
        if (hooks.has_row(kOnSlam)) specs.push_back({kOnSlam, HookLayer::kPort, &on_slam, &on_slam_});
        if (hooks.has_row(kStartCrashing)) specs.push_back({kStartCrashing, HookLayer::kPort, &start_crashing, &start_crashing_});
        if (hooks.has_row(kRaceNetSetup)) specs.push_back({kRaceNetSetup, HookLayer::kPort, &race_setup, &race_setup_});
        if (specs.empty()) return false;
        std::string error;
        if (!hooks.install("port:online_race", specs, &error)) {
            std::fprintf(stderr, "online_race: %s\n", error.c_str());
            return false;
        }
        instance() = this;
        return true;
    }
    const std::vector<b3host::gaddr>& remote_cars() const { return remote_cars_; }
    // an online race runs: a network car's update within the last `within` VBlanks (its pause included: the race goes on)
    bool updated_within(std::uint64_t now, std::uint64_t within) const { return last_update_ != 0 && now - last_update_ < within; }
    // stalldrop (2026-12-16; network timing only): a stall past the pacer's 250 ms, or a hold, drops real time --
    // the game's frames that never ran -- so this copy's race frame (muFrameCount less the race base) falls behind the
    // others' for the rest of the race, every record's age off by it. While a race runs, the race base is moved by exactly
    // the frames dropped, so the race frame is the real-time one again. Only the network code reads the base (the send,
    // its turn, the receive, the setup, the keepalive interval: func_0023B8C0 / 0023BD20 / 0023C100 / 00392040 / 0023F300):
    // the player's race clock, laps, countdowns and physics run on the game's own ticks and timers, untouched -- a stall
    // costs or gains no race time. Logged with the frames. B3NATIVE_ONLINE_STALL_SYNC=0: off (--strict)
    void frames_dropped(int frames, const char* why, std::uint64_t now) {
        static const bool off = [] { const char* e = std::getenv("B3NATIVE_ONLINE_STALL_SYNC"); return e && *e == '0'; }();
        if (frames <= 0 || !racing(now)) return;
        const std::uint16_t was = static_cast<std::uint16_t>(b3host::load<std::uint32_t>(kRaceBase));
        if (off) {
            std::fprintf(stderr, "[online-race] VBlank %llu: %s dropped %d frames: the race base kept (B3NATIVE_ONLINE_STALL_SYNC=0)\n",
                         static_cast<unsigned long long>(now), why, frames);
            return;
        }
        const std::uint16_t base = static_cast<std::uint16_t>(was - frames);
        b3host::store<std::uint32_t>(kRaceBase, base);
        std::fprintf(stderr, "[online-race] VBlank %llu: %s dropped %d frames: the race base %u -> %u (this copy's network race frame +%d, back on "
                     "real time; its race clock untouched)\n", static_cast<unsigned long long>(now), why, frames, unsigned(was), unsigned(base), frames);
    }
    // headroom (2026-12-15): a race runs from its setup (func_00392040) until 10 s (600 VBlanks) pass without a network
    // car's update, counted from the later of the setup and the last update -- so its countdown counts before the first
    // record, and a stall (a records gap of seconds) does not end it. native_play holds an online race's frame budget
    // headroom on this, not on an update in the last 0.5 s: a gap had switched it off, a heavy frame (a crash's half-rate)
    // then slipped a VBlank, the frame cap refused the catch-up tick, and that copy's race frames fell behind for good
    bool racing(std::uint64_t now) {
        if (!race_active_) return false;
        const std::uint64_t from = std::max(race_from_, last_update_);
        if (now >= from + 600) { race_active_ = false; return false; }
        return true;
    }
    // truth_cm (extrapcap): the remote car where this copy had it at a frame against where its sender had it at that
    // frame (the records stamped either side of it, interpolated); caught_up: the frames extrapolated past the game's 8
    // events (extrapcap): the records' contact events played on this copy -- [0] +0x17 (calls the network player object's vfunc_28(0); meaning not known),
    // [1] +0x18 (the sender took this copy's car down: its crash started here), [2] +0x19 (a score bonus against it)
    // truth_near_cm: the same while the remote car is within 125 m of the local one (the game simulates it there: where
    // the cap acts; WeWantToDoPhysics' distance), truth_cm beyond
    // orient_deg (remotediag, the reported "front wheelie"): per update, the angle between the network car's up vector (+0x10)
    // and its record's (+0x19C0) -- the game's own pose against what the sender had; orient_on: the same with its physics on
    // (truth_near split: on a straight, in a bend -- the sender turning more than 1.2 degrees a frame over its records --
    //  and in contact, the two cars within 3.5 m)
    struct UpdateStats { std::vector<float> correction_cm, age_frames, gap_vb, truth_cm, truth_near_cm, orient_deg, orient_on_deg, truth_straight_cm, truth_bend_cm, truth_contact_cm; std::uint64_t caught_up = 0, past_cap = 0, events[3] = {}; };
    UpdateStats take_update_stats() {
        UpdateStats s;
        s.correction_cm.swap(corr_cm_); s.age_frames.swap(age_frames_); s.gap_vb.swap(gap_vb_); s.truth_cm.swap(truth_cm_);
        s.truth_near_cm.swap(truth_near_cm_);
        s.truth_straight_cm.swap(truth_straight_cm_);
        s.truth_bend_cm.swap(truth_bend_cm_);
        s.truth_contact_cm.swap(truth_contact_cm_);
        s.orient_deg.swap(orient_deg_);
        s.orient_on_deg.swap(orient_on_deg_);
        s.caught_up = caught_up_; s.past_cap = past_cap_;
        caught_up_ = past_cap_ = 0;
        for (int i = 0; i < 3; ++i) { s.events[i] = events_[i]; events_[i] = 0; }
        return s;
    }
    // extrapcap: the most frames a new record of a network car is extrapolated by (the game's 8; online
    // B3NATIVE_ONLINE_EXTRAP_CAP, --strict only while it is measured)
    static int extrap_cap() {
        static const int cap = [] { const char* e = std::getenv("B3NATIVE_ONLINE_EXTRAP_CAP"); const int v = e && *e ? std::atoi(e) : 8; return std::clamp(v, 8, 30); }();
        return cap;
    }
    std::uint64_t capped() const { return capped_; }

private:
    static OnlineRace*& instance() { static OnlineRace* p = nullptr; return p; }
    std::function<bool()> online_;
    std::function<std::uint64_t()> vblank_;
    void (*framerate_wait_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*net_car_update_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*set_send_gap_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*lightweight_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*record_events_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*on_slam_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*start_crashing_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*race_setup_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    bool setup_done_ = false, clock_done_ = false;   // clocksync: this copy's race set up; its sends / its taking over (GO)
    std::uint64_t setup_vb_ = 0, applied_version_ = 0;
    int clock_sends_ = 0;
    std::uint8_t race_id_ = 0;
    std::uint16_t clock_was_ = 0;     // (the game's own base of this race, before any move)
    bool clock_was_set_ = false;
    static constexpr int kMaxShift = 12;   // clocksync: the most a joiner's race frame is moved (frames; the measured offsets: up to 4.5)
    bool in_record_ = false;                     // inside func_0023B000 (a record's events being played)
    unsigned contacts_refused_ = 0;              // (a record's contact with a car this copy does not have)
    std::uint8_t remote_phys_[8] = {};           // (each remote car's +0x1A90 as last seen: the physics on / off log)
    unsigned phys_said_ = 0;
    std::uint8_t remote_crash_[8] = {};          // each remote car's record crash flag (+0x1A14) as last seen
    std::uint16_t last_frame_ = 0;               // the race frame of the last update (func_0023E3E0's), at last_update_
    struct Contact { int dir = 0; std::uint16_t first = 0, last = 0; float impulse = 0; int slams = 0; };
    Contact contact_;                            // the one under way (slams of the pair within 10 frames are one)
    bool contact_open_ = false;
    std::uint64_t events_[3] = {};
    std::uint64_t caught_up_ = 0, past_cap_ = 0;   // extrapcap: the frames extrapolated past the game's 8; records older than the cap
    std::vector<float> truth_cm_, truth_near_cm_, orient_deg_, orient_on_deg_, truth_straight_cm_, truth_bend_cm_, truth_contact_cm_;
    std::uint64_t last_slam_vb_ = 0;   // remotediag: the last slam of our car and a remote car (pass-through checks)
    struct Sample { std::uint16_t frame; float pos[3]; bool close_by = false, contact = false; };   // (close_by, not "near": a Windows header macro; contact: the two cars within 3.5 m)
    struct Track { b3host::gaddr car = 0; std::vector<Sample> records, shown; };   // the sender's (stamped) and ours
    std::vector<Track> tracks_;
    int gap_logged_ = -1;
    bool race_active_ = false;          // headroom: racing()
    std::uint64_t race_from_ = 0;
    std::uint64_t capped_ = 0;
    double over_max_ = 0;
    std::vector<b3host::gaddr> remote_cars_;
    std::uint64_t last_update_ = 0;
    std::vector<float> corr_cm_, age_frames_, gap_vb_;
    std::vector<std::pair<b3host::gaddr, std::uint64_t>> last_seen_;   // each car's last update (VBlank)

    // clocksync (netcode plan step 9; platform.h online_send_race_base, src/native/race_clock.h): each copy's race frame is
    // muFrameCount less the base func_00392040 took from it when that copy's race was set up -- so the copies' frames differ
    // by when each was set up (a session's offset, -2..+4.5 frames measured: a record's age off by it on each side, the
    // extrapolation with it). The host tells its joiners its race frame 0, 10 and 20 frames after its setup ('C', never
    // resent); a joiner moves its base to the host's (the best candidate, race_clock.h) once its own setup has run, and only
    // before the race's GO (its car's race clock, CB3RaceCar +0x10CC, still 0): a base never moves mid-race; none by then:
    // the game's base for the race. B3NATIVE_ONLINE_CLOCKSYNC=0: off (the game's bases, as before)
    static bool clocksync_on() { static const bool on = [] { const char* e = std::getenv("B3NATIVE_ONLINE_CLOCKSYNC"); return !(e && *e == '0'); }(); return on; }
    static std::uint16_t frame_count() { const std::uint16_t c = b3host::load<std::uint16_t>(kFrameCount); return c == 0xFFFF ? 0 : c; }
    static void race_setup(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineRace* p = instance();
        p->race_setup_(a, r);
        if (!p->online_ || !p->online_()) return;
        p->race_from_ = p->vblank_ ? p->vblank_() : 0;   // headroom: this race runs from here (racing)
        p->race_active_ = true;
        // TEST ONLY (B3NATIVE_TEST_RACE_BASE_SKEW=<frames>, --strict): a joiner's race set up that many frames late (its
        // base moved on), as a slower load would -- the offset the clock sync is to take away
        static const int skew = [] { const char* e = std::getenv("B3NATIVE_TEST_RACE_BASE_SKEW"); return e && *e ? std::clamp(std::atoi(e), -30, 30) : 0; }();
        if (skew && b3native::online::joining()) {
            const std::uint16_t was = static_cast<std::uint16_t>(b3host::load<std::uint32_t>(kRaceBase));
            b3host::store<std::uint32_t>(kRaceBase, static_cast<std::uint16_t>(was + skew));
            std::fprintf(stderr, "[online-race] clocksync TEST: this joiner's race base %u -> %u (%+d frames late)\n", unsigned(was),
                         unsigned(static_cast<std::uint16_t>(was + skew)), skew);
        }
        if (!clocksync_on()) return;
        p->setup_vb_ = p->vblank_ ? p->vblank_() : 0;
        p->clock_sends_ = 0;
        p->applied_version_ = 0;
        p->clock_done_ = false;
        p->clock_was_set_ = false;
        p->setup_done_ = true;
        if (!b3native::online::joining()) ++p->race_id_;
    }
    void clock_tick() {
        if (!setup_done_ || clock_done_) return;
        const std::uint64_t now = vblank_ ? vblank_() : 0;
        if (!b3native::online::joining()) {   // the host: its race frame, 0, 10 and 20 frames after its setup
            if (clock_sends_ < 3 && now >= setup_vb_ + 10u * std::uint64_t(clock_sends_)) {
                const std::uint16_t t = static_cast<std::uint16_t>(frame_count() - static_cast<std::uint16_t>(b3host::load<std::uint32_t>(kRaceBase)));
                b3native::platform::online_send_race_base(race_id_, t);
                if (++clock_sends_ == 3) clock_done_ = true;
            }
            return;
        }
        const bool before_go = b3host::load<float>(0x0064D3B0u + 0x10CCu) <= 0.0f;   // (this copy's car's race clock: 0 until GO)
        std::uint8_t race = 0; std::uint16_t base = 0; std::uint64_t version = 0, rtt = 0, heard = 0; int delay = 0;
        const bool have = b3native::platform::online_race_base(&race, &base, &version, &delay, &rtt, &heard) &&
                          (heard + 600 >= setup_vb_ && heard <= setup_vb_ + 600);   // (this race's: heard within 10 s of this setup)
        if (!before_go) {
            clock_done_ = true;
            if (!applied_version_)
                std::fprintf(stderr, "[online-race] VBlank %llu: clocksync: no host race frame before GO: the game's base kept for this race\n",
                             static_cast<unsigned long long>(now));
            return;
        }
        if (!have || version == applied_version_) return;
        applied_version_ = version;
        const std::uint16_t was = static_cast<std::uint16_t>(b3host::load<std::uint32_t>(kRaceBase));
        if (!clock_was_set_) { clock_was_ = was; clock_was_set_ = true; }
        const int shift = b3native::online::RaceClockSync::diff(clock_was_, base);   // (from the game's own base)
        if (std::abs(shift) > kMaxShift) {   // (a sanity bound: the measured offsets are at most 4.5 frames)
            std::fprintf(stderr, "[online-race] VBlank %llu: clocksync: the host's base %+d frames from this copy's own: past %d, not taken\n",
                         static_cast<unsigned long long>(now), shift, kMaxShift);
            return;
        }
        b3host::store<std::uint32_t>(kRaceBase, base);
        std::fprintf(stderr, "[online-race] VBlank %llu: clocksync: the race base %u -> %u (this copy's race frame %+d from the game's own: the host's "
                     "race %u, %d frames one way at %llu ms a round trip)\n", static_cast<unsigned long long>(now), unsigned(was), unsigned(base), shift,
                     unsigned(race), delay, static_cast<unsigned long long>(rtt));
    }
    static void framerate_wait(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineRace* p = instance();
        p->clock_tick();
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        const int extra = std::max(0, b3host::load<std::int32_t>(self + 0x30));
        p->framerate_wait_(a, r);
        static const bool off = [] { const char* e = std::getenv("B3NATIVE_ONLINE_FR_CAP"); return e && *e == '0'; }();
        if (off || !p->online_ || !p->online_()) return;
        // live test 3 (2026-12-14): the backlog grew all race long (+~0.2 periods a VBlank): its clock (the modelled PS2
        // work, the guest never idling between frames) ran ~1.2 periods a frame, the network cars' extrapolation (real
        // physics for up to 8 frames each update) on top of the race's. Online its clock is real time instead: the port's
        // ticks are one a VBlank, so the time summed (+0x10) is set to the ticks summed (+0x2C) x the period (+0x20) -- no
        // backlog -- and this frame's ticks are `min` + the net catch-up's one. What the PS2 clock ran over is logged.
        const int min = static_cast<int>(a.gpr[1].w[0]), got = static_cast<int>(r.v0.w[0]);
        const int want = min + std::min(extra, 1);
        const std::int64_t period = b3host::load<std::int64_t>(self + 0x20);
        if (b3host::load<std::uint8_t>(self + 0x34) == 0 && period > 0) {
            const std::int64_t sum_t = b3host::load<std::int64_t>(self + 0x10);
            const std::int32_t ticks = b3host::load<std::int32_t>(self + 0x2C);
            const double over = double(sum_t - period * std::int64_t(ticks)) / double(period);
            p->over_max_ = std::max(p->over_max_, over);
            b3host::store<std::int64_t>(self + 0x10, period * std::int64_t(ticks));   // (real time: no backlog)
            b3host::store<std::int32_t>(self + 0x28, want);                             // (its own count of this frame's ticks)
        }
        if (got == want) return;
        r.v0.w[0] = static_cast<std::uint32_t>(want);
        if (++p->capped_ <= 3 || p->capped_ % 600 == 0)
            std::fprintf(stderr, "[online-race] VBlank %llu: the game's frame clock in real time: %d ticks for a frame, not %d (its PS2-cost clock ran "
                         "up to %.1f periods over; %llu frames so far)\n", static_cast<unsigned long long>(p->vblank_ ? p->vblank_() : 0), want, got,
                         p->over_max_, static_cast<unsigned long long>(p->capped_));
    }
    // the game's gap (5) set, then online ours: clamp(players, 2, 5), or B3NATIVE_ONLINE_SEND_GAP's
    static void set_send_gap(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineRace* p = instance();
        p->set_send_gap_(a, r);
        if (!p->online_ || !p->online_()) return;
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        const int players = b3host::load<std::int32_t>(kNetPlayers);
        static const int forced = [] { const char* e = std::getenv("B3NATIVE_ONLINE_SEND_GAP"); return e && *e ? std::atoi(e) : 0; }();
        int gap = forced >= 2 && forced <= 5 ? forced : std::clamp(players, 2, 5);
        if (gap < players && players <= 5) gap = players;   // (never below the players' count: every peer sent to)
        b3host::store<std::int16_t>(self + 0x6D6u, static_cast<std::int16_t>(gap));
        if (gap != p->gap_logged_) {
            p->gap_logged_ = gap;
            std::fprintf(stderr, "[online-race] VBlank %llu: the race's send gap %d frames (%d players; the game's 5): an update a peer every %d frames%s\n",
                         static_cast<unsigned long long>(p->vblank_ ? p->vblank_() : 0), gap, players, gap,
                         forced ? " (B3NATIVE_ONLINE_SEND_GAP)" : "");
        }
    }
    // extrapcap (§14 item 2): a network car's physics catches a new record up by LightweightUpdate(dt, min(age - 1, 8))
    // [C CB3NetworkCarPhysics::Update 0x268970 inl6; its only caller]: online, with the cap raised, a record older than
    // 9 frames is caught up by min(age - 1, cap) frames -- self +0x1550 the network car, its +0x1A86 the record's age
    static void lightweight(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineRace* p = instance();
        const int n = static_cast<int>(a.gpr[1].w[0]), cap = extrap_cap();
        if (n < 8 || !p->online_ || !p->online_()) { p->lightweight_(a, r); return; }
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        const b3host::gaddr net = b3host::load<std::uint32_t>(self + 0x1550u) & 0x01FFFFFFu;
        const int age = net ? int(b3host::load<std::uint16_t>(net + 0x1A86u)) : 0;
        if (age - 1 <= 8) { p->lightweight_(a, r); return; }
        if (age - 1 > cap) ++p->past_cap_;
        const int want = std::min(age - 1, cap);
        if (want == n) { p->lightweight_(a, r); return; }
        b3host::CallArgs b = a;
        b.gpr[1].w[0] = static_cast<std::uint32_t>(want);
        b.gpr[1].w[1] = 0;
        p->caught_up_ += std::uint64_t(want - n);
        p->lightweight_(b, r);
    }
    // extrapcap: a record's events as func_0023B000 plays them (only when its hold-off +0x4F14 has run out: "first")
    static void record_events(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineRace* p = instance();
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu, rec = a.gpr[1].w[0] & 0x01FFFFFFu;
        if (self && rec && b3host::load<std::int32_t>(self + 0x4F14u) <= 0)
            for (int i = 0; i < 3; ++i) if (b3host::load<std::uint8_t>(rec + 0x17u + std::uint32_t(i))) ++p->events_[i];
        // (a contact with a car this copy does not have: the record played as one with none -- game_msg_guard.h contact_ok)
        if (rec) {
            const int kind = b3host::load<std::int32_t>(rec + 0x2Cu), index = b3host::load<std::int32_t>(rec + 0x28u);
            const int count = b3host::load<std::int32_t>(0x0064D37Cu);
            const bool car = index >= 0 && index < b3native::online::kRaceCarSlots && b3host::load<std::uint32_t>(0x0064D388u + 4u * static_cast<std::uint32_t>(index)) != 0;
            if (!b3native::online::contact_ok(kind, index, count, car)) {
                b3host::store<std::int32_t>(rec + 0x2Cu, b3native::online::kNoContact);
                if (p->contacts_refused_++ < 10)
                    std::fprintf(stderr, "[online-race] a remote record's contact with car %d (this copy has %d): played without it\n", index, count);
            }
        }
        p->in_record_ = true;
        p->record_events_(a, r);
        p->in_record_ = false;
    }
    // extrapcap: the contacts between this copy's car and a remote car as this copy's physics has them (every OnSlam of the
    // pair: c0 slams c1; a physics' +0x13F4 its race car), each logged with its race frame -- the last update's frame plus
    // the VBlanks since (a frame a VBlank online) -- so the two copies' logs can be matched: a contact one copy has and
    // the other not is a disagreement. Slams of the pair within 10 frames of each other are one contact.
    static void on_slam(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineRace* p = instance();
        p->on_slam_(a, r);
        if (!p->online_ || !p->online_() || p->remote_cars_.empty()) return;
        const b3host::gaddr c0 = b3host::load<std::uint32_t>((a.gpr[0].w[0] & 0x01FFFFFFu) + 0x13F4u) & 0x01FFFFFFu;
        const b3host::gaddr c1 = b3host::load<std::uint32_t>((a.gpr[1].w[0] & 0x01FFFFFFu) + 0x13F4u) & 0x01FFFFFFu;
        const auto remote = [p](b3host::gaddr c) { return std::find(p->remote_cars_.begin(), p->remote_cars_.end(), c) != p->remote_cars_.end(); };
        constexpr b3host::gaddr kLocal = 0x0064D3B0u;
        const int dir = c0 == kLocal && remote(c1) ? 1 : remote(c0) && c1 == kLocal ? 2 : 0;   // 1 ours slams theirs, 2 theirs slams ours
        if (!dir) return;
        const std::uint64_t now = p->vblank_ ? p->vblank_() : 0;
        p->last_slam_vb_ = now;
        const std::uint16_t frame = static_cast<std::uint16_t>(p->last_frame_ + (now - p->last_update_));
        float impulse = 0;
        std::memcpy(&impulse, &a.fpr[0], sizeof impulse);
        if (p->contact_open_ && static_cast<std::int16_t>(static_cast<std::uint16_t>(frame - p->contact_.last)) <= 10) {
            p->contact_.last = frame;
            p->contact_.impulse = std::max(p->contact_.impulse, impulse);
            ++p->contact_.slams;
            if (p->contact_.dir != dir) p->contact_.dir = 3;   // (both ways)
            return;
        }
        p->flush_contact();
        p->contact_ = Contact{dir, frame, frame, impulse, 1};
        p->contact_open_ = true;
    }
    void flush_contact() {
        if (!contact_open_) return;
        contact_open_ = false;
        ++contacts_;
        std::fprintf(stderr, "[online-race] contact: frames %u-%u, %s, %d slams, impulse up to %.1f\n", unsigned(contact_.first), unsigned(contact_.last),
                     contact_.dir == 1 ? "ours slams theirs" : contact_.dir == 2 ? "theirs slams ours" : "both ways", contact_.slams, double(contact_.impulse));
    }
    std::uint64_t contacts_ = 0;
public:
    std::uint64_t last_slam_vblank() const { return last_slam_vb_; }
private:
    // extrapcap: this copy's own car starting to crash (its race frame; what started it: the other copy's takedown record,
    // a collision -- the colliding pair given -- or another cause)
    static void start_crashing(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineRace* p = instance();
        const b3host::gaddr phys = a.gpr[1].w[0] & 0x01FFFFFFu;
        const bool already = phys && b3host::load<std::uint8_t>(phys + 0x210u) != 0;   // (CB3RaceCarPhysics +0x210: crashing)
        p->start_crashing_(a, r);
        if (!p->online_ || !p->online_() || p->remote_cars_.empty()) return;
        const b3host::gaddr car = b3host::load<std::uint32_t>(phys + 0x13F4u) & 0x01FFFFFFu;
        if (car != 0x0064D3B0u) return;
        p->flush_contact();
        const std::uint64_t now = p->vblank_ ? p->vblank_() : 0;
        std::fprintf(stderr, "[online-race] own car crashing: frame %u, %s%s\n", unsigned(static_cast<std::uint16_t>(p->last_frame_ + (now - p->last_update_))),
                     p->in_record_ ? "the other copy's takedown record" : (a.gpr[3].w[0] & 0x01FFFFFFu) ? "a collision" : "another cause",
                     already ? " (already crashing: the same crash)" : "");
    }
    // extrapcap: the truth error -- each shown position (our frame) against the sender's records stamped either side of
    // that frame, interpolated; a shown position no record pair brackets yet waits (64 at most a car)
    void truth(b3host::gaddr car, std::uint16_t frame, int age) {
        Track* t = nullptr;
        for (Track& x : tracks_) if (x.car == car) t = &x;
        if (!t) { if (tracks_.size() >= 8) return; tracks_.push_back(Track{car, {}, {}}); t = &tracks_.back(); }
        Sample shown{frame, {}}, rec{static_cast<std::uint16_t>(frame - age), {}};
        double d2 = 0;
        for (int i = 0; i < 3; ++i) {
            shown.pos[i] = b3host::load<float>(car + 0x30u + 4u * std::uint32_t(i));
            rec.pos[i] = b3host::load<float>(car + 0x19E0u + 4u * std::uint32_t(i));
            const double d = shown.pos[i] - b3host::load<float>(0x0064D3B0u + 0x30u + 4u * std::uint32_t(i));   // (the local player's car)
            d2 += d * d;
        }
        shown.close_by = d2 < 125.0 * 125.0;
        shown.contact = d2 < 3.5 * 3.5;
        t->shown.push_back(shown);
        if (age > 0) t->records.push_back(rec);
        if (t->records.size() > 64) t->records.erase(t->records.begin());
        if (t->shown.size() > 64) t->shown.erase(t->shown.begin());
        const auto diff = [](std::uint16_t a, std::uint16_t b) { return int(static_cast<std::int16_t>(static_cast<std::uint16_t>(a - b))); };
        for (auto it = t->shown.begin(); it != t->shown.end();) {
            const Sample* lo = nullptr;
            const Sample* hi = nullptr;
            for (const Sample& s : t->records) {
                const int d = diff(s.frame, it->frame);
                if (d <= 0 && (!lo || d > diff(lo->frame, it->frame))) lo = &s;
                if (d >= 0 && (!hi || d < diff(hi->frame, it->frame))) hi = &s;
            }
            if (!lo || !hi) { ++it; continue; }
            const int span = diff(hi->frame, lo->frame);
            if (span > 15) { it = t->shown.erase(it); continue; }   // (a lost stretch: no truth to compare with)
            const float w = span > 0 ? float(diff(it->frame, lo->frame)) / float(span) : 0.0f;
            double e = 0;
            for (int i = 0; i < 3; ++i) { const double x = it->pos[i] - (lo->pos[i] + (hi->pos[i] - lo->pos[i]) * w); e += x * x; }
            std::vector<float>& into = it->close_by ? truth_near_cm_ : truth_cm_;
            const float cm = float(std::sqrt(e) * 100.0);
            if (into.size() < 8192) into.push_back(cm);
            if (it->close_by) {   // (the split: contact, else the sender's turn over the records before and after this frame)
                const Sample* before = nullptr;   // (the record before lo, its direction against lo -> hi)
                for (const Sample& s2 : t->records) {
                    const int d = diff(s2.frame, lo->frame);
                    if (d < 0 && (!before || d > diff(before->frame, lo->frame))) before = &s2;
                }
                bool bend = false;
                if (before && span > 0) {
                    const double ax = lo->pos[0] - before->pos[0], az = lo->pos[2] - before->pos[2], bx = hi->pos[0] - lo->pos[0], bz = hi->pos[2] - lo->pos[2];
                    const double la = std::sqrt(ax * ax + az * az), lb = std::sqrt(bx * bx + bz * bz);
                    const int frames = diff(hi->frame, before->frame);
                    if (la > 0.05 && lb > 0.05 && frames > 0) {
                        const double c = std::clamp((ax * bx + az * bz) / (la * lb), -1.0, 1.0);
                        bend = std::acos(c) * 57.29578 / (0.5 * frames) > 1.2;
                    }
                }
                std::vector<float>& part = it->contact ? truth_contact_cm_ : bend ? truth_bend_cm_ : truth_straight_cm_;
                if (part.size() < 8192) part.push_back(cm);
            }
            it = t->shown.erase(it);
        }
    }
    static void net_car_update(const b3host::CallArgs& a, b3host::CallResult& r) {
        OnlineRace* p = instance();
        const b3host::gaddr car = b3host::load<std::uint32_t>((a.gpr[0].w[0] & 0x01FFFFFFu) + 0x6DCu) & 0x01FFFFFFu;
        p->net_car_update_(a, r);
        const std::uint64_t now = p->vblank_ ? p->vblank_() : 0;
        p->last_update_ = now;
        if (!car) return;
        if (std::find(p->remote_cars_.begin(), p->remote_cars_.end(), car) == p->remote_cars_.end() && p->remote_cars_.size() < 8) p->remote_cars_.push_back(car);
        double d = 0;   // the correction the game blends in next: the car to the (extrapolated) record
        for (int i = 0; i < 3; ++i) {
            const double x = b3host::load<float>(car + 0x19E0u + 4u * std::uint32_t(i)) - b3host::load<float>(car + 0x30u + 4u * std::uint32_t(i));
            d += x * x;
        }
        if (p->corr_cm_.size() < 8192) {
            p->corr_cm_.push_back(float(std::sqrt(d) * 100.0));
            p->age_frames_.push_back(float(b3host::load<std::uint16_t>(car + 0x1A86u)));
        }
        p->truth(car, static_cast<std::uint16_t>(a.gpr[1].w[0]), int(b3host::load<std::uint16_t>(car + 0x1A86u)));   // extrapcap
        p->last_frame_ = static_cast<std::uint16_t>(a.gpr[1].w[0]);
        {   // remotediag: the game's orientation against the record's (the up vectors' angle)
            double dot = 0, la = 0, lb = 0;
            for (int i = 0; i < 3; ++i) {
                const double u = b3host::load<float>(car + 0x10u + 4u * std::uint32_t(i)), w = b3host::load<float>(car + 0x19C0u + 4u * std::uint32_t(i));
                dot += u * w; la += u * u; lb += w * w;
            }
            if (la > 1e-6 && lb > 1e-6) {
                const float deg = float(std::acos(std::clamp(dot / std::sqrt(la * lb), -1.0, 1.0)) * 57.29578);
                if (p->orient_deg_.size() < 8192) p->orient_deg_.push_back(deg);
                if (b3host::load<std::uint8_t>(car + 0x1A90u) && p->orient_on_deg_.size() < 8192) p->orient_on_deg_.push_back(deg);
            }
        }
        for (std::size_t i = 0; i < p->remote_cars_.size() && i < 8; ++i)   // the remote car's crash flag rising: logged
            if (p->remote_cars_[i] == car) {
                const std::uint8_t now_crash = b3host::load<std::uint8_t>(car + 0x1A14u) ? 1 : 0;
                if (now_crash && !p->remote_crash_[i])
                    std::fprintf(stderr, "[online-race] remote car crashing: its record stamped frame %u (here frame %u)\n",
                                 unsigned(static_cast<std::uint16_t>(p->last_frame_ - b3host::load<std::uint16_t>(car + 0x1A86u))), unsigned(p->last_frame_));
                p->remote_crash_[i] = now_crash;
                // the game's own physics for the remote car turned on or off (+0x1A90: CB3NetworkCarPhysics's
                // WeWantToDoPhysics), with what decides it -- the old notes' "off within 3 m": the 3 s no-records flag
                // (its network player +0x4EFC and the frames since its last record), HideUnderRoad (+0x1554), a record
                // seen (+0x1A85), and the distance to this player's car
                const std::uint8_t phys = b3host::load<std::uint8_t>(car + 0x1A90u) ? 1 : 0;
                if (phys != p->remote_phys_[i] && p->phys_said_ < 200) {
                    ++p->phys_said_;
                    double d2 = 0;
                    for (int k = 0; k < 3; ++k) {
                        const double d = b3host::load<float>(car + 0x30u + 4u * std::uint32_t(k)) - b3host::load<float>(0x0064D3B0u + 0x30u + 4u * std::uint32_t(k));
                        d2 += d * d;
                    }
                    const b3host::gaddr net = b3host::load<std::uint32_t>(car + 0x1A88u) & 0x01FFFFFFu;
                    const unsigned quiet = net ? b3host::load<std::uint8_t>(net + 0x4EFCu) : 255u;
                    const unsigned age = net ? unsigned(static_cast<std::uint16_t>(b3host::load<std::uint16_t>(0x004E2A14u) - b3host::load<std::uint16_t>(net + 0x4EF4u))) : 0u;
                    std::fprintf(stderr, "[online-race] remote car %zu: the game's physics %s at %.1f m (no-records flag %u, %u frames since a record; hidden %u; recorded %u)\n",
                                 i, phys ? "on" : "off", std::sqrt(d2), quiet, age, unsigned(b3host::load<std::uint8_t>(car + 0x1554u)),
                                 unsigned(b3host::load<std::uint8_t>(car + 0x1A85u)));
                }
                p->remote_phys_[i] = phys;
            }
        if (p->contact_open_ && static_cast<std::int16_t>(static_cast<std::uint16_t>(p->last_frame_ - p->contact_.last)) > 10) p->flush_contact();
        bool seen = false;
        for (auto& [c, at] : p->last_seen_)
            if (c == car) {
                if (p->gap_vb_.size() < 8192) p->gap_vb_.push_back(float(now - at));
                at = now;
                seen = true;
            }
        if (!seen && p->last_seen_.size() < 8) p->last_seen_.emplace_back(car, now);
    }
};

}  // namespace b3native

#endif
