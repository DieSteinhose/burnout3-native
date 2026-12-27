// records_view.h -- records3 (records / achievements plan, stage 3): the records boards in the game.
//
// - DRIVER DETAILS > RECORDS: the page's table (RACING's tracks, CRASH's junctions, TEAM CRUSH) is filled by
//   func_003A5040(table, the RACING table 0..3) [C: its +0xC8 the kind, +0x10 the track / junction], which takes the
//   entries from CB3Records::GetTrackRecords 0x3D1050 (a track's 0x230 bytes) and 0x3D1000 (a junction's 0x17C). The
//   RECORDS BOARD action (input_bindings.h PortAction::RecordsBoard: F7, Square / X) steps through the boards: your
//   records (the card's), then each board of the card's slot (records_board.h board_list, <saves root>/records/<slot>);
//   the page's table is filled again at once (func_003A5040 with the arguments it last had). While a board is shown, those
//   two calls made by the fill give a copy of the board's track or junction in the records' shadow (guest memory 32 MB
//   up, MORE RIVALS' reservation: b3host::split; no shadow, no boards here) -- only within the fill, so the game's other
//   readers (the race's HUD, the track pages) keep the card's. The board's title (records_board.h board_title) is drawn
//   at the page's top right (gameview_native set_records_board -> the renderer); leaving the page: your records again.
// - The results page after a race kept apart: its RECORD tags (func_004526F0 -> func_00452ED0: the entries' new-record
//   marks of GetTrackRecords(D_004E2EE8) / 0x3D1000(D_004E2EF0)) read the board the race just updated (records_router.h
//   hands it over, marks and all), within func_00452ED0 only; any later records update forgets it.
// Replays: a press is the replay's "records_board" event; a recording without records boards (records_board.h
// boards_on) shows none.
// records4: the game's names for the launcher's RECORDS tab -- <saves root>/records/names.txt (records_board.h
// board_names_text: the 36 tracks, the 100 crash junctions, the 67 race cars, in the disc's language), written once a live
// run's menus are up and only when it differs from the file (a new language); a temporary file renamed over it. Never
// in a replay (its throwaway card). The ids: CB3HardCodedTrackList::GetTrackString(i, 0) = D_004CC610[i] [C 0x3EAB10],
// FindCrashStageName: 1374 + i [C 0x3E94C0], the race cars' D_004CD3C0[i] [C 0x3EAE40]; the text func_00271A00(&D_0051BA44,
// id)'s table, read with loads (no guest call: the golden's traces stay the game's).
#ifndef B3NATIVE_RECORDS_VIEW_H
#define B3NATIVE_RECORDS_VIEW_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "b3host/split_array.h"
#include "hook_table.h"
#include "records_board.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace b3native {

class RecordsView {
public:
    static constexpr b3host::gaddr kPageFill = 0x003A5040u, kTrackRecords = 0x003D1050u, kCrashRecords = 0x003D1000u,
                                   kResultsTag = 0x00452ED0u;
    static constexpr b3host::gaddr kRecords = 0x01EA7810u, kMenuPage = 0x01E90430u;   // (fast_load.h kMenuCurrentPage)
    static constexpr std::uint32_t kTrackBytes = 0x230u, kCrashBytes = 0x17Cu;

