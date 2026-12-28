// pcm_tolerance.cpp -- soundc C6a: a sound output that cannot be bit-identical (SOUND OUTPUT Enhanced) measured against
// the exact one within stated tolerances. Both are raw s16 stereo 48 kHz of the same run (test_sound_contract --raw, or
// B3NATIVE_AUDIO_RAW), frame for frame.
//
//   build/pcm_tolerance <reference.raw> <candidate.raw> [--report]
//
// The checks (mono = (L + R) / 2; a block counts where the reference is above -50 dBFS RMS unless said). Tuned on the
// first measured pair (race, crash, music, takedown, crashnav, worldtour, Clean against Enhanced): up to 2 kHz the two
// agree within +-0.45 dB; above it Enhanced is brighter, smoothly (+0.5 dB at 3 kHz, +3 at 8, +7 at 12.8): the SPU2
// Gaussian's droop, which is what Enhanced removes. So:
//   alignment  each 100 ms block's cross-correlation peak (lags -8..8 samples) at lag 0 or +-1, in at least 99.9 % of
//              the blocks: a timing or rate error shows as a lag everywhere
//   level      each 10 ms block's RMS below 2 kHz (both through the same 2-pole low-pass) within +-1 dB of the
//              reference's, in at least 99 % of the blocks (the worst said)
//   spectrum   each second's 1/3-octave band levels (32768-point Hann FFT, bands above -60 dBFS): up to 2 kHz within
//              +-1 dB; 2 .. 12.5 kHz never darker than -1.5 dB nor brighter than +9 dB (the Gaussian's droop); each in
//              at least 99 % of the band-seconds; above 12.5 kHz reported only
//   silence    a 10 ms block below -70 dBFS in one output is below -50 dBFS in the other (nothing added, nothing lost)
// Last line "pcm_tolerance: PASS ..." or "pcm_tolerance: FAIL <checks> ..."; exit 0 / 1 (2: unreadable).
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

std::vector<float> read_mono(const char* path) {
    std::vector<float> m;
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return m;
    int16_t buf[2 * 4096];
    for (size_t n; (n = std::fread(buf, 4, 4096, f)) > 0;)
        for (size_t k = 0; k < n; ++k) m.push_back((float(buf[2 * k]) + float(buf[2 * k + 1])) * 0.5f / 32768.0f);
    std::fclose(f);
    return m;
}
// the same 2-pole (RBJ) low-pass at 2 kHz over a signal (the level check's: the band the two must agree in)
std::vector<float> lowpass(const std::vector<float>& x) {
    const double w = 2 * M_PI * 2000.0 / 48000.0, al = std::sin(w) / (2 * 0.7071), cw = std::cos(w);
    const double a0 = 1 + al, b0 = (1 - cw) / 2 / a0, b1 = (1 - cw) / a0, b2 = b0, a1 = -2 * cw / a0, a2 = (1 - al) / a0;
    std::vector<float> y(x.size());
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (size_t k = 0; k < x.size(); ++k) {
        const double v = b0 * x[k] + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x[k]; y2 = y1; y1 = v;
        y[k] = float(v);
    }
    return y;
}
double db(double rms) { return rms > 0 ? 20.0 * std::log10(rms) : -200.0; }
double rms(const std::vector<float>& x, size_t a, size_t n) {
    double s = 0;
    for (size_t k = a; k < a + n; ++k) s += double(x[k]) * x[k];
    return std::sqrt(s / double(n));
}

