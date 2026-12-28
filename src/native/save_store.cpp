// The user's save folder (src/native/save_store.h).
#include "save_store.h"
#include "b3settings/fill.h"   // langfix: the import's status as the tables' keys
#include "save_stats.h"   // saves160: same_profile (the profiles' names)
#include "b3port/fileio.h"
#include "b3port/user_dir.h"
#include "b3port/spawn.h"   // audit22

#include <algorithm>
#include <atomic>
#include <functional>
#include <set>
#include <sstream>
#include <cctype>
#include <ctime>
#include <vector>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <tuple>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <unistd.h>
#ifdef __APPLE__
#include <libproc.h>   // saveflow: proc_pidinfo (process_start)
#include <sys/proc_info.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#endif
#endif

namespace b3native::save {
namespace {
namespace fs = std::filesystem;

constexpr int kSlots = 5;   // as load_profile_slot / read_active_slot (five slots)

const char* env(const char* name) {
    const char* v = std::getenv(name);
    return v && *v ? v : nullptr;
}

// fsrobust: slot `slot`'s backups (backups/<prefix><YYYYMMDD-HHMMSS>[-<n>].sav, backup_profile), oldest first: by the
// time, then n (none: 1). (Sorting the names put "...-2.sav" before ".sav" of the same second.)
struct Backup {
    std::string stamp;
    long n = 1;
    fs::path path;
};
std::vector<Backup> slot_backups(const fs::path& root, int slot) {
    std::error_code ec;
    const std::string prefix = "profile-" + std::to_string(slot) + "-";
    std::vector<Backup> out;
    // (the error_code increment: a folder error ends the list, never throws)
    for (fs::directory_iterator it(root / "backups", ec), end; !ec && it != end; it.increment(ec)) {
        const fs::directory_entry& e = *it;
        const std::string name = b3io::u8string(e.path().filename());
        if (name.rfind(prefix, 0) != 0 || e.path().extension() != ".sav" || name.size() < prefix.size() + 15 + 4) continue;
        const std::string rest = name.substr(prefix.size(), name.size() - prefix.size() - 4);
        Backup b;
        b.stamp = rest.substr(0, 15);
        b.n = rest.size() > 16 ? std::strtol(rest.c_str() + 16, nullptr, 10) : 1;
        b.path = e.path();
        out.push_back(std::move(b));
    }
    std::sort(out.begin(), out.end(), [](const Backup& a, const Backup& b) { return std::tie(a.stamp, a.n) < std::tie(b.stamp, b.n); });
    return out;
}

fs::path newest_backup(const fs::path& root, int slot) {
    const std::vector<Backup> all = slot_backups(root, slot);
    return all.empty() ? fs::path() : all.back().path;
}

bool file_equals(const fs::path& p, const Bytes& bytes) {
    std::error_code ec;
    if (fs::file_size(p, ec) != bytes.size() || ec) return false;
    std::ifstream f(p, std::ios::binary);
    return f && std::equal(bytes.begin(), bytes.end(), std::istreambuf_iterator<char>(f),
                           [](std::uint8_t a, char b) { return a == static_cast<std::uint8_t>(b); });
}

std::string local_stamp(std::int64_t now_unix) {
    const std::time_t t = static_cast<std::time_t>(now_unix);
    std::tm lt{};
#ifdef _WIN32
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &lt);
    return stamp;
}

bool same_bytes(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (a.empty() || b.empty() || fs::file_size(a, ec) != fs::file_size(b, ec) || ec) return false;
    std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
    return fa && fb && std::equal(std::istreambuf_iterator<char>(fa), std::istreambuf_iterator<char>(), std::istreambuf_iterator<char>(fb));
}

}  // namespace

fs::path user_data_dir() { return b3io::user_dir(); }   // portable mode (1.3.0): b3port/user_dir.h decides

SandboxUse sandbox_use(bool sandbox, bool already_host, bool host_reachable, bool host_writable, bool own_has_saves,
                       bool own_has_settings, bool host_has_data) {
    if (!sandbox) return SandboxUse::kOwn;
    if (already_host) return SandboxUse::kHost;
    if (!host_reachable || !host_writable) return SandboxUse::kOwn;   // (a read-only grant would lose every save)
    if (own_has_saves) return host_has_data ? SandboxUse::kOwnBothHaveData : SandboxUse::kOwn;
    return own_has_settings ? SandboxUse::kHostOwnLeft : SandboxUse::kHost;   // settings alone do not keep the sandbox's
}

bool holds_settings(const fs::path& data_dir) {
    std::error_code ec;
    return fs::is_regular_file(data_dir / "pc_settings.ini", ec) || fs::is_regular_file(data_dir / "launcher.ini", ec);
}

bool holds_data(const fs::path& data_dir) { return holds_settings(data_dir) || has_saves(data_dir / "saves"); }

SandboxData use_host_data_in_sandbox() {
    SandboxData r;
#if !defined(_WIN32) && !defined(__APPLE__)
    std::error_code ec;
    r.sandbox = env("FLATPAK_ID") != nullptr || fs::exists("/.flatpak-info", ec);
    const char* home = env("HOME");
    const char* xdg = env("XDG_DATA_HOME");
    if (r.sandbox && home) {
        const fs::path share = fs::path(home) / ".local" / "share", top = share / "b3port", host_dir = top / "native";
        const bool already = !xdg || fs::weakly_canonical(fs::path(xdg), ec) == fs::weakly_canonical(share, ec);
        const bool reachable = fs::is_directory(top, ec);
        bool writable = false;
        if (reachable) {   // a write probe: a read-only grant (:ro) is reachable too
            const fs::path probe = top / ".b3port-write-test";
            {
                std::ofstream f(probe, std::ios::binary | std::ios::trunc);
                writable = f && (f << "x") && (f.flush(), bool(f));
            }
            fs::remove(probe, ec);
        }
        const fs::path own_dir = xdg ? fs::path(xdg) / "b3port" / "native" : host_dir;
        const bool host_data = reachable && holds_data(host_dir);
        switch (sandbox_use(true, already, reachable, writable, !already && has_saves(own_dir / "saves"),
                            !already && holds_settings(own_dir), host_data)) {
        case SandboxUse::kHost: r.host = already || setenv("XDG_DATA_HOME", share.c_str(), 1) == 0; break;
        case SandboxUse::kHostOwnLeft:
            r.host = setenv("XDG_DATA_HOME", share.c_str(), 1) == 0;
            if (r.host) r.left = own_dir;
            break;
        case SandboxUse::kOwnBothHaveData: r.two = true; r.other = host_dir; break;
        case SandboxUse::kOwn: break;
        }
    }
#endif
    r.dir = user_data_dir();
    return r;
}

fs::path default_saves_root() {
    const fs::path d = user_data_dir();
    return d.empty() ? d : d / "saves";
}

fs::path path_from_utf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

namespace {
std::string utf8_text(const fs::path& p) {
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}
}  // namespace

fs::path chosen_saves_root(const fs::path& data_dir, bool* unread) {
    if (unread) *unread = false;
    if (data_dir.empty()) return {};
    // T2 (review): launcher.ini read whole; one that is there but does not read (a moment's lock, a sync client) is read
    // again for a while, then said (*unread) -- never "no folder chosen" (the default folder's saves, silently)
    std::string text;
    b3io::ReadText got = b3io::read_text(data_dir / "launcher.ini", text);
    for (int k = 0; k < 10 && got == b3io::ReadText::kFailed; ++k) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        got = b3io::read_text(data_dir / "launcher.ini", text);
    }
    if (got == b3io::ReadText::kFailed) {
        if (unread) *unread = true;
        return {};
    }
    std::istringstream f(text);
    std::string line, found;
    auto trim = [](std::string v) {
        while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r')) v.pop_back();
        std::size_t a = 0;
        while (a < v.size() && (v[a] == ' ' || v[a] == '\t')) ++a;
        return v.substr(a);
    };
    while (std::getline(f, line)) {   // (the launcher's own reader, core.cpp config_from_ini: the last one wins)
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos || line.empty() || line[0] == '#') continue;
        if (trim(line.substr(0, eq)) == "saves_dir") found = trim(line.substr(eq + 1));
    }
    // portable mode (1.3.0): a folder inside the install, kept as "<install>/..." (b3port/user_dir.h)
    return found.empty() ? fs::path() : path_from_utf8(b3io::install_resolved(found, b3io::exe_dir()));
}

bool has_saves(const fs::path& root) {
    std::error_code ec;
    for (int n = 1; n <= kSlots; ++n)
        if (fs::is_regular_file(profile_file(root, n), ec) || fs::is_directory(legacy_profile_folder(root, n), ec)) return true;
    return false;
}

namespace {
bool fault(const std::string& step);                     // (saves160: below)
std::string joined(const std::vector<std::string>& lines);
}  // namespace

