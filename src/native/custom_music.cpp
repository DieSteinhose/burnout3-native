// custom_music.cpp -- the custom soundtrack's host side (custom_music.h): tags, the folder, resampling, the player.
#include "b3port/spawn.h"   // spawnsafe
#include "custom_music.h"
#include "b3port/fileio.h"   // robust: path text that never throws

#include <algorithm>
#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace b3music {
namespace {

// robust: never throw (b3io): a file name that is not valid Unicode (Windows: an unpaired surrogate) on the scan's worker
// would otherwise end the program
std::filesystem::path upath(const std::string& s) { return b3io::u8path(s); }
std::string ustr(const std::filesystem::path& p) { return b3io::u8string(p); }

void put_utf8(std::string& o, std::uint32_t c) {
    if (c < 0x80) o.push_back(char(c));
    else if (c < 0x800) { o.push_back(char(0xC0 | (c >> 6))); o.push_back(char(0x80 | (c & 0x3F))); }
    else if (c < 0x10000) { o.push_back(char(0xE0 | (c >> 12))); o.push_back(char(0x80 | ((c >> 6) & 0x3F))); o.push_back(char(0x80 | (c & 0x3F))); }
    else { o.push_back(char(0xF0 | (c >> 18))); o.push_back(char(0x80 | ((c >> 12) & 0x3F))); o.push_back(char(0x80 | ((c >> 6) & 0x3F))); o.push_back(char(0x80 | (c & 0x3F))); }
}

// trims spaces and NULs at both ends
std::string trim(std::string s) {
    auto sp = [](char c) { return c == ' ' || c == '\t' || c == '\0' || c == '\r' || c == '\n'; };
    while (!s.empty() && sp(s.back())) s.pop_back();
    std::size_t k = 0;
    while (k < s.size() && sp(s[k])) ++k;
    return s.substr(k);
}

std::uint32_t be32(const std::uint8_t* p) { return std::uint32_t(p[0]) << 24 | std::uint32_t(p[1]) << 16 | std::uint32_t(p[2]) << 8 | p[3]; }
std::uint32_t le32(const std::uint8_t* p) { return std::uint32_t(p[3]) << 24 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[1]) << 8 | p[0]; }
std::uint32_t syncsafe(const std::uint8_t* p) {
    return std::uint32_t(p[0] & 0x7F) << 21 | std::uint32_t(p[1] & 0x7F) << 14 | std::uint32_t(p[2] & 0x7F) << 7 | (p[3] & 0x7F);
}
std::vector<std::uint8_t> unsync(const std::uint8_t* d, std::size_t n) {   // FF 00 -> FF
    std::vector<std::uint8_t> o;
    o.reserve(n);
    for (std::size_t k = 0; k < n; ++k) {
        o.push_back(d[k]);
        if (d[k] == 0xFF && k + 1 < n && d[k + 1] == 0x00) ++k;
    }
    return o;
}

// An ID3v2 text frame's value (its encoding byte first): the first of its values, as UTF-8.
std::string id3_text(const std::uint8_t* d, std::size_t n) {
    if (n < 1) return {};
    const std::uint8_t enc = d[0];
    ++d, --n;
    std::string s;
    switch (enc) {
    case 0: {   // ISO-8859-1, NUL separated
        std::size_t e = 0;
        while (e < n && d[e]) ++e;
        s = latin1_to_utf8(d, e);
        break;
    }
    case 1:     // UTF-16 with a BOM (each value its own BOM in v2.4)
    case 2: {   // UTF-16BE
        bool be = enc == 2;
        if (enc == 1 && n >= 2) {
            if (d[0] == 0xFE && d[1] == 0xFF) { be = true; d += 2; n -= 2; }
            else if (d[0] == 0xFF && d[1] == 0xFE) { be = false; d += 2; n -= 2; }
        }
        std::size_t e = 0;
        while (e + 1 < n && (d[e] || d[e + 1])) e += 2;
        s = utf16_to_utf8(d, e, be);
        break;
    }
    case 3: {   // UTF-8
        std::size_t e = 0;
        while (e < n && d[e]) ++e;
        s.assign(reinterpret_cast<const char*>(d), e);
        break;
    }
    default:
        return {};
    }
    return trim(s);
}

bool iequal(const std::string& a, const char* b) {
    const std::size_t n = std::strlen(b);
    if (a.size() != n) return false;
    for (std::size_t k = 0; k < n; ++k)
        if (std::toupper(static_cast<unsigned char>(a[k])) != std::toupper(static_cast<unsigned char>(b[k]))) return false;
    return true;
}

std::vector<std::uint8_t> read_bytes(std::FILE* f, std::size_t n) {
    std::vector<std::uint8_t> v(n);
    v.resize(std::fread(v.data(), 1, n, f));
    return v;
}

}  // namespace

std::string latin1_to_utf8(const std::uint8_t* d, std::size_t n) {
    std::string o;
    for (std::size_t k = 0; k < n; ++k) put_utf8(o, d[k]);
    return o;
}

std::string utf16_to_utf8(const std::uint8_t* d, std::size_t n, bool big_endian) {
    std::string o;
    for (std::size_t k = 0; k + 1 < n; k += 2) {
        std::uint32_t c = big_endian ? (std::uint32_t(d[k]) << 8 | d[k + 1]) : (std::uint32_t(d[k + 1]) << 8 | d[k]);
        if (c >= 0xD800 && c < 0xDC00 && k + 3 < n) {
            const std::uint32_t lo = big_endian ? (std::uint32_t(d[k + 2]) << 8 | d[k + 3]) : (std::uint32_t(d[k + 3]) << 8 | d[k + 2]);
            if (lo >= 0xDC00 && lo < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00); k += 2; }
        }
        put_utf8(o, c);
    }
    return o;
}

bool parse_id3v2(const std::uint8_t* d, std::size_t n, Tags& t, std::size_t* tag_bytes) {
    if (n < 10 || std::memcmp(d, "ID3", 3) != 0 || d[3] < 2 || d[3] > 4 || (d[6] | d[7] | d[8] | d[9]) & 0x80) return false;
    const unsigned ver = d[3];
    const std::uint8_t flags = d[5];
    const std::size_t size = syncsafe(d + 6);
    if (tag_bytes) *tag_bytes = 10 + size + ((ver == 4 && (flags & 0x10)) ? 10 : 0);
    std::vector<std::uint8_t> body(d + 10, d + 10 + std::min(size, n - 10));
    if (ver < 4 && (flags & 0x80)) body = unsync(body.data(), body.size());   // v2.2 / 2.3: the whole tag
    std::size_t p = 0;
    if (ver >= 3 && (flags & 0x40) && body.size() >= 4) {   // the extended header
        const std::size_t ext = ver == 3 ? be32(body.data()) + 4 : syncsafe(body.data());
        p = std::min(ext, body.size());
    }
    const std::size_t head = ver == 2 ? 6 : 10;
    while (p + head <= body.size()) {
        const std::uint8_t* f = body.data() + p;
        if (f[0] == 0) break;   // padding
        std::string id(reinterpret_cast<const char*>(f), ver == 2 ? 3 : 4);
        std::size_t len = ver == 2 ? (std::size_t(f[3]) << 16 | std::size_t(f[4]) << 8 | f[5]) : ver == 3 ? be32(f + 4) : syncsafe(f + 4);
        const std::uint16_t ff = ver == 2 ? 0 : std::uint16_t(f[8] << 8 | f[9]);
        p += head;
        if (len > body.size() - p) break;
        const std::uint8_t* v = body.data() + p;
        std::size_t vn = len;
        p += len;
        bool skip = false;
        std::vector<std::uint8_t> un;
        if (ver == 3) {
            if (ff & 0x00C0) skip = true;                  // compressed / encrypted
            if (ff & 0x0020) { if (vn < 1) continue; ++v; --vn; }   // grouping id
        } else if (ver == 4) {
            if (ff & 0x000C) skip = true;                  // compressed / encrypted
            if (ff & 0x0040) { if (vn < 1) continue; ++v; --vn; }   // grouping id
            if (ff & 0x0001) { if (vn < 4) continue; v += 4; vn -= 4; }   // data length indicator
            if ((ff & 0x0002) || (flags & 0x80)) { un = unsync(v, vn); v = un.data(); vn = un.size(); }
        }
        if (skip) continue;
        std::string* to = nullptr;
        if (id == "TIT2" || id == "TT2") to = &t.title;
        else if (id == "TPE1" || id == "TP1") to = &t.artist;
        else if (id == "TALB" || id == "TAL") to = &t.album;
        if (to && to->empty()) *to = id3_text(v, vn);
    }
    return true;
}

