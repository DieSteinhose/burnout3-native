// EA DirtySock BuddyApi, its helpers and message handlers (retail 0x4126E8-0x414420): the product table, the debug
// trace of a frame, the presence and chat receive, the presence send, the connection state, the callback slots, the
// roster / presence / chat / invite / search handlers and BuddyApiDisconnect. Written from the retail asm (decomp
// assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the asm. Checked against retail
// in tests/test_ea.cpp.
//
// BuddyApi's state (BuddyApiCreate's block, 0xA70+ bytes) is reached at retail's offsets [C each use]:
//   +0x00 alloc, +0x04 free, +0x08 an object with a destroy function at +0x0C (a pending name lookup [L]),
//   +0x0C the Aries session, +0x10 the connection state (index into D_004A5B80's names), +0x1C the callback serial,
//   +0x20 names with a '.' accepted, +0xA8 the random seed's text, +0x128 the own resource, +0x1A8, +0x1B0 the product
//   key (a word), +0x1D4 the product text, +0x2D4 the status text, +0x3D4 the extra text, +0x454 the presence record,
//   +0x4D8 / +0x4DC the presence settings, +0x524 the product list's count and +0x528 the list (shorts), +0x6B0 the
//   LRSC text, +0x8C4 the Hasher (name -> slot), +0x8C8 the DispList (the buddy entries), +0x8CC.. the callbacks,
//   +0x8F0 the game invite's name, +0x904 nine callback slots of 0x14 bytes, +0x9B8 / +0x9BC the debug output and its
//   argument, +0x9C4 twenty searched-user slots of 0x27 bytes.
// A buddy entry is 0x108 bytes: the name +0x00, the product text +0x21 (0x14), the presence text +0x35 (0x50), the title
// +0x85 (0x29), the extra text +0xAE (0x40), the EX number +0xF0, the product's two characters +0xF4 / +0xF5, the show
// state +0xF7, the flags +0xF8, its HLB side +0x100.
#include "ea/dirtysock.h"

extern char D_004D05C8[];   // "%s%c%c%c%c/%c%c%c%c\n"
extern char D_004D05E0[];   // " [null data]\n"
extern char D_004D0600[];   // " [long data]\n"
extern char D_004D0638[];   // "STATE TX, ticks %d,  Old State, %s NEW State :%s \n"
extern char D_004D0670[];   // "PRES: buddy=%s, show=%d, prod=%s, pres=%s, lang=%s, exFlags=%d\n"
extern char D_004E2420[];   // ""
extern char D_004E2430[];   // "Y"
extern char D_004E2448[];   // "%s\n"
extern char D_004E2450[];   // "ATTR"
extern char D_004E2458[];   // "send: "
extern char D_004E2460[];   // "USER"
extern char D_004E2468[];   // "DOMN"
extern char D_004E2470[];   // "RSRC"
extern char D_004E2478[];   // "TIME"
extern char D_004E2480[];   // "SHOW"
extern char D_004E2488[];   // "CHNG"
extern char D_004E2490[];   // "TITL"
extern char D_004D0620[];   // "Server Missing Title"
extern char D_004E2498[];   // "PROD"
extern char D_004E24A0[];   // "EXTR"
extern char D_004E24A8[];   // "STAT"
extern char D_004E24B0[];   // "EX"
extern char D_004E24B8[];   // "P"
extern char D_004E24C0[];   // "ID"
extern char D_004E24C8[];   // "BODY"
extern char D_004E24D0[];   // "SUBJ"
extern char D_004E24D8[];   // "LRSC"
extern char D_004E24E0[];   // "ANSW"
extern char D_004E24E8[];   // "PRES"
extern char D_004E24F0[];   // "TYPE"
extern char D_004E24F8[];   // "HOST"
extern char D_004E2500[];   // "Z"
extern char D_004D0610[];   // "$%c%c%c%c"
extern char D_004E2508[];   // "VERS"
extern char D_004E2510[];   // "LKEY"
extern char D_004E2518[];   // "LIST"
extern char D_004E2520[];   // "PEND"
extern char D_004E2528[];   // "I"
extern char D_004E2530[];   // "SESS"
extern char D_004E2538[];   // "MAXR"
extern char D_004E2540[];   // "ADDR"
extern char D_004E2548[];   // "ENAB"
extern char D_004E2550[];   // "T"
extern char D_004E2558[];   // "F"
extern char D_004E2418[];   // "B"
extern char D_004E23D8[];   // "PASS"
extern char D_004D06B0[];   // "Reconnecting, timer is %d  \n"
extern char D_004D06D0[];   // "connecting to %s:%d\n"
extern char D_004D06E8[];   // "Reconnect timer expired --will connect now ..\n"
extern char D_004D0718[];   // "Transaction eCB: %d timed out...\n"
extern char D_004D0740[];   // "Got Disconnect while connected, will req reconnect ...\n"
extern char D_004D0778[];   // "netw  or bsod error on Auth --will req Reconnect ..\n"
extern char D_004E2560[];   // "recv: "
extern char D_004E2568[];   // "DUPL"
extern char D_004E2570[];   // "SIZE"
extern char D_004E2578[];   // "FUSR"
extern char *_MapResponseToAnswer[];   // 0x004A5B48: Y N "" B R z
extern char *_BuddyApi_Status[];   // 0x004A5B30: DISC CHAT AWAY XA DND PASS
extern char *D_004A5B80[];         // the connection states' names (idle, ...)
extern unsigned int _Buddy_CBType[];   // 0x004A5B20: 'addu' 'delu' 'send' 'user'
extern unsigned char _BuddyApi_Products[];   // 0x004A5B70: {word key, short value, text} entries, a zero key ends them

#define BW(a, o) (*(int *)((unsigned char *)(a) + (o)))
#define BU(a, o) (*(unsigned int *)((unsigned char *)(a) + (o)))
#define BB(a, o) (*(unsigned char *)((unsigned char *)(a) + (o)))
#define BS(a, o) (*(short *)((unsigned char *)(a) + (o)))
#define BP(a, o) ((char *)((unsigned char *)(a) + (o)))
#define BHASH(a) (*(Hasher **)((a) + 0x8C4))
#define BLIST(a) (*(DispList **)((a) + 0x8C8))
#define BFLAGS(e) (*(int *)((e) + 0xF8))

typedef void *(*BuddyAllocFn)(int);
typedef void (*BuddyFreeFn)(void *);
struct BuddyDbg {                 // at +0x9B8
    void *arg;                    // +0x9B8
    void (*fn)(void *, char *);   // +0x9BC
};
struct BuddyFns {                 // at +0x00
    BuddyAllocFn alloc;
    BuddyFreeFn release;
};
struct BuddyCbs {                 // at +0x8CC
    void *ev_arg;                 // +0x8CC
    BuddyEvFn ev_fn;              // +0x8D0
    void *list_arg;               // +0x8D4
    BuddyEvFn list_fn;            // +0x8D8
    int rost_left;                // +0x8DC buddies still to come in the roster (RGET's SIZE)
    void *conn_arg;               // +0x8E0
    BuddyEvFn conn_fn;            // +0x8E4
    BuddyBudFn bud_fn;            // +0x8E8
    void *bud_arg;                // +0x8EC
};
struct BuddySlot {                // 0x14 bytes at +0x904
    unsigned int type;            // +0x00
    int id;                       // +0x04
    unsigned int deadline;        // +0x08
    void *arg;                    // +0x0C
    BuddyEvFn fn;                 // +0x10
};
#define BFN(a) ((BuddyFns *)(a))
#define BOBJ(a) (*(SocketLookup **)((a) + 0x08))
#define BDBG(a) ((BuddyDbg *)((a) + 0x9B8))
#define BCB(a) ((BuddyCbs *)((a) + 0x8CC))
#define BSLOT(a, i) ((BuddySlot *)((a) + 0x904 + 0x14 * (i)))

// The debug printf (varargs: retail code): vsprintf into a 0x1000-byte local and the debug output (+0x9BC, its argument
// +0x9B8) called with it.
extern "C" void func_00412798(unsigned char *a, char *fmt, ...);

// The product table's entry for key whose value is one of the n shorts of list: its text copied to out (outlen), the value
// returned; 0 when none. [C: the table is empty in the image]
// 0x004126E8
extern "C" int _BuddyApiProd(unsigned char *a, unsigned int key, short *list, int n, char *out, int outlen)
{
    B3_RETAIL_FRAME(0x20);
    unsigned char *e = _BuddyApi_Products;
    int i;
    if (BU(e, 0) == 0)
        return 0;
    for (; BU(e, 0) != 0; e += 0xC) {
        if (BU(e, 0) != key)
            continue;
        for (i = 0; i < n; i++) {
            if (list[i] == BS(e, 4)) {
                TagFieldDupl(out, outlen, *(char **)(e + 8));
                return BS(e, 4);
            }
        }
    }
    return 0;
}

// The trace of a frame: "<prefix><code, 4 characters>/<result, 4 characters>\n" and then the text (null, long or as it
// is). A code of -1 shows as "****", its result -1 as "conn" and 0xFEFEFEFE as "disc" (else "----"); a result of 0 shows
// as "----". [C: the text's length counts the leading tab, newline, CR and printable bytes; the "binary data" line is not
// reachable: its test is a constant]
// 0x00412808
extern "C" void func_00412808(unsigned char *a, char *prefix, HLBEvent *ev)
{
    B3_RETAIL_FRAME(0x50);
    int res = ev->result;
    char *text = ev->text;
    int code = ev->code4;
    int n = 0;
    signed char *p;
    int c;
    if (res == 0)
        res = 0x2D2D2D2D;
    if (code == -1) {
        code = 0x2A2A2A2A;
        if (res == -1)
            res = 0x636F6E6E;
        else if (res == (int)0xFEFEFEFE)
            res = 0x64697363;
        else
            res = 0x2D2D2D2D;
    }
    func_00412798(a, D_004D05C8, prefix, code >> 24, code >> 16, code >> 8, code, res >> 24, res >> 16, res >> 8, res);
    p = (signed char *)text;
    c = *p;
    if (c != 0 && c < 0x7F) {
        for (;;) {
            c = *p;
            if (c < 0x20) {
                if ((unsigned int)((unsigned char)c - 9) >= 2 && c != 0xD)
                    break;
            }
            p++;
            c = *p;
            n++;
            if (c == 0)
                break;
            if (!(c < 0x7F))
                break;
        }
    }
    if (n == 0) {
        func_00412798(a, D_004D05E0);
        return;
    }
    if (n >= 0x201) {
        func_00412798(a, D_004D0600);
        return;
    }
    func_00412798(a, D_004E2448, text);
}

// The flags an ATTR field gives: bits 19 and 18 as they are, bit 20 as bit 24.
// 0x004129A0
extern "C" int _BuddyApiFlagsFromAttr(unsigned char *a, HLBEvent *ev)
{
    B3_RETAIL_FRAME(0x30);
    HLBEvent *e = B3_FRAME_LOCAL(HLBEvent, 0);   // [C sp+0x00]
    int v, r;
    *e = *ev;
    v = TagFieldGetFlags(TagFieldFind(e->text, D_004E2450), 0);
    r = (v & 0x80000) | (v & 0x40000);
    if (v & 0x100000)
        r |= 0x1000000;
    return r;
}

