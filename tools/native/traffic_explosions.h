// traffic_explosions.h -- trafficboom (2026-12-13): EXTRAS > GAMEPLAY's CRASHING MASS, TRAFFIC EXPLOSIONS (with BLAST
// CATCHES RIVALS) and CRASHBREAKER TIERS, all off by default: Burnout Revenge's traffic (Fresh_Burnout3's idea). The rules
// and values: traffic_explosion_rules.h; the options word, the latch and the records: game_option_rules.h / game_options.h
// (the same races as WRECK CONTACT: Single Event and two-player; CRASHING MASS and TRAFFIC EXPLOSIONS not in Crash mode,
// whose junctions and score stay the game's).
//
// What the game has [C the generated units; decomp src/nonmatching/func_001B2BA0.cpp, func_001ADA00.cpp,
// src/b3/_unclassified/B3TrafficPhysics_002510F0.cpp, B3PhysicsManager_001B41D0.cpp, B3VehiclePhysicsAttribs_00252050.cpp,
// src/nonmatching/SetRealisticMomentsOfInertia__16CB3CollidingBodyFv.cpp, BodyBodyResponse...]:
// - A crashed traffic vehicle gets one of the physics manager's 64 CB3TrafficPhysics wreck slots (CrashTrafficBody
//   0x1B41D0), made by CB3TrafficPhysics::Prepare (0x2510F0): CopyToPhysics (0x252050) sets its mass (+0x1F0) to the
//   vehicle's attribute (one mass: B3 has no crashing mass, Revenge's attributes carry both), then
//   SetRealisticMomentsOfInertia (0x1AC0A0) its inverse inertia from the mass and the box.
// - The blast func_001B2BA0(manager, vehicle, p2, p3): radius / strength (30 m, 3) with p2 (and the vehicle crushed,
//   0x1C7970), (20 m, 2) with p3, else the car's own pair (by its race car's id +0x13F4 -> +0x1960). It crashes every
//   driving traffic vehicle in the radius (InduceTrafficVehicleCrash), air-rams every wreck in the manager's list
//   (+0xE6100) away from it, pushes the loose parts, and explodes the vehicle (ExplodeVehicle: the fireball, the fire
//   trail). A type-4 vehicle (crashed traffic) explodes once: its traffic index (+0x2429) goes into a 4-slot list at
//   +0xE9228 (already there: no blast; set by the manager's Prepare). The game calls it for the Crashbreaker
//   (DoCrashBreaker 0x1BAAF0 -> 0x1BE990, p2 = p3 = 0: the car's own pair) and for a tanker in Crash mode
//   (CB3CrashActionDirector::DoTankerExplosion 0x1ADA00: the wreck itself, p2 = 1) -- so a traffic wreck's blast is the
//   game's own.
// - BodyBodyResponse (0x1B4BF0) answers every collision of a wreck (crashed traffic, body type 4) with a race car or
//   another wreck (driving traffic a wreck hits is crashed by VehicleTrafficResponse first, then answered here), leaving
//   the hit's impulse in the pair (+0x20).
// Ours (wrappers on the hook table's port layer), only in a race with the options latched:
// - CRASHING MASS Revenge: after Prepare (a new wreck), its mass times crash_mass_factor and its inertia made again
//   (SetRealisticMomentsOfInertia) -- so it hits harder (the responses split their impulses by the masses) and is pushed
//   less. Not in Crash mode.
// - TRAFFIC EXPLOSIONS: after BodyBodyResponse, each wreck in the pair whose hit's impulse reaches its tier (a checked car,
//   TRAFFIC CHECK's while it is its checker's, from kCheckedImpulse; any wreck with Hard hits from kHardImpulse) is
//   queued (once a wreck: marked until its slot is made again); before PostEffectsUpdate (0x1B8EF0, once a physics frame,
//   after the collisions) each queued wreck still a wreck explodes through the blast, p2 = 1 for the big tier, p3 = 1 for
//   the small (never the car's own pair: a wreck has no race car), within the caps (BoomBudget: the burst, the clock,
//   the free wreck slots). Around the call the 4-slot list is emptied and put back, so the game's own tanker rule is
//   untouched and a wreck of ours always explodes. Not in Crash mode.
//   BLAST CATCHES RIVALS (boom_catches_rivals): the race cars not crashing within the blast's radius are crashed first
//   (StartRaceCarCrashing, as CRASHBREAKER IN EVERY MODE Full does) and their physics put after the wrecks in the
//   manager's list for that call, so the game's own air ram throws them too; never the checker's own car, never a human
//   player's car when no one checked the wreck. A car wrecked by a checked car's blast is written to the checker's
//   takedown table (as UpdateTakeDownStats writes an attacker's), so the game awards the takedown.
// - CRASHBREAKER TIERS: a human player's Crashbreaker (the blast with p2 = p3 = 0, from a player car's physics) takes the
//   tier of the vehicles its crash has hit (breaker_tier: the crash's CB3CrashCombo count): the 20 m blast (p3) or the
//   30 m (p2), never smaller than the car's own. In Crash mode too.
// Determinism: the blast draws from the crash director's random generator, so a race with blasts differs from then on;
// the option is in the replay's "game_options" entry, so a replay plays as recorded. With the options off every wrapper
// calls the game's at once (golden: byte-identical).
#ifndef B3NATIVE_TRAFFIC_EXPLOSIONS_H
#define B3NATIVE_TRAFFIC_EXPLOSIONS_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "b3host/split_array.h"
#include "game_option_rules.h"
#include "wreck_slots.h"   // readfix (R16, N8): the wreck list's room and take-out
#include "hook_table.h"
#include "traffic_explosion_rules.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

