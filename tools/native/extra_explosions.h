// extra_explosions.h -- EXTRA PARTICLES' car explosions in every mode (extraparticles, remaster-features §10; the idea:
// Nahelm's, explosions in every mode). With the row on, a race car's wreck (the player's, a rival's) bursts into the game's
// own fireball as it starts crashing, in every mode but Crash (whose explosions are its Crashbreaker's).
//
// What the game has [C the decomp's drafts, the retail asm]: the explosion visuals follow flag bits of the car's damage
// block (CB3VehicleDeform, the race car physics' +0xCC4): CB3EffectsManager::UpdateCrashingVehicleEffectsPoints 0x25F950,
// run every frame for each crashing race car (UpdateRaceCarEffects 0x260F30, +0x210 set) and for the crashing traffic,
// draws the fireball when +0x1015 & 0x08 is set (func_0039A360 = DoExplosion: the explosion particles from table
// D_004A50A0 into the effects manager's particle arrays, one to four explosion trails, the explosion sound) and clears the
// bit: one shot. The game sets it with others (ExplodeVehicle 0x1AE3F0: also 0x10 the fire trail, 0x1016 the corner fires,
// +0x1014 the glass) where its gameplay decides a car explodes: the Crashbreaker (Crash mode), a tanker hit, a long fall,
// a hard hit, Road Rage's wreck (OnPlayerCarDeath 0x38C360: 0x18). A normal race's wreck sets none of them.
//
// Ours: a port wrapper on CB3CrashActionDirector::StartRaceCarCrashing 0x1AF450 that, after the game's start, sets only
// +0x1015 bit 0x08 of the car that started crashing (not Crash mode, CB3Game::IsCrashMode 0x131E40). Drawn only: the
// bit's readers are the effects path (DoExplosion, its own random generator CB3ExplosionManager 0x1EA4BB0 + 0xF0, not the
// crash director's) and func_001BD6A0's rumble pulse (D_004F50C0); every gameplay reader of +0x1015 tests 0x10 (the
// crash combo 0x363264, 0x21E814, the world-collision explosion 0x1AD890) or copies the byte (the Crashbreaker's save /
// restore 0x1BB60C / 0x1BB148). The fire bits (0x10, +0x1016) and +0x1014 are left alone: physics reads them.
// B3NATIVE_EXTRA_EXPLOSIONS=0: not installed. B3_EXTRA_EXPLOSIONS_LOG=1: a line per fireball (else the first only).
#ifndef B3NATIVE_EXTRA_EXPLOSIONS_H
#define B3NATIVE_EXTRA_EXPLOSIONS_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"
#include "platform.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace b3native {

class ExtraExplosions {
public:
    static constexpr b3host::gaddr kStartRaceCarCrashing = 0x001AF450u;   // CB3CrashActionDirector::StartRaceCarCrashing(director, phys, id, pair, info)
    static constexpr b3host::gaddr kIsCrashMode = 0x00131E40u;            // CB3Game::IsCrashMode(gGame)
    static constexpr b3host::gaddr kGame = 0x004EE040u;                   // gGame
    static constexpr std::uint32_t kCrashing = 0x210u, kDeform = 0xCC4u, kEffectFlags = 0x1015u;
    static constexpr std::uint8_t kFireball = 0x08u;
    static bool requested() {
        const char* e = std::getenv("B3NATIVE_EXTRA_EXPLOSIONS");
        return !(e && e[0] == '0' && e[1] == 0);
    }
    bool install(HookTable& hooks, bool (*on)()) {
        on_ = on;
        if (!hooks.has_row(kStartRaceCarCrashing)) return false;
        std::string error;
        std::vector<Hook> set = {{kStartRaceCarCrashing, HookLayer::kPort, &start_crashing, &next_}};
        if (!hooks.install("port:extra_explosions", set, &error)) {
            std::fprintf(stderr, "extra_explosions: %s: the game's explosions only\n", error.c_str());
            return false;
        }
        instance() = this;
        return true;
    }
    std::uint64_t explosions() const { return explosions_; }

private:
    using Entry = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static ExtraExplosions*& instance() { static ExtraExplosions* p = nullptr; return p; }

    static void start_crashing(const b3host::CallArgs& a, b3host::CallResult& r) {
        ExtraExplosions* p = instance();
        const b3host::gaddr phys = a.gpr[1].w[0] & 0x01FFFFFFu;
        const bool was = phys != 0 && b3host::load<std::uint8_t>(phys + kCrashing) != 0;
        p->next_(a, r);
        if (phys == 0 || was || b3host::load<std::uint8_t>(phys + kCrashing) == 0) return;   // a crash that started now only
        if (!p->on_ || !p->on_()) return;
        if (b3host::call_guest<int>(kIsCrashMode, kGame) != 0) return;   // Crash mode: its own explosions
        const b3host::gaddr deform = b3host::load<std::uint32_t>(phys + kDeform) & 0x01FFFFFFu;
        if (deform == 0) return;
        b3host::store<std::uint8_t>(deform + kEffectFlags, std::uint8_t(b3host::load<std::uint8_t>(deform + kEffectFlags) | kFireball));
        static const bool log = [] { const char* e = std::getenv("B3_EXTRA_EXPLOSIONS_LOG"); return e && *e == '1'; }();
        if (p->explosions_++ == 0 || log) {
            std::printf("extra_explosions: VBlank %llu: a wreck's fireball (car physics %08X, player %d)\n",
                        static_cast<unsigned long long>(platform::vblank_count()), phys,
                        int(b3host::load<std::int32_t>((b3host::load<std::uint32_t>(phys + 0x13F4u) & 0x01FFFFFFu) + 0x1914u)));
            std::fflush(stdout);
        }
    }

    bool (*on_)() = nullptr;
    Entry next_ = nullptr;
    std::uint64_t explosions_ = 0;
};

}  // namespace b3native

#endif
