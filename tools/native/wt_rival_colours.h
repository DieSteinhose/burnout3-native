// wt_rival_colours.h -- wtcolours (2026-12-20, a community request: rival colours and the World Tour
// "rainbow"): RIVAL COLOURS IN WORLD TOUR (PC SETTINGS > EXTRAS > WORLD TOUR): 0 Game (the default: nothing written),
// 1 Chosen (rival n in CAR > RIVALS' RIVAL n PAINT; Game there: the game's), 2 Rainbow (each rival a paint its car's
// other racers in this event do not have, so a one-make event is a rainbow).
//
// CB3MenuChoices' World Tour stage builder func_0030C560 [C src/nonmatching/func_0030C560.cpp] fills the stage record
// 0x0051AD00: the player's car id +0x8 (u64) and paint +0x70, the rivals' count +0xA4, their car ids +0x18 (u64[8]) and
// paints +0x78 (s32[8]) -- each rival the event's own paint, else Random() % 3, least used among the same car. Its caller
// (RequestNewGameMode 0x30D1B0) reaches it through dispatch (guest_fn), so a port hook after it rewrites the paints before
// the race loads its cars. Any paint 0..7 is safe: CB3RaceCar::Prepare takes it modulo the car's paint count [C
// Prepare__10CB3RaceCarFv.cpp: field_59 % field_40->field_60->field_A0]; paints 9 and 10 (the placeholders) are never used.
// The cars stay the event's; only paint (drawn) changes, so World Tour's progress and records count as usual. Paints 7 and
// 8 (the team liveries) only with EIGHT COLOURS on.
#ifndef B3NATIVE_WT_RIVAL_COLOURS_H
#define B3NATIVE_WT_RIVAL_COLOURS_H

#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "b3host/host.h"
#include "hook_table.h"
#include "race_choice.h"   // wt_rainbow (the rule)

namespace b3native {

class WtRivalColours {
public:
    static constexpr b3host::gaddr kWorldTourStage = 0x0030C560u;   // func_0030C560 (this CB3MenuChoices, the event index)
    static constexpr std::uint32_t kPlayerCar = 0x8u, kPlayerPaint = 0x70u, kRivalCars = 0x18u, kRivalPaints = 0x78u, kRivals = 0xA4u;
    static constexpr int kMaxRivals = 8;

    // `mode`: 0 Game, 1 Chosen, 2 Rainbow (at each event's build); `paint`: rival slot n's (1..) chosen paint, -1 the game's;
    // `eight`: EIGHT COLOURS (Rainbow's paints 7 and 8)
    // `chosen`: told the race car slots whose paint this set (bit n: slot n; 0 none) at each World Tour event's build, for
    // the renderer (RIVAL EXTRA PAINTS keeps them)
    bool install(HookTable& hooks, std::function<int()> mode, std::function<int(int)> paint, std::function<bool()> eight,
                 std::function<void(unsigned)> chosen) {
        if (!hooks.has_row(kWorldTourStage)) {
            std::fprintf(stderr, "wt_rival_colours: %08X is not native: the game's World Tour colours\n", kWorldTourStage);
            return false;
        }
        mode_ = std::move(mode);
        paint_ = std::move(paint);
        eight_ = std::move(eight);
        chosen_ = std::move(chosen);
        std::string error;
        if (!hooks.install("port:wt_rival_colours", {{kWorldTourStage, HookLayer::kPort, &entry, &next_}}, &error)) {
            std::fprintf(stderr, "wt_rival_colours: %s\n", error.c_str());
            return false;
        }
        instance() = this;
        return true;
    }

private:
    static WtRivalColours*& instance() { static WtRivalColours* p = nullptr; return p; }
    static void entry(const b3host::CallArgs& a, b3host::CallResult& r) {
        WtRivalColours& m = *instance();
        m.next_(a, r);
        const int mode = m.mode_ ? m.mode_() : 0;
        if (m.chosen_) m.chosen_(0);
        if (mode != 1 && mode != 2) return;
        const b3host::gaddr rec = static_cast<b3host::gaddr>(r.v0.w[0]) & 0x01FFFFFFu;
        if (rec < 0x00100000u || !b3host::host_pointer(rec, kRivalPaints + 4u * kMaxRivals)) return;
        const int n = b3host::load<std::int32_t>(rec + kRivals);
        if (n <= 0 || n > kMaxRivals) return;
        std::vector<std::uint64_t> cars;
        for (int k = 0; k < n; ++k) cars.push_back(b3host::load<std::uint64_t>(rec + kRivalCars + 8u * std::uint32_t(k)));
        std::vector<int> want(std::size_t(n), -1);
        if (mode == 2) {
            want = wt_rainbow(cars, b3host::load<std::uint64_t>(rec + kPlayerCar), b3host::load<std::int32_t>(rec + kPlayerPaint),
                              m.eight_ && m.eight_() ? 8 : 6);
        } else {
            const int top = m.eight_ && m.eight_() ? 8 : 6;
            for (int k = 0; k < n; ++k) {
                const int p = m.paint_ ? m.paint_(k + 1) : -1;
                want[std::size_t(k)] = p >= 0 && p < top ? p : -1;
            }
        }
        std::string log;
        unsigned painted = 0;   // (rival k: AI car k, race car slot k + 2)
        for (int k = 0; k < n; ++k) {
            const gaddr at = rec + kRivalPaints + 4u * std::uint32_t(k);
            const int game = b3host::load<std::int32_t>(at);
            if (want[std::size_t(k)] >= 0) {
                b3host::store<std::int32_t>(at, want[std::size_t(k)]);
                painted |= 1u << (k + 2);
            }
            char b[48];
            std::snprintf(b, sizeof b, "%s%d %d->%d", k ? ", " : "", k + 1, game + 1, b3host::load<std::int32_t>(at) + 1);
            log += b;
        }
        if (m.chosen_) m.chosen_(painted);
        std::printf("wt_rival_colours: World Tour event's rivals (%s): paints %s\n", mode == 2 ? "Rainbow" : "Chosen", log.c_str());
        std::fflush(stdout);
    }
    using gaddr = b3host::gaddr;
    HookEntry next_ = nullptr;
    std::function<int()> mode_;
    std::function<int(int)> paint_;
    std::function<bool()> eight_;
    std::function<void(unsigned)> chosen_;
};

}   // namespace b3native

#endif
