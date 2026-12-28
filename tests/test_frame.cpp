// the online screens' shared frame (include/b3settings/frame.h): the key strip's layout, its dimmed words, the now-playing slot
#include "b3settings/frame.h"
#include "test.h"

using namespace b3settings::frame;

TEST(keys_laid_from_both_ends) {
    // Esc Leave, X Options on the left; Start on the right (cap 20 wide, words 40 / 50 / 30)
    const auto at = lay_keys({{20, 40, false}, {20, 50, false}, {20, 30, true}}, 34, 612);
    CHECK(at.size() == 3);
    CHECK(at[0].x == 34 && at[0].word_x == 34 + 20 + 8);
    CHECK(at[1].x == at[0].word_x + 40 + 30 && at[1].word_x == at[1].x + 28);
    CHECK(at[2].x == 612 - 20 && at[2].word_x == 612 - 20 - 8 - 30);
}

// stage 2: five keys beside EA TRAX's corner -- the gaps narrow, then whole keys are left out, the last left one first;
// every key still drawn keeps its word (owner 2026-12-18: a prompt never loses its word while the popup shows)
TEST(keys_fit_a_narrow_strip) {
    const std::vector<KeyIn> k = {{30, 40, false}, {16, 60, false}, {30, 40, false}, {16, 70, false}, {40, 30, true}};
    const auto wide = lay_keys(k, 34, 612);
    for (const KeyAt& a : wide) CHECK(a.word && a.shown);
    CHECK(wide[1].x == 34 + 30 + 8 + 40 + 30);   // (as before when they fit)
    const auto narrow = lay_keys(k, 376, 612);
    CHECK(narrow[4].shown && narrow[4].word);    // (the right key kept, with its word)
    CHECK(!narrow[3].shown);                     // (the last left key the first left out)
    CHECK(narrow[0].shown && narrow[0].word);    // (the first left key kept)
    float lx = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        if (!narrow[i].shown) continue;
        CHECK(narrow[i].word);                   // (no key drawn without its word)
        lx = std::max(lx, narrow[i].word_x + k[i].word_w);
    }
    CHECK(lx + 16 <= narrow[4].word_x + 0.01f);   // (no overlap with the right side)
}

// never all of them: the first left key and the first right one stay (only their words go when even they cannot fit)
TEST(keys_never_all_left_out) {
    const std::vector<KeyIn> k = {{30, 90, false}, {16, 60, false}, {40, 120, true}, {20, 50, true}};
    const auto at = lay_keys(k, 400, 612);
    CHECK(at[0].shown && at[2].shown && !at[1].shown && !at[3].shown);
    const auto tiny = lay_keys(k, 560, 612);
    CHECK(tiny[0].shown && tiny[2].shown && !tiny[0].word);
}

// EA TRAX's popup where it lands: the 4:3 box; with the wide layout past 4:3, moved left by the added half width
TEST(song_corner_per_aspect) {
    const Corner c43 = song_corner(4.0f / 3.0f, true);
    CHECK(c43.x0 == 20 && c43.x1 == 362 && c43.y0 == 368);
    const Corner c169 = song_corner(16.0f / 9.0f, true);
    CHECK(c169.x1 > 255 - 0.01f && c169.x1 < 255.34f);       // (362 - 106.67)
    const Corner c219 = song_corner(64.0f / 27.0f, true);
    CHECK(c219.x1 > 113.0f && c219.x1 < 113.2f);              // (362 - 248.9)
    CHECK(song_corner(16.0f / 9.0f, false).x1 == 362);       // (the 4:3 layout: where the game has it)
    CHECK(song_corner(1.25f, true).x1 == 362);               // (narrower than 4:3: not moved)
}

// a dimmed word drops its reason before any key is left out (the hint line says why)
TEST(keys_shorten_a_dimmed_word_first) {
    CHECK(short_word("~Start: waiting for players") == "Start" && short_word("Start").empty() && short_word("~Start").empty());
    const std::vector<KeyIn> k = {{20, 40, false}, {20, 50, false}, {20, 60, false}, {30, 160, true, 40}};
    const auto at = lay_keys(k, 250, 612);   // (362 wide: 464 with the narrow gaps, 344 with the short word)
    for (const KeyAt& a : at) CHECK(a.shown && a.word);
    CHECK(at[3].short_word && !at[0].short_word);
    CHECK(at[3].word_x == 612 - 30 - 5 - 40);
}

TEST(a_word_not_available_now) {
    CHECK(dimmed("~Start: waiting for Max") && shown_word("~Start: waiting for Max") == "Start: waiting for Max");
    CHECK(!dimmed("Start") && shown_word("Start") == "Start" && !dimmed(""));
}

TEST(now_playing_around_a_change_only) {
    NowPlaying n;
    CHECK(n.alpha(0) == 0);
    n.set("Song", "Band", 10);
    CHECK(n.alpha(10) == 1 && n.alpha(10 + NowPlaying::kShowS - 0.1f) == 1);
    CHECK(n.alpha(10 + NowPlaying::kShowS + NowPlaying::kFadeS / 2) > 0.4f && n.alpha(10 + NowPlaying::kShowS + NowPlaying::kFadeS / 2) < 0.6f);
    CHECK(n.alpha(10 + NowPlaying::kShowS + NowPlaying::kFadeS) == 0);
    n.set("Song", "Band", 30);   // (the same song: not shown again)
    CHECK(n.alpha(30) == 0);
    n.set("Next", "Band", 40);   // (a new one: shown)
    CHECK(n.alpha(40) == 1);
    n.set("", "", 50);
    CHECK(n.alpha(50) == 0);
}

TEST_MAIN("the online screens' shared frame (key strip, now playing)")
