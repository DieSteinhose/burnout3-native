// online_create.h -- CREATE GAME without the game's pages (perf, the online replacement §9.2 item 4, 2026-12-16).
//
// The game makes a game through two option pages and a "creating" page, each entered and drawn: CREATE GAME's options
// page CB3OnlineGameCreateOptionsPage (0x01E9987C: name, password, players, WHO CAN JOIN), the game options page
// (0x01EA0070: mode, region, track, laps, class...), then CB3OnlineGameCreatePage (0x01E9996C: 'gcre', the game
// joined, presence), each led out into CB3OnlineGameCreateState [C 0x003248F0], which sets car select's scene.
// Here none of them is prepared, entered, updated or drawn:
//  - the two option pages' objects are only storage -- the settings block lives in the first (0x01E99880 = its +4),
//    the second keeps the rows our CREATE screen shows (its row table at +8, its lists, its fields +0x6E4..): what
//    their Prepare [C func_00399130, func_003A03B0] and the game options page's row builders [C func_0039E5F0 race,
//    func_0039DE20 road rage, func_0039D900 the crash modes] write into their own objects, done here; what they do
//    to the shared screen components (the background, the prompt bar, the options-select component 0x01E8961C, the
//    prompts 0x01E89800) is not done -- nothing of theirs is on screen;
//  - the creating page's network half [C Prepare__23CB3OnlineGameCreatePage 0x00327310, its Update 0x00326FC0] and
//    the state's steps [C 0x003248F0 events, field_10 1 and 2] are CreateDirect below: the same calls, in the same
//    order, on the same objects (the lobby client 0x01E3CD44, the network manager 0x01E32AE0), then car select's scene.
#ifndef B3NATIVE_ONLINE_CREATE_H
#define B3NATIVE_ONLINE_CREATE_H

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "b3host/call.h"
#include "b3host/host.h"
#include "platform.h"

