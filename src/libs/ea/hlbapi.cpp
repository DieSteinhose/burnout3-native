// EA DirtySock HLBApi's accessors (retail 0x418FA8-0x41A6F0): the buddy's flags, name and voice state, the message list's
// reads and deletes, the roster's lookups, the block / make / flag / group operations, the presence, and the message
// send. Written from the retail asm (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C]
// read in the asm. Checked against retail in tests/test_ea.cpp.
#include "ea/dirtysock.h"

extern char D_004E2580[];   // BuddyApi's debug tag
extern char D_004E2590[];   // "USER"
extern char D_004E25A8[];   // the message's text tag
extern char D_004D0AB8[];   // "Not Present"
extern char D_004E25B0[];   // the message's kind tag
extern char D_004E25B8[];   // its kind
extern char D_004E25C0[];   // the full name's format (name, own domain)
extern char D_004E25C8[];   // the message's time-to-live tag

#define API_FLAGS(a) (*(int *)((a) + 0xF8))
#define API_HUD(a) (*(HLBud **)((a) + 0x100))

// Is it a temp buddy: none of the flags 19, 18, 2 (a buddy) or 9 (blocked) set? (1 / 0)
// 0x00418FA8
extern "C" int func_00418FA8(HLBud *b)
{
    B3_RETAIL_FRAME(0x40);
    int s1 = 0, s2 = 0;
    if (func_00419060(b)) {
        s1 = 1;
    } else if (func_00419048(b)) {
        s1 = 1;
    }
    if (func_004190A8(b))
        s2 = 1;
    else if (HLBBudIsBlocked(b))
        s2 = 1;
    return (s1 | s2) ? 0 : 1;
}

// Is the buddy flagged blocked (bit 9); the next two test bits 18 and 19.
// 0x00419030
extern "C" int HLBBudIsBlocked(HLBud *b)
{
    return (API_FLAGS(b->api) >> 9) & 1;
}

// 0x00419048
extern "C" int func_00419048(HLBud *b)
{
    return (API_FLAGS(b->api) >> 18) & 1;
}

// 0x00419060
extern "C" int func_00419060(HLBud *b)
{
    return (API_FLAGS(b->api) >> 19) & 1;
}

// The text at +0x85 of the entry.
// 0x00419078
extern "C" char *func_00419078(HLBud *b)
{
    return (char *)b->api + 0x85;
}

// Has the HLB side any of the mask's flags (+0xA)?
// 0x00419088
extern "C" int func_00419088(HLBud *b, int mask)
{
    if (b == 0)
        return 0;
    return 0 < (unsigned int)(b->flags & mask);
}

// Is the entry flagged 4 (a buddy)?
// 0x004190A8
extern "C" int func_004190A8(HLBud *b)
{
    if (b == 0)
        return 0;
    return (API_FLAGS(b->api) >> 2) & 1;
}

// Is the group word (+6) 1?
// 0x004190C8
extern "C" int func_004190C8(HLBud *b)
{
    return b->f6 == 1;
}

// The byte at +0xF7 of the entry (the presence class; 0 for no buddy).
// 0x004190D8
extern "C" int func_004190D8(HLBud *b)
{
    if (b == 0)
        return 0;
    return (signed char)b->api[0xF7];
}

// 0x004190F8
extern "C" int func_004190F8(HLBud *b)
{
    return (signed char)b->api[0xF7] == 5;
}

// 0x00419110
extern "C" int func_00419110(HLBud *b)
{
    return (signed char)b->api[0xF7] == 1;
}

// 0x00419128
extern "C" int HLBBudIsSameProduct(HLBud *b)
{
    return (API_FLAGS(b->api) >> 13) & 1;
}

// The entry's text at +0x35 (0x64 bytes): translated to 8 bits with the roster's table when it has one, else copied.
// The roster is read through the buddy at +0x10 (a buddy without one, or a null buddy, reads address 0).
// 0x00419140
extern "C" void func_00419140(HLBud *b, char *out)
{
    B3_RETAIL_FRAME(0x10);
    if (b != 0 && b->roster != 0 && b->roster->xlat != 0) {
        Utf8TranslateTo8Bit(out, 0x64, (char *)b->api + 0x35, 0x2A, b->roster->xlat);
        return;
    }
    strncpy(out, (char *)b->api + 0x35, 0x64);
}

