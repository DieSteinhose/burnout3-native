// contact_diag.h -- carcontact (checks only): do player 1's car and another race car touch, as the game's physics has it,
// and how does it look on each copy of an online race? With B3NATIVE_CONTACT_DIAG=1 it reads and logs; the test
// placements below (B3NATIVE_TEST_RAM / _SLIDE / _STEER) move player 1's car, so they are for checks alone. Every one of
// these variables is a check's switch: native_play drops it (with a log line) unless it runs with --strict, so a player's
// run never installs any of this.
//
// The chain [C]: CB3PhysicsManager's broad phase pairs the bodies and asks AllowCollision 0x1B4810 (refused: both
// non-impulse, +0x20E; either with +0x1353 bit 4 -- a network car's SetUpCollisionBools 0x268620 sets it while its
// physics is off, +0x1A90 of its car); CollideAndRespondPair 0x1B7220 (the pair: +0x24 / +0x28 its bodies, each a
// CB3ActiveBody: +0x0 type, < 3 a race car, +0xC its physics) runs RaceCarRaceCarResponse 0x1B6380 for two race cars
// not crashing, which sets the pair's +0x2C (mbCollision) and +0x20 (mrImpulse); CB3Score::OnSlam 0x155580 (a0 the
// slammer's physics, a1 the slammed's) follows a hard enough one.
//
// Logged, per contact window (player 1's car and one other race car with their boxes within kNear of each other):
//   - the gap between the two bodies: their oriented boxes (each physics' +0x204 matrix, +0x1E0 / +0x1D0 the box's
//     corners in body space) by the separating axes (15): > 0 apart by that much at least, < 0 overlapping by about it;
//   - the centres' distance; the pair tested (CollideAndRespondPair called for it) and how often, its contact
//     (+0x2C) and the largest impulse; OnSlam calls of the pair; the other car's physics on (+0x1A90, a network car's);
//   - each car's speed (+0xB0 w) at the window's closest.
// One line a window: "[contact] VBlank a-b, car N: closest gap G m (centres C m), tested T times, contact K times
// (impulse up to I), slams S; its physics on/off; speeds x / y m/s".
//
// The events between player 1's car and another race car, one line each ("[contact] event: ..."), stamped with the VBlank
// and the race frame (muFrameCount 0x004E2A14 less the network race base 0x01E654A0: the same frame on both copies of an
// online race): CB3Score::ConfirmSlam 0x156BD0 and OnSlam 0x155580 (a0 the slammer's physics, a1 the slammed's),
// CB3CrashActionDirector::StartRaceCarCrashing 0x1AF450 (a1 the crashing car's physics), CB3Score::OnTakeDown 0x1553F0
// (a0 the aggressor's score, +0xC8 its car; a1 the victim's car), each with both cars' takedown counts (the score's +0x68,
// race car +0x1128).
//
// B3NATIVE_TEST_RAM=<who>:<first>:<every>:<count>:<rear|side>:<dv>[:<metres>] (checks only; changes the race): on the copy <who>
// (host, joiner, or any: an offline race too), <first> VBlanks after both cars are under way (player 1's car above 10 m/s,
// the other car's physics found) and then every <every> VBlanks, <count> times: player 1's car is put behind the other
// car (rear: 9 m back on its heading, or <metres>) or beside it (side: 5 m, or <metres>, on the side this car is on), only
// while this car is within 30 m of it (and behind it, for rear), the other car's heading and velocity plus
// <dv> m/s towards it, as the network code puts a car on a record (CB3NetworkCarPhysics::Update's inl1: the matrix, its
// inverse at +0x70, the wheels, ClearAccumulatedValues; func_001BEEE0's velocity). The hit and all that follows are the
// game's own. Moments (test_events, for B3NATIVE_SHOTS_ON): "slam" at each OnSlam of the pair; "takedown", "takedown+" and
// "takedown++" when the game counts a takedown between them (three names: three shots of one takedown).
#ifndef B3NATIVE_CONTACT_DIAG_H
#define B3NATIVE_CONTACT_DIAG_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"
#include "test_events.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace b3native {

class ContactDiag {
public:
    static constexpr b3host::gaddr kCollidePair = 0x001B7220u, kOnSlam = 0x00155580u, kConfirmSlam = 0x00156BD0u;
    static constexpr b3host::gaddr kStartCrashing = 0x001AF450u, kOnTakeDown = 0x001553F0u;
    static constexpr b3host::gaddr kFrameCount = 0x004E2A14u, kRaceBase = 0x01E654A0u;
    static constexpr b3host::gaddr kDrivingControls = 0x001BD020u;
    static constexpr b3host::gaddr kLightweight = 0x001C44E0u;
    static constexpr b3host::gaddr kRecordEvents = 0x0023B000u;   // a network car's record's events played (online_race.h record_events)   // CB3RaceCarPhysics::LightweightUpdate: a network car's catch-up from its record   // the player car physics' driving controls (party_modes.h)
    static constexpr b3host::gaddr kPlayerCar = 0x0064D3B0u, kCarCount = 0x0064D37Cu, kCarList = 0x0064D388u;
    static constexpr b3host::gaddr kPlayerBodies = 0x0057BAF0u;   // CB3PhysicsManager +0x1CB80, 0x4590 each
    static constexpr b3host::gaddr kAIBodies = 0x00584610u, kNetBodies = 0x0058B190u;   // more_rivals.h (0x1580 / 0x1560 each)
    static constexpr double kNear = 1.0;   // a window: the boxes within 1 m

