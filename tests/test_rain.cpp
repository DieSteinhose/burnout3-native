// The falling rain (weather, remaster-features §38; src/b3replay/rain.h): drawn only and deterministic. The drops keep
// their places in the world as the camera moves, fall with time, are left out under a roof, and streak longer when the
// camera moves fast.
#include "test.h"

#include "rain.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

using b3replay::Camera;
using b3replay::CoronaQuad;
using b3replay::Rain;
using b3replay::RainLook;

Camera camera_at(float x, float y, float z) {   // looking along +z
    Camera c;
    c.valid = true;
    c.m.r[0][0] = -1; c.m.r[0][1] = 0; c.m.r[0][2] = 0;
    c.m.r[1][0] = 0; c.m.r[1][1] = 1; c.m.r[1][2] = 0;
    c.m.r[2][0] = 0; c.m.r[2][1] = 0; c.m.r[2][2] = 1;
    c.m.r[3][0] = x; c.m.r[3][1] = y; c.m.r[3][2] = z;
    return c;
}

float streak_length(const CoronaQuad& q) {
    float d2 = 0;
    for (int k = 0; k < 3; ++k) d2 += (q.corner[3][k] - q.corner[0][k]) * (q.corner[3][k] - q.corner[0][k]);
    return std::sqrt(d2);
}

bool same(const std::vector<CoronaQuad>& a, const std::vector<CoronaQuad>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        for (int c = 0; c < 4; ++c)
            for (int k = 0; k < 3; ++k)
                if (a[i].corner[c][k] != b[i].corner[c][k]) return false;
    return true;
}

}  // namespace

TEST(deterministic_and_visible_ahead) {
    Rain a, b;
    std::vector<CoronaQuad> qa, qb;
    a.build(camera_at(10, 2, 30), 12.5, 1.0f, false, nullptr, qa);
    b.build(camera_at(10, 2, 30), 12.5, 1.0f, false, nullptr, qb);
    CHECK(qa.size() > 300 && qa.size() < 3200 && same(qa, qb));
    for (const CoronaQuad& q : qa) CHECK(q.depth >= 0.4f && q.rgb[0] > 0);
    std::vector<CoronaQuad> none;
    a.build(camera_at(10, 2, 30), 12.6, 0.0f, false, nullptr, none);   // gain 0: no rain
    CHECK(none.empty());
}

TEST(drops_stay_in_the_world_and_fall) {
    // the camera a metre to the side at the same time: the drops it still sees are at the same world places
    Rain a, b;
    std::vector<CoronaQuad> q0, q1;
    a.build(camera_at(0, 2, 0), 5.0, 1.0f, false, nullptr, q0);
    b.build(camera_at(1, 2, 0), 5.0, 1.0f, false, nullptr, q1);
    int shared = 0;
    for (const CoronaQuad& x : q0)
        for (const CoronaQuad& y : q1)
            if (std::fabs(x.corner[0][0] + x.corner[1][0] - y.corner[0][0] - y.corner[1][0]) < 1e-3f &&
                std::fabs(x.corner[0][1] + x.corner[1][1] - y.corner[0][1] - y.corner[1][1]) < 1e-3f && std::fabs(x.corner[0][2] + x.corner[1][2] - y.corner[0][2] - y.corner[1][2]) < 1e-3f) {
                ++shared;
                break;
            }
    CHECK(shared > int(q0.size()) / 2);
    // later, the same camera: the drops lower (each one's head below where it was, or wrapped to the top)
    Rain c;
    std::vector<CoronaQuad> t0, t1;
    c.build(camera_at(0, 2, 0), 5.0, 1.0f, false, nullptr, t0);
    Rain d;
    d.build(camera_at(0, 2, 0), 5.05, 1.0f, false, nullptr, t1);
    CHECK(!same(t0, t1));
}

TEST(no_rain_under_a_roof) {
    Rain a;
    std::vector<CoronaQuad> q;
    a.build(camera_at(0, 2, 0), 3.0, 1.0f, false, [](const float* p) { return p[2] < 8.0f; }, q);   // a roof over z < 8
    CHECK(!q.empty());
    for (const CoronaQuad& x : q) CHECK(x.corner[0][2] >= 7.9f);
    a.build(camera_at(0, 2, 0), 3.1, 1.0f, false, [](const float*) { return true; }, q);   // inside a tunnel
    CHECK(q.empty());
}

