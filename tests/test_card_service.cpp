// Batch B (B1): the host save service (tools/native/card_service.h) and its file system (src/native/card_fs.h).
// card_fs: libmc2's file operations on the card's directories, with libmc2's results.
// card_service_*: the retail memory device (CMemoryDevicePS2, the ELF's own instruction words run by tests/r5900_mini.h)
// over the service, libmc2's entries answered by it as native_play's hooks do: a load, an autosave (the .sav written
// at the payload's write), a profile made on an empty card, and the failures a PC has (a missing file, a write that
// fails, a full disk) reaching the device as the statuses its flows turn into the game's own pages. Skips the device
// tests without the retail ELF (B3_RETAIL_ELF).
#include "b3host/call.h"
#include "mini_backend.h"
#include "test.h"

#include "../tools/native/card_service.h"
#include "card_fs.h"
#include "save_card.h"
#include "save_formats.h"
#include "save_store.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace b3native::save;
using b3native::CardService;

// card_service.h's two links to the platform: the card in the slot and the VBlank (no VBlanks here)
namespace b3native::platform {
std::uint64_t vblank_count() { return 0; }
}  // namespace b3native::platform
namespace {
ProfileCard* g_card = nullptr;
}
namespace b3native::platform::sif {
save::ProfileCard* save_profile_card() { return g_card; }
}  // namespace b3native::platform::sif

namespace {

constexpr std::uint32_t kGp = 0x004E8670u;   // retail's $gp
constexpr std::uint32_t kSp = 0x01F00000u;
constexpr std::uint32_t kDev = 0x00F00000u;    // the device object (CMemoryDevicePS2, 0xE0 bytes)
constexpr std::uint32_t kName = 0x00F00200u;   // a file name
constexpr std::uint32_t kOut = 0x00F00300u;    // Sync's out
constexpr std::uint32_t kBuf = 0x00F10000u;    // read / write data

// CMemoryDevicePS2's entries (retail)
constexpr std::uint32_t kOpenFile = 0x0030A5E0u, kCloseFile = 0x0030A580u, kRead = 0x0030A4D0u, kWrite = 0x0030A420u,
                        kMkDir = 0x0030A310u, kGetFileSize = 0x0030A7D0u, kGetFreeSpace = 0x0030A7B0u, kSync = 0x0030A130u,
                        kKind = 0x0030A8C0u;
constexpr const char* kSave = "BASLUS-21050/BASLUS-21050";

std::vector<std::uint8_t> pattern(std::size_t n, unsigned seed) {
    std::vector<std::uint8_t> v(n);
    for (std::size_t i = 0; i < n; ++i) v[i] = static_cast<std::uint8_t>((i * 131u + seed * 17u) >> 3);
    return v;
}
// A game save the profile accepts (save_formats.cpp game_save_intact: 61,772 bytes, version 0x10, its checksum)
std::vector<std::uint8_t> payload(unsigned seed) {
    auto v = pattern(61772, seed);
    auto put = [&v](std::size_t o, std::uint32_t x) { for (int k = 0; k < 4; ++k) v[o + k] = static_cast<std::uint8_t>(x >> (8 * k)); };
    put(0, 0x10);
    std::uint32_t sum = 0;
    for (std::size_t o = 0; o < 0xF148; o += 4) sum += std::uint32_t(v[o]) | std::uint32_t(v[o + 1]) << 8 | std::uint32_t(v[o + 2]) << 16 | std::uint32_t(v[o + 3]) << 24;
    put(0xF148, sum);
    return v;
}
// The game's save directory as a profile holds it (icon.sys 964, the icon 15,234, the payload 61,772 bytes)
CardSaveDirectory game_dir(unsigned seed) {
    CardSaveDirectory d;
    d.name = "BASLUS-21050";
    d.files.push_back({"icon.sys", pattern(964, seed), {}, {}, kModeFile});
    d.files.push_back({"b3.ico", pattern(15234, seed + 1), {}, {}, kModeFile});
    d.files.push_back({"BASLUS-21050", payload(seed + 2), {}, {}, kModeFile});
    return d;
}

struct Rig {
    mini::R5900 cpu;
    mini::MiniBackend be{cpu, kSp};
    std::optional<b3host::BackendScope> scope;   // (bound after the ELF's load: its RAM is the window)
    CardService svc;
    fs::path root;
    std::unique_ptr<ProfileCard> card;
    bool ok = false;

