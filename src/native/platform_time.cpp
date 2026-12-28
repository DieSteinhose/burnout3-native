// src/native/platform_time.cpp -- the platform's virtual time and interrupt delivery (written from
// docs/specs/ee-kernel.md §6-§7): the virtual EE clock (the native backend's cost counter plus the time the
// platform jumped over), the VBlank grid, the kernel's alarms, the backend's time event (time_check), the waits for
// time (vblank, idle_step, skip_to_next_event) and the DMAC interrupt's delivery to the game's handlers.
//
// The order of delivery is part of every golden run: alarms due before the next VBlank, then DMAC completions due
// before it, then the VBlank (INTC causes 2 and 3, the VBlank hooks, the pads, the SIF completions), then late alarms.
#include "platform.h"
#include "platform_sif.h"

#include "b3host/call.h"
#include "b3host/host.h"
#include "b3host/native_backend.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace b3native::platform {
namespace {

using b3host::CallArgs;
using b3host::CallResult;
inline std::int32_t arg(const CallArgs& a, unsigned i) { return static_cast<std::int32_t>(a.gpr[i].w[0]); }
inline void ret(CallResult& r, std::int32_t v) {
    r = CallResult{};
    r.v0 = b3host::detail::gpr64(b3host::detail::sext32(static_cast<std::uint32_t>(v)));
}

constexpr std::uint64_t kNever = ~std::uint64_t{0};
constexpr std::uint64_t kVBlankPeriod = 4915200;    // 294.912 MHz / 60 (§6.1)
constexpr std::uint64_t kAlarmTick = 18750;         // EE cycles per alarm tick (§6.4)
constexpr std::uint64_t kGateDelay = 64;            // the PATH3 gate's wake-up (§6.5)
constexpr std::uint64_t kMaxDmacPerVBlank = 200000; // a handler restarting transfers forever (§7)
constexpr std::int32_t kMaxAlarms = 64;

struct Alarm {
    std::int32_t id;
    std::uint32_t ticks, handler, common;
    std::uint64_t deadline;
};

// The clock's state. The guest threads run one at a time (a baton), so plain globals are enough.
struct Clock {
    b3host::NativeBackend* armed = nullptr;   // the backend whose time event this clock sets (arm_virtual_time)
    std::uint64_t skipped = 0;                // time jumped over while waiting
    std::uint64_t next_vblank = kVBlankPeriod;
    std::uint64_t gate = kNever;              // the PATH3 gate's wake-up, when armed
    std::uint64_t dmac_deliveries = 0;        // since the last VBlank
    std::function<std::uint64_t()> extra_next;
    std::function<void()> extra_due;
    std::vector<Alarm> alarms;                // in the order they were set
    bool in_time_check = false;
    // logsched: the logical schedule (the default; B3_SCHEDULE=cycle: the cost clock): the clock is `skipped` alone -- it
    // moves only in waits; the cost counter is not time. move_cost: the cost count at the clock's last real move (a
    // forward jump) or a wait's start -- a run of guest code of spin_bound() cost from there with no wait is a runaway
    // poll the idle skip doesn't know (the clock then moves as in a wait); spins: how often
    bool logical = false;
    bool mode_set = false;
    std::uint64_t move_cost = 0;
    unsigned spin_vblanks = 4;                // the bound in VBlanks of work (B3_SCHEDULE_SPIN, a replay's schedule_spin)
    std::uint64_t spins = 0;
    std::set<std::uint32_t> poll_sites_seen;  // logical_poll_hint: the callers already named in the log
    std::uint32_t poll_site = 0;              // logical_poll_hint: the caller of the last hint, the cost then, the run
    std::uint64_t poll_cost = 0;
    unsigned poll_run = 0;
    std::uint64_t known_waits = 0;
    // extreme5: the work's rate (set_work_scale): from cost counter work_cost0 (work work0 then) on, each k guest
    // instructions are one EE cycle; k = 1 from the start (work = the cost counter, as before)
    unsigned work_scale = 1;
    std::uint64_t work_cost0 = 0, work0 = 0;
};
Clock g;

// logsched (dev, B3_TIME_STATS=<file>): where each event landed -- inside guest code (the backend's time event at a
// dispatched call, or interrupts enabled again) or in a wait (vblank / idle_step: every thread blocked or polling for the
// VBlank) -- for the logical-schedule design. Read only: nothing the game sees changes.
struct TimeStats {
    bool on = false;
    std::string path;
    int where = 0;   // 0 in guest code (time_check), 1 vblank() wait, 2 idle_step
    std::uint64_t vb[4] = {}, al[4] = {}, dm[4] = {}, ex[4] = {};
    std::map<std::uint32_t, std::uint64_t> vb_fn, al_fn, dm_fn;   // the innermost dispatched guest function at a mid-code event
    std::map<std::uint32_t, std::uint64_t> al_handler;
    std::vector<std::uint64_t> vb_mid_at;                         // the VBlank numbers delivered mid-code
    std::uint64_t vb_mid_racing = 0;
    std::uint64_t alarm_set = 0, alarm_flip = 0, alarm_after_vb = 0;   // SetAlarm: deadlines past the next VBlank, and those a zero-time tick would move across it
    std::map<std::uint32_t, std::uint64_t> alarm_ticks;
    std::uint64_t pre[4] = {};                                        // thread switches at a preemption check, by where
};
TimeStats& ts() {
    static TimeStats* t = [] {
        auto* x = new TimeStats;
        if (const char* e = std::getenv("B3_TIME_STATS"); e && *e) { x->on = true; x->path = e; }
        return x;
    }();
    return *t;
}
std::uint32_t chain_top() {
    const unsigned d = b3host::native_chain::t_depth;
    return d && d <= b3host::native_chain::kMax ? b3host::native_chain::t_chain[d - 1] : 0;
}
// the caller of the function at the top (logical_poll_hint: FlushCache's caller, the polling loop's function)
std::uint32_t chain_caller() {
    const unsigned d = b3host::native_chain::t_depth;
    return d >= 2 && d <= b3host::native_chain::kMax ? b3host::native_chain::t_chain[d - 2] : 0;
}
void ts_write();
struct WaitScope {
    int saved;
    explicit WaitScope(int w) : saved(ts().where) { ts().where = w; }
    ~WaitScope() { ts().where = saved; }
};

// The current backend as the native one (its cost counter and interrupt state); looked up again only when the bound
// backend changes.
b3host::Backend* g_bound = nullptr;
b3host::NativeBackend* g_native = nullptr;
b3host::NativeBackend& nb() {
    b3host::Backend* b = &b3host::backend();
    if (b != g_bound) {
        g_native = dynamic_cast<b3host::NativeBackend*>(b);
        if (!g_native) b3host::fatal("platform_time: needs the native backend (its cost counter and interrupt state)");
        g_bound = b;
    }
    return *g_native;
}

// The guest's work in EE cycles: the cost counter at the work's rate (extreme5, set_work_scale)
std::uint64_t work_at(std::uint64_t cost) { return g.work0 + (cost - g.work_cost0) / g.work_scale; }
std::uint64_t work() { return work_at(nb().cost()); }
std::uint64_t now() { return g.logical ? g.skipped : work() + g.skipped; }
// logsched: the cost a run of guest code may take with no wait before it counts as a runaway poll: spin_vblanks VBlanks
// of the static cost model's work at the work's rate (TRAFFIC Extreme's set_work_scale headroom included). For runaway
// polls only -- not a frame-overrun model: measured on dev 59b772ab, no gameplay run of guest code reaches even one VBlank
// without a wait (the longest: nfsdemo's CGtSoundVoiceManager::Update, just over one), so the default 4 never fires on
// a real frame. The cost model reaches the logical schedule here only (and in logical_poll_hint's "almost no work"):
// race_check fails a run in which the guard fired, so in the checked scenarios it decides nothing.
std::uint64_t spin_bound() { return std::uint64_t{g.spin_vblanks} * kVBlankPeriod * g.work_scale; }
// the cost at the clock's last real move or a wait's start (logsched: the spin guard counts from it)
void mark_move() {
    if (g.logical && g.armed) g.move_cost = nb().cost();
}
bool interrupts_on() { return nb().interrupts_enabled(); }
// The clock moves forward to t (never back). The backend's time event is not moved with it: it stays where the last
// arming put it, relative to the cost counter (later in virtual time by the jump).
void jump_to(std::uint64_t t) {
    const std::uint64_t n = now();
    if (t > n) {
        g.skipped += t - n;
        mark_move();
    }
}

std::uint64_t vblank_limit() {
    static const std::uint64_t limit = [] {
        const char* e = std::getenv("B3NATIVE_MAX_VBLANKS");
        return e && *e ? std::strtoull(e, nullptr, 0) : 0ull;
    }();
    return limit;
}

// The pending alarm with the smallest deadline (the earliest set among equal ones), or null.
const Alarm* earliest_alarm() {
    const Alarm* best = nullptr;
    for (const Alarm& x : g.alarms)
        if (!best || x.deadline < best->deadline) best = &x;
    return best;
}
std::uint64_t earliest_alarm_deadline() {
    const Alarm* a = earliest_alarm();
    return a ? a->deadline : kNever;
}

void arm() {
    b3host::NativeBackend* b = g.armed;
    // none armed (unit tests), or another backend bound since (a unit test's earlier one); the platform arms its
    // backend before binding it (native_play, native_boot)
    if (!b || (b3host::detail::g_backend && static_cast<b3host::Backend*>(b) != b3host::detail::g_backend)) return;
    if (sif::sif_pending()) {   // an IOP -> EE reply waits: at the next dispatched call
        b->time_event_ = 0;
        return;
    }
    std::uint64_t t = g.next_vblank;
    if (g.extra_next) t = std::min(t, g.extra_next());
    t = std::min(t, earliest_alarm_deadline());
    t = std::min(t, g.gate);
    t = std::min(t, sif::sif_next_ready());
    t = std::min(t, hw_model().next_completion_ready());
    if (g.logical) {   // logsched: an event already due, or a DMA completion, runs at the next dispatched call
        if (t <= g.skipped || hw_model().queued_completions() != 0) {
            b->time_event_ = 0;
            return;
        }
        b->time_event_ = g.move_cost + spin_bound();   // (a fixed mark: re-arming doesn't move it)
        return;
    }
    if (t == kNever) {
        b->time_event_ = kNever;
        return;
    }
    // (the event's work in EE cycles, then on the cost counter: the first count whose work reaches it)
    const std::uint64_t w = t > g.skipped ? t - g.skipped : 0;
    b->time_event_ = w > g.work0 ? g.work_cost0 + (w - g.work0) * g.work_scale : 0;
}

// Interrupt context for platform-delivered handlers: interrupts off and isr depth + 1 while `call` runs; the state is
// restored after (restoring "enabled" runs the backend's pending-interrupt hook, which may deliver more: not from a
// destructor, so an error thrown by a handler ends the run as thrown).
template <class F>
void in_interrupt(F&& call) {
    b3host::NativeBackend& b = nb();
    const bool was = b.interrupts_enabled();
    b.set_interrupts_enabled(false);
    isr_enter();
    call();
    isr_exit();
    b.set_interrupts_enabled(was);
}

// One alarm, when one is due and no handler runs (§6.4). True when one was delivered.
bool deliver_alarm() {
    if (isr_depth() > 0) return false;
    const Alarm* e = earliest_alarm();
    if (!e || e->deadline > now()) return false;
    const Alarm a = *e;
    g.alarms.erase(g.alarms.begin() + (e - g.alarms.data()));
    arm();   // the alarm set changed: the time event follows at once (a due event fires inside the handler)
    if (ts().on) {
        ++ts().al[ts().where];
        ++ts().al_handler[a.handler];
        if (ts().where == 0) ++ts().al_fn[chain_top()];
    }
    in_interrupt([&] { b3host::call_guest<int>(a.handler, static_cast<std::uint32_t>(a.id), a.ticks, a.common); });
    return true;
}

// The INTC handlers of one cause (§6.3).
void dispatch_intc(std::uint32_t cause) {
    KernelModel& k = kernel();
    if (!(k.intc_mask & (1u << cause))) return;
    struct Call { std::uint32_t handler, argument; };
    Call calls[128];
    unsigned n = 0;
    for (const KernelModel::Handler& h : k.intc)
        if (h.cause == cause && n < 128) calls[n++] = {h.handler, h.argument};
    if (n == 0) return;
    hw_model().ack_intc(cause);
    const bool was = interrupts_on();
    in_interrupt([&] {
        for (unsigned i = 0; i < n; ++i) b3host::call_guest<int>(calls[i].handler, cause, calls[i].argument);
    });
    if (was) hw_model().poll_interrupts();
}

// One VBlank (§6.2).
void deliver_vblank() {
    KernelModel& k = kernel();
    const std::uint64_t limit = vblank_limit();
    if (limit > 0 && k.vblanks >= limit) throw VBlankLimit(k.vblanks);
    ++k.vblanks;
    if (ts().on) {
        ++ts().vb[ts().where];
        if (ts().where == 0) {
            ++ts().vb_fn[chain_top()];
            ts().vb_mid_at.push_back(k.vblanks);
        }
        static bool once = false;
        if (!once) { once = true; std::atexit(ts_write); }
    }
    b3host::detail::watch_vblank(k.vblanks);   // (dev: B3_WATCH_AT)
    g.dmac_deliveries = 0;
    g.next_vblank += kVBlankPeriod;
    arm();
    hw_model().vblank_start();
    sif::sif_service();
    dispatch_intc(2);   // VBlank start
    dispatch_intc(3);   // VBlank end
    std::vector<std::function<void()>>& hooks = vblank_hooks();
    for (std::size_t i = 0; i < hooks.size(); ++i) hooks[i]();
    sif::pad_vblank();
    sif::sif_service();
}

// The front DMAC completion, when it is ready before the next VBlank and not after the earliest alarm (§6.6): the clock
// jumps to it and the hardware model delivers. True when the queue moved.
bool due_completion_step(bool& tried) {
    tried = false;
    if (isr_depth() > 0) return false;
    HwModel& hw = hw_model();
    const std::uint64_t r = hw.next_completion_ready();
    if (r == kNever || r >= g.next_vblank || r > earliest_alarm_deadline()) return false;
    tried = true;
    jump_to(r);
    const std::size_t before = hw.queued_completions();
    hw.poll_interrupts();
    arm();
    if (ts().on && hw.queued_completions() != before) ++ts().dm[ts().where];
    return hw.queued_completions() != before;
}

}  // namespace