TEST(longer_streaks_at_speed) {
    // standing: streaks of about the fall over the exposure (the shortest kept); at 50 m/s forward: much longer
    RainLook look;
    Rain still, fast;
    std::vector<CoronaQuad> qs, qf;
    still.build(camera_at(0, 2, 0), 1.0, 1.0f, false, nullptr, qs, look);
    still.build(camera_at(0, 2, 0), 1.0 + 1.0 / 30.0, 1.0f, false, nullptr, qs, look);
    fast.build(camera_at(0, 2, 0), 1.0, 1.0f, false, nullptr, qf, look);
    for (int i = 1; i <= 4; ++i) fast.build(camera_at(0, 2, 50.0f * float(i) / 30.0f), 1.0 + double(i) / 30.0, 1.0f, false, nullptr, qf, look);
    CHECK(!qs.empty() && !qf.empty());
    double ls = 0, lf = 0;
    for (const CoronaQuad& q : qs) ls += streak_length(q);
    for (const CoronaQuad& q : qf) lf += streak_length(q);
    ls /= double(qs.size());
    lf /= double(qf.size());
    CHECK(ls < 0.45 && lf > 1.0 && lf <= look.max_len + 0.01);
    // night: dimmer
    Rain n;
    std::vector<CoronaQuad> qn;
    n.build(camera_at(0, 2, 0), 1.0 + 1.0 / 30.0, 1.0f, true, nullptr, qn, look);   // (the still camera's last time)
    int sum_day = 0, sum_night = 0;
    for (const CoronaQuad& q : qs) sum_day += q.rgb[0];
    for (const CoronaQuad& q : qn) sum_night += q.rgb[0];
    CHECK(qn.size() == qs.size() && sum_night < sum_day);
}

TEST(lens_drops) {
    // deterministic; none without rain; at speed they run outward (on average farther from the centre)
    float a[24][4], b[24][4];
    const int na = b3replay::lens_drops(12.3, 1.0f, 0.0f, 16.0f / 9.0f, a, 24);
    const int nb = b3replay::lens_drops(12.3, 1.0f, 0.0f, 16.0f / 9.0f, b, 24);
    CHECK(na > 4 && na <= 16 && na == nb);
    for (int i = 0; i < na; ++i) CHECK(a[i][0] == b[i][0] && a[i][3] > 0.0f && a[i][2] >= 0.01f);
    CHECK(b3replay::lens_drops(12.3, 0.0f, 0.0f, 1.5f, a, 24) == 0);
    double still = 0, fast = 0;
    int ns = 0, nf = 0;
    for (int k = 0; k < 200; ++k) {
        const double t = 3.0 + 0.1 * k;
        const int n0 = b3replay::lens_drops(t, 1.0f, 0.0f, 1.5f, a, 24), n1 = b3replay::lens_drops(t, 1.0f, 45.0f, 1.5f, b, 24);
        for (int i = 0; i < n0; ++i) still += std::hypot(a[i][0] - 0.5, a[i][1] - 0.42), ++ns;
        for (int i = 0; i < n1; ++i) fast += std::hypot(b[i][0] - 0.5, b[i][1] - 0.42), ++nf;
    }
    CHECK(ns > 0 && nf > 0 && fast / nf > 1.1 * still / ns && nf < ns);
}

TEST(strength_slots) {
    // rainwet: RAIN STRENGTH's slots: more drops with more slots (16 by default, the same drops)
    float a[24][4], b[24][4];
    CHECK(b3replay::lens_drops(12.3, 1.0f, 0.0f, 16.0f / 9.0f, a, 24) == b3replay::lens_drops(12.3, 1.0f, 0.0f, 16.0f / 9.0f, b, 24, 16));
    int few = 0, many = 0;
    for (int k = 0; k < 100; ++k) {
        few += b3replay::lens_drops(30.0 + 0.1 * k, 1.0f, 0.0f, 1.5f, a, 24, 10);
        many += b3replay::lens_drops(30.0 + 0.1 * k, 1.0f, 0.0f, 1.5f, b, 24, 24);
    }
    CHECK(many > few * 3 / 2);
}

