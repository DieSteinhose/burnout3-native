// nemesis_rules.h -- NEMESIS (nemesis B, CAR > RIVALS; the idea is Zezacle's): the rival car that takes you down most
// becomes your nemesis, and stays one until you take it down often enough. The rules and the file, plain values only (the
// hooks: nemesis.h; the look: the renderer's), so the tests can hold them.
//
// Counted per profile: a save file (its slot) and the profile in it (its name, as the race car carries it: +0x1974). For
// each rival car model (its GtID, CB3RaceCar +0x1960) how often it took you down (`downs`); the nemesis is the model with
// the most, kBecome or more, and changes only when another one has strictly more. Each takedown of the nemesis by you
// counts (`beaten`); kDethrone of them dethrone it: its downs back to 0, the next in line (if any has kBecome) takes over.
// The file: nemesis.txt in the save folder, one line per (slot, profile, model) and one per profile's nemesis:
//   d <slot> <model hex> <downs> <profile name>
//   n <slot> <model hex> <beaten> <profile name>
// (the name last: it may hold spaces). Unknown lines are kept as they are.
#ifndef B3NATIVE_NEMESIS_RULES_H
#define B3NATIVE_NEMESIS_RULES_H

#include <cstdint>
#include <cstdio>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace b3native {

constexpr int kNemesisBecome = 2;    // takedowns of you before a model can be your nemesis
constexpr int kNemesisDethrone = 3;  // your takedowns of it that dethrone it
constexpr std::uint64_t kNemesisNone = 0;

struct NemesisProfile {
    std::map<std::uint64_t, int> downs;   // model -> times it took you down
    std::uint64_t nemesis = kNemesisNone;
    int beaten = 0;                       // your takedowns of the nemesis since it became one
};

// What a takedown changed (the log's words)
enum class NemesisEvent { kNone, kCounted, kBecame, kBeaten, kDethroned };

// The model with the most downs, kNemesisBecome or more (a tie: the lower id, so the choice is stable); none: kNemesisNone
inline std::uint64_t nemesis_leader(const NemesisProfile& p) {
    std::uint64_t best = kNemesisNone;
    int most = kNemesisBecome - 1;
    for (const auto& [m, n] : p.downs)
        if (n > most) { most = n; best = m; }
    return best;
}

// A rival of model `m` took you down
inline NemesisEvent nemesis_took_you_down(NemesisProfile& p, std::uint64_t m) {
    if (m == kNemesisNone) return NemesisEvent::kNone;
    ++p.downs[m];
    if (p.nemesis == m) return NemesisEvent::kCounted;
    const int cur = p.nemesis != kNemesisNone ? p.downs[p.nemesis] : 0;
    if (p.downs[m] >= kNemesisBecome && (p.nemesis == kNemesisNone || p.downs[m] > cur)) {
        p.nemesis = m;
        p.beaten = 0;
        return NemesisEvent::kBecame;
    }
    return NemesisEvent::kCounted;
}

// You took down a rival of model `m`
inline NemesisEvent nemesis_you_took_down(NemesisProfile& p, std::uint64_t m) {
    if (m == kNemesisNone || m != p.nemesis) return NemesisEvent::kNone;
    if (++p.beaten < kNemesisDethrone) return NemesisEvent::kBeaten;
    p.downs[m] = 0;   // dethroned: it starts again from nothing
    p.nemesis = kNemesisNone;
    p.beaten = 0;
    p.nemesis = nemesis_leader(p);
    return NemesisEvent::kDethroned;
}

// The file's contents: (slot, profile name) -> the profile's counts
using NemesisKey = std::pair<int, std::string>;
struct NemesisFile {
    std::map<NemesisKey, NemesisProfile> profiles;
    std::vector<std::string> other;   // lines this version does not read, kept
};

inline NemesisFile nemesis_parse(const std::string& text) {
    NemesisFile f;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        char kind = 0;
        int slot = 0, n = 0, used = 0;
        unsigned long long model = 0;
        if (std::sscanf(line.c_str(), "%c %d %llx %d %n", &kind, &slot, &model, &n, &used) == 4 && used > 0 && (kind == 'd' || kind == 'n') &&
            n >= 0 && model != 0) {
            NemesisProfile& p = f.profiles[{slot, line.substr(std::size_t(used))}];
            if (kind == 'd') p.downs[model] = n;
            else { p.nemesis = model; p.beaten = n; }
        } else {
            f.other.push_back(line);
        }
    }
    return f;
}

inline std::string nemesis_text(const NemesisFile& f) {
    std::string s;
    char b[64];
    for (const auto& [key, p] : f.profiles) {
        for (const auto& [m, n] : p.downs) {
            if (n <= 0) continue;
            std::snprintf(b, sizeof b, "d %d %llx %d ", key.first, static_cast<unsigned long long>(m), n);
            s += b + key.second + "\n";
        }
        if (p.nemesis != kNemesisNone) {
            std::snprintf(b, sizeof b, "n %d %llx %d ", key.first, static_cast<unsigned long long>(p.nemesis), p.beaten);
            s += b + key.second + "\n";
        }
    }
    for (const std::string& l : f.other) s += l + "\n";
    return s;
}

// HTD1 word 5 (gameview_native.h set_nemesis): bits 2..5 the nemesis's race car slot + 1 (0: none in this race; slots as
// the renderer's rivalpaint.h rival_slot: 2 + an AI car's index), bit 6 the race start's banner shown
constexpr unsigned kNemesisSlotShift = 2u, kNemesisSlotMask = 0xFu << kNemesisSlotShift, kNemesisBanner = 1u << 6;
inline unsigned nemesis_word(int slot, bool banner) {
    return (slot >= 0 && slot < 15 ? unsigned(slot + 1) << kNemesisSlotShift : 0u) | (banner ? kNemesisBanner : 0u);
}
inline int nemesis_word_slot(unsigned w) { return int((w & kNemesisSlotMask) >> kNemesisSlotShift) - 1; }

}  // namespace b3native

#endif