namespace b3native::online_create {

using b3host::gaddr;
inline constexpr gaddr kCreatePage = 0x01E9987Cu;   // CREATE GAME's options page (its object: the settings block at +4)
inline constexpr gaddr kParams = 0x01E99880u;       // CB3LobbyCreateGameParams for a new game
inline constexpr gaddr kRoomParams = 0x01E99770u;   // the game the player is in (the room's GAME OPTIONS edit it)
inline constexpr gaddr kOptionsPage = 0x01EA0070u;  // the game options page (its object: our CREATE screen's rows)
inline constexpr gaddr kNet = 0x01E32AE0u;          // CB3NetworkManager / CGtNetworkPlayerManager
inline constexpr gaddr kLobby = 0x01E3CD44u;        // the lobby client
inline constexpr gaddr kProfileP = 0x0051BF9Cu;     // the profile pointer
inline constexpr gaddr kTrackList = 0x005196A0u;    // CB3TrackList (+4 the count, +0x408 the ids)
inline constexpr std::uint64_t kCarSelectScene = 0x94414018F8506AFEull;

inline std::uint32_t ld(gaddr a) { return b3host::load<std::uint32_t>(a); }
inline void st(gaddr a, std::uint32_t v) { b3host::store<std::uint32_t>(a, v); }
inline gaddr text(int id) { return b3host::call_guest<std::uint32_t>(0x00271A00u, 0x0051BA44u, id); }   // the string table's text
inline gaddr profile() { return ld(kProfileP) & 0x01FFFFFFu; }

// ---- the game options page's rows [C func_0039E5F0 / 0039DE20 / 0039D900, their data half]
inline void row(gaddr pg, int r, int label, gaddr values, unsigned count, unsigned kind, unsigned greyed, std::uint32_t extra = 0) {
    const gaddr e = pg + 8 + 0x14u * static_cast<unsigned>(r);
    st(e, text(label));
    st(e + 4, 0);
    st(e + 8, values);
    b3host::store<std::uint8_t>(e + 0xC, static_cast<std::uint8_t>(count));
    b3host::store<std::uint8_t>(e + 0xD, static_cast<std::uint8_t>(kind));
    b3host::store<std::uint8_t>(e + 0xE, static_cast<std::uint8_t>(greyed));
    st(e + 0x10, extra);
}
inline unsigned locked(gaddr pg, int mode) {   // [C inl1: row 0's per-mode table, page +0x98]
    return mode < 0 || mode > 5 ? 0u : b3host::load<std::uint8_t>(pg + 0x98 + static_cast<unsigned>(mode));
}
inline void classes(gaddr pg, int mode) {   // the car classes the profile has [C inl2 / inl3; 0x3D4, 0x3D3, then D_004C9B50]
    unsigned n = 0;
    auto add = [&](std::uint32_t id, std::uint32_t v) { st(pg + 0xA0 + 4 * n, id); st(pg + 0xC4 + 4 * n, v); ++n; };
    add(0x3D4, 0);
    add(0x3D3, 1);
    for (int s = 0; s < 7; ++s)
        if (b3host::call_guest<int>(0x0013A6D0u, profile(), s) && (s + 2 != 8 || mode >= 2))
            add(ld(0x004C9B50u + 4u * static_cast<unsigned>(s + 2)), static_cast<std::uint32_t>(s + 2));
    st(pg + 0xE8, n);
}
inline void regions(gaddr pg) {   // Random, then each region with an unlocked track [C inl4]
    st(pg + 0xFC, 3);
    st(pg + 0x10C, 0x2E0);
    unsigned n = 1;
    const std::uint32_t count = ld(kTrackList + 4);
    for (int r = 0; r < 3; ++r)
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::uint64_t id = b3host::load<std::uint64_t>(kTrackList + 0x408 + 8 * i);
            if (!b3host::call_guest<int>(0x0013A760u, profile(), id) || static_cast<int>(b3host::call_guest<std::uint32_t>(0x00251870u, kTrackList, id)) != r) continue;
            st(pg + 0xFC + 4 * n, static_cast<std::uint32_t>(r));
            st(pg + 0x10C + 4 * n, b3host::call_guest<std::uint32_t>(0x003F5D60u, r, 0));
            ++n;
            break;
        }
    st(pg + 0x11C, n);
}
inline void rows_count(gaddr pg, unsigned n) {   // (the cursor kept inside the rows)
    const std::uint16_t c = b3host::load<std::uint16_t>(pg + 4);
    b3host::store<std::uint16_t>(pg + 4, static_cast<std::uint16_t>(c >= n ? n - 1 : c));
    b3host::store<std::uint16_t>(pg + 6, static_cast<std::uint16_t>(n));
}
inline void build(gaddr pg) {
    const int mode = static_cast<int>(ld(pg + 0x6E4));
    const unsigned lk = locked(pg, mode);
    const unsigned laps_n = b3host::load<std::uint16_t>(pg + 0x96) - b3host::load<std::uint16_t>(pg + 0x94);
    if (mode <= 1) {
        regions(pg);
        rows_count(pg, mode == 0 ? 5 : 7);
        row(pg, 0, 718, 0x004C9B30u, 5, 4, 0, pg + 0x98);
        row(pg, 1, 706, pg + 0x10C, ld(pg + 0x11C) & 0xFF, 4, lk);
        const std::uint32_t tracks = ld(pg + 0x210);
        row(pg, 2, 719, pg + 0x1C0, tracks, 4, tracks > 1 ? lk : 1);
        row(pg, 3, 721, pg + 0x94, laps_n, 5, lk);
        classes(pg, mode);
        const std::uint32_t nc = ld(pg + 0xE8) & 0xFF;
        if (mode == 0) {
            row(pg, 4, 723, pg + 0xA0, nc, 4, lk);
        } else {
            row(pg, 4, 724, pg + 0xA0, nc, 4, lk);
            row(pg, 5, 725, pg + 0xA0, nc, 4, lk);
            row(pg, 6, 728, 0, 0, 6, lk);
            if (ld(pg + 0x6F8) >= ld(pg + 0xE8)) st(pg + 0x6F8, 0);
        }
        if (ld(pg + 0x6F4) >= ld(pg + 0xE8)) st(pg + 0x6F4, 0);
        return;
    }
    st(pg + 0x548, 0x2E0);
    b3host::store<std::uint64_t>(pg + 0x218, b3host::call_guest<std::uint64_t>(0x0039EC90u, pg));
    std::uint32_t n = 1;
    for (int i = 0; i < 100; ++i)
        if (b3host::call_guest<int>(0x0013AD70u, profile(), i, 0) == 0) {
            b3host::store<std::uint64_t>(pg + 0x218 + 8 * n, b3host::call_guest<std::uint64_t>(0x003E9520u, i));
            st(pg + 0x548 + 4 * n, b3host::call_guest<std::uint32_t>(0x003E9490u, i, 0));
            ++n;
        }
    st(pg + 0x6E0, n);
    if (ld(pg + 0x6EC) >= n) st(pg + 0x6EC, 0);   // (an index past the junctions: Random, never a stage read past the list)
    rows_count(pg, 4);
    row(pg, 0, 718, 0x004C9B30u, 5, 4, 0, pg + 0x98);
    row(pg, 1, 720, pg + 0x548, n & 0xFF, 4, lk);
    if (mode == 2) row(pg, 2, 722, text(956), 1, 1, 1);
    else row(pg, 2, 722, pg + 0x94, laps_n, 5, lk);
    classes(pg, mode);
    row(pg, 3, 723, pg + 0xA0, ld(pg + 0xE8) & 0xFF, 4, lk);
}