bool parse_id3v1(const std::uint8_t* d, std::size_t n, Tags& t) {
    if (n < 128 || std::memcmp(d, "TAG", 3) != 0) return false;
    auto field = [&](std::size_t at, std::size_t len) {
        std::size_t e = 0;
        while (e < len && d[at + e]) ++e;
        return trim(latin1_to_utf8(d + at, e));
    };
    if (t.title.empty()) t.title = field(3, 30);
    if (t.artist.empty()) t.artist = field(33, 30);
    if (t.album.empty()) t.album = field(63, 30);
    return true;
}

void apply_comment(const std::string& entry, Tags& t) {
    const std::size_t eq = entry.find('=');
    if (eq == std::string::npos) return;
    const std::string key = entry.substr(0, eq), val = trim(entry.substr(eq + 1));
    if (val.empty()) return;
    if (iequal(key, "TITLE") && t.title.empty()) t.title = val;
    else if (iequal(key, "ARTIST") && t.artist.empty()) t.artist = val;
    else if (iequal(key, "ALBUMARTIST") && t.artist.empty()) t.artist = val;
    else if (iequal(key, "ALBUM") && t.album.empty()) t.album = val;
}

bool parse_vorbis_comment(const std::uint8_t* d, std::size_t n, Tags& t) {
    if (n < 8) return false;
    std::size_t p = 0;
    const std::uint32_t vendor = le32(d);
    if (vendor > n - 8) return false;
    p = 4 + vendor;
    const std::uint32_t count = le32(d + p);
    p += 4;
    // an ARTIST seen after an ALBUMARTIST wins: two passes, ARTIST first
    std::vector<std::string> entries;
    for (std::uint32_t k = 0; k < count && p + 4 <= n; ++k) {
        const std::uint32_t len = le32(d + p);
        p += 4;
        if (len > n - p) return false;
        entries.emplace_back(reinterpret_cast<const char*>(d + p), len);
        p += len;
    }
    for (const auto& e : entries)
        if (e.size() < 12 || !iequal(e.substr(0, 12), "ALBUMARTIST=")) apply_comment(e, t);
    for (const auto& e : entries) apply_comment(e, t);
    return true;
}

bool parse_flac_tags(const std::uint8_t* d, std::size_t n, Tags& t) {
    if (n < 4 || std::memcmp(d, "fLaC", 4) != 0) return false;
    std::size_t p = 4;
    while (p + 4 <= n) {
        const bool last = (d[p] & 0x80) != 0;
        const unsigned type = d[p] & 0x7F;
        const std::size_t len = std::size_t(d[p + 1]) << 16 | std::size_t(d[p + 2]) << 8 | d[p + 3];
        p += 4;
        if (len > n - p) return false;
        if (type == 4) return parse_vorbis_comment(d + p, len, t);
        p += len;
        if (last) break;
    }
    return false;
}

void tags_from_filename(const std::string& path, Tags& t) {
    std::string name = ustr(upath(path).stem());
    // a leading track number ("07 ", "07. ", "07 - ", "1-07 ")
    std::size_t k = 0;
    while (k < name.size() && (std::isdigit(static_cast<unsigned char>(name[k])) || name[k] == '-') && k < 6) ++k;
    if (k > 0 && k < name.size() && std::isdigit(static_cast<unsigned char>(name[0]))) {
        std::size_t j = k;
        while (j < name.size() && (name[j] == ' ' || name[j] == '.' || name[j] == '_' || name[j] == '-')) ++j;
        if (j > k || name[k] == ' ') name = name.substr(j);
    }
    name = trim(name);
    const std::size_t dash = name.find(" - ");
    if (dash != std::string::npos) {
        if (t.artist.empty()) t.artist = trim(name.substr(0, dash));
        if (t.title.empty()) t.title = trim(name.substr(dash + 3));
    } else if (t.title.empty()) {
        t.title = name;
    }
}

std::u16string popup_text(const std::string& s, std::size_t max_units) {
    std::u16string o;
    for (std::size_t k = 0; k < s.size();) {
        const unsigned char b = static_cast<unsigned char>(s[k]);
        std::uint32_t c = b;
        std::size_t len = 1;
        if (b >= 0xF0 && k + 3 < s.size()) { c = (b & 0x07u) << 18 | (s[k + 1] & 0x3Fu) << 12 | (s[k + 2] & 0x3Fu) << 6 | (s[k + 3] & 0x3Fu); len = 4; }
        else if (b >= 0xE0 && k + 2 < s.size()) { c = (b & 0x0Fu) << 12 | (s[k + 1] & 0x3Fu) << 6 | (s[k + 2] & 0x3Fu); len = 3; }
        else if (b >= 0xC0 && k + 1 < s.size()) { c = (b & 0x1Fu) << 6 | (s[k + 1] & 0x3Fu); len = 2; }
        else if (b >= 0x80) c = '?';
        k += len;
        switch (c) {   // typographic marks the fonts lack [G]
        case 0x2018: case 0x2019: case 0x201B: case 0x2032: c = '\''; break;
        case 0x201C: case 0x201D: case 0x201F: case 0x2033: c = '"'; break;
        case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: c = '-'; break;
        case 0x2026: o += u"..."; continue;
        case 0x00A0: case 0x2002: case 0x2003: case 0x2009: c = ' '; break;
        default: break;
        }
        if (c < 0x20 || c > 0xFF) c = c == '\t' ? ' ' : '?';
        o.push_back(char16_t(c));
    }
    if (max_units >= 4 && o.size() > max_units) {
        o.resize(max_units - 3);
        while (!o.empty() && o.back() == u' ') o.pop_back();
        o += u"...";
    }
    return o;
}

