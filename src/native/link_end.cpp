#include "link_end.h"
#include <algorithm>
#include <cctype>

#include <chrono>
#include <cstdio>

namespace b3native::online {

std::string link_packet(char kind, std::uint32_t sess, const std::string& body) {
    std::string p(1, kind);
    for (int i = 3; i >= 0; --i) p += static_cast<char>(sess >> (8 * i));
    return p + body;
}

namespace {
// IPv6 step (d), wire 7: an address as 16 bytes (IPv4 mapped) and its port, big end first; all zero: none
void put_addr(std::string& d, const Addr& a) {
    d.append(reinterpret_cast<const char*>(a.b.data()), a.b.size());
    d += static_cast<char>(a.port >> 8);
    d += static_cast<char>(a.port & 255);
}
Addr get_addr(const std::string& d, std::size_t o) {
    Addr a;
    for (std::size_t i = 0; i < 16; ++i) a.b[i] = static_cast<std::uint8_t>(d[o + i]);
    a.port = static_cast<std::uint16_t>(static_cast<unsigned char>(d[o + 16]) << 8 | static_cast<unsigned char>(d[o + 17]));
    if (a.unspecified() || !a.port) return Addr();
    return a;
}
// an IPv6 candidate passed on: a public address to anyone, a home network's (ULA) or the loopback (checks) only behind the
// same router; link-local, tunnels (Teredo, 6to4) and the rest never (candidate_reach; 2026-12-14)
bool v6_for(const Addr& v6, bool same) {
    if (v6.unspecified() || v6.is_v4()) return false;
    const Reach r = candidate_reach(v6);
    return r == Reach::kAnyone || (same && (r == Reach::kSameRouter || addr_kind(v6) == AddrKind::kLoopback));
}
}  // namespace

std::uint64_t LinkEnd::now_ms() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}


bool LinkEnd::open(const Config& c) {
    const auto lk = lock();
    cfg_ = c;
    slow_.clear();
    deferred_.clear();
    if (threaded_) {   // netthread: the callbacks run on the game thread (recv), in order; the log as it comes
        auto& d = deferred_;
        if (c.notice) cfg_.notice = [&d, f = c.notice](const std::string& t) { d.push_back([f, t] { f(t); }); };
        if (c.table) cfg_.table = [&d, f = c.table](unsigned i, const Addr& ep, const Key32& k) { d.push_back([f, i, ep, k] { f(i, ep, k); }); };
        if (c.table_lan) cfg_.table_lan = [&d, f = c.table_lan](unsigned i, const Addr& ep) { d.push_back([f, i, ep] { f(i, ep); }); };
        if (c.table_v6) cfg_.table_v6 = [&d, f = c.table_v6](unsigned i, const Addr& ep) { d.push_back([f, i, ep] { f(i, ep); }); };
        if (c.confirmed) cfg_.confirmed = [&d, f = c.confirmed](unsigned i) { d.push_back([f, i] { f(i); }); };
        if (c.foreign) cfg_.foreign = [&d, f = c.foreign](const Addr& ep, const std::string& x) { d.push_back([f, ep, x] { f(ep, x); }); };
        if (c.who) cfg_.who = [&d, f = c.who](const Addr& ep, const Config::WhoAnswer& a) { d.push_back([f, ep, a] { f(ep, a); }); };
        if (c.mods_refused) cfg_.mods_refused = [&d, f = c.mods_refused](const std::string& n) { d.push_back([f, n] { f(n); }); };
        if (c.version_refused)
            cfg_.version_refused = [&d, f = c.version_refused](unsigned a, const std::string& r) { d.push_back([f, a, r] { f(a, r); }); };
        // (finding 4: renumber is not deferred -- the new hello made right after it must carry the new number; the host's
        // answer is not a sealed 'E', so it is read on the game thread (slow_, recv) and the call is that thread's)
        if (c.met) cfg_.met = [&d, f = c.met](const Key32& k, const std::string& n, std::uint16_t num) { d.push_back([f, k, n, num] { f(k, n, num); }); };
        if (c.who_state_of) cfg_.who_state_of = [&d, f = c.who_state_of](const Addr& ep, const Key32& k, std::uint8_t st) { d.push_back([f, ep, k, st] { f(ep, k, st); }); };
        if (c.invite) cfg_.invite = [&d, f = c.invite](const Addr& ep, const Invite& v) { d.push_back([f, ep, v] { f(ep, v); }); };
        if (c.presence_raw) cfg_.presence_raw = [&d, f = c.presence_raw](const Addr& ep, const std::string& r) { d.push_back([f, ep, r] { f(ep, r); }); };
        if (c.who_asked) cfg_.who_asked = [&d, f = c.who_asked](const Addr& ep, const Key32& k) { d.push_back([f, ep, k] { f(ep, k); }); };
    }
    if (!sock_.open(c.port, c.bind_ip, c.v6, c.bind_v6)) return false;
    std::string simtext = c.sim;
    if (const std::size_t k = simtext.find("cone"); k != std::string::npos) {   // (checks: a cone NAT's filter on this end)
        cone_ = true;
        simtext.erase(k, 4);
        while (!simtext.empty() && simtext.back() == ',') simtext.pop_back();
        while (!simtext.empty() && simtext.front() == ',') simtext.erase(0, 1);
        const std::size_t dd = simtext.find(",,");
        if (dd != std::string::npos) simtext.erase(dd, 1);
        say("link sim: cone (only datagrams from endpoints this socket sent to)");
    }
    if (!simtext.empty()) {
        NetSim::Config sc;
        if (!NetSim::parse(simtext, &sc)) {
            say("link sim: '" + c.sim + "' is not loss=,dup=,delay=,jitter=,seed= (off)");
        } else {
            sim_on_ = sc.on();
            sim_ = NetSim(sc);
            char b[160];
            std::snprintf(b, sizeof b, "link sim: loss %u%%, dup %u%%, delay %u ms +- %u, seed %llu (the link's packets as they arrive)", sc.loss_pct,
                          sc.dup_pct, sc.delay_ms, sc.jitter_ms, static_cast<unsigned long long>(sc.seed));
            say(b);
        }
    }
    return true;
}

// (the goodbye's two log lines: the computer's own clock, ms within ~2.7 h -- copies on one machine compare them: the
//  checks' time from a player's leave to its host's "gone")
static std::string wall_ms_text() {
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    return std::to_string(ms % 10000000);
}

void LinkEnd::close() {
    const auto lk = lock();
    sock_.close();
    slow_.clear();
    deferred_.clear();
    peers_.clear();
    ready_.clear();
    ready_of_.clear();
    ready_unreliable_.clear();
    ready_strangers_.clear();
    in_game_.clear();
    in_game_set_ = false;
    lost_.clear();
    hello_.clear();
    confirmed_ = false;
    rehello_since_ = 0;
    host_lost_ = false;
    host_done_ = false;
    host_bye_ = false;
    no_new_game_ = false;
    kicked_.clear();
    probes_.clear();         // (no probe or LAN ask of the last link's answered on the next)
    lan_probe_ = Probe{};
    told_other_host_ = false;
    told_version_ = false;
    hellos_stopped_ = false;
    given_ = 0;
}

void LinkEnd::send(const Addr& ep, const std::string& payload) {
    const auto lk_ = lock();   // (netthread)
    LinkPeer& p = peers_[ep];
    for (const auto& pk : p.ch.send(payload, now_ms()))   // (channel: none while the window is full; tick sends them)
        if (p.keyed) send_to(ep, seal_for(p, pk));
}

std::string LinkEnd::seal_for(LinkPeer& p, const std::string& plain) const {
    std::string h(1, 'E');
    h += static_cast<char>(kLinkWire);
    for (int i = 3; i >= 0; --i) h += static_cast<char>(p.sid >> (8 * i));   // (session10: the session's id)
    const std::uint64_t c = ++p.tx;
    for (int i = 7; i >= 0; --i) h += static_cast<char>(c >> (8 * i));
    return p.key.seal(h, my_side(), 0, c, plain);
}

bool LinkEnd::open_from(LinkPeer& p, const std::string& raw, std::string* plain) const {
    if (raw.size() < kSealHeader + LinkKey::kTag || raw[0] != 'E' || static_cast<unsigned char>(raw[1]) != kLinkWire) return false;
    std::uint32_t sid = 0;
    for (std::size_t i = 2; i < 6; ++i) sid = sid << 8 | static_cast<unsigned char>(raw[i]);
    if (sid != p.sid) return false;   // (session10: another session's)
    std::uint64_t c = 0;
    for (std::size_t i = 6; i < kSealHeader; ++i) c = c << 8 | static_cast<unsigned char>(raw[i]);
    if (!p.rx.fresh(c)) return false;   // (replayed, or older than the window)
    if (!p.key.open(raw, kSealHeader, my_side() ^ 1, 0, c, plain)) return false;
    p.rx.take(c);
    return true;
}

