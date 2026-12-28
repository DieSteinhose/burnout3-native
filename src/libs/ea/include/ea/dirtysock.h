// EA DirtySock (EE side, as retail SLUS-21050 links it): the declarations our C port shares (online 0a).
//
// Written in the decomp's style (raw pointers, `extern` guest globals) so that tools/decomp2host turns it into host
// code at retail's layouts. Function names are the decomp's (assembly/asm/ea/dirtysock.s; EA's own names where the
// program keeps them, func_<addr> otherwise). Every extern "C" function is declared here once, so all units agree on
// its kinds (tools/native/decl_check.py).
#ifndef EA_DIRTYSOCK_H
#define EA_DIRTYSOCK_H

// A calendar date as TagField's time helpers fill it (the C library's struct tm order, 0x24 bytes) [C _SecsToTime
// 0x40E948 writes +0 sec, +4 min, +8 hour, +0xC mday, +0x10 mon, +0x14 year - 1900, +0x1C yday, +0x20 isdst].
struct DirtyTm {
    int sec;
    int min;
    int hour;
    int mday;
    int mon;
    int year;
    int wday;
    int yday;
    int isdst;
};

// ---- LobbyApi helpers (lobbymisc.cpp)
extern "C" unsigned int LobbyTime(void);
extern "C" int LobbyZone(void);
extern "C" int func_0040B268(char *name);
extern "C" int LobbyNameCmp(char *a, char *b);
extern "C" int func_0040B328(char *text, char *name);

// ---- TagField (tagfield.cpp): "NAME=value" records separated by the divider (a newline by default)
extern "C" char *_ParseNumber(char *str, int *out, int maxdigits);
extern "C" DirtyTm *_SecsToTime(DirtyTm *tm, unsigned int secs);
extern "C" unsigned int _TimeToSecs(DirtyTm *tm);
extern "C" int _EncodeBinary7(char *out, int outlen, unsigned char *src, int n);
extern "C" int _DecodeBinary7(char *out, int outlen, char *src);
extern "C" char *_TagFieldNametag(char *rec, char *out, char *name);
extern "C" int _TagFieldInsert(char *buf, int len, char *rec);
extern "C" int func_0040F120(int divider);
extern "C" void func_0040F130(char *buf, int divider);
extern "C" char *TagFieldFind(char *buf, char *tag);
extern "C" char *TagFieldFind2(char *buf, char *prefix, char *tag);
extern "C" char *TagFieldFindIdx(char *buf, char *tag, int index);
extern "C" char *TagFieldSkip(char *buf);
extern "C" int TagFieldDelete(char *buf, char *tag);
extern "C" int TagFieldRename(char *buf, int len, char *tag, char *name);
extern "C" int TagFieldDupl(char *out, int len, char *src);
extern "C" int func_0040F7B0(char *buf, char *out, int outlen);
extern "C" int func_0040F8B8(char *buf, int len, char *str);
extern "C" int func_0040F978(char *buf, int len);
extern "C" int TagFieldSetNumber(char *buf, int len, char *name, int value);
extern "C" int TagFieldSetFlags(char *buf, int len, char *name, int flags);
extern "C" int TagFieldSetAddress(char *buf, int len, char *name, unsigned int addr);
extern "C" int TagFieldSetToken(char *buf, int len, char *name, int token);
extern "C" int TagFieldSetString(char *buf, int len, char *name, char *str);
extern "C" int TagFieldSetBinary(char *buf, int len, char *name, unsigned char *data, int n);
extern "C" int TagFieldSetBinary7(char *buf, int len, char *name, unsigned char *data, int n);
extern "C" int TagFieldSetStructure(char *buf, int len, char *name, unsigned char *data, int size, char *fmt);
extern "C" int TagFieldSetCrypt(char *buf, int len, char *name, char *key, char *str);
extern "C" int TagFieldSetEpoch(char *buf, int len, char *name, unsigned int secs);
extern "C" int TagFieldSetDate(char *buf, int len, char *name, int year, int month, int day, int hour, int min, int sec,
                               int adjust);
extern "C" int TagFieldSetPackedDate(char *buf, int len, char *name, int date, int time, int adjust);
extern "C" int func_00410800(char *buf, int len, char *name, char *src);
extern "C" int TagFieldSetMerge(char *buf, int len, char *src);
extern "C" char *func_00410C28(char *buf, int unused, char *out, int outlen, char *def);
extern "C" int TagFieldGetNumber(char *str, int def);
extern "C" int TagFieldGetFlags(char *str, int def);
extern "C" unsigned int TagFieldGetAddress(char *str, unsigned int def);
extern "C" int TagFieldGetToken(char *str, int def);
extern "C" int TagFieldGetDelim(char *str, char *out, int outlen, char *def, int index, int delim);
extern "C" int TagFieldGetString(char *str, char *out, int outlen, char *def);
extern "C" int TagFieldGetBinary(char *str, char *out, int outlen);
extern "C" int TagFieldGetStructure(char *str, unsigned char *out, int size, char *fmt);
extern "C" int TagFieldGetCrypt(char *str, char *out, int outlen, char *key, char *def);
extern "C" unsigned int TagFieldGetEpoch(char *str, unsigned int def);
extern "C" int TagFieldGetDate(char *str, int *year, int *month, int *day, int *hour, int *min, int *sec, int adjust);
extern "C" int TagFieldGetPackedDate(char *str, int *date, int *time, int adjust);
extern "C" int func_00411EE0(char *a, char *b, int unused);
extern "C" char *func_00411FA8(char *buf, char *out, int outlen);

// ---- the socket helpers (dirtynet.cpp); a sockaddr is 16 bytes: +0 family, +2 port, +4 address (big end first)
extern "C" int SockaddrCompare(unsigned char *a, unsigned char *b);
extern "C" int SockaddrInSetAddrText(unsigned char *sa, char *text);
extern "C" char *SockaddrInGetAddrText(unsigned char *sa, char *out, int outlen);
extern "C" int func_00400060(int v);
extern "C" unsigned int SocketHtonl(unsigned int v);
extern "C" int func_004000B0(int v);
extern "C" unsigned int SocketNtohl(unsigned int v);
extern "C" char *SocketInAddrGetText(unsigned int addr);
extern "C" unsigned int SocketInTextGetAddr(char *text);
extern "C" int SockaddrInParse(unsigned char *sa, char *text);
extern "C" int SockaddrInParse2(int *addr, int *port, int *port2, char *text);
extern "C" unsigned int NetTick(void);
extern "C" int NetCompare(unsigned char *a, unsigned char *b, int n);
extern "C" int DirtyAddrToHostAddr(unsigned char *out, int len, char *text);
extern "C" int DirtyAddrFromHostAddr(char *out, unsigned int *in);
extern "C" int func_00400530(char *fmt, ...);   // the library's debug printf (not ported: the platform answers it)

// ---- the RPC layer to DRTYSCKF.IRX (not ported yet: retail code, the platform's boundary; see protoaries.cpp)
// A stub's bind context: RpcBind looks the service function up once and keeps it here [C RpcBind 0x4012A8: +0 the
// binding's index (or -1), +4 service, +8 function, +0xC the binding's serial].
struct RpcBindCtx {
    int index;
    int service;
    int function;
    int serial;
};
extern "C" int RpcBind(RpcBindCtx *bind, int service, int function);
extern "C" int func_004011E0(RpcBindCtx *bind, int mode, int handle, int arg, void *send, int sendlen, void *recv,
                             int recvlen, unsigned int done, unsigned int done_arg);
extern "C" unsigned int RpcElapsed(void);
// the rest of the RPC layer the stubs call [C their uses]: RpcStartEE loads the IRX and starts the RPC thread (< 0: it
// failed), RpcSync waits until every call made so far is answered, RpcDone delivers the answered calls' callbacks,
// RpcStopEE stops the IRX; func_00401BC0 is the "started" flag (_alive) RpcStartEE sets.
extern "C" int RpcStartEE(int flags);
extern "C" int RpcSync(void);
extern "C" void RpcDone(void);
extern "C" int RpcStopEE(void);
extern "C" int func_00401BC0(void);
// the game's allocator for DirtySock (CGtLobbyPS2DirtySock, native)
extern "C" void *RpcAlloc(int size);
extern "C" void RpcFree(void *p);
// Sony's kernel cache calls
extern "C" void SyncDCache(void *start, void *end);
extern "C" void InvalidDCache(void *start, void *end);
extern "C" void FlushCache(int op);

