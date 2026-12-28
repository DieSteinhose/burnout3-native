// EA DirtySock ProtoAries, EE side (retail 0x402AC8-0x403768): the stubs of DRTYSCKF.IRX's Aries session service
// `sess` (docs/online-native.md section 1.2). The session itself (TCP, framing, SSL, RC4) runs in the IRX; these stubs
// bind the service function (RpcBind) and make the call (func_004011E0, the RPC layer's call), and keep the EE side of
// a session: its address block and its receive buffer, which the IRX fills. Written from the retail asm (decomp
// assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the asm, [L], [G]. Checked
// against retail in tests/test_ea.cpp with the RPC layer and the allocator answered by hooks (the calls compared).
//
// The RPC call (func_004011E0, [C] its uses here; names [L]): (bind, mode, handle, arg, send, sendlen, recv, recvlen,
// done, done_arg). mode: 0 plain, 1 create, 2 a send list (pairs {length, address}, a zero pair ends it), 4 status.
// done: 0 none, 1 wait for the reply (create: the reply word lands at done_arg), else a callback the RPC layer calls
// with the received length in its eighth argument and done_arg as its ninth (func_004032D8 for `recv`).
//
// A frame in the receive buffer [C ProtoAriesPeek 0x4033DC]: +0 kind, +4 code, +8 total length (header included), all
// big end first, then the body; the next frame follows at +length.
#include "ea/dirtysock.h"

// [C] each stub's own bind context (RpcBind fills it once; 16 bytes)
extern RpcBindCtx D_01EBE0D0;   // sess crea
extern RpcBindCtx D_01EBE0E0;   // sess dest
extern RpcBindCtx D_01EBE0F0;   // sess conn
extern RpcBindCtx D_01EBE100;   // sess disc
extern RpcBindCtx D_01EBE110;   // sess list
extern RpcBindCtx D_01EBE120;   // sess unli
extern RpcBindCtx D_01EBE130;   // sess stat
extern unsigned char D_01EBE140[];   // the `stat` reply (0x30 bytes, see ProtoAriesStatus)
extern RpcBindCtx D_01EBE170;   // sess send
extern RpcBindCtx D_01EBE180;   // sess recv (ProtoAriesPeek)
extern RpcBindCtx D_01EBE190;   // sess recv (ProtoAriesRecv)
extern RpcBindCtx D_01EBE1A0;   // sess secu
extern RpcBindCtx D_01EBE1B0;   // sess keys
extern char D_004E1FA8[];       // "" (an empty body)

// A session with a receive buffer of size bytes (0x1000-0x2000; anything else becomes 0x1000 or 0x2000): one block of
// 0x9C + size bytes from RpcAlloc holding the ref, the 64-aligned address block and the buffer. Null when the
// allocation or the IRX's create fails.
// 0x00402AC8
extern "C" ProtoAriesRef *ProtoAriesCreate(int size)
{
    ProtoAriesRef *ref;
    if (!(0xFFF < size))
        size = 0x1000;
    if (!(size < 0x2001))
        size = 0x2000;
    ref = (ProtoAriesRef *)RpcAlloc(size + 0x9C);
    if (!ref)
        return 0;
    memset(ref, 0, 0x9C);
    ref->size = size;
    ref->addr = (unsigned char *)(((unsigned int)ref + 0x5B) & ~0x3Fu);
    ref->rbuf = ref->addr + 0x40;
    memset(ref->addr, 0, 0x20);
    memset(ref->rbuf, 0, ref->size);
    SyncDCache(ref->addr, ref->addr + 0x20);
    SyncDCache(ref->rbuf, ref->rbuf + ref->size);
    FlushCache(0);
    RpcBind(&D_01EBE0D0, 0x73657373, 0x63726561);   // 'sess' 'crea'
    func_004011E0(&D_01EBE0D0, 1, 0, size, 0, 0, 0, 0, 1, (unsigned int)ref);
    if (!ref->id) {
        RpcFree(ref);
        ref = 0;
    }
    return ref;
}

// 0x00402C08
extern "C" void ProtoAriesDestroy(ProtoAriesRef *ref)
{
    RpcBind(&D_01EBE0E0, 0x73657373, 0x64657374);   // 'sess' 'dest'
    func_004011E0(&D_01EBE0E0, 1, ref->id, 0, 0, 0, 0, 0, 1, 0);
    RpcFree(ref);
}

