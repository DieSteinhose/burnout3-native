// gameopts (tools/native/game_option_rules.h, game_options.h): PC SETTINGS > GAME > GAMEPLAY's MIRROR MODE and CRASHBREAKER
// IN EVERY MODE -- which races take them (Single Event and the two-player game, never World Tour or Crash party), the latch
// (taken at the race's start, kept through it, gone after), the record word (the Crashbreaker does not set Crash mode
// apart), the replay entry, and the records' folders (src/b3replay/records.h).
#include "test.h"

#include "ai_option_rules.h"
#include "game_option_rules.h"
#include "traffic_explosion_rules.h"
#include "../../src/b3replay/records.h"

#include <cstdint>
#include <string>

namespace {

using namespace b3native;
constexpr std::uint32_t kWorldTourTag = 0x0051B928u, kPartyTag = 0x0051B988u, kFrontEnd = 0x0051A000u;

TEST(stages_single_event_and_two_player_only) {
    CHECK(game_options_stage(kGoOnePlayerStage, kGoSingleEventTag));
    CHECK(game_options_stage(kGoTwoPlayerStage, kGoSingleEventTag));
    CHECK(!game_options_stage(kGoOnePlayerStage, kWorldTourTag));   // World Tour counts for the tour: the game's own
    CHECK(!game_options_stage(kGoOnePlayerStage, kPartyTag));       // Crash party
    CHECK(!game_options_stage(kFrontEnd, kGoSingleEventTag));
    CHECK(!game_options_stage(0, 0));
}

TEST(latched_at_the_race_start_kept_through_it) {
    GameOptionLatch l;
    CHECK(!l.step(false, kGameOptAll) && l.latched() == 0);          // the menus: nothing, whatever is asked
    CHECK(l.step(true, kGameOptMirror) && l.latched() == kGameOptMirror);
    CHECK(!l.step(true, kGameOptCrashbreaker) && l.latched() == kGameOptMirror);   // a change mid-race waits
    CHECK(!l.step(true, 0) && l.latched() == kGameOptMirror);        // (a restart: the stage stays current)
    CHECK(l.step(false, kGameOptCrashbreaker) && l.latched() == 0);  // the race over
    CHECK(l.step(true, kGameOptCrashbreaker | 0x10000000u) && l.latched() == kGameOptCrashbreaker);   // the next race; bits beyond the word masked
    CHECK(l.step(false, 0) && !l.step(true, 0) && l.latched() == 0); // off: the game's own race
}

TEST(record_bits) {
    CHECK(game_options_record_bits(0, false) == 0 && game_options_record_bits(0, true) == 0);
    CHECK(game_options_record_bits(kGameOptMirror, false) == kGameOptMirror);
    CHECK(game_options_record_bits(kGameOptMirror, true) == kGameOptMirror);   // a mirrored junction is apart too
    CHECK(game_options_record_bits(kGameOptCrashbreaker, false) == kGameOptCrashbreaker);
    CHECK(game_options_record_bits(kGameOptCrashbreaker, true) == 0);          // Crash mode has its own breaker
    CHECK(game_options_record_bits(kGameOptAll, true) == kGameOptMirror);
}

TEST(replay_entry_and_the_word) {
    CHECK(game_options_entry("0") == 0 && game_options_entry("1") == 1 && game_options_entry("2") == 2 && game_options_entry("3") == 3);
    CHECK(game_options_entry("268435456") == 0 && game_options_entry("-1") == 0 && game_options_entry("1x") == 0);
    CHECK(game_options_entry("4096") == 0 && game_options_entry("4098") == 4098);   // gamemods1: Full (bit 12) only with the Crashbreaker
    CHECK(game_options_entry("") == 0 && game_options_entry(nullptr) == 0);
    // CRASHBREAKER AFTER in bits 2..3, only with the Crashbreaker (a word with neither option is 0: no replay entry)
    CHECK(game_options_entry("14") == 14 && game_options_cars(14) == 3 && game_options_entry("13") == 1 && game_options_entry("12") == 0);
    CHECK(game_options_word(false, false, 3) == 0 && game_options_word(true, false, 2) == 1);
    CHECK(game_options_word(false, true, 1) == 6 && game_options_word(true, true, 9) == 15 && game_options_word(false, true, -1) == 2);
    CHECK(game_options_name(0) == "none" && game_options_name(1) == "MIRROR MODE");
    CHECK(game_options_name(3) == "MIRROR MODE + CRASHBREAKER IN EVERY MODE (traffic, after 0 vehicles)");
    CHECK(game_options_name(6) == "CRASHBREAKER IN EVERY MODE (traffic, after 1 vehicle)");
    CHECK(game_options_name(0x1006) == "CRASHBREAKER IN EVERY MODE (Full, after 1 vehicle)");   // gamemods1: bit 12 Full
    CHECK(game_options_normal(0x1001) == 1 && game_options_normal(0x1002) == 0x1002 && game_options_word(false, true, 1, true) == 0x1006);
    CHECK(game_options_normal(0x1010) == 0x10);   // (Full dropped without the Crashbreaker; the party bits kept)
    GameOptionLatch l;
    CHECK(l.step(true, 12 | kGameOptMirror) && l.latched() == kGameOptMirror);   // (a count without the breaker dropped)
    l.step(false, 0);
    CHECK(l.step(true, 10) && game_options_cars(l.latched()) == 2);
}

TEST(party_modes_word) {
    // party1: PARTY MODES in the word's bits 4..11, latched and replayed with the rest; any but TUK-TUKS (a traffic vehicle's race: trafficseries' bit 28)
    // keeps the race apart: records word bit 10, "options-party"
    namespace r = b3replay::records;
    const unsigned w = party_word(3, true, 2, true, true, true);
    CHECK(w == (3u << 4 | 1u << 6 | 2u << 7 | 1u << 9 | 1u << 10 | 1u << 11) && (w & ~kPartyMask) == 0);
    CHECK(party_crazy(w) == 3 && party_moon(w) == 2 && party_word(9, false, -1, false, false, false) == 3u << 4);
    CHECK(game_options_normal(w | kGameOptMirror) == (w | kGameOptMirror));
    CHECK(game_options_entry(std::to_string(w).c_str()) == w && game_options_entry("4095") == 4095u);
    CHECK(game_options_record_bits(kPartyTuk, false) == 0);   // (trafficseries' bit 28)
    CHECK(game_options_record_bits(kPartyKamikaze, true) == kGameOptParty);   // Crash mode too
    CHECK(r::options_folder(game_options_record_word(0, kGameOptParty)) == "options-party");
    CHECK(r::options_folder(game_options_record_word(0, kGameOptMirror | kGameOptParty)) == "options-mirror-party");
    CHECK(party_moon_lift(0) == 0.0f && party_moon_lift(1) == 0.25f && party_moon_lift(3) == 1.0f);
    CHECK(game_options_name(party_word(2, false, 0, true, false, false)) == "PARTY MODES (CRAZY AI PHYSICS Local Wildlife, CRASH ON DEMAND)");
    GameOptionLatch l;
    CHECK(l.step(true, w) && l.latched() == w);
}

TEST(records_word_and_folders) {
    // dev's one records word (src/b3replay/records.h options_folder): bit 11 MIRROR MODE, bit 12 the Crashbreaker, one
    // folder with raceopts' / elim1's / heavyseries' options
    namespace r = b3replay::records;
    CHECK(game_options_record_word(0, 0) == 0 && game_options_record_word(0x8012u, 0) == 0x8012u);
    CHECK(game_options_record_word(0, kGameOptMirror) == 0x8802u && r::options_folder(0x8802u) == "options-mirror");
    CHECK(r::options_folder(game_options_record_word(0, kGameOptCrashbreaker)) == "options-crashbreaker");
    CHECK(r::options_folder(game_options_record_word(0, kGameOptAll)) == "options-mirror-crashbreaker");
    // a mirrored heavyweight race with TRAFFIC Off: one combined folder (heavy_series.h's bit 13 on raceopts' word)
    const std::uint16_t heavy_traffic_off = 0x8000u | 0x2000u;   // (TRAFFIC bits 0: Off)
    CHECK(r::options_folder(game_options_record_word(heavy_traffic_off, kGameOptMirror)) == "options-heavyweights-mirror-traffic-off");
    r::Run run;
    run.race_options = game_options_record_word(0, kGameOptMirror);
    CHECK(r::folder("/g", run) == (std::filesystem::path("/g") / "options-mirror").string());
    run.gameplay_set = "0123456789abcdef";   // inside a mod set's folder
    CHECK(r::folder("/g", run) == (std::filesystem::path("/g") / "modded-0123456789abcdef" / "options-mirror").string());
    run.playback = true;
    CHECK(!r::writes("/g", run));
}

TEST(wreck_contact_word) {
    // wreckcontact: WRECK CONTACT Revenge in the word's bit 13, latched and replayed with the rest, in any mode keeping the race
    // apart: records word bit 39, "-wreck-contact"
    namespace r = b3replay::records;
    CHECK(kGameOptWreck == 8192u && (kGameOptWreck & kGameOptWord) == kGameOptWreck);
    CHECK(game_options_entry("8192") == 8192u && game_options_entry("8193") == 8193u);
    CHECK(game_options_normal(kGameOptWreck | 0x1000u) == kGameOptWreck);   // (Full still needs the Crashbreaker)
    CHECK(game_options_record_bits(kGameOptWreck, false) == kGameOptWreck && game_options_record_bits(kGameOptWreck, true) == kGameOptWreck);
    CHECK(game_options_record_bits(0, false) == 0);
    CHECK(game_options_record_word(0, kGameOptWreck) == (0x8002u | kWreckRecordBit));
    CHECK(r::options_folder(game_options_record_word(0, kGameOptWreck)) == "options-wreck-contact");
    CHECK(r::options_folder(game_options_record_word(0, kGameOptMirror | kGameOptWreck)) == "options-mirror-wreck-contact");
    CHECK(game_options_name(kGameOptWreck) == "WRECK CONTACT Revenge");
    CHECK(game_options_name(kGameOptWreck | kGameOptMirror) == "MIRROR MODE + WRECK CONTACT Revenge");
    GameOptionLatch l;
    CHECK(l.step(true, kGameOptWreck) && l.latched() == kGameOptWreck);
    CHECK(!l.step(true, 0) && l.latched() == kGameOptWreck);   // (a change applies from the next race)
}

TEST(nemesis_aggression_word) {
    // nemesisagg: NEMESIS AGGRESSION in the word's bit 14, latched and replayed with the rest, keeping the race apart in any
    // mode: records word bit 40, "-nemesis-aggression"
    namespace r = b3replay::records;
    CHECK(kGameOptNemesisAgg == 16384u && (kGameOptNemesisAgg & kGameOptWord) == kGameOptNemesisAgg);
    CHECK(game_options_entry("16384") == 16384u && game_options_entry("24576") == 24576u);   // (with WRECK CONTACT)
    CHECK(game_options_record_bits(kGameOptNemesisAgg, false) == kGameOptNemesisAgg && game_options_record_bits(kGameOptNemesisAgg, true) == kGameOptNemesisAgg);
    CHECK(game_options_record_word(0, kGameOptNemesisAgg) == (0x8002u | kNemesisAggRecordBit));
    CHECK(r::options_folder(game_options_record_word(0, kGameOptNemesisAgg)) == "options-nemesis-aggression");
    CHECK(r::options_folder(game_options_record_word(0, kGameOptWreck | kGameOptNemesisAgg)) == "options-wreck-contact-nemesis-aggression");
    CHECK(game_options_name(kGameOptNemesisAgg) == "NEMESIS AGGRESSION");
    CHECK(game_options_name(kGameOptMirror | kGameOptNemesisAgg) == "MIRROR MODE + NEMESIS AGGRESSION");
    GameOptionLatch l;
    CHECK(l.step(true, kGameOptNemesisAgg) && l.latched() == kGameOptNemesisAgg);
    CHECK(!l.step(true, 0) && l.latched() == kGameOptNemesisAgg);   // (a change applies from the next race)
}

TEST(traffic_boom_word) {
    // trafficboom: bit 15 CRASHING MASS, 16..17 TRAFFIC EXPLOSIONS, 18..19 BLAST CATCHES RIVALS (with it on), 20 TIERS; latched
    // and replayed with the rest; records word bits 41..43; CRASHING MASS / TRAFFIC EXPLOSIONS not in Crash mode, TIERS only
    // where a Crashbreaker goes off
    namespace r = b3replay::records;
    CHECK(kGameOptCrashMass == 0x8000u && kGameOptBlastMask == 0x30000u && kGameOptRivalsMask == 0xC0000u && kGameOptTiers == 0x100000u);
    CHECK((kGameOptBoomAll & kGameOptWord) == kGameOptBoomAll && (kGameOptBoomAll & 0x7FFFu) == 0);   // (above the older bits)
    CHECK(game_options_entry("2097151") == game_options_normal(0x1FFFFFu) && game_options_entry("2097152") == (1u << 21));   // (aiopts: bit 21)
    // BLAST CATCHES RIVALS only with TRAFFIC EXPLOSIONS on; its fourth value is none of its own
    CHECK(game_options_normal(1u << kGameOptRivalsShift) == 0u);
    CHECK(game_options_normal(1u << kGameOptBlastShift | 2u << kGameOptRivalsShift) == (1u << kGameOptBlastShift | 2u << kGameOptRivalsShift));
    CHECK(game_options_normal(1u << kGameOptBlastShift | 3u << kGameOptRivalsShift) == 1u << kGameOptBlastShift);
    const unsigned blasts = 3u << kGameOptBlastShift;
    CHECK(game_options_record_bits(kGameOptCrashMass | blasts, false) == (kGameOptCrashMass | blasts));
    CHECK(game_options_record_bits(kGameOptCrashMass | blasts, true) == 0u);   // (Crash mode: they do nothing there)
    CHECK(game_options_record_bits(kGameOptTiers, true) == kGameOptTiers && game_options_record_bits(kGameOptTiers, false) == 0u);
    CHECK(game_options_record_bits(kGameOptTiers | kGameOptCrashbreaker, false) == (kGameOptTiers | kGameOptCrashbreaker));
    CHECK(game_options_record_word(0, kGameOptCrashMass) == (0x8002u | kCrashMassRecordBit));
    CHECK(r::options_folder(game_options_record_word(0, kGameOptCrashMass)) == "options-crashing-mass");
    CHECK(r::options_folder(game_options_record_word(0, 1u << kGameOptBlastShift)) == "options-traffic-explosions");
    CHECK(r::options_folder(game_options_record_word(0, kGameOptCrashbreaker | kGameOptTiers)) == "options-crashbreaker-crashbreaker-tiers");
    CHECK(r::options_folder(game_options_record_word(0, kGameOptCrashMass | blasts | kGameOptWreck)) ==
          "options-wreck-contact-crashing-mass-traffic-explosions");
    CHECK(game_options_name(kGameOptCrashMass) == "CRASHING MASS Revenge");
    CHECK(game_options_name(2u << kGameOptBlastShift | 1u << kGameOptRivalsShift) == "TRAFFIC EXPLOSIONS Hard hits (rivals always)");
    CHECK(game_options_name(kGameOptTiers) == "CRASHBREAKER TIERS");
    GameOptionLatch l;
    CHECK(l.step(true, kGameOptCrashMass | blasts) && l.latched() == (kGameOptCrashMass | blasts));
    CHECK(!l.step(true, 0) && l.latched() == (kGameOptCrashMass | blasts));   // (a change applies from the next race)
}

TEST(traffic_boom_rules) {
    // CRASHING MASS: by the driving mass, a car x1.5, a van x2, a lorry or bus x3
    CHECK(crash_mass_factor(1200.0f) == 1.5f && crash_mass_factor(1899.0f) == 1.5f && crash_mass_factor(2500.0f) == 2.0f);
    CHECK(crash_mass_factor(4000.0f) == 3.0f && crash_mass_factor(12000.0f) == 3.0f && crash_mass_factor(0.0f) == 1.0f);
    // TRAFFIC EXPLOSIONS: a checked car from kCheckedImpulse (Checked cars, Both), any wreck from kHardImpulse (Hard hits,
    // Both); the big blast from twice the threshold
    CHECK(boom_tier(BoomWhich::kOff, true, 1e9f) == BoomTier::kNone);
    CHECK(boom_tier(BoomWhich::kChecked, true, kCheckedImpulse) == BoomTier::kSmall);
    CHECK(boom_tier(BoomWhich::kChecked, true, kCheckedImpulse * kBigFactor) == BoomTier::kBig);
    CHECK(boom_tier(BoomWhich::kChecked, true, kCheckedImpulse * 0.99f) == BoomTier::kNone);
    CHECK(boom_tier(BoomWhich::kChecked, false, 1e9f) == BoomTier::kNone);   // (not checked: Hard hits' only)
    CHECK(boom_tier(BoomWhich::kHard, false, kHardImpulse) == BoomTier::kSmall && boom_tier(BoomWhich::kHard, true, kCheckedImpulse) == BoomTier::kNone);
    CHECK(boom_tier(BoomWhich::kBoth, true, kCheckedImpulse) == BoomTier::kSmall && boom_tier(BoomWhich::kBoth, false, kCheckedImpulse) == BoomTier::kNone);
    CHECK(boom_tier(BoomWhich::kBoth, false, kHardImpulse * kBigFactor) == BoomTier::kBig);
    CHECK(boom_radius(BoomTier::kBig) == 30.0f && boom_radius(BoomTier::kSmall) == 20.0f && boom_radius(BoomTier::kNone) == 0.0f);
    // the caps: a burst of kBoomBurst, kBoomGap apart, one more each kBoomRefill s; the free wreck slots
    BoomBudget b;
    CHECK(!b.take(1.0f, kBoomFreeSlots - 1));
    CHECK(b.take(1.0f, 64) && !b.take(1.1f, 64) && b.take(1.0f + kBoomGap, 64) && b.take(1.0f + 2 * kBoomGap, 64));
    CHECK(!b.take(1.0f + 3 * kBoomGap, 64));   // (the burst spent)
    CHECK(b.take(1.0f + 2 * kBoomGap + kBoomRefill, 64));   // (one back)
    CHECK(b.take(0.5f, 64));   // (a restart: the clock went back)
    {   // readfix (N5/N7): refused calls (no free slots, too soon) add no time twice -- after the burst, one more blast only
        // kBoomRefill after the last, however many wrecks ask for one meanwhile
        BoomBudget c;
        // the burst: 1/3 of a token left at 1.5 (the time between its blasts refilled), so the next one is due at 2.5
        CHECK(c.take(1.0f, 64) && c.take(1.25f, 64) && c.take(1.5f, 64));
        for (int k = 0; k < 12; ++k) CHECK(!c.take(1.6f + 0.02f * float(k), 0));   // a pile-up's hits, no slots free
        CHECK(!c.take(2.0f, 64));   // (counted twice, these hits had made a whole token by 2.0)
        for (int k = 0; k < 16; ++k) CHECK(!c.take(2.0f + 0.03f * float(k), 64));
        CHECK(c.take(2.51f, 64));   // one back at 2.5
    }
    // BLAST CATCHES RIVALS
    CHECK(!boom_catches_rivals(1u << kGameOptBlastShift) && !boom_catches_rivals(1u << kGameOptBlastShift | kGameOptCrashbreaker));
    CHECK(boom_catches_rivals(1u << kGameOptBlastShift | kGameOptCrashbreaker | kGameOptCrashFull));
    CHECK(boom_catches_rivals(1u << kGameOptBlastShift | 1u << kGameOptRivalsShift));
    CHECK(!boom_catches_rivals(1u << kGameOptBlastShift | 2u << kGameOptRivalsShift | kGameOptCrashbreaker | kGameOptCrashFull));
    // CRASHBREAKER TIERS by the crash's vehicles
    CHECK(breaker_tier(0) == BoomTier::kNone && breaker_tier(kTierSmallFrom - 1) == BoomTier::kNone);
    CHECK(breaker_tier(kTierSmallFrom) == BoomTier::kSmall && breaker_tier(kTierBigFrom - 1) == BoomTier::kSmall && breaker_tier(kTierBigFrom) == BoomTier::kBig);
}

}  // namespace

