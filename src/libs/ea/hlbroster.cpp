// EA DirtySock HLBApi's roster (retail 0x416AD8-0x418618): the high-level buddy list over BuddyApi. The roster (the
// block HLBApiCreate makes, HLBRoster) holds BuddyApi's entries in a DispList; each entry has an HLB side (HLBud, 0x14
// bytes, made on demand) with a list of messages. Here: the roster's debug dump, the connect and op callbacks, the
// buddies' construction, adding, changing and removing, the temp buddies, the message list's add and age-out, the
// sort callbacks, and BuddyApi's message and change callbacks. Written from the retail asm (decomp
// assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the asm. Checked against retail
// in tests/test_ea.cpp.
#include "ea/dirtysock.h"

extern char D_004D07C0[];   // "LL dude missing HLB ptr %s"
extern char D_004D07E0[];   // "HL bud, has ptr but not to LL bud %s"
extern char D_004D0808[];   // "Op State is now  %d \n"
extern char D_004D0820[];   // "**** *** ***** The server has disconnected \n"
extern char D_004D0850[];   // "ConnectionCallback - Unknown iKind %d\n"
extern char D_004D0878[];   // "ConnectionCallback --Connected\n"
extern char D_004D0898[];   // "Received unknown response '%c%c%c%c'"
extern char D_004D08C0[];   // "***Connect Callback -- connect state now %d"
extern char D_004D0910[];   // "Op Add/Del/Find Failed: %s  code=%d "
extern char D_004D0938[];   // "Send/Brodcast msg Failed: %s  code=%d "
extern char D_004D0960[];   // " ERROR: ignoring unexpected op callback message"
extern char D_004D0990[];   // "*****\n***Got Response msgType:%d, last opState is now %d \n"
extern char D_004D09D0[];   // "New op started, but, old Op still pending\n"
extern char D_004D0A00[];   // "BARF BARF, counted buddy not there \n"
extern char D_004D0A28[];   // "ERROR: msg, but bud or msg list is null:%s: \n"
extern char D_004D0A58[];   // "Msg, added=%d, cnt=%d, text=%d\n"
extern char D_004D0A78[];   // "Changing buddy %s type=%d \n"
extern char D_004D0A98[];   // "Add/c buddy %s type=%d \n"
extern char D_004D0AB8[];   // "Not Present"
extern char D_004D0AC8[];   // "Warning: Unknown message type '%c%c%c%c' received.\n"
extern char D_004E2588[];   // the message's tag for its "is this a new one" number
extern char D_004E2590[];   // the message's tag for the sender's name

// BuddyApiCreate is given the roster's own (stored) allocator and free: its prototype is here, so that the generator
// takes them as guest function pointers (a stored one cannot be passed through a host function pointer).
extern "C" unsigned char *BuddyApiCreate(void *(*alloc)(int), void (*free)(void *), char *a, char *b);
extern char D_004D0B00[];   // "ERROR: Cannot have more than one msg callback"
extern char D_004D0B30[];   // "ERROR: Cannot have more than one buddy change callback"
extern char D_004D0B68[];   // "ERROR: Cannot have more than one GI  callback"
extern char D_004D0B98[];   // (the presence callback's)
extern char D_004E2580[];   // BuddyApi's debug tag
extern char D_004E2598[];   // HLBApi's BuddyApiConfig texts
extern char D_004E25A0[];

// The BuddyApi entry's fields [C each use].
#define API_FLAGS(a) (*(int *)((a) + 0xF8))
#define API_HUD(a) (*(HLBud **)((a) + 0x100))

// Each buddy of the roster's list checked: an entry without its HLB side, or whose HLB side points elsewhere, is
// reported (the debug text).
// 0x00416AD8
extern "C" void func_00416AD8(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x60);
    int i, n;
    unsigned char *api;
    HLBud *hud;
    n = func_0040A5D0(r->buddies);
    for (i = 0; i < n; i++) {
        api = (unsigned char *)DispListIndex(r->buddies, i);
        hud = API_HUD(api);
        if (hud == 0)
            func_00416A48(r, D_004D07C0, api);
        else if (hud->api != api)
            func_00416A48(r, D_004D07E0, api);
    }
}

// The op state set (-1 for none) and told.
// 0x00416B88
extern "C" void func_00416B88(HLBRoster *r, int op)
{
    B3_RETAIL_FRAME(0x10);
    if (op == 0)
        r->op = -1;
    else
        r->op = op;
    func_00416A48(r, D_004D0808, r->op);
}

// A buddy's HLB side destroyed: its messages, then the block.
// 0x00416D40
extern "C" void _HLBDestroyBuddy(HLBud *b)
{
    B3_RETAIL_FRAME(0x20);
    if (b == 0)
        return;
    _HLBMsgListDestroy(b);
    b->roster->free(b);
}

// Every buddy destroyed (last first), BuddyApi's list flushed, the counters cleared.
// 0x00416D80
extern "C" void _HLBRosterDestroy(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x30);
    int i;
    if (r == 0)
        return;
    for (i = HLBListGetBuddyCount(r) - 1; i >= 0; i--)
        _HLBDestroyBuddy(HLBListGetBuddyByIndex(r, i));
    BuddyApiFlush(r->api);
    r->msgs = 0;
    r->buddies = 0;
}

