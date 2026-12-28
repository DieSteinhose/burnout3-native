// EA DirtySock LobbyApi's core but LobbyApiUpdate (retail 0x404798-0x406E20) and its record parsers (0x4090E8-
// 0x409990): the request queue, the callback slots and events, the display lists, the room change, the pings, create
// / connect / disconnect / destroy, the info selectors and the request call. Written from the retail asm (decomp
// assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the asm, [L], [G]. Checked
// against retail in tests/test_ea.cpp.
//
// Every function with a frame keeps retail's (B3_RETAIL_FRAME), its locals at retail's offsets: the events, records
// and requests it hands on are guest-stack blocks at retail's addresses, so the callbacks and the IRX calls below
// them see the same pointers.
//
// The callbacks LobbyApi is handed (a request's, a slot's, a list's, the debug output) are guest code addresses as
// words, as the RPC layer's `done` (protoaries.cpp): a function pointer handed between two functions of one unit would
// go through the header's declaration (a host function pointer), not the definition's generated parameter (a guest
// code address). The structs keep them as function pointers, which is how they are called.
#include "ea/dirtysock.h"

extern char D_004CF360[];   // "Warning: request/response mismatch detected ('%c%c%c%c' expected, got '%c%c%c%c').\n"
extern char D_004CF3B8[];   // "_LobbyApiGlobalCallback: Invalid callback type %d\n"
extern char D_004CF3F0[];   // "_LobbyApiCancelOneShotCB: Invalid callback type %d\n"
extern char D_004CF428[];   // "server ICMP timeout\n"
extern char D_004CF440[];   // "_LobbyApiConfigCallback: got unexpected result\n"
extern char D_004CF470[];   // "lobbyapi: error, not all required parameters were supplied\n"
extern char D_004CF4B0[];   // "lobbyapi: created aries ref=0x%08x\n"
extern char D_004CF4D8[];   // "lobbyapi: created pingmanager ref=0x%08x\n"
extern char D_004CF508[];   // "lobbyapi: calling lobbyapidisconnect\n"
extern char D_004CF530[];   // "lobbyapi: disconnect complete\n"
extern char D_004CF550[];   // "lobbyapi: executing user callback for disconnect notification\n"
extern char D_004CF590[];   // "lobbyapi: calling protoariesunconnect\n"
extern char D_004CF5B8[];   // "lobbyapi: done with protoariesunconnect\n"
extern char D_004CF5E8[];   // "lobbyapi: clearing display lists\n"
extern char D_004CF610[];   // "lobbyapi: done clearing display lists\n"
extern char D_004CF638[];   // "lobbyapi: freeing callback queue\n"
extern char D_004CF660[];   // "lobbyapi: done freeing callback queue\n"
extern char D_004CF688[];   // "recv: %c%c%c%c/%c%c%c%c\n"
extern char D_004CF6A8[];   // " [null data]\n"
extern char D_004CF6B8[];   // " [binary data]\n"
extern char D_004CF6C8[];   // " [long data]\n"
extern char D_004CF780[];   // "CUSTFLAGS"
extern char D_004CF790[];   // "SYSFLAGS"
extern char D_004CF7A0[];   // "OPPART%d"
extern char D_004CF7B0[];   // "OPPARAM%d"
extern char D_004CF7C0[];   // "OPFLAG%d"
extern char D_004CF7D0[];   // "PARTSIZE%d"
extern char D_004CF7E0[];   // "PARTPARAMS%d"
extern char D_004CF7F0[];   // "%s-%s-%08x"
extern char D_004E1FB0[];   // "%d"
extern char D_004E1FB8[];   // "NAME"
extern char D_004E1FC0[];   // "ADDR"
extern char D_004E1FC8[];   // "PING"
extern char D_004E1FD0[];   // "I"
extern char D_004E1FD8[];   // "T"
extern char D_004E1FE0[];   // "SF"
extern char D_004E1FE8[];   // "CF"
extern char D_004E1FF0[];   // "O"
extern char D_004E1FF8[];   // ""
extern char D_004E2000[];   // "S"
extern char D_004E2008[];   // "N"
extern char D_004E2010[];   // "D"
extern char D_004E2018[];   // "P"
extern char D_004E2020[];   // "SKU"
extern char D_004E2028[];   // "SLUS"
extern char D_004E2030[];   // "VERS"
extern char D_004E2038[];   // "FROM"
extern char D_004E2040[];   // "LANG"
extern char D_004E2048[];   // "PASS"
extern char D_004E2050[];   // "MASK"
extern char D_004E2058[];   // "CHAN"
extern char D_004E2060[];   // "IDENT"
extern char D_004E2068[];   // "%s"
extern char D_004E2070[];   // "\n"
extern char D_004E2078[];   // "bogus"
extern char D_004E20A0[];   // "SESS"
extern char D_004E20E0[];   // "F"
extern char D_004E2120[];   // "A"
extern char D_004E2158[];   // "G"
extern char D_004E2160[];   // "R"
extern char D_004E21A8[];   // "COUNT"
extern char D_004E21B8[];   // "SELF"
extern char D_004E21C0[];   // "HOST"
extern char D_004E21C8[];   // "PARAMS"
extern char D_004E21D0[];   // "ROOM"
extern char D_004E21D8[];   // "MINSIZE"
extern char D_004E21E0[];   // "MAXSIZE"
extern char D_004E21E8[];   // "NUMPART"
extern char D_004E21F0[];   // "SEED"
extern char D_004E21F8[];   // "WHEN"
extern char D_004E2200[];   // "AUTH"
extern char D_004E2208[];   // "OPID%d"
extern char D_004E2210[];   // "OPPO%d"
extern char D_004E2218[];   // "ADDR%d"
extern char D_004E2220[];   // "LADDR%d"
extern char D_004E2228[];   // "MADDR%d"
extern char D_004E2230[];   // "X"
extern char D_004E2238[];   // "AT"
extern char D_004E2240[];   // "CL"
extern char D_004E2248[];   // "LV"
extern char D_004E2250[];   // "MD"
extern char D_004E2258[];   // "WT"
extern char D_004E2260[];   // "WI"
extern char D_004E2268[];   // "US"
extern char D_004E2270[];   // "HW"
extern char D_004E2278[];   // "RP"
extern char D_004E2280[];   // "%03d"
extern char D_004E2288[];   // "MA"
extern char D_004E2290[];   // "LA"

extern "C" int strcasecmp(const char *a, const char *b);
extern "C" char *strncpy(char *dst, const char *src, unsigned int n);



// A zeroed request holding kind and the callback (the ref is not used).
// 0x00404798
extern "C" LobbyRequest *_LobbyApiNewRequest(LobbyApiRef *ref, int kind, unsigned int cb, void *arg)
{
    B3_RETAIL_FRAME(0x50);
    LobbyRequest *r = (LobbyRequest *)LobbyAlloc(0x5C);
    (void)ref;
    if (r) {
        memset(r, 0, 0x5C);
        r->kind = kind;
        r->cb = cb;
        r->arg = arg;
    }
    return r;
}

