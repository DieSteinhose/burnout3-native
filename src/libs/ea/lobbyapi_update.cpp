// EA DirtySock LobbyApiUpdate (retail 0x406E20, 0x22C4 bytes): LobbyApi's state machine, called each frame. Written
// from the retail asm (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the
// asm, [L], [G]. Checked against retail in tests/test_ea.cpp.
//
// [C] In 'init' it connects to the redirector (a '*' before the address: port + 1 and `secu` on, unless the session
// already has its crypto); then every update: the reply deadline (moved on by long pauses between updates; passed:
// disconnect 'time'), the oldest request's age (over rtim: 'time'), the clock (epoch seconds), the pings; then each
// frame the session has: the deadline renewed (itim), '~png' answered at once (TIME: the server ping, when there is
// one), every other frame dequeues its request (when the queue's head is of its kind), goes to the slots as a type-0
// event and to its request's callback, then to the kind's handler below. The frames of kind -1 are the session's own:
// code -1 connected, 0xFEFEFEFE closed. After the frames: the lists' callbacks, the server ping every 30 s, and a
// type-5 event (an update).
//
// Retail's kept: the +rom, +usr, +uss, +usm, +rnk, +snp and +agm / +gam records come from LobbyAlloc unchecked; a +uss
// for a missing list 10 leaks its record; a +ust without N clears the set of that id, one with N fills the set of that
// id, else the last empty one, else none.
#include "ea/dirtysock.h"

extern char D_004CF6D8[];   // "connecting to redir @ %s:%d\n"
extern char D_004CF6F8[];   // "lobbyapi: timing out due to %d ms '%c%c%c%c' transaction delay\n"
extern char D_004CF738[];   // "RC4+MD5-V2"
extern char D_004CF748[];   // "connecting to slave @ %u.%u.%u.%u:%hu\n"
extern char D_004CF770[];   // "Public Key"
extern char D_004E1FB0[];   // "%d"
extern char D_004E1FB8[];   // "NAME"
extern char D_004E1FC0[];   // "ADDR"
extern char D_004E1FD0[];   // "I"
extern char D_004E1FD8[];   // "T"
extern char D_004E1FF0[];   // "O"
extern char D_004E1FF8[];   // ""
extern char D_004E2000[];   // "S"
extern char D_004E2008[];   // "N"
extern char D_004E2010[];   // "D"
extern char D_004E2018[];   // "P"
extern char D_004E2050[];   // "MASK"
extern char D_004E2058[];   // "CHAN"
extern char D_004E2060[];   // "IDENT"
extern char D_004E2080[];   // "TIME"
extern char D_004E2088[];   // "REF"
extern char D_004E2090[];   // "DIRECT"
extern char D_004E2098[];   // "PORT"
extern char D_004E20A0[];   // "SESS"
extern char D_004E20A8[];   // "DOWN"
extern char D_004E20B0[];   // "SKEY"
extern char D_004E20B8[];   // "NAME=7"
extern char D_004E20C0[];   // "MORE"
extern char D_004E20C8[];   // "SLOTS"
extern char D_004E20D0[];   // "STATS"
extern char D_004E20D8[];   // "PERS"
extern char D_004E20E0[];   // "F"
extern char D_004E20E8[];   // "C"
extern char D_004E20F0[];   // "l*"
extern char D_004E20F8[];   // "RI"
extern char D_004E2100[];   // "RT"
extern char D_004E2108[];   // "RM"
extern char D_004E2110[];   // "RF"
extern char D_004E2118[];   // "H"
extern char D_004E2120[];   // "A"
extern char D_004E2128[];   // "L"
extern char D_004E2130[];   // "No"
extern char D_004E2138[];   // "Yes"
extern char D_004E2140[];   // "---"
extern char D_004E2148[];   // "~%dms"
extern char D_004E2150[];   // "Z"
extern char D_004E2158[];   // "G"
extern char D_004E2160[];   // "R"
extern char D_004E2168[];   // "UIL"
extern char D_004E2170[];   // "UIR"
extern char D_004E2178[];   // "UIG"
extern char D_004E2180[];   // "GIP"
extern char D_004E2188[];   // "GCR"
extern char D_004E2190[];   // "GCM"
extern char D_004E2198[];   // "LIDENT"
extern char D_004E21A0[];   // "LCOUNT"
extern char D_004E21A8[];   // "COUNT"
extern char D_004E21B0[];   // "FLAGS"

