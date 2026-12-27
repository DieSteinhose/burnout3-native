// EA DirtySock: LobbyApi's small helpers (retail 0x40B100-0x40B3F8): the lobby clock, the time zone, a name hash and
// the name comparisons through the xlat table. Written from the retail asm (decomp assembly/asm/ea/dirtysock.s); none
// of it is matched in the decomp. Tags: [C] read in the asm, [L] likely, [G] guess. Checked against retail in
// tests/test_ea.cpp.
//
// xlat (0x4CF9A8) maps a byte to the class used by the comparisons: 0 at the end of a name, 1 for bytes that are
// skipped (spaces, punctuation), anything else the folded character; it is indexed with the byte sign-extended
// [C 0x40B2C4: lb then addu], so bytes 0x80-0xFF read the 128 bytes before it.
#include "ea/dirtysock.h"

extern signed char xlat[];   // 0x004CF9A8, 256 bytes
extern int D_004E229C;       // iZone: the time zone in seconds, -1 until LobbyZone measured it

// The lobby's clock in seconds since 1970: 0 in this build [C: two instructions], so TagFieldSetEpoch(0) writes
// 1970.1.1 0:00:00.
// 0x0040B100
extern "C" unsigned int LobbyTime(void)
{
    return 0;
}

// A BCD clock's day, hour, minute and second as seconds (sceCdCLOCK: +1 second, +2 minute, +3 hour, +5 day).
static int func_0040B108_inl1(unsigned char *clock)
{
    int day = (clock[5] >> 4) * 10 + (clock[5] & 0xF);
    int hour = (clock[3] >> 4) * 10 + (clock[3] & 0xF);
    int min = (clock[2] >> 4) * 10 + (clock[2] & 0xF);
    int sec = (clock[1] >> 4) * 10 + (clock[1] & 0xF);
    return day * 86400 + hour * 3600 + min * 60 + sec;
}

// The local time zone in seconds east of GMT, measured once from the console clock: the clock converted to GMT and
// to local time (the system configuration's zone and summer time), local - GMT over day, hour, minute and second.
// 0x0040B108
extern "C" int LobbyZone(void)
{
    B3_RETAIL_FRAME(0x80);
    unsigned char *gmt = B3_FRAME_LOCAL(unsigned char, 0);       // [C sp+0, 8 bytes]
    unsigned char *local = B3_FRAME_LOCAL(unsigned char, 0x10);  // [C sp+0x10, a copy of the clock]
    if (D_004E229C == -1) {
        int g;
        memset(gmt, 0, 8);
        sceCdReadClock(gmt);
        memcpy(local, gmt, 8);
        sceScfGetGMTfromRTC(gmt);
        g = func_0040B108_inl1(gmt);
        sceScfGetLocalTimefromRTC(local);
        D_004E229C = func_0040B108_inl1(local) - g;
    }
    return D_004E229C;
}

// A 32-bit hash of a NUL-terminated name: h = h << 5 ^ (h's top five bits, shifted down arithmetically) ^ the byte
// (sign-extended); 0 for an empty name.
// 0x0040B268
extern "C" int func_0040B268(char *name)
{
    int h = 0;
    while (*name) {
        h = (int)((unsigned int)h << 5) ^ ((int)(h & 0xF8000000) >> 27) ^ (signed char)*name;
        name++;
    }
    return h;
}

// Compares two names through xlat, skipping class-1 bytes: the difference of the first classes that differ (as
// unsigned bytes), 0 when both end together.
// 0x0040B2B0
extern "C" int LobbyNameCmp(char *a, char *b)
{
    for (;;) {
        unsigned char ca, cb;
        int d;
        do
            ca = (unsigned char)xlat[(signed char)*a++];
        while (ca == 1);
        do
            cb = (unsigned char)xlat[(signed char)*b++];
        while (cb == 1);
        d = ca - cb;
        if (d)
            return d;
        if (!ca)
            return 0;
    }
}

// 1 when name occurs in text (both compared through xlat, class-1 bytes skipped on both sides), else 0; an empty or
// null name always occurs, an empty or null text never holds a non-empty name.
// 0x0040B328
extern "C" int func_0040B328(char *text, char *name)
{
    int start = 0;
    if (!name || !*name)
        return 1;
    if (!text || !*text)
        return 0;
    do {
        int i = start;
        int j = 0;
        for (;;) {
            signed char ct, cn;
            do
                ct = xlat[(signed char)text[i++]];
            while (ct == 1);
            do
                cn = xlat[(signed char)name[j++]];
            while (cn == 1);
            if (!cn)
                return 1;
            if (!ct || ct != cn)
                break;
        }
        start++;
    } while (text[start]);
    return 0;
}
