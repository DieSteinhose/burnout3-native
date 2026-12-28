// EA DirtySock NetConn, EE side (retail 0x401BC0-0x402AC8): the stubs of DRTYSCKF.IRX's network service `netw` (start
// the IRX and the network, list configurations, connect, status, stop) and the EE's idle handler table. Written from
// the retail asm (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the asm,
// [L], [G]. Checked against retail in tests/test_ea.cpp with the RPC layer answered by hooks (the calls compared).
//
// Most stubs keep their bind context and reply word on the stack (retail's frame, so they are guest-stack locals at
// retail's offsets here: the context's stale bytes are what RpcBind compares, and its address is what the call gets).
// The game reaches NetConnStartup, NetConnConnect, func_004022E8 ('plug') and func_00401BC8 (the MAC text) [C the
// callers in the game's asm: CGtLobbyPS2DirtySock::Prepare 0x33C000, Update 0x33B1B0]; the rest is called nowhere
// but by the library itself, or not at all.
//
// Not ported (never called, and kernel work rather than logic): the power-off handling -- func_00401F40 (the CD
// power-off callback: iWakeupThread), func_00401F60 (its interrupt handler, hand-written: ends in `ei`), func_00401FB8
// (the devctl calls that flush the HDD), func_00402058 (the power-off thread: never returns), func_004027C8 (creates
// that thread), func_00402950 (stops it) and func_004029E8 (halts).
#include "ea/dirtysock.h"

extern int _alive;                        // 0x004E1F48: RpcStartEE's started flag
extern unsigned int D_004E1F4C;           // last.47: NetConnIdle's next tick while the network is started
extern int _NETstart;                     // 0x004E1F50: NetConnStartup ran
extern int g_netw;                        // 0x004E1F54: the `netw` handle (crea's reply)
extern char D_004A5AD0[];                 // the MAC address text ("$" and 12 hex digits), empty until asked
extern unsigned char D_01EBD040[];        // the `macx` reply (16 bytes)
extern NetConnIdleSlot D_01EBD050[];      // the 16 idle handlers
extern char D_004CF020[];                 // "0123456789abcdef"
extern char D_004CF030[];                 // "netconn: ignoring add of an idle handler that is already registered\n"
extern char D_004CF078[];                 // "netconn: unable to add new idle handler as table is full\n"
extern char D_004CF0B8[];                 // "netconn: ignoring delete of an idle handler that is not registered\n"
extern char D_004CF100[];                 // "netconn: removing idle handler at shutdown\n"
extern char D_004CF130[];                 // "$USE-EXISTING$"
extern char D_004CF140[];                 // "Network startup returned error %d"
extern char D_004CF168[];                 // "netconn: warning - calling NetConnStatus() while module is not initialized\n"
extern char D_004E1F88[];                 // "" (the default parameters)
extern char D_004E1F90[];                 // "-coop"

// RpcStartEE's flag (the RPC layer's: 1 once the IRX is loaded and bound).
// 0x00401BC0
extern "C" int func_00401BC0(void)
{
    return _alive;
}

// The adaptor's MAC address as text, "$" and 12 lower-case hex digits; asked of the IRX once (`stat` 'macx'), and ""
// while the IRX has none.
// 0x00401BC8
extern "C" char *func_00401BC8(void)
{
    B3_RETAIL_FRAME(0x50);
    unsigned char *m;
    char *out = D_004A5AD0;
    if (out[0] == 0) {
        m = D_01EBD040;
        if (func_004022E8(0x6D616378, m, 0x10) > 0) {   // 'macx'
            out[0] = '$';
            out[1] = D_004CF020[m[0] >> 4];
            out[2] = D_004CF020[m[0] & 0xF];
            out[3] = D_004CF020[m[1] >> 4];
            out[4] = D_004CF020[m[1] & 0xF];
            out[5] = D_004CF020[m[2] >> 4];
            out[6] = D_004CF020[m[2] & 0xF];
            out[7] = D_004CF020[m[3] >> 4];
            out[8] = D_004CF020[m[3] & 0xF];
            out[9] = D_004CF020[m[4] >> 4];
            out[10] = D_004CF020[m[4] & 0xF];
            out[11] = D_004CF020[m[5] >> 4];
            out[12] = D_004CF020[m[5] & 0xF];
            out[13] = 0;
        }
    }
    return out;
}

// 0x00401D20
extern "C" unsigned int func_00401D20(void)
{
    return NetTick();
}

// Adds an idle handler (fn, ref): -1 when the pair is in a slot before the first free one, -2 when all 16 are taken.
// 0x00401D40
extern "C" int func_00401D40(void (*fn)(void *, unsigned int), void *ref)
{
    NetConnIdleSlot *e;
    for (e = D_01EBD050; e < D_01EBD050 + 16; e++) {
        if (e->fn == fn && e->ref == ref) {
            func_00400530(D_004CF030);
            return -1;
        }
        if (!e->fn) {
            e->fn = fn;
            e->ref = ref;
            return 0;
        }
    }
    func_00400530(D_004CF078);
    return -2;
}