// The presence's extra text (+0xAE) copied.
// 0x004191A8
extern "C" void HLBBudGetPresenceExtra(HLBud *b, char *out, int n)
{
    B3_RETAIL_FRAME(0x10);
    TagFieldDupl(out, n, (char *)b->api + 0xAE);
}

// 0x004191D0
extern "C" int HLBBudIsNoReplyBud(HLBud *b)
{
    return (API_FLAGS(b->api) >> 25) & 1;
}

// 0x004191E8
extern "C" int func_004191E8(HLBud *b)
{
    return (API_FLAGS(b->api) >> 12) & 1;
}

// 0x00419200
extern "C" int HLBBudGetVOIPState(HLBud *b)
{
    return *(int *)(b->api + 0xF0);
}

// The voice state when it is 1 and the buddy is of the same product, else 0.
// 0x00419210
extern "C" int HLBBudCanVoiceChat(HLBud *b)
{
    B3_RETAIL_FRAME(0x40);
    int s = 0, v = HLBBudGetVOIPState(b);
    if (v == 1) {
        if (HLBBudIsSameProduct(b))
            s = v;
    }
    return s;
}

// An invite sent to the buddy (-8 without a roster or a pending-op callback, -0x6E when it is not a buddy, not flagged 0x1000
// or of the same product): the op's callback kept, BuddyApi asked (func_004150B0: -6), the op state set; on success the
// roster's +0xBC is 9 and +0xC0 0.
// 0x00419268
extern "C" int func_00419268(HLBud *b, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x50);
    HLBRoster *r;
    int err;
    if (b == 0)
        return -8;
    if (b->roster == 0)
        return -8;
    if (!func_004190A8(b))
        return -0x6E;
    if (!func_004191E8(b))
        return -0x6E;
    if (HLBBudIsSameProduct(b))
        return -0x6E;
    r = b->roster;
    if (func_00417530(r, HLBBudGetName(b), cb, arg) == 0)
        return -8;
    err = func_004150B0(r->api, b->api, _HLBOpCallback, r, r->f_AC);
    func_00416B88(r, err);
    if (err != 0)
        return err;
    r->f_BC = 9;
    r->f_C0 = 0;
    return err;
}

// The message i of the buddy (none for no such one); with mark, its flag bit 0 (read) is set.
// 0x00419358
extern "C" HLBMsg *HLBMsgListGetMsgByIndex(HLBud *b, int i, int mark)
{
    B3_RETAIL_FRAME(0x20);
    HLBMsg *m = (HLBMsg *)_listItemGetByIndex(b->msgs, i);
    if (m == 0)
        return 0;
    if (mark == 0)
        return m;
    m->flags = m->flags | 1;
    return m;
}

// The first message from index start on that is not yet read (flag bit 0), marked read when mark; none at the end.
// 0x004193A8
extern "C" HLBMsg *HLBMsgListGetFirstUnreadMsg(HLBud *b, int start, int mark)
{
    B3_RETAIL_FRAME(0x50);
    int n = _listGetCount(b->msgs);
    HLBMsg *m;
    while (start < n) {
        m = (HLBMsg *)_listItemGetByIndex(b->msgs, start);
        start++;
        if (m == 0)
            continue;
        if (m->flags & 1)
            continue;
        if (mark)
            m->flags = m->flags | 1;
        return m;
    }
    return 0;
}

// The message's text (the tag, "Not Present" when missing; 0x1F4 bytes at most) put in out (n bytes): translated to 8 bits
// with the roster's table when it has one, else copied.
// 0x00419450
extern "C" void HLBMsgListGetMsgText(HLBRoster *r, HLBMsg *m, char *out, int n)
{
    B3_RETAIL_FRAME(0x240);
    char *buf = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    TagFieldGetString(TagFieldFind(m->text, D_004E25A8), buf, 0x1F4, D_004D0AB8);
    if (r->xlat)
        Utf8TranslateTo8Bit(out, n, buf, 0x2A, r->xlat);
    else
        strncpy(out, buf, n);
}

