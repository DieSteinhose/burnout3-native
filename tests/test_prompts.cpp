// mac5: the button prompts for the device in use (remaster-features §3; src/b3replay/prompts.h): the labels per device,
// the key caps from the key map, the automatic switching with its hysteresis, the glyph atlas, and the substitution of
// the game's button draws (the prompt bar's buttons from "Buttons", the d-pad hint's arms from "dpad") as captured.
#include "test.h"

#include "glyphdraw.h"
#include "glyphset.h"
#include "prompts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace {

using b3replay::GlyphLayer;
using b3replay::HudVertex;
using b3replay::PadButton;
using b3replay::PromptAtlas;
using b3replay::PromptDevice;
using b3replay::PromptDeviceTracker;
using b3replay::PromptKeys;

// A quad as RenderSpritesTex sends it (v0 v1 v2, v0 v2 v3), uv in texels of a `tw` x `th` raster; `flip_v` swaps v
void quad(std::vector<HudVertex>& t, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, float tw, float th,
          bool flip_v = false) {
    if (flip_v) std::swap(v0, v1);
    const float xs[4] = {x0, x1, x1, x0}, ys[4] = {y0, y0, y1, y1};
    const float us[4] = {u0, u1, u1, u0}, vs[4] = {v0, v0, v1, v1};
    for (int k : {0, 1, 2, 0, 2, 3}) {
        HudVertex v;
        v.x = xs[k];
        v.y = ys[k];
        v.u = us[k] / tw;
        v.v = vs[k] / th;
        t.push_back(v);
    }
}

// The opaque share of an atlas rectangle
float coverage(const PromptAtlas& a, PromptAtlas::Rect r) {
    const int x0 = int(r.u0 * float(a.width())), x1 = int(r.u1 * float(a.width())), y0 = int(r.v0 * float(a.height())), y1 = int(r.v1 * float(a.height()));
    int n = 0, on = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x, ++n) on += a.rgba()[4 * (std::size_t(y) * std::size_t(a.width()) + std::size_t(x)) + 3] > 128;
    return n ? float(on) / float(n) : 0.0f;
}

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// glyphs: whether the atlas rectangle holds exactly `im`'s pixels
bool holds(const PromptAtlas& a, PromptAtlas::Rect r, const b3replay::glyphset::Image& im) {
    const int x0 = int(std::lround(r.u0 * float(a.width()))), y0 = int(std::lround(r.v0 * float(a.height())));
    const int x1 = int(std::lround(r.u1 * float(a.width()))), y1 = int(std::lround(r.v1 * float(a.height())));
    if (im.empty() || x1 - x0 != im.w || y1 - y0 != im.h) return false;
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w * 4; ++x)
            if (a.rgba()[4 * (std::size_t(y0 + y) * std::size_t(a.width()) + std::size_t(x0)) + std::size_t(x)] != im.rgba[std::size_t(y * im.w * 4 + x)]) return false;
    return true;
}

// The on-screen box of six vertices from `o`
struct Box6 { float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f; };
Box6 box6(const std::vector<HudVertex>& v, std::size_t o) {
    Box6 b;
    for (std::size_t i = o; i < o + 6 && i < v.size(); ++i) {
        b.x0 = std::min(b.x0, v[i].x); b.x1 = std::max(b.x1, v[i].x); b.y0 = std::min(b.y0, v[i].y); b.y1 = std::max(b.y1, v[i].y);
    }
    return b;
}

// Whether `x` units at `pp` pixels per unit is an edge between window pixels (the 2D's half-pixel move: x pp + 0.5 whole)
bool on_pixel_edge(float x, float pp) { return std::fabs(x * pp + 0.5f - std::round(x * pp + 0.5f)) < 2e-3f; }

// Whether the six vertices from `o` all sample the atlas's empty cell
bool samples_empty(const PromptAtlas& a, const std::vector<HudVertex>& v, std::size_t o) {
    const PromptAtlas::Rect e = a.empty();
    for (std::size_t i = o; i < o + 6; ++i)
        if (!(v[i].u >= e.u0 && v[i].u <= e.u1 && v[i].v >= e.v0 && v[i].v <= e.v1)) return false;
    return true;
}

constexpr float kUa = 448.0f / 480.0f;   // a 2D x unit's width over a y unit's height (the 640 x 448 2D in the 4:3 box)

}  // namespace

TEST(labels_per_device) {
    using b3replay::prompt_label;
    // Xbox and Nintendo by SDL's positions: the pad's South (Cross) is A on an Xbox pad, B on a Nintendo one
    CHECK(prompt_label(PromptDevice::kXbox, PadButton::kCross) == "A" && prompt_label(PromptDevice::kXbox, PadButton::kCircle) == "B");
    CHECK(prompt_label(PromptDevice::kXbox, PadButton::kSquare) == "X" && prompt_label(PromptDevice::kXbox, PadButton::kTriangle) == "Y");
    CHECK(prompt_label(PromptDevice::kNintendo, PadButton::kCross) == "B" && prompt_label(PromptDevice::kNintendo, PadButton::kCircle) == "A");
    CHECK(prompt_label(PromptDevice::kNintendo, PadButton::kSquare) == "Y" && prompt_label(PromptDevice::kNintendo, PadButton::kTriangle) == "X");
    CHECK(prompt_label(PromptDevice::kXbox, PadButton::kL1) == "LB" && prompt_label(PromptDevice::kXbox, PadButton::kR2) == "RT");
    CHECK(prompt_label(PromptDevice::kNintendo, PadButton::kL2) == "ZL" && prompt_label(PromptDevice::kNintendo, PadButton::kStart) == "+");
    CHECK(prompt_label(PromptDevice::kPlayStation, PadButton::kTriangle) == "TRIANGLE");
    CHECK(prompt_label(PromptDevice::kGeneric, PadButton::kL1) == "L1");
    PromptDevice d = PromptDevice::kKeyboard;
    CHECK(b3replay::prompt_device_parse("XBOX", d) && d == PromptDevice::kXbox);
    CHECK(b3replay::prompt_device_parse("generic", d) && d == PromptDevice::kGeneric);
    CHECK(!b3replay::prompt_device_parse("dreamcast", d));
    // the setting: Auto follows the device, the others fix one
    CHECK(b3replay::prompt_resolve(0, PromptDevice::kXbox) == PromptDevice::kXbox);
    CHECK(b3replay::prompt_resolve(1, PromptDevice::kXbox) == PromptDevice::kPlayStation);
    CHECK(b3replay::prompt_resolve(5, PromptDevice::kXbox) == PromptDevice::kKeyboard);
}

TEST(pad_models) {
    using b3replay::prompt_device_for_pad;
    // SDL3's SDL_GamepadType: 0 unknown, 1 standard, 2 Xbox 360, 3 Xbox One, 4 PS3, 5 PS4, 6 PS5, 7 Switch Pro;
    // SDL_GamepadButtonLabel: 1 A, 2 B, 5 Cross (nativepad.cpp static_asserts them)
    CHECK(prompt_device_for_pad(4, 5) == PromptDevice::kPlayStation);         // PS3: the game's own pictures
    CHECK(prompt_device_for_pad(5, 5) == PromptDevice::kPlayStationModern);   // PS4
    CHECK(prompt_device_for_pad(6, 5) == PromptDevice::kPlayStationModern);   // PS5
    CHECK(prompt_device_for_pad(0, 5) == PromptDevice::kPlayStation);         // a Cross pad of no known model
    CHECK(prompt_device_for_pad(3, 1) == PromptDevice::kXbox && prompt_device_for_pad(2, 1) == PromptDevice::kXbox);
    CHECK(prompt_device_for_pad(7, 2) == PromptDevice::kNintendo);
    CHECK(prompt_device_for_pad(0, 0) == PromptDevice::kGeneric);
    CHECK(b3replay::prompt_label(PromptDevice::kPlayStationModern, PadButton::kStart) == "OPTIONS");
    CHECK(b3replay::prompt_label(PromptDevice::kPlayStationModern, PadButton::kSelect) == "CREATE");
    CHECK(b3replay::prompt_label(PromptDevice::kPlayStationModern, PadButton::kCross) == "CROSS");
    PromptDevice d = PromptDevice::kKeyboard;
    CHECK(b3replay::prompt_device_parse("ps5", d) && d == PromptDevice::kPlayStationModern);
    CHECK(b3replay::prompt_device_parse("PS4", d) && d == PromptDevice::kPlayStationModern);
    CHECK(b3replay::prompt_device_parse("playstation", d) && d == PromptDevice::kPlayStation);
    CHECK(b3replay::prompt_resolve(6, PromptDevice::kXbox) == PromptDevice::kPlayStationModern);
    // no pad known: the original look
    CHECK(PromptDeviceTracker{}.active() == PromptDevice::kPlayStation);
}

TEST(modern_playstation_start_is_options) {
    // glyphs (2026-12-17): the PS4 / PS5 pad draws the set's PlayStation icons, its Start the OPTIONS pill
    PromptAtlas a;
    a.build(PromptDevice::kPlayStationModern, {}, 1080);
    CHECK(a.icon(PadButton::kCross) && a.icon(PadButton::kStart));
    CHECK(holds(a, a.icon_cell(PadButton::kStart).r, b3replay::glyphset::get("ps_options", a.face_px())));
    CHECK(holds(a, a.icon_cell(PadButton::kSelect).r, b3replay::glyphset::get("ps_create", a.face_px())));
    CHECK(holds(a, a.icon_cell(PadButton::kCross).r, b3replay::glyphset::get("ps_cross_sym", a.face_px())));
    std::vector<HudVertex> start, out;
    quad(start, 160.4f, 460.6f, 193.4f, 480.2f, 67, 39, 125, 75, 128, 64);
    quad(start, 160.4f, 460.6f, 193.4f, 480.2f, 67, 1, 125, 37, 128, 64);
    CHECK(b3replay::prompt_substitute("Buttons", 128, 64, start, a, out, kUa));
    CHECK(out.size() == 12 && samples_empty(a, out, 0) && near(std::min(out[6].u, out[7].u), a.icon_cell(PadButton::kStart).r.u0));
}

