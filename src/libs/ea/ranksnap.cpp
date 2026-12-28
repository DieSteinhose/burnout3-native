// EA DirtySock LobbyApi's rank snapshots (retail 0x40BBD0-0x40DB50): the leaderboards the game's ranking pages read
// (CGtLobbyPS2DirtySock, GetRankingData 0x336950). A category tree comes from one `cate` request (VIEW=<name>: the
// channels, their views and the boards in a text list), a chosen board's rows from a `snap` request (CHAN SEQN CI II
// VI COLS and what is looked for: FIND or BUDDIES or START and RANGE), four snapshots kept in a ring by the board's id,
// the rows as the lobby's display lists 6-9. Written from the retail asm (decomp assembly/asm/ea/dirtysock.s); none of
// it is matched in the decomp. Tags: [C] read in the asm, [L], [G]. Checked against retail in tests/test_ea.cpp.
//
// Retail's kept [C]: a board's list of values (the `R` text's last numbers) is written without a limit past the 8
// values the entry has (func_0040BC58), and a callback's event is built on the stack with only its kind, code and data
// set (the id and type words are stack leftovers: func_0040C000, func_0040D020).
#include "ea/dirtysock.h"

extern char D_004CFB10[];   // "_LobbyRankSnapCb: incorrectly triggered in state %d\n"
extern char D_004CFB48[];   // "_LobbyRankSnapCb: mismatched uids, %d != %d\n"
extern char D_004CFB78[];   // "COLNAME%d"
extern char D_004CFB88[];   // "COLDESC%d"
extern char D_004CFB98[];   // "COLPARAM%d"
extern char D_004CFBA8[];   // "COLWIDTH%d"
extern char D_004E22B8[];   // "CC"
extern char D_004E22C0[];   // "IC"
extern char D_004E22C8[];   // "VC"
extern char D_004E22D0[];   // "R"
extern char D_004E22D8[];   // ""
extern char D_004E22E0[];   // "CHAN"
extern char D_004E22E8[];   // "SEQN"
extern char D_004E22F0[];   // "RANGE"
extern char D_004E22F8[];   // "DESC"
extern char D_004E2300[];   // "FC"
extern char D_004E2308[];   // "VIEW"
extern char D_004E2310[];   // "CI"
extern char D_004E2318[];   // "II"
extern char D_004E2320[];   // "VI"
extern char D_004E2328[];   // "COLS"
extern char D_004E2330[];   // "$"
extern char D_004E2338[];   // "FIND"
extern char D_004E2340[];   // "BUDDIES"
extern char D_004E2348[];   // "START"
extern char D_004E2350[];   // "%d"

extern "C" int atoi(const char *s);

// The ping records' callbacks for addr (all of them when it is 0) cleared.
// 0x0040BBD0
extern "C" void func_0040BBD0(PingManager *pm, char *addr)
{
    B3_RETAIL_FRAME(0x50);
    unsigned int i;
    for (i = 0; i < (unsigned int)pm->count; i++) {
        if (addr == 0 || memcmp(pm->rec[i].addr, addr, 0x14) == 0) {
            pm->rec[i].arg = 0;
            pm->rec[i].cb = 0;
        }
    }
}

