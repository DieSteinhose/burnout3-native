// EA DirtySock PingManager (retail 0x40B3F8-0x40BBD0): the table of addresses LobbyApi pings (the room's users, the
// server), shared by every user of it (a reference count), over one ProtoPing session. Written from the retail asm
// (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the asm, [L], [G].
// Checked against retail in tests/test_ea.cpp.
//
// [C] A record is asked for (PingManagerPingAddress: its 'used' second set), sent at most once a second for each
// 100 ms since the last send (PingManagerUpdate: the request's text is ID=<index> ADDR=<address>), timed out four
// seconds after (state 0x2000, its callback with 0x2000), and dropped when nobody asked for it for 60 seconds (the
// last record moved into its place). A reply (ProtoPingResponse) finds its record by ID (checked against the
// address) or by address; its ping, at most 0xFFF ms, is kept and passed to the callback. Replies of kind 1 are the
// server's ICMP pings: they go to the one server callback (func_0040BA88).
#include "ea/dirtysock.h"

extern PingManager *_PingManager_pRef;   // 0x004E22A0: the one table
extern int _PingManager_iRefCount;       // 0x004E22A4
extern char D_004E22A8[];                // "ID"
extern char D_004E22B0[];                // "ADDR"
extern char D_004CFAA8[];                // "pingmanager: warning - only one server callback is supported."

// The record of addr (its 20 bytes), -1 when none.
// 0x0040B3F8
extern "C" int _PingManagerFindRecordByAddress(PingManager *pm, char *addr)
{
    B3_RETAIL_FRAME(0x50);
    unsigned int i;
    for (i = 0; i < (unsigned int)pm->count; i++) {
        if (memcmp(pm->rec[i].addr, addr, 0x14) == 0)
            return (int)i;
    }
    return -1;
}

// The record asked for longest ago (the first of them; 0 when the table is empty).
// 0x0040B478
extern "C" int _PingManagerFindRecordLRU(PingManager *pm)
{
    unsigned int n = (unsigned int)pm->count, i, age, best = 0;
    int found = 0;
    for (i = 0; i < n; i++) {
        age = (unsigned char)(pm->clock - pm->rec[i].used);
        if (best < age) {
            best = age;
            found = (int)i;
        }
    }
    return found;
}

// rec to be sent again, as asked for a second ago.
// 0x0040B4D0
extern "C" void _PingManagerInvalidateRecord(PingManager *pm, PingRecord *rec)
{
    unsigned char t = (unsigned char)(pm->clock - 1);
    rec->ping = 0x8000;
    rec->sent = t;
    rec->used = t;
}

// The clock on by the whole seconds since its last second.
// 0x0040B4F0
extern "C" void _PingManagerUpdateTimer(PingManager *pm, unsigned int now)
{
    unsigned int secs = (now - pm->ms) / 1000;
    if (secs) {
        pm->clock = (unsigned char)(pm->clock + secs);
        pm->ms = secs * 1000 + pm->ms;
    }
}

// A record's ping as its callers see it: -2 timed out, -1 none yet (0 ms or a state bit only), else the ms.
// 0x0040B530
extern "C" int _PingManagerGetPing(int ping)
{
    int v;
    if (ping & 0x2000)
        return -2;
    v = ping & 0xFFFF0FFF;
    return v ? v : -1;
}

// The table (max records), or another reference to the one there is; 0 when the allocation or the ProtoPing
// session fails.
// 0x0040B558
extern "C" PingManager *PingManagerCreate(int max)
{
    B3_RETAIL_FRAME(0x40);
    PingManager *pm;
    unsigned int t;
    int size;
    if (_PingManager_pRef) {
        _PingManager_iRefCount = _PingManager_iRefCount + 1;
        return _PingManager_pRef;
    }
    size = (max << 5) + 0x20;
    pm = (PingManager *)LobbyAlloc(size);
    if (!pm)
        return 0;
    memset(pm, 0, size);
    pm->max = max;
    t = NetTick();
    pm->ms = t;
    pm->last = t;
    pm->pp = func_00403F98();
    if (!pm->pp) {
        func_0033C890(pm);
        return 0;
    }
    _PingManager_iRefCount = 1;
    _PingManager_pRef = pm;
    return pm;
}

// One reference less; the last one closes the ProtoPing session and frees the table.
// 0x0040B608
extern "C" void PingManagerDestroy(PingManager *pm)
{
    B3_RETAIL_FRAME(0x20);
    _PingManager_iRefCount = _PingManager_iRefCount - 1;
    if (_PingManager_iRefCount > 0)
        return;
    func_00404038(pm->pp);
    func_0033C890(pm);
    _PingManager_pRef = 0;
    _PingManager_iRefCount = 0;
}

