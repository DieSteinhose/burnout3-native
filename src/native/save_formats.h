// save_formats.h -- the port's own save file (.sav) and the PS2 / PCSX2 save formats it imports (remaster-features
// §8, §5 "PS2 save import"): a PS2 memory card image read through its own filesystem (PCSX2 .ps2, with or without the
// per-page ECC area; also the native card's image after the game wrote to it), EMS / uLaunchELF .psu, Action Replay
// MAX .max (LZARI), and PCSX2 folder memory cards. Standard library only, no guest or platform state (tests:
// tests/test_save_formats.cpp, on synthetic images built there).
//
// The .sav container (one per profile, little endian, version 1):
//   +0  "B3PSAVE1" magic (8 bytes)      +8  u32 version (1)      +12 u32 payload size
//   +16 payload: u32 directory count, then per directory
//         name (u8 length + bytes), u16 mode, created (8), modified (8), u32 file count, then per file
//         name (u8 length + bytes), u16 mode, created (8), modified (8), u32 size, the bytes
//       a time is the card's 8 bytes: 0, second, minute, hour, day, month, year (u16), JST as the console keeps it
//   end u32 CRC-32 (IEEE 802.3, as zlib's crc32) of everything before it
// It holds the card's save directories as the game left them (normally one, BASLUS-21050: icon.sys, view.ico and the
// 61,772-byte save), so loading it builds the same card image the game wrote.
#ifndef B3NATIVE_SAVE_FORMATS_H
#define B3NATIVE_SAVE_FORMATS_H

#include "save_card.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace b3native::save {

// The game's save directory (CMemoryCardFileBase::mgpacDirName, "BASLUS-21050" at 0x4CEB30) [C ELF / func_003FDF90].
inline constexpr const char* kGameSaveDirectory = "BASLUS-21050";

// saveconv (1.6.0): the game's save under each release's name -- the folder and its main file are named after the
// release's serial; the save itself (61,772 bytes, version 0x10, the checksum, three profiles) is the same in every
// one [C seven sample saves: 4 x BESLES-52584, 2 x BESLES-52585, 1 x BISLPM-65719, each the US layout byte for byte;
// the port's own 100% test save is a BESLES-52585 save renamed]. An import takes any of them as this game's save.
struct GameRelease {
    const char* folder;           // "BESLES-52585"
    const char* what;             // for messages: "A European save"
    const char* shown = nullptr;  // in messages instead of the folder; "": nothing (no bracket); null: the folder
};
inline constexpr GameRelease kGameReleases[] = {
    {"BASLUS-21050", "A US save"},
    {"BESLES-52584", "A European save"},   // English, Spanish, Dutch, Swedish
    {"BESLES-52585", "A European save"},   // French, German, Italian
    {"BISLPM-65719", "A Japanese save"},
    {"BKSLKA-25206", "A Korean save"},   // krdisc [C the SLKA_252.06 program's save directory]
    {"4541005B", "An Xbox or Takedawn save", ""},   // xboxsave: profile files converted (read_any), under the Xbox title id
};

// ---- xboxsave: the Xbox game's profile files (issue #27) ----
// The Xbox game (title id 4541005B) keeps each of its three profiles as a save game of its own ("Profile 1" to
// "Profile 3": SaveMeta.xbx "Name=Profile N"), one file of 0xEA00 bytes, little endian [C a sample Xbox save and
// default.xbe's load check (version, then the sum, then the signature)]:
//   +0x0000 .. +0xE374  as the PS2 save (save_stats.h): u32 version 0x10, the record tables, the options block
//   +0xE374 one CB3Profile (0x49C bytes; +0 its save stamp, seconds since 2000, written at each save)
//   +0xE810 u32 checksum: the 32-bit sum of the 0x3A04 words before it
//   +0xE814 zero padding, +0xE9EC a 20-byte signature made by the console (not read: it cannot be checked off it)
// Other PC versions built on the Xbox game keep the same file (Profile_1, Profile_2, ...).
inline constexpr const char* kXboxRelease = "4541005B";
inline constexpr std::size_t kXboxProfileBytes = 0xEA00, kXboxChecksumOffset = 0xE810;
inline constexpr std::size_t kXboxMinBytes = kXboxChecksumOffset + 4;   // a file cut after its checksum is taken too
inline constexpr int kXboxMaxProfiles = 3;                              // the game's save holds three
// An Xbox profile file: kXboxMinBytes to kXboxProfileBytes bytes, version 0x10, its checksum right.
bool is_xbox_profile(const std::uint8_t* b, std::size_t n);
// The game's save file (61,772 bytes) from 1 to 3 Xbox profile files: the record tables and options of the newest (the
// profile's save stamp), the profiles in slots 0.. in the order given, the other slots empty as the game's own profile
// reset leaves one (func_0013C620), the checksum.
std::vector<std::uint8_t> game_save_from_xbox(const std::vector<std::vector<std::uint8_t>>& profiles);
// An Xbox profile file's place: N of SaveMeta.xbx's "Name=Profile N" (`meta`, the file beside it; empty when none), else
// of "Profile N" / "Profile_N" in the file's name; 0 when neither says.
int xbox_profile_number(const std::string& file_name, const std::vector<std::uint8_t>& meta);