void fft(std::vector<std::complex<double>>& a) {   // radix 2, in place
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2 * M_PI / double(len);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1);
            for (size_t j = 0; j < len / 2; ++j) {
                const auto u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// band levels (dB) of one 32768-sample Hann-windowed piece: centres 50 Hz .. 20 kHz in thirds of an octave
std::vector<double> bands(const std::vector<float>& x, size_t a, std::vector<double>& centres) {
    constexpr size_t N = 32768;
    std::vector<std::complex<double>> v(N);
    for (size_t k = 0; k < N; ++k) v[k] = double(x[a + k]) * (0.5 - 0.5 * std::cos(2 * M_PI * double(k) / double(N - 1)));
    fft(v);
    std::vector<double> out;
    centres.clear();
    for (double c = 50.0; c <= 20000.0; c *= std::pow(2.0, 1.0 / 3.0)) {
        const double lo = c / std::pow(2.0, 1.0 / 6.0), hi = c * std::pow(2.0, 1.0 / 6.0);
        const size_t b0 = size_t(lo / 48000.0 * N), b1 = std::min(N / 2, size_t(hi / 48000.0 * N) + 1);
        double p = 0;
        for (size_t b = std::max<size_t>(b0, 1); b < b1; ++b) p += std::norm(v[b]);
        out.push_back(10.0 * std::log10(p / (N * N / 8.0) + 1e-30));   // (Hann's power: 3/8; a full-scale sine near 0 dB)
        centres.push_back(c);
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: pcm_tolerance <reference.raw> <candidate.raw> [--report]\n");
        return 2;
    }
    const bool report = argc > 3 && !std::strcmp(argv[3], "--report");
    const std::vector<float> r = read_mono(argv[1]), c = read_mono(argv[2]);
    if (r.empty() || c.empty()) {
        std::printf("pcm_tolerance: FAIL cannot read %s\n", r.empty() ? argv[1] : argv[2]);
        return 2;
    }
    const size_t n = std::min(r.size(), c.size());
    std::string fails;
    if (r.size() != c.size()) fails += " length";
    // alignment
    size_t al_blocks = 0, al_bad = 0;
    for (size_t a = 8; a + 4800 + 8 <= n; a += 4800) {
        if (db(rms(r, a, 4800)) < -50) continue;
        ++al_blocks;
        int best = 0;
        double bv = -1e300;
        for (int lag = -8; lag <= 8; ++lag) {
            double s = 0;
            for (size_t k = a; k < a + 4800; ++k) s += double(r[k]) * c[size_t(int64_t(k) + lag)];
            if (s > bv) { bv = s; best = lag; }
        }
        if (std::abs(best) > 1) ++al_bad;
    }
    // level (below 2 kHz) and silence (10 ms)
    const std::vector<float> rl = lowpass(r), cl = lowpass(c);
    size_t lv_blocks = 0, lv_bad = 0, si_bad = 0;
    double lv_worst = 0;
    for (size_t a = 0; a + 480 <= n; a += 480) {
        const double lr = db(rms(r, a, 480)), lc = db(rms(c, a, 480));
        if ((lr < -70 && lc > -50) || (lc < -70 && lr > -50)) ++si_bad;
        const double llr = db(rms(rl, a, 480)), llc = db(rms(cl, a, 480));
        if (llr < -50) continue;
        ++lv_blocks;
        const double d = std::fabs(llc - llr);
        lv_worst = std::max(lv_worst, d);
        if (d > 1.0) ++lv_bad;
    }
    // spectrum (each second)
    size_t sp_n = 0, sp_bad = 0;
    double sp_worst = 0, hi_sum = 0;
    size_t hi_n = 0;
    std::vector<double> centres;
    std::vector<double> bd_sum(40, 0), bd_min(40, 1e9), bd_max(40, -1e9);
    std::vector<size_t> bd_n(40, 0);
    for (size_t a = 0; a + 32768 <= n; a += 48000) {
        const std::vector<double> br = bands(r, a, centres), bc = bands(c, a, centres);
        for (size_t b = 0; b < br.size(); ++b) {
            if (br[b] < -60) continue;
            const double d = bc[b] - br[b];
            if (b < bd_sum.size()) { bd_sum[b] += d; bd_n[b]++; bd_min[b] = std::min(bd_min[b], d); bd_max[b] = std::max(bd_max[b], d); }
            if (centres[b] <= 2100) {
                ++sp_n;
                sp_worst = std::max(sp_worst, std::fabs(d));
                if (std::fabs(d) > 1.0) ++sp_bad;
            } else if (centres[b] <= 12600) {
                ++sp_n;
                if (d < -1.5 || d > 9.0) ++sp_bad;
            } else {
                hi_sum += d;
                ++hi_n;
            }
        }
    }
    if (al_bad * 1000 > al_blocks) fails += " alignment";
    if (lv_bad * 100 > lv_blocks) fails += " level";
    if (sp_bad * 100 > sp_n) fails += " spectrum";
    if (si_bad) fails += " silence";
    std::printf("pcm_tolerance: %zu / %zu frames; alignment %zu of %zu blocks off; level below 2 kHz %zu of %zu blocks over 1 dB (worst %.2f dB); "
                "spectrum %zu of %zu band-seconds outside (worst to 2 kHz %.2f dB), above 12.5 kHz %+.2f dB on average (%zu); silence %zu blocks\n",
                r.size(), c.size(), al_bad, al_blocks, lv_bad, lv_blocks, lv_worst, sp_bad, sp_n, sp_worst, hi_n ? hi_sum / double(hi_n) : 0.0,
                hi_n, si_bad);
    if (report)
        for (size_t b = 0; b < centres.size() && b < bd_sum.size(); ++b)
            if (bd_n[b]) std::printf("  band %7.0f Hz: %+6.2f dB on average, %+6.2f .. %+6.2f (%zu s)\n", centres[b], bd_sum[b] / double(bd_n[b]), bd_min[b], bd_max[b], bd_n[b]);
    if (report)
        std::printf("pcm_tolerance: tolerances: alignment +-1 sample (99.9 %%), level below 2 kHz +-1 dB (99 %%), spectrum to 2 kHz +-1 dB, "
                    "2-12.5 kHz -1.5..+9 dB (99 %%)\n");
    if (!fails.empty()) {
        std::printf("pcm_tolerance: FAIL%s\n", fails.c_str());
        return 1;
    }
    std::printf("pcm_tolerance: PASS\n");
    return 0;
}