// How many messages are unread.
// 0x004194E0
extern "C" int HLBMsgListGetUnreadCount(HLBud *b)
{
    B3_RETAIL_FRAME(0x50);
    int i, n = _listGetCount(b->msgs), count = 0;
    HLBMsg *m;
    for (i = 0; i < n; i++) {
        m = (HLBMsg *)_listItemGetByIndex(b->msgs, i);
        if (m) {
            if (!(m->flags & 1))
                count++;
        }
    }
    return count;
}

// 0x00419570
extern "C" int HLBMsgListGetTotalCount(HLBud *b)
{
    B3_RETAIL_FRAME(0x10);
    return _listGetCount(b->msgs);
}

// Message i deleted (the roster's count lowered when it exists).
// 0x00419590
extern "C" void HLBMsgListDelete(HLBud *b, int i)
{
    B3_RETAIL_FRAME(0x30);
    if (_listItemGetByIndex(b->msgs, i) != 0) {
        if (b->roster != 0)
            b->roster->msgs--;
    }
    _listItemDestroy((BuddyListOps *)b->roster, b->msgs, i);
}

// Every message deleted, last first (all == 0: all of them; else only the read ones).
// 0x004195F8
extern "C" void HLBMsgListDeleteAll(HLBud *b, int all)
{
    B3_RETAIL_FRAME(0x40);
    int i;
    HLBMsg *m;
    if (b == 0)
        return;
    if (b->msgs == 0)
        return;
    for (i = _listGetCount(b->msgs) - 1; i >= 0; i--) {
        m = (HLBMsg *)_listItemGetByIndex(b->msgs, i);
        if (m == 0)
            continue;
        if (all != 0 && !(m->flags & 1))
            continue;
        _listItemDestroy((BuddyListOps *)b->roster, b->msgs, i);
        b->roster->msgs--;
    }
}

// The buddy's messages all deleted, the list destroyed.
// 0x004196B0
extern "C" void _HLBMsgListDestroy(HLBud *b)
{
    B3_RETAIL_FRAME(0x20);
    HLBMsgListDeleteAll(b, 0);
    _listDestroy(b->msgs);
    b->msgs = 0;
}

// The buddy of this name (BuddyApi's entry found, its HLB side given; none for no list or no entry).
// 0x004196E8
extern "C" HLBud *HLBListGetBuddyByName(HLBRoster *r, char *name)
{
    B3_RETAIL_FRAME(0x20);
    unsigned char *api;
    HLBud *b = 0;
    if (r->buddies == 0)
        return 0;
    api = BuddyApiFind(r->api, (unsigned char *)name);
    if (api)
        b = API_HUD(api);
    return b;
}

// The buddy at index i of the list (its HLB side).
// 0x00419728
extern "C" HLBud *HLBListGetBuddyByIndex(HLBRoster *r, int i)
{
    B3_RETAIL_FRAME(0x20);
    unsigned char *api;
    HLBud *b = 0;
    if (r->buddies == 0)
        return 0;
    api = (unsigned char *)DispListIndex(r->buddies, i);
    if (api)
        b = API_HUD(api);
    return b;
}

// The index of the buddy of this name, -8 for none [C the loop steps by 2: the odd indexes are never looked at].
// 0x00419768
extern "C" int HLBListGetIndexByName(HLBRoster *r, char *name)
{
    B3_RETAIL_FRAME(0x60);
    int i, n = HLBListGetBuddyCount(r);
    HLBud *b;
    for (i = 0; i < n; i += 2) {
        b = HLBListGetBuddyByIndex(r, i);
        if (b == 0)
            continue;
        if (strcasecmp(name, (char *)b->api) == 0)
            return i;
    }
    return -8;
}

// 0x004197F8
extern "C" int HLBListGetBuddyCount(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x10);
    if (r->buddies == 0)
        return 0;
    return DispListCount(r->buddies);
}

// A buddy blocked (kind 0x200); -2 when it is one that cannot be replied to.
// 0x00419820
extern "C" int HLBListBlockBuddy(HLBRoster *r, char *name, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x50);
    HLBud *b = HLBListGetBuddyByName(r, name);
    if (b) {
        if (HLBBudIsNoReplyBud(b))
            return -2;
    }
    return _HLBListAddChangeBuddy(r, name, 0x200, 0, cb, arg);
}

