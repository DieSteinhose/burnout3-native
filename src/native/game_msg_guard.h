// The game's own network messages from another player (hardening, online): the checks the retail receive path never made.
// CGtPS2LibNet's player receive (func_0022FF90, natively in platform_netcfg.cpp) hands a message of a registered type to
// its arrived callback (reliable) or copies it whole into the type's receive buffer (unreliable); retail trusted the
// sender for the length, the reliable bit and the counts inside. Pure code (no guest memory), header only: unit-tested in
// tests/test_game_msg_guard.cpp.
#ifndef B3NATIVE_GAME_MSG_GUARD_H
#define B3NATIVE_GAME_MSG_GUARD_H

#include <cstdint>
#include <cstddef>

namespace b3native::online {

constexpr std::size_t kGameMsgHeader = 16;   // flags, reliable / ack bits (+2), type (+3), sender (+4), to (+8), sequence (+0xC)

// One registered message type as func_0022FE10 keeps it (the player's table at +0x26C, 0x18 bytes a row): its size (the
// send and receive buffers' bytes, header included), whether it has a receive buffer and an arrived callback
struct GameMsgType {
    int type = 0;
    std::uint32_t size = 0;
    bool has_buffer = false;
    bool has_arrived = false;
};

enum class GameMsgVerdict {
    Ok,
    TooShort,        // under the header's 16 bytes
    TooLong,         // over the type's registered size (an unreliable one is copied whole into a buffer of that size)
    NoArrived,       // reliable, but the type has no arrived callback (retail called address 0)
    NoBuffer,        // unreliable, but the type has no receive buffer (retail copied to address 0)
    BadContents,     // a count inside the message past what its reader holds (checked once decrypted: game_msg_body_ok)
    WrongSize,       // reliable, but not the type's registered size (the game sends its whole buffer: review, phase 2)
};
constexpr int kMaxTrafficRecords = 24;
constexpr int kMaxVoiceChunk = 0x42;

inline const char* game_msg_verdict_text(GameMsgVerdict v) {
    switch (v) {
    case GameMsgVerdict::Ok: return "ok";
    case GameMsgVerdict::TooShort: return "shorter than its header";
    case GameMsgVerdict::TooLong: return "longer than its type's buffer";
    case GameMsgVerdict::NoArrived: return "reliable, of a type that has no arrived callback";
    case GameMsgVerdict::NoBuffer: return "unreliable, of a type that has no receive buffer";
    case GameMsgVerdict::BadContents: return "a count in it past what its reader holds";
    case GameMsgVerdict::WrongSize: return "reliable, not its type's size";
    }
    return "?";
}

// The header's checks, before anything reads the message: `len` its bytes, `reliable` bit 0 of its byte 2
inline GameMsgVerdict game_msg_check(const GameMsgType& t, std::size_t len, bool reliable) {
    if (len < kGameMsgHeader) return GameMsgVerdict::TooShort;
    if (len > t.size) return GameMsgVerdict::TooLong;
    if (reliable && !t.has_arrived) return GameMsgVerdict::NoArrived;
    if (reliable && len != t.size) return GameMsgVerdict::WrongSize;
    if (!reliable && !t.has_buffer) return GameMsgVerdict::NoBuffer;
    return GameMsgVerdict::Ok;
}

// The checks on a message's decrypted bytes (`msg`, `len` of them) for the types whose readers index by a count in it:
//  8 (the race's car and traffic state): byte 0x2B, the traffic records (func_0023D0F0 / func_0023D410), at most
//    kMaxTrafficRecords -- the reader keeps them in 24 rows of 0xC0 bytes, the count after them, and reads each record
//    at +0x30 + i * 0x16 of the 0x240-byte message
//  2 (voice): bytes 0x10..0x13, each chunk's bytes, at most kMaxVoiceChunk (func_002C0500 reads them from 66-byte slots)
inline GameMsgVerdict game_msg_body_ok(int type, const std::uint8_t* msg, std::size_t len) {
    if (type == 8) {
        // (a message too short to hold the count is read past its end by the reader: refused as well)
        if (len <= 0x2B || msg[0x2B] > kMaxTrafficRecords) return GameMsgVerdict::BadContents;
        if (0x30 + static_cast<std::size_t>(msg[0x2B]) * 0x16 > 0x240) return GameMsgVerdict::BadContents;
    } else if (type == 2) {
        if (len < 0x14) return GameMsgVerdict::BadContents;
        for (std::size_t i = 0x10; i < 0x14; ++i)
            if (msg[i] > kMaxVoiceChunk) return GameMsgVerdict::BadContents;
    }
    return GameMsgVerdict::Ok;
}

// A remote player's record's contact (func_0023B000: kinds 0..4 a contact with the car at `index` of this copy's race
// cars, CB3World's table of kRaceCarSlots at 0x0064D388, its count at 0x0064D37C): played only when the index is below
// this copy's car count and its slot holds a car (the null-pointer triage, item 23: the index is the record's 3 bits, 6
// and 7 read the count words after the table, and a copy that loaded fewer cars has empty slots); otherwise the record
// is played as one with no contact (kind 5). Other kinds: as they are.
constexpr int kRaceCarSlots = 6, kNoContact = 5;
inline bool contact_ok(int kind, int index, int car_count, bool slot_has_car) {
    if (kind < 0 || kind > 4) return true;
    return index >= 0 && index < kRaceCarSlots && index < car_count && slot_has_car;
}

}  // namespace b3native::online

#endif
