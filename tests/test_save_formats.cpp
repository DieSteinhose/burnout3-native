// save1 (remaster-features §8): the port's .sav, the PS2 / PCSX2 import formats (src/native/save_formats.h), the save
// folder (src/native/save_store.h) and the card's write-back to the profile file (ProfileCard). Synthetic saves only:
// every image here is built by the test (no game save is read or committed).
#include "b3port/spawn.h"   // audit22
#include <chrono>
#include <thread>
#include "pcsx2_cards.h"
#include "save_formats.h"
#include "save_store.h"
#include "test.h"
#include "b3port/fileio.h"
#include "save_stats.h"   // saves160: same_profile names
#include <sys/stat.h>

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>

#include <sys/wait.h>
#include <unistd.h>

using namespace b3native::save;
namespace fs = std::filesystem;

namespace {

// A save as the game's would look (names / sizes of BASLUS-21050's three files, synthetic bytes).
CardSaveDirectory game_like_save(std::uint8_t seed) {
    CardSaveDirectory d;
    d.name = kGameSaveDirectory;
    d.created = card_timestamp_from_unix(1173398683);
    d.modified = card_timestamp_from_unix(1173398700);
    auto file = [&](const char* name, std::size_t size, std::uint32_t mul) {
        CardFile f;
        f.name = name;
        f.created = d.created;
        f.modified = card_timestamp_from_unix(1173398700 + size);
        for (std::size_t i = 0; i < size; ++i) f.content.push_back(static_cast<std::uint8_t>((i * mul + seed) ^ (i >> 7)));
        return f;
    };
    d.files = {file("icon.sys", 964, 3), file("view.ico", 15234, 5), file("BASLUS-21050", 61772, 11)};
    // saveflow: a save the game's own check takes (game_save_intact): version 0x10, the word sum before +0xF148 there
    Bytes& b = d.files[2].content;
    auto put = [&b](std::size_t o, std::uint32_t v) { for (int i = 0; i < 4; ++i) b[o + i] = static_cast<std::uint8_t>(v >> (8 * i)); };
    put(0, 0x10);
    std::uint32_t sum = 0;
    for (std::size_t o = 0; o < 0xF148; o += 4)
        sum += std::uint32_t{b[o]} | std::uint32_t{b[o + 1]} << 8 | std::uint32_t{b[o + 2]} << 16 | std::uint32_t{b[o + 3]} << 24;
    put(0xF148, sum);
    return d;
}

CardSaveDirectory other_save() {
    CardSaveDirectory d;
    d.name = "BESLES-00000";
    CardFile f;
    f.name = "data";
    f.content.assign(3000, 0x5A);
    d.files = {f};
    return d;
}

// mkpsu's synthetic save (the one the embedded .max holds): icon.sys 64 bytes, BASLUS-21050 1500 bytes
CardSaveDirectory max_save() {
    CardSaveDirectory d;
    d.name = kGameSaveDirectory;
    CardFile icon;
    icon.name = "icon.sys";
    for (int i = 0; i < 64; ++i) icon.content.push_back(static_cast<std::uint8_t>(i * 7));
    CardFile save;
    save.name = "BASLUS-21050";
    const char* text = "SYNTHETIC SAVE FOR THE LZARI TEST ";
    for (int i = 0; i < 1500; ++i) save.content.push_back(static_cast<std::uint8_t>(i % 97 < 60 ? text[i % 34] : (i * 13) & 0xFF));
    d.files = {icon, save};
    return d;
}

// A .max of max_save() written by mymc+ 3.0 (`mymcplus card.ps2 export -m`, its LZARI encoder; synthetic content).
const std::uint8_t kMax[] = {
    0x50, 0x73, 0x32, 0x50, 0x6F, 0x77, 0x65, 0x72, 0x53, 0x61, 0x76, 0x65, 0x46, 0x88, 0x89, 0x22, 0x42, 0x41, 0x53, 0x4C, 0x55, 0x53, 0x2D, 0x32,
    0x31, 0x30, 0x35, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x02, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x68, 0x06, 0x00, 0x00, 0xCB, 0xA6, 0xF8, 0x6C,
    0x1B, 0x06, 0xA2, 0x4A, 0x6E, 0xB8, 0x09, 0x05, 0x96, 0xBD, 0x21, 0x67, 0xF4, 0x4C, 0x7C, 0xFE, 0x62, 0x09, 0x2F, 0x29, 0x55, 0x96, 0x66, 0x5B,
    0x3F, 0xEE, 0x85, 0x9D, 0x86, 0xA9, 0x0D, 0xF1, 0xE4, 0xB6, 0x64, 0x8F, 0xDF, 0xAF, 0x93, 0x1E, 0xEE, 0x68, 0x15, 0x60, 0xF2, 0xE8, 0x1C, 0xF5,
    0x93, 0x04, 0xA6, 0x0B, 0xEE, 0x0D, 0x52, 0xBE, 0x9C, 0x24, 0xC9, 0x69, 0xF2, 0x7B, 0x85, 0x48, 0xEC, 0x4E, 0x2A, 0xAB, 0x2D, 0xFC, 0xD8, 0x2F,
    0x0A, 0xA9, 0x02, 0x10, 0xF0, 0x23, 0xA2, 0x42, 0xA5, 0xF4, 0x3B, 0xCC, 0x36, 0x1B, 0x27, 0x0C, 0x95, 0x4F, 0xC9, 0xA3, 0x36, 0xE6, 0x93, 0xF7,
    0x39, 0x0B, 0xEF, 0xE3, 0x0E, 0x3C, 0xB7, 0xE1, 0x3F, 0xB6, 0xBB, 0x6A, 0x6D, 0x8B, 0xE7, 0xB4, 0x1C, 0xAD, 0x4F, 0x80, 0xD7, 0x2F, 0xA1, 0x64,
    0xF4, 0x55, 0x15, 0xEB, 0x5C, 0x97, 0x42, 0x1A, 0x06, 0x54, 0xC0, 0xEF, 0xEE, 0x9C, 0x4B, 0x55, 0xA4, 0xFB, 0xE1, 0x5A, 0x1D, 0xAF, 0x19, 0xCC,
    0x8C, 0x2C, 0xB8, 0xFE, 0x13, 0x8C, 0x83, 0xE8, 0x3B, 0xFF, 0x6B, 0xB2, 0x50, 0x9A, 0x73, 0xFC, 0x65, 0x90, 0x1D, 0x1B, 0x0F, 0xF4, 0xDF, 0x08,
    0x8C, 0x08, 0x3A, 0xD3, 0x79, 0x48, 0xF9, 0xC1, 0x69, 0x6F, 0xB6, 0xA8, 0xE2, 0x2F, 0x3B, 0x54, 0x96, 0xB0, 0x8B, 0xEB, 0xA7, 0x57, 0xDD, 0x86,
    0x09, 0x8C, 0xD9, 0xF7, 0x9D, 0x4F, 0x96, 0xB4, 0x35, 0x85, 0xBB, 0x45, 0x12, 0x6E, 0x9A, 0x55, 0xB2, 0x1E, 0x02, 0x9E, 0x89, 0x1E, 0x45, 0xD3,
    0x32, 0x5C, 0xE2, 0x8A, 0x1F, 0x8D, 0x09, 0xC5, 0xD2, 0xAE, 0x6C, 0x9A, 0x3B, 0xC6, 0x48, 0x29, 0x96, 0x6D, 0x12, 0x62, 0x19, 0x13, 0x6C, 0x4C,
    0xCA, 0x41, 0x94, 0x9E, 0xD7, 0x7C, 0xE3, 0xB0, 0xEB, 0x88, 0xF2, 0xD9, 0x71, 0xAC, 0x35, 0x91, 0x69, 0xB5, 0xA2, 0x94, 0x92, 0xCD, 0x46, 0x1B,
    0x6F, 0xC4, 0x1E, 0x7F, 0xA5, 0x08, 0x56, 0x16, 0x10, 0x2A, 0xD8, 0x48, 0x2C, 0x6C, 0x5E, 0x5F, 0x70, 0xB9, 0x7C, 0xCA, 0x01, 0x31, 0xA5, 0x2B,
    0x78, 0xCC, 0x43, 0xB8, 0x35, 0x28, 0xBC, 0xC9, 0x60, 0x61, 0x31, 0xC0, 0x61, 0xA0, 0xB7, 0xDF, 0x31, 0xD6, 0x33, 0x5C, 0x98, 0x28, 0x01, 0x82,
    0x57, 0x8E, 0xE2, 0xC6, 0x84, 0xE1, 0xE8, 0xA8, 0x5B, 0x3E, 0x6E, 0x28, 0x6D, 0x9C, 0xE4, 0x2C, 0xBF, 0xDF, 0x93, 0x1D, 0x6A, 0xBA, 0xB8, 0xF9,
    0x1C, 0x89, 0xBD, 0xB6, 0x18, 0x2B, 0x18, 0x81, 0x4C, 0x88, 0xDC, 0xF9, 0x5A, 0x8E, 0x1C, 0x3C, 0xEF, 0x1A, 0x2E, 0x86, 0x72, 0xAD, 0x8E, 0x37,
    0x0B, 0x66, 0xEF, 0x2C, 0x89, 0x4F, 0xF7, 0xD0, 0xB6, 0x85, 0x5F, 0x6F, 0xBC, 0xB4, 0xCF, 0x46, 0xF2, 0xB5, 0xA6, 0x72, 0x1E, 0x95, 0x11, 0xD0,
    0x95, 0xF7, 0x03, 0x77, 0x07, 0x6F, 0xF1, 0x44, 0xB0, 0x50, 0x9D, 0x96, 0x1B, 0xEA, 0x76, 0xF5, 0xC5, 0x93, 0xF7, 0x2E, 0x18, 0x28, 0x4D, 0x38,
    0x58, 0x20, 0xD8, 0xD2, 0x59, 0xEB, 0x74, 0xC3, 0x8D, 0xFA, 0xBB, 0xF0, 0xDD, 0x2A, 0x3E, 0xB8, 0xB1, 0x7A, 0x11, 0xA5, 0x12, 0x0F, 0x96, 0x9D,
    0x64, 0xD9, 0xFE, 0x7A, 0x0E, 0x63, 0xA9, 0xDF, 0x2D, 0xE9, 0x8C, 0xB7, 0x03, 0xB1, 0xA9, 0xD8, 0x06, 0x71, 0xC0, 0xF0, 0x1E, 0x9C, 0xEE, 0x89,
    0x32, 0xEA, 0x4F, 0x87, 0x54, 0x59, 0x4E, 0x12, 0x25, 0xBB, 0x2F, 0x71, 0xC7, 0x1C, 0x59, 0xCB, 0x91, 0x69, 0x31, 0x2E, 0x7F, 0x00, 0x55, 0x2D,
    0xEC, 0x97, 0xD3, 0x78, 0x2B, 0x2E, 0xB0, 0x6B, 0x5F, 0x02, 0x5A, 0x8B, 0x8E, 0x8A, 0xF7, 0x8B, 0x37, 0x3E, 0xE5, 0x12, 0x6C, 0xB8, 0x82, 0x57,
    0x01, 0x36, 0x61, 0x74, 0x7F, 0x5D, 0x2D, 0x61, 0x1C, 0xC3, 0x73, 0x45, 0xC5, 0xF6, 0x84, 0xA9, 0x23, 0xA9, 0x8E, 0xEC, 0x72, 0x24, 0xD7, 0x48,
    0xD8, 0x2E, 0x1E, 0xEA, 0x8D, 0x3A, 0x69, 0x67, 0xED,
};

bool same_files(const CardSaveDirectory& a, const CardSaveDirectory& b) {
    if (a.name != b.name || a.files.size() != b.files.size()) return false;
    for (std::size_t i = 0; i < a.files.size(); ++i)
        if (a.files[i].name != b.files[i].name || a.files[i].content != b.files[i].content) return false;
    return true;
}

std::uint32_t r32(const Bytes& b, std::size_t o) {
    return std::uint32_t{b[o]} | std::uint32_t{b[o + 1]} << 8 | std::uint32_t{b[o + 2]} << 16 | std::uint32_t{b[o + 3]} << 24;
}
void w32(Bytes& b, std::size_t o, std::uint32_t v) { for (int i = 0; i < 4; ++i) b[o + i] = static_cast<std::uint8_t>(v >> (8 * i)); }

// A scratch folder under the temp directory (small files only).
struct Temp {
    fs::path root;
    explicit Temp(const char* tag) {
        root = fs::temp_directory_path() / (std::string("b3_save_formats_") + tag + "_" + std::to_string(::getpid()));
        fs::remove_all(root);
        fs::create_directories(root);
    }
    ~Temp() { std::error_code ec; fs::remove_all(root, ec); }
};

// local noon of a day as Unix time (backup names are local time)
std::int64_t local_noon(int y, int m, int d) {
    std::tm tm{};
    tm.tm_year = y - 1900;
    tm.tm_mon = m - 1;
    tm.tm_mday = d;
    tm.tm_hour = 12;
    tm.tm_isdst = -1;
    return static_cast<std::int64_t>(std::mktime(&tm));
}

std::vector<std::string> backup_names(const fs::path& root) {
    std::vector<std::string> v;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(root / "backups", ec)) v.push_back(e.path().filename().string());
    std::sort(v.begin(), v.end());
    return v;
}

Bytes read_bytes(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
void write_bytes(const fs::path& p, const Bytes& b) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}

}  // namespace

TEST(crc32_reference) {
    const char* s = "123456789";
    CHECK(crc32(reinterpret_cast<const std::uint8_t*>(s), 9) == 0xCBF43926u);   // the CRC-32 check value
    CHECK(crc32(nullptr, 0) == 0);
}

TEST(sav_round_trip) {
    const Directories dirs = {game_like_save(1), other_save()};
    const Bytes b = write_sav(dirs);
    CHECK(std::memcmp(b.data(), "B3PSAVE1", 8) == 0 && r32(b, 8) == 1 && r32(b, 12) == b.size() - 20);
    std::string err;
    auto back = read_sav(b, &err);
    CHECK(back && *back == dirs);
    // any changed byte is caught by the checksum; a cut file, a wrong version or magic are refused
    for (std::size_t at : {std::size_t{20}, b.size() / 2, b.size() - 5}) {
        Bytes bad = b;
        bad[at] ^= 0x01;
        CHECK(!read_sav(bad, &err));
    }
    CHECK(!read_sav(Bytes(b.begin(), b.end() - 1), &err));
    Bytes v2 = b;
    w32(v2, 8, 2);
    CHECK(!read_sav(v2, &err) && err.find("version 2") != std::string::npos);
    Bytes nomagic = b;
    nomagic[0] = 'X';
    CHECK(!read_sav(nomagic, &err));
    CHECK(read_sav(write_sav({}), &err) && read_sav(write_sav({}), &err)->empty());
}

TEST(card_image_reads_back) {
    const Directories dirs = {game_like_save(2), other_save()};
    std::string err;
    const Bytes img = build_card_image(dirs, &err);
    CHECK(img.size() == kImageSize);
    auto back = read_card_image(img.data(), img.size(), &err);
    CHECK(back && *back == dirs);   // names, modes, times and bytes
    // PCSX2's .ps2: every 512-byte page followed by its 16-byte spare (ECC) area
    Bytes ecc;
    ecc.reserve(kPageCount * 528);
    for (std::size_t p = 0; p < kPageCount; ++p) {
        ecc.insert(ecc.end(), img.begin() + p * 512, img.begin() + (p + 1) * 512);
        ecc.insert(ecc.end(), 16, 0xEE);
    }
    auto back_ecc = read_card_image(ecc.data(), ecc.size(), &err);
    CHECK(back_ecc && *back_ecc == dirs);
    // an empty card: no directories
    const Bytes empty = build_card_image({}, &err);
    auto none = read_card_image(empty.data(), empty.size(), &err);
    CHECK(none && none->empty());
    // not a card
    Bytes junk(4096, 0);
    CHECK(!read_card_image(junk.data(), junk.size(), &err));
    CHECK(!read_card_image(img.data(), img.size() / 2, &err));
}

// What a game's own writes leave: a file whose clusters are not consecutive (moved through the FAT), a deleted
// directory (its entry's exists bit clear).
TEST(card_image_follows_the_fat) {
    const Directories dirs = {other_save(), game_like_save(3)};
    std::string err;
    Bytes img = build_card_image(dirs, &err);
    const std::uint32_t alloc_off = r32(img, 52), ifat0 = r32(img, 80);
    const std::uint32_t fat_cluster = r32(img, std::size_t{ifat0} * kClusterSize);   // FAT cluster 0 (entries 0..255)
    auto fat_at = [&](std::uint32_t c) { return std::size_t{fat_cluster} * kClusterSize + 4 * c; };
    // the root's entry 3 (the second directory) -> its first cluster; its entry 4 is BASLUS-21050 (after icon / view)
    auto entry = [&](std::uint32_t first_cluster, std::uint32_t i) {
        return std::size_t{first_cluster + alloc_off} * kClusterSize + i * 512;
    };
    const std::uint32_t root = r32(img, 60);
    const std::uint32_t dir2 = r32(img, entry(root, 3) + 16);
    const std::size_t save_entry = entry(dir2, 4);
    const std::uint32_t first = r32(img, save_entry + 16);
    // move the file's second cluster to a free one near the card's end, relinking the chain around it
    const std::uint32_t second = r32(img, fat_at(first)) & 0x7FFFFFFFu;
    const std::uint32_t third = r32(img, fat_at(second));
    const std::uint32_t moved = 240;   // still free (the save uses fewer), inside FAT cluster 0
    CHECK(r32(img, fat_at(moved)) == 0x7FFFFFFFu);
    std::memcpy(&img[std::size_t{moved + alloc_off} * kClusterSize], &img[std::size_t{second + alloc_off} * kClusterSize], kClusterSize);
    std::memset(&img[std::size_t{second + alloc_off} * kClusterSize], 0xAB, kClusterSize);
    w32(img, fat_at(first), moved | 0x80000000u);
    w32(img, fat_at(moved), third);
    w32(img, fat_at(second), 0x7FFFFFFFu);
    auto back = read_card_image(img.data(), img.size(), &err);
    CHECK(back && back->size() == 2 && (*back)[1] == dirs[1]);
    // delete the first directory: only the game's save is left
    const std::size_t e2 = entry(root, 2);
    img[e2 + 1] &= 0x7F;   // mode's 0x8000 (exists) clear
    back = read_card_image(img.data(), img.size(), &err);
    CHECK(back && back->size() == 1 && (*back)[0] == dirs[1]);
    // a chain that ends before its file is an error, not a short file
    w32(img, fat_at(moved), 0xFFFFFFFFu);
    CHECK(!read_card_image(img.data(), img.size(), &err) && err.find("chain") != std::string::npos);
}

