// soundbank.h -- an engine sound bank (.HWD / .LWD, an RWA wave dictionary file) the game can load: "" when it is one,
// else why not. Header-only: the custom-car import (tools/native/extra_series.h) and the mod overlay (src/b3mod) use it.
//
// What the game does with one [C RwaWaveDictFixup 0x29E740, _rwaWaveDictLoaderLoadWaves 0x29EF00]: it reads the header
// (the first +8 bytes; every bank on the disc: 0x800, and the game's bank slots are that size), takes the dictionary at
// +0xC (0x2C), and relocates its wave list from the first node (dictionary +0x10) to the last (+0xC): each node's prev /
// next / wave words, each wave's offsets. It has no test on the way: a zero node or wave offset becomes a null pointer
// (on the PS2 a read of the kernel's memory; here a fault), an empty list's head is its own first node, and a header
// over 0x800 in a 0x800 slot leaves no dictionary at all. So a bank is refused unless its header is 0x800 bytes, its
// list reaches the last node in at most 4096 steps, and every node (12 bytes) and wave record (0x54 bytes, the last word
// relocated at +0x50) lies inside the header. The disc's 134 banks all pass.
#ifndef B3ASSET_SOUNDBANK_H
#define B3ASSET_SOUNDBANK_H

#include <cstddef>
#include <cstdint>
#include <string>

namespace b3asset {

constexpr std::size_t kSoundBankHeader = 0x800;   // the header every disc bank has (+8), and the game's bank slot

// `b`: the file's first `n` bytes (at least kSoundBankHeader of them to pass). Over 952 sound banks (the disc's and
// community packs') it refused none that the earlier checks passed.
inline std::string sound_bank_error(const std::uint8_t* b, std::size_t n) {
    auto u32 = [&](std::size_t o) -> std::uint32_t {
        return o + 4 <= n ? std::uint32_t(b[o] | b[o + 1] << 8 | b[o + 2] << 16) | std::uint32_t(b[o + 3]) << 24 : 0u;
    };
    if (n < 0x30 || u32(0) != 0x809u || u32(0xC) != 0x2Cu) return "not a sound bank the game reads";
    const std::uint32_t h = u32(8);
    if (h != kSoundBankHeader || n < h) return "its header is not the 0x800 bytes of the game's banks";
    const std::uint32_t dict = u32(0xC);
    const std::uint32_t first = u32(dict + 0x10), last = u32(dict + 0xC);
    if (first == 0 || last == 0) return "it has no waves";
    std::uint32_t cur = first;
    for (int i = 0;; ++i) {
        if (i >= 4096) return "its wave list does not end";
        if (cur == 0 || (cur & 3u) != 0 || std::size_t(cur) + 12 > h) return "its wave list is broken";
        const std::uint32_t w = u32(cur + 8);
        if (w == 0 || (w & 3u) != 0 || std::size_t(w) + 0x54 > h) return "a wave of its list is broken";
        if (cur == last) return {};
        cur = u32(cur + 4);
    }
}

}  // namespace b3asset

#endif
