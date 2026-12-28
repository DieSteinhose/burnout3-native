// window_detect.h -- a facade texture's window panes found from its picture (autowin, 2026-12-14): window rectangles in
// UV, as the lights files' rects=. Night mode lights a windows facade without rectangles of its own by these when the
// reading is clear (night_lights.h auto_windows); the lights editor's proposals use the same detector. CPU only.
//
// The facade's structure from its brightness: the wall is the bright level (the texture's upper rows of brightness);
// window bands are runs of rows clearly darker than the wall (glass, even a reflective one, is darker than the wall
// around it); in each band the glass spans are runs of columns that are glass in most of the band's rows, split at the
// mullions -- thin columns markedly darker or brighter than the glass beside them --, and each pane likewise at its
// transoms (thin rows). Each part at least a few texels wide and tall is a pane. A texture that is mostly glass or
// mostly wall, or gives more than kMaxPanes panes, gives none.
#ifndef B3REPLAY_WINDOW_DETECT_H
#define B3REPLAY_WINDOW_DETECT_H

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace b3night {

struct WindowDetect {
    // every reading that gave panes, the likeliest first: its kind ("cut out", "dark glass", "light glass") and panes
    struct Option { std::string kind; std::vector<std::array<float, 4>> rects; int bands = 0; float score = 0; };
    std::vector<Option> options;
    // an atlas (more than one strip): each strip's columns (texels) and readings, best first (the first option is the
    // best of each strip; from_strips makes a set with other picks)
    struct Strip { int x0 = 0, x1 = 0; std::vector<Option> options; };
    std::vector<Strip> strip_readings;
    std::vector<std::array<float, 4>> rects;   // the first option's: u0, v0, u1, v1 (0..1), row by row, left to right
    float wall = 0;                            // the wall's brightness (0..255)
    int bands = 0;
    int strips = 1;                            // (an atlas: the strips it was read in)
    std::string why;                           // nothing found: why (one line)
};

constexpr int kMaxPanes = 1024;   // (b3night::kMaxWinRects)
// (not_windows: regions in the UV square left alone (the lights files' nowin=) -- no panes in them; an atlas of several
// buildings side by side is read strip by strip, each with its own levels: the first option)
WindowDetect detect_windows(const std::uint8_t* rgba, int w, int h, const std::vector<std::array<float, 4>>& not_windows = {});
// the panes of the strips with these readings (pick[k]: strip k's reading; -1 or past its readings: none from it)
std::vector<std::array<float, 4>> from_strips(const WindowDetect& d, const std::vector<int>& pick);
// the picks the first option was made with (each strip's best when clear enough, else none)
std::vector<int> first_picks(const WindowDetect& d);
constexpr float kStripMinScore = 1.5f;

}  // namespace b3night

#endif