    // a saves folder with profile-1.sav holding `dirs` (none: no .sav, a new player)
    Rig(const char* tag, const std::vector<CardSaveDirectory>* dirs) {
#ifdef B3_RETAIL_ELF
        ok = cpu.load_elf(B3_RETAIL_ELF);
#endif
        if (!ok) return;   // (no retail ELF: the mini has no RAM; every case skips)
        cpu.set_gpr64(28, kGp);
        scope.emplace(be);
        root = fs::temp_directory_path() / (std::string("b3_card_service_") + tag + "_" + std::to_string(::getpid()));
        fs::remove_all(root);
        fs::create_directories(root);
        if (dirs) write_sav_file(profile_file(root, 1), *dirs);
        setenv("B3NATIVE_CARD_PERSIST", "1", 1);
        card = std::make_unique<ProfileCard>(root);
        unsetenv("B3NATIVE_CARD_PERSIST");
        card->attach(1);
        g_card = card.get();
        svc.bind();
        for (const std::uint32_t fn : {CardService::kFormat, CardService::kGetInfo, CardService::kSearch, CardService::kRead,
                                       CardService::kWrite, CardService::kCreateFile, CardService::kGetDir, CardService::kMkDir,
                                       CardService::kSync2, CardService::kPoll, CardService::kWait})
            cpu.hooks[fn] = [this, fn](mini::R5900& m) {
                b3host::CallArgs a;
                for (unsigned i = 0; i < 8; ++i) a.gpr[i] = m.gpr128(4 + i);
                a.n_gpr = 8;
                a.sp = static_cast<std::uint32_t>(m.gpr_lo(29));
                b3host::CallResult r;
                CardService::answer(fn, a, r);
                m.set_gpr128(2, r.v0);
            };
        // the device as Init leaves it: socket 0, nothing open, idle
        for (std::uint32_t k = 0; k < 0xE0; k += 4) cpu.poke32(kDev + k, 0);
        cpu.poke32(kDev + 0x50, 14);
        cpu.poke32(kDev + 0x58, 13);
        cpu.poke32(kDev + 0xD4, 1);
        cpu.poke32(kDev + 0xD8, 0xFFFFFFFFu);
    }
    ~Rig() {
        g_card = nullptr;
        card.reset();
        std::error_code ec;
        fs::permissions(root, fs::perms::owner_all, fs::perm_options::add, ec);
        fs::remove_all(root, ec);
    }
    std::uint32_t call(std::uint32_t entry, std::initializer_list<std::uint32_t> args) {
        unsigned i = 4;
        for (std::uint32_t a : args) cpu.set_gpr64(i++, static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int32_t>(a))));
        cpu.set_gpr64(29, kSp);
        cpu.run_nested(entry);
        return static_cast<std::uint32_t>(cpu.gpr_lo(2));
    }
    void name(const std::string& s) {
        for (std::size_t i = 0; i <= s.size(); ++i) cpu.ram()[kName + i] = i < s.size() ? static_cast<std::uint8_t>(s[i]) : 0;
    }
    // the device's polls until the op is over (the game polls each other VBlank): its status (0 done, 13 failed)
    std::uint32_t sync() {
        std::uint32_t st = 1;
        for (int n = 0; n < 8 && st == 1; ++n) st = call(kSync, {kDev, 0, kOut});
        return st;
    }
    std::uint32_t kind() { return call(kKind, {kDev}); }
    std::uint32_t out() { return cpu.peek32(kOut); }
    // the boot's card check: the first answer a new card (failure, kind 2), then fine
    bool boot() {
        const std::uint32_t a = sync(), ka = kind(), b = sync();
        return a == 13 && ka == 2 && b == 0;
    }
    void put(const std::vector<std::uint8_t>& v) { std::memcpy(cpu.ram().data() + kBuf, v.data(), v.size()); }
    std::vector<std::uint8_t> get(std::size_t n) { return {cpu.ram().data() + kBuf, cpu.ram().data() + kBuf + n}; }
    std::optional<Directories> on_disk() { return read_sav_file(profile_file(root, 1)); }
};

const CardFile* find_file(const Directories& d, const std::string& dir, const std::string& file) {
    for (const auto& s : d)
        if (s.name == dir)
            for (const auto& f : s.files)
                if (f.name == file) return &f;
    return nullptr;
}

}  // namespace

