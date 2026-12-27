// eu2p: a two-player session's damage-rig blob (tools/native/dmgrig.h), the patched reads it drives
// (b3asset::disc::File::set_patches / apply_patches) and a cross-release session's check (state_digest.h behaviour_hash).
#include "test.h"

#include "b3asset/discfs.h"
#include "dmgrig.h"
#include "state_digest.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>

using namespace b3native;

namespace {
dmgrig::Entry entry(const std::string& path, std::uint8_t fill) {
    dmgrig::Entry e;
    e.path = path;
    for (std::size_t r = 0; r < std::size(dmgrig::kRanges); ++r) e.bytes[r].assign(dmgrig::kRanges[r].n, std::uint8_t(fill + r));
    return e;
}
}  // namespace

TEST(car_file_paths_only) {
    CHECK(dmgrig::valid_path("PVEH/COMP/CAR1.BGV"));
    CHECK(dmgrig::valid_path("PVEH/TRAF/CAR12.BTV"));
    CHECK(!dmgrig::valid_path("PVEH/COMP/CAR1.HWD"));
    CHECK(!dmgrig::valid_path("DATA/GLOBALUS.BIN"));
    CHECK(!dmgrig::valid_path("PVEH/../DATA/X.BGV"));
    CHECK(!dmgrig::valid_path("PVEH/COMP/SUB/CAR1.BGV"));
    CHECK(!dmgrig::valid_path("PVEH//CAR1.BGV"));
    CHECK(!dmgrig::valid_path("PVEH/COMP/.BGV"));
    CHECK(!dmgrig::valid_path("PVEH/comp/car1.bgv"));   // (upper case, as collect writes them)
}

TEST(blob_round_trip) {
    const std::vector<dmgrig::Entry> in = {entry("PVEH/COMP/CAR1.BGV", 1), entry("PVEH/TRAF/CAR3.BTV", 7)};
    const std::vector<std::uint8_t> b = dmgrig::encode(in);
    CHECK(b.size() == 12 + (2 + 18 + 0xC0 + 0x110) * 2);
    std::vector<dmgrig::Entry> out;
    std::string why;
    CHECK(dmgrig::decode(b, out, &why));
    CHECK(out.size() == 2 && out[0].path == in[0].path && out[1].path == in[1].path);
    CHECK(out[1].bytes[0] == in[1].bytes[0] && out[1].bytes[1] == in[1].bytes[1]);
    std::vector<std::uint8_t> empty = dmgrig::encode({});
    CHECK(dmgrig::decode(empty, out, &why) && out.empty());
}

TEST(blob_refused_when_malformed) {
    std::vector<dmgrig::Entry> out;
    std::string why;
    std::vector<std::uint8_t> b = dmgrig::encode({entry("PVEH/COMP/CAR1.BGV", 1)});
    std::vector<std::uint8_t> cut(b.begin(), b.end() - 1);
    CHECK(!dmgrig::decode(cut, out, &why) && why == "cut short");
    std::vector<std::uint8_t> extra = b;
    extra.push_back(0);
    CHECK(!dmgrig::decode(extra, out, &why) && why == "bytes after the last file");
    std::vector<std::uint8_t> magic = b;
    magic[0] = 'X';
    CHECK(!dmgrig::decode(magic, out, &why));
    CHECK(!dmgrig::decode(dmgrig::encode({entry("DATA/STAGEHED.BGV", 1)}), out, &why) && why == "not a car file's path");
    CHECK(!dmgrig::decode(dmgrig::encode({entry("PVEH/COMP/CAR1.BGV", 1), entry("PVEH/COMP/CAR1.BGV", 2)}), out, &why) &&
          why == "a file twice");
    std::vector<std::uint8_t> many = dmgrig::encode({});
    many[8] = 0xFF;
    many[9] = 0xFF;
    CHECK(!dmgrig::decode(many, out, &why) && why == "too many files");
}

