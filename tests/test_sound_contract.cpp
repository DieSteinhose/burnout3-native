// test_sound_contract.cpp -- batch C (soundc), step C1: a recorded sound contract (src/audio/sound_contract.h,
// B3NATIVE_SOUND_CONTRACT) replayed offline into a fresh engine -- RwaIop with the SPU2-equivalent mixer, and B3ROUTE
// beside it when the recording had it -- whose own contract, written with the same writer, must equal the recording
// line for line: the same replies with the same data at the same sample times, the same B3ROUTE command 6, the same
// disc requests, the same next event times.
//
//   build/test_sound_contract <contract.gz> [--mixer impl|stub|split|split-check] [--lazy] [--pcm]
//     --mixer  impl (default): the SPU2-equivalent mixer on one thread; split: the game thread's control mode and the
//              full mixer on its own thread (spu2_split.h); split-check: both on this thread, the control state compared
//              with the full mixer's at every run() (a difference ends the run, exit 3); stub: no sound (fails: it does
//              not model the access IRQs)
//     --lazy   the control mode evaluated lazily (soundc C3, spu2_lazy.cpp; B3_SOUND_MODEL=lazy in the game)
//     --enhanced  SOUND OUTPUT Enhanced (soundc C6a; split mixers): the contract must not change, the PCM does
//     --original  SOUND OUTPUT Original (the hardware's clamp, no limiter)
//     --raw <file>  the mixed output written as raw s16 stereo 48 kHz (pcm_tolerance's input)
//     --pcm    also print the mixed output's frame count and FNV-1a 64 (a mixer variant's output against another's)
//   B3_GAME_DIR (default data/game): the disc folder or image, for IOP/LIBSD.IRX's reverb presets; the files the
//   executor read are re-read from the host paths the recording resolved them to.
// Last line "test_sound_contract: PASS <lines> lines equal ..." or "test_sound_contract: FAIL line <n> ..."; exit 0 / 1.
// Not in `make test` (it needs a recorded contract): `make test_sound_contract CONTRACT=<file>`.
#include "../src/audio/b3route.h"
#include "../src/audio/sound_contract.h"
#include "../src/audio/spu2_mixer_impl.h"
#include "../src/audio/spu2_split.h"
#include "../src/audio/spu2_stub_mixer.h"
#include "../src/native/rwa_iop.h"

#include "b3asset/discfs.h"

#include <zlib.h>
#if defined(__linux__)
#include <sys/resource.h>
#endif

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

// a gzip (or plain) text file, line by line
struct Lines {
    gzFile f = nullptr;
    std::string line;
    std::uint64_t n = 0;
    explicit Lines(const char* path) : f(gzopen(path, "rb")) {}
    ~Lines() { if (f) gzclose(f); }
    bool next() {
        line.clear();
        char buf[65536];
        for (;;) {
            if (!gzgets(f, buf, sizeof buf)) return !line.empty() && (++n, true);
            line += buf;
            if (!line.empty() && line.back() == '\n') {
                line.pop_back();
                ++n;
                return true;
            }
        }
    }
};

std::vector<std::uint8_t> unhex(const std::string& s) {
    std::vector<std::uint8_t> v;
    if (s == "-") return v;
    v.resize(s.size() / 2);
    auto d = [](char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; };
    for (std::size_t k = 0; k < v.size(); ++k) v[k] = static_cast<std::uint8_t>(d(s[2 * k]) << 4 | d(s[2 * k + 1]));
    return v;
}
std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out;
    std::size_t a = 0;
    while (a < s.size()) {
        const std::size_t b = s.find(' ', a);
        out.push_back(s.substr(a, b == std::string::npos ? std::string::npos : b - a));
        if (b == std::string::npos) break;
        a = b + 1;
    }
    return out;
}

// the generated contract, checked against the recording as it is written
struct Checker {
    Lines rec;
    std::string pending;
    std::uint64_t lines = 0;
    std::string fail;
    explicit Checker(const char* path) : rec(path) {}
    void add(const char* t, std::size_t n) { pending.append(t, n); }
    void check() {
        std::size_t a = 0;
        for (std::size_t b; fail.empty() && (b = pending.find('\n', a)) != std::string::npos; a = b + 1) {
            const std::string got = pending.substr(a, b - a);
            ++lines;
            if (!rec.next()) fail = "the recording ends before the replay's line " + std::to_string(lines) + ": " + got.substr(0, 200);
            else if (rec.line != got)
                fail = "line " + std::to_string(rec.n) + " differs:\n  recorded: " + rec.line.substr(0, 300) + "\n  replayed: " + got.substr(0, 300);
        }
        pending.erase(0, a);
    }
};