TEST(card_fs_ops) {
    std::vector<CardSaveDirectory> dirs;
    CardTimestamp now;
    now.year = 2026;
    now.month = 12;
    now.day = 19;
    CardFs fs(dirs, now);
    CHECK(fs.create("BASLUS-21050", mc::kCreateDir, 8000) == mc::kOk);
    CHECK(fs.create("/BASLUS-21050", mc::kCreateDir, 8000) == mc::kExists);
    CHECK(fs.create("BASLUS-21050/sub", mc::kCreateDir, 8000) == mc::kTooDeep);
    CHECK(fs.create("NOPE/a", mc::kCreateFile, 8000) == mc::kNotFound);
    CHECK(fs.create("BASLUS-21050/icon.sys", mc::kCreateFile, 8000) == mc::kOk);
    CHECK(fs.create("BASLUS-21050/icon.sys", mc::kCreateFile, 8000) == mc::kExists);
    CHECK(fs.create("BASLUS-21050", mc::kCreateDir, 0) == mc::kExists);
    CHECK(fs.create("OTHER", mc::kCreateDir, 0) == mc::kNoSpace);
    const auto data = pattern(3000, 1);
    CHECK(fs.write("BASLUS-21050/icon.sys", 0, data.data(), 3000, 8000) == 3000);
    CHECK(fs.write("BASLUS-21050/icon.sys", 3001, data.data(), 10, 8000) == mc::kBadArg);
    CHECK(fs.write("BASLUS-21050/missing", 0, data.data(), 10, 8000) == mc::kNotFound);
    CHECK(fs.write("BASLUS-21050/icon.sys", 3000, data.data(), 2000, 0) == mc::kNoSpace);   // a third cluster, none free
    CHECK(fs.write("BASLUS-21050/icon.sys", 0, data.data(), 100, 0) == 100);               // inside its clusters: no space needed
    std::vector<std::uint8_t> back;
    CHECK(fs.read("BASLUS-21050/icon.sys", 0, 0, back) == 3000 && back[150] == data[150]);
    CHECK(fs.read("BASLUS-21050/icon.sys", 2990, 100, back) == 10);
    CHECK(fs.read("BASLUS-21050/icon.sys", 3001, 1, back) == mc::kBadArg);
    CHECK(fs.read("BASLUS-21050/none", 0, 1, back) == mc::kNotFound);
    CHECK(fs.read("BASLUS-21050", 0, 1, back) == mc::kNotFound);   // a directory
    McEntry e;
    CHECK(fs.search("BASLUS-21050/icon.sys", &e) == mc::kOk && e.size == 3000 && (e.attr & mc::kWrittenBit) && e.modified.year == 2026);
    CHECK(fs.search("BASLUS-21050", &e) == mc::kOk && (e.attr & mc::kDirBit) && e.size == 3);
    CHECK(fs.search("BASLUS-21050/x", &e) == mc::kNotFound);
    std::vector<McEntry> list;
    std::uint32_t n = 0;
    CHECK(fs.create("BASLUS-21050/BASLUS-21050", mc::kCreateFile, 8000) == mc::kOk);
    CHECK(fs.get_dir("/*", 0, 18, &list, &n) == mc::kOk && n == 1 && list[0].name == "BASLUS-21050");
    list.clear();
    CHECK(fs.get_dir("BASLUS-21050/BASLUS-*", 0, 18, &list, &n) == mc::kOk && n == 1 && list[0].name == "BASLUS-21050");
    CHECK(fs.get_dir("BASLUS-21050/*", 1, 18, nullptr, &n) == mc::kOk && n == 1);
    CHECK(fs.get_dir("NOPE/*", 0, 18, nullptr, &n) == mc::kNotFound);
    CHECK(wild_fit("icon.?ys", "icon.sys") && !wild_fit("icon.s", "icon.sys") && wild_fit("*", ""));
    // the card's free space as the game reads it: 8000 KB empty, 7919 with the game's save (as the old path reports)
    CHECK(card_free_kb(build_card_image({})) == 8000);
    CHECK(card_free_kb(build_card_image({game_dir(1)})) == 7919);
    // the card clock's reply as an entry time
    const CardTimestamp t = card_time_of(ClockBcd{0, 0x59, 0x30, 0x12, 0, 0x07, 0x09, 0x04});
    CHECK(t.year == 2004 && t.month == 9 && t.day == 7 && t.hour == 12 && t.minute == 30 && t.second == 59);
}

