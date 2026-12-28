#include "player_key.h"

#include "../b3launcher/sign.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <stdlib.h>
#else
#include <sys/random.h>
#endif
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <mutex>

namespace b3native::online {

namespace fs = std::filesystem;

bool secure_random(void* out, std::size_t n) {
#ifdef _WIN32
    return BCryptGenRandom(nullptr, static_cast<PUCHAR>(out), static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#elif defined(__APPLE__)
    arc4random_buf(out, n);
    return true;
#else
    auto* p = static_cast<unsigned char*>(out);
    while (n > 0) {
        const ssize_t got = getrandom(p, n, 0);
        if (got <= 0) return false;
        p += got;
        n -= static_cast<std::size_t>(got);
    }
    return true;
#endif
}

bool make_key(PlayerKey* k) {
    if (!secure_random(k->seed.data(), k->seed.size())) return false;
    b3launcher::sign::ed25519_public(k->seed.data(), k->pub.data());
    k->number = random_number();
    return true;
}

std::uint16_t random_number(const std::vector<std::uint16_t>& taken) {
    for (int tries = 0; tries < 1000; ++tries) {
        std::uint32_t r = 0;
        if (!secure_random(&r, sizeof r)) r = static_cast<std::uint32_t>(tries * 7919 + 17);
        const std::uint16_t n = static_cast<std::uint16_t>(r % 10000);
        bool used = false;
        for (std::uint16_t t : taken) used = used || t == n;
        if (!used) return n;
    }
    return 0;
}

std::string number_text(std::uint16_t n) {
    char b[8];
    std::snprintf(b, sizeof b, "%04u", static_cast<unsigned>(n % 10000));
    return b;
}

namespace {
template <std::size_t N> std::string hex(const std::array<std::uint8_t, N>& v) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (std::uint8_t b : v) { s += d[b >> 4]; s += d[b & 15]; }
    return s;
}
template <std::size_t N> bool unhex(const std::string& s, std::array<std::uint8_t, N>* v) {
    if (s.size() != 2 * N) return false;
    for (std::size_t i = 0; i < N; ++i) {
        unsigned x = 0;
        for (int j = 0; j < 2; ++j) {
            const char c = s[2 * i + j];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            x = x << 4 | static_cast<unsigned>(d);
        }
        (*v)[i] = static_cast<std::uint8_t>(x);
    }
    return true;
}
}  // namespace

std::string key_file_text(const PlayerKey& k) {
    return "# Burnout 3 player key: your online identity on this computer. Keep this file private: whoever has it can\n"
           "# play as you. (The launcher's ONLINE page exports and imports it.)\n"
           "burnout3-player-key 1\n"
           "seed " + hex(k.seed) + "\n"
           "public " + hex(k.pub) + "\n" +
           (k.number <= 9999 ? "number " + number_text(k.number) + "\n" : std::string()) +
           (k.code_salt != std::array<std::uint8_t, 8>{} ? "codesalt " + hex(k.code_salt) + "\n" : std::string()) +
           (k.streamer ? "streamer on\n" : std::string()) + (k.invites_off ? "invites off\n" : std::string()) +
           (k.max_ping ? "max ping " + std::to_string(k.max_ping) + "\n" : std::string()) +
           (k.presence != std::array<std::uint8_t, 16>{} ? "presenceid " + hex(k.presence) + "\n" : std::string()) +
           (k.hidden ? "online hidden\n" : std::string());
}

bool write_file_durably(const fs::path& to, const std::string& text, bool owner_only) {
    const fs::path tmp = fs::path(to).concat(".tmp");
#ifdef _WIN32
    (void)owner_only;   // (the user data folder is the user's own)
    const HANDLE h = CreateFileW(tmp.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool ok = WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &put, nullptr) && put == text.size() && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok || !MoveFileExW(tmp.wstring().c_str(), to.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.wstring().c_str());
        return false;
    }
    return true;
#else
    const mode_t mode = owner_only ? 0600 : 0644;
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0) return false;
    bool ok = ::fchmod(fd, mode) == 0;   // (an old temporary file's permissions: owner only again, before the text)
    for (std::size_t at = 0; ok && at < text.size();) {
        const ssize_t n = ::write(fd, text.data() + at, text.size() - at);
        if (n <= 0) ok = false;
        else at += static_cast<std::size_t>(n);
    }
    ok = ok && ::fsync(fd) == 0;   // (the data on the disk before the rename)
    ok = ::close(fd) == 0 && ok;
    if (!ok || ::rename(tmp.c_str(), to.c_str()) != 0) { ::unlink(tmp.c_str()); return false; }
    const fs::path dir = to.has_parent_path() ? to.parent_path() : fs::path(".");
    const int d = ::open(dir.c_str(), O_RDONLY);   // (the rename itself on the disk)
    if (d >= 0) { ::fsync(d); ::close(d); }
    return true;
