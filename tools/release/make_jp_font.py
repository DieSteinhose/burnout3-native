#!/usr/bin/env python3
"""make_jp_font.py: assets/fonts/NotoSansJP-JIS0208.otf, the launcher's bundled Japanese face (jpdisc, 1.6.0), a subset of
Noto Sans JP Regular (SIL Open Font License 1.1, assets/fonts/OFL.txt): the characters of JIS X 0208 (its kana, both
levels of kanji, its symbols and full-width forms), the CJK symbols and punctuation block, the half- and full-width
forms block and ASCII. A standard character set: nothing of the game's in it.

The source, downloaded once (not kept in the repository) and checked against what the official repository publishes:
  https://raw.githubusercontent.com/notofonts/noto-cjk/Sans2.004/Sans/SubsetOTF/JP/NotoSansJP-Regular.otf
    git blob 4af556abb9cc42e585aab777b01857246a110746 (GitHub's contents API at the tag Sans2.004)
    SHA-256  dff723ba59d57d136764a04b9b2d03205544f7cd785a711442d6d2d085ac5073
  https://raw.githubusercontent.com/notofonts/noto-cjk/Sans2.004/LICENSE  (git blob d952d62c065f3f35fb83a173496e90b21525aef3)

  make_jp_font.py <NotoSansJP-Regular.otf> <out.otf>      (fontTools 4.55.3: pyftsubset)
  make_jp_font.py --check [<NotoSansJP-Regular.otf>]       the committed font's SHA-256 is the one recorded here; with the
                                                           source, also that making it again gives the same bytes
"""
import hashlib
import os
import subprocess
import sys
import tempfile

SOURCE_SHA256 = 'dff723ba59d57d136764a04b9b2d03205544f7cd785a711442d6d2d085ac5073'
# the committed assets/fonts/NotoSansJP-JIS0208.otf (made from the source above by this script, fontTools 4.55.3)
FONT_SHA256 = '962ba2237f44a429fc36c61d068736629c4891a5ebf42f20243d15640df27431'
FONT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'assets', 'fonts', 'NotoSansJP-JIS0208.otf')


def codepoints():
    cps = set()
    for hi in list(range(0x81, 0xA0)) + list(range(0xE0, 0xEB)):   # JIS X 0208 through Shift JIS
        for lo in list(range(0x40, 0x7F)) + list(range(0x80, 0xFD)):
            try:
                cps.add(ord(bytes([hi, lo]).decode('shift_jis')))
            except UnicodeDecodeError:
                pass
    cps |= set(range(0x3000, 0x3100)) | set(range(0xFF00, 0xFFF0)) | set(range(0x20, 0x7F))
    return sorted(cps)


def make(src, out):
    if hashlib.sha256(open(src, 'rb').read()).hexdigest() != SOURCE_SHA256:
        sys.exit('make_jp_font: %s is not the checked NotoSansJP-Regular.otf (Sans2.004)' % src)
    with tempfile.NamedTemporaryFile('w', suffix='.txt', delete=False) as f:
        f.write('\n'.join('U+%04X' % c for c in codepoints()))
        lst = f.name
    subprocess.run([sys.executable, '-m', 'fontTools.subset', src, '--unicodes-file=' + lst, '--output-file=' + out,
                    '--no-hinting', '--layout-features=', '--name-IDs=*'], check=True)
    os.unlink(lst)


def check(src):
    got = hashlib.sha256(open(FONT, 'rb').read()).hexdigest()
    if got != FONT_SHA256:
        sys.exit('make_jp_font: FAIL the committed font is %s, recorded %s' % (got, FONT_SHA256))
    if src:
        with tempfile.TemporaryDirectory() as d:
            again = os.path.join(d, 'again.otf')
            make(src, again)
            if open(again, 'rb').read() != open(FONT, 'rb').read():
                sys.exit('make_jp_font: FAIL making it again from %s gives other bytes' % src)
    print('make_jp_font: PASS the committed font is the recorded one%s' % (', made again byte for byte' if src else ''))


def main():
    if len(sys.argv) >= 2 and sys.argv[1] == '--check':
        check(sys.argv[2] if len(sys.argv) > 2 else None)
        return
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    src, out = sys.argv[1], sys.argv[2]
    make(src, out)
    print('make_jp_font: %s (%d characters asked)' % (out, len(codepoints())))


if __name__ == '__main__':
    main()
