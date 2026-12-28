// EA DirtySock Utf8 (retail 0x412080-0x4126E8): UTF-8 <-> UCS-2 and 8-bit code pages, for the lobby's names and chat.
// Written from the retail asm (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C]
// read in the asm, [L], [G]. Checked against retail in tests/test_ea.cpp.
//
// [C] _Utf8GetNumBytes counts one more than the lead byte's leading 1 bits (0xC0 -> 3, a continuation byte -> 2), so
// the callers that skip a sequence by it (Utf8StrLen, Utf8Replace) skip one byte too many after each multi-byte
// character; _Utf8DecodeToUCS2 decodes 2- and 3-byte sequences itself and only uses it for longer ones.
#include "ea/dirtysock.h"

// 0x00412080
extern "C" int _Utf8GetNumBytes(int c)
{
    unsigned int v = c & 0xFF;
    int n = 1;
    if (!(v & 0x80))
        return 1;
    v <<= 1;
    for (;;) {
        n++;
        if (!(n < 7))
            return n;
        v &= 0xFF;
        if (!(v & 0x80))
            return n;
        v <<= 1;
    }
}

// One character of in as UCS-2 into *out; returns the bytes it takes (sequences of 4 or more bytes: not stored, their
// _Utf8GetNumBytes count returned).
// 0x004120C0
extern "C" int _Utf8DecodeToUCS2(unsigned short *out, unsigned char *in)
{
    unsigned int c = in[0];
    if (!(c & 0x80)) {
        *out = (unsigned short)c;
        return 1;
    }
    if ((c & 0xE0) == 0xC0) {
        *out = (unsigned short)((in[0] & 0x1F) << 6 | (in[1] & 0x3F));
        return 2;
    }
    if ((c & 0xF0) == 0xE0) {
        *out = (unsigned short)((in[0] & 0x0F) << 12 | (in[1] & 0x3F) << 6 | (in[2] & 0x3F));
        return 3;
    }
    return _Utf8GetNumBytes(in[0]);
}

// The UTF-8 bytes of the UCS-2 character c (1-3) into out; returns their count.
// 0x00412178
extern "C" int _Utf8EncodeFromUCS2(unsigned char *out, int c)
{
    unsigned int v = c & 0xFFFF;
    if (v < 0x80) {
        out[0] = (unsigned char)v;
        return 1;
    }
    if (v < 0x800) {
        out[1] = (unsigned char)((v & 0x3F) | 0x80);
        out[0] = (unsigned char)((v >> 6) | 0xC0);
        return 2;
    }
    out[0] = (unsigned char)((v >> 12) | 0xE0);
    out[2] = (unsigned char)((v & 0x3F) | 0x80);
    out[1] = (unsigned char)(((v >> 6) & 0x3F) | 0x80);
    return 3;
}

// The 8-bit code of UCS-2 character c from a translation table (ranges {first, last, map}, 12 bytes each, ended by a
// zero last): map[c - first] of the first range that holds c, where 0xFF means "none" and gives deflt (or 0xFF when
// deflt is 0); deflt again when no range holds c (nothing when deflt is 0). Returns the bytes written (0 or 1).
// 0x004121F0
extern "C" int _Utf8Translate(unsigned char *out, Utf8Range *table, int c, int deflt)
{
    unsigned char *start = out;
    unsigned int u = c & 0xFFFF;
    signed char d = (signed char)deflt;
    int found = 0;
    for (; table->last; table++) {
        if (u < table->first || table->last < u)
            continue;
        unsigned char b = table->map[(u - (table->first & 0xFFFF)) & 0xFFFF];
        if (b != 0xFF || !d)
            *out = b;
        else
            *out = (unsigned char)d;
        out++;
        found = 1;
        break;
    }
    if (!found && d)
        *out++ = (unsigned char)d;
    return (int)(out - start);
}

// Utf8Replace with no replacement: multi-byte characters dropped.
// 0x00412288
extern "C" int Utf8Strip(char *out, int outlen, char *in)
{
    return Utf8Replace(out, outlen, in, 0);
}

