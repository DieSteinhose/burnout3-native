// online M5 prep (src/native/port_map): the router port-mapping clients, each against a FAKE gateway this test runs on
// 127.0.0.1 (no router and no other machine is ever asked): NAT-PMP, PCP (the nonce checked), UPnP IGD (SSDP, the
// description, SOAP), refusals and silence.
#include "port_map.h"
#include "test.h"

#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using namespace b3native::portmap;

namespace {
constexpr std::uint32_t kLo = 0x7F000001u, kExt = 0xCB007107u;   // 203.0.113.7 (a documentation address)

struct Udp {   // a fake gateway's UDP socket on 127.0.0.1
    int fd = -1;
    std::uint16_t port = 0;
    Udp() {
        fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(kLo);
        ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a);
        socklen_t l = sizeof a;
        getsockname(fd, reinterpret_cast<sockaddr*>(&a), &l);
        port = ntohs(a.sin_port);
    }
    ~Udp() { ::close(fd); }
};
// serve datagrams until `stop`: answer(request) -> the reply ("" none)
template <class F>
std::thread serve_udp(Udp& u, std::atomic<bool>& stop, F answer) {
    return std::thread([&u, &stop, answer] {
        char buf[2048];
        while (!stop) {
            pollfd p{u.fd, POLLIN, 0};
            if (::poll(&p, 1, 20) <= 0) continue;
            sockaddr_in from{};
            socklen_t fl = sizeof from;
            const auto n = ::recvfrom(u.fd, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &fl);
            if (n <= 0) continue;
            const std::string reply = answer(std::string(buf, static_cast<std::size_t>(n)));
            if (!reply.empty()) ::sendto(u.fd, reply.data(), reply.size(), 0, reinterpret_cast<sockaddr*>(&from), fl);
        }
    });
}
void p16(std::string& s, unsigned v) { s += static_cast<char>(v >> 8 & 255); s += static_cast<char>(v & 255); }
void p32(std::string& s, std::uint32_t v) { for (int i = 3; i >= 0; --i) s += static_cast<char>(v >> (8 * i)); }
unsigned g16(const std::string& s, std::size_t at) { return static_cast<unsigned>(static_cast<unsigned char>(s[at])) << 8 | static_cast<unsigned char>(s[at + 1]); }

Request req() {
    Request r;
    r.internal_ip = 0xC0A80114u;
    r.internal_port = 47100;
    r.lifetime_s = 600;
    return r;
}
}  // namespace

