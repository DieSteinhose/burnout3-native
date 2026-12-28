// nemesis.h -- NEMESIS (nemesis B; CAR > RIVALS: NEMESIS, off by default; the idea is Zezacle's): the counting, the race's
// nemesis and what the renderer is told (the rules and the file: nemesis_rules.h).
//
// What the game has [C traffic_check.h's reading of the takedowns]: a car that starts crashing has its CB3Score's
// UpdateTakeDownStats (0x157410: the score, the crash start's info) write the time (+0x1598 float[6], by the victim's index
// +0x19AC) and a flag (+0x15B0 byte[6]: 1 an Aftertouch takedown, else 0) into its aggressor's race car (CB3RaceCar): the
// aggressor's CalculateScoreForTakedowns awards the takedown from them. Ours: a port wrapper on UpdateTakeDownStats that
// compares every race car's table before and after the game's call: the entry it wrote names the aggressor and the victim.
// A rival (+0x1914 1) that takes player 1 (+0x1914 0, +0x27C0 0) down counts for its car model (+0x1960, the GtID); player 1
// taking a rival down counts against the nemesis. Memory reads only (the tables are the game's): the race and its records
// are the game's.
//
// Each VBlank (tick): in a race, the rival car of the nemesis's model (the first such, by slot) is told to the renderer
// (gameview_native set_nemesis: its slot, and the race start's banner through the intro, the countdown and player 1's first
// kBannerSeconds of race clock, or for kBannerVBlanks when a rival becomes the nemesis during a race); the counts are kept in
// nemesis.txt in the save folder, per save file (the active slot) and profile (the profile in play's name, CB3Profile
// *0x0051BF9C +0x008). A replay plays with the nemesis its header has ("nemesis": the model, 0 none) and counts nothing.
// B3NATIVE_NEMESIS=0: not installed. B3_NEMESIS_LOG=1: every count, and the race's rivals' models.
// B3_NEMESIS_TEST=<VBlank>:<y|t|n|o>[,...] (checks only; changes the race): a takedown through the game's own path (test_takedown).
// B3_NEMESIS_TEST_SEED=<slot> (checks only; scencheck): as a race's rivals first show, the profile's nemesis record (the
// one nemesis.txt seeded, its downs and run) is moved onto the model of the rival in that slot -- a nemesis really in the
// race whatever rivals the menus gave it (seed_from_slot).
#ifndef B3NATIVE_NEMESIS_H
#define B3NATIVE_NEMESIS_H

#include "b3port/fileio.h"   // saves160: read_text, replace_file
#include "save_store.h"       // saves160: progress_frozen
#include "b3host/call.h"
#include "b3host/host.h"
#include "b3host/split_array.h"
#include "hook_table.h"
#include "nemesis_rules.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace b3native {

class Nemesis {
public:
    static constexpr b3host::gaddr kUpdateTakeDownStats = 0x00157410u;   // CB3Score::UpdateTakeDownStats(score, info)
    static constexpr b3host::gaddr kWorld = 0x00522660u;
    static constexpr std::uint32_t kRaceCarCount = 0x12AD1Cu, kRaceCarList = 0x12AD28u;   // (game_options.h)
    static constexpr std::uint32_t kHitTime = 0x1598u, kHitBy = 0x15B0u, kIndex = 0x19ACu, kKind = 0x1914u, kPlayerIndex = 0x27C0u,
                                   kModel = 0x1960u;
    static constexpr b3host::gaddr kAiCars = 0x00652350u;   // AI car 0 (rivalpaint.h kRivalAiCars)
    static constexpr std::uint32_t kAiStride = 0x2460u;
    static constexpr int kMaxCars = 8, kBannerVBlanks = 300;   // (the banner: 5 s)
    static constexpr float kBannerSeconds = 5.0f;

