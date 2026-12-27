// The player's key (online M7; docs/online-plan.md 4.2 "Identity"): one Ed25519 key per install, made the first time it
// is needed, kept in the user data folder (player_key.txt, so portable mode moves it with the rest), never sent anywhere:
// only its public half and signatures leave the computer. A player is their name plus a number (2026-12-12:
// "Ben#0427", four random digits made with the key and kept in its file, so export / import carries it; shown only where
// two players with one name are seen together, and on MY PROFILE). The number is not the identity: friends, invites and
// pins go by the key's fingerprint. Two keys with one name and number in one game: the joiner takes a new number. The
// launcher's ONLINE page shows it and exports / imports the key file.
#ifndef B3NATIVE_PLAYER_KEY_H
#define B3NATIVE_PLAYER_KEY_H

#include <array>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace b3native::online {

struct PlayerKey {
    std::array<std::uint8_t, 32> seed{};   // the secret (Ed25519's seed)
    std::array<std::uint8_t, 32> pub{};    // its public key
    std::uint16_t number = kNoNumber;      // the player's number (0..9999; kNoNumber: none yet, a file from before it)
    // the short code's salt (2026-12-12: MY PROFILE's Get a new code makes a new one; all zero: none yet, made at
    // load) and STREAMER MODE (the short code never drawn on screen), both kept in the key file
    std::array<std::uint8_t, 8> code_salt{};
    bool streamer = false;
    bool invites_off = false;   // QUICK OPTIONS' INVITES Off (do-not-disturb), kept in the key file as "invites off"
    std::uint16_t max_ping = 0;  // longdist: FIND GAMES' MAX PING (0 any; 100 / 150 / 200 ms), kept as "max ping N"
    // item 8a (2026-12-22): the presence id -- friends find this player online under it (dht.h
    // presence_hash_for_id), and only they have it: it goes to a friend over the authenticated link. Kept as
    // "presenceid <hex>", made at load when missing; hidden: SHOW ME ONLINE TO FRIENDS Off ("online hidden")
    std::array<std::uint8_t, 16> presence{};
    bool hidden = false;
    static constexpr std::uint16_t kNoNumber = 0xFFFF;
};
// The time in this copy's signed hellos (the link's and the pair's: finding 1 and 9). A host takes from a player only a
// hello newer than the last it took, so the time must never go back -- not over a restart either (the review's check: a joiner
// whose clock went back, a dual boot or a time sync correcting a fast clock, was locked out of a host it had joined):
// max(the wall clock, the last + 1), never below the floor kept in its own file beside the key (hello_time.txt: never
// the key's file, which a write cut short could empty -- the review's check). What it hands out is reserved a day ahead
// (only the same player's hellos are compared: a time ahead costs nothing) and kept by the caller (to_keep: written off
// the game thread, save_hello_time) long before it is reached. Thread-safe.
class HelloClock {
public:
    static constexpr std::uint64_t kReserveMs = 24ull * 3600 * 1000;
    void start(std::uint64_t kept);   // the kept floor (0: none)
    std::uint64_t next();             // the next hello's time
    std::uint64_t to_keep();          // the floor to keep now (0: nothing new)
    void set_offset_for_tests(std::int64_t ms) { offset_ = ms; }   // (tests: a clock set back)
private:
    std::mutex m_;
    std::uint64_t last_ = 0, kept_ = 0, want_ = 0;
    std::int64_t offset_ = 0;
};

// a new random number (0..9999), none of `taken`
std::uint16_t random_number(const std::vector<std::uint16_t>& taken = {});
std::string number_text(std::uint16_t n);   // "0427"

// n bytes from the system's secure random source (getrandom / /dev/urandom, BCryptGenRandom, arc4random); false when
// it cannot give them (nothing secret is then made)
bool secure_random(void* out, std::size_t n);
bool new_code_salt(PlayerKey* k);
bool new_presence_id(PlayerKey* k);   // item 8a: a new presence id (friends who had the old one lose sight of this player)   // a new random salt (false: no random numbers)

