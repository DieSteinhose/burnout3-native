// online (src/native/stun): the Binding request and its answer, and a query against fake STUN servers on 127.0.0.1
// only (no network): the answer read, a wrong transaction id and junk ignored, a silent server passed over
#include "stun.h"
#include "online_link.h"
#include "test.h"

#include <atomic>
#include <cstring>
#include <thread>

using namespace b3native;

namespace {
std::string answer(const std::string& req, std::uint32_t ip, std::uint16_t port, bool xored, bool bad_id) {
    std::string d;
    d += '\x01'; d += '\x01'; d += '\x00'; d += '\x0C';
    d += req.substr(4, 4);
    std::string id = req.substr(8, 12);
    if (bad_id) id[0] ^= 1;
    d += id;
    d += xored ? std::string("\x00\x20", 2) : std::string("\x00\x01", 2);
    d += '\x00'; d += '\x08'; d += '\x00'; d += '\x01';
    const std::uint16_t p = xored ? static_cast<std::uint16_t>(port ^ 0x2112) : port;
    const std::uint32_t a = xored ? ip ^ 0x2112A442u : ip;
    d += static_cast<char>(p >> 8); d += static_cast<char>(p & 255);
    for (int i = 3; i >= 0; --i) d += static_cast<char>(a >> (8 * i));
    return d;
}
}  // namespace

TEST(request_and_answer) {
    std::uint8_t id[12];
    for (int i = 0; i < 12; ++i) id[i] = static_cast<std::uint8_t>(i * 7);
    const std::string req = stun::binding_request(id);
    CHECK(req.size() == 20 && req[0] == 0 && req[1] == 1 && req[2] == 0 && req[3] == 0 && static_cast<unsigned char>(req[4]) == 0x21);
    std::uint32_t ip = 0; std::uint16_t port = 0;
    CHECK(stun::parse_binding_response(answer(req, 0x5DB8D822u, 47100, true, false), id, &ip, &port) && ip == 0x5DB8D822u && port == 47100);
    CHECK(stun::parse_binding_response(answer(req, 0x01020304u, 5000, false, false), id, &ip, &port) && ip == 0x01020304u && port == 5000);
    CHECK(!stun::parse_binding_response(answer(req, 0x5DB8D822u, 47100, true, true), id, &ip, &port));   // another transaction
    std::string cut = answer(req, 0x5DB8D822u, 47100, true, false);
    CHECK(!stun::parse_binding_response(cut.substr(0, 25), id, &ip, &port) && !stun::parse_binding_response("junk", id, &ip, &port));
    cut[3] = 0x40;   // a length past the end
    CHECK(!stun::parse_binding_response(cut, id, &ip, &port));
}

// IPv6 step (g): RFC 5769's sample responses (2.2 IPv4, 2.3 IPv6: the XOR-MAPPED-ADDRESS attributes as given there,
// after a SOFTWARE attribute that is skipped), read through the one parser
namespace {
std::string rfc5769(bool v6) {
    const unsigned char id[12] = {0xb7, 0xe7, 0xa7, 0x01, 0xbc, 0x34, 0xd6, 0x86, 0xfa, 0x87, 0xdf, 0xae};
    std::string attrs("\x80\x22\x00\x0b" "test vector ", 16);   // (SOFTWARE: 11 bytes and a byte of padding)
    if (!v6) attrs += std::string("\x00\x20\x00\x08\x00\x01\xa1\x47\xe1\x12\xa6\x43", 12);
    else attrs += std::string("\x00\x20\x00\x14\x00\x02\xa1\x47\x01\x13\xa9\xfa\xa5\xd3\xf1\x79\xbc\x25\xf4\xb5\xbe\xd2\xb9\xd9", 24);
    std::string d("\x01\x01", 2);
    d += static_cast<char>(attrs.size() >> 8);
    d += static_cast<char>(attrs.size() & 255);
    d += std::string("\x21\x12\xa4\x42", 4);
    d.append(reinterpret_cast<const char*>(id), 12);
    return d + attrs;
}
}  // namespace
TEST(rfc5769_vectors_both_families) {
    const std::uint8_t id[12] = {0xb7, 0xe7, 0xa7, 0x01, 0xbc, 0x34, 0xd6, 0x86, 0xfa, 0x87, 0xdf, 0xae};
    online::Addr a;
    CHECK(stun::parse_binding_response(rfc5769(false), id, &a) && a == online::Addr::v4(0xC0000201u, 32853));   // 192.0.2.1:32853
    std::uint32_t ip = 0; std::uint16_t port = 0;
    CHECK(stun::parse_binding_response(rfc5769(false), id, &ip, &port) && ip == 0xC0000201u && port == 32853);
    online::Addr want;
    CHECK(online::parse_addr("[2001:db8:1234:5678:11:2233:4455:6677]:32853", 0, &want));
    CHECK(stun::parse_binding_response(rfc5769(true), id, &a) && a == want);
    CHECK(!stun::parse_binding_response(rfc5769(true), id, &ip, &port));   // (the IPv4 form: not an IPv6 answer)
    std::uint8_t other[12];
    std::memcpy(other, id, 12);
    other[11] ^= 1;
    CHECK(!stun::parse_binding_response(rfc5769(true), other, &a));          // (another transaction)
    CHECK(stun::resolve_ipv6("2001:db8::7", &a) && a.port == 0 && online::addr_text(a) == "2001:db8::7");
    CHECK(!stun::resolve_ipv6("1.2.3.4", &a));
}

