// src/native/fiber.cpp -- fibersd: the contexts of fiber.h. The AArch64 switch and the Windows part are the hosted
// stage's (src/b3host/nonatomic.cpp until retire2, tested then on an M1); the x86-64 switch is new.
#include "fiber.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif
#endif

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define B3_FIBER_ASAN 1
#endif
#if __has_feature(thread_sanitizer)
#define B3_FIBER_TSAN 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) && !defined(B3_FIBER_ASAN)
#define B3_FIBER_ASAN 1
#endif
#if defined(__SANITIZE_THREAD__) && !defined(B3_FIBER_TSAN)
#define B3_FIBER_TSAN 1
#endif
#if defined(B3_FIBER_ASAN)
#include <sanitizer/common_interface_defs.h>
#endif
#if defined(B3_FIBER_TSAN)
#include <sanitizer/tsan_interface.h>
#endif

namespace b3native::fiber {

namespace {
[[noreturn]] void die(const char* what) {
    std::fprintf(stderr, "fiber: %s\n", what);
    std::fflush(stderr);
    std::abort();
}
}  // namespace

#if defined(_WIN32)

struct Context {
    void* fiber = nullptr;
    int label = -1;   // tidy160 (set_label)
    Entry entry = nullptr;
    void* arg = nullptr;
    bool is_main = false;
};

namespace {
void WINAPI start(void* p) {
    auto* c = static_cast<Context*>(p);
    c->entry(c->arg);
    die("a fiber's entry returned");
}
}  // namespace

bool supported(const char** why) {
    if (why) *why = "Windows fibers";
    return true;
}

Context* own() {
    thread_local Context* t_main = nullptr;
    if (!t_main) {
        auto* c = new Context;
        c->is_main = true;
        c->fiber = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH);
        if (!c->fiber) die("ConvertThreadToFiberEx failed");
        t_main = c;
    }
    return t_main;
}

Context* create(Entry entry, void* arg, std::size_t stack_bytes) {
    auto* c = new Context;
    c->entry = entry;
    c->arg = arg;
    // the stack reserved as the exe's threads' (16 MB, build_win.sh), 64 KB committed, the rest on touch
    c->fiber = CreateFiberEx(64 * 1024, stack_bytes, FIBER_FLAG_FLOAT_SWITCH, &start, c);
    if (!c->fiber) die("CreateFiberEx failed");
    return c;
}

void switch_to(Context*, Context* to, bool) { SwitchToFiber(to->fiber); }

void destroy(Context* c) {
    if (!c || c->is_main) return;
    DeleteFiber(c->fiber);
    delete c;
}

const unsigned char* stack_lo(const Context*) { return nullptr; }   // (the TIB's, read by host.cpp thread_stack())
const unsigned char* stack_hi(const Context*) { return nullptr; }

void set_label(Context* c, int label) { if (c) c->label = label; }
int guard_label(const void*) {   // (the fiber's data is its Context: CreateFiberEx's parameter; own()'s converted thread has none)
    if (!IsThreadAFiber()) return -1;
    const auto* c = static_cast<const Context*>(GetFiberData());
    return c && !c->is_main ? c->label : -1;
}

#else  // POSIX: a hand-written switch

// b3_fiber_switch(save, next): pushes the callee-saved state on the current stack, stores the stack pointer in *save,
// loads `next` as the stack pointer and pops the state saved there (the first switch to a new context pops the frame
// create() laid out: its "return" goes to b3_fiber_entry, which calls start(context)). b3_fiber_entry is marked as the
// outermost frame (its return address undefined), so an unwinder (backtrace(), the crash report, gdb) stops there.
extern "C" void b3_fiber_switch(void** save, void* next);
extern "C" void b3_fiber_entry();

#if defined(__APPLE__)
#define B3_FIBER_SYM(n) "_" #n
#define B3_FIBER_FN(n) ".globl " B3_FIBER_SYM(n) "\n.p2align 4\n" B3_FIBER_SYM(n) ":\n"
#else
#define B3_FIBER_SYM(n) #n
#define B3_FIBER_FN(n) ".globl " #n "\n.hidden " #n "\n.type " #n ", %function\n.p2align 4\n" #n ":\n"
#endif