// ---- ProtoAries, the EE side of the IRX's `sess` service (protoaries.cpp)
// A session [C ProtoAriesCreate 0x402AC8, ProtoAriesPeek 0x4032F8; names L]: 0x9C bytes, then the address block and
// the receive buffer in the same allocation.
struct ProtoAriesRef {
    int id;               // +0x00 the IRX's session handle (0: its create failed)
    unsigned char *addr;  // +0x04 32 bytes, 64-aligned: +0 the peer's sockaddr, +0x10 the listen sockaddr
    int pending;          // +0x08 a receive is outstanding
    int off;              // +0x0C read offset in rbuf
    int count;            // +0x10 bytes the IRX put in rbuf
    int size;             // +0x14 rbuf's size
    unsigned char *rbuf;  // +0x18 the receive buffer (addr + 0x40)
};
extern "C" ProtoAriesRef *ProtoAriesCreate(int size);
extern "C" void ProtoAriesDestroy(ProtoAriesRef *ref);
extern "C" int ProtoAriesConnect(ProtoAriesRef *ref, char *name, unsigned int addr, int port);
extern "C" int ProtoAriesUnconnect(ProtoAriesRef *ref);
extern "C" int ProtoAriesListen(ProtoAriesRef *ref, unsigned int addr, int port);
extern "C" int func_00402F68(ProtoAriesRef *ref);
extern "C" int ProtoAriesStatus(ProtoAriesRef *ref, int sel);
extern "C" void ProtoAriesUpdate(ProtoAriesRef *ref);
extern "C" int ProtoAriesSend(ProtoAriesRef *ref, int kind, int code, char *body, int len);
extern "C" int func_004032D8(int a0, int a1, int a2, int a3, int t0, int t1, int t2, int len, ProtoAriesRef *ref);
extern "C" int ProtoAriesPeek(ProtoAriesRef *ref, int *kind, int *code, char **body);
extern "C" int ProtoAriesRecv(ProtoAriesRef *ref, int *kind, int *code, char *out, int max);
extern "C" int func_00403610(ProtoAriesRef *ref, int on);
extern "C" int func_00403690(ProtoAriesRef *ref, unsigned char *key, int len);
extern "C" unsigned int func_00403720(void);
extern "C" int func_00403740(int a0, int a1, int a2, int result, int t0, int t1, int t2, int t3, int *state);

// ---- NetConn, the EE side of the IRX's `netw` service (netconn.cpp)
// An idle handler [C NetConnIdle 0x401E30: fn(ref, NetTick()) for each of the 16 slots at D_01EBD050].
struct NetConnIdleSlot {
    void (*fn)(void *, unsigned int);
    void *ref;
};
extern "C" char *func_00401BC8(void);
extern "C" unsigned int func_00401D20(void);
extern "C" int func_00401D40(void (*fn)(void *, unsigned int), void *ref);
extern "C" int func_00401DC8(void (*fn)(void *, unsigned int), void *ref);
extern "C" void NetConnIdle(void);
extern "C" void func_00401ED8(void);
extern "C" int NetConnStartup(char *params);
extern "C" int NetConnQuery(char *name, void *out, int count);
extern "C" int NetConnConnect(unsigned char *config, int unused);
extern "C" int func_004022E8(int sel, void *buf, int len);
extern "C" int NetConnDisconnect(void);
extern "C" int NetConnShutdown(int flags);
extern "C" void NetConnSleep(int ms);
extern "C" int func_00402A60(int arg);

// ---- ProtoHttp, the `htps` stubs (protohttp.cpp)
// [C func_00403768 0x403768, func_004039E0 0x4039E0, the callback func_00403740; names L]: 0x5C bytes, then the
// 64-aligned receive buffer of 0x1000 bytes in the same allocation.
struct ProtoHttpRef {
    int id;               // +0x00 the IRX's handle
    int pending;          // +0x04 a `data` call is outstanding
    int off;              // +0x08 read offset in buf
    int count;            // +0x0C bytes the IRX put in buf
    int size;             // +0x10 buf's size (0x1000)
    int result;           // +0x14 the last `data` result (<= 0), 0 while data comes
    unsigned char *buf;   // +0x18
};
extern "C" ProtoHttpRef *func_00403768(void);
extern "C" void func_00403830(ProtoHttpRef *ref);
extern "C" void func_004038A0(ProtoHttpRef *ref);
extern "C" int func_004038A8(ProtoHttpRef *ref, char *url, int arg);
extern "C" int func_00403950(ProtoHttpRef *ref, int sel);
extern "C" int func_004039E0(ProtoHttpRef *ref, char *out, int min, int max);
extern "C" int func_00403B58(ProtoHttpRef *ref, char *url, char *body);

// ---- ProtoMangle, the `mngl` stubs (protomangle.cpp); a session is the IRX's handle
extern "C" int func_00403C30(char *a, int port, char *b, char *c);
extern "C" int func_00403D38(int id);
extern "C" int func_00403DA0(int id, int arg, char *text);
extern "C" void func_00403E20(int id);
extern "C" int func_00403E28(int id, int *addr, int *port);
extern "C" int func_00403F00(int id, unsigned int kind, int value);

// ---- ProtoPing, the `ping` stubs (protoping.cpp)
// [C func_00403F98 0x403F98, ProtoPingResponse 0x404288, the callback func_00404270; names L]: 0x14 bytes, then the
// 64-aligned 0x800-byte receive buffer in the same 0x854-byte allocation.
struct ProtoPingRef {
    int count;            // +0x00 bytes received (-1 while the first `resp` is outstanding)
    int pending;          // +0x04 a `resp` call is outstanding
    unsigned int time;    // +0x08 when the last `resp` was started (RpcElapsed), 0: none since the last response
    int id;               // +0x0C the IRX's handle
    unsigned char *buf;   // +0x10 a 0x28-byte header (+0x18 a word ProtoPingResponse returns), then the data
};
extern "C" ProtoPingRef *func_00403F98(void);
extern "C" void func_00404038(ProtoPingRef *ref);
extern "C" int func_004040A8(ProtoPingRef *ref, unsigned int addr, void *data, int len);
extern "C" int ProtoPingRequest2(ProtoPingRef *ref, char *addr, void *data, int len);
extern "C" int func_004041D8(ProtoPingRef *ref, unsigned int addr, void *data, int len);
extern "C" int func_00404270(int a0, int a1, int a2, int a3, int t0, int t1, int t2, int len, ProtoPingRef *ref);
extern "C" int ProtoPingResponse(ProtoPingRef *ref, void *data, int *len, void *hdr);

// ---- ProtoName, the `name` stubs (protoname.cpp)
// A name lookup [C _SocketLookup 0x4045A0, ProtoNameSync 0x404690]: 0x5C bytes from RpcAlloc; the caller polls it
// through its own function pointers (done until it returns non-zero, then free).
struct SocketLookup {
    int status;                         // +0x00 the `done` reply: > 0 resolved, < 0 failed, 0 still looking
    unsigned int addr;                  // +0x04 the `addr` reply (host order) once resolved
    int (*done_fn)(SocketLookup *);     // +0x08 _SocketLookupDone
    void (*free_fn)(SocketLookup *);    // +0x0C _SocketLookupFree
    unsigned char pad_10[0x48];
    int id;                             // +0x58 the IRX's handle
};
extern "C" int _SocketLookupDone(SocketLookup *lk);
extern "C" void _SocketLookupFree(SocketLookup *lk);
extern "C" SocketLookup *_SocketLookup(char *name, int timeout);
extern "C" SocketLookup *ProtoNameAsync(char *name, int timeout);
extern "C" unsigned int ProtoNameSync(char *name, int timeout);

// ---- the lobby's allocator (the game's CGtLobbyPS2DirtySock side, native) and LobbyMSort (not ported yet)
extern "C" void *LobbyAlloc(int size);
extern "C" void func_0033C890(void *p);   // LobbyFree [L]
extern "C" void LobbyMSort(void *ref, void *base, int count, int size, int (*cmp)(void *, void *, void *));

// ---- DispList (displist.cpp) [C DispListCreate 0x40A218 .. DispListDataGet 0x40A7E8; names L]
struct DispList {
    int size;              // +0x00 slots of the next block (grow 0), or the average's other half
    int grow;              // +0x04 a block's slots as a percentage of the count (0: size)
    int changed;           // +0x08 changes since the last DispListOrder
    int dirty;             // +0x0C
    int avail;             // +0x10 free slots
    int shown;             // +0x14 entries that passed the filter (the index's first ones)
    int count;             // +0x18 entries
    void *filt_arg;        // +0x1C
    void *filt_ref;        // +0x20
    int (*filt)(void *, void *, void *);            // +0x24 filt(ref, arg, data) > 0: shown
    void *sort_arg;        // +0x28
    void *sort_ref;        // +0x2C
    int (*sort)(void *, void *, void *, void *);    // +0x30 sort(ref, arg, a, b)
    void *data;            // +0x34 the decision
    void **free;           // +0x38 free slots (each links the next)
    void **blocks;         // +0x3C slot blocks (word 0 links the next)
    void ***index;         // +0x40 slot pointers
};
extern "C" int DispListExpand(DispList *d);
extern "C" int DispListCompare(DispList *d, void ***a, void ***b);
extern "C" DispList *DispListCreate(int first, int size, int grow);
extern "C" void DispListDestroy(DispList *d);
extern "C" void DispListClear(DispList *d);
extern "C" void **DispListAdd(DispList *d, void *data);
extern "C" void DispListSet(DispList *d, void **e, void *data);
extern "C" void *DispListGet(DispList *d, void **e);
extern "C" void *DispListDelByIndex(DispList *d, int i);
extern "C" void *DispListDel(DispList *d, void **e);
extern "C" int DispListCount(DispList *d);
extern "C" int func_0040A5D0(DispList *d);
extern "C" void *DispListIndex(DispList *d, int i);
extern "C" void DispListSort(DispList *d, void *ref, void *arg, int (*sort)(void *, void *, void *, void *));
extern "C" void DispListFilt(DispList *d, void *ref, void *arg, int (*filt)(void *, void *, void *));
extern "C" int DispListChange(DispList *d, int inc);
extern "C" int DispListDirty(DispList *d, int inc);
extern "C" int DispListOrder(DispList *d);
extern "C" void func_0040A7E0(DispList *d, void *data);
extern "C" void *DispListDataGet(DispList *d);

