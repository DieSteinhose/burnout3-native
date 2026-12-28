// records_rules.h -- records1 (records / achievements plan, stage 1): which races count for the profile's progress.
//
// Before records1 every feature that keeps a race's records apart (records_router.h: RACE's options, MIRROR MODE and the
// other GAMEPLAY options, DEFORMATION, MORE RIVALS, the extra series, ...) also kept it from counting for the profile: the
// profile's "this race counts" test (0x136F30: totals, unlocks, the signature takedowns) answered no, unless EXTRAS COUNT
// FOR PROGRESS was on. From records1 such a race counts for the profile (progress always counts) and only its records
// stay apart, with one exception kept as a rule of its own: PARTY MODES (party_modes_count_progress: SETTINGS > EXTRAS >
// PROGRESS > PARTY MODES PROGRESS, achl10n 1.6.0; off by default).
//
// A replay plays with the rule it was recorded with: a recording made from records1 on has the header entry
// "progress_rule" = "2"; one without the entry is older and plays with the old rule (each feature's own answer).
#ifndef B3NATIVE_RECORDS_RULES_H
#define B3NATIVE_RECORDS_RULES_H

#include <cstring>

namespace b3native {

enum class ProgressRule { kPerFeature = 1, kAlwaysCounts = 2 };
constexpr const char* kProgressRuleEntry = "progress_rule";   // the replay header's entry (the rule's number)
constexpr const char* kProgressRuleNow = "2";                  // what a new recording writes

// PARTY MODES (game_options.h: CRAZY AI PHYSICS, MOON JUMP, ... ): whether their races count for the profile's progress
// and the achievements (achl10n, 2026-12-13: an option, PARTY MODES PROGRESS; off, the default, as before).
// Set by native_play when a race's stage is first seen, from the EXTRAS word (bit 31, b3settings::kExtraPartyCount: a
// replay plays with its recorded word; one from before the bit never counts them) and held to the next race, as
// records_guard.h's extras_count
inline bool& party_modes_count_flag() { static bool on = false; return on; }
inline bool party_modes_count_progress() { return party_modes_count_flag(); }

// The rule a run plays with: a live run the new one; a replay its header's ("progress_rule": absent or unknown -- an older
// recording -- the old one)
inline ProgressRule progress_rule(bool replaying, const char* entry) {
    if (!replaying) return ProgressRule::kAlwaysCounts;
    return entry && std::strcmp(entry, "2") == 0 ? ProgressRule::kAlwaysCounts : ProgressRule::kPerFeature;
}

// Whether the race counts for the profile (the game said yes): `held_by_feature` -- a feature that keeps its records apart
// would have held it back before records1 (the old rule); `party` -- PARTY MODES in the race
inline bool progress_counts(ProgressRule rule, bool held_by_feature, bool party) {
    if (rule == ProgressRule::kPerFeature) return !held_by_feature;
    return !(party && !party_modes_count_progress());
}

}  // namespace b3native

#endif
