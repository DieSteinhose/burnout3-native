# Burnout 3 button prompt icons: design spec

One family, one generator (`gen_glyphs.py`), no outside art. The style is taken from the game's own
front end: dark navy panels with a light-blue frame and square corners, white heavy condensed italic
lettering, and the steel-blue gradient of the screen titles.

## 1. Construction

Every icon is a **body** (navy fill, frame) with a **glyph** (letter, word or symbol) on it.

| Part | Rule |
|---|---|
| Height | Every body is exactly H px tall: 16, 21, 28, 34 or 46. No scaling: each size is built from its own row of the table below. |
| Stroke S | One weight for frames, letter stems and symbols. |
| Frame | S thick, outer edge on the pixel box, mitred. Colour `#74aae6` (the face buttons' rings too). |
| Fill | Vertical gradient `#17233f` to `#0b111f` (the panel navy). |
| Glyph colour | White `#ffffff`; the face buttons' symbols and letters in their button's colour (below). |
| Inverted style | Fill `#eef6fc` to `#8fb6d6` (title steel), glyph `#0b111f`. Used for sticks and for the lit part of a d-pad, arrow cluster or mouse. Nothing else. |
| Slant | Letters only: 1 px sideways per 5 px of height (11.3 degrees), sheared about mid-height. Bodies and geometric symbols stay upright, like the game's panels. |
| Shadow | None in the icon. The game should draw the same drop shadow it gives the words (the mock uses 2 px down-right, black 85%). |

### Size table (pixels)

| H | S | letter bar | cap height c | letter width w | letter gap | square symbol | shoulder radius | d-pad arm | mouse width |
|---|---|---|---|---|---|---|---|---|---|
| 16 | 2 | 1.5 | 8 | 6 | 2 | 6 | 7 | 6 | 12 |
| 21 | 2 | 2 | 11 | 7 | 2 | 9 | 9 | 7 | 14 |
| 28 | 3 | 3 | 14 | 9 | 2 | 14 | 12 | 10 | 19 |
| 34 | 4 | 4 | 18 | 12 | 3 | 16 | 15 | 12 | 24 |
| 46 | 5 | 5 | 24 | 15 | 4 | 22 | 20 | 16 | 31 |

At 16 px the horizontal bars of letters are 1.5 px (stems stay 2 px) so that B, E, S, 3, 8 keep open
counters at an 8 px cap height. Each bar's outer edge is on a pixel row.

## 2. Body shapes (corner treatment)

| Shape | Corners | Used for |
|---|---|---|
| Key | square, radius 0 | every keyboard key |
| Bumper | outer top corner rounded (shoulder radius), rest square | L1 R1, LB RB, L R |
| Trigger | both top corners rounded | L2 R2, LT RT, ZL ZR |
| Round | radius H/2 (a circle at W = H, a pill when wider) | face buttons, sticks, View, Menu, + and - (circles); Start, Select (pills) |
| D-pad | four separate arm outlines round an empty middle (today's, redrawn) | d-pad |

## 3. The width rule (one rule for everything)

`W = max(H, content width + (H - c))`: the content keeps the same margin, (H - c) / 2, on all four
sides. A round body holding more than one letter adds 2 S at each end. A single letter always gives a
square key or a circle.

## 4. Letterforms

Drawn here as vector skeletons (no font): monoline, weight S, condensed, capitals only.

- **Size:** every letter and digit is clipped to the same box, c tall, so cap height and baseline are
  identical; stems are S wide in every letter.
- **Widths:** normal letters and all digits w; round letters C D G O Q w + 1 (w + 2 at 46), which also
  tells O from zero; M and W 1.3 w; I one stem; the digit 1 narrower.
- **Joins:** every stroke end that meets another stroke or the box edge is square-capped out to the
  full corner, so joins are closed; only free terminals (C, S, G, J, 2, 3, 5) are cut flush. The 4 is
  the open-top form.
- **Spacing:** measured, not hand-set. For each pair the generator reads the two facing ink edges row
  by row; the box distance is the letter gap minus 0.6 of the mean open space (each row capped at
  1.5 gaps), in whole pixels, and the ink of two letters is never closer than the letter gap.
- **Centring:** a label is centred on its box, then nudged a quarter of the way towards its open side
  (L, F, P move right, J and 1 move left), in whole pixels.
- Each letter is slanted after clipping. Horizontal bars sit on whole pixel rows.

## 5. Symbols

Symbol size is the cap height: every symbol fits the c x c box in the middle of the body.

- PlayStation face buttons (2026-12-17: kept as the game's prompt bars show them today, redrawn as
  clean vectors, no restyle): a thin ring (0.066 H) with nothing inside it, a thin symbol (0.055 H) in its colour --
  cross `#a9b4f0` (0.48 of the ring across), circle `#f17384` (0.5), square `#f7a2f8` (0.5), triangle `#5fb2b6`
  (0.6 wide, 0.5 high, centroid on the centre). The ring is today's blue `#5796bd` (the bars' text blue) in the whole
  icons `ps_<k>`; `ps_ring` (white) and `ps_<k>_sym` (the symbol alone) are the same apart, for the game, which tints
  the ring with the menu's text colour. PS5 uses the same four.
- Xbox face buttons (a blue ring and a coloured symbol): the ring in the frame's blue, the letter A `#73cc47`, B `#ed4d40`, X `#4d94f7`,
  Y `#facc33`. These four
  letters are NOT the italic family: they are upright, geometric, with round stroke ends and joins
  (drawn here, no font), weight S (1.5 px at 16), cap height c; the B sits 1 px right of its box
  centre (optical). View is two stacked rectangles, Menu
  is three bars of weight S.
- Switch: white italic family letters, standard frame; + and - are bars of weight S.
- Sticks (L3 R3, LS RS, Switch L R): always a circle the size of a face button, inverted body. A
  two-letter label uses a smaller letter set so it fits: cap 8 / 10 / 11 / 14 / 18, width
  5 / 7 / 7 / 9 / 12, stroke 2 / 2.5 / 2 / 3 / 4 (bars 1.5 / 2 at 16 / 21), letter gap 1 / 1 / 2 / 2 / 3. At 16 and 21
  the inverted fill runs from `#eef6fc` to `#d3e4f2` / `#c4dbee` (flatter and lighter) so the dark label keeps its
  contrast at 12-21 px on screen (2026-12-18: R3 on the PC SETTINGS footer at 640 x 448).
- D-pad (2026-12-17: today's, redrawn; every pad): four separate arm outlines round an empty middle --
  each 0.86 of its cell wide, its outer end's corners rounded (0.22 of an arm's length), its inner end a 90 degree
  point 0.04 of the arm short of the middle, outline 0.09 of the arm, today's blue; a lit arm filled in the inverted
  colour (`dpad[_up|_down|_left|_right]`, the whole pad, for the port's own screens). `dpad_arm` is one arm, white,
  its inner end at the top, 0.875 as wide as long (the game's arm piece on screen): the game draws its own arms with it,
  in its places and tint.
- Keyboard keys (2026-12-17: the set's keys and labels with today's rounded outline; 2026-12-20: as heavy
  as START and R1): a rounded outline S thick (the set's frame weight at that height), corner radius 0.17 H, in today's
  blue `#5796bd`, round a 45 % black shade; the labels in the italic letterforms at the set's weights (S stems, Sh
  bars). `KEY_WEIGHT=thin` makes 2026-12-17's thin keys (0.076 H outline, labels at its weight) for comparison.
- Arrow keys (today's layout, larger; 2026-12-20, option C): four separate keys, Up above Down, Left / Down /
  Right in one row; the cluster is 1.6 times the icons' height (ARROW_SCALE; its own design height, `round(1.6 H)`: the
  programs ask for that height, prompts.h kArrowClusterScale, and centre it on its row), two keys and a gap fill it, the
  gaps 0.06 of a key (ARROW_GAP); the keys' outline is the one of the other keys at H (S; 1.5 px where a key is under 9
  px); a white arrow head in each; the lit key inverted.
- Mouse: upright rounded body, split at half height; divider lines of weight S. The wheel is part
  of the split line between the buttons: the line swells into a small rounded pill (S plus 1 px each
  side, 2 px at 46). The lit button or the wheel is inverted.
- Backspace: a long left arrow (shaft S thick) on a wide key. Other named keys are words:
  ESC ENTER TAB SPACE SHIFT CTRL ALT PGUP PGDN.

## 6. Colours on backgrounds

Checked on the bar colour `#141920` and on mid-grey `#808080`. The navy fill makes every icon
self-contained, so it reads on both.

## 7. Files

In the repository (`tools/glyphs/gen_glyphs.py` writes them here; `SHEETS=1` also writes the review sheets below, which
are not kept):

- `png/<H>/<name>.png`: every icon at each of the five heights (`svg/<H>/<name>.svg`, their drawings, are written
  beside them but not kept: the generator makes them again), and `png/64`, `png/92`,
  `png/138`: the 46 px drawing rasterised taller for large windows (the game picks the nearest height at or above the
  size it draws at and filters it down to that size, on whole pixels).
- `tools/glyphs/pack_glyphs.py` packs the PNGs into `src/b3replay/glyphset_data.h`, which the programs build in.

The review sheets (`SHEETS=1`):
- `sheets/sheet_<H>_navy.png`, `sheets/sheet_<H>_grey.png`: all icons side by side (the real PNGs).
  `_x3` copies at 16 and 21 are pixel zooms.
- `sheets/letters_<H>_x4.png`, `sheets/labels_<H>_x4.png` (21, 28, 34): letter keys and every
  multi-letter label, x4 pixel zoom.
- `sheets/mock_bars_1080p.png`: three prompt bars at 1920 wide with 34 px icons; the words are
  Ubuntu Sans Condensed ExtraBold Italic as a stand-in for the game's lettering.

Names: `ps_*`, `xb_*`, `sw_*`, `dpad[_up|_down|_left|_right]`, `key_<a-z|0-9|name>`,
`key_arrows[_up|_down|_left|_right]`, `mouse_left|right|wheel`.

Added for the game's prompts (same rules, same letterforms): `key_f1` .. `key_f12`, `key_home`, `key_end`, `key_ins`,
`key_del`, `key_caps` (key bodies as the other named keys), `key_up|down|left|right` (one arrow key: a key body with
the cluster's arrow head), `ps_options`, `ps_create` (the PS4 / PS5 pad's pills, as START / SELECT).

## 8. Known compromises

- The arrow cluster is H - 1 px tall at 21, 28 and 46 (two equal cells plus three walls cannot add up
  to H there); it sits on the bottom edge.
- At 21, 28 and 46 the stroke and the height have different parity, so centred symbols in round
  buttons (+, -, Menu) sit half a pixel up-left rather than being blurred.
- At 16 px the PlayStation triangle has almost no hole.