// ---- Hasher (hasher.cpp) [C HasherCreate 0x40A7F0 .. HasherEnum 0x40B048; names L]: chained buckets of 12-byte
// entries from blocks (word 0 of a block links the blocks; the entries follow its first 12 bytes)
struct HashEntry {
    HashEntry *next;       // +0x0 (also the free list's link)
    void *data;            // +0x4
    unsigned int key;      // +0x8 a text's address (HashStr*) or a number (HashNum*): a word, as numbers are no
                           // addresses
};
struct Hasher {
    int count;             // +0x00 entries
    int cursor;            // +0x04 HasherFlush's bucket
    int enum_i;            // +0x08 HasherEnum's next bucket
    HashEntry *enum_e;     // +0x0C HasherEnum's next entry
    int nbuckets;          // +0x10
    HashEntry **buckets;   // +0x14
    void **blocks;         // +0x18
    HashEntry *free;       // +0x1C
    int (*cmp)(void *, void *);   // +0x20 the text keys' compare (0: equal), func_0040AB38 by default
};
extern "C" Hasher *HasherCreate(int entries, int buckets);
extern "C" void HasherDestroy(Hasher *h);
extern "C" void func_0040A8F0(Hasher *h, int (*cmp)(void *, void *));
extern "C" void func_0040A8F8(Hasher *h);
extern "C" int HasherExpand(Hasher *h, int n);
extern "C" void *HasherFlush(Hasher *h);
extern "C" int func_0040AAC0(Hasher *h);
extern "C" int HashStrHash(Hasher *h, char *key);
extern "C" int func_0040AB38(unsigned char *a, unsigned char *b);
extern "C" int HashStrAdd(Hasher *h, char *key, void *data);
extern "C" void *HashStrReplace(Hasher *h, char *key, void *data);
extern "C" void *HashStrFind(Hasher *h, char *key);
extern "C" void *HashStrDel(Hasher *h, char *key);
extern "C" int HashNumAdd(Hasher *h, int key, void *data);
extern "C" void *func_0040AF00(Hasher *h, int key, void *data);
extern "C" void *HashNumFind(Hasher *h, int key);
extern "C" void *HashNumDel(Hasher *h, int key);
extern "C" void HasherEnumInit(Hasher *h);
extern "C" void *HasherEnum(Hasher *h, unsigned int *key);

// ---- LobbyApi's accessors and helpers (lobbyapi_info.cpp); the LobbyApi state is reached at retail's offsets
extern "C" int func_00409990(unsigned char *ref);
extern "C" unsigned char *LobbyApiGetUserInfo(unsigned char *ref, char *name);
extern "C" unsigned char *LobbyApiGetUserSetInfo(unsigned char *ref, char *name);
extern "C" void func_00409AC8(void);
extern "C" unsigned int LobbyApiGetTick(unsigned char *ref);
extern "C" void LobbyApiColor(unsigned char *out, int c);
extern "C" void func_00409B60(unsigned char *ref, int sel, int value);
extern "C" char *_CheatParseHex(char *s, unsigned int *out);
extern "C" char *_CheatParseRange(char *s, unsigned int *lo, unsigned int *hi);
extern "C" void CheatCalcResponse(char *challenge, int len, unsigned char *out, int outlen);
extern "C" void _LobbyBuildTrophyEncodeString(void);
extern "C" int LobbyApiCheckRoomEntry(int *rules, int *user);
extern "C" int LobbyApiGetTrophyCount(char *rec);
extern "C" int LobbyApiGetTrophies(char *rec, unsigned char *out, int max);
extern "C" char *LobbyApiGetTrophyEncodeString(void);
// ---- PingManager (pingmanager.cpp) [C PingManagerCreate 0x40B558 .. PingManagerInvalidateCache 0x40BB70; names L]:
// one shared table (a reference count) of addresses being pinged through a ProtoPing session, 32 bytes a record
struct PingRecord {
    char addr[0x14];         // +0x00 the address as text, compared as 20 bytes (memcmp)
    unsigned short ping;     // +0x14 the last ping in ms (0..0xFFF), or a state bit: 0x8000 send, 0x4000 sent, 0x2000
                             // timed out
    unsigned char sent;      // +0x16 the clock when last sent
    unsigned char used;      // +0x17 the clock when last asked for (the LRU's age)
    void (*cb)(char *addr, int ping, void *arg);   // +0x18 called on a reply (or a timeout: ping 0x2000)
    void *arg;               // +0x1C
};
struct PingManager {
    int max;                 // +0x00 records
    int count;               // +0x04 records in use
    unsigned char clock;     // +0x08 seconds, wrapping
    unsigned char pad_09[3];
    unsigned int ms;         // +0x0C NetTick of the clock's last second
    unsigned int last;       // +0x10 NetTick of the last request sent
    void (*server_cb)(char *addr, int ping, void *arg);   // +0x14 the server ping's (func_0040BA88)
    void *server_arg;        // +0x18
    ProtoPingRef *pp;        // +0x1C
    PingRecord rec[1];       // +0x20 max of them
};
extern "C" int _PingManagerFindRecordByAddress(PingManager *pm, char *addr);
extern "C" int _PingManagerFindRecordLRU(PingManager *pm);
extern "C" void _PingManagerInvalidateRecord(PingManager *pm, PingRecord *rec);
extern "C" void _PingManagerUpdateTimer(PingManager *pm, unsigned int now);
extern "C" int _PingManagerGetPing(int ping);
extern "C" PingManager *PingManagerCreate(int max);
extern "C" void PingManagerDestroy(PingManager *pm);
extern "C" void PingManagerUpdate(PingManager *pm);
extern "C" int PingManagerPingAddress(PingManager *pm, char *addr, void (*cb)(char *, int, void *), void *arg);
extern "C" int func_0040BA88(PingManager *pm, unsigned int addr, void (*cb)(char *, int, void *), void *arg);
extern "C" int PingManagerInvalidateAddress(PingManager *pm, char *addr);
extern "C" void PingManagerInvalidateCache(PingManager *pm);

