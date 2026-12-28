// test_rwsheader.cpp -- include/b3asset/rwsheader.h: whether the game can open and play an RW Audio stream file, from its
// first bytes. Synthetic streams laid out as the disc's (ids, names, segments with their sizes,
// ids, names and sub-entries, formats, wave formats with a type and extra data), each size the game divides by set to 0,
// every cut of the file, a mod's file standing in.
// With a disc (not needed for make test): B3_TEST_RWS=<folder or image>[;<folder or image>...]: every stream file on it
// passes, the start's streams are found, and how long check_streams takes on it.
#include "test.h"

#include "b3asset/rwsheader.h"

#include <chrono>
#include <cstdlib>
#include <fstream>

namespace fs = std::filesystem;
using b3asset::rws::stream_problem;

namespace {
using Bytes = std::vector<std::uint8_t>;
void put32(Bytes& b, std::uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(std::uint8_t(v >> (8 * i))); }
void set32(Bytes& b, std::size_t at, std::uint32_t v) { for (int i = 0; i < 4; ++i) b[at + i] = std::uint8_t(v >> (8 * i)); }
void set16(Bytes& b, std::size_t at, std::uint16_t v) { b[at] = std::uint8_t(v); b[at + 1] = std::uint8_t(v >> 8); }
void pad16(Bytes& b, std::size_t from) { while ((b.size() - from) % 16) b.push_back(0); }
// a packed name: its length + 1 rounded up to 16 (from where it starts, as the game counts it)
void name(Bytes& b, const char* s, std::size_t) { const std::size_t at = b.size(); for (const char* c = s; *c; ++c) b.push_back(std::uint8_t(*c)); b.push_back(0); pad16(b, at); }
void uuid(Bytes& b, std::uint8_t seed) { for (int i = 0; i < 16; ++i) b.push_back(std::uint8_t(seed + i)); }
constexpr std::uint8_t kVag[16] = {0x98, 0x97, 0xEA, 0xD9, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
constexpr std::uint8_t kXadpcm[16] = {0x2B, 0xA2, 0x2F, 0x63, 0xDD, 0x11, 0x8F, 0x45, 0xAA, 0x27, 0xA5, 0xC3, 0x46, 0xE9, 0x79, 0x0E};

struct Made {
    Bytes file;
    std::size_t desc = 0, fmts = 0, wave = 0;   // offsets in the file: the description, the formats, the first wave format
};
// A stream as the disc's: an id and a name, `nseg` segments (sizes, ids, names, one sub-entry each), `nfmt` formats
Made make(std::uint32_t nseg = 2, std::uint32_t nfmt = 2, const std::uint8_t* type = kVag, std::uint8_t channels = 2) {
    Bytes d;   // the description, from its start
    const std::size_t d0 = 0;
    put32(d, 1); put32(d, 1); put32(d, 0); put32(d, nseg); put32(d, 0); put32(d, nfmt); put32(d, 0); put32(d, 0x800);
    put32(d, 0x2000); put32(d, 0x1000); put32(d, 0);   // +0x20 the block size; 0x2C bytes
    uuid(d, 0x10);
    name(d, "stream", d0);
    const std::size_t segs = d.size();
    for (std::uint32_t i = 0; i < nseg; ++i) { put32(d, 1); put32(d, 1); put32(d, 0); put32(d, 1); put32(d, 1); put32(d, 1); put32(d, 0x4000); put32(d, 0x4000 * i); }   // (+0x18 its size, +0x1C its offset in the data)
    (void)segs;
    for (std::uint32_t i = 0; i < nseg; ++i) for (std::uint32_t f = 0; f < nfmt; ++f) put32(d, 0x1234);
    for (std::uint32_t i = 0; i < nseg; ++i) uuid(d, std::uint8_t(0x20 + i));
    for (std::uint32_t i = 0; i < nseg; ++i) name(d, i % 2 ? "a much longer segment name" : "seg", d0);
    for (std::uint32_t i = 0; i < nseg; ++i) { put32(d, 1); put32(d, 1); put32(d, 0); put32(d, 0); put32(d, 0); }   // one sub-entry each
    for (std::uint32_t i = 0; i < nseg; ++i) uuid(d, std::uint8_t(0x40 + i));
    for (std::uint32_t i = 0; i < nseg; ++i) name(d, "sub", d0);
    const std::size_t fmts = d.size();
    for (std::uint32_t f = 0; f < nfmt; ++f) {
        put32(d, 1); put32(d, 0); put32(d, 0); put32(d, 28); put32(d, 0); put32(d, 1);   // +0xC samples per frame, +0x14 its wave format
        d.push_back(0); d.push_back(0x10); d.push_back(16); d.push_back(0);   // +0x18 0x1000, +0x1A the frame: 16 bytes
        put32(d, 0); put32(d, 0x2000); put32(d, 0);   // +0x20 the format's block
    }
    const std::size_t wave = d.size();
    for (std::uint32_t f = 0; f < nfmt; ++f) {
        const std::size_t w = d.size();
        put32(d, 32000); put32(d, 1); put32(d, 0); d.push_back(4); d.push_back(channels); d.push_back(0); d.push_back(0);
        put32(d, f == 1 ? 1 : 0); put32(d, f == 1 ? 6 : 0); d.push_back(0); d.push_back(0); d.push_back(0); d.push_back(0);   // extra data on the second
        for (int i = 0; i < 16; ++i) d.push_back(type[i]);
        if (f == 1) for (int i = 0; i < 6; ++i) d.push_back(std::uint8_t(0xE0 + i));
        pad16(d, w);
    }
    for (std::uint32_t f = 0; f < nfmt; ++f) uuid(d, std::uint8_t(0x60 + f));
    for (std::uint32_t f = 0; f < nfmt; ++f) name(d, "fmt", d0);
    Made m;
    Bytes& b = m.file;
    const std::uint32_t esz = std::uint32_t(0x14 + d.size() + 0x20);   // (some slack after the description, as the disc has)
    const std::uint32_t data = 0x8000;
    put32(b, 0x80D); put32(b, 12 + esz + 12 + data); put32(b, 0x1C020009);
    put32(b, 0x80E); put32(b, esz); put32(b, 0x1C020009);
    put32(b, std::uint32_t(d.size())); put32(b, 0x14); put32(b, 0x10); put32(b, 0x24); put32(b, 5);
    m.desc = b.size();
    b.insert(b.end(), d.begin(), d.end());
    b.resize(24 + esz, 0);
    put32(b, 0x80F); put32(b, data); put32(b, 0x1C020009);
    b.resize(b.size() + data, 0x11);
    m.fmts = m.desc + fmts;
    m.wave = m.desc + wave;
    return m;
}
std::string problem(const Bytes& b) { return stream_problem(b.data(), b.size(), b.size()); }
}  // namespace

TEST(a_whole_stream_passes) {
    for (std::uint32_t nseg : {0u, 1u, 2u, 5u})
        for (std::uint32_t nfmt : {1u, 2u}) {
            const Made m = make(nseg, nfmt);
            const std::string why = problem(m.file);
            if (!why.empty()) std::printf("    %u segments, %u formats: %s\n", nseg, nfmt, why.c_str());
            CHECK(why.empty());
        }
}

// every size the game divides by, set to 0 (and a block smaller than a frame): refused, with why
TEST(each_size_the_game_divides_by) {
    const Made m = make();
    {
        Bytes b = m.file;
        set32(b, m.desc + 0x20, 0);
        CHECK(problem(b) == "its block size is 0");
    }
    for (std::uint32_t f = 0; f < 2; ++f) {
        const std::size_t at = m.fmts + f * 40;
        Bytes b = m.file;
        set32(b, at + 0xC, 0);
        CHECK(problem(b) == "a sound format's samples per frame is 0");
        b = m.file;
        set16(b, at + 0x1A, 0);
        CHECK(problem(b) == "a sound format's frame size is 0");
        b = m.file;
        set32(b, at + 0x20, 0);
        CHECK(problem(b) == "a sound format's block is smaller than one frame");
        b = m.file;
        set32(b, at + 0x20, 31);   // (16 bytes x 2 channels = 32)
        CHECK(problem(b) == "a sound format's block is smaller than one frame");
        b = m.file;
        set32(b, at + 0x20, 32);
        CHECK(problem(b).empty());
    }
    {
        Bytes b = m.file;
        b[m.wave + 0xD] = 0;   // no channels
        CHECK(problem(b) == "a sound format's frame size is 0");
        b[m.wave + 0x18] = 4;  // (flag 4: one channel, whatever the count says)
        CHECK(problem(b).empty());
    }
    {
        Bytes b = m.file;
        set32(b, m.desc + 0x14, 0);
        CHECK(problem(b) == "it names no sound formats it can be played with");
    }
}

// a stereo XADPCM first format takes the game's own frame (0x40 samples of 0x24 bytes): zeros there are not a problem
TEST(stereo_xadpcm_takes_the_games_frame) {
    const Made m = make(2, 1, kXadpcm, 2);
    Bytes b = m.file;
    set32(b, m.fmts + 0xC, 0);
    set16(b, m.fmts + 0x1A, 0);
    CHECK(problem(b).empty());
    set32(b, m.fmts + 0x20, 0x24 * 2 - 1);
    CHECK(problem(b) == "a sound format's block is smaller than one frame");
    const Made mono = make(2, 1, kXadpcm, 1);   // (mono: the file's own frame, as the game takes it)
    b = mono.file;
    set16(b, mono.fmts + 0x1A, 0);
    CHECK(problem(b) == "a sound format's frame size is 0");
}

// the file cut at every length, given as the whole file: never a read past it; inside the header (through the data
// chunk's header) the game cannot open it: a stop; past it, the game plays what there is: a note only
TEST(cut_at_every_length) {
    const Made m = make();
    const std::size_t head = b3asset::rws::header_bytes(m.file.data(), m.file.size());   // (through the 0x80F chunk's header)
    for (std::size_t n = 0; n < m.file.size(); n += n < head + 64 ? 1 : 997) {
        Bytes cut(m.file.begin(), m.file.begin() + std::ptrdiff_t(n));
        const std::uint8_t* p = cut.empty() ? nullptr : cut.data();
        if (n < head) CHECK(!stream_problem(p, cut.size(), cut.size()).empty());
        else CHECK(stream_problem(p, cut.size(), cut.size()).empty() && !b3asset::rws::size_note(p, cut.size(), cut.size()).empty());
    }
    // the header read whole, the data cut short (a copy that stopped): not the game's stop (it plays what it has), a note
    CHECK(stream_problem(m.file.data(), 0x2000, m.file.size() - 1).empty());
    CHECK(b3asset::rws::size_note(m.file.data(), 0x2000, m.file.size() - 1) == "cut short (the stream chunk runs past the file's end)");
    CHECK(b3asset::rws::size_note(m.file.data(), 0x2000, m.file.size()).empty());
    Bytes big = m.file;   // (the data chunk's own size too big: the stream chunk's still fits)
    set32(big, 4, std::uint32_t(m.file.size() - 12));
    const std::size_t data_at = 24 + (std::size_t(big[16]) | std::size_t(big[17]) << 8);
    set32(big, data_at + 4, 0x10000);
    CHECK(stream_problem(big.data(), big.size(), big.size()).empty());
    CHECK(b3asset::rws::size_note(big.data(), big.size(), big.size()) == "cut short (its data runs past the file's end)");
}

// streamslow: each segment's start in the file (the data's start + its offset) and size, from the header's bytes alone
TEST(segment_starts_from_the_header) {
    const Made m = make(3, 1);
    const std::size_t head = b3asset::rws::header_bytes(m.file.data(), m.file.size());   // (the data starts there)
    const auto s = b3asset::rws::segment_starts(m.file.data(), head);
    CHECK(s.size() == 3);
    for (std::size_t i = 0; i < s.size(); ++i) CHECK(s[i].first == head + 0x4000 * i && s[i].second == 0x4000);
    CHECK(b3asset::rws::segment_starts(m.file.data(), head - 1).empty());   // (the header cut: nothing)
}

TEST(not_a_stream) {
    Bytes b(124, 0);
    set32(b, 0, 0x809);   // (TRACKS/*/MUSIC.RWS: another chunk)
    CHECK(problem(b) == "not an RW Audio stream (its first chunk is not one)");
}

// check_streams on a folder: the start's four streams found and whole; one missing, one damaged, one a mod's
TEST(check_streams_on_a_folder) {
    const fs::path root = fs::path("build") / "test_rwsheader.tmp";
    fs::remove_all(root);
    fs::create_directories(root / "TRACKS");
    fs::create_directories(root / "ovid");   // (a copy in lower case: found the same)
    const Made m = make();
    auto write = [](const fs::path& p, const Bytes& b) { std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size())); };
    write(root / "TRACKS" / "_EATRAX0.RWS", m.file);
    write(root / "TRACKS" / "_eatrax1.rws", m.file);
    write(root / "TRACKS" / "_FEMAIN.RWS", m.file);
    write(root / "ovid" / "movie.rws", m.file);
    CHECK(b3asset::rws::check_streams(root).empty());
    fs::remove(root / "TRACKS" / "_FEMAIN.RWS");
    Bytes bad = m.file;
    set32(bad, m.desc + 0x20, 0);
    write(root / "ovid" / "movie.rws", bad);
    auto got = b3asset::rws::check_streams(root);
    CHECK(got.size() == 2 && got[0].file == "TRACKS/_FEMAIN.RWS" && got[0].missing && got[0].from_mod.empty() && !got[0].stops);   // (plays on)
    CHECK(got.size() == 2 && got[1].file == "OVID/MOVIE.RWS" && !got[1].missing && got[1].why == "its block size is 0" && got[1].stops);
    // which missing files stop it (the game waits for them at boot), which it plays on without
    fs::remove(root / "TRACKS" / "_EATRAX0.RWS");
    fs::rename(root / "TRACKS" / "_eatrax1.rws", root / "eatrax1.keep");
    got = b3asset::rws::check_streams(root);
    CHECK(got.size() == 4 && got[0].file == "TRACKS/_EATRAX0.RWS" && !got[0].stops && got[1].file == "TRACKS/_EATRAX1.RWS" && got[1].stops);
    fs::rename(root / "eatrax1.keep", root / "TRACKS" / "_eatrax1.rws");
    write(root / "TRACKS" / "_EATRAX0.RWS", m.file);
    {   // a file a few bytes short of its chunk sizes: a note, not a stop
        Bytes short_one(m.file.begin(), m.file.end() - 5);
        write(root / "TRACKS" / "_EATRAX0.RWS", short_one);
        got = b3asset::rws::check_streams(root);
        CHECK(got.size() == 3 && got[0].file == "TRACKS/_EATRAX0.RWS" && !got[0].stops && got[0].why == "cut short (the stream chunk runs past the file's end)");
        write(root / "TRACKS" / "_EATRAX0.RWS", m.file);
    }
    // a mod's file stands in: a good one hides the disc's damage, a bad one is named as the mod's
    write(root / "mod_movie.rws", m.file);
    write(root / "mod_femain.rws", bad);
    got = b3asset::rws::check_streams(root, [&](const std::string& key) {
        return key == "OVID/MOVIE.RWS" ? root / "mod_movie.rws" : key == "TRACKS/_FEMAIN.RWS" ? root / "mod_femain.rws" : fs::path();
    });
    CHECK(got.size() == 1 && got[0].file == "TRACKS/_FEMAIN.RWS" && !got[0].missing && got[0].from_mod == root / "mod_femain.rws");
    fs::remove_all(root);
}

