// The embedded lobby host (src/native/online_lobby.cpp, online phase 1): frames in, frames out, each against the replies
// the retail client's state machine (LobbyApiUpdate, docs/online-native.md section 1.3) needs. The transcript test replays the
// order the game was seen to send them in (native_play --online-host, the onlinecfg tour).
#include "online_lobby.h"
#include "test.h"

#include <cstring>

using namespace b3native::online;

namespace {
Frame req(const char (&kind)[5], const std::string& body = "") { return Frame{fcc(kind), 0, body}; }
// ChatCallback's own reading of the game data's T (gen/native/units/GtLobbyDirtySock_0033C390.cpp): T into a 0x101-byte
// buffer, then n = atoi of a strtok'd copy, and n more steps each moving past one strtok'd item. False when a step would
// read past the text's NUL (the buffer's end and the stack after it) or n is past the 64-byte row.
bool chat_reader_ok(const std::string& t_in, int* n_out = nullptr) {
    const std::string str = t_in.substr(0, 0x100);
    std::size_t p = 0;
    auto step = [&](long* v) {
        if (p > str.size()) return false;   // (strcpy from past the NUL)
        std::string tmp = str.substr(p);
        std::size_t s = tmp.find_first_not_of(',');   // strtok: leading dividers skipped, the item's end made a NUL
        if (s != std::string::npos) { const std::size_t e = tmp.find(',', s); if (e != std::string::npos) tmp.resize(e); }
        *v = std::atol(tmp.c_str());
        p += tmp.size() + 1;
        return true;
    };
    long n = 0;
    if (!step(&n)) return false;
    if (n > kMaxArbitraryBytes) return false;
    for (long i = 0; i < n; ++i) { long v; if (!step(&v)) return false; }
    if (n_out) *n_out = static_cast<int>(n);
    return true;
}
}  // namespace

TEST(frame_wire_form) {
    Frame f{fcc("@dir"), 0, "ADDR=1.2.3.4\n"};
    const std::string w = encode_frame(f);
    CHECK(w.size() == 12 + 13);
    CHECK(w.substr(0, 4) == "@dir");
    CHECK(static_cast<unsigned char>(w[11]) == 25 && w[10] == 0);
    std::string rest;
    auto v = decode_frames(w + w.substr(0, 5), &rest);
    CHECK(v.size() == 1 && v[0].kind == fcc("@dir") && v[0].code == 0 && v[0].body == f.body);
    CHECK(rest.size() == 5);
    // a request's body ends with its NUL on the wire: dropped
    Frame g{fcc("sele"), 0, std::string("A=1\0", 4)};
    CHECK(decode_frames(encode_frame(g))[0].body == "A=1");
    // the session's own frames: kind -1, code -1 and 0xFEFEFEFE
    Frame c{kKindSession, -1, ""};
    const std::string cw = encode_frame(c);
    CHECK(static_cast<unsigned char>(cw[0]) == 0xFF && static_cast<unsigned char>(cw[7]) == 0xFF);
    CHECK(decode_frames(cw)[0].code == -1);
}

TEST(tagfield_text) {
    Record r;
    r.str("NAME", "Two Words").str("T", "a=b:c").num("N", -5).addr("ADDR", kLobbyAddr).token("CODE", "new7").bin("SKEY", std::string("\x01\xAB", 2));
    CHECK(r.text() == "NAME=\"Two Words\"\nT=a%3Db%3Ac\nN=-5\nADDR=10.66.0.1\nCODE=new7\nSKEY=$01AB\n");
    Fields f = Fields::parse(r.text());
    CHECK(f.str("NAME") == "Two Words");
    CHECK(f.str("T") == "a=b:c");
    CHECK(f.num("N") == -5);
    CHECK(f.str("ADDR") == "10.66.0.1");
    CHECK(f.has("CODE") && !f.has("NOPE") && f.num("NOPE", 7) == 7);
    // names fold to upper case, ':' divides as '=' does, one space after it is skipped
    Fields g = Fields::parse("name: x\nPass=y\n");
    CHECK(g.str("NAME") == "x" && g.str("PASS") == "y");
}

TEST(redirector_then_slave) {
    Lobby l;
    // the game connects to the redirector by name: port 21801 (21800 + 1, secure)
    auto c = l.connect(1, kLobbyAddr, kRedirectorPort + 1, "ps2burnout05.ea.com");
    CHECK(c.size() == 1 && c[0].kind == kKindSession && c[0].code == -1);
    CHECK(!l.is_slave(1));
    auto tic = l.receive(1, req("@tic", "RC4+MD5-V2"));
    CHECK(tic.size() == 1 && tic[0].kind == fcc("@tic") && tic[0].code == 0 && !tic[0].body.empty());
    auto dir = l.receive(1, req("@dir", "VERS=FLM/A1\nSKU=FLAME\nSLUS=SLUS-FLAME\nLANG=en\nFROM=\nMID=$02b300000001\n"));
    CHECK(dir.size() == 1 && dir[0].kind == fcc("@dir") && dir[0].code == 0);
    Fields d = Fields::parse(dir[0].body);
    CHECK(d.has("ADDR") && d.has("PORT") && d.has("SESS") && d.has("MASK") && !d.has("DIRECT") && !d.has("DOWN"));
    CHECK(d.str("ADDR") == "10.66.0.1" && d.num("PORT") == kSlavePort);
    CHECK(l.stage() == "dir");
    // the slave: the address and port @dir gave
    l.close(1);
    auto s = l.connect(1, kLobbyAddr, kSlavePort, "");
    CHECK(s.size() == 1 && s[0].code == -1 && l.is_slave(1));
    auto a = l.receive(1, req("addr", "ADDR=192.168.0.10\nPORT=49153\n"));
    CHECK(a.size() == 1 && a[0].kind == fcc("addr") && a[0].code == 0);
    auto k = l.receive(1, req("skey", "SKEY=$5075626c6963204b6579\n"));
    CHECK(k.size() == 1 && k[0].kind == fcc("skey") && k[0].code == 0);
    // the reply's SKEY: 16 bytes of binary (the client reads 0x10 of them)
    const std::string sk = Fields::parse(k[0].body).str("SKEY");
    CHECK(sk.size() > 2 && sk[0] == '$' && sk.size() == 1 + 32 + 0);
    auto n = l.receive(1, req("news", "NAME=7\n"));
    CHECK(n.size() == 1 && n[0].kind == fcc("news") && n[0].code == static_cast<std::int32_t>(fcc("new7")));
    CHECK(Fields::parse(n[0].body).has("TOSAC_URL") && Fields::parse(n[0].body).num("BUDDY_PORT") == kBuddyPort);
    auto e = l.receive(1, req("sele", "MYGAME=1\nGAMES=1\nROOMS=1\nUSERS=1\nMESGS=1\nSTATS=1\nRANKS=0\n"));
    CHECK(e.size() == 1 && e[0].kind == fcc("sele") && e[0].code == 0);
    CHECK(Fields::parse(e[0].body).num("STATS", -1) == 0);
    CHECK(l.stage() == "sele");
    // each frame each way is in the log, in order
    auto log = l.take_log();
    CHECK(log.size() > 10 && log[1].find("-> ") == 0);
    CHECK(l.take_log().empty());
}

TEST(account_login_persona_room) {
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    // a new account (the scrambled PASS is not read), then a login with the same name
    auto acct = l.receive(1, req("acct", "NAME=b3player\nPASS=~xx\nMAIL=a@b.c\nPMAIL=p@b.c\nBORN=19920101\nGEND=M\nDEFPER=1\nSPAM=NN\nALTS=5\n"));
    CHECK(acct.size() == 1 && acct[0].kind == fcc("acct") && acct[0].code == 0);
    CHECK(l.stage() == "acct");
    auto au = l.receive(1, req("auth", "NAME=b3player\nPASS=~yy\nTOS=1\n"));
    CHECK(au.size() == 1 && au[0].kind == fcc("auth") && au[0].code == 0);
    Fields a = Fields::parse(au[0].body);
    CHECK(a.str("NAME") == "b3player" && a.str("PERSONAS") == "b3player" && a.str("SPAM") == "NN" && a.has("MAIL") && !a.has("CPAT"));
    // any other account name is accepted too, its persona its own name
    auto au2 = l.receive(1, req("auth", "NAME=Other One\nPASS=~zz\n"));
    CHECK(Fields::parse(au2[0].body).str("PERSONAS") == "Other One");
    // a persona: the reply carries its key; the user's record, the room and its population follow
    auto pe = l.receive(1, req("pers", "PERS=b3player\n"));
    CHECK(pe.size() == 4 && pe[0].kind == fcc("pers") && pe[0].code == 0);
    CHECK(Fields::parse(pe[0].body).str("PERS") == "b3player" && Fields::parse(pe[0].body).has("LKEY"));
    CHECK(pe[1].kind == fcc("+who") && pe[2].kind == fcc("+rom") && pe[3].kind == fcc("+pop"));
    CHECK(Fields::parse(pe[1].body).str("N") == "b3player");
    CHECK(Fields::parse(pe[2].body).num("I") == 1 && Fields::parse(pe[2].body).str("N") == "Lobby");
    CHECK(l.stage() == "persona");
    // the view, then into the room
    auto sv = l.receive(1, req("sviw", "VIEW=PS2\n"));
    CHECK(sv.size() == 1 && sv[0].kind == fcc("sviw") && sv[0].code == 0);
    auto mv = l.receive(1, req("move", "IDENT=1\n"));
    CHECK(mv.size() == 3 && mv[0].kind == fcc("move") && mv[1].kind == fcc("+who") && mv[2].kind == fcc("+usr"));
    CHECK(Fields::parse(mv[1].body).num("RI") == 1 && Fields::parse(mv[1].body).str("RM") == "Lobby");
    CHECK(l.stage() == "room");
}

namespace {
// the frames of one kind (for one session, 0: any) among a reply
std::vector<Frame> of(const std::vector<Frame>& v, const char (&kind)[5], std::uint32_t to = 0xFFFFFFFFu) {
    std::vector<Frame> r;
    for (const Frame& f : v) if (f.kind == fcc(kind) && (to == 0xFFFFFFFFu || f.to == to)) r.push_back(f);
    return r;
}
}  // namespace

