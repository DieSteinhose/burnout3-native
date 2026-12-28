// The game's own messages from another player (src/native/game_msg_guard.h): the checks platform_netcfg.cpp makes before
// the generated receive path (func_0022FF90) reads a message -- its length against its type's buffer, the reliable bit
// against the type's callback and buffer, and the counts inside the types whose readers index by them.
#include "game_msg_guard.h"
#include "test.h"

#include <cstring>
#include <vector>

using namespace b3native::online;

namespace {
// the types as CB3NetworkManager registers them (func_0023EB70): 8 the car state (unreliable, 0x240), 11 the countdown
// (reliable, 56), 13 a 20-byte unreliable one
const GameMsgType kCar{8, 0x240, true, false}, kCountdown{11, 56, false, true}, kSmall{13, 20, true, false};
}  // namespace

TEST(lengths_and_the_reliable_bit) {
    CHECK(game_msg_check(kCar, 0x240, false) == GameMsgVerdict::Ok);
    CHECK(game_msg_check(kCar, 0x30, false) == GameMsgVerdict::Ok);
    // the unreliable path copies the whole message into the type's buffer: longer than it is refused
    CHECK(game_msg_check(kCar, 0x241, false) == GameMsgVerdict::TooLong);
    CHECK(game_msg_check(kSmall, 1400, false) == GameMsgVerdict::TooLong);
    CHECK(game_msg_check(kSmall, 15, false) == GameMsgVerdict::TooShort);
    CHECK(game_msg_check(kSmall, 0, false) == GameMsgVerdict::TooShort);
    // the reliable bit on a type with no arrived callback (retail: a call to address 0), and its absence on one with no
    // receive buffer (retail: a copy to address 0)
    CHECK(game_msg_check(kCar, 0x40, true) == GameMsgVerdict::NoArrived);
    CHECK(game_msg_check(kCountdown, 56, false) == GameMsgVerdict::NoBuffer);
    CHECK(game_msg_check(kCountdown, 56, true) == GameMsgVerdict::Ok);
    CHECK(game_msg_check(kCountdown, 40, true) == GameMsgVerdict::WrongSize);   // (reliable: its whole buffer, always)
}

TEST(counts_inside) {
    std::vector<std::uint8_t> m(0x240, 0);
    m[0x2B] = kMaxTrafficRecords;   // the traffic records: 24 rows of 0xC0 in the reader, read at +0x30 + i * 0x16
    CHECK(game_msg_body_ok(8, m.data(), m.size()) == GameMsgVerdict::Ok);
    m[0x2B] = kMaxTrafficRecords + 1;   // the 25th row is the count itself
    CHECK(game_msg_body_ok(8, m.data(), m.size()) == GameMsgVerdict::BadContents);
    m[0x2B] = 255;
    CHECK(game_msg_body_ok(8, m.data(), m.size()) == GameMsgVerdict::BadContents);
    m[0x2B] = 0;
    CHECK(game_msg_body_ok(8, m.data(), 0x2B) == GameMsgVerdict::BadContents);   // (too short to hold the count)
    // voice: each chunk's bytes from a 66-byte slot
    std::vector<std::uint8_t> v(304, 0);
    v[0x10] = v[0x11] = v[0x12] = v[0x13] = kMaxVoiceChunk;
    CHECK(game_msg_body_ok(2, v.data(), v.size()) == GameMsgVerdict::Ok);
    v[0x12] = kMaxVoiceChunk + 1;
    CHECK(game_msg_body_ok(2, v.data(), v.size()) == GameMsgVerdict::BadContents);
    CHECK(game_msg_body_ok(11, v.data(), v.size()) == GameMsgVerdict::Ok);   // (other types: no count read here)
}

TEST(message_fuzz_fixed_seed) {
    // random messages (a fixed seed) against the checks: whatever is taken fits the type's buffer, has the header, and
    // holds counts its reader can hold
    std::uint32_t seed = 0x6D736721u;
    auto rnd = [&](std::uint32_t n) { seed = seed * 1664525u + 1013904223u; return n ? (seed >> 8) % n : 0u; };
    const GameMsgType types[] = {kCar, kCountdown, kSmall, {2, 304, true, false}, {19, 1024, false, true}, {9, 80, false, true}};
    bool ok = true;
    int taken = 0;
    std::vector<std::uint8_t> m(1500);
    for (int round = 0; round < 50000; ++round) {
        const GameMsgType& t = types[rnd(6)];
        const std::size_t len = rnd(1500);
        for (std::size_t i = 0; i < len; ++i) m[i] = static_cast<std::uint8_t>(rnd(256));
        const bool reliable = rnd(2) != 0;
        if (game_msg_check(t, len, reliable) != GameMsgVerdict::Ok) continue;
        ok &= len >= kGameMsgHeader && len <= t.size && (reliable ? t.has_arrived : t.has_buffer);
        if (game_msg_body_ok(t.type, m.data(), len) != GameMsgVerdict::Ok) continue;
        ++taken;
        if (t.type == 8) ok &= len > 0x2B && m[0x2B] <= kMaxTrafficRecords && 0x30u + m[0x2B] * 0x16u <= 0x240u;
        if (t.type == 2) for (int i = 0x10; i < 0x14; ++i) ok &= m[static_cast<std::size_t>(i)] <= kMaxVoiceChunk;
    }
    CHECK(ok && taken > 100);
}

// the null-pointer triage, item 23: a remote record's contact names one of this copy's race cars by a 3-bit index -- only
// one below its car count whose slot holds a car is played; 6 and 7 (past the table) and empty slots are not
TEST(record_contacts) {
    for (int kind = 0; kind <= 4; ++kind) {
        CHECK(contact_ok(kind, 0, 2, true) && contact_ok(kind, 1, 2, true));
        CHECK(!contact_ok(kind, 2, 2, true));    // (not below the count: a copy that loaded fewer cars)
        CHECK(!contact_ok(kind, 1, 2, false));   // (an empty slot)
        CHECK(!contact_ok(kind, 6, 8, true) && !contact_ok(kind, 7, 8, true));   // (past the table: the count words)
        CHECK(!contact_ok(kind, -1, 2, true));
    }
    CHECK(contact_ok(kNoContact, 7, 0, false) && contact_ok(6, 7, 0, false));   // (no contact: as it is)
}

TEST_MAIN("the game's own messages from another player (src/native/game_msg_guard.h)")
