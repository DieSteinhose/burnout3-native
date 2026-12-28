// two_player_pair.h -- twoplayer: TWO-PLAYER MODES' pairing in the hub, over the hub's link (platform_dirtysock.cpp gives
// it the link's datagrams and the clocks; tests/test_two_player.cpp drives two of it against each other).
//
// The host waits with a code of its own for this wait (its short code, which finds it, then four random symbols:
// "XXXX-XXXX-YYYY" on its screen). A joiner who typed that code sends a signed request whose proof is bound to the
// whole code and to the joiner's own key (a request seen elsewhere proves nothing for another key; a code from an
// earlier wait proves nothing now). The host's gate counts wrong proofs (two_player_gate.h); a right one is not taken
// on its own: the host is asked ("<name> wants to join your two-player game", Yes / No) and the joiner is told to wait.
// Yes: the host's answer (the session's code, its START AT) until the joiner's ack (up to 3 s; another player's request
// is taken after 1 s without it); No, a cancel, another version or language, a clock too far off: a refusal (sent
// once, never resent). Every reply of the host carries the proof of the request it answers (echo): the joiner takes
// only replies to its own request (a refusal or a cancel seen elsewhere is not one). The joiner sends its ack again until
// the restart. Both restart on "go". The host's question has an id: an answer given to an earlier question (its joiner
// gone, another one asking since) decides nothing.
#ifndef B3NATIVE_TWO_PLAYER_PAIR_H
#define B3NATIVE_TWO_PLAYER_PAIR_H

#include "net_addr.h"
#include "online_auth.h"
#include "player_key.h"
#include "two_player_gate.h"
#include "../b3launcher/sign.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include <utility>

namespace b3native::online {

class TwoPlayerPairing {
public:
    enum State { kIdle, kWaiting, kAsking, kAnswered, kGo, kFailed };
    using Send = std::function<void(const Addr& to, const std::string& datagram)>;
    struct Me {
        const PlayerKey* key = nullptr;
        std::string name;
        std::uint64_t build = 0;      // the release (both must match)
        std::uint64_t text = 0;       // what the language settings decide: text_parts' three hashes (language, voices, disc)
        std::string setting;          // this player's LANGUAGE ("FR"; "" none) and VOICES -- a host says them in a refusal
        int voices = 1;
        // a joiner: the text its own install would give with another LANGUAGE / VOICES (language_plan.h; 0: cannot) and a
        // new attempt's nonce -- refused for another language, it joins with the host's settings when its text would match
        std::function<std::uint64_t(const std::string& setting, int voices)> plan_text;
        std::function<std::array<std::uint8_t, 8>()> new_nonce;
    };
    static constexpr std::uint64_t kResendMs = 300, kJoinWaitMs = 8000, kAskWaitMs = 60000, kAckWaitMs = 3000, kTakeOtherMs = 1000;
    static constexpr std::uint64_t kClockMs = 60000;   // (a message more than a minute off this computer's clock: refused)
    static constexpr const char* kSymbols = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";   // (the codes' symbols: online_ui's keypad)
    // what the language settings decide, as three 20-bit hashes in one word -- the game's text, the voices (narration,
    // DJ, training pictures), the disc -- so a refusal can say which differs
    enum TextPart : unsigned { kTextLanguage = 1, kTextVoices = 2, kTextDisc = 4 };
    static std::uint64_t text_parts(const std::string& language, const std::string& voices, const std::string& disc) {
        const auto h20 = [](const std::string& s) {
            std::uint64_t h = 1469598103934665603ull;
            for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
            return (h ^ (h >> 20) ^ (h >> 40)) & 0xFFFFFu;
        };
        return h20(language) | h20(voices) << 20 | h20(disc) << 40;
    }
    // eudisc (lead-approved): each player keeps their own language and voices (sent, not compared); only the disc part must
    // be the same
    static constexpr unsigned kTextCompared = kTextDisc;
    static bool text_refused(std::uint64_t a, std::uint64_t b) { return (text_differs(a, b) & kTextCompared) != 0; }
    static unsigned text_differs(std::uint64_t a, std::uint64_t b) {   // (which parts: TextPart bits)
        unsigned m = 0;
        for (unsigned k = 0; k < 3; ++k) if (((a >> (20 * k)) & 0xFFFFFu) != ((b >> (20 * k)) & 0xFFFFFu)) m |= 1u << k;
        return m;
    }

