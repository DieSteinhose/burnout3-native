// extra_cars.h -- customseries (2026-11-22): players' car mods as extra cars, the CUSTOM series on SINGLE EVENT's SELECT
// CAR (after the traffic series). The rules and tables: extra_series.h; the SELECT CAR mechanics this follows: traffic_cars.h.
//
// Ours (port-layer wrappers, installed only when the folder has a usable car; each one is the game's call otherwise):
// - the vehicle list: one entry per extra car appended once the game has loaded PVEH/VLIST.BIN (CB3Game +0x2C660 set):
//   its GtID (XCUS/CARn), driveable, its donor's boost bar size and other values; carlist: when the game's own
//   list leaves too little room (a pack's VLIST.BIN), the entries the moment cannot need are left out for as long as
//   the extra cars are joined (extra_series.h vlist_leave_out), and the game's list is put back whole after;
// - GetClassFromID 0x251CB0: an extra car's class is its series (10); GetCarCount / GetCarID: series 10 lists the extra
//   cars (offered: SINGLE EVENT's SELECT CAR, as traffic_cars.h), class 9 none (as the disc's list has);
// - SELECT CAR's steps, arrows and "can go right": CUSTOM after the last series to its left (the traffic series' last, or
//   the carousel's own last); its name and the cars' names: string ids the game's lookup func_00271A00 never has
//   (kExtraStringBase), answered here; the small pictures and the race's pictures: the donor's;
// - the disc (platform_disc.h set_alias): PVEH/XCUS/CARn.BGV the car's file (with its donor's engine sound models added
//   when it has none, or appended in place of its own when it has no banks of its own and its models name waves its
//   donor's do not -- carsound, issue #38 --, cached under the user's data folder), .HWD / .LWD its own banks or its donor's;
// - AddEntry: a racing extra car's per-vehicle files register as its donor's (its handling); the rivals of an extra car
//   are race cars of its donor's class (RIVALS' CARS' own pick untouched: "Same as yours" gives them the extra car);
// - a race with an extra car as the player's car keeps no records (records_router.h; its progress counts); any request that
//   is not SINGLE EVENT's has an extra car of a choice slot replaced by its donor (they race in SINGLE EVENT only).
// - wtextra (1.4.1): EXTRAS > EXTRA CARS IN WORLD TOUR (set_world_tour_query): in World Tour's SELECT CAR (game type 0;
//   the page's Prepare with the event's class, func_00318F50 -> func_0042CFA0) each extra car is listed after the cars
//   of its donor's class (GetCarCount / GetCarID; GetClassFromID gives the donor's class in World Tour), always
//   available (a car the list has is unlocked); the vehicle list joins the class's extra cars (the first in folder order
//   when more than its room, the rest logged); the race's request (RequestNewGameMode) keeps the player's extra car
//   (the AI slots' are their donors) and prepares it as SINGLE EVENT's request does; World Tour's progress counts (the
//   profile's update, 0x136F30, untouched: its per-car slots take the race index, -1 for an extra car, so nothing of it
//   is stored) while its records are kept apart (records_guard, the apart folders) as in SINGLE EVENT.
// - custcars (1.6.0): EXTRAS > SELECT CAR's CUSTOM CARS IN THEIR SERIES (set_classes_query): in SINGLE EVENT's SELECT CAR
//   each CUSTOM car is listed in its donor's class series after the game's cars (extra_series.h extra_class_layout, made at
//   SELECT CAR's Prepare with the carousel's last class from its arguments), the rest of a class on "<CLASS> SERIES 2",
//   3, ... pages right after it, CUSTOM only for the classes not shown. While that SELECT CAR is up: GetClassFromID gives a
//   CUSTOM car the series it is listed in (so SELECT CAR's Prepare -- GetClassFromID, func_0042DF40's row, 0x42CFA0's
//   search -- opens on a remembered car wherever it is), GetCarCount / GetCarID add a class page's cars after the game's
//   own (counted with GetClassFromID the game's: raw_class_), every step, "can go right" and the arrows go over the
//   layout's order (a class to the next class: still the game's own step), the vehicle list joins the series stepped
//   onto, and the later pages' names are the game's class name and the page's number. With the row off: as before.
// B3_EXTRA_CARS ("player=XCUS/CAR1,rivals=XCUS/CAR1"): the race's cars set (tests).
#ifndef B3NATIVE_EXTRA_CARS_H
#define B3NATIVE_EXTRA_CARS_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "b3port/fileio.h"
#include "car_select.h"
#include "extra_series.h"
#include "hook_table.h"
#include "platform_disc.h"
#include "race_options.h"
#include "records_router.h"   // records1
#include "save_store.h"
#include "traffic_cars.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace b3native {

class ExtraCars {
public:
    // The cars of the two folders (custom_dir, beta_dir: extra_series.h extra_scan_all); each refused file is logged
    void scan(const std::filesystem::path& custom, const std::filesystem::path& beta);
    static std::filesystem::path custom_dir();   // B3_CUSTOM_CARS, else <user data>/cars/custom
    static std::filesystem::path beta_dir();     // B3_BETA_CARS, else <user data>/cars/beta (the launcher's import)
    // tsdonor (TrafficCars::set_extra_donors): an extra car's GtID -> its donor's (0: not an extra car), so the
    // Crashbreaker's radius / strength and the AI catch-up series are the donor's
    static std::uint64_t donor_of(std::uint64_t id);
    // paint3 (carousel_models.h chain_carousel_resolver): the model of SELECT CAR's row `i` of series `c` while offered
    // ("XCUSCAR1"), "" otherwise
    std::string thumb_model(int c, int i) const;
    const std::vector<ExtraCar>& cars() const { return cars_; }
    // "XCUS/CAR1=<hash16>;..." (the replay's entry): which file each slot is
    std::string entry() const;
    void set_series_query(std::function<bool()> f) { series_on_ = std::move(f); }
    // wtextra: EXTRA CARS IN WORLD TOUR on now (native_play: the EXTRAS word's bit, a replay's)
    void set_world_tour_query(std::function<bool()> f) { wt_on_ = std::move(f); }
    // customrivals: EXTRAS > RIVALS USE CUSTOM CARS on now (native_play: the EXTRAS word's bit, a replay's)
    void set_custom_rivals_query(std::function<bool()> f) { rivals_on_ = std::move(f); }
    // custcars: CUSTOM CARS IN THEIR SERIES on now (native_play: the EXTRAS word's bit, a replay's); read at SELECT CAR's Prepare
    void set_classes_query(std::function<bool()> f) { classes_on_ = std::move(f); }
    // custcars (native_play's log): with CUSTOM CARS IN THEIR SERIES on that SELECT CAR, row `row` of series `c` as the
    // carousel built it -- the extra car's page ("class 0", "class 0 page 2", "CUSTOM 1", "BETA 1") and folder entry; false
    // when the option is not on there (`*listed` false: on, but that row is no extra car)
    bool classes_shows(int c, int row, std::string* page, std::string* source, bool* listed) const;
    // SELECT CAR's Prepare under way (the game's fiber may yield inside it: the carousel's series and row set, its rows not
    // built yet -- native_play's log looks again after)
    bool preparing() const { return in_page_prepare_; }
    bool configure(const std::string& spec);   // B3_EXTRA_CARS (tests): player=, rivals=, seed=
    bool install(HookTable& hooks);
    void tick();                               // once a VBlank: whether the game has its vehicle list yet
    static bool racing();                      // a SINGLE EVENT or (wtextra) World Tour stage on now with an extra car as the player's car
    static bool racing_single();               // a SINGLE EVENT one
    // customrivals: a SINGLE EVENT or World Tour stage on now with an extra car in an AI slot and a game car as the
    // player's (with the player's own extra car the race is racing()'s)
    static bool rivals_racing();
    // review: each race request's extra cars, hashed from their files' bytes as the race takes them (not the
    // scan's cache): "XCUS/CAR43=<fnv>;..." ("" none). native_play records it with the replay and compares on playback.
    unsigned race_serial() const { return race_serial_; }
    const std::string& race_entry() const { return race_entry_; }
    struct Counts { std::uint64_t listed = 0, configs = 0, pictures = 0, names = 0, records_skipped = 0, profile_skipped = 0, demoted = 0; };
    const Counts& counts() const { return counts_; }

private:
    using Entry = void (*)(const b3host::CallArgs&, b3host::CallResult&);
    static ExtraCars*& instance() { static ExtraCars* p = nullptr; return p; }
    static std::string alias(const std::string& p);
    static void class_of(const b3host::CallArgs& a, b3host::CallResult& r);
    static void new_mode(const b3host::CallArgs& a, b3host::CallResult& r);
    static void request(const b3host::CallArgs& a, b3host::CallResult& r);
    static void add(const b3host::CallArgs& a, b3host::CallResult& r, Entry next);
    static void add_float(const b3host::CallArgs& a, b3host::CallResult& r) { add(a, r, instance()->add_float_); }
    static void add_int(const b3host::CallArgs& a, b3host::CallResult& r) { add(a, r, instance()->add_int_); }
    static void add_vector(const b3host::CallArgs& a, b3host::CallResult& r) { add(a, r, instance()->add_vector_); }
    static void car_picture(const b3host::CallArgs& a, b3host::CallResult& r);
    static void car_count(const b3host::CallArgs& a, b3host::CallResult& r);
    static void car_id(const b3host::CallArgs& a, b3host::CallResult& r);
    static void car_thumbnail(const b3host::CallArgs& a, b3host::CallResult& r);
    static void row_image(const b3host::CallArgs& a, b3host::CallResult& r);
    static void class_string(const b3host::CallArgs& a, b3host::CallResult& r);
    static void can_right(const b3host::CallArgs& a, b3host::CallResult& r);
    static void step_right(const b3host::CallArgs& a, b3host::CallResult& r);
    static void step_left(const b3host::CallArgs& a, b3host::CallResult& r);
    static void arrows(const b3host::CallArgs& a, b3host::CallResult& r);
    static void page_prepare(const b3host::CallArgs& a, b3host::CallResult& r);
    static void carousel_prepare(const b3host::CallArgs& a, b3host::CallResult& r);
    static void race_index(const b3host::CallArgs& a, b3host::CallResult& r);
    static void car_name(const b3host::CallArgs& a, b3host::CallResult& r);
    static void lookup(const b3host::CallArgs& a, b3host::CallResult& r);
    static void rivals(const b3host::CallArgs& a, b3host::CallResult& r);
    static void page_release(const b3host::CallArgs& a, b3host::CallResult& r);
    bool offered() const;
    // wtextra: World Tour's SELECT CAR listing the extra cars in their donors' classes (the option on, game type 0, the
    // page up or being prepared)
    bool wt_on() const { return ready_ && wt_on_ && wt_on_(); }
    bool wt_listing() const;
    int donor_class(int k) const { return traffic_class_of(cars_[std::size_t(k)].donor_cls.c_str()); }
    std::vector<int> wt_pool(int cls);         // the extra cars of class `cls` (9: every class) to join, in folder order
    std::vector<int> wt_joined(int cls) const; // the joined extra cars of class `cls`, in the list's order
    void wt_race();                            // the World Tour race's extra car (after its request)
    // customrivals: RIVALS USE CUSTOM CARS -- after the race's request (SINGLE EVENT: RIVALS' CARS' pick made; World Tour:
    // the event's cars), each AI slot of the stage record may take an extra car whose donor is of its car's class
    // (extra_series.h custom_rivals_draw); written to the stage record and the choices' slots
    void draw_rivals(bool world_tour);
    std::function<bool()> rivals_on_;
    bool rivals_drawn_ = false;                // customrivals: this request's draw placed an extra car (rivals_racing)
    void rivals_room();                        // a drawn rival the list has no room for: its donor (after list_base)
    int end_series() const;                    // the last series to the CUSTOM series' left
    // custcars: CUSTOM CARS IN THEIR SERIES (the layout made at SELECT CAR's Prepare; layout_on_ while that SELECT CAR is
    // SINGLE EVENT's with the row on)
    std::function<bool()> classes_on_;
    ExtraLayout layout_;
    bool layout_on_ = false;
    bool raw_class_ = false;                   // the game's own GetCarCount / GetCarID inside ours: GetClassFromID as before
    int target_series_ = -1;                   // the series a page's list is joined for (carlist's keep)
    ExtraClassSizes sizes_;                    // the game's list per class (read once it is loaded)
    std::vector<bool> listable_;               // per car: its donor is in the game's list
    std::map<std::u16string, b3host::gaddr> layout_texts_;   // the layout pages' names (by their text: a code's page changes)
    std::string layout_said_;
    bool classes_mode() const;                 // that SELECT CAR prepared or up now
    bool layout_series(int c) const { return layout_on_ && layout_.page(c) != nullptr; }
    std::vector<int> classes_order() const;    // its series in order (the traffic series offered now between)
    int classes_next(int c) const;
    int classes_prev(int c) const;
    void list_series(int s);                   // the vehicle list for series `s` (a class page's cars, a page's, none)
    std::vector<int> series_cars(int s) const; // the extra cars of series `s` past the game's own (layout)
    void make_layout(bool b264, bool b265);
    int next_series(int c) const { return extra_next_series(c, end_series(), order_); }
    int prev_series(int c) const { return extra_prev_series(c, end_series(), order_); }
    std::vector<int> order_;                   // carpacks: SELECT CAR's extra series in order (extra_series_order)
    std::string model_file(int k);
    std::u16string name_of(int k);
    void note(const std::string& s);

