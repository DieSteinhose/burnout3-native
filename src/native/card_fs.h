// card_fs.h -- batch B (B1): the card's file system as the game's libmc2 sees it, done on the card's directories
// (save_card.h CardSaveDirectory / CardFile) instead of its pages. The host save service (card_service.h) answers
// libmc2's asynchronous file requests with these operations; their results and error codes are libmc2's own
// (src/libs/sce/libmc2.cpp: func_00245FC0 create, func_00246588 read, func_00246788 write, _sceMcFatGetDir,
// _sceMcFatSearchFile), so the retail device above (CMemoryDevicePS2) maps them as it always has:
//   (code & 0xFFFF) 28 no space -> its kind 11; 2 / 20 / 22 not found -> 9; 19 / 111 no card -> 1; anything else -> 13.
// A PS2 card is one level deep: the root holds save directories, a save directory holds files.
#ifndef B3NATIVE_CARD_FS_H
#define B3NATIVE_CARD_FS_H

#include "save_card.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace b3native::save {

namespace mc {   // libmc2's results (negative: 0x8101xxxx, the low 16 bits an errno)
inline constexpr int kOk = 0;
inline constexpr int kNotFound = static_cast<int>(0x81010002u);   // 2 (also "is a directory" for a file op)
inline constexpr int kNoAccess = static_cast<int>(0x8101000Du);   // 13 (not writable)
inline constexpr int kExists = static_cast<int>(0x81010011u);     // 17
inline constexpr int kNoCard = static_cast<int>(0x81010013u);     // 19
inline constexpr int kNotDir = static_cast<int>(0x81010014u);     // 20
inline constexpr int kBadArg = static_cast<int>(0x81010016u);     // 22 (a bad path, an offset past the end)
inline constexpr int kNoSpace = static_cast<int>(0x8101001Cu);    // 28
inline constexpr int kIo = static_cast<int>(0x81010005u);         // 5 (EIO: the device's "anything else", kind 13)
inline constexpr int kNewCard = static_cast<int>(0x81019003u);    // the card information's first answer after a new card
inline constexpr int kTooDeep = static_cast<int>(0x81019004u);    // a directory below a save directory
inline constexpr std::uint16_t kCreateFile = 0x8417, kCreateDir = 0x8427;   // libmc2's create modes (bit 0x20: a directory)
inline constexpr std::uint16_t kExistsBit = 0x8000, kFileBit = 0x0010, kDirBit = 0x0020, kWrittenBit = 0x0080;
}  // namespace mc

// An entry as libmc2's directory listing / search file reports it
struct McEntry {
    CardTimestamp created, modified;
    std::uint32_t size = 0;       // a file's bytes; a directory's entry count ("." and ".." included)
    std::uint16_t attr = 0;       // the stored mode with the exists and kind bits
    std::string name;
};

// The card clock's reply (ClockBcd: status, second, minute, hour, 0, day, month, year % 100, BCD) as an entry time
// [C libmc2 func_00245FC0's time fill: year = bcd(clock[7]) + 2000]
inline CardTimestamp card_time_of(const ClockBcd& c) {
    auto bcd = [](std::uint8_t b) { return static_cast<std::uint8_t>((b >> 4) * 10 + (b & 0xF)); };
    CardTimestamp t;
    t.second = bcd(c[1]);
    t.minute = bcd(c[2]);
    t.hour = bcd(c[3]);
    t.day = bcd(c[5]);
    t.month = bcd(c[6]);
    t.year = static_cast<std::uint16_t>(2000 + bcd(c[7]));
    return t;
}

// libmc2's isWildFit: '*' any run, '?' any one character
inline bool wild_fit(const char* pattern, const char* name) {
    if (*pattern == 0) return *name == 0;
    if (*pattern == '*') return wild_fit(pattern + 1, name) || (*name && wild_fit(pattern, name + 1));
    if (*name == 0) return false;
    return (*pattern == '?' || *pattern == *name) && wild_fit(pattern + 1, name + 1);
}

