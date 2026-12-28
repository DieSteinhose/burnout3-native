// takedown_record.h -- TAKEDOWN CAMERA Revenge's host records (src/b3replay/takedowncam.h), written by native_play
// (tools/native/gameview_native.cpp set_takedown / set_lane_network) and read by the capture (src/b3replay/hud.cpp,
// capture.cpp). Every host record's base and size: tests/test_host_records.cpp (none may overlap another).
#pragma once

#include <cstdint>

namespace b3live {
// 'HTK1': each player's takedown camera manager, the cars' AI lanes, the race cars crashing (80 bytes)
constexpr std::uint32_t kHostTakedownBase = 0x41112F00U, kHostTakedownSize = 80U;
// 'HTN1': the route's AI lane network (once per route; at most kHostLanesMax bytes)
constexpr std::uint32_t kHostLanesBase = 0x41140000U, kHostLanesMax = 0x80000U;
}  // namespace b3live
