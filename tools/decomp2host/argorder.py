#!/usr/bin/env python3
# argorder.py -- one argument evaluation order for the native generation's calls (perfA follow-up, 2026-12-18).
#
# C++ leaves the order in which a call's arguments are evaluated to the compiler: GCC evaluates them right to left,
# clang left to right. A call two or more of whose arguments have side effects (a call, an assignment, ++ / --: guest
# memory written, a ptr_arg window opened, a lazy register fill) therefore ran differently by compiler. The validated
# order is GCC's (the golden and the old-replay library were recorded with it against retail behaviour), so each such
# call is sequenced right to left on every compiler: f(a, b) becomes b3host::Seq{b, a}([&](auto&& y, auto&& x) ->
# decltype(auto) { return f(x, y); }) (include/b3host/call.h) -- a braced list is evaluated strictly left to right, so
# last argument first (a member call's object first of all: C++17 sequences it before the arguments), then the call
# with them forwarded. It stays one full-expression, evaluated when and only when the call was: an argument's
# temporaries live until the call returns (each argument as a statement of its own let a reference into a temporary,
# (a*b).X(), dangle), and a call returning a reference still returns it. A literal argument stays as written.
#
# The sites come from clang's own AST (clang -Xclang -ast-dump=json, filtered to the functions a cheap text prefilter
# names), so types, macros and nesting are the compiler's; the rewrite is by source range, innermost site first.
# A site whose range is in a macro expansion, or whose argument holds braces, is left as it is and counted.
import json
import os
import re
import subprocess

CALL_KINDS = {"CallExpr", "CXXMemberCallExpr"}
SIDE = {"CallExpr", "CXXMemberCallExpr", "CXXOperatorCallExpr", "CompoundAssignOperator"}


def _has_side_effect(n):
    """a subtree with a call, an assignment or an increment / decrement (sizeof / decltype / typeid not entered)"""
    k = n.get("kind")
    if k in ("UnaryExprOrTypeTraitExpr", "CXXTypeidExpr"):
        return False
    if k in SIDE:
        if k == "CXXOperatorCallExpr" and n.get("inner"):
            pass
        return True
    if k == "BinaryOperator" and n.get("opcode") in ("=",):
        return True
    if k == "UnaryOperator" and n.get("opcode") in ("++", "--"):
        return True
    return any(_has_side_effect(c) for c in n.get("inner", []) if isinstance(c, dict))


def _off(loc):
    """(offset, in a macro expansion?) of a JSON source location in the main file; None when not there"""
    if not loc:
        return None
    if "spellingLoc" in loc or "expansionLoc" in loc:
        e = loc.get("expansionLoc", loc)
        s = loc.get("spellingLoc", loc)
        if "offset" not in e:
            return None
        return (e["offset"], s.get("offset") != e.get("offset"), e.get("tokLen", 0))
    if "offset" not in loc:
        return None
    return (loc["offset"], False, loc.get("tokLen", 0))


def _range(n):
    r = n.get("range") or {}
    b, e = _off(r.get("begin")), _off(r.get("end"))
    if b is None or e is None:
        return None
    return (b[0], e[0] + e[2], b[1] or e[1])


def _strip(n):
    """the node under implicit wrappers (casts, temporaries) -- what the source wrote"""
    while n.get("kind") in ("ImplicitCastExpr", "MaterializeTemporaryExpr", "CXXBindTemporaryExpr", "ExprWithCleanups",
                            "ConstantExpr", "CXXFunctionalCastExpr") and n.get("inner") and n.get("isImplicit", True) \
            and n.get("kind") != "CXXFunctionalCastExpr":
        n = n["inner"][0]
    return n


def _operator_name(op_call):
    """the name of the operator a CXXOperatorCallExpr calls (its first child: a cast of a DeclRefExpr)"""
    def find(n):
        if not isinstance(n, dict):
            return None
        if n.get("kind") == "DeclRefExpr":
            return (n.get("referencedDecl") or {}).get("name")
        for c in n.get("inner", []):
            r = find(c)
            if r:
                return r
        return None
    inner = [x for x in op_call.get("inner", []) if isinstance(x, dict)]
    return find(inner[0]) if inner else None