bool is_audio_file(const std::string& path) {
    const std::size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return false;
    std::string e = path.substr(dot);
    for (char& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
    return e == ".mp3" || e == ".flac" || e == ".ogg" || e == ".oga" || e == ".wav";
}

Tags read_tags(const std::string& path) {
    Tags t;
    std::string e = path.substr(std::min(path.size(), path.find_last_of('.')));
    for (char& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (e == ".ogg" || e == ".oga") {
        read_ogg_comments(path, t);
    } else if (std::FILE* f = open_file(path)) {
        std::vector<std::uint8_t> head = read_bytes(f, 10);
        if (head.size() == 10 && std::memcmp(head.data(), "ID3", 3) == 0) {   // ID3v2 (MP3, also seen before FLAC / WAV data)
            std::size_t whole = 10 + syncsafe(head.data() + 6);
            whole = std::min<std::size_t>(whole, 4u << 20);   // cover art can be large; the text frames come first
            std::vector<std::uint8_t> tag = head;
            const std::vector<std::uint8_t> rest = read_bytes(f, whole - 10);
            tag.insert(tag.end(), rest.begin(), rest.end());
            parse_id3v2(tag.data(), tag.size(), t);
        } else if (head.size() >= 4 && std::memcmp(head.data(), "fLaC", 4) == 0) {
            std::fseek(f, 0, SEEK_SET);
            const std::vector<std::uint8_t> meta = read_bytes(f, 1u << 20);
            parse_flac_tags(meta.data(), meta.size(), t);
        }
        if ((t.title.empty() || t.artist.empty()) && e == ".mp3" && std::fseek(f, -128, SEEK_END) == 0) {
            const std::vector<std::uint8_t> v1 = read_bytes(f, 128);
            parse_id3v1(v1.data(), v1.size(), t);
        }
        std::fclose(f);
    }
    tags_from_filename(path, t);
    if (t.album.empty()) t.album = ustr(upath(path).parent_path().filename());
    return t;
}

std::vector<std::string> list_audio_files(const std::string& dir, std::string* why) {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<std::string> files;
    std::size_t seen = 0;
    for (fs::recursive_directory_iterator it(upath(dir), fs::directory_options::skip_permission_denied | fs::directory_options::follow_directory_symlink, ec), end;
         !ec && it != end && seen < 200000; it.increment(ec), ++seen) {
        if (!it->is_regular_file(ec)) continue;
        const std::string p = ustr(it->path());
        if (is_audio_file(p)) files.push_back(p);
    }
    if (ec && why) *why = ec.message();
    std::sort(files.begin(), files.end());
    return files;
}

std::vector<AudioFile> list_audio_files_info(const std::string& dir, std::string* why, const std::atomic<bool>* stop) {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<AudioFile> files;
    std::size_t seen = 0;
    for (fs::recursive_directory_iterator it(upath(dir), fs::directory_options::skip_permission_denied | fs::directory_options::follow_directory_symlink, ec), end;
         !ec && it != end && seen < 200000 && !(stop && stop->load(std::memory_order_relaxed)); it.increment(ec), ++seen) {
        if (!it->is_regular_file(ec)) continue;
        AudioFile f;
        f.path = ustr(it->path());
        if (!is_audio_file(f.path)) continue;
        std::error_code e1, e2;
        const std::uintmax_t sz = it->file_size(e1);
        const fs::file_time_type t = it->last_write_time(e2);
        f.known = !e1 && !e2;
        if (f.known) {
            f.size = std::uint64_t(sz);
            f.time = std::int64_t(t.time_since_epoch().count());
        }
        files.push_back(std::move(f));
    }
    if (ec && why) *why = ec.message();
    std::sort(files.begin(), files.end(), [](const AudioFile& a, const AudioFile& b) { return a.path < b.path; });
    return files;
}

std::vector<Track> scan_folder(const std::string& dir, std::string* why) {
    const std::vector<std::string> files = list_audio_files(dir, why);
    std::vector<Track> out;
    out.reserve(files.size());
    for (const std::string& p : files) out.push_back(Track{p, read_tags(p)});
    return out;
}

// ---- the custom songs' EA TRAX modes ----

std::uint8_t mode_from_word(const std::string& w) {
    if (w == "races") return kModeRaces;
    if (w == "menus") return kModeMenus;
    if (w == "off") return kModeOff;
    return kModeBoth;
}

const char* mode_word(std::uint8_t m) {
    switch (m & 7u) {
    case kModeBoth: return "both";
    case kModeRaces: return "races";
    case kModeMenus: return "menus";
    default: return "off";
    }
}

std::string relative_key(const std::string& folder, const std::string& path) {
    std::string k = path;
    if (k.size() > folder.size() && k.compare(0, folder.size(), folder) == 0) k = k.substr(folder.size());
    for (char& c : k)
        if (c == '\\') c = '/';
    std::size_t lead = 0;
    while (lead < k.size() && k[lead] == '/') ++lead;
    return k.substr(lead);
}

std::uint8_t ModeStore::get(const std::string& folder, const std::string& key) const {
    for (const auto& [f, songs] : modes_)
        if (f == folder)
            for (const auto& [k, m] : songs)
                if (k == key) return m;
    return kModeBoth;
}

void ModeStore::set(const std::string& folder, const std::string& key, std::uint8_t mode) {
    mode = mode_from_word(mode_word(mode));   // one of the four
    for (auto& [f, songs] : modes_)
        if (f == folder) {
            for (auto& [k, m] : songs)
                if (k == key) { m = mode; return; }
            songs.emplace_back(key, mode);
            return;
        }
    modes_.push_back({folder, {{key, mode}}});
}

bool ModeStore::parse(const std::string& text) {
    modes_.clear();
    std::size_t at = 0;
    std::string folder;
    bool have_folder = false;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key == "folder") {
            folder = value;
            have_folder = true;
        } else if (have_folder && !value.empty() && (key == "both" || key == "races" || key == "menus" || key == "off")) {
            set(folder, value, mode_from_word(key));
        }
    }
    return true;
}

std::string ModeStore::text() const {
    std::string o = "# Burnout 3 native: the EA TRAX modes of the songs in your music folders (both, races, menus or off)\n";
    for (const auto& [f, songs] : modes_) {
        o += "folder=" + f + "\n";
        for (const auto& [k, m] : songs) o += std::string(mode_word(m)) + "=" + k + "\n";
    }
    return o;
}

bool ModeStore::load(const std::string& file) {
    file_ = file;
    modes_.clear();
    std::FILE* f = file.empty() ? nullptr : open_file(file);
    if (!f) return false;
    std::string text;
    char buf[4096];
    for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
    std::fclose(f);
    return parse(text);
}

