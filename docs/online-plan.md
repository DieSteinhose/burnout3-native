# Online play between two PCs: architecture and plan

> **Status (1.6.0): online play is in the release and on by default; this note is the design record.**

Status: plan (2026-11-19). The game's own online mode runs natively as far as WAITING FOR PLAYERS on one copy, through
an embedded lobby (`native_play --online-host`, [online-native.md](online-native.md) section 4.2). A lockstep
prototype for the local 2-player modes also exists ([online.md](online.md)). This note sets out how the PS2 game's
online race works, what a replacement for EA's servers has to provide, the hosting options and their costs, and the
milestones. Facts about the retail game are cited by retail address. **[R]** marks a name or reading taken from the
later prototype symbols and not proven in retail.

Online starts only when the player picks ONLINE; an offline session runs none of it, and the golden checks stay
byte-identical.

**Builds from the committed bundle:** `gen/native` was regenerated for the online work (2026-11-21, `make native-bundle`
from decomp boot2w): it has decomp2host's two online fixes (STRUCT_SLACK, the `bp = buf` escape) and the `ea` track in
the native selection, so a bundle build (`NATIVE_FROM=bundle`, as the packages are built) runs online as a build from
the decomp does. Online changes to the generator or the selection need `make native-bundle` and a `gen/native` commit
again.

## 1. Two routes, one recommendation

| | A. The game's own online mode | B. Lockstep of the local 2-player modes |
|---|---|---|
| What players get | The ONLINE menu as on a PS2: accounts, rooms, game lists, create / join, up to 6 players (section 2.6), the online race modes | The split-screen 2-player modes, one player on each PC |
| Netcode | The game's own: state sync, each copy simulates its own car (section 2) | The port's: both copies run the whole game from the same inputs |
| Latency | Hidden by the game's prediction, as on the PS2 (designed for 2004 broadband) | An input delay on every frame; felt above about 100 ms round trip |
| What exists | DirtySock's EE side as C (519 of 553 functions), the adaptor and network configuration, the embedded lobby up to WAITING FOR PLAYERS, two copies in one game over the loopback (M2) | Working on one PC (two processes on loopback), with desync checks; no menu |
| Players | 2 to 6 | 2 |

**Recommendation: A is the main track.** It is what players ask for: the game's own online modes with more than two
players, the game's code unchanged. B stays as it is, a command-line option for two players who can reach each other
(a LAN or a VPN). It needs no further work to be useful and shares the transport (section 4).

## 2. How the PS2 game's online race works

### 2.1 Layers

```
 online pages (CB3Online*Page, 0x30F010-0x34CD50)         menus, account, room, game setup
 CGtLobbyPS2DirtySock (0x335DE0-0x33C8D0)                 the lobby client: EA's LobbyApi over the "Aries" text protocol
 CB3NetworkManager (0x26CAB0-) + CGtNetworkPlayerManager    the race: messages, clock, host, NAT data
 CGtPS2LibNet (SendTo 0x22EDE0)                            one UDP socket, port 3658, a 32-entry send ring and receive ring
 sceInsock* / DirtySock IRX                                the PS2's IOP network stack (the port answers here)
```

The lobby server (EA's, gone since 2012) sees only the lobby protocol. **The race goes peer to peer**, in a full mesh:
each copy sends unicast UDP to every other player's address and port (send loop func_00270E10). The server never
carries race traffic.

### 2.2 What is sent

Every message has a 16-byte header: an XOR checksum byte (two flag bits kept out of it), game id, flags (reliable,
ack, nack), type, sender id, receiver id, and the frame number (CB3NetworkMessage::Prepare 0x1A84A0; check
func_0022D920).

| Type | Message | Reliable |
|---|---|---|
| 1 | sync time (32 bytes) | no |
| 8 | race update | no |
| 9 | all NAT data finalised | yes |
| 0xA / 0xB | race ready / start countdown | yes |
| 0xC | finished race [R] | yes |
| 0xD / 0xE | ping / reply [R] | no |
| 0xF / 0x10 | host keepalive [R] / new host | no |
| 0x11 | has headset | no |
| 0x12 / 0x13 | replay header / body | — |
| 0x14 | game mode status | yes |

**The race update** (writer func_001A9DD0, reader func_001A9200) is 48 bytes: the car's orientation (three byte
angles), position (three 16-bit values inside the track's bounding box), velocity and angular velocity (16-bit fixed
point), the race frame, the driving controls, state bits (crashing), an aggression byte, and then 22 bytes for each
crashing traffic car the sender owns (at most 8, or 24 in Crash mode). Size: 48 + 22n bytes (func_0023B8C0).

