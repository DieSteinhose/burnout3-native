// test_fiber.cpp -- fibersd: the contexts of src/native/fiber.h on their own (platform_threads' use of them is
// test_native_platform's k1_threads_other_mode / k1_tls_across_switch): order of switches, locals and callee-saved
// registers kept across many switches, the rounding mode per context, an exception thrown and caught inside a fiber,
// deep recursion on a fiber's stack, a fiber's stack bounds, an ended fiber destroyed by another.
#include "fiber.h"
#include "test.h"

#include <cfenv>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <vector>

namespace {
namespace f = b3native::fiber;

f::Context* g_main = nullptr;
f::Context* g_a = nullptr;
f::Context* g_b = nullptr;
std::vector<int> g_order;

void order_a(void*) {
    g_order.push_back(1);
    f::switch_to(g_a, g_b);
    g_order.push_back(3);
    f::switch_to(g_a, g_main, true);   // ended
    g_order.push_back(-1);             // never
}
void order_b(void*) {
    g_order.push_back(2);
    f::switch_to(g_b, g_a);
    g_order.push_back(-2);             // never
}

// many live values across many switches (callee-saved registers and the stack both)
std::uint64_t g_sum_seen = 0;
void churn(void* arg) {
    auto* other = static_cast<f::Context**>(arg);
    volatile std::uint64_t x0 = 0x1111, x1 = 0x2222, x2 = 0x3333, x3 = 0x4444, x4 = 0x5555, x5 = 0x6666;
    std::uint64_t r0 = 7, r1 = 11, r2 = 13, r3 = 17, r4 = 19, r5 = 23;   // likely in callee-saved registers
    double d0 = 1.5, d1 = 2.25, d2 = 3.125;
    for (int k = 0; k < 1000; ++k) {
        r0 = r0 * 3 + 1; r1 ^= r0; r2 += r1; r3 = r3 * 5 + r2; r4 -= r3; r5 += r4;
        d0 *= 1.0000001; d1 += d0; d2 -= d1 * 1e-9;
        f::switch_to(*other, g_main);
    }
    g_sum_seen = x0 + x1 + x2 + x3 + x4 + x5 + r0 + r1 + r2 + r3 + r4 + r5 + static_cast<std::uint64_t>(d0 + d1 + d2);
    f::switch_to(*other, g_main, true);
}
std::uint64_t churn_expected() {
    std::uint64_t r0 = 7, r1 = 11, r2 = 13, r3 = 17, r4 = 19, r5 = 23;
    double d0 = 1.5, d1 = 2.25, d2 = 3.125;
    for (int k = 0; k < 1000; ++k) {
        r0 = r0 * 3 + 1; r1 ^= r0; r2 += r1; r3 = r3 * 5 + r2; r4 -= r3; r5 += r4;
        d0 *= 1.0000001; d1 += d0; d2 -= d1 * 1e-9;
    }
    return 0x1111 + 0x2222 + 0x3333 + 0x4444 + 0x5555 + 0x6666 + r0 + r1 + r2 + r3 + r4 + r5 + static_cast<std::uint64_t>(d0 + d1 + d2);
}

int g_round_in_fiber = -1, g_round_after = -1;
void rounding(void*) {
    std::fesetround(FE_TOWARDZERO);
    f::switch_to(g_a, g_main);
    g_round_after = std::fegetround();   // its own again
    f::switch_to(g_a, g_main, true);
}

int g_caught = 0, g_uncaught_after = -1;
void throwing(void*) {
    try {
        throw std::runtime_error("inside a fiber");
    } catch (const std::runtime_error&) {
        ++g_caught;
    }
    g_uncaught_after = std::uncaught_exceptions();
    f::switch_to(g_a, g_main, true);
}

unsigned recurse(unsigned n) {
    volatile unsigned char pad[1024];
    pad[0] = static_cast<unsigned char>(n);
    return n == 0 ? pad[0] : recurse(n - 1) + (pad[0] & 1u);
}
unsigned g_recursed = 0;
bool g_in_bounds = false;
void deep(void*) {
    const auto* p = static_cast<const unsigned char*>(__builtin_frame_address(0));   // (a local may be on ASan's fake stack)
    g_in_bounds = p >= f::stack_lo(g_a) && p < f::stack_hi(g_a);
    g_recursed = recurse(4000);   // ~4 MB of an 8 MB stack
    f::switch_to(g_a, g_main, true);
}
}  // namespace