std::uint64_t virtual_cycles() { return now(); }
std::uint64_t work_cycles(std::uint64_t cost) { return work_at(cost); }
unsigned work_scale() { return g.work_scale; }
void set_work_scale(unsigned k) {
    if (k == 0 || k == g.work_scale) return;
    const std::uint64_t w = work();   // (the clock goes on from where it is: no jump, at the new rate)
    g.work_cost0 = nb().cost();
    g.work0 = w;
    g.work_scale = k;
    arm();
}

std::uint64_t next_vblank_start(std::uint64_t t) {
    const std::uint64_t nv = g.next_vblank;
    if (t <= nv) return nv - (nv - t) / kVBlankPeriod * kVBlankPeriod;
    const std::uint64_t k = (t - nv + kVBlankPeriod - 1) / kVBlankPeriod;
    return nv + k * kVBlankPeriod;
}

void set_extra_time_source(std::function<std::uint64_t()> next_cycles, std::function<void()> due) {
    g.extra_next = std::move(next_cycles);
    g.extra_due = std::move(due);
}

std::vector<std::function<void()>>& vblank_hooks() {
    static std::vector<std::function<void()>> hooks;
    return hooks;
}

void add_vblank_hook(std::function<void()> h) { vblank_hooks().push_back(std::move(h)); }

