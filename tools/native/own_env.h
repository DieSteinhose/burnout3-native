// own_env.h -- readfix (R12, R48): the environment variables a run sets for itself, so that its start again (relaunch.h:
// APPLY AND RESTART, the restart into and out of a two-player session) does not take them as given. A run fills some
// variables only when they are unset -- the renderer's library and arguments (gameview_native.cpp: B3PORT_RENDER,
// B3PORT_RENDER_ARGS, made from this run's mods, safe mode and settings), the console clock (native_play: B3NATIVE_RTC,
// the player's clock at the start) -- and a start again inherits the environment. Each one this run filled itself is
// named in B3NATIVE_OWN_ENV (comma-separated); relaunch() unsets those and the list, so the new run makes its own. A
// variable the player or a check gave is never in the list: it is kept.
#ifndef B3NATIVE_OWN_ENV_H
#define B3NATIVE_OWN_ENV_H

#include <algorithm>
#include <cstdlib>
#include <string>

namespace b3native {

inline constexpr const char* kOwnEnv = "B3NATIVE_OWN_ENV";

inline void own_env_put(const char* name, const char* value) {   // (value nullptr: unset)
#ifdef _WIN32
    _putenv_s(name, value ? value : "");   // (an empty value removes it, from the C runtime and the process both)
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

// `name` was set by this run itself (not given)
inline void own_env_note(const char* name) {
    const char* e = std::getenv(kOwnEnv);
    std::string list = e ? e : "";
    const std::string n = name;
    for (std::size_t at = 0; at <= list.size();) {
        const std::size_t end = std::min(list.find(',', at), list.size());
        if (list.compare(at, end - at, n) == 0) return;
        at = end + 1;
    }
    list += (list.empty() ? "" : ",") + n;
    own_env_put(kOwnEnv, list.c_str());
}

// Before a start again: the variables this run set itself unset, and the list
inline void own_env_drop() {
    const char* e = std::getenv(kOwnEnv);
    const std::string list = e ? e : "";
    for (std::size_t at = 0; at < list.size();) {
        const std::size_t end = std::min(list.find(',', at), list.size());
        if (end > at) own_env_put(list.substr(at, end - at).c_str(), nullptr);
        at = end + 1;
    }
    own_env_put(kOwnEnv, nullptr);
}

}  // namespace b3native

#endif