// A record sent: ProtoAriesSend with the text (its NUL ends it); the debug trace "send: " of it when there is a debug output.
// 0x00412A30
extern "C" void _BuddyApiTransact(unsigned char *a, int kind, char *text)
{
    B3_RETAIL_FRAME(0x60);
    HLBEvent *e = B3_FRAME_LOCAL(HLBEvent, 0);   // [C sp+0x00]
    ProtoAriesSend(*(ProtoAriesRef **)(a + 0x0C), kind, 0, text, -1);
    if (BDBG(a)->fn != 0) {
        e->code4 = kind;
        e->text = text;
        e->result = 0;
        e->kind = 0;
        func_00412808(a, D_004E2458, e);
    }
}

// The buddy table's two containers made when missing: a Hasher (1000, 2000) and a DispList (100, 100).
// 0x00412AA8
extern "C" void func_00412AA8(unsigned char *a)
{
    B3_RETAIL_FRAME(0x20);
    if (BHASH(a) == 0)
        BHASH(a) = HasherCreate(1000, 2000);
    if (BLIST(a) == 0)
        BLIST(a) = DispListCreate(100, 100, 0);
}

// The random seed: the 16-bit value of the binary text "$" + the four characters at +0xB4 when the seed text at +0xA8
// and its last character are set, else the low 16 bits of the IRX's clock.
// 0x00412B08
extern "C" unsigned int _BuddyApiExtractRandomSeed(unsigned char *a)
{
    B3_RETAIL_FRAME(0x70);
    unsigned char *bin = B3_FRAME_LOCAL(unsigned char, 0x00);   // [C sp+0x00: 0x11 bytes]
    char *tmp = B3_FRAME_LOCAL(char, 0x20);                     // [C sp+0x20]
    memset(bin, 0, 0x11);
    if (BB(a, 0xA8) != 0 && BB(a, 0xB7) != 0) {
        sprintf(tmp, D_004D0610, (char)BB(a, 0xB4), (char)BB(a, 0xB5), (char)BB(a, 0xB6), (char)BB(a, 0xB7));
        TagFieldGetBinary(tmp, (char *)bin, 0x11);
        return *(unsigned short *)bin;
    }
    return func_00403720() & 0xFFFF;
}

// A user name cut at the first '@', then '/', then '.'.
// 0x00412BA8
extern "C" void _BuddyApiTruncUsername(char *name)
{
    B3_RETAIL_FRAME(0x20);
    char *p = strchr(name, 0x40);
    if (p)
        *p = 0;
    p = strchr(name, 0x2F);
    if (p)
        *p = 0;
    p = strchr(name, 0x2E);
    if (p)
        *p = 0;
}

// A resource text "name/rest": up to 0xFE bytes copied, cut at the '/', the part before it to out1 (n1 bytes) and, when
// there was a '/', the text from it (empty: the '/' is the NUL now [C: p + 1 was meant]) to out2 (n2 bytes); out2's first
// byte is cleared when there was none.
// 0x00412C00
extern "C" void _BuddyApiParseResource(char *src, int n1, char *out1, int n2, char *out2)
{
    B3_RETAIL_FRAME(0x160);
    char *buf = B3_FRAME_LOCAL(char, 0x00);   // [C sp+0x00]
    char *p;
    strncpy(buf, src, 0xFE);
    p = strchr(buf, 0x2F);
    if (p == 0) {
        strncpy(out1, buf, n1);
        *out2 = 0;
        return;
    }
    *p = 0;
    strncpy(out1, buf, n1);
    strncpy(out2, p, n2);
}

// A chat frame: the sender's "name@domain/resource" split into the USER, DOMN and RSRC fields (the name cut at its first
// '.'), the event's text pointed at the rewritten record, its time (+0xC) read from TIME, kind 'chat', and the event
// callback (+0x8D0, argument +0x8CC) called. [C: no test of the callback]
// 0x00412CB0
extern "C" void _BuddyApiRecv(unsigned char *a, HLBEvent *ev)
{
    B3_RETAIL_FRAME(0xA90);
    char *rec = B3_FRAME_LOCAL(char, 0x000);    // [C sp+0x000: 0x800 bytes]
    char *user = B3_FRAME_LOCAL(char, 0x800);   // [C sp+0x800: 0x100]
    char *name = B3_FRAME_LOCAL(char, 0x900);   // [C sp+0x900]
    char *at, *sl, *dom;
    TagFieldDupl(rec, 0x800, ev->text);
    TagFieldGetString(TagFieldFind(rec, D_004E2460), user, 0x100, D_004E2420);
    TagFieldDelete(rec, D_004E2460);
    at = strchr(user, 0x40);
    if (at) {
        *at = 0;
        strcpy(name, user);
        sl = strchr(name, 0x2E);
        if (sl)
            *sl = 0;
        TagFieldSetString(rec, 0x800, D_004E2460, name);
        dom = at + 1;
        sl = strchr(dom, 0x2F);
        if (sl)
            *sl = 0;
        TagFieldSetString(rec, 0x800, D_004E2468, dom);
        if (sl)
            TagFieldSetString(rec, 0x800, D_004E2470, sl + 1);
    } else {
        TagFieldSetString(rec, 0x800, D_004E2460, user);
    }
    ev->text = rec;
    ev->pad_0C = TagFieldGetNumber(TagFieldFind(rec, D_004E2478), 0);
    ev->kind = 0x63686174;
    BCB(a)->ev_fn(a, ev, BCB(a)->ev_arg);
}

// A presence frame for the buddy e: its show state (SHOW against the six names; else 0), product (PROD, with EXTR as the
// extra text and flag 13), title, status text (STAT, with EX its number), flag 12 from ATTR bit 10, the presence text
// (PROD's value) and the product and language characters from the product table; returns 1 when CHNG is 0.
// 0x00412E68
extern "C" int _BuddyApiPresRecv(unsigned char *a, HLBEvent *ev, unsigned char *e)
{
    B3_RETAIL_FRAME(0x200);
    char *buf10 = B3_FRAME_LOCAL(char, 0x10);      // [C sp+0x10: the status text, 0x100 bytes]
    char *buf110 = B3_FRAME_LOCAL(char, 0x110);    // [C sp+0x110: the show text, 0x40 bytes]
    char *key = B3_FRAME_LOCAL(char, 0x00);        // [C sp+0x00: a two-character field name]
    short *sk = B3_FRAME_LOCAL(short, 0x150);      // [C sp+0x150]
    int fresh, i, n, tok, f;
    char *prod, *found;
    BB(e, 0xF7) = 0;
    BB(e, 0xF4) = 0;
    BB(e, 0x35) = 0;
    BB(e, 0x21) = 0;
    TagFieldGetString(TagFieldFind(ev->text, D_004E2480), buf110, 0x40, D_004E2420);
    for (i = 0; i < 6; i++) {
        if (strcmp(_BuddyApi_Status[i], buf110) == 0) {
            BB(e, 0xF7) = (unsigned char)i;
            break;
        }
    }
    fresh = TagFieldGetNumber(TagFieldFind(ev->text, D_004E2488), 0) == 0;
    TagFieldGetString(TagFieldFind(ev->text, D_004E2490), BP(e, 0x85), 0x29, D_004D0620);
    prod = TagFieldFind(ev->text, D_004E2498);
    if (prod) {
        BFLAGS(e) |= 0x2000;
        TagFieldGetString(TagFieldFind(ev->text, D_004E24A0), BP(e, 0xAE), 0x40, D_004E2420);
    } else {
        BB(e, 0xAE) = 0;
        BFLAGS(e) &= 0xFFFFDFFF;
    }
    TagFieldGetString(TagFieldFind(ev->text, D_004E24A8), buf10, 0x100, D_004E2420);
    BW(e, 0xF0) = TagFieldGetNumber(TagFieldFind(buf10, D_004E24B0), 0);
    BFLAGS(e) &= 0xFFFFEFFF;
    f = TagFieldGetFlags(TagFieldFind(ev->text, D_004E2450), 0);
    if (f & 0x400)
        BFLAGS(e) |= 0x1000;
    TagFieldGetString(prod, BP(e, 0x35), 0x50, D_004E2420);
    if (BB(e, 0x35) != 0) {
        _BuddyApiProd(a, BU(a, 0x1B0), (short *)(a + 0x528), 1, BP(e, 0x21), 0x14);
        BB(e, 0xF4) = (unsigned char)(*(unsigned short *)(a + 0x528) >> 8);
        BB(e, 0xF5) = (unsigned char)*(short *)(a + 0x528);
        BB(e, 0xF6) = 0;
        TagFieldGetString(prod, BP(e, 0x35), 0x50, D_004E2420);
        return fresh;
    }
    tok = TagFieldGetToken(TagFieldFind(buf10, D_004E24B8), 0);
    found = 0;
    n = BW(a, 0x524);
    for (i = 0; i < n; i++) {
        unsigned short v = *(unsigned short *)(a + 0x528 + 2 * i);
        key[2] = 0;
        key[0] = (char)(v >> 8);
        key[1] = (char)v;
        found = TagFieldFind(buf10, key);
        if (found)
            break;
    }
    if (found) {
        unsigned char k0, k1;
        TagFieldGetString(found, BP(e, 0x35), 0x50, D_004E2420);
        k1 = (unsigned char)key[1];
        k0 = (unsigned char)key[0];
        BB(e, 0xF5) = k1;
        BB(e, 0xF4) = k0;
        BB(e, 0xF6) = 0;
        *sk = (short)(((unsigned int)k0 << 8) | k1);
        _BuddyApiProd(a, (unsigned int)tok, sk, 1, BP(e, 0x21), 0x14);
    }
    if (BB(e, 0xF4) == 0) {
        int r = _BuddyApiProd(a, (unsigned int)tok, (short *)(a + 0x528), BW(a, 0x524), BP(e, 0x21), 0x14);
        BB(e, 0xF6) = 0;
        *sk = (short)r;
        BB(e, 0xF4) = (unsigned char)((r << 16) >> 24);
        BB(e, 0xF5) = (unsigned char)((r << 16) >> 16);
    }
    return fresh;
}

// The presence sent: the status text (+0x2D4) with the EX number (+0x4D8) and the product token (+0x1B0), a record from
// the presence record (+0x454) with STAT, PROD and EXTR from the texts that are set, sent as 'PSET'; +0x4DC cleared.
// 0x00413228
extern "C" void _BuddyApiPresSend(unsigned char *a)
{
    B3_RETAIL_FRAME(0x230);
    char *rec = B3_FRAME_LOCAL(char, 0x00);   // [C sp+0x00: 0x200 bytes]
    char *stat = BP(a, 0x2D4);
    TagFieldSetNumber(stat, 0x100, D_004E24B0, BW(a, 0x4D8));
    if (BW(a, 0x1B0) != 0)
        TagFieldSetToken(stat, 0x100, D_004E24B8, BW(a, 0x1B0));
    TagFieldDupl(rec, 0x200, BP(a, 0x454));
    if (*(signed char *)stat != 0)
        TagFieldSetString(rec, 0x200, D_004E24A8, stat);
    if (*(signed char *)BP(a, 0x1D4) != 0)
        TagFieldSetString(rec, 0x200, D_004E2498, BP(a, 0x1D4));
    if (*(signed char *)BP(a, 0x3D4) != 0)
        TagFieldSetString(rec, 0x200, D_004E24A0, BP(a, 0x3D4));
    _BuddyApiTransact(a, 0x50534554, rec);
    BW(a, 0x4DC) = 0;
}

