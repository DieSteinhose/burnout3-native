// The game's disc as the platform reads it (src/native/platform_disc.h).
#include "platform_disc.h"
#include "disc_alias.h"   // trafficseries / customseries
#include "b3port/fileio.h"   // fsrobust
#include "b3port/user_dir.h"   // i25lang: the re-indexed table

#include "platform.h"

#include "b3asset/language.h"

#include "read_ahead.h"   // discahead
#include "disc_retry.h"   // readbackoff
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>   // readbackoff: GetLastError
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <system_error>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <unordered_map>
#include <vector>

namespace b3native::platform::disc {
namespace {

bool same_ascii_ci(const std::string& a, const char* b) {
    std::size_t i = 0;
    for (; i < a.size() && b[i]; ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
        if (x != y) return false;
    }
    return i == a.size() && !b[i];
}

const b3mod::Overlay* g_overlay = nullptr;

// The overlay's file for a disc path (already without the device and version), or "" (the disc's)
std::string from_overlay(const std::string& p) {
    const b3mod::ActiveMod* who = nullptr;
    const b3mod::OverlayFile* f = g_overlay->find(p, &who);
    if (!f) return {};
    static std::mutex m;
    static std::set<std::string> told;
    {
        std::lock_guard<std::mutex> lk(m);
        if (told.insert(f->key).second) {
            std::printf("mods: %s from %s (%llu bytes%s)\n", f->key.c_str(), who->id.c_str(), static_cast<unsigned long long>(f->size),
                        f->patch.empty() ? "" : ", its patch applied to your disc's file");
            std::fflush(stdout);
        }
    }
    // the host path as the rest of this layer passes it: UTF-8 (File::open_host: b3io::u8path)
    return b3io::u8string(f->host);
}

}  // namespace

void set_overlay(const b3mod::Overlay* overlay) { g_overlay = overlay && !overlay->empty() ? overlay : nullptr; }
AliasList g_aliases;   // trafficcars, customseries (disc_alias.h: asked in the order set)
void set_alias(std::string (*alias)(const std::string&)) { g_aliases.add(alias); }

namespace {
std::string g_lang_global, g_lang_head;   // the language's two files (host paths), empty: the game's own text
std::string g_lang_code;                  // its code (FR, IT...)
}  // namespace

std::string language_text() {
    if (g_lang_global.empty()) return {};
    if (g_overlay && !from_overlay("DATA/GLOBALUS.BIN").empty()) return {};   // a mod's GLOBALUS.BIN wins
    return g_lang_code;
}

namespace { bool g_japanese_font = false; }
void set_japanese_font(bool on) { g_japanese_font = on; }

namespace { std::string g_lang_problem; }   // discfix (D1)
std::string language_problem() { return g_lang_problem; }
bool text_from_mod() { return g_overlay && (!from_overlay("DATA/GLOBALUS.BIN").empty() || !from_overlay("DATA/HEADUS.BIN").empty()); }

bool set_language(const std::string& disc, const std::string& code) {
    g_lang_global.clear();
    g_lang_head.clear();
    g_lang_code.clear();
    g_lang_problem.clear();
    if (disc.empty() || code.empty()) return false;
    namespace L = b3asset::language;
    const std::filesystem::path d = b3io::u8path(disc);   // 1.3.0 review: UTF-8 (a user data folder of any name)
    const std::filesystem::path g = L::file(d, code, false), h = L::file(d, code, true);
    if (g.empty() || h.empty() || !L::supported(L::normalise(code), L::japanese_program(d)))
        return false;   // (jpdisc: Japanese with the Japanese disc's fonts)
    const std::string c = L::normalise(code);
    // i25lang (issue #25): the European table in the US ids (b3asset/language.h us_order): a copy with its offsets in the
    // US order, in the user's folder (cache/lang), given to the game in its place
    // (the US game's table: 4006 strings -- the retail SLUS_210.50 the port runs; root() is not read here: native_play
    //  sets B3_DISC_ROOT after the language, and root() keeps its first value)
    // (B3NATIVE_LANG_IDS=0: the disc's table as it is, 1.4's -- the checks' before)
    // discfix (D1): both tables checked first as the game gets them (language.h game_global / head_ok: inside the game's
    // block, every string in the file); one that is not is refused -- the game's text stays (language_problem says why)
    const auto off = b3io::getenv("B3NATIVE_LANG_IDS");
    const bool as_is = off && *off == "0";
    std::vector<std::uint8_t> pal, fixed;
    std::string why;
    std::string note;
    if (!L::game_tables(d, c, g_japanese_font, as_is, &why, &pal, &fixed, &note) && why.empty()) why = "not read";
    if (why.empty() && !note.empty()) std::printf("language %s: %s\n", c.c_str(), note.c_str());   // (discfix: a fan translation)
    if (!why.empty()) {   // (not taken)
        g_lang_problem = c;   // (saves160: the box names the language; the file and what is wrong are in the log, below)
        std::printf("language %s: refused, its text is damaged or not one the game can take: %s (%s)\n", c.c_str(), why.c_str(),
                    b3io::u8string(g.parent_path()).c_str());
        std::fflush(stdout);
        return false;
    }
    g_lang_global = b3io::u8string(g);
    g_lang_head = b3io::u8string(h);
    g_lang_code = c;
    if (as_is) {
        std::printf("language %s: the disc's table as it is (B3NATIVE_LANG_IDS=0)\n", g_lang_code.c_str());
    } else if (fixed != pal) {
        // (jpdisc: the Japanese disc's font's fixes in it: a name of its own, another start's table is not this one)
        const std::filesystem::path dir = b3io::user_dir() / "cache" / "lang",
                                    out = dir / ("GLOBAL" + g_lang_code + (g_japanese_font ? "-JP" : "") + ".BIN");
        // (a temporary name of this process's own: two games started on one user folder write it at the same moment)
        const std::filesystem::path tmp = b3io::tmp_unique(out);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const std::string_view bytes(reinterpret_cast<const char*>(fixed.data()), fixed.size());
        bool ok = b3io::write_synced(tmp, bytes, nullptr, false) && b3io::commit_replace(tmp, out, nullptr, false);
        if (!ok) {   // another game had it open (Windows refuses the replace): its copy, when it is this one
            std::vector<std::uint8_t> have;
            ok = b3asset::disc::read_file(out, have) && have == fixed;
        }
        g_lang_global = b3io::u8string(out);
        if (ok) {
            std::printf("language %s: its table in the US ids from %u on (one string more there on the European discs): %s\n",
                        g_lang_code.c_str(), L::kPalInserted, g_lang_global.c_str());
        } else {   // discfix (D9): not the disc's table as it is (its ids one off from 2871): this one, from memory
            b3asset::disc::set_memory_file(out, std::make_shared<const std::vector<std::uint8_t>>(std::move(fixed)));
            std::printf("language %s: its table in the US ids could not be written (%s): given to the game from memory\n", g_lang_code.c_str(),
                        g_lang_global.c_str());
        }
    }
    std::fflush(stdout);
    return true;
}

namespace {
std::string& g_languages_root_set() { static std::string r; return r; }   // 1.3.0 set_languages_root
// 1.3.0: the DJ's voice (set_dj_voice)
std::string g_dj_root;     // host path (narrow), empty: the English DJ
std::string g_dj_code;
char g_dj_letter = 0;
std::mutex g_dj_m;
std::map<std::string, std::string> g_dj_files;   // an English bank's key -> the host file that answers for it ("": English)
}  // namespace

bool set_dj_voice(const std::string& dj_root, const std::string& code) {
    std::lock_guard<std::mutex> lk(g_dj_m);
    g_dj_root.clear();
    g_dj_code.clear();
    g_dj_letter = 0;
    g_dj_files.clear();
    const char letter = b3asset::language::dj_letter(code);
    if (dj_root.empty() || !letter) return false;
    const auto voices = b3asset::language::dj_on_disc(b3io::u8path(dj_root));
    // an imported language's folder holds one voice; eudisc: a European disc itself (dj_root = the disc) holds several
    if (std::none_of(voices.begin(), voices.end(), [&](const auto& v) { return v.letter == letter; })) return false;
    g_dj_root = dj_root;
    g_dj_code = b3asset::language::normalise(code);
    g_dj_letter = letter;
    return true;
}

namespace {
std::string dj_file(const std::string& p, const std::filesystem::path& english_host);
}  // namespace

std::string dj_banks(const std::string& disc) {
    // every bank the language has, decided now (dj_file: the header checks), so the set is the run's from its start
    std::vector<std::string> keys;
    {
        std::lock_guard<std::mutex> lk(g_dj_m);
        if (!g_dj_letter) return {};
        for (const auto& v : b3asset::language::dj_on_disc(b3io::u8path(g_dj_root)))
            if (v.letter == g_dj_letter)   // (eudisc: a European disc as the root holds several voices)
            for (const auto& f : v.files) {
                std::string k = f.key;
                k[k.rfind('/') + 1] = 'E';
                keys.push_back(k);
            }
    }
    const std::filesystem::path disc_root = b3io::u8path(disc);   // (root() is not set yet: it keeps its first value)
    std::string redirected;
    std::size_t n = 0;
    std::sort(keys.begin(), keys.end());
    for (const std::string& k : keys) {
        const std::filesystem::path e = b3asset::disc::resolve_ci(disc_root, k);
        if (e.empty() || !b3asset::disc::is_file(e)) continue;
        if (!dj_file(k, e).empty()) {
            redirected += k + "\n";
            ++n;
        }
    }
    std::uint64_t h = 1469598103934665603ull;   // FNV-1a 64 of the redirected banks' keys
    for (const unsigned char c : redirected) h = (h ^ c) * 1099511628211ull;
    char buf[48];
    std::snprintf(buf, sizeof buf, "%zu:%016llx", n, static_cast<unsigned long long>(h));
    return buf;
}

std::string dj_banks_for(const std::string& dj_root, const std::string& code, const std::string& disc) {
    namespace L = b3asset::language;
    const char letter = L::dj_letter(code);
    if (dj_root.empty() || !letter) return {};
    const auto voices = L::dj_on_disc(b3io::u8path(dj_root));
    if (std::none_of(voices.begin(), voices.end(), [&](const auto& v) { return v.letter == letter; })) return {};
    std::vector<std::string> keys;
    for (const auto& v : voices)
        if (v.letter == letter)
            for (const auto& f : v.files) {
                std::string k = f.key;
                k[k.rfind('/') + 1] = 'E';
                keys.push_back(k);
            }
    const std::filesystem::path disc_root = b3io::u8path(disc);
    std::string redirected;
    std::size_t n = 0;
    std::sort(keys.begin(), keys.end());
    for (const std::string& k : keys) {   // (as dj_banks / dj_file decide, nothing kept)
        const std::filesystem::path e = b3asset::disc::resolve_ci(disc_root, k);
        if (e.empty() || !b3asset::disc::is_file(e)) continue;
        const std::string key = L::disc_key(k);
        if (L::dj_counterpart(key, letter).empty()) continue;
        std::string why;
        L::RwsHeader lh;
        if (!L::dj_redirect(b3io::u8path(dj_root), letter, key, e, &why, &lh).empty()) {
            redirected += k + "\n";
            ++n;
        }
    }
    std::uint64_t h = 1469598103934665603ull;
    for (const unsigned char c : redirected) h = (h ^ c) * 1099511628211ull;
    char buf[48];
    std::snprintf(buf, sizeof buf, "%zu:%016llx", n, static_cast<unsigned long long>(h));
    return buf;
}

namespace {
// dj_content's core: the language `letter`'s DJ files at `dj_root` as the game plays them with `disc`
std::string dj_content_letter(const std::string& dj_root, char letter, const std::string& disc) {
    namespace L = b3asset::language;
    if (dj_root.empty() || !letter) return {};
    const std::filesystem::path disc_root = b3io::u8path(disc);
    std::vector<std::pair<std::string, std::uint64_t>> played;   // (the key, its letter as '?'; the size)
    bool voice = false;
    for (const auto& v : L::dj_on_disc(b3io::u8path(dj_root))) {
        if (v.letter != letter) continue;
        voice = true;
        for (const auto& f : v.files) {
            std::string key = f.key;
            const std::size_t at = key.rfind('/') + 1;
            std::uint64_t size = 0;
            const std::filesystem::path own = b3asset::disc::resolve_ci(disc_root, f.key);
            if (!own.empty() && b3asset::disc::is_file(own)) {   // the disc's own file of the language: the game plays it
                size = std::uint64_t(std::max<std::int64_t>(0, b3asset::disc::file_size(own)));
            } else {   // else the English bank redirected to it (as dj_banks_for decides)
                std::string e = f.key;
                e[at] = 'E';
                const std::filesystem::path ep = b3asset::disc::resolve_ci(disc_root, e);
                if (ep.empty() || !b3asset::disc::is_file(ep)) continue;
                const std::string dk = L::disc_key(e);
                if (L::dj_counterpart(dk, letter).empty()) continue;
                std::string why;
                L::RwsHeader lh;
                if (L::dj_redirect(b3io::u8path(dj_root), letter, dk, ep, &why, &lh).empty()) continue;
                size = f.size;
            }
            key[at] = '?';
            for (char& ch : key) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            played.emplace_back(key, size);
        }
    }
    if (!voice) return {};   // (that root has no such voice: the English DJ, as dj_banks_for says)
    std::sort(played.begin(), played.end());
    std::uint64_t h = 1469598103934665603ull;
    for (const auto& [k, n] : played) {
        const std::string line = k + ":" + std::to_string(n) + "\n";
        for (const unsigned char c : line) h = (h ^ c) * 1099511628211ull;
    }
    char buf[48];
    std::snprintf(buf, sizeof buf, "%zu:%016llx", played.size(), static_cast<unsigned long long>(h));
    return buf;
}
}  // namespace

std::string dj_content(const std::string& disc) {
    std::string root;
    char letter = 0;
    {
        std::lock_guard<std::mutex> lk(g_dj_m);
        root = g_dj_root;
        letter = g_dj_letter;
    }
    return dj_content_letter(root, letter, disc);
}

std::string dj_content_for(const std::string& dj_root, const std::string& code, const std::string& disc) {
    return dj_content_letter(dj_root, b3asset::language::dj_letter(code), disc);
}

namespace {
bool g_training_imported = true;   // 1.3.0: the imported training pictures may be used (a replay recorded without: false)
}  // namespace
void use_training_pictures(bool imported) { g_training_imported = imported; }
bool training_pictures(const std::string& code) { return training_pictures_in(g_languages_root_set(), code); }
bool training_pictures_in(const std::string& languages_root, const std::string& code) {
    if (languages_root.empty() || b3asset::language::training_tag(code).empty()) return false;
    for (const char* kind : {"TRC_", "TRD_"}) {
        const std::filesystem::path f = b3asset::disc::resolve_ci(b3io::u8path(languages_root) / "VIDEO" / b3asset::language::normalise(code),
                                                                  std::string("OVID/") + kind + b3asset::language::training_tag(code) + ".M2V");
        if (f.empty() || !b3asset::language::m2v_ok(f)) return false;
    }
    return true;
}

void set_languages_root(const std::string& root) { g_languages_root_set() = root; }

namespace {
// A localized training video (`p`: the disc path without device and version): the imported picture, else the English
// one on the disc; "" for any other path.
std::string training_file(const std::string& p) {
    namespace L = b3asset::language;
    std::string code, english;
    const std::string key = L::disc_key(p);
    if (!L::training_video(key, &code, &english)) return {};
    static std::mutex m;
    static std::map<std::string, std::string> done;
    std::lock_guard<std::mutex> lk(m);
    if (const auto it = done.find(key); it != done.end()) return it->second;
    std::string host;
    if (!g_languages_root_set().empty() && g_training_imported) {
        // (pack_root(pref, code, kTraining) = <pref>/languages/VIDEO/<code>)
        const std::filesystem::path f = b3asset::disc::resolve_ci(b3io::u8path(g_languages_root_set()) / "VIDEO" / code, key);
        if (!f.empty() && b3asset::disc::is_file(f) && L::m2v_ok(f)) host = b3io::u8string(f);
    }
    const bool imported = !host.empty();
    bool own = false;
    if (!imported && b3asset::disc::is_dir(b3io::u8path(root()))) {
        // eudisc: a European disc has its languages' pictures itself (OVID/TRC_FRA.M2V on the Fr/De/It disc)
        const std::filesystem::path o = b3asset::disc::resolve_ci(b3io::u8path(root()), key);
        if (!o.empty() && b3asset::disc::is_file(o)) host = b3io::u8string(o), own = true;
    }
    if (host.empty() && b3asset::disc::is_dir(b3io::u8path(root()))) {
        const std::filesystem::path e = b3asset::disc::resolve_ci(b3io::u8path(root()), english);
        if (!e.empty() && b3asset::disc::is_file(e)) host = b3io::u8string(e);
    }
    std::printf("native_play: training video %s: %s\n", key.c_str(),
                imported ? ("imported, " + host).c_str() : own ? "the disc's own" : host.empty() ? "not found" : ("not imported: the English picture " + english).c_str());
    std::fflush(stdout);
    done.emplace(key, host);
    return host;
}
}  // namespace

std::string dj_voice() {
    std::lock_guard<std::mutex> lk(g_dj_m);
    return g_dj_code;
}

namespace {
// The language's file for an English DJ bank (`p`: the disc path without device and version; `english_host`: the
// disc's file), "" for any other path or when the bank stays English (said once per bank).
std::string dj_file(const std::string& p, const std::filesystem::path& english_host) {
    namespace L = b3asset::language;
    const std::string key = L::disc_key(p);
    const std::string target = L::dj_counterpart(key, g_dj_letter);
    if (target.empty()) return {};
    std::lock_guard<std::mutex> lk(g_dj_m);
    if (const auto it = g_dj_files.find(key); it != g_dj_files.end()) return it->second;
    std::string host, why;
    L::RwsHeader lh, eh;
    const std::filesystem::path f = L::dj_redirect(b3io::u8path(g_dj_root), g_dj_letter, key, english_host, &why, &lh);
    if (!f.empty()) {
        host = b3io::u8string(f);
        L::rws_read_header(english_host, eh);
    }
    if (host.empty())
        std::printf("native_play: dj voice: %s: the %s bank %s (%s): the English DJ for it\n", key.c_str(), g_dj_code.c_str(),
                    target.substr(target.rfind('/') + 1).c_str(), why.c_str());
    else
        std::printf("native_play: dj voice: %s -> %s (%u lines, the longest %llu bytes; English %llu)\n", key.c_str(), host.c_str(),
                    lh.segments, static_cast<unsigned long long>(lh.largest_segment), static_cast<unsigned long long>(eh.largest_segment));
    std::fflush(stdout);
    g_dj_files.emplace(key, host);
    return host;
}
}  // namespace

// ---- eudisc (1.6.0): a European disc's own files for the English ones it lacks ----
namespace {
std::string g_movie_tag;   // the movies' language on the disc ("FRA"); empty: none set
}  // namespace

void set_disc_movies(const std::string& tag) { g_movie_tag = tag; }

namespace {
// The European disc's file for an English one it does not have (`p`: the disc path without device and version): the
// Fr/De/It disc has no English DJ banks (TRACKS/E_DJ*.RWS, TRACKS/*/*/E_DJRACE.RWS: the DJ's language's banks, as the
// player's language; set_dj_voice with the disc as its root) and no English movies (OVID/ENGLIS30.M2V, the attract
// film; OVID/TRC_ENG.M2V / TRD_ENG.M2V, the race training's pictures: the movies' language's, set_disc_movies). ""
// for any other path, or when the disc has no such file either (the game is told it is not there, as before).
std::string european_stand_in(const std::string& p) {
    namespace L = b3asset::language;
    const std::string key = L::disc_key(p);
    if (g_dj_letter) {
        const std::string target = L::dj_counterpart(key, g_dj_letter);
        if (!target.empty()) {
            std::lock_guard<std::mutex> lk(g_dj_m);
            if (const auto it = g_dj_files.find(key); it != g_dj_files.end()) return it->second;
            const std::filesystem::path f = b3asset::disc::resolve_ci(b3io::u8path(g_dj_root), target);
            L::RwsHeader h;
            std::string why;
            std::string host;
            if (!f.empty() && b3asset::disc::is_file(f) && L::rws_read_header(f, h, &why) && L::dj_format(h, &why)) host = b3io::u8string(f);
            std::printf("native_play: dj voice: %s is not on this disc: %s\n", key.c_str(),
                        host.empty() ? ("no " + target + " either (" + why + ")").c_str() : ("its " + g_dj_code + " bank " + host).c_str());
            std::fflush(stdout);
            g_dj_files.emplace(key, host);
            return host;
        }
    }
    if (!g_movie_tag.empty()) {
        static const struct { const char* english; const char* stem; } kMovies[] = {
            {"OVID/ENGLIS30.M2V", "30"}, {"OVID/TRC_ENG.M2V", "TRC_"}, {"OVID/TRD_ENG.M2V", "TRD_"}};
        static const struct { const char* tag; const char* attract; } kTags[] = {
            {"FRA", "FRENCH"}, {"GER", "GERMAN"}, {"ITA", "ITALIA"}, {"SPA", "SPANIS"}, {"DUT", "DUTCH"}, {"SWE", "SWEDIS"},
            {"JAP", "JAPAN"}};   // (jpdisc: the Japanese disc's JAPAN30, TRC_JAP, TRD_JAP)
        for (const auto& m : kMovies) {
            if (key != m.english) continue;
            for (const auto& t : kTags) {
                if (g_movie_tag != t.tag) continue;
                const std::string sub = std::string(m.stem) == "30" ? std::string("OVID/") + t.attract + "30.M2V"
                                                                    : std::string("OVID/") + m.stem + t.tag + ".M2V";
                const std::filesystem::path f = b3asset::disc::resolve_ci(b3io::u8path(root()), sub);
                static SaidOnce said;
                if (said.first(key)) {
                    std::printf("native_play: %s is not on this disc: %s\n", key.c_str(),
                                f.empty() ? ("no " + sub + " either").c_str() : ("its " + sub).c_str());
                    std::fflush(stdout);
                }
                if (!f.empty() && b3asset::disc::is_file(f)) return b3io::u8string(f);
            }
        }
    }
    return {};
}
}  // namespace

const std::string& root() {
    static const std::string r = [] {
        const auto e = b3io::getenv("B3_DISC_ROOT");   // fsrobust: UTF-8 (native_play sets it wide)
        return e ? *e : std::string("data/game");
    }();
    return r;
}

std::string resolve(const std::string& guest_path) {
    std::string p = guest_path;
    // the device: the PS2's CD/DVD drive is "cdrom0:"; a path on any other device is not a disc file
    if (const std::size_t colon = p.find(':'); colon != std::string::npos) {
        if (!same_ascii_ci(p.substr(0, colon), "cdrom0")) return {};
        p.erase(0, colon + 1);
    }
    // ISO 9660's file version (";1"): not part of the name
    if (const std::size_t semi = p.rfind(';'); semi != std::string::npos) {
        bool digits = semi + 1 < p.size();
        for (std::size_t k = semi + 1; k < p.size(); ++k) digits = digits && p[k] >= '0' && p[k] <= '9';
        if (digits) p.resize(semi);
    }
    std::size_t start = 0;
    while (start < p.size() && (p[start] == '\\' || p[start] == '/')) ++start;
    p.erase(0, start);
    if (p.empty()) return {};
    if (std::string a = g_aliases.ask(p); !a.empty()) {   // trafficcars / customseries: a vehicle's files under other names
        if (a.compare(0, 5, "host:") == 0) return a.substr(5);   // ("host:<path>": a host file)
        p = a;
    }
    if (g_overlay)   // the mod kit's overlay (mods.h): an active mod's file first
        if (std::string mod = from_overlay(p); !mod.empty()) return mod;
    if (!g_lang_global.empty()) {   // 1.0.1: the chosen language's pair from the player's European disc
        if (same_ascii_ci(p, "DATA/GLOBALUS.BIN") || same_ascii_ci(p, "DATA\\GLOBALUS.BIN")) return g_lang_global;
        if (same_ascii_ci(p, "DATA/HEADUS.BIN") || same_ascii_ci(p, "DATA\\HEADUS.BIN")) return g_lang_head;
    }
    if (std::string t = training_file(p); !t.empty()) return t;   // 1.3.0
    // perf15 (issue #15): a disc path's host file, looked up once a run. The disc (its folder or image, B3_DISC_ROOT) does
    // not change while the game runs; each lookup on a folder stats every folder on the way (8 file-system calls an
    // open), which the race start's loads (the cars' sound banks, the traffic's data) paid on the game thread. A name
    // not on the disc is remembered as not there. (The overlay, the language pair, the training films and the DJ bank
    // above and below stay per call: they can change during a run.)
    // fsrobust2 (disc_retry.h LookupMemo): a lookup the host file system could not answer (a folder that could not be
    // listed; a match that is neither a file nor a folder when asked) is tried again (try_retrying), and only an answer is
    // kept -- a failed lookup kept as "not there" lasted the whole run (the clang carselect flake: RW Audio's open of
    // OVID/MOVIE.RWS under load, the intro movie never started)
    static LookupMemo memo;
    static SaidOnce said;
    TryOutcome t;
    const std::string h = memo.get(
        p,
        [](const std::string& key, bool& error) -> std::string {
            b3asset::disc::set_static_folders(true);   // (the disc's folders, as its lookups: kept for the run)
            const std::filesystem::path disc_root = b3io::u8path(root());   // UTF-8 (B3_DISC_ROOT is read wide)
            if (!b3asset::disc::is_dir(disc_root))
                b3host::fatal("platform disc: " + root() + " is neither a folder of the disc's files nor a disc image (set B3_DISC_ROOT)" +
                              (b3asset::disc::image_error(disc_root).empty() ? std::string() : ": " + b3asset::disc::image_error(disc_root)));   // chd1
            std::filesystem::path host = b3asset::disc::resolve_ci(disc_root, key, &error);   // '\' or '/', names case-insensitive
            if (!error && !host.empty() && !b3asset::disc::is_file(host)) {
                error = !b3asset::disc::is_dir(host);   // (a folder of that name: no file; neither: the host did not say)
                host.clear();
            }
            return error ? std::string() : b3io::u8string(host);
        },
        [](std::uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }, &t);
    if (t.tries > 1 && said.first("lookup " + p)) {
        if (t.ok)
            std::printf("disc: looking up %s failed for a moment (the host's file system) and was answered (%s) after %d tries and %u ms of waits\n",
                        p.c_str(), h.empty() ? "not on the disc" : "found", t.tries, t.waited_ms);
        else
            std::printf("disc: looking up %s FAILED: the host's file system did not answer after %d tries and %u ms of waits; the game is told it is not there (asked again at its next open)\n",
                        p.c_str(), t.tries, t.waited_ms);
        std::fflush(stdout);
    }
    const std::filesystem::path host = b3io::u8path(h);
    if (host.empty()) return european_stand_in(p);   // eudisc: an English file the European disc does not have
    if (g_dj_letter)   // 1.3.0: an English DJ bank in the chosen language
        if (std::string dj = dj_file(p, host); !dj.empty()) return dj;
    return b3io::u8string(host);
}

bool File::open(const std::string& guest_path) {
    const std::string host = resolve(guest_path);
    return !host.empty() && open_host(host);
}

namespace {
std::map<std::string, std::shared_ptr<const b3asset::disc::Patches>> g_session_patches;   // eu2p
}  // namespace

void set_session_patches(std::map<std::string, std::shared_ptr<const b3asset::disc::Patches>> by_host) {
    g_session_patches = std::move(by_host);
}
std::size_t session_patched_files() { return g_session_patches.size(); }

bool File::open_host(const std::string& host) {
    b3asset::disc::File f;
    // fsrobust2: a file the lookup found that does not open is tried again (disc_retry.h try_retrying), whatever the error:
    // the host said it is there. An open that failed for a moment under load (WSL's 9P mount) told RW Audio the intro
    // movie's narration was not there (a stale buffer played instead); on Windows an antivirus scan, the search indexer or
    // OneDrive holding the file fails an open the same way (ERROR_SHARING_VIOLATION / ERROR_LOCK_VIOLATION /
    // ERROR_ACCESS_DENIED for a moment)
    static SaidOnce said;
    int err = 0;
    const TryOutcome t = try_retrying(
        [&] {
            errno = 0;
#ifdef _WIN32
            SetLastError(0);
#endif
            if (f.open(b3io::u8path(host))) return true;
#ifdef _WIN32
            err = static_cast<int>(GetLastError());
#else
            err = errno;
#endif
            return false;
        },
        [](std::uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); });
    if (t.tries > 1 && said.first(host)) {
#ifdef _WIN32
        const char* kind = "Windows error";
#else
        const char* kind = "errno";
#endif
        if (t.ok)
            std::printf("disc: opening %s failed for a moment (%s %d, the host's file system) and opened after %d tries and %u ms of waits\n",
                        host.c_str(), kind, err, t.tries, t.waited_ms);
        else
            std::printf("disc: opening %s FAILED (%s %d) after %d tries and %u ms of waits: the game is told the file is not there\n",
                        host.c_str(), kind, err, t.tries, t.waited_ms);
        std::fflush(stdout);
    }
    if (!t.ok || f.size() > 0xFFFFFFFFull) return false;
    if (!g_session_patches.empty())   // eu2p: the session's host's bytes over this file's (dmgrig.h)
        if (const auto it = g_session_patches.find(host); it != g_session_patches.end()) f.set_patches(it->second);
    file = std::move(f);
    host_path = host;
    size = file.size();
    return true;
}