// Connects to addr:port (host order) with the name text (for the IRX's own lookup; may be null); -1 when the session
// is already connected (its peer sockaddr's family is set).
// 0x00402C88
extern "C" int ProtoAriesConnect(ProtoAriesRef *ref, char *name, unsigned int addr, int port)
{
    B3_RETAIL_FRAME(0x70);
    unsigned int *list = B3_FRAME_LOCAL(unsigned int, 0x10);   // [C sp+0x10: three {length, address} pairs]
    unsigned char *sa = ref->addr;
    if (*(unsigned short *)sa)
        return -1;
    *(unsigned short *)ref->addr = 2;
    *(unsigned short *)(ref->addr + 2) = 0;
    *(unsigned int *)(ref->addr + 4) = 0;
    *(unsigned int *)(ref->addr + 8) = 0;
    *(unsigned int *)(ref->addr + 12) = 0;
    ref->addr[2] = (unsigned char)(port >> 8);
    ref->addr[3] = (unsigned char)port;
    ref->addr[7] = (unsigned char)addr;
    ref->addr[6] = (unsigned char)(addr >> 8);
    ref->addr[5] = (unsigned char)(addr >> 16);
    ref->addr[4] = (unsigned char)(addr >> 24);
    list[0] = 0x10;
    list[1] = (unsigned int)ref->addr;
    list[2] = name ? (unsigned int)strlen(name) + 1 : 0;
    list[3] = (unsigned int)name;
    list[4] = 0;
    list[5] = 0;
    SyncDCache(ref->addr, ref->addr + 0x20);
    RpcBind(&D_01EBE0F0, 0x73657373, 0x636F6E6E);   // 'sess' 'conn'
    func_004011E0(&D_01EBE0F0, 2, ref->id, name != 0, list, 0x18, 0, 0, 0, 0);
    ref->count = 0;
    return 0;
}

// 0x00402DD0
extern "C" int ProtoAriesUnconnect(ProtoAriesRef *ref)
{
    RpcBind(&D_01EBE100, 0x73657373, 0x64697363);   // 'sess' 'disc'
    func_004011E0(&D_01EBE100, 0, ref->id, 0, 0, 0, 0, 0, 0, 0);
    memset(ref->addr, 0, 0x20);
    ref->count = 0;
    return 0;
}

// Listens on addr:port (the address block's second sockaddr); -1 when the session is connected.
// 0x00402E60
extern "C" int ProtoAriesListen(ProtoAriesRef *ref, unsigned int addr, int port)
{
    unsigned char *sa = ref->addr;
    if (*(unsigned short *)sa)
        return -1;
    *(unsigned short *)(sa + 0x10) = 2;
    *(unsigned short *)(ref->addr + 0x12) = 0;
    *(unsigned int *)(ref->addr + 0x14) = 0;
    *(unsigned int *)(ref->addr + 0x18) = 0;
    *(unsigned int *)(ref->addr + 0x1C) = 0;
    ref->addr[0x12] = (unsigned char)(port >> 8);
    ref->addr[0x13] = (unsigned char)port;
    ref->addr[0x17] = (unsigned char)addr;
    ref->addr[0x16] = (unsigned char)(addr >> 8);
    ref->addr[0x15] = (unsigned char)(addr >> 16);
    ref->addr[0x14] = (unsigned char)(addr >> 24);
    SyncDCache(ref->addr, ref->addr + 0x20);
    RpcBind(&D_01EBE110, 0x73657373, 0x6C697374);   // 'sess' 'list'
    func_004011E0(&D_01EBE110, 0, ref->id, 0, ref->addr + 0x10, 0x10, 0, 0, 0, 0);
    ref->count = 0;
    return 0;
}

// Stops listening.
// 0x00402F68
extern "C" int func_00402F68(ProtoAriesRef *ref)
{
    RpcBind(&D_01EBE120, 0x73657373, 0x756E6C69);   // 'sess' 'unli'
    func_004011E0(&D_01EBE120, 0, ref->id, 0, 0, 0, 0, 0, 0, 0);
    memset(ref->addr, 0, 0x20);
    ref->count = 0;
    return 0;
}

