// sign.cpp -- see sign.h
//
// netstack (2026-12-13): the primitives are Monocypher 4.0.3's (src/third_party/monocypher-4.0.3, CC0 / BSD-2; taken
// 2026-12-13): SHA-512, Ed25519 (RFC 8032, the SHA-512 one), X25519, compiled here in this one unit as C++ (its two
// sources below), so every program that had this file's own implementation has Monocypher's instead with no build
// change. Constant-time, audited (2017), with its own test vectors; this file keeps its API (sign.h) and the RFC
// vectors of tests/test_launcher_sign.cpp check the change. Ours on top: Ed25519 public keys and R of small order are
// refused (has_small_order), as libsodium refuses them -- Monocypher's cofactorless check takes (R = the neutral
// element, S = 0) on any message for them.
#include "sign.h"

// Monocypher, as it ships (its two units; the macros they both define dropped between them)
#include "../third_party/monocypher-4.0.3/monocypher.c"
#undef COPY
#undef FOR
#undef MIN
#undef WIPE_BUFFER
#undef WIPE_CTX
#undef ZERO
#include "../third_party/monocypher-4.0.3/monocypher-ed25519.c"
#undef COPY
#undef FOR
#undef MIN
#undef WIPE_BUFFER
#undef WIPE_CTX
#undef ZERO

#include <cstdlib>
#include <cstring>

