// state_digest.h -- the behaviour golden's game-state digest (architecture audit §4.2, 2026-12-16): per game frame, a
// hash over a named list of the game's own structures -- what the player gets, not how the PS2 models produced it -- so
// a native replacement of a PS2 model, another compiler, another optimisation level or another OS can be proven to run
// the same game (tools/golden/behaviour_compare.sh). Additive: today's golden items are unchanged.
//
// THE LIST (one place, to be reviewed; every address cited from the code that already reads it):
//   (the key: the digest's own count of the game's ticks, by race -- TickSampler below)
//   random    CGtRandom {mnHigh, mnLow} 0x518680 (race_options.h kGameRandom: the game's random numbers)
//   timer     the world timer gWorld 0x522660 [0, 0x60) less worldtime's words              (scene_capture.cpp)
//   worldtime gWorld +0x1C the tick's delta time, +0x20 the world time (floats physics reads: B3RaceCarPhysics.cpp)
//   game      CB3Game's frame fields 0x51BA80 [0, 0x50)                                  (scene_capture.cpp)
//   cars      the race-car count gWorld+0x12AD1C; per race car (gameview.h race_car_slot 0..7): its matrix [0, 0x40),
//             velocity [0xB0, 0xC0) (+0xBC its speed: traffic_check.h kSpeed), its CB3Score +0x10C0 [0, 0x2D0)
//             (finish, race time, lap, lap times, laps: b3replay capture.cpp decode_score) and [0x18E0, 0x19A0) (the
//             crash state, +0x18EA crashed: scene_capture.cpp)
//   traffic   per traffic vehicle (gWorld+0x4DE0+0x127D0 + 0x180 v, v < 0xFE): its flags [0x170, 0x180) (+0x174 bit 0:
//             active) and, when active, its matrix [0x70, 0xB0)                       (scene_capture.cpp)
//   crashed   the physics-vehicle count 0x64517C and each one's matrix (*(ph + 0x204))  (scene_capture.cpp)
//   camera    the player viewports' RwFrame modelling matrices (graphics manager 0x665EC0 + 0x90, and + 0x130 player
//             2's in a split: RwCamera +0x58, its RwFrame +0x4, the matrix [0x10, 0x50))    (scene_capture.cpp)
//   crashmode CB3GameData gWorld+0x125B40 [0, 0x590) (Crash mode's junction state)     (b3replay capture.cpp decode_crash)
//   flow      (e, review: the front end) where the game is: the current stage's type (its vtable: the stage
//             0x51BA88), its stage logic's type (stage +0x1B4, its vtable: achievements.h), the menu's current page's
//             type (CB3MenuPageManager's current page 0x01E90430, its vtable: fast_load.h) and whether a message box
//             shows (0x01E8F36A: save_screens.h) -- types and flags, never the objects' addresses. Menus' tick counts may
//             change with a load's length, so tools/golden/tick_windows.py flow compares their sequence
// Excluded on purpose: pointers -- but only the fields the decomp names as pointers (vtables, typed pointer fields:
// each item's list of offsets below), hashed as 0, since a native allocator may place things elsewhere. No value is
// guessed to be a pointer (review: a value-range rule hid Crash mode's dollar totals and large scores). A pointer
// field not named yet is hashed as it is: equal while the guest's allocation is (it is, today); a replacement that
// moves allocations shows it as a difference, and it is named then. Also out: host time, render-only state (culling,
// LOD, per-draw scratch), audio and streaming positions.
#ifndef B3NATIVE_STATE_DIGEST_H
#define B3NATIVE_STATE_DIGEST_H

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