def _macro_end(r, text):
    """a range whose end is in a macro expansion ends, in the file, at the macro's name token: a function-like
    macro's invocation runs on to its closing parenthesis (`&SEL(self)` ended at `&SEL`)"""
    if not r or not r[2]:
        return r
    e = r[1]
    j = e
    while j < len(text) and text[j] in ' \t':
        j += 1
    if j < len(text) and text[j] == '(':
        d, k = 1, j + 1
        while k < len(text) and d:
            d += 1 if text[k] == '(' else -1 if text[k] == ')' else 0
            k += 1
        if d == 0:
            return (r[0], k, r[2])
    return r


def sites_in(ast, text):
    """[(begin, end, callee_begin, callee_end, member, object_range, [arg ranges])] of the calls to sequence"""
    out = []
    def walk(n):
        if not isinstance(n, dict):
            return
        k = n.get("kind")
        is_call_op = k == "CXXOperatorCallExpr" and _operator_name(n) == "operator()"
        if k in CALL_KINDS or is_call_op:
            inner = [c for c in n.get("inner", []) if isinstance(c, dict)]
            callee, args = (inner[0], inner[1:]) if inner else (None, [])
            if is_call_op:   # p0(a, b): the operator, the object called, then the arguments
                callee, args = (inner[1], inner[2:]) if len(inner) > 1 else (None, [])
            args = [a for a in args if a.get("kind") != "CXXDefaultArgExpr"]
            if callee is not None and sum(1 for a in args if _has_side_effect(a)) >= 2:
                whole = _range(n)
                ranges = [_macro_end(_range(_strip(a)), text) for a in args]
                obj = None
                c = _strip(callee)
                member = None
                if k == "CXXMemberCallExpr" and c.get("kind") == "MemberExpr":
                    member = "->" if c.get("isArrow") else "."
                    oi = [x for x in c.get("inner", []) if isinstance(x, dict)]
                    base = _strip(oi[0]) if oi else None
                    if base is not None and base.get("kind") == "CXXOperatorCallExpr" and _operator_name(base) == "operator->":
                        # an overloaded -> (gp<T>::operator->): its range ends at the arrow; the object is its operand
                        # (other operators -- [], *: their range is the whole expression, kept)
                        bi = [x for x in base.get("inner", []) if isinstance(x, dict)]
                        base = _strip(bi[1]) if len(bi) > 1 else None
                        member = "->op"
                    obj = _macro_end(_range(base), text) if base is not None else None
                    if oi and (oi[0].get("implicit") or oi[0].get("isImplicit") or _strip(oi[0]).get("implicit")):   # an implicit this: the member called by its name
                        obj, member = None, None
                cr = _range(c)
                # (a callee or call in a macro expansion is fine -- the guest calls' object-like macros -- as long as the
                # expansion is in this file; an argument spelled inside a macro is not rewritten)
                ok = bool(whole and cr and all(r and r[0] < r[1] for r in ranges) and
                          not any('{' in text[r[0]:r[1]] for r in ranges) and (not member or obj is not None))
                out.append((whole, cr, member, obj, ranges, ok, c.get("name") or c.get("referencedDecl", {}).get("name", "")))
        elif k in ("CXXTemporaryObjectExpr", "VarDecl"):
            # T(f(), g()) in an expression; T x(f(), g()); as a declaration (direct initialisation): the constructor's
            # arguments are unsequenced as a call's (a braced initialiser is evaluated in order: not taken)
            ce = n
            if k == "VarDecl":
                ce = None
                if n.get("init") == "call":
                    for c in n.get("inner", []):
                        if isinstance(c, dict):
                            c2 = _strip(c)
                            if c2.get("kind") in ("CXXConstructExpr", "CXXTemporaryObjectExpr"):
                                ce = c2
            if ce is not None and not ce.get("list"):
                args = [a for a in ce.get("inner", []) if isinstance(a, dict) and a.get("kind") != "CXXDefaultArgExpr"]
                if sum(1 for a in args if _has_side_effect(a)) >= 2:
                    whole = _range(n)
                    ranges = [_macro_end(_range(_strip(a)), text) for a in args]
                    ok = bool(whole and all(r and r[0] < r[1] for r in ranges) and
                              not any('{' in text[r[0]:r[1]] for r in ranges))
                    if ok and k == "VarDecl":
                        # T x(a, b); becomes T x = Seq{...}(... T(a, b)): a plain type only (no auto, reference,
                        # storage class), the variable's own declaration (not one of several), not an array
                        hd = re.fullmatch(r'\s*(.*?\S)\s+([A-Za-z_]\w*)\s*\(\s*', text[whole[0]:ranges[0][0]], re.S)
                        if (not hd or re.search(r'\b(?:auto|static|extern|thread_local|constexpr|register)\b|[&*\[\],]', hd.group(1))
                                or not re.match(r'\s*\)\s*$', text[ranges[-1][1]:whole[1]])):
                            ok = False
                    form = "decl" if k == "VarDecl" else "temp"
                    out.append((whole, None, form, None, ranges, ok, n.get("name") or (n.get("type") or {}).get("qualType", "")))
        for c in n.get("inner", []):
            walk(c)
    walk(ast)
    return out


