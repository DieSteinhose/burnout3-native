// records_router.h -- records1 (records / achievements plan, stage 1): one wrapper on the game's records update and one on
// the profile's "this race counts" test for every feature that keeps a race's records apart, in place of each feature's
// own pair of wrappers.
//
// - CB3Records::Update 0x3D1090 (records_guard.h): a feature that keeps this race's records apart (its rule's `apart`)
//   has the update made with no record kinds (records_without_kinds: the tables as a race with no new record leaves
//   them); each such feature then logs what it held back (`kept`). With none, the game's update (`passed`: a trace).
// - 0x136F30 (whether the race counts for the profile: totals, unlocks, the signature takedowns): records_rules.h
//   progress_counts -- from records1 a race kept apart counts (but for PARTY MODES); a replay recorded before records1
//   plays with each feature's own answer then (`held_old`, logged by `held_log`).
//
// - records2 (stage 2): the race's own records board (records_board.h). Around the no-kinds update, the update the game
//   asked for is made on the race's board instead of the card's tables: the card's tables (and the last update's type /
//   track / crash, D_004E2EE0 / E8 / F0) are kept, the board is put in their place (a new board: the game's own default
//   records, func_003D11D0, as a new profile has), the game's update runs, the tables are the board's new contents (written
//   to <saves root>/records/<slot>/<board>.b3rec), and the card's tables and the three values are put back before the
//   no-kinds update as before -- so the card, the results page and the race are as stage 1 left them. The board's name:
//   the race's options folder (src/b3replay/records.h options_folder of native_play's records word) and each kept-apart
//   feature's tag not in the word (game_limits: "overtime"). With no saves root (no card) or no name, no board.
//
// Each feature registers its rule when it installs (add); native_play installs the router once (install) and tells it the
// rule the run plays with (set_rule) and where the boards go (set_boards). The rules are asked in the order the features
// registered.
#ifndef B3NATIVE_RECORDS_ROUTER_H
#define B3NATIVE_RECORDS_ROUTER_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"
#include "records_board.h"
#include "records_guard.h"
#include "records_rules.h"
#include "../../src/b3replay/records.h"   // readfix: the board's name on disk (disk_name)

#include <cctype>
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

struct RecordsRule {
    const char* name = "";
    std::function<bool()> apart;                                         // this race's records kept apart now
    std::function<void()> before;                                        // optional: before an update kept apart
    std::function<void(std::uint64_t kinds, const b3host::CallResult&)> kept;   // after it (the kinds held back)
    std::function<void(const b3host::CallArgs&, const b3host::CallResult&)> passed;   // optional: the game's update made
    std::function<bool()> held_old;                                      // the old rule: the race does not count
    std::function<void()> held_log;                                      // optional: the old rule held it back
    std::function<bool()> party;                                         // optional: PARTY MODES in the race
    std::function<void()> counted;                                       // optional: the race counted for the profile
    std::function<bool()> never_counts;                                  // optional (unlockall): the race never counts, by any rule
    std::function<void()> never_log;                                     // optional: never_counts held it back
    const char* board_tag = nullptr;                                     // records2: its part of the board's name when
                                                                         // the records word has none (game_limits)
};

