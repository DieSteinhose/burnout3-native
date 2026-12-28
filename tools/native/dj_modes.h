// dj_modes.h -- issues #42 and #20 (PC SETTINGS > AUDIO > DJ; all the game's own by default): DJ IN SINGLE EVENT and
// DJ TALKS. Sound only: the DJ's lines and when they play; the race, the records and the save's progress are the game's.
//
// What the game does [C decomp asm]:
// - The radio (CB3SoundRadio D_01E7A888) runs the DJ from its Update 0x3FACC0, which calls the race intro 0x3F99F0 (one
//   line at the start of a race, the music stopped), the in-race sequencer 0x3F8C30 and the front end 0x3F9F70, all
//   through dispatch (gen/native/units/func_003FACC0.cpp: guest calls), so the port hooks here see every call.
// - The DJ talks only in World Tour: each of the three reads the game type D_01E900B4 (CB3MenuChoices +4: 0 World Tour,
//   1 Single Event, 2 Multiplayer, 3 Online) and keeps the DJ silent when it is not 0 (0x3F9A38, 0x3F8CAC, 0x3FA044),
//   beside its other gates: the game's own AUDIO > DJ option (radio +0x1AC, written only by EnableRadioDJ 0x3F8870 from
//   the options byte D_004F5079), two players, online, Crash mode.
// - In a race he talks before the first song (the music stopped), before each next song (the new song held until his
//   jingle and line are done: the last song's stream has reported its end, 0x3FC8C0 state 3 -> func_00385FE0, status 4
//   or 0), and in mid-song breaks: a timer (radio +0x190, 60-70 s of world time) whose expiry, when the song has played
//   20 s or more (func_003FC210, the song's position in ms, its only caller 0x3F8C30), suspends the song for a jingle and
//   a line and then resumes it. Nothing else (takedowns, crashes) makes him talk.
// - His random draws come from CGtSoundUtils::mRandom 0x4E2E78, which only the sound code and the scrape sparks'
//   renderer use (not traffic, AI or physics): with these options on, gameplay is unchanged; later song picks and
//   sparks' looks can differ.
//
// DJ IN SINGLE EVENT (ini `dj_single_event`, off by default): in a Single Event race (game type 1) that is not a Crash
// event, the intro and the sequencer see type 0 for their call (the type is put back after it), so the DJ talks as in
// World Tour. Not in the front end (its lines name the World Tour map's highlighted event), not in Crash events
// (CB3OfflineSingleCrashLogic::Update 0x393940 waits for the DJ's intro line before the crash starts: the event would
// start later), not in Multiplayer or Online. Single Event's routes are the retail ones (its variant forced to _V1), each
// with its TRACKS/<area>/<route>_V1/E_DJRACE.RWS: the port adds no route without one. The same idea as Nahelam's
// "Single Event DJ" PCSX2 patch (the same three branches; our own code, nothing of the patch's copied).
//
// DJ TALKS (ini `dj_timing`: 0 Any time, the game's; 1 Between songs): Between songs answers 0 for the song's position at
// the mid-song break's test, so every expiry only rolls the timer again: no break into a song. The lines before the race
// and between songs stay; those come only after the last song's stream has ended (and in the port the music's own stream
// is drained by then: docs, checked by a run). The row's third value, Never, is the game's own AUDIO > DJ option off
// (DRIVER DETAILS > SETTINGS): the row shows it whenever that option is off, and choosing it turns that option off the
// game's way (the options byte, then EnableRadioDJ on the radio, as the AUDIO page's apply does); Any time / Between songs
// turn it back on. The option is saved with the profile as when it is set in the game.
//
// B3NATIVE_DJ_LOG=1 logs the hooks' decisions (tests).
#ifndef B3NATIVE_DJ_MODES_H
#define B3NATIVE_DJ_MODES_H

#include <cstdint>

namespace b3native {

// The rules alone (no guest memory: tests/test_dj_modes.cpp)
struct DjRules {
    static constexpr int kWorldTour = 0, kSingleEvent = 1;
    // The game type the radio's race intro / sequencer should see: World Tour's for a Single Event race outside Crash
    // with the option on; else the type itself
    static int type_seen(int type, bool single_event_on, bool crash) {
        return single_event_on && type == kSingleEvent && !crash ? kWorldTour : type;
    }
    // The song position the mid-song break's test should see (ms): 0 with Between songs (no break), else the position
    static int position_seen(int position, int timing) { return timing == 1 ? 0 : position; }
    // The DJ TALKS row's value: 2 (Never) whenever the game's DJ option is off, else the timing setting (0 / 1)
    static int row_value(int timing, bool game_dj_on) { return game_dj_on ? (timing == 1 ? 1 : 0) : 2; }
};

}  // namespace b3native

#ifndef B3NATIVE_DJ_RULES_ONLY
#include "hook_table.h"
#include "b3host/host.h"
#include "b3host/call.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace b3native {

