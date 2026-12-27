// EA DirtySock ProtoName, EE side (retail 0x404438-0x4046F0): the stubs of DRTYSCKF.IRX's name lookup service `name`
// (the IRX resolves a host name; the EE polls). A lookup carries its own done / free functions, which ProtoNameSync
// calls through the pointers (struct members: guest code addresses, called through call_guest, so a native override
// at the address runs directly). Written from the retail asm (decomp assembly/asm/ea/dirtysock.s); names are the
// decomp's. Checked against retail in tests/test_ea.cpp (the RPC calls compared).
#include "ea/dirtysock.h"

extern RpcBindCtx D_01EBE1F0;   // name done / addr
extern RpcBindCtx D_01EBE200;   // name free
extern RpcBindCtx D_01EBE210;   // name look

// Asks the IRX whether the lookup is done (`done`, the reply into status) and, when resolved (> 0), for the address
// (`addr`). Returns status.
// 0x00404438
extern "C" int _SocketLookupDone(SocketLookup *lk)
{
    int id = lk->id;
    RpcBind(&D_01EBE1F0, 0x6E616D65, 0x646F6E65);   // 'name' 'done'
    func_004011E0(&D_01EBE1F0, 1, id, 0, 0, 0, 0, 0, 1, (unsigned int)lk);
    if (lk->status > 0) {
        RpcBind(&D_01EBE1F0, 0x6E616D65, 0x61646472);   // 'name' 'addr'
        func_004011E0(&D_01EBE1F0, 1, id, 0, 0, 0, 0, 0, 1, (unsigned int)&lk->addr);
    }
    return lk->status;
}

// 0x00404518
extern "C" void _SocketLookupFree(SocketLookup *lk)
{
    int id = lk->id;
    RpcBind(&D_01EBE200, 0x6E616D65, 0x66726565);   // 'name' 'free'
    func_004011E0(&D_01EBE200, 1, id, 0, 0, 0, 0, 0, 0, 0);
    RpcFree(lk);
}

// Starts a lookup of name (`look`, the IRX's handle into lk->id); null when the allocation fails.
// 0x004045A0
extern "C" SocketLookup *_SocketLookup(char *name, int timeout)
{
    SocketLookup *lk = (SocketLookup *)RpcAlloc(0x5C);
    if (!lk)
        return lk;
    memset(lk, 0, 0x5C);
    lk->done_fn = _SocketLookupDone;
    lk->free_fn = _SocketLookupFree;
    RpcBind(&D_01EBE210, 0x6E616D65, 0x6C6F6F6B);   // 'name' 'look'
    func_004011E0(&D_01EBE210, 1, 0, timeout, name, -1, 0, 0, 1, (unsigned int)&lk->id);
    return lk;
}

// 0x00404670
extern "C" SocketLookup *ProtoNameAsync(char *name, int timeout)
{
    return _SocketLookup(name, timeout);
}

// Looks name up and waits: polls the lookup's done function until it returns non-zero, frees it through its free
// function, and returns the address it held then (0 when not resolved, or when the allocation fails).
// 0x00404690
extern "C" unsigned int ProtoNameSync(char *name, int timeout)
{
    unsigned int addr;
    SocketLookup *lk = _SocketLookup(name, timeout);
    if (!lk)
        return 0;
    while (lk->done_fn(lk) == 0)
        ;
    addr = lk->addr;
    lk->free_fn(lk);
    return addr;
}