int copy_saves(const fs::path& from, const fs::path& to, std::string* error, int* kept) {
    int copied = 0, left = 0;
    struct Kept { int* out; int& n; ~Kept() { if (out) *out = n; } } report{kept, left};
    std::error_code ec;
    fs::create_directories(to, ec);
    if (ec || !fs::is_directory(to, ec)) {
        if (error) *error = "cannot make the folder " + utf8_text(to) + (ec ? ": " + ec.message() : std::string());
        return -1;
    }
    // saves160 (P5, review): a copy cut short is finished by the next one. Each file goes whole (a temporary name, then
    // renamed: never a part of one under its name), and <to>/.b3-copy-unfinished lists the files this copy put there
    // until it ends: the next call counts those as its own (copied, not "already there") and copies the rest.
    const fs::path marker = to / ".b3-copy-unfinished";
    std::set<std::string> ours;
    {
        std::string text;
        if (b3io::read_text(marker, text) == b3io::ReadText::kRead) {
            std::istringstream in(text);
            for (std::string l; std::getline(in, l);)
                if (!l.empty()) ours.insert(l);
        }
    }
    std::string listed = joined(std::vector<std::string>(ours.begin(), ours.end()));
    // one file, never over one already there
    auto one = [&](const fs::path& src, const fs::path& dst) -> bool {
        std::error_code e;
        const std::string rel = b3io::u8string(fs::relative(dst, to, e));
        if (fs::exists(dst, e)) {
            if (ours.count(rel)) ++copied;   // (an earlier, unfinished copy's)
            else ++left;
            return true;
        }
        if (dst.has_parent_path()) fs::create_directories(dst.parent_path(), e);
        listed += rel + "\n";
        const fs::path part = b3io::tmp_beside(dst);
        if (!b3io::replace_file(marker, listed) || fault("copy.file") || !fs::copy_file(src, part, fs::copy_options::overwrite_existing, e) || e ||
            (fs::rename(part, dst, e), e)) {
            std::error_code r;
            fs::remove(part, r);
            listed.resize(listed.size() - rel.size() - 1);   // (T4: not this copy's: never counted as copied by the next)
            b3io::replace_file(marker, listed);
            if (error) *error = "cannot copy " + utf8_text(src.filename()) + (e ? ": " + e.message() : std::string());
            return false;
        }
        ++copied;
        return true;
    };
    // a folder's files, below it too
    auto tree = [&](const fs::path& src, const fs::path& dst) -> bool {
        std::error_code e;
        for (fs::recursive_directory_iterator it(src, e), end; !e && it != end; it.increment(e)) {
            std::error_code t;
            if (!it->is_regular_file(t)) continue;
            if (!one(it->path(), dst / fs::relative(it->path(), src, t))) return false;
        }
        if (e) {
            if (error) *error = "cannot read " + utf8_text(src) + ": " + e.message();
            return false;
        }
        return true;
    };
    for (int n = 1; n <= kSlots; ++n) {
        const fs::path sav = profile_file(from, n);
        fs::path bak = sav;
        bak += ".bak";
        fs::path unfinished = sav;   // (T5: the save the game could not write at its exit: ProfileCard's side file)
        unfinished += ".unfinished";
        for (const fs::path& f : {sav, bak, unfinished})
            if (fs::is_regular_file(f, ec) && !one(f, to / f.filename())) return -1;
        if (fs::is_directory(legacy_profile_folder(from, n), ec) &&
            !tree(legacy_profile_folder(from, n), legacy_profile_folder(to, n)))
            return -1;
    }
    if (fs::is_regular_file(from / "active-slot.txt", ec) && !one(from / "active-slot.txt", to / "active-slot.txt")) return -1;
    if (fs::is_directory(from / "backups", ec) && !tree(from / "backups", to / "backups")) return -1;
    // saves160 (L1): the rest the port keeps beside the saves -- each file's records (records/<N>/, records/names.txt),
    // its achievements (achievements/<N>-p<k>.json), the rivals' grudges (nemesis.txt), progress put aside with a save
    // (aside/), and the saves kept beside a file (profile-N-set-aside-*, -unsaved-*, -unreadable-*: files, and
    // a set-aside older folder). game.lock is the running game's own, not copied. (online_records.txt, ghosts/ and
    // replays/ live in the user data folder, not here: a new save folder does not move them.)
    for (const char* dir : {"records", "achievements", kProgressAside})
        if (fs::is_directory(from / dir, ec) && !tree(from / dir, to / dir)) return -1;
    if (fs::is_regular_file(from / "nemesis.txt", ec) && !one(from / "nemesis.txt", to / "nemesis.txt")) return -1;
    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = b3io::u8string(it->path().filename());
        if (name.rfind("profile-", 0) != 0 || (name.find("-set-aside-") == std::string::npos && name.find("-unsaved-") == std::string::npos &&
                                               name.find("-unreadable-") == std::string::npos))
            continue;
        std::error_code t;
        if (it->is_regular_file(t) ? !one(it->path(), to / it->path().filename())
                                   : it->is_directory(t) && !tree(it->path(), to / it->path().filename()))
            return -1;
    }
    fs::remove(marker, ec);   // (finished)
    return copied;
}

fs::path profile_file(const fs::path& root, int slot) { return root / ("profile-" + std::to_string(slot) + ".sav"); }
fs::path legacy_profile_folder(const fs::path& root, int slot) { return root / ("profile-" + std::to_string(slot)); }

std::optional<LoadedProfile> load_profile(const fs::path& root, int slot, std::string* error,
                                          std::optional<std::int64_t> fixed_file_time) {
    if (slot < 1 || slot > kSlots) {
        if (error) *error = "invalid slot " + std::to_string(slot);
        return std::nullopt;
    }
    std::error_code ec;
    LoadedProfile out;
    if (fs::exists(profile_file(root, slot), ec)) {
        auto d = read_sav_file(profile_file(root, slot), error);
        if (!d) return std::nullopt;
        out.dirs = std::move(*d);
        out.source = ProfileSource::kSav;
        return out;
    }
    if (fs::is_directory(legacy_profile_folder(root, slot), ec)) {
        auto d = load_profile_slot(root, slot, error, fixed_file_time);
        if (!d) return std::nullopt;
        out.dirs = std::move(*d);
        out.source = ProfileSource::kFolder;
    }
    return out;
}

bool store_profile(const fs::path& root, int slot, const Directories& dirs, std::string* error) {
    if (slot < 1 || slot > kSlots) {
        if (error) *error = "invalid slot " + std::to_string(slot);
        return false;
    }
    // fsrobust: the new save written and flushed to the disk beside the old one first; only then the old file is kept in
    // backups/ (mac5) and replaced in one step. A write that fails (disk full, read-only, a sync client's lock) leaves
    // profile-N.sav and every backup as they were, and a retry of the same failure makes no new backup (the newest
    // already holds this file): the good backups are never rotated out by retries.
    return store_profile_bytes(root, slot, write_sav(dirs), error);
}

bool store_profile_bytes(const fs::path& root, int slot, const Bytes& bytes, std::string* error) {
    if (slot < 1 || slot > kSlots) {
        if (error) *error = "invalid slot " + std::to_string(slot);
        return false;
    }
    if (!saves_root_ready(root, false, error)) return false;   // a folder that has gone is not made again here
    const fs::path p = profile_file(root, slot);
    std::error_code ec;
    if (fs::is_regular_file(p, ec) && file_equals(p, bytes)) return true;   // the same save: nothing to write or keep
    const fs::path tmp = b3io::tmp_beside(p);
    if (!b3io::write_synced(tmp, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), error)) return false;
    if (fs::is_regular_file(p, ec) && !same_bytes(p, newest_backup(root, slot)))
        backup_profile(root, slot, static_cast<std::int64_t>(std::time(nullptr)));
    return b3io::commit_replace(tmp, p, error);
}

fs::path backup_profile(const fs::path& root, int slot, std::int64_t now_unix, int keep) {
    std::error_code ec;
    const fs::path cur = profile_file(root, slot);
    if (slot < 1 || slot > kSlots || !fs::is_regular_file(cur, ec)) return {};
    const fs::path dir = root / "backups";
    fs::create_directories(dir, ec);
    const std::string stamp = local_stamp(now_unix);
    const std::string prefix = "profile-" + std::to_string(slot) + "-";
    fs::path out = dir / (prefix + stamp + ".sav");
    for (int n = 2; fs::exists(out, ec) && n < 100; ++n) out = dir / (prefix + stamp + "-" + std::to_string(n) + ".sav");
    if (!fs::copy_file(cur, out, fs::copy_options::overwrite_existing, ec)) return {};
    // fsrobust: what stays: the newest `keep`, and the first (oldest) of each of the last kKeepBackupDays days
    if (keep < 0) return out;
    const std::vector<Backup> mine = slot_backups(root, slot);   // oldest first
    std::vector<bool> stays(mine.size(), false);
    for (std::size_t i = mine.size() > std::size_t(keep) ? mine.size() - std::size_t(keep) : 0; i < mine.size(); ++i) stays[i] = true;
    int days = 0;
    for (std::size_t i = mine.size(); i-- > 0 && days < kKeepBackupDays;) {   // newest day first
        const std::string day = mine[i].stamp.substr(0, 8);
        std::size_t first = i;
        while (first > 0 && mine[first - 1].stamp.compare(0, 8, day) == 0) --first;
        stays[first] = true;
        ++days;
        i = first;
    }
    for (std::size_t i = 0; i < mine.size(); ++i)
        if (!stays[i]) fs::remove(mine[i].path, ec);
    return out;
}

bool saves_root_ready(const fs::path& root, bool create, std::string* error) {
    std::error_code ec;
    if (fs::is_directory(root, ec)) return true;
    if (create && !root.empty()) {
        fs::create_directories(root, ec);
        if (fs::is_directory(root, ec)) return true;
        if (error) *error = "cannot make the save folder " + b3io::u8string(root) + (ec ? ": " + ec.message() : std::string());
        return false;
    }
    if (error) *error = "the save folder " + b3io::u8string(root) + " is not there (a drive or network folder not connected?)";
    return false;
}

bool write_active_slot(const fs::path& root, int slot, std::string* error) {
    if (!saves_root_ready(root, false, error)) return false;
    return b3io::replace_file(root / "active-slot.txt", std::to_string(slot) + "\n", error);   // fsrobust
}