// readfix (N8): the race cars a blast puts in the 67-entry wreck list beside its own new wrecks
TEST(wreck_list_pick_room_and_nearest) {
    using b3native::wreck_list_pick;
    const std::vector<float> seven = {50.0f, 10.0f, 30.0f, 5.0f, 70.0f, 20.0f, 40.0f};
    // few wrecks, MORE RIVALS' 7 crashing rivals: all 7 (the blast can wreck only the 9 vehicles in its reach)
    CHECK(wreck_list_pick(2, 62, 9, seven) == std::vector<int>({0, 1, 2, 3, 4, 5, 6}));
    // the list nearly full and the blast able to fill every free slot: the room only, the nearest first, in list order
    CHECK(wreck_list_pick(60, 4, 30, seven) == std::vector<int>({1, 3, 5}));   // 67 - 60 - 4 = 3: 5, 10, 20 m
    CHECK(wreck_list_pick(64, 0, 30, seven) == std::vector<int>({1, 3, 5}));   // (no slot free: the blast adds no wreck)
    CHECK(wreck_list_pick(60, 10, 10, seven).empty());   // (the blast's own wrecks fill the list)
    // never past the 67: the list's count, the cars put in and what the blast can add (the wrecks listed and the slots
    // free are at most the 64 slots)
    bool within = true;
    for (int count = 0; count <= 64; ++count)
        for (unsigned free = 0; int(free) + count <= 64; ++free)
            for (unsigned reach : {0u, 1u, 3u, 9u, 40u, 200u}) {
                const int added = int(wreck_list_pick(count, free, reach, seven).size());
                within = within && count + added + int(std::min(free, reach)) <= 67 && added <= 7;
            }
    CHECK(within);
}