namespace b3native::state_digest {

constexpr std::uint32_t kFrameCount = 0x004E2A14u, kRandom = 0x00518680u, kGame = 0x0051BA80u, kWorld = 0x00522660u;
constexpr std::uint32_t kGraphics = 0x00665EC0u, kPhysicsCount = 0x0064517Cu, kMoreCars = 0x01D52500u, kMaxRaceCars = 8;
constexpr std::uint32_t kRamEnd = 0x02000000u;
constexpr std::uint32_t kMenuCurrentPage = 0x01E90430u, kMessageShown = 0x01E8F36Au;   // (fast_load.h, save_screens.h)

// guest memory as the digest reads it: `n` bytes at `a` into `out` (false: not readable)
using Read = std::function<bool(std::uint32_t a, void* out, std::uint32_t n)>;

inline std::uint32_t race_car_slot(std::uint32_t i) { return i < 6 ? kWorld + 0x12AD28u + 4 * i : kMoreCars + 4 * (i - 6); }

class Hasher {   // FNV-1a 64 over the bytes taken
public:
    void bytes(const void* p, std::size_t n) {
        const auto* b = static_cast<const std::uint8_t*>(p);
        for (std::size_t i = 0; i < n; ++i) h_ = (h_ ^ b[i]) * 0x100000001B3ull;
    }
    void u32(std::uint32_t w) { bytes(&w, 4); }
    std::uint64_t value() const { return h_; }
private:
    std::uint64_t h_ = 0xCBF29CE484222325ull;
};

// a range of bytes, the named pointer fields (offsets from `a`, 4 bytes each) as 0; an unreadable range counts as a marker
inline void take(const Read& rd, Hasher& h, std::uint32_t a, std::uint32_t n, std::initializer_list<std::uint32_t> pointers = {}) {
    std::vector<std::uint8_t> b(n);
    if (!rd(a, b.data(), n)) { h.u32(0xDEAD0000u); return; }
    for (std::uint32_t o : pointers)
        if (o + 4 <= n) std::memset(b.data() + o, 0, 4);
    h.bytes(b.data(), n);
}
inline std::uint32_t word(const Read& rd, std::uint32_t a) {
    std::uint32_t w = 0;
    return rd(a, &w, 4) ? w : 0;
}
inline bool in_ram(std::uint32_t a, std::uint32_t n) { return a >= 0x00100000u && a < kRamEnd && n <= kRamEnd - a; }

struct Item {
    const char* name;
    std::function<void(const Read&, Hasher&)> take;
};
inline const std::vector<Item>& items() {
    static const std::vector<Item> v = {
        {"random", [](const Read& rd, Hasher& h) { take(rd, h, kRandom, 8); }},
        // (f, review: the timer's words classified) gWorld +0x1C the tick's delta time and +0x20 the world time (floats:
        // physics, the AI and the sound read them -- B3RaceCarPhysics, B3AICarPhysics, CB3World::Update 0x19A550 hands the
        // delta to the physics manager): behaviour a new schedule must reproduce, in an item of their own so a change of
        // them is named; the rest of the timer's block as before
        {"timer", [](const Read& rd, Hasher& h) { take(rd, h, kWorld, 0x1C); take(rd, h, kWorld + 0x24u, 0x3C); }},
        {"worldtime", [](const Read& rd, Hasher& h) { take(rd, h, kWorld + 0x1Cu, 8); }},
        {"game", [](const Read& rd, Hasher& h) { take(rd, h, kGame, 0x50, {0x8}); }},   // (+0x8: the game, 0x51BA88)
        {"cars", [](const Read& rd, Hasher& h) {
             const std::uint32_t n = word(rd, kWorld + 0x12AD1Cu);
             h.u32(n);
             for (std::uint32_t i = 0; i < n && i < kMaxRaceCars; ++i) {
                 const std::uint32_t car = word(rd, race_car_slot(i));
                 if (!in_ram(car, 0x27D0)) { h.u32(0xC0FFEEu); continue; }
                 take(rd, h, car, 0x40);
                 take(rd, h, car + 0xB0, 0x10);
                 take(rd, h, car + 0x10C0, 0x2D0);
                 take(rd, h, car + 0x18E0, 0xC0, {0x30, 0x38});   // (+0x1910 a vtable, +0x1918 a pointer: CB3RaceCar.h)
             }
         }},
        {"traffic", [](const Read& rd, Hasher& h) {
             const std::uint32_t tv0 = kWorld + 0x4DE0u + 0x127D0u;
             for (std::uint32_t v = 0; v < 0xFE; ++v) {
                 const std::uint32_t tv = tv0 + 0x180u * v;
                 take(rd, h, tv + 0x170, 0x10);
                 std::uint8_t flags = 0;
                 if (rd(tv + 0x174, &flags, 1) && (flags & 1u)) take(rd, h, tv + 0x70, 0x40);
             }
         }},
        {"crashed", [](const Read& rd, Hasher& h) {
             const std::uint32_t n = word(rd, kPhysicsCount);
             h.u32(n);
             for (std::uint32_t k = 0; k < n && k < 67; ++k) {
                 const std::uint32_t ph = word(rd, kWorld + 0x122A10u + 4 * k);
                 const std::uint32_t m = in_ram(ph, 0x210) ? word(rd, ph + 0x204) : 0;
                 if (in_ram(m, 0x40)) take(rd, h, m, 0x40);
                 else h.u32(0xC0FFEEu);
             }
         }},
        {"camera", [](const Read& rd, Hasher& h) {
             // (f, review: player 2's too -- its viewport +0x130 in a two-player split, else as absent)
             for (std::uint32_t vp : {0x90u, 0x130u}) {
                 const std::uint32_t rwcam = word(rd, kGraphics + vp + 0x58u);
                 const std::uint32_t frame = in_ram(rwcam, 0xA0) ? word(rd, rwcam + 4) : 0;
                 if (in_ram(frame, 0x90)) take(rd, h, frame + 0x10, 0x40);
                 else h.u32(0xC0FFEEu);
             }
         }},
        {"crashmode", [](const Read& rd, Hasher& h) { take(rd, h, kWorld + 0x125B40u, 0x590, {0x56C}); }},   // (+0x56C a pointer: CB3GameData.h)
        {"flow", [](const Read& rd, Hasher& h) {
             auto vtable = [&rd](std::uint32_t obj) { obj &= 0x01FFFFFFu; return in_ram(obj, 4) ? word(rd, obj) : 0u; };
             const std::uint32_t stage = word(rd, kGame + 0x8u) & 0x01FFFFFFu;
             h.u32(vtable(stage));
             h.u32(in_ram(stage, 0x1B8) ? vtable(word(rd, stage + 0x1B4u)) : 0u);
             h.u32(vtable(word(rd, kMenuCurrentPage)));
             std::uint8_t msg = 0;
             rd(kMessageShown, &msg, 1);
             h.u32(msg);
         }},
    };
    return v;
}

// eu2p (two-player US + European): the state a cross-release session's two copies compare at each check -- every item
// but camera (the European STAGEHED.BIN frames the view otherwise: drawn only). Raw guest RAM cannot be compared there:
// the two discs' text, art and car meshes sit in it. The items are the behaviour golden's own (a European joiner's data
// with the host's damage rig gives every item but camera equal on every tick of race / takedown / crash / roadrage).
// The race cars' crash-state block holds a name in the game's text ([0x1974, 0x1994): CB3RaceCar pad_1974, UTF-16, e.g.
// "DRIVER" / "PILOTE": the language's word, drawn only), so a session's check takes the cars item without it (a
// French and an English copy otherwise differ there on every race tick, and nowhere else: measured for eudisc).
inline void session_cars(const Read& rd, Hasher& h) {
    const std::uint32_t n = word(rd, kWorld + 0x12AD1Cu);
    h.u32(n);
    for (std::uint32_t i = 0; i < n && i < kMaxRaceCars; ++i) {
        const std::uint32_t car = word(rd, race_car_slot(i));
        if (!in_ram(car, 0x27D0)) { h.u32(0xC0FFEEu); continue; }
        take(rd, h, car, 0x40);
        take(rd, h, car + 0xB0, 0x10);
        take(rd, h, car + 0x10C0, 0x2D0);
        take(rd, h, car + 0x18E0, 0xC0, {0x30, 0x38, 0x94, 0x98, 0x9C, 0xA0, 0xA4, 0xA8, 0xAC, 0xB0});
    }
}
inline std::uint64_t behaviour_hash(const Read& rd) {
    Hasher all;
    for (const Item& it : items()) {
        if (std::strcmp(it.name, "camera") == 0) continue;
        Hasher h;
        if (std::strcmp(it.name, "cars") == 0) session_cars(rd, h);
        else it.take(rd, h);
        const std::uint64_t x = h.value();
        all.bytes(&x, 8);
    }
    return all.value();
}

// one tick's line: "<segment> t<tick> v<vblank> all=<h> <item>=<h> ..." (16 hex digits each; `all` over the items'
// hashes; the VBlank is the mechanism's, never compared)
inline std::string state_line(const Read& rd, const std::string& key, std::uint64_t vblank) {
    std::string items_text;
    Hasher all;
    char b[48];
    for (const Item& it : items()) {
        Hasher h;
        it.take(rd, h);
        const std::uint64_t x = h.value();
        all.bytes(&x, 8);
        std::snprintf(b, sizeof b, " %s=%016llx", it.name, static_cast<unsigned long long>(x));
        items_text += b;
    }
    std::snprintf(b, sizeof b, " v%llu all=%016llx", static_cast<unsigned long long>(vblank), static_cast<unsigned long long>(all.value()));
    return key + b + items_text;
}

// The sampler (review: keyed by the game's own ticks, not a counter or the VBlank): called once at the end of
// each game tick (native_play: CB3Game::UpdatePostSimulation's exit, 0x131F90). It counts for itself: a race starts when
// the race-car count (gWorld+0x12AD1C) becomes non-zero, and ends when it is zero again; the ticks between races form
// segments of their own. The key "r<race> t<tick>" (or "s<segment> t<tick>") is the same whatever the mechanism, so a
// shorter load or a different VBlank grouping does not shift a race's lines.
class TickSampler {
public:
    std::string tick(const Read& rd, std::uint64_t vblank) {
        const bool racing = word(rd, kWorld + 0x12AD1Cu) != 0;
        if (!started_ || racing != racing_) {
            started_ = true;
            racing_ = racing;
            t_ = 0;
            ++(racing ? race_ : segment_);
        } else {
            ++t_;
        }
        if (const char* d = std::getenv("B3NATIVE_STATE_DUMP"); d && key() == d) dump(rd);   // (logsched, dev)
        race_stats(rd, racing);                                                                // (logsched, dev)
        return state_line(rd, key(), vblank);
    }
    // logsched (dev, B3NATIVE_RACE_STATS=<file>): per race, each car's finish, race time, laps done, lap times, takedowns
    // (CB3Score +0x68) and crashes (the crash flag car +0x18EA going on), and the traffic's active vehicles per tick;
    // appended to the file when the race ends or the run does
    struct RaceStats {
        bool on = false, open = false;
        std::string path;
        unsigned race = 0, ticks = 0;
        std::uint64_t traffic_sum = 0;
        std::uint32_t cars = 0;
        std::uint32_t crashes[kMaxRaceCars] = {};
        std::uint8_t was_crashed[kMaxRaceCars] = {};
        std::uint32_t finish[kMaxRaceCars] = {}, laps_done[kMaxRaceCars] = {}, takedowns[kMaxRaceCars] = {};
        float time[kMaxRaceCars] = {}, lap_times[kMaxRaceCars][8] = {};
    };
    static RaceStats& rs() {
        static RaceStats* x = [] {
            auto* r = new RaceStats;
            if (const char* e = std::getenv("B3NATIVE_RACE_STATS"); e && *e) { r->on = true; r->path = e; std::atexit([] { flush_race(); }); }
            return r;
        }();
        return *x;
    }
    static void flush_race() {
        RaceStats& r = rs();
        if (!r.open) return;
        r.open = false;
        std::FILE* f = std::fopen(r.path.c_str(), "a");
        if (!f) return;
        std::fprintf(f, "race %u ticks %u cars %u traffic_mean %.2f\n", r.race, r.ticks, r.cars, r.ticks ? double(r.traffic_sum) / r.ticks : 0.0);
        for (std::uint32_t i = 0; i < r.cars && i < kMaxRaceCars; ++i) {
            std::fprintf(f, "car %u finish %u time %.3f laps %u takedowns %u crashes %u laptimes", i, r.finish[i], double(r.time[i]),
                         r.laps_done[i], r.takedowns[i], r.crashes[i]);
            for (int k = 0; k < 8; ++k) std::fprintf(f, " %.3f", double(r.lap_times[i][k]));
            std::fprintf(f, "\n");
        }
        std::fclose(f);
    }
    void race_stats(const Read& rd, bool racing) {
        RaceStats& r = rs();
        if (!r.on) return;
        if (!racing) { flush_race(); return; }
        if (!r.open) { r = RaceStats{true, true, r.path, race_}; }
        ++r.ticks;
        r.cars = word(rd, kWorld + 0x12AD1Cu);
        for (std::uint32_t i = 0; i < r.cars && i < kMaxRaceCars; ++i) {
            const std::uint32_t car = word(rd, race_car_slot(i));
            if (!in_ram(car, 0x27D0)) continue;
            std::uint8_t c = 0;
            rd(car + 0x18EA, &c, 1);
            if (c && !r.was_crashed[i]) ++r.crashes[i];
            r.was_crashed[i] = c;
            const std::uint32_t sc = car + 0x10C0;
            r.finish[i] = word(rd, sc + 0x8);
            rd(sc + 0xC, &r.time[i], 4);
            r.laps_done[i] = word(rd, sc + 0x18);
            r.takedowns[i] = word(rd, sc + 0x68);
            rd(sc + 0x1C, r.lap_times[i], 32);
        }
        const std::uint32_t tv0 = kWorld + 0x4DE0u + 0x127D0u;
        for (std::uint32_t v = 0; v < 0xFE; ++v) {
            std::uint8_t flags = 0;
            if (rd(tv0 + 0x180u * v + 0x174, &flags, 1) && (flags & 1u)) ++r.traffic_sum;
        }
    }
    // logsched (dev, B3NATIVE_STATE_DUMP="<key>" and B3NATIVE_STATE_DUMP_FILE): the cars' and the timer's bytes at that tick
    static void dump(const Read& rd) {
        const char* path = std::getenv("B3NATIVE_STATE_DUMP_FILE");
        std::FILE* f = std::fopen(path && *path ? path : "state_dump.txt", "w");
        if (!f) return;
        auto hex = [&](const char* what, std::uint32_t a, std::uint32_t n) {
            std::vector<std::uint8_t> b(n);
            if (!rd(a, b.data(), n)) { std::fprintf(f, "%s %08X unreadable\n", what, a); return; }
            for (std::uint32_t o = 0; o < n; o += 16) {
                std::fprintf(f, "%s +%04X", what, o);
                for (std::uint32_t k = o; k < o + 16 && k < n; ++k) std::fprintf(f, " %02x", b[k]);
                std::fprintf(f, "\n");
            }
        };
        hex("timer", kWorld, 0x60);
        const std::uint32_t n = word(rd, kWorld + 0x12AD1Cu);
        for (std::uint32_t i = 0; i < n && i < kMaxRaceCars; ++i) {
            const std::uint32_t car = word(rd, race_car_slot(i));
            char w[32];
            std::snprintf(w, sizeof w, "car%u.m", i); hex(w, car, 0x40);
            std::snprintf(w, sizeof w, "car%u.v", i); hex(w, car + 0xB0, 0x10);
            std::snprintf(w, sizeof w, "car%u.s", i); hex(w, car + 0x10C0, 0x2D0);
            std::snprintf(w, sizeof w, "car%u.c", i); hex(w, car + 0x18E0, 0xC0);
        }
        std::fclose(f);
    }
    std::string key() const { return (racing_ ? "r" + std::to_string(race_) : "s" + std::to_string(segment_)) + " t" + std::to_string(t_); }
    // the tick in progress (a sound request's: the one after the last line; before the first, segment 1's tick 0)
    std::string next_key() const {
        if (!started_) return "s1 t0";
        return (racing_ ? "r" + std::to_string(race_) : "s" + std::to_string(segment_)) + " t" + std::to_string(t_ + 1);
    }
    bool racing() const { return racing_; }
    unsigned race() const { return race_; }
    unsigned ticks() const { return t_; }   // (since the segment began)
private:
    bool started_ = false, racing_ = false;
    unsigned race_ = 0, segment_ = 0, t_ = 0;
};

}  // namespace b3native::state_digest

#endif