bool LinkEnd::send_unreliable(const Addr& ep, const std::string& payload) {
    const auto lk_ = lock();   // (netthread)
    const auto it = peers_.find(ep);
    if (it == peers_.end() || !it->second.keyed || it->second.wire < 2) {
        send(ep, payload);   // (a copy from before 'U', or not keyed yet: the channel, as before)
        return false;
    }
    LinkPeer& p = it->second;
    send_to(ep, seal_for(p, std::string(1, 'U') + payload));   // (the envelope's counter and window: taken once)
    ++u_sent_;
    return true;
}

void LinkEnd::say_wire(const Addr& ep) { send(ep, std::string("X") + static_cast<char>(kLinkWire)); }

const LinkPeer* LinkEnd::peer(const Addr& ep) const {
    const auto lk_ = lock();   // (netthread)
    const auto it = peers_.find(ep);
    return it == peers_.end() ? nullptr : &it->second;
}

std::size_t LinkEnd::keyed_peers() const {
    const auto lk_ = lock();   // (netthread)
    std::size_t n = 0;
    for (const auto& kv : peers_) n += kv.second.keyed;
    return n;
}

std::vector<std::pair<Addr, Key32>> LinkEnd::keyed_players() const {
    const auto lk_ = lock();   // (netthread)
    std::vector<std::pair<Addr, Key32>> v;
    for (const auto& kv : peers_)
        if (kv.second.keyed && kv.second.player != Key32{}) v.emplace_back(kv.first, kv.second.player);
    return v;
}

unsigned LinkEnd::give_index(const Key32& player, unsigned want) const {
    auto used_by_other = [&](unsigned i) {
        for (const auto& kv : peers_)
            if (kv.second.keyed && kv.second.index == i && kv.second.player != player) return true;
        return false;
    };
    const auto had = index_of_.find(player);
    if (had != index_of_.end() && !used_by_other(had->second)) return had->second;   // the same player back: its index
    if (want >= cfg_.first_index && want <= cfg_.last_index && !used_by_other(want)) {
        bool remembered = false;   // (an index another player key had is kept for it while others are free)
        for (const auto& kv : index_of_) remembered |= kv.second == want && kv.first != player;
        if (!remembered) return want;
    }
    for (int pass = 0; pass < 2; ++pass)
        for (unsigned i = cfg_.first_index; i <= cfg_.last_index; ++i) {
            if (used_by_other(i)) continue;
            bool remembered = false;
            for (const auto& kv : index_of_) remembered |= kv.second == i && kv.first != player;
            if (pass == 1 || !remembered) return i;
        }
    return 0;   // full
}

void LinkEnd::forget_oldest_known() {
    while (index_of_.size() > cfg_.max_known || hello_time_of_.size() > cfg_.max_known) {
        const Key32* oldest = nullptr;
        std::uint64_t at = ~std::uint64_t{0};
        for (const auto& [k, t] : heard_of_) {
            bool live = false;
            for (const auto& kv : peers_) live |= kv.second.keyed && kv.second.player == k;
            if (!live && t < at) { at = t; oldest = &k; }
        }
        if (!oldest) return;   // (all in: nothing to forget)
        const Key32 k = *oldest;
        index_of_.erase(k);
        hello_time_of_.erase(k);
        heard_of_.erase(k);
    }
}

