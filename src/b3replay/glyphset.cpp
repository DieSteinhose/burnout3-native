// glyphset.cpp -- the button icons (glyphset.h): the packed set embedded, decoded and sized on demand.
#include "glyphset.h"
#include "glyphset_data.h"   // the pack (tools/glyphs/pack_glyphs.py)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>

namespace b3replay::glyphset {

namespace {

// tools/glyphs/pack_glyphs.py's pack: "B3GL", u32 version 1, u32 count; per icon u8 name length, the name, u16 height,
// u16 width, then per row u16 runs and per run u16 length + RGBA (straight alpha). Unpacked once (base64, then the
// LZ4 block: literals and back references), 3 MB
std::vector<std::uint8_t> unpack() {
    std::vector<std::uint8_t> z;
    z.reserve(kPackLz4Size);
    unsigned acc = 0;
    int bits = 0;
    for (const char* c = kPackB64; *c; ++c) {
        const char ch = *c;
        const int v = ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 26 : ch >= '0' && ch <= '9' ? ch - '0' + 52
                    : ch == '+' ? 62 : ch == '/' ? 63 : -1;
        if (v < 0) continue;   // '=' padding
        acc = (acc << 6) | unsigned(v);
        bits += 6;
        if (bits >= 8) { bits -= 8; z.push_back(std::uint8_t(acc >> bits)); }
    }
    std::vector<std::uint8_t> out;
    out.reserve(kPackSize);
    std::size_t i = 0;
    auto length = [&](std::size_t n) {   // a 15 continues in bytes of 255 and a last one
        if (n == 15)
            for (std::uint8_t b = 255; b == 255 && i < z.size();) { b = z[i++]; n += b; }
        return n;
    };
    while (i < z.size()) {
        const std::uint8_t t = z[i++];
        const std::size_t ll = length(t >> 4);
        if (i + ll > z.size()) return {};
        out.insert(out.end(), z.begin() + std::ptrdiff_t(i), z.begin() + std::ptrdiff_t(i + ll));
        i += ll;
        if (i >= z.size()) break;   // the last sequence: literals only
        if (i + 2 > z.size()) return {};
        const std::size_t off = std::size_t(z[i]) | std::size_t(z[i + 1]) << 8;
        i += 2;
        const std::size_t ml = length(t & 15u) + 4;
        if (off == 0 || off > out.size()) return {};
        for (std::size_t k = 0; k < ml; ++k) out.push_back(out[out.size() - off]);
    }
    if (out.size() != kPackSize) return {};
    return out;
}

const std::vector<std::uint8_t>& pack() {
    static const std::vector<std::uint8_t> p = unpack();
    return p;
}

struct Design { int h = 0, w = 0; std::size_t at = 0; };   // `at`: its first row's offset in kPack

struct Set {
    std::map<std::string, std::vector<Design>, std::less<>> designs;   // by name, ascending heights
    std::map<std::pair<std::string, int>, Image, std::less<>> made;     // (name, h) -> the icon
    std::set<std::string, std::less<>> missing;
    std::mutex m;
};

unsigned rd16(std::size_t at) { return unsigned(pack()[at]) | unsigned(pack()[at + 1]) << 8; }
unsigned rd32(std::size_t at) { return rd16(at) | rd16(at + 2) << 16; }

Set& set() {
    static Set* s = [] {
        auto* r = new Set;
        const std::uint8_t* kPack = pack().data();
        const std::size_t n = pack().size();
        if (n < 12 || std::memcmp(kPack, "B3GL", 4) != 0 || rd32(4) != 1) {
            std::fprintf(stderr, "glyphs: the embedded set is not a version 1 pack: the drawn glyphs\n");
            return r;
        }
        std::size_t at = 12;
        for (unsigned i = 0, count = rd32(8); i < count && at < n; ++i) {
            const std::size_t len = kPack[at];
            if (at + 1 + len + 4 > n) break;
            std::string name(reinterpret_cast<const char*>(kPack + at + 1), len);
            at += 1 + len;
            Design d;
            d.h = int(rd16(at));
            d.w = int(rd16(at + 2));
            at += 4;
            d.at = at;
            for (int y = 0; y < d.h && at + 2 <= n; ++y) at += 2 + std::size_t(rd16(at)) * 6;   // skip the rows
            auto& v = r->designs[name];
            v.push_back(d);
            std::sort(v.begin(), v.end(), [](const Design& a, const Design& b) { return a.h < b.h; });
        }
        return r;
    }();
    return *s;
}

Image decode(const Design& d) {
    Image im;
    im.w = d.w;
    im.h = d.h;
    im.rgba.assign(std::size_t(d.w) * std::size_t(d.h) * 4, 0);
    std::size_t at = d.at;
    for (int y = 0; y < d.h; ++y) {
        const unsigned runs = rd16(at);
        at += 2;
        int x = 0;
        for (unsigned r = 0; r < runs; ++r, at += 6) {
            const int len = int(rd16(at));
            for (int k = 0; k < len && x < d.w; ++k, ++x) std::memcpy(&im.rgba[4 * (std::size_t(y) * std::size_t(d.w) + std::size_t(x))], pack().data() + at + 2, 4);
        }
    }
    return im;
}

// The design `d` for height `h`: `d` itself, or area-resampled (premultiplied) to h and its width in proportion
Image resample(const Design& d, int h) {
    Image src = decode(d);
    if (d.h == h) return src;
    const int w = std::max(1, int(std::lround(double(d.w) * double(h) / double(d.h))));
    // premultiplied floats, then one axis at a time: each output pixel the average over its footprint in the source
    std::vector<float> p(std::size_t(d.w) * std::size_t(d.h) * 4);
    for (std::size_t i = 0; i < std::size_t(d.w) * std::size_t(d.h); ++i) {
        const float a = float(src.rgba[4 * i + 3]) / 255.0f;
        for (int k = 0; k < 3; ++k) p[4 * i + std::size_t(k)] = float(src.rgba[4 * i + std::size_t(k)]) / 255.0f * a;
        p[4 * i + 3] = a;
    }
    auto axis = [](const std::vector<float>& in, int n_in, int n_out, int lines, bool along_x, int line_w_in) {
        // along_x: the rows (n_in -> n_out wide, `lines` rows); else the columns (n_in -> n_out high, `lines` columns)
        std::vector<float> out(std::size_t(n_out) * std::size_t(lines) * 4, 0.0f);
        const double scale = double(n_in) / double(n_out);
        for (int o = 0; o < n_out; ++o) {
            const double s0 = o * scale, s1 = (o + 1) * scale;
            for (int i = int(std::floor(s0)); i < int(std::ceil(s1)) && i < n_in; ++i) {
                const float wgt = float((std::min(s1, double(i + 1)) - std::max(s0, double(i))) / scale);
                if (wgt <= 0) continue;
                for (int l = 0; l < lines; ++l) {
                    const std::size_t si = along_x ? (std::size_t(l) * std::size_t(line_w_in) + std::size_t(i)) : (std::size_t(i) * std::size_t(lines) + std::size_t(l));
                    const std::size_t oi = along_x ? (std::size_t(l) * std::size_t(n_out) + std::size_t(o)) : (std::size_t(o) * std::size_t(lines) + std::size_t(l));
                    for (int k = 0; k < 4; ++k) out[4 * oi + std::size_t(k)] += wgt * in[4 * si + std::size_t(k)];
                }
            }
        }
        return out;
    };
    const std::vector<float> rows = axis(p, d.w, w, d.h, true, d.w);   // w x d.h
    const std::vector<float> both = axis(rows, d.h, h, w, false, w);   // w x h
    Image im;
    im.w = w;
    im.h = h;
    im.rgba.assign(std::size_t(w) * std::size_t(h) * 4, 0);
    for (std::size_t i = 0; i < std::size_t(w) * std::size_t(h); ++i) {
        const float a = std::clamp(both[4 * i + 3], 0.0f, 1.0f);
        if (a <= 0) continue;
        for (int k = 0; k < 3; ++k) im.rgba[4 * i + std::size_t(k)] = std::uint8_t(std::lround(std::clamp(both[4 * i + std::size_t(k)] / a, 0.0f, 1.0f) * 255.0f));
        im.rgba[4 * i + 3] = std::uint8_t(std::lround(a * 255.0f));
    }
    return im;
}

// The design to make height `h` from: that height, else the nearest taller, else the tallest
const Design* pick(const std::vector<Design>& v, int h) {
    for (const Design& d : v)
        if (d.h >= h) return &d;
    return v.empty() ? nullptr : &v.back();
}

}  // namespace

bool has(std::string_view name) {
    Set& s = set();
    return s.designs.find(name) != s.designs.end();
}

const Image& get(std::string_view name, int h) {
    static const Image none;
    Set& s = set();
    const auto it = s.designs.find(name);
    if (it == s.designs.end() || h < 1) return none;
    std::lock_guard<std::mutex> lock(s.m);
    const auto key = std::make_pair(std::string(name), h);
    auto m = s.made.find(key);
    if (m == s.made.end()) m = s.made.emplace(key, resample(*pick(it->second, h), h)).first;   // (a map: references stay valid)
    return m->second;
}

int width(std::string_view name, int h) {
    Set& s = set();
    const auto it = s.designs.find(name);
    if (it == s.designs.end() || h < 1) return 0;
    const Design* d = pick(it->second, h);
    return d->h == h ? d->w : std::max(1, int(std::lround(double(d->w) * double(h) / double(d->h))));
}

int snap_height(int target) {
    Set& s = set();
    const auto it = s.designs.find("ps_cross");   // (every icon is made at the same heights)
    if (it == s.designs.end() || target < 1) return target;
    for (const Design& d : it->second)
        if (d.h >= target && float(d.h) <= float(target) * 1.08f) return d.h;
    return target;
}

Image compose(const Image& base, const std::vector<const Image*>& lit) {
    Image out = base;
    for (const Image* l : lit) {
        if (!l || l->w != base.w || l->h != base.h) continue;
        for (std::size_t i = 0; i < base.rgba.size(); i += 4)
            if (std::memcmp(&l->rgba[i], &base.rgba[i], 4) != 0) std::memcpy(&out.rgba[i], &l->rgba[i], 4);
    }
    return out;
}

bool blit(const Image& img, std::vector<std::array<float, 4>>& px, int cw, int ch, int x0, int y0) {
    if (img.empty()) return false;
    for (int y = 0; y < img.h; ++y) {
        const int Y = y0 + y;
        if (Y < 0 || Y >= ch) continue;
        for (int x = 0; x < img.w; ++x) {
            const int X = x0 + x;
            if (X < 0 || X >= cw) continue;
            const std::uint8_t* s = &img.rgba[4 * (std::size_t(y) * std::size_t(img.w) + std::size_t(x))];
            const float a = float(s[3]) / 255.0f;
            if (a <= 0) continue;
            auto& o = px[std::size_t(Y) * std::size_t(cw) + std::size_t(X)];
            for (std::size_t k = 0; k < 3; ++k) o[k] = float(s[k]) / 255.0f * a + o[k] * (1 - a);
            o[3] = a + o[3] * (1 - a);
        }
    }
    return true;
}

void note_missing(std::string_view name, std::string_view what) {
    Set& s = set();
    std::lock_guard<std::mutex> lock(s.m);
    if (!s.missing.emplace(std::string(name.empty() ? what : name)).second) return;
    if (name.empty() || name == what) std::fprintf(stderr, "glyphs: no icon for %.*s: the drawn glyph\n", int(what.size()), what.data());
    else std::fprintf(stderr, "glyphs: no icon %.*s (%.*s): the drawn glyph\n", int(name.size()), name.data(), int(what.size()), what.data());
}

}  // namespace b3replay::glyphset
