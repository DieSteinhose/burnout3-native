// online_listcap.h -- how many rooms, users and games another copy's lobby can put into this copy's lists. Each new id in
// a +rom / +usr / +agm / +gam frame takes a block from the game's fixed DirtySock pool (LobbyAlloc, used unchecked in
// LobbyApiUpdate): past the pool's end the game writes its records through a null pointer. A joiner's host is another
// copy, so its frames are untrusted: a new id past the limit is dropped, a known id's update and every delete pass.
// The rule as the game reads it (ea_lobbyapi_update.cpp): +rom / +usr by I, gone without N; +agm / +gam by IDENT, gone
// without NAME. Pure: tests/test_online_listcap.cpp.
#pragma once
#include <cstddef>
#include <cstdint>
#include <set>

#include "online_lobby.h"

namespace b3native::online::listcap {

constexpr std::size_t kMaxIds = 64;   // per kind and session: a room's six seats and the 16 games a lobby holds, with room

class Lists {
public:
    // true: the frame goes on to the game; false: a new id past kMaxIds (dropped). Other kinds always pass
    bool admit(std::uint32_t kind, const Fields& f) {
        int k = -1;
        const char* id_name = nullptr;
        const char* present = nullptr;
        if (kind == fcc("+rom")) { k = 0; id_name = "I"; present = "N"; }
        else if (kind == fcc("+usr")) { k = 1; id_name = "I"; present = "N"; }
        else if (kind == fcc("+agm")) { k = 2; id_name = "IDENT"; present = "NAME"; }
        else if (kind == fcc("+gam")) { k = 3; id_name = "IDENT"; present = "NAME"; }
        if (k < 0) return true;
        const int id = f.num(id_name, -1);
        std::set<int>& s = ids_[k];
        if (!f.has(present)) { s.erase(id); return true; }   // (a delete: its block given back)
        if (s.count(id)) return true;
        if (s.size() >= kMaxIds) return false;
        s.insert(id);
        return true;
    }
    void clear() { for (auto& s : ids_) s.clear(); }
    std::size_t live(int k) const { return ids_[k].size(); }

private:
    std::set<int> ids_[4];
};

}  // namespace b3native::online::listcap
