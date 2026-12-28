// bestfile.h -- a player's best-lap / best-time file (ghost1 .b3ghost, speedrun1 .b3best) read before it is replaced:
// one that is there but cannot be read at that moment (a virus scanner, a sync client, a folder gone offline for a
// moment) is never written over, and one that reads but cannot be used (damaged, another version's or another event's)
// is kept under another name beside it, never over another file. The paths are built as the callers always built them,
// so the files already saved are still found
#ifndef B3REPLAY_BESTFILE_H
#define B3REPLAY_BESTFILE_H

#include "b3port/fileio.h"

#include <filesystem>
#include <string>
#include <system_error>

namespace b3replay::bestfile {

enum class Old { kNone, kRead, kHeld };   // none there; read into `out`; there but not readable now

inline Old read(const std::string& path, std::string& out) {
    switch (b3io::read_text(std::filesystem::path(path), out)) {
        case b3io::ReadText::kRead: return Old::kRead;
        case b3io::ReadText::kMissing: return Old::kNone;
        default: return Old::kHeld;
    }
}

// `path` moved to path.unread (path.unread2 ... when taken; all 99 taken: the oldest of them let go for it, so a new best
// is never refused for want of a name): true when moved (`where` its new name)
inline bool set_aside(const std::string& path, std::string* where = nullptr) {
    namespace fs = std::filesystem;
    constexpr int kKept = 99;
    const auto name = [&path](int k) { return fs::path(path + ".unread" + (k == 1 ? std::string() : std::to_string(k))); };
    fs::path to;
    fs::file_time_type oldest = fs::file_time_type::max();
    for (int k = 1; k <= kKept && to.empty(); ++k) {
        std::error_code ec;
        const bool taken = fs::exists(name(k), ec);
        if (ec) return false;
        if (!taken) { to = name(k); break; }
        const fs::file_time_type t = fs::last_write_time(name(k), ec);
        if (!ec && t < oldest) oldest = t;
    }
    if (to.empty()) {   // (every name taken: the oldest one goes)
        for (int k = 1; k <= kKept && to.empty(); ++k) {
            std::error_code ec;
            if (fs::last_write_time(name(k), ec) == oldest && !ec) to = name(k);
        }
        std::error_code ec;
        if (to.empty() || !fs::remove(to, ec) || ec) return false;
    }
    std::error_code ec;
    fs::rename(fs::path(path), to, ec);
    if (ec) return false;
    if (where) *where = to.string();
    return true;
}

}  // namespace b3replay::bestfile

#endif
