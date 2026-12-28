#!/usr/bin/env python3
# vu1_aot.py -- the game's VU1 particle program as C++ (perfparticles, 2026-12-16).
#
# The particle layer (b3asset/particleshade.h) runs retail's VU1 program 0x46D750 on the game's own per-frame data; in the
# b3asset VU interpreter that was ~35 ns a pair, ~0.5-5 ms of a worker's time per rebuilt tick with particles on. This
# writes the program as straight C++ -- every loaded pair decoded here, static gotos for the branches, a switch for JR /
# JALR -- reproducing b3asset::Vu1::run with the VU1 timing (the stall model) exactly, on the same Vu1 object
# (src/b3asset/vu1_aot_rt.h has the runtime and the rules). The slot code is tools/native/vu0_aot.py's (imported: the VU0
# programs' generator, the same ops against the same interpreter); what VU1 adds is generated here: the per-pair stall
# (the VF lanes the pair reads, as Vu1::run's read_lanes; FDIV / EFU busy; WAITQ / WAITP), the commit, the VF ready
# times, XTOP / XITOP / XGKICK, JR / JALR, the 2048-pair program space.
#
#   python3 -I tools/render/vu1_aot.py --elf <SLUS_210.50> <out.cpp>
#
# The image must match tools/render/vu1_aot_images.sha256, or nothing is written (exit 1). Its output is committed
# (gen/render/vu1_aot_gen.cpp; `make vu1-aot` rewrites it): the translated program and the image's hash, no copy of the
# microcode words (ParticleVu matches the loaded image by its SHA-256 at run time).
import hashlib
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "native"))
import vu0_aot as v0   # noqa: E402

PROGRAMS = [("0046D750", 0x1980)]   # [C particleshade.h kParticleProgramBytes: the image up to the next program]


def load_textbin(d):
    """the MPG payloads of a VU1 image (a DMA chain from its start) -> (lower[2048], upper[2048], n); as
    VuMicroprogram::load_textbin (src/b3asset/vu1.cpp); the loaded pairs must be 0..n-1"""
    lower, upper, loaded = [0] * 2048, [0] * 2048, set()
    o = 0
    while o + 16 <= len(d):
        tag = struct.unpack_from("<I", d, o)[0]
        end = min(len(d), o + 16 + (tag & 0xFFFF) * 16)
        idd = (tag >> 28) & 7
        v = o + 8
        while v + 4 <= end:
            code = struct.unpack_from("<I", d, v)[0]
            v += 4
            cmd = (code >> 24) & 0x7F
            if cmd == 0x4A:
                num = ((code >> 16) & 0xFF) or 256
                addr = code & 0xFFFF
                v = (v + 7) & ~7
                for k in range(num):
                    a = (addr + k) & 2047
                    lower[a], upper[a] = struct.unpack_from("<II", d, v + 8 * k)
                    loaded.add(a)
                v += 8 * num
            elif cmd in (0, 0x10, 0x11, 0x13) or 1 <= cmd <= 7:
                pass
            else:
                sys.exit("vu1_aot: unexpected VIF code %08X" % code)
        o = o + 16 + (tag & 0xFFFF) * 16
        if idd in (6, 7):
            break
    n = len(loaded)
    if loaded != set(range(n)):
        sys.exit("vu1_aot: the loaded pairs are not 0..%d" % (n - 1))
    return lower, upper, n


def check_hash(name, lower, upper, n):
    known = {}
    for line in open(os.path.join(HERE, "vu1_aot_images.sha256")):
        f = line.split()
        if f and not f[0].startswith("#"):
            known[f[0]] = (int(f[1]), f[2])
    words = b"".join(lower[p].to_bytes(4, "little") + upper[p].to_bytes(4, "little") for p in range(n))
    got = (n, hashlib.sha256(words).hexdigest())
    if known.get(name) != got:
        sys.exit("vu1_aot: image %s: %d pairs, sha256 %s; expected %s (tools/render/vu1_aot_images.sha256): not retail's "
                 "SLUS-21050 image" % (name, got[0], got[1], known.get(name)))
    return got[1]


