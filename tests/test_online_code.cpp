// online M5 prep (src/native/online_code): invite codes -- the host's endpoints as typeable text, read back with typos caught
#include "online_code.h"
#include "test.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <random>

using namespace b3native::online;

TEST(code_for_log_hides_the_code) {   // run logs go into bug reports: a room's code shown only as a tag
    using b3native::online::code_for_log;
#ifdef _WIN32
    _putenv_s("B3NATIVE_ONLINE_LOG_CODES", "");
#else
    unsetenv("B3NATIVE_ONLINE_LOG_CODES");
#endif
    const std::string t = code_for_log("NP83-GTDE");
    CHECK(t.size() == 8 && t.rfind("tag ", 0) == 0);
    CHECK(t.find("NP83") == std::string::npos && t.find("GTDE") == std::string::npos);
    CHECK(code_for_log("NP83-GTDE") == t);                  // the same room, the same tag
    int same = 0;   // another room, another tag (16 bits: one in 65536 alike)
    for (const char* o : {"NP83-GTDF", "NP83-GTDG", "NP83-GTDH", "NP83-GTDJ"}) same += code_for_log(o) == t;
    CHECK(same <= 1);
    // the tag is keyed for the run: not the code's own hash (which gave away 16 of its 40 bits)
    std::uint32_t fnv = 2166136261u;
    for (const unsigned char c : std::string("NP83-GTDE")) fnv = (fnv ^ c) * 16777619u;
    char old[16];
    std::snprintf(old, sizeof old, "tag %04X", static_cast<unsigned>((fnv ^ (fnv >> 16)) & 0xFFFFu));
    int keyed = 0;
    for (const char* o : {"NP83-GTDE", "AB12-CD34", "ZZZZ-0000"}) {
        std::uint32_t h = 2166136261u;
        for (const unsigned char c : std::string(o)) h = (h ^ c) * 16777619u;
        char b[16];
        std::snprintf(b, sizeof b, "tag %04X", static_cast<unsigned>((h ^ (h >> 16)) & 0xFFFFu));
        keyed += code_for_log(o) != b;
    }
    CHECK(keyed >= 2);
#ifdef _WIN32
    _putenv_s("B3NATIVE_ONLINE_LOG_CODES", "1");
#else
    setenv("B3NATIVE_ONLINE_LOG_CODES", "1", 1);
#endif
    CHECK(code_for_log("NP83-GTDE") == "NP83-GTDE");        // a check's switch: the whole code
#ifdef _WIN32
    _putenv_s("B3NATIVE_ONLINE_LOG_CODES", "");
#else
    unsetenv("B3NATIVE_ONLINE_LOG_CODES");
#endif
}

TEST(invite_round_trip_and_shape) {
    InviteCode c;
    c.endpoints = {{0xC0A80114u, 47100}};   // 192.168.1.20:47100
    const std::string t = encode_invite(c);
    CHECK(t.size() == 18 && t[4] == '-' && t[9] == '-' && t[14] == '-');   // 15 symbols in groups of four
    InviteCode d;
    std::string why;
    CHECK(decode_invite(t, &d, &why) && d.kind == CodeKind::kInvite && d.endpoints.size() == 1 && d.endpoints[0] == c.endpoints[0]);
    c.endpoints.push_back({0x5DB8D822u, 51234});   // a LAN and a public address
    c.kind = CodeKind::kReply;
    const std::string t2 = encode_invite(c);
    CHECK(t2.size() == 24 + 5 && decode_invite(t2, &d, &why) && d.kind == CodeKind::kReply && d.endpoints == c.endpoints);
    // read back case-blind, without dashes, with O / I / L as 0 / 1 / 1, spaces ignored
    std::string loose;
    for (char ch : t) if (ch != '-') loose += static_cast<char>(ch == '0' ? 'o' : ch == '1' ? 'l' : (ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch));
    CHECK(decode_invite(" " + loose + " ", &d, &why) && d.endpoints[0] == c.endpoints[0]);
}

// (2026-12-23) a host's own code on another port (the launcher's, or the next block after a taken one): both endpoints
// decode to that port, never the default
TEST(own_invite_carries_its_port) {
    std::array<std::uint8_t, 8> key{1, 2, 3, 4, 5, 6, 7, 8};
    InviteCode d;
    std::string why;
    CHECK(decode_invite(invite_for(key, 0x5DB8D822u, 0xC0A80114u, 27300), &d, &why));
    CHECK(d.pinned && d.host_key == key && d.endpoints.size() == 2);
    for (const auto& e : d.endpoints) CHECK(e.port == 27300);
    CHECK(d.endpoints[0].ip == 0x5DB8D822u && d.endpoints[1].ip == 0xC0A80114u);
    CHECK(decode_invite(invite_for(key, 0, 0xC0A80114u, 47100), &d, &why) && d.endpoints.size() == 1 && d.endpoints[0].port == 47100);
    CHECK(invite_for(key, 0, 0, 27300).empty());
}

