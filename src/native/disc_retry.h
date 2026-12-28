// src/native/disc_retry.h -- readbackoff (2026-12-17): a disc read that fails for a moment waits and tries again
// before it is fatal.
//
// disc::File::read (platform_disc.cpp) read the bytes up to 8 times at once and then stopped the game naming the file. A
// host file system under pressure can fail a read for longer than that: two copies of the game died in a check with
// "reading _FEMAIN.M2V failed: 0 of 65536 bytes (errno 12)" -- WSL's 9P client out of memory while six copies and builds
// ran; on a player's PC a USB or network drive that drops for a moment, or a system short of memory, is the same. Now an
// error that can pass -- EAGAIN, ENOMEM, EINTR, EIO (Windows: out of memory or system resources, a device I/O error, a
// network drive's error, a timeout), or a read that returned nothing and said nothing -- is tried again after 10 ms, then
// 20, 40 ... up to about 2 s in all; any other error as before (8 tries at once). The same bytes, from the same reads; the
// first wait on a file is logged once. After the waits the error is fatal as it was.
#ifndef B3NATIVE_DISC_RETRY_H
#define B3NATIVE_DISC_RETRY_H

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

namespace b3native::platform::disc {

inline constexpr int kImmediateTries = 8;
inline constexpr std::uint32_t kFirstWaitMs = 10, kTotalWaitMs = 2000;

// An error a later read may not have: -1 (the reader said nothing), EAGAIN, ENOMEM, EINTR, EIO
inline bool transient_error(int e) {
    return e == -1 || e == 0 || e == EAGAIN || e == ENOMEM || e == EINTR || e == EIO
#ifdef EWOULDBLOCK
           || e == EWOULDBLOCK
#endif
        ;
}

struct ReadOutcome {
    std::size_t done = 0;            // bytes read (n: all)
    int last_error = 0;              // the last failure's error (0: none)
    std::uint32_t waited_ms = 0;     // the time spent waiting between tries
    bool retried = false;            // some read had to be tried again
};

// `n` bytes at `offset` into `dst` through read(offset, dst, n) -> the count or -1; error() gives the error of the read
// that just failed (errno, or a Windows code mapped to one); sleep_ms(ms) waits. Reads in place, tries again as above.
template <class Read, class Error, class Sleep>
ReadOutcome read_retrying(Read&& read, Error&& error, Sleep&& sleep_ms, std::uint64_t offset, void* dst, std::size_t n) {
    ReadOutcome o;
    std::uint32_t wait = kFirstWaitMs;
    int tries = 0;
    while (o.done < n) {
        const std::int64_t got = read(offset + o.done, static_cast<std::uint8_t*>(dst) + o.done, n - o.done);
        if (got > 0) {
            o.done += static_cast<std::size_t>(got);
            continue;   // (progress: a short read goes on from where it stopped)
        }
        o.retried = true;
        o.last_error = got < 0 ? error() : -1;
        if (o.last_error == 0) o.last_error = -1;
        if (++tries < kImmediateTries) continue;   // (as before: a few tries at once)
        if (!transient_error(o.last_error) || o.waited_ms >= kTotalWaitMs) break;
        const std::uint32_t w = std::min(wait, kTotalWaitMs - o.waited_ms);
        sleep_ms(w);
        o.waited_ms += w;
        wait *= 2;
    }
    if (o.done == n && !o.retried) o.last_error = 0;
    return o;
}

// fsrobust2 (the clang carselect flake, 2026-12-18): a disc file's lookup or open that could not be answered is tried
// again on the same schedule -- RW Audio's open of OVID/MOVIE.RWS failed once under load (WSL's 9P mount), the lookup's
// "not there" was kept for the run, and the IOP answered the stream's reads from a stale buffer (the intro movie never
// started). attempt() -> true when answered (opened, or a lookup that gave its answer); sleep_ms(ms) waits.
struct TryOutcome {
    bool ok = false;                 // attempt() answered
    int tries = 0;                   // the attempts made
    std::uint32_t waited_ms = 0;     // the time spent waiting between them
};
template <class Attempt, class Sleep>
TryOutcome try_retrying(Attempt&& attempt, Sleep&& sleep_ms) {
    TryOutcome o;
    std::uint32_t wait = kFirstWaitMs;
    for (;;) {
        ++o.tries;
        if (attempt()) { o.ok = true; return o; }
        if (o.tries < kImmediateTries) continue;   // (a few tries at once)
        if (o.waited_ms >= kTotalWaitMs) return o;
        const std::uint32_t w = std::min(wait, kTotalWaitMs - o.waited_ms);
        sleep_ms(w);
        o.waited_ms += w;
        wait *= 2;
    }
}

// fsrobust2: disc lookups kept for the run (perf15's memo: the disc does not change while the game runs), the rule the
// flake broke -- an answer is kept, found or not there; a lookup the host could not answer (after try_retrying's waits)
// is not, so the next lookup of that name asks the host again. lookup(key, error) -> the host path ("" not there), error
// set when it could not answer. Any thread.
class LookupMemo {
public:
    template <class Lookup, class Sleep>
    std::string get(const std::string& key, Lookup&& lookup, Sleep&& sleep_ms, TryOutcome* outcome = nullptr) {
        {
            std::lock_guard<std::mutex> l(m_);
            if (const auto it = memo_.find(key); it != memo_.end()) {
                if (outcome) *outcome = TryOutcome{true, 0, 0};
                return it->second;
            }
        }
        std::string host;
        const TryOutcome t = try_retrying(
            [&] {
                bool error = false;
                host = lookup(key, error);
                return !error;
            },
            sleep_ms);
        if (outcome) *outcome = t;
        if (!t.ok) return {};
        std::lock_guard<std::mutex> l(m_);
        memo_.emplace(key, host);
        return host;
    }
    std::size_t size() const {
        std::lock_guard<std::mutex> l(m_);
        return memo_.size();
    }

private:
    mutable std::mutex m_;
    std::unordered_map<std::string, std::string> memo_;
};

// fsrobust2: said once per name -- a file's lookup or open that had to wait, or still failed (the log names it once)
class SaidOnce {
public:
    bool first(const std::string& what) {
        std::lock_guard<std::mutex> l(m_);
        return said_.emplace(what, true).second;
    }

private:
    std::mutex m_;
    std::unordered_map<std::string, bool> said_;
};

}  // namespace b3native::platform::disc

#endif