    std::vector<ExtraCar> cars_;
    std::vector<std::string> models_;          // per car: the host file the game reads ("" not made yet / not makeable)
    std::vector<bool> made_;
    std::vector<std::uint64_t> hashes_;
    Entry class_of_ = nullptr, new_mode_ = nullptr, request_ = nullptr, add_float_ = nullptr, add_int_ = nullptr;
    Entry add_vector_ = nullptr, car_picture_ = nullptr, car_count_ = nullptr, car_id_ = nullptr, car_thumbnail_ = nullptr;
    Entry row_image_ = nullptr, class_string_ = nullptr, can_right_ = nullptr, step_right_ = nullptr, step_left_ = nullptr;
    Entry arrows_ = nullptr, page_prepare_ = nullptr, carousel_prepare_ = nullptr, race_index_ = nullptr, car_name_ = nullptr;
    Entry lookup_ = nullptr, rivals_ = nullptr, release_ = nullptr;
    std::function<bool()> series_on_, wt_on_;
    bool wt_select_ = false;                   // wtextra: World Tour's SELECT CAR prepared with the option on
    bool wt_counted_ = false;                  // said once: an extra car's race counted for the profile (World Tour, SINGLE EVENT)
    std::int32_t game_count_[9] = {};          // wtextra: the game's own count of each class (the last GetCarCount)
    std::string force_player_, force_rivals_;
    std::vector<int> racing_;
    // The vehicle list's extra entries are there only while needed (SELECT CAR on CUSTOM / BETA, a race with an extra
    // car): the list one entry longer costs every GetCarCount / GetCarID walk EE time, so a player who never opens the
    // series plays on the disc's list, byte for byte and cycle for cycle (review, the golden-style RAM check)
    // carpacks: the cars joined to the list (indices into cars_): a page's (SELECT CAR on it) or a race's; the same set
    // again changes nothing, another one puts the disc's list back first. carlist: `page` -- SELECT CAR's page (else a
    // race's or a menu's): which of the game's entries may be left out when the list has no room (vlist_leave_out);
    // `tail`: how many of `cars` at its end are the remembered ones (listed before the page's last cars when even that
    // room is short)
    void list_set(const std::vector<int>& cars, bool page = false, std::size_t tail = 0);
    // review: the player's remembered car (the choices' slot: an extra car chosen before) stays in the list with
    // whatever is joined -- SELECT CAR on another page, stepped out of the series -- so nothing that shows it (the
    // following menus, SELECT CAR opening on it) ever looks up an id the list lacks (GetVehicleIndexFromID: 0, the first
    // car). A page's 20 and that one: the list's 21.
    std::vector<int> remembered() const;       // the remembered extra cars (kRemembered), each once
    void demote();                             // outside SINGLE EVENT: the slots' extra cars their donors (the player's kept)
    std::uint64_t kept_id_ = 0, kept_donor_ = 0;   // the player's extra car while another mode races its donor
    std::vector<int> with_player(const std::vector<int>& set, std::size_t* tail = nullptr) const;
    // The list's cars: `set` (a page, the race's cars, none) and the remembered ones (with_player); kept as the base the
    // list is rebuilt from when a remembered car changes (tick: a save restored, a choice confirmed)
    void list_base(std::vector<int> set, bool page = false, int series = -1) {
        base_ = std::move(set);
        base_page_ = page;
        base_series_ = series;   // (custcars: a class page's own race cars never left out)
        std::size_t tail = 0;
        const std::vector<int> all = with_player(base_, &tail);
        list_set(all, page, tail);
    }
    void list_page(int series) { list_base(extra_series_cars(cars_, series), true); }
    // carlist: SELECT CAR's page left (Release, Confirm's rivals, a race's request): a page's list that left out race
    // cars of the game's becomes a race's (the game's race cars all there)
    void page_off(const char* why);
    void list_off(bool check = true);   // (check: list_check's log; not between list_set's restore and its join)
    void list_check(const char* what);         // B3_EXTRA_CHECK=1: the game's own lookups of the joined set, logged
    std::vector<int> joined_;                  // the cars listed now (want_: those asked for)
    // no_room (1.6.0): the cars the list has no room for -- a SELECT CAR page's (its last plan's) and a race's (this
    // run's: such a car races as its donor) -- shown with extra_words' no_room after their names (lookup)
    std::vector<int> no_room_page_, no_room_race_;
    bool no_room(int k) const {
        return std::find(no_room_page_.begin(), no_room_page_.end(), k) != no_room_page_.end() ||
               std::find(no_room_race_.begin(), no_room_race_.end(), k) != no_room_race_.end();
    }
    std::vector<int> want_;
    bool want_page_ = false, base_page_ = false;
    std::vector<int> base_;
    int base_series_ = -1;
    // carlist: how many of the game's entries are left out now, and whether by a page's plan (race cars too); the program's
    // race cars and traffic vehicles (read once the list is loaded); World Tour's SELECT CAR's class
    int left_out_ = 0;
    bool page_left_ = false;
    std::vector<std::uint64_t> race_ids_, traffic_ids_;
    int wt_class_ = -1;
    std::vector<int> remembered_seen_;
    std::uint64_t seed_at_ = 0;                // B3_EXTRA_TEST_SEED (tests): "<VBlank>:<GtID name>:<slot mask>"
    std::string seed_car_;
    unsigned seed_mask_ = 0;
    unsigned race_serial_ = 0;
    std::string race_entry_;
    bool ready_ = false;                       // the game has its list (CB3Game +0x2C660); disc_count_ its entries
    std::int32_t disc_count_ = 0;
    std::vector<std::uint8_t> saved_;          // carlist: the list's block before list_set (kVlistBytes)
    bool listed_ = false, in_page_prepare_ = false, car_select_ = false, in_thumbnail_ = false;
    int name_index_ = -1;
    std::map<std::uint32_t, b3host::gaddr> texts_;   // string id -> its UTF-16 text in guest RAM
    std::map<std::string, b3host::gaddr> files_;     // a donor's config file name in guest RAM
    std::set<std::string> notes_;
    std::mutex m_;
    Counts counts_;
};

namespace extra_cars_detail {
constexpr b3host::gaddr kChoices = 0x01E900B0u;          // CB3MenuChoices: +4 game type, +0x30 player, +0x80 cars
constexpr b3host::gaddr kSelectCarChosen = 0x01E94EF8u;  // [C] SELECT CAR's chosen car (its confirm copies it to +0x80)
// review: the cars a menu may show without SELECT CAR's series on screen: SELECT CAR's own (the page's player's:
// MULTIPLAYER's G1 / G2 use the one page), the choices' player 1 (+0x80) and player 2 (+0x88)
constexpr b3host::gaddr kRemembered[] = {kSelectCarChosen, kChoices + 0x80u, kChoices + 0x88u};
constexpr b3host::gaddr kListLoaded = 0x004EE040u + 0x2C660u;   // [C] func_00133190: pveh/vlist.bin's load done
constexpr b3host::gaddr kOnePlayerStage = 0x0051AD00u, kSingleEventTag = 0x0051B920u, kCurrentMode = 0x0051BA88u;
constexpr b3host::gaddr kWorldTourTag = 0x0051B928u;      // wtextra: the one-player stage record's +0x1B8 in World Tour
constexpr b3host::gaddr kMenuPage = 0x01E90430u;         // the menu's current page (fast_load.h kMenuCurrentPage)
constexpr b3host::gaddr kStrings = 0x0051BA44u;          // the game's string table (func_00271A00's a0)
constexpr b3host::gaddr kRaceIndex = 0x003EB060u, kRaceName = 0x003EAE40u, kLookup = 0x00271A00u;
// carlist: CB3HardCodedVehicleList's race cars [C GetRaceVehicleGtID 0x3EB020: D_004CCF80, u64[0x43]]
constexpr b3host::gaddr kRaceVehicleTable = 0x004CCF80u;
constexpr int kRaceVehicleIds = 0x43;
inline std::uint64_t u64_of(const u_long128& q) { return q.w[0] | std::uint64_t(q.w[1]) << 32; }
inline u_long128 reg(std::uint64_t v) { u_long128 q{}; q.w[0] = std::uint32_t(v); q.w[1] = std::uint32_t(v >> 32); return q; }
inline void ret(b3host::CallResult& r, std::uint64_t v) { r.v0 = reg(v); }
inline std::string guest_text(std::uint32_t a, std::size_t max = 160) {
    std::string s;
    const b3host::gaddr g = a & 0x01FFFFFFu;
    for (b3host::gaddr q = g; g && q < g + max; ++q) {
        const char c = char(b3host::load<std::uint8_t>(q));
        if (!c) break;
        s += c;
    }
    return s;
}
inline bool carousel_self(const b3host::CallArgs& a) { return (a.gpr[0].w[0] & 0x01FFFFFFu) == kCarousel; }
inline bool carousel_idle() {
    return b3host::load<std::int32_t>(kCarousel + 0x25Cu) == 9 && b3host::load<std::int32_t>(kCarousel + 0x238u) == 0;
}
inline std::uint64_t player_car() {
    const std::int32_t player = b3host::load<std::int32_t>(kChoices + 0x30u);
    return b3host::load<std::uint64_t>(kChoices + 0x80u + 8u * unsigned(player < 0 || player > 7 ? 0 : player));
}
}  // namespace extra_cars_detail

inline std::filesystem::path ExtraCars::custom_dir() {
    if (const char* e = std::getenv("B3_CUSTOM_CARS"); e && *e) return b3io::u8path(e);
    const std::filesystem::path u = save::user_data_dir();
    return u.empty() ? std::filesystem::path() : u / "cars" / "custom";
}

inline std::filesystem::path ExtraCars::beta_dir() {
    if (const char* e = std::getenv("B3_BETA_CARS"); e && *e) return b3io::u8path(e);
    const std::filesystem::path u = save::user_data_dir();
    return u.empty() ? std::filesystem::path() : u / "cars" / "beta";
}
inline std::uint64_t ExtraCars::donor_of(std::uint64_t id) {
    const ExtraCars* p = instance();
    if (!p) return 0;
    const int k = extra_index(p->cars_, id);
    return k < 0 ? 0 : p->cars_[std::size_t(k)].donor_id();
}
inline std::string ExtraCars::thumb_model(int c, int i) const {
    if (c >= 0 && c < 9 && wt_listing()) {   // wtextra: past the class's own cars
        const std::vector<int> mine = wt_joined(c);
        const int j = i - game_count_[c];
        return j >= 0 && std::size_t(j) < mine.size() ? cars_[std::size_t(mine[std::size_t(j)])].gtid_name() : std::string();
    }
    if (classes_mode()) {   // custcars: past a class's own cars, a page's
        if ((c < 0 || c >= kRaceClasses) && !layout_series(c)) return {};
        const std::vector<int> mine = series_cars(c);
        const int j = c < kRaceClasses ? i - game_count_[c] : i;
        return j >= 0 && std::size_t(j) < mine.size() ? cars_[std::size_t(mine[std::size_t(j)])].gtid_name() : std::string();
    }
    if (!extra_series(c) || !offered()) return {};
    const std::vector<int> cars = extra_series_cars(cars_, c);
    if (i < 0 || std::size_t(i) >= cars.size()) return {};
    return cars_[std::size_t(cars[std::size_t(i)])].gtid_name();
}

inline void ExtraCars::scan(const std::filesystem::path& custom, const std::filesystem::path& beta) {
    const ExtraScan found = extra_scan_all(custom, beta);
    for (const auto& [what, why] : found.refused) std::printf("extra_cars: %s: %s: not offered\n", what.c_str(), why.c_str());
    cars_ = found.cars;
    order_ = extra_series_order(cars_);
    models_.assign(cars_.size(), {});
    made_.assign(cars_.size(), false);
    hashes_.assign(cars_.size(), 0);
    ExtraHashCache cache;   // carpacks: only the files changed since the last start are read
    if (const std::filesystem::path u = save::user_data_dir(); !u.empty()) cache.load(u / "cache" / "extra" / "hashes.txt");
    for (std::size_t i = 0; i < cars_.size(); ++i) {
        hashes_[i] = cache.hash(cars_[i].model);
        std::printf("extra_cars: %s/%s: %s (%s's handling, engine sound%s)\n", cars_[i].cls().c_str(), cars_[i].car().c_str(),
                    cars_[i].source.c_str(), cars_[i].donor_name().c_str(), cars_[i].hwd.empty() ? "" : " banks its own");
    }
    cache.save();
    std::fflush(stdout);
}

inline std::string ExtraCars::entry() const {
    std::string s;
    for (std::size_t i = 0; i < cars_.size(); ++i) {
        char hex[17];
        std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(hashes_[i]));
        s += (s.empty() ? "" : ";") + cars_[i].cls() + "/" + cars_[i].car() + "=" + cars_[i].donor_name() + ":" + hex;
    }
    return s;
}

inline bool ExtraCars::configure(const std::string& spec) {
    std::size_t at = 0;
    while (at < spec.size()) {
        std::size_t end = spec.find(',', at);
        if (end == std::string::npos) end = spec.size();
        const std::string item = spec.substr(at, end - at);
        at = end + 1;
        const std::size_t eq = item.find('=');
        if (eq == std::string::npos) return false;
        if (item.compare(0, eq, "seed") == 0) {   // seed=<VBlank>:<CLS/CARn>:<mask: 1 player 1, 2 player 2, 4 SELECT CAR's own,
                                                  // 8 then demoted as another mode's request does>
            char car[32] = {};
            unsigned long long at_v = 0;
            if (std::sscanf(item.c_str() + eq + 1, "%llu:%31[^:]:%x", &at_v, car, &seed_mask_) != 3 || !at_v) return false;
            const std::string v = traffic_upper_path(car);
            const std::size_t sl = v.find('/');
            if (sl == std::string::npos) return false;
            seed_at_ = at_v, seed_car_ = v.substr(0, sl) + v.substr(sl + 1);
            continue;
        }
        const std::string v = traffic_upper_path(item.substr(eq + 1));
        const std::size_t sl = v.find('/');
        if (sl == std::string::npos) return false;
        const std::string name = v.substr(0, sl) + v.substr(sl + 1);
        if (item.compare(0, eq, "player") == 0) force_player_ = name;
        else if (item.compare(0, eq, "rivals") == 0) force_rivals_ = name;
        else return false;
    }
    return true;
}

