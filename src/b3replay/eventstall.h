// eventstall.h -- where a slow window event pump spends its time (stall2, 2026-12-18). An RTX window check of the online
// build (the rematch room, Medal / Wallpaper Engine / Discord / Steam running) froze the window ~1.3 s: "[b3live] stall:
// the window's events took 430 ms (0 events)" then "833 ms (3 events)" -- with 0 events the time was inside
// SDL_PollEvent itself (SDL_PumpEvents: the Windows messages, SDL's own upkeep), not in our handling.
//
// While the window thread pumps, this keeps a timeline of the frame's event work: each SDL_PollEvent's start and end
// (and the event it returned), each event's handling, and on Windows every message the thread's window procedures run
// (a thread hook pair, WH_CALLWNDPROC / WH_CALLWNDPROCRET: the messages sent to this thread's windows from this or other
// threads and processes, timed in and out) and every posted message SDL dispatches (SDL's message hook), with the
// window class; and the SDL events pushed meanwhile (an event watch). A pump past the line's threshold prints the
// timeline's slow steps, so the next stall names its cause (a message and its window, SDL's upkeep after the last
// message, our handling of an event). The run's end prints the pump's worst times. Cheap: a few stores a message.
#ifndef B3REPLAY_EVENTSTALL_H
#define B3REPLAY_EVENTSTALL_H

#include <cstdint>

namespace b3replay::eventstall {

// The window thread, after the window exists: the hooks and the watch (once)
void install();
// The window thread, the frame's event work: begin (clears the timeline), each poll around SDL_PollEvent, each event's
// handling after it ran, then end (prints the timeline's slow steps when the whole took `report_ms` or more)
void frame_begin();
void poll_begin();
void poll_end(bool got, std::uint32_t type);
void handled(std::uint32_t type);
void frame_end(double report_ms);
// The run's end: the pumps' times (count over 20 / 100 ms, the worst)
void summary();
// imeoff (Windows; before the thread makes its first window): no IME / text services on this thread -- see eventstall.cpp.
// $B3_WINDOW_IME=1 keeps them. Elsewhere nothing.
void ime_off_for_this_thread();
// (tests) the name the timeline gives a Windows message
const char* message_name(std::uint32_t msg);

}  // namespace b3replay::eventstall

#endif
