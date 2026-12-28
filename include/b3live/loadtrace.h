// loadtrace.h -- loadcache (2026-12-22): $B3_LOAD_TRACE=1 writes one line per step of a load, stamped with the steady
// clock in ms, from native_play (the scripted keys, the loading screen, the scene wait) and the renderer (the route's
// prefetch, its file reads and decode, the GPU half, pipelines made late, the vehicles, the first race frame). Both
// run in one process on one clock, so tools/native/load_trace.py can put the lines of a run on one time line.
// Off (unset): one test of a cached bool per call, nothing printed. Diagnostics only: nothing the game sees.
#pragma once
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace b3loadtrace {

inline bool on() {
    static const bool v = [] { const char* e = std::getenv("B3_LOAD_TRACE"); return e && *e && *e != '0'; }();
    return v;
}

inline double now_ms() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// "[loadtrace] <ms> <text>" (one printf: whole lines from any thread)
#if defined(__MINGW32__)
__attribute__((format(gnu_printf, 1, 2)))
#elif defined(__GNUC__)
__attribute__((format(printf, 1, 2)))
#endif
inline void mark(const char* fmt, ...) {
    if (!on()) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    std::printf("[loadtrace] %.1f %s\n", now_ms(), buf);
    std::fflush(stdout);
}

// a step's time: "<what> <ms>" at its end, with its start's stamp
struct Span {
    const char* what;
    double t0;
    explicit Span(const char* w) : what(w), t0(on() ? now_ms() : 0.0) {}
    double ms() const { return now_ms() - t0; }
    ~Span() { if (on()) mark("%s %.1f ms (from %.1f)", what, now_ms() - t0, t0); }
};

}  // namespace b3loadtrace