TEST(game_create_join_start_leave) {
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.receive(1, req("auth", "NAME=host\n"));
    l.receive(1, req("addr", "ADDR=192.168.0.10\nPORT=49153\n"));
    l.receive(1, req("pers", "PERS=host\n"));
    l.receive(1, req("move", "IDENT=1\n"));
    auto c = l.receive(1, req("gcre", "NAME=host\nPASS=\nPARAMS=1,2,3,\nMINSIZE=2\nMAXSIZE=6\nSYSFLAGS=262464\nROOM=1\n"));
    CHECK(c[0].kind == fcc("gcre") && c[0].code == 0);
    Fields r0 = Fields::parse(c[0].body);
    CHECK(r0.num("IDENT") == 1 && r0.str("NAME") == "host");
    // the creator's own user record carries G (its game), then the play record twice (+mgm, +ses), then the game to the room twice (+agm by IDENT, +gam)
    CHECK(of(c, "+who").size() == 1 && Fields::parse(of(c, "+who")[0].body).num("G") == 1 && of(c, "+who")[0].to == 1);
    CHECK(of(c, "+mgm").size() == 1 && of(c, "+ses").size() == 1 && of(c, "+agm").size() == 1 && of(c, "+gam").size() == 1);
    Fields m = Fields::parse(of(c, "+mgm")[0].body);
    CHECK(m.num("IDENT") == 1 && m.str("SELF") == "host" && m.str("HOST") == "host" && m.num("COUNT") == 1 && m.str("OPPO0") == "host");
    CHECK(m.str("PARAMS") == "1,2,3," && m.num("SYSFLAGS") == 262464 && m.num("MAXSIZE") == 6 && m.has("SEED") && m.has("ADDR0") && m.has("LADDR0"));
    CHECK(Fields::parse(of(c, "+ses")[0].body).str("SELF") == "host");
    CHECK(!Fields::parse(of(c, "+agm")[0].body).has("SELF") && !Fields::parse(of(c, "+gam")[0].body).has("SELF"));
    // the player's own parameters and the options
    auto s = l.receive(1, req("gset", "NAME=host\nUSERPARAMS=7,8\nPARAMS=9,\n"));
    CHECK(s[0].kind == fcc("gset") && s[0].code == 0);
    Fields m2 = Fields::parse(of(s, "+mgm")[0].body);
    CHECK(m2.str("OPPARAM0") == "7,8,0," && m2.str("PARAMS") == "9,");   // (the game's three numbers)
    // a second player joins: the record grows to two, each member gets its own SELF, on its own session
    l.connect(2, kLobbyAddr, kSlavePort, "");
    l.receive(2, req("addr", "ADDR=192.168.0.11\nPORT=49153\n"));
    l.receive(2, req("pers", "PERS=guest\n"));
    // it moves into the room: the host is told of it (+usr to session 1) and it of the host
    auto mv2 = l.receive(2, req("move", "IDENT=1\n"));
    CHECK(of(mv2, "+usr", 1).size() == 1 && Fields::parse(of(mv2, "+usr", 1)[0].body).str("N") == "guest" && Fields::parse(of(mv2, "+usr", 1)[0].body).str("A") == "192.168.0.11");
    bool sawhost = false;
    for (const Frame& f : of(mv2, "+usr")) sawhost |= f.to == 0 && Fields::parse(f.body).str("N") == "host" && Fields::parse(f.body).str("A") == "192.168.0.10";
    CHECK(sawhost);
    // its own records carry its own address (192.168.0.11), not the first copy's
    CHECK(of(mv2, "+who").size() == 1 && Fields::parse(of(mv2, "+who")[0].body).str("A") == "192.168.0.11");
    bool selfusr = false;
    for (const Frame& f : of(mv2, "+usr")) selfusr |= f.to == 0 && Fields::parse(f.body).str("N") == "guest" && Fields::parse(f.body).str("A") == "192.168.0.11";
    CHECK(selfusr);
    // a search finds the host's game: COUNT, then the game as a +gam
    auto gs = l.receive(2, req("gsea", "START=0\nCOUNT=8\nROOM=1\n"));
    CHECK(gs[0].kind == fcc("gsea") && Fields::parse(gs[0].body).num("COUNT") == 1 && gs.size() == 2 && gs[1].kind == fcc("+gam") && Fields::parse(gs[1].body).str("NAME") == "host");
    auto j = l.receive(2, req("gjoi", "NAME=host\nPASS=\nUSERPARAMS=5\n"));
    CHECK(j[0].kind == fcc("gjoi") && j[0].code == 0);
    CHECK(of(j, "+mgm", 1).size() == 1 && of(j, "+mgm", 2).size() == 1);
    Fields jm = Fields::parse(of(j, "+mgm", 2)[0].body);
    CHECK(jm.num("COUNT") == 2 && jm.str("SELF") == "guest" && jm.str("OPPO1") == "guest" && jm.str("OPPARAM1") == "5,0,0," && jm.str("ADDR1") == "192.168.0.11" && jm.str("ADDR0") == "192.168.0.10");
    CHECK(Fields::parse(of(j, "+mgm", 1)[0].body).str("SELF") == "host" && Fields::parse(of(j, "+who", 2)[0].body).num("G") == 1);
    auto no = l.receive(2, req("gjoi", "NAME=nobody\n"));
    CHECK(no.size() == 1 && no[0].code == static_cast<std::int32_t>(fcc("ngam")));
    // only its host starts it: a guest's gsta changes nothing
    auto gst = l.receive(2, req("gsta", "NAME=host\n"));
    CHECK(gst.size() == 1 && gst[0].kind == fcc("gsta") && l.stage() != "start");
    // the host starts it: both members hear, the record launched (SYSFLAGS 0x80000, HasLaunched's bit)
    auto st = l.receive(1, req("gsta", "NAME=host\n"));
    CHECK(st[0].kind == fcc("gsta") && st[0].code == 0 && of(st, "+mgm").size() == 2 && l.stage() == "start");
    CHECK((Fields::parse(of(st, "+mgm", 2)[0].body).num("SYSFLAGS") & kSysLaunched) != 0);
    // the host's unlock gset, from its record before the launch, keeps the bit (it is the lobby's)
    auto lc = l.receive(1, req("gset", "NAME=host\nSYSFLAGS=4096\n"));
    CHECK(Fields::parse(of(lc, "+mgm", 2)[0].body).num("SYSFLAGS") == (4096 | kSysLaunched));
    // the guest leaves (its G goes to 0, the host's record shrinks), then the host deletes it: the room is told
    auto lv = l.receive(2, req("glea", "NAME=host\n"));
    CHECK(lv[0].kind == fcc("glea") && Fields::parse(of(lv, "+who", 2)[0].body).num("G") == 0 && Fields::parse(of(lv, "+mgm")[0].body).num("COUNT") == 1);
    auto dl = l.receive(1, req("gdel", "NAME=host\n"));
    CHECK(of(dl, "+who", 1).size() == 1 && Fields::parse(of(dl, "+who", 1)[0].body).num("G") == 0);
    CHECK(of(dl, "+gam").size() == 2 && of(dl, "+gam", 1).size() == 1 && of(dl, "+gam", 2).size() == 1 && !Fields::parse(of(dl, "+gam")[0].body).has("NAME") && Fields::parse(of(dl, "+gam")[0].body).num("IDENT") == 1);   // one per session in the room
    CHECK(of(dl, "+agm").size() == 2 && !Fields::parse(of(dl, "+agm")[0].body).has("NAME"));
    // chat is echoed to the room as a broadcast; personas come and go
    // (room chat, ATTR 0x40000008 as SendChatMessage sets it: letters "C3"): to everyone in the room, the sender too, F as sent
    auto ms = l.receive(1, req("mesg", "TEXT=\"hello there\"\nATTR=C3\n"));
    CHECK(ms.size() == 3 && of(ms, "+msg", 1).size() == 1 && of(ms, "+msg", 2).size() == 1);
    CHECK(Fields::parse(ms[1].body).str("T") == "hello there" && Fields::parse(ms[1].body).flags("F") == 0x40000008u);
    CHECK(Fields::parse(ms[1].body).str("N") == "host");
    auto cp = l.receive(1, req("cper", "PERS=second\nALTS=5\n"));
    CHECK(Fields::parse(cp[0].body).str("PERS") == "second");
    l.receive(1, req("dper", "PERS=second\n"));
}

// find S: a rematch's host makes the new game without leaving the launched one (no glea), and the joiner's gjoi gives up
// her seat there: the old game held only its host. hosted_game() took the lowest id (1 player, launched) and the host's
// Start was refused. A player making a game drops the games it holds alone; hosted_game() is the newest not launched;
// twelve rematches in a row: at most two games listed (the last one goes at the next game made), never refused
TEST(rematches_bounded_and_the_hosted_one_is_the_new_one) {
    // (as the game does it: each copy's lobby session closes as the race launches, the seat kept; the rematch comes on
    //  new sessions -- the host's a local one, the joiner's a remote one of the same verified player)
    Lobby l;
    for (int round = 0; round < 12; ++round) {
        const std::uint32_t hs = 1u + 10u * static_cast<std::uint32_t>(round), js = hs + 1u;
        l.connect(hs, kLobbyAddr, kSlavePort, "");
        l.receive(hs, req("pers", "PERS=host\n"));
        l.receive(hs, req("move", "IDENT=1\n"));
        l.connect(js, kLobbyAddr, kSlavePort, "");
        l.set_remote(js, 0, "guest-key");
        l.receive(js, req("pers", "PERS=guest\n"));
        l.receive(js, req("move", "IDENT=1\n"));
        auto c = l.receive(hs, req("gcre", "NAME=host\nPASS=\nPARAMS=1,\nMINSIZE=2\nMAXSIZE=6\nSYSFLAGS=262464\nROOM=1\n"));
        CHECK(c[0].kind == fcc("gcre") && c[0].code == 0);   // (its own answer first)
        const int id = Fields::parse(c[0].body).num("IDENT");
        auto j = l.receive(js, req("gjoi", "IDENT=" + std::to_string(id) + "\nPASS=\nUSERPARAMS=5\n"));
        CHECK(j[0].kind == fcc("gjoi") && j[0].code == 0);
        CHECK(l.game_count() == 1);   // (the last game, its host's closed seat alone once the guest came over: gone)
        if (round > 0) CHECK(!of(j, "+agm").empty() && Fields::parse(of(j, "+agm").back().body).num("IDENT") == id - 1);
        const auto st = l.hosted_game();
        CHECK(st.any && st.players == 2 && !st.started);
        l.receive(hs, req("gsta", "NAME=host\n"));
        CHECK(l.hosted_game().started && l.hosted_game().players == 2);
        l.close(hs);   // (the race launches: both sessions closed, the seats kept)
        l.close(js);
    }
}

// find S, a reported case: a third player still in game 1 (on its results, or still driving) when its host makes game 2:
// game 1 is not dropped under him (nothing about it sent to him), his glea later answered, the host's own requests the
// new game's (game_of: the newest), and game 1 gone at the host's next game once nobody else is in it
TEST(a_player_still_in_the_old_game_keeps_it) {
    Lobby l;
    const char* names[3] = {"host", "ann", "max"};
    for (std::uint32_t s = 1; s <= 3; ++s) {
        l.connect(s, kLobbyAddr, kSlavePort, "");
        if (s > 1) l.set_remote(s, 0, std::string(names[s - 1]) + "-key");   // (the joiners: verified players)
        l.receive(s, req("pers", std::string("PERS=") + names[s - 1] + "\n"));
        l.receive(s, req("move", "IDENT=1\n"));
    }
    const int g1 = Fields::parse(l.receive(1, req("gcre", "NAME=host\nMAXSIZE=6\n"))[0].body).num("IDENT");
    CHECK(l.receive(2, req("gjoi", "IDENT=" + std::to_string(g1) + "\n"))[0].code == 0);
    CHECK(l.receive(3, req("gjoi", "IDENT=" + std::to_string(g1) + "\n"))[0].code == 0);
    l.receive(1, req("gsta", "NAME=host\n"));
    // (the host to the room first: game 2 while Ann and Max are still in game 1)
    auto c = l.receive(1, req("gcre", "NAME=host\nMAXSIZE=6\n"));
    CHECK(c[0].kind == fcc("gcre") && c[0].code == 0);
    const int g2 = Fields::parse(c[0].body).num("IDENT");
    bool told_g1_gone = false;   // (no removal of game 1 to anyone: an +agm / +gam with its IDENT alone)
    for (const Frame& f : c) if (Fields::parse(f.body).num("IDENT") == g1 && !Fields::parse(f.body).has("NAME")) told_g1_gone = true;
    CHECK(!told_g1_gone);
    CHECK(l.game_count() == 2);
    CHECK(l.hosted_game().players == 1 && !l.hosted_game().started);   // (game 2: only its host yet)
    CHECK(l.receive(2, req("gjoi", "IDENT=" + std::to_string(g2) + "\n"))[0].code == 0);   // (Ann comes over)
    CHECK(l.hosted_game().players == 2);
    // Max leaves game 1 later (his results closed): answered, game 1 still listed for its host
    auto lv = l.receive(3, req("glea", "IDENT=" + std::to_string(g1) + "\n"));
    CHECK(lv[0].kind == fcc("glea") && lv[0].code == 0);
    CHECK(l.game_count() == 2);
    // the host's own requests are game 2's
    auto gst = l.receive(1, req("gsta", "NAME=host\n"));
    CHECK(l.hosted_game().started && l.hosted_game().players == 2);
    // the next rematch: game 1 (the host alone in it now) goes; game 2 stays while Ann is in it
    auto c3 = l.receive(1, req("gcre", "NAME=host\nMAXSIZE=6\n"));
    CHECK(c3[0].code == 0);
    CHECK(l.game_count() == 2);   // (game 2, Ann still in it; game 3)
    CHECK(!l.hosted_game().started && l.hosted_game().players == 1);
}

// find S (online's review): a player who walks out after a race never takes his seat out of the launched game (the launch
// closed his session); that game is dropped at the gcre after a newer race has launched -- twelve rematches after Max
// left race 1: at most two games listed after each, never "full"
TEST(a_player_gone_after_a_race_leaves_no_game_behind) {
    Lobby l;
    std::uint32_t next = 1;
    auto open = [&](const char* name, const std::string& key) {
        const std::uint32_t s = next++;
        l.connect(s, kLobbyAddr, kSlavePort, "");
        if (!key.empty()) l.set_remote(s, 0, key);
        l.receive(s, req("pers", std::string("PERS=") + name + "\n"));
        l.receive(s, req("move", "IDENT=1\n"));
        return s;
    };
    for (int round = 0; round < 13; ++round) {
        const std::uint32_t hs = open("host", ""), as = open("ann", "ann-key");
        const std::uint32_t ms = round == 0 ? open("max", "max-key") : 0;   // (Max: race 1 only)
        auto c = l.receive(hs, req("gcre", "NAME=host\nMAXSIZE=6\n"));
        CHECK(c[0].kind == fcc("gcre") && c[0].code == 0);
        const int id = Fields::parse(c[0].body).num("IDENT");
        CHECK(l.receive(as, req("gjoi", "IDENT=" + std::to_string(id) + "\n"))[0].code == 0);
        if (ms) CHECK(l.receive(ms, req("gjoi", "IDENT=" + std::to_string(id) + "\n"))[0].code == 0);
        CHECK(l.game_count() <= 2);
        CHECK(l.hosted_game().players == 2 + (ms ? 1 : 0) && !l.hosted_game().started);
        l.receive(hs, req("gsta", "NAME=host\n"));
        l.close(hs);   // (the launch: every session closed, the seats kept; Max never comes back)
        l.close(as);
        if (ms) l.close(ms);
    }
}