    // `dir`: the boards' folder now (<saves root>/records/<slot>; empty: none); `on`: boards in this run (a replay recorded
    // without them: none); `live`: not a replay (records4: the names file)
    bool install(HookTable& hooks, std::function<std::filesystem::path()> dir, bool on, bool live = true) {
        dir_ = std::move(dir);
        on_ = on;
        live_ = live;
        for (const b3host::gaddr a : {kPageFill, kTrackRecords, kCrashRecords, kResultsTag})
            if (!hooks.has_row(a)) {
                std::fprintf(stderr, "records_view: %08X is not native: the boards not shown in the game\n", a);
                return false;
            }
        const std::vector<Hook> set = {{kPageFill, HookLayer::kPort, &page_fill, &page_fill_},
                                       {kTrackRecords, HookLayer::kPort, &track_records, &track_records_},
                                       {kCrashRecords, HookLayer::kPort, &crash_records, &crash_records_},
                                       {kResultsTag, HookLayer::kPort, &results_tag, &results_tag_}};
        std::string error;
        if (!hooks.install("port:records_view", set, &error)) {
            std::fprintf(stderr, "records_view: %s\n", error.c_str());
            return false;
        }
        instance() = this;
        return true;
    }
    // records_router.h: the board a records update just wrote (its tables, marks and all), or none (nullptr: an update
    // without a board)
    void results_board(const std::vector<std::uint8_t>* tables) {
        if (tables) results_ = *tables;
        else results_.clear();
    }
    // The boards of the card's slot (records_board.h board_list)
    std::vector<std::string> boards() const {
        std::vector<std::string> files;
        if (const std::filesystem::path d = dir_ ? dir_() : std::filesystem::path(); !d.empty()) {
            std::error_code ec;
            for (const auto& e : std::filesystem::directory_iterator(d, ec)) files.push_back(e.path().filename().string());
        }
        return board_list(files);
    }
    // A RECORDS BOARD press: the next board, the page's table filled again. False: not on the RECORDS page
    bool press() {
        if (!on_ || !page_table_ || b3host::load<std::uint32_t>(kMenuPage) != page_) return false;
        const std::vector<std::string> names = boards();
        count_ = int(names.size());
        int next = shown_.empty() ? 0 : -1;   // the one after the board shown now (gone: the first)
        for (std::size_t i = 0; i < names.size() && next < 0; ++i)
            if (names[i] == shown_) next = int(i) + 1;
        if (next < 0) next = 0;
        shown_.clear();
        board_.clear();
        for (std::size_t i = std::size_t(next); i < names.size() && shown_.empty(); ++i) {   // (an unreadable one skipped)
            std::ifstream in(dir_() / (names[i] + ".b3rec"), std::ios::binary);
            const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (auto b = board_decode(bytes)) {
                shown_ = names[i];
                board_ = std::move(b->tables);
            }
        }
        if (!shown_.empty() && !b3host::split::ready()) {
            std::printf("records_view: no room for a board in guest memory (MORE RIVALS off): your records only\n");
            shown_.clear();
            board_.clear();
        }
        title_ = shown_.empty() ? std::string() : board_title(full_name(shown_));   // (once a press: full_name reads the disk)
        std::printf("records_view: RECORDS: %s\n", shown_.empty() ? "your records" : ("the board " + shown_).c_str());
        std::fflush(stdout);
        b3host::call_guest<void>(kPageFill, page_table_, page_kind_);   // the table again, from the board now shown
        return true;
    }
    // Each VBlank: the label while the RECORDS page is up (with the boards' count: the prompt bar's "Boards" when any);
    // leaving it: your records again
    void tick(const std::function<void(std::uint8_t, const std::string&, int)>& label) {
        if (live_ && !names_checked_ && b3host::load<std::uint32_t>(kMenuPage) != 0) write_names();
        const bool up = on_ && page_table_ && b3host::load<std::uint32_t>(kMenuPage) == page_;
        if (!up && page_table_) {
            page_table_ = 0;
            shown_.clear();
            title_.clear();
            board_.clear();
        }
        // (no board on the card: nothing drawn, the page as the game's)
        const bool shown = up && count_ > 0;
        if (label) label(shown ? 255 : 0, shown ? (shown_.empty() ? std::string("YOUR RECORDS") : title_) : std::string(), shown ? count_ : 0);
    }
    const std::string& shown() const { return shown_; }

private:
    using Entry = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static RecordsView*& instance() { static RecordsView* p = nullptr; return p; }

