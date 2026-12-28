#include "online_code.h"

#include <algorithm>

#include "online_link.h"
#include "sha256.h"
#include "../b3launcher/sign.h"

#include <chrono>
#include <cstdio>
#include <random>

namespace b3native::online {

namespace {
constexpr char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";   // Crockford's base32
constexpr std::uint64_t kCheckK0 = 0x6233636f64650001ULL, kCheckK1 = 0x696e766974650001ULL;   // a fixed key: the check only
constexpr unsigned kVersion = 1, kVersionPinned = 2;   // 2: the host key's fingerprint after the endpoints (online M7)

int symbol_value(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    if (c == 'O') c = '0';
    if (c == 'I' || c == 'L') c = '1';
    for (int i = 0; i < 32; ++i)
        if (kAlphabet[i] == c) return i;
    return -1;
}
std::uint16_t check16(const std::string& bytes) { return static_cast<std::uint16_t>(siphash24(kCheckK0, kCheckK1, bytes) & 0xFFFF); }
}  // namespace

namespace {
bool argon_of(const std::string& m, const std::uint8_t* salt, std::uint32_t salt_size, std::array<std::uint8_t, 32>* out) {
    *out = {};
    return b3launcher::sign::argon2id(out->data(), static_cast<std::uint32_t>(out->size()), kCodeArgonKiB, kCodeArgonPasses, m.data(),
                                      static_cast<std::uint32_t>(m.size()), salt, salt_size);
}
}  // namespace
ShortCode short_code_of(const std::array<std::uint8_t, 32>& pub, const CodeSalt& salt) {
    std::string m = "b3online/code/";
    m.append(reinterpret_cast<const char*>(pub.data()), pub.size());
    std::array<std::uint8_t, 32> h{};
    if (!argon_of(m, salt.data(), static_cast<std::uint32_t>(salt.size()), &h)) return ShortCode{};
    return {h[0], h[1], h[2], h[3], h[4]};
}
CodeSecret code_secret_of(const ShortCode& code) {
    static constexpr char kSalt[] = "b3online/code-secret/v1";   // (fixed and versioned: a new one makes every code's keys new)
    std::string m = "b3online/code-secret/";
    m.append(reinterpret_cast<const char*>(code.data()), code.size());
    CodeSecret s{};
    if (!argon_of(m, reinterpret_cast<const std::uint8_t*>(kSalt), sizeof kSalt - 1, &s)) return CodeSecret{};
    return s;
}

CodeWorker::~CodeWorker() {
    {
        std::lock_guard<std::mutex> lk(m_);
        stop_ = true;
    }
    cv_.notify_all();
    if (t_.joinable()) t_.join();
}
bool CodeWorker::get_job(const Job& job, std::array<std::uint8_t, 32>* out, bool* full) {
    std::lock_guard<std::mutex> lk(m_);
    if (full) *full = false;
    for (const auto& d : done_)
        if (d.first == job) { if (out) *out = d.second; return true; }
    for (const Job& j : queue_)
        if (j == job) return false;
    if (queue_.size() >= kMaxQueued) { if (full) *full = true; return false; }
    queue_.push_back(job);
    if (!t_.joinable()) t_ = std::thread([this] { run(); });
    cv_.notify_all();
    return false;
}
bool CodeWorker::get(const std::array<std::uint8_t, 32>& pub, const CodeSalt& salt, ShortCode* out, bool* full) {
    Job j;
    j.pub = pub;
    j.salt = salt;
    std::array<std::uint8_t, 32> h{};
    if (!get_job(j, &h, full)) return false;
    if (out) *out = {h[0], h[1], h[2], h[3], h[4]};
    return true;
}
bool CodeWorker::get_secret(const ShortCode& code, CodeSecret* out, bool* full) {
    Job j;
    j.secret = true;
    j.code = code;
    return get_job(j, out, full);
}
ShortCode CodeWorker::wait(const std::array<std::uint8_t, 32>& pub, const CodeSalt& salt) {
    ShortCode c{};
    if (get(pub, salt, &c)) return c;
    c = short_code_of(pub, salt);   // (here, beside the thread: the same result)
    return c;
}
std::size_t CodeWorker::made() const {
    std::lock_guard<std::mutex> lk(m_);
    return made_;
}
void CodeWorker::run() {
    std::unique_lock<std::mutex> lk(m_);
    for (;;) {
        cv_.wait(lk, [this] { return stop_ || !queue_.empty(); });
        if (stop_) return;
        const Job j = queue_.front();
        lk.unlock();
        std::array<std::uint8_t, 32> h{};
        if (j.secret) h = code_secret_of(j.code);
        else { const ShortCode c = short_code_of(j.pub, j.salt); std::copy(c.begin(), c.end(), h.begin()); }
        lk.lock();
        queue_.pop_front();
        done_.emplace_back(j, h);
        ++made_;
        while (done_.size() > kCached) done_.pop_front();
    }
}

std::string short_code_text(const ShortCode& f) {
    std::uint64_t v = 0;
    for (int i = 0; i < 5; ++i) v = v << 8 | f[static_cast<std::size_t>(i)];
    std::string s;
    for (int i = 7; i >= 0; --i) {
        s += kAlphabet[v >> (5 * i) & 31];
        if (i == 4) s += '-';
    }
    return s;
}

bool parse_short_code(const std::string& text, ShortCode* out) {
    std::uint64_t v = 0;
    int n = 0;
    for (char c : text) {
        if (c == '-' || c == ' ' || c == '\t') continue;
        const int x = symbol_value(c);
        if (x < 0 || ++n > 8) return false;
        v = v << 5 | static_cast<unsigned>(x);
    }
    if (n != 8) return false;
    if (out)
        for (int i = 0; i < 5; ++i) (*out)[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * (4 - i)) & 255);
    return true;
}