bool ModeStore::save(std::string* why) const {
    namespace fs = std::filesystem;
    if (file_.empty()) {
        if (why) *why = "no file";
        return false;
    }
    const fs::path to = upath(file_), tmp = upath(file_ + ".tmp");
    std::error_code ec;
    if (to.has_parent_path()) fs::create_directories(to.parent_path(), ec);
    std::FILE* f = nullptr;
#if defined(_WIN32)
    f = _wfopen(tmp.c_str(), L"wb");
#else
    f = std::fopen(tmp.c_str(), "wb");
#endif
    if (!f) {
        if (why) *why = "cannot write " + file_ + ".tmp";
        return false;
    }
    const std::string t = text();
    const bool ok = std::fwrite(t.data(), 1, t.size(), f) == t.size();
    if (std::fclose(f) != 0 || !ok) {
        if (why) *why = "cannot write " + file_ + ".tmp";
        fs::remove(tmp, ec);
        return false;
    }
    fs::rename(tmp, to, ec);
    if (ec) {
        if (why) *why = ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

// ---- the resampler ----

void Resampler::reset(std::uint64_t base) {
    win_.clear();
    win_start_ = 0;
    end_ = 0;
    t_ = 0.0;
    base_ = base;
    ended_ = false;
}

float Resampler::at(std::int64_t k, int c) const {
    const std::int64_t i = k - win_start_;
    if (i < 0 || std::size_t(i) * 2 >= win_.size()) return 0.0f;
    return win_[std::size_t(i) * 2 + std::size_t(c)];
}

std::size_t Resampler::run(Decoder& src, double ratio, float* out, std::size_t frames) {
    std::size_t n = 0;
    float chunk[2 * 1024];
    while (n < frames) {
        if (ended_ && t_ >= double(end_)) break;
        const std::int64_t i = std::int64_t(std::floor(t_));
        while (!ended_ && win_start_ + std::int64_t(win_.size() / 2) <= i + 2) {   // x[i-1] .. x[i+2]
            const std::size_t got = src.read(chunk, 1024);
            if (got == 0) {
                if (!src.at_end()) return n;   // musicring: nothing decoded yet: the song held here (silence after)
                ended_ = true;
                end_ = win_start_ + std::int64_t(win_.size() / 2);
                break;
            }
            win_.insert(win_.end(), chunk, chunk + 2 * got);
        }
        if (ended_ && t_ >= double(end_)) break;
        const float f = float(t_ - double(i));
        for (int c = 0; c < 2; ++c) {   // Catmull-Rom
            const float xm = at(i - 1, c), x0 = at(i, c), x1 = at(i + 1, c), x2 = at(i + 2, c);
            const float a = -0.5f * xm + 1.5f * x0 - 1.5f * x1 + 0.5f * x2;
            const float b = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
            const float cc = -0.5f * xm + 0.5f * x1;
            out[2 * n + std::size_t(c)] = ((a * f + b) * f + cc) * f + x0;
        }
        ++n;
        t_ += ratio;
        // drop what lies before x[i-1]
        const std::int64_t keep = std::int64_t(std::floor(t_)) - 1;
        if (keep - win_start_ > 4096) {
            const std::size_t drop = std::size_t(keep - win_start_);
            win_.erase(win_.begin(), win_.begin() + std::ptrdiff_t(std::min(drop * 2, win_.size())));
            win_start_ += std::int64_t(drop);
        }
    }
    return n;
}

// ---- musicring: the song decoded ahead on a worker ----

namespace {
std::atomic<bool> g_decode_wait{false};
std::string file_name_of(const std::string& path) {   // (the log: the file's name, not the folder: no personal path)
    const std::size_t k = path.find_last_of("/\\");
    return k == std::string::npos ? path : path.substr(k + 1);
}
}  // namespace
void set_decode_wait(bool on) { g_decode_wait = on; }
namespace { std::atomic<bool> g_test_switches{false}; }
void set_test_switches(bool on) { g_test_switches = on; }
bool test_switches() { return g_test_switches; }
bool decode_wait() { return g_decode_wait; }

struct StreamDecoder::State {
    std::mutex m;
    std::condition_variable cv;               // the worker: room or a command; a waiting reader: frames
    std::string path;
    std::uint64_t at = 0, started = 0, gen = 0;
    bool ready = false, failed = false, eof = false, stop = false, loop = false, seek_req = false, said_slow = false;
    std::uint64_t seek_to = 0;
    unsigned rate = 0;
    std::deque<float> ring;                   // stereo frames, interleaved
    std::deque<std::size_t> marks;            // the loop's restart points: frames before each, from the ring's front
    std::unique_ptr<Decoder> inline_dec;      // (spawnsafe: no worker -- decoded in place, as before)
    void slow(const char* what, double ms) {  // (under m)
        if (ms <= kSlowMs || said_slow) return;
        said_slow = true;
        std::printf("custom_music: a slow %s of %s: %.0f ms (the music folder's disk is slow: a cloud folder? the song is decoded ahead, "
                    "the game is not held)\n", what, file_name_of(path).c_str(), ms);
        std::fflush(stdout);
    }
    static void run(std::shared_ptr<State> st) {
        using clock = std::chrono::steady_clock;
        const auto t0 = clock::now();
        std::string why;
        // (checks: B3NATIVE_TEST_MUSIC_OPEN_MS=<ms> -- every open this much slower, as a slow or cloud music folder: the
        // song held silent at its start meanwhile; replays must still play back as recorded)
        static const long test_slow = [] { const char* e = test_switches() ? std::getenv("B3NATIVE_TEST_MUSIC_OPEN_MS") : nullptr; return e ? std::atol(e) : 0L; }();
        if (test_slow > 0) std::this_thread::sleep_for(std::chrono::milliseconds(test_slow));
        std::unique_ptr<Decoder> d = Decoder::open(st->path, &why);
        std::uint64_t pos = 0;
        if (d && st->at) {
            pos = st->at;
            if (!d->seek(st->at)) { d->seek(0); pos = 0; }
        }
        {
            std::lock_guard<std::mutex> l(st->m);
            st->slow("open", std::chrono::duration<double, std::milli>(clock::now() - t0).count());
            if (!d) st->failed = true;
            else { st->rate = d->rate(); st->started = pos; }
            st->ready = true;
        }
        st->cv.notify_all();
        if (!d) return;
        std::vector<float> buf(2 * 4096);
        // review: right after the loop's restart (or a seek to the start) a read of 0 frames is a song with nothing to
        // loop (a file that decodes nothing from its start, or does not go back to it): the song ends there instead of
        // restarting again at once, which spun this thread at full speed and grew `marks` without end
        bool at_start = pos == 0;
        for (;;) {
            std::uint64_t gen;
            {
                std::unique_lock<std::mutex> l(st->m);
                st->cv.wait(l, [&] { return st->stop || st->seek_req || (!st->eof && st->ring.size() / 2 < kAheadFrames); });
                if (st->stop) return;
                if (st->seek_req) {
                    st->seek_req = false;
                    const std::uint64_t to = st->seek_to;
                    l.unlock();
                    const bool ok = d->seek(to);
                    if (!ok) d->seek(0);
                    at_start = to == 0 || !ok;
                    continue;
                }
                gen = st->gen;
            }
            const auto r0 = clock::now();
            const std::size_t n = d->read(buf.data(), 4096);
            const double ms = std::chrono::duration<double, std::milli>(clock::now() - r0).count();
            bool restart = false;
            {
                std::lock_guard<std::mutex> l(st->m);
                st->slow("read", ms);
                if (st->stop) return;
                if (gen != st->gen) continue;   // (a seek came meanwhile: what was read is not where the song is now)
                if (n) st->ring.insert(st->ring.end(), buf.begin(), buf.begin() + std::ptrdiff_t(2 * n));
                else if (st->loop && !at_start) { st->marks.push_back(st->ring.size() / 2); restart = true; }
                else st->eof = true;
            }
            st->cv.notify_all();
            at_start = restart;
            if (restart) d->seek(0);
        }
    }
};

StreamDecoder::StreamDecoder(const std::string& path, std::uint64_t at_frame) : st_(std::make_shared<State>()) {
    st_->path = path;
    st_->at = at_frame;
    channels_ = 2;
    try {   // spawnsafe: refused, decoded in place (the game thread's mixer, as before)
        if (b3port::spawn_refused()) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
        std::thread(State::run, st_).detach();
    } catch (const std::system_error&) {
        b3port::spawn_note("the music's decode-ahead");
        std::string why;
        st_->inline_dec = Decoder::open(path, &why);
        std::uint64_t pos = 0;
        if (st_->inline_dec && at_frame) {
            pos = at_frame;
            if (!st_->inline_dec->seek(at_frame)) { st_->inline_dec->seek(0); pos = 0; }
        }
        st_->failed = !st_->inline_dec;
        st_->rate = st_->inline_dec ? st_->inline_dec->rate() : 0;
        st_->started = pos;
        st_->ready = true;
    }
    std::lock_guard<std::mutex> l(st_->m);   // (review, ThreadSanitizer: the worker sets ready under the lock)
    if (st_->ready) rate_ = st_->rate;
}

StreamDecoder::~StreamDecoder() {
    {
        std::lock_guard<std::mutex> l(st_->m);
        st_->stop = true;
    }
    st_->cv.notify_all();   // (the worker ends on its own: one in a slow read is never waited for)
}

bool StreamDecoder::ready() const {
    std::lock_guard<std::mutex> l(st_->m);
    if (st_->ready) const_cast<StreamDecoder*>(this)->rate_ = st_->rate;
    return st_->ready;
}
bool StreamDecoder::failed() const {
    std::lock_guard<std::mutex> l(st_->m);
    return st_->failed;
}
int StreamDecoder::open_state() const {
    std::lock_guard<std::mutex> l(st_->m);
    return !st_->ready ? 0 : st_->failed ? 2 : 1;
}
void StreamDecoder::wait_ready() const {
    std::unique_lock<std::mutex> l(st_->m);
    st_->cv.wait(l, [&] { return st_->ready; });
    const_cast<StreamDecoder*>(this)->rate_ = st_->rate;
}
std::uint64_t StreamDecoder::started_at() const {
    std::lock_guard<std::mutex> l(st_->m);
    return st_->started;
}
void StreamDecoder::set_loop(bool on) {
    {
        std::lock_guard<std::mutex> l(st_->m);
        st_->loop = on;
        // musicflake: the worker may have reached the song's end before the loop was asked for (Player::start starts it,
        // play(loop) comes after; a song shorter than kAheadFrames is decoded to its end at once): that end is taken back,
        // so the worker reads the end again and marks the loop's restart there -- a gapless wrap, as when the loop came
        // first (before: the first wrap re-sought the file and waited for its start: part of a block silent)
        if (on && st_->eof && !st_->failed) st_->eof = false;
    }
    st_->cv.notify_all();
}

bool StreamDecoder::decoded_ahead(std::size_t frames) const {
    std::lock_guard<std::mutex> l(st_->m);
    if (st_->inline_dec) return true;
    return st_->failed || st_->eof || st_->ring.size() / 2 >= frames;
}

bool StreamDecoder::seek(std::uint64_t frame) {
    if (st_->inline_dec) return st_->inline_dec->seek(frame);
    {
        std::lock_guard<std::mutex> l(st_->m);
        if (frame == 0 && !st_->marks.empty() && st_->marks.front() == 0) {   // the loop's restart: already decoded on
            st_->marks.pop_front();
            return true;
        }
        st_->ring.clear();
        st_->marks.clear();
        st_->eof = false;
        st_->seek_req = true;
        st_->seek_to = frame;
        ++st_->gen;
    }
    st_->cv.notify_all();
    return true;
}

bool StreamDecoder::at_end() const {
    std::lock_guard<std::mutex> l(st_->m);
    if (st_->inline_dec) return true;
    return st_->failed || (!st_->marks.empty() && st_->marks.front() == 0) || (st_->eof && st_->ring.empty());
}

std::size_t StreamDecoder::read_native(float* out, std::size_t frames) {
    if (st_->inline_dec) return st_->inline_dec->read(out, frames);
    std::unique_lock<std::mutex> l(st_->m);
    if (g_decode_wait)   // (offscreen checks: as decoding in place -- every read whole unless the end or a loop point)
        st_->cv.wait(l, [&] {
            const bool marked = !st_->marks.empty() && st_->marks.front() < frames;
            return st_->failed || st_->eof || marked || st_->ring.size() / 2 >= frames;
        });
    std::size_t avail = st_->ring.size() / 2;
    if (!st_->marks.empty()) avail = std::min(avail, st_->marks.front());
    const std::size_t n = std::min(frames, avail);
    std::copy(st_->ring.begin(), st_->ring.begin() + std::ptrdiff_t(2 * n), out);
    st_->ring.erase(st_->ring.begin(), st_->ring.begin() + std::ptrdiff_t(2 * n));
    for (std::size_t& m : st_->marks) m -= n;
    l.unlock();
    if (n) st_->cv.notify_all();   // (room for the worker)
    return n;
}

// ---- the player ----

bool Player::start(const Track& t, std::uint64_t at_frame, std::string* why) {
    close();
    // musicring: opened, positioned and decoded ahead on a worker (the game thread never reads the file); offscreen
    // checks wait for the open here, as opening in place did
    dec_ = std::make_unique<StreamDecoder>(t.path, at_frame);
    based_ = false;
    restarted_ = false;
    if (decode_wait()) {
        dec_->wait_ready();
        if (dec_->failed()) {
            dec_.reset();
            if (why) *why = "cannot decode " + t.path;
            return false;
        }
        at_frame = dec_->started_at();
        based_ = true;
    }
    mp3_index_request(t.path);   // gh34: for the song's next start at a position (after a crash: the resume point)
    rs_.reset(at_frame);
    track_ = t;
    finished_ = false;
    playing_ = paused_ = loop_ = false;
    gain_ = -1.0f;
    lim_.reset();
    return true;
}

void Player::close() {
    dec_.reset();
    playing_ = paused_ = false;
    finished_ = false;
    lim_.reset();
}

std::uint64_t Player::source_frame() const {
    const double p = rs_.source_position();
    return p > 0.0 ? std::uint64_t(p) : 0u;
}

std::uint32_t Player::position_ms() const {
    if (!dec_ || dec_->rate() == 0) return 0;
    return std::uint32_t(rs_.source_position() * 1000.0 / double(dec_->rate()));
}

void Player::mix(std::int16_t* lr, std::size_t frames) {
    if (!dec_ || !playing_ || paused_ || finished_ || frames == 0) return;
    add_.resize(frames * 2);
    render(add_.data(), frames);
    apply_add(lr, add_.data(), frames);
}

void Player::apply_add(std::int16_t* lr, const std::int32_t* add, std::size_t frames) {
    for (std::size_t k = 0; k < 2 * frames; ++k) {
        const long s = long(lr[k]) + add[k];
        lr[k] = std::int16_t(s < -32768 ? -32768 : (s > 32767 ? 32767 : s));
    }
}

void Player::render(std::int32_t* add, std::size_t frames) {
    std::fill(add, add + 2 * frames, 0);
    if (!dec_ || !playing_ || paused_ || finished_ || frames == 0) return;
    // musicring: not opened yet (the worker's first read: a slow disk): silence, the song held at its start; a file that
    // does not decode ends the song (as a failed open did)
    if (!dec_->ready()) return;
    if (dec_->failed()) { finished_ = true; return; }
    if (!based_) { rs_.reset(dec_->started_at()); based_ = true; }
    tmp_.resize(frames * 2);
    const double ratio = double(dec_->rate()) / double(kOutputRate) * double(pitch_);
    std::size_t got = rs_.run(*dec_, ratio, tmp_.data(), frames);
    if (got) restarted_ = false;
    // review: a looped song that gives nothing from its start (an empty file; live, once the worker found its end) ends
    // here -- round again would be a restart of nothing at every block (the worker re-seeking the file each time)
    if (got == 0 && loop_ && restarted_ && rs_.ended()) finished_ = true;
    else if (got < frames && loop_ && rs_.ended()) {   // the game's looped segment (play mode "repeat")
        dec_->seek(0);
        rs_.reset(0);
        restarted_ = true;
        const std::size_t more = rs_.run(*dec_, ratio, tmp_.data() + 2 * got, frames - got);
        got += more;
        if (more) restarted_ = false;
        else if (rs_.ended()) finished_ = true;
    }
    if (got < frames && !loop_ && rs_.ended()) finished_ = true;
    // the gain moves to its target over this block (no zipper steps when the game fades or ducks the music)
    const float g0 = gain_ < 0.0f ? gain_target_ : gain_, g1 = gain_target_;
    for (std::size_t k = 0; k < got; ++k) {
        const float g = g0 + (g1 - g0) * (float(k + 1) / float(got));
        // robust2: a float file's NaN / Inf samples are silence (a NaN passed the limiter unseen and came out at full
        // scale; an Inf held its gain at 0 for the whole window)
        for (int c = 0; c < 2; ++c) {
            float& x = tmp_[2 * k + std::size_t(c)];
            x = std::isfinite(x) ? x * g : 0.0f;
        }
    }
    // the song's end: silence after it pushes the limiter's last frames out (as far as this block has room)
    std::size_t out = got;
    if (finished_) {
        const std::size_t tail = std::min(frames - got, Limiter::kLookahead - 1);
        std::fill(tmp_.begin() + std::ptrdiff_t(2 * got), tmp_.begin() + std::ptrdiff_t(2 * (got + tail)), 0.0f);
        out += tail;
    }
    lim_.run(tmp_.data(), out);
    for (std::size_t k = 0; k < 2 * out; ++k) {
        const float v = tmp_[k] * 32767.0f;
        const long a = std::lround(std::max(-65536.0f, std::min(65536.0f, v)));
        peak_ = std::max<std::uint64_t>(peak_, std::uint64_t(a < 0 ? -a : a));
        add[k] = static_cast<std::int32_t>(a);
    }
    gain_ = g1;
    mixed_ += got;
}

// ---- the limiter ----

void Limiter::reset() {
    std::fill(std::begin(x_), std::end(x_), 0.0f);
    std::fill(std::begin(need_), std::end(need_), 1.0f);
    std::fill(std::begin(env_), std::end(env_), 1.0f);
    at_ = 0;
    env_now_ = 1.0f;
}

void Limiter::run(float* lr, std::size_t frames) {
    for (std::size_t k = 0; k < frames; ++k) {
        const float l = lr[2 * k], r = lr[2 * k + 1];
        const float peak = std::max(std::fabs(l), std::fabs(r));
        x_[2 * at_] = l;
        x_[2 * at_ + 1] = r;
        need_[at_] = peak > kCeiling ? kCeiling / peak : 1.0f;
        // the need held over the window (every frame still in the delay), released slowly towards 1
        float hold = 1.0f;
        for (float n : need_) hold = std::min(hold, n);
        env_now_ = std::min(hold, env_now_ + (1.0f - env_now_) * kRelease);
        env_[at_] = env_now_;
        // the gain: the envelope averaged over the window; each value in it is at most the need of the frame leaving
        // the delay now (every hold window covers that frame), so that frame comes out at or under the ceiling
        float sum = 0.0f;
        for (float e : env_) sum += e;
        const float g = sum * (1.0f / float(kLookahead));
        at_ = (at_ + 1) % kLookahead;   // the oldest frame: the one that leaves now
        lr[2 * k] = x_[2 * at_] * g;
        lr[2 * k + 1] = x_[2 * at_ + 1] * g;
        if (g < 1.0f) {
            ++limited_;
            min_gain_ = std::min(min_gain_, g);
        }
    }
}

// ---- loudness (musicloud) ----

namespace {
// The whole of `text` to `file` through `file`.tmp and a rename
bool write_atomic(const std::string& file, const std::string& text, std::string* why) {
    namespace fs = std::filesystem;
    const fs::path to = upath(file), tmp = upath(file + ".tmp");
    std::error_code ec;
    if (to.has_parent_path()) fs::create_directories(to.parent_path(), ec);
#if defined(_WIN32)
    std::FILE* f = _wfopen(tmp.c_str(), L"wb");
#else
    std::FILE* f = std::fopen(tmp.c_str(), "wb");
#endif
    if (!f) {
        if (why) *why = "cannot write " + file + ".tmp";
        return false;
    }
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (std::fclose(f) != 0 || !ok) {
        if (why) *why = "cannot write " + file + ".tmp";
        fs::remove(tmp, ec);
        return false;
    }
    fs::rename(tmp, to, ec);
    if (ec) {
        if (why) *why = ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}
}  // namespace

double LoudnessMeter::Biquad::run(double x, int c) {   // transposed direct form II
    const double y = b0 * x + z1[c];
    z1[c] = b1 * x - a1 * y + z2[c];
    z2[c] = b2 * x - a2 * y;
    return y;
}

LoudnessMeter::LoudnessMeter(unsigned rate) {
    const double fs = rate ? double(rate) : 48000.0, pi = 3.14159265358979323846;
    {   // stage 1: the head's high shelf (+4 dB above ~1.7 kHz)
        const double f0 = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196;
        const double k = std::tan(pi * f0 / fs), vh = std::pow(10.0, g / 20.0), vb = std::pow(vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        shelf_.b0 = (vh + vb * k / q + k * k) / a0;
        shelf_.b1 = 2.0 * (k * k - vh) / a0;
        shelf_.b2 = (vh - vb * k / q + k * k) / a0;
        shelf_.a1 = 2.0 * (k * k - 1.0) / a0;
        shelf_.a2 = (1.0 - k / q + k * k) / a0;
    }
    {   // stage 2: the RLB high pass (~38 Hz)
        const double f0 = 38.13547087602444, q = 0.5003270373238773;
        const double k = std::tan(pi * f0 / fs), a0 = 1.0 + k / q + k * k;
        pass_.b0 = 1.0;
        pass_.b1 = -2.0;
        pass_.b2 = 1.0;
        pass_.a1 = 2.0 * (k * k - 1.0) / a0;
        pass_.a2 = (1.0 - k / q + k * k) / a0;
    }
    sub_len_ = std::size_t(std::lround(fs / 10.0));
}

void LoudnessMeter::add(const float* lr, std::size_t frames) {
    for (std::size_t i = 0; i < frames; ++i) {
        for (int c = 0; c < 2; ++c) {
            const double x = std::isfinite(lr[2 * i + std::size_t(c)]) ? double(lr[2 * i + std::size_t(c)]) : 0.0;
            peak_ = std::max(peak_, std::fabs(x));
            const double y = pass_.run(shelf_.run(x, c), c);
            sub_sum_ += y * y;
        }
        if (++sub_at_ == sub_len_) {   // a 100 ms step: the 400 ms block ending here
            sub_[subs_ % 4] = sub_sum_;
            ++subs_;
            sub_sum_ = 0.0;
            sub_at_ = 0;
            if (subs_ >= 4) blocks_.push_back((sub_[0] + sub_[1] + sub_[2] + sub_[3]) / double(4 * sub_len_));
        }
    }
}

double LoudnessMeter::integrated() const {
    const auto lufs = [](double ms) { return -0.691 + 10.0 * std::log10(ms); };
    const double abs_gate = std::pow(10.0, (-70.0 + 0.691) / 10.0);
    double sum = 0.0;
    std::size_t n = 0;
    for (double b : blocks_)
        if (b > abs_gate) sum += b, ++n;
    if (n == 0) return -HUGE_VAL;
    const double rel_gate = std::pow(10.0, (lufs(sum / double(n)) - 10.0 + 0.691) / 10.0);
    sum = 0.0;
    n = 0;
    for (double b : blocks_)
        if (b > abs_gate && b > rel_gate) sum += b, ++n;
    return n ? lufs(sum / double(n)) : -HUGE_VAL;
}

bool measure_loudness(const std::string& path, double& lufs, double& peak, std::string* why, const std::atomic<bool>* stop,
                      bool* stopped) {
    if (stopped) *stopped = false;
    std::unique_ptr<Decoder> d = Decoder::open(path, why);
    if (!d) return false;
    LoudnessMeter m(d->rate());
    std::vector<float> buf(2 * 4096);
    for (std::size_t got; (got = d->read(buf.data(), 4096)) > 0;) {
        if (stop && stop->load(std::memory_order_relaxed)) {
            if (stopped) *stopped = true;
            if (why) *why = "stopped";
            return false;
        }
        m.add(buf.data(), got);
    }
    lufs = m.integrated();
    peak = m.peak();
    return true;
}

float loudness_gain(double lufs, double peak) {
    if (!std::isfinite(lufs)) return 1.0f;
    double db = std::clamp(kLoudnessTarget - lufs, -kMaxCut, kMaxBoost);
    if (db > 0.0 && peak > 0.0) {   // the boost: as far as the peaks go over the Limiter's ceiling by kLimitAllowance
        const double room = 20.0 * std::log10(double(Limiter::kCeiling) / peak) + kLimitAllowance;
        db = std::min(db, std::max(0.0, room));
    }
    return float(std::pow(10.0, db / 20.0));
}

double LoudnessCache::quantize(double v, int decimals) {
    char b[64];
    std::snprintf(b, sizeof b, "%.*f", decimals, v);
    return std::strtod(b, nullptr);
}

bool LoudnessCache::stat(const std::string& path, std::uint64_t& size, std::int64_t& time) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path p = upath(path);
    const std::uintmax_t sz = fs::file_size(p, ec);
    if (ec) return false;
    const fs::file_time_type t = fs::last_write_time(p, ec);
    if (ec) return false;
    size = std::uint64_t(sz);
    time = std::int64_t(t.time_since_epoch().count());   // the system's own file time (a key, compared only)
    return true;
}

void LoudnessCache::set_file(const std::string& file) {
    std::lock_guard<std::mutex> l(m_);
    file_ = file;
}

bool LoudnessCache::load(const std::string& file, bool prune) {
    set_file(file);
    std::FILE* f = file.empty() ? nullptr : open_file(file);
    if (!f) return false;
    std::string text;
    char buf[4096];
    for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
    std::fclose(f);
    const bool ok = parse(text);
    if (prune) prune_missing();
    return ok;
}

void LoudnessCache::prune_missing() {
    std::vector<std::string> paths;
    {
        std::lock_guard<std::mutex> l(m_);
        paths.reserve(recs_.size());
        for (const auto& r : recs_) paths.push_back(r.first);
    }
    std::vector<std::string> gone;   // (looked at without the lock: get() is not held up by a slow disk)
    for (const std::string& p : paths) {
        std::error_code ec;
        if (!std::filesystem::exists(upath(p), ec) && !ec) gone.push_back(p);
    }
    if (gone.empty()) return;
    std::lock_guard<std::mutex> l(m_);
    for (const std::string& p : gone) recs_.erase(p);
    dirty_ = true;
}

bool LoudnessCache::parse(const std::string& text) {
    std::lock_guard<std::mutex> l(m_);
    std::size_t at = 0;
    bool ok = true;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::size_t tabs[4], from = 0;
        bool good = true;
        for (std::size_t& t : tabs) {
            t = line.find('\t', from);
            if (t == std::string::npos) { good = false; break; }
            from = t + 1;
        }
        if (!good || from >= line.size()) { ok = false; continue; }
        Rec r;
        r.e.lufs = std::strtod(line.c_str(), nullptr);
        r.e.peak = std::strtod(line.c_str() + tabs[0] + 1, nullptr);
        r.size = std::strtoull(line.c_str() + tabs[1] + 1, nullptr, 10);
        r.time = std::strtoll(line.c_str() + tabs[2] + 1, nullptr, 10);
        if (line.compare(0, 4, "-inf") == 0) r.e.lufs = -HUGE_VAL;
        recs_[line.substr(tabs[3] + 1)] = r;
    }
    return ok;
}

std::string LoudnessCache::text() const {
    std::lock_guard<std::mutex> l(m_);
    std::string t = "# Burnout 3 port: CUSTOM MUSIC LOUDNESS, the songs measured (EBU R128 LUFS, sample peak, size, time, path)\n";
    char b[96];
    for (const auto& [path, r] : recs_) {
        if (std::isfinite(r.e.lufs)) std::snprintf(b, sizeof b, "%.2f\t%.5f\t%llu\t%lld\t", r.e.lufs, r.e.peak,
                                                   static_cast<unsigned long long>(r.size), static_cast<long long>(r.time));
        else std::snprintf(b, sizeof b, "-inf\t%.5f\t%llu\t%lld\t", r.e.peak, static_cast<unsigned long long>(r.size), static_cast<long long>(r.time));
        t += b;
        t += path;
        t += '\n';
    }
    return t;
}

bool LoudnessCache::get_unchecked(const std::string& path, Entry& e) const {
    std::lock_guard<std::mutex> l(m_);
    const auto it = recs_.find(path);
    if (it == recs_.end()) return false;
    e = it->second.e;
    return true;
}

bool LoudnessCache::get(const std::string& path, Entry& e) const {
    std::uint64_t size = 0;
    std::int64_t time = 0;
    if (!stat(path, size, time)) return false;
    std::lock_guard<std::mutex> l(m_);
    const auto it = recs_.find(path);
    if (it == recs_.end() || it->second.size != size || it->second.time != time) return false;
    e = it->second.e;
    return true;
}

void LoudnessCache::put(const std::string& path, double lufs, double peak) {
    Rec r;
    if (!stat(path, r.size, r.time)) return;
    r.e.lufs = std::isfinite(lufs) ? quantize(lufs, 2) : -HUGE_VAL;   // the file's precision (the class comment)
    r.e.peak = quantize(peak, 5);
    std::lock_guard<std::mutex> l(m_);
    recs_[path] = r;
    dirty_ = true;
}

// ---- tagcache ----
namespace {
std::string tag_escape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '\t') o += "\\t";
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else o += c;
    }
    return o;
}
std::string tag_unescape(const std::string& s) {
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 == s.size()) { o += s[i]; continue; }
        const char n = s[++i];
        o += n == 't' ? '\t' : n == 'n' ? '\n' : n == 'r' ? '\r' : n;
    }
    return o;
}
}  // namespace