// ---- LobbyApi's core (lobbyapi.cpp): the state LobbyApiCreate allocates (0x15F8 bytes) [C each use; names L]
// An event as LobbyApi hands it to the callbacks [C _LobbyApiGlobalCallback 0x404D88: type < 6; the callers' fields].
struct LobbyEvent {
    int id;                  // +0x00 a request's id (its callback), else 0
    int type;                // +0x04 2 a list changed, 3 the connection, 4 the room
    int kind;                // +0x08 a message kind ('disc', 'conn', 'move', 'ping', ...) or a list's index
    int code;                // +0x0C a reply's code, the disconnect reason
    void *data;              // +0x10 the body, a DispList, the room name
};
struct LobbyApiRef;
// A request waiting for its reply (or a ping, or a one-shot callback's holder) [C _LobbyApiNewRequest 0x404798]
struct LobbyRequest {
    char addr[0x14];         // +0x00 a ping's address text
    int id;                  // +0x14 the serial (or the one-shot callback's id)
    int kind;                // +0x18 the request's kind ('ping', 'once', ...)
    unsigned int time;       // +0x1C when queued (the IRX's ms)
    int pad_20;
    int deadline;            // +0x24 a ping's (the IRX's ms)
    int pad_28[2];
    char name[0x20];         // +0x30 a ping's name
    void (*cb)(LobbyApiRef *, LobbyEvent *, void *);      // +0x50
    void *arg;               // +0x54
    LobbyRequest *next;      // +0x58
};
struct LobbyCallback {       // a callback slot (32 at +0x1108)
    int type;                // -1: free
    void (*fn)(LobbyApiRef *, LobbyEvent *, void *);
    void *arg;
};
struct LobbyList {           // a display list (16 at +0xF60): 0 rooms, 1 the room's users, 2 ranks, 3 buddies [L]
    Hasher *hash;            // +0x00 by name (or by key: the rooms)
    DispList *list;          // +0x04 the records
    void (*fn)(LobbyApiRef *, LobbyEvent *, void *);   // +0x08 a type-2 event when the list's order changes
    void *arg;               // +0x0C
    int pad_10;
};
struct LobbyApiRef {
    ProtoAriesRef *aries;    // +0x0000
    PingManager *ping;       // +0x0004
    int state;               // +0x0008 'init' 'rdir' 'conn' 'skey' 'idle' 'auth' 'acct' 'offl' 'term' [C]
    int deadline;            // +0x000C the IRX's ms by which a reply must come
    unsigned int last;       // +0x0010 the tick of the last update
    unsigned int icmp_next;  // +0x0014 the server ping's next time (NetTick)
    int icmp_ping;           // +0x0018 its last result (-1: none)
    int icmp_fails;          // +0x001C its timeouts in a row
    int ping_user;           // +0x0020 the room user pinged next
    int conn_timeout;        // +0x0024
    int itim;                // +0x0028
    int rtim;                // +0x002C a request's timeout
    char key[0x10];          // +0x0030 the password key (first byte 0: TagFieldSetCrypt with the mask)
    char params[0x100];      // +0x0040 LobbyApiCreate's record
    char autd[0x200];        // +0x0140
    char perd[0x200];        // +0x0340
    char conf[0x804];        // +0x0540 the `news` config (NAME=7)
    char user[0x14];         // +0x0D44
    unsigned char self[0x1B0];   // +0x0D58 the own user record (the name at +8)
    int room;                // +0x0F08
    int rflg;                // +0x0F0C
    char roomname[0x24];     // +0x0F10
    int rules[11];           // +0x0F34 the user's side of LobbyApiCheckRoomEntry
    LobbyList lists[16];     // +0x0F60
    int port;                // +0x10A0
    unsigned int addr;       // +0x10A4 the slave's address (0: the redirector's)
    int port0;               // +0x10A8 the redirector's port
    int sess;                // +0x10AC
    char mask[0x40];         // +0x10B0
    int extn;                // +0x10F0
    int locl;                // +0x10F4
    int more;                // +0x10F8
    int snap_10FC;           // +0x10FC
    int snap_1100;           // +0x1100
    int slot;                // +0x1104
    LobbyCallback cbs[32];   // +0x1108
    LobbyRequest *queue;     // +0x1288
    int pings;               // +0x128C pings queued
    void *dbg_arg;           // +0x1290
    void (*dbg)(void *arg, char *text);   // +0x1294 the debug output (func_004046F0)
    int serial;              // +0x1298
    unsigned int epoch;      // +0x129C seconds
    unsigned int tick;       // +0x12A0
    unsigned int ms;         // +0x12A4
    unsigned char sets[4][0xBC];   // +0x12A8 the user sets
    int serv[8];             // +0x1598
    char server[0x40];       // +0x15B8 the redirector's address text
};
extern "C" int func_004046F0(LobbyApiRef *ref, char *fmt, ...);   // the debug printf (varargs: retail code)
extern "C" LobbyRequest *_LobbyApiNewRequest(LobbyApiRef *ref, int kind, unsigned int cb, void *arg);
extern "C" LobbyRequest *_LobbyApiEnqueueRequestCallback(LobbyApiRef *ref, int kind, unsigned int cb, void *arg);
extern "C" int _LobbyApiDequeueRequestCallback(LobbyApiRef *ref, LobbyRequest *out, int kind);
extern "C" int _LobbyApiDequeuePingRequest(LobbyApiRef *ref, LobbyRequest *out, void *unused, int key, int now);
extern "C" void _LobbyApiClearQueue(LobbyApiRef *ref);
extern "C" void func_00404C10(LobbyApiRef *ref, int kind);
extern "C" void _LobbyApiPopul(LobbyApiRef *ref, int key, int count);
extern "C" void _LobbyApiGlobalCallback(LobbyApiRef *ref, LobbyEvent *ev);
extern "C" void _LobbyApiOneShotCB(LobbyApiRef *ref, LobbyEvent *ev, void *req);
extern "C" int _LobbyApiSetOneShotCB(LobbyApiRef *ref, int type, unsigned int cb, void *arg);
extern "C" int _LobbyApiCancelOneShotCB(LobbyApiRef *ref, int id);
extern "C" void _LobbyApiUpdateDispLists(LobbyApiRef *ref);
extern "C" int func_00405000(void *ref, void *a, void *b);
extern "C" void _LobbyApiPingManagerCallback(char *addr, int ping, void *ref);
extern "C" void _LobbyApiUpdatePing(LobbyApiRef *ref);
extern "C" void func_00405330(char *addr, int ping, void *ref);
extern "C" int _LobbyApiPingServer(LobbyApiRef *ref);
extern "C" void _LobbyApiResetServerIcmpPingState(LobbyApiRef *ref);
extern "C" void _LobbyApiProcessRoomChange(LobbyApiRef *ref, int id, char *name, int count, int flags);
extern "C" void _LobbyApiExtractUserSet(unsigned char *out, char *rec);
extern "C" void _LobbyApiConfigCallback(LobbyApiRef *ref, LobbyEvent *ev, void *arg);
extern "C" LobbyApiRef *LobbyApiCreate(char *params, void *dbg_arg, unsigned int dbg);
extern "C" void LobbyApiDestroy(LobbyApiRef *ref);
extern "C" void LobbyApiDisconnect(LobbyApiRef *ref, int reason);
extern "C" int LobbyApiSetCallback(LobbyApiRef *ref, int type, unsigned int fn, void *arg);
extern "C" int LobbyApiClearCallback(LobbyApiRef *ref, int id);
extern "C" int LobbyApiConnect(LobbyApiRef *ref, char *server, int port, unsigned int cb, void *arg, int timeout);
extern "C" int func_00405C50(LobbyApiRef *ref, int itim);
extern "C" DispList *func_00405C60(LobbyApiRef *ref, int i, unsigned int fn, void *arg);
extern "C" DispList *func_00405D00(LobbyApiRef *ref, int i, unsigned int fn, void *arg);
extern "C" void LobbyApiListFree(LobbyApiRef *ref, int i, DispList *list);
extern "C" int LobbyApiListAdd(LobbyApiRef *ref, int i, unsigned char *rec);
extern "C" int LobbyApiListDel(LobbyApiRef *ref, int i, char *name);
extern "C" void *LobbyApiListFindByName(LobbyApiRef *ref, int i, char *name);
extern "C" void *LobbyApiListFindByKey(LobbyApiRef *ref, int i, int key);
extern "C" int func_00406160(LobbyApiRef *ref, int start, int end);
extern "C" int LobbyApiInfoInt(LobbyApiRef *ref, int sel);
extern "C" void *LobbyApiInfoPtr(LobbyApiRef *ref, int sel);
extern "C" int LobbyApiRequestCB(LobbyApiRef *ref, int kind, char *body, unsigned int cb, void *arg);
extern "C" int LobbyApiCancelCB(LobbyApiRef *ref, int id);
extern "C" int LobbyApiPing(LobbyApiRef *ref, char *name, char *addr, int timeout, unsigned int cb, void *arg);
extern "C" void func_00406920(LobbyApiRef *ref, LobbyEvent *ev);
extern "C" int LobbyApiRerank(LobbyApiRef *ref, int max);
extern "C" int func_00406C70(LobbyApiRef *ref, int limit, int mask, int value, char *prefix, int def);
extern "C" int LobbyApiRoomEntry(LobbyApiRef *ref, unsigned char *room);
extern "C" void LobbyApiUpdate(LobbyApiRef *ref);
extern "C" void LobbyApiExtractPlayRecord(unsigned char *out, char *rec);
extern "C" void LobbyApiExtractUserRecord(unsigned char *out, char *rec);
// ---- LobbyApi's statbook (statbook.cpp) [C _LobbyStatbookCreate 0x40E440, its callbacks; names L]: 0x2C bytes, then
// the row table (8 bytes a row) in the same allocation
struct LobbyStatbookRow {
    unsigned char *data;     // +0x0 the row's stats, 0x20 bytes each (see statbook.cpp)
    int loaded;              // +0x4 its `sdta` reply came
};
struct LobbyStatbook {
    LobbyApiRef *ref;        // +0x00 the lobby its requests go through
    int flags;               // +0x04 bit 1: a view is loaded
    int pending;             // +0x08 1 a view request, 2 a row request outstanding
    int result;              // +0x0C 0, or the last reply's error (-1 .. -7)
    unsigned char *cols;     // +0x10 the view's columns (0x68 bytes each: +0 PARAMS, +4 WIDTHS, +8 the name, +0x38
                             // the description), then the rows' stats
    LobbyStatbookRow *rows;  // +0x14 (this block + 0x2C)
    char view[0xC];          // +0x18 the view's name
    unsigned short ncols;    // +0x24
    unsigned short nrows;    // +0x26
    unsigned short row;      // +0x28 the row asked for
    unsigned short pad_2a;
};
extern "C" void func_0040DF40(LobbyStatbook *sb, unsigned char *base);
extern "C" void _LobbyStatbookViewCb(LobbyApiRef *ref, LobbyEvent *ev, void *arg);
extern "C" void _LobbyStatbookRowCb(LobbyApiRef *ref, LobbyEvent *ev, void *arg);
extern "C" LobbyStatbook *_LobbyStatbookCreate(LobbyApiRef *ref, int nrows);
extern "C" void func_0040E500(LobbyStatbook *sb);
extern "C" void func_0040E508(LobbyStatbook *sb);
extern "C" int func_0040E538(LobbyStatbook *sb, char *name);
extern "C" int func_0040E638(LobbyStatbook *sb, unsigned int row, char *name);
extern "C" int func_0040E738(LobbyStatbook *sb, unsigned int row);
extern "C" char *func_0040E770(LobbyStatbook *sb, unsigned int col);
extern "C" char *func_0040E7A0(LobbyStatbook *sb, unsigned int col);
extern "C" int func_0040E7D0(LobbyStatbook *sb, unsigned int col);
extern "C" char *func_0040E800(LobbyStatbook *sb, unsigned int row, unsigned int col, char *out, int outlen);
extern "C" int func_0040E880(LobbyStatbook *sb, unsigned int col);
extern "C" int func_0040E8B0(LobbyStatbook *sb);
// ---- LobbyApi's rank snapshots (ranksnap.cpp) [C _LobbyRankSnapCb 0x40C078, func_0040BC58 .. func_0040DA90; names L]:
// the leaderboards the game's ranking pages read (CGtLobbyPS2DirtySock, GetRankingData 0x336950): a category tree
// (`cate`: channels, their views, the boards, 0x28 / 0x28 / 0x48 bytes an entry) and four snapshots of a chosen board
// (`snap`: the rows as display list 6-9 of the lobby, the columns), kept in a ring by the board's id.
struct RankEntry {           // a channel (level 0) or a view (level 1) [C func_0040CAC0, func_0040CB98]
    char name[0x20];
    void *sub;               // +0x20 its children (RankEntry, or RankLeaf for a view's)
    int count;               // +0x24
};
struct RankLeaf {            // a board (level 2) [C func_0040CCC0, func_0040CF88]
    char name[0x20];
    int id;                  // +0x20 the board's id (the ring slot is id % 4)
    int vals[8];             // +0x24 its values (the request's parameters)
    int nvals;               // +0x44
};
struct RankSnap;
struct RankSlot {            // one snapshot (4 at +0x50 of a RankSnap), 0xB0 bytes
    RankSnap *snap;          // +0x00
    char desc[0x20];         // +0x04 the board's description
    unsigned char *cols;     // +0x24 its columns, 0x84 bytes each (+0 name, +0x20 description, +0x60 parameter, +0x80 width)
    DispList *list;          // +0x28 the rows (the lobby's list 6 + slot)
    int seq;                 // +0x2C the request's serial, -1 once all rows are in
    unsigned char pad_30[0x68];
    unsigned short nc;       // +0x98 columns
    unsigned short nrows;    // +0x9A rows the board has
    unsigned short nfix;     // +0x9C columns that do not scroll
    unsigned short sel0;     // +0x9E what the snapshot was asked for: the channel,
    unsigned int hash;       // +0xA0 the names' hash,
    unsigned short sel1;     // +0xA4 the view,
    unsigned short sel2;     // +0xA6 the board,
    unsigned short chan;     // +0xA8 its id,
    short from;              // +0xAA the first row,
    short count;             // +0xAC the row count,
    short nnames;            // +0xAE and the names looked for
};
struct RankSnap {            // 0x310 bytes
    LobbyApiRef *ref;        // +0x00
    unsigned char pad_04[0xC];
    void (*cb)(RankSnap *, LobbyEvent *, void *);   // +0x10 the request's callback
    void *arg;               // +0x14
    int flags;               // +0x18 bit 0 the category tree is loaded, bit 1 a board is chosen
    int state;               // +0x1C 1 a `cate` request, 2 a `snap` request outstanding
    RankEntry *cats;         // +0x20 the tree (channels, then views, then boards, in one block)
    RankSlot *slots;         // +0x24 (this block + 0x50)
    int nslots;              // +0x28 4
    int ncats;               // +0x2C channels
    int sel0;                // +0x30 the chosen channel, view and board (-0x5A: none, a search)
    int sel1;                // +0x34
    int sel2;                // +0x38
    int chan;                // +0x3C the chosen board's id (the slot is chan % nslots)
    int seq;                 // +0x40 the last request's serial
    int reqid;               // +0x44 its LobbyApiRequestCB id
    int result;              // +0x48 0, or the last reply's error (-4 .. -9)
    unsigned short col;      // +0x4C the first scrolling column shown
    unsigned short row;      // +0x4E the first row shown
};
extern "C" void func_0040BBD0(PingManager *pm, char *addr);
extern "C" void func_0040BC58(LobbyApiRef *ref, LobbyEvent *ev, RankSnap *snap);
extern "C" void func_0040C000(LobbyApiRef *ref, LobbyEvent *ev, RankSlot *slot);
extern "C" void _LobbyRankSnapCb(LobbyApiRef *ref, LobbyEvent *ev, RankSnap *snap);
extern "C" unsigned int func_0040C448(unsigned int seed, unsigned char *s);
extern "C" int func_0040C490(RankSnap *snap, int prev, int v, int limit);
extern "C" void func_0040C528(RankSnap *snap, unsigned int idx);
extern "C" int func_0040C5D0(RankSnap *snap, RankSlot *slot, int from, int count, char **names, int n);
extern "C" void func_0040C6A8(RankSnap *snap, RankSlot *slot, int from, int count, char **names, int n);
extern "C" RankSnap *func_0040C748(LobbyApiRef *ref);
extern "C" void func_0040C848(RankSnap *snap);
extern "C" int func_0040C8A8(RankSnap *snap, char *name, void (*cb)(RankSnap *, LobbyEvent *, void *), void *arg);
extern "C" int func_0040C9D0(RankSnap *snap, int kind);
extern "C" int func_0040CAA0(RankSnap *snap);
extern "C" RankEntry *func_0040CAC0(RankSnap *snap, int i0, char *out, int n);
extern "C" int func_0040CB48(RankSnap *snap, int i0);
extern "C" RankEntry *func_0040CB98(RankSnap *snap, int i0, int i1, char *out, int n);
extern "C" int func_0040CC58(RankSnap *snap, int i0, int i1);
extern "C" RankLeaf *func_0040CCC0(RankSnap *snap, int i0, int i1, int i2, char *out, int n);
extern "C" int func_0040CDB8(RankSnap *snap, int i0, int i1, int i2);
extern "C" void func_0040CF08(RankSnap *snap, int all);
extern "C" int func_0040CF88(RankSnap *snap, unsigned int i, int *out);
extern "C" int func_0040D020(RankSnap *snap, int unused, int from, int count, char **names, int n,
                             void (*cb)(RankSnap *, LobbyEvent *, void *), void *arg);
