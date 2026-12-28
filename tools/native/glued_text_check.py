#!/usr/bin/env python3
"""glued_text_check.py -- langfix: English text glued around a value with `+` in the launcher's own words
(src/b3launcher/*.cpp, and the mod card's gameplay reasons in src/b3mod/mods.cpp), the game window's notices
(src/b3replay/live.cpp: notice_line's lines in every table, none shown in English as it is), English in the game's message boxes (tools/native/native_play.cpp: every box's words from
tools/native/start_words.h), and labels in capitals the tables lack. The renderer's word tables (photo_words.h,
hud_words.h) are checked by their own tests (tests/test_photomode.cpp, test_race_time.cpp).

A sentence put together in English ("Cannot open " + path + ".") never reaches the translation tables
(include/b3settings/i18n.h) whole: it is shown in English in every language, or worse, a piece of it is swapped on its
own. Such a text is written as one pattern with `{}` for its values instead (b3settings::translate_format, the
launcher's ltrf / ltrv), so each language words it whole. This check finds every string literal that holds English
words and is joined with `+` / `+=` to something else, outside the lines that only write logs, files or the checks'
own reports, and fails on one that is not in tools/native/glued_text_allow.txt (texts that are not shown to the
player, each with its reason). And every pattern written for a language (the first argument of b3settings::fill,
translate_format, the launcher's ltr / ltrf / ltrv / ctl_tr, when it is a literal) must be a key of every table, so a
text that only an error shows is translated too, not only what the language check's screenshots reach. And a literal
that reads as a whole sentence (a capital, four words or more, a full stop) must be in every table too, or allowed.
A label in capitals ("RECORDS") must be a key of every table too, or allowed as a name ("caps|<file>|<text>": a code,
a file name, the disc's own words). In native_play.cpp a box (tell_user) and the stop paths' texts take no English
literal: their words are start_words.h's, in the player's language.

    python3 -I tools/native/glued_text_check.py            (from the repository's root)
    python3 -I tools/native/glued_text_check.py --list     (every finding, the allowed ones too)

Last line: "glued_text_check: PASS ..." or "glued_text_check: FAIL ..."; exit 0 / 1.
"""
import glob
import os
import re
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
ALLOW = os.path.join(ROOT, 'tools', 'native', 'glued_text_allow.txt')
# the files whose words the player reads; (file, only the lines inside these functions or None for the whole file)
FILES = sorted(glob.glob(os.path.join(ROOT, 'src', 'b3launcher', '*.cpp')))
# and the parts of other files the launcher shows as they are: (file, the function whose body is looked at)
SCOPED = {os.path.join(ROOT, 'src', 'b3mod', 'mods.cpp'): 'std::vector<std::string> gameplay_reasons('}   # (the mod card's)
FILES += sorted(SCOPED)
# where a file's own checks begin (their reports are for the developer): nothing after it is looked at
CHECKS_FROM = {'main.cpp': '// ---- screenshots (checks: --screenshot DIR) ----'}
# a statement that writes a log, a file, an argument list or a check's report: not shown to the player
NOT_SHOWN = re.compile(r'\b(printf|fprintf|snprintf|puts|getenv|setenv|putenv|runtime_error|logic_error|throw|cerr|cout|clog|'
                       r'args\.push_back|argv\.push_back|system_info|log_line|log\(|report\(|check\(|fail\(|bad\(|note_check|'
                       r'ofstream|SDL_Log|SDL_SetError|SDL_SetHint|write_text|key ==|starts_with|ends_with|find\(|rfind\()|<<')
ENGLISH = re.compile(r"[A-Za-z]*[a-z]{3,}|\b(?:a|an|is|of|to|in|on|or|by|it|no|as|at)\b")