// 0x00413310
extern "C" int func_00413310(void)
{
    return 0;
}

// The connection state set (the debug line "STATE TX" with the clock and both names): when it changes, the state is
// stored and, unless it is 7, the connect callback (+0x8E4, argument +0x8E0) hears 'conn' with the new state.
// 0x00413318
extern "C" void func_00413318(unsigned char *a, int state)
{
    B3_RETAIL_FRAME(0x80);
    HLBEvent *e = B3_FRAME_LOCAL(HLBEvent, 0);   // [C sp+0x00]
    char *newname = D_004A5B80[state];
    char *oldname = D_004A5B80[BW(a, 0x10)];
    func_00412798(a, D_004D0638, func_00403720(), oldname, newname);
    if (BW(a, 0x10) == state)
        return;
    BW(a, 0x10) = state;
    if (BCB(a)->conn_fn == 0)
        return;
    if (state == 7)
        return;
    e->kind = 0x636F6E6E;
    e->code4 = state;
    e->result = 0;
    e->text = 0;
    BCB(a)->conn_fn(a, e, BCB(a)->conn_arg);
}

// Callback slot idx given its function and argument, a new serial (+0x1C) and a deadline timeout seconds from now (none
// for 0 or less). The serial.
// 0x004133F0
extern "C" int _BuddyApiSetCallback(unsigned char *a, int idx, BuddyEvFn fn, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x60);
    unsigned int deadline = 0;
    BuddySlot *s;
    if (timeout > 0)
        deadline = func_00403720() + 1000 * timeout;
    s = BSLOT(a, idx);
    s->type = _Buddy_CBType[idx];
    BW(a, 0x1C) = BW(a, 0x1C) + 1;
    s->id = BW(a, 0x1C);
    s->arg = arg;
    s->fn = fn;
    s->deadline = deadline;
    return s->id;
}

// A roster frame (ID 1 a buddy: flag 2; ID 2: flag 9): the entry of USER (cut as a user name) found or made (an empty or
// dotted name, unless +0x20 allows dots, and a name over 0x20 characters are left alone), its flags given the ID's bit
// (bit 20 cleared) and ATTR's. The ID is returned.
// 0x004134B0
extern "C" int _BuddyApiHandleROSTMsg(unsigned char *a, HLBEvent *ev)
{
    B3_RETAIL_FRAME(0xC0);
    HLBEvent *e = B3_FRAME_LOCAL(HLBEvent, 0x00);   // [C sp+0x00]
    char *name = B3_FRAME_LOCAL(char, 0x20);        // [C sp+0x20: 0x20 bytes]
    int flag = 4, id;
    void **slot;
    unsigned char *ent;
    *e = *ev;
    func_00412AA8(a);
    id = TagFieldGetNumber(TagFieldFind(e->text, D_004E24C0), 0);
    if (id != 1)
        flag = 0;
    if (id == 2)
        flag = 0x200;
    TagFieldGetString(TagFieldFind(e->text, D_004E2460), name, 0x20, D_004E2420);
    _BuddyApiTruncUsername(name);
    if (strlen(name) == 0)
        return id;
    if (BW(a, 0x20) == 0) {
        if (strchr(name, 0x2E))
            return id;
    }
    slot = (void **)HashStrFind(BHASH(a), name);
    if (slot == 0) {
        if (strlen(name) < 0x21) {
            ent = (unsigned char *)BFN(a)->alloc(0x108);
            memset(ent, 0, 0x108);
            strcpy((char *)ent, name);
            slot = DispListAdd(BLIST(a), ent);
            HashStrAdd(BHASH(a), (char *)ent, slot);
        }
        if (slot == 0)
            return id;
    }
    ent = (unsigned char *)DispListGet(BLIST(a), slot);
    if (ent == 0)
        return id;
    if (flag != 0)
        BFLAGS(ent) = (BFLAGS(ent) | flag) & 0xFFEFFFFF;
    BFLAGS(ent) |= _BuddyApiFlagsFromAttr(a, e);
    if (BFLAGS(ent) & 0xC0000)
        BFLAGS(ent) &= 0xFFFFFFFB;
    return id;
}

// A presence frame from a buddy (USER cut as a user name; none known: nothing): the entry's presence read; when the entry
// changed, the list is marked and the debug line "PRES" given and the buddy callback (+0x8E8, argument +0x8EC) hears
// 'pget' with the show state it had (-1 when the frame had no CHNG of 0). An invite from this buddy (+0x8F0) is then
// taken: flag 15, 'ginv' heard with 0x8000, the invite name cleared.
// 0x004136C0
extern "C" void _BuddyApiHandlePGETMsg(unsigned char *a, HLBEvent *ev)
{
    B3_RETAIL_FRAME(0x1B0);
    HLBEvent *e = B3_FRAME_LOCAL(HLBEvent, 0x00);     // [C sp+0x00]
    char *name = B3_FRAME_LOCAL(char, 0x20);          // [C sp+0x20]
    unsigned char *old = B3_FRAME_LOCAL(unsigned char, 0x40);   // [C sp+0x40: the entry as it was, 0x108 bytes]
    void **slot;
    unsigned char *ent;
    int r, show;
    *e = *ev;
    TagFieldGetString(TagFieldFind(e->text, D_004E2460), name, 0x20, D_004E2420);
    _BuddyApiTruncUsername(name);
    slot = (void **)HashStrFind(BHASH(a), name);
    if (slot == 0)
        return;
    ent = (unsigned char *)DispListGet(BLIST(a), slot);
    memcpy(old, ent, 0x108);
    r = _BuddyApiPresRecv(a, e, ent);
    show = -1;
    if (r != 1)
        show = (signed char)old[0xF7];
    if (memcmp(old, ent, 0x108) != 0) {
        DispListDirty(BLIST(a), 1);
        func_00412798(a, D_004D0670, ent, (signed char)ent[0xF7], ent + 0x21, ent + 0x35, ent + 0xF4, BW(ent, 0xF0));
        if (BCB(a)->bud_fn)
            BCB(a)->bud_fn(a, ent, 0x70676574, show, BCB(a)->bud_arg);
    }
    if (*(signed char *)(a + 0x8F0) != 0) {
        if (strcmp((char *)(a + 0x8F0), name) == 0) {
            BFLAGS(ent) |= 0x8000;
            if (BCB(a)->bud_fn)
                BCB(a)->bud_fn(a, ent, 0x67696E76, 0x8000, BCB(a)->bud_arg);
            BB(a, 0x8F0) = 0;
        }
    }
}

// A reply with an ID: the callback slot idx is called (the frame, its argument) when it is set and its serial is the frame's
// ID, then cleared (the function and the deadline).
// 0x00413920
extern "C" void func_00413920(unsigned char *a, HLBEvent *ev, int idx)
{
    B3_RETAIL_FRAME(0x60);
    HLBEvent *e = B3_FRAME_LOCAL(HLBEvent, 0x00);   // [C sp+0x00]
    BuddySlot *s = BSLOT(a, idx);
    *e = *ev;
    if (s->fn == 0)
        return;
    if (TagFieldGetNumber(TagFieldFind(e->text, D_004E24C0), 0) != s->id)
        return;
    s->fn(a, e, s->arg);
    s->fn = 0;
    s->deadline = 0;
}

// The connection closed: a pending lookup destroyed, 'DISC' sent, the session unconnected, the state 6 when it was 5 and
// then 0, the list flushed, and the connect callback cleared unless +0x1A8 is set.
// 0x004139E8
extern "C" int BuddyApiDisconnect(unsigned char *a)
{
    B3_RETAIL_FRAME(0x20);
    if (BOBJ(a) != 0) {
        BOBJ(a)->free_fn(BOBJ(a));
        BOBJ(a) = 0;
    }
    _BuddyApiTransact(a, 0x44495343, D_004E2420);
    ProtoAriesUnconnect(*(ProtoAriesRef **)(a + 0x0C));
    if (BW(a, 0x10) == 5)
        func_00413318(a, 6);
    func_00413318(a, 0);
    BuddyApiFlush(a);
    if (BW(a, 0x1A8) == 0)
        BCB(a)->conn_fn = 0;
    return 0;
}

// A message sent (BODY under 0x100 bytes and no SUBJ, else -3): 'SEND' sets callback slot 2 and 'BRDC' slot 4; the record
// is transacted.
// 0x00413A80
extern "C" int _BuddyApiSendMsg(unsigned char *a, int kind, char *rec, BuddyEvFn fn, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x80);
    if (TagFieldGetString(TagFieldFind(rec, D_004E24C8), 0, 0, D_004E2420) >= 0x100)
        return -3;
    if (TagFieldGetString(TagFieldFind(rec, D_004E24D0), 0, 0, D_004E2420) > 0)
        return -3;
    if (kind == 0x53454E44)
        _BuddyApiSetCallback(a, 2, fn, arg, timeout);
    if (kind == 0x42524443)
        _BuddyApiSetCallback(a, 4, fn, arg, timeout);
    _BuddyApiTransact(a, kind, rec);
    return 0;
}

// A reply record: LRSC (+0x6B0), RSRC (+0x128, only for 'GRSP'), ID, USER, ANSW (when not empty) and PRES "Y" (when pres is 1),
// sent as kind.
// 0x00413BA8
extern "C" int func_00413BA8(unsigned char *a, char *user, int kind, char *answer, int pres, int id)
{
    B3_RETAIL_FRAME(0x170);
    char *rec = B3_FRAME_LOCAL(char, 0x00);   // [C sp+0x00]
    rec[0] = 0;
    TagFieldSetString(rec, 0xFA, D_004E24D8, BP(a, 0x6B0));
    if (kind == 0x47525350)
        TagFieldSetString(rec, 0xFA, D_004E2470, BP(a, 0x128));
    TagFieldSetNumber(rec, 0xFA, D_004E24C0, id);
    TagFieldSetString(rec, 0xFA, D_004E2460, user);
    if (strlen(answer) != 0)
        TagFieldSetString(rec, 0xFA, D_004E24E0, answer);
    if (pres == 1)
        TagFieldSetString(rec, 0xFA, D_004E24E8, D_004E2430);
    _BuddyApiTransact(a, kind, rec);
    return 0;
}

// The entry e (its name is the key) made in the list when it is new (a copy of the 0x108 bytes, added to the list and the
// hash) and its flags or'ed in; the entry (0 when there is no list).
// 0x00413CD8
extern "C" unsigned char *_BuddyApiAddOrSetFlags(unsigned char *a, unsigned char *e)
{
    B3_RETAIL_FRAME(0x40);
    unsigned char *r = 0;
    void **slot;
    if (BLIST(a) == 0)
        return 0;
    slot = (void **)HashStrFind(BHASH(a), (char *)e);
    if (slot == 0) {
        r = (unsigned char *)BFN(a)->alloc(0x108);
        memcpy(r, e, 0x108);
        slot = DispListAdd(BLIST(a), r);
        HashStrAdd(BHASH(a), (char *)r, slot);
    } else {
        r = (unsigned char *)DispListGet(BLIST(a), slot);
    }
    BFLAGS(r) |= BFLAGS(e);
    return r;
}

