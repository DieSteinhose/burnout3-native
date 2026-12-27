// hdeu: HD pack keys for the European discs' own versions of four textures the US disc's packs replace.
//
// An HD pack names each replacement after the texture's content (hdpack.h: XXH3 of its GS data, its palette, its
// format bits), so a texture with the same bytes on both discs matches as on the US disc. The European discs (SLES-52584
// and SLES-52585 share one data set) differ from the US disc in DATA's FRONTEND.TXD and LOADSCRN.BIN and in the PVEH car
// files; of the 736 pack files the US disc's DATA and PVEH textures hit (the community pack, SLUS-21050), the European
// discs hit 732. These are the four they miss: the same file, raster name and palette variant on both discs, one raster
// of that name in the file, with other content. HdPack::find takes the US texture's replacement for the European key
// when the pack has no file of the European key's own.
// Found with `b3hdkeys scan <pack> <game>/DATA <game>/PVEH --keys <out.tsv>` from each disc, the two lists joined on
// (file, raster name, palette variant) and the rows whose key differs and whose US key the pack holds kept (2026-12-20).
// Only hashes: no texture data from either disc.
#ifndef B3ASSET_HDALIAS_H
#define B3ASSET_HDALIAS_H

#include <cstdint>

namespace b3asset {

struct HdAlias {
    std::uint64_t tex, clut;   // the European disc's key
    std::uint32_t bits;
    std::uint64_t us_tex, us_clut;   // the US disc's key (the pack's file name)
    std::uint32_t us_bits;
    const char* what;          // the file and raster
};

inline constexpr HdAlias kHdEuAliases[] = {
    // the Dominator Muscle's livery (the US disc's has the full flames)
    {0x500015b008770358ull, 0x8385e9ae526e3464ull, 0x2213, 0x725aae2be5f0ac28ull, 0x78de47d438425a82ull, 0x2213,
     "PVEH/MSCL/CAR10.BGV muscle10"},
    // CRASH NAV's no-events icon: 64x64 on the European discs, 256x256 on the US disc (a replacement covers TEX0's
    // whole area, so the US one fits the smaller raster)
    {0x4ff12038f767493dull, 0xcef41a378fa88060ull, 0x1993, 0x2adaac247bbd8971ull, 0x6e953c1fb5c2e3beull, 0x2213,
     "DATA/FRONTEND.TXD CrashHollow"},
    // two loading screens
    {0x0c514bd262f050acull, 0x1b90f391a1d82bd1ull, 0x2253, 0x9bc80e38901621a6ull, 0xc0cc0ab931987edeull, 0x2253,
     "DATA/LOADSCRN.BIN CARS0003"},
    {0xb5a217f971ed3022ull, 0xede6f4497dbe96feull, 0x2253, 0x628b63200c8ade08ull, 0xeadaf0ac9a527c2cull, 0x2253,
     "DATA/LOADSCRN.BIN CARS0004"},
};

}  // namespace b3asset

#endif
