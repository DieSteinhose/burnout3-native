// friends.cpp -- the player's FRIENDS and recent players, kept beside the player key (friends.h).
#include "friends.h"
#include "player_key.h"
#include <algorithm>
#include <fstream>
#include "b3port/fileio.h"   // saves160
#include <sstream>

namespace b3native::online {

namespace {
std::string hex32(const std::array<std::uint8_t, 32>& v) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (std::uint8_t b : v) { s += d[b >> 4]; s += d[b & 15]; }
    return s;
}
std::string hex16(const std::array<std::uint8_t, 16>& v) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (std::uint8_t b : v) { s += d[b >> 4]; s += d[b & 15]; }
    return s;
}
bool unhex16(const std::string& s, std::array<std::uint8_t, 16>* v) {
    std::array<std::uint8_t, 16> r{};
    if (s.size() != 32) return false;
    for (std::size_t i = 0; i < 16; ++i) {
        unsigned x = 0;
        for (int j = 0; j < 2; ++j) {
            const char c = s[2 * i + j];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (d < 0) return false;
            x = x << 4 | static_cast<unsigned>(d);
        }
        r[i] = static_cast<std::uint8_t>(x);
    }
    *v = r;
    return true;
}
bool unhex32(const std::string& s, std::array<std::uint8_t, 32>* v) {
    if (s.size() != 64) return false;
    for (std::size_t i = 0; i < 32; ++i) {
        unsigned x = 0;
        for (int j = 0; j < 2; ++j) {
            const char c = s[2 * i + j];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (d < 0) return false;
            x = x << 4 | static_cast<unsigned>(d);
        }
        (*v)[i] = static_cast<std::uint8_t>(x);
    }
    return true;
}
// a name in the file: its spaces as "%20" (clean_name keeps no '%': no other meaning); "-" for none
std::string enc_name(const std::string& n) {
    std::string o;
    for (char c : clean_name(n)) o += c == ' ' ? std::string("%20") : std::string(1, c);
    return o.empty() ? "-" : o;
}
std::string dec_name(const std::string& n) {
    if (n == "-") return "";
    std::string o;
    for (std::size_t i = 0; i < n.size(); ++i) {
        if (n.compare(i, 3, "%20") == 0) { o += ' '; i += 2; }
        else o += n[i];
    }
    return clean_name(o);
}
}  // namespace

const Friend* FriendList::find(const std::vector<Friend>& v, const std::array<std::uint8_t, 32>& pub) {
    for (const Friend& f : v) if (f.pub == pub) return &f;
    return nullptr;
}

bool FriendList::add(const Friend& f) {
    if (friends_.size() >= kMaxFriends || is_friend(f.pub)) return false;
    friends_.push_back(f);
    friends_.back().name = clean_name(f.name);
    return true;
}

bool FriendList::set_presence(const std::array<std::uint8_t, 32>& pub, const std::array<std::uint8_t, 16>& id) {
    for (Friend& x : friends_)
        if (x.pub == pub) {
            if (x.presence == id) return false;
            x.presence = id;
            return true;
        }
    return false;
}

bool FriendList::remove(const std::array<std::uint8_t, 32>& pub) {
    const auto n = friends_.size();
    friends_.erase(std::remove_if(friends_.begin(), friends_.end(), [&](const Friend& f) { return f.pub == pub; }), friends_.end());
    return friends_.size() != n;
}

void FriendList::met(const Friend& f, const std::array<std::uint8_t, 32>& me) {
    if (f.pub == me) return;
    for (Friend& x : friends_)
        if (x.pub == f.pub) { x.name = clean_name(f.name); x.number = f.number; x.seen = f.seen; }
    recent_.erase(std::remove_if(recent_.begin(), recent_.end(), [&](const Friend& x) { return x.pub == f.pub; }), recent_.end());
    recent_.insert(recent_.begin(), f);
    recent_.front().name = clean_name(f.name);
    if (recent_.size() > kMaxRecent) recent_.resize(kMaxRecent);
}

std::string FriendList::text() const {
    std::string t = "# Burnout 3 friends: their player keys, and the names and numbers last seen for them\n";
    for (const Friend& f : friends_)
        t += "friend " + hex32(f.pub) + " " + enc_name(f.name) + " " + number_text(f.number) + " " + std::to_string(f.seen) +
             (f.presence != std::array<std::uint8_t, 16>{} ? " p" + hex16(f.presence) : std::string()) + "\n";
    for (const Friend& f : recent_)
        t += "recent " + hex32(f.pub) + " " + enc_name(f.name) + " " + number_text(f.number) + " " + std::to_string(f.seen) + "\n";
    return t;
}

