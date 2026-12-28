// save_tool -- the port's save files from the command line (save1, remaster-features §8; src/native/save_store.h):
//
//   save_tool info <file or folder>                 what a .sav / .psu / .max / .ps2 card / folder card holds (and
//                                                   whether the game's own check takes its save: saveflow)
//   save_tool import <from> [--saves DIR] [--slot N] the Burnout 3 save in <from> becomes profile N's .sav (old: .bak)
//   save_tool export <to.sav> [--saves DIR] [--slot N] profile N (its .sav, or an older profile-N folder) as a .sav
//   save_tool stats [<file or folder>]              the game's own stats in a save and the local achievements from
//                                                   them (save_stats.h; read only); no file: profile N's
//   save_tool where                                 the user's saves folder
//   save_tool board <name> [--saves DIR] [--slot N]  records3 (checks): a records board made from profile N's own
//                                                   records tables (its game save's +0x0004; records_board.h), written to
//                                                   records/<N>/<name>.b3rec beside it (race_check SCENARIO=ddboards:
//                                                   a card with no board gets one, so the check always shows one)
//
// --saves defaults to $B3NATIVE_SAVES_ROOT, else the folder chosen in the launcher (chosen_saves_root), else the user's
// folder (default_saves_root); --slot to active-slot.txt's.
#include "save_stats.h"
#include "b3port/fileio.h"   // fsrobust
#include "save_store.h"
#include "../../tools/native/records_board.h"   // records3: board_encode

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace b3native::save;
namespace fs = std::filesystem;