// SetAlarm / iSetAlarm(ticks, handler, common): the alarm's id (the lowest free in 1..64), -1 when the handler is 0 or
// none is free (§6.4)
void set_alarm(const CallArgs& a, CallResult& r) {
    const std::uint32_t ticks = static_cast<std::uint32_t>(arg(a, 0)) & 0xFFFFu;
    const std::uint32_t handler = static_cast<std::uint32_t>(arg(a, 1));
    const std::uint32_t common = static_cast<std::uint32_t>(arg(a, 2));
    if (handler == 0) { ret(r, -1); return; }
    std::int32_t id = 0;
    for (std::int32_t c = 1; c <= kMaxAlarms && !id; ++c) {
        bool used = false;
        for (const Alarm& x : g.alarms) used = used || x.id == c;
        if (!used) id = c;
    }
    if (!id) { ret(r, -1); return; }
    const std::uint64_t delay = std::uint64_t(std::max<std::uint32_t>(ticks, 1u)) * kAlarmTick;
    const std::uint64_t t = now();
    if (ts().on) {
        TimeStats& x = ts();
        ++x.alarm_set;
        ++x.alarm_ticks[ticks];
        const std::uint64_t tick_start = g.next_vblank - kVBlankPeriod;
        const bool after_cost = t + delay > g.next_vblank;
        const bool after_logical = tick_start + delay > g.next_vblank;
        if (after_cost) ++x.alarm_after_vb;
        if (after_cost != after_logical) ++x.alarm_flip;
    }
    const std::uint64_t deadline = t > kNever - delay ? kNever : t + delay;
    g.alarms.push_back(Alarm{id, ticks, handler, common, deadline});
    ret(r, id);
    arm();
}

