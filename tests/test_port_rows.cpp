// aicrash3: port rows (src/native/port_rows/) called on hand-built guest memory in the null case their guard is for:
// the generated function would follow a null pointer there (a fault); the copy takes its guard's path. The game's other
// functions they call are answered by the test backend. (The other port rows' cases need a whole race's state: see the
// list in tests/test_port_rows.cpp's last comment.)
#include "test.h"

#include "port_rows.h"
#include "platform.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

// clockfix: the VBlank count the duplicate filter's row reads (the platform's, not linked here): the tests set it
namespace b3native::platform {
std::uint64_t g_test_vblank = 0;
std::uint64_t vblank_count() { return g_test_vblank; }
bool g_test_link_holds_host = false;   // (the link's view of the host, as the host step's row asks it)
bool online_link_holds_host() { return g_test_link_holds_host; }
bool g_test_host_gone = false;                          // (the link: its host gone)
std::uint64_t g_test_clock_ms = 100000, g_test_heard_at = 0;   // (the game clock; the new host's last opened datagram, 0 none)
bool online_host_gone() { return g_test_host_gone; }
std::uint64_t online_game_clock_ms() { return g_test_clock_ms; }
std::int64_t online_game_peer_heard_ms(std::uint32_t, std::uint64_t not_before) {
    if (!g_test_heard_at || g_test_heard_at < not_before) return -1;
    return static_cast<std::int64_t>(g_test_clock_ms - g_test_heard_at);
}
}
// clockfix: the network manager's game start and its host step, generated
void b3direct_0026DF70(const void* self_d);                                   // CB3NetworkManager::PrepareForGameStart
void b3direct_0026FAA0(const void* a0_d, std::uint64_t a1_d);                 // its host step (the announce, the takeover)
std::uint64_t b3direct_00235770(const void* a0_d, const void* a1_d);          // the reliable messages' duplicate filter
void b3direct_00236940(const void* a0_d);                                     // CGtNetworkPlayerManager::ClearAllPlayers
void b3direct_002351F0(const void* a0_d);                                     // the players removed
// trafficfix: the generated functions beside their port rows
void b3direct_001B7F30(const void* self_d);                                   // the generated UpdateActiveBodyList
void b3direct_001B84A0(const void* self_d, const void* a0_d);                 // RemoveTrafficVehicle
void b3direct_001B7C00(const void* self_d, std::uint64_t a0_d);               // ExtractActiveBody
void b3direct_001B41D0(const void* self_d, const void* a0_d, std::uint64_t a1_d, std::uint64_t a2_d, std::uint64_t a3_d,
                       std::uint64_t a4_d, std::uint64_t a5_d);               // CrashTrafficBody
extern "C" void func_003FD1F0(void*, int, int);   // the generated unit (decomp2host), beside its port row
extern "C" void func_0030ED90(void*);              // (lobbyfix: generated units, the same: 0x30ED90 and 0x3EB000)

namespace b3native::platform {   // the rest of the platform layer, which these formats never reach (platform_printf.cpp)
void stub_note(const char*, const std::string&) {}
[[noreturn]] void stub_unexpected(const char* s, const std::string& w) { b3host::fatal(std::string(s) + ": " + w); }
b3host::gaddr platform_malloc_r(std::uint32_t) { b3host::fatal("platform_malloc_r"); }
}  // namespace b3native::platform