// ---- saves160 (L2): a file's progress put aside with its save, and brought back with it ----
namespace {
std::function<bool(const std::string&)> g_fault;   // tests: a step that fails (set_save_fault)
bool fault(const std::string& step) { return g_fault && g_fault(step); }
std::mutex g_frozen_m;
std::set<int> g_frozen;   // freeze_progress

// slot `slot`'s achievement files (achievements/<N>-p<k>.json)
std::vector<fs::path> progress_achievements(const fs::path& root, int slot) {
    std::vector<fs::path> out;
    const std::string prefix = std::to_string(slot) + "-p";
    std::error_code ec;
    for (fs::directory_iterator it(root / "achievements", ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = b3io::u8string(it->path().filename());
        std::error_code t;
        if (name.rfind(prefix, 0) == 0 && name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0 && it->is_regular_file(t))
            out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}
fs::path records_dir(const fs::path& root, int slot) { return root / "records" / std::to_string(slot); }
fs::path nemesis_file(const fs::path& root) { return root / "nemesis.txt"; }
// nemesis.txt's lines of slot `slot` ("d <slot> <model> <n> <name>", "n <slot> ..."): `mine` those, `rest` the others
bool nemesis_line_slot(const std::string& line, int& slot) {
    char kind = 0;
    int used = 0;
    return std::sscanf(line.c_str(), "%c %d %n", &kind, &slot, &used) == 2 && used > 0 && (kind == 'd' || kind == 'n');
}
void split_nemesis(const std::string& text, int slot, std::vector<std::string>& mine, std::vector<std::string>& rest) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        int s = 0;
        (nemesis_line_slot(line, s) && s == slot ? mine : rest).push_back(line);
    }
}
std::string with_slot(const std::string& line, int slot) {   // the same line for another slot
    const std::size_t a = line.find(' '), b = a == std::string::npos ? a : line.find(' ', a + 1);
    return b == std::string::npos ? line : line.substr(0, a + 1) + std::to_string(slot) + line.substr(b);
}
std::string joined(const std::vector<std::string>& lines) {
    std::string s;
    for (const std::string& l : lines) s += l + "\n";
    return s;
}
std::vector<std::string> nemesis_of(const fs::path& root, int slot) {
    std::string text;
    std::vector<std::string> mine, rest;
    if (b3io::read_text(nemesis_file(root), text) == b3io::ReadText::kRead) split_nemesis(text, slot, mine, rest);
    return mine;
}
bool has_progress(const fs::path& root, int slot) {
    std::error_code ec;
    return fs::is_directory(records_dir(root, slot), ec) || !progress_achievements(root, slot).empty() || !nemesis_of(root, slot).empty();
}
// the bytes of a save as an import would store them (write_sav of its game save), for comparing a save with a copy
Bytes canonical_save(const Bytes& sav) {
    auto dirs = read_sav(sav);
    if (!dirs) return sav;
    auto game = game_save(*dirs);
    return game ? write_sav(*game) : sav;
}
Bytes file_bytes(const fs::path& p) {
    std::string t;
    return b3io::read_text(p, t) == b3io::ReadText::kRead ? Bytes(t.begin(), t.end()) : Bytes{};
}
// T3 (review): a file's bytes, or none when it is not there or did not read -- two reads that failed never compare equal
std::optional<Bytes> bytes_of(const fs::path& p) {
    std::string t;
    if (b3io::read_text(p, t) != b3io::ReadText::kRead) return std::nullopt;
    return Bytes(t.begin(), t.end());
}
bool same_file(const fs::path& a, const fs::path& b) {
    const auto x = bytes_of(a), y = bytes_of(b);
    return x && y && *x == *y;
}
// the stamp of a backup's name (backups/profile-N-<stamp>[-n].sav), else `fallback`
std::string backup_stamp(const fs::path& backup, int slot, const std::string& fallback) {
    const std::string name = b3io::u8string(backup.filename()), prefix = "profile-" + std::to_string(slot) + "-";
    if (name.rfind(prefix, 0) != 0 || name.size() < prefix.size() + 4 + 15) return fallback;
    return name.substr(prefix.size(), name.size() - prefix.size() - 4);
}
// every file below `d` (relative paths), sorted
std::vector<fs::path> files_below(const fs::path& d) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code t;
        if (it->is_regular_file(t)) out.push_back(fs::relative(it->path(), d, t));
    }
    std::sort(out.begin(), out.end());
    return out;
}
// folders below `d` (and `d` itself when `self`) that hold no file any more, removed
void remove_empty_dirs(const fs::path& d, bool self) {
    std::error_code ec;
    std::vector<fs::path> dirs;
    for (fs::recursive_directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code t;
        if (it->is_directory(t)) dirs.push_back(it->path());
    }
    std::sort(dirs.begin(), dirs.end(), [](const fs::path& a, const fs::path& b) { return a.native().size() > b.native().size(); });
    for (const fs::path& x : dirs) fs::remove(x, ec);   // (only an empty one goes)
    if (self) fs::remove(d, ec);
}
bool rename_step(const fs::path& from, const fs::path& to, const std::string& step) {
    if (fault(step)) return false;
    std::error_code ec;
    if (to.has_parent_path()) fs::create_directories(to.parent_path(), ec);
    fs::rename(from, to, ec);
    return !ec;
}
bool write_step(const fs::path& p, const std::string& text, const std::string& step) { return !fault(step) && b3io::replace_file(p, text); }

// An aside folder's progress put back as slot `slot`'s: each piece the slot does not have (a file the slot has with the
// same bytes: the aside copy dropped). True when nothing is left in it but the save's copy (then the folder goes);
// else it stays and `note` names it (a piece that could not move, or one the slot has with other contents)
bool restore_into(const fs::path& root, int slot, const fs::path& d, std::string* note) {
    bool all = true;
    for (const fs::path& rel : files_below(d / "records")) {
        const fs::path from = d / "records" / rel, to = records_dir(root, slot) / rel;
        std::error_code ec;
        if (fs::exists(to, ec)) {
            if (same_file(to, from)) fs::remove(from, ec);
            else all = false;   // (other contents, or one of the two did not read: kept)
        } else if (!rename_step(from, to, "restore.records")) {
            all = false;
        }
    }
    for (const fs::path& rel : files_below(d / "achievements")) {
        const std::string name = b3io::u8string(rel.filename());
        const fs::path from = d / "achievements" / rel, to = root / "achievements" / (std::to_string(slot) + "-" + name);
        std::error_code ec;
        if (fs::exists(to, ec)) {
            if (same_file(to, from)) fs::remove(from, ec);
            else all = false;
        } else if (!rename_step(from, to, "restore.achievement")) {
            all = false;
        }
    }
    {   // the rivals' lines: as this slot's, each one the file does not have yet
        std::string kept, now;
        if (b3io::read_text(d / "nemesis.txt", kept) == b3io::ReadText::kRead && !kept.empty()) {
            const b3io::ReadText r = b3io::read_text(nemesis_file(root), now);
            std::vector<std::string> mine, rest, add;
            split_nemesis(now, slot, mine, rest);
            std::istringstream in(kept);
            std::string line;
            bool clash = false;
            // (a line: kind, slot, model, count, name; one the slot has for the same kind, model and name with another
            //  count is left aside: the two are not merged)
            auto key_of = [](const std::string& l) {
                char kind = 0;
                int sl = 0, n = 0, used = 0;
                unsigned long long model = 0;
                if (std::sscanf(l.c_str(), "%c %d %llx %d %n", &kind, &sl, &model, &n, &used) != 4 || used <= 0) return std::string();
                return std::string(1, kind) + " " + std::to_string(model) + " " + l.substr(std::size_t(used));
            };
            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;
                const std::string l = with_slot(line, slot);
                if (std::find(mine.begin(), mine.end(), l) != mine.end()) continue;
                bool other = false;
                for (const std::string& m : mine) other = other || (!key_of(m).empty() && key_of(m) == key_of(l));
                if (other) clash = true;
                else add.push_back(l);
            }
            if (r == b3io::ReadText::kFailed) all = false;
            else if (add.empty() || write_step(nemesis_file(root), now + (now.empty() || now.back() == '\n' ? "" : "\n") + joined(add), "restore.nemesis")) {
                std::error_code ec;
                if (!clash) fs::remove(d / "nemesis.txt", ec);
                else all = false;
            } else {
                all = false;
            }
        }
    }
    remove_empty_dirs(d, false);
    const std::vector<fs::path> left = files_below(d);
    if (all && (left.empty() || (left.size() == 1 && left[0] == fs::path("save.sav")))) {
        std::error_code ec;
        fs::remove_all(d, ec);
        return true;
    }
    if (note) *note = "part of the old progress could not be put back: it is kept in " + b3io::u8string(d);
    return false;
}

// the folders of progress put aside (newest first: their names begin with the slot, then the stamp)
std::vector<fs::path> aside_dirs(const fs::path& root) {
    std::vector<fs::path> dirs;
    std::error_code ec;
    for (fs::directory_iterator it(root / kProgressAside, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code t;
        if (it->is_directory(t)) dirs.push_back(it->path());
    }
    return dirs;
}
std::string stamp_of(const fs::path& d) {   // "<slot>-<stamp>": the part after the slot
    const std::string n = b3io::u8string(d.filename());
    const std::size_t dash = n.find('-');
    return dash == std::string::npos ? n : n.substr(dash + 1);
}
bool same_tree(const fs::path& a, const fs::path& b) {
    const std::vector<fs::path> fa = files_below(a), fb = files_below(b);
    if (fa != fb) return false;
    for (const fs::path& f : fa)
        if (!same_file(a / f, b / f)) return false;
    return true;
}
}  // namespace

void set_save_fault(std::function<bool(const std::string& step)> fail) { g_fault = std::move(fail); }

void freeze_progress(int slot) {
    std::lock_guard<std::mutex> l(g_frozen_m);
    g_frozen.insert(slot);
}
bool progress_frozen(int slot) {
    std::lock_guard<std::mutex> l(g_frozen_m);
    return g_frozen.count(slot) != 0;
}

bool same_profile(const Directories& a, const Directories& b) {
    auto game_dir = [](const Directories& d) -> const CardSaveDirectory* {
        for (const CardSaveDirectory& x : d)
            if (x.name == kGameSaveDirectory) return &x;
        return nullptr;
    };
    const CardSaveDirectory *x = game_dir(a), *y = game_dir(b);
    // (a console with a flat clock battery stamps every save with one default date -- any date before the
    //  game came out (2004) is no evidence; and the profiles' names must match too. In doubt: another profile, whose
    //  progress is moved aside and comes back with it -- never merged)
    if (!x || !y || !(x->created == y->created) || x->created.year < 2004) return false;
    const auto pa = decode_game_save(a), pb = decode_game_save(b);
    if (!pa || !pb || pa->empty() || pa->size() != pb->size()) return false;
    for (std::size_t i = 0; i < pa->size(); ++i)
        if ((*pa)[i].name.empty() || (*pa)[i].name != (*pb)[i].name || (*pa)[i].index != (*pb)[i].index) return false;
    return true;
}

