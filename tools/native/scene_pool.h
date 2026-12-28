// scene_pool.h -- the menus' 2D scene's object pool, watched (checks and players' logs alike).
//
// Every menu page and its components (lists, prompts, headings, the Crash map) draw with objects taken from one pool:
// the page manager's CGt2dScene (CB3MenuPageManager +0x1A0, 0x01E903E0), 100 objects for every layer
// [C CB3MenuPageManager::Construct 0x30DF10: Construct(scene, 0x75 layers, 0x64 objects, ...)]. A component prepared
// twice without its Release in between leaves its first objects there for good, and CGt2dScene::ConstructObject
// (0x1D7580) writes through AddLink's result unchecked: once the pool is empty the next page that makes objects crashes
// (the ONLINE page's list, made twice, took 6 a visit until the Crash map's zoom found 39 free and needed more).
//
// - arrival(page, vblank): lines each time the main menu, the ONLINE page or the ROOM becomes ready (prepared again over
//   itself too), with the free counts of the objects and of the frames (the scene's frame hierarchy: each component's
//   frame, CGt2dFrame::ConstructChild 0x1D5D60, unchecked as well). Neither count on arriving at the same page may go down
//   from one visit to the next (race_check, online_press_check).
// - EmptyWatch: port-layer hooks on ConstructObject and ConstructChild that say so, loudly, when the pool has nothing left
//   (the game's own write follows, as before: a leak reads as a leak, not as a stray pointer).
// - B3NATIVE_POOL_TRACE=1: every change of the free count (checks only: which screen does not give its objects back).
#ifndef B3NATIVE_SCENE_POOL_H
#define B3NATIVE_SCENE_POOL_H

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "b3host/call.h"
#include "hook_table.h"

