// test_online_listcap.cpp -- src/native/online_listcap.h: how many rooms, users and games another copy's lobby can put
// into this copy's lists (each new id a block from the game's fixed pool, used unchecked)
#include "online_listcap.h"
#include "test.h"

#include <string>

namespace on = b3native::online;
namespace lc = b3native::online::listcap;

namespace {
on::Fields game(int id) { return on::Fields::parse(on::Record().num("IDENT", id).str("NAME", "g" + std::to_string(id)).text()); }
on::Fields game_gone(int id) { return on::Fields::parse(on::Record().num("IDENT", id).text()); }
on::Fields user(int id) { return on::Fields::parse(on::Record().num("I", id).str("N", "u" + std::to_string(id)).text()); }
on::Fields user_gone(int id) { return on::Fields::parse(on::Record().num("I", id).text()); }
}  // namespace

TEST(new_ids_past_the_limit_dropped) {
    lc::Lists l;
    int passed = 0;
    for (int i = 0; i < 1000; ++i) passed += l.admit(on::fcc("+gam"), game(i));
    CHECK(passed == static_cast<int>(lc::kMaxIds));
    CHECK(l.live(3) == lc::kMaxIds);
}

TEST(a_known_ids_update_and_a_delete_pass_at_the_limit) {
    lc::Lists l;
    for (int i = 0; i < static_cast<int>(lc::kMaxIds); ++i) l.admit(on::fcc("+usr"), user(i));
    CHECK(!l.admit(on::fcc("+usr"), user(500)));   // a new one: full
    CHECK(l.admit(on::fcc("+usr"), user(3)));       // a known one's update
    CHECK(l.admit(on::fcc("+usr"), user_gone(3)));  // a delete
    CHECK(l.admit(on::fcc("+usr"), user(500)));     // its place taken by a new one
    CHECK(l.live(1) == lc::kMaxIds);
}

TEST(the_kinds_counted_apart_and_others_pass) {
    lc::Lists l;
    for (int i = 0; i < static_cast<int>(lc::kMaxIds); ++i) l.admit(on::fcc("+agm"), game(i));
    CHECK(!l.admit(on::fcc("+agm"), game(999)));
    CHECK(l.admit(on::fcc("+gam"), game(999)));     // +gam its own list
    CHECK(l.admit(on::fcc("+rom"), user(999)));     // (+rom: I / N, as +usr)
    for (int i = 0; i < 1000; ++i) CHECK(l.admit(on::fcc("+msg"), game(i)));
    CHECK(l.admit(on::fcc("+agm"), game_gone(999)));   // a delete of an id never listed
}

TEST(a_new_session_starts_empty) {
    lc::Lists l;
    for (int i = 0; i < 100; ++i) l.admit(on::fcc("+gam"), game(i));
    l.clear();
    CHECK(l.live(3) == static_cast<std::size_t>(0));
    CHECK(l.admit(on::fcc("+gam"), game(70)));
}

TEST_MAIN("src/native/online_listcap.h")
