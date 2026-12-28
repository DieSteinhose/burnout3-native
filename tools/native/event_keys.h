// event_keys.h -- checks only: B3NATIVE_KEYS_ON, a pkgcheck step's key presses tied to named moments, not fixed VBlanks.
// native_play (--strict runs only) parses the variable, hears test_events.h's moments ("hub", "room", "car-select",
// "ask", ...), and presses the keys through the player's own input path (the same call as --keys).
//
//   B3NATIVE_KEYS_ON="<group>,<group>,..."      groups run in order: one is armed once the one before has pressed all its keys
//   a group:   <event>[#n]:<delay>:<key>[:d]    on the event's n-th time since armed (1 when left out): <key> <delay> later
//              then +<gap>:<key>[:d] ...        more keys, each <gap> VBlanks after the one before
//   <event>:   a name test_events fires, or file=<path>: that file there (pkgcheck: a moment of the other copy's log)
//   <key>:     an SDL scancode; d: 1 down only, 0 up only; left out: down, and up 6 VBlanks later
//              T<c>: the character c typed, as a keyboard's text (a key press alone makes no text: the OS's text
//              input does) -- the keypad's letters typed one by one, as a player types them (negative: -c)
#ifndef B3NATIVE_EVENT_KEYS_H
#define B3NATIVE_EVENT_KEYS_H

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace b3native {

class EventKeys {
public:
    struct Press { std::uint64_t at; int key; bool down; };

    // the variable's text; false (and *err) when an item can't be read
    bool parse(const std::string& s, std::string* err = nullptr) {
        groups_.clear();
        for (std::size_t a = 0; a < s.size();) {
            std::size_t b = s.find(',', a);
            if (b == std::string::npos) b = s.size();
            const std::string item = s.substr(a, b - a);
            a = b + 1;
            if (item.empty()) continue;
            std::vector<std::string> f;
            if (item[0] == '+') {
                split(item.substr(1), &f);
                if (groups_.empty() || f.size() < 2) return fail(err, item);
                groups_.back().keys.push_back(key_of(f, std::strtoull(f[0].c_str(), nullptr, 10)));
                continue;
            }
            // (file=<path> may hold ':' -- Windows drives: the last two or three fields are the numbers)
            split(item, &f);
            if (f.size() < 3) return fail(err, item);
            std::size_t nums = 2;
            if (f.size() >= 4 && is_num(f[f.size() - 1]) && is_num(f[f.size() - 2]) && is_num(f[f.size() - 3]) &&
                (f.back() == "0" || f.back() == "1"))
                nums = 3;
            std::string ev;
            for (std::size_t i = 0; i + nums < f.size(); ++i) ev += (i ? ":" : "") + f[i];
            Group g;
            const std::size_t hash = ev.rfind('#');
            if (hash != std::string::npos && ev.compare(0, 5, "file=") != 0) {
                g.nth = std::max(1, std::atoi(ev.c_str() + hash + 1));
                ev.resize(hash);
            }
            g.event = ev;
            std::vector<std::string> k(f.end() - static_cast<std::ptrdiff_t>(nums), f.end());
            g.keys.push_back(key_of(k, std::strtoull(k[0].c_str(), nullptr, 10)));
            groups_.push_back(g);
        }
        return true;
    }

    bool any() const { return !groups_.empty(); }

    // a named moment (test_events); now: this VBlank
    void event(const char* name, std::uint64_t now) {
        std::lock_guard<std::mutex> lk(m_);
        Group* g = armed();
        if (!g || g->event != name) return;
        if (++g->seen < g->nth) {
            std::printf("native_play: the event \"%s\" (%d of %d)\n", name, g->seen, g->nth);
            return;
        }
        trigger(*g, now);
    }

    // each VBlank: file= events, then the presses due (press(key, down))
    template <typename F> void frame(std::uint64_t now, F press) {
        std::lock_guard<std::mutex> lk(m_);
        if (Group* g = armed(); g && g->event.compare(0, 5, "file=") == 0 && now >= next_poll_) {
            next_poll_ = now + 15;
            struct stat st;
            if (::stat(g->event.c_str() + 5, &st) == 0) trigger(*g, now);
        }
        for (std::size_t i = 0; i < due_.size();) {
            if (due_[i].at > now) { ++i; continue; }
            const Press p = due_[i];
            due_.erase(due_.begin() + static_cast<std::ptrdiff_t>(i));
            press(p.key, p.down);
            std::printf("native_play: VBlank %llu: key %d %s (on an event)\n", static_cast<unsigned long long>(now), p.key, p.down ? "down" : "up");
            if (p.down && cur_ < groups_.size() && downs_left_ > 0 && --downs_left_ == 0) ++cur_;   // (the next group armed)
        }
    }

private:
    struct Key { std::uint64_t gap; int key; int d; };   // d: -1 press and release, 1 down, 0 up
    struct Group { std::string event; int nth = 1; int seen = 0; bool fired = false; std::vector<Key> keys; };

    static bool is_num(const std::string& s) { return !s.empty() && s.find_first_not_of("0123456789") == std::string::npos; }
    static void split(const std::string& s, std::vector<std::string>* out) {
        out->clear();
        for (std::size_t a = 0;;) {
            const std::size_t b = s.find(':', a);
            out->push_back(s.substr(a, b == std::string::npos ? std::string::npos : b - a));
            if (b == std::string::npos) break;
            a = b + 1;
        }
    }
    static Key key_of(const std::vector<std::string>& f, std::uint64_t gap) {
        if (f[1].size() == 2 && f[1][0] == 'T') return Key{gap, -static_cast<int>(static_cast<unsigned char>(f[1][1])), 1};   // (a typed character)
        return Key{gap, std::atoi(f[1].c_str()), f.size() >= 3 ? std::atoi(f[2].c_str()) : -1};
    }
    static bool fail(std::string* err, const std::string& item) {
        if (err) *err = "B3NATIVE_KEYS_ON: can't read '" + item + "'";
        return false;
    }
    // the group waiting for its moment (none while the one before still has keys to press)
    Group* armed() {
        if (cur_ >= groups_.size() || groups_[cur_].fired) return nullptr;
        return &groups_[cur_];
    }
    void trigger(Group& g, std::uint64_t now) {
        g.fired = true;
        std::uint64_t t = now;
        downs_left_ = 0;
        for (const Key& k : g.keys) {
            t += k.gap;
            if (k.d != 0) { due_.push_back({t, k.key, true}); ++downs_left_; }
            if (k.d != 1) due_.push_back({k.d == 0 ? t : t + 6, k.key, false});
        }
        std::printf("native_play: VBlank %llu: the event \"%s\": group %zu's %zu key(s) from now\n", static_cast<unsigned long long>(now),
                    g.event.c_str(), cur_ + 1, g.keys.size());
        if (downs_left_ == 0) ++cur_;
    }

    std::mutex m_;
    std::vector<Group> groups_;
    std::vector<Press> due_;
    std::size_t cur_ = 0;
    int downs_left_ = 0;
    std::uint64_t next_poll_ = 0;
};

}  // namespace b3native

#endif
