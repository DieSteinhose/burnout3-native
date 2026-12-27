// EA DirtySock ProtoMangle, EE side (retail 0x403C30-0x403F98): the stubs of DRTYSCKF.IRX's peer address service
// `mngl` (EA's "demangler": the two players of a game learn each other's address and port through EA's server; the
// IRX does the exchange). Written from the retail asm (decomp assembly/asm/ea/dirtysock.s); names [L]. Checked against
// retail in tests/test_ea.cpp (the RPC calls compared).
#include "ea/dirtysock.h"

extern char D_004CF328[];   // "ProtoMangle: string parm(s) too long\n"
extern char D_004CF350[];   // "%s\n%d\n%s\n%s"
extern unsigned int D_004E1FAC;   // when func_00403E28 last asked (RpcElapsed)

// `crea` with the text "a\nport\nb\nc" (port as 16 bits; the text must fit 0x89 bytes, else printed and 0): returns
// the IRX's handle.
// 0x00403C30
extern "C" int func_00403C30(char *a, int port, char *b, char *c)
{
    B3_RETAIL_FRAME(0x120);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    char *text = B3_FRAME_LOCAL(char, 0x20);   // [C sp+0x20, up to sp+0xB0]
    int *reply = B3_FRAME_LOCAL(int, 0xB0);
    unsigned int n = (unsigned int)strlen(a);
    n += (unsigned int)strlen(b) + 5;
    n += (unsigned int)strlen(c);
    if (n + 4 < 0x8A) {
        sprintf(text, D_004CF350, a, port & 0xFFFF, b, c);
        RpcBind(bind, 0x6D6E676C, 0x63726561);   // 'mngl' 'crea'
        func_004011E0(bind, 1, 0, 0, text, -1, 0, 0, 1, (unsigned int)reply);
        return *reply;
    }
    printf(D_004CF328);
    return 0;
}

// 0x00403D38
extern "C" int func_00403D38(int id)
{
    B3_RETAIL_FRAME(0x40);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    RpcBind(bind, 0x6D6E676C, 0x64657374);   // 'mngl' 'dest'
    return func_004011E0(bind, 0, id, 0, 0, 0, 0, 0, 0, 0);
}

// `conn` with arg and the text (its length to the NUL).
// 0x00403DA0
extern "C" int func_00403DA0(int id, int arg, char *text)
{
    B3_RETAIL_FRAME(0x60);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    RpcBind(bind, 0x6D6E676C, 0x636F6E6E);   // 'mngl' 'conn'
    return func_004011E0(bind, 0, id, arg, text, -1, 0, 0, 0, 0);
}

// Nothing to do on the EE side [C].
// 0x00403E20
extern "C" void func_00403E20(int id)
{
    (void)id;
}

// `cmpl` (mode 5, a 16-byte reply area), at most every 100 ms (else 0): the reply word; when it is 1 and both are
// given, *addr and *port get the area's first two words.
// 0x00403E28
extern "C" int func_00403E28(int id, int *addr, int *port)
{
    B3_RETAIL_FRAME(0x90);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    int *area = B3_FRAME_LOCAL(int, 0x20);
    int *reply = B3_FRAME_LOCAL(int, 0x30);
    if (RpcElapsed() - D_004E1FAC < 100u)
        return 0;
    D_004E1FAC = RpcElapsed();
    RpcBind(bind, 0x6D6E676C, 0x636D706C);   // 'mngl' 'cmpl'
    func_004011E0(bind, 5, id, 0, 0, 0, area, 0x10, 1, (unsigned int)reply);
    if (*reply != 1)
        return *reply;
    if (addr && port) {
        *addr = area[0];
        *port = area[1];
    }
    return *reply;
}

// `rept` (kind 0 or 1 in the top byte, value's low 24 bits): 0, or -1 for another kind.
// 0x00403F00
extern "C" int func_00403F00(int id, unsigned int kind, int value)
{
    B3_RETAIL_FRAME(0x50);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    if (!(kind < 2))
        return -1;
    RpcBind(bind, 0x6D6E676C, 0x72657074);   // 'mngl' 'rept'
    func_004011E0(bind, 0, id, (int)(kind << 24 | (value & 0xFFFFFF)), 0, 0, 0, 0, 0, 0);
    return 0;
}