// a launched game is never a newcomer's -- after a race somebody left, the host's old launched
// game stays (another player's seat keeps it); a player who was not in it is not shown it by move or gsea, and its
// gjoi by its id or name is refused, while the room that is open takes her. A player with a seat in it is unchanged
TEST(a_launched_game_is_not_a_newcomers) {
    Lobby l;
    std::uint32_t next = 1;
    auto open = [&](const char* name, const std::string& key) {
        const std::uint32_t s = next++;
        l.connect(s, kLobbyAddr, kSlavePort, "");
        if (!key.empty()) l.set_remote(s, 0, key);
        l.receive(s, req("pers", std::string("PERS=") + name + "\n"));
        l.receive(s, req("move", "IDENT=1\n"));
        return s;
    };
    const std::uint32_t hs = open("host", ""), as = open("ann", "ann-key"), ms = open("max", "max-key");
    auto c = l.receive(hs, req("gcre", "NAME=host\nMAXSIZE=6\n"));
    const int g1 = Fields::parse(c[0].body).num("IDENT");
    CHECK(l.receive(as, req("gjoi", "IDENT=" + std::to_string(g1) + "\n"))[0].code == 0);
    CHECK(l.receive(ms, req("gjoi", "IDENT=" + std::to_string(g1) + "\n"))[0].code == 0);
    l.receive(hs, req("gsta", "NAME=host\n"));
    l.close(hs); l.close(as); l.close(ms);   // (the launch: every session closed, the seats kept; Ann never comes back)
    // the rematch: the host's new game; Max (a seat in game 1) comes over to it
    const std::uint32_t hs2 = open("host", "");
    c = l.receive(hs2, req("gcre", "NAME=host\nMAXSIZE=6\n"));
    const int g2 = Fields::parse(c[0].body).num("IDENT");
    CHECK(g2 != g1);
    // Zoe, who was not in race 1: her room shows game 2 only
    l.connect(next, kLobbyAddr, kSlavePort, "");
    l.set_remote(next, 0, "zoe-key");
    l.receive(next, req("pers", "PERS=zoe\n"));
    const std::uint32_t zs = next++;
    const auto mv = l.receive(zs, req("move", "IDENT=1\n"));
    bool saw1 = false, saw2 = false;
    for (const Frame& f : mv)
        if (f.kind == fcc("+gam") || f.kind == fcc("+agm")) { const int id = Fields::parse(f.body).num("IDENT"); saw1 |= id == g1; saw2 |= id == g2; }
    CHECK(!saw1 && saw2);
    const auto gs = l.receive(zs, req("gsea", "COUNT=8\n"));
    bool sea1 = false;
    for (const Frame& f : gs) if (f.kind == fcc("+gam") && Fields::parse(f.body).num("IDENT") == g1) sea1 = true;
    CHECK(!sea1);
    // her join of game 1, by its id and by its name: refused; of game 2: taken
    CHECK(l.receive(zs, req("gjoi", "IDENT=" + std::to_string(g1) + "\n"))[0].code != 0);
    CHECK(l.receive(zs, req("gjoi", "NAME=host\n"))[0].code != 0);   // (game 1 keeps the name; the rematch's is "host2")
    const auto j2 = l.receive(zs, req("gjoi", "IDENT=" + std::to_string(g2) + "\n"));
    CHECK(j2[0].code == 0 && Fields::parse(j2[0].body).num("IDENT") == g2);
    // Max, who has a seat in game 1 (his verified key): a new session of his still sees and can take it again
    const std::uint32_t ms2 = open("max", "max-key");
    const auto mv2 = l.receive(ms2, req("gsea", "COUNT=8\n"));
    bool max1 = false;
    for (const Frame& f : mv2) if (f.kind == fcc("+gam") && Fields::parse(f.body).num("IDENT") == g1) max1 = true;
    CHECK(max1);
    CHECK(l.receive(ms2, req("gjoi", "IDENT=" + std::to_string(g1) + "\n"))[0].code == 0);
}

// a host's PARAMS values the joiner's game uses as indexes and ids are made safe, and the record marked
// broken (the joiner leaves): the mode (5-entry table), byte 1 of the flag words (2-entry table), the track, and the
// Crush modes' stage (the game's own lists, as set_params_tables gives them); a real game's PARAMS pass unchanged
TEST(a_hosts_params_values_are_made_safe) {
    const std::string tc = "1155813376,0,2,16842788,50331648,1743126144,-604349803,437201057,0,";   // (a real Team Crush game)
    bool unsafe = true;
    CHECK(safe_params(tc, &unsafe) == tc && !unsafe);
    CHECK(safe_params("1,0,100000000,0,0,0,0,0,0,", &unsafe) == "1,0,0,0,0,0,0,0,0," && unsafe);
    CHECK(safe_params("1,0,-1,0,0,0,0,0,0,", &unsafe) == "1,0,0,0,0,0,0,0,0," && unsafe);
    CHECK(safe_params("1,0,4,1280,256,0,0,0,0,", &unsafe) == "1,0,4,0,256,0,0,0,0," && unsafe);   // (byte 1 of 1280 is 5: 0)
    const auto id = [](long long lo, long long hi) { return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(hi)) << 32) | static_cast<std::uint32_t>(lo); };
    set_params_tables({id(1155813376, 1743126144), id(-360427520, 1347618369)}, {id(-604349803, 437201057)});
    CHECK(safe_params(tc, &unsafe) == tc && !unsafe);
    CHECK(safe_params("7,0,0,16842788,16777216,9,0,0,0,", &unsafe) == "1155813376,0,0,16842788,16777216,1743126144,0,0,0," && unsafe);   // (an unknown track)
    CHECK(safe_params("1155813376,0,3,16842788,16777216,1743126144,5,6,0,", &unsafe) == "1155813376,0,3,16842788,16777216,1743126144,-604349803,437201057,0," && unsafe);   // (an unknown stage)
    CHECK(safe_params("1155813376,0,0,16842788,16777216,1743126144,5,6,0,", &unsafe) == "1155813376,0,0,16842788,16777216,1743126144,5,6,0," && !unsafe);   // (a Race: no stage)
    // through the joiner's guard: a play record with a mode the game has not -- made safe, and broken
    Frame f{fcc("+mgm"), 0, "IDENT=1\nNAME=Ben\nPARAMS=1155813376,0,100000000,16842788,50331648,1743126144,-604349803,437201057,0,\nCOUNT=1\n", 0};
    bool broken = false;
    CHECK(guard_incoming(f, nullptr, &broken));
    CHECK(broken && Fields::parse(f.body).str("PARAMS") == "1155813376,0,0,16842788,50331648,1743126144,-604349803,437201057,0,");
    set_params_tables({}, {});
}

// a host's negative id (games, users, rooms, the rows' player ids) is bounded to 0 as it comes in --
// INT_MIN hashed to a bucket before the client's table, and emptying the table then never ended
TEST(a_hosts_negative_ids_are_bounded) {
    Frame f{fcc("+gam"), 0, "IDENT=-2147483648\nNAME=x\n", 0};
    CHECK(rebuild_incoming(f));
    CHECK(Fields::parse(f.body).num("IDENT") == 0);
    Frame u{fcc("+who"), 0, "I=-5\nN=Ben\nRI=-1\nG=-7\n", 0};
    CHECK(rebuild_incoming(u));
    const Fields fu = Fields::parse(u.body);
    CHECK(fu.num("I") == 0 && fu.num("RI") == 0 && fu.num("G") == 0);
    Frame m{fcc("+mgm"), 0, "IDENT=3\nROOM=-2\nOPID0=-9\nOPPO0=Ann\nCOUNT=1\n", 0};
    CHECK(rebuild_incoming(m));
    const Fields fm = Fields::parse(m.body);
    CHECK(fm.num("ROOM") == 0 && fm.num("OPID0") == 0 && fm.num("IDENT") == 3);
}

// a joiner's persona with a control byte or a NUL beside the host's own name -- the lobby made it
// unique by the bytes, every joiner's guard stripped them and saw two rows named Ben, and left the game. Now its name is
// the printable one, made unique against Ben, and the game's record reaches a joiner unbroken
TEST(a_persona_with_control_bytes_is_one_name_with_the_joiners) {
    for (const char* bad : {"PERS=Be%01n\n", "PERS=Be%00n\n"}) {
        Lobby l;
        l.connect(1, kLobbyAddr, kSlavePort, "");
        l.receive(1, req("pers", "PERS=Ben\n"));
        l.receive(1, req("move", "IDENT=1\n"));
        auto c = l.receive(1, req("gcre", "NAME=Ben\nMAXSIZE=6\n"));
        const int id = Fields::parse(c[0].body).num("IDENT");
        l.connect(2, kLobbyAddr, kSlavePort, "");
        l.set_remote(2, 0, "bad-key");
        l.receive(2, req("pers", bad));
        l.receive(2, req("move", "IDENT=1\n"));
        const auto j = l.receive(2, req("gjoi", "IDENT=" + std::to_string(id) + "\n"));
        CHECK(j[0].code == 0);
        bool any = false;
        for (Frame f : of(j, "+mgm")) {   // (each member's copy of the play record, as a joiner's guard takes it)
            any = true;
            bool broken = false;
            CHECK(guard_incoming(f, nullptr, &broken) && !broken);
        }
        CHECK(any);
    }
}

// find S, the other half alone: an old launched game still listed beside the new one, hosted_game() is the new one
TEST(the_hosted_game_is_the_newest_not_launched) {
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.receive(1, req("auth", "NAME=host\n"));
    l.receive(1, req("pers", "PERS=host\n"));
    l.receive(1, req("move", "IDENT=1\n"));
    l.connect(3, kLobbyAddr, kSlavePort, "");
    l.receive(3, req("pers", "PERS=other\n"));
    l.receive(3, req("move", "IDENT=1\n"));
    // (another session's launched game first: the lowest id, as the rematch's game 1 was)
    l.receive(3, req("gcre", "NAME=old\nMAXSIZE=6\n"));
    l.receive(3, req("gsta", "NAME=old\n"));
    l.receive(1, req("gcre", "NAME=new\nMAXSIZE=6\n"));
    CHECK(l.game_count() == 2);
    const auto st = l.hosted_game();
    CHECK(st.any && !st.started && st.players == 1);
}

TEST(buddy_server) {
    Lobby l;
    l.connect(2, kLobbyAddr, kBuddyPort, "10.66.0.1");
    auto au = l.receive(2, req("AUTH", "PROD=Burnout3\nVERS=1.0\nPRES=BURNOUT3\nUSER=/CSO\nLKEY=B3PORTLKEY\n"));
    CHECK(au.size() == 1 && au[0].kind == fcc("AUTH") && au[0].code == 0);
    CHECK(l.stage() == "buddy");
    auto rg = l.receive(2, req("RGET", "LRSC=CSO\nLIST=I\nPRES=Y\nPEND=Y\nID=2\n"));
    CHECK(rg.size() == 1 && rg[0].kind == fcc("RGET"));
    CHECK(Fields::parse(rg[0].body).num("ID") == 2 && Fields::parse(rg[0].body).num("SIZE", -1) == 0);
    auto ps = l.receive(2, req("PSET", "SHOW=CHAT\n"));
    CHECK(ps.size() == 1 && ps[0].kind == fcc("PSET") && ps[0].code == 0);
    // the buddy server's keepalive is PING, the lobby's ~png
    l.tick(2, 0, 1);
    auto pg = l.tick(2, kPingMs, 2);
    CHECK(pg.size() == 1 && pg[0].kind == fcc("PING"));
}

TEST(buddy_disc_and_png_are_not_answered) {
    Lobby l;
    l.connect(2, kLobbyAddr, 21860, "");
    CHECK(l.receive(2, req("DISC")).empty());
    CHECK(l.receive(2, req("~png", "REF=1\n")).empty());
}

TEST(keepalive_png) {
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    CHECK(l.tick(1, 1000, 1700000000).empty());          // the first tick starts the clock
    CHECK(l.tick(1, 1000 + kPingMs - 1, 1700000014).empty());
    auto p = l.tick(1, 1000 + kPingMs, 1700000015);
    CHECK(p.size() == 1 && p[0].kind == fcc("~png") && p[0].code == 0);
    CHECK(Fields::parse(p[0].body).num("REF") == 1700000015);   // a plain number: TagFieldGetEpoch takes it as seconds
    CHECK(l.tick(1, 1000 + kPingMs + 5, 1700000020).empty());
    CHECK(l.tick(9, 99999999, 1).empty());                // no such session
}

