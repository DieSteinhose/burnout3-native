// rwsheader.h -- whether the game can open and play an RW Audio stream file (.RWS), from its first bytes alone: the
// launcher's game check and native_play's start (2026-12-24).
//
// Why: the game's stream open (src/libs/rwa/rwastreamsource.cpp _RwaStreamSourceFileOpCallback) takes the packed
// description in the file's 0x80E chunk as it is (_rwaStreamFormatCreateFromPack, rwastreamcreate.cpp, checks only that
// the wave formats deserialise) and later divides by its sizes: the block size (+0x20), each format's +0xC, its frame
// size (+0x1A) times its channels, and the block size over the frame (__rwaStreamSourceSeek, the 0x800 step,
// _RwaStreamSourceGetLastBlockSize): a zero there ends the game on x86 (the PS2's divide runs on). A stream that does
// not open at all freezes the game where it waits for it at boot: _EATRAX1.RWS and OVID/MOVIE.RWS (each missing: no
// further than the first loading screen); _EATRAX0.RWS (opened at the race's start; at boot neither with a 100% card nor
// with a fresh one) and _FEMAIN.RWS missing let it play on without them (measured: the race scenario and a fresh card's
// boot, a folder without the files). Chunk sizes that run past the file's end (its last 64 KB cut off, or the stream
// chunk's size 0x1000 too big, in _EATRAX1.RWS) do not stop it: the race scenario plays (the cut end itself not reached
// there): size_note, a log line only. Checked: kBootStreams; every stream of the US, both European, the Japanese and
// the Korean discs passes (tests/test_rwsheader.cpp walks a disc when one is given).
//
// The file: chunk 0x80D (the stream; 12-byte RenderWare chunk headers: id, size, version) holding chunk 0x80E (a 0x14-byte
// header whose first word is the description's size, then the packed description) and chunk 0x80F (the data). The
// description is walked as _rwaStreamFormatCreateFromPack walks it (ids 16 bytes, names their length + 1 rounded up to
// 16 -- _rwaGblockAlign, rwabase.cpp -- segments of 32 bytes, formats of 40, wave formats of 0x1C + 16 + their extra data,
// rounded up to 16), so the formats' sizes are read where the game reads them; a stereo XADPCM / IMA ADPCM first format
// gets the game's own frame (0x40 samples of 0x24 bytes) first, as there.
#ifndef B3ASSET_RWSHEADER_H
#define B3ASSET_RWSHEADER_H

#include "b3asset/discfs.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace b3asset::rws {

// The streams the game opens before or at the first race (disc paths, '/' separated, as on the disc)
inline constexpr const char* kBootStreams[] = {"TRACKS/_EATRAX0.RWS", "TRACKS/_EATRAX1.RWS", "TRACKS/_FEMAIN.RWS", "OVID/MOVIE.RWS"};

// How many of a file's first bytes stream_problem needs: the 0x80D / 0x80E headers, the description and the 0x80F
// header (the game's streams: a description under 4 KB; a larger one is read whole, up to kMaxHeader)
inline constexpr std::size_t kFirstRead = 0x4000;
inline constexpr std::size_t kMaxHeader = 0x100000;

// The bytes needed for the whole header, from the first 24 (0: not a stream file the check can size)
inline std::size_t header_bytes(const std::uint8_t* p, std::size_t n) {
    if (n < 24) return 0;
    std::uint32_t esz = 0;
    std::memcpy(&esz, p + 16, 4);
    return esz > kMaxHeader ? 0 : std::size_t(24) + esz + 12;
}

