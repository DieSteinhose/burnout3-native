#!/bin/bash
# build_release_digest.sh -- the two builds of a released version that tools/golden/replay_library.sh needs (record:
# <release native_play> <release tree> <digest native_play> <digest tree>; expect: the digest pair), made the same way
# every time (the first library's were scratch builds, lost with their machine: this is that recipe, written down).
#
#   tools/golden/build_release_digest.sh <tag> <work dir>      e.g. v1.5.2 ~/b3/wt-relbuild-1.5.2
#
# <work dir>/release  a git worktree of this repository, detached at <tag>, built as the release's code: make -j8
#                     NATIVE_FROM=bundle build/native_play build/libb3render.so (the tag's committed gen/native; no
#                     decomp-mode build -- a unit regenerated in the same make run could keep a stale object)
# <work dir>/digest   the same tag with only the behaviour golden's read-only digest added, from the tree this script is
#                     run from (its HEAD's files, so the expected files match what this tree's digest writes):
#                       - tools/native/state_digest.h and tools/native/behaviour_digest.h copied as they are here;
#                       - native_play.cpp: three insertions, each at a line the release has (the script stops if one is
#                         missing): `#include "behaviour_digest.h"` after `#include "save_screens.h"`; the digest's install
#                         (BehaviourDigest::requested / install(hooks)) after TimeTrace's install; the PCM frame count
#                         (g_pcm_frames_written) where the release writes B3NATIVE_AUDIO_RAW. g_pcm_position stays unset:
#                         the release has no platform::rendered_frames(), so the audio item is cut by the frames written,
#                         as when the library's 1.4.0 / 1.5.2 expected files were made (2026-12-17, before audiocut);
#                       - the save item (B3NATIVE_SAVE_DIGEST): save_store.h's g_flush_observer (declared before class
#                         ProfileCard) and its call at ProfileCard::flush's first line after "nothing written since",
#                         as on dev -- the game's save file hashed at each save, a replay's throwaway card included;
#                       - B3NATIVE_REPLAY_ANY_RELEASE=1 (dev dc503e6b, a test option read only when set): a later version's
#                         replay played on it with a warning (src/native/replay_file.h compatible()'s any_release and the
#                         call in native_play.cpp) -- a cross-play: a newer entry's behaviour checked on the release. record
#                         and expect never set it, so their files are the same with or without.
#                     built the same way.
# Prints "release <native_play>" and "digest <native_play>". Environment: JOBS (default 8; run it through b3slot build).
# The proof that a digest build is right: `replay_library.sh expect <digest native_play> <digest tree> <release> <a copy
# of the library>` remakes that release's existing expected files byte for byte (and every replay plays as recorded) --
# all but `verdict`, race_check's last line, which carries the run's speed and its log's path. Done for v1.5.2 on dev
# e63b08a8 (2026-12-19): all 7 entries' state / sound / input / audio / flow / save / checkpoints equal.
# Afterwards: git worktree remove --force <work dir>/release; git worktree remove --force <work dir>/digest
set -euo pipefail
TAG=${1:?usage: build_release_digest.sh <tag> <work dir>}
WORK=${2:?usage: build_release_digest.sh <tag> <work dir>}
HERE=$(cd "$(dirname "$0")/../.." && pwd)
git -C "$HERE" rev-parse -q --verify "$TAG^{commit}" > /dev/null || { echo "build_release_digest: no tag $TAG" >&2; exit 1; }
mkdir -p "$WORK"
WORK=$(cd "$WORK" && pwd)
for w in release digest; do
  if [ ! -d "$WORK/$w" ]; then git -C "$HERE" worktree add -q --detach "$WORK/$w" "$TAG"; fi
  [ "$(git -C "$WORK/$w" rev-parse HEAD)" = "$(git -C "$HERE" rev-parse "$TAG^{commit}")" ] || { echo "build_release_digest: $WORK/$w is not at $TAG" >&2; exit 1; }
done
# the digest: the two headers as this tree has them, and the three insertions (each checked)
D=$WORK/digest
git -C "$D" checkout -q -- tools/native/native_play.cpp src/native/replay_file.h src/native/save_store.h src/native/save_store.cpp   # (a rerun starts from the tag's files)
cp "$HERE/tools/native/state_digest.h" "$HERE/tools/native/behaviour_digest.h" "$D/tools/native/"
python3 -I - "$D/tools/native/native_play.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
def insert_after(anchor, text, what):
    global s
    n = s.count(anchor)
    if n != 1:
        sys.exit("build_release_digest: %s: the line %r is there %d times, not once" % (what, anchor.strip(), n))
    s = s.replace(anchor, anchor + text)
