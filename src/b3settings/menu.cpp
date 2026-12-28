// src/b3settings/menu.cpp -- the PC SETTINGS page's menu model (include/b3settings/page.h class Menu), written from
// docs/specs/settings-page.md: one poll of input -> edits (§2), the page as UI items in the game's
// 640 x 448 menu picture (§3). Time comes only from Input::seconds, so a replay draws the same page.
#include "b3settings/page.h"
#include "b3settings/frame.h"
#include "b3settings/line_break.h"
#include "b3settings/title_lines.h"   // onlscreens: a card title in two lines (menu_screens_a.h)   // jpui

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <set>

namespace b3settings {

namespace {
// §8 stage 2: the code keypad in style C -- its keys' places (640 x 448), shared by the drawing and the mouse: full rows
// of `cols` keys from x 120 to 520, the last row's keys wider
void keypad_c_cell(std::size_t i, std::size_t n, std::size_t cols, float* x, float* y, float* w, float* h) {
    const float KX0 = 120, KX1 = 520, top = 156, kh = 28, gap = 4;
    const std::size_t full = n / cols, tail = n % cols, r = i / cols, c = i % cols, w_n = r < full ? cols : tail;
    *w = (KX1 - KX0 - gap * float(w_n - 1)) / float(w_n);
    *x = KX0 + float(c) * (*w + gap);
    *y = top + float(r) * (kh + gap);
    *h = kh;
}

// ---- the hold repeat (§2.3)
constexpr float kRepeatDelay = 0.35f, kRepeatInterval = 0.07f;
constexpr float kFastAfter = 1.5f, kFasterAfter = 3.0f;   // devnav1: up / down held: x2 from 1.5 s, ~60 rows a second from 3 s
constexpr float kFastestInterval = 0.016f;                // (every poll at 60 Hz, every other at 120 Hz)

// ---- the page's geometry, picture units (shared by the pointer rules and the items)
constexpr float kPictureW = 640.0f, kPictureH = 448.0f;
constexpr float kFrameX0 = 32.0f, kFrameX1 = 608.0f;      // the page's panels
constexpr float kTitleY = 14.0f, kTitleH = 30.0f;
constexpr float kTabY = 56.0f, kTabH = 24.0f;
constexpr float kPromptW = 38.0f;                         // the L1 / R1 prompts left and right of the tab slots
constexpr float kTabX0 = kFrameX0 + kPromptW + 8.0f, kTabX1 = kFrameX1 - kPromptW - 8.0f;
constexpr float kListY = 92.0f, kRowH = 24.0f;
constexpr std::size_t kVisible = 10;                      // rows in the window
constexpr float kListX0 = 40.0f, kListX1 = 584.0f;        // a row's box (the scroll bar right of it)
constexpr float kLabelX = 58.0f;
constexpr float kCtrlX0 = 312.0f, kCtrlX1 = 572.0f;       // a row's control
constexpr float kArrowW = 20.0f;                          // an arrow's hit box (the arrow drawn inside it)
constexpr float kBarX0 = kCtrlX0 + kArrowW + 4.0f, kBarX1 = kCtrlX1 - kArrowW - 4.0f;
constexpr float kScrollX = 590.0f, kScrollW = 14.0f;      // the scroll bar: arrows at both ends
constexpr float kDescY = kListY + kRowH * float(kVisible) + 10.0f, kDescH = 52.0f;
constexpr float kFooterY = kDescY + kDescH + 10.0f, kFooterH = 22.0f;
constexpr float kToggleW = 40.0f, kButtonW = 128.0f;
constexpr float kSwatchW = 22.0f;                         // padpaint: a row's colour swatch

struct Box {
    float x = 0, y = 0, w = 0, h = 0;
    bool in(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};
Box tab_box(std::size_t k, std::size_t n, const std::vector<float>& edges) {
    if (edges.size() == n + 1 && k < n) return {edges[k], kTabY, edges[k + 1] - edges[k], kTabH};   // settingsui
    const float w = (kTabX1 - kTabX0) / float(std::max<std::size_t>(n, 1));
    return {kTabX0 + w * float(k), kTabY, w, kTabH};
}
// settingsui: the tabs' edges for their labels' widths: each label and its margin, and what is left over shared out
// equally; when they need more than the bar, the labels' parts shrink in proportion (the text then shrinks to fit,
// to 75 % at the least: measured with the game's font, nine tabs keep German and French above that)
std::vector<float> tab_edges(const std::vector<float>& label_w) {
    const std::size_t n = label_w.size();
    std::vector<float> e{kTabX0};
    if (n == 0) return e;
    constexpr float kMargin = 12.0f;
    float need = 0;
    for (float w : label_w) need += w;
    const float room = kTabX1 - kTabX0, spare = room - need - kMargin * float(n);
    const float k = spare >= 0 || need <= 0 ? 1.0f : std::max(0.0f, room - kMargin * float(n)) / need;
    const float extra = spare > 0 ? spare / float(n) : 0.0f;
    for (float w : label_w) e.push_back(e.back() + w * k + kMargin + extra);
    e.back() = kTabX1;   // (rounding)
    return e;
}
Box prompt_box(bool right) { return {right ? kTabX1 + 8.0f : kFrameX0, kTabY, kPromptW, kTabH}; }
Box row_box(std::size_t slot) { return {kListX0, kListY + kRowH * float(slot), kListX1 - kListX0, kRowH}; }
Box scroll_up_box() { return {kScrollX, kListY, kScrollW, 18.0f}; }
Box scroll_down_box() { return {kScrollX, kListY + kRowH * float(kVisible) - 18.0f, kScrollW, 18.0f}; }
Box arrow_box(float y, bool right) { return {right ? kCtrlX1 - kArrowW : kCtrlX0, y, kArrowW, kRowH}; }
Box toggle_box(float y) { return {kCtrlX1 - kToggleW, y + 5.0f, kToggleW, kRowH - 10.0f}; }
Box button_box(float y) { return {kCtrlX1 - kButtonW, y + 3.0f, kButtonW, kRowH - 6.0f}; }

std::size_t value_count(const Row& r) {
    switch (r.kind) {
    case RowKind::kToggle: return 2;
    case RowKind::kChoice: return r.values.size();
    case RowKind::kSlider: return r.levels;
    default: return 0;
    }
}

}  // namespace

// ---- input (§2)

bool Menu::Repeat::step(bool now, float seconds, bool block, bool fast) {
    fresh = false;
    if (!now) {
        held = blocked = false;
        return false;
    }
    if (block) blocked = true;   // a popup: this press never acts, not even when the popup has gone
    if (blocked) {
        held = true;
        return false;
    }
    if (!held) {   // the press acts at once
        held = true;
        time = 0;
        next = kRepeatDelay;
        fresh = true;
        return true;
    }
    time += seconds;
    if (time < next) return false;
    // devnav1: a long list (DEVELOPER: ~1,100 rows in a race) goes faster the longer the key is held
    const float interval = !fast || time < kFastAfter ? kRepeatInterval : time < kFasterAfter ? 0.5f * kRepeatInterval : kFastestInterval;
    next = std::max(next + interval, time);   // at most one step per poll, no backlog after a long poll
    return true;
}

// promptstyle: a prompt's word in sentence case ("CLOSE AND SAVE" -> "Close and save"; UTF-8: the Latin-1 capitals
// lowered too, "DÉPLACER" -> "Déplacer"), as the game's prompt bar writes its words
std::string sentence_case(const std::string& s) {
    std::string o = s;
    bool first = true;
    for (std::size_t i = 0; i < o.size(); ++i) {
        unsigned char ch = static_cast<unsigned char>(o[i]);
        if (ch == 0xC3 && i + 1 < o.size()) {   // a Latin-1 letter (U+00C0..U+00DE capitals, not the multiplication sign)
            unsigned char& n = reinterpret_cast<unsigned char&>(o[i + 1]);
            if (!first && n >= 0x80 && n <= 0x9E && n != 0x97) n = static_cast<unsigned char>(n + 0x20);
            first = false;
            ++i;
            continue;
        }
        if (std::isalpha(ch)) {
            if (!first) o[i] = static_cast<char>(std::tolower(ch));
            first = false;
        }
    }
    return o;
}

float fallback_measure(std::string_view text, float height, std::uint8_t flags) {
    if (flags & kGlyph) {   // settingsui: a button glyph: the shoulders and Start / Select wider than a face button
        if (text == "l1" || text == "r1" || text == "l2" || text == "r2") return height * 1.6f;
        if (text == "start" || text == "select") return height * 1.5f;
        if (text == "dpad-ud" || text == "dpad-lr" || text == "dpad-l" || text == "dpad-r") return height;
        if (text == "mouse-l" || text == "mouse-r" || text == "mouse-wheel") return height * 0.62f;
        return height;
    }
    float em = 0;
    for (unsigned char c : text) {
        if (c == ' ') em += 0.34f;
        else if (c == 'I' || c == 'i' || c == 'l' || c == 'j' || c == '1' || c == '!' || c == '|' || c == '.' || c == ',' ||
                 c == ':' || c == ';' || c == '\'' || c == '(' || c == ')')
            em += 0.32f;
        else if (c == 'M' || c == 'W' || c == 'm' || c == 'w' || c == '%') em += 0.86f;
        else if (c >= 'a' && c <= 'z') em += 0.54f;
        else em += 0.64f;
    }
    const float w = em * height;
    return (flags & kTextSizeMask) == kItalic ? w * kItalicWidth : w;
}

void Menu::set_view(float aspect, bool wide, bool song, float sx0, float sy0, float sx1, float sy1, bool song_text) {
    song_text_ = song_text;
    view_aspect_ = aspect > 0 ? aspect : 4.0f / 3.0f;
    view_wide_ = wide;
    if (!song) { song_shown_ = false; return; }
    song_drawn_[0] = sx0; song_drawn_[1] = sy0; song_drawn_[2] = sx1; song_drawn_[3] = sy1;
    const frame::Corner c = frame::song_corner(view_aspect_, view_wide_);
    const float b[4] = {std::min(c.x0, sx0), std::min(c.y0, sy0), std::max(c.x1, sx1), std::max(c.y1, sy1)};
    if (!song_shown_) std::copy(std::begin(b), std::end(b), song_box_);
    else {   // (held as the widest seen while it stays up)
        song_box_[0] = std::min(song_box_[0], b[0]); song_box_[1] = std::min(song_box_[1], b[1]);
        song_box_[2] = std::max(song_box_[2], b[2]); song_box_[3] = std::max(song_box_[3], b[3]);
    }
    song_shown_ = true;
}

void Menu::set_clock(float seconds) { clock_ = std::fmod(std::max(seconds, 0.0f), 3600.0f); }

void Menu::hold_until_released() {
    was_confirm_ = was_back_ = was_previous_ = was_next_ = was_reset_ = true;
    was_options_ = was_extra_ = was_tab_prev_ = was_tab_next_ = true;
    for (Repeat* r : {&up_, &down_, &left_, &right_, &section_up_, &section_down_}) r->blocked = true;
    dragging_ = false;
}

void Menu::open(std::size_t tab) {
    tab_ = tab;
    focus_ = scroll_ = 0;
    focus_id_ = 0;
    focus_known_ = false;
    memory_.clear();
    remembered_.clear();
    tab_labels_.clear();
    // a button held as the page opens (the press that opened it) acts only after it is released
    was_confirm_ = was_back_ = was_previous_ = was_next_ = was_reset_ = true;
    was_options_ = was_extra_ = was_tab_prev_ = was_tab_next_ = true;
    up_ = down_ = left_ = right_ = section_up_ = section_down_ = Repeat{};
    dragging_ = false;
    drag_id_ = 0;
    open_time_ = tab_time_ = clock_ = 0;
    tab_from_ = 0;
}

const std::vector<Row>* Menu::tab_rows() const {
    return tab_ < content_.tabs.size() ? &content_.tabs[tab_].rows : nullptr;
}

std::size_t Menu::first_selectable() const {
    const std::vector<Row>* rows = tab_rows();
    if (!rows) return 0;
    for (std::size_t i = 0; i < rows->size(); ++i)
        if ((*rows)[i].kind != RowKind::kSection) return i;
    return rows->size();
}

void Menu::focus_row(std::size_t index, bool header) {
    const std::vector<Row>* rows = tab_rows();
    if (!rows || index >= rows->size()) {
        focus_ = 0;
        focus_known_ = false;
        return;
    }
    if (dragging_ && (*rows)[index].id != drag_id_) dragging_ = false;
    focus_ = index;
    focus_id_ = (*rows)[index].id;
    focus_known_ = true;
    show_focus(header);
}

// The window of rows keeps the focused row inside; with `header`, its section header just above it is shown too.
void Menu::show_focus(bool header) {
    const std::vector<Row>* rows = tab_rows();
    const std::size_t n = rows ? rows->size() : 0;
    if (n <= kVisible) {
        scroll_ = 0;
        return;
    }
    if (focus_ < scroll_) scroll_ = focus_;
    if (focus_ >= scroll_ + kVisible) scroll_ = focus_ + 1 - kVisible;
    if (header && focus_ > 0 && focus_ - 1 < scroll_ && (*rows)[focus_ - 1].kind == RowKind::kSection) scroll_ = focus_ - 1;
    scroll_ = std::min(scroll_, n - kVisible);
}

void Menu::switch_tab(std::size_t to) {
    if (to >= content_.tabs.size() || to == tab_) return;
    if (memory_.size() < content_.tabs.size()) {
        memory_.resize(content_.tabs.size(), 0);
        remembered_.resize(content_.tabs.size(), false);
    }
    if (tab_ < memory_.size() && focus_known_) {
        memory_[tab_] = focus_id_;
        remembered_[tab_] = true;
    }
    tab_from_ = to > tab_ ? 1 : -1;
    tab_ = to;
    dragging_ = false;
    tab_time_ = 0;
    scroll_ = 0;
    const std::vector<Row>& rows = content_.tabs[tab_].rows;
    std::size_t index = first_selectable();
    if (remembered_[tab_])
        for (std::size_t i = 0; i < rows.size(); ++i)
            if (rows[i].id == memory_[tab_] && rows[i].kind != RowKind::kSection) index = i;
    focus_row(index, true);
}

// devnav1: PageDown: the first selectable row after the next section heading (none after: the last row); PageUp: the
// first row of the focused row's section, or of the section before when already there (none before: the first row).
// A tab without sections moves by a window of rows.
void Menu::section_step(int direction) {
    const std::vector<Row>* rows = tab_rows();
    if (!rows || rows->empty() || !focus_known_) return;
    const std::vector<Row>& r = *rows;
    const std::size_t n = r.size();
    const auto selectable_from = [&](std::size_t i, int dir) {   // the first selectable row from i going dir; n: none
        for (long k = long(i); k >= 0 && k < long(n); k += dir)
            if (r[std::size_t(k)].kind != RowKind::kSection) return std::size_t(k);
        return n;
    };
    bool sections = false;
    for (const Row& x : r) sections = sections || x.kind == RowKind::kSection;
    std::size_t to = n;
    if (!sections) {
        const long t = std::clamp(long(focus_) + direction * long(kVisible), 0L, long(n) - 1);
        to = selectable_from(std::size_t(t), direction > 0 ? -1 : 1);
    } else if (direction > 0) {
        for (std::size_t i = focus_ + 1; i < n && to == n; ++i)
            if (r[i].kind == RowKind::kSection) to = selectable_from(i, 1);
        if (to == n) to = selectable_from(n - 1, -1);
    } else {
        std::size_t start = focus_;   // the first selectable row of the focused row's section
        while (start > 0 && r[start - 1].kind != RowKind::kSection) --start;
        start = selectable_from(start, 1);
        if (start < focus_) to = start;
        else {   // already at it: the first selectable row of the section before (the rows above this one's heading)
            std::size_t head = focus_;
            while (head > 0 && r[head].kind != RowKind::kSection) --head;   // this section's heading (0: none)
            std::size_t prev = head;
            while (prev > 0 && r[prev - 1].kind != RowKind::kSection) --prev;
            if (head > 0 && r[head].kind == RowKind::kSection) to = selectable_from(prev, 1);
            if (to >= head) to = n;
        }
        if (to == n) to = selectable_from(0, 1);
    }
    if (to < n && to != focus_) focus_row(to, true);
}

// The wheel and the scroll arrows: the window moves, the focus stays inside it.
void Menu::scroll(int by) {
    const std::vector<Row>* rows = tab_rows();
    const std::size_t n = rows ? rows->size() : 0;
    if (n <= kVisible || by == 0) return;
    const long top = std::clamp(long(scroll_) + by, 0L, long(n - kVisible));
    scroll_ = std::size_t(top);
    const std::size_t end = scroll_ + kVisible;
    if (focus_ >= scroll_ && focus_ < end) return;
    std::size_t pick = n;
    if (focus_ < scroll_) {
        for (std::size_t i = scroll_; i < end && pick == n; ++i)
            if ((*rows)[i].kind != RowKind::kSection) pick = i;
    } else {
        for (std::size_t i = end; i-- > scroll_ && pick == n;)
            if ((*rows)[i].kind != RowKind::kSection) pick = i;
    }
    if (pick == n) return;   // only section rows in view: the focus stays (and is out of view until the next move)
    if (dragging_) dragging_ = false;
    focus_ = pick;
    focus_id_ = (*rows)[pick].id;
}

// An edit of the focused row to `value` (only a change within range is an edit). The copy of the content takes it at
// once, so the rest of the poll and the items see it; the caller applies the edit to the settings.
void Menu::set_value(std::size_t value, Frame& out) {
    if (tab_ >= content_.tabs.size() || focus_ >= content_.tabs[tab_].rows.size()) return;
    Row& r = content_.tabs[tab_].rows[focus_];
    if (r.disabled || value >= value_count(r) || value == r.value) return;
    r.value = value;
    out.edits.push_back(Edit{r.id, value, 0, false});
}

void Menu::change(int direction, Frame& out) {
    if (tab_ >= content_.tabs.size() || focus_ >= content_.tabs[tab_].rows.size()) return;
    const Row& r = content_.tabs[tab_].rows[focus_];
    if (r.disabled || r.kind == RowKind::kSection) return;
    if (r.kind == RowKind::kAction) {
        out.edits.push_back(Edit{r.id, 0, direction, true});
        return;
    }
    if (direction < 0 && r.value == 0) return;
    const std::size_t before = out.edits.size();
    set_value(direction < 0 ? r.value - 1 : r.value + 1, out);
    if (out.edits.size() > before) out.edits.back().direction = direction;
}

// CREATE GAME's form: a choice row's pitch in a card of height `card_h` -- 28 while the rows and the button fit under each
// other, else as much as fits (panel_items draws with it, handle_pointer finds the row under the mouse with it)
static float form_pitch(const std::vector<Row>& rows, float card_h) {
    std::size_t nv = 0;
    bool action = false;
    for (std::size_t i = 0; i < rows.size() && i < 10; ++i) {
        if (rows[i].kind == RowKind::kAction) action = true;
        else ++nv;
    }
    const float room = card_h - 30 - 4 - (action ? 24 + 6 + 6 + 4 : 0);
    return nv ? std::min(28.0f, room / float(nv)) : 28.0f;
}

void Menu::activate(Frame& out) {
    if (tab_ >= content_.tabs.size() || focus_ >= content_.tabs[tab_].rows.size()) return;
    const Row& r = content_.tabs[tab_].rows[focus_];
    if (r.disabled) return;
    if (r.kind == RowKind::kAction) out.edits.push_back(Edit{r.id, 0, 0, true});
    else if (r.kind == RowKind::kToggle) set_value(r.value ? 0 : 1, out);
}

void Menu::handle_pointer(const Input& in, Frame& out) {
    const bool click = in.click;
    if (!in.pointer) {
        dragging_ = false;
        return;
    }
    const float px = (*in.pointer)[0], py = (*in.pointer)[1];
    const std::vector<Row>* rows = tab_rows();
    const std::size_t n = rows ? rows->size() : 0;
    if (panel_pointer_ && content_.screen && rows) {   // online redesign: a screen's rows (panel_items' geometry): hover focuses, a click acts
        if (!click && !in.pointer_moved) return;
        const float LX0 = 18, LX1 = 318, Y0 = 84, rh = 40, gap = 4;
        if (click && py >= 400 && py < 436) {   // (the key strip: a key's glyph does what its button does)
            for (const KeyHit& k : key_hits_) {
                if (px < k.x0 || px >= k.x1) continue;
                if (k.glyph == "cross") activate(out);
                else if (k.glyph == "triangle") out.close = true;
                else if (k.glyph == "circle") out.options = true;
                else if (k.glyph == "square") out.extra = true;
                else if (k.glyph == "r1") out.tab_next = true;
                else if (k.glyph == "l1") out.tab_prev = true;
                return;
            }
            return;
        }
        if (content_.wide && content_.style == 'C') {   // (FIND GAMES in C, as panel_items lays it: its tabs, its eight rows)
            if (click && py >= 78 && py < 102)
                for (std::size_t k = 0; k < c_tabs_.size(); ++k) {
                    if (px < c_tabs_[k].first - 6 || px >= c_tabs_[k].second + 6) continue;
                    if (k > content_.screen_tab) out.tab_next = true;
                    else if (k < content_.screen_tab) out.tab_prev = true;
                    return;
                }
            const std::size_t shown = std::min<std::size_t>(n, 8);
            const std::size_t first = focus_ >= shown && shown ? focus_ - shown + 1 : 0;
            for (std::size_t k = 0; k < shown && first + k < n; ++k) {
                const float y = 128 + float(k) * 24;
                if (px < 52 || px >= 588 || py < y || py >= y + 22) continue;
                if (first + k != focus_) focus_row(first + k, false);
                if (click) activate(out);
                return;
            }
            return;
        }
        if (content_.wide) {   // (FIND GAMES, as panel_items lays it: its tabs, its rows -- hover focuses, a click acts)
            const float WX0 = 18, WX1 = 622;
            if (click && py >= Y0 + 30 && py < Y0 + 48) {
                for (std::size_t k = 0; k < content_.screen_tabs.size(); ++k) {
                    const float tx0 = WX0 + 12 + 128.0f * float(k);
                    if (px < tx0 || px >= tx0 + 122) continue;
                    if (k > content_.screen_tab) out.tab_next = true;
                    else if (k < content_.screen_tab) out.tab_prev = true;
                    return;
                }
            }
            const std::size_t shown = std::min<std::size_t>(n, 8);
            const std::size_t first = focus_ >= shown ? focus_ - shown + 1 : 0;
            for (std::size_t k = 0; k < shown && first + k < n; ++k) {
                const float y = Y0 + 70 + float(k) * 24;
                if (px < WX0 + 4 || px >= WX1 - 4 || py < y || py >= y + 22) continue;
                if (first + k != focus_) focus_row(first + k, false);
                if (click) activate(out);
                return;
            }
            return;
        }
        if (content_.form) {   // (CREATE GAME's form, as panel_items lays it: a value's arrows step it, the button acts)
            const float FX0 = 18, FX1 = 352, rh2 = 24, gap2 = 4, rowh = rows ? form_pitch(*rows, 300) - gap2 : rh2;
            float y = Y0 + 30;
            for (std::size_t i = 0; i < n && i < 10; ++i) {
                const bool act = (*rows)[i].kind == RowKind::kAction;
                if (act) y += 6;
                const float h = act ? rh2 + 6 : rowh;
                if (px >= FX0 + 4 && px < FX1 - 4 && py >= y && py < y + h) {
                    if (i != focus_) focus_row(i, false);
                    if (click) {
                        const float cx0 = FX0 + 150;   // (the value's arrows: panel_items' cx0 / cx1; the label only focuses)
                        if (act) activate(out);
                        else if (px >= cx0 - 4 && px < cx0 + 16) change(-1, out);
                        else if (px >= cx0 + 16) change(+1, out);
                    }
                    return;
                }
                y += h + gap2;
            }
            return;
        }
        if (content_.style == 'C' && !content_.room) {   // (the hub in style C, as panel_items lays it: a row every 30 from 117, x 88 to the globe)
            for (std::size_t i = 0; i < n; ++i) {
                const float y = 117.0f + 30.0f * float(i);
                if (px < 70 || px >= 320 || py < y || py >= y + 30) continue;
                if (i != focus_) focus_row(i, false);
                if (click) activate(out);
                return;
            }
            return;
        }
        for (std::size_t i = 0; i < n && i < 6; ++i) {
            const float y = Y0 + 28 + float(i) * (rh + gap);
            if (px < LX0 + 4 || px >= LX1 - 4 || py < y || py >= y + rh) continue;
            if (i != focus_) focus_row(i, false);
            if (click) activate(out);
            return;
        }
        float cy = Y0;   // (the card holding the rows past six: its place as panel_items lays the cards)
        for (const Content::ScreenCard& c : content_.cards) {
            float h = 26 + 8;
            for (const Content::ScreenLine& l : c.lines) h += l.kind == 'd' ? 26 : l.kind == 'n' ? 14 : 20;
            const std::size_t card_rows = c.rows && n > 6 ? std::min<std::size_t>(n - 6, 6) : 0;
            h += 26.0f * float(card_rows);
            for (std::size_t k = 0; k < card_rows; ++k) {
                const float y = cy + 30 - 4 + 26.0f * float(k);
                if (px < 344 || px >= 618 || py < y || py >= y + 22) continue;
                if (6 + k != focus_) focus_row(6 + k, false);
                if (click) activate(out);
                return;
            }
            cy += h + 14;
        }
        return;
    }
    if (panel_pointer_ && content_.grid_cols && rows) {   // a keypad: the key under the pointer focused, a click types it
        if (!click && !in.pointer_moved) return;
        if (content_.style == 'C') {   // (§8 stage 2: the keypad in C, as panel_items lays it)
            if (click && py >= 400 && py < 436) {   // (its key strip: Done, Delete, Back)
                for (const KeyHit& k : key_hits_) {
                    if (px < k.x0 || px >= k.x1) continue;
                    if (k.glyph == "start") out.edits.push_back(Edit{kGridDone, 0, 0, true});
                    else if (k.glyph == "square") out.edits.push_back(Edit{kGridDelete, 0, 0, true});
                    else if (k.glyph == "triangle") out.close = true;
                    return;
                }
                return;
            }
            for (std::size_t i = 0; i < n; ++i) {
                float x, y, kw, kh;
                keypad_c_cell(i, n, content_.grid_cols, &x, &y, &kw, &kh);
                if (px < x || px >= x + kw || py < y || py >= y + kh) continue;
                if (i != focus_) focus_row(i, false);
                if (click) activate(out);
                return;
            }
            return;
        }
        const std::size_t cols = content_.grid_cols, full = n / cols, tail = n % cols;
        const float KX0 = 150, KX1 = 490, keys_y = 84 + 26 + 40, kh = 22, gap = 3;
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t r = i / cols, c = i % cols, w_n = r < full ? cols : tail;
            const float kw = (KX1 - KX0 - 20 - gap * float(w_n - 1)) / float(w_n);
            const float x = KX0 + 10 + float(c) * (kw + gap), y = keys_y + float(r) * (kh + gap);
            if (px < x || px >= x + kw || py < y || py >= y + kh) continue;
            if (i != focus_) focus_row(i, false);
            if (click) activate(out);
            return;
        }
        return;
    }
    if (panel_pointer_) {   // nextstart: the rows of panel_items (focus under the pointer, a click on an action row acts)
        const float list_y = kPanelY0 + 32;
        if (!rows || (!click && !in.pointer_moved) || py < list_y || px < kPanelX0 || px >= kPanelX1) return;
        const std::size_t slot = std::size_t((py - list_y) / kPanelRowH), index = scroll_ + slot;
        if (slot >= kVisible || index >= n) return;
        const Row& r = (*rows)[index];
        if (r.kind == RowKind::kSection || r.disabled) return;
        if (index != focus_) focus_row(index, false);
        if (click && r.kind == RowKind::kAction) activate(out);
        // (online popups: a choice row's arrows take a click: the value before or after)
        if (click && (r.kind == RowKind::kChoice || r.kind == RowKind::kToggle)) {
            const float cx0 = kPanelX0 + kPanelValueX, cx1 = kPanelX1 - 8;
            if (px < cx0 + 18) change(-1, out);
            else if (px >= cx1 - 18) change(1, out);
            else if (r.kind == RowKind::kToggle) change(1, out);
        }
        return;
    }
    const auto slider_level = [&](const Row& r) {
        const float t = std::clamp((px - kBarX0) / (kBarX1 - kBarX0), 0.0f, 1.0f);
        return std::size_t(std::lround(t * float(r.levels > 0 ? r.levels - 1 : 0)));
    };
    if (dragging_) {   // a slider drag: the level under the pointer while the button stays down on that slider
        if (in.click_held && rows && focus_ < n && (*rows)[focus_].id == drag_id_ && (*rows)[focus_].kind == RowKind::kSlider) {
            set_value(slider_level((*rows)[focus_]), out);
            return;
        }
        dragging_ = false;
    }
    if (click) {
        for (std::size_t k = 0; k < content_.tabs.size(); ++k)
            if (tab_box(k, content_.tabs.size(), tab_edges_).in(px, py)) {
                switch_tab(k);
                return;
            }
        if (prompt_box(false).in(px, py)) {
            if (tab_ > 0) switch_tab(tab_ - 1);
            return;
        }
        if (prompt_box(true).in(px, py)) {
            switch_tab(tab_ + 1);
            return;
        }
        if (n > kVisible && scroll_up_box().in(px, py)) {
            scroll(-1);
            return;
        }
        if (n > kVisible && scroll_down_box().in(px, py)) {
            scroll(1);
            return;
        }
    }
    if (in.wheel && n > kVisible) scroll(-in.wheel);   // wheel up (positive) shows the rows above
    if (!rows || (!click && !in.pointer_moved) || py < kListY || px < kListX0 || px >= kListX1) return;
    const std::size_t slot = std::size_t((py - kListY) / kRowH);
    const std::size_t index = scroll_ + slot;
    if (slot >= kVisible || index >= n) return;
    const Row& r = (*rows)[index];
    if (r.kind == RowKind::kSection) return;   // section rows ignore the pointer
    if (index != focus_) focus_row(index, false);
    if (!click || r.disabled) return;
    const float y = row_box(slot).y;
    switch (r.kind) {
    case RowKind::kToggle:
        if (px >= kCtrlX0 && px < kCtrlX1) activate(out);
        break;
    case RowKind::kChoice:
    case RowKind::kSlider:
        if (arrow_box(y, false).in(px, py)) change(-1, out);
        else if (arrow_box(y, true).in(px, py)) change(1, out);
        else if (px >= kBarX0 - 4.0f && px < kBarX1 + 4.0f) {
            if (r.kind == RowKind::kSlider) {
                set_value(slider_level(r), out);
                dragging_ = true;
                drag_id_ = r.id;
            } else if (py >= y + kRowH * 0.5f && !r.values.empty()) {   // the value bar under the value text
                const float t = std::clamp((px - kBarX0) / (kBarX1 - kBarX0), 0.0f, 0.9999f);
                set_value(std::size_t(t * float(r.values.size())), out);
            }
        }
        break;
    case RowKind::kAction:
        if (button_box(y).in(px, py)) activate(out);
        break;
    case RowKind::kSection:
        break;
    }
}

Frame Menu::update(const Content& content, const Input& in) {
    Frame out;
    content_ = content;
    const float dt = std::clamp(in.seconds, 0.0f, 1.0f);
    clock_ = std::fmod(clock_ + dt, 3600.0f);
    open_time_ = std::min(open_time_ + dt, 60.0f);
    tab_time_ = std::min(tab_time_ + dt, 60.0f);
    {   // settingsui: the tab list changed shape (a tab came or went: SAVES, DEVELOPER): the memory is per index, so it
        // starts again, and the page stays on the tab it showed when that tab is still there
        std::vector<std::string> labels;
        for (const Tab& t : content_.tabs) labels.push_back(t.label);
        if (labels != tab_labels_) {
            if (!tab_labels_.empty()) {
                const std::string was = tab_ < tab_labels_.size() ? tab_labels_[tab_] : std::string();
                for (std::size_t k = 0; k < labels.size(); ++k)
                    if (labels[k] == was) tab_ = k;
                memory_.clear();
                remembered_.clear();
            }
            tab_labels_ = std::move(labels);
        }
    }
    if (tab_ >= content_.tabs.size()) tab_ = 0;
    if (memory_.size() < content_.tabs.size()) {
        memory_.resize(content_.tabs.size(), 0);
        remembered_.resize(content_.tabs.size(), false);
    }
    // 1. the content is new each poll: the focus follows its row id
    {
        const std::vector<Row>* rows = tab_rows();
        std::size_t index = first_selectable();
        if (rows && !focus_known_ && content_.focus_first)   // (the screen's own first focus: the hub's row the player came back from)
            for (std::size_t i = 0; i < rows->size(); ++i)
                if ((*rows)[i].id == content_.focus_first && (*rows)[i].kind != RowKind::kSection) index = i;
        if (rows && focus_known_)
            for (std::size_t i = 0; i < rows->size(); ++i)
                if ((*rows)[i].id == focus_id_ && (*rows)[i].kind != RowKind::kSection) {
                    index = i;
                    break;
                }
        const bool moved = !focus_known_ || index != focus_;
        focus_row(index, moved);
        if (!focus_known_) focus_ = 0;
    }
    // 2. edges (released first after the opening press), 3. the hold repeat
    const bool confirm = in.confirm && !was_confirm_, back = in.back && !was_back_;
    const bool previous = in.previous_tab && !was_previous_, next = in.next_tab && !was_next_;
    was_confirm_ = in.confirm;
    const bool reset = in.reset && !was_reset_;
    was_reset_ = in.reset;
    was_back_ = in.back;
    was_previous_ = in.previous_tab;
    was_next_ = in.next_tab;
    const bool popup = !content_.popup.empty();
    const bool both_lr = in.left && in.right, both_ud = in.up && in.down;
    const bool up = up_.step(in.up && !both_ud, dt, popup, true), down = down_.step(in.down && !both_ud, dt, popup, true);
    const bool both_sec = in.previous_section && in.next_section;
    const bool sec_up = section_up_.step(in.previous_section && !both_sec, dt, popup, true);
    const bool sec_down = section_down_.step(in.next_section && !both_sec, dt, popup, true);
    const bool left = left_.step(in.left && !both_lr, dt, popup), right = right_.step(in.right && !both_lr, dt, popup);
    // 4. a popup: nothing acts
    if (popup) {
        dragging_ = false;
        return out;
    }
    // 5. back, else the tabs, else focus / change / activate, then the pointer
    if (back) {
        out.close = true;
        dragging_ = false;
        return out;
    }
    if (content_.screen) {   // online redesign: a screen's OPTIONS, extra and tabs (edges)
        out.options = in.options && !was_options_;
        out.extra = in.extra && !was_extra_;
        out.tab_prev = in.tab_prev && !was_tab_prev_;
        out.tab_next = in.tab_next && !was_tab_next_;
    }
    was_options_ = in.options;
    was_extra_ = in.extra;
    was_tab_prev_ = in.tab_prev;
    was_tab_next_ = in.tab_next;
    if (content_.grid_cols) {   // a keypad: keys, not rows
        const bool start = in.start && !was_start_;
        was_start_ = in.start;
        const std::vector<Row>* rows = tab_rows();
        if (rows && !rows->empty()) {
            if (!focus_known_) focus_row(0, true);
            if (up) grid_step(0, -1);
            if (down) grid_step(0, 1);
            if (left) grid_step(-1, 0);
            if (right) grid_step(1, 0);
            if (confirm) activate(out);
        }
        if (reset) out.edits.push_back(Edit{kGridDelete, 0, 0, true});
        if (start) out.edits.push_back(Edit{kGridDone, 0, 0, true});
        handle_pointer(in, out);   // (the mouse on its keys)
        return out;
    }
    if (previous || next) {
        if (previous && !next && tab_ > 0) switch_tab(tab_ - 1);
        if (next && !previous) switch_tab(tab_ + 1);
        return out;
    }
    if (const std::vector<Row>* rows = tab_rows(); rows && focus_known_) {
        if (up)
            for (std::size_t i = focus_; i-- > 0;)
                if ((*rows)[i].kind != RowKind::kSection) {
                    focus_row(i, true);
                    break;
                }
        if (down)
            for (std::size_t i = focus_ + 1; i < rows->size(); ++i)
                if ((*rows)[i].kind != RowKind::kSection) {
                    focus_row(i, true);
                    break;
                }
        if (sec_up) section_step(-1);
        if (sec_down) section_step(1);
        // settingsui: an action row (a binding: right adds, left removes) acts once per press, never on the hold repeat
        const bool action_row = focus_ < rows->size() && (*rows)[focus_].kind == RowKind::kAction;
        if (left && (!action_row || left_.fresh)) change(-1, out);
        if (right && (!action_row || right_.fresh)) change(1, out);
        if (confirm && content_.form && !action_row) {   // CREATE GAME's form: the press on a choice goes to the button (a second one makes the game)
            for (std::size_t i = 0; i < rows->size(); ++i)
                if ((*rows)[i].kind == RowKind::kAction && !(*rows)[i].disabled) { focus_row(i, true); break; }
        } else if (confirm) activate(out);
        if (reset && focus_ < (*rows).size() && (*rows)[focus_].kind == RowKind::kAction && !(*rows)[focus_].disabled &&
            is_ctl_action((*rows)[focus_].id))
            out.edits.push_back(Edit{(*rows)[focus_].id, 0, 2, true});
    }
    handle_pointer(in, out);
    return out;
}

// ---- the page as items (§3)

namespace {

constexpr std::uint32_t rgba(int r, int g, int b, int a = 255) {
    return std::uint32_t(r) | std::uint32_t(g) << 8 | std::uint32_t(b) << 16 | std::uint32_t(a) << 24;
}
std::uint32_t faded(std::uint32_t c, float alpha) {
    const float a = std::clamp(float(c >> 24) * alpha, 0.0f, 255.0f);
    return (c & 0x00FFFFFFu) | std::uint32_t(std::lround(a)) << 24;
}
float smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// The palette: the game's deep blue panels, white italic menu text, a warm accent for what is chosen.
constexpr std::uint32_t kBackdrop = rgba(6, 12, 32, 255);
constexpr std::uint32_t kGrid = rgba(70, 120, 210, 26);
constexpr std::uint32_t kPanel = rgba(16, 36, 84, 214);
constexpr std::uint32_t kPanelEdge = rgba(70, 130, 230, 150);
constexpr std::uint32_t kTitleBar = rgba(28, 84, 196, 255);
constexpr std::uint32_t kTabIdle = rgba(18, 40, 92, 230);
constexpr std::uint32_t kTabOn = rgba(44, 112, 232, 255);
constexpr std::uint32_t kFocusBar = rgba(38, 104, 224, 235);
constexpr std::uint32_t kAccent = rgba(255, 176, 32, 255);
constexpr std::uint32_t kText = rgba(255, 255, 255, 255);
constexpr std::uint32_t kTextSoft = rgba(176, 196, 232, 255);
constexpr std::uint32_t kTextDim = rgba(108, 124, 156, 255);
constexpr std::uint32_t kTrack = rgba(6, 14, 38, 220);
constexpr std::uint32_t kFill = rgba(255, 176, 32, 255);
constexpr std::uint32_t kFillIdle = rgba(150, 178, 226, 255);
constexpr std::uint32_t kShade = rgba(0, 0, 0, 150);

struct Builder {
    std::vector<Item>& out;
    const Measure& measure;
    std::string art;
    float alpha = 1.0f;
    bool sharp = false;   // sharptext: the screen's Content::text is kSharp (its texts drawn sharp)