// online: the host's two ports opened with NAT-PMP on the same numbers outside, renewed, closed; a router that
// gives other numbers is undone (all or none) and UPnP tried next; HostMapping opens on start and closes on stop
// R7 (Mac): the default route's gateway from a recorded Darwin routing dump (rt_msghdr of 92 bytes; sockaddrs rounded
// up to 4 bytes): another route first, then the default with a zero-length destination; the same with a 16-byte
// 0.0.0.0; a cut buffer and one with no default give 0 (the caller then guesses as before)
namespace {
std::vector<std::uint8_t> route_msg(const std::vector<std::vector<std::uint8_t>>& sas, int flags, int addrs) {
    std::vector<std::uint8_t> m(92, 0);
    for (const auto& sa : sas) {
        m.insert(m.end(), sa.begin(), sa.end());
        while (m.size() % 4) m.push_back(0);
        if (sa.empty()) m.insert(m.end(), 4, 0);   // (a zero-length sockaddr takes 4 bytes)
    }
    const std::uint16_t len = static_cast<std::uint16_t>(m.size());
    std::memcpy(&m[0], &len, 2);
    m[2] = 5;   // RTM_VERSION
    std::memcpy(&m[8], &flags, 4);
    std::memcpy(&m[12], &addrs, 4);
    return m;
}
std::vector<std::uint8_t> sock_in(std::uint32_t ip) {   // struct sockaddr_in: len 16, AF_INET (2), port 0, the address
    return {16, 2, 0, 0, std::uint8_t(ip >> 24), std::uint8_t(ip >> 16), std::uint8_t(ip >> 8), std::uint8_t(ip), 0, 0, 0, 0, 0, 0, 0, 0};
}
}  // namespace
TEST(darwin_route_dump_default_gateway) {
    using b3native::portmap::parse_route_dump;
    std::vector<std::uint8_t> dump = route_msg({sock_in(0x0A000000), sock_in(0x0A000001), {8, 2, 0, 0, 255, 0, 0, 0}}, 0x3, 0x7);   // 10/8 via 10.0.0.1
    const auto def = route_msg({{}, sock_in(0xC0A801FE), {}}, 0x3, 0x7);                                                 // default via .254
    dump.insert(dump.end(), def.begin(), def.end());
    CHECK(parse_route_dump(dump.data(), dump.size()) == 0xC0A801FEu);
    const auto def16 = route_msg({sock_in(0), sock_in(0xC0A80001)}, 0x3, 0x3);   // (a 16-byte 0.0.0.0, no netmask)
    CHECK(parse_route_dump(def16.data(), def16.size()) == 0xC0A80001u);
    CHECK(parse_route_dump(dump.data(), dump.size() - 3) == 0);   // cut: nothing trusted
    const auto other = route_msg({sock_in(0x0A000000), sock_in(0x0A000001), {8, 2, 0, 0, 255, 0, 0, 0}}, 0x3, 0x7);
    CHECK(parse_route_dump(other.data(), other.size()) == 0);   // no default route
    const auto nogw = route_msg({{}, sock_in(0xC0A801FE), {}}, 0x1, 0x7);   // (not RTF_GATEWAY)
    CHECK(parse_route_dump(nogw.data(), nogw.size()) == 0);
    // (review) a message of the header alone with RTA_DST and RTA_GATEWAY set, last in the buffer: nothing read past it
    // (copied into a buffer of exactly its size, so a read past the end shows under a sanitizer)
    {
        const auto bare = route_msg({}, 0x3, 0x3);
        std::vector<std::uint8_t> exact(bare.begin(), bare.end());
        CHECK(exact.size() == 92 && parse_route_dump(exact.data(), exact.size()) == 0);
        std::vector<std::uint8_t> two = dump;
        two.insert(two.end(), bare.begin(), bare.end());
        std::vector<std::uint8_t> exact2(two.begin(), two.end());
        CHECK(parse_route_dump(exact2.data(), exact2.size()) == 0xC0A801FEu);
    }
    // the dump cut at every length: never a read past the cut (each cut copied into a buffer of its own size), the
    // gateway only once the default route's message is whole
    for (std::size_t len = 0; len <= dump.size(); ++len) {
        std::vector<std::uint8_t> cut(dump.begin(), dump.begin() + std::ptrdiff_t(len));
        const std::uint32_t gw = parse_route_dump(cut.empty() ? nullptr : cut.data(), cut.size());
        CHECK(gw == (len == dump.size() ? 0xC0A801FEu : 0u));
    }
}

