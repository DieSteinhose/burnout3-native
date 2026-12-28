// card_service.h -- batch B (B1): the host save service.
// The game's memory device (CMemoryDevicePS2, GTMemoryDevicePS2_MC2) asks libmc2 for file operations -- card info,
// create, read, write, a directory listing, search a file, format -- and polls sceMc2Sync2 for each one's end. Here
// those requests are answered at once on the profile's card (save_store.h ProfileCard / save_card.h SaveCard: its
// directories, decoded from and written back as its image), and the next poll reports the request done with libmc2's
// own result, so the retail device and everything above it (both card FSMs, the flows, the pages and their boxes) run
// unchanged, the device mapping the results to its statuses as it always has. libmc2's worker and every card command
// of libdbc are no longer used.
//   - the card is there from the first request (no insertion VBlank); its first card information is libmc2's "new
//     card" (0x81019003), as a card that has just been inserted;
//   - the game's own save file (BASLUS-21050/BASLUS-21050) written: the profile's .sav is written at once (ProfileCard::
//     flush: atomic, its backups, the folder lock, the side file -- as at any flush), the game waiting at that request
//     (one log line with the wait), and a failure reaches the game as libmc2's error (a full disk: no space, kind 11;
//     anything else: an I/O error, kind 13) -- its own "save failed" pages. Other writes (the icons) go to the .sav
//     with it, or at ProfileCard's settle as before.
//   - B3NATIVE_CARD_DEVICE=1: not installed (the old path: libmc2 over the card's pages -- the exact timing reference,
//     and the path a replay recorded before this service plays on: native_play decides).
//   - TEST ONLY: B3NATIVE_TEST_SAVE_DELAY_MS=<ms> waits that long before each .sav write (a slow disk);
//     B3NATIVE_TEST_SAVE_FAIL=nospace|io: each save's .sav write fails so (nothing written: the game's own pages shown).
#ifndef B3NATIVE_CARD_SERVICE_H
#define B3NATIVE_CARD_SERVICE_H

#include "card_fs.h"
#include "hook_table.h"
#include "platform.h"
#include "platform_sif.h"
#include "save_formats.h"
#include "save_store.h"

#include "b3host/call.h"
#include "b3host/host.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace b3native {

class CardService {
public:
    // libmc2's asynchronous requests and its poll (retail; sce_libmc2.cpp)
    static constexpr b3host::gaddr kFormat = 0x00241F98u, kGetInfo = 0x00242098u, kSearch = 0x00242128u, kRead = 0x00242268u,
                                   kWrite = 0x00242348u, kCreateFile = 0x00242428u, kGetDir = 0x00242598u, kMkDir = 0x00242688u,
                                   kSync2 = 0x00242D60u, kPoll = 0x00242E00u, kWait = 0x00242E28u;
    // (the device polls through func_00242E00 / waits through sceMc2Sync, which call sceMc2Sync2 inside libmc2's own unit:
    // those two entries are answered, and sceMc2Sync2 for any other caller)
    // libmc2's command numbers, as its poll reports them
    static constexpr int kCmdInfo = 2, kCmdFormat = 3, kCmdRead = 5, kCmdWrite = 6, kCmdCreateFile = 7, kCmdGetDir = 0xA,
                         kCmdMkDir = 0xB, kCmdSearch = 0xE;
    static constexpr int kBusy = static_cast<int>(0x81010010u);   // a request still not collected (mc2_begin)

