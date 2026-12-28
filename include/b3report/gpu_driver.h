// gpu_driver.h -- olddriver (2026-12-16): an old NVIDIA (olddriver2: AMD, Intel) driver recognised from the GPU's description (sysinfo.h
// gpu_description: "NVIDIA GeForce RTX 3050 Laptop GPU (vulkan; driver NVIDIA 511.65.0.0 [511.65])"), for the launcher's
// recommendation to update it. A player's RTX 3050 Laptop on driver 511.65 (January 2022) drew the cars see-through with
// anti-aliasing on (the race and the showroom); NVIDIA's current driver fixed it, and the renderer is clean under the
// Khronos validation layer on a current driver (617.14). Nothing is changed by it: the launcher only says so.
// kOldNvidiaFloor: below it the notice shows (527, December 2022: well past the broken 511, a release of each of the
// last years since is fine as far as we know). Pure; tests/test_launcher.cpp.
// olddriver2 (2026-12-17): AMD and Intel too, the same recommendation (old_gpu_driver):
//   AMD (Windows): the Vulkan driver's info is the Adrenalin release ("driver AMD proprietary driver 2.0.302 [24.10.1
//     (LLPC)]": Radeon Software 19.11.1 and later, GPUOpen "Decoding Radeon Vulkan versions"), its first number the
//     year: before 22 (2022) the notice. D3D12 says no release: no notice.
//   Intel (Windows): Vulkan's driver version is the build, the last two fields of Intel's version ("driver Intel
//     Corporation 101.1069": 30.0.101.1069, raw 1655853 = 101 << 14 | 1069); D3D12's the whole version ("driver
//     31.0.101.5762"). Intel compares the build as 100.xxxx < 101.xxxx (support article 000005654). Below 101.2000
//     the notice: 100.9999 rolled over to 101.1069 in November 2021, 101.1994 is May 2022 and 101.3109 June 2022
//     (Geeks3D's release posts), so 101.2000 is about mid 2022; the legacy branch for 10th generation and older
//     graphics carries on at 101.2xxx (fine). The year named is approximate.
//   Linux / macOS drivers (Mesa, Apple) are not recognised: no notice.
#ifndef B3REPORT_GPU_DRIVER_H
#define B3REPORT_GPU_DRIVER_H

#include <cstdlib>
#include <string>

namespace b3port {

inline constexpr int kOldNvidiaFloor = 527;

// The NVIDIA driver's major version in `description` ("... driver NVIDIA 511.65 ..."); -1: not NVIDIA, or none said
inline int nvidia_driver_major(const std::string& description) {
    const std::string key = "driver NVIDIA ";
    const std::size_t at = description.find(key);
    if (at == std::string::npos) return -1;
    const char* p = description.c_str() + at + key.size();
    char* end = nullptr;
    const long v = std::strtol(p, &end, 10);
    if (end == p || *end != '.' || v <= 0 || v > 9999) return -1;
    return static_cast<int>(v);
}

// The year an NVIDIA driver branch came out (approximate: NVIDIA's release branches by year)
inline int nvidia_driver_year(int major) {
    if (major <= 0) return 0;
    if (major <= 391) return 2018;
    if (major <= 418) return 2019;
    if (major <= 461) return 2020;
    if (major <= 497) return 2021;
    if (major <= 527) return 2022;
    if (major <= 546) return 2023;
    if (major <= 566) return 2024;
    return 2025;
}

// The year to name when `description` is an NVIDIA driver older than the floor (0: no notice)
inline int old_nvidia_driver_year(const std::string& description, int floor = kOldNvidiaFloor) {
    const int major = nvidia_driver_major(description);
    return major > 0 && major < floor ? nvidia_driver_year(major) : 0;
}

inline constexpr int kOldAmdYear = 2022;          // Adrenalin 22.x and later: fine
inline constexpr long kOldIntelBuild = 1012000;   // 101.2000 (about mid 2022) and later: fine

namespace gpu_driver_detail {
inline bool read_int(const char*& p, long& v) {   // digits at p (moved past them)
    char* end = nullptr;
    v = std::strtol(p, &end, 10);
    if (end == p) return false;
    p = end;
    return true;
}
}  // namespace gpu_driver_detail

// The Adrenalin release's year in `description` (0: not an AMD Windows Vulkan driver, or no release said)
inline int amd_driver_year(const std::string& description) {
    const std::string key = "driver AMD proprietary driver ";
    const std::size_t at = description.find(key);
    if (at == std::string::npos) return 0;
    const std::size_t open = description.find('[', at + key.size());
    if (open == std::string::npos) return 0;
    const char* p = description.c_str() + open + 1;
    long yy = 0, month = 0;
    if (!gpu_driver_detail::read_int(p, yy) || *p != '.') return 0;
    ++p;
    if (!gpu_driver_detail::read_int(p, month) || yy < 17 || yy > 99 || month < 1 || month > 12) return 0;
    return 2000 + static_cast<int>(yy);
}

// The Intel Windows driver's build as Intel compares it (101.5762 -> 1015762; 0: not an Intel Windows driver)
inline long intel_driver_build(const std::string& description) {
    using gpu_driver_detail::read_int;
    long branch = 0, build = 0;
    const std::string vk = "driver Intel Corporation ";
    if (const std::size_t at = description.find(vk); at != std::string::npos) {   // Vulkan: "101.5762"
        const char* p = description.c_str() + at + vk.size();
        if (!read_int(p, branch) || *p != '.') return 0;
        ++p;
        if (!read_int(p, build)) return 0;
    } else if (description.rfind("Intel", 0) == 0) {   // D3D12: "Intel(R) ... (direct3d12; driver 31.0.101.5762)"
        const std::size_t at = description.find("(direct3d12; driver ");
        if (at == std::string::npos) return 0;
        const char* p = description.c_str() + at + 20;
        long f[4] = {};
        for (int k = 0; k < 4; ++k) {
            if (!read_int(p, f[k]) || (k < 3 && *p++ != '.')) return 0;
        }
        branch = f[2];
        build = f[3];
    } else {
        return 0;
    }
    if ((branch != 100 && branch != 101) || build < 0 || build > 9999) return 0;
    return branch * 10000 + build;
}

// The year an Intel build came out (approximate, from the dated releases above)
inline int intel_driver_year(long build) {
    if (build <= 0) return 0;
    if (build < 1008000) return 2019;
    if (build < 1009000) return 2020;
    if (build < 1011100) return 2021;   // (100.9xxx; 101.1069 November 2021)
    return build < 1014000 ? 2022 : 2023;
}

// olddriver2: an old driver of any of the three, for the launcher's notice (year 0: none)
struct OldDriver {
    int year = 0;
    const char* vendor = "";   // "NVIDIA", "AMD", "Intel"
    const char* site = "";     // the driver page as the notice names it
    const char* url = "";      // and as the button opens it
};
inline OldDriver old_gpu_driver(const std::string& description) {
    OldDriver d;
    if (const int y = old_nvidia_driver_year(description)) {
        d = {y, "NVIDIA", "nvidia.com/drivers", "https://www.nvidia.com/drivers"};
    } else if (const int a = amd_driver_year(description); a && a < kOldAmdYear) {
        d = {a, "AMD", "amd.com/support", "https://www.amd.com/en/support/download/drivers.html"};
    } else if (const long b = intel_driver_build(description); b && b < kOldIntelBuild) {
        d = {intel_driver_year(b), "Intel", "intel.com/support", "https://www.intel.com/content/www/us/en/support/detect.html"};
    }
    return d;
}

}  // namespace b3port

#endif
