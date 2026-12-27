// b3host/fiber_tls.h -- fibersd (batch D, first half): the thread_locals that belong to a guest thread, carried with it
// when guest threads are fibers on one host thread (platform_threads.cpp, B3_FIBERS=1).
//
// With one host thread per guest thread (B3_FIBERS=0) a thread_local is the guest thread's for free. With fibers every
// guest thread runs on the same host thread, so at each switch the values of every registered slot are exchanged: the
// thread leaving takes the live values into its own Block, the thread arriving puts its Block's values live. A new
// guest thread starts from fresh values (what a new host thread's thread_locals hold), never from its creator's.
//
// The invariant that makes copy-swap safe (rather than one storage per guest thread): a guest thread reaches its
// thread_locals only while it runs, always at the same addresses (the host thread's storage), and the values it left
// there are copied back into that same storage before it resumes. So a reference or pointer into thread_local storage
// that a suspended guest thread holds across a switch (b3asm::state()'s `State&` in a function that preempts, a
// LazyIncoming's view, t_chain's entries) sees its own values again when it runs: the values move, the storage does not.
// What must never hold such a pointer across a switch is another guest thread (it would see whichever thread runs),
// and nothing does: each slot is the running thread's own state. A reader on another host thread (the sampler reads
// t_chain) sees the running guest thread's values, as before.
//
// Every thread_local of the program is listed with its kind in tools/native/tls_check.txt (make test: tls_check.sh);
// the "guest" ones are registered here (fiber_tls.cpp, and host.cpp / script_mods.cpp / vubind.cpp / native_fallback.h
// for the ones private to those files).
#ifndef B3HOST_FIBER_TLS_H
#define B3HOST_FIBER_TLS_H

#include <cstddef>

namespace b3host::fiber_tls {

struct Slot {
    const char* name;
    std::size_t size;                    // bytes of saved state per guest thread (aligned to 16 in a Block)
    void (*fresh)(void* saved);          // constructs a new thread's value in `saved`
    void (*exchange)(void* saved);       // the live value <-> `saved`
    void (*destroy)(void* saved);        // destroys `saved` (null: nothing to do)
};
// At static initialisation (before the first Block is made); returns true (for `static const bool x = add(...)`).
bool add(const Slot& s);

struct Block;                            // one guest thread's saved values of every slot
Block* make_fresh();
// The switch: the live values go into `out` (the thread leaving), `in`'s become live (the thread arriving). `out`
// then holds the leaving thread's values; `in` holds the values that were live before (stale, never read).
void exchange(Block* out, Block* in);
void drop(Block* b);                     // a guest thread gone: its values destroyed (its arena freed, ...)
std::size_t slots();                     // (tests)

// host.cpp: the stack thread_stack() reports (null hi: the host thread's own stack). A fiber sets it once at its start;
// its slot carries it from then on.
void set_stack(const void* lo, const void* hi);

}  // namespace b3host::fiber_tls

#endif
