// test_online_retry.cpp -- src/native/online_retry.h: the timers on a network that
// fails and comes back, on a fake clock -- fails n times then works, never works (the spacing grows, no storm), works at
// once (no extra tries).
#include "online_retry.h"
#include "test.h"

namespace rt = b3native::online::retry;

namespace {
// a step tried whenever it is due, failing `fails` times then working (fails < 0: never), over `ms`: the tries made
int run(rt::Backoff& b, int fails, std::uint64_t ms, std::uint64_t* last_gap = nullptr, bool* worked = nullptr) {
    std::uint64_t now = 0, next = 0, prev = 0;
    int tries = 0;
    bool ok = false;
    for (; now <= ms && !ok; now += 100) {
        if (now < next) continue;
        ++tries;
        if (last_gap && tries > 1) *last_gap = now - prev;
        prev = now;
        if (fails >= 0 && tries > fails) { b.worked(); ok = true; break; }
        next = b.failed(now);
    }
    if (worked) *worked = ok;
    return tries;
}
}  // namespace

TEST(backoff_works_at_once_no_extra_try) {
    rt::Backoff b;
    bool ok = false;
    CHECK(run(b, 0, 600000, nullptr, &ok) == 1 && ok);
    CHECK(b.misses == 0);
}

TEST(backoff_fails_three_times_then_works) {
    rt::Backoff b;
    bool ok = false;
    const int tries = run(b, 3, 600000, nullptr, &ok);
    CHECK(ok && tries == 4);   // (5 s, 10 s, 20 s after the failures: the 4th try within 35 s)
    CHECK(b.misses == 0);
}

TEST(backoff_never_works_spacing_grows_to_its_cap) {
    rt::Backoff b;
    std::uint64_t gap = 0;
    const int tries = run(b, -1, 3600000, &gap);   // (an hour of a dead network)
    CHECK(gap == b.cap);                           // (one try every 2 min at the end)
    CHECK(tries < 40);                             // (5, 10, 20, 40, 80, then 120 s each: ~33 in the hour, not a storm)
}

TEST(backoff_resets_after_a_success) {
    rt::Backoff b;
    std::uint64_t t = 0;
    for (int i = 0; i < 5; ++i) t = b.failed(t);
    b.worked();
    CHECK(b.failed(1000) == 1000 + b.base);
}

TEST(repeat_sends_five_times_a_second_apart_then_stops) {
    rt::Repeat r;
    int sent = 0;
    std::uint64_t last = 0, min_gap = ~0ull;
    for (std::uint64_t now = 0; now < 60000; now += 50)
        if (r.due(now)) { if (sent) min_gap = now - last < min_gap ? now - last : min_gap; last = now; r.did(now); ++sent; }
    CHECK(sent == 5 && r.over());
    CHECK(min_gap >= 1000);
}

TEST(first_address_reopens_only_an_open_link_with_nobody_joined) {
    CHECK(!rt::reopen_on_first_address(false, false));   // (ONLINE picked from the menu: the link opens there itself)
    CHECK(rt::reopen_on_first_address(true, false));     // (bound to the loopback, nobody joined: reopened)
    CHECK(!rt::reopen_on_first_address(true, true));     // (players joined over the loopback: kept)
}

TEST(owed_withdraw_sent_once_the_announce_lands_spaced) {
    rt::OwedWithdraw w;
    w.arm();
    CHECK(w.due(0));                        // (the platform waits for the request first: due only once it is back)
    w.request_back(true, 5000);
    CHECK(!w.due(5000 + 10000));            // (not within the list's 10 s)
    CHECK(w.due(5000 + rt::OwedWithdraw::kSpacing));
    w.answered(true, 0);
    CHECK(!w.owed);
}

TEST(owed_withdraw_none_when_the_announce_failed_or_a_new_one_went) {
    rt::OwedWithdraw w;
    w.arm();
    w.request_back(false, 1000);            // (refused: nothing listed)
    CHECK(!w.owed);
    w.arm();
    w.request_back(true, 1000);
    w.cancel();                             // (ONLINE again, a new announce: its entry replaces the old)
    CHECK(!w.due(100000));
}

TEST(owed_withdraw_refused_again_at_its_time_then_given_up) {
    rt::OwedWithdraw w;
    w.arm();
    w.request_back(true, 0);
    int sends = 0;
    for (std::uint64_t now = 0; now < 600000; now += 100)
        if (w.due(now)) { ++sends; w.answered(false, now + 10000); }
    CHECK(sends == rt::OwedWithdraw::kTries);
    CHECK(!w.owed);
}


// item 8a: this player's id to a friend -- sent until acknowledged, at most rep.times; a drop (not its friend yet)
// re-armed by the friend's own id; once acknowledged never again
TEST(presence_share_is_sent_until_acknowledged) {
    rt::PresenceShare p;
    std::uint64_t now = 0;
    unsigned sends = 0;
    for (; now < 300000; now += 1000)
        if (p.due(now)) { p.sent(now); ++sends; }
    CHECK(sends == 12 && p.given_up());   // (never acknowledged: 12 sends, 5 s apart, then given up)
    p.their_id_came();   // (the friend's own id came: it is our friend now)
    CHECK(!p.given_up() && p.due(now));
    p.sent(now);
    p.ack();
    CHECK(!p.due(now + 60000) && !p.given_up());
    p.their_id_came();   // (acknowledged: never re-armed)
    CHECK(!p.due(now + 120000));
}

TEST_MAIN("src/native/online_retry.h")
