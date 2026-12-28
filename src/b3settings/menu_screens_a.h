// menu_screens_a.h -- the online screens in style A (online-menu-redesign §8 stages 4 and 6: the ROOM, RESULTS), drawn over
// the game's own framing (its heading, logo, bands, backdrop: view.cpp's framing filter keeps them under a "fullframe"
// screen). Included by menu.cpp inside its anonymous namespace, after Builder (one hook); the specs come from
// tools/native/online_screens.h.
//
// The layout (the 640 x 448 page): the players box left (x 24..408, y 84..320) with the game's lobby-table heads (CAR,
// PLAYER, the value column, READY), a row each (the car's picture, the name, the car, the value, the READY tick / a dash);
// the focused row in the game's own outline; the cards right (x 422..616): THE RACE (labelled values; a label starting
// "!" its value large -- RESULTS' time left) and the CHAT box down to y 356; the hint line right-aligned in the original
// ticker's place (y 366), never over EA TRAX's corner (`song`: its popup's box as it lands at this aspect, frame::song_corner;
// nullptr while it does not show). The key strip is menu.cpp's (the shared frame).
// Not standalone: needs menu.cpp's Builder, rgba, faded and the text flags.

// the cut text's mark: a single ellipsis when the font has one (a glyph it lacks measures nothing), else three dots
inline std::string ellipsis_a(Builder& b, float size, std::uint8_t flags) {
    static const char* const kEll = "\xE2\x80\xA6";
    return b.width(kEll, size, flags) > 0.5f * b.width(".", size, flags) ? std::string(kEll) : std::string("...");
}
// a text cut to a width with its ellipsis (whole UTF-8 characters: review -- a name past its column is cut, never run over)
inline std::string fit_a(Builder& b, const std::string& s, float size, std::uint8_t flags, float w) {
    if (b.width(s, size, flags) <= w) return s;
    const std::string e = ellipsis_a(b, size, flags);
    std::string t = s;
    while (!t.empty() && b.width(t + e, size, flags) > w) {
        while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80) t.pop_back();
        if (!t.empty()) t.pop_back();
    }
    return t + e;
}
// a text wrapped to a width, by words (a word wider than the width: cut between characters); at most `rows` rows, the
// last one cut with ".." when more is left
inline std::vector<std::string> wrap_a(Builder& b, const std::string& s, float size, std::uint8_t flags, float w, std::size_t rows) {
    std::vector<std::string> out;
    if (line_break::has_cjk(s)) {   // jpui: Japanese also breaks between its characters
        out = line_break::wrap(s, [&](const std::string& t) { return b.width(t, size, flags) <= w; });
        if (out.size() > rows) {
            out.resize(rows);
            out.back() = fit_a(b, out.back() + " ...", size, flags, w);
        }
        return out;
    }
    std::string cur;
    std::size_t i = 0;
    while (i < s.size()) {
        std::size_t j = s.find(' ', i);
        if (j == std::string::npos) j = s.size();
        std::string word = s.substr(i, j - i);
        i = j + 1;
        const std::string tryl = cur.empty() ? word : cur + " " + word;
        if (b.width(tryl, size, flags) <= w) { cur = tryl; continue; }
        if (!cur.empty()) { out.push_back(cur); cur.clear(); }
        while (!word.empty() && b.width(word, size, flags) > w) {   // (a word wider than the row: its characters across rows)
            std::size_t k = 0, fit = 0;
            while (k < word.size()) {
                std::size_t n = k + 1;
                while (n < word.size() && (static_cast<unsigned char>(word[n]) & 0xC0) == 0x80) ++n;
                if (b.width(word.substr(0, n), size, flags) > w) break;
                fit = k = n;
            }
            if (fit == 0) fit = 1;
            out.push_back(word.substr(0, fit));
            word = word.substr(fit);
        }
        cur = word;
    }
    if (!cur.empty()) out.push_back(cur);
    if (out.size() > rows) {
        out.resize(rows);
        out.back() = fit_a(b, out.back() + " ...", size, flags, w);
    }
    return out;
}

struct ScreenAHits {   // where the rows were laid (the mouse: hover focuses, a click is Enter)
    std::vector<std::array<float, 4>> rows;   // x0, y0, x1, y1 per player line, in spec order
};