// A status value. Every call asks the IRX first (`stat`, mode 4, waiting, the 0x30-byte reply into D_01EBE140:
// +0 state, +4 output space, +8 secure, +0xC crypto, +0x10 the peer's sockaddr, +0x20 the local one); then by
// selector: 'port' / 'addr' the peer's port / address, 'lprt' / 'ladr' the local ones (host order), 'ibuf' the bytes
// in the EE receive buffer, 'obuf', 'stat', 'secu', 'cryp' the reply words; 0 for anything else.
// 0x00402FF8
extern "C" int ProtoAriesStatus(ProtoAriesRef *ref, int sel)
{
    unsigned char *st = D_01EBE140;
    unsigned char *sa;
    RpcBind(&D_01EBE130, 0x73657373, 0x73746174);   // 'sess' 'stat'
    func_004011E0(&D_01EBE130, 4, ref->id, 0, 0, 0, st, 0x30, 1, 0);
    if (sel == 0x706F7274) {   // 'port'
        sa = st + 0x10;
    } else if (sel == 0x61646472) {   // 'addr'
        sa = st + 0x10;
        return (int)((unsigned int)sa[4] << 24 | sa[5] << 16 | sa[6] << 8 | sa[7]);
    } else if (sel == 0x6C616472) {   // 'ladr'
        sa = st + 0x20;
        return (int)((unsigned int)sa[4] << 24 | sa[5] << 16 | sa[6] << 8 | sa[7]);
    } else if (sel == 0x6C707274) {   // 'lprt'
        sa = st + 0x20;
    } else if (sel == 0x69627566) {   // 'ibuf'
        return ref->count;
    } else if (sel == 0x6F627566) {   // 'obuf'
        return *(int *)(st + 4);
    } else if (sel == 0x73746174) {   // 'stat'
        return *(int *)st;
    } else if (sel == 0x73656375) {   // 'secu'
        return *(int *)(st + 8);
    } else if (sel == 0x63727970) {   // 'cryp'
        return *(int *)(st + 0xC);
    } else {
        return 0;
    }
    return sa[2] << 8 | sa[3];
}

// Nothing to do on the EE side [C].
// 0x00403188
extern "C" void ProtoAriesUpdate(ProtoAriesRef *ref)
{
    (void)ref;
}

// Sends one frame: the 12-byte header (kind, code, total length, big end first) and len bytes of body (len < 0: the
// text's length with its NUL). Returns 0.
// 0x00403190
extern "C" int ProtoAriesSend(ProtoAriesRef *ref, int kind, int code, char *body, int len)
{
    B3_RETAIL_FRAME(0xC0);
    unsigned char *hdr = B3_FRAME_LOCAL(unsigned char, 0x10);   // [C sp+0x10]
    unsigned int *list = B3_FRAME_LOCAL(unsigned int, 0x20);    // [C sp+0x20: {12, hdr}, {len, body}, {0, 0}]
    int total;
    ProtoAriesUpdate(ref);
    if (len < 0)
        len = (int)strlen(body) + 1;
    total = len + 0xC;
    hdr[10] = (unsigned char)(total >> 8);
    hdr[0] = (unsigned char)(kind >> 24);
    hdr[1] = (unsigned char)(kind >> 16);
    hdr[2] = (unsigned char)(kind >> 8);
    hdr[3] = (unsigned char)kind;
    hdr[4] = (unsigned char)(code >> 24);
    hdr[7] = (unsigned char)code;
    list[2] = (unsigned int)(total - 0xC);
    list[3] = (unsigned int)body;
    hdr[11] = (unsigned char)total;
    hdr[8] = (unsigned char)(total >> 24);
    hdr[9] = (unsigned char)(total >> 16);
    hdr[5] = (unsigned char)(code >> 16);
    hdr[6] = (unsigned char)(code >> 8);
    list[0] = 0xC;
    list[1] = (unsigned int)hdr;
    list[4] = 0;
    list[5] = 0;
    RpcBind(&D_01EBE170, 0x73657373, 0x73656E64);   // 'sess' 'send'
    func_004011E0(&D_01EBE170, 2, ref->id, 0, list, 0, 0, 0, 0, 0);
    return 0;
}

// The `recv` callback: the IRX filled len bytes of the receive buffer.
// 0x004032D8
extern "C" int func_004032D8(int a0, int a1, int a2, int a3, int t0, int t1, int t2, int len, ProtoAriesRef *ref)
{
    (void)a0, (void)a1, (void)a2, (void)a3, (void)t0, (void)t1, (void)t2;
    ref->count = len;
    ref->off = 0;
    ref->pending = 0;
    return 0;
}

