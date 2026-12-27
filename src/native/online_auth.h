// The link's handshake (online M7; replaces the cleartext hello of M5 prep): each side brings its player key
// (player_key.h, Ed25519) and a fresh X25519 key for this session. The joiner's hello is signed with its player key; the
// host checks it, answers with its own player key and fresh X25519 key and signs the answer over the joiner's fresh key
// too, so neither can be replayed into another session. Both derive the link's session key (link_key.h LinkKey: every
// packet after is encrypted with it, ChaCha20-Poly1305) from the X25519 secret, bound to both fresh keys and both player
// keys. A party on the path sees only public keys: it cannot read the session key nor forge the other's signature.
//
//   hello  'H' 4 index(1) joiner_pub(32) joiner_eph(32) name_len(1) name(<= 15) number(2) mods(8) sig(64) padding
//          sig over "B3LINK3/hello" || bytes 1..
//   answer 'h' 4 host_pub(32) host_eph(32) joiner_eph(32) index(1) name_len(1) name(<= 15) number(2) ... sig(64)
//          sig over "B3LINK3/answer" || bytes 1..   (index: the player index the host gives this joiner, M8; 1 .. kMaxPlayerIndex)
//   key    BLAKE2b-256 keyed with the X25519 secret over "B3LINK3/key" || joiner_eph || host_eph || joiner_pub || host_pub
//          (netstack, 2026-12-13; version 2 / 3 took SHA-512's first 16 bytes as a SipHash key)
#ifndef B3NATIVE_ONLINE_AUTH_H
#define B3NATIVE_ONLINE_AUTH_H

#include "link_key.h"
#include "online_link.h"
#include "player_key.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace b3native::online {

using Key32 = std::array<std::uint8_t, 32>;

struct Ephemeral {   // a fresh X25519 key for one session
    Key32 secret{}, pub{};
    Ephemeral() = default;
    Ephemeral(const Ephemeral&) = default;
    Ephemeral& operator=(const Ephemeral&) = default;
    ~Ephemeral();   // netstack (2026-12-13): the secret wiped when a copy goes
};
bool make_ephemeral(Ephemeral* e);

struct Hello {
    unsigned index = 0;    // the joiner's player index (1..5)
    Key32 player{};        // its player key's public half
    Key32 eph{};           // its fresh X25519 key
    std::string name;      // its display name (clean_name)
    std::uint16_t number = 0;   // its number (0..9999; signed with the rest)
    std::uint64_t mods = 0;     // its online mod set (b3mod online_mod_set; 0 none): a host with another refuses it
    // finding 1 (review, 2026-12-16: a replayed signed hello re-pointed a player's table entry): when it was made (the
    // joiner's own clock, ms since 1970: compared only with the same player's earlier hellos, never another clock) and
    // the host it is for (its key's fingerprint; all zero: not known, an address typed in) -- both signed
    std::uint64_t time_ms = 0;
    Fingerprint host{};
};
// netstack (2026-12-13): a hello is padded with zeros after its signature to kHelloSize, the size of the largest answer
// (2 + 96 + 1 + 1 + 15 + 2 + 1 + 2 kMaxClash + 8 + 1 + kMaxModNames + 64 = 343), so an answer is never bigger than the
// hello that asked for it: a spoofed source cannot use a host to send it more than it sent (as 'W' is padded to kWhoSize).
// read_hello takes the padded hello only (hardening: an unpadded one would get a larger answer to an unproven source)
constexpr std::size_t kHelloSize = 360;
std::string make_hello(const PlayerKey& me, const Ephemeral& eph, unsigned index, const std::string& name, std::uint64_t mods = 0,
                       std::uint64_t time_ms = 0, const Fingerprint& host = Fingerprint{});
// a hello read and its signature checked; false for anything else. Its index is the one the joiner asks for (0: any).
bool read_hello(const std::string& d, Hello* out);

struct Answer {
    Key32 player{}, eph{};
    unsigned index = 0;   // the joiner's player index, given by the host
    std::string name;     // the host's display name (clean_name)
    std::uint16_t number = 0;   // the host's number
    // the numbers this joiner's name already has in the host's lobby when its own is one of them (another key's): the
    // joiner takes a new one (none of these) and says hello again; empty: no clash
    std::vector<std::uint16_t> clash;
    // mods (2026-12-12): the host's online mod set; index 0 with them: refused (another set: `mod_names` the host's, for
    // "This game uses different mods: ...")
    std::uint64_t mods = 0;
    std::string mod_names;
};
constexpr std::size_t kMaxClash = 16, kMaxModNames = 120;
std::string make_answer(const PlayerKey& host, const Ephemeral& eph, const Key32& joiner_eph, unsigned index, const std::string& name = "",
                        const std::vector<std::uint16_t>& clash = {}, std::uint64_t mods = 0, const std::string& mod_names = "");
