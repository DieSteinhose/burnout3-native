// platform_movie.cpp -- the movies without the IPU (movie3): Sony libmpeg (sceMpeg*) and the SDK sample's ViBuf (viBuf*),
// the two libraries CGtVideoDecoder drives, replaced natively. The bitstream goes from the game's ring buffer straight
// into Mpeg2Decoder (src/native/mpeg2_decoder.h, checked against ffmpeg on every disc movie); pictures come out in the
// layout sceMpegGetPicture's RGB32 output has, which _Render__21CGt2dObjectVideoImage uploads (16-pixel-wide strips the
// full height: strip c at picture + c x rows x 1024, 64 bytes a row [L SetTileTexture], src/gameview/hud_capture.cpp).
// Nothing reaches the emulated IPU, its DMA channels 3 / 4 or the DMAC handlers libmpeg installs.
//
// Callers [C decomp drafts, src/nonmatching/func_003254F0.cpp Prepare, func_00325030.cpp Update,
// NodataCallback__15CGtVideoDecoder...cpp; func_00324F40 the delete; 0x325B90 / 0x325BB0 Restart / StopDMA]:
//   Prepare: viBufCreate(vb, data 1 MB, tags, 16 units, 0, 0); sceMpegCreate(mp, work, size); three callbacks (1 no
//            data, 2 stop DMA, 3 restart DMA); viBufReset; sceMpegReset; feeds 0x80000 bytes (BeginPut, the file's
//            read into ptr0, EndPut later) and waits for viBufCount > 0x10000.
//   Update:  feeds 0x10000 more while the file is idle; sceMpegGetPicture(mp, slot picture, mb count) up to twice;
//            sceMpegIsEnd -> viBufReset + sceMpegReset, then the movie closes or (flag 1) seeks to 0 and loops.
//   NodataCallback: called by libmpeg when the IPU's input runs dry; feeds or, at the file's end (+0x4C), sets +0x4D
//            (the movie ends after this picture) and puts 0x10000 more bytes.
// ViBuf [L SDK sample vibuf.c; field use C from the matched units vibuf_00325DC0..003268E0]: +0x00 data, +0x08 units of
// 64 KB, +0x0C dmaStart, +0x10 dmaN, +0x14 readBytes, +0x18 bytes, +0x40 semaphore, +0x44 active, +0x48 total bytes.
// Count = dmaN x 64 KB + readBytes; BeginPut's free space = (units - 2 - dmaN) x 64 KB - readBytes from the write point
// (dmaStart + dmaN) x 64 KB + readBytes. Natively the ring's bytes are consumed as the decoder takes them (no DMA
// units), so Count is the bytes not yet decoded and the fields are kept as these definitions give them.
#include "b3port/spawn.h"   // R4 (spawnsafe)
#include "mpeg2_decoder.h"
#include "b3port/usable_threads.h"   // weakcpu
#include "platform.h"

#include "b3host/call.h"
#include "b3host/native_backend.h"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__linux__)
#include <sched.h>
#endif