// A .zip's files for read_any (an Xbox save folder zipped): set by the programs that link a zip reader (b3mod/archive.h:
// the launcher, native_play). Files only, each at most `max_file` bytes (larger ones left out). Without one a .zip is
// refused, asking for it to be unzipped first.
struct ArchiveFile {
    std::string name;                 // '/' separated, as stored
    std::vector<std::uint8_t> bytes;
};
using ArchiveReader = bool (*)(const std::filesystem::path& zip, std::uint64_t max_file, std::vector<ArchiveFile>& out,
                               std::string* why);
void set_archive_reader(ArchiveReader reader);

using Bytes = std::vector<std::uint8_t>;
using Directories = std::vector<CardSaveDirectory>;

std::uint32_t crc32(const std::uint8_t* data, std::size_t size, std::uint32_t crc = 0);

// ---- .sav ----
Bytes write_sav(const Directories& dirs);
std::optional<Directories> read_sav(const Bytes& bytes, std::string* error = nullptr);
std::optional<Directories> read_sav_file(const std::filesystem::path& p, std::string* error = nullptr);
// Written beside as "<p>.tmp", then renamed over p (a crash leaves the old file).
bool write_sav_file(const std::filesystem::path& p, const Directories& dirs, std::string* error = nullptr);

// ---- a PS2 memory card's filesystem ----
// Every save directory of the root (files only; a directory inside a save is skipped). `bytes`: raw pages (512 a page,
// the native card's and the older folder form) or pages with their 16-byte spare area (528 a page, PCSX2's .ps2), told apart by
// the size against the superblock's geometry. nullopt (and *error) for no card filesystem or a broken chain.
std::optional<Directories> read_card_image(const std::uint8_t* bytes, std::size_t size, std::string* error = nullptr);

// ---- single-save exports ----
std::optional<CardSaveDirectory> read_psu(const Bytes& bytes, std::string* error = nullptr);
Bytes write_psu(const CardSaveDirectory& dir);
std::optional<CardSaveDirectory> read_max(const Bytes& bytes, std::string* error = nullptr);
// saveconv: SharkPort / X-Port saves (.sps, .xps): u32 13 "SharkPortSave", u32 0, three u32-length strings (title,
// date, comment), u32 the size of what follows, then the folder's entry and its files' entries, each a header (u16 its
// length, 0xFA; +2 name[64]; +66 u32 size (the folder: its entry count, "." and ".." included); +78 the mode, big
// endian; +82 created, +90 modified, the card's 8 bytes) and a file's bytes after its header. Uncompressed.
std::optional<CardSaveDirectory> read_xps(const Bytes& bytes, std::string* error = nullptr);
// read_max's second half: the directory `name`'s `count` files from the unpacked stream ({u32 size, name (32), bytes,
// padded so the next record + 8 is 16-aligned} each). nullopt (and *error) when the stream ends before them.
std::optional<CardSaveDirectory> read_max_files(const Bytes& unpacked, std::uint32_t count, const std::string& name,
                                                std::string* error = nullptr);
// Okumura's LZARI as AR MAX uses it (N 4096, F 60, threshold 2): `out_size` bytes from `in`; nullopt when `in` ends
// too early (more than a few zero bits past its end would be needed).
std::optional<Bytes> lzari_decode(const std::uint8_t* in, std::size_t size, std::size_t out_size);