TEST(unknown_requests_get_an_empty_ok_and_a_log_note) {
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.take_log();
    auto r = l.receive(1, req("xyzz", "A=1\n"));
    CHECK(r.size() == 1 && r[0].kind == fcc("xyzz") && r[0].code == 0 && r[0].body.empty());
    bool noted = false;
    for (auto& s : l.take_log()) noted |= s.find("no answer for: xyzz") != std::string::npos;
    CHECK(noted);
}

TEST(hardening_limits) {
    // the guard on frames into a game copy: play records' COUNT / NUMPART clamped to the client's 8 players and 2 parts
    Frame m{fcc("+mgm"), 0, "IDENT=1\nNAME=x\nCOUNT=200\nNUMPART=9\nOPPO0=a\n"};
    CHECK(guard_incoming(m));
    Fields mf = Fields::parse(m.body);
    CHECK(mf.num("COUNT") == kMaxPlayers && mf.num("NUMPART") == 2 && mf.str("OPPO0") == "a" && mf.str("NAME") == "x");
    Frame neg{fcc("gjoi"), 0, "COUNT=-5\nNUMPART=1\n"};
    CHECK(guard_incoming(neg) && Fields::parse(neg.body).num("COUNT") == 0 && Fields::parse(neg.body).num("NUMPART") == 1);
    Frame room{fcc("move"), 0, "COUNT=40\n"};   // every kind: COUNT within the seats (S3)
    CHECK(guard_incoming(room) && room.body == "COUNT=" + std::to_string(kMaxPlayers) + "\n");
    Frame part{fcc("+who"), 0, "I=1\nNUMPART=9\nMAXSIZE=99\nMINSIZE=-4\n"};
    CHECK(guard_incoming(part) && part.body == "I=1\nNUMPART=2\nMAXSIZE=6\nMINSIZE=1\n");
    // counts the client prints with "%d" into 4-byte places: a room's and a user's T, the room counts' Z (0..999)
    Frame rom{fcc("+rom"), 0, "I=1\nN=Lobby\nT=2147483647\nL=6\n"};
    CHECK(guard_incoming(rom) && Fields::parse(rom.body).num("T") == 999 && Fields::parse(rom.body).str("N") == "Lobby");
    Frame pop{fcc("+pop"), 0, "Z=1:99999,-5:3,x,\n"};
    CHECK(guard_incoming(pop) && Fields::parse(pop.body).str("Z") == "1:999,0:3,");
    Frame okpop{fcc("+pop"), 0, Record().str("Z", "1:1,").text()};
    const std::string okbody = okpop.body;
    CHECK(guard_incoming(okpop) && okpop.body == okbody);
    // the rankings' views: the lobby sends them empty, so whatever a copy puts there is not passed on (statbook's N)
    Frame view{fcc("sviw"), 0, "N=-7\nNAMES=a,b\n"};
    std::vector<std::string> gone;
    CHECK(guard_incoming(view, &gone) && view.body.empty() && gone.size() == 1);
    Frame big{fcc("+msg"), 0, std::string(kMaxField * 16 + 1, 'A')};
    CHECK(!guard_incoming(big));
    // field values are capped as they are read
    CHECK(Fields::parse("NAME=" + std::string(9000, 'n') + "\n").str("NAME").size() == kMaxField);
    CHECK(clamp_size(100, 1) == kMaxPlayers && clamp_size(-3, 1) == 1 && clamp_size(1, 3) == 3);

    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.receive(1, req("auth", "NAME=" + std::string(100, 'h') + "\n"));
    l.receive(1, req("pers", "PERS=host\n"));
    // a request longer than any the game sends: dropped unanswered, and logged as such
    l.take_log();
    CHECK(l.receive(1, req("gcre", "NAME=" + std::string(kMaxRequestBody, 'g') + "\n")).empty());
    bool noted = false;
    for (const std::string& t : l.take_log()) noted |= t.find("dropped") != std::string::npos;
    CHECK(noted);
    // names capped; sizes clamped into [1, kMaxPlayers]
    auto c = l.receive(1, req("gcre", "NAME=" + std::string(60, 'g') + "\nMAXSIZE=99\nMINSIZE=50\n"));
    CHECK(c[0].code == 0 && Fields::parse(c[0].body).str("NAME").size() == kMaxName);
    const std::string gname(kMaxName, 'g');
    Fields mg = Fields::parse(of(c, "+mgm")[0].body);
    CHECK(mg.num("MAXSIZE") == kMaxPlayers && mg.num("MINSIZE") == kMaxPlayers);
    // a member that is not the host cannot change the game's options; a repeated join takes no second seat
    l.connect(2, kLobbyAddr, kSlavePort, "");
    l.receive(2, req("pers", "PERS=guest\n"));
    CHECK(l.receive(2, req("gjoi", "NAME=" + gname + "\n"))[0].code == 0);
    auto again = l.receive(2, req("gjoi", "NAME=" + gname + "\n"));
    CHECK(again[0].code == 0 && Fields::parse(of(again, "+mgm")[0].body).num("COUNT") == 2);
    auto gs = l.receive(2, req("gset", "MAXSIZE=2\nPARAMS=evil\n"));
    Fields after = Fields::parse(of(gs, "+mgm")[0].body);
    CHECK(after.num("MAXSIZE") == kMaxPlayers && after.str("PARAMS") != "evil");
    // the host may lower it, never below the players already in
    auto hs = l.receive(1, req("gset", "MAXSIZE=1\n"));
    CHECK(Fields::parse(of(hs, "+mgm")[0].body).num("MAXSIZE") == 2);
    // logged bodies are printable text only
    l.take_log();
    l.receive(1, req("sviw", std::string("VIEW=\x1b[2J\x07PS2\n")));
    bool clean = false;
    for (const std::string& t : l.take_log()) clean |= t.find('\x1b') == std::string::npos && t.find("\\x1B[2J") != std::string::npos;
    CHECK(clean);
}

TEST(game_messages_and_flags) {
    // TagField flags are letters: bit k is "@ABC...Z0123"[k] (0x8004080, BroadcastArbitaryMessage's: "GN0")
    CHECK(Record().flags("F", 0x8004080u).text() == "F=GN0\n" && Fields::parse("F=GN0\n").flags("F") == 0x8004080u);
    CHECK(Fields::parse("F=4\n").flags("F") == 0);   // a digit outside the table: no flags (TagFieldGetFlags)
    Lobby l;
    for (std::uint32_t s = 1; s <= 3; ++s) {
        l.connect(s, kLobbyAddr, kSlavePort, "");
        l.receive(s, req("pers", s == 1 ? "PERS=host\n" : s == 2 ? "PERS=guest\n" : "PERS=other\n"));
        l.receive(s, req("move", "IDENT=1\n"));
    }
    l.receive(1, req("gcre", "NAME=g\nMAXSIZE=6\n"));
    l.receive(2, req("gjoi", "NAME=g\n"));
    // the game's own data (NAT data, the key) to the game's other players only: not the sender, not the room
    auto a = l.receive(1, req("mesg", "TEXT=3,1,2,3,\nATTR=GN0\n"));
    CHECK(of(a, "+msg").size() == 1 && of(a, "+msg", 2).size() == 1);
    Fields af = Fields::parse(of(a, "+msg", 2)[0].body);
    CHECK(af.str("N") == "host" && af.str("T") == "3,1,2,3," && af.flags("F") == 0x8004080u);
    // in-game chat (0x40000088: "C3" plus bit 7 "G"): to the game's players, the sender too
    auto c = l.receive(2, req("mesg", "TEXT=hi\nATTR=CG3\n"));
    CHECK(of(c, "+msg").size() == 2 && of(c, "+msg", 1).size() == 1 && of(c, "+msg", 3).empty());
    // the guard: a game-data message's count is cut to what it holds and to ChatCallback's 64-byte row
    Frame big{fcc("+msg"), 0, Record().str("N", "x").str("T", "200,1,2,").flags("F", kMsgArbitrary).text()};
    CHECK(guard_incoming(big) && Fields::parse(big.body).str("T") == "2,1,2,");
    std::string many = "100,";
    for (int i = 0; i < 100; ++i) many += "7,";
    Frame lots{fcc("+msg"), 0, Record().str("N", "x").str("T", many).flags("F", kMsgArbitrary).text()};
    CHECK(guard_incoming(lots) && Fields::parse(lots.body).str("T").rfind("64,", 0) == 0);
    // S1: a run of commas is one divider to ChatCallback's strtok -- "64," and 63 commas is no 64 items: rewritten
    Frame commas{fcc("+msg"), 0, Record().str("N", "x").str("T", "64," + std::string(63, ',')).flags("F", kMsgArbitrary).text()};
    CHECK(!chat_reader_ok(Fields::parse(commas.body).str("T")));   // (as it came: the reader walks past the text)
    CHECK(guard_incoming(commas) && Fields::parse(commas.body).str("T") == "0," && chat_reader_ok(Fields::parse(commas.body).str("T")));
    Frame gaps{fcc("+msg"), 0, Record().str("N", "x").str("T", "3,,1,,,2,300,-1,").flags("F", kMsgArbitrary).text()};
    CHECK(guard_incoming(gaps) && Fields::parse(gaps.body).str("T") == "3,1,2,44,");   // (the numbers kept, each as a byte)
    std::string wide = "64,";
    for (int i = 0; i < 64; ++i) wide += "255,";   // (64 of them: 259 characters, past the reader's 256)
    Frame longest{fcc("+msg"), 0, Record().str("N", "x").str("T", wide).flags("F", kMsgArbitrary).text()};
    int got_n = 0;
    CHECK(guard_incoming(longest) && Fields::parse(longest.body).str("T").size() <= kMaxGameDataText &&
          chat_reader_ok(Fields::parse(longest.body).str("T"), &got_n) && got_n > 0);
    Frame chat{fcc("+msg"), 0, Record().str("N", "x").str("T", "200,1,").flags("F", 0x40000008u).text()};
    const std::string before = chat.body;
    CHECK(guard_incoming(chat) && chat.body == before);   // chat text is left alone
}

// online M7: the players' own names (set_player_name): the login offers it first, the persona is it whatever the game
// chose, and a second player of one name in a game is "<name>2"
TEST(player_names) {
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.set_player_name(1, "Ben");
    l.receive(1, req("addr", "ADDR=192.168.0.10\nPORT=49152\n"));
    auto a = l.receive(1, req("auth", "NAME=typedacct\nPASS=x\n"));
    CHECK(Fields::parse(a[0].body).str("PERSONAS").compare(0, 4, "Ben,") == 0 && Fields::parse(a[0].body).str("NAME") == "typedacct");
    auto p = l.receive(1, req("pers", "PERS=typedacct\n"));
    CHECK(Fields::parse(p[0].body).str("PERS") == "Ben");
    l.receive(1, req("move", "IDENT=1\n"));
    auto c = l.receive(1, req("gcre", "NAME=g1\nPARAMS=1,\nMAXSIZE=6\nMINSIZE=2\nSYSFLAGS=262464\nROOM=1\n"));
    CHECK(Fields::parse(of(c, "+mgm")[0].body).str("OPPO0") == "Ben");
    // another player also called Ben joins: Ben#5831 (its number; owner, 2026-12-12) in this lobby
    l.connect(2, kLobbyAddr, kSlavePort, "");
    l.set_player_name(2, "Ben", 5831);
    l.receive(2, req("addr", "ADDR=192.168.0.11\nPORT=49153\n"));
    CHECK(Fields::parse(l.receive(2, req("pers", "PERS=other\n"))[0].body).str("PERS") == "Ben#5831");   // one Ben in the lobby
    auto mv = l.receive(2, req("move", "IDENT=1\n"));
    bool both = false;   // the room lists Ben and Ben2: two users the game can tell apart
    for (const Frame& f : of(mv, "+usr")) both |= Fields::parse(f.body).str("N") == "Ben";
    CHECK(both);
    auto j = l.receive(2, req("gjoi", "NAME=g1\nPASS=\nUSERPARAMS=5\n"));
    const Fields m = Fields::parse(of(j, "+mgm", 2)[0].body);
    CHECK(m.num("COUNT") == 2 && m.str("OPPO0") == "Ben" && m.str("OPPO1") == "Ben#5831");
    // a third Ben with no number known: Ben2 (as before numbers)
    l.connect(6, kLobbyAddr, kSlavePort, "");
    l.set_player_name(6, "Ben");
    CHECK(Fields::parse(l.receive(6, req("pers", "PERS=x\n"))[0].body).str("PERS") == "Ben2");
    // a long name: 15 characters; its duplicate within 15 too
    l.connect(4, kLobbyAddr, kSlavePort, "");
    l.set_player_name(4, "Abcdefghijklmnop");
    CHECK(Fields::parse(l.receive(4, req("pers", "PERS=x\n"))[0].body).str("PERS") == "Abcdefghijklmno");
    // the login lists at most the four names the game reads
    l.connect(5, kLobbyAddr, kSlavePort, "");
    l.set_player_name(5, "Me");
    l.receive(5, req("auth", "NAME=acc5\n"));
    for (const char* p : {"p1", "p2", "p3", "p4", "p5"}) l.receive(5, req("cper", std::string("PERS=") + p + "\n"));
    CHECK(Fields::parse(l.receive(5, req("auth", "NAME=acc5\n"))[0].body).str("PERSONAS") == "Me,acc5,p1,p2");
    // a session with no player name: the game's own choice, as before
    l.connect(3, kLobbyAddr, kSlavePort, "");
    auto p3 = l.receive(3, req("pers", "PERS=guest\n"));
    CHECK(Fields::parse(p3[0].body).str("PERS") == "guest");
    // a long name with a number: within 15 (session 4 has this name)
    l.connect(8, kLobbyAddr, kSlavePort, "");
    l.set_player_name(8, "Abcdefghijklmno", 43);
    CHECK(Fields::parse(l.receive(8, req("pers", "PERS=x\n"))[0].body).str("PERS") == "Abcdefghij#0043");
}

