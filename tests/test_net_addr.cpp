// IPv6 step (a): the one address type (src/native/net_addr.h): both families, classes, text, parsing, the candidate rules
#include "net_addr.h"
#include "test.h"

#include <set>
#include <unordered_set>

using namespace b3native::online;

namespace {
Addr P(const std::string& t, std::uint16_t def = 0) {
    Addr a;
    if (!parse_addr(t, def, &a)) a.port = 0xFFFF, a.b.fill(0xEE);   // (a marker no test expects)
    return a;
}
bool ok(const std::string& t) { return parse_addr(t, 0, nullptr); }
// the DHT's IPv4 rule as it was before net_addr.h (dht.cpp, 2026-12-13): the classes must give the same answers
bool old_public_unicast(std::uint32_t ip, bool allow_private) {
    const unsigned a = ip >> 24, b = ip >> 16 & 255, c = ip >> 8 & 255;
    if (allow_private && a != 0 && a < 224) return true;
    if (a == 0 || a == 10 || a == 127 || a >= 224) return false;
    if (a == 100 && (b & 0xC0) == 64) return false;
    if (a == 169 && b == 254) return false;
    if (a == 172 && (b & 0xF0) == 16) return false;
    if (a == 192 && b == 168) return false;
    if (a == 192 && b == 0 && (c == 0 || c == 2)) return false;
    if (a == 198 && (b & 0xFE) == 18) return false;
    if (a == 198 && b == 51 && c == 100) return false;
    if (a == 203 && b == 0 && c == 113) return false;
    return true;
}
}  // namespace

TEST(v4_is_mapped_and_round_trips) {
    const Addr a = Addr::v4(0x01020304u, 3658);
    CHECK(a.is_v4() && a.ip4() == 0x01020304u && a.port == 3658);
    CHECK(a.b[10] == 0xFF && a.b[11] == 0xFF && a.b[12] == 1 && a.b[15] == 4);
    CHECK(addr_text(a) == "1.2.3.4:3658" && addr_text(Addr::v4(0x01020304u, 0)) == "1.2.3.4");
    CHECK(P("1.2.3.4:3658") == a && P("1.2.3.4", 3658) == a);
    CHECK(P("::ffff:1.2.3.4", 3658) == a && P("[::ffff:102:304]:3658") == a);   // (the mapped forms read as IPv4)
    CHECK(Addr::v4(0, 0).is_v4() && Addr::v4(0, 0).unspecified() && Addr().unspecified() && !Addr().is_v4());
    CHECK(Addr::v4(0x7F000001u, 1).ip4() == 0x7F000001u && Addr().ip4() == 0);
}

TEST(v6_text_is_rfc5952) {
    CHECK(addr_text(P("2001:db8:0:0:0:0:0:1")) == "2001:db8::1");
    CHECK(addr_text(P("2001:0DB8:0000:0000:0001:0000:0000:0001")) == "2001:db8::1:0:0:1");   // (the first of two equal runs)
    CHECK(addr_text(P("2001:db8:0:1:1:1:1:1")) == "2001:db8:0:1:1:1:1:1");                 // (one zero group: not ::)
    CHECK(addr_text(P("2001:db8:0:0:1:0:0:0")) == "2001:db8:0:0:1::");                    // (the longer run)
    CHECK(addr_text(P("::")) == "::" && addr_text(P("::1")) == "::1" && addr_text(P("fe80::")) == "fe80::");
    CHECK(addr_text(P("1:0:0:0:0:0:0:0")) == "1::" && addr_text(P("0:0:0:0:0:0:0:1")) == "::1");
    CHECK(addr_text(P("[2a02:752::5]:6881")) == "[2a02:752::5]:6881");
    CHECK(P("[2a02:752::5]:6881").port == 6881 && P("[2a02:752::5]", 9).port == 9 && P("2a02:752::5", 9).port == 9);
    // every text it writes reads back to the same address
    const char* const samples[] = {"::", "::1", "1::", "1::1", "1:2:3:4:5:6:7:8", "fc00::abcd", "ff02::1", "2001:db8:1::ab9:c0a8:102",
                                   "0:1:0:1:0:1:0:1", "1:0:0:2:0:0:0:3"};
    for (const char* s : samples) {
        const Addr a = P(s, 7);
        CHECK(P(addr_text(a)) == a);
    }
}