bool code_endpoint_ok(const CodeEndpoint& e) {
    const unsigned a = e.ip >> 24;
    if (e.port == 0 || e.ip == 0 || a == 0 || a >= 224) return false;   // 0.x, multicast, reserved, broadcast
    return true;
}

std::string endpoint_text(const CodeEndpoint& e) {
    char b[32];
    std::snprintf(b, sizeof b, "%u.%u.%u.%u:%u", e.ip >> 24, e.ip >> 16 & 255, e.ip >> 8 & 255, e.ip & 255, e.port);
    return b;
}

std::string encode_invite(const InviteCode& code) {
    const std::size_t n = code.endpoints.size();
    if (n == 0 || n > kMaxCodeEndpoints) return "";
    for (const CodeEndpoint& e : code.endpoints)
        if (!code_endpoint_ok(e)) return "";
    std::string bytes(1, static_cast<char>((code.pinned ? kVersionPinned : kVersion) << 5 | static_cast<unsigned>(code.kind) << 4 | (n - 1) << 2));
    for (const CodeEndpoint& e : code.endpoints) {
        for (int i = 3; i >= 0; --i) bytes += static_cast<char>(e.ip >> (8 * i));
        bytes += static_cast<char>(e.port >> 8);
        bytes += static_cast<char>(e.port & 255);
    }
    if (code.pinned) bytes.append(reinterpret_cast<const char*>(code.host_key.data()), code.host_key.size());
    const std::uint16_t c = check16(bytes);
    bytes += static_cast<char>(c >> 8);
    bytes += static_cast<char>(c & 255);
    // base32, most significant bits first; the last symbol padded with zero bits
    std::string sym;
    unsigned acc = 0, bits = 0;
    for (unsigned char b : bytes) {
        acc = acc << 8 | b;
        bits += 8;
        while (bits >= 5) { sym += kAlphabet[acc >> (bits - 5) & 31]; bits -= 5; }
        acc &= (1u << bits) - 1;
    }
    if (bits) sym += kAlphabet[acc << (5 - bits) & 31];
    std::string out;
    for (std::size_t i = 0; i < sym.size(); ++i) {
        if (i && i % 4 == 0) out += '-';
        out += sym[i];
    }
    return out;
}