namespace {

using b3host::gaddr;

class RamBackend final : public b3host::Backend {
public:
    std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(32u << 20);
    std::vector<gaddr> called;
    std::vector<std::string> texts;   // what reached CGtUnicode::ConvertUTF8toUTF16Fast (a results cell's text)
    std::uint32_t player_by_id = 0;    // what CGtNetworkPlayerManager::GetPlayerByID answers (0: no such player)
    std::uint32_t player_at = 0;       // what func_002366D0 (the player list's i-th) answers
    int claim_id = -1;                 // func_002F9930 (a host claim's Retrieve): -1 none, else that id written, 1 returned
    int host_id = 0;                   // what GetHostPlayerID answers
    int host_set_to = -9;              // func_002351E0's id (the host changed to it)
    b3host::Windows windows() override { return {ram.data(), static_cast<std::uint32_t>(ram.size()), nullptr, false}; }
    void read_slow(gaddr a, void*, std::uint32_t) override { b3host::fatal("RamBackend: slow read " + std::to_string(a)); }
    void write_slow(gaddr a, const void*, std::uint32_t) override { b3host::fatal("RamBackend: slow write " + std::to_string(a)); }
    void record_store(gaddr, std::uint32_t) override {}
    gaddr stack_pointer() override { return sp_; }
    void set_stack_pointer(gaddr sp) override { sp_ = sp; }
    void call(gaddr f, const b3host::CallArgs& a, b3host::CallResult& r) override {
        called.push_back(f);
        r = {};
        if (f == 0x00126A18u) b3native::platform::snprintf_(a, r);   // snprintf: the port's own
        if (f == 0x00213BE0u) texts.emplace_back(reinterpret_cast<const char*>(ram.data() + a.gpr[0].w[0]));
        if (f == 0x002366E0u) r.v0.w[0] = player_by_id;
        if (f == 0x002366D0u) r.v0.w[0] = player_at;
        if (f == 0x002351D0u) r.v0.w[0] = static_cast<std::uint32_t>(host_id);
        if (f == 0x002351E0u) host_set_to = static_cast<int>(a.gpr[1].w[0]);
        if (f == 0x002F9930u && claim_id >= 0) { b3host::store<std::int32_t>(a.gpr[1].w[0], claim_id); r.v0.w[0] = 1; }
    }
    gaddr sp_ = 0x01F00000u;
};

// CB3CrashAnalyser::GetMostInterestingChild 0x3542B0: a group none of whose members scores is no candidate
TEST(crash_analyser_skips_a_group_with_no_scoring_member) {
    RamBackend be;
    b3host::bind(&be);
    const gaddr root = 0x00400000u, group = 0x00410000u, leaf = 0x00420000u, body = 0x00430000u;
    // spheres: +0x14 the sibling link, +0x24 a group's member count (0: a leaf), +0x28 its member list head, +0x34 a leaf's
    // body, +0x60 a body's score
    b3host::store<std::uint32_t>(root + 0x24u, 2);
    b3host::store<std::uint32_t>(root + 0x28u, group + 0x14u);   // root: the group, then the leaf
    b3host::store<std::uint32_t>(group + 0x14u, leaf + 0x14u);
    b3host::store<std::uint32_t>(leaf + 0x14u, root + 0x28u);
    b3host::store<std::uint32_t>(group + 0x24u, 1);               // a group whose own list is empty: its best is none
    b3host::store<std::uint32_t>(group + 0x28u, group + 0x28u);
    b3host::store<std::uint32_t>(leaf + 0x34u, body);
    b3host::store<float>(body + 0x60u, 2.0f);
    const b3host::gp<void> r = b3port_003542B0(b3host::gp<void>::from_raw(0x00500000u), b3host::gp<void>::from_raw(root));
    CHECK(r.raw == body);   // the generated function read the group's result (none) as an object: a fault
    b3host::bind(nullptr);
}

// CB3OfflineStageLogic::Prepare 0x3956A0: a takedown camera record whose car's physics row is empty
TEST(offline_stage_prepare_with_no_physics_row) {
    RamBackend be;
    b3host::bind(&be);
    const gaddr logic = 0x00400000u, world = 0x00522660u;
    b3host::store<std::uint8_t>(logic + 0x20u + 0xEu, 1);           // record 0 active, its car 0
    b3host::store<std::int8_t>(world + 0x12AD50u + 0x19ACu, 0);     // car 0's physics row 0: +0x2C 0 (no physics)
    b3host::store<std::uint32_t>(logic + 0x20u + 0x4u, 0x3F800000u);
    CHECK(b3port_003956A0(b3host::gp<void>::from_raw(logic)) == 1);  // the generated one read row 0's physics +0x1524
    CHECK(b3host::load<std::uint8_t>(logic + 0x20u + 0xEu) == 0);   // the record's other resets made
    CHECK(b3host::load<float>(logic + 0x20u + 0x4u) == -1.0f);
    CHECK(b3host::load<std::uint8_t>(logic + 0x5u) == 1);
    b3host::bind(nullptr);
}

// CB3AITarget::CalculateNextTargetPosition 0x14BB80: no corner ahead, and the target's lane is an edge lane: both side
// links are 255 with segment 0xFFFF (as on every route's edge lanes), and slot 255's road word is no address (it lies in
// other world data). LaneIsDriveable(255, ...) answers no (here: the backend's 0), so the target stays where it was.
TEST(next_target_position_at_an_edge_lane_with_no_link) {
    RamBackend be;
    b3host::bind(&be);
    const gaddr lanes = 0x00522660u + 0x2Cu, target = 0x00400000u, road = 0x00410000u, recs = 0x00420000u;
    const gaddr lane = lanes + 8u * 1u;
    b3host::store<std::uint32_t>(lane + 4u, road);              // lane 1's road: +8 its records (10 bytes), +0xC their count
    b3host::store<std::uint32_t>(road + 8u, recs);
    b3host::store<std::uint16_t>(road + 0xCu, 20);
    const gaddr rec = recs + 10u * 4u;                          // segment 4: links 0 and 1 are 255, their segments 0xFFFF
    b3host::store<std::uint8_t>(rec + 4u, 255);
    b3host::store<std::uint8_t>(rec + 5u, 255);
    b3host::store<std::uint16_t>(rec + 6u, 0xFFFF);
    b3host::store<std::uint16_t>(rec + 8u, 0xFFFF);
    b3host::store<std::uint32_t>(lanes + 8u * 255u + 4u, 0x7FFF1234u);   // slot 255's road word: no address
    b3host::store<std::uint32_t>(target + 0x1D4u, lane);
    b3host::store<std::uint16_t>(target + 0x1D8u, 4);
    b3host::store<std::uint32_t>(target + 0x1FCu, 2);           // not in a corner: FindNextCorner (the backend: none found)
    b3host::store<std::uint16_t>(target + 0x210u, 0xFFFF);
    b3port_0014BB80(b3host::gp<void>::from_raw(target));         // the generated one read slot 255's road: a fatal pointer
    CHECK(b3host::load<std::uint32_t>(target + 0x1D4u) == lane);  // the target kept its lane and segment
    CHECK(b3host::load<std::uint16_t>(target + 0x1D8u) == 4);
    CHECK(b3host::load<std::uint16_t>(target + 0x218u) == 19);    // the no-corner path: the lane's last segment
    CHECK(b3host::load<std::uint32_t>(target + 0x1FCu) == 1);
    int driveable = 0;
    for (gaddr f : be.called) driveable += f == 0x00148CA0u;
    CHECK(driveable == 2);                                         // both side loops asked about link 255
    b3host::bind(nullptr);
}

// CB3OnlineCrashResultsPage's row builder func_003FD1F0, column 3 (the multiplier): retail's "x%d" gets the value
// (a3 at 0x3FD36C); the generated function's call lost it, so with the port's snprintf every multiplier read "x0"
std::vector<std::string> crash_results_row(void (*row)(int), int multiplier) {
    RamBackend be;
    b3host::bind(&be);
    static const char kFormats[] = "%s\0\0\0\0\0\0%d\0\0\0\0\0\0x0.5\0\0\0\0x%d";   // 0x4CEAC8 .. 0x4CEAE0
    std::memcpy(be.ram.data() + 0x004CEAC8u, kFormats, sizeof kFormats);
    const gaddr rec = 0x01EA5470u;   // record 0: +0 in use, +0x34 the name, +0x1C the score, +0x20 the multiplier
    b3host::store<std::uint8_t>(rec, 1);
    b3host::store<std::uint32_t>(rec + 0x34u, 0x00500000u);
    std::memcpy(be.ram.data() + 0x00500000u, "NAME", 5);
    b3host::store<std::int32_t>(rec + 0x1Cu, 7);
    b3host::store<std::int32_t>(rec + 0x20u, multiplier);
    row(1);   // row 1 (its strings start at r2 * 70: row 0's would be a null host pointer in this test)
    b3host::bind(nullptr);
    return be.texts;   // columns 0, 3, 5 (1, 2, 4 are numbers: ustrFromInt)
}
TEST(online_crash_results_multiplier_cell) {
    auto generated = [](int r) { func_003FD1F0(nullptr, 0, r); };
    auto port = [](int r) { b3port_003FD1F0(b3host::gp<void>::from_raw(0), 0, r); };
    using V = std::vector<std::string>;
    CHECK(crash_results_row(generated, 2) == (V{"NAME", "x0", "7"}));   // the fault
    CHECK(crash_results_row(generated, 4) == (V{"NAME", "x0", "7"}));
    CHECK(crash_results_row(port, 2) == (V{"NAME", "x2", "7"}));
    CHECK(crash_results_row(port, 4) == (V{"NAME", "x4", "7"}));
    CHECK(crash_results_row(port, -1) == (V{"NAME", "x0.5", "7"}));    // a half: its own text, no value
    CHECK(crash_results_row(generated, -1) == (V{"NAME", "x0.5", "7"}));
    CHECK(crash_results_row(port, 0) == (V{"NAME", "NAME", "7"}));    // none: the buffer as it was, the cell then emptied
}

// ... and a player with no record (+0 clear): column 0 the game's own text (CopyN), the six others blank (no render),
// no number formatted -- the port row's path as the generated function's
TEST(online_crash_results_row_with_no_record) {
    for (int port = 0; port < 2; ++port) {
        RamBackend be;
        b3host::bind(&be);
        const gaddr cells = 0x01EA6890u + 1u * 12u;   // row 1's cells, 60 bytes each: +0 render, +4 size, +8 object
        for (int c = 0; c < 7; ++c) b3host::store<std::uint32_t>(cells + 60u * c, 0xDEADBEEFu);
        if (port) b3port_003FD1F0(b3host::gp<void>::from_raw(0), 0, 1);
        else func_003FD1F0(nullptr, 0, 1);
        int copies = 0, formats = 0;
        for (gaddr f : be.called) {
            copies += f == 0x002139A0u;
            formats += f == 0x00126A18u;
        }
        CHECK(copies == 1 && formats == 0 && be.texts.empty());
        CHECK(b3host::load<std::uint32_t>(cells) != 0xDEADBEEFu);   // column 0 set (the text's renderer)
        bool blank = true;
        for (int c = 1; c < 7; ++c) blank = blank && b3host::load<std::uint32_t>(cells + 60u * c) == 0;
        CHECK(blank);
        b3host::bind(nullptr);
    }
}

// func_0030ED90, the online race's car class for a guest (k == 1: the host's car): the host's car id from the lobby (its
// low and high halves as the player's row gives them: any value) -> func_003EB060 (the race car's index, -1 for a car
// the game's 67 have not) -> GetRaceVehicleSeries (D_004CD1A0[index], no check). The generated function asks for index
// -1 -- the word before the table (padding, 0 in retail); the port row answers series 0 without it
struct CarClassRun {
    std::vector<int> series_asked;   // GetRaceVehicleSeries' indexes
    int class_shown = -1;            // func_00318F50's class (the page's)
};
CarClassRun online_car_class(void (*page)(gaddr), std::uint64_t host_car) {
    struct B final : public b3host::Backend {
        std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(32u << 20);
        CarClassRun run;
        std::uint64_t host_car = 0;
        b3host::Windows windows() override { return {ram.data(), static_cast<std::uint32_t>(ram.size()), nullptr, false}; }
        void read_slow(gaddr a, void*, std::uint32_t) override { b3host::fatal("slow read " + std::to_string(a)); }
        void write_slow(gaddr a, const void*, std::uint32_t) override { b3host::fatal("slow write " + std::to_string(a)); }
        void record_store(gaddr, std::uint32_t) override {}
        gaddr stack_pointer() override { return sp_; }
        void set_stack_pointer(gaddr sp) override { sp_ = sp; }
        void call(gaddr f, const b3host::CallArgs& a, b3host::CallResult& r) override {
            r = {};
            switch (f) {
            case 0x00900000u: b3host::store<std::int32_t>(a.gpr[1].w[0] + 0x1Cu, 1 << 8); break;   // lobby vt+0xBC: k = 1
            case 0x00900100u: r.v0.w[0] = 3; break;                                                   // lobby vt+0x80: the host is player 3
            case 0x002366E0u: r.v0.w[0] = 0x00700000u; break;                                         // GetPlayerByID: its record
            case 0x003EB060u:                                                                         // the 67 cars' index (two known here)
                r.v0.w[0] = static_cast<std::uint32_t>(host_car == 0x5B55839B95EB4000ull ? 0 : host_car == 0x5B55839B96125000ull ? 1 : -1);
                break;
            case 0x003EB000u:                                                                         // GetRaceVehicleSeries
                run.series_asked.push_back(static_cast<int>(a.gpr[0].w[0]));
                r.v0.w[0] = 0;
                break;
            case 0x00318F50u: run.class_shown = static_cast<int>(a.gpr[1].w[0]); break;
            default: break;   // (AmIHost 0: a guest; the rest 0)
            }
        }
        gaddr sp_ = 0x01F00000u;
    } be;
    be.host_car = host_car;
    b3host::bind(&be);
    b3host::store<std::uint32_t>(0x01E3CD44u, 0x00600000u);   // the lobby client's vtable
    b3host::store<std::uint32_t>(0x00600000u + 0xBCu, 0x00900000u);
    b3host::store<std::uint32_t>(0x00600000u + 0x80u, 0x00900100u);
    b3host::store<std::uint64_t>(0x00700000u + 0x4D8u, host_car);
    page(0x00800000u);
    b3host::bind(nullptr);
    return be.run;
}
TEST(online_car_class_with_a_car_the_game_has_not) {
    auto generated = [](gaddr self) { func_0030ED90(b3host::host_pointer_checked(self, 0x20)); };
    const std::uint64_t ids[] = {0x7FFFFFFFull, 0xFFFFFFFBull};   // "2147483647,0," and "-5,0,": the low half, the high 0
    for (std::uint64_t id : ids) CHECK(online_car_class(generated, id).series_asked == std::vector<int>{-1});   // index -1 asked
    CHECK(online_car_class(generated, 0x5B55839B96125000ull).series_asked == std::vector<int>{1});            // a race car
}

// ... and GetRaceVehicleSeries 0x3EB000 asked for -1: the generated function reads the word before its table (a mark put
// there: in retail it is padding, 0), the port row answers series 0 without the read; inside the table both the same
extern "C" int GetRaceVehicleSeries__23CB3HardCodedVehicleListFi(int);
TEST(race_vehicle_series_below_the_table) {
    RamBackend be;
    b3host::bind(&be);
    b3host::store<std::int32_t>(0x004CD1A0u - 4u, 0x5EED);   // the word before the table, marked
    b3host::store<std::int32_t>(0x004CD1A0u + 4u * 12u, 1);   // race car 12: series 1
    CHECK(GetRaceVehicleSeries__23CB3HardCodedVehicleListFi(-1) == 0x5EED);   // the generated: the word before it
    CHECK(b3port_003EB000(-1) == 0);
    CHECK(GetRaceVehicleSeries__23CB3HardCodedVehicleListFi(12) == 1 && b3port_003EB000(12) == 1);
    b3host::bind(nullptr);
}

// trafficfix: the traffic vehicles' physics bodies (CB3PhysicsManager at P: its bodies at +0x70, 0x30 each -- +0 type,
// +1 dying, +0xC owner --, their count +0x1CB70, the endpoint lists +0xE5F0 (3 axes of 0x990, 8 bytes, +4 the body), their
// count +0x1CB74, the wrecks' physics +0xE6100 / +0xE620C). Online (0x01E65499 set) a vehicle's +0x16C -- at 0x539D7C +
// its index * 0x180 -- names its wreck (type 4, owner a CB3TrafficPhysics whose +0x2429 is the vehicle's index)
constexpr gaddr kPm = 0x00800000u, kWreck = 0x00A00000u, kWreckVt = 0x00A10000u;
constexpr unsigned kSlot = 38;
gaddr body_at(int i) { return kPm + 0x70u + 0x30u * static_cast<unsigned>(i); }
gaddr vehicle_at(unsigned slot) { return 0x00539D7Cu - 0x16Cu + 0x180u * slot; }   // its +0x16C: 0x539D7C + slot * 0x180
void* hp(gaddr a) { return b3host::host_pointer_checked(a, 4); }
void body(int i, int type, bool dying, gaddr owner) {
    b3host::store<std::int8_t>(body_at(i), static_cast<std::int8_t>(type));
    b3host::store<std::uint8_t>(body_at(i) + 1u, dying ? 1 : 0);
    b3host::store<std::uint32_t>(body_at(i) + 0xCu, owner);
}
void online_wreck_world() {   // online; the wreck's physics (vptr, +0x2429 = the vehicle's index) in the wrecks' list
    b3host::store<std::uint8_t>(0x01E65499u, 1);
    b3host::store<std::uint32_t>(kWreck, kWreckVt);
    for (unsigned k = 0; k < 16; ++k) b3host::store<std::uint32_t>(kWreckVt + 4u * k, 0x00100000u + 0x10u * k);
    b3host::store<std::uint8_t>(kWreck + 0x2429u, kSlot);
    b3host::store<std::uint32_t>(kPm + 0xE6100u, kWreck);
    b3host::store<std::int32_t>(kPm + 0xE620Cu, 1);
}
gaddr name_of(unsigned slot) { return b3host::load<std::uint32_t>(vehicle_at(slot) + 0x16Cu); }

// the wreck dies after its vehicle was born again (a new body, body 0): the generated function clears the vehicle's name
// for its own new body (its next removal then searched the lists without end); the port row leaves it
TEST(a_wreck_dying_leaves_its_reborn_vehicle_its_own_body) {
    for (int port = 0; port < 2; ++port) {
        RamBackend be;
        b3host::bind(&be);
        online_wreck_world();
        body(0, 3, false, vehicle_at(kSlot));   // the vehicle born again: its own body
        body(1, 4, true, kWreck);               // its old wreck, dying
        b3host::store<std::int32_t>(kPm + 0x1CB70u, 2);
        b3host::store<std::uint32_t>(vehicle_at(kSlot) + 0x16Cu, body_at(0));
        if (port) b3portdirect_001B7F30(hp(kPm)); else b3direct_001B7F30(hp(kPm));
        CHECK(name_of(kSlot) == (port ? body_at(0) : 0u));
        b3host::bind(nullptr);
    }
}
// the wreck moves (the last body into a removed one's place) after its vehicle was born again: the generated function
// renames the vehicle to the wreck's new place; the port row keeps its own body's name. While the vehicle still names its
// wreck, both follow the wreck
TEST(a_wreck_moving_leaves_its_reborn_vehicle_its_own_body) {
    for (int port = 0; port < 2; ++port)
        for (int reborn = 0; reborn < 2; ++reborn) {
            RamBackend be;
            b3host::bind(&be);
            online_wreck_world();
            const gaddr other = 0x00B00000u;
            body(0, 3, true, other);                 // another vehicle's body, removed: the last one moves into its place
            body(1, 3, false, vehicle_at(kSlot));    // the vehicle born again: its own body
            body(2, 4, false, kWreck);               // its old wreck, the last
            b3host::store<std::int32_t>(kPm + 0x1CB70u, 3);
            b3host::store<std::uint32_t>(vehicle_at(kSlot) + 0x16Cu, reborn ? body_at(1) : body_at(2));
            if (port) b3portdirect_001B7F30(hp(kPm)); else b3direct_001B7F30(hp(kPm));
            if (!reborn) CHECK(name_of(kSlot) == body_at(0));   // (still its wreck's: renamed with it, as retail)
            else CHECK(name_of(kSlot) == (port ? body_at(1) : body_at(0)));
            b3host::bind(nullptr);
        }
}
// RemoveTrafficVehicle for a vehicle naming no body (+0x16C 0): the generated function takes an index in no list -- in the
// game the endless search, here its writes through that index already fault the test process (h6b's crash), so it is
// run only for a vehicle naming its body, where both must do the same; the port row removes nothing for the other
TEST(removing_a_vehicle_with_no_body_removes_nothing) {
    for (int port = 0; port < 2; ++port)
        for (int named = 0; named < 2; ++named) {
            if (!port && !named) continue;
            RamBackend be;
            b3host::bind(&be);
            const gaddr v = vehicle_at(5);
            body(0, 3, false, v);
            b3host::store<std::int32_t>(kPm + 0x1CB70u, 1);
            b3host::store<std::uint32_t>(v + 0x16Cu, named ? body_at(0) : 0u);
            if (port) b3portdirect_001B84A0(hp(kPm), hp(v)); else b3direct_001B84A0(hp(kPm), hp(v));
            const bool searched = std::find(be.called.begin(), be.called.end(), 0x001B7C00u) != be.called.end();
            if (named) CHECK(searched && b3host::load<std::int32_t>(kPm + 0x1CB70u) == 0);
            else {
                CHECK(searched == !port);
                CHECK(b3host::load<std::int32_t>(kPm + 0x1CB70u) == (port ? 1 : 0));
            }
            b3host::bind(nullptr);
        }
}
// ExtractActiveBody for an index in no list: the generated search has no end (a match planted past the count stands in
// for the rest of RAM) and shifts the lists there, two endpoints fewer; the port row leaves the endpoints alone, but the
// last body -- moved into p0's place by the caller, the count already lowered to it -- is called p0 from then on
TEST(extracting_a_body_in_no_list_leaves_the_lists_alone) {
    for (int port = 0; port < 2; ++port) {
        RamBackend be;
        b3host::bind(&be);
        for (unsigned g = 0; g < 3; ++g) {
            const gaddr l = kPm + 0xE5F0u + g * 0x990u * 8u;
            for (unsigned k = 0; k < 4; ++k) b3host::store<std::int16_t>(l + 8u * k + 4u, static_cast<std::int16_t>(k / 2));   // bodies 0, 1
            b3host::store<std::int16_t>(l + 8u * 0x100u + 4u, 5);   // the stand-in for a match somewhere past the lists
            b3host::store<std::int16_t>(l + 8u * 0x101u + 4u, 5);
        }
        b3host::store<std::int32_t>(kPm + 0x1CB70u, 2);
        b3host::store<std::int32_t>(kPm + 0x1CB74u, 4);
        b3host::store<std::int32_t>(kPm + 0x1CB70u, 1);   // (the caller's count, lowered: body 1, the last, moved to 5's place)
        if (port) b3portdirect_001B7C00(hp(kPm), 5); else b3direct_001B7C00(hp(kPm), 5);
        CHECK(b3host::load<std::int32_t>(kPm + 0x1CB74u) == (port ? 4 : 2));
        if (port)
            for (unsigned g = 0; g < 3; ++g) {
                const gaddr l = kPm + 0xE5F0u + g * 0x990u * 8u;
                CHECK(b3host::load<std::int16_t>(l + 4u) == 0 && b3host::load<std::int16_t>(l + 8u + 4u) == 0);    // body 0 as it was
                CHECK(b3host::load<std::int16_t>(l + 16u + 4u) == 5 && b3host::load<std::int16_t>(l + 24u + 4u) == 5);   // body 1, now 5
            }
        b3host::bind(nullptr);
    }
}
// CrashTrafficBody of a cab whose trailer's body is gone (it crashed first: a wreck already): the generated function
// crashes the entry past the list's end in the trailer's place; the port row crashes nothing for it
TEST(a_cab_crashing_after_its_trailer_crashes_nothing_in_its_place) {
    for (int port = 0; port < 2; ++port) {
        RamBackend be;
        b3host::bind(&be);
        const gaddr cab = vehicle_at(7), trailer = vehicle_at(8), stale = 0x00B10000u;
        body(0, 3, false, cab);
        body(1, 0, false, stale);   // past the count: what the list's last move left there
        b3host::store<std::int32_t>(kPm + 0x1CB70u, 1);
        b3host::store<std::uint32_t>(cab + 0x110u, trailer);
        if (port) b3portdirect_001B41D0(hp(kPm), hp(body_at(0)), 0, 0, 1, 0, 1);
        else b3direct_001B41D0(hp(kPm), hp(body_at(0)), 0, 0, 1, 0, 1);
        CHECK(b3host::load<std::int8_t>(body_at(0)) == 4);                 // the cab crashed, both
        CHECK(b3host::load<std::int8_t>(body_at(1)) == (port ? 0 : 4));    // the entry past the end: today crashed
        b3host::bind(nullptr);
    }
}

// clockfix: CB3NetworkManager (at its own place, 0x01E32AE0: the host step's announce loop reads the global) starting a
// game, then one host step (no host player object: this copy is the host; every call answers 0). The host announces
// itself only when its last announce time (+0x329A4) is not after the clock and more than 12 frames before it; the
// announce writes the clock there
constexpr gaddr kNet = 0x01E32AE0u, kNetVt = 0x00A20000u, kClock = 0x004E2A14u;
std::uint16_t start_and_step(bool port, std::uint16_t clock, std::uint16_t later) {
    b3host::store<std::int32_t>(kNet + 0x28u, 1);                    // one player slot (no player in it)
    b3host::store<std::uint32_t>(kNet + 0x9B40u, kNetVt);
    for (unsigned k = 0; k < 64; ++k) b3host::store<std::uint32_t>(kNetVt + 4u * k, 0x00100000u + 0x10u * k);
    b3host::store<std::uint32_t>(kNet + 0xA264u, kNetVt);
    b3host::store<std::uint8_t>(kNet + 0x329B9u, 1);                 // the host id from GetHostPlayerID
    b3host::store<std::uint16_t>(kClock, clock);
    if (port) b3portdirect_0026DF70(hp(kNet)); else b3direct_0026DF70(hp(kNet));
    b3host::store<std::uint16_t>(kClock, static_cast<std::uint16_t>(clock + later));
    b3direct_0026FAA0(hp(kNet), 0);
    return b3host::load<std::uint16_t>(kNet + 0x329A4u);
}
// a game starting with the clock past 0xAAAA: the generated start leaves the announce time 0, which the step reads as a
// time to come -- no announce (until the clock wraps; the others take over as host after 672 frames); the port row's
// start takes the clock, and 20 frames on the host announces. Below 0xAAAA both announce at the same step
TEST(a_game_starting_with_the_clock_past_0xAAAA_has_its_host_announce) {
    for (int port = 0; port < 2; ++port) {
        RamBackend be;
        b3host::bind(&be);
        CHECK(start_and_step(port, 50000, 20) == (port ? 50020 : 0));
        CHECK(start_and_step(port, 65000, 20) == (port ? 65020 : 0));
        CHECK(start_and_step(port, 30000, 20) == 30020);
        CHECK(start_and_step(port, 100, 20) == 120);
        b3host::bind(nullptr);
    }
}
// the clock at 0xFFFF (read as 0 everywhere): the row's announce time 0; the start's other fields as the generated
TEST(a_game_starting_at_clock_0xFFFF_takes_0) {
    RamBackend be;
    b3host::bind(&be);
    b3host::store<std::int32_t>(kNet + 0x28u, 0);
    b3host::store<std::uint32_t>(kNet + 0x9B40u, kNetVt);
    for (unsigned k = 0; k < 64; ++k) b3host::store<std::uint32_t>(kNetVt + 4u * k, 0x00100000u + 0x10u * k);
    b3host::store<std::uint16_t>(kClock, 0xFFFFu);
    b3host::store<std::uint16_t>(kNet + 0x329A4u, 1234);
    b3host::store<std::uint16_t>(kNet + 0x329A6u, 1234);
    b3portdirect_0026DF70(hp(kNet));
    CHECK(b3host::load<std::uint16_t>(kNet + 0x329A4u) == 0);
    CHECK(b3host::load<std::uint16_t>(kNet + 0x329A6u) == 0);
    CHECK(b3host::load<std::uint8_t>(kNet + 0x329A8u) == 1);
    b3host::bind(nullptr);
}

// the duplicate filter (the player manager's ring of 10 (sender, type, sender's 16-bit stamp) at +0x324, its next slot
// +0x39C), for one (sender, type): the host (id 1), type 5
constexpr gaddr kPlm = 0x00C00000u, kMsg = 0x00C10000u;
int filter(bool port, std::uint16_t stamp) {
    b3host::store<std::uint8_t>(kMsg + 2u, 1);       // reliable
    b3host::store<std::int8_t>(kMsg + 3u, 5);
    b3host::store<std::int32_t>(kMsg + 4u, 1);
    b3host::store<std::uint16_t>(kMsg + 0xCu, stamp);
    return int(port ? b3portdirect_00235770(hp(kPlm), hp(kMsg)) : b3direct_00235770(hp(kPlm), hp(kMsg)));
}
void fresh_ring() {
    for (unsigned k = 0; k < 30; ++k) b3host::store<std::int32_t>(kPlm + 0x324u + 4u * k, -1);
    b3host::store<std::int32_t>(kPlm + 0x39Cu, 0);
}
// the generated filter's "older" (its inl1): b before a, wrap-aware within 0x5555
bool older(std::uint16_t a, std::uint16_t b) {
    if (a < 0x5555 && b > 0xAAAA) return true;
    if (b < 0x5555 && a > 0xAAAA) return false;
    return b < a;
}
// the same (sender, type) again `gap` frames on, by the sender's clock and this copy's alike, from several places of the
// clock: the generated filter drops it whenever its compare reads it as older (all of 0x5555 and past, some below:
// after its ack, so lost); the port row keeps every one -- up to 0x4000 as the generated (below 0x5555 the generated
// never drops a newer one), past it without the compare. The kept message takes the pair's own slot (no second one)
TEST(a_reliable_message_of_a_type_last_seen_minutes_ago_is_kept) {
    const unsigned gaps[] = {100u, 0x4001u, 0x5555u, 0xAAABu, 65535u};
    const unsigned starts[] = {0u, 1000u, 0x5554u, 0x8000u, 0xAAABu, 0xFF00u};
    int generated_drops = 0;
    for (int port = 0; port < 2; ++port)
        for (const unsigned gap : gaps)
            for (const unsigned at : starts) {
                RamBackend be;
                b3host::bind(&be);
                fresh_ring();
                const std::uint32_t clock = 0x00300000u + at;
                b3host::store<std::uint32_t>(kClock, clock);
                CHECK(filter(port, static_cast<std::uint16_t>(at)) == 0);
                b3host::store<std::uint32_t>(kClock, clock + gap);
                const std::uint16_t later = static_cast<std::uint16_t>(at + gap);
                const int dropped = filter(port, later);
                if (port) {
                    CHECK(dropped == 0);
                    CHECK(b3host::load<std::int32_t>(kPlm + 0x39Cu) == 1);                    // its own slot
                    CHECK(b3host::load<std::int32_t>(kPlm + 0x324u + 4u) == later);
                } else {
                    CHECK(dropped == (older(static_cast<std::uint16_t>(at), later) ? 1 : 0));
                    generated_drops += dropped;
                }
                b3host::bind(nullptr);
            }
    CHECK(generated_drops > 0);
}
// this copy's clock standing still (a load) while the sender's runs on 0x5000 frames: the VBlank count ages the entry
TEST(a_reliable_message_after_a_load_is_kept) {
    for (int port = 0; port < 2; ++port) {
        RamBackend be;
        b3host::bind(&be);
        fresh_ring();
        b3host::store<std::uint32_t>(kClock, 0x00500000u + 1000u);
        b3native::platform::g_test_vblank = 1000000u;
        CHECK(filter(port, 1000) == 0);
        b3native::platform::g_test_vblank += 0x5000u;          // the clock unchanged
        const int dropped = filter(port, static_cast<std::uint16_t>(1000u + 0xC000u));
        CHECK(dropped == (port ? 0 : 1));
        b3native::platform::g_test_vblank = 0;
        b3host::bind(nullptr);
    }
}
// a game left and another joined, two minutes on: its host is id 1 again, his clock low (8000 against the last game's
// 40000). The player list emptied (ClearAllPlayers) between them: the generated leaves the filter's ring, which reads
// 8000 as older and drops it; the port row clears the ring with the list, and the new host's message is kept (its
// resend still dropped). The filter is the port row's in both: its ages can't help, two minutes is well inside 0x4000
TEST(a_new_games_host_with_the_same_id_is_heard) {
    for (int port = 0; port < 2; ++port) {
        RamBackend be;
        b3host::bind(&be);
        fresh_ring();
        b3host::store<std::int32_t>(kPlm + 0x28u, 0);   // (no players to free: the list's own work is not the point)
        b3host::store<std::uint32_t>(kClock, 0x00600000u);
        CHECK(filter(true, 40000) == 0);
        b3host::store<std::uint32_t>(kClock, 0x00600000u + 7200u);
        if (port) b3portdirect_00236940(hp(kPlm)); else b3direct_00236940(hp(kPlm));
        CHECK(b3host::load<std::int32_t>(kPlm + 0x80u) == -1);   // (this player's id reset, both)
        CHECK(filter(true, 8000) == (port ? 0 : 1));
        CHECK(filter(true, 8000) == 1);                           // its resend: dropped, both
        b3host::bind(nullptr);
    }
}
// one player removed (func_002351F0, his id 0 here: every call answers 0): his entries go, another's stay
TEST(a_player_leaving_takes_his_filter_entries) {
    for (int port = 0; port < 2; ++port) {
        RamBackend be;
        b3host::bind(&be);
        fresh_ring();
        b3host::store<std::uint32_t>(kClock, 0x00700000u);
        b3host::store<std::uint8_t>(kMsg + 2u, 1);
        b3host::store<std::int8_t>(kMsg + 3u, 5);
        b3host::store<std::int32_t>(kMsg + 4u, 0);          // the leaving player, id 0
        b3host::store<std::uint16_t>(kMsg + 0xCu, 30000);
        b3portdirect_00235770(hp(kPlm), hp(kMsg));
        CHECK(filter(true, 30000) == 0);                     // the host's (id 1) first: its own entry
        const gaddr pl = 0x00C30000u;
        b3host::store<std::uint32_t>(pl, kNetVt);
        for (unsigned k = 0; k < 64; ++k) b3host::store<std::uint32_t>(kNetVt + 4u * k, 0x00100000u + 0x10u * k);
        b3host::store<std::uint32_t>(kPlm + 0x50u, pl);     // the list of players removed: him
        b3host::store<std::int32_t>(kPlm + 0x70u, 1);
        b3host::store<std::int32_t>(kPlm + 0x4Cu, 0);
        if (port) b3portdirect_002351F0(hp(kPlm)); else b3direct_002351F0(hp(kPlm));
        int left = 0, host = 0;
        for (unsigned i = 0; i < 10; ++i) {
            const std::int32_t id = b3host::load<std::int32_t>(kPlm + 0x324u + 12u * i);
            left += id == 0; host += id == 1;
        }
        CHECK(left == (port ? 0 : 1));
        CHECK(host == 1);
        b3host::bind(nullptr);
    }
}
// the host step mid-race: a joiner that heard no host announce for 200 ticks (a stall: past the game's 60 / 72) takes the
// host over in the generated step; the port row, while our link still holds the host, keeps its deadline at the clock and
// takes nothing -- and once the link says the host is gone, takes it over as the game does. A host's own copy given a
// later joiner's claim: the generated takes it (inl2: any player after the host), the row not while its link holds
void host_step_world(RamBackend& be, std::uint32_t clock) {
    b3host::store<std::int32_t>(kNet + 0x28u, 1);
    b3host::store<std::uint32_t>(kNet + 0xA264u, kNetVt);
    for (unsigned k = 0; k < 64; ++k) b3host::store<std::uint32_t>(kNetVt + 4u * k, 0x00100000u + 0x10u * k);
    b3host::store<std::uint8_t>(kNet + 0x329B9u, 1);
    for (unsigned k = 0; k < 8; ++k) b3host::store<std::int32_t>(kNet + 0x32980u + 4u * k, -1);
    b3host::store<std::int32_t>(kNet + 0x32980u, 0);        // the join order: the host (id 0 here: every call answers 0), then 3
    b3host::store<std::int32_t>(kNet + 0x32984u, 3);
    b3host::store<std::uint32_t>(kClock, clock);
    b3host::store<std::uint16_t>(kNet + 0x329A6u, static_cast<std::uint16_t>(clock));   // (a host announce heard just now)
    b3host::store<std::uint8_t>(kNet + 0x329A8u, 0);
    (void)be;
}
bool host_changed(const RamBackend& be) { return std::find(be.called.begin(), be.called.end(), 0x002351E0u) != be.called.end(); }
TEST(a_joiner_with_its_link_to_the_host_takes_no_host_in_a_stall) {
    for (int port = 0; port < 2; ++port)
        for (int held = 0; held < 2; ++held) {
            RamBackend be;
            b3host::bind(&be);
            host_step_world(be, 0x00030000u + 1000u);
            be.player_by_id = 0x00C20000u;                   // a joiner: the host is another player
            b3native::platform::g_test_link_holds_host = held != 0;
            b3host::store<std::uint32_t>(kClock, 0x00030000u + 1200u);   // 200 ticks, no host announce
            if (port) b3portdirect_0026FAA0(hp(kNet), 0); else b3direct_0026FAA0(hp(kNet), 0);
            CHECK(host_changed(be) == !(port && held));      // (the generated always; the row only with the host gone)
            if (port && held) CHECK(b3host::load<std::uint16_t>(kNet + 0x329A6u) == 1200u);   // (its deadline at the clock)
            b3native::platform::g_test_link_holds_host = false;
            b3host::bind(nullptr);
        }
}
// (every copy whose link still holds the host: the host's own, and a joiner who hears it fine -- Max, when only Ann has
//  the gap -- refuses another player's claim; taken once that copy's link says the host is gone)
TEST(the_host_keeps_the_host_against_a_claim_while_its_link_holds) {
    for (int port = 0; port < 2; ++port)
        for (int held = 0; held < 2; ++held)
            for (int joiner = 0; joiner < 2; ++joiner) {
            RamBackend be;
            b3host::bind(&be);
            host_step_world(be, 0x00040000u + 500u);
            be.player_by_id = joiner ? 0x00C20000u : 0;      // this copy the host, or a joiner (the host another player)
            be.player_at = 0x00C30000u;                      // one player in the list, who claims the host (id 3)
            be.claim_id = 3;
            b3native::platform::g_test_link_holds_host = held != 0;
            if (port) b3portdirect_0026FAA0(hp(kNet), 0); else b3direct_0026FAA0(hp(kNet), 0);
            CHECK(host_changed(be) == !(port && held));
            b3native::platform::g_test_link_holds_host = false;
            b3host::bind(nullptr);
        }
}

// a copy whose host id moved (a flip before, an unsure moment) while our link holds the host: back to the link's host --
// the host id at the first step the link held in this game (a step with the host id -1, between games, starts it again)
TEST(a_copy_with_another_host_id_while_the_link_holds_goes_back_to_the_link_host) {
    RamBackend be;
    b3host::bind(&be);
    host_step_world(be, 0x00050000u + 100u);
    be.player_by_id = 0x00C20000u;
    b3native::platform::g_test_link_holds_host = true;
    be.host_id = -1;
    b3portdirect_0026FAA0(hp(kNet), 0);   // (between games: the link's host forgotten)
    be.host_id = 1;
    b3portdirect_0026FAA0(hp(kNet), 0);   // (the game's host 1: the link's host)
    CHECK(be.host_set_to == -9);
    be.host_id = 3;                       // (a flip to Ann)
    b3portdirect_0026FAA0(hp(kNet), 0);
    CHECK(be.host_set_to == 1);           // (back to 1)
    b3native::platform::g_test_link_holds_host = false;
    be.host_id = -1;
    b3portdirect_0026FAA0(hp(kNet), 0);   // (and forgotten again for the tests after)
    b3host::bind(nullptr);
}
// three players, the host really gone: Ann's link says so first and she claims (her announce, every 13 ticks); Max's link
// still holds Ben -- he refuses; once his link says the host is gone too, Ann's repeated announce is taken
TEST(the_second_survivor_takes_the_claim_once_its_own_link_says_the_host_is_gone) {
    RamBackend be;
    b3host::bind(&be);
    host_step_world(be, 0x00060000u + 100u);
    be.player_by_id = 0x00C20000u;        // Max: a joiner
    be.player_at = 0x00C30000u;           // Ann in his list, announcing herself (id 3)
    be.claim_id = 3;
    b3native::platform::g_test_link_holds_host = true;
    b3portdirect_0026FAA0(hp(kNet), 0);
    CHECK(!host_changed(be));
    b3native::platform::g_test_link_holds_host = false;   // (Max's link: Ben gone)
    b3portdirect_0026FAA0(hp(kNet), 0);   // (Ann's next announce)
    CHECK(host_changed(be) && be.host_set_to == 3);
    b3host::bind(nullptr);
}

// after the link's host is gone (6b): a joiner holds the game's new host while it hears him -- a datagram of his opened
// since he became its host, within 10 s -- no takeover in a 200-tick gap, another's claim refused; nothing heard since
// (an older datagram does not count): the game's own takeover. A copy that is itself the host keeps retail's rule: a
// later joiner's claim taken, so two survivors who both named themselves settle on one
TEST(a_joiner_holds_the_new_host_it_hears_after_the_link_host_is_gone) {
    for (int heard = 0; heard < 2; ++heard) {
        RamBackend be;
        b3host::bind(&be);
        host_step_world(be, 0x00070000u + 100u);
        be.player_by_id = 0x00C20000u;                       // Max: a joiner, the host Ann (another player)
        b3host::store<std::uint32_t>(0x00C20000u + 0x24u, 0xC0A8000Cu);   // (her game address)
        b3native::platform::g_test_host_gone = true;         // (the link's host, Ben, gone)
        be.host_id = 3;
        b3native::platform::g_test_clock_ms = 200000;
        b3portdirect_0026FAA0(hp(kNet), 0);                  // (Ann his host from now: heard counts from here)
        b3native::platform::g_test_clock_ms = 200500;
        b3native::platform::g_test_heard_at = heard ? 200400 : 199000;   // (heard: 100 ms ago; else only before she became host)
        b3host::store<std::uint32_t>(kClock, 0x00070000u + 300u);         // 200 ticks without her announce
        b3portdirect_0026FAA0(hp(kNet), 0);
        CHECK(host_changed(be) == !heard);
        b3native::platform::g_test_host_gone = false;
        b3native::platform::g_test_heard_at = 0;
        be.host_id = -1;
        b3portdirect_0026FAA0(hp(kNet), 0);   // (forgotten for the tests after)
        b3host::bind(nullptr);
    }
}
TEST(a_survivor_that_is_itself_the_host_still_settles_by_the_join_order) {
    RamBackend be;
    b3host::bind(&be);
    host_step_world(be, 0x00080000u + 100u);
    be.player_by_id = 0;                                     // this copy the host (it named itself)
    be.player_at = 0x00C30000u;                              // the other survivor, later in the join order, named itself too
    be.claim_id = 3;
    b3native::platform::g_test_host_gone = true;
    b3native::platform::g_test_heard_at = 100;
    b3portdirect_0026FAA0(hp(kNet), 0);
    CHECK(host_changed(be) && be.host_set_to == 3);          // (retail's rule: the later one's claim taken)
    b3native::platform::g_test_host_gone = false;
    b3native::platform::g_test_heard_at = 0;
    b3host::bind(nullptr);
}

// a true duplicate (the same stamp, seconds later) and an older one arriving late (seconds): dropped by both
TEST(a_resend_and_a_late_older_message_are_still_dropped) {
    for (int port = 0; port < 2; ++port)
        for (const unsigned at : {0u, 0x5554u, 0xFFF0u}) {
            RamBackend be;
            b3host::bind(&be);
            fresh_ring();
            const std::uint32_t clock = 0x00400000u + at;
            b3host::store<std::uint32_t>(kClock, clock);
            CHECK(filter(port, static_cast<std::uint16_t>(at)) == 0);
            b3host::store<std::uint32_t>(kClock, clock + 20u);
            CHECK(filter(port, static_cast<std::uint16_t>(at + 20u)) == 0);   // the next one, 20 frames on: kept
            b3host::store<std::uint32_t>(kClock, clock + 200u);
            CHECK(filter(port, static_cast<std::uint16_t>(at + 20u)) == 1);   // its resend, seconds on: dropped
            CHECK(filter(port, static_cast<std::uint16_t>(at + 10u)) == 1);   // an older one, late: dropped
            b3host::bind(nullptr);
        }
}

// the host step for a copy that becomes host late: its last announce time from the game's start (1000), then 0x5000
// frames as a joiner (a host player object there), then this copy the host at clock 50000 (49000 on: past 0xAAAA). The
// generated step keeps 1000 and reads it as a time to come: no announce; the port row moved it to the clock while a
// joiner, and the new host announces
TEST(a_copy_becoming_host_late_announces) {
    for (int port = 0; port < 2; ++port) {
        RamBackend be;
        b3host::bind(&be);
        b3host::store<std::int32_t>(kNet + 0x28u, 1);
        b3host::store<std::uint32_t>(kNet + 0xA264u, kNetVt);
        for (unsigned k = 0; k < 64; ++k) b3host::store<std::uint32_t>(kNetVt + 4u * k, 0x00100000u + 0x10u * k);
        b3host::store<std::uint8_t>(kNet + 0x329B9u, 1);
        for (unsigned k = 0; k < 8; ++k) b3host::store<std::int32_t>(kNet + 0x32980u + 4u * k, -1);
        const auto step = [&](std::uint32_t clock) {
            b3host::store<std::uint32_t>(kClock, clock);
            if (port) b3portdirect_0026FAA0(hp(kNet), 0); else b3direct_0026FAA0(hp(kNet), 0);
        };
        be.player_by_id = 0x00C20000u;                       // a joiner: the host is another player
        b3host::store<std::uint16_t>(kNet + 0x329A4u, 1000);
        b3host::store<std::uint16_t>(kNet + 0x329A6u, 0);
        step(0x00020000u + 1000u);
        step(0x00020000u + 1000u + 0x4001u);
        CHECK(b3host::load<std::uint16_t>(kNet + 0x329A4u) == (port ? 1000u + 0x4001u : 1000u));
        be.player_by_id = 0;                                 // this copy the host now
        step(0x00020000u + 50000u);
        CHECK(b3host::load<std::uint16_t>(kNet + 0x329A4u) == (port ? 50000u : 1000u));
        b3host::bind(nullptr);
    }
}

// Not here (each needs a race's worth of state; their guard line is the only change, checked by the review and by
// make port-row-check): CB3StopJunction::Update 0x2B61E0 (a stop junction with its params and cars),
// CB3TrafficValve::UpdateGeneration 0x267800 / FillLaneSection 0x266AE0 (a valve, its lanes and the traffic system),
// the World Tour map func_003AD3E0 (a 2D scene and its markers), CB3CrashCameraDirector::UpdateCrashMode 0x356700 (the
// camera rig and the crash analyser). The compare mode (B3NATIVE_LANE_COMPARE=1, tools/native/lane_compare.h) counts
// their calls in the golden modes' races: all five are reached there.

}  // namespace

TEST_MAIN("aicrash3: port rows on their null cases (src/native/port_rows/)")