void LinkEnd::on_hello(const Addr& from, const std::string& raw) {
    Hello h;
    if (!read_hello(raw, &h)) {
        if (bad_++ < 5) say("a hello from " + endpoint(from) + " that does not hold (dropped)");
        return;
    }
    if (!cfg_.key) return;
    if (std::find(kicked_.begin(), kicked_.end(), h.player) != kicked_.end()) return;   // (kicked: not taken again)
    if (cfg_.admit && !cfg_.admit(h.player)) {   // (Friends only: another player's hello not answered)
        if (bad_++ < 5) say(endpoint(from) + ": " + display_name(h.name, h.number) + " not taken: this game is for friends only");
        return;
    }
    if (h.mods != cfg_.mods) {   // another mod set: refused (the answer, index 0, says the host's mods); never a player here
        Ephemeral he;
        if (!make_ephemeral(&he)) return;
        send_to(from, make_answer(*cfg_.key, he, h.eph, 0, cfg_.name, {}, cfg_.mods, cfg_.mod_names));
        if (bad_++ < 5) say(endpoint(from) + ": " + display_name(h.name, h.number) + " not taken: another mod set");
        return;
    }
    // finding 1 (review: a replayed signed hello re-pointed a player's table entry; a joiner's network change did the same):
    // a hello for another host (the joiner's code pins another key) is not this one's
    if (h.host != Fingerprint{} && h.host != key_fingerprint(cfg_.key->pub)) {   // (refused: index 0, nothing taken -- the
        Ephemeral he;                                                              //  joiner's code then says which host it met)
        if (!make_ephemeral(&he)) return;
        send_to(from, make_answer(*cfg_.key, he, h.eph, 0, cfg_.name, {}, cfg_.mods, cfg_.mod_names));
        if (bad_++ < 5) say(endpoint(from) + ": a hello for another host (refused)");
        return;
    }
    // ... and one of a player keyed at another endpoint: the same hello (its fresh key) or an older one is a copy (a real
    // move of the same session is session10's, by its sealed datagrams), dropped; a newer one is that player back from
    // elsewhere (a new copy, a new network): its old session retired now, its index kept for the new one (no "gone")
    for (auto it = peers_.begin(); it != peers_.end(); ++it) {
        LinkPeer& q = it->second;
        if (it->first == from || !q.keyed || q.player != h.player) continue;
        if (q.eph == h.eph || h.time_ms <= q.hello_time) {
            if (bad_++ < 5) say(endpoint(from) + ": a copy of " + display_name(q.name, q.number) + "'s hello (older than its session at " +
                                endpoint(it->first) + "): dropped");
            return;
        }
        say(display_name(q.name, q.number) + " came back from " + endpoint(from) + ": its session at " + endpoint(it->first) + " retired");
        lost_.emplace_back(it->first);   // (its lobby sessions there end: RemoteSessions)
        peers_.erase(it);
        break;
    }
    // (gap 1: against the player's newest taken hello, its session live or not -- a live one's resent hello answered below)
    if (const auto ht = hello_time_of_.find(h.player); ht != hello_time_of_.end() && h.time_ms <= ht->second) {
        const auto pk = peers_.find(from);
        const bool resend = pk != peers_.end() && pk->second.keyed && pk->second.eph == h.eph;
        if (!resend) {
            if (bad_++ < 5) say(endpoint(from) + ": a copy of an earlier hello of " + display_name(h.name, h.number) + " (dropped)");
            return;
        }
    }
    const bool fresh = !peers_.count(from);   // (this hello makes its entry: taken back on a refusal below)
    if (fresh && peers_.size() >= cfg_.max_peers) return;
    LinkPeer& p = peers_[from];
    if (p.keyed && p.eph == h.eph) { send_to(from, p.answer); return; }   // the same hello again: the same answer
    if (p.keyed && h.time_ms <= p.hello_time) return;   // (finding 1: an older hello of the session here: a copy)
    if (p.keyed && p.player != h.player) {
        if (bad_++ < 5) say(endpoint(from) + ": another player's hello at a joined endpoint (ignored)");
        return;
    }
    const unsigned index = give_index(h.player, h.index);
    // (2026-12-24: a refused hello's entry, made by that hello, removed again -- kept, each endpoint refused while every
    //  index was in use stayed in the table for good, and a full table dropped every new hello until the link closed. An
    //  entry that was there before, keyed or not, stays)
    if (!index) {
        if (bad_++ < 5) say(endpoint(from) + ": " + display_name(h.name, h.number) + " not taken: every player index is in use");
        if (fresh) peers_.erase(from);
        return;
    }
    Ephemeral he;
    LinkKey k;
    if (!make_ephemeral(&he) || !session_key(he, h.eph, h.eph, he.pub, h.player, cfg_.key->pub, &k)) {
        if (fresh) peers_.erase(from);
        return;
    }
    const bool again = p.keyed;   // the same player with a new handshake (it came back): a new session
    if (again) p = LinkPeer{};
    p.key = k;
    p.keyed = true;
    key_session(p);
    p.player = h.player;
    p.eph = h.eph;
    p.hello_time = h.time_ms;
    hello_time_of_[h.player] = h.time_ms;   // (gap 1)
    p.name = h.name;
    p.index = index;
    index_of_[h.player] = index;
    heard_of_[h.player] = now_ms();
    forget_oldest_known();
    p.number = h.number;
    // (2026-12-12) another key with this name and number here (the host, or a player in): the joiner is told the
    // numbers its name has here, to take another and say hello again
    std::vector<std::uint16_t> clash;
    const std::string nm = clean_name(h.name);
    auto same_name = [&nm](const std::string& n) {
        const std::string o = clean_name(n);
        return o.size() == nm.size() && std::equal(o.begin(), o.end(), nm.begin(), [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
    };
    bool clashes = false;
    if (same_name(cfg_.name)) { clash.push_back(cfg_.key->number); clashes = cfg_.key->number == h.number; }
    for (const auto& [k, q] : peers_)
        if (&q != &p && q.keyed && q.player != h.player && same_name(q.name)) { clash.push_back(q.number); clashes = clashes || q.number == h.number; }
    if (!clashes) clash.clear();
    p.answer = make_answer(*cfg_.key, he, h.eph, index, cfg_.name, clash, cfg_.mods, cfg_.mod_names);
    say(endpoint(from) + " is " + display_name(h.name, h.number) + ", player " + std::to_string(index + 1) + (again ? " (again: a new session)" : "") +
        (clashes ? " (another player here has that name and number: it takes a new number)" : ""));
    send_to(from, p.answer);
    if (cfg_.table) cfg_.table(index, with_port(from, static_cast<std::uint16_t>(sock_.port() + 1 + index)), h.player);   // (the hosting copy's own game: where that player is)
    if (cfg_.met && !clashes) cfg_.met(h.player, h.name, h.number);
    send_table_to(from);                                          // the new player: every player
    say_wire(from);                                               // (netstack: this copy's wire version)
    if (no_new_game_) send(from, std::string(kGameOver, kGameOverSize));   // (keyed while "no new game": told now, after its welcome)
    // rendezvous: the joiner's game socket registers from its own port (this link's port + 1 + its index: online_link.h
    // game_port); a byte from here to that endpoint opens this side's router to it (dropped there: not sealed)
    send_to(with_port(from, static_cast<std::uint16_t>(sock_.port() + 1 + index)), std::string("p"));
    send_entry_to_all(p, from, from);                       // every other player: the new one
}

void LinkEnd::on_answer(const Addr& from, const std::string& raw) {
    if (cfg_.host || confirmed_ || hello_.empty() || from != cfg_.host_ep) return;
    Answer an;
    const AnswerVerdict v = judge_answer(raw, eph_.pub, cfg_.pinned ? &cfg_.pin : nullptr, &an);
    if (v == AnswerVerdict::kInvalid) return;
    if (v == AnswerVerdict::kRefusedMods || (v == AnswerVerdict::kTaken && an.mods != cfg_.mods)) {   // another mod set: no hellos more
        hello_.clear();
        hellos_stopped_ = true;   // (and no fresh ones: the fresh-hello timer would make one again)
        say("the host at " + endpoint(from) + " plays with another mod set (" + (an.mod_names.empty() ? std::string("none") : an.mod_names) +
            "): not joined");
        if (cfg_.mods_refused) cfg_.mods_refused(an.mod_names);
        return;
    }
    if (v == AnswerVerdict::kOtherHost) {   // not the host of the invite code: not taken (the hellos go on: the right host may answer)
        if (!told_other_host_) {
            told_other_host_ = true;
            const std::string got = display_name(an.name, an.number), want = fingerprint_hex(cfg_.pin);
            say("the host at " + endpoint(from) + " answered as " + got + ", not the host of the code (key " + want +
                "): not joined. Ask the host for a new invite code.");
            if (cfg_.notice) cfg_.notice("host-key\n" + endpoint(from) + "\n" + got + "\n" + want + "\n");
        }
        return;
    }
    // another player here has this name and number: a new number, a new hello (only when the list names this copy's own
    // number -- a real clash always does; hardening: a host cannot make a copy give up its number otherwise)
    const std::uint16_t mine = cfg_.key ? cfg_.key->number : 0;
    if (!an.clash.empty() && renumbered_ < 3 && std::find(an.clash.begin(), an.clash.end(), mine) != an.clash.end()) {
        ++renumbered_;
        const std::uint16_t was = cfg_.key ? cfg_.key->number : 0;
        if (cfg_.renumber) cfg_.renumber(an.clash);   // (finding 4: before new_handshake, on the game thread: see open())
        say("another player at the host has the name and number #" + number_text(was) + ": this copy's number is now #" +
            number_text(cfg_.key ? cfg_.key->number : 0) + "; a new hello");
        new_handshake();
        return;
    }
    LinkKey k;
    if (!cfg_.key || !session_key(eph_, an.eph, eph_.pub, an.eph, cfg_.key->pub, an.player, &k)) return;
    LinkPeer& p = peers_[from];
    p.key = k;
    p.keyed = true;
    key_session(p);
    p.player = an.player;
    p.name = an.name;
    confirmed_ = true;
    host_lost_ = false;
    host_done_ = false;
    host_bye_ = false;
    rehello_since_ = 0;
    given_ = an.index;
    p.number = an.number;
    say("the host is " + display_name(an.name, an.number) + (cfg_.pinned ? " (the invite code's)" : " (joined by its address: not pinned)") +
        "; this copy is player " + std::to_string(an.index + 1));
    if (cfg_.met) cfg_.met(an.player, an.name, an.number);
    if (cfg_.confirmed) cfg_.confirmed(an.index);
    say_wire(from);   // (netstack: this copy's wire version)
}

std::uint64_t LinkEnd::host_silent_ms() const {
    const auto lk_ = lock();   // (netthread)
    if (cfg_.host || !confirmed_) return 0;
    const std::uint64_t now = now_ms();
    if (const LinkPeer* p = peer(cfg_.host_ep); p && p->keyed && p->heard) return now > p->heard ? now - p->heard : 0;
    return host_lost_ && now > lost_at_ ? now - lost_at_ : 0;
}

namespace {
// NEARBY's answers: the LAN's private ranges and the loopback (10/8, 172.16/12, 192.168/16, 127/8)
bool private_address(const Addr& x) {
    if (!x.is_v4()) return false;
    const std::uint32_t ip = x.ip4();
    const unsigned a = ip >> 24, b = ip >> 16 & 255;
    return a == 10 || a == 127 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168);
}
}  // namespace

void LinkEnd::answer_who(const Addr& from, const std::string& raw) {
    const auto lk_ = lock();   // (netthread)
    // the short code's probe, a friend's ping, public games' (and NEARBY's, via the beacon): this copy's key, signed for its nonce
    const std::uint64_t now = now_ms();
    WhoNonce n;
    Key32 asker;
    // (the rate first: a signed ask costs a signature check, which waits for its turn like the answer -- hardening)
    WhoProof proof{};
    bool has_proof = false;
    if (cfg_.key && raw.size() == kWhoSize && !over(who_rate_, with_port(from, 0), 4, now) && read_who(raw, &n, &asker, &proof, &has_proof) &&
        (!cfg_.who_allowed || cfg_.who_allowed(asker, n, has_proof ? &proof : nullptr))) {   // (any copy: FRIENDS asks its friends too)
        std::uint8_t st = cfg_.who_state ? cfg_.who_state() : static_cast<std::uint8_t>(kWhoInLobby);
        if (cfg_.admit && cfg_.host && !cfg_.admit(asker)) st |= kWhoNotForYou;   // (Friends only: the asker would not be taken)
        send_to(from, make_who_answer(*cfg_.key, n, cfg_.name, st, cfg_.who_game ? cfg_.who_game(asker) : WhoGame{}));
        if (asker != Key32{} && cfg_.who_asked) cfg_.who_asked(from, asker);   // (a friend's ping: where it is reachable)
    }
}

void LinkEnd::probe_lan(std::uint32_t to, std::uint16_t beacon_port) { probe_lan(std::vector<std::uint32_t>{to}, beacon_port); }
void LinkEnd::probe_lan(const std::vector<std::uint32_t>& to, std::uint16_t beacon_port, const std::array<std::uint8_t, 32>* code_secret) {
    const auto lk_ = lock();   // (netthread)
    WhoNonce n;
    if (!secure_random(n.data(), n.size())) return;
    lan_probe_ = Probe{n, now_ms()};
    const WhoProof pr = code_secret ? who_proof(*code_secret, n) : WhoProof{};
    const std::string w = make_who(n, cfg_.key, code_secret ? &pr : nullptr);
    sock_.v4().set_broadcast();   // (each network's broadcast address too: allowed on the socket once, harmless for a check's one address)
    for (std::uint32_t ip : to) send_to(Addr::v4(ip, beacon_port), w);
}

void LinkEnd::probe(const Addr& ep, bool say_who, const std::array<std::uint8_t, 32>* code_secret) {
    const auto lk_ = lock();   // (netthread)
    WhoNonce n;
    if (!secure_random(n.data(), n.size())) return;
    if (probes_.size() > 64) probes_.clear();
    probes_[ep] = Probe{n, now_ms()};
    const WhoProof pr = code_secret ? who_proof(*code_secret, n) : WhoProof{};
    send_to(ep, make_who(n, say_who ? cfg_.key : nullptr, code_secret ? &pr : nullptr));
}

bool LinkEnd::over(std::map<Addr, std::pair<std::uint64_t, unsigned>>& m, const Addr& k, unsigned limit, std::uint64_t now) {
    if (!limit) return false;
    auto& [start, n] = m[k];
    if (now - start >= 1000) { start = now; n = 0; }
    if (++n <= limit) return false;
    if (dropped_++ % 1000 == 0) say("over the limit: " + std::to_string(dropped_) + " datagrams dropped so far");
    return true;
}

void LinkEnd::take(const Addr& from, const std::string& raw) {
    const std::uint64_t now = now_ms();
    if (now >= next_prune_) {   // (the limits' tables: senders quiet for two seconds forgotten)
        next_prune_ = now + 2000;
        for (auto* m : {&hello_rate_, &datagram_rate_, &who_rate_, &keyed_rate_, &invite_rate_})
            for (auto it = m->begin(); it != m->end();) it = now - it->second.first >= 2000 ? m->erase(it) : std::next(it);
        // (a probe never answered -- a friend's ping to an address gone quiet -- forgotten after 10 s)
        for (auto it = probes_.begin(); it != probes_.end();) it = now >= it->second.sent && now - it->second.sent >= 10000 ? probes_.erase(it) : std::next(it);
    }
    // finding 6, the review's check (the limit counted the relayed race too: a joiner in an all-relayed room can send the host
    // up to ~800 a second): a keyed session's sealed datagrams are counted against their own higher ceiling
    // (keyed_datagrams_per_s), not this one -- the ones that do not open are (below)
    const auto keyed_from = peers_.find(from);
    const bool sealed_keyed = keyed_from != peers_.end() && keyed_from->second.keyed && !raw.empty() && raw[0] == 'E';
    if (!sealed_keyed && over(datagram_rate_, from, cfg_.datagrams_per_s, now)) {
        if (!raw.empty() && raw[0] == 'I') say_invite_drop(from, "that endpoint over its datagrams a second", now);
        return;
    }
    if (sealed_keyed && over(keyed_rate_, from, cfg_.keyed_datagrams_per_s, now)) return;   // (their own ceiling)
    if (!raw.empty() && raw[0] == 'd') {   // (the DHT's, on this socket: the link's are 'H' 'h' 'g' and the channel's)
        if (cfg_.foreign) cfg_.foreign(from, raw);
        return;
    }
    if (!raw.empty() && raw[0] == 'W') { answer_who(from, raw); return; }
    if (!raw.empty() && raw[0] == 'I') {   // a friend's invite (signed; the caller takes it from friends only)
        // (2026-12-15: an invite had been lost in checks -- every copy on one address, the friends' pings using up the
        // address's 'who' budget: invites have their own; each one dropped here is said, with why)
        Invite v;
        if (!cfg_.key || !cfg_.invite) { say_invite_drop(from, "no key / no taker here", now); return; }
        if (over(invite_rate_, with_port(from, 0), 8, now)) { say_invite_drop(from, "too many from that address", now); return; }
        if (!read_invite(raw, key_fingerprint(cfg_.key->pub), &v)) { say_invite_drop(from, "not signed for this player", now); return; }
        if (v.version != version::auth()) {   // (another version's, its signature good: the caller's gate, then this copy's version said back)
            if (cfg_.invite_version && cfg_.invite_version(from, v)) {
                send_to(from, version::answer(cfg_.release, raw));
                say("an invite of version " + std::to_string(v.version) + " from " + endpoint(from) + ": this copy's (" +
                    std::to_string(version::auth()) + (cfg_.release.empty() ? std::string() : ", " + cfg_.release) + ") said back");
            } else {
                say_invite_drop(from, "another version's, not taken", now);
            }
            return;
        }
        cfg_.invite(from, v);
        return;
    }
    if (!raw.empty() && raw[0] == 'Z') {   // a friend's new presence id (signed and sealed: the caller opens it from friends only)
        if (!cfg_.key || !cfg_.presence_raw || raw.size() != kPresenceRawSize) return;
        if (over(invite_rate_, with_port(from, 0), 8, now)) return;
        cfg_.presence_raw(from, raw);
        return;
    }
    if (!raw.empty() && raw[0] == 'T') {   // twoplayer: a pairing message (signed; its own budget, as invites)
        PairMsg m;
        if (!cfg_.key || !cfg_.two_player) return;
        if (over(invite_rate_, with_port(from, 0), 8, now)) return;
        if (!read_pair_msg(raw, key_fingerprint(cfg_.key->pub), &m)) return;
        cfg_.two_player(from, m);
        return;
    }
    if (!raw.empty() && raw[0] == 'w') {
        auto pr = probes_.find(from);
        Config::WhoAnswer w;
        // (this address's own probe first, then NEARBY's / the code's LAN ask -- a probe of the same
        //  address never answered kept the LAN's answer from being tried at all)
        const bool lan = lan_probe_.sent && now - lan_probe_.sent < 3000 && private_address(from);   // (NEARBY's)
        if (pr != probes_.end() && read_who_answer(raw, pr->second.nonce, &w.key, &w.name, &w.number, &w.state, &w.code_salt, &w.game)) {
            w.rtt_ms = now >= pr->second.sent ? now - pr->second.sent : 0;
            probes_.erase(pr);
            if (cfg_.who) cfg_.who(from, w);
            if (cfg_.who_state_of) cfg_.who_state_of(from, w.key, w.state);
        } else if (lan && read_who_answer(raw, lan_probe_.nonce, &w.key, &w.name, &w.number, &w.state, &w.code_salt, &w.game)) {
            w.rtt_ms = now - lan_probe_.sent;
            w.lan = true;
            if (cfg_.who) cfg_.who(from, w);
            if (cfg_.who_state_of) cfg_.who_state_of(from, w.key, w.state);
        }
        return;
    }
    if (!raw.empty() && raw[0] == 'H') {
        // another version's hello (its byte [1], at the same place since version 3): this copy's version said back, unsealed
        // and rate-limited per address as the other unauthenticated answers (online_version.h); never read further
        const int v = version::hello_version(raw);
        if (v >= 0 && (static_cast<unsigned>(v) != version::auth() || (cfg_.test_newer && cfg_.host))) {
            if (cfg_.host && !over(who_rate_, with_port(from, 0), 4, now)) {
                if (cfg_.test_newer) send_to(from, version::answer("9.9", raw, version::auth() + 1));   // (checks)
                else send_to(from, version::answer(cfg_.release, raw));
                say("a hello of version " + std::to_string(v) + " from " + endpoint(from) + ": this copy's (" + std::to_string(version::auth()) +
                    (cfg_.release.empty() ? std::string() : ", " + cfg_.release) + ") said back");
            }
            return;
        }
        if (cfg_.host && !over(hello_rate_, with_port(from, 0), cfg_.hellos_per_s, now)) on_hello(from, raw);
        return;
    }
    if (!raw.empty() && raw[0] == 'N') {   // the host runs another version (a joiner still saying hello to it)
        unsigned a = 0, lo = 0;
        std::string rel;
        // (only an 'N' that echoes this copy's own hello: one forged from the host's address is dropped -- hardening)
        if (!cfg_.host && !told_version_ && !hello_.empty() && from == cfg_.host_ep && version::read_answer(raw, hello_, &a, &lo, &rel) && a != version::auth()) {
            told_version_ = true;
            hello_.clear();   // (no more hellos: it will not take them)
            hellos_stopped_ = true;
            say("the host at " + endpoint(from) + " runs another version (" + std::to_string(a) + (rel.empty() ? std::string() : ", " + rel) +
                "; this copy " + std::to_string(version::auth()) + "): not joined");
            if (cfg_.version_refused) cfg_.version_refused(a, rel);
        } else if (cfg_.version_answer) {
            cfg_.version_answer(from, raw);   // (perhaps an invite's answer: the caller matches it to one it sent)
        }
        return;
    }
    if (!raw.empty() && raw[0] == 'h') {
        on_answer(from, raw);
        return;
    }
    if (!raw.empty() && raw[0] == 'g') {   // a player's game socket registering (the host; 'R' / 'A' are the channel's)
        if (cfg_.host) on_registration(from, raw);
        return;
    }
    auto it = peers_.find(from);
    std::string pk = raw;
    if ((it == peers_.end() || !it->second.keyed) && take_moving(from, raw, now)) return;   // (session10: a session moving here)
    if (it == peers_.end() || !it->second.keyed || !open_from(it->second, raw, &pk)) {
        if (sealed_keyed) over(datagram_rate_, from, cfg_.datagrams_per_s, now);   // (finding 6: what does not open counts)
        if (bad_++ < 5) say("a packet from " + endpoint(from) + " without a valid tag (dropped)");
        return;
    }
    if (!pk.empty() && pk[0] == 'M' && pk.size() == 9) {   // session10: a challenge on a path: answered on it
        send_to(from, seal_for(it->second, "m" + pk.substr(1)));
        return;
    }
    it->second.heard = now;
    if (pk.size() == 2 && pk[0] == 'B') {   // (a goodbye: this peer leaves -- the timeout's way at the next tick)
        if (!cfg_.host && from != cfg_.host_ep) return;   // (a joiner: only its host's)
        if (!cfg_.host && pk[1] == 1 && !host_done_) {
            host_done_ = true;
            say("the host: this game is over, no new one");
        }
        it->second.bye = true;
        return;
    }
    if (!pk.empty() && pk[0] == 'U') {   // netstack: an unreliable datagram (never resent: taken once, in any order)
        ++u_taken_;
        push_ready(from, pk.substr(1), false);
        return;
    }
    std::string reply;
    // (its share full: the packet's acknowledgements of ours taken, its data not -- neither kept nor acknowledged, its
    // channel sends it again later)
    const bool room = room_for(from, it->second, true);
    if (!room && !pk.empty() && pk[0] == 'R' && ready_refused_++ % 1000 == 0)
        say("reliable data from " + endpoint(from) + " not taken yet: its share of the payloads not yet taken is full (sent again later)");
    for (auto& x : it->second.ch.receive(pk, now, &reply, room)) {
        if (x.empty() || x == "K") continue;   // a keepalive
        if (x[0] == 'X') {   // netstack: the peer's wire version (once, after the handshake)
            if (x.size() >= 2) it->second.wire = static_cast<std::uint8_t>(x[1]);
            continue;
        }
        if (x[0] == 'P') {        // the host's table (a joiner takes it only from its host)
            if (!cfg_.host && from == cfg_.host_ep)
                for (std::size_t o = 1; o + kTableEntry <= x.size(); o += kTableEntry) {
                    const unsigned idx = static_cast<unsigned char>(x[o]);
                    if (idx > kMaxPlayerIndex) continue;
                    const Addr ep = get_addr(x, o + 1);   // (none: the player gone)
                    Key32 pk{};
                    for (std::size_t b = 0; b < 32; ++b) pk[b] = static_cast<std::uint8_t>(x[o + 1 + kAddrBytes + b]);
                    const Addr lan = get_addr(x, o + 1 + kAddrBytes + 32);           // netstep7: its LAN candidate
                    const Addr v6 = get_addr(x, o + 1 + 2 * kAddrBytes + 32);        // IPv6 step d: its IPv6 candidate
                    if (idx == 0) {   // (the host's own: its IPv6 candidate only -- its game socket is where the joiner joined)
                        if (cfg_.table_v6) cfg_.table_v6(0, v6);
                        continue;
                    }
                    if (cfg_.table) cfg_.table(idx, ep, pk);
                    if (cfg_.table_lan) cfg_.table_lan(idx, ep.unspecified() ? Addr() : lan);
                    if (cfg_.table_v6) cfg_.table_v6(idx, ep.unspecified() ? Addr() : v6);
                }
            continue;
        }
        if (x.size() == kGameOverSize && x.compare(0, kGameOverSize, kGameOver, kGameOverSize) == 0) {   // the host: this game over, no new one
            if (!cfg_.host && from == cfg_.host_ep && !host_done_) {
                host_done_ = true;
                say("the host: this game is over, no new one");
            }
            continue;
        }
        push_ready(from, std::move(x), true);
    }
    if (!reply.empty()) send_to(from, seal_for(it->second, reply));
}

void LinkEnd::drain(std::uint64_t now) {
    Addr i;
    std::string d;
    // (netthread: on the network thread only the sealed channel datagrams are taken; the rest wait for the game thread)
    const auto take_or_keep = [&](const Addr& from, std::string& x) {
        if (threaded_ && (x.empty() || x[0] != 'E')) {
            // (finding 5: at most kMaxSlow waiting for the game thread -- a flood of strangers' datagrams cannot grow it
            // without end; past it dropped, counted, said now and then)
            if (slow_.size() >= kMaxSlow) {
                if (slow_dropped_++ % 1000 == 0)
                    say("the game thread's queue is full: " + std::to_string(slow_dropped_) + " datagrams dropped so far");
                return;
            }
            slow_.emplace_back(from, std::move(x));
        }
        else take(from, x);
    };
    while (sock_.recv(&i, &d)) {
        if (cone_ && !sent_to_.count(i)) {   // (the cone NAT's filter: a stranger's first datagram dropped)
            if (cone_dropped_++ < 5) say("link sim: cone: a datagram from " + endpoint(i) + " dropped (never sent to)");
            continue;
        }
        if (!sim_on_) { take_or_keep(i, d); continue; }
        const Addr key = i;   // (the sim keeps an int per datagram: the sender, by number)
        auto f = sim_id_.find(key);
        if (f == sim_id_.end()) { f = sim_id_.emplace(key, static_cast<int>(sim_key_.size())).first; sim_key_.push_back(key); }
        sim_.arrive(f->second, d, now);
    }
    if (sim_on_) {
        int k;
        while (sim_.take(now, &k, &d)) {
            take_or_keep(sim_key_[static_cast<std::size_t>(k)], d);
        }
    }
}

void LinkEnd::key_session(LinkPeer& p) {
    static const char kCtx[] = "B3LINK/sid";
    std::uint8_t id[4];
    b3launcher::sign::blake2b_keyed(id, sizeof id, p.key.k.data(), p.key.k.size(), reinterpret_cast<const std::uint8_t*>(kCtx), sizeof kCtx - 1);
    p.sid = static_cast<std::uint32_t>(id[0]) << 24 | static_cast<std::uint32_t>(id[1]) << 16 | static_cast<std::uint32_t>(id[2]) << 8 | id[3];
}

bool LinkEnd::take_moving(const Addr& from, const std::string& raw, std::uint64_t now) {
    if (raw.size() < kSealHeader + LinkKey::kTag || raw[0] != 'E' || static_cast<unsigned char>(raw[1]) != kLinkWire) return false;
    std::uint32_t sid = 0;
    for (std::size_t i = 2; i < 6; ++i) sid = sid << 8 | static_cast<unsigned char>(raw[i]);
    const Addr to = from;
    for (auto it = peers_.begin(); it != peers_.end(); ++it) {
        LinkPeer& q = it->second;
        if (!q.keyed || q.sid != sid) continue;
        std::string pk;
        if (!open_from(q, raw, &pk)) return false;   // (its id, not its key: a stranger's; dropped)
        if (!pk.empty() && pk[0] == 'm' && pk.size() == 9 && q.mig_to == to && pk.compare(1, 8, q.mig_nonce) == 0) {
            // the answer came from there: the session moves (its index, channel and keys as they are)
            const Addr old = it->first;
            LinkPeer moved = std::move(q);
            moved.mig_to = Addr();
            moved.mig_at = 0;
            moved.mig_nonce.clear();
            moved.heard = now;
            peers_.erase(it);
            peers_[to] = std::move(moved);
            if (!cfg_.host && old == cfg_.host_ep) cfg_.host_ep = from;   // (the host moved)
            sent_to_.insert(to);
            moved_.emplace_back(old, to);   // (finding 3: the lobby's sessions follow it)
            say(endpoint(old) + " moved to " + endpoint(from) + " (the same session: its address changed)");
            return true;
        }
        if (q.mig_to != to || now >= q.mig_at + 1000) {   // a challenge there (again after a second)
            std::uint8_t n[8];
            if (!secure_random(n, sizeof n)) return true;
            q.mig_to = to;
            q.mig_at = now;
            q.mig_nonce.assign(reinterpret_cast<const char*>(n), sizeof n);
            send_to(from, seal_for(q, "M" + q.mig_nonce));
        }
        return true;   // (its payload not taken from there yet: the channel sends it again once moved)
    }
    return false;
}

void LinkEnd::rebind_v6(const Addr& bind) {
    const auto lk = lock();
    rebind6_ = bind;
    rebind6_want_ = true;
    if (!threaded_) apply_rebind();   // (one thread: nothing waits on the sockets now)
}
void LinkEnd::apply_rebind() {
    if (!rebind6_want_) return;
    rebind6_want_ = false;
    const Addr was = sock_.v6_addr();
    const bool ok = sock_.rebind_v6(rebind6_);
    cfg_.bind_v6 = rebind6_;
    say(std::string("IPv6: ") + (was.unspecified() ? "none" : addr_short(was)) + " -> " +
        (ok ? addr_short(sock_.v6_addr()) : std::string("none (IPv4 only)")));
}

bool LinkEnd::rebind_for_tests(std::uint16_t port) {
    const auto lk = lock();
    sock_.close();
    return sock_.open(port, cfg_.bind_ip, cfg_.v6, cfg_.bind_v6);
}

void LinkEnd::run_deferred() {
    while (!deferred_.empty()) {   // (a callback may queue more: taken in turn)
        std::vector<std::function<void()>> now;
        now.swap(deferred_);
        for (auto& f : now) f();
    }
}

void LinkEnd::pump(int wait_ms) {
    if (!sock_.is_open()) return;
    sock_.wait(wait_ms);   // (not under the lock: the game thread is not held while nothing comes)
    // (try: a game thread that holds the lock to stop this thread is never waited on by it)
    std::unique_lock<std::recursive_mutex> lk(m_, std::try_to_lock);
    if (!lk.owns_lock() || !sock_.is_open()) return;
    apply_rebind();   // (this thread waits on the sockets: a rebind asked for is done here, between waits)
    drain(now_ms());
    tick();
}

bool LinkEnd::recv(Addr* ep, std::string* payload) {
    const auto lk = lock();
    const std::uint64_t now = now_ms();
    if (threaded_) {   // netthread: what the network thread kept for the game thread, then the callbacks
        while (!slow_.empty()) {
            auto [from, d] = std::move(slow_.front());
            slow_.pop_front();
            take(from, d);
        }
        run_deferred();
    } else {
        drain(now);
    }
    if (ready_.empty()) return false;
    Ready& r = ready_.front();
    *ep = r.from;
    *payload = std::move(r.d);
    if (auto it = ready_of_.find(r.from); it != ready_of_.end() && --it->second == 0) ready_of_.erase(it);
    if (!r.reliable)
        if (auto it = ready_unreliable_.find(r.from); it != ready_unreliable_.end() && --it->second == 0) ready_unreliable_.erase(it);
    if (r.stranger)
        if (auto it = ready_strangers_.find(with_port(r.from, 0)); it != ready_strangers_.end() && --it->second == 0) ready_strangers_.erase(it);
    ready_.pop_front();
    return true;
}

std::string LinkEnd::game_registration(const Addr& lan_ep, const Addr& v6_ep) {
    const auto lk_ = lock();   // (netthread)
    if (cfg_.host || !confirmed_) return "";
    const auto it = peers_.find(cfg_.host_ep);
    if (it == peers_.end() || !it->second.keyed) return "";
    // netstack: 'g' 3 index(1) counter(8), authenticated (an AEAD over nothing: the header is its associated data); its
    // kind in the nonce keeps it apart from the link's 'E' under the same key
    std::string d(1, 'g');
    d += static_cast<char>(kLinkWire);
    d += static_cast<char>(given_);
    const std::uint64_t c = ++reg_ctr_;
    for (int i = 7; i >= 0; --i) d += static_cast<char>(c >> (8 * i));
    std::string body;   // netstep7: the socket's own address; IPv6 step d: and its IPv6 one (sealed: only the host reads them)
    put_addr(body, lan_ep);
    put_addr(body, v6_ep);
    return it->second.key.seal(d, my_side(), 0, c, body);
}

void LinkEnd::on_registration(const Addr& from, const std::string& raw) {
    if (raw.size() != 1 + 1 + 1 + 8 + 2 * kAddrBytes + LinkKey::kTag || static_cast<unsigned char>(raw[1]) != kLinkWire) return;
    const unsigned index = static_cast<unsigned char>(raw[2]);
    for (auto& kv : peers_) {
        LinkPeer& p = kv.second;
        if (!p.keyed || p.index != index) continue;
        std::uint64_t c = 0;
        for (int i = 0; i < 8; ++i) c = c << 8 | static_cast<unsigned char>(raw[3 + static_cast<std::size_t>(i)]);
        std::string body;
        // (finding 1: not this session's: the next one with the index may be it -- a player back from elsewhere)
        if (!p.key.open(raw, 11, my_side() ^ 1, 0, c, &body) || body.size() != 2 * kAddrBytes) continue;
        if (c <= p.reg_ctr) return;    // (an old one again)
        p.reg_ctr = c;
        Addr lan_ep = get_addr(body, 0), v6_ep = get_addr(body, kAddrBytes);
        if (!lan_ep.is_v4()) lan_ep = Addr();                                   // (the LAN candidate: IPv4)
        if (v6_ep.is_v4() || candidate_reach(v6_ep) == Reach::kNobody) {         // (IPv6: one that someone may be given)
            if (addr_kind(v6_ep) != AddrKind::kLoopback) v6_ep = Addr();          //  (the loopback: checks on one machine)
        }
        if (p.game == from && p.game_lan == lan_ep && p.game_v6 == v6_ep) return;
        p.game = from;
        p.game_lan = lan_ep;
        p.game_v6 = v6_ep;
        say("player " + std::to_string(index + 1) + "'s game socket is " + endpoint(from) + " as its router shows it");
        if (cfg_.table) cfg_.table(index, from, p.player);   // (the hosting copy's own game: there)
        // IPv6 step d: and its IPv6 candidate (the hosting copy's own game probes it too: the pair host-joiner proves itself
        // over IPv6 as any pair does; the live check found the host left out)
        if (cfg_.table_v6) cfg_.table_v6(index, p.game_v6);
        // (netstep7: its LAN candidate goes only to players behind the same outside address -- send_entry_to_all; the
        // hosting copy's own game takes none: it does not know its own outside address)
        send_entry_to_all(p, from, Addr());                    // (everyone: punch to there)
        return;
    }
}

bool LinkEnd::endpoint_of(unsigned index, Addr* ep) const {
    const auto lk_ = lock();   // (netthread)
    for (const auto& kv : peers_)
        if (kv.second.keyed && kv.second.index == index) {
            *ep = kv.first;
            return true;
        }
    return false;
}

bool LinkEnd::player_of(unsigned index, Key32* player) const {
    const auto lk_ = lock();   // (netthread)
    for (const auto& kv : peers_)
        if (kv.second.keyed && kv.second.index == index) {
            *player = kv.second.player;
            return true;
        }
    return false;
}

// ---- RelayHub ----

bool RelayHub::allow(unsigned from, unsigned to, std::size_t bytes, std::uint64_t now) {
    auto& [start, n, b] = rate_[{from, to}];
    if (now - start >= 1000) { start = now; n = 0; b = 0; }
    if (n + 1 > max_n_ || b + bytes > max_b_) { ++dropped_; return false; }
    ++n;
    b += bytes;
    return true;
}

bool RelayHub::on_payload(LinkEnd& link, const Addr& ep, const std::string& d, int my_index,
                          const std::function<void(unsigned, std::string)>& local) {
    if (d.size() < 2 || d[0] != 'V') return false;
    const LinkPeer* from = link.peer(ep);
    if (!from || !from->keyed || !from->index) return true;
    const unsigned to = static_cast<unsigned char>(d[1]);
    if (to == from->index || d.size() > 2 + 1600) { ++dropped_; return true; }
    if (!allow(from->index, to, d.size() - 2, LinkEnd::now_ms())) return true;
    if (static_cast<int>(to) == my_index) {
        if (local) local(from->index, d.substr(2));
        ++passed_;
        return true;
    }
    Addr tep;
    if (!link.endpoint_of(to, &tep)) { ++dropped_; return true; }
    std::string out(1, 'V');
    out += static_cast<char>(from->index);
    out += d.substr(2);
    link.send_unreliable(tep, out);   // (netstack: a race datagram: never resent, never held behind a lost one)
    ++passed_;
    return true;
}

void LinkEnd::new_handshake() {
    hello_.clear();
    confirmed_ = false;
    next_hello_ = 0;
    if (!cfg_.key || !make_ephemeral(&eph_)) return;
    // finding 1: the hello's time (this copy's clock) and the host it is for (the code's pinned key; none for an address)
    const std::uint64_t wall = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch()).count());
    // (never the same or older than this copy's last: a clock set back; from the key's clock, not over a restart either)
    hello_time_ = cfg_.hello_clock ? cfg_.hello_clock->next() : std::max(wall, hello_time_ + 1);
    hello_ = make_hello(*cfg_.key, eph_, cfg_.want_index, cfg_.name, cfg_.mods, hello_time_, cfg_.pinned ? cfg_.pin : Fingerprint{});
    hello_made_ = now_ms();
}

