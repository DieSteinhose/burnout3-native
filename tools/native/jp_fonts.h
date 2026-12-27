// jp_fonts.h -- jpdisc (1.6.0): the Japanese disc's fonts in the US code (b3asset/usprogram.h jp_fonts makes the image).
//
// What the game does [C the decomp; addresses retail]: func_00228160 (CB3GraphicsManager's start, from
// CB3Game::Construct) fixes up the three font dictionaries -- *0x4E1588 (the menus'), *0x4E1598 (the headings'), and
// *0x4E1590 (the small text's) unless it is 0 -- each FixUp adding the dictionary's own address to its offsets, so a
// dictionary fixed up twice is broken; then CB3GraphicsManagerBase::Construct 0x19EE40 finds each font's texture in its
// dictionary by name (the small text's in *0x4E1590 by the string 0x4B7378, with no check for 0) and prepares the font.
// The Japanese program has one dictionary for its menus' and small text's fonts (JapanFont). So the made image leaves
// *0x4E1590 0 (the fix-up skips it) and this wrapper on Construct gives it the menus' dictionary, fixed up by then, for
// the call: the small text's font (a copy of the menus' definition) prepared with the same texture, as the Japanese
// game's +0x18 is its +0x10. Installed only for the Japanese program.
#ifndef B3NATIVE_JP_FONTS_H
#define B3NATIVE_JP_FONTS_H

#include "b3asset/usprogram.h"
#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace b3native {

class JpFonts {
public:
    bool install(HookTable& hooks) {
        constexpr b3host::gaddr kConstruct = 0x0019EE40u;   // [C] CB3GraphicsManagerBase::Construct
        if (!hooks.has_row(kConstruct)) {
            std::fprintf(stderr, "jp_fonts: %08X is not native: the small text's font cannot be given its texture\n", kConstruct);
            return false;
        }
        const std::vector<Hook> set = {{kConstruct, HookLayer::kPort, &construct, &next()}};
        std::string error;
        if (!hooks.install("port:jp_fonts", set, &error)) {
            std::fprintf(stderr, "jp_fonts: %s\n", error.c_str());
            return false;
        }
        std::printf("jp_fonts: the Japanese disc's fonts (b3asset/usprogram.h jp_fonts): the small text's dictionary given at "
                    "CB3GraphicsManagerBase::Construct\n");
        std::fflush(stdout);
        return true;
    }

private:
    using Entry = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static Entry& next() { static Entry e = nullptr; return e; }
    static void construct(const b3host::CallArgs& a, b3host::CallResult& r) {
        namespace U = b3asset::usprogram;
        if (b3host::load<std::uint32_t>(U::kJpSmallDictionary) == 0) {
            const std::uint32_t menu = b3host::load<std::uint32_t>(U::kJpMenuDictionary);
            b3host::store<std::uint32_t>(U::kJpSmallDictionary, menu);
            std::printf("jp_fonts: the small text's dictionary: the menus' (%08X, fixed up)\n", menu);
            std::fflush(stdout);
        }
        next()(a, r);
    }
};

}  // namespace b3native

#endif