// A new request with the next serial (31 bits), queued before the first ping (pings stay at the queue's end), and
// stamped with the IRX's time.
// 0x00404808
extern "C" LobbyRequest *_LobbyApiEnqueueRequestCallback(LobbyApiRef *ref, int kind, unsigned int cb, void *arg)
{
    B3_RETAIL_FRAME(0x30);
    LobbyRequest **link;
    LobbyRequest *r = _LobbyApiNewRequest(ref, kind, cb, arg);
    if (!r)
        return r;
    r->id = ref->serial;
    ref->serial = (ref->serial + 1) & 0x7FFFFFFF;
    link = &ref->queue;
    while (*link && (*link)->kind != 0x70696E67)   // 'ping'
        link = &(*link)->next;
    r->next = *link;
    *link = r;
    r->time = func_00403720();
    return r;
}

// The queue's head into out (zeroed first) and freed, when its kind is kind (any for 'DQUE'); non-zero while the
// queue is not empty.
// 0x004048B8
extern "C" int _LobbyApiDequeueRequestCallback(LobbyApiRef *ref, LobbyRequest *out, int kind)
{
    B3_RETAIL_FRAME(0x40);
    LobbyRequest *r;
    memset(out, 0, 0x5C);
    r = ref->queue;
    if (r && (r->kind == kind || kind == 0x44515545)) {   // 'DQUE'
        ref->queue = r->next;
        memcpy(out, r, 0x5C);
        func_0033C890(r);
    }
    return ref->queue != 0;
}

// The first ping whose address is key's 20 bytes (key -1: whose deadline is before now) out of the queue into out;
// 1 when one was found.
// 0x00404A10
extern "C" int _LobbyApiDequeuePingRequest(LobbyApiRef *ref, LobbyRequest *out, void *unused, int key, int now)
{
    B3_RETAIL_FRAME(0x90);
    LobbyRequest **link = &ref->queue;
    LobbyRequest *r;
    (void)unused;
    if (!*link)
        return 0;
    for (;;) {
        r = *link;
        if (r->kind == 0x70696E67) {   // 'ping'
            if (key != -1 ? memcmp(r, (void *)key, 0x14) == 0 : r->deadline < now) {
                *link = r->next;
                memcpy(out, r, 0x5C);
                func_0033C890(r);
                ref->pings = ref->pings - 1;
                return 1;
            }
        }
        if (!r->next)
            return 0;
        link = &r->next;
    }
}

// Every request in the queue out (none of their callbacks is called).
// 0x00404BD0
extern "C" void _LobbyApiClearQueue(LobbyApiRef *ref)
{
    B3_RETAIL_FRAME(0x80);
    LobbyRequest *tmp = B3_FRAME_LOCAL(LobbyRequest, 0);
    while (_LobbyApiDequeueRequestCallback(ref, tmp, 0x44515545))   // 'DQUE'
        ;
}

// A reply of kind came while the queue's head is another kind: one warning for each later request of that kind.
// 0x00404C10
extern "C" void func_00404C10(LobbyApiRef *ref, int kind)
{
    B3_RETAIL_FRAME(0x80);
    LobbyRequest *head = ref->queue;
    LobbyRequest *r;
    if (!head || head->kind == kind)
        return;
    for (r = head->next; r; r = r->next) {
        if (r->kind == kind)
            func_004046F0(ref, D_004CF360, (signed char)(kind >> 24), (signed char)(kind >> 16),
                          (signed char)(kind >> 8), (signed char)kind, (signed char)(head->kind >> 24),
                          (signed char)(head->kind >> 16), (signed char)(head->kind >> 8), (signed char)head->kind);
    }
}

// A room's population (list 0 by key; its record's +0x10 and the text at +0x14), the list touched when it changed.
// 0x00404CE8
extern "C" void _LobbyApiPopul(LobbyApiRef *ref, int key, int count)
{
    B3_RETAIL_FRAME(0x50);
    void **slot;
    unsigned char *room;
    if (!ref->lists[0].hash)
        return;
    slot = (void **)HashNumFind(ref->lists[0].hash, key);
    if (!slot)
        return;
    room = (unsigned char *)DispListGet(ref->lists[0].list, slot);
    if (!room || count == *(int *)(room + 0x10))
        return;
    *(int *)(room + 0x10) = count;
    sprintf((char *)(room + 0x14), D_004E1FB0, count);
    DispListSet(ref->lists[0].list, slot, room);
}

// ev to every callback slot of its type (types 0-5).
// 0x00404D88
extern "C" void _LobbyApiGlobalCallback(LobbyApiRef *ref, LobbyEvent *ev)
{
    B3_RETAIL_FRAME(0x60);
    LobbyCallback *c;
    if ((unsigned int)ev->type >= 6) {
        func_00400530(D_004CF3B8, ev->type);
        return;
    }
    for (c = ref->cbs; c < ref->cbs + 32; c++) {
        if (c->type == ev->type)
            c->fn(ref, ev, c->arg);
    }
}

// A one-shot callback: the holder's callback, then the slot cleared and the holder freed.
// 0x00404E30
extern "C" void _LobbyApiOneShotCB(LobbyApiRef *ref, LobbyEvent *ev, void *req)
{
    B3_RETAIL_FRAME(0x30);
    LobbyRequest *r = (LobbyRequest *)req;
    r->cb(ref, ev, r->arg);
    LobbyApiClearCallback(ref, r->id);
    func_0033C890(r);
}


// cb as a one-shot callback of type (a 'once' holder in a slot): the slot's id, -1 when the holder cannot be had.
// 0x00404E80
extern "C" int _LobbyApiSetOneShotCB(LobbyApiRef *ref, int type, unsigned int cb, void *arg)
{
    B3_RETAIL_FRAME(0x40);
    int id;
    LobbyRequest *r = _LobbyApiNewRequest(ref, 0x6F6E6365, cb, arg);   // 'once'
    if (!r)
        return -1;
    id = LobbyApiSetCallback(ref, type, 0x00404E30u /* _LobbyApiOneShotCB */, r);
    r->id = id;
    return id;
}

// [C retail's bug, kept] meant to clear a one-shot slot and free its holder; it takes ids below 6 only (a slot id has
// 0x1000 set, so its only caller, LobbyApiCancelCB, always gets the warning and 0) and then frees the address of the
// first slot's argument word, ref + 0x1110 + 12 * (id & 0x1000).
// 0x00404EF0
extern "C" int _LobbyApiCancelOneShotCB(LobbyApiRef *ref, int id)
{
    B3_RETAIL_FRAME(0x20);
    if ((unsigned int)id < 6) {
        void *p = &ref->cbs[id & 0x1000].arg;
        LobbyApiClearCallback(ref, id);
        func_0033C890(p);
        return 1;
    }
    func_00400530(D_004CF3F0, id);
    return 0;
}