def source(path):
    """A file's text as the checks read it: up to its own checks; a SCOPED file only its function's body (the rest blank,
    so the line numbers stay)."""
    name = os.path.basename(path)
    text = open(path, encoding='utf-8', errors='replace').read()
    stop = text.find(CHECKS_FROM[name]) if name in CHECKS_FROM else -1
    if stop >= 0:
        text = text[:stop]
    if path in SCOPED:
        at = text.find(SCOPED[path])
        if at < 0:
            sys.exit(f'glued_text_check: {name}: {SCOPED[path]!r} not found (the check looks at it: update SCOPED)')
        body = text.find('{', text.find(')', at))
        depth, end = 0, body
        while end < len(text):
            depth += {'{': 1, '}': -1}.get(text[end], 0)
            end += 1
            if depth == 0:
                break
        text = re.sub(r'[^\n]', ' ', text[:body]) + text[body:end]
    return text


def c_string(body):
    out, i = bytearray(), 0
    while i < len(body):
        ch = body[i]
        if ch == '\\' and i + 1 < len(body):
            n = body[i + 1]
            if n == 'x':
                j = i + 2
                while j < len(body) and j < i + 4 and body[j] in '0123456789abcdefABCDEF':
                    j += 1
                out.append(int(body[i + 2:j], 16))
                i = j
                continue
            out += {'n': b'\n', 't': b'\t', 'r': b'\r', '"': b'"', '\\': b'\\', "'": b"'", '0': b'\0'}.get(n, n.encode())
            i += 2
            continue
        out += ch.encode('utf-8')
        i += 1
    return out.decode('utf-8', 'replace')


def literals(text):
    """Each run of adjacent string literals: (line, text, the code before it in its statement, the next character)."""
    res, i, n, line, stmt = [], 0, len(text), 1, []
    while i < n:
        c = text[i]
        if text.startswith('//', i):
            j = text.find('\n', i)
            i = n if j < 0 else j
            continue
        if text.startswith('/*', i):
            j = text.find('*/', i)
            line += text.count('\n', i, j)
            i = j + 2
            continue
        if c == "'":
            j = i + 1
            while j < n and text[j] != "'":
                j += 2 if text[j] == '\\' else 1
            stmt.append(text[i:j + 1])
            i = j + 1
            continue
        if c == 'R' and text.startswith('R"', i):   # a raw string: skipped whole
            m = re.match(r'R"([^(]*)\(', text[i:])
            if m:
                end = text.find(')' + m.group(1) + '"', i)
                line += text.count('\n', i, end)
                i = end + len(m.group(1)) + 2
                continue
        if c == '"':
            first, parts = line, []
            while True:
                j = i + 1
                while text[j] != '"':
                    j += 2 if text[j] == '\\' else 1
                parts.append(c_string(text[i + 1:j]))
                i = j + 1
                k = i
                while k < n and text[k] in ' \t\r\n':
                    k += 1
                if k < n and text[k] == '"':
                    line += text.count('\n', i, k)
                    i = k
                    continue
                break
            k = i
            while k < n and text[k] in ' \t\r\n':
                k += 1
            res.append((first, ''.join(parts), ''.join(stmt), text[k] if k < n else ''))
            stmt.append('"S"')
            continue
        if c == '\n':
            line += 1
        if c in ';{}':
            stmt = []
        else:
            stmt.append(c)
        i += 1
    return res


TRANSLATING = re.compile(r'\b(?:b3settings::)?(?:fill|translate_format|translate_text|translate_reason|ltr|ltrf|ltrv|ctl_tr|say|sentence|reason)\s*$')


def inside_translating_call(before):
    """The literal is an argument of a call that translates it (ltr(a, cond ? "x" : "y")): not glued, whatever is around."""
    depth = 0
    for i in range(len(before) - 1, -1, -1):
        c = before[i]
        if c == ')':
            depth += 1
        elif c == '(':
            if depth == 0:
                return bool(TRANSLATING.search(before[:i]))
            depth -= 1
    return False


