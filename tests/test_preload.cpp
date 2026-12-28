// audit34 (architecture audit §3.4): src/native/preload.h -- a file read whole on a worker gives the reads the file's own
// bytes wherever they fall (while the worker is still reading, and after), a failed read falls back to the caller, the
// budget drops the least recently used unheld file, and a refused worker reads at the first read that needs it.
#include "test.h"

#include "preload.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <random>
#include <thread>
#include <vector>

using b3native::platform::disc::Preloader;

namespace {
std::vector<std::uint8_t> pattern(std::size_t n, std::uint32_t seed) {
    std::vector<std::uint8_t> v(n);
    std::uint32_t x = seed;
    for (auto& b : v) b = static_cast<std::uint8_t>((x = x * 1664525u + 1013904223u) >> 24);
    return v;
}
Preloader::Reader slow_reader(const std::vector<std::uint8_t>& src, std::atomic<int>* calls = nullptr, std::uint64_t fail_at = ~0ull) {
    return [&src, calls, fail_at](std::uint64_t off, void* dst, std::size_t n) -> std::int64_t {
        if (calls) ++*calls;
        if (off >= fail_at) return -1;
        std::this_thread::sleep_for(std::chrono::microseconds(200));   // (a disc: the reads trail behind)
        const std::size_t k = std::min<std::size_t>(n, 300000);         // (short reads: the worker carries on)
        std::memcpy(dst, src.data() + off, k);
        return static_cast<std::int64_t>(k);
    };
}
}  // namespace

TEST(same_bytes_anywhere) {
    const auto src = pattern(5'210'112, 7);   // (a track's static.dat's size)
    Preloader p;
    auto e = p.start("static.dat", src.size(), slow_reader(src));
    CHECK(e != nullptr);
    std::mt19937 rng(3);
    std::vector<std::uint8_t> got;
    for (int i = 0; i < 200; ++i) {
        const std::uint64_t at = rng() % src.size();
        const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(1 + rng() % 200000, src.size() - at));
        got.assign(n, 0);
        CHECK(p.copy(*e, at, got.data(), n));
        CHECK(std::memcmp(got.data(), src.data() + at, n) == 0);
    }
    CHECK(p.copy(*e, src.size() - 1, got.data(), 1) && got[0] == src.back());
    CHECK(!p.copy(*e, src.size() - 1, got.data(), 2));   // (past the end: the caller's)
    CHECK(p.start("static.dat", src.size(), slow_reader(src)) == e && p.started() == 1);   // (kept: started once)
}

// readfix2 [33]: a file replaced while the game runs (a mod saved anew) is read anew: an entry kept for its path but of
// another size, or of another last change, is not given for it -- the old bytes inside the old size, the new file's
// past it, had been the game's
TEST(replaced_file_read_anew) {
    const auto old_src = pattern(2 * Preloader::kChunk, 11), new_src = pattern(3 * Preloader::kChunk + 7, 12);
    Preloader p;
    auto e0 = p.start("CAR7.BGV", old_src.size(), slow_reader(old_src));
    std::vector<std::uint8_t> got(4096);
    CHECK(p.copy(*e0, 0, got.data(), got.size()) && std::memcmp(got.data(), old_src.data(), got.size()) == 0);
    auto e1 = p.start("CAR7.BGV", new_src.size(), slow_reader(new_src));   // (larger)
    CHECK(e1 != nullptr && e1 != e0);
    CHECK(p.copy(*e1, 0, got.data(), got.size()) && std::memcmp(got.data(), new_src.data(), got.size()) == 0);
    CHECK(p.copy(*e1, new_src.size() - got.size(), got.data(), got.size()) && std::memcmp(got.data(), new_src.data() + new_src.size() - got.size(), got.size()) == 0);
    // (the same size, a later change: read anew; the same size and change: the kept one, started no more)
    const auto same_src = pattern(new_src.size(), 13);
    auto e2 = p.start("CAR7.BGV", same_src.size(), slow_reader(same_src), 5);
    CHECK(e2 != nullptr && e2 != e1);
    CHECK(p.copy(*e2, 100, got.data(), got.size()) && std::memcmp(got.data(), same_src.data() + 100, got.size()) == 0);
    const auto started = p.started();
    CHECK(p.start("CAR7.BGV", same_src.size(), slow_reader(same_src), 5) == e2 && p.started() == started);
}

TEST(failed_read_falls_back) {
    const auto src = pattern(3 * Preloader::kChunk, 9);
    Preloader p;
    auto e = p.start("bad.dat", src.size(), slow_reader(src, nullptr, Preloader::kChunk + 5));
    std::vector<std::uint8_t> got(100);
    CHECK(p.copy(*e, 10, got.data(), got.size()) && std::memcmp(got.data(), src.data() + 10, 100) == 0);   // (before the bad part)
    CHECK(!p.copy(*e, 2 * Preloader::kChunk, got.data(), got.size()));   // (after it: the caller reads in place)
}

TEST(budget_drops_unheld) {
    const std::uint64_t big = 60ull * 1024 * 1024;   // (7 of them pass the 384 MB budget)
    std::vector<std::uint8_t> src(static_cast<std::size_t>(big), 1);   // (before the preloader: its workers read it)
    Preloader p;
    auto first = p.start("f0", big, slow_reader(src));   // (held: never dropped)
    for (int i = 1; i < 8; ++i) p.start("f" + std::to_string(i), big, slow_reader(src));
    CHECK(p.kept() <= 7);
    CHECK(p.start("f0", big, slow_reader(src)) == first);   // (the held one stayed)
}

TEST(refused_worker_reads_when_asked) {
    b3port::spawn_fail_for_tests(true);
    const auto src = pattern(2 * Preloader::kChunk + 17, 11);
    Preloader p;
    std::atomic<int> calls{0};
    auto e = p.start("refused.dat", src.size(), slow_reader(src, &calls));
    CHECK(calls == 0);   // (nothing read until a read needs it)
    std::vector<std::uint8_t> got(src.size());
    CHECK(p.copy(*e, 0, got.data(), got.size()) && got == src);
    b3port::spawn_fail_for_tests(false);
}

TEST(off_and_too_big) {
    std::vector<std::uint8_t> src(16, 0);
    Preloader p;
    CHECK(p.start("huge", Preloader::kMaxFile + 1, slow_reader(src)) == nullptr);
    CHECK(p.start("empty", 0, slow_reader(src)) == nullptr);
}

TEST_MAIN("test_preload: files read whole on a worker (audit34)")