// Each list with a callback whose order changed: a type-2 event {0, 2, the list's index, 0, the list}.
// 0x00404F58
extern "C" void _LobbyApiUpdateDispLists(LobbyApiRef *ref)
{
    B3_RETAIL_FRAME(0x70);
    LobbyEvent *ev = B3_FRAME_LOCAL(LobbyEvent, 0);
    LobbyList *l = ref->lists;
    int i;
    for (i = 0; i < 16; i++, l++) {
        if (l->hash && l->fn && DispListOrder(l->list) > 0) {
            ev->data = l->list;
            ev->id = 0;
            ev->type = 2;
            ev->kind = i;
            ev->code = 0;
            l->fn(ref, ev, l->arg);
        }
    }
}

// LobbyApiRerank's compare: the elements' first words, larger first.
// 0x00405000
extern "C" int func_00405000(void *ref, void *a, void *b)
{
    (void)ref;
    return **(int **)b - **(int **)a;
}

// PingManager's answer for a user ping (LobbyApiPing): its request out of the queue and its callback with a type-0
// 'ping' event (NAME, ADDR, PING); then the room users of that name get the ping as their "P" text.
// 0x00405018
extern "C" void _LobbyApiPingManagerCallback(char *addr, int ping, void *ref_)
{
    B3_RETAIL_FRAME(0x300);
    LobbyApiRef *ref = (LobbyApiRef *)ref_;
    char *name = B3_FRAME_LOCAL(char, 0);
    LobbyRequest *req = B3_FRAME_LOCAL(LobbyRequest, 0x20);
    LobbyEvent *ev = B3_FRAME_LOCAL(LobbyEvent, 0x80);
    char *rec = B3_FRAME_LOCAL(char, 0xA0);
    unsigned char *user;
    int i;
    if (_LobbyApiDequeuePingRequest(ref, req, name, (int)(unsigned int)addr, 0)) {
        strncpy(name, req->name, 0x1F);
        if (req->cb) {
            rec[0] = 0;
            TagFieldSetString(rec, 0x200, D_004E1FB8, name);
            TagFieldSetString(rec, 0x200, D_004E1FC0, addr);
            TagFieldSetNumber(rec, 0x200, D_004E1FC8, ping);
            ev->id = req->id;
            ev->kind = 0x70696E67;   // 'ping'
            ev->data = rec;
            ev->type = 0;
            ev->code = 0;
            req->cb(ref, ev, req->arg);
        }
    } else {
        name[0] = 0;
    }
    if (!ref->lists[1].hash)
        return;
    for (i = 0; (user = (unsigned char *)DispListIndex(ref->lists[1].list, i)) != 0; i++) {
        if (strcasecmp((char *)(user + 8), name) == 0) {
            sprintf((char *)(user + 0x18), D_004E1FB0, ping);
            DispListDirty(ref->lists[1].list, 1);
        }
    }
}

// Each update: PingManager's, the user pings past their deadline answered with PING 0 (event code -1), then one room
// user (in turn) pinged and its "P" text set when the ping changed.
// 0x00405180
extern "C" void _LobbyApiUpdatePing(LobbyApiRef *ref)
{
    B3_RETAIL_FRAME(0x2F0);
    LobbyRequest *req = B3_FRAME_LOCAL(LobbyRequest, 0x20);
    LobbyEvent *ev = B3_FRAME_LOCAL(LobbyEvent, 0x80);
    char *rec = B3_FRAME_LOCAL(char, 0xA0);
    char *text = B3_FRAME_LOCAL(char, 0x80);
    unsigned char *user;
    unsigned int now;
    int p;
    PingManagerUpdate(ref->ping);
    now = func_00403720();
    while (_LobbyApiDequeuePingRequest(ref, req, B3_FRAME_LOCAL(char, 0), -1, (int)now)) {
        if (!req->cb)
            continue;
        ev->code = -1;
        ev->id = req->id;
        ev->kind = 0x70696E67;   // 'ping'
        ev->type = 0;
        ev->data = rec;
        rec[0] = 0;
        TagFieldSetString(rec, 0x200, D_004E1FB8, req->name);
        TagFieldSetString(rec, 0x200, D_004E1FC0, req->addr);
        TagFieldSetNumber(rec, 0x200, D_004E1FC8, 0);
        req->cb(ref, ev, req->arg);
    }
    if (!ref->lists[1].hash)
        return;
    user = (unsigned char *)DispListIndex(ref->lists[1].list, ref->ping_user);
    if (!user) {
        ref->ping_user = 0;
        user = (unsigned char *)DispListIndex(ref->lists[1].list, 0);
        if (!user)
            return;
    }
    p = PingManagerPingAddress(ref->ping, (char *)(user + 0x198), 0, 0);
    if (p > 0) {
        sprintf(text, D_004E1FB0, p);
        if (strcmp((char *)(user + 0x18), text) != 0) {
            strcpy((char *)(user + 0x18), text);
            DispListDirty(ref->lists[1].list, 1);
        }
    }
    ref->ping_user = ref->ping_user + 1;
}

// The server ping's callback: a result is kept and the next ping is 30 s on; a timeout (0) is counted, the next ping
// now, and after three in a row the count starts again.
// 0x00405330
extern "C" void func_00405330(char *addr, int ping, void *ref_)
{
    B3_RETAIL_FRAME(0x20);
    LobbyApiRef *ref = (LobbyApiRef *)ref_;
    (void)addr;
    if (ping == 0) {
        func_004046F0(ref, D_004CF428);
        ref->icmp_fails = ref->icmp_fails + 1;
        if (ref->icmp_fails == 3)
            ref->icmp_fails = 0;
        else
            ref->icmp_next = NetTick();
        return;
    }
    ref->icmp_ping = ping;
    ref->icmp_next = NetTick() + 30000;
    ref->icmp_fails = 0;
}

// 0x004053A8
extern "C" int _LobbyApiPingServer(LobbyApiRef *ref)
{
    B3_RETAIL_FRAME(0x10);
    return func_0040BA88(ref->ping, ref->addr, func_00405330, ref);
}

// 0x004053D8
extern "C" void _LobbyApiResetServerIcmpPingState(LobbyApiRef *ref)
{
    ref->icmp_fails = 0;
    ref->icmp_next = 0;
    ref->icmp_ping = -1;
}

// The room is id / name (its population and flags kept): a type-4 'move' event with the name, then the room's users
// (list 1) and list 5 emptied.
// 0x004053F0
extern "C" void _LobbyApiProcessRoomChange(LobbyApiRef *ref, int id, char *name, int count, int flags)
{
    B3_RETAIL_FRAME(0x70);
    LobbyEvent *ev = B3_FRAME_LOCAL(LobbyEvent, 0);
    void **slot;
    ref->room = id;
    _LobbyApiPopul(ref, id, count);
    strncpy(ref->roomname, name, 0x24);
    ref->rflg = flags;
    ev->type = 4;
    ev->kind = 0x6D6F7665;   // 'move'
    ev->data = ref->roomname;
    ev->id = 0;
    ev->code = 0;
    _LobbyApiGlobalCallback(ref, ev);
    if (ref->lists[1].hash) {
        while ((slot = (void **)HasherFlush(ref->lists[1].hash)) != 0)
            func_0033C890(DispListDel(ref->lists[1].list, slot));
    }
    if (ref->lists[5].hash) {
        while ((slot = (void **)HasherFlush(ref->lists[5].hash)) != 0)
            func_0033C890(DispListDel(ref->lists[5].list, slot));
    }
}

