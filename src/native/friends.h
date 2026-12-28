// friends.h -- the player's FRIENDS and recent players (2026-12-12): kept beside the player key (friends.txt in the
// user data folder), by key: a friend is their public key (the identity), with the name and number last seen for them
// (from their handshake or presence: they can change both). Recent players: the last kMaxRecent other players met in a
// lobby, newest first, for FRIENDS > Add. No sockets here (tests/test_friends.cpp).
#ifndef B3NATIVE_FRIENDS_H
#define B3NATIVE_FRIENDS_H
#include "net_addr.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace b3native::online {

struct Friend {
    std::array<std::uint8_t, 32> pub{};
    std::string name;            // as last seen (clean_name)
    std::uint16_t number = 0;    // as last seen
    std::uint64_t seen = 0;      // when last seen (Unix seconds; 0: never)
    // item 8a: the friend's presence id, as the friend gave it over the link (all zero: not shared yet -- FRIENDS says so,
    // not "offline"); kept in friends.txt as a sixth word "p<hex>"
    std::array<std::uint8_t, 16> presence{};
};

class FriendList {
public:
    static constexpr std::size_t kMaxFriends = 100, kMaxRecent = 20;
    static constexpr const char* kFile = "friends.txt";
    const std::vector<Friend>& friends() const { return friends_; }
    const std::vector<Friend>& recent() const { return recent_; }
    bool is_friend(const std::array<std::uint8_t, 32>& pub) const { return find(friends_, pub) != nullptr; }
    const Friend* get(const std::array<std::uint8_t, 32>& pub) const { return find(friends_, pub); }
    // false when full or already a friend
    bool add(const Friend& f);
    bool remove(const std::array<std::uint8_t, 32>& pub);
    // item 8a: a friend's presence id, as it gave it (false: not a friend, or the same already)
    bool set_presence(const std::array<std::uint8_t, 32>& pub, const std::array<std::uint8_t, 16>& id);
    // a player met (a recent player; a friend's name and number brought up to date); not `me`
    void met(const Friend& f, const std::array<std::uint8_t, 32>& me);
    // the file's text and back (a damaged line skipped)
    std::string text() const;
    void parse(const std::string& text);
    // load: false when there is no file or it did not read; save: after a load that did not read, the file read again
    // first and this list's entries added to it; still not read: false, nothing written -- never a partial list over the one
    // there (saves160 L4: never a partial list over the whole one)
    bool load(const std::filesystem::path& dir);
    bool save(const std::filesystem::path& dir);   // (review: a file that did not read is read again first, and merged)
private:
    static const Friend* find(const std::vector<Friend>& v, const std::array<std::uint8_t, 32>& pub);
    std::vector<Friend> friends_, recent_;
    bool unread_ = false;
};

