#pragma once
// hdr (GitHub #44): the HDR output's mapping, the C++ form of present.frag's HDR branch (the unit tests check this one; the
// shader repeats it line for line). The game's frame is in GS units (gamma-encoded display values, 0..1 per blend) and the
// present doubles it (FrameParams::present_scale, 255/128): SDR clips the result at 1, so whatever the game drew at GS
// 128..255 (sun, lamps, glints, explosions) is white there, as on the PS2. HDR:
//   - up to 1 (SDR's white): the value through the display's curve (2.2, or sRGB's piecewise one) to linear, 1 = PAPER WHITE:
//     the game's colours, menus and HUD as in SDR, at the chosen brightness;
//   - above 1 (what SDR clips), per channel: Classic clips it (the SDR look at paper white); Enhanced adds it back over
//     white through a curve that starts at SDR's slope and reaches PEAK BRIGHTNESS at the frame's brightest value (a
//     low peak: compressed towards it), so a lamp glows instead of turning flat white;
//   - then scRGB (linear BT.709, 1.0 = 80 nits) or HDR10 (BT.2020, the ST 2084 PQ curve).
// Nothing below SDR's white changes, so there is no "inverse tone map" boost of the whole picture.
#include <algorithm>
#include <array>
#include <cmath>

namespace b3gfx::hdr {

enum class Output : int { kSdr = 0, kScrgb = 1, kPq = 2 };

using Rgb = std::array<float, 3>;

struct Map {
    float present_scale = 255.0f / 128.0f;   // the frame's factor (FrameParams::present_scale): its brightest value
    float paper_nits = 200.0f;               // SDR's white
    float peak_nits = 1000.0f;               // Enhanced's brightest
    bool enhanced = true;                    // HIGHLIGHTS: Enhanced (true) / Classic
    bool srgb_curve = false;                 // the display curve below white: sRGB's piecewise one (else 2.2)
};

constexpr float kScrgbNits = 80.0f;     // scRGB's 1.0
constexpr float kPqMaxNits = 10000.0f;  // ST 2084's 1.0

// an encoded value (0..1 SDR, above 1 the highlights) to linear, 1 = white
inline float decode(float v, bool srgb) {
    if (v <= 0.0f) return 0.0f;
    if (srgb && v <= 1.0f) return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    return std::pow(v, 2.2f);   // (sRGB's curve above 1: the same power as the display's 2.2 -- continuous enough at 1)
}

// Enhanced's curve for the part above white: x linear past 1 (0..e, e the frame's brightest), back as linear past white
// (0..a, a = peak / paper - 1); slope 1 at 0 (no kink at white), monotonic
inline float highlight(float x, float e, float a) {
    if (x <= 0.0f || a <= 0.0f) return 0.0f;
    if (a >= e) {   // more room than the frame needs: spread over it, reaching a at e
        const float t = std::min(x / e, 1.0f);
        return std::min(x + (a - e) * t * t, a);
    }
    return a * (1.0f - std::exp(-x / a));   // less: compressed towards a
}

// the frame's value (scene x present_scale, unclamped) to linear, 1 = paper white
inline Rgb map_linear(const Rgb& v, const Map& m) {
    const float e = std::max(decode(m.present_scale, false) - 1.0f, 0.25f);
    const float a = std::max(m.peak_nits / std::max(m.paper_nits, 1.0f) - 1.0f, 0.0f);
    Rgb o{};
    for (int i = 0; i < 3; ++i) {
        const float base = decode(std::min(v[i], 1.0f), m.srgb_curve);
        o[i] = base;
        if (m.enhanced && v[i] > 1.0f) o[i] += highlight(decode(v[i], false) - 1.0f, e, a);
    }
    return o;
}

// linear (1 = paper white) to scRGB's value
inline Rgb encode_scrgb(const Rgb& lin, float paper_nits) {
    const float k = paper_nits / kScrgbNits;
    return {lin[0] * k, lin[1] * k, lin[2] * k};
}

inline float pq(float nits) {   // ST 2084 inverse EOTF: nits -> 0..1
    constexpr float m1 = 2610.0f / 16384.0f, m2 = 2523.0f / 4096.0f * 128.0f;
    constexpr float c1 = 3424.0f / 4096.0f, c2 = 2413.0f / 4096.0f * 32.0f, c3 = 2392.0f / 4096.0f * 32.0f;
    const float y = std::pow(std::clamp(nits / kPqMaxNits, 0.0f, 1.0f), m1);
    return std::pow((c1 + c2 * y) / (1.0f + c3 * y), m2);
}
inline float pq_nits(float e) {   // ST 2084 EOTF: 0..1 -> nits (the tests' round trip)
    constexpr float m1 = 2610.0f / 16384.0f, m2 = 2523.0f / 4096.0f * 128.0f;
    constexpr float c1 = 3424.0f / 4096.0f, c2 = 2413.0f / 4096.0f * 32.0f, c3 = 2392.0f / 4096.0f * 32.0f;
    const float p = std::pow(std::clamp(e, 0.0f, 1.0f), 1.0f / m2);
    return kPqMaxNits * std::pow(std::max(p - c1, 0.0f) / (c2 - c3 * p), 1.0f / m1);
}

// BT.709 -> BT.2020 primaries (linear), ITU-R BT.2087
inline Rgb to_bt2020(const Rgb& c) {
    return {0.627404f * c[0] + 0.329283f * c[1] + 0.043313f * c[2],
            0.069097f * c[0] + 0.919540f * c[1] + 0.011362f * c[2],
            0.016391f * c[0] + 0.088013f * c[1] + 0.895595f * c[2]};
}

// linear (1 = paper white) to HDR10's value
inline Rgb encode_pq(const Rgb& lin, float paper_nits) {
    const Rgb w = to_bt2020(lin);
    return {pq(w[0] * paper_nits), pq(w[1] * paper_nits), pq(w[2] * paper_nits)};
}

// The settings' values to nits: 0 = Auto (the window's own: SDR white in scRGB units x 80, the headroom x white), else
// the row's; the defaults when the window says nothing
inline float paper_nits(int setting, float window_white_scrgb) {
    if (setting > 0) return float(std::clamp(setting, 80, 500));
    return window_white_scrgb > 0.0f ? std::clamp(window_white_scrgb * kScrgbNits, 80.0f, 500.0f) : 200.0f;
}
inline float peak_nits(int setting, float paper, float window_headroom) {
    if (setting > 0) return std::max(float(std::clamp(setting, 400, 10000)), paper);
    // (a headroom the window reports, 1.0 included -- no room above white: Enhanced as Classic -- else 1000 nits)
    return window_headroom > 0.0f ? std::max(window_headroom * paper, paper) : std::max(1000.0f, paper);
}

}   // namespace b3gfx::hdr