namespace b3launcher::sign {

void wipe(void* p, std::size_t n) { crypto_wipe(p, n); }

bool argon2id(std::uint8_t* out, std::uint32_t out_len, std::uint32_t kib, std::uint32_t passes, const void* pass, std::uint32_t pass_len,
              const void* salt, std::uint32_t salt_len) {
    if (kib < 8 || passes < 1 || salt_len < 8) return false;
    void* work = std::malloc(static_cast<std::size_t>(kib) * 1024u);
    if (!work) return false;
    const crypto_argon2_config c{CRYPTO_ARGON2_ID, kib, passes, 1};
    const crypto_argon2_inputs in{static_cast<const std::uint8_t*>(pass), static_cast<const std::uint8_t*>(salt), pass_len, salt_len};
    crypto_argon2(out, out_len, work, c, in, crypto_argon2_no_extras);
    std::free(work);
    return true;
}

std::string aead_seal(const std::uint8_t key[32], const std::uint8_t nonce[12], const void* ad, std::size_t ad_len, const void* plain, std::size_t len) {
    std::string out(len + 16, '\0');
    crypto_aead_ctx ctx;
    crypto_aead_init_ietf(&ctx, key, nonce);
    std::uint8_t* o = reinterpret_cast<std::uint8_t*>(out.data());
    crypto_aead_write(&ctx, o, o + len, static_cast<const std::uint8_t*>(ad), ad_len, static_cast<const std::uint8_t*>(plain), len);
    crypto_wipe(&ctx, sizeof ctx);
    return out;
}

bool aead_open(const std::uint8_t key[32], const std::uint8_t nonce[12], const void* ad, std::size_t ad_len, const void* sealed, std::size_t len,
               std::string* plain) {
    if (len < 16) return false;
    const std::size_t n = len - 16;
    std::string p(n, '\0');
    crypto_aead_ctx ctx;
    crypto_aead_init_ietf(&ctx, key, nonce);
    const std::uint8_t* c = static_cast<const std::uint8_t*>(sealed);
    const int bad = crypto_aead_read(&ctx, reinterpret_cast<std::uint8_t*>(p.data()), c + n, static_cast<const std::uint8_t*>(ad), ad_len, c, n);
    crypto_wipe(&ctx, sizeof ctx);
    if (bad) return false;
    if (plain) *plain = std::move(p);
    return true;
}

void blake2b_keyed(std::uint8_t* out, std::size_t out_len, const void* key, std::size_t key_len, const void* msg, std::size_t len) {
    crypto_blake2b_keyed(out, out_len, static_cast<const std::uint8_t*>(key), key_len, static_cast<const std::uint8_t*>(msg), len);
}

std::array<std::uint8_t, 64> sha512(const void* data, std::size_t len) {
    std::array<std::uint8_t, 64> h{};
    crypto_sha512(h.data(), static_cast<const std::uint8_t*>(data), len);
    return h;
}

namespace {
// An Ed25519 point encoding whose point has small order (1, 2, 4 or 8), the sign bit ignored: y = 0, 1, p - 1 and the two
// order-8 ys, and y = p, p + 1 (non-canonical encodings of 0 and 1). As libsodium's list (our own code); the order-8
// values checked with integer Edwards arithmetic (tests/test_launcher_sign.cpp ed25519_small_order_refused)
bool has_small_order(const std::uint8_t e[32]) {
    static const std::uint8_t kBad[7][32] = {
        {0},                                                                                       // y = 0 (order 4)
        {1},                                                                                       // y = 1 (the neutral element)
        {0x26, 0xe8, 0x95, 0x8f, 0xc2, 0xb2, 0x27, 0xb0, 0x45, 0xc3, 0xf4, 0x89, 0xf2, 0xef, 0x98, 0xf0,
         0xd5, 0xdf, 0xac, 0x05, 0xd3, 0xc6, 0x33, 0x39, 0xb1, 0x38, 0x02, 0x88, 0x6d, 0x53, 0xfc, 0x05},   // order 8
        {0xc7, 0x17, 0x6a, 0x70, 0x3d, 0x4d, 0xd8, 0x4f, 0xba, 0x3c, 0x0b, 0x76, 0x0d, 0x10, 0x67, 0x0f,
         0x2a, 0x20, 0x53, 0xfa, 0x2c, 0x39, 0xcc, 0xc6, 0x4e, 0xc7, 0xfd, 0x77, 0x92, 0xac, 0x03, 0x7a},   // order 8
        {0xec, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
         0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f},   // y = p - 1 (order 2)
        {0xed, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
         0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f},   // y = p (0, non-canonical)
        {0xee, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
         0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f},   // y = p + 1 (1, non-canonical)
    };
    for (const auto& b : kBad) {
        bool same = (e[31] & 0x7f) == b[31];
        for (int i = 0; same && i < 31; ++i) same = e[i] == b[i];
        if (same) return true;
    }
    return false;
}
// the 64-byte secret key (seed, public key) Monocypher signs with; the seed copied (Monocypher wipes its seed argument)
void key_pair(const std::uint8_t seed[32], std::uint8_t sk[64], std::uint8_t pub[32]) {
    std::uint8_t s[32];
    std::memcpy(s, seed, 32);
    crypto_ed25519_key_pair(sk, pub, s);   // (s wiped by it)
}
}  // namespace

void ed25519_public(const std::uint8_t seed[32], std::uint8_t pub[32]) {
    std::uint8_t sk[64];
    key_pair(seed, sk, pub);
    crypto_wipe(sk, sizeof sk);
}

void ed25519_sign(const std::uint8_t seed[32], const void* msg, std::size_t len, std::uint8_t sig[64]) {
    std::uint8_t sk[64], pub[32];
    key_pair(seed, sk, pub);
    crypto_ed25519_sign(sig, sk, static_cast<const std::uint8_t*>(msg), len);
    crypto_wipe(sk, sizeof sk);
}

bool ed25519_verify(const std::uint8_t pub[32], const void* msg, std::size_t len, const std::uint8_t sig[64]) {
    if (has_small_order(pub) || has_small_order(sig)) return false;   // (the key, and R)
    return crypto_ed25519_check(sig, pub, static_cast<const std::uint8_t*>(msg), len) == 0;
}

bool x25519(std::uint8_t out[32], const std::uint8_t scalar[32], const std::uint8_t u[32]) {
    crypto_x25519(out, scalar, u);
    std::uint8_t acc = 0;   // (an all-zero secret: a point of small order: refused)
    for (int i = 0; i < 32; ++i) acc |= out[i];
    return acc != 0;
}

void x25519_public(std::uint8_t out[32], const std::uint8_t scalar[32]) { crypto_x25519_public_key(out, scalar); }

// ---- base64, OpenSSH keys and signatures ----

bool base64_decode(std::string_view text, std::vector<std::uint8_t>& out) {
    out.clear();
    std::uint32_t acc = 0;
    int bits = 0, pad = 0;
    for (const char ch : text) {
        int v;
        if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
        else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9') v = ch - '0' + 52;
        else if (ch == '+') v = 62;
        else if (ch == '/') v = 63;
        else if (ch == '=') { ++pad; continue; }
        else if (ch == ' ' || ch == '\n' || ch == '\r' || ch == '\t') continue;
        else return false;
        if (pad) return false;   // data after padding
        acc = (acc << 6) | std::uint32_t(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(std::uint8_t(acc >> bits));
        }
    }
    return pad <= 2;
}
void ed25519_public_to_x25519(std::uint8_t out[32], const std::uint8_t pub[32]) { crypto_eddsa_to_x25519(out, pub); }
void ed25519_seed_to_x25519(std::uint8_t out[32], const std::uint8_t seed[32]) {
    const std::array<std::uint8_t, 64> h = sha512(seed, 32);
    std::memcpy(out, h.data(), 32);
}

namespace {
// SSH wire format: uint32 big-endian length, then the bytes
struct Reader {
    const std::vector<std::uint8_t>& b;
    std::size_t at = 0;
    bool u32(std::uint32_t& v) {
        if (b.size() - at < 4) return false;
        v = std::uint32_t(b[at]) << 24 | std::uint32_t(b[at + 1]) << 16 | std::uint32_t(b[at + 2]) << 8 | b[at + 3];
        at += 4;
        return true;
    }
    bool str(std::vector<std::uint8_t>& s) {
        std::uint32_t n;
        if (!u32(n) || b.size() - at < n) return false;
        s.assign(b.begin() + std::ptrdiff_t(at), b.begin() + std::ptrdiff_t(at + n));
        at += n;
        return true;
    }
};
void put_str(std::vector<std::uint8_t>& o, const void* p, std::size_t n) {
    for (int i = 3; i >= 0; --i) o.push_back(std::uint8_t(n >> (8 * i)));
    const auto* c = static_cast<const std::uint8_t*>(p);
    o.insert(o.end(), c, c + n);
}
bool is(const std::vector<std::uint8_t>& v, std::string_view s) {
    return v.size() == s.size() && (s.empty() || std::memcmp(v.data(), s.data(), s.size()) == 0);
}
// a public key blob: string "ssh-ed25519", string key (32 bytes)
bool ed25519_blob(const std::vector<std::uint8_t>& blob, std::array<std::uint8_t, 32>& key) {
    Reader r{blob};
    std::vector<std::uint8_t> type, k;
    if (!r.str(type) || !is(type, "ssh-ed25519") || !r.str(k) || k.size() != 32 || r.at != blob.size()) return false;
    std::memcpy(key.data(), k.data(), 32);
    return true;
}
bool fail(std::string* why, const char* w) {
    if (why) *why = w;
    return false;
}
}  // namespace

bool parse_ssh_ed25519(std::string_view line, std::array<std::uint8_t, 32>& key) {
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
    if (line.substr(0, 12) != "ssh-ed25519 ") return false;
    line.remove_prefix(12);
    const std::size_t end = line.find_first_of(" \t\r\n");
    std::vector<std::uint8_t> blob;
    return base64_decode(line.substr(0, end), blob) && ed25519_blob(blob, key);
}

bool verify_sshsig(std::string_view armoured, std::string_view message, std::string_view ns, const std::array<std::uint8_t, 32>& key,
                   std::string* why) {
    constexpr std::string_view kBegin = "-----BEGIN SSH SIGNATURE-----", kEnd = "-----END SSH SIGNATURE-----";
    const std::size_t b = armoured.find(kBegin), e = armoured.find(kEnd);
    if (b == std::string_view::npos || e == std::string_view::npos || e < b) return fail(why, "not an SSH signature");
    std::vector<std::uint8_t> blob;
    if (!base64_decode(armoured.substr(b + kBegin.size(), e - b - kBegin.size()), blob)) return fail(why, "the signature is not valid base64");
    if (blob.size() < 10 || std::memcmp(blob.data(), "SSHSIG", 6) != 0) return fail(why, "not an SSHSIG signature");
    Reader r{blob, 6};
    std::uint32_t version;
    std::vector<std::uint8_t> pub, sig_ns, reserved, hash_alg, sig;
    if (!r.u32(version) || version != 1 || !r.str(pub) || !r.str(sig_ns) || !r.str(reserved) || !r.str(hash_alg) || !r.str(sig))
        return fail(why, "a damaged signature");
    std::array<std::uint8_t, 32> signer{};
    if (!ed25519_blob(pub, signer)) return fail(why, "not an Ed25519 signature");
    if (signer != key) return fail(why, "signed by another key");
    if (!is(sig_ns, ns)) return fail(why, "signed for another purpose (namespace)");
    if (!is(hash_alg, "sha512")) return fail(why, "not a SHA-512 signature");
    Reader sr{sig};
    std::vector<std::uint8_t> sig_type, raw;
    if (!sr.str(sig_type) || !is(sig_type, "ssh-ed25519") || !sr.str(raw) || raw.size() != 64) return fail(why, "a damaged signature");
    // the signed data
    const std::array<std::uint8_t, 64> h = sha512(message.data(), message.size());
    std::vector<std::uint8_t> data(blob.begin(), blob.begin() + 6);   // "SSHSIG"
    put_str(data, sig_ns.data(), sig_ns.size());
    put_str(data, reserved.data(), reserved.size());
    put_str(data, hash_alg.data(), hash_alg.size());
    put_str(data, h.data(), h.size());
    if (!ed25519_verify(key.data(), data.data(), data.size(), raw.data())) return fail(why, "the signature does not match");
    return true;
}

}  // namespace b3launcher::sign
