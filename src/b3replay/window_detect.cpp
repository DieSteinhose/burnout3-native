// window_detect.cpp -- see window_detect.h
#include "window_detect.h"

#include <algorithm>
#include <cmath>

namespace b3night {

namespace {

using Runs = std::vector<std::pair<int, int>>;

Runs runs(const std::vector<float>& f, float at_least, int min_len) {
    Runs out;
    for (int i = 0, st = -1; i <= int(f.size()); ++i) {
        const bool in = i < int(f.size()) && f[std::size_t(i)] >= at_least;
        if (in && st < 0) st = i;
        if (!in && st >= 0) {
            if (i - st >= min_len) out.push_back({st, i});
            st = -1;
        }
    }
    return out;
}

// The panes of a glass mask (w x h, 1 = glass): rows with glass make the bands, the columns mostly glass in a band its
// panes (the mullions between are not glass), the rows mostly glass in a pane its parts (the transoms). Columns and
// rows glass across nearly the whole texture (96 %) are its structure (a dark side, a frame line), not windows.
std::vector<std::array<float, 4>> panes_of(const std::vector<char>& g0, int w, int h, int& bands) {
    std::vector<char> g = g0;
    for (int x = 0; x < w; ++x) {
        int c = 0;
        for (int y = 0; y < h; ++y) c += g0[std::size_t(y) * std::size_t(w) + std::size_t(x)];
        if (c > h * 96 / 100) for (int y = 0; y < h; ++y) g[std::size_t(y) * std::size_t(w) + std::size_t(x)] = 0;
    }
    for (int y = 0; y < h; ++y) {
        int c = 0;
        for (int x = 0; x < w; ++x) c += g0[std::size_t(y) * std::size_t(w) + std::size_t(x)];
        if (c > w * 96 / 100) for (int x = 0; x < w; ++x) g[std::size_t(y) * std::size_t(w) + std::size_t(x)] = 0;
    }
    const auto at = [&](int x, int y) { return g[std::size_t(y) * std::size_t(w) + std::size_t(x)] != 0; };
    const int min_h = std::max(2, h / 64), min_w = std::max(2, w / 96);
    std::vector<std::array<float, 4>> out;
    std::vector<float> rowf(std::size_t(h), 0.0f);
    for (int y = 0; y < h; ++y) {
        int c = 0;
        for (int x = 0; x < w; ++x) c += at(x, y) ? 1 : 0;
        rowf[std::size_t(y)] = float(c) / float(w);
    }
    bands = 0;
    for (const auto& [y0, y1] : runs(rowf, 0.04f, min_h)) {
        ++bands;
        std::vector<float> colf(std::size_t(w), 0.0f);
        for (int x = 0; x < w; ++x) {
            int c = 0;
            for (int y = y0; y < y1; ++y) c += at(x, y) ? 1 : 0;
            colf[std::size_t(x)] = float(c) / float(y1 - y0);
        }
        for (const auto& [x0, x1] : runs(colf, 0.5f, min_w)) {
            std::vector<float> pf(std::size_t(y1 - y0), 0.0f);
            for (int y = y0; y < y1; ++y) {
                int c = 0;
                for (int x = x0; x < x1; ++x) c += at(x, y) ? 1 : 0;
                pf[std::size_t(y - y0)] = float(c) / float(x1 - x0);
            }
            for (const auto& [py0, py1] : runs(pf, 0.5f, min_h))
                out.push_back({float(x0) / float(w), float(y0 + py0) / float(h), float(x1) / float(w), float(y0 + py1) / float(h)});
        }
    }
    return out;
}

// How much a set looks like a facade's windows: many panes of about one size and pane-shaped, covering a sensible share
float score(const std::vector<std::array<float, 4>>& r) {
    if (r.size() < 2 || int(r.size()) > kMaxPanes) return 0.0f;
    std::vector<float> a;
    float cover = 0;
    for (const auto& q : r) {
        a.push_back((q[2] - q[0]) * (q[3] - q[1]));
        cover += a.back();
    }
    if (cover < 0.02f || cover > 0.8f) return 0.0f;
    std::vector<float> s = a;
    std::nth_element(s.begin(), s.begin() + std::ptrdiff_t(s.size() / 2), s.end());
    const float med = s[s.size() / 2];
    int alike = 0, slim = 0;
    for (std::size_t i = 0; i < r.size(); ++i) {
        alike += a[i] > 0.6f * med && a[i] < 1.6f * med ? 1 : 0;   // (about the median's size)
        const float pw = r[i][2] - r[i][0], ph = r[i][3] - r[i][1];
        slim += std::max(pw, ph) > 12.0f * std::min(pw, ph) ? 1 : 0;   // (a sliver, not a pane)
    }
    const float reg = float(alike) / float(r.size()), shape = 1.0f - float(slim) / float(r.size());
    // (and in line: a pane shares its top and bottom with another in its row and, with more than one row, its sides with
    // one in another row -- a wall's cracks and stains do not)
    const float tol = 0.012f;
    bool rows = false;
    for (std::size_t i = 1; i < r.size() && !rows; ++i) rows = std::fabs(r[i][1] - r[0][1]) > tol;
    int lined = 0;
    for (std::size_t i = 0; i < r.size(); ++i) {
        bool row = false, col = !rows;
        for (std::size_t j = 0; j < r.size() && !(row && col); ++j) {
            if (i == j) continue;
            row = row || (std::fabs(r[i][1] - r[j][1]) < tol && std::fabs(r[i][3] - r[j][3]) < tol);
            col = col || (std::fabs(r[i][0] - r[j][0]) < tol && std::fabs(r[i][2] - r[j][2]) < tol);
        }
        lined += row && col ? 1 : 0;
    }
    const float line = float(lined) / float(r.size());
    return float(r.size()) * reg * reg * shape * shape * line;
}

}  // namespace

namespace {

// the readings of the columns x0 .. x1 - 1 (a building's strip, or the whole texture): its own wall and frame levels,
// the texels of the regions left alone (excl) never glass; the panes in the whole texture's UV
std::vector<WindowDetect::Option> read_region(const std::uint8_t* rgba, int w, int h, int x0, int x1, const std::vector<char>& excl, float* wall_out) {
    std::vector<WindowDetect::Option> out;
    const int sw = x1 - x0;
    if (sw < 4) return out;
    const std::size_t n = std::size_t(sw) * std::size_t(h);
    std::vector<float> L(n);
    std::vector<char> clear(n), skip(n);
    std::vector<float> opaque;
    opaque.reserve(n);
    std::size_t clear_n = 0, used = 0;
    for (int y = 0; y < h; ++y)
        for (int x = x0; x < x1; ++x) {
            const std::size_t g = std::size_t(y) * std::size_t(w) + std::size_t(x), l = std::size_t(y) * std::size_t(sw) + std::size_t(x - x0);
            const std::uint8_t* p = rgba + 4 * g;
            L[l] = 0.299f * float(p[0]) + 0.587f * float(p[1]) + 0.114f * float(p[2]);
            clear[l] = p[3] < 128;
            skip[l] = excl[g];
            if (skip[l]) continue;
            ++used;
            if (clear[l]) ++clear_n;
            else opaque.push_back(L[l]);
        }
    if (used < n / 8 || opaque.size() < used / 8) return out;   // (mostly left alone, or mostly see-through)
    std::sort(opaque.begin(), opaque.end());
    const auto pct = [&](double q) { return opaque[std::size_t(double(opaque.size() - 1) * q)]; };
    // three ways glass shows: cut out (see-through texels), darker than the wall, lighter than the frame
    std::vector<std::vector<char>> masks;
    std::vector<const char*> kinds;
    if (clear_n >= used * 3 / 100 && clear_n <= used * 85 / 100) {
        std::vector<char> m(n);
        for (std::size_t i = 0; i < n; ++i) m[i] = !skip[i] && clear[i];
        masks.push_back(std::move(m));
        kinds.push_back("cut out");
    }
    const float wall = pct(0.8), frame = pct(0.3);
    if (wall_out) *wall_out = wall;
    if (wall >= 24.0f) {
        std::vector<char> m(n);
        for (std::size_t i = 0; i < n; ++i) m[i] = !skip[i] && !clear[i] && L[i] < 0.75f * wall;   // (cut-out glass: the reading above)
        masks.push_back(std::move(m));
        kinds.push_back("dark glass");
    }
    if (frame < 200.0f) {
        std::vector<char> m(n);
        for (std::size_t i = 0; i < n; ++i) m[i] = !skip[i] && !clear[i] && L[i] > std::max(1.35f * frame, frame + 30.0f);
        masks.push_back(std::move(m));
        kinds.push_back("light glass");
    }
    for (std::size_t k = 0; k < masks.size(); ++k) {
        WindowDetect::Option o;
        o.kind = kinds[k];
        o.rects = panes_of(masks[k], sw, h, o.bands);
        o.score = score(o.rects);   // (in the strip's own UV: its share of the strip)
        for (auto& r : o.rects) {   // (the strip's UV to the texture's)
            r[0] = (r[0] * float(sw) + float(x0)) / float(w);
            r[2] = (r[2] * float(sw) + float(x0)) / float(w);
        }
        if (o.score > 0) out.push_back(std::move(o));
    }
    std::stable_sort(out.begin(), out.end(), [](const WindowDetect::Option& a, const WindowDetect::Option& b) { return a.score > b.score; });
    return out;
}

// an atlas's strips (several buildings side by side): the columns where the colour changes -- each column's mean colour,
// averaged over a span wider than a pane and its mullion either side (a building's own columns alike), the largest change
// in its neighbourhood; and the edges of the regions left alone across the whole height
std::vector<std::pair<int, int>> strips_of(const std::uint8_t* rgba, int w, int h, const std::vector<char>& excl) {
    std::vector<std::array<float, 3>> col(std::size_t(w), {0, 0, 0});
    std::vector<char> gone(std::size_t(w), 0);
    for (int x = 0; x < w; ++x) {
        std::vector<std::pair<float, int>> t;
        int ex = 0;
        for (int y = 0; y < h; ++y) {
            const std::size_t g = std::size_t(y) * std::size_t(w) + std::size_t(x);
            if (excl[g]) { ++ex; continue; }
            const std::uint8_t* p = rgba + 4 * g;
            if (p[3] < 128) continue;
            t.push_back({0.299f * float(p[0]) + 0.587f * float(p[1]) + 0.114f * float(p[2]), int(g)});
        }
        gone[std::size_t(x)] = ex > h * 9 / 10;
        if (t.empty()) continue;
        float s[3] = {0, 0, 0};
        for (const auto& k : t)
            for (int c = 0; c < 3; ++c) s[c] += float(rgba[4 * std::size_t(k.second) + std::size_t(c)]);
        for (int c = 0; c < 3; ++c) col[std::size_t(x)][std::size_t(c)] = s[c] / float(t.size());
    }
    const int span = std::clamp(w / 20, 12, 24), min_w = span;
    std::vector<float> jump(std::size_t(w), 0.0f);
    for (int x = span; x + span <= w; ++x) {
        float a[3] = {0, 0, 0}, b[3] = {0, 0, 0};
        for (int k = 0; k < span; ++k)
            for (int c = 0; c < 3; ++c) { a[c] += col[std::size_t(x - 1 - k)][std::size_t(c)]; b[c] += col[std::size_t(x + k)][std::size_t(c)]; }
        float d = 0;
        for (int c = 0; c < 3; ++c) d += (a[c] - b[c]) * (a[c] - b[c]);
        jump[std::size_t(x)] = std::sqrt(d) / float(span);
    }
    std::vector<int> cuts;
    for (int x = 1; x < w; ++x) {
        if (gone[std::size_t(x)] != gone[std::size_t(x - 1)]) { cuts.push_back(x); continue; }
        // (a clear change, the largest within its neighbourhood)
        if (jump[std::size_t(x)] < 40.0f) continue;
        bool peak = true;
        for (int k = std::max(1, x - min_w / 2); k <= std::min(w - 1, x + min_w / 2) && peak; ++k) peak = jump[std::size_t(k)] <= jump[std::size_t(x)] && (k >= x || jump[std::size_t(k)] < jump[std::size_t(x)]);
        if (peak) cuts.push_back(x);
    }
    std::vector<std::pair<int, int>> out;
    int at = 0;
    for (int c : cuts) {
        if (c - at < min_w && !(gone[std::size_t(at)])) continue;   // (too narrow: merged with the next)
        out.push_back({at, c});
        at = c;
    }
    out.push_back({at, w});
    std::vector<std::pair<int, int>> keep;   // (not the regions left alone)
    for (const auto& s : out)
        if (!gone[std::size_t(s.first)]) keep.push_back(s);
    return keep;
}

}  // namespace

WindowDetect detect_windows(const std::uint8_t* rgba, int w, int h, const std::vector<std::array<float, 4>>& not_windows) {
    WindowDetect r;
    if (!rgba || w < 8 || h < 8) { r.why = "too small"; return r; }
    std::vector<char> excl(std::size_t(w) * std::size_t(h), 0);
    for (const auto& q : not_windows) {
        const int x0 = std::clamp(int(std::floor(q[0] * float(w))), 0, w), x1 = std::clamp(int(std::ceil(q[2] * float(w))), 0, w);
        const int y0 = std::clamp(int(std::floor(q[1] * float(h))), 0, h), y1 = std::clamp(int(std::ceil(q[3] * float(h))), 0, h);
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) excl[std::size_t(y) * std::size_t(w) + std::size_t(x)] = 1;
    }
    // the whole texture's readings, and (an atlas) the best of each strip's together
    std::vector<WindowDetect::Option> whole = read_region(rgba, w, h, 0, w, excl, &r.wall);
    const std::vector<std::pair<int, int>> strips = strips_of(rgba, w, h, excl);
    r.strips = int(strips.size());
    if (strips.size() > 1) {
        WindowDetect::Option by;
        by.kind = "by building";
        int found = 0;
        for (const auto& [x0, x1] : strips) {
            const std::vector<WindowDetect::Option> o = read_region(rgba, w, h, x0, x1, excl, nullptr);
            r.strip_readings.push_back({x0, x1, o});
            if (o.empty() || o[0].score < kStripMinScore) continue;   // (a strip of no clear windows: a tree, a plain wall)
            ++found;
            by.bands = std::max(by.bands, o[0].bands);
            for (const auto& q : o[0].rects)
                if (int(by.rects.size()) < kMaxPanes) by.rects.push_back(q);
            by.score += o[0].score;
        }
        if (found > 1) {
            by.kind = "by building (" + std::to_string(found) + " of " + std::to_string(strips.size()) + " strips)";
            r.options.push_back(std::move(by));
        }
    }
    for (auto& o : whole) r.options.push_back(std::move(o));
    if (r.options.empty() || r.options[0].kind.rfind("by building", 0) != 0) r.strip_readings.clear();   // (not read as an atlas)
    if (!r.options.empty()) { r.rects = r.options[0].rects; r.bands = r.options[0].bands; }
    if (r.rects.empty()) r.why = "no regular panes found (draw them by hand)";
    return r;
}

std::vector<int> first_picks(const WindowDetect& d) {
    std::vector<int> p;
    for (const auto& s : d.strip_readings) p.push_back(!s.options.empty() && s.options[0].score >= kStripMinScore ? 0 : -1);
    return p;
}

std::vector<std::array<float, 4>> from_strips(const WindowDetect& d, const std::vector<int>& pick) {
    std::vector<std::array<float, 4>> out;
    for (std::size_t k = 0; k < d.strip_readings.size(); ++k) {
        const int p = k < pick.size() ? pick[k] : 0;
        const auto& o = d.strip_readings[k].options;
        if (p < 0 || p >= int(o.size())) continue;
        for (const auto& q : o[std::size_t(p)].rects)
            if (int(out.size()) < kMaxPanes) out.push_back(q);
    }
    return out;
}

}  // namespace b3night