TEST(psu_round_trip) {
    const CardSaveDirectory d = game_like_save(4);
    const Bytes psu = write_psu(d);
    // directory, ".", "..", then per file a header and its bytes padded to 1 KiB
    CHECK(psu.size() == 512 * 3 + 3 * 512 + 1024 + 15360 + 62464);
    CHECK(r32(psu, 4) == 5 && std::string(reinterpret_cast<const char*>(&psu[512 + 64])) == ".");
    std::string err;
    auto back = read_psu(psu, &err);
    CHECK(back && *back == d);
    CHECK(!read_psu(Bytes(psu.begin(), psu.begin() + 512 * 4 + 100), &err));   // cut inside a file
    CHECK(!read_psu(Bytes(2048, 0), &err));
}

TEST(max_from_mymcplus) {
    std::string err;
    auto d = read_max(Bytes(std::begin(kMax), std::end(kMax)), &err);
    CHECK(d.has_value());
    if (d) CHECK(same_files(*d, max_save()));
    // the packed stream cut short: refused (not padded with garbage)
    CHECK(!read_max(Bytes(std::begin(kMax), std::begin(kMax) + 0x5C + 40), &err));
    CHECK(!read_max(Bytes(100, 0), &err));
}

TEST(max_padding_past_the_end) {
    // fsrobust: count 2, 37 unpacked bytes, one 1-byte file: the padding takes the offset to 40, past the end; the
    // unsigned "bytes left" wrapped and the second record was read outside the buffer
    Bytes s(37, 0);
    s[0] = 1;   // the first file: 1 byte
    std::memcpy(&s[4], "A", 1);
    s[36] = 0x5A;
    std::string err;
    CHECK(!read_max_files(s, 2, "BASLUS-21050", &err) && err.find("ends early") != std::string::npos);
    auto one = read_max_files(s, 1, "BASLUS-21050", &err);   // the same stream with its true count reads
    CHECK(one && one->files.size() == 1 && one->files[0].content == Bytes{0x5A});
    // exactly at the end, and one short of a header
    CHECK(!read_max_files(Bytes(35, 0), 1, "BASLUS-21050", &err));
}

TEST(card_file_longer_than_the_card) {
    // fsrobust: a corrupt entry's length (up to 4 GB) was reserved before the chain was read
    const Directories dirs = {game_like_save(3)};
    std::string err;
    Bytes img = build_card_image(dirs, &err);
    const std::uint32_t alloc_off = r32(img, 52), root = r32(img, 60);
    const std::uint32_t dir1 = r32(img, std::size_t{root + alloc_off} * kClusterSize + 2 * 512 + 16);
    const std::size_t save_entry = std::size_t{dir1 + alloc_off} * kClusterSize + 4 * 512;
    CHECK(r32(img, save_entry + 4) == dirs[0].files[2].content.size());
    w32(img, save_entry + 4, 0xFFFFFFF0u);
    CHECK(!read_card_image(img.data(), img.size(), &err) && err.find("longer than the card") != std::string::npos);
}

TEST(replace_file_keeps_the_old_one) {
    // fsrobust: the one way settings, controls, launcher and save files are replaced (include/b3port/fileio.h)
    Temp t("replace");
    std::string err;
    const fs::path f = t.root / "x.ini";
    CHECK(b3io::replace_file(f, "one\n", &err));
    CHECK(read_bytes(f) == Bytes({'o', 'n', 'e', '\n'}));
    CHECK(b3io::replace_file(f, "two", &err) && read_bytes(f) == Bytes({'t', 'w', 'o'}));
    CHECK(!fs::exists(t.root / "x.ini.tmp"));
    // a folder that cannot be written: false, the old file as it was, no .tmp left
    ::chmod(t.root.c_str(), 0555);
    const bool locked = !std::ofstream(t.root / "probe");   // (root ignores the mode: the check is skipped)
    if (locked) {
        CHECK(!b3io::replace_file(f, "three", &err) && !err.empty());
        CHECK(read_bytes(f) == Bytes({'t', 'w', 'o'}));
        CHECK(!fs::exists(t.root / "x.ini.tmp"));
    }
    ::chmod(t.root.c_str(), 0755);
    // UTF-8 names (Windows: opened wide)
    const fs::path u = b3io::u8path("J\xC3\xBCrgen Jos\xC3\xA9 \xE6\x9D\xB1\xE4\xBA\xAC");
    fs::create_directories(t.root / u);
    CHECK(b3io::replace_file(t.root / u / "pc_settings.ini", "x", &err));
    std::FILE* r = b3io::fopen(t.root / u / "pc_settings.ini", "rb");
    CHECK(r != nullptr);
    if (r) std::fclose(r);
    CHECK(b3io::u8string(u) == "J\xC3\xBCrgen Jos\xC3\xA9 \xE6\x9D\xB1\xE4\xBA\xAC");
    // not UTF-8: read as Latin-1, never a throw
    CHECK(b3io::u8string(b3io::u8path("caf\xE9")) == "caf\xC3\xA9");
    CHECK(b3io::latin1_to_utf8("\xC9") == "\xC3\x89");
}

// i25lang review: a temporary name no other process (or call) picks, beside the file, and a replace through it
// saves160 (L4): a player's file read whole for a read-modify-write: there and read, not there, there but not readable
TEST(read_text_tells_missing_from_unreadable) {
    Temp t("readtext");
    std::string text;
    CHECK(b3io::read_text(t.root / "none.ini", text) == b3io::ReadText::kMissing && text.empty());
    write_bytes(t.root / "a.ini", Bytes{'x', '=', '1', '\n'});
    CHECK(b3io::read_text(t.root / "a.ini", text) == b3io::ReadText::kRead && text == "x=1\n");
    write_bytes(t.root / "empty.ini", Bytes{});
    CHECK(b3io::read_text(t.root / "empty.ini", text) == b3io::ReadText::kRead && text.empty());
    if (::geteuid() != 0) {
        fs::permissions(t.root / "a.ini", fs::perms::none);
        CHECK(b3io::read_text(t.root / "a.ini", text) == b3io::ReadText::kFailed);
        fs::permissions(t.root / "a.ini", fs::perms::owner_read | fs::perms::owner_write);
    }
    fs::create_directories(t.root / "dir.ini");
    CHECK(b3io::read_text(t.root / "dir.ini", text) == b3io::ReadText::kFailed);
}

TEST(tmp_unique_names) {
    const fs::path p = fs::path("build") / "test_save_formats.d" / "tmpu" / "GLOBALFR.BIN";
    std::error_code ec;
    fs::remove_all(p.parent_path(), ec);
    fs::create_directories(p.parent_path());
    const fs::path a = b3io::tmp_unique(p), b = b3io::tmp_unique(p);
    CHECK(a != b);
    CHECK(a.parent_path() == p.parent_path() && b.parent_path() == p.parent_path());
    CHECK(a.filename().string().rfind("GLOBALFR.BIN.", 0) == 0 && a.extension() == ".tmp");
    CHECK(a != b3io::tmp_beside(p));
    // two writers at once, each through its own name: the file is one of the two whole, nothing left beside it
    const std::string one(4096, '1'), two(4096, '2');
    std::thread t1([&] { for (int i = 0; i < 50; ++i) { const fs::path t = b3io::tmp_unique(p); if (b3io::write_synced(t, one, nullptr, false)) b3io::commit_replace(t, p, nullptr, false); } });
    std::thread t2([&] { for (int i = 0; i < 50; ++i) { const fs::path t = b3io::tmp_unique(p); if (b3io::write_synced(t, two, nullptr, false)) b3io::commit_replace(t, p, nullptr, false); } });
    t1.join();
    t2.join();
    std::ifstream in(p, std::ios::binary);
    const std::string got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(got == one || got == two);
    int files = 0;
    for (const auto& e : fs::directory_iterator(p.parent_path())) (void)e, ++files;
    CHECK(files == 1);
}

TEST(failed_save_keeps_the_backups) {
    // fsrobust (the memory card review): a save that cannot be written keeps profile-N.sav and every backup, and its
    // retries do not rotate the good backups out
    Temp t("failsave");
    std::string err;
    for (int k = 0; k < 4; ++k) CHECK(store_profile(t.root, 2, {game_like_save(10 + k)}, &err));
    auto backups = [&] {
        std::vector<std::string> v;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(t.root / "backups", ec)) v.push_back(e.path().filename().string());
        std::sort(v.begin(), v.end());
        return v;
    };
    const std::vector<std::string> before = backups();
    CHECK(before.size() == 3);
    const Bytes sav = read_bytes(profile_file(t.root, 2));
    ::chmod(t.root.c_str(), 0555);
    const bool locked = !std::ofstream(t.root / "probe");
    if (locked) {
        for (int k = 0; k < 15; ++k) CHECK(!store_profile(t.root, 2, {game_like_save(20)}, &err));
        CHECK(!err.empty());
        CHECK(backups() == before);
        CHECK(read_bytes(profile_file(t.root, 2)) == sav);
        CHECK(!fs::exists(b3io::tmp_beside(profile_file(t.root, 2))));
    }
    ::chmod(t.root.c_str(), 0755);
    // writable again: saved, and the file it replaced kept once
    CHECK(store_profile(t.root, 2, {game_like_save(20)}, &err));
    CHECK(backups().size() == 4);
    // the same save again (the game saving the same bytes): nothing written, no copy of it
    const auto mtime = fs::last_write_time(profile_file(t.root, 2));
    CHECK(store_profile(t.root, 2, {game_like_save(20)}, &err));
    CHECK(store_profile(t.root, 2, {game_like_save(20)}, &err));
    CHECK(backups().size() == 4);
    CHECK(fs::last_write_time(profile_file(t.root, 2)) == mtime);
}

TEST(backups_keep_older_days) {
    // fsrobust: autosaves cannot push every older save out: the newest 8, and the first of each of the last 3 days
    Temp t("backupdays");
    std::string err;
    CHECK(store_profile(t.root, 1, {game_like_save(1)}, &err));
    for (int day = 1; day <= 4; ++day)
        for (int k = 0; k < (day == 4 ? 12 : 5); ++k) CHECK(!backup_profile(t.root, 1, local_noon(2026, 11, day) + 60 * k).empty());
    const std::vector<std::string> names = backup_names(t.root);
    CHECK(names.size() == 8 + 3);   // day 4's newest 8 and its first, the first of days 3 and 2; day 1 gone
    CHECK(std::count(names.begin(), names.end(), "profile-1-20261104-120000.sav") == 1);
    CHECK(std::count(names.begin(), names.end(), "profile-1-20261103-120000.sav") == 1);
    CHECK(std::count(names.begin(), names.end(), "profile-1-20261102-120000.sav") == 1);
    CHECK(std::none_of(names.begin(), names.end(), [](const std::string& n) { return n.rfind("profile-1-20261101", 0) == 0; }));
    CHECK(std::none_of(names.begin(), names.end(), [](const std::string& n) { return n == "profile-1-20261103-120100.sav"; }));
    // the same second twice: "-2" is the newer one (the names sorted it first)
    Temp u("backupsame");
    CHECK(store_profile(u.root, 1, {game_like_save(1)}, &err));
    for (int k = 0; k < 10; ++k) CHECK(!backup_profile(u.root, 1, local_noon(2026, 11, 5)).empty());
    const std::vector<std::string> same = backup_names(u.root);
    CHECK(same.size() == 9);
    CHECK(std::count(same.begin(), same.end(), "profile-1-20261105-120000.sav") == 1);    // the day's first stays
    CHECK(std::count(same.begin(), same.end(), "profile-1-20261105-120000-10.sav") == 1); // and the newest
    CHECK(std::count(same.begin(), same.end(), "profile-1-20261105-120000-2.sav") == 0);  // the second, rotated out
}

TEST(missing_save_folder_not_made) {
    // fsrobust: a chosen save folder that has gone (a network folder not connected) is an error, never a new local
    // folder in its place
    Temp t("missing");
    std::string err;
    const fs::path gone = t.root / "nas" / "B3 saves";
    CHECK(!store_profile(gone, 1, {game_like_save(1)}, &err) && err.find("not there") != std::string::npos);
    CHECK(!write_active_slot(gone, 2, &err));
    write_bytes(t.root / "in.psu", write_psu(game_like_save(9)));
    CHECK(!import_profile(gone, 1, t.root / "in.psu", 1793762859, &err));
    CHECK(!fs::exists(t.root / "nas"));
    CHECK(!saves_root_ready(gone, false, &err) && !fs::exists(gone));
    CHECK(saves_root_ready(gone, true, &err) && fs::is_directory(gone));   // the default (or a named) folder: made
    CHECK(store_profile(gone, 1, {game_like_save(1)}, &err));
}

TEST(import_keeps_the_old_save) {
    // fsrobust: the import's .bak copy is checked, and the old save is kept with the backups too
    Temp t("importbak");
    std::string err;
    CHECK(store_profile(t.root, 1, {game_like_save(1)}, &err));
    const Bytes old = read_bytes(profile_file(t.root, 1));
    write_bytes(t.root / "in.psu", write_psu(game_like_save(9)));
    CHECK(import_profile(t.root, 1, t.root / "in.psu", 1793762859, &err));
    CHECK(read_bytes(t.root / "profile-1.sav.bak") == old);
    const std::vector<std::string> names = backup_names(t.root);
    CHECK(names.size() == 1 && read_bytes(t.root / "backups" / names[0]) == old);
    // the .bak cannot be written (a folder in its place): nothing changes
    const Bytes now = read_bytes(profile_file(t.root, 1));
    fs::remove(t.root / "profile-1.sav.bak");
    fs::create_directories(t.root / "profile-1.sav.bak" / "x");
    write_bytes(t.root / "in2.psu", write_psu(game_like_save(10)));
    CHECK(!import_profile(t.root, 1, t.root / "in2.psu", 1793762859, &err) && err.find(".bak") != std::string::npos);
    CHECK(read_bytes(profile_file(t.root, 1)) == now);
}

TEST(read_any_and_game_save) {
    Temp t("any");
    std::string err;
    const CardSaveDirectory save = game_like_save(5);
    // a card image (.ps2, with the ECC area) holding two games' saves
    {
        const Bytes img = build_card_image({other_save(), save}, &err);
        Bytes ecc;
        for (std::size_t p = 0; p < kPageCount; ++p) {
            ecc.insert(ecc.end(), img.begin() + p * 512, img.begin() + (p + 1) * 512);
            ecc.insert(ecc.end(), 16, 0);
        }
        write_bytes(t.root / "Mcd001.ps2", ecc);
        auto all = read_any(t.root / "Mcd001.ps2", &err);
        CHECK(all && all->size() == 2);
        auto game = game_save(*all, &err);
        CHECK(game && game->size() == 1 && (*game)[0] == save);
    }
    write_bytes(t.root / "x.psu", write_psu(save));
    auto psu = read_any(t.root / "x.psu", &err);
    CHECK(psu && psu->size() == 1 && (*psu)[0] == save);
    write_bytes(t.root / "y.max", Bytes(std::begin(kMax), std::end(kMax)));
    auto max = read_any(t.root / "y.max", &err);
    CHECK(max && max->size() == 1 && same_files((*max)[0], max_save()));
    write_bytes(t.root / "z.sav", write_sav({save}));
    auto sav = read_any(t.root / "z.sav", &err);
    CHECK(sav && sav->size() == 1 && (*sav)[0] == save);
    // a PCSX2 folder memory card: its superblock file and one folder per save (each with an _pcsx2_index)
    const fs::path folder = t.root / "Mcd001.ps2.folder";
    write_bytes(folder / "_pcsx2_superblock", Bytes(512, 0));
    for (const auto& f : save.files) write_bytes(folder / save.name / f.name, f.content);
    write_bytes(folder / save.name / "_pcsx2_index", Bytes{'{', '}'});
    write_bytes(folder / "BESLES-00000" / "data", Bytes(10, 1));
    auto card = read_any(folder, &err);
    CHECK(card && card->size() == 2);
    auto game = card ? game_save(*card, &err) : std::nullopt;
    CHECK(game && game->size() == 1 && (*game)[0].files.size() == 3);
    if (game) for (const auto& f : save.files) {
        bool found = false;
        for (const auto& g : (*game)[0].files) found = found || (g.name == f.name && g.content == f.content);
        CHECK(found);
    }
    // picked through a file dialog: the folder card's superblock file stands for the card
    auto picked = read_any(folder / "_pcsx2_superblock", &err);
    CHECK(picked && picked->size() == 2);
    // one save folder alone
    auto one = read_any(folder / save.name, &err);
    CHECK(one && one->size() == 1 && (*one)[0].name == save.name);
    // no Burnout 3 save / not a save
    CHECK(!game_save({other_save()}, &err) && err.find("BESLES-00000") != std::string::npos);
    write_bytes(t.root / "notes.txt", Bytes(3000, 'a'));
    CHECK(!read_any(t.root / "notes.txt", &err));
    CHECK(!read_any(t.root / "missing.psu", &err));
}