TEST(open_ports_all_or_none) {
    Udp gw;
    std::atomic<bool> stop{false};
    std::atomic<int> maps{0}, unmaps{0};
    std::atomic<bool> other{false};
    std::thread t = serve_udp(gw, stop, [&](const std::string& q) {
        std::string a;
        if (q.size() == 12 && q[0] == 0 && q[1] == 1) {
            const unsigned life = static_cast<unsigned>(static_cast<unsigned char>(q[8])) << 24 | static_cast<unsigned char>(q[9]) << 16 |
                                  static_cast<unsigned char>(q[10]) << 8 | static_cast<unsigned char>(q[11]);
            (life ? maps : unmaps)++;
            a = std::string("\0\x81", 2); p16(a, 0); p32(a, 1234);
            p16(a, g16(q, 4)); p16(a, other && life ? g16(q, 6) + 7 : g16(q, 6)); p32(a, life);
        } else if (q.size() == 2) {
            a = std::string("\0\x80", 2); p16(a, 0); p32(a, 1234); p32(a, kExt);
        }
        return a;
    });
    Opened o = open_ports(0xC0A80114u, {47100, 47101}, 3600, 500, kLo, nullptr, gw.port);
    CHECK(o.proto == 1 && o.reqs.size() == 2 && maps == 2 && o.lifetime_s == 3600);
    CHECK(refresh_ports(o, 500) && maps == 4);
    close_ports(o, 500);
    CHECK(unmaps == 2 && o.proto == 0);
    other = true;   // the router maps elsewhere: undone, then UPnP (nobody answers its search here): none
    Udp silent;
    Upnp nowhere;
    nowhere.ssdp_ip = kLo;
    nowhere.ssdp_port = silent.port;
    o = open_ports(0xC0A80114u, {47100, 47101}, 3600, 400, kLo, &nowhere, gw.port);
    CHECK(o.proto == 0 && unmaps == 3 && o.why.find("another port") != std::string::npos && o.why.find("UPnP") != std::string::npos);
    // the game's mapping while it hosts: opened on start, removed on stop
    other = false;
    const int m0 = maps, u0 = unmaps;
    std::vector<std::string> said;
    std::mutex sm;
    {
        HostMapping hm;
        hm.start(0xC0A80114u, {47100, 47101}, 3600, [&](const std::string& t) { std::lock_guard<std::mutex> lk(sm); said.push_back(t); }, kLo, gw.port);
        for (int i = 0; i < 1000; ++i) {   // (opened first: PCP's silence, then NAT-PMP)
            { std::lock_guard<std::mutex> lk(sm); if (!said.empty()) break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        CHECK(hm.stop_and_wait(3000));   // (a quick exit's: stopped, and the router asked to close the ports, within the wait)
        CHECK(unmaps - u0 == 2);
    }
    CHECK(maps - m0 == 2 && unmaps - u0 == 2 && said.size() == 2 && said[0].find("opened with NAT-PMP") != std::string::npos &&
          said[1].find("closed again") != std::string::npos);
    {   // (review: a stop while it is still opening ends at once -- no freeze leaving ONLINE -- and nothing is left made)
        const int m1 = maps;
        HostMapping hm;
        std::vector<std::string> said2;
        hm.start(0xC0A80114u, {47100, 47101}, 3600, [&](const std::string& t) { std::lock_guard<std::mutex> lk(sm); said2.push_back(t); }, kLo, gw.port);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));   // (in PCP's wait: its gateway says nothing to PCP)
        const auto t0 = std::chrono::steady_clock::now();
        hm.stop();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        CHECK(ms < 500);
        hm.join_closing();   // (stop does not wait for the mapping's end: hardening, a router that does not answer)
        CHECK(maps == m1 && said2.size() == 1 && said2[0].find("stopped") != std::string::npos);
    }
    stop = true;
    t.join();
}

TEST(natpmp_against_a_fake_gateway) {
    Udp gw;
    std::atomic<bool> stop{false};
    int maps = 0;
    unsigned refuse = 0;
    std::thread t = serve_udp(gw, stop, [&](const std::string& q) {
        std::string a;
        if (q.size() == 2 && q[0] == 0 && q[1] == 0) {   // the external address
            a = std::string("\0\x80", 2); p16(a, refuse); p32(a, 1234); p32(a, kExt);
        } else if (q.size() == 12 && q[0] == 0 && q[1] == 1) {   // a UDP mapping
            ++maps;
            a = std::string("\0\x81", 2); p16(a, refuse); p32(a, 1234);
            p16(a, g16(q, 4)); p16(a, g16(q, 6) == 0 ? 0 : g16(q, 6) + 1);   // another external port than asked
            p32(a, static_cast<std::uint32_t>(static_cast<unsigned char>(q[8])) << 24 | static_cast<unsigned char>(q[11]));
        }
        return a;
    });
    Result r = natpmp_map(kLo, gw.port, req(), 2000);
    CHECK(r.ok && r.external_ip == kExt && r.external_port == 47101 && r.lifetime_s == 600 % 256 && maps == 1);
    CHECK(natpmp_unmap(kLo, gw.port, req(), 2000) && maps == 2);
    refuse = 2;   // "not authorized": mapping switched off in the router
    r = natpmp_map(kLo, gw.port, req(), 2000);
    CHECK(!r.ok && r.why.find("switched off") != std::string::npos);
    stop = true;
    t.join();
    // nobody there: no answer within the time
    Udp silent;
    r = natpmp_map(kLo, silent.port, req(), 600);
    CHECK(!r.ok && r.why.find("No answer") != std::string::npos);
}