// The temp buddies' list emptied and destroyed (none when there is no list).
// 0x00416DF0
extern "C" void func_00416DF0(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x30);
    int i;
    void *item;
    if (r == 0)
        return;
    if (r->temp == 0)
        return;
    for (i = _listGetCount(r->temp) - 1; i >= 0; i--) {
        item = DispListDelByIndex(r->temp, i);
        if (item)
            r->free(item);
    }
    _listDestroy(r->temp);
}

// A buddy asked for before the connection is up: a 0x28-byte item (the name, 0x21 bytes, and at +0x24 the flags) kept
// in the temp list.
// 0x00416E78
extern "C" void func_00416E78(HLBRoster *r, char *name, int flags)
{
    B3_RETAIL_FRAME(0x50);
    unsigned char *item;
    if (r == 0)
        return;
    if (r->temp == 0)
        return;
    item = (unsigned char *)r->alloc(0x28);
    strncpy((char *)item, name, 0x21);
    *(int *)(item + 0x24) = flags;
    _listItemAdd(r->temp, item);
}

// The temp buddies (last first) made real: flagged as the item's flags say, then removed and freed.
// 0x00416EF8
extern "C" void func_00416EF8(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x40);
    int i;
    unsigned char *item;
    if (r == 0)
        return;
    if (r->temp == 0)
        return;
    for (i = _listGetCount(r->temp) - 1; i >= 0; i--) {
        item = (unsigned char *)DispListIndex(r->temp, i);
        if (item == 0)
            continue;
        HLBListFlagTempBuddy(r, (char *)item, *(int *)(item + 0x24));
        DispListDelByIndex(r->temp, i);
        r->free(item);
    }
}

// BuddyApi's connect event: the 'auth' result codes and the 'conn' states set the roster's connect state (1 connecting,
// 2 connected, 3 .. 7 the failures); a state other than 1 empties the roster, and on 2 the buddies are fetched and the
// temp ones made real; the user's callback hears the state. [C a code that does not fit the jump table, or a kind
// that is neither, is reported.]
// 0x00416F98
extern "C" void _HLBConnectCallback(void *unused, HLBEvent *ev, HLBRoster *r)
{
    B3_RETAIL_FRAME(0xB0);
    char *buf = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    int code;
    int c;
    if (ev->kind == 0x61757468) {   // 'auth'
        code = ev->result;
        if (code == 0x6861636B) {   // 'hack'
            r->state = 6;
        } else if (code > 0x6861636B) {
            if (code == 0x6D737263) {   // 'msrc'
                r->state = 6;
            } else if (code > 0x6D737263) {
                if (code == 0x6E657477)   // 'netw'
                    r->state = 5;
                else if (code == 0x75736572)   // 'user'
                    r->state = 4;
                else
                    r->state = 6;
            } else {
                r->state = 6;
            }
        } else if (code == ev->kind) {   // 'auth'
            r->state = 3;
        } else if (ev->kind < code) {
            r->state = 6;
        } else if (code == 0) {
            if (r->state == 1) {
                func_00416A48(r, D_004D0878);
                r->state = 2;
            }
        } else {
            r->state = 6;
        }
    } else if (ev->kind == 0x636F6E6E) {   // 'conn'
        code = ev->code4;
        if ((unsigned int)code < 7) {
            switch (code) {
            case 1:
                r->state = 1;
                break;
            case 2:
            case 4:
                r->state = 5;
                break;
            case 3:
                r->state = 7;
                break;
            case 6:
                if (r->state == 2) {
                    r->state = 0;
                    func_00416A48(r, D_004D0820);
                }
                break;
            default:
                break;
            }
        } else {
            func_00416A48(r, D_004D0850, code);
            r->state = 6;
        }
    } else {
        c = (signed char)*(unsigned char *)ev;
        sprintf(buf, D_004D0898, c < 0 ? -1 : 0, c < 0 ? -1 : 0, c < 0 ? -1 : 0, c);
        func_00416A48(r, buf);
    }
    func_00416A48(r, D_004D08C0, r->state);
    if (r->state == 1)
        return;
    _HLBRosterDestroy(r);
    if (r->state == 2) {
        r->up = 1;
        r->op = 0;
        r->buddies = func_00414AD8(r->api, func_00417460, r);
        func_00416EF8(r);
    }
    if (r->conn_cb)
        r->conn_cb(r, 1, r->state, r->conn_arg);
}

// BuddyApi's op reply (add, delete, find, send, broadcast, invite, ...): a failure code is reported, 'full' (a list
// full) becomes -5, the roster's op result is set from the code (-0x3E7 for -1), and the pending op's callback is
// called once with the op and the code.
// 0x004171F8
extern "C" void _HLBOpCallback(void *unused, HLBEvent *ev, HLBRoster *r)
{
    B3_RETAIL_FRAME(0x40);
    int skip = 0;
    switch (ev->kind) {
    case 0x65707374:   // 'epst'
    case 0x61646475:   // 'addu'
    case 0x64656C75:   // 'delu'
    case 0x696E7674:   // 'invt'
    case 0x67696E76:   // 'ginv'
    case 0x75736572:   // 'user'
        if (ev->result != 0)
            func_00416A48(r, D_004D0910, ev->text, ev->result);
        if (ev->result == 0x66756C6C)   // 'full'
            ev->result = -5;
        break;
    case 0x62726463:   // 'brdc'
    case 0x73656E64:   // 'send'
        if (ev->result != 0)
            func_00416A48(r, D_004D0938, ev->text, ev->result);
        if (ev->result == 0x66756C6C)
            ev->result = -5;
        skip = r->f_B4 == 0;
        break;
    default:
        func_00416A48(r, D_004D0960);
        skip = 1;
        break;
    }
    if (!skip) {
        r->op = ev->result != -1 ? ev->result : -0x3E7;
        func_00416A48(r, D_004D0990, _msgTypeToOp(ev->kind), r->op);
    }
    if (r == 0)
        return;
    if (r->op_cb) {
        r->op_cb(r, _msgTypeToOp(ev->kind), ev->result, r->op_arg);
        r->op_cb = 0;
    }
}

