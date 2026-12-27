// lobby_client.cpp -- see lobby_client.h
#include "lobby_client.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace b3native::online::lobby {

namespace {

void be(std::string& o, std::uint64_t v, int bytes) {
    for (int i = bytes - 1; i >= 0; --i) o.push_back(static_cast<char>(v >> (8 * i) & 0xFF));
}

std::string json_text(const std::string& latin1) {   // a JSON string of Latin-1 bytes (as UTF-8)
    std::string o = "\"";
    for (unsigned char c : latin1) {
        if (c == '"' || c == '\\') { o += '\\'; o += static_cast<char>(c); }
        else if (c < 0x80) o += static_cast<char>(c);
        else { o += static_cast<char>(0xC0 | c >> 6); o += static_cast<char>(0x80 | (c & 0x3F)); }
    }
    return o + "\"";
}

std::string hex16(std::uint64_t v) {
    char b[17];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}

int b64v(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

bool unbase64(const std::string& s, std::string* out) {
    out->clear();
    unsigned acc = 0;
    int bits = 0;
    for (char c : s) {
        if (c == '=') break;
        const int v = b64v(c);
        if (v < 0) return false;
        acc = acc << 6 | static_cast<unsigned>(v);
        bits += 6;
        if (bits >= 8) { bits -= 8; out->push_back(static_cast<char>(acc >> bits & 0xFF)); }
    }
    return true;
}

// a small reader of the list's JSON (objects, arrays, strings with escapes, numbers, true / false / null)
struct Reader {
    const std::string& s;
    std::size_t i = 0;
    void ws() { while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i; }
    bool eat(char c) { ws(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    bool string(std::string* out) {
        ws();
        if (i >= s.size() || s[i] != '"') return false;
        ++i;
        out->clear();
        while (i < s.size() && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < s.size()) {
                const char e = s[i + 1];
                i += 2;
                if (e == 'u' && i + 4 <= s.size()) {
                    const unsigned cp = static_cast<unsigned>(std::strtoul(s.substr(i, 4).c_str(), nullptr, 16));
                    i += 4;
                    if (cp < 0x80) out->push_back(static_cast<char>(cp));
                    else if (cp < 0x800) { out->push_back(static_cast<char>(0xC0 | cp >> 6)); out->push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
                    else { out->push_back(static_cast<char>(0xE0 | cp >> 12)); out->push_back(static_cast<char>(0x80 | (cp >> 6 & 0x3F))); out->push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
                } else {
                    out->push_back(e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e);
                }
            } else {
                out->push_back(s[i++]);
            }
        }
        if (i >= s.size()) return false;
        ++i;
        return true;
    }
    bool number(double* out) {
        ws();
        const char* b = s.c_str() + i;
        char* e = nullptr;
        *out = std::strtod(b, &e);
        if (e == b) return false;
        i += static_cast<std::size_t>(e - b);
        return std::isfinite(*out) && std::fabs(*out) <= 1e9;   // (review: a cast of 1e300 or inf is undefined: refused here)
    }
    bool skip(int depth = 0) {   // any value (nested at most 16 deep: review -- no unbounded recursion on a hostile answer)
        ws();
        if (i >= s.size() || depth > 16) return false;
        if (s[i] == '"') { std::string t; return string(&t); }
        if (s[i] == '{' || s[i] == '[') {
            const char close = s[i] == '{' ? '}' : ']';
            const bool obj = s[i] == '{';
            ++i;
            if (eat(close)) return true;
            for (;;) {
                if (obj) { std::string k; if (!string(&k) || !eat(':')) return false; }
                if (!skip(depth + 1)) return false;
                if (eat(close)) return true;
                if (!eat(',')) return false;
            }
        }
        for (const char* w : {"true", "false", "null"})
            if (s.compare(i, std::string(w).size(), w) == 0) { i += std::string(w).size(); return true; }
        double d;
        return number(&d);
    }
};

bool parse_ipv4(const std::string& t, std::uint32_t* ip) {
    unsigned a, b, c, d;
    char x;
    if (std::sscanf(t.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &x) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return false;
    *ip = a << 24 | b << 16 | c << 8 | d;
    return true;
}

}  // namespace

std::string latin1_name(const std::string& utf8) {
    std::string o;
    for (std::size_t i = 0; i < utf8.size();) {
        unsigned c = static_cast<unsigned char>(utf8[i]);
        if (c >= 0xC2 && c <= 0xC3 && i + 1 < utf8.size()) {   // (U+0080..U+00FF: two bytes)
            c = (c & 0x1F) << 6 | (static_cast<unsigned char>(utf8[i + 1]) & 0x3F);
            i += 2;
        } else if (c < 0x80) {
            ++i;
        } else {
            return std::string();   // (not Latin-1)
        }
        if (c < 0x20 || c == 0x7F || (c >= 0x80 && c < 0xA0)) return std::string();   // (not printable)
        o.push_back(static_cast<char>(c));
    }
    return o.size() >= 1 && o.size() <= 15 ? o : std::string();
}

std::string announce_bytes(const Announce& a) {
    const std::string name = latin1_name(a.name);
    if (name.empty()) return std::string();
    std::string o("b3lobby/1/announce", 18);
    o.push_back('\0');
    o.push_back(static_cast<char>(a.v));
    o.push_back(static_cast<char>(a.compat));
    be(o, a.port, 2);
    o.push_back(static_cast<char>(a.players));
    o.push_back(static_cast<char>(a.max));
    o.push_back(static_cast<char>(a.joinable ? 1 : 0));
    be(o, a.mods, 8);
    o.push_back(static_cast<char>(name.size()));
    o += name;
    be(o, a.number, 2);
    be(o, a.ts, 8);
    o.append(reinterpret_cast<const char*>(a.pub.data()), a.pub.size());
    return o;
}

std::string withdraw_bytes(std::uint8_t v, std::uint8_t compat, std::uint64_t ts, const std::array<std::uint8_t, 32>& pub) {
    std::string o("b3lobby/1/withdraw", 18);
    o.push_back('\0');
    o.push_back(static_cast<char>(v));
    o.push_back(static_cast<char>(compat));
    be(o, ts, 8);
    o.append(reinterpret_cast<const char*>(pub.data()), pub.size());
    return o;
}

std::string base64(const std::uint8_t* p, std::size_t n) {
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    for (std::size_t i = 0; i < n; i += 3) {
        const unsigned b0 = p[i], b1 = i + 1 < n ? p[i + 1] : 0, b2 = i + 2 < n ? p[i + 2] : 0;
        const unsigned w = b0 << 16 | b1 << 8 | b2;
        o += k[w >> 18 & 63];
        o += k[w >> 12 & 63];
        o += i + 1 < n ? k[w >> 6 & 63] : '=';
        o += i + 2 < n ? k[w & 63] : '=';
    }
    return o;
}

std::string announce_json(const Announce& a, const std::array<std::uint8_t, 64>& sig) {
    return "{\"v\":" + std::to_string(a.v) + ",\"compat\":" + std::to_string(a.compat) + ",\"port\":" + std::to_string(a.port) +
           ",\"players\":" + std::to_string(a.players) + ",\"max\":" + std::to_string(a.max) + ",\"joinable\":" + (a.joinable ? "true" : "false") +
           ",\"mods_hash\":\"" + (a.mods ? hex16(a.mods) : std::string()) + "\",\"name\":" + json_text(latin1_name(a.name)) +
           ",\"number\":" + std::to_string(a.number) + ",\"ts\":" + std::to_string(a.ts) + ",\"pub\":\"" + base64(a.pub.data(), 32) +
           "\",\"sig\":\"" + base64(sig.data(), 64) + "\"}";
}

std::string withdraw_json(std::uint8_t v, std::uint8_t compat, std::uint64_t ts, const std::array<std::uint8_t, 32>& pub,
                          const std::array<std::uint8_t, 64>& sig) {
    return "{\"v\":" + std::to_string(v) + ",\"compat\":" + std::to_string(compat) + ",\"ts\":" + std::to_string(ts) + ",\"pub\":\"" +
           base64(pub.data(), 32) + "\",\"sig\":\"" + base64(sig.data(), 64) + "\"}";
}

bool parse_list(const std::string& json, std::vector<Listed>* out) {
    out->clear();
    Reader r{json};
    if (!r.eat('{')) return false;
    if (r.eat('}')) return false;
    bool games = false;
    for (;;) {
        std::string key;
        if (!r.string(&key) || !r.eat(':')) return false;
        if (key == "games") {
            games = true;
            if (!r.eat('[')) return false;
            if (!r.eat(']')) {
                for (;;) {
                    if (!r.eat('{')) return false;
                    Listed g;
                    bool ok = true, have_ip = false, have_pub = false;
                    if (!r.eat('}')) {
                        for (;;) {
                            std::string k;
                            if (!r.string(&k) || !r.eat(':')) return false;
                            std::string t;
                            double d = 0;
                            if (k == "ip" || k == "pub" || k == "name" || k == "mods_hash") {
                                if (!r.string(&t)) return false;
                                if (k == "ip") have_ip = parse_ipv4(t, &g.ip);
                                else if (k == "name") g.name = t.substr(0, 31);
                                else if (k == "mods_hash") g.mods = t.empty() ? 0 : std::strtoull(t.c_str(), nullptr, 16);
                                else {
                                    std::string raw;
                                    have_pub = unbase64(t, &raw) && raw.size() == 32;
                                    if (have_pub) for (std::size_t q = 0; q < 32; ++q) g.pub[q] = static_cast<std::uint8_t>(raw[q]);
                                }
                            } else if (k == "port" || k == "number" || k == "players" || k == "max") {
                                if (!r.number(&d)) return false;
                                if (k == "port") { ok = ok && d >= 1 && d <= 65535; g.port = static_cast<std::uint16_t>(ok ? d : 0); }
                                else if (k == "number") { ok = ok && d >= 0 && d <= 65535; g.number = static_cast<std::uint16_t>(ok ? d : 0); }
                                else if (k == "players") { ok = ok && d >= 0 && d <= 64; g.players = static_cast<int>(ok ? d : 0); }
                                else { ok = ok && d >= 0 && d <= 64; g.max = static_cast<int>(ok ? d : 0); }
                            } else if (!r.skip()) {
                                return false;
                            }
                            if (r.eat('}')) break;
                            if (!r.eat(',')) return false;
                        }
                    }
                    if (ok && have_ip && have_pub && g.port && out->size() < 100) out->push_back(g);
                    if (r.eat(']')) break;
                    if (!r.eat(',')) return false;
                }
            }
        } else if (!r.skip()) {
            return false;
        }
        if (r.eat('}')) break;
        if (!r.eat(',')) return false;
    }
    return games;
}

long long json_int(const std::string& json, const std::string& field, long long def) {
    const std::size_t k = json.find("\"" + field + "\"");
    if (k == std::string::npos) return def;
    std::size_t i = json.find(':', k);
    if (i == std::string::npos) return def;
    ++i;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    char* e = nullptr;
    const long long v = std::strtoll(json.c_str() + i, &e, 10);
    return e == json.c_str() + i ? def : v;
}

std::string json_string(const std::string& json, const std::string& field) {
    const std::size_t k = json.find("\"" + field + "\"");
    if (k == std::string::npos) return std::string();
    Reader r{json};
    r.i = json.find(':', k);
    if (r.i == std::string::npos) return std::string();
    ++r.i;
    std::string t;
    return r.string(&t) ? t : std::string();
}

}  // namespace b3native::online::lobby
