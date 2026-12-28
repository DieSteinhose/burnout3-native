// b3host/watch.h -- observers of chosen game functions (pic1, docs/native-renderer.md §32): the game view's hook points
// on the native backend.
//
// - g_watch_hook runs before (result null) and after each call of a function whose bit is set in g_watch_bits (one bit
//   per 4-byte code address from kWatchLo), for calls that go through b3host::traced_entry (native_backend.h): every
//   dispatched call (call_guest stubs, guest_fn macros, function pointers).
// - A call that a generated unit links to directly (a shared-header C++ callee, decomp2host call_stubs) never passes
//   traced_entry. For those functions decomp2host puts `b3host::watch_self<ADDR>(this, args...)` at the top of the
//   definition (config/native_watch.txt) and lists them in the generated b3port/native_watch.h; traced_entry then
//   leaves them to the prologue (a compile-time test, nothing at run time), so each call is reported once. The
//   prologue reports the entry only (result null).
// Observers only: no guest memory writes, no cost. With no hook set every check is one load and branch.
#ifndef B3HOST_WATCH_H
#define B3HOST_WATCH_H

#include "b3host/call.h"

#include <cstdint>
#include <exception>
#include <type_traits>

#if __has_include("b3port/native_watch.h")
#include "b3port/native_watch.h"
#endif
#ifndef B3PORT_NATIVE_WATCH
#define B3PORT_NATIVE_WATCH(X)
#endif

namespace b3host {

// boot2: the boot oracle (tools/native/boot_oracle.h) and native_boot's hooks watch a few functions' calls: g_oracle_hook
// runs before (result null) and after each call of a function in g_oracle_targets (up to four at once -- movie2: the
// poll point at UpdatePort and the movie log at sceMpegIsEnd in one run). g_oracle_target is the first slot (the
// single-target form; assigning it still works).
// (g_oracle_hook, g_oracle_targets, oracle_wants: b3host/call.h, perfA -- the direct-call gate reads them)
// (g_watch_hook, g_watch_bits, kWatchLo / kWatchHi, watch_bit: b3host/call.h, perfA)

// perf (item 4): the generated list registered for the direct-call gate (call.h self_watched): every TU that sees
// b3port/native_watch.h defines the same array; the registration runs once (an inline variable)
#ifdef B3PORT_NATIVE_WATCH_H
namespace detail {
#define B3HOST_SELF_WATCH_ADDR(a) (a),
inline constexpr gaddr kSelfWatchList[] = {B3PORT_NATIVE_WATCH(B3HOST_SELF_WATCH_ADDR) 0u};
#undef B3HOST_SELF_WATCH_ADDR
inline const bool g_self_watch_registered = (g_self_watch = kSelfWatchList, true);
}  // namespace detail
#endif

// The functions whose definitions report themselves (decomp2host's prologue).
template <gaddr A>
constexpr bool self_reporting() {
#define B3HOST_WATCH_SELF(a) || (A == (a))
    return false B3PORT_NATIVE_WATCH(B3HOST_WATCH_SELF);
#undef B3HOST_WATCH_SELF
}

// traced_entry's test: watched, and not left to the definition's prologue.
template <gaddr A>
inline bool watched() {
    if constexpr (A < kWatchLo || A >= kWatchHi || self_reporting<A>()) return false;
    else return g_watch_hook != nullptr && watch_bit(A);
}

namespace detail {
// One argument as the EE would hold it: pointers as guest addresses (0 for a host pointer outside the windows: the
// observer never makes a bounce copy, so it never writes guest memory), integers sign-extended, floats in an FPR.
template <class T>
inline void watch_arg(CallArgs& a, const T& v) {
    using D = std::remove_cv_t<T>;
    if constexpr (is_float_like<D>) {
        if (a.n_fpr < 8) a.fpr[a.n_fpr++] = std::bit_cast<std::uint32_t>(v);
    } else {
        std::uint64_t image;
        if constexpr (std::is_pointer_v<D>) {
            gaddr g = 0;
            try_guest_address(static_cast<const void*>(v), g);
            image = sext32(g);
        } else if constexpr (std::is_null_pointer_v<D>) {
            image = 0;
        } else if constexpr (is_gp<D>::value || is_gfn<D>::value || std::is_enum_v<D> || std::is_integral_v<D>) {
            image = image_of(v);
        } else {
            static_assert(!sizeof(D), "watch_self: a struct by value is not observed (decomp2host refuses it)");
        }
        if (a.n_gpr < 8) a.gpr[a.n_gpr++] = gpr64(image);
    }
}
}  // namespace detail

// perf (item 4): the registers the hook is given -- when this definition was entered as A (the native chain's top: the
// dispatcher's traced_entry with native_entry's image, or a direct call's scope with its lazy image), the whole register
// image the ABI path gives the hook, pass-through registers included (gameview's HUD capture tells calls apart by
// $a1 / $a3 / $t0 too); entered by a direct C++ link (no entry of its own), the declared arguments as before
template <gaddr A, class... T>
inline void watch_regs(CallArgs& a, const T&... args) {
    const unsigned d = native_chain::t_depth;
    if (d > 0 && d <= native_chain::kMax && native_chain::t_chain[d - 1] == A)
        if (const CallArgs* in = detail::incoming()) { a = *in; return; }
    (detail::watch_arg(a, args), ...);
}

// decomp2host's prologue: reports the entry of the function at A with its arguments (this first for a member).
template <gaddr A, class... T>
inline void watch_self(const T&... args) {
    if (g_watch_hook == nullptr || A < kWatchLo || A >= kWatchHi || !watch_bit(A)) [[likely]] return;
    CallArgs a;
    watch_regs<A>(a, args...);
    g_watch_hook(A, a, nullptr);
}

// boot2: the self-reporting prologue as a scope (decomp2host emits `auto b3_watch_scope = b3host::watch_scope<A>(...)`):
// the entry now, the exit when the definition returns (result: an empty CallResult -- the definition's value is not
// observed) -- to the watch hook and to the oracle hook (native_boot's poll point at UpdatePort's return,
// which native Update__22CGtInputManagerPS2Pad2Fv reaches by a direct link).
// Nothing is reported while an exception unwinds.
template <gaddr A>
struct WatchScope {
    CallArgs a{};
    bool w = false, o = false;
    WatchScope() = default;
    WatchScope(const WatchScope&) = delete;
    WatchScope(WatchScope&& x) noexcept : a(x.a), w(x.w), o(x.o) { x.w = x.o = false; }   // returned by value
    ~WatchScope() noexcept(false) {
        if ((!w && !o) || std::uncaught_exceptions()) return;
        const CallResult r{};
        if (w && g_watch_hook) g_watch_hook(A, a, &r);
        if (o && g_oracle_hook) g_oracle_hook(A, a, &r);
    }
};
template <gaddr A, class... T>
inline WatchScope<A> watch_scope(const T&... args) {
    WatchScope<A> s;
    s.w = g_watch_hook != nullptr && A >= kWatchLo && A < kWatchHi && watch_bit(A);
    s.o = oracle_wants(A);
    if (!s.w && !s.o) [[likely]] return s;
    watch_regs<A>(s.a, args...);
    if (s.w) g_watch_hook(A, s.a, nullptr);
    if (s.o) g_oracle_hook(A, s.a, nullptr);
    return s;
}

}  // namespace b3host

#endif
