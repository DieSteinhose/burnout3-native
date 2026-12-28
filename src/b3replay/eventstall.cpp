// eventstall.cpp -- see eventstall.h (stall2)
#include "eventstall.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace b3replay::eventstall {

namespace {

enum Kind : std::uint32_t { kPollBegin, kPollEnd, kHandled, kSentIn, kSentOut, kPosted, kPushed };

struct Entry {
    std::uint64_t t;
    std::uint32_t kind, a;   // a: the SDL event type or the window message
    std::uint64_t b;         // the message's wParam / poll_end: the event got
    std::uintptr_t hwnd;
};

constexpr std::size_t kMax = 512;
Entry g_tl[kMax];
std::size_t g_n = 0, g_lost = 0;
bool g_active = false;
std::uint64_t g_t0 = 0;
SDL_ThreadID g_thread = 0;
std::atomic<std::uint32_t> g_foreign{0}, g_foreign_type{0};   // events pushed from other threads during the frame
bool g_installed = false;
// the run's pumps
std::uint64_t g_frames = 0, g_over20 = 0, g_over100 = 0;
double g_worst_ms = 0;

inline std::uint64_t now() { return SDL_GetTicksNS(); }

inline void add(std::uint32_t kind, std::uint32_t a, std::uint64_t b = 0, std::uintptr_t hwnd = 0) {
    if (!g_active) return;
    if (g_n >= kMax) { ++g_lost; return; }
    g_tl[g_n++] = Entry{now(), kind, a, b, hwnd};
}

bool SDLCALL watch(void*, SDL_Event* e) {
    if (!g_active) return true;
    if (SDL_GetCurrentThreadID() == g_thread) add(kPushed, e->type);
    else { g_foreign.fetch_add(1, std::memory_order_relaxed); g_foreign_type.store(e->type, std::memory_order_relaxed); }
    return true;
}

#ifdef _WIN32
HHOOK g_call = nullptr, g_ret = nullptr;

LRESULT CALLBACK call_proc(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION && l) {
        const CWPSTRUCT* c = reinterpret_cast<const CWPSTRUCT*>(l);
        add(kSentIn, c->message, std::uint64_t(c->wParam), reinterpret_cast<std::uintptr_t>(c->hwnd));
    }
    return CallNextHookEx(nullptr, code, w, l);
}
LRESULT CALLBACK ret_proc(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION && l) {
        const CWPRETSTRUCT* c = reinterpret_cast<const CWPRETSTRUCT*>(l);
        add(kSentOut, c->message, std::uint64_t(c->wParam), reinterpret_cast<std::uintptr_t>(c->hwnd));
    }
    return CallNextHookEx(nullptr, code, w, l);
}
bool SDLCALL msg_hook(void*, MSG* m) {
    if (m) add(kPosted, m->message, std::uint64_t(m->wParam), reinterpret_cast<std::uintptr_t>(m->hwnd));
    return true;
}
#endif

std::string window_class(std::uintptr_t hwnd) {
#ifdef _WIN32
    char name[128] = {};
    if (hwnd && GetClassNameA(reinterpret_cast<HWND>(hwnd), name, int(sizeof name)) > 0) return name;
    return hwnd ? "(gone)" : "(thread)";
#else
    (void)hwnd;
    return {};
#endif
}

std::string msg_text(std::uint32_t msg, std::uint64_t wparam) {
    char buf[160];
    const char* n = message_name(msg);
    if (n) std::snprintf(buf, sizeof buf, "%s (0x%04X, wParam 0x%" PRIX64 ")", n, msg, wparam);
    else {
        std::string reg;
#ifdef _WIN32
        if (msg >= 0xC000 && msg <= 0xFFFF) {   // a registered message: its name
            char r[96] = {};
            if (GetClipboardFormatNameA(UINT(msg), r, int(sizeof r)) > 0) reg = r;
        }
#endif
        if (!reg.empty()) std::snprintf(buf, sizeof buf, "'%s' (0x%04X, wParam 0x%" PRIX64 ")", reg.c_str(), msg, wparam);
        else std::snprintf(buf, sizeof buf, "message 0x%04X (wParam 0x%" PRIX64 ")", msg, wparam);
    }
    return buf;
}

std::string describe(const Entry& e) {
    char buf[320];
    switch (e.kind) {
    case kPollBegin: return "SDL_PollEvent called";
    case kPollEnd:
        if (e.b) std::snprintf(buf, sizeof buf, "SDL_PollEvent returned event 0x%X", e.a);
        else std::snprintf(buf, sizeof buf, "SDL_PollEvent returned (no event)");
        return buf;
    case kHandled: std::snprintf(buf, sizeof buf, "event 0x%X handled (our code)", e.a); return buf;
    case kSentIn: return "sent " + msg_text(e.a, e.b) + " to " + window_class(e.hwnd) + ": its window procedure starts";
    case kSentOut: return "sent " + msg_text(e.a, e.b) + " to " + window_class(e.hwnd) + ": done";
    case kPosted: return "posted " + msg_text(e.a, e.b) + " for " + window_class(e.hwnd) + ": SDL dispatches it";
    case kPushed: std::snprintf(buf, sizeof buf, "SDL event 0x%X pushed", e.a); return buf;
    }
    return "?";
}

}  // namespace