#if defined(__x86_64__)
// System V AMD64: rbx, rbp, r12-r15 callee-saved; MXCSR's control bits and the x87 control word are callee-saved
// (the ABI, §3.2.3). Frame (low to high): [MXCSR | x87 CW] r15 r14 r13 r12 rbx rbp ret -- 64 bytes.
__asm__(".text\n"
        B3_FIBER_FN(b3_fiber_switch)
        "pushq %rbp\n"
        "pushq %rbx\n"
        "pushq %r12\n"
        "pushq %r13\n"
        "pushq %r14\n"
        "pushq %r15\n"
        "subq $8, %rsp\n"
        "stmxcsr (%rsp)\n"
        "fnstcw 4(%rsp)\n"
        "movq %rsp, (%rdi)\n"
        "movq %rsi, %rsp\n"
        "ldmxcsr (%rsp)\n"
        "fldcw 4(%rsp)\n"
        "addq $8, %rsp\n"
        "popq %r15\n"
        "popq %r14\n"
        "popq %r13\n"
        "popq %r12\n"
        "popq %rbx\n"
        "popq %rbp\n"
        "ret\n"
        B3_FIBER_FN(b3_fiber_entry)
        ".cfi_startproc\n"
        ".cfi_undefined rip\n"
        "movq %r12, %rdi\n"
        "callq *%r13\n"
        "ud2\n"
        ".cfi_endproc\n");
constexpr std::size_t kFrame = 64;
#elif defined(__aarch64__)
// AAPCS64: x19-x28, x29 (fp), x30 (lr), d8-d15 callee-saved, and FPCR kept per context (Ps2FloatEnv's rounding and
// flush bits live there). x18 is Apple's platform register and is never touched. Frame: 176 bytes.
__asm__(".text\n"
        B3_FIBER_FN(b3_fiber_switch)
        "sub sp, sp, #176\n"
        "stp x19, x20, [sp, #0]\n"
        "stp x21, x22, [sp, #16]\n"
        "stp x23, x24, [sp, #32]\n"
        "stp x25, x26, [sp, #48]\n"
        "stp x27, x28, [sp, #64]\n"
        "stp x29, x30, [sp, #80]\n"
        "stp d8, d9, [sp, #96]\n"
        "stp d10, d11, [sp, #112]\n"
        "stp d12, d13, [sp, #128]\n"
        "stp d14, d15, [sp, #144]\n"
        "mrs x9, fpcr\n"
        "str x9, [sp, #160]\n"
        "mov x9, sp\n"
        "str x9, [x0]\n"
        "mov sp, x1\n"
        "ldr x9, [sp, #160]\n"
        "msr fpcr, x9\n"
        "ldp x19, x20, [sp, #0]\n"
        "ldp x21, x22, [sp, #16]\n"
        "ldp x23, x24, [sp, #32]\n"
        "ldp x25, x26, [sp, #48]\n"
        "ldp x27, x28, [sp, #64]\n"
        "ldp x29, x30, [sp, #80]\n"
        "ldp d8, d9, [sp, #96]\n"
        "ldp d10, d11, [sp, #112]\n"
        "ldp d12, d13, [sp, #128]\n"
        "ldp d14, d15, [sp, #144]\n"
        "add sp, sp, #176\n"
        "ret\n"
        B3_FIBER_FN(b3_fiber_entry)
        ".cfi_startproc\n"
        ".cfi_undefined x30\n"
        "mov x0, x19\n"
        "blr x20\n"
        "brk #0\n"
        ".cfi_endproc\n");
constexpr std::size_t kFrame = 176;
#else
#error "fiber.cpp: no context switch for this CPU (x86-64 and AArch64 only)"
#endif
#undef B3_FIBER_FN
#undef B3_FIBER_SYM

struct Context {
    void* sp = nullptr;               // the saved stack pointer while it is switched out
    unsigned char* map = nullptr;     // the mapping: guard page, stack, guard page (null: own())
    std::size_t map_size = 0;
    unsigned char* lo = nullptr;      // the stack [lo, hi)
    unsigned char* hi = nullptr;
    Entry entry = nullptr;
    void* arg = nullptr;
    int label = -1;                   // tidy160 (set_label)
#if defined(B3_FIBER_ASAN)
    void* asan_fake = nullptr;        // ASan's fake stack of this context while it is switched out
    const void* asan_bottom = nullptr;
    std::size_t asan_size = 0;
#endif
#if defined(B3_FIBER_TSAN)
    void* tsan = nullptr;
#endif
};

namespace {
#if defined(B3_FIBER_ASAN)
thread_local Context* t_prev = nullptr;   // the context a switch came from (its stack's bounds learnt on arrival)
// on arrival in `self`: ASan told, and the bounds of the stack just left kept (own()'s are known only so)
void asan_arrived(Context* self) {
    const void* bottom = nullptr;
    std::size_t size = 0;
    __sanitizer_finish_switch_fiber(self ? self->asan_fake : nullptr, &bottom, &size);
    if (t_prev && !t_prev->asan_bottom) {
        t_prev->asan_bottom = bottom;
        t_prev->asan_size = size;
    }
}
#endif

void start(Context* c) {
#if defined(B3_FIBER_ASAN)
    asan_arrived(nullptr);
#endif
    c->entry(c->arg);
    die("a fiber's entry returned");
}
}  // namespace