namespace {
// readbackoff (disc_retry.h): the error of the read that just failed -- errno; on Windows (ReadFile sets no errno) its
// last error, the passing ones as ENOMEM / EIO
int last_read_error() {
    if (errno) return errno;
#ifdef _WIN32
    switch (GetLastError()) {
        case ERROR_NOT_ENOUGH_MEMORY: case ERROR_OUTOFMEMORY: case ERROR_NO_SYSTEM_RESOURCES: case ERROR_WORKING_SET_QUOTA:
            return ENOMEM;
        case ERROR_IO_DEVICE: case ERROR_SEM_TIMEOUT: case ERROR_NETNAME_DELETED: case ERROR_UNEXP_NET_ERR: case ERROR_NOT_READY:
            return EIO;
        case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION:   // fsrobust2: a scanner / OneDrive holding the file for a moment
            return EAGAIN;
        default:
            return EBADF;   // (any other: not one that passes)
    }
#else
    return -1;
#endif
}
}  // namespace

void File::read(std::uint64_t offset, void* dst, std::size_t n) const {
    // readbackoff: as before 8 tries at once; an error that can pass (EAGAIN, ENOMEM, EINTR, EIO, or none said) is then
    // tried again after 10 ms, 20, 40 ... about 2 s in all; the same bytes. The first wait on a file is said once.
    const ReadOutcome o = read_retrying(
        [this](std::uint64_t off, void* d, std::size_t k) {
            errno = 0;
#ifdef _WIN32
            SetLastError(0);
#endif
            return file.read_at(off, d, k);
        },
        [] { return last_read_error(); },
        [](std::uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }, offset, dst, n);
    if (o.done < n)
        b3host::fatal("platform disc: reading " + host_path + " failed: " + std::to_string(o.done) + " of " + std::to_string(n) +
                      " bytes at " + std::to_string(offset) + " (file size " + std::to_string(size) + ", errno " +
                      std::to_string(o.last_error) + (o.waited_ms ? ", after " + std::to_string(o.waited_ms) + " ms of waits" : std::string()) + ")");
    if (o.waited_ms && !waited_said) {
        waited_said = true;
        std::printf("disc: %s: a read failed for a moment (errno %d) and was read again after %u ms of waits (the host's file system)\n",
                    host_path.c_str(), o.last_error, o.waited_ms);
        std::fflush(stdout);
    } else if (o.retried) {
        stub_note("disc read", "a short host read retried and completed (the host's file system)");
    }
}