b3audio::SoundContract* g_k = nullptr;
b3native::RwaIop* g_rwa = nullptr;
std::uint64_t now() { return g_rwa ? g_rwa->now() : 0; }

struct ReplayPlatform final : b3native::RwaIopPlatform {
    const std::uint8_t* payload = nullptr;   // the current command's payload (send_cmd reads it through read_ee)
    struct File { std::vector<std::uint8_t> data; std::uint64_t pos = 0; };
    std::map<int, File> files;
    // the disc's answers to the opens, in order: the recording's (its host path and handle; collected first)
    std::vector<std::pair<std::string, int>> opens;
    std::size_t next_open = 0;
    void read_ee(std::uint32_t, void* dst, std::uint32_t n) override { std::memcpy(dst, payload, n); }
    void write_ee(std::uint32_t a, const void* src, std::uint32_t n) override { g_k->write_ee(now(), a, src, n); }
    void reply(const std::uint32_t packet[12]) override { g_k->reply(now(), packet); }
    // opens: the recording's answer (its host path and handle); the file's bytes are re-read from that path
    int file_open(const char* name) override {
        std::string host;
        int h = -1;
        if (next_open < opens.size()) {
            host = opens[next_open].first;
            h = opens[next_open].second;
            ++next_open;
        }
        if (h > 0) {
            File f;
            if (!b3asset::disc::read_file(host, f.data)) {
                std::fprintf(stderr, "test_sound_contract: cannot read %s (the recording's file for %s)\n", host.c_str(), name);
                f.data.clear();
            }
            files[h] = std::move(f);
        }
        g_k->file_open(now(), name, host, h);
        return h;
    }
    int file_read(int h, void* dst, std::uint32_t n) override {
        int got = -1;
        if (auto it = files.find(h); it != files.end()) {
            File& f = it->second;
            const std::uint64_t left = f.pos < f.data.size() ? f.data.size() - f.pos : 0;
            const std::uint64_t k = n < left ? n : left;
            std::memcpy(dst, f.data.data() + f.pos, k);
            f.pos += k;
            got = static_cast<int>(k);
        }
        g_k->file_read(now(), h, n, got, dst);
        return got;
    }
    int file_seek(int h, std::uint32_t pos) override {
        int r = -1;
        if (auto it = files.find(h); it != files.end()) {
            it->second.pos = pos;
            r = 0;
        }
        g_k->file_seek(now(), h, pos, r);
        return r;
    }
    void file_close(int h) override {
        g_k->file_close(now(), h);
        files.erase(h);
    }
};

