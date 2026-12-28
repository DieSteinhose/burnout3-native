// traffic_body_watch.h -- checks only (native_play --strict with B3NATIVE_TRAFFIC_BODY_WATCH=1): the traffic vehicles'
// physics bodies watched, to name the path that leaves a vehicle naming a body it no longer has. A removal with such a
// name runs ExtractActiveBody's endless search (CB3PhysicsManager::ExtractActiveBody 0x1B7C00, retail's own: no end)
// past guest RAM. Each kind of fault is logged with the vehicle's history (its last generation, crash, removals), and
// It only reports: nothing is skipped or repaired, so a check runs the game players get. Every finding is a line
// "traffic_body_watch: FAULT ..." (online_pkgcheck.sh fails on it); once a race (at the next one's start, and at the
// end of the run) "traffic_body_watch: race summary ...": the online dead queue's greatest depth, its countdowns
// written while still running (more than 32 dead within 120 frames), and the wrecks dying on a slot born again.
//   AddTrafficVehicle 0x1B85F0       a vehicle that owns a body already (one object, two type-3 bodies)
//   RemoveTrafficVehicle 0x1B84A0    +0x16C not one of this vehicle's bodies (0, past the count, another type / owner)
//   ExtractActiveBody 0x1B7C00       an index in no endpoint list
//   AddToDeadTrafficList 0x163E90    a vehicle already on the free list or the online dead queue; that queue past 32
//   CrashTrafficBody 0x1B41D0        a cab's or trailer's partner body (type 3) not found: the entry past the list crashed
//   StartCrashing 0x167D10           (its time, for the history)
//   UpdateActiveBodyList 0x1B7F30    a traffic body (type 3) extracted while its vehicle still names it
#ifndef B3NATIVE_TRAFFIC_BODY_WATCH_H
#define B3NATIVE_TRAFFIC_BODY_WATCH_H

#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"
#include "platform.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace b3native {

class TrafficBodyWatch {
public:
    static bool requested(bool check_run) {
        const char* e = check_run ? std::getenv("B3NATIVE_TRAFFIC_BODY_WATCH") : nullptr;
        return e && e[0] == '1';
    }
    bool install(HookTable& hooks) {
        std::vector<Hook> specs;
        const auto add = [&](b3host::gaddr a, HookEntry f, HookEntry* next) { if (hooks.has_row(a)) specs.push_back({a, HookLayer::kPort, f, next}); };
        add(kAddTraffic, &add_traffic, &add_traffic_next_);
        add(kRemoveTraffic, &remove_traffic, &remove_traffic_next_);
        add(kExtract, &extract, &extract_next_);
        add(kAddToDead, &add_to_dead, &add_to_dead_next_);
        add(kCrashBody, &crash_body, &crash_body_next_);
        add(kStartCrashing, &start_crashing, &start_crashing_next_);
        add(kUpdateBodies, &update_bodies, &update_bodies_next_);
        add(kTrafficPrepare, &traffic_prepare, &traffic_prepare_next_);
        if (specs.empty()) return false;
        std::string error;
        if (!hooks.install("port:traffic_body_watch", specs, &error)) {
            std::fprintf(stderr, "traffic_body_watch: %s\n", error.c_str());
            return false;
        }
        std::atexit([] { summary(); });
        std::printf("traffic_body_watch: on (%zu functions watched; it only reports)\n", specs.size());
        std::fflush(stdout);
        return true;
    }

private:
    static constexpr b3host::gaddr kAddTraffic = 0x001B85F0u, kRemoveTraffic = 0x001B84A0u, kExtract = 0x001B7C00u,
                                   kAddToDead = 0x00163E90u, kCrashBody = 0x001B41D0u, kStartCrashing = 0x00167D10u,
                                   kUpdateBodies = 0x001B7F30u, kTrafficPrepare = 0x00166F50u;
    static constexpr b3host::gaddr kTraffic = 0x00527440u, kVehicles = kTraffic + 0x127D0u, kOnline = 0x01E65499u;
    static constexpr std::uint32_t kVehicleSize = 0x180u, kBodySize = 0x30u;
    static inline HookEntry add_traffic_next_ = nullptr, remove_traffic_next_ = nullptr, extract_next_ = nullptr,
                            add_to_dead_next_ = nullptr, crash_body_next_ = nullptr, start_crashing_next_ = nullptr,
                            update_bodies_next_ = nullptr, traffic_prepare_next_ = nullptr;