TEST(pcp_against_a_fake_gateway) {
    Udp gw;
    std::atomic<bool> stop{false}, bad_nonce{false};
    std::thread t = serve_udp(gw, stop, [&](const std::string& q) {
        std::string a;
        if (q.size() != 60 || q[0] != 2 || q[1] != 1) return a;
        a += static_cast<char>(2); a += static_cast<char>(0x81); a += '\0'; a += '\0';   // version, R | MAP, reserved, success
        p32(a, 120); p32(a, 77); a += std::string(12, '\0');                            // lifetime, epoch, reserved
        std::string nonce = q.substr(24, 12);
        if (bad_nonce) nonce[0] ^= 1;
        a += nonce; a += static_cast<char>(17); a += std::string(3, '\0');
        p16(a, g16(q, 40)); p16(a, 40000);                                              // internal port, the external given
        a += std::string(10, '\0'); a += "\xff\xff"; p32(a, kExt);
        return a;
    });
    Result r = pcp_map(kLo, gw.port, req(), 2000);
    CHECK(r.ok && r.external_ip == kExt && r.external_port == 40000 && r.lifetime_s == 120);
    bad_nonce = true;   // an answer for another request (a spoofed one): not taken
    r = pcp_map(kLo, gw.port, req(), 700);
    CHECK(!r.ok);
    stop = true;
    t.join();
}