// Why the game cannot open or play this stream, from `n` of its first bytes (`size`: the whole file's): "" when it can.
// Only what the game itself refuses or divides by (its open: the 0x80D / 0x80E chunks, the description it unpacks, the
// 0x80F chunk it looks for after the header; then the sizes): a file whose chunk sizes run past its end plays as far as
// it has data, so those are size_note's, not this. English, for the log (the player's message names the file only).
inline std::string stream_problem(const std::uint8_t* p, std::size_t n, std::uint64_t size) {
    auto u32 = [&](std::size_t at) { std::uint32_t v = 0; std::memcpy(&v, p + at, 4); return v; };
    auto u16 = [&](std::size_t at) { std::uint16_t v = 0; std::memcpy(&v, p + at, 2); return v; };
    if (n < 24 || size < 24) return "too short for a stream's header";
    if (u32(0) != 0x80D) return "not an RW Audio stream (its first chunk is not one)";
    if (u32(12) != 0x80E) return "no stream header chunk where the game reads one";
    const std::uint64_t esz = u32(16);
    if (esz < 0x14 || 24 + esz + 12 > n) return "the stream's header is cut short";
    const std::uint32_t dsz = u32(24);
    if (dsz < 0x2C || 0x14 + std::uint64_t(dsz) > esz) return "the stream's description does not fit its header";
    const std::size_t d = 24 + 0x14;   // the description, dsz bytes
    if (u32(24 + esz) != 0x80F) return "no data chunk after the stream's header";   // (the 0x800 step's own check)
    const std::size_t end = d + dsz;
    std::size_t cur = d + 0x2C;
    bool bad = false;
    auto need = [&](std::size_t at, std::size_t k) { if (at + k > end || at + k < at) bad = true; return !bad; };
    auto name = [&](std::size_t at) {   // a name's packed size: its length + 1, rounded up to 16
        const auto* z = static_cast<const std::uint8_t*>(at < end ? std::memchr(p + at, 0, end - at) : nullptr);
        if (!z) { bad = true; return at; }
        return at + ((std::size_t(z - (p + at)) + 1 + 15) & ~std::size_t(15));
    };
    auto word = [&](std::size_t at) { return need(at, 4) ? u32(at) : 0u; };
    if (word(d + 0)) cur += 16;
    if (word(d + 4)) cur = name(cur);
    const std::uint32_t nseg = word(d + 0xC), nfmt = word(d + 0x14), bsz = word(d + 0x20);
    if (bad) return "the stream's description is cut short";
    if (bsz == 0) return "its block size is 0";
    if (nfmt == 0) return "it names no sound formats it can be played with";
    if (nfmt > 0x10000 || nseg > 0x10000) return "the stream's description is damaged";   // (dsz < 1 MB: far fewer fit)
    const std::size_t segs = cur;
    cur += std::size_t(nseg) * 32;
    if (!need(segs, std::size_t(nseg) * 32)) return "the stream's description is cut short";
    auto seg = [&](std::uint32_t i, std::size_t off) { return u32(segs + std::size_t(i) * 32 + off); };
    for (std::uint32_t i = 0; i < nseg; i++) if (seg(i, 0xC)) cur += std::size_t(nfmt) * 4;
    for (std::uint32_t i = 0; i < nseg && !bad; i++) if (seg(i, 0)) cur += 16;
    for (std::uint32_t i = 0; i < nseg && !bad; i++) if (seg(i, 4)) cur = name(cur);
    std::vector<std::pair<std::size_t, std::uint32_t>> subs;   // each segment's sub-entry table: where, how many
    for (std::uint32_t i = 0; i < nseg && !bad; i++) {
        if (seg(i, 0x14)) {
            const std::uint32_t k = seg(i, 0x10);
            if (k > 0x10000 || !need(cur, std::size_t(k) * 20)) break;
            subs.emplace_back(cur, k);
            cur += std::size_t(k) * 20;
        } else {
            subs.emplace_back(0, 0);
        }
    }
    for (const auto& [at, k] : subs) for (std::uint32_t j = 0; j < k && !bad; j++) if (u32(at + std::size_t(j) * 20)) cur += 16;
    for (const auto& [at, k] : subs) for (std::uint32_t j = 0; j < k && !bad; j++) if (u32(at + std::size_t(j) * 20 + 4)) cur = name(cur);
    const std::size_t fmts = cur;
    if (bad || !need(fmts, std::size_t(nfmt) * 40)) return "the stream's description is cut short";
    cur += std::size_t(nfmt) * 40;
    std::vector<std::size_t> wave(nfmt, 0);
    for (std::uint32_t i = 0; i < nfmt; i++) {
        if (!u32(fmts + std::size_t(i) * 40 + 0x14)) return "a sound format has no wave format";
        if (!need(cur, 0x1C)) return "the stream's description is cut short";
        wave[i] = cur;
        std::size_t sz = 0x1C + (u32(cur + 4) ? 16 : 0) + (u32(cur + 0x10) ? u32(cur + 0x14) : 0);
        if (!need(cur, sz)) return "the stream's description is cut short";
        cur += (sz + 15) & ~std::size_t(15);
    }
    for (std::uint32_t i = 0; i < nfmt; i++) {
        const std::size_t f = fmts + std::size_t(i) * 40, wf = wave[i];
        std::uint32_t samples = u32(f + 0xC), frame = u16(f + 0x1A);
        if (i == 0 && u32(wf + 4) && p[wf + 0xD] == 2) {   // the game's own frame for a stereo XADPCM / IMA ADPCM first format
            static constexpr std::uint8_t kXadpcm[16] = {0x2B, 0xA2, 0x2F, 0x63, 0xDD, 0x11, 0x8F, 0x45, 0xAA, 0x27, 0xA5, 0xC3, 0x46, 0xE9, 0x79, 0x0E};
            static constexpr std::uint8_t kImaAdpcm[16] = {0x93, 0x65, 0x38, 0xEF, 0x11, 0xB6, 0x2D, 0x43, 0x95, 0x7F, 0xA7, 0x1A, 0xDE, 0x44, 0x22, 0x7A};
            if (!std::memcmp(p + wf + 0x1C, kXadpcm, 16) || !std::memcmp(p + wf + 0x1C, kImaAdpcm, 16)) samples = 0x40, frame = 0x24;
        }
        const std::uint32_t ch = (p[wf + 0x18] & 4) ? 1 : p[wf + 0xD];
        if (samples == 0) return "a sound format's samples per frame is 0";
        if (frame * ch == 0) return "a sound format's frame size is 0";
        if (u32(f + 0x20) < frame * ch) return "a sound format's block is smaller than one frame";
    }
    return {};
}

