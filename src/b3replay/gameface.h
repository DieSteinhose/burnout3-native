// gameface.h -- photolang: text in the game's own font drawn into our pictures (glyphdraw.h's Canvas): photo mode's
// words and the notices in Japanese, which the stroke font cannot draw. The font is the one the game captured (hud.h
// HostFont: its glyph records) with its texture's decoded pixels (HudTexture::rgba, kept on the CPU): copied here
// once (live.cpp make_game_face), so a picture needs no file, no upload and nothing new when it is drawn -- a notice
// shown when the graphics device misbehaves takes it as safely as the stroke font. Header only: the pictures' code and
// its tests use it without the renderer.
#ifndef B3REPLAY_GAMEFACE_H
#define B3REPLAY_GAMEFACE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "glyphdraw.h"

namespace b3replay {

struct GameFace {
    struct Glyph {
        std::uint16_t code = 0;
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;   // in the pixels below
        float w = 0, h = 0, ox = 0, oy = 0, advance = 0;   // the font's units
    };
    std::vector<Glyph> glyphs;
    float scale_x = 1, scale_y = 1;
    float line = 0;   // the tallest glyph's bottom (oy + h), units: the line's height
    int img_w = 0, img_h = 0;
    std::vector<std::uint8_t> rgba;   // straight alpha, img_w x img_h
    std::uint32_t serial = 0;         // a new face, a new number (the pictures' caches)

    bool ok() const { return !glyphs.empty() && line > 0 && img_w > 0 && img_h > 0 && rgba.size() >= std::size_t(img_w) * std::size_t(img_h) * 4; }
    const Glyph* exact(char16_t c) const {
        for (const Glyph& g : glyphs)
            if (g.code == c) return &g;
        return nullptr;
    }
};

// A key of a font texture's pixels (review: the copy is made again when they change, whatever the pointers say): their
// size and a hash of about 4096 bytes sampled evenly across them, the first and the last included
inline std::uint64_t face_pixels_key(const std::vector<std::uint8_t>& rgba, int w, int h) {
    std::uint64_t k = 1469598103934665603ull;
    auto eat = [&k](std::uint64_t v) { k = (k ^ v) * 1099511628211ull; };
    eat(std::uint64_t(std::uint32_t(w)) << 32 | std::uint32_t(h));
    eat(rgba.size());
    const std::size_t n = rgba.size(), step = std::max<std::size_t>(1, n / 4096);
    for (std::size_t i = 0; i < n; i += step) eat(std::uint64_t(rgba[i]) << 8 | (i & 0xFF));
    if (n) eat(rgba[n - 1]);
    return k;
}

// UTF-8 to UTF-16 (the BMP; anything else '?')
inline std::u16string face_u16(std::string_view s) {
    std::u16string o;
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        unsigned cp = c, n = 0;
        if (c >= 0xF0) { cp = c & 0x07u; n = 3; } else if (c >= 0xE0) { cp = c & 0x0Fu; n = 2; } else if (c >= 0xC0) { cp = c & 0x1Fu; n = 1; }
        ++i;
        for (unsigned k = 0; k < n && i < s.size(); ++k, ++i) cp = cp << 6 | (static_cast<unsigned char>(s[i]) & 0x3Fu);
        o.push_back(cp < 0x10000u ? char16_t(cp) : u'?');
    }
    return o;
}

// Whether the face draws every letter of `s` (a space: always) -- else the text is not given to it
inline bool face_draws(const GameFace* f, std::string_view s) {
    if (!f || !f->ok()) return false;
    for (char16_t c : face_u16(s))
        if (c != u' ' && !f->exact(c)) return false;
    return true;
}

// The face's line `cap * kFaceLineOverCap` pixels high: its letters stand as tall as the stroke font's capitals beside them
constexpr float kFaceLineOverCap = 1.45f;
inline float face_size(const GameFace& f, float cap) { return cap * kFaceLineOverCap / (f.line * f.scale_y); }

