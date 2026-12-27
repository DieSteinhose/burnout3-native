// test_kept_files.cpp -- src/native/kept_files.h (perfhandles with streamslow's check): the game's file system keeps the
// files it opened, and a host file replaced while the game runs -- renamed over or written in place, the same size or
// another -- is opened again at its next open, with its new bytes and size; a file inside the disc image is kept with no
// check; a file held in memory is never kept.
#include "test.h"

#include "kept_files.h"
#include "iso_writer.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
using b3native::platform::KeptFiles;
using File = b3asset::disc::File;

std::shared_ptr<File> open_file(const std::string& host) {
    auto f = std::make_shared<File>();
    return f->open(b3io::u8path(host)) ? f : nullptr;
}
std::vector<std::uint8_t> bytes_of(const File& f) {
    std::vector<std::uint8_t> b(static_cast<std::size_t>(f.size()));
    if (!b.empty()) f.read_at(0, b.data(), b.size());
    return b;
}
void write(const fs::path& p, const std::vector<std::uint8_t>& b) {
    std::ofstream(p, std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
// (the file system's clock may not move between two writes in one test: as a save a moment later would)
void later(const fs::path& p, fs::file_time_type before) {
    std::error_code ec;
    if (fs::last_write_time(p, ec) == before) fs::last_write_time(p, before + std::chrono::seconds(2), ec);
}
const fs::path kDir = fs::path("build") / "test_kept_files.d";
}  // namespace

TEST(kept_while_the_same) {
    fs::remove_all(kDir);
    fs::create_directories(kDir);
    const fs::path p = kDir / "CAR1.BGV";
    write(p, std::vector<std::uint8_t>(5000, 1));
    KeptFiles<File> kept(open_file);
    const auto a = kept.open(p.string()), b = kept.open(p.string());
    CHECK(a && a == b && kept.size() == 1 && kept.reopened() == 0);   // (the same one: no open)
}

TEST(a_file_renamed_over_is_opened_again) {
    const fs::path p = kDir / "TRACK.DAT";
    write(p, std::vector<std::uint8_t>(5000, 1));
    KeptFiles<File> kept(open_file);
    const auto a = kept.open(p.string());
    CHECK(a && bytes_of(*a) == std::vector<std::uint8_t>(5000, 1));
    for (const std::size_t size : {std::size_t(5000), std::size_t(7000)}) {   // the same size, then another
        const auto before = fs::last_write_time(p);
        const std::uint8_t v = std::uint8_t(size == 5000 ? 2 : 3);
        write(kDir / "TRACK.new", std::vector<std::uint8_t>(size, v));
        fs::rename(kDir / "TRACK.new", p);
        later(p, before);
        const auto b = kept.open(p.string());
        CHECK(b && b != a && b->size() == size && bytes_of(*b) == std::vector<std::uint8_t>(size, v));
    }
    CHECK(kept.reopened() == 2);
}

TEST(a_file_written_in_place_is_opened_again) {
    const fs::path p = kDir / "STATIC.DAT";
    write(p, std::vector<std::uint8_t>(5000, 1));
    KeptFiles<File> kept(open_file);
    const auto a = kept.open(p.string());
    for (const std::size_t size : {std::size_t(5000), std::size_t(3000)}) {
        const auto before = fs::last_write_time(p);
        const long long change = kept.change(p.string());
        const std::uint8_t v = std::uint8_t(size == 5000 ? 4 : 5);
        write(p, std::vector<std::uint8_t>(size, v));
        later(p, before);
        const auto b = kept.open(p.string());
        CHECK(b && b->size() == size && bytes_of(*b) == std::vector<std::uint8_t>(size, v));
        CHECK(change != 0 && kept.change(p.string()) != change);   // (readfix2 [33]: the stamp the preloader is tied to moved)
    }
    CHECK(kept.reopened() == 2);
    (void)a;
}

TEST(a_file_in_the_image_kept_without_a_check) {
    const fs::path iso = kDir / "disc.iso";
    isotest::Writer w;
    w.file("TRACKS/STATIC.DAT", std::vector<std::uint8_t>(3000, 7));
    CHECK(w.write(iso.string()));
    KeptFiles<File> kept(open_file);
    const std::string inner = (iso / "TRACKS" / "STATIC.DAT").string();
    const auto a = kept.open(inner), b = kept.open(inner);
    CHECK(a && a == b && kept.size() == 1 && bytes_of(*a) == std::vector<std::uint8_t>(3000, 7));
}

TEST(a_file_in_memory_not_kept) {
    const fs::path p = kDir / "MEM.BIN";   // (no such host file: set_memory_file's bytes answer for it)
    b3asset::disc::set_memory_file(p, std::make_shared<const std::vector<std::uint8_t>>(std::vector<std::uint8_t>(100, 9)));
    KeptFiles<File> kept(open_file);
    const auto a = kept.open(p.string());
    CHECK(a && bytes_of(*a) == std::vector<std::uint8_t>(100, 9) && kept.size() == 0);
    b3asset::disc::set_memory_file(p, nullptr);
    fs::remove_all(kDir);
}

TEST_MAIN("kept_files (src/native/kept_files.h: perfhandles, streamslow)")
