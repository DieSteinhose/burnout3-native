// traffic_peaks.h -- bumper (2026-12-20, measuring for BUMPER TO BUMPER traffic): the physics manager's fixed limits as a
// race fills, measured after each CB3PhysicsManager::Update 0x1B8F00 (the manager 0x0055EF70 [C Generate's
// AddTrafficVehicle(&D_0055EF70, ..)], layout from Update__17CB3PhysicsManagerFf.cpp): the active bodies (+0x1CB70, of
// field_70[1224]), the interval ends (+0x1CB74, of 2448), the x sweep's peak of open intervals (its `short active[256]`,
// no bound check: the sorted ends at +0xE5F0, {float x, short body, u8 min end}, replayed), the colliding pairs (+0xE9210,
// capped at 256), and the traffic system's live vehicles (0x00527440 + 0x363AC, a byte, of 254). Logged when a maximum
// rises; and every 600 VBlanks the game frames in them (the updates: one a game frame; fewer than the VBlanks: frames that
// slipped their VBlank, the race slower than real time) with the traffic then.
// Only with $B3NATIVE_TRAFFIC_PEAKS=1 (a check aid: no hook otherwise)
#ifndef B3NATIVE_TRAFFIC_PEAKS_H
#define B3NATIVE_TRAFFIC_PEAKS_H

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>

#include "b3host/host.h"
#include "hook_table.h"

namespace b3native {

class TrafficPeaks {
public:
    static constexpr b3host::gaddr kUpdate = 0x001B8F00u, kManager = 0x0055EF70u, kTraffic = 0x00527440u;
    static constexpr std::uint32_t kBodies = 0x1CB70u, kEnds = 0x1CB74u, kEndArray = 0xE5F0u, kPairs = 0xE9210u, kLive = 0x363ACu;

    // (bumper: the layout is native_play's watch's too, in every Bumper to bumper race)
    struct Peaks { int bodies = 0, ends = 0, open = 0, pairs = 0, live = 0; };

    bool install(HookTable& hooks, std::function<unsigned long long()> vblank) {
        const char* e = std::getenv("B3NATIVE_TRAFFIC_PEAKS");
        if (!e || e[0] != '1' || !hooks.has_row(kUpdate)) return false;
        vblank_ = std::move(vblank);
        std::string error;
        if (!hooks.install("port:traffic_peaks", {{kUpdate, HookLayer::kPort, &entry, &next_}}, &error)) {
            std::fprintf(stderr, "traffic_peaks: %s\n", error.c_str());
            return false;
        }
        instance() = this;
        std::printf("traffic_peaks: measuring (B3NATIVE_TRAFFIC_PEAKS)\n");
        return true;
    }

private:
    static TrafficPeaks*& instance() { static TrafficPeaks* p = nullptr; return p; }
    static void entry(const b3host::CallArgs& a, b3host::CallResult& r) {
        TrafficPeaks& m = *instance();
        m.next_(a, r);
        if ((a.gpr[0].w[0] & 0x01FFFFFFu) != kManager) return;
        const unsigned long long v = m.vblank_ ? m.vblank_() : 0ull;
        if (m.window_from_ == 0) m.window_from_ = v;
        ++m.window_frames_;
        if (v >= m.window_from_ + 600) {
            std::printf("traffic_peaks: VBlanks %llu-%llu: %d game frames (%.1f%%), traffic %d, bodies %d\n", m.window_from_, v,
                        m.window_frames_, 100.0 * m.window_frames_ / double(v - m.window_from_),
                        int(b3host::load<std::uint8_t>(kTraffic + kLive)), int(b3host::load<std::int32_t>(kManager + kBodies)));
            std::fflush(stdout);
            m.window_from_ = v;
            m.window_frames_ = 0;
        }
        Peaks now;
        now.bodies = b3host::load<std::int32_t>(kManager + kBodies);
        now.ends = b3host::load<std::int32_t>(kManager + kEnds);
        now.pairs = b3host::load<std::int32_t>(kManager + kPairs);
        now.live = b3host::load<std::uint8_t>(kTraffic + kLive);   // (a byte; +0x363AB the pool, 254)
        int n = 0;
        for (int i = 0; i < now.ends && i < 2448; ++i) {
            const b3host::gaddr e = kManager + kEndArray + 8u * std::uint32_t(i);
            n += b3host::load<std::uint8_t>(e + 6u) ? 1 : -1;
            now.open = std::max(now.open, n);
        }
        Peaks& p = m.peak_;
        if (now.bodies > p.bodies || now.open > p.open || now.pairs > p.pairs || now.live > p.live || now.ends > p.ends) {
            p.bodies = std::max(p.bodies, now.bodies);
            p.ends = std::max(p.ends, now.ends);
            p.open = std::max(p.open, now.open);
            p.pairs = std::max(p.pairs, now.pairs);
            p.live = std::max(p.live, now.live);
            std::printf("traffic_peaks: VBlank %llu: now bodies %d ends %d open %d pairs %d traffic %d; peaks bodies %d/1224 "
                        "open %d/256 pairs %d/256 traffic %d/254\n", m.vblank_ ? m.vblank_() : 0ull, now.bodies, now.ends, now.open,
                        now.pairs, now.live, p.bodies, p.open, p.pairs, p.live);
            std::fflush(stdout);
        }
    }
    HookEntry next_ = nullptr;
    std::function<unsigned long long()> vblank_;
    Peaks peak_;
    unsigned long long window_from_ = 0;
    int window_frames_ = 0;
};

}   // namespace b3native

#endif