    static bool requested() {
        const char* e = std::getenv("B3NATIVE_CONTACT_DIAG");
        return e && *e && *e != '0';
    }
    // `role`: 1 this copy hosts an online race, 2 it joined one, 0 offline
    bool install(HookTable& hooks, std::function<std::uint64_t()> vblank, std::function<int()> role, std::function<std::uint64_t()> poll = nullptr) {
        vblank_ = std::move(vblank);
        poll_ = std::move(poll);
        role_ = std::move(role);
        std::vector<Hook> specs;
        if (hooks.has_row(kCollidePair)) specs.push_back({kCollidePair, HookLayer::kPort, &collide_pair, &collide_pair_});
        if (hooks.has_row(kOnSlam)) specs.push_back({kOnSlam, HookLayer::kPort, &on_slam, &on_slam_});
        if (hooks.has_row(kConfirmSlam)) specs.push_back({kConfirmSlam, HookLayer::kPort, &confirm_slam, &confirm_slam_});
        if (hooks.has_row(kStartCrashing)) specs.push_back({kStartCrashing, HookLayer::kPort, &start_crashing, &start_crashing_});
        if (hooks.has_row(kOnTakeDown)) specs.push_back({kOnTakeDown, HookLayer::kPort, &on_takedown, &on_takedown_});
        if (hooks.has_row(kDrivingControls)) specs.push_back({kDrivingControls, HookLayer::kPort, &driving_controls, &driving_controls_});
        if (hooks.has_row(kLightweight)) specs.push_back({kLightweight, HookLayer::kPort, &lightweight, &lightweight_});
        if (hooks.has_row(kRecordEvents)) specs.push_back({kRecordEvents, HookLayer::kPort, &record_events, &record_events_});
        std::string error;
        if (specs.size() != 8 || !hooks.install("port:contact_diag", specs, &error)) {
            std::fprintf(stderr, "contact_diag: %s\n", specs.size() != 8 ? "a function is not in this build" : error.c_str());
            return false;
        }
        if (const char* e = std::getenv("B3NATIVE_TEST_STEER"); e && *e && std::sscanf(e, "%d:%d", &steer_from_, &steer_len_) == 2)
            std::fprintf(stderr, "[contact] TEST STEER: from race frame %d for %d frames, player 1 steers into the other car when within 10 m\n", steer_from_, steer_len_);
        if (const char* e = std::getenv("B3NATIVE_CONTACT_WATCH"); e && (std::string(e) == "auto" || std::string(e) == "all")) {
            watch_auto_ = true;
            watch_all_ = std::string(e) == "all";
            lw_log_ = watch_all_;
            std::fprintf(stderr, "[contact] WATCH: every frame the other car is within 8 m\n");
        } else if (const char* e = std::getenv("B3NATIVE_CONTACT_WATCH"); e && *e && std::sscanf(e, "%d:%d:%d", &watch_from_, &watch_len_, &watch_step_) == 3 && watch_step_ > 0)
            std::fprintf(stderr, "[contact] WATCH: race frames %d-%d, the other car logged each frame; a moment \"watch\" fired %d times at the start (B3NATIVE_SHOTS_ON)\n",
                         watch_from_, watch_from_ + watch_len_, watch_len_ / watch_step_ + 1);
        if (const char* e = std::getenv("B3NATIVE_TEST_SLIDE"); e && *e) {
            double beside = 0;
            if (std::sscanf(e, "%d:%d:%d:%lf:%d:%lf:%lf", &ram_first_, &ram_every_, &ram_count_, &beside, &slide_settle_, &slide_mps_, &slide_mps2_) >= 6 && slide_mps_ > 0) {
                ram_who_ = "any";
                ram_side_ = true;
                ram_dv_ = 0;
                ram_dist_ = beside;
                std::fprintf(stderr, "[contact] TEST SLIDE: %d VBlanks under way then every %d, %d times: put %.1f m beside at the same velocity, "
                             "%d frames, then slid towards it at %.1f m/s\n", ram_first_, ram_every_, ram_count_, beside, slide_settle_, slide_mps_);
            } else {
                std::fprintf(stderr, "[contact] B3NATIVE_TEST_SLIDE: can't read '%s'\n", e);
                slide_mps_ = 0;
            }
        }
        if (const char* e = std::getenv("B3NATIVE_TEST_RAM"); e && *e && slide_mps_ <= 0) {
            char who[16] = {}, kind[16] = {};
            if (std::sscanf(e, "%15[^:]:%d:%d:%d:%15[^:]:%lf:%lf", who, &ram_first_, &ram_every_, &ram_count_, kind, &ram_dv_, &ram_dist_) >= 6) {
                ram_who_ = who;
                ram_side_ = std::string(kind) == "side";
                std::fprintf(stderr, "[contact] TEST RAM: on the %s copy, %d VBlanks under way then every %d, %d times: %s, +%.1f m/s\n", who,
                             ram_first_, ram_every_, ram_count_, ram_side_ ? "beside" : "behind", ram_dv_);
            } else {
                std::fprintf(stderr, "[contact] B3NATIVE_TEST_RAM: can't read '%s'\n", e);
            }
        }
        instance() = this;
        std::fprintf(stderr, "[contact] diagnostic on: player 1's car against every other race car (gap of the bodies' boxes)\n");
        return true;
    }
    // game thread, each VBlank of a race
    void tick() {
        const std::uint64_t now = vblank_ ? vblank_() : 0;
        const b3host::gaddr me = phys_of(kPlayerCar);
        const int n = std::clamp(b3host::load<std::int32_t>(kCarCount), 0, 8);
        std::vector<b3host::gaddr> seen;
        for (int i = 0; i < n; ++i) {
            const b3host::gaddr car = b3host::load<std::uint32_t>(kCarList + 4u * std::uint32_t(i)) & 0x01FFFFFFu;
            if (!car || car == kPlayerCar) continue;
            seen.push_back(car);
            const b3host::gaddr other = phys_of(car);
            Window& w = windows_[car];
            double centres = 0;
            const double g = (me && other) ? gap(me, other, &centres) : 1e9;
            if (g < kNear) {
                if (!w.open) { w = Window{}; w.open = true; w.from = now; w.car_index = i; }
                w.to = now;
                if (g < w.closest) {
                    w.closest = g;
                    w.centres = centres;
                    w.phys = b3host::load<std::uint8_t>(car + 0x1A90u);
                    w.v_me = speed(me);
                    w.v_other = speed(other);
                }
            } else if (w.open) {
                flush(car, w);
            }
        }
        for (auto& [car, w] : windows_)
            if (w.open && std::find(seen.begin(), seen.end(), car) == seen.end()) flush(car, w);
        test_ram(me, seen, now);
        {   // the profile in play's takedown totals (CB3Profile *0x0051BF9C: +0x154 the 7 series', +0x170 the 36 tracks'), on a change
            const b3host::gaddr prof = b3host::load<std::uint32_t>(0x0051BF9Cu) & 0x01FFFFFFu;
            long long series = 0, tracks = 0;
            if (prof) {
                for (int i = 0; i < 7; ++i) series += b3host::load<std::int32_t>(prof + 0x154u + 4u * std::uint32_t(i));
                for (int i = 0; i < 36; ++i) tracks += b3host::load<std::int32_t>(prof + 0x170u + 4u * std::uint32_t(i));
            }
            if (prof && (series != prof_series_ || tracks != prof_tracks_)) {
                std::fprintf(stderr, "[contact] profile totals: series takedowns %lld -> %lld, track takedowns %lld -> %lld (VBlank %llu, poll %llu)\n",
                             prof_series_, series, prof_tracks_, tracks, static_cast<unsigned long long>(now), static_cast<unsigned long long>(poll_ ? poll_() : 0));
                prof_series_ = series;
                prof_tracks_ = tracks;
            }
        }
        if (watch_len_ > 0 && !watch_fired_ && me && !seen.empty() && speed(me) > 5.0) {
            const int f = int(race_frame());
            if (f >= watch_from_ && f < watch_from_ + watch_len_) {
                watch_fired_ = true;
                for (int k = 0; k <= watch_len_ / watch_step_; ++k) test_events::fire("watch");
                std::fprintf(stderr, "[contact] WATCH: started at race frame %d, poll %llu\n", f, static_cast<unsigned long long>(poll_ ? poll_() : 0));
            }
        }
    }
    // the watch window under way (native_play logs the other car's drawn pose then: watch_log)
    bool watching(b3host::gaddr car) const {
        if (watch_auto_) {   // (auto: every frame the other car is within 8 m)
            double d2 = 0;
            for (int j = 0; j < 3; ++j) {
                const double d = double(b3host::load<float>(car + 0x30u + 4u * std::uint32_t(j))) - double(b3host::load<float>(kPlayerCar + 0x30u + 4u * std::uint32_t(j)));
                d2 += d * d;
            }
            return watch_all_ || d2 < 64.0;
        }
        if (!watch_fired_) return false;
        const int f = int(race_frame());
        return f >= watch_from_ && f < watch_from_ + watch_len_ + 10;
    }
    // one line a frame: the other car as the game has it, its last record, and as drawn (native_play's RemoteSmooth: the
    // renderer's own smoothing, include/b3live/remote_smooth.h)
    void watch_log(b3host::gaddr car, const double (*drawn_rows)[3], bool drawn_ok) {
        const double* drawn = drawn_rows[3];
        const b3host::gaddr me = phys_of(kPlayerCar), other = phys_of(car);
        double g[3], rec[3], mine[3];
        for (int j = 0; j < 3; ++j) {
            g[j] = b3host::load<float>(car + 0x30u + 4u * std::uint32_t(j));
            rec[j] = b3host::load<float>(car + 0x19E0u + 4u * std::uint32_t(j));   // (the record's matrix +0x19B0, its position row)
            mine[j] = b3host::load<float>(kPlayerCar + 0x30u + 4u * std::uint32_t(j));
        }
        auto dist = [](const double* a, const double* b) { return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); };
        double right = 0, ahead = 0;   // (where it is from player 1's car, in its frame: right / ahead, m)
        for (int j = 0; j < 3; ++j) {
            right += (g[j] - mine[j]) * b3host::load<float>(kPlayerCar + 0x0u + 4u * std::uint32_t(j));
            ahead += (g[j] - mine[j]) * b3host::load<float>(kPlayerCar + 0x20u + 4u * std::uint32_t(j));
        }
        // the blend under way (CB3NetworkCarPhysics::Update inl3 / inl6: +0x1A20 the step's position delta, +0x1A80 the steps
        // left): its target = the car's position + delta x steps left; its distance from the raw record and how far ahead
        // of the car it is
        const int steps = b3host::load<std::int32_t>(car + 0x1A80u);
        double tgt[3];
        for (int j = 0; j < 3; ++j) tgt[j] = g[j] + double(b3host::load<float>(car + 0x1A20u + 4u * std::uint32_t(j))) * std::max(steps, 0);
        double centres = 0, dc = 0;
        const double gp = (me && other) ? gap(me, other, &centres) : 1e9;
        const double dg = (me && other && drawn_ok) ? gap_of(box(me), box(other, drawn_rows), &dc) : 1e9;   // (the drawn cars: ours as the game has it)
        std::fprintf(stderr, "[contact] watch: race frame %u, poll %llu: drawn gap %.2f m; player 1 at (%.2f, %.2f, %.2f); the other car at (%.2f, %.2f, %.2f), %.2f m right / %.2f m ahead of player 1, gap %.2f m; "
                     "its record at %.2f m from it, %u frames old, blend steps left %d, the blend's target at (%.2f, %.2f, %.2f), %.2f m from it and %.2f m from the record; drawn %s%.2f m from the game's; physics %u, hidden %u, crash %u, ghost %u\n",
                     race_frame(), static_cast<unsigned long long>(poll_ ? poll_() : 0), dg, mine[0], mine[1], mine[2], g[0], g[1], g[2], right, ahead, gp, dist(rec, g),
                     unsigned(b3host::load<std::uint16_t>(car + 0x1A86u)), steps, tgt[0], tgt[1], tgt[2], dist(tgt, g), dist(tgt, rec), drawn_ok ? "" : "(none) ",
                     drawn_ok ? dist(drawn, g) : 0.0, unsigned(b3host::load<std::uint8_t>(car + 0x1A90u)), other ? unsigned(b3host::load<std::uint8_t>(other + 0x1554u)) : 255u,
                     unsigned(b3host::load<std::uint8_t>(car + 0x1A14u)),
                     [car] { const b3host::gaddr n = b3host::load<std::uint32_t>(car + 0x1A88u) & 0x01FFFFFFu; return n ? unsigned(b3host::load<std::uint8_t>(n + 0x4EFCu)) : 255u; }());
    }