    // the code's symbols only, upper case (as typed or shown: dashes and spaces left out)
    static std::string norm(const std::string& code) {
        std::string n;
        for (char c : code) if (c != '-' && c != ' ') n += static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
        return n;
    }
    // a joiner's proof: the whole code (short code and the wait's four symbols), the joiner's key and its attempt's nonce
    // (the request carries the nonce in its echo field; a host takes each attempt once -- a replay of it is nothing)
    static std::array<std::uint8_t, 8> proof(const std::string& code, const Key32& joiner, const std::array<std::uint8_t, 8>& nonce = {}) {
        std::string m = "B3/twoplayer/3/" + norm(code) + "/";
        m.append(reinterpret_cast<const char*>(joiner.data()), joiner.size());
        m.append(reinterpret_cast<const char*>(nonce.data()), nonce.size());
        const auto h = b3launcher::sign::sha512(reinterpret_cast<const std::uint8_t*>(m.data()), m.size());
        std::array<std::uint8_t, 8> p{};
        for (std::size_t i = 0; i < p.size(); ++i) p[i] = h[i];
        return p;
    }

    TwoPlayerPairing(Me me, Send send) : me_(std::move(me)), send_(std::move(send)), own_text_(me_.text) {}

    // the host: a new wait (its code: `short_code` and four new symbols); `random4` from secure_random
    void host(const std::string& short_code, std::uint8_t boot_to, const std::array<std::uint8_t, 4>& random4) {
        reset();
        role_ = kHost;
        state_ = kWaiting;
        boot_to_ = boot_to > 4 ? 0 : boot_to;
        std::string w;
        for (std::uint8_t b : random4) w += kSymbols[b & 31];
        code_ = norm(short_code) + w;
    }
    // the code shown while hosting: "XXXX-XXXX-YYYY"
    std::string code_text() const {
        if (code_.size() != 12) return std::string();
        return code_.substr(0, 4) + "-" + code_.substr(4, 4) + "-" + code_.substr(8, 4);
    }
    // a joiner: the host found at `host_ep` (its key pinned) for the code typed (all twelve symbols)
    void join(const Addr& host_ep, const Fingerprint& pin, const std::string& code, std::uint64_t now, std::uint64_t wall,
              const std::array<std::uint8_t, 8>& nonce) {
        reset();
        me_.text = own_text_;   // (this player's own settings' text: an earlier adoption not kept)
        request(host_ep, pin, code, now, wall, nonce);
    }
    // the host's player: a request waits for its Yes / No -- the joiner as shown (name, number, key) and the question's id
    struct Asker { std::string name; std::uint16_t number = 0; Key32 key{}; unsigned id = 0; };
    bool asking(Asker* a) const {
        if (state_ != kAsking) return false;
        if (a) *a = Asker{asker_name_, asker_number_, asker_, ask_id_};
        return true;
    }
    // the host's answer to question `id` (another question since, or none now: nothing decided; false)
    bool decide(unsigned id, bool yes, std::uint64_t now, std::uint64_t wall, const std::array<std::uint8_t, 8>& session_code) {
        if (role_ != kHost || state_ != kAsking || id != ask_id_) return false;
        remember_decided(asker_, asker_nonce_);   // (this attempt decided: a replay of it never asks again)
        if (!yes) {
            refuse(asker_ep_, key_fingerprint(asker_), 'n', wall, asker_proof_);
            state_ = kWaiting;
            log("the host said no");
            return true;
        }
        peer_ = asker_ep_;
        peer_key_ = asker_;
        pin_ = key_fingerprint(asker_);
        token_ = session_code;
        peer_proof_ = asker_proof_;
        state_ = kAnswered;
        answered_at_ = now;
        until_ = now + kAckWaitMs;
        mine_ = make(PairMsg::kAccept, pin_, token_, boot_to_, wall, peer_proof_);
        send_(peer_, mine_);
        next_ = now + kResendMs;
        log("the host said yes: answered");
        return true;
    }
    // the host stops waiting, or the joiner gives up: a cancel to whoever was being answered
    void cancel(std::uint64_t wall) {
        if (role_ == kHost && (state_ == kAsking || state_ == kAnswered)) {
            const Addr to = state_ == kAsking ? asker_ep_ : peer_;
            const Key32 k = state_ == kAsking ? asker_ : peer_key_;
            send_(to, make(PairMsg::kCancel, key_fingerprint(k), {}, 0, wall, state_ == kAsking ? asker_proof_ : peer_proof_));
            log("cancelled: the other player told");
        } else if (role_ == kJoiner && state_ == kWaiting) {
            send_(peer_, make(PairMsg::kCancel, pin_, {}, 0, wall, my_proof_));
        }
        reset();
    }

