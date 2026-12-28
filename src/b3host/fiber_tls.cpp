// src/b3host/fiber_tls.cpp -- fibersd: the registry of b3host/fiber_tls.h and the guest thread's thread_locals that are
// public (inline thread_local in headers): the native call chain, the incoming argument registers, the open ptr_arg
// windows, b3asm's register file, hook_route's taken depth, the last foreign pointer, b3libm's cost, the crash report's
// thread name. host.cpp registers its own (the bounce arena, the stack range).
#include "b3host/fiber_tls.h"

#include "b3host/call.h"
#include "b3host/eeasm.h"
#include "b3host/hook_route.h"
#include "b3host/host.h"
#include "b3libm/ps2_core.h"
#include "b3report/thread_name.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <type_traits>
#include <vector>

namespace b3host::fiber_tls {

namespace {
struct Registry {
    std::vector<Slot> slots;
    std::vector<std::size_t> offsets;
    std::size_t bytes = 0;
    bool frozen = false;
};
Registry& reg() {
    static Registry* r = new Registry;   // never destroyed: blocks may be dropped late
    return *r;
}
constexpr std::size_t round16(std::size_t n) { return (n + 15) & ~std::size_t{15}; }
}  // namespace

struct Block {};

bool add(const Slot& s) {
    Registry& r = reg();
    if (r.frozen) {
        std::fprintf(stderr, "fiber_tls: slot %s added after the first guest thread's block\n", s.name);
        std::abort();
    }
    r.offsets.push_back(r.bytes);
    r.slots.push_back(s);
    r.bytes += round16(s.size);
    return true;
}

std::size_t slots() { return reg().slots.size(); }

Block* make_fresh() {
    Registry& r = reg();
    r.frozen = true;
    auto* p = static_cast<unsigned char*>(::operator new(std::max<std::size_t>(r.bytes, 16), std::align_val_t{16}));
    for (std::size_t i = 0; i < r.slots.size(); ++i) r.slots[i].fresh(p + r.offsets[i]);
    return reinterpret_cast<Block*>(p);
}

void exchange(Block* out, Block* in) {
    Registry& r = reg();
    auto* o = reinterpret_cast<unsigned char*>(out);
    auto* n = reinterpret_cast<unsigned char*>(in);
    for (std::size_t i = 0; i < r.slots.size(); ++i) {
        r.slots[i].exchange(o + r.offsets[i]);   // live -> out (out's stale values live for a moment)
        r.slots[i].exchange(n + r.offsets[i]);   // in -> live (the stale values into in)
    }
}

void drop(Block* b) {
    if (!b) return;
    Registry& r = reg();
    auto* p = reinterpret_cast<unsigned char*>(b);
    for (std::size_t i = 0; i < r.slots.size(); ++i)
        if (r.slots[i].destroy) r.slots[i].destroy(p + r.offsets[i]);
    ::operator delete(p, std::align_val_t{16});
}

namespace {
// a trivially copyable live value <-> its saved bytes
void swap_bytes(void* live, void* saved, std::size_t n) {
    alignas(16) unsigned char tmp[256];
    auto* a = static_cast<unsigned char*>(live);
    auto* b = static_cast<unsigned char*>(saved);
    while (n) {
        const std::size_t k = std::min(n, sizeof tmp);
        std::memcpy(tmp, b, k);
        std::memcpy(b, a, k);
        std::memcpy(a, tmp, k);
        a += k;
        b += k;
        n -= k;
    }
}

// ---- the native call chain (only the entries in use) ----
struct Chain {
    unsigned depth;
    gaddr chain[native_chain::kMax];
};
static_assert(std::is_trivially_copyable_v<Chain>);
void chain_fresh(void* s) { static_cast<Chain*>(s)->depth = 0; }
void chain_exchange(void* s) {
    Chain& c = *static_cast<Chain*>(s);
    const unsigned live = std::min(native_chain::t_depth, native_chain::kMax);
    const unsigned saved = std::min(c.depth, native_chain::kMax);
    swap_bytes(native_chain::t_chain, c.chain, std::max(live, saved) * sizeof(gaddr));
    std::swap(native_chain::t_depth, c.depth);
}

// ---- the incoming argument registers (pointers into the thread's own frames) ----
struct Incoming {
    const CallArgs* incoming;
    const detail::LazyIncoming* lazy;
};
void incoming_fresh(void* s) { *static_cast<Incoming*>(s) = {nullptr, nullptr}; }
void incoming_exchange(void* s) {
    Incoming& i = *static_cast<Incoming*>(s);
    std::swap(detail::t_incoming, i.incoming);
    std::swap(detail::t_lazy, i.lazy);
}

// ---- the open ptr_arg windows (only the ones open) ----
struct Bounce {
    unsigned n;
    unsigned window_calls;
    detail::BounceWindow w[detail::kMaxBounceWindows];
};
static_assert(std::is_trivially_copyable_v<Bounce>);
void bounce_fresh(void* s) {
    Bounce& b = *static_cast<Bounce*>(s);
    b.n = 0;
    b.window_calls = 0;
}
void bounce_exchange(void* s) {
    Bounce& b = *static_cast<Bounce*>(s);
    const unsigned live = std::min(detail::t_bounce_n, detail::kMaxBounceWindows);
    const unsigned saved = std::min(b.n, detail::kMaxBounceWindows);
    swap_bytes(detail::t_bounce, b.w, std::max(live, saved) * sizeof(detail::BounceWindow));
    std::swap(detail::t_bounce_n, b.n);
    std::swap(detail::t_window_calls, b.window_calls);
}

// ---- b3asm's register file (vf, acc, q, i, r, vi, gpr, fpr, sa, lo/hi, cmsar0) ----
static_assert(std::is_trivially_copyable_v<b3asm::State>);
void asm_fresh(void* s) { ::new (s) b3asm::State{}; }   // as a new host thread's (R = 1.0)
void asm_exchange(void* s) { swap_bytes(&b3asm::state(), s, sizeof(b3asm::State)); }

// ---- small values ----
struct Small {
    unsigned route_taken;
    gaddr last_foreign;
    bool any_foreign;
    std::uint32_t libm_cost;
    char named[sizeof b3port::detail::t_named];
};
void small_fresh(void* s) { std::memset(s, 0, sizeof(Small)); }
void small_exchange(void* s) {
    Small& m = *static_cast<Small*>(s);
    std::swap(t_route_taken, m.route_taken);
    std::swap(detail::t_last_foreign, m.last_foreign);
    std::swap(detail::t_any_foreign, m.any_foreign);
    std::swap(b3libm::ps2::cost, m.libm_cost);
    swap_bytes(b3port::detail::t_named, m.named, sizeof m.named);
}

[[maybe_unused]] const bool g_core = add({"native_chain", sizeof(Chain), chain_fresh, chain_exchange, nullptr}) &&
                                     add({"incoming", sizeof(Incoming), incoming_fresh, incoming_exchange, nullptr}) &&
                                     add({"bounce", sizeof(Bounce), bounce_fresh, bounce_exchange, nullptr}) &&
                                     add({"b3asm_state", sizeof(b3asm::State), asm_fresh, asm_exchange, nullptr}) &&
                                     add({"small", sizeof(Small), small_fresh, small_exchange, nullptr});
}  // namespace

}  // namespace b3host::fiber_tls
