// The embedded lobby host (online phase 1, docs/online-native.md section 2): EA's Aries lobby protocol as the retail
// client speaks it, answered in-process with no network. Pure host code (no guest memory, no platform): frames in, frames
// out, so it is unit-tested against recorded transcripts (tests/test_online_lobby.cpp). The DirtySock `sess` rows
// (platform_dirtysock.cpp) feed it the game's frames and hand the replies to the game's receive buffers.
#ifndef B3NATIVE_ONLINE_LOBBY_H
#define B3NATIVE_ONLINE_LOBBY_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace b3native::online {

constexpr std::uint32_t fcc(const char (&s)[5]) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(s[0])) << 24 | static_cast<std::uint32_t>(static_cast<unsigned char>(s[1])) << 16 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(s[2])) << 8 | static_cast<std::uint32_t>(static_cast<unsigned char>(s[3]));
}
std::string fcc_text(std::uint32_t v);   // "auth", or hex for unprintable words

// One Aries frame: kind and code (four characters or numbers, big end first on the wire), a text body.
struct Frame {
    std::uint32_t kind = 0;
    std::int32_t code = 0;
    std::string body;
    std::uint32_t to = 0;   // the session the frame is for; 0: the session that sent the request
};
constexpr std::uint32_t kKindSession = 0xFFFFFFFFu;   // the session's own frames: kind -1; code -1 connected, 0xFEFEFEFE closed

// The wire form: 12-byte header (kind, code, total length, big end first) and the body.
std::string encode_frame(const Frame& f);
// The frames in a byte run (a send list's bytes); a short tail is left in `rest`
std::vector<Frame> decode_frames(const std::string& bytes, std::string* rest = nullptr);

// TagField text (EA's record format, src/libs/ea/tagfield.cpp): "NAME=value" fields divided by newlines.
struct Fields {
    std::vector<std::pair<std::string, std::string>> v;   // the values decoded (quotes removed, %XX undone)
    static Fields parse(const std::string& body);
    bool has(const std::string& name) const;
    std::string str(const std::string& name, const std::string& def = "") const;
    int num(const std::string& name, int def = 0) const;
    std::uint32_t flags(const std::string& name) const;   // TagField flags: bit k is letter k of "@ABC...XYZ0123"
};
class Record {   // a record being built, TagFieldSet* compatible
public:
    Record& str(const char* name, const std::string& v);    // quoted when it holds a space; %XX for = " : % ^ and controls
    Record& num(const char* name, int v);
    Record& addr(const char* name, std::uint32_t host_order);
    Record& token(const char* name, const char* four);
    Record& bin(const char* name, const std::string& bytes);   // "$" and the hex digits
    Record& raw(const char* name, const std::string& text);    // as given
    Record& flags(const char* name, std::uint32_t bits);      // TagFieldSetFlags' letters
    const std::string& text() const { return s_; }
private:
    std::string s_;
};