// the table: every keyed joiner's game socket (its address, the port its copy binds: the host's link port + 1 + its index)
// and its player key; 16 entries a payload
std::string LinkEnd::table_entry(const LinkPeer& p, const Addr& ep, const Addr& to) const {
    // (ep unspecified: the player gone -- every address none)
    std::string t(1, static_cast<char>(p.index));
    Addr out;
    if (!ep.unspecified()) {
        out = with_port(ep, static_cast<std::uint16_t>(sock_.port() + 1 + p.index));
        if (!p.game.unspecified()) out = p.game;   // (its game socket as its router shows it: where the others punch to)
    }
    put_addr(t, out);
    t.append(reinterpret_cast<const char*>(p.player.data()), p.player.size());
    // netstep7: its LAN candidate, only for a recipient behind the same outside address (none: none, gone, or a stranger)
    const bool same = !out.unspecified() && !to.unspecified() && to.same_host(out);
    put_addr(t, same && p.game_lan.is_v4() && !p.game_lan.unspecified() ? p.game_lan : Addr());
    // IPv6 step d: its IPv6 candidate -- a public one to everyone, a home network's or the loopback only behind the same router
    put_addr(t, !out.unspecified() && v6_for(p.game_v6, same) ? p.game_v6 : Addr());
    return t;
}
std::string LinkEnd::own_entry_for(const Addr& to) const {   // (index 0: no outside address -- a joiner has the host's from
    std::string t(1, '\0');                                   //  its join -- no LAN one)
    put_addr(t, Addr());
    if (cfg_.key) t.append(reinterpret_cast<const char*>(cfg_.key->pub.data()), cfg_.key->pub.size());
    else t.append(32, '\0');
    put_addr(t, Addr());
    // (a home network's or the loopback: only to a joiner whose link comes from this side of the router)
    const AddrKind k = addr_kind(to);
    put_addr(t, v6_for(own_v6_, k == AddrKind::kLoopback || k == AddrKind::kPrivate || k == AddrKind::kUla) ? own_v6_ : Addr());
    return t;
}
void LinkEnd::set_own_game_v6(const Addr& v6) {
    const auto lk_ = lock();   // (netthread)
    const Addr v = v6_for(v6, true) ? v6 : Addr();   // (kept as given; each joiner's copy filtered in send_table_to)
    if (!cfg_.host || v == own_v6_) return;
    own_v6_ = v;
    say(std::string("this copy's game socket over IPv6: ") + (v.unspecified() ? std::string("none") : endpoint(v)));
    for (const auto& kv : peers_)
        if (kv.second.keyed && kv.second.index) send(kv.first, "P" + own_entry_for(kv.first));
}
void LinkEnd::send_table_to(const Addr& ep) {
    std::string t(1, 'P');
    int n = 0;
    for (const auto& kv : peers_) {
        if (!kv.second.keyed || !kv.second.index) continue;
        t += table_entry(kv.second, kv.first, ep);
        if (++n == 16) { send(ep, t); t.resize(1); n = 0; }
    }
    if (!own_v6_.unspecified()) { t += own_entry_for(ep); ++n; }   // (IPv6 step d: the host's own IPv6 candidate)
    if (n) send(ep, t);
}
void LinkEnd::send_gone_to_all(const std::string& entry) {
    if (!cfg_.host) return;
    for (const auto& kv : peers_)
        if (kv.second.keyed) send(kv.first, "P" + entry);
}
void LinkEnd::send_entry_to_all(const LinkPeer& p, const Addr& ep, const Addr& except) {
    if (!cfg_.host) return;
    for (const auto& kv : peers_)
        if (kv.second.keyed && kv.first != except) send(kv.first, "P" + table_entry(p, ep, kv.first));   // (netstep7: each its own entry)
}