// 0x004198A0
extern "C" int HLBListUnBlockBuddy(HLBRoster *r, char *name, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x10);
    return _HLBListRemoveBuddy(r, name, 0x200, cb, arg);
}

// 0x004198C8
extern "C" int HLBListMakeBuddy(HLBRoster *r, char *name, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x10);
    return _HLBListAddChangeBuddy(r, name, 4, 0, cb, arg);
}

// A buddy removed after its temp entry is.
// 0x004198F0
extern "C" int HLBListUnMakeBuddy(HLBRoster *r, char *name, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x50);
    HLBListDeleteTempBuddy(r, name);
    return _HLBListRemoveBuddy(r, name, 4, cb, arg);
}

// A buddy added at BuddyApi with flag 0x80000 (func_00414F78); -2 for one that cannot be replied to.
// 0x00419950
extern "C" int func_00419950(HLBRoster *r, char *name, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x160);
    unsigned char *e = B3_FRAME_LOCAL(unsigned char, 0);   // [C sp+0x00]
    HLBud *b = HLBListGetBuddyByName(r, name);
    int err;
    if (b) {
        if (HLBBudIsNoReplyBud(b))
            return -2;
    }
    memset(e, 0, 0x108);
    func_00417530(r, name, cb, arg);
    strncpy((char *)e, name, 0x21);
    err = func_00414F78(r->api, e, _HLBOpCallback, r, r->f_AC);
    func_00416B88(r, err);
    return err;
}

// An op through func_004165E0 (the callback kept; -8 when the buddy is not there).
// 0x00419A18
extern "C" int func_00419A18(HLBRoster *r, char *name, int x, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x30);
    unsigned char *api;
    int err;
    api = (unsigned char *)func_00417530(r, name, cb, arg);
    if (api == 0)
        return -8;
    err = func_004165E0(r->api, api, x, _HLBOpCallback, r, r->f_AC);
    func_00416B88(r, err);
    return err;
}

// A game invite answered (resp 2: refused, the invite's clock cleared; -8 for no buddy unless refusing): BuddyApi told,
// the op state, the change signal.
// 0x00419A90
extern "C" int HLBListAnswerGameInvite(HLBRoster *r, char *name, int resp, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x30);
    unsigned char *api;
    int err;
    api = (unsigned char *)func_00417530(r, name, cb, arg);
    if (api == 0 && resp != 2)
        return -8;
    if (resp == 2) {
        r->invite_at = 0;
        r->invite_name[0] = 0;
    }
    err = BuddyApiRespondGame(r->api, api, resp, _HLBOpCallback, r, r->f_AC, r->game);
    func_00416B88(r, err);
    _signalBuddyListChanged((BuddyRoster *)r);
    return err;
}

// All invites refused (func_00417B00 clears a flag first) and the game count raised.
// 0x00419B30
extern "C" void func_00419B30(HLBRoster *r, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x40);
    func_00417B00(r);
    HLBListAnswerGameInvite(r, D_004E2580, 2, cb, arg);
    r->game = r->game + 1;
}

// A game invite sent to a buddy (-0x6E when it is not one, -1 while an invite is out, -8 for no entry).
// 0x00419B98
extern "C" int func_00419B98(HLBRoster *r, char *name, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x50);
    unsigned char *api;
    int err;
    if (!func_004190A8(HLBListGetBuddyByName(r, name)))
        return -0x6E;
    if (r->invite_at != 0)
        return -1;
    api = (unsigned char *)func_00417530(r, name, cb, arg);
    if (api == 0)
        return -8;
    err = func_00414FA8(r->api, api, _HLBOpCallback, r, r->f_AC, r->game);
    func_00416B88(r, err);
    _signalBuddyListChanged((BuddyRoster *)r);
    return err;
}

// A temp buddy asked for (kind 0x100000, the flag).
// 0x00419C60
extern "C" int HLBListFlagTempBuddy(HLBRoster *r, char *name, int flag)
{
    B3_RETAIL_FRAME(0x10);
    return _HLBListAddChangeBuddy(r, name, 0x100000, flag, 0, 0);
}