// Copies in to out (outlen bytes) with each multi-byte character replaced by repl (dropped when repl is 0). Meant for
// out == in: the ASCII prefix before the first multi-byte character is not copied, and a text with none is left alone
// (returns 0) [C 0x412320]. Returns the bytes written with the NUL, counted from out.
// 0x004122A8
extern "C" int Utf8Replace(char *out, int outlen, char *in, int repl)
{
    signed char r = (signed char)repl;
    int i = 0, n;
    if (!(in[0] & 0x80)) {
        if (!in[0])
            return 0;
        do
            i++;
        while (!(in[i] & 0x80) && in[i]);
    }
    if (!in[i])
        return 0;
    n = i;
    if (n < outlen) {
        do {
            if (in[i] & 0x80) {
                i += _Utf8GetNumBytes((unsigned char)in[i]);
                if (r)
                    out[n++] = r;
            } else {
                out[n++] = in[i++];
            }
        } while (in[i] && n < outlen);
    }
    out[n] = 0;
    return n + 1;
}

// The characters in s (see above for multi-byte characters).
// 0x004123C0
extern "C" int Utf8StrLen(char *s)
{
    int i = 0, n = 0;
    if (!s[0])
        return 0;
    do {
        if (s[i] & 0x80)
            i += _Utf8GetNumBytes((unsigned char)s[i]);
        else
            i++;
        n++;
    } while (s[i]);
    return n;
}

// UCS-2 text in (zero-ended) as UTF-8 into out (outlen bytes; a character is started while fewer than outlen - 2
// bytes are used, so one may run to outlen); returns the bytes with the NUL.
// 0x00412438
extern "C" int Utf8EncodeFromUCS2(char *out, int outlen, unsigned short *in)
{
    int lim = outlen - 2;
    int n = 0;
    if (*in && lim > 0) {
        do {
            n += _Utf8EncodeFromUCS2((unsigned char *)out + n, *in++);
        } while (*in && n < lim);
    }
    out[n] = 0;
    return n + 1;
}

// UTF-8 text in as UCS-2 into out (outlen characters with the zero); sequences of 4 or more bytes are skipped.
// Returns the characters with the zero.
// 0x004124C8
extern "C" int Utf8DecodeToUCS2(unsigned short *out, int outlen, char *in)
{
    int lim = outlen - 1;
    int n = 0, i = 0;
    if (in[0] && lim > 0) {
        do {
            int k = _Utf8DecodeToUCS2(out + n, (unsigned char *)in + i);
            i += k;
            if (!(3 < k))
                n++;
        } while (in[i] && n < lim);
    }
    out[n] = 0;
    return n + 1;
}

// 8-bit text in as UTF-8 through table (256 UCS-2 codes) into out, as Utf8EncodeFromUCS2.
// 0x00412578
extern "C" int Utf8EncodeFrom8Bit(char *out, int outlen, char *in, unsigned short *table)
{
    int lim = outlen - 2;
    int n = 0;
    if (*in && lim > 0) {
        do {
            n += _Utf8EncodeFromUCS2((unsigned char *)out + n, table[(unsigned char)*in++]);
        } while (*in && n < lim);
    }
    out[n] = 0;
    return n + 1;
}

// UTF-8 text in as 8-bit codes through a translation table (_Utf8Translate, deflt for unknown characters) into out
// (outlen bytes with the NUL); returns the bytes with the NUL. [C] A first sequence _Utf8DecodeToUCS2 does not store
// (a stray continuation byte, 4 bytes or more) translates
// retail's stale stack word (its UCS-2 slot at sp+0); here the slot starts at 0.
// 0x00412620
extern "C" int Utf8TranslateTo8Bit(char *out, int outlen, char *in, int deflt, Utf8Range *table)
{
    unsigned short c = 0;
    int lim = outlen - 1;
    int n = 0, i = 0;
    if (in[0] && lim > 0) {
        do {
            i += _Utf8DecodeToUCS2(&c, (unsigned char *)in + i);
            n += _Utf8Translate((unsigned char *)out + n, table, c, (signed char)deflt);
        } while (in[i] && n < lim);
    }
    out[n] = 0;
    return n + 1;
}