    void rect(float x, float y, float w, float h, std::uint32_t c, std::uint8_t flags = 0) {
        if (w <= 0 || h <= 0) return;
        Item i;
        i.kind = ItemKind::kRect;
        i.flags = flags;
        i.x = std::round(x);   // rects and images on whole pixels
        i.y = std::round(y);
        i.w = std::round(x + w) - i.x;
        i.h = std::round(y + h) - i.y;
        i.colour = faded(c, alpha);
        out.push_back(std::move(i));
    }
    void image(const char* name, float x, float y, float w, float h, std::uint32_t c) {
        Item i;
        i.kind = ItemKind::kImage;
        i.x = std::round(x);
        i.y = std::round(y);
        i.w = std::round(x + w) - i.x;
        i.h = std::round(y + h) - i.y;
        i.colour = faded(c, alpha);
        i.text = art.empty() ? std::string(name) : art + "/" + name;
        out.push_back(std::move(i));
    }
    float width(std::string_view s, float h, std::uint8_t flags) const { return measure(s, h, flags); }
    // A text in its box (the renderer clips it there), shrunk to fit when it is wider (down to 75 %).
    // [menus hook] checks only (B3NATIVE_HOST_TEXT_AUDIT=1, the text-fit pass): a text the box made smaller than asked (down
    // to 75 %, then cut by its overflow) logged once as "[hostfit-squeeze] <percent> ..." -- fitting, but not at its size
    static void squeeze_note(std::string_view s, float ratio, float w) {
        static const bool audit = [] { const char* e = std::getenv("B3NATIVE_HOST_TEXT_AUDIT"); return e && *e == '1'; }();
        if (!audit) return;
        static std::mutex m;
        static std::set<std::string> said;
        std::lock_guard<std::mutex> l(m);
        if (!said.insert(std::string(s)).second) return;
        std::printf("[hostfit-squeeze] %d%% in a box %.0f wide: %.*s\n", int(ratio * 100.0f + 0.5f), double(w), int(s.size()), s.data());
    }
    void text(std::string_view s, float x, float y, float w, float h, std::uint32_t c, std::uint8_t flags) {
        if (s.empty() || w <= 0) return;
        if (s.size() > 1024) {   // settingsui: cut at a character's start (UTF-8)
            std::size_t n = 1024;
            while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
            s = s.substr(0, n);
        }
        float size = h;
        const float slant = (flags & kTextSizeMask) == kItalic ? kItalicSlant * h : 0.0f;
        const float tw = width(s, h, flags) + slant;
        if (tw > w) size = std::max(h * 0.75f, h * w / tw);
        if (size < h * 0.97f) squeeze_note(s, size / h, w);   // [menus hook] (checks: a text shrunk to fit its box)
        Item i;
        i.kind = ItemKind::kText;
        i.flags = flags;
        i.x = x;
        i.y = y + (h - size) * 0.5f;
        i.w = w;
        i.h = size;
        i.colour = faded(c, alpha);
        i.text = std::string(s);
        i.sharp = sharp;
        out.push_back(std::move(i));
    }
    // sharptext: a text kept on the game's bitmap as it is, on a sharp screen too
    void text_bitmap(std::string_view s, float x, float y, float w, float h, std::uint32_t c, std::uint8_t flags) {
        const std::size_t n = out.size();
        text(s, x, y, w, h, c, flags);
        if (out.size() > n) out.back().sharp = false;
    }
    // The words of `s` over at most `lines` lines of width `w` (the last line takes the rest; clipped if longer)
    std::vector<std::string> wrap(std::string_view s, float w, float h, std::uint8_t flags, std::size_t lines) const {
        if (line_break::has_cjk(s))   // jpui: Japanese also breaks between its characters
            return line_break::wrap(s, [&](const std::string& t) { return width(t, h, flags) <= w; }, lines);
        std::vector<std::string> o;
        std::string line;
        std::size_t k = 0;
        while (k < s.size()) {
            while (k < s.size() && s[k] == ' ') ++k;
            std::size_t e = k;
            while (e < s.size() && s[e] != ' ') ++e;
            if (e == k) break;
            const std::string_view word = s.substr(k, e - k);
            std::string candidate = line.empty() ? std::string(word) : line + " " + std::string(word);
            if (!line.empty() && o.size() + 1 < lines && width(candidate, h, flags) > w) {
                o.push_back(line);
                line = std::string(word);
            } else {
                line = std::move(candidate);
            }
            k = e;
        }
        if (!line.empty()) o.push_back(line);
        return o;
    }
};
#include "menu_screens_a.h"   // [menus hook] the online screens in style A (ROOM, RESULTS): draw_screen_a

}  // namespace

std::vector<Item> Menu::items(const std::string& fonts, const std::string& art, const Measure& measure_in) const {
    std::vector<Item> out;
    out.reserve(256);
    {
        Item f;
        f.kind = ItemKind::kFontDirectory;
        f.text = fonts;
        out.push_back(std::move(f));
    }
    const Measure measure = measure_in ? measure_in : Measure(fallback_measure);
    const float open = smooth(open_time_ / 0.22f);
    Builder b{out, measure, art, open};
    b.sharp = content_.text == UiText::kSharp;   // sharptext

    // the backdrop over the whole picture (the menu behind it hidden): deep blue, a faint grid, a lighter wash at the top
    b.rect(0, 0, kPictureW, kPictureH, kBackdrop);
    for (float x = 16; x < kPictureW; x += 32) b.rect(x, 0, 1, kPictureH, kGrid);
    for (float y = 8; y < kPictureH; y += 32) b.rect(0, y, kPictureW, 1, kGrid);
    b.rect(0, 0, kPictureW, 84, rgba(20, 52, 128, 70), kRectShade);

    // the title: a slanted blue bar, the warm "PC" tag and SETTINGS in the heading face, two warm stripes after it
    {
        const float y = kTitleY;
        b.rect(kFrameX0, y, 300, kTitleH, kTitleBar, kRectSlant | kRectShade);
        b.rect(kFrameX0 + 302, y, 12, kTitleH, kAccent, kRectSlant);
        b.rect(kFrameX0 + 318, y, 7, kTitleH, rgba(255, 176, 32, 150), kRectSlant);
        b.text("PC", kFrameX0 + 12, y + 6, 34, 18, kAccent, kItalic);
        b.text(content_.title, kFrameX0 + 46, y + 3, 230, kTitleH - 4, kText, kHeadingFont);
    }

    // the tabs: the L1 / R1 prompts at both ends, the current tab a bright slanted panel
    const std::size_t ntabs = content_.tabs.size();
    {
        const float y = kTabY;
        {   // settingsui: each tab as wide as its label needs
            std::vector<float> lw;
            for (const Tab& t : content_.tabs)
                lw.push_back(b.width(t.label, kTabH - 9, kItalic) + kItalicSlant * (kTabH - 9));
            tab_edges_ = tab_edges(lw);
        }
        for (int side = 0; side < 2; ++side) {
            const Box p = prompt_box(side == 1);
            const bool can = side == 0 ? tab_ > 0 : tab_ + 1 < ntabs;
            b.rect(p.x, y, p.w, kTabH, rgba(10, 22, 56, 230));
            b.rect(p.x, y + kTabH - 2, p.w, 2, can ? kAccent : kTextDim);
            b.image(side == 0 ? kImagePromptL1 : kImagePromptR1, p.x + 3, y + 4, p.w - 6, kTabH - 8, can ? kText : kTextDim);
        }
        for (std::size_t k = 0; k < ntabs; ++k) {
            const Box t = tab_box(k, ntabs, tab_edges_);
            const bool on = k == tab_;
            b.rect(t.x + 2, y, t.w - 4, kTabH, on ? kTabOn : kTabIdle, kRectSlant | kRectShade);
            if (on) b.rect(t.x + 2, y + kTabH - 3, t.w - 6, 3, kAccent, kRectSlant);
            b.text(content_.tabs[k].label, t.x + 6, y + 5, t.w - 12, kTabH - 9, on ? kText : kTextSoft, kItalic | kAlignCentre);
        }
    }

    // the rows' panel
    const std::vector<Row>* rows = tab_rows();
    const std::size_t n = rows ? rows->size() : 0;
    const float list_y = kListY;
    b.rect(kFrameX0, list_y - 4, kFrameX1 - kFrameX0, kRowH * float(kVisible) + 8, kPanel);
    b.rect(kFrameX0, list_y - 4, kFrameX1 - kFrameX0, 1, kPanelEdge);
    b.rect(kFrameX0, list_y + kRowH * float(kVisible) + 3, kFrameX1 - kFrameX0, 1, kPanelEdge);

    const float switch_t = smooth(tab_time_ / 0.16f);
    const float shift = std::round(float(tab_from_) * 10.0f * (1.0f - switch_t));
    const float pulse = 0.5f + 0.5f * std::sin(clock_ * 4.0f);
    const std::size_t end = std::min(n, scroll_ + kVisible);
    for (std::size_t i = scroll_; i < end; ++i) {
        const Row& r = (*rows)[i];
        const std::size_t slot = i - scroll_;
        const float y = list_y + kRowH * float(slot);
        b.alpha = open * (0.5f + 0.5f * switch_t);
        const float x0 = kListX0 + shift;
        const bool focused = focus_known_ && i == focus_;
        if (r.kind == RowKind::kSection) {
            b.text(r.label, x0 + 6, y + 9, 220, 13, kAccent, kTextSmall);
            const float lw = std::min(220.0f, b.width(r.label, 13, kTextSmall));
            b.rect(x0 + 14 + lw, y + 15, kListX1 - (x0 + 14 + lw) - 6 + shift, 1, rgba(255, 176, 32, 110));
            continue;
        }
        if (focused) {
            b.rect(x0, y + 1, kListX1 - kListX0, kRowH - 2, faded(kFocusBar, 0.86f + 0.14f * pulse), kRectSlant | kRectShade);
            b.rect(x0, y + 1, 9, kRowH - 2, kAccent, kRectSlant);
        }
        const std::uint32_t label = r.disabled ? kTextDim : focused ? kText : kTextSoft;
        b.text(r.label, kLabelX + shift, y + 4, kCtrlX0 - kLabelX - 12 - (r.swatch >= 0 ? kSwatchW + 6 : 0.0f), 15, label, kItalic);
        if (r.swatch >= 0) {   // padpaint: the colour the row makes, a box left of the control (rows in a column join up)
            const float sx = kCtrlX0 + shift - kSwatchW - 6;
            const std::uint32_t c = rgba(int(r.swatch >> 16 & 0xFF), int(r.swatch >> 8 & 0xFF), int(r.swatch & 0xFF), r.disabled ? 110 : 255);
            b.rect(sx - 1, y, kSwatchW + 2, kRowH, rgba(255, 255, 255, r.disabled ? 40 : 90));
            b.rect(sx, y + 1, kSwatchW, kRowH - 2, c);
        }
        const float cx0 = kCtrlX0 + shift, cx1 = kCtrlX1 + shift;
        const float bx0 = kBarX0 + shift, bx1 = kBarX1 + shift;
        const std::uint32_t value_c = r.disabled ? kTextDim : kText;
        const std::uint32_t arrow_c = r.disabled ? kTextDim : focused ? kText : kTextSoft;
        switch (r.kind) {
        case RowKind::kToggle: {
            const bool on = r.value != 0;
            const Box t = toggle_box(y);
            const float tx = t.x + shift;
            const std::string shown = on ? (r.values.size() > 1 ? r.values[1] : "On") : (!r.values.empty() ? r.values[0] : "Off");
            b.text(shown, cx0, y + 5, tx - cx0 - 8, 14, value_c, kItalic | kAlignRight);
            b.rect(tx, t.y, t.w, t.h, on && !r.disabled ? rgba(255, 176, 32, 235) : kTrack);
            b.rect(tx, t.y, t.w, 1, rgba(255, 255, 255, 60));
            const float knob = t.h - 4;
            b.rect(on ? tx + t.w - knob - 2 : tx + 2, t.y + 2, knob, knob, r.disabled ? kTextDim : on ? kText : kFillIdle);
            break;
        }
        case RowKind::kChoice:
        case RowKind::kSlider: {
            const std::size_t count = value_count(r);
            const bool lo = !r.disabled && r.value > 0, hi = !r.disabled && r.value + 1 < count;
            b.image(kImageArrowLeft, cx0 + 6, y + 6, 8, 12, lo ? arrow_c : faded(arrow_c, 0.3f));
            b.image(kImageArrowRight, cx1 - 14, y + 6, 8, 12, hi ? arrow_c : faded(arrow_c, 0.3f));
            const std::string shown = r.kind == RowKind::kSlider ? r.level_text
                                    : r.value < r.values.size() ? r.values[r.value] : std::string();
            b.text(shown, bx0, y + 2, bx1 - bx0, 14, value_c, kItalic | kAlignCentre);
            const float by = y + kRowH - 6;
            if (r.kind == RowKind::kSlider) {
                b.rect(bx0, by, bx1 - bx0, 3, kTrack);
                const float t = count > 1 ? float(r.value) / float(count - 1) : 0.0f;
                b.rect(bx0, by, (bx1 - bx0) * t, 3, r.disabled ? kTextDim : focused ? kFill : kFillIdle);
                b.rect(bx0 + (bx1 - bx0) * t - 2, by - 2, 4, 7, r.disabled ? kTextDim : kText);
            } else if (count > 0) {
                const float gap = count > 12 ? 1.0f : 2.0f;
                const float seg = (bx1 - bx0 + gap) / float(count);
                for (std::size_t k = 0; k < count; ++k) {
                    const bool cur = k == r.value;
                    b.rect(bx0 + seg * float(k), by, seg - gap, 3, cur ? (r.disabled ? kTextDim : focused ? kFill : kFillIdle) : kTrack);
                }
            }
            break;
        }
        case RowKind::kAction: {
            const Box t = button_box(y);
            const float tx = t.x + shift;
            const std::string v = r.values.empty() ? std::string() : r.values[0];
            if (r.disabled) {
                b.text(v, cx0, y + 5, cx1 - cx0, 14, kTextDim, kItalic | kAlignRight);
            } else {
                b.rect(tx, t.y, t.w, t.h, focused ? kAccent : rgba(26, 60, 136, 240), kRectSlant | kRectShade);
                b.text(v, tx + 4, t.y + 3, t.w - 10, t.h - 6, focused ? rgba(16, 20, 40, 255) : kText, kItalic | kAlignCentre | kNoOutline);
            }
            break;
        }
        case RowKind::kSection:
            break;
        }
    }
    b.alpha = open;

    // the scroll bar (only when rows are hidden): an arrow towards hidden rows, the thumb for the window
    if (n > kVisible) {
        const Box up = scroll_up_box(), down = scroll_down_box();
        const bool above = scroll_ > 0, below = scroll_ + kVisible < n;
        const float track_y = up.y + up.h, track_h = down.y - (up.y + up.h) - 2;
        b.rect(up.x + up.w * 0.5f - 2, track_y, 4, track_h, kTrack);
        const float th = std::max(12.0f, track_h * float(kVisible) / float(n));
        const float ty = track_y + (track_h - th) * float(scroll_) / float(n - kVisible);
        b.rect(up.x + up.w * 0.5f - 2, ty, 4, th, kFillIdle);
        if (above) b.image(kImageArrowUp, up.x + 1, up.y + 4, up.w - 2, 9, kAccent);
        if (below) b.image(kImageArrowDown, down.x + 1, down.y + 4, down.w - 2, 9, kAccent);
    }

    // the focused row's description
    {
        const float y = kDescY;
        b.rect(kFrameX0, y, kFrameX1 - kFrameX0, kDescH, rgba(10, 24, 60, 220));
        b.rect(kFrameX0, y, 4, kDescH, kAccent);
        if (rows && focus_known_ && focus_ < n) {
            const std::string& d = (*rows)[focus_].description;
            float lh = 13, step = 16;
            const float w = kFrameX1 - kFrameX0 - 28;
            std::vector<std::string> lines = b.wrap(d, w, lh, kTextSmall, 3);
            // textfit (1.4.1): a description that does not fit three lines (its last line wider than the box: a long
            // translation) takes four lines of a smaller size in the same box; one that fits is drawn as before
            if (!lines.empty() && b.width(lines.back(), lh, kTextSmall) > w) {
                lh = 11;
                step = 12;
                lines = b.wrap(d, w, lh, kTextSmall, 4);
            }
            for (std::size_t k = 0; k < lines.size(); ++k)
                b.text(lines[k], kFrameX0 + 14, y + 4 + step * float(k), w, lh, kTextSoft, kTextSmall);
        }
    }

    // settingsui: the prompt bar: what the buttons do, each with its glyph (the host draws them for the controller or
    // the keyboard in use; the mouse: its own words); Back closes and saves, at the right
    {
        const float y = kFooterY;
        b.rect(kFrameX0, y, kFrameX1 - kFrameX0, kFooterH, rgba(8, 18, 46, 220));
        const Content::Words& w = content_.words;
        // rank: the order prompts are left out in when the bar is too narrow, lowest first (kKeep: never)
        constexpr int kKeep = 9;
        struct Prompt { std::vector<const char*> glyphs; std::string key, word; int rank = kKeep; };
        std::vector<Prompt> left;
        Prompt right;
        const Row* row = rows && focus_known_ && focus_ < n ? &(*rows)[focus_] : nullptr;
        if (content_.prompt_device == Content::PromptDevice::kMouse) {   // (promptstyle: the mouse drawn, its button lit)
            left = {{{"mouse-l"}, {}, w.choose, kKeep}, {{"mouse-wheel"}, {}, w.scroll, 1}};
            right = {{"mouse-r"}, {}, w.close_short};
        } else {
            const bool binding = row && row->kind == RowKind::kAction && !row->disabled && is_ctl_action(row->id);
            std::size_t sections = 0;
            if (rows)
                for (const Row& r : *rows) sections += r.kind == RowKind::kSection ? 1 : 0;
            left.push_back({{"dpad-ud"}, {}, w.move, 1});
            if (binding) {
                left.push_back({{"cross"}, {}, w.rebind, 3});
                left.push_back({{"dpad-r"}, {}, w.add, 2});
                left.push_back({{"dpad-l"}, {}, w.remove, kKeep});   // REMOVE and DEFAULT stay
                left.push_back({{"square"}, {}, w.reset, kKeep});
            } else {
                if (row && (row->kind == RowKind::kChoice || row->kind == RowKind::kSlider) && !row->disabled) left.push_back({{"dpad-lr"}, {}, w.change, 3});
                if (row && (row->kind == RowKind::kToggle || row->kind == RowKind::kAction) && !row->disabled) left.push_back({{"cross"}, {}, w.choose, 3});
                if (sections > 1) left.push_back({{"section-up", "section-down"}, {}, w.section, 0});
            }
            right = {{"triangle"}, {}, w.close};
        }
        // laid out at one scale: smaller (down to 75 %) when the words are long, then the least needed prompts left out
        // (the section jump, then MOVE, ...; a binding row keeps REMOVE and DEFAULT), the rest in their order
        // promptstyle (2026-12-16): one prompt style -- the words as the game's prompt bar has them (in sentence
        // case, its size), the glyphs and the words in its prompt blue
        const float gh0 = 15, th0 = 14, x0 = kFrameX0 + 12, x1 = kFrameX1 - 12;
        const std::uint32_t prompt_c = rgba(111, 176, 218, 255);
        for (Prompt* p : {&right}) p->word = sentence_case(p->word);
        for (Prompt& p : left) p.word = sentence_case(p.word);
        const auto prompt_w = [&](const Prompt& p, float k) {
            float pw = 0;
            for (const char* g : p.glyphs) pw += b.width(g, gh0 * k, kGlyph) + 2 * k;
            if (!p.key.empty()) pw += b.width(p.key, th0 * k, kTextRegular) + 5 * k;
            if (!p.glyphs.empty()) pw += 4 * k;
            return pw + b.width(p.word, th0 * k, kTextRegular);
        };
        const auto total_w = [&](float k) {
            float t = prompt_w(right, k) + 24 * k;
            for (const Prompt& p : left) t += prompt_w(p, k) + 14 * k;
            return t;
        };
        float k = 1.0f;
        while (k > 0.75f && total_w(k) > x1 - x0) k -= 0.05f;
        while (total_w(k) > x1 - x0) {
            auto drop = left.end();
            for (auto it = left.begin(); it != left.end(); ++it)
                if (it->rank < kKeep && (drop == left.end() || it->rank < drop->rank)) drop = it;
            if (drop == left.end()) break;
            left.erase(drop);
        }
        const auto draw = [&](const Prompt& p, float x, std::uint32_t word_c) {
            const float gh = gh0 * k, th = th0 * k;
            for (const char* g : p.glyphs) {
                const float gw = b.width(g, gh, kGlyph);
                b.image((std::string(kGlyphPrefix) + g).c_str(), x, y + (kFooterH - gh) * 0.5f, gw, gh, prompt_c);
                x += gw + 2 * k;
            }
            if (!p.glyphs.empty()) x += 4 * k;
            if (!p.key.empty()) {
                const float kw = b.width(p.key, th, kTextRegular);
                b.text(p.key, x, y + (kFooterH - th) * 0.5f, kw + 1, th, prompt_c, kTextRegular);
                x += kw + 5 * k;
            }
            const float ww = b.width(p.word, th, kTextRegular);
            b.text(p.word, x, y + (kFooterH - th) * 0.5f, ww + 1, th, word_c, kTextRegular);
        };
        float x = x0;
        for (const Prompt& p : left) {
            draw(p, x, prompt_c);
            x += prompt_w(p, k) + 14 * k;
        }
        draw(right, x1 - prompt_w(right, k), prompt_c);
    }

    // a popup over the page
    if (!content_.popup.empty()) {
        b.rect(0, 0, kPictureW, kPictureH, kShade);
        const float w = 420, x = (kPictureW - w) * 0.5f, lh = 13;
        const std::vector<std::string> lines = b.wrap(content_.popup, w - 40, lh, kTextSmall, 8);
        const float h = 36 + 17.0f * float(lines.size());
        const float y = std::round((kPictureH - h) * 0.5f);
        b.rect(x, y, w, h, rgba(20, 50, 120, 250), kRectShade);
        b.rect(x, y, w, 3, kAccent);
        for (std::size_t k = 0; k < lines.size(); ++k)
            b.text(lines[k], x + 20, y + 18 + 17.0f * float(k), w - 40, lh, kText, kTextSmall | kAlignCentre);
    }
    return out;
}

Menu::PickerBoxes Menu::picker_boxes(float y) {   // paint2: the square 150 x 56, the bar beside it, the colour after
    PickerBoxes b{{kPanelX0 + 10, y + 6, 150, 56}, {kPanelX0 + 168, y + 6, 14, 56}};
    return b;
}

// paintsel: the car paint panel over SELECT CAR (page.h panel_items): the page's look in a box at the picture's left,
// where the car select's carousel is (the car itself stays in view at the right)
// a keypad's key at (row, column): its full rows of grid_cols keys, then the last row's (n % cols) keys
void Menu::grid_step(int dx, int dy) {
    const std::vector<Row>* rows = tab_rows();
    if (!rows || rows->empty()) return;
    const int n = int(rows->size()), cols = int(content_.grid_cols);
    const int full = n / cols, tail = n % cols, nrows = full + (tail ? 1 : 0);
    const auto width_of = [&](int r) { return r < full ? cols : tail; };
    int f = int(focus_), r = f / cols, c = f % cols;
    if (dx) {
        c = (c + dx + width_of(r)) % width_of(r);
    } else {
        const int to = std::clamp(r + dy, 0, nrows - 1);
        if (to != r) {   // (the same place across: the tail's wider keys taken in proportion)
            const float at = (float(c) + 0.5f) / float(width_of(r));
            c = std::clamp(int(at * float(width_of(to))), 0, width_of(to) - 1);
            r = to;
        }
    }
    focus_row(std::size_t(std::min(n - 1, r * cols + c)), true);
}

std::vector<Item> Menu::panel_items(const std::string& fonts, const std::string& art, const Measure& measure_in) const {
    std::vector<Item> out;
    out.reserve(160);
    {
        Item f;
        f.kind = ItemKind::kFontDirectory;
        f.text = fonts;
        out.push_back(std::move(f));
    }
    const Measure measure = measure_in ? measure_in : Measure(fallback_measure);
    const float open = smooth(open_time_ / 0.22f);
    Builder b{out, measure, art, open};
    b.sharp = content_.text == UiText::kSharp;   // sharptext
    if (content_.screen || (content_.grid_cols && content_.style == 'C')) {   // online redesign (2026-12-15): a full screen -- the rows' card left, the side cards right, a key strip
        const std::vector<Row>* rows = tab_rows();
        const std::size_t n = rows ? rows->size() : 0;
        const float LX0 = 18, LX1 = 318, Y0 = 84, rh = 40, gap = 4, card_h = 300;
        const float pulse = 0.5f + 0.5f * std::sin(clock_ * 4.0f);
        const auto card = [&](float x0, float y0, float x1, float h, const std::string& title) {
            b.rect(x0 - 2, y0 - 2, x1 - x0 + 4, h + 4, rgba(10, 22, 50, 255));
            b.rect(x0, y0, x1 - x0 - 14, 22, kTitleBar, kRectSlant | kRectShade);
            b.rect(x1 - 12, y0, 6, 22, kAccent, kRectSlant);
            b.text(title, x0 + 12, y0 + 4, x1 - x0 - 30, 14, kText, kItalic);
            b.rect(x0 + 2, y0 + 24, x1 - x0 - 4, h - 26, rgba(12, 26, 58, 245));
        };
        // the redesign (§8, stage 1): the hub in style C -- the original ONLINE page's list at its own place and measures (640 x
        // 448: caps 16, the focused row's 21, a row every 30, the first caps at 127, x 88), the game's brackets and lines round
        // the focused row, FRIENDS ONLINE at the globe's second bracket, the player in one line under the list, the focused
        // row's words in the original ticker's place; the game's framing and the globe drawn under it (fullframe)
        const bool keypad_c = content_.style == 'C' && content_.grid_cols;
        const bool hub_c = content_.style == 'C' && !content_.wide && !content_.room && !keypad_c;
        const bool find_c = content_.style == 'C' && content_.wide;
        // (the original ticker's place, right-aligned so it never moves; while EA TRAX shows, a line too long for the room
        // right of the popup waits until it has gone)
        // (EA TRAX's popup while it shows: its box as it lands at this output's aspect -- the strip, the hints and the band
        //  leave exactly that corner free)
        const frame::Corner song_box{song_box_[0], song_box_[2], song_box_[1], song_box_[3]};
        const frame::Corner* song = song_shown_ ? &song_box : nullptr;
        // (the text-fit pass, 2026-12-19: a line too long for the place at its size takes two lines, the second in the
        //  ticker's place, the first above it -- never shrunk: FIND GAMES' game lines, the keypad's in French / Spanish)
        const auto c_hint = [&](const std::string& said) {
            if (said.empty()) return;
            const std::uint32_t col = rgba(176, 196, 228, 255);
            const float slant = kItalicSlant * 20.0f;
            std::vector<std::string> lines{said};
            if (b.width(said, 20, kItalic) + slant > 596.0f) lines = b.wrap(said, 596.0f - slant, 20, kItalic, 2);
            const float last_sx = std::max(22.0f, 614.0f - b.width(lines.back(), 20, kItalic));
            if (song && last_sx < song->x1 + 6) return;   // (the line in EA TRAX's row waits until its popup has gone)
            for (std::size_t k = 0; k < lines.size(); ++k) {
                const float sx = std::max(22.0f, 614.0f - b.width(lines[k], 20, kItalic));
                b.text(lines[k], sx, 366.0f - 19.0f * float(lines.size() - 1 - k), 618 - sx, 20, col, kItalic);
            }
        };
        if (content_.style == 'P' && content_.room) {   // [menus hook] §8 stage 5: the pre-race band (menu_screens_a.h), its own Esc
            float x0 = 0, x1 = 0;
            draw_band(b, content_, clock_, &x0, &x1, song);
            key_hits_.clear();
            key_hits_.push_back({x0, x1, "triangle"});
            return out;
        }
        if (content_.style == 'A' && content_.room) {   // [menus hook] §8 stages 4 / 6: the ROOM and RESULTS in A (menu_screens_a.h)
            const frame::Corner panel{song_drawn_[0], song_drawn_[2], song_drawn_[1], song_drawn_[3]};   // (EA TRAX's panel as drawn: RESULTS' wash leaves it)
            draw_screen_a(b, content_, clock_, nullptr, song, song_shown_ ? &panel : nullptr);
        } else
        if (keypad_c) {   // §8 stage 2: the code keypad -- the entry large, the keys in the game's glass cells, the focused one amber
            const std::uint32_t white = rgba(240, 244, 250, 255), edge = rgba(150, 196, 236, 230), amber = rgba(254, 175, 32, 255);
            // [menus hook] (the chat keyboard over RESULTS -- the race's scene behind, no framing: RESULTS' own wash under it)
            if (content_.wash) b.rect(-2000, 66, 4640, 402, rgba(2, 8, 20, 200));
            b.text(content_.entry, 120, 98, 400, 30, white, kTextLarge | kAlignCentre);
            b.rect(170, 136, 300, 2, amber);
            for (std::size_t i = 0; i < n; ++i) {
                float x, y, kw, kh;
                keypad_c_cell(i, n, content_.grid_cols, &x, &y, &kw, &kh);
                const bool on = focus_known_ && i == focus_;
                const Row& row = (*rows)[i];
                b.rect(x, y, kw, kh, on ? faded(amber, 0.86f + 0.14f * pulse) : rgba(6, 14, 32, 170));
                if (!on) { b.rect(x, y, kw, 1, edge); b.rect(x, y + kh - 1, kw, 1, edge); b.rect(x, y, 1, kh, edge); b.rect(x + kw - 1, y, 1, kh, edge); }
                b.text(row.label, x, y + 5, kw, 16, on ? rgba(16, 24, 40, 255) : row.disabled ? kTextDim : white, kTextRegular | kAlignCentre);
            }
            c_hint(rows && focus_known_ && focus_ < n ? (*rows)[focus_].description : std::string());
        } else if (find_c) {   // §8 stage 2: FIND GAMES -- the original ACTIVE RACES list (its box, columns), our tabs, row states and MAX PING
            const std::uint32_t white = rgba(240, 244, 250, 255), soft = rgba(176, 196, 228, 255), dim = rgba(140, 160, 195, 255);
            const std::uint32_t edge = rgba(150, 196, 236, 230), amber = rgba(254, 175, 32, 255), offc = rgba(105, 120, 148, 255);
            c_tabs_.clear();
            float tx0 = 52;
            for (std::size_t k = 0; k < content_.screen_tabs.size(); ++k) {
                const bool on = k == content_.screen_tab;
                const float w = b.width(content_.screen_tabs[k], 14, kItalic);
                b.text(content_.screen_tabs[k], tx0, 82, w + 4, 14, on ? white : dim, kItalic);
                if (on) b.rect(tx0, 99, w, 2, amber);
                c_tabs_.push_back({tx0, tx0 + w});
                tx0 += w + 24;
            }
            if (!content_.tabs_right.empty()) b.text(content_.tabs_right, 380, 84, 212, 11, soft, kItalic | kAlignRight);
            // the game's table box: a dark glass panel, its outline, a scroll strip at its right
            const float X0 = 48, Y0t = 106, X1 = 592, Y1 = 344;
            b.rect(X0, Y0t, X1 - X0, Y1 - Y0t, rgba(6, 14, 32, 150));
            b.rect(X0, Y0t, X1 - X0, 1, edge); b.rect(X0, Y1 - 1, X1 - X0, 1, edge); b.rect(X0, Y0t, 1, Y1 - Y0t, edge); b.rect(X1 - 1, Y0t, 1, Y1 - Y0t, edge);
            const std::size_t shown = std::min<std::size_t>(n, 8);
            const std::size_t first = focus_ >= shown && shown ? focus_ - shown + 1 : 0;
            b.rect(X1 + 3, Y0t + 2, 9, Y1 - Y0t - 4, rgba(30, 60, 110, 160));
            {   // (the strip's thumb: where the shown rows are in the list)
                const float span = Y1 - Y0t - 8, th = n > shown && n ? span * float(shown) / float(n) : span;
                const float ty = n > shown ? span * float(first) / float(n) : 0.0f;
                b.rect(X1 + 4, Y0t + 4 + ty, 7, std::max(12.0f, th), rgba(110, 160, 220, 220));
            }
            float cx[5] = {70, 236, 352, 520, 586};   // (FIND GAMES'; "ccols" gives a screen's own value columns)
            bool right[5] = {false, false, false, true, true};
            for (std::size_t c = 0; c < content_.c_cols.size() && c < 4; ++c) { cx[c + 1] = content_.c_cols[c]; right[c + 1] = cx[c + 1] > 440; }
            for (std::size_t c = 0; c < content_.columns_head.size() && c < 5; ++c)
                b.text(content_.columns_head[c], right[c] ? cx[c] - 90 : cx[c], 110, 90, 15, white, kTextRegular | (right[c] ? kAlignRight : 0));
            std::string tick;
            if (n == 0) {   // looking / none / no answer: the card's lines in the table's middle
                float ny = 196;
                for (const Content::ScreenCard& c : content_.cards)
                    for (const Content::ScreenLine& l : c.lines) {
                        b.text(l.a, 60, ny, 520, ny == 196 ? 16 : 12, ny == 196 ? white : soft, (ny == 196 ? kItalic : kTextRegular) | kAlignCentre);
                        ny += ny == 196 ? 26 : 18;
                    }
                tick = content_.hint;
            }
            for (std::size_t k = 0; k < shown && first + k < n; ++k) {
                const std::size_t i = first + k;
                const Row& r = (*rows)[i];
                const float y = 128 + float(k) * 24;
                if (focus_known_ && i == focus_) {   // the game's outline round the focused row (no bracket or line out past the list's
                                                     //  edge: 2026-12-17, as menus' and fedesign's screens)
                    b.rect(52, y, 536, 1, white); b.rect(52, y + 21, 536, 1, white); b.rect(52, y, 1, 22, white); b.rect(587, y, 1, 22, white);
                    tick = r.description;
                }
                std::string name = r.label, tag;   // (a row's state after its host -- FULL, FRIENDS ONLY, OTHER MODS: the row dimmed, its tag amber)
                if (const std::size_t t0 = name.find(" ["); t0 != std::string::npos && !name.empty() && name.back() == ']') {
                    tag = name.substr(t0 + 2, name.size() - t0 - 3);
                    name = name.substr(0, t0);
                }
                const bool off = !tag.empty();
                b.text(name, cx[0], y + 3, 160, 16, off ? offc : white, kTextRegular);
                if (off) b.text(tag, cx[0] + b.width(name, 16, kTextRegular) + 10, y + 6, 120, 11, amber, kTextRegular);
                for (std::size_t c = 0; c < r.values.size() && c < 4; ++c) {
                    std::string v = r.values[c];
                    std::uint32_t col = off ? offc : white;
                    if (v.size() > 8 && v[0] == '#' && v[7] == ':') {
                        const std::uint32_t h = std::uint32_t(std::strtoul(v.substr(1, 6).c_str(), nullptr, 16));
                        if (!off) col = rgba(int(h >> 16 & 0xFF), int(h >> 8 & 0xFF), int(h & 0xFF), 255);
                        v = v.substr(8);
                    }
                    // (a left column -- TRACK: its room up to the next column, the text smaller to fit it, not cut: "Lakeside
                    //  Getaway Southbound" in 1080p test shots)
                    float box = 110, th = 16;
                    if (!right[c + 1]) {
                        const float next = c + 2 < 5 ? (right[c + 2] ? cx[c + 2] - 40 : cx[c + 2] - 8) : 588;
                        box = std::max(110.0f, next - cx[c + 1]);
                        const float w = b.width(v, 16, kTextRegular);
                        if (w > box) th = std::max(11.0f, 16.0f * box / w);
                    }
                    b.text(v, right[c + 1] ? cx[c + 1] - 110 : cx[c + 1], y + 3 + (16 - th) * 0.5f, box, th, col, kTextRegular | (right[c + 1] ? kAlignRight : 0));
                }
            }
            c_hint(tick);
        } else if (hub_c) {
            const std::uint32_t white = rgba(240, 244, 250, 255), pale = rgba(196, 212, 240, 255), dim = rgba(140, 160, 195, 255);
            const std::uint32_t amber = rgba(254, 175, 32, 255);
            // (a row every 30 as the original page; eight rows -- TWO-PLAYER MODES below RECORDS -- every 27, so the player's line
            //  stays above the ticker's place)
            const float RX = 88, step = n > 7 ? 27.0f : 30.0f;
            std::string tick;
            for (std::size_t i = 0; i < n; ++i) {
                const Row& r = (*rows)[i];
                const bool on = focus_known_ && i == focus_;
                const float th = on ? 34 : 26, y = on ? 117.7f + step * float(i) : 121.4f + step * float(i);
                const float tw = b.width(r.label, th, kItalic);
                b.text(r.label, RX, y, tw + 6, th, on ? kText : pale, kItalic);
                if (on) {   // (the game's brackets round it, a line in from the left and out to the globe)
                    const float my = y + th * 0.55f;
                    b.rect(40, my, RX - 18 - 40, 1, faded(white, 0.45f + 0.4f * pulse));
                    b.rect(RX - 16, my - 5, 2, 11, white); b.rect(RX - 16, my, 8, 2, white);
                    b.rect(RX + tw + 16, my - 5, 2, 11, white); b.rect(RX + tw + 10, my, 8, 2, white);
                    b.rect(RX + tw + 20, my, std::max(0.0f, 316 - RX - tw - 20), 1, faded(white, 0.45f + 0.4f * pulse));
                    tick = r.description;
                }
            }
            if (!content_.cards.empty()) {   // the player: one line under the list -- its name, then its first two facts
                const Content::ScreenCard& me = content_.cards[0];
                const float iy = 127 + float(n) * step - 2;
                b.text(me.title, RX, iy, 120, 12, amber, kItalic);
                float ix = RX + b.width(me.title, 12, kItalic) + 16;
                int shown = 0;
                for (const Content::ScreenLine& l : me.lines) {
                    if (l.kind != 'i' || shown++ >= 2) continue;
                    const float aw = b.width(l.a, 11, kTextRegular), bw = b.width(l.b, 11, kTextRegular);
                    b.text(l.a, ix, iy, aw + 2, 11, dim, kTextRegular);
                    const std::uint32_t col = l.colour ? rgba(int(l.colour >> 16 & 0xFF), int(l.colour >> 8 & 0xFF), int(l.colour & 0xFF), 255) : white;   // (the spec's RRGGBB)
                    b.text(l.b, ix + aw + 6, iy, bw + 2, 11, col, kTextRegular);
                    ix += aw + bw + 22;
                }
            }
            // twoplayer: a second card without rows (TWO-PLAYER MODES' HOW IT WORKS, the host's wait): a block on the left under the
            // player's line, clear of the globe -- its title in the menu face, its lines (an 'i' line: a label and its value in
            // the spec's colour)
            if (content_.cards.size() >= 2 && !content_.cards[1].rows) {
                const Content::ScreenCard& c = content_.cards[1];
                float by = 127 + float(n) * step + 26;
                b.text(c.title, RX, by, 300, 13, white, kItalic);
                by += 22;
                for (const Content::ScreenLine& l : c.lines) {
                    if (by > 350) break;
                    if (l.kind == 'i') {
                        const float aw = b.width(l.a, 12, kTextRegular);
                        b.text(l.a, RX, by, aw + 2, 12, dim, kTextRegular);
                        const std::uint32_t col = l.colour ? rgba(int(l.colour >> 16 & 0xFF), int(l.colour >> 8 & 0xFF), int(l.colour & 0xFF), 255) : white;
                        b.text(l.b, RX + aw + 8, by, 300 - aw - 8, 12, col, kTextRegular);
                    } else {
                        b.text(l.a, RX, by, 300, 12, pale, kTextRegular);
                    }
                    by += 17;
                }
            } else if (content_.cards.size() >= 2) {   // the friends online: beside the globe, at the game's second bracket
                const Content::ScreenCard& fr = content_.cards[1];
                b.rect(548, 158, 2, 11, white);   // (stage 1 polish: the text inside the 640 page, its right edge at 616 -- 4:3 kept it at the screen's edge)
                b.rect(550, 163, 90, 1, faded(white, 0.6f));
                b.text(fr.title, 480, 145, 136, 12, white, kItalic | kAlignRight);   // (above the line: the globe is narrower there)
                float fy = 172;
                for (const Content::ScreenLine& l : fr.lines) {
                    if (fy > 300) break;
                    b.text(l.a.empty() ? l.b : l.a, 480, fy, 136, 11, l.kind == 'n' ? dim : white, kTextRegular | kAlignRight);
                    fy += 15;
                }
            }
            c_hint(content_.hint.empty() ? tick : content_.hint);   // (the original ticker's place: never over EA TRAX's corner)
        } else if (content_.wide) {   // a list screen (FIND GAMES): one card across, its tabs, the columns' names, the rows, the focused row's line
            const float WX0 = 18, WX1 = 622;
            card(WX0, Y0, WX1, card_h, content_.title);
            float tx0 = WX0 + 12;
            for (std::size_t k = 0; k < content_.screen_tabs.size(); ++k) {
                const bool on = k == content_.screen_tab;
                b.rect(tx0, Y0 + 30, 122, 18, on ? kFocusBar : rgba(20, 38, 79, 240));
                b.rect(tx0, Y0 + 46, 122, 2, on ? kAccent : rgba(42, 58, 102, 255));
                b.text(content_.screen_tabs[k], tx0, Y0 + 32, 122, 11, on ? kText : kTextSoft, kItalic | kAlignCentre);
                tx0 += 128;
            }
            if (!content_.tabs_right.empty()) b.text(content_.tabs_right, WX1 - 216, Y0 + 32, 200, 11, kTextSoft, kItalic | kAlignRight);
            for (std::size_t c = 0; c < content_.columns_head.size(); ++c) {
                const bool first = c == 0;
                const float cx = first ? WX0 + 16 : (c - 1 < content_.columns.size() ? content_.columns[c - 1] : WX1 - 16);
                const bool left = first || cx < 0;   // (a column at a negative x: left-aligned there)
                const float x = std::fabs(cx);
                b.text(content_.columns_head[c], left ? x : x - 120, Y0 + 56, 120, 9, rgba(142, 166, 211, 255), kTextSmall | (left ? 0 : kAlignRight));
            }
            const std::size_t shown = std::min<std::size_t>(n, 8);
            const std::size_t first = focus_ >= shown ? focus_ - shown + 1 : 0;
            for (std::size_t k = 0; k < shown && first + k < n; ++k) {
                const std::size_t i = first + k;
                const Row& r = (*rows)[i];
                const float y = Y0 + 70 + float(k) * 24;
                const bool on = focus_known_ && i == focus_;
                b.rect(WX0 + 4, y, WX1 - WX0 - 8, 22, on ? faded(kFocusBar, 0.86f + 0.14f * pulse) : (k % 2 ? rgba(23, 42, 87, 240) : rgba(20, 38, 79, 240)));
                if (on) b.rect(WX0 + 4, y, 4, 22, kAccent);
                b.text(r.label, WX0 + 16, y + 4, 150, 12, r.disabled ? kTextDim : kText, kTextRegular);
                for (std::size_t c = 0; c < r.values.size() && c < content_.columns.size(); ++c) {
                    std::string v = r.values[c];
                    std::uint32_t col = on ? kText : kTextSoft;
                    if (v.size() > 8 && v[0] == '#' && v[7] == ':') {
                        const std::uint32_t h = std::uint32_t(std::strtoul(v.substr(1, 6).c_str(), nullptr, 16));
                        col = rgba(int(h >> 16 & 0xFF), int(h >> 8 & 0xFF), int(h & 0xFF), 255);
                        v = v.substr(8);
                    }
                    const float cx = content_.columns[c];
                    if (cx < 0) b.text(v, -cx, y + 5, 190, 11, col, kTextRegular);
                    else b.text(v, cx - 200, y + 5, 200, 11, col, kTextRegular | kAlignRight);
                }
            }
            if (n && focus_known_ && focus_ < n) {   // the focused row's line under the list
                const float dy = Y0 + card_h - 42;
                b.rect(WX0 + 4, dy, WX1 - WX0 - 8, 36, rgba(10, 24, 60, 240));
                b.rect(WX0 + 4, dy, 3, 36, kAccent);
                const std::vector<std::string> lines = b.wrap((*rows)[focus_].description, WX1 - WX0 - 30, 10, kTextSmall, 2);
                for (std::size_t k = 0; k < lines.size(); ++k) b.text(lines[k], WX0 + 16, dy + 5 + 13.0f * float(k), WX1 - WX0 - 30, 10, kTextSoft, kTextSmall);
            }
            for (const Content::ScreenCard& c : content_.cards)   // (a list screen's cards: notes in the list's place, e.g. none found)
                for (std::size_t k = 0; k < c.lines.size() && !n; ++k)
                    b.text(c.lines[k].a, WX0 + 16, Y0 + 74 + 16.0f * float(k), WX1 - WX0 - 32, 11, kTextSoft, kTextRegular);
        } else if (content_.form) {   // CREATE GAME / GAME SETTINGS: the rows as a form (label, its value between arrows; an action a
                                      // button with the focused row's line beside it), the first card on the right
            const float FX0 = 18, FX1 = 352, rh2 = 24, gap2 = 4;
            b.rect(8, 76, 624, 318, rgba(8, 16, 36, 255));
            card(FX0, Y0, FX1, card_h, content_.title);
            float y = Y0 + 30;
            // (the rows and the button inside the card: a row's pitch 28 while they fit, else as much as fits -- ONLINE CUPS'
            //  row made nine; the focused row's line sits in the right card's foot, never over a row or the button)
            const float pitch = form_pitch(*rows, card_h), rowh = pitch - gap2, ty = (rowh - 12.0f) / 2.0f;
            for (std::size_t i = 0; i < n && i < 10; ++i) {
                const Row& r = (*rows)[i];
                const bool on = focus_known_ && i == focus_;
                if (r.kind == RowKind::kAction) {   // (the button: its line left, the label in the accent box)
                    y += 6;
                    b.rect(FX0 + 4, y, FX1 - FX0 - 8, rh2 + 6, rgba(20, 38, 79, 240));
                    if (on && focus_known_) {   // (the focused row's line: two lines where one is too short -- never shrunk; text-fit pass)
                        const std::vector<std::string> dl = b.wrap(r.description, 170, 10, kTextSmall, 2);
                        for (std::size_t k = 0; k < dl.size(); ++k)
                            b.text(dl[k], FX0 + 14, dl.size() > 1 ? y + 3 + 12.0f * float(k) : y + 9, 170, 10, kTextSoft, kTextSmall);
                    }
                    b.rect(FX1 - 128, y + 4, 116, rh2 - 2, on ? faded(kAccent, 0.85f + 0.15f * pulse) : rgba(150, 112, 30, 255));
                    b.text(r.label, FX1 - 128, y + 9, 116, 12, rgba(14, 20, 32, 255), kItalic | kAlignCentre);
                    y += rh2 + 6 + gap2;
                    continue;
                }
                b.rect(FX0 + 4, y, FX1 - FX0 - 8, rowh, on ? faded(kFocusBar, 0.86f + 0.14f * pulse) : (i % 2 ? rgba(23, 42, 87, 240) : rgba(20, 38, 79, 240)));
                if (on) b.rect(FX0 + 4, y, 4, rowh, kAccent);
                b.text(r.label, FX0 + 14, y + ty, 120, 12, r.disabled ? kTextDim : on ? kText : kTextSoft, kItalic);
                const std::string v = r.value < r.values.size() ? r.values[r.value] : std::string();
                const float cx0 = FX0 + 150, cx1 = FX1 - 10;
                const bool many = r.values.size() > 1 && !r.disabled;
                if (many) {
                    b.image(kImageArrowLeft, cx0, y + ty + 1, 7, 10, on ? kAccent : faded(kTextSoft, 0.6f));
                    b.image(kImageArrowRight, cx1 - 7, y + ty + 1, 7, 10, on ? kAccent : faded(kTextSoft, 0.6f));
                }
                b.text(v, cx0 + 10, y + ty, cx1 - cx0 - 20, 12, r.disabled ? kTextDim : kText, kTextRegular | kAlignCentre);
                y += pitch;
            }
            const bool form_line = n && focus_known_ && focus_ < n && (*rows)[focus_].kind != RowKind::kAction;
            if (!content_.cards.empty()) {   // (the game's card: its title -- the track -- and its lines)
                const Content::ScreenCard& c = content_.cards[0];
                const float RX0 = 366, RX1 = 622;
                card(RX0, Y0, RX1, card_h, c.title);
                float ly = Y0 + 34;
                for (const Content::ScreenLine& l : c.lines) {
                    if (ly > Y0 + card_h - (form_line ? 58.0f : 14.0f)) break;   // (above the focused row's line)
                    if (l.kind == 'i') {
                        b.text(l.a, RX0 + 12, ly, 110, 11, kTextSoft, kTextRegular);
                        b.text(l.b, RX0 + 120, ly, RX1 - RX0 - 132, 11, kText, kTextRegular | kAlignRight);
                        ly += 20;
                    } else {
                        const std::vector<std::string> lines = b.wrap(l.a, RX1 - RX0 - 24, 10, kTextSmall, 4);
                        for (const std::string& t : lines) { b.text(t, RX0 + 12, ly, RX1 - RX0 - 24, 10, kTextSoft, kTextSmall); ly += 13; }
                        ly += 6;
                    }
                }
            }
            if (form_line) {   // (the focused row's line: the right card's foot, over nothing of the rows or the button)
                const float RX0 = 366, RX1 = 622, dy = Y0 + card_h - 42;
                if (content_.cards.empty()) card(RX0, Y0, RX1, card_h, std::string());
                b.rect(RX0 + 4, dy, RX1 - RX0 - 8, 36, rgba(10, 24, 60, 240));
                b.rect(RX0 + 4, dy, 3, 36, kAccent);
                const std::vector<std::string> lines = b.wrap((*rows)[focus_].description, RX1 - RX0 - 30, 10, kTextSmall, 2);
                for (std::size_t k = 0; k < lines.size(); ++k) b.text(lines[k], RX0 + 16, dy + 5 + 13.0f * float(k), RX1 - RX0 - 30, 10, kTextSoft, kTextSmall);
            }
        } else if (content_.room && !content_.cards.empty()) {   // the ROOM: its players' card left (a car picture, the name, the car, the
                                                                 // ping), the game's cards right
            const Content::ScreenCard& pc = content_.cards[0];
            b.rect(8, 66, 624, 328, rgba(8, 16, 36, 255));   // (the game's own room table and its status line under it never read through)
            card(LX0, Y0, LX1, card_h, pc.title);
            float y = Y0 + 28;
            for (const Content::ScreenLine& l : pc.lines) {
                if (y + rh > Y0 + card_h - 4) break;
                if (l.kind != 'p') {   // (a note: waiting for players)
                    b.text(l.a, LX0 + 16, y + 6, LX1 - LX0 - 32, 10, kTextSoft, kTextSmall);
                    y += 22;
                    continue;
                }
                b.rect(LX0 + 4, y, LX1 - LX0 - 8, rh, rgba(20, 38, 79, 240));
                if (!l.pic.empty()) b.image(l.pic.c_str(), LX0 + 10, y + 4, 64, 32, rgba(255, 255, 255, 255));
                const float tx = l.pic.empty() ? LX0 + 16 : LX0 + 82;
                b.text(l.a, tx, y + 4, LX1 - tx - 70, 15, kText, kItalic);
                b.text(l.b, tx, y + 23, LX1 - tx - 70, 10, kTextSoft, kTextSmall);
                std::string v = l.c;
                std::uint32_t col = kTextSoft;
                if (v.size() > 8 && v[0] == '#' && v[7] == ':') {
                    const std::uint32_t h = std::uint32_t(std::strtoul(v.substr(1, 6).c_str(), nullptr, 16));
                    col = rgba(int(h >> 16 & 0xFF), int(h >> 8 & 0xFF), int(h & 0xFF), 255);
                    v = v.substr(8);
                }
                b.text(v, LX1 - 76, y + 13, 64, 11, col, kTextRegular | kAlignRight);
                y += rh + gap;
            }
            float cy = Y0;
            for (std::size_t ci = 1; ci < content_.cards.size(); ++ci) {   // the game's cards right, stacked
                const Content::ScreenCard& c = content_.cards[ci];
                const float RX0 = 340, RX1 = 622;
                bool chat = false;
                for (const Content::ScreenLine& l : c.lines) chat = chat || l.kind == 'm' || l.kind == 'e';
                if (chat || (c.lines.empty() && ci + 1 == content_.cards.size())) {   // (the chat: to the bottom, its newest lines)
                    const float h = Y0 + card_h - cy;
                    if (h < 60) break;
                    card(RX0, cy, RX1, h, c.title);
                    float by = cy + h - 8;
                    for (auto it = c.lines.rbegin(); it != c.lines.rend(); ++it) {
                        const Content::ScreenLine& l = *it;
                        if (l.kind == 'e') {   // (the typed line, in its box at the bottom)
                            by -= 18;
                            b.rect(RX0 + 8, by - 2, RX1 - RX0 - 16, 17, rgba(28, 44, 82, 255));
                            b.rect(RX0 + 8, by - 2, 3, 17, kAccent);
                            b.text(l.a, RX0 + 16, by + 1, RX1 - RX0 - 30, 11, kText, kTextRegular);
                            by -= 4;
                            continue;
                        }
                        if (l.kind != 'm') continue;
                        by -= 15;
                        if (by < cy + 28) break;
                        const float nw = std::min(90.0f, b.width(l.a + ":", 11, kTextRegular) + 6);
                        b.text(l.a + ":", RX0 + 12, by, nw, 11, kAccent, kTextRegular);
                        b.text(l.b, RX0 + 12 + nw, by, RX1 - RX0 - 24 - nw, 11, kText, kTextRegular);
                    }
                    break;
                }
                float h = 26 + 8;
                for (const Content::ScreenLine& l : c.lines) h += l.kind == 'n' ? 14 : 20;
                if (cy + h > Y0 + card_h) h = Y0 + card_h - cy;
                if (h < 40) break;
                card(RX0, cy, RX1, h, c.title);
                float ly = cy + 30;
                for (const Content::ScreenLine& l : c.lines) {
                    if (ly > cy + h - 12) break;
                    const std::uint32_t col = l.colour ? rgba(int(l.colour >> 16 & 0xFF), int(l.colour >> 8 & 0xFF), int(l.colour & 0xFF), 255) : kText;
                    if (l.kind == 'i') {
                        b.text(l.a, RX0 + 12, ly, 120, 11, kTextSoft, kTextRegular);
                        b.text(l.b, RX0 + 130, ly, RX1 - RX0 - 142, 11, col, kTextRegular | kAlignRight);
                        ly += 20;
                    } else {
                        b.text(l.a, RX0 + 12, ly, RX1 - RX0 - 24, 9, kTextSoft, kTextSmall);
                        ly += 14;
                    }
                }
                cy += h + 14;
            }
        } else {
            card(LX0, Y0, LX1, card_h, content_.title);
            for (std::size_t i = 0; i < n && i < 6; ++i) {
                const Row& r = (*rows)[i];
                const float y = Y0 + 28 + float(i) * (rh + gap);
                const bool on = focus_known_ && i == focus_;
                b.rect(LX0 + 4, y, LX1 - LX0 - 8, rh, on ? faded(kFocusBar, 0.86f + 0.14f * pulse) : (i % 2 ? rgba(23, 42, 87, 240) : rgba(20, 38, 79, 240)));
                if (on) b.rect(LX0 + 4, y, 4, rh, kAccent);
                b.text(r.label, LX0 + 16, y + 4, LX1 - LX0 - 32, 15, r.disabled ? kTextDim : on ? kText : kTextSoft, kItalic);
                b.text(r.description, LX0 + 16, y + 23, LX1 - LX0 - 32, 10, r.disabled ? kTextDim : kTextSoft, kTextSmall);
            }
            float cy = Y0;
            for (const Content::ScreenCard& c : content_.cards) {   // the side cards, stacked
                const float RX0 = 340, RX1 = 622;
                float h = 26 + 8;
                for (const Content::ScreenLine& l : c.lines) h += l.kind == 'd' ? 26 : l.kind == 'n' ? 14 : 20;
                const std::size_t card_rows = c.rows && n > 6 ? std::min<std::size_t>(n - 6, 6) : 0;
                h += 26.0f * float(card_rows);
                if (cy + h > Y0 + card_h) h = Y0 + card_h - cy;
                if (h < 40) break;
                card(RX0, cy, RX1, h, c.title);
                float ly = cy + 30;
                for (std::size_t k = 0; k < card_rows; ++k) {   // (the screen's rows past six: a friend each -- a dot of its colour, its status)
                    const std::size_t i = 6 + k;
                    const Row& r = (*rows)[i];
                    const bool on = focus_known_ && i == focus_;
                    b.rect(RX0 + 4, ly - 4, RX1 - RX0 - 8, 22, on ? faded(kFocusBar, 0.86f + 0.14f * pulse) : rgba(20, 38, 79, 240));
                    if (on) b.rect(RX0 + 4, ly - 4, 4, 22, kAccent);
                    const std::uint32_t dc = r.values.empty() ? 0u : std::uint32_t(std::strtoul(r.values[0].c_str(), nullptr, 16));
                    b.rect(RX0 + 14, ly + 3, 7, 7, rgba(int(dc >> 16 & 0xFF), int(dc >> 8 & 0xFF), int(dc & 0xFF), 255));
                    b.text(r.label, RX0 + 28, ly, 110, 12, kText, kTextRegular);
                    b.text(r.description, RX0 + 140, ly + 1, RX1 - RX0 - 152, 10, on ? kText : kTextSoft, kTextSmall | kAlignRight);
                    ly += 26;
                }
                for (const Content::ScreenLine& l : c.lines) {
                    if (ly > cy + h - 12) break;
                    const std::uint32_t col = l.colour ? rgba(int(l.colour >> 16 & 0xFF), int(l.colour >> 8 & 0xFF), int(l.colour & 0xFF), 255) : kText;
                    if (l.kind == 'i') {
                        b.text(l.a, RX0 + 12, ly, 120, 11, kTextSoft, kTextRegular);
                        b.text(l.b, RX0 + 130, ly, RX1 - RX0 - 142, 11, col, kTextRegular | kAlignRight);
                        ly += 20;
                    } else if (l.kind == 'd') {
                        b.rect(RX0 + 4, ly - 4, RX1 - RX0 - 8, 22, rgba(20, 38, 79, 240));
                        b.rect(RX0 + 12, ly + 3, 7, 7, col);
                        b.text(l.a, RX0 + 26, ly, 110, 12, kText, kTextRegular);
                        b.text(l.b, RX0 + 140, ly + 1, RX1 - RX0 - 152, 10, kTextSoft, kTextSmall | kAlignRight);
                        ly += 26;
                    } else {
                        b.text(l.a, RX0 + 12, ly, RX1 - RX0 - 24, 9, kTextSoft, kTextSmall);
                        ly += 14;
                    }
                }
                cy += h + 14;
            }
        }
        // [menus hook] EA TRAX's popup drawn without its words (RESULTS over a race frame): the song's words drawn in the panel
        // as the game lays them -- the artist, the title, the album, black on its light face, left of its TRAX tab; sizes,
        // widths and lines measured from the game's own (the front end's popup at 1080p: the artist's capitals 28 px from
        // y 923, the title's from 964, the album's from 997, each from x 211 -- 67 units into the panel; the artist 1.47 x
        // our regular face's size and 1.25 its width, the title and album 1.5 x and 1.15)
        if (song_shown_ && !song_text_ && content_.song_words.size() == 3 && song_drawn_[2] > song_drawn_[0]) {
            const float px = song_drawn_[0] + 67, pw = song_drawn_[2] - 30 - px, py = song_drawn_[1];
            const std::uint32_t ink = rgba(0, 0, 0, 255);
            if (pw > 20) {
                const std::size_t first = out.size();   // (no outline -- the game's words have none; past the 4:3 box as its panel)
                b.text(content_.song_words[0], px, py + 4.2f, pw, 22.0f, ink, kTextRegular | kNoOutline);
                b.text(content_.song_words[1], px, py + 21.7f, pw, 19.5f, ink, kTextRegular | kNoOutline);
                b.text(content_.song_words[2], px, py + 35.4f, pw, 19.5f, ink, kTextRegular | kNoOutline);
                for (std::size_t k = first; k < out.size(); ++k) {
                    out[k].wide = true;
                    out[k].stretch = k == first ? 1.25f : 1.15f;
                }
            }
        }
        // the key strip: the device's own glyphs (promptstyle, 2026-12-16: the port's outlined glyphs on every
        // device -- a keyboard's the keys bound to the button, the Enter key's icon, a key's name in its outlined cap; no
        // filled caps); "l1+r1": two glyphs side by side; a key without a glyph: its name in a thin outlined box
        // (the song popup's corner left free: the strip starts past its box as it lands at this aspect -- every prompt kept
        //  beside it, lay_keys leaving out the least important only when they cannot all fit; owner 2026-12-18)
        const float kx = song ? std::clamp(song->x1, 0.0f, 420.0f) : 0.0f;
        if (!content_.fullframe) b.rect(kx, 396, 640 - kx, 52, rgba(21, 25, 31, 255));   // (opaque: the game's own prompt bar under it never reads through; fullframe: the game's bar shows, its words withheld)
        // (the shared frame's layout, b3settings/frame.h: the same places as before; a word "~..." dimmed -- an action not
        //  available now, its reason after it)
        key_hits_.clear();
        std::vector<frame::KeyIn> lay;
        const auto parts = [](const std::string& g) {
            std::vector<std::string> o;
            for (std::size_t a = 0; a <= g.size();) {
                const std::size_t z = std::min(g.find('+', a), g.size());
                if (z > a) o.push_back(g.substr(a, z - a));
                a = z + 1;
            }
            return o;
        };
        // (the code keypad on a keyboard: its keys are the typed ones -- Esc, Backspace, Enter -- not the keys bound to the
        //  pad's buttons: the spec's key names in the name box; the shots, 2026-12-18)
        const bool named_keys = content_.grid_cols != 0 && content_.prompt_device == Content::PromptDevice::kKeyboard;
        const auto glyphs_w = [&](const Content::ScreenKey& k) {   // (0: no glyph -- the name box's width instead)
            if (named_keys && !k.key.empty()) return b.width(k.key, 11, kTextSmall) + 10;
            float w = 0;
            for (const std::string& p : parts(k.glyph)) {
                const float pw = b.width(p, 15, kGlyph);
                if (pw <= 0) return b.width(k.key, 11, kTextSmall) + 10;
                w += (w > 0 ? 3.0f : 0.0f) + pw;
            }
            return w > 0 ? w : b.width(k.key, 11, kTextSmall) + 10;
        };
        for (const Content::ScreenKey& k : content_.keys)
            lay.push_back({glyphs_w(k), b.width(frame::shown_word(k.word), 13, kTextRegular), k.right,
                           frame::short_word(k.word).empty() ? 0.0f : b.width(frame::short_word(k.word), 13, kTextRegular)});
        const std::vector<frame::KeyAt> at = frame::lay_keys(lay, song ? std::max(34.0f, song->x1 + 14) : 34, 612);
        for (std::size_t i = 0; i < content_.keys.size(); ++i) {
            const Content::ScreenKey& k = content_.keys[i];
            if (!at[i].shown) continue;   // (no room beside EA TRAX's popup: the least important key left out while it shows)
            const float x = at[i].x, tx = at[i].word_x, kw = lay[i].key_w, ww = at[i].word ? (at[i].short_word ? lay[i].short_w : lay[i].word_w) : 0.0f;   // (no room: the cap alone)
            const std::string word = at[i].short_word ? frame::short_word(k.word) : frame::shown_word(k.word);
            const bool dim = frame::dimmed(k.word);
            const std::uint32_t col = dim ? rgba(90, 112, 140, 255) : rgba(111, 176, 218, 255);
            bool drawn = false;
            {
                float gx = x;
                const std::vector<std::string> ps = parts(k.glyph);
                bool all = !ps.empty() && !(named_keys && !k.key.empty());
                for (const std::string& p : ps) all = all && b.width(p, 15, kGlyph) > 0;
                if (all) {
                    for (const std::string& p : ps) {
                        const float gw = b.width(p, 15, kGlyph);
                        b.image((std::string(kGlyphPrefix) + p).c_str(), gx, 410, gw, 15, col);
                        gx += gw + 3;
                    }
                    drawn = true;
                }
            }
            if (!drawn) {   // (no glyph: the key's name in a thin outlined box, as the glyphs' caps)
                b.rect(x, 409, kw, 1, col); b.rect(x, 426, kw, 1, col); b.rect(x, 409, 1, 18, col); b.rect(x + kw - 1, 409, 1, 18, col);
                b.text(k.key, x, 411, kw, 11, col, kTextSmall | kAlignCentre);
            }
            if (at[i].word) b.text(word, tx, 410, ww + 2, 13, col, kTextRegular);
            key_hits_.push_back({std::min(x, tx) - 4, std::max(x + kw, tx + ww) + 4, k.glyph});
        }
        // our own heading (semodern; shared: any full screen with "logo" / "heading" lines) -- drawn as the game's heading
        // draws them (kGameHeading: its fonts, sizes, slants, outline, shadow and gradients; placed where it places them:
        // the word's glyphs from x 30 at y 26.75, the title's ending at x 607 at y 33.8); the game's heading texts are
        // withheld under such a screen (pcpage own_heading)
        if (!content_.logo.empty()) b.text(content_.logo, 30, 26.75f, 320, 36.4f, rgba(255, 255, 255, 255), kGameHeading | kHeadingFont);
        if (!content_.heading.empty()) b.text(content_.heading, 300, 33.8f, 297.4f, 22.8f, rgba(255, 255, 255, 255), kGameHeading | kAlignRight);   // (its glyphs' tops end at 604.7: 597.4 + the lean)
        return out;
    }
    if (content_.grid_cols) {   // a keypad: wider, centred; the entry, the keys, the focused key's description, the prompts
        const std::vector<Row>* rows = tab_rows();
        const std::size_t n = rows ? rows->size() : 0, cols = content_.grid_cols;
        const float KX0 = 150, KX1 = 490, KY0 = 84, kh = 22, gap = 3;
        const std::size_t full = n / cols, tail = n % cols, nrows = full + (tail ? 1 : 0);
        const float keys_y = KY0 + 26 + 40, desc_y = keys_y + float(nrows) * (kh + gap) + 6, desc_h = 34, bar_y = desc_y + desc_h + 4;
        b.rect(KX0 - 2, KY0 - 2, KX1 - KX0 + 4, bar_y + 18 + 4 - KY0, rgba(10, 22, 50, 255));
        b.rect(KX0, KY0, KX1 - KX0 - 26, 24, kTitleBar, kRectSlant | kRectShade);
        b.rect(KX1 - 24, KY0, 9, 24, kAccent, kRectSlant);
        b.rect(KX1 - 12, KY0, 6, 24, rgba(255, 176, 32, 150), kRectSlant);
        b.text(content_.title, KX0 + 12, KY0 + 5, KX1 - KX0 - 48, 15, kText, kItalic);
        b.rect(KX0 + 10, KY0 + 30, KX1 - KX0 - 20, 30, rgba(6, 14, 34, 255));
        b.rect(KX0 + 10, KY0 + 58, KX1 - KX0 - 20, 2, kAccent);
        b.text(content_.entry, KX0 + 10, KY0 + 34, KX1 - KX0 - 20, 22, kText, kTextLarge | kAlignCentre);
        const float pulse = 0.5f + 0.5f * std::sin(clock_ * 4.0f);
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t r = i / cols, c = i % cols, w_n = r < full ? cols : tail;
            const float kw = (KX1 - KX0 - 20 - gap * float(w_n - 1)) / float(w_n);
            const float x = KX0 + 10 + float(c) * (kw + gap), y = keys_y + float(r) * (kh + gap);
            const bool on = focus_known_ && i == focus_;
            const Row& row = (*rows)[i];
            b.rect(x, y, kw, kh, on ? faded(kAccent, 0.86f + 0.14f * pulse) : row.disabled ? rgba(20, 34, 70, 230) : rgba(28, 52, 104, 240));
            b.text(row.label, x, y + 3, kw, 15, on ? rgba(16, 24, 40, 255) : row.disabled ? kTextDim : kText, kTextRegular | kAlignCentre);
        }
        b.rect(KX0 + 2, desc_y, KX1 - KX0 - 4, desc_h, rgba(10, 24, 60, 240));
        b.rect(KX0 + 2, desc_y, 3, desc_h, kAccent);
        if (rows && focus_known_ && focus_ < n) {
            const std::vector<std::string> lines = b.wrap((*rows)[focus_].description, KX1 - KX0 - 22, 10, kTextSmall, 2);
            for (std::size_t k = 0; k < lines.size(); ++k) b.text(lines[k], KX0 + 12, desc_y + 5 + 12.5f * float(k), KX1 - KX0 - 22, 10, kTextSoft, kTextSmall);
        }
        b.rect(KX0, bar_y, KX1 - KX0, 18, rgba(8, 18, 46, 240));
        struct P { const char* glyph; std::string word; };
        const Content::Words& w = content_.words;
        // (a keyboard types into it: its own keys, not the pad's buttons as mapped to keys (Square read as V): Enter DONE,
        // Backspace DELETE, Esc closes; live test 2026-12-13)
        const bool keys = content_.prompt_device == Content::PromptDevice::kKeyboard;
        const P pad[] = {{"dpad-ud", w.move}, {"cross", content_.grid_words[0]}, {"square", content_.grid_words[1]}, {"start", content_.grid_words[2]}};
        const P kb[] = {{"Enter", content_.grid_words[2]}, {"Backspace", content_.grid_words[1]}};
        float x = KX0 + 8;
        for (const P& p : keys ? std::vector<P>(std::begin(kb), std::end(kb)) : std::vector<P>(std::begin(pad), std::end(pad))) {
            if (p.word.empty()) continue;
            if (keys) {   // (the key's name, then its word)
                const float kw = b.width(p.glyph, 10, kTextSmall);
                b.text(p.glyph, x, bar_y + 4, kw + 1, 10, kText, kTextSmall);
                x += kw + 5;
            } else {
                const float gw = b.width(p.glyph, 12, kGlyph);
                b.image((std::string(kGlyphPrefix) + p.glyph).c_str(), x, bar_y + 3, gw, 12, kText);
                x += gw + 4;
            }
            b.text(p.word, x, bar_y + 4, b.width(p.word, 10, kTextSmall) + 1, 10, kTextSoft, kTextSmall);
            x += b.width(p.word, 10, kTextSmall) + 12;
        }
        const float tw = b.width(w.close, 10, kTextSmall);
        if (keys) {
            const float kw = b.width("Esc", 10, kTextSmall);
            b.text("Esc", KX1 - 8 - tw - 5 - kw, bar_y + 4, kw + 1, 10, kText, kTextSmall);
        } else {
            const float gw = b.width("triangle", 12, kGlyph);
            b.image((std::string(kGlyphPrefix) + "triangle").c_str(), KX1 - 8 - tw - 4 - gw, bar_y + 3, gw, 12, kText);
        }
        b.text(w.close, KX1 - 8 - tw, bar_y + 4, tw + 1, 10, kAccent, kTextSmall);
        return out;
    }
    constexpr float X0 = kPanelX0, X1 = kPanelX1, Y0 = kPanelY0;
    constexpr float kRh = kPanelRowH, kLabelX = X0 + 14, kCx0 = X0 + kPanelValueX, kCx1 = X1 - 8, kSw = 16.0f;
    const std::vector<Row>* rows = tab_rows();
    const std::size_t n = rows ? rows->size() : 0;
    const std::size_t end = std::min(n, scroll_ + kVisible);
    const float list_y = Y0 + 32;
    const float list_h = kRh * float(end - std::min(scroll_, end));

