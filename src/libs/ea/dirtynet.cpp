// EA DirtySock's socket helpers (retail 0x3FFE48-0x4007D0): sockaddr text and parsing, byte order, DirtyAddr. Written
// from the retail asm (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the
// asm, [L], [G]. Checked against retail in tests/test_ea.cpp.
//
// A sockaddr here is DirtySock's 16 bytes: +0 family (u16, 2 = AF_INET), +2 port (big end first), +4 the IPv4
// address (big end first), +8 zero. Not ported here: func_00400530 (the library's debug printf: a semaphore, vsprintf
// into D_01EB5DD4, then the IRX's debug RPC 0x534E03 when the ProView debugger's signature is in RAM (func_004003F0,
// a scan of 0x80000-0xFFFFF) or scePrintf; the platform tier answers it as a log line) and func_004007D0 (an
// interrupt-time Count update that ends in `ei`, with the RPC layer).
#include "ea/dirtysock.h"

extern char D_01EB5D80[];   // SocketInAddrGetText's text (20 bytes)
extern char D_004E1F40[];   // "$%08x" (DirtyAddrFromHostAddr)
extern char D_004CEC80[];   // "dirtyaddr: output buffer too small\n"

// Compares two sockaddrs: the family difference, else NetCompare of the 6 (AF_INET) or 14 bytes after it.
// 0x003FFE48
extern "C" int SockaddrCompare(unsigned char *a, unsigned char *b)
{
    unsigned int fa = *(unsigned short *)a, fb = *(unsigned short *)b;
    if (fa != fb)
        return (int)(fa - fb);
    return NetCompare(a + 2, b + 2, fa == 2 ? 6 : 14);
}

// Parses "a.b.c.d" into sa's address bytes: decimal parts (each kept as a byte, mod 256), '.' between them, the text
// ending after the fourth. Returns 0, or -1 with the address cleared when a part is not followed by '.' (or the last
// by the end).
// 0x003FFE90
extern "C" int SockaddrInSetAddrText(unsigned char *sa, char *text)
{
    unsigned char *addr = sa + 4;
    unsigned char *p = addr;
    while (p < sa + 8) {
        unsigned char c;
        int more = p < sa + 7;
        *p = 0;
        c = (unsigned char)*text;
        while ((unsigned char)(c - '0') < 10) {
            *p = (unsigned char)(*p * 10 + (c & 0xF));
            text++;
            c = (unsigned char)*text;
        }
        if (more ? *text != '.' : *text != 0) {
            addr[2] = 0;
            addr[1] = 0;
            addr[0] = 0;
            addr[3] = 0;
            return -1;
        }
        p++;
        text++;
    }
    return 0;
}

// sa's address as "a.b.c.d" into out (outlen bytes, at least 16; else an empty text, or nothing when outlen <= 0);
// returns out, or null.
// 0x003FFF48
extern "C" char *SockaddrInGetAddrText(unsigned char *sa, char *out, int outlen)
{
    char *p = out;
    int i;
    if (outlen <= 0)
        return 0;
    if (outlen < 16) {
        *out = 0;
        return 0;
    }
    for (i = 2; i < 6; i++) {
        int b = sa[2 + i];
        if (b >= 100) {
            *p++ = (char)('0' + b / 100);
            b = b % 100;
            *p++ = (char)('0' + b / 10);
            b = b % 10;
        } else if (b >= 10) {
            *p++ = (char)('0' + b / 10);
            b = b % 10;
        }
        *p++ = (char)('0' + b);
        if (i < 5)
            *p++ = '.';
    }
    *p = 0;
    return out;
}

// The low halfword's bytes swapped (bits above it dropped; htons).
// 0x00400060
extern "C" int func_00400060(int v)
{
    return ((v >> 8) & 0xFF) | ((v & 0xFF) << 8);
}

// The word's bytes swapped (htonl).
// 0x00400078
extern "C" unsigned int SocketHtonl(unsigned int v)
{
    return (v & 0xFF) << 24 | ((v >> 8) & 0xFF) << 16 | ((v >> 16) & 0xFF) << 8 | v >> 24;
}

// ntohs.
// 0x004000B0
extern "C" int func_004000B0(int v)
{
    unsigned int u = v & 0xFFFF;
    return (int)(((u << 8) | (u >> 8)) & 0xFFFF);
}

// ntohl [C: built byte by byte into the third argument's register, every byte replaced].
// 0x004000C8
extern "C" unsigned int SocketNtohl(unsigned int v)
{
    return v << 24 | ((v >> 8) & 0xFF) << 16 | ((v >> 16) & 0xFF) << 8 | v >> 24;
}

// The address word (high byte first) as text, in one static buffer.
// 0x00400128
extern "C" char *SocketInAddrGetText(unsigned int addr)
{
    unsigned char sa[16];
    sa[7] = (unsigned char)addr;
    sa[6] = (unsigned char)(addr >> 8);
    sa[5] = (unsigned char)(addr >> 16);
    sa[4] = (unsigned char)(addr >> 24);
    SockaddrInGetAddrText(sa, D_01EB5D80, 0x14);
    return D_01EB5D80;
}

