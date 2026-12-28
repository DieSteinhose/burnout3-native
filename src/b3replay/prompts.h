// prompts.h -- button prompts for the device in use (mac5, 2026-11-09; docs/remaster-features.md §3): every button glyph
// the game draws (the front end's prompt bar "Select (X)  (T) Back", its d-pad hint, the dialogs' and the race intro's
// prompts, the shoulder-button pictures) shows the PlayStation, Xbox, Nintendo or generic pad's button, or the keyboard's
// key cap with the key actually bound to it. Drawn only: the game's draws keep their place, size, colour and order;
// only their texture and texture coordinates change (and a symbol's quad grows to its button's box, so a key's name
// has room). The PlayStation look is the game's own (no substitution at all), also the default while no device is
// known.
//
// How a prompt reaches the draw list [C retail data + capture, mac5]: a prompt is a text object (GlobalFont) and a
// button object (CGt2dObject, render callback 0x382950 [C func_00382950], prepared by 0x382C00 with a button index
// 0..10) that draws two sprites from the front end's "Buttons" texture (128 x 64): the button's base (the white ring,
// tinted with the menu's text colour) and its symbol (the coloured Cross / Circle / Square / Triangle) inset in it.
// Their texel rectangles come from the static tables the __sinit 0x4D9B10 fills (base: origin D_004C9680, size
// D_004C9620; symbol: D_004C95C0 / D_004C9530; UVs by func_00382CF0): index 0 Triangle (15,2 13x13), 1 Cross (2,3
// 11x11), 2 Start (symbol 67,1 58x36: the button and its "START" label; base 67,39 58x36: its outline), 3/6/7/10
// Square (16,17 11x11), 4/9 Circle (1,16 13x13), the face buttons' base the ring (1,33 21x21); 5 and 8 draw the 64 x 32
// shoulder pictures (textures D_01EA472C / D_01EA4728: "l2button" / "l1button" [G], looked up case-insensitively: the
// GLOBAL.TXD rasters "L2Button" / "L1Button"; 7,5 50x21, base and symbol the same rectangle). The HUD draws the same
// rasters whole, one image quad each (padr2): "R2Button" beside CRASHBREAKER when it is ready (0x3A3250), "R1Button"
// (Impact Time), "L2Button" (0x435AB0); matched by name, any case. The d-pad hint (CB3DPad2dObject, callbacks 0x31C990 / 0x371BE0) draws four arms from "dpad" (32 x 16): the up / down arm (1,0 14x16,
// its tip at v 0: the centre; flipped for up) and the left / right arm (15,1 16x14, its tip at u 0; mirrored for left),
// each arm's colour saying whether that direction does something on the page.
//
// So the renderer recognises those draws by texture name and texel rectangle (prompt_substitute), and redraws them
// from our own atlas (PromptAtlas: shapes and a stroke font, glyphdraw.h, rasterised at the window's size).
#ifndef B3REPLAY_PROMPTS_H
#define B3REPLAY_PROMPTS_H

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "../native/input_keys.h"
#include "hud.h"