TEST(key_caps_from_the_key_map) {
    namespace sc = b3native::input::sc;
    const auto& map = b3native::input::default_key_map();
    const PromptKeys menu = b3replay::prompt_keys(map, false), drive = b3replay::prompt_keys(map, true);
    auto key = [](const PromptKeys& k, PadButton b) { return k.scancode[std::size_t(b)]; };
    CHECK(key(menu, PadButton::kCross) == sc::Return);      // Enter confirms (not Space, also bound in menus)
    CHECK(key(menu, PadButton::kTriangle) == sc::Backspace); // back
    CHECK(key(menu, PadButton::kStart) == sc::Escape);
    for (int mode : {0, 1, 2, 5, 6, 7}) {   // the screens with keys of their own: the prompts name the ones that work there
        PromptKeys k = menu;
        screen_prompt_keys(k, mode);
        CHECK(key(k, PadButton::kStart) == (mode == 1 || mode == 2 ? sc::Space : mode == 7 ? sc::Return : sc::Escape));
        CHECK((key(k, PadButton::kR1) == 23) == (mode == 1 || mode == 2 || mode == 5));
        CHECK(key(k, PadButton::kCross) == sc::Return && key(k, PadButton::kTriangle) == sc::Backspace);
    }
    CHECK(key(menu, PadButton::kCircle) == sc::X);
    CHECK(key(menu, PadButton::kL1) == sc::Q && key(menu, PadButton::kR1) == sc::R && key(menu, PadButton::kR2) == sc::E);
    CHECK(key(drive, PadButton::kCross) == sc::W);           // accelerate: the driving binding first
    CHECK(key(drive, PadButton::kSquare) == sc::S);
    CHECK(key(drive, PadButton::kR1) == sc::Space);          // boost
    CHECK(key(menu, PadButton::kSquare) == sc::V);           // fe1: V (Z X C V = Cross Circle Triangle Square)
    CHECK(b3replay::key_cap_name(sc::Return) == "ENTER" && b3replay::key_cap_name(sc::Q) == "Q" && b3replay::key_cap_name(sc::N1) == "1");
    CHECK(b3replay::prompt_label(PromptDevice::kKeyboard, PadButton::kStart, menu) == "ESC");
    // a remapped key shows (custom maps: the actual bound key)
    std::vector<b3native::input::KeyBinding> custom = {{sc::C, b3native::input::Ds2::Cross}};
    CHECK(b3replay::prompt_label(PromptDevice::kKeyboard, PadButton::kCross, b3replay::prompt_keys(custom, false)) == "C");
    CHECK(b3replay::prompt_label(PromptDevice::kKeyboard, PadButton::kCircle, b3replay::prompt_keys(custom, false)) == "?");
}

TEST(switching_with_hysteresis) {
    PromptDeviceTracker t;
    CHECK(!t.known() && t.active() == PromptDevice::kPlayStation);   // nothing yet: the game's own prompts
    t.press(PromptDevice::kKeyboard, 1.0);
    CHECK(t.active() == PromptDevice::kKeyboard);
    // a pad's stick brushed past half way for a moment does not switch
    t.axis(PromptDevice::kXbox, true, 2.0);
    t.axis(PromptDevice::kXbox, true, 2.05);
    t.axis(PromptDevice::kXbox, false, 2.1);
    t.axis(PromptDevice::kXbox, true, 2.12);
    CHECK(t.active() == PromptDevice::kKeyboard);
    // held: it does
    for (double s = 2.12; s < 2.4; s += 1.0 / 60) t.axis(PromptDevice::kXbox, true, s);
    CHECK(t.active() == PromptDevice::kXbox);
    // a key switches back at once; the stick still held right after does not flip it again (the settle time)
    t.press(PromptDevice::kKeyboard, 3.0);
    CHECK(t.active() == PromptDevice::kKeyboard);
    for (double s = 3.0; s < 3.4; s += 1.0 / 60) t.axis(PromptDevice::kXbox, true, s);
    CHECK(t.active() == PromptDevice::kKeyboard);
    for (double s = 3.4; s < 3.8; s += 1.0 / 60) t.axis(PromptDevice::kXbox, true, s);
    CHECK(t.active() == PromptDevice::kXbox);
    // a button press switches at once, between pads too
    t.press(PromptDevice::kNintendo, 4.0);
    CHECK(t.active() == PromptDevice::kNintendo);
    // the last pad removed: back to the keyboard when it was used, else to the game's prompts
    t.pads_gone(true, 5.0);
    CHECK(t.active() == PromptDevice::kKeyboard);
    PromptDeviceTracker u;
    u.press(PromptDevice::kXbox, 1.0);
    u.pads_gone(false, 2.0);
    CHECK(!u.known() && u.active() == PromptDevice::kPlayStation);
}

TEST(atlas_cells) {
    using b3replay::glyphset::get;
    const PromptKeys keys = b3replay::prompt_keys(b3native::input::default_key_map(), false);
    for (PromptDevice d : {PromptDevice::kXbox, PromptDevice::kNintendo, PromptDevice::kGeneric, PromptDevice::kKeyboard, PromptDevice::kPlayStationModern,
                           PromptDevice::kPlayStation}) {
        for (int h : {448, 720, 1080, 2160}) {
            PromptAtlas a;
            a.build(d, keys, h);
            CHECK(a.width() > 0 && a.height() > 0 && a.rgba().size() == std::size_t(a.width()) * std::size_t(a.height()) * 4);
            CHECK(a.width() <= 4096 && a.height() <= 4096);
            // glyphs: the face height, a design's when one is up to 8 % taller (448 lines: the 21 px drawing; 720: 34)
            const int face = int(std::lround(21.0f * float(h) / 480.0f));
            CHECK(a.face_px() >= face && float(a.face_px()) <= float(face) * 1.08f);
            if (h == 448) CHECK(a.face_px() == 21);
            if (h == 720) CHECK(a.face_px() == 34);
            for (int b = 0; b < b3replay::kPadButtons; ++b) {
                const PadButton pb = PadButton(b);
                if (a.icon(pb)) {   // the set's icon, as it is, in the symbol cell; the base cell the empty one -- or, the
                    // PlayStation's face buttons, the white ring apart and the symbol alone
                    CHECK(d != PromptDevice::kGeneric);
                    const std::string name = b3replay::prompt_icon_name(d, pb, keys);
                    const bool ps_face = (d == PromptDevice::kPlayStation || d == PromptDevice::kPlayStationModern) && b <= int(PadButton::kTriangle);
                    CHECK(a.ring_cell(pb).ok() == ps_face);
                    CHECK(holds(a, a.icon_cell(pb).r, get(ps_face ? name + "_sym" : name, a.face_px())));
                    if (ps_face) CHECK(holds(a, a.ring_cell(pb).r, get("ps_ring", a.face_px())));
                    CHECK(a.icon_cell(pb).h == a.face_px() && coverage(a, a.cell(pb, GlyphLayer::kBase)) == 0.0f);
                    CHECK(!a.round(pb));
                    continue;
                }
                // (every other device's buttons are in the set; a key the menus leave unbound draws its "?" cap)
                CHECK(d == PromptDevice::kGeneric || (d == PromptDevice::kKeyboard && keys.scancode[std::size_t(b)] == 0));
                for (GlyphLayer l : {GlyphLayer::kBase, GlyphLayer::kSymbol}) {
                    const PromptAtlas::Rect r = a.cell(pb, l);
                    CHECK(r.u1 > r.u0 && r.v1 > r.v0 && r.u0 >= 0 && r.v1 <= 1);
                    // every glyph draws something, and leaves its cell's corner clear (no bleeding into neighbours)
                    CHECK(coverage(a, r) > 0.01f);
                    const int cx = int(r.u0 * float(a.width())), cy = int(r.v0 * float(a.height()));
                    CHECK(a.rgba()[4 * (std::size_t(cy) * std::size_t(a.width()) + std::size_t(cx)) + 3] < 16);
                }
            }
            CHECK(coverage(a, a.dpad_arm(false)) > 0.02f && coverage(a, a.dpad_arm(true)) > 0.02f);   // (the fallback arms)
            // the d-pad (the keyboard: the arrow keys' T) with each set of arms lit, the series' L1 / R1 at their height
            const bool kb = d == PromptDevice::kKeyboard;
            if (kb) {   // (keyweights: the cluster kArrowClusterScale times a face button)
                const int ah = int(std::lround(float(a.face_px()) * b3replay::kArrowClusterScale));
                CHECK(holds(a, a.dpad_icon(0).r, get("key_arrows", ah)));
                CHECK(holds(a, a.dpad_icon(15).r, get("key_arrows", ah)));
                CHECK(holds(a, a.dpad_icon(4).r, get("key_arrows_left", ah)));
                const b3replay::glyphset::Image& up = get("key_arrows_up", ah);
                const b3replay::glyphset::Image& down = get("key_arrows_down", ah);
                CHECK(holds(a, a.dpad_icon(3).r, b3replay::glyphset::compose(get("key_arrows", ah), {&up, &down})));
            } else {   // a pad: the game's arms, each the set's arm at its size on screen (the left / right one turned)
                CHECK(!a.dpad_icon(0).ok());
                const b3replay::glyphset::Image& arm = get("dpad_arm", int(std::lround(14.93f * float(h) / 448.0f)));
                CHECK(holds(a, a.dpad_arm(false), arm));
            }
            CHECK(a.series_icon(false).ok() == (d != PromptDevice::kGeneric) && a.series_icon(true).ok() == (d != PromptDevice::kGeneric));
            if (a.series_icon(false).ok()) CHECK(std::abs(a.series_icon(false).h - int(std::lround(15.0f * float(h) / 448.0f))) <= 1);
            CHECK(coverage(a, a.empty()) == 0.0f);
        }
    }
}