    struct Hist { std::uint64_t made = 0, crashed = 0, dead = 0, removed = 0; unsigned deads = 0, removes = 0; };
    static std::array<Hist, 254>& hist() { static std::array<Hist, 254> h{}; return h; }
    static b3host::gaddr g(std::uint32_t v) { return v & 0x01FFFFFFu; }
    static int vindex(b3host::gaddr v) {
        if (v < kVehicles || (v - kVehicles) % kVehicleSize != 0) return -1;
        const std::uint32_t i = (v - kVehicles) / kVehicleSize;
        return i < 254 ? int(i) : -1;
    }
    static std::uint64_t now() { return platform::vblank_count(); }
    struct Race { unsigned queue_max = 0, overwritten = 0, reborn_wreck_deaths = 0, dead = 0; };
    static Race& race() { static Race r; return r; }
    static void summary() {
        Race& r = race();
        std::fprintf(stderr, "traffic_body_watch: race summary VBlank %llu: online dead queue at most %u deep (32 countdowns), %u countdowns written while "
                     "still running, %u wrecks dying on a slot born again, %u vehicles put on the dead list\n",
                     static_cast<unsigned long long>(now()), r.queue_max, r.overwritten, r.reborn_wreck_deaths, r.dead);
        std::fflush(stderr);
        r = Race{};
    }
    static void traffic_prepare(const b3host::CallArgs& a, b3host::CallResult& r) {   // a race's traffic made: the last one's summary
        if (race().dead) summary();
        traffic_prepare_next_(a, r);
    }
    static std::string about(b3host::gaddr v) {   // a vehicle: index, category, flags, body name, links, history
        char b[320];
        const int i = vindex(v);
        const Hist h = i >= 0 ? hist()[std::size_t(i)] : Hist{};
        std::snprintf(b, sizeof b, "vehicle %d (%08X: cat %u flags %02X state %02X body %08X cab %08X trailer %08X; made %llu, crashed %llu, dead %llu x%u, removed %llu x%u)",
                      i, v, b3host::load<std::uint8_t>(v + 0x173u), b3host::load<std::uint8_t>(v + 0x174u), b3host::load<std::uint8_t>(v + 0x17Au),
                      b3host::load<std::uint32_t>(v + 0x16Cu), b3host::load<std::uint32_t>(v + 0x10Cu), b3host::load<std::uint32_t>(v + 0x110u),
                      static_cast<unsigned long long>(h.made), static_cast<unsigned long long>(h.crashed), static_cast<unsigned long long>(h.dead), h.deads,
                      static_cast<unsigned long long>(h.removed), h.removes);
        return b;
    }
    static void say(int kind, const std::string& line) {   // each kind: its first 40 lines, then every 100th
        static std::array<unsigned, 9> n{};
        const unsigned k = ++n[std::size_t(kind)];
        if (k <= 40 || k % 100 == 0) {
            std::fprintf(stderr, "traffic_body_watch: FAULT VBlank %llu: %s%s\n", static_cast<unsigned long long>(now()), line.c_str(),
                         k > 40 ? (" (" + std::to_string(k) + " of this kind)").c_str() : "");
            std::fflush(stderr);
        }
    }
    static int body_of(b3host::gaddr pm, b3host::gaddr owner, int skip = -1) {   // a type-3 body naming `owner`, else -1
        const int n = b3host::load<std::int32_t>(pm + 0x1CB70u);
        for (int i = 0; i < n && i < 0x1000; ++i) {
            if (i == skip) continue;
            const b3host::gaddr e = pm + 0x70u + kBodySize * std::uint32_t(i);
            if (b3host::load<std::int8_t>(e) == 3 && g(b3host::load<std::uint32_t>(e + 0xCu)) == owner) return i;
        }
        return -1;
    }

