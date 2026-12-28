// EA DirtySock ProtoHttp, EE side (retail 0x403768-0x403C30): the stubs of DRTYSCKF.IRX's HTTP service `htps` (create,
// destroy, get, post, info, and the data receive into the EE buffer, whose completion callback func_00403740 is in
// protoaries.cpp beside the `sess` ones). The transfer itself runs in the IRX. Written from the retail asm (decomp
// assembly/asm/ea/dirtysock.s); names [L]. Checked against retail in tests/test_ea.cpp (the RPC calls compared).
#include "ea/dirtysock.h"

extern RpcBindCtx D_01EBE1C0;   // htps info
extern RpcBindCtx D_01EBE1D0;   // htps data

// A transfer with a 0x1000-byte receive buffer; null when the allocation or the IRX's create fails.
// 0x00403768
extern "C" ProtoHttpRef *func_00403768(void)
{
    B3_RETAIL_FRAME(0x50);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    int *reply = B3_FRAME_LOCAL(int, 0x20);
    ProtoHttpRef *ref;
    *reply = 0;
    ref = (ProtoHttpRef *)RpcAlloc(0x105C);
    if (!ref)
        return 0;
    memset(ref, 0, 0x5C);
    ref->size = 0x1000;
    ref->buf = (unsigned char *)(((unsigned int)ref + 0x5B) & ~0x3Fu);
    RpcBind(bind, 0x68747073, 0x63726561);   // 'htps' 'crea'
    func_004011E0(bind, 1, 0, 0x1000, 0, 0, 0, 0, 1, (unsigned int)reply);
    if (*reply) {
        ref->id = *reply;
        return ref;
    }
    RpcFree(ref);
    return 0;
}

// 0x00403830
extern "C" void func_00403830(ProtoHttpRef *ref)
{
    B3_RETAIL_FRAME(0x40);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    RpcBind(bind, 0x68747073, 0x64657374);   // 'htps' 'dest'
    func_004011E0(bind, 0, ref->id, 0, 0, 0, 0, 0, 1, 0);
    RpcFree(ref);
}

// Nothing to do on the EE side [C].
// 0x004038A0
extern "C" void func_004038A0(ProtoHttpRef *ref)
{
    (void)ref;
}

// `get ` url (arg: the IRX's fourth word [G]); the buffer is marked empty (off = count = 1) so the next receive asks
// for data. Returns the reply.
// 0x004038A8
extern "C" int func_004038A8(ProtoHttpRef *ref, char *url, int arg)
{
    B3_RETAIL_FRAME(0x80);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    int *reply = B3_FRAME_LOCAL(int, 0x20);
    int n;
    *reply = 0;
    RpcBind(bind, 0x68747073, 0x67657420);   // 'htps' 'get '
    n = (int)strlen(url);
    func_004011E0(bind, 1, ref->id, arg, url, n + 1, 0, 0, 1, (unsigned int)reply);
    ref->off = 1;
    ref->count = 1;
    ref->result = 0;
    return *reply;
}

// `info` sel: the reply word.
// 0x00403950
extern "C" int func_00403950(ProtoHttpRef *ref, int sel)
{
    B3_RETAIL_FRAME(0x60);
    int *reply = B3_FRAME_LOCAL(int, 0x10);
    *reply = 0;
    RpcBind(&D_01EBE1C0, 0x68747073, 0x696E666F);   // 'htps' 'info'
    func_004011E0(&D_01EBE1C0, 1, ref->id, sel, 0, 0, 0, 0, 1, (unsigned int)reply);
    return *reply;
}

// Takes between min (at least 1) and max bytes of received data into out (may be null), both limited to the buffer's
// size: the count, 0 when fewer than min are there (or max <= 0). With the buffer used up and no receive pending it
// starts one (`data`, callback func_00403740) and returns the last result (0 while the transfer goes on, < 0 at its end
// or on an error).
// 0x004039E0
extern "C" int func_004039E0(ProtoHttpRef *ref, char *out, int min, int max)
{
    int n;
    if (!(ref->off < ref->count)) {
        if (!ref->pending && !(ref->off < ref->count)) {
            ref->pending = 1;
            if (ref->count > 0) {
                InvalidDCache(ref->buf, ref->buf + ref->size - 1);
                ref->count = 0;
                ref->off = ref->count;
            }
            RpcBind(&D_01EBE1D0, 0x68747073, 0x64617461);   // 'htps' 'data'
            func_004011E0(&D_01EBE1D0, 0, ref->id, 0, 0, 0, ref->buf, ref->size, 0x00403740u /* func_00403740 */,
                          (unsigned int)ref);
        }
        return ref->result;
    }
    if (max <= 0)
        return 0;
    if (!(0 < min))
        min = 1;
    if (max < min)
        max = min;
    if (ref->size < min)
        min = ref->size;
    if (ref->size < max)
        max = ref->size;
    n = ref->count - ref->off;
    if (n < min)
        return 0;
    if (max < n)
        n = max;
    if (out)
        memcpy(out, ref->buf + ref->off, n);
    ref->off = ref->off + n;
    return n;
}

// `post` (mode 3: the url and the body, each with its NUL, as a send list; the url's length in the fourth word); the
// buffer is marked empty as after a get. Returns the reply.
// 0x00403B58
extern "C" int func_00403B58(ProtoHttpRef *ref, char *url, char *body)
{
    B3_RETAIL_FRAME(0xA0);
    unsigned int *list = B3_FRAME_LOCAL(unsigned int, 0x10);   // [C sp+0x10: {length, url}, {length, body}, {0, 0}]
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x30);
    int *reply = B3_FRAME_LOCAL(int, 0x40);
    *reply = 0;
    list[0] = (unsigned int)strlen(url) + 1;
    list[1] = (unsigned int)url;
    list[2] = (unsigned int)strlen(body) + 1;
    list[3] = (unsigned int)body;
    list[4] = 0;
    list[5] = 0;
    RpcBind(bind, 0x68747073, 0x706F7374);   // 'htps' 'post'
    func_004011E0(bind, 3, ref->id, (int)list[0], list, 0, 0, 0, 1, (unsigned int)reply);
    ref->off = 1;
    ref->count = 1;
    ref->result = 0;
    return *reply;
}
