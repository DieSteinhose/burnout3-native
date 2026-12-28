# EA DirtySock's EE side as C (online phase 0a)

> **Status (1.6.0): online play is in the release and on by default; this note is the design record.**

Status note, 2026-11-15, for phase 0a of [online-native.md](online-native.md). Tags: **[C]** read in the retail asm,
**[L]** likely, **[G]** guess. Addresses are retail EE addresses.

## 1. What this is

DirtySock is EA's online library: 553 EE functions (116 KB) in the retail program, none of them matched in the
decomp. Phase 0a writes them as C from the retail asm (the decomp's `assembly/asm/ea/dirtysock.s`, its data in
`assembly/asm/data/ea/`), the way RW Audio's EE side was done ([audio.md](audio.md)): `src/libs/ea/*.cpp`, one
`// 0xADDR` line before each function, track `ea` of tools/decomp2host, generated with retail's layouts and guest
globals.

Since phase 0b the track is part of native_play's selection (`PORT_TRACKS_TEST_ONLY` in decomp2host is empty; offline nothing
calls it), and `make test` still checks it against retail in tests/test_ea.cpp. What native_play does have is the platform's answer at the
library's IOP boundary (section 4.3), which nothing reaches yet. Why the track stays test-only: section 5.

## 2. Ported so far: 519 functions

| File | Retail range | Functions | Not ported in the range |
|---|---|---:|---|
| dirtynet.cpp | 0x3FFE48-0x4007D0 | 15: sockaddr text and parsing, byte order, NetCompare, NetTick, DirtyAddr | func_00400530 (the debug printf: a platform row, 4.3), func_004003F0 (its debugger check), func_004007D0 (an interrupt-time timer update) |
| netconn.cpp | 0x401BC0-0x402AC8 | 15: NetConn (startup, query, connect, status, disconnect, shutdown, sleep, the MAC text), the 16 idle handlers and their loop, the `netw` and `strt` stubs, the `_alive` flag | the power-off handling, never called and kernel work: func_00401F40, func_00401F60 (an interrupt handler ending in `ei`), func_00401FB8, func_00402058 (a thread that never returns), func_004027C8, func_00402950, func_004029E8 |
| protoaries.cpp | 0x402AC8-0x403768 | 17: every stub of the `sess` service and its two callbacks (one of them `htps data`'s) | - |
| protohttp.cpp | 0x403768-0x403C30 | 7: every `htps` stub (create, destroy, get, post, info, the data receive) | - |
| protomangle.cpp | 0x403C30-0x403F98 | 6: every `mngl` stub | - |
| protoping.cpp | 0x403F98-0x404438 | 7: every `ping` stub and the response callback | - |
| protoname.cpp | 0x404438-0x4046F0 | 5: every `name` stub, ProtoNameAsync / Sync | - |
| lobbyapi.cpp | 0x404798-0x406E20, 0x4090E8-0x409990 | 47: LobbyApi's core: the request queue (new, enqueue, dequeue, the pings', clear, the mismatch warning), the callback slots and events (global, one-shot, set / clear / cancel), the display lists (make, free, add, delete, find, the update events), the populations and the room change, the user-set and config callbacks, the pings (user and server, PingManager's callbacks), create / destroy / connect / disconnect, the info selectors, the request call, the receive debug line, rerank, the room choice, room entry, the play and user record parsers | - |
| lobbyapi_update.cpp | 0x406E20 | 1: LobbyApiUpdate, the 0x22C4-byte state machine (4.7) | - |
| lobbyapi_info.cpp | 0x409990-0x40A058 | 15: LobbyApi's user and user-set lookups, the tick, colours, the `itim` / `rtim` setter, room entry rules, trophies, the anti-cheat parse and response | - |
| displist.cpp | 0x40A058-0x40A7F0 | 20: all of DispList | - |
| hasher.cpp | 0x40A7F0-0x40B100 | 19: all of Hasher | - |
| lobbymisc.cpp | 0x40B100-0x40B3F8 | 5: LobbyTime, LobbyZone, the name hash, LobbyNameCmp, the name search | - |
| pingmanager.cpp | 0x40B3F8-0x40BBD0 | 12: all of PingManager (the shared ping table: records, the LRU, the clock, the sends, the timeouts, the replies, the server ping) | - |
| lobbysort.cpp | 0x40DB50 | 1: LobbyMSort, the merge sort DispListOrder uses | - |
| statbook.cpp | 0x40DF40-0x40E8E0 | 15: the statbook (create, free, the view and row requests and their reply callbacks, the column and row accessors) | - |
| tagfield.cpp | 0x40E8E0-0x412080 | 48: the record helpers and 43 of TagField's 44 | TagFieldPrintf 0x410950 (varargs; called nowhere) |
| utf8.cpp | 0x412080-0x4126E8 | 11: all of Utf8 | - |
| hlbapi.cpp | 0x418FA8-0x41A6F0 | 67: HLBApi's accessors (a buddy's flags, name, voice and presence; the message list's reads, text and deletes; the roster's lookups; block, make, flag and group operations; the invites; the presence; the message send) | - |
| hlbroster.cpp | 0x416AD8-0x418FA8 | 52: HLBApi's roster (the connect and op callbacks, the buddies' construction, adding, changing and removing, the temp buddies, the message list's add and age-out, the sort callbacks, BuddyApi's message and change callbacks) and HLBApi's front (create, the limits and callbacks, connect, disconnect, destroy, update, the one-callback setters) | func_00416A48 (the roster's varargs debug printf: retail code) |
| buddylist.cpp | 0x416BC0-0x416D40 | 8: BuddyApi / HLBApi's list wrappers (DispList create, count, dirty, destroy, add, index, item destroy) and the roster's change signal | func_00416A48, func_00416AD8, func_00416B88 (debug-text helpers of the roster code) |
| buddyapi.cpp | 0x4126E8-0x416A48 | 65: BuddyApi proper: the product table, the frame trace, the presence and chat receive, the presence send, the connection state, the callback slots, the roster / presence / invite / search handlers, BuddyApiCreate / Destroy / Config / Connect / Reconnect / Flush / Add / Del / Find, the user search, the presence settings, BuddyApiPresSend, BuddyApiRespondGame, BuddyApiUpdate (3,312 bytes: the lookup, the timers, every frame kind) and its small wrappers | func_00412798 (the debug printf: varargs, retail code); func_00416A48 is hlbroster's |
| ranksnap.cpp | 0x40BBD0-0x40DB50 | 36: the rank snapshots (4.8: the category tree and its reply, the four-slot ring of board snapshots, their reply and list callbacks, the tree's, the columns' and the rows' accessors, the shown column and row) and func_0040BBD0 (a ping record's callbacks cleared) | - |
| crypt.cpp | 0x41A6F0-0x41BCF0 | 8: MD5 (the transform, init, update, final as bytes or hex) and SSC2 (init, apply, string encrypt and decrypt) | - |
| dirtyelf.cpp | 0x41BE58-0x41C900 | 18: DirtyElf (the section and symbol lookups, parse, the patch tables, the REL relocations, relocate, shrink, unload) and DirtyDnas's init, shrink and shutdown | DirtyElfDefault 0x41C718 (scePrintf and a `break`), the five 8-byte stubs that jump to it (0x41BE28-0x41BE48) and DirtyDnasExecute 0x41BF18, which calls them |

