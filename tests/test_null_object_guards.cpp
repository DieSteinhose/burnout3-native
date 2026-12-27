// aicrash3: the no-object guards -- sound_guard.h's voice / wave methods on address 0 (return at once; CalcFrequency
// 0) and null_object_guards.h's InduceTrafficVehicleCrash on a traffic vehicle with no body -- take their path only
// for that case; every real object goes to the game's function. Guest RAM is a plain window, the game's functions stubs.
#include "test.h"

#include "null_object_guards.h"
#include "sound_guard.h"

#include <cstring>
#include <vector>

namespace {

using b3host::gaddr;

class RamBackend final : public b3host::Backend {
public:
    std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(32u << 20);
    b3host::Windows windows() override { return {ram.data(), static_cast<std::uint32_t>(ram.size()), nullptr, false}; }
    void read_slow(gaddr a, void*, std::uint32_t) override { b3host::fatal("RamBackend: slow read " + std::to_string(a)); }
    void write_slow(gaddr a, const void*, std::uint32_t) override { b3host::fatal("RamBackend: slow write " + std::to_string(a)); }
    void record_store(gaddr, std::uint32_t) override {}
    gaddr stack_pointer() override { return sp_; }
    void set_stack_pointer(gaddr sp) override { sp_ = sp; }
    void call(gaddr f, const b3host::CallArgs&, b3host::CallResult&) override { b3host::fatal("RamBackend: call " + std::to_string(f)); }
    gaddr sp_ = 0x01F00000u;
};

int g_game_calls = 0;
void game_stub(const b3host::CallArgs&, b3host::CallResult& r) {   // the game's function: it would read through `this`
    ++g_game_calls;
    r.v0 = {};
    r.v0.w[0] = 0x1234u;
    r.f0 = 0x3F800000u;   // 1.0f
}
b3host::CallArgs args(std::uint32_t a0, std::uint32_t a1 = 0, std::uint32_t a2 = 0) {
    b3host::CallArgs c;
    c.gpr[0].w[0] = a0;
    c.gpr[1].w[0] = a1;
    c.gpr[2].w[0] = a2;
    return c;
}

TEST(voice_and_wave_methods_on_no_object) {
    RamBackend be;
    b3host::bind(&be);
    using b3native::SoundGuard;
    for (auto& n : SoundGuard::no_object_next_) n = &game_stub;
    g_game_calls = 0;
    b3host::CallResult r;
    SoundGuard::no_object_entry<0>(args(0), r);   // CGtSoundRealVoice::Stop on address 0: not run
    SoundGuard::no_object_entry<1>(args(0), r);   // CGtSoundVirtualVoice::Stop
    SoundGuard::no_object_entry<2>(args(0, 0x00400000u), r);   // CGtSoundVirtualVoice::Update(params)
    CHECK(g_game_calls == 0);
    r.f0 = 0x40000000u;
    SoundGuard::no_object_entry<3>(args(0), r);   // CGtSoundWave::CalcFrequency on no wave: 0
    CHECK(g_game_calls == 0 && r.f0 == 0u);
    SoundGuard::no_object_entry<0>(args(0x00300000u), r);   // a real voice / wave: the game's
    SoundGuard::no_object_entry<3>(args(0x00300000u), r);
    CHECK(g_game_calls == 2 && r.f0 == 0x3F800000u);
    SoundGuard::no_object_entry<4>(args(0), r);              // IsPlaying on no voice: false, not run
    CHECK(g_game_calls == 2 && r.v0.w[0] == 0u);
    SoundGuard::no_object_entry<7>(args(0x00200000u, 0), r);   // FreeVirtualVoice(manager, no voice): not run
    CHECK(g_game_calls == 2);
    SoundGuard::no_object_entry<7>(args(0x00200000u, 0x00300000u), r);   // a real voice: the game's
    CHECK(g_game_calls == 3);
    SoundGuard::no_object_entry<8>(args(0x00200000u, 0x00500000u, 0), r);   // StartSpecialVehicle, no wave: no voice taken
    CHECK(g_game_calls == 3);
    SoundGuard::no_object_entry<8>(args(0x00200000u, 0x00500000u, 0x00300000u), r);
    CHECK(g_game_calls == 4);
    g_game_calls = 2;
    SoundGuard guard;   // Start on address 0 returns before its wave check
    SoundGuard::instance() = &guard;
    guard.real_next_ = guard.virtual_next_ = &game_stub;
    SoundGuard::real_start(args(0, 0x00400000u), r);
    SoundGuard::virtual_start(args(0, 0x00400000u), r);
    CHECK(g_game_calls == 2);
    b3host::bind(nullptr);
}

TEST(a_traffic_vehicle_with_no_body_is_not_crashed) {
    RamBackend be;
    b3host::bind(&be);
    using b3native::NullObjectGuards;
    NullObjectGuards::induce_crash_next_ = &game_stub;
    g_game_calls = 0;
    const gaddr mgr = 0x00200000u, vehicle = 0x00300000u, crasher = 0x00310000u;
    b3host::store<std::int8_t>(crasher + 0x218u, -1);
    b3host::CallResult r;
    NullObjectGuards::induce_crash(args(mgr, vehicle, crasher), r);   // +0x16C 0: no body
    CHECK(g_game_calls == 0 && r.v0.w[0] == 0u);
    CHECK(b3host::load<std::int8_t>(crasher + 0x218u) == 0);         // the function's first step, kept
    b3host::store<std::uint32_t>(vehicle + 0x16Cu, 0x00320000u);       // with a body: the game's
    NullObjectGuards::induce_crash(args(mgr, vehicle, crasher), r);
    CHECK(g_game_calls == 1 && r.v0.w[0] == 0x1234u);
    b3host::bind(nullptr);
}

}  // namespace

TEST_MAIN("aicrash3: no-object guards (sound_guard.h voices and waves, null_object_guards.h)")
