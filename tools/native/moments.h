// moments.h -- checks only (batch B 6.2): scripted runs tied to the game's own moments
// instead of absolute VBlanks, so a run whose front end gets shorter (instant saves) still presses its keys and takes its
// shots on the pages they were written for.
//
// A moment is something the game shows that native_play sees in guest memory, read only: "page=<address>" (the page
// manager's current page changed), "load-up" / "load-gone" (a loading screen came up / went). Each has the VBlank and
// the game poll it came on.
//
//   B3NATIVE_MOMENTS_OUT=<file>      write this run's moments: "# b3moments 1" then "<vblank> <poll> <name>" per moment
//   B3NATIVE_MOMENTS_ANCHOR=<file>   a reference timeline (one such file, from today's build: tools/native/moments/):
//                                    every scripted event (--keys, --keys2, --mouse, --text at a VBlank; the shots at a
//                                    poll) is tied to the last reference moment before it and happens that many VBlanks
//                                    (polls) after the same moment of this run. On the reference's own build every moment
//                                    falls on its recorded VBlank, so nothing moves.
// Strict (2026-12-19): this run's moments must be the reference's, in its order -- another moment, or one that
// comes while an event the reference had before it is still waiting, fails the run at once (b3host::fatal); a run that
// ends with events whose moment never came fails too. Nothing falls back to the absolute VBlank. Every moment whose VBlank
// or poll differs from the reference's is reported ("moments: drift ..."), and the end of the run says how many did.
//
//   B3NATIVE_MOMENTS_REBASE=1        (re-recording a timeline only -- never in a check: race_check / baseline don't set
//                                    it) where the run departs from the reference (another moment, one after the last,
//                                    one ahead of an event the reference had before it) nothing fails: the log says
//                                    "moments: REBASE: departs after moment #m", and every later event keeps the shift
//                                    of moment #m (its VBlank / poll this run minus the reference's). The run's moments
//                                    (B3NATIVE_MOMENTS_OUT) and m then make the new timeline (tools/golden/moments_rebase.py):
//                                    the first m moments as the reference has them, the rest moved by that shift -- on
//                                    which the strict run is then mandatory: an event written after a re-recorded moment is
//                                    tied to it there (here, to moment #m), so that run is the check of the new timeline.
//
//   B3NATIVE_MOMENTS_OPEN_END=1      (crashshots; race_check sets it only for a Crash test stage) the reference ends on
//                                    purpose: a crash junction other than the timeline's has other results pages, so
//                                    race_check gives it the crash timeline cut after the race shots. Every moment up to
//                                    the reference's last is still checked as above (another one, or one out of order,
//                                    fails); the run's moments after the last are taken without a check, and events
//                                    after it keep its shift. Never set by default: a scenario whose moments stop
//                                    matching its own timeline fails.
#ifndef B3NATIVE_MOMENTS_H
#define B3NATIVE_MOMENTS_H
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace b3native::moments {

struct Moment {
    std::uint64_t vblank = 0, poll = 0;
    std::string name;
};

// The reference file's moments (comments and blank lines skipped); false with *why on a malformed line.
inline bool parse(const std::string& text, std::vector<Moment>& out, std::string* why = nullptr) {
    std::istringstream in(text);
    std::string line;
    int n = 0;
    while (std::getline(in, line)) {
        ++n;
        if (line.empty() || line[0] == '#') continue;
        std::istringstream l(line);
        Moment m;
        if (!(l >> m.vblank >> m.poll >> m.name)) {
            if (why) *why = "line " + std::to_string(n) + ": not <vblank> <poll> <name>";
            return false;
        }
        if (!out.empty() && (m.vblank < out.back().vblank || m.poll < out.back().poll)) {
            if (why) *why = "line " + std::to_string(n) + ": before the moment above it";
            return false;
        }
        out.push_back(m);
    }
    return true;
}

// A scripted event's time: kVblank (keys, mouse, text) or kPoll (shots).
enum class Unit { kVblank, kPoll };

class Anchors {
public:
    // fatal(msg): the run's failure (b3host::fatal in native_play; a throw in the tests)
    explicit Anchors(std::vector<Moment> ref, void (*fatal)(const std::string&)) : ref_(std::move(ref)), fatal_(fatal) {
        seen_.resize(ref_.size());
    }
    std::size_t size() const { return ref_.size(); }
    std::size_t seen() const { return next_; }
    void set_rebase(bool on) { rebase_ = on; }   // B3NATIVE_MOMENTS_REBASE (above)
    void set_open_end(bool on) { open_end_ = on; }   // B3NATIVE_MOMENTS_OPEN_END (above)
    bool departed() const { return departed_; }

    // The reference moment an event at `t` hangs on: the last with a time strictly before t; -1: none (from the boot)
    long anchor_of(std::uint64_t t, Unit u) const {
        long a = -1;
        for (std::size_t i = 0; i < ref_.size(); ++i) {
            if (at(ref_[i], u) < t) a = static_cast<long>(i);
            else break;
        }
        return a;
    }
    // The event's time in this run (true), or false while its moment has not come
    bool resolve(std::uint64_t t, Unit u, std::uint64_t& out) const {
        long a = anchor_of(t, u);
        if (a < 0) { out = t; return true; }
        if (static_cast<std::size_t>(a) >= next_) {
            if (!departed_) return false;
            const long held = static_cast<long>(next_) - 1;   // (rebase: the last matched moment's shift)
            out = held < 0 ? t : at(seen_[held], u) + t - at(ref_[held], u);
            if (held_.insert({t, u == Unit::kVblank}).second)   // (each once: the timeline is to be rebased again from it)
                std::printf("native_play: moments: REBASE: held to the departure: the event at %s %llu (its moment #%ld) at %s %llu\n",
                            u == Unit::kVblank ? "VBlank" : "poll", static_cast<unsigned long long>(t), a + 1,
                            u == Unit::kVblank ? "VBlank" : "poll", static_cast<unsigned long long>(out));
            return true;
        }
        out = at(seen_[a], u) + (t - at(ref_[a], u));
        return true;
    }
    // An event the script still waits on: its time (reference) and unit, so that a later moment can be refused while
    // an event the reference had before that moment is still due (the order of events and moments kept)
    struct Pending { std::uint64_t t; Unit u; };

    // This run's next moment. Refused (fatal) when it is not the reference's next one, or when an event of `waiting`
    // that the reference had before it is still to come in an earlier VBlank / poll than now.
    void on_moment(const std::string& name, std::uint64_t vblank, std::uint64_t poll, const std::vector<Pending>& waiting) {
        if (departed_) return;
        if (next_ >= ref_.size()) {
            if (open_end_) return;   // (a reference cut on purpose: the moments after its last are not followed)
            fail("moments: \"" + name + "\" at VBlank " + std::to_string(vblank) + " after the reference's last moment (#" +
                 std::to_string(ref_.size()) + ")");
            return;
        }
        const Moment& want = ref_[next_];
        if (name != want.name) {
            fail("moments: out of order: \"" + name + "\" at VBlank " + std::to_string(vblank) + ", the reference's moment #" +
                 std::to_string(next_ + 1) + " is \"" + want.name + "\" (its VBlank " + std::to_string(want.vblank) + ")");
            return;
        }
        for (const Pending& p : waiting) {   // (only the events not yet done)
            const std::uint64_t mt = at(want, p.u);
            if (p.t > mt) continue;   // (the reference had it after this moment)
            // the reference had it before this moment (or on its own VBlank: then only if it is due now, as there)
            std::uint64_t due = 0;
            const std::uint64_t now = p.u == Unit::kVblank ? vblank : poll;
            if (p.t < mt || !resolve(p.t, p.u, due) || due != now) {
                fail("moments: \"" + name + "\" (#" + std::to_string(next_ + 1) + ") came at VBlank " + std::to_string(vblank) +
                     " before an event the reference had ahead of it (its " + (p.u == Unit::kVblank ? "VBlank " : "poll ") +
                     std::to_string(p.t) + ", the moment's " + std::to_string(mt) + "): the run no longer follows the script");
                return;
            }
        }
        seen_[next_] = Moment{vblank, poll, name};
        if (vblank != want.vblank || poll != want.poll) {
            ++drifted_;
            char b[256];
            std::snprintf(b, sizeof b, "moments: drift #%zu %s: VBlank %llu (reference %llu, %+lld), poll %llu (reference %llu, %+lld)",
                          next_ + 1, name.c_str(), static_cast<unsigned long long>(vblank), static_cast<unsigned long long>(want.vblank),
                          static_cast<long long>(vblank) - static_cast<long long>(want.vblank), static_cast<unsigned long long>(poll),
                          static_cast<unsigned long long>(want.poll), static_cast<long long>(poll) - static_cast<long long>(want.poll));
            drift_lines_.push_back(b);
            std::printf("native_play: %s\n", b);
        }
        ++next_;
    }
    // The run's end: events still waiting on a moment that never came fail it; the summary line
    std::string finish(const std::vector<Pending>& waiting) {
        for (const Pending& p : waiting) {
            std::uint64_t due = 0;
            if (!resolve(p.t, p.u, due)) {
                const long a = anchor_of(p.t, p.u);
                fail("moments: the run ended with an event (its " + std::string(p.u == Unit::kVblank ? "VBlank " : "poll ") +
                     std::to_string(p.t) + ") waiting on moment #" + std::to_string(a + 1) + " \"" + ref_[a].name +
                     "\", which never came (" + std::to_string(next_) + " of " + std::to_string(ref_.size()) + " moments seen)");
                break;
            }
        }
        return "moments: " + std::to_string(next_) + " of " + std::to_string(ref_.size()) + " reference moments seen, " +
               std::to_string(drifted_) + " drifted";
    }
    std::size_t drifted() const { return drifted_; }
    const std::vector<std::string>& drift_lines() const { return drift_lines_; }

private:
    static std::uint64_t at(const Moment& m, Unit u) { return u == Unit::kVblank ? m.vblank : m.poll; }
    void fail(const std::string& msg) {
        if (rebase_) {   // (re-recording: the departure noted, nothing fails)
            if (!departed_) std::printf("native_play: moments: REBASE: departs after moment #%zu (%s)\n", next_, msg.c_str());
            departed_ = true;
            return;
        }
        if (fatal_) fatal_(msg);
    }
    bool rebase_ = false, departed_ = false, open_end_ = false;
    mutable std::set<std::pair<std::uint64_t, bool>> held_;   // rebase: the events held to the departure, logged once
    std::vector<Moment> ref_, seen_;
    std::size_t next_ = 0, drifted_ = 0;
    std::vector<std::string> drift_lines_;
    void (*fatal_)(const std::string&) = nullptr;
};

// The writer of B3NATIVE_MOMENTS_OUT
class Writer {
public:
    bool open(const std::string& path) {
        f_ = std::fopen(path.c_str(), "w");
        if (f_) std::fprintf(f_, "# b3moments 1 (tools/native/moments.h): <vblank> <poll> <name>\n");
        return f_ != nullptr;
    }
    void add(const std::string& name, std::uint64_t vblank, std::uint64_t poll) {
        if (!f_) return;
        std::fprintf(f_, "%llu %llu %s\n", static_cast<unsigned long long>(vblank), static_cast<unsigned long long>(poll), name.c_str());
        std::fflush(f_);
    }
    ~Writer() { if (f_) std::fclose(f_); }

private:
    std::FILE* f_ = nullptr;
};

inline std::string page_name(std::uint32_t page) {
    char b[24];
    std::snprintf(b, sizeof b, "page=%08X", page);
    return b;
}

}  // namespace b3native::moments
#endif