inline bool ExtraCars::racing_single() {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    if (!p) return false;
    if ((b3host::load<std::uint32_t>(kCurrentMode) & 0x01FFFFFFu) != kOnePlayerStage) return false;
    if ((b3host::load<std::uint32_t>(kOnePlayerStage + 0x1B8u) & 0x01FFFFFFu) != kSingleEventTag) return false;
    if (b3host::load<std::int32_t>(kChoices + 4u) != 1) return false;
    return extra_index(p->cars_, b3host::load<std::uint64_t>(kChoices + 0x80u)) >= 0;
}
inline bool ExtraCars::racing() {
    using namespace extra_cars_detail;
    if (racing_single()) return true;
    ExtraCars* p = instance();   // wtextra: a World Tour event's stage with the player's extra car
    if (!p) return false;
    if ((b3host::load<std::uint32_t>(kCurrentMode) & 0x01FFFFFFu) != kOnePlayerStage) return false;
    if ((b3host::load<std::uint32_t>(kOnePlayerStage + 0x1B8u) & 0x01FFFFFFu) != kWorldTourTag) return false;
    if (b3host::load<std::int32_t>(kChoices + 4u) != 0) return false;
    // (the stage's car, +8: a Crash junction's is its own, not SELECT CAR's remembered one -- wt_race)
    return extra_index(p->cars_, b3host::load<std::uint64_t>(kOnePlayerStage + 8u)) >= 0;
}

inline bool ExtraCars::rivals_racing() {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    if (!p || !p->rivals_drawn_) return false;
    if ((b3host::load<std::uint32_t>(kCurrentMode) & 0x01FFFFFFu) != kOnePlayerStage) return false;
    const std::uint32_t tag = b3host::load<std::uint32_t>(kOnePlayerStage + 0x1B8u) & 0x01FFFFFFu;
    const std::int32_t type = b3host::load<std::int32_t>(kChoices + 4u);
    return (tag == kSingleEventTag && type == 1) || (tag == kWorldTourTag && type == 0);
}

inline bool ExtraCars::install(HookTable& hooks) {
    using namespace extra_cars_detail;
    if (cars_.empty()) return false;
    const std::vector<Hook> set = {
        {0x00251CB0u, HookLayer::kPort, &class_of, &class_of_},
        {0x0030D1B0u, HookLayer::kPort, &new_mode, &new_mode_},
        {0x0030C2C0u, HookLayer::kPort, &request, &request_},
        {0x0021BB60u, HookLayer::kPort, &add_float, &add_float_},
        {0x0021BD80u, HookLayer::kPort, &add_int, &add_int_},
        {0x0021B9B0u, HookLayer::kPort, &add_vector, &add_vector_},
        {0x00371670u, HookLayer::kPort, &car_picture, &car_picture_},
        {0x00251B90u, HookLayer::kPort, &car_count, &car_count_},
        {0x00251C10u, HookLayer::kPort, &car_id, &car_id_},
        {0x004277C0u, HookLayer::kPort, &car_thumbnail, &car_thumbnail_},
        {0x00427080u, HookLayer::kPort, &row_image, &row_image_},
        {0x0042DA70u, HookLayer::kPort, &class_string, &class_string_},
        {0x0042C1A0u, HookLayer::kPort, &can_right, &can_right_},
        {0x0042BEA0u, HookLayer::kPort, &step_right, &step_right_},
        {0x0042BD70u, HookLayer::kPort, &step_left, &step_left_},
        {0x0042CD60u, HookLayer::kPort, &arrows, &arrows_},
        {0x00318F50u, HookLayer::kPort, &page_prepare, &page_prepare_},
        {0x0042CFA0u, HookLayer::kPort, &carousel_prepare, &carousel_prepare_},
        {kRaceIndex, HookLayer::kPort, &race_index, &race_index_},
        {kRaceName, HookLayer::kPort, &car_name, &car_name_},
        {kLookup, HookLayer::kPort, &lookup, &lookup_},
        {0x0030B9D0u, HookLayer::kPort, &rivals, &rivals_},
    };
    for (const Hook& h : set)
        if (!hooks.has_row(h.address)) {
            std::fprintf(stderr, "extra_cars: %08X is not native: no extra cars\n", h.address);
            return false;
        }
    std::string error;
    if (!hooks.install("port:extra_cars", set, &error)) {
        std::fprintf(stderr, "extra_cars: %s: no extra cars\n", error.c_str());
        return false;
    }
    // carlist: SELECT CAR's page's Release (CB3CarSelectPage's vtable 0x4DE3F0, slot 3): a page's plan ends with the page
    // (optional: without it a race's request and Confirm's rivals end it)
    const std::vector<Hook> release = {{0x00318A30u, HookLayer::kPort, &page_release, &release_}};
    if (!hooks.has_row(release[0].address) || !hooks.install("port:extra_cars_page", release, &error)) {
        std::printf("extra_cars: SELECT CAR's Release (00318A30) not hooked%s%s\n", error.empty() ? "" : ": ", error.c_str());
        release_ = nullptr;
    }
    instance() = this;
    // records1 (records_router.h): an extra car's race keeps its records apart, EXTRAS COUNT FOR PROGRESS or not (a record
    // holds its car's race index, -1 for it); its progress counts (as before records1: the profile's per-car slots take
    // the race index, -1 for an extra car, so they skip it and nothing of the car reaches the save)
    RecordsRule rule;
    rule.name = "extra_cars";
    // customrivals: a race with an extra car as a rival keeps them apart too (a gameplay extra: EXTRAS COUNT FOR PROGRESS
    // counts it as the game's own)
    rule.apart = [] { return racing() || (rivals_racing() && !extras_count()); };
    rule.kept = [this](std::uint64_t kinds, const b3host::CallResult&) {
        ++counts_.records_skipped;
        std::printf("extra_cars: %s: no records kept (the kinds %llx not written)\n",
                    racing() ? "an extra car's race" : "a race with custom rivals (RIVALS USE CUSTOM CARS)", static_cast<unsigned long long>(kinds));
        std::fflush(stdout);
    };
    rule.counted = [this] {
        if (racing() && !wt_counted_) {
            wt_counted_ = true;
            std::printf(racing_single() ? "extra_cars: SINGLE EVENT: an extra car's race counts for the profile (its totals, unlocks)\n"
                                        : "extra_cars: World Tour: an extra car's event counts for the profile (its medals, unlocks, totals)\n");
            std::fflush(stdout);
        }
    };
    RecordsRouter::get().add(std::move(rule));
    platform::disc::set_alias(&alias);
    TrafficCars::set_extra_donors(&donor_of);   // tsdonor: the Crashbreaker and the AI catch-up series by the donor
    std::printf("extra_cars: CUSTOM (%zu) and BETA (%zu) on SELECT CAR in SINGLE EVENT, in pages of 19 (B3NATIVE_CUSTOM_SERIES=0: not offered)%s\n",
                std::size_t(std::count_if(cars_.begin(), cars_.end(), [](const ExtraCar& c) { return c.series == kCustomSeries; })),
                std::size_t(std::count_if(cars_.begin(), cars_.end(), [](const ExtraCar& c) { return c.series == kBetaSeries; })),
                force_player_.empty() && force_rivals_.empty() ? "" : "; the race's cars set");
    std::fflush(stdout);
    return true;
}

inline void ExtraCars::note(const std::string& s) {
    if (!notes_.insert(s).second) return;
    std::printf("extra_cars: %s\n", s.c_str());
    std::fflush(stdout);
}

