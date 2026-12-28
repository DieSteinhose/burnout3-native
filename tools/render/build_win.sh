#!/bin/bash
# Builds b3view.exe, b3replay.exe (also the live renderer: b3replay --live, §13), b3assetdump.exe and b3modtool.exe (the mod
# kit's asset tool, docs/modding/b3modtool.md) for Windows (docs/native-renderer.md §10) with the verified MSYS2 toolchain
# (tools/toolchain/toolchain.sha256) through cmd.exe, against SDL3 3.4.2 from the MSYS2 package
# mingw-w64-x86_64-sdl3-3.4.2-1 (unpacked into ../ext/sdl3-3.4.2-mingw64; hash in tools/render/README.md).
# Output: $WIN/b3view/{b3view.exe,b3replay.exe,b3assetdump.exe,b3modtool.exe,SDL3.dll,b3render.dll (the in-process renderer, §23),
# Burnout3Launcher.exe (the setup program beside the game, src/b3launcher; remaster-features §8)} (Windows side, outside
# the repo). Builds only; runs nothing. tools/native/build_win.sh RENDER=1 builds them into native_play.exe's folder.
#   tools/render/build_win.sh
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
PORT=$(cd "$HERE/../.." && pwd)
. "$PORT/tools/local_env.sh"; b3_local_env "$PORT"   # the machine's paths (local.env)
. "$PORT/tools/toolchain/wincc.sh"   # 1.3.1: staging by content, ccache (CCACHE=0: none)
WIN=${WIN:-$PORT/build-win}   # local.env: where the Windows toolchain (toolchain/mingw64) and outputs live
TC=$WIN/toolchain/mingw64
SDL=${SDL3_MINGW:-$(dirname "$PORT")/ext/sdl3-3.4.2-mingw64/mingw64}
OUT=${OUT:-$WIN/b3view}   # OUT=<dir>: another output folder (a worktree build must not replace the main b3view.exe)
ST=$OUT/stage

(cd "$TC" && sha256sum --quiet -c "$PORT/tools/toolchain/toolchain.sha256") || { echo "toolchain does not match toolchain.sha256" >&2; exit 1; }
echo "12a874d28420f436d6bb43edc69ce579b4d4c85ec5a239e5f1e8fe49fe5f615d  ${MSYS2_PKGS:-$(dirname "$PORT")/ext/msys2-pkgs}/mingw-w64-x86_64-sdl3-3.4.2-1-any.pkg.tar.zst" \
  | sha256sum --quiet -c || { echo "SDL3 MSYS2 package hash mismatch" >&2; exit 1; }
# winlink: the programs' sources from the Makefile (make print-win-lists: one "<program>:<sources>" line each), staged,
# compiled and linked as listed: a file added to a program's list there is built here too (were: globs and lists by hand)
lists=$(make -s --no-print-directory -C "$PORT" print-win-lists) || { echo "make print-win-lists failed" >&2; exit 1; }
# winlibs: and each program's link libraries ("<program>-libs:<libraries>", the Makefile's WIN_*_LIBS beside its list)
declare -A SRCS LIBS
while IFS=: read -r k v; do
  case "$k" in '') ;; *-libs) LIBS[${k%-libs}]=$v ;; *) SRCS[$k]=$v ;; esac
done <<< "$lists"
for k in b3view b3replay b3render launcher modtool gameview asset asset_rt; do
  [ -n "${SRCS[$k]:-}" ] || { echo "make print-win-lists: no '$k' list" >&2; exit 1; }
done
for k in b3view b3replay b3render assetdump modtool gameview_replay launcher; do   # (a program may need none: present, empty)
  [ -v "LIBS[$k]" ] || { echo "make print-win-lists: no '$k-libs' line" >&2; exit 1; }