void LinkEnd::tick() {
    const auto lk_ = lock();   // (netthread)
    const std::uint64_t now = now_ms();
    if (!cfg_.host && !confirmed_ && rehello_since_ && !host_lost_ && now >= rehello_since_ + ReliableChannel::kLostMs) {
        host_lost_ = true, lost_at_ = now;   // (its host, asked again after a network change, never answered: gone)
        rehello_since_ = 0;
        say("the host did not answer after the network change: gone");
    }
    if (!cfg_.host && !confirmed_ && !hellos_stopped_ && now >= next_hello_) {   // the signed hello, until the host answers (or refuses)
        // (gap 2: unanswered kFreshHelloMs: a fresh hello -- newer, another key -- in case a copy of this one took its place)
        if (hello_.empty() || (hello_made_ && now >= hello_made_ + kFreshHelloMs)) new_handshake();
        if (!hello_.empty()) send_to(cfg_.host_ep, hello_);
        next_hello_ = now + 250;
    }
    for (auto it = peers_.begin(); it != peers_.end();) {
        const Addr ep = it->first;
        LinkPeer& p = it->second;
        if (!p.keyed) { ++it; continue; }
        if (now >= p.next_keepalive && (cfg_.host || confirmed_)) {
            if (p.next_keepalive)
                for (const auto& pk : p.ch.send("K", now)) send_to(ep, seal_for(p, pk));
            p.next_keepalive = now + kKeepaliveMs;
        }
        for (const auto& pk : p.ch.tick(now)) send_to(ep, seal_for(p, pk));
        if (!p.ch.lost() && !p.bye) { ++it; continue; }
        if (p.bye) say(endpoint(ep) + " gone (its goodbye) [wall " + wall_ms_text() + "]");
        else say(endpoint(ep) + " gone (nothing from it for " + std::to_string(ReliableChannel::kLostMs / 1000) + " s)");
        // finding 1: its index "gone" only when no other session holds it now (the player came back elsewhere)
        bool held = false;
        for (const auto& kv : peers_) held = held || (&kv.second != &p && kv.second.keyed && p.index && kv.second.index == p.index);
        if (cfg_.host && p.index && cfg_.table && !held) cfg_.table(p.index, Addr::v4(0, 0), Key32{});
        const std::string gone_entry = cfg_.host && p.index && !held ? table_entry(p, Addr::v4(0, 0)) : std::string();
        const bool said_bye = p.bye;
        it = peers_.erase(it);
        if (!gone_entry.empty()) send_gone_to_all(gone_entry);   // (the others forget it)
        if (!cfg_.host) host_lost_ = true, lost_at_ = now;   // (until the host answers a hello again)
        // (2026-12-24: the host left by its goodbye -- or went silent after its "no new game": a host that quit, its goodbyes
        //  lost: no hello to it again. Its own lobby, opened at once on the same port, would take this copy back mid-race
        //  and clear its "host gone"; this copy's next join opens its link anew. Silence alone: asked again, as before)
        if (!cfg_.host && (said_bye || host_done_)) {
            if (said_bye) host_bye_ = true;   // [menus hook] (its words: it left -- silence alone says the connection was lost)
            hello_.clear();
            hellos_stopped_ = true;
            confirmed_ = false;
            say(said_bye ? "the host left: no hello to it again on this link" : "the host went silent after its game was over: no hello to it again on this link");
            continue;
        }
        if (!cfg_.host) {   // the host forgot this copy (or is gone): a new handshake; a host still there takes it as the same player
            new_handshake();
            continue;
        }
        lost_.emplace_back(ep);
    }
}