TEST(substitutes_the_prompt_bar_buttons) {
    PromptAtlas a;
    a.build(PromptDevice::kXbox, {}, 1080);
    const float ppy = 1080.0f / 448.0f, ppx = ppy * kUa;
    // "Select (X)" as captured (main menu, poll 8800): the ring 584.5..605.5 (texels 1,33 21x21), the Cross symbol
    // 589.5..600.5 (texels 2,3 11x11)
    std::vector<HudVertex> tri, out;
    quad(tri, 584.5f, 407.8f, 605.5f, 427.4f, 1, 33, 22, 54, 128, 64);
    quad(tri, 589.5f, 412.5f, 600.5f, 422.75f, 2, 3, 13, 14, 128, 64);
    CHECK(b3replay::prompt_substitute("Buttons", 128, 64, tri, a, out, kUa, ppy));
    CHECK(out.size() == tri.size());
    // glyphs: the ring draws nothing (its quad where the game put it); the symbol is the A icon one texel a pixel,
    // centred on the button's box (595, 417.6) on whole window pixels
    CHECK(samples_empty(a, out, 0) && out[0].x == tri[0].x && out[0].y == tri[0].y);
    const PromptAtlas::Icon& ic = a.icon_cell(PadButton::kCross);
    const Box6 b = box6(out, 6);
    CHECK(std::fabs((b.x1 - b.x0) * ppx - float(ic.w)) < 1e-2f && std::fabs((b.y1 - b.y0) * ppy - float(ic.h)) < 1e-2f);
    CHECK(on_pixel_edge(b.x0, ppx) && on_pixel_edge(b.y0, ppy) && on_pixel_edge(b.x1, ppx) && on_pixel_edge(b.y1, ppy));
    CHECK(std::fabs(0.5f * (b.x0 + b.x1) - 595.0f) * ppx <= 0.51f && std::fabs(0.5f * (b.y0 + b.y1) - 417.6f) * ppy <= 0.51f);
    for (std::size_t i = 6; i < 12; ++i) {   // upright: the left corners sample the icon's left edge
        CHECK(near(out[i].u, out[i].x < 595.0f ? ic.r.u0 : ic.r.u1) && near(out[i].v, out[i].y < 417.6f ? ic.r.v0 : ic.r.v1));
        CHECK(out[i].rgba[0] == 0x40 && out[i].rgba[2] == 0x40 && out[i].rgba[3] == tri[i].rgba[3] && out[i].z == tri[i].z);   // as drawn, the game's alpha and depth
    }
    // Triangle (texels 15,2 13x13) and Start (the 33 x 21 button: symbol 67,1, base 67,39 58x36): Y and Menu
    std::vector<HudVertex> t2, o2;
    quad(t2, 34.5f, 407.8f, 55.5f, 427.4f, 1, 33, 22, 54, 128, 64);
    quad(t2, 38.5f, 411.5f, 51.5f, 423.6f, 15, 2, 28, 15, 128, 64);
    quad(t2, 160.4f, 460.6f, 193.4f, 480.2f, 67, 39, 125, 75, 128, 64);
    quad(t2, 160.4f, 460.6f, 193.4f, 480.2f, 67, 1, 125, 37, 128, 64);
    CHECK(b3replay::prompt_substitute("Buttons", 128, 64, t2, a, o2, kUa, ppy));
    CHECK(near(std::min(o2[6].u, o2[7].u), a.icon_cell(PadButton::kTriangle).r.u0));
    CHECK(samples_empty(a, o2, 12) && near(std::min(o2[18].u, o2[19].u), a.icon_cell(PadButton::kStart).r.u0));
    // an HD raster (2x) is the same layout
    std::vector<HudVertex> o3;
    CHECK(b3replay::prompt_substitute("Buttons", 256, 128, tri, a, o3, kUa, ppy) && near(o3[6].u, out[6].u) && near(o3[6].x, out[6].x));
    // anything else stays the game's: an unknown piece (the Select outline, texels 30,17), another texture
    std::vector<HudVertex> t4 = tri, o4;
    quad(t4, 0, 0, 16, 11, 30, 17, 46, 28, 128, 64);
    CHECK(!b3replay::prompt_substitute("Buttons", 128, 64, t4, a, o4));
    CHECK(!b3replay::prompt_substitute("GlobalFont", 128, 64, tri, a, o4));
    // the PlayStation draws the set's icons too (the default pad: the game's buttons, START / SELECT the set's pills)
    CHECK(b3replay::prompts_substituted(PromptDevice::kPlayStation, PromptKeys{}));
    PromptAtlas ps;
    ps.build(PromptDevice::kPlayStation, {}, 1080);
    CHECK(b3replay::prompt_substitute("Buttons", 128, 64, tri, ps, o4, kUa, ppy) && near(std::min(o4[6].u, o4[7].u), ps.icon_cell(PadButton::kCross).r.u0));
    // (its ring the white ring in the game's tint, where the symbol is)
    CHECK(near(std::min(o4[0].u, o4[1].u), ps.ring_cell(PadButton::kCross).r.u0) && o4[0].rgba[0] == tri[0].rgba[0]);
    CHECK(near(box6(o4, 0).x0, box6(o4, 6).x0) && near(box6(o4, 0).y1, box6(o4, 6).y1));
    CHECK(holds(ps, ps.icon_cell(PadButton::kStart).r, b3replay::glyphset::get("ps_start", ps.face_px())));
    CHECK(holds(ps, ps.icon_cell(PadButton::kSelect).r, b3replay::glyphset::get("ps_select", ps.face_px())));
    // a picture the game draws far larger keeps its size (here twice the ring): the icon scaled with it
    std::vector<HudVertex> big, ob;
    quad(big, 500, 300, 542, 339.2f, 1, 33, 22, 54, 128, 64);
    quad(big, 510, 309.4f, 532, 329.9f, 2, 3, 13, 14, 128, 64);
    CHECK(b3replay::prompt_substitute("Buttons", 128, 64, big, a, ob, kUa, ppy));
    const Box6 bb = box6(ob, 6);
    CHECK(std::fabs((bb.y1 - bb.y0) * ppy - std::round(float(ic.h) * (39.2f * ppy) / (21.0f * ppx))) < 1e-2f);
}

// glyphs: a keyboard key in a shoulder's place (the front end's l1button: base then symbol, 35 x 15) is a key as high as
// a face button's, the quad grown to it, as wide as its icon
TEST(keys_keep_face_height) {
    const PromptKeys keys = b3replay::prompt_keys(b3native::input::default_key_map(), false);
    PromptAtlas a;
    a.build(PromptDevice::kKeyboard, keys, 720);
    const float ppy = 720.0f / 448.0f, ppx = ppy * kUa;
    CHECK(a.icon(PadButton::kL1) && a.icon_cell(PadButton::kL1).h == a.icon_cell(PadButton::kCross).h);
    CHECK(holds(a, a.icon_cell(PadButton::kL1).r, b3replay::glyphset::get("key_q", a.face_px())));
    CHECK(holds(a, a.icon_cell(PadButton::kCross).r, b3replay::glyphset::get("key_enter", a.face_px())));
    std::vector<HudVertex> s, so;
    quad(s, 100, 100, 135, 115, 7, 5, 57, 26, 64, 32);
    quad(s, 100, 100, 135, 115, 7, 5, 57, 26, 64, 32);
    CHECK(b3replay::prompt_substitute("l1button", 64, 32, s, a, so, kUa, ppy) && so.size() == 12);
    CHECK(samples_empty(a, so, 0));
    const Box6 b = box6(so, 6);
    CHECK(std::fabs((b.y1 - b.y0) * ppy - float(a.face_px())) < 1e-2f && std::fabs((b.x1 - b.x0) * ppx - float(a.icon_cell(PadButton::kL1).w)) < 1e-2f);
    CHECK(std::fabs(0.5f * (b.y0 + b.y1) - 107.5f) * ppy <= 0.51f && std::fabs(0.5f * (b.x0 + b.x1) - 117.5f) * ppx <= 0.51f);
    // a key wider than its box grows away from the screen's middle: "Select (Enter)" on the right keeps the ring's left
    // edge (the word is left of it), "(Enter) Back" on the left its right edge
    for (float x0 : {584.5f, 34.5f}) {
        std::vector<HudVertex> ring, ro;
        quad(ring, x0, 407.8f, x0 + 21, 427.4f, 1, 33, 22, 54, 128, 64);
        quad(ring, x0 + 5, 412.5f, x0 + 16, 422.75f, 2, 3, 13, 14, 128, 64);
        CHECK(b3replay::prompt_substitute("Buttons", 128, 64, ring, a, ro, kUa, ppy));
        const Box6 e = box6(ro, 6);
        CHECK(std::fabs((e.x1 - e.x0) * ppx - float(a.icon_cell(PadButton::kCross).w)) < 1e-2f && e.x1 - e.x0 > 21.0f);
        if (x0 > 320) CHECK(std::fabs(e.x0 - x0) * ppx <= 0.51f);
        else CHECK(std::fabs(e.x1 - (x0 + 21)) * ppx <= 0.51f);
    }
    // the keyboard's Start key (Esc) in Start's place: the Esc key at face height
    CHECK(holds(a, a.icon_cell(PadButton::kStart).r, b3replay::glyphset::get("key_esc", a.face_px())));
    // a key the set has no icon for: the drawn key cap (the rest stay icons)
    std::vector<b3native::input::KeyBinding> odd = {{b3native::input::sc::Return, b3native::input::Ds2::Cross}, {45, b3native::input::Ds2::Triangle}};
    PromptAtlas o;
    o.build(PromptDevice::kKeyboard, b3replay::prompt_keys(odd, false), 720);
    CHECK(o.icon(PadButton::kCross) && !o.icon(PadButton::kTriangle) && coverage(o, o.cell(PadButton::kTriangle, GlyphLayer::kBase)) > 0.01f);
    // its ring (the face buttons' shared base piece) then draws the key's own base, not Cross's empty one
    std::vector<HudVertex> tri, out;
    quad(tri, 34.5f, 407.8f, 55.5f, 427.4f, 1, 33, 22, 54, 128, 64);
    quad(tri, 38.5f, 411.5f, 51.5f, 423.6f, 15, 2, 28, 15, 128, 64);
    CHECK(b3replay::prompt_substitute("Buttons", 128, 64, tri, o, out, kUa, ppy) && !samples_empty(o, out, 0));
    CHECK(near(std::min(out[0].u, out[1].u), o.cell(PadButton::kTriangle, GlyphLayer::kBase).u0));
}

