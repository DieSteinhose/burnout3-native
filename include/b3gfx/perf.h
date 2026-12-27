// Frame timing capture (perf3, docs/native-renderer.md "Frame timing capture"): scoped CPU timers per stage of the frame,
// summarised once a second into the file named by B3_PERF_LOG. Header only; works on every platform (steady clock).
//
// Off (B3_PERF_LOG unset): every call is one load and a branch on a plain bool, no clock read, no memory traffic.
// On: a scope costs two clock reads and an add; the samples sit in fixed ring buffers (no allocation per frame); the
// render thread formats a line once a second (and, with B3_PERF_FRAMES, one a frame) and hands it to a writer thread.
// perflog (dev, 2026-12-19): the render thread never writes the files itself. In RTX window checks a Windows WriteFile
// under the once-a-second fflush took 0.03-1 s now and then, and every such frame looked like a freeze of the game. The
// hand-over is a lock-free byte ring per file (one producer, the render thread; one consumer, the writer): a line that
// does not fit is dropped whole and counted, never waited for; finish() writes what is queued, flushes, closes the files
// and reports the dropped lines.
//
// Two kinds of stage:
//   frame stages (kFeedDrain ... kLimiter): summed per frame on the render thread (Scope / add), one sample per frame
//   game stages  (kGameStep ... kGameHandover): one sample per VBlank / poll, written by the game thread through
//                b3r_perf_add (src/b3replay/inproc.cpp), each ring with one writer
// Scopes nest and are exclusive: the time of an inner scope is taken out of the one around it, so the stages add up.
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace b3perf {

enum Stage : int {
    // frame stages (render thread)
    kFrame = 0,        // the frame's wall time: from one frame's end to the next's (the rate; includes every stage below)
    kWaitSwapchain,    // SDL_WaitForGPUSwapchain (the low-latency modes' wait at the top of the loop)
    kFeedDrain,        // the game's records decoded into scene state
    kSceneUpdate,      // LiveScene::update (models, textures, uploads of new geometry)
    kDrawList,         // the draw list built from the tick on screen (view, HUD, overlays): top of the frame to draw_frame
    kDlInterp,         // inside kDrawList: LiveScene::frame + the blend (interpolation, camera, car state)
    kDlWorld,          // inside kDrawList: View::draw_list (the 3D items: track, cars, effects, particles)
    kDlHud,            // inside kDrawList: View::hud_list (the HUD and the 2D panels)
    kUpload,           // update_*/create_*: the CPU copy into the transfer buffer and the copy pass's recording
    kUploadSubmit,     // the upload command buffers' own SDL_SubmitGPUCommandBuffer
    kCmdScene,         // render_scene's command recording: the scene pass (the 3D draws, the sun, the pass splits)
    kCmdPost,          // the post passes' recording (zoom blur, bloom, depth of field)
    kCmdOverlay,       // the 2D stage's recording (draw_overlay)
    kCmdPresent,       // the present pass
    kAcquire,          // SDL_WaitAndAcquireGPUSwapchainTexture: a GPU-bound frame waits here (or in kSubmit)
    kSubmit,           // SDL_SubmitGPUCommandBuffer of the frame's command buffer
    kFence,            // SDL_WaitForGPUFences (offscreen draws, read-back)
    kLimiter,          // the frame limiter's wait (FRAME RATE LIMIT / battery saver), deliberate
    kStageFrameCount,
    // game stages (game thread; one sample per VBlank or poll)
    kGameStep = kStageFrameCount,   // the emulated game between two VBlank hooks (EE + VU + game code), without the pacing wait
    kGamePace,                      // the pacing wait (idle time: the game is faster than real time)
    kGamePoll,                      // the per-poll scene hook: guest reads, the record, the hand-over
    kGameHandover,                  // the hand-over alone (build the record's body is outside it; b3r_submit)
    kStageCount
};

enum Counter : int { kDraws = 0, kPasses, kSubmits, kUploads, kUploadBytes, kCounterCount };

inline const char* const kStageName[kStageCount] = {"frame",   "wait_swapchain", "feed_drain", "scene_update", "drawlist", "dl_interp", "dl_world", "dl_hud", "upload",
                                                    "upload_submit", "cmd_scene", "cmd_post", "cmd_overlay", "cmd_present", "acquire",
                                                    "submit",  "fence",          "limiter",    "game_step",    "game_pace", "game_poll",
                                                    "game_handover"};
inline const char* const kCounterName[kCounterCount] = {"draws", "passes", "submits", "uploads", "upload_bytes"};

inline std::uint64_t now_ns() {
    return std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

constexpr int kRing = 4096;   // samples kept per stage (a second at up to 4000 frames; the game's at 60 Hz needs 60)

// perflog: whole lines from one producer thread to one consumer thread; `put` never waits (a line that does not fit is
// refused), `take` writes everything queued to a file. Capacity: a power of two.
struct ByteRing {
    std::vector<char> buf;
    std::uint64_t mask = 0;
    std::atomic<std::uint64_t> head{0};   // bytes ever put (the producer's)
    std::atomic<std::uint64_t> tail{0};   // bytes ever taken (the consumer's)
    void init(std::size_t cap) { buf.assign(cap, 0); mask = cap - 1; }
    bool put(const char* p, std::size_t n) {
        if (buf.empty() || n > buf.size()) return false;
        const std::uint64_t h = head.load(std::memory_order_relaxed), t = tail.load(std::memory_order_acquire);
        if (buf.size() - (h - t) < n) return false;
        const std::size_t at = std::size_t(h & mask), first = std::min(n, buf.size() - at);
        std::memcpy(&buf[at], p, first);
        if (n > first) std::memcpy(&buf[0], p + first, n - first);
        head.store(h + n, std::memory_order_release);
        return true;
    }
    std::size_t take(std::FILE* f) {
        const std::uint64_t t = tail.load(std::memory_order_relaxed), h = head.load(std::memory_order_acquire);
        if (h == t) return 0;
        const std::size_t n = std::size_t(h - t), at = std::size_t(t & mask), first = std::min(n, buf.size() - at);
        if (f) {
            std::fwrite(&buf[at], 1, first, f);
            if (n > first) std::fwrite(&buf[0], 1, n - first, f);
        }
        tail.store(h, std::memory_order_release);
        return n;
    }
};

struct State {
    bool on = false;
    std::thread::id tid;   // the render thread (init_from_env's caller): frame stages and counters from others are ignored
    std::FILE* file = nullptr;
    std::FILE* frames_file = nullptr;   // startlag (dev): $B3_PERF_FRAMES: every frame's stages, one line each
    // frame stages: the current frame's sum (ns)
    std::uint64_t acc[kStageCount] = {};
    // rings of finished samples (ns, 32 bit: 4 s max; larger saturate)
    std::atomic<std::uint32_t> ring[kStageCount][kRing];
    std::atomic<std::uint64_t> head[kStageCount];   // samples ever written
    std::uint64_t read[kStageCount] = {};           // samples already summarised
    std::uint64_t counters[kCounterCount] = {};
    // the render thread's scope stack (exclusive nesting)
    int cur = -1;
    std::uint64_t cur_t0 = 0;
    // second bookkeeping
    std::uint64_t last_frame_ns = 0, sec_start_ns = 0;
    std::uint64_t frames = 0;
    bool header_done = false;
    std::string info;   // the first line's device description
    // perflog: the writer thread and its two queues (B3_PERF_LOG's lines, B3_PERF_FRAMES' lines)
    ByteRing out, frames_out;
    std::uint64_t dropped = 0, frames_dropped = 0;   // lines refused (a full queue), the render thread's counts
    std::thread writer;
    std::mutex writer_mu;
    std::condition_variable writer_cv;
    bool writer_stop = false;   // (under writer_mu)
    State() {
        for (auto& r : ring) for (auto& x : r) x.store(0, std::memory_order_relaxed);
        for (auto& h : head) h.store(0, std::memory_order_relaxed);
    }
    // a process that ends without finish() (an error path): the thread is left to the exit, never joined here (a joinable
    // std::thread would end the program; a join while a library is unloaded can wait on the loader)
    ~State() { if (writer.joinable()) writer.detach(); }
};

inline State& st() {
    static State s;
    return s;
}
inline std::atomic<bool> g_on_flag{false};   // mirrors st().on (one relaxed load on the hot path; the game thread reads it too)
inline bool on() { return g_on_flag.load(std::memory_order_relaxed); }

// perflog: the writer thread's loop: whatever is queued into its file, flushed, every 50 ms (or when told to stop)
inline void writer_main() {
    State& s = st();
    for (;;) {
        bool stop;
        {
            std::unique_lock<std::mutex> l(s.writer_mu);
            s.writer_cv.wait_for(l, std::chrono::milliseconds(50), [&] { return s.writer_stop; });
            stop = s.writer_stop;
        }
        if (s.out.take(s.file)) std::fflush(s.file);
        if (s.frames_out.take(s.frames_file)) std::fflush(s.frames_file);
        if (stop) return;
    }
}
// a whole line into its queue: dropped (and counted) when the queue is full, never waited for
inline void emit(ByteRing& r, std::uint64_t& dropped, const char* p, std::size_t n) {
    if (!r.put(p, n)) ++dropped;
}

// B3_PERF_LOG=<file>: starts the capture. Idempotent. Returns whether it is on.
inline bool init_from_env() {
    State& s = st();
    if (s.on) return true;
    const char* path = std::getenv("B3_PERF_LOG");
    if (!path || !*path) return false;
    s.file = std::fopen(path, "w");
    if (!s.file) {
        std::fprintf(stderr, "[b3perf] cannot write %s\n", path);
        return false;
    }
    s.on = true;
    s.tid = std::this_thread::get_id();
    std::fprintf(stderr, "[b3perf] frame timing into %s\n", path);
    s.out.init(std::size_t(1) << 20);   // (a line a second: minutes of a stalled disk)
    if (const char* fp = std::getenv("B3_PERF_FRAMES"); fp && *fp) {   // startlag (dev): each frame's stage times
        s.frames_file = std::fopen(fp, "w");
        if (s.frames_file) {
            s.frames_out.init(std::size_t(1) << 23);   // (8 MB: seconds of lines at thousands of frames a second)
            std::string h = "# t_ms";
            for (int k = 0; k < kStageFrameCount; ++k) h += std::string(" ") + kStageName[k];
            h += " uploads upload_bytes\n";
            emit(s.frames_out, s.frames_dropped, h.data(), h.size());
        }
    }
    s.writer_stop = false;
    s.writer = std::thread(writer_main);
    g_on_flag.store(true, std::memory_order_relaxed);
    return true;
}

// perflog: the capture's end (the render loop's): the writer writes what is queued, flushes and stops; the files are
// closed; lines refused on the way (a full queue) are reported. Idempotent; the capture is off after it.
inline void finish() {
    State& s = st();
    if (!s.on) return;
    g_on_flag.store(false, std::memory_order_relaxed);
    s.on = false;
    {
        std::lock_guard<std::mutex> l(s.writer_mu);
        s.writer_stop = true;
    }
    s.writer_cv.notify_one();
    if (s.writer.joinable()) s.writer.join();
    if (s.dropped || s.frames_dropped)
        std::fprintf(stderr, "[b3perf] %llu of the timing file's lines and %llu of the frames file's not written (the writer's queue full)\n",
                     static_cast<unsigned long long>(s.dropped), static_cast<unsigned long long>(s.frames_dropped));
    if (s.file) std::fclose(s.file);
    if (s.frames_file) std::fclose(s.frames_file);
    s.file = s.frames_file = nullptr;
}

inline void push(int stage, std::uint64_t ns) {
    State& s = st();
    const std::uint64_t h = s.head[stage].load(std::memory_order_relaxed);
    s.ring[stage][h % kRing].store(std::uint32_t(std::min<std::uint64_t>(ns, 0xFFFFFFFFull)), std::memory_order_relaxed);
    s.head[stage].store(h + 1, std::memory_order_release);
}

// A game-thread sample (the stage's single writer).
inline void sample(int stage, std::uint64_t ns) {
    if (on()) push(stage, ns);
}

// Render thread: adds to the current frame's sum of a stage.
inline bool mine() { return std::this_thread::get_id() == st().tid; }
inline void add(int stage, std::uint64_t ns) {
    if (on() && mine()) st().acc[stage] += ns;
}
inline void count(int c, std::uint64_t n = 1) {
    if (on() && mine()) st().counters[c] += n;
}

// Exclusive scoped timer: its time goes to `stage`, minus the scopes nested in it.
struct Scope {
    int stage = -1, parent = -1;
    Scope(int stage_) {
        if (!on() || !mine()) return;
        stage = stage_;
        State& s = st();
        const std::uint64_t t = now_ns();
        parent = s.cur;
        if (parent >= 0) s.acc[parent] += t - s.cur_t0;
        s.cur = stage;
        s.cur_t0 = t;
    }
    void end() {   // early end (the destructor does nothing after)
        if (stage < 0) return;
        State& s = st();
        const std::uint64_t t = now_ns();
        s.acc[stage] += t - s.cur_t0;
        s.cur = parent;
        s.cur_t0 = t;
        stage = -1;
    }
    ~Scope() { end(); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
// the stage currently being timed (-1: none), for a call that belongs to a different stage inside an upload
inline int current() { return on() && mine() ? st().cur : -1; }

inline void set_info(const std::string& s) { if (on()) st().info = s; }

inline double pct_ms(std::vector<std::uint32_t>& v, double q) {
    if (v.empty()) return 0;
    const std::size_t k = std::min(v.size() - 1, std::size_t(q * double(v.size() - 1) + 0.5));
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
    return double(v[k]) * 1e-6;
}

// Render thread, once per frame after everything (including the limiter's wait): closes the frame's sums into the rings
// and writes a line when a second has passed. `w` / `h`: the frame's pixel size.
inline void frame_end(int w, int h) {
    if (!on()) return;
    State& s = st();
    const std::uint64_t t = now_ns();
    if (s.last_frame_ns) s.acc[kFrame] = t - s.last_frame_ns;
    s.last_frame_ns = t;
    if (!s.sec_start_ns) s.sec_start_ns = t;
    if (s.acc[kFrame]) {   // (the first frame has no interval)
        for (int k = 0; k < kStageFrameCount; ++k) push(k, s.acc[k]);
        ++s.frames;
        if (s.frames_file) {   // startlag (dev): the frame's stages (ms) and the uploads counted so far this second
            char line[640];
            int n = std::snprintf(line, sizeof line, "%.3f", double(t) * 1e-6);
            for (int k = 0; k < kStageFrameCount && n > 0 && n < int(sizeof line); ++k)
                n += std::snprintf(line + n, sizeof line - std::size_t(n), " %.3f", double(s.acc[k]) * 1e-6);
            if (n > 0 && n < int(sizeof line))
                n += std::snprintf(line + n, sizeof line - std::size_t(n), " %llu %llu\n", static_cast<unsigned long long>(s.counters[kUploads]),
                                   static_cast<unsigned long long>(s.counters[kUploadBytes]));
            if (n > 0 && n < int(sizeof line)) emit(s.frames_out, s.frames_dropped, line, std::size_t(n));
            else ++s.frames_dropped;
        }
    }
    for (int k = 0; k < kStageFrameCount; ++k) s.acc[k] = 0;
    if (t - s.sec_start_ns < 1000000000ull) return;
    std::string line;   // (once a second)
    char b[96];
    if (!s.header_done) {
        line = "# b3perf 1 " + s.info + "\n# t_s frames fps size";
        for (int k = 0; k < kStageCount; ++k) line += std::string(" ") + kStageName[k] + "_avg " + kStageName[k] + "_p95 " + kStageName[k] + "_max";
        for (int c = 0; c < kCounterCount; ++c) line += std::string(" ") + kCounterName[c];
        line += " frame_p99";   // ownertests: after the counters, so the columns before it keep their places
        line += "\n# times in ms; frame stages sum over the frame (exclusive: they add up to frame); game_* are per VBlank / poll;"
                " counters are the second's totals; frame_p99: the second's 99th percentile frame time (its 1 % low)\n";
        s.header_done = true;
    }
    const double secs = double(t - s.sec_start_ns) * 1e-9;
    std::snprintf(b, sizeof b, "%.1f %llu %.1f %dx%d", double(t) * 1e-9, static_cast<unsigned long long>(s.frames), double(s.frames) / secs, w, h);
    line += b;
    std::vector<std::uint32_t> v;
    double frame_p99 = 0;
    for (int k = 0; k < kStageCount; ++k) {
        const std::uint64_t head = s.head[k].load(std::memory_order_acquire);
        std::uint64_t from = s.read[k];
        if (head - from > std::uint64_t(kRing)) from = head - kRing;
        v.clear();
        double sum = 0;
        for (std::uint64_t i = from; i < head; ++i) {
            const std::uint32_t x = s.ring[k][i % kRing].load(std::memory_order_relaxed);
            v.push_back(x);
            sum += double(x);
        }
        s.read[k] = head;
        const double mx = v.empty() ? 0.0 : double(*std::max_element(v.begin(), v.end())) * 1e-6;
        std::snprintf(b, sizeof b, " %.3f %.3f %.3f", v.empty() ? 0.0 : sum / double(v.size()) * 1e-6, pct_ms(v, 0.95), mx);
        line += b;
        if (k == kFrame) frame_p99 = pct_ms(v, 0.99);
    }
    for (int c = 0; c < kCounterCount; ++c) {
        std::snprintf(b, sizeof b, " %llu", static_cast<unsigned long long>(s.counters[c]));
        line += b;
        s.counters[c] = 0;
    }
    std::snprintf(b, sizeof b, " %.3f\n", frame_p99);
    line += b;
    emit(s.out, s.dropped, line.data(), line.size());
    s.writer_cv.notify_one();   // (the writer also looks every 50 ms)
    s.frames = 0;
    s.sec_start_ns = t;
}

}  // namespace b3perf

#define B3PERF_SCOPE(stage) ::b3perf::Scope b3perf_scope_##stage(::b3perf::stage)