TEST(invite_typos_caught) {
    std::mt19937 rng(7);
    InviteCode c;
    c.endpoints = {{0x0A000002u, 47100}};
    const std::string t = encode_invite(c);
    const std::string alphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    int caught = 0, tried = 0;
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (t[i] == '-') continue;
        for (char a : alphabet) {
            if (a == t[i]) continue;
            std::string u = t;
            u[i] = a;
            InviteCode d;
            std::string why;
            ++tried;
            if (!decode_invite(u, &d, &why) || !(d.endpoints == c.endpoints)) ++caught;
        }
    }
    CHECK(tried == 15 * 31 && caught == tried);   // every single-character change is noticed
    InviteCode d;
    std::string why;
    CHECK(!decode_invite(t.substr(0, t.size() - 1), &d, &why) && !why.empty());   // a character short
    CHECK(!decode_invite(t + "Q", &d, &why));                                        // one too many
    CHECK(!decode_invite("HELLO-WORLD!", &d, &why) && !decode_invite("", &d, &why) && !decode_invite("UUUU-UUUU", &d, &why));
}

TEST(invite_endpoints_refused) {
    InviteCode c;
    CHECK(encode_invite(c).empty());                                  // no endpoint
    c.endpoints = {{0, 47100}};
    CHECK(encode_invite(c).empty());
    c.endpoints = {{0xE0000001u, 47100}};                             // multicast
    CHECK(encode_invite(c).empty());
    c.endpoints = {{0xC0A80114u, 0}};                                 // port 0
    CHECK(encode_invite(c).empty());
    c.endpoints.assign(5, {0xC0A80114u, 1});                          // too many
    CHECK(encode_invite(c).empty());
}

TEST(join_field_takes_a_code_or_an_address) {
    InviteCode d;
    std::string why;
    CHECK(parse_join_text("192.168.1.20", 47100, &d, &why) && d.endpoints[0] == (CodeEndpoint{0xC0A80114u, 47100}));
    CHECK(parse_join_text(" 10.0.0.5:5000 ", 47100, &d, &why) && d.endpoints[0] == (CodeEndpoint{0x0A000005u, 5000}));
    CHECK(!parse_join_text("192.168.1", 47100, &d, &why) && !why.empty());
    CHECK(!parse_join_text("224.0.0.1:47100", 47100, &d, &why));
    InviteCode c;
    c.endpoints = {{0xC0A80114u, 47100}};
    CHECK(parse_join_text(encode_invite(c), 47100, &d, &why) && d.endpoints == c.endpoints);
    CHECK(endpoint_text(c.endpoints[0]) == "192.168.1.20:47100");
}

// online M7: a code pinning the host's key (version 2): round trip, its length, every typo caught, an unpinned code
// still read, an address typed in pinning nothing
TEST(invite_pins_the_host_key) {
    InviteCode c;
    c.endpoints = {{0x0A000002u, 47100}};
    c.pinned = true;
    c.host_key = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0};
    const std::string t = encode_invite(c);
    CHECK(t.size() == 28 + 6 && t[4] == '-');   // 28 characters in groups of four
    InviteCode d;
    std::string why;
    CHECK(decode_invite(t, &d, &why) && d.pinned && d.host_key == c.host_key && d.endpoints == c.endpoints);
    const std::string alphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    int caught = 0, tried = 0;
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (t[i] == '-') continue;
        for (char a : alphabet) {
            if (a == t[i]) continue;
            std::string u = t;
            u[i] = a;
            InviteCode e;
            ++tried;
            if (!decode_invite(u, &e, &why) || !(e.endpoints == c.endpoints) || e.host_key != c.host_key || !e.pinned) ++caught;
        }
    }
    CHECK(tried == 28 * 31 && caught == tried);
    c.endpoints.push_back({0x5DB8D822u, 47100});
    CHECK(encode_invite(c).size() == 37 + 9 && decode_invite(encode_invite(c), &d, &why) && d.endpoints.size() == 2 && d.host_key == c.host_key);
    InviteCode u;
    u.endpoints = {{0x0A000002u, 47100}};
    CHECK(decode_invite(encode_invite(u), &d, &why) && !d.pinned);   // a code without the key (version 1) as before
    CHECK(parse_join_text(t, 47100, &d, &why) && d.pinned);
    CHECK(parse_join_text("10.0.0.2", 47100, &d, &why) && !d.pinned);   // an address: nothing pinned
}