    void arrived(const Addr& ep, const PairMsg& m, std::uint64_t now, std::uint64_t wall) {
        const bool clock_off = m.when + kClockMs < wall || m.when > wall + kClockMs;
        if (role_ == kHost) host_arrived(ep, m, now, wall, clock_off);
        else if (role_ == kJoiner) joiner_arrived(ep, m, now, wall, clock_off);
    }
    void tick(std::uint64_t now) {
        if (state_ == kAnswered && now >= until_) {   // (no ack: the host waits on)
            state_ = kWaiting;
            log("no answer from the other player: waiting again");
            return;
        }
        if (role_ == kJoiner && state_ == kWaiting && now >= until_) { fail("noanswer"); return; }
        const bool resend = (role_ == kJoiner && (state_ == kWaiting || state_ == kGo)) || (role_ == kHost && state_ == kAnswered);
        if (resend && !mine_.empty() && now >= next_) { send_(peer_, mine_); next_ = now + kResendMs; }
    }

    State state() const { return state_; }
    unsigned ask_id() const { return ask_id_; }
    bool host_role() const { return role_ == kHost; }
    bool told_to_wait() const { return role_ == kJoiner && waited_; }   // (the joiner: its host is asking its player)
    const std::string& why() const { return why_; }
    const Addr& peer() const { return peer_; }
    const Key32& peer_key() const { return peer_key_; }
    const Fingerprint& pin() const { return pin_; }
    const std::array<std::uint8_t, 8>& session_code() const { return token_; }
    // a joiner that took the host's LANGUAGE / VOICES for the session (its restart's arguments)
    bool adopted(std::string* setting, int* voices) const {
        if (adopted_ && setting) *setting = adopt_setting_;
        if (adopted_ && voices) *voices = adopt_voices_;
        return adopted_;
    }
    std::uint8_t boot_to() const { return boot_to_; }
    std::function<void(const std::string&)> log_line;

private:
    enum Role { kNoRole, kHost, kJoiner };
    // (capped as the gate's tables: once full, an attempt is not kept -- its replay could ask once more, nothing else)
    void remember_decided(const Key32& key, const std::array<std::uint8_t, 8>& nonce) {
        if (decided_.size() < PairGate::kMaxEntries) decided_.insert({key, nonce});
    }
    void request(const Addr& host_ep, const Fingerprint& pin, const std::string& code, std::uint64_t now, std::uint64_t wall,
                 const std::array<std::uint8_t, 8>& nonce) {
        role_ = kJoiner;
        state_ = kWaiting;
        peer_ = host_ep;
        pin_ = pin;
        until_ = now + kJoinWaitMs;
        code_ = norm(code);
        my_proof_ = proof(code, me_.key->pub, nonce);
        mine_ = make(PairMsg::kRequest, pin_, my_proof_, 0, wall, nonce);
        send_(peer_, mine_);
        next_ = now + kResendMs;
    }
    void reset() {
        role_ = kNoRole; state_ = kIdle; why_.clear(); mine_.clear(); gate_.reset(); waited_ = false;
        adopted_ = false; adopt_setting_.clear(); adopt_voices_ = 1;
        peer_ = Addr(); asker_ep_ = Addr(); peer_key_ = {}; asker_ = {}; pin_ = {}; token_ = {}; until_ = next_ = answered_at_ = 0;
        my_proof_ = asker_proof_ = peer_proof_ = {};
        asker_number_ = 0;   // (ask_id_ kept: an answer to a question of an earlier wait never matches)
        asker_nonce_ = {};
        decided_.clear();
    }
    void log(const std::string& l) { if (log_line) log_line(l); }
    void fail(const std::string& why) { state_ = kFailed; why_ = why; log("not started: " + why); }
    std::string make(std::uint8_t kind, const Fingerprint& to, const std::array<std::uint8_t, 8>& token, std::uint8_t boot_to, std::uint64_t wall,
                     const std::array<std::uint8_t, 8>& echo = {}) const {
        PairMsg m;
        m.echo = echo;
        m.when = wall;
        m.kind = kind;
        m.token = token;
        m.build = me_.build;
        m.boot_to = boot_to;
        m.text = me_.text;
        m.name = me_.name;
        return make_pair_msg(*me_.key, to, m);
    }
    void refuse(const Addr& to, const Fingerprint& fp, char why, std::uint64_t wall, const std::array<std::uint8_t, 8>& echo,
                std::uint8_t detail = 0, bool with_settings = false) {
        std::array<std::uint8_t, 8> t{};
        t[0] = static_cast<std::uint8_t>(why);
        t[1] = detail;
        if (with_settings) {   // (this host's LANGUAGE and VOICES: a joiner whose install gives the same text adopts them)
            for (std::size_t i = 0; i < 4 && i < me_.setting.size(); ++i) t[2 + i] = static_cast<std::uint8_t>(me_.setting[i]);
            t[6] = static_cast<std::uint8_t>(me_.voices);
        }
        send_(to, make(PairMsg::kRefuse, fp, t, 0, wall, echo));
    }
    void host_arrived(const Addr& ep, const PairMsg& m, std::uint64_t now, std::uint64_t wall, bool clock_off) {
        const Fingerprint fp = key_fingerprint(m.from);
        if (m.kind == PairMsg::kAccept && state_ == kAnswered && m.from == peer_key_ && m.token == token_) {   // the joiner's ack
            peer_ = ep;
            state_ = kGo;
            log("the joiner confirmed: both games restart");
            return;
        }
        if (m.kind == PairMsg::kCancel && ((state_ == kAsking && m.from == asker_ && m.echo == asker_proof_) ||
                                           (state_ == kAnswered && m.from == peer_key_ && m.echo == peer_proof_))) {
            remember_decided(asker_, asker_nonce_);
            state_ = kWaiting;   // (the joiner gave up: the question / the answer gone)
            log("the other player cancelled");
            return;
        }
        if (m.kind != PairMsg::kRequest || (state_ != kWaiting && state_ != kAsking && state_ != kAnswered)) return;
        const std::string addr = LinkEnd_endpoint(ep);
        if (clock_off) { refuse(ep, fp, 't', wall, m.token); log("a request refused: its clock is off"); return; }
        if (m.build != me_.build) { refuse(ep, fp, 'v', wall, m.token); log("a request refused: another version"); return; }
        if (text_refused(m.text, me_.text)) {   // (the refusal says which: its token's second byte, TextPart bits; then this host's settings)
            refuse(ep, fp, 'l', wall, m.token, static_cast<std::uint8_t>(text_differs(m.text, me_.text) & kTextCompared), true);
            log("a request refused: another language, voices or disc");
            return;
        }
        if (decided_.count({m.from, m.echo})) return;   // (an attempt already decided or refused: its replay is nothing)
        if (m.token != proof(code_, m.from, m.echo)) {   // (a right code always goes on: the host is asked)
            const PairGate::Verdict g = gate_.wrong(m.from, m.token, addr);
            if (g.answer) refuse(ep, fp, 'c', wall, m.token);
            if (g.fresh) log("a request refused: not this wait's code");
            return;
        }
        if (state_ == kAsking && m.from == asker_) { send_(ep, make(PairMsg::kWait, fp, {}, 0, wall, asker_proof_)); return; }   // (its resend)
        if (state_ == kAnswered && m.from == peer_key_) { send_(ep, mine_); return; }
        if (state_ == kAsking || (state_ == kAnswered && now < answered_at_ + kTakeOtherMs)) {
            refuse(ep, fp, 'b', wall, m.token);   // (the host is answering another player)
            remember_decided(m.from, m.echo);
            return;
        }
        if (state_ == kAnswered) log("no ack from the player answered: another player's request taken");
        state_ = kAsking;
        ++ask_id_;
        asker_ = m.from;
        asker_ep_ = ep;
        asker_name_ = m.name;
        asker_number_ = m.number;
        asker_proof_ = m.token;
        asker_nonce_ = m.echo;
        send_(ep, make(PairMsg::kWait, fp, {}, 0, wall, asker_proof_));
        log("a request: the host's player asked");
    }
    void joiner_arrived(const Addr& ep, const PairMsg& m, std::uint64_t now, std::uint64_t wall, bool clock_off) {
        if (key_fingerprint(m.from) != pin_ || (state_ != kWaiting && state_ != kGo)) return;
        if (m.echo != my_proof_) return;   // (a reply to another request: not this one's)
        if (m.kind == PairMsg::kRefuse && m.token[0] == 't') { fail("clock"); return; }   // (taken whatever its time: signed by the host)
        if (clock_off) { fail("clock"); return; }
        if (m.kind == PairMsg::kWait && state_ == kWaiting) {
            if (!waited_) log("the host is asking its player");
            waited_ = true;
            until_ = now + kAskWaitMs;
            return;
        }
        if (m.kind == PairMsg::kRefuse && state_ == kWaiting && m.token[0] == 'l' && !adopted_ && me_.plan_text && me_.new_nonce) {
            std::string setting;
            for (std::size_t i = 2; i < 6 && m.token[i]; ++i) setting += static_cast<char>(m.token[i]);
            const int voices = m.token[6];
            const bool letters = std::all_of(setting.begin(), setting.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
            const std::uint64_t mine = letters && (voices == 0 || voices == 1) ? me_.plan_text(setting, voices) : 0;
            if (mine != 0 && mine == m.text) {   // (this install gives the host's text with its settings: joined with them)
                adopted_ = true;
                adopt_setting_ = setting;
                adopt_voices_ = voices;
                me_.text = mine;
                waited_ = false;
                log("another language: the host's (" + (setting.empty() ? std::string("none") : setting) + ", voices " +
                    std::to_string(voices) + ") taken for the session, asking again");
                const std::string code = code_;
                const Addr host = peer_;
                const Fingerprint pin = pin_;
                request(host, pin, code, now, wall, me_.new_nonce());   // (a new attempt, the adopted text)
                return;
            }
        }
        if (m.kind == PairMsg::kRefuse && state_ == kWaiting) {
            const char w = static_cast<char>(m.token[0]);
            const unsigned d = m.token[1];
            fail(w == 'v' ? "differs" : w == 'l' ? (d & kTextLanguage ? "language" : d & kTextVoices ? "voices" : d & kTextDisc ? "disc" : "text")
                 : w == 'n' ? "said-no" : w == 'b' ? "busy" : "refused");
            return;
        }
        if (m.kind == PairMsg::kCancel) { fail("cancelled"); return; }
        if (m.kind == PairMsg::kAccept && state_ == kWaiting) {
            if (m.build != me_.build) { fail("differs"); return; }
            if (text_refused(m.text, me_.text)) {
                const unsigned d = text_differs(m.text, me_.text) & kTextCompared;
                fail(d & kTextLanguage ? "language" : d & kTextVoices ? "voices" : "disc");
                return;
            }
            peer_ = ep;
            peer_key_ = m.from;
            token_ = m.token;
            boot_to_ = m.boot_to;
            state_ = kGo;
            mine_ = make(PairMsg::kAccept, pin_, token_, boot_to_, wall);   // (the ack: sent again until the restart)
            send_(peer_, mine_);
            next_ = now + kResendMs;
            log("the host answered: both games restart");
        }
    }
    static std::string LinkEnd_endpoint(const Addr& ep) { return addr_text(with_port(ep, 0)); }

    Me me_;
    Send send_;
    std::uint64_t own_text_ = 0;   // (this player's own settings' text; me_.text: an adopted one for the attempt)
    Role role_ = kNoRole;
    State state_ = kIdle;
    std::string code_, why_, mine_, asker_name_;
    Addr peer_, asker_ep_;
    Key32 peer_key_{}, asker_{};
    Fingerprint pin_{};
    std::array<std::uint8_t, 8> token_{}, my_proof_{}, asker_proof_{}, peer_proof_{};
    std::uint16_t asker_number_ = 0;
    std::array<std::uint8_t, 8> asker_nonce_{};
    std::set<std::pair<Key32, std::array<std::uint8_t, 8>>> decided_;   // (this wait's attempts already decided or refused)
    unsigned ask_id_ = 0;
    std::uint8_t boot_to_ = 0;
    std::uint64_t until_ = 0, next_ = 0, answered_at_ = 0;
    bool waited_ = false;
    bool adopted_ = false;
    std::string adopt_setting_;
    int adopt_voices_ = 1;
    PairGate gate_;
};

}  // namespace b3native::online

#endif