// A stream the game opens and plays whose chunk sizes run past the file's end (a copy a few bytes short, a mod's file made
// with loose sizes): "" when they fit. Not a stop: the game plays it as far as it has data (measured: see check_streams).
// `n` >= the header stream_problem read.
inline std::string size_note(const std::uint8_t* p, std::size_t n, std::uint64_t size) {
    auto u32 = [&](std::size_t at) { std::uint32_t v = 0; std::memcpy(&v, p + at, 4); return v; };
    if (n < 24) return {};
    if (12 + std::uint64_t(u32(4)) > size) return "cut short (the stream chunk runs past the file's end)";
    const std::uint64_t esz = u32(16);
    if (24 + esz + 12 <= n && 24 + esz + 12 + std::uint64_t(u32(24 + esz + 4)) > size) return "cut short (its data runs past the file's end)";
    return {};
}

// streamslow: where each segment's data starts in the file (a song of the EA Trax files, a line of the DJ's) and its
// size, from the header's first `n` bytes (the description walked as stream_problem walks it); empty when those bytes do
// not hold the whole header or it is not a stream the game can open. The game's first read of a stream is its header
// (2048 bytes: _EATRAX0.RWS's whole header); its next, at one of these places.
inline std::vector<std::pair<std::uint64_t, std::uint64_t>> segment_starts(const std::uint8_t* p, std::size_t n) {
    std::vector<std::pair<std::uint64_t, std::uint64_t>> out;
    if (n < 24 || !stream_problem(p, n, ~0ull).empty()) return out;   // (the size unknown here: only the header's rules)
    auto u32 = [&](std::size_t at) { std::uint32_t v = 0; std::memcpy(&v, p + at, 4); return v; };
    const std::uint64_t esz = u32(16), data = 24 + esz + 12;
    const std::size_t d = 24 + 0x14;
    std::size_t cur = d + 0x2C;
    if (u32(d + 0)) cur += 16;
    if (u32(d + 4)) {
        const auto* z = static_cast<const std::uint8_t*>(std::memchr(p + cur, 0, n - cur));
        if (!z) return out;
        cur += (std::size_t(z - (p + cur)) + 1 + 15) & ~std::size_t(15);
    }
    const std::uint32_t nseg = u32(d + 0xC);
    if (cur + std::size_t(nseg) * 32 > n) return out;
    for (std::uint32_t i = 0; i < nseg; ++i) out.emplace_back(data + u32(cur + std::size_t(i) * 32 + 0x1C), u32(cur + std::size_t(i) * 32 + 0x18));
    return out;
}

