// hdr (GitHub #44): the HDR output's mapping (include/b3gfx/hdr_map.h; present.frag repeats it): nothing at or below
// SDR's white changes in either HIGHLIGHTS mode, Enhanced starts at SDR's slope and reaches the peak at the frame's
// brightest value (compressed below it with a low peak), Classic clips at white; scRGB's scale and HDR10's PQ curve (its
// round trip and fixed points); the Auto values.
#include "test.h"

#include <cmath>

#include "b3gfx/hdr_map.h"

namespace {
using namespace b3gfx::hdr;
bool near(float a, float b, float tol = 1e-4f) { return std::fabs(a - b) <= tol * std::max(1.0f, std::fabs(b)); }
}

TEST(below_white_is_sdr_in_both_modes) {
    for (bool enhanced : {false, true})
        for (bool srgb : {false, true}) {
            Map m;
            m.enhanced = enhanced;
            m.srgb_curve = srgb;
            for (float v = 0.0f; v <= 1.0f; v += 1.0f / 64.0f) {
                const Rgb o = map_linear({v, v * 0.5f, 0.0f}, m);
                CHECK(near(o[0], decode(v, srgb)) && near(o[1], decode(v * 0.5f, srgb)) && o[2] == 0.0f);
            }
            CHECK(near(map_linear({1, 1, 1}, m)[0], 1.0f));   // white is paper white
        }
    CHECK(near(decode(0.5f, false), std::pow(0.5f, 2.2f)));
    CHECK(near(decode(0.5f, true), 0.21404f, 1e-3f));   // sRGB's 0.5
}

TEST(classic_clips_at_white) {
    Map m;
    m.enhanced = false;
    const Rgb o = map_linear({1.9f, 1.3f, 0.5f}, m);
    CHECK(near(o[0], 1.0f) && near(o[1], 1.0f) && near(o[2], decode(0.5f, false)));
}

TEST(enhanced_reaches_the_peak_smoothly) {
    for (float peak : {400.0f, 600.0f, 1000.0f, 2000.0f, 4000.0f}) {
        Map m;
        m.paper_nits = 200.0f;
        m.peak_nits = peak;
        const float top = map_linear({m.present_scale, 0, 0}, m)[0];
        const float a = peak / 200.0f;
        if (a - 1.0f >= decode(m.present_scale, false) - 1.0f) CHECK(near(top, a, 1e-3f));   // room: the peak exactly
        else CHECK(top < a && top > 1.0f);                                                    // less: towards it
        // monotonic, continuous at white, and slope 1 just past it (no kink)
        float prev = 0.0f;
        for (float v = 0.0f; v <= m.present_scale + 1e-4f; v += 1.0f / 256.0f) {
            const float o = map_linear({v, 0, 0}, m)[0];
            CHECK(o >= prev);
            prev = o;
        }
        const float x = 1e-3f;
        const float lin = decode(1.0f + x, false);
        CHECK(near(map_linear({1.0f + x, 0, 0}, m)[0], lin, 2e-3f));
        CHECK(map_linear({m.present_scale * 1.2f, 0, 0}, m)[0] <= a + 1e-4f);   // never past the peak (bloom on top)
    }
    // a peak at or below paper white: nothing above white
    Map low;
    low.paper_nits = 300.0f;
    low.peak_nits = 300.0f;
    CHECK(near(map_linear({1.8f, 0, 0}, low)[0], 1.0f));
}

// an HDR400 panel: a peak 1.2 - 2 x paper white (Auto: the headroom x white). The highlights still climb from
// white (not flat at white), keep their order, use most of the room, and none is lost to a flat top early on
TEST(low_peak_is_not_flat) {
    for (float ratio : {1.2f, 1.5f, 1.67f, 2.0f}) {
        Map m;
        m.paper_nits = 240.0f;
        m.peak_nits = 240.0f * ratio;
        const float a = ratio;
        const float top = map_linear({m.present_scale, 0, 0}, m)[0];
        CHECK(top > 1.0f + 0.95f * (a - 1.0f) && top <= a + 1e-4f);   // most of the room used
        const float q1 = map_linear({1.1f, 0, 0}, m)[0], q2 = map_linear({1.3f, 0, 0}, m)[0], q3 = map_linear({1.6f, 0, 0}, m)[0];
        CHECK(1.0f < q1 && q1 < q2 && q2 < q3 && q3 < top);   // a gradient, not a flat block
        CHECK(q2 - 1.0f > 0.4f * (a - 1.0f));                  // a moderate highlight already clearly above white
    }
}

TEST(scrgb_and_pq) {
    const Rgb s = encode_scrgb({1, 0.5f, 0}, 200.0f);
    CHECK(near(s[0], 2.5f) && near(s[1], 1.25f) && s[2] == 0.0f);   // 1.0 = 80 nits
    CHECK(near(pq(10000.0f), 1.0f) && pq(0.0f) < 1e-6f);
    CHECK(near(pq(100.0f), 0.508f, 2e-3f));   // ST 2084's 100 nits
    for (float n : {0.5f, 10.0f, 80.0f, 203.0f, 1000.0f, 4000.0f}) CHECK(near(pq_nits(pq(n)), n, 1e-3f));
    const Rgb w = to_bt2020({1, 1, 1});   // white stays white
    CHECK(near(w[0], 1.0f, 1e-4f) && near(w[1], 1.0f, 1e-4f) && near(w[2], 1.0f, 1e-4f));
    const Rgb p = encode_pq({1, 1, 1}, 203.0f);
    CHECK(near(pq_nits(p[0]), 203.0f, 1e-2f) && near(p[0], p[2], 1e-4f));
}

TEST(auto_values) {
    CHECK(near(paper_nits(0, 0.0f), 200.0f));              // the window says nothing
    CHECK(near(paper_nits(0, 2.5f), 200.0f));              // Windows' SDR white 2.5 (scRGB) = 200 nits
    CHECK(near(paper_nits(0, 3.75f), 300.0f));
    CHECK(near(paper_nits(240, 2.5f), 240.0f) && near(paper_nits(20, 0), 80.0f));
    CHECK(near(peak_nits(0, 200.0f, 5.0f), 1000.0f));      // headroom 5 x white
    CHECK(near(peak_nits(0, 200.0f, 0.0f), 1000.0f));      // not known
    CHECK(near(peak_nits(0, 240.0f, 1.0f), 240.0f));       // reported, no room above white
    CHECK(near(peak_nits(0, 240.0f, 1.67f), 400.8f, 1e-3f));   // an HDR400 display at 240 nits white
    CHECK(near(peak_nits(1500, 200.0f, 5.0f), 1500.0f) && near(peak_nits(400, 500.0f, 0.0f), 500.0f));
}

TEST_MAIN("hdr: the HDR output's mapping (hdr_map.h)")