// A user set (+uss / +ust / +usm) from its record: I T SF CF O S N D P into the 0xBC bytes at out.
// 0x004054F8
extern "C" void _LobbyApiExtractUserSet(unsigned char *out, char *rec)
{
    B3_RETAIL_FRAME(0x40);
    *(int *)(out + 0x0) = TagFieldGetNumber(TagFieldFind(rec, D_004E1FD0), 0);
    *(int *)(out + 0x4) = TagFieldGetNumber(TagFieldFind(rec, D_004E1FD8), 0);
    *(int *)(out + 0x8) = TagFieldGetFlags(TagFieldFind(rec, D_004E1FE0), 0);
    *(int *)(out + 0xC) = TagFieldGetFlags(TagFieldFind(rec, D_004E1FE8), 0);
    TagFieldGetString(TagFieldFind(rec, D_004E1FF0), (char *)(out + 0x10), 0x10, D_004E1FF8);
    *(int *)(out + 0x20) = TagFieldGetNumber(TagFieldFind(rec, D_004E2000), 0);
    TagFieldGetString(TagFieldFind(rec, D_004E2008), (char *)(out + 0x24), 0x10, D_004E1FF8);
    TagFieldGetString(TagFieldFind(rec, D_004E2010), (char *)(out + 0x34), 0x44, D_004E1FF8);
    TagFieldGetString(TagFieldFind(rec, D_004E2018), (char *)(out + 0x78), 0x44, D_004E1FF8);
}

// The `news` reply for the config (code 'new7'): its body into conf; then a type-3 'conn' event either way.
// 0x00405668
extern "C" void _LobbyApiConfigCallback(LobbyApiRef *ref, LobbyEvent *ev, void *arg)
{
    B3_RETAIL_FRAME(0x40);
    LobbyEvent *e = B3_FRAME_LOCAL(LobbyEvent, 0);
    (void)arg;
    if (ev->code == 0x6E657737)   // 'new7'
        TagFieldDupl(ref->conf, 0x804, (char *)ev->data);
    else
        func_00400530(D_004CF440);
    e->type = 3;
    e->kind = 0x636F6E6E;   // 'conn'
    e->id = 0;
    e->code = 0;
    e->data = 0;
    _LobbyApiGlobalCallback(ref, e);
}

// The state, from the game's record (SKU, SLUS, VERS, FROM and LANG required; a text with no '=' is taken as VERS),
// with its Aries session (32 KB) and the ping table; disconnected, the epoch from the clock.
// 0x004056E8
extern "C" LobbyApiRef *LobbyApiCreate(char *params, void *dbg_arg, unsigned int dbg)
{
    B3_RETAIL_FRAME(0x60);
    LobbyApiRef *ref;
    int i;
    if (!TagFieldFind(params, D_004E2020) || !TagFieldFind(params, D_004E2028) || !TagFieldFind(params, D_004E2030) ||
        !TagFieldFind(params, D_004E2038) || !TagFieldFind(params, D_004E2040)) {
        func_00400530(D_004CF470);
        return 0;
    }
    ref = (LobbyApiRef *)LobbyAlloc(0x15F8);
    if (!ref)
        return ref;
    memset(ref, 0, 0x15F8);
    if (params) {
        if (strchr(params, '='))
            TagFieldDupl(ref->params, 0x100, params);
        else
            TagFieldSetString(ref->params, 0x100, D_004E2030, params);
    }
    ref->aries = ProtoAriesCreate(0x8000);
    func_00400530(D_004CF4B0, ref->aries);
    ref->ping = PingManagerCreate(0x100);
    func_00400530(D_004CF4D8, ref->ping);
    ref->dbg_arg = dbg_arg;
    ref->dbg = dbg;
    ref->conn_timeout = 120000;
    ref->itim = 60000;
    ref->rtim = 30000;
    for (i = 31; i >= 0; i--)
        ref->cbs[i].type = -1;
    func_00400530(D_004CF508);
    LobbyApiDisconnect(ref, 0);
    func_00400530(D_004CF530);
    ref->epoch = TagFieldGetEpoch(0, 0);
    return ref;
}

// 0x004058D0
extern "C" void LobbyApiDestroy(LobbyApiRef *ref)
{
    B3_RETAIL_FRAME(0x40);
    LobbyList *l = ref->lists;
    int i;
    LobbyApiDisconnect(ref, 0x7465726D);   // 'term'
    for (i = 15; i >= 0; i--, l++) {
        if (l->hash) {
            HasherDestroy(l->hash);
            DispListDestroy(l->list);
        }
    }
    PingManagerDestroy(ref->ping);
    ProtoAriesDestroy(ref->aries);
    func_0033C890(ref);
}

// Offline: a type-3 'disc' event with reason (once), the session closed, every list emptied, the queue freed (no
// callbacks), the server ping reset, the own user record cleared.
// 0x00405958
extern "C" void LobbyApiDisconnect(LobbyApiRef *ref, int reason)
{
    B3_RETAIL_FRAME(0xB0);
    LobbyEvent *ev = B3_FRAME_LOCAL(LobbyEvent, 0);
    LobbyRequest *r;
    void **slot;
    int i;
    if (ref->state != 0x6F66666C) {   // 'offl'
        ref->state = 0x6F66666C;
        func_00400530(D_004CF550);
        ev->type = 3;
        ev->kind = 0x64697363;   // 'disc'
        ev->code = reason;
        ev->id = 0;
        ev->data = 0;
        _LobbyApiGlobalCallback(ref, ev);
    }
    func_00400530(D_004CF590);
    ProtoAriesUnconnect(ref->aries);
    func_00400530(D_004CF5B8);
    func_00400530(D_004CF5E8);
    for (i = 0; i < 16; i++) {
        if (ref->lists[i].hash) {
            while ((slot = (void **)HasherFlush(ref->lists[i].hash)) != 0)
                func_0033C890(DispListDel(ref->lists[i].list, slot));
        }
    }
    func_00400530(D_004CF610);
    func_00400530(D_004CF638);
    while ((r = ref->queue) != 0) {
        ref->queue = r->next;
        func_0033C890(r);
    }
    func_00400530(D_004CF660);
    _LobbyApiResetServerIcmpPingState(ref);
    ref->serial = 0;
    ref->pings = 0;
    memset(ref->self, 0, 0x1B0);
}


// The first free slot gets (type, fn, arg): its id is the index | 0x1000; -1 when all 32 are taken.
// 0x00405B08
extern "C" int LobbyApiSetCallback(LobbyApiRef *ref, int type, unsigned int fn, void *arg)
{
    LobbyCallback *c = ref->cbs;
    int i;
    for (i = 0; i < 32; i++, c++) {
        if (c->type == -1) {
            c->arg = arg;
            c->type = type;
            c->fn = fn;
            return i | 0x1000;
        }
    }
    return -1;
}

