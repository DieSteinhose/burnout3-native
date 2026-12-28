// 1.1 one-click updates: the update signature check (src/b3launcher/sign.h). The vectors were made for this test with
// ssh-keygen (a throwaway key made for the test, trusted nowhere) and Python's cryptography package; the SHA-512 values
// are hashlib's.
#include "test.h"
#include "../src/b3launcher/sign.h"

#include <cstring>
#include <string>
#include <vector>

using namespace b3launcher::sign;

namespace {
std::vector<std::uint8_t> hex(const char* s) {
    std::vector<std::uint8_t> v;
    if (!std::strcmp(s, "-")) return v;
    for (std::size_t i = 0; s[i] && s[i + 1]; i += 2) v.push_back(std::uint8_t(std::stoi(std::string(s + i, 2), nullptr, 16)));
    return v;
}
std::string hexs(const std::uint8_t* p, std::size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (std::size_t i = 0; i < n; ++i) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
    return s;
}

const char* kTestPub = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIF/c6bu8ws5eR6hV9RQVkVJJ5CpjerHcwJCputW0FkNI b3 test key (not trusted)";
const char* kTestMsg = "abc123  burnout3-native-1.1.0-win64.zip\n";
const char* kTestSig =
    "-----BEGIN SSH SIGNATURE-----\n"
    "U1NIU0lHAAAAAQAAADMAAAALc3NoLWVkMjU1MTkAAAAgX9zpu7zCzl5HqFX1FBWRUknkKm\n"
    "N6sdzAkKm61bQWQ0gAAAAWYnVybm91dDMtbmF0aXZlLXVwZGF0ZQAAAAAAAAAGc2hhNTEy\n"
    "AAAAUwAAAAtzc2gtZWQyNTUxOQAAAEBwZozNEVcjsvCfReEk9RYbmtGCE5Z+JYxsn4wplP\n"
    "hhoW8sJabIQqRjYp3IoMDoJo34AWFFupI4BP/OGIPTRQ0K\n"
    "-----END SSH SIGNATURE-----\n";
struct Vec { const char* pub; const char* msg; const char* sig; };
const Vec kVecs[] = {
    {"4fb10d54afbc35e9ca94da9ef2a99710a849d03bd20a9ce337d3e684b27fe762", "-",
     "c0b5073f604706d9f9563289a67fb0bbf18d772143792083aadb9537ebd94c8e31b6559756149055d23761b8134b9f52ee52c877a519ec1b5da9e076d798b807"},
    {"06fdb84514edce7072f16d5e2fe91a5d6cc64fa7a847c67cd11703717172a15c", "61",
     "779752a1a8cecf694e5d19d2f5760956e6e4eb461232866165b2f0619a4bf03d2fcbec9eba1c88a6b6624b9ed84f0b00661814519c5d3da1c33f0422bd30d001"},
    {"125f724875e4561f12950d9ed5cbaf66f1e371aa5d64c8a6c48f6236a7313aa8", "6275726e6f757420332074616b65646f776e",
     "9deb2b793a41aed87219bb5bc266c3c379a9b094db9de7c17097e2b05b888d90dcb9759bef6b50a04d8cec6dadcf0f09150fc4780858a342b4dce6f713488d06"},
};
}  // namespace

