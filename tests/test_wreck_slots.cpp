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

// fix161crash: which pairs keep a wreck where it is released. At the frame's start none (its pairs are not made yet); in
// the frame any (the collision loop still to reach them); as the last resort -- every wreck in a pair, no slot free --
// only a pair with the body being crashed (the one being answered: its caller goes on using both bodies; the frame's
// other pairs with a released wreck see type 8 and return). A pile-up where every wreck is in a pair still frees one
TEST(a_pile_up_with_every_wreck_in_a_pair_still_frees_a_slot) {
    using b3native::ReleaseAt;
    using b3native::wreck_kept;
    CHECK(!wreck_kept(ReleaseAt::kFrameStart, true, true));
    CHECK(wreck_kept(ReleaseAt::kInFrame, true, false) && !wreck_kept(ReleaseAt::kInFrame, false, false));
    CHECK(!wreck_kept(ReleaseAt::kLastResort, true, false) && wreck_kept(ReleaseAt::kLastResort, true, true));
    // three wrecks all in pairs, the farthest paired with the car being crashed
    std::vector<b3native::WreckCandidate> in_frame, last;
    const float away[3] = {900.0f, 400.0f, 100.0f};
    const bool with_crashing[3] = {true, false, false};
    for (int i = 0; i < 3; ++i) {
        in_frame.push_back({away[i], false, false, wreck_kept(ReleaseAt::kInFrame, true, with_crashing[i])});
        last.push_back({away[i], false, false, wreck_kept(ReleaseAt::kLastResort, true, with_crashing[i])});
    }
    CHECK(b3native::wreck_to_release(in_frame) == -1);   // (before: none, and the game took a 65th slot)
    CHECK(b3native::wreck_to_release(last) == 1);        // (the farthest not paired with the car crashing)
}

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
    CHECK(slots.release_one(kMgr, b3native::ReleaseAt::kInFrame));
    CHECK(b3host::load<std::uint8_t>(cab + kInUse) == 0);            // released
    CHECK(b3host::load<std::uint32_t>(cab + kLinked) == 0);
    CHECK(b3host::load<std::uint32_t>(trailer + kLinked) == 0);
    CHECK(b3host::load<std::uint8_t>(trailer + kTowed) == 0);        // was left 1: its next update read a null cab
    b3host::bind(nullptr);
}

// fix161crash, the pile-up: all 64 slots in use, two wreck bodies both in this frame's colliding pairs, the first also in
// a pair with the traffic body being crashed. In the frame none may go (before: the game's CrashTrafficBody then took a
// 65th slot); the last resort releases the second -- the first, in the pair being answered, stays; at the frame's start
// (no pair of the frame made yet) the farthest goes whatever the old pairs say
TEST(the_last_resort_frees_a_slot_when_every_wreck_is_in_a_pair) {
    using namespace b3native::wreck_slots_detail;
    for (int mode = 0; mode < 3; ++mode) {
        RamBackend be;
        b3host::bind(&be);
        const gaddr w0 = kMgr + kSlots, w1 = kMgr + kSlots + kSlotBytes;
        for (unsigned i = 0; i < kSlotCount; ++i) b3host::store<std::uint8_t>(kMgr + kSlots + i * kSlotBytes + kInUse, 1);
        b3host::store<std::uint32_t>(kFakeVtable + 0x14u, kFakeRelease);
        b3host::store<std::uint32_t>(w0, kFakeVtable);
        b3host::store<std::uint32_t>(w1, kFakeVtable);
        const gaddr body0 = kMgr + kBodies, body1 = kMgr + kBodies + 0x30u, crashing = kMgr + kBodies + 0x60u, other = kMgr + kBodies + 0x90u;
        b3host::store<std::uint32_t>(kMgr + kBodyCount, 4);
        b3host::store<std::int8_t>(body0, 4); b3host::store<std::uint32_t>(body0 + 0xCu, w0);
        b3host::store<std::int8_t>(body1, 4); b3host::store<std::uint32_t>(body1 + 0xCu, w1);
        b3host::store<std::int8_t>(crashing, 3);
        b3host::store<std::int8_t>(other, 4);   // (a third wreck, not in a slot: never a candidate)
        b3host::store<std::uint32_t>(kMgr + kListCount, 2);
        b3host::store<std::uint32_t>(kMgr + kList, w0);
        b3host::store<std::uint32_t>(kMgr + kList + 4u, w1);
        b3host::store<std::uint32_t>(kMgr + kPairCount, 2);   // pairs: (body0, crashing), (body1, other)
        b3host::store<std::uint32_t>(kMgr + kPairs + 0x24u, body0);
        b3host::store<std::uint32_t>(kMgr + kPairs + 0x28u, crashing);
        b3host::store<std::uint32_t>(kMgr + kPairs + kPairBytes + 0x24u, body1);
        b3host::store<std::uint32_t>(kMgr + kPairs + kPairBytes + 0x28u, other);
        b3native::WreckSlots slots;
        const b3native::ReleaseAt at = mode == 0 ? b3native::ReleaseAt::kInFrame : mode == 1 ? b3native::ReleaseAt::kLastResort : b3native::ReleaseAt::kFrameStart;
        const bool freed = slots.release_one(kMgr, at, crashing);
        if (mode == 0) CHECK(!freed);
        if (mode == 1) CHECK(freed && b3host::load<std::uint8_t>(w1 + kInUse) == 0 && b3host::load<std::uint8_t>(w0 + kInUse) == 1);
        if (mode == 2) CHECK(freed);
        if (mode == 1) CHECK(b3host::load<std::int8_t>(body1) == 8 && b3host::load<std::uint8_t>(body1 + 1u) == 1);   // (left for UpdateActiveBodyList)
        b3host::bind(nullptr);
    }
}

}  // namespace

TEST_MAIN("crashed-traffic slots bounded (wreckguard)")