void release_alarm(const CallArgs& a, CallResult& r) {
    const std::int32_t id = arg(a, 0);
    for (auto it = g.alarms.begin(); it != g.alarms.end(); ++it)
        if (it->id == id) {
            g.alarms.erase(it);
            ret(r, 0);
            return;
        }
    ret(r, -1);
}

// The backend's time event (§6.5).
namespace {
void time_check_events();
}
// The time a wait moves to: the next VBlank, gate, alarm, DMA completion or SIF reply -- not the RW Audio executor's
// events (extra_next: it catches up at the next time check). One rule for the idle skip, the spin guard and the poll hint.
std::uint64_t wait_target() {
    std::uint64_t t = g.next_vblank;
    t = std::min(t, g.gate);
    t = std::min(t, earliest_alarm_deadline());
    t = std::min(t, hw_model().next_completion_ready());
    t = std::min(t, sif::sif_next_ready());
    return t;
}
void time_check() {
    if (g.in_time_check) return;
    if (g.logical && isr_depth() == 0 && interrupts_on() && nb().cost() - g.move_cost >= spin_bound()) {
        // logsched: guest code ran spin_bound() cost since the clock last moved, with no wait: a runaway poll the idle
        // skip doesn't know -- the clock moves as in the idle skip (wait_target)
        if (++g.spins <= 100) {   // (each one named: race_check fails the run -- tools/native/race_check.sh)
            const unsigned d = b3host::native_chain::t_depth;
            std::fprintf(stderr, "logsched: a run of %llu cost with no wait at VBlank %llu (in %08X): the clock moves as in a wait\n",
                         (unsigned long long)spin_bound(), (unsigned long long)kernel().vblanks,
                         d && d <= b3host::native_chain::kMax ? b3host::native_chain::t_chain[d - 1] : 0u);
        }
        g.move_cost = nb().cost();   // (a wait: counted from here even when nothing moves the clock)
        jump_to(wait_target());
        arm();
    }
    g.in_time_check = true;
    {
        struct Done { ~Done() { g.in_time_check = false; } } done;
        time_check_events();
    }
    // after the guard: a switch parks this host thread here, and the next thread's time events must run
    maybe_preempt();
}
namespace {
void time_check_events() {
    if (sif::sif_pending() && interrupts_on()) sif::sif_service();
    if (g.gate != kNever && g.gate <= now()) {
        g.gate = kNever;
        arm();
    }
    if (g.extra_next && g.extra_next() <= now()) {
        if (ts().on) ++ts().ex[ts().where];
        if (g.extra_due) g.extra_due();
        arm();
    }
    HwModel& hw = hw_model();
    for (;;) {
        const std::uint64_t t = now();
        const std::uint64_t alarm = isr_depth() == 0 ? earliest_alarm_deadline() : kNever;
        if (alarm <= t && alarm <= g.next_vblank && deliver_alarm()) continue;
        const std::uint64_t ready = hw.next_completion_ready();
        if ((ready <= t || (g.logical && ready != kNever)) && ready <= g.next_vblank) {
            const std::size_t before = hw.queued_completions();
            {
                struct FlushAll {   // logsched: every queued completion is due at this call (reset whatever the way out)
                    explicit FlushAll(bool on) { HwModel::flush_all = on; }
                    ~FlushAll() { HwModel::flush_all = false; }
                } flush(g.logical);
                hw.poll_interrupts();
            }
            arm();
            if (hw.queued_completions() != before) {
                if (ts().on) { ++ts().dm[0]; ++ts().dm_fn[chain_top()]; }
                continue;
            }
        }
        if (t >= g.next_vblank && interrupts_on()) {
            deliver_vblank();
            continue;
        }
        if (alarm <= t && deliver_alarm()) continue;
        break;
    }
}
}  // namespace

