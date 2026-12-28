// FRIENDS open: its offline friends looked up again, one at a time (src/native/online_friends_look.h)
#include "test.h"
#include "online_friends_look.h"

using b3native::online::LookAgain;
using b3native::online::next_look_again;

TEST(a_friend_not_met_or_online_is_never_looked_up_again) {
    const std::vector<LookAgain> f = {{false, 0, 0}, {true, 2, 0}, {true, 4, 0}};
    CHECK(next_look_again(f, 100000, 30000) == -1);
}

TEST(an_offline_friend_is_looked_up_again_after_the_gap_only) {
    std::vector<LookAgain> f = {{true, 1, 90000}};
    CHECK(next_look_again(f, 100000, 30000) == -1);   // (10 s ago)
    CHECK(next_look_again(f, 120000, 30000) == 0);    // (30 s ago)
}

TEST(the_one_looked_up_longest_ago_comes_first_and_one_at_a_time) {
    std::vector<LookAgain> f = {{true, 1, 50000}, {true, 0, 0}, {true, 1, 20000}};
    CHECK(next_look_again(f, 100000, 30000) == 1);    // (never looked up: first)
    f[1].looked = 100000;
    CHECK(next_look_again(f, 100000, 30000) == 2);    // (then the oldest look)
    f[2].looked = 100000;
    CHECK(next_look_again(f, 100000, 30000) == 0);
    f[0].looked = 100000;
    CHECK(next_look_again(f, 100000, 30000) == -1);   // (each once: no storm)
}
using b3native::online::still_looking;

TEST(checking_ends_when_no_lookup_is_coming) {
    CHECK(still_looking(false, false, false, 5000, 0));     // (the list's first 20 s)
    CHECK(!still_looking(false, true, false, 30000, 0));    // (queued, but no DHT node: it never runs -- offline)
    CHECK(still_looking(false, true, true, 30000, 0));      // (queued with a node: its turn comes)
    CHECK(still_looking(true, false, false, 30000, 0));     // (being looked up now)
    CHECK(!still_looking(false, false, true, 30000, 0));    // (none coming)
}

TEST_MAIN("src/native/online_friends_look.h")