// Removes the idle handler (fn, ref): -1 when it is not there.
// 0x00401DC8
extern "C" int func_00401DC8(void (*fn)(void *, unsigned int), void *ref)
{
    NetConnIdleSlot *e = D_01EBD050;
    int i;
    for (i = 0; i < 16; i++, e++) {
        if (e->fn == fn && e->ref == ref) {
            e->ref = 0;
            e->fn = 0;
            return 0;
        }
    }
    func_00400530(D_004CF0B8);
    return -1;
}

// Once the network is started, at most every 5 ticks: delivers the answered RPCs (RpcDone), then calls every idle
// handler with the tick.
// 0x00401E30
extern "C" void NetConnIdle(void)
{
    B3_RETAIL_FRAME(0x30);
    NetConnIdleSlot *e;
    int i;
    if (func_004022E8(0x6F70656E, 0, 0) != 0) {   // 'open'
        if (NetTick() < D_004E1F4C)
            return;
        D_004E1F4C = NetTick() + 5;
    }
    RpcDone();
    for (i = 15, e = D_01EBD050; i >= 0; i--, e++) {
        if (e->fn) {
            unsigned int tick = NetTick();
            e->fn(e->ref, tick);
        }
    }
}

// Clears every idle handler (the shutdown).
// 0x00401ED8
extern "C" void func_00401ED8(void)
{
    NetConnIdleSlot *e = D_01EBD050;
    int i;
    for (i = 15; i >= 0; i--, e++) {
        if (e->fn) {
            func_00400530(D_004CF100);
            e->fn = 0;
            e->ref = 0;
        }
    }
}

// Starts the IRX if needed and the `netw` service (`crea` with the parameter text; "-coop" anywhere in it stands for
// "$USE-EXISTING$"): -1 when already started, -2 when the IRX does not start, else 0.
// 0x004020F8
extern "C" int NetConnStartup(char *params)
{
    B3_RETAIL_FRAME(0x50);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    if (_NETstart)
        return -1;
    if (!params)
        params = D_004E1F88;
    if (strstr(params, D_004E1F90))
        params = D_004CF130;
    if (func_00401BC0() <= 0) {
        if (RpcStartEE(0) < 0)
            return -2;
        RpcSync();
    }
    RpcBind(bind, 0x6E657477, 0x63726561);   // 'netw' 'crea'
    func_004011E0(bind, 1, 0, 0x32383130 /* '2810' */, params, -1, 0, 0, 1, (unsigned int)&g_netw);
    _NETstart = 1;
    return 0;
}

// `list` (mode 5): the IRX's network configurations into out (count * 0x100 bytes); returns its reply.
// 0x004021D8
extern "C" int NetConnQuery(char *name, void *out, int count)
{
    B3_RETAIL_FRAME(0x70);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    int *reply = B3_FRAME_LOCAL(int, 0x20);
    RpcBind(bind, 0x6E657477, 0x6C697374);   // 'netw' 'list'
    func_004011E0(bind, 5, g_netw, 0, name, -1, out, count << 8, 1, (unsigned int)reply);
    return *reply;
}

// `star` with the configuration text at config + 0x80 (the game's CGtLobbyPS2DirtySock::Prepare passes its own
// block); returns the reply, < 0 an error (printed).
// 0x00402260
extern "C" int NetConnConnect(unsigned char *config, int unused)
{
    B3_RETAIL_FRAME(0x50);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    int *reply = B3_FRAME_LOCAL(int, 0x20);
    (void)unused;
    RpcBind(bind, 0x6E657477, 0x73746172);   // 'netw' 'star'
    func_004011E0(bind, 1, g_netw, 0, config + 0x80, -1, 0, 0, 1, (unsigned int)reply);
    if (*reply < 0)
        func_00400530(D_004CF140, *reply);
    return *reply;
}

