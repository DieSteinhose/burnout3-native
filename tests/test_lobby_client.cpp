// b3-lobby's client side (src/native/lobby_client.cpp): the signed bytes as services/b3-lobby's README and its own test
// (test/lobby.test.js "the signed bytes are the documented layout") pin them, base64, the JSON, a list read
#include "lobby_client.h"
#include "../b3launcher/sign.h"
#include "test.h"

using namespace b3native::online::lobby;

TEST(announce_bytes_are_the_documented_layout) {
    Announce a;
    a.v = 1; a.compat = 3; a.port = 0x1234; a.players = 2; a.max = 6; a.joinable = true;
    a.mods = 0x00112233445566ffull; a.name = "Ab"; a.number = 0x0102; a.ts = 0x0102030405ull;
    a.pub.fill(7);
    const std::string b = announce_bytes(a);
    CHECK(b.size() == 79);
    CHECK(b.substr(0, 19) == std::string("b3lobby/1/announce\0", 19));
    const unsigned char want[] = {1, 3, 0x12, 0x34, 2, 6, 1, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0xff, 2, 0x41, 0x62, 1, 2, 0, 0, 0, 1, 2, 3, 4, 5};
    bool same = true;
    for (std::size_t i = 0; i < sizeof want; ++i) same = same && static_cast<unsigned char>(b[19 + i]) == want[i];
    CHECK(same);
    for (std::size_t i = 47; i < 79; ++i) same = same && b[i] == 7;
    CHECK(same);
    // names: 1..15 printable Latin-1 (as UTF-8 here)
    CHECK(latin1_name("Ben") == "Ben" && latin1_name("\xC3\x85ngstr\xC3\xB6m") == "\xC5ngstr\xF6m");
    CHECK(latin1_name("").empty() && latin1_name("1234567890123456").empty() && latin1_name("Tab\there").empty() && latin1_name("Snow\xE2\x98\x83").empty());
    a.name = "";
    CHECK(announce_bytes(a).empty());
}

TEST(withdraw_bytes_and_base64) {
    std::array<std::uint8_t, 32> pub{};
    pub.fill(9);
    const std::string w = withdraw_bytes(1, 1, 0x0102030405ull, pub);
    CHECK(w.size() == 19 + 2 + 8 + 32 && w.substr(0, 19) == std::string("b3lobby/1/withdraw\0", 19));
    const std::uint8_t f[] = {'f', 'o', 'o', 'b', 'a', 'r'};
    CHECK(base64(f, 1) == "Zg==" && base64(f, 2) == "Zm8=" && base64(f, 3) == "Zm9v" && base64(f, 6) == "Zm9vYmFy");
    std::array<std::uint8_t, 64> sig{};
    CHECK(base64(pub.data(), 32).size() == 44 && base64(sig.data(), 64).size() == 88);
}

TEST(signed_announce_verifies) {
    std::uint8_t seed[32], pub[32];
    for (int i = 0; i < 32; ++i) seed[i] = static_cast<std::uint8_t>(i * 7 + 1);
    b3launcher::sign::ed25519_public(seed, pub);
    Announce a;
    a.name = "Max";
    a.number = 427;
    a.ts = 1765500000;
    a.port = 47100;
    std::copy(pub, pub + 32, a.pub.begin());
    const std::string b = announce_bytes(a);
    std::array<std::uint8_t, 64> sig{};
    b3launcher::sign::ed25519_sign(seed, b.data(), b.size(), sig.data());
    CHECK(b3launcher::sign::ed25519_verify(pub, b.data(), b.size(), sig.data()));
    const std::string j = announce_json(a, sig);
    CHECK(j.find("\"name\":\"Max\"") != std::string::npos && j.find("\"mods_hash\":\"\"") != std::string::npos &&
          j.find("\"joinable\":true") != std::string::npos && json_int(j, "port", 0) == 47100 && json_int(j, "ts", 0) == 1765500000);
}

TEST(a_list_read) {
    const std::string pub = base64(std::array<std::uint8_t, 32>{1, 2, 3}.data(), 32);
    const std::string j = "{\"ttl\":150,\"games\":[{\"ip\":\"81.2.69.160\",\"port\":3658,\"pub\":\"" + pub +
                          "\",\"name\":\"Ben\",\"number\":427,\"players\":1,\"max\":6,\"mods_hash\":\"\"},"
                          "{\"ip\":\"bad\",\"port\":1,\"pub\":\"" + pub + "\"},"
                          "{\"ip\":\"81.2.69.161\",\"port\":47100,\"pub\":\"" + pub + "\",\"name\":\"\\u00c5sa\",\"mods_hash\":\"00112233445566ff\",\"extra\":[1,{\"a\":null}]}]}";
    std::vector<Listed> g;
    CHECK(parse_list(j, &g) && g.size() == 2);
    CHECK(g[0].ip == (81u << 24 | 2u << 16 | 69u << 8 | 160u) && g[0].port == 3658 && g[0].name == "Ben" && g[0].number == 427 && g[0].players == 1 &&
          g[0].max == 6 && g[0].mods == 0 && g[0].pub[0] == 1 && g[0].pub[2] == 3);
    CHECK(g[1].port == 47100 && g[1].name == "\xC3\x85sa" && g[1].mods == 0x00112233445566ffull);
    CHECK(parse_list("{\"ttl\":150,\"games\":[]}", &g) && g.empty());
    CHECK(!parse_list("<html>error 1027</html>", &g) && !parse_list("{\"error\":\"rate_limited\"}", &g));
    // (review: a hostile list -- values nested past 16, numbers out of range -- refused or skipped, never undefined)
    std::string deep = "{\"ttl\":150,\"games\":[{\"ip\":\"81.2.69.160\",\"port\":3658,\"pub\":\"" + pub + "\",\"x\":";
    for (int k = 0; k < 40; ++k) deep += "[";
    for (int k = 0; k < 40; ++k) deep += "]";
    deep += "}]}";
    CHECK(!parse_list(deep, &g));
    CHECK(!parse_list("{\"ttl\":150,\"games\":[{\"ip\":\"81.2.69.160\",\"port\":1e300,\"pub\":\"" + pub + "\"}]}", &g));
    CHECK(parse_list("{\"ttl\":150,\"games\":[{\"ip\":\"81.2.69.160\",\"port\":3658,\"players\":70000,\"pub\":\"" + pub + "\"}]}", &g) && g.empty());
    CHECK(json_string("{\"error\":\"clock\",\"server_time\":1765500123}", "error") == "clock" &&
          json_int("{\"error\":\"clock\",\"server_time\":1765500123}", "server_time", 0) == 1765500123);
}

TEST_MAIN("lobby_client (b3-lobby's client side)")