// The flags of mask taken off the entry of this name (none: 0); the entry removed from the hash and the list and freed when
// none of flags 2, 9, 18, 19 and 20 is left. The flags that were taken off.
// 0x00413E28
extern "C" int _BuddyApiDeleteIfNeeded(unsigned char *a, char *name, int mask)
{
    B3_RETAIL_FRAME(0x60);
    void **slot = (void **)HashStrFind(BHASH(a), name);
    unsigned char *e;
    int had, left;
    if (slot == 0)
        return 0;
    e = (unsigned char *)DispListGet(BLIST(a), slot);
    left = BFLAGS(e);
    had = left & mask;
    left ^= had;
    BFLAGS(e) = left;
    if ((left & 0x1C0204) == 0) {
        HashStrDel(BHASH(a), name);
        e = (unsigned char *)DispListDel(BLIST(a), slot);
        BFN(a)->release(e);
    }
    return had;
}

// An invite-type frame (TYPE I or R: from HOST, A or D: from USER; else -2): the buddy of that name (none: -2) given flag 22
// (I), flag 3 (A), flag 17 cleared (D) or the flags 17 cleared with a mask (R); the buddy callback (+0x8E8) hears 'ginv' with
// the bit (0x400000, 8, 0x400, 0x800). 0.
// 0x00413EE0
extern "C" int func_00413EE0(unsigned char *a, HLBEvent *ev)
{
    B3_RETAIL_FRAME(0xE0);
    HLBEvent *e = B3_FRAME_LOCAL(HLBEvent, 0x00);   // [C sp+0x00]
    char *type = B3_FRAME_LOCAL(char, 0x70);        // [C sp+0x70]
    char *name = B3_FRAME_LOCAL(char, 0x20);        // [C sp+0x20]
    int t, bit = 9;
    unsigned char *ent;
    char *field;
    *e = *ev;
    TagFieldGetString(TagFieldFind(e->text, D_004E24F0), type, 0x1F, D_004E2420);
    t = (signed char)type[0];
    if (t == 0x49 || t == 0x52)
        field = D_004E24F8;
    else if (t == 0x41 || t == 0x44)
        field = D_004E2460;
    else
        return -2;
    TagFieldGetString(TagFieldFind(e->text, field), name, 0x41, D_004E2420);
    _BuddyApiTruncUsername(name);
    ent = BuddyApiFind(a, (unsigned char *)name);
    if (ent == 0)
        return -2;
    if (t == 0x49) {
        BFLAGS(ent) |= 0x400000;
        bit = 0x400000;
    } else if (t == 0x41) {
        BFLAGS(ent) |= 8;
        bit = 8;
    } else if (t == 0x44) {
        BFLAGS(ent) &= 0xFFFDFFFF;
        bit = 0x400;
    }
    if (t == 0x52) {
        BFLAGS(ent) &= 0xFBBD73F7;
        bit = 0x800;
    }
    if (t == 0x47) {
        BFLAGS(ent) |= 0x8000;
        bit = 0x8000;
    }
    if (BCB(a)->bud_fn)
        BCB(a)->bud_fn(a, ent, 0x67696E76, bit, BCB(a)->bud_arg);
    return 0;
}

// A roster change frame (RNOT): the entry of USER built in a local (the name, flags from ATTR) and, for CHNG 'D', the flags
// 0xC0004 taken off (and the entry dropped when none is left); else with the flags of an entry that is there already
// (a pending reply, flags 19 / 18 dropped and flag 2 set) the entry made or its flags set. 0, or -2 when nothing was made.
// 0x004140C8
extern "C" int _BuddyApiHandleRNOTMsg(unsigned char *a, HLBEvent *ev)
{
    B3_RETAIL_FRAME(0x290);
    HLBEvent *e = B3_FRAME_LOCAL(HLBEvent, 0x00);    // [C sp+0x00]
    char *name = B3_FRAME_LOCAL(char, 0x20);         // [C sp+0x20]
    unsigned char *ent = B3_FRAME_LOCAL(unsigned char, 0x120);   // [C sp+0x120: 0x108 bytes]
    unsigned char *old;
    int c, ef, nf;
    *e = *ev;
    memset(ent, 0, 0x108);
    TagFieldGetString(TagFieldFind(e->text, D_004E2460), name, 0xFF, D_004E2420);
    _BuddyApiTruncUsername(name);
    strcpy((char *)ent, name);
    TagFieldGetString(TagFieldFind(e->text, D_004E2488), name, 0xFF, D_004E2500);
    c = (signed char)name[0];
    if (c == 0x44) {
        _BuddyApiDeleteIfNeeded(a, (char *)ent, 0xC0004);
        return 0;
    }
    BFLAGS(ent) |= _BuddyApiFlagsFromAttr(a, e);
    if (c == 0x58 || c == 0x41) {
        old = BuddyApiFind(a, ent);
        if (old != 0) {
            int clear = 0;
            ef = BFLAGS(old);
            nf = BFLAGS(ent);
            if (ef & 0x80000) {
                if ((nf & 0x80000) == 0) {
                    nf |= 4;
                    clear = 1;
                }
            }
            if (!clear && (ef & 0x40000)) {
                if ((nf & 0x40000) == 0) {
                    nf |= 4;
                    clear = 1;
                }
            }
            if (clear) {
                BFLAGS(ent) = nf;
                BFLAGS(old) = ef & 0xFFFBFFFF & 0xFFF7FFFF;
            }
        }
    }
    return _BuddyApiAddOrSetFlags(a, ent) == 0 ? -2 : 0;
}

// A searched-user frame (ID 3, else -1): the first of the twenty free slots (+0x9C4, 0x27 bytes) takes the name (0x11 bytes,
// cut as a user name) and its RSRC parsed into the product (+0x11, 4 bytes) and the language text (+0x16, 0x10). 0.
// 0x004142A0
extern "C" int _BuddyApiHandleSearchedUserMsg(unsigned char *a, HLBEvent *ev)
{
    B3_RETAIL_FRAME(0x100);
    HLBEvent *e = B3_FRAME_LOCAL(HLBEvent, 0x00);   // [C sp+0x00]
    char *name = B3_FRAME_LOCAL(char, 0x20);        // [C sp+0x20]
    int i;
    unsigned char *s;
    *e = *ev;
    if (TagFieldGetNumber(TagFieldFind(e->text, D_004E24C0), 0) != 3)
        return -1;
    TagFieldGetString(TagFieldFind(e->text, D_004E2460), name, 0x64, D_004E2420);
    _BuddyApiTruncUsername(name);
    i = 0;
    if (*(signed char *)(a + 0x9C4) != 0) {
        for (;;) {
            i++;
            if (!(i < 0x15))
                break;
            if (*(signed char *)(a + 0x9C4 + 0x27 * i) == 0)
                break;
        }
    }
    if (i >= 0x14)
        return 0;
    s = a + 0x9C4 + 0x27 * i;
    strncpy((char *)s, name, 0x11);
    TagFieldGetString(TagFieldFind(e->text, D_004E2470), name, 0x64, D_004E2420);
    _BuddyApiParseResource(name, 4, (char *)(s + 0x11), 0x10, (char *)(s + 0x16));
    return 0;
}

// ---------------------------------------------------------------------------------------------------------------------
// group 2: BuddyApi's own functions (0x414420-0x4158F0)

// BuddyApi made: the 0xD60-byte block from the owner's allocator and free (LobbyAlloc / LobbyFree when either is missing),
// cleared, the names (+0x530, +0x570, 0x40 bytes each) kept, an Aries session of 0x8000 bytes (secure off), serial 0x64 and
// flag 8 of +0x8C0 set. None when the block cannot be had.
// 0x00414420
extern "C" unsigned char *BuddyApiCreate(void *(*alloc)(int), void (*release)(void *), char *name, char *res)
{
    B3_RETAIL_FRAME(0x60);
    unsigned char *a;
    ProtoAriesRef *s;
    if (alloc == 0 || release == 0) {
        alloc = LobbyAlloc;
        release = func_0033C890;
    }
    a = (unsigned char *)alloc(0xD60);
    if (a == 0)
        return 0;
    memset(a, 0, 0xD60);
    BFN(a)->alloc = alloc;
    BFN(a)->release = release;
    TagFieldDupl(BP(a, 0x530), 0x40, name);
    TagFieldDupl(BP(a, 0x570), 0x40, res);
    s = ProtoAriesCreate(0x8000);
    *(ProtoAriesRef **)(a + 0x0C) = s;
    if (s)
        func_00403610(s, 0);
    BW(a, 0x1C) = 0x64;
    BW(a, 0x8C0) |= 0x100;
    return a;
}

// BuddyApi destroyed: the pending lookup destroyed, the list flushed, disconnected, flushed, the session destroyed, the block freed.
// 0x00414508
extern "C" void BuddyApiDestroy(unsigned char *a)
{
    B3_RETAIL_FRAME(0x20);
    if (BOBJ(a) != 0) {
        BOBJ(a)->free_fn(BOBJ(a));
        BOBJ(a) = 0;
    }
    BuddyApiFlush(a);
    BuddyApiDisconnect(a);
    BuddyApiFlush(a);
    ProtoAriesDestroy(*(ProtoAriesRef **)(a + 0x0C));
    BFN(a)->release(a);
}

// The connection state.
// 0x00414570
extern "C" int func_00414570(unsigned char *a)
{
    return BW(a, 0x10);
}

// The own resource text (+0x128).
// 0x00414578
extern "C" char *func_00414578(unsigned char *a)
{
    return BP(a, 0x128);
}

// The debug output (+0x9BC) and its argument (+0x9B8) set. The prototype is shared with hlbroster.cpp (a stored function
// pointer is passed on).
// 0x00414580
extern "C" void func_00414580(unsigned char *a, void *arg, void (*dbg)(void *, char *))
{
    BDBG(a)->fn = dbg;
    BDBG(a)->arg = arg;
}

// The configuration: the presence text (+0x4E4, 0x40 bytes), the product key (+0x1B0), the languages (+0x528: up to four
// pairs of lower-case letters kept as shorts, their count at +0x524), +0x20 and +0x1A8 set.
// 0x00414590
extern "C" int BuddyApiConfig(unsigned char *a, char *pres, int prod, char *langs, int dots, int keep)
{
    B3_RETAIL_FRAME(0x60);
    int n = 0;
    short *out = (short *)(a + 0x528);
    TagFieldDupl(BP(a, 0x4E4), 0x40, pres);
    BW(a, 0x1B0) = prod;
    for (;;) {
        if (langs[0] < 0x61 || langs[1] < 0x61)
            break;
        *out = 0;
        n++;
        *out = (short)((unsigned int)(unsigned char)langs[0] << 8);
        *out |= (short)(signed char)langs[1];
        langs += 2;
        if (!(n < 4))
            break;
        out++;
    }
    BW(a, 0x20) = dots;
    BW(a, 0x1A8) = keep;
    BW(a, 0x524) = n;
    return 0;
}