// ---- RW Audio's IOP file reads
namespace {
// B3_DJ_LOG (platform_disc.h): one DJ bank's lines as the stream source reads them
struct DjTrace {
    std::string bank;                                          // the file's name ("G_DJRACE.RWS", with its folder)
    std::vector<std::pair<std::uint64_t, std::uint64_t>> lines;   // each line's file offset and size
    int line = -1;                                             // the line being read, -1 none
    std::uint64_t read = 0;                                    // its bytes read so far
};
// discahead: a handle read in sequence from the block read ahead (read_ahead.h)
struct Open {
    File f;
    std::uint64_t pos = 0;
    std::unique_ptr<DjTrace> dj;
    ReadAhead ahead;   // (discahead)
};
std::map<int, Open> g_open;

bool dj_log() {
    static const bool on = [] { const char* e = std::getenv("B3_DJ_LOG"); return e && *e == '1'; }();
    return on;
}
std::unique_ptr<DjTrace> dj_trace(const File& f) {
    std::string name = f.host_path;
    for (char& ch : name)
        if (ch == '\\') ch = '/';
    const std::size_t slash = name.rfind('/');
    const std::string file = b3asset::language::disc_key(name.substr(slash == std::string::npos ? 0 : slash + 1));
    const bool movie = file == "MOVIE.RWS";   // the training narration (and the front end's other movie sounds)
    if (!movie && (file.size() < 8 || file[1] != '_' || file.compare(2, 2, "DJ") != 0 || file.compare(file.size() - 4, 4, ".RWS") != 0)) return nullptr;
    std::vector<std::uint8_t> b(static_cast<std::size_t>(std::min<std::uint64_t>(f.size, 0x10030)));
    if (b.empty()) return nullptr;
    f.read(0, b.data(), b.size());
    b3asset::language::RwsHeader h;
    if (!b3asset::language::rws_header(b.data(), b.size(), f.size, h)) return nullptr;
    auto t = std::make_unique<DjTrace>();
    const std::size_t up = slash == std::string::npos || slash == 0 ? std::string::npos : name.rfind('/', slash - 1);
    t->bank = up == std::string::npos ? file : b3asset::language::disc_key(name.substr(up + 1));
    const std::uint64_t data = 0x18 + h.header_size + 12;
    for (std::uint32_t k = 0; k < h.segments; ++k) {
        const std::size_t e = 0x18 + 0x60 + 0x20 * std::size_t(k);
        const auto u32 = [&](std::size_t at) { return std::uint32_t(b[at]) | std::uint32_t(b[at + 1]) << 8 | std::uint32_t(b[at + 2]) << 16 | std::uint32_t(b[at + 3]) << 24; };
        t->lines.push_back({data + u32(e + 0x1C), u32(e + 0x18)});
    }
    return t;
}
void dj_line_end(DjTrace& t) {
    if (t.line < 0) return;
    std::printf("dj: %s line %d: %llu of %llu bytes read\n", t.bank.c_str(), t.line, static_cast<unsigned long long>(t.read),
                static_cast<unsigned long long>(t.lines[std::size_t(t.line)].second));
    t.line = -1;
}
void dj_seek(DjTrace& t, std::uint64_t pos) {
    for (std::size_t k = 0; k < t.lines.size(); ++k)
        if (pos == t.lines[k].first) {   // a line's start: the stream source begins it
            dj_line_end(t);
            t.line = int(k);
            t.read = 0;
            std::printf("dj: VBlank %llu: %s line %zu (%llu bytes) starts\n", static_cast<unsigned long long>(kernel().vblanks), t.bank.c_str(), k,
                        static_cast<unsigned long long>(t.lines[k].second));
            std::fflush(stdout);
            return;
        }
}
void dj_read(DjTrace& t, std::uint64_t pos, std::uint64_t n) {
    if (t.line < 0) return;
    const auto [at, size] = t.lines[std::size_t(t.line)];
    const std::uint64_t lo = std::max(pos, at), hi = std::min(pos + n, at + size);
    if (hi > lo) t.read += hi - lo;
}
}  // namespace

