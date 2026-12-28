# Online play: lockstep on the deterministic game

> **Status (1.6.0): online play is in the release and on by default; this note is the design record.**

Status: **design and working prototype** (online1, 2026-11-14). Two copies of the native game, on two PCs or on one,
play the game's own local 2-player modes over UDP: one is player 1, the other player 2. The original online service
is gone and its lobby protocol is not used. The game's ONLINE menu still says there is no network adapter. A session
is started from the command line, not from a menu.

```
native_play --net-host [--net-port 47330] [--net-bind 0.0.0.0]     player 1: waits; prints the session code
native_play --net-join <address>[:47330] --net-code <code>          player 2: joins with that code
```

Without these options, nothing of it runs and native_play behaves exactly as before.

| Option | Meaning |
|---|---|
| `--net-host` | wait for the other player (this side is player 1) |
| `--net-join <address>[:port]` | join a host (this side is player 2) |
| `--net-code C` | the session code: the host prints one when it is not given; the joiner must give it. A hello without it, or from a different game, is refused and the host goes on waiting |
| `--net-port N` | the host's UDP port (default 47330) |
| `--net-bind <address>` | the host's listening address (default all; `127.0.0.1` for tests) |
| `--net-delay N` | input delay in VBlanks (default 3; the host's wins) |
| `--net-check-every N` | VBlanks between state checks (default 10; 1 = every VBlank; the host's wins) |
| `--net-wait S` | how long to wait for the other player at the start (default 120 s) |
| `--net-timeout S` | a running session ends when nothing came from the other player this long (default 10 s) |
| `--net-sim L,J,P[,D]` | tests: this side's datagrams sent L ms late plus up to J ms jitter, P % lost, D % sent twice |

To try it on one PC: `tools/native/net_check.sh` (section 3.2). On two PCs that reach each other (a LAN or a VPN
overlay): the same build, the same disc, the same memory card (`--saves <folder>` with a copy of the host's), then
`--net-host` on one and `--net-join <its address> --net-code <the code it printed>` on the other.

A session carries only the host's game-side settings that matter to both games (net_play.h `kSessionEnv`: the clocks,
the card's timing, units, the movie stand-ins, the music's on / off), each value checked by the joiner. The rest of
the game-side environment (paths, failure injection, exploration) is unset on both sides. A frame's wait has an
absolute deadline (`--net-timeout`, keepalives do not extend it), and closing the window ends it.

Code: [`tools/native/net_lockstep.h`](../tools/native/net_lockstep.h) (the wire format, input queue, transports and
session; no game code), [`tools/native/net_play.h`](../tools/native/net_play.h) (options, handshake, state hash),
the per-VBlank exchange in [`tools/native/native_play.cpp`](../tools/native/native_play.cpp). Unit tests:
`tests/test_net_lockstep.cpp` (in `make test`). The two-process check: `tools/native/net_check.sh`.

## 1. Why lockstep works here

The native game is deterministic. The same pad reports on the same VBlanks give the same game, bit for bit: the
golden recordings give the same RAM hashes and screenshots in every run, and replay files play back exactly. The few
things from outside that the game reads (the console clock, the memory card, a few PC settings) are fixed for a run
or recorded in a replay.

So two machines that start from the same boot, with the same settings and the same memory card, and give the game
the same pair of pad reports on every VBlank, play the same game. Nothing else needs to be sent: no positions, no
car states, no corrections. Each machine runs the whole game and draws it.

This is the classic lockstep scheme of fighting games and RTS games before rollback. It costs one input delay: a
report sampled on VBlank v is used on VBlank v + delay on both machines, so it has time to reach the other one.

## 2. The session

### 2.1 Roles and ports

- The **host** (`--net-host`) is player 1 (pad port 1). It listens on a UDP port (default 47330).
- The **joiner** (`--net-join <address>`) is player 2 (port 2). Its own window's pad (keyboard or first gamepad) is
  sent as port 2. Port 2 is plugged in from the start, as a second local controller would be.
- Both machines run the game from the boot: title, profile, MULTIPLAYER menu, car select, race. It is exactly the
  local split-screen game, with player 2's controller on another PC. Both see the split screen.

### 2.2 Handshake (before the boot)

1. The joiner sends `HELLO` (its identity, below) every 250 ms.
2. The host compares the identity with its own. If any field differs, it answers `REFUSE` listing the differences,
   and both stop with that message. Otherwise it answers `WELCOME`: its identity, a random session id and the
   session's settings.
3. The joiner checks the host's identity too, takes the settings, answers `READY` and starts its game.
4. The host starts half a round trip after `READY` arrives, so both boots begin at about the same moment. If `READY`
   is lost, the host repeats `WELCOME`, and the joiner answers again.

**Identity: what must be equal** (a difference refuses the session):

| Field | Why |
|---|---|
| `protocol` | the wire format |
| `version` | the port build (version and commit): the same native code |
| `program` | the game program's hash (SLUS-21050); the disc's data files are not compared yet (section 4.1) |
| `idle_skip`, `movie_skip`, `strict`, `explore_*` | options that change what the game runs |
| `mods` | the mod set's hash (a session runs without mods for now: `none`) |
| `card` | the memory card's contents as the game gets them (slot and a hash of the profile) |

**Settings: the host's, taken by the joiner** (so they cannot differ):

| Setting | Notes |
|---|---|
| `delay` | the input delay in VBlanks (default 3) |
| `check_every` | VBlanks between state checks (default 10) |
| `env.*` | the game-side environment a replay file pins (`replay_file.h kGameEnv`): the console clock, the card's insertion VBlank, the PC SETTINGS row, ... |
| `date_format` | the date format the game shows (it writes the dates into game memory) |
| `rumble` | whether the pads answer the game's rumble requests (the game sees the answers) |

The music is the game's own (EA Trax) in a session: the radio follows the custom music files, so a custom soundtrack
would need the same files on both PCs. "Now playing" from other music apps is off.

### 2.3 Every VBlank

At VBlank v, after the game's interrupt handlers and before the pad model reads the ports (the same point where
native_play has always set the pad):

1. This machine's own report is sampled as before (keys, gamepad, the PC SETTINGS page's neutral pad, the menu
   mouse's presses). It is queued for frame **v + delay** and sent.
2. On a check VBlank (`v % check_every == 0`) the state hash of VBlank v is taken (below) and sent with that record.
3. The VBlank waits until the other player's record for frame **v** is here. While it waits, the game is stalled:
   the machine that is ahead waits for the slower one, or for a late datagram. **A late input stalls the game; it
   never lets the two games run apart.**
4. Port 1 gets the host's record, port 2 the joiner's, on both machines. The movie skip and the replay recorder see
   them as they see local reports.

The first `delay` frames have no record: on both machines the ports keep their power-on reports, as they do before a
window's first pad sample.

### 2.4 Wire format

UDP datagrams, little endian ([`net_lockstep.h`](../tools/native/net_lockstep.h)):

```
0   "B3NL"
4   u8  protocol (1)
5   u8  type: 1 HELLO, 2 WELCOME, 3 READY, 4 REFUSE, 5 INPUT, 6 BYE
6   u16 payload length
8   u32 session id (0 in HELLO)
12  u32 FNV-1a 32 of bytes 0-11 and the payload
16  payload
```

`INPUT`: `u32 ack` (the sender has all of the receiver's frames below this), `u32 first frame`, `u8 count`, then per
frame: `u8 flags` (bit 0: a hash follows, bit 1: no report), the 32-byte pad report unless bit 1, the `u64` hash if
bit 0 (the sender's state at VBlank `frame - delay`). The other types carry `key=value` lines.

- **Loss and reordering:** every INPUT carries all frames the other side has not acknowledged yet (oldest first, at
  most 24, about 1 KB). A lost datagram costs nothing as long as a later one arrives. Datagrams that overtake each
  other do not matter: frames are stored by number.
- **Resends:** while frames are unacknowledged, the last packet goes out again every 8 ms. A packet with new frames is
  answered at once (its `ack`). A keepalive goes out at least every 200 ms.
- **Duplicates** are recognised by frame number. A frame that arrives again with a different report is a protocol
  error and ends the session (it can only be a broken peer).
- **Damage:** a datagram whose checksum, length or fields do not check out is dropped and counted. Datagrams from
  another address or session are ignored.
- **Bandwidth:** about 60 datagrams per second each way, 60-1000 bytes each (a few redundant frames on a good link):
  well under 50 KB/s.

### 2.5 Desync detection

Every `check_every` VBlanks, each side hashes its game state: guest RAM below MB 31, plus the scratchpad. (MB 31
holds the stack, which may differ harmlessly between hosts; the golden RAM hash makes the same cut.) Four interleaved
FNV-style lanes read the 31 MB at memory speed. The hash goes out with the input record of that VBlank, so it travels
reliably with the inputs, and each side compares the other's hash with its own for the same VBlank.

The hash at VBlank v is taken before VBlank v's inputs are given to the game, so it covers everything up to VBlank
v - 1. A mismatch is reported with the first differing check VBlank and the last equal one:

```
native_play: online: VBlank 20004: DESYNC: the game state at VBlank 20001 differs from the other player's
(ours c89470e5ff266cca, theirs a5562f04d8c42cca; the last equal check: VBlank 20000)
```

Both sides find it within `delay` VBlanks of the check, because the other side's hash rides on the record it needs
anyway. The session then stops (the policy for now): a desync means a bug (a source of nondeterminism or a setting
that slipped through), and a game that went on would only drift further apart.

### 2.6 Stalls, end and disconnect

- **Stalls:** a VBlank that has to wait counts as a stall. In real time the pacer catches up after short stalls,
  and re-anchors after long ones, as it does after a slow load. The window's focus hold is off in a session (the
  other player would wait).
- **Timing:** with an input delay of d VBlanks, the game runs without stalls as long as the one-way latency plus
  jitter stays under about d × 16.7 ms. The default 3 covers about 50 ms one way (a 100 ms round trip).
- **End:** when one side ends (the window closed, QUIT GAME, the VBlank limit), it stays until the other side has
  acknowledged all its frames (up to 5 s; the other side may still need them to reach the same end), then sends
  `BYE` with the reason. The other side runs on while the inputs it has last (so both reach the same end, as in
  the proof below: both stop at the VBlank limit), then ends with "the other player left".
- **Disconnect:** nothing from the other side for 10 s (`--net-timeout`) ends the session.

### 2.7 What a session turns off or fixes

Each of these would let the two games differ:

- **Mods:** sessions run with `--mods none` (a mod set's hash is in the identity, ready for matching sets later).
- **The tuning console** (F9 edits), `--tune`, `--mod-set`, `--developer-mods`: refused or off.
- **Typed text** (the on-screen keyboard's profile names): not sent yet, so the window's typing is dropped. The menu
  mouse's clicks become pad presses before sending, so they work.
- **`--keys2`, `--replay`, `--replay-pad`:** refused (port 2 is the other player). `--keys`, `--record-pad` and
  `--record-replay` work: the replay file of a session holds both ports, so a session can be played back offline
  (verified, section 3.2).
- **Live settings:** the date format and the music are latched for the session (above). Rumble's on / off is the
  host's. Each player's rumble motors go to their own pad.
- **Input options stay each player's own:** the accessibility boost toggle, key bindings, the car series on L1 / R1
  and the menu mouse change only this player's report before it is sent, so the other game gets the result.
- **Presentation stays local:** window size, graphics settings, the frame-rate panel, sound volume, key bindings,
  the PC SETTINGS page (the game sees a neutral pad from that player meanwhile), photo mode (only in the pause menu,
  which pauses both games).

## 3. What is verified

### 3.1 Unit tests (`make test`: `build/test_net_lockstep`)

The lockstep layer has no game code, so it is tested on its own, two sessions on one virtual clock:

- **Framing:** every field round-trips; every single flipped bit of a datagram is caught; truncated, padded, foreign
  and other-version datagrams are refused; the encoder refuses too many or non-consecutive frames.
- **Input queue:** frames out of order, duplicates, a changed frame (a conflict), frames already used.
- **Lockstep:** 2000 VBlanks over a clean link with a hash compared every VBlank; 3000 VBlanks over a link with
  30 ms latency, up to 25 ms jitter (datagrams overtake each other), 25 % loss and 10 % duplicates. Both sides use the
  same pair of inputs on every VBlank, each player's input exactly `delay` VBlanks after it was sampled, and both end
  in the same state. Both waited (thousands of stalled rounds) instead of guessing. Input delay 0 works too.
- **Desync:** one side corrupts the other player's input on VBlank 1234. Both sides report VBlank 1235 (checking every
  VBlank) or 1240 (every 10), with the last equal check before it, and both stop within the delay.
- **End:** a silent peer is declared lost after the timeout, never run past; a goodbye is seen at once; the side that
  ends first is "settled" only once the other has all its frames.
- **UDP:** one datagram over 127.0.0.1 between two sockets.

### 3.2 Two processes on one machine (`tools/native/net_check.sh`)

Two native_play runs, offscreen, connected over 127.0.0.1, play the **multiplayer** scenario of the golden checks:
the profile, the MULTIPLAYER pages (ROAD RAGE, TEAM CRUSH, DOUBLE IMPACT, PARTY CRASH setups, CHANGE NAMES), the
race options, both players' car select and the split-screen race, 34,000 VBlanks (9.5 minutes of game). The host
plays the scenario's port-1 keys, the joiner its port-2 keys as its own pad. Both runs must pass the scenario's own
checks (race_check: a second controller, one track load, split-screen race shots), and compare their RAM hashes
(all 32 MB, per MB, every 100 VBlanks) and screenshots. Results (2026-11-14, Linux, unpaced):

| Mode | Network | Delay | Result |
|---|---|---|---|
| clean | 127.0.0.1 | 3 | both PASS; 34,000 state checks (every VBlank), all equal; 340 RAM hash lines and 14 shots the same on both sides; stalls: 552 (0.66 s in all) and 228 (0.24 s) |
| bad | 5 ms late + up to 15 ms jitter, 10 % lost, 5 % twice, both ways | 3 | both PASS, all 34,000 checks equal, and **the same RAM hashes and shots as the clean pair**: the same game whatever the network did. About 6,000 datagrams lost each way; 6,049 / 6,746 stalls (29 / 30 s in all, the longest 41 ms) |
| zero | 127.0.0.1 | 0 | both PASS, all equal, and **the same RAM hashes and shots as the local split-screen run of the golden recording** (one PC, two controllers): an online session with no delay is the local game, bit for bit. Every VBlank waits for the other side (about 15,000 stalls, 5 s in all) |
| desync | 127.0.0.1; the joiner flips the host's Cross on VBlank 20000 | 3 | both stop with "DESYNC: the game state at VBlank 20001 differs ... the last equal check: VBlank 20000": the joiner at VBlank 20001, the host at 20004 (within the delay) |
| replay | 127.0.0.1, the host recording the session (`--record-replay`) to VBlank 31,500 (into the race) | 3 | the session's replay file (both ports, 63 pad ops, 52 checkpoints) **played alone matches all 52 checkpoints**: a session is an ordinary replay |
| paced | 40 ms late + up to 10 ms jitter, 2 % lost, both ways; real time (59.94 Hz), 1,200 VBlanks from the boot | 3 | all equal; the latency is about the delay's 50 ms, so the joiner waited for most VBlanks (1,060 stalls, 16.7 s of 20): the game slowed to about 50 VBlanks/s |
| paced | the same | 6 | all equal; 93 / 98 stalls (0.85 s in all, the longest 33 ms): full speed apart from short waits |

The state hash costs about 2.7 ms for the 31 MB. Checking every VBlank (the proof runs) took the unpaced pair from
about 290 to about 160-280 VBlanks per second (two games on one PC, both waiting for the slower). The default, every
10 VBlanks, costs about 0.3 ms per VBlank on average, well inside a 16.7 ms frame.

Run them with `tools/native/net_check.sh` (`MODES="clean bad desync"` by default; `zero`, `replay` and `paced` on
request, `GOLDEN=<golden recording>/multiplayer` for zero's comparison with the local game).

The golden recording (20 scenarios, 140 checks) is unchanged with the online code built in and not used. The Windows
build (mingw-w64, Winsock) compiles, links and starts; a session between Windows and another system has not been run
yet.

## 4. What is left

### 4.1 For a first real two-PC test

The prototype is complete for two PCs that can reach each other directly (a LAN, or a VPN overlay that gives both a
private address): `--net-host` on one, `--net-join <its address>` on the other, the same build, disc and card.

- **The same memory card on both.** The card's hash is in the identity, so today the joiner needs a copy of the
  host's profile (`--saves <folder>`). Next: the host sends its card in the handshake (the profile is a few KB, as a
  replay file carries it) and the joiner plays on a throwaway copy, as replays do. Saves made in a session would then
  go to the host's card only.
- **A way in from the launcher and the game's menus:** a "Host" / "Join" page in the launcher (address, port, input
  delay), and the session's state in the window (waiting, connected, the round trip, stalls, a desync). Today it is
  the console output only. The ONLINE menu itself could later lead there instead of the no-adapter message.
- **A measured default delay:** take the round trip during the handshake and the front end, and choose the delay
  from it (`ceil(one way / 16.7 ms) + 1`). Changing the delay inside a session needs both sides to switch on the same
  frame (a "delay d from frame F" message, F far enough ahead).
- **Time sync:** the side that is ahead stalls and the other does not, so over a long session the stalls fall on
  one side. GGPO-style frame-advantage balancing (the side ahead sleeps a fraction of a frame now and then) spreads
  them evenly and keeps both at the same VBlank.
- **Typed text** (profile names on the on-screen keyboard) in the input records: a few bytes on the frames that have
  them.
- **Per-player view:** each player sees the split screen. A full-screen view of their own car is a renderer choice
  only (the game still runs both cars); the split layout code is where it would go.
- **Windows' clock and pacing:** a two-PC test between Windows and Linux or macOS. The replays already play back
  across hosts, so the game itself is the same; this checks the pacing and stalls with real networks.
- **A desync report:** on a desync, both sides log their per-MB RAM hashes of the next check, so the region that
  differs can be found from two logs (the golden RAM hash format), and the session's replay file from each side.
- **The disc's data files:** only the game program is compared. A cheap fingerprint of the rest (file names and
  sizes, plus a hash of the track and car files) would catch a different or modified disc before the boot.
- **Mods:** allow matching mod sets (the hash is already in the identity); mod settings changed in a session would
  have to travel with the inputs, as the replay file records them.

### 4.2 The internet part (not started: options)

Lockstep needs a datagram path between the two PCs. Home routers (NAT) usually block a direct connection to a host
that has not sent anything first. The options, cheapest first:

1. **Direct, by hand:** the host forwards the UDP port on its router (or uses UPnP / NAT-PMP / PCP to open it), and
   the joiner uses the host's public address. Works today, but needs router access and exposes a port.
2. **A VPN overlay** (Tailscale, ZeroTier, a WireGuard tunnel): both PCs get private addresses that reach each other.
   Works today with no code; the overlay does its own NAT traversal (and relays when it must).
3. **UDP hole punching with a small rendezvous server:** both players connect out to the server with a session code;
   the server tells each the other's public address and port; both send at once, and most NATs then let the
   datagrams through. The server carries only a few hundred bytes per session. Fails for symmetric NATs (some mobile
   and corporate networks); IPv6 without NAT avoids the problem (the transport is IPv4 only for now).
4. **A relay** (TURN-style) for the cases hole punching cannot do: the server forwards every datagram. About 60
   datagrams per second each way, under 50 KB/s: cheap, but it adds the detour's latency, and someone has to run it.
5. **A platform's networking** (for example Steam's or Epic's peer-to-peer services, which do 3 and 4 with their own
   servers and a friends list): least work, but ties the port to a store and its terms.

Whichever is chosen, an internet session also needs:

- **A lobby or session codes** (who plays whom), on the rendezvous server.
- **Authentication:** today's checksum catches damage, not forgery. A session key from the handshake (or DTLS) and a
  MAC on every datagram stop a third party from injecting inputs.
- **No amplification:** the host's WELCOME is larger than a HELLO. It should answer only after a cookie round trip,
  or only to the rendezvous server's introduced peer.
- **Rollback (later, if ever):** lockstep's input delay is felt above about 100 ms round trip. Rollback (predict the
  other player's input, rewind and replay when it arrives) needs saving and restoring the whole machine state (guest
  RAM, the IOP, sound, VU and DMA state, the renderer's feed) every frame, and re-running several frames per frame.
  The game runs at about 300 VBlanks per second unpaced, so a few frames of rollback might fit, but the port has no
  save states today. Lockstep with a measured delay comes first.