namespace b3native {

class TrafficExplosions {
public:
    bool install(HookTable& hooks);
    // the race's latched GAMEPLAY word now (game_options.h GameOptions::refresh + latched)
    void set_options(std::function<unsigned()> f) { options_ = std::move(f); }
    // the checker of a checked car now (traffic_check.h TrafficCheck::checker_now: its CB3RaceCar), 0: not one
    void set_checker(std::function<b3host::gaddr(b3host::gaddr)> f) { checker_ = std::move(f); }
    struct Counts {
        std::uint64_t heavier = 0, queued = 0, blasts = 0, big = 0, capped = 0, rivals_caught = 0, takedowns = 0, tiers = 0;
    };
    const Counts& counts() const { return counts_; }

private:
    using Entry = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static TrafficExplosions*& instance();
    static void prepare(const b3host::CallArgs& a, b3host::CallResult& r);
    static void body_body(const b3host::CallArgs& a, b3host::CallResult& r);
    static void post_effects(const b3host::CallArgs& a, b3host::CallResult& r);
    static void blast(const b3host::CallArgs& a, b3host::CallResult& r);
    unsigned word();   // the latched word (0 outside such a race)
    bool crash_mode();
    void consider(b3host::gaddr wreck, float impulse, unsigned w);
    void explode(b3host::gaddr wreck, BoomTier tier, b3host::gaddr checker, unsigned w);
    int slot_of(b3host::gaddr phys) const;

    struct Queued { b3host::gaddr wreck = 0; BoomTier tier = BoomTier::kNone; b3host::gaddr checker = 0; float impulse = 0.0f; };
    std::vector<Queued> queue_;
    std::array<bool, 64> boomed_{};   // a slot's wreck exploded (until Prepare makes the slot again)
    BoomBudget budget_;
    std::function<unsigned()> options_;
    std::function<b3host::gaddr(b3host::gaddr)> checker_;
    Entry prepare_ = nullptr, body_body_ = nullptr, post_effects_ = nullptr, blast_ = nullptr;
    Counts counts_;
};

}  // namespace b3native

