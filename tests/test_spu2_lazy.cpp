// soundc (batch C, step C3): the lazy control mode's building blocks against the per-tick ones they stand for
// (src/audio/spu2_lazy.cpp): env_run against env_step one tick at a time, Adsr::ticks against tick(), Volume::ticks
// against tick(), on random states, rates and lengths -- every field equal (level, counter, phase). The whole lazy
// model against the full mixer is test_spu2_split's split_lazy_* (the random workload, check mode at every run()).
#include "test.h"

#include "../src/audio/spu2_mixer_impl.h"

#include <cstdint>
#include <cstdio>

namespace {

using b3audio::Spu2MixerImpl;

struct Rng {
    uint64_t s = 0x9E3779B97F4A7C15ull;
    uint32_t next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return static_cast<uint32_t>(s >> 11);
    }
    uint32_t below(uint32_t n) { return next() % n; }
};

// n ticks, a tick at a time; stops after the tick that reaches `stop` (as env_run), returns the ticks taken
uint64_t env_ref(int32_t& level, uint32_t& cnt, int rate, bool dec, bool expo, uint64_t n, int kind, int32_t stop) {
    for (uint64_t k = 0; k < n; ++k) {
        Spu2MixerImpl::env_step(level, cnt, rate, dec, expo);
        if (kind == 1 ? level >= stop : (kind == 2 && level <= stop)) return k + 1;
    }
    return n;
}

}  // namespace

TEST(env_run_equals_env_step) {
    Rng r;
    int differ = 0;
    for (int i = 0; i < 200000; ++i) {
        const int rate = static_cast<int>(r.below(0x80));
        const bool dec = r.below(2), expo = r.below(2);
        const int32_t level0 = r.below(4) == 0 ? (r.below(2) ? 0 : 0x7FFF) : static_cast<int32_t>(r.below(0x8000));
        const uint32_t cnt0 = r.below(8) == 0 ? r.below(40000) : r.below(8);
        const uint64_t n = r.below(4) == 0 ? r.below(200000) : r.below(300);
        int kind = static_cast<int>(r.below(3));
        int32_t stop = static_cast<int32_t>(r.below(0x8000));
        if (kind == 1 && level0 >= stop) kind = 0;   // (callers never ask for a stop already reached)
        if (kind == 2 && level0 <= stop) kind = 0;
        int32_t la = level0, lb = level0;
        uint32_t ca = cnt0, cb = cnt0;
        const uint64_t ua = Spu2MixerImpl::env_run(la, ca, rate, dec, expo, n, kind, stop);
        const uint64_t ub = env_ref(lb, cb, rate, dec, expo, n, kind, stop);
        if (la != lb || ca != cb || ua != ub) {
            if (++differ <= 5)
                std::printf("  differs: rate %d dec %d expo %d level %d cnt %u n %llu stop %d/%d: %d/%u/%llu, ticked %d/%u/%llu\n", rate, dec,
                            expo, level0, cnt0, (unsigned long long)n, kind, stop, la, ca, (unsigned long long)ua, lb, cb,
                            (unsigned long long)ub);
        }
    }
    CHECK(differ == 0);
}

TEST(adsr_ticks_equal_tick) {
    Rng r;
    int differ = 0;
    for (int i = 0; i < 100000; ++i) {
        Spu2MixerImpl::Adsr a;
        a.adsr1 = static_cast<uint16_t>(r.next());
        a.adsr2 = static_cast<uint16_t>(r.next());
        a.phase = static_cast<Spu2MixerImpl::Adsr::Phase>(r.below(5));
        a.level = a.phase == Spu2MixerImpl::Adsr::Off ? 0 : static_cast<int32_t>(r.below(0x8000));
        a.cnt = r.below(4) == 0 ? r.below(20000) : r.below(4);
        if (r.below(3) == 0) {   // RWA's own: attack 0 / 0x1B, decay 0xF, sustain level 0xF; ADSR2 7 (or create's 0x000F / 5)
            a.adsr1 = static_cast<uint16_t>((r.below(2) ? 0x1B : 0) << 8 | 0xFF);
            a.adsr2 = 7;
        }
        Spu2MixerImpl::Adsr b = a;
        const uint64_t n = r.below(4) == 0 ? r.below(100000) : r.below(600);
        a.ticks(n);
        for (uint64_t k = 0; k < n; ++k) b.tick();
        if (a.phase != b.phase || a.level != b.level || a.cnt != b.cnt) {
            if (++differ <= 5)
                std::printf("  differs: adsr %04X/%04X n %llu: phase %d/%d level %d/%d cnt %u/%u\n", a.adsr1, a.adsr2,
                            (unsigned long long)n, a.phase, b.phase, a.level, b.level, a.cnt, b.cnt);
        }
    }
    CHECK(differ == 0);
}

TEST(volume_ticks_equal_tick) {
    Rng r;
    int differ = 0;
    for (int i = 0; i < 100000; ++i) {
        Spu2MixerImpl::Volume a;
        a.reg = static_cast<uint16_t>(r.next());
        if (r.below(2)) a.reg |= 0x8000;   // (sweeping)
        if (r.below(3) == 0)   // RWA's sweep: linear up 0x8000 | R, down 0xA000 | R + 1, phase inverted | 0x1000
            a.reg = static_cast<uint16_t>((r.below(2) ? 0x8000 : 0xA000) | (r.below(2) ? 0x1000 : 0) | (0x1F + r.below(0x25)));
        a.level = static_cast<int32_t>(r.below(0x10000)) - 0x8000;
        a.cnt = r.below(4) == 0 ? r.below(20000) : r.below(4);
        Spu2MixerImpl::Volume b = a;
        const uint64_t n = r.below(4) == 0 ? r.below(100000) : r.below(600);
        a.ticks(n);
        for (uint64_t k = 0; k < n; ++k) b.tick();
        if (a.level != b.level || a.cnt != b.cnt) {
            if (++differ <= 5)
                std::printf("  differs: reg %04X n %llu: level %d/%d cnt %u/%u\n", a.reg, (unsigned long long)n, a.level, b.level, a.cnt, b.cnt);
        }
    }
    CHECK(differ == 0);
}

TEST_MAIN("spu2_lazy (the lazy control mode's whole-update steps against the per-tick ones)")
