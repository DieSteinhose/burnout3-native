// online M7 (src/native/player_key): the player's key -- made from secure random bytes, its file (round trip, damage),
// the tag and display name, first use and reuse in a data folder
#include "player_key.h"
#include "test.h"

#include "../src/b3launcher/sign.h"

#include <filesystem>
#ifndef _WIN32
#include <unistd.h>   // geteuid
#endif
#include <fstream>
#include <sstream>

using namespace b3native::online;
namespace fs = std::filesystem;

TEST(key_made_and_signs) {
    PlayerKey a, b;
    CHECK(make_key(&a) && make_key(&b) && a.seed != b.seed && a.pub != b.pub);
    std::uint8_t sig[64];
    b3launcher::sign::ed25519_sign(a.seed.data(), "hello", 5, sig);
    CHECK(b3launcher::sign::ed25519_verify(a.pub.data(), "hello", 5, sig) && !b3launcher::sign::ed25519_verify(b.pub.data(), "hello", 5, sig));
}

TEST(key_file_round_trip_and_damage) {
    PlayerKey k;
    CHECK(make_key(&k));
    const std::string t = key_file_text(k);
    PlayerKey r;
    std::string why;
    CHECK(parse_key_file(t, &r, &why) && r.seed == k.seed && r.pub == k.pub);
    std::string bad = t;
    bad[bad.find("seed ") + 7] = bad[bad.find("seed ") + 7] == 'a' ? 'b' : 'a';   // a changed seed: its public half no longer matches
    CHECK(!parse_key_file(bad, &r, &why) && why.find("damaged") != std::string::npos);
    CHECK(!parse_key_file("hello\n", &r, &why) && why.find("not a Burnout 3") != std::string::npos);
    CHECK(!parse_key_file("burnout3-player-key 1\nseed 12\npublic 34\n", &r, &why));
}

TEST(tag_and_names) {
    PlayerKey k;
    CHECK(make_key(&k));
    const std::string t = key_tag(k.pub);
    CHECK(t.size() == 4 && t == key_tag(k.pub) && t.find_first_not_of("0123456789ABCDEFGHJKMNPQRSTVWXYZ") == std::string::npos);
    CHECK(k.number <= 9999);
    CHECK(display_name("Ben", 427) == "Ben#0427" && display_name("", 5) == "Player#0005" && display_name("Ben", PlayerKey::kNoNumber) == "Ben");
    CHECK(clean_name("  Ann=\"#%\\Lee  ") == "AnnLee" && clean_name("a very long player name indeed") == "a very long pla" && clean_name("\x01\x7F") == "");
    // tags spread: 200 keys, few the same (20 bits)
    int same = 0;
    std::string first;
    for (int i = 0; i < 200; ++i) { PlayerKey o; make_key(&o); if (key_tag(o.pub) == t) ++same; }
    CHECK(same <= 1);
}

// the player's number (2026-12-12): four random digits made with the key, kept in its file (export / import
// carries it), a file from before numbers given one once (and keeping it), a damaged number refused
TEST(number_kept_with_the_key) {
    PlayerKey k;
    CHECK(make_key(&k) && k.number <= 9999);
    const std::string text = key_file_text(k);
    CHECK(text.find("number " + number_text(k.number) + "\n") != std::string::npos);
    PlayerKey r;
    std::string why;
    CHECK(parse_key_file(text, &r, &why) && r.number == k.number && r.pub == k.pub);
    std::string old = text.substr(0, text.find("number "));   // (a file from before numbers)
    CHECK(parse_key_file(old, &r, &why) && r.number == PlayerKey::kNoNumber);
    CHECK(!parse_key_file(old + "number 12345\n", &r, &why) && !parse_key_file(old + "number 12a4\n", &r, &why));
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("b3keynum" + number_text(random_number()) + number_text(random_number()));
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    { std::ofstream f(dir / kKeyFile); f << old; }
    PlayerKey a, b;
    CHECK(load_or_create_key(dir, &a, &why) && a.number <= 9999);    // (made now)
    CHECK(load_or_create_key(dir, &b, &why) && b.number == a.number);   // (and kept: a restart)
    a.number = random_number({a.number});
    CHECK(save_key(dir, a, &why) && load_key(dir, &b, &why) && b.number == a.number);   // (a new number kept)
    std::filesystem::remove_all(dir);
    for (int i = 0; i < 50; ++i) { const std::uint16_t n = random_number({1, 2, 3}); CHECK(n <= 9999 && n != 1 && n != 2 && n != 3); }
    CHECK(number_text(7) == "0007" && number_text(9999) == "9999");
}

