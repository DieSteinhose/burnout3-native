// LiveFeed (src/b3replay/live.h): the live session's records decoded into ticks, from the shared-memory ring (live1,
// §13) or the in-process feed (inproc1, §23). No SDL here (tests/test_inproc.cpp links it alone).
#include "live.h"
#include "garagecam.h"   // garagecam1
#include "orbitcam.h"    // orbitcam1
#include "finishcam.h"   // finishcam1
#include "takedowncam.h"   // takedowncam
#include "replaycams.h"  // replaycams
#include "b3port/spawn.h"   // feedthread (spawnsafe)

#include <algorithm>
#include <atomic>
#include <set>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <condition_variable>
#include <mutex>
#include <thread>
#include "b3report/thread_name.h"   // feedthread (last: it includes windows.h)

namespace b3replay {

namespace {

// (the decoded ticks kept: LiveFeed::keep_ticks, 1200 = 20 s by default; display delay and camera keys need a few)
constexpr std::size_t kGapTicks = 60;          // the offline reader's segment gap (capture.cpp)

}  // namespace

void VehicleMotion::apply(Tick& t) {
    const auto key = [](const Vehicle& v) { return std::uint64_t(v.id) << 32 | v.data; };
    const auto moved = [](const Mem& m, const Vehicle& v) {
        for (int k = 0; k < 3; ++k) if (std::fabs(v.main.r[3][k] - m.pos[k]) > 1e-5f) return true;
        return false;
    };
    bool world = false;   // something moves in this tick: the game is running
    for (const Vehicle& v : t.vehicles) {
        const auto it = mem_.find(key(v));
        if (it != mem_.end() && moved(it->second, v)) { world = true; break; }
    }
    for (Vehicle& v : t.vehicles) {
        auto [it, fresh] = mem_.try_emplace(key(v));
        Mem& m = it->second;
        const float* p = v.main.r[3];
        if (fresh) {
            std::memcpy(m.pos, p, sizeof m.pos);
            m.poll = t.poll;
            m.now = t.now;
        } else if (moved(m, v)) {
            const std::uint32_t gap = t.poll - m.poll;
            // the time between: the game's own timer (gWorld+0x20: a 50 Hz disc's ticks are 1/50 s), else the polls at 60
            const float dn = t.now - m.now;
            const float dt = dn > 0.001f && dn < 0.1f ? dn : float(gap) / 60.0f;
            float vel[3], s2 = 0;
            for (int k = 0; k < 3; ++k) {
                vel[k] = gap > 0 ? (p[k] - m.pos[k]) / dt : 0.0f;
                s2 += vel[k] * vel[k];
            }
            m.known = gap >= 1 && gap <= 4 && s2 < 150.0f * 150.0f;
            if (m.known) std::memcpy(m.vel, vel, sizeof m.vel);
            else std::memset(m.vel, 0, sizeof m.vel);
            std::memcpy(m.pos, p, sizeof m.pos);
            m.poll = t.poll;
            m.now = t.now;
            m.still = 0;
        } else if (world && ++m.still >= 3) {   // the others move, this one does not: stopped
            std::memset(m.vel, 0, sizeof m.vel);
            m.known = true;
            m.poll = t.poll;
            m.now = t.now;
        }
        m.seen = t.poll;
        std::memcpy(v.motion, m.vel, sizeof v.motion);
        v.motion_known = m.known;
    }
    if (!t.vehicles.empty())
        for (auto it = mem_.begin(); it != mem_.end();)
            it = t.poll - it->second.seen > 600u ? mem_.erase(it) : std::next(it);
}

long LiveFeed::index_of_poll(std::uint32_t poll) const {
    for (std::size_t k = ticks_.size(); k-- > 0;)
        if (ticks_[k].poll == poll) return long(base_ + k);
    return -1;
}

int LiveFeed::drain(int max_records) {
    return inproc ? drain_inproc(max_records, Budget{}) : drain_ring(max_records, Budget{});
}

// feedbudget (live.h): the window's drain, bounded by the frame's decode time
int LiveFeed::drain(const Budget& b) {
    const int n = inproc ? drain_inproc(1 << 30, b) : drain_ring(1 << 30, b);
    if (b.until_ns && inproc && pending_) {
        ++budget_stops;
        budget_left_max = std::max<std::uint64_t>(budget_left_max, pending_records());
    }
    return n;
}

int LiveFeed::drain_ring(int max_records, const Budget& b) {
    if (state_ == State::kEnded) return 0;
    if (state_ == State::kNoWriter) {
        const std::uint64_t now = b3live::now_ns();
        if (now < next_open_ns_) return 0;
        next_open_ns_ = now + 250000000ull;
        if (!map_.open(name_, nullptr)) return 0;
        b3live::Header* h = map_.header();
        const std::uint64_t head = h->head.load(std::memory_order_acquire), key = h->key_at.load(std::memory_order_acquire);
        if (key != b3live::kNoKey && head - key <= h->capacity) {   // the latest keyframe is still in the ring
            pos_ = key;
            state_ = State::kSynced;
            image_.clear();
        } else {
            request_at_ = head;
            h->want_key.store(1, std::memory_order_release);
            state_ = State::kWaitKey;
        }
        std::fprintf(stderr, "[b3live] %s: writer found (%llu MB ring), %s\n", name_.c_str(),
                     static_cast<unsigned long long>(h->capacity >> 20), state_ == State::kSynced ? "starting at its keyframe" : "keyframe requested");
    }
    b3live::Header* h = map_.header();
    if (state_ == State::kWaitKey) {
        const std::uint64_t key = h->key_at.load(std::memory_order_acquire);
        if (key == b3live::kNoKey || key < request_at_) {
            const std::uint64_t now = b3live::now_ns();
            if (h->closed.load(std::memory_order_acquire)) state_ = State::kEnded;
            else if (now >= next_alive_ns_) { next_alive_ns_ = now + 1000000000ull; if (!b3live::writer_alive(h)) state_ = State::kEnded; }
            return 0;
        }
        pos_ = key;
        state_ = State::kSynced;
        image_.clear();
    }
    int n = 0;
    b3live::RecordHead rh{};
    auto resync = [&](const char* what) {
        ++resyncs;
        h->reader_resyncs.fetch_add(1, std::memory_order_relaxed);
        request_at_ = h->head.load(std::memory_order_acquire);
        h->want_key.store(1, std::memory_order_release);
        state_ = State::kWaitKey;
        seg_.active = false;
        std::fprintf(stderr, "[b3live] %s: %s at %llu, keyframe requested\n", name_.c_str(), what, static_cast<unsigned long long>(pos_));
    };
    while (n < max_records) {
        const int r = b3live::next_record(map_, pos_, rh, body_);
        if (r == 0) {
            if (h->closed.load(std::memory_order_acquire) && pos_ == h->head.load(std::memory_order_acquire)) state_ = State::kEnded;
            else if (const std::uint64_t now = b3live::now_ns(); now >= next_alive_ns_) {   // a game that ended without closing
                next_alive_ns_ = now + 1000000000ull;
                if (!b3live::writer_alive(h) && pos_ == h->head.load(std::memory_order_acquire)) {
                    std::fprintf(stderr, "[b3live] %s: the writer's process ended without closing the feed\n", name_.c_str());
                    state_ = State::kEnded;
                }
            }
            break;
        }
        if (r < 0) { resync("reader lapped"); break; }   // we fell a whole ring behind (or read a torn record)
        if (!decode(rh.kind, reinterpret_cast<const std::uint8_t*>(body_.data()), body_.size(), rh.ns)) { resync("malformed record"); break; }
        ++n;
        if (b.until_ns && budget_spent(b, n, b3live::now_ns(), rh.ns)) { ++budget_stops; break; }   // feedbudget
    }
    h->reader_pos.store(pos_, std::memory_order_relaxed);
    return n;
}

// One record into the image and the kept ticks (both sources).
bool LiveFeed::decode(std::uint32_t kind, const std::uint8_t* body, std::size_t n, std::uint64_t ns, std::uint64_t sched) {
    const std::uint64_t t0 = b3live::now_ns();   // perf
    if (kind == b3live::kKeyframe) { image_.clear(); ++keyframes; }
    Tick t;
    if (!cap_.apply_record(image_, body, n, t)) return false;
    sync_models(cap_);   // feedthread: the render side's copy (decoded here: the same object's state)
    if (decode_ms.size() < (4u << 20)) decode_ms.push_back(float(double(b3live::now_ns() - t0) * 1e-6) * (race_tick(t) ? -1.0f : 1.0f));
    ++records;
    if (verify) {
        const auto it = verify_index.find(t.poll);
        std::string what;
        if (it == verify_index.end()) ++verify_missing;
        else if (same_tick(t, cap_, verify->ticks[it->second], *verify, &what)) ++verified;
        else if (++verify_differ <= 5) std::fprintf(stderr, "[b3live] verify: poll %u differs (%s)\n", t.poll, what.c_str());
    }
    push(std::move(t), ns, sched);
    return true;
}

// inproc1 (§23): the in-process feed. Records arrive in order and are never overwritten, so the only keyframe is the
// producer's first (or one after a dropped record, over the feed's byte cap).
int LiveFeed::drain_inproc(int max_records, const Budget& b) {
    if (state_ == State::kEnded) return 0;
    if (!worker_tried_) {   // feedthread: the decode on its own thread (B3_FEED_THREAD=0 or a verify run: here)
        worker_tried_ = true;
        const char* e = std::getenv("B3_FEED_THREAD");
        if (!(e && e[0] == '0') && !verify) start_worker();
    }
    if (worker_) return drain_worker();
    const bool closed = inproc->closed();   // before take(): closed and nothing left = every record seen
    if (b3live::InprocRecord* got = inproc->take()) {
        if (!pending_) pending_ = got;
        else { b3live::InprocRecord* e = pending_; while (e->next) e = e->next; e->next = got; }
    }
    int n = 0;
    while (pending_ && n < max_records) {
        b3live::InprocRecord* r = pending_;
        pending_ = r->next;
        if (state_ != State::kSynced) {
            if (r->kind != b3live::kKeyframe) { inproc->release_one(r); continue; }   // after a drop: up to the next keyframe
            if (state_ == State::kNoWriter) std::fprintf(stderr, "[b3live] %s: in-process feed, first record\n", name_.c_str());
            state_ = State::kSynced;
            image_.clear();
        }
        const bool ok = decode(r->kind, r->body(), r->size, r->ns, r->sched);
        const std::uint64_t r_ns = r->ns;
        inproc->release_one(r);
        if (!ok) {
            ++resyncs;
            state_ = State::kWaitKey;
            seg_.active = false;
            inproc->request_key();
            std::fprintf(stderr, "[b3live] %s: malformed record, keyframe requested\n", name_.c_str());
            continue;
        }
        ++n;
        if (b.until_ns && budget_spent(b, n, b3live::now_ns(), r_ns)) break;   // feedbudget: the rest next frame
    }
    if (!pending_ && closed && state_ != State::kEnded) state_ = State::kEnded;
    return n;
}

// ---- feedthread (Q2) ----
// The in-process feed's records decoded on a thread of their own: the race's records took ~0.7 ms each on the render
// thread (the image written, Capture::decode: the HUD, the vehicles, the effects), one a game tick. The worker owns the
// image and the Capture (the decode's state); each decoded tick goes to the render thread in order with copies of the
// model headers and the HUD textures when they changed (FeedModels: all the render side reads of the capture). The
// render thread's drain takes the decoded ticks and pushes them as before: the same ticks, in the same order.
struct LiveFeed::FeedWorker {
    struct Decoded {
        Tick t;
        std::uint64_t ns = 0, sched = 0;
        bool keyframe = false, malformed = false, first = false;
        float ms = 0;
        std::optional<std::vector<ModelHead>> heads;
        std::optional<std::map<std::uint64_t, std::shared_ptr<const HudTexture>>> textures;
        std::vector<std::uint8_t> body;   // B3_FEED_CHECK=1: the record, decoded again on the render thread
    };
    bool check = false;
    b3live::Inproc& in;
    Image image;
    Capture cap;
    std::size_t heads_n = 0;
    std::uint64_t tex_v = ~std::uint64_t(0);
    bool synced = false, said_first = false;
    b3live::InprocRecord* pending = nullptr;
    // at most kMaxOut decoded ticks waiting for the render thread (~17 s of polls): past it the worker waits, so the records
    // queue in the Inproc again under its byte cap, as with the decode on the render thread (a render thread that stopped
    // taking them never piles up decoded ticks without a bound)
    static constexpr std::size_t kMaxOut = 1024;
    std::mutex m;
    std::condition_variable room;
    std::deque<Decoded> out;
    bool ended = false;
    std::atomic<bool> stop{false};
    std::atomic<std::size_t> in_flight{0};   // loadcache (LiveFeed::caught_up): records taken, not yet in `out` (or skipped)
    std::thread th;
    explicit FeedWorker(b3live::Inproc& i) : in(i) {}
    ~FeedWorker() {
        stop.store(true);
        { std::lock_guard<std::mutex> l(m); }   // (a worker between its check of `stop` and its wait sees the notify)
        room.notify_all();
        in.wake();
        if (th.joinable()) th.join();
        in.release(pending);
    }
    void run() {
        b3port::name_this_thread("feed");
        while (!stop.load()) {
            const std::uint32_t seen = in.seq();   // (before take: a record pushed after it wakes the wait below)
            const bool closed = in.closed();       // (before take: closed and nothing left = every record seen)
            if (b3live::InprocRecord* got = in.take()) {
                std::size_t k = 0;
                for (const b3live::InprocRecord* e = got; e; e = e->next) ++k;
                in_flight.fetch_add(k);
                if (!pending) pending = got;
                else { b3live::InprocRecord* e = pending; while (e->next) e = e->next; e->next = got; }
            }
            if (!pending) {
                if (closed) {
                    std::lock_guard<std::mutex> l(m);
                    ended = true;
                    return;
                }
                in.wait_more(seen);
                continue;
            }
            while (pending && !stop.load()) {
                b3live::InprocRecord* r = pending;
                pending = r->next;
                Decoded d;
                if (!synced) {
                    if (r->kind != b3live::kKeyframe) { in.release_one(r); in_flight.fetch_sub(1); continue; }   // after a drop: up to the next keyframe
                    synced = true;
                    image.clear();
                    d.first = !said_first;
                    said_first = true;
                }
                d.ns = r->ns;
                d.sched = r->sched;
                d.keyframe = r->kind == b3live::kKeyframe;
                if (d.keyframe) image.clear();
                if (check) d.body.assign(r->body(), r->body() + r->size);
                const std::uint64_t t0 = b3live::now_ns();
                const bool ok = cap.apply_record(image, r->body(), r->size, d.t);
                d.ms = float(double(b3live::now_ns() - t0) * 1e-6);
                in.release_one(r);
                if (!ok) {   // (as the render thread's drain did: wait for a keyframe)
                    d = Decoded{};
                    d.malformed = true;
                    synced = false;
                    in.request_key();
                } else {
                    if (cap.heads.size() != heads_n) { heads_n = cap.heads.size(); d.heads = cap.heads; }
                    if (cap.hud.textures_version != tex_v) { tex_v = cap.hud.textures_version; d.textures = cap.hud.textures; }
                }
                std::unique_lock<std::mutex> l(m);
                room.wait(l, [&] { return out.size() < kMaxOut || stop.load(); });
                if (stop.load()) return;
                out.push_back(std::move(d));
                in_flight.fetch_sub(1);
            }
        }
    }
};

LiveFeed::LiveFeed(std::string name) : name_(std::move(name)) {}

LiveFeed::~LiveFeed() {
    worker_.reset();   // (feedthread: stopped and joined first; its undecoded records released)
    if (inproc) inproc->release(pending_);
}

void LiveFeed::start_worker() {
    if (!inproc) return;
    auto w = std::make_unique<FeedWorker>(*inproc);
    const char* ck = std::getenv("B3_FEED_CHECK");
    w->check = ck && *ck == '1';
    try {
        if (b3port::spawn_refused()) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
        w->th = std::thread([p = w.get()] { p->run(); });
    } catch (const std::system_error&) {
        b3port::spawn_note("the feed's decode thread");   // (spawnsafe: decoded here as before)
        return;
    }
    worker_ = std::move(w);
    std::fprintf(stderr, "[b3live] %s: the feed decoded on a thread of its own (B3_FEED_THREAD=0: on this one)\n", name_.c_str());
}

void LiveFeed::sync_models(const Capture& c) {
    if (c.heads.size() != models_heads_) { models_heads_ = c.heads.size(); models_.heads = c.heads; }
    if (c.hud.textures_version != models_tex_) { models_tex_ = c.hud.textures_version; models_.hud.textures = c.hud.textures; }
}

// loadcache: every record the game handed over is in the ticks (none queued, none taken and not decoded, none decoded
// and not taken by the render thread)
bool LiveFeed::caught_up() const {
    if (!inproc) return true;
    if (inproc->queued_bytes() > 0 || pending_) return false;
    if (!worker_) return true;
    if (worker_->in_flight.load() > 0) return false;
    std::lock_guard<std::mutex> l(worker_->m);
    return worker_->out.empty();
}

int LiveFeed::drain_worker() {
    std::deque<FeedWorker::Decoded> got;
    bool ended;
    {
        std::lock_guard<std::mutex> l(worker_->m);
        got.swap(worker_->out);
        ended = worker_->ended;   // (set after its last decoded tick: every one of them is in `got`)
    }
    worker_->room.notify_one();
    int n = 0;
    for (FeedWorker::Decoded& d : got) {
        if (d.malformed) {
            ++resyncs;
            state_ = State::kWaitKey;
            seg_.active = false;
            std::fprintf(stderr, "[b3live] %s: malformed record, keyframe requested\n", name_.c_str());
            continue;
        }
        if (state_ != State::kSynced) {
            if (d.first) std::fprintf(stderr, "[b3live] %s: in-process feed, first record\n", name_.c_str());
            state_ = State::kSynced;
        }
        if (d.keyframe) ++keyframes;
        if (d.heads) { models_.heads = std::move(*d.heads); models_heads_ = models_.heads.size(); }
        if (d.textures) models_.hud.textures = std::move(*d.textures);
        if (worker_->check) {   // B3_FEED_CHECK=1 (dev): the record decoded here too (image_ / cap_: unused with the worker)
            if (d.keyframe) image_.clear();
            Tick t2;
            std::string what;
            bool same = cap_.apply_record(image_, d.body.data(), d.body.size(), t2) && same_tick(d.t, cap_, t2, cap_, &what);
            if (same && models_.heads != cap_.heads) { same = false; what = "model headers"; }
            if (same) {
                bool keys = models_.hud.textures.size() == cap_.hud.textures.size();
                for (auto a = models_.hud.textures.begin(), b = cap_.hud.textures.begin(); keys && a != models_.hud.textures.end(); ++a, ++b)
                    keys = a->first == b->first && a->second && b->second && a->second->w == b->second->w && a->second->h == b->second->h &&
                           a->second->rgba == b->second->rgba;
                if (!keys) { same = false; what = "HUD textures"; }
            }
            ++feed_checked;
            if (!same && ++feed_check_bad <= 5)
                std::fprintf(stderr, "[b3live] feed check: poll %u differs from the decode here (%s)\n", d.t.poll, what.c_str());
            if (feed_checked % 2000 == 0)
                std::fprintf(stderr, "[b3live] feed check: %llu ticks, %llu differed\n", static_cast<unsigned long long>(feed_checked),
                             static_cast<unsigned long long>(feed_check_bad));
        }
        if (decode_ms.size() < (4u << 20)) decode_ms.push_back(d.ms * (race_tick(d.t) ? -1.0f : 1.0f));
        ++records;
        push(std::move(d.t), d.ns, d.sched);
        ++n;
    }
    if (ended && state_ != State::kEnded) state_ = State::kEnded;
    return n;
}

std::optional<LiveFeed::Seg> LiveFeed::segment_at(std::size_t idx) const {
    if (seg_.id && idx >= seg_.first) return seg_;
    for (auto it = past_.rbegin(); it != past_.rend(); ++it)
        if (idx >= it->first && idx <= it->last_race + kGapTicks) return *it;
    return std::nullopt;
}

void LiveFeed::push(Tick&& t, std::uint64_t ns, std::uint64_t sched) {
    const std::size_t idx = base_ + ticks_.size();
    ++ticks_total;
    if (race_tick(t)) {
        if (!seg_.active || t.route_size != seg_.route_size || t.route_units != seg_.route_units || idx - seg_.last_race > kGapTicks) {
            if (seg_.id) {   // (kept for a late offscreen shot of one of its ticks: segment_at)
                past_.push_back(seg_);
                if (past_.size() > kPastSegments) past_.pop_front();
            }
            seg_ = Seg{true, seg_.id + 1, idx, idx, t.route_size, t.route_units, 0};
        }
        seg_.last_race = idx;
        ++seg_.race_ticks;
    } else if (seg_.active && idx - seg_.last_race <= kGapTicks && !ticks_.empty()) {
        // a gap inside a race (pause, camera cut): the last race state, as capture.cpp fills segment gaps
        const auto poll = t.poll, vb = t.vblank;
        t = ticks_.back();
        t.poll = poll;
        t.vblank = vb;
    } else if (seg_.active) {
        seg_.active = false;
    }
    if (t.host_hold && !ticks_.empty()) {
        // autosave1 (tools/native/save_screens.h): the game is on its AUTOSAVE page and the player is not to see it: this
        // tick shows what the previous one did (the page's own draws are dropped), as a gap inside a race does above
        const auto poll = t.poll, vb = t.vblank;
        const auto skip = t.skip_hint;
        const HostRaceTime race_time = t.race_time;
        const HostPaintSel paint_sel = t.paint_sel;   // paintsel
        const std::uint8_t replay = t.replay;         // replayview
        const HostElimTimer elim_timer = t.elim_timer;   // elim1
        const HostGear gear = t.gear;   // gearbox
        const HostHealth health = t.health;   // gh37
        const HostFriendDots friend_dots = t.friend_dots;   // online3
        const std::string online_wait = t.online_wait;     // online waits
        t = ticks_.back();
        t.poll = poll;
        t.vblank = vb;
        t.skip_hint = skip;
        t.race_time = race_time;   // todrace
        t.paint_sel = paint_sel;   // paintsel
        t.replay = replay;         // replayview
        t.elim_timer = elim_timer;   // elim1
        t.gear = gear;   // gearbox
        t.health = health;   // gh37
        t.friend_dots = friend_dots;   // online3
        t.online_wait = online_wait;   // online waits
        t.host_hold = true;
    }
    if (!warned_unbound_ && t.hud && t.hud->stats.unbound_texture) {   // font1: text would draw as solid blocks
        warned_unbound_ = true;
        std::fprintf(stderr, "[b3live] %s: poll %u: %u textured 2D triangles without a raster (the game's SetTexture calls not all"
                     " captured: a SetTexture path the capture does not hook?)\n", name_.c_str(), t.poll, t.hud->stats.unbound_texture);
    }
    GarageCam::instance().on_tick(t);   // garagecam1: the car pages' view (no input: 0 0)
    OrbitCam::instance().on_tick(t);    // orbitcam1: the race chase view's look (no input: 0 0)
    FinishCam::instance().on_tick(t);   // finishcam1: the set pieces after the finish (FINISH CAMERA; off: none)
    ReplayCams::instance().on_tick(t);  // replaycams: the replay viewer's angles (only while the game's replay plays)
    TakedownCam::instance().on_tick(t); // takedowncam: Revenge's takedown camera (TAKEDOWN CAMERA; Original: none)
    motion_.apply(t);   // photoblur: the vehicles' velocities (Vehicle::motion)
    ticks_.push_back(std::move(t));
    ns_.push_back(ns);
    sched_.push_back(sched);
    bytes_of_.push_back(tick_bytes(ticks_.back()));   // trafmem
    bytes_ += bytes_of_.back();
    if (on_push) on_push(ticks_.back());   // speedrun1
    trim();
}

// trafmem: a decoded tick's own bytes (its vectors; the shared records -- HUD, settings, fonts, trails -- are shared
// with the ticks around it and not counted)
std::size_t LiveFeed::tick_bytes(const Tick& t) {
    return sizeof(Tick) + t.vehicles.capacity() * sizeof(Vehicle) + t.hidden.capacity() * sizeof(std::uint16_t) +
           t.props.capacity() * sizeof(Prop) + t.anim.capacity() * sizeof(AnimMaterial) +
           t.trails.capacity() * sizeof(std::shared_ptr<const TrailEmitter>);
}

namespace {
std::mutex& pending_mu() { static std::mutex m; return m; }
std::multiset<std::uint32_t>& pending_polls() { static std::multiset<std::uint32_t> s; return s; }
std::atomic<std::uint32_t>& pending_hold_poll() { static std::atomic<std::uint32_t> p{0xFFFFFFFFu}; return p; }
void pending_publish() {   // (under pending_mu)
    const std::multiset<std::uint32_t>& s = pending_polls();
    pending_hold_poll().store(s.empty() ? 0xFFFFFFFFu : (*s.begin() > kPendingBack ? *s.begin() - kPendingBack : 0u),
                              std::memory_order_release);
}
}  // namespace
void pending_shot_add(std::uint32_t poll) {
    std::lock_guard<std::mutex> l(pending_mu());
    pending_polls().insert(poll);
    pending_publish();
}
void pending_shot_done(std::uint32_t poll) {
    std::lock_guard<std::mutex> l(pending_mu());
    const auto it = pending_polls().find(poll);
    if (it == pending_polls().end()) return;
    pending_polls().erase(it);
    pending_publish();
}
std::uint32_t pending_shot_hold() { return pending_hold_poll().load(std::memory_order_acquire); }

std::atomic<bool>& feed_hold_full() { static std::atomic<bool> f{false}; return f; }
std::atomic<std::uint32_t>& feed_hold_poll() { static std::atomic<std::uint32_t> p{0xFFFFFFFFu}; return p; }
std::atomic<std::size_t>& feed_tick_bytes() { static std::atomic<std::size_t> b{0}; return b; }

void LiveFeed::trim() {
    // (a longer keep_ticks holds race ticks only: a front-end tick carries the movie's captured picture, so 3600 of them
    // would hold gigabytes; before the race segment the window stays 1200)
    // (sparkdet: a race tick a pending shot still needs is kept past keep_ticks, up to kHoldCap)
    // (trafmem: past the window's 1200, keep_ticks' longer window within hold_wait_bytes)
    bool held = false;   // trafmem: the hold is what keeps the oldest tick
    // shothold: the shots asked while the game runs hold from the moment they are asked, front-end ticks too
    const std::uint32_t pending = pending_shot_hold();
    const std::uint32_t hold_now = std::min(hold_poll.load(std::memory_order_relaxed), pending);
    while (ticks_.size() > std::max<std::size_t>(keep_ticks, 64) || (ticks_.size() > kWindowTicks && !(seg_.active && base_ >= seg_.first)) ||
           (ticks_.size() > kWindowTicks && bytes_ > hold_wait_bytes())) {
        const bool race_trim = !(ticks_.size() > kWindowTicks && !(seg_.active && base_ >= seg_.first));
        const bool hold = race_trim && ticks_.front().poll >= hold_now;
        if (race_trim && hold_keeps(ticks_.front().poll, hold_now, ticks_.size(), bytes_)) { held = true; break; }
        if (!race_trim && hold_keeps(ticks_.front().poll, pending, ticks_.size(), bytes_)) { held = true; break; }   // (shothold)
        if (hold && !warned_hold_) {
            warned_hold_ = true;
            std::fprintf(stderr, "[b3live] %s: the shot hold reached %zu ticks (%zu MB): a later shot's bloom warm-up may be short\n", name_.c_str(),
                         ticks_.size(), bytes_ >> 20);
        }
        ticks_.pop_front(); ns_.pop_front(); sched_.pop_front(); ++base_;
        bytes_ -= bytes_of_.front();
        bytes_of_.pop_front();
    }
    feed_hold_full().store(hold_full(held, bytes_), std::memory_order_release);
    feed_hold_poll().store(hold_now, std::memory_order_release);   // (b3r_feed_full: the pending shots' hold too)
    feed_tick_bytes().store(ticks_.empty() ? 0 : bytes_ / ticks_.size(), std::memory_order_release);
}

}  // namespace b3replay

