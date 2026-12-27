// test_mip_chain.cpp -- include/b3gfx/mip_chain.h: the mip chain Direct3D 12 gets made on the CPU (d3dmips), no GPU
#include "b3gfx/mip_chain.h"
#include "test.h"

#include <cstdint>
#include <vector>

namespace {
// an RGBA picture whose texel (x, y) is (x * 8, y * 8, (x + y) & 255, 255 - x), so every average is known
std::vector<std::uint8_t> ramp(int w, int h) {
    std::vector<std::uint8_t> p(std::size_t(w) * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::uint8_t* t = &p[(std::size_t(y) * w + x) * 4];
            t[0] = std::uint8_t(x * 8);
            t[1] = std::uint8_t(y * 8);
            t[2] = std::uint8_t((x + y) & 255);
            t[3] = std::uint8_t(255 - x);
        }
    return p;
}

// every level present, each half the one above (a side held at 1), the last 1 x 1, each texel the rounded 2 x 2 average
bool check_chain(int w, int h) {
    const std::vector<std::uint8_t> l0 = ramp(w, h);
    const std::vector<b3gfx::MipLevel> c = b3gfx::cpu_mip_chain(w, h, l0.data());
    if (c.size() + 1 != b3gfx::chain_levels(std::uint32_t(w), std::uint32_t(h))) return false;
    if (c.empty()) return w == 1 && h == 1;
    if (c.back().w != 1 || c.back().h != 1) return false;
    int pw = w, ph = h;
    const std::uint8_t* prev = l0.data();
    for (const b3gfx::MipLevel& m : c) {
        if (m.w != (pw / 2 > 0 ? pw / 2 : 1) || m.h != (ph / 2 > 0 ? ph / 2 : 1)) return false;
        if (m.rgba.size() != std::size_t(m.w) * m.h * 4) return false;
        for (int y = 0; y < m.h; ++y)
            for (int x = 0; x < m.w; ++x)
                for (int ch = 0; ch < 4; ++ch) {
                    unsigned s = 0;
                    for (int dy = 0; dy < 2; ++dy)
                        for (int dx = 0; dx < 2; ++dx) {
                            const int sx = 2 * x + dx < pw ? 2 * x + dx : pw - 1, sy = 2 * y + dy < ph ? 2 * y + dy : ph - 1;
                            s += prev[(std::size_t(sy) * pw + sx) * 4 + ch];
                        }
                    if (m.rgba[(std::size_t(y) * m.w + x) * 4 + ch] != std::uint8_t((s + 2) / 4)) return false;
                }
        pw = m.w;
        ph = m.h;
        prev = m.rgba.data();
    }
    return true;
}
}  // namespace

TEST(levels_counted_down_to_1x1) {
    CHECK(b3gfx::chain_levels(32, 8) == 6u);
    CHECK(b3gfx::chain_levels(8, 32) == 6u);
    CHECK(b3gfx::chain_levels(1, 16) == 5u);
    CHECK(b3gfx::chain_levels(1, 1) == 1u);
    CHECK(b3gfx::chain_levels(37, 11) == 6u);
}

TEST(wide_32x8_every_level_filled) {   // the spark texture whose 2 x 1 and 1 x 1 read back empty on Direct3D 12
    CHECK(check_chain(32, 8));
    const std::vector<std::uint8_t> l0(32 * 8 * 4, 200);
    const auto c = b3gfx::cpu_mip_chain(32, 8, l0.data());
    CHECK(c.size() == 5u);
    CHECK(c[3].w == 2);
    CHECK(c[3].h == 1);
    CHECK(int(c[3].rgba[0]) == 200);   // (not zero: the levels Direct3D 12's blit left empty)
    CHECK(int(c[4].rgba[3]) == 200);
}

TEST(tall_8x32) { CHECK(check_chain(8, 32)); }

TEST(one_wide_1xN) {
    CHECK(check_chain(1, 16));
    CHECK(check_chain(16, 1));
}

TEST(odd_sizes) {
    CHECK(check_chain(37, 11));
    CHECK(check_chain(3, 5));
}

TEST(known_averages) {   // 2 x 2 -> 1 x 1: (10 + 20 + 30 + 41) / 4 = 25.25 -> 25; (0 + 0 + 1 + 1) / 4 = 0.5 -> 1 (rounded to nearest)
    const std::uint8_t l0[16] = {10, 0, 255, 0, 20, 0, 255, 0, 30, 1, 255, 0, 41, 1, 254, 0};
    const auto c = b3gfx::cpu_mip_chain(2, 2, l0);
    CHECK(c.size() == 1u);
    CHECK(int(c[0].rgba[0]) == 25);
    CHECK(int(c[0].rgba[1]) == 1);
    CHECK(int(c[0].rgba[2]) == 255);
    CHECK(int(c[0].rgba[3]) == 0);
}

TEST(no_picture_no_levels) {
    CHECK(b3gfx::cpu_mip_chain(0, 8, nullptr).empty());
    CHECK(b3gfx::cpu_mip_chain(1, 1, std::vector<std::uint8_t>(4, 1).data()).empty());
}

TEST_MAIN("mip_chain: the mip chain made on the CPU for Direct3D 12 (include/b3gfx/mip_chain.h)")