void gate_latched() {
    g.gate = now() + kGateDelay;
    arm();
}

// A thread waits for the next VBlank (§6.6): the alarms and DMAC completions before it are delivered on the way.
void vblank() {
    WaitScope wait(1);
    mark_move();
    if (!interrupts_on()) stub_unexpected("vblank", "a wait for the VBlank with interrupts disabled");
    KernelModel& k = kernel();
    const std::uint64_t target = k.vblanks + 1;
    while (k.vblanks < target) {
        if (isr_depth() == 0) {
            const Alarm* e = earliest_alarm();
            if (e && e->deadline < g.next_vblank) {
                jump_to(e->deadline);
                deliver_alarm();
                maybe_preempt();
                continue;
            }
            bool tried = false;
            if (due_completion_step(tried)) {
                maybe_preempt();
                continue;
            }
        }
        jump_to(g.next_vblank);
        deliver_vblank();
        maybe_preempt();
    }
}

bool dmac_interrupt(unsigned channel) {
    if (!interrupts_on() || isr_depth() > 0) return false;
    if (++g.dmac_deliveries > kMaxDmacPerVBlank)
        stub_unexpected("DMAC interrupt", "more than 200000 DMAC interrupts on channel " + std::to_string(channel) +
                                              " since the last VBlank (a handler restarting transfers forever)");
    hw_model().ack_dmac(channel);
    dma_log('i', channel);
    struct Call { std::uint32_t handler, argument; };
    Call calls[128];
    unsigned n = 0;
    for (const KernelModel::Handler& h : kernel().dmac)
        if (h.cause == channel && n < 128) calls[n++] = {h.handler, h.argument};
    b3host::NativeBackend& b = nb();
    b.set_interrupts_enabled(false);
    isr_enter();
    for (unsigned i = 0; i < n; ++i) b3host::call_guest<int>(calls[i].handler, static_cast<std::uint32_t>(channel), calls[i].argument);
    isr_exit();
    b.set_interrupts_enabled(true);
    return true;
}