// an answer read, its signature checked and its echo of this joiner's fresh key matched
bool read_answer(const std::string& d, const Key32& my_eph, Answer* out);

// online M7: an answer judged by a joiner: kTaken (signed, for this hello, by the pinned host when one is pinned);
// kInvalid (not an answer to this hello, or its signature fails: dropped without a word); kOtherHost (a valid answer from
// a host whose key is not the invite code's: not taken, and the player is told)
enum class AnswerVerdict { kTaken, kInvalid, kOtherHost, kRefusedMods };
AnswerVerdict judge_answer(const std::string& d, const Key32& my_eph, const Fingerprint* pin, Answer* out);

// The short code's probe (dht.h HostFinder): "who are you?" to an endpoint the DHT gave, before anything else is sent
// there. 'W' version nonce(16), padded to kWhoSize (the answer is no bigger: no amplification); the host's 'w' version
// key(32) nonce(16) name_len name number(2) state(1) code_salt(8) game(4) sig(64), signed over the context and its bytes:
// the key that signed it is its host's, and its key and salt give its short code (online_code.h short_code_of). game
// (public games, 2026-12-12): players, max players, flags (kGameOpen: its waiting room takes players: not started, not
// full), the online compatibility number (kOnlineCompat: copies that differ never meet), then mods(8) sysflags(4)
// n(1) params(4 each, n <= 12).
constexpr std::size_t kWhoSize = 224;   // (the answer: at most 145 + 53 bytes, the game's params with it)
constexpr std::uint8_t kOnlineCompat = 2;   // (online games' compatibility: raised when copies of two builds could not race; 2: netstack's AEAD)
struct WhoGame {
    std::uint8_t players = 0, max = 0, flags = 0, compat = kOnlineCompat;
    enum : std::uint8_t { kGameOpen = 1 };
    std::uint64_t mods = 0;           // the host's online mod set (b3mod online_mod_set: 0 none): another set never joins
    std::uint32_t sysflags = 0;       // the game's record (FIND GAMES' list shows it as the game's own row: mode, track...)
    std::vector<std::int32_t> params; // (its PARAMS numbers, 12 at most)
};
using WhoNonce = std::array<std::uint8_t, 16>;
// `me`: a friend's ping says who asks, signed (the friend then knows where the asker's router lets its packets in: the
// one way through a symmetric router); none: anonymous (the short code's probes of strangers)
// item 8b (2026-12-22): an ask for a code's host carries a proof that it knows the code -- who_proof(the code's
// secret, nonce), 8 bytes at kWhoProofAt (a flag byte, then the proof) -- so a host answers strangers who know its code,
// its friends (signed asks), and anyone while it lists a public game; a key is no longer given to whoever asks. From the
// code's secret (online_code.h code_secret_of, Argon2id), not the code: a probe seen on the wire gives the code away only
// at Argon2id's cost a try
using WhoProof = std::array<std::uint8_t, 8>;

// item 8a's relay (2026-12-22): a presence id from one joiner to another, through their host, sealed so the
// host cannot read it -- 'y' index(1) eph(32) sealed id(16 + 16 tag) sig(64), kSealedPresenceSize bytes. The sender makes
// a fresh X25519 key, seals the id to the friend's player key (as X25519: sign.h ed25519_public_to_x25519) with
// ChaCha20-Poly1305 under BLAKE2b(the shared secret, its context and both keys), and signs it with its player key: the
// friend opens it only from that sender (its key from the host's table), the host only passes on bytes. index: the
// recipient's player index on the way to the host, the sender's on the way from it.
using PresenceId = std::array<std::uint8_t, 16>;
constexpr std::size_t kSealedPresenceSize = 1 + 1 + 32 + 32 + 64;
std::string seal_presence(const PlayerKey& me, const Key32& to, unsigned index, const PresenceId& id);
bool open_presence(const PlayerKey& me, const Key32& from, const std::string& d, PresenceId* id);
constexpr std::size_t kWhoProofAt = 115;
WhoProof who_proof(const std::array<std::uint8_t, 32>& code_secret, const WhoNonce& nonce);
std::string make_who(const WhoNonce& nonce, const PlayerKey* me = nullptr, const WhoProof* proof = nullptr);
// asker: zero unless a valid signed one; proof (when given): the ask's, *has_proof whether it carries one
bool read_who(const std::string& d, WhoNonce* nonce, Key32* asker = nullptr, WhoProof* proof = nullptr, bool* has_proof = nullptr);
// state: what the answering player is doing (kWhoInLobby, kWhoHosting, kWhoRacing): FRIENDS' Online / In a game
enum : std::uint8_t { kWhoInLobby = 0, kWhoHosting = 1, kWhoRacing = 2, kWhoNotForYou = 0x80 };   // (0x80: Friends only, the asker not one)
std::string make_who_answer(const PlayerKey& host, const WhoNonce& nonce, const std::string& name, std::uint8_t state = kWhoInLobby,
                            const WhoGame& game = {});
