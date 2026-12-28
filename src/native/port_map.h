// Router port mapping (online M5 prep; docs/online-plan.md 4.2 option 1, "a forwarded port ... UPnP / NAT-PMP / PCP"):
// asking the player's own router to forward the host's UDP port, so a joiner on the internet can reach it. Three
// protocols, each a client only:
//  - NAT-PMP (RFC 6886): UDP to the gateway's port 5351; the external address, then a UDP mapping.
//  - PCP (RFC 6887): UDP to the gateway's port 5351; a MAP request with a nonce, the answer's external address and port.
//  - UPnP IGD: an SSDP search (UDP to 239.255.255.250:1900), the device description over HTTP (its LOCATION), the
//    WANIPConnection / WANPPPConnection service's control URL, then SOAP: GetExternalIPAddress and AddPortMapping
//    (DeletePortMapping to remove it).
// Nothing here runs unless a caller asks (no part of the game does yet: mapping a port changes the router's
// configuration, which the player must choose). Every address and port is a parameter, so the unit tests run each
// protocol against a fake gateway on 127.0.0.1 (tests/test_port_map.cpp). A gateway's answers are untrusted input:
// sizes are bounded and every field is checked.
#ifndef B3NATIVE_PORT_MAP_H
#define B3NATIVE_PORT_MAP_H

#include <atomic>
#include <cstdint>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace b3native::portmap {

struct Request {
    std::uint32_t internal_ip = 0;      // this host's address on the router's network (host order)
    std::uint16_t internal_port = 0;    // the UDP port to forward to
    std::uint16_t external_port = 0;    // the port asked for outside (0: the same as internal_port)
    std::uint32_t lifetime_s = 3600;
    std::string description = "Burnout 3 online";
};
struct Result {
    bool ok = false;
    std::uint32_t external_ip = 0;      // 0 when the protocol did not say
    std::uint16_t external_port = 0;
    std::uint32_t lifetime_s = 0;
    std::string why;                    // the failure, as a sentence
};

// NAT-PMP / PCP: the gateway's address and port (5351 on a router)
Result natpmp_map(std::uint32_t gateway_ip, std::uint16_t gateway_port, const Request& r, int timeout_ms);
bool natpmp_unmap(std::uint32_t gateway_ip, std::uint16_t gateway_port, const Request& r, int timeout_ms);
// pcp (2026-12-14): `nonce` (12 bytes) the mapping's: empty, a new one is made and kept there; given, the same mapping
// is asked again (a renewal; RFC 6887 11.2: a mapping is known by its nonce, protocol and internal port).
// Result::why for a router that answers PCP in NAT-PMP's version 0 (it speaks NAT-PMP only): "unsupported"
Result pcp_map(std::uint32_t gateway_ip, std::uint16_t gateway_port, const Request& r, int timeout_ms, std::string* nonce = nullptr);
// the mapping removed: MAP with lifetime 0 and the nonce it was made with (RFC 6887 15)
bool pcp_unmap(std::uint32_t gateway_ip, std::uint16_t gateway_port, const Request& r, const std::string& nonce, int timeout_ms);

// UPnP IGD: where to send the SSDP search (239.255.255.250:1900 on a network); the control URL found is kept in *found
struct Upnp {
    std::uint32_t ssdp_ip = 0xEFFFFFFAu;   // 239.255.255.250
    std::uint16_t ssdp_port = 1900;
    std::string control_url;               // filled by upnp_discover: "http://a.b.c.d:port/path"
    std::string service_type;              // the WAN connection service's type
    std::uint32_t gateway = 0;             // the router expected to answer a multicast search (0: whoever answers)
};
// whether a datagram from (fi, fp) answers a request sent to (ip, port): a unicast target -- that address and port; a
// multicast group (224.0.0.0/4: SSDP) -- the gateway, from any port (0: any responder) (review: the router's
// reply comes from its own address, never the group's)
bool answers_from(std::uint32_t ip, std::uint16_t port, std::uint32_t gateway, std::uint32_t fi, std::uint16_t fp);
bool upnp_discover(Upnp* u, int timeout_ms, std::string* why);
Result upnp_map(const Upnp& u, const Request& r, int timeout_ms);
bool upnp_unmap(const Upnp& u, const Request& r, int timeout_ms);
// whether the router still has that mapping (SOAP GetSpecificPortMappingEntry: the checks after a removal)
bool upnp_has_mapping(const Upnp& u, const Request& r, int timeout_ms);