#endif
}

std::uint64_t load_hello_time(const fs::path& dir) {
    std::ifstream f(dir / kHelloTimeFile, std::ios::binary);
    std::string line;
    if (!f || !std::getline(f, line)) return 0;
    if (line.compare(0, 11, "hello time ") != 0) return 0;
    return std::strtoull(line.c_str() + 11, nullptr, 10);
}

bool save_hello_time(const fs::path& dir, std::uint64_t t) {
    static std::mutex m;
    static std::uint64_t written = 0;
    const std::lock_guard<std::mutex> l(m);
    if (t <= written) return true;   // (never lower: a slower writer of an older one)
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (!write_file_durably(dir / kHelloTimeFile, "hello time " + std::to_string(t) + "\n", false)) return false;
    written = t;
    return true;
}

void HelloClock::start(std::uint64_t kept) {
    const std::lock_guard<std::mutex> l(m_);
    last_ = std::max(last_, kept);
    kept_ = std::max(kept_, kept);
}
std::uint64_t HelloClock::next() {
    const std::int64_t wall = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::system_clock::now().time_since_epoch()).count() + offset_;
    const std::lock_guard<std::mutex> l(m_);
    last_ = std::max(static_cast<std::uint64_t>(std::max<std::int64_t>(wall, 0)), last_ + 1);
    if (last_ + kReserveMs / 2 > kept_) want_ = std::max(want_, last_ + kReserveMs);   // (half a reserve left: more)
    return last_;
}
std::uint64_t HelloClock::to_keep() {
    const std::lock_guard<std::mutex> l(m_);
    if (want_ <= kept_) return 0;
    kept_ = want_;
    return kept_;
}

bool new_presence_id(PlayerKey* k) {
    std::array<std::uint8_t, 16> s{};
    do {
        if (!secure_random(s.data(), s.size())) return false;
    } while (s == std::array<std::uint8_t, 16>{} || s == k->presence);
    k->presence = s;
    return true;
}

bool new_code_salt(PlayerKey* k) {
    std::array<std::uint8_t, 8> s{};
    do {
        if (!secure_random(s.data(), s.size())) return false;
    } while (s == std::array<std::uint8_t, 8>{} || s == k->code_salt);
    k->code_salt = s;
    return true;
}

bool parse_key_file(const std::string& text, PlayerKey* k, std::string* why) {
    auto fail = [&](const char* w) { if (why) *why = w; return false; };
    std::istringstream in(text);
    std::string line, seed, pub, number, salt, presence;
    bool streamer = false, invites_off = false, hidden = false;
    std::uint16_t max_ping = 0;
    bool head = false;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (line == "burnout3-player-key 1") head = true;
        else if (line.compare(0, 5, "seed ") == 0) seed = line.substr(5);
        else if (line.compare(0, 7, "public ") == 0) pub = line.substr(7);
        else if (line.compare(0, 7, "number ") == 0) number = line.substr(7);
        else if (line.compare(0, 9, "codesalt ") == 0) salt = line.substr(9);
        else if (line == "streamer on") streamer = true;
        else if (line.compare(0, 11, "presenceid ") == 0) presence = line.substr(11);
        else if (line == "online hidden") hidden = true;
        else if (line == "invites off") invites_off = true;
        else if (line.compare(0, 9, "max ping ") == 0) {   // (longdist; another value than the menu's: any)
            const int v = std::atoi(line.c_str() + 9);
            max_ping = v == 100 || v == 150 || v == 200 ? static_cast<std::uint16_t>(v) : 0;
        }
    }
    PlayerKey r;
    if (!head) return fail("This is not a Burnout 3 player key file.");
    if (!unhex(seed, &r.seed) || !unhex(pub, &r.pub)) return fail("This player key file is damaged.");
    std::array<std::uint8_t, 32> check{};
    b3launcher::sign::ed25519_public(r.seed.data(), check.data());
    if (check != r.pub) return fail("This player key file is damaged.");
    if (!number.empty()) {
        if (number.size() != 4 || number.find_first_not_of("0123456789") != std::string::npos) return fail("This player key file is damaged.");
        r.number = static_cast<std::uint16_t>(std::stoi(number));
    }
    if (!salt.empty() && !unhex(salt, &r.code_salt)) return fail("This player key file is damaged.");
    if (!presence.empty() && !unhex(presence, &r.presence)) return fail("This player key file is damaged.");
    r.hidden = hidden;
    r.streamer = streamer;
    r.invites_off = invites_off;
    r.max_ping = max_ping;
    if (k) *k = r;
    return true;
}