// A BuddyApi entry's HLB side made (0x14 bytes: its message list, the roster, the entry), and the entry pointed at it.
// An entry that has one already gives it back; none for no entry.
// 0x004173D8
extern "C" HLBud *_constructHLBud(HLBRoster *r, unsigned char *api)
{
    B3_RETAIL_FRAME(0x40);
    HLBud *b;
    if (api == 0)
        return 0;
    if (API_HUD(api))
        return API_HUD(api);
    b = (HLBud *)r->alloc(0x14);
    memset(b, 0, 0x14);
    b->msgs = _listCreate();
    b->roster = r;
    b->api = api;
    API_HUD(api) = b;
    return b;
}

// The list BuddyApi gave (the roster's buddies) walked: an entry gets its HLB side if it has none, one flagged 0x8000
// is told to the buddy callback; then the roster's change signal and its debug dump.
// 0x00417460
extern "C" void func_00417460(void *unused0, void *unused1, HLBRoster *r)
{
    B3_RETAIL_FRAME(0x50);
    int i, n, flags;
    unsigned char *api;
    n = HLBListGetBuddyCount(r);
    for (i = 0; i < n; i++) {
        api = (unsigned char *)DispListIndex(r->buddies, i);
        if (api != 0 && API_HUD(api) == 0)
            _constructHLBud(r, api);
        flags = API_FLAGS(api);
        if (flags & 0x8000) {
            if (r->bud_cb)
                r->bud_cb(r, API_HUD(api), 1, r->bud_arg);
        }
    }
    _signalBuddyListChanged((BuddyRoster *)r);
    func_00416AD8(r);
}

// An op started: the callback and its argument are kept for the reply; the buddy asked for is looked up and its
// BuddyApi entry given (none when it is not in the list).
// 0x00417530
extern "C" HLBud *func_00417530(HLBRoster *r, char *name, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x50);
    HLBud *b;
    if (r->op == -1)
        func_00416A48(r, D_004D09D0);
    r->op_cb = cb;
    r->op_arg = arg;
    b = HLBListGetBuddyByName(r, name);
    if (b == 0)
        return 0;
    return (HLBud *)b->api;
}

// A buddy added to BuddyApi with the entry given (a 0x108-byte copy of each of the two entries): found in BuddyApi's
// list by the second one's name; when the first's flags are 0x100000 (a temp one) and the second's have 0x204, that
// bit is dropped from both; BuddyApi is asked to add the second entry; on success the buddy's HLB side is made.
// 0x004175B0
extern "C" HLBud *func_004175B0(HLBRoster *r, unsigned char *a, unsigned char *b)
{
    B3_RETAIL_FRAME(0x270);
    unsigned char *e0 = B3_FRAME_LOCAL(unsigned char, 0);       // [C sp+0x000]
    unsigned char *e1 = B3_FRAME_LOCAL(unsigned char, 0x110);   // [C sp+0x110]
    unsigned char *found;
    int err;
    memcpy(e0, a, 0x108);
    memcpy(e1, b, 0x108);
    found = BuddyApiFind(r->api, e1);
    if (found) {
        int f0 = API_FLAGS(e0), f1 = API_FLAGS(e1);
        if (f0 == f1)
            return _constructHLBud(r, found);
        if ((f0 & 0x100000) && (f1 & 0x204)) {
            API_FLAGS(e1) = f1 & 0xFFEFFFFF;
            API_FLAGS(found) = API_FLAGS(found) & 0xFFEFFFFF;
        }
    }
    err = BuddyApiAdd(r->api, e1, _HLBOpCallback, r, r->f_AC);
    func_00416B88(r, err);
    if (err != 0)
        return 0;
    if (found)
        return 0;
    found = BuddyApiFind(r->api, e1);
    return _constructHLBud(r, found);
}