def stall_reads(up, lo):
    """Vu1::run's stall inputs for a pair: [(VF reg, lane)], and the waits ('fdiv', 'efu', 'waitq', 'waitp')"""
    reads, waits = [], []
    udest = (up >> 21) & 0xF
    uft, ufs = (up >> 16) & 31, (up >> 11) & 31
    uop = up & 0x3F
    uop2 = (((up >> 6) & 0x1F) << 2) | (up & 3)

    def rl(reg, mask):
        if reg == 0:
            return
        for l in range(4):
            if (mask >> (3 - l)) & 1:
                reads.append((reg, l))

    if uop < 0x3C:
        if uop < 0x1C:
            rl(ufs, udest)
            rl(uft, 8 >> (uop & 3))
        elif uop == 0x2E:
            rl(ufs, 0xE)
            rl(uft, 0xE)
        else:
            rl(ufs, udest)
            if uop >= 0x28:
                rl(uft, udest)
    elif uop2 != 0x2F:
        if uop2 < 0x10 or 0x18 <= uop2 <= 0x1B:
            rl(ufs, udest)
            rl(uft, 8 >> (uop2 & 3))
        elif uop2 == 0x1F:
            rl(ufs, 0xE)
            rl(uft, 0x1)
        elif uop2 == 0x2E:
            rl(ufs, 0xE)
            rl(uft, 0xE)
        else:
            rl(ufs, udest)
            if uop2 >= 0x28:
                rl(uft, udest)
    ibit = (up >> 31) & 1
    if not ibit:
        ltype1 = (lo >> 25) == 0x40
        lop = (lo & 0x3F) if ltype1 else (lo >> 25)
        lop2 = (((lo >> 6) & 0x1F) << 2) | (lo & 3)
        ldest = (lo >> 21) & 0xF
        lit, lis = (lo >> 16) & 31, (lo >> 11) & 31
        lfsf, lftf = (lo >> 21) & 3, (lo >> 23) & 3
        if ltype1 and lop >= 0x3C:
            if lop2 in (0x30, 0x31):
                rl(lis, 0xF)
            elif lop2 in (0x35, 0x37):
                rl(lis, ldest)
            elif lop2 == 0x38:
                rl(lis, 8 >> lfsf)
                rl(lit, 8 >> lftf)
                waits.append("fdiv")
            elif lop2 == 0x39:
                rl(lit, 8 >> lftf)
                waits.append("fdiv")
            elif lop2 == 0x3A:
                rl(lis, 8 >> lfsf)
                rl(lit, 8 >> lftf)
                waits.append("fdiv")
            elif lop2 == 0x3B:
                waits.append("waitq")
            elif lop2 == 0x3C:
                rl(lis, 8 >> lfsf)
            elif lop2 == 0x7B:
                waits.append("waitp")
            elif 0x70 <= lop2 <= 0x7E:
                rl(lis, 0xF)
                waits.append("efu")
        elif not ltype1 and lop == 0x01:
            rl(lis, ldest)
    return reads, waits