Not ported (34 of 553): the RPC layer 0x400808-0x401BC0 (13 functions: answered whole by the platform instead, 4.3) and the debug-print and interrupt helpers func_004003F0, func_00400530, func_004007D0; the NetConn power-off handling (7, see the table); the varargs debug printfs func_004046F0, func_00412798, func_00416A48, TagFieldPrintf; DirtyElfDefault, its five stubs and DirtyDnasExecute.

## 3. How it is checked

`make test` builds `build/test_ea` when the decomp snapshot is there (it generates the track into build/gen_ea and
needs the snapshot's retail ELF): tests/test_ea.cpp loads the retail ELF into two tests/r5900_mini.h CPUs, puts the
same inputs into both, runs retail's instructions in one and the generated C (through tests/mini_backend.h, so callees
that are not ported run as retail code in the other) and compares the result and the test area after every call, and
all RAM below the stacks (the image and its bss, DirtySock's bind contexts and tables included) after each test.

42 tests, about 6570 checks a run (twenty seconds). The record code gets random inputs shaped like the protocol (names,
'=' / ':', dividers, quotes, %XX, control and high bytes, dates, addresses) plus plain random bytes. The stubs run with
the RPC layer, the allocators (RpcAlloc, LobbyAlloc) and the cache calls answered by the same hooks in both CPUs: every
call is logged (the bind's service and function, the call's ten words, the bytes it sends, a send list's parts) and the
logs must be equal; the answers (reply words, reply areas, RpcStartEE's result, a clock moving on) come from one seeded
sequence per CPU; a freed block is overwritten, so a read after free shows. DispList, Hasher and LobbyMSort run random
operation sequences with filter, sort and compare callbacks as hooks (pure functions of their arguments), and
LobbyMSort's results are also checked sorted and stable. `dirtysock_no_network` runs the platform's own rows (4.3)
under retail's code and the C, and checks the no-network answers the game would see.

LobbyApi's tests (`pingmanager`, `lobbyapi_records`, `lobbyapi_core`, `lobbyapi_update`, `lobbyapi_statbook`) also
compare the allocators' arena after every call (LobbyApi's state, its lists, records and requests live there), and log
the callbacks LobbyApi makes into the same logs as the RPC calls: two event callbacks (the event's five words and its
data up to a NUL), the debug output LobbyApiCreate is given (its text: the debug printf is retail code in both CPUs) and
a PingManager record callback. `lobbyapi_core` runs random operations on a state with lists filled as the server's
messages would; `lobbyapi_update` plays a server: between updates the clock moves (ms, or seconds to minutes), requests
and pings are made, and frames arrive in the Aries session's receive buffer shaped for the state (the session's own
connect / close frames, the redirector's `@tic` / `@dir`, `skey`, `sele`, every pushed kind, replies, `~png`, the game's
`$` kinds), a state set by hand getting a fresh deadline, the queue cleared now and then (else the oldest request's 30 s
timeout disconnects, which empties the lists); `lobbyapi_statbook` drives views and rows through their requests and
replies (error codes, short and long column lists, a wrong slot) and every accessor, with the column count kept above
the rows asked (see 4.6). In the CPU that runs the C, a call into another unit or through a function pointer runs
retail's code (the mini has no override hooks), so each function's C is compared on its own; calls within a unit are C
to C.

`hlb_roster` (hlbroster.cpp) makes a roster with the C (func_00418898; BuddyApi underneath was retail code in both CPUs when this test was written and is the C now, its RPC calls logged), hooks the roster's callbacks and debug output, and runs a few thousand random operations: buddies added, changed and removed (limits small, so that room is made and temp buddies are dropped), op replies of every kind, chat messages (times from a few values so that ties meet), connect events, buddy changes and invites, updates, the roster emptied and rebuilt, and the roster destroyed. The callbacks' arguments and the debug text are logged and compared. Injected bugs caught: 8 of 9 (the temp limit's `<`, the oldest message's tie, a removed temp entry's flag, a connect code's state, a message text's allocation size, the index search's step, the message record's time-to-live, the first unread message's test; the group text's length budget needed a list of names longer than 4 KB: `hlb_group_budget` below reaches it). The RPC log hides stack addresses (a send buffer that is a local differs with the depth of the caller's frames, which the generator changes for locals it moves to the guest stack). A stored function pointer (the roster's alloc, free, sort, debug) cannot be passed to a header prototype in generated code, so hlbroster.cpp declares BuddyApiCreate and func_00414580 itself (buddyapi.cpp defines them with the same types) and inlines DispListSort's three stores.

`buddy_api_msgs` (buddyapi.cpp's helpers and handlers) makes BuddyApi with retail's BuddyApiCreate in both CPUs, hooks its event, connect and buddy callbacks and the debug output, and runs random roster, presence, chat, reply-by-ID, invite and search-user frames (records built with TagField's text rules), entries added and dropped, texts sent, slots set; the callbacks' words and event text, the RPC log, the debug text and the arena are compared after each call (8,600 to 9,000 operations; the events the code builds in a local leave two words as the stack had them: those are not logged). `buddy_api_update` runs the whole of BuddyApi with the C (BuddyApiCreate, Config, Connect with the name lookup and the session answered by the RPC hooks): frames of 30 kinds put into the session's receive buffer as the server sends them (replies carry the slot's own serial, the RADD / RADM id of a pending add), BuddyApiUpdate between operations on the list, the presence, the invites, the search and the settings, the clock moving by steps and by minutes, and in every third round standing still with the deadlines (+0x14, +0x4DC, a slot's) poked to exactly the clock, one before and one after it; about 6,500 operations, 2,000 updates, 2,500 frames. `hlb_group_budget` gives func_00419F00 a roster of 45 buddies with 31-character names and the own text of every length that matters (a text of 0xFA0 bytes exactly included): 589 sends, 61 of them too long for the budget (-3). With its text starting with no '/', func_0041A330 formats the group text into a 0xD0-byte local (retail's overflow, section 4.6), so the test keeps a '/'.

Injected bugs: BuddyApi, 41 of 43 caught by the first rounds (the two missed were equivalent code: a name's '.' is cut before the check that refuses it, and a second flag test after the first set the same bit); the boundaries the random clock missed (a deadline exactly at the clock, a text starting with 0x7E, the 19th search slot) are reached by the frozen clock and the filled slots now (see the commit message for the last round's count).

`lobbyapi_ranksnap` plays a snapshot set against a lobby as the game's ranking pages would: random category trees
(some truncated, some with more channels than the list holds, some with empty names), boards chosen by exact indexes
and by func_0040C490's steps (the choice is only made where the test's own check says the tree holds the result: a wild
pointer would stop the C where retail only reads memory), rows asked for (the persona's own, a list of names, a range;
the same request again, which reuses the slot), `snap` replies (right and wrong slots and serials, 0 to 49 columns,
errors) and rows put into the lobby's lists before the list callback, with every accessor after; the callbacks (a third
hook that leaves out the event's first two words, which the snapshot code leaves unset) and the requests are logged.
`ranksnap_pure` runs the hash, the step and the slot compare directly. `crypt_md5` and `crypt_ssc2` compare digests (raw
and hex) of data fed in pieces and ciphertext of strings (both CPUs' default cipher context is compared too).
`dirtyelf_dnas` builds relocatable MIPS ELF objects in the work area (the sections `.text .data .rodata` with their
`.rel` sections, symbols, strings; random relocations of the four kinds, each word at most once) and runs the lookups,
parse, relocate (the imports' addresses replaced by the program's table, the exports copied over the stub table at
0x41BE28), shrink, unload and DirtyDnas's three functions on it.

One-line bugs put into the C on purpose were caught within a few iterations (TagField's insert, find, get string, epoch,
structure, crypt; this round: NetConnStatus's `bbnd` bit, the idle throttle, a ping field, a read after free in
ProtoNameSync, the HTTP receive's size limit, DispList's shown count, the hash step, HasherEnum's cursor, LobbyMSort's
tie rule and its scratch size, a room entry test, a colour bit, the user lookup's name offset; LobbyApi: 28 of 32 caught
-- LobbyApiUpdate's +rom, +pop, +ust, +usr, +snp, +rnk, skey, `@dir`, `~png` and +sst handlers and the `snap` reply's
channel, the rerank tie rule and compare, the password's MASK, the 'inat' selector, the ping queue's limit, the ping
timeout's code, the debug line's length limit, the server ping's interval, the one-shot callback, PingManager's timeout,
clamp and LRU, the statbook's error code, row state, widths, stat offset and row clamp; the four missed are exact
boundaries the random inputs do not reach: a room exactly as full as the limit, a request exactly `rtim` old, a gap
between updates of 500-5000 ms, a ping record exactly 59 s unused). This round: 22 of 24 caught in the rank snapshots
(the board and row functions, the reply parsers, the slot compare), Crypt (MD5's hex digits, SSC2's key byte, index and
shift) and the ELF loader (the 26-bit and carry patches, the patch range, the absolute section, shrink, unload, the
symbol count); the two missed (MD5's length byte for 1 KB or more of data, the 30-entry HI16 stack) are caught now that
the tests feed 1-2 KB and modules with 33 HI16 before a LO16 (24 of 24).

Representation: the C keeps retail's types, so a `void *` parameter is a host pointer to guest memory: DispList's and
Hasher's data words are pointers (the lobby's records [L]) and a word that is no address would stop at the generated
wrapper's pointer check; Hasher's keys are words (`unsigned int`), as a number key is no address. The callbacks
LobbyApi is handed (a request's, a slot's, a list's, the debug output) are words too, guest code addresses, as the RPC
call's `done`: a function pointer handed between two functions of one unit would go through the header's declaration
(a host function pointer) while the definition's generated parameter is a guest code address; the structs keep them
as function pointers, which is how they are called.

## 4. Findings

### 4.1 The TagField text format (online-native.md section 6, first item)

- A record buffer is `NAME=value` fields separated by the divider (`g_divider`, a newline; func_0040F120 sets it).
  ':' ends a name like '='. Names compare through `cmp_name` (digits, letters case-folded, '_'; '=' and ':' end) in
  `_TagFieldInsert` and through `to_upper` in `TagFieldFind`; a name must follow the buffer's start or a byte <= 0x20.
- Strings (`TagFieldSetString`): quoted ("...") when they hold a space; control bytes, 0x7F, '=', '"', ':', '%' and
  '^' as `%XX` (upper-case hex). `TagFieldGetString` decodes `%XX` and `%%`.
- Numbers decimal; flags letters of "@ABCDEFGHIJKLMNOPQRSTUVWXYZ0123" (bit k = letter k); addresses dotted quads;
  tokens up to four printable bytes; binary `$` and hex pairs; 7-bit binary `^` and bytes with bit 7 set; crypt `$`
  and hex pairs (scrambled with a key, "GS" by default); dates "Y.M.D h:mm:ss" (or `$` hex, or plain seconds).
- `func_0040F978` appends the skip marker `~~=` (a field whose name starts with '~' is always appended); text after
  it is read by `TagFieldSkip`.

### 4.2 The `sess` service as the EE stubs drive it (sections 1.2, 1.3 and 6)

- The call: `func_004011E0(bind, mode, handle, arg, send, sendlen, recv, recvlen, done, done_arg)` [C its uses]:
  mode 0 plain, 1 create, 2 a send list ({length, address} pairs ended by a zero pair), 4 status; done 0 none, 1 wait
  for the reply, else a callback. The callback gets the received length as its eighth argument and done_arg as its
  ninth (func_004032D8 for `recv`, func_00403740 for the http stubs).
- `crea` (mode 1, waits): the reply word is the session handle, written to the session's first word.
- `conn` sends {16-byte sockaddr: family 2, port, address}, {the host name with its NUL} as a list; `list` sends the
  listen sockaddr; `disc` / `unli` clear the EE address block.
- `stat` (mode 4, waits; ProtoAriesStatus asks it on every call): a 0x30-byte reply: +0 state, +4 output space, +8
  secure, +0xC crypto, +0x10 the peer's sockaddr, +0x20 the local one. So `ladr` / `lprt` are the local sockaddr's
  address and port, and `cryp` is the word at +0xC.
- `send` sends {the 12-byte header, the body}; the header is kind, code and total length, big end first.
- `recv` (mode 0, callback): the IRX fills the session's receive buffer with whole frames (12-byte header, body; the
  next frame at +length) and the callback sets the byte count. ProtoAriesPeek reads a frame in place and NUL-ends its
  body there.
- `secu` sends on / off in the call's fourth word; `keys` sends the key bytes.

### 4.3 Where the platform answers (a correction to section 1.6)

Section 1.6 planned "about 40 DirtySock RPC rows", one per stub; the first note here said two. With every stub ported
the boundary is **eight functions of the RPC layer**, all rows of src/native/platform_dirtysock.cpp in native_play:

| Row | Retail | Why it is a boundary |
|---|---|---|
| RpcBind | 0x4012A8 | every stub binds its function first |
| the call func_004011E0 | 0x4011E0 | every stub's request |
| RpcStartEE, RpcSync | 0x4016A0, 0x4013D8 | NetConnStartup loads the IRX with them when `_alive` is 0 |
| RpcStopEE | 0x401AE8 | NetConnShutdown(1) |
| RpcDone | 0x400F68 | NetConnIdle, and the game itself: CGtLobbyPS2DirtySock::Update 0x33B1B0 calls it each frame |
| RpcElapsed | 0x401458 | the IRX's clock: NetTick, NetConnSleep, ProtoMangle's and ProtoPing's throttles |
| func_00400530 | 0x400530 | the library's debug printf, called from NetConn, CheatCalcResponse, the socket helpers |

The rest of the layer (_RpcCall, its thread, alarm, SIF DMA and command handlers, RpcLoaded, RpcBuffer) is then never
needed. The rows answer as a PS2 whose adaptor works and whose network does not come up [G: the reply values are
read from the EE stubs only]: RpcStartEE succeeds (`_alive` 1); every function the stubs name binds; `netw crea` gives
the handle 1; `netw star` -1 (NetConnConnect prints its error); every `netw stat` 0 (not online, no cable, no
address, no connection: the game's Update counts 'plug' 0 for 60 frames, then disconnects); the configuration list is
empty; `sess`, `htps`, `mngl` and `ping` creates give 0 (no session; ProtoPingCreate keeps a session with handle 0); a
name lookup is taken and fails (`done` -1, ProtoNameSync 0); a waited-for reply area is all zero (the MAC text is then
"$000000000000"); nothing ever arrives, so no callback is made and RpcDone has nothing to deliver; RpcElapsed is the
virtual EE clock / 0x48000 (retail's COP0 Count / 294912, [L] counted from the IRX's start there).

**Bind contexts on the stack.** The `netw`, `htps`, `mngl` and `ping` stubs (all but `htps info` / `data`, `ping
resp`) keep their bind context and reply word in their own frame, uninitialised: RpcBind compares the stale stack
bytes with the binding it would make, so its "already bound" answer is a matter of what was on the stack. The C keeps
retail's frame (B3_RETAIL_FRAME / B3_FRAME_LOCAL at retail's offsets, the callers' frames too), so the contexts' and
replies' addresses are retail's; the platform's RpcBind rebinds whenever the context does not hold exactly its binding.

### 4.4 The other services' calls (sections 1.2 and 6)

The call's modes, read from the stubs [C]: 0 plain, 1 waited (the reply word at done_arg when done is 1), 2 a send
list ({length, address} pairs, a zero pair ends it), 3 a send list whose first length is also the fourth word (`htps
post`: the URL and the body), 4 status (`sess stat`), 5 waited with a reply area in recv / recvlen (`netw list`,
`netw stat` 'conn' and 'macx', `mngl cmpl`). A sendlen of -1 means a text to its NUL.

- `netw`: `crea` ('2810' and the parameter text: "-coop" anywhere in the game's text stands for "$USE-EXISTING$"),
  `list` (configurations, 0x100 bytes each), `star` (the configuration text at the game's block + 0x80), `stat` with
  the selector in the fourth word ('host', 'conn', 'addr', 'macx', 'type' -- 'bbnd' is its bit 2 --, 'plug', 'stop';
  'onln' is 'host' != 0; 'open' is the EE's own flag), `shut`, `dest`; `strt dump`.
- `name`: `look` (the name, the timeout in the fourth word; the reply is the lookup's handle), `done` (> 0 resolved,
  < 0 failed, 0 waiting), `addr` (host order), `free`. ProtoNameSync polls through the lookup's own `done` / `free`
  function pointers: struct members, which decomp2host makes guest code addresses called through call_guest (a native
  override at the address runs directly), so the C does it as retail does.
- `htps`: `crea` (a 0x1000-byte buffer), `get ` (the URL, an argument in the fourth word), `post`, `info` (a selector),
  `data` (into the buffer, callback func_00403740: the result <= 0 and the byte count).
- `mngl`: `crea` with the text "a\nport\nb\nc" (at most 0x89 bytes), `conn`, `cmpl` (at most every 100 ms; the reply
  1 with the peer's address and port in the reply area), `rept` (a kind 0 / 1 in the top byte), `dest`.
- `ping`: `crea`, `requ` / `reqs` (an address, data, length), `resp` (into a 0x800-byte buffer: a 0x28-byte header
  whose word at +0x18 ProtoPingResponse returns, then the data; at most every 6 ms), `dest`.

### 4.5 What the game reaches, and the anti-cheat check

The game calls only four NetConn functions [C its asm]: NetConnStartup and NetConnConnect (CGtLobbyPS2DirtySock::
Prepare 0x33C000, which then calls LobbyApiCreate), func_004022E8 'plug' and RpcDone (Update 0x33B1B0, with
LobbyApiUpdate), and func_00401BC8 (the MAC text, put into the record Prepare hands LobbyApiCreate). The rest of NetConn, ProtoHttp,
ProtoMangle, ProtoPing and ProtoName are reached through LobbyApi and BuddyApi.

CheatCalcResponse answers a challenge text "lo:hi,lo:hi,..." with an MD5 of the challenge, of each listed range of the
EE's own memory (inside 0x100000-0x2000000) and of the challenge again: the server checks the client's code. The
embedded lobby (online-native.md section 2) must not ask it: the port's memory is not retail's.

### 4.6 Retail bugs kept as they are

- `TagFieldRename` with a shorter name loops for ever (0x40F690: the copy loop advances neither pointer); with a
  longer one it returns -1 exactly when the result would fit. The game never calls it.
- `_TimeToSecs` loops for ever for a date before 1970-01-01 or after 2106-02-07 (its bisection wraps); every caller
  limits the year to 1970-2107, so the last two years still hang.
- `func_0040F130` never ends when its divider is 0x20 or more (it reads back the divider it wrote).
- `TagFieldSetStructure` (never called) writes no digits for a zero number but moves on over the record buffer's stale
  bytes; with out null `TagFieldGetStructure` stops after one item (it compares a stack address with the size).
- `_Utf8GetNumBytes` counts one more than the lead byte's leading ones, so Utf8StrLen and Utf8Replace skip a byte
  after each multi-byte character.
- `LobbyTime` returns 0, so dates written with the default time are 1970.1.1.
- ProtoPingResponse copies `count - 0x28` bytes when a response is shorter than its 0x28-byte header (a negative length
  to memcpy); ProtoPingCreate (func_00403F98) clears its 0x854 bytes before testing the allocation.
- DispListCreate and HasherCreate clear their block without testing the allocation; DispListExpand does not test the
  index's; DispListDelByIndex takes a negative index (reads before the index).
- HashNum* with the key INT_MIN uses a negative bucket (|key| is still negative).
- LobbyMSort with 0x1FF elements in 0x1FF runs writes the runs' end marker over its first address array's pointer
  (sp+0x800).
- LobbyApiCheckRoomEntry keeps its rule results in an 8-word stack array: a room with more than 8 rules writes into
  the caller's frame.
- CheatCalcResponse: when the first range has no ':' its end is the stack's stale word (sp+0x64).
- LobbyApiGetTick passes an argument to func_00403720, which takes none (harmless).
- `_LobbyApiCancelOneShotCB` takes only "types" below 6, so the one-shot ids (0x1000 and up) its only caller,
  LobbyApiCancelCB, hands it always get the warning and 0: a one-shot callback cannot be cancelled. For a value below 6
  it frees the address of the first slot's argument word (ref + 0x1110 + 12 * (id & 0x1000)).
- LobbyApiListAdd, LobbyApiUpdate's +rom, +usr, +uss, +usm, +rnk, +snp, +agm and +gam handlers and the statbook's view
  reply do not test (or, for the statbook, keep the freed block after) a failed LobbyAlloc. +uss leaks its record when
  list 10 does not exist.
- func_00406C70 (the room choice) divides by a room's size unchecked: a zero traps.
- LobbyApiExtractPlayRecord takes COUNT and NUMPART unbounded: more than 8 players or 2 parts write past their arrays
  (the third part over COUNT). LobbyApiExtractUserRecord's "%03d" of RP runs into MA from four digits on.
- func_0040BC58 (the category tree's reply) writes a board's values with no limit past the entry's 8 (the 9th lands on
  the next field, then on the next entry).
- func_0040C000 and func_0040D020 build the callback's event on the stack with only kind, code and data set: its id and
  type words are stack leftovers. func_0040CDB8 and func_0040CF88 trust a loaded tree (a stale or freed one is read);
  the row and column accessors read a list or columns a failed `snap` reply left unset (a reply sets the column count
  before the columns' block).
- _DirtyElfRelocateSection's R_MIPS_LO16 reads the first stacked HI16's instruction even when none was stacked (stale
  stack); it stacks 30 HI16 at most; CryptSSC2StringEncrypt with a null input uses its first character byte from the
  stack.
- The statbook's view reply allocates N * 0x88 bytes (N column records of 0x68, then N * 0x20) and gives row k the
  buffer at +k * 0x20 of the last part: a row's N stats of 0x20 bytes overlap the next rows', and rows from N on point
  past the allocation.
- BuddyApi: _BuddyApiParseResource copies from the '/' itself (not past it) into the second output, so the language text it gives is always empty. func_00413920's callbacks are cleared only after the call. BuddyApiUpdate calls the connect callback (+0x8E4) of an AUTH frame and BuddyApiRecv the event callback unchecked (a null one jumps to 0). _BuddyApiProd's "binary data" trace line is not reachable (its test is a constant), func_00413EE0's 'G' type is not reachable. A frame trace counts only the leading tab, newline, CR and printable bytes. func_0041A330 formats "to" into a 0xD0-byte local when it has no '/': a group text longer than that overruns the frame. _BuddyApiSetCallback returns the serial it stores (the callers keep it as the request's id).

The tests keep their inputs out of the cases that hang, crash or read stale stack bytes (or set those bytes alike in
both CPUs); the C does what retail does in all of them.

### 4.7 LobbyApi as the embedded lobby will see it (online-native.md sections 1.3 and 2)

[C, lobbyapi.cpp, lobbyapi_update.cpp] The state is 0x15F8 bytes (struct LobbyApiRef in include/ea/dirtysock.h). The
game reaches it through LobbyApiCreate (the record must hold SKU, SLUS, VERS, FROM and LANG), LobbyApiSetCallback,
LobbyApiConnect, LobbyApiRequestCB (every request: refused unless the state is `idle`, `auth`, `acct` or `skey`) and
LobbyApiUpdate each frame; and the statbook (`_LobbyStatbookCreate`, func_0040E508, func_0040E738 from Prepare and
Update, the rest from the ranking pages).

- **Events.** Five words {id, type, kind, code, data} to every slot of the type: 0 every frame received (its
  request's id; also to the request's own callback), 1 chat (`+msg`: kind `chat`, `cast` for F bit 2, `priv` for bit
  16; code the flags), 2 a list's order changed (kind the list), 3 the connection (`conn` after the config, `disc` with
  the reason: `time`, `serv`, `auth`, `down`, `term`, the caller's), 4 the room and the pushes (`move`, `user`, `play`
  for +ses, `game` for +mgm, `uset`, `stat` for +sst, `budd` for +bud, and `$...` kinds as they came), 5 an update.
- **Lists** (16; index: what fills it): 0 rooms (`+rom` by I; `+pop` "id:count,..." populations, the own room's
  left out), 1 the room's users (`+usr` by I; the own record copied when F has bit 21), 2 ranks (`+rnk` by N, D -2
  clears; LobbyApiRerank), 3 a list of names (LobbyApiListAdd), 4 games (`+gam`), 5 the room's games (`+agm` by
  IDENT), 6-9 snapshot channels (`+snp` into the channel the last `snap` reply named), 10 user sets (`+uss` by N),
  11-14 the members of user set S (`+usm`). A record without N (NAME for games) deletes.
- **Clock.** `~png`'s REF sets the epoch (seconds, func_00409990 reads it); a request older than `rtim` (30 s) or no
  frame for `itim` (60 s; the connect's own deadline is its timeout, 120 s by default) disconnects with `time`.
  The server is pinged (`ping reqs`, ICMP-like) every 30 s once `idle`; its result goes back in `~png`'s TIME.
- **Pings.** LobbyApiPing queues a request (at most 64) and asks PingManager; the reply (or the deadline) gives a
  type-0 `ping` event with NAME, ADDR, PING (0 on a timeout, code -1). The room's users are pinged one per update,
  their "P" text set from the result.



**The ea track was test-only until phase 0b (it is in native_play now: online-native.md 4.1).** Taking it into native_play needs the whole path the game reaches to be native: with
no PS2 network adaptor (the default: SMAP.IRX fails to load, platform_sif.cpp) the game greys ONLINE before any
DirtySock code runs, so nothing would change; with one (B3NATIVE_NET_ADAPTER=1) the network configuration (Sony's
ezNetCnf / netcnfif, whose RPCs are fatal in platform_sif.cpp) runs before DirtySock. DirtySock's own first path,
CGtLobbyPS2DirtySock::Prepare (LobbyApiCreate, the statbook) and Update (LobbyApiUpdate, RpcDone, the statbook's row
state), is now ported but for the debug printf (varargs: the platform's func_00400530 row shows how it can be
answered). The platform rows of 4.3 are in native_play now (unreached; the golden runs are byte-identical). Online
work runs with B3NATIVE_ONLINE_MESSAGE=0 (tools/native/online_message.h): the ONLINE dialog's no-adaptor ids (105,
107) then show the game's own text, as the network configuration's errors use them too.

### 4.8 The rank snapshots (online-native.md section 2)

[C, ranksnap.cpp] CGtLobbyPS2DirtySock's ranking code (GetRankingData 0x336950) makes one set with func_0040C748 (0x310
bytes: the state, four 0xB0-byte slots) and asks `cate` with func_0040C8A8 (VIEW=<name>: a 12-character name at most,
refused while one is outstanding): the reply (`R` a comma list, per channel its name and view count, per view its name
and board count, per board its name, id, value count and the values; CC / IC / VC the totals) fills a block of 0x28-byte
channel and view entries and 0x48-byte boards. func_0040CDB8 chooses a board by indexes or steps (-0x64 the chosen,
-0x63 the first, -0x62 the last, -0x61 next, -0x5F next wrapping, -0x5E previous wrapping); the slot is the board's id % 4.
func_0040D020 asks `snap` (CHAN=6 + slot, CI / II / VI the choice, SEQN a serial the reply must repeat, COLS=1, then FIND
for one name, BUDDIES for a comma list (at most the buffer's 0x720 bytes), or RANGE and START): the reply names the slot
(CHAN), the row count (RANGE), the description, the columns (CC, FC fixed, COLNAME<i> COLDESC<i> COLPARAM<i> COLWIDTH<i>)
and makes list 6 + slot, whose callback (func_0040C000) reports the snapshot complete when its rows are all in (`+snp`
puts them there). A request the slot already holds (the same choice, range and names' hash) calls back at once. Replies
to a request that is no longer the outstanding one are dropped with a debug line.

### 4.9 BuddyApi as the buddy pages will see it (online-native.md sections 1.3 and 2)

[C, buddyapi.cpp] The state is 0xD60 bytes (offsets in the file's head). BuddyApiCreate makes it from the owner's allocator (LobbyAlloc by default) with an Aries session of 0x8000 bytes; BuddyApiConnect names the buddy server's host (a leading '*' means secure), the login text ("name", "name:pass" or "name:$key") and the resource, looks the host up (ProtoNameAsync, polled by BuddyApiUpdate through the lookup's own function pointers) and then sends `AUTH` (PROD, VERS, PRES, USER, LKEY or PASS). The kinds are four upper-case letters: the server answers `AUTH` (code 0 or an error: 'netw' and 'bsod' reconnect), pushes `ROST` / `RNOT` (roster and its changes), `PGET` (presence), `RECV` (chat), `GNOT` (game invites), `ADMN` (a 'DUPL' type drops the connection), answers requests by ID (`RADD` / `RADM`, `RDEL` / `RDEM`, `RRSP`, `GRSP` / `GRVK`, `GINV`, `EPST`, `EPGT`, `USCH`, `USER`, `SEND`, `BRDC`) and pings (`PING` is echoed). Requests wait in nine callback slots of 0x14 bytes (type tag, serial, deadline, argument, function); a slot is called with the event when its reply comes, with -4 when the connection is down (state 3 or 6), and the add slot times out after its deadline (the session is dropped and state 3 entered). A reconnect waits 15 + (seed mod 85) seconds (state 7), the seed stepped by a linear congruence (x * 0x19660D + 0x3C6EF35F).

Next, in order:

1. func_004046F0 as a platform row or with its varargs.
2. Phase 0b: the network configuration rows (one "PC network" configuration), SMAP with `--online`, and the ea track
   into the native selection; then the game's own "cannot connect" message from the rows of 4.3, reached by a front-end
   tour.
3. The platform's rows for BuddyApi's RPC services (the buddy server is a lobby-like service of its own); DirtyDnasExecute and the stubs it calls need
   a module whose exports were patched in (its test would load a built object and call them).
