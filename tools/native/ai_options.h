// ai_options.h -- aiopts (GitHub #26): EXTRAS > GAMEPLAY's AI options, the hooks (the rules and which cars:
// ai_option_rules.h; the word: game_option_rules.h bits 21..27, game_options.h's latch, replay entry and records apart).
//
// CATCH-UP Off: CB3AIDriver::CalcCatchupSpeed 0x143FA0 (from func_00144E70, the desired speed) runs as the game's (its
// tail-off bookkeeping: drv+0xA31, which CanStickySpeedMatch also reads, and the schedule bias drv+0xA04) and then gives
// back the speed it was handed, with no position push (drv+0x9DC 0): no +45 m/s, no 40-80 mph push toward you. And
// before CB3AIArbitrator::Update 0x19D6D0 (called only by CB3AIDriver::Update 0x145A10, right after it writes the speed
// cap drv+0xA08 from the player's speed or position) the cap is set to ai_option_rules.h catchup_off_cap: no "never faster
// than you - 10 mph" after the tail-off, off screen the rival's schedule's slowest speed whether ahead of you or behind. Kept: the schedule itself
// (the rival's pace by design) and func_00144E70's courtesy cap while its human crashes (inline in the game's code).
//
// RIVAL AGGRESSION: CB3AIAggressionBehaviour (car+0x1B60; +0x44 its car, +0x48 the target). Off: FindTarget 0x32FF80 is
// answered as its own aggression gate answers (no target: +0x48 0, false) without running it. Low / High: after
// CB3AIDriver::GenerateProfile 0x144970 the profile's aggression values are scaled (scaled_aggression), and FindTarget runs
// with the attribs' window and speed (0x01E755B0 / B4 / B8) scaled for its call only (put back after it).
//
// RIVAL FIGHTS: Off: during the behaviour's update func_00330370 the car's rubbing partner (car+0x1640, a race car index:
// the only thing the update's re-target to another rival reads [C its _inl1, states 1, 2 and 7]) reads -1 when that car is
// a rival, and is put back after. More: when FindTarget finds no human to attack, the nearest rival inside the window
// (fight_target) becomes the target, filled as FindTarget fills a target (the separations 0x141AE0 / 0x1419F0, CanSlam
// 0x32FD90, never a block, CanStickySpeedMatch 0x32F0D0); the game's state machine already drives rival targets.
//
// TRAFFIC MANNERS (the traffic's reaction to the human race cars, CB3TrafficVehicle::DoTrafficBehaviour 0x1717D0): Off:
// ApplyNiceSameWayBehaviour 0x1714A0 / ApplyNiceOncomingBehaviour 0x1710E0 answer 0 without running (nothing moves aside).
// Polite: same way runs with the car's horn flag (its CB3TrafficRaceCarInfo +0x69) set for the call; oncoming with the
// distance halved. Polite, no lane changes: while CheckForChangeLane 0x171BA0 runs for a vehicle a human is within 250 m
// of (world +0x39234[human][vehicle +0x177]; ai_option_rules.h kNoLaneChangeReach), CB3TrafficParam::FindLaneChange 0x160F10 asked for an optional change (its
// last argument 0) finds none.
//
// Memory reads, the game's own functions and stores the game itself makes; every value 0 (the game's) calls the original
// untouched, so with the defaults the race is the game's (golden). B3_AI_OPTIONS_LOG=1: what each hook changed, counted
// per race.
#ifndef B3NATIVE_AI_OPTIONS_H
#define B3NATIVE_AI_OPTIONS_H

#include "ai_option_rules.h"
#include "b3host/call.h"
#include "b3host/host.h"
#include "b3host/ps2f.h"
#include "b3host/split_array.h"
#include "hook_table.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace b3native {