// The `cate` reply: the tree. R is a comma list: per channel its name and its view count, per view its name and its
// board count, per board its name, id, value count and values; CC channels, IC views and VC boards in all. The
// callback is called when the whole list was read, or at once with the error.
// 0x0040BC58
extern "C" void func_0040BC58(LobbyApiRef *ref, LobbyEvent *ev, RankSnap *snap)
{
    B3_RETAIL_FRAME(0xF0);
    char *buf = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    int vi = 0;                            // [C sp+0x4C] the value being read
    int field = 0;                         // [C sp+0x48] the R list's field
    int cc, ic, vc, code, rc, state, done, v, n0, n1, n2;
    char *rlist;
    unsigned char *mem;
    RankEntry *e0, *e1;
    RankLeaf *e2;
    (void)ref;
    snap->reqid = 0;
    if (snap->state != 1)
        return;
    snap->state = 0;
    code = ev->code;
    if (code != 0) {
        if (code == 0x74696D65)         // 'time'
            rc = -8;
        else if (code == 0x75766977)    // 'uviw'
            rc = -4;
        else
            rc = -7;
        snap->result = rc;
        if (snap->cb) {
            ev->code = snap->result;
            snap->cb(snap, ev, snap->arg);
        }
        return;
    }
    cc = TagFieldGetNumber(TagFieldFind((char *)ev->data, D_004E22B8), 1);
    ic = TagFieldGetNumber(TagFieldFind((char *)ev->data, D_004E22C0), 1);
    vc = TagFieldGetNumber(TagFieldFind((char *)ev->data, D_004E22C8), 1);
    mem = (unsigned char *)LobbyAlloc((cc + ic) * 0x28 + vc * 0x48);
    if (!mem) {
        snap->result = -9;
        if (snap->cb) {
            ev->code = -9;
            snap->cb(snap, ev, snap->arg);
        }
        return;
    }
    snap->cats = (RankEntry *)mem;
    snap->ncats = cc;
    e0 = (RankEntry *)mem;
    e1 = e0 + cc;
    e2 = (RankLeaf *)(e1 + ic);
    n0 = cc;
    n1 = ic;
    n2 = vc;
    state = 0;
    rlist = TagFieldFind((char *)ev->data, D_004E22D0);
    for (;;) {
        done = 0;
        if (TagFieldGetDelim(rlist, buf, 0x40, D_004E22D8, field, ',') <= 0)
            return;
        if (buf[0] == 0)
            return;
        switch (state) {
        case 0:   // a channel's name
            strncpy(e0->name, buf, 0x20);
            state = 1;
            break;
        case 1:   // its view count
            state = 2;
            n1 = atoi(buf);
            e0->sub = e1;
            e0->count = n1;
            break;
        case 2:   // a view's name
            strncpy(e1->name, buf, 0x20);
            state = 3;
            break;
        case 3:   // its board count
            state = 4;
            n2 = atoi(buf);
            e1->sub = e2;
            e1->count = n2;
            break;
        case 4:   // a board's name
            strncpy(e2->name, buf, 0x20);
            state = 5;
            break;
        case 5:   // its id
            state = 6;
            e2->id = atoi(buf);
            break;
        case 6:   // its value count
            vi = 0;
            v = atoi(buf);
            state = 7;
            done = (v == 0);
            e2->nvals = v;
            break;
        case 7:   // a value (no limit: [C] up to the count, past the entry's 8)
            v = atoi(buf);
            state = 7;
            *(int *)((unsigned char *)e2 + 0x24 + vi * 4) = v;
            vi = vi + 1;
            done = (vi == e2->nvals);
            break;
        default:
            break;
        }
        if (done) {
            n2 = n2 - 1;
            e2 = e2 + 1;
            if (n2 != 0) {
                state = 4;
            } else {
                n1 = n1 - 1;
                e1 = e1 + 1;
                if (n1 != 0) {
                    state = 2;
                } else {
                    n0 = n0 - 1;
                    e0 = e0 + 1;
                    if (n0 == 0) {
                        snap->flags = snap->flags | 1;
                        if (snap->cb)
                            snap->cb(snap, ev, snap->arg);
                        return;
                    }
                    state = 0;
                }
            }
        }
        field = field + 1;
    }
}

// A snapshot's list callback (the list's changes): once the rows it was told to expect are in, the snapshot is
// complete (seq -1) and the request's callback gets a `list` event.
// 0x0040C000
extern "C" void func_0040C000(LobbyApiRef *ref, LobbyEvent *ev, RankSlot *slot)
{
    B3_RETAIL_FRAME(0x50);
    LobbyEvent *out = B3_FRAME_LOCAL(LobbyEvent, 0);   // [C sp+0x00] (its first two words are not set)
    RankSnap *snap = slot->snap;
    (void)ref;
    (void)ev;
    if (DispListCount(slot->list) != slot->nrows)
        return;
    slot->seq = -1;
    if (snap->cb) {
        out->data = 0;
        out->code = 0;
        out->kind = 0x6C697374;   // 'list'
        snap->cb(snap, out, snap->arg);
    }
}

