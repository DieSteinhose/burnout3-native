// src/native/kept_files.h -- perfhandles (2026-12-16) with streamslow's check (2026-12-24): the files the game's file
// system opened, kept open by their resolved path so that a race's load does not open the same files again and again
// (CGtFilePS2DVD::Open: ~110 ms of host opens in one race load on WSL's /mnt/c), used by platform_gtfs.cpp.
//
// A host file is kept with its size and last change, and each open compares them with the file's (one stat): a file
// replaced since (renamed over, or written in place, the same size or not) is dropped and opened again, so a modder who
// saves a new car or track file while the game runs sees it at the next load, as before perfhandles (a replacement of
// the same size that also keeps the old modification time -- a copy that preserves timestamps -- is not told apart). A file inside the
// disc image is kept with no check (the image is open for the run anyway, and does not change under it). Anything else
// (a file held in memory: b3asset::disc::set_memory_file) is not kept: opened at each open. At most `keep` files; past
// that the least recently opened one that nobody else holds is closed. Not thread-safe (the game's file system's thread).
#ifndef B3_NATIVE_KEPT_FILES_H
#define B3_NATIVE_KEPT_FILES_H

#include "b3asset/discfs.h"
#include "b3port/fileio.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace b3native::platform {

// F: the file type kept (platform_gtfs: platform::disc::File); `opener` opens one at a resolved path (null: cannot)
template <class F>
class KeptFiles {
public:
    using Opener = std::shared_ptr<F> (*)(const std::string& host);
    KeptFiles(Opener opener, std::size_t keep = 128) : opener_(opener), keep_(keep) {}

    // The file at the resolved path `host` (a host path, or a path inside the disc image): the kept one while it is the
    // same, else opened (and kept as above); null when it cannot be opened
    std::shared_ptr<const F> open(const std::string& host) {
        if (const auto it = kept_.find(host); it != kept_.end()) {
            Kept& k = it->second;
            if (k.kind == Kind::kImage) {
                k.used = ++clock_;
                return k.file;
            }
            Stamp now;
            if (stamp(host, now) && now.size == k.stamp.size && now.change == k.stamp.change) {
                k.used = ++clock_;
                return k.file;
            }
            ++reopened_;
            kept_.erase(it);   // (changed, or gone: opened again below; a slot reading the old one keeps its own)
        }
        std::shared_ptr<const F> f = opener_(host);
        if (!f) return nullptr;
        Kept k{f, ++clock_, Kind::kImage, {}};
        if (stamp(host, k.stamp)) k.kind = Kind::kHost;
        else if (!in_image(host)) return f;   // (in memory, or unknown: not kept)
        if (kept_.size() >= keep_) {   // the least recently opened one nobody else holds
            auto old = kept_.end();
            for (auto it = kept_.begin(); it != kept_.end(); ++it)
                if (it->second.file.use_count() == 1 && (old == kept_.end() || it->second.used < old->second.used)) old = it;
            if (old != kept_.end()) kept_.erase(old);
        }
        kept_[host] = k;
        return f;
    }
    std::size_t size() const { return kept_.size(); }
    // readfix2 [33]: the last change of the kept host file at `host` (0: an image's file, or none kept) -- what a copy of
    // its bytes (platform_gtfs's preloader) is tied to
    long long change(const std::string& host) const {
        const auto it = kept_.find(host);
        return it == kept_.end() ? 0 : it->second.stamp.change;
    }
    std::uint64_t reopened() const { return reopened_; }   // kept files found changed and opened again

private:
    enum class Kind { kHost, kImage };
    struct Stamp { std::uint64_t size = 0; long long change = 0; };
    struct Kept {
        std::shared_ptr<const F> file;
        std::uint64_t used = 0;
        Kind kind = Kind::kImage;
        Stamp stamp;
    };
    // a host file's size and last change (one call); false when `p` is not one
    static bool stamp(const std::string& p, Stamp& s) {
#ifdef _WIN32
        WIN32_FILE_ATTRIBUTE_DATA a;
        const std::wstring w = b3io::u8path(p).wstring();
        if (!GetFileAttributesExW(w.c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
        s.size = (std::uint64_t(a.nFileSizeHigh) << 32) | a.nFileSizeLow;
        s.change = static_cast<long long>((std::uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime);
        return true;
#else
        struct stat st;
        if (::stat(p.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
        s.size = std::uint64_t(st.st_size);
#ifdef __APPLE__
        s.change = static_cast<long long>(st.st_mtimespec.tv_sec) * 1000000000LL + st.st_mtimespec.tv_nsec;
#else
        s.change = static_cast<long long>(st.st_mtim.tv_sec) * 1000000000LL + st.st_mtim.tv_nsec;
#endif
        return true;
#endif
    }
    // `p` is a path inside a disc image (a folder above it is an image file)
    static bool in_image(const std::string& p) {
        std::filesystem::path q = b3io::u8path(p);
        for (int up = 0; up < 16 && q.has_parent_path() && q != q.parent_path(); ++up) {
            q = q.parent_path();
            std::error_code ec;
            if (std::filesystem::is_regular_file(q, ec)) return b3asset::disc::is_image(q);
        }
        return false;
    }

    Opener opener_;
    std::map<std::string, Kept> kept_;
    std::uint64_t clock_ = 0, reopened_ = 0;
    std::size_t keep_;
};

}  // namespace b3native::platform

#endif