def rewrite(text, sites, serial):
    """the text with each good site sequenced right to left; nested sites rendered innermost first"""
    good = [s for s in sites if s[5]]
    good.sort(key=lambda s: (s[0][0], -s[0][1]))
    def render(a, b, skip=None):
        res, i = [], a
        for s in good:
            if s is skip:
                continue
            w = s[0]
            if w[0] >= i and w[1] <= b and w[0] >= a:
                # a maximal site inside [i, b): (good is ordered by begin, outer first)
                res.append(text[i:w[0]])
                res.append(one(s))
                i = w[1]
        res.append(text[i:b])
        return ''.join(res)
    LIT = re.compile(r'\s*(?:[-+]?(?:0[xX][0-9A-Fa-f]+|\d+\.?\d*(?:[eE][-+]?\d+)?)[uUlLfF]*|nullptr|true|false)\s*')
    def fwd(v):
        return 'static_cast<decltype(%s)&&>(%s)' % (v, v)
    def seq(n, ranges, first=None):
        """b3host::Seq{...}: (the object first, then) the arguments last to first; a literal stays in the call as
        written (a 0 forwarded would no longer be a null pointer constant). -> (elements, lambda parameters, the
        argument list of the call inside)"""
        elems, params, args = [], [], [None] * len(ranges)
        if first is not None:
            elems.append(first)
            params.append('b3o%d_o' % n)
        for k in range(len(ranges) - 1, -1, -1):   # right to left: GCC's validated order
            r = ranges[k]
            at = render(r[0], r[1])
            if LIT.fullmatch(at):
                args[k] = at.strip()
                continue
            v = 'b3o%d_%d' % (n, k)
            elems.append(at.strip())
            params.append(v)
            args[k] = fwd(v)
        return elems, params, ', '.join(args)
    def emit(elems, params, body, ret='decltype(auto)'):
        # one full-expression: the braced list sequences the elements; their temporaries live until the call returns
        return 'b3host::Seq{%s}([&](%s) -> %s { return %s; })' % (
            ', '.join(elems), ', '.join('auto&& ' + v for v in params), ret, body)
    def one(s):
        whole, cr, member, obj, ranges, ok, name = s
        n = serial[0]
        serial[0] += 1
        if member in ("temp", "decl"):   # a constructor: its arguments right to left, then the same construction
            elems, params, args = seq(n, ranges)
            head = text[whole[0]:ranges[0][0]]           # `T(` or `T x(` (up to the first argument)
            tail = text[ranges[-1][1]:whole[1]]          # `)` and whatever closes it
            if member == "temp":
                return emit(elems, params, head + args + tail)
            m = re.fullmatch(r'(\s*)(.*?\S)\s+([A-Za-z_]\w*)\s*\(\s*', head, re.S)
            t = re.sub(r'^const\s+', '', m.group(2))
            # T x(a, b); -> T x = Seq{b, a}(... return T(a, b); ); (a prvalue: the object is still built in place)
            return '%s%s %s = %s%s' % (m.group(1), m.group(2), m.group(3),
                                       emit(elems, params, t + '(' + args + ')', ret=t), tail[tail.index(')') + 1:])
        # the callee as written: from the call's start (or the object's end) to the parenthesis before the first argument
        # (not clang's callee range: for a template or a macro callee it can span the whole call)
        paren = text.rfind('(', whole[0], ranges[0][0])
        first = None
        if member and obj is not None:
            # C++17 sequences the callee's postfix expression before the arguments: p->f(...) reads p (and an
            # overloaded -> runs) first, so the element is the pointer's value, not a reference to the pointer
            # (an argument that changes p must not change the object called); o.f(...) binds o's identity
            first = render(obj[0], obj[1]).strip()
            if member == "->":
                first = '+(%s)' % first
            elif member == "->op":
                first = '(%s).operator->()' % first
            callee_txt = 'b3o%d_o' % n + text[obj[1]:paren].strip()
        else:
            callee_txt = text[whole[0]:paren].strip()
        elems, params, args = seq(n, ranges, first)
        return emit(elems, params, '%s(%s)' % (callee_txt, args))
    # top level: maximal sites only (render recurses into them)
    return render(0, len(text))