// remap1: a pad's bindings moved Cross to East (and Circle to South): the prompts show the bound positions; the
// defaults change nothing (PromptKeys{})
TEST(remapped_pad_glyphs) {
    using b3native::input::Ds2;
    std::array<Ds2, 16> same{};
    for (int b = 0; b < 16; ++b) same[std::size_t(b)] = Ds2(b);
    CHECK(b3replay::prompt_pad_glyphs(same) == PromptKeys{});
    std::array<Ds2, 16> swapped = same;
    swapped[std::size_t(Ds2::Cross)] = Ds2::Circle;
    swapped[std::size_t(Ds2::Circle)] = Ds2::Cross;
    const PromptKeys k = b3replay::prompt_pad_glyphs(swapped);
    CHECK(k.shown(PadButton::kCross) == PadButton::kCircle && k.shown(PadButton::kCircle) == PadButton::kCross);
    CHECK(k.shown(PadButton::kSquare) == PadButton::kSquare && k.pad_remapped());
    CHECK(b3replay::prompt_label(PromptDevice::kXbox, PadButton::kCross, k) == "B");
    CHECK(b3replay::prompt_label(PromptDevice::kPlayStation, PadButton::kCross, k) == "CIRCLE");
    CHECK(b3replay::prompt_label(PromptDevice::kXbox, PadButton::kSquare, k) == "X");
    CHECK(b3replay::prompts_substituted(PromptDevice::kPlayStation, k));
    // the PlayStation: Cross's draw shows the Circle icon (glyphs: every button is the set's icon)
    PromptAtlas ps;
    ps.build(PromptDevice::kPlayStation, k, 1080);
    CHECK(holds(ps, ps.icon_cell(PadButton::kCross).r, b3replay::glyphset::get("ps_circle_sym", ps.face_px())));
    CHECK(holds(ps, ps.icon_cell(PadButton::kSquare).r, b3replay::glyphset::get("ps_square_sym", ps.face_px())));
    std::vector<HudVertex> cross, out;
    quad(cross, 584.5f, 407.8f, 605.5f, 427.4f, 1, 33, 22, 54, 128, 64);
    quad(cross, 589.5f, 412.5f, 600.5f, 422.75f, 2, 3, 13, 14, 128, 64);
    CHECK(b3replay::prompt_substitute("Buttons", 128, 64, cross, ps, out) && near(std::min(out[6].u, out[7].u), ps.icon_cell(PadButton::kCross).r.u0));
    // Xbox: Cross's symbol cell now holds B (East's letter), drawn differently from the default A
    PromptAtlas xa, xb;
    xa.build(PromptDevice::kXbox, {}, 1080);
    xb.build(PromptDevice::kXbox, k, 1080);
    CHECK(xa.rgba() != xb.rgba());
    PromptAtlas xc;
    xc.build(PromptDevice::kXbox, b3replay::prompt_pad_glyphs(same), 1080);
    CHECK(xa.rgba() == xc.rgba());
}

// padr2: the default pad binds L2 / R2 to the stick clicks, so their prompts show L3 / R3 (the HUD's Crashbreaker
// picture "R2Button" next to CRASHBREAKER [C 0x3A3250]: one quad of the whole 64 x 32 raster); the other pictures stay
TEST(default_pad_stick_click_glyphs) {
    using b3native::input::Ds2;
    std::array<Ds2, 16> def{};   // input_bindings.h pad_glyphs(default_player(0)) (test_input_bindings checks it)
    for (int b = 0; b < 16; ++b) def[std::size_t(b)] = Ds2(b);
    def[std::size_t(Ds2::L2)] = Ds2::L3;
    def[std::size_t(Ds2::R2)] = Ds2::R3;
    const PromptKeys k = b3replay::prompt_pad_glyphs(def);
    CHECK(k.shown(PadButton::kR2) == PadButton::kR3 && k.shown(PadButton::kL2) == PadButton::kL3);
    CHECK(k.shown(PadButton::kR1) == PadButton::kR1 && k.shown(PadButton::kCross) == PadButton::kCross);
    CHECK(b3replay::prompt_label(PromptDevice::kPlayStation, PadButton::kR2, k) == "R3");
    CHECK(b3replay::prompt_label(PromptDevice::kPlayStationModern, PadButton::kR2, k) == "R3");
    CHECK(b3replay::prompt_label(PromptDevice::kXbox, PadButton::kR2, k) == "RS");
    CHECK(b3replay::prompt_label(PromptDevice::kNintendo, PadButton::kR2, k) == "RS");
    CHECK(b3replay::prompt_label(PromptDevice::kGeneric, PadButton::kR2, k) == "R3");
    CHECK(b3replay::prompt_label(PromptDevice::kXbox, PadButton::kL2, k) == "LS");
    CHECK(b3replay::prompt_texture("R2Button") && b3replay::prompt_texture("L1Button") && b3replay::prompt_texture("l2button"));
    CHECK(!b3replay::prompt_texture("R3Button"));
    CHECK(b3replay::prompt_icon_name(PromptDevice::kPlayStation, PadButton::kR2, k) == "ps_r3");
    CHECK(b3replay::prompt_icon_name(PromptDevice::kXbox, PadButton::kR2, k) == "xb_rs");
    CHECK(b3replay::prompt_icon_name(PromptDevice::kNintendo, PadButton::kR2, k) == "sw_stick_r");
    for (PromptDevice d : {PromptDevice::kPlayStation, PromptDevice::kPlayStationModern, PromptDevice::kXbox, PromptDevice::kNintendo,
                           PromptDevice::kGeneric}) {
        PromptAtlas a;
        a.build(d, k, 1080);
        const float ppy = 1080.0f / 448.0f;
        // the HUD's R2 picture: 45 x 25 at (200, 100), the whole raster
        std::vector<HudVertex> r2, out;
        quad(r2, 200, 100, 245, 125, 0, 0, 64, 32, 64, 32);
        CHECK(b3replay::prompt_substitute("R2Button", 64, 32, r2, a, out, 0.0f, ppy));
        CHECK(out.size() == 12);   // base, then symbol
        if (out.size() != 12) continue;
        if (a.icon(PadButton::kR2)) {
            // glyphs: the stick's icon (R3 / RS) at the face height, centred on the picture (texels 5,4 .. 59,28: 222.5,
            // 112.5); the base nothing
            CHECK(samples_empty(a, out, 0));
            const Box6 b = box6(out, 6);
            CHECK(std::fabs((b.y1 - b.y0) * ppy - float(a.face_px())) < 1e-2f);
            CHECK(std::fabs(0.5f * (b.x0 + b.x1) - 222.5f) * ppy <= 0.51f && std::fabs(0.5f * (b.y0 + b.y1) - 112.5f) * ppy <= 0.51f);
            // a mirrored draw: the icon upright all the same
            std::vector<HudVertex> m;
            quad(m, 200, 100, 245, 125, 64, 0, 0, 32, 64, 32);
            CHECK(b3replay::prompt_substitute("R2Button", 64, 32, m, a, out, 0.0f, ppy) && out.size() == 12);
            for (std::size_t i = 6; i < out.size(); ++i) CHECK(near(out[i].u, out[i].x < 222.5f ? a.icon_cell(PadButton::kR2).r.u0 : a.icon_cell(PadButton::kR2).r.u1));
        } else {
            CHECK(d == PromptDevice::kGeneric);
            CHECK(near(out[0].u, a.cell(PadButton::kR2, GlyphLayer::kBase).u0) && near(out[6].u, a.cell(PadButton::kR2, GlyphLayer::kSymbol).u0));
            CHECK(near(out[2].u, a.cell(PadButton::kR2, GlyphLayer::kBase).u1) && near(out[8].v, a.cell(PadButton::kR2, GlyphLayer::kSymbol).v1));
            // over the picture's part of the quad (texels 5,4 .. 59,28)
            CHECK(near(out[0].x, 200 + 45 * 5.0f / 64) && near(out[0].y, 100 + 25 * 4.0f / 32));
            CHECK(near(out[2].x, 200 + 45 * 59.0f / 64) && near(out[2].y, 100 + 25 * 28.0f / 32));
            CHECK(near(out[6].x, out[0].x) && near(out[8].y, out[2].y));
            CHECK(coverage(a, a.cell(PadButton::kR2, GlyphLayer::kSymbol)) > 0.02f);
            std::vector<HudVertex> m;
            quad(m, 200, 100, 245, 125, 64, 0, 0, 32, 64, 32);
            CHECK(b3replay::prompt_substitute("R2Button", 64, 32, m, a, out) && out.size() == 12 &&
                  near(out[0].u, a.cell(PadButton::kR2, GlyphLayer::kBase).u1) && near(out[0].x, 200 + 45 * 5.0f / 64));
        }
        // R1 (Impact Time), as captured (the crash run, 1280 x 720, poll 12100: "R1 IMPACT TIME"): texels 1,1..64,32
        // over 443.38,28.88..487.38,51.31; every device redraws it (glyphs: the PlayStation's own icons too)
        std::vector<HudVertex> r1;
        quad(r1, 443.38f, 28.88f, 487.38f, 51.31f, 1, 1, 64, 32, 64, 32);
        CHECK(b3replay::prompt_substitute("R1Button", 64, 32, r1, a, out));
        // the front end's shoulder picture by its raster name (base then symbol, the button's rectangle)
        std::vector<HudVertex> l2;
        quad(l2, 100, 100, 135, 115, 7, 5, 57, 26, 64, 32);
        quad(l2, 100, 100, 135, 115, 7, 5, 57, 26, 64, 32);
        CHECK(b3replay::prompt_substitute("L2Button", 64, 32, l2, a, out) && out.size() == 12);
    }
    // the PlayStation's R2 cell now reads R3: the atlas differs from the defaults'
    PromptAtlas own, moved;
    own.build(PromptDevice::kPlayStation, {}, 1080);
    moved.build(PromptDevice::kPlayStation, k, 1080);
    CHECK(own.rgba() != moved.rgba());
    CHECK(holds(moved, moved.icon_cell(PadButton::kR2).r, b3replay::glyphset::get("ps_r3", moved.face_px())));
}

