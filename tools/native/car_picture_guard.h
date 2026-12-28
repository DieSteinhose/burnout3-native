// car_picture_guard.h -- the race's car pictures: a car whose picture the front end does not have never brings the game
// down.
//
// func_00371670(the race's pictures, slot, car id, colour) [C, the game's]: the car's name from its id (GtIDConvertToString
// 0x0021AB40), then the front end's texture of that name looked for in the list at D_0051A868 (+8 its count, +0xC its
// records, 16 bytes each, the texture at +8; a texture's name at +0x90 +0x18). None found: it goes on with no texture,
// CGtTexture::CreateCopy(0) -> FixDown(0), and the game crashes (an online host starting a race with a slot whose car id
// has no picture).
//
// Here, on the port layer below extra_cars.h and traffic_cars.h (installed before them: an extra car's or a traffic
// vehicle's id is its donor's by the time it gets here): no picture of that name -> the call is not made, the slot keeps
// the picture it had (or none) and the colour it had, and a line says which slot and car. Under --strict a line for every
// call too (slot, id, name, found).
#ifndef B3NATIVE_CAR_PICTURE_GUARD_H
#define B3NATIVE_CAR_PICTURE_GUARD_H

#include <cstdint>
#include <cstdio>
#include <string>
#include <strings.h>
#include <vector>

#include "b3host/call.h"
#include "hook_table.h"
#include "stats_signals_logic.h"   // gtid_string: GtIDConvertToString's result on the host

namespace b3native {

class CarPictureGuard {
public:
    static constexpr std::uint32_t kCarPicture = 0x00371670u;
    static constexpr std::uint32_t kPictureList = 0x0051A868u;

    // the front end's texture named `name` in the list (0: none)
    static std::uint32_t find(const std::string& name) {
        const std::uint32_t list = b3host::load<std::uint32_t>(kPictureList) & 0x01FFFFFFu;
        if (!list) return 0;
        const int n = static_cast<int>(b3host::load<std::uint32_t>(list + 0x8u));
        const std::uint32_t recs = b3host::load<std::uint32_t>(list + 0xCu) & 0x01FFFFFFu;
        for (int i = 0; recs && i < n && i < 4096; ++i) {
            const std::uint32_t tex = b3host::load<std::uint32_t>(recs + 16u * static_cast<std::uint32_t>(i) + 8u) & 0x01FFFFFFu;
            if (!tex) continue;
            char tn[17] = {};
            for (int k = 0; k < 16; ++k) tn[k] = static_cast<char>(b3host::load<std::uint8_t>(tex + 0xA8u + static_cast<std::uint32_t>(k)));
            if (strcasecmp(tn, name.c_str()) == 0) return tex;
        }
        return 0;
    }

    // the list as it is now: its address, its count, its first three names
    static std::string list_text() {
        const std::uint32_t list = b3host::load<std::uint32_t>(kPictureList) & 0x01FFFFFFu;
        if (!list) return "no list (0x0051A868 empty)";
        const int n = static_cast<int>(b3host::load<std::uint32_t>(list + 0x8u));
        const std::uint32_t recs = b3host::load<std::uint32_t>(list + 0xCu) & 0x01FFFFFFu;
        char head[64];
        std::snprintf(head, sizeof head, "list %08X, %d entries", list, n);
        std::string out = head;
        for (int i = 0; recs && i < n && i < 3; ++i) {
            const std::uint32_t tex = b3host::load<std::uint32_t>(recs + 16u * static_cast<std::uint32_t>(i) + 8u) & 0x01FFFFFFu;
            char tn[17] = {};
            for (int k = 0; tex && k < 16; ++k) tn[k] = static_cast<char>(b3host::load<std::uint8_t>(tex + 0xA8u + static_cast<std::uint32_t>(k)));
            out += i == 0 ? " (" : ", ";
            out += tn;
        }
        if (recs && n > 0) out += n > 3 ? ", ...)" : ")";
        return out;
    }
    // checks: the list once at an arrival (the ROOM's: both games' pictures come from it)
    static void note_list(const char* where, unsigned long long vblank) {
        std::printf("native_play: VBlank %llu: the front end's car pictures on arriving at %s: %s\n", vblank, where, list_text().c_str());
        std::fflush(stdout);
    }
    bool install(HookTable& hooks, bool check_run) {
        if (!hooks.has_row(kCarPicture)) return false;
        instance() = this;
        log_all_ = check_run;
        std::string error;
        if (!hooks.install("port:car_picture_guard", {{kCarPicture, HookLayer::kPort, &picture, &next_}}, &error)) {
            std::fprintf(stderr, "native_play: the car picture guard not installed: %s\n", error.c_str());
            return false;
        }
        return true;
    }

private:
    static CarPictureGuard*& instance() { static CarPictureGuard* p = nullptr; return p; }
    static void picture(const b3host::CallArgs& a, b3host::CallResult& r) {
        CarPictureGuard* p = instance();
        const int slot = static_cast<int>(a.gpr[1].w[0]);
        const std::uint64_t id = static_cast<std::uint64_t>(a.gpr[2].w[1]) << 32 | a.gpr[2].w[0];
        const std::string name = car_stats_detail::gtid_string(id);
        const bool found = find(name) != 0;
        if (p->log_all_)   // (and the race's players: their count 0x01E32B08, this player's car 0x01E3D578)
            std::printf("native_play: the race's car picture: slot %d, car %016llX (%s): %s (players %u, own car %016llX; %s)\n", slot,
                        static_cast<unsigned long long>(id), name.c_str(), found ? "found" : "NOT FOUND", b3host::load<std::uint32_t>(0x01E32B08u),
                        static_cast<unsigned long long>(b3host::load<std::uint64_t>(0x01E3D578u)), list_text().c_str());
        if (!found) {
            if (p->said_ < 16) {
                ++p->said_;
                std::fprintf(stderr, "native_play: the race's car picture: slot %d, car %016llX (%s) has no picture in the front end's "
                                     "list (%s): the slot keeps the one it had (the game would copy from no texture and crash)\n",
                             slot, static_cast<unsigned long long>(id), name.c_str(), list_text().c_str());
                std::fflush(stderr);
            }
            r = b3host::CallResult{};
            r.v0.w[0] = 1;   // (the game's own return)
            return;
        }
        p->next_(a, r);
    }
    void (*next_)(const b3host::CallArgs&, b3host::CallResult&) = nullptr;
    bool log_all_ = false;
    unsigned said_ = 0;
};

}  // namespace b3native

#endif
