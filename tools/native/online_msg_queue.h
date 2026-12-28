// online_msg_queue.h -- onlscreens (the read-through's W5-W8): the messages asked while another popup is up, kept in
// order, each with its own buttons, action and player. There was one slot: a second message overwrote the first's text and
// action (the ROOM's "the cars have changed" lost behind REMOVE FRIEND's question, W7; the Firewall warning lost behind
// QUICK MATCH's, W8), and its Yes / No flag was the one of the message on screen, so 'Leave the game?' turned into an OK
// that left the room (W6). Pure: the action and the player are the caller's types.
#ifndef B3NATIVE_ONLINE_MSG_QUEUE_H
#define B3NATIVE_ONLINE_MSG_QUEUE_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace b3native::online_ui_msgs {

// Where a popup of ours -- a waiting message, a friend's invite -- may open now (the waiting
// messages opened over a loading page once a card closed in the ROOM as its host started). One rule for every such
// popup: none over a load, the race's stage (its intro, the race, the pause, the game's results), the pre-race band,
// RESULTS, or a transit of ours (CONNECTING); they wait until it is over.
struct PopupPlace {
    bool loading = false, race_stage = false, band = false, results = false, transit = false;
};
inline bool popup_may_open(const PopupPlace& p) { return !p.loading && !p.race_stage && !p.band && !p.results && !p.transit; }

// Where a waiting item may open: a game box's question -- it carries its answer -- wherever
// the page that asked it is current, for that page waits on it (RESULTS' own question while a card of ours was up: else
// the host's Continue did nothing until the page's own time ran out); a plain message or an invite only where a popup of
// ours may (popup_may_open)
inline bool item_may_open(bool carries_answer, std::uint32_t asked_on, std::uint32_t current, bool place_ok) {
    return place_ok || (carries_answer && asked_on != 0 && asked_on == current);
}

template <class Action, class Player>
class MsgQueue {
public:
    struct Item {
        std::string text, title;
        Action action{};
        Player who{};
        bool ask = false;   // (Yes / No, else OK: this message's own)
        std::function<void(int)> done;   // (a game box's question: its answer, given when it is answered -- or 0, No /
                                         //  Cancel, the safe one, when it is dropped unasked)
        std::uint64_t at = 0;            // (when it was asked: a friend's invite lives 10 minutes)
        std::string key;                 // (a friend's invite: its game's endpoint)
        std::uint32_t page = 0;          // (a game box's question: the page that asked it -- it waits for the answer)
    };
    static constexpr std::size_t kMax = 8;   // (more than any screen asks at once; the oldest plain message dropped first)

    // A message for after the popup on screen. The same text with the same action already waiting: not twice.
    // (a box's question, with its own answer, is never merged: another box)
    void push(Item it) {
        if (!it.done)
            for (const Item& q : q_)
                if (!q.done && q.text == it.text && q.action == it.action) return;
        if (q_.size() >= kMax) {
            bool made_room = false;
            for (auto i = q_.begin(); i != q_.end(); ++i)
                if (!i->ask) { q_.erase(i); made_room = true; break; }
            if (!made_room) { answer_dropped(q_.front()); q_.pop_front(); }
        }
        q_.push_back(std::move(it));
    }
    // The same, unless it is the very message on screen (`showing`: a message up, its text and action) -- it came twice
    void push_unless_showing(Item it, bool showing, const std::string& shown_text, Action shown_action) {
        if (showing && !it.done && it.text == shown_text && it.action == shown_action) return;
        push(std::move(it));
    }
    bool empty() const { return q_.empty(); }
    std::size_t size() const { return q_.size(); }
    const Item& front() const { return q_.front(); }
    Item pop() {
        Item it = std::move(q_.front());
        q_.pop_front();
        return it;
    }
    // The oldest shown: `open(item)` opens its popup; only if it did is the item taken out, its answer handed to `done_out`
    // (review: taken out first, a question that could not open got No and a plain message was lost without a word)
    template <class Open>
    bool show_front(Open open, std::function<void(int)>* done_out) {
        return show_first([](const Item&) { return true; }, open, done_out);
    }
    // The oldest one `may(item)` allows here (a friend's invite: the hub only), the same way; the others keep waiting
    template <class May, class Open>
    bool show_first(May may, Open open, std::function<void(int)>* done_out) {
        for (auto i = q_.begin(); i != q_.end(); ++i) {
            if (!may(*i)) continue;
            if (!open(*i)) return false;
            if (done_out) *done_out = std::move(i->done);
            q_.erase(i);
            return true;
        }
        return false;
    }
    // The waiting messages of one action dropped (the ROOM left: its car message no longer applies); a box's question
    // dropped answers its box: No / Cancel
    void drop(Action a) {
        for (auto i = q_.begin(); i != q_.end();) {
            if (i->action != a) { ++i; continue; }
            answer_dropped(*i);
            i = q_.erase(i);
        }
    }
    // The ones `gone` says no longer apply dropped the same way (the ROOM's own, the ROOM given up)
    template <class Pred>
    void drop_if(Pred gone) {
        for (auto i = q_.begin(); i != q_.end();) {
            if (!gone(*i)) { ++i; continue; }
            answer_dropped(*i);
            i = q_.erase(i);
        }
    }
    bool has(Action a) const {
        for (const Item& q : q_)
            if (q.action == a) return true;
        return false;
    }
    // All dropped (ONLINE left, another lobby): each box's question answered No / Cancel
    // The ones `gone` says no longer apply taken out, unanswered (the caller answers them later: a transit begun, its
    // pages acting on an answer only once it is over)
    template <class Pred>
    std::vector<Item> take_if(Pred gone) {
        std::vector<Item> out;
        for (auto i = q_.begin(); i != q_.end();) {
            if (!gone(*i)) { ++i; continue; }
            out.push_back(std::move(*i));
            i = q_.erase(i);
        }
        return out;
    }
    void clear() {
        for (Item& i : q_) answer_dropped(i);
        q_.clear();
    }

private:
    static void answer_dropped(Item& i) {
        if (i.done) { auto d = std::move(i.done); i.done = nullptr; d(0); }
    }
    std::deque<Item> q_;
};

}  // namespace b3native::online_ui_msgs

#endif