// NetConnStatus [L]: buf (when given) is cleared first; 'open' is _NETstart; before NetConnStartup everything else is
// -1 (printed). 'onln': the `stat` 'host' reply != 0; 'conn': `stat` 'conn' (mode 5, buf / len as the reply area);
// 'host' / 'addr': `stat` of the same; 'macx': `stat` 'macx' into buf, no reply, 1; 'bbnd': bit 2 of the `stat` 'type'
// reply; 'type': that reply; 'plug': `stat` 'plug'; 'stop': `stat` 'stop'; -1 for anything else.
// 0x004022E8
extern "C" int func_004022E8(int sel, void *buf, int len)
{
    B3_RETAIL_FRAME(0x90);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    int *r20 = B3_FRAME_LOCAL(int, 0x20);
    int *r24 = B3_FRAME_LOCAL(int, 0x24);
    int *r28 = B3_FRAME_LOCAL(int, 0x28);
    int started;
    if (buf)
        memset(buf, 0, len);
    started = _NETstart;
    if (sel == 0x6F70656E)   // 'open'
        return _NETstart;
    if (started != 1) {
        func_00400530(D_004CF168);
        return -1;
    }
    if (sel == 0x6F6E6C6E) {   // 'onln'
        RpcBind(bind, 0x6E657477, 0x73746174);   // 'netw' 'stat'
        func_004011E0(bind, 1, g_netw, 0x686F7374 /* 'host' */, 0, 0, 0, 0, started, (unsigned int)r20);
        return *r20 != 0;
    }
    if (sel == 0x636F6E6E) {   // 'conn'
        RpcBind(bind, 0x6E657477, 0x73746174);
        func_004011E0(bind, 5, g_netw, 0x636F6E6E, 0, 0, buf, len, started, (unsigned int)r20);
        return *r20;
    }
    if (sel == 0x686F7374) {   // 'host'
        RpcBind(bind, 0x6E657477, 0x73746174);
        func_004011E0(bind, 1, g_netw, 0x686F7374, 0, 0, 0, 0, started, (unsigned int)r24);
        return *r24;
    }
    if (sel == 0x61646472) {   // 'addr'
        RpcBind(bind, 0x6E657477, 0x73746174);
        func_004011E0(bind, 1, g_netw, 0x61646472, 0, 0, 0, 0, started, (unsigned int)r24);
        return *r24;
    }
    if (sel == 0x6D616378) {   // 'macx'
        RpcBind(bind, 0x6E657477, 0x73746174);
        func_004011E0(bind, 5, g_netw, 0x6D616378, 0, 0, buf, len, started, 0);
        return 1;
    }
    if (sel == 0x62626E64 || sel == 0x74797065) {   // 'bbnd', 'type'
        RpcBind(bind, 0x6E657477, 0x73746174);
        func_004011E0(bind, 1, g_netw, 0x74797065, 0, 0, buf, len, started, (unsigned int)r20);
        if (sel != 0x62626E64)
            return *r20;
        *r20 = (*r20 >> 2) & 1;
        return *r20;
    }
    if (sel == 0x706C7567) {   // 'plug'
        RpcBind(bind, 0x6E657477, 0x73746174);
        func_004011E0(bind, 1, g_netw, 0x706C7567, 0, 0, 0, 0, started, (unsigned int)r28);
        return *r28;
    }
    if (sel != 0x73746F70)   // 'stop'
        return -1;
    RpcBind(bind, 0x6E657477, 0x73746174);
    func_004011E0(bind, 1, g_netw, 0x73746F70, 0, 0, 0, 0, 1, (unsigned int)r28);
    return *r28;
}

// `shut`: ends the connection. 0.
// 0x00402668
extern "C" int NetConnDisconnect(void)
{
    B3_RETAIL_FRAME(0x30);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    RpcBind(bind, 0x6E657477, 0x73687574);   // 'netw' 'shut'
    func_004011E0(bind, 1, g_netw, 0, 0, 0, 0, 0, 1, 0);
    return 0;
}

// Clears the idle handlers, disconnects, `dest`; bit 0 of flags also stops the IRX. -1 before NetConnStartup, else 0.
// 0x004026C8
extern "C" int NetConnShutdown(int flags)
{
    B3_RETAIL_FRAME(0x40);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    if (!_NETstart)
        return -1;
    func_00401ED8();
    NetConnDisconnect();
    RpcBind(bind, 0x6E657477, 0x64657374);   // 'netw' 'dest'
    func_004011E0(bind, 1, g_netw, 0, 0, 0, 0, 0, 1, 0);
    if (flags & 1)
        RpcStopEE();
    _NETstart = 0;
    return 0;
}

// Spins until ms (0: 5) of the IRX's milliseconds have passed.
// 0x00402770
extern "C" void NetConnSleep(int ms)
{
    unsigned int end;
    int n = 5;
    if (ms)
        n = ms;
    if (n <= 0)
        return;
    end = RpcElapsed() + n;
    while (RpcElapsed() < end)
        RpcElapsed();
}

// `strt` `dump` [L: a debug dump in the IRX]; returns the call's result.
// 0x00402A60
extern "C" int func_00402A60(int arg)
{
    B3_RETAIL_FRAME(0x40);
    RpcBindCtx *bind = B3_FRAME_LOCAL(RpcBindCtx, 0x10);
    RpcBind(bind, 0x73747274, 0x64756D70);   // 'strt' 'dump'
    return func_004011E0(bind, 1, 0, arg, 0, 0, 0, 0, 1, 0);
}