// ---- online (2026-12-11): the host's ports opened while it hosts ----
// The router's address: the default route's gateway (Linux /proc/net/route, Windows' route table), else lan_ip's .1.
std::uint32_t default_gateway(std::uint32_t lan_ip);
// R7: the default route's gateway when the route table could be read, else 0 (no guess: UPnP's search then takes any
// responder's answer instead of the guessed .1's only)
std::uint32_t route_gateway();
// R7 (Mac): the default route's gateway in a Darwin routing dump (sysctl NET_RT_FLAGS, RTF_GATEWAY), or 0; any platform
std::uint32_t parse_route_dump(const std::uint8_t* p, std::size_t n);
// every port of `ports` forwarded to lan_ip, each outside on the same number, for lifetime_s: PCP (pcp, 2026-12-14: the
// current standard, RFC 6887, NAT-PMP's successor, the one an ISP's carrier-grade NAT can speak; each mapping's nonce
// kept, so it is renewed and removed as made), then NAT-PMP, then UPnP IGD. All or none: a protocol that maps one port
// elsewhere, or fails on one, is undone. gateway 0: default_gateway(lan_ip).
struct Opened {
    int proto = 0;                       // 0 none, 1 NAT-PMP, 2 PCP, 3 UPnP
    std::uint32_t gateway = 0, external_ip = 0, lifetime_s = 0;
    std::uint16_t natpmp_port = 5351;    // (PCP's too: the same port, 5351)
    Upnp upnp;
    std::vector<Request> reqs;
    std::vector<std::string> pcp_nonce;  // (PCP: each request's nonce, as reqs)
    std::string why;                     // none opened: the reasons, each protocol's
};
// pcp (2026-12-14): whether the router could map a port, asked without mapping one (MY PROFILE's check: nothing written
// to the router): PCP's ANNOUNCE, else NAT-PMP's external address, else a UPnP IGD found and its GetExternalIPAddress.
// proto as Opened's (0: none answered); external_ip when the router said
struct Probe {
    int proto = 0;
    std::uint32_t gateway = 0, external_ip = 0;
    std::string why;                     // none: the reasons, each protocol's
};
Probe probe_router(std::uint32_t lan_ip, int timeout_ms, std::uint32_t gateway = 0, const Upnp* upnp_where = nullptr,
                   std::uint16_t natpmp_port = 5351);
const char* proto_name(int proto);
// (abort: set, the attempt ends within ~5 ms of its next UDP wait -- what was made is still removed)
Opened open_ports(std::uint32_t lan_ip, const std::vector<std::uint16_t>& ports, std::uint32_t lifetime_s, int timeout_ms,
                  std::uint32_t gateway = 0, const Upnp* upnp_where = nullptr, std::uint16_t natpmp_port = 5351,
                  const std::atomic<bool>* abort = nullptr);
bool refresh_ports(Opened& o, int timeout_ms);   // the same mappings asked again (a lease renewed)
void close_ports(Opened& o, int timeout_ms);     // removed from the router

// The game's mapping while it hosts (native_play): opened on a thread, renewed at half its lease, removed by stop()
// (native_play calls it as it ends; a crash leaves the lease to run out: an hour at most).
class HostMapping {
public:
    void start(std::uint32_t lan_ip, std::vector<std::uint16_t> ports, std::uint32_t lifetime_s, std::function<void(const std::string&)> log,
               std::uint32_t gateway = 0, std::uint16_t natpmp_port = 5351, const Upnp* upnp_where = nullptr);   // (the last three: tests)
    // ends the mapping: an attempt still opening the ports ends at once (review: no ~6 s freeze leaving ONLINE);
    // remove false: the mappings left to expire, not asked off the router (a network change: that router is behind).
    // The router is asked to close the ports on the mapping's own thread: stop() does not wait for it (a router that does
    // not answer held the game thread ~3 s); the next start() or the end of the program does
    void stop(bool remove = true);
    void join_closing() { if (closing_.joinable()) closing_.join(); }   // (tests, the end: a stopped mapping's end waited for)
    // stop, then wait up to `ms` for the router to have been asked to close the ports (a quick exit's last step, as
    // _Exit leaves no destructor to do it); true when done in time
    bool stop_and_wait(int ms);
    ~HostMapping() { stop(); join_closing(); }
private:
    std::thread t_;
    std::thread closing_;   // (a stopped mapping still closing its ports)
    std::mutex m_;
    std::condition_variable cv_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> remove_{true};
    std::atomic<bool> ended_{true};   // (the mapping's thread is done: its ports closed or left)
};

// pieces, for the tests: the first element's text between <name> and </name> (or "" when there is none)
std::string xml_text(const std::string& xml, const std::string& name, std::size_t from = 0);
// "http://a.b.c.d:port/path" -> its parts (false for anything else: no host names, no https)
bool parse_http_url(const std::string& url, std::uint32_t* ip, std::uint16_t* port, std::string* path);

}  // namespace b3native::portmap

#endif