int open(const std::string& guest_path) {
    Open o;
    if (!o.f.open(guest_path)) return -1;
    if (dj_log()) o.dj = dj_trace(o.f);
    int h = 0;
    while (g_open.count(h)) ++h;
    g_open.emplace(h, std::move(o));
    return h;
}
std::int64_t size(int handle) {
    const auto it = g_open.find(handle);
    return it == g_open.end() ? -1 : static_cast<std::int64_t>(it->second.f.size);
}
std::int64_t seek(int handle, std::int64_t offset, int whence) {
    const auto it = g_open.find(handle);
    if (it == g_open.end()) return -1;
    std::int64_t base = 0;
    if (whence == 1) base = static_cast<std::int64_t>(it->second.pos);
    else if (whence == 2) base = static_cast<std::int64_t>(it->second.f.size);
    else if (whence != 0) return -1;
    if (base + offset < 0) return -1;
    it->second.pos = static_cast<std::uint64_t>(base + offset);
    if (it->second.dj) dj_seek(*it->second.dj, it->second.pos);
    return base + offset;
}
namespace {
std::string name_of(const File& f) {   // (the log: the file's name only)
    const std::size_t k = f.host_path.find_last_of("/\\");
    return k == std::string::npos ? f.host_path : f.host_path.substr(k + 1);
}
}  // namespace