// the short code's salt and STREAMER MODE (2026-12-12), kept with the key; a key from before the salt has one
// made at load, and kept
TEST(code_salt_and_streamer_kept) {
    using Salt = std::array<std::uint8_t, 8>;
    PlayerKey k;
    CHECK(make_key(&k) && new_code_salt(&k) && k.code_salt != Salt{});
    const Salt first = k.code_salt;
    CHECK(new_code_salt(&k) && k.code_salt != first);   // (Get a new code: another)
    k.streamer = true;
    PlayerKey r;
    std::string why;
    CHECK(parse_key_file(key_file_text(k), &r, &why) && r.code_salt == k.code_salt && r.streamer);
    k.streamer = false;
    CHECK(parse_key_file(key_file_text(k), &r, &why) && !r.streamer && key_file_text(k).find("streamer") == std::string::npos);
    k.invites_off = true;   // (QUICK OPTIONS' INVITES Off)
    CHECK(parse_key_file(key_file_text(k), &r, &why) && r.invites_off);
    k.invites_off = false;
    CHECK(parse_key_file(key_file_text(k), &r, &why) && !r.invites_off && key_file_text(k).find("invites") == std::string::npos);
    k.max_ping = 150;   // (longdist: FIND GAMES' MAX PING)
    CHECK(parse_key_file(key_file_text(k), &r, &why) && r.max_ping == 150);
    CHECK(parse_key_file(key_file_text(k).substr(0, key_file_text(k).find("max ping")) + "max ping 175\n", &r, &why) && r.max_ping == 0);   // (not a menu value: any)
    k.max_ping = 0;
    CHECK(parse_key_file(key_file_text(k), &r, &why) && r.max_ping == 0 && key_file_text(k).find("max ping") == std::string::npos);
    std::string text = key_file_text(k);
    const std::string no_salt = text.substr(0, text.find("codesalt "));
    CHECK(parse_key_file(no_salt, &r, &why) && r.code_salt == Salt{});
    CHECK(!parse_key_file(no_salt + "codesalt 12\n", &r, &why) && !parse_key_file(no_salt + "codesalt zz00000000000000\n", &r, &why));
    const fs::path dir = fs::path("build") / "test_player_key_salt";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    { std::ofstream f(dir / kKeyFile); f << no_salt; }
    PlayerKey a, b;
    CHECK(load_or_create_key(dir, &a, &why) && a.code_salt != Salt{});   // (made now)
    CHECK(load_or_create_key(dir, &b, &why) && b.code_salt == a.code_salt);   // (and kept)
    fs::remove_all(dir, ec);
    PlayerKey n;
    CHECK(load_or_create_key(dir, &n, &why) && n.code_salt != Salt{});   // (a new key: a salt from the start)
    fs::remove_all(dir, ec);
}