// the records page's category request: "unknown view" (an empty answer left the game's page waiting for good)
// a player who comes into the room after a game was made hears of it (the game list's rows): +agm and +gam on its move
TEST(late_comer_sees_the_rooms_games) {
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.set_player_name(1, "Ben");
    l.receive(1, req("addr", "ADDR=192.168.0.10\nPORT=49152\n"));
    l.receive(1, req("pers", "PERS=Ben\n"));
    l.receive(1, req("move", "IDENT=1\n"));
    l.receive(1, req("gcre", "NAME=Ben\nPARAMS=1,\nMAXSIZE=6\nMINSIZE=2\nSYSFLAGS=262464\nROOM=1\n"));
    l.connect(2, kLobbyAddr, kSlavePort, "");
    l.set_player_name(2, "Ann");
    l.receive(2, req("addr", "ADDR=192.168.0.11\nPORT=49153\n"));
    l.receive(2, req("pers", "PERS=Ann\n"));
    auto mv = l.receive(2, req("move", "IDENT=1\n"));
    CHECK(!of(mv, "+agm").empty() && !of(mv, "+gam").empty() && Fields::parse(of(mv, "+gam")[0].body).str("NAME") == "Ben");
}

TEST(rankings_unknown_view) {
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    auto c = l.receive(1, req("cate", "VIEW=PS2.en\n"));
    CHECK(c.size() == 1 && c[0].kind == fcc("cate") && c[0].code == static_cast<int>(fcc("uviw")));
}

// FIND GAMES (public games): other hosts' games in this lobby's room list (and its search), their seats; a join of one is
// not made here (no reply, no seat): the UI joins its host (take_listed_join)
TEST(listed_games_shown_join_handed_over) {
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.receive(1, req("pers", "PERS=me\n"));
    l.set_listed({{"Ann", "Ann", 2, 6}, {"Bob", "Bob", 1, 4}});
    auto m = l.receive(1, req("move", "IDENT=1\n"));
    CHECK(of(m, "+gam").size() == 2);
    Fields g0 = Fields::parse(of(m, "+gam")[0].body);
    CHECK(g0.num("IDENT") == Lobby::kListedBase && g0.str("NAME") == "Ann" && g0.num("COUNT") == 2 && g0.num("MAXSIZE") == 6 && g0.str("OPPO0") == "Ann");
    auto s = l.receive(1, req("gsea", "START=0\nCOUNT=500\n"));
    CHECK(of(s, "+gam").size() == 2);
    auto j = l.receive(1, req("gjoi", "IDENT=1001\n"));
    CHECK(j.empty() && l.take_listed_join() == 1001 && l.take_listed_join() == 0);
    CHECK(l.receive(1, req("gjoi", "NAME=\"Ann\"\nPASS=\nUSERPARAMS=0,0,0,\n")).empty() && l.take_listed_join() == Lobby::kListedBase);   // (the game list's form)
    CHECK(!l.hosted_game().any);   // (none of its own)
    // (the list's live parts: drawn as "Ben 9ms", picked when the list says "Ben 10ms MODDED": the same game)
    l.set_listed({{"Ben 10ms MODDED", "Ben", 1, 6}});
    CHECK(l.receive(1, req("gjoi", "NAME=\"Ben 9ms MODDED\"\nPASS=\nUSERPARAMS=0,0,0,\n")).empty() && l.take_listed_join() == Lobby::kListedBase);
    CHECK(l.receive(1, req("gjoi", "NAME=\"Ben 9ms\"\nPASS=\nUSERPARAMS=0,0,0,\n")).empty() && l.take_listed_join() == Lobby::kListedBase);
    l.set_listed({});
    CHECK(of(l.receive(1, req("move", "IDENT=1\n")), "+gam").empty());
}

// ---- the rebuild of frames into a game copy (rebuild_incoming): what the retail client reads from the rebuilt body

namespace {
// The retail reader as src/libs/ea/tagfield.cpp has it (TagFieldFind 0x40F280, TagFieldGetNumber 0x410D20; to_upper folds
// a-z), on a C string: the field the client would read, or null
const char* retail_find(const char* buf, const char* tag) {
    auto up = [](unsigned char c) { return static_cast<unsigned char>(c >= 'a' && c <= 'z' ? c - 32 : c); };
    const unsigned char* b = reinterpret_cast<const unsigned char*>(buf);
    const unsigned char* t0 = reinterpret_cast<const unsigned char*>(tag);
    if (!*b || !*t0) return nullptr;
    const unsigned char* last = t0 + std::strlen(tag) - 1;
    for (const unsigned char* p = b;; ++p) {
        const unsigned char c = *p;
        if (!c) return nullptr;
        if (c != '=' && c != ':') continue;
        const unsigned char next = p[1];
        if (next < 0x20 && (p == b || p[-1] < 0x21)) return nullptr;
        if (p == b) continue;
        const unsigned char* n = p - 1;
        const unsigned char* t = last;
        if (up(*n) != up(*t)) continue;
        const char* value = reinterpret_cast<const char*>(next == ' ' ? p + 2 : p + 1);
        for (;;) {
            if (t == t0 && (n == b || n[-1] < 0x21)) return value;
            if (n == b) break;
            --n;
            if (t == t0) break;
            --t;
            if (up(*n) != up(*t)) break;
        }
    }
}
int retail_number(const char* s, int def) {
    if (!s) return def;
    int sign = 1;
    unsigned v = 0;
    if (*s == '+') ++s;
    else if (*s == '-') { ++s; sign = -1; }
    while (static_cast<unsigned char>(*s - '0') < 10) v = v * 10u + static_cast<unsigned>(*s++ & 0xF);
    return static_cast<int>(static_cast<unsigned>(sign) * v);
}
int retail_num(const std::string& body, const char* tag, int def = 0) { return retail_number(retail_find(body.c_str(), tag), def); }

// every line of a rebuilt body: NAME=value, the name upper-case letters, digits and '_', no control byte in the value
bool canonical(const std::string& body) {
    std::size_t p = 0;
    while (p < body.size()) {
        const std::size_t e = body.find('\n', p);
        if (e == std::string::npos) return false;
        const std::string line = body.substr(p, e - p);
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) return false;
        for (std::size_t i = 0; i < line.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(line[i]);
            if (c < 0x20 || c == 0x7F) return false;
            if (i < eq && !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return false;
            if (i > eq && (c == '=' || c == ':')) return false;   // (no second field the client could find in a value)
        }
        p = e + 1;
    }
    return true;
}
}  // namespace

TEST(persona_rows_are_bounded) {
    std::string row;
    CHECK(persona_row(0, "Ben", &row) && row == "Ben");
    CHECK(persona_row(3, std::string(40, 'x'), &row) && row.size() == kPersonaRowBytes - 1);
    CHECK(!persona_row(kPersonaRows, "fifth", &row));   // a fifth name: not taken
    CHECK(!persona_row(-1, "x", &row) && !persona_row(127, "x", &row));
    // the auth reply's PERSONAS as a host's copy may send it: at most four names of 15 bytes reach the client
    Frame a{fcc("auth"), 0, "NAME=x\nPERSONAS=" + std::string(40, 'a') + ",b,c,d,e,f,g\n"};
    CHECK(guard_incoming(a));
    const std::string list = Fields::parse(a.body).str("PERSONAS");
    CHECK(list == std::string(15, 'a') + ",b,c,d");
}

TEST(rebuild_matches_the_retail_reader) {
    // fields the old line-start guard missed, as the retail TagFieldFind finds them: after a space, a CR or a tab, in
    // lower case, with ':' -- after the rebuild the client reads them clamped or not at all
    const char* tricks[] = {
        "IDENT=1\nNAME=x COUNT=99\n", "IDENT=1\rCOUNT=99\n", "IDENT=1\tCOUNT=99\n", "count:99\n", "COUNT=2\nCOUNT=99\n",
        "NAME=\"a COUNT=99\"\nCOUNT=1\n", "X=1 NUMPART=50\n", "numpart: 50\n", "COUNT =99\n", " COUNT=99\n",
        "PARAMS=%0ACOUNT%3D99\n", "NAME=x\x01" "COUNT=99\n",
    };
    for (const char* t : tricks) {
        for (std::uint32_t kind : {fcc("+mgm"), fcc("+ses"), fcc("+agm"), fcc("+gam"), fcc("gjoi")}) {
            Frame f{kind, 0, t};
            CHECK(guard_incoming(f));
            CHECK(canonical(f.body));
            const int n = retail_num(f.body, "COUNT"), parts = retail_num(f.body, "NUMPART");
            CHECK(n >= 0 && n <= kMaxPlayers && parts >= 0 && parts <= kMaxRecordParts);
        }
    }
    // what the client reads is what the guard read: the first field of a name, by TagFieldFind's rules
    Frame d{fcc("+mgm"), 0, "COUNT=2\ncount=5\n"};
    CHECK(guard_incoming(d) && d.body == "COUNT=2\n" && retail_num(d.body, "COUNT") == 2);
    // a NUL ends the client's text: nothing after it is passed on
    Frame z{fcc("+mgm"), 0, std::string("IDENT=1\n\0COUNT=99\n", 18)};
    CHECK(guard_incoming(z) && z.body == "IDENT=1\n");
    // fields the lobby never sends are not passed on; unknown pushes are dropped; replies keep their kind
    Frame u{fcc("+usr"), 0, "I=5\nEVIL=1\nOPPO9=x\nN=ok\n"};
    CHECK(guard_incoming(u) && u.body == "I=5\nN=ok\n");
    Frame push{fcc("+zzz"), 0, "A=1\n"};
    CHECK(!guard_incoming(push));
    Frame reply{fcc("xyzz"), 0, ""};
    CHECK(guard_incoming(reply) && reply.body.empty());
    // values by type: a number is TagFieldGetNumber's, an address dotted or gone, controls out of strings, strings cut
    Frame v{fcc("+who"), 0, "I=12abc\nA=1.2.3.400\nN=\"x%0Ay\"\nRM=" + std::string(100, 'r') + "\nS=99999999999\n"};
    CHECK(guard_incoming(v));
    Fields vf = Fields::parse(v.body);
    CHECK(vf.num("I") == 12 && !vf.has("A") && vf.str("N") == "xy" && vf.str("RM").size() == kMaxName && vf.num("S") == 0x7FFFFFFF);
    // the binary key: hex pairs only, bounded
    Frame k{fcc("skey"), 0, "SKEY=$" + std::string(400, 'A') + "\n"};
    CHECK(guard_incoming(k) && Fields::parse(k.body).str("SKEY").size() == 1 + 2 * 64);
}