struct ReplayRoute final : b3native::B3RoutePlatform {
    void write_ee(std::uint32_t a, const void* src, std::uint32_t n) override { g_k->route_write_ee(now(), a, src, n); }
    void send_cmd(const std::uint32_t* packet, std::uint32_t size) override { g_k->route_cmd(now(), packet, size); }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: test_sound_contract <contract.gz> [--mixer impl|stub] [--pcm]\n");
        return 2;
    }
    const char* path = argv[1];
    std::string mixer_kind = "impl";
    bool pcm = false, lazy = false, enhanced = false, original = false;
    std::FILE* raw = nullptr;
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--mixer") && i + 1 < argc) mixer_kind = argv[++i];
        else if (!std::strcmp(argv[i], "--pcm")) pcm = true;
        else if (!std::strcmp(argv[i], "--lazy")) lazy = true;
        else if (!std::strcmp(argv[i], "--enhanced")) enhanced = true;
        else if (!std::strcmp(argv[i], "--original")) original = true;
        else if (!std::strcmp(argv[i], "--raw") && i + 1 < argc) raw = std::fopen(argv[++i], "wb");
    }
    b3audio::Spu2MixerImpl::set_lazy_default(lazy ? 1 : 0);
    ReplayPlatform pf;
    {   // first pass: the disc's answers to the opens
        Lines pre(path);
        while (pre.f && pre.next())
            if (pre.line.compare(0, 2, "F ") == 0 && pre.line.find(" o ") != std::string::npos) {
                const std::size_t bar = pre.line.find(" | "), last = pre.line.rfind(' ');
                if (bar != std::string::npos && last > bar + 3)
                    pf.opens.emplace_back(pre.line.substr(bar + 3, last - bar - 3), std::atoi(pre.line.c_str() + last + 1));
            }
    }
    Lines in(path);
    if (!in.f || !in.next() || in.line != "# b3 sound contract 1") {
        std::printf("test_sound_contract: FAIL %s is not a sound contract\n", path);
        return 1;
    }
    Checker chk(path);
    b3audio::SoundContract k([&chk](const char* t, std::size_t n) { chk.add(t, n); });
    g_k = &k;
    chk.check();

    std::unique_ptr<b3audio::Spu2Mixer> mixer;
    if (mixer_kind == "stub") {
        mixer = std::make_unique<b3audio::Spu2StubMixer>();
    } else {
        if (mixer_kind == "split") mixer = std::make_unique<b3audio::Spu2SplitMixer>(b3audio::Spu2SplitMixer::Kind::Thread);
        else if (mixer_kind == "split-check") mixer = std::make_unique<b3audio::Spu2SplitMixer>(b3audio::Spu2SplitMixer::Kind::Check);
        else mixer = std::make_unique<b3audio::Spu2MixerImpl>();
        const std::string game = std::getenv("B3_GAME_DIR") ? std::getenv("B3_GAME_DIR") : "data/game";
        std::vector<std::uint8_t> irx;
        if (!b3asset::disc::read_file(std::filesystem::path(game) / "IOP/LIBSD.IRX", irx) || !b3audio::load_libsd_reverb_presets_bytes(irx))
            std::printf("test_sound_contract: libsd reverb presets not loaded from %s (reverb silent; the PCM differs)\n", game.c_str());
    }
    ReplayRoute rpf;
    std::unique_ptr<b3native::RwaIop> rwa;
    std::unique_ptr<b3native::B3Route> route;
    std::uint64_t frames = 0, hash = 1469598103934665603ull;
    // the output read as the game's VBlank hook reads it, once each 800 samples (a split mixer takes its split up again
    // after a trip at such a read: without them it would stay inline)
    std::uint64_t next_read = 800;
    auto drain = [&] {
        if (!rwa || rwa->now() < next_read) return;
        next_read = rwa->now() - rwa->now() % 800 + 800;
        std::int16_t buf[2 * 2048];
        for (std::size_t n; (n = mixer->read_output(buf, 2048)) > 0;) {
            if (raw) std::fwrite(buf, 4, n, raw);
            if (pcm)   // (FNV-1a 64 over the bytes in order: the same however the reads cut them)
                for (std::size_t b = 0; b < n * 4; ++b) hash = (hash ^ reinterpret_cast<const std::uint8_t*>(buf)[b]) * 1099511628211ull;
            frames += n;
        }
    };
    double engine_s = 0;   // the time in the engine's calls (this thread): the game thread's share of the sound
    struct Timed {
        double& acc;
        std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        ~Timed() { acc += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); }
    };
    auto next_event = [&] { if (rwa) k.next_event(rwa->now(), rwa->next_event_time()); };
    auto at = [&](const std::string& t) {   // an input's recorded time against the engine's
        const std::uint64_t want = std::strtoull(t.c_str(), nullptr, 10);
        if (rwa && rwa->now() != want && chk.fail.empty())
            chk.fail = "line " + std::to_string(in.n) + ": the engine is at sample " + std::to_string(rwa->now()) + ", the recording at " + t;
    };
    while (chk.fail.empty() && in.next()) {
        const std::string& l = in.line;
        if (l.empty()) continue;
        const char tag = l[0];
        const std::vector<std::string> w = split(l);
        switch (tag) {
        case 'O': {
            b3native::RwaIopOptions o{};
            o.upload_bytes_per_irq = static_cast<std::uint32_t>(std::strtoul(w.at(1).c_str(), nullptr, 10));
            rwa = std::make_unique<b3native::RwaIop>(pf, *mixer, o);
            if (enhanced) mixer->set_enhanced(true);   // soundc C6a (the split mixers; Spu2MixerImpl ignores it)
            if (original) mixer->set_hard_clip(true);  // SOUND OUTPUT Original (the PS2's clamped output)
            g_rwa = rwa.get();
            k.options(o.upload_bytes_per_irq, w.at(2) == "1");
            if (w.at(2) == "1") route = std::make_unique<b3native::B3Route>(rpf, *rwa);
            break;
        }
        case 'A': {
            at(w.at(1));
            const std::uint32_t n = static_cast<std::uint32_t>(std::strtoul(w.at(2).c_str(), nullptr, 10));
            k.advance(rwa->now(), n);
            {
                Timed tm{engine_s};
                rwa->advance(n);
            }
            next_event();
            drain();
            break;
        }
        case 'C': {
            at(w.at(1));
            std::uint32_t pkt[12];
            for (int i = 0; i < 12; ++i) pkt[i] = static_cast<std::uint32_t>(std::strtoul(w.at(2).substr(8 * i, 8).c_str(), nullptr, 16));
            const std::uint32_t dst = static_cast<std::uint32_t>(std::strtoul(w.at(3).c_str(), nullptr, 16));
            const std::vector<std::uint8_t> pl = unhex(w.at(4));
            k.cmd(rwa->now(), pkt, dst, pl.empty() ? nullptr : pl.data(), static_cast<std::uint32_t>(pl.size()));
            pf.payload = pl.data();
            {
                Timed tm{engine_s};
                rwa->send_cmd(pkt, pl.empty() ? 0u : 1u, dst, static_cast<std::uint32_t>(pl.size()));
            }
            next_event();
            break;
        }
        case 'R': {
            at(w.at(1));
            const std::vector<std::uint8_t> list = unhex(w.at(2));
            k.route_rpc(rwa->now(), list.data(), static_cast<std::uint32_t>(list.size()));
            if (route) {
                Timed tm{engine_s};
                route->call(b3native::B3Route::kRpcId, list.data(), static_cast<std::uint32_t>(list.size()), nullptr, 0);
            }
            next_event();
            break;
        }
        case 'D': {   // D <now> <addr> <took> <fnv>, then "d <hex>" when taken
            at(w.at(1));
            const std::uint32_t addr = static_cast<std::uint32_t>(std::strtoul(w.at(2).c_str(), nullptr, 16));
            if (w.at(3) == "1") {
                if (!in.next() || in.line.compare(0, 2, "d ") != 0) {
                    chk.fail = "line " + std::to_string(in.n) + ": a taken DMA without its bytes";
                    break;
                }
                const std::vector<std::uint8_t> data = unhex(in.line.substr(2));
                const bool took = route && route->sif_dma_to_iop(addr, data.data(), static_cast<std::uint32_t>(data.size()));
                k.route_dma(rwa->now(), addr, data.data(), static_cast<std::uint32_t>(data.size()), took);
            } else {   // (never in the game: a DMA no receiver took; echoed)
                chk.add(l.data(), l.size());
                chk.add("\n", 1);
            }
            next_event();
            break;
        }
        default: break;   // the outputs (U E 6 W N F): the replay writes its own
        }
        chk.check();
    }
    chk.check();
    if (pcm || raw) {   // (the frames still held back: a mixing thread's last VBlank)
        mixer->set_output_current(true);
        next_read = 0;
        drain();
    }
    if (raw) std::fclose(raw);
    if (chk.fail.empty() && chk.rec.next()) chk.fail = "the replay ends at line " + std::to_string(chk.rec.n) + "; the recording goes on: " + chk.rec.line.substr(0, 200);