class AiOptions {
public:
    bool install(HookTable& hooks);
    // the race's latched GAMEPLAY word now (game_options.h GameOptions::refresh + latched)
    void set_options(std::function<unsigned()> f) { options_ = std::move(f); }
    struct Counts {
        std::uint64_t catchup = 0, caps = 0, no_target = 0, profiles = 0, windows = 0, fights_off = 0, fights_more = 0,
                      manners_off = 0, polite = 0, lanes_kept = 0, lane_asks = 0, lane_asks_near = 0;
    };
    const Counts& counts() const { return counts_; }
    void log_counts(const char* when);

private:
    static AiOptions*& instance();
    static void calc_catchup(const b3host::CallArgs& a, b3host::CallResult& r);
    static void arbitrator(const b3host::CallArgs& a, b3host::CallResult& r);
    static void profile(const b3host::CallArgs& a, b3host::CallResult& r);
    static void find_target(const b3host::CallArgs& a, b3host::CallResult& r);
    static void behaviour(const b3host::CallArgs& a, b3host::CallResult& r);
    static void nice_same(const b3host::CallArgs& a, b3host::CallResult& r);
    static void nice_oncoming(const b3host::CallArgs& a, b3host::CallResult& r);
    static void change_lane(const b3host::CallArgs& a, b3host::CallResult& r);
    static void find_lane(const b3host::CallArgs& a, b3host::CallResult& r);
    unsigned word() { return options_ ? options_() & kGameOptAiAll : 0u; }
    bool more_fight(b3host::gaddr self, b3host::gaddr car);

    std::function<unsigned()> options_;
    HookEntry catchup_ = nullptr, arbitrator_ = nullptr, profile_ = nullptr, find_target_ = nullptr, behaviour_ = nullptr,
              nice_same_ = nullptr, nice_oncoming_ = nullptr, change_lane_ = nullptr, find_lane_ = nullptr;
    bool near_human_ = false;   // (CheckForChangeLane's call: a human within kNoLaneChangeReach of the vehicle)
    Counts counts_;
};

}  // namespace b3native

