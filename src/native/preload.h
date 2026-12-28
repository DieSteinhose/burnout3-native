// src/native/preload.h -- audit34 (architecture audit §3.4: files preloaded, not read by sector): the GtFileSystem
// drive's files read whole on a worker, the game's reads copied from memory.
//
// Up to 1.5.x the drive (platform_gtfs.cpp) read each request's sectors from the host file inside the row, synchronous on
// the game's thread (discahead's read-ahead softened only the small reads in sequence: a load's bulk reads, the track's
// static.dat / streamed.dat, were read in place). Now an open starts a worker that reads the whole file in kChunk pieces
// into memory, and a read copies its bytes from there -- waiting, if the worker is not that far yet, only for the
// pieces it needs; the drive also starts the rest of the load's set when the load's first file opens (a track's folder:
// platform_gtfs.cpp). The game's reads are the same requests in the same order, the same bytes, the same virtual time:
// only when the host reads the disc changes (the golden, unchanged).
//
// Kept by key (the resolved host path, as the kept handles: an overlay or an alias that changes is another key) up to
// kBudget bytes; past that the least recently used no reader holds is dropped. A file larger than kMaxFile, and the
// streams (movies, RW Audio's banks: read in sequence, discahead's), are not preloaded. A worker's read that fails marks
// the entry failed and the game's read is done in place as before (its retries, its fatal error naming the file).
// spawnsafe: a refused worker reads the file at the first read that needs it (b3port::async_or_deferred).
// B3_DISC_PRELOAD=0: off (the reads as before).
#ifndef B3NATIVE_PRELOAD_H
#define B3NATIVE_PRELOAD_H

#include "b3port/spawn.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace b3native::platform::disc {

class Preloader {
public:
    static constexpr std::size_t kChunk = 1024 * 1024;
    static constexpr std::uint64_t kMaxFile = 64ull * 1024 * 1024;
    static constexpr std::uint64_t kBudget = 384ull * 1024 * 1024;

    // A positional read, any thread: up to n bytes at off, the count read or -1 (as b3asset::disc::File::read_at)
    using Reader = std::function<std::int64_t(std::uint64_t off, void* dst, std::size_t n)>;

    struct Entry {
        std::uint64_t size = 0;
        std::vector<std::uint8_t> data;
        std::mutex m;
        std::condition_variable cv;
        std::uint64_t ready = 0;   // bytes read from the start (under m)
        bool failed = false;       // (under m)
        std::future<void> job;
        std::uint64_t used = 0;    // (the cache's clock)
        long long change = 0;      // readfix2 [33]: the file's last change when read (the caller's stamp; 0: none)
    };

    static bool enabled() {
        static const bool on = [] { const char* e = std::getenv("B3_DISC_PRELOAD"); return !(e && e[0] == '0' && !e[1]); }();
        return on;
    }

    // The entry for `key` (size bytes, last changed at `change`), its worker started now when it is new; null: not
    // preloaded (too big, off). readfix2 [33]: one kept for the key but of another size or last change -- the file
    // replaced while the game runs -- is dropped and the file read anew (it had been given: the old bytes inside the old
    // size, the new file's past it)
    std::shared_ptr<Entry> start(const std::string& key, std::uint64_t size, Reader read, long long change = 0) {
        if (!enabled() || size == 0 || size > kMaxFile) return nullptr;
        if (auto it = cache_.find(key); it != cache_.end()) {
            if (it->second->size == size && it->second->change == change) {
                it->second->used = ++clock_;
                return it->second;
            }
            cache_.erase(it);   // (a reader still holding it keeps it, and its worker, until done)
        }
        make_room(size);
        auto e = std::make_shared<Entry>();
        e->size = size;
        e->change = change;
        e->data.resize(static_cast<std::size_t>(size));
        e->used = ++clock_;
        Entry* raw = e.get();
        ++started_;
        bytes_ += size;
        // (the worker has the entry by pointer: the entry owns the job, and dropping it waits for the worker first --
        // make_room, the destructor; the job is destroyed before the data: members in reverse order)
        e->job = b3port::async_or_deferred([raw, read = std::move(read)] {
            std::uint64_t at = 0;
            while (at < raw->size) {
                const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(kChunk, raw->size - at));
                std::size_t got = 0;
                for (int tries = 0; got < n && tries < 8; ++tries) {
                    const std::int64_t k = read(at + got, raw->data.data() + at + got, n - got);
                    if (k > 0) got += static_cast<std::size_t>(k);
                }
                std::lock_guard<std::mutex> l(raw->m);
                if (got < n) {
                    raw->failed = true;
                    raw->cv.notify_all();
                    return;
                }
                at += n;
                raw->ready = at;
                raw->cv.notify_all();
            }
        });
        cache_[key] = e;
        return e;
    }

    // n bytes at pos from `e` into dst, waiting for the worker as far as needed; false: the entry failed (the caller
    // reads in place)
    bool copy(Entry& e, std::uint64_t pos, void* dst, std::size_t n) {
        if (pos + n > e.size) return false;
        const std::uint64_t need = pos + n;
        {
            std::unique_lock<std::mutex> l(e.m);
            if (e.ready < need && !e.failed) {
                if (e.job.valid() && e.job.wait_for(std::chrono::seconds(0)) == std::future_status::deferred) {
                    l.unlock();
                    e.job.wait();   // spawnsafe: the refused worker's read, here
                    l.lock();
                } else {
                    const auto t0 = std::chrono::steady_clock::now();
                    e.cv.wait(l, [&] { return e.ready >= need || e.failed; });
                    waited_ns_ += static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
                    ++waits_;
                }
            }
            if (e.failed && e.ready < need) return false;
        }
        std::memcpy(dst, e.data.data() + pos, n);
        ++copies_;
        return true;
    }

    std::uint64_t started() const { return started_; }
    std::uint64_t copies() const { return copies_; }
    std::uint64_t waits() const { return waits_; }
    std::uint64_t waited_ns() const { return waited_ns_; }
    std::uint64_t bytes() const { return bytes_; }
    std::size_t kept() const { return cache_.size(); }

    ~Preloader() {
        for (auto& [k, e] : cache_)
            if (e->job.valid() && e->job.wait_for(std::chrono::seconds(0)) != std::future_status::deferred) e->job.wait();
    }

private:
    void make_room(std::uint64_t size) {
        std::uint64_t held = 0;
        for (const auto& [k, e] : cache_) held += e->size;
        while (held + size > kBudget) {
            auto old = cache_.end();
            for (auto it = cache_.begin(); it != cache_.end(); ++it)
                if (it->second.use_count() == 1 && (old == cache_.end() || it->second->used < old->second->used)) old = it;
            if (old == cache_.end()) break;   // (every entry held by a reader: over budget for now)
            held -= old->second->size;
            if (old->second->job.valid() && old->second->job.wait_for(std::chrono::seconds(0)) != std::future_status::deferred)
                old->second->job.wait();
            cache_.erase(old);
        }
    }

    std::map<std::string, std::shared_ptr<Entry>> cache_;
    std::uint64_t clock_ = 0, started_ = 0, copies_ = 0, waits_ = 0, waited_ns_ = 0, bytes_ = 0;
};

}  // namespace b3native::platform::disc

#endif