TEST(patches_cover_only_their_bytes) {
    b3asset::disc::Patches p = {{4, {0xA1, 0xA2}}, {10, {0xB1, 0xB2, 0xB3}}};
    std::vector<std::uint8_t> buf(16, 0);
    b3asset::disc::apply_patches(p, 0, buf.data(), buf.size());
    CHECK(buf[3] == 0 && buf[4] == 0xA1 && buf[5] == 0xA2 && buf[6] == 0 && buf[10] == 0xB1 && buf[12] == 0xB3 && buf[13] == 0);
    std::vector<std::uint8_t> mid(3, 0);   // a read of [5, 8): the second byte of the first patch only
    b3asset::disc::apply_patches(p, 5, mid.data(), mid.size());
    CHECK(mid[0] == 0xA2 && mid[1] == 0 && mid[2] == 0);
    std::vector<std::uint8_t> tail(2, 0);   // [11, 13): inside the second
    b3asset::disc::apply_patches(p, 11, tail.data(), tail.size());
    CHECK(tail[0] == 0xB2 && tail[1] == 0xB3);
    std::vector<std::uint8_t> none(4, 0x55);   // [13, 17): after both
    b3asset::disc::apply_patches(p, 13, none.data(), none.size());
    CHECK(none[0] == 0x55 && none[3] == 0x55);
}

// a car file read through a patched File: the rig's ranges are the blob's, every other byte the file's own; copies
// share the patches (the platform's read-ahead and preloader read through copies)
TEST(patched_file_reads) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::path("build") / "test_dmgrig.scratch";
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::vector<std::uint8_t> own(0x1700);
    for (std::size_t i = 0; i < own.size(); ++i) own[i] = std::uint8_t(i * 7);
    std::ofstream(dir / "CAR1.BGV", std::ios::binary).write(reinterpret_cast<const char*>(own.data()), std::streamsize(own.size()));
    b3asset::disc::File f;
    CHECK(f.open(dir / "CAR1.BGV"));
    const dmgrig::Entry e = entry("PVEH/COMP/CAR1.BGV", 0xE0);
    f.set_patches(dmgrig::patches_of(e));
    const b3asset::disc::File copy = f;
    std::vector<std::uint8_t> got(own.size());
    CHECK(copy.read_at(0, got.data(), got.size()) == std::int64_t(got.size()));
    bool ok = true;
    for (std::size_t i = 0; i < got.size(); ++i) {
        std::uint8_t want = own[i];
        for (std::size_t r = 0; r < std::size(dmgrig::kRanges); ++r)
            if (i >= dmgrig::kRanges[r].at && i < dmgrig::kRanges[r].at + dmgrig::kRanges[r].n) want = std::uint8_t(0xE0 + r);
        ok = ok && got[i] == want;
    }
    CHECK(ok);
    std::uint8_t w[8];   // a read across the first range's start
    CHECK(f.read_at(0xABC, w, 8) == 8 && w[3] == own[0xABF] && w[4] == 0xE0 && w[7] == 0xE0);
    b3asset::disc::File plain;
    CHECK(plain.open(dir / "CAR1.BGV") && !plain.patched() && plain.read_at(0xAC0, w, 1) == 1 && w[0] == own[0xAC0]);
    fs::remove_all(dir);
}

// eu2p review: what a joiner takes -- its own fields always; others only in bounds and known (dmgrig_known.h)
TEST(only_own_or_known_fields_taken) {
    auto rig = [](dmgrig::Entry& e) {   // an in-bounds rig: has bits, types 0..5, mode 2, bones 0..7, weights 0.5 + 0.25
        std::vector<std::uint8_t>& r = e.bytes[0];
        std::fill(r.begin(), r.end(), 0);
        r[0] = 1;
        for (int i = 0; i < 6; ++i) {
            r[0x4 + 4 * std::size_t(i)] = std::uint8_t(i);
            r[0x1C + std::size_t(i)] = 2;
            r[0x22 + 2 * std::size_t(i)] = 7;
            r[0x2E + 2 * std::size_t(i)] = 3;
            const float a = 0.5f, b = 0.25f;
            std::memcpy(&r[0x54 + 8 * std::size_t(i)], &a, 4);
            std::memcpy(&r[0x58 + 8 * std::size_t(i)], &b, 4);
        }
    };
    dmgrig::Entry own = entry("PVEH/COMP/CAR1.BGV", 0);
    rig(own);
    CHECK(dmgrig::rig_in_bounds(own));
    CHECK(dmgrig::acceptable(own, own));            // the same fields: taken
    dmgrig::Entry other = own;
    other.bytes[1][5] ^= 1;                         // in bounds, but no release has it
    CHECK(!dmgrig::acceptable(other, own));
    dmgrig::Entry bad = own;
    bad.bytes[0][0x22] = 8;                         // a bone past the eight
    CHECK(!dmgrig::rig_in_bounds(bad));
    bad = own;
    bad.bytes[0][0x4] = 7;                          // a type past 6
    CHECK(!dmgrig::rig_in_bounds(bad));
    bad = own;
    const float big = 0.9f;                         // a pair summing past 1
    std::memcpy(&bad.bytes[0][0x54], &big, 4);
    std::memcpy(&bad.bytes[0][0x58], &big, 4);
    CHECK(!dmgrig::rig_in_bounds(bad));
    bad = own;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::memcpy(&bad.bytes[0][0x84], &nan, 4);
    CHECK(!dmgrig::rig_in_bounds(bad));
    CHECK(std::size(dmgrig::kKnown) >= 107);        // the generated table: every retail car file
}