// nightperf: CellMemo keeps a cell's answer until a newer cell takes its slot, and never answers for a cell it was not told
TEST(cell_memo) {
    b3replay::CellMemo<float> m;
    float v = 0;
    CHECK(!m.find(42, v));   // (empty: no table yet)
    m.put(42, 1.5f);
    CHECK(m.find(42, v) && v == 1.5f);
    CHECK(!m.find(43, v));
    m.put(0, -2.0f);   // (key 0 is a cell like any other)
    CHECK(m.find(0, v) && v == -2.0f);
    m.put(~std::uint64_t(0), 3.0f);   // (and all ones: the cell at -1, -1, -1)
    CHECK(m.find(~std::uint64_t(0), v) && v == 3.0f);
    b3replay::CellMemo<bool> roof;   // (bool: kept as bytes)
    bool r = false;
    roof.put(7, true);
    CHECK(roof.find(7, r) && r);
    // many cells: every answer found is the one put for that cell (a slot taken by another cell answers nothing for the
    // first), and most recent cells are still there
    int found = 0, wrong = 0;
    for (std::uint64_t k = 1000; k < 1000 + 50000; ++k) m.put(k * 7919u, float(k));
    for (std::uint64_t k = 1000; k < 1000 + 50000; ++k)
        if (m.find(k * 7919u, v)) {
            ++found;
            wrong += v != float(k);
        }
    CHECK(wrong == 0);
    CHECK(found > 40000);
    m.clear();
    CHECK(!m.find(42, v) && m.size() == 0);
}

// readfix (R35): the wheel spray streams back by the distance travelled -- a small change of speed late in a session
// moves the puffs by about that frame's travel, not by several puffs (the session's time by the speed, as it was)
TEST(spray_streams_smoothly_late_in_a_session) {
    b3replay::Spray spray;
    const Camera cam = camera_at(0, 2, -10);
    b3replay::Vehicle v;
    v.id = 0x1000;
    v.kind = b3replay::VehicleKind::kTraffic;
    v.radius = 2.5f;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) v.main.r[i][j] = i == j ? 1.0f : 0.0f;
    const b3replay::SprayLook look;
    const double dt = 1.0 / 60.0, t0 = 300.0;
    double z = 0;
    float last_d0 = -1, worst = 0;
    for (int f = 0; f < 90; ++f) {
        const double speed = f < 45 ? 20.0 : 20.0 + 0.01 * double(f - 44);   // (a tiny, steady pick-up after 45 frames)
        z += speed * dt;
        v.main.r[3][0] = 0; v.main.r[3][1] = 0; v.main.r[3][2] = float(z);
        std::vector<CoronaQuad> q;
        spray.build({v}, cam, t0 + dt * f, false, nullptr, q, look);
        if (q.empty()) continue;
        // the nearest puff's distance back from its wheel (the wheels' z: the car's - len), mod the spacing
        const float len = std::clamp(v.radius * 0.55f, 1.0f, 3.5f);
        float d0 = 1e9f;
        for (const CoronaQuad& c : q) {
            float cz = 0;
            for (int k = 0; k < 4; ++k) cz += c.corner[k][2] * 0.25f;
            d0 = std::min(d0, float(z) - len - cz);
        }
        if (f > 50 && last_d0 >= 0) {   // (speeds settled: the puffs move back ~0.33 m a frame, wrapping at a spacing)
            const float k = std::clamp((20.0f - look.v0) / (look.v1 - look.v0), 0.0f, 1.0f), sp = look.spacing * (0.6f + 0.4f * k);
            float step = d0 - last_d0;
            if (step < -0.5f * sp) step += sp;
            worst = std::max(worst, std::fabs(step - float(speed * dt)));
        }
        last_d0 = d0;
    }
    CHECK(last_d0 >= 0);
    CHECK(worst < 0.06f);
}

TEST_MAIN("rain (weather)")
