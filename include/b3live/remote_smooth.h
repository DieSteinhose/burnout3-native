// remote_smooth.h -- remotecar (netcode plan step 5, §3b): a remote car drawn without the game's network corrections'
// kinks. Header-only, no dependencies (tests/test_remote_smooth.cpp); used by the renderer (the cars drawn) and by
// native_play (its online per-600 line measures the shown motion with it, tick by tick).
//
// The game moves a network car toward each received record (CB3NetworkCarPhysics::Update: the record extrapolated by the
// lag, then a blend over 10 frames), so every update bends the car's path: a jump from smooth motion a tick of up to tens
// of cm at 40 ms of jitter, metres at high latency. Drawn as the game has it, that shows as the remote car twitching.
//
// The filter: the game's pose is a path through its ticks' poses (the renderer draws the straight line between two ticks),
// so a correction shows as a kink at a tick: the path's speed changes there (its second difference a = M_{k+1} - 2 M_k +
// M_{k-1}, all twelve numbers of the pose). The shown pose is the game's plus an offset O that behaves as a critically
// damped spring (time constant `tau`, 250 ms: so it returns to zero smoothly, without a kink of its own). At a kink -- its position
// part over kMinCm (ordinary driving's change of speed is < 0.3 cm a tick) and under kCutM (a respawn, a reset: there the
// offset is dropped and the car shown where the game has it) -- the offset's speed takes the kink's change of speed away
// (W -= a / dt): the shown path keeps the motion it had and eases into the game's. The game's 10-frame blend of a
// correction (kinks of 6 cm at its start and end at 6 cm a frame) shows as ~1 cm, a 50 cm step as ~5 cm, steady motion
// untouched. Only drawing: the game simulates, collides and takes down against its own pose. shown() re-orthonormalises
// the rotation rows.
// Far cars: the game simulates a remote car only within 125 m of the local one (CB3NetworkCarPhysics::WeWantToDoPhysics
// 0x269B70, 140 m with +0x1A90); beyond, the car is put at each received record and stands still between them (a step of
// the record gap's distance: 7 m at 300 km/h with the game's gap of 5). Such a car (its pose unchanged since the last
// tick while its last two records differ) is dead-reckoned here: carried on along the motion between its last two
// records (position and rotation, at most two record gaps on), so the next record's arrival is only that guess's error, a
// kink the spring eases out. A car that really stands still has two equal records: it stays still. The records arrive
// with the network's jitter (each a tick or two late or early): the guess's error from that, ~2.9 m at 88 m/s for two
// ticks, is what remains -- with 250 ms ~23 cm a tick at worst, the car drawn ~1.9 m behind the truth (150 ms: 38 cm and
// 1.5 m). Placing each record at the sender's time (the game's record age, +0x1A86) would take the jitter out: next step.
// Stalls (extrapcap, a live test: a ~3 s hiccup ended in an 18 m correction, drawn as a snap): a kink of kCutM or more is
// a respawn only when the game says the car crashed -- its last record's crashing flag (+0x1A14, `crash` 1) now or within
// kCrashHoldS (the reset to the track comes as the flag clears) -- and is cut there; any other (a stall's catch-up) is
// glided (up to kGlideMaxM, 50 m: a longer slide looks worse than an honest jump, so past it a cut too): taken as every
// kink is, the spring then at least kGlideTauS until the offset is under kGlideEndM, so the car
// eases over to where the game has it (18 m: ~11 m/s faster than the game's car at most, ~2.5 s; lead 2026-12-15: cut past 50 m). `crash` -1 (not
// known): every kink of kCutM or more is cut, as before. The record interval's average skips an interval over 4 times it
// (a stall's gap).
// The game's simulated cars (a live test 2026-12-15: a remote car drawn as if doing a front wheelie, and driven straight
// through): within the game's physics range (the network car's +0x1A90 on, CB3NetworkCarPhysics::WeWantToDoPhysics: within
// 125 m) the game simulates the remote car and collides with it there -- so it is drawn where the game has it: `sim` 1
// clears the offset and the path is the game's (a drawn car metres from its collision body was a car driven through, its
// rotation offset a car tilted). The offset only ever moves the position: the rotation rows are the game's path (a far
// car's dead reckoning carries its position on, its rotation the last record's). `sim` -1 (not known): as before.
// Use: tick(id, k, M_k) for each tick in order (it takes the kink at tick k - 1, the state then at tick k - 1); the pose
// shown `since` seconds after tick k - 1 is shown(id, since, out): the filter's own path (the game's, dead-reckoned where
// the game holds the car) between its ticks plus the offset.
#ifndef B3LIVE_REMOTE_SMOOTH_H
#define B3LIVE_REMOTE_SMOOTH_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace b3live {