// The `snap` reply: the slot it is for (CHAN, checked with SEQN), its description, columns and row count; its
// list is made, and the callback called when nothing is to come (RANGE 0) or the error.
// 0x0040C078
extern "C" void _LobbyRankSnapCb(LobbyApiRef *ref, LobbyEvent *ev, RankSnap *snap)
{
    B3_RETAIL_FRAME(0xB0);
    char *tmp = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    RankSlot *slot;
    unsigned char *c;
    char *data;
    DispList *list;
    int code, chan, i;
    (void)ref;
    snap->reqid = 0;
    if (snap->state != 2) {
        func_00400530(D_004CFB10, snap->state);
        return;
    }
    snap->state = 0;
    code = ev->code;
    if (code != 0) {
        snap->result = (code == 0x74696D65) ? -8 : -7;   // 'time'
        goto reply;
    }
    data = (char *)ev->data;
    chan = TagFieldGetNumber(TagFieldFind(data, D_004E22E0), -1);
    if (chan < 0) {
        snap->result = -7;
        goto reply;
    }
    chan = chan - 6;
    if (!((unsigned int)chan < (unsigned int)snap->nslots)) {
        snap->result = -7;
        goto reply;
    }
    slot = &snap->slots[chan];
    i = TagFieldGetNumber(TagFieldFind(data, D_004E22E8), -1);
    if (i != slot->seq) {
        func_00400530(D_004CFB48, i, slot->seq);
        return;
    }
    chan = chan + 6;
    slot->nrows = (unsigned short)TagFieldGetNumber(TagFieldFind(data, D_004E22F0), 0);
    TagFieldGetString(TagFieldFind(data, D_004E22F8), slot->desc, 0x20, D_004E22D8);
    slot->nc = (unsigned short)TagFieldGetNumber(TagFieldFind(data, D_004E22B8), 0);
    slot->nfix = (unsigned short)TagFieldGetNumber(TagFieldFind(data, D_004E2300), 0);
    if (slot->list) {
        LobbyApiListFree(snap->ref, chan, slot->list);
        slot->list = 0;
    }
    list = func_00405C60(snap->ref, chan, 0x0040C000u, slot);
    slot->list = list;
    if (!list) {
        snap->result = -7;
        goto reply;
    }
    if (slot->cols) {
        func_0033C890(slot->cols);
        slot->cols = 0;
    }
    slot->cols = (unsigned char *)LobbyAlloc((int)slot->nc * 0x84);
    if (!slot->cols) {
        snap->result = -7;
        goto reply;
    }
    for (i = 0; i != slot->nc;) {
        c = slot->cols + i * 0x84;
        snprintf(tmp, 0x10, D_004CFB78, i);
        TagFieldGetString(TagFieldFind(data, tmp), (char *)c, 0x20, D_004E22D8);
        snprintf(tmp, 0x10, D_004CFB88, i);
        TagFieldGetString(TagFieldFind(data, tmp), (char *)(c + 0x20), 0x40, D_004E22D8);
        snprintf(tmp, 0x10, D_004CFB98, i);
        TagFieldGetString(TagFieldFind(data, tmp), (char *)(c + 0x60), 0x20, D_004E22D8);
        snprintf(tmp, 0x10, D_004CFBA8, i);
        i++;
        *(int *)(c + 0x80) = TagFieldGetNumber(TagFieldFind(data, tmp), 0x38);
    }
    snap->result = 0;
    if (slot->nrows != 0)
        return;
    slot->seq = -1;
reply:
    if (snap->cb) {
        ev->kind = 0x6C697374;   // 'list'
        ev->code = snap->result;
        snap->cb(snap, ev, snap->arg);
    }
}

// The hash of the names' text: each character above a space, folded to upper case (& 0x5F), times 0x83.
// 0x0040C448
extern "C" unsigned int func_0040C448(unsigned int seed, unsigned char *s)
{
    unsigned char c;
    while (*s) {
        c = *s;
        s++;
        if ((signed char)c > 0x20)
            seed = seed * 0x83 + (c & 0x5F);
    }
    return seed;
}

// A position's step: v is -0x64 the old one, -0x63 the first (0), -0x62 the last (limit - 1), -0x61 the next (stays
// at the last), -0x5F the next (the last wraps to 0), -0x5E the previous (0 wraps to the last), -0x60 and -0x5D to
// -0x5B: -1 (none); otherwise v itself when it is below limit, else -1.
// 0x0040C490
extern "C" int func_0040C490(RankSnap *snap, int prev, int v, int limit)
{
    (void)snap;
    switch (v + 0x64) {
    case 0: return prev;
    case 1: return 0;
    case 2: return limit - 1;
    case 3: return prev + ((prev + 1) != limit);
    case 5: return (prev == limit) ? 0 : prev + 1;   // [C] (prev + 1 == limit would wrap; retail tests prev)
    case 6: return (prev == 0) ? limit - 1 : prev - 1;
    case 4: case 7: case 8: case 9: return -1;
    default:
        if (v < 0 || !((unsigned int)v < (unsigned int)limit))
            return -1;
        return v;
    }
}

// The snapshot of ring slot idx (idx % 4) dropped: its columns freed, its list freed, what it was asked for reset.
// 0x0040C528
extern "C" void func_0040C528(RankSnap *snap, unsigned int idx)
{
    B3_RETAIL_FRAME(0x40);
    RankSlot *slot;
    unsigned int i = idx % (unsigned int)snap->nslots;
    slot = &snap->slots[i];
    if (slot->cols) {
        func_0033C890(slot->cols);
        slot->cols = 0;
    }
    if (slot->list) {
        LobbyApiListFree(snap->ref, i + 6, slot->list);
        slot->list = 0;
    }
    slot->nnames = -1;
    slot->sel2 = 0xFFFF;
    slot->sel0 = 0xFFFF;
    slot->sel1 = 0xFFFF;
    slot->from = -1;
    slot->count = -1;
}

