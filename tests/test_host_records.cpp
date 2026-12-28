// The host records native_play publishes into the capture's host-only address space: every one's base and size, none
// overlapping another (takedowncam review: 'HTK1' once sat on the extra cars' 'HXV1'). A new record adds its row here.
#include "test.h"

#include "b3live/extra_vehicles.h"
#include "b3live/menu_input.h"
#include "b3live/takedown_record.h"
#include "b3mod/overlay_record.h"
#include "hud.h"

#include <cstdint>
#include <vector>

namespace {

struct Rec { const char* name; std::uint32_t base, size; };

std::vector<Rec> records() {
    using namespace b3replay;
    return {
        {"HUD set", kHostSetBase, kHostSetMax},
        {"fonts", kHostFontBase, kHostFontMax},
        {"skip hint", kHostSkipBase, 0x100},
        {"hold", kHostHoldBase, 0x100},
        {"race time", kHostRaceTimeBase, 0x100},
        {"paint select", kHostPaintSelBase, 0x100},
        {"elimination timer", kHostElimTimerBase, 0x100},
        {"gear", kHostGearBase, 0x100},
        {"carousel", kHostCarouselBase, 0x100},
        {"health", kHostHealthBase, 0x100},
        {"replay", kHostReplayBase, 0x100},
        {"extra cars HXV1", b3live::kHostExtraCarsBase, 0x100},
        {"records board", kHostRecordsBoardBase, 0x100},
        {"achievement", kHostAchievementBase, 0x100},
        {"track showroom", kHostTrackShowroomBase, 0x100},
        {"friend dots", kHostFriendDotsBase, 0x100},
        {"online wait", kHostWaitBase, 0x100},
        {"takedown HTK1", b3live::kHostTakedownBase, b3live::kHostTakedownSize},
        {"menu", b3live::kHostMenuBase, b3live::kHostMenuMax},
        {"mod overlay", b3mod::kOverlayBase, b3mod::kOverlayMax},
        {"view 1 HSV1", 0x41120000U, 0x10000U},   // (scene_capture.cpp / capture.cpp kHostView1Base)
        {"AI lanes HTN1", b3live::kHostLanesBase, b3live::kHostLanesMax},
    };
}

TEST(no_host_record_overlaps_another) {
    const std::vector<Rec> r = records();
    for (std::size_t i = 0; i < r.size(); ++i)
        for (std::size_t j = i + 1; j < r.size(); ++j) {
            const bool apart = r[i].base + r[i].size <= r[j].base || r[j].base + r[j].size <= r[i].base;
            if (!apart) std::printf("  %s [%08X, +%X) overlaps %s [%08X, +%X)\n", r[i].name, r[i].base, r[i].size, r[j].name, r[j].base, r[j].size);
            CHECK(apart);
        }
}

}  // namespace

TEST_MAIN("host_records")