// ---- implementation (header-only: native_play.cpp is its one includer) ----
namespace b3native {
namespace traffic_boom_detail {
constexpr b3host::gaddr kPrepareTraffic = 0x002510F0u;   // [C] CB3TrafficPhysics::Prepare(CB3TrafficVehicle*, int)
constexpr b3host::gaddr kSetInertia = 0x001AC0A0u;       // [C] CB3CollidingBody::SetRealisticMomentsOfInertia
constexpr b3host::gaddr kBodyBody = 0x001B4BF0u, kPostEffects = 0x001B8EF0u, kBlast = 0x001B2BA0u;
constexpr b3host::gaddr kStartRaceCarCrashing = 0x001AF450u, kDirector = 0x0055E948u, kManager = 0x0055EF70u;
constexpr b3host::gaddr kIsCrashMode = 0x00131E40u, kGame = 0x004EE040u, kGameTime = 0x00522680u, kWorld = 0x00522660u;
constexpr b3host::gaddr kBlastRadius = 0x003EAD60u;      // [C] func_003EAD60(the car's 64-bit id): its own radius
// the manager: the wreck slots, the wreck list (+0xE6100, count +0xE620C, room 67), the exploded type-4 list (+0xE9228)
constexpr std::uint32_t kWrecks = 0x32D00u, kWreckBytes = 0x2430u, kSlots = 64u, kListed = 0xE6100u, kListedCount = 0xE620Cu;
constexpr std::uint32_t kListedMax = 67u, kBoomList = 0xE9228u;
// the pair (+0x20 the impulse, +0x24 / +0x28 the bodies: +0 the type, +0xC the object)
constexpr std::uint32_t kPairImpulse = 0x20u, kPairA = 0x24u, kPairB = 0x28u, kBodyObject = 0xCu;
constexpr int kBodyWreck = 4;
// a vehicle's physics: +0x1F0 the mass, +0x204 the matrix (+0x30 the position), +0x210 crashing (a slot: in use),
// +0x215 its kind (2 AI, 3 / 4 traffic), +0x13F4 its race car (CB3RaceCar)
constexpr std::uint32_t kMass = 0x1F0u, kMatrix = 0x204u, kMatPos = 0x30u, kCrashing = 0x210u, kKind = 0x215u, kRaceCar = 0x13F4u;
// CB3RaceCar: position +0x30, crashing +0x18EA, index +0x19AC, the blast id +0x1960, the score's clock +0x10CC and the
// takedown table (+0x1598 the time, +0x15B0 the flag, by the victim's index), its crash's vehicle count +0x27A0
// (CB3CrashCombo), AI-driven +0x27C8 (on the player physics' +0x1580 race car)
constexpr std::uint32_t kCarPos = 0x30u, kCarCrashing = 0x18EAu, kCarIndex = 0x19ACu, kCarBlastId = 0x1960u, kCarClock = 0x10CCu;
constexpr std::uint32_t kCarHitTime = 0x1598u, kCarHitBy = 0x15B0u, kCarVehicles = 0x27A0u, kDriver = 0x1580u, kAiDriven = 0x27C8u;
// the world's race cars (gWorld +0x12AD28, count +0x12AD1C; cars 7-8 in the split's shadow) and their physics
// (+0x3C98C + 0x30 x index), the human players' physics (0x0055EFEC + 0x30 x player: a player's own)
constexpr std::uint32_t kRaceCarCount = 0x12AD1Cu, kRaceCarList = 0x12AD28u, kRaceCarPhysics = 0x3C98Cu, kStride = 0x30u;
constexpr b3host::gaddr kPlayerPhysics = 0x0055EFECu;

inline b3host::gaddr ga(std::uint32_t v) { return v & 0x01FFFFFFu; }
inline b3host::gaddr ptr(b3host::gaddr at) { return ga(b3host::load<std::uint32_t>(at)); }
inline float f32(b3host::gaddr at) { return b3host::load<float>(at); }
inline unsigned free_slots() {
    unsigned n = 0;
    for (unsigned i = 0; i < kSlots; ++i) n += b3host::load<std::uint8_t>(kManager + kWrecks + i * kWreckBytes + kCrashing) == 0;
    return n;
}
inline bool trace() { static const bool t = std::getenv("B3_TRAFFIC_BOOM_TRACE") != nullptr; return t; }
// a race car (CB3RaceCar) a human player's: one of the players' own physics is its
inline bool human_car(b3host::gaddr car) {
    for (std::uint32_t k = 0; k < 2; ++k) {
        const b3host::gaddr ph = ptr(kPlayerPhysics + kStride * k);
        if (ph && ptr(ph + kRaceCar) == car) {
            const b3host::gaddr rc = ptr(ph + kDriver);
            return !(rc && b3host::load<std::uint8_t>(rc + kAiDriven) != 0);
        }
    }
    return false;
}
}  // namespace traffic_boom_detail

inline TrafficExplosions*& TrafficExplosions::instance() { static TrafficExplosions* p = nullptr; return p; }

inline unsigned TrafficExplosions::word() { return options_ ? options_() & kGameOptBoomAll : 0u; }

inline bool TrafficExplosions::crash_mode() {
    return (b3host::call_guest<int>(traffic_boom_detail::kIsCrashMode, traffic_boom_detail::kGame) & 0xFF) != 0;
}

inline int TrafficExplosions::slot_of(b3host::gaddr phys) const {
    using namespace traffic_boom_detail;
    const b3host::gaddr base = kManager + kWrecks;
    if (phys < base || phys >= base + kSlots * kWreckBytes || (phys - base) % kWreckBytes != 0) return -1;
    return int((phys - base) / kWreckBytes);
}

inline bool TrafficExplosions::install(HookTable& hooks) {
    using namespace traffic_boom_detail;
    const std::vector<Hook> set = {{kPrepareTraffic, HookLayer::kPort, &prepare, &prepare_},
                                   {kBodyBody, HookLayer::kPort, &body_body, &body_body_},
                                   {kPostEffects, HookLayer::kPort, &post_effects, &post_effects_},
                                   {kBlast, HookLayer::kPort, &blast, &blast_}};
    for (const Hook& h : set)
        if (!hooks.has_row(h.address)) {
            std::fprintf(stderr, "traffic_explosions: %08X is not native: CRASHING MASS / TRAFFIC EXPLOSIONS / CRASHBREAKER TIERS off\n", h.address);
            return false;
        }
    std::string error;
    if (!hooks.install("port:traffic_explosions", set, &error)) {
        std::fprintf(stderr, "traffic_explosions: %s: CRASHING MASS / TRAFFIC EXPLOSIONS / CRASHBREAKER TIERS off\n", error.c_str());
        return false;
    }
    instance() = this;
    return true;
}

// CB3TrafficPhysics::Prepare(physics, vehicle, index): a new wreck (CRASHING MASS: heavier; its explosion mark cleared)
inline void TrafficExplosions::prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace traffic_boom_detail;
    TrafficExplosions* p = instance();
    p->prepare_(a, r);
    const unsigned w = p->word();
    if (!w) return;
    const b3host::gaddr phys = ga(a.gpr[0].w[0]);
    if (const int s = p->slot_of(phys); s >= 0) p->boomed_[std::size_t(s)] = false;
    if (!(w & kGameOptCrashMass) || p->crash_mode()) return;
    const float m = f32(phys + kMass), f = crash_mass_factor(m);
    b3host::store<float>(phys + kMass, m * f);
    b3host::call_guest<void>(kSetInertia, phys);   // (the inverse inertia from the new mass)
    if (p->counts_.heavier++ == 0 || trace())
        std::printf("traffic_explosions: CRASHING MASS: a wreck %.0f kg -> %.0f kg (x%.1f)\n", double(m), double(m * f), double(f));
}