// 1 when the slot was in use.
// 0x00405B50
extern "C" int LobbyApiClearCallback(LobbyApiRef *ref, int id)
{
    unsigned int i = (unsigned int)id & ~0x1000u;
    if (i < 32 && ref->cbs[i].type != -1) {
        ref->cbs[i].type = -1;
        return 1;
    }
    return 0;
}

// Connects to the redirector at server:port (a '*' first: a secure session), the queue cleared; cb as a one-shot
// type-3 callback (its id returned, or its failure), 0 without one.
// 0x00405B98
extern "C" int LobbyApiConnect(LobbyApiRef *ref, char *server, int port, unsigned int cb, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x60);
    int r = 0;
    ref->addr = 0;
    ref->port0 = port;
    ref->conn_timeout = timeout;
    ref->port = port;
    _LobbyApiClearQueue(ref);
    ref->snap_1100 = 0;
    _LobbyApiResetServerIcmpPingState(ref);
    if (cb) {
        r = _LobbyApiSetOneShotCB(ref, 3, cb, arg);
        if (r < 0)
            return r;
    }
    strncpy(ref->server, server, 0x40);
    ref->server[0x3F] = 0;
    ref->state = 0x696E6974;   // 'init'
    return r;
}

// 0x00405C50
extern "C" int func_00405C50(LobbyApiRef *ref, int itim)
{
    int old = ref->itim;
    ref->itim = itim;
    return old;
}

// List i made (a table of 1000 entries in 2000 buckets, a list of 100 slots a block) with its callback.
// 0x00405C60
extern "C" DispList *func_00405C60(LobbyApiRef *ref, int i, unsigned int fn, void *arg)
{
    B3_RETAIL_FRAME(0x40);
    LobbyList *l;
    if ((unsigned int)i >= 16)
        return 0;
    l = &ref->lists[i];
    l->fn = fn;
    l->arg = arg;
    l->hash = HasherCreate(1000, 2000);
    l->list = DispListCreate(100, 100, 0);
    func_0040A7E0(l->list, l->hash);
    return l->list;
}

// List i's callback set; the list.
// 0x00405D00
extern "C" DispList *func_00405D00(LobbyApiRef *ref, int i, unsigned int fn, void *arg)
{
    LobbyList *l;
    if ((unsigned int)i >= 16)
        return 0;
    l = &ref->lists[i];
    l->fn = fn;
    l->arg = arg;
    return l->list;
}

// list (its table is its data word) emptied and destroyed; list i forgets it when it is i's; i's callback cleared.
// 0x00405D38
extern "C" void LobbyApiListFree(LobbyApiRef *ref, int i, DispList *list)
{
    B3_RETAIL_FRAME(0x80);
    Hasher *h;
    void **slot;
    if ((unsigned int)i >= 16 || !list)
        return;
    h = (Hasher *)DispListDataGet(list);
    while ((slot = (void **)HasherFlush(h)) != 0)
        func_0033C890(DispListDel(list, slot));
    HasherDestroy(h);
    DispListDestroy(list);
    if (ref->lists[i].list == list) {
        ref->lists[i].hash = 0;
        ref->lists[i].list = 0;
    }
    ref->lists[i].fn = 0;
    ref->lists[i].arg = 0;
}

// Adds to list 3 (rec a name: a zeroed 0x1B0-byte user record with it) or lists 6-9 (rec a 0xA0-byte record, its
// name at +0xC, copied); 1 added, 0 already there, -1 no such list.
// 0x00405E28
extern "C" int LobbyApiListAdd(LobbyApiRef *ref, int i, unsigned char *rec)
{
    B3_RETAIL_FRAME(0x60);
    unsigned char *c;
    void **slot;
    if ((unsigned int)i >= 16 || !ref->lists[i].hash)
        return -1;
    if (i == 3) {
        if (HashStrFind(ref->lists[3].hash, (char *)rec))
            return 0;
        c = (unsigned char *)LobbyAlloc(0x1B0);
        memset(c, 0, 0x1B0);
        strcpy((char *)(c + 8), (char *)rec);
        slot = DispListAdd(ref->lists[3].list, c);
        HashStrAdd(ref->lists[3].hash, (char *)(c + 8), slot);
        return 1;
    }
    if ((unsigned int)(i - 6) >= 4)
        return -1;
    if (HashStrFind(ref->lists[i].hash, (char *)(rec + 0xC)))
        return 0;
    c = (unsigned char *)LobbyAlloc(0xA0);
    memcpy(c, rec, 0xA0);
    slot = DispListAdd(ref->lists[i].list, c);
    HashStrAdd(ref->lists[i].hash, (char *)(c + 0xC), slot);
    return 1;
}

// Deletes name from list 3 or 6-9 (the record freed): 1, 0 not there, -1 no such list.
// 0x00406008
extern "C" int LobbyApiListDel(LobbyApiRef *ref, int i, char *name)
{
    B3_RETAIL_FRAME(0x60);
    void **slot;
    if ((unsigned int)i >= 16 || !ref->lists[i].hash)
        return -1;
    if (!((unsigned int)(i - 6) < 4 || i == 3))
        return -1;
    slot = (void **)HashStrFind(ref->lists[i].hash, name);
    if (!slot)
        return 0;
    HashStrDel(ref->lists[i].hash, name);
    func_0033C890(DispListDel(ref->lists[i].list, slot));
    return 1;
}

// 0x004060D0
extern "C" void *LobbyApiListFindByName(LobbyApiRef *ref, int i, char *name)
{
    B3_RETAIL_FRAME(0x10);
    if ((unsigned int)i >= 16 || !ref->lists[i].hash)
        return 0;
    return HashStrFind(ref->lists[i].hash, name);
}

// 0x00406118
extern "C" void *LobbyApiListFindByKey(LobbyApiRef *ref, int i, int key)
{
    B3_RETAIL_FRAME(0x10);
    if ((unsigned int)i >= 16 || !ref->lists[i].hash)
        return 0;
    return HashNumFind(ref->lists[i].hash, key);
}

// The first list without a table in [start, end) (clamped to 0-16), -1 when none.
// 0x00406160
extern "C" int func_00406160(LobbyApiRef *ref, int start, int end)
{
    int last = end < 17 ? end : 16;
    int i = -1 < start ? start : 0;
    for (; i < last; i++) {
        if (!ref->lists[i].hash)
            return i;
    }
    return -1;
}

