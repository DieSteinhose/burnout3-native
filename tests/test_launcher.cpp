// The launcher's logic without SDL (src/b3launcher/core.h, spawn.h; remaster-features §8): its ini, the game data
// folder's check and search, the game's command line, the HD pack check, the save files, the last run's words, the
// settings rows' steps, the Music page (its settings and the game's folder scan), the keyboard table, (POSIX)
// starting a program with its output in a log, and (osk1) a text field's cursor, the on-screen keyboard and the folder
// list.
#include "test.h"
#include <set>

#include "../src/b3launcher/core.h"
#include "../src/native/save_stats.h"   // the dates inside the saves
#include "../src/native/save_store.h"
#include "../src/b3launcher/gameart.h"
#include "../src/b3launcher/spawn.h"
#include "iso_writer.h"
#include "chd_writer.h"   // chd1
#include "b3settings/page.h"   // chd1: translate_text
#include "b3settings/i18n.h"   // online: the ONLINE page's words
#include "b3port/user_dir.h"   // portable mode
#include "b3port/game_program.h"   // ghvariant
#include "b3asset/sunflare.h"   // ghvariant: the flare table read from both programs
#include "b3report/gpu_driver.h"   // olddriver
#include "b3settings/i18n.h"   // olddriver
#include "../src/native/save_store.h"
#include "b3asset/language.h"   // discfix

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>
#include <iterator>
#include <thread>
#ifndef _WIN32
#include <unistd.h>   // geteuid
#endif

using namespace b3launcher;

namespace {

const fs::path kTmp = fs::path("build") / "test_launcher_tmp";

fs::path fresh(const std::string& name) {
    const fs::path d = kTmp / name;
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d);
    return d;
}

void touch(const fs::path& p, std::size_t bytes = 1) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    f << std::string(bytes, 'x');
}

// a disc folder with the files the check looks for
void make_disc(const fs::path& d, bool lower = false) {
    auto n = [&](std::string s) {
        if (lower)
            for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    touch(d / n("SLUS_210.50"));
    touch(d / n("SYSTEM.CNF"));
    for (const char* f : {"DATA", "TRACKS", "PVEH", "SOUND", "OVID"}) fs::create_directories(d / n(f));
}

const b3settings::Row* find_row(const b3settings::Content& c, const std::string& label) {
    for (const auto& t : c.tabs)
        for (const auto& r : t.rows)
            if (r.label == label) return &r;
    return nullptr;
}

}  // namespace

// portable mode (1.3.0): launcher.ini's folders inside the launcher's folder written as "<install>/..." and read back
// against it (the file on disk, the program's own folder; and the same text beside the program on another drive); a
// folder outside stays absolute; native_play's reader (save_store.h chosen_saves_root) resolves it the same way
TEST(config_folders_inside_the_install_kept_relative) {
    const fs::path install = b3io::exe_dir();
    CHECK(!install.empty());
    if (install.empty()) return;
    const fs::path dir = fs::path("build") / "test_launcher.install_relative";
    fs::remove_all(dir);
    Config c;
    c.game_dir = utf8_of(install / "game");
    c.saves_dir = utf8_of(install / "appdata" / "native" / "my-saves");
    c.steam_cover = "/home/me/Pictures/cover.png";
    CHECK(save_config(config_file(dir), c));
    std::ifstream f(config_file(dir), std::ios::binary);
    std::stringstream text;
    text << f.rdbuf();
    CHECK(text.str().find("game_dir = <install>/game") != std::string::npos);
    CHECK(text.str().find("saves_dir = <install>/appdata/native/my-saves") != std::string::npos);
    CHECK(text.str().find("/home/me/Pictures/cover.png") != std::string::npos);
    Config back;
    CHECK(load_config(config_file(dir), back) && back == c);
    CHECK(b3native::save::chosen_saves_root(dir) == install / "appdata" / "native" / "my-saves");
    Config other = config_from_ini(text.str());
    config_paths_from_install(other, "/run/media/other/B3");
    CHECK(fs::path(other.game_dir) == fs::path("/run/media/other/B3/game") && other.steam_cover == c.steam_cover);
    fs::remove_all(dir);
}

// eusw (1.6.0): a language importer's European disc -- moved onto once, from the US disc, while recorded and there; an
// import from before 1.6 (none recorded) told once; a disc chosen by hand settles it
TEST(european_disc_switch) {
    Config c;
    CHECK(decide_disc_switch(c, "US", false, false) == DiscSwitch::kNone);              // nothing imported
    CHECK(decide_disc_switch(c, "US", false, true) == DiscSwitch::kNoteImported);       // imported before 1.6: told
    CHECK(decide_disc_switch(c, "EU", false, true) == DiscSwitch::kNone);               // already on a European disc
    c.disc_note = 3;
    CHECK(decide_disc_switch(c, "US", false, true) == DiscSwitch::kNone);               // dismissed
    c = Config{};
    c.language_disc = "/discs/eu.iso";
    c.language_disc_switch = 1;
    CHECK(decide_disc_switch(c, "US", true, true) == DiscSwitch::kSwitch);
    CHECK(decide_disc_switch(c, "US", false, true) == DiscSwitch::kNoteImported);       // the disc gone at the first check: the note
    CHECK(decide_disc_switch(c, "US", true, true, false) == DiscSwitch::kNoteImported); // not the player's language: the note
    {
        Config noted = c;
        noted.disc_note = 3;   // (the note dismissed already: nothing more)
        CHECK(decide_disc_switch(noted, "US", false, true) == DiscSwitch::kNone);
    }
    CHECK(decide_disc_switch(c, "KR", true, true) == DiscSwitch::kNone);                // only from the US disc
    CHECK(decide_disc_switch(c, "EU", true, true) == DiscSwitch::kNone);
    c.language_disc_switch = 2;
    CHECK(decide_disc_switch(c, "US", true, true) == DiscSwitch::kNone);                // settled (done, or chosen by hand)
    c.language_disc_switch = 1;
    c.disc_note = 1;
    c.us_disc = "/discs/us.iso";
    const Config back = config_from_ini(config_to_ini(c));
    CHECK(back.language_disc == c.language_disc && back.language_disc_switch == 1 && back.disc_note == 1 && back.us_disc == c.us_disc);
    CHECK(config_from_ini("language_disc_switch = 9\ndisc_note = -4\n").language_disc_switch == 2);
    CHECK(config_from_ini("disc_note = -4\n").disc_note == 0);
    CHECK(config_to_ini(Config{}).find("language_disc") == std::string::npos);        // nothing written when unset
}

// R53 (review): the old-driver note's key survives launcher.ini's save and load: a description with spaces at its start
// and at the 200-byte cut, a line break, and a multi-byte character across the cut still matches after the round trip
TEST(driver_note_key_round_trip) {
    std::string desc = "  NVIDIA GeForce GTX 660 \n(vulkan; driver NVIDIA 474.44) ";
    while (desc.size() < 196) desc += "x";
    desc += "  \xC3\xA9\xC3\xA9 more";   // (spaces just before the cut, then a 2-byte character across it)
    const std::string key = driver_note_key(desc);
    CHECK(key.size() <= 200 && key.front() != ' ' && key.back() != ' ' && key.find('\n') == std::string::npos);
    CHECK((static_cast<unsigned char>(key.back()) & 0xC0) != 0x80 || (static_cast<unsigned char>(key[key.size() - 2]) & 0xE0) == 0xC0);
    Config c;
    c.driver_note_hidden = key;
    fs::create_directories(kTmp);
    const fs::path ini = kTmp / "driver_note.ini";
    std::string why;
    CHECK(save_config(ini, c, &why));
    Config back;
    CHECK(load_config(ini, back));
    CHECK(back.driver_note_hidden == key && driver_note_key(desc) == back.driver_note_hidden);
    fs::remove(ini);
}