extern "C" char *func_0040D3A8(RankSnap *snap);
extern "C" int func_0040D3F0(RankSnap *snap);
extern "C" int func_0040D450(RankSnap *snap, unsigned int i);
extern "C" char *func_0040D4D0(RankSnap *snap, unsigned int i, char *out, int n);
extern "C" char *func_0040D568(RankSnap *snap, unsigned int i, char *out, int n);
extern "C" char *func_0040D600(RankSnap *snap, unsigned int i, char *out, int n);
extern "C" int func_0040D698(RankSnap *snap, unsigned int row, int *out);
extern "C" int func_0040D730(RankSnap *snap);
extern "C" char *func_0040D7A0(RankSnap *snap, int which, unsigned int row, char *out, int n);
extern "C" int func_0040D8D0(RankSnap *snap, int col, int row);
extern "C" int func_0040D990(RankSnap *snap, unsigned int col);
extern "C" int func_0040DA18(RankSnap *snap, unsigned int row);
extern "C" int func_0040DA90(RankSnap *snap, int shown, int which);
// ---- Crypt (crypt.cpp)
extern "C" void _MD5Transform(unsigned char *md5);
extern "C" void CryptSSC2Init(unsigned char *ctx, char *key, int keylen, int n);
extern "C" void CryptSSC2Apply(unsigned char *ctx, unsigned char *data, int len);
extern "C" void CryptSSC2StringEncrypt(char *out, int outlen, char *in, char *key, int keylen, int iter);
extern "C" void CryptSSC2StringDecrypt(char *out, int outlen, char *in, char *key, int keylen, int iter);
extern "C" void CryptMD5Init(unsigned char *md5);
extern "C" void CryptMD5Update(unsigned char *md5, unsigned char *data, int len);
extern "C" void CryptMD5Final(unsigned char *md5, unsigned char *out, int len);

