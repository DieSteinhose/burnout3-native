// b3host core: the out-of-line parts of b3host/host.h and the decomp B3Ptr.h bridge.
#include <cstdlib>
#include <cstdio>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__) || defined(__linux__)
#include <pthread.h>
#endif
#include "b3host/host.h"
#include "b3host/call.h"   // perfA: DirectMode, the direct calls
#include "b3host/fiber_tls.h"   // fibersd

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <mutex>
#include <tuple>
#include <atomic>
#include <climits>
#include <memory>
#include <cstring>
#ifndef _WIN32
#include <dlfcn.h>
#include <signal.h>
#include <sys/mman.h>
#if !defined(__APPLE__)
#include <ucontext.h>   // (macOS refuses it without _XOPEN_SOURCE; the x86-64 handlers below are its only users)
#endif
#include <execinfo.h>
#endif
#include <unordered_map>
#include <vector>
#include <cstdio>

namespace b3host {

// boot2: B3HOST_FATAL_ABORT=1 turns a fatal error into abort() after printing it, so a crash handler (native_boot's)
// shows the host stack where it happened (there is no debugger on this host)
void diag(const char* tag, std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d, std::uint32_t e) {
    static const bool on = [] { const char* v = std::getenv("B3HOST_DIAG"); return v && *v && *v != '0'; }();
    if (on) std::fprintf(stderr, "diag %s %08X %u %u %u %u\n", tag, a, b, c, d, e);
}
void draft_fall_off(const char* site) {
    static std::mutex m;
    static std::vector<const char*> seen;
    const std::lock_guard<std::mutex> lock(m);
    if (std::find(seen.begin(), seen.end(), site) != seen.end()) return;
    seen.push_back(site);
    std::fprintf(stderr, "b3host: draft path reached (no retail value, returning a defined one; noted once): %s\n", site);
}
void fatal(const std::string& message) {
    static const bool abort_on = [] { const char* e = std::getenv("B3HOST_FATAL_ABORT"); return e && *e == '1'; }();
    const std::string full = g_fatal_context ? message + "; " + g_fatal_context() : message;
    if (abort_on) {
        std::fprintf(stderr, "fatal (B3HOST_FATAL_ABORT): %s\n", full.c_str());
        std::abort();
    }
    throw HostError(full);
}
void fatal_guest_pointer(gaddr address, std::uint32_t len) {
    char m[160];
    std::snprintf(m, sizeof m, "b3host: guest pointer outside RAM/scratchpad dereferenced: address %08X (%u bytes)",
                  static_cast<unsigned>(address), static_cast<unsigned>(len));
    fatal(m);
}

// mac3: the calling thread's own stack (host.h detail::StackRange): Linux pthread_getattr_np, macOS
// pthread_get_stackaddr_np (the top) / pthread_get_stacksize_np, Windows the TIB's StackBase / StackLimit (per fiber:
// read each time); elsewhere unknown (no clamp)
namespace detail {
namespace {
// fibersd: a guest thread on a fiber (b3host/fiber_tls.h): its stack, set at its start and carried by its slot (hi null:
// the host thread's own stack, below)
thread_local StackRange t_fiber_stack = {nullptr, nullptr};
}  // namespace
StackRange thread_stack() {
    if (t_fiber_stack.hi) return t_fiber_stack;
#if defined(_WIN32)
    const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
    return {static_cast<const std::uint8_t*>(tib->StackLimit), static_cast<const std::uint8_t*>(tib->StackBase)};
#elif defined(__APPLE__) || defined(__linux__)
    thread_local StackRange r = {nullptr, nullptr};
    thread_local bool known = false;
    if (!known) {
        known = true;
#if defined(__APPLE__)
        const auto* top = static_cast<const std::uint8_t*>(pthread_get_stackaddr_np(pthread_self()));
        r = {top - pthread_get_stacksize_np(pthread_self()), top};
#else
        pthread_attr_t at;
        if (pthread_getattr_np(pthread_self(), &at) == 0) {
            void* lo = nullptr;
            std::size_t size = 0;
            if (pthread_attr_getstack(&at, &lo, &size) == 0)
                r = {static_cast<const std::uint8_t*>(lo), static_cast<const std::uint8_t*>(lo) + size};
            pthread_attr_destroy(&at);
        }
#endif
    }
    return r;
#else
    return {nullptr, nullptr};
#endif
}
}  // namespace detail

bool try_guest_address(const void* host, gaddr& out) {
    out = 0;
    if (!host) return true;
    if (detail::is_foreign(host)) { out = static_cast<gaddr>(reinterpret_cast<std::uintptr_t>(host)); return true; }   // boot2
    const Windows& w = detail::g_windows;
    const auto p = reinterpret_cast<std::uintptr_t>(host);
    if (w.ram) {
        const auto base = reinterpret_cast<std::uintptr_t>(w.ram);
        if (p >= base && p - base < w.ram_size) { out = static_cast<gaddr>(p - base); return true; }
    }
    if (w.scratchpad) {
        const auto base = reinterpret_cast<std::uintptr_t>(w.scratchpad);
        if (p >= base && p - base < kScratchpadSize) { out = kScratchpadBase + static_cast<gaddr>(p - base); return true; }
    }
    return false;
}

namespace detail {
namespace {
struct BounceTable {
    std::mutex m;
    std::unordered_map<const void*, BounceSite> sites;
};
BounceTable& bounce_table() {
    static BounceTable* t = new BounceTable;   // never destroyed: guest threads may still open windows at exit
    return *t;
}
}  // namespace
namespace {
struct ArenaHolder {
    BounceArena a{nullptr, 0, 0};
    ~ArenaHolder() { std::free(a.base); }
};
thread_local ArenaHolder t_arena;
constexpr std::uint32_t kArenaBytes = 64 * 1024;   // 64 windows of 256 bytes need ~45 KB (snapshot + guest bytes each)
}  // namespace
BounceArena& bounce_arena() {
    BounceArena& a = t_arena.a;
    if (!a.base) {
        a.base = static_cast<std::uint8_t*>(std::malloc(kArenaBytes));
        a.cap = a.base ? kArenaBytes : 0;
        a.top = 0;
    }
    return a;
}
// fibersd: the arena is the guest thread's (its windows are LIFO among themselves only): one per guest thread, carried
// with it (b3host/fiber_tls.h), freed when the thread is gone
namespace {
void arena_fresh(void* s) { *static_cast<BounceArena*>(s) = BounceArena{nullptr, 0, 0}; }
void arena_exchange(void* s) { std::swap(t_arena.a, *static_cast<BounceArena*>(s)); }
void arena_destroy(void* s) { std::free(static_cast<BounceArena*>(s)->base); }
void stack_fresh(void* s) { *static_cast<StackRange*>(s) = StackRange{nullptr, nullptr}; }
void stack_exchange(void* s) { std::swap(t_fiber_stack, *static_cast<StackRange*>(s)); }
[[maybe_unused]] const bool g_fiber_slots =
    fiber_tls::add({"bounce_arena", sizeof(BounceArena), arena_fresh, arena_exchange, arena_destroy}) &&
    fiber_tls::add({"stack_range", sizeof(StackRange), stack_fresh, stack_exchange, nullptr});
}  // namespace
void note_bounce_open(std::uint32_t bytes, const void* site) {
    BounceTable& t = bounce_table();
    std::lock_guard<std::mutex> lock(t.m);
    BounceSite& s = t.sites[site];
    s.site = site;
    ++s.opens;
    if (bytes > s.max_bytes) s.max_bytes = bytes;
}
// perfA (experiment): B3_BOUNCE_STATS=1 -- every window's site, pointee type, size, host stack or not; printed at exit
namespace {
struct KindKey { const void* site; const char* type; std::uint32_t need; bool stack, chr; bool operator<(const KindKey& o) const {
    return std::tie(site, type, need, stack, chr) < std::tie(o.site, o.type, o.need, o.stack, o.chr); } };
struct KindTable { std::mutex m; std::map<KindKey, std::uint64_t> n; };
KindTable* g_kt = nullptr;
KindTable& kind_table() {
    static KindTable* t = [] {
        auto* k = g_kt = new KindTable;
        std::atexit([] {
            KindTable& kt = *g_kt;
            std::vector<std::pair<KindKey, std::uint64_t>> v(kt.n.begin(), kt.n.end());
            std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
            const char* base = nullptr;
#ifndef _WIN32
            Dl_info self{};
            if (dladdr(reinterpret_cast<void*>(&note_bounce_kind), &self)) base = static_cast<const char*>(self.dli_fbase);
#endif
            for (const auto& e : v)
                std::fprintf(stderr, "[bounce] %10llu site +0x%zx type %s need %u %s%s\n", (unsigned long long)e.second,
                             static_cast<std::size_t>(static_cast<const char*>(e.first.site) - base),
                             e.first.type, e.first.need, e.first.stack ? "stack" : "other", e.first.chr ? " char" : "");
        });
        return k;
    }();
    return *t;
}
}  // namespace
void note_bounce_kind(const void* site, const char* type, std::uint32_t need, bool on_stack, bool is_char) {
    KindTable& t = kind_table();
    std::lock_guard<std::mutex> lock(t.m);
    ++t.n[KindKey{site, type, need, on_stack, is_char}];
}
namespace {
// perf (why): the ABI path's calls by callee, the reason they were not direct and the caller's plan
enum AbiWhy : int { kNoRow, kUncodable, kNoDirect, kMismatch, kHooked, kWatch, kOracle, kCounting, kModeOff, kArgs, kNWhy };
const char* const kWhyName[kNWhy] = {"no-row", "uncodable", "no-direct", "plan-mismatch", "hooked", "watched", "oracle",
                                     "counting", "mode-off", "args(G/gp)"};
struct AbiKey { gaddr callee; int why; const char* plan; bool operator<(const AbiKey& o) const {
    return std::tie(callee, why, plan) < std::tie(o.callee, o.why, o.plan); } };
struct AbiTable { std::mutex m; std::map<AbiKey, std::pair<std::uint64_t, std::uint64_t>> n; std::map<gaddr, std::uint64_t> direct; };
AbiTable* g_abi = nullptr;
std::string plan_string(std::uint64_t code) {   // a row's plan code back to its string (G shown as P)
    static const char kDigit[8] = {'?', 'P', 'I', 'F', 'Q', ':', 'V', '?'};
    std::string r;
    for (; code; code /= 8u) r.insert(r.begin(), kDigit[code % 8u]);
    return r.empty() ? std::string("-") : r;
}
AbiTable& abi_table() {
    static AbiTable* t = [] {
        g_abi = new AbiTable;
        std::atexit([] {
            AbiTable& at = *g_abi;
            std::uint64_t calls = 0, wins = 0, by[kNWhy] = {}, direct = 0;
            std::map<gaddr, std::uint64_t> per_callee;
            for (const auto& e : at.n) {
                calls += e.second.first; wins += e.second.second; by[e.first.why] += e.second.first;
                per_callee[e.first.callee] += e.second.first;
            }
            for (const auto& e : at.direct) direct += e.second;
            std::fprintf(stderr, "[abi] %llu calls by the ABI, %llu with windows, %zu callees; %llu direct calls (B3_ABI_WHY builds)\n",
                         (unsigned long long)calls, (unsigned long long)wins, per_callee.size(), (unsigned long long)direct);
            for (int w = 0; w < kNWhy; ++w)
                if (by[w]) std::fprintf(stderr, "[abi-why] %-14s %llu\n", kWhyName[w], (unsigned long long)by[w]);
            for (const auto& e : per_callee)
                std::fprintf(stderr, "[abi] %08X %llu\n", e.first, (unsigned long long)e.second);
            for (const auto& e : at.n) {
                const NativeOverride* n = native_override(e.first.callee);
                std::fprintf(stderr, "[abi-site] %08X %s caller %s row %s %llu %llu\n", e.first.callee, kWhyName[e.first.why],
                             e.first.plan, n ? plan_string(n->plan).c_str() : "-", (unsigned long long)e.second.first,
                             (unsigned long long)e.second.second);
            }
            for (const auto& e : at.direct)
                std::fprintf(stderr, "[direct] %08X %llu\n", e.first, (unsigned long long)e.second);
        });
        return g_abi;
    }();
    return *t;
}
}  // namespace
void note_abi_call(gaddr callee, bool windows, std::uint64_t plan, const char* plan_s) {   // perfA (dev): call.h DirectCall's ABI path
    const NativeOverride* n = native_override(callee);
    int why;
    const DirectMode& m = direct_mode();
    if (!n) why = kNoRow;
    else if (plan == 0) why = kUncodable;
    else if (n->direct == nullptr || n->plan == 0) why = kNoDirect;
    else if (n->plan != plan) why = kMismatch;
    else if (n->entry != n->generated) why = kHooked;
    else if (!m.on) why = kModeOff;
    else if (g_count_nested) why = kCounting;
    else if (g_watch_hook != nullptr && callee >= kWatchLo && callee < kWatchHi && watch_bit(callee) && !self_watched(callee)) why = kWatch;
    else if (oracle_wants(callee)) why = kOracle;
    else why = kArgs;   // (B3_DIRECT_RANGE / _MIX aside: the arguments -- a G slot's host pointer, a gp without a host address)
    AbiTable& t = abi_table();
    std::lock_guard<std::mutex> l(t.m);
    auto& v = t.n[AbiKey{callee, why, plan_s}];
    ++v.first;
    if (windows) ++v.second;
}
void note_direct_call(gaddr callee) {
    AbiTable& t = abi_table();
    std::lock_guard<std::mutex> l(t.m);
    ++t.direct[callee];
}
void debug_abi_log(const char* what, gaddr fn, const CallArgs& a, unsigned n_set) {   // perfA (dev): B3_DEBUG_ABI
    const unsigned d = native_chain::t_depth < native_chain::kMax ? native_chain::t_depth : native_chain::kMax;
    std::fprintf(stderr, "[dabi] %s %08X set %u a0 %08X a1 %08X a2 %08X a3 %08X sp %08X | top %08X depth %u\n", what, fn, n_set,
                 a.gpr[0].w[0], a.gpr[1].w[0], a.gpr[2].w[0], a.gpr[3].w[0], a.sp, d ? native_chain::t_chain[d - 1] : 0u, d);
}
bool bounce_stats() {   // perfA (dev): call.h PtrArg's window statistics
    static const bool f = [] { const char* e = std::getenv("B3_BOUNCE_STATS"); return e && *e == '1'; }();
    return f;
}
// perfA (batch A): the direct calls' run-time switch (call.h DirectCall): B3_DIRECT=0 sends every call through the
// guest ABI; B3_DIRECT_MIX=<seed> a fixed pseudo-random half of the addresses (the mixed-gate check)
void watch_arm();   // (below: B3_WATCH_WRITE)
DirectMode& direct_mode() {
    static DirectMode m = [] {
        watch_arm();   // (dev: B3_WATCH_WRITE; after native_play's own handlers are in)
        DirectMode d;
        if (const char* e = std::getenv("B3_DIRECT")) d.on = !(e[0] == '0' && e[1] == 0);
        if (const char* e = std::getenv("B3_DIRECT_MIX")) d.mix = static_cast<std::uint32_t>(std::strtoul(e, nullptr, 0));
        if (const char* e = std::getenv("B3_DIRECT_RANGE")) {   // <lo>-<hi>, hex: direct calls only to targets in [lo, hi)
            char* end = nullptr;
            d.lo = static_cast<gaddr>(std::strtoul(e, &end, 16));
            if (end && *end == '-') d.hi = static_cast<gaddr>(std::strtoul(end + 1, nullptr, 16));
        }
        g_direct_plain = d.on && d.mix == 0 && d.hi == 0 ? 1 : 2;   // perf (item 3): the gate's inline byte
        return d;
    }();
    return m;
}
// ---- perfA (audit §3.1, dev): the guard-page windows (host.h GuardWin) ----
namespace {
constexpr std::uint32_t kGuardPage = 4096;
struct GuardSlotW { std::atomic<std::uintptr_t> page{0}; gaddr obj = 0; std::uint32_t need = 0; const char* type = nullptr; const void* site = nullptr; };
constexpr int kGuardWins = 64;
GuardSlotW g_gw[kGuardWins];
struct GuardHit { const void* site; const char* type; std::uint32_t need; std::int32_t off; bool write; };
constexpr unsigned kGuardHits = 1u << 16;
GuardHit g_hits[kGuardHits];
std::atomic<unsigned> g_nhits{0};
#ifndef _WIN32
struct sigaction g_old_segv;
// perfA (dev): B3_WATCH_WRITE=<guest addr>[,...] (hex, up to 4): who writes those words -- each one's page is made
// read-only; a write fault opens it, single-steps the store (the trap flag) and closes it again; a store to a watched
// word is logged with the native call chain (guest addresses) and a host backtrace, and the value it left
struct WatchW { gaddr g = 0; std::uintptr_t h = 0, page = 0; unsigned hits = 0; };
// range mode (B3_WATCH_WRITE=<lo>-<hi>): every store in [lo, hi) logged compactly (address, the 16 bytes there after
// the store, the native chain's last 3) -- two builds' logs diffed find the first store that differs
std::uintptr_t g_wr_lo = 0, g_wr_hi = 0;
gaddr g_wr_glo = 0;
thread_local std::uintptr_t t_wr_addr = 0;
WatchW g_ww[4];
unsigned g_nww = 0;
unsigned g_ww_max = 40;   // B3_WATCH_MAX: stores logged per word
bool g_ww_bt = true;      // B3_WATCH_BT=0: no host backtraces (compact logs)
thread_local std::uintptr_t t_ww_rearm = 0;   // the page to close again after the single step
thread_local int t_ww_hit = -1;                // the watched word the stepped store hit
// perf37 (dev): B3_WATCH_RW=<lo>-<hi>[,<lo>-<hi>...] (hex guest ranges, up to 4): who reads and who writes them --
// their pages are made inaccessible; every access faults, is counted by the accessing host instruction (read / write,
// the guest range it touched, the native chain's innermost guest function), single-stepped and the page closed again.
// For naming every reader of RenderWare's packet buffers (audit 3.7): counted, not logged, so a window of a race runs
// at a usable speed; the table is printed when the watch ends (B3_WATCH_UNTIL) or at exit. Armed as B3_WATCH_WRITE is
// (B3_WATCH_AT). Async-signal-safe: a fixed table, no allocation in the handler. Limits (3.7 review): another thread
// can touch a page while the faulting thread has it open for its single step -- that access is not counted (a reader on
// the render thread can be undercounted or missed; a second run with the ranges split otherwise lowers the chance); a
// system call handed a watched page fails with EFAULT instead of faulting (file writes from guest RAM silently fail
// while armed); x86-64 only (the single step and the faulting instruction are read from its context): refused elsewhere.
struct RwRange { std::uintptr_t lo = 0, hi = 0; gaddr glo = 0; };
RwRange g_rw[4];
unsigned g_nrw = 0;
struct RwHit { std::uintptr_t rip = 0; gaddr top = 0, lo = 0, hi = 0; std::uint64_t n = 0; bool wr = false; };
constexpr unsigned kRwHits = 8192;
RwHit g_rw_hits[kRwHits];
std::atomic<std::uint64_t> g_rw_lost{0};
thread_local std::uintptr_t t_rw_rearm[4];
thread_local unsigned t_rw_nrearm = 0;
bool rw_fault(std::uintptr_t a, void* uc) {
    for (unsigned r = 0; r < g_nrw; ++r) {
        if (a < g_rw[r].lo || a >= g_rw[r].hi) continue;
        const std::uintptr_t page = a & ~std::uintptr_t(kGuardPage - 1);
        mprotect(reinterpret_cast<void*>(page), kGuardPage, PROT_READ | PROT_WRITE);
        if (t_rw_nrearm < 4) t_rw_rearm[t_rw_nrearm++] = page;
        std::uintptr_t rip = 0;
        bool wr = false;
#if defined(__x86_64__)
        rip = static_cast<std::uintptr_t>(static_cast<ucontext_t*>(uc)->uc_mcontext.gregs[REG_RIP]);
        wr = (static_cast<ucontext_t*>(uc)->uc_mcontext.gregs[REG_ERR] & 2) != 0;
#endif
        const unsigned d = native_chain::t_depth < native_chain::kMax ? native_chain::t_depth : native_chain::kMax;
        const gaddr top = d ? native_chain::t_chain[d - 1] : 0;
        const gaddr g = g_rw[r].glo + static_cast<gaddr>(a - g_rw[r].lo);
        unsigned h = static_cast<unsigned>((rip * 0x9E3779B97F4A7C15ull) >> 51) ^ (wr ? 1u : 0u) ^ (top * 0x9E3779B1u >> 19);
        for (unsigned i = 0; i < kRwHits; ++i, h = (h + 1) & (kRwHits - 1)) {
            RwHit& e = g_rw_hits[h & (kRwHits - 1)];
            if (e.n == 0) { e.rip = rip; e.wr = wr; e.top = top; e.lo = e.hi = g; }
            else if (e.rip != rip || e.wr != wr || e.top != top) continue;
            ++e.n;
            if (g < e.lo) e.lo = g;
            if (g > e.hi) e.hi = g;
            goto counted;
        }
        g_rw_lost.fetch_add(1, std::memory_order_relaxed);
    counted:
#if defined(__x86_64__)
        static_cast<ucontext_t*>(uc)->uc_mcontext.gregs[REG_EFL] |= 0x100;   // one instruction, then ww_trap closes it
#endif
        return true;
    }
    return false;
}
void rw_report() {
    if (!g_nrw) return;
    std::vector<const RwHit*> v;
    for (const RwHit& e : g_rw_hits) if (e.n) v.push_back(&e);
    std::sort(v.begin(), v.end(), [](const RwHit* a, const RwHit* b) { return a->n > b->n; });
    std::fprintf(stderr, "[watch-rw] %zu accessing instructions, %llu accesses not counted (table full)\n", v.size(),
                 static_cast<unsigned long long>(g_rw_lost.load()));
    for (const RwHit* e : v) {
        Dl_info di{};
        const char* mod = "?";
        std::uintptr_t off = e->rip;
        if (dladdr(reinterpret_cast<void*>(e->rip), &di) && di.dli_fname) { mod = std::strrchr(di.dli_fname, '/') ? std::strrchr(di.dli_fname, '/') + 1 : di.dli_fname; off = e->rip - reinterpret_cast<std::uintptr_t>(di.dli_fbase); }
        std::fprintf(stderr, "[watch-rw] %10llu %c %s+0x%zx guest %08X-%08X in %08X\n", static_cast<unsigned long long>(e->n), e->wr ? 'W' : 'R',
                     mod, static_cast<std::size_t>(off), e->lo, e->hi, e->top);   // (the guest function: gen/native/table/functions.tsv)
    }
}
bool ww_fault(std::uintptr_t a, void* uc) {
    if (g_nrw && rw_fault(a, uc)) return true;
    if (g_wr_hi && a >= g_wr_lo && a < g_wr_hi) {
        const std::uintptr_t page = a & ~std::uintptr_t(kGuardPage - 1);
        mprotect(reinterpret_cast<void*>(page), kGuardPage, PROT_READ | PROT_WRITE);
        t_ww_rearm = page;
        t_wr_addr = a;
#if defined(__x86_64__)
        static_cast<ucontext_t*>(uc)->uc_mcontext.gregs[REG_EFL] |= 0x100;
#endif
        return true;
    }
    for (unsigned k = 0; k < g_nww; ++k) {
        WatchW& w = g_ww[k];
        if (a < w.page || a >= w.page + kGuardPage) continue;
        mprotect(reinterpret_cast<void*>(w.page), kGuardPage, PROT_READ | PROT_WRITE);
        t_ww_rearm = w.page;
        t_ww_hit = -1;
        for (unsigned j = 0; j < g_nww; ++j)
            if (a <= g_ww[j].h && g_ww[j].h < a + 16 && g_ww[j].hits < g_ww_max) t_ww_hit = int(j);   // (an access of up to 16 bytes covering it)
        if (t_ww_hit >= 0) {
            WatchW& h = g_ww[t_ww_hit];
            std::fprintf(stderr, "[watch] write to %08X (now %08X) #%u; native chain:", h.g, *reinterpret_cast<const std::uint32_t*>(h.h), ++h.hits);
            const unsigned d = native_chain::t_depth < native_chain::kMax ? native_chain::t_depth : native_chain::kMax;
            for (unsigned i = 0; i < d; ++i) std::fprintf(stderr, " %08X", native_chain::t_chain[i]);
            std::fprintf(stderr, "\n");
            if (g_ww_bt) {
                void* bt[24];
                const int n = backtrace(bt, 24);
                backtrace_symbols_fd(bt, n, 2);
            }
        }
#if defined(__x86_64__)
        static_cast<ucontext_t*>(uc)->uc_mcontext.gregs[REG_EFL] |= 0x100;   // the trap flag: one instruction
#endif
        return true;
    }
    return false;
}
void ww_trap(int, siginfo_t*, void* uc) {
#if defined(__x86_64__)
    static_cast<ucontext_t*>(uc)->uc_mcontext.gregs[REG_EFL] &= ~0x100;
#endif
    if (t_wr_addr) {
        const std::uintptr_t a = t_wr_addr & ~std::uintptr_t(3);
        const unsigned d = native_chain::t_depth < native_chain::kMax ? native_chain::t_depth : native_chain::kMax;
        const auto* w = reinterpret_cast<const std::uint32_t*>(a);
        std::fprintf(stderr, "[ws] %08X %08X %08X %08X %08X |", g_wr_glo + static_cast<gaddr>(a - g_wr_lo), w[0], w[1], w[2], w[3]);
        for (unsigned i = d > 3 ? d - 3 : 0; i < d; ++i) std::fprintf(stderr, " %08X", native_chain::t_chain[i]);
        std::fprintf(stderr, "\n");
        t_wr_addr = 0;
    }
    if (t_ww_hit >= 0) {
        const WatchW& h = g_ww[t_ww_hit];
        std::fprintf(stderr, "[watch]   %08X now %08X\n", h.g, *reinterpret_cast<const std::uint32_t*>(h.h));
        t_ww_hit = -1;
    }
    if (t_ww_rearm) { mprotect(reinterpret_cast<void*>(t_ww_rearm), kGuardPage, PROT_READ); t_ww_rearm = 0; }
    for (unsigned i = 0; i < t_rw_nrearm; ++i) mprotect(reinterpret_cast<void*>(t_rw_rearm[i]), kGuardPage, PROT_NONE);
    t_rw_nrearm = 0;
}
void guard_segv(int sig, siginfo_t* si, void* uc) {
    const auto a = reinterpret_cast<std::uintptr_t>(si->si_addr);
    if ((g_nww || g_wr_hi || g_nrw) && ww_fault(a, uc)) return;
    for (auto& g : g_gw) {
        const std::uintptr_t p = g.page.load(std::memory_order_acquire);
        if (p == 0 || a < p || a >= p + kGuardPage) continue;
        bool wr = false;
#if defined(__x86_64__)
        wr = (static_cast<ucontext_t*>(uc)->uc_mcontext.gregs[REG_ERR] & 2) != 0;
#endif
        const gaddr ga = static_cast<gaddr>(p - reinterpret_cast<std::uintptr_t>(g_windows.ram)) + static_cast<gaddr>(a - p);
        const unsigned k = g_nhits.fetch_add(1, std::memory_order_relaxed);
        if (k < kGuardHits) g_hits[k] = {g.site, g.type, g.need, static_cast<std::int32_t>(ga - g.obj), wr};
        mprotect(reinterpret_cast<void*>(p), kGuardPage, PROT_READ | PROT_WRITE);
        g.page.store(0, std::memory_order_release);
        return;
    }
    sigaction(SIGSEGV, &g_old_segv, nullptr);   // not ours: the previous handler takes the re-fault
    (void)sig;
}
void guard_report() {
    struct K { const void* site; const char* type; std::uint32_t need; bool operator<(const K& o) const { return std::tie(site, type, need) < std::tie(o.site, o.type, o.need); } };
    struct V { std::int32_t lo = INT32_MAX, hi = INT32_MIN; unsigned n = 0, writes = 0; };
    std::map<K, V> m;
    const unsigned n = std::min(g_nhits.load(), kGuardHits);
    for (unsigned k = 0; k < n; ++k) {
        V& v = m[K{g_hits[k].site, g_hits[k].type, g_hits[k].need}];
        v.lo = std::min(v.lo, g_hits[k].off); v.hi = std::max(v.hi, g_hits[k].off); ++v.n; v.writes += g_hits[k].write;
    }
    const char* base = nullptr;
    Dl_info self{};
    if (dladdr(reinterpret_cast<void*>(&guard_report), &self)) base = static_cast<const char*>(self.dli_fbase);
    std::fprintf(stderr, "[bounce-guard] %u faults (%s), %zu sites\n", g_nhits.load(), bounce_guard() == 1 ? "after" : "before", m.size());
    for (const auto& e : m)
        std::fprintf(stderr, "[bounce-guard] site +0x%zx type %s need %u offsets %d..%d faults %u writes %u\n",
                     static_cast<std::size_t>(static_cast<const char*>(e.first.site) - base), e.first.type, e.first.need,
                     e.second.lo, e.second.hi, e.second.n, e.second.writes);
}
#endif
}  // namespace
void watch_disarm_now() {   // perfA (dev): B3_WATCH_UNTIL (native_play): the range opened again, nothing more logged
#ifndef _WIN32
    if (g_wr_hi) { mprotect(reinterpret_cast<void*>(g_wr_lo), g_wr_hi - g_wr_lo, PROT_READ | PROT_WRITE); g_wr_hi = 0; }
    for (unsigned k = 0; k < g_nww; ++k) mprotect(reinterpret_cast<void*>(g_ww[k].page), kGuardPage, PROT_READ | PROT_WRITE);
    g_nww = 0;
    for (unsigned k = 0; k < g_nrw; ++k) mprotect(reinterpret_cast<void*>(g_rw[k].lo), g_rw[k].hi - g_rw[k].lo, PROT_READ | PROT_WRITE);
    rw_report();
    g_nrw = 0;
#endif
}
void watch_arm_now();
void watch_arm() {
    if (const char* at = std::getenv("B3_WATCH_AT"); at && *at) return;   // (armed at that VBlank: watch_vblank)
    watch_arm_now();
}
// B3_WATCH_AT=<VBlank> (decimal): B3_WATCH_WRITE armed when that VBlank starts instead of at the first call (the stores
// before it, a boot's, not logged); called by the platform at every VBlank
void watch_vblank(std::uint64_t vblank) {
    static const std::uint64_t at = [] {
        const char* e = std::getenv("B3_WATCH_AT");
        return e && *e ? static_cast<std::uint64_t>(std::strtoull(e, nullptr, 10)) : ~std::uint64_t{0};
    }();
    if (vblank == at) watch_arm_now();
}
void watch_arm_now() {
#ifndef _WIN32
    static bool done = false;
    const char* e = std::getenv("B3_WATCH_WRITE");
    const char* erw = std::getenv("B3_WATCH_RW");
    if (done || ((!e || !*e) && (!erw || !*erw)) || !g_windows.ram) return;
    done = true;
    if (!e) e = "";
#if !defined(__x86_64__)
    if (erw && *erw) {   // (no single step here: each page would open once and stay open -- nothing counted after)
        std::fprintf(stderr, "host: B3_WATCH_RW is x86-64 only: ignored\n");
        erw = nullptr;
    }
#endif
    for (const char* p = erw ? erw : ""; *p && g_nrw < 4;) {   // perf37: B3_WATCH_RW ranges (page-aligned outward)
        char* end = nullptr;
        const gaddr lo = static_cast<gaddr>(std::strtoul(p, &end, 16)) & ~(kGuardPage - 1u);
        if (end == p || *end != '-') break;
        const char* q = end + 1;
        const gaddr hi = (static_cast<gaddr>(std::strtoul(q, &end, 16)) + kGuardPage - 1u) & ~(kGuardPage - 1u);
        RwRange& r = g_rw[g_nrw++];
        const bool spr = lo >= 0x70000000u;   // the scratchpad (its own host window): RW builds its packets there
        const std::uintptr_t base = spr ? reinterpret_cast<std::uintptr_t>(g_windows.scratchpad) - 0x70000000u : reinterpret_cast<std::uintptr_t>(g_windows.ram);
        r.glo = lo;
        r.lo = base + lo;
        r.hi = base + hi;
        p = *end == ',' ? end + 1 : end;
    }
    if (g_nrw) std::atexit(rw_report);
    if (const char* m = std::getenv("B3_WATCH_MAX")) g_ww_max = static_cast<unsigned>(std::strtoul(m, nullptr, 0));
    if (const char* m = std::getenv("B3_WATCH_BT")) g_ww_bt = *m != '0';
    if (const char* dash = std::strchr(e, '-')) {   // range mode
        const gaddr lo = static_cast<gaddr>(std::strtoul(e, nullptr, 16)) & ~(kGuardPage - 1u);
        const gaddr hi = (static_cast<gaddr>(std::strtoul(dash + 1, nullptr, 16)) + kGuardPage - 1u) & ~(kGuardPage - 1u);
        g_wr_glo = lo;
        g_wr_lo = reinterpret_cast<std::uintptr_t>(g_windows.ram) + lo;
        g_wr_hi = reinterpret_cast<std::uintptr_t>(g_windows.ram) + hi;
        e = "";
    }
    for (const char* p = e; *p && g_nww < 4;) {
        char* end = nullptr;
        const gaddr g = static_cast<gaddr>(std::strtoul(p, &end, 16));
        if (end == p) break;
        WatchW& w = g_ww[g_nww++];
        w.g = g & ~3u;
        w.h = reinterpret_cast<std::uintptr_t>(g_windows.ram) + w.g;
        w.page = w.h & ~std::uintptr_t(kGuardPage - 1);
        p = *end == ',' ? end + 1 : end;
    }
    struct sigaction sa{};
    sa.sa_sigaction = guard_segv;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &g_old_segv);
    struct sigaction st{};
    st.sa_sigaction = ww_trap;
    st.sa_flags = SA_SIGINFO;
    sigemptyset(&st.sa_mask);
    sigaction(SIGTRAP, &st, nullptr);
    for (unsigned k = 0; k < g_nww; ++k) {
        mprotect(reinterpret_cast<void*>(g_ww[k].page), kGuardPage, PROT_READ);
        std::fprintf(stderr, "[watch] writes to %08X watched\n", g_ww[k].g);
    }
    for (unsigned k = 0; k < g_nrw; ++k) {
        mprotect(reinterpret_cast<void*>(g_rw[k].lo), g_rw[k].hi - g_rw[k].lo, PROT_NONE);
        std::fprintf(stderr, "[watch-rw] every access to %08X-%08X counted\n", g_rw[k].glo, g_rw[k].glo + static_cast<gaddr>(g_rw[k].hi - g_rw[k].lo));
    }
    if (g_wr_hi) {
        mprotect(reinterpret_cast<void*>(g_wr_lo), g_wr_hi - g_wr_lo, PROT_READ);
        std::fprintf(stderr, "[watch] every store in %08X-%08X logged\n", g_wr_glo, g_wr_glo + static_cast<gaddr>(g_wr_hi - g_wr_lo));
    }
#endif
}
int bounce_guard() {
    static const int m = [] {
        const char* e = std::getenv("B3_BOUNCE_GUARD");
        if (!e || !*e) return 0;
        const int v = std::strcmp(e, "before") == 0 ? 2 : 1;
#ifndef _WIN32
        struct sigaction sa{};
        sa.sa_sigaction = guard_segv;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigemptyset(&sa.sa_mask);
        sigaction(SIGSEGV, &sa, &g_old_segv);
        std::atexit(guard_report);
        return v;
#else
        return 0;
#endif
    }();
    return m;
}
gaddr guard_open(GuardWin& w, const std::uint8_t* h, std::uint32_t need, std::uint32_t lead, std::uint32_t n,
                 const char* type, const void* site, std::uint32_t align) {
    const gaddr sp0 = backend().stack_pointer();
    gaddr win, page, frame;
    if (bounce_guard() == 1) {   // the object's end at a page boundary, that page protected
        const gaddr e = (sp0 - kGuardPage) & ~(kGuardPage - 1u);
        page = e;
        win = (e - (need ? need : 1u) - lead) & ~(align - 1u);   // (the pointee's alignment: sizeof is a multiple of it)
        frame = win & ~15u;
    } else {                    // the object's start at a page boundary, the page before it protected
        const gaddr st = (sp0 - (n - lead) - 64u) & ~(kGuardPage - 1u);
        page = st - kGuardPage;
        win = st - lead;
        frame = page;
    }
    w.sp_saved = sp0;
    w.frame = frame;
    w.win = win;
    w.n = n;
    w.host = h;
    const std::uint32_t span = sp0 - frame;
    w.under = new std::uint8_t[span];
    copy_from_guest(w.under, frame, span);
    w.before = new std::uint8_t[n];
    std::memcpy(w.before, h, n);
    backend().set_stack_pointer(frame);
    copy_to_guest(win, w.before, n);
    w.slot = -1;
#ifndef _WIN32
    for (int k = 0; k < kGuardWins; ++k) {
        GuardSlotW& g = g_gw[k];
        if (g.page.load(std::memory_order_relaxed) != 0) continue;
        g.obj = win + lead;
        g.need = need;
        g.type = type;
        g.site = site;
        auto* hp = static_cast<std::uint8_t*>(host_pointer(page, kGuardPage));
        if (!hp) break;
        g.page.store(reinterpret_cast<std::uintptr_t>(hp), std::memory_order_release);
        mprotect(hp, kGuardPage, PROT_NONE);
        w.slot = k;
        break;
    }
#endif
    return win;
}
void guard_share(gaddr g, std::uint32_t need) {
#ifndef _WIN32
    for (auto& s : g_gw) {   // a shared pointer whose bytes reach into a guard page: not an outside access
        const std::uintptr_t p = s.page.load(std::memory_order_acquire);
        if (p == 0) continue;
        const gaddr pg = static_cast<gaddr>(p - reinterpret_cast<std::uintptr_t>(g_windows.ram));
        if (g < pg + kGuardPage && g + (need ? need : 1u) > pg) {
            mprotect(reinterpret_cast<void*>(p), kGuardPage, PROT_READ | PROT_WRITE);
            s.page.store(0, std::memory_order_release);
        }
    }
#else
    (void)g; (void)need;
#endif
}
void guard_close(GuardWin& w, bool write_back) {
#ifndef _WIN32
    if (w.slot >= 0) {
        GuardSlotW& g = g_gw[w.slot];
        const std::uintptr_t p = g.page.exchange(0, std::memory_order_acq_rel);
        if (p) mprotect(reinterpret_cast<void*>(p), kGuardPage, PROT_READ | PROT_WRITE);
    }
#endif
    if (write_back) {
        std::unique_ptr<std::uint8_t[]> now(new std::uint8_t[w.n]);
        copy_from_guest(now.get(), w.win, w.n);
        auto* h = const_cast<std::uint8_t*>(w.host);
        for (std::uint32_t k = 0; k < w.n; ++k)
            if (now[k] != w.before[k]) h[k] = now[k];
    }
    copy_to_guest(w.frame, w.under, w.sp_saved - w.frame);
    backend().set_stack_pointer(w.sp_saved);
    delete[] w.under;
    delete[] w.before;
    w.under = w.before = nullptr;
}
std::vector<BounceSite> bounce_sites() {
    BounceTable& t = bounce_table();
    std::lock_guard<std::mutex> lock(t.m);
    std::vector<BounceSite> v;
    for (const auto& kv : t.sites) v.push_back(kv.second);
    std::sort(v.begin(), v.end(), [](const BounceSite& a, const BounceSite& b) { return a.opens > b.opens; });
    return v;
}
}  // namespace detail