// promptround: a round button drawn in a box that is not its own (Impact Time's R1 picture bound to the pad's South) stays
// round on screen, its letter shrinks with its disc, and the menu's face buttons (already square on screen) keep their
// quads; one letter is centred on its strokes' weight
TEST(round_buttons_stay_round_on_screen) {
    using b3native::input::Ds2;
    std::array<Ds2, 16> def{};
    for (int b = 0; b < 16; ++b) def[std::size_t(b)] = Ds2(b);
    def[std::size_t(Ds2::R1)] = Ds2::Cross;
    const PromptKeys k = b3replay::prompt_pad_glyphs(def);
    CHECK(k.shown(PadButton::kR1) == PadButton::kCross);
    PromptAtlas a;
    a.build(PromptDevice::kGeneric, k, 720);   // (glyphs: the generic pad's are the drawn ones)
    CHECK(a.round(PadButton::kR1) && a.round(PadButton::kCross) && !a.round(PadButton::kL1) && !a.round(PadButton::kR2));
    const float ua = 448.0f / 480.0f;   // the 640 x 448 2D in the 4:3 box
    // the ink's size on screen (y units) of layer `l` of the six vertices from `o`, its cell button `b`
    auto ink_on_screen = [&](const std::vector<HudVertex>& out, std::size_t o, PadButton b, GlyphLayer l, float& w, float& h) {
        float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
        for (std::size_t i = o; i < o + 6; ++i) { x0 = std::min(x0, out[i].x); x1 = std::max(x1, out[i].x); y0 = std::min(y0, out[i].y); y1 = std::max(y1, out[i].y); }
        const PromptAtlas::Rect c = a.cell(b, l), ink = a.ink(b, l);
        w = (x1 - x0) * ua * (ink.u1 - ink.u0) / (c.u1 - c.u0);
        h = (y1 - y0) * (ink.v1 - ink.v0) / (c.v1 - c.v0);
    };
    std::vector<HudVertex> r1, out;
    quad(r1, 443.38f, 28.88f, 487.38f, 51.31f, 1, 1, 64, 32, 64, 32);   // as captured (the crash run, poll 12100)
    CHECK(b3replay::prompt_substitute("R1Button", 64, 32, r1, a, out, ua) && out.size() == 12);
    if (out.size() == 12) {
        float bw = 0, bh = 0, sw = 0, sh = 0;
        ink_on_screen(out, 0, PadButton::kR1, GlyphLayer::kBase, bw, bh);
        ink_on_screen(out, 6, PadButton::kR1, GlyphLayer::kSymbol, sw, sh);
        CHECK(std::fabs(bw / bh - 1.0f) < 0.03f);   // was 0.87: an upright oval
        // the symbol's quad the base's (the same centre and size)
        for (std::size_t i = 0; i < 6; ++i) CHECK(std::fabs(out[i].x - out[i + 6].x) < 1e-3f && std::fabs(out[i].y - out[i + 6].y) < 1e-3f);
        // the disc's middle where the picture's middle was
        CHECK(std::fabs(0.5f * (out[0].x + out[2].x) - (443.38f + 44.0f * 31.0f / 63.0f)) < 0.01f);
        // the letter as big against its ring as in a face button's own box (it was 0.81, over the ring's edge)
        PromptAtlas::Rect fb = a.ink(PadButton::kCross, GlyphLayer::kBase), fs = a.ink(PadButton::kCross, GlyphLayer::kSymbol);
        PromptAtlas::Rect rb = a.ink(PadButton::kR1, GlyphLayer::kBase), rs = a.ink(PadButton::kR1, GlyphLayer::kSymbol);
        const float own = (fs.v1 - fs.v0) / (fb.v1 - fb.v0), in_r1 = (rs.v1 - rs.v0) / (rb.v1 - rb.v0);
        CHECK(std::fabs(own - in_r1) < 0.08f && in_r1 < 0.7f);
    }
    // the menu's prompt bar (the select mode page, as traced): the ring 21 x 19.62 is square on screen, so kept
    std::vector<HudVertex> menu, mo;
    quad(menu, 34.5f, 407.81f, 55.5f, 427.44f, 1, 33, 22, 54, 128, 64);
    quad(menu, 38.5f, 411.56f, 51.5f, 423.69f, 15, 2, 28, 15, 128, 64);
    CHECK(b3replay::prompt_substitute("Buttons", 128, 64, menu, a, mo, ua) && mo.size() == 12);
    if (mo.size() == 12) {
        CHECK(std::fabs(mo[0].x - 34.5f) < 0.05f && std::fabs(mo[2].x - 55.5f) < 0.05f && std::fabs(mo[0].y - 407.81f) < 0.05f);
        CHECK(std::fabs(0.5f * (mo[6].x + mo[8].x) - 45.0f) < 1e-3f && std::fabs(0.5f * (mo[6].y + mo[8].y) - 417.625f) < 1e-3f);
    }
    // a pill (not round) is left as the game's picture lays it out
    std::vector<HudVertex> l1, lo;
    quad(l1, 100, 100, 135, 115, 7, 5, 57, 26, 64, 32);
    quad(l1, 100, 100, 135, 115, 7, 5, 57, 26, 64, 32);
    CHECK(b3replay::prompt_substitute("L1Button", 64, 32, l1, a, lo, ua) && lo.size() == 12 && near(lo[0].x, 100) && near(lo[2].x, 135));
    // one letter on its strokes' weight: B's stem pulls it left of its box's middle; A and X are symmetric
    using b3replay::glyph::text_mass_x;
    using b3replay::glyph::text_width;
    CHECK(text_mass_x("B", 100, 10) < 0.5f * text_width("B", 100, 10) - 1.0f);
    CHECK(std::fabs(text_mass_x("A", 100, 10) - 0.5f * text_width("A", 100, 10)) < 0.01f);
    CHECK(std::fabs(text_mass_x("X", 100, 10) - 0.5f * text_width("X", 100, 10)) < 0.01f);
}

