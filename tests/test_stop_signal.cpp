// test_stop_signal: tools/native/stop_signal.h (sigterm1). Each case in a child process of its own (the handlers and the
// watchdog are the process's): the first SIGTERM is only noted (the game then ends as QUIT GAME), a second ends the
// process after the cleanup step, the watchdog ends a process stuck after the first, and SDL started afterwards leaves
// the signals to us (the bug: SDL_Init put its own handler there, which only queues an event nobody read offscreen).
#include "test.h"

#include "stop_signal.h"

#include <SDL3/SDL.h>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace {

// runs `body` in a child; returns its wait status
template <class F> int in_child(F body) {
    std::fflush(nullptr);
    const pid_t pid = fork();
    if (pid == 0) _exit(body());
    int st = 0;
    waitpid(pid, &st, 0);
    return st;
}

int g_pipe[2];
void mark_last() { const char c = 'L'; (void)!write(g_pipe[1], &c, 1); }

}  // namespace

TEST(first_signal_is_noted_and_the_process_goes_on) {
    const int st = in_child([] {
        b3native::stop_signal::install(nullptr, 60000);
        if (b3native::stop_signal::pending() != 0) return 1;
        std::raise(SIGTERM);
        const char* hint = std::getenv("SDL_NO_SIGNAL_HANDLERS");
        return b3native::stop_signal::pending() == SIGTERM && hint && std::strcmp(hint, "1") == 0 ? 0 : 2;
    });
    CHECK(WIFEXITED(st));
    CHECK(WEXITSTATUS(st) == 0);
}

TEST(sigint_and_sighup_too) {
    for (int sig : {SIGINT, SIGHUP}) {
        const int st = in_child([sig] {
            b3native::stop_signal::install(nullptr, 60000);
            std::raise(sig);
            return b3native::stop_signal::pending() == sig ? 0 : 1;
        });
        CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    }
}

TEST(second_signal_ends_the_process_after_the_cleanup) {
    CHECK(pipe(g_pipe) == 0);
    const int st = in_child([] {
        close(g_pipe[0]);
        b3native::stop_signal::install(mark_last, 60000);
        std::raise(SIGTERM);
        std::raise(SIGTERM);
        return 3;   // (not reached)
    });
    close(g_pipe[1]);
    char c = 0;
    const ssize_t n = read(g_pipe[0], &c, 1);
    close(g_pipe[0]);
    CHECK(WIFSIGNALED(st));
    CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM);
    CHECK(n == 1 && c == 'L');
}

TEST(watchdog_ends_a_stuck_process) {
    const auto t0 = std::chrono::steady_clock::now();
    const int st = in_child([] {
        b3native::stop_signal::install(nullptr, 300);
        std::raise(SIGINT);
        std::this_thread::sleep_for(std::chrono::seconds(10));   // a game thread that never reaches its VBlank
        return 4;
    });
    const auto took = std::chrono::steady_clock::now() - t0;
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 128 + SIGINT);
    CHECK(took >= std::chrono::milliseconds(300));
    CHECK(took < std::chrono::seconds(3));
}

TEST(sdl_started_afterwards_leaves_the_signals_to_us) {
    const int st = in_child([] {
        b3native::stop_signal::install(nullptr, 60000);
        if (!SDL_Init(SDL_INIT_EVENTS)) return 5;
        std::raise(SIGTERM);
        const int got = b3native::stop_signal::pending();
        SDL_Quit();
        return got == SIGTERM ? 0 : 1;
    });
    CHECK(WIFEXITED(st));
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

// the control, the bug itself: with no handler of ours, SDL_Init puts its own on SIGTERM (SDL only takes a signal still at
// its default), and a SIGTERM no longer ends the process: it only queues an SDL_EVENT_QUIT (which an offscreen run never
// reads). So the case above is not empty: it is install() that keeps the signals ours
TEST(control_without_install_sdl_swallows_sigterm) {
    const int st = in_child([] {
        if (!SDL_Init(SDL_INIT_EVENTS)) return 5;
        std::raise(SIGTERM);
        SDL_Quit();
        return 0;   // still here: SDL's handler took it
    });
    CHECK(WIFEXITED(st));
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

TEST_MAIN("test_stop_signal: SIGINT / SIGTERM / SIGHUP end the run as QUIT GAME does (sigterm1)")
