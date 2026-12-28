#!/bin/bash
# check_scripts.sh -- make test: every shell script in tools/ and tests/ parsed (`bash -n`; `sh -n` for a #!/bin/sh one),
# so a merge that breaks a script's syntax fails make test, not the next golden or package run. shellcheck too when it is
# installed (errors only; nothing is downloaded). A script sourced by others (no #! line) is parsed as bash.
cd "$(dirname "$0")/.." || exit 1
# the parser itself: a script with an unclosed `if` must be refused (else this check would pass anything)
if printf 'if true; then\n  echo x\n' | bash -n 2> /dev/null; then echo "check_scripts: bash -n accepted a broken script" >&2; exit 1; fi
if git rev-parse --is-inside-work-tree > /dev/null 2>&1; then
    mapfile -t files < <(git ls-files -- 'tools/*.sh' 'tests/*.sh')
else
    mapfile -t files < <(find tools tests -name '*.sh' -type f | sort)
fi
sc=$(command -v shellcheck || true)
bad=0
for f in "${files[@]}"; do
    [ -f "$f" ] || continue
    case "$(head -n1 "$f")" in '#!/bin/sh'*) sh=sh ;; *) sh=bash ;; esac
    if ! err=$("$sh" -n "$f" 2>&1); then
        echo "check_scripts: $f does not parse ($sh -n):" >&2
        printf '%s\n' "$err" | head -5 >&2
        bad=1
    fi
    if [ -n "$sc" ] && ! out=$("$sc" -S error -s "$sh" "$f" 2>&1); then
        echo "check_scripts: shellcheck errors in $f:" >&2
        printf '%s\n' "$out" | head -10 >&2
        bad=1
    fi
done
echo "check_scripts: ${#files[@]} scripts parsed$([ -n "$sc" ] && echo ', shellcheck (errors)' || echo ' (no shellcheck installed)')$([ "$bad" = 0 ] && echo ': PASS' || echo ': FAIL')"
exit "$bad"