TEST(substitutes_the_dpad_arms) {
    PromptAtlas a;
    a.build(PromptDevice::kKeyboard, b3replay::prompt_keys(b3native::input::default_key_map(), false), 720);
    const float ppy = 720.0f / 448.0f, ppx = ppy * kUa;
    // the d-pad hint as captured (select mode, poll 9600): up (flipped: its tip, texel row 0, at the centre), down,
    // left (mirrored), right; the pad's centre (the arms' inner ends) 320, 417.62
    std::vector<HudVertex> tri, out;
    quad(tri, 313, 402.69f, 327, 417.62f, 1, 0, 15, 16, 32, 16, true);
    quad(tri, 313, 417.62f, 327, 432.56f, 1, 0, 15, 16, 32, 16);
    quad(tri, 304, 411.12f, 320, 424.19f, 31, 1, 15, 15, 32, 16);
    quad(tri, 320, 411.12f, 336, 424.19f, 15, 1, 31, 15, 32, 16);
    CHECK(b3replay::prompt_substitute("dpad", 32, 16, tri, a, out, kUa, ppy) && out.size() == tri.size());
    // glyphs: one icon -- the keyboard's arrow keys, the inverted T (arrowkeys, 2026-12-16) -- all four arms
    // drawn: none lit; centred on the pad, as high as a face button, one texel a pixel; the other quads draw nothing
    const PromptAtlas::Icon& t = a.dpad_icon(0);
    CHECK(holds(a, t.r, b3replay::glyphset::get("key_arrows", int(std::lround(float(a.face_px()) * b3replay::kArrowClusterScale)))));   // (keyweights: kArrowClusterScale)
    const Box6 b = box6(out, 0);
    CHECK(std::fabs((b.x1 - b.x0) * ppx - float(t.w)) < 1e-2f && std::fabs((b.y1 - b.y0) * ppy - float(t.h)) < 1e-2f);
    // (keyweights: kArrowClusterScale x the pad, its right edge where the pad's would be -- centre 320 less half the growth -- the word
    // after it keeping its gap; centred vertically)
    const float tw = float(t.w) / ppx, grow_x = 0.5f * (tw - tw / b3replay::kArrowClusterScale);
    CHECK(std::fabs(0.5f * (b.x0 + b.x1) - (320.0f - grow_x)) * ppx <= 0.51f && std::fabs(0.5f * (b.y0 + b.y1) - 417.62f) * ppy <= 0.51f);
    CHECK(on_pixel_edge(b.x0, ppx) && on_pixel_edge(b.y0, ppy));
    CHECK(near(std::min(out[0].u, out[1].u), t.r.u0));
    for (std::size_t q = 1; q < 4; ++q) CHECK(samples_empty(a, out, q * 6));
    // the game tints the arms with the menu's text colour: the icon keeps its own (white at the arms' alpha)
    std::vector<HudVertex> tinted = tri, to;
    for (HudVertex& v : tinted) { v.rgba[0] = 0x16; v.rgba[1] = 0x26; v.rgba[2] = 0x30; v.rgba[3] = 0x60; }
    CHECK(b3replay::prompt_substitute("dpad", 32, 16, tinted, a, to, kUa, ppy) && to[0].rgba[0] == 0x40 && to[0].rgba[2] == 0x40 && to[0].rgba[3] == 0x60);
    // Left and Right alone (the "Change" hint): those two keys lit
    std::vector<HudVertex> lr(tri.begin() + 12, tri.end()), lo;
    CHECK(b3replay::prompt_substitute("dpad", 32, 16, lr, a, lo, kUa, ppy) && near(std::min(lo[0].u, lo[1].u), a.dpad_icon(4u | 8u).r.u0));
    CHECK(a.dpad_icon(4u | 8u).r.u0 != t.r.u0);
    // a pad's d-pad: the game's arms where it puts them (its tint, flips and mirrors), each the set's arm
    PromptAtlas x;
    x.build(PromptDevice::kXbox, {}, 720);
    std::vector<HudVertex> xo;
    CHECK(b3replay::prompt_substitute("dpad", 32, 16, tri, x, xo, kUa, ppy));
    for (std::size_t k = 0; k < tri.size(); ++k) CHECK(xo[k].x == tri[k].x && xo[k].y == tri[k].y && xo[k].rgba[0] == tri[k].rgba[0]);
    const PromptAtlas::Rect xud = x.dpad_arm(false), xlr = x.dpad_arm(true);
    CHECK(near(xo[0].u, xud.u0) && near(xo[0].v, xud.v1));   // up: the top vertex samples the arm's outer end
    CHECK(near(xo[6].v, xud.v0));                              // down: its top vertex the inner end
    CHECK(near(xo[12].u, xlr.u1) && near(xo[18].u, xlr.u0));   // left mirrored, right not
    // a quad that is no arm: the game's draw
    std::vector<HudVertex> odd = tri;
    quad(odd, 0, 0, 8, 8, 0, 0, 8, 8, 32, 16);
    CHECK(!b3replay::prompt_substitute("dpad", 32, 16, odd, a, xo, kUa, ppy) && !b3replay::prompt_substitute("dpad", 32, 16, odd, x, xo, kUa, ppy));
}

// ---- the title's "Press START button to continue" (2026-11-10) ----

namespace {

// A font as the capture publishes it: letters, digits and '.' 8 x 10 texels on a 9 x 11 grid in a 200 x 100 raster
// (TEX0 256 x 128: a record's uv is in those units), advance 9; the space has no picture (u -1), advance 5
struct TestFont {
    b3replay::HostFont f;
    b3replay::HudTexture t;
    TestFont() {
        t.w = 200; t.h = 100; t.tw = 256; t.th = 128;
        const std::u16string cs = u"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.";
        for (std::size_t i = 0; i < cs.size(); ++i) {
            b3replay::HostFontGlyph g;
            g.u = float(i % 20 * 9) / 256.0f;
            g.v = float(i / 20 * 11) / 128.0f;
            g.w = 8.0f / 256.0f;
            g.h = 10.0f / 128.0f;
            g.advance = 9;
            g.code = cs[i];
            f.glyphs.push_back(g);
        }
        b3replay::HostFontGlyph sp;
        sp.u = -1; sp.advance = 5; sp.code = u' ';
        f.glyphs.push_back(sp);
    }
    // `s` laid out as RenderString does, at (x, y), `k` 2D units per texel; `rgba` each vertex's colour
    void draw(std::vector<HudVertex>& tri, std::u16string_view s, float x, float y, float k = 1.0f, std::uint8_t a = 0x80) const {
        for (char16_t c : s) {
            const b3replay::HostFontGlyph* g = nullptr;
            for (const auto& gg : f.glyphs) if (gg.code == c) g = &gg;
            if (g->u >= 0) {
                const float u0 = g->u * 256.0f, v0 = g->v * 128.0f;   // texels of the raster (as `quad` takes them)
                const std::size_t at = tri.size();
                quad(tri, x, y, x + 8 * k, y + 10 * k, u0, v0, u0 + 8, v0 + 10, 200, 100);
                for (std::size_t m = at; m < tri.size(); ++m) tri[m].rgba[3] = a;
            }
            x += g->advance * k;
        }
    }
};

}  // namespace

TEST(title_line_glyphs_read_back) {
    const TestFont tf;
    std::vector<HudVertex> tri;
    tf.draw(tri, u"Press START button to continue", 100, 300);
    CHECK(b3replay::font_quad_chars(tf.f, tf.t, tri) == u"PressSTARTbuttontocontinue");
    // a quad that is no glyph of the font: 0
    quad(tri, 0, 0, 8, 10, 190, 90, 198, 100, 200, 100);
    CHECK(b3replay::font_quad_chars(tf.f, tf.t, tri).back() == 0);
}

namespace {

// A line of the inline table made from its text (the test's own lines), the button's words `span` in it
b3replay::InlineButtonLine test_line(std::u16string_view line, std::u16string_view span, PadButton b) {
    std::u16string letters, before;
    const std::size_t at = line.find(span);
    for (std::size_t i = 0; i < line.size(); ++i)
        if (line[i] != u' ') { letters.push_back(line[i]); if (i < at) before.push_back(line[i]); }
    std::size_t span_letters = 0;
    for (char16_t c : span) span_letters += c != u' ';
    b3replay::InlineButtonLine l;
    l.hash = b3replay::inline_line_hash(letters);
    l.letters = std::uint16_t(letters.size());
    l.span_first = std::uint16_t(before.size());
    l.span_letters = std::uint16_t(span_letters);
    l.button = b;
    return l;
}

const std::vector<b3replay::InlineButtonLine>& test_lines() {
    static const std::vector<b3replay::InlineButtonLine> k = {
        test_line(u"Press START button to continue", u"START button", PadButton::kStart),
        test_line(u"PRESS R1 BUTTON TO BOOST", u"R1 BUTTON", PadButton::kR1),
        test_line(u"WHEN CRASHING HOLD THE R1 BUTTON FOR AFTERTOUCH", u"THE R1 BUTTON", PadButton::kR1)};
    return k;
}

}  // namespace

TEST(inline_line_table) {
    // inline1: the game's lines by hash; the hash as the table was made (h * 1000003 + code + 1); every entry's words
    // inside its line
    CHECK(b3replay::inline_line_hash(u"") == 0 && b3replay::inline_line_hash(u"A") == 0x42);
    CHECK(b3replay::inline_line_hash(u"AB") == 0x42ULL * 1000003ULL + 0x43);
    const auto& t = b3replay::inline_button_lines();
    CHECK(t.size() == 22);
    for (const auto& l : t) CHECK(l.span_letters > 0 && l.span_first + l.span_letters <= l.letters);
    // the US title line's entry is the test's own (the same letters, the same words)
    CHECK(t[0].hash == test_lines()[0].hash && t[0].span_first == 5 && t[0].span_letters == 11);
}