inline void prepare_edit(gaddr pg);
// ---- the game options page's Prepare [C func_003A03B0, its data half] for a new game (fresh: true) or the game the
// player is in (the room's GAME OPTIONS: its rows set from the block)
inline void prepare(gaddr pg, gaddr params, bool fresh) {
    b3host::store<std::uint8_t>(pg + 0xF4, 0);
    st(pg + 0xF0, params);
    int mode = static_cast<int>(ld(params + 0x14));
    st(pg + 0x6F0, ld(params + 0x1C) >> 24);
    st(pg + 0x6FC, ((ld(params + 0x18) >> 16) & 0xFF) == 1 ? 1u : 0u);
    st(pg + 0x6E8, 0);
    st(pg + 0x6EC, 0);
    st(pg + 0x1C0, 0x2E0);
    b3host::store<std::uint64_t>(pg + 0x120, b3host::call_guest<std::uint64_t>(0x0039EF40u, pg));
    st(pg + 0x210, 1);
    b3host::store<std::uint16_t>(pg + 0x94, 1);
    b3host::store<std::uint16_t>(pg + 0x96, 6);
    const int players = static_cast<int>(ld(params + 8));
    b3host::store<std::uint8_t>(pg + 0x98, players >= 7);
    b3host::store<std::uint8_t>(pg + 0x99, players >= 7);
    b3host::store<std::uint8_t>(pg + 0x9A, players != 2);
    b3host::store<std::uint8_t>(pg + 0x9B, players != 2);
    b3host::store<std::uint8_t>(pg + 0x9C, 0);
    if (players >= 7) mode = 4;
    if (players != 2 && static_cast<unsigned>(mode - 2) < 2) mode = 0;
    st(pg + 0x6E4, static_cast<std::uint32_t>(mode));
    b3host::store<std::uint16_t>(pg + 4, 0);
    b3host::store<std::uint16_t>(pg + 6, 5);
    classes(pg, mode);
    st(pg + 0x6F4, 0);
    st(pg + 0x6F8, 0);
    for (std::uint32_t j = 0; j < ld(pg + 0xE8); ++j) {
        const std::uint32_t c = ld(pg + 0xC4 + 4 * j);
        if (c == ((ld(params + 0x1C) >> 8) & 0xFF)) st(pg + 0x6F4, j);
        if (c == ((ld(params + 0x18) >> 8) & 0xFF)) st(pg + 0x6F8, j);
    }
    build(pg);
    if (fresh) {   // [C flagpath: the Random entry picked again]
        st(pg + 0x6EC, 0);
        if (mode <= 1) b3host::store<std::uint64_t>(pg + 0x120, b3host::call_guest<std::uint64_t>(0x0039EF40u, pg));
        else b3host::store<std::uint64_t>(pg + 0x218, b3host::call_guest<std::uint64_t>(0x0039EC90u, pg));
    }
    if (!fresh) prepare_edit(pg);
}