// item 5 (2026-12-22): the short code is Argon2id (64 MiB, 2 passes): the same key and salt give the same code, another
// salt another; CodeWorker makes them off the caller's thread, at most kMaxQueued waiting, each once
TEST(short_code_is_argon2id_and_made_off_thread) {
    std::array<std::uint8_t, 32> pub{1, 2, 3};
    const CodeSalt s1{9}, s2{8};
    const auto t0 = std::chrono::steady_clock::now();
    const ShortCode a = short_code_of(pub, s1);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("    one short code: %.0f ms (%u KiB, %u passes)\n", ms, kCodeArgonKiB, kCodeArgonPasses);
    CHECK(a != ShortCode{} && short_code_of(pub, s1) == a && short_code_of(pub, s2) != a);
    CodeWorker w;
    ShortCode got{};
    CHECK(!w.get(pub, s1, &got));   // (queued: nothing waits)
    for (int i = 0; i < 400 && !w.get(pub, s1, &got); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(got == a && w.made() == 1);
    CHECK(w.get(pub, s1, &got) && w.made() == 1);   // (kept: not made again)
    // a flood of answers: at most kMaxQueued wait, the rest refused at once
    std::size_t full = 0;
    for (int i = 0; i < 40; ++i) {
        std::array<std::uint8_t, 32> p{static_cast<std::uint8_t>(i + 10)};
        bool f = false;
        w.get(p, s1, nullptr, &f);
        full += f;
    }
    CHECK(full >= 40 - CodeWorker::kMaxQueued);
}

TEST_MAIN("invite codes (src/native/online_code)")

// the review (2026-12-22): a code's secret -- what its DHT keys and an ask's proof come from -- is Argon2id of the code
// under a fixed salt: the same each time, another code another secret, not the code's own Argon2id (the key's), made on
// the worker's thread once and kept
TEST(code_secret_is_argon2id_of_the_code) {
    const ShortCode a{1, 2, 3, 4, 5}, b{1, 2, 3, 4, 6};
    const CodeSecret sa = code_secret_of(a);
    CHECK(sa != CodeSecret{});
    CHECK(code_secret_of(a) == sa && code_secret_of(b) != sa);
    CHECK(!std::equal(a.begin(), a.end(), sa.begin()));
    CodeWorker w;
    CodeSecret got{};
    CHECK(!w.get_secret(a, &got));   // (queued: not made on the caller's thread)
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!w.get_secret(a, &got) && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(got == sa);
    const std::size_t n = w.made();
    CHECK(w.get_secret(a, &got) && got == sa && w.made() == n);   // (kept: not made again)
    std::array<std::uint8_t, 32> pub{};
    CodeSalt salt{};
    ShortCode sc{};   // (a key's code beside it: its own job, its own result)
    while (!w.get(pub, salt, &sc) && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(sc == short_code_of(pub, salt));
}

TEST(join_field_finds_a_pasted_code) {   // (review: the code word goes on, not the line round it)
    InviteCode c;
    c.endpoints = {{0xC0A80114u, 47100}};
    const std::string code = encode_invite(c);
    InviteCode d;
    std::string word, why;
    CHECK(find_join_code(code, 47100, &d, &word, &why) && word == code && d.endpoints[0] == c.endpoints[0]);
    CHECK(find_join_code("Invite code: " + code + " (Burnout 3)", 47100, &d, &word, &why) && word == code && d.endpoints[0] == c.endpoints[0]);
    CHECK(!find_join_code("no code here at all", 47100, &d, &word, &why));
}

TEST(streamer_mode_masks_codes_in_chat) {   // (§7.3)
    InviteCode c;
    c.endpoints = {{0xC0A80114u, 47100}};
    const std::string code = encode_invite(c);
    CHECK(mask_codes("Code: " + code, "(hidden)") == "Code: (hidden)");
    CHECK(mask_codes("join me: " + code + ", quick!", "(hidden)") == "join me: (hidden), quick!");
    CHECK(mask_codes("gg well raced", "(hidden)") == "gg well raced");
    const std::string sc = short_code_text(short_code_of(std::array<std::uint8_t, 32>{7, 7, 7}, CodeSalt{}));   // (the room's "Code: XXXX-XXXX")
    CHECK(sc.size() == 9 && mask_codes("Code: " + sc, "(hidden)") == "Code: (hidden)");
    CHECK(mask_codes("", "(hidden)").empty());
}