// A buddy removed (flags: which kinds of entry, 0x100000 a temp one): -4 unless connected; the entry must be in the list
// with one of the flags; -1 when an op is pending; the callback kept; BuddyApi asked to delete (a temp one's entry
// gets 0x800000); when it is gone from the list the HLB side is destroyed; a temp one tells the op callback 'delu'.
// 0x004177F8
extern "C" int _HLBListRemoveBuddy(HLBRoster *r, char *name, int flags, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x1C0);
    unsigned char *e = B3_FRAME_LOCAL(unsigned char, 0);       // [C sp+0x000]
    char *nm = B3_FRAME_LOCAL(char, 0x110);                    // [C sp+0x110]
    HLBEvent *ev = B3_FRAME_LOCAL(HLBEvent, 0x120);            // [C sp+0x120]
    HLBud *b;
    int ok = 1, err = 0;
    if (HLBApiGetConnectState(r) != 2)
        return -4;
    memset(e, 0, 0x108);
    strncpy((char *)e, name, 0x21);
    API_FLAGS(e) = flags;
    b = HLBListGetBuddyByName(r, name);
    if (b)
        ok = (API_FLAGS(e) & API_FLAGS(b->api)) != 0;
    else
        ok = 0;
    if (!ok)
        return err;
    if (r->op == -1)
        return -1;
    if (cb) {
        r->op_cb = cb;
        r->op_arg = arg;
    }
    strncpy(nm, (char *)b->api, 0x10);
    if (flags == 0x100000)
        API_FLAGS(e) = API_FLAGS(e) | 0x800000;
    err = BuddyApiDel(r->api, e, _HLBOpCallback, r, r->f_AC);
    func_00416B88(r, err);
    if (err != 0)
        return err;
    if (BuddyApiFind(r->api, (unsigned char *)nm) == 0) {
        if (b)
            _HLBDestroyBuddy(b);
    }
    if (flags == 0x100000) {
        ev->result = 0;
        ev->kind = 0x64656C75;   // 'delu'
        ev->text = 0;
        _HLBOpCallback(r->api, ev, r);
    }
    _signalBuddyListChanged((BuddyRoster *)r);
    return err;
}

// The first buddy that func_00418FA8 says is a temp one removed (0 when one was, -5 when none).
// 0x004179A8
extern "C" int _removeFirstTempBuddy(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x50);
    int i, n;
    HLBud *b;
    n = HLBListGetBuddyCount(r);
    for (i = 0; i < n; i++) {
        b = HLBListGetBuddyByIndex(r, i);
        if (func_00418FA8(b)) {
            _HLBListRemoveBuddy(r, (char *)b->api, 0x100000, 0, 0);
            return 0;
        }
    }
    return -5;
}

// The buddies whose entry has any of the mask's flags counted (a missing buddy is reported).
// 0x00417A48
extern "C" int _countBuddies(HLBRoster *r, int mask)
{
    B3_RETAIL_FRAME(0x70);
    int i, n, count = 0;
    HLBud *b;
    n = HLBListGetBuddyCount(r);
    for (i = 0; i < n; i++) {
        b = HLBListGetBuddyByIndex(r, i);
        if (b == 0) {
            func_00416A48(r, D_004D0A00);
        } else if (b->api) {
            if (API_FLAGS(b->api) & mask)
                count++;
        }
    }
    return count;
}

// Flag 0x20000 cleared on every buddy's entry.
// 0x00417B00
extern "C" void func_00417B00(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x50);
    int i, n;
    HLBud *b;
    n = HLBListGetBuddyCount(r);
    for (i = 0; i < n; i++) {
        b = HLBListGetBuddyByIndex(r, i);
        if (b)
            API_FLAGS(b->api) = API_FLAGS(b->api) & 0xFFFDFFFF;
    }
}

// Is there room for another of this kind (0x100000 a temp one: the oldest temp one is dropped to make room, 0x200 and
// 4 against their limits)?
// 0x00417B88
extern "C" int _canAddBuddy(HLBRoster *r, int type)
{
    B3_RETAIL_FRAME(0x30);
    if (type == 0x100000) {
        if (!(_countBuddies(r, 0x100000) < r->max_temp)) {
            if (_removeFirstTempBuddy(r) != 0)
                return 0;
        }
    }
    if (type == 0x200) {
        if (!(_countBuddies(r, 0x200) < r->max200))
            return 0;
    }
    if (type == 4)
        return _countBuddies(r, 4) < r->max4;
    return 1;
}

// The index of the buddy's oldest message (the lowest time at +0xC; with flag only the ones with bit 0 of +0x10), -1
// for none; its time is stored in *out (left alone when there is none).
// 0x00417C40
extern "C" int _MsgListGetOldestMsgForBuddy(HLBud *b, int flag, unsigned int *out)
{
    B3_RETAIL_FRAME(0x80);
    int i, n, best = -1;
    unsigned int least = 0xFFFFFFFF;
    HLBMsg *m;
    if (b == 0)
        return -1;
    if (b->msgs == 0)
        return -1;
    n = _listGetCount(b->msgs);
    for (i = 0; i < n; i++) {
        m = (HLBMsg *)_listItemGetByIndex(b->msgs, i);
        if (m == 0)
            continue;
        if (flag && !(m->flags & 1))
            continue;
        if (m->time < least) {
            least = m->time;
            best = i;
        }
    }
    if (!(0xFFFFFFFE < least))
        *out = least;
    else
        *out = *out;
    return best;
}

// The oldest message over all buddies (a: only the temp ones; b: only the flagged messages) deleted: 0 when one was,
// -1 when none.
// 0x00417D50
extern "C" int _HLBMsgListDeleteOldestMsg(HLBRoster *r, int a, int b)
{
    B3_RETAIL_FRAME(0xB0);
    unsigned int *t = B3_FRAME_LOCAL(unsigned int, 0);   // [C sp+0x00]
    int *result = B3_FRAME_LOCAL(int, 4);                // [C sp+0x04]
    unsigned int least = 0xFFFFFFFF;
    HLBud *bud = 0, *cur;
    int bestidx = -1, idx, i, n;
    *t = 0xFFFFFFFF;
    n = HLBListGetBuddyCount(r);
    *result = -1;
    for (i = 0; i < n; i++) {
        cur = HLBListGetBuddyByIndex(r, i);
        if (a && !func_00418FA8(cur))
            continue;
        idx = _MsgListGetOldestMsgForBuddy(cur, b, t);
        if (idx >= 0) {
            if (least < *t)
                continue;
            least = *t;
            bud = cur;
            bestidx = idx;
        }
    }
    if (bud) {
        *result = 0;
        HLBMsgListDelete(bud, bestidx);
    }
    return *result;
}