// the READY / loaded marks (2026-12-18: the disc with its check read big and jank; the chosen one of two looks): marks that
// sit in the row like its text -- an upright thin check in the ping's green, no taller than the name's capitals; a small
// neutral ring for not ready
// a check `h` high, its box from x (1.2 h wide), its top at y
inline float ready_check_w(float h) { return 1.2f * h; }
inline void ready_check(Builder& b, float x, float y, float h, std::uint32_t c) { b.image(kImageCheck, x, y, 1.2f * h, h, c); }
// not ready, centred on (cx, cy) for a row whose capitals are `h` high: a small ring
inline void ready_not(Builder& b, float cx, float cy, float h, std::uint32_t c) {
    const float d = 0.72f * h;
    b.image(kImageRing, cx - d / 2, cy - d / 2, d, d, c);
}

inline void draw_screen_a(Builder& b, const Content& c, float /*clock*/, ScreenAHits* hits, const frame::Corner* song, const frame::Corner* panel = nullptr) {
    const std::uint32_t white = rgba(240, 244, 250, 255), soft = rgba(176, 196, 228, 255), dim = rgba(134, 154, 190, 255);
    const std::uint32_t line = rgba(96, 150, 220, 210), accent = rgba(254, 175, 32, 255);
    if (hits) hits->rows.clear();
    // (the race's scene behind RESULTS calmed: the boxes read; to the screen's edges at any aspect -- 32:9 is x -533..1173;
    //  from under the heading's bar, y 66: the heading is drawn as the game's, blending with what is behind it -- washed,
    //  it read dim)
    if (c.wash && panel) {   // (EA TRAX's panel up: the wash round it -- the game's panel keeps its own light face)
        // (its shape as the game draws it, measured at 1080p: the EA logo a disc the panel's height across at its left end, the
        //  TRAX tab at its right end 14 wide from 14 below its top to 13 above its bottom; the face between them the full height)
        const std::uint32_t w = rgba(2, 8, 20, 170);
        const float y0 = std::max(66.0f, panel->y0), y1 = std::min(468.0f, panel->y1), x0 = panel->x0, x1 = panel->x1;
        b.rect(-2000, 66, 4640, y0 - 66, w, kRectWide);
        if (y1 < 468) b.rect(-2000, y1, 4640, 468 - y1, w, kRectWide);
        b.rect(-2000, y0, 2000 + x0, y1 - y0, w, kRectWide);
        b.rect(x1, y0, 2640 - x1, y1 - y0, w, kRectWide);
        const float r = 0.5f * (y1 - y0), cx = x0 + r + 1.0f, cy = 0.5f * (y0 + y1);
        constexpr int kStrips = 10;
        for (int k = 0; k < kStrips; ++k) {   // (the logo's corners: each strip washed up to the disc's edge at its nearer side)
            const float sy0 = y0 + (y1 - y0) * float(k) / kStrips, sy1 = y0 + (y1 - y0) * float(k + 1) / kStrips;
            const float dy = std::min(std::fabs(sy0 - cy), std::fabs(sy1 - cy));
            const float edge = cx - std::sqrt(std::max(0.0f, r * r - dy * dy));
            if (edge > x0) b.rect(x0, sy0, edge - x0, sy1 - sy0, w, kRectWide);
        }
        b.rect(x1 - 14, y0, 14, 14, w, kRectWide);        // (above the TRAX tab)
        b.rect(x1 - 14, y1 - 13, 14, 13, w, kRectWide);   // (below it)
    } else if (c.wash) b.rect(-2000, 66, 4640, 402, rgba(2, 8, 20, 170));
    // a thin outlined box, the game's tables' (its title in the game's italic)
    const auto box = [&](float x, float y, float w, float h, const std::string& title) {
        b.rect(x, y, w, h, rgba(4, 12, 30, 165));
        b.rect(x, y, w, 1, line); b.rect(x, y + h - 1, w, 1, line); b.rect(x, y, 1, h, line); b.rect(x + w - 1, y, 1, h, line);
        if (!title.empty()) b.text(title, x + 10, y + 6, w - 20, 14, white, kItalic);
    };
    if (c.cards.empty()) return;
    const Content::ScreenCard& pc = c.cards[0];
    // (a team's own line -- a player line flagged 't': Road Rage's RESULTS, onlscreens W3 -- is a low heading in its colour,
    //  its space above it; with them the box reaches down to the chat's foot, y 356, so six players and two teams fit)
    const auto team_line = [](const Content::ScreenLine& l) { return l.kind == 'p' && l.d.find('t') != std::string::npos; };
    std::size_t nt = 0;
    for (const Content::ScreenLine& l : pc.lines) nt += team_line(l);
    const float PX = 24, PW = 384, PY = 84, PH = nt ? 272.0f : 236.0f;
    constexpr float kTeamH = 22;   // (6 above the name, the name 12, 4 under it)
    box(PX, PY, PW, PH, pc.title);
    const auto head = [&](std::size_t i, const char* d) { return i < c.columns_head.size() ? c.columns_head[i] : std::string(d); };
    const bool ready_col = head(3, "READY") != "-";   // (RESULTS: none)
    // (the value column's box, right-aligned to the column head: 100 wide; RESULTS -- no READY -- 150 wide, a still-racing
    //  "lap 1, 4.0 km" as wide as it needs, its right edge the times')
    const float vw = ready_col ? 100.0f : 150.0f, vx = PX + PW - (ready_col ? 60.0f : 16.0f) - vw;
    float y = PY + 30;
    b.text(head(0, "CAR"), PX + 12, y - 6, 60, 11, dim, kTextRegular);
    b.text(head(1, "PLAYER"), PX + 84, y - 6, 120, 11, dim, kTextRegular);
    b.text(head(2, "PING"), vx, y - 6, vw, 11, dim, kTextRegular | kAlignRight);
    if (ready_col) b.text(head(3, "READY"), PX + PW - 66, y - 6, 62, 11, dim, kTextRegular | kAlignCentre);
    y += 12;
    // (every player's row in the box: 34 high up to five, closer for six -- never one cut off)
    std::size_t np = 0, ni = 0;
    for (const Content::ScreenLine& l : pc.lines) if (!team_line(l)) (l.kind == 'p' ? np : ni)++;
    const float room = PY + PH - 6 - y - 20.0f * float(ni) - kTeamH * float(nt);
    const float rh = np ? std::clamp(room / float(np) - 2.0f, 28.0f, 34.0f) : 34.0f;
    for (const Content::ScreenLine& l : pc.lines) {
        if (y > PY + PH - 20) break;
        if (l.kind != 'p') { b.text(l.a, PX + 14, y + 6, PW - 28, 11, dim, kItalic); y += 20; continue; }
        if (team_line(l)) {   // (its colour from "#RRGGBB:" in its value; its name always written)
            std::uint32_t col = white;
            if (l.c.size() >= 8 && l.c[0] == '#' && l.c[7] == ':') {
                const std::uint32_t hx = std::uint32_t(std::strtoul(l.c.substr(1, 6).c_str(), nullptr, 16));
                col = rgba(int(hx >> 16 & 0xFF), int(hx >> 8 & 0xFF), int(hx & 0xFF), 255);
            }
            b.text(fit_a(b, l.a, 12, kItalic, PW - 28), PX + 12, y + 6, PW - 24, 12, col, kItalic);
            b.rect(PX + 12, y + kTeamH - 3, PW - 24, 1, faded(col, 0.45f));
            y += kTeamH;
            continue;
        }
        const bool foc = l.d.find('f') != std::string::npos, rdy = l.d.find('r') != std::string::npos;
        if (hits) hits->rows.push_back({PX + 6, y, PX + PW - 6, y + rh});
        if (foc) {   // the game's own focus: a white outline round the row (no line out past it: the cards are beside it -- as fedesign's screens)
            b.rect(PX + 6, y, PW - 12, 1, white); b.rect(PX + 6, y + rh - 2, PW - 12, 1, white);
            b.rect(PX + 6, y, 1, rh - 1, white); b.rect(PX + PW - 7, y, 1, rh - 1, white);
        }
        if (!l.pic.empty()) b.image(l.pic.c_str(), PX + 12 + (34 - rh), y + 3, 58 - 2 * (34 - rh), rh - 6, rgba(255, 255, 255, 255));
        b.text(fit_a(b, l.a, 14, kItalic, vx - PX - 90), PX + 84, y + 3 - (34 - rh) / 2, vx - PX - 90, 14, white, kItalic);   // (cut with '..', never over the value)
        if (l.b.size() > 8 && l.b[0] == '#' && l.b[7] == ':') {   // ("#RRGGBB:<word>  <car>": a word in that colour before the car -- Road Rage's team)
            const std::uint32_t hx = std::uint32_t(std::strtoul(l.b.substr(1, 6).c_str(), nullptr, 16));
            const std::size_t gap = l.b.find("  ", 8);
            const std::string word = l.b.substr(8, gap == std::string::npos ? std::string::npos : gap - 8);
            const std::string rest = gap == std::string::npos ? std::string() : l.b.substr(gap + 2);
            const float ww = std::min(b.width(word, 11, kTextRegular) + 1, vx - PX - 90);
            b.text(word, PX + 84, y + rh - 15, ww, 11, rgba(int(hx >> 16 & 0xFF), int(hx >> 8 & 0xFF), int(hx & 0xFF), 255), kTextRegular);
            if (!rest.empty()) b.text(fit_a(b, rest, 11, kTextRegular, vx - PX - 90 - ww - 8), PX + 84 + ww + 8, y + rh - 15, vx - PX - 90 - ww - 8, 11, soft, kTextRegular);
        } else
        b.text(fit_a(b, l.b, 11, kTextRegular, vx - PX - 90), PX + 84, y + rh - 15, vx - PX - 90, 11, soft, kTextRegular);
        std::string v = l.c;
        std::uint32_t col = soft;
        if (v.size() > 8 && v[0] == '#' && v[7] == ':') {   // ("#RRGGBB:<text>": the value in that colour)
            const std::uint32_t hx = std::uint32_t(std::strtoul(v.substr(1, 6).c_str(), nullptr, 16));
            col = rgba(int(hx >> 16 & 0xFF), int(hx >> 8 & 0xFF), int(hx & 0xFF), 255);
            v = v.substr(8);
        }
        b.text(v, vx, y + 4, vw, 13, col, kTextRegular | kAlignRight);   // (on the name's line: the same baseline)
        if (ready_col) {   // READY: a check in the ping's green, else a small neutral mark (an empty cell reads as a fault) --
                           // on the name's line, as high as its capitals, centred in the column
            const float ch = 10, cx = PX + PW - 35, top = y + 6 - (34 - rh) / 2;
            if (rdy) ready_check(b, cx - ready_check_w(ch) / 2, top, ch, rgba(0x3D, 0xDC, 0x5A, 255));
            else ready_not(b, cx, top + ch / 2, ch, faded(dim, 0.8f));
        }
        y += rh + 2;
    }
    // the hint line: the original ticker's place, right-aligned (it never moves); never over EA TRAX's corner
    if (!c.hint.empty()) {
        const float sw = b.width(c.hint, 14, kItalic);
        const float sx = std::max(22.0f, 614.0f - sw);
        if (!song || sx >= song->x1 + 6) b.text(c.hint, sx, 366, 614 - sx, 14, soft, kItalic);
    }
    // the cards right: THE RACE (labelled values), then the CHAT box to the ticker line
    const float RX = 422, RW = 194;
    float ry = PY;
    for (std::size_t ci = 1; ci < c.cards.size(); ++ci) {
        const Content::ScreenCard& cd = c.cards[ci];
        bool chat = false, big = false;
        chat = cd.lines.empty() && ci + 1 == c.cards.size();   // (the last card with nothing in it yet: the chat, its box still drawn)
        for (const Content::ScreenLine& l : cd.lines) {
            chat = chat || l.kind == 'm' || l.kind == 'e';
            big = big || (l.kind == 'i' && !l.a.empty() && l.a[0] == '!');
        }
        // (a label and its value on one line when both fit, the value right-aligned; else the value on its own line under
        //  it -- review: a long track name or a German / Dutch label never runs into the other)
        const auto two_rows = [&](const Content::ScreenLine& l) {
            if (l.kind != 'i' || (!l.a.empty() && l.a[0] == '!')) return false;
            return b.width(l.a, 11, kTextRegular) + 8 + b.width(l.b, 12, kItalic) > RW - 20;
        };
        float body = 0;
        for (const Content::ScreenLine& l : cd.lines)
            body += l.kind == 'i' ? ((!l.a.empty() && l.a[0] == '!') ? 30.0f : two_rows(l) ? 32.0f : 18.0f) : 16.0f;
        // (a long title -- WAITING FOR and its names -- in two lines, the card and its lines below moving down with it)
        const std::vector<std::string> tl = chat ? std::vector<std::string>{cd.title}
                                                 : b3settings::title_lines(cd.title, RW - 20, [&](const std::string& x) { return b.width(x, 14, kItalic); });
        const float extra = 16.0f * float(tl.size() - 1);
        const float h = chat ? 356 - ry : 26 + body + 6 + extra;
        (void)big;
        if (h < 40) break;
        box(RX, ry, RW, h, tl.size() > 1 ? std::string() : chat ? cd.title : tl[0]);   // (one line: the plain title, no list marks)
        for (std::size_t k = 0; tl.size() > 1 && k < tl.size(); ++k) b.text(tl[k], RX + 10, ry + 6 + 16.0f * float(k), RW - 20, 14, white, kItalic);
        float ly = ry + 28 + extra;
        if (!chat) {
            for (const Content::ScreenLine& l : cd.lines) {
                if (ly > ry + h - 12) break;
                const bool large = l.kind == 'i' && !l.a.empty() && l.a[0] == '!';
                const std::string label = large ? l.a.substr(1) : l.a;
                const std::uint32_t vc = l.colour ? rgba(int(l.colour >> 16 & 0xFF), int(l.colour >> 8 & 0xFF), int(l.colour & 0xFF), 255) : white;
                if (l.kind == 'i' && two_rows(l)) {
                    b.text(fit_a(b, label, 11, kTextRegular, RW - 20), RX + 10, ly, RW - 20, 11, dim, kTextRegular);
                    b.text(fit_a(b, l.b, 12, kItalic, RW - 20), RX + 10, ly + 14, RW - 20, 12, vc, kItalic | kAlignRight);
                    ly += 32;
                } else if (l.kind == 'i') {
                    const float lw = large ? 80.0f : b.width(label, 11, kTextRegular) + 2;
                    b.text(label, RX + 10, ly + (large ? 6 : 0), lw, 11, dim, kTextRegular);
                    b.text(l.b, RX + 10 + lw + 6, ly - (large ? 4 : 0), RW - 26 - lw, large ? 22 : 12, large ? accent : vc, kItalic | kAlignRight);
                    ly += large ? 30 : 18;
                } else {
                    b.text(label, RX + 10, ly, RW - 20, 11, dim, kTextRegular);
                    ly += 16;
                }
            }
        } else {   // the chat: its newest lines up from the typed line's box at the bottom
            float by = ry + h - 8;
            for (auto it = cd.lines.rbegin(); it != cd.lines.rend(); ++it) {
                if (it->kind == 'e') {
                    by -= 19;
                    b.rect(RX + 6, by - 2, RW - 12, 18, rgba(10, 24, 54, 220));
                    b.text(it->a, RX + 12, by + 1, RW - 24, 11, soft, kTextRegular);
                    by -= 4;
                    continue;
                }
                if (it->kind != 'm') continue;
                // (the name up to a third of the card, cut with '..' past it; the line wrapped under its first row, up to
                //  three rows -- review: a 60-character line is never cut off)
                const std::string nm = fit_a(b, it->a, 11, kTextRegular, RW / 3 - 8) + ":";
                const float nw = b.width(nm, 11, kTextRegular) + 4;
                const std::vector<std::string> rows = wrap_a(b, it->b, 11, kTextRegular, RW - 20 - nw, 3);
                const float lh = 13 * float(std::max<std::size_t>(1, rows.size())) + 2;
                by -= lh;
                if (by < ry + 26) break;
                b.text(nm, RX + 10, by, nw, 11, accent, kTextRegular);
                for (std::size_t k = 0; k < rows.size(); ++k) b.text(rows[k], RX + 10 + nw, by + 13 * float(k), RW - 20 - nw, 11, white, kTextRegular);
            }
        }
        ry += h + 8;
    }
}