bool TagCache::load(const std::string& file) {
    file_ = file;
    recs_.clear();
    dirty_ = false;
    std::FILE* f = file.empty() ? nullptr : open_file(file);
    if (!f) return false;
    std::string text;
    char buf[4096];
    for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
    std::fclose(f);
    if (text.compare(0, std::strlen(kHeader), kHeader) != 0) return false;   // another version: read every file again
    parse(text);
    return true;
}

void TagCache::parse(const std::string& text) {
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> f;
        for (std::size_t from = 0;;) {
            const std::size_t t = line.find('\t', from);
            f.push_back(line.substr(from, t == std::string::npos ? std::string::npos : t - from));
            if (t == std::string::npos) break;
            from = t + 1;
        }
        if (f.size() != 8 || (f[0] != "1" && f[0] != "0") || f[1].empty() || f[2].empty() || f[3].empty()) continue;   // ignored
        char* e1 = nullptr;
        char* e2 = nullptr;
        Rec r;
        r.size = std::strtoull(f[1].c_str(), &e1, 10);
        r.time = std::strtoll(f[2].c_str(), &e2, 10);
        if (!e1 || *e1 || !e2 || *e2) continue;
        r.e.playable = f[0] == "1";
        r.e.tags.title = tag_unescape(f[4]);
        r.e.tags.artist = tag_unescape(f[5]);
        r.e.tags.album = tag_unescape(f[6]);
        r.e.why = tag_unescape(f[7]);
        recs_[tag_unescape(f[3])] = r;
    }
}