// Once the game has its vehicle list: an entry per extra car (GtID, driveable, the donor's boost bar size)
inline void ExtraCars::tick() {
    using namespace extra_cars_detail;
    if (ready_) {
        if (seed_at_ && b3native::platform::vblank_count() >= seed_at_) {   // (tests: an extra car remembered, as a save would)
            seed_at_ = 0;
            for (std::size_t k = 0; k < cars_.size(); ++k)
                if (cars_[k].gtid_name() == seed_car_)
                    for (unsigned i = 0; i < 8; ++i)
                        if (i < 3 && seed_mask_ >> i & 1u) b3host::store<std::uint64_t>(i < 2 ? kChoices + 0x80u + 8u * i : kSelectCarChosen, cars_[k].id());
            std::printf("extra_cars: TEST: %s remembered (slots %x)\n", seed_car_.c_str(), seed_mask_);
            if (seed_mask_ & 8u) demote();   // (8: as another mode's race request leaves it)
        }
        // the kept car back once the game type is SINGLE EVENT's again, where the slot still has the donor it was given
        if (kept_id_ && b3host::load<std::int32_t>(kChoices + 4u) == 1) {
            const int k = extra_index(cars_, kept_id_);
            int back = 0;
            for (const b3host::gaddr at : {kSelectCarChosen, kChoices + 0x80u})
                if (b3host::load<std::uint64_t>(at) == kept_donor_) b3host::store<std::uint64_t>(at, kept_id_), ++back;
            std::printf("extra_cars: VBlank %llu: SINGLE EVENT again: %s/%s remembered again (%d slots; %s)\n",
                        static_cast<unsigned long long>(b3native::platform::vblank_count()), k >= 0 ? cars_[std::size_t(k)].cls().c_str() : "?",
                        k >= 0 ? cars_[std::size_t(k)].car().c_str() : "?", back, back ? "its donor still there" : "another car chosen since");
            kept_id_ = kept_donor_ = 0;
        }
        // review: a remembered car changed (a save restored, a choice confirmed, a race's rivals): the list again
        // with it (the same set: nothing written)
        if (std::vector<int> now = remembered(); now != remembered_seen_) {
            remembered_seen_ = std::move(now);
            list_base(base_, base_page_, base_series_);
        }
        return;
    }
    if (!b3host::load<std::uint8_t>(kListLoaded)) return;
    const std::int32_t n = b3host::load<std::int32_t>(kVehicleList + 4u);
    if (n <= 0 || n > kVehicleListMax) return;   // (carlist: a full list too: its entries can make room)
    ready_ = true;
    disc_count_ = n;
    for (unsigned i = 0; i < unsigned(kRaceVehicleIds); ++i) race_ids_.push_back(b3host::load<std::uint64_t>(kRaceVehicleTable + 8u * i));
    for (unsigned i = 0; i < unsigned(kTrafficVehicles); ++i) traffic_ids_.push_back(b3host::load<std::uint64_t>(kTrafficIds + 8u * i));
    // custcars: the game's list per class (the class pages' room) and the cars whose donor it has
    sizes_ = ExtraClassSizes{};
    listable_.assign(cars_.size(), false);
    for (std::int32_t i = 0; i < n; ++i) {
        const std::uint64_t id = b3host::load<std::uint64_t>(kVehicleList + 0x408u + 8u * unsigned(i));
        const int c = vlist_class_of(id);
        if (c < kRaceClasses) {
            ++sizes_.entries[c];
            if (b3host::load<std::int32_t>(kVehicleList + 8u + 4u * unsigned(i))) ++sizes_.rows[c];
        }
        for (std::size_t k = 0; k < cars_.size(); ++k)
            if (cars_[k].donor_id() == id) listable_[k] = true;
    }
    std::printf("extra_cars: the game's vehicle list: %d entries (the extra cars join it while SELECT CAR shows their series or "
                "a race has one)\n", n);
    if (n > kDiscVehicleCount)   // carlist: a pack's VLIST.BIN
        std::printf("extra_cars: the game's files have %d more vehicles than the disc's %d (%d of the list's %d entries used): while "
                    "the extra cars are joined, the entries the moment cannot need are left out (each logged)\n",
                    n - kDiscVehicleCount, kDiscVehicleCount, n, kVehicleListMax);
    std::fflush(stdout);
}
// The cars `set` joined after the game's entries: each its donor's values (boost bar size, crash value, ...), driveable,
// its own GtID (the list's block kept). carlist: when the game's list leaves less room than `set` needs, entries of the
// game's are left out (vlist_leave_out: the plan by `page`) and the others moved down, each whole; when even that is not
// enough, the page's last cars are not listed (the remembered `tail` kept)
inline void ExtraCars::list_set(const std::vector<int>& set, bool page, std::size_t tail) {
    using namespace extra_cars_detail;
    if (!ready_) return;
    if (listed_ && set == want_ && page == want_page_) return;
    list_off(set.empty());
    if (set.empty()) return;
    const std::int32_t n = disc_count_;
    saved_.resize(kVlistBytes);
    for (std::uint32_t i = 0; i < kVlistBytes; ++i) saved_[i] = b3host::load<std::uint8_t>(kVehicleList + i);
    auto saved_u64 = [&](std::uint32_t at) {
        std::uint64_t v = 0;
        for (int k = 7; k >= 0; --k) v = v << 8 | saved_[at + unsigned(k)];
        return v;
    };
    auto saved_id = [&](int i) { return saved_u64(0x408u + 8u * unsigned(i)); };
    // the cars that can join (a donor in the game's list), the remembered ones marked
    std::vector<int> cars, donors;
    std::vector<bool> kept_car;
    for (std::size_t j = 0; j < set.size(); ++j) {
        const int k = set[j];
        if (k < 0 || std::size_t(k) >= cars_.size()) continue;
        const ExtraCar& c = cars_[std::size_t(k)];
        int donor = -1;
        for (std::int32_t i = 0; i < n; ++i)
            if (saved_id(i) == c.donor_id()) donor = i;
        if (donor < 0) {
            note(c.cls() + "/" + c.car() + ": its donor " + c.donor_name() + " is not in the game's vehicle list: not listed");
            continue;
        }
        cars.push_back(k);
        donors.push_back(donor);
        kept_car.push_back(j + tail >= set.size());
    }
    // carlist: room for them, the game's entries a moment cannot need left out
    std::vector<int> out;
    const int short_by = int(cars.size()) - (kVehicleListMax - n);
    if (short_by > 0) {
        std::vector<VlistEntry> game(static_cast<std::size_t>(n));
        for (std::int32_t i = 0; i < n; ++i) {
            VlistEntry& e = game[std::size_t(i)];
            e.id = saved_id(i);
            e.driveable = (saved_[8u + 4u * unsigned(i)] | saved_[9u + 4u * unsigned(i)] | saved_[10u + 4u * unsigned(i)] |
                           saved_[11u + 4u * unsigned(i)]) != 0;
            e.race_car = std::find(race_ids_.begin(), race_ids_.end(), e.id) != race_ids_.end();
            e.traffic = std::find(traffic_ids_.begin(), traffic_ids_.end(), e.id) != traffic_ids_.end();
            e.cls = vlist_class_of(e.id);
        }
        std::vector<std::uint64_t> needed;   // every car a menu or the race has chosen
        for (unsigned i = 0; i < 8; ++i) needed.push_back(b3host::load<std::uint64_t>(kChoices + 0x80u + 8u * i));
        needed.push_back(b3host::load<std::uint64_t>(kSelectCarChosen));
        std::vector<int> keep;   // SELECT CAR's series on screen, the one it came from, the one left of CUSTOM
        if (page) {
            for (const b3host::gaddr at : {kCarousel + 0x254u, kCarousel + 0x258u}) keep.push_back(b3host::load<std::int32_t>(at));
            keep.push_back(end_series());
            if (wt_select_ && wt_class_ >= 0) keep.push_back(wt_class_);
            if (base_series_ >= 0) keep.push_back(base_series_);   // custcars: the class page joined for
            if (std::find(keep.begin(), keep.end(), 9) != keep.end())   // (World Tour's "any class": every one kept)
                for (int c = 0; c < 9; ++c) keep.push_back(c);
        }
        out = vlist_leave_out(game, short_by, needed, keep, page);
    }
    int room = kVehicleListMax - n + int(out.size());
    // no_room (tests): B3_EXTRA_TEST_ROOM=<n> holds the room to n entries (a list the game's files fill, without such files)
    static const int test_room = [] { const char* e = std::getenv("B3_EXTRA_TEST_ROOM"); return e && *e ? std::atoi(e) : -1; }();
    if (test_room >= 0) room = std::min(room, test_room);
    no_room_page_.clear();   // (a page's: only while its plan holds)
    if (int(cars.size()) > room) {   // not enough: the page's last cars go (the remembered ones stay)
        std::string gone;
        for (int drop = int(cars.size()) - room; drop > 0;) {
            int j = int(cars.size()) - 1;
            while (j >= 0 && kept_car[std::size_t(j)]) --j;
            if (j < 0) j = int(cars.size()) - 1;
            const ExtraCar& c = cars_[std::size_t(cars[std::size_t(j)])];
            gone = c.cls() + "/" + c.car() + (gone.empty() ? "" : ", ") + gone;
            if (page) no_room_page_.push_back(cars[std::size_t(j)]);   // no_room: SELECT CAR says so after its name
            cars.erase(cars.begin() + j), donors.erase(donors.begin() + j), kept_car.erase(kept_car.begin() + j);
            --drop;
        }
        note("the vehicle list is full (the game's " + std::to_string(n) + " entries, " + std::to_string(out.size()) +
             " of them left out): " + gone + " not listed");
    }
    // the new block: the game's entries kept (in their order), then the cars, each entry's values moved whole
    std::vector<std::uint8_t> now(saved_);
    auto put_entry = [&](int to, int from) {
        for (const VlistArray& a : kVlistArrays)
            for (unsigned q = 0; q < a.size; ++q) now[a.at + a.size * unsigned(to) + q] = saved_[a.at + a.size * unsigned(from) + q];
    };
    int at = 0;
    for (std::int32_t i = 0; i < n; ++i)
        if (!std::binary_search(out.begin(), out.end(), int(i))) put_entry(at++, i);
    const int first_car = at;
    for (std::size_t j = 0; j < cars.size(); ++j, ++at) {
        put_entry(at, donors[j]);
        for (unsigned q = 0; q < 4; ++q) now[8u + 4u * unsigned(at) + q] = q == 0 ? 1 : 0;
        const std::uint64_t id = cars_[std::size_t(cars[j])].id();
        for (unsigned q = 0; q < 8; ++q) now[0x408u + 8u * unsigned(at) + q] = std::uint8_t(id >> (8 * q));
    }
    for (unsigned q = 0; q < 4; ++q) now[4u + q] = std::uint8_t(std::uint32_t(at) >> (8 * q));
    for (std::uint32_t i = 4; i < kVlistBytes; ++i)
        if (now[i] != saved_[i]) b3host::store<std::uint8_t>(kVehicleList + i, now[i]);
    listed_ = true;
    want_ = set;
    want_page_ = page;
    joined_ = cars;
    left_out_ = int(out.size());
    page_left_ = page && std::any_of(out.begin(), out.end(), [&](int i) {
        return std::find(race_ids_.begin(), race_ids_.end(), saved_id(i)) != race_ids_.end();
    });
    ++counts_.listed;
    if (cars.empty()) std::printf("extra_cars: the vehicle list: %d entries (the disc's %d and no extra)\n", at, n);
    else
        std::printf("extra_cars: the vehicle list: %d entries (the disc's %d and %d extra: %s/%s .. %s/%s)\n", at, n - left_out_, at - first_car,
                    cars_[std::size_t(cars.front())].cls().c_str(), cars_[std::size_t(cars.front())].car().c_str(),
                    cars_[std::size_t(cars.back())].cls().c_str(), cars_[std::size_t(cars.back())].car().c_str());
    if (left_out_) {
        std::string names;
        for (int i : out) names += (names.empty() ? "" : " ") + gtid_text(saved_id(i));
        std::printf("extra_cars: %d of the game's %d entries left out while they are joined (%s; %s)\n", left_out_, n,
                    page ? "SELECT CAR's page: none it shows or needs" : "none a race can have", names.c_str());
    }
    std::fflush(stdout);
    list_check("joined");
}
inline std::vector<int> ExtraCars::remembered() const {
    using namespace extra_cars_detail;
    std::vector<int> out;
    for (const b3host::gaddr at : kRemembered)
        if (const int k = extra_index(cars_, b3host::load<std::uint64_t>(at)); k >= 0 && std::find(out.begin(), out.end(), k) == out.end())
            out.push_back(k);
    return out;
}
// `set` and the remembered cars not in it, after it (`tail`: how many). carlist: list_set makes the room (before: at most
// kExtraListRoom, the page's last cars cut here)
inline std::vector<int> ExtraCars::with_player(const std::vector<int>& set, std::size_t* tail) const {
    std::vector<int> out(set);
    std::size_t n = 0;
    for (int k : remembered())
        if (std::find(set.begin(), set.end(), k) == set.end()) out.push_back(k), ++n;
    if (tail) *tail = n;
    return out;
}
// B3_EXTRA_CHECK=1 (checks only; the calls cost EE time): the game's own list lookups -- DoesVehicleExist 0x252000 and
// GetVehicleIndexFromID 0x251E60 -- for every extra car: the joined ones found at their entries, the others absent;
// carlist: and every one of the game's entries found at an entry holding it (absent: one left out)
inline void ExtraCars::list_check(const char* what) {
    using namespace extra_cars_detail;
    static const bool on = [] { const char* e = std::getenv("B3_EXTRA_CHECK"); return e && e[0] == '1'; }();
    if (!on) return;
    int found = 0, absent = 0, wrong = 0;
    for (std::size_t k = 0; k < cars_.size(); ++k) {
        const bool in = listed_ && std::find(joined_.begin(), joined_.end(), int(k)) != joined_.end();
        const std::uint64_t id = cars_[k].id();
        const int exists = b3host::call_guest<std::int32_t>(0x00252000u, kVehicleList, id);
        const int index = b3host::call_guest<std::int32_t>(0x00251E60u, kVehicleList, id);
        const bool ok = in ? exists == 1 && index >= disc_count_ - left_out_ && b3host::load<std::uint64_t>(kVehicleList + 0x408u + 8u * unsigned(index)) == id
                           : exists == 0;
        (ok ? (in ? found : absent) : wrong) += 1;
    }
    int game_found = 0, game_out = 0, game_wrong = 0;   // the game's entries (from the block before the join)
    if (saved_.size() == kVlistBytes)
        for (std::int32_t i = 0; i < disc_count_; ++i) {
            std::uint64_t id = 0;
            for (int q = 7; q >= 0; --q) id = id << 8 | saved_[0x408u + 8u * unsigned(i) + unsigned(q)];
            const int exists = b3host::call_guest<std::int32_t>(0x00252000u, kVehicleList, id);
            const int index = b3host::call_guest<std::int32_t>(0x00251E60u, kVehicleList, id);
            if (!exists) { ++game_out; continue; }
            bool same = b3host::load<std::uint64_t>(kVehicleList + 0x408u + 8u * unsigned(index)) == id;
            for (const VlistArray& a : kVlistArrays)
                for (unsigned q = 0; q < a.size; ++q)
                    same = same && b3host::load<std::uint8_t>(kVehicleList + a.at + a.size * unsigned(index) + q) == saved_[a.at + a.size * unsigned(i) + q];
            (same ? game_found : game_wrong) += 1;
        }
    std::string mine;   // the remembered cars: SELECT CAR's own, the choices' players 1 and 2
    for (const b3host::gaddr at : kRemembered) {
        const int k = extra_index(cars_, b3host::load<std::uint64_t>(at));
        mine += mine.empty() ? "" : ", ";
        mine += k < 0 ? "a game car" : std::find(joined_.begin(), joined_.end(), k) != joined_.end() && listed_ ? "listed" : "NOT listed";
    }
    std::printf("extra_cars: check (%s): %d joined found at their entries, %d others absent, %d wrong; the game's entries: %d found whole, "
                "%d left out, %d wrong; the remembered cars %s\n", what, found, absent, wrong, game_found, game_out, game_wrong, mine.c_str());
    std::fflush(stdout);
}
// The game's list again, byte for byte
inline void ExtraCars::list_off(bool check) {
    using namespace extra_cars_detail;
    if (!listed_) return;
    for (std::uint32_t i = 4; i < kVlistBytes; ++i)
        if (b3host::load<std::uint8_t>(kVehicleList + i) != saved_[i]) b3host::store<std::uint8_t>(kVehicleList + i, saved_[i]);
    listed_ = false;
    joined_.clear();
    want_.clear();
    const bool was_left = left_out_ > 0;
    left_out_ = 0;
    page_left_ = false;
    std::printf("extra_cars: the vehicle list: the disc's %d entries again%s\n", disc_count_, was_left ? " (all of the game's)" : "");
    std::fflush(stdout);
    if (check) list_check("the disc's");
}
// carlist: a page's plan (race cars of the game's left out) ends: the race's plan with the same cars (only the entries no
// race can have left out; the page's last cars then perhaps not listed)
inline void ExtraCars::page_off(const char* why) {
    if (!listed_ || !page_left_) return;
    std::printf("extra_cars: %s: the game's race cars back in the vehicle list\n", why);
    list_base({}, false);
}
// SELECT CAR's page Release: its page's plan ends with it
inline void ExtraCars::page_release(const b3host::CallArgs& a, b3host::CallResult& r) {
    ExtraCars* p = instance();
    p->release_(a, r);
    p->page_off("SELECT CAR left");
}

// ---- the disc
inline std::string ExtraCars::alias(const std::string& p) {
    ExtraCars* t = instance();
    if (!t) return {};
    const std::string u = traffic_upper_path(p);
    if (u.compare(0, 10, "PVEH/XCUS/") != 0 && u.compare(0, 10, "PVEH/XBET/") != 0) return {};
    std::lock_guard<std::mutex> lk(t->m_);
    for (std::size_t i = 0; i < t->cars_.size(); ++i)
        if (u.compare(0, t->cars_[i].disc_base().size(), t->cars_[i].disc_base()) == 0 && u.size() > 4 &&
            u.compare(u.size() - 4, 4, ".BGV") == 0)
            t->model_file(int(i));
    const std::string a = extra_alias(t->cars_, t->models_, p);
    if (!a.empty()) t->note("the disc's " + u + ": " + (a.compare(0, 5, "host:") == 0 ? a.substr(5) : a));
    return a;
}

