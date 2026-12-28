// test_online_rv.cpp -- src/native/online_rv.h: the host's probes back to joiners found by a rendezvous walk
// (an endpoint probed once per game, a joiner coming back later never let through the host's router).
#include "online_rv.h"
#include "test.h"

namespace rv = b3native::online::rv;
using b3native::online::Addr;

namespace {
Addr joiner(int n) { return Addr::v4(0x0A000000u + static_cast<std::uint32_t>(n), 47100); }
void spend(std::vector<rv::Probe>& v, std::uint64_t& now) {   // every probe due sent, 2 a second
    std::uint64_t last_any = 0;
    for (int i = 0; i < 200; ++i, now += 100)
        if (rv::Probe* p = rv::due(v, now, last_any)) { rv::sent(*p, now); last_any = now; }
}
}  // namespace

TEST(a_new_joiner_is_probed_three_times) {
    std::vector<rv::Probe> v;
    std::uint64_t now = 1000;
    CHECK(rv::note(v, joiner(1), now) == rv::Noted::kNew);
    int sent = 0;
    std::uint64_t last_any = 0;
    for (int i = 0; i < 100; ++i, now += 100)
        if (rv::Probe* p = rv::due(v, now, last_any)) { rv::sent(*p, now); last_any = now; ++sent; }
    CHECK(sent == 3);
}

TEST(the_same_joiner_reported_again_soon_is_not_probed_again) {
    std::vector<rv::Probe> v;
    std::uint64_t now = 1000;
    rv::note(v, joiner(1), now);
    spend(v, now);
    CHECK(rv::note(v, joiner(1), now + 1000) == rv::Noted::kNone);   // (its last probe a moment ago)
}

TEST(a_joiner_back_after_its_probes_expired_is_probed_again) {
    std::vector<rv::Probe> v;
    std::uint64_t now = 1000;
    rv::note(v, joiner(1), now);
    spend(v, now);
    now += rv::kAgainMs + 1;   // (minutes later: the router's opening toward it has expired)
    CHECK(rv::note(v, joiner(1), now) == rv::Noted::kAgain);
    int sent = 0;
    std::uint64_t last_any = 0;
    for (int i = 0; i < 100; ++i, now += 100)
        if (rv::Probe* p = rv::due(v, now, last_any)) { rv::sent(*p, now); last_any = now; ++sent; }
    CHECK(sent == 3);
}

TEST(a_full_list_makes_room_with_its_oldest_spent_entry) {
    std::vector<rv::Probe> v;
    std::uint64_t now = 1000;
    for (int i = 0; i < static_cast<int>(rv::kMax); ++i) rv::note(v, joiner(i), now);
    CHECK(rv::note(v, joiner(99), now) == rv::Noted::kNone);   // (none spent yet: no room)
    spend(v, now);
    CHECK(rv::note(v, joiner(99), now) == rv::Noted::kNew);    // (spent ones no longer hold the 16)
    CHECK(v.size() == rv::kMax);
}

TEST(two_probes_a_second_at_most) {
    std::vector<rv::Probe> v;
    std::uint64_t now = 1000;
    for (int i = 0; i < 4; ++i) rv::note(v, joiner(i), now);
    int sent = 0;
    std::uint64_t last_any = 0;
    for (std::uint64_t t = now; t < now + 1000; t += 10)
        if (rv::Probe* p = rv::due(v, t, last_any)) { rv::sent(*p, t); last_any = t; ++sent; }
    CHECK(sent <= 2);
}

TEST_MAIN("src/native/online_rv.h")