// ---- the room's GAME OPTIONS [C func_003A03B0 with flag 0, func_0039D5C0, their data half]: the region / track / stage
// rows set from the game's block (Random where it was Random: the page's +0x701 / +0x702 from the last CREATE)
inline void track_row_for(gaddr pg, std::uint64_t id) {   // [C func_0039D5C0]: id a track (race modes) or a stage (crash)
    const int mode = static_cast<int>(ld(pg + 0x6E4));
    if (mode <= 1) {
        const std::uint32_t region = b3host::call_guest<std::uint32_t>(0x00251870u, kTrackList, id);
        for (int i = 0; i < 4; ++i)
            if (ld(pg + 0xFC + 4u * static_cast<unsigned>(i)) == region) { st(pg + 0x6E8, static_cast<std::uint32_t>(i)); break; }
        const std::uint32_t want = ld(pg + 0xFC + 4 * ld(pg + 0x6E8));
        std::uint32_t n = 1;
        const std::uint32_t count = ld(kTrackList + 4);
        for (std::uint32_t i = 0; i < count && n < 20; ++i) {
            const std::uint64_t t = b3host::load<std::uint64_t>(0x00519AA8u + 8 * i);
            if (!b3host::call_guest<int>(0x0013A760u, profile(), t) || b3host::call_guest<std::uint32_t>(0x00251870u, kTrackList, t) != want) continue;
            b3host::store<std::uint64_t>(pg + 0x120 + 8 * n, t);
            st(pg + 0x1C0 + 4 * n, b3host::call_guest<std::uint32_t>(0x003EAB10u, b3host::call_guest<std::uint32_t>(0x003EAB90u, t), 0));
            ++n;
        }
        st(pg + 0x210, n);
        const std::uint32_t tracks = n;
        row(pg, 2, 719, pg + 0x1C0, tracks, 4, locked(pg, mode));
        for (std::uint32_t i = 1; i < n; ++i)
            if (b3host::load<std::uint64_t>(pg + 0x120 + 8 * i) == id) { st(pg + 0x6EC, i); break; }
        return;
    }
    const std::uint32_t n = ld(pg + 0x6E0);
    for (std::uint32_t i = 1; i < n; ++i)
        if (b3host::load<std::uint64_t>(pg + 0x218 + 8 * i) == id) { st(pg + 0x6EC, i); break; }
}
inline void prepare_edit(gaddr pg) {
    const gaddr q = ld(pg + 0xF0) & 0x01FFFFFFu;
    const int mode = static_cast<int>(ld(pg + 0x6E4));
    const bool any_region = b3host::load<std::uint8_t>(pg + 0x701) != 0, any_track = b3host::load<std::uint8_t>(pg + 0x702) != 0;
    if (mode <= 1) {
        const std::uint64_t track = std::uint64_t(ld(q + 0xC)) | std::uint64_t(ld(q + 0x20)) << 32;
        if (any_region && any_track) {
            b3host::store<std::uint64_t>(pg + 0x120, b3host::call_guest<std::uint64_t>(0x0039EF40u, pg));
        } else if (any_track) {   // Random in the track's region
            b3host::store<std::uint64_t>(pg + 0x120, b3host::call_guest<std::uint64_t>(0x0039EDB0u, pg,
                b3host::call_guest<std::uint32_t>(0x003EAA60u, b3host::call_guest<std::uint32_t>(0x003EAB90u, track))));
            const std::uint32_t region = b3host::call_guest<std::uint32_t>(0x00251870u, kTrackList, b3host::load<std::uint64_t>(pg + 0x120));
            for (int i = 0; i < 4; ++i)
                if (ld(pg + 0xFC + 4u * static_cast<unsigned>(i)) == region) { st(pg + 0x6E8, static_cast<std::uint32_t>(i)); break; }
        } else {
            track_row_for(pg, track);
        }
    } else if (mode <= 4) {
        if (any_track) b3host::store<std::uint64_t>(pg + 0x218, b3host::call_guest<std::uint64_t>(0x0039EC90u, pg));
        else track_row_for(pg, std::uint64_t(ld(q + 0x24)) | std::uint64_t(ld(q + 0x28)) << 32);
    }
}