fs::path aside_progress(const fs::path& root, int slot, const std::string& stamp, const fs::path& save, std::string* error) {
    if (slot < 1 || slot > kSlots || !has_progress(root, slot)) return {};
    auto fail = [&](const std::string& w) {
        if (error) *error = w;
        return fs::path();
    };
    // the rivals' file read whole first: unread, nothing is moved (its lines would be left to another profile)
    std::string nem;
    const b3io::ReadText nr = b3io::read_text(nemesis_file(root), nem);
    if (nr == b3io::ReadText::kFailed) return fail("cannot read " + b3io::u8string(nemesis_file(root)));
    std::vector<std::string> nem_mine, nem_rest;
    split_nemesis(nem, slot, nem_mine, nem_rest);
    std::error_code ec;
    const std::string base = std::to_string(slot) + "-" + stamp;
    fs::path dir = root / kProgressAside / base;
    for (int n = 2; fs::exists(dir, ec) && n < 100; ++n) dir = root / kProgressAside / (base + "-" + std::to_string(n));
    if (fault("aside.mkdir") || (fs::create_directories(dir, ec), ec)) {
        remove_empty_dirs(root / kProgressAside, true);   // (no empty folder left behind)
        return fail("cannot make " + b3io::u8string(dir) + (ec ? ": " + ec.message() : std::string()));
    }
    // undo: every piece moved goes back; the folder goes only when all of it did -- else it stays, named
    std::vector<std::pair<fs::path, fs::path>> moved;   // (where it was, where it is now)
    bool nemesis_moved = false;
    auto undo = [&](const std::string& w) {
        bool back = true;
        for (auto it = moved.rbegin(); it != moved.rend(); ++it) back = rename_step(it->second, it->first, "undo.rename") && back;
        if (nemesis_moved) back = write_step(nemesis_file(root), nem, "undo.nemesis") && back;
        if (back) {
            std::error_code e;
            fs::remove_all(dir, e);
            remove_empty_dirs(root / kProgressAside, true);
            return fail(w);
        }
        return fail(w + "; part of the file's progress could not be put back: it is kept in " + b3io::u8string(dir));
    };
    if (!save.empty() && fs::is_regular_file(save, ec)) {
        const Bytes b = file_bytes(save);
        if (b.empty() || !write_step(dir / "save.sav", std::string(b.begin(), b.end()), "aside.copy"))
            return undo("cannot keep a copy of the save with its progress in " + b3io::u8string(dir));
    }
    if (fs::is_directory(records_dir(root, slot), ec)) {
        if (!rename_step(records_dir(root, slot), dir / "records", "aside.records")) return undo("cannot move " + b3io::u8string(records_dir(root, slot)));
        moved.emplace_back(records_dir(root, slot), dir / "records");
    }
    for (const fs::path& a : progress_achievements(root, slot)) {
        const std::string name = b3io::u8string(a.filename());
        const fs::path to = dir / "achievements" / name.substr(name.find('-') + 1);   // ("p<k>.json": the slot's in the folder's name)
        if (!rename_step(a, to, "aside.achievement")) return undo("cannot move " + b3io::u8string(a));
        moved.emplace_back(a, to);
    }
    if (!nem_mine.empty()) {
        if (!write_step(dir / "nemesis.txt", joined(nem_mine), "aside.nemesis")) return undo("cannot keep the rivals of file " + std::to_string(slot));
        if (!write_step(nemesis_file(root), joined(nem_rest), "aside.nemesis.replace")) return undo("cannot write " + b3io::u8string(nemesis_file(root)));
        nemesis_moved = true;
    }
    // (nothing there grows without end, and no player's progress is ever dropped to keep under a cap) only an
    // exact duplicate goes: an older folder with the same save and the same files
    for (const fs::path& other : aside_dirs(root))
        if (other != dir && same_tree(other, dir)) fs::remove_all(other, ec);
    return dir;
}

namespace {
// `recovery` (T1, review): only this file's own folders (a move of its own cut short), by the save's exact or canonical
// bytes -- never another file's progress by same_profile (the same profile in two files)
fs::path bring_back_impl(const fs::path& root, int slot, const Bytes& save_bytes, std::string* note, bool recovery) {
    if (slot < 1 || slot > kSlots || save_bytes.empty()) return {};
    std::vector<fs::path> dirs;
    for (const fs::path& d : aside_dirs(root)) {
        std::error_code t;
        if (fs::is_regular_file(d / "save.sav", t)) dirs.push_back(d);
    }
    if (dirs.empty()) return {};
    // this slot's first, then the newest
    const std::string mine = std::to_string(slot) + "-";
    std::sort(dirs.begin(), dirs.end(), [&](const fs::path& a, const fs::path& b) {
        const bool ma = b3io::u8string(a.filename()).rfind(mine, 0) == 0, mb = b3io::u8string(b.filename()).rfind(mine, 0) == 0;
        if (ma != mb) return ma;
        return stamp_of(a) > stamp_of(b);
    });
    const Bytes want = canonical_save(save_bytes);
    const auto want_dirs = read_sav(save_bytes);
    for (const fs::path& d : dirs) {
        if (recovery && b3io::u8string(d.filename()).rfind(mine, 0) != 0) continue;
        const auto kept_or = bytes_of(d / "save.sav");
        if (!kept_or) {   // T3: a copy that does not read matches nothing (said)
            if (note) *note = "the save kept in " + b3io::u8string(d) + " could not be read";
            continue;
        }
        const Bytes& kept = *kept_or;
        bool match = kept == save_bytes || canonical_save(kept) == want;
        if (!match && !recovery && want_dirs) {   // P4: an older or newer save of the same profile (its name and a real date): its progress
            const auto kept_dirs = read_sav(kept);
            match = kept_dirs && same_profile(*kept_dirs, *want_dirs);
        }
        if (!match) continue;
        restore_into(root, slot, d, note);
        return d;
    }
    return {};
}
}  // namespace

fs::path bring_back_progress(const fs::path& root, int slot, const Bytes& save_bytes, std::string* note) {
    return bring_back_impl(root, slot, save_bytes, note, false);
}

fs::path recover_progress(const fs::path& root, int slot, std::string* note) {
    std::error_code ec;
    if (slot < 1 || slot > kSlots || !fs::is_directory(root / kProgressAside, ec) || !fs::is_regular_file(profile_file(root, slot), ec)) return {};
    const auto sav = bytes_of(profile_file(root, slot));
    if (!sav) return {};   // (T3: the save did not read: nothing matched against it)
    return bring_back_impl(root, slot, *sav, note, true);
}

AsideInfo aside_info(const fs::path& root) {
    AsideInfo i;
    for (const fs::path& d : aside_dirs(root)) {
        ++i.folders;
        for (const fs::path& f : files_below(d)) {
            std::error_code ec;
            const auto n = fs::file_size(d / f, ec);
            if (!ec) i.bytes += n;
        }
    }
    return i;
}

bool remove_aside(const fs::path& root, std::string* error) {
    std::error_code ec;
    fs::remove_all(root / kProgressAside, ec);
    if (ec && error) *error = "cannot remove " + b3io::u8string(root / kProgressAside) + ": " + ec.message();
    return !ec;
}

std::optional<Directories> import_game_save(const fs::path& from, std::int64_t now_unix, std::string* error, std::string* release) {
    auto all = read_any(from, error);
    if (!all) return std::nullopt;
    auto game = game_save(*all, error, release);
    if (!game) return std::nullopt;
    complete_game_save_icons(*game);   // xboxsave: where the disc is at hand (native_play); else the game's start adds them
    const CardTimestamp now = card_timestamp_from_unix(now_unix);
    const CardTimestamp unset{};
    for (auto& d : *game) {
        if (d.created == unset) d.created = now;
        if (d.modified == unset) d.modified = now;
        for (auto& f : d.files) {
            if (f.created == unset) f.created = now;
            if (f.modified == unset) f.modified = now;
        }
    }
    // the card must hold it (build_card_image refuses names / sizes it cannot store)
    std::string why;
    if (build_card_image(*game, &why).empty()) {
        if (error) *error = "the save does not fit a card: " + why;
        return std::nullopt;
    }
    return game;
}

namespace {
// R5: the save a slot's progress belongs to. The file itself when it reads and its game save is intact; when it is
// damaged, the newest intact backup of the slot made since the file's profile came into the slot -- a damaged copy kept
// aside matched nothing ever again (the records, achievements and rivals put aside with it never came back). Since:
// newer than the backup equal to profile-N.sav.bak (an import leaves the file it replaced there, and the same bytes in
// backups/; none equal: rotated out -- the newest intact one is still from after the import, unless every backup since
// is damaged) and than the slot's newest set-aside (a fresh
// start). An older backup is the profile that was in the slot before (review: B imported over A and damaged before its
// own first backup was judged as A). Empty: none (the damaged file itself is the key, as before).
fs::path identity_save(const fs::path& root, int slot, const fs::path& file) {
    auto intact = [](const fs::path& p) {
        const auto all = read_sav_file(p);
        if (!all) return false;
        const auto game = game_save(*all);
        return game && game_save_intact(*game);
    };
    std::error_code ec;
    if (!file.empty() && fs::is_regular_file(file, ec) && intact(file)) return file;
    const std::vector<Backup> all = slot_backups(root, slot);   // (oldest first)
    std::size_t from = 0;
    fs::path bak = profile_file(root, slot);
    bak += ".bak";
    if (fs::is_regular_file(bak, ec))
        for (std::size_t i = all.size(); i-- > 0;)
            if (same_bytes(bak, all[i].path)) {
                from = i + 1;
                break;
            }
    std::string set_aside;   // the newest "profile-N-set-aside-<stamp>" (a file or the older folder form)
    const std::string prefix = "profile-" + std::to_string(slot) + "-set-aside-";
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = b3io::u8string(it->path().filename());
        if (name.rfind(prefix, 0) == 0 && name.size() >= prefix.size() + 15) set_aside = std::max(set_aside, name.substr(prefix.size(), 15));
    }
    if (!set_aside.empty())
        while (from < all.size() && all[from].stamp <= set_aside) ++from;
    for (std::size_t i = all.size(); i-- > from;)
        if (intact(all[i].path)) return all[i].path;
    return {};
}
}  // namespace

