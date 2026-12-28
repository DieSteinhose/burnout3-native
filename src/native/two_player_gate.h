// two_player_gate.h -- twoplayer: TWO-PLAYER MODES' host, against a sender trying codes (the review's ask, 2026-12-20).
// A joiner's request carries its proof of the host's code for this wait (two_player_pair.h); the link already lets at
// most 8 pairing or invite datagrams a second through from one address (link_end.cpp). A request with the right code
// is always taken (the host is then asked, Yes / No: that and the wait's own code are the protection -- the short code
// itself can be worked out by anyone who probes the host). A wrong one is counted against its sender -- its key, and its
// address (keys are free to make) -- and refused; past kWrongPerSender wrong codes the sender's wrong ones get no answer
// (no answers to feed a guesser; the kWrongPerSender-th still does, so a joiner sees "wrong code", not "no answer").
// No rule over all senders: one would let a stranger with fresh keys shut a friend out. The same request again (a
// joiner resends its request until answered) counts once and is answered once. The tables hold at most kMaxEntries
// each: once full, a wrong code from a sender not in them gets no answer and is not kept (a right code is not counted
// here at all). reset() at each wait.
#ifndef B3NATIVE_TWO_PLAYER_GATE_H
#define B3NATIVE_TWO_PLAYER_GATE_H

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <string>

namespace b3native::online {

class PairGate {
public:
    static constexpr unsigned kWrongPerSender = 3;
    static constexpr std::size_t kMaxEntries = 4096;
    struct Verdict { bool answer = false, fresh = false; };   // (fresh: a request not seen before -- logged once)
    using Key = std::array<std::uint8_t, 32>;
    using Proof = std::array<std::uint8_t, 8>;
    void reset() { by_key_.clear(); by_addr_.clear(); seen_.clear(); }
    // a request with a wrong code: whether it is answered (a refusal: up to the kWrongPerSender-th of its sender, a
    // request once) and whether it is new
    Verdict wrong(const Key& key, const Proof& proof, const std::string& addr) {
        if (seen_.count({key, proof})) return Verdict{};   // (the same request again: answered once already)
        const bool known = by_key_.count(key) && by_addr_.count(addr);
        if (!known && (seen_.size() >= kMaxEntries || by_key_.size() >= kMaxEntries || by_addr_.size() >= kMaxEntries))
            return Verdict{};   // (full: a stranger's wrong code neither kept nor answered)
        seen_.insert({key, proof});
        const unsigned nk = ++by_key_[key], na = ++by_addr_[addr];
        return Verdict{nk <= kWrongPerSender && na <= kWrongPerSender, true};
    }
private:
    std::map<Key, unsigned> by_key_;
    std::map<std::string, unsigned> by_addr_;
    std::set<std::pair<Key, Proof>> seen_;
};

}  // namespace b3native::online

#endif