    if (content_.note || content_.opaque)   // (opaque under it all: nothing of the page behind reads through)
        b.rect(X0 - 2, Y0 - 2, X1 - X0 + 4, list_y + list_h + 8 + 4 + 56 + 4 + 18 + 4 - Y0, rgba(10, 22, 50, 255));
    // the title: a slanted blue bar with the title in the heading face, the warm stripes after it
    b.rect(X0, Y0, X1 - X0 - 26, 24, kTitleBar, kRectSlant | kRectShade);
    b.rect(X1 - X0 - 24 + X0, Y0, 9, 24, kAccent, kRectSlant);
    b.rect(X1 - X0 - 12 + X0, Y0, 6, 24, rgba(255, 176, 32, 150), kRectSlant);
    // (the game's heading face has no digits: a title with one, PLAYER 2 CAR PAINT, in the menu face)
    const bool digits = content_.title_menu_face || content_.title.find_first_of("0123456789") != std::string::npos;
    b.text(content_.title, X0 + 12, Y0 + (digits ? 5.0f : 3.0f), X1 - X0 - 48, digits ? 15.0f : 19.0f, kText, digits ? kItalic : kHeadingFont);

    // the rows' panel
    b.rect(X0, list_y - 4, X1 - X0, list_h + 8, kPanel);
    b.rect(X0, list_y - 4, X1 - X0, 1, kPanelEdge);
    b.rect(X0, list_y + list_h + 3, X1 - X0, 1, kPanelEdge);
    const float pulse = 0.5f + 0.5f * std::sin(clock_ * 4.0f);
    for (std::size_t i = std::min(scroll_, end); i < end; ++i) {
        const Row& r = (*rows)[i];
        const float y = list_y + kRh * float(i - scroll_);
        const bool focused = focus_known_ && i == focus_;
        if (r.kind == RowKind::kSection) {
            b.text(r.label, X0 + 8, y + 7, X1 - X0 - 16, 11, kAccent, kTextSmall);
            continue;
        }
        if (focused) {
            b.rect(X0 + 2, y + 1, X1 - X0 - 4, kRh - 2, faded(kFocusBar, 0.86f + 0.14f * pulse), kRectSlant | kRectShade);
            b.rect(X0 + 2, y + 1, 7, kRh - 2, kAccent, kRectSlant);
        }
        const std::uint32_t label = r.disabled ? kTextDim : focused ? kText : kTextSoft;
        b.text(r.label, kLabelX, y + 4, kCx0 - kLabelX - 8 - (r.swatch >= 0 ? kSw + 4 : 0.0f), 13, label, kItalic);
        if (r.swatch >= 0) {   // the colour the row makes (as the page's rows)
            const float sx = kCx0 - kSw - 4;
            const std::uint32_t c = rgba(int(r.swatch >> 16 & 0xFF), int(r.swatch >> 8 & 0xFF), int(r.swatch & 0xFF), r.disabled ? 110 : 255);
            b.rect(sx - 1, y, kSw + 2, kRh, rgba(255, 255, 255, r.disabled ? 40 : 90));
            b.rect(sx, y + 1, kSw, kRh - 2, c);
        }
        const float bx0 = kCx0 + 16, bx1 = kCx1 - 16;
        const std::uint32_t value_c = r.disabled ? kTextDim : kText;
        const std::uint32_t arrow_c = r.disabled ? kTextDim : focused ? kText : kTextSoft;
        switch (r.kind) {
        case RowKind::kToggle: {
            const bool on = r.value != 0;
            const float tw = 34, th = kRh - 10, tx = kCx1 - tw, ty = y + 5;
            const std::string shown = on ? (r.values.size() > 1 ? r.values[1] : "On") : (!r.values.empty() ? r.values[0] : "Off");
            b.text(shown, kCx0, y + 4, tx - kCx0 - 6, 12, value_c, kItalic | kAlignRight);
            b.rect(tx, ty, tw, th, on && !r.disabled ? rgba(255, 176, 32, 235) : kTrack);
            b.rect(tx, ty, tw, 1, rgba(255, 255, 255, 60));
            const float knob = th - 4;
            b.rect(on ? tx + tw - knob - 2 : tx + 2, ty + 2, knob, knob, r.disabled ? kTextDim : on ? kText : kFillIdle);
            break;
        }
        case RowKind::kChoice:
        case RowKind::kSlider: {
            const std::size_t count = value_count(r);
            const bool lo = !r.disabled && r.value > 0, hi = !r.disabled && r.value + 1 < count;
            b.image(kImageArrowLeft, kCx0 + 3, y + 5, 7, 11, lo ? arrow_c : faded(arrow_c, 0.3f));
            b.image(kImageArrowRight, kCx1 - 10, y + 5, 7, 11, hi ? arrow_c : faded(arrow_c, 0.3f));
            const std::string shown = r.kind == RowKind::kSlider ? r.level_text : r.value < r.values.size() ? r.values[r.value] : std::string();
            const bool chips = !r.chips.empty() && r.chips.size() == count;
            b.text(shown, bx0, y + (chips ? 1.0f : 2.0f), bx1 - bx0, chips ? 11.0f : 12.0f, value_c, kItalic | kAlignCentre);
            const float by = y + kRh - 5;
            if (chips) {   // the ready colours in a row, the chosen one larger and outlined
                const float gap = 2.0f, seg = (bx1 - bx0 + gap) / float(count);
                for (std::size_t k = 0; k < count; ++k) {
                    const std::int32_t v = r.chips[k];
                    const std::uint32_t c = rgba(int(v >> 16 & 0xFF), int(v >> 8 & 0xFF), int(v & 0xFF), r.disabled ? 110 : 255);
                    const float x = bx0 + seg * float(k), w = seg - gap;
                    if (v < 0) {   // paint2: Game (no colour of its own): an empty box
                        const std::uint32_t e = k == r.value ? (focused ? kAccent : kText) : kTextSoft;
                        const float hh = k == r.value ? 9.0f : 5.0f, yy = k == r.value ? by - 4 : by - 1;
                        b.rect(x, yy, w, 1, e);
                        b.rect(x, yy + hh - 1, w, 1, e);
                        b.rect(x, yy, 1, hh, e);
                        b.rect(x + w - 1, yy, 1, hh, e);
                        continue;
                    }
                    if (k == r.value) {
                        b.rect(x - 1, by - 4, w + 2, 9, focused ? kAccent : kText);
                        b.rect(x, by - 3, w, 7, c);
                    } else {
                        b.rect(x, by - 1, w, 4, c);
                    }
                }
            } else if (r.kind == RowKind::kSlider) {
                b.rect(bx0, by, bx1 - bx0, 3, kTrack);
                const float t = count > 1 ? float(r.value) / float(count - 1) : 0.0f;
                b.rect(bx0, by, (bx1 - bx0) * t, 3, r.disabled ? kTextDim : focused ? kFill : kFillIdle);
                b.rect(bx0 + (bx1 - bx0) * t - 2, by - 2, 4, 7, r.disabled ? kTextDim : kText);
            } else if (count > 0) {
                const float gap = 2.0f, seg = (bx1 - bx0 + gap) / float(count);
                for (std::size_t k = 0; k < count; ++k)
                    b.rect(bx0 + seg * float(k), by, seg - gap, 3, k == r.value ? (r.disabled ? kTextDim : focused ? kFill : kFillIdle) : kTrack);
            }
            break;
        }
        case RowKind::kAction: {   // paint2: a button (COLOUR PICKER, FACTORY COLOURS)
            const std::string v = r.values.empty() ? std::string() : r.values[0];
            const float tw = 84, tx = kCx1 - tw, ty = y + 3;
            b.rect(tx, ty, tw, kRh - 6, r.disabled ? kTrack : focused ? kAccent : rgba(26, 60, 136, 240), kRectSlant | kRectShade);
            b.text(v, tx + 4, ty + 2, tw - 10, kRh - 10, focused && !r.disabled ? rgba(16, 20, 40, 255) : value_c, kItalic | kAlignCentre | kNoOutline);
            break;
        }
        case RowKind::kSection:
            break;
        }
    }