// The file the game reads for car k: its own (with engine sound models), or it with its donor's added (cached)
inline std::string ExtraCars::model_file(int k) {
    using namespace extra_cars_detail;
    if (k < 0 || std::size_t(k) >= cars_.size()) return {};
    if (made_[std::size_t(k)]) return models_[std::size_t(k)];
    made_[std::size_t(k)] = true;
    const ExtraCar& c = cars_[std::size_t(k)];
    std::vector<std::uint8_t> b;
    if (!extra_read_file(b3io::u8path(c.model), b)) {   // (readfix R11: tried again at the next race: a file in use, a drive away)
        std::printf("extra_cars: %s: cannot be read now: not driveable\n", c.source.c_str());
        made_[std::size_t(k)] = false;
        return {};
    }
    if (!extra_car_file_problem(b).empty()) {
        std::printf("extra_cars: %s: cannot be read now: not driveable\n", c.source.c_str());
        return {};
    }
    // carsound (1.4.1, issue #38): its own engine sound models are kept with banks of its own, or when they name only
    // waves its donor's models name (its donor's banks then hold them: extra_sound_fits_donor); else the donor's models
    // replace them, so the car sounds as its donor (the scan's "engine sound") instead of starting voices without a wave
    const bool own_sound = extra_car_has_sound(b);
    if (own_sound && (!c.hwd.empty() || !c.lwd.empty())) return models_[std::size_t(k)] = c.model;
    std::vector<std::uint8_t> donor;
    const std::string hd = platform::disc::resolve("PVEH/" + c.donor_cls + "/" + c.donor_car + ".BGV");
    if (hd.empty() || !b3asset::disc::read_file(b3io::u8path(hd), donor) || donor.empty()) {   // (discread: a disc image too)
        if (own_sound) return models_[std::size_t(k)] = c.model;
        std::printf("extra_cars: %s: %s's .BGV cannot be read: not driveable\n", c.source.c_str(), c.donor_name().c_str());
        made_[std::size_t(k)] = false;   // (readfix R11: tried again at the next race)
        return {};
    }
    if (own_sound && extra_sound_fits_donor(b, donor)) return models_[std::size_t(k)] = c.model;
    const std::vector<std::uint8_t> m = own_sound ? extra_donor_sound(b, donor) : traffic_model(b, donor);
    if (m.empty() && own_sound) {
        std::printf("extra_cars: %s: its engine sound models name waves %s's banks lack, and the file has no room for %s's: kept "
                    "as they are (the waves the banks lack replaced as the race starts: sound_guard)\n",
                    c.source.c_str(), c.donor_name().c_str(), c.donor_name().c_str());
        return models_[std::size_t(k)] = c.model;
    }
    if (m.empty()) {
        std::printf("extra_cars: %s: no engine sound models of its own and its model reaches past %s's: not driveable\n", c.source.c_str(),
                    c.donor_name().c_str());
        return {};
    }
    const std::filesystem::path u = save::user_data_dir();
    if (u.empty()) {
        std::printf("extra_cars: %s: no user data folder for its model with %s's engine sound: not driveable\n", c.source.c_str(), c.donor_name().c_str());
        return {};
    }
    const std::filesystem::path dir = u / "cache" / "extra";
    char hex[17];
    std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(extra_hash(b) ^ extra_hash(donor)));
    // (the name: the inputs' hash and the way the file is made -- kExtraModelFormat, raised with any change to it, so a
    // cached file of another build's making is never taken for this one's)
    const std::filesystem::path f = dir / (c.gtid_name() + "_" + c.donor_name() + "_f" + std::to_string(kExtraModelFormat) + "_" + hex + ".bgv");
    std::error_code ec;
    if (std::filesystem::file_size(f, ec) != m.size() || ec) {
        std::filesystem::create_directories(dir, ec);
        const std::filesystem::path tmp = f.string() + ".tmp";
        // (readfix R11: a write that fails -- a full disk, a read-only folder -- is said, and tried again at the next race)
        auto unwritten = [&] {
            std::filesystem::remove(tmp, ec);
            std::printf("extra_cars: %s: its model with %s's engine sound cannot be written (%s): not driveable\n", c.source.c_str(),
                        c.donor_name().c_str(), b3io::u8string(dir).c_str());
            made_[std::size_t(k)] = false;
            return std::string();
        };
        {
            std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
            o.write(reinterpret_cast<const char*>(m.data()), std::streamsize(m.size()));
            if (!o) return unwritten();
        }
        std::filesystem::rename(tmp, f, ec);
        if (ec) return unwritten();
    }
    note(c.source + ": " + c.donor_name() +
         (own_sound ? "'s engine sound models in place of its own, which name waves " + c.donor_name() + "'s banks lack ("
                    : std::string("'s engine sound models added (")) + b3io::u8string(f) + ")");
    return models_[std::size_t(k)] = b3io::u8string(f);
}