void warm(const std::string& guest_path, std::uint64_t lead) {
    File f;
    if (f.open(guest_path)) ReadAhead::warm(f.file, name_of(f), f.size, lead);
}

std::int64_t read(int handle, void* dst, std::uint32_t bytes) {
    const auto it = g_open.find(handle);
    if (it == g_open.end()) return -1;
    Open& o = it->second;
    const std::uint64_t left = o.pos < o.f.size ? o.f.size - o.pos : 0;
    const std::uint64_t n = bytes < left ? bytes : left;
    // discahead: a read in sequence (the second on) from the block read ahead, and the next block asked for
    if (n) o.ahead.read(o.f.file, name_of(o.f), o.f.size, o.pos, dst, static_cast<std::size_t>(n),
                        [&o](std::uint64_t at, void* d, std::size_t k) { o.f.read(at, d, k); });
    if (o.dj) dj_read(*o.dj, o.pos, n);
    o.pos += n;
    return static_cast<std::int64_t>(n);
}
void close(int handle) {
    const auto it = g_open.find(handle);
    if (it != g_open.end()) {   // discahead: a stream's reads, how many came from the read-ahead
        const std::string line = it->second.ahead.report(name_of(it->second.f));
        if (!line.empty()) std::printf("%s\n", line.c_str());
    }
    if (it != g_open.end() && it->second.dj) {
        dj_line_end(*it->second.dj);
        std::fflush(stdout);
    }
    g_open.erase(handle);
}

}  // namespace b3native::platform::disc
