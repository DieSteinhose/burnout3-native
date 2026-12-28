// stop_signal.h -- SIGINT / SIGTERM / SIGHUP end the game the way QUIT GAME does (POSIX; Linux and Mac): the OS's
// logout / shutdown, Steam's stop, `kill` and Ctrl+C. sigterm1 (2026-12-17): before, the renderer's SDL_Init put SDL's
// own handlers on these signals (they only queue an SDL_EVENT_QUIT), and a run with no window to read that event
// (offscreen, a check's copy) went on as if nothing had come: it took a SIGKILL.
//
//   install()   at the start, before anything starts SDL: our handler on the three signals (SDL only takes a signal
//               still at its default action, so it then leaves them to us), SDL also told so (SDL_NO_SIGNAL_HANDLERS in
//               the environment: SDL reads its hints there, the renderer's own copy of SDL too), and a watchdog thread.
//   pending()   the first signal's number (0: none). native_play checks it once a VBlank with the window's close
//               request: a save being written finishes first, then the run ends (PlayEnd), the game view is closed and
//               the process exits 0, as for QUIT GAME.
//   A second signal ends the process at once (the default action, after `last`: the throwaway replay card removed).
//   The watchdog: if the process is still there `grace_ms` after the first signal (a game thread stuck outside the
//   VBlank), it says so and exits with 128 + the signal, as the default action's status would read.
// Windows: nothing here (a console's Ctrl+C / close and the window's WM_CLOSE come as the window's close request).
#ifndef B3NATIVE_STOP_SIGNAL_H
#define B3NATIVE_STOP_SIGNAL_H

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <thread>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace b3native::stop_signal {

inline std::atomic<int> g_sig{0};             // the first signal (lock-free: set in the handler)
inline void (*g_last)() = nullptr;            // run before the default action on the second (async-signal-safe only)
static_assert(std::atomic<int>::is_always_lock_free);

inline int pending() { return g_sig.load(std::memory_order_relaxed); }

inline const char* name(int sig) {
#ifndef _WIN32
    switch (sig) {
    case SIGINT: return "SIGINT";
    case SIGTERM: return "SIGTERM";
    case SIGHUP: return "SIGHUP";
    }
#endif
    return "a stop signal";
}

#ifndef _WIN32
inline void on_signal(int sig) {
    int none = 0;
    if (g_sig.compare_exchange_strong(none, sig)) return;   // the first: the game ends at its next VBlank
    if (g_last) g_last();                                   // the second: now
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}
#endif

// grace_ms: the watchdog's time after the first signal (the longest clean end: a save's 300 VBlanks, the view's close)
inline void install(void (*last)() = nullptr, int grace_ms = 8000) {
#ifndef _WIN32
    setenv("SDL_NO_SIGNAL_HANDLERS", "1", 1);
    g_last = last;
    for (int sig : {SIGINT, SIGTERM, SIGHUP}) {
        struct sigaction sa {};
        sa.sa_handler = on_signal;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESTART;
        sigaction(sig, &sa, nullptr);
    }
    static std::atomic<bool> watching{false};
    if (watching.exchange(true)) return;
    std::thread([grace_ms] {
        while (!pending()) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const int sig = pending();
        std::this_thread::sleep_for(std::chrono::milliseconds(grace_ms));
        std::fprintf(stderr, "native_play: %s: the game did not end within %d ms; the process ends now\n", name(sig), grace_ms);
        std::fflush(nullptr);
        if (g_last) g_last();
        _exit(128 + sig);
    }).detach();
#else
    (void)last;
    (void)grace_ms;
#endif
}

// the second signal's step (the replay card), when it is known after install()
inline void set_last(void (*last)()) { g_last = last; }

}  // namespace b3native::stop_signal

#endif
