// incar (private branch, B3_INCAR=1): the bonnet view's pure parts (src/b3replay/incar.h) -- the windscreen and the eye
// from a car model, the box fallback, the camera, the projection, the windscreen's pair of wipers.
#include "test.h"

#include "incar.h"

#include <cmath>

namespace {

using namespace b3replay;

// a windscreen: a sloped quad of body glass (part L0, material 0x300), from (|x| <= 0.6, y 0.6, z 0.8) up and back to
// (y 1.0, z 0.2), its normal forward and up; and an opaque body quad that must be ignored
b3asset::Model screen_model() {
    b3asset::Model m;
    const float n[3] = {0.0f, 0.707f, 0.707f};
    const float p[4][3] = {{-0.6f, 0.6f, 0.8f}, {0.6f, 0.6f, 0.8f}, {0.6f, 1.0f, 0.2f}, {-0.6f, 1.0f, 0.2f}};
    for (const auto& q : p) {
        b3asset::Vertex v{};
        for (int k = 0; k < 3; ++k) { v.pos[k] = q[k]; v.normal[k] = n[k]; }
        m.vertices.push_back(v);
    }
    for (std::uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(i);
    b3asset::DrawRange glass;
    glass.part = "L0";
    glass.material = 0x300;
    glass.first_index = 0;
    glass.index_count = 6;
    m.draws.push_back(glass);
    b3asset::Vertex roof{};
    roof.pos[1] = 2.0f;
    roof.pos[2] = 0.5f;
    roof.normal[1] = 1.0f;
    m.vertices.push_back(roof);
    m.vertices.push_back(roof);
    m.vertices.push_back(roof);
    for (std::uint32_t i : {4u, 5u, 6u}) m.indices.push_back(i);
    b3asset::DrawRange body;
    body.part = "L0";
    body.first_index = 6;
    body.index_count = 3;
    m.draws.push_back(body);
    return m;
}

TEST(windscreen_and_eye_from_the_model) {
    IncarGeom g;
    CHECK(incar_from_model(screen_model(), g) && g.from_mesh);
    CHECK(std::fabs(g.base_y - 0.6f) < 1e-4f && std::fabs(g.top_y - 1.0f) < 1e-4f);
    CHECK(std::fabs(g.base_z - 0.8f) < 1e-4f && std::fabs(g.top_z - 0.2f) < 1e-4f && std::fabs(g.half_w - 0.6f) < 1e-4f);
    // the bonnet camera's eye: centred, outside, 12 cm above the glass's bottom edge and 3 cm ahead of it
    CHECK(g.eye[0] == 0.0f && std::fabs(g.eye[1] - (0.6f + kBonnetLift)) < 1e-4f && std::fabs(g.eye[2] - (0.8f + kBonnetAhead)) < 1e-4f);
    b3asset::Model none;
    IncarGeom h;
    CHECK(!incar_from_model(none, h) && !h.from_mesh);
}

TEST(headlights_are_not_the_windscreen) {
    // the nose's glass (y 0.3, z 2.0, turned up and forward as a sports car's headlight covers are) left out: more than 1 m
    // forward of the windscreen's top row
    b3asset::Model m = screen_model();
    const std::uint32_t base = std::uint32_t(m.vertices.size());
    const float p[4][3] = {{-0.6f, 0.30f, 2.0f}, {0.6f, 0.30f, 2.0f}, {0.6f, 0.36f, 1.9f}, {-0.6f, 0.36f, 1.9f}};
    for (const auto& q : p) {
        b3asset::Vertex v{};
        for (int k = 0; k < 3; ++k) v.pos[k] = q[k];
        v.normal[1] = 0.6f;
        v.normal[2] = 0.8f;
        m.vertices.push_back(v);
    }
    for (std::uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(base + i);
    b3asset::DrawRange lamp;
    lamp.part = "L0";
    lamp.material = 0x300;
    lamp.first_index = std::uint32_t(m.indices.size()) - 6;
    lamp.index_count = 6;
    m.draws.push_back(lamp);
    IncarGeom g;
    CHECK(incar_from_model(m, g) && std::fabs(g.base_z - 0.8f) < 1e-4f && std::fabs(g.base_y - 0.6f) < 1e-4f);
}

TEST(eye_lift_puts_the_bonnet_edge_low) {
    // incar2: a long flat bonnet (a heavyweight's: 1.5 m of it 5 cm under the glass's edge) lifts the eye until its edge
    // sits 80 % down the picture; a short steep one keeps the eye at its lowest
    IncarGeom g;
    g.base_y = 1.0f;
    g.base_z = 1.0f;
    incar_bonnet_eye(g);
    for (float z = 1.05f; z < 2.5f; z += 0.05f) g.profile.push_back({z, 0.95f});
    const float h = 0.6f;
    const float y = incar_lift(g, h);
    CHECK(y > g.base_y + kBonnetLiftMin && y < g.base_y + kBonnetLiftMax);
    // the edge's place: below level by the pitch plus its own share
    const float pitch = std::atan((0.5f - kIncarHorizonShare) * 2.0f * h);
    const float a = std::atan2(y - 0.95f, 2.475f - g.eye[2]);
    CHECK(std::fabs(0.5f + 0.5f * std::tan(a - pitch) / h - kBonnetEdge) < 0.01f);
    IncarGeom s2 = g;
    s2.profile.clear();
    for (float z = 1.05f; z < 1.6f; z += 0.05f) s2.profile.push_back({z, 1.0f - 2.0f * (z - 1.0f)});
    CHECK(std::fabs(incar_lift(s2, h) - (s2.base_y + kBonnetLiftMin)) < 1e-5f);
    IncarGeom none;
    none.base_y = 0.5f;
    CHECK(std::fabs(incar_lift(none, h) - (0.5f + kBonnetLift)) < 1e-6f);
}

TEST(flat_front_eye_ahead_of_the_nose) {
    // the sheet's outliers: a bus's glass at its nose (10 cm of profile ahead of it): the eye ahead of the nose, outside its
    // bars; a car's long bonnet: not flat, the eye as before
    IncarGeom bus;
    bus.base_y = 0.9f;
    bus.base_z = 4.9f;
    incar_bonnet_eye(bus);
    bus.profile = {{4.925f, 1.0f}, {4.975f, 1.0f}};
    incar_flat_front(bus);
    CHECK(bus.flat_front && std::fabs(bus.eye[2] - (4.975f + kFlatFrontAhead)) < 1e-5f && std::fabs(incar_lift(bus, 0.6f) - (0.9f + kFlatFrontLift)) < 1e-5f);
    IncarGeom car;
    car.base_y = 0.7f;
    car.base_z = 1.0f;
    incar_bonnet_eye(car);
    for (float z = 1.05f; z < 2.0f; z += 0.05f) car.profile.push_back({z, 0.6f});
    const float ez = car.eye[2];
    incar_flat_front(car);
    CHECK(!car.flat_front && car.eye[2] == ez);
    IncarGeom none;   // (nothing ahead of the glass at all: flat)
    none.base_z = 2.0f;
    incar_flat_front(none);
    CHECK(none.flat_front && std::fabs(none.eye[2] - (2.0f + kFlatFrontAhead)) < 1e-5f);
}

TEST(box_fallback) {
    const float sup[3] = {0.9f, 1.12f, 2.05f}, inf[3] = {-0.9f, -0.31f, -2.05f};
    const IncarGeom g = incar_from_box(sup, inf);
    CHECK(!g.from_mesh && g.eye[1] > 0.6f && g.eye[1] < 1.0f && g.eye[2] > 0.5f && g.eye[2] < 1.2f);
    const float bus_sup[3] = {1.3f, 3.2f, 6.0f}, bus_inf[3] = {-1.3f, -0.3f, -6.0f};
    const IncarGeom b = incar_from_box(bus_sup, bus_inf);
    CHECK(b.eye[2] > 5.0f && b.eye[1] > 1.5f);   // (a tall vehicle: at its nose)
}

TEST(mirror_rect_and_camera) {
    // incar2: the rear-view mirror at the top centre, 4.8 : 1 in pixels, ~0.48 picture heights wide (at most 0.32 of the width)
    for (float a : {4.0f / 3.0f, 16.0f / 9.0f, 21.0f / 9.0f, 32.0f / 9.0f}) {
        float r[4];
        incar_mirror_rect(a, r);
        CHECK(std::fabs(0.5f * (r[0] + r[2]) - 0.5f) < 1e-6f && r[1] == kMirrorTop && r[3] > r[1] && r[3] < 0.35f);
        CHECK(std::fabs((r[2] - r[0]) * a / (r[3] - r[1]) - kMirrorAspect) < 1e-3f);
        CHECK(r[2] - r[0] <= 0.32f + 1e-6f);
    }
    // its camera: from the windscreen's top edge, looking back along the car, level-ish, 50 degrees across
    Mat34 car;   // turned 90 degrees about y, at (10, 0, 5): forward +x
    car.r[0][0] = 0; car.r[0][2] = -1;
    car.r[2][0] = 1; car.r[2][2] = 0;
    car.r[3][0] = 10; car.r[3][2] = 5;
    IncarGeom g;
    g.top_y = 1.2f;
    g.top_z = 0.3f;
    Camera c;
    c.valid = true;
    c.bumper = 1.0f;
    incar_mirror_camera(c, car, g, kMirrorAspect);
    CHECK(std::fabs(c.m.r[3][0] - 10.3f) < 1e-5f && std::fabs(c.m.r[3][1] - 1.2f) < 1e-5f && std::fabs(c.m.r[3][2] - 5.0f) < 1e-5f);
    CHECK(c.m.r[2][0] < -0.99f && std::fabs(c.m.r[2][2]) < 1e-5f);   // backwards
    CHECK(std::fabs(c.m.r[0][2] - 1.0f) < 1e-5f);                   // its right row turned round too (a proper camera)
    CHECK(std::fabs(2.0f * std::atan(c.half_w) * 180.0f / 3.14159265f - kMirrorFov) < 0.1f);
    CHECK(std::fabs(c.half_w / c.half_h - kMirrorAspect) < 1e-4f && c.bumper == 0.0f && !incar_view(c));
}

TEST(camera_on_the_cars_axes) {
    Mat34 car;   // turned 90 degrees about y, at (10, 0, 5)
    car.r[0][0] = 0; car.r[0][2] = -1;
    car.r[2][0] = 1; car.r[2][2] = 0;
    car.r[3][0] = 10; car.r[3][2] = 5;
    IncarGeom g;
    g.eye[1] = 1.0f;
    g.eye[2] = 0.5f;
    Camera c;
    c.valid = true;
    c.znear = 0.3f;
    incar_camera(c, car, g);
    CHECK(std::fabs(c.m.r[3][0] - 10.5f) < 1e-5f && std::fabs(c.m.r[3][1] - 1.0f) < 1e-5f && std::fabs(c.m.r[3][2] - 5.0f) < 1e-5f);
    CHECK(c.m.r[2][0] > 0.97f && c.m.r[2][1] < -0.02f);   // forward, tipped down a little
    CHECK(c.znear <= kIncarNear + 1e-6f && c.lod_pos[0] == c.m.r[3][0]);
    Camera z;
    z.valid = true;
    z.half_w = 4.0f / 3.0f;
    z.half_h = 1.0f;
    incar_camera(z, car, g);
    CHECK(std::fabs(z.half_h - kIncarZoom) < 1e-6f);   // (a narrower view than the bumper view's)
}

TEST(projection_and_wipers) {
    Mat34 car;
    Camera c;
    c.valid = true;
    c.half_w = 1.0f * 4.0f / 3.0f;
    c.half_h = 1.0f;
    IncarGeom g;
    incar_from_model(screen_model(), g);
    incar_camera(c, car, g);
    // a point straight ahead on the axis: the picture's centre; one to the car's right (+x): left of the centre (the RW
    // camera's right row is the screen's left, as the game draws it)
    // a level point far ahead (the horizon): centred across, kIncarHorizon from the top
    const float ahead[3] = {0.0f, g.eye[1], g.eye[2] + 1000.0f};
    float x = 0, y = 0;
    CHECK(incar_project(c, car, ahead, x, y) && std::fabs(x) < 1e-3f && std::fabs(y - kIncarHorizon) < 2e-3f);
    // the screen matrix (what sparks and the traffic fade read) agrees: x / z, y / z on the picture's 0..1
    const float wpt[3] = {0.7f, 0.9f, 8.0f};
    float px = 0, py = 0;
    CHECK(incar_project(c, car, wpt, px, py));
    float q[3];
    for (int i = 0; i < 3; ++i) q[i] = wpt[0] * c.screen[0][i] + wpt[1] * c.screen[1][i] + wpt[2] * c.screen[2][i] + c.screen[3][i];
    const float aspect = c.half_w / c.half_h;
    CHECK(std::fabs(q[0] / q[2] - (0.5f + px / aspect)) < 1e-4f && std::fabs(q[1] / q[2] - py) < 1e-4f);
    const float side[3] = {1.0f, g.eye[1], g.eye[2] + 10.0f};
    CHECK(incar_project(c, car, side, x, y) && x < 0.0f);
    const float behind[3] = {0.0f, g.eye[1], g.eye[2] - 1.0f};
    CHECK(!incar_project(c, car, behind, x, y));
    // the pair (for a later in-car view: an eye behind the glass): on the glass's bottom edge (low in the picture), side
    // by side, parked when off, sweeping when on
    IncarGeom gi = g;
    gi.eye[1] = 0.85f;
    gi.eye[2] = 0.1f;
    Camera ci;
    ci.valid = true;
    ci.half_w = 4.0f / 3.0f;
    ci.half_h = 1.0f;
    incar_camera(ci, car, gi);
    c = ci;
    Wiper w[2];
    CHECK(incar_wipers(c, car, gi, 2, 20.0f, w));
    CHECK(w[0].pivot_x < w[1].pivot_x && w[0].pivot_y > 0.5f && w[0].length > 0.05f);
    CHECK(w[0].g(0.0) == 0.0f && w[0].g(0.5 * Wiper::kWipeCycleFast) > 0.99f);
    Wiper off[2];
    CHECK(incar_wipers(c, car, gi, 0, 20.0f, off) && off[0].g(0.45) == 0.0f);
}

}  // namespace

TEST_MAIN("incar: the bonnet view (private branch)")