std::string LinkEnd::host_name() const {
    const auto lk_ = lock();
    const auto it = peers_.find(cfg_.host_ep);
    return it == peers_.end() || !it->second.keyed ? std::string() : display_name(it->second.name, it->second.number);
}

void LinkEnd::carry_over(bool had, bool lost, bool done, bool stopped, std::uint64_t asked_since) {
    const auto lk_ = lock();   // (netthread)
    if (cfg_.host) return;
    if (lost) host_lost_ = true, lost_at_ = now_ms();
    if (done) host_done_ = true;
    if (stopped) {
        hello_.clear();
        hellos_stopped_ = true;
        say("the network changed: still no hello to the host that left");
        return;
    }
    if (had && !lost) rehello_since_ = asked_since ? asked_since : now_ms();
}

void LinkEnd::say_goodbye() {
    const auto lk_ = lock();   // (netthread)
    const std::string b = std::string("B") + static_cast<char>(cfg_.host && no_new_game_ ? 1 : 0);
    unsigned n = 0;
    for (auto& kv : peers_) {
        if (!kv.second.keyed || (!cfg_.host && kv.first != cfg_.host_ep)) continue;
        for (int k = 0; k < 2; ++k) send_to(kv.first, seal_for(kv.second, b));   // (twice: never resent)
        ++n;
    }
    if (n) say("goodbye said to " + std::to_string(n) + (cfg_.host ? " player(s)" : " host") + " [wall " + wall_ms_text() + "]");
}