TEST(rebuild_keeps_the_lobbys_own_frames) {
    // every frame the lobby writes in a whole session (login, room, game, chat, start, leave) passes byte for byte
    Lobby l;
    std::size_t seen = 0;
    bool same = true;
    auto pass = [&](const std::vector<Frame>& v) {
        for (const Frame& f : v) {
            Frame g = f;
            same &= guard_incoming(g) && g.body == f.body;
            ++seen;
        }
    };
    for (std::uint32_t s = 1; s <= 3; ++s) {
        pass(l.connect(s, kLobbyAddr, kSlavePort, ""));
        l.set_player_name(s, s == 3 ? "Ben" : "Ben Two", static_cast<std::uint16_t>(s));
        pass(l.receive(s, req("@tic", "RC4+MD5-V2")));
        pass(l.receive(s, req("@dir", "VERS=FLM/A1\n")));
        pass(l.receive(s, req("addr", "ADDR=192.168.0." + std::to_string(9 + s) + "\nPORT=49153\n")));
        pass(l.receive(s, req("skey", "SKEY=$00\n")));
        pass(l.receive(s, req("news", "NAME=7\n")));
        pass(l.receive(s, req("sele", "STATS=1\n")));
        pass(l.receive(s, req("auth", "NAME=acct\nPASS=x\n")));
        pass(l.receive(s, req("pers", "PERS=acct\n")));
        pass(l.receive(s, req("move", "IDENT=1\n")));
    }
    pass(l.receive(1, req("gcre", "NAME=\"Ben Two\"\nPARAMS=-381399040,0,0,16842788,50331648,1743141364,0,0,0,\nMAXSIZE=6\nSYSFLAGS=4096\n")));   // (PARAMS as the game writes it)
    pass(l.receive(2, req("gjoi", "NAME=\"Ben Two\"\nUSERPARAMS=0,0,0,\n")));
    pass(l.receive(3, req("gjoi", "NAME=\"Ben Two\"\nUSERPARAMS=9,9,\n")));
    pass(l.receive(2, req("mesg", "TEXT=\"hello: a=b %\"\nATTR=CG3\n")));
    pass(l.receive(1, req("mesg", "TEXT=3,1,2,3,\nATTR=GN0\n")));
    pass(l.receive(1, req("gsta", "")));
    pass(l.receive(3, req("glea", "")));
    pass(l.receive(1, req("gsea", "COUNT=8\n")));
    pass(l.tick(1, 0, 0));
    pass(l.tick(1, kPingMs + 1, 1700000000));
    pass(l.receive(1, req("gdel", "")));
    CHECK(seen > 40 && same);
}

TEST(only_the_host_deletes_its_game) {
    Lobby l;
    for (std::uint32_t s = 1; s <= 2; ++s) {
        l.connect(s, kLobbyAddr, kSlavePort, "");
        l.receive(s, req("pers", s == 1 ? "PERS=host\n" : "PERS=guest\n"));
        l.receive(s, req("move", "IDENT=1\n"));
    }
    l.receive(1, req("gcre", "NAME=g\nMAXSIZE=6\n"));
    l.receive(2, req("gjoi", "NAME=g\n"));
    // a member that is not the host: its gdel is its leaving -- the game stays, the host still in it
    auto d = l.receive(2, req("gdel", ""));
    CHECK(of(d, "+who", 2).size() == 1 && Fields::parse(of(d, "+who", 2)[0].body).num("G") == 0);
    for (const Frame& w : of(d, "+who", 1)) CHECK(Fields::parse(w.body).num("G") != 0);   // (the host still in its game)
    CHECK(l.hosted_game().any && l.hosted_game().players == 1);
    // the host's own: the game is gone
    l.receive(2, req("gjoi", "NAME=g\n"));
    auto h = l.receive(1, req("gdel", ""));
    CHECK(of(h, "+who", 1).size() == 1 && of(h, "+who", 2).size() == 1 && !l.hosted_game().any);
}

TEST(a_joiners_session_does_what_a_joiner_does) {
    // hardening: a remote session's requests come from another player's copy -- the login, the room, joining and playing
    // in the host's game; not a game of its own, not this copy's persona, not this copy's move to another host's game
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.set_player_name(1, "Ben", 1);
    l.receive(1, req("auth", "NAME=ben\n"));
    l.receive(1, req("pers", "PERS=ben\n"));
    l.receive(1, req("move", "IDENT=1\n"));
    l.receive(1, req("gcre", "NAME=g\nMAXSIZE=6\n"));
    l.set_listed({{"Other", "Other", 1, 6}});
    const std::uint32_t r = 1000;
    l.connect(r, kLobbyAddr, kSlavePort, "");
    l.set_remote(r);
    // no name in its hello: its persona is what its game gave, within a row, never the host's own (a second Ben: numbered)
    l.receive(r, req("auth", "NAME=ben\n"));
    auto p = l.receive(r, req("pers", "PERS=Ben\n"));
    CHECK(Fields::parse(p[0].body).str("PERS") != "Ben" && Fields::parse(p[0].body).str("PERS").rfind("Ben", 0) == 0);
    auto p2 = l.receive(r, req("pers", "PERS=" + std::string(40, 'z') + "\n"));
    CHECK(Fields::parse(p2[0].body).str("PERS").size() == kPersonaRowBytes - 1);
    // this copy's own requests still go by its own persona (a joiner's never becomes it)
    auto chat = l.receive(1, req("mesg", "TEXT=hi\nATTR=C3\n"));
    CHECK(!of(chat, "+msg").empty() && Fields::parse(of(chat, "+msg")[0].body).str("N") == "Ben");
    // no game of its own, nothing the lobby does not answer a joiner's game
    auto c = l.receive(r, req("gcre", "NAME=evil\n"));
    CHECK(c.size() == 1 && c[0].code == static_cast<std::int32_t>(fcc("deny")) && l.hosted_game().players == 1);
    auto u = l.receive(r, req("rank", "A=1\n"));   // (a kind the lobby does not act on: answered empty, as before)
    CHECK(u.size() == 1 && u[0].code == 0 && u[0].body.empty());
    // its address: its player's own, whatever its addr says (another player's would be in every game's record of it)
    const std::uint32_t r3 = 1002;
    l.connect(r3, kLobbyAddr, kSlavePort, "");
    l.set_remote(r3, 0xC0A8000Cu);
    l.receive(r3, req("addr", "ADDR=192.168.0.10\n"));
    l.receive(r3, req("pers", "PERS=third\n"));
    l.receive(r3, req("move", "IDENT=1\n"));
    auto j3 = l.receive(r3, req("gjoi", "NAME=g\n"));
    const Fields g3 = Fields::parse(of(j3, "+mgm", r3)[0].body);
    bool own_addr = false;
    for (int i = 0; i < 6; ++i) if (g3.str("OPPO" + std::to_string(i)) == "third") own_addr = g3.str("ADDR" + std::to_string(i)) == "192.168.0.12";
    CHECK(own_addr);
    l.receive(r3, req("glea", ""));
    // another host's listed game: never this copy's move to it
    l.receive(r, req("move", "IDENT=1\n"));
    CHECK(l.receive(r, req("gjoi", "IDENT=1000\n"))[0].code != 0 && l.take_listed_join() == 0);
    // the host's game: joined
    auto j = l.receive(r, req("gjoi", "NAME=g\n"));
    CHECK(j[0].code == 0 && l.hosted_game().players == 2);
    // its personas: its own list, at most a login page's rows
    for (int i = 0; i < 10; ++i) l.receive(r, req("cper", "PERS=p" + std::to_string(i) + "\n"));
    auto a = l.receive(r, req("auth", "NAME=ben\n"));
    std::size_t names = 1;
    for (char ch : Fields::parse(a[0].body).str("PERSONAS")) names += ch == ',';
    CHECK(names <= static_cast<std::size_t>(kPersonaRows));
    auto own = l.receive(1, req("auth", "NAME=ben\n"));
    CHECK(Fields::parse(own[0].body).str("PERSONAS").find("p0") == std::string::npos);   // (the host's list untouched)
    // a joiner's session before its persona: a name of its own
    const std::uint32_t r2 = 1001;
    l.connect(r2, kLobbyAddr, kSlavePort, "");
    l.set_remote(r2);
    l.receive(r2, req("move", "IDENT=1\n"));
    auto m = l.receive(r2, req("mesg", "TEXT=hi\nATTR=C\n"));
    CHECK(!of(m, "+msg").empty());
    for (const Frame& f : of(m, "+msg")) CHECK(Fields::parse(f.body).str("N") == kNoPersona);
    // the lobby's games: a cap (this copy's own sessions only make them; a session making a game leaves its last one,
    // so each game here its own session's)
    for (std::size_t i = 0; i < kMaxGames; ++i) {
        const std::uint32_t si = 50u + static_cast<std::uint32_t>(i);
        l.connect(si, kLobbyAddr, kSlavePort, "");
        l.receive(si, req("pers", "PERS=s" + std::to_string(i) + "\n"));
        l.receive(si, req("gcre", "NAME=g" + std::to_string(i) + "\n"));
    }
    CHECK(l.game_count() == kMaxGames);
    l.connect(99, kLobbyAddr, kSlavePort, "");   // (a session with no game of its own: nothing of its to leave first)
    l.receive(99, req("pers", "PERS=late\n"));
    CHECK(l.receive(99, req("gcre", "NAME=more\n"))[0].code == static_cast<std::int32_t>(fcc("full")));
}

TEST(a_joiners_game_data_names_only_itself) {
    // hardening: the game's own data names its sender at bytes 16..19 (the player id its game takes as given: an address,
    // the host's session key); from a joiner's session only its own seat's id is passed on
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.receive(1, req("pers", "PERS=host\n"));
    l.receive(1, req("move", "IDENT=1\n"));
    l.receive(1, req("gcre", "NAME=g\nMAXSIZE=6\n"));
    const std::uint32_t r = 1000;
    l.connect(r, kLobbyAddr, kSlavePort, "");
    l.set_remote(r);
    l.receive(r, req("pers", "PERS=guest\n"));
    l.receive(r, req("move", "IDENT=1\n"));
    auto j = l.receive(r, req("gjoi", "NAME=g\n"));
    int seat = -1;
    const Fields m = Fields::parse(of(j, "+mgm", r)[0].body);
    for (int i = 0; i < 2; ++i) if (m.str("OPPO" + std::to_string(i)) == "guest") seat = m.num("OPID" + std::to_string(i));
    CHECK(seat > 1);
    auto data = [](int id, int n) {
        std::string t = std::to_string(n) + ",";
        for (int i = 0; i < n; ++i) t += std::to_string(i >= 16 && i < 20 ? (id >> (8 * (i - 16))) & 255 : 7) + ",";
        return "TEXT=" + t + "\nATTR=GN0\n";
    };
    CHECK(of(l.receive(r, req("mesg", data(1, 52))), "+msg", 1).empty());       // the host's id: not passed on
    CHECK(of(l.receive(r, req("mesg", data(seat, 12))), "+msg", 1).empty());    // no id in it
    CHECK(of(l.receive(r, req("mesg", data(seat, 52))), "+msg", 1).size() == 1);   // its own: passed on
    CHECK(of(l.receive(1, req("mesg", data(1, 52))), "+msg", r).size() == 1);   // (this copy's own: as before)
    // review Q1: empty items ChatCallback's strtok skips -- a count-by-commas would read this joiner's own seat at bytes
    // 16..19, the game another id: the lobby checks and passes on the list as the game reads it (canonical_game_data)
    std::string t = "52,";
    for (int i = 0; i < 15; ++i) t += "7,";
    t += ",";   // (one empty item)
    t += std::to_string(seat) + ",0,0,0,";
    for (int i = 0; i < 32; ++i) t += "0,";
    auto q = l.receive(r, req("mesg", "TEXT=" + t + "\nATTR=GN0\n"));
    CHECK(of(q, "+msg", 1).empty());   // (as the game reads it, it names no seat of this joiner's: not passed on)
    // whatever is passed on is in the reader's own form, and names the sender's seat as the reader sees it
    auto ok = l.receive(r, req("mesg", data(seat, 52)));
    for (const Frame& f : of(ok, "+msg", 1)) {
        const std::string tt = Fields::parse(f.body).str("T");
        CHECK(tt == canonical_game_data(tt) && chat_reader_ok(tt));
        std::vector<long> b;
        for (std::size_t p = 0; p < tt.size();) { std::size_t c = tt.find(',', p); if (c == std::string::npos) c = tt.size(); b.push_back(std::atol(tt.substr(p, c - p).c_str())); p = c + 1; }
        CHECK(b.size() > 20 && ((b[17] & 255) | (b[18] & 255) << 8) == seat);
    }
}