struct Pose34 {   // row vectors (as b3replay::Mat34): x_world = x_local x M; r[3] the position
    double r[4][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0}};
};
inline Pose34 pose_mul(const Pose34& a, const Pose34& b) {   // apply a, then b
    Pose34 o;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 3; ++j)
            o.r[i][j] = a.r[i][0] * b.r[0][j] + a.r[i][1] * b.r[1][j] + a.r[i][2] * b.r[2][j] + (i == 3 ? b.r[3][j] : 0.0);
    return o;
}
inline Pose34 pose_inv(const Pose34& m) {   // affine inverse
    const auto& r = m.r;
    const double det = r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0]) +
                       r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]);
    Pose34 o;
    if (std::fabs(det) < 1e-12) return o;
    o.r[0][0] = (r[1][1] * r[2][2] - r[1][2] * r[2][1]) / det;
    o.r[0][1] = (r[0][2] * r[2][1] - r[0][1] * r[2][2]) / det;
    o.r[0][2] = (r[0][1] * r[1][2] - r[0][2] * r[1][1]) / det;
    o.r[1][0] = (r[1][2] * r[2][0] - r[1][0] * r[2][2]) / det;
    o.r[1][1] = (r[0][0] * r[2][2] - r[0][2] * r[2][0]) / det;
    o.r[1][2] = (r[0][2] * r[1][0] - r[0][0] * r[1][2]) / det;
    o.r[2][0] = (r[1][0] * r[2][1] - r[1][1] * r[2][0]) / det;
    o.r[2][1] = (r[0][1] * r[2][0] - r[0][0] * r[2][1]) / det;
    o.r[2][2] = (r[0][0] * r[1][1] - r[0][1] * r[1][0]) / det;
    for (int j = 0; j < 3; ++j) o.r[3][j] = -(r[3][0] * o.r[0][j] + r[3][1] * o.r[1][j] + r[3][2] * o.r[2][j]);
    return o;
}
inline double pose_dist(const Pose34& a, const Pose34& b) {
    double d = 0;
    for (int j = 0; j < 3; ++j) d += (a.r[3][j] - b.r[3][j]) * (a.r[3][j] - b.r[3][j]);
    return std::sqrt(d);
}
inline bool pose_identity(const Pose34& c, double eps = 1e-6) {
    static const double I[4][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0}};
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 3; ++j) if (std::fabs(c.r[i][j] - I[i][j]) > eps) return false;
    return true;
}

// The network cars' slots (B3World's constructor func_004D45E0: 5 CB3RaceCar of 0x1AA0 at 0x0065D930, vtable 0x004DDDF0):
// a vehicle id there is a remote player's car (never used offline)
constexpr std::uint32_t kNetCarsBase = 0x0065D930u, kNetCarSize = 0x1AA0u, kNetCars = 5;
inline bool is_network_car(std::uint32_t id) { return id >= kNetCarsBase && id < kNetCarsBase + kNetCarSize * kNetCars; }