void LinkEnd::set_no_new_game(bool on) {
    const auto lk_ = lock();   // (netthread)
    // (a kick holds for its game only -- "no new game" is this host's game over (a rematch never says
    //  it): the kicked players' hellos are taken again in its next game)
    if (cfg_.host && on && !kicked_.empty()) { kicked_.clear(); say("the game over: its kicks lifted"); }
    if (!cfg_.host || on == no_new_game_) return;
    no_new_game_ = on;
    if (!on) { say("a new game: \"no new game\" cleared"); return; }
    std::vector<Addr> to;
    for (const auto& kv : peers_)
        if (kv.second.keyed) to.push_back(kv.first);
    for (const Addr& ep : to) send(ep, std::string(kGameOver, kGameOverSize));   // (reliable: the channel's)
    say("this game is over, no new one: told to " + std::to_string(to.size()) + " player(s)");
}

bool LinkEnd::kick(const Key32& player) {
    const auto lk_ = lock();   // (netthread)
    if (!cfg_.host) return false;
    for (auto it = peers_.begin(); it != peers_.end(); ++it) {
        LinkPeer& p = it->second;
        if (!p.keyed || p.player != player) continue;
        const Addr ep = it->first;
        say(endpoint(ep) + ": " + display_name(p.name, p.number) + " put out of this game (kicked)");
        if (p.wire >= 2)   // (§7: the kicked copy told first -- 'k' unreliable, three copies: it leaves at once, its words name the host)
            for (int k = 0; k < 3; ++k) send_to(ep, seal_for(p, std::string("Uk")));
        if (p.index && cfg_.table) cfg_.table(p.index, Addr::v4(0, 0), Key32{});
        const std::string gone_entry = p.index ? table_entry(p, Addr::v4(0, 0)) : std::string();
        index_of_.erase(player);
        peers_.erase(it);
        if (!gone_entry.empty()) send_gone_to_all(gone_entry);
        lost_.emplace_back(ep);
        kicked_.push_back(player);
        return true;
    }
    return false;
}

void LinkEnd::forgive(const Key32& player) {
    const auto lk_ = lock();   // (netthread)
    const auto it = std::find(kicked_.begin(), kicked_.end(), player);
    if (it == kicked_.end()) return;
    kicked_.erase(it);
    say("a kicked player invited by this host: its kick lifted");
}

