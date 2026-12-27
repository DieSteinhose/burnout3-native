// issues #42 / #20 (tools/native/dj_modes.h): DJ IN SINGLE EVENT and DJ TALKS' rules -- the game type the radio sees
// (World Tour's for a Single Event race outside Crash with the option on, else its own), the song position the mid-song
// break's test sees (0 with Between songs), and DJ TALKS' row value (Never whenever the game's own DJ option is off).
#include "test.h"

#define B3NATIVE_DJ_RULES_ONLY
#include "dj_modes.h"

namespace {

using b3native::DjRules;

TEST(single_event_type) {
    CHECK(DjRules::type_seen(1, true, false) == 0);    // Single Event, on, a race: as World Tour
    CHECK(DjRules::type_seen(1, true, true) == 1);     // a Crash event: the game's (the crash waits for the DJ)
    CHECK(DjRules::type_seen(1, false, false) == 1);   // off: the game's
    for (int t : {0, 2, 3}) CHECK(DjRules::type_seen(t, true, false) == t);   // World Tour, Multiplayer, Online: theirs
}

TEST(between_songs_position) {
    for (int p : {0, 5000, 19999, 20000, 180000}) {
        CHECK(DjRules::position_seen(p, 0) == p);       // Any time: the game's test (a break from 20 s into a song)
        CHECK(DjRules::position_seen(p, 1) == 0);       // Between songs: never 20 s in, so never a break
    }
}

TEST(talks_row_value) {
    CHECK(DjRules::row_value(0, true) == 0 && DjRules::row_value(1, true) == 1);
    CHECK(DjRules::row_value(0, false) == 2 && DjRules::row_value(1, false) == 2);   // the game's DJ off: Never
    CHECK(DjRules::row_value(7, true) == 0);
}

}  // namespace

TEST_MAIN("DJ IN SINGLE EVENT and DJ TALKS (issues #42 / #20: tools/native/dj_modes.h)")