// the review: the known table's value is the SHA-512 of the two ranges (python3 hashlib, its first 16 bytes)
TEST(known_values_are_sha512) {
    const dmgrig::Entry e = entry("PVEH/COMP/CAR1.BGV", 0x10);   // 0xC0 bytes of 0x10, then 0x110 of 0x11
    const std::uint8_t want[16] = {0x2c, 0x03, 0xd8, 0x5d, 0x27, 0xb8, 0x19, 0x49, 0x01, 0xc1, 0x83, 0x1e, 0x0e, 0x15, 0x31, 0x3a};
    CHECK(std::memcmp(dmgrig::digest(e).data(), want, 16) == 0);
}

// the cross-release check: a change of the game's behaviour (a race car's matrix, the random numbers) changes it; the
// camera (drawn only: the European STAGEHED frames the view otherwise) does not
TEST(behaviour_hash_ignores_the_camera_and_car_names) {
    namespace sd = state_digest;
    std::map<std::uint32_t, std::uint32_t> ram;   // words; absent: 0
    const sd::Read rd = [&ram](std::uint32_t a, void* out, std::uint32_t n) {
        if (a >= sd::kRamEnd || n > sd::kRamEnd - a) return false;
        auto* b = static_cast<std::uint8_t*>(out);
        for (std::uint32_t i = 0; i < n; ++i) {
            const auto it = ram.find((a + i) & ~3u);
            const std::uint32_t w = it == ram.end() ? 0 : it->second;
            b[i] = std::uint8_t(w >> (8 * ((a + i) & 3u)));
        }
        return true;
    };
    const std::uint32_t car = 0x00800000u, rwcam = 0x00900000u, frame = 0x00900100u;
    ram[sd::kWorld + 0x12AD1Cu] = 1;               // one race car
    ram[sd::race_car_slot(0)] = car;
    ram[car] = 0x3F800000u;                         // its matrix
    ram[sd::kGraphics + 0x90u + 0x58u] = rwcam;    // player 1's camera
    ram[rwcam + 4] = frame;
    ram[frame + 0x10] = 0x3F800000u;
    const std::uint64_t h0 = sd::behaviour_hash(rd);
    CHECK(h0 == sd::behaviour_hash(rd));
    ram[frame + 0x10] = 0x40000000u;               // the camera moves: the same
    CHECK(sd::behaviour_hash(rd) == h0);
    ram[car + 0x30] = 0x41200000u;                 // the car moves: another
    const std::uint64_t h1 = sd::behaviour_hash(rd);
    CHECK(h1 != h0);
    ram[car + 0x1974] = 0x00520044u;               // the car's name in the game's text ("DR"): the same
    CHECK(sd::behaviour_hash(rd) == h1);
    ram[(car + 0x18EA) & ~3u] = 0x00010000u;        // its crashed flag: another
    CHECK(sd::behaviour_hash(rd) != h1);
    ram[sd::kRandom] = 12345;                      // the random numbers: another again
    CHECK(sd::behaviour_hash(rd) != h1);
}

TEST_MAIN("dmgrig")
