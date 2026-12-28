// host_panel.h -- the renderer's host panel (src/b3replay/pcpage.h host_panel_*) for game-side code: a screen spec opened,
// its rows replaced, its events taken, closed; a screen under it (base), an overlay over a game page, the old-page flag.
// native_play fills the functions from the renderer's exports (b3r_host_panel_*); each call is a no-op (open: -1)
// without a renderer. Opening one withholds the pad from the game from that VBlank until it has closed (native_play's
// page hold, as PC SETTINGS), through opened_now().
//
// Spec format: pcpage.cpp PcPage::host_content_of (a title line, then a row a line "id\ta|c\tvalue\tlabel\tvalues\tdesc",
// and keyword lines: card, info, note, key, hint, style, fullframe, noglobe, focus, ccols, extraid, tabs, head ...).
// Events (take): "a <id>" an action row, "v <id> <value>" a choice, "o" Options, "s" the extra, "<" / ">" tabs, "b" a
// screen's Back, "x" closed.
#ifndef B3NATIVE_HOST_PANEL_H
#define B3NATIVE_HOST_PANEL_H

namespace b3native::host_panel {

struct Fns {
    int (*open)(const char* spec) = nullptr;
    void (*rows)(const char* spec) = nullptr;
    int (*take)(char* out, int n) = nullptr;
    void (*close)() = nullptr;
    void (*base)(const char* spec) = nullptr;
    void (*overlay)(const char* spec) = nullptr;
    void (*old_page)(int on) = nullptr;
};
inline Fns& fns() { static Fns f; return f; }
inline bool& opened_flag() { static bool b = false; return b; }

inline int open(const char* spec) {   // 1 opened; -1 not (another page open, or no renderer)
    const int r = fns().open ? fns().open(spec) : -1;
    if (r == 1) opened_flag() = true;
    return r;
}
inline void rows(const char* spec) { if (fns().rows) fns().rows(spec); }
inline int take(char* out, int n) { return fns().take ? fns().take(out, n) : 0; }
inline void close() { if (fns().close) fns().close(); }
inline void base(const char* spec) { if (fns().base) fns().base(spec); }
inline void overlay(const char* spec) { if (fns().overlay) fns().overlay(spec); }
inline void old_page(bool on) { if (fns().old_page) fns().old_page(on ? 1 : 0); }
// native_play, once a VBlank: a panel opened since the last call (its page hold starts at this VBlank)
inline bool opened_now() { const bool b = opened_flag(); opened_flag() = false; return b; }

}  // namespace b3native::host_panel

#endif