gaddr guest_address(const void* host) {
    gaddr g;
    if (!try_guest_address(host, g)) {
        char m[200];
        std::snprintf(m, sizeof m, "b3host::guest_address: host pointer %p is not in guest memory (RAM %p + %x, scratchpad %p)", host,
                      static_cast<const void*>(detail::g_windows.ram), detail::g_windows.ram_size,
                      static_cast<const void*>(detail::g_windows.scratchpad));
        fatal(m);
    }
    return g;
}

namespace {
const NativeOverride* g_native = nullptr;
std::size_t g_native_count = 0;
// rt1 (perf: the binary search was 19% of native_play's host time in the menus): a direct index over the code range,
// one word per 4-byte address -- the entry's position + 1, 0 for none -- so a lookup is one load; addresses outside
// the range (or unaligned) take the binary search as before. Same entries, same enabled check.
constexpr gaddr kIndexLo = 0x00100000u, kIndexHi = 0x00600000u;
std::vector<std::uint32_t> g_index;
}  // namespace

namespace detail { void watch_arm(); }
void set_native_overrides(const NativeOverride* table, std::size_t count) {
    detail::watch_arm();   // perfA (dev): B3_WATCH_WRITE armed before any game code runs (main's crash handler is in by now)
    g_native = table;
    g_native_count = count;
    detail::g_override_rows.store(table, std::memory_order_relaxed);   // (vcallcache: published by the generation bump below)
    g_index.assign((kIndexHi - kIndexLo) >> 2, 0u);
    for (std::size_t k = 0; k < count; ++k) {
        const gaddr a = table[k].address;
        if (a >= kIndexLo && a < kIndexHi && (a & 3u) == 0 && g_index[(a - kIndexLo) >> 2] == 0)
            g_index[(a - kIndexLo) >> 2] = static_cast<std::uint32_t>(k + 1);   // the first of equal addresses, as the search
    }
    g_native_override_gen.fetch_add(1, std::memory_order_acq_rel);   // perf (row cache): rows kept by call sites are stale
    (void)detail::direct_mode();   // perf (item 3): the direct switch read now (g_direct_plain), before any game code
}
namespace detail {
// vcallcache: a miss (host.h native_override): the lookup, and the slot written for this generation
const NativeOverride* native_override_fill(gaddr function, std::uint32_t gen) {
    const NativeOverride* n = native_override_row(function);
    if (!n) return nullptr;
    const bool on = n->enabled->load(std::memory_order_relaxed);
    const std::uint64_t i = static_cast<std::uint64_t>(n - g_native) + 1;
    if (i < (1ull << 31))
        g_override_cache[override_cache_slot(function)].store((std::uint64_t{gen} << 32) | (i << 1) | (on ? 1u : 0u),
                                                              std::memory_order_relaxed);
    return on ? n : nullptr;
}
}  // namespace detail
const NativeOverride* native_override_row(gaddr function) {
    std::size_t lo;
    if (function >= kIndexLo && function < kIndexHi && (function & 3u) == 0 && !g_index.empty()) {
        const std::uint32_t i = g_index[(function - kIndexLo) >> 2];
        if (i == 0) return nullptr;
        lo = i - 1;
    } else {
        // the table is sorted by address (the generator and the libm list are; set_native_overrides' contract)
        lo = 0;
        std::size_t hi = g_native_count;
        while (lo < hi) {
            const std::size_t mid = (lo + hi) / 2;
            if (g_native[mid].address < function) lo = mid + 1;
            else hi = mid;
        }
    }
    if (lo < g_native_count && g_native[lo].address == function) return &g_native[lo];
    return nullptr;
}

