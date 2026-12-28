// achievements.h -- records5 (records / achievements plan, stage 5): the port's achievements in a race (the rules:
// achievement_rules.h), kept per profile beside the save, and their popup.
//
// - A race's start (the one-player stage record current with one of the offline race logics, replay_view.h kRaceLogics,
//   or a crash / road rage one): the profile in play (CB3Profile *0x0051BF9C, 0x49C bytes) is copied, the modules' counters
//   (TRAFFIC CHECK's checks / Extreme shots / takedowns, CRASHBREAKER IN EVERY MODE's blasts) taken.
// - Each VBlank of the race: player 1's car crashing (CB3RaceCar +0x18EA) and its place (+0x10C0 s16, 1 first; last: the
//   race car count) watched.
// - UpdateTakeDownStats 0x157410 (as nemesis.h): a takedown credited to player 1 with the Aftertouch flag (the table's
//   +0x15B0 byte 1, written only for a crashing player's Aftertouch takedown) counted.
// - The post-race setup 0x42F0F0 (records, the profile's update): after it, the race judged (ach_judge) with the profile
//   then, the records word, the event (the logic's vtable), the place, the records router's last update (a new record,
//   its board) and the counters' deltas; what it unlocks is written to <saves root>/achievements/<slot>-p<n>.json (n: the
//   save file's profile of this name, save_stats.h; a profile not saved yet keeps it for its first save) -- a temporary
//   file renamed over it -- and each new one queued for the popup.
// - The popup: "ACHIEVEMENT UNLOCKED: <title>" for kShowVBlanks, faded in and out, one after another (gameview_native
//   set_achievement -> the renderer's 'HAC1' record), with SETTINGS > EXTRAS > PROGRESS > ACHIEVEMENT POPUPS on.
// $B3NATIVE_ACH_TOAST=0 (race_check / golden runs, unless their scenario asks): no popup, the rest as always (judged,
// written to the run's card). Off ($B3NATIVE_ACHIEVEMENTS=0) and in a replay: nothing judged, written or shown. Reads
// guest memory only: the race is the game's.
#ifndef B3NATIVE_ACHIEVEMENTS_H
#define B3NATIVE_ACHIEVEMENTS_H

#include "b3port/fileio.h"   // saves160: read_text, replace_file
#include "achievement_rules.h"
#include "b3host/call.h"
#include "b3host/host.h"
#include "b3host/split_array.h"
#include "hook_table.h"
#include "save_stats.h"
#include "save_store.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <system_error>
#include <vector>

namespace b3native {

class Achievements {
public:
    static constexpr b3host::gaddr kPostRace = 0x0042F0F0u, kUpdateTakeDownStats = 0x00157410u;
    static constexpr b3host::gaddr kProfilePtr = 0x0051BF9Cu, kCurrentStage = 0x0051BA88u, kOnePlayerStage = 0x0051AD00u;
    static constexpr b3host::gaddr kWorld = 0x00522660u;
    // readfix (R8): the game's replay asked for (D_00665E52: set only by its StartReplay callers, before the replay's world
    // is prepared -- when the race clock goes back --; cleared by every restart or quit request, the results' RETRY, the
    // lead-outs and the replay's leave): the clock's new start then is the replay's, no new attempt (AchAttempts). Not
    // "playing" (D_00665E53): written only at the last step of the world's prepare, it is still 1 through a RETRY's load
    // after a watched replay
    static constexpr b3host::gaddr kReplayAsked = 0x00665E52u;
    static constexpr std::uint32_t kRaceCarList = 0x12AD28u, kRaceCarCount = 0x12AD1Cu;
    static constexpr std::uint32_t kKind = 0x1914u, kPlayerIndex = 0x27C0u, kCrashing = 0x18EAu, kPlace = 0x10C0u, kClock = 0x10CCu,
                                   kHitTime = 0x1598u, kHitBy = 0x15B0u;
    // the stage logics' vtables (achievement_rules.h AchEvent) [C symbol table]
    static constexpr b3host::gaddr kVtRace = 0x004DE980u, kVtBurningLap = 0x004DEBC0u, kVtEliminator = 0x004DECE0u,
                                   kVtRoadRage = 0x004DEE00u, kVtCrash = 0x004DF360u;
    static constexpr int kShowVBlanks = 180, kFadeVBlanks = 12;   // (3 s; at 60 VBlanks a second)