// What a message shows in brackets for a save folder's name: its release's `shown` ("" for the Xbox: no bracket), else
// the name itself (a serial)
std::string release_shown(const std::string& folder);

// ---- xboxsave: Xbox profiles found on this computer ----
// An Xbox profile file in a folder (read only): its file, the save's name in SaveMeta.xbx beside it ("Profile 1"; empty
// when there is none) and the player's name in the profile (UTF-8), in Profile N order.
struct XboxProfileFound {
    std::filesystem::path file;
    std::string save_name, player;
};
std::vector<XboxProfileFound> xbox_profiles_in(const std::filesystem::path& folder);
// The folders a PC version built on the Xbox game keeps its saves in, in the Xbox layout (UDATA/4541005b/<save id>/
// "Profile N"): %APPDATA%\Takedawn\UDATA\4541005b on Windows; elsewhere the same folder inside an obvious Wine prefix
// ($WINEPREFIX, ~/.wine: drive_c/users/<user>/AppData/Roaming or "Application Data") or a Steam Proton prefix
// (<Steam>/steamapps/compatdata/<id>/pfx/drive_c/users/steamuser/AppData/Roaming). `existing`: only folders there.
struct XboxSaveHomes {
    std::filesystem::path appdata;              // Windows: %APPDATA%
    std::filesystem::path home;                 // the user's home folder
    std::filesystem::path wineprefix;           // $WINEPREFIX
    std::string user;                           // the user's name ($USER), for a Wine prefix's users folder
};
std::vector<std::filesystem::path> takedawn_save_folders(const XboxSaveHomes& h, bool windows, bool existing = true);

// ---- xboxsave: the save's icon files ----
// The game calls a save folder without its icon.sys and view.ico corrupt ("Corrupt data found ... Continue anyway?",
// message 206), and a converted Xbox save comes without them. They are what the game writes into every save it makes
// [C the port's own saves, the game's writes]: icon.sys built in code (the PS2 icon.sys layout: the title "Burnout 3" in
// full-width Shift-JIS, one light from (-1, -1, -1), white lights, ambient 0.5, the icon view.ico), and view.ico a copy
// of the disc's DATA/SAVEICON.ICN.
Bytes game_icon_sys();
inline constexpr const char* kSaveIconOnDisc = "DATA/SAVEICON.ICN";
// A file of the game's disc (its path as kSaveIconOnDisc), for view.ico: set by native_play (platform_disc). None set:
// the icons are not added.
using DiscReader = bool (*)(const std::string& disc_path, Bytes& out);
void set_disc_reader(DiscReader reader);
// The game's save directory (kGameSaveDirectory) given icon.sys and view.ico when it has its save file but lacks them
// (times and mode of the save file). True when nothing was missing or both were added; false (*why) when view.ico is
// needed and the disc file cannot be read.
bool complete_game_save_icons(Directories& dirs, std::string* why = nullptr);

// ---- import ----
// The save directories a file or folder holds: .sav, .psu, .max, a card image (.ps2 / .mcd / .bin, any name: by its
// superblock), a PCSX2 folder memory card (a folder with _pcsx2_superblock or save folders), or one save folder; a
// folder card's _pcsx2_superblock (a save folder's _pcsx2_index) stands for its folder.
std::optional<Directories> read_any(const std::filesystem::path& p, std::string* error = nullptr);
// The game's save (kGameSaveDirectory) among them, alone; nullopt (and *error) when there is none. saveconv: another
// release's (kGameReleases: European, Japanese) when there is no US one, its folder and its main file renamed
// kGameSaveDirectory (their bytes as they are); `release` (optional) gets the folder's name as it was.
std::optional<Directories> game_save(const Directories& dirs, std::string* error = nullptr, std::string* release = nullptr);
// The kGameReleases entry of a save folder's name; nullptr for any other
const GameRelease* game_release(const std::string& folder);
// saveflow: the game's own load check on its save file [C func_00421700; the layout in save_stats.h]: the
// kGameSaveDirectory file is 61,772 bytes, version 0x10, and its checksum (the 32-bit sum of the words before +0xF148)
// matches. A save that fails it the game calls corrupt ("Please delete the corrupt data using the console's browser",
// which the port has no way to do). False (and *why) when `game` (game_save's) fails it.
bool game_save_intact(const Directories& game, std::string* why = nullptr);

}  // namespace b3native::save

#endif