    // false: off (B3NATIVE_CARD_DEVICE=1) or the rows not native
    bool install(HookTable& hooks) {
        if (const char* e = std::getenv("B3NATIVE_CARD_DEVICE"); e && e[0] == '1' && !e[1]) return false;
        for (const b3host::gaddr at : {kFormat, kGetInfo, kSearch, kRead, kWrite, kCreateFile, kGetDir, kMkDir, kSync2, kPoll, kWait})
            if (!hooks.has_row(at)) { std::fprintf(stderr, "card_service: %08X has no native entry: the card's old path\n", at); return false; }
        if (const char* e = std::getenv("B3NATIVE_TEST_SAVE_DELAY_MS"); e && *e) delay_ms_ = std::atoi(e);
        if (const char* e = std::getenv("B3NATIVE_TEST_SAVE_FAIL"); e && *e)
            fail_for_test_ = std::string(e) == "nospace" ? save::mc::kNoSpace : save::mc::kIo;
        std::string error;
        if (!hooks.install("port:card_service", {{kFormat, HookLayer::kPort, &on_format, &next_[0]},
                                                 {kGetInfo, HookLayer::kPort, &on_get_info, &next_[1]},
                                                 {kSearch, HookLayer::kPort, &on_search, &next_[2]},
                                                 {kRead, HookLayer::kPort, &on_read, &next_[3]},
                                                 {kWrite, HookLayer::kPort, &on_write, &next_[4]},
                                                 {kCreateFile, HookLayer::kPort, &on_create_file, &next_[5]},
                                                 {kGetDir, HookLayer::kPort, &on_get_dir, &next_[6]},
                                                 {kMkDir, HookLayer::kPort, &on_mkdir, &next_[7]},
                                                 {kSync2, HookLayer::kPort, &on_sync2, &next_[8]},
                                                 {kPoll, HookLayer::kPort, &on_poll, &next_[9]},
                                                 {kWait, HookLayer::kPort, &on_poll, &next_[10]}}, &error)) {
            std::fprintf(stderr, "card_service: %s: the card's old path\n", error.c_str());
            return false;
        }
        instance() = this;
        std::printf("card_service: the card answered by the host save service (B3NATIVE_CARD_DEVICE=1: libmc2 over the card's pages)%s\n",
                    delay_ms_ > 0 ? (" -- TEST ONLY: each save's write waits " + std::to_string(delay_ms_) + " ms first").c_str() : "");
        return true;
    }
    ~CardService() { if (instance() == this) instance() = nullptr; }
    // (tests: tests/test_card_service.cpp) the service without a hook table: answer(fn, ...) as the hook at fn would
    void bind() { instance() = this; }
    void set_delay_for_test(int ms) { delay_ms_ = ms; }   // (B3NATIVE_TEST_SAVE_DELAY_MS's wait)
    std::uint64_t (*free_bytes_for_test)(const std::filesystem::path&) = nullptr;   // the disk's free bytes (a full disk)
    // A save's wait (the game thread held while the .sav is written): long_wait(true) before it, long_wait(false) after --
    // native_play marks it as the sound's quiet span (as FAST LOADING's): a slow disk's wait past the sound's cushion
    // (60 ms) then fades out and in on purpose instead of counting as the game late. The flag only names a starve that
    // begins inside it (audio_queue.h: a starve is classed when it begins, before the cushion is quite empty, so the
    // whole wait is marked, not its part past a threshold); a normal save (10-15 ms) starves nothing: nothing changes.
    void (*long_wait)(bool on) = nullptr;
    static constexpr int kLongWaitMs = 40;   // (the log names a wait past this one: a slow disk)
    static bool answer(b3host::gaddr fn, const b3host::CallArgs& a, b3host::CallResult& r) {
        switch (fn) {
        case kFormat: on_format(a, r); return true;
        case kGetInfo: on_get_info(a, r); return true;
        case kSearch: on_search(a, r); return true;
        case kRead: on_read(a, r); return true;
        case kWrite: on_write(a, r); return true;
        case kCreateFile: on_create_file(a, r); return true;
        case kGetDir: on_get_dir(a, r); return true;
        case kMkDir: on_mkdir(a, r); return true;
        case kSync2: on_sync2(a, r); return true;
        case kPoll: case kWait: on_poll(a, r); return true;
        default: return false;
        }
    }
    static bool active() { return instance() != nullptr; }
    std::uint64_t saves() const { return saves_; }