// ---- DirtyElf / DirtyDnas (dirtyelf.cpp) [C DirtyElfInit 0x41C448 and the uses; names L]: the DNAS module's ELF loader
struct DirtyElfDesc {        // a patch table's descriptor
    unsigned int *table;     // +0 the table (words, -1 at its end)
    char *name;              // +4 the module's symbol the table is for
};
struct DirtyElfPatch {       // a patch table as _DirtyElfSetPatchTable makes it
    unsigned int size;       // +0 its bytes
    unsigned int base;       // +4 the module's symbol (an EE address)
    unsigned int *src;       // +8 the table
};
struct DirtyElf {            // 0x2C bytes
    unsigned char *image;    // +0x00 the module's ELF image
    unsigned int size;       // +0x04
    unsigned char *text;     // +0x08 the first named section's data (the one relocated first)
    unsigned int text_size;  // +0x0C
    unsigned char *syms;     // +0x10 the symbols (16 bytes each)
    unsigned int nsyms;      // +0x14
    unsigned char *names;    // +0x18 the symbol names
    DirtyElfDesc desc1;      // +0x1C the imports' table and symbol
    DirtyElfDesc desc2;      // +0x24 the exports'
};
extern "C" int _DirtyElfValidateHeader(unsigned char *image);
extern "C" unsigned char *_DirtyElfGetSectionByNum(DirtyElf *ctx, int n);
extern "C" unsigned char *_DirtyElfGetSectionByName(DirtyElf *ctx, char *name);
extern "C" unsigned int _DirtyElfGetSectionOffset(DirtyElf *ctx, unsigned int shndx);
extern "C" void _DirtyElfCalcPatchTableSize(DirtyElfPatch *p);
extern "C" int _DirtyElfSetPatchTable(DirtyElf *ctx, DirtyElfPatch *p, DirtyElfDesc *desc);
extern "C" unsigned int _DirtyElfPatchAddr(DirtyElfPatch *p, unsigned int addr);
extern "C" void _DirtyElfRelocateSection(DirtyElf *ctx, char *name, char *relname, DirtyElfPatch *p);
extern "C" void DirtyElfInit(DirtyElf *ctx, unsigned int *imports, char *imports_name, unsigned int *exports, char *exports_name);
extern "C" int DirtyElfParse(DirtyElf *ctx, unsigned char *image, unsigned int size);
extern "C" int DirtyElfRelocate(DirtyElf *ctx);
extern "C" void DirtyElfShrink(DirtyElf *ctx);
extern "C" void DirtyElfUnload(DirtyElf *ctx);
extern "C" unsigned int DirtyElfGetSymbolAddrByIndex(DirtyElf *ctx, int index, char *name);
extern "C" unsigned int DirtyElfGetSymbolAddrByName(DirtyElf *ctx, char *name);
extern "C" int DirtyDnasInit(unsigned char *image, unsigned int size);
extern "C" unsigned int DirtyDnasShrink(void);
extern "C" void DirtyDnasShutdown(void);

// ---- BuddyApi / HLBApi's list wrappers (buddylist.cpp)
struct BuddyRoster {         // the roster as _signalBuddyListChanged reaches it [C]
    unsigned char pad_00[0x24];
    void *arg;               // +0x24
    void (*cb)(BuddyRoster *, int, int, void *);   // +0x28 called with (roster, 5, 0, arg)
    unsigned char pad_2c[0x14];
    int changed;             // +0x40
};
struct BuddyListOps {        // the owner's functions [C _listItemDestroy: +4 frees]
    void *pad_00;
    void (*free)(void *);    // +0x04
};
extern "C" void _signalBuddyListChanged(BuddyRoster *r);
extern "C" DispList *_listCreate(void);
extern "C" int _listGetCount(DispList *d);
extern "C" int _listIsDirty(DispList *d);
extern "C" void _listDestroy(DispList *d);
extern "C" void **_listItemAdd(DispList *d, void *data);
extern "C" void *_listItemGetByIndex(DispList *d, int i);
extern "C" void _listItemDestroy(BuddyListOps *ops, DispList *d, int i);