TEST(one_seat_per_verified_joiner) {
    // hardening: a seat is the verified player's, not its session's: a joiner that joins, closes its session ('D', as a
    // game does when its race launches) and joins again from a new one takes its own seat again -- never a second
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.receive(1, req("pers", "PERS=host\n"));
    l.receive(1, req("move", "IDENT=1\n"));
    l.receive(1, req("gcre", "NAME=g\nMAXSIZE=6\n"));
    auto join = [&](std::uint32_t sid, const std::string& who, const std::string& name) {
        l.connect(sid, kLobbyAddr, kSlavePort, "");
        l.set_remote(sid, 0, who);
        l.receive(sid, req("pers", "PERS=" + name + "\n"));
        l.receive(sid, req("move", "IDENT=1\n"));
        return l.receive(sid, req("gjoi", "NAME=g\n"));
    };
    const std::string k1(32, 'k'), k2(32, 'm');
    join(1000, k1, "ann");
    CHECK(l.hosted_game().players == 2);
    for (std::uint32_t again = 1001; again < 1006; ++again) {   // (D, then a new session's join, five times)
        l.close(again - 1);
        auto j = join(again, k1, "ann");
        CHECK(j[0].code == 0);
    }
    CHECK(l.hosted_game().players == 2);
    auto rec = join(1010, k2, "max");   // (another player: a seat of its own)
    CHECK(l.hosted_game().players == 3);
    const Fields m = Fields::parse(of(rec, "+mgm", 1)[0].body);
    CHECK(m.num("COUNT") == 3);
    // a game with a password is joined with it
    Lobby p;
    p.connect(1, kLobbyAddr, kSlavePort, "");
    p.receive(1, req("pers", "PERS=host\n"));
    p.receive(1, req("gcre", "NAME=locked\nPASS=sesame\n"));
    p.connect(2, kLobbyAddr, kSlavePort, "");
    p.receive(2, req("pers", "PERS=b\n"));
    CHECK(p.receive(2, req("gjoi", "NAME=locked\nPASS=wrong\n"))[0].code == static_cast<std::int32_t>(fcc("pass")));
    CHECK(p.receive(2, req("gjoi", "NAME=locked\nPASS=sesame\n"))[0].code == 0 && p.hosted_game().players == 2);
}

// null-pointer group 6: the game tells players apart by name as strcasecmp does on its 15-character copies -- "Ben" and
// "ben", or two names alike in their first 15, are one player to it (the joiner took the host's row for its own, the host
// never registered: GetPlayerByID none). The lobby's names unique by that rule: the later one renamed, never refused
TEST(names_unique_as_the_game_compares_them) {
    CHECK(game_name_key("Ben") == game_name_key("ben") && game_name_key("BEN") == "ben");
    CHECK(game_name_key("Ben") != game_name_key("Ben2"));
    CHECK(game_name_key("Abcdefghijklmno") == game_name_key("abcdefghijklmnoX"));      // (15 alike, the 16th apart)
    CHECK(game_name_key("Abcdefghijklmno") == game_name_key("ABCDEFGHIJKLMNOPQRSTU"));  // (past 15: ignored)
    CHECK(game_name_key("Abcdefghijklmn") != game_name_key("Abcdefghijklmo"));          // (14: still apart)
    CHECK(game_name_key("Ren\xe9") == game_name_key("Ren\xc9") && game_name_key("Ren\xe9") == game_name_key("Ren\x80"));   // (over 127: one)
    CHECK(game_name_key(std::string("Ab\0cd", 5)) == "ab");
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.set_player_name(1, "Ben");
    l.receive(1, req("pers", "PERS=x\n"));
    l.receive(1, req("move", "IDENT=1\n"));
    l.receive(1, req("gcre", "NAME=g\nMAXSIZE=6\n"));
    l.connect(1000, kLobbyAddr, kSlavePort, "");
    l.set_remote(1000, 0, std::string(32, 'k'));
    l.set_player_name(1000, "ben", 77);
    const std::string pn = Fields::parse(l.receive(1000, req("pers", "PERS=x\n"))[0].body).str("PERS");
    CHECK(pn == "ben#0077" && game_name_key(pn) != game_name_key("Ben"));
    l.receive(1000, req("move", "IDENT=1\n"));
    auto j = l.receive(1000, req("gjoi", "NAME=g\n"));
    const Fields m = Fields::parse(of(j, "+mgm", 1000)[0].body);
    CHECK(m.num("COUNT") == 2 && game_name_key(m.str("OPPO0")) != game_name_key(m.str("OPPO1")));
    // a long name alike in its first 15: renamed too
    l.connect(1001, kLobbyAddr, kSlavePort, "");
    l.set_remote(1001, 0, std::string(32, 'm'));
    l.set_player_name(1001, "BEN");
    const std::string p2 = Fields::parse(l.receive(1001, req("pers", "PERS=x\n"))[0].body).str("PERS");
    CHECK(game_name_key(p2) != game_name_key("Ben") && game_name_key(p2) != game_name_key(pn));
}

// null-pointer group 6: a game record (a modified host's) with a row repeating this copy's own id, another row's id, or
// another row's name as the game compares them: those rows cleared (OPID 0: the game's walk skips them), broken said; a
// record as the lobby writes it passes byte for byte
TEST(game_record_rows_that_clash_are_cleared) {
    auto guarded = [](const std::string& body, bool* broken) {
        Frame f{fcc("+mgm"), 0, body};
        *broken = false;
        CHECK(guard_incoming(f, nullptr, broken));
        return Fields::parse(f.body);
    };
    bool broken = false;
    const std::string ok = Record().num("IDENT", 1).str("NAME", "g").str("SELF", "Ann").num("COUNT", 3).num("OPID0", 5).str("OPPO0", "Ben")
                               .num("OPID1", 6).str("OPPO1", "Ann").num("OPID2", 7).str("OPPO2", "Cat").text();
    Frame same{fcc("+mgm"), 0, ok};
    CHECK(guard_incoming(same, nullptr, &broken) && !broken);
    Frame rebuilt{fcc("+mgm"), 0, ok};
    rebuild_incoming(rebuilt);
    CHECK(same.body == rebuilt.body);
    // another row with this copy's own id
    Fields g = guarded(Record().str("SELF", "Ann").num("COUNT", 3).num("OPID0", 5).str("OPPO0", "Ben").num("OPID1", 6).str("OPPO1", "Ann")
                           .num("OPID2", 6).str("OPPO2", "Cat").text(), &broken);
    CHECK(broken && g.num("OPID0") == 5 && g.num("OPID1") == 6 && g.num("OPID2") == 0);
    // the same id twice among the others
    g = guarded(Record().str("SELF", "Ann").num("COUNT", 3).num("OPID0", 5).str("OPPO0", "Ben").num("OPID1", 6).str("OPPO1", "Ann")
                    .num("OPID2", 5).str("OPPO2", "Cat").text(), &broken);
    CHECK(broken && g.num("OPID0") == 5 && g.num("OPID2") == 0);
    // "Ben" and "ben": the second cleared; this copy's own name in another case: that row cleared, its own kept
    g = guarded(Record().str("SELF", "ben").num("COUNT", 2).num("OPID0", 5).str("OPPO0", "Ben").num("OPID1", 6).str("OPPO1", "ben").text(), &broken);
    CHECK(broken && (g.num("OPID0") == 0) != (g.num("OPID1") == 0));
    g = guarded(Record().num("COUNT", 2).num("OPID0", 5).str("OPPO0", "Abcdefghijklmnop").num("OPID1", 6).str("OPPO1", "ABCDEFGHIJKLMNOq").text(), &broken);
    CHECK(broken && g.num("OPID0") == 5 && g.num("OPID1") == 0);
}

// the null-pointer review's 42 and the review of 0dd743d4: a player's car parameters as the game's reader takes them --
// always three steps (0x33C8D0) -- rebuilt as the game writes them: exactly three numbers and a comma after each, a
// missing or empty one 0, a long one clamped to 32 bits, the paint bounded, nothing after; the game's own texts unchanged
TEST(a_players_car_params_are_three_numbers) {
    const std::string paint15 = std::to_string(static_cast<std::int32_t>(15u << 24));
    CHECK(canonical_player_params("-1779744768,1532330907,1,") == "-1779744768,1532330907,1,");   // (the game's own)
    // lobbyfix: the car is the first two numbers, its 64-bit GtID's low and high halves (ForEachNetworkOpponent 0x26F4C0
    // stores them at the player's +0x4D8 / +0x4DC, read back as one id): any pair is some id, passed through as it is --
    // an id the game's list has not is a car it does not know (a custom car is one too), which the game's readers take
    // (test_port_rows: online_car_class_with_a_car_the_game_has_not)
    CHECK(canonical_player_params("2147483647,0,0,") == "2147483647,0,0,");
    CHECK(canonical_player_params("-5,0,0,") == "-5,0,0,");
    CHECK(canonical_player_params("-1779744768,0,16777215,") == "-1779744768,0,16777215,");
    CHECK(canonical_player_params("").empty());                       // (none: the reader's -1s)
    CHECK(canonical_player_params("5") == "5,0,0,");                  // (one)
    CHECK(canonical_player_params("11,22") == "11,22,0,");            // (two: no later step past the text)
    CHECK(canonical_player_params("1,2,3,4278190080") == "1,2,3,");   // (four: nothing after the third)
    CHECK(canonical_player_params(",,") == "0,0,0," && canonical_player_params(",7,,") == "0,7,0,");   // (empty items)
    CHECK(canonical_player_params("99999999999999999999,1,2") == "2147483647,1,2,");                   // (a long number)
    CHECK(canonical_player_params("1,2,-16777215") == "1,2," + std::to_string(static_cast<std::int32_t>((15u << 24) | 1u)) + ",");   // (paint 255)
    CHECK(canonical_player_params("1,2,4278190080") == "1,2," + std::to_string(0x0FFFFFFF) + ",");   // (over 32 bits: clamped to 0x7FFFFFFF, its paint 127 bounded)
    // the two-step case: a long text, then a short one -- each rebuilt on its own, so the second gives paint 0, not
    // whatever followed the first
    CHECK(canonical_player_params("1,2,3,4278190080") == "1,2,3," && canonical_player_params("11,22") == "11,22,0,");
    const std::string long80(80, '1');   // (named: a temporary's c_str() in the list would be gone before the loop's body)
    for (const char* t : {"5", "11,22", "1,2,3,4278190080", ",,", "x,y,z", long80.c_str()}) {
        const std::string c = canonical_player_params(t);
        int commas = 0;
        for (char ch : c) commas += ch == ',';
        CHECK(commas == 3 && c.back() == ',' && c.size() < 36);   // (within the row's 36 bytes)
    }
    // through the guard (a joiner's copy) and the host's lobby (USERPARAMS)
    Frame f{fcc("+mgm"), 0, Record().num("COUNT", 1).num("OPID0", 5).str("OPPO0", "Ben").str("OPPARAM0", "3,0,-16777216").text()};
    bool broken = false;
    CHECK(guard_incoming(f, nullptr, &broken) && !broken);
    CHECK(Fields::parse(f.body).str("OPPARAM0") == "3,0," + paint15 + ",");
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.receive(1, req("pers", "PERS=host\n"));
    l.receive(1, req("gcre", "NAME=g\nMAXSIZE=6\n"));
    l.connect(2, kLobbyAddr, kSlavePort, "");
    l.receive(2, req("pers", "PERS=ann\n"));
    auto j = l.receive(2, req("gjoi", "NAME=g\nUSERPARAMS=11,22\n"));
    CHECK(Fields::parse(of(j, "+mgm", 2)[0].body).str("OPPARAM1") == "11,22,0,");
}

// the audit's GetGameParams / ForAllGamesFound walk: a game's PARAMS is passed on as the nine-number list they walk --
// short, empty-item and hostile lists rewritten; the game's own list byte for byte
// TAKEDOWNS: the port's word after the game's nine PARAMS numbers -- none: the text as the game wrote it
TEST(port_word_after_the_games_params) {
    const std::string game = "-381399040,0,0,16842788,50331648,1743141364,0,0,0,";
    CHECK(params_with_port_word(game, 0) == game);
    CHECK(params_with_port_word("1,2,3,", 0) == "1,2,3,");
    const std::string easier = params_with_port_word(game, kPortEasierTakedowns);
    CHECK(easier == game + "1,");
    CHECK(params_port_word(easier) == kPortEasierTakedowns && params_port_word(game) == 0 && params_port_word("") == 0);
    CHECK(params_with_port_word("1,2,3,", kPortEasierTakedowns) == "1,2,3,0,0,0,0,0,0,1,");   // (the nine first, as walked)
    CHECK(params_with_port_word(easier, 0) == game);   // (a word taken away: the game's nine alone)
    CHECK(params_with_port_word(easier, kPortEasierTakedowns) == easier);
    // kept as it travels: the lobby's form, a joiner's safe values, the guard
    CHECK(canonical_params(easier) == easier);
    bool unsafe = true;
    CHECK(safe_params(easier, &unsafe) == easier && !unsafe);
    Frame g{fcc("+mgm"), 0, "IDENT=1\nPARAMS=" + easier + "\n"};
    CHECK(guard_incoming(g) && params_port_word(Fields::parse(g.body).str("PARAMS")) == kPortEasierTakedowns);
}