class CardFs {
public:
    // `dirs`: the card's save directories (changed in place); `now`: the card clock's time (new and written entries)
    CardFs(std::vector<CardSaveDirectory>& dirs, CardTimestamp now) : dirs_(dirs), now_(now) {}

    // A path's parts: "" / "/" the root; "<dir>" / "/<dir>"; "<dir>/<file>" (a leading '/' ignored). false: deeper.
    static bool split(const std::string& path, std::string& dir, std::string& file) {
        std::string p = path;
        while (!p.empty() && p.front() == '/') p.erase(p.begin());
        while (!p.empty() && p.back() == '/') p.pop_back();
        const std::size_t s = p.find('/');
        if (s == std::string::npos) { dir = p; file.clear(); return true; }
        dir = p.substr(0, s);
        file = p.substr(s + 1);
        return file.find('/') == std::string::npos && !dir.empty() && !file.empty();
    }

    // create (libmc2 commands 7 / 0xB): a save directory (mode bit 0x20, only at the root) or a file in one; the name
    // must not exist; the space checked against the clusters it takes (`free_kb`: the card's free space)
    int create(const std::string& path, std::uint16_t mode, std::uint32_t free_kb) {
        std::string d, f;
        if (!split(path, d, f) || d.empty()) return mc::kBadArg;
        if (mode & mc::kDirBit) {
            if (!f.empty()) return mc::kTooDeep;
            if (dir(d)) return mc::kExists;
            if (free_kb < 1) return mc::kNoSpace;
            CardSaveDirectory nd;
            nd.name = d;
            nd.created = nd.modified = now_;
            nd.mode = static_cast<std::uint16_t>(mode);
            dirs_.push_back(nd);
            return mc::kOk;
        }
        CardSaveDirectory* pd = dir(d);
        if (!pd || f.empty()) return mc::kNotFound;
        if (file(*pd, f)) return mc::kExists;
        if (free_kb < 1 && (pd->files.size() + 3) % 2 == 1) return mc::kNoSpace;   // (an entry cluster more: 2 entries a cluster)
        CardFile nf;
        nf.name = f;
        nf.created = nf.modified = now_;
        nf.mode = static_cast<std::uint16_t>(mode);
        pd->files.push_back(nf);
        pd->modified = now_;
        return mc::kOk;
    }

    // read (command 5): the file must exist and be a file; offset <= length (else kBadArg); size 0 or past the end is
    // clamped to the rest. Returns the byte count (out holds them) or an error.
    int read(const std::string& path, std::uint32_t offset, std::uint32_t size, std::vector<std::uint8_t>& out) {
        out.clear();
        CardFile* pf = file_at(path);
        if (!pf) return mc::kNotFound;
        if (offset > pf->content.size()) return mc::kBadArg;
        const std::uint32_t rest = static_cast<std::uint32_t>(pf->content.size()) - offset;
        const std::uint32_t n = size == 0 || size > rest ? rest : size;
        out.assign(pf->content.begin() + offset, pf->content.begin() + offset + n);
        return static_cast<int>(n);
    }

    // write (command 6): the file must exist, be a file and be writable; offset <= length; the clusters it grows by
    // must be free. Sets the modification time, the written bit and the length. Returns the bytes written or an error.
    int write(const std::string& path, std::uint32_t offset, const std::uint8_t* data, std::uint32_t size, std::uint32_t free_kb) {
        CardSaveDirectory* pd = nullptr;
        CardFile* pf = file_at(path, &pd);
        if (!pf) return mc::kNotFound;
        if (!(pf->mode & 0x0002)) return mc::kNoAccess;   // (the mode's write bit)
        if (offset > pf->content.size()) return mc::kBadArg;
        const std::size_t end = std::max<std::size_t>(pf->content.size(), std::size_t(offset) + size);
        const std::size_t grow = clusters(end) > clusters(pf->content.size()) ? clusters(end) - clusters(pf->content.size()) : 0;
        if (grow > free_kb) return mc::kNoSpace;
        if (pf->content.size() < end) pf->content.resize(end, 0);
        if (size) std::memcpy(pf->content.data() + offset, data, size);
        pf->modified = now_;
        pf->mode = static_cast<std::uint16_t>(pf->mode | mc::kWrittenBit);
        pd->modified = now_;
        return static_cast<int>(size);
    }