TEST(key_in_the_data_folder) {
    const fs::path dir = fs::path("build") / "test_player_key_tmp";
    std::error_code ec;
    fs::remove_all(dir, ec);
    PlayerKey a, b;
    std::string why;
    CHECK(!load_key(dir, &a, &why));
    CHECK(load_or_create_key(dir, &a, &why) && fs::exists(dir / kKeyFile));
    CHECK(load_or_create_key(dir, &b, &why) && b.seed == a.seed);   // the same key the next time
#ifndef _WIN32
    const fs::perms p = fs::status(dir / kKeyFile).permissions();
    CHECK((p & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);   // the owner's only
#endif
#ifndef _WIN32
    fs::permissions(dir / kKeyFile, fs::perms::group_read | fs::perms::others_read, fs::perm_options::add);   // (as a copy may leave it)
    CHECK(load_key(dir, &b, &why) && (fs::status(dir / kKeyFile).permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
#endif
    { std::ofstream f(dir / kKeyFile, std::ios::trunc); f << "garbage\n"; }
    CHECK(!load_or_create_key(dir, &b, &why));   // a damaged key is never replaced by itself
    std::ifstream f(dir / kKeyFile);
    std::string line;
    std::getline(f, line);
    CHECK(line == "garbage");
    CHECK(save_key(dir, a, &why) && load_key(dir, &b, &why) && b.pub == a.pub);
    fs::remove_all(dir, ec);
}

// the game's own rules for its CREATE NEW ACCOUNT page (func_0037E440), as the decomp has them
static bool game_takes(const AccountFields& f) {
    const std::string& n = f.account;
    if (n.size() < 4 || n.size() > 16 || (n[0] >= '0' && n[0] <= '9')) return false;
    if (f.password.size() < 4 || f.password.size() > 16) return false;
    const std::string& m = f.mail;
    return m.size() >= 6 && m.find('.') != std::string::npos && m.find('@') != std::string::npos && m.back() != '.' && m.back() != '@';
}

TEST(account_pages_filled) {
    PlayerKey k, o;
    CHECK(make_key(&k) && make_key(&o));
    Fingerprint past{};   // (the account's tag: the fingerprint's bytes 5-7, past the short code's 40 bits)
    for (std::size_t i = 0; i + 5 < 8; ++i) past[i] = key_fingerprint(k.pub)[i + 5];
    const std::string t = fingerprint_tag(past);
    CHECK(t != key_tag(k.pub) || key_fingerprint(k.pub)[0] == past[0]);
    const AccountFields f = account_fields("Ben", k);
    CHECK(f.account == "Ben" + t && game_takes(f) && f.password.size() == 10);
    CHECK(f.mail.find("@burnout3.invalid") != std::string::npos && f.mail.compare(0, 3, "ben") == 0);
    CHECK(account_fields("Ben", k).password == f.password && account_fields("Ben", o).password != f.password);   // the key's, each time
    CHECK(f.password.find_first_not_of("0123456789abcdefghjkmnpqrstvwxyz") == std::string::npos);
    CHECK(account_fields("", k).account == "B3" + t && account_fields("2fast", k).account == "B32fast" + t);
    CHECK(account_fields("Ann Lee-Smith!", k).account == "AnnLeeSmith" + t);
    CHECK(account_fields("Supercalifragilistic", k).account == "Supercalifra" + t);
    for (const char* n : {"", "a", "9", "Ben", "a very long player name indeed", "!!!", "x=y"}) CHECK(game_takes(account_fields(n, k)));
}

// the review's check of finding 1 / 9: the hellos' clock -- never back, not over a restart: what it hands out is reserved ahead
// and kept in the key file ("hello time"); a restart with the clock an hour back starts past the kept floor
TEST(hello_clock_never_back) {
    HelloClock c;
    const std::uint64_t a = c.next(), b = c.next();
    CHECK(b > a);
    const std::uint64_t keep = c.to_keep();
    CHECK(keep >= b + HelloClock::kReserveMs / 2);
    CHECK(c.to_keep() == 0);   // (nothing new until half the reserve is used)
    // kept in its own file beside the key (never the key's), never lowered
    const fs::path dir = fs::path("build") / "test_player_key_hello";
    std::error_code ec;
    fs::remove_all(dir, ec);
    CHECK(load_hello_time(dir) == 0);   // (none yet)
    CHECK(save_hello_time(dir, keep) && load_hello_time(dir) == keep);
    CHECK(save_hello_time(dir, keep - 5) && load_hello_time(dir) == keep);
    CHECK(!fs::exists(dir / kKeyFile) && !fs::exists(dir / (std::string(kHelloTimeFile) + ".tmp")));
    HelloClock r;
    r.set_offset_for_tests(-3600000);   // (restarted, the clock an hour back)
    r.start(load_hello_time(dir));
    CHECK(r.next() > keep);
    // a damaged one reads as none (the wall clock then: no worse than before it)
    { std::ofstream f(dir / kHelloTimeFile, std::ios::trunc); f << "x"; }
    CHECK(load_hello_time(dir) == 0);
    fs::remove_all(dir, ec);
}

// the review's check: the key file is written whole or not at all -- on the disk (fsync) before it is renamed over the old
// one; owner only; no temporary file left
TEST(key_file_written_durably) {
    const fs::path dir = fs::path("build") / "test_player_key_durable";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    PlayerKey k;
    CHECK(make_key(&k) && new_code_salt(&k));
    CHECK(save_key(dir, k, nullptr));
    k.max_ping = 150;
    CHECK(save_key(dir, k, nullptr));
    PlayerKey back;
    CHECK(load_key(dir, &back, nullptr) && back.pub == k.pub && back.max_ping == 150);
    CHECK(!fs::exists(dir / (std::string(kKeyFile) + ".tmp")));
#ifndef _WIN32
    const fs::perms p = fs::status(dir / kKeyFile).permissions();
    CHECK((p & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
#endif
    CHECK(!write_file_durably(dir / "no-such-folder" / "x.txt", "x", false));   // (a write that cannot happen: false)
    fs::remove_all(dir, ec);
}

TEST(fingerprint_and_tag) {
    PlayerKey k;
    CHECK(make_key(&k));
    const Fingerprint f = key_fingerprint(k.pub);
    CHECK(fingerprint_tag(f) == key_tag(k.pub));
    Fingerprint g{};
    CHECK(parse_fingerprint_hex(fingerprint_hex(f), &g) && g == f && fingerprint_hex(f).size() == 16);
    CHECK(!parse_fingerprint_hex("12", &g) && !parse_fingerprint_hex("zz34567890abcdef", &g) && parse_fingerprint_hex("0123456789ABCDEF", &g));
}

// item 8a: the presence id and SHOW ME ONLINE kept with the key; made at load for a key that has none
TEST(presence_id_kept_with_the_key) {
    using Id = std::array<std::uint8_t, 16>;
    PlayerKey k;
    CHECK(make_key(&k) && new_presence_id(&k) && k.presence != Id{});
    const Id first = k.presence;
    CHECK(new_presence_id(&k) && k.presence != first);
    k.hidden = true;
    PlayerKey r;
    std::string why;
    CHECK(parse_key_file(key_file_text(k), &r, &why) && r.presence == k.presence && r.hidden);
    k.hidden = false;
    CHECK(parse_key_file(key_file_text(k), &r, &why) && !r.hidden && key_file_text(k).find("hidden") == std::string::npos);
    const std::string text = key_file_text(k);
    const std::string none = text.substr(0, text.find("presenceid "));
    CHECK(parse_key_file(none, &r, &why) && r.presence == Id{});
    CHECK(!parse_key_file(none + "presenceid 12\n", &r, &why));
    const fs::path dir = fs::path("build") / "test_player_key_presence";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    { std::ofstream f(dir / kKeyFile); f << none; }
    PlayerKey a, b;
    CHECK(load_or_create_key(dir, &a, &why) && a.presence != Id{});      // (made now)
    CHECK(load_or_create_key(dir, &b, &why) && b.presence == a.presence);   // (and kept)
    fs::remove_all(dir, ec);
}

// saves160 (L3, review P2): the launcher's import keeps every key it replaces, each in a stamped backup of its own (owner
// only, whole); a second import never overwrites the first one's; a key that does not read is never "kept" cut short
TEST(key_import_keeps_every_old_key) {
    const fs::path dir = fs::path("build") / "test_player_key_import";
    std::error_code ec;
    fs::remove_all(dir, ec);
    PlayerKey a, b, c, got;
    CHECK(make_key(&a) && new_code_salt(&a) && make_key(&b) && new_code_salt(&b) && make_key(&c) && new_code_salt(&c));
    std::string why;
    fs::path kept;
    CHECK(replace_key(dir, a, &why, &kept, 1793762859) && kept.empty());   // (no key before: no backup)
    fs::path k1, k2;
    CHECK(replace_key(dir, b, &why, &k1, 1793762859) && !k1.empty());
    CHECK(replace_key(dir, c, &why, &k2, 1793762859) && !k2.empty() && k1 != k2);   // (the same second: a name of its own)
    CHECK(load_key(dir, &got, &why) && got.pub == c.pub);
    auto key_in = [&](const fs::path& p) {
        std::ifstream f(p, std::ios::binary);
        std::ostringstream ss;
        ss << f.rdbuf();
        PlayerKey k;
        return parse_key_file(ss.str(), &k, &why) ? k.pub : std::array<std::uint8_t, 32>{};
    };
    CHECK(key_in(k1) == a.pub && key_in(k2) == b.pub);   // (the first backup still the first key)
    std::printf("  backups: %s, %s\n", k1.filename().string().c_str(), k2.filename().string().c_str());
#ifndef _WIN32
    for (const fs::path& p : {k1, k2}) CHECK((fs::status(p).permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
    if (::geteuid() != 0) {   // the key in use does not read: nothing replaced, no backup made
        fs::permissions(dir / kKeyFile, fs::perms::none);
        fs::path k3;
        CHECK(!replace_key(dir, a, &why, &k3, 1793762900) && k3.empty() && !why.empty());
        fs::permissions(dir / kKeyFile, fs::perms::owner_read | fs::perms::owner_write);
        CHECK(load_key(dir, &got, &why) && got.pub == c.pub);
    }
#endif
    fs::remove_all(dir, ec);
}

TEST_MAIN("player key (src/native/player_key)")