TEST(save_backups) {
    // mac5 (proposal 1): the old profile-N.sav is copied to backups/ before it is replaced; fsrobust: the newest 8 per
    // slot stay, and the first of the day (13 on one day: 8 + 1)
    Temp t("backups");
    std::string err;
    const std::int64_t noon = local_noon(2026, 11, 8);
    CHECK(backup_profile(t.root, 1, noon).empty());                 // no file yet: nothing to keep
    CHECK(store_profile(t.root, 1, {game_like_save(1)}, &err));     // the first save: no backup
    CHECK(!fs::exists(t.root / "backups") || fs::is_empty(t.root / "backups"));
    for (int k = 0; k < 13; ++k) CHECK(!backup_profile(t.root, 1, noon + k).empty());
    std::size_t n = 0;
    for (const auto& e : fs::directory_iterator(t.root / "backups")) n += e.path().filename().string().rfind("profile-1-", 0) == 0;
    CHECK(n == kKeepBackups + 1);
    CHECK(fs::exists(t.root / "backups" / "profile-1-20261108-120000.sav"));   // the day's first
    // a backup reads back as the save it kept; another slot's files are not counted against slot 1
    CHECK(store_profile(t.root, 3, {game_like_save(3)}, &err) && store_profile(t.root, 3, {game_like_save(4)}, &err));
    std::size_t three = 0;
    for (const auto& e : fs::directory_iterator(t.root / "backups"))
        if (e.path().filename().string().rfind("profile-3-", 0) == 0) {
            ++three;
            auto kept = read_sav_file(e.path(), &err);
            CHECK(kept && kept->size() == 1 && (*kept)[0] == game_like_save(3));
        }
    CHECK(three == 1);
}

TEST(store_profiles) {
    Temp t("store");
    std::string err;
    // nothing yet: a fresh card
    auto p = load_profile(t.root, 1, &err);
    CHECK(p && p->source == ProfileSource::kNone && p->dirs.empty());
    CHECK(!load_profile(t.root, 0, &err) && !load_profile(t.root, 6, &err));
    // the older folder layout is read when there is no .sav
    const CardSaveDirectory save = game_like_save(6);
    for (const auto& f : save.files) write_bytes(t.root / "profile-2" / save.name / f.name, f.content);
    p = load_profile(t.root, 2, &err);
    CHECK(p && p->source == ProfileSource::kFolder && p->dirs.size() == 1 && p->dirs[0].files.size() == 3);
    // ... and the .sav wins once there is one
    const CardSaveDirectory newer = game_like_save(7);
    CHECK(store_profile(t.root, 2, {newer}, &err));
    p = load_profile(t.root, 2, &err);
    CHECK(p && p->source == ProfileSource::kSav && p->dirs.size() == 1 && p->dirs[0] == newer);
    CHECK(!fs::exists(t.root / "profile-2.sav.tmp"));
    // import: a .psu into slot 2, the old .sav kept as .bak; a file without the game's save changes nothing
    write_bytes(t.root / "in.psu", write_psu(save));
    CHECK(import_profile(t.root, 2, t.root / "in.psu", 1793762859, &err));
    p = load_profile(t.root, 2, &err);
    CHECK(p && p->dirs.size() == 1 && same_files(p->dirs[0], save));
    auto bak = read_sav_file(t.root / "profile-2.sav.bak", &err);
    CHECK(bak && bak->size() == 1 && (*bak)[0] == newer);
    write_bytes(t.root / "other.psu", write_psu(other_save()));
    CHECK(!import_profile(t.root, 2, t.root / "other.psu", 0, &err));
    p = load_profile(t.root, 2, &err);
    CHECK(p && same_files(p->dirs[0], save));
    // a .max has no times: the import's clock fills them
    write_bytes(t.root / "in.max", Bytes(std::begin(kMax), std::end(kMax)));
    auto imported = import_game_save(t.root / "in.max", 1793762859, &err);
    CHECK(imported && (*imported)[0].created == card_timestamp_from_unix(1793762859) &&
          (*imported)[0].files[0].modified == card_timestamp_from_unix(1793762859));
    // the active slot
    CHECK(read_active_slot(t.root) == 1);
    CHECK(write_active_slot(t.root, 3, &err) && read_active_slot(t.root) == 3);
    // the player's folder (per platform)
#if defined(__APPLE__)
    if (const char* h = std::getenv("HOME"))
        CHECK(default_saves_root() == fs::path(h) / "Library" / "Application Support" / "b3port" / "native" / "saves");
#else   // Linux's XDG rule
    const char* old = std::getenv("XDG_DATA_HOME");
    const std::string keep = old ? old : "";
    setenv("XDG_DATA_HOME", "/xdg", 1);
    CHECK(default_saves_root() == fs::path("/xdg/b3port/native/saves"));
    unsetenv("XDG_DATA_HOME");
    if (const char* h = std::getenv("HOME")) CHECK(default_saves_root() == fs::path(h) / ".local/share/b3port/native/saves");
    if (old) setenv("XDG_DATA_HOME", keep.c_str(), 1);
#endif
}

// The card the game sees: a save written page by page through the device lands in profile-N.sav once the card is quiet,
// byte for byte; the next start presents it again.
TEST(profile_card_failed_save_notice) {
    // fsrobust: a settled save that cannot be written says so once (the window's notice: pcpage.cpp save_alert), is
    // retried, and says so again when it is written
    Temp t("cardfail");
    setenv("B3NATIVE_CARD_PERSIST", "1", 1);
    unsetenv("B3NATIVE_CARD_FILE_TIME");
    unsetenv("B3NATIVE_CARD_CLOCK");
    std::string err;
    const Bytes written = build_card_image({game_like_save(8)}, &err);
    ProfileCard card(t.root);
    CHECK(card.attach(1, &err));
    for (std::uint32_t pg = 0; pg < kPageCount; pg += 16)
        if (std::memcmp(&written[std::size_t{pg} * 512], &card.device().image()[std::size_t{pg} * 512], 16 * 512) != 0)
            card.device().write_pages(pg, &written[std::size_t{pg} * 512], 16 * 512);
    card.tick(1000);
    ::chmod(t.root.c_str(), 0555);
    if (!std::ofstream(t.root / "probe")) {   // (root ignores the mode: the check is skipped)
        card.tick(1000 + ProfileCard::kSettleVBlanks);
        CHECK(card.status().serial == 1 && !card.status().ok && card.status().text.rfind(ProfileCard::kSaveFailed, 0) == 0);
        std::uint64_t v = 1000 + ProfileCard::kSettleVBlanks;
        v += ProfileCard::kRetryVBlanks;
        card.tick(v);   // the retry fails too: no second notice yet
        CHECK(card.status().serial == 1);
        v += ProfileCard::kRetryVBlanks;
        card.tick(v);
        CHECK(card.status().serial == 1);
        v += ProfileCard::kRetryVBlanks;
        card.tick(v);   // the 4th failure (30 s on): the notice again
        CHECK(card.status().serial == 2 && card.status().text.rfind(ProfileCard::kSaveFailed, 0) == 0);
        CHECK(!fs::exists(profile_file(t.root, 1)));
        ::chmod(t.root.c_str(), 0755);
        card.tick(v + ProfileCard::kRetryVBlanks);
        CHECK(fs::exists(profile_file(t.root, 1)));
        CHECK(card.status().serial == 3 && card.status().ok);
    }
    ::chmod(t.root.c_str(), 0755);
}

TEST(profile_card_not_saved_at_exit) {
    // fsrobust: the session ends with a settled save the save folder will not take: NOT SAVED in the status and the
    // log, a copy in the rescue folder, and what to tell the player
    Temp t("cardrescue");
    setenv("B3NATIVE_CARD_PERSIST", "1", 1);
    unsetenv("B3NATIVE_CARD_FILE_TIME");
    unsetenv("B3NATIVE_CARD_CLOCK");
    std::string err;
    const fs::path saves = t.root / "saves", rescue = t.root / "unsaved";
    fs::create_directories(saves);
    const Bytes written = build_card_image({game_like_save(8)}, &err);
    ProfileCard card(saves);
    CHECK(card.attach(1, &err));
    for (std::uint32_t pg = 0; pg < kPageCount; pg += 16)
        if (std::memcmp(&written[std::size_t{pg} * 512], &card.device().image()[std::size_t{pg} * 512], 16 * 512) != 0)
            card.device().write_pages(pg, &written[std::size_t{pg} * 512], 16 * 512);
    card.tick(1000);
    ::chmod(saves.c_str(), 0555);
    if (!std::ofstream(saves / "probe")) {
        card.tick(1000 + ProfileCard::kSettleVBlanks);   // settled; the flush fails
        CHECK(!card.writing());
        const std::string said = card.flush_at_exit(rescue);
        CHECK(said.find("could not be written") != std::string::npos && said.find(b3io::u8string(rescue)) != std::string::npos);
        CHECK(card.status().text.find("NOT SAVED AT EXIT") != std::string::npos);
        std::size_t copies = 0, origins = 0;
        for (const auto& e : fs::directory_iterator(rescue)) {
            if (e.path().extension() == ".txt") {   // langfix: the copy's origin note beside it (save_store.h exit_copy_origin)
                ++origins;
                continue;
            }
            ++copies;
            const b3native::save::ExitCopyOrigin origin = b3native::save::exit_copy_origin(e.path());
            CHECK(origin.known && origin.saves == saves);
            CHECK(b3native::save::exit_copy_place(origin, saves, "") == b3native::save::CopyPlace::kHere);
            CHECK(b3native::save::exit_copy_place(origin, t.root, "") == b3native::save::CopyPlace::kElsewhere);   // (another folder, there)
            auto kept = read_sav_file(e.path(), &err);
            CHECK(kept && kept->size() == 1 && (*kept)[0] == game_like_save(8));
        }
        CHECK(copies == 1 && origins == 1);
    }
    ::chmod(saves.c_str(), 0755);
}

TEST(profile_card_exit_mid_save) {
    // fsrobust: the session ends while the game is still writing its save: the half-written card does not replace the
    // last complete save (it goes beside it); a settled card is written as usual
    Temp t("cardexit");
    setenv("B3NATIVE_CARD_PERSIST", "1", 1);
    unsetenv("B3NATIVE_CARD_FILE_TIME");
    unsetenv("B3NATIVE_CARD_CLOCK");
    std::string err;
    const Bytes written = build_card_image({game_like_save(8)}, &err);
    ProfileCard card(t.root);
    CHECK(card.attach(1, &err));
    auto write_all = [&](const Bytes& img) {
        for (std::uint32_t pg = 0; pg < kPageCount; pg += 16)
            if (std::memcmp(&img[std::size_t{pg} * 512], &card.device().image()[std::size_t{pg} * 512], 16 * 512) != 0)
                card.device().write_pages(pg, &img[std::size_t{pg} * 512], 16 * 512);
    };
    write_all(written);
    card.tick(1000);
    card.tick(1000 + ProfileCard::kSettleVBlanks);   // settled: written
    const Bytes good = read_bytes(profile_file(t.root, 1));
    CHECK(!card.writing());
    // the next save begins: some pages written, then the session ends
    const Bytes next = build_card_image({game_like_save(9)}, &err);
    card.device().write_pages(64, &next[64 * 512], 16 * 512);
    card.tick(2000);
    CHECK(card.writing());
    const std::string said = card.flush_at_exit(t.root / "unsaved");
    CHECK(said.find("still saving") != std::string::npos);
    CHECK(read_bytes(profile_file(t.root, 1)) == good);
    CHECK(fs::exists(t.root / "profile-1.sav.unfinished"));
    // settled before the end: written, nothing to say
    write_all(next);
    card.tick(3000);
    card.tick(3000 + ProfileCard::kSettleVBlanks - 1);
    CHECK(card.writing());
    card.tick(3000 + ProfileCard::kSettleVBlanks);
    CHECK(!card.writing() && card.flush_at_exit(t.root / "unsaved").empty());
    auto stored = read_sav_file(profile_file(t.root, 1), &err);
    CHECK(stored && stored->size() == 1 && (*stored)[0] == game_like_save(9));
}

