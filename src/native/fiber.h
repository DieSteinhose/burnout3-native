// src/native/fiber.h -- fibersd (batch D, first half): user-mode contexts on one host thread, for the kernel's guest
// threads (platform_threads.cpp, B3_FIBERS=1). A switch saves the callee-saved registers and the floating-point control
// state (x86-64: MXCSR and the x87 control word; AArch64: FPCR) of the context it leaves and restores those of the one
// it enters; nothing else (no signal mask, no TLS: platform_threads swaps the guest thread's thread_locals itself,
// b3host/fiber_tls.h).
//
//   Linux / macOS, x86-64 and AArch64: a hand-written switch (fiber.cpp) and mmap'd stacks between PROT_NONE guard
//   pages (an overflow faults at once; the game thread's sigaltstack reports it). Windows: the OS's fibers
//   (ConvertThreadToFiberEx / CreateFiberEx / SwitchToFiber, FIBER_FLAG_FLOAT_SWITCH), which also keep the TIB's stack
//   bounds that __chkstk, SEH unwinding and the stack guard page need. ASan / TSan builds tell the sanitizer of every
//   switch (their fiber interfaces).
//
// Use: own() makes the calling thread's own context (once per thread), create() a new one (not started: the first
// switch to it runs entry(arg) on its stack; entry never returns -- its last act is a switch away for good, and some
// other context destroys it afterwards). Every context is used on the thread that made own().
#ifndef B3NATIVE_FIBER_H
#define B3NATIVE_FIBER_H

#include <cstddef>

namespace b3native::fiber {

struct Context;
using Entry = void (*)(void* arg);

// Whether fibers can run here: false on a system that keeps a shadow stack for this process (Linux x86 CET user shadow
// stacks: a switch moves the stack without its shadow) -- the caller keeps host threads then. why: a line for the log.
bool supported(const char** why = nullptr);
// The calling thread's own context (its own stack); made on the first call on this thread.
Context* own();
// A new context with a stack of `stack_bytes` (reserved; pages are committed as they are touched).
Context* create(Entry entry, void* arg, std::size_t stack_bytes);
// From `from` (the context running now) to `to`. Returns when something switches back to `from`. `last`: `from` will
// never run again (the sanitizers drop its state at once; it must still be destroyed by another context).
void switch_to(Context* from, Context* to, bool last = false);
// A context that is not running (never own()'s).
void destroy(Context* c);
// The stack's bounds [lo, hi) (null for own(): the thread's own stack).
const unsigned char* stack_lo(const Context* c);
const unsigned char* stack_hi(const Context* c);
// tidy160 (the crash report): a context's label (platform_threads: its guest thread's number; -1, the default: none)
void set_label(Context* c, int label);
// The running context's label when the fault at `addr` is a stack overflow of it: on Linux / macOS `addr` in its stack's
// guard pages; on Windows (the OS's EXCEPTION_STACK_OVERFLOW, `addr` unused) the running fiber's. -1: none (the thread's
// own stack, or another address). Safe in a signal handler: no allocation, no lock.
int guard_label(const void* addr);

}  // namespace b3native::fiber

#endif
