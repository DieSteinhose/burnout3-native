// EA DirtySock's Crypt (retail 0x41A6F0-0x41BBD0 and 0x41BBD8-0x41BCF0): MD5 (init, update, final as a digest or 32
// hex characters, over the 0x54-byte context) and SSC2, the stream cipher the lobby encrypts passwords and
// TagFieldSetCrypt with (a 256-byte permutation keyed by CRC32 steps over the key; an encrypted string is printable
// text). Written from the retail asm (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags:
// [C] read in the asm, [L], [G]. Checked against retail in tests/test_ea.cpp.
//
// [C] The MD5 context: +0 the byte count (32 bits: the length in bits written into the last block is its low 32 bits
// only), +4 a, +8 b, +0xC c, +0x10 d, +0x14 the 64-byte block being filled. _MD5Transform is the standard transform.
// [C] The SSC2 context: +0 the permutation (256 bytes), +0x100 the index, +0x104 the CRC state.
#include "ea/dirtysock.h"

extern char *_MD5_HexChars;       // 0x004E25D0 -> the digits "0123456789abcdef" (or upper case)
extern int _SSC2_Init;            // 0x004E25D4
extern unsigned int _Cipher_Crc32[];   // 0x004D0BF0: the CRC32 table
extern unsigned char D_01EBE220[];     // the default cipher's context
extern char D_004D0FF0[];              // its key
extern char D_004D1000[];              // the second key StringEncrypt mixes in

#define MF(x, y, z) ((z) ^ ((x) & ((y) ^ (z))))
#define MG(x, y, z) ((y) ^ ((z) & ((x) ^ (y))))
#define MH(x, y, z) ((x) ^ (y) ^ (z))
#define MI(x, y, z) ((y) ^ ((x) | ~(z)))
#define MSTEP(f, a, b, c, d, x, t, s)                                  \
    {                                                                  \
        (a) = (a) + f((b), (c), (d)) + (x) + (t);                      \
        (a) = (((a) << (s)) | ((a) >> (32 - (s)))) + (b);              \
    }

