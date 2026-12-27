// dht_node.cpp -- rendezvous checks (2026-12-12): one local DHT node on this machine, the stand-in the copies of a check
// bootstrap from (native_play B3NATIVE_ONLINE_DHT_BOOT=<this node>, B3NATIVE_ONLINE_DHT_PRIVATE=1: checks only). It answers
// BEP 5's ping, find_node, get_peers and announce_peer: get_peers gives the endpoints announced for that infohash (and no
// nodes: the walk ends here), announce_peer keeps the sender's address with its port (implied_port: the source port).
// IPv6 step f2: it answers on IPv6 too (the same port, when an IPv6 socket binds: a check's copies with
// B3NATIVE_ONLINE_BIND6=[::1] reach it at [::1]:port), each family's values to that family (BEP 32), nodes6 when asked.
// Nothing leaves the machine. Usage: build/dht_node <port> [seconds, default 1800]
#include "dht.h"
#include "online_link.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <thread>
#include <vector>

using namespace b3native::online;
using b3native::online::dht::Value;

int main(int argc, char** argv) {
    const int port = argc > 1 ? std::atoi(argv[1]) : 6999;
    const int secs = argc > 2 ? std::atoi(argv[2]) : 1800;
    UdpSock s, s6;
    if (!s.open(static_cast<std::uint16_t>(port), false)) { std::fprintf(stderr, "dht_node: port %d not bound\n", port); return 1; }
    const bool six = s6.open6(s.port(), Addr::v6({}, 0));   // (:: -- IPv6 only beside the IPv4 socket)
    std::printf("dht_node: on port %u for %d s%s\n", s.port(), secs, six ? " (IPv6 too)" : "");
    std::fflush(stdout);
    std::string id(20, '\0');
    for (std::size_t i = 0; i < 20; ++i) id[i] = static_cast<char>(0x5A ^ (i * 37));
    std::map<std::string, std::vector<std::string>> peers;   // infohash -> compact endpoints (6 or 18 bytes)
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(secs);
    unsigned long queries = 0;
    while (std::chrono::steady_clock::now() < end) {
        Addr src; std::string d;
        if (!s.recv(&src, &d) && !(six && s6.recv(&src, &d))) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); continue; }
        const std::uint16_t from = src.port;
        Value v;
        if (!dht::decode(d, &v) || v.kind != Value::kDict) continue;
        const Value* t = v.get("t"); const Value* y = v.get("y"); const Value* q = v.get("q"); const Value* a = v.get("a");
        if (!t || !y || y->s != "q" || !q || !a) continue;
        ++queries;
        Value r; r.kind = Value::kDict;
        auto str = [](const std::string& x) { Value o; o.kind = Value::kStr; o.s = x; return o; };
        r.dict.emplace_back("id", str(id));
        const Value* ih = a->get("info_hash");
        if (q->s == "get_peers" && ih && ih->s.size() >= 4) {
            static std::map<std::string, unsigned> asked;   // (each key's first query said once: which lookups walk here)
            if (asked[ih->s.substr(0, 4)]++ == 0)
                std::printf("dht_node: get_peers under %02x%02x%02x%02x from port %u\n", static_cast<unsigned char>(ih->s[0]), static_cast<unsigned char>(ih->s[1]),
                            static_cast<unsigned char>(ih->s[2]), static_cast<unsigned char>(ih->s[3]), from);
            std::fflush(stdout);
        }
        if (q->s == "get_peers" && ih) {
            r.dict.emplace_back("token", str("tk"));
            r.dict.emplace_back("nodes", str(""));
            if (const Value* w = a->get("want"); w && w->kind == Value::kList) r.dict.emplace_back("nodes6", str(""));
            auto it = peers.find(ih->s);
            const std::size_t fam = src.is_v4() ? 6 : 18;   // (the querier's family's values)
            Value vl; vl.kind = Value::kList;
            if (it != peers.end())
                for (const std::string& c : it->second) if (c.size() == fam) vl.list.push_back(str(c));
            if (!vl.list.empty()) r.dict.emplace_back("values", vl);
        } else if (q->s == "announce_peer" && ih) {
            const Value* ip_ = a->get("implied_port");
            const Value* pp = a->get("port");
            const std::uint16_t p = ip_ && ip_->kind == Value::kInt && ip_->i ? from : static_cast<std::uint16_t>(pp ? pp->i : from);
            const std::string c = dht::compact_peer(with_port(src, p));
            auto& v2 = peers[ih->s];
            bool have = false;
            for (const std::string& x : v2) have = have || x == c;
            if (!have) v2.push_back(c);
            char hx[9];
            std::snprintf(hx, sizeof hx, "%02x%02x%02x%02x", static_cast<unsigned char>(ih->s[0]), static_cast<unsigned char>(ih->s[1]),
                          static_cast<unsigned char>(ih->s[2]), static_cast<unsigned char>(ih->s[3]));
            std::printf("dht_node: announce %s under %s\n", addr_text(with_port(src, p)).c_str(), hx);   // (the key's first bytes: which lookup)
            std::fflush(stdout);
        } else if (q->s == "find_node") {
            r.dict.emplace_back("nodes", str(""));
        }
        Value m; m.kind = Value::kDict;
        m.dict.emplace_back("r", r);
        m.dict.emplace_back("t", *t);
        m.dict.emplace_back("y", str("r"));
        (src.is_v4() ? s : s6).send(src, dht::encode(m));
    }
    std::printf("dht_node: done (%lu queries)\n", queries);
    return 0;
}