TEST(parse_refuses_junk) {
    CHECK(!ok("") && !ok(":") && !ok(":::") && !ok("1::2::3") && !ok("1:2:3:4:5:6:7:8:9") && !ok("1:2:3:4:5:6:7"));
    CHECK(!ok("12345::") && !ok("g::") && !ok("1:2:3:4:5:6:7:") && !ok(":1:2:3:4:5:6:7") && !ok("1::2:"));
    CHECK(!ok("[::1") && !ok("[::1]x") && !ok("[::1]:") && !ok("[::1]:0") && !ok("[::1]:65536") && !ok("[1.2.3.4]:5"));
    CHECK(!ok("1.2.3") && !ok("1.2.3.4.5") && !ok("256.1.1.1") && !ok("1.2.3.4:") && !ok("1.2.3.4:0") && !ok("1.2.3.4:12ab"));
    CHECK(!ok("1.2.3.4:65536") && !ok(" 1.2.3.4") && !ok("1.2.3.4 ") && !ok("01234.1.1.1") && !ok("1.2.3.4:+5"));
    CHECK(!ok("::1.2.3") && !ok("1.2.3.4::") && !ok("::1.2.3.4:5") && !ok("1:2:3:4:5:6:7:1.2.3.4"));
    CHECK(ok("1:2:3:4:5:6:1.2.3.4") && ok("::1.2.3.4") && ok("[::]:1") && ok("1.2.3.4:65535") && ok("0.0.0.0"));
}

TEST(kinds) {
    struct K { const char* t; AddrKind k; } const cases[] = {
        {"0.0.0.0", AddrKind::kUnspecified}, {"::", AddrKind::kUnspecified}, {"127.0.0.1", AddrKind::kLoopback},
        {"::1", AddrKind::kLoopback}, {"10.1.2.3", AddrKind::kPrivate}, {"172.16.0.1", AddrKind::kPrivate},
        {"172.32.0.1", AddrKind::kPublic}, {"192.168.1.1", AddrKind::kPrivate}, {"100.64.0.1", AddrKind::kShared},
        {"100.128.0.1", AddrKind::kPublic}, {"169.254.1.1", AddrKind::kLinkLocal}, {"fe80::1", AddrKind::kLinkLocal},
        {"febf::1", AddrKind::kLinkLocal}, {"fec0::1", AddrKind::kReserved}, {"fc00::1", AddrKind::kUla},
        {"fd12:3456::1", AddrKind::kUla}, {"2001:0:4136:e378::1", AddrKind::kTeredo}, {"2001:1::1", AddrKind::kPublic},
        {"2002:c000:204::1", AddrKind::k6to4}, {"2001:db8::1", AddrKind::kDoc}, {"192.0.2.1", AddrKind::kDoc},
        {"198.51.100.1", AddrKind::kDoc}, {"203.0.113.1", AddrKind::kDoc}, {"198.19.0.1", AddrKind::kDoc},
        {"224.0.0.1", AddrKind::kMulticast}, {"ff02::1", AddrKind::kMulticast}, {"240.0.0.1", AddrKind::kReserved},
        {"255.255.255.255", AddrKind::kReserved}, {"192.0.0.8", AddrKind::kReserved}, {"::2", AddrKind::kReserved},
        {"4000::1", AddrKind::kReserved}, {"2a02:752::5", AddrKind::kPublic}, {"3fff:ffff::1", AddrKind::kPublic},
        {"8.8.8.8", AddrKind::kPublic},
    };
    for (const K& c : cases) {
        Addr a;
        CHECK(parse_addr(c.t, 0, &a));
        if (addr_kind(a) != c.k) std::fprintf(stderr, "  kind of %s: %d, not %d\n", c.t, int(addr_kind(a)), int(c.k));
        CHECK(addr_kind(a) == c.k);
    }
}

TEST(v4_rule_is_the_dhts_as_before) {
    // every /16, and in each a spread of third and fourth octets (the rules look at the first three), both modes
    std::size_t n = 0;
    bool same = true;
    for (std::uint32_t hi = 0; hi < 65536; ++hi)
        for (std::uint32_t c : {0u, 1u, 2u, 99u, 100u, 101u, 112u, 113u, 114u, 255u})
            for (std::uint32_t d : {0u, 1u, 255u}) {
                const std::uint32_t ip = hi << 16 | c << 8 | d;
                for (bool priv : {false, true}) {
                    same = same && v4_public_unicast(ip, priv) == old_public_unicast(ip, priv) &&
                           public_unicast(Addr::v4(ip, 1), priv) == old_public_unicast(ip, priv);
                    ++n;
                }
            }
    CHECK(same && n == 65536u * 10 * 3 * 2);
}

TEST(v6_public_and_checks_mode) {
    CHECK(public_unicast(P("2a02:752::5")) && !public_unicast(P("2001:0:4136::1")) && !public_unicast(P("2002::1")));
    CHECK(!public_unicast(P("fd00::1")) && !public_unicast(P("::1")) && !public_unicast(P("fe80::1")));
    CHECK(public_unicast(P("::1"), true) && public_unicast(P("fd00::1"), true) && !public_unicast(P("fe80::1"), true));
    CHECK(!public_unicast(P("::"), true) && !public_unicast(P("ff02::1"), true));
}