// TAKEDOWNS: the host's lobby puts its word in a RACE game's record (mode: the third number 0) and tells the players
// when it changes; a launched game keeps its own
TEST(takedowns_word_in_the_hosts_record) {
    Lobby l;
    l.connect(1, kLobbyAddr, kSlavePort, "");
    l.receive(1, req("auth", "NAME=host\n"));
    l.receive(1, req("addr", "ADDR=192.168.0.10\nPORT=49153\n"));
    l.receive(1, req("pers", "PERS=host\n"));
    l.receive(1, req("move", "IDENT=1\n"));
    CHECK(l.set_port_word(kPortEasierTakedowns).empty());   // (no game yet: kept for the next)
    auto c = l.receive(1, req("gcre", "NAME=host\nPASS=\nPARAMS=5,0,0,4,6,7,0,0,0,\nMINSIZE=2\nMAXSIZE=6\nSYSFLAGS=262464\nROOM=1\n"));
    CHECK(Fields::parse(of(c, "+mgm")[0].body).str("PARAMS") == "5,0,0,4,6,7,0,0,0,1,");
    auto s = l.receive(1, req("gset", "NAME=host\nPARAMS=5,0,0,4,6,8,0,0,0,\n"));   // (GAME SETTINGS: the game's nine again)
    CHECK(Fields::parse(of(s, "+mgm")[0].body).str("PARAMS") == "5,0,0,4,6,8,0,0,0,1,");
    auto off = l.set_port_word(0);
    CHECK(!of(off, "+mgm").empty() && Fields::parse(of(off, "+mgm")[0].body).str("PARAMS") == "5,0,0,4,6,8,0,0,0,");
    CHECK(l.set_port_word(0).empty());   // (unchanged: nobody told)
    auto rr = l.receive(1, req("gset", "NAME=host\nPARAMS=5,0,1,4,6,8,0,0,0,\n"));   // (Road Rage: its slams its own rule)
    CHECK(Fields::parse(of(rr, "+mgm")[0].body).str("PARAMS") == "5,0,1,4,6,8,0,0,0,");
    CHECK(l.set_port_word(kPortEasierTakedowns).empty());   // (Easier chosen: nothing in a Road Rage game's record)
    auto race = l.receive(1, req("gset", "NAME=host\nPARAMS=5,0,0,4,6,8,0,0,0,\n"));
    CHECK(Fields::parse(of(race, "+mgm")[0].body).str("PARAMS") == "5,0,0,4,6,8,0,0,0,1,");
    l.receive(1, req("gsta", "NAME=host\n"));
    CHECK(l.set_port_word(0).empty());   // (launched: its race keeps the rule it was set up with)
}

// TAKEDOWNS: the race's rule latched from the first launched record of a game, the room's from every record
TEST(takedowns_latched_at_the_launch) {
    const std::string nine = "5,0,0,4,6,7,0,0,0,", easier = nine + "1,";
    TakedownsLatch t;
    CHECK(!t.on_record(1, easier, false) && t.room && !t.race);   // (the room: Easier; no race yet)
    CHECK(t.on_record(1, easier, true) && t.race);                 // (launched: latched)
    CHECK(!t.on_record(1, nine, true) && t.race && !t.room);       // (the same game again: its race keeps its rule)
    CHECK(!t.on_record(2, nine, false) && t.race);                 // (a rematch's room: the last race's rule until it launches)
    CHECK(t.on_record(2, nine, true) && !t.race);
    TakedownsLatch fresh;                                           // (a new link: another host's game 1 latched afresh)
    CHECK(fresh.on_record(2, easier, true) && fresh.race);
    // a record with no word, or a word out of range, reads as Original; numbers after the word are not read
    int g = 10;
    for (const std::string& w : {std::string(""), std::string("0,"), std::string("2,"), std::string("3,"), std::string("7,"), std::string("-1,"),
                                 std::string("99999999999,"), std::string("x,")}) {
        TakedownsLatch t2;
        CHECK(t2.on_record(++g, nine + w, true) && !t2.race && !t2.room);
    }
    TakedownsLatch t3;
    CHECK(t3.on_record(1, nine + "1,7,", true) && t3.race);
}

TEST(game_params_in_the_walked_form) {
    const std::string game = "-381399040,0,0,16842788,50331648,1743141364,0,0,0,";
    CHECK(canonical_params(game) == game);
    CHECK(canonical_params("") == "0,0,0,0,0,0,0,0,0,");
    CHECK(canonical_params("5") == "5,0,0,0,0,0,0,0,0,");
    CHECK(canonical_params(",,,,,,,,,,,,,,1,,") == "1,0,0,0,0,0,0,0,0,");   // (empty items: strtok skips them)
    CHECK(canonical_params("99999999999999,-99999999999999,x,") == "2147483647,-2147483648,0,0,0,0,0,0,0,");
    std::string many;
    for (int i = 0; i < 40; ++i) many += "-2000000000,";
    const std::string m = canonical_params(many);
    std::size_t items = 0;
    for (char c : m) items += c == ',';
    CHECK(items >= kParamsWalked && items <= kMaxParams && m.size() <= kMaxParamsText);
    Frame g{fcc("+gam"), 0, "IDENT=1\nPARAMS=,,,3\n"};
    CHECK(guard_incoming(g) && Fields::parse(g.body).str("PARAMS") == "3,0,0,0,0,0,0,0,0,");
}

TEST(frame_fuzz_fixed_seed) {
    // mutations of the lobby's own frames (a fixed seed: the same run every time) through the wire form and the guard:
    // what reaches the client is always canonical, bounded and stable, and the lobby itself takes any request
    std::vector<Frame> base;
    {
        Lobby l;
        for (std::uint32_t s = 1; s <= 2; ++s) {
            l.connect(s, kLobbyAddr, kSlavePort, "");
            l.set_player_name(s, "P" + std::to_string(s));
            for (auto& f : l.receive(s, req("auth", "NAME=a\n"))) base.push_back(f);
            for (auto& f : l.receive(s, req("pers", "PERS=a\n"))) base.push_back(f);
            for (auto& f : l.receive(s, req("move", "IDENT=1\n"))) base.push_back(f);
        }
        for (auto& f : l.receive(1, req("gcre", "NAME=g\nPARAMS=1,2,3\n"))) base.push_back(f);
        for (auto& f : l.receive(2, req("gjoi", "NAME=g\n"))) base.push_back(f);
        for (auto& f : l.receive(1, req("mesg", "TEXT=3,1,2,3,\nATTR=GN0\n"))) base.push_back(f);
        for (auto& f : l.receive(1, req("skey", ""))) base.push_back(f);
    }
    CHECK(base.size() > 10);
    std::uint32_t seed = 0x6B33F00Du;
    auto rnd = [&](std::uint32_t n) { seed = seed * 1664525u + 1013904223u; return n ? (seed >> 8) % n : 0u; };
    const char* inserts[] = {"COUNT=999", "\rNUMPART=77", " COUNT:-5", "\x01OPPO3=", "PERSONAS=a,b,c,d,e,f", "%", "\"", "=", ":", "\n"};
    const std::string longx(300, 'x');
    bool ok = true;
    Lobby host;
    host.connect(1, kLobbyAddr, kSlavePort, "");
    host.connect(2, kLobbyAddr, kSlavePort, "");
    for (int round = 0; round < 20000; ++round) {
        Frame f = base[rnd(static_cast<std::uint32_t>(base.size()))];
        const int muts = 1 + static_cast<int>(rnd(4));
        for (int m = 0; m < muts; ++m) {
            const std::size_t at = f.body.empty() ? 0 : rnd(static_cast<std::uint32_t>(f.body.size() + 1));
            switch (rnd(7)) {
            case 0: if (!f.body.empty() && at < f.body.size()) f.body[at] = static_cast<char>(rnd(256)); break;
            case 1: { const std::uint32_t i = rnd(11); f.body.insert(at, i == 10 ? longx : std::string(inserts[i])); break; }
            case 2: f.body.insert(at, 1, static_cast<char>(rnd(32))); break;
            case 3: f.body.resize(at); break;
            case 4: f.body += f.body.substr(0, at); break;
            case 5: f.kind = (f.kind & 0xFFFFFF00u) | rnd(256); break;
            case 6: f.code = static_cast<std::int32_t>(rnd(0xFFFFFFFFu)); break;
            }
        }
        // the wire form as the link carries it, then the guard
        std::string rest;
        const std::string wire = encode_frame(f);
        for (Frame g : decode_frames(wire.substr(0, rnd(2) ? wire.size() : rnd(static_cast<std::uint32_t>(wire.size()) + 1)), &rest)) {
            if (!guard_incoming(g)) continue;
            ok &= canonical(g.body) && g.body.size() <= kMaxIncomingBody;
            const bool record = g.kind == fcc("+mgm") || g.kind == fcc("+ses") || g.kind == fcc("+agm") || g.kind == fcc("+gam") || (g.kind >> 24) == 'g';
            if (record) {
                const int n = retail_num(g.body, "COUNT"), parts = retail_num(g.body, "NUMPART");
                ok &= n >= 0 && n <= kMaxPlayers && parts >= 0 && parts <= kMaxRecordParts;
            }
            const char* pl = retail_find(g.body.c_str(), "PERSONAS");
            if (pl) {
                const std::string list = Fields::parse(g.body).str("PERSONAS");
                int names = 0;
                std::size_t p = 0, longest = 0;
                for (std::size_t c; p <= list.size(); p = c + 1) {
                    c = list.find(',', p);
                    if (c == std::string::npos) c = list.size();
                    longest = std::max(longest, c - p);
                    ++names;
                }
                ok &= names <= kPersonaRows && longest < kPersonaRowBytes;
            }
            if (g.kind == fcc("+msg") && (Fields::parse(g.body).flags("F") & kMsgArbitrary))
                ok &= chat_reader_ok(Fields::parse(g.body).str("T"));   // (S1: as ChatCallback itself reads it)
            Frame again = g;   // stable: a second pass changes nothing
            ok &= guard_incoming(again) && again.body == g.body;
        }
        // the host side: the same bytes as a joiner's request (any kind, any body) are answered without harm
        Frame q = f;
        q.kind = (static_cast<std::uint32_t>("gacmpsx"[rnd(7)]) << 24) | (f.kind & 0xFFFFFFu);
        for (const Frame& r : host.receive(1 + rnd(2), q)) {
            Frame g = r;
            ok &= g.body.size() <= kMaxIncomingBody * 4;
            if (guard_incoming(g)) ok &= canonical(g.body);
        }
        host.take_log();
    }
    CHECK(ok);
}

// twoplayer: the host sets its game's seats (GAME SETTINGS: Team Crush / Double Impact two) -- never below its players;
// a join beyond them refused as full; the seats raised again, the next one gets in
TEST(the_hosted_games_seats) {
    Lobby l;
    const char* names[4] = {"host", "ann", "max", "cy"};
    for (std::uint32_t s = 1; s <= 4; ++s) {
        l.connect(s, kLobbyAddr, kSlavePort, "");
        if (s > 1) l.set_remote(s, 0, std::string(names[s - 1]) + "-key");
        l.receive(s, req("pers", std::string("PERS=") + names[s - 1] + "\n"));
        l.receive(s, req("move", "IDENT=1\n"));
    }
    CHECK(l.set_hosted_seats(2).empty());   // (no game yet: nothing)
    const int g = Fields::parse(l.receive(1, req("gcre", "NAME=host\nMAXSIZE=6\n"))[0].body).num("IDENT");
    CHECK(l.hosted_game().max == 6);
    CHECK(l.receive(2, req("gjoi", "IDENT=" + std::to_string(g) + "\n"))[0].code == 0);
    const auto told = l.set_hosted_seats(2);
    CHECK(l.hosted_game().max == 2 && !of(told, "+mgm", 2).empty() && !of(told, "+gam").empty());   // (its players and the room told)
    CHECK(l.receive(3, req("gjoi", "IDENT=" + std::to_string(g) + "\n"))[0].code == static_cast<std::int32_t>(fcc("full")));   // (a third: full)
    CHECK(l.set_hosted_seats(2).empty());   // (unchanged: nothing sent)
    CHECK(l.set_hosted_seats(6).size() > 0 && l.hosted_game().max == 6);   // (back to Race: room again)
    CHECK(l.receive(3, req("gjoi", "IDENT=" + std::to_string(g) + "\n"))[0].code == 0 && l.hosted_game().players == 3);
    // three in it and the seats asked down to 2 (a join at the moment of the change): never below its players
    l.set_hosted_seats(2);
    CHECK(l.hosted_game().max == 3);
    CHECK(l.receive(4, req("gjoi", "IDENT=" + std::to_string(g) + "\n"))[0].code == static_cast<std::int32_t>(fcc("full")));
}

TEST_MAIN("embedded lobby host (src/native/online_lobby)")
