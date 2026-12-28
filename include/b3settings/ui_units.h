// ui_units.h -- sharptext (architecture audit §3.8, DPI step (c); agreed with menus, online and fedesign 2026-12-17): the
// port UI's units and how its text is drawn.
//
// The port's screens (PC SETTINGS, the online and Single Event screens: b3settings Content / Builder, pcpage.cpp) lay out
// in the 640 x 448 picture, mapped into the output's 4:3 box (view.cpp host_ui_list). A screen whose Content::text is
// UiText::kSharp has its text drawn sharp at the output's resolution: the same glyphs of the game's own font, their edges
// re-thresholded per output pixel as the HUD's fonts are (hud2 sharp_alpha, from 2 x up, under the HUD sharp option;
// SmallFont with the HUD's lower cut) -- nothing made from the font, nothing stored. Layout and measure are the same
// either way (the same glyphs, the same advances: right-aligned columns do not move). A text item may keep the bitmap as
// it is (Builder::text_bitmap). UiUnits: output pixels per picture unit, for whole-pixel lines; content_scale is 1 until
// step (b) (the display's scale).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace b3settings {

enum class UiText : std::uint8_t { kGame = 0, kSharp = 1 };   // the game's bitmap as today | the same font, sharp

struct UiUnits {
    float out_w = 0, out_h = 0;   // the output in pixels
    float px_per_unit = 1;        // output pixels per picture unit (the 4:3 box)
    float content_scale = 1;      // (b), later: the display's scale
    float px(float units) const { return units * px_per_unit; }
    float snap(float units) const { return px_per_unit > 0 ? std::round(units * px_per_unit) / px_per_unit : units; }
};

// The units an output of out_w x out_h shows the picture in (its 4:3 box: by height, or by width on an output narrower
// than 4:3)
inline UiUnits ui_units(float aspect, int out_w, int out_h, float content_scale = 1) {
    UiUnits u;
    u.out_w = float(out_w);
    u.out_h = float(out_h);
    u.content_scale = content_scale;
    const float fh = aspect > 0 ? std::min(1.0f, aspect / (4.0f / 3.0f)) : 1.0f;
    u.px_per_unit = out_h > 0 ? float(out_h) * fh / 448.0f : 1.0f;
    return u;
}

}  // namespace b3settings