// Connecting: BuddyApiDisconnect first, the connect callback (+0x8E4, argument +0x8E0), the port (+0x18) and the timeout in
// seconds (+0xA4) kept, the host (+0x24), the user text (+0xA8) and the resource (+0x128) copied (0x80 bytes each), the random
// seed (+0x1AC) made when it is 0, the AUTH record (+0x5B0) built from PROD, VERS, PRES and the user's name and password
// (USER and LKEY / PASS, from "name:pass" or "name:$key" with the resource appended to the name), the resource
// (+0x6B0, 0x10 bytes, a leading '/' dropped, cut at a '/') and the host (a leading '*' dropped) looked up (timeout seconds);
// state 1, the deadline (+0x14) timeout seconds from now (none for 0 or less), +0x4E0 = -1.
// 0x00414670
extern "C" int BuddyApiConnect(unsigned char *a, char *host, int port, int timeout, char *user, char *res, BuddyEvFn conn,
                               void *conn_arg)
{
    B3_RETAIL_FRAME(0x290);
    char *buf = B3_FRAME_LOCAL(char, 0x00);      // [C sp+0x000: the name with the resource appended, 0x100]
    char *ubuf = B3_FRAME_LOCAL(char, 0x100);    // [C sp+0x100: a copy of the user text, 0x100]
    char *rec = BP(a, 0x5B0);
    char *colon, *p;
    int ms;
    BuddyApiDisconnect(a);
    BCB(a)->conn_arg = conn_arg;
    BCB(a)->conn_fn = conn;
    BW(a, 0x18) = port;
    BW(a, 0xA4) = timeout;
    strncpy(BP(a, 0x24), host, 0x80);
    strncpy(BP(a, 0xA8), user, 0x80);
    strncpy(BP(a, 0x128), res, 0x80);
    if (BW(a, 0x1AC) == 0)
        BW(a, 0x1AC) = (int)_BuddyApiExtractRandomSeed(a);
    BB(a, 0x5B0) = 0;
    TagFieldSetString(rec, 0x100, D_004E2498, BP(a, 0x530));
    TagFieldSetString(rec, 0x100, D_004E2508, BP(a, 0x570));
    TagFieldSetString(rec, 0x100, D_004E24E8, BP(a, 0x4E4));
    if (strchr(user, 0x3A) == 0) {
        TagFieldSetString(rec, 0x100, D_004E2460, res);
        TagFieldSetString(rec, 0x100, D_004E2510, user);
    } else {
        strncpy(ubuf, user, 0xFF);
        ubuf[0xFF] = 0;
        colon = strchr(ubuf, 0x3A);
        if (colon == 0) {
            // (the copy lost its colon: nothing is set)
        } else {
            *colon = 0;
            TagFieldDupl(buf, 0x100, ubuf);
            colon++;
            if (strlen(buf) + strlen(res) < 0x100)
                strcat(buf, res);
            TagFieldSetString(rec, 0x100, D_004E2460, buf);
            if (*colon == 0x24)
                TagFieldSetString(rec, 0x100, D_004E2510, colon + 1);
            else
                TagFieldSetString(rec, 0x100, D_004E23D8, colon);
        }
    }
    p = BP(a, 0x6B0);
    TagFieldDupl(p, 0x10, res);
    if (BB(a, 0x6B0) == 0x2F)
        strcpy(p, BP(a, 0x6B1));
    colon = strchr(p, 0x2F);
    if (colon)
        *colon = 0;
    ms = 1000 * timeout;
    *(SocketLookup **)(a + 0x08) = ProtoNameAsync(host[0] == 0x2A ? host + 1 : host, ms);
    func_00413318(a, 1);
    if (timeout <= 0)
        BW(a, 0x14) = 0;
    else
        BW(a, 0x14) = (int)(func_00403720() + ms);
    BW(a, 0x4E0) = -1;
    return 0;
}

// Reconnecting (nothing unless +0x1A8 is set): the seed (+0x1AC) stepped (x * 0x19660D + 0x3C6EF35F) and a delay of 15 + the
// old seed's low half mod 85 seconds chosen, "Reconnecting, timer is %d" said. With now == 0 the deadline (+0x14) is set that far
// ahead and the state 7 entered; else BuddyApiConnect is called again at once with the saved host, port, texts and callback
// (the timeout half of the old one plus the delay).
// 0x00414930
extern "C" int _BuddyApiReconnect(unsigned char *a, int now)
{
    B3_RETAIL_FRAME(0x40);
    unsigned int seed, secs;
    int t;
    if (BW(a, 0x1A8) == 0)
        return 0;
    seed = BU(a, 0x1AC);
    secs = (seed & 0xFFFF) % 0x55 + 0xF;
    BU(a, 0x1AC) = seed * 0x19660D + 0x3C6EF35F;
    func_00412798(a, D_004D06B0, secs);
    if (now == 0) {
        BW(a, 0x14) = (int)(func_00403720() + 1000 * secs);
        func_00413318(a, 7);
        return 0;
    }
    t = BW(a, 0xA4);
    t = (t + (int)((unsigned int)t >> 31)) >> 1;
    return BuddyApiConnect(a, BP(a, 0x24), BW(a, 0x18), t + (int)secs, BP(a, 0xA8), BP(a, 0x128), BCB(a)->conn_fn,
                           BCB(a)->conn_arg);
}

// The buddy list emptied: every entry out of the hash and the list and freed; the list callback (+0x8D8, argument +0x8D4)
// told 'rost' with the list; the hash and the list destroyed and the callback cleared.
// 0x00414A28
extern "C" void BuddyApiFlush(unsigned char *a)
{
    B3_RETAIL_FRAME(0x40);
    HLBEvent *e = B3_FRAME_LOCAL(HLBEvent, 0x00);   // [C sp+0x00]
    void **slot;
    if (BLIST(a) == 0)
        return;
    while ((slot = (void **)HasherFlush(BHASH(a))) != 0)
        BFN(a)->release(DispListDel(BLIST(a), slot));
    if (BCB(a)->list_fn != 0) {
        e->kind = 0x726F7374;
        e->code4 = 0;
        e->result = 0;
        e->text = (char *)BLIST(a);
        BCB(a)->list_fn(a, e, BCB(a)->list_arg);
    }
    HasherDestroy(BHASH(a));
    BHASH(a) = 0;
    DispListDestroy(BLIST(a));
    BCB(a)->list_fn = 0;
    BLIST(a) = 0;
    BCB(a)->list_arg = 0;
}

// The buddy list asked for (the list when there is one): the list callback and its argument kept, the containers made, and
// the roster (EPGT with ID 4) and the two buddy lists (RGET ID 1 for the buddies, ID 2 for the blocked) requested; the list
// marked dirty.
// 0x00414AD8
extern "C" DispList *func_00414AD8(unsigned char *a, BuddyEvFn fn, void *arg)
{
    B3_RETAIL_FRAME(0x190);
    char *buf = B3_FRAME_LOCAL(char, 0x00);   // [C sp+0x00: 0x100 bytes]
    if (BLIST(a) != 0)
        return BLIST(a);
    BCB(a)->list_fn = fn;
    BCB(a)->list_arg = arg;
    func_00412AA8(a);
    buf[0] = 0;
    TagFieldSetString(buf, 0x100, D_004E24D8, BP(a, 0x6B0));
    TagFieldSetNumber(buf, 0x100, D_004E24C0, 4);
    _BuddyApiTransact(a, 0x45504754, buf);
    BW(a, 0xCF8) = 0;
    buf[0] = 0;
    TagFieldSetString(buf, 0x100, D_004E24D8, BP(a, 0x6B0));
    TagFieldSetString(buf, 0x100, D_004E2518, D_004E2418);
    TagFieldSetString(buf, 0x100, D_004E24E8, D_004E2430);
    TagFieldSetString(buf, 0x100, D_004E2520, D_004E2430);
    TagFieldSetNumber(buf, 0x100, D_004E24C0, 1);
    _BuddyApiTransact(a, 0x52474554, buf);
    buf[0] = 0;
    TagFieldSetString(buf, 0x100, D_004E24D8, BP(a, 0x6B0));
    TagFieldSetString(buf, 0x100, D_004E2518, D_004E2528);
    TagFieldSetString(buf, 0x100, D_004E24E8, D_004E2430);
    TagFieldSetString(buf, 0x100, D_004E2520, D_004E2430);
    TagFieldSetNumber(buf, 0x100, D_004E24C0, 2);
    _BuddyApiTransact(a, 0x52474554, buf);
    DispListDirty(BLIST(a), 1);
    return BLIST(a);
}

// The list (+0x8C8).
// 0x00414CD0
extern "C" DispList *func_00414CD0(unsigned char *a)
{
    return BLIST(a);
}

// A name for a buddy: not empty, no '/' or '@', and no '.' unless +0x20 allows it; -3 when it is not, else 0.
// 0x00414CD8
extern "C" int _BuddyApiValidateName(unsigned char *a, char *name)
{
    B3_RETAIL_FRAME(0x30);
    if (name == 0 || *name == 0)
        return -3;
    if (strchr(name, 0x2F))
        return -3;
    if (strchr(name, 0x40))
        return -3;
    if (BW(a, 0x20) != 0)
        return 0;
    if (strchr(name, 0x2E) == 0)
        return 0;
    return -3;
}

// A buddy added (the entry e with its flags; -3 for none, no flags or a bad name): callback slot 0, the entry made or its flags
// set, and the request sent as the flags say (+0x10000 and the id kept at +0xFC when a reply is due: flags 2, 9, 19; RADD for flag
// 2 "B" and flag 9 "I"; RADM for flag 19; PADD for flag 24). 0, or 0 when no entry could be made.
// 0x00414D60
extern "C" int BuddyApiAdd(unsigned char *a, unsigned char *e, BuddyEvFn cb, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x160);
    char *buf = B3_FRAME_LOCAL(char, 0x00);   // [C sp+0x00: 0x100 bytes]
    unsigned char *r;
    int id;
    if (e == 0)
        return -3;
    if (BFLAGS(e) == 0)
        return -3;
    if (_BuddyApiValidateName(a, (char *)e) != 0)
        return -3;
    id = _BuddyApiSetCallback(a, 0, cb, arg, timeout);
    r = _BuddyApiAddOrSetFlags(a, e);
    if (r == 0)
        return 0;
    buf[0] = 0;
    TagFieldSetString(buf, 0x100, D_004E24D8, BP(a, 0x6B0));
    TagFieldSetString(buf, 0x100, D_004E2460, (char *)e);
    if (BFLAGS(e) & 0x80204) {
        TagFieldSetNumber(buf, 0x100, D_004E24C0, id);
        BW(r, 0xFC) = id;
        BFLAGS(r) |= 0x10000;
    }
    if (BFLAGS(e) & 4) {
        TagFieldSetString(buf, 0x100, D_004E2518, D_004E2418);
        TagFieldSetString(buf, 0x100, D_004E24E8, D_004E2430);
        _BuddyApiTransact(a, 0x52414444, buf);
    }
    if (BFLAGS(e) & 0x200) {
        TagFieldSetString(buf, 0x100, D_004E2518, D_004E2528);
        _BuddyApiTransact(a, 0x52414444, buf);
    }
    if (BFLAGS(e) & 0x80000) {
        TagFieldSetString(buf, 0x100, D_004E24E8, D_004E2430);
        _BuddyApiTransact(a, 0x5241444D, buf);
    }
    if (BFLAGS(e) & 0x800000)
        _BuddyApiTransact(a, 0x50414444, buf);
    return 0;
}