done
obj_of() {   # a source's object name: its bare name, with its folder's where two folders have the same names
  local d=${1%/*} b=${1##*/}; b=${b%.*}
  case "$d" in src/b3replay|src/b3settings|src/b3launcher|src/b3report|src/b3mod|src/b3modtool) b=${d#src/}_$b ;; esac   # b3replay's main.cpp beside b3view's
  printf '%s\n' "$b"
}
UNITS=$(for k in b3view b3replay b3render launcher modtool asset; do printf '%s\n' ${SRCS[$k]}; done | sort -u)
dup=$(for u in $UNITS; do obj_of "$u"; done | sort | uniq -d)
[ -z "$dup" ] || { echo "two sources would make the same object: $dup (tools/render/build_win.sh obj_of)" >&2; exit 1; }
# 1.3.1: staged by content (tools/toolchain/wincc.sh wincc_stage): an unchanged file is not written again (was: the stage
# deleted and copied afresh each run)
mkdir -p "$ST/sdl3" "$ST/obj" "$ST/tools"
# winstage: every repo file the programs' sources reach by #include, from the Makefile (make print-win-stage:
# tools/render/win_includes.py over every listed source and the programs' mains), at its repo path -- the listed
# sources, src/native's and tools/native's headers (were listed here by hand: records_tab.h's tools/native/records_board.h
# was left out and a fresh stage failed); the folders below as before
stage_files=$(make -s --no-print-directory -C "$PORT" print-win-stage) || { echo "make print-win-stage failed" >&2; exit 1; }
n_st=$(wincc_stage "$PORT" "$ST" include src/b3asset src/b3gfx src/b3view src/b3replay src/b3settings src/gameview src/b3launcher \
    src/b3mod src/b3modtool src/b3report src/native/third_party gen/render gen/usprogram $stage_files)   # eudisc: gen/usprogram
# the programs' mains from tools/ are compiled from the stage's tools/ (pic1: gameview_replay; modtool1: b3modtool.exe)
n_st=$((n_st + $(wincc_stage "$PORT/tools/render" "$ST/tools" b3assetdump.cpp) + $(wincc_stage "$PORT/tools/native" "$ST/tools" gameview_replay.cpp) \
        + $(wincc_stage "$PORT/tools/modding" "$ST/tools" b3modtool.cpp) + $(wincc_stage "$SDL" "$ST/sdl3" include) \
        + $(wincc_stage "$SDL/lib" "$ST/sdl3" libSDL3.dll.a libSDL3.a)))
"$PORT/tools/release/version_info.sh" "$ST/src/b3report/version_info.cpp"
echo "render build_win: $n_st files staged (new or changed)" >&2

wincc_init "$TC" "$PORT" "$ST"
run() { wincc_run "$ST" "$1" "$2"; }   # $2: the rsp, relative to the stage
JOBS=${JOBS:-4}   # perf1: compiles at most JOBS at a time (the agents' build rule, -j4)
throttle() { while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n; done; }
W() { wslpath -m "$1"; }
OBJW=$(W "$ST/obj")
objs() { local k u; for k; do for u in ${SRCS[$k]}; do printf '%s\n' "$OBJW/$(obj_of "$u").o"; done; done; }   # objs <list>...
# winlink: every output of this run is deleted before it is made and must then be there, newer than this stamp: a failed
# step (or a Windows call that returned without running) can't leave the last run's program looking like this run's
START=$ST/obj/.winlink_start
touch "$START"
made() { [ -s "$1" ] && [ "$1" -nt "$START" ] || { echo "build_win: $(basename "$1") was not made" >&2; exit 1; }; }
link() {   # link <rsp, relative to the stage> <output>
  rm -f "$2"
  run g++.exe "$1" || { echo "build_win: link failed: $(basename "$2")" >&2; exit 1; }
  made "$2"
}