    static bool requested() {
        const char* e = std::getenv("B3NATIVE_NEMESIS");
        return !(e && e[0] == '0' && e[1] == 0);
    }
    // `on`: the NEMESIS row (a replay: its entry); `replaying`: a replay plays (nothing counted, its header's nemesis);
    // `replay_model`: that nemesis; `publish`: the renderer's word (gameview_native set_nemesis)
    bool install(HookTable& hooks, std::function<bool()> on, std::function<bool()> replaying, std::function<std::uint64_t()> replay_model,
                 std::function<void(unsigned)> publish, std::filesystem::path saves_root, std::function<int()> active_slot) {
        on_ = std::move(on);
        replaying_ = std::move(replaying);
        replay_model_ = std::move(replay_model);
        publish_ = std::move(publish);
        root_ = std::move(saves_root);
        slot_ = std::move(active_slot);
        if (!hooks.has_row(kUpdateTakeDownStats) || !hooks.has_row(kAiCarPrepare) || !hooks.has_row(kGetAiMode)) return false;
        std::string error;
        std::vector<Hook> set = {{kUpdateTakeDownStats, HookLayer::kPort, &takedown, &next_},
                                 {kAiCarPrepare, HookLayer::kPort, &ai_prepare, &ai_prepare_},   // nemesisagg
                                 {kGetAiMode, HookLayer::kPort, &ai_mode, &ai_mode_}};
        if (stats_on() && hooks.has_row(kFindTarget) && hooks.has_row(kOnSlam)) {   // nemesisagg: the log's measures only
            set.push_back({kFindTarget, HookLayer::kPort, &find_target, &find_target_});
            set.push_back({kOnSlam, HookLayer::kPort, &on_slam, &on_slam_});
        }
        if (!hooks.install("port:nemesis", set, &error)) {
            std::fprintf(stderr, "nemesis: %s: NEMESIS off\n", error.c_str());
            return false;
        }
        instance() = this;
        return true;
    }
    // records6 (achievements.h: Payback, Grudge Match): the takedowns of the nemesis counted (beaten or dethroned) since the
    // start, and whether the race now under way has had the nemesis in it
    std::uint64_t nemesis_takedowns() const { return nemesis_takedowns_; }
    bool nemesis_in_race() const { return seen_ > 0; }
    // The model the race's nemesis is now (for the replay header): the profile's, none when the row is off
    std::uint64_t current() {
        if (!on_ || !on_()) return kNemesisNone;
        if (replaying_ && replaying_()) return replay_model_ ? replay_model_() : kNemesisNone;
        const NemesisProfile* p = profile(false);
        return p ? p->nemesis : kNemesisNone;
    }
    // Each VBlank: the nemesis's car in this race and the banner, to the renderer
    // `aggressive`: NEMESIS AGGRESSION (nemesisagg; the race's latched game options word, bit 14)
    void tick(std::uint64_t vblank = 0, bool aggressive = false) {
        using b3host::load;
        test_takedown(vblank);
        profile_name_ = profile_in_play();   // the profile in play (also before a race's cars are prepared: nemesisagg)
        aggressive_ = aggressive;
        const std::uint64_t want = current();
        int slot = -1;
        b3host::gaddr nemesis_car = 0;
        bool rivals = false;
        const int n = cars();
        for (int i = 0; i < n; ++i) {
            const b3host::gaddr c = car_at(i);
            if (!c || load<std::int32_t>(c + kKind) != 1) continue;
            rivals = true;
            if (want == kNemesisNone || load<std::uint64_t>(c + kModel) != want) continue;
            const int s = ai_slot(c);
            if (s >= 0 && (slot < 0 || s < slot)) { slot = s; nemesis_car = c; }
        }
        if (!rivals) {
            if (stats_on() && stats_.vblanks > 0) print_stats("the race is over");
            seen_ = 0; race_model_ = kNemesisNone; listed_ = false; aggression_told_ = false;
            hunter_car_ = 0; hunter_told_ = false; behaviour_ = 0; stats_ = Stats{};
        }
        static const bool log = [] { const char* e = std::getenv("B3_NEMESIS_LOG"); return e && *e == '1'; }();
        seed_from_slot(n, rivals);
        if (log && rivals && !listed_) {   // (the log: the race's rival models, once a race)
            listed_ = true;
            std::printf("nemesis: the race's rivals:");
            for (int i = 0; i < n; ++i)
                if (const b3host::gaddr c = car_at(i); c && load<std::int32_t>(c + kKind) == 1)
                    std::printf(" slot %d %016llX", ai_slot(c), static_cast<unsigned long long>(load<std::uint64_t>(c + kModel)));
            std::printf(" (profile %s)\n", profile_name_.c_str());
            std::fflush(stdout);
        }
        if (slot >= 0 && seen_ == 0) {
            seen_ = 1;
            became_at_ = race_model_ == kNemesisNone && just_became_ ? 1 : 0;   // (a rival that became the nemesis in this race)
            just_became_ = false;
            race_model_ = want;
            std::printf("nemesis: your nemesis is in this race (model %016llX, slot %d)\n", static_cast<unsigned long long>(want), slot);
            std::fflush(stdout);
        }
        if (slot >= 0) ++seen_;
        // the banner: through the race's intro and countdown and its first seconds (player 1's race clock, CB3RaceCar +0x10CC,
        // under kBannerSeconds), or for kBannerVBlanks when a rival becomes the nemesis in the race
        float clock = 1e9f;
        for (int i = 0; i < n; ++i)
            if (const b3host::gaddr c = car_at(i); c && player_one(c)) clock = load<float>(c + 0x10CCu);
        const bool banner = slot >= 0 && (clock < kBannerSeconds || (became_at_ > 0 && seen_ - became_at_ <= kBannerVBlanks));
        if (aggressive && nemesis_car && clock > 0.0f && clock < 1e8f) aggress(nemesis_car);   // nemesisagg (once the race runs)
        if (stats_on() && nemesis_car && clock > 0.0f && clock < 1e8f) measure(nemesis_car);
        if (log && nemesis_car && vblank % 600 == 0) {   // (the log: the nemesis's aggression and the race's measures, every 10 s)
            std::printf("nemesis: VBlank %llu: the nemesis's aggression %.3f (cap %.3f), AI mode %d\n", static_cast<unsigned long long>(vblank),
                        double(load<float>(nemesis_car + kAggression)), double(load<float>(nemesis_car + kAggressionCap)),
                        load<std::int32_t>(nemesis_car + kAiMode));
            if (stats_.vblanks > 0) print_stats("so far");
        }
        const unsigned w = nemesis_word(slot, banner);
        if (w != published_ && publish_) publish_(w);
        published_ = w;
    }

private:
    using Entry = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static Nemesis*& instance() { static Nemesis* p = nullptr; return p; }