// BuddyApiAdd with flag 20 added to the entry.
// 0x00414F78
extern "C" int func_00414F78(unsigned char *a, unsigned char *e, BuddyEvFn cb, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x10);
    BFLAGS(e) |= 0x80000;
    return BuddyApiAdd(a, e, cb, arg, timeout);
}

// A game invite sent to e (callback slot 8, flag 18 set on the entry): GINV with the resource, the id, the user, the title
// (+0xCFC) and SESS = sess. 0.
// 0x00414FA8
extern "C" int func_00414FA8(unsigned char *a, unsigned char *e, BuddyEvFn cb, void *arg, int timeout, int sess)
{
    B3_RETAIL_FRAME(0x160);
    char *buf = B3_FRAME_LOCAL(char, 0x00);   // [C sp+0x00]
    int id = _BuddyApiSetCallback(a, 8, cb, arg, timeout);
    BFLAGS(e) |= 0x20000;
    buf[0] = 0;
    TagFieldSetString(buf, 0xFA, D_004E2470, BP(a, 0x128));
    TagFieldSetNumber(buf, 0xFA, D_004E24C0, id);
    TagFieldSetString(buf, 0xFA, D_004E2460, (char *)e);
    TagFieldSetString(buf, 0xFA, D_004E2490, BP(a, 0xCFC));
    TagFieldSetNumber(buf, 0xFA, D_004E2530, sess);
    _BuddyApiTransact(a, 0x47494E56, buf);
    BFLAGS(e) |= 0x20000;
    return 0;
}

// -6.
// 0x004150B0
extern "C" int func_004150B0(unsigned char *a, unsigned char *e, BuddyEvFn cb, void *arg, int timeout)
{
    return -6;
}

// Nothing (called with a mode by HLBApi).
// 0x00416940
extern "C" void func_00416940(unsigned char *a, int mode)
{
}

// -8.
// 0x00416948
extern "C" int func_00416948(unsigned char *a)
{
    return -8;
}

// The title text (+0xCFC) copied to out (n bytes); 0 when it is not empty, else -8.
// 0x00416950
extern "C" int func_00416950(unsigned char *a, int unused, int n, char *out)
{
    B3_RETAIL_FRAME(0x20);
    strncpy(out, BP(a, 0xCFC), n);
    return strlen(out) != 0 ? 0 : -8;
}

// A buddy deleted (-2 for none or no list, -3 for a bad name): callback slot 1, the flags of the entry taken off with
// _BuddyApiDeleteIfNeeded and the requests sent for them: flag 2 -> RDEM (ID, LRSC, LIST "B", PRES) and RDEL (ID -1); flag 9
// -> RDEL (ID, LIST "I"); flag 24 -> PDEL. -2 when no flag was taken off, else 0.
// 0x004150B8
extern "C" int BuddyApiDel(unsigned char *a, unsigned char *e, BuddyEvFn cb, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x170);
    char *buf = B3_FRAME_LOCAL(char, 0x00);   // [C sp+0x00: 0x100 bytes]
    int id, had;
    if (e == 0)
        return -2;
    if (BLIST(a) == 0)
        return -2;
    if (_BuddyApiValidateName(a, (char *)e) != 0)
        return -3;
    id = _BuddyApiSetCallback(a, 1, cb, arg, timeout);
    had = _BuddyApiDeleteIfNeeded(a, (char *)e, BFLAGS(e));
    if (had == 0)
        return -2;
    if (had & 4) {
        buf[0] = 0;
        TagFieldSetNumber(buf, 0x100, D_004E24C0, id);
        TagFieldSetString(buf, 0x100, D_004E24D8, BP(a, 0x6B0));
        TagFieldSetString(buf, 0x100, D_004E2518, D_004E2418);
        TagFieldSetString(buf, 0x100, D_004E24E8, D_004E2430);
        TagFieldSetString(buf, 0x100, D_004E2460, (char *)e);
        _BuddyApiTransact(a, 0x5244454D, buf);
        TagFieldSetNumber(buf, 0x100, D_004E24C0, -1);
        _BuddyApiTransact(a, 0x5244454C, buf);
    }
    if (had & 0x200) {
        buf[0] = 0;
        TagFieldSetNumber(buf, 0x100, D_004E24C0, id);
        TagFieldSetString(buf, 0x100, D_004E24D8, BP(a, 0x6B0));
        TagFieldSetString(buf, 0x100, D_004E2518, D_004E2528);
        TagFieldSetString(buf, 0x100, D_004E2460, (char *)e);
        _BuddyApiTransact(a, 0x5244454C, buf);
    }
    if (had & 0x800000) {
        buf[0] = 0;
        TagFieldSetString(buf, 0x100, D_004E24D8, BP(a, 0x6B0));
        TagFieldSetString(buf, 0x100, D_004E2460, (char *)e);
        _BuddyApiTransact(a, 0x5044454C, buf);
    }
    return 0;
}

// The entry of a name (none when there is no hash or no name or no such entry).
// 0x00415318
extern "C" unsigned char *BuddyApiFind(unsigned char *a, unsigned char *name)
{
    B3_RETAIL_FRAME(0x30);
    void **slot;
    if (BHASH(a) == 0)
        return 0;
    if (name == 0)
        return 0;
    slot = (void **)HashStrFind(BHASH(a), (char *)name);
    if (slot == 0)
        return 0;
    return (unsigned char *)DispListGet(BLIST(a), slot);
}

// A user searched for (-3 for an empty name): the 20 search slots (+0x9C4, 0x333 bytes) cleared, callback slot 3, and a USCH
// record (ID 3, RSRC, USER, MAXR 20) sent; the remaining count (+0x9C0) set to 9999. 0.
// 0x00415378
extern "C" int func_00415378(unsigned char *a, char *name, BuddyEvFn cb, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x160);
    char *buf = B3_FRAME_LOCAL(char, 0x00);   // [C sp+0x00: 0x100 bytes]
    if (name[0] == 0)
        return -3;
    memset(a + 0x9C4, 0, 0x333);
    _BuddyApiSetCallback(a, 3, cb, arg, timeout);
    buf[0] = 0;
    TagFieldSetNumber(buf, 0xFF, D_004E24C0, 3);
    TagFieldSetString(buf, 0xFF, D_004E2470, BP(a, 0x6B0));
    TagFieldSetString(buf, 0xFF, D_004E2460, name);
    TagFieldSetNumber(buf, 0xFF, D_004E2538, 0x14);
    BW(a, 0x9C0) = 0x270F;
    _BuddyApiTransact(a, 0x55534348, buf);
    return 0;
}

// The presence settings asked of the server (EPST; flags: bit 0 on, with an address): -3 when bit 0 is set and the address is
// empty; the address kept (+0x6C0), the flags (+0x8C0), callback slot 5, a record (ID, RSRC, ADDR and ENAB "T", or ENAB "F"
// and the old address) sent. 0.
// 0x00415488
extern "C" int func_00415488(unsigned char *a, int flags, char *addr, BuddyEvFn cb, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x170);
    char *buf = B3_FRAME_LOCAL(char, 0x00);   // [C sp+0x00: 0x100 bytes]
    int id;
    if (flags & 1) {
        if (addr == 0)
            return -3;
        if (*addr == 0)
            return -3;
    }
    if (addr != 0)
        strncpy(BP(a, 0x6C0), addr, 0xFF);
    BW(a, 0x8C0) = flags;
    id = _BuddyApiSetCallback(a, 5, cb, arg, timeout);
    buf[0] = 0;
    TagFieldSetNumber(buf, 0xFF, D_004E24C0, id);
    TagFieldSetString(buf, 0xFF, D_004E2470, BP(a, 0x6B0));
    if (flags & 1) {
        TagFieldSetString(buf, 0xFF, D_004E2540, addr);
        TagFieldSetString(buf, 0xFF, D_004E2548, D_004E2550);
    } else {
        TagFieldSetString(buf, 0xFF, D_004E2548, D_004E2558);
        TagFieldSetString(buf, 0xFF, D_004E2540, BP(a, 0x6C0));
    }
    _BuddyApiTransact(a, 0x45505354, buf);
    return 0;
}

// The presence settings read: the address (+0x6C0) copied out to addr (0xFF bytes) when given, *out set to the flags (+0x8C0)
// when asked; -1 when bit 8 of the flags is set, else 0.
// 0x004155F0
extern "C" int func_004155F0(unsigned char *a, int *out, char *addr)
{
    B3_RETAIL_FRAME(0x30);
    if (addr != 0)
        strncpy(addr, BP(a, 0x6C0), 0xFF);
    if (out != 0)
        *out = BW(a, 0x8C0);
    return (BW(a, 0x8C0) & 0x100) ? -1 : 0;
}

// The searched-user slot i (0x27 bytes at +0x9C4), none for i of 0x14 or more or an empty slot.
// 0x00415650
extern "C" unsigned char *func_00415650(unsigned char *a, int i)
{
    if (!(i < 0x14))
        return 0;
    if (*(signed char *)(a + 0x9C4 + 0x27 * i) == 0)
        return 0;
    return a + 0x27 * i + 0x9C4;
}

// The presence settings cleared: +0x4D8, +0x1D4's and +0x2D4's first bytes.
// 0x00415680
extern "C" void func_00415680(unsigned char *a)
{
    BW(a, 0x4D8) = 0;
    BB(a, 0x1D4) = 0;
    BB(a, 0x2D4) = 0;
}

// The product text (+0x1D4, 0x100 bytes) set when there is a presence text (+0x4E4).
// 0x00415690
extern "C" void func_00415690(unsigned char *a, char *text)
{
    B3_RETAIL_FRAME(0x10);
    if (*(signed char *)(a + 0x4E4) != 0)
        TagFieldDupl(BP(a, 0x1D4), 0x100, text);
}

// +0x4D4 set.
// 0x004156C0
extern "C" void func_004156C0(unsigned char *a, int v)
{
    BW(a, 0x4D4) = v;
}

// A presence field set (the tag of three bytes at most two characters: 0 when it is empty, one character, or three; or the value
// is empty): the tag in the status text (+0x2D4, 0x100 bytes) set to the value.
// 0x004156C8
extern "C" int BuddyApiPresDiff(unsigned char *a, char *value, char *tag)
{
    B3_RETAIL_FRAME(0x10);
    if (tag[0] == 0)
        return 0;
    if (tag[1] == 0)
        return 0;
    if (tag[2] != 0)
        return tag[2];
    if (value[0] == 0)
        return 0;
    return TagFieldSetString(BP(a, 0x2D4), 0x100, tag, value);
}

// +0x4D8 set.
// 0x00415718
extern "C" void func_00415718(unsigned char *a, int v)
{
    BW(a, 0x4D8) = v;
}

// The extra text (+0x3D4, 0x80 bytes) set.
// 0x00415720
extern "C" int BuddyApiPresExtra(unsigned char *a, char *text)
{
    B3_RETAIL_FRAME(0x10);
    return TagFieldDupl(BP(a, 0x3D4), 0x80, text);
}

