// b3vucheck_particles: the particle program's native form against the VU1 interpreter (perfparticles, 2026-12-16).
//
// Reads the inputs native_play / b3replay wrote with B3_PARTICLE_CAPTURE=<dir> (b3asset/particleshade.cpp
// capture_inputs: <dir>/program.bin and one NNNNNN.pcap per particle build), runs each build through ParticleVu twice --
// the game's VU1 program 0x46D750 in the b3asset interpreter (the reference) and in its native form -- and compares every
// packet: array, bank, PRIM, sprite, ALPHA_1 / TEST_1 and every vertex (position, ST, RGBA, ADC), bit for bit. Prints the
// builds, packets and vertices compared, the first difference, and both forms' time. Exit 1 on any difference.
//
//   b3vucheck_particles <capture dir> [<capture dir> ...] [--repeat n] [--nat-vif]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "b3asset/particleshade.h"

using namespace b3asset;
namespace fs = std::filesystem;

namespace {

struct Capture {
    std::string name;
    float time_override = -1e30f;
    std::vector<std::uint8_t> cam;
    std::vector<std::uint8_t> head[kParticleArrays];
    std::vector<std::uint8_t> rec[kParticleArrays][2];
    std::uint32_t cap[kParticleArrays][2] = {};
    bool present[kParticleArrays] = {}, dispatch[kParticleArrays][2] = {};
    void inputs(ParticleArrayIn in[kParticleArrays]) const {
        for (int a = 0; a < kParticleArrays; ++a) {
            in[a] = ParticleArrayIn{};
            if (!present[a]) continue;
            in[a].head = head[a].data();
            for (int b = 0; b < 2; ++b)
                if (dispatch[a][b]) in[a].bank[b] = {rec[a][b].data(), cap[a][b], true};
        }
    }
};

bool read_all(const fs::path& p, std::vector<std::uint8_t>& out) {
    std::FILE* f = std::fopen(p.string().c_str(), "rb");
    if (!f) return false;
    out.clear();
    std::uint8_t buf[65536];
    for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out.insert(out.end(), buf, buf + n);
    std::fclose(f);
    return true;
}

bool parse(const std::vector<std::uint8_t>& d, Capture& c) {
    std::size_t o = 0;
    auto need = [&](std::size_t n) { return o + n <= d.size(); };
    auto u32 = [&]() { std::uint32_t v; std::memcpy(&v, &d[o], 4); o += 4; return v; };
    if (!need(12) || std::memcmp(d.data(), "PCAP", 4) != 0) return false;
    o = 4;
    if (u32() != 1) return false;
    const std::uint32_t t = u32();
    std::memcpy(&c.time_override, &t, 4);
    if (!need(kParticleCamBytes)) return false;
    c.cam.assign(d.begin() + o, d.begin() + o + kParticleCamBytes);
    o += kParticleCamBytes;
    for (int a = 0; a < kParticleArrays; ++a) {
        if (!need(1)) return false;
        c.present[a] = d[o++] != 0;
        if (!c.present[a]) continue;
        if (!need(kParticleArrayBytes)) return false;
        c.head[a].assign(d.begin() + o, d.begin() + o + kParticleArrayBytes);
        o += kParticleArrayBytes;
        for (int b = 0; b < 2; ++b) {
            if (!need(5)) return false;
            c.dispatch[a][b] = d[o++] != 0;
            c.cap[a][b] = u32();
            if (!c.dispatch[a][b]) continue;
            const std::size_t n = particle_bank_bytes(c.cap[a][b]);
            if (!need(n)) return false;
            c.rec[a][b].assign(d.begin() + o, d.begin() + o + n);
            o += n;
        }
    }
    return o == d.size();
}

std::uint32_t bits(float f) { std::uint32_t u; std::memcpy(&u, &f, 4); return u; }

// the first difference between two runs' packets ("" none)
std::string compare(const std::vector<ParticlePacket>& a, const std::vector<ParticlePacket>& b, std::size_t& verts) {
    if (a.size() != b.size()) return "packet count " + std::to_string(a.size()) + " / " + std::to_string(b.size());
    for (std::size_t k = 0; k < a.size(); ++k) {
        const ParticlePacket &x = a[k], &y = b[k];
        const std::string at = "packet " + std::to_string(k);
        if (x.array != y.array || x.bank != y.bank) return at + ": array / bank";
        if (x.prim != y.prim || x.sprite != y.sprite) return at + ": PRIM";
        if (x.alpha != y.alpha || x.test != y.test || x.has_alpha != y.has_alpha || x.has_test != y.has_test) return at + ": ALPHA / TEST";
        if (x.v.size() != y.v.size()) return at + ": vertex count " + std::to_string(x.v.size()) + " / " + std::to_string(y.v.size());
        for (std::size_t i = 0; i < x.v.size(); ++i) {
            const ParticleVertex &p = x.v[i], &q = y.v[i];
            for (int l = 0; l < 3; ++l)
                if (bits(p.pos[l]) != bits(q.pos[l])) {
                    char b[160];
                    std::snprintf(b, sizeof b, ": position (%.9g %.9g %.9g) / (%.9g %.9g %.9g), RGBA %u/%u ST %.6g/%.6g", p.pos[0], p.pos[1], p.pos[2],
                                  q.pos[0], q.pos[1], q.pos[2], p.rgba[3], q.rgba[3], p.s, q.s);
                    return at + " vertex " + std::to_string(i) + b;
                }
            if (bits(p.s) != bits(q.s) || bits(p.t) != bits(q.t)) return at + " vertex " + std::to_string(i) + ": ST";
            if (std::memcmp(p.rgba, q.rgba, 4) != 0) return at + " vertex " + std::to_string(i) + ": RGBA";
            if (p.adc != q.adc) return at + " vertex " + std::to_string(i) + ": ADC";
        }
        verts += x.v.size();
    }
    return {};
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<fs::path> dirs;
    int repeat = 1;
    bool nat_vif = false;   // --nat-vif: the generated program through the VIF stream too (the direct writes' timing)
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--repeat" && i + 1 < argc) repeat = std::max(1, std::atoi(argv[++i]));
        else if (a == "--nat-vif") nat_vif = true;
        else dirs.emplace_back(a);
    }
    if (dirs.empty()) {
        std::fprintf(stderr, "usage: b3vucheck_particles <capture dir> [...] [--repeat n]\n");
        return 2;
    }
    std::size_t builds = 0, packets = 0, verts = 0;
    double t_ref = 0, t_nat = 0;
    int bad = 0;
    for (const fs::path& dir : dirs) {
        std::vector<std::uint8_t> image;
        if (!read_all(dir / "program.bin", image)) { std::fprintf(stderr, "%s: no program.bin\n", dir.string().c_str()); return 2; }
        ParticleVu ref, nat;
        std::string why;
        if (!ref.load(image.data(), image.size(), &why) || !nat.load(image.data(), image.size(), &why)) {
            std::fprintf(stderr, "%s: program: %s\n", dir.string().c_str(), why.c_str());
            return 2;
        }
        ref.set_native(false);
        ref.set_vif_stream(true);      // (the reference: the interpreter fed through the VIF stream and its model)
        nat.set_native(true);
        nat.set_vif_stream(nat_vif);   // perfparticles2: the generated program, its inputs written directly (--nat-vif: streamed)
        if (!nat.native()) { std::fprintf(stderr, "%s: no generated program matches this image\n", dir.string().c_str()); return 2; }
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(dir))
            if (e.path().extension() == ".pcap") files.push_back(e.path());
        std::sort(files.begin(), files.end());
        for (const fs::path& f : files) {
            std::vector<std::uint8_t> d;
            Capture c;
            if (!read_all(f, d) || !parse(d, c)) { std::fprintf(stderr, "%s: not a capture\n", f.string().c_str()); ++bad; continue; }
            ParticleArrayIn in[kParticleArrays];
            c.inputs(in);
            std::vector<ParticlePacket> a, b;
            bool ok_a = true, ok_b = true;
            for (int r = 0; r < repeat; ++r) {
                a.clear();
                b.clear();
                const auto t0 = std::chrono::steady_clock::now();
                ok_a = ref.run(c.cam.data(), in, a, nullptr, &why, nullptr, nullptr, c.time_override);
                const auto t1 = std::chrono::steady_clock::now();
                ok_b = nat.run(c.cam.data(), in, b, nullptr, &why, nullptr, nullptr, c.time_override);
                const auto t2 = std::chrono::steady_clock::now();
                t_ref += std::chrono::duration<double, std::milli>(t1 - t0).count();
                t_nat += std::chrono::duration<double, std::milli>(t2 - t1).count();
            }
            ++builds;
            packets += a.size();
            if (ok_a != ok_b) { std::printf("%s: run %s / %s\n", f.string().c_str(), ok_a ? "ok" : "failed", ok_b ? "ok" : "failed"); ++bad; continue; }
            std::size_t v = 0;
            const std::string diff = compare(a, b, v);
            verts += v;
            if (!diff.empty()) {
                if (bad < 10) std::printf("%s: DIFFERENT: %s\n", f.string().c_str(), diff.c_str());
                ++bad;
            }
        }
    }
    std::printf("b3vucheck_particles: %zu builds, %zu packets, %zu vertices compared; interpreter %.2f ms, native %.2f ms per build "
                "(x%d); %s\n", builds, packets, verts, builds ? t_ref / double(builds * repeat) : 0.0,
                builds ? t_nat / double(builds * repeat) : 0.0, repeat, bad ? "FAIL" : "PASS: identical");
    return bad ? 1 : 0;
}