// Ages, sends and times out the records (see the top), then takes every reply ProtoPing has.
// 0x0040B650
extern "C" void PingManagerUpdate(PingManager *pm)
{
    B3_RETAIL_FRAME(0x160);
    unsigned char *hdr = B3_FRAME_LOCAL(unsigned char, 0);    // [C sp+0x00: the reply's header, its address first]
    char *buf = B3_FRAME_LOCAL(char, 0x30);                   // [C sp+0x30: the request / reply text]
    int *len = B3_FRAME_LOCAL(int, 0xB0);                     // [C sp+0xB0: the data's room]
    unsigned int now, budget, sent = 0, i;
    PingRecord *rec, *r;
    int id, idx;
    now = NetTick();
    _PingManagerUpdateTimer(pm, now);
    budget = (now - pm->last) / 100;
    for (i = 0, rec = pm->rec; i < (unsigned int)pm->count; i++, rec++) {
        if (rec->sent == pm->clock) {
            if ((unsigned char)(pm->clock - rec->used) < 0x3C) {
                _PingManagerInvalidateRecord(pm, rec);
            } else {
                memcpy(rec, &pm->rec[pm->count - 1], 0x20);
                pm->count = pm->count - 1;
            }
        }
        if ((rec->ping & 0x8000) && sent < budget) {
            buf[0] = 0;
            TagFieldSetNumber(buf, 0x80, D_004E22A8, (int)i);
            sent++;
            TagFieldSetString(buf, 0x80, D_004E22B0, rec->addr);
            ProtoPingRequest2(pm->pp, rec->addr, buf, -1);
            rec->ping = (unsigned short)((rec->ping & 0xFFF) | 0x4000);
            rec->sent = (unsigned char)(pm->clock - 1);
            rec->used = (unsigned char)(pm->clock - 1);
            pm->last = now;
        }
        if ((rec->ping & 0x4000) && (unsigned char)(pm->clock - 1 - rec->sent) == 4) {
            rec->ping = 0x2000;
            if (rec->cb)
                rec->cb(rec->addr, 0x2000, rec->arg);
        }
    }
    *len = 0x80;
    while (ProtoPingResponse(pm->pp, buf, len, hdr)) {
        if (*(int *)(hdr + 0x24) == 1 && pm->server_cb) {
            pm->server_cb((char *)hdr, *(int *)(hdr + 0x18), pm->server_arg);
            continue;
        }
        r = 0;
        id = TagFieldGetNumber(TagFieldFind(buf, D_004E22A8), 0);
        if (id >= 0 && id < pm->count && memcmp(&pm->rec[id], hdr, 0x14) == 0) {
            r = &pm->rec[id];
        } else {
            idx = _PingManagerFindRecordByAddress(pm, (char *)hdr);
            if (idx != -1)
                r = &pm->rec[idx];
        }
        if (!r)
            continue;
        if (!(*(int *)(hdr + 0x18) < 0x1000))
            *(int *)(hdr + 0x18) = 0xFFF;
        r->ping = *(unsigned short *)(hdr + 0x18);
        if (r->cb)
            r->cb((char *)hdr, *(int *)(hdr + 0x18), r->arg);
    }
}

// addr's ping as _PingManagerGetPing gives it; a new address takes a free record (or the oldest) with its callback
// and is sent at the next update.
// 0x0040B990
extern "C" int PingManagerPingAddress(PingManager *pm, char *addr, void (*cb)(char *, int, void *), void *arg)
{
    B3_RETAIL_FRAME(0x60);
    PingRecord *rec;
    int idx = _PingManagerFindRecordByAddress(pm, addr);
    if (idx != -1) {
        rec = &pm->rec[idx];
        rec->used = (unsigned char)(pm->clock - 1);
    } else {
        if (pm->count == pm->max) {
            idx = _PingManagerFindRecordLRU(pm);
        } else {
            idx = pm->count;
            pm->count = idx + 1;
        }
        rec = &pm->rec[idx];
        memcpy(rec->addr, addr, 0x14);
        rec->cb = cb;
        rec->arg = arg;
        _PingManagerInvalidateRecord(pm, rec);
    }
    return _PingManagerGetPing(rec->ping);
}

// The server's ICMP ping of addr (ProtoPing `reqs`), its replies to cb (one server callback: another one warns and
// replaces it).
// 0x0040BA88
extern "C" int func_0040BA88(PingManager *pm, unsigned int addr, void (*cb)(char *, int, void *), void *arg)
{
    B3_RETAIL_FRAME(0x50);
    if (pm->server_cb && pm->server_cb != cb)
        func_00400530(D_004CFAA8);
    pm->server_cb = cb;
    pm->server_arg = arg;
    return func_004041D8(pm->pp, addr, 0, 0);
}

// addr's record to be sent again, its address cleared (so it is not found again); 0 when there is none.
// 0x0040BB00
extern "C" int PingManagerInvalidateAddress(PingManager *pm, char *addr)
{
    B3_RETAIL_FRAME(0x30);
    int idx = _PingManagerFindRecordByAddress(pm, addr);
    if (idx == -1)
        return 0;
    _PingManagerInvalidateRecord(pm, &pm->rec[idx]);
    memset(pm->rec[idx].addr, 0, 0x14);
    return 1;
}

// 0x0040BB70
extern "C" void PingManagerInvalidateCache(PingManager *pm)
{
    B3_RETAIL_FRAME(0x40);
    unsigned int i;
    for (i = 0; i < (unsigned int)pm->count; i++)
        _PingManagerInvalidateRecord(pm, &pm->rec[i]);
}
