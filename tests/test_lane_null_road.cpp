// lane_null_road (tools/native/lane_null_road.h): a lane slot whose road struct is not a lane's counts as no lane in the
// AI's lane steps; every real lane goes to the game's function unchanged. Guest RAM is a plain 32 MB window here (no
// game code): the lane slots and road structs are built by hand, and the hook entries are called as dispatch would.
#include "test.h"

#include "lane_null_road.h"

#include <cstring>
#include <stdexcept>
#include <vector>

namespace {

using b3host::gaddr;
using b3native::LaneNullRoad;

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

constexpr gaddr kLanes = 0x00522660u + 0x2Cu;
gaddr slot(unsigned id) { return kLanes + 8u * id; }

// a lane at slot `id`: road struct at `road`, `n` segments, points and records arrays after it
void make_lane(unsigned id, gaddr road, std::uint16_t n, bool looping = false) {
    b3host::store<std::uint32_t>(slot(id) + 4u, road);
    b3host::store<std::uint32_t>(road + 0u, road + 0x100u);    // points (u16 pairs)
    b3host::store<std::uint32_t>(road + 8u, road + 0x8000u);   // records (10 bytes each)
    b3host::store<std::uint16_t>(road + 0xCu, n);
    b3host::store<std::uint8_t>(road + 0xEu, looping ? 1 : 0);
    for (unsigned s = 0; s < n; ++s) {   // no links by default
        b3host::store<std::uint8_t>(road + 0x8000u + 10u * s + 4u, 255);
        b3host::store<std::uint8_t>(road + 0x8000u + 10u * s + 5u, 255);
    }
}
void link(gaddr road, std::uint16_t seg, int type, std::uint8_t id, std::uint16_t to_seg) {
    const gaddr rec = road + 0x8000u + 10u * seg;
    b3host::store<std::uint8_t>(rec + 4u + gaddr(type), id);
    b3host::store<std::uint16_t>(rec + 6u + 2u * gaddr(type), to_seg);
}

int g_next_calls = 0;
void next_stub(const b3host::CallArgs&, b3host::CallResult& r) { ++g_next_calls; r.v0 = {}; r.v0.w[0] = 0xABCDu; }

b3host::CallArgs args3(std::uint32_t a0, std::uint32_t a1, std::uint32_t a2) {
    b3host::CallArgs c;
    c.gpr[0].w[0] = a0;
    c.gpr[1].w[0] = a1;
    c.gpr[2].w[0] = a2;
    return c;
}

struct Fixture {
    RamBackend be;
    Fixture() {
        b3host::bind(&be);
        LaneNullRoad::segment_index_next_ = &next_stub;
        LaneNullRoad::update_next_ = &next_stub;
        LaneNullRoad::driveable_next_ = &next_stub;
        g_next_calls = 0;
    }
    ~Fixture() { b3host::bind(nullptr); }
};

TEST(what_is_not_a_road) {
    Fixture f;
    make_lane(1, 0x00300000u, 10);
    CHECK(LaneNullRoad::not_a_road(0x00300000u) == nullptr);
    CHECK(LaneNullRoad::not_a_road(0) != nullptr);                // null
    CHECK(LaneNullRoad::not_a_road(0x00000101u) != nullptr);      // misaligned, in the kernel's memory
    CHECK(LaneNullRoad::not_a_road(0x00000100u) != nullptr);      // below 1 MB: the kernel's
    CHECK(LaneNullRoad::not_a_road(0x06FF0000u) != nullptr);      // past 32 MB
    CHECK(LaneNullRoad::not_a_road(0x00300002u) != nullptr);      // misaligned
    b3host::store<std::uint32_t>(0x00400000u, 0x7F141312u);       // a word that is not a road: its arrays outside RAM
    CHECK(LaneNullRoad::not_a_road(0x00400000u) != nullptr);
}

// 0x147180, a step off a non-looping lane's end: link 0 names a slot with no road -> link 1 is taken, as for 255
TEST(segment_step_skips_a_slot_with_no_road) {
    Fixture f;
    const gaddr a = 0x00300000u, b = 0x00340000u, segp = 0x00500000u;
    make_lane(1, a, 10);
    make_lane(2, b, 40);
    link(a, 9, 0, 68, 3);    // slot 68: no road
    link(a, 9, 1, 2, 7);
    b3host::store<std::uint16_t>(segp, 9);
    b3host::CallResult r;
    LaneNullRoad::segment_index_entry(args3(slot(1), segp, 1), r);
    CHECK(r.v0.w[0] == slot(2));
    CHECK(b3host::load<std::uint16_t>(segp) == 9);   // the game's: the old segment kept
    CHECK(g_next_calls == 0);
    // link 1 bad too: no lane
    link(a, 9, 1, 200, 7);
    b3host::store<std::uint32_t>(slot(200) + 4u, 0x02020000u);
    LaneNullRoad::segment_index_entry(args3(slot(1), segp, 1), r);
    CHECK(r.v0.w[0] == 0u);
}

// every real lane goes to the game's function: in range, looping, links to real lanes, no links
TEST(segment_step_real_lanes_are_the_games) {
    Fixture f;
    const gaddr a = 0x00300000u, b = 0x00340000u, segp = 0x00500000u;
    make_lane(1, a, 10);
    make_lane(2, b, 40);
    b3host::CallResult r;
    b3host::store<std::uint16_t>(segp, 5);
    LaneNullRoad::segment_index_entry(args3(slot(1), segp, 1), r);     // in range
    LaneNullRoad::segment_index_entry(args3(slot(1), segp, 0xFF), r);  // -1, in range
    b3host::store<std::uint16_t>(segp, 9);
    link(a, 9, 0, 2, 3);
    LaneNullRoad::segment_index_entry(args3(slot(1), segp, 1), r);     // off the end onto a real lane
    link(a, 9, 0, 255, 0);
    LaneNullRoad::segment_index_entry(args3(slot(1), segp, 1), r);     // no links
    make_lane(3, 0x00380000u, 10, true);
    LaneNullRoad::segment_index_entry(args3(slot(3), segp, 1), r);     // looping
    CHECK(g_next_calls == 5);
}

// 0x146F20 (the drivable step): the same rule, a record outside RAM too
TEST(drivable_step_skips_a_slot_with_no_road) {
    Fixture f;
    const gaddr a = 0x00300000u, b = 0x00340000u, segp = 0x00500000u;
    make_lane(1, a, 10);
    make_lane(2, b, 40);
    link(a, 9, 0, 68, 3);
    link(a, 9, 1, 2, 7);
    b3host::store<std::uint16_t>(segp, 9);
    b3host::CallResult r;
    LaneNullRoad::update_entry(args3(slot(1), segp, 1), r);
    CHECK(r.v0.w[0] == slot(2));
    CHECK(g_next_calls == 0);
    link(a, 9, 0, 2, 3);
    LaneNullRoad::update_entry(args3(slot(1), segp, 1), r);   // a real, drivable lane: the game's
    CHECK(g_next_calls == 1);
}

// 0x148CA0 LaneIsDriveable(id, seg, n): a slot that is not a lane is not drivable; 255 and real lanes are the game's
TEST(driveable_by_id) {
    Fixture f;
    make_lane(2, 0x00340000u, 40);
    b3host::CallResult r;
    LaneNullRoad::driveable_entry(args3(68, 5, 1), r);
    CHECK(r.v0.w[0] == 0u);
    CHECK(g_next_calls == 0);
    LaneNullRoad::driveable_entry(args3(68, 5, 0), r);   // n = 0: no read, the game's
    LaneNullRoad::driveable_entry(args3(255, 5, 1), r);
    LaneNullRoad::driveable_entry(args3(2, 5, 1), r);
    CHECK(g_next_calls == 3);
}

// the link loops (aicrash3): a link naming a slot the rule covers reads 255 during the game's call, and is put back
std::uint8_t g_seen_link = 0;
gaddr g_watch = 0;
void watching_next(const b3host::CallArgs&, b3host::CallResult& r) {
    ++g_next_calls;
    g_seen_link = b3host::load<std::uint8_t>(g_watch);
    r.v0 = {};
}

TEST(connected_lane_masks_a_slot_with_no_road) {
    Fixture f;
    const gaddr a = 0x00300000u, b = 0x00340000u, segp = 0x00500000u;
    make_lane(1, a, 10);
    make_lane(2, b, 40);
    link(a, 4, 0, 2, 6);      // lane 1 seg 4 -> lane 2 seg 6 (drivable): the game's own answer, nothing masked
    b3host::store<std::uint16_t>(segp, 4);
    LaneNullRoad::connected_next_ = &watching_next;
    g_watch = a + 0x8000u + 10u * 4u + 4u;
    b3host::CallResult r;
    LaneNullRoad::connected_entry(args3(slot(1), segp, 0), r);
    CHECK(g_seen_link == 2);
    // undrivable lane 2 at seg 6 links on to slot 68 (no road): that link reads 255 in the call, then 68 again
    b3host::store<std::uint8_t>(b + 0x8000u + 10u * 6u + 3u, 5);
    link(b, 6, 0, 68, 1);
    g_watch = b + 0x8000u + 10u * 6u + 4u;
    LaneNullRoad::connected_entry(args3(slot(1), segp, 0), r);
    CHECK(g_seen_link == 255);
    CHECK(b3host::load<std::uint8_t>(g_watch) == 68);
    CHECK(g_next_calls == 2);
}

TEST(reset_loops_cover_garbage_or_all) {
    Fixture f;
    const gaddr a = 0x00300000u, car = 0x00600000u;
    make_lane(1, a, 10);
    b3host::store<std::uint32_t>(car + 0x18B4u, slot(1));
    b3host::store<std::uint16_t>(car + 0x18B8u, 10);         // one past the end (ResetCarInSlice's clamp)
    link(a, 10, 0, 68, 3);                                    // the junk record names slot 68: no road
    g_watch = a + 0x8000u + 10u * 10u + 4u;
    b3host::CallResult r;
    LaneNullRoad::reset_left_next_ = &watching_next;          // 0x143860: a host-pointer loop, null covered
    LaneNullRoad::reset_left_entry(args3(car, 0, 0), r);
    CHECK(g_seen_link == 255);
    LaneNullRoad::reset_slice_next_ = &watching_next;         // 0x141D60: guest pointers, a null road runs on
    LaneNullRoad::reset_slice_entry(args3(car, 0, 0), r);
    CHECK(g_seen_link == 68);
    b3host::store<std::uint32_t>(slot(68) + 4u, 0x06FF0000u); // garbage outside RAM: covered there too
    LaneNullRoad::reset_slice_entry(args3(car, 0, 0), r);
    CHECK(g_seen_link == 255);
    CHECK(b3host::load<std::uint8_t>(g_watch) == 68);
}

// a game call that leaves by an exception still gets the masked byte back
void throwing_next(const b3host::CallArgs&, b3host::CallResult&) { throw std::runtime_error("host error inside the game's call"); }
TEST(mask_put_back_when_the_call_throws) {
    Fixture f;
    const gaddr a = 0x00300000u, b = 0x00340000u, segp = 0x00500000u;
    make_lane(1, a, 10);
    make_lane(2, b, 40);
    b3host::store<std::uint8_t>(b + 0x8000u + 10u * 6u + 3u, 5);   // lane 2 seg 6 not drivable, links on to slot 68
    link(a, 4, 0, 2, 6);
    link(b, 6, 0, 68, 1);
    b3host::store<std::uint16_t>(segp, 4);
    LaneNullRoad::connected_next_ = &throwing_next;
    b3host::CallResult r;
    bool threw = false;
    try {
        LaneNullRoad::connected_entry(args3(slot(1), segp, 0), r);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    CHECK(b3host::load<std::uint8_t>(b + 0x8000u + 10u * 6u + 4u) == 68);
}

// the side-link loop shared by GetSidePosition / FindSideLane / GetTotalWidth (sim_drivable_chain): it follows the links
// while the linked lane is drivable and masks only the link that names a slot with no road
TEST(side_link_loop_masks_only_the_bad_link) {
    Fixture f;
    const gaddr a = 0x00300000u, b = 0x00340000u, c = 0x00380000u, segp = 0x00500000u;
    make_lane(1, a, 10);
    make_lane(2, b, 10);
    make_lane(3, c, 10);
    link(a, 4, 0, 2, 5);     // lane 1 -> lane 2 (drivable) -> lane 3 (drivable) -> slot 68 (no road)
    link(b, 5, 0, 3, 6);
    link(c, 6, 0, 68, 1);
    b3host::store<std::uint16_t>(segp, 4);
    LaneNullRoad::side_lane_next_ = &watching_next;
    g_watch = c + 0x8000u + 10u * 6u + 4u;
    b3host::CallResult r;
    LaneNullRoad::side_lane_entry(args3(slot(1), segp, 0), r);   // FindSideLane(seg*, type 0)
    CHECK(g_seen_link == 255);                                   // the third link, read as 255 in the call
    CHECK(b3host::load<std::uint8_t>(a + 0x8000u + 10u * 4u + 4u) == 2);   // the real links untouched
    CHECK(b3host::load<std::uint8_t>(b + 0x8000u + 10u * 5u + 4u) == 3);
    CHECK(b3host::load<std::uint8_t>(g_watch) == 68);                       // and put back
    b3host::store<std::uint8_t>(c + 0x8000u + 10u * 6u + 3u, 5);           // lane 3 not drivable: the loop stops before
    LaneNullRoad::side_lane_entry(args3(slot(1), segp, 0), r);
    CHECK(g_seen_link == 68);                                    // nothing masked: the game's own stop
    LaneNullRoad::total_width_next_ = &watching_next;            // GetTotalWidth(p0, p1): the same loop on both sides
    b3host::store<std::uint8_t>(c + 0x8000u + 10u * 6u + 3u, 0);
    LaneNullRoad::total_width_entry(args3(slot(1), 4, 4), r);
    CHECK(g_seen_link == 255);
}

// a byte the game writes during the masked call is the game's (not put back over); a full mask table makes no call
void writing_next(const b3host::CallArgs&, b3host::CallResult& r) {
    ++g_next_calls;
    b3host::store<std::uint8_t>(g_watch, 7);   // the game writes the masked byte (it lies in another structure)
    r.v0 = {};
}
TEST(a_byte_the_game_writes_is_kept_and_a_full_table_makes_no_call) {
    Fixture f;
    const gaddr a = 0x00300000u, b = 0x00340000u, segp = 0x00500000u;
    make_lane(1, a, 10);
    make_lane(2, b, 40);
    b3host::store<std::uint8_t>(b + 0x8000u + 10u * 6u + 3u, 5);
    link(a, 4, 0, 2, 6);
    link(b, 6, 0, 68, 1);
    b3host::store<std::uint16_t>(segp, 4);
    g_watch = b + 0x8000u + 10u * 6u + 4u;
    LaneNullRoad::connected_next_ = &writing_next;
    b3host::CallResult r;
    LaneNullRoad::connected_entry(args3(slot(1), segp, 0), r);
    CHECK(b3host::load<std::uint8_t>(g_watch) == 7);   // the game's value kept
    LaneNullRoad::Masks m;
    for (gaddr k = 0; k < 9; ++k) m.add(0x00600000u + k);
    CHECK(m.full);
    g_next_calls = 0;
    LaneNullRoad::masked_call(&next_stub, args3(0, 0, 0), r, m);
    CHECK(g_next_calls == 0 && r.v0.w[0] == 0u);
}

// CB3AITarget::Update (0x14D420): the masks set when its UpdateCurrentSegment returns are held for the whole Update and
// put back after; a nested Update keeps its own and the outer one's are put back by the outer one
gaddr g_target = 0;
void update_current_segment_stub(const b3host::CallArgs&, b3host::CallResult& r) { r.v0 = {}; r.v0.w[0] = 1; }
int g_depth = 0;
std::uint8_t g_seen_in_update = 0;
void target_update_stub(const b3host::CallArgs& c, b3host::CallResult& r) {   // the game's Update: its segment step first
    b3host::CallResult rr;
    LaneNullRoad::target_segment_entry(c, rr);
    g_seen_in_update = b3host::load<std::uint8_t>(g_watch);
    if (g_depth++ == 0) {   // a nested Update of the same target (another car's AI), then the outer one goes on
        b3host::CallResult r2;
        LaneNullRoad::target_update_entry(c, r2);
        CHECK(b3host::load<std::uint8_t>(g_watch) == 255);   // the outer mask still in place after the nested one
    }
    r.v0 = {};
}
TEST(target_update_holds_its_masks_and_nests) {
    Fixture f;
    const gaddr a = 0x00300000u, target = 0x00600000u, car = 0x00610000u;
    make_lane(1, a, 10);
    make_lane(5, 0x00380000u, 10);
    b3host::store<std::uint32_t>(target + 4u, car);
    b3host::store<std::uint32_t>(car + 0x18B4u, slot(5));     // the car's own lane (the loops stop there)
    b3host::store<std::uint32_t>(target + 0x1D4u, slot(1));   // the target's lane and segment
    b3host::store<std::uint16_t>(target + 0x1D8u, 4);
    link(a, 4, 0, 200, 1);                                    // link 0 names slot 200: a garbage road outside RAM
    b3host::store<std::uint32_t>(slot(200) + 4u, 0x06FF0000u);
    g_watch = a + 0x8000u + 10u * 4u + 4u;
    LaneNullRoad::target_segment_next_ = &update_current_segment_stub;
    LaneNullRoad::target_update_next_ = &target_update_stub;
    g_depth = 0;
    b3host::CallResult r;
    LaneNullRoad::target_update_entry(args3(target, 0, 0), r);
    CHECK(g_seen_in_update == 255);                            // masked during the Update
    CHECK(b3host::load<std::uint8_t>(g_watch) == 200);        // put back after
    CHECK(LaneNullRoad::t_updating_ == 0 && LaneNullRoad::t_masks_.n == 0);
}

// the trackside camera: FindNoGo stops on the lane it is on before a slot with no road; IncrementSegment at a lane's end
// takes the other link, or stays (and StepForward stops)
TEST(find_no_go_stops_before_a_slot_with_no_road) {
    Fixture f;
    const gaddr a = 0x00300000u, b = 0x00340000u, out = 0x00500000u;
    make_lane(1, a, 10);
    make_lane(2, b, 40);
    b3host::store<std::uint32_t>(slot(1), 1);   // the lanes' own ids (+0)
    b3host::store<std::uint32_t>(slot(2), 2);
    link(a, 4, 0, 2, 6);                        // lane 1 seg 4 -> lane 2 seg 6 (kind 0: not no-go)
    link(b, 6, 0, 68, 1);                       // lane 2 seg 6 -> slot 68 (no road)
    b3host::CallArgs c = args3(slot(1), 4, 0);
    c.gpr[3].w[0] = out;
    c.gpr[4].w[0] = out + 2u;
    c.gpr[5].w[0] = 1;
    b3host::CallResult r;
    LaneNullRoad::find_no_go_next_ = &next_stub;
    LaneNullRoad::find_no_go_entry(c, r);
    CHECK(g_next_calls == 0);
    CHECK(b3host::load<std::uint8_t>(out) == 2);
    CHECK(b3host::load<std::uint16_t>(out + 2u) == 6);
    b3host::store<std::uint8_t>(b + 0x8000u + 10u * 6u + 3u, 4);   // lane 2 seg 6 is no-go: found there, the game's
    LaneNullRoad::find_no_go_entry(c, r);
    CHECK(g_next_calls == 1);
}

TEST(increment_segment_at_a_lanes_end) {
    Fixture f;
    const gaddr a = 0x00300000u, b = 0x00340000u, lanep = 0x00500000u, idxp = 0x00500010u;
    make_lane(1, a, 10);
    make_lane(2, b, 40);
    link(a, 9, 0, 68, 3);   // link[0] at the end: slot 68, no road
    link(a, 9, 1, 2, 7);
    b3host::store<std::uint32_t>(lanep, slot(1));
    b3host::store<std::uint16_t>(idxp, 9);
    b3host::CallArgs c = args3(lanep, idxp, 0);
    c.gpr[3].w[0] = 1;
    b3host::CallResult r;
    LaneNullRoad::increment_next_ = &next_stub;
    LaneNullRoad::increment_entry(c, r);
    CHECK(b3host::load<std::uint32_t>(lanep) == slot(2));   // the other link
    CHECK(b3host::load<std::uint16_t>(idxp) == 7);
    CHECK(!LaneNullRoad::t_stalled_);
    b3host::store<std::uint32_t>(lanep, slot(1));
    b3host::store<std::uint16_t>(idxp, 9);
    link(a, 9, 1, 255, 0);                                    // and 255 there (slot 255: no road here)
    LaneNullRoad::increment_entry(c, r);
    CHECK(b3host::load<std::uint32_t>(lanep) == slot(1));   // stays
    CHECK(b3host::load<std::uint16_t>(idxp) == 9);
    CHECK(LaneNullRoad::t_stalled_);
    LaneNullRoad::t_stalled_ = false;
    b3host::store<std::uint16_t>(idxp, 3);                   // not at the end: the game's
    LaneNullRoad::increment_entry(c, r);
    CHECK(g_next_calls == 1);
}

}  // namespace

TEST_MAIN("AI lane steps: a slot with no road is no lane (lane_null_road)")