// Room made for a message: the oldest one deleted, trying the temp flagged ones, the temp ones, the flagged ones, then
// any.
// 0x00417E78
extern "C" int _HLBMsgListJettisonOldMsg(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x20);
    int v;
    v = _HLBMsgListDeleteOldestMsg(r, 1, 1);
    if (v) {
        v = _HLBMsgListDeleteOldestMsg(r, 1, 0);
        if (v) {
            v = _HLBMsgListDeleteOldestMsg(r, 0, 1);
            if (v)
                v = _HLBMsgListDeleteOldestMsg(r, 0, 0);
        }
    }
    return v;
}

// A chat message from the buddy called name added to its list (a copy of the event's 0x18 bytes and of its text): the
// buddy's number from the message ("is this one new") decides the temp flag; a buddy that is a temp one (or has a
// pending op) keeps its list emptied first unless the message is new; when the roster holds the most messages the
// oldest goes; the message callback hears it.
// 0x00417EE0
extern "C" void _HLBMsgListAddMsg(HLBRoster *r, char *name, HLBEvent *msg)
{
    B3_RETAIL_FRAME(0x80);
    int ok = 1, isnew, n;
    HLBud *b;
    HLBMsg *item;
    isnew = TagFieldGetNumber(TagFieldFind(msg->text, D_004E2588), 0);
    HLBListFlagTempBuddy(r, name, 1);
    b = HLBListGetBuddyByName(r, name);
    if (b == 0 || b->msgs == 0) {
        func_00416A48(r, D_004D0A28, name);
        return;
    }
    if (func_00418FA8(b) != 0 || func_00419048(b) != 0) {
        if (isnew == 0)
            HLBMsgListDelete(b, 0);
    }
    if (!(r->msgs < r->max_msgs))
        ok = _HLBMsgListJettisonOldMsg(r) == 0;
    if (ok) {
        r->msgs++;
        n = strlen(msg->text);
        item = (HLBMsg *)r->alloc(0x18);
        *item = *(HLBMsg *)msg;
        item->text = (char *)r->alloc(strlen(msg->text));
        memcpy(item->text, msg->text, n);
        _listItemAdd(b->msgs, item);
        b->seen = 1;
        if (isnew == 1) {
            API_FLAGS(b->api) = API_FLAGS(b->api) | 0x2000000;
            _signalBuddyListChanged((BuddyRoster *)r);
        }
        if (r->msg_cb && msg)
            r->msg_cb(r, msg, r->msg_arg);
    }
    func_00416A48(r, D_004D0A58, ok, r->msgs, r->msg_arg);
}

// A buddy added or its kind changed (type: the kind, flags: bits added to the HLB side's flags, cb / arg: the op's
// callback): -4 unless connected (a temp one asked for early is kept in the temp list and goes on); a buddy that has the
// kind already stays (0), a new one needs room (-5), a pending op (-1) stops it; the entry is copied (zeros for a new
// one), its name and kind set (a temp one's 0x900000), func_004175B0 adds it; a temp one gets the flags and tells the op
// callback 'addu'; the change signal.
// 0x004180F8
extern "C" int _HLBListAddChangeBuddy(HLBRoster *r, char *name, int type, int flags, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x2D0);
    unsigned char *e0 = B3_FRAME_LOCAL(unsigned char, 0);       // [C sp+0x000]
    unsigned char *e1 = B3_FRAME_LOCAL(unsigned char, 0x110);   // [C sp+0x110]
    HLBEvent *ev = B3_FRAME_LOCAL(HLBEvent, 0x220);             // [C sp+0x220]
    HLBud *b, *hud;
    unsigned short old;
    memset(e0, 0, 0x108);
    if (HLBApiGetConnectState(r) != 2) {
        if (type != 0x100000)
            return -4;
        func_00416E78(r, name, flags);
    }
    b = HLBListGetBuddyByName(r, name);
    if (b) {
        if (type == 0x100000) {
            old = b->flags;
            b->flags = old | flags;
            if (old & flags)
                return 0;
            _signalBuddyListChanged((BuddyRoster *)r);
            return 0;
        }
        if (type & API_FLAGS(b->api))
            return 0;
    }
    if (b == 0) {
        if (!_canAddBuddy(r, type))
            return -5;
    }
    if (r->op == -1)
        return -1;
    if (cb) {
        r->op_cb = cb;
        r->op_arg = arg;
    }
    if (b) {
        func_00416A48(r, D_004D0A78, name, type);
        memcpy(e0, b->api, 0x108);
    }
    func_00416A48(r, D_004D0A98, name, type);
    memcpy(e1, e0, 0x108);
    strncpy((char *)e1, name, 0x21);
    API_FLAGS(e1) = type;
    if (type == 0x100000)
        API_FLAGS(e1) = 0x900000;
    hud = func_004175B0(r, e0, e1);
    if (hud == 0)
        return 0;
    if (type != 0x100000)
        return 0;
    hud->flags = hud->flags | flags;
    ev->kind = 0x61646475;   // 'addu'
    ev->result = 0;
    ev->text = 0;
    _HLBOpCallback(r->api, ev, r);
    _signalBuddyListChanged((BuddyRoster *)r);
    return 0;
}