private:
    // B3NATIVE_CONTACT_WATCH / B3NATIVE_TEST_STEER
    long long prof_series_ = -1, prof_tracks_ = -1;
    int watch_from_ = 0, watch_len_ = 0, watch_step_ = 0;
    bool watch_auto_ = false, watch_all_ = false;   // (all: every frame of an online race, near or not)
    bool watch_fired_ = false;
    int steer_from_ = 0, steer_len_ = 0, steer_sign_ = 1, steer_frames_ = 0;
    double steer_last_ = 1e9;
    bool steer_flipped_ = false;
    void (*driving_controls_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*lightweight_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    int in_lightweight_ = 0, in_record_ = 0;
    void (*record_events_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static void record_events(const b3host::CallArgs& a, b3host::CallResult& r) {
        ContactDiag* p = instance();
        ++p->in_record_;
        p->record_events_(a, r);
        --p->in_record_;
    }
    static void lightweight(const b3host::CallArgs& a, b3host::CallResult& r) {
        ContactDiag* p = instance();
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        const b3host::gaddr m = self ? b3host::load<std::uint32_t>(self + 0x204u) & 0x01FFFFFFu : 0;
        double before[3] = {}, after[3] = {};
        for (int j = 0; j < 3 && m; ++j) before[j] = b3host::load<float>(m + 0x30u + 4u * std::uint32_t(j));
        ++p->in_lightweight_;
        p->lightweight_(a, r);
        --p->in_lightweight_;
        for (int j = 0; j < 3 && m; ++j) after[j] = b3host::load<float>(m + 0x30u + 4u * std::uint32_t(j));
        if (p->lw_log_ && m && p->lw_said_ < 4000) {   // (B3NATIVE_CONTACT_WATCH=all: each catch-up -- the frames asked for, how far it moved the car)
            ++p->lw_said_;
            float dt = 0;
            std::memcpy(&dt, &a.fpr[0], sizeof dt);
            std::fprintf(stderr, "[contact] catch-up: race frame %u: LightweightUpdate(dt %.4f, %d frames) moved the network car %.2f m (its speed %.1f m/s)\n",
                         race_frame(), double(dt), int(a.gpr[1].w[0]),
                         std::sqrt((after[0] - before[0]) * (after[0] - before[0]) + (after[1] - before[1]) * (after[1] - before[1]) + (after[2] - before[2]) * (after[2] - before[2])),
                         speed(self));
        }
    }
    bool lw_log_ = false;
    int lw_said_ = 0;
    // after the game's driving controls of player 1's car: full steering towards the other car (+0x1408), nothing else
    static void driving_controls(const b3host::CallArgs& a, b3host::CallResult& r) {
        ContactDiag* p = instance();
        p->driving_controls_(a, r);
        if (p->steer_len_ <= 0 && !p->slide_state_) return;
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        if (car_of(self) != kPlayerCar) return;
        if (p->slide_state_) p->slide_step(self);
        const int f = int(race_frame());
        if (p->steer_len_ <= 0 || f < p->steer_from_ || f >= p->steer_from_ + p->steer_len_ || b3host::load<std::uint8_t>(self + 0x210u)) return;
        const int n = std::clamp(b3host::load<std::int32_t>(kCarCount), 0, 8);
        b3host::gaddr other = 0;
        for (int i = 0; i < n && !other; ++i) {
            const b3host::gaddr c = b3host::load<std::uint32_t>(kCarList + 4u * std::uint32_t(i)) & 0x01FFFFFFu;
            if (c && c != kPlayerCar) other = c;
        }
        if (!other) return;
        double right = 0, d2 = 0;
        for (int j = 0; j < 3; ++j) {
            const double d = double(b3host::load<float>(other + 0x30u + 4u * std::uint32_t(j))) - double(b3host::load<float>(kPlayerCar + 0x30u + 4u * std::uint32_t(j)));
            right += d * b3host::load<float>(kPlayerCar + 4u * std::uint32_t(j));
            d2 += d * d;
        }
        if (d2 > 100.0) return;
        // (the sign of "towards": its side times ours, flipped once if the gap across grows over 8 frames of steering)
        if (++p->steer_frames_ % 8 == 0) {
            if (std::fabs(right) > p->steer_last_ + 0.05 && !p->steer_flipped_) {
                p->steer_sign_ = -p->steer_sign_;
                p->steer_flipped_ = true;
                std::fprintf(stderr, "[contact] TEST STEER: the gap grew; steering the other way\n");
            }
            p->steer_last_ = std::fabs(right);
        }
        b3host::store<float>(self + 0x1408u, float(right >= 0 ? p->steer_sign_ : -p->steer_sign_));
    }
    // B3NATIVE_TEST_RAM
    std::function<int()> role_;
    std::function<std::uint64_t()> poll_;   // (the renderer's poll: a shot's number)
    std::string ram_who_;
    int ram_first_ = 0, ram_every_ = 0, ram_count_ = 0, ram_done_ = 0;
    bool ram_side_ = false;
    bool ram_until_takedown_ = [] { const char* e = std::getenv("B3NATIVE_TEST_RAM_STOP"); return e && *e == '1'; }();
    bool takedown_counted_ = false;
    double ram_dv_ = 0, ram_dist_ = 0;   // (0: 9 m behind, 5 m beside)
    std::uint64_t under_way_ = 0;
    void test_ram(b3host::gaddr me, const std::vector<b3host::gaddr>& cars, std::uint64_t now) {
        if (ram_who_.empty() || ram_done_ >= ram_count_ || !me || cars.empty()) return;
        if (ram_until_takedown_ && takedown_counted_) return;   // (B3NATIVE_TEST_RAM_STOP=1: none after the first counted takedown)
        const int role = role_ ? role_() : 0;
        if (!(ram_who_ == "any" || (ram_who_ == "host" && role == 1) || (ram_who_ == "joiner" && role == 2))) return;
        const b3host::gaddr victim = phys_of(cars.front());
        if (!victim || speed(me) < 10.0 || b3host::load<std::uint8_t>(me + 0x210u) || b3host::load<std::uint8_t>(victim + 0x210u)) return;   // (neither crashing)
        ++under_way_;
        const std::uint64_t due = std::uint64_t(ram_first_) + std::uint64_t(ram_every_) * std::uint64_t(ram_done_);
        if (under_way_ < due) return;
        ++ram_done_;
        const b3host::gaddr vm = b3host::load<std::uint32_t>(victim + 0x204u) & 0x01FFFFFFu, mm = b3host::load<std::uint32_t>(me + 0x204u) & 0x01FFFFFFu;
        if (!vm || !mm) return;
        double r[4][3], v[3];
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 3; ++j) r[i][j] = b3host::load<float>(vm + 0x10u * std::uint32_t(i) + 4u * std::uint32_t(j));
        for (int j = 0; j < 3; ++j) v[j] = b3host::load<float>(victim + 0xB0u + 4u * std::uint32_t(j));
        // (from the side this car is on already, within 30 m: a small jump, which the other copy blends the same way --
        // a jump across the other car would be blended through it, from the wrong side)
        double rel[3], mine[3];
        for (int j = 0; j < 3; ++j) { mine[j] = b3host::load<float>(mm + 0x30u + 4u * std::uint32_t(j)); rel[j] = mine[j] - r[3][j]; }
        const double across = rel[0] * r[0][0] + rel[1] * r[0][1] + rel[2] * r[0][2], along = rel[0] * r[2][0] + rel[1] * r[2][1] + rel[2] * r[2][2];
        if (rel[0] * rel[0] + rel[1] * rel[1] + rel[2] * rel[2] > 30.0 * 30.0 || (!ram_side_ && along > 0)) {
            --ram_done_;   // (not now: wait until it is near, and behind for a rear ram)
            --under_way_;
            return;
        }
        const double sgn = ram_side_ ? (across >= 0 ? 1.0 : -1.0) : -1.0;
        double pos[3], vel[3];
        const double* axis = ram_side_ ? r[0] : r[2];   // (across: its side axis; behind: its heading)
        for (int j = 0; j < 3; ++j) {
            pos[j] = r[3][j] + axis[j] * sgn * (ram_dist_ > 0 ? ram_dist_ : ram_side_ ? 5.0 : 9.0);
            vel[j] = v[j] - axis[j] * sgn * ram_dv_;
        }
        pos[1] += 0.1;
        const double sp = put(me, mm, r, pos, vel);
        if (slide_mps_ > 0) {   // (B3NATIVE_TEST_SLIDE: settle, then the slide, frame by frame: driving_controls)
            slide_state_ = 1;
            slide_frames_ = 0;
            slide_now_ = (slide_mps2_ > 0 && ram_done_ % 2 == 0) ? slide_mps2_ : slide_mps_;
            slide_across_ = ram_dist_;
            slide_sgn_ = sgn;
        }
        std::fprintf(stderr, "[contact] TEST RAM %d (VBlank %llu, poll %llu, race frame %u): player 1's car put %s the other car, %.1f m/s (it %.1f m/s)%s\n", ram_done_,
                     static_cast<unsigned long long>(now), static_cast<unsigned long long>(poll_ ? poll_() : 0), race_frame(), ram_side_ ? "beside" : "behind", sp, speed(victim),
                     slide_mps_ > 0 ? "; a slide towards it follows" : "");
    }
    // player 1's car put at `pos` with the rotation `r` and the velocity `vel`, as CB3NetworkCarPhysics::Update's inl1 and
    // func_001BEEE0 put a network car on its record; its speed
    static double put(b3host::gaddr me, b3host::gaddr mm, const double (*r)[3], const double* pos, const double* vel) {
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) b3host::store<float>(mm + 0x10u * std::uint32_t(i) + 4u * std::uint32_t(j), float(r[i][j]));
        for (int j = 0; j < 3; ++j) b3host::store<float>(mm + 0x30u + 4u * std::uint32_t(j), float(pos[j]));
        for (int i = 0; i < 3; ++i) {   // the inverse at +0x70: the rotation's transpose, -pos by it
            for (int j = 0; j < 3; ++j) b3host::store<float>(me + 0x70u + 0x10u * std::uint32_t(i) + 4u * std::uint32_t(j), float(r[j][i]));
        }
        for (int j = 0; j < 3; ++j) {
            double d = 0;
            for (int k = 0; k < 3; ++k) d -= pos[k] * r[j][k];
            b3host::store<float>(me + 0xA0u + 4u * std::uint32_t(j), float(d));
        }
        const int wheels = std::min<int>(b3host::load<std::uint8_t>(me + 0x1169u), 4);
        for (int i = 0; i < wheels; ++i) {
            const b3host::gaddr w = me + 0x870u + 0xC0u * std::uint32_t(i);
            b3host::store<std::uint32_t>(w + 0x10u, b3host::load<std::uint32_t>(w + 0x14u));
        }
        for (b3host::gaddr o = 0xF0u; o < 0x140u; o += 4) b3host::store<std::uint32_t>(me + o, 0u);   // ClearAccumulatedValues
        const double sp = std::sqrt(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
        for (int j = 0; j < 3; ++j) {
            b3host::store<float>(me + 0xB0u + 4u * std::uint32_t(j), float(vel[j]));
            b3host::store<float>(me + 0xC0u + 4u * std::uint32_t(j), float(sp > 1e-6 ? vel[j] / sp : r[2][j]));
            b3host::store<float>(me + 0xD0u + 4u * std::uint32_t(j), 0.0f);   // no spin
            b3host::store<float>(me + 0xE0u + 4u * std::uint32_t(j), 0.0f);
        }
        b3host::store<float>(me + 0xBCu, float(sp));
        for (int i = 0; i < wheels; ++i) {
            const b3host::gaddr w = me + 0x870u + 0xC0u * std::uint32_t(i);
            const float rad = b3host::load<float>(w);
            if (rad > 1e-3f) b3host::store<float>(w + 0xCu, float(sp) / rad);
        }
        return sp;
    }
    // B3NATIVE_TEST_SLIDE: after the placement beside (at the same velocity), <settle> frames, then each frame player 1's car
    // put level with the other car and <mps> / 60 m nearer it, at its velocity plus <mps> towards it -- the records then
    // move as a real side ram's -- until the game finds the contact (or 180 frames)
    double slide_mps_ = 0, slide_mps2_ = 0, slide_across_ = 0, slide_sgn_ = 1, slide_now_ = 0;   // (mps2: every second slide's, if given)
    int slide_settle_ = 60, slide_state_ = 0, slide_frames_ = 0;
    void slide_step(b3host::gaddr me) {
        if (slide_state_ == 1) {
            if (++slide_frames_ >= slide_settle_) { slide_state_ = 2; slide_frames_ = 0; }
            return;
        }
        if (slide_state_ != 2) return;
        b3host::gaddr victim = 0;
        const int n = std::clamp(b3host::load<std::int32_t>(kCarCount), 0, 8);
        for (int i = 0; i < n && !victim; ++i) {
            const b3host::gaddr c = b3host::load<std::uint32_t>(kCarList + 4u * std::uint32_t(i)) & 0x01FFFFFFu;
            if (c && c != kPlayerCar) victim = phys_of(c);
        }
        const b3host::gaddr vm = victim ? b3host::load<std::uint32_t>(victim + 0x204u) & 0x01FFFFFFu : 0, mm = b3host::load<std::uint32_t>(me + 0x204u) & 0x01FFFFFFu;
        if (!vm || !mm || ++slide_frames_ > 180 || b3host::load<std::uint8_t>(me + 0x210u)) {
            std::fprintf(stderr, "[contact] SLIDE: ended without a contact after %d frames\n", slide_frames_);
            slide_state_ = 0;
            return;
        }
        double r[4][3], v[3], pos[3], vel[3];
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 3; ++j) r[i][j] = b3host::load<float>(vm + 0x10u * std::uint32_t(i) + 4u * std::uint32_t(j));
        for (int j = 0; j < 3; ++j) v[j] = b3host::load<float>(victim + 0xB0u + 4u * std::uint32_t(j));
        slide_across_ -= slide_now_ / 60.0;
        if (slide_across_ < 0.5) {   // (past where the bodies must meet: no contact -- the other car not simulated here; stop)
            std::fprintf(stderr, "[contact] SLIDE: ended without a contact %d frames in, %.2f m across: the game found none\n", slide_frames_, slide_across_);
            slide_state_ = 0;
            return;
        }
        const double y = b3host::load<float>(mm + 0x34u);
        for (int j = 0; j < 3; ++j) {
            pos[j] = r[3][j] + r[0][j] * slide_sgn_ * slide_across_;
            vel[j] = v[j] - r[0][j] * slide_sgn_ * slide_now_;
        }
        pos[1] = y;   // (its own height: the road's)
        put(me, mm, r, pos, vel);
    }
    static unsigned race_frame() {
        return unsigned(static_cast<std::uint16_t>(b3host::load<std::uint16_t>(kFrameCount) - static_cast<std::uint16_t>(b3host::load<std::uint32_t>(kRaceBase))));
    }
    static const char* who(b3host::gaddr car) {
        if (car == kPlayerCar) return "player 1 (this copy's)";
        const int n = std::clamp(b3host::load<std::int32_t>(kCarCount), 0, 8);
        for (int i = 0; i < n; ++i)
            if ((b3host::load<std::uint32_t>(kCarList + 4u * std::uint32_t(i)) & 0x01FFFFFFu) == car) return "the other car";
        return "a car not in the race list";
    }
    static int takedowns(b3host::gaddr car) { return car ? b3host::load<std::int32_t>(car + 0x1128u) : -1; }
    void event(const char* what, b3host::gaddr a, b3host::gaddr b, double value) {
        const std::uint64_t now = vblank_ ? vblank_() : 0;
        const b3host::gaddr other = a == kPlayerCar ? b : a;
        const bool crash = std::strncmp(what, "crashed", 7) == 0;
        std::fprintf(stderr, "[contact] event: VBlank %llu, poll %llu, race frame %u: %s%s%s%s%s%s; takedowns: player 1 %d, the other car %d\n",
                     static_cast<unsigned long long>(now), static_cast<unsigned long long>(poll_ ? poll_() : 0), race_frame(), crash ? who(a) : what, crash ? " " : ": ", crash ? what : who(a),
                     b ? (crash ? " " : " on ") : "", b ? who(b) : "",
                     value != 0 ? (" (" + std::to_string(value) + ")").c_str() : "", takedowns(kPlayerCar), takedowns(other));
    }
    void (*confirm_slam_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*start_crashing_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*on_takedown_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    static b3host::gaddr car_of(b3host::gaddr phys) { return phys ? b3host::load<std::uint32_t>(phys + 0x13F4u) & 0x01FFFFFFu : 0; }
    static bool pair_with_me(b3host::gaddr a, b3host::gaddr b) { return a && b && a != b && (a == kPlayerCar || b == kPlayerCar); }
    static void confirm_slam(const b3host::CallArgs& a, b3host::CallResult& r) {
        ContactDiag* p = instance();
        p->confirm_slam_(a, r);
        const b3host::gaddr ca = car_of(a.gpr[0].w[0] & 0x01FFFFFFu), cb = car_of(a.gpr[1].w[0] & 0x01FFFFFFu);
        float imp = 0;
        std::memcpy(&imp, &a.fpr[0], sizeof imp);
        if (pair_with_me(ca, cb)) p->event("ConfirmSlam", ca, cb, imp);
    }
    static void start_crashing(const b3host::CallArgs& a, b3host::CallResult& r) {
        ContactDiag* p = instance();
        const b3host::gaddr car = car_of(a.gpr[1].w[0] & 0x01FFFFFFu);
        const b3host::gaddr pair = a.gpr[3].w[0] & 0x01FFFFFFu;
        b3host::gaddr by = 0;
        if (pair) {   // (the colliding pair's other body: who hit it)
            const b3host::gaddr ba = b3host::load<std::uint32_t>(pair + 0x24u) & 0x01FFFFFFu, bb = b3host::load<std::uint32_t>(pair + 0x28u) & 0x01FFFFFFu;
            const b3host::gaddr pa = ba ? b3host::load<std::uint32_t>(ba + 0xCu) & 0x01FFFFFFu : 0, pb = bb ? b3host::load<std::uint32_t>(bb + 0xCu) & 0x01FFFFFFu : 0;
            const b3host::gaddr ca = car_of(pa), cb = car_of(pb);
            by = ca == car ? cb : ca;
            if (std::string(who(by)) == "a car not in the race list") by = 0;   // (traffic: not a race car)
        }
        p->start_crashing_(a, r);
        if (car) p->event(by ? "crashed, hit by" : "crashed (no race car in its pair)", car, by, 0);   // (every race car's: the victim's own crash too)
    }
    static void on_takedown(const b3host::CallArgs& a, b3host::CallResult& r) {
        ContactDiag* p = instance();
        const b3host::gaddr score = a.gpr[0].w[0] & 0x01FFFFFFu, victim = a.gpr[1].w[0] & 0x01FFFFFFu;
        const b3host::gaddr aggressor = score ? b3host::load<std::uint32_t>(score + 0xC8u) & 0x01FFFFFFu : 0;
        const int before = takedowns(aggressor);
        p->on_takedown_(a, r);
        if (pair_with_me(aggressor, victim)) {
            p->event("TAKEDOWN", aggressor, victim, 0);
            if (takedowns(aggressor) > before) {   // (the counted one, not the game's second call: moments for B3NATIVE_SHOTS_ON)
                p->takedown_counted_ = true;
                test_events::fire("takedown");
                test_events::fire("takedown+");
                test_events::fire("takedown++");
            }
        }
    }
    struct Window {
        bool open = false;
        std::uint64_t from = 0, to = 0;
        int car_index = 0;
        double closest = 1e9, centres = 0, v_me = 0, v_other = 0;
        unsigned tested = 0, contacts = 0, slams = 0, phys = 0;
        double impulse = 0;
    };
    static ContactDiag*& instance() { static ContactDiag* p = nullptr; return p; }
    std::function<std::uint64_t()> vblank_;
    void (*collide_pair_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    void (*on_slam_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    std::map<b3host::gaddr, Window> windows_;
    std::map<b3host::gaddr, b3host::gaddr> phys_;   // race car -> its physics
    std::uint64_t windows_said_ = 0, windows_contact_ = 0, tested_all_ = 0, contacts_all_ = 0;

    // the physics whose +0x13F4 is `car`: the player bodies, the AI bodies, the network bodies
    b3host::gaddr phys_of(b3host::gaddr car) {
        if (auto it = phys_.find(car); it != phys_.end() && (b3host::load<std::uint32_t>(it->second + 0x13F4u) & 0x01FFFFFFu) == car) return it->second;
        const struct { b3host::gaddr base; std::uint32_t stride; int n; } arrays[] = {{kPlayerBodies, 0x4590u, 4}, {kAIBodies, 0x1580u, 6}, {kNetBodies, 0x1560u, 6}};
        for (const auto& a : arrays)
            for (int k = 0; k < a.n; ++k) {
                const b3host::gaddr p = a.base + a.stride * std::uint32_t(k);
                if ((b3host::load<std::uint32_t>(p + 0x13F4u) & 0x01FFFFFFu) == car) return phys_[car] = p;
            }
        return 0;
    }
    // 0 a player body, 1 an AI body, 2 a network body
    static int kind(b3host::gaddr phys) {
        if (phys >= kNetBodies && phys < kNetBodies + 6u * 0x1560u) return 2;
        if (phys >= kAIBodies && phys < kAIBodies + 6u * 0x1580u) return 1;
        return 0;
    }
    static double speed(b3host::gaddr phys) { return std::fabs(double(b3host::load<float>(phys + 0xBCu))); }
    struct Box { double c[3], ax[3][3], h[3]; };
    // (rows: a pose to use in place of the physics' own matrix -- the drawn pose)
    static Box box(b3host::gaddr phys, const double (*rows)[3] = nullptr) {
        Box b{};
        const b3host::gaddr m = rows ? 0 : b3host::load<std::uint32_t>(phys + 0x204u) & 0x01FFFFFFu;
        double sup[3], inf[3], r[4][3];
        for (int i = 0; i < 3; ++i) {
            sup[i] = b3host::load<float>(phys + 0x1D0u + 4u * std::uint32_t(i));
            inf[i] = b3host::load<float>(phys + 0x1E0u + 4u * std::uint32_t(i));
        }
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 3; ++j) r[i][j] = rows ? rows[i][j] : m ? b3host::load<float>(m + 0x10u * std::uint32_t(i) + 4u * std::uint32_t(j)) : 0.0;
        double lc[3];
        for (int i = 0; i < 3; ++i) { lc[i] = 0.5 * (sup[i] + inf[i]); b.h[i] = 0.5 * std::fabs(sup[i] - inf[i]); }
        for (int j = 0; j < 3; ++j) b.c[j] = r[3][j] + lc[0] * r[0][j] + lc[1] * r[1][j] + lc[2] * r[2][j];
        for (int i = 0; i < 3; ++i) {
            const double l = std::sqrt(r[i][0] * r[i][0] + r[i][1] * r[i][1] + r[i][2] * r[i][2]);
            for (int j = 0; j < 3; ++j) b.ax[i][j] = l > 1e-9 ? r[i][j] / l : 0.0;
        }
        return b;
    }
    // the separating-axis gap of the two boxes (the largest separation over the 15 axes)
    static double gap(b3host::gaddr pa, b3host::gaddr pb, double* centres) { return gap_of(box(pa), box(pb), centres); }
    static double gap_of(const Box& a, const Box& b, double* centres) {
        double t[3];
        for (int j = 0; j < 3; ++j) t[j] = b.c[j] - a.c[j];
        *centres = std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
        auto dot = [](const double* x, const double* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
        double best = -1e9;
        auto axis = [&](const double* l) {
            const double ll = std::sqrt(dot(l, l));
            if (ll < 1e-6) return;
            double u[3] = {l[0] / ll, l[1] / ll, l[2] / ll};
            double ra = 0, rb = 0;
            for (int i = 0; i < 3; ++i) { ra += a.h[i] * std::fabs(dot(a.ax[i], u)); rb += b.h[i] * std::fabs(dot(b.ax[i], u)); }
            best = std::max(best, std::fabs(dot(t, u)) - ra - rb);
        };
        for (int i = 0; i < 3; ++i) { axis(a.ax[i]); axis(b.ax[i]); }
        for (int i = 0; i < 3; ++i)
            for (int k = 0; k < 3; ++k) {
                const double* x = a.ax[i];
                const double* y = b.ax[k];
                const double c[3] = {x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
                axis(c);
            }
        return best;
    }
    void flush(b3host::gaddr car, Window& w) {
        w.open = false;
        ++windows_said_;
        if (w.contacts) ++windows_contact_;
        std::fprintf(stderr, "[contact] VBlank %llu-%llu, car %d: closest gap %.2f m (centres %.2f m), tested %u times, contact %u times "
                     "(impulse up to %.1f), slams %u; its physics %s; speeds %.1f / %.1f m/s\n",
                     static_cast<unsigned long long>(w.from), static_cast<unsigned long long>(w.to), w.car_index, w.closest, w.centres,
                     w.tested, w.contacts, w.impulse, w.slams, kind(phys_of(car)) == 2 ? (w.phys ? "on" : "OFF") : kind(phys_of(car)) == 1 ? "AI" : "a player's (local)",
                     w.v_me, w.v_other);
        std::fprintf(stderr, "[contact] so far: %llu windows, %llu with a contact; the pair tested %llu times, %llu contacts\n",
                     static_cast<unsigned long long>(windows_said_), static_cast<unsigned long long>(windows_contact_),
                     static_cast<unsigned long long>(tested_all_), static_cast<unsigned long long>(contacts_all_));
    }
    // the other car of a pair with player 1's car (0: not such a pair)
    static b3host::gaddr other_of(b3host::gaddr pa, b3host::gaddr pb) {
        const b3host::gaddr ca = pa ? b3host::load<std::uint32_t>(pa + 0x13F4u) & 0x01FFFFFFu : 0;
        const b3host::gaddr cb = pb ? b3host::load<std::uint32_t>(pb + 0x13F4u) & 0x01FFFFFFu : 0;
        if (ca == kPlayerCar && cb && cb != kPlayerCar) return cb;
        if (cb == kPlayerCar && ca && ca != kPlayerCar) return ca;
        return 0;
    }
    static void collide_pair(const b3host::CallArgs& a, b3host::CallResult& r) {
        ContactDiag* p = instance();
        p->collide_pair_(a, r);
        const b3host::gaddr pair = a.gpr[1].w[0] & 0x01FFFFFFu;
        const b3host::gaddr ba = b3host::load<std::uint32_t>(pair + 0x24u) & 0x01FFFFFFu, bb = b3host::load<std::uint32_t>(pair + 0x28u) & 0x01FFFFFFu;
        if (!ba || !bb) return;
        if (b3host::load<std::uint8_t>(ba) >= 3 || b3host::load<std::uint8_t>(bb) >= 3) return;   // (race cars only)
        const b3host::gaddr pa = b3host::load<std::uint32_t>(ba + 0xCu) & 0x01FFFFFFu, pb = b3host::load<std::uint32_t>(bb + 0xCu) & 0x01FFFFFFu;
        const b3host::gaddr car = other_of(pa, pb);
        if (!car) return;
        ++p->tested_all_;
        Window& w = p->windows_[car];
        if (!w.open) {   // (a test found before this VBlank's tick: the window starts here)
            double centres = 0;
            const b3host::gaddr me = pa && (b3host::load<std::uint32_t>(pa + 0x13F4u) & 0x01FFFFFFu) == kPlayerCar ? pa : pb;
            const double g = gap(me, me == pa ? pb : pa, &centres);
            if (g >= kNear) return;   // (tested while the boxes are apart: the broad phase's own margin)
            const std::uint64_t now = p->vblank_ ? p->vblank_() : 0;
            w = Window{};
            w.open = true;
            w.from = w.to = now;
            w.closest = g;
            w.centres = centres;
            w.car_index = -1;
        }
        ++w.tested;
        if (b3host::load<std::uint8_t>(pair + 0x2Cu)) {
            if (p->slide_state_ == 2) {
                std::fprintf(stderr, "[contact] SLIDE: the game found the contact %d frames into the slide at %.0f m/s, %.2f m across (race frame %u, poll %llu)\n",
                             p->slide_frames_, p->slide_now_, p->slide_across_, race_frame(), static_cast<unsigned long long>(p->poll_ ? p->poll_() : 0));
                p->slide_state_ = 0;
            }
            if (!w.contacts)
                std::fprintf(stderr, "[contact] first contact: race frame %u, poll %llu (this copy's own collision)\n", race_frame(),
                             static_cast<unsigned long long>(p->poll_ ? p->poll_() : 0));
            ++w.contacts;
            ++p->contacts_all_;
            w.impulse = std::max(w.impulse, double(std::fabs(b3host::load<float>(pair + 0x20u))));
        }
    }
    static void on_slam(const b3host::CallArgs& a, b3host::CallResult& r) {
        ContactDiag* p = instance();
        p->on_slam_(a, r);
        const b3host::gaddr car = other_of(a.gpr[0].w[0] & 0x01FFFFFFu, a.gpr[1].w[0] & 0x01FFFFFFu);
        if (!car) return;
        Window& w = p->windows_[car];
        if (w.open) ++w.slams;
        float imp = 0;
        std::memcpy(&imp, &a.fpr[0], sizeof imp);
        p->event(p->in_record_ ? "OnSlam (played from the other copy's record: func_0023B000)"
                 : p->in_lightweight_ ? "OnSlam (inside a network car's catch-up from its record, LightweightUpdate)" : "OnSlam (this copy's own collision)",
                 car_of(a.gpr[0].w[0] & 0x01FFFFFFu), car_of(a.gpr[1].w[0] & 0x01FFFFFFu), imp);
        {   // (the bodies' gap at this very moment)
            double centres = 0;
            const double g = gap(a.gpr[0].w[0] & 0x01FFFFFFu, a.gpr[1].w[0] & 0x01FFFFFFu, &centres);
            std::fprintf(stderr, "[contact]   at the slam: the bodies' gap %.2f m, centres %.2f m apart\n", g, centres);
        }
        test_events::fire("slam");
    }
};

}  // namespace b3native

#endif
