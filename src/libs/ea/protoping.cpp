// EA DirtySock ProtoPing, EE side (retail 0x403F98-0x404438): the stubs of DRTYSCKF.IRX's ping service `ping` (ICMP /
// UDP echo requests sent by the IRX; the responses land in the EE buffer). Written from the retail asm (decomp
// assembly/asm/ea/dirtysock.s); names [L]. Checked against retail in tests/test_ea.cpp (the RPC calls compared).
#include "ea/dirtysock.h"

extern RpcBindCtx D_01EBE1E0;   // ping resp

// A ping session with a 0x800-byte receive buffer. Retail clears the block before testing the allocation, so a failed
// RpcAlloc writes 0x854 zero bytes at address 0 [C 0x403FB8: kept].
// 0x00403F98
extern "C" ProtoPingRef *func_00403F98(void)
{
    B3_RETAIL_FRAME(0x40);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    ProtoPingRef *ref = (ProtoPingRef *)RpcAlloc(0x854);
    memset(ref, 0, 0x854);
    ref->buf = (unsigned char *)(((unsigned int)ref + 0x53) & 0xFFFFFFC0u);
    RpcBind(bind, 0x70696E67, 0x63726561);   // 'ping' 'crea'
    func_004011E0(bind, 1, 0, 0, 0, 0, 0, 0, 1, (unsigned int)&ref->id);
    return ref;
}

// 0x00404038
extern "C" void func_00404038(ProtoPingRef *ref)
{
    B3_RETAIL_FRAME(0x40);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    RpcBind(bind, 0x70696E67, 0x64657374);   // 'ping' 'dest'
    func_004011E0(bind, 0, ref->id, 0, 0, 0, 0, 0, 1, 0);
    RpcFree(ref);
}

// `requ`: a request to addr (host order) with len bytes of data; the reply word.
// 0x004040A8
extern "C" int func_004040A8(ProtoPingRef *ref, unsigned int addr, void *data, int len)
{
    B3_RETAIL_FRAME(0x80);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    int *reply = B3_FRAME_LOCAL(int, 0x20);
    RpcBind(bind, 0x70696E67, 0x72657175);   // 'ping' 'requ'
    func_004011E0(bind, 1, ref->id, (int)addr, data, len, 0, 0, 1, (unsigned int)reply);
    return *reply;
}

// As func_004040A8 with the address as DirtyAddr text.
// 0x00404140
extern "C" int ProtoPingRequest2(ProtoPingRef *ref, char *addr, void *data, int len)
{
    B3_RETAIL_FRAME(0x70);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    unsigned int *host = B3_FRAME_LOCAL(unsigned int, 0x20);
    int *reply = B3_FRAME_LOCAL(int, 0x24);
    DirtyAddrToHostAddr((unsigned char *)host, 4, addr);
    RpcBind(bind, 0x70696E67, 0x72657175);   // 'ping' 'requ'
    func_004011E0(bind, 1, ref->id, (int)*host, data, len, 0, 0, 1, (unsigned int)reply);
    return *reply;
}

// `reqs` [L: a request to a server]: as func_004040A8.
// 0x004041D8
extern "C" int func_004041D8(ProtoPingRef *ref, unsigned int addr, void *data, int len)
{
    B3_RETAIL_FRAME(0x80);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    int *reply = B3_FRAME_LOCAL(int, 0x20);
    RpcBind(bind, 0x70696E67, 0x72657173);   // 'ping' 'reqs'
    func_004011E0(bind, 1, ref->id, (int)addr, data, len, 0, 0, 1, (unsigned int)reply);
    return *reply;
}

// The `resp` callback: len bytes arrived.
// 0x00404270
extern "C" int func_00404270(int a0, int a1, int a2, int a3, int t0, int t1, int t2, int len, ProtoPingRef *ref)
{
    (void)a0, (void)a1, (void)a2, (void)a3, (void)t0, (void)t1, (void)t2;
    ref->count = len;
    ref->pending = 0;
    return 0;
}

// Takes a received response, if any: the 0x28-byte header to hdr and up to *len bytes of data to data (*len is cut to
// what arrived; each may be null), and returns the header's word at +0x18 (0 with nothing received). Then, with no
// response outstanding, at most every 6 ms starts the next `resp` (mode 1, callback func_00404270).
// 0x00404288
extern "C" int ProtoPingResponse(ProtoPingRef *ref, void *data, int *len, void *hdr)
{
    unsigned char *b;
    int r = 0;
    if (ref->count > 0) {
        b = ref->buf;
        r = *(int *)(b + 0x18);
        if (hdr)
            memcpy(hdr, b, 0x28);
        if (len) {
            if (ref->count - 0x28 < *len)
                *len = ref->count - 0x28;
            memcpy(data, ref->buf + 0x28, *len);
        }
        ref->count = 0;
        ref->time = 0;
    }
    if (ref->pending)
        return r;
    if (ref->count > 0)
        return r;
    if (ref->time && (int)(RpcElapsed() - ref->time) < 6)
        return r;
    ref->time = RpcElapsed();
    ref->pending = 1;
    if (ref->count == 0) {
        InvalidDCache(ref->buf, ref->buf + 0x7FF);
        ref->count = -1;
    }
    RpcBind(&D_01EBE1E0, 0x70696E67, 0x72657370);   // 'ping' 'resp'
    func_004011E0(&D_01EBE1E0, 1, ref->id, 0, 0, 0, ref->buf, 0x800, 0x00404270u /* func_00404270 */, (unsigned int)ref);
    return r;
}
