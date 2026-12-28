// records1 (tools/native/records_rules.h): which races count for the profile's progress -- the rule a run plays with
// (a replay's "progress_rule" header entry) and the answer.
#include "test.h"

#include "records_rules.h"

namespace {

using namespace b3native;

TEST(the_rule_a_run_plays_with) {
    CHECK(progress_rule(false, nullptr) == ProgressRule::kAlwaysCounts);   // a live run
    CHECK(progress_rule(false, "1") == ProgressRule::kAlwaysCounts);
    CHECK(progress_rule(true, "2") == ProgressRule::kAlwaysCounts);        // a recording made from records1 on
    CHECK(progress_rule(true, kProgressRuleNow) == ProgressRule::kAlwaysCounts);
    CHECK(progress_rule(true, nullptr) == ProgressRule::kPerFeature);      // an older recording: no entry
    CHECK(progress_rule(true, "") == ProgressRule::kPerFeature);
    CHECK(progress_rule(true, "3") == ProgressRule::kPerFeature);          // (unknown: the old rule)
}

TEST(an_old_replay_is_not_counted_where_a_feature_held_it_back) {
    // a replay without the entry (e.g. a MIRROR MODE race recorded before records1): the feature's own answer, not counted
    const ProgressRule old = progress_rule(true, nullptr);
    CHECK(!progress_counts(old, true, false));
    CHECK(!progress_counts(old, true, true));
    CHECK(progress_counts(old, false, false));   // (no feature held it back: the game's answer)
    CHECK(progress_counts(old, false, true));    // (the old rule's PARTY MODES held it back through the feature's answer)
}

TEST(from_records1_a_race_kept_apart_counts_but_for_party_modes) {
    const ProgressRule now = progress_rule(false, nullptr);
    CHECK(progress_counts(now, true, false));    // records kept apart, progress counted
    CHECK(progress_counts(now, false, false));
    CHECK(!party_modes_count_progress());        // PARTY MODES: the rule of its own, off by default (as before)
    CHECK(!progress_counts(now, true, true));
    CHECK(!progress_counts(now, false, true));
}

TEST(party_modes_progress_on_counts_them) {
    // achl10n: SETTINGS > EXTRAS > PROGRESS > PARTY MODES PROGRESS on (native_play latches it per race)
    const ProgressRule now = progress_rule(false, nullptr);
    party_modes_count_flag() = true;
    CHECK(progress_counts(now, true, true));
    CHECK(progress_counts(now, false, true));
    const ProgressRule old = progress_rule(true, nullptr);
    CHECK(!progress_counts(old, true, true));    // (an old replay keeps the old rule whatever the setting)
    party_modes_count_flag() = false;
    CHECK(!progress_counts(now, false, true));
}

}  // namespace

TEST_MAIN("records1: the profile's progress rule")