void FriendList::parse(const std::string& text) {
    friends_.clear();
    recent_.clear();
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string kind, pub, name, number, seen, presence;
        if (!(ls >> kind >> pub >> name >> number >> seen) || (kind != "friend" && kind != "recent")) continue;
        ls >> presence;   // (item 8a: "p<hex>", a friend's presence id; none in older files)
        Friend f;
        if (!unhex32(pub, &f.pub) || number.size() != 4 || number.find_first_not_of("0123456789") != std::string::npos ||
            seen.find_first_not_of("0123456789") != std::string::npos || seen.size() > 19)
            continue;
        f.name = dec_name(name);
        f.number = static_cast<std::uint16_t>(std::stoi(number));
        f.seen = std::stoull(seen);
        if (kind == "friend" && presence.size() == 33 && presence[0] == 'p') unhex16(presence.substr(1), &f.presence);
        if (kind == "friend") add(f);
        else if (recent_.size() < kMaxRecent && !find(recent_, f.pub)) recent_.push_back(f);
    }
}

bool InviteGate::admit(const std::array<std::uint8_t, 32>& from, std::uint64_t when, bool from_friend, bool in_online, std::uint64_t now, std::uint64_t wall) {
    if (!accepting_ || !from_friend || !in_online) return false;
    if ((when > wall ? when - wall : wall - when) > kMaxAgeMs) return false;
    for (auto& [k, t] : last_)
        if (k == from) {
            if (now - t < kPerFriendMs) return false;
            t = now;
            return true;
        }
    last_.emplace_back(from, now);
    if (last_.size() > 200) last_.erase(last_.begin());
    return true;
}

bool InviteGate::offer(const Waiting& w, std::uint64_t when, bool from_friend, bool in_online, bool racing, std::uint64_t now, std::uint64_t wall) {
    if (!admit(w.from, when, from_friend, in_online, now, wall)) return false;
    // (one waiting per friend: the newest wins, in the old one's place -- its game is the one the friend hosts now)
    Waiting* at = nullptr;
    for (Waiting& x : waiting_) if (x.from == w.from) at = &x;
    if (!at) {
        if (waiting_.size() >= kMaxWaiting) return false;
        waiting_.push_back(w);
        at = &waiting_.back();
    } else {
        *at = w;
    }
    at->arrived_ms = racing ? 0 : now;   // (held through a race: its 2 minutes start at release)
    at->held = racing;
    at->signed_ms = when;
    at->released_ms = 0;
    return true;
}

std::vector<InviteGate::Waiting> InviteGate::release(std::uint64_t now) {
    std::vector<Waiting> out;
    for (Waiting& x : waiting_)
        if (x.held) {
            x.held = false;
            x.arrived_ms = now;
            x.released_ms = now;
            out.push_back(x);
        }
    return out;
}

void InviteGate::hold_released() {
    for (Waiting& x : waiting_)
        if (!x.held && x.released_ms) {
            x.held = true;
            x.arrived_ms = 0;
        }
}

bool InviteGate::take(Waiting* out, std::uint64_t now, std::uint64_t wall, const std::function<bool(const Waiting&)>& ready) {
    waiting_.erase(std::remove_if(waiting_.begin(), waiting_.end(), [&](const Waiting& x) {
                       if (!x.held && now > x.arrived_ms && now - x.arrived_ms > kQueuedMs) return true;
                       return wall && x.signed_ms && (x.signed_ms > wall ? x.signed_ms - wall : wall - x.signed_ms) > kMaxAgeMs;
                   }), waiting_.end());
    for (auto it = waiting_.begin(); it != waiting_.end(); ++it) {
        if (it->held) continue;
        if (it->released_ms && ready && !ready(*it)) continue;   // (held through a race: its host answered since, else not yet)
        *out = *it;
        waiting_.erase(it);
        return true;
    }
    return false;
}

bool FriendList::load(const std::filesystem::path& dir) {
    std::string text;   // saves160 (L4): a file there that did not read is never written over (save refuses)
    const b3io::ReadText got = b3io::read_text(dir / kFile, text);
    unread_ = got == b3io::ReadText::kFailed;
    if (got != b3io::ReadText::kRead) return false;
    parse(text);
    return true;
}

bool FriendList::save(const std::filesystem::path& dir) {
    if (unread_) {   // saves160 (L4, review): its file did not read before: read it now, this list's entries added to it
        FriendList file;
        if (!file.load(dir) && file.unread_) return false;
        for (const Friend& f : friends_)
            if (!file.is_friend(f.pub)) file.friends_.push_back(f);
        for (const Friend& f : recent_)
            if (std::none_of(file.recent_.begin(), file.recent_.end(), [&](const Friend& r) { return r.pub == f.pub; })) file.recent_.push_back(f);
        if (file.recent_.size() > kMaxRecent) file.recent_.resize(kMaxRecent);
        friends_ = std::move(file.friends_);
        recent_ = std::move(file.recent_);
        unread_ = false;
    }
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return b3io::replace_file(dir / kFile, text());   // (whole or not at all, flushed to the disk)
}

}  // namespace b3native::online