def lower_vu1(pc, lo, up):
    """-> (lower-phase lines, writeback lines, branch, kick). branch: None, ('static', cond expr or None, target) or
    ('jr', None, None) (the target in jt); kick: the pair XGKICKs (its address in xga)"""
    ibit = (up >> 31) & 1
    ltype1 = (lo >> 25) == 0x40
    lop = (lo & 0x3F) if ltype1 else (lo >> 25)
    lop2 = (((lo >> 6) & 0x1F) << 2) | (lo & 3)
    lit, lis = (lo >> 16) & 31, (lo >> 11) & 31
    if not ibit and ltype1 and lop >= 0x3C and lop2 in (0x68, 0x69):   # XTOP, XITOP
        src = "top" if lop2 == 0x68 else "itop"
        return (["const std::uint16_t lv = static_cast<std::uint16_t>(%s & 0x3FFu);" % src],
                ["rt.write_vi(%d, lv, true);" % lit], None, False)
    if not ibit and ltype1 and lop >= 0x3C and lop2 == 0x6C:   # XGKICK: delivered after the writebacks
        return (["xga = c.vi[%d];" % (lis & 15)], [], None, True)
    if not ibit and not ltype1 and lop in (0x24, 0x25):   # JR, JALR
        run = ["jt = c.vi[%d] & 2047u;" % (lis & 15)]
        wb = []
        if lop == 0x25:
            run.append("const std::uint16_t lv = static_cast<std::uint16_t>(%du);" % ((pc + 2) & 0xFFFF))
            wb.append("rt.write_vi(%d, lv, true);" % lit)
        return run, wb, ("jr", None, None), False
    run, wb, br = v0.lower_slot(pc, lo, up)
    if br:   # the VU0 generator masks targets to its 512 pairs: VU1's 2048
        br = ("static", None if br[0] == "always" else "taken", (pc + 1 + v0.s11(lo)) & 2047)
    if not ibit and ltype1 and lop >= 0x3C:
        if lop2 in (0x38, 0x39, 0x3A):
            run.append("rt.fdiv = rt.qr;")   # Vu1::run: fdiv_busy_ = q_ready_
        elif lop2 in (0x78, 0x79, 0x7A):
            run.append("rt.efu = rt.pr;")    # efu_busy_ = p_ready_
    return run, wb, br, False


_VF_STORE = re.compile(r"store4v?<(\d+)u>\(c\.vf\[(\d+)\]")


def ready_lines(lines):
    """the VF lanes a writeback stores -> their ready time (Vu1::run: vf_ready_ = now + 4)"""
    out = []
    for line in lines:
        for m in _VF_STORE.finditer(line):
            mask, reg = int(m.group(1)), int(m.group(2))
            for l in range(4):
                if (mask >> l) & 1:
                    out.append("rt.rdy[%d][%d] = now + 4;" % (reg, l))
    return out


READS_STATUS = {}   # program name -> its STATUS is read (live_pushes_vu1): the check compares all of it then


def live_pushes_vu1(n, dec, branches, ebits):
    """perfp3: the pairs whose flag push can be the MAC a read sees (see gen_program); all of them when STATUS is read"""
    ok = {p: d for p, d in dec.items() if isinstance(d, tuple)}
    push = {p: any("rt.push_flags" in x for x in d[1]) for p, d in ok.items()}
    mac_read = {p: any("c.mac" in x for x in d[2]) for p, d in ok.items()}
    if any("c.status" in x for d in ok.values() for x in d[0] + d[1] + d[2] + d[3]):
        return {p for p, v in push.items() if v}, True
    succ = {}
    for p in range(n):
        if p not in ok:
            succ[p] = []
        elif p > 0 and ebits.get(p - 1):
            succ[p] = [-1]
        elif p > 0 and branches.get(p - 1):
            b = branches[p - 1]
            succ[p] = list(range(n)) + [p + 1] if b[0] == "jr" else [b[2], p + 1]
        else:
            succ[p] = [p + 1]
        succ[p] = [q if q == -1 or q < n else -1 for q in succ[p]]
    live = set()
    for q in range(n):
        if not push.get(q):
            continue
        stack = [(x, -1) for x in succ[q]]   # (pc, pairs since the first later push, -1: none yet)
        seen = set()
        found = False
        while stack and not found:
            pc, b = stack.pop()
            if (pc, b) in seen:
                continue
            seen.add((pc, b))
            if pc == -1:
                found = b == -1
                continue
            if mac_read.get(pc) and b < 4:
                found = True
                continue
            nb = b + 1 if b >= 0 else (1 if push.get(pc) else -1)
            if nb >= 4:
                continue
            for x in succ[pc]:
                stack.append((x, nb))
        if found:
            live.add(q)
    print("vu1_aot: %d flag pushes, %d kept (%d MAC-reading pairs)" % (sum(push.values()), len(live), sum(mac_read.values())), file=sys.stderr)
    return live, False


