// sign.h -- 1.1 one-click updates: checking that an update was signed by the port's release key.
//
// The release's SHA256SUMS (the packages' SHA-256 hashes, `sha256sum` format) is signed with OpenSSH's file signatures:
//   ssh-keygen -Y sign -f <the release key> -n burnout3-native-update SHA256SUMS      -> SHA256SUMS.sig
// (docs/release/RELEASING.md). The launcher holds the key's public half (update_key.h) and accepts an update only when
// SHA256SUMS.sig is a valid Ed25519 signature by that key over SHA256SUMS, in that namespace, and the downloaded
// package's SHA-256 is the one SHA256SUMS lists for it.
//
// Verification only (public data, nothing secret, so no constant-time care is needed), written from the definitions:
// SHA-512 (FIPS 180-4; its constants computed from the primes, tools-free), Ed25519 (RFC 8032 §5.1: the curve
// -x^2 + y^2 = 1 + d x^2 y^2 over 2^255 - 19, point decoding §5.1.3, the check [S]B = R + [k]A), and the SSHSIG format
// (OpenSSH's PROTOCOL.sshsig: the armoured blob, the signed data "SSHSIG" || namespace || reserved || hash || H(msg)).
// tests/test_launcher_sign.cpp checks it against signatures made by ssh-keygen and by Python's cryptography package.
#ifndef B3LAUNCHER_SIGN_H
#define B3LAUNCHER_SIGN_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace b3launcher::sign {

std::array<std::uint8_t, 64> sha512(const void* data, std::size_t len);
// netstack (2026-12-13): `n` bytes at `p` set to zero in a way the compiler keeps (a secret's copy, after its last use)
void wipe(void* p, std::size_t n);
// netstack (2026-12-13): ChaCha20-Poly1305 as RFC 8439 2.8 has it (a 32-byte key, a 12-byte nonce: never two messages
// under one key with one nonce), through Monocypher's IETF stream (one message per context). aead_seal: the ciphertext
// followed by its 16-byte tag; aead_open: false (and nothing in *plain) when the tag does not match the key, nonce, the
// associated data `ad` and the ciphertext
std::string aead_seal(const std::uint8_t key[32], const std::uint8_t nonce[12], const void* ad, std::size_t ad_len, const void* plain, std::size_t len);
bool aead_open(const std::uint8_t key[32], const std::uint8_t nonce[12], const void* ad, std::size_t ad_len, const void* sealed, std::size_t len,
               std::string* plain);
// Argon2id (RFC 9106; Monocypher's, one lane): `out_len` bytes of the password and salt (8 bytes or more) over `kib` KiB
// and `passes` passes; false when the work area (kib KiB) could not be had (the online short code: online_code.h)
bool argon2id(std::uint8_t* out, std::uint32_t out_len, std::uint32_t kib, std::uint32_t passes, const void* pass, std::uint32_t pass_len,
              const void* salt, std::uint32_t salt_len);
// keyed BLAKE2b (RFC 7693): out_len 1..64, key_len 0..64 (the link's key derivation)
void blake2b_keyed(std::uint8_t* out, std::size_t out_len, const void* key, std::size_t key_len, const void* msg, std::size_t len);

// Ed25519 (RFC 8032, pure): true when `sig` (R || S, 64 bytes) is `pub`'s signature of the message
bool ed25519_verify(const std::uint8_t pub[32], const void* msg, std::size_t len, const std::uint8_t sig[64]);

// online M7 (the player key, the link's handshake): Ed25519 keys and signatures, and X25519 (RFC 7748). These handle
// secrets: Monocypher's (netstack), constant-time.
// The public key of a 32-byte secret seed (RFC 8032 5.1.5)
void ed25519_public(const std::uint8_t seed[32], std::uint8_t pub[32]);
// The seed's signature of the message (RFC 8032 5.1.6, pure Ed25519)
void ed25519_sign(const std::uint8_t seed[32], const void* msg, std::size_t len, std::uint8_t sig[64]);
// X25519: scalar * u (the scalar clamped, u's top bit ignored); false when the result is all zero (a low-order u)
bool x25519(std::uint8_t out[32], const std::uint8_t scalar[32], const std::uint8_t u[32]);
// X25519's public key of a secret scalar (scalar * 9)
void x25519_public(std::uint8_t out[32], const std::uint8_t scalar[32]);
// An Ed25519 key as X25519's: the public point's u (Monocypher's crypto_eddsa_to_x25519) and the seed's scalar (the
// first half of SHA-512(seed), RFC 8032 5.1.5; X25519 clamps it) -- scalar * 9 is that u (sealing to a player key)
void ed25519_public_to_x25519(std::uint8_t out[32], const std::uint8_t pub[32]);
void ed25519_seed_to_x25519(std::uint8_t out[32], const std::uint8_t seed[32]);

// Base64 (RFC 4648, '=' padding, whitespace ignored); false on any other character
bool base64_decode(std::string_view text, std::vector<std::uint8_t>& out);

// An OpenSSH public key line ("ssh-ed25519 AAAA... comment") -> its 32 key bytes; false if it is not an Ed25519 key
bool parse_ssh_ed25519(std::string_view line, std::array<std::uint8_t, 32>& key);

// An armoured SSH signature ("-----BEGIN SSH SIGNATURE-----" ... ) of `message`: valid, by `key`, in `ns`?
// `why` says what failed.
bool verify_sshsig(std::string_view armoured, std::string_view message, std::string_view ns, const std::array<std::uint8_t, 32>& key,
                   std::string* why = nullptr);

}  // namespace b3launcher::sign

#endif