// The list's change count raised, ordered, and sorted again (no sort function).
// 0x00418430
extern "C" void func_00418430(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x20);
    if (r == 0)
        return;
    DispListChange(r->buddies, 1);
    DispListOrder(r->buddies);
    DispListSort(r->buddies, 0, 0, 0);
}

// The list sorted by the roster's sort function (func_004184D0 by default), its change count raised, ordered.
// 0x00418480
extern "C" void func_00418480(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x20);
    if (r->buddies == 0)
        return;
    // (DispListSort's body: the roster's sort is a stored function pointer, which the generated prototype cannot take)
    if (r->buddies->count > 0)
        r->buddies->changed = 1;
    r->buddies->sort = r->sort;
    r->buddies->sort_ref = r;
    r->buddies->sort_arg = 0;
    DispListChange(r->buddies, 1);
    DispListOrder(r->buddies);
}

// The roster's sort: by func_004190D8 of the entries' HLB sides (1 first, else the higher first), then by name without
// regard to case.
// 0x004184D0
extern "C" int func_004184D0(void *ref, void *arg, void *x, void *y)
{
    B3_RETAIL_FRAME(0x50);
    HLBud *hy = API_HUD((unsigned char *)y);
    int kx = func_004190D8(API_HUD((unsigned char *)x));
    int ky = func_004190D8(hy);
    if (kx == ky)
        return strcasecmp((char *)x, (char *)y);
    if (kx == 1)
        return -1;
    if (ky == 1)
        return 1;
    return ky < kx ? -1 : 1;
}

// BuddyApi's chat message: the sender's name from the tag (the default "Not Present"), a 'chat' one added to the list,
// any other kind reported.
// 0x00418578
extern "C" void _HLBMsgCallback(void *unused, HLBEvent *ev, HLBRoster *r)
{
    B3_RETAIL_FRAME(0x40);
    char *name = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    TagFieldGetString(TagFieldFind(ev->text, D_004E2590), name, 0x10, D_004D0AB8);
    if (ev->kind == 0x63686174) {   // 'chat'
        _HLBMsgListAddMsg(r, name, ev);
        return;
    }
    func_00416A48(r, D_004D0AC8, ((signed char *)ev)[3], ((signed char *)ev)[2], ((signed char *)ev)[1], ((signed char *)ev)[0]);
}

// BuddyApi's change of a buddy (kind 'pget': the presence; 'ginv': a game invite's change): 'pget' is passed on to the
// roster's callback; for 'ginv', flag 0x4000000 sets the entry's flag, 8 starts the invite's clock (+0x927C0 ms) and
// keeps the inviter's name, 0x8000 / 0x800 / 0x400 clear it (0x400, an invite refused, is answered to BuddyApi), the
// buddy callback hears it, 0x4000000 is answered with a refusal, and the change signal.
// 0x00418618
extern "C" void _HLBBuddyChangeCallback(void *unused, unsigned char *api, int kind, int flags, HLBRoster *r)
{
    B3_RETAIL_FRAME(0x50);
    HLBud *hud = API_HUD(api);
    if (hud == 0)
        return;
    if (kind == 0x70676574) {   // 'pget'
        if (r->pget_cb == 0)
            return;
        r->pget_cb(r, hud, flags, r->pget_arg);
        return;
    }
    if (kind != 0x67696E76)   // 'ginv'
        return;
    if (flags == 0x4000000)
        API_FLAGS(hud->api) = API_FLAGS(hud->api) | flags;
    if (flags == 8) {
        r->invite_at = r->now + 0x927C0;
        strncpy(r->invite_name, HLBBudGetName(hud), 0x20);
    }
    if (flags == 0x8000 || flags == 0x800 || flags == 0x400) {
        r->invite_at = 0;
        if (flags == 0x400)
            BuddyApiRespondGame(r->api, hud->api, 2, 0, 0, 0, r->game);
    }
    if (r->bud_cb) {
        r->bud_cb(r, hud, flags, r->bud_arg);
        if (flags == 0x4000000)
            HLBListAnswerGameInvite(r, HLBBudGetName(hud), 2, 0, 0);
    }
    _signalBuddyListChanged((BuddyRoster *)r);
}

// The roster made in the block r (zeroed by the caller; alloc and free set): BuddyApi created with them (the two texts
// are its name and its resource), the sort set, the op state -0x6D, the temp list, the message and change callbacks
// hooked, the limits (60 and 90 ops, 100 buddies, 10 temp ones, 100 messages, 200) and BuddyApiConfig'd. None for no
// block; the block is freed when BuddyApi cannot be made.
// 0x00418790
extern "C" HLBRoster *HLBApiCreate(HLBRoster *r, char *a, char *b)
{
    B3_RETAIL_FRAME(0x30);
    if (r == 0)
        return 0;
    r->sort = func_004184D0;
    r->api = BuddyApiCreate(r->alloc, r->free, a, b);
    r->op = -0x6D;
    if (r->api == 0) {
        r->free(r);
        return 0;
    }
    r->temp = _listCreate();
    func_004158D0(r->api, _HLBMsgCallback, r);
    func_004158E0(r->api, _HLBBuddyChangeCallback, r);
    func_004189E8(r, 0x3C, 0x5A, 0x64, 0xA, 0x64, -1, 0xC8, 0);
    r->max200 = 0x37;
    BuddyApiConfig(r->api, D_004E2598, -1, D_004E25A0, 1, 1);
    func_00415680(r->api);
    return r;
}