// The address word of "a.b.c.d" (0 when it is not one).
// 0x00400180
extern "C" unsigned int SocketInTextGetAddr(char *text)
{
    unsigned char sa[16];
    SockaddrInSetAddrText(sa, text);
    return (unsigned int)sa[4] << 24 | sa[5] << 16 | sa[6] << 8 | sa[7];
}

// "addr:port" into an AF_INET sockaddr (cleared first); returns SockaddrInParse2's flags.
// 0x004001C8
extern "C" int SockaddrInParse(unsigned char *sa, char *text)
{
    int addr, port, flags;
    *(unsigned short *)(sa + 2) = 0;
    *(unsigned int *)(sa + 4) = 0;
    *(unsigned int *)(sa + 8) = 0;
    *(unsigned int *)(sa + 12) = 0;
    *(unsigned short *)sa = 2;
    flags = SockaddrInParse2(&addr, &port, 0, text);
    sa[7] = (unsigned char)addr;
    sa[6] = (unsigned char)((unsigned int)addr >> 8);
    sa[3] = (unsigned char)port;
    sa[5] = (unsigned char)((unsigned int)addr >> 16);
    sa[2] = (unsigned char)(port >> 8);
    sa[4] = (unsigned char)((unsigned int)addr >> 24);
    return flags;
}

// Parses "[space]a.b.c.d[junk][:port[:port2]]": *addr the dotted address (each '.' shifts left 8, a part's digits
// are added into the low byte's place without a bound), *port and *port2 (port2 may be null) the numbers after the
// colons (0 when absent). Returns flags: 1 a nonzero address, 2 a ':' for the port, 4 a second ':'.
// 0x00400248
extern "C" int SockaddrInParse2(int *addr, int *port, int *port2, char *text)
{
    unsigned char *p = (unsigned char *)text;
    unsigned int v = 0;
    int flags;
    while ((unsigned char)(*p - 1) < 0x20)
        p++;
    if ((unsigned char)(*p - '0') < 10 || *p == '.') {
        do {
            if (*p == '.')
                v <<= 8;
            else
                v = v - (v & 0xFF) + (v & 0xFF) * 10 + (*p & 0xF);
            p++;
        } while ((unsigned char)(*p - '0') < 10 || *p == '.');
    }
    *addr = (int)v;
    flags = v ? 1 : 0;
    if (*p != ':' && *p) {
        p++;
        while (*p && *p != ':')
            p++;
    }
    v = 0;
    if (*p == ':') {
        p++;
        flags |= 2;
        while ((unsigned char)(*p - '0') < 10) {
            v = v * 10 + (*p & 0xF);
            p++;
        }
    }
    *port = (int)v;
    if (port2) {
        v = 0;
        if (*p == ':') {
            p++;
            flags |= 4;
            while ((unsigned char)(*p - '0') < 10) {
                v = v * 10 + (*p & 0xF);
                p++;
            }
        }
        *port2 = (int)v;
    }
    return flags;
}

// The IOP's elapsed-time count (RpcElapsed).
// 0x00400490
extern "C" unsigned int NetTick(void)
{
    return RpcElapsed();
}

// Compares bytes (unsigned): n of them, or with n < 0 up to a's NUL (b may be longer). The first difference, or 0.
// 0x004004B0
extern "C" int NetCompare(unsigned char *a, unsigned char *b, int n)
{
    if (n < 0) {
        for (; *a; a++, b++)
            if (*a != *b)
                return *a - *b;
        return 0;
    }
    for (; n > 0; n--, a++, b++) {
        int d = *a - *b;
        if (d)
            return d;
    }
    return 0;
}

// The address of DirtyAddr text "$xxxxxxxx" (hex after the '$', strtoul base 16 [L func_00129168]) into out's four
// bytes (high byte first); 1, or 0 when len < 4 (after the library's debug line).
// 0x00400700
extern "C" int DirtyAddrToHostAddr(unsigned char *out, int len, char *text)
{
    unsigned int v;
    if (len < 4) {
        func_00400530(D_004CEC80);
        return 0;
    }
    v = SocketNtohl((unsigned int)func_00129168(text + 1, 0, 16));
    memcpy(out, &v, 4);   // [C swl / swr: out need not be aligned]
    return 1;
}

// The DirtyAddr text of the address at in (four bytes, aligned, high byte first): "$%08x"; 1, or 0 when in is null or
// not word-aligned.
// 0x00400778
extern "C" int DirtyAddrFromHostAddr(char *out, unsigned int *in)
{
    if (!in || ((unsigned int)in & 3))
        return 0;
    sprintf(out, D_004E1F40, SocketHtonl(*in));
    return 1;
}