// The presence record (+0x454, 0x80 bytes) rebuilt from the resource name and the show text of state up (the name of status 0
// for 6 or more) and sent (_BuddyApiPresSend) when its time has come: the time (+0x4DC) is now + t when it is 0; a changed
// state (+0x4E0) sends at once. 0.
// 0x00415748
extern "C" int BuddyApiPresSend(unsigned char *a, char *name, int up, int t)
{
    B3_RETAIL_FRAME(0x80);
    unsigned int now = func_00403720();
    char *show;
    char *rec = BP(a, 0x454);
    show = (unsigned int)up < 6 ? _BuddyApi_Status[up] : _BuddyApi_Status[0];
    BB(a, 0x454) = 0;
    TagFieldSetString(rec, 0x80, D_004E2470, name);
    TagFieldSetString(rec, 0x80, D_004E2480, show);
    if (BW(a, 0x4DC) == 0)
        BU(a, 0x4DC) = now + t;
    if (BW(a, 0x4E0) != up) {
        BW(a, 0x4E0) = up;
        BU(a, 0x4DC) = now;
    }
    if (!(now < BU(a, 0x4DC)))
        _BuddyApiPresSend(a);
    return 0;
}

// A chat message sent ('SEND').
// 0x00415850
extern "C" int func_00415850(unsigned char *a, char *rec, BuddyEvFn cb, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x10);
    return _BuddyApiSendMsg(a, 0x53454E44, rec, cb, arg, timeout);
}

// A message broadcast ('BRDC').
// 0x00415890
extern "C" int func_00415890(unsigned char *a, char *rec, BuddyEvFn cb, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x10);
    return _BuddyApiSendMsg(a, 0x42524443, rec, cb, arg, timeout);
}

// The event callback (+0x8D0) and its argument (+0x8CC) set.
// 0x004158D0
extern "C" void func_004158D0(unsigned char *a, BuddyEvFn fn, void *arg)
{
    BCB(a)->ev_arg = arg;
    BCB(a)->ev_fn = fn;
}

// The buddy callback (+0x8E8) and its argument (+0x8EC) set.
// 0x004158E0
extern "C" void func_004158E0(unsigned char *a, BuddyBudFn fn, void *arg)
{
    BCB(a)->bud_arg = arg;
    BCB(a)->bud_fn = fn;
}

// ---------------------------------------------------------------------------------------------------------------------
// group 3: BuddyApiUpdate and the two ops left (0x4158F0-0x416A48)


// ProtoAriesPeek's body pointer (a word in the frame).
struct BuddyUpBody {
    char *body;
};

// Time passes for BuddyApi: the name lookup polled (resolved: connected to, AUTH sent; failed: state 2; the lookup freed),
// a reconnect timer or a slow connect handled (state 7 / 3), the presence sent when it is due (state 5), the transaction of
// slot 0 timed out, the slots' callbacks told -4 when the connection is down (state 3 or 6), then every frame the session
// holds taken: traced, chat (RECV), replies (SEND, BRDC, RADD / RADM, RDEL / RDEM, RRSP, GRSP / GRVK, GINV, EPST, EPGT,
// USCH, PADD, PDEL), the server's own (PING answered, connect / disconnect, AUTH, ADMN), the roster (RGET, ROST, RNOT, PGET,
// GNOT) and the search (USER). Returns the time it started at.
// 0x004158F0
extern "C" unsigned int BuddyApiUpdate(unsigned char *a)
{
    B3_RETAIL_FRAME(0x170);
    HLBEvent *ev = B3_FRAME_LOCAL(HLBEvent, 0x20);        // [C sp+0x20: the event handed to callbacks; +4 and +8 are the frame's kind and code]
    char *tbuf = B3_FRAME_LOCAL(char, 0x00);              // [C sp+0x00: ADMN's TYPE, 0x20 bytes; the names of RADD's replies]
    char *buf2 = B3_FRAME_LOCAL(char, 0x40);              // [C sp+0x40: EPGT's ENAB text, 0x64 bytes]
    BuddyUpBody *bb = B3_FRAME_LOCAL(BuddyUpBody, 0xB0);  // [C sp+0xB0]
    unsigned int old_dirty = BU(a, 0xCF8);
    unsigned int now = func_00403720();
    int s3, kind, code, i, n, id;
    char *host, *h0;
    BuddySlot *sl;
    void **slot;
    unsigned char *e;
    ProtoAriesUpdate(*(ProtoAriesRef **)(a + 0x0C));
    memset(ev, 0, 0x18);
    if (BCB(a)->conn_fn != 0 && BOBJ(a) != 0) {
        s3 = BOBJ(a)->done_fn(BOBJ(a));
        if (s3 != 0) {
            if (s3 > 0) {
                host = BP(a, 0x24);
                h0 = host;
                if (host[0] == 0x2A)
                    h0 = BP(a, 0x25);
                ProtoAriesConnect(*(ProtoAriesRef **)(a + 0x0C), h0, BOBJ(a)->addr, BW(a, 0x18));
                if (h0 != host)
                    func_00403610(*(ProtoAriesRef **)(a + 0x0C), 1);
                func_00412798(a, D_004D06D0, host, BW(a, 0x18));
                _BuddyApiTransact(a, 0x41555448, BP(a, 0x5B0));
            } else {
                func_00413318(a, 2);
                if (BW(a, 0x1A8) == 0)
                    BCB(a)->conn_fn = 0;
            }
            BOBJ(a)->free_fn(BOBJ(a));
            BOBJ(a) = 0;
        }
    }
    if (BW(a, 0x14) != 0 && BU(a, 0x14) < now) {
        if (BW(a, 0x10) == 7) {
            func_00412798(a, D_004D06E8);
            _BuddyApiReconnect(a, 1);
        } else {
            func_00413318(a, 3);
            if (BW(a, 0x1A8) == 0)
                BCB(a)->conn_fn = 0;
        }
    }
    if (BW(a, 0x10) == 5) {
        if (BW(a, 0x4DC) != 0 && !(now < BU(a, 0x4DC)))
            _BuddyApiPresSend(a);
        if (BW(a, 0x10) == 5 && BSLOT(a, 0)->fn != 0) {
            if (BSLOT(a, 0)->deadline != 0 && BSLOT(a, 0)->deadline < now) {
                BSLOT(a, 0)->deadline = 0;
                ProtoAriesUnconnect(*(ProtoAriesRef **)(a + 0x0C));
                func_00412798(a, D_004D0718, 0);
                func_00413318(a, 3);
            }
        }
    }
    if (BW(a, 0x10) == 6 || BW(a, 0x10) == 3) {
        for (i = 0; i < 9; i++) {
            sl = BSLOT(a, i);
            if (sl->fn != 0) {
                ev->kind = sl->type;
                ev->result = -4;
                sl->fn(a, ev, sl->arg);
                sl->fn = 0;
            }
        }
        if (BW(a, 0x10) == 3)
            _BuddyApiReconnect(a, 1);
    }
    for (;;) {
        if (ProtoAriesPeek(*(ProtoAriesRef **)(a + 0x0C), &ev->code4, &ev->result, &bb->body) < 0)
            break;
        ev->text = bb->body;
        if (BW(a, 0x9BC) != 0)
            func_00412808(a, D_004E2560, ev);
        kind = ev->code4;
        if (kind == 0x52454356) {   // 'RECV'
            if (BCB(a)->ev_fn != 0)
                _BuddyApiRecv(a, ev);
        }
        kind = ev->code4;
        if (kind == 0x53454E44) {   // 'SEND'
            if (BSLOT(a, 2)->fn != 0) {
                ev->kind = 0x73656E64;
                BSLOT(a, 2)->fn(a, ev, BSLOT(a, 2)->arg);
                BSLOT(a, 2)->fn = 0;
            }
        }
        kind = ev->code4;
        if (kind == 0x42524443) {   // 'BRDC'
            if (BSLOT(a, 4)->fn != 0) {
                ev->kind = 0x62726463;
                BSLOT(a, 4)->fn(a, ev, BSLOT(a, 4)->arg);
                BSLOT(a, 4)->fn = 0;
            }
        }
        kind = ev->code4;
        code = ev->result;
        if (kind == -1 && code == -1)
            func_00413318(a, 5);
        kind = ev->code4;
        if (kind == 0x50494E47)   // 'PING'
            ProtoAriesSend(*(ProtoAriesRef **)(a + 0x0C), 0x50494E47, ev->result, ev->text, -1);
        kind = ev->code4;
        if (kind == -1 && ev->result == (int)0xFEFEFEFE) {
            int was = BW(a, 0x10);
            func_00413318(a, 6);
            if (was == 5) {
                func_00412798(a, D_004D0740);
                _BuddyApiReconnect(a, 0);
            }
        }
        kind = ev->code4;
        if (kind == 0x41555448) {   // 'AUTH'
            BW(a, 0x14) = 0;
            if (ev->result != 0) {
                ev->kind = 0x61757468;
                BCB(a)->conn_fn(a, ev, BCB(a)->conn_arg);
                if (ev->result == 0x6E657477 || ev->result == 0x62736F64) {
                    BuddyApiDisconnect(a);
                    func_00412798(a, D_004D0778);
                    _BuddyApiReconnect(a, 0);
                }
            } else {
                TagFieldGetString(TagFieldFind(ev->text, D_004E2490), BP(a, 0xCFC), 0x64, D_004E2420);
                ev->kind = 0x61757468;
                BCB(a)->conn_fn(a, ev, BCB(a)->conn_arg);
            }
        }
        kind = ev->code4;
        if (kind == 0x41444D4E) {   // 'ADMN'
            TagFieldGetString(TagFieldFind(ev->text, D_004E24F0), tbuf, 0x1F, D_004E2420);
            if (strcasecmp(tbuf, D_004E2568) == 0)
                func_00413318(a, 6);
            if (BCB(a)->ev_fn != 0) {
                ev->kind = 0x61646D6E;
                BCB(a)->ev_fn(a, ev, BCB(a)->ev_arg);
            }
        }
        kind = ev->code4;
        if (kind == 0x52474554) {   // 'RGET'
            if (TagFieldGetNumber(TagFieldFind(ev->text, D_004E24C0), 0) == 2) {
                n = TagFieldGetNumber(TagFieldFind(ev->text, D_004E2570), 0);
                BW(a, 0x8DC) = n;
                if (n == 0)
                    BW(a, 0xCF8) = 1;
            }
        }
        kind = ev->code4;
        if (kind == 0x524F5354) {   // 'ROST'
            if (BLIST(a) != 0) {
                if (_BuddyApiHandleROSTMsg(a, ev) == 2) {
                    n = BW(a, 0x8DC) - 1;
                    BW(a, 0x8DC) = n;
                    if (n == 0)
                        BW(a, 0xCF8) = 1;
                }
            }
        }
        kind = ev->code4;
        if (kind == 0x524E4F54) {   // 'RNOT'
            if (BLIST(a) != 0) {
                if (_BuddyApiHandleRNOTMsg(a, ev) == 0)
                    DispListDirty(BLIST(a), 1);
            }
        }
        kind = ev->code4;
        if (kind == 0x50474554) {   // 'PGET'
            if (BLIST(a) != 0)
                _BuddyApiHandlePGETMsg(a, ev);
        }
        kind = ev->code4;
        if (kind == 0x52414444 || kind == 0x5241444D) {   // 'RADD', 'RADM'
            if (BLIST(a) != 0) {
                ev->kind = 0x61646475;
                id = TagFieldGetNumber(TagFieldFind(ev->text, D_004E24C0), 0);
                BSLOT(a, 0)->deadline = 0;
                for (i = 0; (e = (unsigned char *)DispListIndex(BLIST(a), i)) != 0; i++) {
                    if ((BFLAGS(e) & 0x10000) == 0)
                        continue;
                    if (BW(e, 0xFC) != id)
                        continue;
                    if (ev->result == 0) {
                        TagFieldGetString(TagFieldFind(ev->text, D_004E2578), tbuf, 0x20, D_004E2420);
                        _BuddyApiTruncUsername(tbuf);
                        if (tbuf[0] != 0 && strlen(tbuf) < 0x21) {
                            slot = (void **)HashStrDel(BHASH(a), (char *)e);
                            TagFieldDupl((char *)e, 0x21, tbuf);
                            HashStrAdd(BHASH(a), (char *)e, slot);
                        }
                        if (BSLOT(a, 0)->fn != 0) {
                            ev->result = 0;
                            ev->text = (char *)e;
                            BSLOT(a, 0)->fn(a, ev, BSLOT(a, 0)->arg);
                        }
                        BW(e, 0xFC) = 0;
                        BFLAGS(e) ^= 0x10000;
                    } else {
                        if (ev->result == 0x626C636B)   // 'blck'
                            ev->result = 0;
                        else if (ev->result == 0x66756C6C)   // 'full'
                            ev->result = -5;
                        else
                            ev->result = -2;
                        if (BSLOT(a, 0)->fn != 0) {
                            ev->text = (char *)e;
                            BSLOT(a, 0)->fn(a, ev, BSLOT(a, 0)->arg);
                        }
                        slot = (void **)HashStrDel(BHASH(a), (char *)e);
                        DispListDel(BLIST(a), slot);
                        BFN(a)->release(e);
                    }
                    break;
                }
                DispListDirty(BLIST(a), 1);
            }
        }
        kind = ev->code4;
        if (kind == 0x50414444) {   // 'PADD'
            if (BSLOT(a, 0)->fn != 0) {
                if (ev->text == 0)
                    BSLOT(a, 0)->deadline = 0;
                else if (*(signed char *)ev->text == 0)
                    BSLOT(a, 0)->deadline = 0;
            }
        }
        kind = ev->code4;
        if (kind == 0x5044454C) {   // 'PDEL'
            if (BSLOT(a, 1)->fn != 0) {
                if (ev->text == 0)
                    BSLOT(a, 1)->deadline = 0;
                else if (*(signed char *)ev->text == 0)
                    BSLOT(a, 1)->deadline = 0;
            }
        }
        kind = ev->code4;
        if (kind == 0x5244454C || kind == 0x5244454D) {   // 'RDEL', 'RDEM'
            ev->kind = 0x64656C75;
            func_00413920(a, ev, 1);
        }
        kind = ev->code4;
        if (kind == 0x52525350) {   // 'RRSP'
            ev->kind = 0x696E7674;
            func_00413920(a, ev, 6);
        }
        kind = ev->code4;
        if (kind == 0x47525350 || kind == 0x4752564B) {   // 'GRSP', 'GRVK'
            ev->kind = 0x67696E76;
            func_00413920(a, ev, 7);
        }
        kind = ev->code4;
        if (kind == 0x47494E56) {   // 'GINV'
            ev->kind = 0x67696E76;
            func_00413920(a, ev, 8);
        }
        kind = ev->code4;
        if (kind == 0x474E4F54) {   // 'GNOT'
            if (func_00413EE0(a, ev) == 0) {
                if (BLIST(a) != 0)
                    DispListDirty(BLIST(a), 1);
            }
        }
        kind = ev->code4;
        if (kind == 0x45505354) {   // 'EPST'
            ev->kind = 0x65707374;
            func_00413920(a, ev, 5);
        }
        kind = ev->code4;
        if (kind == 0x45504754) {   // 'EPGT'
            if (TagFieldGetNumber(TagFieldFind(ev->text, D_004E24C0), 0) == 4 && ev->result == 0) {
                BW(a, 0x8C0) &= 0xFFFFFEFF;
                TagFieldGetString(TagFieldFind(ev->text, D_004E2540), BP(a, 0x6C0), 0xFF, D_004E2420);
                TagFieldGetString(TagFieldFind(ev->text, D_004E2548), buf2, 0x64, D_004E2420);
                if (strcasecmp(buf2, D_004E2550) == 0)
                    BW(a, 0x8C0) |= 1;
            }
        }
        kind = ev->code4;
        if (kind == 0x55534348) {   // 'USCH'
            if (TagFieldGetNumber(TagFieldFind(ev->text, D_004E24C0), 0) == 3) {
                if (ev->result != 0) {
                    if (ev->result == 0x73757372) {   // 'susr'
                        BW(a, 0x9C0) = 0;
                    } else {
                        ev->kind = 0x75736572;
                        if (BSLOT(a, 3)->fn != 0)
                            BSLOT(a, 3)->fn(a, ev, BSLOT(a, 3)->arg);
                        BSLOT(a, 3)->fn = 0;
                    }
                } else {
                    BW(a, 0x9C0) = TagFieldGetNumber(TagFieldFind(ev->text, D_004E2570), 0);
                }
            }
        }
        kind = ev->code4;
        if (kind == 0x55534552) {   // 'USER'
            if (_BuddyApiHandleSearchedUserMsg(a, ev) == 0)
                BW(a, 0x9C0) = BW(a, 0x9C0) - 1;
        }
        if (BW(a, 0x9C0) == 0) {
            if (BSLOT(a, 3)->fn != 0) {
                ev->code4 = 0;
                ev->kind = 0x75736572;
                ev->result = 0;
                ev->text = 0;
                BSLOT(a, 3)->fn(a, ev, BSLOT(a, 3)->arg);
                BSLOT(a, 3)->fn = 0;
            }
        }
        ProtoAriesRecv(*(ProtoAriesRef **)(a + 0x0C), 0, 0, 0, 0);
    }
    if (BW(a, 0xCF8) != 0 && old_dirty == 0 && BLIST(a) != 0)
        DispListDirty(BLIST(a), 1);
    if (BCB(a)->list_fn != 0) {
        if (DispListOrder(BLIST(a)) > 0) {
            ev->code4 = 0;
            ev->kind = 0x726F7374;
            ev->text = (char *)BLIST(a);
            ev->result = 0;
            BCB(a)->list_fn(a, ev, BCB(a)->list_arg);
        }
    }
    return now;
}