TEST(profile_card_async_write) {
    // audit22: the settled save's disk work on a worker -- the same profile-N.sav bytes as on the game's thread, the
    // result (SAVED) taken at a later tick, two saves close together (the newer one last on the disk), a quit straight
    // after a save (flush_at_exit waits for the write), and a refused thread (the write done on the asking thread)
    setenv("B3NATIVE_CARD_PERSIST", "1", 1);
    unsetenv("B3NATIVE_CARD_FILE_TIME");
    unsetenv("B3NATIVE_CARD_CLOCK");
    unsetenv("B3NATIVE_CARD_ASYNC");
    std::string err;
    auto write_all = [](ProfileCard& card, const Bytes& img) {
        for (std::uint32_t pg = 0; pg < kPageCount; pg += 16)
            if (std::memcmp(&img[std::size_t{pg} * 512], &card.device().image()[std::size_t{pg} * 512], 16 * 512) != 0)
                card.device().write_pages(pg, &img[std::size_t{pg} * 512], 16 * 512);
    };
    auto settle = [](ProfileCard& card, std::uint64_t v) {   // ticks until the write on the disk is taken
        for (int i = 0; i < 2000 && card.write_in_flight(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            card.tick(++v);
        }
        return v;
    };
    const Bytes s8 = build_card_image({game_like_save(8)}, &err), s9 = build_card_image({game_like_save(9)}, &err);
    Temp a("cardsync"), b("cardasync");
    ProfileCard sync(a.root), async(b.root);
    CHECK(!sync.async() && !async.async());
    async.set_async(true);
    CHECK(sync.attach(1, &err) && async.attach(1, &err));
    for (ProfileCard* c : {&sync, &async}) {
        write_all(*c, s8);
        c->tick(1000);
        c->tick(1000 + ProfileCard::kSettleVBlanks);
    }
    CHECK(!sync.write_in_flight() && sync.status().ok && sync.status().text == ProfileCard::kSaved);
    CHECK(async.write_in_flight() && async.status().serial == 0);   // (its result at a later tick)
    CHECK(!async.writing());                                        // (settled: a quit is not held for the disk)
    settle(async, 1000 + ProfileCard::kSettleVBlanks);
    CHECK(!async.write_in_flight() && async.status().ok && async.status().text == ProfileCard::kSaved);
    CHECK(read_bytes(profile_file(a.root, 1)) == read_bytes(profile_file(b.root, 1)));   // the same bytes
    // two saves close together: the second settles while the first may still be on the disk
    write_all(async, s9);
    async.tick(2000);
    async.tick(2000 + ProfileCard::kSettleVBlanks);
    write_all(async, s8);
    async.tick(2001 + ProfileCard::kSettleVBlanks);
    async.tick(2001 + 2 * ProfileCard::kSettleVBlanks);
    CHECK(async.flush_at_exit(b.root / "unsaved").empty() && !async.write_in_flight());
    auto stored = read_sav_file(profile_file(b.root, 1), &err);
    CHECK(stored && stored->size() == 1 && (*stored)[0] == game_like_save(8));
    // a quit straight after a save: the write finished by flush_at_exit
    write_all(async, s9);
    async.tick(3000);
    async.tick(3000 + ProfileCard::kSettleVBlanks);
    CHECK(async.write_in_flight());
    CHECK(async.flush_at_exit(b.root / "unsaved").empty() && !async.write_in_flight());
    stored = read_sav_file(profile_file(b.root, 1), &err);
    CHECK(stored && stored->size() == 1 && (*stored)[0] == game_like_save(9));
    // the system refuses the thread: the write runs when the next tick asks for it
    b3port::spawn_fail_for_tests(true);
    write_all(async, s8);
    async.tick(4000);
    async.tick(4000 + ProfileCard::kSettleVBlanks);
    async.tick(4001 + ProfileCard::kSettleVBlanks);
    b3port::spawn_fail_for_tests(false);
    CHECK(!async.write_in_flight());
    stored = read_sav_file(profile_file(b.root, 1), &err);
    CHECK(stored && stored->size() == 1 && (*stored)[0] == game_like_save(8));
}

TEST(profile_card_exit_throwaway) {
    // a replay's throwaway card: its last write under kSettleVBlanks before the end (still saving) and a save folder
    // that will not take the save leave no notice, no .unfinished, no rescue copy and no SAVE FAILED status
    Temp t("cardthrow");
    setenv("B3NATIVE_CARD_PERSIST", "1", 1);
    unsetenv("B3NATIVE_CARD_FILE_TIME");
    unsetenv("B3NATIVE_CARD_CLOCK");
    std::string err;
    const fs::path saves = t.root / "saves", rescue = t.root / "unsaved";
    fs::create_directories(saves);
    const Bytes written = build_card_image({game_like_save(8)}, &err);
    {
        ProfileCard card(saves);
        CHECK(card.attach(1, &err));
        card.device().write_pages(64, &written[64 * 512], 16 * 512);
        card.tick(1000);
        card.tick(1000 + ProfileCard::kSettleVBlanks - 1);   // the replay ends 59 VBlanks after the write
        CHECK(card.writing());
        const std::uint64_t serial = card.status().serial;
        CHECK(card.flush_at_exit(rescue, true).empty());
        CHECK(!card.writing());
        CHECK(card.status().serial == serial);
        CHECK(!fs::exists(saves / "profile-1.sav.unfinished"));
        CHECK(!fs::exists(rescue));
    }   // (the destructor writes nothing either)
    CHECK(!fs::exists(saves / "profile-1.sav.unfinished") && !fs::exists(rescue));
    // settled, but the folder will not take it: no rescue copy
    ProfileCard card(saves);
    CHECK(card.attach(1, &err));
    card.device().write_pages(64, &written[64 * 512], 16 * 512);
    card.tick(2000);
    ::chmod(saves.c_str(), 0555);
    if (!std::ofstream(saves / "probe")) {
        card.tick(2000 + ProfileCard::kSettleVBlanks);
        CHECK(card.flush_at_exit(rescue, true).empty());
        CHECK(!fs::exists(rescue));
        CHECK(card.status().text.find("NOT SAVED AT EXIT") == std::string::npos);
    }
    ::chmod(saves.c_str(), 0755);
}

TEST(profile_card_writes_back) {
    Temp t("card");
    setenv("B3NATIVE_CARD_PERSIST", "1", 1);
    unsetenv("B3NATIVE_CARD_FILE_TIME");
    unsetenv("B3NATIVE_CARD_CLOCK");
    std::string err;
    const CardSaveDirectory save = game_like_save(8);
    const Bytes written = build_card_image({save}, &err);   // what the game's writes leave on the card
    {
        ProfileCard card(t.root);
        CHECK(card.attach(1, &err) && card.source() == ProfileSource::kNone);
        CHECK(card.device().probe() == SaveCard::kProbeNewCard);
        // the game formats nothing (a fresh card is formatted) and writes its save: pages in 16-page transfers
        for (std::uint32_t pg = 0; pg < kPageCount; pg += 16) {
            if (std::memcmp(&written[std::size_t{pg} * 512], &card.device().image()[std::size_t{pg} * 512], 16 * 512) == 0) continue;
            CHECK(card.device().write_pages(pg, &written[std::size_t{pg} * 512], 16 * 512));
        }
        card.tick(1000);
        CHECK(!fs::exists(profile_file(t.root, 1)));   // not before the card has been quiet for a second
        card.tick(1000 + ProfileCard::kSettleVBlanks - 1);
        CHECK(!fs::exists(profile_file(t.root, 1)));
        card.tick(1000 + ProfileCard::kSettleVBlanks);
        CHECK(fs::exists(profile_file(t.root, 1)));
        auto stored = read_sav_file(profile_file(t.root, 1), &err);
        CHECK(stored && stored->size() == 1 && (*stored)[0] == save);
        // export: the game's save as a .sav anywhere
        CHECK(card.status().serial == 1 && card.status().ok && card.status().text == ProfileCard::kSaved);   // saveflow: the bubble
        card.post(ProfileCard::Request::kExport, t.root / "out" / "mine.sav");
        card.tick(2000);
        CHECK(card.status().serial == 2 && card.status().ok);
        auto exported = read_sav_file(t.root / "out" / "mine.sav", &err);
        CHECK(exported && exported->size() == 1 && (*exported)[0] == save);
    }
    {
        ProfileCard again(t.root);
        CHECK(again.attach(1, &err) && again.source() == ProfileSource::kSav);
        CHECK(again.device().image() == written);   // the same card image the game left
        // import: profile-1.sav replaced; the running game's later saves no longer written over it (saveflow: they go
        // beside it, profile-1-unsaved-<stamp>.sav, and each says so)
        write_bytes(t.root / "in.psu", write_psu(game_like_save(9)));
        again.post(ProfileCard::Request::kImport, t.root / "in.psu");
        again.tick(10);
        CHECK(again.status().ok && again.persist() && !again.side_file().empty());
        CHECK(again.device().write_pages(100, &written[100 * 512], 512));
        again.tick(10 + 2 * ProfileCard::kSettleVBlanks);
        again.tick(10 + 4 * ProfileCard::kSettleVBlanks);
        auto now = read_sav_file(profile_file(t.root, 1), &err);
        CHECK(now && same_files((*now)[0], game_like_save(9)));
        auto side = read_sav_file(again.side_file(), &err);
        CHECK(side && side->size() == 1 && (*side)[0] == save);
        CHECK(!again.status().ok && again.status().text.rfind(ProfileCard::kNotSaved, 0) == 0);
        // a file without the game's save: the import fails and says so
        write_bytes(t.root / "other.psu", write_psu(other_save()));
        again.post(ProfileCard::Request::kImport, t.root / "other.psu");
        again.tick(500);
        CHECK(!again.status().ok && again.status().text.find("IMPORT FAILED") == 0);
    }
    // an unreadable save file: an empty card, nothing written over the file
    {
        Temp u("bad");
        write_bytes(profile_file(u.root, 1), Bytes{'B', '3', 'P', 'S', 'A', 'V', 'E', '1', 9, 9});
        ProfileCard card(u.root);
        CHECK(!card.attach(1, &err) && card.device().attached() && !card.persist());
        CHECK(card.status().text.rfind(ProfileCard::kNotSaved, 0) == 0 && card.status().text.find("CAN'T READ PROFILE-1.SAV") != std::string::npos);
        CHECK(card.device().write_pages(0, written.data(), 16 * 512));
        card.tick(0);
        card.tick(1000);
        CHECK(read_bytes(profile_file(u.root, 1)).size() == 10);
        // R6: an in-game IMPORT SAVE in that session: the import is profile-1.sav, and the game's later saves go to the
        // side file its notice names (they were announced there and not written)
        write_bytes(u.root / "in.psu", write_psu(game_like_save(9)));
        card.post(ProfileCard::Request::kImport, u.root / "in.psu");
        card.tick(2000);
        CHECK(card.status().ok && card.persist() && !card.side_file().empty());
        for (std::uint32_t pg = 0; pg < kPageCount; pg += 16)   // (the game's whole save written to its card)
            if (std::memcmp(&written[std::size_t{pg} * 512], &card.device().image()[std::size_t{pg} * 512], 16 * 512) != 0)
                CHECK(card.device().write_pages(pg, &written[std::size_t{pg} * 512], 16 * 512));
        card.tick(2000 + 2 * ProfileCard::kSettleVBlanks);
        card.tick(2000 + 4 * ProfileCard::kSettleVBlanks);
        auto now = read_sav_file(profile_file(u.root, 1), &err);
        CHECK(now && same_files((*now)[0], game_like_save(9)));
        CHECK(fs::exists(card.side_file()));
        CHECK(!card.status().ok && card.status().text.find("SAVED TO " ) != std::string::npos);
    }
    // without B3NATIVE_CARD_PERSIST=1 (proof tools): writes stay in the image
    {
        Temp u("nopersist");
        unsetenv("B3NATIVE_CARD_PERSIST");
        ProfileCard card(u.root);
        CHECK(card.attach(1, &err) && !card.persist());
        CHECK(card.device().write_pages(0, written.data(), 16 * 512));
        card.tick(0);
        card.tick(1000);
        CHECK(card.flush(&err) && !fs::exists(profile_file(u.root, 1)));
    }
}

// 1.1: the save folder chosen in the launcher (launcher.ini saves_dir), and a change of folder's copy: the saves in use
// copied, nothing already there replaced, the old folder untouched
TEST(chosen_save_folder) {
    Temp t("chosen");
    std::string err;
    CHECK(chosen_saves_root(t.root).empty());   // no launcher.ini: the default
    CHECK(chosen_saves_root(fs::path()).empty());
    {
        std::ofstream(t.root / "launcher.ini", std::ios::binary) << "# x\ngame_dir = /g\n";
    }
    CHECK(chosen_saves_root(t.root).empty());   // none chosen
    {
        std::ofstream(t.root / "launcher.ini", std::ios::binary) << "game_dir = /g\r\n  saves_dir =  /cloud/My Drive/B3 caf\xC3\xA9 \r\n";
    }
    CHECK(chosen_saves_root(t.root) == path_from_utf8("/cloud/My Drive/B3 caf\xC3\xA9"));

    const fs::path from = t.root / "old", to = t.root / "new";
    fs::create_directories(from);
    CHECK(!has_saves(from) && !has_saves(to));
    CHECK(copy_saves(from, to, &err) == 0 && fs::is_directory(to));   // nothing to copy: the folder made
    const Directories one{game_like_save(1)}, two{game_like_save(2)};
    CHECK(write_sav_file(profile_file(from, 1), one, &err));
    CHECK(write_sav_file(profile_file(from, 3), two, &err));
    write_bytes(from / "profile-3.sav.bak", Bytes{1, 2, 3});
    write_bytes(from / "profile-2" / "BASLUS-21050" / "icon.sys", Bytes{4, 5});   // an older folder layout
    write_bytes(from / "backups" / "profile-1-20261118-101010.sav", Bytes{6});
    write_bytes(from / "unrelated.txt", Bytes{7});
    CHECK(write_active_slot(from, 3, &err));
    CHECK(has_saves(from));
    // a file already in the new folder is left as it is
    write_bytes(to / "profile-3.sav", Bytes{9, 9});
    int kept = -1;
    CHECK(copy_saves(from, to, &err, &kept) == 5 && kept == 1);
    CHECK(read_bytes(to / "profile-3.sav") == (Bytes{9, 9}));
    CHECK(read_bytes(profile_file(to, 1)) == read_bytes(profile_file(from, 1)));
    CHECK(read_bytes(to / "profile-3.sav.bak") == (Bytes{1, 2, 3}));
    CHECK(read_bytes(to / "profile-2" / "BASLUS-21050" / "icon.sys") == (Bytes{4, 5}));
    CHECK(read_bytes(to / "backups" / "profile-1-20261118-101010.sav") == (Bytes{6}));
    CHECK(!fs::exists(to / "unrelated.txt"));
    CHECK(read_active_slot(to) == 3 && has_saves(to));
    CHECK(fs::exists(profile_file(from, 3)) && read_active_slot(from) == 3);   // the old folder keeps its files
    // again: everything there already
    CHECK(copy_saves(from, to, &err, &kept) == 0 && kept == 6);
    // saves160 (L1): the records, achievements, rivals, progress put aside and saves kept beside a file go too (never
    // over a file there); game.lock does not
    write_bytes(from / "records" / "1" / "default.b3rec", Bytes{1});
    write_bytes(from / "records" / "names.txt", Bytes{2});
    write_bytes(from / "achievements" / "1-p1.json", Bytes{3});
    write_bytes(from / "nemesis.txt", Bytes{4});
    write_bytes(from / kProgressAside / "2-20261201-101010" / "save.sav", Bytes{5});
    write_bytes(from / "profile-1-set-aside-20261201-101010.sav", Bytes{6});
    write_bytes(from / "profile-4-set-aside-20261201-101010" / "BASLUS-21050" / "x", Bytes{7});
    write_bytes(from / "profile-1-unsaved-20261201-101010.sav", Bytes{8});
    write_bytes(from / "profile-1-unreadable-20261201-101010.sav", Bytes{9});
    write_bytes(from / "game.lock", Bytes{10});
    write_bytes(to / "nemesis.txt", Bytes{44});
    CHECK(copy_saves(from, to, &err, &kept) == 8 && kept == 7);
    CHECK(read_bytes(to / "records" / "1" / "default.b3rec") == Bytes{1} && read_bytes(to / "records" / "names.txt") == Bytes{2});
    CHECK(read_bytes(to / "achievements" / "1-p1.json") == Bytes{3} && read_bytes(to / "nemesis.txt") == Bytes{44});
    CHECK(read_bytes(to / kProgressAside / "2-20261201-101010" / "save.sav") == Bytes{5});
    CHECK(read_bytes(to / "profile-1-set-aside-20261201-101010.sav") == Bytes{6} &&
          read_bytes(to / "profile-4-set-aside-20261201-101010" / "BASLUS-21050" / "x") == Bytes{7});
    CHECK(read_bytes(to / "profile-1-unsaved-20261201-101010.sav") == Bytes{8} && read_bytes(to / "profile-1-unreadable-20261201-101010.sav") == Bytes{9});
    CHECK(!fs::exists(to / "game.lock"));
}

// saves160 (L2): a file's records and achievements go aside with its save when another profile's save takes the file,
// and come back with it; a later save of the same profile keeps them
TEST(progress_goes_with_its_save) {
    Temp t("progress");
    std::string err;
    // a save of one named profile, its bytes varied by `seed` (a later save of it: another seed)
    auto named = [](const char* name, std::uint8_t seed, std::int64_t created) {
        CardSaveDirectory d = game_like_save(seed);
        d.created = card_timestamp_from_unix(created);
        Bytes b(kGameSaveBytes, 0);
        auto put = [&b](std::size_t o, std::uint32_t v) { for (int i = 0; i < 4; ++i) b[o + i] = static_cast<std::uint8_t>(v >> (8 * i)); };
        put(0, kGameSaveVersion);
        b[0x100] = seed;
        for (int i = 0; i < kProfilesPerSave; ++i) {
            const std::size_t at = kProfilesOffset + std::size_t(i) * kProfileBytes;
            for (int c = 0; name[c]; ++c) b[at + 8 + 2 * std::size_t(c)] = static_cast<std::uint8_t>(name[c]);
            std::memset(&b[at + 0x386], 0xFF, kRaceEvents + kCrashEvents);
            b[at + 0x49B] = i == 0 ? 0 : 1;
        }
        std::uint32_t sum = 0;
        for (std::size_t o = 0; o < kChecksumOffset; o += 4) sum += std::uint32_t{b[o]} | std::uint32_t{b[o + 1]} << 8 | std::uint32_t{b[o + 2]} << 16 | std::uint32_t{b[o + 3]} << 24;
        put(kChecksumOffset, sum);
        d.files[2].content = b;
        return d;
    };
    const CardSaveDirectory a = named("RACER", 1, 1173398683);
    CHECK(store_profile(t.root, 1, {a}, &err));
    const Bytes a_bytes = read_bytes(profile_file(t.root, 1));
    write_bytes(t.root / "records" / "1" / "default.b3rec", Bytes{1, 1});
    write_bytes(t.root / "achievements" / "1-p1.json", Bytes{2});
    write_bytes(t.root / "achievements" / "1-p2.json", Bytes{3});
    write_bytes(t.root / "achievements" / "2-p1.json", Bytes{4});   // (another file's: stays)
    {
        const std::string nem = "d 1 a1 3 RACER\nn 1 a1 0 RACER\nd 2 b2 1 OTHER\n";
        write_bytes(t.root / "nemesis.txt", Bytes(nem.begin(), nem.end()));
    }
    // a later save of the same profile (its directory made at the same moment, the same name): the progress stays
    const CardSaveDirectory a2 = named("RACER", 2, 1173398683);
    CHECK(same_profile({a}, {a2}));
    // a console's default date proves nothing, and another name is another profile
    CHECK(!same_profile({named("RACER", 1, 946684800)}, {named("RACER", 2, 946684800)}));
    CHECK(!same_profile({a}, {named("OTHER", 2, 1173398683)}));
    write_bytes(t.root / "later.psu", write_psu(a2));
    fs::path aside;
    CHECK(import_profile(t.root, 1, t.root / "later.psu", 1793762859, &err, nullptr, &aside) && aside.empty());
    CHECK(read_bytes(t.root / "records" / "1" / "default.b3rec") == (Bytes{1, 1}) && fs::exists(t.root / "achievements" / "1-p1.json"));
    // another profile's save (its directory made at another time): the progress goes aside, with a copy of its save
    const Bytes a2_bytes = read_bytes(profile_file(t.root, 1));
    const CardSaveDirectory b = named("SOMEONE", 5, 1273398683);
    CHECK(!same_profile({a}, {b}));
    write_bytes(t.root / "other.psu", write_psu(b));
    CHECK(import_profile(t.root, 1, t.root / "other.psu", 1793762900, &err, nullptr, &aside) && !aside.empty());
    std::printf("  aside: %s\n", aside.filename().string().c_str());
    CHECK(!fs::exists(t.root / "records" / "1") && !fs::exists(t.root / "achievements" / "1-p1.json") && !fs::exists(t.root / "achievements" / "1-p2.json"));
    CHECK(read_bytes(t.root / "achievements" / "2-p1.json") == Bytes{4});
    CHECK(read_bytes(aside / "records" / "default.b3rec") == (Bytes{1, 1}) && read_bytes(aside / "achievements" / "p2.json") == Bytes{3});
    CHECK(read_bytes(aside / "save.sav") == a2_bytes && aside.parent_path().filename() == kProgressAside);
    auto text_of = [](const fs::path& p) { const Bytes b = read_bytes(p); return std::string(b.begin(), b.end()); };
    CHECK(text_of(t.root / "nemesis.txt") == "d 2 b2 1 OTHER\n" && text_of(aside / "nemesis.txt") == "d 1 a1 3 RACER\nn 1 a1 0 RACER\n");
    // the new profile plays and makes its own records; then the old save (the .bak) is imported again: each has its own
    write_bytes(t.root / "records" / "1" / "default.b3rec", Bytes{9});
    CHECK(read_bytes(t.root / "profile-1.sav.bak") == a2_bytes);
    fs::copy_file(t.root / "profile-1.sav.bak", t.root / "restore.sav");
    fs::path aside2;
    CHECK(import_profile(t.root, 1, t.root / "restore.sav", 1793763000, &err, nullptr, &aside2) && !aside2.empty());
    CHECK(read_bytes(t.root / "records" / "1" / "default.b3rec") == (Bytes{1, 1}) && read_bytes(t.root / "achievements" / "1-p2.json") == Bytes{3});
    CHECK(!fs::exists(aside) && read_bytes(aside2 / "records" / "default.b3rec") == Bytes{9});
    CHECK(text_of(t.root / "nemesis.txt").find("d 1 a1 3 RACER\n") != std::string::npos);   // (the rivals came back too)
    // a file whose progress cannot be moved (a file where the aside folder goes): the import changes nothing
    const Bytes now = read_bytes(profile_file(t.root, 1));
    fs::remove_all(t.root / kProgressAside);
    write_bytes(t.root / kProgressAside, Bytes{1});
    CHECK(!import_profile(t.root, 1, t.root / "other.psu", 1793763100, &err) && err.find("progress") != std::string::npos);
    CHECK(read_bytes(profile_file(t.root, 1)) == now && read_bytes(t.root / "records" / "1" / "default.b3rec") == (Bytes{1, 1}));
    fs::remove(t.root / kProgressAside);
    // Set aside: the progress goes with the save (under the set-aside's stamp); the file starts fresh with none
    const fs::path to = set_aside_profile(t.root, 1, 1793763200, &err);
    CHECK(!to.empty() && !fs::exists(profile_file(t.root, 1)) && !fs::exists(t.root / "records" / "1"));
    bool found = false;
    for (const auto& e : fs::directory_iterator(t.root / kProgressAside))
        found = found || (e.path().filename().string().find("1-set-aside-") == 0 && read_bytes(e.path() / "save.sav") == read_bytes(to));
    CHECK(found);
    // and back with it when it is imported again
    CHECK(import_profile(t.root, 1, to, 1793763300, &err));
    CHECK(read_bytes(t.root / "records" / "1" / "default.b3rec") == (Bytes{1, 1}));
    // P4 (review): an older save of the same profile (another backup of it) brings its progress back too
    fs::path aside3;
    CHECK(import_profile(t.root, 1, t.root / "other.psu", 1793763400, &err, nullptr, &aside3) && !aside3.empty() && !fs::exists(t.root / "records" / "1"));
    write_bytes(t.root / "older.psu", write_psu(named("RACER", 7, 1173398683)));
    CHECK(import_profile(t.root, 1, t.root / "older.psu", 1793763500, &err));
    CHECK(read_bytes(t.root / "records" / "1" / "default.b3rec") == (Bytes{1, 1}) && !fs::exists(aside3));
    // nothing of a player's is dropped to keep the folder small; only an exact duplicate goes
    const AsideInfo before = aside_info(t.root);
    const fs::path d1 = aside_progress(t.root, 1, "20270101-000001", profile_file(t.root, 1), &err);
    CHECK(!d1.empty() && aside_info(t.root).folders == before.folders + 1);
    for (const auto& e : fs::recursive_directory_iterator(d1 / "records"))   // (the very same progress made again)
        if (e.is_regular_file()) write_bytes(t.root / "records" / "1" / fs::relative(e.path(), d1 / "records"), read_bytes(e.path()));
    for (const auto& e : fs::directory_iterator(d1 / "achievements")) write_bytes(t.root / "achievements" / ("1-" + e.path().filename().string()), read_bytes(e.path()));
    {
        Bytes n = fs::exists(t.root / "nemesis.txt") ? read_bytes(t.root / "nemesis.txt") : Bytes{};
        const Bytes m = fs::exists(d1 / "nemesis.txt") ? read_bytes(d1 / "nemesis.txt") : Bytes{};
        n.insert(n.end(), m.begin(), m.end());
        write_bytes(t.root / "nemesis.txt", n);
    }
    const fs::path d2 = aside_progress(t.root, 1, "20270101-000002", profile_file(t.root, 1), &err);
    CHECK(!d2.empty() && !fs::exists(d1) && aside_info(t.root).folders == before.folders + 1);   // (the duplicate gone, one kept)
    std::printf("  aside kept: %zu folders, %llu bytes\n", aside_info(t.root).folders, static_cast<unsigned long long>(aside_info(t.root).bytes));
    CHECK(remove_aside(t.root, &err) && aside_info(t.root).folders == 0);
}

// R5: a damaged profile-N.sav is judged by the newest intact backup of its slot made since its profile came into the
// slot (newer than the backup equal to profile-N.sav.bak, and than the slot's newest set-aside); never by an older one,
// which is the profile that was in the slot before
namespace {
CardSaveDirectory named_profile(const char* name, std::uint8_t seed, std::int64_t created) {
    CardSaveDirectory d = game_like_save(seed);
    d.created = card_timestamp_from_unix(created);
    Bytes b(kGameSaveBytes, 0);
    auto put = [&b](std::size_t o, std::uint32_t v) { for (int i = 0; i < 4; ++i) b[o + i] = static_cast<std::uint8_t>(v >> (8 * i)); };
    put(0, kGameSaveVersion);
    b[0x100] = seed;
    for (int i = 0; i < kProfilesPerSave; ++i) {
        const std::size_t at = kProfilesOffset + std::size_t(i) * kProfileBytes;
        for (int c = 0; name[c]; ++c) b[at + 8 + 2 * std::size_t(c)] = static_cast<std::uint8_t>(name[c]);
        std::memset(&b[at + 0x386], 0xFF, kRaceEvents + kCrashEvents);
        b[at + 0x49B] = i == 0 ? 0 : 1;
    }
    std::uint32_t sum = 0;
    for (std::size_t o = 0; o < kChecksumOffset; o += 4) sum += std::uint32_t{b[o]} | std::uint32_t{b[o + 1]} << 8 | std::uint32_t{b[o + 2]} << 16 | std::uint32_t{b[o + 3]} << 24;
    put(kChecksumOffset, sum);
    d.files[2].content = b;
    return d;
}
void damage(const fs::path& p) {   // (a byte flipped: the .sav's own check fails, it does not read)
    Bytes bad = read_bytes(p);
    bad[bad.size() / 2] ^= 0xFF;
    write_bytes(p, bad);
}
bool some_aside_holds(const fs::path& root, const Bytes& save, const Bytes& records) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(root / kProgressAside, ec))
        if (read_bytes(e.path() / "save.sav") == save && read_bytes(e.path() / "records" / "default.b3rec") == records) return true;
    return false;
}
}  // namespace