// IPv6 step (g): a fake server on ::1 answers over IPv6 (skipped where there is no IPv6 loopback)
TEST(query_v6_fake_server) {
    online::Addr loop;
    online::parse_addr("::1", 0, &loop);
    online::UdpSock good;
    if (!good.open6(0, loop)) { t::skip("no IPv6 loopback here"); return; }
    std::atomic<bool> stop{false};
    online::Addr seen_from;
    std::thread th([&] {
        while (!stop) {
            online::Addr from; std::string d;
            while (good.recv(&from, &d))
                if (d.size() == 20) {   // (answered with the asker's address, XORed as a server does)
                    seen_from = from;
                    std::string r("\x01\x01\x00\x18", 4);
                    r += d.substr(4, 16);
                    r += std::string("\x00\x20\x00\x14\x00\x02", 6);
                    const std::uint16_t p = static_cast<std::uint16_t>(from.port ^ 0x2112);
                    r += static_cast<char>(p >> 8); r += static_cast<char>(p & 255);
                    for (int i = 0; i < 16; ++i) r += static_cast<char>(from.b[static_cast<std::size_t>(i)] ^ static_cast<unsigned char>(d[4 + static_cast<std::size_t>(i)]));
                    good.send(from, r);
                }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    const stun::Result6 r = stun::query_v6({{"::1", good.port()}}, 400, loop);
    stop = true;
    th.join();
    CHECK(r.ok && r.mapped == seen_from && !r.mapped.is_v4() && r.server == "[::1]:" + std::to_string(good.port()));
}

TEST(query_fake_servers) {
    online::UdpSock silent, junk, good;
    CHECK(silent.open(0) && junk.open(0) && good.open(0));
    std::atomic<bool> stop{false};
    std::thread t([&] {
        while (!stop) {
            std::uint32_t ip; std::uint16_t port; std::string d;
            while (silent.recv(&ip, &port, &d)) {}   // never answers
            while (junk.recv(&ip, &port, &d)) { junk.send(ip, port, "garbage"); junk.send(ip, port, answer(d, 0x0A0B0C0Du, 1, true, true)); }
            while (good.recv(&ip, &port, &d))
                if (d.size() == 20) good.send(ip, port, answer(d, 0x5DB8D822u, 61234, true, false));
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    const stun::Result r = stun::query({{"127.0.0.1", silent.port()}, {"127.0.0.1", junk.port()}, {"127.0.0.1", good.port()}}, 300);
    stop = true;
    t.join();
    CHECK(r.ok && r.ip == 0x5DB8D822u && r.port == 61234 && r.server == "127.0.0.1:" + std::to_string(good.port()));
    const stun::Result none = stun::query({{"127.0.0.1", silent.port()}}, 200);
    CHECK(!none.ok && !none.why.empty());
    std::uint32_t ip = 0;
    CHECK(stun::resolve_ipv4("127.0.0.1", &ip) && ip == 0x7F000001u && !stun::resolve_ipv4("not a name..", &ip));
}

// netstep7: the router's mapping from two servers asked from one socket -- the same outside port (1), another (2: as a
// symmetric router gives), or one server only (0: not known)
TEST(mapping_from_two_servers) {
    online::UdpSock a, b, c;
    CHECK(a.open(0) && b.open(0) && c.open(0));
    std::atomic<bool> stop{false};
    std::thread t([&] {
        while (!stop) {
            std::uint32_t ip; std::uint16_t port; std::string d;
            while (a.recv(&ip, &port, &d)) if (d.size() == 20) a.send(ip, port, answer(d, 0x5DB8D822u, 61234, true, false));
            while (b.recv(&ip, &port, &d)) if (d.size() == 20) b.send(ip, port, answer(d, 0x5DB8D822u, 61234, true, false));   // (the same)
            while (c.recv(&ip, &port, &d)) if (d.size() == 20) c.send(ip, port, answer(d, 0x5DB8D822u, 61301, true, false));   // (another)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    stun::Mapping m;
    stun::Result r = stun::query({{"127.0.0.1", a.port()}, {"127.0.0.1", b.port()}}, 300, 0, &m);
    CHECK(r.ok && r.port == 61234 && m.kind == 1 && m.port2 == 61234 && m.server2 == "127.0.0.1:" + std::to_string(b.port()));
    r = stun::query({{"127.0.0.1", a.port()}, {"127.0.0.1", c.port()}}, 300, 0, &m);
    CHECK(r.ok && m.kind == 2 && m.port2 == 61301);
    online::UdpSock silent;
    CHECK(silent.open(0));
    r = stun::query({{"127.0.0.1", a.port()}, {"127.0.0.1", silent.port()}}, 200, 0, &m);
    CHECK(r.ok && m.kind == 0);
    stop = true;
    t.join();
    CHECK(std::string(stun::mapping_text(2)).find("relay") != std::string::npos);
}

TEST_MAIN("STUN (src/native/stun)")
