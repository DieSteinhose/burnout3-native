// takedowns_hook.h -- TAKEDOWNS (online RACE, the host's choice): Easier makes a slammed player crash as easily as in
// Road Rage, by the game's own rule.
//
// A player's car scales its wall-crash threshold (DoDrivingWorldCollision 0x1C5430) by its physics' +0x1534, which
// CB3PlayerCarPhysics::GetDrivingControls 0x1BD020 sets every frame: when the stage logic's slot +0x94
// (CarsBecomeFragileAfterBeingSlammed: the base 0x396090 answers 0, online Road Rage's 0x38ED40 answers 1) says so and
// the car was slammed within 1 s and not reset within 1 s, 0.30 (D_004E0AAC); else 0.25 boosting in a Burnout, 0.5 in
// the modes slot +0xBC names, 1.0. That call is the slot's only reader (the AI's factors are their own: 0x1D17D0).
//
// Here: the base answer, asked for online RACE's logic (CB3OnlineSingleRaceLogic, its vtable 0x4DEAA0) while its race
// was launched with Easier (platform online_race_takedowns: every copy latches it from the same game record), answers 1
// as Road Rage's; every other ask runs the original. A pass-through round GetDrivingControls says, online, the factor a
// slammed car gets (its slam, as CB3Score::WasSlammedWithinTime 0x156170 reads it: the score's record +0xC8, its last
// slam +0x1588 against the race time +0x10CC). With Original, offline and in every other mode the game is untouched.
#ifndef B3NATIVE_TAKEDOWNS_HOOK_H
#define B3NATIVE_TAKEDOWNS_HOOK_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"
#include "platform.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

