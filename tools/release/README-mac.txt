Burnout 3: Takedown -- native PC port
Version: @VERSION@ (Mac)


WHAT THIS IS

Burnout 3: Takedown (PlayStation 2) running natively on the Mac: the game's own code rebuilt for the Mac, not an
emulator. It contains no game data. You need your own copy of the game on PS2, as a disc image (.iso, .bin or .chd) or
as the disc's files in a folder, from one of these releases:

    North America  SLUS-21050
    Europe         SLES-52584 (English, Spanish, Dutch, Swedish) or SLES-52585 (French, German, Italian)
    Japan          SLPM-65719
    Korea          SLKA-25206 (in English)

Other releases and the prototype discs do not run as the game: the launcher checks the program on your disc and says
when it is not one of these.


WHAT YOU NEED

- A Mac with Apple Silicon (M1 or later), macOS @MACOS_MIN@ or newer. Intel Macs are not supported.

Everything else the port needs is inside the app (SDL @SDL_VERSION@ included); it installs nothing else and needs no
Homebrew.


HOW TO START

1. Open the .dmg and drag "Burnout 3 Native" onto the Applications folder beside it. Then eject the disk image.
2. The first start. The app is not notarized by Apple, so macOS blocks it the first time:
   - macOS 15 (Sequoia) and newer: open the app once from Applications. macOS says it cannot check it: click Done.
     Then open System Settings > Privacy & Security, scroll down to '"Burnout 3 Native.app" was blocked ...' and
     click Open Anyway, then confirm.
   - macOS 14 and earlier: the same works, or Control-click the app > Open > Open.
   - Or, on any version, once in Terminal:
         xattr -dr com.apple.quarantine "/Applications/Burnout 3 Native.app"
   After that it opens with a normal double-click. Each new version needs this once again.
3. The launcher opens. On the Game Data page, choose your disc image or the folder with the disc's files. It
   remembers it.
4. On the Play page, START GAME.

If the game does not start or stops, the Play page says so the next time; START IN SAFE MODE starts with low settings
without changing your own. To update, drag the new version onto Applications and replace the old one: your saves and
settings stay. On a Mac keyboard hold fn with the F keys (fn+F10 for a bug report) unless they are set as standard
function keys.


WHAT GOES OVER THE INTERNET, AND TO WHOM

- The update check: each time the launcher starts (unless it checked in the last five minutes), it asks GitHub for the
  newest release of the port. Only that request is sent; GitHub sees your IP address. Nothing is downloaded until you
  choose to install an update. Turn it off with Settings > Launcher > CHECK FOR UPDATES.
- GET MODS: when you open that page, the launcher reads the port's list of mods from its GitHub repository (its
  "Online list" button turns that off: the list that came with this version is used instead). A mod is downloaded,
  from GitHub, only when you choose Install.
- HD Textures: "Download and install" downloads the HD texture pack from GitHub, only when you choose it.
- Online play, only after you choose ONLINE: your game talks directly to the other players' PCs, which see your player
  name and number, your public key and your internet (IP) address. To find games and friends it also uses the public
  BitTorrent DHT and the port's games list (hosted by Cloudflare, no logs of its own), and public STUN servers
  (Google's, Cloudflare's) for your internet address; it asks your router for that address too and, while you host, to
  open the game's ports (ROUTER PORT Off in ONLINE's Options: neither). An Anyone game (QUICK MATCH's too) is listed
  publicly while it waits for players, with its address, your player name, number and public key, its seats and a
  fingerprint of its mods; a Friends only game never is. Your friend list stays on your Mac.
- Nothing else. The game sends nothing while you play offline, and a bug report is a file on your Mac that you send
  yourself if you want to.


WHERE YOUR FILES ARE

Settings, saves, logs and screenshots are in your user data folder, never in the game's folder:

    ~/Library/Application Support/b3port/native/

The launcher's Saves page opens it. Your disc image or disc folder is only read, never changed.


REPORTING A BUG

Press F10 in the game, or Bug report... on the launcher's Play page. You get one bug-report-<date-time>.zip on your
Desktop (or in Documents): the logs and a recording of your controls that replays the session, your settings, the
version and a short system description. It holds no game data and no save (unless you choose to include it), and your
user name is taken out of the folder paths in it. Nothing is sent by itself: attach the zip to an issue on the port's
GitHub page (github.com/u0rhs/burnout3-native) with a note of what happened.


MORE

The player guide (docs/PLAYING.md on the port's GitHub page) covers everything else: controls and remapping, the
settings, saves and save import, mods, online play and troubleshooting. KNOWN-ISSUES.txt lists what is not right yet.
Third-party software: the LICENSES folder.