// src/native/read_ahead.h (discahead, 2026-12-16; Nova's stutter 2: a ~100 ms stall every ~7 s on Windows' Balanced
// plan, gone on High performance -- a stream's read after the drive went to sleep, an SSD's power states under
// Balanced): a file the game reads in sequence has its next block read on a worker before the game asks.
//
// The game's disc reads are synchronous on its own path: RW Audio's IOP file reads (platform_disc.cpp: the EA Trax
// songs, the DJ, the sound banks) and the GtFileSystem drive (platform_gtfs.cpp: the movies, the tracks, every other
// file). A ReadAhead per open file: a read that starts where the last one ended (the second read on) is served from the
// block a worker read ahead -- a copy from memory -- and asks for the next block (kMin .. kMax, eight reads' worth --
// sixteen since streamslow: a window that grows at its end and drops what was read); one the worker is reading now waits
// for it (the wait it would have had); any other read (the first, a jump, a big one) is the caller's read in place, as before. The bytes are the
// file's either way: only when the disc is read changes (the game's runs, the golden, the same). A read over kSlowMs is
// logged once per file (which path took it). B3_DISC_AHEAD=0: off. spawnsafe: a refused worker, no read-ahead then.
//
// streamslow (2026-12-24: the rematch ROOM's 895 ms frame; the race's music re-opens its file every few seconds and
// read its header and two blocks in place each time, on the game's thread): the state is the file's, kept for the next
// opener after a close (the 16 files read last): a re-open's header (its first read at 0, up to kHead), the first read
// at each of the last 4 places read out of sequence (a song's start, which the re-open goes back to) and the block held
// come from memory, in sequence or not. The worker reads its block 64 KB at a time and publishes each piece, so a
// read waits for its own bytes, not the whole block. What is said is what happened: how long the game waited (for the
// read ahead, or for a read in place), or that a read ahead was slow; at most once a second for a file.
// Memory, at the very worst: 16 files, each its header (64 KB), 4 seek places (64 KB each) and its window (two blocks of
// kMax: 4 MB) -- 16 x 4.3 = 69 MB -- and the streams' warm starts, 32 MB in all (the EA Trax files' song starts, 2.8 MB
// each, the front end movie's first 2 MB): 101 MB; ~15 MB in a race. A file is known by its path as opened (a mod's file
// is its own path: the mod set is fixed for a run -- native_play sets the overlay at its start (again there when it leaves
// out a code mod), before the game runs -- and the custom soundtrack does not read through here), its size and its last change (a file replaced in place
// is another file; a file in an image: the image's; a replacement of the same size that also keeps the old file's
// modification time -- a copy that preserves timestamps -- is not told apart: that would take a read of the file at the
// re-open, on the game's thread). The kept state holds no file open while no reader has it (the
// last reader's close lets the handle go: Windows lets the player replace or delete the file, or remove its drive; the
// next reader opens it again); a worker reads with its own copy of the handle. The exit does not wait for a slow read
// ahead (the worker is detached; what it touches is its own or never freed).
// B3NATIVE_TEST_SLOW_READ=<file>:<n>:<ms> (a check): that file's n-th read from the disc takes <ms> longer.
// B3NATIVE_DISC_TRACE=<file>: each of its reads and how it was served.
#ifndef B3_NATIVE_READ_AHEAD_H
#define B3_NATIVE_READ_AHEAD_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "b3asset/discfs.h"

namespace b3native::platform::disc {

class ReadAhead {
public:
    static constexpr std::size_t kMin = 64 * 1024, kMax = 2 * 1024 * 1024;   // (streamslow: 16 reads' worth, up to 2 MB: a
                                                                              // movie's 0.67 MB/s held 0.75 .. 1.5 s ahead)
    static constexpr std::size_t kBig = kMax / 4;   // a read larger than this is not read ahead (a load's bulk read)
    static constexpr double kSlowMs = 50.0;

    // `n` bytes at `pos` (all inside `f`, `size` bytes, `name` for the log) into `dst`: from the block read ahead when this
    // read follows the last one, else direct(pos, dst, n) -- the caller's read in place (its retries, its fatal error)
    void read(const b3asset::disc::File& f, const std::string& name, std::uint64_t size, std::uint64_t pos, void* dst, std::size_t n,
              const std::function<void(std::uint64_t, void*, std::size_t)>& direct);
    std::uint64_t hits() const;     // reads in sequence served from the block read ahead
    std::uint64_t misses() const;   // reads in sequence read in place (the block did not hold them)
    std::uint64_t reopened() const { return reopened_; }   // streamslow: reads not in sequence served from memory (a re-open's)
    // "disc: <name>: <n> reads in sequence, <h> from the read-ahead" when 64 or more were in sequence ("": fewer)
    std::string report(const std::string& name) const;

    // streamslow: a stream the game will open (the EA Trax files: at the race's start, a song's start right after the
    // header) has its header and its segments' starts read now on a worker, for the reads to come
    // `lead` > 0: a file read from its start (a movie): its first `lead` bytes instead
    static void warm(const b3asset::disc::File& f, const std::string& name, std::uint64_t size, std::uint64_t lead = 0);
    static bool enabled();            // B3_DISC_AHEAD (not 0), unless set_enabled
    static void set_enabled(int on);  // tests: 1 on, 0 off, -1 the variable again

    static constexpr std::size_t kHead = 64 * 1024;   // streamslow: a first read at 0 up to this size is kept (the header)

    ReadAhead() = default;
    ~ReadAhead();
    ReadAhead(const ReadAhead& o);
    ReadAhead& operator=(const ReadAhead& o);
    ReadAhead(ReadAhead&& o) noexcept;
    ReadAhead& operator=(ReadAhead&& o) noexcept;

    struct State;
private:
    void release();
    std::shared_ptr<State> st_;      // (the file's: shared with the worker and the next opener -- it outlives a close)
    std::uint64_t last_end_ = ~0ull;
    std::uint64_t hits_ = 0, misses_ = 0, reopened_ = 0;   // (this reader's: in sequence from memory / in place; not in sequence from memory)
};

}  // namespace b3native::platform::disc

#endif