def findings():
    out = []
    for path in FILES:
        name = os.path.basename(path)
        text = source(path)
        for line, s, before, after in literals(text):
            b = before.rstrip()
            glued = b.endswith('+') or b.endswith('+=') or after == '+'
            # (or a side of a `?:` in brackets that are joined with +: note + (cond ? "One." : "Other."))
            at = max(before.rfind('+ ('), before.rfind('+('))
            if not glued and at >= 0 and before.count('(', at) > before.count(')', at):
                glued = True
            if not glued or not ENGLISH.search(s):
                continue
            if inside_translating_call(before):
                continue
            if NOT_SHOWN.search(before):
                continue
            out.append((name, line, s))
    return out


CALL = re.compile(r'\b(?:b3settings::)?(fill|translate_format|translate_reason|ltr|ltrf|ltrv|ctl_tr|say)\(\s*(?:a,\s*)?')
LIT = re.compile(r'"((?:[^"\\\n]|\\.)*)"')


def strip_comments(text):
    out, i, n = [], 0, len(text)
    while i < n:
        if text.startswith('//', i):
            j = text.find('\n', i)
            i = n if j < 0 else j
            continue
        if text.startswith('/*', i):
            i = text.find('*/', i) + 2
            continue
        if text[i] == '"':
            j = i + 1
            while text[j] != '"':
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
            continue
        if text[i] == "'":
            j = i + 1
            while text[j] != "'":
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
            continue
        out.append(text[i])
        i += 1
    return ''.join(out)


def first_argument(text, at):
    """The literal texts of the call's first argument (both sides of a `?:`, adjacent literals joined)."""
    depth, i, parts, cur, last = 0, at, [], [], at
    while i < len(text):
        c = text[i]
        if c == '"':
            j = i + 1
            while text[j] != '"':
                j += 2 if text[j] == '\\' else 1
            cur.append(c_string(text[i + 1:j]))
            i = j + 1
            continue
        if c in '([{':
            depth += 1
        elif c in ')]}':
            if depth == 0:
                break
            depth -= 1
        elif c == ',' and depth == 0:
            break
        elif c == '?' and depth == 0:
            cur = []   # (what came before is the condition)
        elif c == ':' and depth == 0 and cur:
            parts.append(''.join(cur))
            cur = []
        elif not c.isspace() and cur and depth == 0:
            pass
        i += 1
    if cur:
        parts.append(''.join(cur))
    return parts


def table_keys():
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    src = open(os.path.join(ROOT, 'include', 'b3settings', 'i18n.h'), encoding='utf-8').read()
    lit = r'"(?:[^"\\]|\\.)*"(?:\s*"(?:[^"\\]|\\.)*")*'
    tables = {}
    for m in re.finditer(r'inline constexpr Entry k(\w\w)\[\] = \{(.*?)\n\};', src, re.S):
        keys = set()
        for e in re.finditer(r'\{\s*(' + lit + r')\s*,', m.group(2)):
            keys.add(''.join(c_string(x) for x in re.findall(r'"((?:[^"\\]|\\.)*)"', e.group(1))))
        tables[m.group(1)] = keys
    return tables


def sentences(text):
    """As b3settings' lookup splits a text: at ". ", not after "e.g." / "i.e."."""
    out, start, i = [], 0, 0
    while True:
        i = text.find('. ', i)
        if i < 0:
            break
        if text[max(0, i - 3):i] in ('e.g', 'i.e'):
            i += 2
            continue
        out.append(text[start:i + 1])
        start = i + 2
        while start < len(text) and text[start] == ' ':
            start += 1
        i = start
    out.append(text[start:])
    return [x for x in out if x]


def in_table(key, keys):
    return key in keys or all(x in keys for x in sentences(key))


def untranslated_patterns():
    tables = table_keys()
    out = []
    for path in FILES:
        name = os.path.basename(path)
        text = source(path)
        code = strip_comments(text)
        for m in CALL.finditer(code):
            for key in first_argument(code, m.end()):
                if not ENGLISH.search(key):
                    continue
                lacking = [c for c, keys in sorted(tables.items()) if not in_table(key, keys)]
                if lacking:
                    out.append((name, code.count('\n', 0, m.start()) + 1, key, lacking))
    return out