namespace b3native::platform {
namespace {

using b3host::CallArgs;
using b3host::CallResult;
using b3host::gaddr;

void ret(CallResult& r, std::int32_t v) {
    r = CallResult{};
    r.v0 = b3host::detail::gpr64(b3host::detail::sext32(static_cast<std::uint32_t>(v)));
}
gaddr arg(const CallArgs& a, unsigned k) { return a.gpr[k].w[0]; }
gaddr cached(gaddr p) { return p & 0x0FFFFFFFu; }   // the uncached (0x20000000) / accelerated (0x30000000) mirrors

constexpr std::uint32_t kUnit = 0x10000u;

// B3NATIVE_MOVIE_LOG=1: a line per movie start / end (pictures, the VBlank) on stderr
bool movie_log() {
    static const bool on = [] { const char* e = std::getenv("B3NATIVE_MOVIE_LOG"); return e && *e && *e != '0'; }();
    return on;
}

struct Ring {
    gaddr data = 0;
    std::uint32_t size = 0;    // bytes (units x 64 KB)
    std::uint32_t read = 0;    // the next byte the decoder takes
    std::uint32_t count = 0;   // bytes put and not yet decoded
    std::uint64_t total = 0;
};
std::map<gaddr, Ring> g_rings;   // by the ViBuf's address

// a picture as the RGB32 output lays it out: macroblock columns of 16 x (rows x 16) pixels, 64 bytes a row; strip k
// depends only on k, so a picture's whole set (every macroblock) holds any shorter request's as its prefix
void make_strips(const Mpeg2Picture& p, std::vector<std::uint8_t>& rgba, std::vector<std::uint8_t>& strips, std::uint32_t n) {
    Mpeg2Decoder::to_rgba(p, rgba);
    const int w = p.display_w, h = p.display_h;
    const int mbh = (h + 15) / 16;
    strips.assign(std::size_t(n) * 1024u, 0);
    for (std::uint32_t k = 0; k < n; ++k) {
        const int c = int(k) / mbh, r0 = (int(k) % mbh) * 16;
        std::uint8_t* dst = strips.data() + std::size_t(k) * 1024u;
        for (int y = 0; y < 16; ++y) {
            const int sy = std::min(h - 1, r0 + y);
            for (int x = 0; x < 16; ++x) {
                const int sx = std::min(w - 1, c * 16 + x);
                const std::uint8_t* src = rgba.data() + (std::size_t(sy) * w + sx) * 4;
                std::copy(src, src + 4, dst + (y * 16 + x) * 4);
            }
        }
    }
}

// ---- perf (movie ahead, 2026-12-19): the decode off the game thread, exactly as the game thread's own would be ----
// The decoder's output depends only on the bytes fed, and a picture comes out exactly once its `need` bytes are in
// (Mpeg2Picture::need, test_mpeg2_decoder). So a worker decodes the stream ahead -- the bytes copied at viBufEndPut,
// the same bytes the game thread's feed would read from the ring later -- and sceMpegGetPicture replays the game
// thread's loop with the feeds as accounting only (the ring's read / count / ViBuf fields, 64 KB at a time, the no-data
// callback where the ring is dry): a picture is returned once the accounted bytes reach its need. Bytes put inside the
// no-data callback stay provisional until it returns (at the file's end they are not the movie and are dropped). A
// finish() happens at exactly the accounted bytes. If the worker ever went past the accounted bytes where the stream
// is cut (viBufReset with bytes left, no sceMpegReset after it), the movie falls back to the game thread's decoder,
// rebuilt from the kept stream. B3_MOVIE_AHEAD=0: the game thread decodes, as before; B3_MOVIE_AHEAD_CHECK=1 (dev): it
// decodes as well, and every picture, need and byte fed is compared with the worker's (fatal on a difference).
bool movie_ahead_on() {
    static const bool on = [] { const char* e = std::getenv("B3_MOVIE_AHEAD"); return !(e && e[0] == '0' && e[1] == 0); }();
    return on;
}
// (dev) B3_MOVIE_AHEAD_FALLBACK_AT=<n>: a movie falls back to the game thread's decoder at its n-th picture since a
// reset, as if the stream had been cut behind the worker -- the fallback's own proof: the run must stay the same
std::uint64_t movie_fallback_at() {
    static const std::uint64_t n = [] { const char* e = std::getenv("B3_MOVIE_AHEAD_FALLBACK_AT"); return e ? std::strtoull(e, nullptr, 10) : 0ull; }();
    return n;
}
bool movie_ahead_check() {
    static const bool on = [] { const char* e = std::getenv("B3_MOVIE_AHEAD_CHECK"); return e && *e == '1'; }();
    return on;
}
// moviefeed: the processor's threads as the port's Auto choices count them (weakcpu: b3port/usable_threads.h -- the
// affinity mask counts; B3_AUTO_CAP_THREADS=<n> stands in, dev)
int movie_threads() {
    return b3port::usable_threads();   // (b3port/usable_threads.h)
}

struct Ahead {
    // moviefeed (2026-12-19): the worker is two stages -- the decoder thread (decoded pictures with their need, `raw`)
    // and the converter thread (RGB32 strips, `outs`), in order; a picture is "known" to the game thread once it is in
    // either, and taken once converted. The strips are shared and never change after (gameview's feed refers to them).
    struct Raw { Mpeg2Picture p; };
    struct Out { std::uint64_t need; int w, h; std::uint32_t n; std::shared_ptr<const std::vector<std::uint8_t>> strips; };
    static constexpr std::size_t kMaxAhead = 4;   // pictures decoded ahead (raw + converted; about 1 MB each)
    std::mutex mu;
    std::condition_variable cv_work, cv_conv, cv_done;
    std::deque<std::vector<std::uint8_t>> chunks;   // the stream since the decoder's reset (kept: the fallback)
    std::uint64_t avail = 0;      // bytes in chunks
    std::uint64_t consumed = 0;   // bytes the decoder thread fed its decoder
    std::uint64_t feeding = 0;    // ... including a feed in progress (consumed when it is not)
    std::deque<Raw> raw;          // decoded, not converted yet (older ones are in outs)
    std::deque<Out> outs;
    std::uint64_t end_need = 0, fail_need = 0;
    std::string error;
    std::uint64_t gen = 0;        // bumped by a reset: a conversion in flight for an older stream is dropped
    bool converting = false;
    bool finish_req = false, finish_done = false, reset_req = false, stop = false;
    Mpeg2Decoder dec;             // the decoder thread's (touched by the game thread only while it is stopped)
    std::thread th, conv;