// B3_TEST_RWS: real discs (folders, images): every stream file passes, the start's streams are there; the time taken
TEST(real_discs) {
    const char* e = std::getenv("B3_TEST_RWS");
    if (!e || !*e) { t::skip("B3_TEST_RWS not set (a disc folder or image, ';' between several)"); return; }
    std::string all = e;
    for (std::size_t at = 0; at <= all.size();) {
        std::size_t end = all.find(';', at);
        if (end == std::string::npos) end = all.size();
        const fs::path game = all.substr(at, end - at);
        at = end + 1;
        if (game.empty()) continue;
        // (the first call opens an image -- its tree read once per process, as the launcher's game check has done by
        // then -- and lists the folders; the second is what the check itself adds)
        b3asset::disc::is_dir(game);
        const auto t0 = std::chrono::steady_clock::now();
        auto got = b3asset::rws::check_streams(game);
        const auto t1 = std::chrono::steady_clock::now();
        got = b3asset::rws::check_streams(game);
        const double first = std::chrono::duration<double, std::milli>(t1 - t0).count();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        for (const auto& p : got) std::printf("    %s: %s: %s\n", game.string().c_str(), p.file.c_str(), p.why.c_str());
        CHECK(got.empty());
        int streams = 0, others = 0, bad = 0;
        std::vector<fs::path> dirs{game};
        while (!dirs.empty()) {
            const fs::path d = dirs.back();
            dirs.pop_back();
            for (const auto& en : b3asset::disc::list_dir(d)) {
                if (en.dir) { dirs.push_back(en.path); continue; }
                std::string n = en.name;
                for (char& c : n) c = char(std::toupper(static_cast<unsigned char>(c)));
                if (n.size() < 4 || n.compare(n.size() - 4, 4, ".RWS") != 0) continue;
                b3asset::disc::File f;
                CHECK(f.open(en.path));
                std::vector<std::uint8_t> b(static_cast<std::size_t>(std::min<std::uint64_t>(f.size(), b3asset::rws::kFirstRead)));
                CHECK(f.read_at(0, b.data(), b.size()) == std::int64_t(b.size()));
                std::uint32_t id = 0;
                if (b.size() >= 4) std::memcpy(&id, b.data(), 4);
                if (id != 0x80D) { ++others; continue; }
                const std::size_t want = b3asset::rws::header_bytes(b.data(), b.size());
                if (want > b.size()) { b.resize(want); f.read_at(0, b.data(), b.size()); }
                const std::string why = stream_problem(b.data(), b.size(), f.size());
                if (!why.empty()) { ++bad; std::printf("    %s: %s\n", en.path.string().c_str(), why.c_str()); }
                ++streams;
            }
        }
        CHECK(bad == 0 && streams > 0);
        std::printf("    %s: the start's streams checked in %.1f ms (%.1f ms the first time); %d stream files whole, %d other .RWS (not streams)\n",
                    game.string().c_str(), ms, first, streams, others);
    }
}

TEST_MAIN("test_rwsheader")