bool load_key(const fs::path& dir, PlayerKey* k, std::string* why) {
    std::ifstream f(dir / kKeyFile, std::ios::binary);
    if (!f) { if (why) *why = "There is no player key yet."; return false; }
#ifndef _WIN32
    std::error_code ec;   // a copy (a portable-mode move, a backup put back) may have made it readable to others: owner only again
    const fs::perms p = fs::status(dir / kKeyFile, ec).permissions();
    if (!ec && (p & (fs::perms::group_all | fs::perms::others_all)) != fs::perms::none)
        fs::permissions(dir / kKeyFile, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
#endif
    std::ostringstream ss;
    ss << f.rdbuf();
    return parse_key_file(ss.str(), k, why);
}

bool save_key(const fs::path& dir, const PlayerKey& k, std::string* why) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    // (owner only before the key is in it; on the disk before the rename: the review's check -- a power cut could leave the key
    // file empty, and a damaged one is never replaced: the player's identity and friends lost)
    if (!write_file_durably(dir / kKeyFile, key_file_text(k), true)) { if (why) *why = "Cannot write the player key file."; return false; }
    return true;
}

bool replace_key(const fs::path& dir, const PlayerKey& k, std::string* why, fs::path* backup, std::int64_t now_unix) {
    if (backup) backup->clear();
    // (read whole, as b3io::read_text does -- this file stays C++17 for the lobby server's build: a key there that does not
    //  read, or reads cut short, is never "kept")
    std::string old;
    std::error_code ec;
    const bool there = fs::exists(dir / kKeyFile, ec);
    if (ec) { if (why) *why = "Cannot read the player key file to keep it."; return false; }
    if (there) {
        std::ifstream f(dir / kKeyFile, std::ios::binary);
        bool ok = static_cast<bool>(f);
        try {
            if (ok) old.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        } catch (const std::exception&) {
            ok = false;
        }
        const auto n = fs::file_size(dir / kKeyFile, ec);
        if (!ok || f.bad() || ec || n != old.size() || old.empty()) {
            if (why) *why = "Cannot read the player key file to keep it.";
            return false;
        }
    }
    if (there) {
        const std::time_t t = now_unix >= 0 ? static_cast<std::time_t>(now_unix) : std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        char stamp[32];
        std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tm);
        std::error_code ec;
        fs::path to = dir / ("player_key-" + std::string(stamp) + ".txt.bak");
        for (int n = 2; fs::exists(to, ec) && n < 1000; ++n) to = dir / ("player_key-" + std::string(stamp) + "-" + std::to_string(n) + ".txt.bak");
        // (the old key whole, owner only, in a name of its own, before anything replaces it)
        if (fs::exists(to, ec) || !write_file_durably(to, old, true)) { if (why) *why = "Cannot keep the old player key."; return false; }
        if (backup) *backup = to;
    }
    return save_key(dir, k, why);
}

bool load_or_create_key(const fs::path& dir, PlayerKey* k, std::string* why) {
    std::error_code ec;
    if (fs::exists(dir / kKeyFile, ec)) {   // (a damaged file is never replaced by itself)
        if (!load_key(dir, k, why)) return false;
        const bool no_number = k->number == PlayerKey::kNoNumber, no_salt = k->code_salt == std::array<std::uint8_t, 8>{};
        const bool no_presence = k->presence == std::array<std::uint8_t, 16>{};
        if (no_number) k->number = random_number();   // (a key made before numbers: its number made now, and kept)
        if (no_salt) new_code_salt(k);                // (before the salt: its code made now, and kept)
        if (no_presence) new_presence_id(k);          // (item 8a: before the presence id: made now, and kept)
        if (no_number || no_salt || no_presence) save_key(dir, *k, nullptr);
        return true;
    }
    PlayerKey n;
    if (!make_key(&n) || !new_code_salt(&n) || !new_presence_id(&n)) { if (why) *why = "This computer gave no random numbers for a key."; return false; }
    if (!save_key(dir, n, why)) return false;
    *k = n;
    return true;
}