// BodyBodyResponse(manager, pair): a wreck in a hit hard enough is queued to explode
inline void TrafficExplosions::body_body(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace traffic_boom_detail;
    TrafficExplosions* p = instance();
    p->body_body_(a, r);
    const unsigned w = p->word();
    if (!(w & kGameOptBlastMask)) return;
    const b3host::gaddr pair = ga(a.gpr[1].w[0]);
    if (!pair) return;
    const float j = f32(pair + kPairImpulse);
    if (!(j > 0.0f)) return;
    for (const std::uint32_t side : {kPairA, kPairB}) {
        const b3host::gaddr body = ptr(pair + side);
        if (body && b3host::load<std::int8_t>(body) == kBodyWreck) p->consider(ptr(body + kBodyObject), j, w);
    }
}

inline void TrafficExplosions::consider(b3host::gaddr wreck, float impulse, unsigned w) {
    using namespace traffic_boom_detail;
    const int s = slot_of(wreck);
    if (s < 0 || boomed_[std::size_t(s)] || b3host::load<std::uint8_t>(wreck + kCrashing) == 0) return;
    for (const Queued& q : queue_) if (q.wreck == wreck) return;
    const b3host::gaddr checker = checker_ ? checker_(wreck) : 0u;
    const BoomTier t = boom_tier(BoomWhich(game_options_blasts(w)), checker != 0, impulse);
    if (trace() && impulse >= 3000.0f)
        std::printf("traffic_explosions: TRACE wreck %08X (%.0f kg%s) hit, impulse %.0f: %s\n", wreck, double(f32(wreck + kMass)),
                    checker ? ", a checked car" : "", double(impulse), t == BoomTier::kBig ? "big blast" : t == BoomTier::kSmall ? "blast" : "none");
    if (t == BoomTier::kNone || crash_mode()) return;
    queue_.push_back(Queued{wreck, t, checker, impulse});
    ++counts_.queued;
}