// §8 stage 5: the pre-race band over the game's loading page (the hybrid: style C's LOADING band, A's per-player content):
// one centred unit -- the line (WAITING FOR MAX - at the latest in 0:08 / STARTING - in 0:01) and the players under it
// (the car's picture, a tick once loaded, the name, loaded / loading... pulsing), the same width as the line (x 60..580),
// Esc Leave at the rows' end; only the band's colour runs to the screen's edges (any aspect). EA TRAX's popup (its corner
// x 20..362, y 368..438 in 4:3; further left at wider aspects: `song`, frame::song_corner) is never covered: while it shows the unit sits higher, above it, and the band's
// colour leaves its corner free. *esc: the Leave key's span (the mouse), x0 / x1.
inline void draw_band(Builder& b, const Content& c, float clock, float* esc_x0, float* esc_x1, const frame::Corner* song) {
    const std::uint32_t white = rgba(240, 244, 250, 255), soft = rgba(176, 196, 228, 255), prompt = rgba(111, 176, 218, 255);
    const std::uint32_t amber = rgba(254, 175, 32, 255), green = rgba(120, 230, 120, 255), tick = rgba(0x3D, 0xDC, 0x5A, 255);   // (the tick: the ROOM's check, the ping's green)
    const std::uint32_t fill = rgba(6, 12, 28, 255), edge = rgba(96, 150, 220, 160);
    const float pulse = 0.5f + 0.5f * std::sin(clock * 4.0f);
    const float BY = 361, BH = 45;                   // (the loading page's own band: always covered -- its LOADING word never reads through)
    const bool trax = song != nullptr;
    const float CX0 = trax ? song->x0 : 20, CX1 = trax ? song->x1 : 362, CY0 = trax ? song->y0 : 368;   // (EA TRAX's corner)
    const float RY = trax ? CY0 - 2 - BH : BY;       // (the players' row: above the corner while EA TRAX shows)
    const float U0 = 60, U1 = 580;                   // (the unit's width: the line's)
    std::vector<const Content::ScreenLine*> ps;
    for (const Content::ScreenCard& cd : c.cards)
        for (const Content::ScreenLine& l : cd.lines) if (l.kind == 'p') ps.push_back(&l);
    // the band's colour, edge to edge (kRectWide: past the 4:3 box's sides, as laid), the corner left free
    const float bot = BY + BH;
    if (!trax) {
        b.rect(-2000, BY, 4640, BH, fill, kRectWide);
        b.rect(-2000, BY, 4640, 1, edge, kRectWide);
    } else {
        b.rect(-2000, RY, 4640, CY0 - RY, fill, kRectWide);
        b.rect(-2000, CY0, 2000 + CX0, bot - CY0, fill, kRectWide);
        b.rect(CX1, CY0, 2640 - CX1, bot - CY0, fill, kRectWide);
        b.rect(-2000, RY, 4640, 1, edge, kRectWide);
    }
    if (c.cover_prompts) b.rect(-2000, bot, 4640, 448 - bot, fill, kRectWide);   // (a held score page's prompt line: not current, covered)
    b.rect(-2000, bot - 1, 2000 + (trax ? CX0 : 0), 1, edge, kRectWide);
    b.rect(trax ? CX1 : 0, bot - 1, 2640 - (trax ? CX1 : 0), 1, edge, kRectWide);
    // the line, centred above the players
    b.rect(U0, RY - 24, U1 - U0, 22, rgba(6, 14, 32, 210));
    b.text(c.hint, U0 + 4, RY - 21, U1 - U0 - 8, 16, rgba(190, 206, 228, 255), kTextRegular | kAlignCentre);
    std::string word;
    for (const Content::ScreenKey& k : c.keys) if (k.glyph == "triangle") word = k.word;
    const bool leave = !word.empty();   // (no Leave key in the spec: none drawn, the players across the unit)
    const float ww = b.width(word, 13, kItalic);
    const float gw = b.width("triangle", 15, kGlyph);   // (the shared strip's rule: the device's own glyph -- a keyboard's the key bound; none: its name in a thin box)
    const bool glyph = gw > 0;
    const float kw = glyph ? gw : b.width("Esc", 11, kTextSmall) + 10;
    // (the players' row: the picture's whole content width -- wider than the line when the names need it -- centred under
    //  it, Esc Leave at its end)
    const float R0 = 24, R1 = 616;
    const float kx = R1 - ww - 8 - kw;
    const float left = R0, right = leave ? kx - 16 : R1;
    // (every player shown -- review: never one dropped, the one everyone waits for least of all. One row of chips while they
    //  are 60 wide or more; narrower: two rows of compact chips -- a tick or a pulsing dot, the name, cut with '..')
    const float avail = right - left;
    if (!ps.empty() && avail / float(ps.size()) < 60.0f) {
        const std::size_t per = (ps.size() + 1) / 2;
        const float cw = avail / float(per);
        for (std::size_t i = 0; i < ps.size(); ++i) {
            const Content::ScreenLine* l = ps[i];
            const bool r = l->d.find('r') != std::string::npos;
            const float x = left + cw * float(i % per), y = RY + 5 + 19 * float(i / per);
            if (r) ready_check(b, x + 1, y + 2, 9, tick);
            else b.rect(x + 3, y + 5, 6, 6, faded(amber, 0.6f + 0.4f * pulse));
            b.text(fit_a(b, l->a, 12, kItalic, cw - 18), x + 15, y, cw - 17, 12, r ? white : soft, kItalic);
        }
    } else {
        // (each chip as wide as its own name needs -- the tick, the name or its state, a gap after it so the next tick never
        //  touches it -- with the car's picture when every chip has room for one; the spare room shared out, a little, and
        //  the row centred. Too many for that: equal chips, the names cut only then)
        constexpr float kTickW = 18, kGap = 16, kPicW = 46;
        std::vector<float> want;
        float sum = 0;
        for (const Content::ScreenLine* l : ps) {
            const float w = kTickW + std::max(b.width(l->a, 14, kItalic), b.width(l->b, 11, kItalic)) + kGap;
            want.push_back(w);
            sum += w;
        }
        const float n = float(ps.size());
        const bool fits = sum <= avail, pics = fits && sum + kPicW * n <= avail;
        if (pics) { for (float& w : want) w += kPicW; sum += kPicW * n; }
        const float extra = fits && n > 0 ? std::min((avail - sum) / n, 24.0f) : 0.0f;
        float x = fits ? left + (avail - (sum + extra * n)) / 2 : left;
        for (std::size_t i = 0; i < ps.size(); ++i) {
            const Content::ScreenLine* l = ps[i];
            const float chip = fits ? want[i] + extra : avail / n;
            const bool r = l->d.find('r') != std::string::npos;
            const float tx = pics ? x + kPicW + kTickW : x + kTickW;
            if (pics && !l->pic.empty()) b.image(l->pic.c_str(), x, RY + 9, 40, 22, rgba(255, 255, 255, r ? 255 : 150));
            // (the tick before its own player's name -- at a chip's right end it read as the next player's)
            if (r) ready_check(b, tx - kTickW + 1, RY + 9, 10, tick);
            const float tw = x + chip - kGap - tx;
            b.text(fit_a(b, l->a, 14, kItalic, tw), tx, RY + 7, tw + 2, 14, r ? white : soft, kItalic);
            b.text(fit_a(b, l->b, 11, kItalic, tw), tx, RY + 25, tw + 2, 11, r ? green : faded(amber, 0.6f + 0.4f * pulse), kItalic);
            x += chip;
        }
    }
    // Esc Leave at the rows' end: the shared frame's outlined key (a pad's glyph for a pad)
    if (!leave) return;
    if (glyph) {
        b.image((std::string(kGlyphPrefix) + "triangle").c_str(), kx, RY + 15, kw, 15, prompt);
    } else {
        b.rect(kx, RY + 14, kw, 1, prompt); b.rect(kx, RY + 31, kw, 1, prompt); b.rect(kx, RY + 14, 1, 18, prompt); b.rect(kx + kw - 1, RY + 14, 1, 18, prompt);
        b.text("Esc", kx, RY + 16, kw, 11, prompt, kTextSmall | kAlignCentre);
    }
    b.text(word, kx + kw + 8, RY + 16, ww + 4, 13, prompt, kItalic);
    if (esc_x0) *esc_x0 = kx - 4;
    if (esc_x1) *esc_x1 = kx + kw + 8 + ww + 4;
}