// Limits (hardening: another copy's frames are untrusted). The game's own requests stay far below them.
constexpr int kMaxPlayers = 6;                    // a game's seats (the race's arrays hold 6; the play record 8)
constexpr int kMaxRecordPlayers = 8;              // LobbyApiExtractPlayRecord's players (COUNT) ...
constexpr int kMaxRecordParts = 2;                // ... and parts (NUMPART): retail writes past them unchecked
constexpr std::size_t kMaxField = 256;            // a field's value, decoded
constexpr std::size_t kMaxName = 32;              // account, persona, game names and passwords
constexpr std::size_t kMaxRequestBody = 2048;     // a request from a game copy; longer ones are dropped
constexpr std::size_t kMaxLogBody = 512;          // a frame body as logged
constexpr char kNoPersona[] = "Player";         // a joiner's persona when neither its hello nor its game gave one
constexpr std::size_t kMaxGames = 16;             // games in the lobby (this copy's own make them: one at a time)
constexpr std::size_t kMaxIncomingBody = kMaxField * 16;   // a frame into a game copy; longer ones are dropped
// The login page's persona table (CB3OnlineLoginToLobbyPage::ForAllPersonas 0x34CD00): four rows of 16 bytes
constexpr int kPersonaRows = 4;
constexpr std::size_t kPersonaRowBytes = 16;
int clamp_size(int v, int lo);                    // a game size into [lo, kMaxPlayers] (lo at least 1)
// The row ForAllPersonas writes for the name given when `count` rows are taken: the name cut to 15 bytes; false (nothing
// written) when the table is full or the count is out of range
bool persona_row(int count, const std::string& name, std::string* row);
// A frame on its way into a game copy, rebuilt (hardening: a joiner's frames all come from another player's copy): false
// when it is to be dropped (a body over kMaxIncomingBody, a push of a kind the lobby never sends). The body is read as the
// retail TagFieldFind reads it and written again from known fields only, each parsed by its type and bounded (strings
// cut, control bytes out, addresses dotted, a name's first field only); in every kind COUNT / MINSIZE / MAXSIZE kept
// within kMaxPlayers and NUMPART within kMaxRecordParts, PERSONAS within the login page's table; the rankings' view
// replies (sviw, cate, snap: the lobby sends them empty) emptied. A body the lobby wrote comes out byte for byte.
// dropped (when given): the names of fields not passed on (unknown, again, not of their type)
bool rebuild_incoming(Frame& f, std::vector<std::string>* dropped = nullptr);
// rebuild_incoming, then a game-data message's list in ChatCallback's own form (canonical_game_data): every frame the
// lobby or the link hands to a game copy (platform_dirtysock.cpp enqueue) comes this way
// broken (a game record -- OPIDn / OPPOn rows -- with a row that repeats another's player id, or this copy's own row's, or
// another row's name as the game compares names): those rows cleared (OPID 0: the game's walk over the rows skips them),
// *broken set -- a host's record that should never be; the caller leaves the game
bool guard_incoming(Frame& f, std::vector<std::string>* dropped = nullptr, bool* broken = nullptr);
// a player name as the game compares two (strcasecmp 0x126DF0 on the 15-character copies it keeps, OPPOn / its persona):
// the first 15 bytes, ASCII letters folded. A byte over 127 is folded by retail through a table it was never meant for, so
// every such byte counts as one and the same here: names the game could take for one another always clash here
std::string game_name_key(const std::string& name);
// a player's car parameters (OPPARAMn, a joiner's USERPARAMS): rebuilt as the game writes them, exactly three numbers
// "a,b,c," (the paint in c's top byte, no more than kMaxCarPaint); see online_lobby.cpp
constexpr std::uint32_t kMaxCarPaint = 15;
std::string canonical_player_params(const std::string& t);
// The game data's list T ("n,b1,...,bn,") in the form ChatCallback's strtok reading takes it: see online_lobby.cpp
constexpr std::size_t kMaxGameDataText = 256;   // ChatCallback reads T into 0x101 bytes
std::string canonical_game_data(const std::string& t);
// A game's PARAMS in the form the client walks it (nine strtok steps: GetGameParams, ForAllGamesFound): see the .cpp
constexpr std::size_t kParamsWalked = 9, kMaxParams = 12, kMaxParamsText = 0x83;
std::string canonical_params(const std::string& t);
// A game's PARAMS values made safe for the joiner's game, which uses some as table indexes or ids (GetGameParams
// 0x337B10): the mode (number 2) indexes a 5-entry table and a string table (BuildGameOptionsText 0x311890); byte 1 of the
// flag words (numbers 3, 4) a 2-entry table; the track (lo number 0, hi number 5) and, in the Crush modes (2-4), the crash
// stage (numbers 6, 7) go to the race setup. A value outside them is replaced (mode 0, byte 0, the first known track or
// stage) and *unsafe set: a host's record that should never be -- the caller leaves the game. The track and stage lists
// are the game's own (set_params_tables); before they are set only the mode and the bytes are checked
void set_params_tables(const std::vector<std::uint64_t>& tracks, const std::vector<std::uint64_t>& stages);
std::string safe_params(const std::string& canonical, bool* unsafe);
// The port's own room settings: one word after the game's nine PARAMS numbers (its 10th: the game walks nine, the lobby
// keeps twelve), so they reach every copy in the same record as the track and laps. A word of 0 adds nothing: the
// record as the game wrote it (one that had a word: the game's nine alone)
constexpr std::uint32_t kPortEasierTakedowns = 1;   // online RACE: a slammed player crashes as easily as in Road Rage
constexpr std::uint32_t kPortKnownBits = kPortEasierTakedowns;   // (a word with any other bit -- out of range: every setting the game's own)
std::string params_with_port_word(const std::string& params, std::uint32_t word);   // (the game's nine, then the word)
std::uint32_t params_port_word(const std::string& params);                          // (0: none)
// The race's takedown rule, the same on every copy: the room's from each record of the game this copy is in (+mgm),
// latched from the first record of a game that says launched -- the record its race is set up from -- once a game
struct TakedownsLatch {
    bool room = false;           // the room's rule now (Easier)
    bool race = false;           // the rule of the race launched last
    int launched_game = -1;      // (the game whose launch was latched)
    // a record of the game this copy is in; true: the race's rule latched now
    bool on_record(int game, const std::string& params, bool launched) {
        const std::uint32_t w = params_port_word(params);
        room = (w & ~kPortKnownBits) == 0 && (w & kPortEasierTakedowns) != 0;   // (none, or out of range: Original)
        if (!launched || game == launched_game) return false;
        launched_game = game;
        race = room;
        return true;
    }
};