// A number about the state by selector; -1 for an unknown one.
// 0x004061C0
extern "C" int LobbyApiInfoInt(LobbyApiRef *ref, int sel)
{
    B3_RETAIL_FRAME(0x40);
    DispList *list;
    int i, total;
    if (sel == 0x73746174)   // 'stat'
        return ref->state;
    if (sel == 0x72666C67)   // 'rflg'
        return ref->rflg;
    if (sel == 0x6578746E)   // 'extn'
        return ref->extn;
    if (sel == 0x6C6F676E)   // 'logn'
        return ((signed char)ref->self[8]) != 0;
    if (sel == 0x6C636E74) {   // 'lcnt': the lobby's users (the 'serv' block's, or the rooms' populations)
        if (ref->serv[0])
            return ref->serv[2] + ref->serv[3];
        list = ref->lists[0].list;
        total = -1;
        if (list) {
            total = 0;
            for (i = 0; i < DispListCount(list); i++)
                total += *(int *)((unsigned char *)DispListIndex(list, i) + 0x10);
        }
        return total;
    }
    if (sel == 0x6C6F636C)   // 'locl'
        return ref->locl;
    if (sel == 0x696E6174) {   // 'inat': behind a NAT (the external address is known and not the local one)
        if (!ref->extn)
            return 0;
        if (ref->locl)
            return ref->extn != ref->locl;
        return 0;
    }
    if (sel == 0x6D6F7265)   // 'more'
        return ref->more;
    if (sel == 0x736C6F74)   // 'slot'
        return ref->slot;
    if (sel == 0x686F7374) {   // 'host'
        if (!ref->aries)
            return 0;
        return ProtoAriesStatus(ref->aries, 0x61646472);   // 'addr'
    }
    if (sel == 0x73656375) {   // 'secu'
        if (!ref->aries)
            return 0;
        return ProtoAriesStatus(ref->aries, 0x73656375);
    }
    return -1;
}

// A block of the state by selector; 0 for an unknown one.
// 0x00406378
extern "C" void *LobbyApiInfoPtr(LobbyApiRef *ref, int sel)
{
    if (sel == 0x75736572 || sel == 0x61636374)   // 'user', 'acct'
        return ref->user;
    if (sel == 0x70657273)   // 'pers'
        return ref->self + 8;
    if (sel == 0x726F6F6D)   // 'room'
        return ref->roomname;
    if (sel == 0x636F6E66)   // 'conf'
        return ref->conf;
    if (sel == 0x61757464)   // 'autd'
        return ref->autd;
    if (sel == 0x70657264)   // 'perd'
        return ref->perd;
    if (sel == 0x73656C66)   // 'self'
        return ref->self;
    if (sel == 0x73657276)   // 'serv'
        return ref->serv;
    return 0;
}

// Sends a request of kind with body (in the states 'idle', 'auth', 'acct', 'skey'), queued with its callback: its
// id; -1 the state, -2 no request. 'auth' / 'acct' / 'pass' get the create-time record merged in and PASS scrambled
// (TagFieldSetCrypt with the mask and MASK, or SSC2 with the key and a '~'); 'snap' empties the list its CHAN names
// (6-9); 'move' to a room of the list by NAME adds its IDENT.
// 0x00406430
extern "C" int LobbyApiRequestCB(LobbyApiRef *ref, int kind, char *body, unsigned int cb, void *arg)
{
    B3_RETAIL_FRAME(0x2D0);
    char *buf = B3_FRAME_LOCAL(char, 0);
    char *pass = B3_FRAME_LOCAL(char, 0x200);
    char *room = B3_FRAME_LOCAL(char, 0x220);
    LobbyRequest *req;
    void **slot;
    unsigned char *r;
    int st = ref->state, n;
    if (st != 0x69646C65 && st != 0x61757468 && st != 0x61636374 && st != 0x736B6579)   // 'idle' 'auth' 'acct' 'skey'
        return -1;
    req = _LobbyApiEnqueueRequestCallback(ref, kind, cb, arg);
    if (!req)
        return -2;
    if (kind == 0x61757468 || kind == 0x61636374 || kind == 0x70617373) {   // 'auth' 'acct' 'pass'
        TagFieldDupl(buf, 0x200, ref->params);
        TagFieldSetMerge(buf, 0x200, body);
        TagFieldGetString(TagFieldFind(buf, D_004E2048), pass + 1, 0x1F, D_004E1FF8);
        if (ref->key[0] == 0) {
            TagFieldSetCrypt(buf, 0x200, D_004E2048, ref->mask, pass + 1);
            TagFieldSetNumber(buf, 0x200, D_004E2050, ref->sess);
        } else {
            pass[0] = '~';
            CryptSSC2StringEncrypt(pass + 1, 0x1F, pass + 1, ref->key, 0x10, 0x10);
            TagFieldSetString(buf, 0x200, D_004E2048, pass);
        }
        body = buf;
    }
    if (kind == 0x736E6170) {   // 'snap'
        n = TagFieldGetNumber(TagFieldFind(body, D_004E2058), 0);
        if ((unsigned int)(n - 6) < 4 && ref->lists[n].hash) {
            while ((slot = (void **)HasherFlush(ref->lists[n].hash)) != 0)
                func_0033C890(DispListDel(ref->lists[n].list, slot));
        }
        ref->snap_10FC = 0;
        ref->snap_1100 = ref->snap_1100 + 1;
    }
    if (kind == 0x6D6F7665 && ref->lists[0].hash) {   // 'move'
        TagFieldGetString(TagFieldFind(body, D_004E1FB8), room, 0x24, D_004E1FF8);
        if (room[0]) {
            HasherEnumInit(ref->lists[0].hash);
            while ((slot = (void **)HasherEnum(ref->lists[0].hash, 0)) != 0) {
                r = (unsigned char *)DispListGet(ref->lists[0].list, slot);
                if (strcasecmp((char *)(r + 0x1C), room) == 0) {
                    TagFieldDupl(buf, 0x200, body);
                    TagFieldSetNumber(buf, 0x200, D_004E2060, *(int *)r);
                    body = buf;
                    break;
                }
            }
        }
    }
    ProtoAriesSend(ref->aries, kind, 0, body, -1);
    return req->id;
}

// Takes away the callback of request id (-1: of all; a slot id: the one-shot path, see _LobbyApiCancelOneShotCB);
// 1 when one was found.
// 0x00406758
extern "C" int LobbyApiCancelCB(LobbyApiRef *ref, int id)
{
    B3_RETAIL_FRAME(0x10);
    LobbyRequest **link;
    int found = 0;
    if (id & 0x1000)
        return _LobbyApiCancelOneShotCB(ref, id);
    for (link = &ref->queue; *link; link = &(*link)->next) {
        if ((*link)->id == id || id == -1) {
            (*link)->cb = 0;
            found = 1;
        }
    }
    return found;
}