### 2.3 How often

Each peer gets a race update **every 5 frames**, unicast, and different peers' turns fall on different frames
(func_0023BD20 [R IsOurTurnToSend]: `race frame % 5 == the peer's index`; the gap is set to 5 at 0x392040). A crash
forces three immediate sends to everyone (0x26DD00). Traffic-car data is rationed by a budget of 10,240 bytes per
second shared across the players (func_0023BE90). So a player's upload is about **1 KB/s per peer without traffic and
at most about 10 KB/s in all**; a 6-player race is under 100 KB/s for the whole mesh. That is small for any connection
today.

### 2.4 State sync with prediction (not lockstep)

The copies do not share one game state. Each runs the physics of its own car authoritatively. A remote car is driven
by CB3NetworkCarPhysics::Update (0x268970): snap to the received state, extrapolate with the real physics for up to
8 frames of measured lag (LightweightUpdate), then blend the shown pose to the prediction over 10 frames, and between
updates run the full car physics with the received controls. Lag is a 30-sample average in frames (func_0023F1B0).
Remote cars beyond 125 m are not simulated (0x269B70). Takedowns, shunts and slams are detected by each copy on its
own car and reported in the updates; the receiver crashes its own car when told (func_0023B000 [R]). Traffic cars
belong to one peer each (+0x242B), which reports them. **There is no central authority.**

Consequences for the port:

- **Determinism is not required between copies.** The race does not need the bit-exact lockstep of route B. The
  copies only need the game's own code (unchanged) and the datagrams. Each copy stays deterministic on its own, so a
  run can still be recorded and replayed with its received datagrams.
- **Latency is hidden the PS2 way.** Prediction covers up to 8 frames (133 ms) of one-way lag; beyond that remote cars
  correct visibly, as they did in 2004.
- **The game's clocks run in frames.** A client that hears nothing from the host for **72 frames (1.2 s)** after the
  first 600 picks a new host (func_0026FAA0). A copy that stalls (a window dragged, a loading hitch, a slow PC) for
  more than a second can therefore trigger a host migration. The port's pacing must keep both copies near real time,
  and a paused or unfocused window must keep the game running while online.

### 2.5 Reliability, clock, start, host

- **Reliable messages** are buffered (32 slots) and resent every 10 frames until acked (func_002300D0 [R],
  func_00235DF0). Unreliable ones are latest-wins. Bad checksums, wrong game ids and unknown senders are dropped or
  nacked (func_00235F80 [R]).
- **Encryption:** XTEA, 32 rounds. The header's bytes 3-15 are always encrypted, the body for types 8, 12 and 20
  (0x26CC70). **The host makes the key and sends it with the NAT data over the lobby**, not peer to peer (0x3248F0,
  CB3NetworkManager::Update 0x270ED0). Nothing is received until a key is set. **So the lobby must deliver the
  game's player-to-player lobby messages**: phase 3 depends on it.
- **Clock:** a shared float clock (manager +0x32978). A client asks the host at most every 6 frames and takes host
  time plus half the average round trip (func_00240730). It counts as synced after 8 replies within 0.05.
- **Start:** the reliable start-countdown message carries a start time on the shared clock and the list of players
  that have seen it; each copy passes it on, and the earliest start wins (func_0026E460).
- **Host migration:** a succession list sorted from the host (0x26CAB0); the new host broadcasts NEW HOST, and the
  sync-time roles swap. This covers the race. The lobby (section 3) is a separate question.

### 2.6 Players and NAT

The network layer has 8 player slots (0x271730), the race arrays 6. **Six players per race** is the working
assumption until a six-copy test.

Before a race, each copy tries UPnP on its router (func_00230600, gives up after 60 s) and EA's NAT helper
(`mngl` against demangler.ea.com, game key "burnout3-ps2-2004", func_00230C50), and after **10 s** without an answer
falls back to the plain port 3658. The peers then exchange their NAT data through the lobby and test each other
(15 s per step, func_002311D0). In the port both are answered locally. UPnP finds no gateway and `mngl` succeeds at
once with the peer's virtual address, so the real NAT traversal is the port's job, below the game (section 4).