std::string TagCache::text() const {
    std::string t = std::string(kHeader) + " (the music folder's files as the scan read them: playable, size, time, path, title, artist, album, why)\n";
    char b[64];
    for (const auto& [rel, r] : recs_) {
        std::snprintf(b, sizeof b, "%d\t%llu\t%lld\t", r.e.playable ? 1 : 0, static_cast<unsigned long long>(r.size), static_cast<long long>(r.time));
        t += b;
        t += tag_escape(rel) + '\t' + tag_escape(r.e.tags.title) + '\t' + tag_escape(r.e.tags.artist) + '\t' + tag_escape(r.e.tags.album) +
             '\t' + tag_escape(r.e.why) + '\n';
    }
    return t;
}

bool TagCache::get(const std::string& rel, std::uint64_t size, std::int64_t time, Entry& e) const {
    const auto it = recs_.find(rel);
    if (it == recs_.end() || it->second.size != size || it->second.time != time) return false;
    e = it->second.e;
    return true;
}

void TagCache::put(const std::string& rel, std::uint64_t size, std::int64_t time, const Entry& e) {
    Rec& r = recs_[rel];
    r.size = size;
    r.time = time;
    r.e = e;
    dirty_ = true;
}

void TagCache::keep_only(const std::vector<std::string>& rels) {
    std::map<std::string, Rec> kept;
    for (const std::string& rel : rels)
        if (const auto it = recs_.find(rel); it != recs_.end()) kept.insert(*it);
    if (kept.size() != recs_.size()) dirty_ = true;
    recs_ = std::move(kept);
}