Fingerprint key_fingerprint(const std::array<std::uint8_t, 32>& pub) {
    const std::array<std::uint8_t, 64> h = b3launcher::sign::sha512(pub.data(), pub.size());
    Fingerprint f{};
    for (std::size_t i = 0; i < f.size(); ++i) f[i] = h[i];
    return f;
}

std::string fingerprint_hex(const Fingerprint& f) {
    static const char* x = "0123456789abcdef";
    std::string s;
    for (std::uint8_t b : f) { s += x[b >> 4]; s += x[b & 15]; }
    return s;
}

bool parse_fingerprint_hex(const std::string& s, Fingerprint* f) {
    if (s.size() != 16) return false;
    Fingerprint r{};
    for (std::size_t i = 0; i < 16; ++i) {
        const char c = s[i];
        const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) return false;
        r[i / 2] = static_cast<std::uint8_t>(r[i / 2] << 4 | v);
    }
    if (f) *f = r;
    return true;
}

std::string key_tag(const std::array<std::uint8_t, 32>& pub) { return fingerprint_tag(key_fingerprint(pub)); }

std::string fingerprint_tag(const Fingerprint& h) {
    static const char* a = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    const std::uint32_t v = static_cast<std::uint32_t>(h[0]) << 12 | static_cast<std::uint32_t>(h[1]) << 4 | h[2] >> 4;   // 20 bits
    std::string t;
    for (int i = 3; i >= 0; --i) t += a[v >> (5 * i) & 31];
    return t;
}

std::string clean_name(const std::string& name) {
    std::string n;
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 32 || u > 126 || c == '=' || c == '"' || c == '#' || c == '%' || c == '\\') continue;
        if (n.size() < 15) n += c;
    }
    while (!n.empty() && n.back() == ' ') n.pop_back();
    while (!n.empty() && n.front() == ' ') n.erase(n.begin());
    return n;
}

std::string display_name(const std::string& name, std::uint16_t number) {
    const std::string n = clean_name(name);
    return (n.empty() ? std::string("Player") : n) + (number <= 9999 ? "#" + number_text(number) : std::string());
}

std::string shown_name(const std::string& name, std::uint16_t number, const std::vector<std::string>& others) {
    const std::string n = clean_name(name);
    auto low = [](std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
    bool clash = false;
    for (const std::string& o : others) clash = clash || low(clean_name(o)) == low(n);
    return clash ? display_name(name, number) : (n.empty() ? std::string("Player") : n);
}

}  // namespace b3native::online

namespace b3native::online {

AccountFields account_fields(const std::string& name, const PlayerKey& k) {
    std::string base;
    for (char c : clean_name(name))
        if (((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) && base.size() < 12) base += c;
    if (base.empty() || (base[0] >= '0' && base[0] <= '9')) base = ("B3" + base).substr(0, 12);
    AccountFields f;
    {   // (its tag from the fingerprint's bytes 5-7: past the short code's 40 bits, so the lobby never sees part of the code)
        const Fingerprint fp = key_fingerprint(k.pub);
        Fingerprint shifted{};
        for (std::size_t i = 0; i + 5 < fp.size(); ++i) shifted[i] = fp[i + 5];
        f.account = base + fingerprint_tag(shifted);
    }
    std::string m = "B3ACCOUNT";
    m.append(reinterpret_cast<const char*>(k.seed.data()), k.seed.size());
    const std::array<std::uint8_t, 64> h = b3launcher::sign::sha512(m.data(), m.size());
    static const char* a = "0123456789abcdefghjkmnpqrstvwxyz";
    for (int i = 0; i < 10; ++i) f.password += a[h[i] & 31];
    for (char c : f.account) f.mail += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    f.mail += "@burnout3.invalid";
    return f;
}

}  // namespace b3native::online
