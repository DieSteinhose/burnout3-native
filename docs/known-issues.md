# Known issues

Problems we know about in the current build. If you hit one anyway, a bug report still helps: press **F10** in the
game (or **Bug report...** on the launcher's Play page) right after it happens and attach the zip to a
[GitHub issue](https://github.com/u0rhs/burnout3-native/issues/new/choose). Your user name is taken out of the folder paths in the zip, and it holds no
game data.

## Gameplay and stability

- Very rare crashes or hangs are still possible. A bug report made right after one is the most useful thing you can
  send: it includes a recording of your controls that replays the session exactly.
- Race with 6 or 7 rivals (SELECT OPTIONS' RIVALS above 5): the 6th and 7th rival drive the same cars as two of the
  others, in another paint (and drive like them), and start behind the grid (or ahead of it where a wall is behind).
  Single Event Race only.

## Controls

- Every key and button of the game and of the port's shortcuts can be changed (PLAYING.md, section 5). What stays
  fixed: Escape cancels a rebind, so no control can be moved to it; Alt+Enter also switches fullscreen; the mouse in
  photo mode looks and zooms; the launcher's menus use the arrow keys, Enter, Escape and Tab (and the D-pad, A and B),
  so that the page that changes the controls can always be reached; and the tuning overlay's own navigation keys (a
  tool for mod makers) are fixed, only the key that opens it can be changed.
- Windows: TRIGGER RUMBLE changes how the game reads controllers (turning it on or off opens them again at once; two
  identical pads may swap players then). If a controller behaves differently with it on (a pad not seen, one on the
  Xbox Wireless Adapter switching off, the Guide button, two identical pads), turn it off and tell us.

## Presentation

- The orbit camera (the right stick in a race) stops short of the walls, pillars and signs it can see, but not of the
  game's invisible collision walls: beside a low barrier it can stand behind the barrier and look over it. Seen from the
  side, the game's tyre smoke and dust look thin: they are flat sprites turned to the game's own camera (photo mode
  shows the same).
- DRIVER LABELS show the names the game gives its rivals; on the US disc they are DRIVER1 to DRIVER5.
- Traffic far ahead is drawn out to about 500 m (TRAFFIC DISTANCE Far, the default) and fades in at the far end; a car
  the game starts closer by fades in over a short moment instead of popping in. Tell us if any still pop in.
- An old graphics driver can draw the cars see-through or parts of the picture wrongly (one from early 2022 did, with
  ANTI-ALIASING on). The launcher's Play page says when your driver is old and opens the maker's page: update it.
- EIGHT COLOURS is drawn only: in an online race the others see your car in the game's own paint (6 at most).
- In Japanese, the SAFE MODE notice at the start is in English: it shows before the game has loaded the font the port
  draws Japanese with.
- PCSX2 texture mods: PCSX2's "region" files (a name with a part such as `-r1a2b3c4-`) aren't read yet.
- Replays and discs: a replay recorded from the US or Korean disc doesn't play from a European disc, nor the other way
  round (the European release tuned the cars' crash damage); the game says so. One recorded from the Japanese disc
  plays from the Japanese disc.

## Performance

- On slower PCs a race can fall behind real time, and the sound then stutters. FRAME RATE LIMIT: Auto (the default)
  holds the frame rate to 60 on a processor with 4 threads or fewer, and on any PC the frame rate is held to 60 while
  the game is behind (on a high-refresh screen, the nearest rate that divides its refresh: 72 on 144 Hz, 55 on 165 Hz; a lower FRAME RATE LIMIT of your own is kept). If it still falls behind, lower the settings (the **Low** preset, no MSAA) or start in safe mode from the launcher.
- **TRAFFIC: Bumper to bumper** uses about 4 GB of memory in a race (Extreme about 3 GB). On a PC with 8 GB, close other
  big programs first or choose a lower amount of traffic.

## Platforms

- **Linux**: tested on one desktop so far; reports from other distributions and the Steam Deck are very welcome.
- **macOS (Apple Silicon)**: the app is not signed by a registered Apple developer, so the first start needs **Open
  Anyway** in System Settings > Privacy & Security (the README's Get started section shows how).

## Online

- **Online: strict routers.** Some networks share one internet address in a way that can't be reached from outside
  (phone hotspots, some workplaces and some internet providers). If both your network and the host's are like that, or
  one is and the other only lets in replies, JOIN WITH CODE can't reach the game (some router pairings can't connect).
  Ask the other player to host, or forward UDP 47100-47101 on one side. Once players are in a game, the host passes on
  the traffic of any two who can't reach each other directly.
- **Online: finding games.** ALL and QUICK MATCH find games across the internet through the port's games list and the
  public DHT, which can take a few seconds; a game made a moment ago may not be listed yet. NEARBY finds games on your own network at once.
- **Online and IPv6.** Two players who both have IPv6 connect over it (the game prefers it: there's no router mapping in
  the way). A join code carries an IPv4 address, so JOIN WITH CODE needs IPv4.
- **Online: TWO-PLAYER MODES.** If one player's game stops answering or the connection drops, the other game holds for
  up to 30 seconds before the session ends; after a few seconds it says it is waiting, and you can leave with Back (Esc)
  instead. A game that keeps the other waiting for long stretches again and again ends the session too. Each player
  hears both players' sounds, as on a shared screen.
- **Online: not in it yet:** voice chat and online leaderboards. YOUR ONLINE RACES shows your own races.

## Not in the game yet

- More than three profiles per save, and new events or crash junctions (from mods too).