insert_after('#include "save_screens.h"\n',
             '#include "behaviour_digest.h"   // (build_release_digest.sh: the behaviour golden, read only)\n', 'the include')
insert_after('        if (b3native::TimeTrace::requested() && !time_trace.install(hooks)) return 2;\n',
             '        b3native::BehaviourDigest behaviour_digest;   // (build_release_digest.sh)\n'
             '        if (b3native::BehaviourDigest::requested() && !behaviour_digest.install(hooks)) return 2;\n', 'the install')
old = '        if (wav) std::fwrite(lr, 4, n, wav);\n'
if s.count(old) != 1:
    sys.exit("build_release_digest: the PCM count: the line %r is there %d times, not once" % (old.strip(), s.count(old)))
s = s.replace(old, '        if (wav) { std::fwrite(lr, 4, n, wav); b3native::g_pcm_frames_written += n; }   // (build_release_digest.sh)\n')
old = '        const b3native::replay::Compat c = b3native::replay::compatible(*replay_in, {kElfSize, kElfFnv, b3port::version()});\n'
if s.count(old) != 1:
    sys.exit("build_release_digest: the replay check: the line %r is there %d times, not once" % (old.strip(), s.count(old)))
s = s.replace(old, '        const b3native::replay::Compat c = b3native::replay::compatible(*replay_in, {kElfSize, kElfFnv, b3port::version()},\n'
                   '            [] { const char* e = std::getenv("B3NATIVE_REPLAY_ANY_RELEASE"); return e && std::string(e) == "1"; }());   // (build_release_digest.sh)\n')
open(p, 'w').write(s)
r = p.replace('tools/native/native_play.cpp', 'src/native/replay_file.h')
t = open(r).read()
a = 'inline Compat compatible(const Replay& r, const Host& h) {\n'
b = '    if (version_base(r.version) != version_base(h.version))\n'
if t.count(a) != 1 or t.count(b) != 1:
    sys.exit("build_release_digest: replay_file.h: compatible() is not as at 1.5.2")
t = t.replace(a, 'inline Compat compatible(const Replay& r, const Host& h, bool any_release = false) {   // (build_release_digest.sh)\n')
t = t.replace(b, '    if (version_base(r.version) != version_base(h.version) && any_release)   // (build_release_digest.sh: dc503e6b)\n'
                 '        return {Compat::kWarn, "It was recorded by version " + r.version + " of the port, and this is " + h.version +\n'
                 '                                   "; played anyway (B3NATIVE_REPLAY_ANY_RELEASE=1, a test option)."};\n' + b)
open(r, 'w').write(t)
h = p.replace('tools/native/native_play.cpp', 'src/native/save_store.h')
t = open(h).read()
a = 'class ProfileCard {\n'
if t.count(a) != 1:
    sys.exit("build_release_digest: save_store.h: no single 'class ProfileCard {'")
t = t.replace(a, '// (build_release_digest.sh: the behaviour golden\'s save item, as on dev)\n'
                 'inline void (*g_flush_observer)(const std::uint8_t* image, std::size_t size, std::uint64_t writes) = nullptr;\n\n' + a)
open(h, 'w').write(t)
c = p.replace('tools/native/native_play.cpp', 'src/native/save_store.cpp')
t = open(c).read()
a = '    if (!card_.attached() || card_.writes() == flushed_writes_) return true;\n'
if t.count(a) != 1:
    sys.exit("build_release_digest: save_store.cpp: ProfileCard::flush's first line is not as at 1.5.2")
t = t.replace(a, a + '    if (g_flush_observer) g_flush_observer(card_.image().data(), card_.image().size(), card_.writes());   // (build_release_digest.sh)\n')
open(c, 'w').write(t)
PY
for w in release digest; do
  (cd "$WORK/$w" && make -j"${JOBS:-8}" NATIVE_FROM=bundle build/native_play build/libb3render.so > "$WORK/$w.build.log" 2>&1) ||
    { tail -20 "$WORK/$w.build.log" >&2; echo "build_release_digest: the $w build failed ($WORK/$w.build.log)" >&2; exit 1; }
  echo "$w $WORK/$w/build/native_play"
done