// ---- CREATE GAME's options page's Prepare [C func_00399130, its data half] and its Cross [C func_00398DE0]: the
// name (the block's, else the persona's), no password, the players and WHO CAN JOIN as the block has them
inline void prepare_names() {
    const gaddr pg = kCreatePage;
    st(pg + 0xE4, ld(pg + 0x20));
    st(pg + 0xE8, ld(pg + 0xC));
    char name[33] = {};
    const gaddr from = ld(pg + 4) & 0x01FFFFFFu;
    const gaddr src = from ? from : 0x01E94C40u + ld(0x01EA2874u) * 32u + 0xDC3Cu;
    for (int i = 0; i < 32; ++i) name[i] = static_cast<char>(b3host::load<std::uint8_t>(src + static_cast<unsigned>(i)));
    for (int i = 0; i < 32; ++i) b3host::store<std::uint8_t>(pg + 0xAC + static_cast<unsigned>(i), static_cast<std::uint8_t>(name[i]));
    b3host::store<std::uint8_t>(pg + 0xCC, 0);
}
inline void names_continue() {
    const gaddr pg = kCreatePage;
    st(pg + 4, pg + 0xAC);
    st(pg + 8, pg + 0xCC);
    st(pg + 0xC, ld(pg + 0xE8));
    st(pg + 0x20, (ld(pg + 0x20) & ~0xFFu) | (ld(pg + 0xE4) & 0xFFu));
}

// ---- the current menu page released [C ReleaseCurrentMenu 0x0030DD70: the page's release (vtable +0xC, read with no
// test: no page, a crash), no current page, the active components released, the string buffer prepared again] -- the
// one way every online screen of ours lets the game's page go: a page there, released and said (with the caller's why);
// none, nothing (false)
inline bool release_current_page(const char* why) {
    constexpr gaddr kPages = 0x01E90240u;
    const gaddr page = ld(kPages + 0x1F0) & 0x01FFFFFFu;   // (the current page, 0x01E90430)
    if (!page) return false;
    std::fprintf(stderr, "[online-ui] VBlank %llu: the page %08X released (%s)\n", static_cast<unsigned long long>(platform::vblank_count()), page, why);
    b3host::call_guest<void>(0x0030DD70u, kPages);
    return true;
}