TEST(upnp_against_a_fake_gateway) {
    // the description and SOAP over a TCP server, the SSDP answer naming it
    const int tcp = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(kLo);
    ::bind(tcp, reinterpret_cast<sockaddr*>(&a), sizeof a);
    ::listen(tcp, 8);
    socklen_t l = sizeof a;
    getsockname(tcp, reinterpret_cast<sockaddr*>(&a), &l);
    const std::uint16_t http_port = ntohs(a.sin_port);
    std::atomic<bool> stop{false};
    std::string added, deleted;
    std::thread web([&] {
        while (!stop) {
            pollfd p{tcp, POLLIN, 0};
            if (::poll(&p, 1, 20) <= 0) continue;
            const int c = ::accept(tcp, nullptr, nullptr);
            std::string q;
            char buf[4096];
            for (;;) {   // the request: headers, then Content-Length bytes
                const auto n = ::recv(c, buf, sizeof buf, 0);
                if (n <= 0) break;
                q.append(buf, static_cast<std::size_t>(n));
                const std::size_t h = q.find("\r\n\r\n");
                if (h == std::string::npos) continue;
                const std::size_t cl = q.find("Content-Length: ");
                const std::size_t len = cl == std::string::npos ? 0 : std::strtoul(q.c_str() + cl + 16, nullptr, 10);
                if (q.size() >= h + 4 + len) break;
            }
            std::string body;
            if (q.compare(0, 14, "GET /desc.xml ") == 0) {
                body = "<?xml version=\"1.0\"?><root><device><serviceList><service><serviceType>urn:schemas-upnp-org:service:"
                       "Layer3Forwarding:1</serviceType><controlURL>/l3f</controlURL></service><service><serviceType>"
                       "urn:schemas-upnp-org:service:WANIPConnection:1</serviceType><controlURL>/ctl</controlURL></service>"
                       "</serviceList></device></root>";
            } else if (q.find("POST /ctl ") == 0 && q.find("#GetExternalIPAddress\"") != std::string::npos) {
                body = "<s:Envelope><s:Body><u:GetExternalIPAddressResponse><NewExternalIPAddress>203.0.113.7</NewExternalIPAddress>"
                       "</u:GetExternalIPAddressResponse></s:Body></s:Envelope>";
            } else if (q.find("POST /ctl ") == 0 && q.find("#AddPortMapping\"") != std::string::npos) {
                added = q.substr(q.find("\r\n\r\n") + 4);
                body = "<s:Envelope><s:Body><u:AddPortMappingResponse/></s:Body></s:Envelope>";
            } else if (q.find("POST /ctl ") == 0 && q.find("#DeletePortMapping\"") != std::string::npos) {
                deleted = q.substr(q.find("\r\n\r\n") + 4);
                body = "<s:Envelope/>";
            }
            const std::string resp = body.empty() ? std::string("HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\n")
                                                  : "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
            ::send(c, resp.data(), resp.size(), 0);
            ::close(c);
        }
    });
    Udp ssdp;
    std::string search;
    std::thread s = serve_udp(ssdp, stop, [&](const std::string& q) {
        search = q;
        return "HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=120\r\nST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n"
               "location: http://127.0.0.1:" + std::to_string(http_port) + "/desc.xml\r\n\r\n";
    });
    Upnp u;
    u.ssdp_ip = kLo;
    u.ssdp_port = ssdp.port;
    std::string why;
    CHECK(upnp_discover(&u, 2000, &why));
    CHECK(search.find("M-SEARCH * HTTP/1.1") == 0 && search.find("ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1") != std::string::npos);
    CHECK(u.control_url == "http://127.0.0.1:" + std::to_string(http_port) + "/ctl" && u.service_type == "urn:schemas-upnp-org:service:WANIPConnection:1");
    Result r = upnp_map(u, req(), 2000);
    CHECK(r.ok && r.external_ip == kExt && r.external_port == 47100);
    CHECK(added.find("<NewExternalPort>47100</NewExternalPort>") != std::string::npos && added.find("<NewProtocol>UDP</NewProtocol>") != std::string::npos &&
          added.find("<NewInternalClient>192.168.1.20</NewInternalClient>") != std::string::npos && added.find("<NewLeaseDuration>600</NewLeaseDuration>") != std::string::npos);
    CHECK(upnp_unmap(u, req(), 2000) && deleted.find("<NewExternalPort>47100</NewExternalPort>") != std::string::npos);
    Upnp bad = u;
    bad.control_url = "http://127.0.0.1:" + std::to_string(http_port) + "/nothing";
    CHECK(!upnp_map(bad, req(), 1000).ok);   // a refusal (404)
    stop = true;
    web.join();
    s.join();
    ::close(tcp);
}

TEST(upnp_answers_from_the_router_only) {   // (review: a multicast search's answer is the gateway's, from any port)
    const std::uint32_t group = 0xEFFFFFFAu, gw = 0xC0A80101u, other = 0xC0A80163u;
    CHECK(answers_from(group, 1900, gw, gw, 49152));         // the router, from its own port
    CHECK(!answers_from(group, 1900, gw, other, 1900));      // another host on the network
    CHECK(answers_from(group, 1900, 0, other, 5000));        // no gateway known: whoever answers
    CHECK(answers_from(gw, 5351, 0, gw, 5351));              // unicast: that address and port
    CHECK(!answers_from(gw, 5351, 0, gw, 5352));
    CHECK(!answers_from(gw, 5351, 0, other, 5351));
    // an answer whose description lives on another address than the responder's: refused
    std::atomic<bool> stop{false};
    Udp ssdp;
    std::thread s = serve_udp(ssdp, stop, [&](const std::string&) {
        return std::string("HTTP/1.1 200 OK\r\nST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\nLOCATION: http://127.0.0.2:5000/desc.xml\r\n\r\n");
    });
    Upnp u;
    u.ssdp_ip = kLo;
    u.ssdp_port = ssdp.port;
    std::string why;
    CHECK(!upnp_discover(&u, 1000, &why));
    CHECK(why.find("another address") != std::string::npos);
    stop = true;
    s.join();
}