    // every live vehicle that should have a body (active, not crashing, made with one) names a type-3 body of its own;
    // one that does not is said once (online: a wreck's move or death writes the field_16C of the vehicle it came from)
    static void sweep(b3host::gaddr pm, const char* where, b3host::gaddr skip = 0) {
        static std::array<std::uint32_t, 254> said = [] { std::array<std::uint32_t, 254> a{}; a.fill(0xFFFFFFFFu); return a; }();
        const int n = b3host::load<std::int32_t>(pm + 0x1CB70u);
        for (int i = 0; i < 254; ++i) {
            const b3host::gaddr v = kVehicles + kVehicleSize * std::uint32_t(i);
            if (v == skip) continue;   // (the vehicle in its own removal: AddToDeadTrafficList clears its active bit after it)
            const std::uint8_t f = b3host::load<std::uint8_t>(v + 0x174u), cat = b3host::load<std::uint8_t>(v + 0x173u);
            if (!(f & 1) || (f & 2) || ((f & 4) && cat != 8)) { said[std::size_t(i)] = 0xFFFFFFFFu; continue; }
            const b3host::gaddr ent = g(b3host::load<std::uint32_t>(v + 0x16Cu)), base = pm + 0x70u;
            bool ok = ent >= base && (ent - base) % kBodySize == 0 && int((ent - base) / kBodySize) < n &&
                      b3host::load<std::int8_t>(ent) == 3 && g(b3host::load<std::uint32_t>(ent + 0xCu)) == v;
            if (ok) { said[std::size_t(i)] = 0xFFFFFFFFu; continue; }
            if (said[std::size_t(i)] == ent) continue;
            said[std::size_t(i)] = ent;
            const int idx = ent >= base ? int((ent - base) / kBodySize) : -1;
            say(7, std::string("after ") + where + ": a live vehicle names no body of its own -- " + about(v) + "; it names body " + std::to_string(idx) +
                   (idx >= 0 && idx < n ? " (type " + std::to_string(b3host::load<std::int8_t>(ent)) + ", owner " + std::to_string(g(b3host::load<std::uint32_t>(ent + 0xCu))) + ")" : " (none: past the count or 0)") +
                   "; its own type-3 body: " + std::to_string(body_of(pm, v)) + "; online " + std::to_string(b3host::load<std::uint8_t>(kOnline)));
        }
    }
    static void add_traffic(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr pm = g(a.gpr[0].w[0]), v = g(a.gpr[1].w[0]);
        if (const int k = body_of(pm, v); k >= 0) say(0, "AddTrafficVehicle: a second body for " + about(v) + ": body " + std::to_string(k) + " names it already");
        add_traffic_next_(a, r);
        if (const int i = vindex(v); i >= 0) hist()[std::size_t(i)].made = now();
    }
    static void remove_traffic(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr pm = g(a.gpr[0].w[0]), v = g(a.gpr[1].w[0]);
        const b3host::gaddr ent = g(b3host::load<std::uint32_t>(v + 0x16Cu)), base = pm + 0x70u;
        const int n = b3host::load<std::int32_t>(pm + 0x1CB70u);
        std::string why;
        if (ent == 0) why = "no body (+0x16C 0)";
        else if (ent < base || (ent - base) % kBodySize != 0) why = "+0x16C not a body entry";
        else {
            const int idx = int((ent - base) / kBodySize);
            if (idx >= n) why = "+0x16C names body " + std::to_string(idx) + ", past the count " + std::to_string(n);
            else if (b3host::load<std::int8_t>(ent) != 3) why = "body " + std::to_string(idx) + " is of type " + std::to_string(b3host::load<std::int8_t>(ent));
            else if (g(b3host::load<std::uint32_t>(ent + 0xCu)) != v) why = "body " + std::to_string(idx) + " names another owner " + std::to_string(vindex(g(b3host::load<std::uint32_t>(ent + 0xCu))));
        }
        const int i = vindex(v);
        if (!why.empty()) {
            const int own = body_of(pm, v);
            say(1, "RemoveTrafficVehicle: " + why + " -- " + about(v) + "; a type-3 body naming it: " + std::to_string(own) +
                   "; online " + std::to_string(b3host::load<std::uint8_t>(kOnline)));
        }
        remove_traffic_next_(a, r);
        if (i >= 0) { hist()[std::size_t(i)].removed = now(); ++hist()[std::size_t(i)].removes; }
        sweep(pm, "RemoveTrafficVehicle", v);
    }
    static void extract(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr pm = g(a.gpr[0].w[0]);
        const int idx = static_cast<int>(a.gpr[1].w[0]);
        const int m = b3host::load<std::int32_t>(pm + 0x1CB74u);
        bool found = false;
        for (int k = 0; k < m && k < 0x990; ++k)
            if (b3host::load<std::int16_t>(pm + 0xE5F0u + 8u * std::uint32_t(k) + 4u) == idx) { found = true; break; }
        if (!found)
            say(2, "ExtractActiveBody: body " + std::to_string(idx) + " in no endpoint list (" + std::to_string(m) + " endpoints, " +
                   std::to_string(b3host::load<std::int32_t>(pm + 0x1CB70u)) + " bodies)");
        extract_next_(a, r);
    }
    static void add_to_dead(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr ts = g(a.gpr[0].w[0]), v = g(a.gpr[1].w[0]);
        const auto on_list = [&](b3host::gaddr head, int* depth) {
            int d = 0;
            bool on = false;
            for (b3host::gaddr p = g(b3host::load<std::uint32_t>(ts + head)); p != 0 && d < 300; p = g(b3host::load<std::uint32_t>(p + 0x108u)), ++d)
                if (p == v) on = true;
            if (depth) *depth = d;
            return on;
        };
        int qd = 0;
        const bool in_free = on_list(0x36364u, nullptr), in_queue = on_list(0x36370u, &qd);
        if (in_free || in_queue)
            say(3, std::string("AddToDeadTrafficList: ") + (in_free ? "on the free list already" : "in the dead queue already") + " -- " + about(v));
        ++race().dead;
        if (b3host::load<std::uint8_t>(kOnline) != 0) {
            if (qd + 1u > race().queue_max) race().queue_max = unsigned(qd) + 1u;
            if (qd >= 32) ++race().overwritten;   // (the 33rd: its countdown slot is one still running)
        }
        add_to_dead_next_(a, r);
        if (const int i = vindex(v); i >= 0) { hist()[std::size_t(i)].dead = now(); ++hist()[std::size_t(i)].deads; }
    }
    static void crash_body(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr pm = g(a.gpr[0].w[0]), body = g(a.gpr[1].w[0]);
        const bool p4 = a.gpr[5].w[0] & 0xFF, p5 = a.gpr[6].w[0] & 0xFF;
        const b3host::gaddr v = g(b3host::load<std::uint32_t>(body + 0xCu));
        const b3host::gaddr trailer = g(b3host::load<std::uint32_t>(v + 0x110u)), cab = g(b3host::load<std::uint32_t>(v + 0x10Cu));
        if (p5 && trailer && body_of(pm, trailer) < 0)
            say(5, "CrashTrafficBody: the trailer's body not found (the entry past the list crashed in its place) -- " + about(v) + "; its trailer " + about(trailer));
        if (p4 && cab && body_of(pm, cab) < 0)
            say(5, "CrashTrafficBody: the cab's body not found (the entry past the list crashed in its place) -- " + about(v) + "; its cab " + about(cab));
        crash_body_next_(a, r);
    }
    static void start_crashing(const b3host::CallArgs& a, b3host::CallResult& r) {
        if (const int i = vindex(g(a.gpr[0].w[0])); i >= 0) hist()[std::size_t(i)].crashed = now();
        start_crashing_next_(a, r);
    }
    static void update_bodies(const b3host::CallArgs& a, b3host::CallResult& r) {
        const b3host::gaddr pm = g(a.gpr[0].w[0]);
        const int n = b3host::load<std::int32_t>(pm + 0x1CB70u);
        for (int i = 0; i < n && i < 0x1000; ++i) {
            const b3host::gaddr e = pm + 0x70u + kBodySize * std::uint32_t(i);
            // (online: a dying wreck -- type 4 -- writes the field_16C of the vehicle it came from: is that vehicle live again?)
            if (b3host::load<std::uint8_t>(e + 1u) == 1 && b3host::load<std::int8_t>(e) == 4 && b3host::load<std::uint8_t>(kOnline) != 0) {
                const b3host::gaddr tp = g(b3host::load<std::uint32_t>(e + 0xCu));
                const unsigned slot = tp ? b3host::load<std::uint8_t>(tp + 0x2429u) : 255u;
                if (slot < 254) {
                    const b3host::gaddr v = kVehicles + kVehicleSize * slot;
                    if (g(b3host::load<std::uint32_t>(v + 0x16Cu)) != e) ++race().reborn_wreck_deaths;   // (the precursor: a fault if the name is lost)
                }
            }
            if (b3host::load<std::uint8_t>(e + 1u) != 1 || b3host::load<std::int8_t>(e) != 3) continue;
            const b3host::gaddr v = g(b3host::load<std::uint32_t>(e + 0xCu));
            if (v && g(b3host::load<std::uint32_t>(v + 0x16Cu)) == e)
                say(6, "UpdateActiveBodyList: traffic body " + std::to_string(i) + " extracted while its vehicle names it -- " + about(v));
        }
        update_bodies_next_(a, r);
        sweep(pm, "UpdateActiveBodyList");
    }
};

}  // namespace b3native

#endif