TEST(candidates_reach) {
    CHECK(candidate_reach(P("2a02:752::5")) == Reach::kAnyone && candidate_reach(P("8.8.8.8")) == Reach::kAnyone);
    CHECK(candidate_reach(P("192.168.1.5")) == Reach::kSameRouter && candidate_reach(P("10.0.0.2")) == Reach::kSameRouter);
    CHECK(candidate_reach(P("100.64.3.4")) == Reach::kSameRouter && candidate_reach(P("fd12::5")) == Reach::kSameRouter);
    for (const char* t : {"fe80::1", "169.254.3.3", "2001:0:4136::1", "2002:c000:204::1", "::1", "127.0.0.1", "2001:db8::1", "ff02::1",
                          "0.0.0.0", "::", "240.1.1.1"})
        CHECK(candidate_reach(P(t)) == Reach::kNobody);
}

TEST(temporary_address_first) {
    const Addr stable = P("2a02:752:1:2:211:22ff:fe33:4455"), temp1 = P("2a02:752:1:2:9c1:7e2a:51d3:1b0c"),
               temp2 = P("2a02:752:1:2:aa:bb:cc:dd"), teredo = P("2001:0:4136:e378:8000:63bf:3fff:fdd2"), ula = P("fd00::7"),
               ll = P("fe80::1");
    Addr out;
    CHECK(!pick_v6_candidate({}, &out));
    CHECK(!pick_v6_candidate({{teredo, false, false}, {ula, false, false}, {ll, false, false}}, &out));   // (none to offer)
    CHECK(pick_v6_candidate({{stable, false, false}}, &out) && out == stable);
    CHECK(pick_v6_candidate({{stable, false, false}, {temp1, true, false}}, &out) && out == temp1);
    CHECK(pick_v6_candidate({{temp1, true, true}, {stable, false, false}, {temp2, true, false}}, &out) && out == temp2);   // (deprecated skipped)
    CHECK(pick_v6_candidate({{temp1, true, true}, {stable, false, false}}, &out) && out == stable);
    CHECK(pick_v6_candidate({{temp2, true, false}, {temp1, true, false}}, &out) && out == temp2);   // (the first listed)
    CHECK(!pick_v6_candidate({{Addr::v4(0x08080808u, 1), true, false}}, &out));                    // (IPv4 isn't one)
}

TEST(short_text_for_logs) {
    CHECK(addr_short(P("81.2.69.160:3658")) == "81.2.x.x:3658" && addr_short(P("81.2.69.160")) == "81.2.x.x");
    CHECK(addr_short(P("[2a02:752:1:2:9c1:7e2a:51d3:1b0c]:3658")) == "[2a02:752:\xE2\x80\xA6]:3658");
    CHECK(addr_short(P("2a02:752::5")) == "2a02:752:\xE2\x80\xA6");
}

TEST(order_hash_and_containers) {
    const Addr a = P("1.2.3.4:5"), b = P("1.2.3.4:6"), c = P("[::1]:5"), a2 = P("::ffff:1.2.3.4", 5);
    CHECK(a == a2 && a != b && a.same_host(b) && !a.same_host(c));
    CHECK((a < b) && !(b < a) && ((c < a) != (a < c)));
    std::set<Addr> s{a, b, c, a2};
    std::unordered_set<Addr> u{a, b, c, a2};
    CHECK(s.size() == 3 && u.size() == 3 && u.count(P("1.2.3.4:5")) == 1);
    CHECK(std::hash<Addr>{}(a) == std::hash<Addr>{}(a2) && std::hash<Addr>{}(a) != std::hash<Addr>{}(b));
}

// IPv6 step (c): the link's maps keyed by Addr in place of `ip << 16 | port` -- for IPv4 the same order (the host's table
// goes out in the order of its peers map), and with_port
TEST(v4_order_is_the_old_keys_order) {
    std::uint64_t x = 0x9E3779B97F4A7C15ull;
    auto next = [&] { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return x; };
    bool same = true;
    for (int i = 0; i < 200000; ++i) {
        const std::uint64_t r1 = next(), r2 = next();
        // (near ones too: the same address with another port, neighbouring addresses)
        const std::uint32_t ip1 = static_cast<std::uint32_t>(r1), ip2 = i % 3 == 0 ? ip1 : i % 3 == 1 ? ip1 + 1 : static_cast<std::uint32_t>(r2);
        const std::uint16_t p1 = static_cast<std::uint16_t>(r1 >> 32), p2 = static_cast<std::uint16_t>(r2 >> 32);
        const std::uint64_t k1 = static_cast<std::uint64_t>(ip1) << 16 | p1, k2 = static_cast<std::uint64_t>(ip2) << 16 | p2;
        same = same && ((Addr::v4(ip1, p1) < Addr::v4(ip2, p2)) == (k1 < k2)) && ((Addr::v4(ip1, p1) == Addr::v4(ip2, p2)) == (k1 == k2));
    }
    CHECK(same);
    const Addr a = P("[2a02:752::5]:6881");
    CHECK(with_port(a, 0).port == 0 && with_port(a, 9).same_host(a) && with_port(Addr::v4(0x01020304u, 5), 7) == Addr::v4(0x01020304u, 7));
}

TEST_MAIN("one address type for IPv4 and IPv6 (src/native/net_addr.h)")