// Starts a receive into the buffer when none is pending and the buffer is used up.
static void ProtoAriesPeek_inl1(ProtoAriesRef *ref, RpcBindCtx *bind)
{
    ref->pending = 1;
    if (ref->count > 0) {
        InvalidDCache(ref->rbuf, ref->rbuf + ref->size - 1);
        ref->count = 0;
        ref->off = ref->count;
    }
    RpcBind(bind, 0x73657373, 0x72656376);   // 'sess' 'recv'
    func_004011E0(bind, 0, ref->id, 0, 0, 0, ref->rbuf, ref->size, 0x004032D8u /* func_004032D8 */, (unsigned int)ref);
}

// The next frame without taking it: *kind, *code (each may be null) and *body (may be null; the body is NUL-ended in
// place, an empty one is ""); returns the body length, or -1 when there is no frame yet (a receive is then started).
// 0x004032F8
extern "C" int ProtoAriesPeek(ProtoAriesRef *ref, int *kind, int *code, char **body)
{
    unsigned char *f;
    char *b;
    int len;
    if (!(ref->off < ref->count)) {
        if (ref->pending)
            return -1;
        if (ref->off < ref->count)
            return -1;
        ProtoAriesPeek_inl1(ref, &D_01EBE180);
        return -1;
    }
    f = ref->rbuf + ref->off;
    b = (char *)ref->rbuf + ref->off + 0xC;
    len = (int)((unsigned int)f[8] << 24 | f[9] << 16 | f[10] << 8 | f[11]) - 0xC;
    if (len > 0)
        b[len] = 0;
    else
        b = D_004E1FA8;
    if (kind)
        *kind = (int)((unsigned int)f[0] << 24 | f[1] << 16 | f[2] << 8 | f[3]);
    if (code)
        *code = (int)((unsigned int)f[4] << 24 | f[5] << 16 | f[6] << 8 | f[7]);
    if (body)
        *body = b;
    return len;
}

// Takes the next frame: as ProtoAriesPeek, the body copied to out (up to max bytes; out may be null); starts the next
// receive when the buffer is used up. Returns the body length, or -1.
// 0x004034C0
extern "C" int ProtoAriesRecv(ProtoAriesRef *ref, int *kind, int *code, char *out, int max)
{
    int len = ProtoAriesPeek(ref, kind, code, 0);
    if (len < 0)
        return len;
    if (len < max)
        max = len;
    if (out)
        memcpy(out, ref->rbuf + ref->off + 0xC, max);
    ref->off = ref->off + 0xC + len;
    if (ref->off < ref->count || ref->pending || ref->off < ref->count)
        return len;
    ProtoAriesPeek_inl1(ref, &D_01EBE190);
    return len;
}

// `secu`: secure (SSL) on or off.
// 0x00403610
extern "C" int func_00403610(ProtoAriesRef *ref, int on)
{
    RpcBind(&D_01EBE1A0, 0x73657373, 0x73656375);   // 'sess' 'secu'
    return func_004011E0(&D_01EBE1A0, 0, ref->id, on != 0, 0, 0, 0, 0, 0, 0);
}

// `keys`: the session key (len bytes at key) for the cipher.
// 0x00403690
extern "C" int func_00403690(ProtoAriesRef *ref, unsigned char *key, int len)
{
    RpcBind(&D_01EBE1B0, 0x73657373, 0x6B657973);   // 'sess' 'keys'
    return func_004011E0(&D_01EBE1B0, 0, ref->id, 0, key, len, 0, 0, 0, 0);
}

// The IRX's elapsed milliseconds (RpcElapsed).
// 0x00403720
extern "C" unsigned int func_00403720(void)
{
    return RpcElapsed();
}

// A completion callback of the http stubs [L]: the struct (its ninth argument) gets the result (a3 when <= 0, else 0)
// at +0x14 and t3 at +0xC; +8 and +4 cleared.
// 0x00403740
extern "C" int func_00403740(int a0, int a1, int a2, int result, int t0, int t1, int t2, int t3, int *state)
{
    (void)a0, (void)a1, (void)a2, (void)t0, (void)t1, (void)t2;
    state[5] = result < 1 ? result : 0;
    state[3] = t3;
    state[2] = 0;
    state[1] = 0;
    return 0;
}
