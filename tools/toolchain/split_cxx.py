#!/usr/bin/env python3
# split_cxx.py -- testobj (architecture audit §2.8, the build): a compiler command that names several C++ sources and
# links them -- many test rules do (`$(CXX) <flags> tests/test_x.cpp src/a.cpp src/b.cpp ... -o build/test_x`) -- run as
# one compile per source and a link, so that each compile is a ccache entry: ccache takes no command with several
# sources, so before this every test that names a shared source compiled it again on each build (152 tests, warm
# ccache: 304 s; one shared source touched: 208 s). The same compiles: each source with the command's own flags (the
# link-only arguments -- libraries, objects, -L / -Wl, -o -- left out), then the link with every argument as given,
# the sources replaced by their objects. Any other command (one source, or -c / -E / -S / -M: not a link) is run as
# it is.
#
#   split_cxx.py <compiler words...> -- <the command's arguments...>      (the Makefile: CXX for $(BUILD)/test_%)
import os
import subprocess
import sys
import tempfile

SRC_EXT = ('.cpp', '.cc', '.cxx', '.c++')
NOT_LINK = ('-c', '-E', '-S', '-M', '-MM', '-fsyntax-only')


def link_only(a):
    return a.startswith(('-l', '-L', '-Wl,')) or a.endswith(('.o', '.a', '.so'))


def main(argv):
    if '--' not in argv:
        sys.exit("split_cxx.py: usage: split_cxx.py <compiler...> -- <arguments...>")
    k = argv.index('--')
    cxx, args = argv[:k], argv[k + 1:]
    sources = [a for a in args if a.endswith(SRC_EXT) and not a.startswith('-')]
    if len(sources) < 2 or any(a in NOT_LINK for a in args):
        return subprocess.call(cxx + args)
    # the compile flags: every argument but the sources, -o and its value, and the link-only ones
    flags, i = [], 0
    while i < len(args):
        a = args[i]
        if a == '-o':
            i += 2
            continue
        if a in sources or link_only(a):
            i += 1
            continue
        flags.append(a)
        i += 1
    with tempfile.TemporaryDirectory(prefix='split_cxx_') as tmp:
        objs = {}
        for n, s in enumerate(sources):
            o = os.path.join(tmp, '%d_%s.o' % (n, os.path.basename(s).rsplit('.', 1)[0]))
            rc = subprocess.call(cxx + flags + ['-c', s, '-o', o])
            if rc != 0:
                return rc
            objs[s] = o
        return subprocess.call(cxx + [objs.get(a, a) for a in args])


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
