// test_friends.cpp -- the player's FRIENDS and recent players (src/native/friends.h)
#include "friends.h"
#include "player_key.h"
#include "test.h"
#include <filesystem>
#include <unistd.h>   // geteuid

using namespace b3native::online;

namespace {
Friend make(std::uint8_t b, const char* name, std::uint16_t number) {
    Friend f;
    f.pub.fill(b);
    f.name = name;
    f.number = number;
    f.seen = 1700000000u + b;
    return f;
}
}  // namespace

TEST(add_remove_and_keep) {
    FriendList l;
    CHECK(l.add(make(1, "Ann Lee", 427)) && !l.add(make(1, "Other", 1)));   // (by key: once)
    CHECK(l.add(make(2, "Bob", 5)));
    CHECK(l.is_friend(make(2, "", 0).pub) && !l.is_friend(make(3, "", 0).pub));
    FriendList r;
    r.parse(l.text());
    CHECK(r.friends().size() == 2 && r.friends()[0].name == "Ann Lee" && r.friends()[0].number == 427 && r.friends()[0].seen == 1700000001u);
    CHECK(r.remove(make(1, "", 0).pub) && !r.remove(make(1, "", 0).pub) && r.friends().size() == 1);
    r.parse("friend zz Bad 0001 0\nfriend " + std::string(64, 'a') + " Ok 12345 0\nfriend " + std::string(64, 'a') + " Ok 0042 7\nnonsense\n");
    CHECK(r.friends().size() == 1 && r.friends()[0].number == 42);   // (damaged lines skipped)
    for (int i = 0; i < 120; ++i) r.add(make(static_cast<std::uint8_t>(i + 10), "x", 0));
    CHECK(r.friends().size() == FriendList::kMaxFriends);
}

