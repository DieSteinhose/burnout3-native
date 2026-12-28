// dmgrig.h -- eu2p (two-player US + European, 1.6.0): a two-player session's crash-damage fields, the host's.
//
// The European release retuned the cars' crash damage in its car files (PVEH/*/CAR*.BGV and .BTV); nothing else in them
// is gameplay. Two fields of each file, measured (eudisc):
//   [0xAC0, 0xB80)   the flying bits' rig: whether the car has them, their six types and modes, their deformation
//                    bones' indices and weights (gen/native UpdateFlyingBits__16CB3VehicleDeformFv: UnkStruct_003E1F80_18)
//   [0x1550, 0x1660) the per-panel deformation values
// Either one alone changes a race (CB3Score::DetectCrashNearMiss's distance to a wreck first, then the cars, traffic and
// the AI). A US-disc golden with a European joiner's files and these two fields set back to the US disc's -- the
// European car files, FRONTEND.TXD / LOADSCRN.BIN / STAGEHED.BIN / INTRO2.M2V and the UK English text -- gives every
// behaviour item but the camera equal on every tick of race, takedown, crash and roadrage: these two are all of it.
//
// So in a session both copies use the host's: the host sends them (two_player.h blob_providers, "dmgrig"), both write
// them to the session's folder, and both lay them over the car files' own bytes for the session (platform_disc.h
// set_session_patches): the race is computed alike; everything drawn stays each player's own disc's. In memory only:
// the session's folder is removed at its end. The joiner takes nothing but these two ranges of car files (decode).
//
// The US, European and Korean discs have the same 107 car files (PVEH: 67 .BGV, 40 .BTV, by the same names); a file
// a host sends that a joiner's disc lacks is left out, and a joiner's file the host did not send keeps its own fields.
//
// Blob: "B3DMGRG1", u32 count; per file: u16 length + its disc path ("PVEH/COMP/CAR1.BGV", upper case), then each
// range's bytes in kRanges' order. Little-endian.
#ifndef B3NATIVE_DMGRIG_H
#define B3NATIVE_DMGRIG_H

#include "b3asset/discfs.h"
#include "../../src/b3launcher/sign.h"
#include "b3port/fileio.h"
#include "platform_disc.h"
#include "../../gen/usprogram/dmgrig_known.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace b3native::dmgrig {

struct Range { std::uint32_t at, n; };
inline constexpr Range kRanges[] = {{0xAC0u, 0xC0u}, {0x1550u, 0x110u}};
inline constexpr std::uint32_t kEnd = 0x1660u;   // a car file shorter than this is left out
inline constexpr char kMagic[8] = {'B', '3', 'D', 'M', 'G', 'R', 'G', '1'};
inline constexpr std::uint32_t kMaxFiles = 1024;

struct Entry {
    std::string path;                                   // "PVEH/<FOLDER>/<NAME>.BGV" / ".BTV", upper case
    std::vector<std::uint8_t> bytes[std::size(kRanges)];
};

// A car file's disc path as the blob carries it: PVEH, one folder, a .BGV / .BTV name; letters, digits and '_' only
inline bool valid_path(const std::string& p) {
    if (p.size() < 12 || p.size() > 64 || p.compare(0, 5, "PVEH/") != 0) return false;
    const std::size_t slash = p.find('/', 5);
    if (slash == std::string::npos || slash == 5 || p.find('/', slash + 1) != std::string::npos) return false;
    const std::string ext = p.substr(p.size() - 4);
    if ((ext != ".BGV" && ext != ".BTV") || p.size() - slash - 1 <= 4) return false;
    for (std::size_t i = 5; i < p.size() - 4; ++i) {
        const char c = p[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || (c == '/' && i == slash))) return false;
    }
    return true;
}

inline std::vector<std::uint8_t> encode(const std::vector<Entry>& files) {
    std::vector<std::uint8_t> out(kMagic, kMagic + 8);
    auto u32 = [&out](std::uint32_t v) { for (int k = 0; k < 4; ++k) out.push_back(std::uint8_t(v >> (8 * k))); };
    u32(static_cast<std::uint32_t>(files.size()));
    for (const Entry& e : files) {
        out.push_back(std::uint8_t(e.path.size()));
        out.push_back(std::uint8_t(e.path.size() >> 8));
        out.insert(out.end(), e.path.begin(), e.path.end());
        for (std::size_t r = 0; r < std::size(kRanges); ++r) {
            std::vector<std::uint8_t> b = e.bytes[r];
            b.resize(kRanges[r].n);
            out.insert(out.end(), b.begin(), b.end());
        }
    }
    return out;
}