# 1.3.1: the compiles' paths relative to the stage (ccache's depend mode: the -MMD lists)
DEBUG_G=$(case "${DEBUG_INFO:-0}" in 1) echo -g1 ;; 2) echo -g ;; esac)   # debuginfo: DEBUG_INFO=1 -g1 / 2 -g on every compile (tools/native/build_win.sh)
FLAGS="-std=c++20 -O2 -DNDEBUG -Wall -Wextra -ffp-contract=off -Iinclude -Isdl3/include -Isrc/b3gfx $DEBUG_G"
objs=()
for u in $UNITS tools/b3assetdump.cpp tools/b3modtool.cpp; do   # winlink: every listed source (were: folder globs)
  s=$ST/$u n=$(obj_of "$u")
  printf '%s\n' $FLAGS -c "${s#"$ST/"}" -o "obj/$n.o" -MMD -MF "obj/$n.o.d" > "$ST/obj/$n.rsp"
  throttle
  rm -f "$ST/obj/$n.o"   # 1.3.1: the stage's objects stay between runs: a failed compile leaves none
  run g++.exe "obj/$n.rsp" &
  objs+=("$n")
done
# b3render.dll (inproc1, docs/native-renderer.md §23): b3replay's main.cpp without main(), plus the C ABI
printf '%s\n' $FLAGS -DB3REPLAY_LIBRARY -c src/b3replay/main.cpp -o obj/b3render_main.o -MMD -MF obj/b3render_main.o.d > "$ST/obj/b3render_main.rsp"
throttle
rm -f "$ST/obj/b3render_main.o"
run g++.exe obj/b3render_main.rsp &
objs+=(b3render_main)
# chd1: libchdr's C unit (b3asset/discfs.h's CHD images; src/native/third_party/libchdr), compiled as C, in every
# program that has discfs (the ASSET lists)
printf '%s\n' -std=gnu11 -O2 -DNDEBUG -w $DEBUG_G -c src/b3asset/chd_libchdr.c -o obj/chd_libchdr.o -MMD -MF obj/chd_libchdr.o.d > "$ST/obj/chd_libchdr.rsp"
throttle
rm -f "$ST/obj/chd_libchdr.o"
run gcc.exe obj/chd_libchdr.rsp &
objs+=(chd_libchdr)
wait
for n in "${objs[@]}"; do [ -f "$ST/obj/$n.o" ] || { echo "compile failed: $n" >&2; exit 1; }; done
ASSET="$(objs asset) $OBJW/chd_libchdr.o"
# nofallback1: the shipped programs (b3render.dll, b3modtool.exe, Burnout3Launcher.exe) without the VU interpreter core
# (vu1.cpp: the check tools' reference; nothing in them calls it), as the Makefile's B3ASSET_RT_OBJ
ASSET_RT="$(objs asset_rt) $OBJW/chd_libchdr.o"   # (b3render.dll's list has the VU core: effects3)
# Static C++ runtime: the exes then need only SDL3.dll (which imports system DLLs only).
LINK="-static"   # libSDL3.dll.a is passed by path, so SDL3 stays a DLL
[ "${STRIP:-0}" = 1 ] && LINK="$LINK -s"   # STRIP=1: no symbols (a release: tools/release/package_win.sh)
printf '%s\n' $(objs b3view) $ASSET "$(W "$ST/sdl3/libSDL3.dll.a")" ${LIBS[b3view]} $LINK -o "$(W "$OUT/b3view.exe")" > "$ST/obj/b3view.link.rsp"
link obj/b3view.link.rsp "$OUT/b3view.exe"
printf '%s\n' $(objs b3replay) $ASSET "$(W "$ST/sdl3/libSDL3.dll.a")" ${LIBS[b3replay]} $LINK -o "$(W "$OUT/b3replay.exe")" > "$ST/obj/b3replay.link.rsp"
link obj/b3replay.link.rsp "$OUT/b3replay.exe"
# b3render.dll: SDL3 linked statically (its own SDL inside the game process, beside the kit's SDL3.dll: §23), the C++
# runtime too; it exports only the b3r_ functions (dllexport turns off the export of everything else).
printf '%s\n' -shared $(objs b3render) "$OBJW/b3render_main.o" "$OBJW/chd_libchdr.o" \
  "$(W "$ST/sdl3/libSDL3.a")" ${LIBS[b3render]} $LINK \
  -o "$(W "$OUT/b3render.dll")" > "$ST/obj/b3render.link.rsp"