namespace b3native::scene_pool {

constexpr std::uint32_t kMenuScene = 0x01E903E0u;     // CB3MenuPageManager (0x01E90240) + 0x1A0
constexpr std::uint32_t kMainMenuPage = 0x01E94C40u;
constexpr std::uint32_t kOnlinePage = 0x01E99840u;
constexpr std::uint32_t kRoomPage = 0x01E98490u;       // the ONLINE ROOM (CB3OnlineLobbyPage)
constexpr std::uint32_t kPageState = 0x01E90424u;      // CB3MenuPageManager +0x1E4: 5 while the page takes input
constexpr std::uint32_t kConstructObject = 0x001D7580u;
constexpr std::uint32_t kConstructChild = 0x001D5D60u;  // CGt2dFrame::ConstructChild: a frame from the hierarchy's pool

// a pool's free objects: its free list walked (CGtFreeListPool: +0x8 count, +0x10 the first free link, each link's +0
// the next); `total` its size. 0 / 0 before the pool is made.
inline unsigned free_count(std::uint32_t pool, unsigned* total) {
    const std::uint32_t count = b3host::load<std::uint32_t>(pool + 0x8u);
    if (total) *total = count;
    std::uint32_t l = b3host::load<std::uint32_t>(pool + 0x10u) & 0x01FFFFFFu;
    unsigned n = 0;
    while (l && n <= count) { ++n; l = b3host::load<std::uint32_t>(l) & 0x01FFFFFFu; }
    return n;
}

// the menu scene's pool (CGt2dScene +0x18)
inline unsigned menu_free(unsigned* total) { return free_count(kMenuScene + 0x18u, total); }
// a frame's pool: its children's free list, held in the frame (CGt2dFrame +0x40, a CGtFreeList: its pool's pointer
// first) [C ConstructChild 0x1D5D60: AddLink(this + 0x40)]
inline std::uint32_t frame_pool_of(std::uint32_t frame) {
    return frame ? b3host::load<std::uint32_t>(frame + 0x40u) & 0x01FFFFFFu : 0;
}
// the menu scene's frames (its root frame, CGt2dScene +0x14: every component's frame is made from it)
inline unsigned frames_free(unsigned* total) {
    const std::uint32_t pool = frame_pool_of(b3host::load<std::uint32_t>(kMenuScene + 0x14u) & 0x01FFFFFFu);
    if (!pool) { if (total) *total = 0; return 0; }
    return free_count(pool, total);
}

// called with the menu's current page each VBlank: lines each time the main menu, the ONLINE page or the ROOM has become
// ready (its lead-in over, the page taking input: a page prepared again over itself goes through it too), with the free
// count of both pools (objects, frames); with B3NATIVE_POOL_TRACE=1 (checks: which screen does not give its objects
// back) a line each time either count changes, too
inline const char* arrival(std::uint32_t page, unsigned long long vblank) {   // (the page arrived at, or null)
    static const bool trace = [] { const char* e = std::getenv("B3NATIVE_POOL_TRACE"); return e && *e == '1'; }();
    if (trace) {
        static unsigned was = ~0u, was_f = ~0u;
        unsigned total = 0, ftotal = 0;
        const unsigned n = menu_free(&total), f = frames_free(&ftotal);
        if (n != was || f != was_f) {
            was = n;
            was_f = f;
            std::printf("native_play: VBlank %llu: the menus' object pool: %u of %u free, frames %u of %u (page %08X)\n", vblank, n, total, f,
                        ftotal, page);
        }
    }
    // (read once the page has taken input for 10 VBlanks in a row: its Update makes a few objects of its own in its
    //  first VBlanks -- the ROOM's prompts and one component -- so a count read at once differs from one visit to the next)
    static unsigned ready_for = 0;
    static std::uint32_t was_page = 0;
    const bool ready = (b3host::load<std::uint32_t>(kPageState) & 0xFFu) == 5;
    ready_for = ready && page == was_page ? ready_for + 1 : ready ? 1 : 0;
    was_page = page;
    if (ready_for != 10 || (page != kMainMenuPage && page != kOnlinePage && page != kRoomPage)) return nullptr;
    const char* where = page == kMainMenuPage ? "the main menu" : page == kOnlinePage ? "the ONLINE page" : "the ROOM";
    unsigned total = 0, ftotal = 0;
    const unsigned n = menu_free(&total), f = frames_free(&ftotal);
    std::printf("native_play: VBlank %llu: the menus' object pool: %u of %u free on arriving at %s\n", vblank, n, total, where);
    std::printf("native_play: VBlank %llu: the menus' frame pool: %u of %u free on arriving at %s\n", vblank, f, ftotal, where);
    std::fflush(stdout);
    return where;
}

// a pool's free list sound: each link in guest RAM, the walk ending within the pool's count (a link released twice
// puts it on the list twice: the walk then never ends, and a later take hands out a link that is in use or not one)
inline bool list_sound(std::uint32_t pool) {
    const std::uint32_t count = b3host::load<std::uint32_t>(pool + 0x8u);
    std::uint32_t l = b3host::load<std::uint32_t>(pool + 0x10u);
    for (unsigned n = 0; l; ++n) {
        if (n > count || l >= 0x02000000u) return false;
        l = b3host::load<std::uint32_t>(l);
    }
    return true;
}

struct EmptyWatch {
    using Entry = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static inline Entry next = nullptr;
    static inline unsigned said = 0;
    static inline bool walk = false;   // (checks only, --strict: each take walks the free list for a broken one)
    // CGt2dScene::ConstructObject(scene, layer, frame): the layer's free list (the scene's layer array +0x2C, 16 bytes a
    // layer, its CGtFreeList at +4: the pool's pointer first) looked at before the game takes from it
    static void construct(const b3host::CallArgs& a, b3host::CallResult& r) {
        const std::uint32_t scene = a.gpr[0].w[0] & 0x01FFFFFFu;
        const int layer = static_cast<int>(a.gpr[1].w[0]);
        const std::uint32_t layers = b3host::load<std::uint32_t>(scene + 0x2Cu) & 0x01FFFFFFu;
        const std::uint32_t pool = layers ? b3host::load<std::uint32_t>(layers + 16u * static_cast<std::uint32_t>(layer) + 4u) & 0x01FFFFFFu : 0;
        if (pool && walk && !list_sound(pool) && said < 8) {
            ++said;
            std::fprintf(stderr, "native_play: CGt2dScene::ConstructObject: the 2D scene %08X's object pool's free list is broken (layer %d): "
                                 "an object released twice; the game's own take from it follows\n", scene, layer);
            std::fflush(stderr);
        } else if (pool && b3host::load<std::uint32_t>(pool + 0x10u) == 0 && said < 8) {
            ++said;
            unsigned total = 0;
            (void)free_count(pool, &total);
            std::fprintf(stderr, "native_play: CGt2dScene::ConstructObject: the 2D scene %08X has no free object left (layer %d, all %u "
                                 "in use): something made objects and never released them; the game's own write through the empty "
                                 "link follows\n", scene, layer, total);
            std::fflush(stderr);
        }
        next(a, r);
    }
    // CGt2dFrame::ConstructChild(frame): its pool's free list looked at before the game takes a frame from it
    static inline Entry next_child = nullptr;
    static inline unsigned said_child = 0;
    static void child(const b3host::CallArgs& a, b3host::CallResult& r) {
        const std::uint32_t frame = a.gpr[0].w[0] & 0x01FFFFFFu;
        const std::uint32_t pool = frame_pool_of(frame);
        if (pool && walk && !list_sound(pool) && said_child < 8) {
            ++said_child;
            std::fprintf(stderr, "native_play: CGt2dFrame::ConstructChild: the frame %08X's pool's free list is broken: a frame released "
                                 "twice; the game's own take from it follows\n", frame);
            std::fflush(stderr);
        } else if (pool && b3host::load<std::uint32_t>(pool + 0x10u) == 0 && said_child < 8) {
            ++said_child;
            unsigned total = 0;
            (void)free_count(pool, &total);
            std::fprintf(stderr, "native_play: CGt2dFrame::ConstructChild: the frame %08X's pool has no free frame left (all %u in use): "
                                 "something made frames and never released them; the game's own write through the empty link "
                                 "follows\n", frame, total);
            std::fflush(stderr);
        }
        next_child(a, r);
    }
    static bool install(b3native::HookTable& hooks, bool check_run) {
        walk = check_run;
        if (!hooks.has_row(kConstructObject)) return false;
        std::string error;
        std::vector<b3native::Hook> specs = {{kConstructObject, b3native::HookLayer::kPort, &construct, &next}};
        if (hooks.has_row(kConstructChild)) specs.push_back({kConstructChild, b3native::HookLayer::kPort, &child, &next_child});
        if (!hooks.install("port:scene_pool", specs, &error)) {
            std::fprintf(stderr, "native_play: the 2D scene's pool watch not installed: %s\n", error.c_str());
            return false;
        }
        return true;
    }
};

}  // namespace b3native::scene_pool

#endif