// the boot's check, a load (size, open, read) and an autosave (open, write: the .sav written then, the game waiting)
TEST(card_service_load_and_save) {
    const std::vector<CardSaveDirectory> dirs{game_dir(1)};
    Rig r("load", &dirs);
    if (!r.ok) { t::skip("no retail ELF (B3_RETAIL_ELF)"); return; }
    CHECK(r.boot());
    CHECK(r.call(kGetFreeSpace, {kDev}) == 7919u * 1024u);
    r.name(kSave);
    CHECK(r.call(kGetFileSize, {kDev, kName}) == 1 && r.sync() == 0 && r.out() == 61772);
    CHECK(r.call(kOpenFile, {kDev, kName, 1, 0}) == 1 && r.sync() == 0);
    CHECK(r.call(kRead, {kDev, kBuf, 61772, 0}) == 1 && r.sync() == 0 && r.out() == 61772);
    CHECK(r.get(61772) == dirs[0].files[2].content);
    CHECK(r.call(kCloseFile, {kDev}) == 1 && r.sync() == 0);
    // the autosave
    const auto next = payload(9);
    r.put(next);
    CHECK(r.call(kOpenFile, {kDev, kName, 2, 0}) == 1 && r.sync() == 0);
    CHECK(r.svc.saves() == 0);
    CHECK(r.call(kWrite, {kDev, kBuf, 61772, 0}) == 1 && r.sync() == 0 && r.out() == 61772);
    CHECK(r.svc.saves() == 1);
    const auto disk = r.on_disk();
    CHECK(disk && find_file(*disk, "BASLUS-21050", "BASLUS-21050") && find_file(*disk, "BASLUS-21050", "BASLUS-21050")->content == next);
    CHECK(r.call(kCloseFile, {kDev}) == 1 && r.sync() == 0);
    CHECK(!r.card->write_in_flight());
}

// the save's wait marked as the sound's quiet span (on before, off once written): a slow disk's (the test delay) and a
// normal save's alike (the flag only names a starve that begins inside it)
namespace { std::vector<bool> g_quiet_calls; }
TEST(card_service_long_wait) {
    const std::vector<CardSaveDirectory> dirs{game_dir(3)};
    Rig r("wait", &dirs);
    if (!r.ok) { t::skip("no retail ELF (B3_RETAIL_ELF)"); return; }
    r.svc.long_wait = [](bool on) { g_quiet_calls.push_back(on); };
    CHECK(r.boot());
    r.name(kSave);
    r.put(payload(11));
    CHECK(r.call(kOpenFile, {kDev, kName, 2, 0}) == 1 && r.sync() == 0);
    CHECK(r.call(kWrite, {kDev, kBuf, 61772, 0}) == 1 && r.sync() == 0);
    CHECK(r.call(kCloseFile, {kDev}) == 1 && r.sync() == 0);
    CHECK(g_quiet_calls == std::vector<bool>({true, false}));
    g_quiet_calls.clear();
    r.svc.set_delay_for_test(120);
    r.put(payload(12));
    CHECK(r.call(kOpenFile, {kDev, kName, 2, 0}) == 1 && r.sync() == 0);
    CHECK(r.call(kWrite, {kDev, kBuf, 61772, 0}) == 1 && r.sync() == 0);
    CHECK(r.call(kCloseFile, {kDev}) == 1 && r.sync() == 0);
    CHECK(g_quiet_calls == std::vector<bool>({true, false}));
    const auto disk = r.on_disk();
    CHECK(disk && find_file(*disk, "BASLUS-21050", "BASLUS-21050")->content == payload(12));
}

