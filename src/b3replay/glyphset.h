// glyphset.h -- the button icons (the approved set, 2026-12-17): one family drawn from one spec in Burnout 3's
// style (assets/glyphs/burnout/spec.md). tools/glyphs/gen_glyphs.py draws them (svg/ and png/ under
// assets/glyphs/burnout/), tools/glyphs/pack_glyphs.py packs the PNGs into glyphset.b3gl beside this file, which
// glyphset.cpp embeds: no file is read at run time. Every icon is designed at 16 / 21 / 28 / 34 / 46 px high (hinted
// per size) and rasterised from its 46 px drawing at 64 / 92 / 138 for large windows.
//
// get(name, h): the icon `h` pixels high: the design of that height when there is one, else the nearest taller one
// area-filtered down to h (the tallest scaled up only past 138), as wide as its design keeps its proportion, in whole
// pixels. Nothing is placed or sized off the pixel grid: the callers put it at whole pixels.
#ifndef B3REPLAY_GLYPHSET_H
#define B3REPLAY_GLYPHSET_H

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace b3replay::glyphset {

struct Image {
    int w = 0, h = 0;
    std::vector<std::uint8_t> rgba;   // w * h * 4, straight alpha
    bool empty() const { return w <= 0 || h <= 0; }
};

// Whether the set has `name` (e.g. "ps_cross", "key_esc", "mouse_wheel")
bool has(std::string_view name);
// The icon `h` px high (empty when the set has no such name, or h < 1); made once per (name, h), then kept
const Image& get(std::string_view name, int h);
// Its width at height `h` (0 when unknown)
int width(std::string_view name, int h);
// A design height (the hinted sizes and the larger ones: every icon has the same) from `target` up to 8 % taller, else
// `target`: a caller free to draw a little larger takes the drawing as designed, not one filtered down
int snap_height(int target);
// `base` with each pixel some `lit` image changed from it taken from that image (the d-pad's and the arrow keys' lit
// arms: dpad_up and dpad_down over dpad light both arms); all the same size
Image compose(const Image& base, const std::vector<const Image*>& lit);
// Premultiplied "over" of `img` onto a float RGBA canvas laid out as glyph::Canvas (premultiplied; px[y * cw + x]) at
// whole pixel (x0, y0); returns false when nothing was drawn
bool blit(const Image& img, std::vector<std::array<float, 4>>& px, int cw, int ch, int x0, int y0);
// Logs "glyphs: no icon <name> (<what>): the drawn glyph" once per name (the set lacks a name the caller wanted; "":
// there is no name for it, "glyphs: no icon for <what>")
void note_missing(std::string_view name, std::string_view what);

}  // namespace b3replay::glyphset

#endif