bool import_profile(const fs::path& root, int slot, const fs::path& from, std::int64_t now_unix, std::string* error, std::string* release,
                    fs::path* progress_aside) {
    if (progress_aside) progress_aside->clear();
    auto dirs = import_game_save(from, now_unix, error, release);
    if (!dirs) return false;
    // saveflow: a save the game would call corrupt (and then ask to delete it with the console's browser) is not taken
    std::string damage;
    if (!game_save_intact(*dirs, &damage)) {
        if (error) *error = "the save is damaged and the game would not load it (" + damage + "): not imported";
        return false;
    }
    if (!saves_root_ready(root, false, error)) return false;
    std::error_code ec;
    const fs::path target = profile_file(root, slot);
    const Bytes bytes = write_sav(*dirs);
    fs::path aside;   // saves160 (L2): the old save's progress, moved aside with it
    // (R5: judged before this import's own .bak and backup are made: their boundary is the import before it)
    const fs::path ident = fs::is_regular_file(target, ec) ? identity_save(root, slot, target) : fs::path();
    if (fs::is_regular_file(target, ec)) {
        // fsrobust: the old save kept twice, both checked before anything changes: profile-N.sav.bak (as the launcher
        // says) and in backups/ (with the others: the .bak is one generation, the next import replaces it)
        fs::path bak = target;
        bak += ".bak";
        if (!fs::copy_file(target, bak, fs::copy_options::overwrite_existing, ec) || ec) {
            if (error) *error = "cannot keep the old save as " + b3io::u8string(bak.filename()) + (ec ? ": " + ec.message() : std::string());
            return false;
        }
        fs::path kept = newest_backup(root, slot);
        if (!same_bytes(target, kept) && (kept = backup_profile(root, slot, now_unix)).empty()) {
            if (error) *error = "cannot keep the old save in " + b3io::u8string(root / "backups");
            return false;
        }
        // saves160 (L2): another profile's save takes the file: the old one's records and achievements go aside with it
        // (under its backup's stamp), to come back if it is imported again; the same save, or a later one of the same
        // profile, keeps them
        // (R5: a damaged file is judged, and kept aside, by its profile's newest intact backup: identity_save, above)
        const auto old = ident.empty() ? std::nullopt : read_sav_file(ident);
        const bool same = file_equals(target, bytes) || (old && same_profile(*old, *dirs));
        if (!same) {
            std::string why;
            aside = aside_progress(root, slot, backup_stamp(kept, slot, local_stamp(now_unix)), ident.empty() ? target : ident, &why);
            if (aside.empty() && !why.empty()) {
                if (error) *error = "cannot put the old save's progress aside: " + why;
                return false;
            }
        }
    } else if (has_progress(root, slot)) {
        // (progress with no save in the file -- left by a save removed by hand: aside too, never given to another profile)
        std::string why;
        aside = aside_progress(root, slot, local_stamp(now_unix), {}, &why);
        if (aside.empty() && !why.empty()) {
            if (error) *error = "cannot put the file's old progress aside: " + why;
            return false;
        }
    }
    if (!store_profile(root, slot, *dirs, error)) {
        if (!aside.empty()) restore_into(root, slot, aside, nullptr);
        return false;
    }
    bring_back_progress(root, slot, bytes, nullptr);   // (a save imported again: the progress put aside with it)
    if (progress_aside) *progress_aside = aside;
    return true;
}

std::string profile_problem(const fs::path& root, int slot) {
    std::string why;
    const auto p = load_profile(root, slot, &why);
    if (!p) return why.empty() ? std::string("it does not read") : why;
    const auto game = game_save(p->dirs);
    if (game && !game_save_intact(*game, &why)) return why;
    return {};
}

fs::path set_aside_profile(const fs::path& root, int slot, std::int64_t now_unix, std::string* error) {
    auto fail = [error](std::string w) {
        if (error) *error = std::move(w);
        return fs::path();
    };
    if (slot < 1 || slot > kSlots) return fail("invalid slot " + std::to_string(slot));
    // a game playing from this folder holds its profile in memory and would save it back: it ends first
    if (const std::string h = folder_lock_holder(root); !h.empty()) return fail(h + " plays from this save folder: quit it first");
    std::error_code ec;
    const std::string base = "profile-" + std::to_string(slot) + "-set-aside-" + local_stamp(now_unix);
    auto free_name = [&](const std::string& ext) {
        fs::path out = root / (base + ext);
        for (int n = 2; fs::exists(out, ec) && n < 100; ++n) out = root / (base + "-" + std::to_string(n) + ext);
        return out;
    };
    const fs::path sav = profile_file(root, slot), folder = legacy_profile_folder(root, slot);
    const bool has_sav = fs::is_regular_file(sav, ec), has_folder = fs::is_directory(folder, ec);
    if (!has_sav && !has_folder) return fail("file " + std::to_string(slot) + " is empty: nothing to set aside");
    // saves160 (L2): the file's records and achievements go aside with it (under the same stamp), so the fresh start has
    // none of them, and they come back if the save is ever imported again
    std::string why;
    // (R5: a damaged file's progress kept with its newest intact backup, so importing that brings it back)
    fs::path ident;
    if (has_sav) {
        ident = identity_save(root, slot, sav);
        if (ident.empty()) ident = sav;
    }
    const fs::path progress = aside_progress(root, slot, "set-aside-" + local_stamp(now_unix), ident, &why);
    if (progress.empty() && !why.empty()) return fail("cannot put its progress aside: " + why);
    auto progress_back = [&] {
        if (!progress.empty()) restore_into(root, slot, progress, nullptr);
    };
    // all or nothing: the older folder first (the .sav would be read without it, the folder without the .sav), and a
    // failed .sav puts the folder back
    fs::path folder_to, sav_to;
    if (has_folder) {
        folder_to = free_name("");
        fs::rename(folder, folder_to, ec);
        if (ec) {
            progress_back();
            return fail("cannot rename the folder " + b3io::u8string(folder.filename()) + ": " + ec.message());
        }
    }
    if (has_sav) {
        sav_to = free_name(".sav");
        fs::rename(sav, sav_to, ec);
        if (ec) {
            std::string why = "cannot rename " + b3io::u8string(sav.filename()) + ": " + ec.message();
            if (!folder_to.empty()) {
                std::error_code back;
                fs::rename(folder_to, folder, back);
                if (back) why += "; the folder " + b3io::u8string(folder.filename()) + " could not be put back: it is " + b3io::u8string(folder_to.filename());
            }
            progress_back();
            return fail(why);
        }
    }
    return !sav_to.empty() ? sav_to : folder_to;
}

std::vector<fs::path> unsaved_saves(const fs::path& root, int slot) {
    std::vector<fs::path> out;
    const std::string prefix = "profile-" + std::to_string(slot) + "-unsaved-";
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = b3io::u8string(it->path().filename());
        std::error_code rec;
        if (name.rfind(prefix, 0) == 0 && name.size() > prefix.size() + 4 && name.compare(name.size() - 4, 4, ".sav") == 0 &&
            it->is_regular_file(rec))
            out.push_back(it->path());
    }
    // the stamp in the name (local YYYYMMDD-HHMMSS) sorts as the time
    std::sort(out.begin(), out.end(), [](const fs::path& a, const fs::path& b) { return b3io::u8string(a.filename()) > b3io::u8string(b.filename()); });
    return out;
}

fs::path exit_copies_dir(const fs::path& data_dir) {
    const fs::path data = b3io::user_dir_choice().kind == b3io::UserDirKind::kPortable ? b3io::platform_user_dir() : data_dir;
    return data.empty() ? data : data / "unsaved";
}

std::vector<fs::path> exit_copies(const fs::path& dir, int slot) {
    std::vector<fs::path> out;
    const std::string prefix = "profile-" + std::to_string(slot) + "-";
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !dir.empty() && !ec && it != end; it.increment(ec)) {
        const std::string name = b3io::u8string(it->path().filename());
        std::error_code rec;
        if (name.rfind(prefix, 0) == 0 && name.size() > prefix.size() + 4 && std::isdigit(static_cast<unsigned char>(name[prefix.size()])) &&
            name.compare(name.size() - 4, 4, ".sav") == 0 && it->is_regular_file(rec))   // (profile-N-<stamp>.sav: local_stamp)
            out.push_back(it->path());
    }
    std::sort(out.begin(), out.end(), [](const fs::path& a, const fs::path& b) { return b3io::u8string(a.filename()) > b3io::u8string(b.filename()); });
    return out;
}

namespace {
std::mutex g_copy_release_m;
std::string g_copy_release;
fs::path origin_file(const fs::path& copy) {
    fs::path t = copy;
    t.replace_extension(".txt");
    return t;
}
}  // namespace

void set_exit_copy_release(const std::string& release) {
    const std::lock_guard<std::mutex> lock(g_copy_release_m);
    g_copy_release = release;
}

ExitCopyOrigin exit_copy_origin(const fs::path& copy) {
    ExitCopyOrigin o;
    std::string text;
    if (b3io::read_text(origin_file(copy), text) != b3io::ReadText::kRead) return o;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t eq = line.find(" = ");
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), val = line.substr(eq + 3);
        if (key == "save_folder") o.saves = b3io::u8path(val);
        else if (key == "disc") o.release = val;
    }
    o.known = !o.saves.empty();
    return o;
}

CopyPlace exit_copy_place(const ExitCopyOrigin& origin, const fs::path& saves, const std::string& release) {
    if (!origin.known) return CopyPlace::kUnknown;
    if (!release.empty() && !origin.release.empty() && origin.release != release) return CopyPlace::kElsewhere;
    std::error_code ec;
    if (!saves.empty() && fs::equivalent(origin.saves, saves, ec) && !ec) return CopyPlace::kHere;
    if (!saves.empty() && origin.saves.lexically_normal() == saves.lexically_normal()) return CopyPlace::kHere;   // (by its name)
    std::error_code xec;
    return fs::is_directory(origin.saves, xec) ? CopyPlace::kElsewhere : CopyPlace::kUnknown;   // (not there now: not known)
}