// A roster with LobbyAlloc / LobbyFree.
// 0x00418898
extern "C" HLBRoster *func_00418898(char *a, char *b)
{
    B3_RETAIL_FRAME(0x40);
    HLBRoster *r = (HLBRoster *)LobbyAlloc(0xC8);
    if (r) {
        memset(r, 0, 0xC8);
        r->alloc = LobbyAlloc;
        r->free = func_0033C890;
    }
    return HLBApiCreate(r, a, b);
}

// A roster with the caller's allocator and free (none when either is missing).
// 0x00418918
extern "C" HLBRoster *func_00418918(void *(*alloc)(int), void (*free)(void *), char *a, char *b)
{
    B3_RETAIL_FRAME(0x60);
    HLBRoster *r;
    if (alloc == 0 || free == 0)
        return 0;
    r = (HLBRoster *)alloc(0xC8);
    if (r) {
        memset(r, 0, 0xC8);
        r->alloc = alloc;
        r->free = free;
    }
    return HLBApiCreate(r, a, b);
}

// BuddyApiSetDebug (func_00414580): its debug output (+0x9BC) and argument (+0x9B8). The prototype is here: the stored
// function pointer is passed on.
extern "C" void func_00414580(unsigned char *api, void *a, void (*dbg)(void *, char *));

// The debug output set (when given) and BuddyApi given it and its argument.
// 0x004189B0
extern "C" void func_004189B0(HLBRoster *r, void *a, void (*dbg)(void *, char *))
{
    B3_RETAIL_FRAME(0x10);
    if (r == 0)
        return;
    if (dbg == 0)
        return;
    r->dbg = dbg;
    func_00414580(r->api, a, dbg);
}

// The limits set (-1 leaves one alone): +0xA8, +0xAC, the 4-kind max, the temp max, the message max, +0xA4 (up to 200);
// t2 == 1 asks BuddyApi for func_00416940's mode, st == 1 sets +0xB4.
// 0x004189E8
extern "C" void func_004189E8(HLBRoster *r, int a1, int a2, int a3, int t0, int t1, int t2, int t3, int st)
{
    B3_RETAIL_FRAME(0x40);
    if (a1 != -1)
        r->f_A8 = a1;
    if (a2 != -1)
        r->f_AC = a2;
    if (a3 != -1)
        r->max4 = a3;
    if (t0 != -1)
        r->max_temp = t0;
    if (t1 != -1)
        r->max_msgs = t1;
    if (t3 != -1 && t3 < 0xC9)
        r->f_A4 = t3;
    if (t2 == 1)
        func_00416940(r->api, 1);
    if (st == 1)
        r->f_B4 = 1;
}

// 0x00418A78
extern "C" void func_00418A78(HLBRoster *r, Utf8Range *t)
{
    r->xlat = t;
}

// BuddyApiConfig with the roster's BuddyApi (-8 for no roster).
// 0x00418A80
extern "C" int HLBApiInitialize(HLBRoster *r, char *a, int b, char *c)
{
    B3_RETAIL_FRAME(0x10);
    if (r == 0)
        return -8;
    return BuddyApiConfig(r->api, a, b, c, 1, 1);
}

// The connection started (-3 for no roster or BuddyApi): state 1, no messages, _HLBConnectCallback hears BuddyApi.
// 0x00418AB8
extern "C" int HLBApiConnect(HLBRoster *r, char *a, int b, char *c, char *d)
{
    B3_RETAIL_FRAME(0x10);
    if (r == 0)
        return -3;
    if (r->api == 0)
        return -3;
    r->state = 1;
    r->msgs = 0;
    return BuddyApiConnect(r->api, a, b, r->f_A8, c, d, _HLBConnectCallback, r);
}

// The connect callback (and its argument) set.
// 0x00418B10
extern "C" int func_00418B10(HLBRoster *r, HLBOpCb cb, void *arg)
{
    if (r == 0)
        return -3;
    r->conn_arg = arg;
    r->conn_cb = cb;
    return 0;
}

// 0x00418B30
extern "C" int HLBApiGetConnectState(HLBRoster *r)
{
    if (r == 0)
        return 0;
    return r->state;
}

// 0x00418B48
extern "C" void HLBApiDisconnect(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x20);
    BuddyApiDisconnect(r->api);
    _HLBRosterDestroy(r);
    r->state = 0;
}

// The roster destroyed: its buddies, BuddyApi, the temp list, the block.
// 0x00418B80
extern "C" void HLBApiDestroy(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x20);
    if (r == 0)
        return;
    if (r->buddies != 0 || r->api != 0) {
        _HLBRosterDestroy(r);
        if (r->api != 0)
            BuddyApiDestroy(r->api);
    }
    func_00416DF0(r);
    r->free(r);
}

