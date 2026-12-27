// lane_null_road.h -- the AI's lane walk past a lane's end: a linked lane with no road struct counts as not drivable.
//
// The game's bug [C retail 0x146F20]: CB3AILane::UpdateDrivableSegmentIndex(seg, d) stores the new segment only while
// it stays on its own lane (in range, or a looping lane); when the step leaves the lane's end and it moves to a linked
// lane (segment links +4 / +5, their segments +6 / +8), it returns that lane but leaves *seg as it was. Its only caller,
// CB3AILane::WalkDrivableLanesToFindPosition (0x1461D0, called by CB3AICar::UpdateOutOfRange 0x1423E0 for an AI car
// far from the player), then goes on with the new lane and the old segment: past the end of a shorter lane's segment
// records, where the bytes read are whatever lies after them, and a link id read there can name a lane slot that holds
// no lane (world +0x2C + 8 id: +4 the road struct, 0). The drivable test on that lane (LaneIsDriveable: the road
// struct's segment record +8 [seg] +3 & 7 != 5) then reads through a null pointer. On the PS2 that is a read of the
// console's kernel memory at address 8 (not the game's data; nothing in the game sets it). The generated functions
// turn the null road struct into a null host pointer, so the port stopped there with signal 11 (an Eliminator on
// EU/P2_V1 with the player far behind: lane 38's last segment, 1691, carried onto lane 10, 539 segments long).
//
// The link id read there is a byte from past a lane's records, so it can name any of the 255 slots, and a slot past the
// world's real lanes holds whatever the world keeps there: its "road struct" word may be 0, or any other value.
//
// What the PS2 does there is not knowable from the game: LaneIsDriveable(seg, 1) on a null road struct loads the word at
// address 8 as the records' base B (the kernel's first exception vector, which the console's BIOS writes; no copy of it
// is used here), then the byte at B + 10 seg + 3: not drivable when its low 3 bits are 5, else drivable (the loop's other
// reads, +0xC / +0xE, cannot change the answer for n = 1). Every instruction word but a few of MIPS's SPECIAL group has
// opcode bits at the top, so B is then 0x04000000 or more: past the 32 MB of RAM, where the PS2 either stops with an
// exception (an address its TLB does not map) or reads a hardware register (0x10000000..). Only a zero word (a nop) or
// a small SPECIAL word keeps the read in RAM, and then it reads a kernel byte that decides the answer either way. A
// garbage, non-zero road struct is the same: outside RAM (or misaligned) the PS2 faults; inside, its words are not a
// lane's.
//
// The rule (port layer, a choice: the outcome that keeps the car on a real lane): a lane slot whose road struct is not
// a lane's -- null, outside the game's RAM (below 1 MB, the kernel's, or past 32 MB), misaligned, or with its point or
// record arrays outside the game's RAM -- is not drivable, as a link with no lane (id 255) is not; so is a lane whose
// segment record for the asked segment lies outside the game's RAM. Deterministic (game memory only: the same on every
// PC, in replays and in two-player). That is the only change: every other read is the game's, in the same order, the
// walk-off-the-end bug included (the old segment on the new lane), so a car's results are the original's wherever the
// original's reads are of the game's own memory. Three functions:
//   - UpdateDrivableSegmentIndex 0x146F20 (only the walk calls it): when its linked-lane step would test a lane slot the
//     rule covers, the step decided by the rule (the function has no calls); else the game's function, untouched.
//   - WalkDrivableLanesToFindPosition 0x1461D0 (only UpdateOutOfRange calls it): the walk itself, as the generated one
//     (the same IsInSegment 0x148440 / UpdateDrivableSegmentIndex calls in the same order, its inlined linked-lane
//     steps with the rule); the walk's own static cost is still reported by the dispatch.
//   - LaneIsDriveable(id, seg, n) 0x148CA0: an id the rule covers, with n > 0, is not drivable (what UpdateOutOfRange
//     asks next, with the link ids of the walk's last segment); every other call: the game's function.
// The log: one line the first time the rule decides in a race (a race: the player's race time went back), with the lane.
// B3NATIVE_LANE_NULL_ROAD=0: off (the crash comes back; like every switch here, read only with native_play --strict). Checks only: B3NATIVE_LANE_NULL_ROAD_LOG=1, a line every 500
// walks; B3NATIVE_LANE_SCAN=1, at each new track's first race tick a scan of every lane slot and of every lane end
// (the slots the bug can reach from there, and which of them the rule covers), and the guest's low memory (0..0x200).
#ifndef B3NATIVE_LANE_NULL_ROAD_H
#define B3NATIVE_LANE_NULL_ROAD_H

#include "b3/GtMathPs2.h"
#include "b3host/call.h"
#include "b3host/ps2f.h"
#include "b3host/host.h"
#include "hook_table.h"
#include "lane_compare.h"

#include <bit>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace b3native {

class LaneNullRoad {
public:
    // The switches (B3NATIVE_LANE_NULL_ROAD=0, _SKIP, _LOG, B3NATIVE_LANE_SCAN) are read only in a check run (native_play
    // --strict): a player's game always has the fix and nothing else, so two online players cannot differ. Called once,
    // before install and before the first game call.
    static void configure(bool check_run) {
        checks_ = check_run;
        const char* e = check_run ? std::getenv("B3NATIVE_LANE_NULL_ROAD") : nullptr;
        on_ = !(e && e[0] == '0' && e[1] == 0);
    }
    static bool requested() { return on_; }
    bool install(HookTable& hooks) {
        for (gaddr a : {kUpdateSegment, kWalk, kDriveableId, kSegmentIndex, 0x00146880u, 0x00146C20u, 0x00148140u,
                        0x00146DB0u, 0x00143860u, 0x00150460u, 0x00141D60u, 0x0014D420u, 0x0014CA20u, kFindNoGo,
                        kIncrementSegment, kStepForward})
            if (!hooks.has_row(a)) return false;
        std::string error;
        std::vector<Hook> specs = {{kUpdateSegment, HookLayer::kPort, &update_entry, &update_next_},
                                   {kWalk, HookLayer::kPort, &walk_entry, nullptr},
                                   {kSegmentIndex, HookLayer::kPort, &segment_index_entry, &segment_index_next_},
                                   {0x00146880u, HookLayer::kPort, &side_position_entry, &side_position_next_},
                                   {0x00146C20u, HookLayer::kPort, &side_lane_entry, &side_lane_next_},
                                   {0x00148140u, HookLayer::kPort, &total_width_entry, &total_width_next_},
                                   {0x00146DB0u, HookLayer::kPort, &connected_entry, &connected_next_},
                                   {0x00143860u, HookLayer::kPort, &reset_left_entry, &reset_left_next_},
                                   {0x00150460u, HookLayer::kPort, &reset_right_entry, &reset_right_next_},
                                   {0x00141D60u, HookLayer::kPort, &reset_slice_entry, &reset_slice_next_},
                                   {0x0014D420u, HookLayer::kPort, &target_update_entry, &target_update_next_},
                                   {0x0014CA20u, HookLayer::kPort, &target_segment_entry, &target_segment_next_},
                                   {kFindNoGo, HookLayer::kPort, &find_no_go_entry, &find_no_go_next_},
                                   {kIncrementSegment, HookLayer::kPort, &increment_entry, &increment_next_},
                                   {kStepForward, HookLayer::kPort, &step_forward_entry, nullptr},
                                   {kDriveableId, HookLayer::kPort, &driveable_entry, &driveable_next_}};
        // checks only: B3NATIVE_LANE_NULL_ROAD_SKIP=<hex>,<hex>...: those hooks left out (to see what each one changes)
        if (const char* e = checks_ ? std::getenv("B3NATIVE_LANE_NULL_ROAD_SKIP") : nullptr; e && *e) {
            std::vector<Hook> kept;
            for (const Hook& h : specs) {
                char want[16];
                std::snprintf(want, sizeof want, "%X", h.address);
                bool skip = false;
                for (const char* q = e; *q;) {
                    char* end = nullptr;
                    const unsigned long a = std::strtoul(q, &end, 16);
                    if (end == q) break;
                    if (a == h.address) skip = true;
                    q = *end == ',' ? end + 1 : end;
                }
                if (!skip) kept.push_back(h);
            }
            std::printf("lane_null_road: checks: %zu of %zu hooks left out\n", specs.size() - kept.size(), specs.size());
            specs.swap(kept);
        }
        if (lane_compare::on() && hooks.has_row(0x00151450u))   // (checks: the reset loops' compare)
            specs.push_back({0x00151450u, HookLayer::kPort, &reset_point_entry, &reset_point_next_});
        if (!hooks.install("port:lane_null_road", specs, &error)) {
            std::fprintf(stderr, "lane_null_road: %s\n", error.c_str());
            return false;
        }
        return true;
    }
    static std::uint64_t ruled() { return ruled_; }

private:
    using gaddr = b3host::gaddr;
    static constexpr gaddr kUpdateSegment = 0x00146F20u;   // CB3AILane::UpdateDrivableSegmentIndex(u16*, signed char)
    static constexpr gaddr kWalk = 0x001461D0u;            // CB3AILane::WalkDrivableLanesToFindPosition(u16*, CGtV3d)
    static constexpr gaddr kSegmentIndex = 0x00147180u;    // CB3AILane::UpdateSegmentIndex(u16*, signed char)
    static constexpr gaddr kPlainWalk = 0x00146540u;       // CB3AILane::WalkLanesToFindPosition(u16*, CGtV3d)
    static constexpr gaddr kDriveableId = 0x00148CA0u;     // CB3AILane::LaneIsDriveable(u8, u16, u16)
    static constexpr gaddr kIsInSegment = 0x00148440u;     // CB3AILane::IsInSegment(CGtV3d, u16) const
    static constexpr gaddr kLanes = 0x00522660u + 0x2Cu;   // the world's lanes, 8 bytes each (+4 the road struct)