bool decode_invite(const std::string& text, InviteCode* out, std::string* why) {
    auto fail = [&](const char* w) { if (why) *why = w; return false; };
    std::string bytes;
    unsigned acc = 0, bits = 0;
    std::size_t symbols = 0;
    for (char c : text) {
        if (c == '-' || c == ' ' || c == '\t') continue;
        const int v = symbol_value(c);
        if (v < 0) return fail("This is not an invite code: it has a character a code never has.");
        ++symbols;
        acc = acc << 5 | static_cast<unsigned>(v);
        bits += 5;
        if (bits >= 8) { bytes += static_cast<char>(acc >> (bits - 8) & 255); bits -= 8; acc &= (1u << bits) - 1; }
    }
    if (symbols == 0) return fail("Type or paste the host's invite code.");
    if (bits >= 5 || (acc != 0)) return fail("This code is not complete: check that every character was copied.");
    if (bytes.size() < 1 + 6 + 2) return fail("This code is too short: check that every character was copied.");
    const unsigned head = static_cast<unsigned char>(bytes[0]);
    if (head >> 5 != kVersion && head >> 5 != kVersionPinned) return fail("This code was made by another version of the game.");
    const bool pinned = head >> 5 == kVersionPinned;
    const std::size_t n = (head >> 2 & 3) + 1;
    if (bytes.size() != 1 + 6 * n + (pinned ? 8 : 0) + 2) return fail("This code is not complete: check that every character was copied.");
    const std::uint16_t got = static_cast<std::uint16_t>(static_cast<unsigned char>(bytes[bytes.size() - 2]) << 8 | static_cast<unsigned char>(bytes.back()));
    if (got != check16(bytes.substr(0, bytes.size() - 2))) return fail("This code has a typo: check it against the host's.");
    InviteCode c;
    c.kind = (head >> 4 & 1) ? CodeKind::kReply : CodeKind::kInvite;
    for (std::size_t i = 0; i < n; ++i) {
        CodeEndpoint e;
        for (int k = 0; k < 4; ++k) e.ip = e.ip << 8 | static_cast<unsigned char>(bytes[1 + 6 * i + k]);
        e.port = static_cast<std::uint16_t>(static_cast<unsigned char>(bytes[1 + 6 * i + 4]) << 8 | static_cast<unsigned char>(bytes[1 + 6 * i + 5]));
        if (!code_endpoint_ok(e)) return fail("This code holds an address no one can reach.");
        c.endpoints.push_back(e);
    }
    c.pinned = pinned;
    if (pinned)
        for (std::size_t k = 0; k < 8; ++k) c.host_key[k] = static_cast<std::uint8_t>(bytes[1 + 6 * n + k]);
    if (out) *out = c;
    return true;
}

bool parse_join_text(const std::string& text, std::uint16_t default_port, InviteCode* out, std::string* why) {
    std::string t;
    for (char c : text) if (c != ' ' && c != '\t' && c != '\r' && c != '\n') t += c;
    if (t.find('.') != std::string::npos) {   // a typed address
        CodeEndpoint e;
        if (!parse_endpoint(t, default_port, &e.ip, &e.port) || !code_endpoint_ok(e)) {
            if (why) *why = "This is not an address: type four numbers with dots, as 192.168.1.20, and the port after a colon if it is not the usual one.";
            return false;
        }
        if (out) { *out = InviteCode{}; out->endpoints = {e}; }   // (pins nothing)
        return true;
    }
    return decode_invite(t, out, why);
}
bool find_join_code(const std::string& text, std::uint16_t default_port, InviteCode* out, std::string* code_word, std::string* why) {
    if (parse_join_text(text, default_port, out, why) && !out->endpoints.empty()) {
        if (code_word) *code_word = text;
        return true;
    }
    for (std::size_t a = 0; a < text.size();) {
        const std::size_t b = std::min(text.find(' ', a), text.size());
        InviteCode w;
        if (b - a >= 9 && parse_join_text(text.substr(a, b - a), default_port, &w, nullptr) && !w.endpoints.empty()) {
            *out = w;
            if (code_word) *code_word = text.substr(a, b - a);
            return true;
        }
        a = b + 1;
    }
    return false;
}

}  // namespace b3native::online

namespace b3native::online {
std::string mask_codes(const std::string& text, const std::string& hidden) {
    std::string out;
    for (std::size_t a = 0; a <= text.size();) {
        const std::size_t b = std::min(text.find(' ', a), text.size());
        std::string w = text.substr(a, b - a), tail;
        while (!w.empty() && (w.back() == '.' || w.back() == ',' || w.back() == '!' || w.back() == '?' || w.back() == ')' || w.back() == ';')) {
            tail.insert(tail.begin(), w.back());
            w.pop_back();
        }
        InviteCode c;
        const bool code = w.size() >= 9 && (parse_short_code(w, nullptr) || (decode_invite(w, &c, nullptr) && !c.endpoints.empty()));
        out += (code ? hidden + tail : text.substr(a, b - a));
        if (b < text.size()) out += ' ';
        a = b + 1;
    }
    return out;
}
}  // namespace b3native::online

namespace b3native::online {
std::string code_for_log(const std::string& code) {
    if (const char* e = std::getenv("B3NATIVE_ONLINE_LOG_CODES"); e && e[0] == '1' && e[1] == 0) return code;
    static const std::array<std::uint64_t, 2> key = [] {
        std::random_device rd;   // (the system's randomness; the clock mixed in as well)
        std::array<std::uint64_t, 2> k{};
        for (auto& w : k) w = (static_cast<std::uint64_t>(rd()) << 32) ^ rd();
        k[0] ^= static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        return k;
    }();
    const std::uint64_t h = siphash24(key[0], key[1], code);
    char b[16];
    std::snprintf(b, sizeof b, "tag %04X", static_cast<unsigned>(h & 0xFFFFu));
    return b;
}
}  // namespace b3native::online
