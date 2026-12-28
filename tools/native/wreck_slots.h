// wreck_slots.h -- wreckguard (2026-11-21): a bound for the game's 64 crashed-traffic slots.
//
// What the game has [C the generated units; decomp src/b3/_unclassified/B3PhysicsManager_001B41D0.cpp,
// src/nonmatching/UpdateActiveBodyList__17CB3PhysicsManagerFv.cpp, B3PhysicsManager_001BA280.cpp]:
// - CB3PhysicsManager (0x0055EF70) has 64 CB3TrafficPhysics slots for crashed traffic (+0x32D00, 0x2430 each, in use at
//   +0x210) and the list of those in use (+0xE6100, its count at +0xE620C; room for 67).
// - CrashTrafficBody (0x1B41D0) takes the first free slot with no bound: with all 64 in use it takes "slot" 64 (the
//   memory after them) and the list runs past its room into its own count -- a corrupt list, then a crash in the next
//   physics update (its loop over the list).
// - The game releases a wreck in UpdateActiveBodyList (0x1B7F30, PostEffectsUpdate's whole body) when its active body
//   (+0x70, 0x30 each, the count at +0x1CB70; +0 type 4, +1 the removal mark, +0xC the slot) is marked: the slot's
//   vtable +0x14 (its release), the slot out of the list (the last one moved into its place), the body extracted.
//   Wrecks near the players are kept, so a player stuck in Heavy traffic (SELECT OPTIONS' TRAFFIC) can see the slots fill.
// Ours: CrashTrafficBody with fewer free slots than it needs (one, and one more for each linked cab / trailer of the
// vehicle, +0x10C / +0x110) first releases a wreck as UpdateActiveBodyList would, at once -- one in none of this frame's
// colliding pairs (+0xE6210, 0x30 each, the count at +0xE9210: the collision loop may still reach those), at rest before
// moving, unlinked before linked, the farthest from the race cars --
// its release, its slot out of the list, a linked partner unlinked; its body set to type 8 (a body part: never collided
// nor updated) with no object and the removal mark, so UpdateActiveBodyList extracts it at the end of the frame. Below 64
// it does nothing. Not in the online game (its network table of wrecks is the game's to keep). B3NATIVE_WRECK_GUARD=0: off.
// fix161crash: a pile-up of Bumper to bumper KAMIKAZE traffic near the cars put all 64 wrecks in the frame's colliding
// pairs (160 of them), none could go, and the game's CrashTrafficBody took "slot 64" (the memory after the slots: the
// props at +0xC3900, prop 2's vtable cleared) -- the next physics update's prop loop called through 0. Now: (1) the safe
// point: once a crash has found too few slots, at the start of each physics update for a while (Update 0x1B8F00: the
// frame's pairs are made after it, from nothing) kHeadroom slots kept free the same way, which no pair can hold yet; (2) when CrashTrafficBody still
// finds none and every wreck is in a pair, one in no pair with the body being crashed (the pair being answered now, whose
// bodies its caller goes on using): the frame's other pairs with it see type 8 and do nothing (CollideAndRespondPair
// 0x1B7220 returns on it first) -- the 65th slot never taken.
#ifndef B3NATIVE_WRECK_SLOTS_H
#define B3NATIVE_WRECK_SLOTS_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"
#include "traffic_explosion_rules.h"   // readfix (N8): wreck_list_pick

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace b3native {

// The wreck to release (its index; -1: none may go): never one in this frame's colliding pairs (the collision loop is
// still to reach them), then the farthest from its nearest race car (away2: the squared distance), an unlinked one at
// rest before an unlinked moving one, before a linked one at rest, before a linked moving one.
struct WreckCandidate { float away2 = 0.0f; bool linked = false, moving = false, in_pair = false; };
// Which pairs keep a wreck where it is released (fix161crash): at the frame's start none (the frame's pairs are not made
// yet); in the frame any of its pairs (the collision loop still to reach them); as the last resort only a pair with the
// body being crashed (the one being answered now: its caller goes on using both bodies)
enum class ReleaseAt { kFrameStart, kInFrame, kLastResort };
inline bool wreck_kept(ReleaseAt at, bool in_any_pair, bool paired_with_crashing) {
    return at == ReleaseAt::kInFrame ? in_any_pair : at == ReleaseAt::kLastResort ? paired_with_crashing : false;
}
inline int wreck_to_release(const std::vector<WreckCandidate>& c) {
    int best = -1;
    for (int pass = 0; pass < 4 && best < 0; ++pass)
        for (std::size_t i = 0; i < c.size(); ++i) {
            if (c[i].in_pair || c[i].linked != (pass >= 2) || c[i].moving != (pass % 2 == 1)) continue;
            if (best < 0 || c[i].away2 > c[std::size_t(best)].away2) best = int(i);
        }
    return best;
}

class WreckSlots {
public:
    static bool requested() {
        const char* e = std::getenv("B3NATIVE_WRECK_GUARD");
        return !(e && e[0] == '0' && !e[1]);
    }
    bool install(HookTable& hooks);
    std::uint64_t released() const { return released_; }

private:
    using Entry = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static WreckSlots*& instance() { static WreckSlots* p = nullptr; return p; }
    static void crash_traffic(const b3host::CallArgs& a, b3host::CallResult& r);
    static void physics_update(const b3host::CallArgs& a, b3host::CallResult& r);
    bool release_one(b3host::gaddr mgr, ReleaseAt at, b3host::gaddr crashing = 0);
    Entry crash_traffic_ = nullptr, physics_update_ = nullptr;
    std::uint64_t released_ = 0;
    unsigned pressed_ = 0;   // physics updates still to keep slots free in (kPressed since a crash last found too few)
};

namespace wreck_slots_detail {
constexpr b3host::gaddr kCrashTrafficBody = 0x001B41D0u, kOnline = 0x01E65499u;   // [C UpdateActiveBodyList] D_01E65499
constexpr b3host::gaddr kPhysicsUpdate = 0x001B8F00u;   // CB3PhysicsManager::Update (fix161crash: the safe point)
constexpr unsigned kHeadroom = 8;                       // slots kept free at the frame's start (a pile-up's crashes in one frame)
constexpr unsigned kPressed = 600;                      // ... for this many updates after a crash found too few: until then nothing changes below 64
constexpr std::uint32_t kBodies = 0x70u, kBodyCount = 0x1CB70u, kSlots = 0x32D00u, kSlotBytes = 0x2430u, kSlotCount = 64u;
constexpr std::uint32_t kList = 0xE6100u, kListCount = 0xE620Cu, kMaxBodies = (kBodyCount - kBodies) / 0x30u;
constexpr std::uint32_t kPairs = 0xE6210u, kPairCount = 0xE9210u, kPairBytes = 0x30u, kMaxPairs = 256u;   // this frame's pairs
constexpr std::uint32_t kSpeed = 0xBCu;   // the physics' speed (velocity +0xB0's w)
constexpr float kAtRest = 1.0f;           // m/s
constexpr std::uint32_t kInUse = 0x210u, kMatrix = 0x204u, kLinked = 0x2424u, kTowed = 0x2428u, kRelease = 0x14u;   // (vtable +0x14)
constexpr std::uint32_t kCab = 0x10Cu, kTrailer = 0x110u;   // a traffic vehicle's linked vehicles [C CrashTrafficBody]
inline b3host::gaddr ga(std::uint32_t v) { return v & 0x01FFFFFFu; }
inline unsigned free_slots(b3host::gaddr mgr) {
    unsigned n = 0;
    for (unsigned i = 0; i < kSlotCount; ++i) n += b3host::load<std::uint8_t>(mgr + kSlots + i * kSlotBytes + kInUse) == 0;
    return n;
}
// readfix (R16, N8): the manager's list of wrecks (+0xE6100, 67 entries; its count +0xE620C is the word after them) for a
// blast that puts crashing race cars in it (CRASHBREAKER IN EVERY MODE Full, BLAST CATCHES RIVALS: the game's own air
// ram throws what the list holds). After the blast the list holds the wrecks listed now, the race cars put in and the
// blast's new wrecks: the traffic it crashes (func_001B2BA0: every active traffic vehicle not crashed yet within its
// radius, a linked cab / trailer with it), never more than the slots free (with none free the guard above releases a
// wreck for each, out of the list). So the race cars put in: as many as keep that sum within the 67 -- all of them in an
// ordinary blast -- the nearest first when they do not all fit, in their own order in the list.
constexpr std::uint32_t kWreckList = 0xE6100u, kWreckListCount = 0xE620Cu;   // (kWreckListMax, wreck_list_pick: traffic_explosion_rules.h)
// The traffic a blast at (x, y, z) of `radius` m can crash (wreck_list_pick's): the pool's active vehicles not crashed
// (the world +0x175B0, 254 of 0x180 bytes: +0xA0 the position, +0x174 bit 0 active, bit 1 crashed) a little inside
// it, each with its linked cab / trailer (+0x10C / +0x110) -- an upper bound
inline unsigned traffic_in_reach(float x, float y, float z, float radius) {
    constexpr b3host::gaddr kPool = 0x00522660u + 0x175B0u;
    unsigned n = 0;
    const float r = radius + 1.0f;
    for (unsigned i = 0; i < 254u; ++i) {
        const b3host::gaddr tv = kPool + i * 0x180u;
        if ((b3host::load<std::uint8_t>(tv + 0x174u) & 3u) != 1u) continue;
        const float dx = b3host::load<float>(tv + 0xA0u) - x, dy = b3host::load<float>(tv + 0xA4u) - y, dz = b3host::load<float>(tv + 0xA8u) - z;
        if (!(dx * dx + dy * dy + dz * dz < r * r)) continue;
        n += 1u + (b3host::load<std::uint32_t>(tv + kCab) != 0) + (b3host::load<std::uint32_t>(tv + kTrailer) != 0);
    }
    return n;
}
// After the blast: the race cars put in (`cars`, `added` of them) out of the list again wherever they are now (the blast's
// crashes add wrecks after them; a wreck released meanwhile moves the last entry into its place), the rest kept in order,
// and what was past the list before (`saved`) put back
inline void wreck_list_take_out(b3host::gaddr mgr, const std::uint32_t* cars, const std::uint32_t* saved, std::int32_t added) {
    if (added <= 0) return;
    const std::int32_t total = b3host::load<std::int32_t>(mgr + kWreckListCount);
    std::int32_t out = 0;
    for (std::int32_t k = 0; k < total && k < std::int32_t(kWreckListMax); ++k) {
        const std::uint32_t v = b3host::load<std::uint32_t>(mgr + kWreckList + 4u * std::uint32_t(k));
        if (std::find(cars, cars + added, v) != cars + added) continue;
        b3host::store<std::uint32_t>(mgr + kWreckList + 4u * std::uint32_t(out++), v);
    }
    b3host::store<std::int32_t>(mgr + kWreckListCount, out);
    for (std::int32_t k = 0; k < added && out + k < std::int32_t(kWreckListMax); ++k)
        b3host::store<std::uint32_t>(mgr + kWreckList + 4u * std::uint32_t(out + k), saved[k]);
}
}  // namespace wreck_slots_detail

inline bool WreckSlots::install(HookTable& hooks) {
    using namespace wreck_slots_detail;
    if (!hooks.has_row(kCrashTrafficBody)) {
        std::fprintf(stderr, "wreck_slots: %08X is not native: no wreck slot guard\n", kCrashTrafficBody);
        return false;
    }
    std::string error;
    std::vector<Hook> set = {{kCrashTrafficBody, HookLayer::kPort, &crash_traffic, &crash_traffic_}};
    if (hooks.has_row(kPhysicsUpdate)) set.push_back({kPhysicsUpdate, HookLayer::kPort, &physics_update, &physics_update_});
    if (!hooks.install("port:wreck_slots", set, &error)) {
        std::fprintf(stderr, "wreck_slots: %s: no wreck slot guard\n", error.c_str());
        return false;
    }
    instance() = this;
    return true;
}

// One wreck released as UpdateActiveBodyList releases one, its body left for it to extract; `at`: which pairs keep one
// (wreck_kept), `crashing`: the body being crashed (the last resort)
inline bool WreckSlots::release_one(b3host::gaddr mgr, ReleaseAt at, b3host::gaddr crashing) {
    using namespace wreck_slots_detail;
    const unsigned n = b3host::load<std::uint32_t>(mgr + kBodyCount);
    struct Pos { float x, z; };
    std::vector<Pos> players;
    for (unsigned i = 0; i < n && i < kMaxBodies; ++i) {
        const b3host::gaddr b = mgr + kBodies + i * 0x30u;
        if (b3host::load<std::int8_t>(b) < 0 || b3host::load<std::int8_t>(b) > 2) continue;   // the race cars
        const b3host::gaddr m = ga(b3host::load<std::uint32_t>(ga(b3host::load<std::uint32_t>(b + 0xCu)) + kMatrix));
        if (m) players.push_back({b3host::load<float>(m + 0x30u), b3host::load<float>(m + 0x38u)});
    }
    std::vector<b3host::gaddr> paired, with_crashing;   // the bodies in this frame's colliding pairs; those paired with `crashing`
    if (at != ReleaseAt::kFrameStart)
        for (unsigned i = 0, np = b3host::load<std::uint32_t>(mgr + kPairCount); i < np && i < kMaxPairs; ++i) {
            const b3host::gaddr x = ga(b3host::load<std::uint32_t>(mgr + kPairs + i * kPairBytes + 0x24u));
            const b3host::gaddr y = ga(b3host::load<std::uint32_t>(mgr + kPairs + i * kPairBytes + 0x28u));
            paired.push_back(x);
            paired.push_back(y);
            if (crashing && x == crashing) with_crashing.push_back(y);
            if (crashing && y == crashing) with_crashing.push_back(x);
        }
    std::vector<WreckCandidate> c;
    std::vector<b3host::gaddr> bodies;
    for (unsigned i = 0; i < n && i < kMaxBodies; ++i) {
        const b3host::gaddr b = mgr + kBodies + i * 0x30u;
        if (b3host::load<std::int8_t>(b) != 4 || b3host::load<std::uint8_t>(b + 1u) != 0) continue;
        const b3host::gaddr w = ga(b3host::load<std::uint32_t>(b + 0xCu));
        if (w < mgr + kSlots || w >= mgr + kSlots + kSlotCount * kSlotBytes) continue;
        const b3host::gaddr m = ga(b3host::load<std::uint32_t>(w + kMatrix));
        float away2 = 0.0f;
        if (m) {
            away2 = 3.0e38f;
            for (const Pos& p : players) {
                const float dx = b3host::load<float>(m + 0x30u) - p.x, dz = b3host::load<float>(m + 0x38u) - p.z;
                away2 = std::min(away2, dx * dx + dz * dz);
            }
        }
        c.push_back({away2, b3host::load<std::uint32_t>(w + kLinked) != 0, std::fabs(b3host::load<float>(w + kSpeed)) > kAtRest,
                     wreck_kept(at, std::find(paired.begin(), paired.end(), b) != paired.end(),
                                std::find(with_crashing.begin(), with_crashing.end(), b) != with_crashing.end())});
        bodies.push_back(b);
    }
    const int k = wreck_to_release(c);
    if (k < 0) return false;
    const b3host::gaddr b = bodies[std::size_t(k)], w = ga(b3host::load<std::uint32_t>(b + 0xCu));
    const unsigned before = free_slots(mgr);
    b3host::call_guest<void>(ga(b3host::load<std::uint32_t>(ga(b3host::load<std::uint32_t>(w)) + kRelease)), w);
    if (free_slots(mgr) <= before) std::printf("wreck_slots: wreck %08X released but its slot still reads in use\n", w);
    const std::int32_t count = b3host::load<std::int32_t>(mgr + kListCount);
    for (std::int32_t j = 0; j < count && j < 67; ++j)
        if (ga(b3host::load<std::uint32_t>(mgr + kList + 4u * unsigned(j))) == w) {
            b3host::store<std::uint32_t>(mgr + kList + 4u * unsigned(j), b3host::load<std::uint32_t>(mgr + kList + 4u * unsigned(count - 1)));
            b3host::store<std::int32_t>(mgr + kListCount, count - 1);
            break;
        }
    if (const b3host::gaddr partner = ga(b3host::load<std::uint32_t>(w + kLinked))) {
        // unhitched as the game unhitches (func_00250160: `sb $zero, 0x2428` with the links): a trailer whose cab is
        // released must not keep +0x2428 (towed) with no cab, or its next update reads the cab through a null pointer
        b3host::store<std::uint8_t>(partner + kTowed, 0);
        b3host::store<std::uint32_t>(partner + kLinked, 0);
        b3host::store<std::uint32_t>(w + kLinked, 0);
    }
    b3host::store<std::int8_t>(b, 8);
    b3host::store<std::uint8_t>(b + 1u, 1);
    b3host::store<std::uint32_t>(b + 0xCu, 0);
    ++released_;
    std::printf("wreck_slots: %s: wreck %08X released (%.0f m from the nearest race car; %llu so far)\n",
                at == ReleaseAt::kFrameStart ? "crashed-traffic slots nearly all in use, at the frame's start"
                : at == ReleaseAt::kInFrame ? "all crashed-traffic slots in use"
                                            : "all crashed-traffic slots in use and every wreck in a collision: one in none with the car crashing",
                w, double(std::sqrt(c[std::size_t(k)].away2 < 1e30f ? c[std::size_t(k)].away2 : 0.0f)),
                static_cast<unsigned long long>(released_));
    std::fflush(stdout);
    return true;
}

// CrashTrafficBody(manager, body, ...): enough free slots for the vehicle and its linked ones first
inline void WreckSlots::crash_traffic(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace wreck_slots_detail;
    WreckSlots* p = instance();
    const b3host::gaddr mgr = ga(a.gpr[0].w[0]), body = ga(a.gpr[1].w[0]);
    if (mgr && body && b3host::load<std::uint8_t>(kOnline) == 0) {
        const b3host::gaddr veh = ga(b3host::load<std::uint32_t>(body + 0xCu));
        unsigned need = 1;
        if (veh && b3host::load<std::int8_t>(body) == 3)
            need += (b3host::load<std::uint32_t>(veh + kCab) != 0) + (b3host::load<std::uint32_t>(veh + kTrailer) != 0);
        if (free_slots(mgr) < need) p->pressed_ = kPressed;
        for (int tries = 0; tries < 3 && free_slots(mgr) < need; ++tries)
            if (!p->release_one(mgr, ReleaseAt::kInFrame)) break;
        for (int tries = 0; tries < 3 && free_slots(mgr) < need; ++tries)   // (fix161crash: never the 65th slot)
            if (!p->release_one(mgr, ReleaseAt::kLastResort, body)) break;
        if (free_slots(mgr) < need)
            std::printf("wreck_slots: no crashed-traffic slot could be freed for wreck body %08X (%u free of %u)\n", body, free_slots(mgr), need);
    }
    p->crash_traffic_(a, r);
}

// CB3PhysicsManager::Update(manager, dt): at its start (the frame's pairs not made yet), kHeadroom slots kept free while
// the slots are under pressure (a crash found too few in the last kPressed updates): a race or a Crash event that never
// fills the 64 keeps every wreck the game keeps
inline void WreckSlots::physics_update(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace wreck_slots_detail;
    WreckSlots* p = instance();
    const b3host::gaddr mgr = ga(a.gpr[0].w[0]);
    if (mgr && p->pressed_ && b3host::load<std::uint8_t>(kOnline) == 0) {
        --p->pressed_;
        for (unsigned tries = 0; tries < kHeadroom && free_slots(mgr) < kHeadroom; ++tries)
            if (!p->release_one(mgr, ReleaseAt::kFrameStart)) break;
    }
    p->physics_update_(a, r);
}

}  // namespace b3native

#endif
