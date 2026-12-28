// EA DirtySock LobbyApi, its small accessors and helpers (retail 0x409990-0x40A058): user lookups, the tick, colours,
// the room entry rules, trophies, and the anti-cheat response. Written from the retail asm (decomp
// assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. The LobbyApi state (LobbyApiCreate's block) is
// not described as a struct yet: its fields are reached at retail's offsets [C each use]. Checked against retail in
// tests/test_ea.cpp.
#include "ea/dirtysock.h"

extern char LobbyTrophyEncodeString[];   // 0x004A5AE0: TagFieldGetStructure's format for a trophy, built once
extern char D_004CF800[];                // "CheatCalcResponse: Range to check: [%08X:%08X]\n"
extern char D_004CF830[];                // "CheatCalcReponse: WARNING, invalid range [0x%08x, 0x%08x) rejected.\n"
extern char D_004CF878[];                // "l%ds%dslll"
extern char D_004CF888[];                // "TROPHY_COUNT"
extern char D_004CF898[];                // "TROPHY%d"
extern unsigned int _Cheat_uMinRange;    // 0x004E2294: 0x100000
extern unsigned int _Cheat_uMaxRange;    // 0x004E2298: 0x2000000

// The word at +0x129C of the LobbyApi state [L].
// 0x00409990
extern "C" int func_00409990(unsigned char *ref)
{
    return *(int *)(ref + 0x129C);
}

// The user record of name: the own one (+0xD58, its name at +0xD60) for no name or the own name, else the room's
// user whose name (record + 8) matches, found through the user table (+0xF74, a Hasher whose data are slots of the
// user list +0xF78); 0 when there is none.
// 0x00409998
extern "C" unsigned char *LobbyApiGetUserInfo(unsigned char *ref, char *name)
{
    Hasher *h;
    void **slot;
    unsigned char *rec = 0;
    if (!name || LobbyNameCmp(name, (char *)(ref + 0xD60)) == 0)
        return ref + 0xD58;
    h = *(Hasher **)(ref + 0xF74);
    if (!h)
        return 0;
    HasherEnumInit(h);
    for (;;) {
        slot = (void **)HasherEnum(*(Hasher **)(ref + 0xF74), 0);
        if (!slot)
            return 0;
        rec = (unsigned char *)DispListGet(*(DispList **)(ref + 0xF78), slot);
        if (LobbyNameCmp(name, (char *)(rec + 8)) == 0)
            return rec;
    }
}

// The user set of name among the four at +0x12A8 (0xBC bytes each, the name at +0x24), 0 when none matches.
// 0x00409A50
extern "C" unsigned char *LobbyApiGetUserSetInfo(unsigned char *ref, char *name)
{
    unsigned char *set = ref + 0x12A8;
    int i;
    for (i = 0; i < 4; i++, set += 0xBC) {
        if (LobbyNameCmp(name, (char *)(set + 0x24)) == 0)
            return set;
    }
    return 0;
}

// Nothing [C].
// 0x00409AC8
extern "C" void func_00409AC8(void)
{
}

// The IRX's milliseconds (retail passes the state's first word to func_00403720, which takes none).
// 0x00409AD0
extern "C" unsigned int LobbyApiGetTick(unsigned char *ref)
{
    (void)ref;
    return func_00403720();
}

// A lobby colour (3 bits each of red, green, blue: c >> 6, c >> 3, c; 0 stands for 0x1FF, white) as four bytes,
// each 3-bit value spread over 8 bits, alpha 0xFF.
// 0x00409AF0
extern "C" void LobbyApiColor(unsigned char *out, int c)
{
    int v = 0x1FF;
    unsigned int r, g, b;
    if (c)
        v = c;
    out[3] = 0xFF;
    r = (v >> 6) & 7;
    g = (v >> 3) & 7;
    b = v & 7;
    out[0] = (unsigned char)(r << 5 | r << 2 | r >> 1);
    out[1] = (unsigned char)(g << 5 | g << 2 | g >> 1);
    out[2] = (unsigned char)(b << 5 | b << 2 | b >> 1);
}

// Sets the state's 'itim' (+0x28) or 'rtim' (+0x2C) timeout [L]; other selectors do nothing.
// 0x00409B60
extern "C" void func_00409B60(unsigned char *ref, int sel, int value)
{
    if (sel == 0x6974696D)   // 'itim'
        *(int *)(ref + 0x28) = value;
    if (sel == 0x7274696D)   // 'rtim'
        *(int *)(ref + 0x2C) = value;
}

// Reads hex digits (either case) into *out; returns the first other byte's address.
// 0x00409B88
extern "C" char *_CheatParseHex(char *s, unsigned int *out)
{
    unsigned int v = 0;
    int c;
    for (;; s++) {
        c = (unsigned char)*s;
        if (!((unsigned int)(c - 0x30) < 10) && !((unsigned int)(c - 0x61) < 6) && !((unsigned int)(c - 0x41) < 6)) {
            *out = v;
            return s;
        }
        c = (signed char)*s;
        v = v << 4;
        if (!(c < 0x3A))
            c = (signed char)(c + 9);
        v = v | (c & 0xF);
    }
}

