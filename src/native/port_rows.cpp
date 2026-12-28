// The port's own bodies of game functions (port_rows.h): each row's ABI and direct entries.
#include "port_rows.h"

#include "lane_null_road.h"

// the generated rows they stand ahead of (their units), called when a fix is switched off
b3host::gp<void> b3gen_00146540(b3host::gp<void> self, b3host::gp<void> a0, b3host::gp<void> a1);
const void* b3direct_00146540(const void* self_d, const void* a0_d, const void* a1_d);
// (checks, lane_compare.h) the generated functions the port's own replace, compared with them in check runs
const void* b3direct_001461D0(const void* self_d, const void* a0_d, const void* a1_d);
void b3direct_002F5BD0(const void* a0_d, const void* a1_d, const void* a2_d, std::uint64_t a3_d, float a4);
namespace {
const bool g_lane_compare_set = [] {
    b3native::lane_compare::g_generated_plain_walk = &b3direct_00146540;
    b3native::lane_compare::g_generated_drivable_walk = &b3direct_001461D0;
    b3native::lane_compare::g_generated_step_forward = &b3direct_002F5BD0;
    return true;
}();
}  // namespace

// CB3AILane::WalkLanesToFindPosition(u16* seg, CGtV3d pos) 0x146540 with the lane rule (tools/native/lane_null_road.h)
b3host::gp<void> b3port_00146540(b3host::gp<void> self, b3host::gp<void> a0, b3host::gp<void> a1) {
    if (!b3native::LaneNullRoad::on()) return b3gen_00146540(self, a0, a1);
    const b3host::gaddr lane = b3native::LaneNullRoad::walk_host(
        b3host::host_pointer_checked(self.raw, 8), static_cast<std::uint16_t*>(b3host::host_pointer_checked(a0.raw, 2)),
        *static_cast<const GtMathPs2::CGtV3d*>(b3host::host_pointer_checked(a1.raw, 16)), true);
    return b3host::gp<void>::from_raw(lane);
}
const void* b3portdirect_00146540(const void* self_d, const void* a0_d, const void* a1_d) {
    if (!b3native::LaneNullRoad::on()) return b3direct_00146540(self_d, a0_d, a1_d);
    const b3host::gaddr lane = b3native::LaneNullRoad::walk_host(self_d, static_cast<std::uint16_t*>(const_cast<void*>(a0_d)),
                                                                 *static_cast<const GtMathPs2::CGtV3d*>(a1_d), true);
    return lane ? b3host::host_pointer(lane, 1) : nullptr;
}