// One stream of kBootStreams the game cannot use
struct Problem {
    std::string file;       // the disc path (kBootStreams)
    bool missing = false;   // not there (else damaged: why)
    bool stops = true;      // the game stops on it for certain (else a note: it plays on)
    std::string why;        // English, for the log
    std::filesystem::path from_mod;   // the mod's file that stands in for it (empty: the disc's own)
};

// The streams whose absence freezes the game at boot (it waits for them): measured, a folder without the file
inline bool freezes_when_missing(const std::string& disc_path) {
    return disc_path == "TRACKS/_EATRAX1.RWS" || disc_path == "OVID/MOVIE.RWS";
}

// Whether the game stops on it (a damaged stream ends it when played; a missing one freezes it at boot) or plays on
// without it (the menu music, _FEMAIN.RWS, missing: measured)
inline bool stops_the_game(const Problem& p) { return p.stops; }

// The disc file and its first bytes: a mod's file when `mod_file` names one for the disc path, else the game's own
// (`game`: a folder or a disc image; names matched ASCII-case-insensitively). Reads kFirstRead bytes (more only for a
// larger header): nothing else of the file.
inline std::vector<Problem> check_streams(const std::filesystem::path& game,
                                          const std::function<std::filesystem::path(const std::string& disc_path)>& mod_file = {}) {
    std::vector<Problem> out;
    for (const char* name : kBootStreams) {
        Problem pr;
        pr.file = name;
        std::filesystem::path path = mod_file ? mod_file(name) : std::filesystem::path();
        pr.from_mod = path;
        bool error = false;
        if (path.empty()) path = disc::resolve_ci(game, name, &error);
        if (error) continue;   // (the folder could not be listed just now: no answer, no alarm)
        disc::File f;
        if (path.empty() || !f.open(path)) {
            pr.missing = true;
            pr.stops = freezes_when_missing(name);
            pr.why = pr.stops ? "not there (the game waits for it at boot)" : "not there (the game plays on without it)";
            out.push_back(pr);
            continue;
        }
        std::vector<std::uint8_t> b(static_cast<std::size_t>(std::min<std::uint64_t>(f.size(), kFirstRead)));
        std::int64_t got = f.read_at(0, b.data(), b.size());
        if (got == std::int64_t(b.size())) {
            const std::size_t want = header_bytes(b.data(), b.size());
            if (want > b.size() && want <= f.size()) {
                b.resize(want);
                got = f.read_at(0, b.data(), b.size());
            }
        }
        if (got < 0) pr.why = "cannot be read";
        else pr.why = stream_problem(b.data(), static_cast<std::size_t>(got), f.size());
        if (pr.why.empty() && got >= 0) {   // (only a note: the game plays it)
            pr.why = size_note(b.data(), static_cast<std::size_t>(got), f.size());
            pr.stops = false;
        }
        if (!pr.why.empty()) out.push_back(pr);
    }
    return out;
}

}  // namespace b3asset::rws

#endif