// a damaged file with a backup of its own profile: a later save of that profile imported over it keeps the progress
TEST(damaged_save_progress_comes_back) {
    Temp t("damagedprogress");
    std::string err;
    CHECK(store_profile(t.root, 1, {named_profile("RACER", 1, 1173398683)}, &err));
    const fs::path good = backup_profile(t.root, 1, 1793762000);
    CHECK(!good.empty());
    write_bytes(t.root / "records" / "1" / "default.b3rec", Bytes{1, 1});
    write_bytes(t.root / "achievements" / "1-p1.json", Bytes{2});
    damage(profile_file(t.root, 1));
    CHECK(!read_sav_file(profile_file(t.root, 1)));
    write_bytes(t.root / "later.psu", write_psu(named_profile("RACER", 2, 1173398683)));
    fs::path aside;
    CHECK(import_profile(t.root, 1, t.root / "later.psu", 1793762859, &err, nullptr, &aside) && aside.empty());
    CHECK(read_bytes(t.root / "records" / "1" / "default.b3rec") == (Bytes{1, 1}) && fs::exists(t.root / "achievements" / "1-p1.json"));
}

// review's order: A in the slot, B imported over it, B damaged before it has a backup of its own, then A imported
// again: A's own progress comes back, and B's is kept aside under B's (damaged) file -- never taken as A's
TEST(damaged_save_is_not_judged_as_the_profile_before_it) {
    Temp t("damagedorder");
    std::string err;
    const CardSaveDirectory a = named_profile("ALPHA", 1, 1173398683), b = named_profile("BRAVO", 5, 1273398683);
    CHECK(store_profile(t.root, 1, {a}, &err));
    write_bytes(t.root / "records" / "1" / "default.b3rec", Bytes{0xA});
    write_bytes(t.root / "a.psu", write_psu(a));
    write_bytes(t.root / "b.psu", write_psu(b));
    fs::path aside;
    CHECK(import_profile(t.root, 1, t.root / "b.psu", 1793762000, &err, nullptr, &aside) && !aside.empty());   // A's progress aside
    write_bytes(t.root / "records" / "1" / "default.b3rec", Bytes{0xB});   // B plays
    damage(profile_file(t.root, 1));
    const Bytes damaged_b = read_bytes(profile_file(t.root, 1));
    CHECK(import_profile(t.root, 1, t.root / "a.psu", 1793762100, &err, nullptr, &aside) && !aside.empty());
    CHECK(read_bytes(t.root / "records" / "1" / "default.b3rec") == Bytes{0xA});   // A's own records back
    CHECK(some_aside_holds(t.root, damaged_b, Bytes{0xB}));                     // B's kept aside with B's file
}

// B with one backup of its own (a game save since its import), then damaged: B imported again keeps B's progress
TEST(damaged_save_judged_by_its_own_backup_after_an_import) {
    Temp t("damagedownbackup");
    std::string err;
    const CardSaveDirectory a = named_profile("ALPHA", 1, 1173398683), b = named_profile("BRAVO", 5, 1273398683);
    CHECK(store_profile(t.root, 1, {a}, &err));
    write_bytes(t.root / "b.psu", write_psu(b));
    CHECK(import_profile(t.root, 1, t.root / "b.psu", 1793762000, &err));
    CHECK(store_profile(t.root, 1, {named_profile("BRAVO", 6, 1273398683)}, &err));   // the game saves B: B's first own backup
    write_bytes(t.root / "records" / "1" / "default.b3rec", Bytes{0xB});
    damage(profile_file(t.root, 1));
    fs::path aside;
    CHECK(import_profile(t.root, 1, t.root / "b.psu", 1793762200, &err, nullptr, &aside) && aside.empty());
    CHECK(read_bytes(t.root / "records" / "1" / "default.b3rec") == Bytes{0xB});
}

// set aside and a fresh start: the fresh profile, damaged before its own backup, is not judged as the set-aside one
// (older backups); with a backup of its own it is, and its progress comes back with that backup
TEST(damaged_save_after_a_set_aside) {
    Temp t("damagedsetaside");
    std::string err;
    const CardSaveDirectory a = named_profile("ALPHA", 1, 1173398683), c = named_profile("CHARLIE", 7, 1373398683);
    CHECK(store_profile(t.root, 1, {a}, &err));
    CHECK(!backup_profile(t.root, 1, 1793762000).empty());   // A's own backup, before the set-aside
    write_bytes(t.root / "records" / "1" / "default.b3rec", Bytes{0xA});
    write_bytes(t.root / "a.psu", write_psu(a));
    CHECK(!set_aside_profile(t.root, 1, 1793762100, &err).empty());   // A's progress aside with A
    CHECK(store_profile(t.root, 1, {c}, &err));                        // the fresh start: C
    write_bytes(t.root / "records" / "1" / "default.b3rec", Bytes{0xC});
    damage(profile_file(t.root, 1));
    const Bytes damaged_c = read_bytes(profile_file(t.root, 1));
    fs::path aside;
    CHECK(import_profile(t.root, 1, t.root / "a.psu", 1793762200, &err, nullptr, &aside) && !aside.empty());
    CHECK(read_bytes(t.root / "records" / "1" / "default.b3rec") == Bytes{0xA});   // A's back, C's not taken as A's
    CHECK(some_aside_holds(t.root, damaged_c, Bytes{0xC}));
    // C again, now with a backup of its own (a game save after the set-aside): damaged, then C imported: C's progress stays
    write_bytes(t.root / "c.psu", write_psu(c));
    CHECK(import_profile(t.root, 1, t.root / "c.psu", 1793762300, &err));   // (A's progress aside again)
    CHECK(store_profile(t.root, 1, {named_profile("CHARLIE", 8, 1373398683)}, &err));   // C's first own backup
    write_bytes(t.root / "records" / "1" / "default.b3rec", Bytes{0xC});
    damage(profile_file(t.root, 1));
    CHECK(import_profile(t.root, 1, t.root / "c.psu", 1793762400, &err, nullptr, &aside) && aside.empty());
    CHECK(read_bytes(t.root / "records" / "1" / "default.b3rec") == Bytes{0xC});
}

// saves160 (review P1 P3 P5): every step of putting progress aside, bringing it back and copying a save folder fails in
// turn (and the undo too, and a "crash" between the steps): nothing is lost, and a second try finishes the job
TEST(progress_steps_fail_nothing_lost) {
    Temp t("progressfail");
    std::string err;
    auto named = [](const char* name, std::uint8_t seed, std::int64_t created) {
        CardSaveDirectory d = game_like_save(seed);
        d.created = card_timestamp_from_unix(created);
        Bytes b(kGameSaveBytes, 0);
        auto put = [&b](std::size_t o, std::uint32_t v) { for (int i = 0; i < 4; ++i) b[o + i] = static_cast<std::uint8_t>(v >> (8 * i)); };
        put(0, kGameSaveVersion);
        b[0x100] = seed;
        for (int i = 0; i < kProfilesPerSave; ++i) {
            const std::size_t at = kProfilesOffset + std::size_t(i) * kProfileBytes;
            for (int c = 0; name[c]; ++c) b[at + 8 + 2 * std::size_t(c)] = static_cast<std::uint8_t>(name[c]);
            std::memset(&b[at + 0x386], 0xFF, kRaceEvents + kCrashEvents);
            b[at + 0x49B] = i == 0 ? 0 : 1;
        }
        std::uint32_t sum = 0;
        for (std::size_t o = 0; o < kChecksumOffset; o += 4) sum += std::uint32_t{b[o]} | std::uint32_t{b[o + 1]} << 8 | std::uint32_t{b[o + 2]} << 16 | std::uint32_t{b[o + 3]} << 24;
        put(kChecksumOffset, sum);
        d.files[2].content = b;
        return d;
    };
    auto text = [](const std::string& x) { return Bytes(x.begin(), x.end()); };
    // the file's progress, as a fingerprint of every piece
    auto progress = [&]() {
        std::string f;
        for (const char* p : {"records/1/a.b3rec", "records/1/sub/b.b3rec", "achievements/1-p1.json", "achievements/1-p2.json"}) {
            const Bytes b = read_bytes(t.root / p);
            f += std::string(p) + "=" + std::string(b.begin(), b.end()) + ";";
        }
        const Bytes nb = read_bytes(t.root / "nemesis.txt");   // (its lines in any order)
        std::istringstream in(std::string(nb.begin(), nb.end()));
        std::vector<std::string> lines;
        for (std::string l; std::getline(in, l);) lines.push_back(l);
        std::sort(lines.begin(), lines.end());
        for (const std::string& l : lines) f += "nemesis:" + l + ";";
        return f;
    };
    auto make_progress = [&] {
        write_bytes(t.root / "records" / "1" / "a.b3rec", text("A"));
        write_bytes(t.root / "records" / "1" / "sub" / "b.b3rec", text("B"));
        write_bytes(t.root / "achievements" / "1-p1.json", text("P1"));
        write_bytes(t.root / "achievements" / "1-p2.json", text("P2"));
        write_bytes(t.root / "nemesis.txt", text("d 1 a1 3 RACER\nd 2 b2 1 OTHER\n"));
    };
    CHECK(store_profile(t.root, 1, {named("RACER", 1, 1173398683)}, &err));
    const Bytes a_save = read_bytes(profile_file(t.root, 1));
    make_progress();
    const std::string full = progress();
    write_bytes(t.root / "other.psu", write_psu(named("SOMEONE", 5, 1273398683)));
    std::size_t aside_dirs = 0;
    auto count_aside = [&] { std::size_t n = 0; std::error_code ec; for (fs::directory_iterator it(t.root / kProgressAside, ec), e; !ec && it != e; it.increment(ec)) ++n; return n; };
    // each step of the move fails: the import is refused, the file keeps its save and every piece, no folder left
    for (const char* step : {"aside.mkdir", "aside.copy", "aside.records", "aside.achievement", "aside.nemesis", "aside.nemesis.replace"}) {
        set_save_fault([step](const std::string& s) { return s == step; });
        CHECK(!import_profile(t.root, 1, t.root / "other.psu", 1793762900, &err));
        set_save_fault(nullptr);
        const bool ok = read_bytes(profile_file(t.root, 1)) == a_save && progress() == full && count_aside() == aside_dirs;
        if (!ok) std::printf("  step %s: %s\n", step, err.c_str());
        CHECK(ok);
    }
    // a step fails and so does its undo (P1): the import is refused, the folder stays (named), nothing is deleted; the next
    // look at the file (P3: the launcher's refresh, the game's start) brings every piece back
    set_save_fault([](const std::string& s) { return s == "aside.nemesis" || s == "undo.rename"; });
    CHECK(!import_profile(t.root, 1, t.root / "other.psu", 1793762901, &err) && err.find("kept in") != std::string::npos);
    set_save_fault(nullptr);
    std::printf("  undo failed: %s\n", err.c_str());
    CHECK(count_aside() == 1 && read_bytes(profile_file(t.root, 1)) == a_save && progress() != full);
    std::string note;
    CHECK(!recover_progress(t.root, 1, &note).empty() && progress() == full && count_aside() == 0);
    // a "crash" between the move and the save's write (P3): the progress aside, the old save still in the file
    CHECK(!aside_progress(t.root, 1, "20270101-000000", profile_file(t.root, 1), &err).empty() && progress() != full);
    {
        const fs::path r = recover_progress(t.root, 1, &note);
        if (!(!r.empty() && progress() == full && count_aside() == 0))
            std::printf("  crash case: back from '%s' (%s), %zu left, progress %s\n", r.string().c_str(), note.c_str(), count_aside(), progress().c_str());
        CHECK(!r.empty() && progress() == full && count_aside() == 0);
    }
    // the import, then its bringing back fails at each step (the old save imported again): the save comes, the pieces
    // that did not move stay in the folder; a second look finishes it
    CHECK(import_profile(t.root, 1, t.root / "other.psu", 1793762902, &err) && count_aside() == 1);
    for (const char* step : {"restore.records", "restore.achievement", "restore.nemesis"}) {
        fs::copy_file(t.root / "profile-1.sav.bak", t.root / "back.sav", fs::copy_options::overwrite_existing);
        set_save_fault([step](const std::string& s) { return s == step; });
        CHECK(import_profile(t.root, 1, t.root / "back.sav", 1793762903, &err));
        set_save_fault(nullptr);
        CHECK(read_bytes(profile_file(t.root, 1)) == a_save && progress() != full);   // (partly back)
        {
            const fs::path r = recover_progress(t.root, 1, &note);
            if (!(!r.empty() && progress() == full)) std::printf("  %s: back from '%s' (%s), progress %s\n", step, r.string().c_str(), note.c_str(), progress().c_str());
            CHECK(!r.empty() && progress() == full);    // (and finished)
        }
        // the other profile again, for the next step
        CHECK(import_profile(t.root, 1, t.root / "other.psu", 1793762904, &err));
    }
    // P5: a copy of the save folder cut short is finished by the next one (the files it made: copied, not "kept")
    const fs::path to = t.root.parent_path() / (t.root.filename().string() + "_to");
    fs::remove_all(to);
    int n = 0;
    set_save_fault([&n](const std::string& s) { return s == "copy.file" && ++n == 4; });
    CHECK(copy_saves(t.root, to, &err) == -1);
    set_save_fault(nullptr);
    int kept = -1;
    const int got = copy_saves(t.root, to, &err, &kept);
    std::printf("  copy finished: %d copied, %d kept\n", got, kept);
    CHECK(got > 3 && kept == 0 && !fs::exists(to / ".b3-copy-unfinished"));
    CHECK(read_bytes(to / "nemesis.txt") == read_bytes(t.root / "nemesis.txt") && read_bytes(profile_file(to, 1)) == read_bytes(profile_file(t.root, 1)));
    for (const auto& e : fs::recursive_directory_iterator(to)) CHECK(e.path().filename().string().find(".tmp") == std::string::npos);
    fs::remove_all(to);
}

Bytes text_bytes(const std::string& x) { return Bytes(x.begin(), x.end()); }

