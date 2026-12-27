// null_object_guards.h -- game functions that read an object through a null pointer in a rare case, where the PS2 reads
// its kernel memory and goes on: each one's null case decided in the port layer, every other call the game's function.
//
// - CB3PhysicsManager::InduceTrafficVehicleCrash 0x1B82F0 (the blast 0x1B2BA0 on a traffic vehicle near it): a vehicle
//   of the categories made without a body (CB3TrafficVehicle +0x16C 0: the L-train's cars, 6 7 9 10) gives a null body to
//   GetNetworkCollBodyType and CrashTrafficBody. Such a vehicle is not crashed (0 returned, which the blast ignores),
//   after the function's first step, which it keeps (the crasher's +0x218 from -1 to 0).
// B3NATIVE_NULL_OBJECT_GUARDS=0: off (check runs only).
#ifndef B3NATIVE_NULL_OBJECT_GUARDS_H
#define B3NATIVE_NULL_OBJECT_GUARDS_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace b3native {

class NullObjectGuards {
public:
    // B3NATIVE_NULL_OBJECT_GUARDS=0 is read only in a check run (native_play --strict): a player's game always has them
    static bool requested(bool check_run) {
        const char* e = check_run ? std::getenv("B3NATIVE_NULL_OBJECT_GUARDS") : nullptr;
        return !(e && e[0] == '0' && e[1] == 0);
    }
    bool install(HookTable& hooks) {
        std::vector<Hook> specs;
        if (hooks.has_row(kInduceCrash)) specs.push_back({kInduceCrash, HookLayer::kPort, &induce_crash, &induce_crash_next_});
        if (specs.empty()) return false;
        std::string error;
        if (!hooks.install("port:null_object_guards", specs, &error)) {
            std::fprintf(stderr, "null_object_guards: %s\n", error.c_str());
            return false;
        }
        return true;
    }

private:
    static constexpr b3host::gaddr kInduceCrash = 0x001B82F0u;   // (this, CB3TrafficVehicle*, CB3VehiclePhysics*, bool)
    static inline HookEntry induce_crash_next_ = nullptr;

    static void note(const char* what) {   // once in the run (one guard here so far)
        static bool said = false;
        if (!said) {
            said = true;
            std::printf("null_object_guards: %s\n", what);
            std::fflush(stdout);
        }
    }
    static void induce_crash(const b3host::CallArgs& c, b3host::CallResult& r) {
        const b3host::gaddr vehicle = c.gpr[1].w[0], crasher = c.gpr[2].w[0];
        if (vehicle != 0 && b3host::load<std::uint32_t>(vehicle + 0x16Cu) == 0) {
            if (crasher != 0 && b3host::load<std::int8_t>(crasher + 0x218u) == -1) b3host::store<std::int8_t>(crasher + 0x218u, 0);   // (a byte)
            note("InduceTrafficVehicleCrash: a traffic vehicle with no body is not crashed");
            r = b3host::CallResult{};
            return;
        }
        induce_crash_next_(c, r);
    }
};

}  // namespace b3native

#endif