// `mesg` ATTR / `+msg` F bits the game uses (CGtLobbyPS2DirtySock::SendChatMessage 0x3379D0, BroadcastArbitaryMessage
// 0x338C70, ChatCallback 0x33C390)
constexpr std::uint32_t kMsgInGame = 0x80;            // to the game's players (else the room's)
constexpr std::uint32_t kMsgArbitrary = 0x8000000;    // the game's own data ("n,b1,...,bn,": NAT data, the session key)
constexpr int kMaxArbitraryBytes = 64;
// The play record's SYSFLAGS bit a game's launch sets (gsta): CGtLobbyPS2DirtySock::HasLaunched 0x338DF0
constexpr int kSysLaunched = 0x80000;                // ChatCallback's row per buffered packet

// The lobby's own addresses (a virtual network, section 2.1)
constexpr std::uint32_t kLobbyAddr = 0x0A420001u;   // 10.66.0.1
constexpr int kRedirectorPort = 21800;               // the game connects to port + 1 for a secure session
constexpr int kSlavePort = 21850;
constexpr int kBuddyPort = 21860;
constexpr std::uint32_t kPingMs = 15000;

class Lobby {
public:
    // A session was connected to (addr, port); returns the frames the session receives at once (the connected frame).
    std::vector<Frame> connect(std::uint32_t session, std::uint32_t addr, int port, const std::string& name);
    // A frame the game sent; returns the replies and pushes in order.
    std::vector<Frame> receive(std::uint32_t session, const Frame& f);
    // (a joiner's own persona list goes with its session: review, phase 2)
    void close(std::uint32_t session) { personas_.erase("#" + std::to_string(session)); sessions_.erase(session); }
    // online M7: the player's name for a session (its player key's owner: the launcher's name for this copy's own sessions,
    // a joiner's from its signed hello): its login offers it as the persona and its persona is it, whatever the game
    // chose; in a game a second player of the same name is "<name>2" (then 3, ...). Empty: the game's own choice.
    // (15 characters at most: the game keeps persona names in 16-byte places, as ForAllPersonas' table)
    // (2026-12-12) with the player's number (0..9999): a second player of one name in the lobby is "Ben#0427"
    void set_player_name(std::uint32_t session, const std::string& name, std::uint16_t number = 0xFFFF) {
        sessions_[session].player = name.substr(0, 15);
        sessions_[session].number = number;
    }
    // a joiner's session (RemoteSessions, over the link): its requests come from another player's copy, so it may do only
    // what a joiner's game does (kJoinerKinds): no game of its own here (gcre), nothing the lobby keeps for this copy
    // laddr: its player's virtual address (192.168.0.(10 + its index)), the only one its `addr` may give; 0: not known
    // who: the verified player behind it (its key's bytes; "" none): it holds one seat at most, kept for it when it joins
    // again from another session (a game closes its lobby sessions as its race launches, its seat kept)
    void set_remote(std::uint32_t session, std::uint32_t laddr = 0, const std::string& who = "") {
        sessions_[session].remote = true;
        sessions_[session].fixed_laddr = laddr;
        sessions_[session].who = who;
    }
    // the games the lobby holds at most (kMaxGames: a host's embedded lobby; a lobby server, one per player it takes)
    // the verified players (their keys' bytes) holding a seat in one of this lobby's games: the link gives them a player's
    // share of its receive queue (link_end.h set_in_game), the rest a stranger's
    std::vector<std::string> players_in_games() const {
        std::vector<std::string> v;
        for (const auto& [id, g] : games_)
            for (const Member& m : g.members)
                if (!m.who.empty()) v.push_back(m.who);
        return v;
    }
    void set_max_games(std::size_t n) { max_games_ = n; }
    // Time passes (the game's milliseconds, the epoch for `~png`'s REF): the keepalive `~png` every kPingMs on a session that
    // has sent a frame (the client renews its 60 s deadline with every frame it gets, section 1.3 step 5)
    std::vector<Frame> tick(std::uint32_t session, std::uint32_t now_ms, std::uint32_t epoch_s);
    // The text of every frame in or out, "<- auth 0 NAME=..." / "-> ...": for --online-host logging and transcripts
    std::vector<std::string> take_log();
    // the game's side of a session: is it the slave (the real lobby)?
    bool is_slave(std::uint32_t session) const;
    // How far the game got (the highest step reached), for the tour
    const std::string& stage() const { return stage_; }
    // public games: the game this lobby holds (this copy's, made by its CREATE GAME): its players, its size, whether it
    // has started; any false: none
    struct GameStatus { bool any = false; int players = 0, max = 0; bool started = false; std::string params; int sysflags = 0; };
    GameStatus hosted_game() const;   // the game this lobby hosts now: the newest not launched, else the newest
    // twoplayer: that game's seats (MAXSIZE) set by its host -- never below its players (the lobby decides a join made at the
    // same moment: then more sit there than the seats); its members and its room told. None hosted: no frames
    std::vector<Frame> set_hosted_seats(int n);
    // the host's own room settings (kPortEasierTakedowns...): put after the PARAMS of each game it makes or sets (a word
    // for a RACE game only, the mode its third number) and into the hosted game not yet launched -- its members and
    // its room told. Unchanged: no frames
    std::vector<Frame> set_port_word(std::uint32_t word);
    std::uint32_t port_word() const { return port_word_; }
    std::size_t game_count() const { return games_.size(); }
    // FIND GAMES (public games): games of other hosts shown in this lobby's room 1 list (their id kListedBase and up); a
    // join of one is not made here: take_listed_join says which (0 none) for the UI to join its host
    static constexpr int kListedBase = 1000;
    struct Listed { std::string name, host; int players = 1, max = 6; std::string params; int sysflags = 0; };
    void set_listed(const std::vector<Listed>& l);
    int take_listed_join() { const int j = listed_join_; listed_join_ = 0; return j; }

private:
    struct Session {
        bool slave = false;
        std::uint32_t addr = 0;
        int port = 0;
        std::uint32_t last_ping_ms = 0;
        bool pinged = false;
        std::string persona;   // the persona this session chose
        std::string account;   // the account it logged in with (two copies on one lobby each have their own)
        std::string player;    // online M7: the player's own name (set_player_name), the persona when set
        std::uint16_t number = 0xFFFF;   // its number (shown after the name when another player has that name)
        std::uint32_t laddr = 0;   // its own address, from its `addr` frame (host order)
        int room = 0;              // the room it moved into (0: none)
        bool buddy = false;   // the buddy server (BuddyApi: upper-case kinds) at kBuddyPort
        bool remote = false;  // a joiner's (set_remote)
        std::uint32_t fixed_laddr = 0;   // (a joiner's: its player's virtual address)
        std::string who;                 // (a joiner's: its verified player)
    };
    std::map<std::uint32_t, Session> sessions_;
    std::vector<std::string> log_;
    std::string stage_ = "none";
    std::string persona_, account_;
    std::map<std::string, std::vector<std::string>> personas_;   // by account: any account is accepted, its first persona is its name
    int next_user_ = 1;
    // games (section 2.2 steps 8-12): the lobby's, with their players
    struct Member {
        int id = 1; std::string name; std::uint32_t addr = 0xC0A8000Au; std::string param; int flag = 0; std::uint32_t session = 0;
        std::string who;   // a joiner's verified player (set_remote's identity): one seat per player, whatever its sessions
    };
    struct Game {
        int id = 0;
        std::string name, pass, params, host;
        int room = 1, minsize = 2, maxsize = 6, sysflags = 0, custflags = 0, seed = 0;
        std::uint32_t when = 0;
        std::vector<Member> members;
    };
    std::map<int, Game> games_;
    std::map<int, Game> listed_;   // (FIND GAMES: other hosts' games, shown only)
    std::vector<Frame> listed_push_;   // (their changes, for the sessions in the room: tick)
    int listed_join_ = 0;
    int next_game_ = 1;
    std::size_t max_games_ = kMaxGames;
    std::uint32_t port_word_ = 0;
    std::string with_port_word(const std::string& params) const;
    std::vector<std::size_t> data_lengths_;   // (review Q3: the game data's lengths seen, each logged once)
    std::string game_record(const Game& g, const std::string& self, bool with_self) const;
    Game* game_of(std::uint32_t session);
    Game* game_by(const Fields& in);
    void push_mgm(std::vector<Frame>& v, const Game& g);
    bool launched_not_yours(const Game& g, std::uint32_t session) const;   // (a launched game it has no seat in)
    // a player who makes a game is out of the games it holds alone (dropped); one another player is still in stays
    void leave_other_games(std::vector<Frame>& v, std::uint32_t session, int except);
    std::string who_record(const Member& m, int game_id) const;
    void to_room(std::vector<Frame>& v, int room, std::uint32_t kind, const std::string& body, std::uint32_t except = 0);
    void note(const char* dir, const Frame& f);
    bool game_data_is_own(const std::string& text, std::uint32_t session);   // its id (bytes 16..19) the sender's seat's
    void out(std::vector<Frame>& v, std::uint32_t kind, std::int32_t code, const std::string& body);
};

}  // namespace b3native::online

#endif