#if defined(__linux__)
    {   // this thread's CPU: the game thread's share of the engine (the replay's own parsing included)
        rusage ru{};
        getrusage(RUSAGE_THREAD, &ru);
        std::printf("test_sound_contract: the engine's calls %.2f s; this thread's CPU %.2f s\n", engine_s, double(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) + (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6);
    }
#endif
    if (auto* sp = dynamic_cast<b3audio::Spu2SplitMixer*>(mixer.get()))
        std::printf("test_sound_contract: split: %llu trips, %llu samples inline\n", (unsigned long long)sp->trips(),
                    (unsigned long long)sp->inline_samples());
    if (lazy) {
        std::uint64_t spans = 0, singles = 0;
        b3audio::lazy_stats(spans, singles);
        std::printf("test_sound_contract: lazy: %llu spans, %llu samples one by one\n", (unsigned long long)spans, (unsigned long long)singles);
    }
    if (pcm) std::printf("test_sound_contract: pcm %llu frames, fnv %016llx\n", (unsigned long long)frames, (unsigned long long)hash);
    if (!chk.fail.empty()) {
        std::printf("test_sound_contract: FAIL %s\n", chk.fail.c_str());
        return 1;
    }
    std::printf("test_sound_contract: PASS %llu lines equal (engine at sample %llu)\n", (unsigned long long)chk.lines,
                (unsigned long long)(rwa ? rwa->now() : 0));
    return 0;
}