bool read_who_answer(const std::string& d, const WhoNonce& nonce, Key32* host, std::string* name, std::uint16_t* number = nullptr,
                     std::uint8_t* state = nullptr, std::array<std::uint8_t, 8>* salt = nullptr, WhoGame* game = nullptr);

// A friend's invite (2026-12-12): 'I' version from(32) to-fingerprint(8) when(8, Unix ms) name_len name number(2)
// sig(64), signed by the inviter's key; sent from the inviter's link socket, so its source is where to join. Taken only
// for this player (its fingerprint) and, by the caller, only from a friend's key, not too old, one per friend per 10 s.
// Its shape and its signature's domain ("B3LINK2/invite", the bytes after the 'I' -- the version byte among them) are the
// same in every version from 3 on, so a copy reads and checks an invite of any version: only after its signature is the
// version compared (an invite of another version: its friend told the versions differ, never joined). A later version
// that changes the invite still sends this shape to copies of another version
constexpr unsigned kInviteShapeSince = 3;
struct Invite {
    unsigned version = 0;   // (its byte [1]: this copy's, or another -- the caller compares)
    Key32 from{};
    std::uint64_t when = 0;
    std::string name;
    std::uint16_t number = 0;
};
std::string make_invite(const PlayerKey& from, const Fingerprint& to, std::uint64_t when, const std::string& name);
bool read_invite(const std::string& d, const Fingerprint& me, Invite* out);

// twoplayer (tools/native/two_player.h, src/native/two_player_pair.h): TWO-PLAYER MODES' pairing in the hub. 'T' version
// from(32) to-fingerprint(8) when(8, Unix ms) kind(1) token(8) build(8) boot_to(1) text(8) echo(8) name_len name number(2)
// sig(64),
// signed by the sender's key, sent from its link socket (its source: where the other copy's restarted link finds it).
// kind: a joiner's request (token: its proof of the host's code, bound to its key), the host's wait (its player asked),
// its answer (token: the session's code; boot_to: the host's START AT, both copies' boot), a refusal (token's first byte:
// why) or a cancel. build: the sender's release; text: a hash of what the language settings decide (the game's text,
// the narration, the DJ's banks, the training pictures, the disc) -- both must match (the session's guest RAM holds them).
// echo: in the host's replies, the proof of the request they answer (a reply seen elsewhere is no answer to another).
struct PairMsg {
    enum Kind : std::uint8_t { kRequest = 1, kAccept = 2, kRefuse = 3, kCancel = 4, kWait = 5 };
    Key32 from{};
    std::uint64_t when = 0;
    std::uint8_t kind = kRequest;
    std::array<std::uint8_t, 8> token{};
    std::uint64_t build = 0;
    std::uint8_t boot_to = 0;
    std::uint64_t text = 0;
    std::array<std::uint8_t, 8> echo{};
    std::string name;
    std::uint16_t number = 0;
};
std::string make_pair_msg(const PlayerKey& from, const Fingerprint& to, const PairMsg& m);   // (m.from, m.number: from's)
bool read_pair_msg(const std::string& d, const Fingerprint& me, PairMsg* out);

// the session key from my fresh secret and the other side's fresh key; false for a low-order key (no secret)
bool session_key(const Ephemeral& mine, const Key32& theirs, const Key32& joiner_eph, const Key32& host_eph, const Key32& joiner_player,
                 const Key32& host_player, LinkKey* out);

}  // namespace b3native::online

#endif