## 3. What the replacement server must provide

The port answers the IOP boundary (the DirtySock RPC services and Sony's socket library), so the game's lobby frames
arrive in plain text and the game's UDP datagrams arrive as data to forward. The replacement has five parts:

| Part | What | Exists? |
|---|---|---|
| **Login** | `acct`, `auth`, `pers`, `cper` / `dper`: any account and password accepted; the persona is the player's name. Nothing to store between sessions (the game keeps its EA login on the memory card) | yes, `online_lobby.cpp` (single copy tested) |
| **Lobby** | rooms (`move`, `+usr`), the game list (`+gam`, `gsea`), `gcre` / `gjoi` / `gset` / `gsta` / `glea` / `gdel` with the play record (`+mgm`, `+ses`, `+agm`) to every member, chat and the game's own player-to-player messages (`mesg`), keepalives (`~png`), news and terms texts (`htps`, the port's own words), buddies answered empty | up to `gcre` / `gset` verified; `gjoi` / `gsta` unit-tested; `mesg` routing to named players not done |
| **Matchmaking** | the game's own: a room's game list, JOIN GAME, QUICK MATCH / PLAY NOW (`gsea`). Across lobbies: a list of open lobbies (optional) | in the room only |
| **Address book** | each player's address for the race: the lobby gives every player a virtual address (192.168.0.10 + n) in its records, and each copy maps virtual addresses to the real endpoint of that player | WIP (loopback only) |
| **NAT traversal / relay** | turning "player n" into a UDP path that works through home routers: direct, hole-punched, or relayed | not started |

Not needed: rankings (a later extra, local to a lobby), DNAS, EA's crypto (the port is below it), anything from EA.

## 4. Transport, NAT traversal and hosting options

### 4.1 The overlay link (all options)

Each copy has one UDP socket. It carries, per peer:

- the lobby stream (a joiner's lobby sessions to the host's embedded lobby), made **reliable and ordered** by the port
  (the lockstep prototype's `net_lockstep.h` already has acks and resends; WIP online 2 sends lobby frames as bare
  datagrams, enough on loopback only);
- the game's datagrams for that peer's virtual address (unreliable, as the game expects).

Every datagram should be authenticated with a session key from the join, so a third party cannot inject lobby frames
or race updates. The game's own XTEA covers part of the race traffic but not the lobby.

### 4.2 Hosting options

| Option | How players meet | Who runs what | Cost | Risks |
|---|---|---|---|---|
| **1. Player-hosted, direct connect** | the host's copy runs the lobby (`--online-host`); others join with the host's address and port, typed in or as a code that holds them | nobody runs a server | none | the host must be reachable: a forwarded port or UPnP / NAT-PMP / PCP on the router, IPv6, or both players on a LAN / VPN (Tailscale, ZeroTier, WireGuard). Fails behind CGNAT for IPv4 without a VPN. Some support load ("it doesn't connect") |
| **2. Player-hosted lobby + rendezvous** | as 1, but a short invite code; a tiny rendezvous service swaps public addresses (learned by STUN) and both sides punch | someone runs a rendezvous (+ STUN), or public STUN and a public BitTorrent tracker / DHT are used | own rendezvous: the smallest VPS (a few dollars a month); public infrastructure: none, but depends on others' goodwill | symmetric NAT on both sides and UDP-blocking networks still fail without a relay; public trackers can vanish; the rendezvous sees players' addresses |
| **3. A small self-hosted server** | one program (`b3lobby`: the embedded lobby compiled on its own, plus rendezvous and a relay) at a fixed address; every copy logs in to it; a server browser and quick match across all players | the project owner (or any community member) runs it | a 1-vCPU VPS, about $5-10 a month. Relay traffic only for pairs that cannot punch: 10 KB/s per relayed player, so even 100 relayed players is about 1 MB/s (most VPS plans include several TB a month) | operations: uptime, updates, abuse (names, chat), denial of service; privacy (it sees IP addresses; logs need a policy); legal: running a lobby for an EA game, a matter for the project to judge; security: it parses untrusted input from the internet and must be hardened and fuzzed |
| **4. A store's networking** (Steam / Epic P2P and lobbies) | the store's friends list and lobbies; its relays | the store | none in money | ties the port to a store, its SDK and terms; not open to every player |

**Recommendation:** build in the order 1, then 2, then 3 as an optional program, and never make a server mandatory.