// ---- the game made [C CB3OnlineGameCreateState 0x003248F0 (enter, events with field_10 1 and 2),
// CB3OnlineGameCreatePage's Prepare 0x00327310 and Update 0x00326FC0, their network half]
class CreateDirect {
public:
    enum class State { kIdle, kSent, kJoining, kDone, kFailed };
    State state() const { return state_; }
    int error() const { return error_; }
    // CREATE GAME's state entered [C its event 3]: the players cleared, the NAT data reset
    static void enter() {
        b3host::call_guest<void>(0x00236940u, kNet);   // ClearAllPlayers
        b3host::call_guest<void>(0x0026ECC0u, kNet);   // RestNATStatusData
    }
    // the block written (names_continue, the options' fields): the game asked for ('gcre')
    // scratch: guest memory for the calls' buffers (0x400 bytes: +0 the join's parameters, +0x40 the session's, +0x80
    // the presence's texts)
    void start(gaddr scratch) {
        scratch_ = scratch;
        // [C the state, field_10 1: the mode, the track and the stage for the race setup]
        st(0x01E900C0u, ld(kParams + 0x14));
        b3host::store<std::uint64_t>(0x01E90198u, std::uint64_t(ld(kParams + 0xC)) | std::uint64_t(ld(kParams + 0x20)) << 32);
        b3host::store<std::uint64_t>(0x01E901F0u, std::uint64_t(ld(kParams + 0x24)) | std::uint64_t(ld(kParams + 0x28)) << 32);
        // [C the creating page's Prepare, after its screen's parts]
        b3host::call_guest<void>(0x00235D90u, kNet);
        b3host::call_guest<void>(0x0022D3F0u);
        b3host::call_guest<void>(0x00236940u, kNet);   // ClearAllPlayers
        const std::uint32_t f = ld(kParams + 0x18) & ~0xFFu;
        st(kParams + 0x18, f | (b3host::load<std::uint8_t>(0x00665ECEu) ? 20u : 36u));
        st(kParams + 0x2C, 0x0026F150u);   // PlayerListChangedCallback__17CB3NetworkManagerFiPv
        st(kParams + 0x30, kNet);
        st(kParams + 0x34, 0x0026F0F0u);   // PlayerBootedCallback__17CB3NetworkManagerF16ELobbyKickReasonPv
        st(kParams + 0x38, kNet);
        const std::uint64_t t = b3host::load<std::uint64_t>(0x01E90198u), s = b3host::load<std::uint64_t>(0x01E901F0u);
        st(kParams + 0xC, static_cast<std::uint32_t>(t));
        st(kParams + 0x20, static_cast<std::uint32_t>(t >> 32));
        st(kParams + 0x24, static_cast<std::uint32_t>(s));
        st(kParams + 0x28, static_cast<std::uint32_t>(s >> 32));
        b3host::store<std::uint8_t>(0x01E3D596u, 0);
        b3host::vcall<void>(kLobby, 0, 0x34u, kParams);   // the lobby client: create the game
        for (unsigned i = 0; i < 32; ++i)   // (the creating page's copy of the name [C strncpy(this + 0xC, name, 32)]: its presence reads it)
            b3host::store<std::uint8_t>(0x01E9996Cu + 0xC + i, b3host::load<std::uint8_t>((ld(kParams) & 0x01FFFFFFu) + i));
        state_ = State::kSent;
        error_ = 0;
    }
    // once a VBlank [C the creating page's Update]; true once it is over (done or failed)
    bool frame() {
        if (state_ != State::kSent && state_ != State::kJoining) return true;
        const int status = b3host::call_guest<int>(0x00270EB0u, kNet);   // GetLobbyStatus
        if (status == 1) { fail(); return true; }
        if (status != 2) return false;
        if (state_ == State::kSent) {   // the game made: joined (the lobby's player list and kick callbacks)
            const gaddr lp = scratch_;
            st(lp + 0, 0xFFFFFFFFu);
            st(lp + 0xC, ld(0x01E90130u));
            st(lp + 0x10, ld(0x01E90134u));
            st(lp + 0x14, 0);
            st(lp + 8, 0x004C5530u);
            st(lp + 0x18, 0x0026F150u);
            st(lp + 0x1C, kNet);
            st(lp + 0x20, 0x0026F0F0u);
            st(lp + 0x24, kNet);
            b3host::vcall<void>(kLobby, 0, 0x38u, lp);
            state_ = State::kJoining;
            return false;
        }
        if (!b3host::call_guest<int>(0x002351C0u, kNet) || b3host::call_guest<int>(0x002367B0u, kNet) <= -1) return false;   // (in it: our index)
        b3host::call_guest<void>(0x00284F10u, 0x01E7A800u);
        presence();
        // [C the state, field_10 2: the game's id, the session, then car select]
        b3host::call_guest<void>(0x00236A00u, kNet, b3host::vcall<int>(kLobby, 0, 0x68u));   // SetGameID
        b3host::vcall<void>(0x01E3C620u, 0, 0x3Cu);
        b3host::call_guest<void>(0x00235D90u, kNet);
        b3host::call_guest<void>(0x00324E10u, scratch_ + 0x40);
        b3host::call_guest<void>(0x0022D400u, scratch_ + 0x40);
        state_ = State::kDone;
        return true;
    }
private:
    State state_ = State::kIdle;
    int error_ = 0;
    gaddr scratch_ = 0;
    void fail() {   // [C ReportError: the lobby's error; ours shows it, not the game's box]
        error_ = b3host::vcall<int>(kLobby, 0, 0x58u);
        state_ = State::kFailed;
    }
    void presence() {   // [C the creating page's Update: "<name>'s game", the status text, the buddies' presence]
        const gaddr ubuf = scratch_ + 0x80, name = scratch_ + 0x150, status = scratch_ + 0x1C0;   // (100 UTF-16, 100, 100 bytes)
        // (func_00310180 takes the text by reference: the address of a word holding the name's address. The name's own
        //  address made the name's first four letters the pointer: "u0rh" read as 0x68723075, a crash for most names of
        //  four letters or more)
        const gaddr name_ptr = scratch_ + 0x23C;
        st(name_ptr, 0x01E9996Cu + 0xC);
        b3host::call_guest<void>(0x00310180u, ubuf, text(0xC07), name_ptr);
        b3host::call_guest<void>(0x00213CB0u, ubuf, name, 100);
        b3host::call_guest<void>(0x00213CB0u, text(0xC08), status, 100);
        b3host::call_guest<void>(0x0035F0A0u, 0x01E3D390u, name, status, ld(0x004D1B70u + 4u * ld(0x004E2918u)));
        b3host::call_guest<void>(0x003606E0u, 0x01E3D390u, 1, 0);
    }
};

}  // namespace b3native::online_create

#endif
