// Button prompts for the device in use (mac5): src/b3replay/prompts.h.
#include "prompts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "glyphdraw.h"
#include "glyphset.h"

namespace b3replay {

using b3native::input::Ds2;
using b3native::input::KeyBinding;
using b3native::input::KeyCtx;
namespace sc = b3native::input::sc;
using glyph::Canvas;
using glyph::Line;
using glyph::Pt;

const char* prompt_device_name(PromptDevice d) {
    switch (d) {
    case PromptDevice::kKeyboard: return "keyboard";
    case PromptDevice::kPlayStation: return "PlayStation";
    case PromptDevice::kXbox: return "Xbox";
    case PromptDevice::kNintendo: return "Nintendo";
    case PromptDevice::kGeneric: return "generic";
    case PromptDevice::kPlayStationModern: return "PS5";
    }
    return "?";
}

bool prompt_device_parse(std::string_view s, PromptDevice& d) {
    auto same = [&](std::string_view n) {
        if (n.size() != s.size()) return false;
        for (std::size_t i = 0; i < n.size(); ++i)
            if (std::tolower(static_cast<unsigned char>(n[i])) != std::tolower(static_cast<unsigned char>(s[i]))) return false;
        return true;
    };
    for (PromptDevice c : {PromptDevice::kKeyboard, PromptDevice::kPlayStation, PromptDevice::kXbox, PromptDevice::kNintendo,
                           PromptDevice::kGeneric, PromptDevice::kPlayStationModern})
        if (same(prompt_device_name(c))) { d = c; return true; }
    if (same("ps4") || same("playstation5") || same("playstation4")) { d = PromptDevice::kPlayStationModern; return true; }
    if (same("ps2") || same("ps3")) { d = PromptDevice::kPlayStation; return true; }
    return false;
}

PromptDevice prompt_device_for_pad(int type, int label) {
    if (type == kSdlTypePS4 || type == kSdlTypePS5) return PromptDevice::kPlayStationModern;
    if (type == kSdlTypePS3) return PromptDevice::kPlayStation;
    switch (label) {
    case kSdlLabelCross: return PromptDevice::kPlayStation;   // a PlayStation-style pad of no known model: the game's own
    case kSdlLabelB: return PromptDevice::kNintendo;
    case kSdlLabelA: return PromptDevice::kXbox;
    default: return PromptDevice::kGeneric;
    }
}

PromptDevice prompt_resolve(int mode, PromptDevice tracked) {
    switch (PromptMode(std::clamp(mode, 0, kPromptModes - 1))) {
    case PromptMode::kPlayStation: return PromptDevice::kPlayStation;
    case PromptMode::kXbox: return PromptDevice::kXbox;
    case PromptMode::kNintendo: return PromptDevice::kNintendo;
    case PromptMode::kGeneric: return PromptDevice::kGeneric;
    case PromptMode::kKeyboard: return PromptDevice::kKeyboard;
    case PromptMode::kPlayStationModern: return PromptDevice::kPlayStationModern;
    case PromptMode::kAuto: break;
    }
    return tracked;
}

const char* pad_button_name(PadButton b) {
    static const char* const n[] = {"cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select"};
    return std::size_t(b) < sizeof n / sizeof n[0] ? n[std::size_t(b)] : "?";
}

namespace {

Ds2 ds2_of(PadButton b) {
    switch (b) {
    case PadButton::kCross: return Ds2::Cross;
    case PadButton::kCircle: return Ds2::Circle;
    case PadButton::kSquare: return Ds2::Square;
    case PadButton::kTriangle: return Ds2::Triangle;
    case PadButton::kL1: return Ds2::L1;
    case PadButton::kR1: return Ds2::R1;
    case PadButton::kL2: return Ds2::L2;
    case PadButton::kR2: return Ds2::R2;
    case PadButton::kL3: return Ds2::L3;
    case PadButton::kR3: return Ds2::R3;
    case PadButton::kStart: return Ds2::Start;
    case PadButton::kSelect: return Ds2::Select;
    default: return Ds2::Count;
    }
}

// The keys a player reaches for first [G: the project's choice, docs/mac.md §5's layout]: the named keys, then WASD, then
// the rest; a key not listed comes after these, in the map's order.
constexpr std::uint16_t kKeyRank[] = {sc::Return, sc::KpEnter, sc::Escape, sc::Backspace, sc::Tab, sc::W, sc::S, sc::A, sc::D,
                                      sc::Space, sc::Q, sc::E, sc::R, sc::C, sc::X, sc::Z, sc::H, sc::N1, sc::N3,
                                      sc::Up, sc::Down, sc::Left, sc::Right, sc::LShift, sc::RShift};
int rank_of(std::uint16_t k) {
    for (std::size_t i = 0; i < sizeof kKeyRank / sizeof kKeyRank[0]; ++i)
        if (kKeyRank[i] == k) return int(i);
    return 1000;
}

}  // namespace

PromptKeys prompt_keys(const std::vector<KeyBinding>& map, bool driving) {
    PromptKeys k;
    const KeyCtx now = driving ? KeyCtx::Drive : KeyCtx::Menu;
    for (int b = 0; b < kPadButtons; ++b) {
        const Ds2 c = ds2_of(PadButton(b));
        int best = -1, best_score = 1 << 30;
        for (std::size_t i = 0; i < map.size(); ++i) {
            const KeyBinding& kb = map[i];
            if (kb.control != c) continue;
            // a binding of this context first (driving: W accelerates, not Enter), then any context; a binding of the
            // other context only when nothing else drives the button (Square has no menu key in the default map)
            const int ctx = kb.ctx == now ? (driving ? 0 : 1) : kb.ctx == KeyCtx::Any ? 1 : 2;
            const int score = ctx * 100000 + rank_of(kb.scancode) * 100 + int(std::min<std::size_t>(i, 99));
            if (score < best_score) { best_score = score; best = int(i); }
        }
        k.scancode[std::size_t(b)] = best >= 0 ? map[std::size_t(best)].scancode : 0;
    }
    return k;
}

void screen_prompt_keys(PromptKeys& k, int mode) {
    if (mode == 1 || mode == 2) k.scancode[std::size_t(PadButton::kStart)] = sc::Space;
    if (mode == 1 || mode == 2 || mode == 5) k.scancode[std::size_t(PadButton::kR1)] = 23;   // T
    if (mode == 7 && k.scancode[std::size_t(PadButton::kStart)]) k.scancode[std::size_t(PadButton::kStart)] = sc::Return;
}

PromptKeys prompt_pad_glyphs(const std::array<Ds2, 16>& glyphs) {
    PromptKeys k;
    for (int b = 0; b < kPadButtons; ++b) {
        const Ds2 at = glyphs[std::size_t(ds2_of(PadButton(b)))];
        for (int g = 0; g < kPadButtons; ++g)
            if (ds2_of(PadButton(g)) == at && g != b) k.pad[std::size_t(b)] = std::uint8_t(g + 1);
    }
    return k;
}

// glyphs (2026-12-17): the set's PlayStation icons replace the game's own pictures too (its START / SELECT the set's
// pills); without them, the game's pictures but for moved buttons (remap1)
bool prompts_substituted(PromptDevice d, const PromptKeys& keys) {
    return d != PromptDevice::kPlayStation || keys.pad_remapped() || glyphset::has("ps_cross");
}

std::string key_cap_name(std::uint16_t s) {
    if (s >= 4 && s <= 29) return std::string(1, char('A' + (s - 4)));
    if (s >= 30 && s <= 38) return std::string(1, char('1' + (s - 30)));
    if (s == 39) return "0";
    if (s >= 58 && s <= 69) return "F" + std::to_string(s - 57);
    if (s >= 89 && s <= 97) return "NUM" + std::to_string(s - 88);
    switch (s) {
    case 0: return "";
    case 40: case 88: return "ENTER";
    case 41: return "ESC";
    case 42: return "BKSP";
    case 43: return "TAB";
    case 44: return "SPACE";
    case 45: return "-";
    case 46: return "=";
    case 54: return ",";
    case 55: return ".";
    case 56: return "/";
    case 57: return "CAPS";
    case 73: return "INS";
    case 74: return "HOME";
    case 75: return "PGUP";
    case 76: return "DEL";
    case 77: return "END";
    case 78: return "PGDN";
    case 79: return "RIGHT";
    case 80: return "LEFT";
    case 81: return "DOWN";
    case 82: return "UP";
    case 98: return "NUM0";
    case 224: case 228: return "CTRL";
    case 225: case 229: return "SHIFT";
    case 226: case 230: return "ALT";
    default: return "?";
    }
}

std::string prompt_label(PromptDevice d, PadButton b, const PromptKeys& keys) {
    static const char* const ps[] = {"CROSS", "CIRCLE", "SQUARE", "TRIANGLE", "L1", "R1", "L2", "R2", "L3", "R3", "START", "SELECT"};
    // Xbox: SDL's positions (the pad's South = Cross) carry the Xbox labels A / B / X / Y
    static const char* const xb[] = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS", "MENU", "VIEW"};
    // Nintendo: the same positions carry B / A / Y / X (South is B)
    static const char* const nt[] = {"B", "A", "Y", "X", "L", "R", "ZL", "ZR", "LS", "RS", "+", "-"};
    static const char* const gn[] = {"SOUTH", "EAST", "WEST", "NORTH", "L1", "R1", "L2", "R2", "L3", "R3", "START", "SELECT"};
    // PS4 / PS5: Start became OPTIONS, Select CREATE (PS5; SHARE on the PS4: never drawn by the game, prompts.h)
    static const char* const pm[] = {"CROSS", "CIRCLE", "SQUARE", "TRIANGLE", "L1", "R1", "L2", "R2", "L3", "R3", "OPTIONS", "CREATE"};
    if (std::size_t(b) >= std::size_t(kPadButtons)) return "?";
    // remap1: a pad's label is the one on the position bound to the button
    const std::size_t i = d == PromptDevice::kKeyboard ? std::size_t(b) : std::size_t(keys.shown(b));
    switch (d) {
    case PromptDevice::kPlayStation: return ps[i];
    case PromptDevice::kXbox: return xb[i];
    case PromptDevice::kNintendo: return nt[i];
    case PromptDevice::kGeneric: return gn[i];
    case PromptDevice::kPlayStationModern: return pm[i];
    case PromptDevice::kKeyboard: return keys.scancode[i] ? key_cap_name(keys.scancode[i]) : "?";
    }
    return "?";
}

// ---- automatic switching ----

// ---- glyphs (2026-12-17): the set's icon names (glyphset.h) ----

std::string key_icon_name(std::uint16_t s) {
    if (s >= 4 && s <= 29) return std::string("key_") + char('a' + (s - 4));
    if (s >= 30 && s <= 38) return std::string("key_") + char('1' + (s - 30));
    if (s == 39) return "key_0";
    if (s >= 58 && s <= 69) return "key_f" + std::to_string(s - 57);
    switch (s) {
    case 40: case 88: return "key_enter";
    case 41: return "key_esc";
    case 42: return "key_backspace";
    case 43: return "key_tab";
    case 44: return "key_space";
    case 57: return "key_caps";
    case 73: return "key_ins";
    case 74: return "key_home";
    case 75: return "key_pgup";
    case 76: return "key_del";
    case 77: return "key_end";
    case 78: return "key_pgdn";
    case 79: return "key_right";
    case 80: return "key_left";
    case 81: return "key_down";
    case 82: return "key_up";
    case 224: case 228: return "key_ctrl";
    case 225: case 229: return "key_shift";
    case 226: case 230: return "key_alt";
    default: return "";
    }
}

std::string prompt_icon_name(PromptDevice d, PadButton b, const PromptKeys& keys) {
    // the positions' icons (prompt_label's order: South, East, West, North, L1, R1, L2, R2, L3, R3, Start, Select)
    static const char* const ps[] = {"ps_cross", "ps_circle", "ps_square", "ps_triangle", "ps_l1", "ps_r1", "ps_l2", "ps_r2", "ps_l3", "ps_r3", "ps_start", "ps_select"};
    static const char* const pm[] = {"ps_cross", "ps_circle", "ps_square", "ps_triangle", "ps_l1", "ps_r1", "ps_l2", "ps_r2", "ps_l3", "ps_r3", "ps_options", "ps_create"};
    static const char* const xb[] = {"xb_a", "xb_b", "xb_x", "xb_y", "xb_lb", "xb_rb", "xb_lt", "xb_rt", "xb_ls", "xb_rs", "xb_menu", "xb_view"};
    static const char* const nt[] = {"sw_b", "sw_a", "sw_y", "sw_x", "sw_l", "sw_r", "sw_zl", "sw_zr", "sw_stick_l", "sw_stick_r", "sw_plus", "sw_minus"};
    if (std::size_t(b) >= std::size_t(kPadButtons)) return "";
    if (d == PromptDevice::kKeyboard) return key_icon_name(keys.scancode[std::size_t(b)]);
    const std::size_t i = std::size_t(keys.shown(b));   // remap1: the bound position's
    switch (d) {
    case PromptDevice::kPlayStation: return ps[i];
    case PromptDevice::kPlayStationModern: return pm[i];
    case PromptDevice::kXbox: return xb[i];
    case PromptDevice::kNintendo: return nt[i];
    default: return "";   // the generic pad: none in the set
    }
}

namespace {

// The icon `name` if the set has it, else logs the lack once (`what`: whose it would have been) and returns nullptr
const glyphset::Image* icon_or_note(const std::string& name, std::string_view what, int h) {
    if (!name.empty() && glyphset::has(name)) {
        const glyphset::Image& im = glyphset::get(name, h);
        if (!im.empty()) return &im;
    }
    glyphset::note_missing(name, what);
    return nullptr;
}

const char* const kArmIcon[2][4] = {{"dpad_up", "dpad_down", "dpad_left", "dpad_right"},
                                    {"key_arrows_up", "key_arrows_down", "key_arrows_left", "key_arrows_right"}};

// The d-pad (keys: the arrow keys' inverted T) `h` px high with the arms in `lit` lit (none or all four: the plain one);
// empty when the set lacks it
glyphset::Image dpad_image(bool keys, unsigned lit, int h) {
    const char* plain = keys ? "key_arrows" : "dpad";
    if (!glyphset::has(plain)) return {};
    const glyphset::Image& base = glyphset::get(plain, h);
    lit &= 15u;
    if (lit == 0 || lit == 15u) return base;
    std::vector<const glyphset::Image*> arms;
    for (int k = 0; k < 4; ++k)
        if (lit & (1u << k) && glyphset::has(kArmIcon[keys][k])) arms.push_back(&glyphset::get(kArmIcon[keys][k], h));
    return glyphset::compose(base, arms);
}

int whole_px(float h) { return std::max(1, int(std::lround(h))); }

// The icon over `c` at the whole pixel nearest (x0, y0); returns its width
float put_icon(Canvas& c, const glyphset::Image& im, float x0, float y0) {
    glyphset::blit(im, c.px, c.w, c.h, int(std::lround(x0)), int(std::lround(y0)));
    return float(im.w);
}

}  // namespace

void PromptDeviceTracker::set(PromptDevice d, double t) {
    if (!known_ || active_ != d) switched_at_ = t;
    active_ = d;
    known_ = true;
    has_pending_ = false;
}

void PromptDeviceTracker::press(PromptDevice d, double t) { set(d, t); }

void PromptDeviceTracker::axis(PromptDevice d, bool past_half, double t) {
    if (known_ && d == active_) {
        if (has_pending_ && pending_ == d) has_pending_ = false;
        return;
    }
    if (!past_half) {
        if (has_pending_ && pending_ == d) has_pending_ = false;
        return;
    }
    if (!has_pending_ || pending_ != d) {
        has_pending_ = true;
        pending_ = d;
        pending_since_ = t;
        return;
    }
    if (t - pending_since_ >= kAxisHold && t - switched_at_ >= kAxisSettle) set(d, t);
}

void PromptDeviceTracker::pads_gone(bool keyboard_used, double t) {
    has_pending_ = false;
    if (!known_ || active_ == PromptDevice::kKeyboard) return;
    if (keyboard_used) set(PromptDevice::kKeyboard, t);
    else known_ = false;   // back to the game's own prompts
}

// ---- the glyphs ----

namespace {

constexpr float kWhite[4] = {0.95f, 0.95f, 0.95f, 1.0f};
constexpr float kDim[4] = {0.72f, 0.74f, 0.78f, 1.0f};
constexpr float kShade[4] = {0.0f, 0.0f, 0.0f, 0.45f};

// A cell: its pixel box and the game's unit there (the cell is `units_w` x `units_h` of the game's 2D units)
struct Box {
    float x0, y0, w, h, u;
    float cx() const { return x0 + 0.5f * w; }
    float cy() const { return y0 + 0.5f * h; }
};

// `s` centred at (cx, cy), at most `max_w` wide and `cap` high
void centred_text(Canvas& c, std::string_view s, float cx, float cy, float max_w, float cap, float t_ratio, const float (&rgba)[4]) {
    float t = std::max(1.0f, cap * t_ratio);
    float w = glyph::text_width(s, cap, t);
    if (w > max_w && w > 0) {
        cap *= max_w / w;
        t = std::max(1.0f, cap * t_ratio);
        w = glyph::text_width(s, cap, t);
    }
    std::vector<Line> l;
    // promptround: one letter centred on its strokes' weight (the Xbox B's stem made it look off to the left in its
    // ring with its box centred); a longer label (LS, RB, a key's name) on its box
    const float x0 = s.size() == 1 ? cx - glyph::text_mass_x(s, cap, t) : cx - 0.5f * w;
    glyph::text(s, x0, cy - 0.5f * cap, cap, t, l);
    c.strokes(l, t, rgba);
}

// An arrow head pointing along (dx, dy) with its tip at (x, y), `len` long
void arrow_head(Canvas& c, float x, float y, float dx, float dy, float len, const float (&rgba)[4]) {
    const float nx = -dy, ny = dx;
    c.polygon({{x, y}, {x - dx * len + nx * len * 0.62f, y - dy * len + ny * len * 0.62f}, {x - dx * len - nx * len * 0.62f, y - dy * len - ny * len * 0.62f}}, rgba);
}

// A key's name on its cap: arrows, Enter, Backspace, Space and Shift as symbols, the rest as text
void key_label(Canvas& c, const Box& b, std::uint16_t s, float max_cap) {
    const float u = b.u, cx = b.cx(), cy = b.cy(), t = std::max(1.0f, 1.7f * u);
    std::vector<Line> l;
    switch (s) {
    case sc::Up: case sc::Down: case sc::Left: case sc::Right: {
        const float dx = s == sc::Left ? -1.0f : s == sc::Right ? 1.0f : 0.0f, dy = s == sc::Up ? -1.0f : s == sc::Down ? 1.0f : 0.0f;
        const float len = std::min(4.6f * u, 0.3f * std::min(b.w, b.h));
        c.polygon({{cx + dx * len, cy + dy * len}, {cx - dx * len * 0.55f - dy * len, cy - dy * len * 0.55f + dx * len},
                   {cx - dx * len * 0.55f + dy * len, cy - dy * len * 0.55f - dx * len}}, kWhite);
        return;
    }
    case sc::Return: case sc::KpEnter: {   // the return arrow: down from the top right, then left
        const float r = std::min(4.6f * u, 0.3f * b.h);
        l.push_back({{cx + r, cy - r}, {cx + r, cy + 0.3f * r}, {cx - 0.45f * r, cy + 0.3f * r}});
        c.strokes(l, t, kWhite);
        arrow_head(c, cx - r * 1.05f, cy + 0.3f * r, -1, 0, 0.75f * r, kWhite);
        return;
    }
    case sc::Backspace: {   // a long arrow to the left
        const float r = std::min(4.8f * u, 0.32f * b.w);
        l.push_back({{cx + r, cy}, {cx - 0.4f * r, cy}});
        c.strokes(l, t, kWhite);
        arrow_head(c, cx - r, cy, -1, 0, 0.7f * r, kWhite);
        return;
    }
    case sc::Space: {   // the space bar's open box
        const float r = std::min(5.0f * u, 0.34f * b.w);
        l.push_back({{cx - r, cy - 0.3f * r}, {cx - r, cy + 0.35f * r}, {cx + r, cy + 0.35f * r}, {cx + r, cy - 0.3f * r}});
        c.strokes(l, t, kWhite);
        return;
    }
    case sc::LShift: case sc::RShift: {   // the hollow up arrow
        const float r = std::min(4.6f * u, 0.3f * b.h);
        l.push_back({{cx, cy - r}, {cx + r, cy}, {cx + 0.45f * r, cy}, {cx + 0.45f * r, cy + r}, {cx - 0.45f * r, cy + r},
                     {cx - 0.45f * r, cy}, {cx - r, cy}, {cx, cy - r}});
        c.strokes(l, std::max(1.0f, 1.4f * u), kWhite);
        return;
    }
    default: break;
    }
    const std::string name = s ? key_cap_name(s) : "?";
    centred_text(c, name, cx, cy, b.w - 7.0f * u, max_cap, 0.19f, kWhite);
}

// The base of a round button (a face button, a stick): a dark disc in a white ring, as the game's ring
void round_base(Canvas& c, float cx, float cy, float u, float r_max = 1e30f) {
    // 1.2.1: at most r_max (a stick's ring drawn in a shoulder picture's lower cell: R2's Crashbreaker on R3)
    const float r = std::min(9.4f * u, r_max);
    c.disc(cx, cy, r, kShade);
    c.ring(cx, cy, r, std::max(1.0f, 1.7f * u * r / (9.4f * u)), kWhite);
}

// A key cap filling the box (a little in from its edges)
void key_base(Canvas& c, const Box& b) {
    const float u = b.u, hx = 0.5f * b.w - 1.3f * u, hy = 0.5f * b.h - 1.3f * u, r = std::min(3.6f * u, hy);
    c.box(b.cx(), b.cy(), hx, hy, r, kShade);
    c.box_outline(b.cx(), b.cy(), hx, hy, r, std::max(1.0f, 1.6f * u), kWhite);
    // the cap's lower lip
    std::vector<Line> l{{{b.cx() - hx + r, b.cy() + hy - 2.6f * u}, {b.cx() + hx - r, b.cy() + hy - 2.6f * u}}};
    const float lip[4] = {0.95f, 0.95f, 0.95f, 0.35f};
    c.strokes(l, std::max(1.0f, 0.9f * u), lip);
}

// A pill (shoulder buttons, the generic Start / Select): `r` its corner radius in units
void pill_base(Canvas& c, const Box& b, float r_units) {
    const float u = b.u, hx = 0.5f * b.w - 1.3f * u, hy = 0.5f * b.h - 1.3f * u, r = std::min(r_units * u, hy);
    c.box(b.cx(), b.cy(), hx, hy, r, kShade);
    c.box_outline(b.cx(), b.cy(), hx, hy, r, std::max(1.0f, 1.6f * u), kWhite);
}

bool face(PadButton b) { return b == PadButton::kCross || b == PadButton::kCircle || b == PadButton::kSquare || b == PadButton::kTriangle; }
bool shoulder(PadButton b) { return b == PadButton::kL1 || b == PadButton::kR1 || b == PadButton::kL2 || b == PadButton::kR2; }
bool wide(PadButton b) { return b == PadButton::kStart || b == PadButton::kSelect; }

// paint_base draws round_base for these, the disc's radius in box `b`
bool round_button(PromptDevice d, PadButton pb) {
    return d != PromptDevice::kKeyboard && !shoulder(pb) && !(wide(pb) && (d == PromptDevice::kGeneric || d == PromptDevice::kPlayStationModern));
}

float round_radius(const Box& b) { return std::min(9.4f * b.u, 0.5f * std::min(b.w, b.h) - 0.6f * b.u); }

void paint_base(Canvas& c, const Box& b, PromptDevice d, PadButton pb) {
    if (d == PromptDevice::kKeyboard) { key_base(c, b); return; }
    if (shoulder(pb)) { pill_base(c, b, pb == PadButton::kL2 || pb == PadButton::kR2 ? 2.6f : 6.5f); return; }
    if (wide(pb) && d == PromptDevice::kGeneric) { pill_base(c, b, 9.0f); return; }
    if (wide(pb) && d == PromptDevice::kPlayStationModern) {   // OPTIONS / CREATE: the pill button filling the box
        // (2026-11-09: no name under it -- the word made the glyph too small)
        const float u = b.u, hx = 0.46f * b.w, hy = std::min(0.40f * b.h, 0.62f * hx);
        c.box(b.cx(), b.cy(), hx, hy, hy, kShade);
        c.box_outline(b.cx(), b.cy(), hx, hy, hy, std::max(1.0f, 1.5f * u), kWhite);
        return;
    }
    round_base(c, b.cx(), b.cy(), b.u, round_radius(b));
}

void paint_symbol(Canvas& c, const Box& b, PromptDevice d, PadButton pb, const PromptKeys& keys) {
    // promptround: a round button's symbol shrinks with its disc (paint_base: the disc at most fills the box's short
    // side; a face button bound to a shoulder picture's 35 x 15 box -- Impact Time's R1 as the Xbox A -- had its full
    // size letter over the smaller ring's edge)
    const float u = round_button(d, pb) ? b.u * std::min(1.0f, round_radius(b) / (9.4f * b.u)) : b.u, cx = b.cx(), cy = b.cy();
    if (d == PromptDevice::kKeyboard) {
        key_label(c, b, keys.scancode[std::size_t(pb)], (wide(pb) || shoulder(pb) ? 7.5f : 8.0f) * u);
        return;
    }
    const std::string label = prompt_label(d, pb);
    if (wide(pb) && d == PromptDevice::kPlayStationModern) {   // the pill's three bars (OPTIONS; CREATE: a spark), no name
        const float hx = 0.46f * b.w, hy = std::min(0.40f * b.h, 0.62f * hx);
        const float bx = 0.42f * hx, gap = 0.36f * hy, t = std::max(1.0f, 0.17f * hy);
        std::vector<Line> l;
        if (pb == PadButton::kStart)
            for (int i = -1; i <= 1; ++i) l.push_back({{cx - bx, cy + float(i) * gap}, {cx + bx, cy + float(i) * gap}});
        else
            for (int i = 0; i < 3; ++i) {
                const float a = float(i) * 3.14159265f / 3.0f, dx = std::cos(a) * 0.55f * hy, dy = std::sin(a) * 0.55f * hy;
                l.push_back({{cx - dx, cy - dy}, {cx + dx, cy + dy}});
            }
        c.strokes(l, t, kWhite);
        (void)label;
        return;
    }
    if (face(pb) && (d == PromptDevice::kPlayStation || d == PromptDevice::kPlayStationModern)) {   // our own drawing of the four symbols (the skip hint's; the
        const float t = std::max(1.2f, 1.9f * u);          // game's prompts keep the game's own pictures)
        static const float col[4][4] = {{0.55f, 0.71f, 0.95f, 1}, {0.95f, 0.45f, 0.52f, 1}, {0.93f, 0.55f, 0.85f, 1}, {0.35f, 0.80f, 0.72f, 1}};
        const float(&k)[4] = col[int(pb)];
        std::vector<Line> l;
        const float r = 4.2f * u;
        if (pb == PadButton::kCross) { l.push_back({{cx - r, cy - r}, {cx + r, cy + r}}); l.push_back({{cx - r, cy + r}, {cx + r, cy - r}}); }
        else if (pb == PadButton::kSquare) l.push_back({{cx - r, cy - r}, {cx + r, cy - r}, {cx + r, cy + r}, {cx - r, cy + r}, {cx - r, cy - r}});
        else if (pb == PadButton::kTriangle) l.push_back({{cx, cy - 1.15f * r}, {cx + 1.1f * r, cy + 0.75f * r}, {cx - 1.1f * r, cy + 0.75f * r}, {cx, cy - 1.15f * r}});
        if (pb == PadButton::kCircle) c.ring(cx, cy, 1.05f * r, t, k);
        else c.strokes(l, t, k);
        return;
    }
    if (face(pb)) {
        if (d == PromptDevice::kGeneric) {   // the four positions, the one meant filled
            static const float off[4][2] = {{0, 1}, {1, 0}, {-1, 0}, {0, -1}};   // South, East, West, North
            const int k = int(pb);
            for (int i = 0; i < 4; ++i) {
                const float x = cx + off[i][0] * 4.3f * u, y = cy + off[i][1] * 4.3f * u;
                if (i == k) c.disc(x, y, 2.3f * u, kWhite);
                else c.ring(x, y, 1.8f * u, std::max(1.0f, 0.9f * u), kDim);
            }
            return;
        }
        // Xbox: A green, B red, X blue, Y yellow; Nintendo: white letters
        static const float xb[4][4] = {{0.45f, 0.80f, 0.28f, 1}, {0.93f, 0.30f, 0.25f, 1}, {0.30f, 0.58f, 0.97f, 1}, {0.98f, 0.80f, 0.20f, 1}};
        const float(&col)[4] = d == PromptDevice::kXbox ? xb[int(pb)] : kWhite;
        centred_text(c, label, cx, cy, 13.0f * u, 9.6f * u, 0.22f, col);
        return;
    }
    std::vector<Line> l;
    const float t = std::max(1.0f, 1.6f * u);
    if (wide(pb) && d == PromptDevice::kXbox) {
        if (pb == PadButton::kStart) {   // Menu: three bars
            for (int i = -1; i <= 1; ++i) l.push_back({{cx - 3.6f * u, cy + float(i) * 2.9f * u}, {cx + 3.6f * u, cy + float(i) * 2.9f * u}});
            c.strokes(l, t, kWhite);
        } else {                         // View: two overlapping windows
            c.box_outline(cx - 1.3f * u, cy - 1.1f * u, 2.8f * u, 2.2f * u, 0.8f * u, std::max(1.0f, 1.2f * u), kWhite);
            c.box(cx + 1.3f * u, cy + 1.1f * u, 2.8f * u, 2.2f * u, 0.8f * u, kWhite);
        }
        return;
    }
    if (wide(pb) && d == PromptDevice::kNintendo) {   // + / -
        l.push_back({{cx - 4.0f * u, cy}, {cx + 4.0f * u, cy}});
        if (pb == PadButton::kStart) l.push_back({{cx, cy - 4.0f * u}, {cx, cy + 4.0f * u}});
        c.strokes(l, std::max(1.0f, 2.1f * u), kWhite);
        return;
    }
    // text: shoulders, the sticks, the generic Start / Select
    const float max_w = (wide(pb) || shoulder(pb) ? b.w - 8.0f * u : 13.0f * u);
    centred_text(c, label, cx, cy, max_w, (shoulder(pb) ? 7.0f : wide(pb) ? 6.5f : 8.0f) * u, 0.2f, kWhite);
}

// A d-pad arm in the game's cell orientation: its inner end (the pad's centre) at v 0 (up / down arm) or u 0 (left /
// right arm), its outer end at 1. Pads: one arm of a plus-shaped pad's outline (the four make the plus); keyboard: an
// arrow key's cap on the outer part, its arrow pointing out.
void paint_arm(Canvas& c, const Box& b, PromptDevice d, bool lr) {
    const float u = b.u;
    // in arm space: a = along the arm from the centre (0) outward, s = across it (0 at the arm's middle)
    const float len = lr ? b.w : b.h, across_c = lr ? b.cy() : b.cx();
    auto P = [&](float a, float s) { return lr ? Pt{b.x0 + a, across_c + s} : Pt{across_c + s, b.y0 + a}; };
    if (d == PromptDevice::kKeyboard) {   // arrowkeys: one arrow key filling the (square) cell, its arrow pointing out;
        // prompt_substitute lays the four edge to edge as the keyboard's inverted T, so each key's margin in its cell is
        // half the gap between keys: 12 % of a key, the same between Left / Down / Right and between Up and Down
        const float gap = 0.12f / 1.12f * b.w, k = b.w - gap, t = std::max(1.0f, 0.08f * k);   // (the key: the cell less the gap)
        const float hx = 0.5f * k - 0.5f * t, hy = 0.5f * (b.h - gap) - 0.5f * t, rr = 0.2f * k;
        c.box(b.cx(), b.cy(), hx, hy, rr, kShade);
        c.box_outline(b.cx(), b.cy(), hx, hy, rr, t, kWhite);
        const float mid = 0.5f * len, r = 0.2f * k;   // (the arrow as paint_arrow_keys draws it)
        c.polygon({P(mid + r, 0), P(mid - 0.6f * r, -r), P(mid - 0.6f * r, r)}, kWhite);
        return;
    }
    const float half = 4.2f * u, end = len - 0.9f * u, r = 1.6f * u;
    // the dark fill of the arm's outer part (the centre square is left to the plus's look: it stays clear)
    std::vector<Pt> fillp{P(half, -half), P(end - r, -half), P(end, -half + r), P(end, half - r), P(end - r, half), P(half, half)};
    c.polygon(fillp, kShade);
    std::vector<Line> l{{P(half, -half), P(end - r, -half), P(end, -half + r), P(end, half - r), P(end - r, half), P(half, half)}};
    c.strokes(l, std::max(1.0f, 1.6f * u), kWhite);
    // a small direction mark
    const float m = 0.5f * (half + end), k = 1.7f * u;
    c.polygon({P(m + k, 0), P(m - 0.7f * k, -k), P(m - 0.7f * k, k)}, kDim);
}

// The cells' sizes in the game's units [C the button sizes: D_004C94A0 (21 x 21, Start 33 x 21, the shoulders 35 x 15);
// the d-pad's arm quads 14 x 14.9 and 16 x 13.1 (capture)]
void cell_units(PadButton b, float& w, float& h) {
    if (shoulder(b)) { w = 35; h = 15; return; }
    if (wide(b)) { w = 33; h = 21; return; }
    w = 21; h = 21;
}

}  // namespace

float paint_prompt_glyph(glyph::Canvas& c, float x0, float y0, float h, PromptDevice d, PadButton bound, const PromptKeys& keys) {
    // glyphs: the set's icon
    if (d != PromptDevice::kKeyboard || keys.scancode[std::size_t(bound)] != 0)
        if (const glyphset::Image* im = icon_or_note(prompt_icon_name(d, bound, keys), std::string(prompt_device_name(d)) + " " + prompt_label(d, bound, keys), whole_px(h)))
            return put_icon(c, *im, x0, y0);
    // promptstyle: on a keyboard every button is the same key cap -- a face button's height, its outline and fill, as
    // wide as the key's name -- whatever the pad button's own shape (a shoulder's or Start's wider, lower cell made Q / R
    // and PgUp / PgDn lower caps with a heavier outline than Esc / Enter beside them)
    if (d == PromptDevice::kKeyboard) return paint_key_cap(c, x0, y0, h, keys.scancode[std::size_t(bound)]);
    const PadButton b = keys.shown(bound);   // remap1: the glyph of the position bound
    float uw = 0, uh = 0;
    cell_units(b, uw, uh);
    const float w = h * uw / uh;
    Canvas layer(int(std::ceil(w)), int(std::ceil(h)));
    const Box box{0, 0, w, h, h / uh};
    paint_base(layer, box, d, b);
    paint_symbol(layer, box, d, b, keys);
    // the glyph's canvas over `c` at (x0, y0) (whole pixels; premultiplied "over")
    const int ox = int(std::lround(x0)), oy = int(std::lround(y0));
    for (int y = 0; y < layer.h; ++y)
        for (int x = 0; x < layer.w; ++x) {
            const int X = ox + x, Y = oy + y;
            if (X < 0 || Y < 0 || X >= c.w || Y >= c.h) continue;
            const auto& s = layer.px[std::size_t(y) * std::size_t(layer.w) + std::size_t(x)];
            auto& o = c.px[std::size_t(Y) * std::size_t(c.w) + std::size_t(X)];
            for (std::size_t k = 0; k < 3; ++k) o[k] = s[k] + o[k] * (1 - s[3]);
            o[3] = s[3] + o[3] * (1 - s[3]);
        }
    return w;
}

namespace {
// arrowkeys: one arrow key (the outlined rounded square, its arrow filled) `k` wide centred at (cx, cy); dir 0 up 1 down
// 2 left 3 right
void arrow_key(Canvas& c, float cx, float cy, float k, int dir, bool lit) {
    const float(&ink)[4] = lit ? kWhite : kDim;
    const float t = std::max(1.0f, 0.08f * k), h = 0.5f * k - 0.5f * t, r = 0.2f * k;
    c.box(cx, cy, h, h, r, kShade);
    c.box_outline(cx, cy, h, h, r, t, ink);
    const float a = 0.2f * k;
    const float dx = dir == 2 ? -1.0f : dir == 3 ? 1.0f : 0.0f, dy = dir == 0 ? -1.0f : dir == 1 ? 1.0f : 0.0f;
    c.polygon({{cx + dx * a, cy + dy * a}, {cx - dx * 0.6f * a - dy * a, cy - dy * 0.6f * a + dx * a},
               {cx - dx * 0.6f * a + dy * a, cy - dy * 0.6f * a - dx * a}}, ink);
}
float t_key(float h) { return (h - 2 * 0.03f * h) / 2.12f; }   // the T's key: two keys and a gap in h, less a margin
}  // namespace

float paint_arrow_keys(glyph::Canvas& c, float x0, float y0, float h, unsigned lit) {
    // keyweights: the set's cluster kArrowClusterScale times h, centred on the row (whole pixels)
    const int big = whole_px(h * kArrowClusterScale);
    if (const glyphset::Image im = dpad_image(true, lit, big); !im.empty()) return put_icon(c, im, x0, y0 - std::floor(0.5f * (float(big) - h)));
    glyphset::note_missing("key_arrows", "the arrow keys");
    const float m = 0.03f * h, k = t_key(h), g = 0.12f * k, cx = x0 + 0.75f * h;
    const float top = y0 + m + 0.5f * k, bottom = y0 + m + 1.5f * k + g;
    arrow_key(c, cx, top, k, 0, lit & 1u);
    arrow_key(c, cx - k - g, bottom, k, 2, lit & 4u);
    arrow_key(c, cx, bottom, k, 1, lit & 2u);
    arrow_key(c, cx + k + g, bottom, k, 3, lit & 8u);
    return 1.5f * h;
}

float paint_arrow_key(glyph::Canvas& c, float x0, float y0, float h, int dir) {
    static const char* const key[4] = {"key_up", "key_down", "key_left", "key_right"};
    if (dir >= 0 && dir < 4)
        if (const glyphset::Image* im = icon_or_note(key[dir], "an arrow key", whole_px(h))) return put_icon(c, *im, x0, y0);
    arrow_key(c, x0 + 0.5f * h, y0 + 0.5f * h, t_key(h), dir, true);
    return h;
}

float paint_key_cap(glyph::Canvas& c, float x0, float y0, float h, std::uint16_t scancode) {
    if (scancode)
        if (const glyphset::Image* im = icon_or_note(key_icon_name(scancode), "key " + key_cap_name(scancode), whole_px(h)))
            return put_icon(c, *im, x0, y0);
    const float u = h / 21.0f;   // (a face button's 21 units)
    const std::string name = scancode ? key_cap_name(scancode) : "?";
    const float cap = 8.0f * u, tw = glyph::text_width(name, cap, std::max(1.0f, cap * 0.19f));
    // (a key drawn as a symbol -- the arrows, Enter, Backspace, Shift -- is a square cap: its name's width is not drawn;
    //  Space a wider one)
    const bool symbol = scancode == sc::Up || scancode == sc::Down || scancode == sc::Left || scancode == sc::Right || scancode == sc::Return ||
                        scancode == sc::KpEnter || scancode == sc::Backspace || scancode == sc::LShift || scancode == sc::RShift;
    const float w = symbol ? h : scancode == sc::Space ? 1.6f * h : std::max(h, tw + 9.0f * u);
    const Box b{x0, y0, w, h, u};
    key_base(c, b);
    key_label(c, b, scancode, cap);
    return w;
}

float paint_dpad(glyph::Canvas& c, float x0, float y0, float h, unsigned lit) {
    if (const glyphset::Image im = dpad_image(false, lit, whole_px(h)); !im.empty()) return put_icon(c, im, x0, y0);
    glyphset::note_missing("dpad", "the d-pad");
    const float cx = x0 + 0.5f * h, cy = y0 + 0.5f * h, a = 0.46f * h, t = 0.16f * h, r = 0.05f * h;
    const float dim[4] = {0.55f, 0.62f, 0.75f, 0.85f};
    c.box(cx, cy, t, a, r, dim);
    c.box(cx, cy, a, t, r, dim);
    if (lit & 1u) c.box(cx, cy - a * 0.55f, t, a * 0.45f, r, kWhite);
    if (lit & 2u) c.box(cx, cy + a * 0.55f, t, a * 0.45f, r, kWhite);
    if (lit & 4u) c.box(cx - a * 0.55f, cy, a * 0.45f, t, r, kWhite);
    if (lit & 8u) c.box(cx + a * 0.55f, cy, a * 0.45f, t, r, kWhite);
    return h;
}

float paint_mouse(glyph::Canvas& c, float x0, float y0, float h, int which) {
    static const char* const mouse[3] = {"mouse_left", "mouse_right", "mouse_wheel"};
    if (which >= 0 && which < 3)
        if (const glyphset::Image* im = icon_or_note(mouse[which], "the mouse", whole_px(h))) return put_icon(c, *im, x0, y0);
    const float w = 0.62f * h, cx = x0 + 0.5f * w, cy = y0 + 0.5f * h;
    const float hx = 0.25f * h, hy = 0.45f * h, t = std::max(1.0f, 0.06f * h), split = cy - 0.08f * h;
    c.box(cx, cy, hx, hy, hx, kShade);
    c.box_outline(cx, cy, hx, hy, hx, t, kWhite);
    std::vector<Line> l{{{cx - hx, split}, {cx + hx, split}}, {{cx, cy - hy}, {cx, split}}};
    c.strokes(l, 0.7f * t, kDim);
    if (which == 0 || which == 1) c.box(cx + (which == 0 ? -0.115f : 0.115f) * h, cy - 0.22f * h, 0.08f * h, 0.12f * h, 0.06f * h, kWhite);
    if (which == 2) c.box(cx, cy - 0.27f * h, 0.04f * h, 0.1f * h, 0.04f * h, kWhite);
    return w;
}

void PromptAtlas::build(PromptDevice d, const PromptKeys& keys, int window_h) {
    device_ = d;
    keys_ = keys;
    window_h_ = window_h;
    // a unit in pixels: the window's 2D scale (448 units high), at least 2 (the glyphs stay legible when minified)
    const float u = std::max(2.0f, 1.15f * float(window_h) / 448.0f);
    // glyphs (2026-12-17): the set's icons at the window's own pixels -- a face button's 21 2D x units (the 640 x 448
    // 2D in the 4:3 box: a y unit window_h / 448 pixels, an x unit 448 / 480 of that) -- so each is drawn one texel to
    // one pixel
    ppy_ = float(std::max(window_h, 1)) / 448.0f;
    // (a design height up to 8 % taller taken as it is: 20 px at 448 lines is the 21 px drawing, 32 at 720 the 34)
    face_px_ = glyphset::snap_height(std::max(1, int(std::lround(21.0f * float(std::max(window_h, 1)) / 480.0f))));
    const int series_px = glyphset::snap_height(std::max(1, int(std::lround(kSeriesGlyphH * ppy_))));
    const bool kb = d == PromptDevice::kKeyboard;   // arrowkeys: the keyboard's arrow keys square
    // what the atlas holds: drawn cells (kind: button * 2 + layer, -1 / -2 the arms) and icons
    struct Want {
        float uw = 0, uh = 0;   // a drawn cell's size in units
        int kind = 0;
        glyphset::Image img;    // an icon (kind -10: a button's, -20 - k: the d-pad's k-th, -30 - k: a series one, -40: empty)
        int button = -1;
    };
    std::vector<Want> want;
    icons_ = {};
    rings_ = {};
    dpad_ = {};
    series_ = {};
    for (int b = 0; b < kPadButtons; ++b) {
        const PadButton pb = PadButton(b);
        const bool usable = !kb || keys.scancode[std::size_t(b)] != 0;
        const std::string name = prompt_icon_name(d, pb, keys);
        const glyphset::Image* im = usable ? icon_or_note(name, std::string(prompt_device_name(d)) + " " + prompt_label(d, pb, keys), face_px_) : nullptr;
        if (im) {
            // the PlayStation's face buttons (2026-12-17: today's look, redrawn): the ring and the symbol
            // apart, as the game's pictures are -- the ring white for the game to tint with the menu's text colour,
            // the symbol in its colour -- when the set has both (the whole icon for the port's own screens)
            const std::string sym = name + "_sym";
            if (glyphset::has(sym) && glyphset::has("ps_ring")) {
                Want r;
                r.kind = -50;
                r.img = glyphset::get("ps_ring", face_px_);
                r.button = b;
                want.push_back(std::move(r));
                im = &glyphset::get(sym, face_px_);
            }
            Want w;
            w.kind = -10;
            w.img = *im;
            w.button = b;
            want.push_back(std::move(w));
            continue;
        }
        float uw = 0, uh = 0;
        cell_units(pb, uw, uh);
        want.push_back({uw, uh, b * 2, {}, -1});
        want.push_back({uw, uh, b * 2 + 1, {}, -1});
    }
    {   // the d-pad: lit none, Up, Down, Left, Right, Up + Down, Left + Right
        static const unsigned lit[7] = {0, 1, 2, 4, 8, 3, 12};
        bool all = true;
        for (int k = 0; k < 7 && all; ++k) {
            Want w;
            w.kind = -20 - k;
            // (keyweights: the keyboard's cluster kArrowClusterScale times a face button, placed centred: place_icon)
            w.img = dpad_image(kb, lit[k], kb ? whole_px(float(face_px_) * kArrowClusterScale) : face_px_);
            all = !w.img.empty();
            want.push_back(std::move(w));
        }
        if (!kb) all = false;   // (a pad's d-pad: the game's arms, each drawn as the set's arm: dpad_arm below)
        if (!all) {
            if (kb) glyphset::note_missing("key_arrows", "the arrow keys");
            want.resize(want.size() - std::size_t(std::count_if(want.begin(), want.end(), [](const Want& w) { return w.kind <= -20 && w.kind > -30; })));
        }
    }
    // the d-pad's arms: a pad's the set's arm (2026-12-17: today's four arms, redrawn) at the size the game
    // draws its arm pieces on screen (14.93 2D y units long; the left / right one the same turned), drawn in the
    // game's places with its tint; the keyboard's (and a set without the arm) drawn as before
    if (!kb && glyphset::has("dpad_arm")) {
        const glyphset::Image& ud = glyphset::get("dpad_arm", std::max(1, int(std::lround(14.93f * ppy_))));
        Want v;
        v.kind = -61;
        v.img = ud;
        want.push_back(v);
        Want h;   // the same arm turned: its inner end (top) to the left
        h.kind = -62;
        h.img.w = ud.h;
        h.img.h = ud.w;
        h.img.rgba.resize(ud.rgba.size());
        for (int y = 0; y < ud.h; ++y)
            for (int x = 0; x < ud.w; ++x)
                std::memcpy(&h.img.rgba[4 * (std::size_t(x) * std::size_t(h.img.w) + std::size_t(y))], &ud.rgba[4 * (std::size_t(y) * std::size_t(ud.w) + std::size_t(x))], 4);
        want.push_back(std::move(h));
    } else {
        if (!kb) glyphset::note_missing("dpad_arm", "the d-pad");
        want.push_back({kb ? 12.0f : 14.0f, kb ? 12.0f : 14.9f, -1, {}, -1});
        want.push_back({kb ? 12.0f : 16.0f, kb ? 12.0f : 13.1f, -2, {}, -1});
    }
    for (int side = 0; side < 2; ++side) {   // carsel1's L1 / R1 at their own height
        const PadButton pb = side ? PadButton::kR1 : PadButton::kL1;
        if (kb && keys.scancode[std::size_t(pb)] == 0) continue;
        const std::string name = prompt_icon_name(d, pb, keys);
        if (!name.empty() && glyphset::has(name)) {
            Want w;
            w.kind = -30 - side;
            w.img = glyphset::get(name, series_px);
            want.push_back(std::move(w));
        }
    }
    {
        Want w;   // the empty cell
        w.kind = -40;
        w.img.w = w.img.h = 4;
        w.img.rgba.assign(4 * 4 * 4, 0);
        want.push_back(std::move(w));
    }
    // shelf packing, 2-pixel gaps (no bleeding under bilinear sampling)
    const int gap = 2;
    int row_w = int(std::ceil(4.0f * 35.0f * u)) + 5 * gap;
    for (const Want& w : want) row_w = std::max(row_w, w.img.w + 2 * gap);
    struct Placed { int x, y, w, h; };
    std::vector<Placed> at(want.size());
    int x = gap, y = gap, row_h = 0, max_w = 0;
    for (std::size_t i = 0; i < want.size(); ++i) {
        const bool img = want[i].kind <= -10;
        const int cw = img ? want[i].img.w : int(std::ceil(want[i].uw * u)), ch = img ? want[i].img.h : int(std::ceil(want[i].uh * u));
        if (x + cw + gap > row_w) { x = gap; y += row_h + gap; row_h = 0; }
        at[i] = {x, y, cw, ch};
        x += cw + gap;
        row_h = std::max(row_h, ch);
        max_w = std::max(max_w, x);
    }
    w_ = max_w;
    h_ = y + row_h + gap;
    rgba_.assign(std::size_t(w_) * std::size_t(h_) * 4, 0);
    for (std::size_t i = 0; i < want.size(); ++i) {
        const Placed& p = at[i];
        const Rect r{float(p.x) / float(w_), float(p.y) / float(h_), float(p.x + p.w) / float(w_), float(p.y + p.h) / float(h_)};
        if (want[i].kind <= -10) {   // an icon: its pixels as they are
            const glyphset::Image& im = want[i].img;
            for (int row = 0; row < im.h; ++row)
                std::memcpy(&rgba_[4 * (std::size_t(p.y + row) * std::size_t(w_) + std::size_t(p.x))], &im.rgba[4 * std::size_t(row) * std::size_t(im.w)],
                            4 * std::size_t(im.w));
            const Icon ic{r, im.w, im.h};
            const int k = want[i].kind;
            if (k == -10) {
                const std::size_t b = std::size_t(want[i].button);
                icons_[b] = ic;
                cells_[b * 2 + 1] = ink_[b * 2 + 1] = r;
                round_[b] = false;
            } else if (k == -50) {
                rings_[std::size_t(want[i].button)] = ic;
            } else if (k == -61 || k == -62) {
                arms_[k == -62 ? 1 : 0] = r;
            } else if (k <= -20 && k > -30) {
                dpad_[std::size_t(-20 - k)] = ic;
            } else if (k <= -30 && k > -40) {
                series_[std::size_t(-30 - k)] = ic;
            } else {
                empty_ = Rect{float(p.x + 1) / float(w_), float(p.y + 1) / float(h_), float(p.x + 3) / float(w_), float(p.y + 3) / float(h_)};
            }
            continue;
        }
        Canvas c(p.w, p.h);
        const Box box{0, 0, float(p.w), float(p.h), float(p.h) / want[i].uh};
        if (want[i].kind < 0) {
            const bool lr = want[i].kind == -2;
            paint_arm(c, box, d, lr);
            arms_[lr ? 1 : 0] = r;
        } else {
            const PadButton b = PadButton(want[i].kind / 2);
            // 1.2.1: the base too is the bound position's (a shoulder picture bound to a stick click draws a ring, not a pill)
            if (want[i].kind % 2 == 0) paint_base(c, box, d, d == PromptDevice::kKeyboard ? b : keys.shown(b));
            else paint_symbol(c, box, d, d == PromptDevice::kKeyboard ? b : keys.shown(b), keys);   // remap1: the bound position's symbol
            cells_[std::size_t(want[i].kind)] = r;
            round_[std::size_t(b)] = round_button(d, d == PromptDevice::kKeyboard ? b : keys.shown(b));
        }
        c.store(rgba_.data(), w_, p.x, p.y);
        if (want[i].kind >= 0) {   // the cell's ink
            int ix0 = p.w, ix1 = -1, iy0 = p.h, iy1 = -1;
            for (int yy = 0; yy < p.h; ++yy)
                for (int xx = 0; xx < p.w; ++xx)
                    if (rgba_[4 * (std::size_t(p.y + yy) * std::size_t(w_) + std::size_t(p.x + xx)) + 3] > 32) {
                        ix0 = std::min(ix0, xx); ix1 = std::max(ix1, xx); iy0 = std::min(iy0, yy); iy1 = std::max(iy1, yy);
                    }
            ink_[std::size_t(want[i].kind)] = ix1 < 0 ? r
                : Rect{float(p.x + ix0) / float(w_), float(p.y + iy0) / float(h_), float(p.x + ix1 + 1) / float(w_), float(p.y + iy1 + 1) / float(h_)};
        }
    }
    // an icon button's base: the empty cell
    for (std::size_t b = 0; b < std::size_t(kPadButtons); ++b)
        if (icons_[b].ok()) cells_[b * 2] = ink_[b * 2] = empty_;
}

const PromptAtlas::Icon& PromptAtlas::dpad_icon(unsigned lit) const {
    lit &= 15u;
    const int k = lit == 1 ? 1 : lit == 2 ? 2 : lit == 4 ? 3 : lit == 8 ? 4 : lit == 3 ? 5 : lit == 12 ? 6 : 0;
    return dpad_[std::size_t(k)];
}

// ---- the substitution ----

namespace {

// A piece of a game texture: its texel rectangle, what it shows, and how much its quad grows to the button's box
struct Piece {
    float x, y, w, h;
    int button;        // PadButton, or -1 / -2: the d-pad's up-down / left-right arm, -3: base or symbol by quad parity
    GlyphLayer layer;
    float grow;
};

// "Buttons" (128 x 64) [C the 0x4D9B10 tables, prompts.h]
const Piece kButtons[] = {
    {1, 33, 21, 21, int(PadButton::kCross), GlyphLayer::kBase, 1.0f},              // the face buttons' ring
    {15, 2, 13, 13, int(PadButton::kTriangle), GlyphLayer::kSymbol, 21.0f / 13.0f},
    {2, 3, 11, 11, int(PadButton::kCross), GlyphLayer::kSymbol, 21.0f / 11.0f},
    {16, 17, 11, 11, int(PadButton::kSquare), GlyphLayer::kSymbol, 21.0f / 11.0f},
    {1, 16, 13, 13, int(PadButton::kCircle), GlyphLayer::kSymbol, 21.0f / 13.0f},
    {67, 1, 58, 36, int(PadButton::kStart), GlyphLayer::kSymbol, 1.0f},
    {67, 39, 58, 36, int(PadButton::kStart), GlyphLayer::kBase, 1.0f},
};
// "dpad" (32 x 16)
const Piece kDpad[] = {
    {1, 0, 14, 16, -1, GlyphLayer::kBase, 1.0f},
    {15, 1, 16, 14, -2, GlyphLayer::kBase, 1.0f},
};

// The shoulder pictures (64 x 32, GLOBAL.TXD "L1Button" "L2Button" "R1Button" "R2Button"): the button they show, -1 for
// another raster. The program looks them up by name case-insensitively [C strcasecmp: the front end's "l1button" /
// "l2button", the HUD's "R2Button" (CB3HUDCrashStyle 0x3A3880), "R1Button" (Impact Time), "L2Button" (0x435AB0)]; the
// draws carry the raster's own name.
int shoulder_picture(std::string_view n) {
    if (n.size() != 8) return -1;
    std::string l(n);
    for (char& ch : l) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (l == "l1button") return int(PadButton::kL1);
    if (l == "l2button") return int(PadButton::kL2);
    if (l == "r1button") return int(PadButton::kR1);
    if (l == "r2button") return int(PadButton::kR2);
    return -1;
}

// promptround: a round button's six vertices `v` (one quad, its UVs over atlas cell `r`) scaled about their centre along
// the quad's edges so an atlas pixel is as wide on screen as it is high (`unit_aspect`: an x unit's width over a y
// unit's height): the height kept unless the disc (its base's ink, `ink`) would then be wider than the quad. The
// cells are painted square-pixelled, but the quads are the game's pictures' (a shoulder pill's 35 x 15 cell over
// Impact Time's 38 x 17 picture, the 640 x 448 2D's units 7 % taller than wide), which made the disc an upright oval
void keep_round(HudVertex* v, const PromptAtlas& atlas, const PromptAtlas::Rect& r, const PromptAtlas::Rect& ink, float unit_aspect) {
    const float cu = r.u1 - r.u0, cv = r.v1 - r.v0;
    if (!(cu != 0 && cv != 0 && unit_aspect > 0)) return;
    // each vertex's corner of the cell (0 / 1 each way), the corners' positions
    float n[6][2];
    const HudVertex* at[2][2] = {{nullptr, nullptr}, {nullptr, nullptr}};
    for (int k = 0; k < 6; ++k) {
        n[k][0] = std::round((v[k].u - r.u0) / cu);
        n[k][1] = std::round((v[k].v - r.v0) / cv);
        at[int(n[k][0]) & 1][int(n[k][1]) & 1] = &v[k];
    }
    if (!at[0][0] || !at[1][0] || !at[0][1]) return;
    const float ax = at[1][0]->x - at[0][0]->x, ay = at[1][0]->y - at[0][0]->y;   // the cell's u edge, v edge
    const float bx = at[0][1]->x - at[0][0]->x, by = at[0][1]->y - at[0][0]->y;
    const float cx = at[0][0]->x + 0.5f * (ax + bx), cy = at[0][0]->y + 0.5f * (ay + by);
    // on screen (in y units) per atlas pixel along each edge
    const float la = std::hypot(ax * unit_aspect, ay), lb = std::hypot(bx * unit_aspect, by);
    const float pw = std::fabs(cu) * float(atlas.width()), ph = std::fabs(cv) * float(atlas.height());
    const float iw = std::fabs(ink.u1 - ink.u0) * float(atlas.width());
    if (!(la > 0 && lb > 0 && pw > 0 && ph > 0)) return;
    const float sa = la / pw, sb = lb / ph, s = iw > 0 ? std::min(sb, la / iw) : std::min(sa, sb);
    const float fa = s / sa, fb = s / sb;
    for (int k = 0; k < 6; ++k) {
        const float a = (n[k][0] - 0.5f) * fa, b = (n[k][1] - 0.5f) * fb;
        v[k].x = cx + a * ax + b * bx;
        v[k].y = cy + a * ay + b * by;
    }
}

// glyphs (2026-12-17): an icon `size_px` pixels long centred at `c` (2D units, `pp` window pixels per unit), on whole
// window pixels: [lo, hi) in units. The 2D maps to the window as c * pp plus whole pixels and a half (View's half-pixel
// move: the GS samples a pixel at its corner), so the edges land between pixels and a texel is a pixel.
void snap_span(float c, float size_px, float pp, float& lo, float& hi) {
    const float p0 = std::round(c * pp - 0.5f * size_px + 0.5f) - 0.5f;
    lo = p0 / pp;
    hi = (p0 + size_px) / pp;
}

// One quad (six vertices from `src`: their alpha and depth; each corner where it is on screen) showing icon `ic` at
// scale `s` of its pixels, centred at (cx, cy), upright (a mirrored draw of the game's picture shows the icon unmirrored),
// in its own colours: the game tints its pictures (the d-pad, the rings) with the menu's text colour, which an icon
// drawn in colour must not take (its alpha, the page's fade, it keeps); `game_colour`: the game's tint kept (the
// PlayStation's white ring, drawn as the game's)
void place_icon(const HudVertex* src, std::vector<HudVertex>& res, const PromptAtlas::Icon& ic, float cx, float cy, float s, float ppx, float ppy,
                bool game_colour = false) {
    float qx0 = 1e30f, qx1 = -1e30f, qy0 = 1e30f, qy1 = -1e30f;
    for (int k = 0; k < 6; ++k) {
        qx0 = std::min(qx0, src[k].x); qx1 = std::max(qx1, src[k].x); qy0 = std::min(qy0, src[k].y); qy1 = std::max(qy1, src[k].y);
    }
    const float wpx = std::max(1.0f, std::round(float(ic.w) * s)), hpx = std::max(1.0f, std::round(float(ic.h) * s));
    float x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    snap_span(cx, wpx, ppx, x0, x1);
    snap_span(cy, hpx, ppy, y0, y1);
    const float mx = 0.5f * (qx0 + qx1), my = 0.5f * (qy0 + qy1);
    for (int k = 0; k < 6; ++k) {
        HudVertex v = src[k];
        const bool left = v.x < mx, top = v.y < my;
        v.x = left ? x0 : x1;
        v.y = top ? y0 : y1;
        v.u = left ? ic.r.u0 : ic.r.u1;
        v.v = top ? ic.r.v0 : ic.r.v1;
        // (0x40: the 2D's colours are the GS's -- Ct Cf >> 7 into a frame shown at 255 / 128 -- so a texel shows as
        // it is at half the vertex's 0x80; at 0x80 the icons came out twice as bright, washed to white)
        if (!game_colour) v.rgba[0] = v.rgba[1] = v.rgba[2] = 0x40;
        res.push_back(v);
    }
}

// The six vertices from `src` where they are, sampling the atlas's empty cell (an icon button's base: nothing drawn)
void empty_quad(const HudVertex* src, std::vector<HudVertex>& res, const PromptAtlas::Rect& e) {
    for (int k = 0; k < 6; ++k) {
        HudVertex v = src[k];
        v.u = 0.5f * (e.u0 + e.u1);
        v.v = 0.5f * (e.v0 + e.v1);
        res.push_back(v);
    }
}

// An icon's scale on screen: 1 (one texel a pixel) while the game's box is within a fifth of its usual size
// (`slot_px` against `ref_px`), else the box's own (a picture the game drew larger or smaller on purpose)
float icon_scale(float slot_px, float ref_px) {
    if (!(slot_px > 0 && ref_px > 0)) return 1.0f;
    const float s = slot_px / ref_px;
    return s > 0.8f && s < 1.25f ? 1.0f : s;
}

}  // namespace

int prompt_piece_button(std::string_view tex_name, int tex_w, int tex_h, const std::vector<HudVertex>& tri, std::size_t piece) {
    const std::size_t q = piece * 6;
    if (tex_w <= 0 || tex_h <= 0 || tri.size() % 6 != 0 || q + 6 > tri.size()) return -1;
    switch (shoulder_picture(tex_name)) {   // libpad2 indices (menu_input.h pad::)
    case int(PadButton::kL1): return 10;
    case int(PadButton::kR1): return 11;
    case int(PadButton::kL2): return 8;
    case int(PadButton::kR2): return 9;
    default: break;
    }
    if (tex_name != "Buttons") return -1;
    float u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f;
    for (std::size_t k = q; k < q + 6; ++k) {
        u0 = std::min(u0, tri[k].u); u1 = std::max(u1, tri[k].u); v0 = std::min(v0, tri[k].v); v1 = std::max(v1, tri[k].v);
    }
    const float sx = float(tex_w) / 128.0f, sy = float(tex_h) / 64.0f;
    const float tx0 = u0 * float(tex_w) / sx, tx1 = u1 * float(tex_w) / sx, ty0 = v0 * float(tex_h) / sy, ty1 = v1 * float(tex_h) / sy;
    for (const Piece& p : kButtons) {
        if (std::fabs(tx0 - p.x) >= 1.0f || std::fabs(tx1 - (p.x + p.w)) >= 1.0f || std::fabs(ty0 - p.y) >= 1.0f || std::fabs(ty1 - (p.y + p.h)) >= 1.0f)
            continue;
        if (p.layer == GlyphLayer::kBase && p.button == int(PadButton::kCross)) return -2;   // the face buttons' shared ring
        switch (PadButton(p.button)) {
        case PadButton::kCross: return 14;
        case PadButton::kCircle: return 13;
        case PadButton::kSquare: return 15;
        case PadButton::kTriangle: return 12;
        case PadButton::kStart: return 3;
        default: return -1;
        }
    }
    return -1;
}

float hud_cap_scale(float bx0, float bx1, float iw) {
    if (!(iw > 0) || !(bx1 > bx0)) return 1.0f;
    const float room = std::min(bx1 - kHudCapLeft, kHudCapMaxBoxes * (bx1 - bx0));
    return iw > room && room > 0 ? room / iw : 1.0f;
}

bool prompt_texture(std::string_view n) { return n == "Buttons" || n == "dpad" || shoulder_picture(n) >= 0; }

bool prompt_substitute(std::string_view tex_name, int tex_w, int tex_h, const std::vector<HudVertex>& tri, const PromptAtlas& atlas,
                       std::vector<HudVertex>& out, float unit_aspect, float px_per_unit) {
    if (!prompts_substituted(atlas.device(), atlas.keys()) || atlas.width() <= 0 || tri.empty() || tri.size() % 6 != 0) return false;
    if (tex_w <= 0 || tex_h <= 0) return false;
    // glyphs: the window's pixels per 2D unit (y; x: the unit's width on screen; the split screen's own layout, 0: square)
    const float ppy = px_per_unit > 0 ? px_per_unit : atlas.px_per_unit(), ppx = ppy * (unit_aspect > 0 ? unit_aspect : 1.0f);
    if (tex_name == "dpad" && atlas.dpad_icon(0).ok()) {
        // glyphs: the arms drawn (up, down, left, right: kDpad's two pieces, flipped and mirrored) as one d-pad icon with
        // those arms lit, about their common centre (each arm's inner end); the other quads draw nothing
        unsigned lit = 0;
        float sx = 0, sy = 0, arm_px = 0;
        int nx = 0, ny = 0;
        for (std::size_t q = 0; q < tri.size(); q += 6) {
            float u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f, x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
            for (std::size_t k = q; k < q + 6; ++k) {
                const HudVertex& v = tri[k];
                u0 = std::min(u0, v.u); u1 = std::max(u1, v.u); v0 = std::min(v0, v.v); v1 = std::max(v1, v.v);
                x0 = std::min(x0, v.x); x1 = std::max(x1, v.x); y0 = std::min(y0, v.y); y1 = std::max(y1, v.y);
            }
            const float k32 = float(tex_w) / 32.0f, k16 = float(tex_h) / 16.0f;
            const float tx0 = u0 * float(tex_w) / k32, tx1 = u1 * float(tex_w) / k32, ty0 = v0 * float(tex_h) / k16, ty1 = v1 * float(tex_h) / k16;
            int arm = 0;
            for (int i = 0; i < 2 && !arm; ++i) {
                const Piece& p = kDpad[i];
                if (std::fabs(tx0 - p.x) < 1.0f && std::fabs(tx1 - (p.x + p.w)) < 1.0f && std::fabs(ty0 - p.y) < 1.0f && std::fabs(ty1 - (p.y + p.h)) < 1.0f) arm = p.button;
            }
            if (!arm || u1 <= u0 || v1 <= v0) return false;
            const bool vert = arm == -1;
            float inner = 0;   // the arm's inner end: its texel row / column 0
            int ni = 0;
            for (std::size_t k = q; k < q + 6; ++k) {
                const float along = vert ? (tri[k].v - v0) / (v1 - v0) : (tri[k].u - u0) / (u1 - u0);
                if (std::round(along) == 0) { inner += vert ? tri[k].y : tri[k].x; ++ni; }
            }
            if (!ni) return false;
            inner /= float(ni);
            if (vert) {
                lit |= inner > 0.5f * (y0 + y1) ? 1u : 2u;
                sy += inner; ++ny;
                sx += 0.5f * (x0 + x1); ++nx;
                arm_px = std::max(arm_px, (y1 - y0) * ppy / 14.93f);
            } else {
                lit |= inner > 0.5f * (x0 + x1) ? 4u : 8u;
                sx += inner; ++nx;
                sy += 0.5f * (y0 + y1); ++ny;
                arm_px = std::max(arm_px, (x1 - x0) * ppx / 16.0f);
            }
        }
        // the pad as tall as a face button (the arms' usual length 14.9 y / 16 x units: the game's pad, 1.4 of one)
        const float s = icon_scale(arm_px, ppy);
        std::vector<HudVertex> res;
        res.reserve(tri.size());
        float cx = sx / float(std::max(nx, 1));
        if (atlas.device() == PromptDevice::kKeyboard) {
            // keyweights: the keyboard's cluster, kArrowClusterScale times the pad, keeps the pad's right edge (the word the
            // game puts after it keeps its gap) and grows to the left, up and down
            const float w = float(atlas.dpad_icon(lit).w) * s / ppx;
            cx -= 0.5f * (w - w / kArrowClusterScale);
        }
        place_icon(&tri[0], res, atlas.dpad_icon(lit), cx, sy / float(std::max(ny, 1)), s, ppx, ppy);
        for (std::size_t q = 6; q < tri.size(); q += 6) empty_quad(&tri[q], res, atlas.empty());
        out = std::move(res);
        return true;
    }
    bool any_icon = false;
    bool all_start = true, moved = false;   // remap1: the PlayStation's own pictures stay but for buttons the bindings moved
    const Piece* pieces = nullptr;
    std::size_t n = 0;
    float ref_w = 0, ref_h = 0;   // the texture size the table is in
    const int shoulder = shoulder_picture(tex_name);
    // the shoulder pictures (64 x 32): the front end's button object draws base and symbol from the button's rectangle
    // [C D_004C95C0 / D_004C9680 [5], [8]]; the HUD's image object draws the whole raster in one quad [C 0x3A3250:
    // CGt2dObjectImage::Prepare, uv (0, 0)..(1, 1), 45 x 25; the capture gives texels 1,1..64,32: the crash run's
    // "R1Button", Impact Time], whose picture covers texels 5,4 54 x 24 [D GLOBAL.TXD, alpha over 1/4, the same in all
    // four]: -4 (0..64 or 1..64 within the 1-texel tolerance), redrawn as base then symbol over that part of the quad
    const Piece shoulder_pieces[] = {{7, 5, 50, 21, -3, GlyphLayer::kBase, 1.0f}, {0.5f, 0.5f, 63.5f, 31.5f, -4, GlyphLayer::kBase, 1.0f}};
    if (tex_name == "Buttons") { pieces = kButtons; n = sizeof kButtons / sizeof kButtons[0]; ref_w = 128; ref_h = 64; }
    else if (tex_name == "dpad") { pieces = kDpad; n = 2; ref_w = 32; ref_h = 16; }
    else if (shoulder >= 0) { pieces = shoulder_pieces; n = 2; ref_w = 64; ref_h = 32; }
    else return false;
    const float sx = float(tex_w) / ref_w, sy = float(tex_h) / ref_h;   // the raster's texels per table texel
    std::vector<HudVertex> res;
    res.reserve(tri.size());
    for (std::size_t q = 0; q < tri.size(); q += 6) {
        float u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f, x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
        for (std::size_t k = q; k < q + 6; ++k) {
            const HudVertex& v = tri[k];
            u0 = std::min(u0, v.u); u1 = std::max(u1, v.u); v0 = std::min(v0, v.v); v1 = std::max(v1, v.v);
            x0 = std::min(x0, v.x); x1 = std::max(x1, v.x); y0 = std::min(y0, v.y); y1 = std::max(y1, v.y);
        }
        // the quad's texel rectangle, in the table's texels
        const float tx0 = u0 * float(tex_w) / sx, tx1 = u1 * float(tex_w) / sx, ty0 = v0 * float(tex_h) / sy, ty1 = v1 * float(tex_h) / sy;
        const Piece* hit = nullptr;
        for (std::size_t i = 0; i < n && !hit; ++i) {
            const Piece& p = pieces[i];
            if (std::fabs(tx0 - p.x) < 1.0f && std::fabs(tx1 - (p.x + p.w)) < 1.0f && std::fabs(ty0 - p.y) < 1.0f && std::fabs(ty1 - (p.y + p.h)) < 1.0f) hit = &p;
        }
        if (!hit || u1 <= u0 || v1 <= v0) return false;   // not a piece we know: the draw stays the game's
        // glyphs: the button the piece is part of (the face buttons' shared ring: the symbol drawn on it next)
        int rb = hit->button >= 0 ? hit->button : (hit->button == -3 || hit->button == -4) ? shoulder : -1;
        if (hit->button == int(PadButton::kCross) && hit->layer == GlyphLayer::kBase && q + 12 <= tri.size()) {
            float nu0 = 1e30f, nu1 = -1e30f, nv0 = 1e30f, nv1 = -1e30f;
            for (std::size_t k = q + 6; k < q + 12; ++k) {
                nu0 = std::min(nu0, tri[k].u); nu1 = std::max(nu1, tri[k].u); nv0 = std::min(nv0, tri[k].v); nv1 = std::max(nv1, tri[k].v);
            }
            const float ax0 = nu0 * float(tex_w) / sx, ax1 = nu1 * float(tex_w) / sx, ay0 = nv0 * float(tex_h) / sy, ay1 = nv1 * float(tex_h) / sy;
            for (std::size_t i = 0; i < n; ++i) {
                const Piece& p = pieces[i];
                if (p.layer == GlyphLayer::kSymbol && p.button >= 0 && p.button <= int(PadButton::kTriangle) && std::fabs(ax0 - p.x) < 1.0f &&
                    std::fabs(ax1 - (p.x + p.w)) < 1.0f && std::fabs(ay0 - p.y) < 1.0f && std::fabs(ay1 - (p.y + p.h)) < 1.0f)
                    rb = p.button;
            }
        }
        if (rb >= 0 && atlas.icon(PadButton(rb))) {
            // glyphs: the set's icon. The base draws nothing; the symbol (a whole picture: both) is the icon at the face
            // height, centred on the game's box for the button (the symbol's quad grown to it; the HUD picture's part)
            any_icon = true;
            const bool base = hit->button == -3 ? (q / 6) % 2 == 0 : hit->button != -4 && hit->layer == GlyphLayer::kBase;
            const bool ring = atlas.ring_cell(PadButton(rb)).ok();   // (the PlayStation's: the ring apart, tinted)
            if ((base || hit->button == -4) && !ring) empty_quad(&tri[q], res, atlas.empty());
            if (base && !ring) continue;
            float bx0 = x0, bx1 = x1, by0 = y0, by1 = y1, ref_units = 0;
            if (hit->button == -4) {   // the picture (texels 5,4 .. 59,28) within the quad's
                const float fx0 = (5.0f - tx0) / (tx1 - tx0), fx1 = (59.0f - tx0) / (tx1 - tx0), fy0 = (4.0f - ty0) / (ty1 - ty0), fy1 = (28.0f - ty0) / (ty1 - ty0);
                bx0 = x0 + fx0 * (x1 - x0); bx1 = x0 + fx1 * (x1 - x0); by0 = y0 + fy0 * (y1 - y0); by1 = y0 + fy1 * (y1 - y0);
                ref_units = 24.0f * 15.0f / 21.0f;   // its 24 texel rows at the front end's scale (21 rows: 15 units)
            } else {
                const float gcx = 0.5f * (x0 + x1), gcy = 0.5f * (y0 + y1);
                bx0 = gcx + (x0 - gcx) * hit->grow; bx1 = gcx + (x1 - gcx) * hit->grow;
                by0 = gcy + (y0 - gcy) * hit->grow; by1 = gcy + (y1 - gcy) * hit->grow;
                float uw = 0, uh = 0;
                cell_units(PadButton(hit->button >= 0 ? hit->button : shoulder), uw, uh);
                ref_units = uh;
            }
            // the box's height against its usual (its x units: the game sizes its pictures in them)
            float s = icon_scale((by1 - by0) * ppy, ref_units * ppx);
            const PromptAtlas::Icon& ic = atlas.icon_cell(PadButton(rb));
            float iw = std::max(1.0f, std::round(float(ic.w) * s)) / ppx;
            float icx = 0.5f * (bx0 + bx1);
            if (hit->button == -4) {
                // impactkey: the HUD's whole pictures have their words on the right (Impact Time's R1 left of IMPACT
                // TIME [C 0x3D6660], the crash style's R2 left of its text [C 0x3A3880: the text 5 units past the
                // picture], 0x435AB0's L2 left of its right-aligned text): a key cap wider than the picture keeps its
                // right edge and grows left, shrunk when it would pass the screen's left edge or be longer than a cap
                // of kHudCapMaxBoxes pictures (a rebound key's long name)
                const float fit = hud_cap_scale(bx0, bx1, iw);
                if (fit < 1.0f) {
                    s *= fit;
                    iw = std::max(1.0f, std::round(float(ic.w) * s)) / ppx;
                }
                if (iw > bx1 - bx0 + 1e-3f) icx = bx1 - 0.5f * iw;
            } else if (iw > bx1 - bx0 + 1e-3f) {
                // an icon wider than the box (a key's name, the START pill) grows away from the screen's middle: the
                // game's words sit beside a button on that side ("Select" left of the right-hand button, "Back" right
                // of the left-hand ones)
                icx = icx > 320.0f ? bx0 + 0.5f * iw : bx1 - 0.5f * iw;
            }
            if (ring && (base || hit->button == -4)) {   // the ring in the game's colour (its tint), where the icon goes
                place_icon(&tri[q], res, atlas.ring_cell(PadButton(rb)), icx, 0.5f * (by0 + by1), s, ppx, ppy, true);
                if (base) continue;
            }
            place_icon(&tri[q], res, ic, icx, 0.5f * (by0 + by1), s, ppx, ppy);
            if (all_start && hit->button != int(PadButton::kStart)) all_start = false;
            continue;
        }
        // PS4 / PS5: the game's own pictures but its Start (the button object's index 2), which becomes OPTIONS
        all_start = all_start && hit->button == int(PadButton::kStart);
        if ((hit->button >= 0 && hit->layer == GlyphLayer::kSymbol && atlas.keys().pad_moved(PadButton(hit->button))) ||
            ((hit->button == -3 || hit->button == -4) && atlas.keys().pad_moved(PadButton(shoulder))))
            moved = true;
        if (hit->button == -4) {   // the whole picture: base, then symbol, over the picture's part of the quad
            // the picture's texels as fractions of the quad's texel range
            const float px0 = (5.0f - tx0) / (tx1 - tx0), px1 = (59.0f - tx0) / (tx1 - tx0);
            const float py0 = (4.0f - ty0) / (ty1 - ty0), py1 = (28.0f - ty0) / (ty1 - ty0);
            for (GlyphLayer layer : {GlyphLayer::kBase, GlyphLayer::kSymbol}) {
                const PromptAtlas::Rect r = atlas.cell(PadButton(shoulder), layer);
                for (std::size_t k = q; k < q + 6; ++k) {
                    HudVertex v = tri[k];
                    const float nu = (v.u - u0) / (u1 - u0), nv = (v.v - v0) / (v1 - v0);
                    if (std::fabs(nu - std::round(nu)) > 0.25f || std::fabs(nv - std::round(nv)) > 0.25f) return false;
                    // this corner moves along the quad's edges to the picture's corner (flips and mirrors carry over)
                    const float fu = std::round(nu) == 0 ? px0 : px1, fv = std::round(nv) == 0 ? py0 : py1;
                    const float ex = std::round(nu) == 0 ? 1.0f : -1.0f, ey = std::round(nv) == 0 ? 1.0f : -1.0f;
                    float ax = 0, ay = 0, bx = 0, by = 0;   // the quad's u and v edges from this corner
                    for (std::size_t m = q; m < q + 6; ++m) {
                        const float mu = std::round((tri[m].u - u0) / (u1 - u0)), mv = std::round((tri[m].v - v0) / (v1 - v0));
                        if (mu != std::round(nu) && mv == std::round(nv)) { ax = tri[m].x - v.x; ay = tri[m].y - v.y; }
                        if (mu == std::round(nu) && mv != std::round(nv)) { bx = tri[m].x - v.x; by = tri[m].y - v.y; }
                    }
                    const float du = ex > 0 ? fu : 1.0f - fu, dv = ey > 0 ? fv : 1.0f - fv;
                    v.x += ax * du + bx * dv;
                    v.y += ay * du + by * dv;
                    v.u = r.u0 + std::round(nu) * (r.u1 - r.u0);
                    v.v = r.v0 + std::round(nv) * (r.v1 - r.v0);
                    res.push_back(v);
                }
                if (atlas.round(PadButton(shoulder)))
                    keep_round(&res[res.size() - 6], atlas, r, atlas.ink(PadButton(shoulder), GlyphLayer::kBase), unit_aspect);
            }
            continue;
        }
        if ((hit->button == -1 || hit->button == -2) && atlas.device() == PromptDevice::kKeyboard) {
            // arrowkeys (2026-12-16): the keyboard's arrow keys as on a keyboard -- the inverted T, Up right above
            // Down, Left / Down / Right in one row -- each arm's quad moved to its key's square about the game's d-pad
            // centre (the arm's inner end); its corners keep their side (flips carry over), its colour stays the game's
            const bool vert = hit->button == -1;
            float inner = 0;
            int ni = 0;
            for (std::size_t k = q; k < q + 6; ++k) {
                const float along = vert ? (tri[k].v - v0) / (v1 - v0) : (tri[k].u - u0) / (u1 - u0);
                if (std::round(along) == 0) { inner += vert ? tri[k].y : tri[k].x; ++ni; }
            }
            if (!ni) return false;
            inner /= float(ni);
            const float kk = (vert ? (y1 - y0) * 16.0f / 14.9f : (x1 - x0)) * (2.0f / 3.0f);   // three keys as wide as the pad was
            float bx0, by0;
            if (vert) {
                const bool up = inner > 0.5f * (y0 + y1);
                bx0 = 0.5f * (x0 + x1) - 0.5f * kk;
                by0 = up ? inner - kk : inner;
            } else {
                const bool left = inner > 0.5f * (x0 + x1);
                bx0 = left ? inner - 1.5f * kk : inner + 0.5f * kk;
                by0 = 0.5f * (y0 + y1);
            }
            const PromptAtlas::Rect ar = atlas.dpad_arm(!vert);
            for (std::size_t k = q; k < q + 6; ++k) {
                HudVertex v = tri[k];
                const float nu = (v.u - u0) / (u1 - u0), nv = (v.v - v0) / (v1 - v0);
                if (std::fabs(nu - std::round(nu)) > 0.25f || std::fabs(nv - std::round(nv)) > 0.25f) return false;
                v.u = ar.u0 + std::round(nu) * (ar.u1 - ar.u0);
                v.v = ar.v0 + std::round(nv) * (ar.v1 - ar.v0);
                v.x = bx0 + std::round((v.x - x0) / std::max(1e-6f, x1 - x0)) * kk;
                v.y = by0 + std::round((v.y - y0) / std::max(1e-6f, y1 - y0)) * kk;
                res.push_back(v);
            }
            continue;
        }
        PromptAtlas::Rect r;
        if (hit->button == -1 || hit->button == -2) r = atlas.dpad_arm(hit->button == -2);
        else if (hit->button == -3) r = atlas.cell(PadButton(shoulder), (q / 6) % 2 == 0 ? GlyphLayer::kBase : GlyphLayer::kSymbol);
        else if (hit->button == int(PadButton::kCross) && hit->layer == GlyphLayer::kBase && atlas.icon(PadButton::kCross))
            r = atlas.cell(PadButton(rb), GlyphLayer::kBase);   // glyphs: Cross an icon (its base empty), this button drawn
        else r = atlas.cell(PadButton(hit->button), hit->layer);
        const float cx = 0.5f * (x0 + x1), cy = 0.5f * (y0 + y1);
        for (std::size_t k = q; k < q + 6; ++k) {
            HudVertex v = tri[k];
            // where the vertex is in its piece (0 or 1 each way: flips and mirrors carry over), into our cell
            const float nu = (v.u - u0) / (u1 - u0), nv = (v.v - v0) / (v1 - v0);
            if (std::fabs(nu - std::round(nu)) > 0.25f || std::fabs(nv - std::round(nv)) > 0.25f) return false;
            v.u = r.u0 + std::round(nu) * (r.u1 - r.u0);
            v.v = r.v0 + std::round(nv) * (r.v1 - r.v0);
            v.x = cx + (v.x - cx) * hit->grow;
            v.y = cy + (v.y - cy) * hit->grow;
            res.push_back(v);
        }
        const int kb = hit->button == -3 ? shoulder : hit->button;   // the button the cell shows (the arms: none)
        if (kb >= 0 && atlas.round(PadButton(kb))) keep_round(&res[res.size() - 6], atlas, r, atlas.ink(PadButton(kb), GlyphLayer::kBase), unit_aspect);
    }
    if (!any_icon && atlas.device() == PromptDevice::kPlayStation && !moved) return false;
    if (!any_icon && atlas.device() == PromptDevice::kPlayStationModern && !all_start && !moved) return false;
    out = std::move(res);
    return true;
}

// ---- the game's texts that name a button (the title's "Press START button to continue", 2026-11-10; inline1) ----

namespace {

struct QuadBox { float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f; };

QuadBox quad_box(const std::vector<HudVertex>& tri, std::size_t q) {
    QuadBox b;
    for (std::size_t k = q * 6; k < q * 6 + 6; ++k) {
        b.x0 = std::min(b.x0, tri[k].x); b.x1 = std::max(b.x1, tri[k].x);
        b.y0 = std::min(b.y0, tri[k].y); b.y1 = std::max(b.y1, tri[k].y);
    }
    return b;
}

// `b` follows `a` on its row: right of it, overlapping it vertically, nearer than two letter heights
bool same_row_after(const QuadBox& a, const QuadBox& b) {
    const float h = std::max(a.y1 - a.y0, b.y1 - b.y0);
    return b.x0 > a.x0 && b.y0 < a.y1 && a.y0 < b.y1 && b.x0 - a.x1 < 2.0f * h;
}

}  // namespace

std::u16string font_quad_chars(const HostFont& f, const HudTexture& t, const std::vector<HudVertex>& tri) {
    std::u16string out;
    if (tri.empty() || tri.size() % 6 != 0 || t.w <= 0 || t.h <= 0 || t.tw <= 0 || t.th <= 0) return out;
    const float nu = float(t.tw) / float(t.w), nv = float(t.th) / float(t.h);   // a record's uv -> a vertex's
    const float tol_u = 1.0f / float(t.w), tol_v = 1.0f / float(t.h);          // a texel
    out.reserve(tri.size() / 6);
    for (std::size_t q = 0; q < tri.size() / 6; ++q) {
        float u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f;
        for (std::size_t k = q * 6; k < q * 6 + 6; ++k) {
            u0 = std::min(u0, tri[k].u); u1 = std::max(u1, tri[k].u); v0 = std::min(v0, tri[k].v); v1 = std::max(v1, tri[k].v);
        }
        char16_t c = 0;
        float best = 1e30f;
        for (const HostFontGlyph& g : f.glyphs) {
            if (g.u < 0.0f || g.w <= 0.0f || g.h <= 0.0f) continue;   // a space: no quad [C RenderString]
            const float du0 = std::fabs(u0 - g.u * nu), du1 = std::fabs(u1 - (g.u + g.w) * nu);
            const float dv0 = std::fabs(v0 - g.v * nv), dv1 = std::fabs(v1 - (g.v + g.h) * nv);
            if (du0 > tol_u || du1 > tol_u || dv0 > tol_v || dv1 > tol_v) continue;
            const float e = du0 + du1 + dv0 + dv1;
            if (e < best) { best = e; c = char16_t(g.code); }
        }
        out.push_back(c);
    }
    return out;
}

const std::vector<InlineButtonLine>& inline_button_lines() {
    // inline1: {hash, letters, the button's words' first letter and count, the button} -- the words replaced in brackets
    static const std::vector<InlineButtonLine> k = {
        {0x1F9F84E2636AEC1FULL, 26, 5, 11, PadButton::kStart},   // US / EN 0: press [START button] to continue
        {0x37FC7867C5F928E1ULL, 27, 5, 11, PadButton::kStart},   // US 3075: press [START BUTTON] to start game
        {0x2D3F2A88E029DE9AULL, 40, 16, 11, PadButton::kR1},     // US / EN 2: when crashing hold [THE R1 BUTTON] for aftertouch
        {0xFE4BAB485CF843C0ULL, 20, 5, 8, PadButton::kR1},       // US / EN 164: press [R1 BUTTON] to boost
        {0xBD55CAB174AC11E5ULL, 37, 10, 13, PadButton::kStart},  // FR 0
        {0x2FA1B6A16A9B67B7ULL, 55, 21, 10, PadButton::kR1},     // FR 2
        {0xF740EE90627BDEADULL, 42, 10, 10, PadButton::kR1},     // FR 164
        {0x5F1A6588269FE1CBULL, 31, 13, 11, PadButton::kStart},  // GE 0
        {0x637ACC1453A44D3DULL, 44, 29, 8, PadButton::kR1},      // GE 2
        {0x3517D6001D589DECULL, 23, 8, 8, PadButton::kR1},       // GE 164
        {0xE7F6F404FE10723AULL, 24, 5, 5, PadButton::kStart},    // IT 0
        {0x9B1CE74A204F9C1FULL, 66, 29, 9, PadButton::kR1},      // IT 2
        {0x90C23397CFD1E1E6ULL, 30, 5, 9, PadButton::kR1},       // IT 164
        {0xF8279246891B6F27ULL, 23, 5, 5, PadButton::kStart},    // SP 0
        {0x68564755CD78FD29ULL, 49, 22, 9, PadButton::kR1},      // SP 2
        {0x86AD53F8B71734DFULL, 28, 5, 9, PadButton::kR1},       // SP 164
        {0xB941DE049ECB63CDULL, 33, 6, 13, PadButton::kStart},   // DU 0
        {0x94835589F43851AEULL, 46, 14, 10, PadButton::kR1},     // DU 2
        {0x46C63BCC376FB46FULL, 25, 6, 10, PadButton::kR1},      // DU 164
        {0x27544D466FB8C86BULL, 35, 7, 13, PadButton::kStart},   // SW 0
        {0x058AB2B6A4EB2CAAULL, 42, 7, 10, PadButton::kR1},      // SW 2
        {0x8E92D4F28AD6363DULL, 30, 16, 6, PadButton::kR1},      // SW 164 (its words name the Xbox's A: the boost is R1)
    };
    return k;
}

std::uint64_t inline_line_hash(std::u16string_view letters) {
    std::uint64_t h = 0;
    for (char16_t c : letters) h = h * 1000003ULL + std::uint64_t(c) + 1ULL;
    return h;
}

std::vector<TextLineMatch> find_inline_button_lines(const std::vector<HudVertex>& tri, std::u16string_view chars,
                                                    const std::vector<InlineButtonLine>& lines) {
    std::vector<TextLineMatch> found;
    const std::size_t nq = chars.size();
    if (lines.empty() || tri.size() % 6 != 0 || nq != tri.size() / 6) return found;
    // prefix hashes (inline_line_hash of chars[0, i)) and the powers: any window's hash in one step
    std::vector<std::uint64_t> pre(nq + 1, 0), pw(nq + 1, 1);
    for (std::size_t i = 0; i < nq; ++i) {
        pre[i + 1] = pre[i] * 1000003ULL + std::uint64_t(chars[i]) + 1ULL;
        pw[i + 1] = pw[i] * 1000003ULL;
    }
    // `b` starts the next row: below `a` (by half a letter at least) and left of where `a` ends
    const auto next_row = [](const QuadBox& a, const QuadBox& b) {
        const float h = std::max(a.y1 - a.y0, b.y1 - b.y0);
        return b.y0 >= a.y0 + 0.5f * h && b.x0 < a.x1 && b.y0 - a.y1 < 2.0f * h;
    };
    for (const InlineButtonLine& l : lines) {
        const std::size_t n = l.letters, w0 = l.span_first, wn = l.span_letters;
        if (n == 0 || n > nq || wn == 0 || w0 + wn > n) continue;
        for (std::size_t s = 0; s + n <= nq; ++s) {
            if (pre[s + n] - pre[s] * pw[n] != l.hash) continue;
            std::vector<QuadBox> b(n);
            for (std::size_t k = 0; k < n; ++k) b[k] = quad_box(tri, s + k);
            bool ok = true;
            std::vector<bool> breaks(n, false);   // breaks[k]: letter k + 1 starts a new row
            for (std::size_t k = 0; k + 1 < n && ok; ++k) {
                if (same_row_after(b[k], b[k + 1])) continue;
                breaks[k] = next_row(b[k], b[k + 1]) && !(k >= w0 && k + 1 < w0 + wn);   // (never inside the button's words)
                ok = breaks[k];
            }
            if (!ok) continue;
            // the whole line: no glyph of its first / last row joined on either end
            if (s > 0 && same_row_after(quad_box(tri, s - 1), b[0])) continue;
            if (s + n < nq && same_row_after(b[n - 1], quad_box(tri, s + n))) continue;
            std::size_t r0 = w0, r1 = w0 + wn;   // the words' row
            while (r0 > 0 && !breaks[r0 - 1]) --r0;
            while (r1 < n && !breaks[r1 - 1]) ++r1;
            TextLineMatch m;
            m.line_first = s;
            m.line_quads = n;
            m.word_first = s + w0;
            m.word_quads = wn;
            m.row_first = s + r0;
            m.row_quads = r1 - r0;
            m.button = l.button;
            found.push_back(m);
        }
    }
    return found;
}

bool inline_button_swap(const std::vector<HudVertex>& tri, std::u16string_view chars, const PromptAtlas& atlas, std::vector<HudVertex>& text,
                        std::vector<HudVertex>& glyph, const std::vector<InlineButtonLine>& lines) {
    if (atlas.width() <= 0) return false;
    const std::vector<TextLineMatch> m = find_inline_button_lines(tri, chars, lines);
    if (m.empty()) return false;
    std::vector<HudVertex> moved = tri;
    std::vector<bool> drop(tri.size() / 6, false);
    glyph.clear();
    for (const TextLineMatch& r : m) {
        const PadButton pb = r.button;
        const bool icon = atlas.icon(pb);
        float cw = 0, ch = 0;
        cell_units(pb, cw, ch);
        // the button's drawn part across its cell (base and symbol), 0..1: the words are laid out by it
        const PromptAtlas::Rect cell = atlas.cell(pb, GlyphLayer::kBase);
        const PromptAtlas::Rect ib = atlas.ink(pb, GlyphLayer::kBase), is = atlas.ink(pb, GlyphLayer::kSymbol);
        const PromptAtlas::Rect cs = atlas.cell(pb, GlyphLayer::kSymbol);
        const float cu = cell.u1 - cell.u0, su = cs.u1 - cs.u0;
        const float f0 = cu > 0 && su > 0 ? std::clamp(std::min((ib.u0 - cell.u0) / cu, (is.u0 - cs.u0) / su), 0.0f, 1.0f) : 0.0f;
        const float f1 = cu > 0 && su > 0 ? std::clamp(std::max((ib.u1 - cell.u0) / cu, (is.u1 - cs.u0) / su), f0, 1.0f) : 1.0f;
        // the words' box: left / right of their letters, top of the tallest, the bottom most of them sit on (a
        // descender -- the p of "knappen" -- does not lower the button)
        QuadBox w;
        std::vector<float> bottoms;
        for (std::size_t q = r.word_first; q < r.word_first + r.word_quads; ++q) {
            const QuadBox b = quad_box(tri, q);
            w.x0 = std::min(w.x0, b.x0); w.x1 = std::max(w.x1, b.x1); w.y0 = std::min(w.y0, b.y0);
            bottoms.push_back(b.y1);
            drop[q] = true;
        }
        std::nth_element(bottoms.begin(), bottoms.begin() + std::ptrdiff_t(bottoms.size() / 2), bottoms.end());
        w.y1 = bottoms[bottoms.size() / 2];
        // glyphs: the icon at the face height (whole pixels) unless the words are far from that size; all of it drawn
        const PromptAtlas::Icon& ic = atlas.icon_cell(pb);
        const float ppy = atlas.px_per_unit(), ppx = ppy * 448.0f / 480.0f;
        const float isc = icon ? icon_scale((w.y1 - w.y0) * kTitleGlyphScale * ppy, float(ic.h)) : 1.0f;
        const float gh = icon ? std::round(float(ic.h) * isc) / ppy : (w.y1 - w.y0) * kTitleGlyphScale;
        const float gw = icon ? std::round(float(ic.w) * isc) / ppx : gh * cw / ch, vw = icon ? gw : gw * (f1 - f0);
        const float half = 0.5f * (vw - (w.x1 - w.x0));   // each side of the words moves out by this (in, when < 0)
        for (std::size_t q = r.row_first; q < r.row_first + r.row_quads; ++q) {
            if (drop[q]) continue;
            const float dx = q < r.word_first ? -half : half;
            for (std::size_t k = q * 6; k < q * 6 + 6; ++k) moved[k].x += dx;
        }
        // the drawn part centred on the words
        const float cx = 0.5f * (w.x0 + w.x1) + (0.5f - 0.5f * (f0 + f1)) * gw, cy = 0.5f * (w.y0 + w.y1);
        const HudVertex& like = tri[r.word_first * 6];   // the words' colour (it fades / pulses with the line) and depth
        if (icon) {
            HudVertex src[6];
            const float xs[4] = {cx - 0.5f * gw, cx + 0.5f * gw, cx + 0.5f * gw, cx - 0.5f * gw}, ys[4] = {cy - 0.5f * gh, cy - 0.5f * gh, cy + 0.5f * gh, cy + 0.5f * gh};
            int k = 0;
            for (int c : {0, 1, 2, 0, 2, 3}) { src[k] = like; src[k].x = xs[c]; src[k].y = ys[c]; ++k; }
            place_icon(src, glyph, ic, cx, cy, isc, ppx, ppy);
            continue;
        }
        for (GlyphLayer layer : {GlyphLayer::kBase, GlyphLayer::kSymbol}) {
            const PromptAtlas::Rect c = atlas.cell(pb, layer);
            const float xs[4] = {cx - 0.5f * gw, cx + 0.5f * gw, cx + 0.5f * gw, cx - 0.5f * gw};
            const float ys[4] = {cy - 0.5f * gh, cy - 0.5f * gh, cy + 0.5f * gh, cy + 0.5f * gh};
            const float us[4] = {c.u0, c.u1, c.u1, c.u0}, vs[4] = {c.v0, c.v0, c.v1, c.v1};
            for (int k : {0, 1, 2, 0, 2, 3}) {
                HudVertex v = like;
                v.x = xs[k]; v.y = ys[k]; v.u = us[k]; v.v = vs[k];
                glyph.push_back(v);
            }
        }
    }
    text.clear();
    for (std::size_t q = 0; q < drop.size(); ++q)
        if (!drop[q]) text.insert(text.end(), moved.begin() + std::ptrdiff_t(q * 6), moved.begin() + std::ptrdiff_t(q * 6 + 6));
    return true;
}

bool series_glyphs(const std::vector<const std::vector<HudVertex>*>& arrows, const PromptAtlas& atlas,
                   std::vector<std::vector<HudVertex>>& out) {
    out.assign(arrows.size(), {});
    if (atlas.width() <= 0) return false;
    struct Q { std::size_t draw, quad; QuadBox b; };
    std::vector<Q> qs;
    for (std::size_t d = 0; d < arrows.size(); ++d)
        if (arrows[d])
            for (std::size_t q = 0; q < arrows[d]->size() / 6; ++q) qs.push_back({d, q, quad_box(*arrows[d], q)});
    const Q* best[2] = {nullptr, nullptr};
    float best_y = 1e30f;
    for (const Q& a : qs)
        for (const Q& b : qs) {
            const float ha = a.b.y1 - a.b.y0, hb = b.b.y1 - b.b.y0, wa = a.b.x1 - a.b.x0, wb = b.b.x1 - b.b.x0;
            const float cya = 0.5f * (a.b.y0 + a.b.y1), cyb = 0.5f * (b.b.y0 + b.b.y1);
            if (!(ha > 0 && hb > 0 && wa > 0 && wb > 0) || std::fabs(cya - cyb) > 2.0f || std::fabs(ha - hb) > 2.0f) continue;
            if (!(b.b.x0 - a.b.x1 > std::max(wa, wb))) continue;   // a left of b, the name between them
            if (cya < best_y) { best_y = cya; best[0] = &a; best[1] = &b; }
        }
    if (!best[0]) return false;
    float cw = 0, ch = 0;
    cell_units(PadButton::kL1, cw, ch);
    const float gh = kSeriesGlyphH, gw = gh * cw / ch;
    for (int side = 0; side < 2; ++side) {
        const Q& a = *best[side];
        const PadButton pb = side ? PadButton::kR1 : PadButton::kL1;
        const float cy = 0.5f * (a.b.y0 + a.b.y1);
        const float x0 = side ? a.b.x1 + kSeriesGlyphGap : a.b.x0 - kSeriesGlyphGap - gw;
        HudVertex like = (*arrows[a.draw])[a.quad * 6];   // its depth and alpha (the page's fade); white
        like.rgba[0] = like.rgba[1] = like.rgba[2] = 0x80;
        std::vector<HudVertex>& g = out[a.draw];
        if (const PromptAtlas::Icon& ic = atlas.series_icon(side != 0); ic.ok()) {   // glyphs: the set's icon, whole pixels
            const float ppy = atlas.px_per_unit(), ppx = ppy * 448.0f / 480.0f, iw = float(ic.w) / ppx, ih = float(ic.h) / ppy;
            const float ix0 = side ? a.b.x1 + kSeriesGlyphGap : a.b.x0 - kSeriesGlyphGap - iw;
            HudVertex src[6];
            const float xs[4] = {ix0, ix0 + iw, ix0 + iw, ix0}, ys[4] = {cy - 0.5f * ih, cy - 0.5f * ih, cy + 0.5f * ih, cy + 0.5f * ih};
            int k = 0;
            for (int c : {0, 1, 2, 0, 2, 3}) { src[k] = like; src[k].x = xs[c]; src[k].y = ys[c]; ++k; }
            place_icon(src, g, ic, ix0 + 0.5f * iw, cy, 1.0f, ppx, ppy);
            continue;
        }
        for (GlyphLayer l : {GlyphLayer::kBase, GlyphLayer::kSymbol}) {
            const PromptAtlas::Rect c = atlas.cell(pb, l);
            const float xs[4] = {x0, x0 + gw, x0 + gw, x0};
            const float ys[4] = {cy - 0.5f * gh, cy - 0.5f * gh, cy + 0.5f * gh, cy + 0.5f * gh};
            const float us[4] = {c.u0, c.u1, c.u1, c.u0}, vs[4] = {c.v0, c.v0, c.v1, c.v1};
            for (int k : {0, 1, 2, 0, 2, 3}) {
                HudVertex v = like;
                v.x = xs[k]; v.y = ys[k]; v.u = us[k]; v.v = vs[k];
                g.push_back(v);
            }
        }
    }
    return true;
}

}  // namespace b3replay