// the game check names a stream the game opens first that is missing or damaged in the player's
// copy (b3asset/rwsheader.h), and a mod's damaged one apart (stream_mod_problems). With B3_GAME_DIR (a disc folder): a
// folder of links to it, with the menu music copied and damaged, then missing
TEST(game_check_names_a_damaged_stream) {
    const char* g = std::getenv("B3_GAME_DIR");
    if (!g || !*g || !fs::is_directory(g) || !fs::exists(fs::path(g) / "TRACKS" / "_FEMAIN.RWS")) { t::skip("B3_GAME_DIR (a disc folder) not set"); return; }
    const fs::path src = g, dir = kTmp / "streams";
    fs::remove_all(dir);
    fs::create_directories(dir / "TRACKS");
    for (const auto& e : fs::directory_iterator(src))
        if (e.path().filename() != "TRACKS") fs::create_directory_symlink(e.path(), dir / e.path().filename());
    for (const auto& e : fs::directory_iterator(src / "TRACKS"))
        if (e.path().filename() != "_FEMAIN.RWS") {
            if (e.is_directory()) fs::create_directory_symlink(e.path(), dir / "TRACKS" / e.path().filename());
            else fs::create_symlink(e.path(), dir / "TRACKS" / e.path().filename());
        }
    fs::copy_file(src / "TRACKS" / "_FEMAIN.RWS", dir / "TRACKS" / "_FEMAIN.RWS");
    GameCheck c = check_game_folder(dir);
    CHECK(c.ok && c.warning.empty());
    {   // its block size 0 (the description's +0x20)
        std::fstream f(dir / "TRACKS" / "_FEMAIN.RWS", std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(0x4C);
        f.write("\0\0\0\0", 4);
    }
    c = check_game_folder(dir);
    CHECK(c.ok && c.warning == "TRACKS/_FEMAIN.RWS is damaged in your copy of the game. Make the disc image or copy again from your disc.");
    // a mod's good file stands in for the damaged one: nothing about the mod; a mod's damaged one: named
    CHECK(stream_mod_problems(dir, [&](const std::string& key) { return key == "TRACKS/_FEMAIN.RWS" ? src / "TRACKS" / "_FEMAIN.RWS" : fs::path(); }).empty());
    const auto bad = stream_mod_problems(dir, [&](const std::string& key) { return key == "OVID/MOVIE.RWS" ? dir / "TRACKS" / "_FEMAIN.RWS" : fs::path(); });
    CHECK(bad.size() == 1 && bad[0].first == "OVID/MOVIE.RWS" && bad[0].second == "its block size is 0");
    {   // a few bytes short of its chunk sizes: the game plays it, no warning (the log only)
        fs::resize_file(dir / "TRACKS" / "_FEMAIN.RWS", fs::file_size(src / "TRACKS" / "_FEMAIN.RWS") - 4096);
        std::fstream f(dir / "TRACKS" / "_FEMAIN.RWS", std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(0x4C);
        f.write("\0\x20\0\0", 4);   // (the block size back: 0x2000)
    }
    c = check_game_folder(dir);
    CHECK(c.ok && c.warning.empty());
    // missing: the menu music, which the game plays on without: no warning; the first EA Trax file, which it waits for
    fs::remove(dir / "TRACKS" / "_FEMAIN.RWS");
    c = check_game_folder(dir);
    CHECK(c.ok && c.warning.empty());
    fs::remove(dir / "TRACKS" / "_EATRAX1.RWS");
    c = check_game_folder(dir);
    CHECK(c.ok && c.warning == "TRACKS/_EATRAX1.RWS is missing from your copy of the game. Make the disc image or copy again from your disc.");
    fs::remove_all(dir);
}

TEST(config_ini_round_trip) {
    Config c;
    c.game_dir = "/home/me/Burnout 3/game";
    CHECK(config_from_ini(config_to_ini(c)) == c);
    const Config d = config_from_ini("# x\n  game_dir =  C:\\Games\\B3 \r\nunknown = 1\nbad line\n");
    CHECK(d.game_dir == "C:\\Games\\B3");
    CHECK(config_from_ini("").game_dir.empty());
    {   // showroom2: the SHOWROOM's last series (none: no line)
        Config k;
        CHECK(config_to_ini(k).find("showroom_series") == std::string::npos && k.showroom_series == -1);
        k.showroom_series = 7;
        CHECK(config_to_ini(k).find("showroom_series = 7") != std::string::npos && config_from_ini(config_to_ini(k)) == k);
        // getmods: GET MODS' ONLINE LIST: on unless the file says 0 (written only when off)
        CHECK(config_to_ini(k).find("mod_catalogue") == std::string::npos && k.mod_catalogue);
        k.mod_catalogue = false;
        CHECK(config_to_ini(k).find("mod_catalogue = 0") != std::string::npos && config_from_ini(config_to_ini(k)) == k);
        CHECK(config_from_ini("mod_catalogue = 1\n").mod_catalogue && !config_from_ini("mod_catalogue = 0\n").mod_catalogue);
        // whatsnew: the release last started as (none: no line)
        CHECK(config_to_ini(k).find("seen_version") == std::string::npos && k.seen_version.empty());
        k.seen_version = "1.5.1";
        CHECK(config_to_ini(k).find("seen_version = 1.5.1\n") != std::string::npos && config_from_ini(config_to_ini(k)) == k);
        // hdpackdl: where Download and install puts the HD pack (none: no line, the default folder)
        CHECK(config_to_ini(k).find("hd_pack_install") == std::string::npos && k.hd_pack_install.empty());
        k.hd_pack_install = "/games/hd packs";
        CHECK(config_to_ini(k).find("hd_pack_install = /games/hd packs\n") != std::string::npos && config_from_ini(config_to_ini(k)) == k);
    }
    // 1.1: the chosen save folder; none: no line (the file as before)
    CHECK(config_to_ini(c).find("saves_dir") == std::string::npos && config_from_ini(config_to_ini(c)).saves_dir.empty());
    Config sd = c;
    sd.saves_dir = "/cloud/My Drive/B3";
    CHECK(config_from_ini(config_to_ini(sd)) == sd);
    // update1: the update check's keys beside game_dir (update.h), on by default
    CHECK(config_from_ini("").update.enabled && config_from_ini("update_check = 0\n").update.enabled == false);
    Config u = c;
    u.update.checked_at = 1800000000;
    u.update.latest.tag = "v0.2.0";
    u.update.latest.name = "Takedown at 60";
    u.update.latest.url = "https://github.com/u0rhs/burnout3-native/releases/tag/v0.2.0";
    u.update.latest.notes = {"What's new", "Split screen"};
    u.update.error = "timed out";
    CHECK(config_from_ini(config_to_ini(u)) == u);
    // issue #8: ADD TO STEAM's own pictures; none chosen: no lines
    CHECK(config_to_ini(c).find("steam_") == std::string::npos);
    Config st = c;
    st.steam_cover = "/home/me/Pictures/my cover.jpg";
    st.steam_hero = "C:\\Users\\me\\Pictures\\hero.png";
    CHECK(config_from_ini(config_to_ini(st)) == st && config_from_ini(config_to_ini(st)).steam_logo.empty());
    st.steam_logo = "/l.png";
    CHECK(config_from_ini(config_to_ini(st)) == st);
    const fs::path dir = fresh("config");
    Config e;
    CHECK(!load_config(dir / "launcher.ini", e));
    CHECK(save_config(dir / "launcher.ini", c));
    CHECK(save_config(dir / "launcher.ini", c));   // replaces
    CHECK(load_config(dir / "launcher.ini", e) && e == c);
    CHECK(!fs::exists(dir / "launcher.ini.tmp"));
}

TEST(files_beside_the_settings) {
    const fs::path p = "/u/b3port/native";
    CHECK(settings_file(p) == p / "pc_settings.ini");
    CHECK(run_state_file(p) == p / "run_state.ini");
    CHECK(config_file(p) == p / "launcher.ini");
    CHECK(saves_folder(p) == p / "saves");
    CHECK(saves_folder(p, "") == p / "saves" && saves_folder(p, "/cloud/B3") == fs::path("/cloud/B3"));   // 1.1
    CHECK(logs_folder(p) == p / "logs");
#ifndef _WIN32
    CHECK(null_device() == "/dev/null");
#endif
    CHECK(utf8_of(path_from_utf8("caf\xC3\xA9/x")) == "caf\xC3\xA9/x");
}

TEST(game_folder_check) {
    const fs::path d = fresh("disc");
    GameCheck g = check_game_folder(d);
    CHECK(g.exists && !g.ok);
    CHECK(g.summary.find("SLUS / SLES / SLPM / SLKA") != std::string::npos);
    make_disc(d);
    g = check_game_folder(d);
    CHECK(g.ok);
    for (const auto& i : g.items) CHECK(i.found);
    // OVID is optional
    fs::remove_all(d / "OVID");
    g = check_game_folder(d);
    CHECK(g.ok);
    // a file where a folder should be is not it
    fs::remove_all(d / "TRACKS");
    touch(d / "TRACKS");
    g = check_game_folder(d);
    CHECK(!g.ok && g.summary.find("TRACKS") != std::string::npos);
    // lower case names (a disc copied on Linux)
    const fs::path l = fresh("disc_lower");
    make_disc(l, true);
    CHECK(check_game_folder(l).ok);
    // not there / none
    CHECK(!check_game_folder(kTmp / "nope").exists);
    CHECK(!check_game_folder(fs::path()).exists);
}

TEST(game_folder_above_the_disc_is_suggested) {
    const fs::path top = fresh("install");
    make_disc(top / "game");
    GameCheck g = check_game_folder(top);
    CHECK(!g.ok && g.suggestion == top / "game");
    const fs::path repo = fresh("repo");
    make_disc(repo / "data" / "game");
    g = check_game_folder(repo);
    CHECK(!g.ok && g.suggestion == repo / "data" / "game");
}

// iso1: the disc image itself (an ISO 9660 volume, include/b3asset/discfs.h) is checked as the folder is
TEST(game_disc_image_check) {
    const fs::path d = fresh("image");
    isotest::Writer w;
    w.file("SLUS_210.50", {1, 2, 3});
    w.file("SYSTEM.CNF", {'B', 'O', 'O', 'T', '2'});
    for (const char* f : {"DATA/GLOBAL.TXD", "TRACKS/EU/C1_V1/STATIC.DAT", "PVEH/COMP/CAR1.BGV", "SOUND/X.BIN"}) w.file(f, {9});
    CHECK(w.write((d / "Burnout 3 (USA).iso").string()));
    GameCheck g = check_game_folder(d / "Burnout 3 (USA).iso");
    CHECK(g.exists && g.ok);
    CHECK(g.summary.find("disc image") != std::string::npos);
    for (const auto& i : g.items) CHECK(i.found == (i.name != "OVID"));
    CHECK(find_ci(d / "Burnout 3 (USA).iso", "data/global.txd") == d / "Burnout 3 (USA).iso" / "DATA" / "GLOBAL.TXD");
    // the folder that holds the image: suggested
    g = check_game_folder(d);
    CHECK(!g.ok && g.suggestion == d / "Burnout 3 (USA).iso");
    // another disc's image: not it
    isotest::Writer other;
    other.file("SLES_123.45", {1});
    other.dir("DATA");
    CHECK(other.write((d / "other.iso").string()));
    g = check_game_folder(d / "other.iso");
    CHECK(g.exists && !g.ok && g.summary.find("Not the game's disc image") != std::string::npos);
    // a file that is no image
    touch(d / "notes.txt", 100);
    g = check_game_folder(d / "notes.txt");
    CHECK(!g.exists && g.summary.find("Not a disc image") != std::string::npos);
    CHECK(game_arguments((d / "x.iso").string(), false) == (std::vector<std::string>{"--game", (d / "x.iso").string()}));
}

// chd1: a CHD of the disc image (tests/chd_writer.h) is checked as the .iso is; a damaged one says so
TEST(game_disc_chd_check) {
    const fs::path d = fresh("chd");
    isotest::Writer w;
    w.file("SLUS_210.50", {1, 2, 3});
    w.file("SYSTEM.CNF", {'B', 'O', 'O', 'T', '2'});
    for (const char* f : {"DATA/GLOBAL.TXD", "TRACKS/EU/C1_V1/STATIC.DAT", "PVEH/COMP/CAR1.BGV", "SOUND/X.BIN"}) w.file(f, {9});
    CHECK(w.write((d / "disc.iso.tmp").string()));
    std::vector<std::uint8_t> iso;
    {
        std::ifstream f(d / "disc.iso.tmp", std::ios::binary);
        iso.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    fs::remove(d / "disc.iso.tmp");
    chdtest::Options o;
    o.codec = chdtest::Codec::kZlib;
    const chdtest::Image img = chdtest::write(iso, o);
    auto put = [](const fs::path& p, const std::vector<std::uint8_t>& b) {
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    };
    put(d / "Burnout 3 (USA).chd", img.bytes);
    GameCheck g = check_game_folder(d / "Burnout 3 (USA).chd");
    CHECK(g.exists && g.ok && g.summary.find("disc image") != std::string::npos);
    CHECK(g.warning.find("incomplete") == std::string::npos);   // (SLUS_210.50 is not the retail one: that warning only)
    // the folder that holds it: suggested
    g = check_game_folder(d);
    CHECK(!g.ok && g.suggestion == d / "Burnout 3 (USA).chd");
    // damaged (the volume descriptor's hunk): named as a CHD that cannot be read, in the player's language too
    std::vector<std::uint8_t> bad = img.bytes;
    CHECK(img.hunk_at.size() > 8 && img.hunk_at[8] != 0);
    bad[std::size_t(img.hunk_at[8]) + 2] ^= 0x20;   // 4096-byte hunks: sector 16 is in hunk 8
    put(d / "bad.chd", bad);
    g = check_game_folder(d / "bad.chd");
    CHECK(!g.exists && g.summary.find("The CHD image cannot be read") == 0 && g.summary.find((d / "bad.chd").string()) != std::string::npos);
    CHECK(chd_problem(d / "Burnout 3 (USA).chd").empty() && !chd_problem(d / "bad.chd").empty());
    for (const char* code : {"FR", "GE", "IT", "SP", "DU", "SW"}) {
        const std::string t = b3settings::translate_text(g.summary, code);
        CHECK(t.find("cannot be read") == std::string::npos && t.find((d / "bad.chd").string()) != std::string::npos);
        CHECK(b3settings::translate_text("A .chd image of the disc works too.", code) != "A .chd image of the disc works too.");
        CHECK(b3settings::translate_text("Disc images (*.iso, *.bin, *.chd)", code).find("*.chd") != std::string::npos);
    }
}

// eudisc (1.6.0): a European disc (its program SLES_525.84 / SLES_525.85, no SLUS_210.50): the checklist finds the program,
// and one the port does not know (here a stand-in, not the retail file) is named as such, in every language
TEST(game_data_european_disc) {
    const fs::path d = fresh("eudisc");
    isotest::Writer w;
    w.file("SLES_525.85", {1, 2, 3});
    w.file("SYSTEM.CNF", {'B', 'O', 'O', 'T', '2'});
    for (const char* f : {"DATA/GLOBAL.TXD", "TRACKS/EU/C1_V1/STATIC.DAT", "PVEH/COMP/CAR1.BGV", "SOUND/X.BIN"}) w.file(f, {9});
    CHECK(w.write((d / "eu.iso").string()));
    const GameCheck g = check_game_folder(d / "eu.iso");
    CHECK(g.exists && g.ok);
    CHECK(std::any_of(g.items.begin(), g.items.end(), [](const GameItem& i) { return i.name == "SLES_525.85" && i.found; }));
    CHECK(g.warning.find("The European disc's program is not one the port knows") == 0);
    for (const char* code : {"FR", "GE", "IT", "SP", "DU", "SW"}) {
        CHECK(b3settings::translate_text(g.warning, code) != g.warning);
        CHECK(b3settings::translate_text("The Korean disc's program is not the one the port knows (SLKA-25206), or the copy is damaged.", code) !=
              "The Korean disc's program is not the one the port knows (SLKA-25206), or the copy is damaged.");   // krdisc
        for (const char* en : {"Your Burnout 3 disc (US, European, Japanese or Korean): its image, or a folder with its contents.",
                               "You need your own Burnout 3: Takedown disc: the US, European, Japanese or Korean one.",
                               "The disc has none of its language files (DATA/GLOBAL??.BIN with HEAD??.BIN): the image or copy is "
                               "incomplete. Make it again from your disc."})
            CHECK(b3settings::translate_text(en, code) != en);
    }
    // the US program's warning names every disc 1.6.0 takes
    const fs::path us = fresh("eudisc_us");
    make_disc(us);
    CHECK(check_game_folder(us).warning.find("the US, European, Japanese or Korean disc") != std::string::npos);
    // (discfix: a European disc with a known program and no language pair gets "none of its language files": a known
    //  program cannot be made here -- core.cpp game_data_warning; its sentence is checked as translated above)
}

// mac5 (integrity): a program that is not the retail one, an image cut short
TEST(game_data_integrity_warning) {
    const fs::path d = fresh("integrity");
    make_disc(d);
    GameCheck g = check_game_folder(d);
    CHECK(g.ok && g.warning.find("not the US Burnout 3") != std::string::npos);
    isotest::Writer w;
    w.file("SLUS_210.50", {1, 2, 3});
    w.file("SYSTEM.CNF", {'B', 'O', 'O', 'T', '2'});
    for (const char* f : {"DATA/GLOBAL.TXD", "TRACKS/EU/C1_V1/STATIC.DAT", "PVEH/COMP/CAR1.BGV"}) w.file(f, {9});
    w.file("SOUND/ZZ.BIN", std::vector<std::uint8_t>(20000, 7));   // the image's last file
    const fs::path iso = d / "cut.iso";
    CHECK(w.write(iso.string()));
    g = check_game_folder(iso);
    CHECK(g.ok && g.warning.find("not the US Burnout 3") != std::string::npos);
    // cut 8 KB off the end: SOUND/ZZ.BIN's last sector is gone (a fresh copy: the image is cached per path)
    const fs::path cut = d / "cut2.iso";
    fs::copy_file(iso, cut);
    fs::resize_file(cut, fs::file_size(cut) - 8192);
    g = check_game_folder(cut);
    // either way it is named for what it is (here the directory records went with the end: no tree to check)
    CHECK(g.summary.find("incomplete") != std::string::npos || g.warning.find("incomplete") != std::string::npos);
    CHECK(g.summary.find("MB") != std::string::npos || g.warning.find("MB") != std::string::npos);
    const char* real = std::getenv("B3_TEST_ISO");
    if (real && *real) CHECK(check_game_folder(real).ok && check_game_folder(real).warning.empty());
}

// B3_TEST_ISO=<the retail .iso>: the launcher's art from the disc image, as from the folder
TEST(game_art_from_the_disc_image) {
    const char* iso = std::getenv("B3_TEST_ISO");
    if (!iso || !*iso) { std::printf("  (B3_TEST_ISO not set: skipped)\n"); return; }
    CHECK(check_game_folder(iso).ok);
    const GameArt a = load_game_art(iso);
    CHECK(a.ok());
    CHECK(a.font[kGlobalFont].glyphs.size() == 166 && a.font[kHeadFont].glyphs.size() == 30 && a.font[kSmallFont].glyphs.size() == 166);
    for (const char* n : {"B3Logo", "grid", "titlescreen_logo", "Halo"}) CHECK(a.image(n) != nullptr);
}

TEST(game_folder_candidates_and_search) {
    const fs::path exe = fresh("exe");
    const fs::path cwd = fresh("cwd");
    const auto c = game_folder_candidates("/x/remembered", exe, cwd);
    CHECK(c.size() >= 5);
    CHECK(c[0] == fs::path("/x/remembered"));
    CHECK(c[1] == (exe / "game").lexically_normal());
    CHECK(c[2] == (exe / "data" / "game").lexically_normal());
    CHECK(c[3] == (exe / ".." / "data" / "game").lexically_normal());
    CHECK(c[4] == (cwd / "data" / "game").lexically_normal());
    CHECK(find_game_folder("", exe, cwd).empty());
    make_disc(cwd / "data" / "game");
    CHECK(find_game_folder("", exe, cwd) == (cwd / "data" / "game").lexically_normal());
    make_disc(exe / "game");
    CHECK(find_game_folder("", exe, cwd) == (exe / "game").lexically_normal());   // beside the launcher first
    // the remembered folder above a disc: the disc inside it
    const fs::path top = fresh("remembered");
    make_disc(top / "game");
    CHECK(find_game_folder(top.string(), fs::path(), fs::path()) == top / "game");
}

TEST(game_command_line) {
#ifdef _WIN32
    CHECK(game_program("C:/b3").filename() == "native_play.exe");
#else
    CHECK(game_program("/opt/b3") == fs::path("/opt/b3/native_play"));
#endif
    CHECK((game_arguments("/g", false) == std::vector<std::string>{"--game", "/g"}));
    CHECK((game_arguments("/g", true) == std::vector<std::string>{"--game", "/g", "--safe-mode"}));
    CHECK(windows_command_line({"a.exe", "--game", "C:\\Games\\B3"}) == "a.exe --game C:\\Games\\B3");
    CHECK(windows_command_line({"C:\\Program Files\\b3\\native_play.exe", "--game", "D:\\My Games\\B3\\"}) ==
          "\"C:\\Program Files\\b3\\native_play.exe\" --game \"D:\\My Games\\B3\\\\\"");
    CHECK(windows_command_line({"x", ""}) == "x \"\"");
    CHECK(windows_command_line({"x", "say \"hi\""}) == "x \"say \\\"hi\\\"\"");
    CHECK(windows_command_line({"x", "a\\\"b"}) == "x \"a\\\\\\\"b\"");
}

TEST(hd_folder_check) {
    const fs::path d = fresh("hd");
    CHECK(!check_hd_folder(kTmp / "nope").exists);
    HdCheck h = check_hd_folder(d);
    CHECK(h.exists && h.images == 0);
    touch(d / "SLUS-21050" / "replacements" / "a.DDS");
    touch(d / "SLUS-21050" / "replacements" / "b.png");
    touch(d / "SLUS-21050" / "replacements" / "c.txt");
    h = check_hd_folder(d);
    CHECK(h.images == 2 && !h.more);
    for (int k = 0; k < 5; ++k) touch(d / ("more" + std::to_string(k) + ".png"));
    h = check_hd_folder(d, 3);
    CHECK(h.images == 3 && h.more);
}

// A game save (save_stats.h's layout) whose first profile was saved at `stamp` (seconds since 2000; 0: none), as a .sav
void write_game_save(const fs::path& p, std::uint32_t stamp) {
    namespace sv = b3native::save;
    std::vector<std::uint8_t> b(sv::kGameSaveBytes, 0);
    b[0] = std::uint8_t(sv::kGameSaveVersion);
    for (int k = 0; k < sv::kProfilesPerSave; ++k) b[sv::kProfilesOffset + std::size_t(k) * sv::kProfileBytes + 0x49B] = 1;   // empty
    b[sv::kProfilesOffset + 0x49B] = 0;
    for (int k = 0; k < 4; ++k) b[sv::kProfilesOffset + std::size_t(k)] = std::uint8_t(stamp >> (8 * k));
    std::uint32_t sum = 0;
    for (std::size_t i = 0; i < sv::kChecksumOffset; i += 4) sum += std::uint32_t(b[i]) | std::uint32_t(b[i + 1]) << 8 | std::uint32_t(b[i + 2]) << 16 | std::uint32_t(b[i + 3]) << 24;
    for (int k = 0; k < 4; ++k) b[sv::kChecksumOffset + std::size_t(k)] = std::uint8_t(sum >> (8 * k));
    sv::CardSaveDirectory d;
    d.name = sv::kGameSaveDirectory;
    sv::CardFile f;
    f.name = sv::kGameSaveDirectory;
    f.content = b;
    d.files = {f};
    std::string err;
    CHECK(sv::write_sav_file(p, sv::Directories{d}, &err));
}

// R22/R25: a portable mode move: the folders inside the old data folder name the same place in the new one; the others,
// and one beside it whose name only starts the same, stay as they are
TEST(move_data_paths_after_a_portable_move) {
    const fs::path from = fs::path("/home/p/.local/share/b3port/native"), to = fs::path("/games/b3/appdata/native");
    Config c;
    c.saves_dir = utf8_of(from / "saves");
    c.hd_pack_install = utf8_of(from / "hd-pack");
    c.game_dir = "/games/disc";
    c.steam_cover = utf8_of(from.parent_path() / "native2" / "cover.png");
    b3settings::Settings s;
    s.hd_pack_dir = utf8_of(from / "hd-pack");
    s.music_folder = utf8_of(from);
    const DataPathsMoved m = move_data_paths(c, s, from, to);
    CHECK(m.config && m.settings);
    CHECK(c.saves_dir == utf8_of(to / "saves") && c.hd_pack_install == utf8_of(to / "hd-pack"));
    CHECK(s.hd_pack_dir == utf8_of(to / "hd-pack") && s.music_folder == utf8_of(to));
    CHECK(c.game_dir == "/games/disc" && c.steam_cover == utf8_of(from.parent_path() / "native2" / "cover.png"));
    Config c2;
    b3settings::Settings s2;
    s2.music_folder = "/music";
    const DataPathsMoved none = move_data_paths(c2, s2, from, to);
    CHECK(!none.config && !none.settings && s2.music_folder == "/music");
}

// R23: the launcher's own list for Import into file N... (a pad, a Steam Deck) shows every save file the import reads, as the
// system dialog does: an Xbox save (.xps, .sps, a .zip of one), PCSX2's .mc2, a .vmc, and an Xbox profile file with no
// extension ("Profile 1")
TEST(save_import_list_shows_every_kind) {
    const fs::path dir = fresh("import-list");
    for (const char* n : {"a.sav", "b.xps", "c.sps", "d.zip", "e.mc2", "f.vmc", "Profile 1", "notes.txt"}) touch(dir / n, 100);
    const BrowseList l = list_folder(dir, save_import_exts());
    std::set<std::string> names;
    for (const BrowseEntry& e : l.entries) names.insert(e.name);
    CHECK(names.count("b.xps") && names.count("c.sps") && names.count("d.zip") && names.count("e.mc2") && names.count("f.vmc"));
    CHECK(names.count("Profile 1") && names.count("a.sav") && !names.count("notes.txt") && l.other_files == 1);
}

// N12: a folder as one word of a shell command, spaces and quotes in its name too (the Flatpak line after Add to Steam)
TEST(shell_quote_one_word) {
    CHECK(shell_quote("/home/p/Games/Burnout 3") == "'/home/p/Games/Burnout 3'");
    CHECK(shell_quote("/g/it's here") == "'/g/it'\\''s here'");
#ifndef _WIN32
    // (and a POSIX shell reads it back as it was)
    const std::string word = "/g/Burnout 3/it's $HOME `x`";
    const std::string cmd = "printf '%s' " + shell_quote(word);
    std::string out;
    if (FILE* p = popen(cmd.c_str(), "r")) {
        char buf[256];
        std::size_t n;
        while ((n = fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
        pclose(p);
    }
    CHECK(out == word);
#endif
}

// (review) a stored path inside the data folder seen as Windows sees it: any letter case, either slash -- unfolded (as
// before on Windows) "c:/users/alex/hd-pack" was not inside "C:\\Users\\Alex" and stayed behind
TEST(path_below_as_windows_sees_it) {
    CHECK(path_below("/a/b/c", "/a/b", false) == std::optional<std::string>("c"));
    CHECK(path_below("/a/b", "/a/b/", false) == std::optional<std::string>(""));
    CHECK(!path_below("/a/bc", "/a/b", false));
    CHECK(!path_below("/a/b/../c", "/a/b", false));
    CHECK(!path_below("c:/users/alex/hd-pack", "C:\\Users\\Alex", false));   // (the fault: unfolded)
    CHECK(path_below("c:/users/alex/hd-pack", "C:\\Users\\Alex", true) == std::optional<std::string>("hd-pack"));
    CHECK(path_below("C:\\USERS\\ALEX\\Music\\Rock", "c:/users/alex/", true) == std::optional<std::string>("Music/Rock"));
    CHECK(!path_below("C:\\Users\\Alexander\\x", "C:\\Users\\Alex", true));
    // (review) ".." inside a name is a name; only a part that is ".." refuses
    CHECK(path_below("/a/b/Best of.. 2004", "/a/b", false) == std::optional<std::string>("Best of.. 2004"));
    CHECK(path_below("C:\\Data\\HD pack..old", "c:/data", true) == std::optional<std::string>("HD pack..old"));
    CHECK(!path_below("/a/b/x/../../c", "/a/b", false));
}

TEST(save_slots) {
    const fs::path root = fresh("saves");
    auto s = list_save_slots(root);
    CHECK(s.size() == 5);
    CHECK(s[0].active && !s[1].active);   // no active-slot.txt: file 1
    for (const auto& x : s) CHECK(!x.sav && !x.legacy && !x.modified);
    touch(root / "profile-2.sav", 61900);
    fs::create_directories(root / "profile-4" / "BASLUS-21050");
    { std::ofstream f(root / "active-slot.txt"); f << "2\n"; }
    s = list_save_slots(root);
    CHECK(s[1].active && s[1].sav && s[1].bytes == 61900 && s[1].modified);
    CHECK(s[3].legacy && !s[3].sav && s[3].modified);
    CHECK(!s[0].active);
    // the age of a fresh file: now
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    CHECK(*s[1].modified > now - 120 && *s[1].modified < now + 120);
    CHECK(format_bytes(500) == "500 bytes");
    CHECK(format_bytes(61900) == "60 KB");
    CHECK(format_bytes(3 * 1024 * 1024 / 2) == "1.5 MB");
    CHECK(format_time(0).size() == 16);
    // langfix: a save the game could not write at its end, copied to <data>/unsaved: offered with the file's own unsaved
    // saves (Use it / Leave it), marked as such; another file's copy and other names are not
    const fs::path exits = fresh("exit-copies");
    touch(exits / "profile-2-20261120-101500.sav", 61900);
    touch(exits / "profile-3-20261120-101500.sav", 61900);
    touch(exits / "profile-2-notes.txt", 10);
    touch(root / "profile-2-unsaved-20261119-200000.sav", 61900);
    s = list_save_slots(root, exits);
    CHECK(s[1].unsaved.size() == 2);
    CHECK(s[1].unsaved.size() == 2 && s[1].unsaved[0].at_exit != s[1].unsaved[1].at_exit);
    CHECK(s[2].unsaved.size() == 1 && s[2].unsaved[0].at_exit);
    CHECK(s[0].unsaved.empty());
    CHECK(list_save_slots(root)[2].unsaved.empty());   // (no folder given: none)
    CHECK(s[2].unsaved.size() == 1 && s[2].unsaved[0].unknown_origin);   // (no origin beside it: said as unknown)
    // (review) a copy says where it belongs: offered only for that save folder and disc
    auto origin = [&](const char* name, const fs::path& saves, const char* disc) {
        touch(exits / (std::string(name) + ".sav"), 61900);
        std::ofstream o(exits / (std::string(name) + ".txt"));
        o << "# test\nsave_folder = " << saves.string() << "\ndisc = " << disc << "\n";
    };
    const fs::path other = fresh("other-saves");
    origin("profile-4-20261121-101500", root, "EU");    // this folder, this disc: offered, known
    origin("profile-4-20261121-111500", other, "EU");   // another save folder: not offered
    origin("profile-4-20261121-121500", root, "US");    // another disc: not offered
    s = list_save_slots(root, exits, "EU");
    CHECK(s[3].unsaved.size() == 1 && s[3].unsaved[0].at_exit && !s[3].unsaved[0].unknown_origin &&
          s[3].unsaved[0].path.filename() == "profile-4-20261121-101500.sav");
    CHECK(list_save_slots(other, exits, "EU")[3].unsaved.size() == 1);
    CHECK(list_save_slots(root, exits, "US")[3].unsaved.size() == 1 &&
          list_save_slots(root, exits, "US")[3].unsaved[0].path.filename() == "profile-4-20261121-121500.sav");
    CHECK(list_save_slots(root, exits, "")[3].unsaved.size() == 2);   // (the disc not known: the folder decides)
    // (review 3) a recorded folder that is not there now (renamed, moved, another drive letter): shown, as from an unknown
    // save folder -- never gone from the page
    origin("profile-5-20261121-101500", kTmp / "renamed-away-saves", "EU");
    s = list_save_slots(root, exits, "EU");
    CHECK(s[4].unsaved.size() == 1 && s[4].unsaved[0].unknown_origin);
    // (review 3) older or not by the dates inside the saves, not the files' times: the copy's file is the older one
    // here, its progress the newer
    const fs::path dated = fresh("dated-saves"), dated_exits = fresh("dated-exits");
    write_game_save(dated_exits / "profile-1-20261121-101500.sav", 800000000);   // the copy: later progress
    write_game_save(dated / "profile-1.sav", 700000000);                          // restored afterwards: a newer file
    auto d = list_save_slots(dated, dated_exits);
    CHECK(d[0].unsaved.size() == 1 && d[0].saved && d[0].unsaved[0].saved && !d[0].older(d[0].unsaved[0]));
    write_game_save(dated / "profile-1.sav", 900000000);   // the file's save later than the copy
    d = list_save_slots(dated, dated_exits);
    CHECK(d[0].unsaved.size() == 1 && d[0].older(d[0].unsaved[0]));
    write_game_save(dated / "profile-1.sav", 0);   // no date inside: the sentence left out
    d = list_save_slots(dated, dated_exits);
    CHECK(d[0].unsaved.size() == 1 && !d[0].saved && !d[0].older(d[0].unsaved[0]));
}

TEST(last_run_words) {
    b3settings::RunState r;
    CHECK(summarize_run(r, false).kind == LastRun::kNone);
    CHECK(summarize_run(r, true).kind == LastRun::kClean);
    r.running = true;
    r.unclean = 0;
    CHECK(summarize_run(r, true).kind == LastRun::kUnclean);
    r.unclean = 1;   // this one plus the one before: the next start is safe (safemode.h start_run)
    const RunSummary s = summarize_run(r, true);
    CHECK(s.kind == LastRun::kSafeNext && s.text.find("2 runs") != std::string::npos);
    CHECK(b3settings::start_run(r, false).safe);
}

TEST(skip_the_launcher) {
    // launchskip1: OPEN THE LAUNCHER AT START off starts the game at once, unless an exception holds (the first one
    // found is the reason); on (the default), the launcher shows
    SkipInput go;
    go.launcher_at_start = false;
    go.game_ok = true;
    go.have_program = true;
    go.last_run = LastRun::kClean;
    CHECK(skip_launcher(go) == SkipBlock::kNone);
    CHECK(skip_block_text(SkipBlock::kNone).empty() && skip_block_text(SkipBlock::kSetting).empty());
    SkipInput none = go;
    none.last_run = LastRun::kNone;   // no run yet: nothing went wrong
    CHECK(skip_launcher(none) == SkipBlock::kNone);
    CHECK(skip_launcher(SkipInput{}) == SkipBlock::kSetting);   // the default: the launcher shows
    auto with = [&](auto change) {
        SkipInput in = go;
        change(in);
        return skip_launcher(in);
    };
    CHECK(with([](SkipInput& in) { in.launcher_at_start = true; }) == SkipBlock::kSetting);
    CHECK(with([](SkipInput& in) { in.launcher_argument = true; }) == SkipBlock::kArgument);
    CHECK(with([](SkipInput& in) { in.held = true; }) == SkipBlock::kHeld);
    CHECK(with([](SkipInput& in) { in.game_ok = false; }) == SkipBlock::kNoGameData);
    CHECK(with([](SkipInput& in) { in.game_warning = true; }) == SkipBlock::kBadGameData);
    CHECK(with([](SkipInput& in) { in.have_program = false; }) == SkipBlock::kNoProgram);
    CHECK(with([](SkipInput& in) { in.last_run = LastRun::kUnclean; }) == SkipBlock::kLastRun);
    CHECK(with([](SkipInput& in) { in.last_run = LastRun::kSafeNext; }) == SkipBlock::kLastRun);
    for (SkipBlock b : {SkipBlock::kArgument, SkipBlock::kHeld, SkipBlock::kNoGameData, SkipBlock::kBadGameData, SkipBlock::kNoProgram,
                        SkipBlock::kLastRun})
        CHECK(skip_block_text(b).find("The launcher opened because") == 0);
    // the setting is the game's (pc_settings.ini launcher_at_start), on by default
    CHECK(b3settings::Settings{}.launcher_at_start);
}

TEST(row_steps) {
    b3settings::Row c;
    c.kind = b3settings::RowKind::kChoice;
    c.values = {"a", "b", "c"};
    c.value = 0;
    CHECK(!step_value(c, -1, false));
    CHECK(*step_value(c, -1, true) == 2);
    CHECK(*step_value(c, +1, false) == 1);
    c.value = 2;
    CHECK(!step_value(c, +1, false) && *step_value(c, +1, true) == 0);
    c.disabled = true;
    CHECK(!step_value(c, +1, true));
    b3settings::Row s;
    s.kind = b3settings::RowKind::kSlider;
    s.levels = 11;
    s.value = 5;
    CHECK(value_count(s) == 11 && *step_value(s, +1, false) == 6 && *step_value(s, -1, false) == 4);
    b3settings::Row sec;
    sec.kind = b3settings::RowKind::kSection;
    CHECK(!step_value(sec, 1, true));
}

TEST(settings_rows_are_the_games) {
    b3settings::Settings st;
    b3settings::Content c = settings_content(st, "", false);
    // the in-game tabs without SAVES (the launcher's page; settingsui: its own LAUNCHER tab is drawn after them)
    CHECK(c.tabs.size() == 9);   // DISPLAY GRAPHICS EFFECTS CAR CONTROLS AUDIO GAME EXTRAS MODS
    for (const auto& t : c.tabs) CHECK(t.label != "SAVES");
    // settingsui (Env::launcher): a row that opens the launcher's HD Textures, Music and Controllers pages stands in for
    // the game's rows; OPEN THE LAUNCHER AT START is on the LAUNCHER tab, not GAME
    const b3settings::Row* hd = find_row(c, "HD TEXTURE PACK");
    CHECK(hd && hd->id == b3settings::kActionOpenHdPage && !hd->disabled);
    CHECK(!find_row(c, "REMOVE HD PACK") && !find_row(c, "HD TEXTURES"));
    const b3settings::Row* music = find_row(c, "MUSIC FOLDER");
    CHECK(music && music->id == b3settings::kActionOpenMusic && !find_row(c, "PLAYLIST"));
    const b3settings::Row* pads = find_row(c, "BUTTONS AND KEYS");
    CHECK(pads && pads->id == b3settings::kActionOpenControllers);
    CHECK(!find_row(c, "OPEN THE LAUNCHER AT START"));
    CHECK(b3settings::launcher_at_start_row(st).label == "OPEN THE LAUNCHER AT START" && b3settings::launcher_at_start_row(st).value == 1);
    st.hd_pack_dir = "/packs/b3";
    c = settings_content(st, "Folder chosen.", true);
    CHECK(find_row(c, "HD TEXTURES") && !find_row(c, "REMOVE HD PACK"));   // the switch here, the folder on the HD page
    // an edit through the row's step: the in-game rule, and the file the game reads
    const b3settings::Row* vs = find_row(c, "VSYNC");
    CHECK(vs && vs->value == 0);
    b3settings::Edit e;
    e.id = vs->id;
    e.value = *step_value(*vs, +1, true);
    CHECK(b3settings::apply_edit(st, e) && st.vsync);
    const fs::path dir = fresh("settings");
    CHECK(b3settings::save_file((dir / "pc_settings.ini").string(), st));
    b3settings::Settings back;
    CHECK(b3settings::load_file((dir / "pc_settings.ini").string(), back) && back == st && back.hd_pack_dir == "/packs/b3");
}

// settingsui: a picture's visible box (the Play page's logo: the whole of it, with a margin, inside the picture)
TEST(logo_visible_box) {
    ArtImage im;
    im.w = 8;
    im.h = 4;
    im.rgba.assign(8 * 4 * 4, 0);
    const auto opaque = [&](int x, int y) { im.rgba[(std::size_t(y) * 8 + std::size_t(x)) * 4 + 3] = 255; };
    PixelBox b = visible_box(im, 1);
    CHECK(b.x0 == 0 && b.y0 == 0 && b.x1 == 8 && b.y1 == 4);   // none visible: the whole picture
    opaque(2, 1);
    opaque(6, 2);
    b = visible_box(im);
    CHECK(b.x0 == 2 && b.y0 == 1 && b.x1 == 7 && b.y1 == 3);
    b = visible_box(im, 3);   // the margin, kept inside the picture
    CHECK(b.x0 == 0 && b.y0 == 0 && b.x1 == 8 && b.y1 == 4);
    im.rgba[(1 * 8 + 2) * 4 + 3] = 5;   // faint (under the threshold): not counted
    b = visible_box(im);
    CHECK(b.x0 == 6 && b.x1 == 7 && b.y0 == 2 && b.y1 == 3);
}

// settingsui: the tab strip: it fits when it can (padding first), else it scrolls so the chosen tab is whole, in view and
// clear of the arrows' room; every tab reachable that way
TEST(tab_strip_layout) {
    const std::vector<float> nine = {80, 85, 70, 40, 95, 55, 45, 50, 90};   // 610 of text
    StripLayout l = strip_layout(nine, 940, 0);
    CHECK(!l.over && l.shift == 0 && l.spans.front().first == 0 && std::fabs(l.spans.back().first + l.spans.back().second - l.total) < 0.01f);
    CHECK(l.total <= 940.5f);
    l = strip_layout(nine, 900, 8);   // padding down to 16 still fits: no scrolling
    CHECK(!l.over && l.shift == 0);
    for (std::size_t sel = 0; sel < nine.size(); ++sel) {   // a narrow strip: it scrolls
        l = strip_layout(nine, 500, sel);
        CHECK(l.over);
        const auto [x, w] = l.spans[sel];
        CHECK(x >= -0.01f && x + w <= 500 - kStripEdge + 0.01f);   // the chosen tab whole and clear of the right arrow
        if (sel == 0) CHECK(l.shift == 0);
        for (std::size_t k = 1; k < l.spans.size(); ++k) CHECK(std::fabs(l.spans[k].first - (l.spans[k - 1].first + l.spans[k - 1].second)) < 0.01f);
    }
    CHECK(strip_layout({}, 500, 0).spans.empty());
}

// settingsui: the window opens at 1280x720, or 1440x810 where the display has 900 or more points of usable height
TEST(window_size) {
    CHECK(default_window_size(1366, 728) == std::make_pair(1280, 720));     // a 1366x768 laptop
    CHECK(default_window_size(1280, 800) == std::make_pair(1280, 720));     // the Steam Deck
    CHECK(default_window_size(1920, 1040) == std::make_pair(1440, 810));    // 1080p less the task bar
    CHECK(default_window_size(1440, 899) == std::make_pair(1280, 720));
    CHECK(default_window_size(1024, 560) == std::make_pair(995, 560));       // a small display: inside its usable area, 16:9
    CHECK(default_window_size(1200, 900) == std::make_pair(1200, 675));      // tall but narrow: 1280x720 scaled to fit the width
    CHECK(kMinWindowW == 1024 && kMinWindowH == 576 && kMinWindowW * 9 == kMinWindowH * 16);
}

// ---- the Music page (the custom soundtrack: Settings::music_folder / playlist_mode, src/native/custom_music.h) ----

namespace {

// a tiny 16-bit PCM WAV (mono, 8 kHz, a few ms of a ramp)
void write_wav(const fs::path& p, unsigned frames = 80) {
    fs::create_directories(p.parent_path());
    std::string b;
    auto le = [&](std::uint32_t v, int n) { for (int k = 0; k < n; ++k) b += char((v >> (8 * k)) & 0xFF); };
    b += "RIFF";
    le(36 + frames * 2, 4);
    b += "WAVEfmt ";
    le(16, 4); le(1, 2); le(1, 2); le(8000, 4); le(16000, 4); le(2, 2); le(16, 2);
    b += "data";
    le(frames * 2, 4);
    for (unsigned k = 0; k < frames; ++k) le(std::uint32_t(std::int16_t(k * 100)) & 0xFFFF, 2);
    std::ofstream f(p, std::ios::binary);
    f << b;
}

const b3settings::Row* music_row(const std::vector<b3settings::Row>& rows, const std::string& label) {
    for (const auto& r : rows)
        if (r.label == label) return &r;
    return nullptr;
}

}  // namespace

TEST(music_rows_are_the_games) {
    b3settings::Settings st;
    std::vector<b3settings::Row> rows = music_rows(st);
    CHECK(music_row(rows, "MUSIC FOLDER") && !music_row(rows, "REMOVE MUSIC FOLDER"));
    const b3settings::Row pl = playlist_row(st);
    CHECK(pl.label == "PLAYLIST" && pl.kind == b3settings::RowKind::kChoice && !pl.disabled);
    CHECK((pl.values == std::vector<std::string>{"EA Trax only", "Custom only", "Mixed"}));
    CHECK(pl.value == 0);   // the default: the game's music untouched (the feature off)
    const b3settings::Row cv = custom_music_volume_row(st);   // musicvol1: the game's row, the same ini key
    CHECK(cv.label == "CUSTOM MUSIC VOLUME" && cv.kind == b3settings::RowKind::kSlider && cv.levels == 21 && cv.value == 10);
    st.music_folder = "/music/mine";
    rows = music_rows(st, "3 songs found.");
    CHECK(music_row(rows, "REMOVE MUSIC FOLDER") && music_row(rows, "PLAYLIST"));
    CHECK(music_row(rows, "MUSIC FOLDER")->values[0] == "mine");
    CHECK(music_row(rows, "MUSIC FOLDER")->description.find("3 songs found.") != std::string::npos);
    // the launcher's SETTINGS tabs leave the section to the Music page
    CHECK(!find_row(settings_content(st, "", false), "PLAYLIST"));
}

TEST(music_settings_round_trip) {
    const fs::path pref = fresh("music_pref");
    const std::string folder = utf8_of(pref / u8"My Músic = Punk");
    // the launcher's edits: the folder (a dialog's path), then PLAYLIST stepped on twice as its page steps a choice row,
    // saved to the file the game reads
    b3settings::Settings ls;
    ls.music_folder = folder;
    for (int k = 0; k < 2; ++k) {
        const b3settings::Row r = playlist_row(ls);
        b3settings::Edit e;
        e.id = r.id;
        e.value = *step_value(r, +1, true);
        CHECK(b3settings::apply_edit(ls, e));
    }
    CHECK(ls.playlist_mode == 2);
    CHECK(b3settings::save_file(utf8_of(settings_file(pref)), ls));
    // the game's reader: pc_settings.ini through b3settings (native_play's page), its MUSIC rows
    b3settings::Settings gs;
    CHECK(b3settings::load_file(utf8_of(settings_file(pref)), gs));
    CHECK(gs.music_folder == folder && gs.playlist_mode == 2 && gs == ls);
    b3settings::Env env;
    env.music = true;
    const b3settings::Content c = b3settings::build_content(gs, env);
    CHECK(find_row(c, "PLAYLIST") && find_row(c, "PLAYLIST")->value == 2);
    CHECK(find_row(c, "MUSIC FOLDER") && find_row(c, "MUSIC FOLDER")->values[0] == "My Músic = Punk");
    // and back: the game's page steps PLAYLIST to Custom only and saves; the launcher reads it
    b3settings::Edit e;
    e.id = find_row(c, "PLAYLIST")->id;
    e.value = 1;
    CHECK(b3settings::apply_edit(gs, e) && gs.playlist_mode == 1);
    CHECK(b3settings::save_file(utf8_of(settings_file(pref)), gs));
    b3settings::Settings back;
    CHECK(b3settings::load_file(utf8_of(settings_file(pref)), back) && back == gs);
    CHECK(playlist_row(back).value == 1 && back.music_folder == folder);
    // REMOVE MUSIC FOLDER: the empty folder, saved
    back.music_folder.clear();
    CHECK(b3settings::save_file(utf8_of(settings_file(pref)), back));
    b3settings::Settings cleared;
    CHECK(b3settings::load_file(utf8_of(settings_file(pref)), cleared) && cleared.music_folder.empty() && cleared.playlist_mode == 1);
}

TEST(other_music_apps_on_the_music_page) {
    // nowplaying1: the in-game OTHER MUSIC APPS row (the same values and words), its edits saved for the game, and the
    // page's "Detected" line
    const fs::path pref = fresh("now_playing_pref");
    b3settings::Settings ls;
    b3settings::Row r = other_music_apps_row(ls);
    CHECK(r.label == "OTHER MUSIC APPS" && r.id == 91 && r.value == 0);
#if !defined(__APPLE__)
    CHECK(!r.disabled);
    b3settings::Edit e;
    e.id = r.id;
    e.value = *step_value(r, +1, true);
    CHECK(b3settings::apply_edit(ls, e) && ls.other_music_apps == 1);
    CHECK(b3settings::save_file(utf8_of(settings_file(pref)), ls));
    b3settings::Settings gs;
    CHECK(b3settings::load_file(utf8_of(settings_file(pref)), gs) && gs.other_music_apps == 1 && gs == ls);
    r = other_music_apps_row(gs, "Spotify: Band - Song, playing");
    CHECK(r.value == 1 && r.description.find("Now: Spotify: Band - Song, playing.") != std::string::npos);
#else
    CHECK(r.disabled);
#endif
    int level = -1;
    CHECK(now_playing_status(false, true, false, false, "", "", &level).rfind("Off: nothing is read", 0) == 0 && level == 0);
    CHECK(now_playing_status(true, true, false, false, "off", "", &level).rfind("Looking", 0) == 0 && level == 0);
    CHECK(now_playing_status(true, true, true, false, "no session D-Bus", "", &level).find("no session D-Bus") != std::string::npos && level == 2);
    CHECK(now_playing_status(true, true, true, true, "", "nothing playing", &level).rfind("No music app is playing", 0) == 0 && level == 1);
    CHECK(now_playing_status(true, true, true, true, "", "Spotify: Band - Song, playing", &level) == "Now: Spotify: Band - Song, playing." && level == 1);
    CHECK(now_playing_status(true, false, false, false, "", "", &level).find("macOS") != std::string::npos && level == 2);
}

TEST(music_folder_scan) {
    const fs::path d = fresh("music");
    CHECK(!check_music_folder(kTmp / "nope").exists);
    MusicCheck m = check_music_folder(d);
    CHECK(m.exists && m.songs == 0 && m.first.empty());
    write_wav(d / "Album A" / "01 Band One - First.wav");
    write_wav(d / "Sub" / u8"Déeper" / "Second.WAV");   // a subfolder's, the extension in any case
    touch(d / "notes.txt");
    touch(d / "Album A" / "cover.jpg");
    m = check_music_folder(d);
    CHECK(m.exists && m.songs == 2 && m.first.size() == 2 && m.error.empty());
    if (m.first.size() == 2) {   // the game's order (by path) and its names (the file name's, the folder as the album)
        CHECK(m.first[0].artist == "Band One" && m.first[0].title == "First" && m.first[0].album == "Album A");
        CHECK(m.first[1].title == "Second" && m.first[1].album == "Déeper");
    }
    m = check_music_folder(d, 1);
    CHECK(m.songs == 2 && m.first.size() == 1);
}

TEST(keyboard_table) {
    using namespace b3native::input;
    const auto rows = key_rows(default_key_map());
    auto row = [&](std::uint16_t sc) -> const KeyRow* {
        for (const auto& r : rows)
            if (r.scancode == sc) return &r;
        return nullptr;
    };
    CHECK(rows.size() == 25);   // fe1: V (Square in menus)
    CHECK(row(sc::V) && row(sc::V)->menus == "Square" && row(sc::V)->driving.empty());
    CHECK(row(sc::Left) && row(sc::Left)->menus == "Left" && row(sc::Left)->driving == "Steer left");
    CHECK(row(sc::W) && row(sc::W)->menus == "Up" && row(sc::W)->driving == "Accelerate, Aftertouch");
    CHECK(row(sc::Space) && row(sc::Space)->menus == "Cross" && row(sc::Space)->driving == "Boost");
    CHECK(row(sc::Escape) && row(sc::Escape)->menus == "Start" && row(sc::Escape)->driving == "Pause");
    CHECK(row(sc::Return) && row(sc::Return)->driving == "Accelerate");
    CHECK(rows[0].scancode == sc::Left);   // the map's order
}

#ifndef _WIN32
TEST(spawn_with_a_log) {
    const fs::path dir = fresh("spawn");
    std::string err;
    auto c = spawn("/bin/sh", {"-c", "echo out; echo err 1>&2; pwd; exit 3"}, dir, dir / "run.log", &err);
    CHECK(c.has_value());
    std::optional<int> code;
    for (int k = 0; k < 500 && !code; ++k) {
        code = poll_exit(*c);
        if (!code) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(code && *code == 3);
    std::ifstream f(dir / "run.log");
    std::string all((std::istreambuf_iterator<char>(f)), {});
    CHECK(all.find("out\n") != std::string::npos && all.find("err\n") != std::string::npos);
    CHECK(all.find(fs::absolute(dir).filename().string()) != std::string::npos);   // ran in `dir`
    CHECK(fs::current_path().filename() != dir.filename());                         // the launcher's own folder kept
    // a missing program: an error at once (glibc), or a child that ends with 127 (other C libraries)
    err.clear();
    auto bad = spawn(dir / "no-such-program", {}, dir, dir / "x.log", &err);
    if (bad) {
        std::optional<int> b;
        for (int k = 0; k < 500 && !b; ++k) {
            b = poll_exit(*bad);
            if (!b) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        CHECK(b && *b == 127);
    } else {
        CHECK(err.find("no-such-program") != std::string::npos);
    }
}
#endif

// ---- the game's look (gameart.h) ----

namespace {

void put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v) {
    if (b.size() < at + 4) b.resize(at + 4);
    for (int k = 0; k < 4; ++k) b[at + std::size_t(k)] = std::uint8_t(v >> (8 * k));
}
void putf(std::vector<std::uint8_t>& b, std::size_t at, float f) {
    std::uint32_t v;
    std::memcpy(&v, &f, 4);
    put32(b, at, v);
}

// A font definition as the game program stores it: "3rev", scales, the buckets, glyphs for `codes`
std::vector<std::uint8_t> font_def(const std::u16string& codes) {
    std::vector<std::uint8_t> b(0x220 + 0x20 * codes.size(), 0);
    put32(b, 0, 0x76657233u);
    putf(b, 8, 4.0f);
    putf(b, 12, 4.0f);
    putf(b, 16, 0.8f);
    put32(b, 0x1C, std::uint32_t(0x220 + 0x20 * (codes.size() - 1)));
    for (unsigned i = 0; i < 0x80u; ++i) put32(b, 0x20 + 4 * i, 0x220);
    for (std::size_t k = 0; k < codes.size(); ++k) {
        const std::size_t at = 0x220 + 0x20 * k;
        putf(b, at, 0.1f * float(k));   // u
        putf(b, at + 8, 0.05f);         // w
        putf(b, at + 12, 0.1f);         // h
        putf(b, at + 16, 0.01f);        // ox
        putf(b, at + 20, 0.02f);        // oy
        putf(b, at + 24, 0.06f);        // advance
        b[at + 28] = std::uint8_t(codes[k]);
        b[at + 29] = std::uint8_t(codes[k] >> 8);
    }
    return b;
}

}  // namespace

TEST(font_definitions) {
    const auto b = font_def(u"AB ");
    GameFont f;
    CHECK(parse_font_def(b.data(), b.size(), f));
    CHECK(f.glyphs.size() == 3 && f.scale_x == 4.0f && f.glyphs[1].code == u'B');
    CHECK(f.has(u'A') && !f.has(u'Z'));
    CHECK(f.find(u'Z') == &f.glyphs.back());   // the game's lookup: the last glyph
    CHECK_NEAR(f.line(), 0.12, 1e-6);
    // GetStringWidth: -ox, the advances, then the last glyph's ox + w; x scale x size
    CHECK_NEAR(f.width(u"AB", 2.0f), (-0.01 + 0.06 + 0.01 + 0.05) * 4.0 * 2.0, 1e-5);
    CHECK_NEAR(f.size_for(48.0f) * f.line() * f.scale_y, 48.0, 1e-4);
    std::vector<std::uint8_t> bad = b;
    put32(bad, 0, 0);
    CHECK(!parse_font_def(bad.data(), bad.size(), f));
    CHECK(!parse_font_def(b.data(), 0x100, f));   // shorter than the bucket table
    bad = b;
    put32(bad, 0x1C, 0x10000);                     // the last glyph past the end
    CHECK(!parse_font_def(bad.data(), bad.size(), f));
}

TEST(elf_segments_and_fonts_fallback) {
    // a 32-bit ELF with one PT_LOAD of 0x100 bytes at 0x00100000 (file offset 0x100)
    ElfFile e;
    e.bytes.assign(0x200, 0);
    std::memcpy(e.bytes.data(), "\x7F" "ELF\x01\x01", 6);
    put32(e.bytes, 0x1C, 0x34);
    e.bytes[0x2A] = 32;
    e.bytes[0x2C] = 1;
    put32(e.bytes, 0x34, 1);            // PT_LOAD
    put32(e.bytes, 0x34 + 4, 0x100);    // offset
    put32(e.bytes, 0x34 + 8, 0x00100000);
    put32(e.bytes, 0x34 + 16, 0x100);   // file size
    put32(e.bytes, 0x110, 0xCAFEF00D);
    CHECK(e.parse());
    CHECK(e.offset_of(0x00100010) && *e.offset_of(0x00100010) == 0x110);
    CHECK(e.u32(0x00100010) && *e.u32(0x00100010) == 0xCAFEF00Du);
    CHECK(!e.offset_of(0x001000FE, 4));   // past the segment
    CHECK(!e.offset_of(0x00500000));
    // not the retail program: no fonts (the launcher keeps its plain look)
    GameFont fonts[3];
    std::string why;
    CHECK(!load_game_fonts(e, fonts, &why) && !why.empty());
    ElfFile junk;
    junk.bytes.assign(64, 0);
    CHECK(!junk.parse());
    // no texture dictionary
    const std::uint8_t zeros[64] = {};
    CHECK(!txd_texture(zeros, sizeof zeros, "Halo"));
}

TEST(game_art_lookup) {
    const fs::path d = fresh("artcase");
    touch(d / "Data" / "Global.txd");
    // the same file (on a case-insensitive disk, macOS / Windows, the path keeps the asked spelling)
    const auto same = [](const fs::path& a, const fs::path& b) {
        std::error_code ec;
        return !a.empty() && fs::equivalent(a, b, ec);
    };
    CHECK(same(find_ci(d, "DATA/GLOBAL.TXD"), d / "Data" / "Global.txd"));
    CHECK(same(find_ci(d, "data\\global.txd"), d / "Data" / "Global.txd"));
    CHECK(find_ci(d, "DATA/FRONTEND.TXD").empty());
    CHECK(to_u16("Caf\xC3\xA9 \xE2\x80\xA6") == u"Café …");
    CHECK(to_u16("\xFF") == u"?");
    // no game data: the plain look, saying why
    const GameArt none = load_game_art(fs::path());
    CHECK(!none.ok() && !none.why.empty());
    const GameArt empty = load_game_art(d);
    CHECK(!empty.ok() && empty.images.empty());
}

#ifdef B3_GAME_DIR
TEST(game_art_from_the_disc) {
    const GameArt a = load_game_art(B3_GAME_DIR);
    CHECK(a.ok());
    CHECK(a.font[kGlobalFont].glyphs.size() == 166 && a.font[kHeadFont].glyphs.size() == 30 && a.font[kSmallFont].glyphs.size() == 166);
    CHECK(a.font[kGlobalFont].tex.w == 256 && a.font[kHeadFont].tex.w == 128 && a.font[kHeadFont].tex.h == 256);
    CHECK(a.font[kGlobalFont].has(u'a') && a.font[kGlobalFont].has(u'~') && !a.font[kHeadFont].has(u'W'));
    for (const char* n : {"B3Logo", "grid", "titlescreen_logo", "Halo"}) CHECK(a.image(n) != nullptr);
    if (const ArtImage* h = a.image("Halo")) {   // the arc: transparent away from its line
        CHECK(h->w == 256 && h->rgba[3] == 0 && h->rgba[(255 * 256 + 255) * 4 + 3] == 0);
    }
}
#endif

// ghvariant (b3port/game_program.h): the programs the port runs. With the files (B3_GAME_DIR's retail SLUS_210.50 and
// $B3_TEST_VARIANT_PROGRAM, a player's online-server patched copy; game data: never in the repo, the test skips without
// them): the variant is accepted, differs only in the 4 places named there, and what the host reads from the program
// (the three fonts, the sun-flare table) comes out the same from both.
TEST(program_variants) {
    using b3port::known_program;
    const b3port::KnownProgram* r = known_program(b3port::kRetailProgramSize, b3port::kRetailProgramFnv);
    CHECK(r && r->retail);
    const b3port::KnownProgram* v = known_program(b3port::kRetailProgramSize, 0xeeeadf1d5e0bcfcbull);
    CHECK(v && !v->retail && std::string(v->name).find("online-server") != std::string::npos);
    CHECK(!known_program(b3port::kRetailProgramSize, 0x1234) && !known_program(4073815, b3port::kRetailProgramFnv));
    // a replay's "ram_hash": none the full hash, "2" masked, anything else refused (native_play names it)
    const std::string two = "2", three = "3", empty;
    CHECK(b3port::ram_hash_form(nullptr) == 0 && b3port::ram_hash_form(&two) == 1);
    CHECK(b3port::ram_hash_form(&three) == -1 && b3port::ram_hash_form(&empty) == -1);
    const char* game = std::getenv("B3_GAME_DIR");
    const char* var = std::getenv("B3_TEST_VARIANT_PROGRAM");
    if (!game || !var || !fs::exists(fs::path(game) / "SLUS_210.50") || !fs::exists(var)) {
        std::printf("  (no retail / variant program: skipped the file checks)\n");
        return;
    }
    const auto read = [](const fs::path& p) {
        std::ifstream f(p, std::ios::binary);
        return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(f)), {});
    };
    ElfFile a, b;
    a.bytes = read(fs::path(game) / "SLUS_210.50");
    b.bytes = read(var);
    CHECK(a.parse() && b.parse());
    const auto fnv = [](const std::vector<std::uint8_t>& d) {
        std::uint64_t h = 0xcbf29ce484222325ull;
        for (std::uint8_t x : d) h = (h ^ x) * 0x100000001b3ull;
        return h;
    };
    CHECK(known_program(a.bytes.size(), fnv(a.bytes)) == r && known_program(b.bytes.size(), fnv(b.bytes)) == v);
    // the differences: the four places, none in what the host reads (by virtual address through the ELF's segments)
    std::vector<std::pair<std::size_t, std::size_t>> runs;
    for (std::size_t i = 0; i < a.bytes.size() && a.bytes.size() == b.bytes.size(); ++i)
        if (a.bytes[i] != b.bytes[i]) {
            if (!runs.empty() && i <= runs.back().second + 8) runs.back().second = i + 1;
            else runs.push_back({i, i + 1});
        }
    CHECK(runs.size() == 4);
    const std::size_t expect[4] = {0x16BFF8, 0x3C6F61, 0x3C9217, 0x3D39D7};
    for (std::size_t k = 0; k < runs.size() && k < 4; ++k) CHECK(runs[k].first >= expect[k] && runs[k].first < expect[k] + 4);
    const std::pair<std::uint32_t, std::uint32_t> reads[] = {{0x4BB610u, 0x4BB610u + 12 * 0x18}, {0x4E1978u, 0x4E1979u}, {0x4E1584u, 0x4E1598u}};
    for (const auto& [lo, hi] : reads) {
        const auto off = a.offset_of(lo, hi - lo);
        CHECK(off.has_value());
        for (const auto& [s0, s1] : runs) CHECK(!off || *off + (hi - lo) <= s0 || s1 <= *off);
    }
    // the fonts (and the dictionaries their textures come from) and the flare table: the same from both
    GameFont fa[3], fb[3];
    CHECK(load_game_fonts(a, fa) && load_game_fonts(b, fb));
    for (int f = 0; f < 3; ++f) {
        CHECK(fa[f].glyphs.size() == fb[f].glyphs.size() && fa[f].tex.rgba == fb[f].tex.rgba && fa[f].scale_x == fb[f].scale_x);
        for (std::size_t g = 0; g < fa[f].glyphs.size() && g < fb[f].glyphs.size(); ++g)
            CHECK(std::memcmp(&fa[f].glyphs[g], &fb[f].glyphs[g], sizeof(FontGlyph)) == 0);
    }
    b3asset::SunFlareTable ta, tb;
    CHECK(b3asset::read_sun_flare_table((fs::path(game) / "SLUS_210.50").string(), ta) && b3asset::read_sun_flare_table(var, tb));
    CHECK(ta.valid && tb.valid && std::memcmp(ta.sec, tb.sec, sizeof ta.sec) == 0 && ta.secondaries == tb.secondaries);
}

// online M7: a field with a limit (the player's name: 15) takes whole characters up to it, typed or pasted
TEST(text_field_limit) {
    TextEdit e;
    e.max_chars = 15;
    e.insert("a very long player name");
    CHECK(e.text == "a very long pla" && e.cursor == 15);
    e.insert("x");
    CHECK(e.text == "a very long pla");
    e.erase_back();
    e.insert("\xC3\xA9zz");   // one character left: the whole "é"
    CHECK(e.text == "a very long pl\xC3\xA9" && e.cursor == e.text.size());
    TextEdit f;   // no limit
    f.insert(std::string(40, 'a'));
    CHECK(f.text.size() == 40);
}

// osk1: a text field's cursor (UTF-8 whole characters), Backspace / Delete, pasted paths
TEST(text_field_cursor) {
    TextEdit e("ab\xC3\xA9");   // "abé": the cursor at the end
    CHECK(e.cursor == 4);
    e.left();
    CHECK(e.cursor == 2);   // before the two-byte é
    e.insert("X");
    CHECK(e.text == "abX\xC3\xA9" && e.cursor == 3);
    CHECK(e.erase_forward());
    CHECK(e.text == "abX" && e.cursor == 3);
    CHECK(!e.erase_forward());
    e.home();
    CHECK(!e.erase_back());
    e.end();
    e.insert("\xC3\xBC");   // ü
    CHECK(e.erase_back() && e.text == "abX");
    e.set("");
    CHECK(e.empty() && e.cursor == 0);
    CHECK(utf8_prev("a\xC3\xA9", 3) == 1 && utf8_next("a\xC3\xA9", 1) == 3 && utf8_next("a", 1) == 1);
    CHECK(clean_pasted_path("\"C:\\Games\\Burnout 3\"\r\n") == "C:\\Games\\Burnout 3");
}

// osk1: the on-screen keyboard: every key reachable with the D-pad, every character a path needs on a key, the
// layers, Shift for one character / caps lock, the result keys
TEST(on_screen_keyboard) {
    for (bool sys : {false, true}) {
        const std::vector<OskKey> keys = osk_layout(sys);
        CHECK((osk_find(keys, OskKind::kSystem) >= 0) == sys);
        for (int r = 0; r < kOskRows; ++r) {   // each row fills its 13 units, keys side by side
            float w = 0;
            for (const OskKey& k : keys)
                if (k.row == r) w += k.w;
            CHECK_NEAR(w, kOskRowUnits, 1e-4);
        }
        // from the first key every key is reached by the four moves
        std::vector<char> seen(keys.size(), 0);
        std::vector<int> q{0};
        seen[0] = 1;
        for (std::size_t i = 0; i < q.size(); ++i)
            for (auto [dx, dy] : {std::pair{0, -1}, std::pair{0, 1}, std::pair{-1, 0}, std::pair{1, 0}}) {
                const int n = osk_move(keys, q[i], dx, dy);
                CHECK(n >= 0 && n < int(keys.size()));
                if (!seen[std::size_t(n)]) { seen[std::size_t(n)] = 1; q.push_back(n); }
            }
        CHECK(q.size() == keys.size());
    }
    const std::vector<OskKey> keys = osk_layout(false);
    for (char c : std::string("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_:\\./~ ,()[]{}'!@#$%&=+;")) {
        int key = -1;
        OskLayer l{};
        CHECK(osk_find_char(keys, std::string(1, c), key, l));
    }
    // Up / Down keep the column: from "q" down to "a", up to "1"; along a row Right wraps round
    int q = -1, a = -1, one = -1, dash = -1;
    OskLayer l{};
    osk_find_char(keys, "q", q, l);
    osk_find_char(keys, "a", a, l);
    osk_find_char(keys, "1", one, l);
    osk_find_char(keys, "-", dash, l);
    CHECK(osk_move(keys, q, 0, 1) == a && osk_move(keys, q, 0, -1) == one);
    CHECK(osk_move(keys, osk_find(keys, OskKind::kBackspace), 1, 0) == one && osk_move(keys, one, -1, 0) == osk_find(keys, OskKind::kBackspace));
    CHECK(osk_move(keys, dash, 1, 0) == osk_find(keys, OskKind::kBackspace));
    // typing: Shift is for one character, twice caps lock; the symbols layer
    OskState st;
    TextEdit e;
    osk_press(st, keys, osk_find(keys, OskKind::kShift), e);
    CHECK(st.layer == OskLayer::kUpper && !st.caps);
    osk_press(st, keys, q, e);
    CHECK(e.text == "Q" && st.layer == OskLayer::kLower);
    osk_press(st, keys, q, e);
    CHECK(e.text == "Qq");
    osk_press(st, keys, osk_find(keys, OskKind::kShift), e);
    osk_press(st, keys, osk_find(keys, OskKind::kShift), e);
    CHECK(st.caps && osk_label(keys[std::size_t(osk_find(keys, OskKind::kShift))], st.layer) == "Shift");
    osk_press(st, keys, a, e);
    osk_press(st, keys, a, e);
    CHECK(e.text == "QqAA" && st.layer == OskLayer::kUpper);
    osk_press(st, keys, osk_find(keys, OskKind::kSymbols), e);
    CHECK(st.layer == OskLayer::kSymbols && !st.caps);
    osk_press(st, keys, one, e);
    CHECK(e.text == "QqAA!");
    osk_press(st, keys, osk_find(keys, OskKind::kLeft), e);
    osk_press(st, keys, osk_find(keys, OskKind::kSpace), e);
    CHECK(e.text == "QqAA !" && e.cursor == 5);
    osk_press(st, keys, osk_find(keys, OskKind::kBackspace), e);
    CHECK(e.text == "QqAA!");
    CHECK(osk_press(st, keys, osk_find(keys, OskKind::kPaste), e) == OskResult::kPaste);
    CHECK(osk_press(st, keys, osk_find(keys, OskKind::kDone), e) == OskResult::kDone);
    CHECK(osk_press(st, keys, osk_find(keys, OskKind::kCancel), e) == OskResult::kCancel);
    osk_press(st, keys, osk_find(keys, OskKind::kClear), e);
    CHECK(e.empty());
    // the pad's Y: lower -> upper -> symbols -> lower
    OskState y;
    osk_cycle_layer(y);
    CHECK(y.layer == OskLayer::kUpper);
    osk_cycle_layer(y);
    CHECK(y.layer == OskLayer::kSymbols);
    osk_cycle_layer(y);
    CHECK(y.layer == OskLayer::kLower);
}

// osk1: the folder list: folders first, then the files asked for, ignoring case; hidden names left out; the folder
// above; mounted media under /run/media/<user>
TEST(folder_list) {
    const fs::path d = fresh("browse");
    for (const char* f : {"beta", "Alpha", ".hidden", "Gamma/inner"}) fs::create_directories(d / f);
    touch(d / "disc.ISO");
    touch(d / "b.bin");
    touch(d / "notes.txt");
    touch(d / ".secret.iso");
    const BrowseList l = list_folder(d, {"iso", "bin"});
    CHECK(l.ok);
    CHECK(l.entries.size() == 5);
    if (l.entries.size() == 5) {
        CHECK(l.entries[0].name == "Alpha" && l.entries[0].folder);
        CHECK(l.entries[1].name == "beta" && l.entries[2].name == "Gamma");
        CHECK(l.entries[3].name == "b.bin" && !l.entries[3].folder && l.entries[4].name == "disc.ISO");
    }
    CHECK(l.other_files == 1);   // notes.txt (the hidden ones are not counted)
    const BrowseList only = list_folder(d, {});
    CHECK(only.entries.size() == 3 && only.other_files == 3);
    const BrowseList limited = list_folder(d, {"iso", "bin"}, 2);
    CHECK(limited.more && limited.entries.size() == 2);
    CHECK(!list_folder(d / "missing", {}).ok);
    CHECK(has_extension("x/y.Zip", {"zip"}) && !has_extension("x/zip", {"zip"}) && !has_extension("x/y.", {""}));
    CHECK(parent_folder(d / "Gamma") == d.lexically_normal());
    CHECK(parent_folder(d / "Gamma" / "") == d.lexically_normal());
    CHECK(is_root_folder(fs::path("/")) && !is_root_folder(d));
    CHECK(parent_folder(fs::path("/")) == fs::path("/"));
    // /run/media/<user>/<label> (the user's own folder: its media), /run/media/<label>, another user's folder too when readable
    const fs::path media = fresh("media");
    fs::create_directories(media / "deck" / "SD card");
    fs::create_directories(media / "mmcblk0p1");
    const std::vector<BrowsePlace> m = mounted_media({media, media / "missing"}, "deck");
    CHECK(m.size() == 2);
    if (m.size() == 2) {
        CHECK(m[0].label == "SD card" && m[0].path == media / "deck" / "SD card");
        CHECK(m[1].label == "mmcblk0p1");
    }
    // the places: each once, only folders that are there
    const std::vector<BrowsePlace> p = browse_places({{"Here", d}, {"Again", d / ""}, {"Gone", d / "missing"}, {"Gamma", d / "Gamma"}});
    CHECK(p.size() >= 2 && p[0].label == "Here" && p[1].label == "Gamma");
}

// online: the ONLINE page's words in the six languages (include/b3settings/i18n.h), and its launcher.ini lines
TEST(online_page_translated_and_kept) {
    static const char* const kWords[] = {
        "Online",
        "Play the game's own online mode with friends: one of you hosts, the others join.",
        "Your name",
        "Shown to the players you meet.",
        "The game's own account pages are filled in from it.",
        "Not set",
        "Your name for online play.",
        "Change it here.",
        "Type the name the players you meet will see (up to 15 characters).",
        "Host a game",
        "Start the game as the host: your game holds the lobby, and the others join you.",
        "In the game: ONLINE, then CREATE GAME.",
        "Players on my network: ON",
        "Players on my network: OFF",
        "On: players on this computer's network (your home network, or a VPN such as Tailscale) can join.",
        "Off: only another game on this computer can join (for trying it out).",
        "Your address",
        "No network address found: check that this computer is connected.",
        "Invite code",
        "Give the players the invite code or the address. Over the internet, your router must forward UDP port {} to this computer.",
        "HOST A GAME",
        "Starts the game as the host.",
        "Join a game",
        "Paste the host's invite code, or type its address.",
        "In the game: ONLINE, then JOIN GAME.",
        "Type or paste...",
        "The host's invite code (as XXXX-XXXX-XXXX-XXX) or its address (as 192.168.1.20).",
        "Type or paste (Ctrl+V) the host's invite code or address.",
        "The host",
        "Not valid",
        "JOIN THE GAME",
        "Starts the game and joins the host at {}.",
        "Type or paste the host's invite code or address first.",
        "This is not an invite code: it has a character a code never has.",
        "Type or paste the host's invite code.",
        "This code is not complete: check that every character was copied.",
        "This code is too short: check that every character was copied.",
        "This code was made by another version of the game.",
        "This code has a typo: check it against the host's.",
        "This code holds an address no one can reach.",
        "This is not an address: type four numbers with dots, as 192.168.1.20, and the port after a colon if it is not the usual one.",
        "Export key...",
        "Saves your player key to a file: to play as you on another computer, or to keep a copy. Whoever has the file can play as you.",
        "Import key...",
        "Uses a player key from a file (one you exported on another computer): you then appear as that player here.",
        "You appear as {}.",
        "Your player key and tag are made the first time you play online.",
        "Not saved: {}",
        "Cannot write the player key file.",
        "Player key saved to {}.",
        "This is not a Burnout 3 player key file.",
        "This player key file is damaged.",
        "There is no player key yet.",
        "This computer gave no random numbers for a key.",
        "Replace your player key?",
        "Your current key is replaced by the one in the file: you will appear as {}. A backup of your current key is kept.",
        "Replace my key",
        "Player key imported: you now appear as {}.",
        "Last time, the host at {} was not the one of your invite code: the game did not join it.",
        "It answered as {}.",
        "The code was made by #{}.",
        "Ask the host for a new invite code.",
        "Lobby servers",
        "Servers a community runs (b3lobby): everyone on one finds the others' games in the game's own ONLINE pages. The launcher lists none of its own: add the ones you are given.",
        "Join",
        "Starts the game and joins the server at {}.",
        "Takes this server off your list.",
        "Add a server...",
        "Adds a lobby server to your list: its invite code or address, then a name.",
        "Add a lobby server",
        "Type or paste the server's invite code or address.",
        "Its name in your list",
        "Type a name for this server (up to 24 characters).",
        "Open my router's port when I host: ON",
        "Open my router's port when I host: OFF",
        "On: when you host, the game asks your router (UPnP or NAT-PMP) to forward its two UDP ports to this computer for as long as you host, and removes them afterwards. Off: forward UDP ports 47100 and 47101 yourself.",
        "Get an internet invite code",
        "Asks a public address server (STUN: Google's or Cloudflare's) for this computer's internet address, and your router to open the game's ports if you allow it, then shows a code for players on the internet.",
        "Internet address",
        "Asking for your internet address...",
        "Internet invite code",
        "Your internet address could not be found: {}",
        "The code then holds this computer's network address only.",
        "Router",
        "Not asked (your setting).",
        "Forward UDP ports 47100 and 47101 to this computer in your router's settings.",
        "UDP ports 47100 and 47101 opened with {}: the game keeps them open while you host.",
        "Not opened: {}",
        "Copy the invite code",
        "Copy the internet invite code",
        "Copies the code, to paste in a message to the players.",
        "Copied: {}",
        "No public address server answered (STUN).",
        "The public address servers' names could not be looked up: is this computer on the internet?",
        "{} (an address: the host's key is not checked)",
    };
    for (const b3settings::i18n::Table& t : b3settings::i18n::kTables)
        for (const char* w : kWords) {
            bool found = false;
            for (std::size_t k = 0; k < t.count && !found; ++k) found = std::strcmp(t.entries[k].en, w) == 0 && t.entries[k].text[0] != 0;
            if (!found) std::printf("  %s lacks: %s\n", t.code, w);
            CHECK(found);
        }
    Config c;
    c.online_name = "b3player";
    c.online_join = "7G2A-0D1F-ZZZZ-Q8M";
    c.online_lan = true;
    const std::string ini = config_to_ini(c);
    CHECK(ini.find("online_name = b3player\n") != std::string::npos && ini.find("online_lan = 1\n") != std::string::npos);
    CHECK(config_from_ini(ini) == c);
    CHECK(config_to_ini(Config{}).find("online_") == std::string::npos);   // nothing written when not set
    c.online_map = false;   // the router's ports: on unless turned off
    CHECK(config_to_ini(c).find("online_map = 0\n") != std::string::npos && config_from_ini(config_to_ini(c)) == c && Config{}.online_map);
    c.online_servers = {"Community|7G2A-0D1F-ZZZZ-Q8M", "LAN|192.168.1.50"};   // online M8: the server list, kept in order
    CHECK(config_from_ini(config_to_ini(c)) == c && config_to_ini(c).find("online_server = LAN|192.168.1.50\n") != std::string::npos);
}

// olddriver (include/b3report/gpu_driver.h): an NVIDIA driver older than the floor named by its year (a player's 511.65,
// January 2022, drew the cars see-through under MSAA; the current driver did not); ANTI-ALIASING's sentence only then,
// every word in the six languages
TEST(old_nvidia_driver_notice) {
    using namespace b3port;
    CHECK(nvidia_driver_major("NVIDIA GeForce RTX 3050 Laptop GPU (vulkan; driver NVIDIA 511.65.0.0 [511.65])") == 511);
    CHECK(old_nvidia_driver_year("NVIDIA GeForce RTX 3050 Laptop GPU (vulkan; driver NVIDIA 511.65.0.0 [511.65])") == 2022);
    CHECK(old_nvidia_driver_year("NVIDIA GeForce RTX 4080 SUPER (vulkan; driver NVIDIA 617.14.0.0 [617.14])") == 0);
    CHECK(old_nvidia_driver_year("NVIDIA GeForce GTX 1060 (vulkan; driver NVIDIA 456.71)") == 2020);
    CHECK(old_nvidia_driver_year("NVIDIA GeForce RTX 3070 (vulkan; driver NVIDIA 527.56)") == 0);   // (the floor itself: fine)
    CHECK(old_nvidia_driver_year("AMD Radeon RX 6800 (vulkan; driver AMD open-source driver 2.0.279)") == 0);
    CHECK(old_nvidia_driver_year("") == 0 && old_nvidia_driver_year("no GPU device: x") == 0);
    CHECK(old_nvidia_driver_year("x (vulkan; driver NVIDIA abc)") == 0);
    // ANTI-ALIASING's description: the sentence with the year only when the launcher found an old driver
    auto aa_desc = [](const std::string& year) {
        set_old_driver_year(year);
        const b3settings::Content c = settings_content(b3settings::Settings{}, "", false);
        for (const auto& t : c.tabs)
            for (const auto& r : t.rows)
                if (r.label == "ANTI-ALIASING") return r.description;
        return std::string();
    };
    CHECK(aa_desc("").find("graphics driver") == std::string::npos);
    CHECK(aa_desc("2022").find("Your graphics driver is from 2022: if cars look see-through") != std::string::npos);
    CHECK(aa_desc("2022").find("update it from nvidia.com/drivers.") != std::string::npos);   // (the default page)
    set_old_driver_year("2021", "amd.com/support");
    {
        const b3settings::Content c = settings_content(b3settings::Settings{}, "", false);
        std::string d;
        for (const auto& t : c.tabs)
            for (const auto& r : t.rows)
                if (r.label == "ANTI-ALIASING") d = r.description;
        CHECK(d.find("Your graphics driver is from 2021: if cars look see-through with anti-aliasing on, update it from amd.com/support.") != std::string::npos);
        // (its translation carries both: the French table's pattern with two {})
        CHECK(b3settings::translate_text(" Your graphics driver is from 2021: if cars look see-through with anti-aliasing on, update it from amd.com/support.", "FR")
                  .find("amd.com/support") != std::string::npos);
    }
    set_old_driver_year("");
    static const char* const kWords[] = {"Your graphics driver is from {}.",
                                         "If cars look see-through or the picture looks wrong, update it from {}.",
                                         "Driver page", "Opens the driver page ({}) in your browser.",
                                         "Your graphics driver is from {}: if cars look see-through with anti-aliasing on, update it from {}."};
    for (const b3settings::i18n::Table& t : b3settings::i18n::kTables)
        for (const char* w : kWords) {
            bool found = false;
            for (std::size_t k = 0; k < t.count && !found; ++k) found = std::strcmp(t.entries[k].en, w) == 0 && t.entries[k].text[0] != 0;
            if (!found) std::printf("  %s lacks: %s\n", t.code, w);
            CHECK(found);
        }
}

// olddriver2: AMD and Intel drivers recognised from the GPU description the launcher makes (sysinfo.cpp gpu_description:
// "<name> (<api>; driver <driverName> <version> [<driverInfo>])"), with the driver fields Windows drivers report: AMD's
// driverName "AMD proprietary driver" and driverInfo the Adrenalin release ("25.5.1 (LLPC)", "21.10.2"); Intel's
// driverName "Intel Corporation", driverInfo "Intel driver", and the version SDL prints for it ("%d.%d" of the raw
// driverVersion: 1655853 -> 101.1069 for 30.0.101.1069, Geeks3D 2021-11-12; 1656778 -> 101.1994, 2022-05-30); D3D12
// prints the whole version
TEST(old_amd_intel_driver_notice) {
    using namespace b3port;
    CHECK(1655853 >> 14 == 101 && (1655853 & 0x3FFF) == 1069 && (1656778 & 0x3FFF) == 1994);   // (the decoding itself)
    const std::string amd25 = "AMD Radeon RX 9070 XT (vulkan; driver AMD proprietary driver 2.0.343 [25.5.1 (LLPC)])";
    const std::string amd21 = "AMD Radeon RX 6600 (vulkan; driver AMD proprietary driver 2.0.196 [21.10.2])";
    const std::string amd22 = "AMD Radeon RX 6700 XT (vulkan; driver AMD proprietary driver 2.0.213 [22.1.1])";
    CHECK(amd_driver_year(amd25) == 2025 && amd_driver_year(amd21) == 2021 && amd_driver_year(amd22) == 2022);
    CHECK(old_gpu_driver(amd25).year == 0 && old_gpu_driver(amd22).year == 0);
    const OldDriver a = old_gpu_driver(amd21);
    CHECK(a.year == 2021 && std::string(a.vendor) == "AMD" && std::string(a.site) == "amd.com/support" &&
          std::string(a.url).rfind("https://www.amd.com/", 0) == 0);
    CHECK(amd_driver_year("AMD Radeon RX 6600 (direct3d12; driver 31.0.21921.1000)") == 0);   // (D3D12: no release said)
    CHECK(amd_driver_year("AMD Radeon RX 6800 (vulkan; driver radv Mesa 23.3.6)") == 0);       // (Linux: not recognised)
    CHECK(amd_driver_year("AMD Radeon (vulkan; driver AMD proprietary driver 2.0.1 [Pro 23.Q4])") == 0);
    const std::string i21 = "Intel(R) UHD Graphics 620 (vulkan; driver Intel Corporation 101.1069 [Intel driver])";
    const std::string i22 = "Intel(R) Iris(R) Xe Graphics (vulkan; driver Intel Corporation 101.1994 [Intel driver])";
    const std::string i24 = "Intel(R) Arc(TM) B580 Graphics (vulkan; driver Intel Corporation 101.6325 [Intel driver])";
    const std::string legacy = "Intel(R) UHD Graphics 630 (vulkan; driver Intel Corporation 101.2140 [Intel driver])";
    const std::string old100 = "Intel(R) UHD Graphics 620 (direct3d12; driver 27.20.100.9466)";
    const std::string d3d24 = "Intel(R) Arc(TM) A770 Graphics (direct3d12; driver 32.0.101.6325)";
    CHECK(intel_driver_build(i21) == 1011069 && intel_driver_build(d3d24) == 1016325 && intel_driver_build(old100) == 1009466);
    const OldDriver b = old_gpu_driver(i21);
    CHECK(b.year == 2021 && std::string(b.vendor) == "Intel" && std::string(b.site) == "intel.com/support");
    CHECK(old_gpu_driver(i22).year == 2022);   // (May 2022: below the mid-2022 floor)
    CHECK(old_gpu_driver(old100).year == 2021);
    CHECK(old_gpu_driver(i24).year == 0 && old_gpu_driver(legacy).year == 0 && old_gpu_driver(d3d24).year == 0);
    CHECK(intel_driver_build("Intel(R) Arc(TM) A770 Graphics (vulkan; driver Intel open-source Mesa driver Mesa 24.0.5)") == 0);
    CHECK(intel_driver_build("NVIDIA GeForce RTX 4080 SUPER (direct3d12; driver 32.0.15.6094)") == 0);
    // NVIDIA as before, now through old_gpu_driver
    const OldDriver n = old_gpu_driver("NVIDIA GeForce RTX 3050 Laptop GPU (vulkan; driver NVIDIA 511.65.0.0 [511.65])");
    CHECK(n.year == 2022 && std::string(n.vendor) == "NVIDIA" && std::string(n.site) == "nvidia.com/drivers");
    CHECK(old_gpu_driver("").year == 0 && old_gpu_driver("no GPU device: x").year == 0);
}

// discfix: the launcher's new disc notes in every language (main.cpp: the import's refusals, the US disc offered back),
// whole notes as the Settings page and the Game Data page translate them, sentence by sentence
TEST(disc_notes_translated) {
    const std::string import_note = "Imported: Fran\xC3\xA7" "ais (French). Not imported, its text on that disc is damaged: Italiano (Italian). "
                                    "Kept as imported before: Italiano (Italian).";
    const std::string offer = "Your European disc cannot be read (its drive or image file is gone, or the image is damaged). Your US disc is "
                              "ready: you can play from it again.";
    for (const char* code : {"FR", "GE", "IT", "SP", "DU", "SW", "JA"}) {
        for (const std::string& en : {import_note, offer}) {
            const std::string t = b3settings::translate_text(en, code);
            CHECK(t != en && t.find("damaged") == std::string::npos && t.find("not there") == std::string::npos &&
                  t.find("Kept as") == std::string::npos && t.find("play from it") == std::string::npos);
            if (std::string(code) == "FR" && en == import_note) std::printf("  FR: %s\n", t.c_str());
        }
        CHECK(b3settings::translate_text(import_note, code).find("Italiano (Italian)") != std::string::npos);   // (the names kept)
    }
}

// discfix (D2, D4): an image whose directory gives a file a size past the image's end: the Game Data page says where it
// ends, the art and the languages read from it fail with a reason (nothing allocated, nothing thrown) -- at every start
TEST(damaged_image_survives) {
    const fs::path d = fresh("discfix_damaged");
    isotest::Writer w;
    w.file("SLUS_210.50", {1, 2, 3});
    w.file("SYSTEM.CNF", {'B', 'O', 'O', 'T', '2'});
    for (const char* f : {"TRACKS/EU/C1_V1/STATIC.DAT", "PVEH/COMP/CAR1.BGV", "SOUND/A.BIN", "DATA/GLOBALFR.BIN", "DATA/HEADFR.BIN"}) w.file(f, {9, 9});
    w.file("DATA/GLOBAL.TXD", std::vector<std::uint8_t>(5000, 7));
    const fs::path iso = d / "damaged.iso";
    CHECK(w.write(iso.string()));
    std::vector<std::uint8_t> b;
    {
        std::ifstream f(iso, std::ios::binary);
        b.assign(std::istreambuf_iterator<char>(f), {});
    }
    for (const std::string name : {"GLOBAL.TXD;1", "GLOBALFR.BIN;1"}) {   // their records' sizes: 2 GB
        const auto it = std::search(b.begin(), b.end(), name.begin(), name.end());
        CHECK(it != b.end());
        if (it == b.end()) continue;
        const std::size_t rec = std::size_t(it - b.begin()) - 33;
        for (int k = 0; k < 4; ++k) b[rec + 10 + std::size_t(k)] = std::uint8_t(0x7FFFF000u >> (8 * k)), b[rec + 17 - std::size_t(k)] = std::uint8_t(0x7FFFF000u >> (8 * k));
    }
    {
        std::ofstream f(iso, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    }
    const GameCheck g = check_game_folder(iso);
    std::printf("  %s\n", g.warning.c_str());
    CHECK(g.ok && g.warning.find("incomplete") != std::string::npos && g.warning.find("DATA/GLOBAL") != std::string::npos);
    const GameArt art = load_game_art(iso);
    CHECK(!art.ok() && art.why.find("GLOBAL.TXD") != std::string::npos);
    std::string why;
    std::vector<b3asset::language::Refused> refused;
    const auto done = b3asset::language::import_from_disc(iso, d / "pref", &why, &refused);
    CHECK(done.empty() && refused.size() == 1 && refused[0].language.code == "FR");
    CHECK(b3asset::language::available(d / "pref" / "languages", iso).empty());
}

// saves160 (L6): the online name never cut inside a UTF-8 character (launcher.ini's 32 bytes, the name's 15 characters)
TEST(online_name_whole_characters) {
    CHECK(utf8_head("Jos\xC3\xA9", 4) == "Jos" && utf8_head("Jos\xC3\xA9", 5) == "Jos\xC3\xA9");
    CHECK(utf8_head("\xE6\x97\xA5\xE6\x9C\xAC", 5) == "\xE6\x97\xA5" && utf8_head("abc", 32, 2) == "ab");
    CHECK(utf8_head("a\xC3", 32) == "a" && utf8_head("\x80" "b", 32) == "b");   // (cut short, a stray continuation byte)
    std::string name;
    for (int i = 0; i < 20; ++i) name += "\xC3\xA9";   // 20 characters of two bytes
    const Config c = config_from_ini("online_name = " + name + "\n");
    CHECK(c.online_name.size() == 32 && utf8_head(c.online_name, 64) == c.online_name);
    CHECK(utf8_head(name, 64, 15).size() == 30);
}

// saves160 (P6, review): launcher.ini and pc_settings.ini that are there but do not read are not "no file": the loads say
// so, and a merged save refuses to write over the file then (its other settings kept); readable again, it merges
TEST(unread_settings_files_never_written_over) {
#ifndef _WIN32
    if (::geteuid() == 0) return;
    const fs::path d = fresh("unread_settings");
    const fs::path ini = d / "launcher.ini", pcs = d / "pc_settings.ini";
    { std::ofstream(ini, std::ios::binary) << "game_dir = /g\nonline_name = Ann\n"; }
    b3settings::Settings on;
    on.vsync = true;
    on.msaa = 2;
    CHECK(b3settings::save_file(pcs.string(), on));
    const std::string ini_text = [&] { std::ifstream f(ini, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); }();
    fs::permissions(ini, fs::perms::none);
    fs::permissions(pcs, fs::perms::none);
    Config c;
    bool unread = false;
    CHECK(!load_config(ini, c, &unread) && unread);
    b3settings::Settings s, base;
    CHECK(!b3settings::load_file(pcs.string(), s, nullptr, &unread) && unread);
    b3settings::Settings mine = base;
    mine.dither = true;   // (one change made on defaults)
    std::string why;
    CHECK(!b3settings::save_merged(pcs.string(), base, mine, &why) && why.find("could not be read") != std::string::npos);
    fs::permissions(ini, fs::perms::owner_read | fs::perms::owner_write);
    fs::permissions(pcs, fs::perms::owner_read | fs::perms::owner_write);
    CHECK(load_config(ini, c, &unread) && !unread && c.online_name == "Ann");
    b3settings::Settings disk;
    CHECK(b3settings::load_file(pcs.string(), disk) && disk.vsync && disk.msaa == 2);   // (not written over)
    CHECK(b3settings::save_merged(pcs.string(), base, mine, &why));   // readable again: the change merged into the file's
    CHECK(b3settings::load_file(pcs.string(), disk) && disk.vsync && disk.msaa == 2 && disk.dither);
    Config none;
    CHECK(!load_config(d / "missing.ini", none, &unread) && !unread);
#endif
}

TEST_MAIN("test_launcher: the launcher's logic (src/b3launcher/core.h, spawn.h, gameart.h)")