class DjModes {
public:
    using IntFn = int (*)();
    static constexpr b3host::gaddr kIntro = 0x003F99F0u, kSequencer = 0x003F8C30u, kSongPosition = 0x003FC210u;
    static constexpr b3host::gaddr kEnableDj = 0x003F8870u, kRadio = 0x01E7A888u, kGameType = 0x01E900B4u;
    static constexpr b3host::gaddr kDjOption = 0x004F5079u;   // the options' DJ byte (D_004F5040 +0x39; saved)
    static constexpr b3host::gaddr kGame = 0x004EE040u, kCrashCheck = 0x00131E40u;   // IsCrashMode(&gGame)

    // `single_event`, `timing`: the settings, read at every call (1 on / the timing 0 or 1)
    bool install(HookTable& hooks, IntFn single_event, IntFn timing) {
        single_event_ = single_event;
        timing_ = timing;
        const char* l = std::getenv("B3NATIVE_DJ_LOG");
        log_ = l && *l == '1';
        std::string error;
        std::vector<Hook> specs = {{kIntro, HookLayer::kPort, &intro, &next_intro_},
                                   {kSequencer, HookLayer::kPort, &sequencer, &next_sequencer_},
                                   {kSongPosition, HookLayer::kPort, &position, &next_position_},
                                   {kEnableDj, HookLayer::kPort, &enable, &next_enable_}};
        if (!hooks.install("port:dj_modes", specs, &error)) {
            std::fprintf(stderr, "dj_modes: %s\n", error.c_str());
            return false;
        }
        instance() = this;
        return true;
    }

    // DJ TALKS Never <-> the game's AUDIO > DJ option: its value now
    static bool game_dj_on() { return b3host::load<std::uint8_t>(kDjOption) != 0; }
    // The game has applied its DJ option once (its own EnableRadioDJ call at the options' load): the radio is there
    static bool ready() { return instance() && instance()->ready_; }
    // Sets the game's DJ option the way its AUDIO page's apply does (func_0021B4F0: the byte, then EnableRadioDJ); false
    // (nothing done) before ready()
    static bool set_game_dj(bool on) {
        if (!ready()) return false;
        b3host::store<std::uint8_t>(kDjOption, on ? 1 : 0);
        b3host::call_guest<void>(kEnableDj, kRadio, on ? 1 : 0);
        return true;
    }

private:
    static DjModes*& instance() { static DjModes* p = nullptr; return p; }
    static bool crash() { return (b3host::call_guest<int>(kCrashCheck, kGame) & 0xFF) != 0; }
    // the intro and the sequencer: World Tour's type for their call in a Single Event race (see the header)
    static void with_type(HookEntry next, const b3host::CallArgs& c, b3host::CallResult& r, const char* what) {
        DjModes& m = *instance();
        const int type = b3host::load<std::int32_t>(kGameType);
        const bool on = m.single_event_ && m.single_event_() == 1;
        const int seen = on && type == DjRules::kSingleEvent ? DjRules::type_seen(type, on, crash()) : type;
        if (seen == type) { next(c, r); return; }
        if (m.log_ && !m.said_) {
            std::printf("dj_modes: the DJ in this Single Event race (%s)\n", what);
            std::fflush(stdout);
            m.said_ = true;
        }
        b3host::store<std::int32_t>(kGameType, seen);
        next(c, r);
        b3host::store<std::int32_t>(kGameType, type);
    }
    static void intro(const b3host::CallArgs& c, b3host::CallResult& r) { with_type(instance()->next_intro_, c, r, "intro"); }
    static void sequencer(const b3host::CallArgs& c, b3host::CallResult& r) { with_type(instance()->next_sequencer_, c, r, "race"); }
    static void position(const b3host::CallArgs& c, b3host::CallResult& r) {
        DjModes& m = *instance();
        m.next_position_(c, r);
        const int timing = m.timing_ ? m.timing_() : 0;
        const int pos = static_cast<std::int32_t>(r.v0.w[0]);
        const int seen = DjRules::position_seen(pos, timing);
        if (seen == pos) return;
        if (m.log_ && pos >= 20000) {
            std::printf("dj_modes: a mid-song break held back (the song at %d ms)\n", pos);
            std::fflush(stdout);
        }
        r.v0.w[0] = static_cast<std::uint32_t>(seen);
        r.v0.w[1] = 0;
    }

    static void enable(const b3host::CallArgs& c, b3host::CallResult& r) {
        DjModes& m = *instance();
        m.next_enable_(c, r);
        m.ready_ = true;
    }

    HookEntry next_intro_ = nullptr, next_sequencer_ = nullptr, next_position_ = nullptr, next_enable_ = nullptr;
    IntFn single_event_ = nullptr, timing_ = nullptr;
    bool log_ = false, said_ = false, ready_ = false;
};

}  // namespace b3native
#endif
#endif