// The block (+0x14) taken into the state.
// 0x0041A6F0
extern "C" void _MD5Transform(unsigned char *md5)
{
    B3_RETAIL_FRAME(0x120);
    unsigned int *w = (unsigned int *)md5;
    unsigned int x[16];
    unsigned int a, b, c, d;
    int i;
    for (i = 0; i < 16; i++) {
        unsigned char *p = md5 + 0x14 + 4 * i;
        x[i] = (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
    }
    a = w[1];
    b = w[2];
    c = w[3];
    d = w[4];
    MSTEP(MF, a, b, c, d, x[0], 0xD76AA478u, 7);
    MSTEP(MF, d, a, b, c, x[1], 0xE8C7B756u, 12);
    MSTEP(MF, c, d, a, b, x[2], 0x242070DBu, 17);
    MSTEP(MF, b, c, d, a, x[3], 0xC1BDCEEEu, 22);
    MSTEP(MF, a, b, c, d, x[4], 0xF57C0FAFu, 7);
    MSTEP(MF, d, a, b, c, x[5], 0x4787C62Au, 12);
    MSTEP(MF, c, d, a, b, x[6], 0xA8304613u, 17);
    MSTEP(MF, b, c, d, a, x[7], 0xFD469501u, 22);
    MSTEP(MF, a, b, c, d, x[8], 0x698098D8u, 7);
    MSTEP(MF, d, a, b, c, x[9], 0x8B44F7AFu, 12);
    MSTEP(MF, c, d, a, b, x[10], 0xFFFF5BB1u, 17);
    MSTEP(MF, b, c, d, a, x[11], 0x895CD7BEu, 22);
    MSTEP(MF, a, b, c, d, x[12], 0x6B901122u, 7);
    MSTEP(MF, d, a, b, c, x[13], 0xFD987193u, 12);
    MSTEP(MF, c, d, a, b, x[14], 0xA679438Eu, 17);
    MSTEP(MF, b, c, d, a, x[15], 0x49B40821u, 22);
    MSTEP(MG, a, b, c, d, x[1], 0xF61E2562u, 5);
    MSTEP(MG, d, a, b, c, x[6], 0xC040B340u, 9);
    MSTEP(MG, c, d, a, b, x[11], 0x265E5A51u, 14);
    MSTEP(MG, b, c, d, a, x[0], 0xE9B6C7AAu, 20);
    MSTEP(MG, a, b, c, d, x[5], 0xD62F105Du, 5);
    MSTEP(MG, d, a, b, c, x[10], 0x02441453u, 9);
    MSTEP(MG, c, d, a, b, x[15], 0xD8A1E681u, 14);
    MSTEP(MG, b, c, d, a, x[4], 0xE7D3FBC8u, 20);
    MSTEP(MG, a, b, c, d, x[9], 0x21E1CDE6u, 5);
    MSTEP(MG, d, a, b, c, x[14], 0xC33707D6u, 9);
    MSTEP(MG, c, d, a, b, x[3], 0xF4D50D87u, 14);
    MSTEP(MG, b, c, d, a, x[8], 0x455A14EDu, 20);
    MSTEP(MG, a, b, c, d, x[13], 0xA9E3E905u, 5);
    MSTEP(MG, d, a, b, c, x[2], 0xFCEFA3F8u, 9);
    MSTEP(MG, c, d, a, b, x[7], 0x676F02D9u, 14);
    MSTEP(MG, b, c, d, a, x[12], 0x8D2A4C8Au, 20);
    MSTEP(MH, a, b, c, d, x[5], 0xFFFA3942u, 4);
    MSTEP(MH, d, a, b, c, x[8], 0x8771F681u, 11);
    MSTEP(MH, c, d, a, b, x[11], 0x6D9D6122u, 16);
    MSTEP(MH, b, c, d, a, x[14], 0xFDE5380Cu, 23);
    MSTEP(MH, a, b, c, d, x[1], 0xA4BEEA44u, 4);
    MSTEP(MH, d, a, b, c, x[4], 0x4BDECFA9u, 11);
    MSTEP(MH, c, d, a, b, x[7], 0xF6BB4B60u, 16);
    MSTEP(MH, b, c, d, a, x[10], 0xBEBFBC70u, 23);
    MSTEP(MH, a, b, c, d, x[13], 0x289B7EC6u, 4);
    MSTEP(MH, d, a, b, c, x[0], 0xEAA127FAu, 11);
    MSTEP(MH, c, d, a, b, x[3], 0xD4EF3085u, 16);
    MSTEP(MH, b, c, d, a, x[6], 0x04881D05u, 23);
    MSTEP(MH, a, b, c, d, x[9], 0xD9D4D039u, 4);
    MSTEP(MH, d, a, b, c, x[12], 0xE6DB99E5u, 11);
    MSTEP(MH, c, d, a, b, x[15], 0x1FA27CF8u, 16);
    MSTEP(MH, b, c, d, a, x[2], 0xC4AC5665u, 23);
    MSTEP(MI, a, b, c, d, x[0], 0xF4292244u, 6);
    MSTEP(MI, d, a, b, c, x[7], 0x432AFF97u, 10);
    MSTEP(MI, c, d, a, b, x[14], 0xAB9423A7u, 15);
    MSTEP(MI, b, c, d, a, x[5], 0xFC93A039u, 21);
    MSTEP(MI, a, b, c, d, x[12], 0x655B59C3u, 6);
    MSTEP(MI, d, a, b, c, x[3], 0x8F0CCC92u, 10);
    MSTEP(MI, c, d, a, b, x[10], 0xFFEFF47Du, 15);
    MSTEP(MI, b, c, d, a, x[1], 0x85845DD1u, 21);
    MSTEP(MI, a, b, c, d, x[8], 0x6FA87E4Fu, 6);
    MSTEP(MI, d, a, b, c, x[15], 0xFE2CE6E0u, 10);
    MSTEP(MI, c, d, a, b, x[6], 0xA3014314u, 15);
    MSTEP(MI, b, c, d, a, x[13], 0x4E0811A1u, 21);
    MSTEP(MI, a, b, c, d, x[4], 0xF7537E82u, 6);
    MSTEP(MI, d, a, b, c, x[11], 0xBD3AF235u, 10);
    MSTEP(MI, c, d, a, b, x[2], 0x2AD7D2BBu, 15);
    MSTEP(MI, b, c, d, a, x[9], 0xEB86D391u, 21);
    w[1] = w[1] + a;
    w[4] = w[4] + d;
    w[3] = w[3] + c;
    w[2] = w[2] + b;
}

// 0x0041B5C0
extern "C" void CryptMD5Init(unsigned char *md5)
{
    unsigned int *w = (unsigned int *)md5;
    w[1] = 0x67452301u;
    w[4] = 0x10325476u;
    w[2] = 0xEFCDAB89u;
    w[3] = 0x98BADCFEu;
    w[0] = 0;
}

// len bytes of data taken in (len < 0: the text up to its NUL).
// 0x0041B5F8
extern "C" void CryptMD5Update(unsigned char *md5, unsigned char *data, int len)
{
    B3_RETAIL_FRAME(0x60);
    unsigned int *w = (unsigned int *)md5;
    unsigned int pos;
    if (len < 0) {
        len = 0;
        if (data[0] != 0) {
            len = 1;
            while (data[len] != 0)
                len++;
        }
    }
    pos = w[0] & 0x3F;
    while (len > 0) {
        md5[0x14 + pos] = *data;
        data++;
        pos++;
        w[0] = w[0] + 1;
        if (pos == 0x40) {
            _MD5Transform(md5);
            pos = 0;
        }
        len--;
    }
}

// The digest: out gets its first len bytes when len is 0x20 or less, else 32 hex digits and a NUL.
// 0x0041B6C8
extern "C" void CryptMD5Final(unsigned char *md5, unsigned char *out, int len)
{
    B3_RETAIL_FRAME(0x90);
    unsigned int *w = (unsigned int *)md5;
    unsigned int pos, bits, word = 0;
    unsigned char pad = 0x80;
    int raw, i;
    pos = w[0] & 0x3F;
    do {
        md5[0x14 + pos] = pad;
        pos++;
        pad = 0;
        if (pos == 0x40) {
            _MD5Transform(md5);
            pos = 0;
        }
    } while (pos != 0x38);
    bits = w[0];
    md5[0x51] = 0;
    md5[0x52] = 0;
    md5[0x53] = 0;
    md5[0x4D] = (unsigned char)(bits >> 5);
    md5[0x50] = (unsigned char)(bits >> 29);
    md5[0x4C] = (unsigned char)(md5[0] << 3);
    md5[0x4E] = (unsigned char)(bits >> 13);
    md5[0x4F] = (unsigned char)(bits >> 21);
    _MD5Transform(md5);
    raw = len < 0x21;
    for (i = 0; i < 0x10;) {
        if ((i & 3) == 0)
            word = w[1 + (i >> 2)];
        if (!raw) {
            *out = (unsigned char)_MD5_HexChars[(word >> 4) & 0xF];
            out++;
            *out = (unsigned char)_MD5_HexChars[word & 0xF];
            out++;
            i++;
        } else {
            if (i < len) {
                *out = (unsigned char)word;
                out++;
            }
            i++;
        }
        word = word >> 8;
    }
    if (!raw)
        *out = 0;
}

// The permutation (256 bytes) and the state set up and keyed: n rounds of 256 CRC steps over the key (n < 0: -n
// rounds on the permutation as it is, the index and the state kept); keylen < 0 the key's text length.
// 0x0041B840
extern "C" void CryptSSC2Init(unsigned char *ctx, char *key, int keylen, int n)
{
    B3_RETAIL_FRAME(0x50);
    unsigned int crc = 0, a0, v;
    int total, i, t;
    unsigned char *p, *q;
    unsigned char old;
    if (!_SSC2_Init) {
        _SSC2_Init = 1;
        CryptSSC2Init(D_01EBE220, D_004D0FF0, -1, 10);
    }
    if (n < 0) {
        n = -n;
    } else {
        for (t = 0xFF; t >= 0; t--)
            ctx[t] = (unsigned char)t;
        ctx[0x100] = 0;
        *(unsigned int *)(ctx + 0x104) = 0;
    }
    if (keylen < 0) {
        keylen = 0;
        if (key[0] != 0) {
            keylen = 1;
            while (key[keylen] != 0)
                keylen++;
        }
    }
    if (keylen <= 0)
        return;
    total = n << 8;
    for (i = 0; i < total; i++) {
        a0 = crc & 0xFF;
        p = ctx + (i & 0xFF);
        crc = crc >> 8;
        old = *p;
        a0 = a0 ^ (unsigned char)key[i % keylen];
        crc = crc ^ _Cipher_Crc32[a0];
        v = (crc & 0xFF) ^ old;
        crc = crc >> 8;
        crc = crc ^ _Cipher_Crc32[v];
        q = ctx + (crc & 0xFF);
        *p = *q;
        *q = old;
    }
}

// len bytes of data enciphered in place.
// 0x0041B9C0
extern "C" void CryptSSC2Apply(unsigned char *ctx, unsigned char *data, int len)
{
    unsigned int idx = ctx[0x100];
    unsigned int crc = *(unsigned int *)(ctx + 0x104);
    unsigned int v1;
    unsigned char *a, *b, *c;
    unsigned char sv, tv, cv;
    while (len > 0) {
        v1 = crc & 0xFF;
        a = ctx + idx;
        crc = crc >> 8;
        sv = *a;
        idx = (idx + 1) & 0xFF;
        len--;
        v1 = v1 ^ sv;
        b = ctx + idx;
        tv = *b;
        crc = crc ^ _Cipher_Crc32[v1];
        c = ctx + (crc & 0xFF);
        cv = *c;
        *b = cv;
        v1 = ((unsigned int)tv - (unsigned int)cv) & 0xFF;
        *c = tv;
        *data = (unsigned char)(*data ^ ctx[v1]);
        data++;
    }
    *(unsigned int *)(ctx + 0x104) = crc;
    ctx[0x100] = (unsigned char)idx;
}

// in (a text, then random characters) enciphered into out (outlen bytes, a NUL at the end): each character is
// kept printable (0x20-0x7E, else 0x7F) and shifted by the keystream into 0x20-0x7F; past the text random characters
// of the second cipher fill it.
// 0x0041BA60
extern "C" void CryptSSC2StringEncrypt(char *out, int outlen, char *in, char *key, int keylen, int iter)
{
    B3_RETAIL_FRAME(0x1B0);
    unsigned char *ctxa = B3_FRAME_LOCAL(unsigned char, 0);        // [C sp+0x000]
    unsigned char *c110 = B3_FRAME_LOCAL(unsigned char, 0x110);    // [C sp+0x110]
    unsigned char *c111 = B3_FRAME_LOCAL(unsigned char, 0x111);    // [C sp+0x111]
    unsigned char ch;
    *c111 = 0;
    CryptSSC2Init(ctxa, key, keylen, iter);
    CryptSSC2Init(D_01EBE220, key, keylen, -iter);
    CryptSSC2Init(D_01EBE220, (char *)D_004D1000, -1, -1);
    if (outlen >= 2) {
        do {
            if (in == 0) {
                CryptSSC2Apply(D_01EBE220, c110, 1);
                *c110 = (unsigned char)((*c110 & 0x3F) + 0x20);
            } else {
                ch = (unsigned char)*in;
                in++;
                *c110 = ch;
                if (ch == 0)
                    in = 0;
            }
            if (!((unsigned int)*c110 - 0x20 < 0x5F))
                *c110 = 0x7F;
            outlen--;
            CryptSSC2Apply(ctxa, c111, 1);
            *out = (char)((((int)*c110 + (int)(*c111 % 0x60) + 0x40) % 0x60) + 0x20);
            out++;
        } while (!(outlen < 2));
    }
    if (outlen > 0)
        *out = 0;
}

// The inverse: in deciphered into out (outlen bytes) up to a 0x7F or the end.
// 0x0041BBD8
extern "C" void CryptSSC2StringDecrypt(char *out, int outlen, char *in, char *key, int keylen, int iter)
{
    B3_RETAIL_FRAME(0x1B0);
    unsigned char *ctx = B3_FRAME_LOCAL(unsigned char, 0);        // [C sp+0x000]
    unsigned char *c110 = B3_FRAME_LOCAL(unsigned char, 0x110);   // [C sp+0x110]
    int i = 0, last;
    unsigned int s0;
    int v;
    *c110 = 0;
    CryptSSC2Init(ctx, key, keylen, iter);
    if (outlen - 1 > 0) {
        s0 = (unsigned char)in[0];
        i = 1;
        if (s0 != 0) {
            last = outlen - 1;
            for (;;) {
                CryptSSC2Apply(ctx, c110, 1);
                v = (int)s0 - ((int)(*c110 % 0x60) - 0x40);
                *out = (char)((v % 0x60) + 0x20);
                if ((signed char)*out == 0x7F)
                    break;
                out++;
                if (!(i < last))
                    break;
                s0 = (unsigned char)in[i];
                i++;
                if (s0 == 0)
                    break;
            }
        }
    }
    if (i < outlen)
        *out = 0;
}