def whole_sentences(s, tables):
    """A literal of whole sentences each of the tables has (" Used from the next start."): joined to another text it is
    still found sentence by sentence, so it is not glued."""
    t = s.strip()
    if not t or not (t[0].isupper() or t[0].isdigit()) or t[-1] not in '.!?)':
        return False
    return all(in_table(t, keys) for keys in tables.values())


def untranslated_sentences(tables):
    """langfix: a literal that reads as a whole sentence (a capital, four words or more, a full stop) drawn as it is:
    found in the tables sentence by sentence, or it would be English in every language."""
    out = []
    for path in FILES:
        name = os.path.basename(path)
        text = source(path)
        for line, s, before, _ in literals(text):
            t = s.strip()
            if NOT_SHOWN.search(before) or '{}' in t or len(t.split()) < 4:
                continue
            if not re.match(r'^[A-Z][a-z]', t) or not re.search(r'[.!?:)]$', t):
                continue
            lacking = [c for c, keys in sorted(tables.items()) if not in_table(t, keys)]
            if lacking:
                out.append((name, line, t, lacking))
    return out


CAPS = re.compile(r"^[A-Z][A-Z '&/!?.,()-]*[A-Z!?.)]$")


def untranslated_caps(tables):
    """langfix: a label in capitals ("RECORDS", "ACHIEVEMENTS"): the language check takes capitals for names and codes,
    so one the tables lack would be English in every language unseen. In every table, or allowed as a name."""
    out = []
    for path in FILES:
        name = os.path.basename(path)
        text = source(path)
        for line, s, before, _ in literals(text):
            t = s.strip()
            if not CAPS.match(t) or not re.search(r'[A-Z]{4,}', t) or NOT_SHOWN.search(before):
                continue
            lacking = [c for c, keys in sorted(tables.items()) if t not in keys]
            if lacking:
                out.append((name, line, t, lacking))
    return out


NATIVE_PLAY = os.path.join(ROOT, 'tools', 'native', 'native_play.cpp')
BOX = re.compile(r'\b(?:tell_user\(|stop_title\s*=|stop_text\s*\+?=|save_note\s*=)')


def english_boxes():
    """langfix: native_play's message boxes (tell_user) and the stop paths' texts: no English literal (the words are
    start_words.h's; what they leave out is in the log). Each finding: (line, the literal)."""
    out = []
    code = strip_comments(open(NATIVE_PLAY, encoding='utf-8', errors='replace').read())
    for m in BOX.finditer(code):
        if code[max(0, m.start() - 12):m.start()].rstrip().endswith('void'):
            continue   # (the definition)
        end = code.find(';', m.end())
        for lit in LIT.finditer(code[m.end():end]):
            body = c_string(lit.group(1))
            if re.search(r'[A-Za-z]{2,}', body) and ENGLISH.search(body):
                out.append((code.count('\n', 0, m.start()) + 1, body))
    return out


LIVE = os.path.join(ROOT, 'src', 'b3replay', 'live.cpp')


def call_end(code, at):
    """The index just past the `)` closing the call whose `(` is at code[at - 1]."""
    depth, i = 1, at
    while i < len(code) and depth:
        c = code[i]
        if c == '"':
            i += 1
            while i < len(code) and code[i] != '"':
                i += 2 if code[i] == '\\' else 1
        elif c == '(':
            depth += 1
        elif c == ')':
            depth -= 1
        i += 1
    return i