bool use_unsaved(const fs::path& root, int slot, const fs::path& from, std::int64_t now_unix, std::string* error) {
    if (const std::string h = folder_lock_holder(root); !h.empty()) {
        if (error) *error = h + " plays from this save folder: quit it first";
        return false;
    }
    return import_profile(root, slot, from, now_unix, error);
}

fs::path keep_unreadable(const fs::path& root, int slot, std::int64_t now_unix) {
    std::error_code ec;
    const fs::path sav = profile_file(root, slot);
    if (slot < 1 || slot > kSlots || !fs::is_regular_file(sav, ec)) return {};
    const std::string prefix = "profile-" + std::to_string(slot) + "-unreadable-";
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = b3io::u8string(it->path().filename());
        if (name.rfind(prefix, 0) == 0 && same_bytes(it->path(), sav)) return it->path();
    }
    fs::path out = root / (prefix + local_stamp(now_unix) + ".sav");
    for (int n = 2; fs::exists(out, ec) && n < 100; ++n) out = root / (prefix + local_stamp(now_unix) + "-" + std::to_string(n) + ".sav");
    if (!fs::copy_file(sav, out, fs::copy_options::none, ec) || ec) return {};
    return out;
}

namespace {
fs::path lock_file(const fs::path& root) { return root / "game.lock"; }
long this_pid() {
#ifdef _WIN32
    return static_cast<long>(GetCurrentProcessId());
#else
    return static_cast<long>(getpid());
#endif
}
std::string this_host() {
#ifdef _WIN32
    if (const auto c = b3io::getenv("COMPUTERNAME")) return *c;
    return "this computer";
#else
    char h[256] = {};
    if (gethostname(h, sizeof h - 1) == 0 && h[0]) return h;
    return "this computer";
#endif
}
// This boot of this computer: Linux's boot id; elsewhere "t<the boot's Unix second>" (the clock minus the uptime: equal
// within kBootSlack seconds for the same boot)
constexpr std::int64_t kBootSlack = 120;
std::string this_boot() {
#if defined(_WIN32)
    const std::int64_t up = static_cast<std::int64_t>(GetTickCount64() / 1000);
    return "t" + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count() - up);
#elif defined(__APPLE__)
    struct timeval tv{};
    std::size_t n = sizeof tv;
    int mib[2] = {CTL_KERN, KERN_BOOTTIME};
    if (sysctl(mib, 2, &tv, &n, nullptr, 0) == 0 && tv.tv_sec > 0) return "t" + std::to_string(static_cast<long long>(tv.tv_sec));
    return {};
#else
    std::ifstream f("/proc/sys/kernel/random/boot_id");
    std::string id;
    std::getline(f, id);
    return id;
#endif
}
bool same_boot(const std::string& a, const std::string& b) {
    if (a.empty() || b.empty()) return false;
    if (a[0] == 't' && b[0] == 't') {
        const long long x = std::strtoll(a.c_str() + 1, nullptr, 10), y = std::strtoll(b.c_str() + 1, nullptr, 10);
        return x > 0 && y > 0 && (x > y ? x - y : y - x) <= kBootSlack;
    }
    return a == b;
}
// When process `pid` started (an opaque number: Linux /proc/<pid>/stat's start time, Windows' creation time, the Mac's
// proc_pidinfo start time); 0 when unknown. A pid used again by another program after the game ended has another one.
std::uint64_t process_start(long pid) {
#if defined(_WIN32)
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!p) return 0;
    FILETIME c{}, e{}, k{}, u{};
    const bool ok = GetProcessTimes(p, &c, &e, &k, &u);
    CloseHandle(p);
    return ok ? (std::uint64_t(c.dwHighDateTime) << 32 | c.dwLowDateTime) : 0;
#elif defined(__APPLE__)
    // saveflow: the BSD info's start time (seconds, microseconds). Not built on the Linux machine: checked on the Mac.
    struct proc_bsdinfo info {};
    if (proc_pidinfo(static_cast<int>(pid), PROC_PIDTBSDINFO, 0, &info, static_cast<int>(sizeof info)) != static_cast<int>(sizeof info))
        return 0;
    return std::uint64_t(info.pbi_start_tvsec) * 1000000ull + std::uint64_t(info.pbi_start_tvusec);
#else
    std::ifstream f("/proc/" + std::to_string(pid) + "/stat");
    std::string s;
    std::getline(f, s);
    const std::size_t close = s.rfind(')');   // the name may hold spaces and brackets: the fields follow the last ')'
    if (close == std::string::npos) return 0;
    std::size_t at = close + 2;
    for (int field = 3; field < 22 && at < s.size(); ++field) {   // field 22: starttime
        at = s.find(' ', at);
        if (at == std::string::npos) return 0;
        ++at;
    }
    return std::strtoull(s.c_str() + at, nullptr, 10);
#endif
}
bool process_alive(long pid) {
#ifdef _WIN32
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!p) return GetLastError() == ERROR_ACCESS_DENIED;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(p, &code) && code == STILL_ACTIVE;
    CloseHandle(p);
    return alive;
#else
    return pid > 0 && (kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM);
#endif
}
std::optional<FolderLock> read_lock_file(const fs::path& root) {
    std::ifstream f(lock_file(root), std::ios::binary);
    if (!f) return std::nullopt;
    FolderLock l;
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "pid") l.pid = std::strtol(v.c_str(), nullptr, 10);
        else if (k == "host") l.host = v;
        else if (k == "boot") l.boot = v;
        else if (k == "start") l.start = std::strtoull(v.c_str(), nullptr, 10);
        else if (k == "slot") l.slot = static_cast<int>(std::strtol(v.c_str(), nullptr, 10));
        else if (k == "since") l.since = std::strtoll(v.c_str(), nullptr, 10);
    }
    return l;
}
bool mine(const FolderLock& l) { return l.pid == this_pid() && l.host == this_host() && same_boot(l.boot, this_boot()); }
}  // namespace

bool folder_lock_live(const FolderLock& l) {
    if (l.host != this_host() || !same_boot(l.boot, this_boot())) return false;   // another computer, or before this boot
    if (l.pid == this_pid() || !process_alive(l.pid)) return false;
    const std::uint64_t now = l.start ? process_start(l.pid) : 0;
    return !l.start || !now || now == l.start;   // (the same pid, another program: not the game)
}

std::optional<FolderLock> read_folder_lock(const fs::path& root) { return read_lock_file(root); }

std::string folder_lock_holder(const fs::path& root) {
    const auto l = read_lock_file(root);
    if (!l || !folder_lock_live(*l)) return {};
    if (l->slot == kLauncherMoveSlot) return "the launcher, moving your data folder (since " + local_stamp(l->since) + ")";   // portable mode
    return "another game on this computer (file " + std::to_string(l->slot) + ", since " + local_stamp(l->since) + ")";
}

bool acquire_folder_lock(const fs::path& root, int slot, std::int64_t now_unix, std::string* holder) {
    if (const std::string h = folder_lock_holder(root); !h.empty()) {
        if (holder) *holder = h;
        return false;
    }
    const std::string text = "pid=" + std::to_string(this_pid()) + "\nhost=" + this_host() + "\nboot=" + this_boot() +
                             "\nstart=" + std::to_string(process_start(this_pid())) + "\nslot=" + std::to_string(slot) +
                             "\nsince=" + std::to_string(now_unix) + "\n";
    return b3io::replace_file(lock_file(root), text, nullptr, false);
}

void release_folder_lock(const fs::path& root) {
    const auto l = read_lock_file(root);
    if (!l || !mine(*l)) return;   // another game's (it took over a stale one)
    std::error_code ec;
    fs::remove(lock_file(root), ec);
}

// ---- ProfileCard ----
struct ProfileCard::Shared {
    mutable std::mutex m;
    Request request = Request::kNone;
    fs::path path;
    Status status;
};

// audit22: one flush's disk work, made on the game's thread and run there or on the worker
struct ProfileCard::Write {
    fs::path root;
    int slot = 1;
    Bytes bytes;               // the .sav as the card holds it (write_sav of its files: the same bytes either way)
    fs::path side;             // saveflow: this session's saves go here instead (empty: profile-N.sav)
    DiskMark disk;             // profile-N.sav as the game last saw it
    int fail_reads = 0;        // (tests)
    std::uint64_t writes = 0;  // the card's writes these bytes hold
    bool ok = false;
    bool changed = false;      // profile-N.sav changed outside the game: the save went to `side` instead
    std::string error;
    DiskMark after;            // profile-N.sav as written
    bool worker = false;       // written on the worker (the log says so)
    std::uint64_t settled = 0; // (the VBlank the worker was given it)
};
struct ProfileCard::Job {
    Write w;
    std::future<void> done;
};

namespace {
std::int64_t unix_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
}  // namespace

ProfileCard::ProfileCard(fs::path root) : root_(std::move(root)), card_(root_), shared_(new Shared) {
    const char* p = env("B3NATIVE_CARD_PERSIST");   // native_play sets 1; proof tools (native_boot ...) leave it off
    persist_ = p && p[0] == '1' && p[1] == 0;
    const char* a = env("B3NATIVE_CARD_ASYNC");   // audit22: native_play sets 1 in a window run
    async_ = a && a[0] == '1' && a[1] == 0;
    const char* t = env("B3NATIVE_CARD_THROWAWAY");   // saveflow: native_play --replay's card
    throwaway_ = t && t[0] == '1' && t[1] == 0;
}

ProfileCard::~ProfileCard() {
    std::string err;   // (flush() waits for a write on the disk first)
    if (!flush(&err)) std::fprintf(stderr, "[save] %s\n", err.c_str());
    if (locked_) release_folder_lock(root_);
    delete shared_;
}

namespace {
std::string upper(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return s;
}
}  // namespace

ProfileCard::DiskMark ProfileCard::mark() const { return mark_of(profile_file(root_, slot_), fail_reads_for_test); }

