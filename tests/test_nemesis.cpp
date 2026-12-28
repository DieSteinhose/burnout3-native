// nemesis (tools/native/nemesis_rules.h): NEMESIS's rules -- who becomes the nemesis, how it is dethroned, the file, the
// renderer's word.
#include "test.h"

#include "nemesis_rules.h"

#include <string>

namespace {

using namespace b3native;
constexpr std::uint64_t kA = 0x77042838671E0800ull, kB = 0x1234ull, kC = 0xABCDull;

TEST(becomes_the_nemesis) {
    NemesisProfile p;
    CHECK(nemesis_took_you_down(p, kA) == NemesisEvent::kCounted && p.nemesis == kNemesisNone);   // once: not yet
    CHECK(nemesis_took_you_down(p, kA) == NemesisEvent::kBecame && p.nemesis == kA && p.beaten == 0);   // kNemesisBecome
    CHECK(nemesis_took_you_down(p, kA) == NemesisEvent::kCounted && p.downs[kA] == 3);
    // another model takes over only with strictly more
    for (int k = 0; k < 3; ++k) nemesis_took_you_down(p, kB);
    CHECK(p.nemesis == kA && p.downs[kB] == 3);
    CHECK(nemesis_took_you_down(p, kB) == NemesisEvent::kBecame && p.nemesis == kB);
    CHECK(nemesis_took_you_down(p, kNemesisNone) == NemesisEvent::kNone);
}

TEST(dethroned_after_three_takedowns) {
    NemesisProfile p;
    for (int k = 0; k < 4; ++k) nemesis_took_you_down(p, kA);
    for (int k = 0; k < 2; ++k) nemesis_took_you_down(p, kC);
    CHECK(p.nemesis == kA);
    CHECK(nemesis_you_took_down(p, kB) == NemesisEvent::kNone);   // not the nemesis: nothing
    CHECK(nemesis_you_took_down(p, kA) == NemesisEvent::kBeaten && p.beaten == 1);
    CHECK(nemesis_you_took_down(p, kA) == NemesisEvent::kBeaten && p.beaten == 2);
    CHECK(nemesis_you_took_down(p, kA) == NemesisEvent::kDethroned);
    CHECK(p.downs[kA] == 0 && p.nemesis == kC && p.beaten == 0);   // the next in line (2 downs) takes over
    for (int k = 0; k < 3; ++k) nemesis_you_took_down(p, kC);
    CHECK(p.nemesis == kNemesisNone);   // none left with kNemesisBecome
    CHECK(nemesis_leader(p) == kNemesisNone);
}

TEST(the_file) {
    NemesisFile f;
    NemesisProfile& p = f.profiles[{1, "Dwarf"}];
    for (int k = 0; k < 2; ++k) nemesis_took_you_down(p, kA);
    nemesis_took_you_down(p, kB);
    nemesis_you_took_down(p, kA);
    NemesisProfile& q = f.profiles[{2, "Two Words"}];
    nemesis_took_you_down(q, kC);
    f.other.push_back("x future line");
    const std::string t = nemesis_text(f);
    const NemesisFile g = nemesis_parse(t);
    CHECK(g.profiles.size() == 2 && g.other.size() == 1 && g.other[0] == "x future line");
    const NemesisProfile& gp = g.profiles.at({1, "Dwarf"});
    CHECK(gp.nemesis == kA && gp.beaten == 1 && gp.downs.at(kA) == 2 && gp.downs.at(kB) == 1);
    const NemesisProfile& gq = g.profiles.at({2, "Two Words"});   // a name with a space
    CHECK(gq.nemesis == kNemesisNone && gq.downs.at(kC) == 1);
    CHECK(nemesis_text(g) == t);   // read back, written the same
    CHECK(nemesis_parse("d 1 0 3 x\nn x y z\n\n").profiles.empty());   // a model 0 or a broken line: not read as counts
}

TEST(the_word) {
    CHECK(nemesis_word(-1, false) == 0 && nemesis_word_slot(0) == -1);
    CHECK(nemesis_word(2, false) == 3u << 2 && nemesis_word_slot(nemesis_word(2, true)) == 2);
    CHECK((nemesis_word(8, true) & ~(kNemesisSlotMask | kNemesisBanner)) == 0 && (nemesis_word(8, true) & kNemesisBanner));
    CHECK((nemesis_word(8, true) & 3u) == 0);   // (word 5's bits 0..1 are TRAFFIC CHECK's)
}

}  // namespace

TEST_MAIN("NEMESIS: the rules, the file, the renderer's word (nemesis)")
