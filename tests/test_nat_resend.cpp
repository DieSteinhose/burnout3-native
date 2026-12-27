// test_nat_resend.cpp -- tools/native/nat_resend.h's plan (find M): the NAT rows sent again once a second while the ROOM
// runs UpdateNATData (not at a ROOM's first call: the game's own send comes then), a player's missing rows said once past
// 2 s, and the checks' drop of the first message 9 of each ROOM.
#define B3NATIVE_NAT_RESEND_PURE
#include "nat_resend.h"
#include "test.h"

using b3native::nat_resend::Plan;

TEST(sent_again_once_a_second_while_the_room_runs) {
    Plan p;
    CHECK(!p.frame(1000));   // (a ROOM's first call: the game's own send)
    int again = 0;
    for (unsigned long long v = 1001; v <= 1000 + 5 * Plan::kEvery; ++v) again += p.frame(v) ? 1 : 0;
    CHECK(again == 5);
    CHECK(!p.frame(1000 + 5 * Plan::kEvery + 1));
}

TEST(a_pause_in_the_calls_is_a_new_room) {
    Plan p;
    for (unsigned long long v = 100; v < 100 + 2 * Plan::kEvery; ++v) (void)p.frame(v);
    // (the race: no UpdateNATData; then the rematch's ROOM)
    const unsigned long long room2 = 100 + 2 * Plan::kEvery + 5000;
    CHECK(!p.frame(room2));
    bool any = false;
    for (unsigned long long v = room2 + 1; v < room2 + Plan::kEvery; ++v) any = any || p.frame(v);
    CHECK(!any);   // (the first send again a whole second after the new ROOM's first call)
    CHECK(p.frame(room2 + Plan::kEvery));
}

TEST(sent_again_at_once_when_a_launch_begins) {
    Plan p;
    CHECK(!p.frame(100));
    for (unsigned long long v = 101; v <= 110; ++v) CHECK(!p.frame(v));
    CHECK(p.frame(111, true));    // (the Start taken: at once, not a second later)
    int again = 0;
    for (unsigned long long v = 112; v < 111 + Plan::kEvery; ++v) again += p.frame(v, true) ? 1 : 0;
    CHECK(again == 0);            // (once per launch)
    CHECK(p.frame(111 + Plan::kEvery, true));   // (the second's repeat goes on in the launch)
    CHECK(!p.frame(112 + Plan::kEvery, false));
    CHECK(p.frame(113 + Plan::kEvery, true));   // (a launch again)
}

TEST(missing_rows_said_once_past_two_seconds) {
    Plan p;
    (void)p.frame(0);
    CHECK(!p.missing(7, false, 10));
    CHECK(!p.missing(7, false, 10 + Plan::kMissingSay));
    CHECK(p.missing(7, false, 11 + Plan::kMissingSay));
    CHECK(p.missing_since(7) == 10);
    CHECK(!p.missing(7, false, 500));   // (once)
    CHECK(!p.missing(7, true, 501));    // (there now: forgotten)
    CHECK(!p.missing(7, false, 502));
    CHECK(p.missing(7, false, 503 + Plan::kMissingSay));   // (missing again: said again)
}

TEST(missing_clocks_start_again_in_a_new_room) {
    Plan p;
    (void)p.frame(0);
    CHECK(!p.missing(7, false, 5));
    (void)p.frame(5000);   // (a new ROOM)
    CHECK(!p.missing(7, false, 5001));
    CHECK(!p.missing(7, false, 5001 + Plan::kMissingSay));
    CHECK(p.missing(7, false, 5002 + Plan::kMissingSay));
}

TEST(the_test_drop_takes_the_first_message_of_each_room_on_its_side) {
    Plan p;
    CHECK(!p.drop_now(false, 10));   // (the other side: never)
    CHECK(p.drop_now(true, 10));     // (before the ROOM's first UpdateNATData: this ROOM's first)
    CHECK(!p.drop_now(true, 70));    // (more before the first call: the same ROOM)
    CHECK(!p.drop_now(true, 130));
    for (unsigned long long v = 200; v < 260; ++v) (void)p.frame(v);
    CHECK(!p.drop_now(true, 260));   // (in the ROOM: still the same one)
    // (the race: no calls; the rematch's message comes before its ROOM's first call, then more)
    CHECK(p.drop_now(true, 5000));
    CHECK(!p.drop_now(true, 5060));
    for (unsigned long long v = 5100; v < 5160; ++v) (void)p.frame(v);
    CHECK(!p.drop_now(true, 5160));
    // (another ROOM whose first message comes after its first call)
    for (unsigned long long v = 9000; v < 9010; ++v) (void)p.frame(v);
    CHECK(p.drop_now(true, 9010));
    CHECK(!p.drop_now(true, 9011));
}
TEST_MAIN("nat_resend: the NAT rows sent again while the ROOM is up (find M)")