// A flag cleared on a buddy (the change signal when it was set).
// 0x00419C88
extern "C" int HLBListUnFlagTempBuddy(HLBRoster *r, char *name, int flag)
{
    B3_RETAIL_FRAME(0x30);
    HLBud *b = HLBListGetBuddyByName(r, name);
    unsigned short old;
    if (b) {
        old = b->flags;
        b->flags = old & ~flag;
        if (old & flag)
            _signalBuddyListChanged((BuddyRoster *)r);
    }
    return 0;
}

// 0x00419CE8
extern "C" int HLBListDeleteTempBuddy(HLBRoster *r, char *name)
{
    B3_RETAIL_FRAME(0x10);
    return _HLBListRemoveBuddy(r, name, 0x100000, 0, 0);
}

// The sort function set.
// 0x00419D10
extern "C" void func_00419D10(HLBRoster *r, int (*sort)(void *, void *, void *, void *))
{
    r->sort = sort;
}

// The list sorted by it, its change count raised, ordered (as func_00418480, and 0).
// 0x00419D18
extern "C" int func_00419D18(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x20);
    if (r->buddies) {
        // (DispListSort's body: see func_00418480)
        if (r->buddies->count > 0)
            r->buddies->changed = 1;
        r->buddies->sort = r->sort;
        r->buddies->sort_ref = r;
        r->buddies->sort_arg = 0;
        DispListChange(r->buddies, 1);
        DispListOrder(r->buddies);
    }
    return 0;
}

// The changed flag read and cleared: 99 when it was set, else -1.
// 0x00419D68
extern "C" int func_00419D68(HLBRoster *r)
{
    int v = -1;
    if (r->changed) {
        r->changed = 0;
        v = 99;
    }
    return v;
}

// The index of the first buddy with a new message (its flag at +4 cleared), -1 for none.
// 0x00419D88
extern "C" int HLBListBuddyWithMsg(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x50);
    int i, n, found = -1;
    HLBud *b;
    n = HLBListGetBuddyCount(r);
    for (i = 0; i < n; i++) {
        b = HLBListGetBuddyByIndex(r, i);
        if (b == 0)
            continue;
        if (b->seen == 0)
            continue;
        b->seen = 0;
        found = i;
        break;
    }
    return found;
}

// 0x00419E10
extern "C" int func_00419E10(void)
{
    return 0;
}

// A buddy put in the group (the word at +6 = 1): 0, or -8 for none.
// 0x00419E18
extern "C" int HLBListAddToGroup(HLBRoster *r, char *name)
{
    B3_RETAIL_FRAME(0x20);
    int err = -8;
    HLBud *b = HLBListGetBuddyByName(r, name);
    if (b) {
        err = 0;
        b->f6 = 1;
    }
    return err;
}

// 0x00419E58
extern "C" int HLBListRemoveFromGroup(HLBRoster *r, char *name)
{
    B3_RETAIL_FRAME(0x20);
    int err = -8;
    HLBud *b = HLBListGetBuddyByName(r, name);
    if (b) {
        b->f6 = 0;
        err = 0;
    }
    return err;
}

// 0x00419E90
extern "C" int HLBListClearGroup(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x40);
    int i, n = HLBListGetBuddyCount(r);
    HLBud *b;
    for (i = 0; i < n; i++) {
        b = HLBListGetBuddyByIndex(r, i);
        if (b)
            b->f6 = 0;
    }
    return 0;
}

// The group's names (those whose +6 is 1), each with the own domain when it has no '/', joined by commas in a 0xFA0-byte
// text (-3 when it does not fit, -8 when nothing is in it, -4 unless connected), sent through func_0041A330 as the message; with clear
// the buddies leave the group.
// 0x00419F00
extern "C" int func_00419F00(HLBRoster *r, int unused, char *msg, int clear, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x1060);
    char *buf = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    char *p = buf, *own;
    int left = 0xFA0, result = -8, i, n;
    HLBud *b;
    buf[0] = 0;
    if (HLBApiGetConnectState(r) != 2)
        return -4;
    own = func_00414578(r->api);
    n = HLBListGetBuddyCount(r);
    for (i = 0; i < n; i++) {
        b = HLBListGetBuddyByIndex(r, i);
        if (b == 0)
            continue;
        if (b->f6 != 1)
            continue;
        left -= strlen((char *)b->api);
        if (!(left > 0))
            break;
        strcpy(p, (char *)b->api);
        p += strlen((char *)b->api);
        if (strchr((char *)b->api, 0x2F) == 0) {
            left -= strlen(own);
            if (left <= 0)
                return -3;
            strcpy(p, own);
            p += strlen(own);
        }
        left--;
        *p = 0x2C;
        p++;
        if (clear)
            b->f6 = 0;
    }
    if (!(left > 0))
        return -3;
    if (!(buf < p))
        return result;
    p[-1] = 0;
    return func_0041A330(r, buf, msg, cb, arg);
}

