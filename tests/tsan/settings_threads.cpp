// settings_threads.cpp -- readfix2 [1] under ThreadSanitizer (tools/native/tsan_settings.sh): the PC settings shared by
// the renderer (which owns and edits them: the PC SETTINGS page) and native_play's game thread (the b3r_* getters).
//   old: the safe-mode accessor as it was -- every read rewrites one shared copy (applied_ = safe_settings(settings_)),
//        from both threads, and the game thread reads the page's own settings while the page edits their strings;
//   new: the page edits and publishes (src/b3replay/settings_pub.h), the game thread reads its snapshot.
// ThreadSanitizer must report a data race in `old` and none in `new`.
#include "settings_pub.h"
#include "b3settings/safemode.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

namespace {
std::atomic<bool> stop{false};
std::size_t sink = 0;               // (the renderer's)
std::atomic<std::size_t> game_sink{0};   // (the game thread's: its own, so the test itself has no race)

struct OldPage {   // pcpage.h before readfix2
    b3settings::Settings settings_, applied_;
    b3settings::Settings& settings() { return applied_ = b3settings::safe_settings(settings_); }
};
struct NewPage {
    b3settings::Settings settings_, applied_;
    b3replay::SettingsPub pub_;
    void publish() { applied_ = b3settings::safe_settings(settings_); pub_.publish(applied_); }
    const b3settings::Settings& settings() const { return applied_; }
};
void edit(b3settings::Settings& s, int i) {   // the page's edits: a long folder (no small-string buffer), a value
    s.hd_pack_dir = "C:/Users/player/Documents/Burnout 3 HD textures/SLUS-21050/" + std::to_string(i);
    s.music_folder = "D:/Music/a folder long enough to leave the inline buffer/" + std::to_string(i % 7);
    s.fov = 70 + i % 30;
}
}  // namespace

int main(int argc, char** argv) {
    const bool old = argc > 1 && std::strcmp(argv[1], "old") == 0;
    constexpr int kEdits = 20000;
    if (old) {
        OldPage page;
        edit(page.settings_, 0);
        std::thread game([&] {   // native_play's thread: b3r_* getters each VBlank
            while (!stop.load()) game_sink += page.settings().hd_pack_dir.size() + std::size_t(page.settings().fov);
        });
        for (int i = 0; i < kEdits; ++i) {   // the renderer: the page's edits, the frame's reads
            edit(page.settings_, i);
            sink += page.settings().music_folder.size();
        }
        stop.store(true);
        game.join();
    } else {
        NewPage page;
        edit(page.settings_, 0);
        page.publish();
        std::thread game([&] {
            while (!stop.load()) {
                const auto snap = page.pub_.get();
                game_sink += snap->hd_pack_dir.size() + std::size_t(snap->fov) + snap->music_folder.size();
            }
        });
        for (int i = 0; i < kEdits; ++i) {
            edit(page.settings_, i);
            page.publish();
            sink += page.settings().music_folder.size();
        }
        stop.store(true);
        game.join();
    }
    std::printf("settings_threads %s: %zu %zu\n", old ? "old" : "new", sink, game_sink.load());
    return 0;
}