// saves160 (review T1-T5): recovery takes only its own file's folders by the save's bytes; launcher.ini that does not read
// is said, never "none chosen"; a file that does not read never compares equal; a failed copy is not listed; the
// unfinished save goes with a new save folder
TEST(review_t1_to_t5) {
    Temp t("t1t5");
    std::string err;
    auto named = [](const char* name, std::uint8_t seed, std::int64_t created) {
        CardSaveDirectory d = game_like_save(seed);
        d.created = card_timestamp_from_unix(created);
        Bytes b(kGameSaveBytes, 0);
        auto put = [&b](std::size_t o, std::uint32_t v) { for (int i = 0; i < 4; ++i) b[o + i] = static_cast<std::uint8_t>(v >> (8 * i)); };
        put(0, kGameSaveVersion);
        b[0x100] = seed;
        for (int i = 0; i < kProfilesPerSave; ++i) {
            const std::size_t at = kProfilesOffset + std::size_t(i) * kProfileBytes;
            for (int c = 0; name[c]; ++c) b[at + 8 + 2 * std::size_t(c)] = static_cast<std::uint8_t>(name[c]);
            std::memset(&b[at + 0x386], 0xFF, kRaceEvents + kCrashEvents);
            b[at + 0x49B] = i == 0 ? 0 : 1;
        }
        std::uint32_t sum = 0;
        for (std::size_t o = 0; o < kChecksumOffset; o += 4) sum += std::uint32_t{b[o]} | std::uint32_t{b[o + 1]} << 8 | std::uint32_t{b[o + 2]} << 16 | std::uint32_t{b[o + 3]} << 24;
        put(kChecksumOffset, sum);
        d.files[2].content = b;
        return d;
    };
    // T1: the same profile in files 1 and 2; file 1 set aside: file 2 never takes file 1's records by recovery
    CHECK(store_profile(t.root, 1, {named("RACER", 1, 1173398683)}, &err) && store_profile(t.root, 2, {named("RACER", 2, 1173398683)}, &err));
    write_bytes(t.root / "records" / "1" / "a.b3rec", Bytes{1});
    CHECK(!set_aside_profile(t.root, 1, 1793762859, &err).empty() && !fs::exists(t.root / "records" / "1"));
    CHECK(recover_progress(t.root, 2).empty() && !fs::exists(t.root / "records" / "2"));
    // (an explicit import of that profile into file 2 still brings it: same_profile is for imports)
    // recovery of file 1 by the exact save: a move of its own cut short
    fs::remove_all(t.root / kProgressAside);
    CHECK(store_profile(t.root, 1, {named("RACER", 1, 1173398683)}, &err));
    write_bytes(t.root / "records" / "1" / "a.b3rec", Bytes{1});
    CHECK(!aside_progress(t.root, 1, "20270101-000000", profile_file(t.root, 1), &err).empty());
    CHECK(recover_progress(t.root, 2).empty() && !recover_progress(t.root, 1).empty() && read_bytes(t.root / "records" / "1" / "a.b3rec") == Bytes{1});
    if (::geteuid() != 0) {
        // T3: a piece the file has that does not read, against the aside copy: "differs" (the copy kept, said)
        const fs::path d = aside_progress(t.root, 1, "20270101-000001", profile_file(t.root, 1), &err);
        CHECK(!d.empty());
        write_bytes(t.root / "records" / "1" / "a.b3rec", Bytes{1});
        fs::permissions(t.root / "records" / "1" / "a.b3rec", fs::perms::none);
        std::string note;
        CHECK(!recover_progress(t.root, 1, &note).empty() && fs::exists(d / "records" / "a.b3rec") && !note.empty());
        fs::permissions(t.root / "records" / "1" / "a.b3rec", fs::perms::owner_read | fs::perms::owner_write);
        CHECK(!recover_progress(t.root, 1, &note).empty() && !fs::exists(d));   // (readable again: the same: done)
        // ... and an aside save that does not read matches nothing
        const fs::path d2 = aside_progress(t.root, 1, "20270101-000002", profile_file(t.root, 1), &err);
        fs::permissions(d2 / "save.sav", fs::perms::none);
        CHECK(recover_progress(t.root, 1, &note).empty() && fs::exists(d2 / "records" / "a.b3rec"));
        fs::permissions(d2 / "save.sav", fs::perms::owner_read | fs::perms::owner_write);
        CHECK(!recover_progress(t.root, 1).empty() && !fs::exists(d2));
        // T2: launcher.ini there but not read: said (after its tries), never "none chosen"
        write_bytes(t.root / "launcher.ini", text_bytes("saves_dir = /cloud/B3\n"));
        bool unread = false;
        CHECK(chosen_saves_root(t.root, &unread) == path_from_utf8("/cloud/B3") && !unread);
        fs::permissions(t.root / "launcher.ini", fs::perms::none);
        CHECK(chosen_saves_root(t.root, &unread).empty() && unread);
        fs::permissions(t.root / "launcher.ini", fs::perms::owner_read | fs::perms::owner_write);
        fs::remove(t.root / "launcher.ini");
        CHECK(chosen_saves_root(t.root, &unread).empty() && !unread);
    }
    // T4: a copy that fails is not listed as this copy's: the next call copies it, the rest counted as copied
    // T5: profile-N.sav.unfinished goes too
    write_bytes(t.root / "profile-1.sav.unfinished", Bytes{7, 7});
    const fs::path to = t.root.parent_path() / (t.root.filename().string() + "_to");
    fs::remove_all(to);
    int n = 0;
    std::string failed;
    set_save_fault([&n](const std::string& s) { return s == "copy.file" && ++n == 2; });
    CHECK(copy_saves(t.root, to, &err) == -1);
    set_save_fault(nullptr);
    const Bytes marker = read_bytes(to / ".b3-copy-unfinished");
    const std::string listed(marker.begin(), marker.end());
    std::size_t lines = 0;
    for (char c : listed) lines += c == '\n';
    std::printf("  marker after the failed copy: %zu name(s)\n", lines);
    CHECK(lines == 1);   // (the first file only: the second failed)
    int kept = -1;
    CHECK(copy_saves(t.root, to, &err, &kept) > 1 && kept == 0 && read_bytes(to / "profile-1.sav.unfinished") == (Bytes{7, 7}));
    fs::remove_all(to);
}

// 1.1: PCSX2's memory card folders (pcsx2_cards.h) per system, only those there
TEST(pcsx2_card_folders_found) {
    Temp t("pcsx2");
    Pcsx2Homes h;
    h.home = t.root / "home";
    h.documents = t.root / "docs";
    h.program_files = {t.root / "pf", t.root / "pf86"};
    // every place named, most likely first
    auto all = pcsx2_card_folders(h, false, Pcsx2Os::kLinux);
    CHECK(all.size() == 2 && all[0].path == h.home / ".config" / "PCSX2" / "memcards" &&
          all[1].path == h.home / ".var" / "app" / "net.pcsx2.PCSX2" / "config" / "PCSX2" / "memcards" &&
          all[1].label == "PCSX2 memory cards (Flatpak)");
    h.xdg_config = t.root / "xdg";
    all = pcsx2_card_folders(h, false, Pcsx2Os::kLinux);
    CHECK(all.size() == 3 && all[0].path == t.root / "xdg" / "PCSX2" / "memcards");
    all = pcsx2_card_folders(h, false, Pcsx2Os::kWindows);
    CHECK(all.size() == 3 && all[0].path == h.documents / "PCSX2" / "memcards" && all[1].path == t.root / "pf" / "PCSX2" / "memcards" &&
          all[1].label == "PCSX2 memory cards (installed)");
    all = pcsx2_card_folders(h, false, Pcsx2Os::kMac);
    CHECK(all.size() == 1 && all[0].path == h.home / "Library" / "Application Support" / "PCSX2" / "memcards");
    // only the folders that exist (none yet); then the Flatpak's, with its first card
    CHECK(pcsx2_card_folders(h, true, Pcsx2Os::kLinux).empty());
    const fs::path flat = h.home / ".var" / "app" / "net.pcsx2.PCSX2" / "config" / "PCSX2" / "memcards";
    fs::create_directories(flat);
    auto found = pcsx2_card_folders(h, true, Pcsx2Os::kLinux);
    CHECK(found.size() == 1 && found[0].path == flat);
    CHECK(pcsx2_first_card(flat).empty());
    write_bytes(flat / "Mcd001.ps2", Bytes{0});
    CHECK(pcsx2_first_card(flat) == flat / "Mcd001.ps2");
    fs::create_directories(h.documents / "PCSX2" / "memcards");
    found = pcsx2_card_folders(h, true, Pcsx2Os::kWindows);
    CHECK(found.size() == 1 && found[0].path == h.documents / "PCSX2" / "memcards");
}

// ---- saveflow (2026-11-20) ----
namespace {
// the game's writes of `written` (a card image) to the card, 16 pages at a time where it differs
void game_writes(ProfileCard& card, const Bytes& written) {
    for (std::uint32_t pg = 0; pg < kPageCount; pg += 16)
        if (std::memcmp(&written[std::size_t{pg} * 512], &card.device().image()[std::size_t{pg} * 512], 16 * 512) != 0)
            card.device().write_pages(pg, &written[std::size_t{pg} * 512], 16 * 512);
}
Bytes& game_file(CardSaveDirectory& d) { return d.files[2].content; }   // BASLUS-21050 in game_like_save's
std::vector<std::string> names_in(const fs::path& root, const std::string& prefix) {
    std::vector<std::string> v;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(root, ec))
        if (e.path().filename().string().rfind(prefix, 0) == 0) v.push_back(e.path().filename().string());
    std::sort(v.begin(), v.end());
    return v;
}
void write_lock(const fs::path& root, const FolderLock& l) {
    std::ofstream(root / "game.lock", std::ios::binary) << "pid=" << l.pid << "\nhost=" << l.host << "\nboot=" << l.boot
                                                         << "\nstart=" << l.start << "\nslot=" << l.slot << "\nsince=" << l.since << "\n";
}
}  // namespace

TEST(game_save_intact_synthetic) {
    // the game's own load check [C func_00421700]: version 0x10, the checksum; a size the game never writes
    std::string why;
    const CardSaveDirectory good = game_like_save(3);
    CHECK(game_save_intact({good}, &why));
    CardSaveDirectory bad = good;
    game_file(bad)[0x1234] ^= 0x01;   // one bit in the data: the sum does not match
    CHECK(!game_save_intact({bad}, &why) && why.find("checksum") != std::string::npos);
    bad = good;
    game_file(bad)[0xF148] ^= 0x80;   // the stored sum itself
    CHECK(!game_save_intact({bad}, &why) && why.find("checksum") != std::string::npos);
    bad = good;
    game_file(bad)[0] = 0x11;
    CHECK(!game_save_intact({bad}, &why) && why.find("version") != std::string::npos);
    bad = good;
    game_file(bad).resize(61000);
    CHECK(!game_save_intact({bad}, &why) && why.find("bytes") != std::string::npos);
    CHECK(!game_save_intact({other_save()}, &why));
    // the bytes past the checksum are not in it (the game does not sum them)
    CardSaveDirectory tail = good;
    game_file(tail)[0xF14C] ^= 0xFF;
    CHECK(game_save_intact({tail}, &why));
}