// Pings addr (20 bytes of text) for name with a deadline timeout ms on, through PingManager (its cached result
// dropped first): the request's id; -1 the state, -2 no PingManager, -3 64 pings queued, -4 no request.
// 0x004067D0
extern "C" int LobbyApiPing(LobbyApiRef *ref, char *name, char *addr, int timeout, unsigned int cb, void *arg)
{
    B3_RETAIL_FRAME(0x60);
    LobbyRequest *req;
    int st = ref->state;
    if (st != 0x636F6E6E && st != 0x69646C65 && st != 0x61757468 && st != 0x61636374)   // 'conn' 'idle' 'auth' 'acct'
        return -1;
    if (!ref->ping)
        return -2;
    if (ref->pings >= 0x40)
        return -3;
    req = _LobbyApiEnqueueRequestCallback(ref, 0x70696E67, cb, arg);   // 'ping'
    if (!req)
        return -4;
    ref->pings = ref->pings + 1;
    memcpy(req->addr, addr, 0x14);
    req->deadline = (int)(func_00403720() + timeout);
    strncpy(req->name, name, 0x1F);
    PingManagerInvalidateAddress(ref->ping, addr);
    PingManagerPingAddress(ref->ping, addr, _LobbyApiPingManagerCallback, ref);
    return req->id;
}

// The debug line for a message received: "recv: kind/code" ('****' / 'conn' 'disc' '----' for the connection's own
// events), then its body when it is text (tabs, newlines and returns allowed; up to 0xF0 bytes).
// 0x00406920
extern "C" void func_00406920(LobbyApiRef *ref, LobbyEvent *ev)
{
    B3_RETAIL_FRAME(0x40);
    char *data = (char *)ev->data;
    int code = ev->code, kind = ev->kind, n = 0, bin = 0, c;
    char *p;
    if (!data)
        data = D_004E1FF8;
    if (code == 0)
        code = 0x2D2D2D2D;   // '----'
    if (kind == -1) {
        kind = 0x2A2A2A2A;   // '****'
        if (code == -1)
            code = 0x636F6E6E;   // 'conn'
        else if (code == (int)0xFEFEFEFE)
            code = 0x64697363;   // 'disc'
        else
            code = 0x2D2D2D2D;
    }
    func_004046F0(ref, D_004CF688, kind >> 24, kind >> 16, kind >> 8, kind, code >> 24, code >> 16, code >> 8, code);
    c = (signed char)data[0];
    if (c != 0 && c < 0x7F) {
        p = data;
        for (;;) {
            if (c < 0x20) {
                if ((unsigned int)((unsigned char)*p - 9) >= 2 && c != 0xD) {
                    bin = 1;
                    break;
                }
            }
            p++;
            c = (signed char)*p;
            n++;
            if (c == 0 || !(c < 0x7F))
                break;
        }
    }
    if (n == 0)
        func_004046F0(ref, D_004CF6A8);
    else if (bin == 1)
        func_004046F0(ref, D_004CF6B8);
    else if (!(n < 0xF1))
        func_004046F0(ref, D_004CF6C8);
    else {
        func_004046F0(ref, D_004E2068, data);
        func_004046F0(ref, D_004E2070);
    }
}

// The ranks (list 2): scores of 0 or less become 500 "bogus", sorted (larger first), ranked (ties share a rank), and
// all but the first max deleted; the count kept (at most max), -1 without the list.
// 0x00406AD0
extern "C" int LobbyApiRerank(LobbyApiRef *ref, int max)
{
    B3_RETAIL_FRAME(0xA0);
    Hasher *h = ref->lists[2].hash;
    DispList *list = ref->lists[2].list;
    int **arr;
    int *rec;
    int n, i, count, rank, last;
    if (!h || !list)
        return -1;
    n = DispListCount(list) << 2;
    arr = (int **)LobbyAlloc(n);
    memset(arr, 0, n);
    for (i = 0; (rec = (int *)DispListIndex(list, i)) != 0; i++) {
        if (rec[0] <= 0) {
            rec[0] = 500;
            memcpy(rec + 3, D_004E2078, 6);
        }
        arr[i] = rec;
    }
    count = i;
    LobbyMSort(ref, arr, count, 4, func_00405000);
    rank = 0;
    last = -1;
    for (i = 0; i < count; i++) {
        rec = arr[i];
        if (i < max) {
            if (rec[0] != last) {
                last = rec[0];
                rank++;
            }
            rec[1] = rank;
        } else {
            func_0033C890(DispListDel(list, (void **)HashStrDel(h, (char *)(rec + 3))));
        }
    }
    func_0033C890(arr);
    return i < max ? i : max;
}

// The room to join among the shown rooms whose flags & mask are value and whose name starts with prefix: the fullest
// (users * 100 / size) below limit, else the emptiest; def without the room list.
// 0x00406C70
extern "C" int func_00406C70(LobbyApiRef *ref, int limit, int mask, int value, char *prefix, int def)
{
    B3_RETAIL_FRAME(0xB0);
    int best = def, emptiest = def, best_pct = -1, min_pct = 999, i, pct;
    unsigned char *room;
    if (!prefix)
        prefix = D_004E1FF8;
    if (!ref->lists[0].hash)
        return def;
    DispListDirty(ref->lists[0].list, DispListOrder(ref->lists[0].list));
    for (i = 0; i < func_0040A5D0(ref->lists[0].list); i++) {
        room = (unsigned char *)DispListIndex(ref->lists[0].list, i);
        if ((*(int *)(room + 8) & mask) != value)
            continue;
        if (strncmp((char *)(room + 0x1C), prefix, strlen(prefix)) != 0)
            continue;
        pct = *(int *)(room + 0x10) * 100 / *(int *)(room + 0xC);
        if (pct < limit && best_pct < pct) {
            best = i;
            best_pct = pct;
        }
        if (pct < min_pct) {
            min_pct = pct;
            emptiest = i;
        }
    }
    if (best_pct < 0)
        best = emptiest;
    return best;
}

// The room's entry rules (at +0xE0 of its record) against the own ones.
// 0x00406DE8
extern "C" int LobbyApiRoomEntry(LobbyApiRef *ref, unsigned char *room)
{
    B3_RETAIL_FRAME(0x10);
    if (!ref || !room)
        return 0;
    return LobbyApiCheckRoomEntry((int *)(room + 0xE0), ref->rules);
}

