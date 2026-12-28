// box_language.h -- langfix: the language of native_play's message boxes (start_words.h), and when it may be looked up.
// Once the run has settled its language (settle(): the player's LANGUAGE, or with none chosen the disc's own; "" is
// English and settled too), every box takes it without touching a file. Before that, a box at the start may read it
// (`read`: pc_settings.ini, the disc's language files); a stop path never does -- the game may be stuck in a read of
// that same disc or folder -- and says it in English. Whatever `read` throws: English. Header only, so the word test
// (tests/test_discfs.cpp) checks it without native_play.
#ifndef B3NATIVE_BOX_LANGUAGE_H
#define B3NATIVE_BOX_LANGUAGE_H

#include <atomic>
#include <mutex>
#include <string>
#include <utility>

namespace b3native {

class BoxLanguage {
public:
    // The run's language, once (a second call is ignored: what the boxes already said stays)
    void settle(std::string code) {
        const std::lock_guard<std::mutex> lock(m_);
        if (settled_.load(std::memory_order_acquire)) return;
        code_ = std::move(code);
        settled_.store(true, std::memory_order_release);
    }
    bool settled() const { return settled_.load(std::memory_order_acquire); }
    // stop_path: a box of the stop paths (the game stopped, not responding): nothing read
    template <class Read>
    std::string get(bool stop_path, Read&& read) const noexcept {
        if (settled_.load(std::memory_order_acquire)) return code_;   // (code_ is not written again once settled)
        if (stop_path) return {};
        try {
            return read();
        } catch (...) {
            return {};
        }
    }

private:
    std::mutex m_;
    std::atomic<bool> settled_{false};
    std::string code_;
};

}  // namespace b3native

#endif