namespace {

int usage() {
    std::fprintf(stderr, "usage: save_tool info <file|folder> | import <from> [--saves DIR] [--slot N] | "
                         "export <to.sav> [--saves DIR] [--slot N] | stats [<file|folder>] [--saves DIR] [--slot N] | "
                         "music <file|folder> | board <name> [--saves DIR] [--slot N] | where\n");
    return 2;
}

void print(const Directories& dirs) {
    for (const auto& d : dirs) {
        std::printf("%s  (%04u-%02u-%02u %02u:%02u:%02u, %zu files)\n", d.name.c_str(), d.modified.year, d.modified.month,
                    d.modified.day, d.modified.hour, d.modified.minute, d.modified.second, d.files.size());
        for (const auto& f : d.files)
            std::printf("  %-32s %8zu bytes  crc32 %08x\n", f.name.c_str(), f.content.size(), crc32(f.content.data(), f.content.size()));
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string cmd = argv[1];
    fs::path saves;
    if (const auto e = b3io::getenv("B3NATIVE_SAVES_ROOT")) saves = *e;   // fsrobust: UTF-8
    else if (const fs::path c = chosen_saves_root(user_data_dir()); !c.empty()) saves = c;   // 1.1: the launcher's choice
    else saves = default_saves_root();
    int slot = 0;
    std::string arg;
    for (int i = 2; i < argc; ++i) {
        const std::string s = argv[i];
        if (s == "--saves" && i + 1 < argc) saves = argv[++i];
        else if (s == "--slot" && i + 1 < argc) slot = std::atoi(argv[++i]);
        else if (arg.empty()) arg = s;
        else return usage();
    }
    if (slot == 0) slot = read_active_slot(saves);
    std::string err;
    if (cmd == "where") {
        std::printf("%s\n", saves.string().c_str());
        return 0;
    }
    if (cmd == "info" && !arg.empty()) {
        auto d = read_any(arg, &err);
        if (!d) { std::fprintf(stderr, "save_tool: %s\n", err.c_str()); return 1; }
        print(*d);
        std::string release;   // saveconv: the release the save is from (another's is renamed on import)
        const auto game = game_save(*d, nullptr, &release);
        std::string why;   // saveflow: the game's own load check (save_formats.h game_save_intact)
        if (!game) std::printf("no Burnout 3 save\n");
        else if (game_save_intact(*game, &why)) std::printf("a Burnout 3 save (intact: the game loads it)\n");
        else std::printf("a Burnout 3 save, DAMAGED: %s (the game would call it corrupt)\n", why.c_str());
        if (game) {
            const GameRelease* r = game_release(release);
            std::printf("release: %s (%s)%s\n", release.c_str(), r ? r->what : "?",
                        release == kGameSaveDirectory ? "" : ": imported as this game's save (folder and file renamed BASLUS-21050, bytes as they are)");
            if (const auto st = decode_game_save(*game, &why))
                for (const ProfileStats& s : *st)
                    std::printf("profile %d: %s, %u Burnout points, %u golds of 173\n", s.index + 1, s.name.c_str(), s.burnout_points,
                                unsigned(s.all().gold));
            std::printf("converts: %s\n", game_save_intact(*game) ? "yes" : "no (damaged)");
        }
        return 0;
    }
    if (cmd == "music" && !arg.empty()) {   // eatrax1: the save's song fields (each must be a disc song: 0..43, or 0xFF)
        auto d = read_any(arg, &err);
        auto game = d ? game_save(*d, &err) : std::nullopt;
        if (!game) { std::fprintf(stderr, "save_tool: %s\n", err.c_str()); return 1; }
        for (const CardSaveDirectory& dir : *game)
            for (const CardFile& f : dir.files) {
                if (f.name != kGameSaveDirectory || f.content.size() != kGameSaveBytes) continue;
                const std::uint8_t* b = f.content.data();
                std::printf("last song %u\nsong bits", unsigned(b[kLastSongOffset]));
                for (std::size_t k = 0; k < kSongBits; ++k) std::printf(" %u", unsigned(b[kOptionsOffset + k]));
                std::printf("\n");
                return 0;
            }
        std::fprintf(stderr, "save_tool: no game save in %s\n", arg.c_str());
        return 1;
    }
    if (cmd == "board" && !arg.empty()) {   // records3 (checks)
        for (const char c : arg)
            if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')) return usage();
        auto p = load_profile(saves, slot, &err);
        if (p && p->source == ProfileSource::kNone) { std::fprintf(stderr, "save_tool: profile %d is empty\n", slot); return 1; }
        if (!p || !decode_game_save(p->dirs, &err)) { std::fprintf(stderr, "save_tool: %s\n", err.c_str()); return 1; }
        b3native::Board b;
        if (const auto game = game_save(p->dirs, &err))
            for (const CardSaveDirectory& d : *game)
                for (const CardFile& f : d.files)
                    if (f.name == kGameSaveDirectory && f.content.size() >= 4 + b3native::kBoardTablesBytes)
                        b.tables.assign(f.content.begin() + 4, f.content.begin() + 4 + b3native::kBoardTablesBytes);
        if (b.tables.size() != b3native::kBoardTablesBytes) { std::fprintf(stderr, "save_tool: no records tables in profile %d\n", slot); return 1; }
        const int n = slot > 0 ? slot : read_active_slot(saves);
        const fs::path dir = saves / "records" / std::to_string(n);
        std::error_code ec;
        fs::create_directories(dir, ec);
        const fs::path file = dir / (arg + ".b3rec");
        if (fs::exists(file, ec)) { std::fprintf(stderr, "save_tool: %s is there already (left as it is)\n", file.string().c_str()); return 1; }
        const std::vector<std::uint8_t> bytes = b3native::board_encode(b);
        std::FILE* out = std::fopen(file.string().c_str(), "wb");
        if (!out || std::fwrite(bytes.data(), 1, bytes.size(), out) != bytes.size()) { if (out) std::fclose(out); std::fprintf(stderr, "save_tool: cannot write %s\n", file.string().c_str()); return 1; }
        std::fclose(out);
        std::printf("board %s written from profile %d's records (%s)\n", arg.c_str(), n, file.string().c_str());
        return 0;
    }
    if (cmd == "stats") {
        std::optional<std::vector<ProfileStats>> st;
        if (!arg.empty()) {
            st = read_profile_stats(arg, &err);
        } else {
            auto p = load_profile(saves, slot, &err);
            if (p && p->source == ProfileSource::kNone) { std::fprintf(stderr, "save_tool: profile %d is empty\n", slot); return 1; }
            if (p) st = decode_game_save(p->dirs, &err);
        }
        if (!st) { std::fprintf(stderr, "save_tool: %s\n", err.c_str()); return 1; }
        std::fputs(format_stats(*st).c_str(), stdout);
        return 0;
    }
    if (cmd == "import" && !arg.empty()) {
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        std::string release;   // saveconv: another release's save, renamed
        if (!import_profile(saves, slot, arg, now, &err, &release)) { std::fprintf(stderr, "save_tool: %s\n", err.c_str()); return 1; }
        std::printf("imported %s as %s%s\n", arg.c_str(), profile_file(saves, slot).string().c_str(),
                    release == kGameSaveDirectory ? "" : (" (from " + release + ", renamed " + kGameSaveDirectory + ")").c_str());
        return 0;
    }
    if (cmd == "export" && !arg.empty()) {
        auto p = load_profile(saves, slot, &err);
        if (!p) { std::fprintf(stderr, "save_tool: %s\n", err.c_str()); return 1; }
        auto game = game_save(p->dirs, &err);
        if (!game) { std::fprintf(stderr, "save_tool: profile %d: %s\n", slot, err.c_str()); return 1; }
        if (!write_sav_file(arg, *game, &err)) { std::fprintf(stderr, "save_tool: %s\n", err.c_str()); return 1; }
        std::printf("exported profile %d to %s\n", slot, arg.c_str());
        return 0;
    }
    return usage();
}