link obj/b3render.link.rsp "$OUT/b3render.dll"
printf '%s\n' "$OBJW/b3assetdump.o" $ASSET ${LIBS[assetdump]} $LINK -o "$(W "$OUT/b3assetdump.exe")" > "$ST/obj/b3assetdump.link.rsp"
link obj/b3assetdump.link.rsp "$OUT/b3assetdump.exe"
# b3modtool.exe (modtool1): a console program, zlib and the C++ runtime static (needs no DLL)
printf '%s\n' "$OBJW/b3modtool.o" $(objs modtool) $ASSET_RT ${LIBS[modtool]} $LINK -o "$(W "$OUT/b3modtool.exe")" > "$ST/obj/b3modtool.link.rsp"
link obj/b3modtool.link.rsp "$OUT/b3modtool.exe"
# gameview_replay.exe (pic1, docs/native-renderer.md §32): a scene capture through the game view's capture code into
# b3render.dll (LoadLibrary), as the native backend drives it
gvo=()
for u in tools/gameview_replay.cpp ${SRCS[gameview]}; do   # winlink: GAMEVIEW_SRC from the Makefile
  n=gv_$(basename "${u%.cpp}")
  printf '%s\n' -std=gnu++20 -O2 -DNDEBUG -Wall -Wextra -Iinclude $DEBUG_G -c "$u" -o "obj/$n.o" -MMD -MF "obj/$n.o.d" > "$ST/obj/$n.rsp"
  rm -f "$ST/obj/$n.o"
  run g++.exe "obj/$n.rsp" || { echo "build_win: compile failed: $u" >&2; exit 1; }
  made "$ST/obj/$n.o"
  gvo+=("$OBJW/$n.o")
done
printf '%s\n' "${gvo[@]}" ${LIBS[gameview_replay]} $LINK -o "$(W "$OUT/gameview_replay.exe")" > "$ST/obj/gameview_replay.link.rsp"
link obj/gameview_replay.link.rsp "$OUT/gameview_replay.exe"
# the programs' icon (assets/icon/b3-icon.ico, tools/release/make_icons.py): a resource object for the launcher
printf '1 ICON "%s"\n' "$(W "$PORT/assets/icon/b3-icon.ico")" > "$ST/obj/b3icon.rc"
printf '%s\n' -O coff -i "$(W "$ST/obj/b3icon.rc")" -o "$(W "$ST/obj/b3icon.res.o")" > "$ST/obj/b3icon.rsp"
rm -f "$ST/obj/b3icon.res.o"
run windres.exe obj/b3icon.rsp || { echo "build_win: windres failed" >&2; exit 1; }
made "$ST/obj/b3icon.res.o"
# Burnout3Launcher.exe (mac5, remaster-features §8): a windows-subsystem program (no console; SDL_main.h's WinMain), the
# C++ runtime static, SDL3.dll beside it as for the others; photo2: its SHOWROOM page draws with b3gfx and b3view's car scene;
# update1: WinHTTP (a system DLL) for the update check; update2: the update's install step (installer.cpp); its
# libraries: the Makefile's WIN_LAUNCHER_LIBS
printf '%s\n' -mwindows "$OBJW/b3icon.res.o" $(objs launcher) $ASSET_RT "$(W "$ST/sdl3/libSDL3.dll.a")" ${LIBS[launcher]} $LINK \
  -o "$(W "$OUT/Burnout3Launcher.exe")" > "$ST/obj/launcher.link.rsp"
link obj/launcher.link.rsp "$OUT/Burnout3Launcher.exe"
cp "$SDL/bin/SDL3.dll" "$OUT/"
cp "$PORT/assets/b3-icon.png" "$OUT/"   # the launcher's B3 icon (header, window icon)
cp "$PORT/mods/catalogue.ini" "$OUT/mod-catalogue.ini"   # getmods: the GET MODS list shipped with the release (offline)
echo "built $(wslpath -w "$OUT")\\b3view.exe, b3replay.exe, b3assetdump.exe, b3modtool.exe (+ SDL3.dll), b3render.dll, gameview_replay.exe, Burnout3Launcher.exe"
