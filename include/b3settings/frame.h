// b3settings/frame.h -- the online screens' shared frame (online-menu-redesign §5 round 3, review): the pieces every
// style (A, C, the hybrid) draws the same way. Pure layout and state, no drawing: menu.cpp draws them.
//   - the key strip: left keys from the left, right keys from the right; a key's word starting "~" is an action not
//     available now (drawn dimmed, the reason after it: "~Start: waiting for Max")
//   - the now-playing slot: one line, top right under the heading, shown around a song change only (kShowS, then a
//     kFadeS fade)
#ifndef B3SETTINGS_FRAME_H
#define B3SETTINGS_FRAME_H

#include <algorithm>
#include <string>
#include <vector>

namespace b3settings::frame {

// a key's word: dimmed when it starts with "~"; the word as drawn
inline bool dimmed(const std::string& word) { return !word.empty() && word[0] == '~'; }
inline std::string shown_word(const std::string& word) { return dimmed(word) ? word.substr(1) : word; }
// a dimmed word's short form: its action without the reason ("~Start: waiting for Max" -> "Start"); empty when it has none
inline std::string short_word(const std::string& word) {
    if (!dimmed(word)) return std::string();
    const std::size_t c = word.find(": ");
    return c == std::string::npos || c < 2 ? std::string() : word.substr(1, c - 1);
}

struct KeyIn { float key_w = 0, word_w = 0; bool right = false; float short_w = 0; };   // (short_w: its word's short form, 0 none)
struct KeyAt { float x = 0, word_x = 0; bool word = true, shown = true, short_word = false; };   // (short_word: drawn in its short form)   // the key's cap (or glyph) and its word (word false: not drawn; shown false: the whole key left out)
// the strip's layout: left keys from `left` onwards (cap, gap, word, then `left_gap` to the next), right keys from `right`
// leftwards (the word to the cap's left, `right_gap` between them) -- the order given within each side, each side's keys
// listed most important first
// Stage 2 (EA TRAX's corner left free; 2026-12-18: a prompt never loses its word while the popup shows): when
// they do not fit (16 between the sides), the gaps narrow first (14 / 12 / 5), then a dimmed word drops its reason (its
// short form: the hint line says why), then whole keys are left out, the least important first -- the left keys from the last one back, then the right keys from the last one back -- never the first
// left key nor the first right one; only if those two still do not fit, their words (the left's, then the right's)
inline std::vector<KeyAt> lay_keys(const std::vector<KeyIn>& keys, float left, float right, float word_gap = 8, float left_gap = 30, float right_gap = 24) {
    std::vector<bool> words(keys.size(), true), shown(keys.size(), true), shorts(keys.size(), false);
    const auto need = [&](float wg, float lg, float rg) {
        float l = 0, r = 0;
        bool any_l = false, any_r = false;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (!shown[i]) continue;
            const float w = keys[i].key_w + (words[i] ? wg + (shorts[i] ? keys[i].short_w : keys[i].word_w) : 0.0f);
            if (keys[i].right) { r += (any_r ? rg : 0.0f) + w; any_r = true; }
            else { l += (any_l ? lg : 0.0f) + w; any_l = true; }
        }
        return l + r + (any_l && any_r ? 16.0f : 0.0f);
    };
    const float room = right - left;
    if (need(word_gap, left_gap, right_gap) > room) {
        word_gap = std::min(word_gap, 5.0f);
        left_gap = std::min(left_gap, 14.0f);
        right_gap = std::min(right_gap, 12.0f);
        const auto first_of = [&](bool r) {
            for (std::size_t i = 0; i < keys.size(); ++i) if (keys[i].right == r) return i;
            return keys.size();
        };
        const std::size_t first_l = first_of(false), first_r = first_of(true);
        for (std::size_t i = 0; i < keys.size() && need(word_gap, left_gap, right_gap) > room; ++i)
            if (keys[i].short_w > 0 && keys[i].short_w < keys[i].word_w) shorts[i] = true;
        for (int side = 0; side < 2 && need(word_gap, left_gap, right_gap) > room; ++side)
            for (std::size_t i = keys.size(); i-- > 0 && need(word_gap, left_gap, right_gap) > room;)
                if (keys[i].right == (side == 1) && i != first_l && i != first_r) shown[i] = false;
        for (int side = 0; side < 2 && need(word_gap, left_gap, right_gap) > room; ++side)
            if (const std::size_t i = side == 0 ? first_l : first_r; i < keys.size()) words[i] = false;
    }
    std::vector<KeyAt> out;
    out.reserve(keys.size());
    float lx = left, rx = right;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const KeyIn& k = keys[i];
        KeyAt a;
        a.shown = shown[i];
        a.word = words[i] && shown[i];
        a.short_word = a.word && shorts[i];
        if (!a.shown) { a.x = a.word_x = k.right ? rx : lx; out.push_back(a); continue; }
        const float ww = a.word ? (a.short_word ? k.short_w : k.word_w) : 0.0f, wg = a.word ? word_gap : 0.0f;
        a.x = k.right ? rx - k.key_w : lx;
        a.word_x = k.right ? a.x - wg - ww : a.x + k.key_w + wg;
        if (k.right) rx = a.word_x - right_gap;
        else lx = a.word_x + ww + left_gap;
        out.push_back(a);
    }
    return out;
}

// EA TRAX's now-playing popup (the game's, drawn in the 640 x 448 picture at the bottom left: x 20..362, y 368..438 in
// 4:3, measured) as it lands in the picture at an output `aspect`: with the wide layout (`wide`, the renderer's hud_wide)
// past 4:3 the renderer moves it with the window's left edge (view.cpp trax_fe: by the added half width), so its right
// edge comes that much further left; the 4:3 layout keeps it where the game has it
struct Corner { float x0 = 20, x1 = 362, y0 = 368, y1 = 438; };
inline Corner song_corner(float aspect, bool wide) {
    Corner c;
    if (wide && aspect > 4.0f / 3.0f) {
        const float ext = (aspect * 0.75f - 1.0f) * 0.5f * 640.0f;   // (the added half width in the picture's units)
        c.x0 -= ext;
        c.x1 -= ext;
    }
    return c;
}

// the now-playing slot: shown kShowS after the song changes, then faded out over kFadeS; the same song again (a frame's
// spec rebuilt) does not show it again
struct NowPlaying {
    static constexpr float kShowS = 6.0f, kFadeS = 1.0f;
    std::string title, artist;
    float changed_at = -1e9f;
    void set(const std::string& t, const std::string& a, float now) {
        if (t == title && a == artist) return;
        title = t;
        artist = a;
        changed_at = t.empty() ? -1e9f : now;
    }
    float alpha(float now) const {
        if (title.empty()) return 0.0f;
        const float age = now - changed_at;
        if (age < 0 || age >= kShowS + kFadeS) return 0.0f;
        return age < kShowS ? 1.0f : 1.0f - (age - kShowS) / kFadeS;
    }
};

}  // namespace b3settings::frame

#endif