bool skip_to_next_event() {
    WaitScope wait(3);
    if (isr_depth() > 0 || !interrupts_on()) return false;
    mark_move();
    jump_to(wait_target());
    time_check();
    return true;
}

// No thread is ready (§6.6): the next event -- an alarm before the VBlank and not after the front completion, else the
// due completion, else the VBlank.
void idle_step() {
    WaitScope wait(2);
    mark_move();
    if (isr_depth() == 0) {
        const Alarm* e = earliest_alarm();
        if (e && e->deadline < g.next_vblank && e->deadline <= hw_model().next_completion_ready()) {
            jump_to(e->deadline);
            deliver_alarm();
            maybe_preempt();
            return;
        }
        bool tried = false;
        if (due_completion_step(tried)) {
            maybe_preempt();
            return;
        }
        if (tried) return;
    }
    vblank();
}

std::uint64_t vblank_count() { return kernel().vblanks; }

// the schedule's line at the end of the run (once): which clock, and in the logical one how often the spin guard fired
static void report_schedule_at_exit() {
    static bool once = false;
    if (once) return;
    once = true;
    std::atexit([] {
        if (!g.logical) { std::fprintf(stderr, "logsched: the cycle schedule (the cost clock)\n"); return; }
        std::fprintf(stderr, "logsched: the logical schedule: %llu spin(s) at the end (guest code with no wait for %llu cost); %llu known poll wait(s)\n",
                     (unsigned long long)g.spins, (unsigned long long)spin_bound(), (unsigned long long)g.known_waits);
    });
}
bool logical_schedule() {
    if (!g.mode_set) {
        g.mode_set = true;
        const char* e = std::getenv("B3_SCHEDULE");
        g.logical = !(e && std::string(e) == "cycle");   // 1.6.0: logical unless asked for the cycle clock
        if (e && *e && std::string(e) != "cycle" && std::string(e) != "logical")
            std::fprintf(stderr, "logsched: B3_SCHEDULE=%s is not known (logical or cycle): the logical schedule\n", e);
        if (const char* v = std::getenv("B3_SCHEDULE_SPIN"); v && *v) set_spin_vblanks(static_cast<unsigned>(std::strtoul(v, nullptr, 10)));
        report_schedule_at_exit();
    }
    return g.logical;
}
void set_logical_schedule(bool on) {
    g.mode_set = true;
    g.logical = on;
    report_schedule_at_exit();
}
unsigned spin_vblanks() { return g.spin_vblanks; }
void set_spin_vblanks(unsigned n) {
    if (n == 0) n = 1;
    g.spin_vblanks = n;
}

