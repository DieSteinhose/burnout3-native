// mip_chain.h -- a texture's generated mip chain, counted and (Direct3D 12) made on the CPU (d3dmips).
// chain_levels: a generated chain's level count, down to 1 x 1 (each level half the one above, a side held at 1).
// cpu_mip_chain: the levels after level 0, each the 2 x 2 average of the one above (a side of 1 or an odd last column /
// row reads its edge texel again), rounded to nearest -- what the GPU's linear blits make on Vulkan. b3gfx_sdl.cpp
// uploads them as a given chain on Direct3D 12, where SDL's blit into a level whose source has a side of 1 writes nothing.
// Header-only and GPU-free (tests/test_mip_chain.cpp).
#ifndef B3GFX_MIP_CHAIN_H
#define B3GFX_MIP_CHAIN_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace b3gfx {

inline std::uint32_t chain_levels(std::uint32_t w, std::uint32_t h) {
    std::uint32_t n = 1;
    for (std::uint32_t m = std::max(w, h); m > 1; m >>= 1) ++n;
    return n;
}

struct MipLevel {
    int w = 0, h = 0;
    std::vector<std::uint8_t> rgba;   // w x h x 4
};

// levels 1 .. chain_levels - 1 of the RGBA picture l0 (w x h)
inline std::vector<MipLevel> cpu_mip_chain(int w, int h, const std::uint8_t* l0) {
    std::vector<MipLevel> out;
    if (w <= 0 || h <= 0 || !l0) return out;
    const std::uint32_t n = chain_levels(std::uint32_t(w), std::uint32_t(h));
    int pw = w, ph = h;
    const std::uint8_t* prev = l0;
    out.reserve(n > 0 ? n - 1 : 0);
    for (std::uint32_t k = 1; k < n; ++k) {
        MipLevel m;
        m.w = std::max(1, pw / 2);
        m.h = std::max(1, ph / 2);
        m.rgba.resize(std::size_t(m.w) * std::size_t(m.h) * 4);
        for (int y = 0; y < m.h; ++y)
            for (int x = 0; x < m.w; ++x) {
                const int x0 = std::min(2 * x, pw - 1), x1 = std::min(2 * x + 1, pw - 1);
                const int y0 = std::min(2 * y, ph - 1), y1 = std::min(2 * y + 1, ph - 1);
                for (int c = 0; c < 4; ++c) {
                    const unsigned sum = unsigned(prev[(std::size_t(y0) * pw + x0) * 4 + c]) + prev[(std::size_t(y0) * pw + x1) * 4 + c] +
                                         prev[(std::size_t(y1) * pw + x0) * 4 + c] + prev[(std::size_t(y1) * pw + x1) * 4 + c];
                    m.rgba[(std::size_t(y) * m.w + x) * 4 + c] = std::uint8_t((sum + 2) / 4);
                }
            }
        out.push_back(std::move(m));
        pw = out.back().w;
        ph = out.back().h;
        prev = out.back().rgba.data();
    }
    return out;
}

}  // namespace b3gfx

#endif