    // two stages on a machine with more than two threads; on two (a Steam Deck-like budget) the decoder thread converts
    // too, as one stage: a third busy thread there only competes with the game's and the renderer's (measured: no gain)
    bool two_stage = movie_threads() > 2;   // (decided before the decoder thread starts: it reads it)
    // R4 (spawnsafe): a refused converter thread leaves one stage; a refused decoder thread throws std::system_error with
    // no thread left running (make_ahead: no decode-ahead, the game thread decodes, as it can already)
    Ahead() {
        if (two_stage) {
            try {
                if (b3port::spawn_refused()) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
                conv = std::thread([this] { run_conv(); });
            } catch (const std::system_error&) {
                b3port::spawn_note("the movie's converter");
                two_stage = false;
            }
        }
        try {
            if (b3port::spawn_refused()) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
            th = std::thread([this] { run(); });
        } catch (const std::system_error&) {
            halt();   // (the converter, if it started: stopped and joined before the throw)
            throw;
        }
    }
    // (one stage) the decoded pictures converted by the decoder thread itself, unlocked; then into outs
    std::vector<Out> convert_inline(std::vector<Raw>& got) {
        std::vector<Out> o;
        std::vector<std::uint8_t> rgba;
        for (Raw& r : got) {
            const std::uint32_t mbw = std::uint32_t((r.p.display_w + 15) / 16), mbh = std::uint32_t((r.p.display_h + 15) / 16);
            auto strips = std::make_shared<std::vector<std::uint8_t>>();
            make_strips(r.p, rgba, *strips, mbw * mbh);
            o.push_back({r.p.need, r.p.display_w, r.p.display_h, mbw * mbh, std::move(strips)});
        }
        got.clear();
        return o;
    }
    ~Ahead() { halt(); }
    void halt() {
        { std::lock_guard<std::mutex> l(mu); stop = true; }
        cv_work.notify_all();
        cv_conv.notify_all();
        if (th.joinable()) th.join();
        if (conv.joinable()) conv.join();
    }
    bool terminal() const { return end_need != 0 || fail_need != 0; }
    // (locked) the next picture in order: converted (outs) before decoded (raw); its need, or 0 when there is none
    std::uint64_t next_need() const { return !outs.empty() ? outs.front().need : !raw.empty() ? raw.front().p.need : 0; }
    // (locked) the game thread's question answered: is the next picture available with `fed` bytes accounted, is the
    // answer "none" final, or must it wait (a picture still converting, or the decoder behind the accounted bytes)
    bool picture_ready(std::uint64_t fed) const { return !outs.empty() && outs.front().need <= fed; }
    bool settled(std::uint64_t fed) const {
        if (picture_ready(fed)) return true;
        const std::uint64_t n = next_need();
        if (n != 0 && n <= fed) return false;   // converting
        return consumed >= fed || terminal();
    }
    void run() {   // the decoder thread
        std::unique_lock<std::mutex> l(mu);
        for (;;) {
            cv_work.wait(l, [&] {
                return stop || reset_req || (finish_req && !finish_done) ||
                       (!terminal() && avail > consumed && raw.size() + outs.size() < kMaxAhead);
            });
            if (stop) return;
            if (reset_req) {   // (here, by the decoder thread: no feed of it is in progress while the stream is dropped)
                dec.reset();
                chunks.clear();
                avail = 0;
                consumed = feeding = 0;
                raw.clear();
                outs.clear();
                ++gen;
                end_need = fail_need = 0;
                error.clear();
                finish_req = finish_done = false;
                reset_req = false;
                cv_done.notify_all();
                continue;
            }
            std::vector<Raw> got;
            Mpeg2Picture p;
            if (finish_req && !finish_done) {
                l.unlock();
                dec.finish();
                while (dec.next_picture(p)) got.push_back({std::move(p)});
                std::vector<Out> conv_now;
                if (!two_stage) conv_now = convert_inline(got);
                l.lock();
                for (Raw& r : got) raw.push_back(std::move(r));
                for (Out& o : conv_now) outs.push_back(std::move(o));
                finish_done = true;
                cv_conv.notify_one();
                cv_done.notify_all();
                continue;
            }
            // the next piece of the stream (any size: the output does not depend on it)
            std::uint64_t at = 0;
            const std::uint8_t* src = nullptr;
            std::size_t n = 0;
            for (const auto& c : chunks) {
                if (consumed < at + c.size()) { src = c.data() + (consumed - at); n = std::size_t(std::min<std::uint64_t>(at + c.size() - consumed, 0x10000u)); break; }
                at += c.size();
            }
            if (!src) continue;   // (avail counted bytes not in chunks: cannot happen)
            feeding = consumed + n;
            l.unlock();
            dec.feed(src, n);   // (a chunk's bytes never move: chunks only grow at the back, or are cut from it)
            while (dec.next_picture(p)) got.push_back({std::move(p)});
            std::vector<Out> conv_now;
            if (!two_stage) conv_now = convert_inline(got);
            const std::uint64_t en = dec.ended() ? dec.end_need() : 0, fn = dec.failed() ? dec.fail_need() : 0;
            l.lock();
            consumed = feeding;
            for (Raw& r : got) raw.push_back(std::move(r));
            for (Out& o : conv_now) outs.push_back(std::move(o));
            if (en) end_need = en;
            if (fn) { fail_need = fn; error = dec.error(); }
            if (!got.empty()) cv_conv.notify_one();
            cv_done.notify_all();
        }
    }
    void run_conv() {   // the converter thread: the oldest decoded picture into strips (every macroblock)
        std::unique_lock<std::mutex> l(mu);
        std::vector<std::uint8_t> rgba;
        for (;;) {
            cv_conv.wait(l, [&] { return stop || !raw.empty(); });
            if (stop) return;
            Raw r = std::move(raw.front());   // (it stays "known" through its need while converting: see settled)
            const std::uint64_t g = gen;
            const std::uint64_t need = r.p.need;
            converting = true;
            l.unlock();
            const std::uint32_t mbw = std::uint32_t((r.p.display_w + 15) / 16), mbh = std::uint32_t((r.p.display_h + 15) / 16);
            auto strips = std::make_shared<std::vector<std::uint8_t>>();
            make_strips(r.p, rgba, *strips, mbw * mbh);
            l.lock();
            converting = false;
            if (g == gen && !raw.empty() && raw.front().p.need == need) {
                raw.pop_front();
                outs.push_back({need, r.p.display_w, r.p.display_h, mbw * mbh, std::move(strips)});
                cv_done.notify_all();
                cv_work.notify_one();
            }
        }
    }
};

struct Movie {
    Mpeg2Decoder dec;
    gaddr cb_fn[4] = {}, cb_data[4] = {};
    std::uint64_t pictures = 0;
    bool end = false;
    std::vector<std::uint8_t> rgba, strips;
    Ring* ring = nullptr;   // the ring its data comes from (the one ViBuf a CGtVideoDecoder owns)
    gaddr ring_at = 0;
    // perf (movie ahead)
    std::unique_ptr<Ahead> ahead;   // null: the game thread decodes (B3_MOVIE_AHEAD=0, or after a fallback)
    std::uint64_t fed = 0;          // the bytes the game thread's feeds have accounted since the decoder's reset
    std::uint64_t taken = 0;        // pictures returned since the decoder's reset
    bool in_cb = false;             // inside the no-data callback: bytes put now are provisional
    std::vector<std::vector<std::uint8_t>> provisional;
    bool diverged = false;          // the worker went past a cut in the stream: fall back at the next picture
};
std::map<gaddr, std::unique_ptr<Movie>> g_movies;   // by the sceMpeg's address

// the ViBuf's fields as the SDK's own code would leave them (no reader so far besides viBuf*; kept for a capture)
void publish(gaddr vb, const Ring& r) {
    const std::uint32_t units = r.count / kUnit, part = r.count % kUnit;
    const std::uint32_t start = (r.read / kUnit) % std::max(1u, r.size / kUnit);
    b3host::store<std::int32_t>(vb + 0x0C, static_cast<std::int32_t>(start));
    b3host::store<std::int32_t>(vb + 0x10, static_cast<std::int32_t>(units));
    b3host::store<std::int32_t>(vb + 0x14, static_cast<std::int32_t>(part));
    b3host::store<std::uint32_t>(vb + 0x48, static_cast<std::uint32_t>(r.total));
    b3host::store<std::uint32_t>(vb + 0x4C, static_cast<std::uint32_t>(r.total >> 32));
}
Ring& ring_of(const char* who, gaddr vb) {
    const auto it = g_rings.find(vb);
    if (it == g_rings.end()) stub_unexpected(who, "a ViBuf viBufCreate did not make");
    return it->second;
}
Movie& movie_of(const char* who, gaddr mp) {
    const auto it = g_movies.find(mp);
    if (it == g_movies.end()) stub_unexpected(who, "an sceMpeg sceMpegCreate did not make");
    return *it->second;
}

// The movie's ring: CGtVideoDecoder keeps its sceMpeg at +0x78 and its ViBuf at +0xC0 [C Prepare draft], so the ring is
// mp + 0x48. Any other pairing is not modelled.
Ring* ring_for(Movie& m, gaddr mp) {
    if (!m.ring) {
        const auto it = g_rings.find(mp + 0x48);
        if (it == g_rings.end()) stub_unexpected("sceMpegGetPicture", "no ViBuf at sceMpeg + 0x48 (CGtVideoDecoder's pair)");
        m.ring = &it->second;
        m.ring_at = mp + 0x48;
    }
    return m.ring;
}

// moviefeed: the pictures the worker's strips were written as (by guest address, the cached mirror), so gameview's feed
// refers to the strips instead of reading the picture back (b3native::platform::movie_picture); a serial per write.
// Valid while the movie runs: only sceMpegGetPicture writes its pictures then (B3_WATCH_WRITE on the picture memory,
// ddrewards: every store is GetPicture's but one guest clear before a movie's first picture); every movie lifetime event
// (sceMpegCreate / Reset / Delete) drops them all. B3PORT_SCENE_MOVIE_CHECK=1 compares each one used with guest memory.
struct Shown { std::shared_ptr<const std::vector<std::uint8_t>> strips; std::uint32_t bytes; std::uint64_t serial; };
std::map<gaddr, Shown> g_shown;
std::uint64_t g_shown_serial = 0;

// picture -> the RGB32 output: macroblock columns of 16 x (rows x 16) pixels, 64 bytes a row
void write_picture(Movie& m, const Mpeg2Picture& p, gaddr out, std::uint32_t mbs) {
    const int mbw = (p.display_w + 15) / 16, mbh = (p.display_h + 15) / 16;
    const std::uint32_t n = std::min<std::uint32_t>(mbs, static_cast<std::uint32_t>(mbw * mbh));
    make_strips(p, m.rgba, m.strips, n);
    b3host::copy_to_guest(cached(out), m.strips.data(), static_cast<std::uint32_t>(m.strips.size()));
    g_shown.erase(cached(out));   // (moviefeed: not the worker's strips any more)
}

// feed the ring's bytes to the decoder (in 64 KB pieces, as the DMA would)
bool feed_from_ring(Movie& m, Ring& r, std::vector<std::uint8_t>& tmp) {
    if (r.count == 0 || r.size == 0) return false;
    const std::uint32_t n = std::min({r.count, kUnit, r.size - r.read});
    tmp.resize(n);
    b3host::copy_from_guest(tmp.data(), r.data + r.read, n);
    r.read = (r.read + n) % r.size;
    r.count -= n;
    m.dec.feed(tmp.data(), n);
    return true;
}

// ---- perf (movie ahead): the game thread's side
// the movie a ring feeds (CGtVideoDecoder's pair: the ViBuf at sceMpeg + 0x48), null: none
Movie* movie_for_ring(gaddr vb) {
    const auto it = g_movies.find(vb - 0x48);
    return it == g_movies.end() ? nullptr : it->second.get();
}
// `n` ring bytes from `at` (wrapping), copied
std::vector<std::uint8_t> ring_bytes(const Ring& r, std::uint32_t at, std::uint32_t n) {
    std::vector<std::uint8_t> v(n);
    const std::uint32_t first = std::min(n, r.size - at % r.size);
    if (first) b3host::copy_from_guest(v.data(), r.data + at % r.size, first);
    if (n > first) b3host::copy_from_guest(v.data() + first, r.data, n - first);
    return v;
}
void ahead_put(Ahead& A, std::vector<std::uint8_t>&& bytes) {
    if (bytes.empty()) return;
    {
        std::lock_guard<std::mutex> l(A.mu);
        A.avail += bytes.size();
        A.chunks.push_back(std::move(bytes));
    }
    A.cv_work.notify_one();
}
// the stream's bytes [at, at + n) (dev check)
std::vector<std::uint8_t> ahead_bytes(Ahead& A, std::uint64_t at, std::size_t n) {
    std::vector<std::uint8_t> v;
    std::lock_guard<std::mutex> l(A.mu);
    std::uint64_t o = 0;
    for (const auto& c : A.chunks) {
        const std::uint64_t e = o + c.size();
        for (std::uint64_t k = std::max(o, at); k < std::min(e, at + n); ++k) v.push_back(c[std::size_t(k - o)]);
        o = e;
    }
    return v;
}
// R4 (spawnsafe): the decode-ahead, or none when the system refuses its thread (the game thread decodes then: the
// path a fallback already takes) -- an unguarded refusal ended the run, or terminated it with the converter running
std::unique_ptr<Ahead> make_ahead() {
    try {
        return std::make_unique<Ahead>();
    } catch (const std::system_error&) {
        b3port::spawn_note("the movie's decode-ahead");
        return nullptr;
    }
}
// the decoder reset (sceMpegReset): a new stream, seeded with the ring's bytes not yet fed
void ahead_reset(Movie& m, gaddr mp) {
    if (!movie_ahead_on()) return;
    if (!m.ahead) m.ahead = make_ahead();   // (after a fallback: back to decoding ahead)
    if (!m.ahead) return;
    Ahead& A = *m.ahead;
    {
        std::unique_lock<std::mutex> l(A.mu);
        A.reset_req = true;
        A.cv_work.notify_all();
        A.cv_done.wait(l, [&] { return !A.reset_req; });   // (the worker dropped the stream: idle until bytes come)
    }
    m.fed = m.taken = 0;
    m.diverged = false;
    m.provisional.clear();
    if (const auto it = g_rings.find(mp + 0x48); it != g_rings.end() && it->second.count)
        ahead_put(A, ring_bytes(it->second, it->second.read, it->second.count));
}
// the game thread's decoder takes over: fed the stream's first m.fed bytes, the pictures already returned dropped
void fall_back(Movie& m) {
    std::fprintf(stderr, "movie3: decode ahead: the stream was cut behind the worker; this movie is decoded on the game thread\n");
    m.ahead->halt();
    m.dec.reset();
    std::uint64_t left = m.fed;
    for (const auto& c : m.ahead->chunks) {
        if (!left) break;
        const std::size_t n = std::size_t(std::min<std::uint64_t>(left, c.size()));
        m.dec.feed(c.data(), n);
        left -= n;
    }
    Mpeg2Picture p;
    for (std::uint64_t k = 0; k < m.taken && m.dec.next_picture(p); ++k) {}
    m.ahead.reset();
    m.diverged = false;
}
// the feed's accounting: the ring's bytes the game thread's feed would take now (64 KB, as the DMA would)
bool account_feed(Movie& m, Ring& r, std::vector<std::uint8_t>& tmp) {
    if (r.count == 0 || r.size == 0) return false;
    const std::uint32_t n = std::min({r.count, kUnit, r.size - r.read});
    if (movie_ahead_check()) {
        tmp.resize(n);
        b3host::copy_from_guest(tmp.data(), r.data + r.read, n);
        if (ahead_bytes(*m.ahead, m.fed, n) != tmp)
            stub_unexpected("sceMpegGetPicture", "B3_MOVIE_AHEAD_CHECK: the ring's bytes changed after viBufEndPut");
        m.dec.feed(tmp.data(), n);
    }
    r.read = (r.read + n) % r.size;
    r.count -= n;
    m.fed += n;
    return true;
}
// a picture the worker made, into the RGB32 output (B3_MOVIE_AHEAD_CHECK: the game thread's own decode compared)
void write_ahead(Movie& m, const Ahead::Out& o, gaddr out, std::uint32_t mbs, bool from_finish) {
    const std::uint32_t n = std::min(mbs, o.n);
    b3host::copy_to_guest(cached(out), o.strips->data(), n * 1024u);
    if (std::size_t(n) * 1024u == o.strips->size()) g_shown[cached(out)] = {o.strips, n * 1024u, ++g_shown_serial};
    else g_shown.erase(cached(out));
    if (movie_ahead_check()) {
        Mpeg2Picture p;
        if (!m.dec.next_picture(p) || (!from_finish && p.need != o.need) || p.display_w != o.w || p.display_h != o.h)
            stub_unexpected("sceMpegGetPicture", "B3_MOVIE_AHEAD_CHECK: the worker's picture is not the game thread's");
        make_strips(p, m.rgba, m.strips, n);
        if (std::memcmp(m.strips.data(), o.strips->data(), std::size_t(n) * 1024u) != 0)
            stub_unexpected("sceMpegGetPicture", "B3_MOVIE_AHEAD_CHECK: the worker's picture differs");
    }
}

// ---- ViBuf
// int viBufCreate(ViBuf *f, u_long128 *data, u_long128 *tag, int size (64 KB units), TimeStamp *ts, int n_ts)
void vibuf_create(const CallArgs& a, CallResult& r) {
    const gaddr vb = arg(a, 0), data = cached(arg(a, 1));
    const std::uint32_t units = arg(a, 3);
    if (units < 3 || units > 256) stub_unexpected("viBufCreate", "ring of " + std::to_string(units) + " units");
    Ring& g = g_rings[vb];
    g = Ring{};
    g.data = data;
    g.size = units * kUnit;
    b3host::store<std::uint32_t>(vb + 0x00, data);
    b3host::store<std::uint32_t>(vb + 0x04, arg(a, 2));
    b3host::store<std::int32_t>(vb + 0x08, static_cast<std::int32_t>(units));
    b3host::store<std::int32_t>(vb + 0x18, static_cast<std::int32_t>(g.size));
    b3host::store<std::int32_t>(vb + 0x44, 1);
    publish(vb, g);
    stub_note("viBufCreate", "movie3: the ring is the platform's (no DMA tags, no semaphore; the decoder reads the bytes)");
    ret(r, 1);
}
void vibuf_reset(const CallArgs& a, CallResult& r) {
    const gaddr vb = arg(a, 0);
    Ring& g = ring_of("viBufReset", vb);
    if (Movie* m = movie_for_ring(vb); m && m->ahead && g.count) {   // perf (movie ahead): the stream is cut at m->fed
        Ahead& A = *m->ahead;
        std::lock_guard<std::mutex> l(A.mu);
        if (A.feeding > m->fed || A.consumed > m->fed) m->diverged = true;   // (the worker read past the cut)
        else {   // (only from the back: a deque keeps the other chunks where they are, one the worker may be reading)
            std::uint64_t start = A.avail;
            while (!A.chunks.empty() && start - A.chunks.back().size() >= m->fed) {
                start -= A.chunks.back().size();
                A.chunks.pop_back();
            }
            if (!A.chunks.empty() && start > m->fed)
                A.chunks.back().resize(A.chunks.back().size() - std::size_t(start - m->fed));   // (shrinks in place)
            A.avail = m->fed;
        }
    }
    g.read = g.count = 0;
    g.total = 0;
    publish(vb, g);
    ret(r, 1);
}
// void viBufBeginPut(ViBuf *f, u_char **ptr0, int *len0, u_char **ptr1, int *len1)
void vibuf_begin_put(const CallArgs& a, CallResult& r) {
    const gaddr vb = arg(a, 0);
    const Ring& g = ring_of("viBufBeginPut", vb);
    const std::int32_t space = std::max<std::int32_t>(0, std::int32_t(g.size) - 2 * std::int32_t(kUnit) - std::int32_t(g.count));
    const std::uint32_t at = (g.read + g.count) % g.size;
    const std::int32_t len0 = std::min<std::int32_t>(space, std::int32_t(g.size - at));
    b3host::store<std::uint32_t>(arg(a, 1), g.data + at);
    b3host::store<std::int32_t>(arg(a, 2), len0);
    b3host::store<std::uint32_t>(arg(a, 3), g.data);
    b3host::store<std::int32_t>(arg(a, 4), space - len0);
    r = CallResult{};
}
// void viBufEndPut(ViBuf *f, int size)
void vibuf_end_put(const CallArgs& a, CallResult& r) {
    const gaddr vb = arg(a, 0);
    Ring& g = ring_of("viBufEndPut", vb);
    const std::int32_t n = static_cast<std::int32_t>(arg(a, 1));
    if (n < 0 || std::uint32_t(n) > g.size - g.count) stub_unexpected("viBufEndPut", "size " + std::to_string(n));
    if (Movie* m = movie_for_ring(vb); m && m->ahead && n > 0) {   // perf (movie ahead): the bytes, for the worker
        std::vector<std::uint8_t> bytes = ring_bytes(g, g.read + g.count, std::uint32_t(n));
        if (m->in_cb) m->provisional.push_back(std::move(bytes));
        else ahead_put(*m->ahead, std::move(bytes));
    }
    g.count += std::uint32_t(n);
    g.total += std::uint32_t(n);
    publish(vb, g);
    r = CallResult{};
}
void vibuf_count(const CallArgs& a, CallResult& r) { ret(r, static_cast<std::int32_t>(ring_of("viBufCount", arg(a, 0)).count)); }
void vibuf_add_dma(const CallArgs& a, CallResult& r) {
    ring_of("viBufAddDMA", arg(a, 0));
    ret(r, 1);
}
void vibuf_nop(const CallArgs&, CallResult& r) { ret(r, 1); }   // Stop / RestartDMA: no DMA to hold
void vibuf_delete(const CallArgs& a, CallResult& r) {
    const gaddr vb = arg(a, 0);
    for (auto& [mp, m] : g_movies)
        if (m->ring_at == vb) { m->ring = nullptr; m->ring_at = 0; }
    g_rings.erase(vb);
    ret(r, 1);
}

// ---- libmpeg
void mpeg_init(const CallArgs&, CallResult& r) {
    stub_note("sceMpegInit", "movie3: libmpeg is native (platform_movie.cpp); the IPU and its DMAC handlers stay unused");
    ret(r, 0);
}
// sceMpeg *sceMpegCreate(sceMpeg *mp, u_char *work_area, int work_area_size)
void mpeg_create(const CallArgs& a, CallResult& r) {
    const gaddr mp = arg(a, 0);
    g_shown.clear();   // moviefeed: a movie's lifetime event -- the game may clear or reuse picture memory around it
    g_movies[mp] = std::make_unique<Movie>();
    if (movie_ahead_on()) g_movies[mp]->ahead = make_ahead();   // perf (movie ahead; R4: none if refused)
    for (unsigned k = 0; k < 0x48; k += 4) b3host::store<std::uint32_t>(mp + k, 0);
    ret(r, static_cast<std::int32_t>(mp));
}
void mpeg_delete(const CallArgs& a, CallResult& r) {
    g_shown.clear();   // moviefeed (as at create)
    g_movies.erase(arg(a, 0));
    ret(r, 0);
}
void mpeg_reset(const CallArgs& a, CallResult& r) {
    Movie& m = movie_of("sceMpegReset", arg(a, 0));
    if (movie_log())
        std::fprintf(stderr, "movie3: sceMpeg 0x%08X: reset after %llu pictures, VBlank %llu\n", arg(a, 0),
                     static_cast<unsigned long long>(m.pictures), static_cast<unsigned long long>(kernel().vblanks));
    m.dec.reset();
    m.end = false;
    m.pictures = 0;
    g_shown.clear();   // moviefeed: a (re)start -- the picture memory may be cleared before its first picture (ddrewards)
    ahead_reset(m, arg(a, 0));   // perf (movie ahead)
    b3host::store<std::int32_t>(arg(a, 0) + 8, 0);
    ret(r, 0);
}
void mpeg_clear_ref(const CallArgs& a, CallResult& r) {
    movie_of("sceMpegClearRefBuff", arg(a, 0));
    ret(r, 1);
}
// sceMpegCallback sceMpegAddCallback(sceMpeg *mp, sceMpegCbType type, sceMpegCallback func, void *data)
void mpeg_add_callback(const CallArgs& a, CallResult& r) {
    Movie& m = movie_of("sceMpegAddCallback", arg(a, 0));
    const std::uint32_t type = arg(a, 1);
    if (type > 3) stub_unexpected("sceMpegAddCallback", "callback type " + std::to_string(type));
    const gaddr prev = m.cb_fn[type];
    m.cb_fn[type] = arg(a, 2);
    m.cb_data[type] = arg(a, 3);
    ret(r, static_cast<std::int32_t>(prev));
}
void mpeg_is_end(const CallArgs& a, CallResult& r) { ret(r, movie_of("sceMpegIsEnd", arg(a, 0)).end ? 1 : 0); }

// perf (movie ahead): sceMpegGetPicture with the worker's pictures -- the game thread's loop below, its feeds as
// accounting only; a picture once the accounted bytes reach its need
void finish_ahead(Movie& m, gaddr out, std::uint32_t mbs, CallResult& r, bool count_picture) {
    Ahead& A = *m.ahead;
    {
        std::unique_lock<std::mutex> l(A.mu);
        A.cv_done.wait(l, [&] { return A.consumed >= m.fed || A.terminal(); });
        if (A.consumed != m.fed && !A.terminal()) { l.unlock(); m.diverged = true; }
    }
    if (m.diverged) {   // (cannot happen: the ring was dry, so every byte put was accounted)
        fall_back(m);
        m.dec.finish();
        Mpeg2Picture p;
        if (!m.dec.next_picture(p)) { m.end = true; ret(r, 0); return; }
        write_picture(m, p, out, mbs);
        if (count_picture) ++m.pictures;
        ret(r, 0);
        return;
    }
    if (movie_ahead_check()) m.dec.finish();
    Ahead::Out o;
    {
        std::unique_lock<std::mutex> l(A.mu);
        A.finish_req = true;
        A.finish_done = false;
        A.cv_work.notify_all();
        A.cv_done.wait(l, [&] { return A.finish_done && A.raw.empty(); });
        if (A.outs.empty()) { l.unlock(); m.end = true; ret(r, 0); return; }
        o = std::move(A.outs.front());
        A.outs.pop_front();
    }
    A.cv_work.notify_one();
    write_ahead(m, o, out, mbs, true);
    ++m.taken;
    if (count_picture) ++m.pictures;
    ret(r, 0);
}
void get_picture_ahead(Movie& m, gaddr mp, gaddr out, std::uint32_t mbs, Ring& g, CallResult& r) {
    Ahead& A = *m.ahead;
    static std::vector<std::uint8_t> tmp;
    unsigned starved = 0;
    for (;;) {
        {
            std::unique_lock<std::mutex> l(A.mu);
            A.cv_done.wait(l, [&] { return A.settled(m.fed); });
            if (A.picture_ready(m.fed)) {
                Ahead::Out o = std::move(A.outs.front());
                A.outs.pop_front();
                l.unlock();
                A.cv_work.notify_one();
                write_ahead(m, o, out, mbs, false);
                ++m.pictures;
                ++m.taken;
                b3host::store<std::int32_t>(mp + 0, o.w);
                b3host::store<std::int32_t>(mp + 4, o.h);
                b3host::store<std::int32_t>(mp + 8, static_cast<std::int32_t>(m.pictures));
                ret(r, 0);
                return;
            }
            if (A.fail_need && A.fail_need <= m.fed) {
                const std::string e = A.error;
                l.unlock();
                if (movie_ahead_check() && !m.dec.failed())
                    stub_unexpected("sceMpegGetPicture", "B3_MOVIE_AHEAD_CHECK: the worker failed, the game thread's decoder not");
                static bool told = false;
                if (!told) std::fprintf(stderr, "movie3: %s (the movie ends here)\n", e.c_str()), told = true;
                m.end = true;
                ret(r, -1);
                return;
            }
            if (A.end_need && A.end_need <= m.fed) {
                l.unlock();
                if (movie_ahead_check() && !m.dec.ended())
                    stub_unexpected("sceMpegGetPicture", "B3_MOVIE_AHEAD_CHECK: the worker ended, the game thread's decoder not");
                if (movie_log())
                    std::fprintf(stderr, "movie3: sceMpeg 0x%08X: end, %llu pictures, VBlank %llu\n", mp,
                                 static_cast<unsigned long long>(m.pictures), static_cast<unsigned long long>(kernel().vblanks));
                m.end = true;
                ret(r, 0);
                return;
            }
        }
        if (account_feed(m, g, tmp)) { starved = 0; continue; }
        // the ring is dry: libmpeg's no-data callback (type 1), as the IPU's input running out would call it
        if (m.cb_fn[1]) {
            const std::uint32_t before = g.count;
            m.in_cb = true;
            b3host::call_guest<int>(m.cb_fn[1], mp, 0u, m.cb_data[1]);
            m.in_cb = false;
            if (m.cb_data[1] && b3host::load<std::uint8_t>(m.cb_data[1] + 0x4D) != 0) {
                m.provisional.clear();   // (the 64 KB the callback put at the file's end are not the movie)
                g.read = (g.read + g.count) % g.size;
                g.count = 0;
                publish(m.ring_at, g);
                finish_ahead(m, out, mbs, r, true);
                return;
            }
            for (auto& b : m.provisional) ahead_put(A, std::move(b));
            m.provisional.clear();
            if (g.count != before) { starved = 0; continue; }
        }
        // a read in flight: the callback is called again, as libmpeg keeps calling it until data comes
        if (++starved > 100000) {
            std::fprintf(stderr, "movie3: no movie data after %u calls of the no-data callback; the movie ends\n", starved);
            finish_ahead(m, out, mbs, r, false);
            return;
        }
    }
}

// int sceMpegGetPicture(sceMpeg *mp, sceIpuRGB32 *rgb32, int mbcount): the next picture in display order
void mpeg_get_picture(const CallArgs& a, CallResult& r) {
    const gaddr mp = arg(a, 0), out = arg(a, 1);
    const std::uint32_t mbs = arg(a, 2);
    Movie& m = movie_of("sceMpegGetPicture", mp);
    Ring& g = *ring_for(m, mp);
    if (m.ahead && movie_fallback_at() && m.taken == movie_fallback_at()) {   // (dev: the fallback forced)
        { std::unique_lock<std::mutex> l(m.ahead->mu); m.ahead->cv_done.wait(l, [&] { return m.ahead->consumed >= m.fed || m.ahead->terminal(); }); }
        m.diverged = true;
    }
    if (m.ahead && m.diverged) fall_back(m);
    if (m.ahead) { get_picture_ahead(m, mp, out, mbs, g, r); return; }   // perf (movie ahead)
    static std::vector<std::uint8_t> tmp;
    Mpeg2Picture p;
    unsigned starved = 0;
    for (;;) {
        if (m.dec.next_picture(p)) {
            write_picture(m, p, out, mbs);
            ++m.pictures;
            b3host::store<std::int32_t>(mp + 0, p.display_w);
            b3host::store<std::int32_t>(mp + 4, p.display_h);
            b3host::store<std::int32_t>(mp + 8, static_cast<std::int32_t>(m.pictures));
            ret(r, 0);
            return;
        }
        if (m.dec.failed()) {
            static bool told = false;
            if (!told) std::fprintf(stderr, "movie3: %s (the movie ends here)\n", m.dec.error().c_str()), told = true;
            m.end = true;
            ret(r, -1);
            return;
        }
        if (m.dec.ended()) {   // the sequence end, every picture out
            if (movie_log())
                std::fprintf(stderr, "movie3: sceMpeg 0x%08X: end, %llu pictures, VBlank %llu\n", mp,
                             static_cast<unsigned long long>(m.pictures), static_cast<unsigned long long>(kernel().vblanks));
            m.end = true;
            ret(r, 0);
            return;
        }
        if (feed_from_ring(m, g, tmp)) { starved = 0; continue; }
        // the ring is dry: libmpeg's no-data callback (type 1), as the IPU's input running out would call it
        if (m.cb_fn[1]) {
            const std::uint32_t before = g.count;
            b3host::call_guest<int>(m.cb_fn[1], mp, 0u, m.cb_data[1]);
            // CGtVideoDecoder's callback at the file's end sets +0x4D and puts 64 KB that are not the movie: the
            // stream ends with what was decoded (the game closes or loops the movie after this call)
            if (m.cb_data[1] && b3host::load<std::uint8_t>(m.cb_data[1] + 0x4D) != 0) {
                g.read = (g.read + g.count) % g.size;
                g.count = 0;
                publish(m.ring_at, g);
                m.dec.finish();
                if (!m.dec.next_picture(p)) { m.end = true; ret(r, 0); return; }
                write_picture(m, p, out, mbs);
                ++m.pictures;
                ret(r, 0);
                return;
            }
            if (g.count != before) { starved = 0; continue; }
        }
        // a read in flight: the callback is called again, as libmpeg keeps calling it until data comes
        if (++starved > 100000) {
            std::fprintf(stderr, "movie3: no movie data after %u calls of the no-data callback; the movie ends\n", starved);
            m.dec.finish();
            if (m.dec.next_picture(p)) { write_picture(m, p, out, mbs); ret(r, 0); return; }
            m.end = true;
            ret(r, 0);
            return;
        }
    }
}

}  // namespace

// moviefeed: the shared strips the picture at `addr` (n bytes) was written from, if it was the worker's and is still
// that write (the game thread only)
bool movie_picture(gaddr addr, std::uint32_t n, std::shared_ptr<const std::vector<std::uint8_t>>* strips, std::uint64_t* serial) {
    const auto it = g_shown.find(cached(addr));
    if (it == g_shown.end() || it->second.bytes != n) return false;
    *strips = it->second.strips;
    *serial = it->second.serial;
    return true;
}

// the entries (platform.h B3NATIVE_MOVIE)
void movie_vibuf_create(const CallArgs& a, CallResult& r) { vibuf_create(a, r); }
void movie_vibuf_reset(const CallArgs& a, CallResult& r) { vibuf_reset(a, r); }
void movie_vibuf_begin_put(const CallArgs& a, CallResult& r) { vibuf_begin_put(a, r); }
void movie_vibuf_end_put(const CallArgs& a, CallResult& r) { vibuf_end_put(a, r); }
void movie_vibuf_count(const CallArgs& a, CallResult& r) { vibuf_count(a, r); }
void movie_vibuf_add_dma(const CallArgs& a, CallResult& r) { vibuf_add_dma(a, r); }
void movie_vibuf_nop(const CallArgs& a, CallResult& r) { vibuf_nop(a, r); }
void movie_vibuf_delete(const CallArgs& a, CallResult& r) { vibuf_delete(a, r); }
void movie_mpeg_init(const CallArgs& a, CallResult& r) { mpeg_init(a, r); }
void movie_mpeg_create(const CallArgs& a, CallResult& r) { mpeg_create(a, r); }
void movie_mpeg_delete(const CallArgs& a, CallResult& r) { mpeg_delete(a, r); }
void movie_mpeg_reset(const CallArgs& a, CallResult& r) { mpeg_reset(a, r); }
void movie_mpeg_clear_ref(const CallArgs& a, CallResult& r) { mpeg_clear_ref(a, r); }
void movie_mpeg_add_callback(const CallArgs& a, CallResult& r) { mpeg_add_callback(a, r); }
void movie_mpeg_is_end(const CallArgs& a, CallResult& r) { mpeg_is_end(a, r); }
void movie_mpeg_get_picture(const CallArgs& a, CallResult& r) { mpeg_get_picture(a, r); }

}  // namespace b3native::platform
