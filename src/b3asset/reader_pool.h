// reader_pool.h -- readfix2 [6]: the CHD image's pool of decoders (discfs.cpp ChdCache), apart so a test can reach it.
// Readers take a handle and give it back; the first taken is the image's own (`first`), up to `max` are open at once,
// the others opened on demand by `open_more()` -- called with the lock released (an open reads the image's hunk map) --
// and a reader that finds none free and no more to open waits for one to come back.
#ifndef B3ASSET_READER_POOL_H
#define B3ASSET_READER_POOL_H

#include <condition_variable>
#include <mutex>
#include <vector>

namespace b3asset {

template <class H>
struct ReaderPool {
    std::mutex m;
    std::condition_variable cv;
    std::vector<H*> free;
    int open = 0;

    template <class Open>
    H* take(H* first, int max, Open&& open_more) {
        std::unique_lock<std::mutex> l(m);
        for (;;) {
            if (open == 0 && first) {   // (the first: the image's own handle)
                open = 1;
                return first;
            }
            if (!free.empty()) {
                H* f = free.back();
                free.pop_back();
                return f;
            }
            if (open < max) {
                ++open;
                l.unlock();
                if (H* f = open_more()) return f;
                l.lock();
                --open;
                // (cannot open another: wait for one -- by the free list, not a bare wait: one given back while this open
                // was failing, the lock released, sent its notify then; a bare wait missed it and waited for ever)
                if (open > 0) { cv.wait(l, [&] { return !free.empty(); }); continue; }
                return nullptr;
            }
            cv.wait(l);
        }
    }
    void give(H* f) {
        {
            std::lock_guard<std::mutex> l(m);
            free.push_back(f);
        }
        cv.notify_one();
    }
};

}  // namespace b3asset

#endif