bool supported(const char** why) {
#if defined(__linux__) && defined(__x86_64__)
    // CET user shadow stacks (Linux 6.6+, glibc 2.39+ when the binary is marked and the tunable on): ARCH_SHSTK_STATUS
    unsigned long features = 0;
    if (syscall(SYS_arch_prctl, 0x5005, &features) == 0 && (features & 1u)) {
        if (why) *why = "a shadow stack is on for this process (CET): host threads kept";
        return false;
    }
#endif
    if (why) *why = "user-mode switch";
    return true;
}

Context* own() {
    thread_local Context* t_main = nullptr;
    if (!t_main) {
        t_main = new Context;
#if defined(B3_FIBER_TSAN)
        t_main->tsan = __tsan_get_current_fiber();
#endif
    }
    return t_main;
}

Context* create(Entry entry, void* arg, std::size_t stack_bytes) {
    auto* c = new Context;
    c->entry = entry;
    c->arg = arg;
    const auto page = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
    const std::size_t size = (stack_bytes + page - 1) / page * page;
    void* p = mmap(nullptr, size + 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) die("stack mmap failed");
    c->map = static_cast<unsigned char*>(p);
    c->map_size = size + 2 * page;
    if (mprotect(c->map, page, PROT_NONE) != 0 || mprotect(c->map + page + size, page, PROT_NONE) != 0)
        die("stack guard pages failed");
    c->lo = c->map + page;
    c->hi = c->lo + size;
    // the frame b3_fiber_switch pops: its "return" enters b3_fiber_entry with the stack 16-aligned
    const auto top = reinterpret_cast<std::uintptr_t>(c->hi - 64) & ~std::uintptr_t{15};
    auto* frame = reinterpret_cast<std::uint64_t*>(top - kFrame);
    std::memset(frame, 0, kFrame);
#if defined(__x86_64__)
    std::uint32_t mxcsr = 0;
    std::uint16_t cw = 0;
    __asm__ __volatile__("stmxcsr %0" : "=m"(mxcsr));
    __asm__ __volatile__("fnstcw %0" : "=m"(cw));
    frame[0] = mxcsr | (std::uint64_t{cw} << 32);                       // the creator's, as a new thread's
    frame[3] = reinterpret_cast<std::uint64_t>(&start);                  // r13: start
    frame[4] = reinterpret_cast<std::uint64_t>(c);                       // r12: its argument
    frame[7] = reinterpret_cast<std::uint64_t>(&b3_fiber_entry);         // the return address
#else
    std::uint64_t fpcr = 0;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(fpcr));
    frame[0] = reinterpret_cast<std::uint64_t>(c);                       // x19: its argument
    frame[1] = reinterpret_cast<std::uint64_t>(&start);                  // x20: start
    frame[11] = reinterpret_cast<std::uint64_t>(&b3_fiber_entry);        // x30 (lr)
    frame[20] = fpcr;                                                    // the creator's
#endif
    c->sp = frame;
#if defined(B3_FIBER_ASAN)
    c->asan_bottom = c->lo;
    c->asan_size = size;
#endif
#if defined(B3_FIBER_TSAN)
    c->tsan = __tsan_create_fiber(0);
#endif
    return c;
}

thread_local const Context* t_running = nullptr;   // tidy160: the context running on this thread (null: own()'s, or none yet)

void switch_to(Context* from, Context* to, bool last) {
    t_running = to;   // (whoever switches back to `from` sets it to `from`)
#if defined(B3_FIBER_ASAN)
    t_prev = from;
    __sanitizer_start_switch_fiber(last ? nullptr : &from->asan_fake, to->asan_bottom, to->asan_size);
#else
    (void)last;
#endif
#if defined(B3_FIBER_TSAN)
    __tsan_switch_to_fiber(to->tsan, 0);
#endif
    b3_fiber_switch(&from->sp, to->sp);
#if defined(B3_FIBER_ASAN)
    asan_arrived(from);
#endif
}

void destroy(Context* c) {
    if (!c || !c->map) return;   // (own()'s is never destroyed)
#if defined(B3_FIBER_TSAN)
    __tsan_destroy_fiber(c->tsan);
#endif
    munmap(c->map, c->map_size);
    delete c;
}

const unsigned char* stack_lo(const Context* c) { return c ? c->lo : nullptr; }
const unsigned char* stack_hi(const Context* c) { return c ? c->hi : nullptr; }

void set_label(Context* c, int label) { if (c) c->label = label; }
int guard_label(const void* addr) {
    const Context* c = t_running;
    if (!c || !c->map || !addr) return -1;
    const auto* a = static_cast<const unsigned char*>(addr);
    const bool below = a >= c->map && a < c->lo;                                // (the guard page under the stack: an overflow)
    const bool above = a >= c->hi && a < c->map + c->map_size;                  // (the one over it)
    return below || above ? c->label : -1;
}

#endif

}  // namespace b3native::fiber