// A game (+mgm): the 0x4E0-byte play record from its fields, the players (OPID%d .. OPFLAG%d, 0x64 bytes each from
// +0x1C0) and the parts (PARTSIZE%d, PARTPARAMS%d, 0x28 bytes each from +0x16C); SESS, or "host-guest-WHEN" made of
// the first two players' names.
// 0x004090E8
extern "C" void LobbyApiExtractPlayRecord(unsigned char *out, char *rec)
{
    B3_RETAIL_FRAME(0xC0);
    char *tag = B3_FRAME_LOCAL(char, 0);
    unsigned char *p;
    char *f;
    int i;
    memset(out, 0, 0x4E0);
    *(int *)(out + 0x0) = TagFieldGetNumber(TagFieldFind(rec, D_004E2060), -1);
    TagFieldGetString(TagFieldFind(rec, D_004E1FB8), (char *)(out + 0x4), 0x24, D_004E1FF8);
    TagFieldGetString(TagFieldFind(rec, D_004E21B8), (char *)(out + 0x28), 0x10, D_004E1FF8);
    TagFieldGetString(TagFieldFind(rec, D_004E21C0), (char *)(out + 0x38), 0x10, D_004E1FF8);
    TagFieldGetString(TagFieldFind(rec, D_004E21C8), (char *)(out + 0x8C), 0x84, D_004E1FF8);
    *(int *)(out + 0x48) = TagFieldGetNumber(TagFieldFind(rec, D_004E21D0), 0);
    *(int *)(out + 0x110) = TagFieldGetNumber(TagFieldFind(rec, D_004CF780), 0);
    *(int *)(out + 0x114) = TagFieldGetNumber(TagFieldFind(rec, D_004CF790), 0);
    *(int *)(out + 0x1BC) = TagFieldGetNumber(TagFieldFind(rec, D_004E21A8), 0);
    *(int *)(out + 0x118) = TagFieldGetNumber(TagFieldFind(rec, D_004E21D8), 0);
    *(int *)(out + 0x11C) = TagFieldGetNumber(TagFieldFind(rec, D_004E21E0), 0);
    *(int *)(out + 0x168) = TagFieldGetNumber(TagFieldFind(rec, D_004E21E8), 0);
    *(int *)(out + 0x120) = TagFieldGetNumber(TagFieldFind(rec, D_004E21F0), 0);
    *(unsigned int *)(out + 0x124) = TagFieldGetEpoch(TagFieldFind(rec, D_004E21F8), 0);
    TagFieldGetString(TagFieldFind(rec, D_004E2200), (char *)(out + 0x128), 0x40, D_004E1FF8);
    for (i = 0; i < *(int *)(out + 0x1BC); i++) {
        p = out + 0x1C0 + i * 0x64;
        sprintf(tag, D_004E2208, i);
        *(int *)(p + 0x0) = TagFieldGetNumber(TagFieldFind(rec, tag), 0);
        sprintf(tag, D_004E2210, i);
        TagFieldGetString(TagFieldFind(rec, tag), (char *)(p + 0x4), 0x10, D_004E1FF8);
        sprintf(tag, D_004E2218, i);
        *(unsigned int *)(p + 0x14) = TagFieldGetAddress(TagFieldFind(rec, tag), 0);
        sprintf(tag, D_004E2220, i);
        *(unsigned int *)(p + 0x18) = TagFieldGetAddress(TagFieldFind(rec, tag), 0);
        sprintf(tag, D_004E2228, i);
        TagFieldGetString(TagFieldFind(rec, tag), (char *)(p + 0x1C), 0x1C, D_004E1FF8);
        sprintf(tag, D_004CF7A0, i);
        *(int *)(p + 0x38) = TagFieldGetNumber(TagFieldFind(rec, tag), 0);
        sprintf(tag, D_004CF7B0, i);
        TagFieldGetString(TagFieldFind(rec, tag), (char *)(p + 0x40), 0x24, D_004E1FF8);
        sprintf(tag, D_004CF7C0, i);
        *(int *)(p + 0x3C) = TagFieldGetNumber(TagFieldFind(rec, tag), 0);
    }
    for (i = 0; i < *(int *)(out + 0x168); i++) {
        sprintf(tag, D_004CF7D0, i);
        *(int *)(out + 0x16C + i * 0x28) = TagFieldGetNumber(TagFieldFind(rec, tag), 0);
        sprintf(tag, D_004CF7E0, i);
        TagFieldGetString(TagFieldFind(rec, tag), (char *)(out + 0x170 + i * 0x28), 0x24, 0);
    }
    f = TagFieldFind(rec, D_004E20A0);
    if (f)
        TagFieldGetString(f, (char *)(out + 0x4C), 0x40, D_004E1FF8);
    else
        sprintf((char *)(out + 0x4C), D_004CF7F0, (char *)(out + 0x1C4), (char *)(out + 0x228),
                *(unsigned int *)(out + 0x124));
}

// A user (+who, +usr): the 0x1B0-byte user record from I N F A P S X G AT CL LV MD WT WI R, up to four US items, HW,
// RP (and its "%03d"), MA (the address text, from A when there is none) and LA.
// 0x00409618
extern "C" void LobbyApiExtractUserRecord(unsigned char *out, char *rec)
{
    B3_RETAIL_FRAME(0xA0);
    int i;
    memset(out, 0, 0x1B0);
    *(int *)(out + 0x0) = TagFieldGetNumber(TagFieldFind(rec, D_004E1FD0), 0);
    TagFieldGetString(TagFieldFind(rec, D_004E2008), (char *)(out + 0x8), 0x10, D_004E1FF8);
    *(int *)(out + 0x4) = TagFieldGetFlags(TagFieldFind(rec, D_004E20E0), 0);
    *(unsigned int *)(out + 0x20) = TagFieldGetAddress(TagFieldFind(rec, D_004E2120), 0);
    TagFieldGetString(TagFieldFind(rec, D_004E2018), (char *)(out + 0x18), 0x8, D_004E1FF8);
    TagFieldGetString(TagFieldFind(rec, D_004E2000), (char *)(out + 0x28), 0x84, D_004E1FF8);
    TagFieldGetString(TagFieldFind(rec, D_004E2230), (char *)(out + 0xAC), 0x84, D_004E1FF8);
    *(int *)(out + 0x130) = TagFieldGetNumber(TagFieldFind(rec, D_004E2158), 0);
    *(int *)(out + 0x134) = TagFieldGetFlags(TagFieldFind(rec, D_004E2238), 0);
    LobbyApiColor(out + 0x138, TagFieldGetNumber(TagFieldFind(rec, D_004E2240), 0));
    *(int *)(out + 0x13C) = TagFieldGetNumber(TagFieldFind(rec, D_004E2248), 0);
    *(int *)(out + 0x140) = TagFieldGetNumber(TagFieldFind(rec, D_004E2250), 0);
    *(int *)(out + 0x144) = TagFieldGetNumber(TagFieldFind(rec, D_004E2258), -1);
    *(int *)(out + 0x148) = TagFieldGetNumber(TagFieldFind(rec, D_004E2260), -1);
    *(int *)(out + 0x24) = TagFieldGetNumber(TagFieldFind(rec, D_004E2160), 0);
    for (i = 0; i < 4; i++) {
        TagFieldGetDelim(TagFieldFind(rec, D_004E2268), (char *)(out + 0x14C + i * 0x10), 0x10, D_004E1FF8, i, ',');
        if (!out[0x14C + i * 0x10])
            break;
    }
    *(int *)(out + 0x18C) = TagFieldGetNumber(TagFieldFind(rec, D_004E2270), 0);
    *(int *)(out + 0x190) = TagFieldGetNumber(TagFieldFind(rec, D_004E2278), 0);
    sprintf((char *)(out + 0x194), D_004E2280, *(int *)(out + 0x190));
    TagFieldGetString(TagFieldFind(rec, D_004E2288), (char *)(out + 0x198), 0x14, D_004E1FF8);
    *(unsigned int *)(out + 0x1AC) = TagFieldGetAddress(TagFieldFind(rec, D_004E2290), 0);
    if (!out[0x198])
        DirtyAddrFromHostAddr((char *)(out + 0x198), (unsigned int *)(out + 0x20));
}