    struct Hooks {
        std::function<std::filesystem::path()> saves_root;   // empty: no card
        std::function<int()> active_slot;
        std::function<std::uint64_t()> records_word;
        std::function<bool(std::string&)> last_record;      // a new record in the last records update ("" the card's)
        std::function<void(std::uint64_t&, std::uint64_t&, std::uint64_t&)> traffic_counts;   // checks, extreme shots, takedowns
        std::function<std::uint64_t()> breaker_fired;
        std::function<void(std::uint64_t& takedowns, bool& in_race)> nemesis;   // records6 (nemesis.h; none: NEMESIS not installed)
        std::function<bool()> popups_on;
        std::function<void(std::uint8_t, const std::string&)> show;   // the popup (opacity, text)
    };

    static bool requested() {
        const char* e = std::getenv("B3NATIVE_ACHIEVEMENTS");
        return !(e && e[0] == '0');
    }
    static bool toast_requested() {   // (the popup alone)
        const char* e = std::getenv("B3NATIVE_ACH_TOAST");
        return !(e && e[0] == '0');
    }
    bool install(HookTable& hooks, Hooks h) {
        h_ = std::move(h);
        for (const b3host::gaddr a : {kPostRace, kUpdateTakeDownStats})
            if (!hooks.has_row(a)) {
                std::fprintf(stderr, "achievements: %08X is not native: no achievements\n", a);
                return false;
            }
        const std::vector<Hook> set = {{kPostRace, HookLayer::kPort, &post_race, &post_race_},
                                       {kUpdateTakeDownStats, HookLayer::kPort, &takedown, &takedown_}};
        std::string error;
        if (!hooks.install("port:achievements", set, &error)) {
            std::fprintf(stderr, "achievements: %s\n", error.c_str());
            return false;
        }
        instance() = this;
        return true;
    }

    // Each VBlank: the race's start and its watch; the popup
    void tick() {
        using b3host::load;
        const b3host::gaddr stage = load<std::uint32_t>(kCurrentStage) & 0x01FFFFFFu;
        const b3host::gaddr logic = stage ? load<std::uint32_t>(stage + 0x1B4u) & 0x01FFFFFFu : 0;
        const AchEvent ev = logic ? event_of(load<std::uint32_t>(logic)) : AchEvent::kOther;
        // (the one-player stage only: a two-player race never adds to the profile -- its takedown totals, slams, car
        // usage, medals. The post-race setup 0x42F0F0 updates the profile only when func_00136F30 says the race counts,
        // and that is false for the two-player stage record 0x0051AEC0; the totals' one writer, func_0013B260, is called
        // from there alone.)
        const bool racing = stage == kOnePlayerStage && ev != AchEvent::kOther;
        // readfix (R8): a new attempt at the race -- RESTART in the pause menu, RETRY on its results, an event's next race --
        // is a race of its own: judged on its own, its crashes and last places its own (achievement_rules.h AchAttempts:
        // player 1's race clock run, then started again; never the game's replay)
        const b3host::gaddr me = racing ? player_car() : 0;
        const AchAttempts::Step step = attempts_.step(racing, load<std::uint8_t>(kReplayAsked) != 0, me != 0, me ? load<float>(me + kClock) : 0.0f);
        if (step == AchAttempts::kAgain) {
            std::printf("achievements: the race again (a retry, a restart or the event's next race): judged on its own\n");
            std::fflush(stdout);
        }
        if (step != AchAttempts::kNone) start_race(ev);
        in_race_ = racing;
        if (racing) watch();
        popup();
    }

private:
    using Entry = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static Achievements*& instance() { static Achievements* p = nullptr; return p; }