bool TagCache::save(std::string* why) {
    if (!dirty_) return true;
    if (file_.empty()) {
        if (why) *why = "no file";
        return false;
    }
    dirty_ = false;
    return write_atomic(file_, text(), why);
}

bool LoudnessCache::save(std::string* why) {
    std::lock_guard<std::mutex> one(save_m_);
    std::string file;
    {
        std::lock_guard<std::mutex> l(m_);
        if (!dirty_) return true;
        if (file_.empty()) {
            if (why) *why = "no file";
            return false;
        }
        file = file_;
        dirty_ = false;
    }
    return write_atomic(file, text(), why);
}

void LoudnessService::set_cache_file(const std::string& file) {
    Core& c = *core_;
    std::lock_guard<std::mutex> l(c.m);
    if (file == c.cache_file) return;
    c.cache_file = file;
    c.cache.load(file, false);   // review (musicring): its songs looked for on the worker (run), not here
    c.prune = true;
}

void LoudnessService::start(const std::vector<std::string>& paths) {
    stop();
    Core& c = *core_;
    std::lock_guard<std::mutex> l(c.m);
    job_ = std::make_shared<Job>();
    job_->todo = paths;
    c.job = job_;
    c.running = true;
    try {   // spawnsafe: refused, the songs play unmeasured this time (a later need() starts it again)
        if (b3port::spawn_refused()) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
        worker_ = std::thread([core = core_, job = job_] { run(core, job); });
    } catch (const std::system_error&) {
        b3port::spawn_note("the music's loudness measure");
        c.running = false;
        c.job.reset();
    }
}