TEST(inline_line_matcher) {
    const TestFont tf;
    auto find = [&](const std::vector<HudVertex>& tri) {
        return b3replay::find_inline_button_lines(tri, b3replay::font_quad_chars(tf.f, tf.t, tri), test_lines());
    };
    {   // the line alone: found, "START button" its quads 5..15, one row
        std::vector<HudVertex> tri;
        tf.draw(tri, u"Press START button to continue", 100, 300);
        const auto m = find(tri);
        CHECK(m.size() == 1 && m[0].line_first == 0 && m[0].line_quads == 26 && m[0].word_first == 5 && m[0].word_quads == 11);
        CHECK(m.size() == 1 && m[0].row_first == 0 && m[0].row_quads == 26 && m[0].button == PadButton::kStart);
    }
    {   // in one draw with other text (the copyright line above it, a shadow pass of it first): each copy found
        std::vector<HudVertex> tri;
        tf.draw(tri, u"Copyright 2004", 200, 400);
        tf.draw(tri, u"Press START button to continue", 101, 301);
        tf.draw(tri, u"Press START button to continue", 100, 300);
        tf.draw(tri, u"START", 100, 360);
        const auto m = find(tri);
        CHECK(m.size() == 2 && m[0].word_first == 13 + 5 && m[1].word_first == 13 + 26 + 5);
    }
    // never other text: the main menu's START item, the line inside a longer one (either end), a letter missing
    for (std::u16string_view s : {u"START", u"Press START button to continue.", u"Now Press START button to continue",
                                  u"Press STRT button to continue", u"PRESS R1 BUTTON TO BOOSTS"}) {
        std::vector<HudVertex> tri;
        tf.draw(tri, s, 100, 300);
        CHECK(find(tri).empty());
    }
    {   // a line the game wrapped: found, the words' row alone moves
        std::vector<HudVertex> tri;
        tf.draw(tri, u"WHEN CRASHING HOLD", 100, 300);
        tf.draw(tri, u"THE R1 BUTTON FOR AFTERTOUCH", 100, 315);
        const auto m = find(tri);
        CHECK(m.size() == 1 && m[0].word_first == 16 && m[0].word_quads == 11 && m[0].row_first == 16 && m[0].row_quads == 24);
        CHECK(m.size() == 1 && m[0].button == PadButton::kR1);
    }
    {   // but never with the button's words split over two rows, or rows out of order
        std::vector<HudVertex> tri;
        tf.draw(tri, u"Press START", 100, 300);
        tf.draw(tri, u"button to continue", 100, 320);
        CHECK(find(tri).empty());
        std::vector<HudVertex> up;
        tf.draw(up, u"WHEN CRASHING HOLD", 100, 330);
        tf.draw(up, u"THE R1 BUTTON FOR AFTERTOUCH", 100, 300);
        CHECK(find(up).empty());
    }
}

TEST(inline_button_drawn_as_the_device_button) {
    const TestFont tf;
    std::vector<HudVertex> tri, text, glyph;
    tf.draw(tri, u"Press START button to continue", 100, 300, 1.5f, 0x40);   // 1.5 units per texel, half faded
    const std::u16string chars = b3replay::font_quad_chars(tf.f, tf.t, tri);
    // every device's Start icon, the PlayStation's START pill too
    for (PromptDevice d : {PromptDevice::kPlayStation, PromptDevice::kXbox, PromptDevice::kPlayStationModern, PromptDevice::kNintendo, PromptDevice::kKeyboard}) {
        PromptAtlas a;
        a.build(d, b3replay::prompt_keys(b3native::input::default_key_map(), false), 720);
        const float ppy = 720.0f / 448.0f, ppx = ppy * kUa;
        CHECK(b3replay::inline_button_swap(tri, chars, a, text, glyph, test_lines()));
        CHECK(text.size() == (26 - 11) * 6 && glyph.size() == 6);
        if (glyph.size() != 6) continue;
        // the icon one texel a pixel, centred on the words ("START button": x 100 + (5 x 9 + 5) x 1.5 = 175 .. 329.5;
        // y 300..315) on whole pixels
        const PromptAtlas::Icon& ic = a.icon_cell(PadButton::kStart);
        const Box6 b = box6(glyph, 0);
        CHECK(std::fabs((b.x1 - b.x0) * ppx - float(ic.w)) < 1e-2f && std::fabs((b.y1 - b.y0) * ppy - float(ic.h)) < 1e-2f);
        CHECK(std::fabs(0.5f * (b.x0 + b.x1) - 252.25f) * ppx <= 0.51f && std::fabs(0.5f * (b.y0 + b.y1) - 307.5f) * ppy <= 0.51f);
        CHECK(on_pixel_edge(b.x0, ppx) && on_pixel_edge(b.y0, ppy));
        CHECK(near(std::min(glyph[0].u, glyph[1].u), ic.r.u0));
        CHECK(glyph[0].rgba[3] == 0x40 && glyph[5].rgba[3] == 0x40);   // the line's fade
        // the other words move in by half the difference each side: the line keeps its centre
        const float gw = float(ic.w) / ppx, half = 0.5f * (gw - 154.5f);
        CHECK(std::fabs(text[0].x - (100.0f - half)) < 1e-3f);                           // "P"
        float lo = 1e30f, hi = -1e30f;
        for (const HudVertex& v : text) { lo = std::min(lo, v.x); hi = std::max(hi, v.x); }
        float lo0 = 1e30f, hi0 = -1e30f;
        for (const HudVertex& v : tri) { lo0 = std::min(lo0, v.x); hi0 = std::max(hi0, v.x); }
        CHECK(std::fabs((lo + hi) - (lo0 + hi0)) < 1e-3f);
        CHECK(std::fabs(text[5 * 6].x - (tri[16 * 6].x + half)) < 1e-3f);                  // "t" of to
    }
    {   // R1: the device's R1 (the keyboard's: the key bound to it); a wrapped line keeps its other row
        std::vector<HudVertex> wt;
        tf.draw(wt, u"WHEN CRASHING HOLD", 100, 300);
        tf.draw(wt, u"THE R1 BUTTON FOR AFTERTOUCH", 100, 315);
        PromptAtlas a;
        a.build(PromptDevice::kKeyboard, b3replay::prompt_keys(b3native::input::default_key_map(), false), 720);
        CHECK(b3replay::inline_button_swap(wt, b3replay::font_quad_chars(tf.f, tf.t, wt), a, text, glyph, test_lines()));
        CHECK(text.size() == (40 - 11) * 6 && !glyph.empty());
        for (std::size_t k = 0; k < 16 * 6; ++k) CHECK(text[k].x == wt[k].x);   // the first row as it was
        const Box6 b = box6(glyph, 0);
        CHECK(b.y0 > 310.0f);   // on the second row (the first ends at 310)
    }
    // the generic pad (no icon in the set): the drawn button, base then symbol
    PromptAtlas g;
    g.build(PromptDevice::kGeneric, {}, 720);
    CHECK(b3replay::inline_button_swap(tri, chars, g, text, glyph, test_lines()) && glyph.size() == 12);
}

TEST(series_glyphs_beside_the_arrows) {
    // carsel1: the car pages' series arrows ("CarArrow", 16 x 16 here, centred on y 89, the name between them) get the
    // device's L1 left of the left one and R1 right of the right one; other CarArrow quads (the car list's, one above
    // the other) are not a pair
    std::vector<HudVertex> left, right, list;
    quad(left, 440, 81, 456, 97, 0, 0, 16, 16, 32, 16);
    quad(right, 578, 81, 594, 97, 16, 0, 0, 16, 32, 16);   // mirrored
    quad(list, 100, 120, 116, 136, 0, 0, 16, 16, 32, 16);
    quad(list, 100, 300, 116, 316, 0, 0, 16, 16, 32, 16);
    for (auto* t : {&left, &right}) for (HudVertex& v : *t) { v.rgba[0] = 0x80; v.rgba[1] = 0x60; v.rgba[2] = 0x10; v.rgba[3] = 0x50; }
    for (PromptDevice d : {PromptDevice::kPlayStation, PromptDevice::kXbox, PromptDevice::kKeyboard}) {
        PromptAtlas a;
        a.build(d, b3replay::prompt_keys(b3native::input::default_key_map(), false), 720);
        const float ppy = 720.0f / 448.0f, ppx = ppy * kUa;
        std::vector<std::vector<HudVertex>> out;
        CHECK(b3replay::series_glyphs({&list, &left, &right}, a, out));
        CHECK(out.size() == 3 && out[0].empty() && out[1].size() == 6 && out[2].size() == 6);
        if (out.size() != 3 || out[1].size() != 6 || out[2].size() != 6) continue;
        // glyphs: the set's L1 / R1 at the series height (15 units: 24 px), one texel a pixel; L1 its right
        // edge `gap` left of the left arrow, R1 its left edge `gap` right of the right one (to the pixel), centred on 89
        const PromptAtlas::Icon& li = a.series_icon(false);
        const float gap = b3replay::kSeriesGlyphGap;
        const Box6 l = box6(out[1], 0), r = box6(out[2], 0);
        CHECK(std::fabs((l.x1 - l.x0) * ppx - float(li.w)) < 1e-2f && std::fabs((l.y1 - l.y0) * ppy - float(li.h)) < 1e-2f);
        CHECK(std::fabs(l.x1 - (440 - gap)) * ppx <= 0.51f && std::fabs(r.x0 - (594 + gap)) * ppx <= 0.51f);
        CHECK(std::fabs(0.5f * (l.y0 + l.y1) - 89.0f) * ppy <= 0.51f && on_pixel_edge(l.x0, ppx) && on_pixel_edge(r.y0, ppy));
        CHECK(near(std::min(out[1][0].u, out[1][1].u), li.r.u0) && near(std::min(out[2][0].u, out[2][1].u), a.series_icon(true).r.u0));
        // as drawn (0x40: a texel shows as it is) at the arrows' alpha
        CHECK(out[1][0].rgba[0] == 0x40 && out[1][0].rgba[1] == 0x40 && out[1][0].rgba[2] == 0x40 && out[2][5].rgba[3] == 0x50);
    }
    // both arrows in one draw: both glyphs after it; no pair (one arrow, or a column): nothing
    std::vector<HudVertex> both = left;
    both.insert(both.end(), right.begin(), right.end());
    PromptAtlas a;
    a.build(PromptDevice::kXbox, {}, 720);
    std::vector<std::vector<HudVertex>> out;
    CHECK(b3replay::series_glyphs({&both}, a, out) && out.size() == 1 && out[0].size() == 12);
    CHECK(!b3replay::series_glyphs({&left, &list}, a, out) && out.size() == 2 && out[0].empty() && out[1].empty());
    CHECK(!b3replay::series_glyphs({&both}, PromptAtlas{}, out));   // no atlas
    // the generic pad: the drawn shoulder cells, base then symbol
    PromptAtlas g;
    g.build(PromptDevice::kGeneric, {}, 720);
    CHECK(b3replay::series_glyphs({&both}, g, out) && out.size() == 1 && out[0].size() == 24);
}