// the frame ProtoAriesPeek fills in [C sp+0x3B0]
struct LobbyFrame {
    int kind;
    int code;
    char *body;
};

// a type-`type` event {0, type, kind, code, data} to the slots
static void LobbyApiUpdate_inl1(LobbyApiRef *ref, LobbyEvent *ev, int type, int kind, int code, void *data)
{
    ev->id = 0;
    ev->type = type;
    ev->kind = kind;
    ev->code = code;
    ev->data = data;
    _LobbyApiGlobalCallback(ref, ev);
}

// every entry of a list out and freed
static void LobbyApiUpdate_inl2(LobbyList *l)
{
    void **slot;
    while ((slot = (void **)HasherFlush(l->hash)) != 0)
        func_0033C890(DispListDel(l->list, slot));
}

// rec into list l under its number key: over the entry of that key (copied in, rec freed), or added
static void LobbyApiUpdate_inl3(LobbyList *l, int key, unsigned char *rec, int size)
{
    void **slot = (void **)HashNumFind(l->hash, key);
    unsigned char *old;
    if (slot) {
        old = (unsigned char *)DispListGet(l->list, slot);
        memcpy(old, rec, size);
        DispListSet(l->list, slot, old);
        func_0033C890(rec);
    } else {
        slot = DispListAdd(l->list, rec);
        HashNumAdd(l->hash, key, slot);
    }
}

// the entry of number key out of list l and freed
static void LobbyApiUpdate_inl4(LobbyList *l, int key)
{
    void **slot = (void **)HashNumFind(l->hash, key);
    if (slot) {
        HashNumDel(l->hash, key);
        func_0033C890(DispListDel(l->list, slot));
    }
}

// rec into list l under its name: over the entry of that name (copied in, rec freed), or added
static void LobbyApiUpdate_inl5(LobbyList *l, char *name, unsigned char *rec, int size)
{
    void **slot = (void **)HashStrFind(l->hash, name);
    unsigned char *old;
    if (!slot) {
        slot = DispListAdd(l->list, rec);
        HashStrAdd(l->hash, name, slot);
    } else {
        old = (unsigned char *)DispListGet(l->list, slot);
        memcpy(old, rec, size);
        DispListSet(l->list, slot, old);
        func_0033C890(rec);
    }
}