// a new player: the save directory and its three files made on an empty card, the .sav written at the payload only
TEST(card_service_new_profile) {
    Rig r("new", nullptr);
    if (!r.ok) { t::skip("no retail ELF (B3_RETAIL_ELF)"); return; }
    CHECK(r.boot());
    CHECK(r.call(kGetFreeSpace, {kDev}) == 8000u * 1024u);
    r.name(kSave);
    CHECK(r.call(kGetFileSize, {kDev, kName}) == 1 && r.sync() == 13 && r.kind() == 9);   // no save yet: "not found"
    r.name("BASLUS-21050");
    CHECK(r.call(kMkDir, {kDev, kName}) == 1 && r.sync() == 0);
    const CardSaveDirectory want = game_dir(4);
    for (const CardFile& f : want.files) {
        r.name("BASLUS-21050/" + f.name);
        r.put(f.content);
        CHECK(r.call(kOpenFile, {kDev, kName, 6, 0}) == 1 && r.sync() == 0);
        CHECK(r.call(kWrite, {kDev, kBuf, static_cast<std::uint32_t>(f.content.size()), 0}) == 1 && r.sync() == 0);
        CHECK(r.call(kCloseFile, {kDev}) == 1 && r.sync() == 0);
        CHECK(fs::exists(profile_file(r.root, 1)) == (f.name == "BASLUS-21050"));   // the .sav: at the payload
    }
    CHECK(r.svc.saves() == 1);
    const auto disk = r.on_disk();
    CHECK(disk && disk->size() == 1);
    for (const CardFile& f : want.files) CHECK(disk && find_file(*disk, "BASLUS-21050", f.name) && find_file(*disk, "BASLUS-21050", f.name)->content == f.content);
    CHECK(r.sync() == 0);   // an idle poll: the device's card check (its free space read again)
    CHECK(r.call(kGetFreeSpace, {kDev}) == 7919u * 1024u);
    r.name("BASLUS-21050");
    CHECK(r.call(kMkDir, {kDev, kName}) == 1 && r.sync() == 13 && r.kind() == 13);   // exists (the device's "other")
}

// a PC's failures as the device's statuses (its flows' error pages): a missing file "not found" (9); a .sav that cannot
// be written (a read-only folder) "failed" (13); the same on a full disk "no space" (11)
TEST(card_service_failures) {
    const std::vector<CardSaveDirectory> dirs{game_dir(2)};
    Rig r("fail", &dirs);
    if (!r.ok) { t::skip("no retail ELF (B3_RETAIL_ELF)"); return; }
    CHECK(r.boot());
    r.name("BASLUS-21050/missing");
    CHECK(r.call(kGetFileSize, {kDev, kName}) == 1 && r.sync() == 13 && r.kind() == 9);
    CHECK(r.call(kOpenFile, {kDev, kName, 1, 0}) == 1 && r.sync() == 13 && r.kind() == 9);
    r.name("NOPE/file");
    CHECK(r.call(kOpenFile, {kDev, kName, 6, 0}) == 1 && r.sync() == 13 && r.kind() == 13);   // create in no directory (a create's failure: 13)
    if (::geteuid() == 0) { std::printf("  (the read-only folder checks skipped: root writes anyway)\n"); return; }
    r.name(kSave);
    r.put(payload(7));
    fs::permissions(r.root, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
    CHECK(r.call(kOpenFile, {kDev, kName, 2, 0}) == 1 && r.sync() == 0);
    CHECK(r.call(kWrite, {kDev, kBuf, 61772, 0}) == 1 && r.sync() == 13 && r.kind() == 13);
    CHECK(r.call(kCloseFile, {kDev}) == 0);   // (a failure closes the file: the device's own reset)
    r.svc.free_bytes_for_test = [](const fs::path&) -> std::uint64_t { return 4096; };
    CHECK(r.call(kOpenFile, {kDev, kName, 2, 0}) == 1 && r.sync() == 0);
    CHECK(r.call(kWrite, {kDev, kBuf, 61772, 0}) == 1 && r.sync() == 13 && r.kind() == 11);
    CHECK(r.call(kCloseFile, {kDev}) == 0);
    // the folder writable again: the next save goes through (the game's retry) and the file holds it
    fs::permissions(r.root, fs::perms::owner_write, fs::perm_options::add);
    r.svc.free_bytes_for_test = nullptr;
    CHECK(r.call(kOpenFile, {kDev, kName, 2, 0}) == 1 && r.sync() == 0);
    CHECK(r.call(kWrite, {kDev, kBuf, 61772, 0}) == 1 && r.sync() == 0);
    const auto disk = r.on_disk();
    CHECK(disk && find_file(*disk, "BASLUS-21050", "BASLUS-21050")->content == payload(7));
}

TEST_MAIN("test_card_service: batch B (B1) -- the host save service over the retail memory device")
