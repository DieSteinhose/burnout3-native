// jp_program.h -- jpdisc (1.6.0): where the Japanese disc's program (SLPM_657.19) keeps its fonts, and the characters its
// menu font can draw. Shared by b3asset/usprogram.h (which gives the game those fonts) and b3asset/language.h (which
// offers a language on that disc only when the font draws every character of its text). Addresses and sizes only: the
// bytes are read from the player's own program.
#ifndef B3ASSET_JP_PROGRAM_H
#define B3ASSET_JP_PROGRAM_H

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "b3asset/discfs.h"

namespace b3asset::jp {

inline constexpr const char* kName = "SLPM_657.19";
struct Piece { std::uint32_t at, bytes; };   // in the Japanese program (its load segment from 0x100000)
// [the Japanese program's CB3GraphicsManager Construct, 0x19F04C .. 0x19F138] the menus' font (787 glyphs; also the small
// text's) and its dictionary ("JapanFont"), the headings' (33 glyphs) and theirs ("JapanHeadFont")
inline constexpr Piece kMenuDef{0x0048F350, 0x6480}, kHeadDef{0x004B5B80, 0x640};
inline constexpr Piece kMenuDict{0x00495800, 0x20380}, kHeadDict{0x004B6200, 0x8380};
inline constexpr std::uint32_t kVaddr = 0x100000;

// The one load segment of a program file's bytes (empty when it is not one)
inline std::vector<std::uint8_t> segment_of(const std::vector<std::uint8_t>& elf) {
    auto u32 = [&](std::size_t o) -> std::uint32_t {
        if (o + 4 > elf.size()) return 0;
        std::uint32_t v;
        std::memcpy(&v, elf.data() + o, 4);
        return v;
    };
    if (elf.size() < 0x34 || std::memcmp(elf.data(), "\x7f" "ELF", 4) != 0) return {};
    const std::uint32_t phoff = u32(0x1C);
    const unsigned phnum = elf[0x2C] | (elf[0x2D] << 8);
    for (unsigned i = 0; i < phnum; ++i) {
        const std::size_t p = phoff + 32u * i;
        if (u32(p) != 1 || u32(p + 20) == 0) continue;
        const std::uint32_t off = u32(p + 4), fsz = u32(p + 16);
        if (std::uint64_t(off) + fsz > elf.size() || u32(p + 8) != kVaddr) return {};
        return std::vector<std::uint8_t>(elf.begin() + off, elf.begin() + off + fsz);
    }
    return {};
}

// The character codes of a font definition at `def` in `seg` (empty when it is not one): its glyphs from the lowest of
// its 128 bucket offsets to the last (+0x1C), 0x20 bytes each, the code a u16 at +0x1C [as b3launcher's parse_font_def]
inline std::set<char16_t> font_chars(const std::vector<std::uint8_t>& seg, const Piece& def) {
    std::set<char16_t> out;
    if (def.at < kVaddr || std::uint64_t(def.at - kVaddr) + def.bytes > seg.size()) return out;
    const std::uint8_t* p = seg.data() + (def.at - kVaddr);
    auto rd = [&](std::size_t o) { std::uint32_t v; std::memcpy(&v, p + o, 4); return v; };
    if (rd(0) != 0x76657233u) return out;   // "3rev"
    std::uint32_t lo = 0xFFFFFFFFu;
    for (unsigned i = 0; i < 0x80u; ++i) lo = std::min(lo, rd(0x20 + 4 * i));
    const std::uint32_t hi = rd(0x1C);
    if (lo < 0x220 || hi < lo || (hi - lo) % 0x20u || hi + 0x20u > def.bytes) return out;
    for (std::uint32_t at = lo; at <= hi; at += 0x20u) out.insert(char16_t(p[at + 28] | p[at + 29] << 8));
    return out;
}

// The characters the Japanese disc's game text can be drawn in (the menus' font: the game draws every text of the port's
// page in it on that disc), from `disc`'s SLPM_657.19; read once per disc. Empty when the disc has no such program.
inline const std::set<char16_t>& menu_font_chars(const std::filesystem::path& disc) {
    static std::mutex m;
    static std::map<std::string, std::set<char16_t>> cache;
    std::lock_guard<std::mutex> lk(m);
    const std::string key = disc.string();
    if (const auto it = cache.find(key); it != cache.end()) return it->second;
    std::set<char16_t>& chars = cache[key];
    const std::filesystem::path p = disc.empty() ? std::filesystem::path() : disc::resolve_ci(disc, kName);
    std::vector<std::uint8_t> elf;
    if (!p.empty() && disc::read_file(p, elf)) chars = font_chars(segment_of(elf), kMenuDef);
    return chars;
}

}  // namespace b3asset::jp

#endif