TEST(ai_options_word) {
    // aiopts (GitHub #26): bit 21 CATCH-UP Off, 22..23 RIVAL AGGRESSION, 24..25 RIVAL FIGHTS, 26..27 TRAFFIC MANNERS; latched and
    // replayed with the rest; records word bits 48..54 (each value its folder); the rivals' options not in Crash mode
    namespace r = b3replay::records;
    CHECK(kGameOptCatchupOff == 0x200000u && kGameOptAggrMask == 0xC00000u && kGameOptFightsMask == 0x3000000u && kGameOptMannersMask == 0xC000000u);
    CHECK((kGameOptAiAll & kGameOptWord) == kGameOptAiAll && (kGameOptAiAll & 0x1FFFFFu) == 0 && kGameOptWord == 0x0FFFFFFFu);
    CHECK(game_options_entry("268435455") == game_options_normal(0x0FFFFFFFu) && game_options_entry("268435456") == 0u);
    CHECK(game_options_entry("2097152") == kGameOptCatchupOff);
    // RIVAL FIGHTS' fourth value is none of its own; KAMIKAZE TRAFFIC wins over TRAFFIC MANNERS
    CHECK(game_options_normal(3u << kGameOptFightsShift) == 0u && game_options_normal(kFightsMore << kGameOptFightsShift) == (kFightsMore << kGameOptFightsShift));
    CHECK(game_options_normal(kPartyKamikaze | kMannersPolite << kGameOptMannersShift) == kPartyKamikaze);
    CHECK(game_options_normal(kMannersPoliteLanes << kGameOptMannersShift) == (kMannersPoliteLanes << kGameOptMannersShift));
    const unsigned all = kGameOptCatchupOff | kAggrHigh << kGameOptAggrShift | kFightsOff << kGameOptFightsShift | kMannersOff << kGameOptMannersShift;
    CHECK(game_options_aggression(all) == kAggrHigh && game_options_fights(all) == kFightsOff && game_options_manners(all) == kMannersOff);
    CHECK(game_options_record_bits(all, false) == all);
    CHECK(game_options_record_bits(all, true) == (kMannersOff << kGameOptMannersShift));   // (Crash mode: no rivals; traffic there)
    CHECK(game_options_record_word(0, kGameOptCatchupOff) == (0x8002u | kCatchupRecordBit) && kCatchupRecordBit == 1ull << 48);
    CHECK((game_options_record_word(0, kGameOptAiAll) & ~std::uint64_t(0x8002u)) == kAiRecordMask);
    CHECK(r::options_folder(game_options_record_word(0, kGameOptCatchupOff)) == "options-no-catch-up");
    CHECK(r::options_folder(game_options_record_word(0, kAggrOff << kGameOptAggrShift)) == "options-rival-aggression-off");
    CHECK(r::options_folder(game_options_record_word(0, kAggrLow << kGameOptAggrShift)) == "options-rival-aggression-low");
    CHECK(r::options_folder(game_options_record_word(0, kAggrHigh << kGameOptAggrShift)) == "options-rival-aggression-high");
    CHECK(r::options_folder(game_options_record_word(0, kFightsOff << kGameOptFightsShift)) == "options-rival-fights-off");
    CHECK(r::options_folder(game_options_record_word(0, kFightsMore << kGameOptFightsShift)) == "options-rival-fights-more");
    CHECK(r::options_folder(game_options_record_word(0, kMannersOff << kGameOptMannersShift)) == "options-traffic-manners-off");
    CHECK(r::options_folder(game_options_record_word(0, kMannersPolite << kGameOptMannersShift)) == "options-traffic-manners-polite");
    CHECK(r::options_folder(game_options_record_word(0, kMannersPoliteLanes << kGameOptMannersShift)) == "options-traffic-manners-polite-lanes");
    CHECK(game_options_name(kGameOptCatchupOff) == "CATCH-UP Off");
    CHECK(game_options_name(all) == "CATCH-UP Off + RIVAL AGGRESSION High + RIVAL FIGHTS Off + TRAFFIC MANNERS Off");
    CHECK(game_options_name(kMannersPoliteLanes << kGameOptMannersShift) == "TRAFFIC MANNERS Polite, no lane changes");
    GameOptionLatch l;
    CHECK(l.step(true, all) && l.latched() == all);
    CHECK(!l.step(true, 0) && l.latched() == all);
    CHECK(l.step(false, 0) && l.latched() == 0u);
}