TEST(sha512_matches_hashlib) {
    CHECK(hexs(sha512("", 0).data(), 64) ==
          "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e");
    CHECK(hexs(sha512("abc", 3).data(), 64) ==
          "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    const std::string x(200, 'x');   // more than one block
    CHECK(hexs(sha512(x.data(), x.size()).data(), 64) ==
          "ef978e23dc520404ae16fd17bde9ee5945610d671551d6863a5ffbc99433fc726726e51f989b886191be9325b8f8b03b1a63fe3e5eff23d126c2f41f07d2bf87");
}

TEST(ed25519_vectors) {
    for (const Vec& v : kVecs) {
        const auto pub = hex(v.pub), msg = hex(v.msg), sig = hex(v.sig);
        CHECK(ed25519_verify(pub.data(), msg.data(), msg.size(), sig.data()));
        // a changed message, signature or key fails
        std::vector<std::uint8_t> m2 = msg;
        m2.push_back(0);
        CHECK(!ed25519_verify(pub.data(), m2.data(), m2.size(), sig.data()));
        for (int at : {0, 31, 32, 63}) {
            std::vector<std::uint8_t> s2 = sig;
            s2[std::size_t(at)] ^= 1;
            CHECK(!ed25519_verify(pub.data(), msg.data(), msg.size(), s2.data()));
        }
        std::vector<std::uint8_t> p2 = pub;
        p2[5] ^= 0x10;
        CHECK(!ed25519_verify(p2.data(), msg.data(), msg.size(), sig.data()));
    }
    // S >= L is refused (S + L would otherwise verify too)
    const auto pub = hex(kVecs[0].pub), sig = hex(kVecs[0].sig);
    std::vector<std::uint8_t> big = sig;
    for (int i = 32; i < 64; ++i) big[std::size_t(i)] = 0xff;
    CHECK(!ed25519_verify(pub.data(), nullptr, 0, big.data()));
}

TEST(ssh_signatures) {
    std::array<std::uint8_t, 32> key{};
    CHECK(parse_ssh_ed25519(kTestPub, key));
    CHECK(!parse_ssh_ed25519("ssh-rsa AAAAB3NzaC1yc2E= x", key));
    CHECK(parse_ssh_ed25519(kTestPub, key));
    std::string why;
    CHECK(verify_sshsig(kTestSig, kTestMsg, "burnout3-native-update", key, &why));
    // another file, another namespace, another key, a damaged signature: refused, with the reason
    CHECK(!verify_sshsig(kTestSig, std::string(kTestMsg) + " ", "burnout3-native-update", key, &why) && why == "the signature does not match");
    CHECK(!verify_sshsig(kTestSig, kTestMsg, "file", key, &why) && why == "signed for another purpose (namespace)");
    std::array<std::uint8_t, 32> other = key;
    other[0] ^= 1;
    CHECK(!verify_sshsig(kTestSig, kTestMsg, "burnout3-native-update", other, &why) && why == "signed by another key");
    std::string damaged = kTestSig;
    damaged[60] = damaged[60] == 'A' ? 'B' : 'A';
    CHECK(!verify_sshsig(damaged, kTestMsg, "burnout3-native-update", key, &why));
    CHECK(!verify_sshsig("hello", kTestMsg, "burnout3-native-update", key, &why) && why == "not an SSH signature");
}

TEST(base64) {
    std::vector<std::uint8_t> v;
    CHECK(base64_decode("TWFu", v) && v.size() == 3 && v[0] == 'M' && v[2] == 'n');
    CHECK(base64_decode("TWE=", v) && v.size() == 2);
    CHECK(base64_decode("TQ==\n", v) && v.size() == 1);
    CHECK(!base64_decode("TW$u", v));
}

// online M7: Ed25519 keys and signatures (RFC 8032 7.1, tests 1-3), X25519 (RFC 7748 5.2 and 6.1)
namespace {
std::vector<std::uint8_t> unhex(const char* h) {
    std::vector<std::uint8_t> v;
    for (std::size_t i = 0; h[i] && h[i + 1]; i += 2) v.push_back(static_cast<std::uint8_t>(std::stoul(std::string(h + i, 2), nullptr, 16)));
    return v;
}
}  // namespace
TEST(ed25519_sign_rfc8032) {
    struct V { const char *seed, *pub, *msg, *sig; };
    const V vs[] = {
        {"9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
         "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
        {"4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb", "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
         "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
        {"c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7", "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82",
         "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"},
    };
    for (const V& v : vs) {
        const auto seed = unhex(v.seed), pub = unhex(v.pub), msg = unhex(v.msg), sig = unhex(v.sig);
        std::uint8_t p[32], sg[64];
        ed25519_public(seed.data(), p);
        CHECK(std::memcmp(p, pub.data(), 32) == 0);
        ed25519_sign(seed.data(), msg.data(), msg.size(), sg);
        CHECK(std::memcmp(sg, sig.data(), 64) == 0);
        CHECK(ed25519_verify(p, msg.data(), msg.size(), sg));
        sg[5] ^= 1;
        CHECK(!ed25519_verify(p, msg.data(), msg.size(), sg));
    }
    // a key of our own, a longer message
    std::uint8_t seed[32], p[32], sg[64];
    for (int i = 0; i < 32; ++i) seed[i] = static_cast<std::uint8_t>(i * 7 + 3);
    ed25519_public(seed, p);
    const std::string m(1000, 'x');
    ed25519_sign(seed, m.data(), m.size(), sg);
    CHECK(ed25519_verify(p, m.data(), m.size(), sg) && !ed25519_verify(p, m.data(), m.size() - 1, sg));
}
TEST(x25519_rfc7748) {
    const auto k = unhex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4");
    const auto u = unhex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c");
    const auto want = unhex("c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552");
    std::uint8_t out[32];
    CHECK(x25519(out, k.data(), u.data()) && std::memcmp(out, want.data(), 32) == 0);
    const auto a = unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
    const auto b = unhex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb");
    const auto apub = unhex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a");
    const auto bpub = unhex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f");
    const auto shared = unhex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
    std::uint8_t pa[32], pb[32], sa[32], sb[32];
    x25519_public(pa, a.data());
    x25519_public(pb, b.data());
    CHECK(std::memcmp(pa, apub.data(), 32) == 0 && std::memcmp(pb, bpub.data(), 32) == 0);
    CHECK(x25519(sa, a.data(), pb) && x25519(sb, b.data(), pa) && std::memcmp(sa, shared.data(), 32) == 0 && std::memcmp(sb, sa, 32) == 0);
    const std::uint8_t zero[32] = {};
    CHECK(!x25519(out, a.data(), zero));   // a low-order point: refused
}

// netstack (2026-12-13): RFC 7748 5.2's iterated X25519 (after 1 and 1000 rounds), and u's top bit ignored (5: "mask
// the most significant bit")
TEST(x25519_rfc7748_iterated) {
    std::uint8_t k[32] = {9}, u[32] = {9}, r[32];
    for (int i = 1; i <= 1000; ++i) {
        x25519(r, k, u);
        std::memcpy(u, k, 32);
        std::memcpy(k, r, 32);
        if (i == 1) CHECK(hexs(k, 32) == "422c8e7a6227d7bca1350b3e2bb7279f7897b87bb6854b783c60e80311ae3079");
    }
    CHECK(hexs(k, 32) == "684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51");
    const auto sk = unhex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4");
    auto uu = unhex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c");
    std::uint8_t a1[32], a2[32];
    CHECK(x25519(a1, sk.data(), uu.data()));
    uu[31] |= 0x80;
    CHECK(x25519(a2, sk.data(), uu.data()) && std::memcmp(a1, a2, 32) == 0);
}
// netstack: the eight points of small order (orders 1, 2, 4, 4 and 8 x 4, as libsodium lists them; checked with integer
// Edwards arithmetic) as a public key: the cofactorless check would take (R = neutral, S = 0) on any message for them --
// refused; and as R with a real key
TEST(ed25519_small_order_refused) {
    const char* small[] = {"0100000000000000000000000000000000000000000000000000000000000000", "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
                           "0000000000000000000000000000000000000000000000000000000000000000", "0000000000000000000000000000000000000000000000000000000000000080",
                           "26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc05", "26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc85",
                           "c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac037a", "c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac03fa"};
    const std::string m = "any message at all";
    std::uint8_t forged[64] = {1};   // R = the neutral element, S = 0
    for (const char* h : small) {
        const auto pub = unhex(h);
        CHECK(!ed25519_verify(pub.data(), m.data(), m.size(), forged));
    }
    // a real key: a valid signature with R replaced by a small-order point is refused (and it was not valid anyway)
    std::uint8_t seed[32], p[32], sg[64];
    for (int i = 0; i < 32; ++i) seed[i] = static_cast<std::uint8_t>(200 - i);
    ed25519_public(seed, p);
    ed25519_sign(seed, m.data(), m.size(), sg);
    CHECK(ed25519_verify(p, m.data(), m.size(), sg));
    for (const char* h : small) {
        std::uint8_t s2[64];
        std::memcpy(s2, sg, 64);
        const auto r = unhex(h);
        std::memcpy(s2, r.data(), 32);
        CHECK(!ed25519_verify(p, m.data(), m.size(), s2));
    }
}
// netstack: S must be below L (RFC 8032 5.1.7: the signature's S + L is the same point, so a check without it is
// malleable); a non-canonical y (>= p) refused for the key and for R
TEST(ed25519_canonical_only) {
    std::uint8_t seed[32], p[32], sg[64];
    for (int i = 0; i < 32; ++i) seed[i] = static_cast<std::uint8_t>(i * 13 + 1);
    ed25519_public(seed, p);
    const std::string m = "canonical";
    ed25519_sign(seed, m.data(), m.size(), sg);
    CHECK(ed25519_verify(p, m.data(), m.size(), sg));
    // S + L (L < 2^253, S < L: the sum fits 32 bytes)
    static const std::uint8_t kL[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
                                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10};
    std::uint8_t s2[64];
    std::memcpy(s2, sg, 64);
    unsigned carry = 0;
    for (int i = 0; i < 32; ++i) {
        const unsigned v = s2[32 + i] + kL[i] + carry;
        s2[32 + i] = static_cast<std::uint8_t>(v);
        carry = v >> 8;
    }
    CHECK(carry == 0 && !ed25519_verify(p, m.data(), m.size(), s2));
    // y = p (a second encoding of y = 0) and y = p + 1 (of y = 1): not taken as a key
    std::uint8_t yp[32];
    std::memset(yp, 0xff, 32);
    yp[0] = 0xed;
    yp[31] = 0x7f;
    CHECK(!ed25519_verify(yp, m.data(), m.size(), sg));
    yp[0] = 0xee;
    CHECK(!ed25519_verify(yp, m.data(), m.size(), sg));
}
// netstack (2026-12-13): RFC 8439 2.8.2's AEAD vector (its ciphertext and tag; Python's cryptography package gives the
// same), the round trip, and a changed byte of the ciphertext, the tag, the associated data or the nonce refused;
// keyed BLAKE2b (RFC 7693) against Python's hashlib
TEST(chacha20_poly1305_rfc8439) {
    std::uint8_t key[32], nonce[12];
    for (int i = 0; i < 32; ++i) key[i] = static_cast<std::uint8_t>(0x80 + i);
    const auto nn = unhex("070000004041424344454647");
    std::memcpy(nonce, nn.data(), 12);
    const auto aad = unhex("50515253c0c1c2c3c4c5c6c7");
    const std::string pt = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.";
    const std::string sealed = aead_seal(key, nonce, aad.data(), aad.size(), pt.data(), pt.size());
    CHECK(sealed.size() == pt.size() + 16);
    CHECK(hexs(reinterpret_cast<const std::uint8_t*>(sealed.data()), pt.size()) ==
          "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b3692"
          "ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4def08e4b7a9de576d26586cec64b6116");
    CHECK(hexs(reinterpret_cast<const std::uint8_t*>(sealed.data()) + pt.size(), 16) == "1ae10b594f09e26a7e902ecbd0600691");
    std::string back;
    CHECK(aead_open(key, nonce, aad.data(), aad.size(), sealed.data(), sealed.size(), &back) && back == pt);
    for (std::size_t at : {std::size_t(0), pt.size() - 1, pt.size(), sealed.size() - 1}) {
        std::string bad = sealed;
        bad[at] ^= 1;
        std::string out = "untouched";
        CHECK(!aead_open(key, nonce, aad.data(), aad.size(), bad.data(), bad.size(), &out) && out == "untouched");
    }
    auto bad_ad = aad;
    bad_ad[0] ^= 1;
    CHECK(!aead_open(key, nonce, bad_ad.data(), bad_ad.size(), sealed.data(), sealed.size(), &back));
    nonce[11] ^= 1;
    CHECK(!aead_open(key, nonce, aad.data(), aad.size(), sealed.data(), sealed.size(), &back));
    CHECK(!aead_open(key, nonce, nullptr, 0, sealed.data(), 15, &back));   // (shorter than a tag)
    std::uint8_t h[64], k64[64];
    for (int i = 0; i < 64; ++i) k64[i] = static_cast<std::uint8_t>(i);
    blake2b_keyed(h, 64, k64, 64, "abc", 3);
    CHECK(hexs(h, 16) == "06bbc3dedf13a31139498655251b7588");
}
TEST(wipe_clears) {
    std::uint8_t b[40];
    std::memset(b, 0xa5, sizeof b);
    wipe(b + 4, 32);
    bool ok = b[0] == 0xa5 && b[3] == 0xa5 && b[36] == 0xa5 && b[39] == 0xa5;
    for (int i = 4; i < 36; ++i) ok = ok && b[i] == 0;
    CHECK(ok);
}

TEST_MAIN("test_launcher_sign: the one-click update's signature check (src/b3launcher/sign.h)")