const char* message_name(std::uint32_t m) {
    switch (m) {
    case 0x0000: return "WM_NULL";
    case 0x0002: return "WM_DESTROY";
    case 0x0003: return "WM_MOVE";
    case 0x0005: return "WM_SIZE";
    case 0x0006: return "WM_ACTIVATE";
    case 0x0007: return "WM_SETFOCUS";
    case 0x0008: return "WM_KILLFOCUS";
    case 0x000F: return "WM_PAINT";
    case 0x0010: return "WM_CLOSE";
    case 0x0011: return "WM_QUERYENDSESSION";
    case 0x0014: return "WM_ERASEBKGND";
    case 0x0016: return "WM_ENDSESSION";
    case 0x0018: return "WM_SHOWWINDOW";
    case 0x001A: return "WM_SETTINGCHANGE";
    case 0x001B: return "WM_DEVMODECHANGE";
    case 0x001C: return "WM_ACTIVATEAPP";
    case 0x001D: return "WM_FONTCHANGE";
    case 0x001E: return "WM_TIMECHANGE";
    case 0x0020: return "WM_SETCURSOR";
    case 0x0024: return "WM_GETMINMAXINFO";
    case 0x003D: return "WM_GETOBJECT";
    case 0x0046: return "WM_WINDOWPOSCHANGING";
    case 0x0047: return "WM_WINDOWPOSCHANGED";
    case 0x004A: return "WM_COPYDATA";
    case 0x0051: return "WM_INPUTLANGCHANGE";
    case 0x007E: return "WM_DISPLAYCHANGE";
    case 0x007F: return "WM_GETICON";
    case 0x0083: return "WM_NCCALCSIZE";
    case 0x0084: return "WM_NCHITTEST";
    case 0x0085: return "WM_NCPAINT";
    case 0x0086: return "WM_NCACTIVATE";
    case 0x00FE: return "WM_INPUT_DEVICE_CHANGE";
    case 0x00FF: return "WM_INPUT";
    case 0x0100: return "WM_KEYDOWN";
    case 0x0101: return "WM_KEYUP";
    case 0x0102: return "WM_CHAR";
    case 0x0104: return "WM_SYSKEYDOWN";
    case 0x0105: return "WM_SYSKEYUP";
    case 0x0112: return "WM_SYSCOMMAND";
    case 0x0113: return "WM_TIMER";
    case 0x0200: return "WM_MOUSEMOVE";
    case 0x0218: return "WM_POWERBROADCAST";
    case 0x0219: return "WM_DEVICECHANGE";
    case 0x0281: return "WM_IME_SETCONTEXT";
    case 0x0282: return "WM_IME_NOTIFY";
    case 0x02A3: return "WM_MOUSELEAVE";
    case 0x02B1: return "WM_WTSSESSION_CHANGE";
    case 0x02E0: return "WM_DPICHANGED";
    case 0x031A: return "WM_THEMECHANGED";
    case 0x031D: return "WM_CLIPBOARDUPDATE";
    case 0x031E: return "WM_DWMCOMPOSITIONCHANGED";
    case 0x0320: return "WM_DWMCOLORIZATIONCOLORCHANGED";
    default: break;
    }
    return nullptr;
}

// imeoff (2026-12-18, the RTX window check's stall2 timeline: a device removed froze the window ~1 s, 373 ms of it in the
// thread's IME windows -- "MSCTFIME UI" 323 ms, "IME" 50 ms -- answering the broadcast WM_DEVICECHANGE on the window's
// thread): the game types ASCII only (names, codes, chat), which every keyboard layout gives through TranslateMessage's
// WM_CHAR, dead keys and AltGr included -- that is the layout's, not an IME's. So the window's thread has no IME:
// ImmDisableIME for this thread before its first window (no default IME window, no MSCTFIME UI), and the text services
// framework off for it. Loaded at run time (imm32.dll), nothing linked.
void ime_off_for_this_thread() {
#ifdef _WIN32
    if (const char* e = std::getenv("B3_WINDOW_IME"); e && *e == '1') {
        std::printf("[b3live] imeoff: the window keeps the IME ($B3_WINDOW_IME=1)\n");
        std::fflush(stdout);
        return;
    }
    HMODULE imm = LoadLibraryA("imm32.dll");
    if (!imm) return;
    using DisableIme = BOOL(WINAPI*)(DWORD);
    using DisableTfs = BOOL(WINAPI*)(DWORD);
    const auto disable_ime = reinterpret_cast<DisableIme>(reinterpret_cast<void*>(GetProcAddress(imm, "ImmDisableIME")));
    const auto disable_tfs = reinterpret_cast<DisableTfs>(reinterpret_cast<void*>(GetProcAddress(imm, "ImmDisableTextFrameService")));
    const DWORD tid = GetCurrentThreadId();
    const bool ime = disable_ime && disable_ime(tid);
    const bool tfs = disable_tfs && disable_tfs(tid);
    std::printf("[b3live] imeoff: the window's thread without an IME (%s) or text services (%s); $B3_WINDOW_IME=1 keeps them\n",
                ime ? "off" : "not changed", tfs ? "off" : "not changed");
    std::fflush(stdout);
#endif
}

