// key_swaps.h: a key the screen took as another as it went down comes up the same way; the focus gone lets go of every
// swap (a key held as the focus went never comes up -- its swap must not take the next key-up of that key elsewhere)
#include "../src/b3replay/key_swaps.h"
#include "test.h"

using b3replay::KeySwaps;

TEST(a_swapped_key_comes_up_as_it_went_down) {
    KeySwaps k;
    CHECK(k.take(40, 7));        // (the title: Enter taken as Start)
    CHECK(k.up(40) == 7);        // (its key-up: Start's)
    CHECK(k.up(40) == 40);       // (the next Enter up: Enter's own)
    CHECK(k.up(41) == 41);       // (a key never taken: itself)
}

TEST(the_focus_gone_lets_go_of_every_swap) {
    KeySwaps k;
    CHECK(k.take(40, 7));        // (Enter down on the title, taken as Start -- then the focus goes: its key-up never comes)
    k.clear();
    CHECK(k.up(40) == 40);       // (the hub's next Enter up is Enter's: Cross let go, the next press a press)
}

TEST(four_at_most) {
    KeySwaps k;
    for (std::uint16_t i = 1; i <= 4; ++i) CHECK(k.take(i, 100));
    CHECK(!k.take(5, 100));      // (a fifth: left untranslated by the caller)
    CHECK(k.up(5) == 5 && k.up(3) == 100);
}

TEST_MAIN("key_swaps.h: a key taken as another, its key-up, the focus gone")