// Is slot what the next request would ask for (the chosen channel, view, board, the row range and the names)?
// 0x0040C5D0
extern "C" int func_0040C5D0(RankSnap *snap, RankSlot *slot, int from, int count, char **names, int n)
{
    B3_RETAIL_FRAME(0x50);
    unsigned int h = 0;
    int i;
    if (snap->sel0 != slot->sel0)
        return 0;
    if (snap->sel1 != slot->sel1)
        return 0;
    if (snap->sel2 != slot->sel2)
        return 0;
    if (snap->chan != slot->chan)
        return 0;
    if (slot->from != from)
        return 0;
    if (slot->count != count)
        return 0;
    if (slot->nnames != n)
        return 0;
    for (i = 0; i != n;) {
        i++;
        h = func_0040C448(h, (unsigned char *)names[i - 1]);
    }
    return slot->hash == h;
}

// slot set to what is being asked for.
// 0x0040C6A8
extern "C" void func_0040C6A8(RankSnap *snap, RankSlot *slot, int from, int count, char **names, int n)
{
    B3_RETAIL_FRAME(0x50);
    unsigned int h = 0;
    int i;
    slot->sel0 = (unsigned short)snap->sel0;
    slot->sel1 = (unsigned short)snap->sel1;
    slot->sel2 = (unsigned short)snap->sel2;
    slot->from = (short)from;
    slot->chan = (unsigned short)snap->chan;
    slot->count = (short)count;
    slot->nnames = (short)n;
    for (i = 0; i != n;) {
        char *s = names[i];
        i++;
        h = func_0040C448(h, (unsigned char *)s);
    }
    slot->hash = h;
}

// A snapshot set made (4 slots, nothing chosen); 0 when the allocation fails.
// 0x0040C748
extern "C" RankSnap *func_0040C748(LobbyApiRef *ref)
{
    B3_RETAIL_FRAME(0x40);
    RankSnap *snap = (RankSnap *)LobbyAlloc(0x310);
    RankSlot *slot;
    int i;
    if (!snap)
        return 0;
    snap->ref = ref;
    snap->nslots = 4;
    snap->cb = 0;
    snap->flags = 0;
    snap->state = 0;
    snap->cats = 0;
    snap->slots = (RankSlot *)((unsigned char *)snap + 0x50);
    snap->ncats = 0;
    snap->sel0 = 0;
    snap->sel1 = 0;
    snap->sel2 = 0;
    memset(snap->pad_04, 0, 0xB);
    snap->seq = 0;
    memset(snap->slots, 0, snap->nslots * 0xB0);
    slot = snap->slots;
    for (i = 0; i != snap->nslots; i++) {
        slot->snap = snap;
        slot->chan = 0xFFFF;
        slot->sel0 = 0xFFFF;
        slot->sel1 = 0xFFFF;
        slot->sel2 = 0xFFFF;
        slot->from = -1;
        slot->count = -1;
        slot->nnames = -1;
        slot++;
    }
    return snap;
}

// The snapshot set freed: its request cancelled, its slots dropped, the tree and the block freed.
// 0x0040C848
extern "C" void func_0040C848(RankSnap *snap)
{
    B3_RETAIL_FRAME(0x20);
    if (snap->reqid)
        LobbyApiCancelCB(snap->ref, snap->reqid);
    func_0040CF08(snap, 1);
    if (snap->cats)
        func_0033C890(snap->cats);
    func_0033C890(snap);
}

// Asks for the category tree of view name (`cate`): 0 when it is the one loaded, -4 for a name of 12 or more
// characters, -0xB while one is asked for, -0xA when the request fails; otherwise 0 (the result -5 until the reply).
// 0x0040C8A8
extern "C" int func_0040C8A8(RankSnap *snap, char *name, void (*cb)(RankSnap *, LobbyEvent *, void *), void *arg)
{
    B3_RETAIL_FRAME(0x80);
    char *buf = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    int id;
    if (!(strlen(name) < 0xC))
        return -4;
    if (strcmp(name, (char *)snap->pad_04) == 0)
        return 0;
    if (snap->state == 1)
        return -0xB;
    if (snap->flags & 1) {
        snap->flags = snap->flags & ~1;
        func_0033C890(snap->cats);
        snap->cats = 0;
    }
    buf[0] = 0;
    TagFieldSetString(buf, 0x20, D_004E2308, name);
    snap->cb = cb;
    snap->arg = arg;
    snap->state = 1;
    id = LobbyApiRequestCB(snap->ref, 0x63617465, buf, 0x0040BC58u, snap);   // 'cate'
    snap->reqid = id;
    if (id < 0) {
        snap->state = 0;
        return -0xA;
    }
    snap->result = -5;
    return 0;
}