- Option 1 needs no infrastructure, is testable on one machine, and works today for LAN parties and VPN users.
- Option 2 makes most home connections work with a code.
- Option 3 gives the "find a game" experience players remember. It is the same lobby code, so it costs little extra
  once 1 and 2 work. The project decides whether an official instance exists; the program lets anyone run one.

**Decided (2026-12-10): everything free, no server run by the project.**

- **Direct connect** (option 1) first.
- **Invite codes without a server:** the host's code holds its public endpoint, learned from public STUN plus a
  UPnP / PCP port mapping on its router. When hole punching needs both sides' endpoints, the joiner answers with a
  reply code of its own.
- **Relays:** the host relays the legs that cannot punch (at its own upload cost).
- **Server browser:** the launcher reads a list of community servers (anyone can run `b3lobby`); the list ships empty
  or community-only. (M8, 2026-12-11: `b3lobby` built and tested on one machine, online-native.md 4.7; the launcher's
  list is the player's own, empty at first. No public server, no relay yet.)
- **Identity:** a per-install Ed25519 player key (no e-mail or password), a display name plus a short tag. Reserving
  a name per server is an option for that server's operator. Friends, bans and blocks go by key; the key can be
  exported and imported.

**The link's key (M7 identity, done 2026-12-11).** The M5 hello carried the session key in the clear. It is replaced by
a signed X25519 handshake (online-native.md 4.6): each side brings its Ed25519 player key and a fresh X25519 key, the
joiner's hello and the host's answer are signed, and the session key comes from the X25519 secret. The player key,
`Name#TAG`, export / import on the launcher's page and the game's account pages filled from them came with it.

### 4.3 What fails, and the fallback

Hole punching works between ordinary home routers and usually through CGNAT. It fails when both sides are behind
symmetric NAT, and anywhere UDP is blocked. Then a relay is the only answer: the host can relay guest pairs that
reach it (it costs the host upload), and a relay (option 3, or a TURN server) covers the rest. Without a relay
configured, those players cannot join, and the port must say which step failed.

## 5. Milestones

Effort is a rough guess in working days with the port's checks, after review. It assumes the
game's online code works natively as far as the earlier phases found: it has never run in a real race, and native-
build bugs in it (the known classes: escapes, missing rows, struct sizes) will turn up and are the main uncertainty.

| # | Milestone | Work | Check | Effort |
|---|---|---|---|---|
| M1 | **Online 1 on today's code** (done) | the archive's online stack ported: DirtySock C, the adaptor, the embedded lobby to WAITING FOR PLAYERS | `SCENARIO=onlinecfg ONLINE_LOGIN=1 STRICT=1` tour PASS (lobby stage `game`) | done |
| M1b | **Hardening before play tests** (part done) | done: every frame into a game copy guarded (play records' COUNT / NUMPART clamped to 8 / 2, oversized frames dropped instead of stalling the session), lobby field and request caps, game options for the game's host only with the size capped at 6, no second seat, the joiner's link taking only its host, remote sessions capped per sender, logged bodies printable only; the lockstep's absolute per-frame deadline, the window's close ending a wait, far-ahead records dropped, a session code, refusals that keep the host waiting, an allow-list (and value check) for the host's settings. To do, before M3 (the game's own P2P parsers, reached once datagrams flow): packet-supplied lengths into fixed buffers in the reliable-message buffer (GtNetworkPlayerManager, `memcpy(s->field_C, data, len)`), the replay body (CB3NetworkReplayBodyMessage::Retrieve 0x3753F0 / Prepare 0x375450) and the online stage's replay unpack (0x390990); the UPnP description parser (FindGatewayDevice: one unclamped strncpy; unreachable while the port answers "no gateway"); strcpy of lobby / buddy / persona names into fixed fields in the online pages and DirtySock (BuddyApi, LobbyApi). Fix by the port's means: a size check on datagrams at the socket rows (the game's largest message bounds it), rows for the few functions that take a length from a packet, and the lobby guard capping names before the game copies them | unit tests per case | 2-4 more |
| M2 | **Two copies in one game, loopback** | the lobby link made reliable; the joiner's records (address, persona, ids) right; `+usr` / `+gam` / `+mgm` to both; JOIN GAME, SELECT CAR, both in WAITING FOR PLAYERS with two names | two native_play runs on 127.0.0.1 (online_link_check.sh), both logs show the same two-player `+mgm`; screenshots | 3-5 |
| M3 | **Race start, loopback** (done) | `gsta`, `mesg` routed to named players (NAT data and the XTEA key), the game's UDP over the link with virtual addresses, `mngl` / UPnP quick, paced real-time runs | both copies pass NAT data, sync the clock, load the same track and reach the countdown | done |
| M4 | **A full race, loopback** (done) | race to the results and back to the room; leaving mid-race; host migration; a crash replay | scripted race on both; repeat with simulated latency, jitter and loss (`--net-sim` on the link) | done |
| M5 | **Direct connect, two PCs** | `--online-join <address>`; the link bound to all interfaces (opt-in); a key per session; a port-mapping attempt (UPnP / NAT-PMP / PCP); the launcher's HOST / JOIN page | **two PCs**: a LAN, then a VPN, then the internet with a forwarded port; Windows to Linux | 5-8 |
| M6 | **Three to six players** | the host's lobby with several joiners; mesh links between guests; the host relaying guest pairs that cannot link | up to 3 copies on one PC (needs that allowance), then more PCs | 4-6 |
| M7 | **Invite codes and hole punching** | STUN, the code exchange (own rendezvous, or public tracker / DHT), candidate checks, keepalives | unit tests with a simulated NAT (cone, restricted, symmetric, CGNAT timeouts); a two-PC test across two home networks | 8-12 |
| M8 | **Optional lobby server** (`b3lobby`) | the lobby on its own, many lobbies / rooms, rendezvous and relay, rate limits, logging policy, fuzzed parser | soak test with many scripted clients; a public test once approved | 8-12 |
| M9 | **The rest of the game** | QUICK MATCH / PLAY NOW, rankings local to a lobby, buddies, kicks, rejoin, headset left off | front-end tours over every online page with two copies | 5-10 |

M2-M4 deliver real play on one machine. **M5 is the first real online game between two PCs**: about 3-6 weeks of work
from today, depending on what the game's own online code turns up. M7-M8 make it work for ordinary players without
port forwarding.

## 6. Testing: one machine and two PCs

**On one machine (loopback, offscreen):**

- The lobby protocol: unit tests (`test_online_lobby`), DirtySock's C against retail (`test_ea`), the link
  (`test_online_link`), the lockstep transport (`test_net_lockstep`).
- One copy through the online pages: `SCENARIO=onlinecfg ONLINE_LOGIN=1`.
- Two copies (M2-M4): two native_play processes on 127.0.0.1, each with its own virtual address and real port. They
  must run **paced** (real time) from the lobby on, because the game's clock sync and host timeouts count frames
  against each other: an unpaced copy running five times faster looks like a stalled peer to the other.
- Bad networks: latency, jitter, loss and duplication simulated on the link (the lockstep prototype's `--net-sim`
  shape).
- NAT traversal logic: a NAT simulator in unit tests. It cannot prove real routers.

**Needs two PCs (or more):**

- Real NAT and routers: port mapping (UPnP / NAT-PMP / PCP), hole punching, CGNAT, hairpinning, IPv6.
- Real firewalls: the Windows Defender firewall prompt, macOS's local-network permission.
- Real latency and loss over the internet, and pacing on a real display (vsync, a window losing focus, a loading
  hitch) against the game's 1.2-second host timeout.
- Cross-platform: Windows against Linux / macOS (the copies need not be bit-identical for route A, but the message
  layouts and the clock must agree).
- More than three players, beyond what one machine runs at real time.

## 7. Risks

- **The game's online code is untested natively.** Every phase so far found native-build bugs in it (escapes, missing
  rows, a struct the decomp sizes too small). The race path (CB3NetworkCarPhysics, the message code, the threads in
  CGtPS2LibNet) is next and has drafts that are not byte-proven.
- **Pacing:** the frame-counted timeouts make stalls visible as host migrations. The port may need to keep the game
  running while online even when the window is unfocused, and to avoid long blocking loads.
- **Cheating:** the game trusts each peer's own car and takedown reports, as on the PS2. A modified copy can cheat. The
  identity check of the lockstep prototype (program hash, disc) can refuse mismatched copies, but not a determined
  cheater.
- **Security:** the link and any server parse untrusted input. Every datagram is authenticated, and the server is
  fuzzed, before anything is exposed beyond a LAN.
- **Legal and operational** risks of option 3 are the project's to weigh; options 1 and 2 involve no server run by the
  project.