def gen_program(name, lower, upper, n):
    out = []
    W = lambda x: out.append(v0.nowify(x))
    dec, branches, ebits = {}, {}, {}
    for p in range(n):
        lo, up = lower[p], upper[p]
        try:
            v0._CUR.clear()
            v0._CUR["eff"] = []
            uc, uw = v0.upper_slot(up)
            v0._CUR.clear()
            v0._CUR["eff"] = []
            lr, lw, br, kick = lower_vu1(p, lo, up)
        except v0.Unsupported as ex:
            dec[p] = ex
            branches[p] = None
            ebits[p] = 0
            continue
        uc = [x.replace("<@CL@>", "") for x in uc]   # every operand clamped (the VU0 programs' safe form)
        dec[p] = (uc, uw, lr, lw, br, kick, stall_reads(up, lo))
        branches[p] = br
        ebits[p] = (up >> 30) & 1
    # perfp3 (audit §2.4, 2026-12-17): the flag pushes nobody can observe left out (the interpreter's MAC unchanged
    # wherever it is read). VU1 stalls: a push can be visible fewer than 4 pairs later (cycles run ahead of pairs), so
    # a push is kept unless, on every path from it, a later push lies at least 4 pairs (so at least 4 cycles) before
    # each MAC read and before the run's end (the settled MAC, which the next run starts with). JR / JALR may go
    # anywhere; a program that reads STATUS keeps them all.
    live, reads_status = live_pushes_vu1(n, dec, branches, ebits)
    # (2026-12-17: the check's STATUS relaxed only for a program that reads none -- recorded per program in the
    # table; a program that reads STATUS keeps every push and is compared whole)
    assert not reads_status or all(p in live for p, d in dec.items() if isinstance(d, tuple) and any("rt.push_flags" in x for x in d[1]))
    READS_STATUS[name] = reads_status
    W("bool run_%s(Vu1& c, std::uint32_t pc, std::uint32_t top, std::uint32_t itop, const Vu1::KickFn& on_kick, "
      "std::string* why, std::uint64_t max_cycles) {" % name)
    W("    (void)top; (void)itop;")
    W("    b3host::Ps2FloatEnv env;   // fr / fr4: the hardware float unit under the PS2 environment (b3fp::ref's results)")
    W("    Rt rt(c);")
    W("    std::uint64_t now = Vu1AotAccess::cycle(c);")
    W("    const std::uint64_t start = now;")
    W("    V4 A = fr4::v4_load(c.acc);")
    W("    const std::uint64_t fb = rt.flag_commits; (void)fb;")
    W("    bool bp = false, ending = false;")
    W("    std::uint32_t bt = 0;")
    W("    auto fail = [&](const char* what) { rt.save(now); fr4::v4_store(c.acc, A); if (why) *why = what; return false; };")
    W("    switch (pc & 2047u) {")
    for p in range(n):
        W("    case %d: goto P%d;" % (p, p))
    W('    default: return fail("vu1 aot: an entry outside the program");')
    W("    }")
    W("jump:")
    W("    switch (bt) {")
    for p in range(n):
        W("    case %d: goto P%d;" % (p, p))
    W('    default: return fail("vu1 aot: a jump outside the program");')
    W("    }")
    for p in range(n):
        W("P%d: {" % p)
        W('    if (now - start > max_cycles) return fail("cycle limit");')
        d = dec[p]
        if not isinstance(d, tuple):
            W('    return fail("vu1 aot: %s pair %d: %s (the interpreter refuses it too)");' % (name, p, d))
            W("}")
            continue
        uc, uw, lr, lw, br, kick, (reads, waits) = d
        if p not in live:
            uw = [x for x in uw if "rt.push_flags" not in x]   # (perfp3: a push no read can see)
        if reads or waits:
            W("    {")
            W("        std::uint64_t need = now;")
            for reg, l in sorted(set(reads)):
                W("        if (rt.rdy[%d][%d] > need) need = rt.rdy[%d][%d];" % (reg, l, reg, l))
            if "fdiv" in waits:
                W("        if (rt.fdiv > need) need = rt.fdiv;")
            if "efu" in waits:
                W("        if (rt.efu > need) need = rt.efu;")
            if "waitq" in waits:
                W("        if (rt.qp && rt.qr > need) need = rt.qr;")
            if "waitp" in waits:
                W("        if (rt.pp && rt.pr > need) need = rt.pr;")
            W("        rt.stalled = need > now;")
            W("        if (rt.stalled) { c.stats.stall_cycles += need - now; now = need; }")
            W("    }")
        else:
            W("    rt.stalled = false;")
        W("    rt.commit(now);")
        W("    ++c.stats.pairs;")
        if br and br[1] == "taken":
            W("    bool taken = false;")
        if kick:
            W("    std::uint32_t xga = 0;")
        if br and br[0] == "jr":
            W("    std::uint32_t jt = 0;")
        for l in uc:
            W("    " + l)
        if lr or lw:
            W("    {")
            for l in lr + lw + ready_lines(lw):
                W("        " + l)
            W("    }")
        for l in uw + ready_lines(uw):
            W("    " + l)
        if kick:
            W("    ++c.stats.xgkicks;")
            W("    if (on_kick) { b3host::DefaultFloatEnv host_env; on_kick(xga & 1023u); }   // (the callback in the host's own environment, as the interpreter calls it)")
        W("    ++now;")
        W("    ++c.stats.cycles;")
        nxt = (p + 1) & 2047
        W("    if (ending) { c.tpc = bp ? bt : %du; rt.save(now); fr4::v4_store(c.acc, A); return true; }" % nxt)
        if ebits[p]:
            W("    ending = true;")
        prev = branches.get(p - 1) if p > 0 else None
        if prev:
            if prev[0] == "jr":
                W("    if (bp) { bp = false; goto jump; }")
            else:
                W("    if (bp) { bp = false; goto P%d; }" % prev[2])
        if br:
            if br[0] == "jr":
                W("    bp = true; bt = jt;")
            elif br[1] == "taken":
                W("    if (taken) { bp = true; bt = %du; }" % br[2])
            else:
                W("    bp = true; bt = %du;" % br[2])
        if nxt >= n:
            W('    return fail("vu1 aot: %s ran past its last pair");' % name)
        W("}")
    W("}")
    return "\n".join(out)