    static constexpr gaddr kPlayerScore = 0x00522660u + 0x12AD50u + 0x10C0u;   // the player's race car's CB3Score (+0xC race time)
    static constexpr gaddr kPoints = 0x0064D354u;          // the lane points (16 bytes each)
    static constexpr gaddr kGameLow = 0x00100000u;         // below: the PS2 kernel's memory, not the game's

    static inline b3native::HookEntry update_next_ = nullptr;
    static inline b3native::HookEntry driveable_next_ = nullptr;
    static inline b3native::HookEntry segment_index_next_ = nullptr;
    static inline std::uint64_t ruled_ = 0;
    static inline std::uint64_t walks_ = 0;
    static bool walk_log() {
        static const bool on = [] { const char* e = checks_ ? std::getenv("B3NATIVE_LANE_NULL_ROAD_LOG") : nullptr; return e && e[0] == '1'; }();
        return on;
    }

    static gaddr road(gaddr lane) { return b3host::load<std::uint32_t>(lane + 4u); }
    // `len` bytes at a in the game's RAM (main RAM or a mirror of it, from 1 MB)
    static bool in_ram(gaddr a, std::uint32_t len) {
        const b3host::Decoded d = b3host::decode(a, len);
        return d.region == b3host::Region::MainRam && d.offset >= kGameLow;
    }
    // why a road struct word is not a lane's (null: it is one)
    static const char* not_a_road(gaddr r) {
        if (r == 0) return "no road";
        if ((r & 3u) != 0 || !in_ram(r, 16)) return "road outside RAM";
        const gaddr pts = b3host::load<std::uint32_t>(r), recs = b3host::load<std::uint32_t>(r + 8u);
        if ((pts & 1u) != 0 || !in_ram(pts, 4) || (recs & 1u) != 0 || !in_ram(recs, 10)) return "its arrays outside RAM";
        return nullptr;
    }
    // why lane slot `next` is not drivable by the rule at segment `seg` (null: the game's own test decides)
    static const char* ruled_out(gaddr next, std::uint16_t seg) {
        const gaddr r = road(next);
        if (const char* why = not_a_road(r)) return why;
        if (!in_ram(record(r, seg), 10)) return "its record outside RAM";
        return nullptr;
    }
    // a lane's segment record (10 bytes: +3 its kind & 7, 5 not drivable; +4 / +5 the link ids; +6 / +8 their segments)
    static gaddr record(gaddr road_struct, std::uint16_t seg) { return b3host::load<std::uint32_t>(road_struct + 8u) + 10u * seg; }

    // the first time the rule decides in a race (a race: the player's race time went back since the last decision)
    static inline bool noted_ = false;
    static inline std::uint32_t note_time_ = 0;
    static void note(const char* where, int lane, unsigned seg, unsigned id, const char* why) {
        ++ruled_;
        const std::uint32_t tb = b3host::load<std::uint32_t>(kPlayerScore + 0xCu);
        float t;
        std::memcpy(&t, &tb, 4);
        float last;
        std::memcpy(&last, &note_time_, 4);
        if (!noted_ || t < last) {
            noted_ = true;
            std::printf("lane_null_road: %s: lane %d segment %u, lane slot %u: %s: not drivable (first this race, race time %.2f s; %llu so far)\n",
                        where, lane, seg, id, why, double(t), static_cast<unsigned long long>(ruled_));
            std::fflush(stdout);
        }
        note_time_ = tb;
    }
    static int lane_index(gaddr lane) { return int((lane - kLanes) / 8u); }
    // CB3AILane::FindConnectedDrivableLane's inline step (0x146DB0 / 0x146F20 inl1): the lane linked by `type` at
    // segment s, if it is drivable at its segment: s becomes that segment. `ruled` is set when the rule decided.
    static gaddr linked_drivable(gaddr lane, std::uint16_t& s, int type, bool& ruled, const char* where) {
        const gaddr rec = record(road(lane), s);
        if (!in_ram(rec, 10)) {   // a real lane's record for a segment far past its end, outside RAM: no link there
            ruled = true;
            note(where, lane_index(lane), s, 255, "its own record outside RAM");
            return 0;
        }
        const std::uint8_t id = b3host::load<std::uint8_t>(rec + 4u + gaddr(type));
        if (id == 255u) return 0;
        const std::uint16_t cur = b3host::load<std::uint16_t>(rec + 6u + 2u * gaddr(type));
        const gaddr next = kLanes + 8u * id;
        if (const char* why = ruled_out(next, cur)) {
            ruled = true;
            note(where, lane_index(lane), s, id, why);
            return 0;
        }
        const gaddr r = road(next);
        // LaneIsDriveable(cur, 1), inlined: the record's kind, then the segment count (and the looping flag) its loop reads
        if ((b3host::load<std::uint8_t>(record(r, cur) + 3u) & 7u) == 5u) return 0;
        if (std::uint16_t(cur + 1u) >= b3host::load<std::uint16_t>(r + 0xCu)) (void)b3host::load<std::uint8_t>(r + 0xEu);
        s = cur;
        return next;
    }

    // the plain walk's link step (0x146540's two inlined side steps, 0x147180 inl1): the lane linked by `type` at segment
    // s, no drivable test; s becomes the linked segment. A slot that is not a lane counts as link 255 (`ruled` set).
    static gaddr linked_plain(gaddr lane, std::uint16_t& s, int type, bool& ruled, const char* where) {
        const gaddr rec = record(road(lane), s);
        if (!in_ram(rec, 10)) {   // (as linked_drivable)
            ruled = true;
            note(where, lane_index(lane), s, 255, "its own record outside RAM");
            return 0;
        }
        const std::uint8_t id = b3host::load<std::uint8_t>(rec + 4u + gaddr(type));
        if (id == 255u) return 0;
        const gaddr next = kLanes + 8u * id;
        if (const char* why = not_a_road(road(next))) {
            ruled = true;
            note(where, lane_index(lane), s, id, why);
            return 0;
        }
        s = b3host::load<std::uint16_t>(rec + 6u + 2u * gaddr(type));
        return next;
    }