// ---- HLBApi's roster, its buddies and messages (hlbroster.cpp)
struct HLBRoster;
struct HLBEvent;
struct Utf8Range;
typedef void (*HLBOpCb)(HLBRoster *, int, int, void *);   // a pending op's or the connect callback
typedef void (*HLBEventCb)(void *, HLBEvent *, HLBRoster *);   // what BuddyApi calls with an event and the roster
struct HLBud {               // a buddy of the roster: the BuddyApi entry's HLB side (0x14 bytes) [C _constructHLBud]
    unsigned char *api;      // +0x00 the BuddyApi entry (0x108 bytes: name +0, flags +0xF8, this buddy +0x100)
    short seen;              // +0x04 set to 1 when a message is added
    short f6;                // +0x06 in the group
    short f8;
    unsigned short flags;    // +0x0A
    DispList *msgs;          // +0x0C the messages (HLBMsg items)
    HLBRoster *roster;       // +0x10
};
struct HLBMsg {              // a message item (0x18 bytes): the event's head, its text copied [C _HLBMsgListAddMsg]
    int w0;
    int w4;
    int w8;
    unsigned int time;       // +0x0C
    unsigned int flags;      // +0x10 (bit 0: ...)
    char *text;              // +0x14
};
struct HLBEvent {            // what BuddyApi's callbacks are given (kind, code, result, text) [C _HLBOpCallback]
    int kind;                // +0x00 four characters
    int code4;               // +0x04
    int result;              // +0x08
    int pad_0C;
    int pad_10;
    char *text;              // +0x14
};
struct HLBRoster {           // HLBApiCreate's block (0xC8 bytes) [C each use]
    void *(*alloc)(int);     // +0x00
    void (*free)(void *);    // +0x04
    unsigned char *api;      // +0x08 BuddyApi's reference
    int pad_0C;
    int op;                  // +0x10 the op state (-1: none)
    int up;                  // +0x14
    DispList *buddies;       // +0x18 BuddyApi entries
    void *msg_arg;           // +0x1C
    void (*msg_cb)(HLBRoster *, HLBEvent *, void *);   // +0x20
    void *change_arg;        // +0x24
    void (*change_cb)(HLBRoster *, int, int, void *);  // +0x28
    void *op_arg;            // +0x2C
    HLBOpCb op_cb;           // +0x30 the pending op's callback (one shot)
    void *conn_arg;          // +0x34
    HLBOpCb conn_cb;         // +0x38
    int state;               // +0x3C the connect state
    int changed;             // +0x40
    int (*sort)(void *, void *, void *, void *);   // +0x44
    void (*dbg)(void *, char *);   // +0x48
    int pad_4C;
    int msgs;                // +0x50 messages held
    unsigned int now;        // +0x54
    void (*bud_cb)(HLBRoster *, HLBud *, int, void *); // +0x58
    void *bud_arg;           // +0x5C
    void (*pget_cb)(HLBRoster *, HLBud *, int, void *);// +0x60
    void *pget_arg;          // +0x64
    unsigned int invite_at;  // +0x68
    char invite_name[0x20];  // +0x6C
    int game;                // +0x8C
    int max4;                // +0x90
    int max_temp;            // +0x94
    int max200;              // +0x98
    int max_msgs;            // +0x9C
    unsigned char pad_A0[4];
    int f_A4;                // +0xA4
    int f_A8;                // +0xA8
    int f_AC;                // +0xAC
    int pad_B0;
    int f_B4;                // +0xB4
    Utf8Range *xlat;         // +0xB8 the 8-bit text table (none: copied as it is)
    int f_BC;                // +0xBC
    int f_C0;                // +0xC0
    DispList *temp;          // +0xC4 buddies asked for before the connection came up
};
extern "C" void func_00416A48(HLBRoster *r, char *fmt, ...);   // the debug printf (varargs: retail code)
extern "C" int HLBApiGetConnectState(HLBRoster *r);
extern "C" int HLBListGetBuddyCount(HLBRoster *r);
extern "C" HLBud *HLBListGetBuddyByIndex(HLBRoster *r, int i);
extern "C" HLBud *HLBListGetBuddyByName(HLBRoster *r, char *name);
extern "C" int HLBListFlagTempBuddy(HLBRoster *r, char *name, int flag);
extern "C" void HLBMsgListDelete(HLBud *b, int i);
extern "C" void _HLBMsgListDestroy(HLBud *b);
extern "C" int func_00418FA8(HLBud *b);
extern "C" int func_00419048(HLBud *b);
extern "C" int func_004190D8(HLBud *b);
extern "C" HLBRoster *HLBApiCreate(HLBRoster *r, char *a, char *b);
extern "C" HLBRoster *func_00418898(char *a, char *b);
extern "C" HLBRoster *func_00418918(void *(*alloc)(int), void (*free)(void *), char *a, char *b);
extern "C" void func_004189B0(HLBRoster *r, void *a, void (*dbg)(void *, char *));
extern "C" void func_004189E8(HLBRoster *r, int a1, int a2, int a3, int t0, int t1, int t2, int t3, int st);
extern "C" void func_00418A78(HLBRoster *r, Utf8Range *t);
extern "C" int HLBApiInitialize(HLBRoster *r, char *a, int b, char *c);
extern "C" int HLBApiConnect(HLBRoster *r, char *a, int b, char *c, char *d);
extern "C" int func_00418B10(HLBRoster *r, HLBOpCb cb, void *arg);
extern "C" void HLBApiDisconnect(HLBRoster *r);
extern "C" void HLBApiDestroy(HLBRoster *r);
extern "C" void HLBApiUpdate(HLBRoster *r);
extern "C" int func_00418CA8(HLBRoster *r);
extern "C" DispList *func_00418D10(HLBRoster *r);
extern "C" int func_00418D88(HLBRoster *r);
extern "C" int func_00418DB8(HLBRoster *r);
extern "C" int func_00418E00(HLBRoster *r, char *name, HLBOpCb cb, void *arg);
extern "C" unsigned char *func_00418E60(HLBRoster *r, int i);
extern "C" int func_00418E80(HLBRoster *r, void (*cb)(HLBRoster *, HLBEvent *, void *), void *arg);
extern "C" int func_00418EC8(HLBRoster *r, void (*cb)(HLBRoster *, int, int, void *), void *arg);
extern "C" int func_00418F10(HLBRoster *r, void (*cb)(HLBRoster *, HLBud *, int, void *), void *arg);
extern "C" int func_00418F58(HLBRoster *r, void (*cb)(HLBRoster *, HLBud *, int, void *), void *arg);
extern "C" char *HLBBudGetName(HLBud *b);
extern "C" int HLBBudIsBlocked(HLBud *b);
extern "C" int func_00419048(HLBud *b);
extern "C" int func_00419060(HLBud *b);
extern "C" char *func_00419078(HLBud *b);
extern "C" int func_00419088(HLBud *b, int mask);
extern "C" int func_004190A8(HLBud *b);
extern "C" int func_004190C8(HLBud *b);
extern "C" int func_004190F8(HLBud *b);
extern "C" int func_00419110(HLBud *b);
extern "C" int HLBBudIsSameProduct(HLBud *b);
extern "C" void func_00419140(HLBud *b, char *out);
extern "C" void HLBBudGetPresenceExtra(HLBud *b, char *out, int n);
extern "C" int HLBBudIsNoReplyBud(HLBud *b);
extern "C" int func_004191E8(HLBud *b);
extern "C" int HLBBudGetVOIPState(HLBud *b);
extern "C" int HLBBudCanVoiceChat(HLBud *b);
extern "C" int func_00419268(HLBud *b, HLBOpCb cb, void *arg);
extern "C" HLBMsg *HLBMsgListGetMsgByIndex(HLBud *b, int i, int mark);
extern "C" HLBMsg *HLBMsgListGetFirstUnreadMsg(HLBud *b, int start, int mark);
extern "C" void HLBMsgListGetMsgText(HLBRoster *r, HLBMsg *m, char *out, int n);
extern "C" int HLBMsgListGetUnreadCount(HLBud *b);
extern "C" int HLBMsgListGetTotalCount(HLBud *b);
extern "C" void HLBMsgListDeleteAll(HLBud *b, int all);
extern "C" int HLBListGetIndexByName(HLBRoster *r, char *name);
extern "C" int HLBListBlockBuddy(HLBRoster *r, char *name, HLBOpCb cb, void *arg);
extern "C" int HLBListUnBlockBuddy(HLBRoster *r, char *name, HLBOpCb cb, void *arg);
extern "C" int HLBListMakeBuddy(HLBRoster *r, char *name, HLBOpCb cb, void *arg);
extern "C" int HLBListUnMakeBuddy(HLBRoster *r, char *name, HLBOpCb cb, void *arg);
extern "C" int func_00419950(HLBRoster *r, char *name, HLBOpCb cb, void *arg);
extern "C" int func_00419A18(HLBRoster *r, char *name, int x, HLBOpCb cb, void *arg);
extern "C" void func_00419B30(HLBRoster *r, HLBOpCb cb, void *arg);
extern "C" int func_00419B98(HLBRoster *r, char *name, HLBOpCb cb, void *arg);
extern "C" int HLBListUnFlagTempBuddy(HLBRoster *r, char *name, int flag);
extern "C" int HLBListDeleteTempBuddy(HLBRoster *r, char *name);
extern "C" void func_00419D10(HLBRoster *r, int (*sort)(void *, void *, void *, void *));
extern "C" int func_00419D18(HLBRoster *r);
extern "C" int func_00419D68(HLBRoster *r);
extern "C" int HLBListBuddyWithMsg(HLBRoster *r);
extern "C" int func_00419E10(void);
extern "C" int HLBListAddToGroup(HLBRoster *r, char *name);
extern "C" int HLBListRemoveFromGroup(HLBRoster *r, char *name);
extern "C" int HLBListClearGroup(HLBRoster *r);
extern "C" int func_00419F00(HLBRoster *r, int unused, char *msg, int clear, HLBOpCb cb, void *arg);
extern "C" int HLBApiPresenceDiff(HLBRoster *r, char *a, char *b);
extern "C" int HLBApiPresenceExtra(HLBRoster *r, char *a);
extern "C" void func_0041A0B8(HLBRoster *r, int up, char *a);
extern "C" int func_0041A0F8(HLBRoster *r, int unused, int send);
extern "C" int func_0041A178(HLBRoster *r, int hidden);
extern "C" int func_0041A1D0(HLBRoster *r, int up, int a, char *b, int t);
extern "C" int func_0041A278(HLBRoster *r, int a);
extern "C" int func_0041A2D8(HLBRoster *r);
extern "C" int func_0041A330(HLBRoster *r, char *to, char *msg, HLBOpCb cb, void *arg);
extern "C" int func_0041A588(HLBRoster *r, int a, char *b, HLBOpCb cb, void *arg);
extern "C" int func_0041A600(HLBRoster *r, int *out, char *a);
extern "C" int func_0041A658(HLBud *b);
extern "C" int func_0041A698(HLBRoster *r);
extern "C" int func_0041A6B8(HLBRoster *r, int a, int b, char *c);
extern "C" unsigned char *func_0041A6D8(HLBRoster *r);
extern "C" int HLBListAnswerGameInvite(HLBRoster *r, char *name, int resp, HLBOpCb cb, void *arg);
extern "C" void func_00416AD8(HLBRoster *r);
extern "C" void func_00416B88(HLBRoster *r, int op);
extern "C" void _HLBDestroyBuddy(HLBud *b);
extern "C" void _HLBRosterDestroy(HLBRoster *r);
extern "C" void func_00416DF0(HLBRoster *r);
extern "C" void func_00416E78(HLBRoster *r, char *name, int flags);
extern "C" void func_00416EF8(HLBRoster *r);
extern "C" void _HLBConnectCallback(void *unused, HLBEvent *ev, HLBRoster *r);
extern "C" void _HLBOpCallback(void *unused, HLBEvent *ev, HLBRoster *r);
extern "C" HLBud *_constructHLBud(HLBRoster *r, unsigned char *api);
extern "C" void func_00417460(void *unused0, void *unused1, HLBRoster *r);   // (a BuddyApi list callback)
extern "C" HLBud *func_00417530(HLBRoster *r, char *name, HLBOpCb cb, void *arg);
extern "C" HLBud *func_004175B0(HLBRoster *r, unsigned char *a, unsigned char *b);
extern "C" int _HLBListRemoveBuddy(HLBRoster *r, char *name, int flags, HLBOpCb cb, void *arg);
extern "C" int _removeFirstTempBuddy(HLBRoster *r);
extern "C" int _countBuddies(HLBRoster *r, int mask);
extern "C" void func_00417B00(HLBRoster *r);
extern "C" int _canAddBuddy(HLBRoster *r, int type);
extern "C" int _MsgListGetOldestMsgForBuddy(HLBud *b, int flag, unsigned int *out);
extern "C" int _HLBMsgListDeleteOldestMsg(HLBRoster *r, int a, int b);
extern "C" int _HLBMsgListJettisonOldMsg(HLBRoster *r);
extern "C" void _HLBMsgListAddMsg(HLBRoster *r, char *name, HLBEvent *msg);
extern "C" int _HLBListAddChangeBuddy(HLBRoster *r, char *name, int type, int flags, HLBOpCb cb, void *arg);
extern "C" void func_00418430(HLBRoster *r);
extern "C" void func_00418480(HLBRoster *r);
extern "C" int func_004184D0(void *ref, void *arg, void *x, void *y);
extern "C" void _HLBMsgCallback(void *unused, HLBEvent *ev, HLBRoster *r);
extern "C" void _HLBBuddyChangeCallback(void *unused, unsigned char *api, int kind, int flags, HLBRoster *r);