std::vector<std::pair<Addr, Addr>> LinkEnd::take_moved() {
    const auto lk_ = lock();   // (netthread)
    std::vector<std::pair<Addr, Addr>> v;
    v.swap(moved_);
    return v;
}

std::vector<Addr> LinkEnd::take_lost() {
    const auto lk_ = lock();   // (netthread)
    std::vector<Addr> v;
    v.swap(lost_);
    return v;
}

bool LinkEnd::stranger(const Addr& from, const LinkPeer& p) const {
    if (!cfg_.host) return from != cfg_.host_ep;   // (a joiner: its host is its game)
    return in_game_set_ && !in_game_.count(p.player);
}
bool LinkEnd::room_for(const Addr& from, const LinkPeer& p, bool reliable) const {
    if (ready_.size() >= kMaxReady) return false;
    const auto it = ready_of_.find(from);
    const std::size_t mine = it == ready_of_.end() ? 0 : it->second;
    const auto ut = ready_unreliable_.find(from);
    const std::size_t unrel = ut == ready_unreliable_.end() ? 0 : ut->second;
    const bool str = stranger(from, p);
    const std::size_t share = str ? kStrangerShare : kPlayerShare;
    if (mine >= share || (!reliable && unrel >= share * 3 / 4)) return false;
    if (!str) return true;
    const auto at = ready_strangers_.find(with_port(from, 0));
    return at == ready_strangers_.end() || at->second < kStrangerPerAddress;
}
void LinkEnd::push_ready(const Addr& from, std::string payload, bool reliable) {
    // (the caller has checked the peer's share -- take(): a reliable packet past it is not taken, so not acknowledged; an
    // unreliable one dropped. A reliable payload the channel has acknowledged is kept whatever: a join, a leave or a start
    // must not vanish, and the share check before the channel bounds them)
    const auto pit = peers_.find(from);
    const bool str = pit != peers_.end() && stranger(from, pit->second);
    if (!reliable && (pit == peers_.end() || !room_for(from, pit->second, false))) {
        if (ready_dropped_++ % 1000 == 0) say("payloads from " + endpoint(from) + " dropped: its share of the payloads not yet taken is full");
        return;
    }
    ready_.push_back(Ready{from, std::move(payload), str, reliable});
    ++ready_of_[from];
    if (!reliable) ++ready_unreliable_[from];
    if (str) ++ready_strangers_[with_port(from, 0)];
}

// ---- RemoteSessions ----

void RemoteSessions::on_payload(LinkEnd& link, Lobby& lobby, const Addr& ep, const std::string& d, const Route& route) {
    if (d.size() < 5) return;
    const std::uint32_t sess = static_cast<std::uint32_t>(static_cast<std::uint8_t>(d[1])) << 24 | static_cast<std::uint8_t>(d[2]) << 16 |
                               static_cast<std::uint8_t>(d[3]) << 8 | static_cast<std::uint8_t>(d[4]);
    std::uint32_t sid = 0;
    for (auto& kv : remote_) if (kv.second.ep == ep && kv.second.sess == sess) sid = kv.first;
    if (d[0] == 'C' && d.size() >= 13) {
        if (!sid) {   // a new lobby session: at most per_peer_ from one address and port, max_ in all
            std::size_t from = 0;
            for (auto& kv : remote_) from += kv.second.ep == ep;
            if (from >= per_peer_ || remote_.size() >= max_) {
                if (log) log("a session from " + LinkEnd::endpoint(ep) + " refused (" + std::to_string(from) + " from it, " + std::to_string(remote_.size()) + " in all)");
                return;
            }
            sid = next_++;
            remote_[sid] = Remote{ep, sess};
        }
        auto w = [&](std::size_t o) {
            return static_cast<std::uint32_t>(static_cast<std::uint8_t>(d[o])) << 24 | static_cast<std::uint8_t>(d[o + 1]) << 16 |
                   static_cast<std::uint8_t>(d[o + 2]) << 8 | static_cast<std::uint8_t>(d[o + 3]);
        };
        auto fr = lobby.connect(sid, w(5), static_cast<int>(w(9)), d.substr(13));
        if (const LinkPeer* pe = link.peer(ep); joiners_)   // (a joiner's: what it may ask is a joiner's game's, online_lobby.h)
            lobby.set_remote(sid, pe && pe->index ? virtual_address(pe->index) : 0,
                             pe && pe->player != Key32{} ? std::string(reinterpret_cast<const char*>(pe->player.data()), pe->player.size()) : std::string());
        if (const LinkPeer* pe = link.peer(ep); pe && !pe->name.empty()) lobby.set_player_name(sid, pe->name, pe->number);   // its own name (signed hello)
        route(sid, fr);
    } else if (d[0] == 'F' && sid) {
        for (const auto& f : decode_frames(d.substr(5))) route(sid, lobby.receive(sid, f));
    } else if (d[0] == 'F' && !sid) {   // (a session this host does not have -- its joiner's network changed and
        // the old endpoint was retired with its seat: told, so its copy closes the session and its player is not left in a dead
        // ROOM; a joiner whose outside endpoint stayed the same is still known here and never told. Not for frames that are
        // only a DISC: a joiner's game sends one on its buddy session as it signs in, BEFORE that session is connected, and
        // a copy before the joiner's own guard put it on the link; this 'G', a round trip later, closed the session the copy
        // had connected meanwhile -- every join over a link slower than a VBlank or two)
        bool only_disc = true;
        for (const auto& f : decode_frames(d.substr(5))) only_disc &= f.kind == fcc("DISC");
        if (!only_disc) link.send(ep, link_packet('G', sess, ""));
    } else if (d[0] == 'D' && sid) {   // (its players stay in their games: a game closes its lobby sessions as its race
        lobby.close(sid);                 //  launches, its player still in it; a peer lost leaves them, peer_lost)
        remote_.erase(sid);
    }
}

void RemoteSessions::drop_all(Lobby& lobby, const Route& route) {   // (every remote session left)
    std::vector<std::uint32_t> sids;
    for (const auto& kv : remote_) sids.push_back(kv.first);
    for (const std::uint32_t sid : sids) leave(lobby, sid, route);
    remote_.clear();
}

void RemoteSessions::leave(Lobby& lobby, std::uint32_t sid, const Route& route) {
    std::vector<Frame> fr;
    for (const auto& f : lobby.receive(sid, Frame{fcc("glea"), 0, "", 0}))
        if (f.to != 0 && f.to != sid) fr.push_back(f);
    route(sid, fr);
    lobby.close(sid);
}

bool RemoteSessions::send(LinkEnd& link, std::uint32_t sid, const Frame& f) {
    const auto it = remote_.find(sid);
    if (it == remote_.end()) return false;
    link.send(it->second.ep, link_packet('F', it->second.sess, encode_frame(f)));
    return true;
}

void RemoteSessions::peer_moved(const Addr& from, const Addr& to) {
    for (auto& kv : remote_)
        if (kv.second.ep == from) kv.second.ep = to;
}

void RemoteSessions::peer_lost(Lobby& lobby, const Addr& ep, const Route& route) {
    for (auto r = remote_.begin(); r != remote_.end();) {
        if (r->second.ep != ep) { ++r; continue; }
        leave(lobby, r->first, route);
        r = remote_.erase(r);
    }
}

}  // namespace b3native::online

namespace b3native::online {
std::vector<std::pair<std::string, std::uint64_t>> LinkEnd::pings() const {
    const auto lk_ = lock();   // (netthread)
    std::vector<std::pair<std::string, std::uint64_t>> v;
    for (const auto& kv : peers_) if (kv.second.keyed) v.emplace_back(kv.second.name, kv.second.ch.rtt_ms());
    return v;
}
void LinkEnd::say_invite_drop(const Addr& from, const char* why, std::uint64_t now) {
    if (now - invite_log_from_ >= 10000) { invite_log_from_ = now; invite_log_n_ = 0; }
    if (++invite_log_n_ > 5) { ++invite_log_hidden_; return; }
    std::string t = "an invite from " + endpoint(from) + " dropped: " + why;
    if (invite_log_hidden_) { t += " (and " + std::to_string(invite_log_hidden_) + " more not said)"; invite_log_hidden_ = 0; }
    say(t);
}
std::uint64_t LinkEnd::rtt_recent_max(const Addr& ep) const {
    const auto lk_ = lock();   // (netthread)
    const auto it = peers_.find(ep);
    return it == peers_.end() || !it->second.keyed ? 0 : it->second.ch.rtt_recent_max_ms();
}
std::vector<std::pair<std::string, std::uint64_t>> LinkEnd::pings_min() const {
    const auto lk_ = lock();   // (netthread)
    std::vector<std::pair<std::string, std::uint64_t>> v;
    for (const auto& kv : peers_) if (kv.second.keyed) v.emplace_back(kv.second.name, kv.second.ch.rtt_min_ms());
    return v;
}
}  // namespace b3native::online