    const float desc_y = list_y + list_h + 8;
    const Content::Picker& pk = content_.picker;
    float desc_h = 56;
    if (pk.on) {   // paint2: the colour picker in the description's place: the square, the hue bar, the colour
        const PickerBoxes pb = picker_boxes(desc_y);
        desc_h = pb.sq[1] + pb.sq[3] + 6 - desc_y;
        b.rect(X0, desc_y, X1 - X0, desc_h, rgba(10, 24, 60, 230));
        b.rect(X0, desc_y, 3, desc_h, kAccent);
        int rgb[3];
        constexpr int kCx = 24, kCy = 12;   // the square's cells (saturation across, brightness down)
        for (int j = 0; j < kCy; ++j)
            for (int i = 0; i < kCx; ++i) {
                hsv_to_rgb(pk.h, (float(i) + 0.5f) / kCx, 1.0f - (float(j) + 0.5f) / kCy, rgb);
                b.rect(pb.sq[0] + pb.sq[2] * float(i) / kCx, pb.sq[1] + pb.sq[3] * float(j) / kCy, pb.sq[2] / kCx + 0.5f, pb.sq[3] / kCy + 0.5f,
                       rgba(rgb[0], rgb[1], rgb[2]));
            }
        constexpr int kBar = 36;
        for (int j = 0; j < kBar; ++j) {
            hsv_to_rgb(360.0f * (float(j) + 0.5f) / kBar, 1.0f, 1.0f, rgb);
            b.rect(pb.bar[0], pb.bar[1] + pb.bar[3] * float(j) / kBar, pb.bar[2], pb.bar[3] / kBar + 0.5f, rgba(rgb[0], rgb[1], rgb[2]));
        }
        // the markers: a ring at the saturation / brightness, a line across the bar at the hue
        const float mx = pb.sq[0] + pb.sq[2] * pk.s, my = pb.sq[1] + pb.sq[3] * (1.0f - pk.v);
        const std::uint32_t ring = pk.v > 0.6f ? rgba(16, 20, 40) : kText;
        b.rect(mx - 4, my - 4, 8, 2, ring);
        b.rect(mx - 4, my + 2, 8, 2, ring);
        b.rect(mx - 4, my - 4, 2, 8, ring);
        b.rect(mx + 2, my - 4, 2, 8, ring);
        const float hy = pb.bar[1] + pb.bar[3] * pk.h / 360.0f;
        b.rect(pb.bar[0] - 3, hy - 1, pb.bar[2] + 6, 3, kText);
        hsv_to_rgb(pk.h, pk.s, pk.v, rgb);
        const float px = pb.bar[0] + pb.bar[2] + 10, pw = X1 - 10 - px;
        b.rect(px - 1, pb.sq[1] - 1, pw + 2, pb.sq[3] + 2, rgba(255, 255, 255, 90));
        b.rect(px, pb.sq[1], pw, pb.sq[3], rgba(rgb[0], rgb[1], rgb[2]));
        if (pk.fine) b.text(content_.words.fine, px, pb.sq[1] + pb.sq[3] - 12, pw, 10, kAccent, kTextSmall | kAlignCentre);
    } else {   // the focused row's description (four small lines)
    b.rect(X0, desc_y, X1 - X0, desc_h, rgba(10, 24, 60, 220));
    b.rect(X0, desc_y, 3, desc_h, kAccent);
    }
    if (!pk.on && rows && focus_known_ && focus_ < n) {
        const bool big = content_.big_description;
        const float lh = big ? 13 : 10, w = X1 - X0 - 18;
        const std::vector<std::string> lines = b.wrap((*rows)[focus_].description, w, lh, big ? kTextRegular : kTextSmall, big ? 3 : 4);
        for (std::size_t k = 0; k < lines.size(); ++k)
            b.text(lines[k], X0 + 10, desc_y + 4 + (big ? 16.5f : 12.5f) * float(k), w, lh, big ? kText : kTextSoft, big ? kTextRegular : kTextSmall);
    }