bool make_key(PlayerKey* k);                                    // a new key from secure_random
constexpr const char* kKeyFile = "player_key.txt";
// online M7: a note the game leaves for the launcher's ONLINE page ("host-key", the address, the host's Name#TAG, the
// invite code's tag; one per line): read, shown and removed by the launcher
constexpr const char* kNoticeFile = "online_notice.txt";
std::string key_file_text(const PlayerKey& k);                  // the file's text
bool parse_key_file(const std::string& text, PlayerKey* k, std::string* why);   // checks the public half matches
// the key in `dir` (the user data folder), made and saved the first time (owner-only permissions where the system has them)
bool load_or_create_key(const std::filesystem::path& dir, PlayerKey* k, std::string* why);
bool load_key(const std::filesystem::path& dir, PlayerKey* k, std::string* why);   // only when there is one
bool save_key(const std::filesystem::path& dir, const PlayerKey& k, std::string* why);
// saves160 (L3, review P2): the launcher's key import -- the key in `dir` replaced by `k`, the one there first kept whole
// in a backup of its own, player_key-<YYYYMMDD-HHMMSS>.txt.bak (owner only, as the key; never over another backup:
// every key ever replaced stays). False (and why) when it cannot be read whole or kept: then nothing changed.
// *backup: the backup made (empty: there was no key).
bool replace_key(const std::filesystem::path& dir, const PlayerKey& k, std::string* why, std::filesystem::path* backup = nullptr,
                 std::int64_t now_unix = -1);
// saves160 (L6): a chosen key file larger than this is not one (read no further)
constexpr std::uintmax_t kMaxKeyFileBytes = 64 * 1024;
// HelloClock's floor, in its own file beside the key: 0 when there is none (or it does not read)
constexpr const char* kHelloTimeFile = "hello_time.txt";
std::uint64_t load_hello_time(const std::filesystem::path& dir);
bool save_hello_time(const std::filesystem::path& dir, std::uint64_t t);   // (never lowers it; thread-safe)
// a file written whole or not at all: a temporary file beside it, flushed to the disk (fsync), then renamed over it
// (the review's check: a power cut between the rename and the data reaching the disk could leave it empty)
bool write_file_durably(const std::filesystem::path& to, const std::string& text, bool owner_only);

// the key's tag: four Crockford base32 characters from SHA-512 of the public key (20 bits): the lobby account's (never
// shown: the player's number is shown)
std::string key_tag(const std::array<std::uint8_t, 32>& pub);
// the key's fingerprint: the first 8 bytes of SHA-512 of the public key (the invite code pins the host by it; the tag is
// its first 20 bits, so fingerprint_tag(key_fingerprint(pub)) == key_tag(pub))
using Fingerprint = std::array<std::uint8_t, 8>;
Fingerprint key_fingerprint(const std::array<std::uint8_t, 32>& pub);
std::string fingerprint_tag(const Fingerprint& f);
std::string fingerprint_hex(const Fingerprint& f);                  // 16 lower-case hex digits
bool parse_fingerprint_hex(const std::string& s, Fingerprint* f);   // false unless exactly 16 hex digits
// "Name#0427" (an empty name: "Player#0427"; no number: "Name")
std::string display_name(const std::string& name, std::uint16_t number);
// as shown on a screen (2026-12-12): the name alone, with its #number only when one of `others` in view has the same
// name (case ignored)
std::string shown_name(const std::string& name, std::uint16_t number, const std::vector<std::string>& others);
// a player name as the lobby keeps it: printable ASCII, no field separators, at most 15 characters (the game keeps persona names in 16-byte places) ("" stays "")
std::string clean_name(const std::string& name);

// The game's own EA account pages (CREATE NEW ACCOUNT) filled from the player's name and key, so the player only presses
// through them. The game's rules (func_0037E440): an account name of 4 to 16 characters not starting with a digit, a
// password of 4 to 16, an e-mail with '@' and '.' not ending with either, at least 6 long. The account is the name's
// letters and digits (up to 12; "B3" first when it would start with a digit or be empty) and the key's tag; the password
// comes from the key's secret half (the same each time, never the key itself); the e-mail is a reserved .invalid one.
struct AccountFields {
    std::string account, password, mail;
};
AccountFields account_fields(const std::string& name, const PlayerKey& k);

}  // namespace b3native::online

#endif