def main():
    args = sys.argv[1:]
    if len(args) != 3 or args[0] != "--elf":
        sys.exit("usage: vu1_aot.py --elf <SLUS_210.50> <out.cpp>")
    elf = open(args[1], "rb").read()
    out_path = args[2]
    parts = ["// GENERATED by tools/render/vu1_aot.py from retail's VU1 particle program (tools/render/vu1_aot_images.sha256);",
             "// do not edit. Regenerate: make vu1-aot VU1_AOT_ELF=<SLUS_210.50>.",
             '#include "../../src/b3asset/vu1_aot_rt.h"', "", "namespace b3asset::vu1aot {", "namespace {"]
    table = []
    for name, size in PROGRAMS:
        lower, upper, n = load_textbin(v0.elf_bytes_at(elf, int(name, 16), size))
        digest = check_hash(name, lower, upper, n)
        parts.append(gen_program(name, lower, upper, n))
        table.append('{"%s", %du, "%s", run_%s, %s}' % (name, n, digest, name, "true" if READS_STATUS[name] else "false"))
    parts.append("const Program kPrograms[] = {%s};" % ", ".join(table))
    parts.append("}  // namespace")
    parts.append("const Program* programs(unsigned* n) { *n = %d; return kPrograms; }" % len(table))
    parts.append("}  // namespace b3asset::vu1aot")
    text = "\n".join(parts) + "\n"
    tmp = out_path + ".tmp"
    with open(tmp, "w") as f:
        f.write(text)
    os.replace(tmp, out_path)


if __name__ == "__main__":
    main()