// A game-invite style answer to a roster request (op 0 accept: flag 2 and 'RRSP' Y, 1 refuse: the flag dropped, 2 block 'RDEM', 3 'RRSP'
// B): callback slot 6 (slot 1 for 2), the answer sent (func_00413BA8), then the entry's flags changed as the op says. -3 for
// another op; the answer's result when it failed.
// 0x004165E0
extern "C" int func_004165E0(unsigned char *a, unsigned char *e, int op, BuddyEvFn cb, void *arg, int timeout)
{
    B3_RETAIL_FRAME(0x70);
    char *answer = _MapResponseToAnswer[op];
    int kind = 0x52525350, pres = 0, id, r, fl;
    id = _BuddyApiSetCallback(a, op == 2 ? 1 : 6, cb, arg, timeout);
    if (op == 1 || op == 3) {
    } else if (op == 0) {
        pres = 1;
    } else if (op == 2) {
        kind = 0x5244454D;
    } else {
        return -3;
    }
    r = func_00413BA8(a, (char *)e, kind, answer, pres, id);
    if (r != 0)
        return r;
    if (op == 1) {
        _BuddyApiDeleteIfNeeded(a, (char *)e, 0x40000);
        return r;
    }
    if (op == 0) {
        fl = BFLAGS(e);
        if ((fl & 0x40000) == 0)
            return r;
        BFLAGS(e) = (fl & 0xFFFBFFFF & 0xFFF7FFFF) | 4;
        return r;
    }
    if (op == 2) {
        _BuddyApiDeleteIfNeeded(a, (char *)e, 0x80000);
        return r;
    }
    if (op == 3) {
        fl = BFLAGS(e);
        if ((fl & 0x40000) == 0)
            return r;
        BFLAGS(e) = (fl & 0xFFFBFFFF) | 0x200;
        return r;
    }
    return r;
}

// A game invite answered (resp 0: flag 4 set on the buddy; 1 and 4: flags cleared with a mask; 2: 'GRVK' and, for a buddy, the
// mask; else -3): callback slot 7; 'GRSP' (or 'GRVK' without a buddy test) sent through func_00413BA8, a revoke built
// by hand (USER, RSRC, ID, TITL, SESS = game). The send's result, or 0 for a revoke.
// 0x00416798
extern "C" int BuddyApiRespondGame(unsigned char *a, unsigned char *e, int resp, BuddyEvFn cb, void *arg, int timeout, int game)
{
    B3_RETAIL_FRAME(0x170);
    char *rec = B3_FRAME_LOCAL(char, 0x00);   // [C sp+0x00: 0xFA bytes at least]
    char *answer = _MapResponseToAnswer[resp];
    int kind = 0x47525350, id;
    if (resp == 1 || resp == 4) {
        BFLAGS(e) &= 0xFBBD73F7;
    } else if (resp == 0) {
        BFLAGS(e) |= 8;
    } else if (resp == 2) {
        kind = 0x4752564B;
        if (e != 0)
            BFLAGS(e) &= 0xFBBD73F7;
    } else {
        return -3;
    }
    id = _BuddyApiSetCallback(a, 7, cb, arg, timeout);
    if (kind != 0x4752564B)
        return func_00413BA8(a, (char *)e, kind, answer, 0, id);
    rec[0] = 0;
    if (e != 0)
        TagFieldSetString(rec, 0xFA, D_004E2460, (char *)e);
    TagFieldSetString(rec, 0xFA, D_004E2470, BP(a, 0x128));
    TagFieldSetNumber(rec, 0xFA, D_004E24C0, id);
    TagFieldSetString(rec, 0xFA, D_004E2490, BP(a, 0xCFC));
    TagFieldSetNumber(rec, 0xFA, D_004E2530, game);
    _BuddyApiTransact(a, 0x4752564B, rec);
    return 0;
}

// A kind of message as the roster's op number: 'send' and 'brdc' 7, 'addu' 2, 'delu' 3, the number 1 itself 1, 'user' 6, 'epst' 8,
// 'invt' and 'ginv' 9, else 0xA.
// 0x00416990
extern "C" int _msgTypeToOp(int kind)
{
    if (kind == 0x73656E64 || kind == 0x62726463)
        return 7;
    if (kind == 0x61646475)
        return 2;
    if (kind == 0x64656C75)
        return 3;
    if (kind == 1)
        return 1;
    if (kind == 0x75736572)
        return 6;
    if (kind == 0x65707374)
        return 8;
    if (kind == 0x696E7674)
        return 9;
    return kind == 0x67696E76 ? 9 : 10;
}
