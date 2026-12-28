# Online play: where it stands and where it's going

> **Status (1.6.0): online play is in the release and on by default; this note is the design record.**

A short overview for collaborators. The detailed design (protocol notes, retail addresses, hosting options, risks) is
[online-plan.md](online-plan.md); the native work on the game's online code is [online-native.md](online-native.md),
DirtySock's port [online-ea.md](online-ea.md). (A separate lockstep prototype for the local 2-player modes is
[online.md](online.md).)

Online is in the release and on for a game started from the launcher; it starts only when you pick ONLINE, so an
offline session runs none of it and the port's checks stay byte-identical. It builds from the committed code alone (the generated game code in `gen/native` includes the online
parts); no decomp checkout is needed.

## 1. The approach in one paragraph

The port runs **the game's own online mode**: the ONLINE menu, accounts, rooms, game lists, create / join, the online
race modes with up to six players, and the game's own netcode. The game's own code runs as it is. The port answers the
layer the PS2 game talked to (Sony's socket library and EA's DirtySock services on the IOP), so the game's lobby
protocol arrives as plain text and its race datagrams arrive as data to forward. The race itself is **peer to peer**
(a full mesh of UDP between the players, state sync with prediction, as in 2004): a server only ever has to do the
lobby part, never carry the race.

## 2. What is implemented

| Milestone | Status | What it means |
|---|---|---|
| **M1: the online stack natively** | done | DirtySock's EE side as C (519 of 553 functions), the network adaptor and configuration, and an **embedded lobby** inside the port (`native_play --online-host`) that answers login, accounts, rooms, the game list and game creation. One copy reaches WAITING FOR PLAYERS. |
| **M1b: hardening** | mostly done | Every lobby frame into the game guarded (counts and sizes clamped, oversized frames dropped), field and request caps, a session code, the joiner taking only its host. Still to do, before M3: size checks where the game's own code copies a length or a name from a packet into a fixed buffer (its peer-to-peer message parsers, the crash replay's body, lobby and buddy names). |
| **M2: two copies in one game (loopback)** | done | Two copies on one PC: the joiner logs in to the host's embedded lobby, JOIN GAME, the host's WAITING FOR PLAYERS lists both names and cars (`tools/native/online_link_check.sh`). The lobby link between copies is UDP made reliable and ordered by the port (acks, resends; it passes over a simulated lossy network). |
| **M3: race start (loopback)** | done | The host presses Start in WAITING FOR PLAYERS and both copies load the same track and race each other: each sees the other's car with its name, positions 1/2 and 2/2 (`tools/native/online_link_check.sh` with `RACE=1`). The game's own player-to-player data (NAT data, the session key) goes through the lobby, its race datagrams over the link; both copies run in real time, loading screens included. |
| **M4: a full race (loopback)** | done | Both copies race to the online RESULTS (both names and times), report the race to the lobby and go back to its room, by themselves; a player who leaves mid-race: the other finishes; the host who leaves: the joiner finishes as the race's host (the game's own host migration), then the game's DISCONNECTED box (the lobby lived in the host's copy); 5% loss, 2% duplicates and 60 +- 30 ms of delay on the race's datagrams change nothing. Party Crash (the Crash mode for two) plays to its end with the copies swapping their crash replays. |
| M5: two PCs, direct connect | prep done | `--online-join <address>` beyond the loopback (the link on all interfaces, opt-in), a HOST / JOIN page in the launcher, a per-session key, a port-mapping attempt (UPnP / NAT-PMP / PCP). The first real online game.. Prep done: the lobby link reliable, ordered and authenticated (a per-joiner key), a gone joiner noticed and taken out of its game, sockets bound to a chosen address; a Linux host in WSL and a Windows joiner start a race together. |
| M7 identity | done | A player key per install (Ed25519, in the user data folder), shown as `Name#TAG`; the link's hello replaced by a signed X25519 handshake (no key in the clear); the player's name as its persona in every lobby (a second of the same name gets "2"); the game's own account pages filled in; export / import of the key on the launcher's ONLINE page. |
| M8: b3lobby | first version | The lobby as a server of its own for a community to run: every copy joins it, gets its own player index and the others' places, and the races go between the copies. Limits, a logging policy without addresses, fuzzed; the launcher's own server list (empty at first). Built and tested on one machine only; no public server, no relay yet. |
| M6-M9 | planned | 3-6 players, invite codes and hole punching, an optional lobby server, and the rest of the online pages. |

## 3. Try it: two copies in one game on one PC

What works today is M4: two copies of the game on one computer race each other from the same online game's waiting
room to the results and back to the room.

**Build** (Linux or WSL; the packages, SDL 3 and your own game disc as in [BUILDING.md](BUILDING.md)):

```
make -j8 NATIVE_FROM=bundle build/native_play build/libb3render.so
```

**Or from the launcher**: its ONLINE page has HOST A GAME (it shows the address and the invite code to give) and JOIN
(paste the code or type the address); with "Players on my network" on, another PC on the same network (or the same VPN)
can join.