namespace b3replay {

// The device whose buttons the prompts show. kPlayStation: the game's own (PS2 / PS3 pads, and no pad known);
// kPlayStationModern (2026-11-09: PS4 / PS5 pads have no Start / Select): the game's face and shoulder pictures,
// its Start as the OPTIONS button. The game never draws a Select prompt [C: the button object's 11 indices, prompts.h
// above, have no Select piece], so CREATE / SHARE are labels only and one modern device serves both pads.
enum class PromptDevice : std::uint8_t { kKeyboard, kPlayStation, kXbox, kNintendo, kGeneric, kPlayStationModern };
const char* prompt_device_name(PromptDevice d);                  // "keyboard", "PlayStation", "PS5", ...
bool prompt_device_parse(std::string_view s, PromptDevice& d);   // a name above, any case ("ps4" / "ps5": the modern one)

// A pad's device from SDL (no SDL here: its values, which nativepad.cpp static_asserts): the pad's type first (PS3:
// the game's own; PS4 / PS5: the modern PlayStation), else the label of its bottom face button (Cross: PlayStation,
// B: Nintendo, A: Xbox, else generic).
constexpr int kSdlTypePS3 = 4, kSdlTypePS4 = 5, kSdlTypePS5 = 6;           // SDL_GamepadType
constexpr int kSdlLabelA = 1, kSdlLabelB = 2, kSdlLabelCross = 5;          // SDL_GamepadButtonLabel
PromptDevice prompt_device_for_pad(int sdl_gamepad_type, int sdl_south_label);

// PC SETTINGS > GAME > INTERFACE > BUTTON PROMPTS (b3settings::Settings::button_prompts): automatic, or one device's always.
// The values are the ini's (the modern PlayStation came last, 6); the page lists it after PlayStation (kPromptModeOrder).
enum class PromptMode : std::uint8_t { kAuto, kPlayStation, kXbox, kNintendo, kGeneric, kKeyboard, kPlayStationModern };
constexpr int kPromptModes = 7;
PromptDevice prompt_resolve(int mode, PromptDevice tracked);   // the device the prompts show

// The DualShock buttons a prompt can name
enum class PadButton : std::uint8_t { kCross, kCircle, kSquare, kTriangle, kL1, kR1, kL2, kR2, kL3, kR3, kStart, kSelect, kCount };
constexpr int kPadButtons = int(PadButton::kCount);
const char* pad_button_name(PadButton b);

// The keys bound to each button (the key caps), from a key map in the menus' or the driving context: per button the
// key a player most likely uses (Enter over Space for Cross in menus; W over Enter for it while driving), 0 = none.
struct PromptKeys {
    std::array<std::uint16_t, kPadButtons> scancode{};
    // remap1 (pad devices): the glyph each button shows when the gamepad bindings moved it, 1 + PadButton (0: its own)
    std::array<std::uint8_t, kPadButtons> pad{};
    bool operator==(const PromptKeys&) const = default;
    PadButton shown(PadButton b) const {
        const std::uint8_t g = std::size_t(b) < pad.size() ? pad[std::size_t(b)] : 0;
        return g ? PadButton(g - 1) : b;
    }
    bool pad_moved(PadButton b) const { return shown(b) != b; }
    bool pad_remapped() const {
        for (std::uint8_t g : pad) if (g) return true;
        return false;
    }
};
PromptKeys prompt_keys(const std::vector<b3native::input::KeyBinding>& map, bool driving);
// the caps of a screen whose keyboard keys are its own (NativePad::set_room_keys' mode): the online waiting room (1 a
// joiner, 2 the host) starts the race with Space and opens the chat with T, RESULTS (5) the chat with T; the title (7)
// starts with Enter. Any other mode: unchanged
void screen_prompt_keys(PromptKeys& k, int mode);
// remap1: a pad device's PromptKeys from the gamepad bindings' glyph positions (input_bindings.h pad_glyphs: per Ds2
// button, the Ds2 button whose default position its first bound input is at). Identity glyphs give PromptKeys{}; the
// default bindings (padr2: L2 / R2 on the stick clicks) show L2 / R2 at L3 / R3.
PromptKeys prompt_pad_glyphs(const std::array<b3native::input::Ds2, 16>& glyphs);
// Whether the prompts substitute the game's button draws at all: every device but the PlayStation (the game's own),
// and the PlayStation too once its gamepad bindings moved a button (the moved buttons are redrawn)
bool prompts_substituted(PromptDevice d, const PromptKeys& keys);
// A key cap's label for an SDL scancode: "ENTER", "ESC", "A", "F1", "UP" ... ("?" for one without a name)
std::string key_cap_name(std::uint16_t scancode);

// The text on a device's button ("A", "LB", "ZL", "+"; the key's name for the keyboard; the PlayStation's own names:
// "CROSS", "L1", "START")
std::string prompt_label(PromptDevice d, PadButton b, const PromptKeys& keys = {});

// Automatic switching (§3): the last device that produced input is the active one. A key press, a pad button or a pad
// connected switches at once; a stick or trigger only when it stays past half way for kAxisHold seconds and not within
// kAxisSettle seconds of the last switch (analog noise or a resting thumb does not flip the prompts while typing).
// Until any input the device is unknown, and the prompts show the PlayStation's (the game's own).
class PromptDeviceTracker {
public:
    static constexpr double kAxisHold = 0.15, kAxisSettle = 0.5;
    void press(PromptDevice d, double t);                    // a key or pad button went down, or a pad connected
    void axis(PromptDevice d, bool past_half, double t);     // a pad's sticks / triggers this frame (each pad, each frame)
    void pads_gone(bool keyboard_used, double t);            // the last pad was removed
    PromptDevice active() const { return known_ ? active_ : PromptDevice::kPlayStation; }
    bool known() const { return known_; }

private:
    void set(PromptDevice d, double t);
    PromptDevice active_ = PromptDevice::kPlayStation, pending_ = PromptDevice::kPlayStation;
    bool known_ = false, has_pending_ = false;
    double pending_since_ = 0, switched_at_ = -1e9;
};

namespace glyph { struct Canvas; }
// Button `b`'s glyph (its base, then its symbol) painted over `c` with its box's top left at (x0, y0), `h` pixels high;
// returns its width (a face button is square, Start / Select 33 x 21, the shoulders 35 x 15). For the PlayStation it
// is our own drawing of the symbols (the skip hint), not the game's picture. glyphs (2026-12-17): the set's icon when it
// has one (glyphset.h), round(h) high at the whole pixel nearest (x0, y0); this and the painters below fall back to the
// drawing for a name the set lacks (logged once).
float paint_prompt_glyph(glyph::Canvas& c, float x0, float y0, float h, PromptDevice d, PadButton b, const PromptKeys& keys = {});

// arrowkeys (2026-12-16): the port's other key pictures, in the same outlined style, for the port's own pages
// and the launcher (the game's prompt bars draw the arrow keys from the atlas: PromptAtlas::dpad_arm, laid out the same).
// The keyboard's arrow keys as a true inverted T `h` pixels high, 1.5 h wide, its top left at (x0, y0): Left, Down and
// Right on one baseline, Up right above Down, the gaps between keys 6 % of a key. `lit`: bit 0 Up, 1 Down, 2 Left,
// 3 Right -- the keys that act drawn bright, the others dim (as the game's d-pad hint). Returns the width.
// keyweights (2026-12-20, option C): the set's cluster (key_arrows) is kArrowClusterScale times the row's
// height, centred on the row (its keys were small beside the other keys: two rows of keys fit in one key's height); the
// set draws it at that height with the other keys' outline (gen_glyphs.py ARROW_SCALE / ARROW_GAP: the same values): it reaches
// (scale - 1) / 2 of h above y0 and below y0 + h -- the caller leaves that room -- and the width returned is its own
constexpr float kArrowClusterScale = 1.6f;
float paint_arrow_keys(glyph::Canvas& c, float x0, float y0, float h, unsigned lit);
// One arrow key alone (0 Up, 1 Down, 2 Left, 3 Right), the T's key size, centred in an h x h box. Returns h.
float paint_arrow_key(glyph::Canvas& c, float x0, float y0, float h, int dir);
// A keyboard key by its scancode as the prompts draw it (the cap and its name or symbol: Tab, PgUp, Esc ...), h high, as
// wide as its name needs. Returns the width.
float paint_key_cap(glyph::Canvas& c, float x0, float y0, float h, std::uint16_t scancode);
// A pad's d-pad (the plus; the arms in `lit`, bits as paint_arrow_keys', bright), h x h. Returns h.
float paint_dpad(glyph::Canvas& c, float x0, float y0, float h, unsigned lit);
// The mouse (0 its left button lit: click, 1 the right: right click, 2 the wheel), h high, 0.62 h wide. Returns the width.
float paint_mouse(glyph::Canvas& c, float x0, float y0, float h, int which);
// glyphs: the set's icon name for button `b` on device `d` ("ps_cross", "xb_lb", "key_esc"; "" when the set has none:
// the generic pad, a key with no icon)
std::string prompt_icon_name(PromptDevice d, PadButton b, const PromptKeys& keys);
std::string key_icon_name(std::uint16_t scancode);
// The picture layers of a button: its base (the ring / key cap / pill, tinted by the game like its ring) and its symbol
enum class GlyphLayer : std::uint8_t { kBase, kSymbol };

// Our glyphs, one cell per (button, layer) plus the d-pad's two arms, rasterised for a window `window_h` pixels high
// (a 21-unit button is 21 / 448 of it). RGBA8, straight alpha; the colours as drawn at the game's full vertex colour.
class PromptAtlas {
public:
    struct Rect { float u0 = 0, v0 = 0, u1 = 0, v1 = 0; };
    // glyphs (2026-12-17): an icon of the set (glyphset.h) in the atlas: its cell, its size in pixels
    struct Icon { Rect r; int w = 0, h = 0; bool ok() const { return w > 0 && h > 0; } };
    void build(PromptDevice d, const PromptKeys& keys, int window_h);
    int width() const { return w_; }
    int height() const { return h_; }
    const std::vector<std::uint8_t>& rgba() const { return rgba_; }
    PromptDevice device() const { return device_; }
    const PromptKeys& keys() const { return keys_; }
    int built_for() const { return window_h_; }
    Rect cell(PadButton b, GlyphLayer l) const { return cells_[std::size_t(b) * 2 + std::size_t(l)]; }
    // The part of a cell its picture covers (alpha over 1/8; the whole cell when empty): a round Start is narrower
    // than its 33 x 21 box (the title's line lays the words out by it)
    Rect ink(PadButton b, GlyphLayer l) const { return ink_[std::size_t(b) * 2 + std::size_t(l)]; }
    Rect dpad_arm(bool left_right) const { return arms_[left_right ? 1 : 0]; }
    // Whether button `b`'s cells hold a round button (a disc in a ring: a face button, a stick, a round Start / Select;
    // the bound position's): prompt_substitute keeps those round on screen
    bool round(PadButton b) const { return round_[std::size_t(b)]; }
    // glyphs: whether button `b` is the set's icon (its symbol cell the whole icon at face_px() high, its base cell
    // empty: cell() / ink() name them as before); false: the drawn glyph (the set has no icon for it)
    bool icon(PadButton b) const { return icons_[std::size_t(b)].ok(); }
    const Icon& icon_cell(PadButton b) const { return icons_[std::size_t(b)]; }
    // The PlayStation's face buttons: their ring apart (white, drawn with the game's tint; the symbol cell then holds
    // only the symbol); not ok(): the icon is whole
    const Icon& ring_cell(PadButton b) const { return rings_[std::size_t(b)]; }
    // The d-pad (a pad's plus, the keyboard's arrow keys) as one icon with the arms in `lit` (bits 0 Up, 1 Down, 2 Left,
    // 3 Right) lit; not ok(): the drawn arms (dpad_arm)
    const Icon& dpad_icon(unsigned lit) const;
    // The car series' L1 / R1 at kSeriesGlyphH (not ok(): the drawn cells)
    const Icon& series_icon(bool right) const { return series_[right ? 1 : 0]; }
    // A transparent cell (an icon button's base)
    Rect empty() const { return empty_; }
    // The icons' height in pixels (a face button's 21 2D x units at the window's scale) and the window's pixels per 2D y
    // unit (window_h / 448)
    int face_px() const { return face_px_; }
    float px_per_unit() const { return ppy_; }

private:
    std::vector<std::uint8_t> rgba_;
    int w_ = 0, h_ = 0, window_h_ = -1;
    PromptDevice device_ = PromptDevice::kPlayStation;
    PromptKeys keys_{};
    std::array<Rect, kPadButtons * 2> cells_{}, ink_{};
    std::array<Rect, 2> arms_{};
    std::array<bool, kPadButtons> round_{};
    std::array<Icon, kPadButtons> icons_{}, rings_{};
    std::array<Icon, 7> dpad_{};   // lit: none, Up, Down, Left, Right, Up + Down, Left + Right
    std::array<Icon, 2> series_{};
    Rect empty_{};
    int face_px_ = 0;
    float ppy_ = 1.0f;
};

// One HUD draw of a button picture redrawn from `atlas`: `tex_name` / `tex_w` x `tex_h` are the draw's raster (its
// name and size in texels: HudTexture name, w, h), `tri` its triangles. True with `out` set (the same triangles, their
// UVs into the atlas, a symbol's quad grown to its button's box) when every quad of the draw is a known button piece;
// false (draw it as it is) otherwise. glyphs (2026-12-17): a button the set has an icon for is drawn as that icon, one
// quad (its base's quad samples the empty cell), at the atlas's face height (a key in a shoulder's or Start's place too:
// the quad grows to it) as wide as the icon, centred where the game's button was, on whole pixels of the window
// (`px_per_unit`: the window's pixels per 2D y unit; 0: the atlas's); the d-pad's arms as one d-pad icon about the
// arms' centre with the drawn arms lit. `unit_aspect` > 0 (promptround): a 2D x unit's width on
// screen over a y unit's height (the 640 x 448 2D in the 4:3 box: 448 / 480); a round button's quad is then narrowed
// or widened about its centre so its disc shows round (Impact Time's R1 picture bound to the Xbox A was stretched to an
// upright oval, 0.88 as wide as high); 0: the quads as the game's pictures lay them out
bool prompt_substitute(std::string_view tex_name, int tex_w, int tex_h, const std::vector<HudVertex>& tri, const PromptAtlas& atlas,
                       std::vector<HudVertex>& out, float unit_aspect = 0.0f, float px_per_unit = 0.0f);
// mac5 (menu mouse): the pad button (libpad2 index, include/b3live/menu_input.h pad::) piece `piece` (quad: 6 vertices) of a
// draw of `tex_name` shows by its texel rectangle: -2 the face buttons' ring (part of a button, named by its symbol), -1
// not a button piece. The game's own draw (its UVs), not a substituted one.
int prompt_piece_button(std::string_view tex_name, int tex_w, int tex_h, const std::vector<HudVertex>& tri, std::size_t piece);
// impactkey: a key cap `iw` units wide in one of the HUD's whole shoulder pictures (the picture's box bx0..bx1, the
// game's 640-unit 2D), which grows left from the box's right edge (the picture's words are on its right): the scale
// (<= 1) that keeps it right of kHudCapLeft and no wider than kHudCapMaxBoxes boxes; 1 when it fits as it is
inline constexpr float kHudCapLeft = 4.0f, kHudCapMaxBoxes = 3.0f;
float hud_cap_scale(float bx0, float bx1, float iw);
// Whether a raster name is one of the game's button pictures (the draws prompt_substitute looks at)
bool prompt_texture(std::string_view tex_name);

// ---- the game's texts that name a button: the button's icon in the words' place ----
// (2026-11-10, the title's "Press START button to continue"; inline1, 2026-12-19: every such text, every language) Some
// of the game's texts name a PS2 button in words: the title's "press Start to continue" line (and the US table's "press
// Start to start the game"), the crash tip "hold R1 for Aftertouch" and the race HUD's "press R1 to boost" (GLOBALUS.BIN
// ids 0, 3075, 2, 164; the European tables' ids 0, 2, 164 in their six languages). They are GlobalFont text, not button
// objects, so prompt_substitute never sees them. The renderer reads a font draw's quads back as characters (their texel
// rectangles against the font's glyph records, which the capture publishes: hud.h HostFonts), finds such a whole line,
// and draws the device's button for that action (the bound key on a keyboard) in place of the words naming it -- "START
// button", "la touche R1", "R1-TASTE" -- so the line reads "press [icon] to continue" in every language; the other words
// of its row move by the icon's width less the words', half each side, so the row keeps the game's centre. Drawn only:
// the game's strings and its memory are untouched. The lines are known by a hash of their letters (no disc text here).

// The character each quad (6 vertices) of a draw of font `f` shows, 0 for a quad that is none of its glyphs. `t` is
// the draw's raster (its decoded size w x h and TEX0's 2^TW x 2^TH: a glyph record's uv is in the latter's units, a
// vertex's in the former's). Empty when the draw is not quads.
std::u16string font_quad_chars(const HostFont& f, const HudTexture& t, const std::vector<HudVertex>& tri);

// A game text that names a button: its letters (the line without its spaces: what its quads spell) by their hash
// (inline_line_hash) and count, and the words naming the button as a run of those letters
struct InlineButtonLine {
    std::uint64_t hash = 0;
    std::uint16_t letters = 0, span_first = 0, span_letters = 0;
    PadButton button = PadButton::kStart;
};
// The game's lines (prompts.cpp: 22, from the US and the two European discs' GLOBAL tables)
const std::vector<InlineButtonLine>& inline_button_lines();
// The hash the table holds: h = h * 1000003 + (code + 1) over the letters, mod 2^64
std::uint64_t inline_line_hash(std::u16string_view letters);

// One occurrence of a line in a draw: its quads (spaces draw none), the button's words' quads within them, and the
// quads of their row (a line the game wrapped keeps its other rows as they are)
struct TextLineMatch {
    std::size_t line_first = 0, line_quads = 0, word_first = 0, word_quads = 0, row_first = 0, row_quads = 0;
    PadButton button = PadButton::kStart;
};
// Every place `chars` (font_quad_chars) holds a whole line of `lines` -- its letters in order, left to right along a
// row or on to the start of the next row below, the button's words on one row, and no glyph of the same row joined
// on either end
std::vector<TextLineMatch> find_inline_button_lines(const std::vector<HudVertex>& tri, std::u16string_view chars,
                                                    const std::vector<InlineButtonLine>& lines);

// The glyph's height over the words' letters' (their cap height and a little: the button a bit taller than the letters)
constexpr float kTitleGlyphScale = 1.45f;
// The lines of `lines` in a font draw (`tri`, `chars`) with each button's words drawn as the atlas's device's button:
// `text` the draw's quads without those words' (the rest of their row moved apart / together), `glyph` the buttons'
// quads (an icon, or the drawn base then symbol; UVs into `atlas`, the words' colour). False (draw it as it is): no
// such line.
bool inline_button_swap(const std::vector<HudVertex>& tri, std::u16string_view chars, const PromptAtlas& atlas, std::vector<HudVertex>& text,
                        std::vector<HudVertex>& glyph, const std::vector<InlineButtonLine>& lines = inline_button_lines());

// ---- carsel1 (2026-11-13): the car series' shoulder glyphs ----
// With PC SETTINGS > CAR SERIES ON L1 / R1 on, L1 / R1 change the car series on the car select and YOUR GARAGE pages
// (src/native/input_keys.h ShoulderSeries, tools/native/car_select.h). The series' name has an arrow each side, two
// images of the "CarArrow" texture on one row (the carousel's Prepare 0x42D2B0: centred at y 89, the name between them);
// the device's L1 glyph is drawn left of the left arrow and R1 right of the right one (key caps: the keys bound to L1 /
// R1), kSeriesGlyphGap apart, kSeriesGlyphH high (the shoulder cell's 35 x 15), centred on the arrows' row, in white at
// the arrows' alpha (they fade in and out with the page). Drawn only.
constexpr std::string_view kSeriesArrowTexture = "CarArrow";
constexpr float kSeriesGlyphH = 15.0f, kSeriesGlyphGap = 4.0f;
// `arrows`: the triangles of each draw of the CarArrow texture in a frame (quads of 6 vertices, in draw order). The
// series' pair is the topmost two quads on one row (centres within 2 units, heights within 2) with a gap between them
// wider than both; `out` gets, per input draw, the glyph quads (base, then symbol; UVs into `atlas`) to draw right after
// it: L1's after the left arrow's draw, R1's after the right one's. False (nothing to add): no such pair, or no atlas.
bool series_glyphs(const std::vector<const std::vector<HudVertex>*>& arrows, const PromptAtlas& atlas,
                   std::vector<std::vector<HudVertex>>& out);

}  // namespace b3replay

#endif