TEST(fiber_order) {
    const char* why = nullptr;
    if (!f::supported(&why)) { t::skip(why); return; }
    g_main = f::own();
    CHECK(f::own() == g_main);
    g_a = f::create(&order_a, nullptr, 256 * 1024);
    g_b = f::create(&order_b, nullptr, 256 * 1024);
    f::switch_to(g_main, g_a);
    CHECK((g_order == std::vector<int>{1, 2, 3}));
    f::destroy(g_a);   // ended
    f::destroy(g_b);   // never resumed after its switch: parked for good, destroyed all the same
}

TEST(fiber_values_kept) {
    if (!f::supported()) { t::skip("no fibers"); return; }
    g_main = f::own();
    f::Context* a = nullptr;
    a = f::create(&churn, &a, 1 << 20);
    for (int k = 0; k <= 1000; ++k) f::switch_to(g_main, a);
    CHECK(g_sum_seen == churn_expected());
    f::destroy(a);
}

TEST(fiber_rounding_per_context) {
    if (!f::supported()) { t::skip("no fibers"); return; }
    g_main = f::own();
    std::fesetround(FE_TONEAREST);
    g_a = f::create(&rounding, nullptr, 256 * 1024);
    f::switch_to(g_main, g_a);
    CHECK(std::fegetround() == FE_TONEAREST);   // the main context's, not the fiber's
    f::switch_to(g_main, g_a);
    CHECK(g_round_after == FE_TOWARDZERO);
    CHECK(std::fegetround() == FE_TONEAREST);
    f::destroy(g_a);
    (void)g_round_in_fiber;
}

TEST(fiber_exception_inside) {
    if (!f::supported()) { t::skip("no fibers"); return; }
    g_main = f::own();
    g_a = f::create(&throwing, nullptr, 256 * 1024);
    f::switch_to(g_main, g_a);
    CHECK(g_caught == 1 && g_uncaught_after == 0 && std::uncaught_exceptions() == 0);
    f::destroy(g_a);
}

TEST(fiber_deep_stack) {
    if (!f::supported()) { t::skip("no fibers"); return; }
    g_main = f::own();
    g_a = f::create(&deep, nullptr, std::size_t{8} << 20);
    f::switch_to(g_main, g_a);
    CHECK(g_recursed == 2000);   // (n & 1 summed over n = 1..4000)
#if !defined(_WIN32)
    CHECK(g_in_bounds && f::stack_hi(g_a) - f::stack_lo(g_a) >= (std::ptrdiff_t{8} << 20));
#endif
    f::destroy(g_a);
}

TEST(fiber_many) {   // a race makes ~76 guest threads: made, run, ended and destroyed, a few hundred times
    if (!f::supported()) { t::skip("no fibers"); return; }
    g_main = f::own();
    for (int k = 0; k < 300; ++k) {
        g_order.clear();
        g_a = f::create(&order_a, nullptr, std::size_t{8} << 20);
        g_b = f::create(&order_b, nullptr, std::size_t{8} << 20);
        f::switch_to(g_main, g_a);
        CHECK((g_order == std::vector<int>{1, 2, 3}));
        f::destroy(g_a);
        f::destroy(g_b);
    }
}

// tidy160 (the crash report): the running fiber's label for an address in its stack's guard pages (POSIX), none for
// one inside its stack or for the thread's own stack
namespace {
int g_in_guard = -2, g_in_stack = -2;
f::Context* g_lab = nullptr;
void label_probe(void*) {
#if !defined(_WIN32)
    g_in_guard = f::guard_label(f::stack_lo(g_lab) - 1);
    g_in_stack = f::guard_label(f::stack_lo(g_lab) + 4096);
#else
    g_in_guard = f::guard_label(nullptr);   // (Windows: the running fiber's, whatever the address)
    g_in_stack = -1;
#endif
    f::switch_to(g_lab, g_main, true);
}
}  // namespace
TEST(fiber_guard_label) {
    if (!f::supported()) { t::skip("no fibers"); return; }
    g_main = f::own();
    g_lab = f::create(&label_probe, nullptr, 256 * 1024);
    f::set_label(g_lab, 7);
    f::switch_to(g_main, g_lab);
    CHECK(g_in_guard == 7);
    CHECK(g_in_stack == -1);
    int local = 0;
    CHECK(f::guard_label(&local) == -1);   // (back on the thread's own stack)
    f::destroy(g_lab);
}

TEST_MAIN("fiber contexts (src/native/fiber.h)")
