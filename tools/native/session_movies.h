// session_movies.h -- eu2p (two-player US + European): the films the two copies of a session would play at different
// lengths. A disc's films differ by release and language (the European discs' attract film and race training in the
// disc's language, OVID/FRENCH30.M2V for the game's ENGLIS30; the PAL INTRO2.M2V): the game waits for a film to end,
// so a longer one moves every later game tick to later VBlanks on that copy, and the two players' inputs then land on
// different game states. Each copy tells the other the size of every film it would play (the game's names, resolved
// as its disc layer serves them: "info.movies"); a film whose file differs between the two is ended as soon as it
// starts on both (CGtVideoDecoder::Abort, as the movie skip's: movie_skip.h), at the same game state, so the two
// stay together. Films that are the same play as they are.
#ifndef B3NATIVE_SESSION_MOVIES_H
#define B3NATIVE_SESSION_MOVIES_H

#include "b3asset/discfs.h"
#include "b3port/fileio.h"
#include "platform_disc.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace b3native::session_movies {

// the films the game prepares (the US disc's OVID folder) and the boot's DATA/INTRO2.M2V
inline constexpr const char* kNames[] = {
    "DATA/INTRO2.M2V", "OVID/COMPLOCK.M2V", "OVID/COUNLOCK.M2V", "OVID/CREDITS.M2V", "OVID/CRI_RW30.M2V", "OVID/CRSHHD01.M2V", "OVID/CRSHHD02.M2V", "OVID/CRSHHD03.M2V", "OVID/CRSHHD04.M2V", "OVID/CRSHHD05.M2V", "OVID/CRSHHD06.M2V", "OVID/CRSHHD07.M2V", "OVID/CRSHHD08.M2V", "OVID/CRSHHD09.M2V", "OVID/CRSHHD10.M2V", "OVID/ENDCRSH.M2V", "OVID/ENDRACE.M2V", "OVID/ENGLIS30.M2V", "OVID/MUUNLOCK.M2V", "OVID/SIGTKD01.M2V", "OVID/SIGTKD02.M2V", "OVID/SIGTKD03.M2V", "OVID/SIGTKD04.M2V", "OVID/SIGTKD05.M2V", "OVID/SIGTKD06.M2V", "OVID/SIGTKD07.M2V", "OVID/SIGTKD08.M2V", "OVID/SIGTKD09.M2V", "OVID/SIGTKD10.M2V", "OVID/SIGTKD11.M2V", "OVID/SIGTKD12.M2V", "OVID/SIGTKD13.M2V", "OVID/SIGTKD14.M2V", "OVID/SIGTKD15.M2V", "OVID/SIGTKD16.M2V", "OVID/SIGTKD17.M2V", "OVID/SIGTKD18.M2V", "OVID/SIGTKD19.M2V", "OVID/SIGTKD20.M2V", "OVID/SPCINV01.M2V", "OVID/SPCINV02.M2V", "OVID/SPCINV03.M2V", "OVID/SPCPST01.M2V", "OVID/SPCPST02.M2V", "OVID/SPCPST03.M2V", "OVID/SPCPST04.M2V", "OVID/SPCPST05.M2V", "OVID/SPCPST06.M2V", "OVID/SPCPST07.M2V", "OVID/SPCPST08.M2V", "OVID/SPCPST09.M2V", "OVID/SPCPST10.M2V", "OVID/SPUNLOCK.M2V", "OVID/SUUNLOCK.M2V", "OVID/TITLES25.M2V", "OVID/TITLES30.M2V", "OVID/TKDTRP01.M2V", "OVID/TKDTRP02.M2V", "OVID/TKDTRP03.M2V", "OVID/TKDTRP04.M2V", "OVID/TRC_ENG.M2V", "OVID/TRD_ENG.M2V", 
};

// per film, 4 hex digits: a fold of its file's size as this copy's disc layer serves it (0000: none)
inline std::string identity() {
    std::string out;
    for (const char* n : kNames) {
        const std::string host = platform::disc::resolve(n);
        const std::int64_t size = host.empty() ? -1 : b3asset::disc::file_size(b3io::u8path(host));
        std::uint32_t h = 0;
        if (size >= 0) {
            std::uint64_t x = static_cast<std::uint64_t>(size) * 0x9E3779B97F4A7C15ull;
            h = static_cast<std::uint32_t>((x >> 48) ^ (x >> 32) ^ (x >> 16) ^ x) & 0xFFFFu;
            if (h == 0) h = 1;
        }
        char b[8];
        std::snprintf(b, sizeof b, "%04x", h);
        out += b;
    }
    return out;
}

// the films (as the game names them: "ovid\\englis30.m2v", lower case) whose files differ between two identities; a
// malformed one counts every film as different
inline std::vector<std::string> differing(const std::string& mine, const std::string& theirs) {
    std::vector<std::string> out;
    const std::size_t n = std::size(kNames);
    const bool ok = mine.size() == 4 * n && theirs.size() == 4 * n;
    for (std::size_t i = 0; i < n; ++i) {
        if (ok && mine.compare(4 * i, 4, theirs, 4 * i, 4) == 0) continue;
        std::string g = kNames[i];
        for (char& c : g) c = c == '/' ? '\\' : (c >= 'A' && c <= 'Z' ? char(c + 32) : c);
        out.push_back(g);
    }
    return out;
}

}  // namespace b3native::session_movies

#endif
