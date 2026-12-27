// wreckguard (tools/native/wreck_slots.h): with all 64 crashed-traffic slots in use, the wreck released is the one
// farthest from the nearest race car, never one in this frame's colliding pairs, at rest and unlinked first.
#include "test.h"

#include "wreck_slots.h"

#include <vector>

namespace {

using b3native::WreckCandidate;

TEST(farthest_unlinked_first) {
    CHECK(b3native::wreck_to_release({}) == -1);
    CHECK(b3native::wreck_to_release({{100.0f}, {900.0f}, {400.0f}}) == 1);
    CHECK(b3native::wreck_to_release({{100.0f}, {900.0f, true}, {400.0f}}) == 2);   // a linked one waits
    CHECK(b3native::wreck_to_release({{100.0f, true}, {900.0f, true}}) == 1);       // only linked ones left
    CHECK(b3native::wreck_to_release({{5.0f}}) == 0);
}

TEST(never_one_in_a_pair_and_at_rest_first) {
    CHECK(b3native::wreck_to_release({{900.0f, false, false, true}, {100.0f}}) == 1);   // the farthest is being collided
    CHECK(b3native::wreck_to_release({{900.0f, false, false, true}}) == -1);           // none may go
    CHECK(b3native::wreck_to_release({{900.0f, false, true}, {100.0f}}) == 1);          // a moving one after those at rest
    CHECK(b3native::wreck_to_release({{900.0f, false, true}, {100.0f, true}}) == 0);    // moving unlinked before linked
}

// aicrash3: a released cab's trailer is unhitched as the game unhitches: +0x2428 (towed) cleared with both links.
// Guest RAM is a plain window; the wreck's release (its vtable +0x14) is answered by the backend as the game's frees it.
using b3host::gaddr;
constexpr gaddr kMgr = 0x00200000u, kFakeRelease = 0x00100100u, kFakeVtable = 0x00100000u;
class RamBackend final : public b3host::Backend {
public:
    std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(32u << 20);
    b3host::Windows windows() override { return {ram.data(), static_cast<std::uint32_t>(ram.size()), nullptr, false}; }
    void read_slow(gaddr a, void*, std::uint32_t) override { b3host::fatal("RamBackend: slow read " + std::to_string(a)); }
    void write_slow(gaddr a, const void*, std::uint32_t) override { b3host::fatal("RamBackend: slow write " + std::to_string(a)); }
    void record_store(gaddr, std::uint32_t) override {}
    gaddr stack_pointer() override { return sp_; }
    void set_stack_pointer(gaddr sp) override { sp_ = sp; }
    void call(gaddr f, const b3host::CallArgs& a, b3host::CallResult&) override {
        if (f != kFakeRelease) b3host::fatal("RamBackend: call " + std::to_string(f));
        b3host::store<std::uint8_t>(a.gpr[0].w[0] + b3native::wreck_slots_detail::kInUse, 0);   // the slot freed
    }
    gaddr sp_ = 0x01F00000u;
};

TEST(a_released_cab_unhitches_its_trailer) {
    using namespace b3native::wreck_slots_detail;
    RamBackend be;
    b3host::bind(&be);
    const gaddr cab = kMgr + kSlots, trailer = kMgr + kSlots + kSlotBytes;
    for (unsigned i = 0; i < kSlotCount; ++i) b3host::store<std::uint8_t>(kMgr + kSlots + i * kSlotBytes + kInUse, 1);   // all in use
    b3host::store<std::uint32_t>(kFakeVtable + 0x14u, kFakeRelease);
    b3host::store<std::uint32_t>(cab, kFakeVtable);
    b3host::store<std::uint32_t>(kMgr + kBodyCount, 1);            // one body: the cab's, a wreck (kind 4), not dying
    b3host::store<std::int8_t>(kMgr + kBodies, 4);
    b3host::store<std::uint32_t>(kMgr + kBodies + 0xCu, cab);
    b3host::store<std::uint32_t>(kMgr + kListCount, 1);
    b3host::store<std::uint32_t>(kMgr + kList, cab);
    b3host::store<std::uint32_t>(cab + kLinked, trailer);           // hitched: the trailer towed by the cab
    b3host::store<std::uint32_t>(trailer + kLinked, cab);
    b3host::store<std::uint8_t>(trailer + kTowed, 1);
    b3native::WreckSlots slots;
    CHECK(slots.release_one(kMgr));
    CHECK(b3host::load<std::uint8_t>(cab + kInUse) == 0);            // released
    CHECK(b3host::load<std::uint32_t>(cab + kLinked) == 0);
    CHECK(b3host::load<std::uint32_t>(trailer + kLinked) == 0);
    CHECK(b3host::load<std::uint8_t>(trailer + kTowed) == 0);        // was left 1: its next update read a null cab
    b3host::bind(nullptr);
}

}  // namespace

TEST_MAIN("crashed-traffic slots bounded (wreckguard)")
