// link_key.h -- netstack (2026-12-13: encryption): the key of one link session or one pair of game sockets,
// and the AEAD that seals their datagrams. Every sealed datagram is a clear header (its kind first, a counter in it)
// followed by its payload encrypted and authenticated with ChaCha20-Poly1305 (RFC 8439, Monocypher's: sign.h aead_seal),
// the header as associated data. It replaces the 8-byte SipHash tag of before (authenticated, not private): names, room
// chat, the lobby's frames and the race's datagrams are now private on the path too.
//
//   key   BLAKE2b-256 keyed with the X25519 secret, over a context and the handshake's public keys (derive_link_key)
//   nonce 12 bytes: the header's kind, the sender (a direction: the link's side, or a pair's from and to), zeros, then
//         the counter (8 bytes, big end first). One key serves both directions and every kind: the sender and the kind
//         in the nonce keep any two messages under one key from sharing a nonce; each counter only grows.
#ifndef B3NATIVE_LINK_KEY_H
#define B3NATIVE_LINK_KEY_H

#include "../b3launcher/sign.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace b3native::online {

struct LinkKey {
    static constexpr std::size_t kTag = 16;
    std::array<std::uint8_t, 32> k{};
    bool operator==(const LinkKey& o) const { return k == o.k; }
    // the nonce: kind (the header's first byte), the sender's two bytes, a zero, the counter
    static std::array<std::uint8_t, 12> nonce(char kind, std::uint8_t s0, std::uint8_t s1, std::uint64_t ctr) {
        std::array<std::uint8_t, 12> n{};
        n[0] = static_cast<std::uint8_t>(kind);
        n[1] = s0;
        n[2] = s1;
        for (int i = 0; i < 8; ++i) n[4 + i] = static_cast<std::uint8_t>(ctr >> (8 * (7 - i)));
        return n;
    }
    // `header` (in the clear, authenticated; its first byte the kind) then `plain` sealed
    std::string seal(const std::string& header, std::uint8_t s0, std::uint8_t s1, std::uint64_t ctr, const std::string& plain) const {
        const auto n = nonce(header.empty() ? '\0' : header[0], s0, s1, ctr);
        return header + b3launcher::sign::aead_seal(k.data(), n.data(), header.data(), header.size(), plain.data(), plain.size());
    }
    // a datagram whose first `header_len` bytes are its header: true and its payload when it opens
    bool open(const std::string& d, std::size_t header_len, std::uint8_t s0, std::uint8_t s1, std::uint64_t ctr, std::string* plain) const {
        if (d.size() < header_len + kTag || header_len == 0) return false;
        const auto n = nonce(d[0], s0, s1, ctr);
        return b3launcher::sign::aead_open(k.data(), n.data(), d.data(), header_len, d.data() + header_len, d.size() - header_len, plain);
    }
};

// BLAKE2b-256 keyed with the X25519 secret over `context` and `transcript` (the handshake's fresh and player keys)
inline LinkKey derive_link_key(const std::uint8_t shared[32], const std::string& context, const std::string& transcript) {
    LinkKey key;
    const std::string m = context + transcript;
    b3launcher::sign::blake2b_keyed(key.k.data(), key.k.size(), shared, 32, m.data(), m.size());
    return key;
}

// A 64-wide window of the counters taken (the highest and the 64 below it): each counter once, in any order
struct ReplayWindow {
    std::uint64_t hi = 0, bits = 0;
    bool fresh(std::uint64_t c) const { return c != 0 && (c > hi || (hi - c < 64 && !(bits >> (hi - c) & 1))); }   // (counters start at 1)
    void take(std::uint64_t c) {
        if (c > hi) {
            const std::uint64_t shift = c - hi;
            bits = shift >= 64 ? 0 : bits << shift;
            bits |= 1;
            hi = c;
        } else {
            bits |= std::uint64_t(1) << (hi - c);
        }
    }
};

}  // namespace b3native::online

#endif
