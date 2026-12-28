// ai_option_rules.h -- aiopts (GitHub #26): the rules of EXTRAS > GAMEPLAY's AI options, CATCH-UP, RIVAL AGGRESSION, RIVAL
// FIGHTS and TRAFFIC MANNERS (the hooks: ai_options.h; the word's bits: game_option_rules.h kGameOptAiAll). Plain values
// only, so the tests can hold them; the arithmetic is a template over the float type (the hooks pass b3host::ps2f, the
// generated code's float, the tests plain float).
//
// Which cars: the race-mode rivals only (CB3AICar +0x2440, the AI mode from CB3StageLogic::GetAIMode at CB3AICar::Prepare:
// 0). Road Rage's rivals, RIVAL STYLE Road Rage's and a NEMESIS AGGRESSION nemesis (mode 1) stay the game's, so no option
// fights another and Road Rage keeps its point. Which races: game_options.h's (Single Event and two-player; the latch).
#ifndef B3NATIVE_AI_OPTION_RULES_H
#define B3NATIVE_AI_OPTION_RULES_H

#include "game_option_rules.h"

#include <cstddef>

namespace b3native {

// ---- CATCH-UP Off [C CB3AIDriver::Update 0x145A10, CalcCatchupSpeed 0x143FA0]
// The speed cap the driver hands its arbitrator (drv+0xA08) with CATCH-UP Off: in range (func_001419B0: near its human)
// the attribs' Top speed, what the game gives before the catch-up tail-off; out of range the rival's own schedule's
// slowest speed (GetCurrentMinSpeed: its split times for this checkpoint, with the schedule bias that speeds it up when it
// is behind its own schedule), the same whether it is ahead of you or behind -- the game's is that when ahead of you and
// the fastest (GetCurrentMaxSpeed) when behind. The slowest because it is still the nearest to how fast a rival drives on
// screen [M a RACE, US/C3_V1, CATCH-UP Off: in range a rival averaged 47.6 m/s while its schedule's min was 54.2, its max
// 59.1], so off screen it keeps the pace it has on screen and the speed-up off screen behind you is what goes
template <class F> F catchup_off_cap(bool in_range, F top, F mn) { return in_range ? top : mn; }

// ---- RIVAL AGGRESSION [C FindTarget 0x32FF80, GenerateProfile 0x144970]
// Low / High scale the profile's aggression (drv+0x9E0 the current, +0x9EC the profile's, +0x9F4 the cap; +0x9F0 the rate
// a slam raises it by) by this factor, clamped to 0..1; High also starts a rival at no less than kHighFloor
constexpr float kAggrLowScale = 0.5f, kAggrHighScale = 1.5f, kAggrHighFloor = 0.5f;
inline float aggression_scale(unsigned level) { return level == kAggrLow ? kAggrLowScale : level == kAggrHigh ? kAggrHighScale : 1.0f; }
template <class F> F scaled_aggression(F v, unsigned level, bool floor) {
    F s = v * F(aggression_scale(level));
    if (floor && level == kAggrHigh && s < F(kAggrHighFloor)) s = F(kAggrHighFloor);
    if (s < F(0.0f)) s = F(0.0f);
    if (s > F(1.0f)) s = F(1.0f);
    return s;
}
// ... and FindTarget's window around the rival (attribs +0xD0 behind it, 40 m on the disc; +0xD4 ahead, 150 m) and the
// lowest speed of yours it attacks at (+0xD8, 75 mph), for the call only: Low narrows the window and asks a higher speed,
// High widens it and asks a lower one
struct AggressionWindow { float behind = 1.0f, ahead = 1.0f, speed = 1.0f; };
inline AggressionWindow aggression_window(unsigned level) {
    if (level == kAggrLow) return {0.67f, 0.67f, 1.25f};
    if (level == kAggrHigh) return {1.5f, 1.5f, 0.67f};
    return {};
}

// ---- RIVAL FIGHTS More [C FindTarget; func_00330370's re-target, states 1, 2 and 7]
// A rival with no target of its own takes the nearest other rival along the track inside its window (`behind` metres
// behind it to `ahead` ahead), not crashing and not itself; -1: none. `along[i]`: rival i's race distance minus this one's
struct FightCandidate { float along = 0.0f; bool rival = false, crashing = false, self = false; };
inline int fight_target(const FightCandidate* c, std::size_t n, float behind, float ahead) {
    int best = -1;
    float best_d = 0.0f;
    for (std::size_t i = 0; i < n; ++i) {
        if (!c[i].rival || c[i].crashing || c[i].self) continue;
        if (c[i].along > ahead || c[i].along < -behind) continue;
        const float d = c[i].along < 0.0f ? -c[i].along : c[i].along;
        if (best < 0 || d < best_d) best = int(i), best_d = d;
    }
    return best;
}

// ---- TRAFFIC MANNERS [C DoTrafficBehaviour 0x1717D0, ApplyNiceSameWayBehaviour 0x1714A0, ApplyNiceOncomingBehaviour
// 0x1710E0, CheckForChangeLane 0x171BA0 -> CB3TrafficParam::FindLaneChange 0x160F10]
// Polite: same-way traffic reacts as to your horn (the game's own reaction: within 40 m, +-10 m of the lane, 1.5 m aside);
// oncoming traffic is told you are at this fraction of your distance (it reacts from 40 m, not 20)
constexpr float kPoliteOncomingReach = 0.5f;
// Polite, no lane changes: a vehicle with a human within this many metres starts no lane change of its own choosing; one the
// road forces (the lane ends: FindLaneChange's last argument) still happens. The reach is where the game decides its lane
// changes, well ahead of you [M a RACE, US/C3_V1, B3_AI_OPTIONS_LOG: of 261 asks, none within 60 m, 13 at 100-150 m, 219
// at 150-250 m, 29 farther], so a change asked there is still under way as you arrive
constexpr float kNoLaneChangeReach = 250.0f;
inline bool lane_change_blocked(unsigned manners, float nearest_human, bool forced) {
    return manners == kMannersPoliteLanes && !forced && nearest_human >= 0.0f && nearest_human < kNoLaneChangeReach;
}

}  // namespace b3native

#endif  // B3NATIVE_AI_OPTION_RULES_H