class RemoteSmooth {
public:
    static constexpr double kMinCm = 1.0, kCutM = 10.0, kMaxGaps = 2.0;
    static constexpr double kCrashHoldS = 1.5, kGlideTauS = 0.6, kGlideEndM = 0.3, kGlideMaxM = 50.0;
    struct Counts { std::uint64_t cuts = 0, glides = 0; double glide_max_m = 0; };
    const Counts& counts() const { return n_; }
    explicit RemoteSmooth(double tau_s = 0.25, double tick_s = 1.0 / 60.0) : tau_(tau_s), dt_(tick_s) {}
    void set_tau(double tau_s) { tau_ = tau_s; }
    // tick k's pose of car `id` as the game has it (a gap or a repeat starts the car again): the kink at tick k - 1 taken
    void tick(std::uint32_t id, std::uint64_t k, const Pose34& game, int crash = -1, int sim = -1) {
        Car& c = car(id);
        if (c.have > 0 && k != c.tick + 1) { const std::uint32_t keep = c.id; c = Car{}; c.id = keep; }
        c.sim = sim == 1;
        if (crash == 1) { c.crashed = true; c.crash_tick = k; }
        // far cars: the game's pose held between records -> carried on along the last two records' motion
        const bool changed = c.have == 0 || differs(game, c.raw);
        // (review) the record interval is learnt only while the game does not simulate the car: simulated, its pose
        // changes every tick (an "interval" of 1); near -> far starts the learning again, or every far interval at a send gap
        // of 5 would look like a stall
        const bool was_sim = c.was_sim;
        c.was_sim = c.sim;
        if (was_sim && !c.sim) { c.recs = 0; c.gap = 0; c.skipped = 0; }
        if (changed && !c.sim) {
            c.rec0 = c.rec1; c.rec0_t = c.rec1_t;
            c.rec1 = game; c.rec1_t = k;
            ++c.recs;
            // the records leave the sender at a steady interval (its send gap) but arrive with the network's jitter: the
            // interval they stand for is the recent arrivals' average, not the last one's
            if (c.recs >= 2) {
                const double iv = double(c.rec1_t - c.rec0_t);
                if (c.gap <= 0) c.gap = iv;
                else if (iv <= 4.0 * c.gap) { c.gap = 0.8 * c.gap + 0.2 * iv; c.skipped = 0; }
                else {   // (a stall's gap skipped -- but 3 in a row are the interval itself, learnt wrong: relearnt from them,
                         // their median; review: a first far tick's change then a record the next gives a "gap" of 1)
                    c.skip_iv[c.skipped % 3] = iv;
                    if (++c.skipped >= 3) {
                        double a = c.skip_iv[0], b = c.skip_iv[1], d = c.skip_iv[2];
                        c.gap = std::max(std::min(a, b), std::min(std::max(a, b), d));
                        c.skipped = 0;
                    }
                }
            }
        }
        Pose34 m = game;
        if (!changed && !c.sim && c.recs >= 2 && c.gap >= 1.0) {
            const double g = c.gap, f = std::min(double(k - c.rec1_t), kMaxGaps * g) / g;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 3; ++j) m.r[i][j] = i == 3 ? c.rec1.r[i][j] + (c.rec1.r[i][j] - c.rec0.r[i][j]) * f : c.rec1.r[i][j];   // (the rotation: the last record's)
            orthonormalise(m, game);
        }
        c.raw = game;
        if (c.have >= 2) {
            if (c.have >= 3) {
                evolve(c.o, c.w, dt_, tau(c));   // (the state: from tick k - 2 to tick k - 1)
                if (c.pend) for (int i = 0; i < 4; ++i) for (int j = 0; j < 3; ++j) c.o[i][j] -= c.pa[i][j];   // (a glide's jump, at its tick)
                if (c.glide && std::sqrt(c.o[3][0] * c.o[3][0] + c.o[3][1] * c.o[3][1] + c.o[3][2] * c.o[3][2]) < kGlideEndM) c.glide = false;
            }
            double a[4][3], pos = 0;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 3; ++j) a[i][j] = m.r[i][j] - 2 * c.m1.r[i][j] + c.m2.r[i][j];
            // a glide's step came as a kink pair (a jump, then the speed back): its second half taken with the first
            if (c.pend) {
                for (int i = 0; i < 4; ++i) for (int j = 0; j < 3; ++j) a[i][j] += c.pa[i][j];
                c.pend = false;
            }
            for (int j = 0; j < 3; ++j) pos += a[3][j] * a[3][j];
            pos = std::sqrt(pos);
            const bool respawn = crash < 0 || pos >= kGlideMaxM ||
                                 (c.crashed && double(k - c.crash_tick) * dt_ <= kCrashHoldS);
            if (pos >= kCutM && respawn) { clear(c); c.glide = false; ++n_.cuts; }
            else if (pos >= kCutM) {   // a stall's catch-up: glided -- the jump taken into the offset at once (as a
                                       // position, not a speed: the spring then starts from rest), its second half next tick
                if (!c.glide) { ++n_.glides; }
                n_.glide_max_m = std::max(n_.glide_max_m, pos);
                c.glide = true;
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 3; ++j) c.pa[i][j] = a[i][j];
                c.pend = true;
            } else if (pos * 100.0 > kMinCm)
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 3; ++j) c.w[i][j] -= a[i][j] / dt_;
        }
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { c.o[i][j] = c.w[i][j] = c.pa[i][j] = 0; }   // (the rotation: the game's)
        if (c.sim) { clear(c); c.glide = false; c.pend = false; }   // (the game simulates it: drawn where its collision body is)
        c.m2 = c.m1;
        c.m1 = m;
        c.tick = k;
        if (c.have < 3) ++c.have;
    }
    // car `id` as shown `since` seconds after its tick k - 1 (the filter's path between its ticks k - 1 and k, carried on
    // past k, plus the offset; the rotation rows orthonormal); false: not known (draw the game's)
    bool shown(std::uint32_t id, double since, Pose34& out) const {
        for (const Car& c : cars_) {
            if (c.id != id || c.have < 3) continue;
            const double f = since / dt_;
            double o[4][3], w[4][3];
            for (int i = 0; i < 4; ++i) for (int j = 0; j < 3; ++j) { o[i][j] = c.o[i][j]; w[i][j] = c.w[i][j]; }
            evolve(o, w, since, tau(c));
            if (c.pend)   // a glide's jump comes in as the path between the ticks takes it
                for (int i = 0; i < 4; ++i) for (int j = 0; j < 3; ++j) o[i][j] -= c.pa[i][j] * std::min(1.0, f);
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 3; ++j) out.r[i][j] = c.m2.r[i][j] + (c.m1.r[i][j] - c.m2.r[i][j]) * f + o[i][j];
            orthonormalise(out, c.m1);
            return true;
        }
        return false;
    }
    void reset() { cars_.clear(); }

