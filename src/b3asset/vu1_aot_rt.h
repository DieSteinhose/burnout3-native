// vu1_aot_rt.h -- the runtime of the generated VU1 particle program (perfparticles, 2026-12-16; tools/render/vu1_aot.py).
//
// The generated code (gen/render/vu1_aot_gen.cpp, committed; `make vu1-aot` regenerates it) is the game's VU1 program
// 0x46D750 translated pair by pair into C++, reproducing b3asset::Vu1::run (src/b3asset/vu1.cpp) with its VU1 timing --
// the stall model -- exactly, on the same Vu1 object (its registers and its timing state carry over between runs, as the
// interpreter's do between the MSCNTs of one ParticleVu::run):
//   - each pair first waits for the VF lanes it reads (ready 4 cycles after a write), a busy FDIV / EFU, WAITQ / WAITP;
//     then commits what became visible at its cycle (MAC / STATUS and CLIP 4 cycles after their op, Q 7 / 13, P 12 / 18);
//     then the upper slot is computed from the pre-pair state, the lower slot runs (stores at once), the lower VF result,
//     the VI writes and the upper result are written (upper wins), the flags / CLIP are queued, XGKICK is delivered;
//   - a conditional branch reading a VI written by the pair just before sees the value from before (Vu1's branch_vi),
//     unless the branch pair stalled or sits in a delay slot;
//   - E bit: the next pair runs, then the run ends (TPC: the pair after, or a pending branch's target).
// The slot code is tools/native/vu0_aot.py's (the VU0 programs' generator: the same ops, proven against the same
// interpreter); the arithmetic is b3fp::vufast / vufast4 under Ps2FloatEnv, each value bit for bit b3fp::ref's (the
// interpreter's). ParticleVu runs the generated program when the loaded image's SHA-256 is the one it was made from
// (B3_PARTICLES_VU=interp: the interpreter); tools/render/b3vucheck_particles compares the two on captured builds.
#ifndef B3ASSET_VU1_AOT_RT_H
#define B3ASSET_VU1_AOT_RT_H