**Run two copies** in two terminals, the host first. `B3NATIVE_RUN_UNFOCUSED=1` keeps a copy running while you use
the other window (by default a window without the focus holds the game, and the host's lobby with it). The joiner
gets its own data folder (`B3PORT_USER_DIR`) so the two copies keep separate settings and memory cards.

```
# the host: the embedded lobby, and the link on 127.0.0.1:47100
B3NATIVE_RUN_UNFOCUSED=1 build/native_play --game /path/to/Burnout3.iso --online-host

# the joiner: its lobby is the host's, over the link
B3NATIVE_RUN_UNFOCUSED=1 B3PORT_USER_DIR=$HOME/b3-joiner build/native_play --game /path/to/Burnout3.iso \
    --online-join 127.0.0.1:47100 --online-index 1
```

In each window: ONLINE > accept the notice > the network configuration ("PC Network") > CREATE NEW ACCOUNT with any
name, password and e-mail, and on its second page any parent's e-mail (a different name in each copy; the embedded
lobby accepts anything and keeps nothing between runs) > the persona > LOBBY SELECT > the room. Then the host chooses CREATE GAME, goes through its two pages and picks a car;
the joiner chooses JOIN GAME, the host's game, and a car.

**What you should see:** the host's WAITING FOR PLAYERS page lists both names with their cars, under PRESS START
BUTTON TO START GAME. The lobby traffic is logged on each terminal as `[online-host] ...` lines (the host's shows
`<- gjoi` when the joiner joins). The host's Start (once the joiner is in) shows PLEASE WAIT, THE GAME IS ABOUT TO LAUNCH
on both, then the race loads on both (`<- gsta` on the host's terminal).

(Retired in 1.6.0: `tools/native/online_link_check.sh` and race_check's `onlinelink` tour scripted the account pages and
JOIN GAME of this first flow, which the online hub has since replaced. `tools/native/online_pkgcheck.sh` checks today's
flow; the commands below are kept as the record of M2-M4.)

The same test ran unattended and offscreen (both copies scripted, a PASS / FAIL at the end; it needed a memory card
folder, `SAVES`, as `tools/native/race_check.sh`):
`tools/native/online_link_check.sh build/native_play build/online_link` (the waiting room, unpaced), and with the race
start, both copies in real time from shortly before the join (about 15 minutes):
`RACE=1 tools/native/online_link_check.sh build/native_play build/online_race`. M4's: `RACE=full` (the race to the
results and back to the room; the game's AI drives each copy's car), `RACE=leave-join`, `RACE=leave-host` (a copy
ending mid-race), each about 25 minutes; `B3NATIVE_ONLINE_SIM=loss=5,dup=2,delay=60,jitter=30` with any of them (a bad
network on the race's datagrams); `ONLINE_CREATE_KEYS` sets CREATE GAME's rows (the script's comment: LAPS 1, a Crash
mode for two).

## 4. How we want online to work ideally

**No single point of failure.** Online must keep working if any one server or person disappears. So it's layered,
built in this order, and **no server is ever mandatory**:

1. **Player-hosted, direct connect.** The host's copy runs the lobby; friends join by address (or a code that holds
   it). Works on a LAN, over a VPN (Tailscale, ZeroTier, WireGuard), or with a forwarded port. Needs nobody's server.
2. **Invite codes and hole punching.** A short code instead of an address; a tiny rendezvous swaps public addresses
   and both sides punch through their routers. Covers most home connections without port forwarding.
3. **Matchmaking servers, optional and pluggable.** A server where every copy can log in to find games across all
   players: a server browser, quick match, rooms. This is where **community matchmaking servers** come in: an
   existing community server (one already runs for another PC port of the game) could be one of them. The launcher
   would hold a **list of servers** the player can choose from or add to, with direct connect always available
   beside it. Anyone can run one (the lobby is the same code compiled on its own).
4. A relay for the few connections that can't punch (both sides behind symmetric NAT, or UDP blocked), hosted by the
   game's host or a matchmaking server.

## 5. What we'd want from a matchmaking server (and a PR adding one)

- **Optional:** a server is an extra way to find games. Direct connect and codes keep working without it.
- **Configurable:** a server address in the launcher's online page (a list, with a default the project owner picks),
  not one host compiled in.
- **Speaks a documented protocol,** so other servers can implement it. Ideally the game's own lobby protocol (what
  the embedded lobby already speaks), so the same client code talks to a player's host and to a server.
- **Lobby only:** the race stays peer to peer; a server relays only when two players can't reach each other (in a
  3-6 player race, only for the one broken leg of the mesh, not the whole room).
- **A reference server is planned** (`b3lobby`, milestone M8): the port's embedded lobby compiled on its own, so a server
  operator can run a working lobby for the game's protocol without re-deriving the frame layouts.
- **Privacy and security:** the server sees players' IP addresses and names, so it needs a clear logging / retention
  policy; every frame it sends is checked by the port like the embedded lobby's (it's untrusted input); traffic between
  copies authenticated with a per-session key from a signed key exchange (each player's own Ed25519 key).
- **Fits the port's rules:** off by default, nothing from EA's servers or files, and no change to what an offline
  player gets.

## 6. Open questions for a collaborator

- How does your matchmaking server talk to the game: does it speak the game's lobby protocol (EA's "Aries" text
  frames), or its own protocol with the port translating?
- How are races carried: peer to peer between players, or relayed through the server?
- How do players meet across NATs today (hole punching, a relay, port forwarding)?
- Would you be open to the server being one of several, with direct connect beside it?
- How do you handle player identity: throwaway session names, or persistent accounts / leaderboards (a database)?
  The embedded lobby keeps no accounts between runs today (any name and password accepted).
- What's needed to keep it running (hosting, moderation of names / chat, abuse)?
