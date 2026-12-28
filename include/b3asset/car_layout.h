// car_layout.h -- carmods1: which vehicle files (PVEH/*.BGV / .BTV) the port's readers and the game take, from the header
// bytes alone (header-only, so the mod overlay, src/b3mod, can refuse a car file without linking the asset readers).
//   - The version word (+0x00) 0x15 .. 0x17: 0x17 is the game's own; players' car mods from earlier builds carry 0x15 /
//     0x16 in the same layout, and the game runs them (CB3VehicleRenderer::FixUpVehicleData 0x220B70 never reads it).
//   - The layout: every retail file's first LOD block (the smallest non-zero of the 5 offsets at +0x4C) is at 0x16F0.
//     The June-prototype disc's own files (also 0x15) have an older layout, 16 bytes shorter before it (0x16E0; sound in
//     .HSM / .LSM): the game would read their fields 16 bytes off. Any first LOD block below 0x16F0 is refused.
#ifndef B3ASSET_CAR_LAYOUT_H
#define B3ASSET_CAR_LAYOUT_H

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>

namespace b3asset {

constexpr std::size_t kCarHeaderBytes = 0x64;          // what car_header_error reads
constexpr std::uint32_t kCarFirstLodBlock = 0x16F0;    // the retail layout's first LOD block

inline bool car_version_ok(std::uint32_t v) { return v >= 0x15 && v <= 0x17; }
inline std::string car_version_error(std::uint32_t v) {   // "not a vehicle file (version 0x..; 0x15 .. 0x17 are read)"
    char b[96];
    std::snprintf(b, sizeof b, "not a vehicle file (version 0x%X; 0x15 .. 0x17 are read)", v);
    return b;
}
// The first LOD block's offset (the smallest non-zero of +0x4C .. +0x5F), 0 when none or the header is short
inline std::uint32_t car_first_lod_block(const std::uint8_t* p, std::size_t n) {
    std::uint32_t first = 0;
    for (std::size_t k = 0; k < 5 && 0x4C + 4 * k + 4 <= n; ++k) {
        const std::uint8_t* q = p + 0x4C + 4 * k;
        const std::uint32_t o = std::uint32_t(q[0] | q[1] << 8 | q[2] << 16) | std::uint32_t(q[3]) << 24;
        if (o && (!first || o < first)) first = o;
    }
    return first;
}
// "" when the header is one the readers and the game take; else why not (too short, the version, the old layout)
inline std::string car_header_error(const std::uint8_t* p, std::size_t n) {
    if (!p || n < kCarHeaderBytes) return "too short for a vehicle file header";
    const std::uint32_t v = std::uint32_t(p[0] | p[1] << 8 | p[2] << 16) | std::uint32_t(p[3]) << 24;
    if (!car_version_ok(v)) return car_version_error(v);
    if (const std::uint32_t first = car_first_lod_block(p, n); first && first < kCarFirstLodBlock) {
        char b[160];
        std::snprintf(b, sizeof b, "a prototype-disc car file (old layout: its first LOD block at 0x%X, the game's at 0x%X): not supported",
                      first, kCarFirstLodBlock);
        return b;
    }
    return "";
}

// aicrash3: the part lists CB3VehicleRenderer::RenderVehicle (0x21E6F0) draws with no test. Each LOD block (the +0x4C
// offsets; u32 list offsets from the block: +0 the body, +4.. a panel each, +0x1C the wheels) must have the body, a list
// for each of the header's panels (+0xC, at most 6) and, with wheels (+0xD), the first wheel list: a zero one is a null
// object the game draws (it reads its mesh count through it; a fault here, garbage on the PS2). The disc's 107 car files
// all have them; over 1,731 car files (the disc's and community packs') it refused none that the earlier checks passed. `read(offset, out, len)`: the file's bytes there, false when the file has none. "" when fine.
inline std::string car_parts_error(const std::uint8_t* p, std::size_t n,
                                   const std::function<bool(std::uint32_t, std::uint8_t*, std::size_t)>& read) {
    if (!p || n < kCarHeaderBytes) return "";
    const unsigned panels = p[0xC] < 6 ? p[0xC] : 6u, wheels = p[0xD];
    for (unsigned k = 0; k < 5; ++k) {
        const std::uint8_t* q = p + 0x4C + 4 * k;
        const std::uint32_t off = std::uint32_t(q[0] | q[1] << 8 | q[2] << 16) | std::uint32_t(q[3]) << 24;
        if (!off) continue;
        std::uint8_t blk[0x48] = {};
        char b[128];
        if (!read(off, blk, sizeof blk)) {
            std::snprintf(b, sizeof b, "its LOD %u block (at 0x%X) is past the file's end", k, off);
            return b;
        }
        auto w = [&](unsigned i) { return std::uint32_t(blk[4 * i] | blk[4 * i + 1] << 8 | blk[4 * i + 2] << 16) | std::uint32_t(blk[4 * i + 3]) << 24; };
        if (!w(0)) { std::snprintf(b, sizeof b, "its LOD %u has no body", k); return b; }
        for (unsigned i = 0; i < panels; ++i)
            if (!w(1 + i)) { std::snprintf(b, sizeof b, "its LOD %u has no list for panel %u of %u", k, i, panels); return b; }
        if (wheels && !w(7)) { std::snprintf(b, sizeof b, "its LOD %u has no wheels", k); return b; }
    }
    return "";
}
// The same on the whole file's bytes
inline std::string car_parts_error(const std::uint8_t* p, std::size_t n) {
    return car_parts_error(p, n, [&](std::uint32_t off, std::uint8_t* out, std::size_t len) {
        if (std::size_t(off) + len > n) return false;
        std::memcpy(out, p + off, len);
        return true;
    });
}

}  // namespace b3asset

#endif