void arm_virtual_time(b3host::NativeBackend& b) {
    // (the mode fixed before the first time event). The logical schedule needs the busy-waits' idle skip (RW's
    // _rwDMAForceBufferSwap, b3hw_idle_wait): installed here when the host has none (native_boot, proof runs,
    // native_play without idle skip) -- else such a wait would run to the spin guard
    if (logical_schedule() && !b3host::g_idle_hook) b3host::g_idle_hook = [] { skip_to_next_event(); };
    g.armed = &b;
    g.move_cost = b.cost();
    b.on_time = [] { time_check(); };
    arm();
}

std::function<std::uint64_t()>& guest_pending_cycles() {
    static std::function<std::uint64_t()> pending;
    return pending;
}

void rearm_virtual_time() { arm(); }

namespace {
void ts_write() {
    TimeStats& t = ts();
    FILE* f = std::fopen(t.path.c_str(), "w");
    if (!f) return;
    std::fprintf(f, "# logsched time stats: [0] in guest code (time event / interrupts on), [1] vblank() wait, [2] idle_step, [3] busy-wait idle skip\n");
    std::fprintf(f, "vblank %llu %llu %llu %llu\n", (unsigned long long)t.vb[0], (unsigned long long)t.vb[1], (unsigned long long)t.vb[2], (unsigned long long)t.vb[3]);
    std::fprintf(f, "alarm %llu %llu %llu %llu\n", (unsigned long long)t.al[0], (unsigned long long)t.al[1], (unsigned long long)t.al[2], (unsigned long long)t.al[3]);
    std::fprintf(f, "dmac %llu %llu %llu %llu\n", (unsigned long long)t.dm[0], (unsigned long long)t.dm[1], (unsigned long long)t.dm[2], (unsigned long long)t.dm[3]);
    std::fprintf(f, "extra %llu %llu %llu %llu\n", (unsigned long long)t.ex[0], (unsigned long long)t.ex[1], (unsigned long long)t.ex[2], (unsigned long long)t.ex[3]);
    auto dump = [&](const char* what, const std::map<std::uint32_t, std::uint64_t>& m) {
        std::vector<std::pair<std::uint64_t, std::uint32_t>> v;
        for (const auto& [k, n] : m) v.push_back({n, k});
        std::sort(v.rbegin(), v.rend());
        for (std::size_t i = 0; i < v.size() && i < 25; ++i)
            std::fprintf(f, "%s_fn %08X %llu\n", what, v[i].second, (unsigned long long)v[i].first);
    };
    std::fprintf(f, "alarms_set %llu past_vblank %llu flip_if_zero_time %llu\n", (unsigned long long)t.alarm_set,
                 (unsigned long long)t.alarm_after_vb, (unsigned long long)t.alarm_flip);
    std::fprintf(f, "preempt %llu %llu %llu %llu\n", (unsigned long long)t.pre[0], (unsigned long long)t.pre[1], (unsigned long long)t.pre[2], (unsigned long long)t.pre[3]);
    dump("alarm_ticks", t.alarm_ticks);
    dump("vblank_mid", t.vb_fn);
    dump("alarm_mid", t.al_fn);
    dump("dmac_mid", t.dm_fn);
    dump("alarm_handler", t.al_handler);
    std::fprintf(f, "vblank_mid_at");
    for (std::uint64_t v : t.vb_mid_at) std::fprintf(f, " %llu", (unsigned long long)v);
    std::fprintf(f, "\n");
    std::fclose(f);
}
}  // namespace

void time_stats_preempt() { if (ts().on) ++ts().pre[ts().where]; }

void logical_wait_for_event() {
    if (!g.logical) return;
    if (skip_to_next_event()) ++g.known_waits;
}

void logical_poll_hint() {
    if (!g.logical) return;
    const std::uint64_t c = nb().cost();
    const std::uint32_t site = chain_caller();   // (the top is FlushCache's own row)
    if (site == g.poll_site && c - g.poll_cost < 256) {
        if (++g.poll_run >= 8) {
            g.poll_run = 0;
            if (g.poll_sites_seen.insert(site).second && g.poll_sites_seen.size() <= 20)
                std::fprintf(stderr, "logsched: a polling loop in %08X (on FlushCache) taken as a wait, first at VBlank %llu\n", site,
                             (unsigned long long)kernel().vblanks);
            if (skip_to_next_event()) ++g.known_waits;
        }
    } else {
        g.poll_site = site;
        g.poll_run = 0;
    }
    g.poll_cost = nb().cost();
}

}  // namespace b3native::platform