// ---- classes and the race
// GetClassFromID(id): an extra car's is its series
inline void ExtraCars::class_of(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    const int k = extra_index(p->cars_, u64_of(a.gpr[0]));
    if (k < 0) {
        p->class_of_(a, r);
        return;
    }
    // wtextra: on World Tour's SELECT CAR an extra car is of its donor's class, so the game's own walks of the list
    // (GetCarCount / GetCarID by class: the list's order, the joined cars after the disc's) put it after its class's cars
    // and the carousel's class checks take it; anywhere else (the race's AI picks) its own series, never a rival's
    if (p->wt_listing()) { ret(r, std::uint32_t(p->donor_class(k))); return; }
    // custcars: on SINGLE EVENT's SELECT CAR with CUSTOM CARS IN THEIR SERIES, the series it is listed in (its donor's class
    // on the class page, a later page's code): SELECT CAR's Prepare, func_0042DF40's row and the Confirm's rivals take it
    if (!p->raw_class_ && p->classes_mode())
        if (const int s = p->layout_.series_of(k); s >= 0) { ret(r, std::uint32_t(s)); return; }
    ret(r, std::uint32_t(p->cars_[std::size_t(k)].series));
}
// RequestNewGameMode (every mode's request): an extra car in a slot of any request but SINGLE EVENT's one-player one
// races as its donor (they are offered there only; the game keeps the last car chosen across modes)
inline void ExtraCars::new_mode(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    p->racing_.clear();
    p->rivals_drawn_ = false;
    const std::int32_t type = b3host::load<std::int32_t>(kChoices + 4u);
    const bool world_tour = type == 0 && p->wt_on();   // wtextra: World Tour keeps the player's extra car
    if (type != 1 && !world_tour) p->demote();
    // (the AI slots: their donors; the event fills them with its own cars anyway -- but customrivals: a Grand Prix's later
    // races take the first's AI cars from these slots, so with RIVALS USE CUSTOM CARS on its custom rivals stay)
    if (world_tour && !(p->rivals_on_ && p->rivals_on_()))
        for (unsigned i = 1; i < 8; ++i)
            if (const int k = extra_index(p->cars_, b3host::load<std::uint64_t>(kChoices + 0x80u + 8u * i)); k >= 0)
                b3host::store<std::uint64_t>(kChoices + 0x80u + 8u * i, p->cars_[std::size_t(k)].donor_id());
    p->new_mode_(a, r);
    if (world_tour && (b3host::load<std::uint32_t>(kOnePlayerStage + 0x1B8u) & 0x01FFFFFFu) == kWorldTourTag) p->wt_race();
}
// wtextra: a World Tour event's request with the player's extra car: it joins the list and races with its donor's
// handling, sound and files (as SINGLE EVENT's request); the replay's check of its bytes (race_entry). The car is the
// one the request gave the stage (+8): RequestChampionshipGameMode 0x30C560 takes CB3MenuChoices +0x80 (SELECT CAR's)
// except for a Crash junction (its kind 6), which never opens SELECT CAR and gets its car from GetDriverCarID 0x30CA10
// (the disc's 67 race cars only) -- so an extra car remembered from an earlier event is not that junction's car
inline void ExtraCars::wt_race() {
    using namespace extra_cars_detail;
    int k = extra_index(cars_, b3host::load<std::uint64_t>(kOnePlayerStage + 8u));
    if (k >= 0 && model_file(k).empty()) {   // (not driveable now: its donor, the stage's and SELECT CAR's)
        b3host::store<std::uint64_t>(kOnePlayerStage + 8u, cars_[std::size_t(k)].donor_id());
        b3host::store<std::uint64_t>(kChoices + 0x80u, cars_[std::size_t(k)].donor_id());
        note("World Tour: " + cars_[std::size_t(k)].source + " not driveable: its donor " + cars_[std::size_t(k)].donor_name());
        k = -1;
    }
    draw_rivals(true);   // customrivals: the event's AI cars (the request made them)
    racing_.clear();
    if (k >= 0) {
        racing_.push_back(k);
        const ExtraCar& c = cars_[std::size_t(k)];
        std::printf("extra_cars: World Tour: car 0 of the race: %s/%s, %s (%s's handling and engine sound; class %d)\n", c.cls().c_str(),
                    c.car().c_str(), c.source.c_str(), c.donor_name().c_str(), donor_class(k));
    }
    const int ai = std::clamp(b3host::load<std::int32_t>(kOnePlayerStage + 0xA4u), 0, 7);
    for (int i = 0; i < ai; ++i)
        if (const int kr = extra_index(cars_, b3host::load<std::uint64_t>(kOnePlayerStage + 0x18u + 8u * unsigned(i))); kr >= 0) {
            if (std::find(racing_.begin(), racing_.end(), kr) == racing_.end()) racing_.push_back(kr);
            std::printf("extra_cars: World Tour: car %d of the race: %s/%s, %s (%s's handling and engine sound)\n", i + 1,
                        cars_[std::size_t(kr)].cls().c_str(), cars_[std::size_t(kr)].car().c_str(), cars_[std::size_t(kr)].source.c_str(),
                        cars_[std::size_t(kr)].donor_name().c_str());
        }
    if (racing_.empty()) {
        list_base({});
        std::fflush(stdout);
        return;
    }
    list_base(racing_);
    rivals_room();
    race_entry_.clear();
    for (int kk : racing_) {
        const ExtraCar& c = cars_[std::size_t(kk)];
        std::vector<std::uint8_t> b;
        char hex[17];
        std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(extra_read_file(b3io::u8path(c.model), b) ? extra_hash(b) : 0));
        race_entry_ += (race_entry_.empty() ? "" : ";") + c.cls() + "/" + c.car() + "=" + hex;
    }
    ++race_serial_;
    std::fflush(stdout);
}
// customrivals: RIVALS USE CUSTOM CARS (draw_rivals above). Not for RIVALS' CARS "Same as yours" (the player's car for
// every rival, as asked), nor a World Tour Face-Off (its one rival's car is the prize), nor a slot already holding an
// extra car (B3_EXTRA_CARS' rivals) or a car of the special class. The extra cars offered: driveable, their donor of a
// racing class, not one the list had no room for this run. B3_CUSTOM_RIVALS_TEST=every (tests): every slot that can
inline void ExtraCars::draw_rivals(bool world_tour) {
    using namespace extra_cars_detail;
    namespace ro = race_options_detail;
    if (!rivals_on_ || !rivals_on_()) return;
    const b3host::gaddr rec = kOnePlayerStage;
    const int ai = std::clamp(b3host::load<std::int32_t>(rec + 0xA4u), 0, 7);
    if (ai <= 0) return;
    int kept = 0;   // (an AI slot with an extra car already: a Grand Prix's later race, B3_EXTRA_CARS' rivals)
    for (int i = 0; i < ai; ++i) kept += extra_index(cars_, b3host::load<std::uint64_t>(rec + 0x18u + 8u * unsigned(i))) >= 0;
    if (!world_tour && RaceOptions::rivals_same_as_yours()) {
        note("RIVALS USE CUSTOM CARS: RIVALS' CARS Same as yours: the rivals as chosen");
        return;
    }
    if (world_tour) {   // (RequestChampionshipGameMode 0x30C560: one AI car only for a Face-Off, the event's kind 8)
        const b3host::gaddr ev = b3host::load<std::uint32_t>(kChoices + 0x118u) & 0x01FFFFFFu;
        if (ai == 1 || (ev && b3host::load<std::int32_t>(ev + 0x30u) == 8)) {
            std::printf("extra_cars: RIVALS USE CUSTOM CARS: a Face-Off: its rival's car (the prize) kept\n");
            std::fflush(stdout);
            return;
        }
    }
    // readfix (R47): the classes from the scan alone -- a car's model file (its whole file read, its donor's, a cached copy
    // written) made only for the cars drawn (below), not for every installed car at the race's request
    std::vector<int> by_class[7];
    bool any = false;
    for (std::size_t k = 0; k < cars_.size(); ++k) {
        const int c = donor_class(int(k));
        if (c < 0 || c > 6 || c == 5 || no_room(int(k))) continue;
        by_class[c].push_back(int(k));
        any = true;
    }
    rivals_drawn_ = kept > 0;
    if (!any) return;
    int unlocked[7] = {}, all[7] = {};   // the game's cars of each class the game's picker offers (func_0030B6E0's passes)
    const b3host::gaddr profile = b3host::load<std::uint32_t>(ro::kProfilePtr) & 0x01FFFFFFu;
    for (const std::uint64_t id : race_ids_) {
        if (!b3host::call_guest<bool>(ro::kVehicleExists, ro::kVehicleList, id)) continue;
        const int c = b3host::call_guest<int>(ro::kVehicleClass, id);
        if (c < 0 || c > 6) continue;
        ++all[c];
        if (profile && b3host::call_guest<bool>(ro::kCarUnlocked, profile, id)) ++unlocked[c];
    }
    std::vector<CustomRivalSlot> slots(static_cast<std::size_t>(ai));
    std::vector<int> cls(static_cast<std::size_t>(ai), -1);
    for (int i = 0; i < ai; ++i) {
        const std::uint64_t id = b3host::load<std::uint64_t>(rec + 0x18u + 8u * unsigned(i));
        if (!id || extra_index(cars_, id) >= 0) continue;
        const int c = b3host::call_guest<int>(ro::kVehicleClass, id);
        if (c < 0 || c > 6 || c == 5) continue;
        cls[std::size_t(i)] = c;
        slots[std::size_t(i)].cars = by_class[c];
        slots[std::size_t(i)].game_cars = unlocked[c] ? unlocked[c] : all[c];
    }
    static const bool every = [] { const char* e = std::getenv("B3_CUSTOM_RIVALS_TEST"); return e && std::strcmp(e, "every") == 0; }();
    // (readfix R47: a drawn car that cannot be driven now -- model_file empty -- leaves the lists and the draw is made again,
    // so a custom rival still races whenever one that can fits the field; with every car driveable, the draw as before)
    std::vector<int> drawn;
    for (;;) {
        drawn = custom_rivals_draw(slots, [] { return RaceOptions::next_game_random(); }, every);
        bool redraw = false;
        for (const int k : drawn) {
            if (k < 0 || !model_file(k).empty()) continue;
            redraw = true;
            for (CustomRivalSlot& sl : slots) sl.cars.erase(std::remove(sl.cars.begin(), sl.cars.end(), k), sl.cars.end());
            for (std::vector<int>& v : by_class) v.erase(std::remove(v.begin(), v.end(), k), v.end());
        }
        if (!redraw) break;
    }
    std::string offered;
    for (int c = 0; c < 7; ++c)
        if (!by_class[c].empty()) offered += (offered.empty() ? "" : ", ") + std::to_string(by_class[c].size()) + " of class " + std::to_string(c);
    int placed = 0;
    for (int i = 0; i < ai; ++i) {
        const int k = drawn[std::size_t(i)];
        if (k < 0) continue;
        const ExtraCar& c = cars_[std::size_t(k)];
        const std::uint64_t was = b3host::load<std::uint64_t>(rec + 0x18u + 8u * unsigned(i));
        // its paint: the slot's, else one no other copy of the car has (the player's, an earlier rival's)
        std::int32_t colour = b3host::load<std::int32_t>(rec + 0x78u + 4u * unsigned(i));
        for (int tries = 0; tries < 3; ++tries) {
            bool taken = b3host::load<std::uint64_t>(rec + 8u) == c.id() && b3host::load<std::int32_t>(rec + 0x70u) == colour;
            for (int j = 0; j < i && !taken; ++j)
                taken = b3host::load<std::uint64_t>(rec + 0x18u + 8u * unsigned(j)) == c.id() &&
                        b3host::load<std::int32_t>(rec + 0x78u + 4u * unsigned(j)) == colour;
            if (!taken) break;
            colour = (colour + 1) % 3;
        }
        b3host::store<std::uint64_t>(rec + 0x18u + 8u * unsigned(i), c.id());
        b3host::store<std::int32_t>(rec + 0x78u + 4u * unsigned(i), colour);
        b3host::store<std::uint64_t>(kChoices + 0x80u + 8u * unsigned(i + 1), c.id());
        b3host::store<std::int32_t>(kChoices + 0xC0u + 4u * unsigned(i + 1), colour);
        ++placed;
        std::printf("extra_cars: RIVALS USE CUSTOM CARS: rival %d (class %d, the game's %016llx): %s/%s, %s (%s's handling), paint %d\n", i + 1,
                    cls[std::size_t(i)], static_cast<unsigned long long>(was), c.cls().c_str(), c.car().c_str(), c.source.c_str(),
                    c.donor_name().c_str(), int(colour));
    }
    rivals_drawn_ = placed > 0 || kept > 0;
    std::printf("extra_cars: RIVALS USE CUSTOM CARS (%s): %d of %d rivals custom%s (offered: %s)\n", world_tour ? "World Tour" : "SINGLE EVENT",
                placed + kept, ai, kept ? (", " + std::to_string(kept) + " already in their slots (a Grand Prix's first race)").c_str() : "", offered.c_str());
    std::fflush(stdout);
}
// customrivals: a drawn rival the list has no room for (a pack's full list) races as its donor, in the stage record and
// the choices, as the player's own car would (request)
inline void ExtraCars::rivals_room() {
    using namespace extra_cars_detail;
    if (!rivals_drawn_) return;
    bool changed = false;
    for (std::size_t n = 0; n < racing_.size();) {
        const int k = racing_[n];
        if (std::find(joined_.begin(), joined_.end(), k) != joined_.end()) { ++n; continue; }
        const ExtraCar& c = cars_[std::size_t(k)];
        if (!no_room(k)) no_room_race_.push_back(k);
        for (unsigned i = 0; i < 8; ++i) {
            if (b3host::load<std::uint64_t>(kChoices + 0x80u + 8u * i) == c.id()) b3host::store<std::uint64_t>(kChoices + 0x80u + 8u * i, c.donor_id());
            if (i < 7 && b3host::load<std::uint64_t>(kOnePlayerStage + 0x18u + 8u * i) == c.id())
                b3host::store<std::uint64_t>(kOnePlayerStage + 0x18u + 8u * i, c.donor_id());
        }
        if (b3host::load<std::uint64_t>(kOnePlayerStage + 8u) == c.id()) b3host::store<std::uint64_t>(kOnePlayerStage + 8u, c.donor_id());
        std::printf("extra_cars: RIVALS USE CUSTOM CARS: the vehicle list has no room for %s/%s (%s): it races as its donor %s\n",
                    c.cls().c_str(), c.car().c_str(), c.source.c_str(), c.donor_name().c_str());
        racing_.erase(racing_.begin() + std::ptrdiff_t(n));
        changed = true;
    }
    if (changed) list_base(racing_);
    std::fflush(stdout);
}
// Outside SINGLE EVENT every slot's extra car races as its donor, and SELECT CAR's own is the donor too (the race's list
// stays the disc's). review: the player's own extra car (SELECT CAR's, else player 1's) is kept here and is
// remembered again when the game type is SINGLE EVENT's once more (tick), where its donor still is
inline void ExtraCars::demote() {
    using namespace extra_cars_detail;
    for (const b3host::gaddr at : {kSelectCarChosen, kChoices + 0x80u})
        if (const int k = extra_index(cars_, b3host::load<std::uint64_t>(at)); k >= 0 && !kept_id_) {
            kept_id_ = cars_[std::size_t(k)].id(), kept_donor_ = cars_[std::size_t(k)].donor_id();
            std::printf("extra_cars: %s/%s kept for SINGLE EVENT (this mode races it as %s)\n", cars_[std::size_t(k)].cls().c_str(),
                        cars_[std::size_t(k)].car().c_str(), cars_[std::size_t(k)].donor_name().c_str());
        }
    for (unsigned i = 0; i < 8; ++i) {
        const int k = extra_index(cars_, b3host::load<std::uint64_t>(kChoices + 0x80u + 8u * i));
        if (k < 0) continue;
        b3host::store<std::uint64_t>(kChoices + 0x80u + 8u * i, cars_[std::size_t(k)].donor_id());
        ++counts_.demoted;
        note("an extra car outside SINGLE EVENT races as its donor " + cars_[std::size_t(k)].donor_name());
    }
    if (const int k = extra_index(cars_, b3host::load<std::uint64_t>(kSelectCarChosen)); k >= 0)
        b3host::store<std::uint64_t>(kSelectCarChosen, cars_[std::size_t(k)].donor_id());
    list_base({});
}
// RequestOnePlayerGameMode (SINGLE EVENT): the set cars (tests), then the race's extra cars (their tuning their donors')
inline void ExtraCars::request(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    p->racing_.clear();
    p->rivals_drawn_ = false;
    if (b3host::load<std::int32_t>(kChoices + 4u) != 1) {
        p->request_(a, r);
        return;
    }
    auto find = [&](const std::string& name) {
        for (std::size_t i = 0; i < p->cars_.size(); ++i)
            if (p->cars_[i].gtid_name() == name && !p->model_file(int(i)).empty()) return int(i);
        return -1;
    };
    if (const int k = p->force_player_.empty() ? -1 : find(p->force_player_); k >= 0)
        b3host::store<std::uint64_t>(kChoices + 0x80u, p->cars_[std::size_t(k)].id());
    if (const int k = p->force_rivals_.empty() ? -1 : find(p->force_rivals_); k >= 0)
        for (unsigned i = 1; i < 8; ++i) b3host::store<std::uint64_t>(kChoices + 0x80u + 8u * i, p->cars_[std::size_t(k)].id());
    // readfix (R11): a car whose model file cannot be made now (model_file: its file unreadable, its donor's unreadable, no
    // room for its donor's engine sound, the cache not writable) races as its donor, said in the log -- as World Tour's
    // (wt_race) and a car the list has no room for. Else the game's load asks for a file that cannot be opened and waits
    // for it for ever (CAsyncLoadManager::Update reopens the queue's head on every call). SELECT CAR keeps the car
    for (unsigned i = 0; i < 8; ++i)
        if (const int k = extra_index(p->cars_, b3host::load<std::uint64_t>(kChoices + 0x80u + 8u * i)); k >= 0 && p->model_file(k).empty()) {
            const ExtraCar& c = p->cars_[std::size_t(k)];
            b3host::store<std::uint64_t>(kChoices + 0x80u + 8u * i, c.donor_id());
            std::printf("extra_cars: %s/%s (%s) cannot be driven now (its model file, above): car %u of the race is its donor %s\n",
                        c.cls().c_str(), c.car().c_str(), c.source.c_str(), i, c.donor_name().c_str());
            std::fflush(stdout);
        }
    std::vector<int> any;   // the list's entries for the request: the extra cars of every slot (the race's own: below)
    for (unsigned i = 0; i < 8; ++i)
        if (const int k = extra_index(p->cars_, b3host::load<std::uint64_t>(kChoices + 0x80u + 8u * i)); k >= 0 &&
            std::find(any.begin(), any.end(), k) == any.end())
            any.push_back(k);
    p->list_set(any);   // (carlist: a race's plan: the game's race cars all there for the rivals' picks)
    // carlist: a car the list has no room for (the game's files fill it, and none of their entries is one a race can do
    // without) races as its donor, said in the log, never as another car
    for (int k : any) {
        if (std::find(p->joined_.begin(), p->joined_.end(), k) != p->joined_.end()) continue;
        const ExtraCar& c = p->cars_[std::size_t(k)];
        if (!p->no_room(k)) p->no_room_race_.push_back(k);   // no_room: SELECT CAR says so from now on
        for (unsigned i = 0; i < 8; ++i)
            if (b3host::load<std::uint64_t>(kChoices + 0x80u + 8u * i) == c.id()) b3host::store<std::uint64_t>(kChoices + 0x80u + 8u * i, c.donor_id());
        std::printf("extra_cars: the vehicle list has no room for %s/%s (%s): the game's files use %d of its %d entries, none of them one "
                    "a race can do without: it races as its donor %s\n", c.cls().c_str(), c.car().c_str(), c.source.c_str(), p->disc_count_,
                    kVehicleListMax, c.donor_name().c_str());
        std::fflush(stdout);
    }
    p->request_(a, r);   // (RIVALS' CARS writes its picks in here: the cars read after it)
    p->draw_rivals(false);   // customrivals (after RIVALS' CARS' pick and the game's copy into the stage record)
    // the slots the race uses: the player's and its AI cars' (the stage record's count, as the request made it); a slot
    // past them may keep an earlier race's car (an extra car after "Same as yours", the attract demo's)
    const std::int32_t ai = b3host::load<std::int32_t>(kOnePlayerStage + 0xA4u);
    const unsigned used = unsigned(1 + std::clamp(ai, 0, 7));
    for (unsigned i = 0; i < used; ++i)
        if (const int k = extra_index(p->cars_, b3host::load<std::uint64_t>(kChoices + 0x80u + 8u * i)); k >= 0) {
            if (std::find(p->racing_.begin(), p->racing_.end(), k) == p->racing_.end()) p->racing_.push_back(k);
            std::printf("extra_cars: car %u of the race: %s/%s, %s (%s's handling and engine sound)\n", i, p->cars_[std::size_t(k)].cls().c_str(),
                        p->cars_[std::size_t(k)].car().c_str(), p->cars_[std::size_t(k)].source.c_str(), p->cars_[std::size_t(k)].donor_name().c_str());
        }
    p->list_base(p->racing_);   // the race's own extra cars and the remembered ones (none: the disc's list)
    p->rivals_room();
    p->race_entry_.clear();
    for (int k : p->racing_) {   // (their bytes now: the replay's check)
        std::vector<std::uint8_t> b;
        const ExtraCar& c = p->cars_[std::size_t(k)];
        char hex[17];
        std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(extra_read_file(b3io::u8path(c.model), b) ? extra_hash(b) : 0));
        p->race_entry_ += (p->race_entry_.empty() ? "" : ";") + c.cls() + "/" + c.car() + "=" + hex;
    }
    ++p->race_serial_;
    if (const char* e = std::getenv("B3_EXTRA_CHECK"); e && e[0] == '1')
        for (int k : p->racing_) {   // (checks: the game's own lookups of a race car, as its race prepares)
            const ExtraCar& c = p->cars_[std::size_t(k)];
            const int index = b3host::call_guest<std::int32_t>(0x00251E60u, kVehicleList, c.id());
            const int boost = b3host::call_guest<std::int32_t>(0x00251EA0u, kVehicleList, c.id());
            const int donor_boost = b3host::call_guest<std::int32_t>(0x00251EA0u, kVehicleList, c.donor_id());
            std::printf("extra_cars: check (race): %s/%s at entry %d, boost bar %d (its donor %s's %d)\n", c.cls().c_str(), c.car().c_str(),
                        index, boost, c.donor_name().c_str(), donor_boost);
        }
    std::fflush(stdout);
}
// AddEntry: a racing extra car's per-vehicle file registers as its donor's
inline void ExtraCars::add(const b3host::CallArgs& a, b3host::CallResult& r, Entry next) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    if (p->racing_.empty()) {
        next(a, r);
        return;
    }
    const std::string file = guest_text(a.gpr[4].w[0]);
    const std::string to = extra_config(p->cars_, p->racing_, file);
    if (to.empty()) {
        next(a, r);
        return;
    }
    b3host::gaddr s = 0;
    if (const auto it = p->files_.find(to); it != p->files_.end()) s = it->second;
    else if ((s = guest_arena().alloc("port:extra_cars", std::uint32_t(to.size() + 1), 4)) != 0) {
        for (std::size_t i = 0; i < to.size(); ++i) b3host::store<std::uint8_t>(s + std::uint32_t(i), std::uint8_t(to[i]));
        b3host::store<std::uint8_t>(s + std::uint32_t(to.size()), 0);
        p->files_[to] = s;
    }
    if (!s) {
        next(a, r);
        return;
    }
    ++p->counts_.configs;
    p->note(file + " registers as " + to);
    b3host::CallArgs b = a;
    b.gpr[4] = reg(s);
    next(b, r);
}
// func_00371670 (the race's pictures): an extra car's is its donor's
inline void ExtraCars::car_picture(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    const int k = extra_index(p->cars_, u64_of(a.gpr[2]));
    if (k < 0) {
        p->car_picture_(a, r);
        return;
    }
    ++p->counts_.pictures;
    b3host::CallArgs b = a;
    b.gpr[2] = reg(p->cars_[std::size_t(k)].donor_id());
    p->car_picture_(b, r);
}
// func_0030B9D0(choices, the player's class): an extra car's rivals are race cars of its donor's class (RIVALS' CARS'
// own pick untouched)
inline void ExtraCars::rivals(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    p->page_off("SELECT CAR's Confirm");   // carlist: the rivals' picks walk the game's race cars
    if (RaceOptions::explicit_rival_pick() || (!extra_series(int(a.gpr[1].w[0])) && !p->layout_series(int(a.gpr[1].w[0])))) {
        // custcars: a CUSTOM car on its class page -- GetClassFromID gave its donor's class, the game's own rivals of it
        if (const int k = extra_index(p->cars_, b3host::load<std::uint64_t>(kSelectCarChosen)); k >= 0 && p->classes_mode() &&
            !RaceOptions::explicit_rival_pick())
            p->note("the rivals of an extra car: race cars of class " + std::to_string(a.gpr[1].w[0]) + " (" + p->cars_[std::size_t(k)].cls() +
                    "/" + p->cars_[std::size_t(k)].car() + ", donor " + p->cars_[std::size_t(k)].donor_name() + ", on its class page)");
        p->rivals_(a, r);
        return;
    }
    // extrarivals (1.4.1; a player's report on 1.4.0: "the rivals always Compacts"): SELECT CAR's Confirm (0x310200 action
    // 5, SINGLE EVENT) sets CB3MenuChoices +0x30 to 1 before this call, so player_car() read slot 1, missed, and every
    // extra car got class 0's rivals. The car is the one the game passes the class of: SELECT CAR's chosen (D_01E94EF8)
    int k = extra_index(p->cars_, b3host::load<std::uint64_t>(kSelectCarChosen));
    if (k < 0) k = extra_index(p->cars_, player_car());
    const int cls = k >= 0 ? traffic_class_of(p->cars_[std::size_t(k)].donor_cls.c_str()) : 0;
    b3host::CallArgs b = a;
    b.gpr[1] = reg(std::uint32_t(cls));
    p->note("the rivals of an extra car: race cars of class " + std::to_string(cls) +
            (k >= 0 ? " (" + p->cars_[std::size_t(k)].cls() + "/" + p->cars_[std::size_t(k)].car() + ", donor " + p->cars_[std::size_t(k)].donor_name() + ")" : ""));
    p->rivals_(b, r);
}