    // the prompt bar: MOVE, CHANGE or CHOOSE, and Back (CLOSE AND SAVE) at the right
    {
        const float y = desc_y + desc_h + 4, h = 18;
        b.rect(X0, y, X1 - X0, h, rgba(8, 18, 46, 220));
        const Content::Words& w = content_.words;
        const Row* row = rows && focus_known_ && focus_ < n ? &(*rows)[focus_] : nullptr;
        struct Prompt { const char* glyph; std::string word; };
        std::vector<Prompt> left{{"dpad-ud", w.move}};
        if (row && !row->disabled && (row->kind == RowKind::kChoice || row->kind == RowKind::kSlider)) left.push_back({"dpad-lr", w.change});
        if (row && !row->disabled && (row->kind == RowKind::kToggle || row->kind == RowKind::kAction)) left.push_back({"cross", w.choose});
        Prompt right{"triangle", w.close};
        if (content_.note) { left.clear(); right = {"", ""}; }   // (a note: nothing to press)
        if (content_.big_description && n == 1 && !content_.note) {   // (a message with one answer: CHOOSE only)
            left.erase(std::remove_if(left.begin(), left.end(), [](const Prompt& p) { return std::string(p.glyph) == "dpad-ud"; }), left.end());
            right = {"", ""};
        }
        if (pk.on) {   // paint2: the picker's controls
            left = {{"l1", w.hue}, {"dpad-lr", w.shade}, {"square", w.fine}, {"cross", w.accept}};
            right = {"triangle", w.cancel};
        }
        // promptstyle (2026-12-16): the page's prompt style -- the words in sentence case and the game bar's
        // face, glyphs and words in the prompt blue
        for (Prompt& p : left) p.word = sentence_case(p.word);
        right.word = sentence_case(right.word);
        const std::uint32_t prompt_c = rgba(111, 176, 218, 255);
        const float gh0 = 13, th0 = 12, x0 = X0 + 8, x1 = X1 - 8;
        const auto pw = [&](const Prompt& p, float k) { return b.width(p.glyph, gh0 * k, kGlyph) + 4 * k + b.width(p.word, th0 * k, kTextRegular); };
        const auto total = [&](float k) {
            float t = pw(right, k) + 12 * k;
            for (const Prompt& p : left) t += pw(p, k) + 10 * k;
            return t;
        };
        float k = 1.0f;
        while (k > 0.7f && total(k) > x1 - x0) k -= 0.05f;
        while (left.size() > 1 && total(k) > x1 - x0) left.erase(left.begin());   // MOVE goes first
        const auto draw = [&](const Prompt& p, float x, std::uint32_t c) {
            const float gh = gh0 * k, th = th0 * k, gw = b.width(p.glyph, gh, kGlyph);
            b.image((std::string(kGlyphPrefix) + p.glyph).c_str(), x, y + (h - gh) * 0.5f, gw, gh, prompt_c);
            x += gw + 4 * k;
            b.text(p.word, x, y + (h - th) * 0.5f, b.width(p.word, th, kTextRegular) + 1, th, c, kTextRegular);
        };
        float x = x0;
        for (const Prompt& p : left) {
            draw(p, x, prompt_c);
            x += pw(p, k) + 10 * k;
        }
        if (*right.glyph) draw(right, x1 - pw(right, k), prompt_c);
    }
    return out;
}

}  // namespace b3settings