// The state of a request kind: 'cate' 1 while the tree is not there and the last result after, 'list' the rows' state
// (-6 no board, 0 not yet, 1 all in); -7 for any other kind.
// 0x0040C9D0
extern "C" int func_0040C9D0(RankSnap *snap, int kind)
{
    B3_RETAIL_FRAME(0x20);
    RankSlot *slot;
    if (kind == 0x63617465) {   // 'cate'
        if (snap->flags & 1)
            return 1;
        return snap->result;
    }
    if (kind != 0x6C697374)   // 'list'
        return -7;
    if (!(snap->flags & 2))
        return -6;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    if (!slot->list)
        return 0;
    if (slot->seq > 0)
        return 0;
    return !(slot->nrows < (unsigned int)DispListCount(slot->list));
}

// The tree's channel count, -5 without a tree.
// 0x0040CAA0
extern "C" int func_0040CAA0(RankSnap *snap)
{
    if (snap->flags & 1)
        return snap->ncats;
    return -5;
}

// Channel i0 (-0x64: the chosen one): its entry, its name copied to out (n bytes) when out is given; 0 when none.
// 0x0040CAC0
extern "C" RankEntry *func_0040CAC0(RankSnap *snap, int i0, char *out, int n)
{
    B3_RETAIL_FRAME(0x20);
    RankEntry *e;
    if (!(snap->flags & 1))
        return 0;
    if (i0 == -0x64) {
        i0 = snap->sel0;
    } else {
        if (i0 < 0)
            return 0;
        if (!((unsigned int)i0 < (unsigned int)snap->ncats))
            return 0;
    }
    e = snap->cats + i0;
    if (out)
        strncpy(out, e->name, n);
    return e;
}

// Channel i0's view count; -1 for no such channel, -5 without a tree.
// 0x0040CB48
extern "C" int func_0040CB48(RankSnap *snap, int i0)
{
    if (!(snap->flags & 1))
        return -5;
    if (i0 < 0 || !((unsigned int)i0 < (unsigned int)snap->ncats))
        return -1;
    return snap->cats[i0].count;
}

// View i1 of channel i0 (-0x64 for the chosen ones): its entry, its name copied to out.
// 0x0040CB98
extern "C" RankEntry *func_0040CB98(RankSnap *snap, int i0, int i1, char *out, int n)
{
    B3_RETAIL_FRAME(0x20);
    RankEntry *e0, *e1;
    if (!(snap->flags & 1))
        return 0;
    if (i0 == -0x64) {
        i0 = snap->sel0;
    } else {
        if (i0 < 0)
            return 0;
        if (!((unsigned int)i0 < (unsigned int)snap->ncats))
            return 0;
    }
    e0 = snap->cats + i0;
    if (i1 == -0x64) {
        i1 = snap->sel1;
    } else {
        if (i1 < 0)
            return 0;
        if (!((unsigned int)i1 < (unsigned int)e0->count))
            return 0;
    }
    e1 = (RankEntry *)e0->sub + i1;
    if (out)
        strncpy(out, e1->name, n);
    return e1;
}

// Channel i0's view i1's board count; -1 for no such view, -5 without a tree.
// 0x0040CC58
extern "C" int func_0040CC58(RankSnap *snap, int i0, int i1)
{
    RankEntry *e0, *e1;
    if (!(snap->flags & 1))
        return -5;
    if (i0 < 0 || !((unsigned int)i0 < (unsigned int)snap->ncats))
        return -1;
    e0 = snap->cats + i0;
    if (i1 < 0)
        return -1;
    if (!((unsigned int)i1 < (unsigned int)e0->count))
        return -1;
    e1 = (RankEntry *)e0->sub + i1;
    return e1->count;
}