TEST(upnp_pieces) {
    CHECK(xml_text("<a><b>x</b></a>", "b") == "x" && xml_text("<a></a>", "b").empty() && xml_text("<u:N>5</u:N>", "N") == "5");
    std::uint32_t ip; std::uint16_t port; std::string path;
    CHECK(parse_http_url("http://192.168.1.1:5000/rootDesc.xml", &ip, &port, &path) && ip == 0xC0A80101u && port == 5000 && path == "/rootDesc.xml");
    CHECK(parse_http_url("http://10.0.0.1/", &ip, &port, &path) && port == 80 && path == "/");
    CHECK(!parse_http_url("https://10.0.0.1/", &ip, &port, &path) && !parse_http_url("http://router.local/x", &ip, &port, &path));
}

// pcp (2026-12-14): a fake PCP router that keeps its mappings by nonce (RFC 6887 11.2): a renewal with the same nonce is
// the same mapping, a removal (lifetime 0) needs it; ANNOUNCE answered; every MAP counted (the probe must make none)
struct FakePcp {
    Udp gw;
    std::atomic<bool> stop{false}, natpmp_only{false};
    std::mutex m;
    std::map<unsigned, std::string> nonce_of;   // internal port -> the nonce it was made with
    int maps = 0, renewals = 0, removals = 0, refused = 0, announces = 0, natpmp_addr = 0, natpmp_maps = 0;
    std::thread t;
    FakePcp() {
        t = serve_udp(gw, stop, [this](const std::string& q) {
            std::lock_guard<std::mutex> lk(m);
            std::string a;
            if (natpmp_only) {   // a NAT-PMP router: PCP gets version 0, UNSUPP_VERSION (RFC 6887 9)
                if (q.size() >= 2 && q[0] == 2) { a = std::string("\0", 1); a += static_cast<char>(0x80 | q[1]); p16(a, 1); p32(a, 5); return a; }
                if (q.size() == 2 && q[0] == 0 && q[1] == 0) { ++natpmp_addr; a = std::string("\0\x80", 2); p16(a, 0); p32(a, 5); p32(a, kExt); return a; }
                if (q.size() == 12 && q[0] == 0 && q[1] == 1) {
                    ++natpmp_maps;
                    a = std::string("\0\x81", 2); p16(a, 0); p32(a, 5); p16(a, g16(q, 4)); p16(a, g16(q, 6)); a += q.substr(8, 4);
                }
                return a;
            }
            if (q.size() == 24 && q[0] == 2 && q[1] == 0) {   // ANNOUNCE
                ++announces;
                a += static_cast<char>(2); a += static_cast<char>(0x80); a += '\0'; a += '\0'; p32(a, 0); p32(a, 77); a += std::string(12, '\0');
                return a;
            }
            if (q.size() != 60 || q[0] != 2 || q[1] != 1) return a;
            const unsigned life = static_cast<unsigned>(static_cast<unsigned char>(q[4])) << 24 | static_cast<unsigned char>(q[5]) << 16 |
                                  static_cast<unsigned char>(q[6]) << 8 | static_cast<unsigned char>(q[7]);
            const unsigned port = g16(q, 40);
            const std::string nonce = q.substr(24, 12);
            unsigned code = 0;
            auto it = nonce_of.find(port);
            if (life == 0) {
                if (it == nonce_of.end() || it->second != nonce) { code = 2; ++refused; }   // NOT_AUTHORIZED: another nonce
                else { nonce_of.erase(it); ++removals; }
            } else if (it != nonce_of.end()) {
                if (it->second != nonce) { code = 2; ++refused; } else ++renewals;
            } else {
                nonce_of[port] = nonce;
                ++maps;
            }
            a += static_cast<char>(2); a += static_cast<char>(0x81); a += '\0'; a += static_cast<char>(code);
            p32(a, life); p32(a, 77); a += std::string(12, '\0');
            a += nonce; a += static_cast<char>(17); a += std::string(3, '\0');
            p16(a, port); p16(a, life ? port : 0);
            a += std::string(10, '\0'); a += "\xff\xff"; p32(a, kExt);
            return a;
        });
    }
    ~FakePcp() { stop = true; t.join(); }
};