class RecordsRouter {
public:
    static RecordsRouter& get() { static RecordsRouter r; return r; }
    void add(RecordsRule rule) { rules_.push_back(std::move(rule)); }
    void set_rule(ProgressRule r) {
        if (r != rule_) {
            std::printf("records_router: progress rule %d (%s)\n", int(r),
                        r == ProgressRule::kAlwaysCounts ? "a race kept apart counts for the profile but for PARTY MODES"
                                                         : "a replay from before records1: each feature's own answer");
            std::fflush(stdout);
        }
        rule_ = r;
    }
    ProgressRule rule() const { return rule_; }
    // records2: `dir` the boards' folder now (<saves root>/records/<slot>; empty: none), `folder` the race's options folder
    // now (records.h options_folder of the records word; "" none)
    void set_boards(std::function<std::filesystem::path()> dir, std::function<std::string()> folder, bool on = true) {
        board_dir_ = std::move(dir);
        board_folder_ = std::move(folder);
        boards_on_ = on;
        if (!on) {
            std::printf("records_router: no records boards (a replay recorded before them)\n");
            std::fflush(stdout);
        }
    }
    // records3 (records_view.h): told the board an update wrote (its tables, marks and all), or nullptr at an update
    // asking for kinds that writes none (the results page's tags then the card's)
    void set_board_written(std::function<void(const std::vector<std::uint8_t>*)> f) { board_written_ = std::move(f); }
    // records5 (achievements.h): the last records update that asked for kinds -- whether it set a new record, and on which
    // board ("" the card's own records)
    struct LastUpdate { std::uint64_t serial = 0; bool new_record = false; std::string board; };
    const LastUpdate& last_update() const { return last_; }
    static constexpr b3host::gaddr kRecordsTables = 0x01EA7810u;   // CB3Records (its first kBoardTablesBytes: the tables)
    static constexpr b3host::gaddr kRecordsReset = 0x003D11D0u;    // CB3Records' defaults [C func_003D11D0]
    static constexpr b3host::gaddr kCurrentStage = 0x0051BA88u;    // the stage record: +0x8 the players' car GtIDs
    bool install(HookTable& hooks) {
        if (!hooks.has_row(kRecordsUpdate) || !hooks.has_row(kProfileCounts)) return false;
        std::string error;
        const std::vector<Hook> set = {{kRecordsUpdate, HookLayer::kPort, &records, &records_},
                                       {kProfileCounts, HookLayer::kPort, &profile_counts, &profile_counts_}};
        if (!hooks.install("port:records_router", set, &error)) {
            std::fprintf(stderr, "records_router: %s\n", error.c_str());
            return false;
        }
        return true;
    }
    static constexpr b3host::gaddr kProfileCounts = 0x00136F30u;   // whether the race counts for the profile [C func_0042F0F0]

private:
    using Entry = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static void records(const b3host::CallArgs& a, b3host::CallResult& r) {
        RecordsRouter& p = get();
        const std::uint64_t asked = a.gpr[1].w[0] | (std::uint64_t(a.gpr[1].w[1]) << 32);
        if (asked != 0 && p.board_written_) p.board_written_(nullptr);   // records3 (a board update below tells it again)
        std::vector<const RecordsRule*> apart;
        if (asked != 0)   // (integfix: the game's own call with no kinds goes through)
            for (const RecordsRule& rule : p.rules_)
                if (rule.apart && rule.apart()) apart.push_back(&rule);
        if (apart.empty()) {
            p.records_(a, r);
            if (asked != 0) p.last_ = {p.last_.serial + 1, (r.v0.w[0] & 0xFFu) != 0, std::string()};   // records5
            for (const RecordsRule& rule : p.rules_)
                if (rule.passed) rule.passed(a, r);
            return;
        }
        for (const RecordsRule* rule : apart)
            if (rule->before) rule->before();
        p.last_ = {p.last_.serial + 1, false, std::string()};   // records5 (board_update tells a board's new record)
        p.board_update(a, apart);   // records2: the race's own board
        const std::uint64_t kinds = records_without_kinds(p.records_, a, r);
        for (const RecordsRule* rule : apart)
            if (rule->kept) rule->kept(kinds, r);
    }
    static void profile_counts(const b3host::CallArgs& a, b3host::CallResult& r) {
        RecordsRouter& p = get();
        p.profile_counts_(a, r);
        if ((r.v0.w[0] & 0xFFu) == 0) return;   // (the game's own no)
        for (const RecordsRule& rule : p.rules_)
            if (rule.never_counts && rule.never_counts()) {   // unlockall: no rule (EXTRAS COUNT FOR PROGRESS either) counts it
                if (rule.never_log) rule.never_log();
                r.v0 = u_long128{};
                return;
            }
        const RecordsRule* held = nullptr;
        bool party = false;
        for (const RecordsRule& rule : p.rules_) {
            if (rule.party && rule.party()) party = true;
            if (!held && p.rule_ == ProgressRule::kPerFeature && rule.held_old && rule.held_old()) held = &rule;
        }
        if (progress_counts(p.rule_, held != nullptr, party)) {
            for (const RecordsRule& rule : p.rules_)
                if (rule.counted) rule.counted();
            if (p.rule_ == ProgressRule::kAlwaysCounts) {
                bool apart = false;
                for (const RecordsRule& rule : p.rules_)
                    if (rule.apart && rule.apart()) apart = true;
                if (apart && !p.told_counted_) {
                    p.told_counted_ = true;
                    std::printf("records_router: a race with its records kept apart: it counts for the profile (totals, unlocks)\n");
                    std::fflush(stdout);
                }
            }
            return;
        }
        if (held && held->held_log) held->held_log();
        if (!held && !p.told_party_) {
            p.told_party_ = true;
            std::printf("records_router: a race with PARTY MODES: the profile's totals and unlocks left as they were\n");
            std::fflush(stdout);
        }
        r.v0 = u_long128{};
    }
    // records2: the board's name for the kept-apart rules (empty: no board)
    std::string board_name(const std::vector<const RecordsRule*>& apart) const {
        std::string name = board_folder_ ? board_folder_() : std::string();
        for (const RecordsRule* rule : apart)
            if (rule->board_tag && name.find(rule->board_tag) == std::string::npos)
                name += std::string(name.empty() ? "options-" : "-") + rule->board_tag;
        for (const char c : name)
            if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')) return {};   // (a file name, nothing else)
        return name;
    }
    void board_update(const b3host::CallArgs& a, const std::vector<const RecordsRule*>& apart) {
        using namespace b3host;
        if (!boards_on_) return;
        const std::filesystem::path dir = board_dir_ ? board_dir_() : std::filesystem::path();
        const std::string name = board_name(apart);
        if (dir.empty() || name.empty()) return;
        auto* t = static_cast<std::uint8_t*>(host_pointer_checked(kRecordsTables, kBoardTablesBytes));
        const std::vector<std::uint8_t> card(t, t + kBoardTablesBytes);
        const std::uint32_t last_type = load<std::uint32_t>(kRecordsLastType);
        const std::uint64_t last_track = load<std::uint64_t>(kRecordsLastTrack), last_crash = load<std::uint64_t>(kRecordsLastCrash);
        // readfix (N17 / N18): the board's file by its disk name (shortened past 80 characters, its full name in
        // <name>.name beside it); an earlier version's long-named file read while the short one is not there yet (kept)
        const std::string disk = b3replay::records::disk_name(name);
        const std::filesystem::path file = dir / (disk + ".b3rec");
        std::filesystem::path from = file;
        if (disk != name) {
            std::error_code ec;
            if (!std::filesystem::exists(file, ec) && std::filesystem::exists(dir / (name + ".b3rec"), ec)) from = dir / (name + ".b3rec");
        }
        Board board;
        bool seeded = false;
        {
            std::ifstream in(from, std::ios::binary);
            const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (auto b = board_decode(bytes)) board = std::move(*b);
            else {
                if (!bytes.empty())
                    std::printf("records_router: board %s: the file is not one this version reads; a new board (the old file kept as .bad)\n", name.c_str());
                call_guest<int>(kRecordsReset, kRecordsTables);   // the game's own default records
                board.tables.assign(t, t + kBoardTablesBytes);
                seeded = true;
                if (!bytes.empty()) {
                    std::error_code ec;
                    std::filesystem::rename(file, std::filesystem::path(file).concat(".bad"), ec);
                }
            }
        }
        std::memcpy(t, board.tables.data(), kBoardTablesBytes);
        CallResult r2;
        records_(a, r2);   // the update the game asked for, on the board
        const std::vector<std::uint8_t> after(t, t + kBoardTablesBytes);
        const gaddr stage = load<std::uint32_t>(kCurrentStage) & 0x01FFFFFFu;
        Board next;
        next.tables = after;
        next.side = board_carry_side(board.tables, board.side, after, [stage](int player) -> std::uint64_t {
            return stage ? load<std::uint64_t>(stage + 8u + 8u * std::uint32_t(player)) : 0;
        });
        int marks = 0;
        for (const BoardEntry& e : board_entries()) marks += after[e.offset + 0x14] != 0xFF;
        std::memcpy(t, card.data(), kBoardTablesBytes);   // the card's tables and the last update's values as they were
        store<std::uint32_t>(kRecordsLastType, last_type);
        store<std::uint64_t>(kRecordsLastTrack, last_track);
        store<std::uint64_t>(kRecordsLastCrash, last_crash);
        const bool changed = seeded || next.tables != board.tables || next.side != board.side;
        std::string why;
        if (changed && !write_board(file, next, why)) {
            std::printf("records_router: board %s: not written (%s)\n", name.c_str(), why.c_str());
            std::fflush(stdout);
            return;
        }
        if (disk != name) {   // (readfix: the full name beside a shortened board, for its title)
            std::error_code ec;
            const std::filesystem::path nf = dir / (disk + ".name");
            if (!std::filesystem::exists(nf, ec)) b3io::replace_file(nf, name + "\n");
        }
        if (board_written_) board_written_(&next.tables);   // records3: the results page's tags
        last_.new_record = (r2.v0.w[0] & 0xFFu) != 0;   // records5
        last_.board = name;
        std::printf("records_router: board %s: %s%d new record%s (a new record %u; %zu car%s named in its side table)\n", name.c_str(),
                    seeded ? "a new board from the game's own records, " : "", marks, marks == 1 ? "" : "s", r2.v0.w[0] & 0xFFu,
                    next.side.size(), next.side.size() == 1 ? "" : "s");
        std::fflush(stdout);
    }
    static bool write_board(const std::filesystem::path& file, const Board& b, std::string& why) {
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        const std::filesystem::path tmp = std::filesystem::path(file).concat(".tmp");
        const std::vector<std::uint8_t> bytes = board_encode(b);
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            if (!out) { why = "cannot write " + tmp.string(); return false; }
        }
        std::filesystem::rename(tmp, file, ec);
        if (ec) { why = ec.message(); return false; }
        return true;
    }
    std::function<std::filesystem::path()> board_dir_;
    std::function<std::string()> board_folder_;
    std::function<void(const std::vector<std::uint8_t>*)> board_written_;
    LastUpdate last_;   // records5
    bool boards_on_ = true;
    std::vector<RecordsRule> rules_;
    ProgressRule rule_ = ProgressRule::kAlwaysCounts;
    bool told_counted_ = false, told_party_ = false;
    Entry records_ = nullptr, profile_counts_ = nullptr;
};

}  // namespace b3native

#endif