    static void set_ret(b3host::CallResult& r, std::uint32_t v) { r.v0 = {}; r.v0.w[0] = v; }

    // 0x147180 (this, u16* seg, signed char d): as 0x146F20 without the drivable test
    static void segment_index_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        const gaddr lane = c.gpr[0].w[0], segp = c.gpr[1].w[0];
        const int d = static_cast<signed char>(c.gpr[2].w[0] & 0xFFu);
        const std::uint16_t s = b3host::load<std::uint16_t>(segp);
        const int n = s + d;
        const gaddr rd = road(lane);
        if ((n >= 0 && n < b3host::load<std::uint16_t>(rd + 0xCu)) || b3host::load<std::uint8_t>(rd + 0xEu) != 0) {
            segment_index_next_(c, r);
            return;
        }
        bool ruled = false;
        std::uint16_t v0 = s;
        gaddr out = linked_plain(lane, v0, 0, ruled, "UpdateSegmentIndex");
        if (!out) out = linked_plain(lane, v0, 1, ruled, "UpdateSegmentIndex");
        if (lane_compare::on()) lane_compare::count(lane_compare::kUpdateSeg, ruled);
        if (!ruled) {
            segment_index_next_(c, r);
            if (lane_compare::on())   // (checks: the step's answer: the lane, the segment kept)
                lane_compare::compared(lane_compare::kUpdateSeg, r.v0.w[0] == out && b3host::load<std::uint16_t>(segp) == s, "the link step");
            return;
        }
        set_ret(r, out);   // *seg left as it was (the game's)
    }

    // 0x146F20 (this, u16* seg, signed char d)
    static void update_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        const gaddr lane = c.gpr[0].w[0], segp = c.gpr[1].w[0];
        const int d = static_cast<signed char>(c.gpr[2].w[0] & 0xFFu);
        const std::uint16_t s = b3host::load<std::uint16_t>(segp);
        const int n = s + d;
        const gaddr rd = road(lane);
        if ((n >= 0 && n < b3host::load<std::uint16_t>(rd + 0xCu)) || b3host::load<std::uint8_t>(rd + 0xEu) != 0) {
            update_next_(c, r);
            return;
        }
        bool ruled = false;
        std::uint16_t v0 = s;
        gaddr out = linked_drivable(lane, v0, 0, ruled, "UpdateDrivableSegmentIndex");
        if (!out) out = linked_drivable(lane, v0, 1, ruled, "UpdateDrivableSegmentIndex");
        if (lane_compare::on()) lane_compare::count(lane_compare::kUpdateDrivableSeg, ruled);
        if (!ruled) {
            update_next_(c, r);   // the game's function: its answer is the one just worked out
            if (lane_compare::on())
                lane_compare::compared(lane_compare::kUpdateDrivableSeg, r.v0.w[0] == out && b3host::load<std::uint16_t>(segp) == s,
                                       "the drivable link step");
            return;
        }
        set_ret(r, out);   // *seg left as it was (the game's)
    }

    // 0x1461D0 / 0x146540 (this, u16* seg, CGtV3d pos: its address, as MWCC passes a struct copy): the two walks are the
    // same loop; the drivable one steps with 0x146F20 and tests a side link's lane, the plain one with 0x147180 and not
    static void walk_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        using GtMathPs2::CGtV3d;
        set_ret(r, walk_host(b3host::host_pointer_checked(c.gpr[0].w[0], 8),
                             static_cast<std::uint16_t*>(b3host::host_pointer_checked(c.gpr[1].w[0], 2)),
                             *static_cast<const CGtV3d*>(b3host::host_pointer_checked(c.gpr[2].w[0], 16)), false));
    }

public:
    // The fix on (configure)
    static bool on() { return on_; }
    static inline bool on_ = true, checks_ = false;
    // The calls as the generated walks make them (guest_fn with host pointers: IsInSegment direct; the step with the
    // host local's address, through the ABI and a bounce window that leaves no bytes behind), so the guest stack is
    // left as the generated walk leaves it: its one guest local is the position's copy. `seg` may be the caller's host
    // local (a direct call) or guest memory. Returns the lane reached (guest address).
    using IsInSegmentFn = int(const void*, const void*, unsigned short);
    using StepFn = void*(void*, unsigned short*, signed char);
    static gaddr walk_host(const void* self, std::uint16_t* seg, const GtMathPs2::CGtV3d& pos, bool plain) {
        if (!lane_compare::on()) return walk_impl(self, seg, pos, plain);
        // (checks: the generated walk on a copy of the segment, where the rule did not act)
        const std::uint16_t s0 = *seg;
        const std::uint64_t r0 = ruled_;
        const gaddr mine = walk_impl(self, seg, pos, plain);
        const bool ruled = ruled_ != r0;
        const lane_compare::Id id = plain ? lane_compare::kPlainWalk : lane_compare::kDrivableWalk;
        lane_compare::count(id, ruled);
        if (const auto gen = plain ? lane_compare::g_generated_plain_walk : lane_compare::g_generated_drivable_walk; !ruled && gen) {
            std::uint16_t gs = s0;
            const void* g = gen(self, &gs, &pos);
            const gaddr gl = g ? b3host::guest_address(g) : 0;
            char d[160];
            std::snprintf(d, sizeof d, "from lane %d seg %u: the port's lane %d seg %u, the game's lane %d seg %u",
                          lane_index(b3host::guest_address(self)), s0, lane_index(mine), *seg, lane_index(gl), gs);
            lane_compare::compared(id, gl == mine && gs == *seg, d);
        }
        return mine;
    }
    static gaddr walk_impl(const void* self, std::uint16_t* seg, const GtMathPs2::CGtV3d& pos, bool plain) {
        using GtMathPs2::CGtV3d;
        const char* where = plain ? "WalkLanesToFindPosition" : "WalkDrivableLanesToFindPosition";
        gaddr lane = b3host::guest_address(self);
        b3host::GuestLocal<CGtV3d> p(b3host::copy_init, pos);
        const void* pp = &*p;
        std::uint16_t cur = *seg;
        int last = 16;
        int count = 0;
        std::uint16_t local = cur;
        auto host = [](gaddr a) { return b3host::host_pointer_checked(a, 8); };
        auto in_segment = [&](gaddr l, std::uint16_t s) {
            return b3host::guest_fn<IsInSegmentFn, kIsInSegment>::call(host(l), pp, s);
        };
        auto step_to = [&](gaddr l, signed char d) -> gaddr {
            void* n = plain ? b3host::guest_fn<StepFn, kSegmentIndex>::call(host(l), &local, d)
                            : b3host::guest_fn<StepFn, kUpdateSegment>::call(host(l), &local, d);
            return n ? b3host::guest_address(n) : 0;
        };
        int res = in_segment(lane, cur);
        while (res != 0) {
            count++;
            if (count == 128) break;
            if ((res & 4) != 0 || (res & 8) != 0) {
                const bool fwd = (res & 4) != 0;
                if (last == (fwd ? 8 : 4)) break;
                const gaddr n = step_to(lane, static_cast<signed char>(fwd ? 1 : -1));
                if (n == 0) break;
                cur = local;
                lane = n;
                last = fwd ? 4 : 8;
            } else if ((res & 1) != 0 || (res & 2) != 0) {
                const int type = (res & 1) != 0 ? 0 : 1;
                if (last == (type == 0 ? 2 : 1)) break;
                bool ruled = false;
                const gaddr n = plain ? linked_plain(lane, local, type, ruled, where) : linked_drivable(lane, local, type, ruled, where);
                if (n == 0) break;
                cur = local;
                lane = n;
                last = type == 0 ? 1 : 2;
            }
            res = in_segment(lane, cur);
        }
        *seg = cur;
        if (!plain && ++walks_ % 500 == 0 && walk_log()) {
            std::printf("lane_null_road: %llu walks (CB3AICar::UpdateOutOfRange)\n", static_cast<unsigned long long>(walks_));
            std::fflush(stdout);
        }
        return lane;
    }