TEST(pcp_renewed_and_removed_with_its_nonce) {
    FakePcp f;
    std::string nonce;
    Result r = pcp_map(kLo, f.gw.port, req(), 1000, &nonce);
    CHECK(r.ok && nonce.size() == 12 && f.maps == 1);
    std::string same = nonce;
    r = pcp_map(kLo, f.gw.port, req(), 1000, &same);   // the renewal: the same nonce, the same mapping
    CHECK(r.ok && same == nonce && f.renewals == 1 && f.maps == 1);
    std::string other;
    r = pcp_map(kLo, f.gw.port, req(), 1000, &other);   // a new nonce for that port: refused by the router
    CHECK(!r.ok && f.refused == 1);
    CHECK(!pcp_unmap(kLo, f.gw.port, req(), other, 1000) && f.refused == 2);   // removing needs the nonce it was made with
    CHECK(pcp_unmap(kLo, f.gw.port, req(), nonce, 1000) && f.removals == 1 && f.nonce_of.empty());
}

TEST(open_ports_pcp_first) {
    FakePcp f;
    Opened o = open_ports(0xC0A80114u, {47100, 47101}, 3600, 500, kLo, nullptr, f.gw.port);
    CHECK(o.proto == 2 && std::string(proto_name(o.proto)) == "PCP" && o.pcp_nonce.size() == 2 && f.maps == 2 && o.external_ip == kExt);
    CHECK(refresh_ports(o, 500) && f.renewals == 2 && f.maps == 2);
    close_ports(o, 500);
    CHECK(f.removals == 2 && f.nonce_of.empty() && o.proto == 0);
    // a NAT-PMP-only router: PCP's version-0 answer taken at once (no time-out), then NAT-PMP
    f.natpmp_only = true;
    const auto t0 = std::chrono::steady_clock::now();
    o = open_ports(0xC0A80114u, {47100}, 3600, 1500, kLo, nullptr, f.gw.port);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    CHECK(o.proto == 1 && f.natpmp_maps == 1 && ms < 1200);
    close_ports(o, 500);
}

TEST(probe_router_maps_nothing) {
    FakePcp f;
    Udp silent;
    Upnp nowhere;
    nowhere.ssdp_ip = kLo;
    nowhere.ssdp_port = silent.port;
    Probe p = probe_router(0xC0A80114u, 500, kLo, &nowhere, f.gw.port);
    CHECK(p.proto == 2 && f.announces == 1 && f.maps == 0 && f.nonce_of.empty());
    f.natpmp_only = true;
    p = probe_router(0xC0A80114u, 500, kLo, &nowhere, f.gw.port);
    CHECK(p.proto == 1 && p.external_ip == kExt && f.natpmp_addr == 1 && f.natpmp_maps == 0);
    Udp dead;   // nobody: none, with each protocol's reason
    p = probe_router(0xC0A80114u, 300, kLo, &nowhere, dead.port);
    CHECK(p.proto == 0 && p.why.find("PCP") != std::string::npos && p.why.find("NAT-PMP") != std::string::npos && p.why.find("UPnP") != std::string::npos);
}

TEST_MAIN("router port mapping (src/native/port_map), against fake gateways on 127.0.0.1")
