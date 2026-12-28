// lane_compare.h -- checks only (native_play --strict with B3NATIVE_LANE_COMPARE=1): each port function that replaces
// or simulates a game function is compared with the game's own, wherever its rule did not act (aicrash3, review 8/9).
//
//   - the two lane walks (0x146540 port row, 0x1461D0 hook): after the port's walk, the generated walk runs on a copy
//     of the segment and the same position; the lane and segment must be equal;
//   - StepForward 0x2F5BD0 (replaced whole): the generated one runs on copies of its state; the three results equal;
//   - FindNoGo 0x146AC0: the simulation's answer (lane id, segment) against what the game's function stored;
//   - the reset loops 0x143860 / 0x150460: the simulation's end lane and segment against the first call of
//     FindResetPointInSlice 0x151450 they make (its lane and segment arguments); ResetCarInSlice 0x141D60: its end
//     lane against the car's lane when it calls 0x143860;
//   - the port rows copied from generated units (src/native/port_rows/): their calls counted (the native table's
//     counts), so a run shows they were reached; they are the generated code plus one guard line.
//   - the link loops: UpdateDrivableSegmentIndex / UpdateSegmentIndex at a lane's end, FindConnectedDrivableLane,
//     FindSideLane, GetSidePosition: the simulated answer against the game's (returned lane, segment, point);
//     GetTotalWidth: the width of the simulated ends' points, to 1e-5 (the game's vector ops are VU ones); IncrementSegment
//     at a lane's end: the lane and segment it takes; CB3AITarget::Update and LaneIsDriveable(id): counted only (the
//     loops' outcome is not observable in Update's state; LaneIsDriveable(id) only tests the slot);
// A row that was never called prints NOT REACHED: a zero there means not tested, not passed.
//
// What it does not show:
//   - where the rule acted (a link to a slot with no road), there is nothing to compare with: the game's own function
//     reads past the lane records there (a fault, or junk); those calls are counted ("rule acted"), not compared;
//   - CB3AITarget::Update 0x14D420 and LaneIsDriveable(id) 0x148CA0 are only counted: Update's loops leave nothing in its
//     state to compare, and LaneIsDriveable(id)'s rule is the slot test alone (their unit tests cover them);
//   - a compare run is a timing of its own: the comparisons route the callers through the ABI and run the generated
//     functions a second time, so its RAM and state are not the golden's; the golden is recorded without it.
// A mismatch prints "lane_compare: MISMATCH ..." and stops the run (abort: the check fails); at the end a table, one line
// per function: calls, compared, rule acted (not compared), mismatches. Off by default: nothing printed, no cost.
#ifndef B3NATIVE_LANE_COMPARE_H
#define B3NATIVE_LANE_COMPARE_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "native_table.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace b3native {
namespace lane_compare {

enum Id { kPlainWalk, kDrivableWalk, kStepForward, kFindNoGo, kReset143860, kReset150460, kReset141D60, kUpdateDrivableSeg,
          kUpdateSeg, kConnected, kSideLane, kSidePosition, kTotalWidth, kTargetUpdate, kDriveableId, kIncrement, kIds };
struct Row {
    const char* name;
    std::uint64_t calls, compared, ruled, mismatches;
};
inline Row g_rows[kIds] = {{"WalkLanesToFindPosition 0x146540 (port row)", 0, 0, 0, 0},
                           {"WalkDrivableLanesToFindPosition 0x1461D0", 0, 0, 0, 0},
                           {"StepForward 0x2F5BD0", 0, 0, 0, 0},
                           {"FindNoGo 0x146AC0", 0, 0, 0, 0},
                           {"reset point 0x143860", 0, 0, 0, 0},
                           {"reset point 0x150460", 0, 0, 0, 0},
                           {"ResetCarInSlice 0x141D60", 0, 0, 0, 0},
                           {"UpdateDrivableSegmentIndex 0x146F20 (its link step)", 0, 0, 0, 0},
                           {"UpdateSegmentIndex 0x147180 (its link step)", 0, 0, 0, 0},
                           {"FindConnectedDrivableLane 0x146DB0", 0, 0, 0, 0},
                           {"FindSideLane 0x146C20", 0, 0, 0, 0},
                           {"GetSidePosition 0x146880", 0, 0, 0, 0},
                           {"GetTotalWidth 0x148140 (to 1e-5)", 0, 0, 0, 0},
                           {"CB3AITarget::Update 0x14D420 (its two loops: reached, not observable)", 0, 0, 0, 0},
                           {"LaneIsDriveable(id) 0x148CA0 (a test of the slot only: nothing simulated)", 0, 0, 0, 0},
                           {"IncrementSegment 0x2F5AC0 (a lane's end)", 0, 0, 0, 0}};
inline bool g_on = false;
inline bool on() { return g_on; }

// the generated functions the port's own replace (set by src/native/port_rows.cpp, which links with them)
inline const void* (*g_generated_plain_walk)(const void*, const void*, const void*) = nullptr;
inline const void* (*g_generated_drivable_walk)(const void*, const void*, const void*) = nullptr;
inline void (*g_generated_step_forward)(const void*, const void*, const void*, std::uint64_t, float) = nullptr;

inline void count(Id id, bool ruled) {
    ++g_rows[id].calls;
    if (ruled) ++g_rows[id].ruled;
}
inline void compared(Id id, bool equal, const char* detail) {
    ++g_rows[id].compared;
    if (equal) return;
    ++g_rows[id].mismatches;
    std::printf("lane_compare: MISMATCH %s: %s\n", g_rows[id].name, detail);
    std::fflush(stdout);
    std::abort();
}

// the port rows copied from generated units (port_rows.h), their calls from the native table's counts
inline constexpr b3host::gaddr kPortRows[] = {0x002B61E0u, 0x00267800u, 0x00266AE0u, 0x003AD3E0u, 0x003956A0u, 0x00356700u, 0x003542B0u, 0x0014BB80u};
inline constexpr const char* kPortRowNames[] = {"CB3StopJunction::Update 0x2B61E0 (port row)", "CB3TrafficValve::UpdateGeneration 0x267800 (port row)",
                                                "CB3TrafficValve::FillLaneSection 0x266AE0 (port row)", "World Tour map func_003AD3E0 (port row)",
                                                "CB3OfflineStageLogic::Prepare 0x3956A0 (port row)", "CB3CrashCameraDirector::UpdateCrashMode 0x356700 (port row)",
                                                "CB3CrashAnalyser::GetMostInterestingChild 0x3542B0 (port row)",
                                                "CB3AITarget::CalculateNextTargetPosition 0x14BB80 (port row)"};
inline void report() {
    std::printf("lane_compare: the table (function: calls, compared, rule acted, mismatches)\n");
    for (const Row& r : g_rows)
        std::printf("lane_compare: %s: %llu, %llu, %llu, %llu%s\n", r.name, static_cast<unsigned long long>(r.calls),
                    static_cast<unsigned long long>(r.compared), static_cast<unsigned long long>(r.ruled),
                    static_cast<unsigned long long>(r.mismatches), r.calls == 0 ? " (NOT REACHED: not tested)" : "");
    std::size_t n = 0;
    const b3host::NativeOverride* rows = installed_rows(n);
    for (std::size_t k = 0; k < sizeof kPortRows / sizeof kPortRows[0]; ++k) {
        std::uint64_t calls = 0;
        for (std::size_t i = 0; rows && i < n; ++i)
            if (rows[i].address == kPortRows[k] && rows[i].nested_calls) calls = rows[i].nested_calls->load();
        std::printf("lane_compare: %s: %llu calls (the generated code plus one guard)%s\n", kPortRowNames[k], static_cast<unsigned long long>(calls),
                    calls == 0 ? " (NOT REACHED: not tested)" : "");
    }
    std::fflush(stdout);
}
// Once, before the game runs: on only in a check run with B3NATIVE_LANE_COMPARE=1. The port rows are counted through the
// native table's call counts (b3host::set_count_nested: every call through dispatch, the direct calls off -- a check's cost)
inline void configure(bool check_run) {
    const char* e = check_run ? std::getenv("B3NATIVE_LANE_COMPARE") : nullptr;
    g_on = e && e[0] == '1';
    if (!g_on) return;
    b3host::set_count_nested(true);
    std::atexit(report);
    std::printf("lane_compare: on\n");
    std::fflush(stdout);
}

}  // namespace lane_compare
}  // namespace b3native

#endif