def notice_findings(tables):
    """photolang: the window's notices (src/b3replay/live.cpp): every line given to notice_line() a key of every table, and
    no English literal shown as it is (a notice's .show({...}) outside notice_line(), unless allowed: "notice|<text>")."""
    code = strip_comments(open(LIVE, encoding='utf-8', errors='replace').read())
    missing, bare = [], []
    for m in re.finditer(r'\bnotice_line\(\s*', code):
        for key in first_argument(code, m.end()):
            lacking = [c for c, keys in sorted(tables.items()) if key not in keys]
            if lacking:
                missing.append((code.count('\n', 0, m.start()) + 1, key, lacking))
    for m in re.finditer(r'\b\w*notice\.show\(', code):
        body = code[m.end():call_end(code, m.end()) - 1]
        body = re.sub(r'\bnotice_line\((?:[^()]|\([^()]*\))*\)', '', body)   # (the translated lines)
        body = re.sub(r'\bhd_key\((?:[^()]|\([^()]*\))*\)', '', body)        # (hd_key's lines: notice_line inside)
        for lit in LIT.finditer(body):
            t = c_string(lit.group(1))
            if re.search(r'[A-Za-z]{2,}', t) and ENGLISH.search(t.lower()):
                bare.append((code.count('\n', 0, m.start()) + 1, t))
    return missing, bare


def main():
    allowed = set()
    if os.path.exists(ALLOW):
        for l in open(ALLOW, encoding='utf-8'):
            l = l.rstrip('\n')
            if l and not l.startswith('#'):
                allowed.add(l)
    tables = table_keys()
    found = findings()
    def key(name, s):
        return f'{name}|{s}'.replace('\n', '\\n')   # (one line each in the allow file)
    keys = {key(name, s) for name, _, s in found}
    bad = [(name, line, s) for name, line, s in found if key(name, s) not in allowed]
    sentences_allowed = {key(m[0], m[2]) for m in untranslated_sentences(tables)}
    caps = untranslated_caps(tables)
    caps_keys = {f'caps|{m[0]}|{m[2]}' for m in caps}
    stale = sorted(allowed - keys - sentences_allowed - caps_keys - {k for k in allowed if k.startswith('notice|')})
    if '--list' in sys.argv:
        for name, line, s in found:
            print(f'{name}:{line}: {s!r}' + ('' if key(name, s) not in allowed else '   (allowed)'))
    for name, line, s in bad:
        print(f'glued_text_check: {name}:{line}: English glued around a value: {s!r}')
    for k in stale:
        print(f'glued_text_check: allowed but no longer found (remove it): {k}')
    caps_bad = [m for m in caps if f'caps|{m[0]}|{m[2]}' not in allowed]
    for name, line, t, lacking in caps_bad:
        print(f'glued_text_check: {name}:{line}: a label in capitals not in the tables {" ".join(lacking)}: {t!r}')
    boxes = english_boxes()
    for line, t in boxes:
        print(f'glued_text_check: native_play.cpp:{line}: English in a message box (use start_words.h): {t!r}')
    notice_missing, notice_bare = notice_findings(tables)
    notice_bare = [b for b in notice_bare if f'notice|{b[1]}' not in allowed]
    for line, key, lacking in notice_missing:
        print(f'glued_text_check: live.cpp:{line}: a notice line not in the tables {" ".join(lacking)}: {key!r}')
    for line, t in notice_bare:
        print(f'glued_text_check: live.cpp:{line}: a notice shown in English (use notice_line): {t!r}')
    missing = untranslated_patterns()
    missing += [m for m in untranslated_sentences(tables) if key(m[0], m[2]) not in allowed]
    for name, line, key, lacking in missing:
        print(f'glued_text_check: {name}:{line}: a pattern not in the tables {" ".join(lacking)}: {key!r}')
    if bad or stale or missing or caps_bad or boxes or notice_missing or notice_bare:
        print(f'glued_text_check: FAIL {len(bad)} glued texts, {len(stale)} stale allow lines, {len(missing)} patterns not in every table, '
              f'{len(caps_bad)} labels in capitals, {len(boxes)} English box texts, {len(notice_missing) + len(notice_bare)} notices '
              f'({len(found)} found, {len(allowed)} allowed)')
        return 1
    print(f'glued_text_check: PASS {len(found)} glued texts, every one not shown to the player ({ALLOW[len(ROOT) + 1:]}); every pattern in every table; '
          f'{len(caps)} labels in capitals, each a name; native_play\'s boxes all start_words.h\'s; the window\'s notices in every table')
    return 0


if __name__ == '__main__':
    sys.exit(main())