def dump(clang, unit, flags, fn):
    r = subprocess.run([clang] + flags + ["-fsyntax-only", "-Wno-everything", "-Xclang", "-ast-dump=json",
                                           "-Xclang", "-ast-dump-filter=" + fn, unit],
                       capture_output=True, text=True)
    docs, depth, start, buf = [], 0, None, r.stdout
    # the filtered dump is a sequence of JSON objects (one per matching declaration)
    i = 0
    dec = json.JSONDecoder()
    while i < len(buf):
        while i < len(buf) and buf[i] not in '{':
            i += 1
        if i >= len(buf):
            break
        obj, j = dec.raw_decode(buf, i)
        docs.append(obj)
        i = j
    return docs


PREFILTER = re.compile(r'[A-Za-z_][\w:]*\s*\(')


def _maybe(body):
    """cheap overestimate: a call with two arguments that each hold a call, an assignment or ++ / --"""
    for m in PREFILTER.finditer(body):
        j, d = m.end(), 1
        while j < len(body) and d:
            d += 1 if body[j] == '(' else -1 if body[j] == ')' else 0
            j += 1
        args, dd, cur = [], 0, ''
        for ch in body[m.end():j - 1]:
            if ch in '([{':
                dd += 1
            elif ch in ')]}':
                dd -= 1
            if ch == ',' and dd == 0:
                args.append(cur)
                cur = ''
            else:
                cur += ch
        args.append(cur)
        if sum(1 for a in args if re.search(r'\w\s*\(|(?<![=!<>])=(?!=)|\+\+|--', a)) >= 2:
            return True
    return False


def unit_pass(path, functions, clang, flags, stats, serial):
    """functions: [(qualified name, simple name, body start, body end)] of the unit's own definitions"""
    text = open(path, encoding="latin-1").read()
    sites = []
    for qual, simple, b0, b1 in functions:
        if not _maybe(text[b0:b1]):
            continue
        stats["functions"] += 1
        # (a dump may hold the definition nested: a filter that matches the unit's namespace prints it whole, and
        # a definition inside it comes as its child, not as a match of its own)
        found = []
        def defs(n):
            if not isinstance(n, dict):
                return
            if n.get("kind") in ("FunctionDecl", "CXXMethodDecl", "CXXConstructorDecl", "CXXDestructorDecl"):
                r = _range(n)
                if r and r[0] <= b0 < r[1] and any(isinstance(c, dict) and c.get("kind") == "CompoundStmt" for c in n.get("inner", [])):
                    found.append(n)
                    return
            for c in n.get("inner", []):
                defs(c)
        for doc in dump(clang, path, flags, qual):
            defs(doc)
        for f in found[:1]:   # this unit's definition (one, even when the filter matched it twice)
            sites.extend(sites_in(f, text))
    # each site once: an inline helper's body is inside every definition whose filter dumped it (B3ConvexHull's
    # b3asm::vsub sites came 16 times)
    seen = set()
    sites = [x for x in sites if not (x[0] in seen or seen.add(x[0]))]
    good = [x for x in sites if x[5]]
    stats["sites"] += len(good)
    stats["skipped"] += len(sites) - len(good)
    if good:
        new = rewrite(text, good, serial)
        if new != text:
            open(path, "w", encoding="latin-1").write(new)
            stats["units"] += 1
    return [(x[6], text[x[0][0]:x[0][1]][:120].replace("\n", " "), x[5]) for x in sites]