ProfileCard::DiskMark ProfileCard::mark_of(const fs::path& p, int& fail_reads) {
    for (int attempt = 0; attempt < kMarkTries; ++attempt) {
        if (attempt) std::this_thread::sleep_for(std::chrono::milliseconds(75));
        DiskMark m;
        std::error_code ec;
        const bool regular = fs::is_regular_file(p, ec);
        if (ec && ec != std::errc::no_such_file_or_directory) continue;   // (the file's state itself unknown)
        if (!regular) {
            if (fs::exists(p, ec) || ec) continue;   // there, but not a plain file we can stat: unknown
            return m;                                // gone: known, not there
        }
        m.exists = true;
        m.size = fs::file_size(p, ec);
        if (ec) continue;
        std::ifstream f(p, std::ios::binary);
        Bytes b;
        if (f) b.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        if (fail_reads > 0) {
            --fail_reads;
            b.clear();
        }
        if (!f || b.size() != m.size) continue;   // a failed or short read: never taken for a change
        // FNV-1a 64 (not crc32: a .sav ends with the crc32 of what precedes it, so every .sav's own crc32 is the same value)
        std::uint64_t h = 0xCBF29CE484222325ull;
        for (const std::uint8_t c : b) h = (h ^ c) * 0x100000001B3ull;
        m.hash = h;
        return m;
    }
    DiskMark unknown;
    unknown.known = false;
    return unknown;
}

bool ProfileCard::unchanged(const DiskMark& now) const { return same_mark(disk_, now); }

bool ProfileCard::same_mark(const DiskMark& was, const DiskMark& now) {
    if (now.exists != was.exists) return false;
    return !now.exists || (now.size == was.size && now.hash == was.hash);   // (a touch alone: the same bytes, unchanged)
}

namespace {
fs::path side_path(const fs::path& root, int slot) {   // saveflow: profile-N-unsaved-<stamp>.sav
    return root / ("profile-" + std::to_string(slot) + "-unsaved-" + local_stamp(unix_now()) + ".sav");
}
}  // namespace

void ProfileCard::redirect(const std::string& why, fs::path side) {
    side_ = side.empty() ? side_path(root_, slot_) : std::move(side);
    blocked_ = std::string(kNotSaved) + " - " + why + " - SAVED TO " + upper(b3io::u8string(side_.filename()));
}

bool ProfileCard::attach(int slot, std::string* error) {
    std::string why;
    auto p = load_profile(root_, slot, &why, card_.fixed_file_time());
    if (p) {   // saveflow: a save the game would call corrupt is as unreadable (its "delete it with the console's browser" is a dead end)
        const auto game = game_save(p->dirs);
        if (game && !game_save_intact(*game, &why)) p.reset();
    }
    if (p) {   // xboxsave: a save without its icon files (a converted Xbox save) given the game's own, or the game calls it corrupt
        std::string icon_why;
        if (!complete_game_save_icons(p->dirs, &icon_why)) std::printf("[save] %s: the game may call this save corrupt\n", icon_why.c_str());
    }
    // saveflow: the save folder's lock (two games on one folder warn); nothing is refused for it
    if (persist_ && !throwaway_ && saves_root_ready(root_, false)) {
        std::string holder;
        locked_ = acquire_folder_lock(root_, slot, unix_now(), &holder);
        if (locked_) {   // saves160 (P3): a file whose progress was left aside (a crash, a restore cut short): back first
            std::string note;
            if (const fs::path back = recover_progress(root_, slot, &note); !back.empty())
                std::printf("[save] file %d: its progress brought back from %s%s\n", slot, b3io::u8string(back).c_str(), note.empty() ? "" : (" (" + note + ")").c_str());
        }
        if (!locked_ && !holder.empty()) {
            std::printf("[save] the save folder's lock is held by %s\n", holder.c_str());
            const auto l = read_lock_file(root_);
            if (l && l->slot == kLauncherMoveSlot)   // portable mode (1.3.0): the launcher moves the data folder now
                set_status(false, std::string(kSaveWarning) + " - THE LAUNCHER IS MOVING YOUR DATA - QUIT AND START AGAIN WHEN IT IS DONE");
            else
                set_status(false, std::string(kSaveWarning) + " - ANOTHER GAME ON THIS COMPUTER USES THIS SAVE FOLDER - PLAY ONE AT A TIME");
        }
    }
    if (p && card_.attach_directories(slot, p->dirs, &why)) {
        slot_ = slot;
        source_ = p->source;
        seen_writes_ = flushed_writes_ = card_.writes();
        disk_ = mark();   // saveflow: what a save compares the file on the disk with
        return true;
    }
    // an unreadable file: the game gets an empty card (no "no memory card" pages) and nothing is written over the file
    if (error) *error = why;
    slot_ = slot;
    source_ = ProfileSource::kNone;
    const bool kept_wanted = persist_ && !throwaway_;
    persist_ = false;
    unread_off_ = kept_wanted;   // (R6)
    card_.attach_directories(slot, {});
    seen_writes_ = flushed_writes_ = card_.writes();
    // saveflow: told in the window (a notice, and again at each save the game makes); the file kept aside as well
    const fs::path kept = kept_wanted ? keep_unreadable(root_, slot, unix_now()) : fs::path();
    const std::string name = upper(b3io::u8string(profile_file(root_, slot).filename()));
    blocked_ = std::string(kNotSaved) + " - CAN'T READ " + name + " - PROGRESS WON'T BE SAVED THIS SESSION - THE LAUNCHER'S SAVES PAGE CAN SET IT ASIDE";
    std::printf("[save] profile-%d.sav can't be read (%s): nothing is saved this session; the file is kept%s\n", slot, why.c_str(),
                kept.empty() ? "" : (" (a copy: " + b3io::u8string(kept.filename()) + ")").c_str());
    set_status(false, blocked_);
    return false;
}

bool ProfileCard::flush(std::string* error) {
    finish_job();   // audit22: a write on the disk first
    if (!card_.attached() || card_.writes() == flushed_writes_) return true;
    if (g_flush_observer) g_flush_observer(card_.image().data(), card_.image().size(), card_.writes());   // (the behaviour golden's save item)
    if (!persist_) {
        flushed_writes_ = card_.writes();
        if (!blocked_.empty()) set_status(false, blocked_);   // saveflow: the player told again at each save not written
        return true;
    }
    Write w;
    if (!prepare(w, error)) return false;
    write_out(w);
    return take(w, error);
}

// audit22: the flush's first part, on the game's thread: the card's files read back and the .sav's bytes made
bool ProfileCard::prepare(Write& w, std::string* error) {
    const auto& img = card_.image();
    std::string why;
    auto dirs = read_card_image(img.data(), img.size(), &why);
    if (!dirs) {
        if (error) *error = "the card's filesystem does not read back (" + why + "): profile-" + std::to_string(slot_) + ".sav not written";
        return false;
    }
    w.root = root_;
    w.slot = slot_;
    w.bytes = write_sav(*dirs);
    w.side = side_;
    w.disk = disk_;
    w.fail_reads = fail_reads_for_test;
    w.writes = card_.writes();
    return true;
}

// audit22: the disk work (any thread; touches nothing of the card's)
void ProfileCard::write_out(Write& w) {
    // saveflow: profile-N.sav changed on the disk since the game loaded (or last wrote) it: never written over
    // Only a whole read whose content differs is a change: a file that cannot be read now (held by a scanner or a sync
    // client) fails this save into tick's retry (SAVE FAILED, retried every 10 s); a baseline that could not be read at
    // attach compares nothing (the save is written as before saveflow)
    if (w.side.empty()) {
        const DiskMark now = mark_of(profile_file(w.root, w.slot), w.fail_reads);
        if (!now.known) {
            w.error = "profile-" + std::to_string(w.slot) + ".sav could not be read to check it (another program may hold it)";
            return;
        }
        if (w.disk.known && !same_mark(w.disk, now)) {
            w.changed = true;
            w.side = side_path(w.root, w.slot);
        }
    }
    if (!w.side.empty()) {
        w.ok = b3io::replace_file(w.side, std::string_view(reinterpret_cast<const char*>(w.bytes.data()), w.bytes.size()), &w.error);
        return;
    }
    if (!store_profile_bytes(w.root, w.slot, w.bytes, &w.error)) return;
    w.after = mark_of(profile_file(w.root, w.slot), w.fail_reads);
    w.ok = true;
}

// audit22: the result, on the game's thread
bool ProfileCard::take(Write& w, std::string* error) {
    fail_reads_for_test = w.fail_reads;
    if (w.changed) {
        redirect("PROFILE-" + std::to_string(slot_) + ".SAV CHANGED OUTSIDE THE GAME", w.side);
        std::printf("[save] profile-%d.sav changed on the disk since the game loaded it: not overwritten\n", slot_);
    }
    if (!w.ok) {
        if (error) *error = w.error;
        return false;
    }
    flushed_writes_ = w.writes;
    if (!side_.empty()) {
        std::printf("[save] profile %d saved to %s (not profile-%d.sav)\n", slot_, b3io::u8string(side_).c_str(), slot_);
        set_status(false, blocked_);
        return true;
    }
    disk_ = w.after;
    if (w.worker) std::printf("[save] profile %d saved to %s (written on a worker; settled at VBlank %llu)\n", slot_, profile_file(root_, slot_).string().c_str(),
                              static_cast<unsigned long long>(w.settled));
    else std::printf("[save] profile %d saved to %s\n", slot_, profile_file(root_, slot_).string().c_str());
    std::fflush(stdout);
    if (!failing_ && !throwaway_) set_status(true, kSaved, false);   // saveflow: the window's "SAVED" bubble (after failures: tick's own)
    return true;
}

void ProfileCard::after_flush(bool ok, const std::string& err, std::uint64_t vblank) {
    if (!ok) {
        std::fprintf(stderr, "[save] %s (retrying; profile-%d.sav and its backups are kept as they were)\n", err.c_str(), slot_);
        retry_at_ = vblank + kRetryVBlanks;
        // the notice: at the first failure, then every kRemindRetries-th (30 s) while they go on
        if (failures_ % kRemindRetries == 0) set_status(false, std::string(kSaveFailed) + " - YOUR LAST SAVE IS KEPT - RETRYING");
        ++failures_;
        failing_ = true;
    } else if (failing_) {
        failing_ = false;
        failures_ = 0;
        set_status(true, "SAVED AGAIN TO PROFILE " + std::to_string(slot_));
    }
}

