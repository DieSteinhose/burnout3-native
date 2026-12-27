// spu2_lazy.cpp -- soundc (batch C, step C3): the SPU2 mixer's control mode evaluated lazily (spu2_mixer_impl.h,
// "soundc"). The control mode keeps, sample by sample, what the guest can observe (render_one_control); this gives the
// same state at every return without visiting every voice every sample:
//   - a voice jumps from one event to the next: an ADPCM fetch (the decode-ahead rule: a halfword is fetched in a sample
//     whose queue holds 12 samples or fewer, before the pitch counter steps), a block's end (its flags: ENDX, the loop,
//     the mute, the next block's entry and its loop-start flag), an envelope or sweep update (env_run: whole updates at a
//     time, as env_step would make them one tick after another);
//   - only the voices whose samples reach the guest -- core 0's wet bus, which B3ROUTE reads -- are rendered per sample
//     (lazy_wet); core 0's other voices still decode each halfword they fetch while their envelope is on (a voice may
//     join the bus at any write and brings its predictor and queue with it, as in the control mode);
//   - an IRQ from the output / MEMIN rings comes at a fixed phase (sd::ring_irq_pos) and ends the span there; a block
//     entry that hits an armed IRQA, or sound RAM only the full mixer writes (a trip), ends it at that sample: the voices
//     are taken back to the span's start and run again to just after it, so every voice stops at the same sample;
//   - the noise generator and the reverb's address walk by whole steps.
// Per sample still (render_one_control, one sample at a time): an armed IRQA inside an enabled reverb's work area (its
// accesses would hit it), and a reverb area the effect has not yet marked as written.
#include "spu2_mixer_impl.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>