// 0x0041A098
extern "C" int HLBApiPresenceDiff(HLBRoster *r, char *a, char *b)
{
    B3_RETAIL_FRAME(0x10);
    return BuddyApiPresDiff(r->api, a, b);
}

// BuddyApi's presence text set and the state kept.
// 0x0041A0B8
extern "C" void func_0041A0B8(HLBRoster *r, int up, char *a)
{
    B3_RETAIL_FRAME(0x30);
    func_00415690(r->api, a);
    r->up = up;
}

// A setting of BuddyApi's (+0x4D4) and, with send, the presence sent.
// 0x0041A0F8
extern "C" int func_0041A0F8(HLBRoster *r, int unused, int send)
{
    B3_RETAIL_FRAME(0x40);
    int err = 0;
    func_004156C0(r->api, 0);
    if (send)
        err = BuddyApiPresSend(r->api, 0, r->up, 0);
    return err;
}

// 0x0041A158
extern "C" int HLBApiPresenceExtra(HLBRoster *r, char *a)
{
    B3_RETAIL_FRAME(0x10);
    return BuddyApiPresExtra(r->api, a);
}

// Hidden (+0xB0) set or cleared and the presence sent (the state, or none when hidden).
// 0x0041A178
extern "C" int func_0041A178(HLBRoster *r, int hidden)
{
    B3_RETAIL_FRAME(0x10);
    if (hidden == 0) {
        r->pad_B0 = 0;
        return BuddyApiPresSend(r->api, 0, r->up, 0);
    }
    r->pad_B0 = 1;
    return BuddyApiPresSend(r->api, 0, 0, 0);
}

// The presence changed (-4 unless connected): BuddyApi's text, a setting (unless -1), the state, and the presence sent
// when not hidden.
// 0x0041A1D0
extern "C" int func_0041A1D0(HLBRoster *r, int up, int a, char *b, int t)
{
    B3_RETAIL_FRAME(0x60);
    if (HLBApiGetConnectState(r) != 2)
        return -4;
    func_00415690(r->api, b);
    if (a != -1)
        func_00415718(r->api, a);
    r->up = up;
    if (r->pad_B0 == 0)
        BuddyApiPresSend(r->api, 0, up, t);
    return 0;
}

// A setting of BuddyApi's (+0x4D8) and the presence sent (-4 unless connected, 0 when hidden).
// 0x0041A278
extern "C" int func_0041A278(HLBRoster *r, int a)
{
    B3_RETAIL_FRAME(0x20);
    func_00415718(r->api, a);
    if (HLBApiGetConnectState(r) != 2)
        return -4;
    if (r->pad_B0 != 0)
        return 0;
    BuddyApiPresSend(r->api, 0, r->up, 0);
    return 0;
}

// The presence sent (-4 unless connected; nothing when hidden).
// 0x0041A2D8
extern "C" int func_0041A2D8(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x20);
    if (HLBApiGetConnectState(r) != 2)
        return -4;
    if (r->pad_B0 != 0)
        return 0;
    BuddyApiPresSend(r->api, 0, r->up, 0);
    return 0;
}