void copy_to_guest(gaddr dst, const void* src, std::uint32_t len) {
    const auto* s = static_cast<const std::uint8_t*>(src);
    if (void* p = host_pointer(dst, len)) {
        std::memcpy(p, s, len);
        note_store(dst, len);
        return;
    }
    for (std::uint32_t i = 0; i < len; ++i) store<std::uint8_t>(dst + i, s[i]);
}

void copy_from_guest(void* dst, gaddr src, std::uint32_t len) {
    auto* d = static_cast<std::uint8_t*>(dst);
    if (const void* p = host_pointer(src, len)) {
        std::memcpy(d, p, len);
        return;
    }
    for (std::uint32_t i = 0; i < len; ++i) d[i] = load<std::uint8_t>(src + i);
}

void fill_guest(gaddr dst, std::uint8_t value, std::uint32_t len) {
    if (void* p = host_pointer(dst, len)) {
        std::memset(p, value, len);
        note_store(dst, len);
        return;
    }
    for (std::uint32_t i = 0; i < len; ++i) store<std::uint8_t>(dst + i, value);
}

std::uint64_t fnv1a64(const void* data, std::size_t len) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const auto* p = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 0x100000001b3ull;
    }
    return h;
}

}  // namespace b3host

// The decomp's include/b3/B3Ptr.h (host branch) declares these two for B3GuestPtr<T>. Same rules as gp<T>.
void* B3GuestToHost(unsigned int guest) {
    if (guest == 0) return nullptr;
    void* p = b3host::host_pointer(guest, 1);
    if (!p) {
        char m[96];
        std::snprintf(m, sizeof m, "B3GuestToHost: guest pointer outside RAM/scratchpad: address %08X", guest);
        b3host::fatal(m);
    }
    return p;
}
unsigned int B3HostToGuest(const void* host) { return b3host::guest_address(host); }

namespace b3host::fiber_tls {
void set_stack(const void* lo, const void* hi) {
    detail::t_fiber_stack = {static_cast<const std::uint8_t*>(lo), static_cast<const std::uint8_t*>(hi)};
}
}  // namespace b3host::fiber_tls