// "lo:hi" (hex), then past a ',' if one follows; 0 when the ':' is missing.
// 0x00409BF8
extern "C" char *_CheatParseRange(char *s, unsigned int *lo, unsigned int *hi)
{
    char *p = _CheatParseHex(s, lo);
    if (*p != ':')
        return 0;
    p = _CheatParseHex(p + 1, hi);
    if (*p == ',')
        return p + 1;
    return p;
}

// The anti-cheat response [L: the lobby's `cheat` challenge]: MD5 of the challenge text, then of each EE memory range
// "lo:hi" it lists (between _Cheat_uMinRange and _Cheat_uMaxRange, lo < hi; others printed and skipped; the list ends
// at a zero bound), then of the challenge again, into out.
// 0x00409C50
extern "C" void CheatCalcResponse(char *challenge, int len, unsigned char *out, int outlen)
{
    B3_RETAIL_FRAME(0xF0);
    unsigned char *md5 = B3_FRAME_LOCAL(unsigned char, 0);      // [C sp+0x00: the MD5 state]
    unsigned int *lo = B3_FRAME_LOCAL(unsigned int, 0x60);      // [C sp+0x60, sp+0x64: a range]
    unsigned int *hi = B3_FRAME_LOCAL(unsigned int, 0x64);
    char *p = challenge;
    CryptMD5Init(md5);
    CryptMD5Update(md5, (unsigned char *)challenge, len);
    if (challenge) {
        do {
            p = _CheatParseRange(p, lo, hi);
            if (*lo == 0 || *hi == 0)
                break;
            func_00400530(D_004CF800, *lo, *hi);
            if (*lo < _Cheat_uMinRange || !(*hi < _Cheat_uMaxRange) || !(*lo < *hi))
                func_00400530(D_004CF830, *lo, *hi);
            else
                CryptMD5Update(md5, (unsigned char *)*lo, (int)(*hi - *lo));
        } while (p);
    }
    CryptMD5Update(md5, (unsigned char *)challenge, len);
    CryptMD5Final(md5, out, outlen);
}

// 0x00409D78
extern "C" void _LobbyBuildTrophyEncodeString(void)
{
    sprintf(LobbyTrophyEncodeString, D_004CF878, 0x24, 0x44);
}

// Whether a user's record (+0 flags, +0xC values) passes a room's entry rules (+0 flags, +4 their mask, +8 the rule
// count, +0xC the rules: bits 0-1 the test -- 0 equal, 1 not equal, 2 at most, 3 at least -- bit 2 OR (else AND) into
// the result, the value from bit 3). The rules' results combine left to right, the flags test last (by the first
// rule's bit 2). Results live in an 8-word stack array, so more than 8 rules write into the caller's frame [C: kept].
// 0x00409DA8
extern "C" int LobbyApiCheckRoomEntry(int *rules, int *user)
{
    B3_RETAIL_FRAME(0x20);
    int *res = B3_FRAME_LOCAL(int, 0);
    int flags = ((user[0] ^ rules[0]) & rules[1]) == 0;
    int n = rules[2];
    int i, k, r;
    unsigned int v;
    if (n <= 0)
        return flags;
    for (i = 0; i < n; i++) {
        k = rules[3 + i] & 3;
        v = (unsigned int)rules[3 + i] >> 3;
        if (k == 1)
            res[i] = (unsigned int)user[3 + i] != v;
        else if (k == 0)
            res[i] = (unsigned int)user[3 + i] == v;
        else if (k == 2)
            res[i] = !((int)v < user[3 + i]);
        else
            res[i] = !(user[3 + i] < (int)v);
    }
    r = res[0];
    for (i = 1; i < rules[2]; i++) {
        if ((rules[3 + i] & 4) == 0)
            r = r & res[i];
        else
            r = r | res[i];
    }
    if ((rules[3] & 4) == 0)
        return r & flags;
    return r | flags;
}

// The record's TROPHY_COUNT.
// 0x00409F08
extern "C" int LobbyApiGetTrophyCount(char *rec)
{
    return TagFieldGetNumber(TagFieldFind(rec, D_004CF888), 0);
}

// Reads up to max trophies (TROPHY0, TROPHY1, ...: 0x78-byte structures) into out; returns how many, stopping at the
// first missing one.
// 0x00409F38
extern "C" int LobbyApiGetTrophies(char *rec, unsigned char *out, int max)
{
    B3_RETAIL_FRAME(0xA0);
    char *tag = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    char *f;
    int i, n;
    if (LobbyTrophyEncodeString[0] == 0)
        _LobbyBuildTrophyEncodeString();
    n = LobbyApiGetTrophyCount(rec);
    if (!(n < max))
        n = max;
    for (i = 0; i < n; i++, out += 0x78) {
        sprintf(tag, D_004CF898, i);
        f = TagFieldFind(rec, tag);
        if (!f)
            return i;
        TagFieldGetStructure(f, out, 0x78, LobbyTrophyEncodeString);
    }
    return n;
}

// The trophy format, built on first use.
// 0x0040A020
extern "C" char *LobbyApiGetTrophyEncodeString(void)
{
    if (LobbyTrophyEncodeString[0] == 0)
        _LobbyBuildTrophyEncodeString();
    return LobbyTrophyEncodeString;
}
