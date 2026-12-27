// test_events.h -- checks only: named moments the game side announces (online_ui: "message", "car select"), turned by
// native_play into real key presses through the player's input path (B3NATIVE_KEYS_ON, --strict runs only: a pkgcheck
// step's press tied to the moment, not to a fixed VBlank). Without a listener (every player's run) fire() does nothing.
#ifndef B3NATIVE_TEST_EVENTS_H
#define B3NATIVE_TEST_EVENTS_H

namespace b3native::test_events {

using Listener = void (*)(const char* name);
inline Listener& listener() { static Listener l = nullptr; return l; }
inline void fire(const char* name) { if (listener()) listener()(name); }

}  // namespace b3native::test_events

#endif