// Board i2 of view i1 of channel i0 (-0x64 for the chosen ones): its entry, its name copied to out.
// 0x0040CCC0
extern "C" RankLeaf *func_0040CCC0(RankSnap *snap, int i0, int i1, int i2, char *out, int n)
{
    B3_RETAIL_FRAME(0x20);
    RankEntry *e0, *e1;
    RankLeaf *e2;
    if (!(snap->flags & 1))
        return 0;
    if (i0 == -0x64) {
        i0 = snap->sel0;
    } else {
        if (i0 < 0)
            return 0;
        if (!((unsigned int)i0 < (unsigned int)snap->ncats))
            return 0;
    }
    e0 = snap->cats + i0;
    if (i1 == -0x64) {
        i1 = snap->sel1;
    } else {
        if (i1 < 0)
            return 0;
        if (!((unsigned int)i1 < (unsigned int)e0->count))
            return 0;
    }
    e1 = (RankEntry *)e0->sub + i1;
    if (i2 == -0x64) {
        i2 = snap->sel2;
    } else {
        if (i2 < 0)
            return 0;
        if (!((unsigned int)i2 < (unsigned int)e1->count))
            return 0;
    }
    e2 = (RankLeaf *)e1->sub + i2;
    if (out)
        strncpy(out, e2->name, n);
    return e2;
}

// Chooses a board (channel i0, view i1, board i2, each moved by func_0040C490's steps from the chosen one; -0x5A for
// i0 chooses no board: a search): -1, -2, -3 for the one that is out of range. The shown column and row go back to 0.
// 0x0040CDB8
extern "C" int func_0040CDB8(RankSnap *snap, int i0, int i1, int i2)
{
    B3_RETAIL_FRAME(0x70);
    RankEntry *e0, *e1;
    if (i0 == -0x5A) {
        if (i1 < 0)
            return -2;
        if (i2 < 0)
            return -3;
        snap->chan = 0;
    } else {
        i0 = func_0040C490(snap, snap->sel0, i0, snap->ncats);
        if (i0 < 0)
            return -1;
        e0 = snap->cats + i0;
        i1 = func_0040C490(snap, snap->sel1, i1, e0->count);
        if (i1 < 0)
            return -2;
        e1 = (RankEntry *)e0->sub + i1;
        i2 = func_0040C490(snap, snap->sel2, i2, e1->count);
        if (i2 < 0)
            return -3;
        snap->chan = ((RankLeaf *)e1->sub + i2)->id;
    }
    snap->flags = snap->flags | 2;
    snap->state = snap->state & ~2;
    snap->sel0 = i0;
    snap->sel1 = i1;
    snap->sel2 = i2;
    snap->row = 0;
    snap->col = 0;
    return 0;
}

// The snapshots dropped: every slot (all), or the chosen board's.
// 0x0040CF08
extern "C" void func_0040CF08(RankSnap *snap, int all)
{
    B3_RETAIL_FRAME(0x30);
    int i;
    if (!(snap->flags & 2))
        return;
    if (all) {
        for (i = 0; i != snap->nslots; i++)
            func_0040C528(snap, i);
    } else {
        func_0040C528(snap, snap->chan);
    }
}

// The chosen board's value i (the parameters of its request) into *out; -6 no board, -2 for none (or a search).
// 0x0040CF88
extern "C" int func_0040CF88(RankSnap *snap, unsigned int i, int *out)
{
    RankEntry *e0, *e1;
    RankLeaf *e2;
    if (!(snap->flags & 2))
        return -6;
    if (snap->sel0 == -0x5A)
        return -2;
    e0 = snap->cats + snap->sel0;
    e1 = (RankEntry *)e0->sub + snap->sel1;
    e2 = (RankLeaf *)e1->sub + snap->sel2;
    if (!(i < (unsigned int)e2->nvals))
        return -2;
    *out = *(int *)((unsigned char *)e2 + 0x24 + i * 4);
    return 0;
}