// The update: BuddyApi's (its time kept); a game invite whose time has come is dropped (the buddy hears 'ginv' 0x4000000);
// a result set at +0xBC is passed to the pending op's callback once.
// 0x00418BF0
extern "C" void HLBApiUpdate(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x20);
    int now;
    HLBud *b;
    if (r == 0)
        return;
    now = BuddyApiUpdate(r->api);
    r->now = now;
    if (r->invite_at != 0) {
        if (r->invite_at < (unsigned int)now) {
            b = HLBListGetBuddyByName(r, r->invite_name);
            r->invite_name[0] = 0;
            r->invite_at = 0;
            if (b) {
                _HLBBuddyChangeCallback(r->api, b->api, 0x67696E76, 0x4000000, r);
                _signalBuddyListChanged((BuddyRoster *)r);
            }
        }
    }
    if (r->f_BC == 0)
        return;
    r->op = 0;
    if (r->op_cb) {
        r->op_cb(r, r->f_BC, r->f_C0, r->op_arg);
        r->op_cb = 0;
    }
    r->f_BC = 0;
}

// Going away: state 5, the presence sent (when +0xB0 is 0), the roster emptied, +0xC = 5.
// 0x00418CA8
extern "C" int func_00418CA8(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x30);
    r->up = 5;
    r->invite_at = 0;
    if (r->pad_B0 == 0)
        BuddyApiPresSend(r->api, D_004E2580, 5, 0);
    _HLBRosterDestroy(r);
    r->pad_0C = 5;
    return 0;
}

// Coming back: when connected, the buddies fetched again (state 1) and the presence sent.
// 0x00418D10
extern "C" DispList *func_00418D10(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x20);
    if (r->state != 2)
        return 0;
    r->op = 0;
    r->up = 1;
    r->buddies = func_00414AD8(r->api, func_00417460, r);
    if (r->pad_B0 == 0)
        BuddyApiPresSend(r->api, 0, r->up, 0);
    return r->buddies;
}

// The op state read and reset to -0x6D (unless it was -1): the old state.
// 0x00418D88
extern "C" int func_00418D88(HLBRoster *r)
{
    int v = r ? r->op : -0x6D;
    if (v != -1 && r)
        r->op = -0x6D;
    return v;
}

// The pending op cancelled: its callback hears (10, -0x6C); the op state -0x6C.
// 0x00418DB8
extern "C" int func_00418DB8(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x20);
    if (r->op_cb) {
        r->op_cb(r, 0xA, -0x6C, r->op_arg);
        r->op_cb = 0;
    }
    r->op = -0x6C;
    return -0x6C;
}

// An op on a buddy (func_00417530 takes the callback; func_00415378 asks BuddyApi, with _HLBOpCallback): the result is
// the op state.
// 0x00418E00
extern "C" int func_00418E00(HLBRoster *r, char *name, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x30);
    int err;
    func_00417530(r, name, cb, arg);
    err = func_00415378(r->api, name, _HLBOpCallback, r, r->f_AC);
    func_00416B88(r, err);
    return err;
}

// BuddyApi's slot i (0x27 bytes at +0x9C4; none when i is 0x14 or more or the slot is empty).
// 0x00418E60
extern "C" unsigned char *func_00418E60(HLBRoster *r, int i)
{
    B3_RETAIL_FRAME(0x10);
    return func_00415650(r->api, i);
}

// The message callback set (one only: -5 and a report when there is one; a null one clears it).
// 0x00418E80
extern "C" int func_00418E80(HLBRoster *r, void (*cb)(HLBRoster *, HLBEvent *, void *), void *arg)
{
    B3_RETAIL_FRAME(0x10);
    if (r->msg_cb == 0 || cb == 0) {
        r->msg_arg = arg;
        r->msg_cb = cb;
        return 0;
    }
    func_00416A48(r, D_004D0B00);
    return -5;
}

// The change callback set (one only).
// 0x00418EC8
extern "C" int func_00418EC8(HLBRoster *r, void (*cb)(HLBRoster *, int, int, void *), void *arg)
{
    B3_RETAIL_FRAME(0x10);
    if (r->change_cb == 0 || cb == 0) {
        r->change_arg = arg;
        r->change_cb = cb;
        return 0;
    }
    func_00416A48(r, D_004D0B30);
    return -5;
}

// The buddy callback set (one only).
// 0x00418F10
extern "C" int func_00418F10(HLBRoster *r, void (*cb)(HLBRoster *, HLBud *, int, void *), void *arg)
{
    B3_RETAIL_FRAME(0x10);
    if (r->bud_cb == 0 || cb == 0) {
        r->bud_arg = arg;
        r->bud_cb = cb;
        return 0;
    }
    func_00416A48(r, D_004D0B68);
    return -5;
}

// The presence callback set (one only).
// 0x00418F58
extern "C" int func_00418F58(HLBRoster *r, void (*cb)(HLBRoster *, HLBud *, int, void *), void *arg)
{
    B3_RETAIL_FRAME(0x10);
    if (r->pget_cb == 0 || cb == 0) {
        r->pget_arg = arg;
        r->pget_cb = cb;
        return 0;
    }
    func_00416A48(r, D_004D0B98);
    return -5;
}

// 0x00418FA0
extern "C" char *HLBBudGetName(HLBud *b)
{
    return (char *)b->api;
}
