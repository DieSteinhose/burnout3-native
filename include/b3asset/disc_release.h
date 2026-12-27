// disc_release.h -- which Burnout 3 disc a folder or image is, by its program's name (b3asset/discfs.h): small, so the
// readers that only ask that (b3asset/language.h) need not take the program recipes of b3asset/usprogram.h.
#ifndef B3ASSET_DISC_RELEASE_H
#define B3ASSET_DISC_RELEASE_H

#include <filesystem>
#include <string>

#include "b3asset/discfs.h"
#include "b3asset/jp_program.h"   // jpdisc: the Japanese program's name

namespace b3asset::usprogram {

inline constexpr const char* kUsName = "SLUS_210.50";

// The release of a program program_on names: "US", "EU" (SLES_525.84 / .85), "KR" (SLKA_252.06; the English game, the
// US disc's files but for its art and text table) or "JP" (SLPM_657.19), "" for none
inline std::string release_of(const std::string& program) {
    if (program == kUsName) return "US";
    if (program.rfind("SLES", 0) == 0) return "EU";
    if (program == "SLKA_252.06") return "KR";
    if (program == jp::kName) return "JP";
    return {};
}

// The program on a disc (folder or image): its name, and its path in `path`; "" when the disc has none of them
inline std::string program_on(const std::filesystem::path& disc, std::filesystem::path* path = nullptr) {
    if (disc.empty()) return {};
    for (const char* n : {kUsName, "SLES_525.84", "SLES_525.85", "SLKA_252.06", jp::kName}) {
        const std::filesystem::path p = disc::resolve_ci(disc, n);
        if (!p.empty() && disc::is_file(p)) {
            if (path) *path = p;
            return n;
        }
    }
    return {};
}

}  // namespace b3asset::usprogram

#endif