#include "b3asset/vu1.h"
#include "b3host/fenv.h"
#include "../native/vu0_aot_rt.h"   // the lane helpers and fr / fr4 (read only: the VU0 programs' runtime)

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace b3asset {

// Vu1's private state, for the generated program (a friend of Vu1)
struct Vu1AotAccess {
    static std::uint64_t& cycle(Vu1& v) { return v.cycle_; }
    static std::uint64_t (&ready(Vu1& v))[32][4] { return v.vf_ready_; }
    static std::vector<Vu1::PendingFlags>& pflags(Vu1& v) { return v.pflags_; }
    static std::vector<Vu1::PendingClip>& pclip(Vu1& v) { return v.pclip_; }
    static std::vector<Vu1::ViWrite>& vi_hist(Vu1& v) { return v.vi_hist_; }
    static bool& q_pending(Vu1& v) { return v.q_pending_; }
    static bool& p_pending(Vu1& v) { return v.p_pending_; }
    static std::uint64_t& q_ready(Vu1& v) { return v.q_ready_; }
    static std::uint64_t& p_ready(Vu1& v) { return v.p_ready_; }
    static std::uint64_t& fdiv_busy(Vu1& v) { return v.fdiv_busy_; }
    static std::uint64_t& efu_busy(Vu1& v) { return v.efu_busy_; }
    static std::uint32_t& q_next(Vu1& v) { return v.q_next_; }
    static std::uint32_t& p_next(Vu1& v) { return v.p_next_; }
    static std::uint32_t& q_status(Vu1& v) { return v.q_status_; }
    static std::uint64_t& flag_commits(Vu1& v) { return v.pflag_commits_; }
    static VuMemory& mem(Vu1& v) { return v.mem_; }
};

namespace vu1aot {

using namespace b3native::vu0aot;   // V4, v4_*, store4*, mac4, lane_mac, mac_to_status, ftoi, itof, fr, fr4

// The run's timing state: the Vu1's, its queues as small rings for the run (put back at its end)
struct Rt {
    Vu1& v;
    std::uint32_t* mem;
    std::uint64_t (&rdy)[32][4];
    bool stalled = false;
    // pending flags / CLIP: ready times increase (one push a pair, cycles only grow), at most 5 waiting at once
    struct Flag { std::uint64_t ready; std::uint32_t mac, status; };
    struct Clip { std::uint64_t ready; std::uint32_t bits; };
    Flag fl[8];
    Clip cl[8];
    unsigned fl_head = 0, fl_n = 0, cl_head = 0, cl_n = 0;
    struct ViWrite { std::uint64_t cycle; std::uint8_t reg; std::uint16_t before; bool eligible; };
    ViWrite vh[8];
    unsigned nvh = 0;
    // Q / P, the FDIV / EFU units (the names the slot code uses)
    bool qp, pp;
    std::uint64_t qr, pr, fdiv, efu;
    std::uint32_t qn, qs, pn;
    std::uint64_t flag_commits;

    explicit Rt(Vu1& vu) : v(vu), mem(Vu1AotAccess::mem(vu).w), rdy(Vu1AotAccess::ready(vu)) {
        for (const auto& f : Vu1AotAccess::pflags(vu)) fl[(fl_head + fl_n++) & 7] = {f.ready, f.mac, f.status};
        for (const auto& k : Vu1AotAccess::pclip(vu)) cl[(cl_head + cl_n++) & 7] = {k.ready, k.bits};
        for (const auto& w : Vu1AotAccess::vi_hist(vu)) vh[nvh++] = {w.cycle, w.reg, w.before, w.eligible};
        qp = Vu1AotAccess::q_pending(vu);
        pp = Vu1AotAccess::p_pending(vu);
        qr = Vu1AotAccess::q_ready(vu);
        pr = Vu1AotAccess::p_ready(vu);
        fdiv = Vu1AotAccess::fdiv_busy(vu);
        efu = Vu1AotAccess::efu_busy(vu);
        qn = Vu1AotAccess::q_next(vu);
        pn = Vu1AotAccess::p_next(vu);
        qs = Vu1AotAccess::q_status(vu);
        flag_commits = Vu1AotAccess::flag_commits(vu);
    }
    // the state back into the Vu1 (the end of the run, or a failure)
    void save(std::uint64_t now) {
        Vu1AotAccess::cycle(v) = now;
        auto& pf = Vu1AotAccess::pflags(v);
        pf.clear();
        for (unsigned k = 0; k < fl_n; ++k) { const Flag& f = fl[(fl_head + k) & 7]; pf.push_back({f.ready, f.mac, f.status}); }
        auto& pc = Vu1AotAccess::pclip(v);
        pc.clear();
        for (unsigned k = 0; k < cl_n; ++k) { const Clip& c = cl[(cl_head + k) & 7]; pc.push_back({c.ready, c.bits}); }
        auto& h = Vu1AotAccess::vi_hist(v);
        h.clear();
        for (unsigned k = 0; k < nvh; ++k) h.push_back({vh[k].cycle, vh[k].reg, vh[k].before, vh[k].eligible});
        Vu1AotAccess::q_pending(v) = qp;
        Vu1AotAccess::p_pending(v) = pp;
        Vu1AotAccess::q_ready(v) = qr;
        Vu1AotAccess::p_ready(v) = pr;
        Vu1AotAccess::fdiv_busy(v) = fdiv;
        Vu1AotAccess::efu_busy(v) = efu;
        Vu1AotAccess::q_next(v) = qn;
        Vu1AotAccess::p_next(v) = pn;
        Vu1AotAccess::q_status(v) = qs;
        Vu1AotAccess::flag_commits(v) = flag_commits;
    }

    std::uint32_t* qw(std::uint32_t a) { return mem + (a & 1023u) * 4; }
    void commit_q() {
        v.Q = qn;
        v.status = (v.status & ~0x30u) | qs | (qs << 6);
        qp = false;
    }
    // Vu1::commit
    void commit(std::uint64_t now) {
        while (fl_n && fl[fl_head].ready <= now) {
            const Flag& f = fl[fl_head];
            v.mac = f.mac;
            v.status = (v.status & ~0xFu) | f.status | (f.status << 6);
            ++flag_commits;
            fl_head = (fl_head + 1) & 7;
            --fl_n;
        }
        while (cl_n && cl[cl_head].ready <= now) {
            v.clip = ((v.clip << 6) | cl[cl_head].bits) & 0xFFFFFFu;
            cl_head = (cl_head + 1) & 7;
            --cl_n;
        }
        if (qp && qr <= now) commit_q();
        if (pp && pr <= now) { v.P = pn; pp = false; }
    }
    void push_flags(std::uint64_t now, std::uint32_t m) {
        fl[(fl_head + fl_n) & 7] = {now + 4, m, mac_to_status(m)};
        ++fl_n;
    }
    void push_clip(std::uint64_t now, std::uint32_t bits) {
        cl[(cl_head + cl_n) & 7] = {now + 4, bits};
        ++cl_n;
    }
    void clear_clip() { cl_n = 0; }
    void write_vi(std::uint64_t now, int r, std::uint16_t val, bool eligible) {
        r &= 15;
        if (r == 0) return;
        if (nvh == 8) {
            for (unsigned k = 0; k + 1 < 8; ++k) vh[k] = vh[k + 1];
            --nvh;
        }
        vh[nvh++] = {now, std::uint8_t(r), v.vi[r], eligible};
        v.vi[r] = val;
    }
    // Vu1::run's branch_vi
    std::uint16_t branch_vi(std::uint64_t now, int r, bool in_delay) {
        r &= 15;
        std::uint16_t val = v.vi[r];
        if (r == 0 || stalled || in_delay || nvh == 0) return val;
        const ViWrite& n = vh[nvh - 1];
        if (n.cycle + 1 != now || n.reg != r || !n.eligible) return val;
        for (unsigned k = nvh; k-- > 0;) {
            if (now - vh[k].cycle > 4) break;
            if (vh[k].reg == r) {
                if (!vh[k].eligible) break;
                val = vh[k].before;
            }
        }
        if (val != v.vi[r]) ++v.stats.branch_vi_backup;
        return val;
    }
    void flag_read(std::uint64_t base) { if (flag_commits == base) ++v.stats.flag_reads_prelaunch; }
    std::uint32_t qread() { if (qp) ++v.stats.q_read_pending; return v.Q; }
};

// B3_PARTICLES_VU=check (dev): `to` gets `from`'s whole state (registers, timing state; its own memory stays its own),
// and the first difference between two units' states and memories as text ("" none)
inline void copy_state(Vu1& to, Vu1& from) {
    std::memcpy(to.vf, from.vf, sizeof to.vf);
    std::memcpy(to.vi, from.vi, sizeof to.vi);
    std::memcpy(to.acc, from.acc, sizeof to.acc);
    to.I = from.I; to.Q = from.Q; to.P = from.P; to.R = from.R;
    to.mac = from.mac; to.status = from.status; to.clip = from.clip; to.tpc = from.tpc;
    Vu1AotAccess::cycle(to) = Vu1AotAccess::cycle(from);
    std::memcpy(Vu1AotAccess::ready(to), Vu1AotAccess::ready(from), sizeof(std::uint64_t) * 128);
    Vu1AotAccess::pflags(to) = Vu1AotAccess::pflags(from);
    Vu1AotAccess::pclip(to) = Vu1AotAccess::pclip(from);
    Vu1AotAccess::vi_hist(to) = Vu1AotAccess::vi_hist(from);
    Vu1AotAccess::q_pending(to) = Vu1AotAccess::q_pending(from);
    Vu1AotAccess::p_pending(to) = Vu1AotAccess::p_pending(from);
    Vu1AotAccess::q_ready(to) = Vu1AotAccess::q_ready(from);
    Vu1AotAccess::p_ready(to) = Vu1AotAccess::p_ready(from);
    Vu1AotAccess::fdiv_busy(to) = Vu1AotAccess::fdiv_busy(from);
    Vu1AotAccess::efu_busy(to) = Vu1AotAccess::efu_busy(from);
    Vu1AotAccess::q_next(to) = Vu1AotAccess::q_next(from);
    Vu1AotAccess::p_next(to) = Vu1AotAccess::p_next(from);
    Vu1AotAccess::q_status(to) = Vu1AotAccess::q_status(from);
    Vu1AotAccess::flag_commits(to) = Vu1AotAccess::flag_commits(from);
}
inline std::string compare_state(Vu1& a, Vu1& b, bool reads_status) {   // reads_status: the program's (Program::reads_status)
    char t[160];
    for (int r = 0; r < 32; ++r)
        for (int l = 0; l < 4; ++l)
            if (a.vf[r][l] != b.vf[r][l]) { std::snprintf(t, sizeof t, "vf%d[%d] %08X / %08X", r, l, a.vf[r][l], b.vf[r][l]); return t; }
    for (int r = 0; r < 16; ++r)
        if (a.vi[r] != b.vi[r]) { std::snprintf(t, sizeof t, "vi%d %04X / %04X", r, a.vi[r], b.vi[r]); return t; }
    for (int l = 0; l < 4; ++l)
        if (a.acc[l] != b.acc[l]) { std::snprintf(t, sizeof t, "acc[%d] %08X / %08X", l, a.acc[l], b.acc[l]); return t; }
    if (a.I != b.I || a.Q != b.Q || a.P != b.P || a.R != b.R) { std::snprintf(t, sizeof t, "I/Q/P/R %08X %08X %08X %08X / %08X %08X %08X %08X", a.I, a.Q, a.P, a.R, b.I, b.Q, b.P, b.R); return t; }
    // (perfp3: STATUS's Z S U O and their sticky copies are not kept up by the pushes no read can see -- the program
    // reads no STATUS and the particle layer neither: its I / D bits and their sticky copies compared, as VU0's check)
    const std::uint32_t kStatusKept = reads_status ? 0xFFFu : 0x30u | 0xC00u;
    if (a.mac != b.mac || (a.status & kStatusKept) != (b.status & kStatusKept) || a.clip != b.clip) { std::snprintf(t, sizeof t, "mac/status/clip %X %X %X / %X %X %X", a.mac, a.status, a.clip, b.mac, b.status, b.clip); return t; }
    if (a.tpc != b.tpc) { std::snprintf(t, sizeof t, "tpc %u / %u", a.tpc, b.tpc); return t; }
    if (Vu1AotAccess::cycle(a) != Vu1AotAccess::cycle(b)) { std::snprintf(t, sizeof t, "cycle %llu / %llu", (unsigned long long)Vu1AotAccess::cycle(a), (unsigned long long)Vu1AotAccess::cycle(b)); return t; }
    if (Vu1AotAccess::pflags(a).size() != Vu1AotAccess::pflags(b).size()) return "pending flags";
    if (Vu1AotAccess::q_pending(a) != Vu1AotAccess::q_pending(b) || Vu1AotAccess::q_next(a) != Vu1AotAccess::q_next(b)) return "pending Q";
    const VuMemory &ma = Vu1AotAccess::mem(a), &mb = Vu1AotAccess::mem(b);
    for (int k = 0; k < 4096; ++k)
        if (ma.w[k] != mb.w[k]) { std::snprintf(t, sizeof t, "memory qw %d lane %d %08X / %08X", k / 4, k % 4, ma.w[k], mb.w[k]); return t; }
    return {};
}

// One generated program: the image's loaded pairs and their SHA-256 (as tools/native/vu0_aot.py's), and its run, which
// has Vu1::run's arguments and results
struct Program {
    const char* name;
    std::uint32_t pairs;
    const char* sha256;
    bool (*run)(Vu1& v, std::uint32_t pc, std::uint32_t top, std::uint32_t itop, const Vu1::KickFn& on_kick, std::string* why,
                std::uint64_t max_cycles);
    // perfp3: the generator found a STATUS read in the program (then no flag push was left out, and compare_state
    // compares all of STATUS); false: the pushes no read can see were left out, STATUS's Z S U O are not kept up
    bool reads_status;
};
const Program* programs(unsigned* n);   // gen/render/vu1_aot_gen.cpp

}  // namespace vu1aot
}  // namespace b3asset

#endif