void ProfileCard::finish_job() {
    if (!job_) return;
    job_->done.wait();
    Job* j = job_;
    job_ = nullptr;
    std::string err;
    const bool ok = take(j->w, &err);
    delete j;
    after_flush(ok, err, now_);
}

void ProfileCard::tick(std::uint64_t vblank) {
    now_ = vblank;
    if (card_.writes() != seen_writes_) {
        seen_writes_ = card_.writes();
        last_change_ = vblank;
    }
    if (job_ && b3port::future_done(job_->done)) finish_job();   // audit22: the worker's write done: its result
    if (!job_ && seen_writes_ != flushed_writes_ && vblank >= last_change_ + kSettleVBlanks && vblank >= retry_at_) {
        if (async_ && persist_ && card_.attached()) {   // audit22: the bytes made here, written on a worker
            Job* j = new Job;
            std::string err;
            if (!prepare(j->w, &err)) {
                delete j;
                after_flush(false, err, vblank);
            } else {
                j->w.worker = true;
                j->w.settled = vblank;
                job_ = j;
                // playerpath (checks: save_check's worker run; native_play clears it unless --strict):
                // B3NATIVE_TEST_SAVE_WORKER_FAIL=<n> fails the worker's first n writes before they touch the disk
                static std::atomic<int> fail_left{[] { const char* e = env("B3NATIVE_TEST_SAVE_WORKER_FAIL"); return e && *e ? std::atoi(e) : 0; }()};
                const bool fail = fail_left.load() > 0 && fail_left.fetch_sub(1) > 0;
                j->done = b3port::async_or_deferred([j, fail] {
                    try {
                        if (fail) throw std::runtime_error("B3NATIVE_TEST_SAVE_WORKER_FAIL");
                        write_out(j->w);
                    } catch (const std::exception& e) {   // (std::bad_alloc ...: a failed save, retried)
                        j->w.ok = false;
                        j->w.error = std::string("the save's write failed: ") + e.what();
                    }
                });
            }
        } else {
            std::string err;
            after_flush(flush(&err), err, vblank);
        }
    }
    Request r;
    fs::path path;
    {
        std::lock_guard<std::mutex> lock(shared_->m);
        r = shared_->request;
        path = shared_->path;
        shared_->request = Request::kNone;
    }
    if (r != Request::kNone) run(r, path);
}

bool ProfileCard::writing() const {
    return persist_ && card_.attached() && card_.writes() != flushed_writes_ &&
           (card_.writes() != seen_writes_ || now_ < last_change_ + kSettleVBlanks);
}

std::string ProfileCard::flush_at_exit(const fs::path& rescue_dir, bool throwaway) {
    struct Release {   // saveflow: the folder's lock given back whatever the end
        ProfileCard* c;
        ~Release() {
            if (c->locked_) release_folder_lock(c->root_);
            c->locked_ = false;
        }
    } release{this};
    if (job_) {   // audit22: a write on the disk first (a quit straight after a save waits for it here)
        std::printf("[save] at exit: waiting for the save on the disk (settled at VBlank %llu)\n", static_cast<unsigned long long>(job_->w.settled));
        std::fflush(stdout);
        finish_job();
    }
    if (!persist_ || !card_.attached() || card_.writes() == flushed_writes_) return {};
    if (throwaway) {   // a replay's card: its folder goes right after; nothing to keep, nothing to tell
        std::printf("[save] at exit: the replay's card%s is not written (a throwaway copy)\n", writing() ? " (still being written)" : "");
        std::fflush(stdout);
        flushed_writes_ = seen_writes_ = card_.writes();
        return {};
    }
    const std::string name = "profile-" + std::to_string(slot_) + ".sav";
    const fs::path p = profile_file(root_, slot_);
    const auto& img = card_.image();
    std::string why;
    const auto dirs = read_card_image(img.data(), img.size(), &why);
    const Bytes bytes = dirs ? write_sav(*dirs) : Bytes();
    const std::string_view view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::string err;
    if (writing()) {   // the game had not finished its save: the last whole one stays
        fs::path side = p;
        side += ".unfinished";
        const bool kept = dirs && saves_root_ready(root_, false, &err) && b3io::replace_file(side, view, &err);
        std::printf("[save] NOT SAVED at exit: the game was still writing the card; %s keeps the last complete save%s\n", name.c_str(),
                    kept ? ("; the unfinished one is " + b3io::u8string(side)).c_str() : "");
        std::fflush(stdout);
        set_status(false, std::string(kSaveFailed) + " - NOT SAVED AT EXIT: THE GAME WAS STILL SAVING - THE LAST COMPLETE SAVE IS KEPT");
        exit_unfinished_ = true;
        return "The game was still saving when it closed. " + name + " keeps your last complete save" +
               (kept ? " (the unfinished one is beside it as " + b3io::u8string(side.filename()) + ")." : ".");
    }
    if (flush(&err)) return {};
    std::printf("[save] NOT SAVED at exit: %s\n", err.c_str());   // (stdout: the run log)
    std::fflush(stdout);
    set_status(false, std::string(kSaveFailed) + " - NOT SAVED AT EXIT");
    fs::path copy;
    if (dirs && !rescue_dir.empty() && rescue_dir != root_) {   // a copy where it can be written (the save folder's failed)
        std::error_code ec;
        fs::create_directories(rescue_dir, ec);
        const fs::path r = rescue_dir / ("profile-" + std::to_string(slot_) + "-" + local_stamp(unix_now()) + ".sav");
        std::string rerr;
        if (b3io::replace_file(r, view, &rerr)) {
            copy = r;
            std::string release;   // langfix (review): where it belongs, beside it (exit_copy_origin)
            {
                const std::lock_guard<std::mutex> lock(g_copy_release_m);
                release = g_copy_release;
            }
            const std::string origin = "# A save the game could not write to its save folder when it closed (the launcher's Saves page offers it)\n"
                                       "save_folder = " + b3io::u8string(root_) + "\ndisc = " + release + "\n";
            std::string oerr;
            if (!b3io::replace_file(origin_file(r), origin, &oerr))
                std::fprintf(stderr, "[save] at exit: the copy's origin not written (it is offered as from an unknown save folder): %s\n", oerr.c_str());
        }
        else std::fprintf(stderr, "[save] at exit: no copy either: %s\n", rerr.c_str());
    }
    if (!copy.empty()) std::printf("[save] at exit: the unsaved save kept in %s\n", b3io::u8string(copy).c_str());
    exit_copy_ = copy;
    return "Your last save could not be written to " + b3io::u8string(p) + " (" + err + ")." +
           (copy.empty() ? std::string(" It is lost.")
                         : " A copy is in " + b3io::u8string(copy) + ": put it in the save folder as " + name + " to keep it.");
}

void ProfileCard::post(Request r, fs::path path) {
    std::lock_guard<std::mutex> lock(shared_->m);
    shared_->request = r;
    shared_->path = std::move(path);
}

ProfileCard::Status ProfileCard::status() const {
    std::lock_guard<std::mutex> lock(shared_->m);
    return shared_->status;
}

void ProfileCard::set_status(bool ok, std::string text, bool log) {
    if (log) {
        std::printf("[save] %s\n", text.c_str());
        std::fflush(stdout);
    }
    std::lock_guard<std::mutex> lock(shared_->m);
    ++shared_->status.serial;
    shared_->status.ok = ok;
    shared_->status.text = std::move(text);
}

void ProfileCard::run(Request r, const fs::path& path) {
    std::string err;
    if (r == Request::kExport) {
        // the card as it is now (a save not yet settled included)
        const auto& img = card_.image();
        auto dirs = card_.attached() ? read_card_image(img.data(), img.size(), &err) : std::nullopt;
        if (!dirs) return set_status(false, "EXPORT FAILED: " + (err.empty() ? std::string("no card") : err));
        auto game = game_save(*dirs, &err);
        if (!game) return set_status(false, "EXPORT FAILED: NO PROFILE SAVED YET");
        if (!write_sav_file(path, *game, &err)) return set_status(false, "EXPORT FAILED: " + err);
        return set_status(true, "EXPORTED TO " + path.string());
    }
    if (r == Request::kImport) {
        finish_job();   // audit22: the game's last save on the disk before the import replaces it
        std::string release;   // saveconv: a European / Japanese save, renamed
        fs::path aside;        // saves160 (L2): the old save's progress put aside (said in one line)
        if (!import_profile(root_, slot_, path, unix_now(), &err, &release, &aside)) return set_status(false, "IMPORT FAILED: " + err);
        freeze_progress(slot_);   // (saves160: this session's races are the old profile's: none written for this file until the restart)
        // the game holds the old profile until it loads again: its later saves would overwrite the import. saveflow:
        // they go beside it (profile-N-unsaved-<stamp>.sav), and each says so
        redirect("A SAVE WAS IMPORTED: RESTART THE GAME TO PLAY IT");
        // R6: a session that began with an unreadable file saved nothing; its later saves now go to the side file the
        // notice names (never to profile-N.sav: side_ is set), instead of being announced there and not written
        if (unread_off_) {
            persist_ = true;
            unread_off_ = false;
        }
        flushed_writes_ = card_.writes();
        // (langfix: each sentence one of the tables' keys, the serial put in: the page shows it in the LANGUAGE)
        const GameRelease* rel = game_release(release);
        std::string first = "IMPORTED.";
        if (rel && release != kGameSaveDirectory) {
            const std::string shown = release_shown(release), w = rel->what;
            first = w == "A Japanese save"            ? b3settings::fill("IMPORTED A JAPANESE SAVE ({}).", {shown})
                    : w == "An Xbox or Takedawn save" ? std::string("IMPORTED AN XBOX OR TAKEDAWN SAVE.")
                                                      : b3settings::fill("IMPORTED A EUROPEAN SAVE ({}).", {shown});
        }
        std::string text = first + " QUIT AND START THE GAME AGAIN TO PLAY IT.";
        if (!aside.empty()) text += " THE OLD SAVE'S RECORDS AND ACHIEVEMENTS WERE PUT ASIDE.";
        return set_status(true, text);
    }
}

}  // namespace b3native::save
