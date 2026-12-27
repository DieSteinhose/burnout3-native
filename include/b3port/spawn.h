// spawn.h -- spawnsafe (1.4.1): threads started on a play path that survive the system refusing a new thread.
//
// std::thread's constructor and std::async(std::launch::async, ...) throw std::system_error (EAGAIN: "Resource
// temporarily unavailable") when the system cannot make a thread: under memory pressure, or a process / user thread
// limit. Uncaught on the render thread that ended the game (a crash's sparks, build_sparks's worker pool, 2026-11-25).
// These helpers turn the refusal into the work done on the calling thread instead:
//   try_thread(pool, f)      a worker for a pool: false (f not started) when refused; the caller does the work itself
//   async_or_deferred(f)     std::async(std::launch::async, f), or the same work deferred (run by the future's get /
//                            wait, on the thread that asks) when refused; pollers ask future_done(f), not wait_for(0)
// A refused job is done on the thread that asks for it -- for the render thread, at its first poll: a hitch instead of a
// crash. A detached worker that loops (a disk writer, a read-ahead) cannot be done inline: its site skips it instead.
// $B3_SPAWN_FAIL=1 (checks) or spawn_fail_for_tests(true): every helper acts as if the system refused.
#ifndef B3PORT_SPAWN_H
#define B3PORT_SPAWN_H

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace b3port {

inline std::atomic<int>& spawn_fail_flag() {
    static std::atomic<int> f{[] { const char* e = std::getenv("B3_SPAWN_FAIL"); return e && *e == '1' ? 1 : 0; }()};
    return f;
}
inline void spawn_fail_for_tests(bool on) { spawn_fail_flag().store(on ? 1 : 0); }
inline bool spawn_refused() { return spawn_fail_flag().load(std::memory_order_relaxed) != 0; }

// (once per process: the first refusal is logged, the rest are not)
inline void spawn_note(const char* what) {
    static std::atomic<bool> told{false};
    if (!told.exchange(true)) {
        std::fprintf(stderr, "[spawn] the system refused a new thread (%s): carried on without it (see docs/native-renderer.md section 38)\n", what);
        std::fflush(stderr);
    }
}

template <class F>
bool try_thread(std::vector<std::thread>& pool, F&& f) {
    try {
        if (spawn_refused()) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
        pool.emplace_back(std::forward<F>(f));
        return true;
    } catch (const std::system_error&) {
        spawn_note("a worker pool");
        return false;
    }
}

// The work is kept in a shared_ptr so that the deferred fallback can run it after a refused launch (std::async takes
// its callable by value; a move-only one could not be tried twice)
template <class F>
auto async_or_deferred(F&& f) -> std::future<std::invoke_result_t<std::decay_t<F>&>> {
    auto p = std::make_shared<std::decay_t<F>>(std::forward<F>(f));
    try {
        if (spawn_refused()) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
        return std::async(std::launch::async, [p] { return (*p)(); });
    } catch (const std::system_error&) {
        spawn_note("a background job");
        return std::async(std::launch::deferred, [p] { return (*p)(); });
    }
}

// fxworkers (P4, 2026-12-19, the render-thread profile): one thread kept for a stream of jobs -- the window's effects
// started two std::async threads at every game tick (sparks, particles: 120 thread creations a second, ~0.75 % of the
// render thread on Windows). run(f) returns f's future, as async_or_deferred: the thread is made at the first job; if
// the system refuses it, that job and the later ones are deferred (done by the thread that asks, at its get / wait).
// Jobs run one at a time, in order. The destructor lets the queued jobs finish and joins. run() from one thread.
class JobThread {
public:
    JobThread() = default;
    ~JobThread() {
        {
            std::lock_guard<std::mutex> l(m_);
            stop_ = true;
        }
        cv_.notify_all();
        if (t_.joinable()) t_.join();
    }
    JobThread(const JobThread&) = delete;
    JobThread& operator=(const JobThread&) = delete;
    template <class F>
    auto run(F&& f) -> std::future<std::invoke_result_t<std::decay_t<F>&>> {
        using R = std::invoke_result_t<std::decay_t<F>&>;
        auto p = std::make_shared<std::decay_t<F>>(std::forward<F>(f));
        if (!started_ && !refused_) start();
        if (refused_) return std::async(std::launch::deferred, [p] { return (*p)(); });
        auto task = std::make_shared<std::packaged_task<R()>>([p] { return (*p)(); });
        std::future<R> fut = task->get_future();
        {
            std::lock_guard<std::mutex> l(m_);
            q_.emplace_back([task] { (*task)(); });
        }
        cv_.notify_one();
        return fut;
    }

private:
    void start() {
        try {
            if (spawn_refused()) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
            t_ = std::thread([this] { loop(); });
            started_ = true;
        } catch (const std::system_error&) {
            spawn_note("a job thread");
            refused_ = true;
        }
    }
    void loop() {
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> l(m_);
                cv_.wait(l, [this] { return stop_ || !q_.empty(); });
                if (q_.empty()) return;   // (stopping, nothing left)
                job = std::move(q_.front());
                q_.pop_front();
            }
            job();
        }
    }
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> q_;
    bool stop_ = false;
    bool started_ = false, refused_ = false;   // (the asking thread's)
    std::thread t_;
};

// A job's future is done when its work has finished -- or when it was deferred (a refused launch): get() then runs it
// here. Pollers use this instead of wait_for(0) == ready, which a deferred future never answers
template <class T>
bool future_done(const std::future<T>& f) {
    const std::future_status st = f.wait_for(std::chrono::seconds(0));
    return st == std::future_status::ready || st == std::future_status::deferred;
}

// Wait until a job's worker has stopped (before what it reads goes away); a deferred job (a refused launch) never
// started, so it is not run just to be dropped
template <class T>
void settle(std::future<T>& f) {
    if (f.valid() && f.wait_for(std::chrono::seconds(0)) != std::future_status::deferred) f.wait();
}

}  // namespace b3port

#endif