    static AchEvent event_of(std::uint32_t vt) {
        switch (vt) {
        case kVtRace: return AchEvent::kRace;
        case kVtBurningLap: return AchEvent::kBurningLap;
        case kVtEliminator: return AchEvent::kEliminator;
        case kVtRoadRage: return AchEvent::kRoadRage;
        case kVtCrash: return AchEvent::kCrash;
        default: return AchEvent::kOther;
        }
    }
    static std::vector<std::uint8_t> profile() {
        const b3host::gaddr p = b3host::load<std::uint32_t>(kProfilePtr) & 0x01FFFFFFu;
        std::vector<std::uint8_t> out;
        if (!p) return out;
        out.resize(kAchProfileBytes);
        for (std::size_t i = 0; i < kAchProfileBytes; ++i) out[i] = b3host::load<std::uint8_t>(p + std::uint32_t(i));
        return out;
    }
    static int cars() { return std::min(b3host::load<std::int32_t>(kWorld + kRaceCarCount), 8); }
    static b3host::gaddr car_at(int i) {
        return b3host::load<std::uint32_t>(b3host::split::shadow_or_flat(kWorld + kRaceCarList, 4, 6, std::size_t(i))) & 0x01FFFFFFu;
    }
    static b3host::gaddr player_car() {
        for (int i = 0, n = cars(); i < n; ++i)
            if (const b3host::gaddr c = car_at(i); c && b3host::load<std::int32_t>(c + kKind) == 0 && b3host::load<std::int32_t>(c + kPlayerIndex) == 0)
                return c;
        return 0;
    }
    void start_race(AchEvent ev) {
        race_ = AchRace{};
        race_.event = ev;
        race_.before = profile();
        if (h_.traffic_counts) h_.traffic_counts(tc0_[0], tc0_[1], tc0_[2]);
        breaker0_ = h_.breaker_fired ? h_.breaker_fired() : 0;
        bool in = false;
        nemesis0_ = 0;
        if (h_.nemesis) h_.nemesis(nemesis0_, in);
    }
    void watch() {
        const b3host::gaddr me = player_car();
        if (!me) return;
        if (b3host::load<float>(me + kClock) <= 0.0f) return;   // (the countdown)
        if (b3host::load<std::uint8_t>(me + kCrashing) != 0 && !race_.crashed) {   // (the first crash of the race, in the log: CLEAN SWEEP lost)
            race_.crashed = true;
            std::printf("achievements: player 1's car crashed (race clock %.2f s): no CLEAN SWEEP this race\n", double(b3host::load<float>(me + kClock)));
            std::fflush(stdout);
        }
        const int n = cars(), place = b3host::load<std::int16_t>(me + kPlace);
        if (n > 1 && place == n && b3host::load<float>(me + kClock) > 3.0f) race_.was_last = true;
    }
    // UpdateTakeDownStats: an Aftertouch takedown credited to player 1 (its table: an entry newly written, the flag 1)
    static void takedown(const b3host::CallArgs& a, b3host::CallResult& r) {
        Achievements* p = instance();
        const b3host::gaddr me = p->in_race_ ? player_car() : 0;
        std::array<float, 6> t{};
        std::array<std::uint8_t, 6> f{};
        if (me)
            for (int k = 0; k < 6; ++k) {
                t[std::size_t(k)] = b3host::load<float>(b3host::split::shadow_or_flat(me + kHitTime, 4, 6, std::size_t(k)));
                f[std::size_t(k)] = b3host::load<std::uint8_t>(b3host::split::shadow_or_flat(me + kHitBy, 1, 6, std::size_t(k)));
            }
        p->takedown_(a, r);
        if (!me) return;
        for (int k = 0; k < 6; ++k) {
            const float t1 = b3host::load<float>(b3host::split::shadow_or_flat(me + kHitTime, 4, 6, std::size_t(k)));
            const std::uint8_t f1 = b3host::load<std::uint8_t>(b3host::split::shadow_or_flat(me + kHitBy, 1, 6, std::size_t(k)));
            if (f1 == 1 && (t1 != t[std::size_t(k)] || f[std::size_t(k)] != 1)) ++p->race_.aftertouch_takedowns;
        }
    }
    static void post_race(const b3host::CallArgs& a, b3host::CallResult& r) {
        Achievements* p = instance();
        p->post_race_(a, r);
        // readfix (R10): the post-race setup serves the two-player races too (func_003960A0): only the one-player stage's
        // race is judged -- a one-player race left from the pause menu (never judged: its start still kept) is not judged
        // with another stage's race, and is dropped then
        if ((b3host::load<std::uint32_t>(kCurrentStage) & 0x01FFFFFFu) != kOnePlayerStage) {
            if (!p->race_.before.empty())
                std::printf("achievements: the post-race setup of another stage's race (two players): nothing judged, the one-player race "
                            "left before it dropped\n");
            p->race_.before.clear();
            return;
        }
        if (p->in_race_ || !p->race_.before.empty()) p->judge();
    }
    void judge() {
        AchRace r = race_;
        race_.before.clear();   // (once a race)
        if (r.before.empty()) return;
        r.after = profile();
        if (r.after.size() != kAchProfileBytes) return;
        r.word = h_.records_word ? h_.records_word() : 0;
        if (const b3host::gaddr me = player_car(); me && r.event != AchEvent::kCrash) r.place = b3host::load<std::int16_t>(me + kPlace);
        if (h_.last_record) r.new_record = h_.last_record(r.board);
        if (h_.traffic_counts) {
            std::uint64_t c[3] = {};
            h_.traffic_counts(c[0], c[1], c[2]);
            r.tc_checks = c[0] - std::min(c[0], tc0_[0]);
            r.tc_extreme_shots = c[1] - std::min(c[1], tc0_[1]);
            r.tc_takedowns = c[2] - std::min(c[2], tc0_[2]);
        }
        if (h_.breaker_fired) { const std::uint64_t b = h_.breaker_fired(); r.breaker_fired = b - std::min(b, breaker0_); }
        if (h_.nemesis) {   // records6: the nemesis taken down in this race; the nemesis in it (still so at the race's end)
            std::uint64_t n = 0;
            bool in = false;
            h_.nemesis(n, in);
            r.nemesis_takedowns = n - std::min(n, nemesis0_);
            r.nemesis_in_race = in || r.nemesis_takedowns > 0;
        }
        const std::filesystem::path file = progress_file(r.after);
        // (a profile not saved yet: its progress kept, then written into its own file once it is -- readfix N2: only its
        // own, by its save file and name, never another profile's raced after it in the same run)
        const std::string key = profile_key(r.after);
        AchProgress prog = pending_.count(key) ? pending_[key] : AchProgress{};
        bool unread = false;   // saves160 (L4): a progress file there that did not read: this race's kept for later, never over it
        if (!file.empty()) {
            std::string text;
            unread = b3io::read_text(file, text) == b3io::ReadText::kFailed;
            const AchProgress f = ach_file_parse(text);
            for (const auto& [id, when] : f.unlocked) prog.unlocked[id] = when;   // (the file's dates win)
            prog.traffic_takedowns += f.traffic_takedowns;
            prog.nemesis_streak = std::max(prog.nemesis_streak, f.nemesis_streak);
            prog.boards.insert(f.boards.begin(), f.boards.end());
        }
        char when[16];
        const std::time_t now = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        std::strftime(when, sizeof when, "%Y-%m-%d", &tm);
        const AchProgress was = prog;
        const std::vector<std::string> got = ach_judge(r, prog, when);
        std::printf("achievements: race judged (event %d, place %d, word %llx, %s, takedowns +%llu): %zu unlocked%s\n", int(r.event), r.place,
                    static_cast<unsigned long long>(r.word), r.new_record ? ("a new record" + std::string(r.board.empty() ? "" : " on " + r.board)).c_str() : "no new record",
                    static_cast<unsigned long long>(ach_detail::takedowns(r)), got.size(), got.empty() ? "" : ":");
        for (const std::string& id : got) {
            const AchRule* rule = ach_rule(id);
            std::printf("achievements:   %s \"%s\"\n", id.c_str(), rule ? rule->title : "?");
            if (rule) queue_.push_back(rule->title);
        }
        std::fflush(stdout);
        if (file.empty() || unread) {   // (no card, or the profile not in the save yet, or its file did not read: kept for later)
            if (unread) std::printf("achievements: %s could not be read: this race's progress kept for the next race\n", file.string().c_str());
            pending_[key] = prog;
            return;
        }
        pending_.erase(key);
        if (prog == was) return;
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        if (!b3io::replace_file(file, ach_file_text(prog))) std::printf("achievements: %s not written\n", file.string().c_str());   // (whole or not at all)
    }
    // <saves root>/achievements/<slot>-p<n>.json, n: the save file's profile with this profile's name (save_stats.h)
    // the profile's name (+8, 9 UTF-16 units; the save's names are ASCII: another unit '?')
    static std::string profile_name(const std::vector<std::uint8_t>& prof) {
        std::string name;
        for (int i = 0; i < 9 && prof.size() >= 10 + 2 * std::size_t(i); ++i) {
            const std::uint16_t u = std::uint16_t(prof[8 + 2 * std::size_t(i)] | prof[9 + 2 * std::size_t(i)] << 8);
            if (!u) break;
            name.push_back(u < 0x80 ? char(u) : '?');
        }
        return name;
    }
    // readfix (N2): whose progress a kept one is: the save file and the profile's name
    std::string profile_key(const std::vector<std::uint8_t>& prof) const {
        return std::to_string(h_.active_slot ? h_.active_slot() : 1) + "/" + profile_name(prof);
    }
    std::filesystem::path progress_file(const std::vector<std::uint8_t>& prof) const {
        const std::filesystem::path root = h_.saves_root ? h_.saves_root() : std::filesystem::path();
        if (root.empty()) return {};
        const int slot = h_.active_slot ? h_.active_slot() : 1;
        const std::string name = profile_name(prof);
        int index = -1;
        std::string err;
        if (const auto loaded = save::load_profile(root, slot, &err); loaded && loaded->source != save::ProfileSource::kNone)
            if (const auto stats = save::decode_game_save(loaded->dirs, &err))
                for (const save::ProfileStats& s : *stats) {
                    std::string n;
                    for (const char c : s.name) n.push_back(static_cast<unsigned char>(c) < 0x80 ? c : '?');
                    if (n == name) { index = s.index; break; }
                }
        if (index < 0) {
            std::printf("achievements: the profile \"%s\" is not in save file %d yet: its achievements kept until it is\n", name.c_str(), slot);
            return {};
        }
        return root / "achievements" / (std::to_string(slot) + "-p" + std::to_string(index) + ".json");
    }
    void popup() {
        if (!h_.show) return;
        if (shown_ <= 0) {
            if (queue_.empty() || (h_.popups_on && !h_.popups_on())) {
                if (was_showing_) h_.show(0, std::string());
                was_showing_ = false;
                if (h_.popups_on && !h_.popups_on()) queue_.clear();
                return;
            }
            text_ = queue_.front();
            queue_.pop_front();
            shown_ = kShowVBlanks;
            std::printf("achievements: popup \"%s\" (%zu more queued)\n", text_.c_str(), queue_.size());
            std::fflush(stdout);
        }
        --shown_;
        const int age = kShowVBlanks - shown_;
        const int a = std::min({255, age * 255 / kFadeVBlanks, shown_ * 255 / kFadeVBlanks});
        h_.show(std::uint8_t(std::max(a, 0)), text_);
        was_showing_ = true;
    }

    Hooks h_;
    bool in_race_ = false, was_showing_ = false;
    AchAttempts attempts_;   // readfix (R8): the race's start and its new attempts
    AchRace race_;
    std::uint64_t tc0_[3] = {}, breaker0_ = 0, nemesis0_ = 0;
    std::deque<std::string> queue_;
    std::map<std::string, AchProgress> pending_;   // a profile's not in the save yet (written with its first race after it is), by profile_key
    std::string text_;
    int shown_ = 0;
    Entry post_race_ = nullptr, takedown_ = nullptr;
};

}  // namespace b3native

#endif
