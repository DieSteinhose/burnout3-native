#!/bin/bash
# winexec.sh -- a Windows native_play.exe run from WSL as race_check.sh runs a Linux one (the behaviour golden's
# cross-build check, architecture audit §8.2 item 3): every argument that is an absolute WSL path becomes its Windows
# path (wslpath -w), and every B3* variable of the environment is passed to the .exe (WSLENV; a value that is an
# absolute path translated, /p). The .exe runs offscreen (race_check's --offscreen), with the user data folder the caller
# sets (B3PORT_USER_DIR: a scratch folder, never the player's own).
#
#   RC_WRAP=tools/golden/winexec.sh tools/native/race_check.sh <native_play.exe> <out dir on /mnt/c>
set -u -f   # (-f: the words of an argument split without globbing)
exe=${1:?usage: winexec.sh <native_play.exe> <args...>}
shift
win() {   # win <word>: an absolute WSL path (or a file to be made in an existing folder) as its Windows path
  case $1 in
    /*) if [ -e "$1" ] || [ -d "$(dirname "$1")" ]; then wslpath -w "$1"; else printf '%s\n' "$1"; fi ;;
    *) printf '%s\n' "$1" ;;
  esac
}
args=()
for a in "$@"; do
  case $a in
    *" "*) w=""; for x in $a; do w="${w:+$w }$(win "$x")"; done; args+=("$w") ;;   # (--render-args "...": its words; no path here has a space)
    *) args+=("$(win "$a")") ;;
  esac
done
wl=""
for v in $(compgen -e | grep -E '^B3'); do
  case ${!v} in /*) wl="$wl:$v/p" ;; *) wl="$wl:$v" ;; esac
done
export WSLENV="${WSLENV:+$WSLENV}$wl"
exec "$exe" "${args[@]}"
