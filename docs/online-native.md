# Online mode on the game's own netcode (design)

> **Status (1.6.0): online play is in the release and on by default; this note is the design record.**

Status: **design** (2026-11-15); phase 1 under way (2026-11-17, section 4.2: `native_play --online-host` answers the game's lobby sessions in-process; the game logs in, picks a persona, creates a game and sits in its own WAITING FOR PLAYERS page); phase 0b done (2026-11-16, section 4.1: `native_play --online` runs the game's network configuration to its own "cannot connect" box); phase 0a is under way ([online-ea.md](online-ea.md): 519 of DirtySock's 553 EE
functions as C -- TagField, Utf8, the socket helpers, every IRX stub, DispList, Hasher, LobbyMSort, all of LobbyApi
(LobbyApiUpdate's state machine included), PingManager, the statbook, the rank snapshots, Crypt and the ELF loader -- each compared with retail in a unit test;
the track is not in native_play yet; the IRX boundary is answered in native_play as a PS2 with no network,
unreached). This note describes how the native port could bring back Burnout 3's own ONLINE mode: its lobbies, rooms,
game setup and races, with no server that any player has to run.

This is a different feature from the lockstep prototype in [online.md](online.md). That one sends pad reports and
plays the *local* split-screen modes for two players, bit for bit. This one runs the game's *online* modes, as on a
PS2 with a network adaptor: up to six players (unverified, section 1.5), each copy simulating its own car, with the
game's own messages between the copies. The two can share the transport and rendezvous code (sections 3 and 4).

Goals:

- The game's own menus and flow: login, persona, rooms, game list, create / join, game options, car select, race,
  results, back to the room.
- Races on the game's own peer-to-peer netcode, unchanged. Gameplay is what the PS2 game did online.
- Invite codes to reach a lobby, and coded (private) games inside it.
- No player runs a server. One player's copy answers the lobby; the races go between the copies.
- With online off (the default) nothing changes: the golden checks stay byte-identical.

Sources: the retail program (SLUS-21050) as the decomp disassembles it, the decomp's names for it, the Burnout 3
prototype symbol maps, and the IOP module `IOP\NETWORK\DRTYSCKF.IRX` from the disc. Addresses are retail EE
addresses. **Verified** means read in the retail code. **Unverified** means inferred from names, prototype symbols or
a later game, and must be checked by running it.

## 0. Summary

| Question | Answer |
|---|---|
| Which layer to replace | The IOP boundary, as the port does for every other IOP module: the DirtySock IRX's RPC services (about 40 EE stubs) and Sony's network libraries at their entry points. Above it, DirtySock's EE library (553 functions, not native yet) is ported as C from the retail asm; the game's lobby class and netcode (already native) run unchanged. |
| Who answers the lobby | An embedded lobby inside the hosting player's copy, speaking EA's Aries message protocol in plain text (no crypto: the port is below the crypto layer). |
| How peers address each other | A small virtual IPv4 network. The embedded lobby gives each player an address; the port's socket rows carry the game's datagrams for those addresses over one real UDP flow per peer. |
| How a code finds the host | First LAN broadcast; then a public rendezvous (public STUN plus a public BitTorrent tracker or DHT, keyed by the code); a direct-address code as the no-lookup fallback. |
| When NAT blocks | Hole punching works for most home routers. Symmetric NAT on both sides fails; then the host relays, and an optional community relay is the last resort. Networks that block UDP need that relay over TCP. |
| First milestone | Two native_play instances on localhost, offscreen, reach the race start through the embedded lobby (phase 3). |

## 1. The protocols the retail game speaks

### 1.1 The layers

```
 game menus            CB3Online*Page / *State (0x30F010-0x34CD50)
 game netcode          CB3NetworkManager (0x26CAB0-), CB3NetworkPlayer, CGtNetworkPlayerManager (0x2366E0-),
                       CGtNATDataManager (0x231B30-0x233C50), CB3NetworkCarPhysics (0x268620-0x269CF0)
 game lobby class      CGtLobbyPS2DirtySock (0x335DE0-0x33C8D0), CGtBuddiesPS2DirtySock (0x35F490-0x3608F0)
 EA DirtySock (EE)     LobbyApi (0x404798-0x40A020), BuddyApi / HLBApi (0x4126E8-0x41A158), TagField (0x40ED40-),
                       DispList, Hasher, PingManager, CryptMD5 / CryptSSC2, DirtyDnas / DirtyElf
 EE RPC stubs          ProtoAries*, NetConn*, ProtoPing*, _SocketLookup*, ...  -> RpcBind 0x4012A8 + call 0x4011E0
 Sony EE libraries     libinsck sceInsock* (0x2374E8-0x23A720), libnet sceInet* / sceLibnet* (0x3D3380-0x3D4628),
                       netcnfif sceNetcnfif* (0x249948-0x24A6D8)
 ---------------------------------------------- SIF RPC: the IOP boundary -------------------------------------------
 IOP modules           DRTYSCKF.IRX (DirtySock: Aries sessions, HTTP/SSL, NAT helper, ping, DNS) on
                       INET, NETCNF, INETCTL, MSIFRPC, LIBNET, NETCNFIF, IFCONFIG, EZNETCNF, EZNETCTL, DEV9, SMAP,
                       PPP, PPPOE (IOP\NETWORK\)
```

There are two independent paths to the network (verified):

1. **The lobby path:** EA's LobbyApi runs on the EE, but the Aries session itself (the TCP connection, its framing,
   SSL and RC4) runs on the IOP inside DRTYSCKF.IRX. The EE talks to it through RPC stubs.
2. **The game path:** the game's netcode sends and receives through `CGtPS2LibNet`, which calls Sony's libinsck
   sockets directly (UDP for the race, TCP for UPnP's HTTP).

By default the port answers `SMAP.IRX`'s load with -1 ([platform_sif.cpp](../src/native/platform_sif.cpp)), so the game
sees no adaptor and the ONLINE menu shows a message. Every network RPC is fatal if reached. With `--online` (phase 0b,
section 4.1) SMAP loads and the network configuration is answered.

What is native today (checked in `gen/native/manifest.tsv` and `table/functions.tsv`):

| Code | Functions | Bytes | Native? |
|---|---:|---:|---|
| The game's online code (menus, `CB3NetworkManager`, `CGtLobbyPS2DirtySock`, `CGtPS2LibNet`, `CGtNATDataManager`, ...) | about 470 | about 120 KB | yes: almost all matched; a few drafts (for example func_0022E200, FindGatewayDevice 0x233C50) |
| EA DirtySock, EE side (`ea` rows: sockets helpers, RPC stubs, LobbyApi, TagField, DispList, Hasher, PingManager, BuddyApi / HLBApi, Crypt, DirtyDnas / DirtyElf) | 553 | 116,004 | **no**. Of these: LobbyApi 63 functions / 22,600 bytes, TagField 44 / 13,032, BuddyApi + HLBApi 194 / 32,316 |
| Sony network libraries (libinsck, libnet, netcnfif) | 119 | 21,084 | **no** |

With no interpreter in the port, a call into any of these stops the game with a message. So online needs both
libraries handled before anything else.

Module loading (verified, `CB3Game::PrepareHardware` 0x1D41E0): the network modules come from a table read by
`func_0022E6C0` (names at 0x4B9E20: INET, NETCNF, INETCTL, MSIFRPC, LIBNET, NETCNFIF, IFCONFIG, EZNETCNF, EZNETCTL,
DEV9, SMAP, PPP, PPPOE). Only SMAP may fail; it clears the adaptor flag `D_01E3D597`. DRTYSCKF.IRX loads last.

### 1.2 The DirtySock IRX services

Each EE stub calls `RpcBind(ctx, service, function)` with two four-character codes, then the call `func_004011E0`
(verified for every stub below). These are the rows the port would answer.

| Service | Function | EE stub | What it does |
|---|---|---|---|
| `netw` | `crea` / `list` / `star` / `stat` / `shut` / `dest` | NetConnStartup 0x4020F8, NetConnQuery 0x4021D8, NetConnConnect 0x402260, func_004022E8 (status, 8 queries), NetConnDisconnect 0x402668, NetConnShutdown 0x4026C8 | Bring the network up. The lobby's `Prepare` 0x33C000 starts it with `"DEV9"` and `"$USE-EXISTING$"` (use the connection the game already made). |
| `sess` | `crea` `dest` `conn` `disc` `list` `unli` `stat` `send` `recv` `secu` `keys` | ProtoAriesCreate 0x402AC8, Destroy 0x402C08, Connect 0x402C88, Unconnect 0x402DD0, Listen 0x402E60, func_00402F68, Status 0x402FF8, Send 0x403190, Peek 0x4032F8, Recv 0x4034C0, func_00403610 (`secu`), func_00403690 (`keys`) | An Aries session: one TCP connection carrying framed messages (1.3). `secu` turns on SSL, `keys` sets the RC4 key from `skey`. Status selectors seen: `cryp`, `ladr`, `lprt`. |
| `htps` | `crea` `dest` `get ` `info` `data` `post` | 0x403768, 0x403830, 0x4038A8, 0x403950, 0x4039E0, 0x403B58 | HTTP / HTTPS client: news, terms of service, user stats pages. |
| `mngl` | `crea` `dest` `conn` `cmpl` `rept` | 0x403C30, 0x403D38, 0x403DA0, 0x403E28, 0x403F00 | EA's NAT helper: asks `demangler.ea.com` for the peer's public address and port (IRX strings `/getPeerAddress?myIP=%s&myPort=%d`, `/connectionStatus`). |
| `ping` | `crea` `dest` `requ` `reqs` `resp` | 0x403F98, 0x404038, 0x4040A8 and ProtoPingRequest2 0x404140, 0x4041D8, ProtoPingResponse 0x404288 | ICMP-style pings for the ping column in the lobby. |
| `name` | `look` / `done` + `addr` / `free` | _SocketLookup 0x4045A0, _SocketLookupDone 0x404438, _SocketLookupFree 0x404518 | DNS lookup. |
| `strt` | `dump` | func_00402A60 | Debug output (unverified). |

The IRX also holds EA's SSL certificate authorities ("OTG Certificate Authority", "OTG3 Certificate Authority").
Answering at the stubs means none of that is needed: the port sees the messages before encryption.

Host names and ports in the program (verified strings):

| Use | Value | Where |
|---|---|---|
| Lobby redirector | `*ps2burnout05.ea.com`, port 21800 | `CB3OnlineConnectingPage::PrepareLobbyConnect` 0x3471E0 and `UpdateISP` 0x346DF0 |
| NAT helper | `demangler.ea.com`, port 3658, game id `burnout3-ps2-2004` | func_00230C50 (CGtNATDataManager, ProtoMangle step) |
| Terms of service | `http://msgconn.beta.ea.com/easo/cso05/pub/TOSAC.txt` | strings 0x4C9110, 0x4D38D0 (also given by `conf` `TOSAC_URL`) |
| Buddy server | from the lobby's config (`BUDDY_SERVER`, `BUDDY_PORT`, or `BUDDY_URL` in a `news` reply) | func_0033A600, `RespCallback` 0x33C740 |

### 1.3 The lobby protocol (Aries)

**Frame** (verified from ProtoAriesSend 0x403190): a 12-byte header, then the body.

```
0   4 bytes  kind: four characters, for example 'auth' (big endian)
4   4 bytes  code: 0 in requests; a status code in replies (for example 'dupl', 'pass'), unverified for pushes
8   4 bytes  total length, header included (big endian)
12  body     text: TAG=VALUE fields; a request built with length < 0 sends strlen + 1 (NUL included)
```

Bodies are built and read with EA's TagField routines (TagFieldSetString 0x40FD88, TagFieldSetNumber 0x40FA48,
TagFieldFind 0x40F280, ...). The exact text form (separator, quoting, binary fields) is in those routines and is
unverified here; the embedded lobby must use them, or match them exactly.

Error codes the game knows (`ConvertDirtySockError` 0x336F10): `self down shar tmip nlok uusr nmem pass uviw canc
busy invp ufmt asta aght new0 ngam ghst cdev tsta maxp team xist nfnd nsrv ajoi join itrn elen iper tosa chal npri
iadr igno econ rang spam gend bogu pmal blak nkik auth onln badc over time soon quit kick wolf disa full gpar same
rsrv logn filt nown pset room nrom host defp strt umac ugam ulst urom dupl miss dber imst`.

**Connection flow** (verified states in `LobbyApiUpdate` 0x406E20):

1. `init`: if the address starts with `*`, the session is secure: connect to port + 1 and call `sess secu` (unless
   `sess stat cryp` is already non-zero). Then `rdir`: connected to the **redirector**. On the session's own
   "connected" frame (kind and code -1) the client sends `@tic` with the text `RC4+MD5-V2` and `@dir` with the
   create-time record. The `@tic` reply's body goes to `sess keys` as it came.
2. The `@dir` reply carries `ADDR`, `PORT` (both ignored when `DIRECT` is present), `SESS`, `MASK`. With an address
   the client disconnects and connects to it: the **slave**, the real lobby server ("connecting to slave @ ..."),
   state `conn`. With none it disconnects with a type-3 `disc` / `down` event and `DOWN`'s text. A close frame (code
   0xFEFEFEFE) while the session has crypto starts again from `init`.
3. On the slave's "connected" frame the client sends `addr` (its own `ADDR` / `PORT` from `sess stat ladr` / `lprt`),
   `skey` (`SKEY` = the 10 bytes "Public Key" as binary) and `news` `NAME=7`, state `skey`. The `skey` reply's `SKEY`
   (16 bytes, binary) becomes the password key; a `skey` or `sele` reply with code 0 moves to `idle`. (Correction:
   `SKEY` does not go to `sess keys`; the `@tic` reply does.)
4. The `news` reply with code `new7` is the config (`BUDDY_SERVER`, `BUDDY_PORT`, `NEWS_URL`, `TOSAC_URL`, ...),
   followed by a type-3 `conn` event. Then `sele` (subscriptions), the login (`auth` or `acct`: state `auth` /
   `acct` on code 0; a reply code `auth` disconnects), `pers`, `move`, and so on (2.2). `auth`, `acct` and `pass`
   requests carry `PASS` scrambled: TagFieldSetCrypt with `@dir`'s `MASK` text as the key and `MASK=<SESS>`, or,
   once `skey` gave a key, CryptSSC2 with that key and a `~` before it. The embedded lobby must undo one of them, or
   accept any password.
