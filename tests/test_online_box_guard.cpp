// test_online_box_guard.cpp -- repl-box (tools/native/online_box_guard.h): the message box table covers every box the
// game can raise in its online section that needs an answer [the retail asm's 283 call sites of CB3MessageBox::Prepare,
// CB3ErrorPage's callers and CB3NetworkManager's three error-string switches: 165 ids], an id at most once, and each
// entry's words exist in every language. The ids below are the inventory's (no game text here).
#include "online_box_guard.h"
#include "b3host/null_backend.h"
#include "test.h"

#include <set>

// (the guard's log line reads the VBlank: platform.cpp is not linked here -- GCC drops the call, clang keeps it; tidy160,
// the macOS test list)
namespace {
std::uint64_t g_vblank = 0;   // (the answer's frame: set by the tests below)
}
namespace b3native::platform {
std::uint64_t vblank_count() { return g_vblank; }
}

namespace {
// the inventory's ids a box with an answer (OK, YES / NO) can carry, the race's pause boxes left out (a race's boxes stay
// the game's: §9.3)
constexpr std::uint16_t kAnswered[] = {
    26, 28, 33, 34, 36, 37, 38, 40, 41, 42, 44, 45, 46, 48, 49, 50, 52, 53, 54, 56, 57, 59, 60, 65, 66, 67, 77, 83, 84, 89, 99, 100,
    103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 116, 117, 121, 122, 125, 182, 207, 208, 949, 950, 953, 962, 972, 986, 1001,
    1002, 1003, 1004, 1005, 1006, 1058, 1059, 1060, 1061, 1064, 1077, 1080, 1106, 1107, 1109, 1110, 1111, 1115, 1117, 1118, 1119, 1120,
    1121, 1124, 1125, 1126, 1127, 1128, 1129, 1130, 1131, 1135, 1136, 1137, 1138, 1139, 1144, 1145, 1152, 1164, 1165, 1167, 1168, 1169,
    1170, 1174, 1175, 1176, 1179, 1180, 1181, 1182, 1189, 1192, 1195, 1196, 1206, 1262, 1263, 2535, 2868, 2870, 2876, 2877, 3136, 3138,
    3139, 3250, 3445, 3691, 3997};
// progress notes (types 0 / 1 / 3 only): never shown, nothing to answer
constexpr std::uint16_t kNotes[] = {25, 27, 35, 39, 43, 47, 51, 55, 58, 64, 79, 80, 120, 130, 171, 175, 181, 190, 774, 946, 947, 951, 952,
                                    1063, 1261, 2462, 3137, 3155};
constexpr std::uint16_t kRace[] = {310, 311, 312, 313, 326, 337, 1371, 2265};
}  // namespace

using b3native::OnlineBoxGuard;

TEST(every_answered_box_is_mapped) {
    int missing = 0;
    for (std::uint16_t id : kAnswered)
        if (!OnlineBoxGuard::find(id)) { std::printf("  unmapped: %u\n", id); ++missing; }
    CHECK(missing == 0);
    CHECK(sizeof kAnswered / sizeof kAnswered[0] + sizeof kNotes / sizeof kNotes[0] + sizeof kRace / sizeof kRace[0] == 165);
}

TEST(an_id_at_most_once_and_no_race_box) {
    std::set<std::uint16_t> seen;
    for (const auto& e : OnlineBoxGuard::map()) {
        CHECK(seen.insert(e.id).second);
        for (std::uint16_t r : kRace) CHECK(e.id != r);
    }
}

TEST(results_wait_box_not_mapped) {
    // menus' RESULTS: the wait box is the guard's own case (held hidden, its CANCEL given by menus), never a mapped box
    CHECK(b3native::OnlineBoxGuard::kResultsWait == 774 && b3native::OnlineBoxGuard::find(774) == nullptr);
    CHECK(!b3native::OnlineBoxGuard::results_waiting() && !b3native::OnlineBoxGuard::answer_results_wait(0));   // (no guard)
}

TEST(the_words_exist) {
    for (const auto& e : OnlineBoxGuard::map())
        for (const char* l : {"", "FR", "GE", "IT", "SP", "DU", "SW"}) CHECK(*b3native::online_texts::online_text(e.text, l) != 0);
    // the leave ones: the connection or the game gone (the EA server timeout of live 6c among them)
    CHECK(OnlineBoxGuard::find(2868) && OnlineBoxGuard::find(2868)->kind == OnlineBoxGuard::kLeaveYes);   // (YES through the game: online_ui's cleanup)
    CHECK(OnlineBoxGuard::find(1124) && OnlineBoxGuard::find(1124)->kind == OnlineBoxGuard::kLeave);
    CHECK(OnlineBoxGuard::progress(0) && OnlineBoxGuard::progress(1) && OnlineBoxGuard::progress(3) && !OnlineBoxGuard::progress(2));
    CHECK(OnlineBoxGuard::two_choices(7) && !OnlineBoxGuard::two_choices(2));
}

// (2026-12-23) a page asks its box twice in a frame -- the race results page's state 2 tests "== 5" (NO), then "== 4"
// (YES): the answer stands for every call of the VBlank it is given in; the next VBlank, the game's own box answers
namespace b3native {
struct OnlineBoxGuardTest {
    static void run() {
    b3host::NullBackend be;   // (the guard reads guest memory on its way: a backend bound)
    b3host::BackendScope scope(be);
    OnlineBoxGuard g;
    OnlineBoxGuard::instance() = &g;
    g.update_ = [](const b3host::CallArgs&, b3host::CallResult& r) { r = b3host::CallResult{}; r.v0.w[0] = 15; };   // (the hidden box: nothing)
    b3host::CallArgs a{};
    a.gpr[0].w[0] = OnlineBoxGuard::kBox;
    b3host::CallResult r{};
    const auto ask = [&] { r = b3host::CallResult{}; OnlineBoxGuard::update(a, r); return r.v0.w[0]; };
    g_vblank = 100;
    g.held_ = true;
    g.held_type_ = 7;
    g.held_id_ = 313;
    CHECK(ask() == 15u);   // (not answered yet: nothing)
    g.answered_ = true;
    g.code_ = 4;           // (YES)
    CHECK(ask() == 4u && ask() == 4u && ask() == 4u);   // (the test for NO, then the test for YES: both see it)
    g_vblank = 101;
    CHECK(ask() == 15u);   // (the next frame: the game's own box)
    g_vblank = 200;        // (a page that releases or prepares the box within the frame: the answer no longer stands)
    g.held_ = g.answered_ = true;
    g.code_ = 5;
    CHECK(ask() == 5u);
    g.given_ = false;      // (what release() and prepare() do)
    CHECK(ask() == 15u);
    g_vblank = 300;        // (the results wait's CANCEL: the same)
    g.waiting_ = g.wait_answered_ = true;
    g.wait_code_ = 1;
    CHECK(ask() == 1u && ask() == 1u);
    g_vblank = 301;
    CHECK(ask() == 15u);
    OnlineBoxGuard::instance() = nullptr;
    }
};
}  // namespace b3native
TEST(an_answer_stands_for_every_call_of_its_frame) { b3native::OnlineBoxGuardTest::run(); }

TEST_MAIN("the online message box guard (online_box_guard.h)")