    // The entry times of a directory record (libmc2's 8 bytes: 0, second, minute, hour, day, month, year u16)
    static void put_time(b3host::gaddr at, const save::CardTimestamp& t) {
        b3host::store<std::uint8_t>(at, 0);
        b3host::store<std::uint8_t>(at + 1, t.second);
        b3host::store<std::uint8_t>(at + 2, t.minute);
        b3host::store<std::uint8_t>(at + 3, t.hour);
        b3host::store<std::uint8_t>(at + 4, t.day);
        b3host::store<std::uint8_t>(at + 5, t.month);
        b3host::store<std::uint16_t>(at + 6, t.year);
    }
    // libmc2's 0x38-byte entry record (directory listing; search file the same layout): +0 created, +8 modified,
    // +0x10 size, +0x14 attribute, +0x18 the name (32 bytes)
    static void put_entry(b3host::gaddr at, const save::McEntry& e) {
        put_time(at, e.created);
        put_time(at + 8, e.modified);
        b3host::store<std::uint32_t>(at + 0x10, e.size);
        b3host::store<std::uint16_t>(at + 0x14, e.attr);
        for (std::uint32_t k = 0; k < 32; ++k)
            b3host::store<std::uint8_t>(at + 0x18 + k, k < e.name.size() ? static_cast<std::uint8_t>(e.name[k]) : 0);
    }

private:
    static CardService*& instance() { static CardService* p = nullptr; return p; }
    static std::uint32_t u32(const b3host::CallArgs& a, int i) { return a.gpr[i].w[0]; }
    static std::string guest_name(b3host::gaddr at) {
        std::string s;
        for (std::uint32_t k = 0; at && k < 0x80; ++k) {
            const char c = static_cast<char>(b3host::load<std::uint8_t>(at + k));
            if (!c) break;
            s += c;
        }
        return s;
    }
    static void ret(b3host::CallResult& r, int v) {
        r = b3host::CallResult{};
        r.v0.w[0] = static_cast<std::uint32_t>(v);
        r.v0.w[1] = v < 0 ? 0xFFFFFFFFu : 0u;
    }

    // A request: refused while the last one is not collected (libmc2's slot); else done now, its result kept for the poll
    template <class F>
    static void request(b3host::CallResult& r, int cmd, F&& op) {
        CardService* s = instance();
        if (s->pending_) { ret(r, kBusy); return; }
        s->cmd_ = cmd;
        s->result_ = op(*s);
        s->pending_ = true;
        ret(r, 0);
    }
    save::ProfileCard* profile() const { return platform::sif::save_profile_card(); }
    save::CardTimestamp now() const {
        save::SaveCard& c = profile()->device();
        return save::card_time_of(c.clock_fixed() ? c.clock_bcd() : save::rtc_now(platform::vblank_count()));
    }
    // the card's directories (decoded from its image), or false with no card
    bool dirs(std::vector<save::CardSaveDirectory>& out) const {
        save::ProfileCard* p = profile();
        if (!p || !p->device().attached()) return false;
        auto d = save::read_card_image(p->device().image().data(), p->device().image().size());
        if (!d) return false;
        out = std::move(*d);
        return true;
    }
    void commit(const std::vector<save::CardSaveDirectory>& d) {
        std::string why;
        auto img = save::build_card_image(d, &why);
        if (!img.empty()) profile()->device().replace_image(std::move(img));
        else std::fprintf(stderr, "card_service: the card's contents do not fit an image (%s)\n", why.c_str());
    }
    std::uint32_t free_kb() const { return save::card_free_kb(profile()->device().image()); }