TEST(ai_option_rules) {
    // CATCH-UP Off: in range the Top speed; out of range the rival's schedule's slowest speed, ahead of you or behind alike
    CHECK(catchup_off_cap(true, 39.3f, 20.0f) == 39.3f);
    CHECK(catchup_off_cap(false, 39.3f, 20.0f) == 20.0f);
    // RIVAL AGGRESSION: the profile scaled and clamped; High starts at 0.5 at least; the rate not floored
    CHECK(scaled_aggression(0.8f, kAggrLow, true) == 0.4f && scaled_aggression(0.8f, kAggrHigh, true) == 1.0f);
    CHECK(scaled_aggression(0.2f, kAggrHigh, true) == 0.5f && scaled_aggression(0.1f, kAggrHigh, false) == 0.1f * 1.5f);
    CHECK(scaled_aggression(0.6f, kAiGame, true) == 0.6f && scaled_aggression(0.6f, kAggrOff, true) == 0.6f);
    CHECK(aggression_window(kAggrLow).ahead < 1.0f && aggression_window(kAggrLow).speed > 1.0f);
    CHECK(aggression_window(kAggrHigh).ahead > 1.0f && aggression_window(kAggrHigh).speed < 1.0f);
    CHECK(aggression_window(kAiGame).behind == 1.0f && aggression_window(kAiGame).ahead == 1.0f && aggression_window(kAiGame).speed == 1.0f);
    // RIVAL FIGHTS More: the nearest rival in the window, not itself, not a human, not crashing
    FightCandidate c[6];
    c[0].along = -5.0f;                                      // a human
    c[1].self = true, c[1].rival = true;
    c[2].rival = true, c[2].along = 30.0f;
    c[3].rival = true, c[3].along = -12.0f;
    c[4].rival = true, c[4].along = 2.0f, c[4].crashing = true;
    c[5].rival = true, c[5].along = 200.0f;                  // out of the window
    CHECK(fight_target(c, 6, 40.0f, 150.0f) == 3);
    CHECK(fight_target(c, 6, 10.0f, 150.0f) == 2);           // (12 m behind: outside a 10 m window)
    CHECK(fight_target(c, 2, 40.0f, 150.0f) == -1);
    // TRAFFIC MANNERS' lane changes: only Polite, no lane changes; only within 60 m; never a forced one
    CHECK(lane_change_blocked(kMannersPoliteLanes, 30.0f, false));
    CHECK(!lane_change_blocked(kMannersPoliteLanes, 30.0f, true) && !lane_change_blocked(kMannersPoliteLanes, 251.0f, false));
    CHECK(lane_change_blocked(kMannersPoliteLanes, 200.0f, false));   // (the game asks for its lane changes 150-250 m ahead)
    CHECK(!lane_change_blocked(kMannersPoliteLanes, -1.0f, false) && !lane_change_blocked(kMannersPolite, 30.0f, false));
}

TEST_MAIN("MIRROR MODE and CRASHBREAKER IN EVERY MODE (gameopts), the AI options (aiopts)")