// Strict: the magic, a sane count, valid car-file paths (no repeats), every range whole, nothing after. False + why.
inline bool decode(const std::vector<std::uint8_t>& d, std::vector<Entry>& out, std::string* why) {
    out.clear();
    auto bad = [why](const char* w) { if (why) *why = w; return false; };
    if (d.size() < 12 || std::memcmp(d.data(), kMagic, 8) != 0) return bad("not a damage-rig blob");
    std::size_t at = 8;
    const std::uint32_t n = std::uint32_t(d[8]) | std::uint32_t(d[9]) << 8 | std::uint32_t(d[10]) << 16 | std::uint32_t(d[11]) << 24;
    at = 12;
    if (n > kMaxFiles) return bad("too many files");
    std::map<std::string, bool> seen;
    for (std::uint32_t i = 0; i < n; ++i) {
        if (d.size() - at < 2) return bad("cut short");
        const std::size_t len = std::size_t(d[at]) | std::size_t(d[at + 1]) << 8;
        at += 2;
        if (d.size() - at < len) return bad("cut short");
        Entry e;
        e.path.assign(reinterpret_cast<const char*>(d.data() + at), len);
        at += len;
        if (!valid_path(e.path)) return bad("not a car file's path");
        if (seen[e.path]) return bad("a file twice");
        seen[e.path] = true;
        for (std::size_t r = 0; r < std::size(kRanges); ++r) {
            if (d.size() - at < kRanges[r].n) return bad("cut short");
            e.bytes[r].assign(d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(at + kRanges[r].n));
            at += kRanges[r].n;
        }
        out.push_back(std::move(e));
    }
    if (at != d.size()) return bad("bytes after the last file");
    return true;
}

inline std::shared_ptr<const b3asset::disc::Patches> patches_of(const Entry& e) {
    auto p = std::make_shared<b3asset::disc::Patches>();
    for (std::size_t r = 0; r < std::size(kRanges); ++r) p->push_back({kRanges[r].at, e.bytes[r]});
    return p;
}

inline std::string upper(std::string s) {
    for (char& c : s) if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    return s;
}

// The host: every car file of this game's disc (through the mods' overlay, as the game opens it), these two ranges
inline std::vector<Entry> collect() {
    namespace D = b3asset::disc;
    std::vector<Entry> out;
    const std::filesystem::path pveh = D::resolve_ci(b3io::u8path(platform::disc::root()), "PVEH");
    if (pveh.empty()) return out;
    for (const D::Entry& folder : D::list_dir(pveh)) {
        if (!folder.dir) continue;
        for (const D::Entry& f : D::list_dir(folder.path)) {
            if (f.dir) continue;
            Entry e;
            e.path = "PVEH/" + upper(folder.name) + "/" + upper(f.name);
            if (!valid_path(e.path) || out.size() >= kMaxFiles) continue;
            const std::string host = platform::disc::resolve(e.path);
            D::File file;
            if (host.empty() || !file.open(b3io::u8path(host)) || file.size() < kEnd) continue;
            bool ok = true;
            for (std::size_t r = 0; r < std::size(kRanges); ++r) {
                e.bytes[r].resize(kRanges[r].n);
                ok = ok && file.read_at(kRanges[r].at, e.bytes[r].data(), kRanges[r].n) == std::int64_t(kRanges[r].n);
            }
            if (ok) out.push_back(std::move(e));
        }
    }
    return out;
}

// The SHA-512 of a file's two ranges, in kRanges' order (dmgrig_known.h keeps its first 16 bytes: a host cannot make
// other in-bounds bytes with a listed value, as it could with a 64-bit FNV)
inline std::array<std::uint8_t, 64> digest(const Entry& e) {
    std::vector<std::uint8_t> all;
    for (const auto& b : e.bytes) all.insert(all.end(), b.begin(), b.end());
    return b3launcher::sign::sha512(all.data(), all.size());
}