# ---- the audit: a text scan over generated units, independent of clang's AST ----
_KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "decltype", "alignof", "alignas", "static_assert",
             "catch", "noexcept", "requires", "__attribute__", "asm", "__asm__", "typeid"}
_FWD = re.compile(r'\s*static_cast<decltype\((b3o\d+_\w+)\)&&>\(\1\)\s*')
_SIDE_TXT = re.compile(r'\w\s*\(|(?<![=!<>+\-*/%&|^])=(?!=)|\+\+|--')


def _mask(text):
    """comments, string and character literals and preprocessor lines blanked (offsets kept)"""
    out, i, n = list(text), 0, len(text)
    def blank(a, b):
        for k in range(a, b):
            if out[k] != '\n':
                out[k] = ' '
    while i < n:
        c = text[i]
        if text.startswith('//', i) or (c == '#' and text[text.rfind('\n', 0, i) + 1:i].strip() == ''):
            j = i
            while j < n and text[j] != '\n':
                j += 2 if text[j] == '\\' else 1   # (a continued preprocessor line)
            blank(i, min(j, n))
            i = j
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            blank(i, j)
            i = j
        elif c in '"\'' and not (c == "'" and i and (text[i - 1].isalnum())):   # (not a digit separator 1'000)
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
            blank(i + 1, min(j, n))
            i = j + 1
        else:
            i += 1
    return ''.join(out)


def audit_unit(path):
    """[(line, callee, call text)]: calls whose text shows two or more side-effecting arguments, outside the sequenced
    forms (an argument forwarded from a Seq parameter is not one). An overestimate: function-like macros, casts and
    constructors read as calls, = in a lambda capture, ...; what remains is reviewed, not failed."""
    text = open(path, encoding="latin-1").read()
    m_text = _mask(text)
    out = []
    for m in PREFILTER.finditer(m_text):
        callee = m.group(0)[:-1].strip()
        if callee.split('::')[-1] in _KEYWORDS:
            continue
        j, d = m.end(), 1
        while j < len(m_text) and d:
            d += 1 if m_text[j] == '(' else -1 if m_text[j] == ')' else 0
            j += 1
        args, dd, cur = [], 0, ''
        for ch in m_text[m.end():j - 1]:
            if ch in '([{':
                dd += 1
            elif ch in ')]}':
                dd -= 1
            if ch == ',' and dd == 0:
                args.append(cur)
                cur = ''
            else:
                cur += ch
        args.append(cur)
        side = [a for a in args if not _FWD.fullmatch(a) and _SIDE_TXT.search(a)]
        if len(side) >= 2:
            out.append((text.count('\n', 0, m.start()) + 1, callee, ' '.join(text[m.start():j].split())[:160]))
    return out


if __name__ == "__main__":
    import sys
    if len(sys.argv) == 3 and sys.argv[1] == "--audit":
        # argorder.py --audit <units dir>: the text scan's findings, one per line (unit, line, callee, call)
        d = sys.argv[2]
        for f in sorted(x for x in os.listdir(d) if x.endswith(".cpp")):
            for line, callee, call in audit_unit(os.path.join(d, f)):
                print("%s:%d\t%s\t%s" % (f, line, callee, call))
    else:
        sys.stderr.write("usage: argorder.py --audit <units dir>\n")
        sys.exit(2)