// review (as M1, the folder scan): never a wait without bound on the game thread -- a song being opened on a share that
// went away is left to end by itself after kStopWaitMs
void LoudnessService::stop() {
    if (job_) {
        job_->stop = true;
        for (int k = 0; k < kStopWaitMs / 10 && !job_->done; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (worker_.joinable()) {
        if (!job_ || job_->done) worker_.join();
        else worker_.detach();
    }
    job_.reset();
    Core& c = *core_;
    std::lock_guard<std::mutex> l(c.m);
    c.running = false;
    c.job.reset();
    c.first.clear();
}

void LoudnessService::finish() {
    if (worker_.joinable()) worker_.join();
}

void LoudnessService::run(const std::shared_ptr<Core>& core, const std::shared_ptr<Job>& job) {
    Core& c = *core;
    Job& j = *job;
    if (c.prune.exchange(false)) c.cache.prune_missing();
    std::size_t next = 0, since_save = 0;
    for (;;) {
        std::string p;
        {
            std::lock_guard<std::mutex> l(c.m);
            const bool current = c.job == job;
            if (j.stop || !current) {
                if (current) c.running = false;
                break;
            }
            if (!c.first.empty()) p.swap(c.first);
            else if (next < j.todo.size()) p = j.todo[next++];
            else {
                c.running = false;   // (under m: a need() after this starts a new worker)
                break;
            }
        }
        LoudnessCache::Entry e;
        if (c.cache.get(p, e)) { c.checked_put(p); continue; }   // (audit27: a live run's lookup takes it from here)
        double lufs = 0.0, peak = 0.0;
        bool stopped = false;
        if (!measure_loudness(p, lufs, peak, nullptr, &j.stop, &stopped)) {
            if (stopped) continue;
            // R3: not read now (the song's file opened at the scan, so a read failure): gain 1 for this session, nothing
            // kept -- kept as unreadable, the song had no loudness evening until the file changed
            std::lock_guard<std::mutex> l(c.m);
            c.checked[p] = 1.0f;
            continue;
        }
        c.cache.put(p, lufs, peak);
        c.checked_put(p);
        ++c.measured;
        if (++since_save >= 8) {   // the cache saved as it goes (a quit loses at most a few songs' work)
            c.cache.save();
            since_save = 0;
        }
    }
    c.cache.save();
    j.done = true;
}

bool LoudnessService::lookup(const std::string& path, float& gain) {
    Core& c = *core_;
    LoudnessCache::Entry e;
    if (!decode_wait()) {   // audit27: a live run looks at no file on the game thread: the worker's checked gain, else the kept one
        {
            std::lock_guard<std::mutex> l(c.m);
            if (const auto it = c.checked.find(path); it != c.checked.end()) {
                gain = it->second;
                return true;
            }
        }
        if (!c.cache.get_unchecked(path, e)) return false;   // (a changed file: the worker measures it again; its gain then eases in)
        gain = loudness_gain(e.lufs, e.peak);
        return true;
    }
    if (!c.cache.get(path, e)) return false;
    gain = loudness_gain(e.lufs, e.peak);
    return true;
}

void LoudnessService::Core::checked_put(const std::string& path) {
    LoudnessCache::Entry e;
    if (!cache.get(path, e)) return;   // (the worker: the stat here)
    std::lock_guard<std::mutex> l(m);
    checked[path] = loudness_gain(e.lufs, e.peak);
}

bool LoudnessService::need(const std::string& path, float& gain) {
    gain = 1.0f;
    if (lookup(path, gain)) return true;
    bool later = !decode_wait();   // review (musicring): a live run never measures here (a whole song decoded on the game thread)
    if (!later) {
        std::uint64_t size = 0;
        std::int64_t time = 0;
        if (!LoudnessCache::stat(path, size, time)) return true;   // gone: as the file is
        std::string ext = path.substr(path.find_last_of('.') == std::string::npos ? path.size() : path.find_last_of('.'));
        for (char& ch : ext) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        later = size > ((ext == ".flac" || ext == ".wav") ? 5 * now_bytes : now_bytes);
    }
    if (later) {   // big, or a live run: the worker's next (a new worker when it is done with its list)
        bool idle = false;
        {
            std::lock_guard<std::mutex> l(core_->m);
            if (core_->running) core_->first = path;
            else idle = true;
        }
        if (idle) start({path});
        return false;
    }
    double lufs = 0.0, peak = 0.0;
    if (!measure_loudness(path, lufs, peak)) return true;   // (R3: not read now: gain 1, nothing kept for a later start)
    core_->cache.put(path, lufs, peak);
    ++core_->measured;
    core_->cache.save();
    if (!lookup(path, gain)) gain = 1.0f;
    return true;
}

}  // namespace b3music