// The flying bits' rig in bounds (gen/native UpdateFlyingBits__16CB3VehicleDeformFv): +0xAC0 0 / 1; six types 0..6
// (+0xAC4, int), six modes 0..2 (+0xADC), two lists of six bone pairs below 8 (+0xAE2, +0xAEE: indices into the eight
// bone matrices and kaeOtherMainBone), two lists of six weight pairs in [0, 1] with each pair's sum at most 1 (+0xB14,
// +0xB44: the blend adds the identity times 1 - the sum). Every retail car file of the US and European discs is (214).
inline bool rig_in_bounds(const Entry& e) {
    const std::vector<std::uint8_t>& r = e.bytes[0];   // [0xAC0, 0xB80)
    auto i32 = [&r](std::size_t o) { std::int32_t v; std::memcpy(&v, r.data() + o, 4); return v; };
    auto f32 = [&r](std::size_t o) { float v; std::memcpy(&v, r.data() + o, 4); return v; };
    if (r.size() != kRanges[0].n) return false;
    if (i32(0) != 0 && i32(0) != 1) return false;
    for (int i = 0; i < 6; ++i) {
        if (i32(0x4 + 4 * std::size_t(i)) < 0 || i32(0x4 + 4 * std::size_t(i)) > 6 || r[0x1C + std::size_t(i)] > 2) return false;
        for (int j = 0; j < 2; ++j)
            if (r[0x22 + 2 * std::size_t(i) + std::size_t(j)] >= 8 || r[0x2E + 2 * std::size_t(i) + std::size_t(j)] >= 8) return false;
        for (const std::size_t base : {std::size_t(0x54), std::size_t(0x84)}) {
            const float a = f32(base + 8 * std::size_t(i)), b = f32(base + 8 * std::size_t(i) + 4);
            if (!(a >= 0.0f && a <= 1.0f && b >= 0.0f && b <= 1.0f && a + b <= 1.0001f)) return false;
        }
    }
    return true;
}

// What a joiner takes for one file: its own fields (the same disc, or the same mod's file), or one release's retail
// fields of that file (gen/usprogram/dmgrig_known.h: SHA-512s only) that are in bounds; anything else is refused
inline bool acceptable(const Entry& e, const Entry& own) {
    bool same = true;
    for (std::size_t r = 0; r < std::size(kRanges); ++r) same = same && e.bytes[r] == own.bytes[r];
    if (same) return true;
    if (!rig_in_bounds(e)) return false;
    const std::array<std::uint8_t, 64> h = digest(e);
    for (const Known& k : kKnown)
        if (e.path == k.path && std::memcmp(h.data(), k.sha, sizeof k.sha) == 0) return true;
    return false;
}

// This copy's own fields of a car file (before any session patches), false when it has no such file
inline bool own_entry(const std::string& path, Entry& out) {
    namespace D = b3asset::disc;
    out = Entry{};
    out.path = path;
    const std::string host = platform::disc::resolve(path);
    D::File file;
    if (host.empty() || !file.open(b3io::u8path(host)) || file.size() < kEnd) return false;
    for (std::size_t r = 0; r < std::size(kRanges); ++r) {
        out.bytes[r].resize(kRanges[r].n);
        if (file.read_at(kRanges[r].at, out.bytes[r].data(), kRanges[r].n) != std::int64_t(kRanges[r].n)) return false;
    }
    return true;
}

// Both copies, before the boot: the session's blob (<dir>/session-dmgrig.bin) laid over this disc's car files where
// they differ. A file of the blob this disc lacks is left out (it is never opened); a field set this copy cannot accept
// (acceptable) refuses the session. B3_EU2P_NO_RIG=1 (dev: the negative proof) leaves the files as they are. Returns
// the files patched; -1 (why): no usable blob, or one refused.
inline int install(const std::filesystem::path& dir, std::string* why) {
    std::ifstream in(dir / "session-dmgrig.bin", std::ios::binary);
    if (!in) { if (why) *why = "no damage-rig blob in the session"; return -1; }
    const std::vector<std::uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<Entry> files;
    if (!decode(d, files, why)) return -1;
    if (const char* off = std::getenv("B3_EU2P_NO_RIG"); off && *off == '1') {
        if (why) *why = "B3_EU2P_NO_RIG=1: this copy's own damage rig (dev)";
        return 0;
    }
    std::map<std::string, std::shared_ptr<const b3asset::disc::Patches>> by_host;
    for (const Entry& e : files) {
        Entry own;
        if (!own_entry(e.path, own)) continue;
        if (!acceptable(e, own)) {
            if (why) *why = "the host's crash-damage data for " + e.path + " is not one this game knows";
            return -1;
        }
        bool same = true;
        for (std::size_t r = 0; r < std::size(kRanges); ++r) same = same && e.bytes[r] == own.bytes[r];
        if (!same) by_host[platform::disc::resolve(e.path)] = patches_of(e);
    }
    const int n = static_cast<int>(by_host.size());
    platform::disc::set_session_patches(std::move(by_host));
    return n;
}

}  // namespace b3native::dmgrig

#endif