// glyphs (2026-12-17): the set itself -- every icon at every height, the names each device's prompts ask for
TEST(icon_set) {
    namespace gs = b3replay::glyphset;
    const char* const some[] = {"ps_cross", "ps_cross_sym", "ps_ring", "dpad_arm", "ps_start", "ps_select", "ps_options", "ps_create", "xb_a", "xb_menu", "sw_plus", "sw_stick_l",
                                "dpad", "dpad_up", "key_arrows", "key_arrows_right", "key_a", "key_0", "key_f12", "key_esc", "key_space",
                                "key_up", "mouse_left", "mouse_wheel"};
    for (const char* n : some) {
        CHECK(gs::has(n));
        for (int h : {16, 21, 28, 34, 46, 64, 92, 138}) {   // the designs as made
            const gs::Image& im = gs::get(n, h);
            CHECK(im.h == h && im.w >= h * 2 / 3 && im.w == gs::width(n, h) && im.rgba.size() == std::size_t(im.w) * std::size_t(im.h) * 4);
        }
        const gs::Image& a = gs::get(n, 47), &b = gs::get(n, 200);   // filtered down from 64; up from 138
        CHECK(a.h == 47 && b.h == 200 && a.w == gs::width(n, 47));
        CHECK(&gs::get(n, 47) == &a);   // made once
    }
    CHECK(!gs::has("nope") && gs::get("nope", 21).empty() && gs::width("nope", 21) == 0 && gs::get("ps_cross", 0).empty());
    // every design height of an icon is a body that height: alpha on its top and bottom rows (no padding)
    for (int h : {16, 21, 28, 34, 46}) {
        const gs::Image& im = gs::get("key_esc", h);
        int top = 0, bottom = 0;
        for (int x = 0; x < im.w; ++x) { top = std::max(top, int(im.rgba[std::size_t(4 * x + 3)])); bottom = std::max(bottom, int(im.rgba[std::size_t(4 * ((h - 1) * im.w + x) + 3)])); }
        CHECK(top > 200 && bottom > 200);
    }
    CHECK(gs::snap_height(20) == 21 && gs::snap_height(32) == 34 && gs::snap_height(47) == 47 && gs::snap_height(63) == 64 && gs::snap_height(21) == 21);
    // the names: every button of every device but the generic pad's; every key of the default map
    const PromptKeys keys = b3replay::prompt_keys(b3native::input::default_key_map(), false), drive = b3replay::prompt_keys(b3native::input::default_key_map(), true);
    for (PromptDevice d : {PromptDevice::kPlayStation, PromptDevice::kPlayStationModern, PromptDevice::kXbox, PromptDevice::kNintendo, PromptDevice::kKeyboard})
        for (int b = 0; b < b3replay::kPadButtons; ++b) {
            if (d != PromptDevice::kKeyboard || keys.scancode[std::size_t(b)]) CHECK(gs::has(b3replay::prompt_icon_name(d, PadButton(b), keys)));
            if (d == PromptDevice::kKeyboard && drive.scancode[std::size_t(b)]) CHECK(gs::has(b3replay::prompt_icon_name(d, PadButton(b), drive)));
        }
    CHECK(b3replay::prompt_icon_name(PromptDevice::kGeneric, PadButton::kCross, keys).empty());
    CHECK(b3replay::prompt_icon_name(PromptDevice::kPlayStation, PadButton::kStart, keys) == "ps_start");
    CHECK(b3replay::prompt_icon_name(PromptDevice::kNintendo, PadButton::kCross, keys) == "sw_b");
    CHECK(b3replay::key_icon_name(b3native::input::sc::Return) == "key_enter" && b3replay::key_icon_name(b3native::input::sc::Q) == "key_q");
    CHECK(b3replay::key_icon_name(45).empty());   // '-': not in the set (its drawn cap)
    // the painters: the icon at round(h) on whole pixels, its width returned
    b3replay::glyph::Canvas c(200, 60);
    CHECK(b3replay::paint_prompt_glyph(c, 10.4f, 5.6f, 33.6f, PromptDevice::kXbox, PadButton::kCross) == float(gs::width("xb_a", 34)));
    CHECK(c.px[std::size_t(6 * 200 + 10)][3] == 0.0f && c.px[std::size_t((6 + 17) * 200 + 10 + 17)][3] > 0.9f);   // (34 px from 10, 6)
    CHECK(b3replay::paint_mouse(c, 0, 0, 34, 2) == float(gs::width("mouse_wheel", 34)));
    CHECK(b3replay::paint_arrow_keys(c, 0, 0, 34, 15) == float(gs::width("key_arrows", int(std::lround(34.0f * b3replay::kArrowClusterScale)))));   // (keyweights: the cluster's own height)
    CHECK(b3replay::paint_dpad(c, 0, 0, 34, 1) == 34.0f && b3replay::paint_arrow_key(c, 0, 0, 34, 2) == float(gs::width("key_left", 34)));
    CHECK(b3replay::paint_key_cap(c, 0, 0, 34, b3native::input::sc::Space) == float(gs::width("key_space", 34)));
}


// impactkey: the HUD's whole shoulder pictures (Impact Time's R1, the crash style's R2, 0x435AB0's L2) have their words
// on the right, so a key cap wider than the picture keeps the picture's right edge and grows left; shrunk at the
// screen's left edge and past kHudCapMaxBoxes pictures. The pads' icons (narrower than the picture) stay centred.
TEST(hud_key_cap_grows_away_from_the_words) {
    namespace sc = b3native::input::sc;
    CHECK(b3replay::hud_cap_scale(100, 130, 20) == 1.0f && b3replay::hud_cap_scale(100, 130, 90) == 1.0f);
    CHECK(near(b3replay::hud_cap_scale(100, 130, 180), 90.0f / 180.0f));                   // 3 pictures at most
    CHECK(near(b3replay::hud_cap_scale(10, 40, 60), (40.0f - b3replay::kHudCapLeft) / 60.0f));   // the screen's left edge
    const PromptKeys base = b3replay::prompt_keys(b3native::input::default_key_map(), true);
    // Impact Time's quad as captured (texels 1,1..64,32), its picture texels 5..59: the box's right edge
    const float qx0 = 443.38f, qx1 = 487.38f, right = qx0 + (59.0f - 1.0f) / 63.0f * (qx1 - qx0), left = qx0 + (5.0f - 1.0f) / 63.0f * (qx1 - qx0);
    for (int lines : {448, 720, 1080}) {
        const float ppy = float(lines) / 448.0f;
        for (std::uint16_t key : {std::uint16_t(sc::Space), std::uint16_t(sc::Backspace), std::uint16_t(sc::LShift), std::uint16_t(sc::Z),
                                  std::uint16_t(sc::KpEnter), std::uint16_t(0)}) {
            PromptKeys k = base;
            for (PadButton b : {PadButton::kR1, PadButton::kR2, PadButton::kL2}) k.scancode[std::size_t(b)] = key;
            PromptAtlas a;
            a.build(PromptDevice::kKeyboard, k, lines);
            for (const char* n : {"R1Button", "R2Button", "L2Button"}) {
                std::vector<HudVertex> r, out;
                quad(r, qx0, 28.88f, qx1, 51.31f, 1, 1, 64, 32, 64, 32);
                if (!b3replay::prompt_substitute(n, 64, 32, r, a, out, 0.0f, ppy) || out.size() != 12) continue;   // (no key: the game's picture)
                const Box6 b = box6(out, 6);
                CHECK(b.x1 <= right + 1.01f / ppy);                                  // never past the picture's right edge
                if (b.x1 - b.x0 > right - left + 1.01f / ppy) CHECK(std::fabs(b.x1 - right) <= 1.01f / ppy);   // a wide cap: that edge kept
                CHECK(b.x1 - b.x0 <= b3replay::kHudCapMaxBoxes * (right - left) + 1.01f / ppy);
            }
            // the crash style's R2 at the screen's left (a 45 x 25 picture at x 6): a wide cap shrinks, never off the screen
            std::vector<HudVertex> r2, o2;
            quad(r2, 6, 100, 51, 125, 0, 0, 64, 32, 64, 32);
            if (b3replay::prompt_substitute("R2Button", 64, 32, r2, a, o2, 0.0f, ppy) && o2.size() == 12)
                CHECK(box6(o2, 6).x0 >= b3replay::kHudCapLeft - 1.01f / ppy);
        }
    }
    // SPACE (Impact Time's boost on the keyboard) is wider than the picture: it ends at the picture's right edge
    PromptKeys k = base;
    k.scancode[std::size_t(PadButton::kR1)] = sc::Space;
    PromptAtlas a;
    a.build(PromptDevice::kKeyboard, k, 720);
    std::vector<HudVertex> r, out;
    quad(r, qx0, 28.88f, qx1, 51.31f, 1, 1, 64, 32, 64, 32);
    CHECK(b3replay::prompt_substitute("R1Button", 64, 32, r, a, out, 0.0f, 720.0f / 448.0f) && out.size() == 12);
    if (out.size() == 12) {
        const Box6 b = box6(out, 6);
        CHECK(b.x1 - b.x0 > right - left && std::fabs(b.x1 - right) <= 1.01f * 448.0f / 720.0f);
    }
}

TEST_MAIN("button prompts (mac5)")