5. Keepalive: the server sends `~png`; the client answers at once with the same frame (its `TIME` replaced by the
   last server ping, when there is one); its `REF` date sets the client's clock. Every frame renews a 60 s deadline
   (`itim`; the connect's own is 120 s); a request older than 30 s (`rtim`) disconnects with `time` ("lobbyapi:
   timing out due to %d ms ... transaction delay"). Online-ea.md section 4.7 has the handlers of every frame.

**Requests the game sends** (verified: the method, its address and the fields it sets):

| Kind | Sent by | Fields |
|---|---|---|
| `@dir` | LobbyApiUpdate | the create-time fields `VERS`, `SKU`, `SLUS`, `LANG`, `FROM`, `MID` (values include `FLM/A1`, `FLAME`, `SLUS-FLAME`; the exact pairs are unverified) |
| `addr`, `skey` | LobbyApiUpdate | `ADDR`, `PORT`; `SKEY` |
| `news` | LobbyApiUpdate; GetGameNews 0x338190 | `NAME` (7 = config; the news page asks with another number) |
| `sele` | func_0033A2E0 | `MYGAME=1 GAMES=1 ROOMS=1 USERS=1 MESGS=1 STATS=1 RANKS=0` |
| `auth` | LogInToServer 0x33A360 | `NAME`, `PASS`, `TOS` |
| `acct` | RegisterAccount 0x33AD10 (func_0033AE60) | `NAME`, `PASS`, `MAIL`, `PMAIL`, `BORN`, `GEND`, `FROM`, `LANG`, `SPAM`, `ALTS`, `DEFPER` |
| `edit` | RegisterAccount | `NAME`, `PASS`, `CHNG`, `MAIL`, `SPAM` |
| `cper` / `dper` / `pers` | CreatePersona 0x33A850 / DeletePersona 0x33A7C0 / SelectPersona 0x33A8F0 | `PERS`, `ALTS` / `PERS` / `PERS`, `CDEV` |
| `lost` | LostPassword 0x3389B0, LostAccountName 0x338A30 | `NAME` or `MAIL` |
| `move` | JoinLobby 0x338260, UpdateRejoinGameFSM 0x33B710 | `IDENT` (room), `NAME` |
| `gcre` | CreateGame 0x339F50 | `NAME`, `PASS`, `PARAMS`, `MINSIZE`, `MAXSIZE`, `SYSFLAGS`, `ROOM` |
| `gjoi` | JoinGame 0x339C50 | `NAME`, `PASS`, `USERPARAMS` (then a `gset`) |
| `gset` | UpdateGameParams 0x337D60, UpdatePlayerParams 0x337F90, LaunchComplete 0x338D60, KickPlayer 0x337870, LeaveGameImmediately 0x335DE0 | `NAME`, `PASS`, `ROOM`, `MAXSIZE`, `MINSIZE`, `PARAMS`, `USERPARAMS`, `SYSFLAGS`, `KICK` |
| `gsta` | BroadcastLaunch 0x338E20 | `NAME` (the host starts the game) |
| `glea` / `gdel` | func_00339AA0, func_0033B4B0 | `NAME`, `FORCE`, `FORCE_LOCK` |
| `gget` | func_00338540, UpdateRejoinGameFSM | `IDENT` |
| `mesg` | SendChatMessage 0x3379D0, BroadcastArbitaryMessage 0x338C70, KickPlayer | `TEXT`, `ATTR`, `PRIV` (chat, and the game's own lobby messages as `"%d,"` lists) |
| `onln` | GetRoomUserIn 0x3388C0 | `PERS` |
| `rept` | func_003361C0 | `PERS`, `TYPE` (honest, goodsession, badname, language, cheating, screaming, harassment) |
| `rank` | func_00336410 | `WHEN`, `REPT`, `AUTH`, `VENUE`, `NAME%d`, `TEAM%d`, `WEIGHT%d` (a race result report) |
| `snap` / statbook `cate`, `list` | `_LobbyStatbookCreate` 0x40E440, ReleaseRanking 0x336DF0 | ranking views |

**Messages the server pushes** (verified handlers in LobbyApiUpdate; field lists from the parsers):

| Kind | Meaning (names partly unverified) | Fields read |
|---|---|---|
| `+who` | a user's record (yourself after login) | `LobbyApiExtractUserRecord` 0x409618: `I N F A P S X G AT CL LV MD WT WI R HW US RP MA LA` |
| `+rom` | a room | `I N H D F A T L P`, `RI RT RM RF` |
| `+pop` | room populations | `Z` and counts |
| `+usr` | a user in the room | the user record |
| `+uss` `+ust` `+usm` | user sets (groups) | `_LobbyApiExtractUserSet` 0x4054F8: `I T SF CF O S N D P` |
| `+gam` `+agm` `+sst` | games in the room (list, add, status) | `IDENT`, `NAME`, the play record; `R P O N S` |
| `+mgm` | **my game**: its full record (event `play`) | `LobbyApiExtractPlayRecord` 0x4090E8: `IDENT NAME SELF HOST PARAMS ROOM CUSTFLAGS SYSFLAGS COUNT MINSIZE MAXSIZE NUMPART SEED WHEN AUTH`, per player `OPID%d OPPO%d ADDR%d LADDR%d MADDR%d OPPART%d OPPARAM%d OPFLAG%d PARTSIZE%d PARTPARAMS%d`, and `SESS` (`"%s-%s-%08x"`) |
| `+ses` | session (reads `PERS`) | unverified |
| `+msg` | a chat or game message (event `chat`, `F` flags) | `N`, `T` (`ChatCallback` 0x33C390) |
| `+rnk` `+snp` | ranking rows and snapshots | `S I N F G`; `D A N S` |
| `+bud` | buddy-related room info | `LIDENT LCOUNT IDENT COUNT NAME FLAGS` |
| `~png` | server ping | `REF` |

The players' addresses for the race come from `+mgm`: `ADDR%d` (public) and `LADDR%d` (local) per player, read by
func_00338EA0 with `SocketInAddrGetText`. `SEED` and `SESS` are shared by all players of the game.

### 1.4 Buddy, rankings, news, accounts

- **Buddy:** a second protocol, `BuddyApi` / `HLBApi` (0x4126E8-0x41A158), with upper-case kinds: `AUTH`, `ROST`
  (roster), `RGET`, `RADD`, `RADM`, `PADD`, `PDEL`, `PSET` / `PGET` (presence), `SEND` / `BRDC` / `RECV` (messages),
  `GINV` / `GRVK` / `GNOT` (game invites), `USCH` (user search), `EPST` / `EPGT`, `PING`. It connects to the buddy
  server named by the lobby config (`HLBApiConnect` from `CGtBuddiesPS2DirtySock` 0x360800). Its transport is
  probably a second Aries session (unverified). The menus: `B3OnlineBuddiesMenuPage` and friends.
- **Rankings:** `rank` reports results after a race; `snap` and the statbook (`cate`, `list`) read the tables
  (`_LobbyStatbookCreate` 0x40E440, `_LobbyRankSnapCb` 0x40C078, `GetRankingData` 0x336950). Menus:
  `B3OnlineRankingsState` 0x369690.
- **News and terms:** `news` with `NAME=7` returns the config; the news page fetches `NEWS_URL` and the terms
  `TOSAC_URL` over `htps`. `GetUsersStats` 0x336150 fetches an HTML page over `htps`.
- **Accounts:** `acct` creates an EA account (saved on the memory card by the account pages); `auth` logs in with
  name and password; the reply lists `PERSONAS` and may carry `CPAT`, a cheat-check challenge answered by
  `CheatCalcResponse` 0x409C50. `pers` selects a persona; its reply carries `LKEY` and `PERS`.
- **DNAS:** the game runs Sony's DNAS check through DirtySock's loader (`DirtyDnasInit` 0x41BE58 from
  func_0026C0A0, `CB3NetworkManager` DNAS status). The port must answer it as passed. Where exactly to answer it is
  unverified.
- **Network configuration:** the game reads "Your Network Configuration" files through `sceNetcnfif*` and the
  select-config page (`B3OnlineSelNetConfigPage` 0x3464A0). The port must offer one built-in configuration.

### 1.5 The in-race peer-to-peer traffic

**Socket** (verified): `CGtPS2LibNet` opens one UDP socket on **port 3658** (0xE4A, func_0022E110 case 6;
`ChangePort` 0x22E830 moves it). Three threads, each sleeping to the next VBlank:

| Thread | Address | Work |
|---|---|---|
| TCP | func_0022E200 | `sceInsockConnect` / `Shutdown` state machine for the TCP socket (used for UPnP's HTTP, `Connect` 0x22E9D0, `Send` 0x22E960, `Receive` 0x22E900) |
| receive | func_0022E300 | `sceInsockRecvfrom` into a ring of 32 packets (data, length, address, port) |
| send | func_0022E560 | drains a ring of 32 queued packets with `sceInsockSendto`, every VBlank |

`SendTo` 0x22EDE0 queues a packet (and first offers it to func_002514A0, a hook that may swallow it: probably the
network-conditions simulator or the comms tool, unverified). `ReceiveFrom` 0x22EC60 pops one.

**NAT handling** (verified in outline): `CGtNATDataManager` tries, per peer, UPnP on the home router
(`FindGatewayDevice` 0x233C50: SSDP search, description fetch, XML parse; `SetUpAPortMapping` 0x2321E0,
`RemoveAPortMapping` 0x231B30, `GetGatewayExternalAddress` 0x233410) and EA's NAT helper (func_00230C50: `mngl crea`
to `demangler.ea.com:3658`, `mngl conn` with the peer's tag, `mngl cmpl` until it reports > 0 (found) or < 0
(failed)). After 10 seconds without an answer it falls back to the plain port 3658. The peers then exchange NAT data
and test messages and agree that all NAT data is final (`B3NetworkAllNATDataFinalisedMessage`).

**Messages** (names from the prototype maps; their retail type numbers are unverified):

| Message | Purpose |
|---|---|
| race update (`CB3NetworkRaceUpdateMessage`) | the sender's car: a 3x4 matrix, velocity and angular velocity, driving controls (`CNetworkControls`), boost and crash state, aggression flags against each other player (6x6 interaction arrays: shunts, slams, trading paint, takedowns), and crashing traffic cars (index, matrix, velocities) |
| start countdown, race ready, finished race, game mode status | race flow |
| ping, sync time | latency and a shared network clock (`CGtSyncTimeHost` / `Client`) |
| host keepalive, new host | host liveness and host migration (`HostMigrationEnterGame` 0x26CAB0) |
| NAT data, NAT test connection, NAT ProtoMangle test, NAT finalise, all NAT data finalised | connection set-up |
| has headset, headset control / status, voice | USB headset chat (`CGtNetworkHeadset` 0x2BF7F0-) |
| replay header / body | sharing replays after a crash event (`ReplayBodyMessageArrivedCallback` 0x26E380) |

**Header** (unverified: Burnout Revenge's layout of `CGtNetworkMessage`, a year newer): `u8 CRC`, `u8 game id`,
`u8 flags` (reliable, ack, nack, encrypted, sender), `s8 type`, `u16 frame`. Reliable messages are acked and
resent (`CheckForAck`, `CheckForNack`, `AddBufferedReliableMessage`). Contents may be encrypted with a key from the
lobby (`SetEncryptionKey`, `ShouldWeEncryptMessageContents`; the lobby's `GetSessionKey` 0x337B00).

**This is state sync, not lockstep.** Each copy runs its own car's physics; the other cars are driven by
`CB3NetworkCarPhysics` from the updates, with prediction by frame number (`ApplyRaceCarDataReadyForPredictive
Application`, `WeWantToDoPhysics` 0x269B70). Copies do not have the same game state, so the RAM-hash comparison of
the lockstep prototype does not apply. "Identical gameplay" here means: the game's code is unchanged, and it gets
the datagrams the network delivers.

**Rate:** the send thread flushes every VBlank; how often a race update is queued (`SetSendFrequency`,
`IsOurTurnToSend`, `BandwidthIsAvailableForCrashingTraffic`) is unverified. Players per game: the interaction
arrays have 6 slots and Revenge's manager has 5 remote players, so 6 is likely (unverified). Bandwidth is small by
today's standards: the PS2 game was made for 2004 broadband (unverified figure: well under 100 KB/s per player).

### 1.6 Which layer to replace

| Layer | What the port would write | Verdict |
|---|---|---|
| Real sockets to a stand-in EA server (let the game connect to `ps2burnout05.ea.com` through a DNS override) | an IOP socket stack, plus SSL with EA's certificates and RC4 on the IOP side, and a server for every player to reach | No: the crypto lives on the IOP, which the port does not run, and it needs a public server. |
| **The IOP boundary** (DirtySock RPC stubs, libinsck / libnet / netcnfif entry points) | DirtySock's EE library as C (below); about 40 DirtySock RPC rows; the Sony network libraries replaced whole at their entry points (the way the standalone plan already treats them); the network configuration and DNAS answers; a transport below them | **Yes.** It matches how the port answers every other IOP module. The lobby messages arrive in plain text. EA's client code, the game's lobby class and its netcode run as retail wrote them. |
| DirtySock's API as the game calls it (replace `LobbyApiRequestCB`, `TagField*`, `DispList*`, the callbacks with the port's own code) | a re-implementation of EA's client library from its behaviour | No: the game reads replies through TagField and the display lists directly, so every difference in their behaviour shows in the menus or breaks a flow. |
| New menus of the port's own | everything | No: it would not be the game's online mode. |

**DirtySock's EE library as C.** The 553 `ea` functions are pure logic above the RPC stubs: message building and
parsing, lists, hashing, the LobbyApi and BuddyApi state machines. They should be written from the retail asm as C
in a new `src/libs/ea/`, by the same mechanism as `src/libs/rw` and `src/libs/sce` (decomp2host port tracks, one
`// 0xADDR` line per function), the choice already made for RW Audio's EE side. The RPC stubs become platform rows.
A smaller first step is possible: port the lobby path (sockets helpers, LobbyApi, TagField, DispList, Hasher,
PingManager, Utf8, Cheat, LobbyTime) and answer the buddy and DNAS entry points with "not available" until they
are ported. Which entry points the game reaches with buddies off is unverified.

Phase 0a's result ([online-ea.md](online-ea.md) section 4.3): with the stubs written as C too, the boundary is the
RPC layer's eight entry points -- RpcBind (0x4012A8) and the call func_004011E0 (0x4011E0), with RpcStartEE, RpcStopEE,
RpcSync, RpcDone (the game calls it too), RpcElapsed and the library's debug printf -- plus the IRX's side effects the
stubs read back (reply words, reply areas, frames in the receive buffers, callbacks), not one row per stub. They are
rows of src/native/platform_dirtysock.cpp.

So: **port DirtySock's EE side; answer the IOP boundary; run an embedded Aries lobby in the host's copy; carry the
game's own UDP traffic between virtual addresses over the port's transport.** The race netcode is not touched.

## 2. The embedded host lobby

### 2.1 Shape

- The hosting player's copy runs a small Aries server in the port (host code, not guest code): rooms, users, games,
  chat. It has no persistent state beyond one session (rankings: section 2.4).
- Every copy, the host's included, reaches it the same way: the `name` rows resolve `ps2burnout05.ea.com` (and the
  other EA names) to a virtual address, and the `sess` rows send the frames to the lobby over the overlay link
  (section 3.1). The host's own copy uses an in-process path.
- `sess secu` and `sess keys` are accepted and do nothing. `sess stat cryp` answers "established", so the game's
  secure path proceeds. (The exact values the game expects are unverified.)
- **Virtual network.** The lobby gives each player a virtual IPv4 address, for example `10.66.0.N`, and puts it in
  both `ADDR%d` and `LADDR%d`. Each copy's `sceInet` rows report its own virtual address as the adaptor's. The
  `sceInsock` rows carry a datagram for `10.66.0.N:3658` to player N over the overlay. The game believes all players
  sit on one LAN.
- The redirector and the slave are the same lobby: `@dir` answers with the lobby's own virtual address and port.

### 2.2 Minimum message set from login to a started race

Ordered as the game sends them. "Host answers" is what the embedded lobby must send back. Reply fields beyond those
the game reads (section 1.3) are optional. The order of pushes and the exact reply codes are unverified and are the
first thing phase 1 checks.

| Step | Game sends | Host answers |
|---|---|---|
| 1 | `@tic`, `@dir` | `@dir` reply: `ADDR`, `PORT`, `SESS`, `MASK` |
| 2 | (reconnects) `addr`, `skey` | `addr` reply; `skey` reply with an `SKEY` (any value; the port ignores it) |
| 3 | `news` `NAME=7` | `news` reply: the config. `NEWS_URL` and `TOSAC_URL` point at the port's own text (2.4); `BUDDY_SERVER` / `BUDDY_PORT` at the lobby, or are left out (buddies are not in the minimum) |
| 4 | `sele` | `sele` reply |
| 5 | `auth` (or `acct` first for a new account) | `auth` reply: `NAME`, `ADDR` (the virtual address), `PERSONAS` (the profile name), no `CPAT`. Any name and password are accepted. Then a `+who` for the player |
| 6 | `pers` | `pers` reply: `PERS`, `LKEY`; then `+rom` for each room and `+pop` |
| 7 | `move` `IDENT=<room>` | `move` reply; `+usr` for each user in the room and to the others for the newcomer; `+gam` for each game |
| 8 | (host player) `gcre` | `gcre` reply with `IDENT`, `NAME`; `+mgm` to the creator (the play record with one player); `+gam` to the room |
| 9 | (each joiner) `gjoi`, `gset` | `gjoi` reply; `+mgm` to every member with the player list (`OPID%d`, `OPPO%d`, `ADDR%d`, `LADDR%d`, `OPPARAM%d`, `OPFLAG%d`), `SEED`, `SESS`; `+gam` update to the room |
| 10 | `gset` (options, ready flags), `mesg` (lobby messages between players) | `+mgm` updates; `+msg` to the named players or the game |
| 11 | (host player) `gsta` | `gsta` reply; a final `+mgm` with the launched `SYSFLAGS` to every member (and `+ses` if the game waits for it: unverified) |
| 12 | `gset` from LaunchComplete | `+mgm` |
| always | answers to `~png` | `~png` every few seconds; never a `time` disconnect while the race runs |

After step 12 the game connects the players itself (section 1.5), with the local rows of 2.3 making that quick.
After the race: `rank` (accept, or record locally), `glea` / `gdel` (update the game and the room), and the players
are back in the room at step 7.

Not in the minimum, to add later: `onln`, `gget`, `rept`, `lost`, `edit`, `cper` / `dper`, `snap` and the
statbook, `room`, buddies, kicks (`gset KICK`), the rejoin path (`UpdateRejoinGameFSM` 0x33B710).

### 2.3 What each copy answers locally

| Rows | Answer |
|---|---|
| SMAP load (`B3NATIVE_NET_ADAPTER` exists today) | success, only when online is on |
| `sceNetcnfif*`, ezNetCnf / netcnfif module calls | one built-in configuration ("PC network"), so the select page has one entry |
| `sceLibnet*`, `sceInet*` interface calls | an interface that is up, with the player's virtual address |
| DNAS | passed |
| `netw` | connected |
| `name` | the EA host names map to the lobby's virtual address; nothing else resolves |
| `ping` | the overlay link's measured round trip to that address |
| `htps` | small local texts for the terms of service and news (the port's own words; nothing from EA's servers) |
| `mngl` | `cmpl` reports success at once, with the peer's virtual address and port 3658 |
| UPnP (SSDP to 239.255.255.250:1900 and HTTP over `sceInsock`) | no gateway: the search gets no reply. Whether the game then waits a long time is unverified; a quick "not found" may be needed |
| `sceInsock*` UDP on port 3658 | the overlay (3.1). `recvfrom` never blocks the host; it returns "no data" as the PS2 did after its receive timeout |

### 2.4 Accounts, codes and rankings

- **Accounts:** the embedded lobby accepts any account name and password; account creation succeeds locally. The
  persona is the player's profile name. Two players with the same name get a suffix (`dupl` handling exists).
- **Invite code:** identifies the lobby (one host's copy). Anyone with the code reaches its rooms.
- **Coded games:** inside the lobby, the game's own game password (`PASS` in `gcre` / `gjoi`) makes a private game,
  as on EA's servers. The port can fill the password from a short code shown in the launcher.
- **Rankings and news:** local to the host, or left empty in the first version. A host could keep a small rankings
  file; nothing is shared between lobbies.

### 2.5 When the host leaves

The lobby lives in the host's copy, so it ends when the host quits: the others get the game's own disconnect message
(`disc` / `down`). The race itself has host migration in the game's netcode, but that does not cover the lobby.
Moving the lobby to another player (its state is small: rooms, users, games) is possible later; it is not in the
plan below.

## 3. Serverless rendezvous

### 3.1 The overlay link

- One UDP socket per copy carries everything for a peer: the lobby stream (Aries frames, made reliable and ordered
  by the port, as `net_lockstep.h` already does for inputs), and the game's datagrams for that peer's virtual
  address. One hole punched per peer pair is enough.
- Guests always need a link to the host (the lobby). The game's race traffic is a mesh, so guests also link to each
  other; when a guest pair cannot link, the host forwards their datagrams (3.4).
- Every datagram is authenticated and encrypted with a key derived from the invite code and a per-session secret the
  host hands out after the join, so a third party that sees the rendezvous cannot inject traffic.
- Keepalives every 15 s on an idle link (NAT mappings, CGNAT ones especially, can expire after 30 s).
- IPv6 is used when both sides have it; the game never sees it (it sees only virtual IPv4).

### 3.2 The invite code

A short code (for example 6 characters from an alphabet without look-alike letters, about 30 bits) names a lobby for
the time it is open. It is not a secret against a determined attacker: anyone who guesses a live code can try to
join, and the host's copy may ask before admitting a player. A longer "direct" code (about 13 characters) can also
carry the host's public address and port, so it works with no lookup at all (3.3, option A).

### 3.3 Options compared

| Option | How a code becomes a connection | Needs | Strengths | Weaknesses |
|---|---|---|---|---|
| **A. Direct code** | the code holds the host's public IPv4 or IPv6 address and port (learned by STUN, or from a UPnP / NAT-PMP / PCP mapping) | the host reachable from outside: a port mapping, a full-cone NAT, or IPv6 with the port open | no lookup, no third party at join time | fails behind most NATs unless the host's router maps the port; fails behind CGNAT for IPv4 |
| **B. STUN + public tracker** | both sides learn their public address from public STUN servers; both announce to a public UDP BitTorrent tracker (BEP 15) under an info-hash derived from the code; the tracker returns the other side's address; both send at once (hole punching) | public STUN servers and trackers, run by others | one round trip; trackers are simple and plentiful | depends on third parties' goodwill and uptime; the tracker sees addresses; the peer list carries only an address and a port, so the exchange of extra data (local addresses, IPv6) needs a second step over the punched path |
| **C. STUN + public DHT** | the host stores a signed, encrypted record (BEP 44 mutable item: public address, LAN addresses, IPv6, a nonce) under a key from the code in the BitTorrent mainline DHT; the joiner looks it up | DHT bootstrap nodes, STUN servers | no single third party; a large, long-lived network; carries a small record | lookups take seconds; a DHT client is real work; short codes can be enumerated (records must be encrypted and short-lived) |
| **D. Community relay** | an optional small program (rendezvous plus a TURN-style relay) that someone chooses to run; players enter its address | someone runs it | works through every NAT, and over TCP when UDP is blocked; also gives browse / quick play | a server, even if optional; adds latency; its operator sees the traffic size and addresses |
| **E. LAN broadcast** | the host answers UDP broadcasts (or a multicast group) on the LAN with its code and address; the browse page lists them | nothing | instant, no internet; works for any LAN party | LAN only; firewalls and macOS's local-network permission can block it |

### 3.4 NAT types: what works and what fails

| Situation | Hole punching (B, C) | Fallback |
|---|---|---|
| Both behind ordinary home routers (endpoint-independent mapping, "cone") | works | none needed |
| One side with a port mapping (UPnP / NAT-PMP / PCP) or a public address | works; A works too | none needed |
| Both behind the same router | the public addresses may not hairpin; the LAN addresses in the record work | LAN broadcast (E) |
| CGNAT (100.64.0.0/10) on one side, usually endpoint-independent | usually works; no port mapping possible; short mapping timeouts | keepalives; IPv6 if the carrier offers it (most do) |
| Symmetric NAT on one side, cone on the other | sometimes works (the cone side learns the real mapping from the first packet; port prediction helps a little) | host relay, then D |
| Symmetric NAT on both sides (some mobile, corporate, some CGNAT) | **fails** | host relay if both can reach the host; otherwise D |
| UDP blocked (some corporate, school, hotel networks) | **fails** | D over TCP / TLS only |
| Both on IPv6 | works with simultaneous sends through stateful firewalls; no translation | none needed |

The **host relay** is the cheap middle step: the host forwards the datagrams of a guest pair that cannot link
directly. It costs the host upload bandwidth (the pair's race traffic) and adds latency, but needs no extra party. It
does not help a guest that cannot reach the host at all.

Honest limits: with no community relay configured, a player whose network blocks UDP, or who is behind symmetric NAT
while the host is too, cannot join. Options B and C also depend on public infrastructure that other people run
(STUN servers, trackers, DHT nodes). No player has to run anything, but the port should try several of each and say
clearly which step failed.

### 3.5 Recommendation

1. LAN broadcast first (E): no internet, instant, and the easiest to test offscreen.
2. Internet: candidates in the style of ICE (LAN addresses, public address from STUN, IPv6 addresses, a mapped
   port from UPnP / NAT-PMP / PCP when the router allows it), exchanged through a public tracker (B) with the DHT (C)
   as a second source. All candidate pairs are tried at once; the first that answers wins.
3. Host relay for guest pairs that fail.
4. The direct code (A) as a no-lookup option for hosts that have a mapped port or IPv6.
5. The community relay (D) as an opt-in setting, never a default, for the cases nothing else covers.

## 4. A phased plan

Each phase has a check that runs offscreen in WSL (no window). Two-instance checks follow the pattern of
`tools/native/net_check.sh` (two native_play runs, `127.0.0.1`, killed by PID) and need real-time pacing, because
the game's network clock runs on game time and both copies must advance together. With online off, every phase
must leave `make test`, the race checks and the golden checks (140 PASS) as they are.

| Phase | Work | Offscreen check |
|---|---|---|
| 0a. DirtySock EE as C | `src/libs/ea/` written from the retail asm: first the lobby path (LobbyApi, TagField, DispList, Hasher, PingManager, helpers), then BuddyApi / HLBApi | `make test`: unit tests per family (TagField round trips and edge cases, DispList order and filters, LobbyApi request queue) written from the asm's behaviour; the units build in `make -j8 build/native_play`; golden unchanged (none of it runs offline) |
| 0b. Adaptor and configuration | `--online` turns on: SMAP loads; the `sceNetcnfif`, `sceLibnet`, `sceInet` and module rows; DNAS passed; `netw` connected. `sess` rows answer "cannot connect" for now | a new front-end tour reaches the network-configuration page and the "connecting" page, and the game shows its own "cannot connect" message, with no missing function and no fatal RPC. Golden unchanged |
| 1. Embedded lobby, one copy (under way: 4.2) | the Aries lobby in the port (frames, TagField text, rooms, users, games); `name` and `sess` rows connected to it in-process; local `htps` texts | unit tests of the lobby (frames in, frames out, recorded transcripts); one native_play with `--online-host` logs in, selects a persona, enters a room and creates a game; screenshots of the room and game pages; a log of every frame each way |
| 2. Two copies, lobby only | the overlay link (reliable stream over UDP, the `net_lockstep.h` transport reused); `--online-join 127.0.0.1:<port>`; `+usr`, `+gam`, `+mgm` between them; chat | two native_play runs: the joiner sees the host's game, joins, and both logs show the same `+mgm` with two players; both screenshots show both names in the game lobby |
| 3. Race start on the game's own P2P | `sceInsock` UDP rows over the overlay with virtual addresses; `mngl` answered; UPnP not found; `gsta` | the two runs pass the game's NAT stage, load the same track and reach the countdown; then a scripted race to the results and back to the room. Repeated with `--net-sim` loss and jitter. Pass: both runs reach the results page with both players listed |
| 4. Codes on the LAN | invite codes; LAN broadcast discovery; a browse list from broadcasts | two runs on loopback: the joiner is given only the code and reaches phase 3's race start |
| 5. Internet rendezvous | STUN client, tracker client (and later DHT), candidate checks, keepalives, encryption from the code | unit tests with an in-test STUN server, tracker and NAT simulator (cone, port-restricted, symmetric, CGNAT timeouts): cone pairs punch; symmetric pairs report failure and fall to the relay. A two-PC test over the internet is manual |
| 6. Relays | host relay; the optional community relay program | three runs (needs the three-instance allowance) with the simulator blocking one guest pair: the race still starts, and the log shows that pair relayed |
| 7. The rest of the game | the launcher's Host / Join / code page; quick play and browse (from LAN broadcasts, or a public key on the tracker / DHT); rankings and news texts; buddies; kicks; rejoin | front-end tours over the online pages with two runs |

Order matters: phases 0a-3 prove that the game's own flow and netcode run on the port; codes and NAT come after.
A first two-PC session needs phase 3 plus a direct address (a LAN or a VPN overlay), like the lockstep prototype.

### 4.1 Phase 0b: the adaptor and the network configuration (2026-11-16)

`native_play --online` (env `B3NATIVE_ONLINE=1`; the older `B3NATIVE_NET_ADAPTER=1` is the same) makes the platform a PS2
with a network adaptor on a local network. Off (the default) nothing of it is reached: SMAP still fails to load, the
ONLINE row is greyed, and every row below is fatal if a call gets there. The rows are in
`src/native/platform_netcfg.cpp`; the unit tests are `online0b_*` in `tests/test_native_platform.cpp`.

What the game does after the main menu's ONLINE row, read from the game's own code (the functions are native; the names
are the decomp's):

1. `CB3Game::PrepareHardware` loads the IOP modules; SMAP now loads (an id like the others), so the adaptor flag
   `D_01E3D597` stays set and ONLINE is not greyed.
2. The **network configuration list** is built by CGtPS2LibNet's start-up thread (`func_0022E110` state 3, `func_0022DEF0`):
   `sceNetcnfifInit`, `sceNetcnfifCreateMc2Thread(1)`, `ezNetCnfInit` (`sceSifSearchModuleByName("eznetcnf")`, then
   `sceSifBindRpc(client, 0x75499128)` until the client's server word, +0x24, is set), `ezNetCnfGetCombinationList`
   (RPC function 1), then for each entry `ezNetCnfGetCombination` and `ezNetCnfGetProperties` (RPC function 2),
   `ezNetCnfExit`, and the Mc2 thread and netcnfif closed again. A count <= 0 is an error: -15 is "no network
   configuration found", -14 / -1 "configuration unusable", others a generic error (the game's `GetAdapterErrorString`
   texts); the page that shows it is `CB3OnlineRetrieveConfigsPage`.
3. The **select page** (`CB3OnlineSelNetConfigPage`) lists the entries that the list marks usable.
4. The **interface** comes up in the same thread (state 5, `func_0022DB20`): `sceLibnetInitialize`, the handler
   registered, `ezNetCtlInit` (module `eznetctl_inet`, RPC 0x75488909), `ezNetCtlSetProperties(properties)` (a 0x1340-byte
   block DMAed to the IOP, then events awaited), `ezNetCtlUpInterface`, then every 60 frames `ezNetCtlGetStatus` until the
   state word is 3 (connected), 0 (failed, game error 8) or the 30 s limit (error 9); `sceLibnetWaitGetAddress`,
   `sceInetAddress2String` and `sceInsockInetAton` give the address text and word, `sceInetInterfaceControl(13)` the netmask.
   Then state 6 makes the datagram socket (`sceInsockSocket(2, 2, 0)`, `sceInsockBind` to port 3658) and state 7 is "ready".

The PC's answer: **one configuration**, "PC Network" (ethernet, usable, the default entry), whose interface is up on the
second status poll with the address 192.168.0.10 / 255.255.255.0 (a placeholder: nothing is sent yet). Where each call is
answered:

| Call | Where | Answer |
|---|---|---|
| `sceSifLoadModule` SMAP | platform_sif.cpp | the module's id (was -1) |
| `sceSifSearchModuleByName` | platform_sif.cpp | `eznetcnf` and `eznetctl_inet` found (ids 0x40, 0x41); another name is fatal |
| `sceSifBindRpc` / `CheckStatRpc` / `CallRpc` | platform_sif.cpp -> netcfg | servers 0x75499128 (ezNetCnf) and 0x75488909 (ezNetCtl) served at once; any other server is fatal as before |
| `sceSifStopModule` / `UnloadModule` | platform_sif.cpp | 0 for those two modules |
| `sceSifSetDma` | netcfg | one transfer, to ezNetCtl's IOP buffer; the DMA id |
| `sceNetcnfifInit` / `Term`, `CreateMc2Thread` (ahead of the native libmc2 one) / `DeleteMc2Thread` | netcfg | nothing bound; a thread handle 1 |
| `sceSifMInitRpc`, `sceLibnetInitialize` / `RegisterHandler` / `UnregisterHandler` / `Terminate`, `sceInsockTerminate` | netcfg | 0 |
| `sceLibnetWaitGetAddress`, `sceInetGetInterfaceList`, `sceInetInterfaceControl` (9 address, 13 netmask), `sceInetAddress2String`, `sceInsockInetAddr` / `Aton` | netcfg | interface 1, 192.168.0.10, 255.255.255.0; the string and byte conversions as the BSD ones |
| `htonl` / `htons` (0x2372F8, 0x237320), `sceInsockSocket` / `Bind` / `Shutdown` | netcfg | the swaps; a socket number; the bind taken |

The two IOP servers' reply layouts (what the game's wrappers read):

| Server, function | Send block | Reply |
|---|---|---|
| ezNetCnf 1, combination list | +0 EE buffer (0x800), +4 flags (7), +0x10 the config file path | the word at the reply area: the count (1); the buffer: +0 the count, +4 the default entry (1-based), then 0xC8-byte entries from +0x30: +0 usable (0), +4 type (1 ethernet; 3 is hidden), +8 the combination name (0x40), +0x48 the shown name, +0x88 the help text |
| ezNetCnf 2, properties | +0 EE buffer (0x1340), +0x10 path, +0x110 the combination name | the word: 0 (>= 0 is ok); the block is written (zeroed) |
| ezNetCtl 0 | - | the IOP address of the properties' buffer (any nonzero) |
| ezNetCtl 1 | - | applies them: 0; event 1 is queued |
| ezNetCtl 3, status | - | 0x180 bytes: +0 result 0, +0x10 the status text (empty), +0x110 a 0x38 block with +0x30 the state: 0 down, 2 starting (first poll after up), 3 connected |
| ezNetCtl 4, wait for an event | the timeout | the next queued event (1 after the properties, 11 after down) or -1 |
| ezNetCtl 5 / 6, up / down | - | 0; down queues event 11 |

**What the game shows with `--online`** (tour `SCENARIO=onlinecfg`, offscreen, STRICT): MAIN MENU > ONLINE is not greyed;
the game's region notice ("You may see European players using a different television standard ..."), OK; NETWORK
CONFIGURATION ("Please select a network configuration or create a new one", one entry "1- PC Network", help text "The
network of this computer"); Cross; ACCESSING NETWORK ...; CONNECTING TO EA SERVER ...; after the game's own 120 s
connect time-out, **DISCONNECTED: "The EA server connection has timed out. Would you like to reconnect?"** YES / NO; NO
returns to the main menu with ONLINE selected. The tour's shots are 9800, 10100, 10500, 11500, 14500, 14800, 15200.

After the interface is up the same flow went on (found by running it, each step a row or a fix):

1. **The lobby's pool and the DNAS page.** The connecting page (`UpdateISP`) takes the pool block, gives it to the lobby
   (`func_0033BD80` = CGtMalloc::Create), then the DNAS page (`CB3DNASPage::Update`) calls `CB3NetworkManager::Prepare`
   (`func_0026D2A0`): the DNAS module is read from the disc, `DirtyDnasInit(image, size)` patches it in and
   `_dnasexports(&args, 1)` starts it; `func_0041BE30(mode)` polls (nonzero: busy) and `func_0041BE38(&result)` gives the
   result (+0 int, < 0 a failure with texts after it). **DNAS is passed** by rows at these (DirtyDnasInit, Shutdown and the
   three 8-byte export stubs, platform_netcfg.cpp); `sceCdDiskReady(1)` (the non-blocking check the module load makes) is
   answered as mode 0. Where to answer DNAS (an open item of section 6): at these stubs.
2. **The ea track is part of native_play now** (`PORT_TRACKS_TEST_ONLY` is empty; 519 DirtySock functions as C). Offline
   nothing calls them: golden unchanged. The game's `CGtLobbyPS2DirtySock::Prepare` runs: `NetConnStartup`, `NetConnConnect`,
   `LobbyApiCreate`.
3. **Draft code that fails natively.** `CGtMalloc::Malloc` / `Free` (the lobby's and DirtySock's memory) run a decomp draft
   (`func_003BB7A0`, dlmalloc's `_int_malloc`) whose structs hold host-sized pointers: the first call faults. Both are rows
   over the same pool (first fit, 16-byte headers; `mnPoolOffset` 0 restarts the pool, as the arena reset does).
   Four lobby callbacks (`func_0033C670`, `func_0033A2E0`, `func_0033AC60`, `JoinGameCallback`) are typed by the decomp as
   calling a method of the event's code word (a four-character reason such as 'time', passed as `this`); the native
   build refuses that as a bad object pointer, so they are rows following the asm (the code converted by
   `ConvertDirtySockError` 0x336F10). `sscanf` (0x126BD8) is a row for the address texts ("%d.%d.%d.%d").
   `lgAudInit`, `lgAudEnumHint`, `lgAudEnumerate` and `lgAudClose` say there is no headset. `sceInsockRecvfrom` /
   `Sendto` / `SetRecvTimeout`, `__sceInsockErrnoLoc`, `htonl` / `htons` serve the socket threads.
4. **The DirtySock RPC rows online** (platform_dirtysock.cpp): `netw crea` 1, `star` 0, `stat` 'host' / 'addr' the interface
   address, 'plug' 1, 'type' 4 (bit 2: broadband), 'macx' a fixed MAC; `sess crea` a handle per session (nonzero: a
   zero handle makes the game call `ProtoAriesUnconnect` on a null session); `sess conn` is taken; the session's receive
   then gets the close frame (kind -1, code 0xFEFEFEFE, length 12), delivered by `RpcDone` like the IRX's callbacks. Both
   are what a refused connection leaves for LobbyApiUpdate. `RpcElapsed` is the VBlank count x 16.683 ms (the virtual EE
   cycle count runs about 16 times slower than game time in an idle front end, so the game's 120 s connect time-out and
   60 s frame time-out would never come).
5. **What the lobby does with a refused connect.** In state `rdir` (the redirector) LobbyApiUpdate ignores the close frame
   unless the session's crypto word (`sess stat` +0xC) is set, so the game does not fail at once: it waits for its own
   deadline (`conn_timeout` 120 s, then `itim` 60 s after the last frame) and disconnects with the reason `time`, which
   the game turns into the DISCONNECTED box. The tour therefore runs 31,500 VBlanks. (Reply codes found: a `disc` event's
   code words 'time' / 'serv' / 'down' -> `ConvertDirtySockError`.)

Not modelled yet (phase 1 remainder onwards): `mngl` and `ping`, the UDP socket's data (`sceInsockRecvfrom` always times out),
UPnP. (`sess stat`, the redirector's frames and the `htps` texts are phase 1, section 4.2.)

### 4.2 Phase 1: the embedded lobby (2026-11-17)

`native_play --online-host` (env `B3NATIVE_ONLINE_HOST=1`, which implies `--online`) answers the DirtySock `sess` sessions
with an in-process lobby, `src/native/online_lobby.{h,cpp}`: pure host code, frames in and frames out (no guest memory),
tested in `tests/test_online_lobby.cpp`. The `sess` rows (`platform_dirtysock.cpp`) feed it the game's frames and hand
the replies to the game's receive buffers. Every frame each way is logged on stderr as
`[online-host] <VBlank> <- kind code body` / `-> ...` (a transcript to settle unknown reply codes from), and
`[online-host] stage: <step>` when the game gets further. `--online` alone keeps the phase 0b behaviour (the refused
connect, the game's own DISCONNECTED box). `B3NATIVE_ONLINE_TRACE=1` adds every `sess` call.

**What the game now reaches** (tour `SCENARIO=onlinecfg`, offscreen, STRICT): the network configuration as before, then
the redirector (`@tic`, `@dir`), the slave (`addr`, `skey`, `news` NAME=7, `sele`), SELECT EA ACCOUNT, CREATE NEW ACCOUNT
step 1 (account name, password, e-mail typed through the game's on-screen keyboard; Right opens it on a field) and the
terms page (`htps`). With `ONLINE_LOGIN=1` it goes on: step 2 (the birth date makes the account
13-17 years old on the port's clock, so a parent's e-mail is asked for), `acct`, "save your EA login to the memory
card", `auth`, SELECT EA PERSONA, `pers`, `sviw`, the buddy server login (`AUTH`, `EPGT`, `RGET`, `PSET`), the ONLINE
menu (PLAY NOW, QUICK MATCH, LOBBY SELECT, RECORDS, NEWS), LOBBY SELECT (one room, "1 players in room of 6"), `move`,
the room page (CREATE GAME, JOIN GAME, CHAT, VIEW PLAYERS), CREATE GAME's two pages, `gcre`, SELECT CAR, `gset`, and the
game's own **WAITING FOR PLAYERS** page with the host's name and car. The game then waits for a second player (the
game's minimum is 2): that is phase 2.

**Transcript** (the order the game sends, reply codes as the lobby gives them; all verified by running):

| Game sends | Lobby answers | Notes |
|---|---|---|
| connect to `ps2burnout05.ea.com` port 21801 | the session's connected frame (kind -1, code -1) | a `name` lookup first; port + 1: the game's secure form, `secu` is taken and does nothing |
| `@tic` `RC4+MD5-V2` | `@tic` code 0, `TIC=...` | the body goes to `sess keys`, ignored |
| `@dir` `VERS SKU SLUS LANG FROM MID` | `@dir` code 0: `ADDR=10.66.0.1 PORT=21850 SESS MASK` | the game then disconnects and connects to ADDR:PORT (the slave) |
| connect to 10.66.0.1:21850 | connected frame | |
| `addr` `ADDR PORT` | `addr` code 0 | ADDR / PORT are the session's local ones, from `sess stat` |
| `skey` `SKEY=$...` | `skey` code 0: `SKEY=$` and 16 bytes | any value |
| `news` `NAME=7` | `news` code `new7`: `BUDDY_SERVER BUDDY_PORT NEWS_URL TOSAC_URL` | `BUDDY_SERVER` must be there: `CGtBuddiesPS2DirtySock::Connect` reads it unchecked (a fault without it) |
| `sele` `MYGAME GAMES ROOMS USERS MESGS STATS RANKS` | `sele` code 0: `MORE SLOTS STATS` | moves LobbyApi to `idle` and the game to its login pages |
| `acct` `NAME PASS MAIL PMAIL BORN GEND DEFPER SPAM ALTS` | `acct` code 0 | PASS is scrambled (TagFieldSetCrypt with `@dir`'s MASK): any password is accepted |
| `auth` `NAME PASS TOS` | `auth` code 0: `NAME MAIL SPAM ADDR PERSONAS` | PERSONAS a comma list (the game reads four); no `CPAT` |
| `pers` `PERS` | `pers` code 0 `PERS LKEY`, then `+who`, `+rom`, `+pop` | the room list and the own record |
| `sviw` `VIEW=PS2` | `sviw` code 0 | |
| `move` `IDENT=1` | `move` code 0, then `+who` (with `RI RM RT`: the room) and `+usr` | |
| `gcre` `NAME PASS PARAMS MINSIZE MAXSIZE SYSFLAGS ROOM` | `gcre` code 0 `IDENT NAME`, then `+who` (with `G` = the game's id), `+mgm`, `+ses` (the same play record), `+agm`, `+gam` | the game waits for the game by IDENT in its list 5 (`+agm`) with its own name among the players (`OPPO%d`), and for its user record's `G` (see below); then it goes to SELECT CAR |
| `gset` `NAME USERPARAMS` (car, colour...) | `gset` code 0, then the same pushes | `PARAMS` / `MAXSIZE` / `SYSFLAGS` / `ROOM` / `KICK` also arrive in a `gset` |
| `gsta` / `gjoi` / `glea` / `gdel` / `mesg` / `cper` / `dper` | answered and unit-tested (frames in `tests/test_online_lobby.cpp`); `gjoi` and `gsta` need a second player | `+mgm` / `+ses` / `+who` go to each member's own session (`Frame::to`); a leave or delete sends `+who` with `G=0` and the game's `+agm` / `+gam` with only IDENT |
| buddy: connect to BUDDY_SERVER:21860 (a `name` lookup of the dotted text first) | connected frame | the same `sess` rows, a second session |
| buddy `AUTH` `PROD VERS PRES USER LKEY` | `AUTH` code 0 `TITL=` | any other buddy kind: the same kind, code 0, empty; `RGET` gets `ID` and `SIZE=0` |
| `~png` (server -> client every 15 s of game time) | the client answers at once | the lobby's keepalive; the buddy server's is `PING`. Without them the game times out after 60 s |

**What it took** (each a finding about the native build, not about the protocol):

- `ProtoAriesPeek` ends a body with a NUL written over the next byte, so the IRX must hand over **one frame per
  receive**. Packing frames in one buffer loses the first byte of the second.
- A waiting `recv` survives a `disc`: the game's ProtoAries keeps its `pending` flag until a frame arrives, and the buddy
  session is created, disconnected and connected again. Clearing the receive on `disc` left it deaf (it timed out after 60 s).
- **The play record travels three ways and the game reads two.** `LobbyApiUpdate` turns `+ses` into the event `play`, which
  `EventStatusCallback` (0x33C620) extracts into the game's own record; `+agm` fills list 5 by IDENT, the list the game waits on
  after `gcre` (`CheckGameAttribsHaveArrived`: the game's IDENT with its own name among the players, 600 polls, else a
  disconnect); `+gam` fills list 4 (the room's game list); `+mgm` is the `game` event.
- **`+who` must say which game the player is in** (`G`, `LobbyApiExtractUserRecord` +0x130): `func_0033BAE0` polls the own
  record's G and after 200 frames without it removes the game ("The game no longer exists").
- `sess stat` (a 0x30-byte block; online-ea.md 4.2): state 2 when connected, the peer's sockaddr at +0x10 and the local one
  (the adaptor's address, port 0xC000 + the session) at +0x20; crypto (+0xC) stays 0, so a closed session in `rdir` is not restarted.
- `htps`: `crea` a handle, `get` / `post` keep the URL, `info 'body'` the length of the page (the game's poll reads it
  first), `data` hands the text over (a delivery with the bytes, then one with none and result -1). The page is the port's own
  text between the markers the game cuts on (`%}` and `%{`, strings 0x4D2180 and 0x4D2188). No request leaves the process.
- `name`: dotted addresses resolve to themselves, `*.ea.com` to the lobby's address (10.66.0.1), nothing else.
- Three online-page functions had no native code: `func_00360B00` (a store to a static member, dropped by the generator),
  `func_00335FD0` (the page-fetch poll: hand-written in the decomp, not generated) and `func_00398470`
  (`CB3OnlineOpenLobbyPage::Prepare`: the generator refuses its externs). They are rows following the C / asm. A scan of
  the online UI region (0x30F000-0x3A0000) finds no other function without native code. `strtoul` (0x129168, DirtyAddr's
  hex text) is a row too, compared with retail in `strtol_atoi_rand_against_retail`.

**Fixed on our side** (the decomp is read-only, the generator is not):

1. CREATE NEW ACCOUNT step 2's submit (`func_0045D0B0`): the decomp gives the local `now` (read by `func_00436460`, the RTC
   date) a 6-byte struct, and `func_00436460` writes 12 bytes, which the native build's canary stopped. `decomp2host.py`'s
   `STRUCT_SLACK` gives that struct local 16 bytes of slack in that unit only (`b3host::GuestLocal<T, Slack>`).
2. CREATE GAME's `Continue` (`CB3OnlineGameCreatePage::Prepare` 0x327310) formed a host pointer: `unsigned short buf[0x40]`
   passed to a guest function through `bp = buf;`. The generator's escape check now also treats a local array's address
   assigned to another local that is moved onto the guest stack as an escape. Regenerating the whole native set changes only
   `B3OnlineGameCreatePage_00327310`, `B3OnlineJoinGamePage_00327F10` and `B3ChatDisplayComponent_00331DE0` for it (online
   pages: the same bug in each). Tests: `tests/test_decomp2host.py`. (`gen/native` is the committed bundle: `make native-bundle`
   regenerates it.)

**Rows added for functions with no native code** (all found by running; a scan of the decomp for `func_XXXXXXXX` definitions
missing from the native manifest in the online regions finds exactly these): `func_00360B00`, `func_00335FD0`, `func_00398470`,
`func_00338BE0` (the second entry of `func_00338BD0.cpp`), `func_00339AB0` (the second entry of `func_00339AA0.cpp`); and the
runtime's `strtoul`, `strtok`, `srand` and `ceil`, each compared with retail in `test_native_platform` (random inputs, edges).
`mngl` is answered too (`crea` a handle, `cmpl` found at once with the adaptor's address and port 3658): not reached yet.

**Not done in phase 1 yet**: starting a game (`gsta`: needs two players, phase 2) and what follows it (`mngl`, the NAT stage,
the race), room users beyond the player (`+usr` for others, phase 2), `rank`, `news` other than NAME=7, `edit`, QUICK MATCH /
PLAY NOW (`gsea`), the persona pages (`cper` / `dper` are answered, not driven), real `RGET` rosters, the account on the memory
card (the game writes it itself; the tour uses a scratch copy of the card).

### 4.3 M3: the race start on the loopback (2026-12-10)

Two copies (`tools/native/online_link_check.sh`, `RACE=1`): the host's lobby and a joiner over the overlay link, both
paced in real time from shortly before the join. In WAITING FOR PLAYERS the copies already exchange the game's own
player-to-player data through the lobby (`mesg` with ATTR `GN0`: 52-byte NAT records naming 192.168.0.10 / .11 and port
3658, the session key) and test each other over UDP (the game socket's datagrams to the virtual addresses, carried to
the other copy's real port). The host's Start then launches the race and both copies load the same track and race
(each shows the other's car with its name; positions 1/2 and 2/2). What it took:

- **The launched bit.** Start sends `gset` SYSFLAGS | 0x1000 (CGtLobbyPS2DirtySock::LeaveGameImmediately 0x335DE0, which
  locks the game), then `gsta` (BroadcastLaunch 0x338E20) once the record shows the lock. Every copy goes on when its
  record's SYSFLAGS has **0x80000** (HasLaunched 0x338DF0; UpdateLaunchGame 0x314A30 then sets the race up from the
  game's parameters and shows string 952, PLEASE WAIT, THE GAME IS ABOUT TO LAUNCH). So `gsta` sets 0x80000 and pushes
  the record. Two frames later the host's game unlocks (func_00335E90: SYSFLAGS & ~0x1000) from its record as it was
  before the launch, so the lobby keeps 0x80000 through a later `gset` [G: EA's server's rule is not known; the game's
  only clearing call, LaunchComplete 0x338D60, has no caller].
- **Real time through the loading screens.** FAST LOADING unpaces a paced run while a loading screen is up; online,
  each copy then ran at its own speed while the game's network clock and race start count frames against the other's.
  An online copy (`--online-host` / `--online-join`) keeps FAST LOADING off.
- **CB3NetworkCar::Prepare (0x150120) returns CB3RaceCar::Prepare's v0.** Retail ends it with a tail jump (`j
  Prepare__10CB3RaceCarFv`, 0x15022C); CB3World::Prepare (0x19A950, step 5) calls each car's Prepare until it returns
  nonzero. The hand-written draft is void, so natively the world stayed at step 5 with the remote player's car, the
  loading screen up for good (RaceCar::Prepare's AI lane search run again every frame: the sampling profile,
  `SAMPLE_FROM`, showed it). decomp2host's T47 entry makes it `int` and returns the call's result; it is applied before
  the unit's guest-ABI wrapper is written (T47_EARLY), so the wrapper hands v0 back. A scan of void drafts whose
  retail ends in a tail jump finds no other in the network code whose callee returns a value.

Logging for this stage: `[online-host] udp <VBlank> -> player n` / `<- player n` (the first 40 game datagrams each
way, then every 500th with the counts), and the first datagrams to an address that is no player's (the game's SSDP
search for a UPnP gateway, 239.255.255.250:1900, and a 4-byte probe), dropped. `mngl` is not reached: with the NAT data
exchanged in the waiting room, the game goes straight to the race.

### 4.4 M4: a full race on the loopback (2026-12-11)

`tools/native/online_link_check.sh` with `RACE=full`: both copies race to the end (the test-only
`B3NATIVE_TEST_AI_DRIVER=1` hands each copy's own car to the game's AI, party_modes.h), the online RESULTS page lists
both players with their best laps and times on both, each copy reports the race to the lobby (`rank`: the players, the
reporter) and, after RESULTS' timeout, goes back to the lobby from scratch (`@tic`, `auth`, `pers`, the buddy login) and
into its room (`move`). The lobby holds no session during the race: at the launch both copies close their lobby and
buddy sessions (`DISC`).

- **Leaving mid-race** (`RACE=leave-join`: the joiner's copy ends): the host races on, its RESULTS shows the leaver as
  "Pending" (the game's own word for a player who has not finished), and it goes back to the room. The lobby cannot
  know (no session during the race; neither could EA's server).
- **Host migration** (`RACE=leave-host`): the joiner races on as the race's host (the game's own host migration, after
  its frame-counted timeout), finishes first, and shows RESULTS; going back to the lobby then ends in the game's own
  DISCONNECTED box ("The EA server connection has timed out"), as the lobby lived in the host's copy. A lobby that
  outlives its host is a server's job (`b3lobby`, M8) or the host's handing the lobby over (not planned).
- **The host quits** (mid-race or in the waiting room; robustness pass 2026-12-12): the race goes on with the game's
  own "Lost connection to other players" line; afterwards the game asks "The EA server connection has timed out. Would
  you like to reconnect?" (2868). Its Yes used to reconnect to the gone host's lobby again and again. Now, when the
  joiner (its lobby is the host's, in the host's copy) that question says "The host has left or cannot be reached. Back
  to the ONLINE page?"; Yes reconnects to this player's own lobby (the join's target cleared, ONLINE entered again: its
  ONLINE page), No goes to the main menu as before. (The link's own view of the host comes too late after a race: the
  link is not ticked while racing, so the host's last packets are read only at the reconnect.) In the waiting room the
  game never noticed (the room stayed up with the host listed): now, once the link has lost the host or heard nothing
  from it for 10 s (keepalives every 3 s) and no race is driven, the joiner's lobby sessions report "not connected", so
  the game asks the same question.
- **A bad network** (`B3NATIVE_ONLINE_SIM=loss=5,dup=2,delay=60,jitter=30,seed=7`, online_link.h NetSim: the game's
  datagrams as they arrive, dropped, doubled and held, seeded): the full race passes unchanged (about 5% of the race's
  datagrams dropped).

What it took (native-build bugs, found by running):

- **func_0043B770** (the online RESULTS table) had no native code: an archived near-miss draft (logic believed right,
  not proven per call), now in the native selection (`config/native_select.txt`). A scan of the decomp's functions
  without native code finds no other in the results pages (0x430000-0x470000) or the game's classes; what is left is
  library internals with their own tracks and DirtySock's RPC glue (unreached).
- **CB3PhysicsManager::RemoveTrafficVehicle (0x1B84A0)**, its online branch (D_01E65499, an entry of kind 4): the draft
  writes the moved entry's address as `(char *)field_70 - -(t7)` with `t7` unsigned. On the PS2 that wraps to
  `field_70 + t7`; on a 64-bit host it lands 4 GB below guest memory (the host stopped at a traffic vehicle's removal).
  decomp2host T47 writes retail's addition (0x1B85B8). The only such `- -(` in the native set.

The crash replay (Party Crash): CREATE GAME's PLAYER LIMIT 2 and GAME MODE Party Crash (`ONLINE_CREATE_KEYS`, the
script's comment), both copies holding Cross (`ONLINE_RACE_KEYS="122500:29:1"`, `B3NATIVE_TEST_AI_DRIVER=0`: a car the
AI drives records no replay, GetDrivingControls 0x1BD020 skips CB3ReplaySystem::NextFrame for it). Each copy crashes
at the junction recording its replay (3 bytes a frame, the crash's 8), the stage restarts into that replay, the
copies swap their replays (the header, type 18, and 1000-byte chunks, type 19) and the round ends: the CRASH $ total,
the online RESULTS, the room. `RACE=full` with those keys: PASS. What it took:

- **CB3OnlineTurnBasedCrashLogic::StartReplay (0x392740)**: `field_68 = 6` and a tail jump to
  CB3OnlineStageLogic::StartReplay (0x3906A0, returns 1), so retail's v0 is 1. The draft is void (its class is in a
  shared header), CB3OnlineStage::StartReplay (0x1353C0) got 0 and never set D_00665E52 (the world's replay flag; the
  world copies it to D_00665E53 at its prepare): every attempt restarted live, the round never ended. A row as retail,
  tested against it (`online_m4_turn_based_start_replay_against_retail`).
- **The replay buffers, proven**: Party Crash's logic (func_00393260) takes memory block 1's entries 1 and 2 for the
  received header and replay (D_0051B85C, D_0051B860; 0x72000 bytes each in the online layout, seen at run time at
  theMemMgr +0x11C / +0x12C). The replay stream the received replay is copied into (UpdateSyncReplay 0x390990) is
  CB3ReplaySystem's CGtByteStream on memory block 8, 0x4000 bytes. The M1b rows for a peer's replay (0x26E380, 0x26E400:
  chunks of at most 1000 bytes at multiples of 1000, inside the header's length) now cap that length at 0x4000, the
  stream's capacity.

### 4.5 M5 prep: the lobby link reliable, ordered and authenticated; two hosts (2026-12-11)

The lobby's frames are a TCP stream to the game, but the link between copies is UDP. Each peer's link packets now
travel numbered through a `ReliableChannel` (online_link.h): `R` seq ack payload, `A` ack; acknowledged
cumulatively, resent from 150 ms with the delay doubled up to 2 s, held up to 64 packets ahead and delivered in order
and once. A peer that leaves 20 sends of one packet unacknowledged (about half a minute) is gone: the host closes that
joiner's lobby sessions, as a dropped TCP connection would. `B3NATIVE_ONLINE_LINK_SIM=loss=,dup=,delay=,jitter=,seed=`
puts the simulated network in front of the link's receiving side. Unit tests: 500 payloads each way through 20% loss,
10% duplicates and 30 +- 25 ms, three seeds, every payload once and in order. Two copies: `RACE=1` with
`B3NATIVE_ONLINE_LINK_SIM=loss=10,dup=5,delay=40,jitter=30`: the login, JOIN GAME and the race start pass.

**The channel's recovery (channel, 2026-12-14; link wire 4).** The channel now recovers as TCP and QUIC do:
- **Wire.** `R` seq ack sack frag segment and `A` ack sack. `sack` is a 32-bit map of the packets held above `ack`, so a
  lost packet's later ones are not resent.
- **RTO.** RFC 6298's, from the measured round trip: SRTT + 4 RTTVAR, between 100 ms and 2 s, 250 ms before the first
  sample. Samples come only from packets sent once (Karn), and the RTO doubles for each resend. A time-out also doubles
  the RTO new packets start with, until the next sample (5.5; longdist 2026-12-15: without it, a round trip over 250 ms
  resent every packet before its ack, so none was sampled and the room showed no ping). Test: channel_round_trip_over_the_first_rto.
- **Fast retransmit.** A packet with 3 later ones acknowledged is resent at once, not after its RTO.
- **Congestion window.** AIMD: 16 packets at first, +1 a window, halved on a loss once per round trip, between 4 and 64.
  A burst waits in the channel, not on the wire: at most 8 new packets leave a millisecond, and never more than 64
  past the oldest unacknowledged one, so the receiver no longer drops a burst past a gap.
- **Segmentation.** Payloads over 1150 bytes travel as segments and come out whole, so no link datagram needs IP
  fragmentation.
- **Liveness.** A peer is gone after 10 s with nothing from it while a packet waits (it was 20 sends, about 34 s; 15 s
  until the network thread below served the link: a long stall of the game thread would have read as silence).
  Keepalives go every 2 s (they were every 3 s); 30 sends remain as a backstop.

Unit tests (test_online_link):
- the window and pacing;
- the RTO following an 80 ms round trip;
- a sacked loss resent at once, and only it;
- segments through 5% loss with jitter;
- the three link profiles of the online checks (clean, 30 +- 10 ms, 40 +- 75 ms with 2% loss) plus the old 20% loss with 10% duplicates, with no resend at all on the loss-free profiles;
- a silent peer lost within 10-13 s, and a peer that pauses 9 s in every 30 never lost.

**Authenticated.** The joiner picks a random 64-bit key and announces it with its player index in a hello (`H` key
index) until the host answers; the host binds it to that endpoint the first time and never replaces it. Every other
link packet carries an 8-byte SipHash-2-4 tag of its bytes under the key (online_link.h LinkKey; unit-tested with the
reference vectors); one without a valid tag is dropped. A third party off the path cannot inject lobby frames into a
session; the traffic is not hidden from one on the path.

**A gone joiner.** Each side sends a keepalive on the link every 3 s, so a peer that is gone leaves it unacknowledged
even with no lobby session open (a race). The host then takes it out of its game as EA's server would on a dropped
TCP connection (the lobby's `glea` for its sessions: the room and the other players hear it) and closes its
sessions. Loopback: a joiner whose copy ends in WAITING FOR PLAYERS is gone 42 s later and out of the game.

**Two hosts (WSL and Windows).** The link and game sockets bind to `B3NATIVE_ONLINE_BIND` (the loopback when unset), and
each player has an address: on a joiner, player 1 (the host) is the address it joined; on the host, a joiner is where its
hello came from. The game socket sends to those and takes datagrams only from them. A Linux native_play in WSL as the
host (bound to WSL's own address) and native_play.exe on Windows as the joiner (bound to Windows' address on WSL's
virtual network): `HOST_BIND=<WSL address> JOIN_BIND=<Windows' vEthernet (WSL) address> JOIN_BIN=<.../native_play.exe>
JOIN_DIR=<a folder on C:> JOIN_USER_DIR=<a scratch folder on C:> RACE=1 tools/native/online_link_check.sh build/native_play
<out>` (race_check runs a Windows exe through WSL interop: Windows paths for its arguments and environment). Different
hosts, different interfaces, join by address, Linux and Windows builds against each other: the login, JOIN GAME and the
race start pass, the race updates flow both ways, each copy shows the other's car. Nothing is bound to an interface
that faces the internet, and no firewall rule was added: Windows' firewall let the joiner's traffic through (each
exchange is opened from the joiner's side).

**Coming back.** A joiner whose channel to the host is lost (the host forgot it, or was gone for a while) takes a fresh
key and says hello again; a host that is still there takes it as a new joiner, and the game's own reconnect opens its
lobby sessions again.

**Invite codes** (src/native/online_code): the host's endpoints (a LAN address, a public one when known; up to four) as
Crockford base32 in groups of four (one endpoint: `XXXX-XXXX-XXXX-XXX`), with a version, the kind (an invite; a joiner's
reply for hole punching, not used yet) and a 16-bit check. Read back case-blind, with O / I / L as 0 / 1 / 1; every
single-character typo is caught (unit test). No server is involved: the code is the address.

**Router port mapping** (src/native/port_map): NAT-PMP, PCP (MAP with a nonce) and UPnP IGD (SSDP, the description,
SOAP AddPortMapping / DeletePortMapping / GetExternalIPAddress) clients. Not called by the game: a mapping changes the
player's router, so it waits for a choice on the launcher's page (later). Tested against fake gateways on 127.0.0.1 only.

**The launcher's ONLINE page**: the player's name; HOST (players on this computer's network on or off, the address and
invite code to give, HOST A GAME: `native_play --online-host --online-bind <the network address or 127.0.0.1>`); JOIN (a
code or an address typed or pasted, checked as it is typed, JOIN THE GAME: `--online-join`). The page's words are in
the six languages. The game's own ONLINE menu does the rest (CREATE GAME, JOIN GAME).

Not yet: the link between two real PCs over a LAN or the internet (M5 proper), the port mapping offered on the page
(the player's choice), a public address in the code (STUN: a public service).

### 4.6 M7 identity: the player key, the signed handshake, names (2026-12-11)

**The player key** (src/native/player_key): one Ed25519 key per install, made from the system's secure random source
(getrandom, BCryptGenRandom, arc4random) the first time the player plays online (HOST, JOIN, or Export key on the
launcher's page; native_play when it opens the link). It is kept in the user data folder as `player_key.txt` (owner-only
permission; a portable-mode move copies it with the rest; `B3NATIVE_ONLINE_KEY_DIR` puts it elsewhere, as the checks do).
A damaged file is never replaced by itself. Its tag is four Crockford base32 characters from SHA-512 of the public key
(20 bits): the player appeared as `Name#TAG` (`Player#TAG` with no name; since 4.12 a name and a number, `Name#0427`). The crypto is the launcher's own Ed25519
(src/b3launcher/sign.cpp: the update signature check) extended with signing and X25519 (RFC 7748), checked against
the RFC 8032 and RFC 7748 vectors; nothing was downloaded.

**The signed handshake** (src/native/online_auth) replaces the M5 hello, whose session key travelled in the clear. The
joiner sends `H` 2 index, its player key, a fresh X25519 key and its name, signed with its player key; the host checks
the signature and answers `h` 2 with its own player key and fresh X25519 key and the joiner's fresh key, signed with its
player key (so an answer cannot be replayed into another session). Both take the link's session key from the X25519
secret, bound to both fresh keys and both player keys (SHA-512, the first 16 bytes as the SipHash key). A party on the
path sees only public keys: it cannot read the session key nor forge a signature. The host binds a joiner's endpoint to
its player key; a second hello from that player (it came back) is a new session; another player's hello at a joined
endpoint is ignored. Unit tests: both sides reach one key; every changed byte of a hello or answer refused; a swapped
fresh key, an answer to another hello, a low-order key refused.

Hygiene (netstack, 2026-12-13): the hello is padded with zeros after its signature to 360 bytes, the largest answer's size
(a name, a full clash list and the mod names: 343), so a spoofed source cannot use a host to send it more than it sent; a
host still reads an unpadded hello (a copy from before), a joiner's padded one needs a host from this version. Ed25519
verification refuses public keys and R of small order (the cofactorless check otherwise takes R = the neutral element,
S = 0 on any message for them, as libsodium refuses them); the reduction mod L that signing runs on secrets is
constant-time (bit by bit, a branchless conditional subtract); the secrets' copies (the expanded key, the nonce, the
X25519 scalar, ladder and shared secret, a session's fresh key when it goes) are wiped. Tests: RFC 8032 and RFC 7748
vectors (with 5.2's 1 and 1000 iterations, checked against Python's cryptography package), the eight small-order points
(as key and as R), S + L refused, non-canonical keys refused, the padded hello read and its padding checked.

**Encrypted** (netstack, 2026-12-13). Every datagram after a handshake is encrypted and authenticated with
ChaCha20-Poly1305 (RFC 8439), so names, room chat, the lobby's frames and the race's data are private on the path, not
only authenticated as with the SipHash tags before. `src/native/link_key.h`: the session's key is BLAKE2b-256 keyed with
the X25519 secret over a context and the handshake's fresh and player keys (`B3LINK3/key`; a pair of game sockets
`B3PAIR2/key`); each datagram is a clear header (its kind first, a counter) and its payload sealed under that key with the
header as associated data; the nonce is the kind, the sender (the link's side: 0 the joiner, 1 the host; a pair's from and
to) and the counter, so one key serves both directions and every kind without two messages sharing a nonce; each counter
is taken once (a 64-wide window). Link datagrams: `E` 3 counter(8) ciphertext tag(16) (inside: the channel's `R` / `A`, or
`U` payload); the game socket's registration `g` 3 index counter tag (an AEAD over nothing); the race's `G` 2 from to
counter ciphertext tag. Overhead: 26 bytes a link datagram (was 8), 28 a race datagram (was 20). The primitives are
Monocypher 4.0.3's (`src/third_party/monocypher-4.0.3`, CC0 / BSD 2-clause; the tarball's SHA-512 and BLAKE2b sums from
monocypher.org and the GitHub release's identical asset checked, its own tests run), compiled in `src/b3launcher/sign.cpp`,
which keeps its API: X25519, Ed25519 and SHA-512 are now Monocypher's too (constant-time, audited), with ours on top the
refusal of small-order keys and R. Versions: the handshake 4 (`H` / `h` / `W` / `w` / `I`), the online compatibility 2,
the DHT's keys `b3online/2/...`: a copy from before never takes these, nor finds them. Tests: `test_launcher_sign` (RFC
8439 2.8.2, every changed byte refused, keyed BLAKE2b), `test_online_auth` (both sides' keys, sealed datagrams across,
another sender or counter refused, the window), `test_link_end` and `test_game_seal` and `test_nat_sim` through the
encrypted paths, NetSim's loss, doubles and reordering.

**Names.** The launcher passes the player's name (`--online-name`); a joiner's name travels in its signed hello. The
lobby lists it first at the login and makes it the persona whatever the game's persona page chose (15 characters at
most: the game keeps persona names in 16-byte places); in a game a second player of the same name is `<name>2`. The
logs name each player by `Name#TAG`.

**The game's own account pages.** With a name, CREATE NEW ACCOUNT opens filled: the account (the name's letters and
digits and the tag), a password from the key (the same each time; the lobby accepts any), its confirmation and an
`.invalid` e-mail, as the game's own check wants them (a row for that check, func_0037E440, fills the empty page, then
checks as the decomp does). The player presses through; step 2 (the birth date) is the game's as before.

**A fix on the way.** The `auth` reply with two personas aborted the game: CB3OnlineLoginToLobbyPage::ForAllPersonas
(0x34CD00) copies each name into a table of 16-byte names that the draft types `char[16][1]`, so the second copy tripped
the host's strcpy check. A row does retail's copy in guest memory; the lobby lists at most the four names the game reads.

**The host pinned by its invite code.** A code now carries the host key's fingerprint (version 2: the first 8 bytes of
SHA-512 of the public key, whose first 20 bits are the tag), so one endpoint makes 28 characters
(`XXXX-XXXX-XXXX-XXXX-XXXX-XXXX-XXXX`); version 1 codes are still read. The launcher's HOST code pins this player's key
(made when the page shows it), and JOIN passes it on (`--online-host-key <16 hex digits>`). The joiner takes only an
answer signed by that key (online_auth.h judge_answer): another host's answer is not taken, the hellos go on (the right
host may still answer), the log says who answered and whose the code is, and a note is left for the launcher
(`online_notice.txt` in the user data folder), which its ONLINE page shows once: the address, who answered, the code's
tag, "ask the host for a new invite code". An address typed in pins nothing; the log names the host it reached. The
host's answer carries its name, so the joiner's log shows its real Name#TAG. Checks: `PIN=1 RACE=1
tools/native/online_link_check.sh` (the race start with the host pinned: PASS), `PIN=wrong VBLANKS=45000` (another key
pinned: the joiner refuses, the note is left: PASS). `native_play --online-key-fingerprint DIR` prints a key folder's
fingerprint (for such checks).

**The launcher's page**: `You appear as Name#TAG` under the name (or that the key is made at the first online game);
Export key... (a file, `burnout3-player-key.txt`) and Import key... (a key file read and checked, then a question before
it replaces this computer's key). The words are in the six languages.

### 4.7 M8: b3lobby, the lobby as a server of its own (2026-12-11)

**The link's ends as one module** (src/native/link_end): the handshake, the sealed reliable channels, keepalives and the
link sim, taken out of platform_dirtysock so the hosting copy, the server and scripted test clients share them.
`RemoteSessions` carries joiners' lobby sessions ('C' / 'F' / 'D') into a lobby and its frames back; a gone joiner's
players leave their games (`glea`) and its sessions close.

**Player indices from the host.** The host gives each joiner its index in its signed answer (asked for in the hello; kept
for the same player key when it comes back; another free one otherwise; none left: no answer), up to 48 (virtual
addresses 192.168.0.10-58). It sends every joiner a table of the players' game sockets ('P': index, address, port), so a
copy's datagrams go to each player where that player is, also between joiners. The game binds its socket before the
handshake is through; when the given index differs, the socket is bound again on that index's port.

**Players prove themselves to each other; their game datagrams are sealed** (src/native/game_seal). The table gives each
player's address and port and its player key. Before a copy sends game traffic to a table address, the two copies do
a signed X25519 handshake on their game sockets under their player keys (`Q` hello, `q` answer; checked against the
table's key for that index and the address it came from; both at once: the lower index's wins) and take a key for the
pair. Until then nothing goes there but the hello as a probe (every 250 ms for eight, then every 2 s): a host or server
pointing a table entry at a third party gets about a hundred bytes a second sent there, not the game's traffic. Every
game datagram between players (the host's too) is then `G` from to counter payload and a SipHash-2-4 tag under the pair's
key: forged, foreign, misaddressed, reflected and replayed ones (a 64-wide window) are dropped; fifty in a row that do
not open make the pair prove itself again (the other copy came back). The table goes out 16 entries a payload; a gone
player's entry is sent as such (address 0), and the others forget it. Tests: `test_game_seal`.

**b3lobby** (src/b3lobby; `make build/b3lobby`): the embedded lobby on its own, run by anyone for a community. It is no
player: every copy joins it as it would a hosting copy (`--online-join <address>:<port>`; the launcher's server list).
`b3lobby [--bind ADDRESS] [--port N] [--name NAME] [--key-dir DIR] [--max-players N] [--hellos-per-s N]
[--datagrams-per-s N] [--log-addresses] [--verbose] [--seconds N]`. It answers on 127.0.0.1 unless told otherwise, keeps
its own key (copies pinning it know it is that server; it prints its invite code when bound to an address), and limits
hellos per address (5 a second: each costs a key exchange and signatures) and datagrams per endpoint (400 a second).
Logging policy: it prints its start, who comes and goes (Name#TAG) and counts once a minute; addresses are written as
`<address>` unless `--log-addresses`; nothing is written to disk by it.

**The launcher's lobby servers**: the ONLINE page lists the player's own servers (none shipped): Add a server... (its
invite code or address, then a name), Join (the game started joining it, its key pinned when the code has it), Remove.

Checks: `test_link_end` (two joiners and a host: indices asked and given, the table, payloads both ways, a full host, a
player coming back, a pinned host refused, a joiner's session in the host's lobby), `test_b3lobby` (24 scripted clients
log in, each with its own index and the others' places; one makes a game, another joins it, both get the two-player
record with the players' names; 3000 random datagrams and 400 random frames through a keyed client change nothing for a
new player; a flood of hellos from one address is cut to the limit; the log's addresses left out). Two game copies
through the server: `SERVER=1 RACE=1 tools/native/online_link_check.sh` (build/b3lobby started on the loopback with its
own key folder, stopped by its PID; the first copy makes the game and starts it, the second joins).

### 4.9 Over the internet: the router's ports and the internet address (2026-12-11)

**The router's ports while hosting** (src/native/port_map: `open_ports`, `HostMapping`). With the launcher's setting
"Open my router's port when I host" (on unless turned off; launcher.ini `online_map = 0`), HOST A GAME passes
`--online-map`: the hosting game asks its router to forward its two UDP ports (the link's 47100 and the game socket's
47101) to this computer, each on the same number outside: PCP first (pcp, 2026-12-14: RFC 6887, NAT-PMP's successor
and the protocol an ISP's carrier-grade NAT can speak; each mapping's nonce kept with it, so it is renewed with that
nonce and removed with lifetime 0 under it; a router that answers PCP in NAT-PMP's version 0 is taken as NAT-PMP-only at
once, not after a time-out), then NAT-PMP (the default route's gateway), then UPnP IGD. All or none: a mapping made on
another number, or a port that fails, is undone. The lease is an hour, renewed at half of it while the game hosts, and
removed as the game ends (a crash leaves it to run out). Never at start-up: only when hosting. MY PROFILE's connection
check no longer maps a port to see whether the router could: `portmap::probe_router` asks without writing anything
(PCP's ANNOUNCE, NAT-PMP's external address, UPnP's GetExternalIPAddress). Tests: `test_port_map` (a fake PCP router
keeping its mappings by nonce: a renewal the same mapping, a removal refused under another nonce; PCP first in
open_ports, renewed and closed through it; a NAT-PMP-only router's quick fall-back; the probe making no mapping on PCP
and NAT-PMP routers, and each protocol's reason when none answers).

**The internet address for a code** (src/native/stun). Only when the player presses "Get an internet invite code" on the
ONLINE page (never in the background): a STUN Binding request (nothing else) to Google's stun.l.google.com:19302, then
Cloudflare's stun.cloudflare.com:3478, and the router asked as above with a 10-minute lease (the hosting game takes the
ports over; the launcher removes them when it closes without hosting). The code then holds the internet address first
and this computer's network address second, and pins the host's key; a joiner takes the address on its own network if
the code has one, else the internet one. When STUN fails and the router did not say its address, the page says so and
the code holds the network address only; when the router did not open the ports, it says why and to forward UDP 47100
and 47101 by hand. Copy buttons put the code on the clipboard.

**The router's mapping** (netstep7). MY PROFILE's connection check (asked when the page opens, as above: never in the
background) has the same socket asked by a second STUN server: the same outside address and port for both means the
router keeps one outside port for this computer (other players' datagrams get in once it has sent to them: hole
punching works), another one per server means it depends on the destination ("symmetric", common on mobile networks and
carrier-grade NAT: races between players then go by the relay). The log says which (`connection check: the router
...`), and the page's job carries it (`ProfileJob::nat`). Test: `test_stun` mapping_from_two_servers (the same port, another,
one server only: not known).

**A player behind a router.** Its game socket's datagrams arrive from the port its router gave, not the one the table
says: a signed pair hello from the table's address on another port moves that player's port there (the same address
only, so a table cannot point the game at a third party this way).

**`native_play --online-net-check`**: the same steps alone (the network address and router, STUN, UDP 47100-47101 opened
with a 2-minute lease, removed, the removal answered or the router's list read over UPnP), for a player's check.

Tests: `test_stun` (the request, the answer, a wrong transaction and junk ignored, a silent server passed over: fake
servers on 127.0.0.1), `test_port_map` (open_ports all or none, renewed, closed; another number undone; HostMapping
opens on start and closes on stop: a fake gateway on 127.0.0.1), `test_game_seal` (a port learnt from a signed hello).

### 4.10 Players behind routers: hole punching, and the relay (2026-12-11)

**Hole punching.** A joiner's game socket registers with the host (or b3lobby) every 2 s: `g` index counter, sealed with
the joiner's link key, sent from the game socket itself. The host takes the address it came from (that socket's
outside address, as the joiner's router shows it), checks the seal and that the counter is new, and sends it in the
table to every player. Each pair's probes (game_seal.h's signed hellos) then go to each other's outside addresses at
once, so each router sees its own player send first and lets the other's datagrams in: full cone, restricted and
port-restricted routers punch through. The registration also keeps the router's mapping alive.

**LAN candidates** (netstep7, 2026-12-14; link wire 5). Two players behind the same router see each other's outside
address in the table, and most home routers do not loop a datagram back to themselves (no hairpin), so such a pair went by
the relay. The registration's sealed body now carries the game socket's own address on its network (its bind address
and port), the host's table passes it on beside the outside one (`P` entries 45 bytes) -- only to the players whose outside
address, as the host sees their links, is the same (behind the same router); everyone else gets zeros there, so a
stranger in a public game never learns anyone's private address (as WebRTC hides its host candidates) -- and each pair's
hellos go to both.
The first address that proves itself (a signed hello or answer, a datagram sealed with the pair's key) is where the pair's
datagrams go, the LAN one taken over the outside one. The game socket takes a datagram's sender from the pair key that
opened it, wherever it came from. Tests: `test_game_seal` lan_candidate_proves_itself (outside addresses that never
answer, LAN ones that do: proven there, the datagrams there, a table refresh keeps it, another LAN address back to the
outside one), `test_link_end` (the registration's LAN address in the tables of the players behind the same address;
lan_candidate_only_behind_the_same_router: a joiner on another address gets none, nor does the hosting copy, a newcomer
behind the same router gets it in its first table).

**The relay.** A pair not proven after eight direct probes (2 s) goes by the relay: its datagrams (the hellos, the
answers, the sealed game datagrams: the same bytes) travel over each player's link to the host or server, which passes
them on to the other (`V` to datagram in, `V` from datagram out; link_end.h RelayHub) within per-pair limits (200
datagrams and 64 KB a second). The links always work (each joiner opened its own), so a pair behind symmetric routers
still races. The seal stays end to end: the relay sees only sealed datagrams and signed hellos, and cannot read, change
or make one (a changed byte is refused; the pair's key never reaches it).

**A network that changes, a DHT that does not answer** (netstep7, from a player's report: a laptop moved from home
Wi-Fi to a phone's hotspot found no host). The link and the game socket are bound to the computer's network address
(players on its network reach it there), which was taken once, as ONLINE was picked: on the hotspot the sockets were still
bound to the home address, every send failed, silently, and the code's lookup ended at once. Now:
- the address is checked every 2 s while online (`online_network_check`; a bind given at start, `--online-bind` or a
  check's, is kept); when it changes ("network changed: ... -> ..." in the log) the link is opened again there (a joiner
  says hello to its host again; the host keeps its index for the same player key), the game socket is bound again on its
  port, and this computer's presence and games are announced again. In a race the race's own connection ends; what
  follows works;
- a socket's first failed send is said with its error, and the first that works again (`udp: a send from port ...
  failed (...)`);
- the code's lookup starts from the DHT nodes that answered this session as well as the bootstrap routers, and a lookup
  that no node answered is walked again (twice, within 10 s of the start) before the host counts as not found; then the
  log says the DHT did not answer (`online_find_dht_silent()` for the page's message).
Tests: `test_online_link` bind_change_follows_the_network (the first address, the same, a change, no network: kept); a
single copy's JOIN WITH CODE with the DHT's bootstrap at a port nobody answers: two walks again, then "no node answered
(3 walks, 5.0 s)".

**The network thread** (netthread, step 8). The link used to be served on the game thread, once a VBlank (in the game's
RpcDone and the per-VBlank service): its datagrams waited in the socket until then, so every acknowledgement came up to
a VBlank late (the room's ping carried ~17 ms of it on loopback), and a load or a hitch held the acks and keepalives.
Now, while the link is open, a network thread serves it (`LinkEnd::pump`): it waits on the socket, takes each sealed
channel datagram as it comes (acknowledged at once, its payloads queued) and runs the timers (resends, keepalives). Every
other kind (hellos and answers, registrations, probes, invites, the DHT's) and every callback (the log aside) waits for
the game thread's `recv`, in order, so the game's and the lobby's state is touched on the game thread only; the link has
its own lock, held by the game thread for its whole per-VBlank turn, and the network thread only tries it (stopping the
thread never waits on itself). The game's own datagrams reach the game at its tick, as before.
`B3NATIVE_ONLINE_NETTHREAD=0` serves the link as before. Test: `test_link_end` served_on_a_network_thread (host and
joiner on network threads, their game thread polling every 50 ms: the handshake, payloads both ways, the callbacks on
the polling thread, the channel's round trip the loopback's, under 15 ms; clean under ThreadSanitizer).

**A session that moves** (session10; link wire 6). The link's peers are known by their address, so a router that gave a
player another outside port (a NAT rebinding: after a quiet spell on mobile and carrier-grade NAT, or a network change)
made it a stranger: its datagrams were dropped, the old session ran out (10 s) and a new handshake began, losing the
lobby session. Each session now has an id (4 bytes from its key, the same at both ends) in every sealed datagram's
header. A sealed datagram from an address no session has, whose id is a session's and which opens under that
session's key, is that session moving: the other end is challenged there ('M' and a random nonce, sealed), and when the
answer ('m', the nonce) comes from there the session moves -- its index, channel, keys and counters as they were, the
host's address too when it is the host that moved. A datagram copied to another address cannot move it (the answer
needs the key, and the challenge goes to the new address); what came before the answer is sent again by the channel.
The game's own datagrams already follow a port that moves on the same address (game_seal's signed hello). A joiner
follows its host the same way: its lobby frames go to, and are taken from, `host_endpoint()` (where the host's link is
now), not the address it joined (2026-12-15; before, a moved host's frames were dropped by the joiner's platform).
Tests: `test_link_end` the_host_moves_and_the_joiner_follows,
`test_link_end` a_session_moves_to_a_new_address (the joiner's socket opened again on another port mid-session: the
host keeps the player, index 1, one peer, every payload; a stranger's datagram with an id changes nothing).

**Relay to direct** (netstep7). A pair on the relay sends one of its datagrams directly every 5 s as well (the duplicate is
dropped by the counter window), and every sealed datagram says, in its authenticated header (the version byte's top bit;
GameSeal version 3), whether its sender hears the other directly (a direct one opened in the last 2 s). Each side sends
directly while the other says it hears it, and by the relay when it stops saying so: a way that opens later is found
within 5 s, a way that breaks or works one way only goes back to the relay within 2 s, and each direction of a pair finds
its own way. Test: `test_game_seal` relay_then_direct_then_back (shut, opened: both direct with no gap; shut one way: that
side by the relay, the other still direct; opened again: found again). The hosting copy passes on its joiners' pairs and is itself reached that way when its own
router blocks; b3lobby does the same for its players.

**Unreliable on the link** (netstack, 2026-12-13). The relayed datagrams used to travel in the link's reliable channel, so
on the paths that are already the worst a lost one was sent again late and the ones behind it waited for it. The link now
has a wire version, said once after the handshake (`X` version over the channel; 2 here, 1 the copies before) and, from
version 2, unreliable datagrams, never sent again and taken once in any order (LinkEnd::send_unreliable): since the
encryption below (wire 3) a `U` payload inside the link's sealed `E` datagram, whose counter and 64-wide window take
each once (wire 2 had its own counter in `U`). The relay's `V` payloads
go that way to a peer that said 2, by the channel as before to one that did not (so mixed copies still relay). Tests:
`test_link_end` unreliable_datagrams (each doubled: taken once; half lost: none twice and none through the channel;
delayed out of order: all taken; before the handshake: by the channel), the hub's relay as `U`.

Tests: `test_nat_sim` (a NAT in the test, no sockets: two players behind full-cone, restricted, port-restricted and
symmetric routers, registered as the server sees them, sending at once: the cone pairs punch through with no relay, the
symmetric ones go by the relay, and a relay that changes a byte of what it passes gets nothing taken), `test_link_end`
(a game socket's registration moves the others' tables; a forged or old one changes nothing; the hub passes a pair's
datagram on and keeps the pair's limits). In the game: `B3NATIVE_ONLINE_BLOCK_DIRECT=1` (checks only) drops every
datagram that comes straight, as a symmetric router would: `SERVER=1 RACE=1` and `RACE=1` with it reach the race start by
the relay.

### 4.11 The in-game ONLINE (stage 1, 2026-12-11): main menu ONLINE straight to the ONLINE page

The design: the player sets a name on the launcher's Online page; the launcher's Play passes it
(`--online-ready --online-name`), and main menu ONLINE goes straight to the game's ONLINE page (the globe).

**Online on demand.** `--online-ready` starts the run as an offline one: no network adapter at boot (SMAP.IRX's load
fails as offline, so PrepareHardware leaves the adapter flag 0x01E3D597 clear and the main menu greys ONLINE), no socket,
no link, fast loading as the player set it. Picking ONLINE turns online on (online_link.h set_online_on: the network's
rows answer, this copy's own lobby): the adapter flag and the row are set, then the game goes on into its online path;
fast loading is off while the player is in the ONLINE section. Back on the main menu, the section ends: fast loading
as set again, the link and the game socket closed (they open again at the next ONLINE); the network's rows keep
answering (the game's own shutdown calls them). A launcher-style run (`B3NATIVE_ONLINE_READY=1 B3NATIVE_ONLINE_NAME`)
that never picks ONLINE records the golden's race, worldtour and multiplayer byte for byte (no socket opened, the same
fast-loading lines).
tools/native/online_ui.h does it with hooks on the hook table's port layer, installed only with `--online-ready` or an
online run (`B3NATIVE_ONLINE`; `B3NATIVE_ONLINE_UI=0` keeps the game's own pages, as the older account-typing tours need);
until ONLINE is picked they pass every call through and change nothing in the game's memory:

- **The PAL notice** (main menu row 3, box 3997 "European players ... a different television standard"): its "shown
  once" flag (0x01E3D595) is set as ONLINE is picked, before the main menu reads the row.
- **The network settings** (CB3OnlineOpenConnectionState): the card check's progress box (string 120) is not shown
  (the page goes on by itself), and the settings list (CB3OnlineSelNetConfigPage) takes its one setting as a Cross would.
- **The game's own UPnP search** (CGtNATDataManager::FindGatewayDevice 0x233C50: four SSDP searches of 120 polls,
  about 1000 VBlanks before the lobby connects) answers "no gateway" at once; the port maps the router itself.
- **The sign-in** uses the game's own automatic login (CB3OnlineLoginToLobbyState +0xAC [C func_0034A4E0,
  HandleConnectingEvents, HandleLoggingIntoServerEvents]): on entering the login state, its account (+0x10) and password
  (+0x42) are the player's (player_key.h account_fields: the name and the key's tag; a password from the key) and its
  persona (+0x74) the player's name, so the game logs in and selects the persona with no account, persona or terms page.
- **One screen in between**: while signing in, every step's title and line read as the Connecting page's "CONNECTING" /
  "ACCESSING NETWORK..." (the string lookup answers the EA server, account, persona, ISP and DNAS texts with those).
- **No name**: ONLINE shows the game's own message box with the port's words ("Set your player name on the launcher's
  ONLINE page to play online.", in the disc's language), and the main menu stays.
- **Back on the ONLINE page** goes to the main menu: its "log out?" box is not shown and is answered yes.
- **RECORDS**: the lobby answers the rankings' category request (`cate`) and board request (`snap`) with EA's "unknown
  view" (an empty answer left the page waiting for good: the freeze seen in testing); the records page then goes on.

Check: `SCENARIO=onlinehub STRICT=1 tools/native/race_check.sh` (main menu ONLINE to the ONLINE page, no account made, the
persona reached; `ONLINE_NONAME=1`: the message and no sign-in; `ONLINE_BACK=1` with `ONLINE_HUB_KEYS="19600:42"`: Back to
the main menu). About 550 VBlanks from the main menu to the ONLINE page (the game's own page changes and its network
start); the account pages, the terms and the card questions are gone.

### 4.12 Names and numbers, the short code, the DHT (2026-12-12)

**Names and numbers.** A player is a name and a four-digit number (`Ben#0427`). The number is random, made with the key
and kept in `player_key.txt` (a `number` line), so export / import carries it; a key file without one gets one the first
time it is loaded. It is signed in the handshake (link version 3: the hello, the host's answer and the probe's answer).
The number is not the identity: friends, invites and pins go by the key's fingerprint. Screens show the name alone; the
lobby shows `Ben#0427` for a second player of one name (its persona: one per player in the lobby), and a game whose name
another game has takes its creator's. MY PROFILE shows `Name#0427` (NAME AND CONNECTION), and its CHANGE NUMBER makes a
new random number, kept. Two keys with one name and number at one host: the host's answer lists the numbers that name has there; the
joiner takes another, keeps it, says hello again and is told once ("Your number is now #5831 (someone here had the
same)."). The host never changes. (The key's old 20-bit tag only makes the lobby account name now; it is never shown.)

**The short code** (`XXXX-XXXX`, Crockford base32: no I L O U, look-alikes typed are taken) is the first 40 bits of
Argon2id(`b3online/code/` + the host's public key, its code salt; 64 MiB, 2 passes: about a tenth of a second a code, made
off the game thread). The salt (8 random bytes) is kept with the key
(`codesalt` in `player_key.txt`; a key from before it gets one when loaded): the code is the same every time until MY
PROFILE's GET A NEW CODE (Yes / No) makes a new salt. The old code then finds nobody: a host's `w` answer carries its
salt, signed, and the joiner takes the host only if its key and salt give the code typed; friends are unaffected (they go
by the key). The waiting room says the code in its chat ("Code: ..."), MY PROFILE shows it; the long invite code (with
addresses: no internet lookup) is the waiting room's Options > LONG CODE, and JOIN WITH CODE takes both (an 8-symbol code
is a short one; one word of a pasted line is enough).

What the DHT and a probe see of a short code -- the key its game is announced under, the rendezvous key, and an ask's
proof that it knows the code -- comes from the code's secret, Argon2id of the code itself at the same cost under a fixed
salt (`b3online/code-secret/v1`), each under its own label; never from the code's 40 bits directly. The salt is fixed
because the joiner has only the code to start from: there is nothing per-host it could know before it finds the host.
That is acceptable because the cost, not the salt, is what protects the code: one fixed salt lets someone build a table
of all 2^40 codes' secrets once, which at 64 MiB and a tenth of a second a try is thousands of machine-years; a
plain hash of the 40 bits was minutes to hours on graphics cards. A new salt version (`v2`) makes every code's keys new
at once.

**QUICK OPTIONS** (the ONLINE page's Circle, the game's Buddies button; its prompt reads Options, Triangle's Back): a
popup in the car paint panel's look, the renderer's host panel (src/b3replay/pcpage.h `host_panel_*`: its rows from the
game thread, its edits and actions back; the pad withheld from the game while it is open, as for the paint panel). Left /
Right change a value, Cross acts, Circle / Triangle close it. Rows: COPY MY CODE; STREAMER MODE On / Off; INVITES On / Off
(Off is do-not-disturb: friends' invites dropped without a word, presence and pings go on; kept in the key file as
`invites off`); ROUTER PORT Auto / Off (the launcher's "Open my router's port when I host": launcher.ini `online_map`,
which the launcher takes from the file when the game changed it); CONNECTION CHECK (Good / Limited). FRIENDS' Square opens
FRIENDS: OPTIONS, the same popup. MY PROFILE keeps NAME AND CONNECTION, CHANGE NUMBER and GET A NEW CODE.

**STREAMER MODE** (QUICK OPTIONS, On / Off, kept in the key file as `streamer on`): the short code is never drawn on screen.
The waiting room's chat line and MY PROFILE say "Code: hidden (Options > COPY CODE)"; COPY CODE (and FRIENDS > Options > MY
CODE) still copy it ("Code copied."); LONG CODE goes to the clipboard ("Long code copied.") instead of the chat.

**The DHT** (`src/native/dht.cpp`; decided 2026-12-11 / 12): a read-only BEP 5 client of our own, on the link's own UDP
socket (its datagrams start with `d`; the link's never do), only while the player is in the ONLINE section, a fresh node
id each visit. Key: infohash = the first 20 bytes of SHA-256(`b3online/1/` + the code's 40 bits). A hosting copy
announces its game (`announce_peer`, `implied_port` 1) on CREATE GAME and every 15 minutes while in ONLINE; nothing but
its endpoint is published. A joiner walks `get_peers` (8 in flight, 1 s per query, 150 at most, 40 a second, 8 s), keeps
only public unicast IPv4 endpoints (no private, loopback, link-local, CGNAT, multicast, broadcast, reserved or
documentation address, no port 0), ranks them by how many nodes gave each, and probes them with the link's signed `W`
only (padded to 160 bytes; the answer is at most 141), 2 a second, 8 at most: the host is the one whose signed key and
salt give the code, and the join then pins its key's whole fingerprint. Not found within 10 s: "Host not found: are
they in ONLINE?". Bootstrap: the nodes that answered in earlier runs first (netstack, 2026-12-13: `dht_nodes.txt` in the
user data folder, the closest answering nodes of each finished walk merged newest first, 64 at most, public unicast only,
written at most once a minute; a walk no longer depends on the routers alone), then router.bittorrent.com,
dht.transmissionbt.com, router.utorrent.com (port 6881) and dht.libtorrent.org (port 25401) (dht.h bootstrap_routers).
`B3NATIVE_ONLINE_DHT=0` turns it off (the checks do), `B3NATIVE_ONLINE_DHT_BOOT` replaces the routers,
`B3NATIVE_ONLINE_DHT_LOG=1` logs each datagram. A player's presence (FRIENDS, while in ONLINE) is announced under
SHA-256(`b3online/1/presence/` + the whole public key): only those who know the key (friends) can look it up, never from
the code, so a leaked code finds its player only while it hosts, and a new code ends even that. Tests: `build/test_dht`
(a fake DHT: announce and find, junk and forged hosts, bad addresses, silent nodes, a dead DHT, the code from key and
salt), `build/test_link_end` (the probe and its salt, a number clash), `build/test_player_key` (the salt and streamer
mode kept).

**FRIENDS** (the ONLINE page's own list): only the friends, online first, 7 a page (Left / Right); each row the name
alone (with its number on a clash), a status dot before it (green online, amber in a game or hosting, red offline: drawn
by the renderer at the row, the 'HFD1' host record). Cross on a friend: Invite (a Friends only game made first), or Join
when that friend hosts (its `w` state 1); the prompt bar's Cross says which. Square (GetMenuBuddies 0x22CCE0: the
DualShock's control 1, the car page's paint; X on Xbox, V on the keyboard) opens FRIENDS: OPTIONS: ADD FROM RECENT PLAYERS,
ADD BY CODE, REMOVE A FRIEND, MY CODE. The prompt bar says Options on Square there [C CB3PromptsComponent::Prepare
0x31ECD0: flag 0x20 is Square with string 0x158]. An empty list: "NO FRIENDS YET: OPTIONS TO ADD ONE" (Cross there opens
the Options). Back: one level up.

**RECORDS** (built 2026-12-12): this player's own online history, as this copy saw it, kept beside the key
(`online_records.txt`, a `race` line each, at most 500: when, this player's place in the order, how many finished, then
each player's name and key fingerprint). A race is recorded as the game reports it to the lobby (`rank`, after its
RESULTS): this player's place is its own car's [C the race car at 0x64D3B0, +0x10C0]; the others come from the game's
finishers list [C CB3NetworkManager 0x1E32AE0 +0x323E0, 8 records of 0x50 bytes, the count at +0x32660; reset at the
game's start, one added as each other player finishes, func_0026E800: +0 its id, +4 its name] in that order around this
player's place (their cars are gone by then). Names go to keys through the players met (recent players, friends). The
ONLINE page's RECORDS shows, per opponent (friends first, then most races): races together and who finished ahead
("Ann: 3 races, you 1 - 1"). Tests: `build/test_online_records` (the two-copy race as reported, the head to head, the
file). The game's own records page (below) is not used.

The game's records page (notes, 2026-12-12; not used). It asks for a category
tree (`cate`, PrepareRanking 0x336EA0 with its view name) and then a board's rows (`snap`). `cate`'s reply: `CC` channels,
`IC` views, `VC` boards, `R` a comma list (per channel its name and view count; per view its name and board count; per
board its name, id, value count and values) [C func_0040BC58]. `snap`'s reply: `CHAN` (6 + the slot asked), `SEQN` (as
asked), `RANGE` (rows), `DESC`, `CC` (columns), `FC`, `COLNAME%d` `COLDESC%d` `COLPARAM%d` `COLWIDTH%d` [C
_LobbyRankSnapCb 0x40C078]; each row then a `+snp` on that channel: `P` and `R` (numbers), `O` (a flag), `N` (the name, 16),
`S` (the columns' values, a comma list, 0x84) [C LobbyApiUpdate's +snp]. The page shows five columns a row [C
func_00376A60]: the board's column 0 (compared with D_004C9028 for its colour), the category's value (column 2, formatted by
func_00376880 per category), the name, a text (column 5 for category 3, 6 for 8, else 4) and a car icon (column 3, a
vehicle id below 0x43). Still to read: which board the page asks for per category (func_00376F60, func_003778D0,
B3OnlineRankingsState 0x369690).

**Made-up values (a live test, 2026-12-16).** Some DHT nodes hand out made-up endpoints for any key: a hosting
copy probed back 16 strangers its rendezvous key gave, all on its own port. A walk's endpoints now count only when two
nodes or more gave one, or one node that is not a suspect and gave at most 8 values in its reply (a code's key holds one
host, a rendezvous key a few joiners; the public games' key, which holds many, believes a lone node with up to 200). The
host probes back at most 4 new joiners a walk, the most reported first; the logs count what was left out. Test:
test_dht made_up_values_left_out (three poisoning nodes among the closest, 60 made-up endpoints each, beside a joiner
announced at the 8 closest: only the joiner).

**Two copies behind one router (the same live test).** Each found the other at the router's own outside address, which
a router that does not loop back cannot reach from inside. A walk now learns this network's outside address from the
nodes (KRPC's `ip`, BEP 42: the address two nodes or more agree on; logged once), and every later walk ranks endpoints
at that address last: tried after the others, still tried (a router that loops back reaches them). The way in for
such a pair is the LAN: JOIN WITH CODE asks it too (online's part). Test: test_dht own_outside_address_ranked_last.

### 4.13 The b3-lobby list, next to the DHT (2026-12-13; off until the Worker is deployed)

**Nearby players first** (longdist, 2026-12-14; plan §14 item 4). QUICK MATCH takes an open game under 100 ms first,
the fullest of those (a lower ping on a tie), and only when there is none the lowest-ping open game beyond (the fuller on
a tie): a race at 150-200 ms is playable, but the game's own netcode corrects the cars harder there. It also no longer
stops 2 s after the first open game it finds: only a nearby one stops it early (4 of them, or 2 s after the first), so a
nearby game found later wins over a far one found first; with only far ones it asks every candidate before it picks.
Tests: `test_public_games` pick_nearby_fullest_then_far_lowest, quick_waits_for_a_nearby_game.

**FIND GAMES by ping** (longdist, item 5). Its list (the game's own JOIN GAME page) now has the nearest games first, a
game not timed last, and a MAX PING setting (ANY, 100, 150, 200 ms; its control is the FIND GAMES screen's, online_max_ping / online_set_max_ping): games over it are
left out of the list (the log says how many). The choice is kept in the player key file (`max ping N`), as streamer mode
is. Tests: `test_public_games` find_rows_by_ping_and_max_ping (the order, a game not timed last and kept by the filter, ANY none left out, the cap), `test_player_key` (the line kept, read back, another value read as any).

**A high ping in the room** (longdist, item 6). The waiting room's PING column (room_ping_frame) is drawn amber over 150 ms
and red over 250 ms, the friends' dots' colours; under, in the page's own text colour (the row's name cell's).

A second source of public games: the b3-lobby Worker (services/b3-lobby, its README "Client spec"). Off unless
`B3NATIVE_ONLINE_LOBBY_URL` names it; empty or unset: off. The pure part is `src/native/lobby_client.cpp`: the signed
bytes as the Worker's own test pins them, base64, the JSON and a list read. Tests: `build/test_lobby_client`. The request
is `src/native/lobby_http.cpp`: WinHTTP on Windows, the system's libcurl loaded at run time on Linux and macOS, as the
launcher's update check. It is https only, but http to 127.0.0.1 / localhost for a local `wrangler dev`.

- A host's open Anyone game (`public_listed()`, seats free) is announced, signed with the player key. It is announced
  again at the answer's `reannounce` (60 s), and when players or seats change (not more than once in 10 s). It is
  withdrawn when the race starts, the room fills or closes, or the player leaves ONLINE. The port is the link's: a router
  mapping keeps the number.
- QUICK MATCH and FIND GAMES' ALL ask for the list once as they start (at most once in 2 s, 3 s to answer). Its entries
  are candidates (`PublicGame::kFromLobby`), probed with the signed `w` before the DHT walk's. An answer from another key
  than the listed one is dropped when the list was the only source. The search waits for the list (or its failure)
  before it ends.
- Failures are silent: the DHT goes on alone. A 429 waits for its Retry-After. A `clock` answer is retried once with
  `server_time`. After 3 failures in a row the lobby is left alone for that ONLINE visit.
- IPv4 only, because the Worker lists the address a request comes from and the link is IPv4. libcurl uses
  `CURLOPT_IPRESOLVE` = V4. WinHTTP resolves the host's A record itself and gives its address as
  `WINHTTP_OPTION_RESOLUTION_HOSTNAME` (165), so the URL's host stays the TLS name and the certificate's.
  - The Windows SDK headers name no minimum Windows version for that option.
  - A WinHTTP that refuses it connects as it chooses. The log then says "IPv4 not forced", and a host whose request
    goes over IPv6 is refused by the Worker (`ipv4_public_required`), so it stays on the DHT.
- The log (`[online-host] lobby:`) says what was sent and how it went: the Worker's address (first two numbers) and
  whether IPv4 was forced. `B3NATIVE_ONLINE_DHT_LOG=1` adds the list's answer.
- Checks (`--strict` only): `B3NATIVE_ONLINE_LOBBY_TEST_IP=<public>=<real>`. A host sends `X-Test-Client-IP: <public>`,
  only to a loopback URL; the Worker takes it only under `wrangler dev --var TEST_IP_HEADER:1`. A search reads a listed
  `<public>` as `<real>`. Two copies on one machine then meet through the list alone (the DHT off, the LAN broadcast
  sent elsewhere).

### 4.14 IPv6 (in progress, 2026-12-15)

Not in use yet: the link is IPv4 only until the later steps wire these in.
- **(a)** `src/native/net_addr.h`: one address type, `Addr`.
  - 16 bytes and a port; IPv4 is kept as `::ffff:a.b.c.d`.
  - Its kinds, its text (RFC 5952) and a strict parse.
  - Who may be given a local address (`candidate_reach`): a public one anyone in the room; a home network's (IPv4
    private or carrier-shared, IPv6 ULA) only a peer behind the same router; link-local, Teredo, 6to4 and loopback
    nobody.
  - Which local IPv6 address to offer (`pick_v6_candidate`): RFC 4941's temporary one before the stable one, never a
    deprecated one.
  - The DHT's IPv4 rule uses its classes, with the same answers.
  - Test: `test_net_addr`.
- **(b)** `LinkSocks` (online_link.h): the link's two sockets on one port number.
  - The IPv4 socket is as before, bound as the managed bind has it.
  - An IPv6-only socket (`IPV6_V6ONLY` on, set on every system) sits beside it, only when wanted and when it binds;
    otherwise the link is IPv4 only.
  - A datagram goes out on its address's family. Both sockets are read in turn and waited on together.
  - Test: `test_online_link` udp_v6_and_the_pair (over `::1`; skipped where there is no IPv6 loopback).
- **(c)** Addr through the link: GameSeal, LinkEnd, RelayHub, RemoteSessions and b3lobby take `Addr` (callbacks, calls, the
  peers and rate maps). The platform glue converts at the link's boundary and keeps IPv4 state until (d). The wire is
  unchanged (the table entry's 4-byte form) and so is the order: for IPv4, `std::map<Addr>` sorts as the old
  `ip << 16 | port` keys did (test_net_addr v4_order_is_the_old_keys_order).
- **(d)** IPv6 for the players' game datagrams (link wire 7).
  - **This computer's IPv6 address** (`local_v6`): the source the system takes toward a public IPv6 address (a route
    lookup; nothing is sent), only if it is public (not link-local, a tunnel or a home network's), looked up again at
    most every 30 s. `B3NATIVE_ONLINE_BIND6` (checks): `[::1]` the loopback, `off` none.
  - **Sockets.** With one, the link and the game socket each open an IPv6 socket beside the IPv4 one (LinkSocks).
  - **Wire 7.** Every address in the table and the registration is 16 bytes (IPv4 mapped) and a port. A joiner's
    registration carries its game socket's LAN candidate and its IPv6 one.
  - **The table entry** (87 bytes): the outside address, the key, the LAN candidate (only behind the same router) and
    the IPv6 candidate (a public one to everyone; the loopback, a check, only behind the same router). The host's own
    goes as an index 0 entry (`set_own_game_v6`).
  - **The game seal** probes the IPv6 candidate with the others; the first address that proves itself carries the
    pair's datagrams (`v6_found`). The log's "proven" line says "over IPv6".
  - **Checks.** `B3NATIVE_ONLINE_BLOCK_DIRECT=4` drops only direct IPv4 game datagrams, so a two-copy run with
    `B3NATIVE_ONLINE_BIND6=[::1]` proves its pairs over IPv6.
  - Tests: test_link_end v6_candidates_in_the_table, test_game_seal v6_candidate_proves_itself, test_online_link
    local_v6_address.
- **(e)** IPv6 preferred.
  - A pair proven elsewhere (IPv4 through the routers, or the relay) that has an IPv6 candidate also sends one of its
    datagrams there every `kV6TryMs` (1 s). The duplicate is dropped by the counter window.
  - One that opens moves the receiver's side there, and its datagrams back move this side: the pair goes over IPv6 once
    it works both ways (no router mapping in the way, no relay hop).
  - A candidate proven by a direct datagram also takes that side off the relay. If the other side stops hearing it there,
    the hears-direct bit puts it back on the relay (netstep7).
  - Tests: test_game_seal v6_preferred_once_it_works, relay_to_v6.
- **(g)** STUN over IPv6.
  - The answer's XOR-MAPPED-ADDRESS (or MAPPED-ADDRESS) is read for both families. An IPv6 one is XORed with the cookie
    and the transaction id (RFC 5389 15.2).
  - `resolve_ipv6` looks up a server's IPv6 address. `query_v6` asks the servers from an IPv6 socket: the address this
    computer is seen at over IPv6 (its own, as a rule: no NAT), which confirms that IPv6 reaches the internet.
  - The mapping-kind check stays IPv4.
  - Tests: test_stun rfc5769_vectors_both_families (RFC 5769's 2.2 and 2.3 samples), query_v6_fake_server (::1).
- **(f1)** The DHT's endpoints are `Addr` (dht.h, public_games, the platform glue); the walk itself is unchanged (IPv4
  only until f2).
  - `usable`: IPv4 as before; IPv6 only a global address (no link-local, documentation, Teredo, 6to4, ULA or loopback
    one; the checks' local stand-in DHT also takes loopback and ULA ones, as it takes 127/8).
  - The node cache (`dht_nodes.txt`) keeps `[v6]:port` lines beside the IPv4 ones; `B3NATIVE_ONLINE_DHT_BOOT` takes
    `[v6]:port` too.
  - Tests: test_dht node_cache_v6, usable_v6 (and every IPv4 case as before).
  - `Addr` is no longer an aggregate: a brace pair `{ip, port}` left over from the IPv4 code does not compile (with the
    game's `-fpermissive` it had filled the address bytes with a truncated ip, which f1 alone hit in the platform's DHT
    and friends' paths; `Addr::v4(ip, port)` says what is meant).
- **(f2)** The DHT over IPv6 (BEP 32), when the link has an IPv6 socket (`Lookup::Config::v6`).
  - Queries ask for both families (`want: n4 n6`); the replies' `nodes6` and 18-byte `values` are taken. Without IPv6
    the walk is as before, byte for byte, and ignores both.
  - One walk over both families: one keyspace, but each family's k closest must answer before the walk ends; the two
    families take turns for the queries in flight (one each, the other's when one has none left), so neither starves.
  - The announce goes to the k closest that answered of each family, each over its own socket: an IPv6 node keeps this
    copy's IPv6 source (the temporary address, finding 10), an IPv4 node its IPv4 one. A dual-stack host is found on
    both, an IPv6-only player becomes findable. Found endpoints tie-break IPv6 first (no NAT in its way); the signed
    'W' decides as before.
  - Each family keeps its own share of the walk's node list (half of `max_nodes` each), so a burst of close nodes of
    one family cannot push the other's out (a review). The host's rendezvous walk (every 8 s, from the last
    walk's closest nodes) sends about 10 queries over IPv4, 16 with both families (a 3000-node fake DHT, a quarter
    silent: test_dht rendezvous_walk_queries_measured keeps it bounded).
  - The routers are resolved for IPv6 too; the node cache keeps each family's closest. Friends' presence, invites and
    the public games keep the endpoint whole (either family).
  - The checks' stand-in node (`dht_node`) answers on IPv6 too, each family's values to that family.
  - A join reads its host in either family (`join_addr`: `B3NATIVE_ONLINE_JOIN` as "a.b.c.d[:port]" or
    "[v6][:port]"); the link's host, the game socket's registration and the host's game-seal entry use it. (The live
    check: a host the DHT found at its IPv6 address had been dialled at 127.0.0.1.) Checked with two copies on `::1`:
    JOIN WITH CODE through the stand-in DHT over IPv6, the host found at its IPv6 address, joined, the game pair
    proven over IPv6. Test: test_online_link join_addr_either_family.
  - Tests: test_dht bep32_query_and_reply, dual_family_walk_converges (an IPv4-heavy and an IPv6-heavy fake DHT),
    a_host_only_v6_nodes_hold.
  - **The temporary address rotates.** Every 30 s the link's IPv6 address is checked against the system's list
    (`check_bound_v6`): kept while listed and preferred (or deprecated with nothing newer: it still works); when it went
    deprecated and a newer one is picked, or it is gone, the link's and the game socket's IPv6 sides are bound again on
    the same ports (`rebind_v6`, done by the thread that reads the sockets, between its waits), the host's table offers
    the new address (a joiner's registration carries it within 2 s), and every announce (the code's, the public
    list's, the presence) is made again at once, so a long-running host's DHT entry never goes stale. A deprecated one
    waits for the race's end; a gone one moves at once. Tests: test_online_link bound_v6_follows_the_rotation (a fake
    list), udp_v6_and_the_pair (the rebind), test_link_end link_rebinds_its_v6_socket.

### 4.15 Review fixes (2026-12-16)

- **A replayed hello (finding 1).**
  - The hello now signs when it was made (the joiner's own clock) and which host it is for (the pinned key's
    fingerprint; zero when an address was typed). Auth version 5.
  - The host refuses a hello for another host with an index-0 answer, so the joiner's code still names the host it met.
  - A player already keyed at another endpoint:
    - the same hello again, or an older one, is a copy and is dropped (a real move of a session is session10's);
    - a newer one retires the old session at once (its lobby sessions end) and keeps its index for the new one.
  - The times are compared only with the same player's earlier hellos, so no two clocks are compared.
  - A lost session's "gone" entry goes out only when no other session holds its index.
  - A registration that doesn't open for one session is tried on the next with that index.
  - The check: each player's newest taken hello's time is kept beyond its session (beside the index it keeps), so a
    replay is refused with no live session too; a joiner unanswered for 2.5 s says a fresh hello (another key, a newer
    time), which retires a raced copy's session. A typed-address join's host field is zero (any host takes it): left
    as is.
  - The hellos' time (the link's and the pair hello's) comes from one clock kept beside the key (HelloClock, in its own
    file `hello_time.txt`, never the key's): max(the wall clock, the last + 1), never below the kept floor. It reserves
    a day ahead (only the same player's hellos are compared, so a time ahead costs nothing) and the game writes the
    reservation on a thread of its own, so a copy restarted with its clock set back (a dual boot, a time sync
    correcting a fast clock) still says a newer hello and joins at once.
  - The key file and the hello time are written whole or not at all (write_file_durably): a temporary file flushed to
    the disk (fsync / FlushFileBuffers) before it is renamed over the old one. A power cut can no longer leave the key
    file empty (a damaged key file is never replaced by itself: the identity and friends would be lost).
  - The host remembers at most 4096 players (their index, their last hello's time; Config::max_known): the one heard
    from longest ago and not in is forgotten first (a long-running b3lobby).
  - Tests: `test_link_end` a_replayed_hello_changes_nothing, a_replay_after_the_session_ended,
    an_unanswered_joiner_says_a_fresh_hello, a_clock_set_back_over_a_restart, known_players_capped, `test_player_key`
    hello_clock_never_back, key_file_written_durably, `test_online_auth` (the time and host signed).
- **A one-way path (finding 2).**
  - A game datagram sealed with the pair's key is taken from any of the player's known addresses: the table's, its LAN
    and IPv6 candidates, and where its datagrams go now.
  - Where the pair's datagrams go moves only to a path proven both ways:
    - a sealed challenge ('V', a nonce) answered by its echo ('v') from that address;
    - or the handshake's answer coming from it.
  - Only to a better path (IPv6 over LAN over the table's), or when the current one has been quiet for kDirectHoldMs, so
    two working paths don't flip-flop.
  - IPv6 step e's tries are these challenges now.
  - Tests: `test_game_seal` one_way_path_never_taken, v6_preferred_once_it_works (no flip-flop back),
    a_port_learnt_from_a_signed_hello.
- **The proof again after 50 bad datagrams (finding 7)** keeps what `set_me` keeps: the table's address (where it starts
  again), the LAN and IPv6 candidates, the key. Before, only where the last datagrams went was kept. Test: `test_game_seal`
  rekey_keeps_the_candidates.
- **A replayed pair hello (finding 9).** The game seal's pair hello signs its time (this copy's clock, never older than
  its last). Seal version 4. Each copy keeps, per player, the newest hello it took (over every reset of the pair): an
  older or equal one is dropped. The same hello again (its probe) is still answered with the same answer. The review's
  check: kept by the player's key (by index, a fast-clock player that left made the next player at its index "older" and
  the pair deadlocked), and refused only while the pair is keyed (an unkeyed pair takes it: a player back with its clock
  set right). Tests: `test_game_seal` a_replayed_pair_hello_is_dropped, pair_hello_time_by_key_not_index.
- **The check of finding 2.** A port learnt from a signed hello stays a known address after the pair's datagrams move
  on; a move counts as heard on the new path, so it does not flap back. Tests: `test_game_seal`
  a_learnt_port_stays_known, a_move_does_not_flap_back.
- **The channel's backoff (finding 8).** A packet's resend doubles from the timer as it was before this tick's backoff (its
  first resend was x4), and the timer itself backs off at most once a round trip (it was once a tick). Test:
  `test_online_link` channel_backoff_once_per_round_trip (250, 750, 1750 ms; ten packets timing out on ten ticks back it
  off once).
- **Bounded queues (finding 5).**
  - What waits for the game thread (with the network thread: the datagrams that are not the sealed channel's) holds at
    most 4096; past it they are dropped, counted and said once in 1000.
  - One channel payload's segments are gathered up to 256 KB (kMaxPayload); a bigger payload is dropped whole and
    counted (too_big).
  - (The hub's invite_rate_ is pruned with the link's other rate tables: online's quickwins.)
  - Tests: `test_link_end` the_game_threads_queue_is_capped, `test_online_link` channel_payload_cap.
- **A moved session's lobby sessions (finding 3).** When session10 moves a session to a new address, the link lists the
  move (take_moved), and RemoteSessions::peer_moved re-keys that player's lobby sessions there (the game's host and
  b3lobby both). Before, they stayed keyed by the old endpoint and the lobby's answers went there. Test: `test_link_end`
  remote_sessions_in_the_lobby (a joiner's socket moves mid-session; its next answer reaches it).
- **The IPv6 address offered (finding 10).**
  - local_v6 starts from the route's own choice (the system's source address toward a public address: the interface
    the game's traffic really leaves by, not a VPN's or another card's), none when that is not a public address. From
    the system's list it then takes a temporary (RFC 4941) address in the same /64, never a deprecated or tentative
    one (pick_v6_for_route over pick_v6_candidate); with none known to be temporary, the route's own choice (which
    prefers a temporary address by default).
  - Linux reads /proc/net/if_inet6 (its temporary / deprecated / tentative flags). On Windows the stable address has a
    random suffix too (RandomizeIdentifiers): among the random ones in a /64, those with a shorter preferred lifetime
    than the longest are the temporary ones. macOS lists none here: the route's choice.
  - The IPv6 sockets are bound to that address, and the address offered (the table, the registration) is the one the
    socket is bound to (LinkSocks::v6_addr), not a fresh pick: the temporary address changes, the socket's does not.
  - Tests: `test_online_link` local_v6_list_and_pick, udp_v6_and_the_pair.
- **The in-game host's limits (finding 6)** are b3lobby's: 5 hellos a second from one address, 400 datagrams a second from
  one endpoint. A keyed session's sealed datagrams have their own ceiling instead, 2000 a second (a joiner relaying a
  whole race sends up to ~800); the ones that do not open count against the 400. Test: `test_link_end`
  the_limit_spares_a_keyed_session.

### 4.15 The race's remote cars (2026-12-14 to 12-16)

Measured on two copies under simulated networks (`B3NATIVE_ONLINE_SIM`: clean, hotspot, badwifi, far, far300, stall;
`B3NATIVE_ONLINE_LINK_SIM` puts the lobby link under the same one), with each copy's own car driven by the game's AI.

- **Send gap.** Each network player object sends its car's state when the frame modulo the gap is the peer's index; the game's
  gap is 5 (about 12 updates a second). Online it is clamp(players, 2, 5): 30 a second in a two-player race (about 1.5 KB/s
  each way), the game's 12 from five players on.
- **Drawing the remote cars.** Within the game's physics range (the network car's physics on: within 125 m, where contacts
  happen) a remote car is drawn exactly where the game has it, its collision body. Beyond it the game stands the car at each
  received record; there the renderer dead-reckons its position between records and eases each correction in, never its
  rotation. A respawn (the record's crash flag) is drawn as the jump it is; a stall's catch-up glides up to 50 m.
- **Clock sync.** Each copy counts race frames from when its own race was set up (the network frame counter less a base taken
  then), so the copies' frames could differ by several frames for a whole race, and every record's age with them. The host
  sends its race frame three times just after its setup (`'C'` on the link, never resent); a joiner moves its base once, to the
  least delayed message's moment (its arrival less the link's lowest round trip / 2), and only before the race's GO -- a
  one-shot move, not a slew: no base moves mid-race. `B3NATIVE_ONLINE_CLOCKSYNC=0` turns it off.
- **Frame budget.** An online race keeps the port's frame budget headroom from its setup to its end (not only while records
  arrive): without it a heavy frame could slip a VBlank, the frame cap would refuse the catch-up tick, and that copy's race
  frames fell behind the other's for good.
- **Takedowns.** As in the original game, no takedown travels in a record: each copy's own physics decides its own car's
  crash from the collision with the other player's car as it simulates it, and the score credits the car that hit it.

## 5. What stays the same

- Online starts only when the player picks ONLINE; an offline session runs none of this: golden byte-identical.
- No game code changes: the rows sit at library entry points, as for the pads, the memory card and the sound, and
  DirtySock's EE side is EA's code written as C from the retail asm, not a re-implementation.
- The game's online code was never run by the port's checks. Bugs of the native build in that code (the bug classes
  the port already knows) will appear there for the first time; phases 1-3 will find them.
- Nothing from EA's servers is used or contacted. The EA host names are only mapped to the embedded lobby.

## 6. What remains unknown

- (Settled up to the room in 4.2.) The exact reply codes and push order the game waits for at each step. Phase 1's transcripts settle this. (The
  TagField text format is read: [online-ea.md](online-ea.md) section 4.1.)
- What values `sess stat` must report (its reply layout is read: online-ea.md section 4.2), and what the `secu` /
  `keys` paths expect back.
- Whether `+ses` is needed before the race, and what it carries.
- The retail type numbers of the P2P messages, the header layout (Revenge's layout is assumed), the race update's
  size, and how often it is sent.
- The maximum players per game (6 assumed).
- How long the game waits for UPnP and the NAT helper before it falls back, and whether the fallback path is quick
  enough without hooks.
- (Answered in phase 0b, 4.1: at DirtyDnasInit and the three export stubs.) Where to answer DNAS: at `DirtyDnas*`, at `CB3NetworkManager`'s DNAS status, or in the DNAS module the loader
  relocates.
- (Answered in 4.1: the combination list the ezNetCnf server gives, one usable entry.) The network-configuration flow: which `sceNetcnfif` answers make the select page offer one entry.
- The buddy protocol's transport and which messages the buddy pages need; which DirtySock entry points the game
  reaches with buddies left out.
- Whether the online game code's drafts (not byte-proven, for example the socket threads func_0022E200 and UPnP's
  FindGatewayDevice) behave like retail.
- How the game's network clock behaves when one copy cannot keep 59.94 VBlanks per second.
- Whether the game's own encryption of P2P messages (the session key) works unchanged with a key from the embedded
  lobby.