// PostEffectsUpdate(manager): the queued wrecks explode (before the game's: its body list update after them)
inline void TrafficExplosions::post_effects(const b3host::CallArgs& a, b3host::CallResult& r) {
    TrafficExplosions* p = instance();
    if (!p->queue_.empty()) {
        const unsigned w = p->word();
        std::vector<Queued> q;
        q.swap(p->queue_);
        for (const Queued& e : q) {
            if (!(w & kGameOptBlastMask)) break;
            const int s = p->slot_of(e.wreck);
            if (s < 0 || p->boomed_[std::size_t(s)] || b3host::load<std::uint8_t>(e.wreck + traffic_boom_detail::kCrashing) == 0) continue;
            if (!p->budget_.take(traffic_boom_detail::f32(traffic_boom_detail::kGameTime), traffic_boom_detail::free_slots())) {
                ++p->counts_.capped;
                continue;
            }
            p->explode(e.wreck, e.tier, e.checker, w);
        }
    }
    p->post_effects_(a, r);
}

inline void TrafficExplosions::explode(b3host::gaddr wreck, BoomTier tier, b3host::gaddr checker, unsigned w) {
    using namespace traffic_boom_detail;
    using b3host::load;
    boomed_[std::size_t(slot_of(wreck))] = true;
    const b3host::gaddr m = ptr(wreck + kMatrix);
    if (!m) return;
    const float bx = f32(m + kMatPos), by = f32(m + kMatPos + 4u), bz = f32(m + kMatPos + 8u);
    const float radius = boom_radius(tier);
    // the race cars' reach: the blast's radius -- or, checks only (B3_TRAFFIC_BOOM_TEST_NEAREST=in|out with --strict), just
    // past (in) or just short of (out) the nearest rival that could be caught, so a check holds a rival at the edge of
    // the reach instead of hoping the drive brings one (the traffic's reach stays the game's)
    static const int test_nearest = [] {
        const char* e = std::getenv("B3_TRAFFIC_BOOM_TEST_NEAREST");
        const char* s = std::getenv("B3NATIVE_STRICT_RUN");
        if (!e || !s || *s != '1') return 0;
        return std::strcmp(e, "in") == 0 ? 1 : std::strcmp(e, "out") == 0 ? -1 : 0;
    }();
    float reach = radius;
    {   // (the trace, B3_TRAFFIC_BOOM_TRACE: every race car at the blast -- its distance and why it is not caught)
        const int n = std::min(load<std::int32_t>(kWorld + kRaceCarCount), 8);
        float nearest = -1.0f;
        for (int i = 0; i < n; ++i) {
            const b3host::gaddr car = ptr(b3host::split::shadow_or_flat(kWorld + kRaceCarList, 4, 6, std::size_t(i)));
            const char* why = nullptr;
            float d = -1.0f;
            if (!car) why = "no car";
            else {
                const float dx = f32(car + kCarPos) - bx, dy = f32(car + kCarPos + 4u) - by, dz = f32(car + kCarPos + 8u) - bz;
                d = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (car == checker) why = "the checker (its own blast)";
                else if (load<std::uint8_t>(car + kCarCrashing) != 0) why = "crashing already";
                else if (!checker && human_car(car)) why = "a player's car, no one's attack";
                else if (!ptr(kWorld + kRaceCarPhysics + kStride * load<std::uint8_t>(car + kCarIndex))) why = "no physics";
                else if (nearest < 0.0f || d < nearest) nearest = d;
            }
            if (trace())
                std::printf("traffic_explosions: blast at %.1f %.1f %.1f (%.0f m): race car %d at %.1f m%s%s\n", double(bx), double(by), double(bz),
                            double(radius), i, double(d), why ? ": not caught, " : "", why ? why : (d < radius ? ": within reach" : ": too far"));
        }
        if (test_nearest != 0 && nearest >= 0.0f) {
            reach = test_nearest > 0 ? nearest + 0.5f : std::max(0.0f, nearest - 0.5f);
            std::printf("traffic_explosions: TEST: the race cars' reach %.1f m (the nearest rival that could be caught at %.1f m, %s)\n", double(reach),
                        double(nearest), test_nearest > 0 ? "held within" : "held just outside");
        }
        std::fflush(stdout);
    }
    // 1: the race cars caught (BLAST CATCHES RIVALS), crashed; the checker their attacker
    int caught = 0;
    std::uint32_t saved[8] = {}, cars[8] = {};
    std::int32_t added = 0;
    const std::int32_t count = load<std::int32_t>(kManager + kListedCount);
    if (boom_catches_rivals(w)) {
        const int n = std::min(load<std::int32_t>(kWorld + kRaceCarCount), 8);
        for (int i = 0; i < n; ++i) {
            const b3host::gaddr car = ptr(b3host::split::shadow_or_flat(kWorld + kRaceCarList, 4, 6, std::size_t(i)));
            if (!car || car == checker || load<std::uint8_t>(car + kCarCrashing) != 0) continue;
            if (!checker && human_car(car)) continue;   // (no one's attack: a player's car is not caught)
            const float dx = f32(car + kCarPos) - bx, dy = f32(car + kCarPos + 4u) - by, dz = f32(car + kCarPos + 8u) - bz;
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (!(d < reach)) continue;
            const std::uint32_t idx = load<std::uint8_t>(car + kCarIndex);
            const b3host::gaddr phys = ptr(kWorld + kRaceCarPhysics + kStride * idx);
            if (!phys) continue;
            game_options_full_blast_flag() = true;   // (the other crash-start wrappers leave a blast's crash alone)
            b3host::call_guest<void>(kStartRaceCarCrashing, kDirector, phys, int(idx), 0u, 0u);
            game_options_full_blast_flag() = false;
            ++caught;
            ++counts_.rivals_caught;
            if (checker) {   // the checker's takedown (CB3Score +0x4D8 / +0x4F0; cars 7-8's in the shadow, split_array.h)
                b3host::store<float>(b3host::split::shadow_or_flat(checker + kCarHitTime, 4, 6, idx), f32(checker + kCarClock));
                b3host::store<std::uint8_t>(b3host::split::shadow_or_flat(checker + kCarHitBy, 1, 6, idx), 1);
                ++counts_.takedowns;
            }
            std::printf("traffic_explosions: race car %u caught in the blast (%.1f m of %.0f)%s\n", idx, double(d), double(radius),
                        checker ? ", the checker's takedown" : "");
        }
        // their physics after the wrecks in the manager's list for the call: the game's own air ram throws them (readfix N8:
        // as many as the list has room for beside the blast's own new wrecks, the nearest first: wreck_slots.h
        // wreck_list_pick -- all of them in an ordinary blast)
        std::vector<std::uint32_t> phys_of;
        std::vector<float> dist;
        for (int i = 0; i < n; ++i) {
            const b3host::gaddr car = ptr(b3host::split::shadow_or_flat(kWorld + kRaceCarList, 4, 6, std::size_t(i)));
            if (!car || car == checker || load<std::uint8_t>(car + kCarCrashing) == 0) continue;
            if (!checker && human_car(car)) continue;
            const float dx = f32(car + kCarPos) - bx, dy = f32(car + kCarPos + 4u) - by, dz = f32(car + kCarPos + 8u) - bz;
            if (!(std::sqrt(dx * dx + dy * dy + dz * dz) < reach)) continue;
            const b3host::gaddr phys = ptr(kWorld + kRaceCarPhysics + kStride * load<std::uint8_t>(car + kCarIndex));
            if (!phys) continue;
            phys_of.push_back(std::uint32_t(phys));
            dist.push_back(dx * dx + dy * dy + dz * dz);
        }
        const std::vector<int> pick = wreck_list_pick(
            count, wreck_slots_detail::free_slots(kManager), wreck_slots_detail::traffic_in_reach(bx, by, bz, radius), dist);
        const int left_out = int(dist.size()) - int(pick.size());
        for (const int k : pick) {
            const b3host::gaddr slot = kManager + kListed + 4u * std::uint32_t(count + added);
            saved[added] = load<std::uint32_t>(slot);
            cars[added] = phys_of[std::size_t(k)];
            b3host::store<std::uint32_t>(slot, cars[added]);
            ++added;
        }
        if (added) b3host::store<std::int32_t>(kManager + kListedCount, count + added);
        if (left_out)
            std::printf("traffic_explosions: %d crashing race car%s in the blast not thrown (the wreck list's room with the blast's own wrecks)\n",
                        left_out, left_out == 1 ? "" : "s");
    }
    // 2: the game's blast on the wreck (the type-4 list emptied for it and put back)
    std::uint8_t list[4];
    for (std::uint32_t k = 0; k < 4; ++k) {
        list[k] = load<std::uint8_t>(kManager + kBoomList + k);
        b3host::store<std::uint8_t>(kManager + kBoomList + k, 0xFF);
    }
    const unsigned before = free_slots();
    traffic_boom_blast_flag() = true;
    b3host::call_guest<void>(kBlast, kManager, wreck, tier == BoomTier::kBig ? 1 : 0, tier == BoomTier::kBig ? 0 : 1);
    traffic_boom_blast_flag() = false;
    for (std::uint32_t k = 0; k < 4; ++k) b3host::store<std::uint8_t>(kManager + kBoomList + k, list[k]);
    wreck_slots_detail::wreck_list_take_out(kManager, cars, saved, added);   // the race cars out of the list again (wreck_slots.h)
    ++counts_.blasts;
    if (tier == BoomTier::kBig) ++counts_.big;
    const unsigned wrecked = before > free_slots() ? before - free_slots() : 0u;
    std::printf("traffic_explosions: a %s exploded (%s blast, %.0f m): %u vehicle%s wrecked, %d race car%s caught (%llu blasts so far)\n",
                checker ? "checked car" : "wreck", tier == BoomTier::kBig ? "big" : "small", double(radius), wrecked, wrecked == 1 ? "" : "s",
                caught, caught == 1 ? "" : "s", static_cast<unsigned long long>(counts_.blasts));
    std::fflush(stdout);
}