void install() {
    if (g_installed) return;
    g_installed = true;
    g_thread = SDL_GetCurrentThreadID();
    SDL_AddEventWatch(watch, nullptr);
#ifdef _WIN32
    SDL_SetWindowsMessageHook(msg_hook, nullptr);
    g_call = SetWindowsHookExW(WH_CALLWNDPROC, call_proc, nullptr, GetCurrentThreadId());
    g_ret = SetWindowsHookExW(WH_CALLWNDPROCRET, ret_proc, nullptr, GetCurrentThreadId());
    std::printf("[b3live] stall2: the window's event pump timed (message hooks %s)\n", g_call && g_ret ? "on" : "not installed");
    std::fflush(stdout);
#endif
}

void frame_begin() {
    g_n = 0;
    g_lost = 0;
    g_foreign.store(0, std::memory_order_relaxed);
    g_t0 = now();
    g_active = true;
}

void poll_begin() { add(kPollBegin, 0); }
void poll_end(bool got, std::uint32_t type) { add(kPollEnd, got ? type : 0, got ? 1 : 0); }
void handled(std::uint32_t type) { add(kHandled, type); }

void frame_end(double report_ms) {
    if (!g_active) return;
    g_active = false;
    const std::uint64_t t1 = now();
    const double ms = double(t1 - g_t0) / 1e6;
    ++g_frames;
    if (ms > 20) ++g_over20;
    if (ms > 100) ++g_over100;
    g_worst_ms = std::max(g_worst_ms, ms);
    if (ms < report_ms) return;
    // the slow steps: each entry with the time since the one before (its wait), the window procedures' own times
    std::size_t sent = 0, posted = 0, polls = 0;
    for (std::size_t i = 0; i < g_n; ++i) {
        sent += g_tl[i].kind == kSentIn;
        posted += g_tl[i].kind == kPosted;
        polls += g_tl[i].kind == kPollBegin;
    }
    std::printf("[b3live] stall2: the event work took %.0f ms: %zu polls, %zu sent and %zu posted messages, %u events pushed on other threads"
                " (last type 0x%X)%s; the steps of 2 ms or more (the time before each):\n",
                ms, polls, sent, posted, g_foreign.load(std::memory_order_relaxed), g_foreign_type.load(std::memory_order_relaxed),
                g_lost ? " (timeline full: later steps lost)" : "");
    std::uint64_t prev = g_t0;
    int lines = 0;
    std::vector<std::uint64_t> in_at;   // sent messages being handled (nested): their start
    for (std::size_t i = 0; i < g_n; ++i) {
        const Entry& e = g_tl[i];
        const double gap = double(e.t - prev) / 1e6;
        double own = -1;
        if (e.kind == kSentIn) in_at.push_back(e.t);
        else if (e.kind == kSentOut && !in_at.empty()) { own = double(e.t - in_at.back()) / 1e6; in_at.pop_back(); }
        if ((gap >= 2.0 || own >= 2.0) && lines < 40) {
            ++lines;
            if (own >= 0) std::printf("[b3live] stall2:   +%7.1f ms  %s (its procedure %.1f ms)\n", gap, describe(e).c_str(), own);
            else std::printf("[b3live] stall2:   +%7.1f ms  %s\n", gap, describe(e).c_str());
        }
        prev = e.t;
    }
    std::printf("[b3live] stall2:   +%7.1f ms  the event work's end\n", double(t1 - prev) / 1e6);
    std::fflush(stdout);
}

void summary() {
    if (!g_frames) return;
    std::printf("[b3live] stall2: the window's event work: %" PRIu64 " frames, %" PRIu64 " over 20 ms, %" PRIu64 " over 100 ms, the worst %.1f ms\n",
                g_frames, g_over20, g_over100, g_worst_ms);
    std::fflush(stdout);
}

}  // namespace b3replay::eventstall
