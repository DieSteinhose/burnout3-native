// sound_contract.h -- batch C (the native sound engine), step C1: the sound engine's contract with the game, recorded at
// its boundary so that a later engine can be proven to keep it, offline and line for line.
//
// The engine (RW Audio's IOP side: RwaIop and B3ROUTE beside it, src/native/rwa_iop.h, src/audio/b3route.h) takes, in
// order: advances of its sample clock, RW Audio's command packets with their payload, B3ROUTE's RPC lists and the EE's
// DMAs into B3ROUTE's buffer; and it gives out: replies (IOP -> EE command 1 with their DMA data), B3ROUTE's command 6
// and its DMA into EE memory, file requests to the platform's disc, and the time it next wants to run (its
// next_event_time(), which becomes an EE time check: a delivery and pre-emption point, so part of what the game sees).
// A contract is that whole sequence, inputs and outputs interleaved as they happened, one line each:
//
//   # b3 sound contract 1                      the header; then "O <upload bytes per IRQ> <B3ROUTE 0|1>" (the
//                                              executor's options; whether B3ROUTE was created beside it)
//   A <now> <samples>                          input: advance(samples) at engine time <now>
//   C <now> <packet 12 words> <dst> <bytes>    input: send_cmd (packet as RW Audio sent it, the payload's IOP
//                                              destination, the payload in hex; "-" for none)
//   R <now> <bytes>                            input: B3ROUTE's RPC list (hex)
//   D <now> <iop addr> <took 0|1> <fnv>        input: an EE DMA offered to B3ROUTE (sif_dma_to_iop), its bytes' FNV-1a
//                                              64; the bytes follow on a "d <hex>" line when taken
//   U <now> <packet 12 words>                  output: a reply
//   E <now> <ee addr> <n> <fnv>                output: the executor's DMA into EE memory (a reply's data)
//   6 <now> <packet words>                     output: B3ROUTE's command 6 to the EE
//   W <now> <ee addr> <n> <fnv>                output: B3ROUTE's DMA into EE memory
//   F <now> o <name> | <host path> <handle>    the executor's file requests and the disc's answers (open: the name the
//   F <now> r <h> <n> <got> <fnv>                game gave, the file it resolved to; read: the bytes' FNV; seek, close)
//   F <now> s <h> <pos> <result>
//   F <now> c <h>
//   N <now> <next event>                       output: next_event_time() after an input, when it changed (~0: none)
//
// <now> is RwaIop::now() (48 kHz samples since the engine's creation). B3NATIVE_SOUND_CONTRACT=<file> records one
// (src/native/platform_rwa.cpp; plain text, which the replay also reads gzipped); tests/test_sound_contract.cpp replays
// the inputs into a fresh engine, writes its own contract with this same writer and compares the two line for line.
// Off (the default): nothing is recorded and nothing changes.
#ifndef B3_AUDIO_SOUND_CONTRACT_H
#define B3_AUDIO_SOUND_CONTRACT_H

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>

namespace b3audio {

inline std::uint64_t contract_fnv(const void* p, std::size_t n) {
    std::uint64_t h = 1469598103934665603ull;
    for (std::size_t k = 0; k < n; ++k) {
        h ^= static_cast<const std::uint8_t*>(p)[k];
        h *= 1099511628211ull;
    }
    return h;
}

class SoundContract {
public:
    using Sink = std::function<void(const char* text, std::size_t n)>;
    explicit SoundContract(Sink sink) : sink_(std::move(sink)) { put("# b3 sound contract 1\n"); }