// A friend's invites as they come (2026-12-12): taken only from a friend's key, while the player is in ONLINE and
// not racing, not older than 10 minutes (its signed time against this clock: a replay), one per friend per 10 s, one
// waiting per friend, at most kMaxWaiting waiting; the popups take them in order
class InviteGate {
public:
    static constexpr std::size_t kMaxWaiting = 3;
    // kQueuedMs (review): an invite waiting (queued through a race or a load) is dropped after 2 minutes -- its game
    // may well have started or closed; the friend can invite again
    static constexpr std::uint64_t kPerFriendMs = 10000, kMaxAgeMs = 10 * 60 * 1000, kQueuedMs = 2 * 60 * 1000;
    struct Waiting { std::array<std::uint8_t, 32> from{}; std::string name; std::uint16_t number = 0; Addr ep;   // (ep: where it came from, either family)
                     std::uint64_t arrived_ms = 0;    // (set by offer -- or by release, for one held through a race: its steady clock)
                     std::uint64_t signed_ms = 0;     // (its signed time: still within kMaxAgeMs when it is taken)
                     bool held = false;               // (2026-12-24: it came while this player raced: kept, its 2 minutes not started)
                     std::uint64_t released_ms = 0; };   // (when its race was over: its host asked again from then)
    // (2026-12-24) an invite that comes while the player races (a race's load to its results) is held, not dropped: its 2
    // minutes start when the race is over (release); the newest per friend wins
    // `now_ms`: a steady clock; `wall_ms`: Unix time (the invite's signed time is checked against it)
    bool offer(const Waiting& w, std::uint64_t signed_when_ms, bool from_friend, bool in_online, bool racing, std::uint64_t now_ms, std::uint64_t wall_ms);
    // a friend's invite of another version (its signature already checked): offer's own rules -- INVITES On, a friend's,
    // in ONLINE, its signed time within kMaxAgeMs, once per friend per kPerFriendMs (a replay inside it: false) -- but never
    // waiting to be joined: true when its friend is to be told the versions differ
    bool admit_other_version(const std::array<std::uint8_t, 32>& from, std::uint64_t signed_when_ms, bool from_friend, bool in_online,
                             std::uint64_t now_ms, std::uint64_t wall_ms) { return admit(from, signed_when_ms, from_friend, in_online, now_ms, wall_ms); }
    // the oldest still fresh, not held; the stale ones dropped (2 minutes, or its signed 10 minutes when wall_ms is given);
    // ready: for one held through a race, whether its host has answered since its race was over (no card for a host gone)
    bool take(Waiting* out, std::uint64_t now_ms, std::uint64_t wall_ms = 0, const std::function<bool(const Waiting&)>& ready = nullptr);
    std::vector<Waiting> release(std::uint64_t now_ms);   // (the race over: the held ones start their 2 minutes -- returned, to ask their hosts)
    void hold_released();   // (another race begun before a released one was taken: held again, its 2 minutes from the next release)
    std::size_t waiting() const { return waiting_.size(); }
    void clear() { waiting_.clear(); }
    // QUICK OPTIONS' INVITES (2026-12-12): Off is do-not-disturb: every invite dropped without a word (the waiting
    // ones too); presence and pings go on (friends still see this player online)
    void set_accepting(bool on) { accepting_ = on; if (!on) waiting_.clear(); }
    bool accepting() const { return accepting_; }
private:
    bool admit(const std::array<std::uint8_t, 32>& from, std::uint64_t when, bool from_friend, bool in_online, std::uint64_t now, std::uint64_t wall);
    bool accepting_ = true;
    std::vector<Waiting> waiting_;
    std::vector<std::pair<std::array<std::uint8_t, 32>, std::uint64_t>> last_;
};

// presence_owed.txt (platform_dirtysock.cpp): the friends still to be sent this player's new presence id, one key a line
// (64 hex digits), a "#" line a comment. Read with limits -- at most kOwedMaxBytes, kMaxFriends keys, kOwedMaxLine
// characters a line -- and a file outside them, or with a line that is no key, is broken: nothing taken from it (false)
constexpr std::size_t kOwedMaxBytes = 16 * 1024, kOwedMaxLine = 128;
inline bool parse_presence_owed(const std::string& text, std::vector<std::array<std::uint8_t, 32>>* out) {
    out->clear();
    if (text.size() > kOwedMaxBytes) return false;
    std::vector<std::array<std::uint8_t, 32>> keys;
    for (std::size_t a = 0; a < text.size();) {
        std::size_t e = text.find('\n', a);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(a, e - a);
        a = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() > kOwedMaxLine) return false;
        if (line.empty() || line[0] == '#') continue;
        if (line.size() != 64 || keys.size() >= FriendList::kMaxFriends) return false;
        std::array<std::uint8_t, 32> k{};
        for (std::size_t i = 0; i < 32; ++i) {
            const auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
            const int hi = v(line[2 * i]), lo = v(line[2 * i + 1]);
            if (hi < 0 || lo < 0) return false;
            k[i] = static_cast<std::uint8_t>(hi * 16 + lo);
        }
        keys.push_back(k);
    }
    *out = std::move(keys);
    return true;
}
inline std::string presence_owed_text(const std::vector<std::array<std::uint8_t, 32>>& keys) {
    std::string t = "# Burnout 3: friends still to be sent this player's new presence id\n";
    static const char* kHex = "0123456789abcdef";
    for (const auto& k : keys) {
        for (std::uint8_t b : k) { t += kHex[b >> 4]; t += kHex[b & 15]; }
        t += '\n';
    }
    return t;
}

}  // namespace b3native::online

#endif
