// settings_pub.h -- readfix2 [1]: the PC settings handed from the thread that owns and edits them (the renderer's: the
// PC SETTINGS page) to the others (native_play's game thread: the b3r_* getters) as an immutable snapshot. The owner
// publishes after each change; a reader takes the snapshot under the lock and keeps it while it reads -- no Settings,
// and none of its strings, copied or assigned across threads
#ifndef B3REPLAY_SETTINGS_PUB_H
#define B3REPLAY_SETTINGS_PUB_H

#include "b3settings/settings.h"

#include <memory>
#include <mutex>

namespace b3replay {

class SettingsPub {
public:
    // owner's thread: `s` as the others are to see it (the copy made outside the lock; a reader's old snapshot stays
    // whole until it lets go)
    void publish(const b3settings::Settings& s) {
        auto next = std::make_shared<const b3settings::Settings>(s);
        std::lock_guard<std::mutex> g(m_);
        snap_.swap(next);
    }
    // any thread: the last snapshot (null before the first publish)
    std::shared_ptr<const b3settings::Settings> get() const {
        std::lock_guard<std::mutex> g(m_);
        return snap_;
    }

private:
    mutable std::mutex m_;
    std::shared_ptr<const b3settings::Settings> snap_;
};

}  // namespace b3replay

#endif