    // playerpath: since when (steady clock, ns) the game has been waiting in a .sav write; 0 none (save_status' SAVING...)
    static std::atomic<std::int64_t>& writing_since_ns() { static std::atomic<std::int64_t> s{0}; return s; }
    // The game's save file written: the .sav now, the game waiting; libmc2's error for a failure
    int write_through(const std::string& path) {
        std::string d, f;
        if (!save::CardFs::split(path, d, f) || f != d) return save::mc::kOk;   // (not the game's own file: written with it)
        const auto t0 = std::chrono::steady_clock::now();
        writing_since_ns().store(std::chrono::duration_cast<std::chrono::nanoseconds>(t0.time_since_epoch()).count(), std::memory_order_relaxed);
        struct Done { ~Done() { writing_since_ns().store(0, std::memory_order_relaxed); } } done;   // (any way out)
        if (long_wait) long_wait(true);
        if (delay_ms_ > 0) std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms_));   // TEST ONLY
        std::string err;
        const bool ok = fail_for_test_ ? (err = "B3NATIVE_TEST_SAVE_FAIL", false) : profile()->flush(&err);
        if (long_wait) long_wait(false);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const bool quiet = long_wait && ms > kLongWaitMs;
        ++saves_;
        std::printf("card_service: VBlank %llu: the save's .sav written in %.1f ms (the game waited)%s%s%s\n",
                    static_cast<unsigned long long>(platform::vblank_count()), ms, quiet ? "; a long wait: the sound's quiet span" : "",
                    ok ? "" : ": FAILED -- ", ok ? "" : err.c_str());
        std::fflush(stdout);
        if (ok) return save::mc::kOk;
        if (fail_for_test_) return fail_for_test_;
        // a full disk: libmc2's "no space" (the game's own card-full page); anything else (a read-only or locked folder,
        // a write error): an I/O error (its "save failed" page). ProfileCard keeps its retry and its notice as before.
        std::uint64_t avail = ~0ull;
        if (free_bytes_for_test) avail = free_bytes_for_test(profile()->root());
        else {
            std::error_code ec;
            const auto sp = std::filesystem::space(profile()->root(), ec);
            if (!ec) avail = sp.available;
        }
        return avail < kFullDiskBytes ? save::mc::kNoSpace : save::mc::kIo;
    }

    static void on_get_info(const b3host::CallArgs& a, b3host::CallResult& r) {
        request(r, kCmdInfo, [&](CardService& s) {
            save::ProfileCard* p = s.profile();
            if (!p || !p->device().attached()) return save::mc::kNoCard;
            const bool fresh = p->device().probe() == save::SaveCard::kProbeNewCard;
            if (const b3host::gaddr info = u32(a, 1)) {   // { type 2 (a PS2 card), formatted, free clusters }
                b3host::store<std::uint32_t>(info, 2);
                b3host::store<std::uint32_t>(info + 4, 1);
                b3host::store<std::uint32_t>(info + 8, s.free_kb());
            }
            return fresh ? save::mc::kNewCard : save::mc::kOk;
        });
    }
    static void on_format(const b3host::CallArgs&, b3host::CallResult& r) {
        request(r, kCmdFormat, [&](CardService& s) {
            if (!s.profile() || !s.profile()->device().attached()) return save::mc::kNoCard;
            s.commit({});
            return save::mc::kOk;
        });
    }
    static void create(const b3host::CallArgs& a, b3host::CallResult& r, int cmd, std::uint16_t mode) {
        const std::string name = guest_name(u32(a, 1));
        request(r, cmd, [&](CardService& s) {
            std::vector<save::CardSaveDirectory> d;
            if (!s.dirs(d)) return save::mc::kNoCard;
            save::CardFs fs(d, s.now());
            const int res = fs.create(name, mode, s.free_kb());
            if (res == save::mc::kOk) s.commit(d);
            return res;
        });
    }
    static void on_create_file(const b3host::CallArgs& a, b3host::CallResult& r) { create(a, r, kCmdCreateFile, save::mc::kCreateFile); }
    static void on_mkdir(const b3host::CallArgs& a, b3host::CallResult& r) { create(a, r, kCmdMkDir, save::mc::kCreateDir); }
    static void on_read(const b3host::CallArgs& a, b3host::CallResult& r) {
        const std::string name = guest_name(u32(a, 1));
        const b3host::gaddr buf = u32(a, 2);
        const std::uint32_t offset = u32(a, 3), size = u32(a, 4 /* t0 */);
        request(r, kCmdRead, [&](CardService& s) {
            std::vector<save::CardSaveDirectory> d;
            if (!s.dirs(d)) return save::mc::kNoCard;
            save::CardFs fs(d, s.now());
            std::vector<std::uint8_t> bytes;
            const int n = fs.read(name, offset, size, bytes);
            if (n > 0 && buf) b3host::copy_to_guest(buf, bytes.data(), bytes.size());
            return n;
        });
    }
    static void on_write(const b3host::CallArgs& a, b3host::CallResult& r) {
        const std::string name = guest_name(u32(a, 1));
        const b3host::gaddr buf = u32(a, 2);
        const std::uint32_t offset = u32(a, 3), size = u32(a, 4 /* t0 */);
        request(r, kCmdWrite, [&](CardService& s) {
            std::vector<save::CardSaveDirectory> d;
            if (!s.dirs(d)) return save::mc::kNoCard;
            save::CardFs fs(d, s.now());
            std::vector<std::uint8_t> bytes(size);
            if (size && buf) b3host::copy_from_guest(bytes.data(), buf, size);
            const int n = fs.write(name, offset, bytes.data(), size, s.free_kb());
            if (n < 0) return n;
            s.commit(d);
            const int w = s.write_through(name);
            return w == save::mc::kOk ? n : w;
        });
    }
    static void on_search(const b3host::CallArgs& a, b3host::CallResult& r) {
        const std::string name = guest_name(u32(a, 1));
        const b3host::gaddr out = u32(a, 2);
        request(r, kCmdSearch, [&](CardService& s) {
            std::vector<save::CardSaveDirectory> d;
            if (!s.dirs(d)) return save::mc::kNoCard;
            save::CardFs fs(d, s.now());
            save::McEntry e;
            const int res = fs.search(name, &e);
            if (res == save::mc::kOk && out) put_entry(out, e);
            return res;
        });
    }
    static void on_get_dir(const b3host::CallArgs& a, b3host::CallResult& r) {
        const std::string name = guest_name(u32(a, 1));
        const std::uint32_t first = u32(a, 2);
        const int max = static_cast<int>(u32(a, 3));
        const b3host::gaddr out = u32(a, 4 /* t0 */), count_at = u32(a, 5 /* t1 */);
        request(r, kCmdGetDir, [&](CardService& s) {
            std::vector<save::CardSaveDirectory> d;
            if (!s.dirs(d)) return save::mc::kNoCard;
            save::CardFs fs(d, s.now());
            std::vector<save::McEntry> list;
            std::uint32_t n = 0;
            const int res = fs.get_dir(name, first, max, out ? &list : nullptr, &n);
            if (res == save::mc::kOk) {
                for (std::size_t k = 0; k < list.size(); ++k) put_entry(out + static_cast<b3host::gaddr>(0x38 * k), list[k]);
                if (count_at) b3host::store<std::uint32_t>(count_at, n);
            }
            return res;
        });
    }
    // libmc2's poll / wait (sceMc2Sync2(nowait, &cmd, &result)): -1 nothing asked; else the request's command and
    // result, the slot cleared, 1 (every request is done when it is asked)
    static void collect(b3host::gaddr cmd_at, b3host::gaddr result_at, b3host::CallResult& r) {
        CardService* s = instance();
        if (!s->pending_) { ret(r, -1); return; }
        if (cmd_at) b3host::store<std::uint32_t>(cmd_at, static_cast<std::uint32_t>(s->cmd_));
        if (result_at) b3host::store<std::uint32_t>(result_at, static_cast<std::uint32_t>(s->result_));
        s->pending_ = false;
        ret(r, 1);
    }
    static void on_sync2(const b3host::CallArgs& a, b3host::CallResult& r) { collect(u32(a, 1), u32(a, 2), r); }
    // func_00242E00(&cmd, &result) (poll) / sceMc2Sync(&cmd, &result) (wait): the same, one argument earlier
    static void on_poll(const b3host::CallArgs& a, b3host::CallResult& r) { collect(u32(a, 0), u32(a, 1), r); }

    void (*next_[11])(const b3host::CallArgs&, b3host::CallResult&) = {};   // (the rows below: never called)
    bool pending_ = false;
    int cmd_ = 0, result_ = 0;
    int delay_ms_ = 0;
    int fail_for_test_ = 0;
    static constexpr std::uint64_t kFullDiskBytes = 1u << 20;   // less free than this after a failed write: the disk is full
    std::uint64_t saves_ = 0;
};

}  // namespace b3native

#endif