namespace b3native {

class TakedownsHook {
public:
    static constexpr b3host::gaddr kFragile = 0x00396090u;        // CB3StageLogic::CarsBecomeFragileAfterBeingSlammed
    static constexpr b3host::gaddr kControls = 0x001BD020u;       // CB3PlayerCarPhysics::GetDrivingControls
    static constexpr std::uint32_t kOnlineRaceLogic = 0x004DEAA0u;   // CB3OnlineSingleRaceLogic's vtable
    bool install(HookTable& hooks) {
        if (!hooks.has_row(kFragile) || !hooks.has_row(kControls)) {
            std::fprintf(stderr, "takedowns: the slam rule's functions are not native: online RACE keeps the original rule\n");
            return false;
        }
        std::string error;
        if (!hooks.install("port:takedowns", {{kFragile, HookLayer::kPort, &fragile, &fragile_()}, {kControls, HookLayer::kPort, &controls, &controls_()}},
                           &error)) {
            std::fprintf(stderr, "takedowns: %s: online RACE keeps the original rule\n", error.c_str());
            return false;
        }
        return true;
    }

private:
    using Fn = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static Fn& fragile_() { static Fn f = nullptr; return f; }
    static Fn& controls_() { static Fn f = nullptr; return f; }
    static std::uint32_t ld(b3host::gaddr a) { return b3host::load<std::uint32_t>(a & 0x01FFFFFFu); }
    static float ldf(b3host::gaddr a) { const std::uint32_t u = ld(a); float f; std::memcpy(&f, &u, 4); return f; }
    static void fragile(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        if (platform::online_race_takedowns()) {   // (once a race's logic: which logic asks -- the log's proof of the rule's reach)
            static b3host::gaddr said = 0;
            const std::uint32_t vt = self ? ld(self) & 0x01FFFFFFu : 0;
            if (self != said) {
                said = self;
                std::fprintf(stderr, "[takedowns] VBlank %llu: the slam rule asked by the race logic %08x (vtable %08x): %s\n",
                             static_cast<unsigned long long>(platform::vblank_count()), self, vt, vt == kOnlineRaceLogic ? "Road Rage's answer" : "the original");
            }
        }
        if (platform::online_race_takedowns() && self && (ld(self) & 0x01FFFFFFu) == kOnlineRaceLogic) {
            r = b3host::CallResult{};
            r.v0.w[0] = 1;   // (as online Road Rage's answer, 0x38ED40)
            return;
        }
        fragile_()(a, r);
    }
    // online: a slammed car's factor, said when its slam begins and when the factor changes while it lasts
    struct Seen { bool slammed = false; float factor = 1.0f; };
    static std::map<b3host::gaddr, Seen>& seen() { static std::map<b3host::gaddr, Seen> m; return m; }
    // TEST ONLY (B3NATIVE_TEST_SLAM_EVERY=<frames>, --strict runs only: the checks' slam): this copy's own car, driven by its
    // keys, marked slammed now every <frames> of its online race's driving -- as CB3Score::OnSlam marks a slammed car (its
    // score +0x4C8, the last slam's time, set to its clock +0xC: here the car's +0x1588 / +0x10CC, the two
    // WasSlammedWithinTime compares) -- before its driving controls run, so they apply the race's rule to it at once
    static unsigned test_slam_every() {
        static const unsigned n = [] { const char* e = std::getenv("B3NATIVE_TEST_SLAM_EVERY"); return e && *e ? static_cast<unsigned>(std::atoi(e)) : 0u; }();
        return n;
    }
    static void test_slam(b3host::gaddr phys) {
        static unsigned frames = 0;
        const b3host::gaddr own = phys ? ld(phys + 0x1580) : 0, car = phys ? ld(phys + 0x13F4) : 0;
        if (!own || !car || b3host::load<std::int32_t>(own + 0x27C0) != 0 || b3host::load<std::uint8_t>(own + 0x27C8) != 0 ||
            b3host::load<std::uint8_t>(phys + 0x210) != 0 || !platform::online_racing())
            return;   // (this player's own car, keys-driven, not crashing, in a race)
        if (++frames % test_slam_every() != 0) return;
        const b3host::gaddr rec = ld(car + 0x10C0 + 0xC8);
        if (!rec) return;
        b3host::store<std::uint32_t>(rec + 0x1588, b3host::load<std::uint32_t>(rec + 0x10CC));
        std::fprintf(stderr, "[takedowns] VBlank %llu: TEST SLAM: car %08x marked slammed now (B3NATIVE_TEST_SLAM_EVERY)\n",
                     static_cast<unsigned long long>(platform::vblank_count()), phys);
    }
    static void controls(const b3host::CallArgs& a, b3host::CallResult& r) {
        if (test_slam_every() && platform::online_in_section()) test_slam(a.gpr[0].w[0] & 0x01FFFFFFu);
        controls_()(a, r);
        if (!platform::online_in_section()) {
            if (!seen().empty()) seen().clear();
            return;
        }
        const b3host::gaddr car = a.gpr[0].w[0] & 0x01FFFFFFu;
        const b3host::gaddr score = car ? ld(car + 0x13F4) : 0;
        const b3host::gaddr rec = score ? ld(score + 0x10C0 + 0xC8) : 0;
        if (!rec) return;
        const float last = ldf(rec + 0x1588), now = ldf(rec + 0x10CC);
        const bool slammed = last >= 0.0f && !(now > last + 1.0f);
        const float reset_at = ldf(rec + 0x1400);   // (WasResetWithinTime 0x156080's: a car reset within 1 s keeps its 1.0)
        const bool reset = reset_at >= 0.0f && !(now > reset_at + 1.0f);
        const float factor = ldf(car + 0x1534);
        Seen& s = seen()[car];
        static unsigned said = 0;
        if (slammed && (!s.slammed || factor != s.factor) && said < 400) {
            ++said;
            std::fprintf(stderr, "[takedowns] VBlank %llu: car %08x slammed: its wall-crash factor %.2f (the race's rule: %s)%s\n",
                         static_cast<unsigned long long>(platform::vblank_count()), car, factor,
                         platform::online_race_takedowns() ? "Easier" : "Original", reset ? " (reset within 1 s: the game's 1.0)" : "");
        }
        if (!slammed && s.slammed && said < 400) {   // (its second over: the factor after it)
            ++said;
            std::fprintf(stderr, "[takedowns] VBlank %llu: car %08x's slam over: its wall-crash factor %.2f\n",
                         static_cast<unsigned long long>(platform::vblank_count()), car, factor);
        }
        s.slammed = slammed;
        s.factor = factor;
    }
};

}  // namespace b3native

#endif
