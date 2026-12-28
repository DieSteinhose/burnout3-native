// mods_apart.h -- gameplay mods (from 1.6.0): a race played with a mod that changes gameplay, or with the
// tuning console's values changed, keeps its records apart as the GAMEPLAY options' races do (records_router.h): its
// own records board, no achievements (achievement_rules.h), the profile's totals as those options have them
// (records_rules.h progress_counts). Its records word carries bit 55 (src/b3replay/records.h "-gameplay-mods"), so the
// board, the ghosts' and best times' folders and the achievements all see it. Mods that only change looks or sound
// count as usual (b3mod::gameplay_reasons says which do and why).
//
// The latch: at a race's first sight -- any one- or two-player stage (Single Event, World Tour, Crash), as UNLOCK
// EVERYTHING's (unlock_all.h race_seen), or the online game's (a session's shared mod set may have gameplay mods; the
// two-player stage never adds to the profile's totals: 0x42F0F0 skips the profile for it, func_00136F30); the GAMEPLAY
// options' own test is Single Event's alone -- it is on when the
// session has a gameplay mod or a tuning value is not the game's (an F9 edit, --tune, a replay's edit, the car page's
// FREEZE DAMAGE / INFINITE BOOST / boost rate, left in effect); an edit made during the race turns it on. It holds until
// the next race's first sight (as UNLOCK EVERYTHING's), so what the game writes after a stage ends (World Tour's totals,
// a results page's records) still sees it. So a change in mid-race cannot slip through, and after RESET ALL the next
// event counts again. Unlike the options, EXTRAS COUNT FOR PROGRESS / RECORDS WITH
// EXTRAS does not make such a race count as the game's own: the mods are not the port's extras.
// Races already in the records stay as they are (nothing is moved).
#ifndef B3NATIVE_MODS_APART_H
#define B3NATIVE_MODS_APART_H

#include "game_options.h"
#include "mods_apart_rules.h"
#include "records_router.h"

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace b3native {

class ModsApart {
public:
    static ModsApart& get() { static ModsApart m; return m; }
    // the session's gameplay mods: id and its reasons (b3mod::gameplay_reasons), in load order
    void set_mods(std::vector<std::pair<std::string, std::vector<std::string>>> mods) { mods_ = std::move(mods); }
    // an online game's: the same answered without the disc (b3mod::gameplay_reasons with no read_disc), so the two copies of
    // a session, which share the mod set (its hash) but may play discs of different regions, answer alike
    void set_online_mods(std::vector<std::pair<std::string, std::vector<std::string>>> mods) { online_mods_ = std::move(mods); }
    bool session_mods() const { return !mods_.empty(); }
    // the tuning console: whether a value is not the game's now (asked at a race's first sight)
    void set_tuning_changed(std::function<bool()> f) { tuning_changed_ = std::move(f); }
    // the tuning console applied an edit (game thread; F9, --tune, a replay's)
    void tuning_edit() {
        edited_ = true;
        if (in_stage_ && !(latched_ & kTuning)) {
            latched_ |= kTuning;
            std::printf("mods_apart: a tuning value changed during the race: this race keeps its own records\n");
            std::fflush(stdout);
        }
    }
    // game thread, the race stage followed (each VBlank and before the records' update); true when it changed
    bool refresh() {
        const std::uint32_t cur = b3host::load<std::uint32_t>(kGoCurrentMode) & 0x01FFFFFFu;
        const bool stage = cur == kGoOnePlayerStage || cur == kGoTwoPlayerStage || cur == kOnlineStageRecord;
        const unsigned before = latched_;
        if (stage && !in_stage_) {   // a race's first sight (the mark of the race before held until here)
            online_ = cur == kOnlineStageRecord;
            latched_ = (!(online_ ? online_mods_ : mods_).empty() ? kMods : 0u) | (edited_ && tuning_changed_ && tuning_changed_() ? kTuning : 0u);
            if (latched_) {
                std::printf("mods_apart: a race with %s: it keeps its own records\n", what().c_str());
                std::fflush(stdout);
            }
        }
        in_stage_ = stage;
        return latched_ != before;
    }
    bool racing() const { return latched_ != 0; }
    // (a word with no other option: the flag and TRAFFIC Normal, as the game's own race, as unlock_all.h's)
    std::uint64_t record_word(std::uint64_t w) const { return racing() ? (w ? w : 0x8002ull) | kGameplayModsRecordBit : w; }
    std::string what() const {
        std::string s;
        if (latched_ & kMods) {
            s = "gameplay mods (";
            const auto& list = online_ ? online_mods_ : mods_;
            for (std::size_t i = 0; i < list.size(); ++i) s += (i ? ", " : "") + list[i].first;
            s += ")";
        }
        if (latched_ & kTuning) s += std::string(s.empty() ? "" : " and ") + "the tuning console's values changed";
        return s;
    }

    // records1 (records_router.h): the rule, as game_options' (its own board from the records word's bit 55)
    void install() {
        if (installed_) return;
        installed_ = true;
        RecordsRule rule;
        rule.name = "gameplay_mods";
        rule.apart = [this] { refresh(); return racing(); };
        rule.kept = [this](std::uint64_t kinds, const b3host::CallResult& r) {
            std::printf("mods_apart: a race with %s: the record kinds %llu written to its own board, not your records (a new record %u)\n",
                        what().c_str(), static_cast<unsigned long long>(kinds), r.v0.w[0] & 0xFFu);
            std::fflush(stdout);
        };
        rule.held_old = rule.apart;
        rule.held_log = [this] {
            std::printf("mods_apart: a race with %s: the profile's totals and unlocks left as they were\n", what().c_str());
            std::fflush(stdout);
        };
        RecordsRouter::get().add(std::move(rule));
    }

private:
    static constexpr unsigned kMods = 1, kTuning = 2;
    std::vector<std::pair<std::string, std::vector<std::string>>> online_mods_;
    bool online_ = false;
    std::vector<std::pair<std::string, std::vector<std::string>>> mods_;
    std::function<bool()> tuning_changed_;
    bool edited_ = false;   // an edit seen this session (before one, no value can differ: the query is not made)
    bool in_stage_ = false, installed_ = false;
    unsigned latched_ = 0;
};

}  // namespace b3native

#endif