// A message sent to one name or several (a comma in the name): -2 to a buddy that cannot be replied to, -4 unless connected.
// The record (kind, the sender's full name from the own domain when the name has no '/', the text cut to the limit at
// +0xA4, the time to live) goes through func_00415850 (one name) or func_00415890 (several); the callback is kept (op
// state +0xB4 set when there is one).
// 0x0041A330
extern "C" int func_0041A330(HLBRoster *r, char *to, char *msg, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x1330);
    char *rec = B3_FRAME_LOCAL(char, 0);          // [C sp+0x0000]
    char *own = B3_FRAME_LOCAL(char, 0x1240);     // [C sp+0x1240]
    char *full = B3_FRAME_LOCAL(char, 0x1170);    // [C sp+0x1170]
    char *text, *dom, *slash;
    HLBud *b;
    int err;
    b = HLBListGetBuddyByName(r, to);
    if (b) {
        if (HLBBudIsNoReplyBud(b))
            return -2;
    }
    if (HLBApiGetConnectState(r) != 2)
        return -4;
    rec[0] = 0;
    TagFieldSetString(rec, 0x1168, D_004E25B0, D_004E25B8);
    if (strchr(to, 0x2F) == 0) {
        if (func_00414578(r->api)[0] == 0x2F)
            strcpy(own, func_00414578(r->api) + 1);
        else
            strcpy(own, func_00414578(r->api));
        dom = own;
        slash = strchr(dom, 0x2F);
        if (slash)
            *slash = 0;
        sprintf(full, D_004E25C0, to, dom);
        text = full;
        TagFieldSetString(rec, 0x1168, D_004E2590, full);
    } else {
        TagFieldSetString(rec, 0x1168, D_004E2590, to);
        text = full;
    }
    strncpy(text, msg, r->f_A4);
    text[r->f_A4] = 0;
    TagFieldSetString(rec, 0x1168, D_004E25A8, text);
    TagFieldSetNumber(rec, 0x1168, D_004E25C8, 0x3F480);
    func_00417530(r, to, cb, arg);
    if (strchr(to, 0x2C) == 0)
        err = func_00415850(r->api, rec, _HLBOpCallback, r, r->f_AC);
    else
        err = func_00415890(r->api, rec, _HLBOpCallback, r, r->f_AC);
    if (cb)
        r->f_B4 = 1;
    if (r->f_B4 != 0)
        func_00416B88(r, err);
    return err;
}

// An op through func_00415488 (-1 while an op is pending; the callback kept).
// 0x0041A588
extern "C" int func_0041A588(HLBRoster *r, int a, char *b, HLBOpCb cb, void *arg)
{
    B3_RETAIL_FRAME(0x30);
    int err;
    if (r->op == -1)
        return -1;
    if (cb) {
        r->op_cb = cb;
        r->op_arg = arg;
    }
    err = func_00415488(r->api, a == 1, b, _HLBOpCallback, r, r->f_AC);
    func_00416B88(r, err);
    return err;
}

// BuddyApi's setting (func_004155F0) read: *out is 1 when its bit 0 is set; 0 on success, else -1.
// 0x0041A600
extern "C" int func_0041A600(HLBRoster *r, int *out, char *a)
{
    B3_RETAIL_FRAME(0x30);
    int *v = B3_FRAME_LOCAL(int, 0);   // [C sp+0x00]
    int ok;
    *v = 0;
    ok = func_004155F0(r->api, v, a);
    *out = 0;
    if (*v & 1)
        *out = 1;
    return ok == 0 ? 0 : -1;
}

// The kinds 0x4428C08 of the buddy's flags; when 0x4000000 is among them the flags lose 0x4442C08's complement ...
// (flags & 0xFBBD73F7) -- the flags returned are the masked ones.
// 0x0041A658
extern "C" int func_0041A658(HLBud *b)
{
    unsigned char *api = b->api;
    int flags = API_FLAGS(api);
    int m = flags & 0x4428C08;
    if (m & 0x4000000)
        API_FLAGS(api) = flags & 0xFBBD73F7;
    return m;
}

// 0x0041A698
extern "C" int func_0041A698(HLBRoster *r)
{
    B3_RETAIL_FRAME(0x10);
    return func_00416948(r->api);
}

// 0x0041A6B8
extern "C" int func_0041A6B8(HLBRoster *r, int a, int b, char *c)
{
    B3_RETAIL_FRAME(0x10);
    return func_00416950(r->api, a, b, c);
}

// BuddyApi's reference (none for no roster).
// 0x0041A6D8
extern "C" unsigned char *func_0041A6D8(HLBRoster *r)
{
    if (r == 0)
        return 0;
    return r->api;
}