    static constexpr b3host::gaddr kTrackStrings = 0x004CC610u, kCarStrings = 0x004CD3C0u, kStrings = 0x0051BA44u;
    static constexpr int kCrashString0 = 1374;
    // The game's text for a string id, UTF-8 ("" none): func_00271A00(&D_0051BA44, id) = func_00271A60(D_0051BA44 +0, id),
    // its +0xC an int[] of the texts' addresses [C B3Strings.cpp] -- read here with loads only (a guest call would show in
    // the golden's traces)
    static std::string text_of(int id) {
        if (id < 0 || id > 0x4000) return {};
        const b3host::gaddr strings = b3host::load<std::uint32_t>(kStrings) & 0x01FFFFFFu;
        const b3host::gaddr table = strings ? b3host::load<std::uint32_t>(strings + 0xCu) & 0x01FFFFFFu : 0;
        const b3host::gaddr t = table ? b3host::load<std::uint32_t>(table + 4u * std::uint32_t(id)) & 0x01FFFFFFu : 0;
        std::u16string u;
        for (std::uint32_t k = 0; t && k < 64; ++k) {
            const char16_t c = char16_t(b3host::load<std::uint16_t>(t + 2u * k));
            if (!c) break;
            u.push_back(c);
        }
        return board_utf8(u);
    }
    void write_names() {
        names_checked_ = true;
        const std::filesystem::path d = dir_ ? dir_() : std::filesystem::path();
        if (d.empty()) return;
        BoardNames n;
        for (int i = 0; i < 36; ++i) n.tracks.push_back(text_of(b3host::load<std::int32_t>(kTrackStrings + 4u * std::uint32_t(i))));
        for (int i = 0; i < 100; ++i) n.crashes.push_back(text_of(kCrashString0 + i));
        for (int i = 0; i < 67; ++i) n.cars.push_back(text_of(b3host::load<std::int32_t>(kCarStrings + 4u * std::uint32_t(i))));
        const std::string text = board_names_text(n);
        const std::filesystem::path file = d.parent_path() / "names.txt";
        {
            std::ifstream in(file, std::ios::binary);
            const std::string old((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (old == text) return;
        }
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        const std::filesystem::path tmp = std::filesystem::path(file).concat(".tmp");
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out << text;
            if (!out) return;
        }
        std::filesystem::rename(tmp, file, ec);
        std::printf("records_view: the game's names for the launcher's RECORDS tab written (%s)%s\n", file.filename().string().c_str(),
                    ec ? " -- not renamed" : "");
        std::fflush(stdout);
    }
    bool live_ = true, names_checked_ = false;

    // The copy of the board's bytes at the card's pointer `p` (`n` bytes) in the shadow, its address; else `p`
    static b3host::gaddr redirect(b3host::gaddr p, std::uint32_t n, const std::vector<std::uint8_t>& tables) {
        if (p < kRecords || p - kRecords + n > kBoardTablesBytes || tables.size() != kBoardTablesBytes || !b3host::split::ready()) return p;
        const b3host::gaddr q = p + b3host::split::kShadow;
        std::memcpy(b3host::host_pointer_checked(q, n), tables.data() + (p - kRecords), n);
        return q;
    }
    const std::vector<std::uint8_t>* source() const {
        if (filling_ && !board_.empty()) return &board_;
        if (tagging_ && !results_.empty()) return &results_;
        return nullptr;
    }
    static void lookup(const b3host::CallArgs& a, b3host::CallResult& r, Entry next, std::uint32_t n) {
        RecordsView* p = instance();
        next(a, r);
        if (const std::vector<std::uint8_t>* t = p->source()) {
            const b3host::gaddr q = redirect(r.v0.w[0] & 0x01FFFFFFu, n, *t);
            if (q != (r.v0.w[0] & 0x01FFFFFFu)) {
                r.v0 = u_long128{};
                r.v0.w[0] = q;
            }
        }
    }
    static void track_records(const b3host::CallArgs& a, b3host::CallResult& r) { lookup(a, r, instance()->track_records_, kTrackBytes); }
    static void crash_records(const b3host::CallArgs& a, b3host::CallResult& r) { lookup(a, r, instance()->crash_records_, kCrashBytes); }
    static void page_fill(const b3host::CallArgs& a, b3host::CallResult& r) {
        RecordsView* p = instance();
        if (!p->page_table_ && p->on_) p->count_ = int(p->boards().size());   // (the page entered: its boards counted)
        p->page_table_ = a.gpr[0].w[0] & 0x01FFFFFFu;
        p->page_kind_ = int(a.gpr[1].w[0]);
        p->page_ = b3host::load<std::uint32_t>(kMenuPage);
        p->filling_ = true;
        p->page_fill_(a, r);
        p->filling_ = false;
    }
    static void results_tag(const b3host::CallArgs& a, b3host::CallResult& r) {
        RecordsView* p = instance();
        p->tagging_ = true;
        p->results_tag_(a, r);
        p->tagging_ = false;
    }

    // readfix (N17 / N18): a board whose name was shortened on disk keeps its full name beside it (records_board.h)
    std::string full_name(const std::string& disk) const { return dir_ ? board_full_name(dir_(), disk) : disk; }
    std::function<std::filesystem::path()> dir_;
    bool on_ = true, filling_ = false, tagging_ = false;
    b3host::gaddr page_table_ = 0;
    int page_kind_ = 0, count_ = 0;
    std::uint32_t page_ = 0;
    std::string shown_;                    // the board shown on the RECORDS page ("" your records)
    std::string title_;                    // (its title, worked out at the press)
    std::vector<std::uint8_t> board_;      // its tables
    std::vector<std::uint8_t> results_;    // the board the last records update wrote (the results page's tags)
    Entry page_fill_ = nullptr, track_records_ = nullptr, crash_records_ = nullptr, results_tag_ = nullptr;
};

}  // namespace b3native

#endif
