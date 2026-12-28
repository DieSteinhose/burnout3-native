// records.h -- media1: where a run's Time Attack ghosts (ghost.h) and speedrun best times (speedrun.h) are read and
// written. Two kinds of run do not make the player's own records:
//   - a replay playing (native_play --replay passes --replay-playback): its laps and finishes are the recording's (a
//     friend's, perhaps), so nothing is written; the player's ghost is still read and shown;
//   - a run whose mod set changes gameplay (b3mod::changes_gameplay_any: a tuning preset, a code mod marked
//     gameplay = yes, a script mod that may write the game): its ghosts and times belong to that set, kept in a folder
//     of its own, "<ghosts or speedrun folder>/modded-<hash>" (docs/PLAYING.md §8; the hash: b3mod::gameplay_set_hash,
//     the gameplay-changing mods alone, so a texture mod added or moved keeps the folder). The plain game reads only
//     its folder's own files, so it never sees them; another gameplay mod or version starts afresh;
//   - raceopts: a SINGLE EVENT race with the SELECT OPTIONS page's TRAFFIC / LAPS / RIVALS not the game's
//     (tools/native/race_options.h; the record word in the 'HTD1' host record, hud.h HostRaceTime::options): its ghosts and
//     times go to a folder of those options, "<folder>/options-traffic-off-laps-5" (inside a mod set's folder when both);
//   - elim1: a SINGLE EVENT ELIMINATOR (tools/native/single_eliminator.h; the game sees a race, but its laps are the cars
//     less one): bit 14 of the same word, "<folder>/options-eliminator" (TRAFFIC / RIVALS after it when not the game's);
//   - heavyseries: a SINGLE EVENT race driven with a heavyweight (tools/native/heavy_race.h): bit 13 of the same word,
//     "<folder>/options-heavyweights" (one folder with the others, e.g. "options-heavyweights-traffic-off");
//   - gameopts: a race with PC SETTINGS > GAME > GAMEPLAY's MIRROR MODE (bit 11) or CRASHBREAKER IN EVERY MODE outside Crash
//     mode (bit 12) (tools/native/game_option_rules.h game_options_record_word): "<folder>/options-mirror",
//     "options-crashbreaker", one folder with the others (e.g. "options-heavyweights-mirror-traffic-off");
//   - rrparts1: a SINGLE EVENT Road Rage with ROAD RAGE PARTS (tools/native/road_rage_parts.h): bit 25, "-loose-parts".
//   - party1: a race with any of GAME > PARTY MODES (tools/native/party_modes.h): bit 24, "options-party".
//   - trafficcheck: a race with TRAFFIC CHECK (SELECT OPTIONS' row in Single Event, PC SETTINGS > GAME > GAMEPLAY's TRAFFIC
//     CHECK (2 PLAYERS) in two-player races; tools/native/traffic_check_rules.h traffic_check_record_word): bits 26-27 of
//     the same word, "-trafficcheck" (Revenge) or "-trafficcheck-extreme" (Extreme) after the other options in one folder
//     ("options-trafficcheck", "options-traffic-heavy-trafficcheck-extreme").
//   - trafficseries: a SINGLE EVENT race with a traffic vehicle as the player's car (tools/native/traffic_cars.h): bit 28,
//     "<folder>/options-trafficcars" (one folder with the others).
//   - customseries: a SINGLE EVENT race with an extra car (a player's car mod, the CUSTOM series) as the player's car
//     (tools/native/extra_cars.h): bit 29, "<folder>/options-extracars" (one folder with the others).
#ifndef B3REPLAY_RECORDS_H
#define B3REPLAY_RECORDS_H

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace b3replay::records {

struct Run {
    bool playback = false;      // a replay playing
    std::string gameplay_set;   // b3mod::gameplay_set_hash (16 hex); "": no mod changes gameplay
    std::uint64_t race_options = 0;   // raceopts: the race's record word (0: the game's own race; 64 bits since options3)
};

// raceopts: the folder of a race's options, from the race's records word (64 bits; bit 15 set: options; every owner of
// every bit: tests/test_bit_owners.cpp). raceopts (tools/native/race_choice.h RaceChoice::record_word): bits 0-1 TRAFFIC
// 0 Off / 1 Light / 2 Normal / 3 Heavy / 4 Busy / 5 Extreme (its third bit in bit 16), 2-5 LAPS (0 the track's), 6-8 ROAD
// RAGE's RIVALS (0 the game's); elim1: bit 9 TIMED ELIMINATION, bit 14 ELIMINATOR; gearbox: bit 10 MANUAL; gameopts: bit
// 11 MIRROR MODE, bit 12 CRASHBREAKER IN EVERY MODE; heavyseries: bit 13 HEAVYWEIGHTS; options3: 17 START standing, 18
// RIVAL STYLE Road Rage, 19 BURNOUT POINTS all, 20-22 ROAD RAGE's TIME LIMIT (1..4: 1, 2, 3, 5 minutes), 23 TRAFFIC
// PATTERN varied, 32-34 DEFORMATION (1 none, 2 50 %, 3 150 %, 4 200 %: tools/native/game_mods.h), 35-37 RIVALS' CARS
// (1..6 a class, 7 the player's car), 38 RIVALS' CARS Mixed (mixedrivals); party1: 24 PARTY MODES; rrparts1: 25 ROAD RAGE PARTS (loose parts); trafficcheck:
// 26-27 TRAFFIC CHECK (1 Revenge, 2 Extreme: traffic_check_rules.h); trafficseries: 28 TRAFFIC CARS; wreckcontact: 39 WRECK
// CONTACT Revenge (game_option_rules.h kWreckRecordBit); nemesisagg: 40 NEMESIS AGGRESSION (kNemesisAggRecordBit); trafficboom:
// 41 CRASHING MASS, 42 TRAFFIC EXPLOSIONS, 43 CRASHBREAKER TIERS (kCrashMassRecordBit, kBlastRecordBit, kTiersRecordBit); "" for 0
inline std::string options_folder(std::uint64_t w) {
    if (w >> 63) return "";   // extrascount: EXTRAS COUNT FOR PROGRESS on (tools/native/records_guard.h): the usual folders
    if (!(w & 0x8000u)) return "";
    const unsigned t = unsigned(w & 3u) | unsigned(w >> 16 & 1u) << 2, l = unsigned(w >> 2 & 15u), r = unsigned(w >> 6 & 7u),
                   m = unsigned(w >> 20 & 7u);
    static const char* const kTraffic[7] = {"off", "light", "normal", "heavy", "busy", "extreme", "bumper"};   // (bumper: 6)
    std::string s = "options";
    if (w & 0x4000u) s += "-eliminator";   // elim1
    if (w & 0x0200u) s += "-timed";        // elim1: TIMED ELIMINATION (raceopts' word bit 9)
    if (w & 0x2000u) s += "-heavyweights";   // heavyseries
    if (w & 0x0800u) s += "-mirror";          // gameopts
    if (w & 0x1000u) s += "-crashbreaker";
    if (w & 0x01000000ull) s += "-party";      // party1: any PARTY MODE (tools/native/party_modes.h; records word bit 24)
    if (w & 0x0400u) s += "-manual";       // gearbox: TRANSMISSION Manual (raceopts' word bit 10)
    if (w & 0x10000000u) s += "-trafficcars";   // trafficseries
    if (w & 0x20000000u) s += "-extracars";     // customseries
    if (w & 0x100000000000ull) s += "-custom-rivals";   // customrivals: RIVALS USE CUSTOM CARS (bit 44)
    if (t != 2 && t < 7) s += std::string("-traffic-") + kTraffic[t];
    if (l) s += "-laps-" + std::to_string(l);
    if (r) s += "-rivals-" + std::to_string(r);
    if (w & 0x20000u) s += "-standing-start";   // options3
    if (w & 0x40000u) s += "-roadrage-ai";
    if (w & 0x80000u) s += "-all-points";
    if (m >= 1 && m <= 4) { static const int kMin[5] = {0, 1, 2, 3, 5}; s += "-time-limit-" + std::to_string(kMin[m]); }
    if (w & 0x800000u) s += "-varied-traffic";
    if (w & 0x2000000u) s += "-loose-parts";   // rrparts1: ROAD RAGE PARTS (bit 25)
    if (const unsigned c = unsigned(w >> 35 & 7u); c >= 1 && c <= 7) {   // options3: RIVALS' CARS
        static const char* const kCars[8] = {"", "compact", "muscle", "coupe", "sports", "super", "heavyweights", "same"};
        s += std::string("-rival-cars-") + kCars[c];
    }
    if (w & 0x4000000000ull) s += "-rival-cars-mixed";   // mixedrivals: RIVALS' CARS Mixed (bit 38)
    if (w & 0x800000000000ull) s += "-mixed-traffic";    // mixedtraffic: TRAFFIC IN MIXED drew a traffic vehicle (bit 47)
    if (w & 0x200000000000ull) s += "-rival-cars-chosen";   // chooserivals: RIVALS' CARS Chosen (bit 45)
    if (w & 0x400000000000ull) s += "-unlock-everything";   // unlockall: UNLOCK EVERYTHING (bit 46)
    if (w & 0x80000000000000ull) s += "-gameplay-mods";      // gameplay mods (tools/native/mods_apart.h, bit 55)
    if (w & 0x8000000000ull) s += "-wreck-contact";      // wreckcontact: WRECK CONTACT Revenge (bit 39)
    if (w & 0x10000000000ull) s += "-nemesis-aggression";   // nemesisagg: NEMESIS AGGRESSION (bit 40)
    if (w & 0x20000000000ull) s += "-crashing-mass";        // trafficboom: CRASHING MASS Revenge (bit 41)
    if (w & 0x40000000000ull) s += "-traffic-explosions";   // trafficboom: TRAFFIC EXPLOSIONS (bit 42)
    if (w & 0x80000000000ull) s += "-crashbreaker-tiers";   // trafficboom: CRASHBREAKER TIERS (bit 43)
    // aiopts (GitHub #26): CATCH-UP Off (bit 48), RIVAL AGGRESSION (49..50), RIVAL FIGHTS (51..52), TRAFFIC MANNERS (53..54)
    if (w & 0x1000000000000ull) s += "-no-catch-up";
    if (const unsigned v = unsigned(w >> 49 & 3u)) s += v == 1 ? "-rival-aggression-off" : v == 2 ? "-rival-aggression-low" : "-rival-aggression-high";
    if (const unsigned v = unsigned(w >> 51 & 3u); v == 1 || v == 2) s += v == 1 ? "-rival-fights-off" : "-rival-fights-more";
    if (const unsigned v = unsigned(w >> 53 & 3u)) s += v == 1 ? "-traffic-manners-off" : v == 2 ? "-traffic-manners-polite" : "-traffic-manners-polite-lanes";
    if (const unsigned d = unsigned(w >> 32 & 7u); d >= 1 && d <= 4) {   // options3: DEFORMATION
        static const char* const kDeform[5] = {"", "none", "50", "150", "200"};
        s += std::string("-deformation-") + kDeform[d];
    }
    if (const unsigned k = unsigned(w >> 26 & 3u); k == 1 || k == 2)   // trafficcheck: TRAFFIC CHECK Revenge / Extreme
        s += k == 1 ? "-trafficcheck" : "-trafficcheck-extreme";
    return s;
}

// readfix (N17 / N18): the name an options word has on disk. Up to kDiskNameMax characters the word itself; past that
// (eight or more options: a folder name of 150-200 characters, and with the user folder in front a path past Windows'
// 260) its first groups up to kDiskPrefix characters, cut at a '-', then "-h" and a hash of the whole word (FNV-1a,
// 64 bits, 16 hex: the same name on Windows, Linux and macOS, so a records folder moved between them still matches).
// The full word goes into the folder's kWordFile (word_file_text), so the name stays readable
constexpr std::size_t kDiskNameMax = 80, kDiskPrefix = 40;
constexpr const char* kWordFile = "options.txt";
inline std::uint64_t word_hash(const std::string& w) {
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (const unsigned char c : w) { h ^= c; h *= 0x100000001B3ull; }
    return h;
}
inline std::string disk_name(const std::string& word) {
    if (word.size() <= kDiskNameMax) return word;
    std::size_t cut = word.rfind('-', kDiskPrefix);
    if (cut == std::string::npos || cut < 8) cut = kDiskPrefix;
    static const char* const kHex = "0123456789abcdef";
    std::string h(16, '0');
    std::uint64_t v = word_hash(word);
    for (int i = 15; i >= 0; --i, v >>= 4) h[std::size_t(i)] = kHex[v & 15u];
    return word.substr(0, cut) + "-h" + h;
}
inline std::string word_file_text(const std::string& word) {
    return "# Burnout 3 port: the race options this folder's best times and ghosts are kept for (its name is shortened)\n" + word + "\n";
}

// The folder the run reads from (and writes to, when it writes): `base` itself, or its set's folder. "" stays "".
// (readfix: the options' folder by its disk name)
inline std::string folder(const std::string& base, const Run& r) {
    if (base.empty()) return base;
    std::filesystem::path p(base);
    if (!r.gameplay_set.empty() && !(r.race_options >> 63)) p /= "modded-" + r.gameplay_set;   // (extrascount: counted)
    if (const std::string o = options_folder(r.race_options); !o.empty()) p /= disk_name(o);
    return p.string();
}
// readfix: the folder an earlier version used for these options when their word is longer than kDiskNameMax (its full
// word as the name; read beside folder(), never written or removed: an earlier version still finds its own); "" else
inline std::string old_folder(const std::string& base, const Run& r) {
    if (base.empty()) return base;
    const std::string o = options_folder(r.race_options);
    if (o.size() <= kDiskNameMax) return {};
    std::filesystem::path p(base);
    if (!r.gameplay_set.empty() && !(r.race_options >> 63)) p /= "modded-" + r.gameplay_set;
    p /= o;
    return p.string();
}
// readfix: the folder's word file written once (when there is none; only for a shortened name): true when it is there
inline bool write_word_file(const std::string& folder_path, const std::string& word) {
    if (folder_path.empty() || word.size() <= kDiskNameMax) return true;
    const std::filesystem::path f = std::filesystem::path(folder_path) / kWordFile;
    std::error_code ec;
    if (std::filesystem::exists(f, ec)) return true;
    std::filesystem::create_directories(f.parent_path(), ec);
    std::ofstream out(f, std::ios::binary | std::ios::trunc);   // (a note for the player: written plainly, no other file depends on it)
    out << word_file_text(word);
    return bool(out);
}
// readfix: an earlier version's long-named folder (old_folder) adopted into the short one: each of its files the short
// folder has no file of that name for copied over (never one written over, nothing removed or moved: the earlier version
// keeps its own); the word file written. The number copied (0: none, or no old folder)
inline int adopt_old(const std::string& old_dir, const std::string& new_dir, const std::string& word) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (old_dir.empty() || new_dir.empty() || !fs::is_directory(fs::path(old_dir), ec)) return 0;
    int n = 0;
    for (fs::directory_iterator it(fs::path(old_dir), ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path from = it->path();
        const std::string name = from.filename().string();
        if (!it->is_regular_file(ec) || name.size() < 2 || name.ends_with(".tmp")) continue;
        const fs::path to = fs::path(new_dir) / from.filename();
        std::error_code e2;
        if (fs::exists(to, e2) || e2) continue;
        fs::create_directories(fs::path(new_dir), e2);
        if (fs::copy_file(from, to, fs::copy_options::skip_existing, e2) && !e2) ++n;
    }
    if (n > 0) write_word_file(new_dir, word);
    return n;
}
// Whether the run writes its records at all (a folder given, and not a replay playing)
inline bool writes(const std::string& base, const Run& r) { return !base.empty() && !r.playback; }

}  // namespace b3replay::records

#endif