// ---- Utf8 (utf8.cpp)
// A translation table entry of _Utf8Translate: UCS-2 codes first..last map to map[code - first] (0xFF: none); a table
// ends with last == 0 [C 0x4121F0: +0 first, +4 last, +8 map].
struct Utf8Range {
    unsigned int first;
    unsigned int last;
    unsigned char *map;
};
extern "C" int _Utf8GetNumBytes(int c);
extern "C" int _Utf8DecodeToUCS2(unsigned short *out, unsigned char *in);
extern "C" int _Utf8EncodeFromUCS2(unsigned char *out, int c);
extern "C" int _Utf8Translate(unsigned char *out, Utf8Range *table, int c, int deflt);
extern "C" int Utf8Strip(char *out, int outlen, char *in);
extern "C" int Utf8Replace(char *out, int outlen, char *in, int repl);
extern "C" int Utf8StrLen(char *s);
extern "C" int Utf8EncodeFromUCS2(char *out, int outlen, unsigned short *in);
extern "C" int Utf8DecodeToUCS2(unsigned short *out, int outlen, char *in);
extern "C" int Utf8EncodeFrom8Bit(char *out, int outlen, char *in, unsigned short *table);
extern "C" int Utf8TranslateTo8Bit(char *out, int outlen, char *in, int deflt, Utf8Range *table);

// ---- retail's C library and Sony's libraries (guest code; decomp2host calls it, or the port's own C of it)
extern "C" int sprintf(char *out, const char *fmt, ...);
extern "C" int strcasecmp(const char *a, const char *b);
extern "C" int snprintf(char *out, __SIZE_TYPE__ n, const char *fmt, ...);
extern "C" int printf(const char *fmt, ...);
extern "C" char *strstr(const char *s, const char *find);
extern "C" unsigned int func_00129168(char *text, int end, int base);   // [L] strtoul (end: a char ** the callers pass as 0)
extern "C" int sceCdReadClock(unsigned char *clock);
extern "C" void sceScfGetGMTfromRTC(unsigned char *p);
extern "C" void sceScfGetLocalTimefromRTC(unsigned char *p);

// ---- BuddyApi proper (buddyapi.cpp): the state is reached at retail's offsets (see the file's head)
typedef void (*BuddyEvFn)(unsigned char *, HLBEvent *, void *);   // an event callback: (BuddyApi, event, argument)
extern "C" void func_00412798(unsigned char *a, char *fmt, ...);   // the debug printf (varargs: retail code)
extern "C" int _BuddyApiProd(unsigned char *a, unsigned int key, short *list, int n, char *out, int outlen);
extern "C" void func_00412808(unsigned char *a, char *prefix, HLBEvent *ev);
extern "C" int _BuddyApiFlagsFromAttr(unsigned char *a, HLBEvent *ev);
extern "C" void _BuddyApiTransact(unsigned char *a, int kind, char *text);
extern "C" void func_00412AA8(unsigned char *a);
extern "C" unsigned int _BuddyApiExtractRandomSeed(unsigned char *a);
extern "C" void _BuddyApiTruncUsername(char *name);
extern "C" void _BuddyApiParseResource(char *src, int n1, char *out1, int n2, char *out2);
extern "C" void _BuddyApiRecv(unsigned char *a, HLBEvent *ev);
extern "C" int _BuddyApiPresRecv(unsigned char *a, HLBEvent *ev, unsigned char *e);
extern "C" void _BuddyApiPresSend(unsigned char *a);
extern "C" int func_00413310(void);
extern "C" void func_00413318(unsigned char *a, int state);
extern "C" int _BuddyApiSetCallback(unsigned char *a, int idx, BuddyEvFn fn, void *arg, int timeout);
extern "C" int _BuddyApiHandleROSTMsg(unsigned char *a, HLBEvent *ev);
extern "C" void _BuddyApiHandlePGETMsg(unsigned char *a, HLBEvent *ev);
extern "C" void func_00413920(unsigned char *a, HLBEvent *ev, int idx);
extern "C" int _BuddyApiSendMsg(unsigned char *a, int kind, char *rec, BuddyEvFn fn, void *arg, int timeout);
extern "C" int func_00413BA8(unsigned char *a, char *user, int kind, char *answer, int pres, int id);
extern "C" unsigned char *_BuddyApiAddOrSetFlags(unsigned char *a, unsigned char *e);
extern "C" int _BuddyApiDeleteIfNeeded(unsigned char *a, char *name, int mask);
extern "C" int func_00413EE0(unsigned char *a, HLBEvent *ev);
extern "C" int BuddyApiDisconnect(unsigned char *a);
extern "C" int _BuddyApiHandleRNOTMsg(unsigned char *a, HLBEvent *ev);
extern "C" int _BuddyApiHandleSearchedUserMsg(unsigned char *a, HLBEvent *ev);
extern "C" unsigned char *BuddyApiCreate(void *(*alloc)(int), void (*release)(void *), char *name, char *res);
extern "C" void BuddyApiDestroy(unsigned char *a);
extern "C" int func_00414570(unsigned char *a);
extern "C" char *func_00414578(unsigned char *a);
extern "C" void func_00414580(unsigned char *a, void *arg, void (*dbg)(void *, char *));
extern "C" int BuddyApiConfig(unsigned char *a, char *pres, int prod, char *langs, int dots, int keep);
extern "C" int BuddyApiConnect(unsigned char *a, char *host, int port, int timeout, char *user, char *res, BuddyEvFn conn, void *conn_arg);
extern "C" int _BuddyApiReconnect(unsigned char *a, int now);
extern "C" void BuddyApiFlush(unsigned char *a);
extern "C" DispList *func_00414AD8(unsigned char *a, BuddyEvFn fn, void *arg);
extern "C" DispList *func_00414CD0(unsigned char *a);
extern "C" int _BuddyApiValidateName(unsigned char *a, char *name);
extern "C" int BuddyApiAdd(unsigned char *a, unsigned char *e, BuddyEvFn cb, void *arg, int timeout);
extern "C" int func_00414F78(unsigned char *a, unsigned char *e, BuddyEvFn cb, void *arg, int timeout);
extern "C" int func_00414FA8(unsigned char *a, unsigned char *e, BuddyEvFn cb, void *arg, int timeout, int sess);
extern "C" int func_004150B0(unsigned char *a, unsigned char *e, BuddyEvFn cb, void *arg, int timeout);
extern "C" int BuddyApiDel(unsigned char *a, unsigned char *e, BuddyEvFn cb, void *arg, int timeout);
extern "C" unsigned char *BuddyApiFind(unsigned char *a, unsigned char *name);
extern "C" int func_00415378(unsigned char *a, char *name, BuddyEvFn cb, void *arg, int timeout);
extern "C" int func_00415488(unsigned char *a, int flags, char *addr, BuddyEvFn cb, void *arg, int timeout);
extern "C" int func_004155F0(unsigned char *a, int *out, char *addr);
extern "C" unsigned char *func_00415650(unsigned char *a, int i);
extern "C" void func_00415680(unsigned char *a);
extern "C" void func_00415690(unsigned char *a, char *text);
extern "C" void func_004156C0(unsigned char *a, int v);
extern "C" int BuddyApiPresDiff(unsigned char *a, char *value, char *tag);
extern "C" void func_00415718(unsigned char *a, int v);
extern "C" int BuddyApiPresExtra(unsigned char *a, char *text);
extern "C" int BuddyApiPresSend(unsigned char *a, char *name, int up, int t);
extern "C" int func_00415850(unsigned char *a, char *rec, BuddyEvFn cb, void *arg, int timeout);
extern "C" int func_00415890(unsigned char *a, char *rec, BuddyEvFn cb, void *arg, int timeout);
typedef void (*BuddyBudFn)(unsigned char *, unsigned char *, int, int, void *);   // the buddy callback: (BuddyApi, entry, kind, flags, argument)
extern "C" void func_004158D0(unsigned char *a, BuddyEvFn fn, void *arg);
extern "C" void func_004158E0(unsigned char *a, BuddyBudFn fn, void *arg);
extern "C" unsigned int BuddyApiUpdate(unsigned char *a);
extern "C" int func_004165E0(unsigned char *a, unsigned char *e, int op, BuddyEvFn cb, void *arg, int timeout);
extern "C" int BuddyApiRespondGame(unsigned char *a, unsigned char *e, int resp, BuddyEvFn cb, void *arg, int timeout, int game);
extern "C" void func_00416940(unsigned char *a, int mode);
extern "C" int func_00416948(unsigned char *a);
extern "C" int func_00416950(unsigned char *a, int unused, int n, char *out);
extern "C" int _msgTypeToOp(int kind);

#endif
