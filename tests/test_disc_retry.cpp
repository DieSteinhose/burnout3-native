// readbackoff: src/native/disc_retry.h -- a read that fails for a moment waits and tries again (10 ms doubling, ~2 s in all)
// and gives the same bytes; any other error stops after the 8 tries at once, as before; short reads go on from where they
// stopped. The failures and the waits are scripted (no disc, no clock).
#include "test.h"

#include "disc_retry.h"

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

using namespace b3native::platform::disc;

namespace {
struct Script {
    std::vector<std::uint8_t> src;
    std::deque<std::int64_t> plan;   // per read: >0 at most that many bytes, 0 nothing, -1 a failure with `err`
    int err = ENOMEM;
    int reads = 0;
    std::vector<std::uint32_t> sleeps;
    ReadOutcome run(std::vector<std::uint8_t>& out, std::uint64_t at = 0) {
        return read_retrying(
            [this](std::uint64_t off, void* d, std::size_t k) -> std::int64_t {
                ++reads;
                std::int64_t p = plan.empty() ? static_cast<std::int64_t>(k) : plan.front();
                if (!plan.empty()) plan.pop_front();
                if (p < 0) return -1;
                const std::size_t m = std::min<std::size_t>(k, static_cast<std::size_t>(p));
                std::memcpy(d, src.data() + off, m);
                return static_cast<std::int64_t>(m);
            },
            [this] { return err; }, [this](std::uint32_t ms) { sleeps.push_back(ms); }, at, out.data(), out.size());
    }
};
std::vector<std::uint8_t> bytes(std::size_t n) {
    std::vector<std::uint8_t> v(n);
    for (std::size_t i = 0; i < n; ++i) v[i] = static_cast<std::uint8_t>(i * 7 + 3);
    return v;
}
}  // namespace

TEST(enomem_for_a_moment) {
    Script s;
    s.src = bytes(65536);
    for (int i = 0; i < 12; ++i) s.plan.push_back(-1);   // (8 at once, then 4 after waits)
    std::vector<std::uint8_t> out(65536);
    const ReadOutcome o = s.run(out);
    CHECK(o.done == out.size() && out == s.src);
    CHECK(s.sleeps == (std::vector<std::uint32_t>{10, 20, 40, 80, 160}));   // (the 13th read succeeds after the 5th wait)
    CHECK(o.waited_ms == 310 && o.retried);
}

TEST(hard_error_as_before) {
    Script s;
    s.src = bytes(4096);
    s.err = EBADF;
    for (int i = 0; i < 100; ++i) s.plan.push_back(-1);
    std::vector<std::uint8_t> out(4096);
    const ReadOutcome o = s.run(out);
    CHECK(o.done == 0 && o.last_error == EBADF && s.reads == kImmediateTries && s.sleeps.empty());
}

TEST(transient_for_good_gives_up_after_2_s) {
    for (const int e : {EAGAIN, ENOMEM, EINTR, EIO}) {
        Script s;
        s.src = bytes(512);
        s.err = e;
        for (int i = 0; i < 1000; ++i) s.plan.push_back(-1);
        std::vector<std::uint8_t> out(512);
        const ReadOutcome o = s.run(out);
        CHECK(o.done == 0 && o.last_error == e && o.waited_ms == kTotalWaitMs);
        std::uint32_t sum = 0;
        for (std::size_t i = 0; i < s.sleeps.size(); ++i) {
            sum += s.sleeps[i];
            if (i + 1 < s.sleeps.size()) CHECK(s.sleeps[i] == kFirstWaitMs << i);   // (doubling; the last one trimmed)
        }
        CHECK(sum == kTotalWaitMs);
    }
}

TEST(nothing_read_nothing_said) {   // (a read that returns 0 inside the file: the 9P mount's short answer)
    Script s;
    s.src = bytes(2048);
    for (int i = 0; i < 8; ++i) s.plan.push_back(0);   // (the 8th: one wait)
    std::vector<std::uint8_t> out(2048);
    const ReadOutcome o = s.run(out);
    CHECK(o.done == out.size() && out == s.src && s.sleeps.size() == 1);
}

TEST(short_reads_go_on) {
    Script s;
    s.src = bytes(10000);
    s.plan = {3000, 3000, 3000, 1000};
    std::vector<std::uint8_t> out(10000);
    const ReadOutcome o = s.run(out);
    CHECK(o.done == out.size() && out == s.src && !o.retried && o.last_error == 0 && s.sleeps.empty());
}