// Asks for the chosen board's rows (`snap`): from / count the first row and the count (-0x5D from, or count == 1, with
// one name: the persona's own row, FIND; a range of names: BUDDIES, the names comma-separated; else START and
// RANGE), the slot reused when it holds that already (the callback called at once with a `list` event). -6 no board,
// -9 when the names do not fit, -0xA when the request fails.
// 0x0040D020
extern "C" int func_0040D020(RankSnap *snap, int unused, int from, int count, char **names, int n,
                             void (*cb)(RankSnap *, LobbyEvent *, void *), void *arg)
{
    B3_RETAIL_FRAME(0x800);
    char *buf = B3_FRAME_LOCAL(char, 0);                   // [C sp+0x00] 0x720 bytes
    LobbyEvent *ev = B3_FRAME_LOCAL(LobbyEvent, 0x720);    // [C sp+0x720] (its first two words are not set)
    RankSlot *slot;
    unsigned int idx;
    int i, left, len, id;
    char *p, *s;
    (void)unused;
    if (!(snap->flags & 2))
        return -6;
    buf[0] = 0;
    idx = (unsigned int)snap->chan % (unsigned int)snap->nslots;
    slot = &snap->slots[idx];
    if (func_0040C5D0(snap, slot, from, count, names, n)) {
        if (!cb)
            return 0;
        ev->kind = 0x6C697374;   // 'list'
        ev->code = 0;
        ev->data = 0;
        cb(snap, ev, arg);
        return 0;
    }
    TagFieldSetNumber(buf, 0x720, D_004E22E0, (int)idx + 6);
    TagFieldSetNumber(buf, 0x720, D_004E2310, snap->sel0);
    TagFieldSetNumber(buf, 0x720, D_004E2318, snap->sel1);
    TagFieldSetNumber(buf, 0x720, D_004E2320, snap->sel2);
    snap->seq = snap->seq + 1;
    TagFieldSetNumber(buf, 0x720, D_004E22E8, snap->seq);
    TagFieldSetNumber(buf, 0x720, D_004E2328, 1);
    slot->seq = snap->seq;
    if (n == 1 && (from == -0x5D || count == n)) {
        s = names[0];
        if (s[0] == 0)
            s = D_004E2330;
        TagFieldSetString(buf, 0x720, D_004E2338, s);
        if (count >= 0)
            TagFieldSetNumber(buf, 0x720, D_004E22F0, count);
    } else if (n > 0) {
        TagFieldSetString(buf, 0x720, D_004E2340, D_004E22D8);
        p = TagFieldFind(buf, D_004E2340);
        left = 0x720 - (int)(p - buf);
        for (i = 0; i != n; i++) {
            s = names[i];
            len = (int)strlen(s);
            if (len == 0) {
                len = 1;
                s = D_004E2330;
            }
            if (left < len + 2)
                return -9;
            if (i > 0) {
                left = left - 1;
                *p = ',';
                p++;
            }
            strncpy(p, s, len);
            left = left - len;
            p = p + len;
        }
        *p = 0;
    } else {
        if (count >= 0)
            TagFieldSetNumber(buf, 0x720, D_004E22F0, count);
        TagFieldSetNumber(buf, 0x720, D_004E2348, from);
    }
    func_0040C6A8(snap, slot, from, count, names, n);
    snap->cb = cb;
    snap->state = 2;
    snap->arg = arg;
    id = LobbyApiRequestCB(snap->ref, 0x736E6170, buf, 0x0040C078u, snap);   // 'snap'
    snap->reqid = id;
    if (id < 0) {
        snap->state = 0;
        return -0xA;
    }
    return 0;
}

// The chosen board's description (0 without a board).
// 0x0040D3A8
extern "C" char *func_0040D3A8(RankSnap *snap)
{
    if (!(snap->flags & 2))
        return 0;
    return snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots].desc;
}

// The chosen board's column count; -6 without a board or while its rows are asked for.
// 0x0040D3F0
extern "C" int func_0040D3F0(RankSnap *snap)
{
    if (!(snap->flags & 2))
        return -6;
    if (snap->state == 2)
        return -6;
    return snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots].nc;
}

// Column i's width; -0xC past the columns.
// 0x0040D450
extern "C" int func_0040D450(RankSnap *snap, unsigned int i)
{
    RankSlot *slot;
    if (!(snap->flags & 2) || snap->state == 2)
        return -6;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    if (!(i < slot->nc))
        return -0xC;
    return *(int *)(slot->cols + i * 0x84 + 0x80);
}

// Column i's name (copied to out when given); 0 past the columns.
// 0x0040D4D0
extern "C" char *func_0040D4D0(RankSnap *snap, unsigned int i, char *out, int n)
{
    B3_RETAIL_FRAME(0x20);
    RankSlot *slot;
    char *p;
    if (!(snap->flags & 2))
        return 0;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    if (!(i < slot->nc))
        return 0;
    p = (char *)(slot->cols + i * 0x84);
    if (out)
        strncpy(out, p, n);
    return p;
}

// Column i's description.
// 0x0040D568
extern "C" char *func_0040D568(RankSnap *snap, unsigned int i, char *out, int n)
{
    B3_RETAIL_FRAME(0x20);
    RankSlot *slot;
    char *p;
    if (!(snap->flags & 2))
        return 0;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    if (!(i < slot->nc))
        return 0;
    p = (char *)(slot->cols + i * 0x84);
    if (out)
        strncpy(out, p + 0x20, n);
    return p + 0x20;
}