// saveconv: a SharkPort / X-Port export (.xps / .sps) as the format lays it out, made here (synthetic bytes)
Bytes xps_of(const CardSaveDirectory& d) {
    Bytes b;
    auto u32 = [&b](std::uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
    auto str = [&](const std::string& s) { u32(std::uint32_t(s.size())); b.insert(b.end(), s.begin(), s.end()); };
    str("SharkPortSave");
    u32(0);
    str("Burnout 3");
    str("Save 01/01/2005");
    str("");
    u32(0);   // (the size of the rest: not read)
    auto entry = [&](const std::string& name, std::uint32_t size, std::uint16_t mode, const CardTimestamp& c, const CardTimestamp& m) {
        Bytes e(0xFA, 0);
        e[0] = 0xFA;
        std::memcpy(e.data() + 2, name.data(), name.size());
        for (int i = 0; i < 4; ++i) e[66 + i] = static_cast<std::uint8_t>(size >> (8 * i));
        e[78] = static_cast<std::uint8_t>(mode >> 8);
        e[79] = static_cast<std::uint8_t>(mode);
        const std::uint8_t tc[8] = {0, c.second, c.minute, c.hour, c.day, c.month, std::uint8_t(c.year), std::uint8_t(c.year >> 8)};
        const std::uint8_t tm[8] = {0, m.second, m.minute, m.hour, m.day, m.month, std::uint8_t(m.year), std::uint8_t(m.year >> 8)};
        std::memcpy(e.data() + 82, tc, 8);
        std::memcpy(e.data() + 90, tm, 8);
        b.insert(b.end(), e.begin(), e.end());
    };
    entry(d.name, std::uint32_t(d.files.size() + 2), 0x8427, d.created, d.modified);
    for (const CardFile& f : d.files) {
        entry(f.name, std::uint32_t(f.content.size()), 0x8497, f.created, f.modified);
        b.insert(b.end(), f.content.begin(), f.content.end());
    }
    return b;
}

TEST(other_releases_saves) {
    // saveconv: a European / Japanese release's save (the same 61,772-byte save under its serial) is this game's save:
    // the folder and its main file renamed, every byte as it was; the release said
    std::string err, release;
    for (const char* serial : {"BESLES-52584", "BESLES-52585", "BISLPM-65719", "BKSLKA-25206"}) {
        CardSaveDirectory eu = game_like_save(7);
        eu.name = serial;
        for (CardFile& f : eu.files)
            if (f.name == kGameSaveDirectory) f.name = serial;
        const auto game = game_save({other_save(), eu}, &err, &release);
        CHECK(game && game->size() == 1 && (*game)[0].name == kGameSaveDirectory && release == serial);
        CHECK(game && game_save_intact(*game, &err));
        CHECK(game && (*game)[0].files.size() == 3 && (*game)[0].files[2].name == kGameSaveDirectory &&
              (*game)[0].files[2].content == eu.files[2].content && (*game)[0].files[0].name == "icon.sys");
        CHECK(game_release(serial) && std::string(game_release(serial)->what).find(serial[1] == 'I' ? "Japanese" : serial[1] == 'K' ? "Korean" : "European") != std::string::npos);
    }
    // the US save first when a card holds both
    CardSaveDirectory eu = game_like_save(9);
    eu.name = "BESLES-52585";
    const auto both = game_save({eu, game_like_save(3)}, &err, &release);
    CHECK(both && release == kGameSaveDirectory && (*both)[0].files[2].content == game_like_save(3).files[2].content);
    CHECK(!game_release("BESLES-00000") && !game_save({other_save()}, &err));
}

TEST(xps_reads) {
    // saveconv: .xps / .sps (SharkPort, X-Port): read as a .psu is, by read_any whatever the name
    Temp t("xps");
    CardSaveDirectory eu = game_like_save(5);
    eu.name = "BESLES-52585";
    for (CardFile& f : eu.files)
        if (f.name == kGameSaveDirectory) f.name = "BESLES-52585";
    const Bytes x = xps_of(eu);
    std::string err;
    const auto d = read_xps(x, &err);
    CHECK(d && *d == eu);
    write_bytes(t.root / "save.sps", x);
    const auto all = read_any(t.root / "save.sps", &err);
    CHECK(all && all->size() == 1 && (*all)[0] == eu);
    std::string release;
    const auto imported = import_game_save(t.root / "save.sps", 1793762859, &err, &release);
    CHECK(imported && release == "BESLES-52585" && (*imported)[0].name == kGameSaveDirectory && game_save_intact(*imported, &err));
    // cut short / not one
    Bytes cut = x;
    cut.resize(x.size() - 100);
    CHECK(!read_xps(cut, &err) && err.find("truncated") != std::string::npos);
    CHECK(!read_xps(Bytes(64, 0), &err));
    // a damaged European save is refused as a US one is
    CardSaveDirectory bad = eu;
    bad.files[2].content[0x2000] ^= 1;
    write_bytes(t.root / "bad.xps", xps_of(bad));
    Temp s("xps_slot");
    CHECK(!import_profile(s.root, 1, t.root / "bad.xps", 1793762859, &err) && err.find("damaged") != std::string::npos);
}

// xboxsave: a synthetic Xbox profile file (save_formats.h): version, record-table bytes and options from `seed`, one
// profile named `name` with save stamp `stamp`, the checksum, padding and a made-up signature
Bytes xbox_profile(std::uint8_t seed, const char* name, std::uint32_t stamp, std::size_t size = kXboxProfileBytes) {
    Bytes b(size, 0);
    b[0] = 0x10;
    for (std::size_t o = 4; o < 0xE374; o += 7) b[o] = static_cast<std::uint8_t>(seed + o);
    for (int i = 0; i < 4; ++i) b[0xE374 + i] = static_cast<std::uint8_t>(stamp >> (8 * i));
    for (std::size_t i = 0; name[i] && i < 8; ++i) b[0xE37C + 2 * i] = static_cast<std::uint8_t>(name[i]);
    for (std::size_t o = 0xE3C0; o < 0xE810; o += 5) b[o] = static_cast<std::uint8_t>(seed * 3 + o);
    b[0xE374 + 0x49B] = 0;   // in use
    std::uint32_t sum = 0;
    for (std::size_t o = 0; o < 0xE810; o += 4) sum += std::uint32_t(b[o]) | std::uint32_t(b[o + 1]) << 8 | std::uint32_t(b[o + 2]) << 16 | std::uint32_t(b[o + 3]) << 24;
    for (int i = 0; i < 4; ++i) b[0xE810 + i] = static_cast<std::uint8_t>(sum >> (8 * i));
    for (std::size_t o = 0xE9EC; o < size; ++o) b[o] = static_cast<std::uint8_t>(o * 37);
    return b;
}

// the converted save's bytes (read_any's one directory, its one file)
const Bytes* converted(const std::optional<Directories>& d) {
    if (!d || d->size() != 1 || (*d)[0].name != kXboxRelease || (*d)[0].files.size() != 1) return nullptr;
    return &(*d)[0].files[0].content;
}

bool profile_is(const Bytes& game, int slot, const Bytes& xbox) {
    return std::equal(xbox.begin() + 0xE374, xbox.begin() + 0xE810, game.begin() + 0xE374 + slot * 0x49C);
}

TEST(xbox_profile_files) {
    // xboxsave: the Xbox game's profile file (and the PC versions' Profile_N, the same file): read by content, converted
    // to the game's save (records and options of the newest, the profiles in Profile N order, empty slots, the checksum)
    Temp t("xbox");
    std::string err, release;
    const Bytes a = xbox_profile(1, "ALPHA", 1000), b = xbox_profile(2, "BRAVO", 3000), c = xbox_profile(3, "CHARLIE", 2000);
    CHECK(is_xbox_profile(a.data(), a.size()));
    CHECK(is_xbox_profile(a.data(), 0xE814));                       // cut after its checksum
    CHECK(!is_xbox_profile(a.data(), 0xE813));
    Bytes bad = a;
    bad[0x3000] ^= 1;
    CHECK(!is_xbox_profile(bad.data(), bad.size()));                 // the sum does not match
    Bytes v = a;
    v[0] = 0x11;
    CHECK(!is_xbox_profile(v.data(), v.size()));                     // another version
    // one file, any name
    write_bytes(t.root / "single" / "Profile_1", a);
    const auto one = read_any(t.root / "single" / "Profile_1", &err);
    const Bytes* g = converted(one);
    std::optional<Directories> keep;   // what g points into, kept alive
    CHECK(g && g->size() == 61772);
    CHECK(g && std::equal(a.begin(), a.begin() + 0xE374, g->begin()) && profile_is(*g, 0, a));
    // the empty slots as the game's profile reset leaves one
    for (int s = 1; g && s < 3; ++s) {
        const std::uint8_t* p = g->data() + 0xE374 + s * 0x49C;
        CHECK(p[0x8] == 'B' && p[0xA] == 'U' && p[0x14] == 'T' && p[0x16] == 0 && p[0x1A] == 'G' && p[0x1C] == '1' && p[0x2C] == 'G' && p[0x2E] == '2');
        CHECK(p[0x380] == 0xFF && p[0x383] == 0xFF && p[0x384] == 0 && p[0x386] == 0xFF && p[0x386 + 172] == 0xFF && p[0x386 + 173] == 0);
        CHECK(p[0x494] == 0xFF && p[0x499] == 0xFF && p[0x49A] == 1 && p[0x49B] == 1 && p[0] == 0 && p[0x40] == 0);
    }
    const auto imported = import_game_save(t.root / "single" / "Profile_1", 1793762859, &err, &release);
    CHECK(imported && release == kXboxRelease && (*imported)[0].name == kGameSaveDirectory &&
          (*imported)[0].files[0].name == kGameSaveDirectory && game_save_intact(*imported, &err));
    CHECK(game_release(kXboxRelease) && std::string(game_release(kXboxRelease)->what).find("Xbox") != std::string::npos);
    // an Xbox save folder layout: UDATA/4541005b/<save>/"Profile N" with SaveMeta.xbx (UTF-16, a BOM) saying its name
    auto meta = [](const char* text) {
        Bytes m{0xFF, 0xFE};
        for (const char* q = text; *q; ++q) { m.push_back(static_cast<std::uint8_t>(*q)); m.push_back(0); }
        return m;
    };
    const fs::path u = t.root / "UDATA" / "4541005b";
    write_bytes(u / "TitleMeta.xbx", meta("TitleName=Burnout 3\r\n"));
    write_bytes(u / "AAAA00000001" / "Profile 1", c);                 // named Profile 1, but its SaveMeta says 3
    write_bytes(u / "AAAA00000001" / "SaveMeta.xbx", meta("Name=Profile 3\r\nNoCopy=1\r\n"));
    write_bytes(u / "BBBB00000002" / "Profile 2", b);
    write_bytes(u / "CCCC00000003" / "Profile 1", a);
    write_bytes(u / "CCCC00000003" / "SaveMeta.xbx", meta("Name=Profile 1\r\n"));
    for (const fs::path& from : {t.root / "UDATA", fs::path(u)}) {
        const auto all = read_any(from, &err);
        g = converted(all);
        CHECK(g && profile_is(*g, 0, a) && profile_is(*g, 1, b) && profile_is(*g, 2, c));   // Profile 1, 2, 3
        CHECK(g && std::equal(b.begin() + 4, b.begin() + 0xE374, g->begin() + 4));          // BRAVO's records: the newest
        CHECK(all && game_save_intact(*game_save(*all, &err), &err));
    }
    // one save folder picked, or its file
    keep = read_any(u / "BBBB00000002", &err);
    g = converted(keep);
    CHECK(g && profile_is(*g, 0, b) && (*g)[0xE374 + 0x49C + 0x49B] == 1);
    keep = read_any(u / "AAAA00000001" / "Profile 1", &err);
    g = converted(keep);
    CHECK(g && profile_is(*g, 0, c));
    // more than three: the first three by number
    write_bytes(t.root / "more" / "Profile_4", xbox_profile(4, "DELTA", 9000));
    write_bytes(t.root / "more" / "Profile_2", b);
    write_bytes(t.root / "more" / "Profile_1", a);
    write_bytes(t.root / "more" / "Profile_3", c);
    keep = read_any(t.root / "more", &err);
    g = converted(keep);
    CHECK(g && profile_is(*g, 0, a) && profile_is(*g, 1, b) && profile_is(*g, 2, c));
    CHECK(g && std::equal(b.begin() + 4, b.begin() + 0xE374, g->begin() + 4));   // the newest of the three taken
    // a damaged one is not an Xbox profile: the folder holds no save
    write_bytes(t.root / "damaged" / "Profile_1", bad);
    keep = read_any(t.root / "damaged", &err);
    CHECK(!keep || !converted(keep));
    // a .zip: refused without a reader (save_tool, the tests), read through one (the launcher, native_play)
    Bytes zip{'P', 'K', 3, 4};
    zip.resize(64, 0);
    write_bytes(t.root / "save.zip", zip);
    set_archive_reader(nullptr);
    CHECK(!read_any(t.root / "save.zip", &err) && err.find("unzip it first") != std::string::npos);
    set_archive_reader([](const fs::path&, std::uint64_t max_file, std::vector<ArchiveFile>& out, std::string*) {
        const Bytes m{0xFF, 0xFE, 'N', 0, 'a', 0, 'm', 0, 'e', 0, '=', 0, 'P', 0, 'r', 0, 'o', 0, 'f', 0, 'i', 0, 'l', 0, 'e', 0, ' ', 0, '2', 0};
        out.push_back({"UDATA/4541005b/X1/SaveMeta.xbx", m});
        out.push_back({"UDATA/4541005b/X1/Profile 1", xbox_profile(2, "BRAVO", 3000)});   // SaveMeta: Profile 2
        out.push_back({"UDATA/4541005b/X2/Profile 1", xbox_profile(1, "ALPHA", 1000)});
        out.push_back({"UDATA/4541005b/TitleImage.xbx", Bytes(100, 7)});
        return max_file == kXboxProfileBytes;
    });
    keep = read_any(t.root / "save.zip", &err);
    g = converted(keep);
    CHECK(g && profile_is(*g, 0, a) && profile_is(*g, 1, b) && (*g)[0xE374 + 2 * 0x49C + 0x49B] == 1);
    set_archive_reader([](const fs::path&, std::uint64_t, std::vector<ArchiveFile>& out, std::string*) {
        out.push_back({"readme.txt", Bytes(10, 'x')});
        return true;
    });
    CHECK(!read_any(t.root / "save.zip", &err) && err.find("no Burnout 3 Xbox profile") != std::string::npos);
    set_archive_reader(nullptr);
    // the profile number: SaveMeta first, then the file's name
    CHECK(xbox_profile_number("Profile_2", {}) == 2 && xbox_profile_number("Profile 3", {}) == 3 && xbox_profile_number("Profile", {}) == 0);
    CHECK(xbox_profile_number("Profile 1", meta("Name=Profile 2\r\n")) == 2 && xbox_profile_number("save.bin", {}) == 0);
}

TEST(takedawn_folders_found) {
    // xboxsave: Takedawn's own save folders (the Xbox layout) on Windows, in a Wine prefix and in a Steam Proton prefix;
    // their profiles listed (SaveMeta.xbx's Name, the player's name), read only
    Temp t("takedawn");
    XboxSaveHomes h;
    h.appdata = t.root / "AppData" / "Roaming";
    h.home = t.root / "home";
    h.user = "player";
    CHECK(takedawn_save_folders(h, true).empty());                                    // nothing there yet
    const auto win = takedawn_save_folders(h, true, false);
    CHECK(win.size() == 1 && win[0] == h.appdata / "Takedawn" / "UDATA" / "4541005b");
    const fs::path wine = h.home / ".wine" / "drive_c" / "users" / "player" / "AppData" / "Roaming" / "Takedawn" / "UDATA" / "4541005b";
    const fs::path proton = h.home / ".local" / "share" / "Steam" / "steamapps" / "compatdata" / "1234" / "pfx" / "drive_c" / "users" /
                            "steamuser" / "AppData" / "Roaming" / "Takedawn" / "UDATA" / "4541005b";
    fs::create_directories(wine);
    fs::create_directories(proton);
    fs::create_directories(h.home / ".steam");
    std::error_code ec;
    fs::create_directory_symlink(h.home / ".local" / "share" / "Steam", h.home / ".steam" / "steam", ec);   // as Steam links it
    const auto other = takedawn_save_folders(h, false);
    CHECK(other.size() == 2 && std::count(other.begin(), other.end(), wine) == 1);   // the linked Steam folder counted once
    CHECK(takedawn_save_folders(h, true).empty());                                    // Windows looks in %APPDATA% only
    // its profiles, in Profile N order, with their names
    auto meta = [](const char* text) {
        Bytes m{0xFF, 0xFE};
        for (const char* q = text; *q; ++q) { m.push_back(static_cast<std::uint8_t>(*q)); m.push_back(0); }
        return m;
    };
    write_bytes(wine / "B2" / "Profile 1", xbox_profile(2, "BRAVO", 3000));
    write_bytes(wine / "B2" / "SaveMeta.xbx", meta("Name=Profile 2\r\n"));
    write_bytes(wine / "A1" / "Profile 1", xbox_profile(1, "ALPHA", 1000));
    write_bytes(wine / "A1" / "SaveMeta.xbx", meta("Name=Profile 1\r\nNoCopy=1\r\n"));
    const auto before = fs::last_write_time(wine / "A1" / "Profile 1");
    const auto found = xbox_profiles_in(wine);
    CHECK(found.size() == 2 && found[0].save_name == "Profile 1" && found[0].player == "ALPHA" && found[1].save_name == "Profile 2" &&
          found[1].player == "BRAVO" && found[0].file == wine / "A1" / "Profile 1");
    CHECK(xbox_profiles_in(proton).empty());
    // imported as any Xbox save folder; Takedawn's folder left as it was
    Temp s("takedawn_slot");
    std::string err, release;
    CHECK(import_profile(s.root, 1, wine, 1793762859, &err, &release) && release == kXboxRelease);
    CHECK(fs::last_write_time(wine / "A1" / "Profile 1") == before && fs::exists(wine / "B2" / "SaveMeta.xbx"));
    std::size_t n = 0;
    for (fs::recursive_directory_iterator it(wine), end; it != end; ++it) n += it->is_regular_file();
    CHECK(n == 4);
    // the messages show no title id for an Xbox save; the other releases their serials
    CHECK(release_shown(kXboxRelease).empty() && release_shown("BESLES-52585") == "BESLES-52585" && release_shown(kGameSaveDirectory) == kGameSaveDirectory);
}

TEST(save_icons_completed) {
    // xboxsave: a save folder without icon.sys / view.ico (a converted Xbox save) gets the game's own: icon.sys built,
    // view.ico the disc's DATA/SAVEICON.ICN (a fake disc here); without a disc it is left as it was
    const Bytes icon = game_icon_sys();
    CHECK(icon.size() == 964 && std::memcmp(icon.data(), "PS2D", 4) == 0 && icon[6] == 18 && icon[0xC0] == 0x82 && icon[0xC1] == 0x61);
    CHECK(std::memcmp(icon.data() + 0x104, "view.ico", 9) == 0 && std::memcmp(icon.data() + 0x184, "view.ico", 9) == 0);
    float amb = 0;
    std::memcpy(&amb, icon.data() + 0xB0, 4);
    CHECK(amb == 0.5f);
    CardSaveDirectory d;
    d.name = kGameSaveDirectory;
    CardFile f;
    f.name = kGameSaveDirectory;
    f.mode = 0x8417;
    f.modified = card_timestamp_from_unix(1793762859);
    f.content = Bytes(61772, 1);
    d.files.push_back(f);
    Directories dirs{other_save(), d};
    std::string why;
    set_disc_reader(nullptr);
    Directories none = dirs;
    CHECK(!complete_game_save_icons(none, &why) && why.find("SAVEICON.ICN") != std::string::npos && none == dirs);
    set_disc_reader([](const std::string& p, Bytes& out) {
        if (p != kSaveIconOnDisc) return false;
        out.assign(15234, 0x5A);
        return true;
    });
    CHECK(complete_game_save_icons(dirs, &why));
    const CardSaveDirectory& g = dirs[1];
    CHECK(g.files.size() == 3 && g.files[0].name == "icon.sys" && g.files[0].content == icon && g.files[1].name == "view.ico" &&
          g.files[1].content == Bytes(15234, 0x5A) && g.files[2].content == f.content);
    CHECK(g.files[0].mode == f.mode && g.files[1].modified == f.modified);
    CHECK(dirs[0] == other_save());                          // other saves untouched
    const Directories again = dirs;
    CHECK(complete_game_save_icons(dirs, &why) && dirs == again);   // nothing missing: as it was
    set_disc_reader(nullptr);
}

TEST(game_save_intact_real_saves) {
    // every real save there is (B3_REAL_SAVES: paths separated by ':' -- a .sav, .psu, .max, a PCSX2 card or folder
    // card, the port's save folder's profile folder -- read only, never written): each the game takes, and each with
    // one bit changed it would call corrupt. None given: skipped.
    const char* e = std::getenv("B3_REAL_SAVES");
    if (!e || !*e) {
        std::printf("  (B3_REAL_SAVES not set: no real save checked)\n");
        return;
    }
    const std::string list = e;
    int checked = 0;
    for (std::size_t a = 0; a <= list.size();) {
        std::size_t b = list.find(':', a);
        if (b == std::string::npos) b = list.size();
        const fs::path p = list.substr(a, b - a);
        a = b + 1;
        if (p.empty()) continue;
        std::string err, why;
        const auto all = read_any(p, &err);
        CHECK(all.has_value());
        if (!all) { std::printf("  %s: does not read: %s\n", p.string().c_str(), err.c_str()); continue; }
        auto game = game_save(*all, &err);
        CHECK(game.has_value());
        if (!game) { std::printf("  %s: no game save: %s\n", p.string().c_str(), err.c_str()); continue; }
        for (const auto& dd : *game)   // xboxsave: the game's own icon.sys is what game_icon_sys builds
            for (const auto& ff : dd.files)
                if (ff.name == "icon.sys") CHECK(ff.content == game_icon_sys());
        const bool ok = game_save_intact(*game, &why);
        std::printf("  %s: %s%s\n", p.string().c_str(), ok ? "intact" : "DAMAGED: ", ok ? "" : why.c_str());
        CHECK(ok);
        for (auto& d : *game)
            for (auto& f : d.files)
                if (f.name == kGameSaveDirectory && f.content.size() > 0x200) f.content[0x200] ^= 0x04;
        CHECK(!game_save_intact(*game, &why));
        ++checked;
    }
    std::printf("  %d real saves checked\n", checked);
    CHECK(checked > 0);
}

TEST(corrupt_save_refused_and_reported) {
    // a save the game would call corrupt: not imported; the launcher's profile_problem names it; the game's card is
    // empty, nothing written over the file, and a copy kept (profile-1-unreadable-<stamp>.sav, once per content)
    Temp t("corrupt");
    setenv("B3NATIVE_CARD_PERSIST", "1", 1);
    unsetenv("B3NATIVE_CARD_FILE_TIME");
    unsetenv("B3NATIVE_CARD_CLOCK");
    std::string err;
    CardSaveDirectory bad = game_like_save(4);
    game_file(bad)[0x40] ^= 0x10;
    write_bytes(t.root / "bad.psu", write_psu(bad));
    CHECK(store_profile(t.root, 2, {game_like_save(5)}, &err));
    const Bytes before = read_bytes(profile_file(t.root, 2));
    CHECK(!import_profile(t.root, 2, t.root / "bad.psu", 1793762859, &err) && err.find("damaged") != std::string::npos);
    CHECK(read_bytes(profile_file(t.root, 2)) == before && !fs::exists(t.root / "profile-2.sav.bak"));
    CHECK(profile_problem(t.root, 2).empty());
    CHECK(profile_problem(t.root, 3).empty());   // an empty slot is fine
    CHECK(store_profile(t.root, 1, {bad}, &err));
    const Bytes damaged = read_bytes(profile_file(t.root, 1));
    CHECK(profile_problem(t.root, 1).find("checksum") != std::string::npos);
    write_bytes(profile_file(t.root, 3), Bytes{'n', 'o', 'p', 'e'});
    CHECK(!profile_problem(t.root, 3).empty());
    for (int run = 0; run < 2; ++run) {
        ProfileCard card(t.root);
        CHECK(!card.attach(1, &err) && card.device().attached() && !card.persist());
        CHECK(card.status().text.rfind(ProfileCard::kNotSaved, 0) == 0);
        game_writes(card, build_card_image({game_like_save(6)}, &err));
        card.tick(1000);
        card.tick(1000 + ProfileCard::kSettleVBlanks);
        CHECK(card.status().serial == 2 && card.status().text.rfind(ProfileCard::kNotSaved, 0) == 0);   // told again at the save
    }
    CHECK(read_bytes(profile_file(t.root, 1)) == damaged);
    const auto kept = names_in(t.root, "profile-1-unreadable-");
    CHECK(kept.size() == 1 && read_bytes(t.root / kept[0]) == damaged);   // one copy for two runs
}

TEST(changed_on_disk_not_overwritten) {
    // profile-1.sav changed on the disk since the game loaded it (save_tool import, another game, a sync client): the
    // game's next save goes to profile-1-unsaved-<stamp>.sav and says so; a touch alone (the same bytes) changes nothing
    Temp t("changed");
    setenv("B3NATIVE_CARD_PERSIST", "1", 1);
    unsetenv("B3NATIVE_CARD_FILE_TIME");
    unsetenv("B3NATIVE_CARD_CLOCK");
    std::string err;
    CHECK(store_profile(t.root, 1, {game_like_save(1)}, &err));
    ProfileCard card(t.root);
    CHECK(card.attach(1, &err));
    std::uint64_t v = 100;
    auto settle = [&] {
        card.tick(v);
        v += ProfileCard::kSettleVBlanks;
        card.tick(v);
        v += 10;
    };
    game_writes(card, build_card_image({game_like_save(2)}, &err));
    settle();
    auto now = read_sav_file(profile_file(t.root, 1), &err);
    CHECK(now && same_files((*now)[0], game_like_save(2)) && card.side_file().empty());
    // touched: the same bytes, a new time
    fs::last_write_time(profile_file(t.root, 1), fs::last_write_time(profile_file(t.root, 1)) + std::chrono::hours(1));
    game_writes(card, build_card_image({game_like_save(3)}, &err));
    settle();
    now = read_sav_file(profile_file(t.root, 1), &err);
    CHECK(now && same_files((*now)[0], game_like_save(3)) && card.side_file().empty());
    // replaced outside the game
    CHECK(store_profile(t.root, 1, {game_like_save(7)}, &err));
    const Bytes outside = read_bytes(profile_file(t.root, 1));
    game_writes(card, build_card_image({game_like_save(4)}, &err));
    settle();
    CHECK(read_bytes(profile_file(t.root, 1)) == outside);
    CHECK(!card.side_file().empty() && card.side_file().filename().string().rfind("profile-1-unsaved-", 0) == 0);
    auto side = read_sav_file(card.side_file(), &err);
    CHECK(side && same_files((*side)[0], game_like_save(4)));
    CHECK(!card.status().ok && card.status().text.rfind(ProfileCard::kNotSaved, 0) == 0 &&
          card.status().text.find("CHANGED OUTSIDE THE GAME") != std::string::npos);
    // removed outside the game: also a change (never made again over what someone chose)
    Temp u("removed");
    CHECK(store_profile(u.root, 1, {game_like_save(1)}, &err));
    ProfileCard c2(u.root);
    CHECK(c2.attach(1, &err));
    fs::remove(profile_file(u.root, 1));
    game_writes(c2, build_card_image({game_like_save(2)}, &err));
    c2.tick(10);
    c2.tick(10 + ProfileCard::kSettleVBlanks);
    CHECK(!fs::exists(profile_file(u.root, 1)) && !c2.side_file().empty() && fs::exists(c2.side_file()));
}

TEST(held_file_never_redirects) {
    // review: a read of profile-1.sav that fails or comes back short (a sync client or a scanner holding it) is not a
    // change: the save fails into the SAVE FAILED retry, nothing goes to -unsaved-, and the retry writes profile-1.sav
    Temp t("held");
    setenv("B3NATIVE_CARD_PERSIST", "1", 1);
    unsetenv("B3NATIVE_CARD_FILE_TIME");
    unsetenv("B3NATIVE_CARD_CLOCK");
    std::string err;
    CHECK(store_profile(t.root, 1, {game_like_save(1)}, &err));
    ProfileCard card(t.root);
    CHECK(card.attach(1, &err));
    const Bytes before = read_bytes(profile_file(t.root, 1));
    // short reads, every try of one save
    card.fail_reads_for_test = ProfileCard::kMarkTries;
    game_writes(card, build_card_image({game_like_save(2)}, &err));
    std::uint64_t v = 100;
    card.tick(v);
    v += ProfileCard::kSettleVBlanks;
    card.tick(v);
    CHECK(card.side_file().empty() && read_bytes(profile_file(t.root, 1)) == before);
    CHECK(!card.status().ok && card.status().text.rfind(ProfileCard::kSaveFailed, 0) == 0);
    CHECK(names_in(t.root, "profile-1-unsaved-").empty());
    v += ProfileCard::kRetryVBlanks;
    card.tick(v);   // the retry reads it whole: unchanged, written
    auto now = read_sav_file(profile_file(t.root, 1), &err);
    CHECK(now && same_files((*now)[0], game_like_save(2)) && card.side_file().empty());
    CHECK(card.status().ok);
    // short for some tries only: the same save goes through at once
    card.fail_reads_for_test = ProfileCard::kMarkTries - 1;
    game_writes(card, build_card_image({game_like_save(3)}, &err));
    v += 10;
    card.tick(v);
    v += ProfileCard::kSettleVBlanks;
    card.tick(v);
    now = read_sav_file(profile_file(t.root, 1), &err);
    CHECK(now && same_files((*now)[0], game_like_save(3)) && card.side_file().empty());
    // a file that cannot be opened at all (its permissions): the same, never a redirect
    ::chmod(profile_file(t.root, 1).c_str(), 0);
    if (!std::ifstream(profile_file(t.root, 1))) {   // (root ignores the mode: the check is skipped)
        game_writes(card, build_card_image({game_like_save(4)}, &err));
        v += 10;
        card.tick(v);
        v += ProfileCard::kSettleVBlanks;
        card.tick(v);
        CHECK(card.side_file().empty() && names_in(t.root, "profile-1-unsaved-").empty());
        CHECK(card.status().text.rfind(ProfileCard::kSaveFailed, 0) == 0);
        ::chmod(profile_file(t.root, 1).c_str(), 0644);
        v += ProfileCard::kRetryVBlanks;
        card.tick(v);
        now = read_sav_file(profile_file(t.root, 1), &err);
        CHECK(now && same_files((*now)[0], game_like_save(4)) && card.side_file().empty());
    }
    ::chmod(profile_file(t.root, 1).c_str(), 0644);
}

TEST(use_unsaved_progress) {
    // the launcher's "Use it" on a save the game put beside profile-1.sav: the newest first; it becomes profile-1.sav as an
    // import (the current one kept as .bak and in backups/); refused while a game here plays from the folder
    Temp t("useunsaved");
    std::string err;
    CHECK(store_profile(t.root, 1, {game_like_save(1)}, &err));
    const Bytes current = read_bytes(profile_file(t.root, 1));
    write_bytes(t.root / "profile-1-unsaved-20261119-200000.sav", write_sav({game_like_save(2)}));
    write_bytes(t.root / "profile-1-unsaved-20261120-101500.sav", write_sav({game_like_save(3)}));
    write_bytes(t.root / "profile-2-unsaved-20261120-101500.sav", write_sav({game_like_save(4)}));
    write_bytes(t.root / "profile-1-unsaved-notes.txt", Bytes{1});
    const auto list = unsaved_saves(t.root, 1);
    CHECK(list.size() == 2 && list[0].filename() == "profile-1-unsaved-20261120-101500.sav" &&
          list[1].filename() == "profile-1-unsaved-20261119-200000.sav");
    CHECK(unsaved_saves(t.root, 3).empty());
    // a game playing from the folder: refused, nothing changed
    CHECK(acquire_folder_lock(t.root, 1, 1793762859));
    FolderLock other = *read_folder_lock(t.root);
    other.pid = long(::getppid());
    other.start = 0;
    write_lock(t.root, other);
    CHECK(!use_unsaved(t.root, 1, list[0], 1793762859, &err) && err.find("quit it first") != std::string::npos);
    CHECK(read_bytes(profile_file(t.root, 1)) == current);
    fs::remove(t.root / "game.lock");
    CHECK(use_unsaved(t.root, 1, list[0], 1793762859, &err));
    auto now = read_sav_file(profile_file(t.root, 1), &err);
    CHECK(now && now->size() == 1 && same_files((*now)[0], game_like_save(3)));
    CHECK(read_bytes(t.root / "profile-1.sav.bak") == current && backup_names(t.root).size() == 1);
}

TEST(folder_lock) {
    // game.lock: a live game on this computer in this boot counts; a stale one, another computer's or another boot's
    // is taken over; the launcher's set aside is refused under a live one
    Temp t("lock");
    std::string holder;
    CHECK(acquire_folder_lock(t.root, 1, 1793762859, &holder) && holder.empty());
    const auto mine = read_folder_lock(t.root);
    CHECK(mine && mine->pid == long(::getpid()) && mine->slot == 1 && !mine->host.empty() && !mine->boot.empty() && mine->start != 0);
    CHECK(!folder_lock_live(*mine) && folder_lock_holder(t.root).empty());   // our own
    CHECK(acquire_folder_lock(t.root, 2, 1793762860, &holder));   // again (attach once more): ours, rewritten
    release_folder_lock(t.root);
    CHECK(!fs::exists(t.root / "game.lock"));
    // a live game: the parent process (this test's runner), on this computer, this boot
    FolderLock live = *mine;
    live.pid = long(::getppid());
    live.start = 0;   // (an older lock without the start time: the pid alone)
    write_lock(t.root, live);
    CHECK(folder_lock_live(live));
    CHECK(!acquire_folder_lock(t.root, 1, 1793762861, &holder) && holder.find("another game on this computer") == 0);
    CHECK(folder_lock_holder(t.root) == holder);
    release_folder_lock(t.root);   // not ours: left
    CHECK(fs::exists(t.root / "game.lock"));
    // set aside refused while it plays (nothing moved)
    std::string err;
    CHECK(store_profile(t.root, 1, {game_like_save(1)}, &err));
    CHECK(set_aside_profile(t.root, 1, 1793762862, &err).empty() && err.find("quit it first") != std::string::npos);
    CHECK(fs::exists(profile_file(t.root, 1)));
    // the same pid started at another time: another program now, not the game
    FolderLock reused = live;
    reused.start = 12345;
    CHECK(!folder_lock_live(reused));
    // another computer (a cloud-synced folder), another boot of this one, a process gone: ignored and taken over
    FolderLock foreign = live;
    foreign.host = "another-pc";
    CHECK(!folder_lock_live(foreign));
    FolderLock old_boot = live;
    old_boot.boot = mine->boot[0] == 't' ? "t1000" : "00000000-0000-0000-0000-000000000000";
    CHECK(!folder_lock_live(old_boot));
    FolderLock gone = *mine;
    const pid_t child = ::fork();
    if (child == 0) ::_exit(0);
    int st = 0;
    ::waitpid(child, &st, 0);
    gone.pid = long(child);
    CHECK(!folder_lock_live(gone));
    for (const FolderLock& l : {foreign, old_boot, gone, reused}) {
        write_lock(t.root, l);
        CHECK(folder_lock_holder(t.root).empty());
        CHECK(acquire_folder_lock(t.root, 3, 1793762863, &holder));
        const auto now = read_folder_lock(t.root);
        CHECK(now && now->pid == long(::getpid()) && now->slot == 3);
    }
    release_folder_lock(t.root);
    CHECK(!fs::exists(t.root / "game.lock"));
    // the game: a ProfileCard holds it from attach to its end, and warns (without refusing) under a live one
    setenv("B3NATIVE_CARD_PERSIST", "1", 1);
    {
        ProfileCard card(t.root);
        CHECK(card.attach(1, &err));
        CHECK(read_folder_lock(t.root) && read_folder_lock(t.root)->pid == long(::getpid()));
    }
    CHECK(!fs::exists(t.root / "game.lock"));
    write_lock(t.root, live);
    {
        ProfileCard card(t.root);
        CHECK(card.attach(1, &err) && card.persist());
        CHECK(card.status().text.rfind(ProfileCard::kSaveWarning, 0) == 0);
    }
    CHECK(fs::exists(t.root / "game.lock") && read_folder_lock(t.root)->pid == live.pid);   // the other game's, left
    // portable mode (1.3.0): the launcher's lock while it moves the data folder (kLauncherMoveSlot): named so, and a game
    // started meanwhile is told the launcher is moving the data (it still starts; the move stops if it writes)
    FolderLock moving = live;
    moving.slot = kLauncherMoveSlot;
    write_lock(t.root, moving);
    CHECK(folder_lock_holder(t.root).rfind("the launcher, moving your data folder", 0) == 0);
    CHECK(!acquire_folder_lock(t.root, kLauncherMoveSlot, 1793762864, &holder) && holder.rfind("the launcher", 0) == 0);   // a second launcher
    {
        ProfileCard card(t.root);
        CHECK(card.attach(1, &err));
        CHECK(card.status().text.find("THE LAUNCHER IS MOVING YOUR DATA") != std::string::npos);
    }
    fs::remove(t.root / "game.lock");
}

TEST(set_aside) {
    // the launcher's "Set aside and start fresh": profile-N.sav (and an older profile-N folder) renamed, kept; the slot
    // empty; all or nothing
    Temp t("aside");
    std::string err;
    CHECK(set_aside_profile(t.root, 1, 1793762859, &err).empty() && err.find("empty") != std::string::npos);
    CHECK(set_aside_profile(t.root, 4, 1793762859, &err).empty());
    CHECK(store_profile(t.root, 1, {game_like_save(1)}, &err));
    const Bytes b1 = read_bytes(profile_file(t.root, 1));
    const fs::path a1 = set_aside_profile(t.root, 1, 1793762859, &err);
    CHECK(!a1.empty() && a1.filename().string().rfind("profile-1-set-aside-", 0) == 0 && a1.extension() == ".sav");
    CHECK(!fs::exists(profile_file(t.root, 1)) && read_bytes(a1) == b1);
    const auto fresh = load_profile(t.root, 1, &err);
    CHECK(profile_problem(t.root, 1).empty() && fresh && fresh->source == ProfileSource::kNone && fresh->dirs.empty());   // the slot starts fresh
    // the same second again: another name
    CHECK(store_profile(t.root, 1, {game_like_save(2)}, &err));
    const fs::path a2 = set_aside_profile(t.root, 1, 1793762859, &err);
    CHECK(!a2.empty() && a2 != a1 && fs::exists(a1) && fs::exists(a2));
    // a .sav and an older folder: both go
    CHECK(store_profile(t.root, 2, {game_like_save(3)}, &err));
    fs::create_directories(legacy_profile_folder(t.root, 2) / kGameSaveDirectory);
    write_bytes(legacy_profile_folder(t.root, 2) / kGameSaveDirectory / "x", Bytes{1, 2, 3});
    const fs::path a3 = set_aside_profile(t.root, 2, 1793762900, &err);
    CHECK(!a3.empty() && !fs::exists(profile_file(t.root, 2)) && !fs::exists(legacy_profile_folder(t.root, 2)));
    CHECK(fs::is_directory(t.root / a3.stem()) && fs::exists(t.root / a3.stem() / kGameSaveDirectory / "x"));
    // a folder that will not take the renames: nothing changed
    CHECK(store_profile(t.root, 3, {game_like_save(4)}, &err));
    fs::create_directories(legacy_profile_folder(t.root, 3));
    ::chmod(t.root.c_str(), 0555);
    if (!std::ofstream(t.root / "probe")) {   // (root ignores the mode: the check is skipped)
        CHECK(set_aside_profile(t.root, 3, 1793762901, &err).empty() && !err.empty());
        CHECK(fs::exists(profile_file(t.root, 3)) && fs::is_directory(legacy_profile_folder(t.root, 3)));
    }
    ::chmod(t.root.c_str(), 0755);
}

// robust2: Steam's Flatpak sandbox: the host's data folder when the sandbox can reach and write it, and the sandbox's
// own holds nothing yet
TEST(flatpak_sandbox_decision_table) {
    using b3native::save::sandbox_use;
    using U = b3native::save::SandboxUse;
    // robust2 review 2: only a save keeps the sandbox's own folder; settings alone there are left behind (said once)
    //                      sandbox already reach  write  saves  sett.  host
    CHECK(sandbox_use(false, false, true,  true,  false, false, true) == U::kOwn);    // no sandbox: nothing changes
    CHECK(sandbox_use(true,  true,  false, false, false, false, false) == U::kHost);  // XDG_DATA_HOME is the host's already
    CHECK(sandbox_use(true,  false, false, false, false, false, false) == U::kOwn);   // the host's not given to the sandbox
    CHECK(sandbox_use(true,  false, false, false, true,  true,  false) == U::kOwn);   // ... with data in the sandbox's
    CHECK(sandbox_use(true,  false, true,  false, false, false, true) == U::kOwn);    // given read-only: saves would fail
    CHECK(sandbox_use(true,  false, true,  false, false, true,  true) == U::kOwn);    // ... settings only in the sandbox's
    CHECK(sandbox_use(true,  false, true,  true,  false, false, false) == U::kHost);  // given, nothing in the sandbox's own
    CHECK(sandbox_use(true,  false, true,  true,  false, false, true) == U::kHost);   // given, the host's data used
    // the documented path: the first run wrote settings in the sandbox, then the player gave it the host's folder
    CHECK(sandbox_use(true,  false, true,  true,  false, true,  true) == U::kHostOwnLeft);    // saves on the host
    CHECK(sandbox_use(true,  false, true,  true,  false, true,  false) == U::kHostOwnLeft);   // the host's empty
    CHECK(sandbox_use(true,  false, true,  true,  true,  false, false) == U::kOwn);   // a save in the sandbox's own: kept
    CHECK(sandbox_use(true,  false, true,  true,  true,  true,  false) == U::kOwn);   // ... with its settings
    CHECK(sandbox_use(true,  false, true,  true,  true,  false, true) == U::kOwnBothHaveData);   // both: kept, told
    CHECK(sandbox_use(true,  false, true,  true,  true,  true,  true) == U::kOwnBothHaveData);
    // what counts as data
    namespace fs = std::filesystem;
    const fs::path d = fs::path("build") / "test_save_formats.holds";
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d / "saves", ec);
    CHECK(!b3native::save::holds_data(d) && !b3native::save::holds_settings(d));   // an empty folder (and an empty saves/)
    CHECK(!b3native::save::has_saves(d / "saves"));
    { std::ofstream(d / "pc_settings.ini") << "version = 1\n"; }
    CHECK(b3native::save::holds_data(d) && b3native::save::holds_settings(d) && !b3native::save::has_saves(d / "saves"));
    fs::remove(d / "pc_settings.ini", ec);
    { std::ofstream(d / "launcher.ini") << "game_dir = /x\n"; }
    CHECK(b3native::save::holds_data(d) && b3native::save::holds_settings(d) && !b3native::save::has_saves(d / "saves"));
    fs::remove(d / "launcher.ini", ec);
    { std::ofstream(d / "saves" / "profile-1.sav") << "x"; }
    CHECK(b3native::save::holds_data(d) && !b3native::save::holds_settings(d) && b3native::save::has_saves(d / "saves"));
    fs::remove_all(d, ec);
}

TEST_MAIN("save formats: .sav, card images, .psu, .max, folder cards, Xbox profile files, the save folder, the card's write-back, the game's own check, the folder's lock, the Flatpak data folder")