    // nemesisagg: NEMESIS AGGRESSION. The game's rivals have an aggression (CB3AICar +0x23D0) that the game raises when they
    // are slammed (CB3Score::OnSlam -> CB3AICar::IncreaseAggression 0x141BC0: += the car's rate +0x23E0 * the amount, kept
    // at or under its cap +0x23E4) [C gen B3AICar.cpp]; CB3AIAggressionBehaviour reads it: FindTarget looks for a car to
    // attack (the nearest race car within 50 m) only at or over a threshold (0x01E755A4), and the attack's block and
    // give-up times scale with it. Ours: the nemesis's car raised to its cap through the game's own IncreaseAggression each
    // VBlank of the race, and the Road Rage AI mode for it alone (ai_prepare / ai_mode below); the other rivals as the game
    // made them
    static constexpr std::uint32_t kAggression = 0x23D0u, kAggressionRate = 0x23E0u, kAggressionCap = 0x23E4u, kAiMode = 0x2440u;
    // nemesisagg: the Road Rage AI for the nemesis's car alone. CB3AICar::Prepare (0x143CE0) sets the car's AI mode (+0x2440)
    // from the race logic's GetAIMode (CB3StageLogic 0x134340: 0 a race, 1 Road Rage's rivals) and then makes its driver's
    // profile from it (CB3AIDriver::GenerateProfile); with 1 the game's own AI hunts: FindTarget's window along the track
    // is lifted, StopAttacking chases again instead of waiting (state 2, not 5), CalcCatchupSpeed always catches up
    // (CB3AIDriver: the game's own speed target, not physics) [C gen units]. RACE's RIVAL STYLE Road Rage gives it to every
    // rival (race_options.h ai_mode); ours: GetAIMode answers 1 only while the nemesis's car is being prepared
    static constexpr b3host::gaddr kAiCarPrepare = 0x00143CE0u, kGetAiMode = 0x00134340u;
    static void ai_prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
        Nemesis* p = instance();
        const b3host::gaddr car = a.gpr[0].w[0] & 0x01FFFFFFu;
        const std::uint64_t want = p->aggressive_ ? p->current() : kNemesisNone;
        if (want != kNemesisNone && !p->hunter_car_ && b3host::load<std::uint64_t>(car + kModel) == want) p->hunter_car_ = car;
        p->preparing_ = car;
        p->ai_prepare_(a, r);
        p->preparing_ = 0;
        // (Prepare runs in stages, VBlank after VBlank; the AI mode is set, and the driver's profile made, in its last)
        if (want != kNemesisNone && car == p->hunter_car_ && !p->hunter_told_ && b3host::load<std::int32_t>(car + kAiMode) == 1) {
            p->hunter_told_ = true;
            std::printf("nemesis: NEMESIS AGGRESSION: the nemesis's car (race car %08X) drives as Road Rage's rivals do (AI mode 1)\n", car);
            std::fflush(stdout);
        }
    }
    static void ai_mode(const b3host::CallArgs& a, b3host::CallResult& r) {
        Nemesis* p = instance();
        p->ai_mode_(a, r);
        if (p->preparing_ && p->preparing_ == p->hunter_car_) {
            r.v0 = u_long128{};
            r.v0.w[0] = 1;
        }
    }
    b3host::gaddr hunter_car_ = 0, preparing_ = 0;
    bool aggressive_ = false, hunter_told_ = false;
    Entry ai_prepare_ = nullptr, ai_mode_ = nullptr;

    // nemesisagg (B3_NEMESIS_LOG=1, measures only): the nemesis's CB3AIAggressionBehaviour (FindTarget's `this`, its +0x44 the
    // car): +0x0 its state (0 idle, 1 approach, 2 chase again, 3 alongside, 4 slam, 5 wait, 6 swerve away, 7 block), +0x48
    // its target; CB3Score::OnSlam (0x155580, static: the slammer's physics, the slammed's, the impulse, a shunt) -- a
    // physics' +0x13F4 is its race car
    static constexpr b3host::gaddr kFindTarget = 0x0032FF80u, kOnSlam = 0x00155580u;
    static bool stats_on() { static const bool on = [] { const char* e = std::getenv("B3_NEMESIS_LOG"); return e && *e == '1'; }(); return on; }
    struct Stats { int vblanks = 0, within_20m = 0, attacking = 0, attacks = 0, slam_states = 0, slams_on_you = 0, your_slams = 0,
                   took_you = 0, you_took = 0, state = 0; };
    Stats stats_;
    b3host::gaddr behaviour_ = 0, stats_car_ = 0;
    Entry find_target_ = nullptr, on_slam_ = nullptr;
    static void find_target(const b3host::CallArgs& a, b3host::CallResult& r) {
        Nemesis* p = instance();
        p->find_target_(a, r);
        const b3host::gaddr b = a.gpr[0].w[0] & 0x01FFFFFFu;
        if (p->stats_car_ && (b3host::load<std::uint32_t>(b + 0x44u) & 0x01FFFFFFu) == p->stats_car_) p->behaviour_ = b;
    }
    static void on_slam(const b3host::CallArgs& a, b3host::CallResult& r) {
        Nemesis* p = instance();
        const b3host::gaddr c0 = b3host::load<std::uint32_t>((a.gpr[0].w[0] & 0x01FFFFFFu) + 0x13F4u) & 0x01FFFFFFu;
        const b3host::gaddr c1 = b3host::load<std::uint32_t>((a.gpr[1].w[0] & 0x01FFFFFFu) + 0x13F4u) & 0x01FFFFFFu;
        if (p->stats_car_ && c0 == p->stats_car_ && player_one(c1)) ++p->stats_.slams_on_you;
        if (p->stats_car_ && c1 == p->stats_car_ && player_one(c0)) ++p->stats_.your_slams;
        p->on_slam_(a, r);
    }
    void measure(b3host::gaddr car) {
        using b3host::load;
        stats_car_ = car;
        ++stats_.vblanks;
        b3host::gaddr me = 0;
        for (int i = 0, n = cars(); i < n; ++i)
            if (const b3host::gaddr c = car_at(i); c && player_one(c)) me = c;
        if (!me) return;
        float d = 0;
        for (std::uint32_t k = 0; k < 3; ++k) { const float x = load<float>(car + 0x30u + 4u * k) - load<float>(me + 0x30u + 4u * k); d += x * x; }
        if (d < 20.0f * 20.0f) ++stats_.within_20m;
        if (!behaviour_) return;
        const int st = load<std::int32_t>(behaviour_);
        const bool at_you = (load<std::uint32_t>(behaviour_ + 0x48u) & 0x01FFFFFFu) == me;
        if (at_you && st != 0 && st != 5) ++stats_.attacking;
        if (at_you && st != stats_.state) {
            if (stats_.state == 0 && st != 0) ++stats_.attacks;
            if (st == 4) ++stats_.slam_states;
        }
        stats_.state = st;
    }
    void print_stats(const char* when) {
        std::printf("nemesis: measures (%s): %d VBlanks; within 20 m of you %d; attacking you %d VBlanks, %d attacks, %d slam starts; "
                    "its slams on you %d, yours on it %d; it took you down %d, you took it down %d\n", when, stats_.vblanks, stats_.within_20m,
                    stats_.attacking, stats_.attacks, stats_.slam_states, stats_.slams_on_you, stats_.your_slams, stats_.took_you, stats_.you_took);
        std::fflush(stdout);
    }
    static constexpr b3host::gaddr kIncreaseAggression = 0x00141BC0u, kAttackThreshold = 0x01E755A4u;
    void aggress(b3host::gaddr car) {
        using b3host::load;
        const float before = load<float>(car + kAggression), rate = load<float>(car + kAggressionRate), cap = load<float>(car + kAggressionCap);
        if (before < cap && rate > 0.0f) b3host::call_guest<float>(kIncreaseAggression, car, (cap - before) / rate);
        if (!aggression_told_) {
            aggression_told_ = true;
            std::printf("nemesis: NEMESIS AGGRESSION: the nemesis (race car %08X) at aggression %.3f -> %.3f (rate %.3f, cap %.3f; "
                        "the game's attack threshold %.3f)\n", car, double(before), double(load<float>(car + kAggression)), double(rate),
                        double(cap), double(load<float>(kAttackThreshold)));
            std::fflush(stdout);
        }
    }
    bool aggression_told_ = false;

    // scencheck (checks only): B3_NEMESIS_TEST_SEED=<slot> -- at the first tick with rivals, the profile's nemesis record
    // moved onto the slot's rival's model (the record's model -> that one: its downs count and the nemesis itself)
    bool seeded_ = false;
    void seed_from_slot(int n, bool rivals) {
        using b3host::load;
        static const int want_slot = [] { const char* e = std::getenv("B3_NEMESIS_TEST_SEED"); return e && *e ? std::atoi(e) : -1; }();
        if (want_slot < 0 || seeded_ || !rivals) return;
        seeded_ = true;
        std::uint64_t model = kNemesisNone;
        for (int i = 0; i < n; ++i)
            if (const b3host::gaddr c = car_at(i); c && load<std::int32_t>(c + kKind) == 1 && ai_slot(c) == want_slot) model = load<std::uint64_t>(c + kModel);
        NemesisProfile* p = profile(false);
        if (model == kNemesisNone || !p || p->nemesis == kNemesisNone) {
            std::printf("nemesis: test seed: no rival in slot %d or no seeded nemesis: nothing moved\n", want_slot);
            return;
        }
        const std::uint64_t old = p->nemesis;
        if (old != model) {
            const auto it = p->downs.find(old);
            if (it != p->downs.end()) { p->downs[model] = it->second; p->downs.erase(old); }
            p->nemesis = model;
        }
        std::printf("nemesis: test seed: the nemesis moved from %016llX to slot %d's rival %016llX\n", static_cast<unsigned long long>(old),
                    want_slot, static_cast<unsigned long long>(model));
        std::fflush(stdout);
    }

    // A test aid: $B3_NEMESIS_TEST=<VBlank>:<y|t|n|o>[,...]: a takedown made through the game's own path at each VBlank of a race --
    // y: the rival nearest player 1 takes it down, t: player 1 takes that rival down; n: player 1 takes the nemesis's car down
    // (the profile's nemesis, the first of its model by slot), o: the nearest rival that is not the nemesis (scencheck). The victim's score is told the other
    // car hit it just now (CB3Score +0x528 float[6] by the car's place in the race car list, above gmrTakedownCollideTimeNoSlam, 0x004E14D8:
    // UpdateTakeDownStats' test) and its crash is started (StartRaceCarCrashing), so the game's UpdateTakeDownStats writes the
    // aggressor's table as for a real one.
    void test_takedown(std::uint64_t vblank) {
        using b3host::load;
        static std::vector<std::pair<std::uint64_t, char>> at = [] {
            std::vector<std::pair<std::uint64_t, char>> v;
            if (const char* e = std::getenv("B3_NEMESIS_TEST"))
                for (const char* q = e; *q;) {
                    char* end = nullptr;
                    const unsigned long long n = std::strtoull(q, &end, 10);
                    if (end == q || *end != ':' || !end[1]) break;
                    v.push_back({n, end[1]});
                    q = end + 2;
                    if (*q == ',') ++q;
                }
            return v;
        }();
        if (at.empty() || vblank < at.front().first) return;
        const char who = at.front().second;
        at.erase(at.begin());
        b3host::gaddr me = 0, rival = 0;
        int rival_at = -1, me_at = -1;   // (their places in the race car list: UpdateTakeDownStats' +0x528 index)
        float best = 1e30f;
        const int n = cars();
        for (int i = 0; i < n; ++i)
            if (const b3host::gaddr c = car_at(i); c && player_one(c)) { me = c; me_at = i; }
        if (!me) return;
        const std::uint64_t nem = (who == 'n' || who == 'o') ? current() : kNemesisNone;
        int nem_slot = 99;
        for (int i = 0; i < n; ++i) {
            const b3host::gaddr c = car_at(i);
            if (!c || load<std::int32_t>(c + kKind) != 1 || load<std::uint8_t>(c + 0x18EAu) != 0) continue;
            const bool is_nem = nem != kNemesisNone && load<std::uint64_t>(c + kModel) == nem;
            if (who == 'o' && is_nem) continue;
            if (who == 'n') {   // (the nemesis's car: the first of its model by slot, whatever the distance)
                if (is_nem && ai_slot(c) < nem_slot) { nem_slot = ai_slot(c); rival = c; rival_at = i; }
                continue;
            }
            float d = 0;
            for (std::uint32_t k = 0; k < 3; ++k) { const float x = load<float>(c + 0x30u + 4u * k) - load<float>(me + 0x30u + 4u * k); d += x * x; }
            if (d < best) { best = d; rival = c; rival_at = i; }
        }
        if (!rival) {
            if (who == 'n' || who == 'o') std::printf("nemesis: test at VBlank %llu: no %s in the race\n", static_cast<unsigned long long>(vblank), who == 'n' ? "nemesis car" : "other rival");
            return;
        }
        if (who == 'n') {
            float d = 0;
            for (std::uint32_t k = 0; k < 3; ++k) { const float x = load<float>(rival + 0x30u + 4u * k) - load<float>(me + 0x30u + 4u * k); d += x * x; }
            best = d;
        }
        const b3host::gaddr victim = who == 'y' ? me : rival, other = who == 'y' ? rival : me;
        const b3host::gaddr score = victim + 0x10C0u;   // (the race car's CB3Score, in it: score +0xC8 is the car)
        const b3host::gaddr vphys = load<std::uint32_t>(kWorld + 0x3C98Cu + 0x30u * load<std::uint8_t>(victim + kIndex)) & 0x01FFFFFFu;
        const b3host::gaddr ophys = load<std::uint32_t>(kWorld + 0x3C98Cu + 0x30u * load<std::uint8_t>(other + kIndex)) & 0x01FFFFFFu;
        if (!score || !vphys || !ophys) return;
        const int other_at = who == 'y' ? rival_at : me_at;
        b3host::store<float>(b3host::split::shadow_or_flat(score + 0x528u, 4, 6, std::size_t(other_at)), load<float>(0x004E14D8u) + 1.0f);
        std::printf("nemesis: test at VBlank %llu: %s (%.0f m apart)\n", static_cast<unsigned long long>(vblank),
                    who == 'y' ? "the nearest rival takes player 1 down" : who == 'n' ? "player 1 takes the nemesis's car down"
                    : who == 'o' ? "player 1 takes the nearest rival that is not the nemesis down" : "player 1 takes the nearest rival down",
                    double(std::sqrt(best)));
        b3host::call_guest<void>(0x001AF450u, 0x0055E948u, vphys, int(load<std::int32_t>(ophys + 0x218u)), 0u, 0u);
    }

    static int cars() { return std::min(b3host::load<std::int32_t>(kWorld + kRaceCarCount), kMaxCars); }
    static b3host::gaddr car_at(int i) {
        return b3host::load<std::uint32_t>(b3host::split::shadow_or_flat(kWorld + kRaceCarList, 4, 6, std::size_t(i))) & 0x01FFFFFFu;
    }
    static int ai_slot(b3host::gaddr c) {
        if (c < kAiCars || (c - kAiCars) % kAiStride != 0 || (c - kAiCars) / kAiStride >= 7) return -1;
        return 2 + int((c - kAiCars) / kAiStride);
    }
    static bool player_one(b3host::gaddr c) {
        return b3host::load<std::int32_t>(c + kKind) == 0 && b3host::load<std::int32_t>(c + kPlayerIndex) == 0;
    }
    // The profile in play: CB3Profile (*0x0051BF9C, the save's 0x49C-byte record) +0x008 its name, 9 UTF-16 units
    // [C save_stats.h; single_eliminator.h]; a race car's +0x1974 holds the rivals' names, the player's is empty
    static constexpr b3host::gaddr kProfilePtr = 0x0051BF9Cu;
    static std::string profile_in_play() {
        const b3host::gaddr pr = b3host::load<std::uint32_t>(kProfilePtr) & 0x01FFFFFFu;
        return pr ? name_at(pr + 8u, 9) : std::string("?");
    }
    static std::string name_at(b3host::gaddr at, std::uint32_t units) {
        std::string s;
        for (std::uint32_t k = 0; k < units; ++k) {
            const std::uint16_t u = b3host::load<std::uint16_t>(at + 2u * k);
            if (u == 0) break;
            s.push_back(u >= 0x20 && u < 0x7F ? char(u) : '?');
        }
        return s.empty() ? std::string("?") : s;
    }

    // The profile in play (the active save file, player 1's name in this race); `make`: made when not there yet
    NemesisProfile* profile(bool make) {
        load_file();
        if (profile_name_.empty()) return nullptr;
        const NemesisKey key{slot_ ? slot_() : 1, profile_name_};
        auto it = file_.profiles.find(key);
        if (it == file_.profiles.end()) {
            if (!make) return nullptr;
            it = file_.profiles.emplace(key, NemesisProfile{}).first;
        }
        return &it->second;
    }
    std::filesystem::path path() const { return root_ / "nemesis.txt"; }
    void load_file() {
        if (loaded_ || root_.empty()) return;
        std::string text;   // saves160 (L4): a file there that did not read is read again next time, never written over
        const b3io::ReadText got = b3io::read_text(path(), text);
        if (got == b3io::ReadText::kFailed) {
            if (!unread_told_) std::printf("nemesis: %s could not be read: the rivals are not saved until it reads\n", path().string().c_str());
            unread_told_ = true;
            return;
        }
        loaded_ = true;
        if (got == b3io::ReadText::kRead) file_ = nemesis_parse(text);
    }
    void save_file() {
        if (root_.empty() || !loaded_) return;   // (saves160 L4: not over a file that did not read)
        if (b3native::save::progress_frozen(slot_ ? slot_() : 1)) return;   // (saves160: a save imported in this session)
        std::error_code ec;
        std::filesystem::create_directories(root_, ec);
        b3io::replace_file(path(), nemesis_text(file_));   // (whole or not at all)
    }
    bool unread_told_ = false;

    // UpdateTakeDownStats(score, info): the game's call, then the entry it wrote in an aggressor's table
    static void takedown(const b3host::CallArgs& a, b3host::CallResult& r) {
        using b3host::load;
        Nemesis* p = instance();
        if (!p->on_ || !p->on_() || (p->replaying_ && p->replaying_())) {
            p->next_(a, r);
            return;
        }
        const int n = cars();
        struct Row { b3host::gaddr car; std::array<float, kMaxCars> t; std::array<std::uint8_t, kMaxCars> f; };
        std::vector<Row> before;
        for (int i = 0; i < n; ++i) {
            Row row{car_at(i), {}, {}};
            if (!row.car) continue;
            for (int k = 0; k < n; ++k) {
                row.t[std::size_t(k)] = load<float>(b3host::split::shadow_or_flat(row.car + kHitTime, 4, 6, std::size_t(k)));
                row.f[std::size_t(k)] = load<std::uint8_t>(b3host::split::shadow_or_flat(row.car + kHitBy, 1, 6, std::size_t(k)));
            }
            before.push_back(row);
        }
        p->next_(a, r);
        for (const Row& row : before)
            for (int k = 0; k < n; ++k) {
                const float t = load<float>(b3host::split::shadow_or_flat(row.car + kHitTime, 4, 6, std::size_t(k)));
                const std::uint8_t f = load<std::uint8_t>(b3host::split::shadow_or_flat(row.car + kHitBy, 1, 6, std::size_t(k)));
                // (the time written is the aggressor's clock; the flag +0x15B0 is 1 for an Aftertouch takedown only)
                if (t == row.t[std::size_t(k)] && f == row.f[std::size_t(k)]) continue;
                b3host::gaddr victim = 0;
                for (int i = 0; i < n && !victim; ++i)
                    if (const b3host::gaddr c = car_at(i); c && load<std::int8_t>(c + kIndex) == k) victim = c;
                if (victim && victim != row.car) p->counted(row.car, victim);
            }
    }

    void counted(b3host::gaddr aggressor, b3host::gaddr victim) {
        using b3host::load;
        static const bool log = [] { const char* e = std::getenv("B3_NEMESIS_LOG"); return e && *e == '1'; }();
        if (log)
            std::printf("nemesis: a takedown: race car %08X (kind %d) took %08X (kind %d) down\n", aggressor, load<std::int32_t>(aggressor + kKind),
                        victim, load<std::int32_t>(victim + kKind));
        const bool you_down = player_one(victim) && load<std::int32_t>(aggressor + kKind) == 1;
        const bool you_took = player_one(aggressor) && load<std::int32_t>(victim + kKind) == 1;
        if (stats_car_ && you_down && aggressor == stats_car_) ++stats_.took_you;   // (nemesisagg's measures)
        if (stats_car_ && you_took && victim == stats_car_) ++stats_.you_took;
        if (!you_down && !you_took) return;
        profile_name_ = profile_in_play();
        NemesisProfile* pr = profile(true);
        if (!pr) return;
        const std::uint64_t model = load<std::uint64_t>((you_down ? aggressor : victim) + kModel);
        const NemesisEvent e = you_down ? nemesis_took_you_down(*pr, model) : nemesis_you_took_down(*pr, model);
        if (e == NemesisEvent::kNone) return;
        if (e == NemesisEvent::kBecame || e == NemesisEvent::kDethroned) just_became_ = true;
        if (e == NemesisEvent::kBeaten || e == NemesisEvent::kDethroned) ++nemesis_takedowns_;   // records6
        save_file();
        const char* what = e == NemesisEvent::kBecame ? "is your nemesis now" : e == NemesisEvent::kBeaten ? "beaten by you"
                         : e == NemesisEvent::kDethroned ? "dethroned" : "took you down";
        if (log || e != NemesisEvent::kCounted)
            std::printf("nemesis: %s model %016llX %s (took you down %d times; nemesis %016llX, beaten %d)\n", profile_name_.c_str(),
                        static_cast<unsigned long long>(model), what, pr->downs[model], static_cast<unsigned long long>(pr->nemesis), pr->beaten);
        std::fflush(stdout);
    }

    std::function<bool()> on_, replaying_;
    std::function<std::uint64_t()> replay_model_;
    std::function<void(unsigned)> publish_;
    std::function<int()> slot_;
    std::filesystem::path root_;
    NemesisFile file_;
    bool loaded_ = false;
    std::string profile_name_;
    std::uint64_t race_model_ = kNemesisNone;
    int seen_ = 0, became_at_ = 0;
    bool listed_ = false, just_became_ = false;
    unsigned published_ = 0;
    std::uint64_t nemesis_takedowns_ = 0;   // records6
    Entry next_ = nullptr;
};

}  // namespace b3native

#endif
