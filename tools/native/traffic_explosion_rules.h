// traffic_explosion_rules.h -- trafficboom (2026-12-13): the rules of EXTRAS > GAMEPLAY's CRASHING MASS, TRAFFIC EXPLOSIONS,
// BLAST CATCHES RIVALS and CRASHBREAKER TIERS (the hooks: traffic_explosions.h; the word's bits: game_option_rules.h).
// Plain values only, so the tests can hold them. The idea is Burnout Revenge's traffic (Fresh_Burnout3's suggestion):
// Revenge's vehicle attributes carry a driving mass and a crashing mass, and its wrecks explode.
#ifndef B3NATIVE_TRAFFIC_EXPLOSION_RULES_H
#define B3NATIVE_TRAFFIC_EXPLOSION_RULES_H

#include "game_option_rules.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace b3native {

// CRASHING MASS Revenge: a wreck's mass from its driving mass (kg, CopyToPhysics' attribute): a car by half again, a van
// twice, a lorry or a bus three times (the classes by the driving mass: the game's traffic cars are 1000..1800 kg, its
// vans and pick-ups 2000..3500, its lorries, buses and big rigs 5000 and up)
constexpr float kMassVanFrom = 1900.0f, kMassHeavyFrom = 4000.0f;
inline float crash_mass_factor(float driving_kg) {
    if (!(driving_kg > 0.0f)) return 1.0f;
    return driving_kg >= kMassHeavyFrom ? 3.0f : driving_kg >= kMassVanFrom ? 2.0f : 1.5f;
}

// TRAFFIC EXPLOSIONS: a wreck (crashed traffic) in a collision whose impulse (BodyBodyResponse's, the pair's +0x20: the
// momentum the hit moved, N s) is at least the threshold explodes through the game's own blast (the Crashbreaker's and the
// tanker's, 0x1B2BA0). A checked car (TRAFFIC CHECK's, while it is its checker's) from kCheckedImpulse; any wreck (Hard
// hits) from kHardImpulse. The tier by the impulse: the game's tanker blast (30 m, strength 3) from kBigFactor times the
// threshold, else its smaller one (20 m, strength 2). The values: tools/native/race_check.sh SCENARIO=trafficboom's trace
// (B3_TRAFFIC_BOOM_TRACE: every wreck hit's impulse).
enum class BoomWhich : unsigned { kOff = 0, kChecked = 1, kHard = 2, kBoth = 3 };
enum class BoomRivals : unsigned { kAsBreaker = 0, kAlways = 1, kNever = 2 };
constexpr float kCheckedImpulse = 12000.0f, kHardImpulse = 30000.0f, kBigFactor = 2.0f;
enum class BoomTier : int { kNone = 0, kSmall = 1, kBig = 2 };
// `checked`: the wreck is a checked car now; `impulse`: the hit's
inline BoomTier boom_tier(BoomWhich which, bool checked, float impulse) {
    float from = 0.0f;
    if (checked && (which == BoomWhich::kChecked || which == BoomWhich::kBoth)) from = kCheckedImpulse;
    else if (which == BoomWhich::kHard || which == BoomWhich::kBoth) from = kHardImpulse;
    if (!(from > 0.0f) || !(impulse >= from)) return BoomTier::kNone;
    return impulse >= kBigFactor * from ? BoomTier::kBig : BoomTier::kSmall;
}
// The blast's radius for a tier (the game's own pairs: D_004E166C / D_004E1670)
inline float boom_radius(BoomTier t) { return t == BoomTier::kBig ? 30.0f : t == BoomTier::kSmall ? 20.0f : 0.0f; }

// The caps (a chain of blasts fills the 64 wreck slots and costs frame time): at most kBoomBurst blasts in a row, one more
// each kBoomRefill seconds of the race's clock, none closer than kBoomGap seconds to the last, none with fewer than
// kBoomFreeSlots wreck slots free (a blast wrecks the traffic in up to 30 m)
constexpr int kBoomBurst = 3;
constexpr float kBoomRefill = 1.5f, kBoomGap = 0.25f;
constexpr unsigned kBoomFreeSlots = 12;
class BoomBudget {
public:
    // whether a blast may go off at `now` (the race clock, s) with `free_slots` wreck slots free; true takes it
    // (readfix N5/N7: the tokens refill from refilled_, moved on every call -- a refused call no longer counts the time since
    // the last blast again; last_ is the gap's and the restart's)
    bool take(float now, unsigned free_slots) {
        if (has_last_ && (now < last_ || now < refilled_)) reset();   // (a restart: the clock went back)
        if (has_last_) tokens_ = std::min(float(kBoomBurst), tokens_ + (now - refilled_) / kBoomRefill);
        refilled_ = now;
        if (free_slots < kBoomFreeSlots || (has_last_ && now - last_ < kBoomGap) || tokens_ < 1.0f) return false;
        tokens_ -= 1.0f;
        last_ = now;
        has_last_ = true;
        return true;
    }
    void reset() { tokens_ = float(kBoomBurst); last_ = refilled_ = 0.0f; has_last_ = false; }

private:
    float tokens_ = float(kBoomBurst), last_ = 0.0f, refilled_ = 0.0f;
    bool has_last_ = false;
};

// BLAST CATCHES RIVALS: whether a traffic blast wrecks the race cars in it (As Crashbreaker: CRASHBREAKER IN EVERY MODE
// Full latched too). The car whose check made the blast is never caught, nor a human player's car without a checker (a
// hard hit's blast: no one's attack)
inline bool boom_catches_rivals(unsigned latched) {
    switch (BoomRivals(game_options_rivals(latched))) {
    case BoomRivals::kAlways: return true;
    case BoomRivals::kNever: return false;
    default: return (latched & kGameOptCrashbreaker) && (latched & kGameOptCrashFull);
    }
}

// CRASHBREAKER TIERS: the blast of the player's Crashbreaker by the vehicles its crash has hit (the crash's CB3CrashCombo
// count, which Crash mode's HUD and CRASHBREAKER AFTER count too): the car's own blast up to kTierSmallFrom - 1, the
// game's 20 m blast from kTierSmallFrom, its 30 m blast from kTierBigFrom (never smaller than the car's own)
constexpr int kTierSmallFrom = 3, kTierBigFrom = 6;
inline BoomTier breaker_tier(int vehicles) {
    return vehicles >= kTierBigFrom ? BoomTier::kBig : vehicles >= kTierSmallFrom ? BoomTier::kSmall : BoomTier::kNone;
}

constexpr std::uint32_t kWreckListMax = 67u;   // the manager's list of wrecks: 67 entries (wreck_slots.h)
inline std::vector<int> wreck_list_pick(std::int32_t count, unsigned free, unsigned traffic_in_reach, const std::vector<float>& distance,
                                        int max_cars = 8) {
    const int room = std::clamp(int(kWreckListMax) - int(count) - int(std::min(free, traffic_in_reach)), 0, max_cars);
    std::vector<int> order(distance.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return distance[std::size_t(a)] < distance[std::size_t(b)]; });
    if (int(order.size()) > room) order.resize(std::size_t(room));
    std::sort(order.begin(), order.end());
    return order;
}

}  // namespace b3native

#endif