TEST(at_an_offset) {
    Script s;
    s.src = bytes(9000);
    s.plan = {-1, -1, 500};
    std::vector<std::uint8_t> out(4000);
    const ReadOutcome o = s.run(out, 5000);
    CHECK(o.done == 4000 && std::memcmp(out.data(), s.src.data() + 5000, 4000) == 0 && o.retried && s.sleeps.empty());
}

// fsrobust2: try_retrying -- a lookup / an open that could not be answered, on the same schedule
TEST(try_answered_at_once) {
    std::vector<std::uint32_t> sleeps;
    const TryOutcome o = try_retrying([] { return true; }, [&](std::uint32_t ms) { sleeps.push_back(ms); });
    CHECK(o.ok && o.tries == 1 && o.waited_ms == 0 && sleeps.empty());
}
TEST(try_answered_after_waits) {
    std::vector<std::uint32_t> sleeps;
    int n = 0;
    const TryOutcome o = try_retrying([&] { return ++n == 11; }, [&](std::uint32_t ms) { sleeps.push_back(ms); });
    CHECK(o.ok && o.tries == 11 && sleeps == (std::vector<std::uint32_t>{10, 20, 40}) && o.waited_ms == 70);
}
TEST(try_never_answered_gives_up_after_2_s) {
    std::vector<std::uint32_t> sleeps;
    const TryOutcome o = try_retrying([] { return false; }, [&](std::uint32_t ms) { sleeps.push_back(ms); });
    std::uint32_t total = 0;
    for (std::uint32_t w : sleeps) total += w;
    CHECK(!o.ok && o.waited_ms == kTotalWaitMs && total == kTotalWaitMs && o.tries == kImmediateTries + int(sleeps.size()));
}

// fsrobust2: LookupMemo -- an answer is kept (found, or not there); a lookup the host could not answer is not
TEST(memo_keeps_answers_found_or_not) {
    LookupMemo m;
    int calls = 0;
    const auto nosleep = [](std::uint32_t) {};
    const auto look = [&](const std::string& k, bool& error) -> std::string { ++calls; error = false; return k == "A" ? "/disc/A" : ""; };
    CHECK(m.get("A", look, nosleep) == "/disc/A" && calls == 1);
    CHECK(m.get("A", look, nosleep) == "/disc/A" && calls == 1);   // (kept: not asked again)
    CHECK(m.get("MISSING", look, nosleep).empty() && calls == 2);
    CHECK(m.get("MISSING", look, nosleep).empty() && calls == 2);  // (not there: kept too)
    CHECK(m.size() == 2);
}
TEST(memo_never_keeps_an_error) {
    LookupMemo m;
    int calls = 0;
    std::vector<std::uint32_t> sleeps;
    const auto sleep = [&](std::uint32_t ms) { sleeps.push_back(ms); };
    bool host_down = true;
    const auto look = [&](const std::string&, bool& error) -> std::string { ++calls; error = host_down; return host_down ? "" : "/disc/OVID/MOVIE.RWS"; };
    TryOutcome t;
    CHECK(m.get("OVID/MOVIE.RWS", look, sleep, &t).empty() && !t.ok && t.waited_ms == kTotalWaitMs);
    CHECK(m.size() == 0);                                          // (the failure is not kept as "not there")
    const int before = calls;
    host_down = false;
    CHECK(m.get("OVID/MOVIE.RWS", look, sleep, &t) == "/disc/OVID/MOVIE.RWS" && t.ok && t.tries == 1 && calls == before + 1);
    CHECK(m.size() == 1);
}
TEST(memo_error_for_a_moment_then_answered) {
    LookupMemo m;
    int calls = 0;
    std::vector<std::uint32_t> sleeps;
    const auto look = [&](const std::string&, bool& error) -> std::string { error = ++calls < 10; return error ? "" : "/disc/X"; };
    TryOutcome t;
    CHECK(m.get("X", look, [&](std::uint32_t ms) { sleeps.push_back(ms); }, &t) == "/disc/X");
    CHECK(t.ok && t.tries == 10 && sleeps == (std::vector<std::uint32_t>{10, 20}) && m.size() == 1);
}
TEST(said_once) {
    SaidOnce s;
    CHECK(s.first("a") && !s.first("a") && s.first("b"));
}

TEST_MAIN("test_disc_retry: a disc read that fails for a moment waits and tries again (readbackoff)")