// The width of `s` at `cap` (pixels), as the game lays it out (CGt2dFont::GetStringWidth)
inline float face_width(const GameFace& f, std::string_view s, float cap) {
    const std::u16string t = face_u16(s);
    if (t.empty() || !f.ok()) return 0;
    const float k = face_size(f, cap) * f.scale_x;
    float w = 0;
    const GameFace::Glyph* g = nullptr;
    for (std::size_t i = 0; i < t.size(); ++i) {
        const GameFace::Glyph* n = f.exact(t[i]);
        if (!n) n = &f.glyphs.back();
        if (i == 0) w -= n->ox;
        else w += g->advance;
        g = n;
    }
    w += g->ox + g->w;
    return w * k;
}

// `s` drawn at (x, top): the line centred on the capitals' box [top, top + cap]; the glyphs' pixels tinted with `col`
// (premultiplied "over" the canvas, bilinear). Returns its width.
inline float face_text(glyph::Canvas& c, const GameFace& f, std::string_view s, float x, float top, float cap, const float (&col)[4]) {
    const std::u16string t = face_u16(s);
    if (t.empty() || !f.ok()) return 0;
    const float size = face_size(f, cap), sx = f.scale_x * size, sy = f.scale_y * size;
    const float line_top = top + 0.5f * cap - 0.5f * f.line * sy;
    auto texel = [&f](int u, int v, int ch) {
        u = std::clamp(u, 0, f.img_w - 1);
        v = std::clamp(v, 0, f.img_h - 1);
        return float(f.rgba[(std::size_t(v) * std::size_t(f.img_w) + std::size_t(u)) * 4 + std::size_t(ch)]) / 255.0f;
    };
    float pen = x;
    const GameFace::Glyph* g = nullptr;
    for (std::size_t i = 0; i < t.size(); ++i) {
        const GameFace::Glyph* n = f.exact(t[i]);
        if (!n) n = &f.glyphs.back();
        pen = i == 0 ? x - n->ox * sx : pen + g->advance * sx;
        g = n;
        if (t[i] == u' ' || g->w <= 0 || g->h <= 0) continue;
        const float x0 = pen + g->ox * sx, y0 = line_top + g->oy * sy, x1 = x0 + g->w * sx, y1 = y0 + g->h * sy;
        const int px0 = std::max(0, int(std::floor(x0))), px1 = std::min(c.w, int(std::ceil(x1)));
        const int py0 = std::max(0, int(std::floor(y0))), py1 = std::min(c.h, int(std::ceil(y1)));
        for (int py = py0; py < py1; ++py)
            for (int px = px0; px < px1; ++px) {
                const float fx = (float(px) + 0.5f - x0) / (x1 - x0), fy = (float(py) + 0.5f - y0) / (y1 - y0);
                if (fx < 0 || fx > 1 || fy < 0 || fy > 1) continue;
                const float u = g->u0 + fx * (g->u1 - g->u0) - 0.5f, v = g->v0 + fy * (g->v1 - g->v0) - 0.5f;
                const int iu = int(std::floor(u)), iv = int(std::floor(v));
                const float au = u - float(iu), av = v - float(iv);
                float s4[4];
                for (int ch = 0; ch < 4; ++ch)
                    s4[ch] = (texel(iu, iv, ch) * (1 - au) + texel(iu + 1, iv, ch) * au) * (1 - av) +
                             (texel(iu, iv + 1, ch) * (1 - au) + texel(iu + 1, iv + 1, ch) * au) * av;
                const float a = s4[3] * col[3];
                if (a <= 0) continue;
                auto& d = c.px[std::size_t(py) * std::size_t(c.w) + std::size_t(px)];
                for (int ch = 0; ch < 3; ++ch) d[std::size_t(ch)] = col[ch] * s4[ch] * a + d[std::size_t(ch)] * (1 - a);
                d[3] = a + d[3] * (1 - a);
            }
    }
    return face_width(f, s, cap);
}

}  // namespace b3replay

#endif