    void options(std::uint32_t upload_bytes_per_irq, bool route) { line("O %u %d", upload_bytes_per_irq, route ? 1 : 0); }
    // ---- inputs
    void advance(std::uint64_t now, std::uint32_t samples) { line("A %llu %u", ull(now), samples); }
    void cmd(std::uint64_t now, const std::uint32_t pkt[12], std::uint32_t dst, const void* payload, std::uint32_t n) {
        begin("C", now);
        words(pkt, 12);
        add(" %x ", dst);
        hex(payload, n);
        put("\n");
    }
    void route_rpc(std::uint64_t now, const void* list, std::uint32_t n) {
        begin("R", now);
        put(" ");
        hex(list, n);
        put("\n");
    }
    void route_dma(std::uint64_t now, std::uint32_t iop, const void* src, std::uint32_t n, bool took) {
        line("D %llu %x %d %016llx", ull(now), iop, took ? 1 : 0, ull(contract_fnv(src, n)));
        if (took) {
            put("d ");
            hex(src, n);
            put("\n");
        }
    }
    // ---- outputs
    void reply(std::uint64_t now, const std::uint32_t pkt[12]) {
        begin("U", now);
        words(pkt, 12);
        put("\n");
    }
    void write_ee(std::uint64_t now, std::uint32_t ee, const void* src, std::uint32_t n) {
        line("E %llu %x %u %016llx", ull(now), ee, n, ull(contract_fnv(src, n)));
    }
    void route_cmd(std::uint64_t now, const std::uint32_t* pkt, std::uint32_t size) {
        begin("6", now);
        words(pkt, size / 4);
        put("\n");
    }
    void route_write_ee(std::uint64_t now, std::uint32_t ee, const void* src, std::uint32_t n) {
        line("W %llu %x %u %016llx", ull(now), ee, n, ull(contract_fnv(src, n)));
    }
    void file_open(std::uint64_t now, const char* name, const std::string& host, int h) {
        line("F %llu o %s | %s %d", ull(now), name, host.c_str(), h);
    }
    void file_read(std::uint64_t now, int h, std::uint32_t n, int got, const void* data) {
        line("F %llu r %d %u %d %016llx", ull(now), h, n, got, ull(contract_fnv(data, got > 0 ? std::size_t(got) : 0)));
    }
    void file_seek(std::uint64_t now, int h, std::uint32_t pos, int r) { line("F %llu s %d %u %d", ull(now), h, pos, r); }
    void file_close(std::uint64_t now, int h) { line("F %llu c %d", ull(now), h); }
    // next_event_time() after an input: written only when it changed
    void next_event(std::uint64_t now, std::uint64_t t) {
        if (have_next_ && t == next_) return;
        have_next_ = true;
        next_ = t;
        line("N %llu %llu", ull(now), ull(t));
    }

private:
    static unsigned long long ull(std::uint64_t v) { return static_cast<unsigned long long>(v); }
    void put(const char* s) { sink_(s, std::char_traits<char>::length(s)); }
    template <class... T> void add(const char* fmt, T... v) {
        char b[256];
        const int n = std::snprintf(b, sizeof b, fmt, v...);
        if (n > 0) sink_(b, static_cast<std::size_t>(n) < sizeof b ? static_cast<std::size_t>(n) : sizeof b - 1);
    }
    template <class... T> void line(const char* fmt, T... v) {
        add(fmt, v...);
        put("\n");
    }
    void begin(const char* tag, std::uint64_t now) { add("%s %llu", tag, ull(now)); }
    void words(const std::uint32_t* w, std::uint32_t n) {
        put(" ");
        char b[9];
        for (std::uint32_t k = 0; k < n; ++k) {
            std::snprintf(b, sizeof b, "%08x", w[k]);
            sink_(b, 8);
        }
    }
    void hex(const void* p, std::uint32_t n) {
        if (n == 0 || p == nullptr) {
            put("-");
            return;
        }
        static const char d[] = "0123456789abcdef";
        std::string s(2 * std::size_t(n), '0');
        for (std::uint32_t k = 0; k < n; ++k) {
            const std::uint8_t v = static_cast<const std::uint8_t*>(p)[k];
            s[2 * k] = d[v >> 4];
            s[2 * k + 1] = d[v & 15];
        }
        sink_(s.data(), s.size());
    }

    Sink sink_;
    bool have_next_ = false;
    std::uint64_t next_ = 0;
};

}  // namespace b3audio

#endif
