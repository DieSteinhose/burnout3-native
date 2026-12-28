// save_zip.h -- xboxsave: read_any's zip reader (save_formats.h set_archive_reader) over b3mod's ZipReader, for the
// programs that link src/b3mod/archive.cpp (the launcher, native_play): an Xbox save folder zipped is imported as the
// folder is. Files only (no folders, no links), each at most `max_file` bytes (larger ones are left out unread).
#ifndef B3NATIVE_SAVE_ZIP_H
#define B3NATIVE_SAVE_ZIP_H

#include "b3mod/archive.h"
#include "save_formats.h"

#include <filesystem>
#include <string>
#include <vector>

namespace b3native::save {

inline bool zip_small_files(const std::filesystem::path& zip, std::uint64_t max_file, std::vector<ArchiveFile>& out,
                            std::string* why) {
    constexpr std::size_t kMaxEntries = 10000;
    b3mod::ZipReader z;
    if (!z.open(zip, why)) return false;
    if (z.entries().size() > kMaxEntries) {
        if (why) *why = "a .zip of more than " + std::to_string(kMaxEntries) + " files";
        return false;
    }
    for (const b3mod::ZipEntry& e : z.entries()) {
        if (e.dir() || e.link() || e.usize > max_file) continue;
        ArchiveFile f;
        f.name = e.name;
        if (!z.read_all(e, max_file, f.bytes, why)) return false;
        out.push_back(std::move(f));
    }
    return true;
}

// Called once at a program's start
inline void use_zip_reader() { set_archive_reader(&zip_small_files); }

}  // namespace b3native::save

#endif