namespace b3audio {
namespace {
constexpr uint32_t kLMask = Spu2MixerImpl::kRamBytes - 1;
constexpr uint32_t lfloor16(uint32_t a) { return a & (Spu2MixerImpl::kRamBytes - 16); }
constexpr int32_t lclamp16(int32_t v) { return v < -32768 ? -32768 : (v > 32767 ? 32767 : v); }
int g_lazy_default = -1;
std::atomic<uint64_t> g_spans{0}, g_sample_fallbacks{0};   // (lazy_stats)

// the pitch counter's m steps at rate p (as render_one_control's: counter += p, rd += counter >> 12, counter &= 0xFFF)
inline void step_counter(uint32_t& counter, uint32_t& rd, uint64_t p, uint64_t m) {
    const uint64_t acc = counter + p * m;
    rd += static_cast<uint32_t>(acc >> 12);
    counter = static_cast<uint32_t>(acc & 0xFFF);
}
// the sample (from cur) of the r-th fetch to come (r >= 1), with D = wr - rd queued and the counter at `counter`: one
// fetch at most a sample, made while the queue holds 12 samples or fewer; ~0: never (no pitch)
inline uint64_t fetch_time(int64_t D, uint32_t counter, uint64_t p, uint64_t cur, uint64_t r) {
    const int64_t target = 4 * static_cast<int64_t>(r) - 16 + D;   // the samples the counter must have consumed
    uint64_t need = cur;
    if (target > 0) {
        if (p == 0) return ~uint64_t{0};
        const uint64_t want = static_cast<uint64_t>(target) * 4096;
        need = cur + (want > counter ? (want - counter + p - 1) / p : 0);
    }
    return std::max(cur + r - 1, need);
}
// the fetches made in samples [cur, to) (to > cur)
inline uint64_t fetches_before(int64_t D, uint32_t counter, uint64_t p, uint64_t cur, uint64_t to) {
    const int64_t a = static_cast<int64_t>((counter + p * (to - 1 - cur)) >> 12);
    const int64_t num = 13 + a - D;
    const uint64_t need = num > 0 ? static_cast<uint64_t>((num + 3) / 4) : 0;
    return std::min(to - cur, need);
}
}  // namespace

bool lazy_wanted() {
    if (g_lazy_default >= 0) return g_lazy_default != 0;
    // soundc C4: on by default; B3_SOUND_MODEL=full keeps the per-sample control mode (the fall-back, for one release)
    static const bool on = [] {
        const char* e = std::getenv("B3_SOUND_MODEL");
        return !(e && std::string(e) == "full");
    }();
    return on;
}
void Spu2MixerImpl::set_lazy_default(int on) { g_lazy_default = on; }
void lazy_stats(uint64_t& spans, uint64_t& samples) {
    spans = g_spans.load();
    samples = g_sample_fallbacks.load();
}

// ---------------------------------------------------------------------------------------------------------------
// Envelopes and sweeps by whole updates

uint64_t Spu2MixerImpl::env_run(int32_t& level, uint32_t& cnt, int rate, bool dec, bool expo, uint64_t n, int stop_kind,
                                int32_t stop) {
    if (rate >= 0x7F || n == 0) return n;   // (env_step: no change, the counter included)
    const int shift = rate >> 2;
    const int32_t base = dec ? -8 + (rate & 3) : 7 - (rate & 3);
    const uint32_t cyc0 = 1u << (shift > 11 ? shift - 11 : 0);
    const int32_t step0 = base * (1 << (shift < 11 ? 11 - shift : 0));
    uint64_t used = 0;
    while (n > 0) {
        uint32_t cycles = cyc0;
        if (expo && !dec && level > 0x6000) cycles <<= 2;
        int32_t step = step0;
        if (expo && dec) step = (step * level) >> 15;
        const uint64_t f = cnt + 1 >= cycles ? 1 : cycles - cnt;   // the ticks to the next update
        if (f > n) {
            cnt += static_cast<uint32_t>(n);
            return used + n;
        }
        uint64_t u = 1 + (n - f) / cycles;   // the updates the ticks hold at this rate and step
        if (expo && dec && step != 0) u = 1;   // (the step follows the level)
        if (expo && !dec && level <= 0x6000 && step > 0)   // (the rate slows once the level passes 0x6000)
            u = std::min<uint64_t>(u, static_cast<uint64_t>((0x6000 - level) / step) + 1);
        if (stop_kind == 1 && step > 0 && level < stop)
            u = std::min<uint64_t>(u, static_cast<uint64_t>((stop - level + step - 1) / step));
        if (stop_kind == 2 && step < 0 && level > stop)
            u = std::min<uint64_t>(u, static_cast<uint64_t>((level - stop - step - 1) / -step));
        if (u == 0) u = 1;
        const uint64_t ticks = f + (u - 1) * cycles;
        n -= ticks;
        used += ticks;
        cnt = 0;
        level = static_cast<int32_t>(std::clamp<int64_t>(int64_t{level} + static_cast<int64_t>(u) * step, 0, 0x7FFF));
        if (stop_kind == 1 ? level >= stop : (stop_kind == 2 && level <= stop)) return used;
    }
    return used;
}

void Spu2MixerImpl::Adsr::ticks(uint64_t n) {
    while (n > 0 && phase != Off) {
        int rate = 0, kind = 0;
        bool dec = false, expo = false;
        int32_t lim = 0;
        switch (phase) {
        case Attack: rate = (adsr1 >> 8) & 0x7F; expo = adsr1 & 0x8000; kind = 1; lim = 0x7FFF; break;
        case Decay: rate = ((adsr1 >> 4) & 0xF) << 2; dec = expo = true; kind = 2; lim = ((adsr1 & 0xF) + 1) * 0x800; break;
        case Sustain: rate = (adsr2 >> 6) & 0x7F; dec = adsr2 & 0x4000; expo = adsr2 & 0x8000; break;
        default: rate = (adsr2 & 0x1F) << 2; dec = true; expo = adsr2 & 0x20; kind = 2; break;   // Release (to 0)
        }
        const auto reached = [&] { return kind == 1 ? level >= lim : (kind == 2 && level <= lim); };
        if (reached()) {   // (tick() checks after its step: the change of phase comes with the next tick)
            tick();
            --n;
            continue;
        }
        n -= env_run(level, cnt, rate, dec, expo, n, kind, lim);
        if (!reached()) return;
        if (phase == Attack) { phase = Decay; cnt = 0; }   // tick()'s changes of phase, after the update that reached it
        else if (phase == Decay) { phase = Sustain; cnt = 0; }
        else mute();
    }
}

void Spu2MixerImpl::Volume::ticks(uint64_t n) {
    if (n == 0 || !(reg & 0x8000)) return;
    const bool expo = reg & 0x4000, dec = reg & 0x2000;
    const bool neg = (expo && dec) ? level < 0 : (reg & 0x1000) != 0;   // (the same every tick after the first)
    int32_t mag = std::min(level < 0 ? -level : level, 0x7FFF);
    env_run(mag, cnt, reg & 0x7F, dec, expo, n);
    level = neg ? -mag : mag;
}

void Spu2MixerImpl::noise_ticks(Core& k, uint64_t n) {
    const int32_t step = (k.noise_clk & 3) + 4;
    while (n > 0) {
        if (k.noise_timer < 0) {   // (never after a step: the period added twice covers it)
            noise_tick(k);
            --n;
            continue;
        }
        const uint64_t m = static_cast<uint64_t>(k.noise_timer / step) + 1;   // the tick that takes the timer below 0
        if (m > n) {
            k.noise_timer -= static_cast<int32_t>(n) * step;
            return;
        }
        k.noise_timer -= static_cast<int32_t>(m - 1) * step;
        noise_tick(k);
        n -= m;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Voices

uint32_t Spu2MixerImpl::lazy_enter(Voice& v, uint32_t addr, bool& dirty) {
    v.block = lfloor16(addr);
    uint32_t irq = 0;
    for (int c = 0; c < 2; ++c)
        if (core_[c].irq_enable && core_[c].irqa == v.block) irq |= 1u << c;
    dirty = dirty_block(v.block);
    if ((ram_[v.block + 1] & 4) && !v.lsax_written) v.lsax = v.block;   // LOOP/START
    v.nax = v.block + 2;
    return irq;
}

namespace {
void note_event(Spu2MixerImpl::LazyEvent& ev, uint64_t at, uint32_t irq, bool dirty, uint32_t block, int voice) {
    if (at > ev.at) return;
    if (at < ev.at) ev = Spu2MixerImpl::LazyEvent{};
    ev.at = at;
    ev.irq |= irq;
    if (dirty && (!ev.dirty || voice > ev.voice)) {   // (the trip's voice: the last in voice order, as enter_block leaves it)
        ev.dirty = true;
        ev.block = block;
        ev.voice = voice;
    }
}
}  // namespace

// A block whose end leads back to itself with nothing to see on the way: LOOP/END to a loop start in this block, no
// mute (the envelope off, or the repeat flag), no armed IRQA on it, not sound RAM only the full mixer writes
bool Spu2MixerImpl::self_loop(const Voice& v, uint32_t blk) const {
    const uint8_t flags = ram_[blk + 1];
    if (!(flags & 1) || lfloor16(v.lsax & kLMask) != blk) return false;
    if (!(flags & 2) && v.env.phase != Adsr::Off) return false;
    for (const Core& k : core_)
        if (k.irq_enable && k.irqa == blk) return false;
    return !dirty_block(blk);
}

// A voice whose samples nobody reads (not in core 0's wet bus) over samples [from, to), event by event; it stops right
// after the sample of its first event (a block entry hitting an armed IRQA or sound RAM only the full mixer writes)
void Spu2MixerImpl::lazy_voice(Core& k, int c, int vi, uint64_t from, uint64_t to, LazyEvent& ev) {
    Voice& v = k.v[vi];
    const uint64_t p = std::min<uint32_t>(v.pitch, 0x4000);
    uint64_t cur = from;
    while (cur < to) {
        const int64_t D = static_cast<int64_t>(static_cast<int32_t>(v.wr - v.rd));
        const uint32_t blk = v.block;
        const bool samples = c == 0 && v.env.phase != Adsr::Off;
        if (!samples && self_loop(v, blk)) {   // a block that loops to itself (the silent loop RWA parks voices on): at once
            const uint64_t k_fetch = fetches_before(D, v.counter, p, cur, to);
            const uint64_t idx = (v.nax - blk - 2) / 2 + k_fetch;   // (the halfword, counted from this block's first)
            if (idx >= 7) {   // its end reached at least once: ENDX, the loop start's latch (no mute: see self_loop)
                k.endx |= 1u << vi;
                if ((ram_[blk + 1] & 4) && !v.lsax_written) v.lsax = blk;
            }
            for (uint64_t i = 0; i < std::min<uint64_t>(4 * k_fetch, 32); ++i) v.q[(v.wr + i) & 31] = 0;
            v.wr += static_cast<uint32_t>(4 * k_fetch);
            v.nax = blk + 2 + static_cast<uint32_t>(2 * (idx % 7));
            v.env.ticks(to - cur);
            step_counter(v.counter, v.rd, p, to - cur);
            cur = to;
            break;
        }
        // the fetches to come up to this block's end (the r-th ends it), or just the next one when it decodes samples
        const uint64_t r = samples ? 1 : (blk + 16 - v.nax) / 2;
        const uint64_t jr = fetch_time(D, v.counter, p, cur, r);
        if (jr >= to) {   // no block end before `to`: the fetches in between, then the rest
            const uint64_t k_fetch = samples ? 0 : fetches_before(D, v.counter, p, cur, to);
            if (k_fetch > 0) {
                for (uint64_t i = 0; i < std::min<uint64_t>(4 * k_fetch, 32); ++i) v.q[(v.wr + i) & 31] = 0;
                v.wr += static_cast<uint32_t>(4 * k_fetch);
                v.nax += static_cast<uint32_t>(2 * k_fetch);
            }
            v.env.ticks(to - cur);
            step_counter(v.counter, v.rd, p, to - cur);
            cur = to;
            break;
        }
        // the samples before the fetch at jr (and the r - 1 fetches among them: no samples), then sample jr
        v.env.ticks(jr - cur);
        step_counter(v.counter, v.rd, p, jr - cur);
        if (samples) {   // (one fetch: its samples, unless the envelope ended in the samples before it)
            int16_t s4[4] = {0, 0, 0, 0};
            if (v.env.phase != Adsr::Off) decode_halfword(&ram_[blk], static_cast<int>((v.nax - blk) / 2 - 1), v.h1, v.h2, s4);
            for (int i = 0; i < 4; ++i) v.q[(v.wr + i) & 31] = s4[i];
        } else {
            for (uint64_t i = 0; i < std::min<uint64_t>(4 * r, 32); ++i) v.q[(v.wr + i) & 31] = 0;
        }
        v.wr += static_cast<uint32_t>(4 * r);
        v.nax += static_cast<uint32_t>(2 * r);
        bool stop = false;
        if (v.nax >= blk + 16) {   // decode_next's block end
            const uint8_t flags = ram_[blk + 1];
            uint32_t next = blk + 16;
            if (flags & 1) {   // LOOP/END
                k.endx |= 1u << vi;
                next = v.lsax;
                if (!(flags & 2)) v.env.mute();
            }
            bool dirty = false;
            const uint32_t irq = lazy_enter(v, next & kLMask, dirty);
            if (irq || dirty) {
                note_event(ev, jr, irq, dirty, v.block, c * 24 + vi);
                stop = true;
            }
        }
        v.env.ticks(1);   // the rest of sample jr: the envelope's tick, the counter's step
        step_counter(v.counter, v.rd, p, 1);
        cur = jr + 1;
        if (stop) break;
    }
    v.vol[0].ticks(cur - from);   // the sweeps: first in each sample, independent of the rest
    v.vol[1].ticks(cur - from);
}

// Core 0's wet-bus voices (obs) sample by sample, as render_one_control renders them, and the bus's rings; returns the
// end reached: `to`, or just after the sample of a wet voice's first event
uint64_t Spu2MixerImpl::lazy_wet(uint64_t from, uint64_t to, uint32_t obs, LazyEvent& ev) {
    Core& k = core_[0];
    const bool noise = (k.non & obs) != 0;
    for (uint64_t s = from; s < to; ++s) {
        const uint32_t pos = static_cast<uint32_t>(s & 511);
        if (noise) noise_tick(k);
        int32_t wl = 0, wr = 0;
        bool hit = false;
        for (uint32_t bits = obs; bits != 0; bits &= bits - 1) {
            const int vi = __builtin_ctz(bits);
            Voice& v = k.v[vi];
            if (v.vol[0].sweeping()) v.vol[0].tick();
            if (v.vol[1].sweeping()) v.vol[1].tick();
            if (v.wr - v.rd <= kDecodeAhead) {   // decode_next (samples: core 0)
                const uint32_t blk = v.block;
                int16_t s4[4] = {0, 0, 0, 0};
                if (v.env.phase != Adsr::Off) decode_halfword(&ram_[blk], static_cast<int>((v.nax - blk) / 2 - 1), v.h1, v.h2, s4);
                for (int i = 0; i < 4; ++i) v.q[(v.wr + i) & 31] = s4[i];
                v.wr += 4;
                v.nax += 2;
                if (v.nax >= blk + 16) {
                    const uint8_t flags = ram_[blk + 1];
                    uint32_t next = blk + 16;
                    if (flags & 1) {
                        k.endx |= 1u << vi;
                        next = v.lsax;
                        if (!(flags & 2)) v.env.mute();
                    }
                    bool dirty = false;
                    const uint32_t irq = lazy_enter(v, next & kLMask, dirty);
                    if (irq || dirty) {
                        note_event(ev, s, irq, dirty, v.block, vi);
                        hit = true;
                    }
                }
            }
            v.outx = 0;
            if (v.env.phase != Adsr::Off) {
                const int32_t smp = ((k.non >> vi) & 1) ? static_cast<int16_t>(k.noise_level)
                                                        : gauss((v.counter >> 4) & 0xFF, v.q[v.rd & 31], v.q[(v.rd + 1) & 31],
                                                                v.q[(v.rd + 2) & 31], v.q[(v.rd + 3) & 31]);
                v.env.tick();
                v.outx = (smp * v.env.level) >> 15;
            }
            uint32_t step = v.pitch;
            if (step > 0x3FFF) step = 0x4000;
            v.counter += step;
            v.rd += v.counter >> 12;
            v.counter &= 0xFFF;
            if (v.outx != 0) {
                const uint32_t bit = 1u << vi;
                if (k.vmix[2] & bit) wl += (v.outx * v.vol[0].level) >> 15;
                if (k.vmix[3] & bit) wr += (v.outx * v.vol[1].level) >> 15;
            }
        }
        wr16(0x1400 + pos, lclamp16(wl));
        wr16(0x1600 + pos, lclamp16(wr));
        if (hit) return s + 1;
    }
    return to;
}

// ---------------------------------------------------------------------------------------------------------------
// Spans

bool Spu2MixerImpl::lazy_needs_samples() const {
    for (const Core& k : core_) {
        if (k.pmon != 0) return true;   // (the control mode trips when PMON is set: never here)
        if (!k.fx_enable) continue;
        const uint32_t esa = (k.esa >> 1) & 0xFFFFF, eea = (k.eea >> 1) & 0xFFFFF;
        if (eea < esa) continue;
        // a work area not yet marked written (mark_reverb_dirty, at the next even sample, may trip a voice under it)
        const uint32_t lo = esa * 2, hi = (eea + 1) * 2;
        bool marked = false;
        for (const auto& r : rev_dirty_) marked = marked || (lo >= r.first && hi <= r.second);
        if (!marked) return true;
        // an armed IRQA inside it: the reverb's accesses (reverb_touches) may hit it
        for (const Core& c : core_) {
            const uint32_t w = (c.irqa & kLMask) >> 1;
            if (c.irq_enable && !(c.irqa & 1) && w >= esa && w <= eea) return true;
        }
    }
    return false;
}

void Spu2MixerImpl::lazy_span(uint64_t to) {
    const uint64_t from = t_;
    for (const Core& k : core_)   // a ring IRQ: the span ends with its sample
        if (k.irq_enable)
            if (const int pos = sd::ring_irq_pos(k.irqa); pos >= 0) {
                const uint64_t s = from + ((static_cast<uint64_t>(pos) - (from & 511)) & 511);
                if (s < to) to = s + 1;
            }
    // the voices rendered sample by sample: core 0's wet-bus voices whose envelope is on (one that is off adds nothing to
    // the bus and cannot come on before the next write: it walks with the others; its OUTX is 0 as the control mode
    // sets it); libsd's start puts every voice in the bus, so most of them are silent ones
    uint32_t obs = 0;
    for (int vi = 0; vi < 24; ++vi) {
        Voice& v = core_[0].v[vi];
        if (!(((core_[0].vmix[2] | core_[0].vmix[3]) >> vi) & 1)) continue;
        if (v.env.phase != Adsr::Off) obs |= 1u << vi;
        else v.outx = 0;
    }
    std::array<Voice, 48> saved;
    for (int c = 0; c < 2; ++c) std::copy(core_[c].v.begin(), core_[c].v.end(), saved.begin() + 24 * c);
    const uint32_t endx0[2] = {core_[0].endx, core_[1].endx};
    // the voices nobody hears through the guest: to `to`, or (taken back) to just after the first event among them
    LazyEvent ev;
    const auto others = [&](uint64_t end, LazyEvent& e) {
        for (int c = 0; c < 2; ++c)
            for (int vi = 0; vi < 24; ++vi)
                if (!(c == 0 && ((obs >> vi) & 1))) lazy_voice(core_[c], c, vi, from, end, e);
    };
    const auto take_back = [&] {
        for (int c = 0; c < 2; ++c)
            for (int vi = 0; vi < 24; ++vi)
                if (!(c == 0 && ((obs >> vi) & 1))) core_[c].v[vi] = saved[24 * c + vi];
        core_[0].endx = (core_[0].endx & obs) | (endx0[0] & ~obs);   // (the wet voices' bits are theirs)
        core_[1].endx = endx0[1];
    };
    others(to, ev);
    if (ev.at != ~uint64_t{0} && ev.at + 1 < to) {
        take_back();
        to = ev.at + 1;
        ev = LazyEvent{};
        others(to, ev);
    }
    // the wet bus, sample by sample; an earlier event of its own: the others again, to there
    bool noise0 = false;
    if (obs) {
        noise0 = (core_[0].non & obs) != 0;
        LazyEvent evw;
        const uint64_t end = lazy_wet(from, to, obs, evw);
        if (end < to) {
            take_back();
            to = end;
            ev = LazyEvent{};
            others(to, ev);
        }
        if (evw.at != ~uint64_t{0}) note_event(ev, evw.at, evw.irq, evw.dirty, evw.block, evw.voice);
    } else {
        for (uint64_t s = from; s < std::min(to, from + 512); ++s) {   // (the bus's rings, silent)
            wr16(0x1400 + static_cast<uint32_t>(s & 511), 0);
            wr16(0x1600 + static_cast<uint32_t>(s & 511), 0);
        }
    }
    // the noise generators, the reverb's address walk (every even sample)
    const uint64_t n = to - from;
    for (int c = 0; c < 2; ++c) {
        Core& k = core_[c];
        if (!(c == 0 && noise0)) noise_ticks(k, n);
        const uint64_t evens = (to + 1) / 2 - (from + 1) / 2;   // even samples in [from, to)
        if (evens == 0) continue;
        const uint32_t esa = (k.esa >> 1) & 0xFFFFF, eea = (k.eea >> 1) & 0xFFFFF;
        if (eea < esa) {
            k.rev_cur = esa;
            continue;
        }
        uint32_t r = (k.rev_cur + 1 > eea || k.rev_cur < esa) ? esa : k.rev_cur + 1;
        const uint64_t size = uint64_t{eea} - esa + 1;
        r = esa + static_cast<uint32_t>((uint64_t{r} - esa + (evens - 1)) % size);
        k.rev_cur = r;
    }
    // the last sample's events: a block entry's IRQ or trip, the ring IRQs
    const uint64_t last = to - 1;
    if (ev.at == last) {
        for (int c = 0; c < 2; ++c)
            if (((ev.irq >> c) & 1) && core_[c].irq_enable) {
                core_[c].irq_enable = false;
                pending_ |= 1u << c;
            }
        if (ev.dirty) {
            trip("a voice entered sound RAM only the full mixer writes");
            trip_block_ = ev.block;
            trip_voice_ = ev.voice;
        }
    }
    for (int c = 0; c < 2; ++c) {
        Core& k = core_[c];
        if (k.irq_enable && sd::ring_irq_pos(k.irqa) == static_cast<int>(last & 511)) {
            k.irq_enable = false;
            pending_ |= 1u << c;
        }
    }
    t_ = to;
}

void Spu2MixerImpl::advance_lazy(uint64_t t, bool stop_at_irq) {
    while (t_ < t && !trip_ && !(stop_at_irq && pending_ != 0)) {
        if (lazy_needs_samples()) {
            render_one_control();
            g_sample_fallbacks.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        lazy_span(t);
        g_spans.fetch_add(1, std::memory_order_relaxed);
    }
}

}  // namespace b3audio