// func_001B2BA0(manager, vehicle, p2, p3): CRASHBREAKER TIERS for a human player's Crashbreaker (the car's own pair asked)
inline void TrafficExplosions::blast(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace traffic_boom_detail;
    using b3host::load;
    TrafficExplosions* p = instance();
    const unsigned w = p->word();
    const b3host::gaddr veh = ga(a.gpr[1].w[0]);
    if (!(w & kGameOptTiers) || traffic_boom_blast_flag() || a.gpr[2].w[0] != 0 || a.gpr[3].w[0] != 0 || !veh) { p->blast_(a, r); return; }
    const int kind = load<std::int8_t>(veh + kKind);
    const b3host::gaddr car = ptr(veh + kRaceCar);
    if (kind == 2 || kind >= 3 || !car || !human_car(car)) { p->blast_(a, r); return; }
    // (a test aid: $B3_TRAFFIC_BOOM_TIER_TEST=<n> vehicles added to the crash's count, so a scripted crash reaches a tier)
    static const int tier_test = [] { const char* e = std::getenv("B3_TRAFFIC_BOOM_TIER_TEST"); return e ? std::atoi(e) : 0; }();
    const int vehicles = load<std::int32_t>(car + kCarVehicles) + tier_test;
    const BoomTier t = breaker_tier(vehicles);
    const float own = b3host::call_guest<float>(kBlastRadius, load<std::uint64_t>(car + kCarBlastId));
    if (t == BoomTier::kNone || !(boom_radius(t) > own)) {
        std::printf("traffic_explosions: CRASHBREAKER TIERS: %d vehicle%s in the crash: the car's own blast (%.0f m)\n", vehicles,
                    vehicles == 1 ? "" : "s", double(own));
        p->blast_(a, r);
        return;
    }
    b3host::CallArgs b = a;
    b.gpr[2].w[0] = t == BoomTier::kBig ? 1u : 0u;
    b.gpr[2].w[1] = 0u;
    b.gpr[3].w[0] = t == BoomTier::kBig ? 0u : 1u;
    b.gpr[3].w[1] = 0u;
    ++p->counts_.tiers;
    std::printf("traffic_explosions: CRASHBREAKER TIERS: %d vehicles in the crash: the %s blast (%.0f m; the car's own %.0f m)\n", vehicles,
                t == BoomTier::kBig ? "biggest" : "bigger", double(boom_radius(t)), double(own));
    std::fflush(stdout);
    traffic_boom_tier_flag() = true;
    p->blast_(b, r);
    traffic_boom_tier_flag() = false;
}

}  // namespace b3native

#endif