private:
    // 0x148CA0 (u8 id, u16 seg, u16 n)
    static void driveable_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        const std::uint8_t id = static_cast<std::uint8_t>(c.gpr[0].w[0]);
        if (scan_on()) maybe_scan();
        if (id != 255u && static_cast<std::uint16_t>(c.gpr[2].w[0]) != 0) {
            const std::uint16_t seg = static_cast<std::uint16_t>(c.gpr[1].w[0]);
            if (const char* why = ruled_out(kLanes + 8u * id, seg)) {
                note("LaneIsDriveable", -1, seg, id, why);
                if (lane_compare::on()) lane_compare::count(lane_compare::kDriveableId, true);
                set_ret(r, 0);
                return;
            }
        }
        if (lane_compare::on()) lane_compare::count(lane_compare::kDriveableId, false);
        driveable_next_(c, r);
    }

    // ---- the link loops elsewhere (aicrash3): a link byte that names a slot the rule covers holds 255 for the length of
    // the game's own call, then is put back (as results_name_fix.h does with its halfword). The game's function then takes
    // its own 255 path: the rule, with the game's code. Each wrapper first follows the function's link loop by memory reads
    // only (the same records, the same tests); with no such link met it calls the game's function and nothing else. ----
    // At most 2 masks are ever taken in one call: each simulated loop stops at the first link it masks, and a wrapper runs
    // at most two loops (GetTotalWidth's two sides, CB3AITarget::Update's two do-whiles). The table holds 8; a full one
    // would leave a link unmasked, so add() reports it and the wrapper then runs no game call (see masked_call).
    struct Masks {
        gaddr addr[8];
        std::uint8_t old[8];
        bool full;
        int n;
        Masks() : addr{}, old{}, full(false), n(0) {}
        void add(gaddr a) {
            for (int i = 0; i < n; ++i)
                if (addr[i] == a) return;
            if (n < 8) {
                addr[n] = a;
                old[n] = b3host::load<std::uint8_t>(a);
                ++n;
            } else {
                full = true;
            }
        }
        void set() const {
            for (int i = 0; i < n; ++i) b3host::store<std::uint8_t>(addr[i], 255);
        }
        // put back, unless the game wrote the byte meanwhile (it may lie in another structure past a lane's records)
        void restore() const {
            for (int i = n - 1; i >= 0; --i)
                if (b3host::load<std::uint8_t>(addr[i]) == 255u) b3host::store<std::uint8_t>(addr[i], old[i]);
        }
    };
    // The masks' bytes, while they read 255:
    // - other readers: guest code runs one guest thread at a time (fibers, the baton), and these AI functions never wait
    //   or yield inside, so no other guest thread runs during the call; no host worker reads the lane records (the
    //   renderer reads draw packets, the loaders files). The digests that hash guest memory (the state digest at the
    //   tick's end, the golden's RAM hashes at VBlanks, replay checkpoints, net lockstep) are taken between game calls,
    //   never inside one, so none of them sees a 255. A nested wrapped call (ResetCarInSlice's 0x143860; CB3AITarget::
    //   Update's callees) reads the masked byte as 255, so it never masks the same byte again (its simulation stops at a
    //   255): two masks never sit on one byte, and each puts back the value it found, the real one.
    // - an early exit: the bytes are put back by a scope guard, so a host exception through the game's call (a fatal
    //   guest pointer, a HostError) still restores them; game code has no longjmp here; a stop ends the process.
    // - a byte the game itself writes during the call (it may lie in another structure past a lane's records) is kept:
    //   only a byte still 255 is put back.
    struct MaskScope {
        const Masks& m;
        explicit MaskScope(const Masks& masks) : m(masks) { m.set(); }
        ~MaskScope() { m.restore(); }
        MaskScope(const MaskScope&) = delete;
        MaskScope& operator=(const MaskScope&) = delete;
    };
    static void masked_call(HookEntry next, const b3host::CallArgs& c, b3host::CallResult& r, const Masks& m) {
        if (m.full) {   // (cannot happen, see Masks) a link left unmasked: the call is not made, the result is "nothing"
            r = b3host::CallResult{};
            return;
        }
        if (m.n == 0) {
            next(c, r);
            return;
        }
        MaskScope scope(m);
        next(c, r);
    }
    // which slots a loop treats as no lane: every one the rule covers (the loop reads the road through a host pointer, so
    // a null one faults), or only the non-null ones (the loop reads it through guest pointers: a null road reads the low
    // memory's zeros and goes on as the original does; a garbage one is a fatal guest pointer)
    enum class Covers { kAll, kGarbage };
    static const char* covered(gaddr road_word, Covers k) {
        if (k == Covers::kGarbage && road_word == 0) return nullptr;
        return not_a_road(road_word);
    }
    // the record of (lane, seg), or 0 when it is not in the game's RAM (the simulation stops there: the game's function
    // then does what it does)
    static gaddr record_at(gaddr lane, std::uint16_t seg) {
        const gaddr rd = road(lane);
        if (not_a_road(rd)) return 0;
        const gaddr rec = record(rd, seg);
        return in_ram(rec, 10) ? rec : 0;
    }
    // LaneIsDriveable(seg, 1) on a real lane: the record's kind
    static bool kind_drivable(gaddr lane, std::uint16_t seg) {
        const gaddr rec = record_at(lane, seg);
        return rec != 0 && (b3host::load<std::uint8_t>(rec + 3u) & 7u) != 5u;
    }
    // the side-link loop of GetSidePosition / FindSideLane / GetTotalWidth: from (lane, seg), while the linked lane is
    // drivable (the inlined LaneIsDriveable(id, s, 1): 255 is not), move onto it
    struct ChainEnd {   // the loop's end, when found (a 255): its lane and segment
        bool known;
        gaddr lane;
        std::uint16_t seg;
        ChainEnd() : known(false), lane(0), seg(0) {}
        ChainEnd(bool k, gaddr l, std::uint16_t s) : known(k), lane(l), seg(s) {}
    };
    static void sim_drivable_chain(gaddr lane, std::uint16_t seg, int type, Masks& m, const char* where, ChainEnd* end = nullptr) {
        gaddr rec = record_at(lane, seg);
        for (int k = 0; rec != 0 && k < 256; ++k) {
            const gaddr la = rec + 4u + gaddr(type);
            const std::uint8_t id = b3host::load<std::uint8_t>(la);
            if (id == 255u) {
                if (end) *end = ChainEnd(true, lane, seg);
                return;
            }
            const std::uint16_t s = b3host::load<std::uint16_t>(rec + 6u + 2u * gaddr(type));
            const gaddr next = kLanes + 8u * id;
            if (const char* why = not_a_road(road(next))) {
                note(where, lane_index(lane), seg, id, why);
                m.add(la);
                return;
            }
            if (!kind_drivable(next, s)) {
                if (end) *end = ChainEnd(true, lane, seg);
                return;
            }
            lane = next;
            seg = s;
            rec = record_at(lane, seg);
        }
    }
    // a plain link loop (ResetCarInSlice / its reset points, 0x143860 / 0x150460 / 0x141D60): follow link `type` until 255
    static void sim_plain_chain(gaddr lane, std::uint16_t seg, int type, Covers k, Masks& m, const char* where, gaddr stop = 0,
                                ChainEnd* end = nullptr) {
        gaddr rec = record_at(lane, seg);
        for (int i = 0; rec != 0 && i < 256; ++i) {
            const gaddr la = rec + 4u + gaddr(type);
            const std::uint8_t id = b3host::load<std::uint8_t>(la);
            if (id == 255u) {
                if (end) *end = ChainEnd(true, lane, seg);
                return;
            }
            const std::uint16_t s = b3host::load<std::uint16_t>(rec + 6u + 2u * gaddr(type));
            const gaddr next = kLanes + 8u * id;
            if (const char* why = covered(road(next), k)) {
                note(where, lane_index(lane), seg, id, why);
                m.add(la);
                return;
            }
            if (next == stop) return;
            lane = next;
            seg = s;
            rec = record_at(lane, seg);
        }
    }

    static inline HookEntry side_position_next_ = nullptr, side_lane_next_ = nullptr, total_width_next_ = nullptr,
                            connected_next_ = nullptr, reset_left_next_ = nullptr, reset_right_next_ = nullptr,
                            reset_slice_next_ = nullptr, target_update_next_ = nullptr, target_segment_next_ = nullptr;
    // 0x146880 CB3AILane::GetSidePosition(u16 seg, int side, CGtV3d*): link 0 for side 1, else link 1
    static void side_position_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        Masks m;
        ChainEnd end;
        const bool side1 = static_cast<int>(c.gpr[2].w[0]) == 1;
        sim_drivable_chain(c.gpr[0].w[0], static_cast<std::uint16_t>(c.gpr[1].w[0]), side1 ? 0 : 1, m, "GetSidePosition", &end);
        masked_call(side_position_next_, c, r, m);
        if (lane_compare::on()) {   // (checks: the point of the simulated end, against the one the game stored)
            lane_compare::count(lane_compare::kSidePosition, m.n != 0);
            if (m.n == 0 && end.known) {
                const std::uint16_t pt = b3host::load<std::uint16_t>(b3host::load<std::uint32_t>(road(end.lane)) + 4u * end.seg + (side1 ? 0u : 2u));
                const gaddr want = b3host::load<std::uint32_t>(kPoints) + 16u * pt;
                lane_compare::compared(lane_compare::kSidePosition,
                                       std::memcmp(b3host::host_pointer_checked(want, 12), b3host::host_pointer_checked(c.gpr[3].w[0], 12), 12) == 0,
                                       "the side point");
            }
        }
    }
    // 0x146C20 CB3AILane::FindSideLane(u16* seg, type)
    static void side_lane_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        Masks m;
        ChainEnd end;
        sim_drivable_chain(c.gpr[0].w[0], b3host::load<std::uint16_t>(c.gpr[1].w[0]), static_cast<int>(c.gpr[2].w[0]) & 1, m,
                           "FindSideLane", &end);
        masked_call(side_lane_next_, c, r, m);
        if (lane_compare::on()) {   // (checks: the simulated side lane and segment against the game's)
            lane_compare::count(lane_compare::kSideLane, m.n != 0);
            if (m.n == 0 && end.known)
                lane_compare::compared(lane_compare::kSideLane,
                                       r.v0.w[0] == end.lane && b3host::load<std::uint16_t>(c.gpr[1].w[0]) == end.seg, "the side lane");
        }
    }
    // 0x148140 CB3AILane::GetTotalWidth(u16 p0, u16 p1): both sides from p0
    static void total_width_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        Masks m;
        const std::uint16_t p0 = static_cast<std::uint16_t>(c.gpr[1].w[0]);
        ChainEnd e0, e1;
        sim_drivable_chain(c.gpr[0].w[0], p0, 0, m, "GetTotalWidth", &e0);
        sim_drivable_chain(c.gpr[0].w[0], p0, 1, m, "GetTotalWidth", &e1);
        masked_call(total_width_next_, c, r, m);
        if (lane_compare::on()) {   // (checks: the width between the two simulated ends' points, to 1e-5)
            lane_compare::count(lane_compare::kTotalWidth, m.n != 0);
            if (m.n == 0 && e0.known && e1.known) {
                const int d = int(static_cast<std::uint16_t>(c.gpr[2].w[0])) - int(p0);
                const std::uint16_t lv = b3host::load<std::uint16_t>(b3host::load<std::uint32_t>(road(e0.lane)) + 4u * gaddr(e0.seg + d));
                const std::uint16_t rv = b3host::load<std::uint16_t>(b3host::load<std::uint32_t>(road(e1.lane)) + 4u * gaddr(e1.seg + d) + 2u);
                const gaddr pts = b3host::load<std::uint32_t>(kPoints);
                const float dx = b3host::load<float>(pts + 16u * lv) - b3host::load<float>(pts + 16u * rv);
                const float dz = b3host::load<float>(pts + 16u * lv + 8u) - b3host::load<float>(pts + 16u * rv + 8u);
                const float want = std::sqrt(dx * dx + dz * dz), got = std::bit_cast<float>(r.f0);
                char t[96];
                std::snprintf(t, sizeof t, "the width: simulated %g, the game's %g", double(want), double(got));
                lane_compare::compared(lane_compare::kTotalWidth, std::fabs(want - got) <= 1e-5f * std::max(1.0f, std::fabs(want)), t);
            }
        }
    }
    // 0x146DB0 CB3AILane::FindConnectedDrivableLane(u16* seg, type): follow link `type` past undrivable lanes to the
    // first drivable one
    static void connected_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        Masks m;
        gaddr lane = c.gpr[0].w[0];
        std::uint16_t cur = b3host::load<std::uint16_t>(c.gpr[1].w[0]);
        const int type = static_cast<int>(c.gpr[2].w[0]) & 1;
        gaddr found = 0;
        std::uint16_t found_seg = 0;
        bool simulated = false;   // (checks) the loop's end reached by the simulation: a drivable lane or a 255
        for (int i = 0; i < 256; ++i) {
            const gaddr rec = record_at(lane, cur);
            if (rec == 0) break;
            const gaddr la = rec + 4u + gaddr(type);
            const std::uint8_t id = b3host::load<std::uint8_t>(la);
            if (id == 255u) {
                simulated = true;
                break;
            }
            const std::uint16_t s = b3host::load<std::uint16_t>(rec + 6u + 2u * gaddr(type));
            const gaddr next = kLanes + 8u * id;
            if (const char* why = not_a_road(road(next))) {
                note("FindConnectedDrivableLane", lane_index(lane), cur, id, why);
                m.add(la);
                break;
            }
            if (kind_drivable(next, s)) {
                simulated = true;
                found = next;
                found_seg = s;
                break;
            }
            lane = next;
            cur = s;
        }
        const std::uint16_t seg_before = b3host::load<std::uint16_t>(c.gpr[1].w[0]);
        masked_call(connected_next_, c, r, m);
        if (lane_compare::on()) {   // (checks: the lane it finds, and the segment it stores then)
            lane_compare::count(lane_compare::kConnected, m.n != 0);
            if (m.n == 0 && simulated)
                lane_compare::compared(lane_compare::kConnected,
                                       r.v0.w[0] == found && b3host::load<std::uint16_t>(c.gpr[1].w[0]) == (found ? found_seg : seg_before),
                                       "the connected lane");
        }
    }
    // the car's lane and segment (+0x18B4, +0x18B8)
    static gaddr car_lane(gaddr car) { return b3host::load<std::uint32_t>(car + 0x18B4u); }
    static std::uint16_t car_seg(gaddr car) { return b3host::load<std::uint16_t>(car + 0x18B8u); }
    // 0x143860 (car, int b): to the outermost lane by link b (1) / 0, a reset point from there; its loop reads the road
    // through a host pointer
    static void reset_left_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        Masks m;
        const gaddr car = c.gpr[0].w[0];
        if (lane_compare::on() && t_expect_slice_lane_ != 0) {   // (checks: ResetCarInSlice's end lane, now the car's)
            lane_compare::compared(lane_compare::kReset141D60, car_lane(car) == t_expect_slice_lane_, "the car's lane after its loop");
            t_expect_slice_lane_ = 0;
        }
        ChainEnd end;
        if (car_lane(car) != 0)
            sim_plain_chain(car_lane(car), car_seg(car), c.gpr[1].w[0] != 0 ? 1 : 0, Covers::kAll, m, "ResetCarInSlice 0x143860", 0, &end);
        if (lane_compare::on()) {
            lane_compare::count(lane_compare::kReset143860, m.n != 0);
            if (m.n == 0 && end.known) {   // its first FindResetPointInSlice: (end lane, end segment - 3, wrapped or 0)
                int sg = int(end.seg) - 3;
                if (sg < 0) sg = b3host::load<std::uint8_t>(road(end.lane) + 0xEu) != 0 ? sg + b3host::load<std::uint16_t>(road(end.lane) + 0xCu) : 0;
                t_expect_ = Expect(lane_compare::kReset143860, end.lane, sg);
            }
        }
        masked_call(reset_left_next_, c, r, m);
        t_expect_.id = -1;
    }
    // 0x150460 (car, int b, int): the same loop through guest pointers
    static void reset_right_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        Masks m;
        const gaddr car = c.gpr[0].w[0];
        ChainEnd end;
        if (car_lane(car) != 0)
            sim_plain_chain(car_lane(car), car_seg(car), c.gpr[1].w[0] != 0 ? 1 : 0, Covers::kGarbage, m, "reset point 0x150460", 0, &end);
        if (lane_compare::on()) {
            lane_compare::count(lane_compare::kReset150460, m.n != 0);
            if (m.n == 0 && end.known) t_expect_ = Expect(lane_compare::kReset150460, end.lane, int(end.seg));
        }
        masked_call(reset_right_next_, c, r, m);
        t_expect_.id = -1;
    }
    // 0x141D60 CB3AICar::ResetCarInSlice(int, CGtMatrix3x4*): link 0 to the outermost lane, through guest pointers
    static void reset_slice_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        Masks m;
        const gaddr car = c.gpr[0].w[0];
        ChainEnd end;
        if (car_lane(car) != 0) sim_plain_chain(car_lane(car), car_seg(car), 0, Covers::kGarbage, m, "ResetCarInSlice", 0, &end);
        if (lane_compare::on()) {
            lane_compare::count(lane_compare::kReset141D60, m.n != 0);
            t_expect_slice_lane_ = m.n == 0 && end.known ? end.lane : 0;
        }
        masked_call(reset_slice_next_, c, r, m);
        t_expect_slice_lane_ = 0;
    }
    // (checks) what the reset loops' simulation expects of their first FindResetPointInSlice 0x151450 call
    struct Expect {
        int id;
        gaddr lane;
        int seg;
        Expect() : id(-1), lane(0), seg(0) {}
        Expect(int i, gaddr l, int s) : id(i), lane(l), seg(s) {}
    };
    static inline Expect t_expect_;
    static inline gaddr t_expect_slice_lane_ = 0;
    static inline HookEntry reset_point_next_ = nullptr;
    static void reset_point_entry(const b3host::CallArgs& c, b3host::CallResult& r) {   // (self, b, lane, seg, lane*, seg*)
        if (t_expect_.id >= 0) {
            char d[128];
            std::snprintf(d, sizeof d, "the loop's end: simulated lane %d seg %d, the game's lane %d seg %d", lane_index(t_expect_.lane),
                          t_expect_.seg, lane_index(c.gpr[2].w[0]), int(c.gpr[3].w[0]));
            lane_compare::compared(lane_compare::Id(t_expect_.id), c.gpr[2].w[0] == t_expect_.lane && int(c.gpr[3].w[0]) == t_expect_.seg, d);
            t_expect_.id = -1;
        }
        reset_point_next_(c, r);
    }
    // 0x14D420 CB3AITarget::Update: after its UpdateCurrentSegment (0x14CA20) has set the target's lane and segment
    // (+0x1D4, +0x1D8), two do-while loops follow link 0 / link 1 from there until the car's lane (target +4: the car,
    // +0x18B4), through guest pointers. The masks are set when UpdateCurrentSegment returns inside Update, and put back
    // when Update returns. (Its drivable loops ask LaneIsDriveable(id) 0x148CA0, which the rule covers already.)
    static inline gaddr t_updating_ = 0;
    static inline Masks t_masks_;
    static void target_update_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        struct Scope {   // (put back on any exit, as MaskScope)
            gaddr saved = t_updating_;
            Masks saved_m = t_masks_;
            ~Scope() {
                t_masks_.restore();
                t_updating_ = saved;
                t_masks_ = saved_m;
            }
        } scope;
        t_updating_ = c.gpr[0].w[0];
        t_masks_ = Masks{};
        target_update_next_(c, r);
        if (lane_compare::on()) lane_compare::count(lane_compare::kTargetUpdate, t_masks_.n != 0);
    }
    static void target_segment_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        target_segment_next_(c, r);
        const gaddr target = c.gpr[0].w[0];
        if (target == 0 || target != t_updating_ || t_masks_.n != 0) return;
        const gaddr car = b3host::load<std::uint32_t>(target + 4u);
        const gaddr lane = b3host::load<std::uint32_t>(target + 0x1D4u);
        if (car == 0 || lane == 0) return;
        const std::uint16_t seg = b3host::load<std::uint16_t>(target + 0x1D8u);
        sim_plain_chain(lane, seg, 0, Covers::kGarbage, t_masks_, "CB3AITarget::Update", car_lane(car));
        sim_plain_chain(lane, seg, 1, Covers::kGarbage, t_masks_, "CB3AITarget::Update", car_lane(car));
        t_masks_.set();
    }

    // ---- the trackside camera (CB3BehaviourTrackSide: Prepare 0x2FEC40, also the finish-line camera 0x437DC0): its lane
    // steps follow a link with no 255 test, so a lane's end can lead to slot 255 (world +0x824, inside other world data)
    // or to any slot. Where that slot's road is not a lane's (the rule), the step stops on the lane it is on. ----
    static constexpr gaddr kFindNoGo = 0x00146AC0u;          // CB3AILane::FindNoGo(u16, type, u8*, u16*, bool)
    static constexpr gaddr kIncrementSegment = 0x002F5AC0u;  // CB3BehaviourTrackSide::IncrementSegment(lane*, u16*, dir, fwd)
    static constexpr gaddr kStepForward = 0x002F5BD0u;       // CB3BehaviourTrackSide::StepForward(frac*, lane*, u16*, dir, amt)
    static constexpr gaddr kSegmentLengthFast = 0x00146180u; // CB3AILane::GetSegmentLengthFast(u16) const
    static inline HookEntry find_no_go_next_ = nullptr, increment_next_ = nullptr;
    static inline bool t_stalled_ = false;
    // 0x146AC0 FindNoGo: from (this, seg) along link  to the first lane whose record is no-go (flag: kind 4 or 5;
    // else kind 5 with no further link). Followed by memory reads; if a step would land on a slot the rule covers, the
    // answer is the lane it is on (its id, its segment), as the function answers for a 255 at the start. Else the game's.
    static void find_no_go_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        const gaddr self = c.gpr[0].w[0];
        const std::uint16_t seg = static_cast<std::uint16_t>(c.gpr[1].w[0]);
        const int type = static_cast<int>(c.gpr[2].w[0]) & 1;
        const gaddr out_lane = c.gpr[3].w[0], out_seg = c.gpr[4].w[0];
        const bool flag = (c.gpr[5].w[0] & 0xFFu) != 0;
        gaddr rec = record_at(self, seg);
        if (rec == 0 || b3host::load<std::uint8_t>(rec + 4u + gaddr(type)) == 255u) {
            find_no_go_next_(c, r);
            return;
        }
        gaddr lane = self;
        std::uint16_t cur = seg;
        std::uint8_t cur_id = static_cast<std::uint8_t>(b3host::load<std::uint32_t>(self));
        for (int i = 0; i < 4096; ++i) {
            rec = record_at(lane, cur);
            if (rec == 0) break;   // the game's function: whatever it does there
            const std::uint8_t link = b3host::load<std::uint8_t>(rec + 4u + gaddr(type));
            const std::uint16_t ncur = b3host::load<std::uint16_t>(rec + 6u + 2u * gaddr(type));
            const gaddr next = kLanes + 8u * link;
            if (const char* why = not_a_road(road(next))) {
                note("FindNoGo", lane_index(lane), cur, link, why);
                if (lane_compare::on()) lane_compare::count(lane_compare::kFindNoGo, true);
                b3host::store<std::uint8_t>(out_lane, cur_id);
                b3host::store<std::uint16_t>(out_seg, cur);
                return;
            }
            lane = next;
            cur = ncur;
            cur_id = link;
            const gaddr nrec = record_at(lane, cur);
            if (nrec == 0) break;
            const unsigned kind = b3host::load<std::uint8_t>(nrec + 3u) & 7u;
            const bool done = flag ? (kind == 5u || kind == 4u) : (kind == 5u && b3host::load<std::uint8_t>(nrec + 4u + gaddr(type)) == 255u);
            if (done) {
                find_no_go_next_(c, r);
                if (lane_compare::on()) {   // (checks: the simulated answer against the game's)
                    lane_compare::count(lane_compare::kFindNoGo, false);
                    char d[96];
                    std::snprintf(d, sizeof d, "simulated lane %u seg %u, the game's lane %u seg %u", cur_id, cur,
                                  b3host::load<std::uint8_t>(out_lane), b3host::load<std::uint16_t>(out_seg));
                    lane_compare::compared(lane_compare::kFindNoGo,
                                           b3host::load<std::uint8_t>(out_lane) == cur_id && b3host::load<std::uint16_t>(out_seg) == cur, d);
                }
                return;
            }
        }
        find_no_go_next_(c, r);
    }
    // 0x2F5AC0 IncrementSegment(lane*, u16* idx, dir, fwd): at a non-looping lane's end it takes link[dir]; where that
    // slot is not a lane, link[1-dir] as UpdateSegmentIndex would (when it names a lane), else it stays where it is and
    // StepForward (below) stops
    static void increment_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        const gaddr lanep = c.gpr[0].w[0], idxp = c.gpr[1].w[0];
        const int dir = static_cast<int>(c.gpr[2].w[0]) & 1;
        const bool fwd = (c.gpr[3].w[0] & 0xFFu) != 0;
        const gaddr lane = b3host::load<std::uint32_t>(lanep);
        const std::uint16_t i = b3host::load<std::uint16_t>(idxp);
        const gaddr rd = road(lane);
        if (not_a_road(rd)) {   // (tested before any read through it: a garbage road outside RAM would stop the game)
            increment_next_(c, r);
            return;
        }
        const bool at_end = fwd ? !(int(i) < int(b3host::load<std::uint16_t>(rd + 0xCu)) - 1) : i == 0;
        if (!at_end || b3host::load<std::uint8_t>(rd + 0xEu) != 0) {
            increment_next_(c, r);
            return;
        }
        const gaddr rec = record(rd, i);
        if (!in_ram(rec, 10)) {
            increment_next_(c, r);
            return;
        }
        const std::uint8_t id = b3host::load<std::uint8_t>(rec + 4u + gaddr(dir));
        const char* why = not_a_road(road(kLanes + 8u * id));
        if (lane_compare::on()) lane_compare::count(lane_compare::kIncrement, why != nullptr);
        if (!why) {
            increment_next_(c, r);
            if (lane_compare::on())   // (checks: the lane and segment it took)
                lane_compare::compared(lane_compare::kIncrement,
                                       b3host::load<std::uint32_t>(lanep) == kLanes + 8u * id &&
                                           b3host::load<std::uint16_t>(idxp) == b3host::load<std::uint16_t>(rec + 6u + 2u * gaddr(dir)),
                                       "the lane's end step");
            return;
        }
        note("IncrementSegment", lane_index(lane), i, id, why);
        const std::uint8_t id2 = b3host::load<std::uint8_t>(rec + 4u + gaddr(1 - dir));
        if (id2 != 255u && !not_a_road(road(kLanes + 8u * id2))) {
            b3host::store<std::uint32_t>(lanep, kLanes + 8u * id2);
            b3host::store<std::uint16_t>(idxp, b3host::load<std::uint16_t>(rec + 6u + 2u * gaddr(1 - dir)));
            return;
        }
        t_stalled_ = true;   // lane and segment kept
    }
    // 0x2F5BD0 StepForward(frac*, lane*, idx*, dir, amt): the game's loop, the same calls and float steps; it stops when
    // IncrementSegment kept its lane (a zero-length segment would loop for ever there)
    static void step_forward_entry(const b3host::CallArgs& c, b3host::CallResult& r) {
        if (!lane_compare::on()) return step_forward(c, r);
        // (checks: the generated StepForward on copies of its state, where the rule did not act)
        const gaddr fracp = c.gpr[0].w[0], lanep = c.gpr[1].w[0], idxp = c.gpr[2].w[0];
        const std::uint32_t frac0 = b3host::load<std::uint32_t>(fracp), lane0 = b3host::load<std::uint32_t>(lanep);
        const std::uint16_t idx0 = b3host::load<std::uint16_t>(idxp);
        const std::uint64_t r0 = ruled_;
        step_forward(c, r);
        const bool ruled = ruled_ != r0;
        lane_compare::count(lane_compare::kStepForward, ruled);
        if (ruled || !lane_compare::g_generated_step_forward) return;
        b3host::GuestLocal<std::uint32_t> f(b3host::copy_init, frac0), l(b3host::copy_init, lane0);
        b3host::GuestLocal<std::uint16_t> i(b3host::copy_init, idx0);
        lane_compare::g_generated_step_forward(&*f, &*l, &*i, std::uint64_t(c.gpr[3].w[0]), std::bit_cast<float>(c.fpr[0]));
        char d[160];
        std::snprintf(d, sizeof d, "the port's frac %08X lane %08X seg %u, the game's %08X %08X %u", b3host::load<std::uint32_t>(fracp),
                      b3host::load<std::uint32_t>(lanep), b3host::load<std::uint16_t>(idxp), *f, *l, *i);
        lane_compare::compared(lane_compare::kStepForward, *f == b3host::load<std::uint32_t>(fracp) && *l == b3host::load<std::uint32_t>(lanep) &&
                                                               *i == b3host::load<std::uint16_t>(idxp), d);
    }
    static void step_forward(const b3host::CallArgs& c, b3host::CallResult&) {
        using b3host::ps2f;
        const gaddr fracp = c.gpr[0].w[0], lanep = c.gpr[1].w[0], idxp = c.gpr[2].w[0];
        const int dir = static_cast<int>(c.gpr[3].w[0]);
        ps2f amt = std::bit_cast<ps2f>(c.fpr[0]);
        ps2f& frac = *static_cast<ps2f*>(b3host::host_pointer_checked(fracp, 4));
        auto length = [&] {
            return b3host::call_guest<ps2f>(kSegmentLengthFast, b3host::load<std::uint32_t>(lanep), b3host::load<std::uint16_t>(idxp));
        };
        auto step = [&](bool fwd) {
            t_stalled_ = false;
            b3host::call_guest<void>(kIncrementSegment, lanep, idxp, dir, fwd);
            const bool stalled = t_stalled_;
            t_stalled_ = false;
            return stalled;
        };
        while (amt > 0.0f) {
            const ps2f len = length();
            const ps2f rem = len * (1.0f - frac);
            if (rem < amt) {
                if (step(true)) amt = 0.0f;
                else amt -= rem;
                frac = 0.0f;
            } else {
                frac += amt / len;
                amt = 0.0f;
            }
        }
        while (amt < 0.0f) {
            const ps2f len = length();
            const ps2f used = len * frac;
            if (used < -amt) {
                if (step(false)) amt = 0.0f;
                else amt += used;
                frac = 1.0f;
            } else {
                frac += amt / len;
                amt = 0.0f;
            }
        }
    }

    // ---- checks only (B3NATIVE_LANE_SCAN=1): the lane slots and every lane end of the track loaded ----
    static bool scan_on() {
        static const bool on = [] { const char* e = checks_ ? std::getenv("B3NATIVE_LANE_SCAN") : nullptr; return e && e[0] == '1'; }();
        return on;
    }
    static void maybe_scan() {
        static std::uint32_t last_t = 0xFFFFFFFFu;
        static std::uint64_t last_sig = 0;
        const std::uint32_t t = b3host::load<std::uint32_t>(kPlayerScore + 0xCu);
        const bool first_tick = t != last_t && (last_t == 0xFFFFFFFFu || t == 0 || t < last_t);
        last_t = t;
        if (!first_tick) return;
        std::uint64_t sig = 1469598103934665603ull;
        for (unsigned id = 0; id < 255; ++id) sig = (sig ^ road(kLanes + 8u * id)) * 1099511628211ull;
        if (sig == last_sig) return;
        last_sig = sig;
        scan();
    }
    static void scan() {
        // the guest's low memory (the PS2 kernel's there): its non-zero words
        std::string low;
        for (gaddr a = 0; a < 0x200u; a += 4) {
            const std::uint32_t w = b3host::load<std::uint32_t>(a);
            if (w != 0) {
                char b[32];
                std::snprintf(b, sizeof b, " %03X:%08X", a, w);
                low += b;
            }
        }
        std::printf("lane_scan: guest low memory 0..0x200: %s\n", low.empty() ? "all zero" : low.c_str());
        // the slots
        int lanes = 0, nulls = 0;
        std::string odd;
        for (unsigned id = 0; id < 255; ++id) {
            const gaddr r = road(kLanes + 8u * id);
            const char* why = not_a_road(r);
            if (!why) { ++lanes; continue; }
            if (r == 0) { ++nulls; continue; }
            char b[64];
            std::snprintf(b, sizeof b, " %u=%08X(%s)", id, r, why);
            odd += b;
        }
        std::printf("lane_scan: lane slots: %d lanes, %d null, other words:%s\n", lanes, nulls, odd.empty() ? " none" : odd.c_str());
        // (group 6 item 31, CalculateNextTargetPosition 0x14BB80) the real lanes' records with a missing link (255) whose
        // segment word is 0xFFF8 or more
        int high = 0;
        std::string high_at;
        for (unsigned id = 0; id < 255; ++id) {
            const gaddr r = road(kLanes + 8u * id);
            if (not_a_road(r)) continue;
            const unsigned n = b3host::load<std::uint16_t>(r + 0xCu);
            for (unsigned sg = 0; sg < n; ++sg) {
                const gaddr rec = record(r, std::uint16_t(sg));
                if (!in_ram(rec, 10)) break;
                for (int t = 0; t < 2; ++t)
                    if (b3host::load<std::uint8_t>(rec + 4u + gaddr(t)) == 255u &&
                        b3host::load<std::uint16_t>(rec + 6u + 2u * gaddr(t)) >= 0xFFF8u) {
                        if (++high <= 8) {
                            char b[48];
                            std::snprintf(b, sizeof b, " [lane %u seg %u side %d]", id, sg, t);
                            high_at += b;
                        }
                    }
            }
        }
        std::printf("lane_scan: missing links with a segment word of 0xFFF8 or more: %d%s\n", high, high_at.c_str());
        // every lane end: the slots the walk-off-the-end bug reaches from there. A breadth-first walk over the states
        // (lane, segment) whose segment is past the lane's records (the old segment carried onto a linked lane, or a
        // link read from past the records), from each lane end on its own; the plain walk (0x146540: no drivable test)
        // and the drivable one (0x1461D0). Each end that reaches a slot the rule covers is listed with those slots.
        using State = std::pair<gaddr, std::uint16_t>;
        auto count_of = [](gaddr lane) { return b3host::load<std::uint16_t>(road(lane) + 0xCu); };
        int ends = 0;
        for (int plain = 1; plain >= 0; --plain) {
            int exposed = 0, rec_out_all = 0, pts_out_all = 0;
            std::size_t states_all = 0;
            std::string table;
            for (unsigned id = 0; id < 255; ++id) {
                const gaddr start = kLanes + 8u * id;
                const gaddr r0 = road(start);
                if (not_a_road(r0) || b3host::load<std::uint8_t>(r0 + 0xEu) != 0) continue;   // none, or a looping lane
                const std::uint16_t n0 = b3host::load<std::uint16_t>(r0 + 0xCu);
                if (n0 == 0) continue;
                if (plain) ++ends;
                std::set<State> seen;
                std::vector<State> todo;
                std::set<unsigned> bad;
                std::string bad_text;
                int rec_out = 0, pts_out = 0;
                auto push_stale = [&](gaddr lane, std::uint16_t seg) {
                    if (seg < count_of(lane)) return;                // in the lane's records: the game's own data
                    if (seen.insert({lane, seg}).second && seen.size() < 20000) todo.push_back({lane, seg});
                };
                auto step = [&](gaddr lane, std::uint16_t seg) {
                    const gaddr rec = record(road(lane), seg);
                    if (!in_ram(rec, 10)) { ++rec_out; return; }
                    for (int t = 0; t < 2; ++t) {
                        const std::uint8_t lid = b3host::load<std::uint8_t>(rec + 4u + gaddr(t));
                        if (lid == 255u) continue;
                        const std::uint16_t s2 = b3host::load<std::uint16_t>(rec + 6u + 2u * gaddr(t));
                        const gaddr next = kLanes + 8u * lid;
                        if (const char* why = plain ? not_a_road(road(next)) : ruled_out(next, s2)) {
                            if (bad.insert(lid).second && bad_text.size() < 200) {
                                char b[96];
                                std::snprintf(b, sizeof b, " %u=%08X(%s)", lid, road(next), why);
                                bad_text += b;
                            }
                            continue;
                        }
                        if (!plain && (b3host::load<std::uint8_t>(record(road(next), s2) + 3u) & 7u) == 5u) continue;
                        push_stale(next, s2);    // the walk's own side step (the linked segment)
                        push_stale(next, seg);   // the segment step's link (the old segment kept)
                    }
                };
                step(start, std::uint16_t(n0 - 1u));
                while (!todo.empty()) {
                    const State st = todo.back();
                    todo.pop_back();
                    const gaddr pp = b3host::load<std::uint32_t>(road(st.first)) + 4u * st.second;   // IsInSegment's reads
                    if (!in_ram(pp, 8)) ++pts_out;
                    else {
                        const gaddr base = b3host::load<std::uint32_t>(kPoints);
                        for (int k = 0; k < 4; ++k)
                            if (!in_ram(base + 16u * b3host::load<std::uint16_t>(pp + 2u * gaddr(k)), 16)) { ++pts_out; break; }
                    }
                    step(st.first, st.second);
                }
                states_all += seen.size();
                rec_out_all += rec_out;
                pts_out_all += pts_out;
                if (!bad.empty()) {
                    ++exposed;
                    if (table.size() < 2400) {
                        char b[96];
                        std::snprintf(b, sizeof b, " [lane %u end %u: %zu states ->", id, unsigned(n0 - 1u), seen.size());
                        table += b;
                        table += bad_text + "]";
                    }
                }
            }
            std::printf("lane_scan: %s walk: %d lane ends, %d reach a slot the rule covers%s; %zu states past a lane's records; "
                        "%d records and %d point reads outside RAM\n", plain ? "plain" : "drivable", ends, exposed,
                        table.c_str(), states_all, rec_out_all, pts_out_all);
        }
        std::fflush(stdout);
    }
};

}  // namespace b3native

#endif