// 0x00406E20
extern "C" void LobbyApiUpdate(LobbyApiRef *ref)
{
    B3_RETAIL_FRAME(0x470);
    char *buf = B3_FRAME_LOCAL(char, 0);                        // [C sp+0x000: a record built (0x100)]
    LobbyEvent *ev = B3_FRAME_LOCAL(LobbyEvent, 0x100);         // [C sp+0x100]
    LobbyRequest *req = B3_FRAME_LOCAL(LobbyRequest, 0x120);    // [C sp+0x120: the frame's request]
    char *roomname = B3_FRAME_LOCAL(char, 0x180);               // [C sp+0x180]
    char *pops = B3_FRAME_LOCAL(char, 0x1B0);                   // [C sp+0x1B0: +pop's Z (0x200)]
    LobbyFrame *fr = B3_FRAME_LOCAL(LobbyFrame, 0x3B0);         // [C sp+0x3B0: the frame ProtoAriesPeek gives]
    int *kind = &fr->kind;
    int *code = &fr->code;
    char **body = &fr->body;
    unsigned int now, ms, addr;
    char *server;
    unsigned char *rec, *p;
    LobbyRequest *head;
    LobbyList *l;
    int secure, len, d, i, k, n, id, cnt, flags;
    if (!ref->aries)
        return;
    if (ref->state == 0x696E6974) {   // 'init': to the redirector
        server = ref->server;
        secure = server[0] == '*';
        ProtoAriesUnconnect(ref->aries);
        if (secure && ProtoAriesStatus(ref->aries, 0x63727970) == 0) {   // 'cryp'
            ProtoAriesConnect(ref->aries, server + 1, 0, ref->port0 + 1);
            func_00403610(ref->aries, 1);
        } else {
            ProtoAriesConnect(ref->aries, secure ? server + 1 : server, 0, ref->port0);
        }
        func_004046F0(ref, D_004CF6D8, server, ref->port);
        ref->state = 0x72646972;   // 'rdir'
        ref->deadline = (int)(func_00403720() + ref->conn_timeout);
    }
    now = func_00403720();
    if (ref->state != 0x6F66666C) {   // 'offl'
        if (ref->last) {
            d = (int)(now - ref->last);
            if (!(d < 5001))
                ref->deadline = ref->deadline + d;
        }
        if (ref->deadline - (int)now < 0)
            LobbyApiDisconnect(ref, 0x74696D65);   // 'time'
        head = ref->queue;
        if (head) {
            d = (int)(now - head->time);
            if (ref->rtim < d) {
                func_004046F0(ref, D_004CF6F8, d, head->kind >> 24, head->kind >> 16, head->kind >> 8, head->kind);
                LobbyApiDisconnect(ref, 0x74696D65);
            }
        }
    }
    ref->last = now;
    if (ref->tick == 0)
        ref->tick = now;
    ms = ref->ms + (now - ref->tick);
    ref->tick = now;
    ref->epoch = ref->epoch + ms / 1000;
    ref->ms = ms % 1000;
    if (ref->state == 0x7465726D || ref->state == 0x6F66666C)   // 'term', 'offl'
        return;
    _LobbyApiUpdatePing(ref);
    while ((len = ProtoAriesPeek(ref->aries, kind, code, body)) >= 0) {
        ref->deadline = (int)now + ref->itim;
        if (*kind == 0x7E706E67) {   // '~png': answered (with TIME, the server ping), the clock set from REF
            if (ref->icmp_ping != -1) {
                TagFieldDupl(buf, 0x100, *body);
                len = -1;
                TagFieldSetNumber(buf, 0x100, D_004E2080, ref->icmp_ping);
                *body = buf;
            }
            d = (int)TagFieldGetEpoch(TagFieldFind(*body, D_004E2088), 0);
            ref->tick = 0;
            ref->ms = 0;
            ref->epoch = (unsigned int)d;
            *code = 0;
            ProtoAriesSend(ref->aries, *kind, 0, *body, len);
            ProtoAriesRecv(ref->aries, 0, 0, 0, 0);
            continue;
        }
        _LobbyApiDequeueRequestCallback(ref, req, *kind);
        ev->code = *code;
        ev->id = req->id;
        ev->kind = *kind;
        ev->data = *body;
        ev->type = 0;
        _LobbyApiGlobalCallback(ref, ev);
        func_00404C10(ref, *kind);
        if (req->cb)
            req->cb(ref, ev, req->arg);
        if (ref->state == 0x72646972) {   // 'rdir': the redirector
            if (*kind == -1 && *code == -1) {   // connected: the cipher and the game's record
                TagFieldDupl(buf, 0x100, ref->params);
                ProtoAriesSend(ref->aries, 0x40746963, 0, D_004CF738, -1);   // '@tic'
                ProtoAriesSend(ref->aries, 0x40646972, 0, buf, -1);          // '@dir'
            }
            if (*kind == 0x40746963)
                func_00403690(ref->aries, (unsigned char *)*body, len);
            if (*kind == 0x40646972) {   // the slave's address, or DOWN
                ref->locl = (int)ProtoAriesStatus(ref->aries, 0x6C616472);   // 'ladr'
                if (!TagFieldFind(*body, D_004E2090)) {
                    ref->addr = TagFieldGetAddress(TagFieldFind(*body, D_004E1FC0), 0);
                    ref->port = TagFieldGetNumber(TagFieldFind(*body, D_004E2098), 0);
                }
                ref->sess = TagFieldGetNumber(TagFieldFind(*body, D_004E20A0), 0);
                TagFieldGetString(TagFieldFind(*body, D_004E2050), ref->mask, 0x40, D_004E1FF8);
                ProtoAriesUnconnect(ref->aries);
                if (ref->addr) {   // to the slave
                    ref->state = 0x636F6E6E;   // 'conn'
                    _LobbyApiPingServer(ref);
                    addr = ref->addr;
                    func_004046F0(ref, D_004CF748, addr >> 24, (addr >> 16) & 0xFF, (addr >> 8) & 0xFF, addr & 0xFF,
                                  ref->port);
                    ProtoAriesConnect(ref->aries, 0, ref->addr, ref->port);
                    break;
                }
                TagFieldGetString(TagFieldFind(*body, D_004E20A8), buf, 0x100, D_004E1FF8);
                LobbyApiUpdate_inl1(ref, ev, 3, 0x64697363, 0x646F776E, buf);   // 'disc' 'down'
            }
            if (*kind == -1 && *code == (int)0xFEFEFEFE && ProtoAriesStatus(ref->aries, 0x63727970) != 0) {
                func_00403690(ref->aries, 0, 0);   // closed with crypto on: again from 'init'
                ref->state = 0x696E6974;
                return;
            }
            *kind = 0;
        }
        if (*kind == -1 && *code == -1) {   // connected to the slave: addr, skey, then the config
            k = ProtoAriesStatus(ref->aries, 0x6C707274);   // 'lprt'
            buf[0] = 0;
            TagFieldSetAddress(buf, 0x100, D_004E1FC0, (unsigned int)ref->locl);
            TagFieldSetNumber(buf, 0x100, D_004E2098, k);
            ProtoAriesSend(ref->aries, 0x61646472, 0, buf, -1);   // 'addr'
            buf[0] = 0;
            TagFieldSetBinary(buf, 0x100, D_004E20B0, (unsigned char *)D_004CF770, 10);
            ProtoAriesSend(ref->aries, 0x736B6579, 0, buf, -1);   // 'skey'
            ref->more = 1;
            ref->state = 0x736B6579;
            *kind = 0x636F6E6E;   // 'conn'
            *code = 0;
            // 'news' NAME=7, the config
            LobbyApiRequestCB(ref, 0x6E657773, D_004E20B8, 0x00405668u /* _LobbyApiConfigCallback */, 0);
        }
        if (ref->state == 0x736B6579 && (*kind == 0x736B6579 || *kind == 0x73656C65) && *code == 0) {   // 'skey' 'sele'
            if (*kind == 0x736B6579)
                TagFieldGetBinary(TagFieldFind(*body, D_004E20B0), ref->key, 0x10);
            ref->state = 0x69646C65;   // 'idle'
            *kind = 0x636F6E6E;
            *code = 0;
            ref->icmp_next = now;
        }
        if (*kind == -1 && *code == (int)0xFEFEFEFE && ref->state != 0x636F6E6E)
            LobbyApiDisconnect(ref, 0x73657276);   // 'serv'
        if (*code == 0x61757468)   // 'auth'
            LobbyApiDisconnect(ref, 0x61757468);
        if (*kind == 0x61757468 && *code == 0) {
            ref->state = *kind;
            TagFieldGetString(TagFieldFind(*body, D_004E1FB8), ref->user, 0x14, D_004E1FF8);
            ref->extn = (int)TagFieldGetAddress(TagFieldFind(*body, D_004E1FC0), 0);
        }
        if (*kind == 0x61636374 && *code == 0)   // 'acct'
            ref->state = *kind;
        if (*kind == 0x736E6170) {   // 'snap': the last reply names the channel
            ref->snap_1100 = ref->snap_1100 - 1;
            if (ref->snap_1100 == 0 && *code == 0)
                ref->snap_10FC = TagFieldGetNumber(TagFieldFind(*body, D_004E2058), 0);
        }
        if (*kind == 0x61757468)
            TagFieldDupl(ref->autd, 0x200, *body);
        if (*kind == 0x70657273)   // 'pers'
            TagFieldDupl(ref->perd, 0x200, *body);
        if (*kind == 0x73656C65 && *code == 0) {   // 'sele'
            ref->more = TagFieldGetNumber(TagFieldFind(*body, D_004E20C0), 0);
            ref->slot = TagFieldGetNumber(TagFieldFind(*body, D_004E20C8), 0);
            if (TagFieldGetNumber(TagFieldFind(*body, D_004E20D0), 0)) {
                if (ref->serv[0] == 0)
                    ref->serv[1] = 0;
                ref->serv[0] = 1;
            } else {
                ref->serv[1] = 0;
                ref->serv[0] = 0;
            }
        }
        if (*kind == 0x70657273 && *code == 0) {
            TagFieldGetString(TagFieldFind(*body, D_004E20D8), (char *)(ref->self + 8), 0x10, D_004E1FF8);
            ref->icmp_next = now;
        }
        if (*kind == 0x2B736573)   // '+ses'
            LobbyApiUpdate_inl1(ref, ev, 4, 0x706C6179, 0, *body);   // 'play'
        if (*kind == 0x2B6D676D)   // '+mgm'
            LobbyApiUpdate_inl1(ref, ev, 4, 0x67616D65, 0, *body);   // 'game'
        if (*kind == 0x2B6D7367) {   // '+msg': chat, broadcast (F 4) or private (F 0x10000)
            ev->type = 1;
            ev->kind = 0x63686174;   // 'chat'
            ev->id = 0;
            ev->code = 0;
            ev->data = *body;
            flags = TagFieldGetFlags(TagFieldFind(*body, D_004E20E0), 0);
            ev->code = flags;
            if (flags & 4)
                ev->kind = 0x63617374;   // 'cast'
            if (ev->code & 0x10000)
                ev->kind = 0x70726976;   // 'priv'
            _LobbyApiGlobalCallback(ref, ev);
        }
        if (*kind == 0x2B77686F) {   // '+who': the own record, its rules; the room it is in
            LobbyApiExtractUserRecord(ref->self, *body);
            TagFieldGetStructure(TagFieldFind(*body, D_004E20E8), (unsigned char *)ref->rules, 0x2C, D_004E20F0);
            id = TagFieldGetNumber(TagFieldFind(*body, D_004E20F8), 0);
            cnt = TagFieldGetNumber(TagFieldFind(*body, D_004E2100), 0);
            LobbyApiUpdate_inl1(ref, ev, 4, 0x75736572, 0, *body);   // 'user'
            if (id != ref->room) {
                TagFieldGetString(TagFieldFind(*body, D_004E2108), roomname, 0x24, D_004E1FF8);
                flags = TagFieldGetFlags(TagFieldFind(*body, D_004E2110), 0);
                _LobbyApiProcessRoomChange(ref, id, roomname, cnt, flags);
            }
        }
        if (*kind == 0x2B726F6D && ref->lists[0].hash) {   // '+rom': a room (no N: gone)
            id = TagFieldGetNumber(TagFieldFind(*body, D_004E1FD0), -1);
            if (id >= 0) {
                l = &ref->lists[0];
                if (TagFieldFind(*body, D_004E2008)) {
                    void **slot;
                    unsigned char *old;
                    rec = (unsigned char *)LobbyAlloc(0x10C);
                    memset(rec, 0, 0x10C);
                    *(int *)rec = id;
                    TagFieldGetString(TagFieldFind(*body, D_004E2008), (char *)(rec + 0x1C), 0x24, D_004E1FF8);
                    TagFieldGetString(TagFieldFind(*body, D_004E2118), (char *)(rec + 0x40), 0x10, D_004E1FF8);
                    TagFieldGetString(TagFieldFind(*body, D_004E2010), (char *)(rec + 0x50), 0x84, D_004E1FF8);
                    *(int *)(rec + 8) = TagFieldGetFlags(TagFieldFind(*body, D_004E20E0), -1);
                    *(unsigned int *)(rec + 0xDC) = TagFieldGetAddress(TagFieldFind(*body, D_004E2120), 0);
                    *(int *)(rec + 0x10) = TagFieldGetNumber(TagFieldFind(*body, D_004E1FD8), 0);
                    *(int *)(rec + 0xC) = TagFieldGetNumber(TagFieldFind(*body, D_004E2128), 0);
                    sprintf((char *)(rec + 0x14), D_004E1FB0, *(int *)(rec + 0x10));
                    strcpy((char *)(rec + 0x18), (*(int *)(rec + 8) & 0x10000) ? D_004E2130 : D_004E2138);
                    TagFieldGetStructure(TagFieldFind(*body, D_004E20E8), rec + 0xE0, 0x2C, D_004E20F0);
                    rec[0xD4] = 0;
                    n = TagFieldGetNumber(TagFieldFind(*body, D_004E2018), -1);
                    if (n == 0)
                        *(int *)(rec + 0xD4) = *(int *)D_004E2140;
                    else if (n > 0)
                        sprintf((char *)(rec + 0xD4), D_004E2148, n);
                    slot = (void **)HashNumFind(l->hash, *(int *)rec);
                    if (slot) {
                        old = (unsigned char *)DispListGet(l->list, slot);
                        if (old && (signed char)old[0xD4] >= 0x30 && (signed char)old[0xD4] < 0x3A)
                            strcpy((char *)(rec + 0xD4), (char *)(old + 0xD4));   // the ping measured stays
                        func_0033C890(old);
                        DispListSet(l->list, slot, rec);
                    } else {
                        slot = DispListAdd(l->list, rec);
                        HashNumAdd(l->hash, *(int *)rec, slot);
                    }
                } else {
                    LobbyApiUpdate_inl4(l, id);
                }
            }
        }
        if (*kind == 0x2B706F70 && ref->lists[0].hash) {   // '+pop': "room:count,..." populations but the own room's
            TagFieldGetString(TagFieldFind(*body, D_004E2150), pops, 0x200, D_004E1FF8);
            if (pops[0]) {
                p = (unsigned char *)pops;
                for (;;) {
                    id = 0;
                    while ((unsigned int)(*p - 0x30) < 10) {
                        id = id * 10 + (*p & 0xF);
                        p++;
                    }
                    if (id == 0)
                        break;
                    if (*p)
                        p++;
                    cnt = 0;
                    while ((unsigned int)(*p - 0x30) < 10) {
                        cnt = cnt * 10 + (*p & 0xF);
                        p++;
                    }
                    if (*p)
                        p++;
                    if (id != ref->room)
                        _LobbyApiPopul(ref, id, cnt);
                    if (*p == 0)
                        break;
                }
            }
        }
        if (*kind == 0x2B757372 && ref->lists[1].hash) {   // '+usr': a user of the room (no N: gone)
            id = TagFieldGetNumber(TagFieldFind(*body, D_004E1FD0), -1);
            if (id >= 0) {
                l = &ref->lists[1];
                if (TagFieldFind(*body, D_004E2008)) {
                    void **slot;
                    rec = (unsigned char *)LobbyAlloc(0x1B0);
                    memset(rec, 0, 0x1B0);
                    LobbyApiExtractUserRecord(rec, *body);
                    slot = (void **)HashNumFind(l->hash, *(int *)rec);
                    if (slot) {
                        unsigned char *old = (unsigned char *)DispListGet(l->list, slot);
                        memcpy(old, rec, 0x1B0);
                        DispListSet(l->list, slot, old);
                        func_0033C890(rec);
                        rec = old;
                    } else {
                        slot = DispListAdd(l->list, rec);
                        HashNumAdd(l->hash, *(int *)rec, slot);
                    }
                    if (*(int *)(rec + 4) & 0x200000)   // the own one
                        memcpy(ref->self, rec, 0x1B0);
                } else {
                    LobbyApiUpdate_inl4(l, id);
                }
                _LobbyApiPopul(ref, ref->room, TagFieldGetNumber(TagFieldFind(*body, D_004E1FD8), 0));
            }
        }
        if (*kind == 0x2B757373) {   // '+uss': a user set into list 10 by name
            rec = (unsigned char *)LobbyAlloc(0xBC);
            _LobbyApiExtractUserSet(rec, *body);
            if (ref->lists[10].hash)
                LobbyApiUpdate_inl5(&ref->lists[10], (char *)(rec + 0x24), rec, 0xBC);
        }
        if (*kind == 0x2B757374) {   // '+ust': one of the four own user sets
            id = TagFieldGetNumber(TagFieldFind(*body, D_004E1FD0), 0);
            if (TagFieldFind(*body, D_004E2008)) {
                k = -1;
                for (i = 0; i < 4; i++) {
                    n = *(int *)ref->sets[i];
                    if (n == 0)
                        k = i;
                    if (n == id) {
                        k = i;
                        break;
                    }
                }
                if (k != -1)
                    _LobbyApiExtractUserSet(ref->sets[k], *body);
            } else {
                for (i = 0; i < 4; i++) {
                    if (*(int *)ref->sets[i] == id) {
                        memset(ref->sets[i], 0, 0xBC);
                        break;
                    }
                }
            }
            LobbyApiUpdate_inl1(ref, ev, 4, 0x75736574, 0, *body);   // 'uset'
        }
        if (*kind == 0x2B75736D) {   // '+usm': a member of user set S (lists 11-14)
            n = TagFieldGetNumber(TagFieldFind(*body, D_004E2000), -1);
            if (n >= 0 && (unsigned int)n < 4 && ref->lists[n + 11].hash) {
                l = &ref->lists[n + 11];
                id = TagFieldGetNumber(TagFieldFind(*body, D_004E1FD0), 0);
                if (TagFieldFind(*body, D_004E2008)) {
                    rec = (unsigned char *)LobbyAlloc(0x1C);
                    memset(rec, 0, 0x1C);
                    *(int *)rec = id;
                    TagFieldGetString(TagFieldFind(*body, D_004E2008), (char *)(rec + 4), 0x10, D_004E1FF8);
                    *(int *)(rec + 0x14) = TagFieldGetFlags(TagFieldFind(*body, D_004E20E0), 0);
                    *(int *)(rec + 0x18) = TagFieldGetNumber(TagFieldFind(*body, D_004E2158), 0);
                    LobbyApiUpdate_inl3(l, *(int *)rec, rec, 0x1C);
                } else {
                    LobbyApiUpdate_inl4(l, id);
                }
            }
        }
        if (*kind == 0x2B726E6B && ref->lists[2].hash) {   // '+rnk': a rank (D -2: all gone; a score <= 0: this one)
            l = &ref->lists[2];
            if (TagFieldGetNumber(TagFieldFind(*body, D_004E2010), 0) == -2) {
                LobbyApiUpdate_inl2(l);
            } else {
                void **slot;
                rec = (unsigned char *)LobbyAlloc(0xA0);
                *(int *)(rec + 4) = 0;
                *(int *)(rec + 8) = 0;
                *(int *)rec = TagFieldGetNumber(TagFieldFind(*body, D_004E2120), 0);
                TagFieldGetString(TagFieldFind(*body, D_004E2008), (char *)(rec + 0xC), 0x10, D_004E1FF8);
                TagFieldGetString(TagFieldFind(*body, D_004E2000), (char *)(rec + 0x1C), 0x84, D_004E1FF8);
                slot = (void **)HashStrFind(l->hash, (char *)(rec + 0xC));
                if (!slot) {
                    if (*(int *)rec > 0) {
                        slot = DispListAdd(l->list, rec);
                        HashStrAdd(l->hash, (char *)(rec + 0xC), slot);
                    } else {
                        func_0033C890(rec);
                    }
                } else {
                    if (*(int *)rec > 0) {
                        unsigned char *old = (unsigned char *)DispListGet(l->list, slot);
                        memcpy(old, rec, 0xA0);
                        DispListSet(l->list, slot, old);
                    } else {
                        func_0033C890(DispListDel(l->list, (void **)HashStrDel(l->hash, (char *)(rec + 0xC))));
                    }
                    func_0033C890(rec);
                }
            }
        }
        if (*kind == 0x2B736E70) {   // '+snp': a snapshot row into the channel's list (6-9)
            k = ref->snap_10FC;
            if (k >= 6 && k < 10 && ref->lists[k].hash) {
                rec = (unsigned char *)LobbyAlloc(0xA0);
                *(int *)(rec + 4) = TagFieldGetNumber(TagFieldFind(*body, D_004E2160), 0);
                *(int *)(rec + 8) = 0;
                *(int *)rec = TagFieldGetNumber(TagFieldFind(*body, D_004E2018), 0);
                if (TagFieldGetNumber(TagFieldFind(*body, D_004E1FF0), 0))
                    *(int *)(rec + 8) = *(int *)(rec + 8) | 4;
                TagFieldGetString(TagFieldFind(*body, D_004E2008), (char *)(rec + 0xC), 0x10, D_004E1FF8);
                TagFieldGetString(TagFieldFind(*body, D_004E2000), (char *)(rec + 0x1C), 0x84, D_004E1FF8);
                if (LobbyNameCmp((char *)(rec + 0xC), (char *)(ref->self + 8)) == 0)
                    *(int *)(rec + 8) = *(int *)(rec + 8) | 1;
                LobbyApiUpdate_inl5(&ref->lists[ref->snap_10FC], (char *)(rec + 0xC), rec, 0xA0);
            }
        }
        if (*kind == 0x2B61676D && ref->lists[5].hash) {   // '+agm': a game of the room by IDENT (list 5)
            id = TagFieldGetNumber(TagFieldFind(*body, D_004E2060), -1);
            if (id >= 0) {
                if (TagFieldFind(*body, D_004E1FB8)) {
                    rec = (unsigned char *)LobbyAlloc(0x4E0);
                    memset(rec, 0, 0x4E0);
                    LobbyApiExtractPlayRecord(rec, *body);
                    LobbyApiUpdate_inl3(&ref->lists[5], id, rec, 0x4E0);
                } else {
                    LobbyApiUpdate_inl4(&ref->lists[5], id);
                }
            }
        }
        if (*kind == 0x2B67616D && ref->lists[4].hash) {   // '+gam': a game by its record's id (list 4)
            if (TagFieldFind(*body, D_004E1FB8)) {
                rec = (unsigned char *)LobbyAlloc(0x4E0);
                memset(rec, 0, 0x4E0);
                LobbyApiExtractPlayRecord(rec, *body);
                LobbyApiUpdate_inl3(&ref->lists[4], *(int *)rec, rec, 0x4E0);
            } else {
                LobbyApiUpdate_inl4(&ref->lists[4], TagFieldGetNumber(TagFieldFind(*body, D_004E2060), -1));
            }
        }
        if (*kind == 0x2B737374) {   // '+sst': the server's counts
            ref->serv[1] = 1;
            ref->serv[2] = TagFieldGetNumber(TagFieldFind(*body, D_004E2168), ref->serv[2]);
            ref->serv[3] = TagFieldGetNumber(TagFieldFind(*body, D_004E2170), ref->serv[3]);
            ref->serv[4] = TagFieldGetNumber(TagFieldFind(*body, D_004E2178), ref->serv[4]);
            ref->serv[5] = TagFieldGetNumber(TagFieldFind(*body, D_004E2180), ref->serv[5]);
            ref->serv[6] = TagFieldGetNumber(TagFieldFind(*body, D_004E2188), ref->serv[6]);
            ref->serv[7] = TagFieldGetNumber(TagFieldFind(*body, D_004E2190), ref->serv[7]);
            LobbyApiUpdate_inl1(ref, ev, 4, 0x73746174, 0, *body);   // 'stat'
        }
        if ((*kind == 0x6D6F7665 || *kind == 0x726F6F6D) && *code == 0) {   // 'move' 'room' done
            id = TagFieldGetNumber(TagFieldFind(*body, D_004E2198), -1);
            if (id >= 0)
                _LobbyApiPopul(ref, id, TagFieldGetNumber(TagFieldFind(*body, D_004E21A0), 0));
            id = TagFieldGetNumber(TagFieldFind(*body, D_004E2060), 0);
            cnt = TagFieldGetNumber(TagFieldFind(*body, D_004E21A8), 0);
            if (id != ref->room) {
                TagFieldGetString(TagFieldFind(*body, D_004E1FB8), roomname, 0x24, D_004E1FF8);
                flags = TagFieldGetFlags(TagFieldFind(*body, D_004E21B0), 0);
                _LobbyApiProcessRoomChange(ref, id, roomname, cnt, flags);
            }
        }
        if (*kind == 0x2B627564)   // '+bud'
            LobbyApiUpdate_inl1(ref, ev, 4, 0x62756464, *code, *body);   // 'budd'
        if ((*kind >> 24) == 0x24)   // '$...': the game's own kinds, as they came
            LobbyApiUpdate_inl1(ref, ev, 4, *kind, *code, *body);
        ProtoAriesRecv(ref->aries, 0, 0, 0, 0);
    }
    _LobbyApiUpdateDispLists(ref);
    if (ref->icmp_next && !(now < ref->icmp_next)) {
        _LobbyApiPingServer(ref);
        ref->icmp_next = now + 30000;
    }
    LobbyApiUpdate_inl1(ref, ev, 5, 0, 0, 0);
}