private:
    struct Car {
        std::uint32_t id = 0;
        int have = 0;
        std::uint64_t tick = 0;
        Pose34 m1, m2;                       // the filter's path at ticks k, k - 1 (the game's, or dead-reckoned)
        Pose34 raw;                          // the game's pose at the last tick
        Pose34 rec0, rec1;                   // the last two records (the game's pose where it changed)
        std::uint64_t rec0_t = 0, rec1_t = 0;
        int recs = 0;
        double gap = 0;                      // the records' interval (ticks), averaged
        double o[4][3] = {}, w[4][3] = {};   // the offset and its speed
        bool glide = false;                  // a stall's catch-up under way (the slower spring)
        bool sim = false;                    // the game simulates it this tick (the network car's +0x1A90): no offset
        bool was_sim = false;                // (the tick before's)
        int skipped = 0;                     // record intervals in a row skipped as stalls
        double skip_iv[3] = {};
        bool pend = false;                   // a glide's jump taken: its kink pair's second half due next tick
        double pa[4][3] = {};
        bool crashed = false;                // its record said crashing, last at crash_tick
        std::uint64_t crash_tick = 0;
    };
    double tau(const Car& c) const { return c.glide ? std::max(tau_, kGlideTauS) : tau_; }
    static bool differs(const Pose34& a, const Pose34& b) {
        for (int i = 0; i < 4; ++i) for (int j = 0; j < 3; ++j) if (std::fabs(a.r[i][j] - b.r[i][j]) > (i == 3 ? 1e-4 : 1e-6)) return true;
        return false;
    }
    static void clear(Car& c) { for (int i = 0; i < 4; ++i) for (int j = 0; j < 3; ++j) c.o[i][j] = c.w[i][j] = 0; }
    static void evolve(double o[4][3], double w[4][3], double dt, double tau) {   // the critically damped spring, exactly over dt
        if (tau <= 0) { for (int i = 0; i < 4; ++i) for (int j = 0; j < 3; ++j) o[i][j] = w[i][j] = 0; return; }
        const double w0 = 1.0 / tau, e = std::exp(-w0 * dt);
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 3; ++j) {
                const double oo = o[i][j], ww = w[i][j], b = (ww + w0 * oo) * dt;
                o[i][j] = (oo + b) * e;
                w[i][j] = (ww - w0 * b) * e;
            }
    }
    // the rotation rows (right, up, at) made orthonormal again, each row keeping the scale of the game's (Gram-Schmidt
    // from `at`, the car's heading)
    static void orthonormalise(Pose34& p, const Pose34& game) {
        auto len = [](const double* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
        double* r = p.r[0]; double* u = p.r[1]; double* f = p.r[2];
        const double sr = len(game.r[0]), su = len(game.r[1]), sf = len(game.r[2]);
        double lf = len(f);
        if (lf < 1e-9) { p = game; return; }
        for (double& x : p.r[2]) x /= lf;
        double d = u[0] * f[0] + u[1] * f[1] + u[2] * f[2];
        for (int k = 0; k < 3; ++k) u[k] -= d * f[k];
        double lu = len(u);
        if (lu < 1e-9) { p = game; return; }
        for (int k = 0; k < 3; ++k) u[k] /= lu;
        // right = up x at, with the game's handedness (the sign of its own right . (up x at))
        double c[3] = {u[1] * f[2] - u[2] * f[1], u[2] * f[0] - u[0] * f[2], u[0] * f[1] - u[1] * f[0]};
        const double* gr = game.r[0]; const double* gu = game.r[1]; const double* gf = game.r[2];
        const double gc[3] = {gu[1] * gf[2] - gu[2] * gf[1], gu[2] * gf[0] - gu[0] * gf[2], gu[0] * gf[1] - gu[1] * gf[0]};
        const double hand = (gr[0] * gc[0] + gr[1] * gc[1] + gr[2] * gc[2]) < 0 ? -1.0 : 1.0;
        for (int k = 0; k < 3; ++k) { r[k] = hand * c[k] * sr; u[k] *= su; f[k] *= sf; }
    }
    Car& car(std::uint32_t id) {
        for (Car& c : cars_) if (c.id == id) return c;
        cars_.push_back(Car{});
        cars_.back().id = id;
        return cars_.back();
    }
    double tau_, dt_;
    std::vector<Car> cars_;
    Counts n_;
};

}  // namespace b3live

#endif