// ---- implementation (header-only: native_play.cpp is its one includer) ----
namespace b3native {
namespace ai_options_detail {
constexpr b3host::gaddr kCalcCatchup = 0x00143FA0u;     // [C] CB3AIDriver::CalcCatchupSpeed(float)
constexpr b3host::gaddr kArbitratorUpdate = 0x0019D6D0u;// [C] CB3AIArbitrator::Update(bool) (this: the driver)
constexpr b3host::gaddr kGenerateProfile = 0x00144970u; // [C] CB3AIDriver::GenerateProfile
constexpr b3host::gaddr kMinSpeed = 0x00144810u;        // [C] CB3AIDriver::GetCurrentMinSpeed
constexpr b3host::gaddr kInRange = 0x001419B0u;         // [C] func_001419B0(car): the car near its human (1) or not
constexpr b3host::gaddr kFindTarget = 0x0032FF80u;      // [C] CB3AIAggressionBehaviour::FindTarget
constexpr b3host::gaddr kBehaviourUpdate = 0x00330370u; // [C] func_00330370: the behaviour's update
constexpr b3host::gaddr kAcross = 0x00141AE0u, kAlong = 0x001419F0u;   // [C] CB3AICar::CalcSeparationAcross/AlongTrack
constexpr b3host::gaddr kCanSlam = 0x0032FD90u, kCanSticky = 0x0032F0D0u;
constexpr b3host::gaddr kRaceDist = 0x0015AC00u;        // [C] CB3Score::GetTotalRaceDistFromAILaneStart
constexpr b3host::gaddr kNiceSame = 0x001714A0u, kNiceOncoming = 0x001710E0u;
constexpr b3host::gaddr kChangeLane = 0x00171BA0u, kFindLaneChange = 0x00160F10u;
// the attribs (CB3AIAttribs at 0x01E754E0): Top speed, the aggression gate, FindTarget's window and speed
constexpr b3host::gaddr kTopSpeed = 0x01E754ECu, kAggrGate = 0x01E755A4u;
constexpr b3host::gaddr kWinBehind = 0x01E755B0u, kWinAhead = 0x01E755B4u, kWinSpeed = 0x01E755B8u;
// the race cars (D_0064D388, count *0x0064D37C; 7-8 in the split's shadow), the humans' count; the traffic's distance
// table (world +0x39234: a 0x3F8-byte row per human, a float per vehicle index +0x177; below 0: none)
constexpr b3host::gaddr kRaceCars = 0x0064D388u, kRaceCarCount = 0x0064D37Cu, kHumanCount = 0x0064D3A0u;
constexpr b3host::gaddr kTrafficDist = 0x00522660u + 0x39234u;
constexpr std::uint32_t kTrafficRow = 0x3F8u, kVehicleIndex = 0x177u, kInfoBytes = 0x70u, kInfoHorn = 0x69u;
// the driver (car + 0x19F0): +0x7A0 its car, +0x9DC the push, +0x9E0 / +0x9EC / +0x9F0 / +0x9F4 aggression now / the
// profile's / the rate / the cap, +0xA08 the speed cap; the car: +0x2440 its AI mode, +0x1914 1 a rival, +0x18EA crashing,
// +0x10C0 its score, +0x1640 its rubbing partner; the behaviour: +0x38 / +0x3C the separations, +0x40 / +0x41 / +0x42 can
// slam / block / sticky, +0x44 its car, +0x48 the target
constexpr std::uint32_t kDrvCar = 0x7A0u, kPush = 0x9DCu, kCap = 0xA08u;
constexpr std::uint32_t kAggrNow = 0x9E0u, kAggrProfile = 0x9ECu, kAggrRate = 0x9F0u, kAggrCap = 0x9F4u;
constexpr std::uint32_t kAiMode = 0x2440u, kKind = 0x1914u, kCrashing = 0x18EAu, kScore = 0x10C0u, kRubbing = 0x1640u;
constexpr std::uint32_t kCarAggr = 0x23D0u;
constexpr std::uint32_t kSepAcross = 0x38u, kSepAlong = 0x3Cu, kCanSlamB = 0x40u, kCanBlockB = 0x41u, kCanStickyB = 0x42u;
constexpr std::uint32_t kBehCar = 0x44u, kBehTarget = 0x48u;

inline b3host::gaddr ga(std::uint32_t v) { return v & 0x01FFFFFFu; }
inline b3host::gaddr race_car(int i) {
    return ga(b3host::load<std::uint32_t>(b3host::split::shadow_or_flat(kRaceCars, 4, 6, std::size_t(i))));
}
// a rival (+0x1914 1: not a human's car, whose AI driver also has a profile) in race mode (+0x2440 0)
inline bool race_mode_rival(b3host::gaddr car) {
    return car && b3host::load<std::int32_t>(car + kKind) == 1 && b3host::load<std::int32_t>(car + kAiMode) == 0;
}
inline b3host::ps2f pf(b3host::gaddr at) { return b3host::ps2f(b3host::load<float>(at)); }
inline void spf(b3host::gaddr at, b3host::ps2f v) { b3host::store<float>(at, static_cast<float>(v)); }
inline bool log_on() { static const bool on = std::getenv("B3_AI_OPTIONS_LOG") != nullptr; return on; }
inline void ret_int(b3host::CallResult& r, std::uint32_t v) { r.v0 = {}; r.v0.w[0] = v; }
}  // namespace ai_options_detail

inline AiOptions*& AiOptions::instance() { static AiOptions* p = nullptr; return p; }

inline bool AiOptions::install(HookTable& hooks) {
    using namespace ai_options_detail;
    const std::vector<Hook> set = {{kCalcCatchup, HookLayer::kPort, &calc_catchup, &catchup_},
                                   {kArbitratorUpdate, HookLayer::kPort, &arbitrator, &arbitrator_},
                                   {kGenerateProfile, HookLayer::kPort, &profile, &profile_},
                                   {kFindTarget, HookLayer::kPort, &find_target, &find_target_},
                                   {kBehaviourUpdate, HookLayer::kPort, &behaviour, &behaviour_},
                                   {kNiceSame, HookLayer::kPort, &nice_same, &nice_same_},
                                   {kNiceOncoming, HookLayer::kPort, &nice_oncoming, &nice_oncoming_},
                                   {kChangeLane, HookLayer::kPort, &change_lane, &change_lane_},
                                   {kFindLaneChange, HookLayer::kPort, &find_lane, &find_lane_}};
    for (const Hook& h : set)
        if (!hooks.has_row(h.address)) {
            std::fprintf(stderr, "ai_options: %08X is not native: the AI options off\n", h.address);
            return false;
        }
    std::string error;
    if (!hooks.install("port:ai_options", set, &error)) {
        std::fprintf(stderr, "ai_options: %s: the AI options off\n", error.c_str());
        return false;
    }
    instance() = this;
    return true;
}

inline void AiOptions::log_counts(const char* when) {
    if (!ai_options_detail::log_on()) return;
    const Counts& c = counts_;
    std::printf("ai_options: %s: catch-up calls %llu, caps %llu; no target %llu, profiles %llu, windows %llu; fights off %llu, "
                "more %llu; traffic off %llu, polite %llu, lane changes kept from %llu (asked %llu, %llu near you)\n",
                when, (unsigned long long)c.catchup, (unsigned long long)c.caps, (unsigned long long)c.no_target,
                (unsigned long long)c.profiles, (unsigned long long)c.windows, (unsigned long long)c.fights_off,
                (unsigned long long)c.fights_more, (unsigned long long)c.manners_off, (unsigned long long)c.polite,
                (unsigned long long)c.lanes_kept, (unsigned long long)c.lane_asks, (unsigned long long)c.lane_asks_near);
    std::fflush(stdout);
}

// CalcCatchupSpeed(drv, speed): CATCH-UP Off -- the game's bookkeeping, then the speed it was handed and no push
inline void AiOptions::calc_catchup(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace ai_options_detail;
    AiOptions& m = *instance();
    m.catchup_(a, r);
    if (!(m.word() & kGameOptCatchupOff)) return;
    const b3host::gaddr drv = ga(a.gpr[0].w[0]);
    if (!race_mode_rival(ga(b3host::load<std::uint32_t>(drv + kDrvCar)))) return;
    b3host::store<float>(drv + kPush, 0.0f);
    r.f0 = a.fpr[0];
    ++m.counts_.catchup;
}

// CB3AIArbitrator::Update(drv, false): CATCH-UP Off -- the speed cap Driver::Update just wrote, made the player's no more
inline void AiOptions::arbitrator(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace ai_options_detail;
    AiOptions& m = *instance();
    if (m.word() & kGameOptCatchupOff) {
        const b3host::gaddr drv = ga(a.gpr[0].w[0]);
        const b3host::gaddr car = ga(b3host::load<std::uint32_t>(drv + kDrvCar));
        if (race_mode_rival(car)) {
            const bool in_range = b3host::call_guest<int>(kInRange, car) != 0;
            const b3host::ps2f mn = in_range ? b3host::ps2f(0.0f) : b3host::ps2f(b3host::call_guest<float>(kMinSpeed, drv));
            spf(drv + kCap, catchup_off_cap<b3host::ps2f>(in_range, pf(kTopSpeed), mn));
            ++m.counts_.caps;
        }
    }
    m.arbitrator_(a, r);
}

// GenerateProfile(drv): RIVAL AGGRESSION Low / High -- the profile's aggression scaled (the car's own +0x23D0 is the
// driver's +0x9E0)
inline void AiOptions::profile(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace ai_options_detail;
    AiOptions& m = *instance();
    m.profile_(a, r);
    const unsigned lv = game_options_aggression(m.word());
    if (lv != kAggrLow && lv != kAggrHigh) return;
    const b3host::gaddr drv = ga(a.gpr[0].w[0]);
    if (!race_mode_rival(ga(b3host::load<std::uint32_t>(drv + kDrvCar)))) return;
    spf(drv + kAggrNow, scaled_aggression(pf(drv + kAggrNow), lv, true));
    spf(drv + kAggrProfile, scaled_aggression(pf(drv + kAggrProfile), lv, true));
    spf(drv + kAggrCap, scaled_aggression(pf(drv + kAggrCap), lv, true));
    spf(drv + kAggrRate, scaled_aggression(pf(drv + kAggrRate), lv, false));
    ++m.counts_.profiles;
    if (log_on())
        std::printf("ai_options: rival profile x%.2f: aggression %.2f, cap %.2f, rate %.2f\n", double(aggression_scale(lv)),
                    double(b3host::load<float>(drv + kAggrNow)), double(b3host::load<float>(drv + kAggrCap)),
                    double(b3host::load<float>(drv + kAggrRate)));
}

// RIVAL FIGHTS More: the nearest rival inside the window as this behaviour's target, filled as FindTarget fills one
inline bool AiOptions::more_fight(b3host::gaddr self, b3host::gaddr car) {
    using namespace ai_options_detail;
    if (b3host::ps2f(b3host::load<float>(car + kCarAggr)) < pf(kAggrGate)) return false;   // (FindTarget's own gate)
    const int n = b3host::load<std::int32_t>(kRaceCarCount);
    FightCandidate c[8];
    b3host::gaddr cars[8] = {};
    const b3host::ps2f mine(b3host::call_guest<float>(kRaceDist, car + kScore));
    const int k = n < 8 ? n : 8;
    for (int i = 0; i < k; ++i) {
        const b3host::gaddr o = race_car(i);
        cars[i] = o;
        if (!o) continue;
        c[i].self = o == car;
        c[i].rival = b3host::load<std::int32_t>(o + kKind) == 1;
        c[i].crashing = b3host::load<std::uint8_t>(o + kCrashing) != 0;
        if (c[i].rival && !c[i].self)
            c[i].along = static_cast<float>(b3host::ps2f(b3host::call_guest<float>(kRaceDist, o + kScore)) - mine);
    }
    const int t = fight_target(c, std::size_t(k), b3host::load<float>(kWinBehind), b3host::load<float>(kWinAhead));
    if (t < 0) return false;
    const b3host::gaddr target = cars[t];
    b3host::store<std::uint32_t>(self + kBehTarget, target);
    b3host::store<float>(self + kSepAcross, b3host::call_guest<float>(kAcross, car, target));
    b3host::store<float>(self + kSepAlong, b3host::call_guest<float>(kAlong, car, target));
    b3host::store<std::uint8_t>(self + kCanSlamB, std::uint8_t(b3host::call_guest<int>(kCanSlam, self) & 0xFF));
    b3host::store<std::uint8_t>(self + kCanBlockB, 0);
    b3host::store<std::uint8_t>(self + kCanStickyB, std::uint8_t(b3host::call_guest<int>(kCanSticky, self) & 0xFF));
    return true;
}

// FindTarget(behaviour): RIVAL AGGRESSION Off (no target), Low / High (the window for the call), RIVAL FIGHTS More (a rival
// when no human)
inline void AiOptions::find_target(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace ai_options_detail;
    AiOptions& m = *instance();
    const unsigned w = m.word();
    const b3host::gaddr self = ga(a.gpr[0].w[0]);
    const b3host::gaddr car = w ? ga(b3host::load<std::uint32_t>(self + kBehCar)) : 0u;
    if (!w || !race_mode_rival(car)) { m.find_target_(a, r); return; }
    const unsigned lv = game_options_aggression(w);
    if (lv == kAggrOff) {
        b3host::store<std::uint32_t>(self + kBehTarget, 0u);
        ret_int(r, 0);
        ++m.counts_.no_target;
        return;
    }
    if (lv == kAggrLow || lv == kAggrHigh) {
        const float behind = b3host::load<float>(kWinBehind), ahead = b3host::load<float>(kWinAhead), speed = b3host::load<float>(kWinSpeed);
        const AggressionWindow k = aggression_window(lv);
        spf(kWinBehind, b3host::ps2f(behind) * b3host::ps2f(k.behind));
        spf(kWinAhead, b3host::ps2f(ahead) * b3host::ps2f(k.ahead));
        spf(kWinSpeed, b3host::ps2f(speed) * b3host::ps2f(k.speed));
        m.find_target_(a, r);
        b3host::store<float>(kWinBehind, behind);
        b3host::store<float>(kWinAhead, ahead);
        b3host::store<float>(kWinSpeed, speed);
        ++m.counts_.windows;
    } else {
        m.find_target_(a, r);
    }
    if (game_options_fights(w) == kFightsMore && (r.v0.w[0] & 0xFF) == 0 && m.more_fight(self, car)) {
        ret_int(r, 1);
        ++m.counts_.fights_more;
    }
}

// func_00330370(behaviour): RIVAL FIGHTS Off -- the rubbing partner hidden from the re-target when it is a rival
inline void AiOptions::behaviour(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace ai_options_detail;
    AiOptions& m = *instance();
    if (game_options_fights(m.word()) != kFightsOff) { m.behaviour_(a, r); return; }
    const b3host::gaddr car = ga(b3host::load<std::uint32_t>(ga(a.gpr[0].w[0]) + kBehCar));
    const std::int32_t partner = race_mode_rival(car) ? b3host::load<std::int32_t>(car + kRubbing) : -1;
    const bool hide = partner >= 0 && partner < 8 && [&] {
        const b3host::gaddr p = race_car(partner);
        return p && b3host::load<std::int32_t>(p + kKind) == 1;
    }();
    if (!hide) { m.behaviour_(a, r); return; }
    b3host::store<std::int32_t>(car + kRubbing, -1);
    m.behaviour_(a, r);
    if (b3host::load<std::int32_t>(car + kRubbing) == -1) b3host::store<std::int32_t>(car + kRubbing, partner);
    ++m.counts_.fights_off;
}

// ApplyNiceSameWayBehaviour(vehicle, infos, human, distance)
inline void AiOptions::nice_same(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace ai_options_detail;
    AiOptions& m = *instance();
    const unsigned v = game_options_manners(m.word());
    if (v == kAiGame) { m.nice_same_(a, r); return; }
    if (v == kMannersOff) { ret_int(r, 0); ++m.counts_.manners_off; return; }
    const b3host::gaddr horn = ga(a.gpr[1].w[0]) + kInfoBytes * a.gpr[2].w[0] + kInfoHorn;
    const std::uint8_t was = b3host::load<std::uint8_t>(horn);
    b3host::store<std::uint8_t>(horn, 1);
    m.nice_same_(a, r);
    b3host::store<std::uint8_t>(horn, was);
    ++m.counts_.polite;
}

// ApplyNiceOncomingBehaviour(vehicle, infos, human, distance)
inline void AiOptions::nice_oncoming(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace ai_options_detail;
    AiOptions& m = *instance();
    const unsigned v = game_options_manners(m.word());
    if (v == kAiGame) { m.nice_oncoming_(a, r); return; }
    if (v == kMannersOff) { ret_int(r, 0); ++m.counts_.manners_off; return; }
    b3host::CallArgs c = a;
    float d = 0.0f;
    std::memcpy(&d, &c.fpr[0], 4);
    const float h = static_cast<float>(b3host::ps2f(d) * b3host::ps2f(kPoliteOncomingReach));
    std::memcpy(&c.fpr[0], &h, 4);
    m.nice_oncoming_(c, r);
    ++m.counts_.polite;
}

// CheckForChangeLane(vehicle): is a human near it, for FindLaneChange's call inside
inline void AiOptions::change_lane(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace ai_options_detail;
    AiOptions& m = *instance();
    if (game_options_manners(m.word()) != kMannersPoliteLanes) { m.change_lane_(a, r); return; }
    const std::uint32_t idx = b3host::load<std::uint8_t>(ga(a.gpr[0].w[0]) + kVehicleIndex);
    const int humans = b3host::load<std::int32_t>(kHumanCount);
    float nearest = -1.0f;
    for (int j = 0; j < humans && j < 2; ++j) {
        const float d = b3host::load<float>(kTrafficDist + kTrafficRow * std::uint32_t(j) + 4u * idx);
        if (d >= 0.0f && (nearest < 0.0f || d < nearest)) nearest = d;
    }
    m.near_human_ = nearest >= 0.0f && nearest < kNoLaneChangeReach;
    m.change_lane_(a, r);
    m.near_human_ = false;
}

// CB3TrafficParam::FindLaneChange(param, &lane, &pos, &end, bool, forced): none near a human unless the road forces one
inline void AiOptions::find_lane(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace ai_options_detail;
    AiOptions& m = *instance();
    const bool forced = (a.gpr[5].w[0] & 0xFF) != 0;
    ++m.counts_.lane_asks;
    m.counts_.lane_asks_near += m.near_human_;

    if (m.near_human_ && lane_change_blocked(kMannersPoliteLanes, 0.0f, forced)) {
        ret_int(r, 0);
        ++m.counts_.lanes_kept;
        return;
    }
    m.find_lane_(a, r);
}

}  // namespace b3native

#endif  // B3NATIVE_AI_OPTIONS_H
