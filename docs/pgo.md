# Profile-guided and link-time optimised builds (release packages)

The release packages' `native_play` is built with link-time optimisation (`LTO=1`) and profile-guided optimisation
(`PGO`). Development builds use neither. Both change only how the compiler arranges the same code: the behaviour golden
(`tools/golden/`) stays byte-identical, RAM and trace included. That is the check that a build is still the game.

Measured on a quiet machine (2026-12-22: the game thread's processor time and its frame-step p50 / p90 in the crash
and race scenarios, three rounds of each, the builds interleaved; see "Measuring a change's cost" below), against the
plain build: on Linux, LTO alone within noise (-1 to +2 %), PGO 8-11 %, both together 13-16 % -- clearly above PGO
alone, in the middle values and in p90 alike; on Windows (PGO only, trained on Windows) 7-10 %. The Mac (clang's
ThinLTO and PGO) was not measured here, and the Linux figures do not carry over to another compiler.

## The profile

PGO needs a profile: counts of what the code does when the game plays. It is made by running an instrumented build
through fixed training scenarios: the Crash event's gameplay, a race's gameplay and the car select menus
(`tools/native/race_check.sh`'s own scripts, offscreen, the release defaults). The scenarios replay scripted input,
so the profile is the same from run to run except for small differences from thread timing, which only move
optimisation decisions.

The profile is made from the game's own data, so it is kept outside git, like the golden. It belongs to one compiler
and one build folder: GCC writes one `.gcda` file per object, named after the object's path, and clang writes
`.profraw` files that are merged into `b3.profdata`. Make a new one when the compiler or the code changes; a stale
profile only optimises less (functions it no longer matches are built as without one).

## Linux (GCC)

    make -j8 LTO=1 PGO_DIR=<profile folder> NATIVE_FROM=bundle pgo-train   # instrumented build + the training runs
    make -j8 LTO=1 PGO_DIR=<profile folder> NATIVE_FROM=bundle pgo-use     # native_play built from the profile

`pgo-train` needs `B3_GAME_DIR` and `SAVES` as race_check does. Both steps must use the same `BUILD`, `LTO` and
`PGO_DIR`. The objects of each mode live in their own folder (`gen_native_ps2-lto-pgo-bundle`); switching between
`PGO=gen` and `PGO=use` rebuilds them. `tools/release/package_linux.sh` takes `PGO_DIR=<profile folder>` and builds the
package with `LTO=1 PGO=use`.

## Windows (MinGW, built from WSL)

Windows ships with PGO and without LTO (see Acceptance). Measured on Windows against the plain build (2026-12-22, a
quiet machine, the same method as above): crash 7 % less game-thread processor time (p90 9 %), race 10 % (p90 10 %),
the cross-build check passing.

`tools/native/build_win.sh` takes `PGO=gen|use` with `PGO_DIR=<Windows profile folder>` (and `LTO=1`, not used for
the package while it fails the cross-build check). The instrumented
`native_play.exe` is trained on Windows itself: `tools/native/pgo_train.sh` runs it through race_check's Windows path
(WSL interop, the output on a Windows drive), and the `.gcda` files land in `PGO_DIR`. The `use` build must go into
the same output folder as the `gen` build, because the profile names its objects. `tools/release/package_win.sh` takes `PGO_DIR=<C:/... profile
folder>` (`PGO_TRAIN=1` to make it on this PC first; `NO_PGO=1`: none).

## Acceptance: every platform's flags pass the cross-build check

A package's optimisation flags are accepted on a platform only after `tools/golden/cross_build.sh <native_play>
<out> <reference recording>` passes with that build (six scenarios' behaviour against the Linux reference). The
compilers differ per platform and so do their optimisations, so a flag that is exact on Linux has to be shown exact
on each of the others too. This is not a formality. MinGW's GCC 16 with LTO changed the camera state of every race
from its first frame (`behaviour: <scenario> state: FAIL first differing tick s1 t9793: camera`), while the plain
Windows build and GCC 15's LTO on Linux matched the reference. Windows therefore builds without `LTO=1` until that
is understood.

## macOS (clang)

The Mac package is built on the Mac. `PGO_TRAIN=1 B3_GAME_DIR=<disc folder> SAVES=<a copy of the test card>
tools/release/package_mac.sh` builds the instrumented game as the package is built, plays the three training sessions
offscreen, keeps the merged profile as `<build>/pgo/b3.profdata`, and then builds the package with ThinLTO and that
profile. Later packages can reuse it with `PGO_DIR=<the folder holding b3.profdata>` until the code or Xcode changes.
clang's profile is one file and does not name object paths, so it can be kept and sent back as it is.

## Measuring a change's cost

Wall time (the VBlanks/s lines, the sampler's step times) moves 10-20 % with the machine's load, so a change of a few
percent needs a measure the load does not move. Three switches for development runs:

- `B3_INSN_COUNT=<from>-<to>` (Linux; a check run only: `--strict`, as race_check's `STRICT=1`): the user-mode instructions the game thread retires from VBlank `<from>` to
  `<to>`, by the processor's counter (`perf_event_open`, allowed at the default `perf_event_paranoid` of 2; it works
  in WSL2). Printed at `<to>` as `native_play: insn count: VBlank A-B: N user-mode instructions on the game thread`. Two
  runs of one setting agree within about 0.1 %, so a 0.5 % cost shows. Pick a window inside the race (e.g. `race`
  20000-23000, `crash` 20500-26500) and compare settings of one build, or two builds of one tree:

      B3_INSN_COUNT=20000-23000 SCENARIO=race STRICT=1 tools/native/race_check.sh build/native_play build/rc_a
      grep 'insn count' build/rc_a/native_play.log

  Instructions are not time: cache misses and waits do not show, so confirm a decision with timed runs on a quiet
  machine.
- `B3_VU0_TIME=1`: the wall time inside each VU0 program's launches (by image and entry) and the game thread's CPU
  time, printed at the end.
- `B3_TIME_FUNCS=<hex>[,<hex>...]`: the wall time of up to six guest functions' outermost calls, printed at the end.