    // search file (command 0xE): the entry, or kNotFound (libmc2's "exists" is reported as 0)
    int search(const std::string& path, McEntry* out) {
        std::string d, f;
        if (!split(path, d, f)) return mc::kBadArg;
        if (d.empty()) return mc::kBadArg;
        CardSaveDirectory* pd = dir(d);
        if (!pd) return mc::kNotFound;
        if (f.empty()) { if (out) *out = entry_of(*pd); return mc::kOk; }
        CardFile* pf = file(*pd, f);
        if (!pf) return mc::kNotFound;
        if (out) *out = entry_of(*pf);
        return mc::kOk;
    }

    // directory listing (command 0xA): "<dir>/<pattern>" (the root's: "/<pattern>"); the entries after "." and "..",
    // from match `first`, at most `max` (> 0), matching the pattern; *count their number. 0 or an error.
    int get_dir(const std::string& path, std::uint32_t first, int max, std::vector<McEntry>* out, std::uint32_t* count) {
        std::string p = path;
        while (!p.empty() && p.front() == '/') p.erase(p.begin());
        const std::size_t s = p.rfind('/');
        const std::string where = s == std::string::npos ? std::string() : p.substr(0, s);
        const std::string pattern = s == std::string::npos ? p : p.substr(s + 1);
        if (pattern.empty()) return mc::kBadArg;
        std::vector<McEntry> all;
        if (where.empty()) {
            for (const CardSaveDirectory& d : dirs_) all.push_back(entry_of(d));
        } else {
            if (where.find('/') != std::string::npos) return mc::kNotDir;
            CardSaveDirectory* pd = dir(where);
            if (!pd) return mc::kNotFound;
            for (const CardFile& f : pd->files) all.push_back(entry_of(f));
        }
        std::uint32_t n = 0, seen = 0;
        for (const McEntry& e : all) {
            if (!wild_fit(pattern.c_str(), e.name.c_str())) continue;
            if (seen++ < first) continue;
            if (max > 0 && n >= static_cast<std::uint32_t>(max)) break;
            if (out) out->push_back(e);
            ++n;
        }
        if (count) *count = n;
        return mc::kOk;
    }

    static std::size_t clusters(std::size_t bytes) { return (bytes + kClusterSize - 1) / kClusterSize; }

private:
    CardSaveDirectory* dir(const std::string& name) {
        for (CardSaveDirectory& d : dirs_)
            if (d.name == name) return &d;
        return nullptr;
    }
    static CardFile* file(CardSaveDirectory& d, const std::string& name) {
        for (CardFile& f : d.files)
            if (f.name == name) return &f;
        return nullptr;
    }
    CardFile* file_at(const std::string& path, CardSaveDirectory** pd_out = nullptr) {
        std::string d, f;
        if (!split(path, d, f) || f.empty()) return nullptr;
        CardSaveDirectory* pd = dir(d);
        if (!pd) return nullptr;
        if (pd_out) *pd_out = pd;
        return file(*pd, f);
    }
    static McEntry entry_of(const CardSaveDirectory& d) {
        McEntry e;
        e.created = d.created;
        e.modified = d.modified;
        e.size = static_cast<std::uint32_t>(d.files.size() + 2);
        e.attr = static_cast<std::uint16_t>(d.mode | mc::kExistsBit | mc::kDirBit);
        e.name = d.name;
        return e;
    }
    static McEntry entry_of(const CardFile& f) {
        McEntry e;
        e.created = f.created;
        e.modified = f.modified;
        e.size = static_cast<std::uint32_t>(f.content.size());
        e.attr = static_cast<std::uint16_t>(f.mode | mc::kExistsBit | mc::kFileBit);
        e.name = f.name;
        return e;
    }

    std::vector<CardSaveDirectory>& dirs_;
    CardTimestamp now_;
};

}  // namespace b3native::save

#endif