// ---- SELECT CAR
inline bool ExtraCars::offered() const {
    using namespace extra_cars_detail;
    return ready_ && car_select_ && traffic_series_event(series_on_ && series_on_(), b3host::load<std::int32_t>(kChoices + 4u));
}
inline bool ExtraCars::wt_listing() const {
    using namespace extra_cars_detail;
    return wt_select_ && wt_on() && b3host::load<std::int32_t>(kChoices + 4u) == 0 &&
           (in_page_prepare_ || (b3host::load<std::uint32_t>(kMenuPage) & 0x01FFFFFFu) == kCarSelectPage);
}
inline std::vector<int> ExtraCars::wt_pool(int cls) {
    std::vector<int> v;
    for (std::size_t k = 0; k < cars_.size(); ++k)
        if (cls == 9 || donor_class(int(k)) == cls) v.push_back(int(k));
    const std::size_t room = std::size_t(kExtraListRoom) - std::min<std::size_t>(remembered().size(), 2);
    if (v.size() > room) {
        note("World Tour: " + std::to_string(v.size() - room) + " of the " + std::to_string(v.size()) + " extra cars of class " +
             std::to_string(cls) + " left out (the vehicle list's room: the first " + std::to_string(room) + " in folder order)");
        v.resize(room);
    }
    return v;
}
inline std::vector<int> ExtraCars::wt_joined(int cls) const {
    std::vector<int> v;
    if (!listed_) return v;
    for (int k : joined_)
        if (donor_class(k) == cls) v.push_back(k);
    return v;
}
inline int ExtraCars::end_series() const {
    if (TrafficCars* t = TrafficCars::active()) return t->series_end();
    return carousel_last_class(b3host::load<std::uint8_t>(kCarousel + 0x265u) != 0, b3host::load<std::uint8_t>(kCarousel + 0x264u) != 0);
}
// custcars: CUSTOM CARS IN THEIR SERIES
inline bool ExtraCars::classes_mode() const {
    using namespace extra_cars_detail;
    if (!layout_on_ || !ready_) return false;
    if (in_page_prepare_) return true;
    return car_select_ && b3host::load<std::int32_t>(kChoices + 4u) == 1 &&
           (b3host::load<std::uint32_t>(kMenuPage) & 0x01FFFFFFu) == kCarSelectPage;
}
inline std::vector<int> ExtraCars::classes_order() const {
    std::vector<int> between;   // (the traffic series offered now, after the last class's pages)
    if (TrafficCars* t = TrafficCars::active()) between = t->series_after();
    return layout_.order(between);
}
inline int ExtraCars::classes_next(int c) const {
    const std::vector<int> o = classes_order();
    for (std::size_t i = 0; i + 1 < o.size(); ++i)
        if (o[i] == c) return o[i + 1];
    return -1;
}
inline int ExtraCars::classes_prev(int c) const {
    const std::vector<int> o = classes_order();
    for (std::size_t i = 1; i < o.size(); ++i)
        if (o[i] == c) return o[i - 1];
    return -1;
}
inline std::vector<int> ExtraCars::series_cars(int s) const {
    if (s >= 0 && s < kRaceClasses) return layout_.class_cars[s];
    if (const ExtraLayoutPage* pg = layout_.page(s)) return pg->cars;
    return {};
}
inline bool ExtraCars::classes_shows(int c, int row, std::string* page, std::string* source, bool* listed) const {
    *listed = false;
    if (!classes_mode()) return false;
    const std::vector<int> mine = series_cars(c);
    int j = row;
    if (c >= 0 && c < kRaceClasses) {   // (the row's entry index: the rows of series +0x258 [C func_0042B7C0: +0xFC, 12 bytes, +4 it])
        if (row < 0 || row >= kSelectCarRows) return true;
        j = int(b3host::load<std::uint8_t>(kCarousel + 0x100u + 12u * unsigned(row))) - game_count_[c];
        *page = "class " + std::to_string(c);
    } else if (const ExtraLayoutPage* pg = layout_.page(c)) {
        *page = pg->kind < kRaceClasses ? "class " + std::to_string(pg->kind) + " page " + std::to_string(pg->number)
                                        : std::string(pg->kind == kCustomSeries ? "CUSTOM " : "BETA ") + std::to_string(pg->number);
    }
    if (j < 0 || std::size_t(j) >= mine.size()) return true;
    *source = cars_[std::size_t(mine[std::size_t(j)])].source;
    *listed = true;
    return true;
}
inline void ExtraCars::list_series(int s) {
    std::vector<int> set = series_cars(s);
    const bool page = !set.empty();
    list_base(std::move(set), page, page && s < kRaceClasses ? s : -1);
}
// SELECT CAR's Prepare (SINGLE EVENT, the row on): the layout for its last class (its arguments' +0x264 / +0x265, the
// heavyweights' answer already in them), logged when it changes
inline void ExtraCars::make_layout(bool b264, bool b265) {
    layout_ = extra_class_layout(cars_, sizes_, carousel_last_class(b265, b264), listable_);
    layout_on_ = true;
    std::string said = "CUSTOM CARS IN THEIR SERIES (the last class " + std::to_string(layout_.last_class) + "):";
    for (int c = 0; c < kRaceClasses; ++c)
        if (!layout_.class_cars[c].empty()) said += " class " + std::to_string(c) + " +" + std::to_string(layout_.class_cars[c].size());
    for (const ExtraLayoutPage& pg : layout_.pages)
        said += std::string(pg.kind < kRaceClasses ? " class " + std::to_string(pg.kind) + " page " : pg.kind == kCustomSeries ? " CUSTOM " : " BETA ") +
                std::to_string(pg.number) + " (series " + std::to_string(pg.code) + ") " + std::to_string(pg.cars.size());
    if (!layout_.unlisted.empty()) said += "; " + std::to_string(layout_.unlisted.size()) + " not listed (no series code left)";
    if (said != layout_said_) {
        layout_said_ = said;
        std::printf("extra_cars: %s\n", said.c_str());
        std::fflush(stdout);
    }
}
inline void ExtraCars::page_prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    p->in_page_prepare_ = true;
    p->layout_on_ = false;   // custcars (func_00318F50(page, class, car, +0x264, +0x265, ...): the bound's two bytes)
    if (p->ready_ && p->classes_on_ && b3host::load<std::int32_t>(kChoices + 4u) == 1 && p->series_on_ && p->series_on_() && p->classes_on_())
        p->make_layout((a.gpr[3].w[0] & 0xFFu) != 0, (a.gpr[4].w[0] & 0xFFu) != 0);
    p->page_prepare_(a, r);
    p->in_page_prepare_ = false;
}
// func_0042CFA0 (the carousel's Prepare): SELECT CAR's from SELECT CAR's Prepare; a remembered extra car (or series 10 /
// 11) while the series is not offered opens on the first series
inline void ExtraCars::carousel_prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    p->page_off("the carousel prepared");   // carlist: (a page's plan from before, its Release not hooked)
    p->car_select_ = p->in_page_prepare_;
    p->wt_select_ = false;
    if (!p->in_page_prepare_) p->layout_on_ = false;   // custcars: (YOUR GARAGE's carousel)
    if (p->in_page_prepare_ && b3host::load<std::int32_t>(kChoices + 4u) == 0) {   // wtextra: World Tour's SELECT CAR
        const int cls = int(a.gpr[1].w[0]);   // (the event's class; 9: any)
        if (p->wt_on()) {   // the class's extra cars joined; the game opens it (on a remembered extra car of the class too)
            p->wt_select_ = true;
            p->wt_class_ = cls;
            p->list_base(p->wt_pool(cls), true);
            p->carousel_prepare_(a, r);
            return;
        }
        if (extra_index(p->cars_, player_car()) >= 0) {   // (an extra car remembered, the option off: the class's first car)
            b3host::CallArgs b = a;
            b.gpr[3] = extra_cars_detail::reg(std::uint32_t(cls == 9 ? 0 : cls));
            b.gpr[4] = u_long128{};
            p->note("World Tour's SELECT CAR opens on its class's first car (an extra car remembered)");
            p->carousel_prepare_(b, r);
            return;
        }
        p->carousel_prepare_(a, r);
        return;
    }
    if (p->layout_on_) {   // custcars: the series it opens on (GetClassFromID's answer: a remembered car's, wherever it is listed)
        int s = int(a.gpr[3].w[0]);
        b3host::CallArgs b = a;
        if (extra_series(s) && !p->layout_series(s)) {   // (a page of another layout: the page's own memory)
            b.gpr[3] = u_long128{};
            b.gpr[4] = u_long128{};
            s = 0;
            p->note("CUSTOM CARS IN THEIR SERIES: SELECT CAR opens on the first series (a series of another layout remembered)");
        }
        // its cars joined before the game builds the rows; with class 0's too when they fit (heavy_race and 0x42CFA0 may
        // open a remembered car's class on class 0 instead), then the series it did open on
        std::vector<int> set = p->series_cars(s);
        if (s > 0 && s < kRaceClasses && set.size() + p->layout_.class_cars[0].size() <= std::size_t(kExtraPageCars))
            set.insert(set.end(), p->layout_.class_cars[0].begin(), p->layout_.class_cars[0].end());
        p->list_base(set, !set.empty(), s >= 0 && s < kRaceClasses ? s : -1);
        p->carousel_prepare_(b, r);
        const int now = b3host::load<std::int32_t>(kCarouselSeries);
        if (now != s || set.size() != p->series_cars(s).size()) p->list_series(now);
        std::printf("extra_cars: CUSTOM CARS IN THEIR SERIES: SELECT CAR opens on series %d, row %d%s\n", now,
                    b3host::load<std::int32_t>(kCarouselCar), extra_index(p->cars_, player_car()) >= 0 ? " (an extra car remembered)" : "");
        std::fflush(stdout);
        return;
    }
    const bool ours = extra_series(int(a.gpr[3].w[0])) || extra_index(p->cars_, player_car()) >= 0;
    if (ours && (!p->offered() || (a.gpr[1].w[0] == 9u && std::int32_t(a.gpr[2].w[0]) == -1))) {
        b3host::CallArgs b = a;
        b.gpr[3] = u_long128{};
        b.gpr[4] = u_long128{};
        p->note("SELECT CAR opens on the first series (an extra car remembered)");
        p->carousel_prepare_(b, r);
        return;
    }
    if (ours) {   // SELECT CAR opening on an extra car's series: its page joined
        const int c = int(a.gpr[3].w[0]);
        const int k = extra_index(p->cars_, player_car());
        p->list_page(extra_series(c) ? c : k >= 0 ? p->cars_[std::size_t(k)].code() : kCustomSeries);
    }
    p->carousel_prepare_(a, r);
}
// GetCarCount(list, class): series 10 / 11 the extra cars while offered (else none); class 9 none, as the disc's list
inline void ExtraCars::car_count(const b3host::CallArgs& a, b3host::CallResult& r) {
    ExtraCars* p = instance();
    const int c = int(a.gpr[1].w[0]);
    if (c == 9 && p->listed_) { extra_cars_detail::ret(r, 0); return; }   // (none, as the disc's list has)
    if (p->classes_mode() && ((c >= 0 && c < kRaceClasses) || c >= kCustomSeries)) {   // custcars: the game's own, then ours
        std::int32_t own = 0;
        if (c < kRaceClasses) {
            p->raw_class_ = true;
            p->car_count_(a, r);
            p->raw_class_ = false;
            own = std::int32_t(r.v0.w[0]);
            p->game_count_[c] = own;
        }
        extra_cars_detail::ret(r, std::uint32_t(own + std::int32_t(p->series_cars(c).size())));
        return;
    }
    if (c >= 0 && c < 9 && p->wt_listing()) {   // wtextra: the game's count (its joined extra cars in it: class_of)
        p->car_count_(a, r);
        p->game_count_[c] = std::int32_t(r.v0.w[0]) - std::int32_t(p->wt_joined(c).size());
        return;
    }
    if (!extra_series(c)) { p->car_count_(a, r); return; }
    extra_cars_detail::ret(r, p->offered() ? extra_series_cars(p->cars_, c).size() : 0u);
}
// GetCarID(list, class, i): series 10 / 11's i-th extra car (its donor's within the small pictures' lookups)
inline void ExtraCars::car_id(const b3host::CallArgs& a, b3host::CallResult& r) {
    ExtraCars* p = instance();
    const int c = int(a.gpr[1].w[0]);
    if (c == 9 && p->listed_) { extra_cars_detail::ret(r, 0); return; }
    if (p->classes_mode() && ((c >= 0 && c < kRaceClasses) || c >= kCustomSeries)) {   // custcars: past the game's own, ours
        const std::int32_t i = std::int32_t(a.gpr[2].w[0]);
        std::int32_t own = 0;
        if (c < kRaceClasses) {
            b3host::CallResult n{};
            p->raw_class_ = true;
            p->car_count_(a, n);   // (GetCarCount(list, class): the same first two arguments)
            own = std::int32_t(n.v0.w[0]);
            p->game_count_[c] = own;
            if (i < own) p->car_id_(a, r);
            p->raw_class_ = false;
            if (i < own) return;
        }
        const std::vector<int> mine = p->series_cars(c);
        if (i < own || std::size_t(i - own) >= mine.size()) { extra_cars_detail::ret(r, 0); return; }
        const ExtraCar& x = p->cars_[std::size_t(mine[std::size_t(i - own)])];
        extra_cars_detail::ret(r, p->in_thumbnail_ ? x.donor_id() : x.id());
        return;
    }
    if (c >= 0 && c < 9 && p->wt_listing()) {
        // wtextra: GetCarCount's walk counts the joined extra cars in their donors' classes (class_of), GetCarID's does not
        // find them (it reads the class another way): past the class's own cars, the joined ones in the list's order (a
        // picture's lookup: the donor's)
        const std::vector<int> mine = p->wt_joined(c);
        b3host::CallResult n{};
        p->car_count_(a, n);
        const std::int32_t own = std::int32_t(n.v0.w[0]) - std::int32_t(mine.size()), i = std::int32_t(a.gpr[2].w[0]);
        p->game_count_[c] = own;
        if (i < own || std::size_t(i - own) >= mine.size()) { p->car_id_(a, r); return; }
        const ExtraCar& x = p->cars_[std::size_t(mine[std::size_t(i - own)])];
        extra_cars_detail::ret(r, p->in_thumbnail_ ? x.donor_id() : x.id());
        return;
    }
    if (!extra_series(c)) { p->car_id_(a, r); return; }
    const std::vector<int> cars = extra_series_cars(p->cars_, c);
    const std::int32_t i = std::int32_t(a.gpr[2].w[0]);
    if (!p->offered() || i < 0 || std::size_t(i) >= cars.size()) { extra_cars_detail::ret(r, 0); return; }
    const ExtraCar& x = p->cars_[std::size_t(cars[std::size_t(i)])];
    extra_cars_detail::ret(r, p->in_thumbnail_ ? x.donor_id() : x.id());
}
inline void ExtraCars::car_thumbnail(const b3host::CallArgs& a, b3host::CallResult& r) {
    ExtraCars* p = instance();
    if (!extra_series(int(a.gpr[0].w[0])) && !p->wt_listing() && !p->classes_mode()) { p->car_thumbnail_(a, r); return; }   // (wtextra: World Tour's rows)
    p->in_thumbnail_ = true;
    p->car_thumbnail_(a, r);
    p->in_thumbnail_ = false;
}
inline void ExtraCars::row_image(const b3host::CallArgs& a, b3host::CallResult& r) {
    ExtraCars* p = instance();
    if (!extra_series(int(a.gpr[5].w[0])) && !p->wt_listing() && !p->classes_mode()) { p->row_image_(a, r); return; }
    p->in_thumbnail_ = true;
    p->row_image_(a, r);
    p->in_thumbnail_ = false;
}
// GetClassString(class): the series' names (our string ids)
inline void ExtraCars::class_string(const b3host::CallArgs& a, b3host::CallResult& r) {
    ExtraCars* p = instance();
    const int c = int(a.gpr[0].w[0]);
    if (p->layout_series(c)) { extra_cars_detail::ret(r, kExtraStringLayout + std::uint32_t(c - kCustomSeries)); return; }   // custcars
    if (!extra_series(c)) { p->class_string_(a, r); return; }
    extra_cars_detail::ret(r, kExtraStringBase + std::uint32_t(c - kCustomSeries));
}
inline void ExtraCars::can_right(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    if (carousel_self(a) && p->classes_mode() && carousel_idle()) {   // custcars: over the layout's order
        if (p->classes_next(b3host::load<std::int32_t>(kCarouselSeries)) >= 0) ret(r, 1);
        else p->can_right_(a, r);
        return;
    }
    if (carousel_self(a) && p->offered() && carousel_idle() && p->next_series(b3host::load<std::int32_t>(kCarouselSeries)) >= 0) {
        ret(r, 1);
        return;
    }
    p->can_right_(a, r);
}
inline void ExtraCars::step_right(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    if (carousel_self(a) && p->classes_mode() && carousel_idle()) {   // custcars
        const int from = b3host::load<std::int32_t>(kCarouselSeries), to = p->classes_next(from);
        if (to < 0) { p->step_right_(a, r); return; }
        p->list_series(to);   // (IsCarUnlocked: a car the list does not have is locked)
        if (from >= 0 && from < kRaceClasses && to == from + 1) { p->step_right_(a, r); return; }   // (the game's own step)
        carousel_step(to, 3);
        p->note("CUSTOM CARS IN THEIR SERIES: SELECT CAR on series " + std::to_string(to));
        return;
    }
    const int to = carousel_self(a) && p->offered() && carousel_idle() ? p->next_series(b3host::load<std::int32_t>(kCarouselSeries)) : -1;
    if (to < 0) { p->step_right_(a, r); return; }
    p->list_page(to);   // (IsCarUnlocked: a car the list does not have is locked)
    carousel_step(to, 3);
    p->note("SELECT CAR: " + std::string(extra_series_kind(to) == kCustomSeries ? "CUSTOM" : "BETA") +
            (extra_series_page(to) ? " " + std::to_string(extra_series_page(to) + 1) : "") + " (series " + std::to_string(to) + ")");
}
inline void ExtraCars::step_left(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    if (carousel_self(a) && p->classes_mode() && carousel_idle()) {   // custcars
        const int from = b3host::load<std::int32_t>(kCarouselSeries), to = p->classes_prev(from);
        if (to < 0) { p->step_left_(a, r); return; }
        p->list_series(to);
        if (from > 0 && from < kRaceClasses && to == from - 1) { p->step_left_(a, r); return; }   // (the game's own step)
        carousel_step(to, 4);
        p->note("CUSTOM CARS IN THEIR SERIES: SELECT CAR on series " + std::to_string(to));
        return;
    }
    const int to = carousel_self(a) && p->offered() && carousel_idle() ? p->prev_series(b3host::load<std::int32_t>(kCarouselSeries)) : -1;
    if (to < 0) { p->step_left_(a, r); return; }
    if (extra_series(to)) p->list_page(to);
    carousel_step(to, 4);
    if (!extra_series(to)) p->list_base({});   // (the disc's list, and the remembered extra cars if any)
}
inline void ExtraCars::arrows(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    p->arrows_(a, r);
    if (!carousel_self(a) || !p->offered() || !carousel_idle() || b3host::load<std::int32_t>(kCarousel + 0x230u) == 1) return;
    const int at = b3host::load<std::int32_t>(kCarouselSeries);
    if (p->classes_mode() ? p->classes_next(at) < 0 : p->next_series(at) < 0) return;   // (custcars: the layout's order)
    const std::uint32_t o = b3host::load<std::uint32_t>(kCarousel + 0x22Cu) & 0x01FFFFFFu;
    if (o) b3host::store<float>(o + 0x10u + 0xCu, 1.0f);
}
// func_003EB060(id) (a race car's index; -1 for an extra car, as the game): remembered for the name lookup after it
inline void ExtraCars::race_index(const b3host::CallArgs& a, b3host::CallResult& r) {
    ExtraCars* p = instance();
    p->race_index_(a, r);
    p->name_index_ = std::int32_t(r.v0.w[0]) == -1 ? extra_index(p->cars_, extra_cars_detail::u64_of(a.gpr[0])) : -1;
}
// func_003EAE40(index, kind) (a race car's name's string id): -1 right after an extra car's func_003EB060 -> ours
inline void ExtraCars::car_name(const b3host::CallArgs& a, b3host::CallResult& r) {
    ExtraCars* p = instance();
    const int k = p->name_index_;
    p->name_index_ = -1;
    if (k < 0 || std::int32_t(a.gpr[0].w[0]) != -1) { p->car_name_(a, r); return; }
    ++p->counts_.names;
    extra_cars_detail::ret(r, kExtraStringCar0 + std::uint32_t(k));
}
// An extra car's name: its car.ini's, else its donor's with " MOD" (extra_words)
inline std::u16string ExtraCars::name_of(int k) {
    using namespace extra_cars_detail;
    const ExtraCar& c = cars_[std::size_t(k)];
    std::u16string u;
    if (!c.name.empty()) {
        for (char ch : c.name) u += char16_t(static_cast<unsigned char>(ch));
        return u;
    }
    const std::int32_t index = b3host::call_guest<std::int32_t>(kRaceIndex, c.donor_id());
    name_index_ = -1;
    if (index >= 0) {
        const std::uint32_t sid = b3host::call_guest<std::uint32_t>(kRaceName, index, 1);
        const std::uint32_t text = b3host::call_guest<std::uint32_t>(kLookup, kStrings, sid) & 0x01FFFFFFu;
        for (b3host::gaddr q = text; text && q < text + 2 * 40; q += 2) {
            const std::uint16_t ch = b3host::load<std::uint16_t>(q);
            if (!ch) break;
            u += char16_t(ch);
        }
    }
    if (u.empty()) for (char ch : c.donor_name()) u += char16_t(ch);
    return u + extra_utf16(extra_words(platform::disc::language_text()).mod);
}
// func_00271A00(strings, id): our string ids (the series' names, the cars' names)
inline void ExtraCars::lookup(const b3host::CallArgs& a, b3host::CallResult& r) {
    using namespace extra_cars_detail;
    ExtraCars* p = instance();
    const std::uint32_t id = a.gpr[1].w[0];
    // custcars: a layout page's name (the game's class name and the page's number; CUSTOM / BETA), by its text
    if (id >= kExtraStringLayout && id <= kExtraStringLayout + std::uint32_t(127 - kCustomSeries) && p->layout_on_ &&
        (a.gpr[0].w[0] & 0x01FFFFFFu) == kStrings)
        if (const ExtraLayoutPage* pg = p->layout_.page(int(id - kExtraStringLayout) + kCustomSeries)) {
            std::u16string u;
            if (pg->kind < kRaceClasses) {
                const std::uint32_t sid = b3host::call_guest<std::uint32_t>(0x0042DA70u, pg->kind);
                const std::uint32_t text = b3host::call_guest<std::uint32_t>(kLookup, kStrings, sid) & 0x01FFFFFFu;
                for (b3host::gaddr q = text; text && q < text + 2 * 48; q += 2) {
                    const std::uint16_t ch = b3host::load<std::uint16_t>(q);
                    if (!ch) break;
                    u += char16_t(ch);
                }
                for (char ch : " " + std::to_string(pg->number)) u += char16_t(ch);
            } else u = extra_utf16(extra_layout_page_name(*pg, "", extra_words(platform::disc::language_text())));
            if (const auto it = p->layout_texts_.find(u); it != p->layout_texts_.end()) { ret(r, it->second); return; }
            const b3host::gaddr at = guest_arena().alloc("port:extra_cars", std::uint32_t(2 * (u.size() + 1)), 4);
            if (!at) { p->lookup_(a, r); return; }
            for (std::size_t i = 0; i < u.size(); ++i) b3host::store<std::uint16_t>(at + 2u * std::uint32_t(i), std::uint16_t(u[i]));
            b3host::store<std::uint16_t>(at + 2u * std::uint32_t(u.size()), 0);
            p->layout_texts_[u] = at;
            std::string name;
            for (char16_t ch : u) name += ch < 0x80 ? char(ch) : '?';
            std::printf("extra_cars: CUSTOM CARS IN THEIR SERIES: series %d is \"%s\"\n", pg->code, name.c_str());
            std::fflush(stdout);
            ret(r, at);
            return;
        }
    const bool series = id >= kExtraStringBase && extra_series(int(id - kExtraStringBase) + kCustomSeries);
    const bool car = id >= kExtraStringCar0 && id < kExtraStringCar0 + std::uint32_t(p->cars_.size());
    if ((!series && !car) || (a.gpr[0].w[0] & 0x01FFFFFFu) != kStrings) { p->lookup_(a, r); return; }
    // no_room (1.6.0): a car the vehicle list has no room for: its name and extra_words' no_room (a text of its own)
    const bool full = car && p->no_room(int(id - kExtraStringCar0));
    const std::uint32_t key = full ? id | 0x10000u : id;   // (the string ids are below 0x10000)
    if (const auto it = p->texts_.find(key); it != p->texts_.end()) { ret(r, it->second); return; }
    std::u16string u;
    if (series) {
        const std::string language = platform::disc::language_text();   // (a named string: the words are static)
        const ExtraWords& w = extra_words(language);
        const int c = int(id - kExtraStringBase) + kCustomSeries;   // CUSTOM, CUSTOM 2, ..., BETA, BETA 2
        u = extra_utf16(extra_series_kind(c) == kCustomSeries ? w.custom : w.beta);
        if (extra_series_page(c) > 0)
            for (char ch : " " + std::to_string(extra_series_page(c) + 1)) u += char16_t(ch);
    } else u = p->name_of(int(id - kExtraStringCar0));
    if (full) {
        u += extra_utf16(extra_words(platform::disc::language_text()).no_room);
        const ExtraCar& c = p->cars_[std::size_t(id - kExtraStringCar0)];
        std::printf("extra_cars: %s/%s (%s): its name says the vehicle list has no room for it\n", c.cls().c_str(), c.car().c_str(),
                    c.source.c_str());
        std::fflush(stdout);
    }
    const b3host::gaddr at = guest_arena().alloc("port:extra_cars", std::uint32_t(2 * (u.size() + 1)), 4);
    if (!at) { p->lookup_(a, r); return; }
    for (std::size_t i = 0; i < u.size(); ++i) b3host::store<std::uint16_t>(at + 2u * std::uint32_t(i), std::uint16_t(u[i]));
    b3host::store<std::uint16_t>(at + 2u * std::uint32_t(u.size()), 0);
    p->texts_[key] = at;
    ret(r, at);
}

}  // namespace b3native

#endif