TEST(recent_players_and_a_friends_new_number) {
    FriendList l;
    const Friend me = make(9, "Me", 1);
    l.add(make(1, "Ann", 427));
    for (int i = 0; i < 25; ++i) l.met(make(static_cast<std::uint8_t>(30 + i), "p", static_cast<std::uint16_t>(i)), me.pub);
    CHECK(l.recent().size() == FriendList::kMaxRecent && l.recent().front().pub == make(54, "", 0).pub);   // (newest first)
    l.met(make(9, "Me", 1), me.pub);   // (not me)
    CHECK(l.recent().front().pub != me.pub);
    Friend ann = make(1, "Ann B", 5831);
    l.met(ann, me.pub);
    CHECK(l.friends()[0].name == "Ann B" && l.friends()[0].number == 5831 && l.recent().front().pub == ann.pub);
    l.met(ann, me.pub);
    std::size_t n = 0;
    for (const Friend& f : l.recent()) n += f.pub == ann.pub;
    CHECK(n == 1);
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("b3friends" + number_text(random_number()));
    CHECK(l.save(dir));
    FriendList r;
    CHECK(r.load(dir) && r.friends().size() == 1 && r.recent().size() == l.recent().size() && r.recent().front().name == "Ann B");
    // saves160 (L4): a friends file there that does not read (no permission here) is never written over by a list made
    // without it; once it reads again, it is saved as before
    if (::geteuid() != 0) {
        const std::filesystem::path f = dir / FriendList::kFile;
        std::filesystem::permissions(f, std::filesystem::perms::none);
        FriendList u;
        CHECK(!u.load(dir) && u.friends().empty());
        u.add(make(77, "Zed", 1));
        CHECK(!u.save(dir));
        std::filesystem::permissions(f, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
        CHECK(u.save(dir));   // (review: read again before the next save, the file's friends kept and this session's added)
        FriendList again;
        CHECK(again.load(dir) && again.friends().size() == 2 && again.is_friend(make(77, "Zed", 1).pub) && again.friends()[0].name == "Ann B");
    }
    std::filesystem::remove_all(dir);
}

// invites: from friends only, in ONLINE, not during a race, fresh, one per friend per 10 s, at most 3 waiting
TEST(invite_gate) {
    InviteGate g;
    const std::uint64_t wall = 1700000000000ull, now = 5000;
    InviteGate::Waiting a;
    a.from.fill(1);
    a.name = "Ann";
    CHECK(!g.offer(a, wall, false, true, false, now, wall));                      // (not a friend: dropped)
    CHECK(!g.offer(a, wall, true, false, false, now, wall));                      // (out of ONLINE)
    CHECK(!g.offer(a, wall - 11 * 60 * 1000, true, true, false, now, wall));      // (an old one: a replay)
    CHECK(g.offer(a, wall, true, true, false, now, wall));
    CHECK(!g.offer(a, wall, true, true, false, now + 3000, wall));                // (again within 10 s)
    CHECK(g.offer(a, wall, true, true, false, now + 11000, wall) && g.waiting() == 1);   // (one waiting per friend: the newest)
    for (std::uint8_t b = 2; b < 6; ++b) { InviteGate::Waiting x = a; x.from.fill(b); g.offer(x, wall, true, true, false, now, wall); }
    CHECK(g.waiting() == InviteGate::kMaxWaiting);                                // (at most 3)
    InviteGate::Waiting t;
    CHECK(g.take(&t, now) && t.from == a.from && t.name == "Ann" && g.waiting() == 2);
    CHECK(g.offer(a, wall, true, true, false, now + 22000, wall));                // (taken: a new one 10 s after the last that came)
    // (review: queued ones expire -- 2 minutes later, all three dropped at the next take)
    CHECK(!g.take(&t, now + 22000 + InviteGate::kQueuedMs + 1) && g.waiting() == 0);
}

// an invite across versions: offer's own rules -- a friend's, in ONLINE, fresh, once per friend per 10 s (a replay inside
// it refused), INVITES On -- and never one waiting to be joined
TEST(an_invite_of_another_version_admitted_by_the_same_rules) {
    InviteGate g;
    const std::uint64_t wall = 1700000000000ull, now = 5000;
    std::array<std::uint8_t, 32> ann{};
    ann.fill(1);
    CHECK(!g.admit_other_version(ann, wall, false, true, now, wall));                   // (not a friend's)
    CHECK(!g.admit_other_version(ann, wall, true, false, now, wall));                   // (out of ONLINE)
    CHECK(!g.admit_other_version(ann, wall - 11 * 60 * 1000, true, true, now, wall));   // (an old one)
    CHECK(g.admit_other_version(ann, wall, true, true, now, wall) && g.waiting() == 0);   // (admitted: nothing to join)
    CHECK(!g.admit_other_version(ann, wall, true, true, now + 3000, wall));             // (a replay within 10 s)
    CHECK(g.admit_other_version(ann, wall, true, true, now + 11000, wall));
    InviteGate::Waiting a;   // (the same friend's invite of this version within 10 s of it: the same per-friend rule)
    a.from = ann;
    CHECK(!g.offer(a, wall, true, true, false, now + 12000, wall));
    g.set_accepting(false);
    CHECK(!g.admit_other_version(ann, wall, true, true, now + 30000, wall));            // (INVITES Off: nothing said)
}

// QUICK OPTIONS' INVITES Off (2026-12-12): do-not-disturb: a friend's invite dropped without a word, the waiting
// ones gone too; On again: taken as before
// (2026-12-24) an invite that comes during a race: held, not shown in the race; its 2 minutes from the race's end; its
// card only once its host has answered since (a host gone meanwhile: no card); its signed 10 minutes still count
TEST(an_invite_during_a_race_waits) {
    InviteGate g;
    const std::uint64_t wall = 1700000000000ull, now = 5000;
    InviteGate::Waiting a;
    a.from.fill(1);
    a.name = "Ann";
    InviteGate::Waiting t;
    CHECK(g.offer(a, wall, true, true, true, now, wall) && g.waiting() == 1);   // (racing: held)
    CHECK(!g.take(&t, now + 1000, wall));                                       // (not in the race)
    CHECK(!g.take(&t, now + InviteGate::kQueuedMs + 5000, wall) && g.waiting() == 1);   // (its 2 minutes not started)
    const std::uint64_t over = now + 200000;
    CHECK(g.release(over).size() == 1);
    bool answered = false;
    const auto ready = [&](const InviteGate::Waiting&) { return answered; };
    CHECK(!g.take(&t, over + 1000, wall + 200000, ready) && g.waiting() == 1);  // (its host not heard yet: no card)
    answered = true;
    CHECK(g.take(&t, over + 2000, wall + 200000, ready) && t.from == a.from);   // (heard: the card)
    // a host gone meanwhile: never heard -- no card, dropped 2 minutes after the race's end
    CHECK(g.offer(a, wall + 300000, true, true, true, over + 20000, wall + 300000));
    g.release(over + 30000);
    answered = false;
    CHECK(!g.take(&t, over + 30000 + InviteGate::kQueuedMs + 1, wall + 300000, ready) && g.waiting() == 0);
    // its signed 10 minutes: an invite held for longer is dropped at its take
    CHECK(g.offer(a, wall + 400000, true, true, true, over + 40000, wall + 400000));
    g.release(over + 50000);
    answered = true;
    CHECK(!g.take(&t, over + 60000, wall + 400000 + InviteGate::kMaxAgeMs + 1000, ready) && g.waiting() == 0);
}

// (2026-12-24) released after a race, not taken yet (its host not heard), and another race begins: held again -- no card in
// that race, its 2 minutes from the next release
TEST(a_released_invite_held_again_in_the_next_race) {
    InviteGate g;
    const std::uint64_t wall = 1700000000000ull, now = 5000;
    InviteGate::Waiting a;
    a.from.fill(1);
    InviteGate::Waiting t;
    const auto heard = [](const InviteGate::Waiting&) { return true; };
    CHECK(g.offer(a, wall, true, true, true, now, wall));
    CHECK(g.release(now + 1000).size() == 1);
    g.hold_released();   // (the next race: before its host was heard)
    CHECK(!g.take(&t, now + 2000, wall, heard) && g.waiting() == 1);   // (held: no card in the race)
    CHECK(!g.take(&t, now + 2000 + InviteGate::kQueuedMs + 1, wall, heard) && g.waiting() == 1);   // (its clock stopped)
    const std::uint64_t over = now + 300000;
    CHECK(g.release(over).size() == 1);
    CHECK(g.take(&t, over + 1000, wall + 300000, heard) && t.from == a.from);
}

TEST(invites_off_drops_everything) {
    InviteGate g;
    const std::uint64_t wall = 1700000000000ull, now = 5000;
    InviteGate::Waiting a, b;
    a.from.fill(1);
    b.from.fill(2);
    CHECK(g.accepting() && g.offer(a, wall, true, true, false, now, wall) && g.waiting() == 1);
    g.set_accepting(false);
    CHECK(!g.accepting() && g.waiting() == 0);                                     // (the waiting one dropped)
    CHECK(!g.offer(b, wall, true, true, false, now + 20000, wall));                // (a friend's, in ONLINE: still dropped)
    InviteGate::Waiting t;
    CHECK(!g.take(&t, now + 20000));
    g.set_accepting(true);
    CHECK(g.offer(b, wall, true, true, false, now + 40000, wall) && g.take(&t, now + 40000) && t.from == b.from);
}

// item 8a: a friend's presence id, as it gave it, kept in friends.txt; an older file's lines (no id) still read
TEST(friends_presence_ids) {
    FriendList l;
    Friend f;
    f.pub[0] = 1;
    f.name = "Ann";
    f.number = 12;
    CHECK(l.add(f) && l.get(f.pub)->presence == (std::array<std::uint8_t, 16>{}));
    std::array<std::uint8_t, 16> id{};
    id[0] = 0xAB;
    id[15] = 0x01;
    CHECK(l.set_presence(f.pub, id) && !l.set_presence(f.pub, id));
    std::array<std::uint8_t, 32> stranger{};
    stranger[0] = 9;
    CHECK(!l.set_presence(stranger, id));   // (not a friend: nothing kept)
    FriendList r;
    r.parse(l.text());
    CHECK(r.get(f.pub) && r.get(f.pub)->presence == id && r.get(f.pub)->name == "Ann");
    FriendList old;   // (a line from before: five words)
    old.parse("friend " + std::string(62, '0') + "01 Ann 0012 5\n");
    CHECK(old.friends().size() == 1 && old.friends()[0].presence == (std::array<std::uint8_t, 16>{}));
    // met() keeps a friend's id
    Friend again = f;
    again.number = 13;
    l.met(again, std::array<std::uint8_t, 32>{});
    CHECK(l.get(f.pub)->presence == id && l.get(f.pub)->number == 13);
}

// presence_owed.txt (friends.h): the writer's text read back; limits -- size, line length, key count -- and any line that is
// no key make the file broken (nothing taken); comments, CR LF and blank lines are fine
TEST(presence_owed_read_with_limits) {
    using b3native::online::parse_presence_owed;
    using b3native::online::presence_owed_text;
    std::vector<std::array<std::uint8_t, 32>> keys(3), got;
    for (std::size_t i = 0; i < keys.size(); ++i) keys[i].fill(static_cast<std::uint8_t>(0x10 + i));
    const std::string text = presence_owed_text(keys);
    CHECK(parse_presence_owed(text, &got) && got == keys);
    std::string crlf;
    for (char c : text) { if (c == '\n') crlf += '\r'; crlf += c; }
    CHECK(parse_presence_owed(crlf + "\n\n", &got) && got == keys);
    CHECK(!parse_presence_owed(text + std::string(200, 'a') + "\n", &got) && got.empty());          // a line too long
    CHECK(!parse_presence_owed(text + std::string(63, 'a') + "g\n", &got) && got.empty());          // no key
    CHECK(!parse_presence_owed(text + "short\n", &got));
    CHECK(!parse_presence_owed(std::string(b3native::online::kOwedMaxBytes + 1, '#'), &got));         // too big
    std::vector<std::array<std::uint8_t, 32>> many(b3native::online::FriendList::kMaxFriends + 1);
    CHECK(!parse_presence_owed(presence_owed_text(many), &got));                                      // more keys than friends
    CHECK(parse_presence_owed("", &got) && got.empty());
}

TEST_MAIN("FRIENDS and recent players (friends.h)")