// Column i's parameter text.
// 0x0040D600
extern "C" char *func_0040D600(RankSnap *snap, unsigned int i, char *out, int n)
{
    B3_RETAIL_FRAME(0x20);
    RankSlot *slot;
    char *p;
    if (!(snap->flags & 2))
        return 0;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    if (!(i < slot->nc))
        return 0;
    p = (char *)(slot->cols + i * 0x84);
    if (out)
        strncpy(out, p + 0x60, n);
    return p + 0x60;
}

// Row row's flags (bits 0 and 2 of the row's word at +8) into *out; -6 no board or rows asked for, -0xD no such row.
// 0x0040D698
extern "C" int func_0040D698(RankSnap *snap, unsigned int row, int *out)
{
    B3_RETAIL_FRAME(0x20);
    RankSlot *slot;
    int *rec;
    int w;
    if (!(snap->flags & 2) || snap->state == 2)
        return -6;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    rec = (int *)DispListIndex(slot->list, (int)row);
    if (!rec)
        return -0xD;
    w = rec[2];
    *out = (w & 4) ? ((w & 1) | 4) : (w & 1);
    return 0;
}

// The rows' count in the list; -6 no board or rows asked for.
// 0x0040D730
extern "C" int func_0040D730(RankSnap *snap)
{
    B3_RETAIL_FRAME(0x10);
    if (!(snap->flags & 2) || snap->state == 2)
        return -6;
    return DispListCount(snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots].list);
}

// A row's text: which -2 its first number, -1 its second (both as decimal text in out), -3 its name (+0xC), else the
// stat of column which (a comma list at +0x1C); out when found, 0 when not.
// 0x0040D7A0
extern "C" char *func_0040D7A0(RankSnap *snap, int which, unsigned int row, char *out, int n)
{
    B3_RETAIL_FRAME(0x50);
    RankSlot *slot;
    int *rec;
    if (!(snap->flags & 2))
        return 0;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    rec = (int *)DispListIndex(slot->list, (int)row);
    if (!rec)
        return 0;
    if (which == -2) {
        snprintf(out, n, D_004E2350, rec[0]);
        return out;
    }
    if (which == -1) {
        snprintf(out, n, D_004E2350, rec[1]);
        return out;
    }
    if (which == -3) {
        strncpy(out, (char *)rec + 0xC, n);
        return out;
    }
    if (!((unsigned int)which < slot->nc))
        return 0;
    TagFieldGetDelim((char *)rec + 0x1C, out, n, D_004E22D8, which, ',');
    return out;
}

// The shown columns and rows moved: the first scrolling column (col) and the first row (row), each by
// func_0040C490's steps within the board's columns and rows; -6 no board or rows asked for.
// 0x0040D8D0
extern "C" int func_0040D8D0(RankSnap *snap, int col, int row)
{
    B3_RETAIL_FRAME(0x50);
    RankSlot *slot;
    int c;
    if (!(snap->flags & 2) || snap->state == 2)
        return -6;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    c = func_0040C490(snap, snap->col, col, slot->nc);
    snap->row = (unsigned short)func_0040C490(snap, snap->row, row, slot->nrows);
    snap->col = (unsigned short)c;
    return 0;
}

// Screen column col's column of the board: the fixed ones as they are, then the scrolling ones from the first shown.
// 0x0040D990
extern "C" int func_0040D990(RankSnap *snap, unsigned int col)
{
    RankSlot *slot;
    if (!(snap->flags & 2) || snap->state == 2)
        return -6;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    if (!(col < slot->nc))
        return -0xC;
    if ((int)col < (int)slot->nfix)
        return (int)col;
    return snap->col + ((int)col - (int)slot->nfix);
}

// Screen row row's row of the list; -0xD past the rows.
// 0x0040DA18
extern "C" int func_0040DA18(RankSnap *snap, unsigned int row)
{
    RankSlot *slot;
    if (!(snap->flags & 2) || snap->state == 2)
        return -6;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    if (!(row < slot->nrows))
        return -0xD;
    return snap->row + (int)row;
}

// Counts of the board: which -0x5C the fixed columns, -0x62 the columns (shown 0) or the rows (shown), -0x5B 0; -7
// otherwise.
// 0x0040DA90
extern "C" int func_0040DA90(RankSnap *snap, int shown, int which)
{
    RankSlot *slot;
    if (!(snap->flags & 2))
        return -6;
    if (snap->state == 2)
        return -6;
    slot = &snap->slots[(unsigned int)snap->chan % (unsigned int)snap->nslots];
    if (which == -0x5C)
        return slot->nfix;
    if (which == -0x62) {
        if (shown)
            return slot->nrows;
        return slot->nc;
    }
    if (which == -0x5B)
        return 0;
    return -7;
}
