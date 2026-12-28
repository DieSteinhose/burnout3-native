// online_after.h -- after an online race without the game's pages (perf, the online replacement §9.2 item 6, 2026-12-16).
//
// What the game does between a race's end and the next room, each step a page today (entered, then hidden by us):
// the AUTOSAVE page [C func_0041F0C0's state, its page 0x01E97DAC], the sign-in again (online's), UPDATE RANKINGS
// [C CB3OnlineUploadResultsPage 0x01EA07D0: the race's record to the lobby, 'rank'], LOBBY SELECT (online's), the
// awards (BURNOUT POINTS and their kin, shown only) and the room menu. Here the flow states and their logic keep running
// unseen where the race, the records or the save depend on them; the pages are never prepared, drawn, heard or given
// input (review, §9.5 of the plan).
#ifndef B3NATIVE_ONLINE_AFTER_H
#define B3NATIVE_ONLINE_AFTER_H

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "b3host/call.h"
#include "b3host/host.h"
#include "hook_table.h"
#include "online_link.h"

namespace b3native::online_after {

using b3host::gaddr;
inline constexpr gaddr kUploadPage = 0x01EA07D0u;   // CB3OnlineUploadResultsPage: its object keeps the race's results (the race sets them)
inline constexpr gaddr kNet = 0x01E32AE0u, kLobby = 0x01E3CD44u;

// UPDATE RANKINGS without its page [C Prepare__26CB3OnlineUploadResultsPageFv 0x0041D2D0 (its data half: 0x01EA2F0D and
// its state cleared), its Update func_0041D0A0: once the lobby is ready, func_0041C900 builds the race's record from the
// page object's fields and sends it ('rank': the lobby's records keep "this race"), then the lobby ready again: done].
// The page's box on an error (the lobby's error string) is the caller's to show, as our message; its lead-out (event 1
// to the sign-in state) is the caller's next step. Online's sign-in calls it where the state prepared the page.
class UploadDirect {
public:
    enum class State { kIdle, kWaiting, kSent, kDone, kFailed, kTimedOut };
    // (hardening: the lobby is the host's copy; one that never answers must not hold the after-race path: wall time, the
    // copies may run unpaced)
    static constexpr std::chrono::milliseconds kDeadline{15000};
    State state() const { return state_; }
    int error() const { return error_; }
    void start() {
        b3host::store<std::uint8_t>(0x01EA2F0Du, 0);
        state_ = State::kWaiting;
        error_ = 0;
        since_ = std::chrono::steady_clock::now();
    }
    bool frame() {   // once a VBlank; true once over (done, or failed: error())
        if (state_ != State::kWaiting && state_ != State::kSent) return true;
        if (std::chrono::steady_clock::now() - since_ > kDeadline) { state_ = State::kTimedOut; return true; }
        const int status = b3host::call_guest<int>(0x00270EB0u, kNet);   // GetLobbyStatus
        if (status == 0) return false;
        if (status == 1) {
            error_ = b3host::vcall<int>(kLobby, 0, 0x58u);
            state_ = State::kFailed;
            return true;
        }
        if (status != 2) return false;
        if (state_ == State::kWaiting) {
            b3host::call_guest<void>(0x0041C900u, kUploadPage);   // the record built and sent
            state_ = State::kSent;
            return false;
        }
        state_ = State::kDone;
        return true;
    }
private:
    State state_ = State::kIdle;
    int error_ = 0;
    std::chrono::steady_clock::time_point since_{};
};


// ---- the AUTOSAVE (lead / review, 2026-12-16): the game's own, right after the race [C func_0041F0C0's state, its page
// 0x01E97DAC and card controller], unchanged -- its logic runs, nothing of it drawn or heard (SAVE SCREENS Hide's hold,
// save_screens.h; native_play's hold_probe), so a race's results are on the card before the sign-in, before RESULTS
// and before the next race, whatever the player does next.

// ---- the whole after-race path's pieces (perf): hooks on the game's functions, run by OnlineUi::frame (after_race_frame)
class AfterRace {
public:
    static AfterRace*& instance() { static AfterRace* p = nullptr; return p; }
    bool install(HookTable& hooks) {
        std::vector<Hook> specs;
        auto add = [&](gaddr a, HookEntry fn, HookEntry* next) { if (hooks.has_row(a)) specs.push_back({a, HookLayer::kPort, fn, next}); };
        add(0x003C8A30u, &awards_state, &awards_state_);
        add(0x00454120u, &award_page, &award_page_);
        add(0x004547C0u, &award_car, &award_car_);
        add(0x00453DC0u, &award_points, &award_points_);
        add(0x003C60B0u, &award_movie, &award_movie_);
        add(kUploadPrepare, &upload_prepare, &upload_prepare_);
        std::string error;
        if (specs.size() != 6 || !hooks.install("port:online_after", specs, &error)) {
            std::fprintf(stderr, "online_after: not installed (%zu of 6 rows; %s): the game's own pages after a race\n", specs.size(), error.c_str());
            return false;
        }
        instance() = this;
        return true;
    }
    // once a VBlank (OnlineUi::frame): the steps the hooks left for the next VBlank; true while one runs
    void frame(std::uint64_t v, void (*message)(const std::string&)) {
        if (event_pending_) {   // (a page's lead-out, as the page manager ends one [C Update__18CB3MenuPageManagerFv: ApplyEvent])
            const std::uint32_t ev = pending_event_;
            event_pending_ = false;
            b3host::call_guest<void>(0x0030ED70u, 0x01EA2970u, ev, 0);   // ApplyEvent__14CB3MenuFlowFSM
        }
        if (awards_running_) {   // the awards walked one a VBlank, none shown; the state's own end (the profile's Evaluate, the next scene)
            if ((b3host::load<std::uint32_t>(0x01EA2974u) & 0x01FFFFFFu) != awards_state_obj_ || ++awards_steps_ > 64) {
                awards_running_ = false;
                awards_quiet_ = false;
                awards_done_ = true;
                std::fprintf(stderr, "[online-after] VBlank %llu: after a race: the awards' data applied (%u steps, no page)\n", static_cast<unsigned long long>(v), awards_steps_);
            } else {
                b3host::CallArgs a{};
                a.gpr[0].w[0] = awards_state_obj_;
                a.gpr[1].w[0] = 5;
                a.gpr[3].w[0] = 2;
                b3host::CallResult r{};
                awards_state_(a, r);
            }
        }
        if (upload_running_ && upload_.frame()) {
            upload_running_ = false;
            if (upload_.state() == UploadDirect::State::kFailed) {
                const gaddr t = b3host::call_guest<std::uint32_t>(0x0026CFC0u, kNet, upload_.error()) & 0x01FFFFFFu;   // GetErrorString
                std::string w;
                for (gaddr p = t; t && w.size() < 200; p += 2) { const std::uint16_t c = b3host::load<std::uint16_t>(p); if (!c) break; w += c < 0x80 ? static_cast<char>(c) : '?'; }
                if (message) message(w);
            }
            std::fprintf(stderr, "[online-after] VBlank %llu: UPDATE RANKINGS: %s (no page)\n", static_cast<unsigned long long>(v),
                         upload_.state() == UploadDirect::State::kDone ? "the race's record sent" :
                         upload_.state() == UploadDirect::State::kTimedOut ? "the lobby did not answer in 15 s: went on" : "the lobby refused it");
            event_pending_ = true;
            pending_event_ = 1;
        }
    }
    bool take_awards_done() { const bool d = awards_done_; awards_done_ = false; return d; }
    static constexpr gaddr kUploadPrepare = 0x0041D2D0u;

private:
    UploadDirect upload_;
    bool awards_running_ = false, awards_quiet_ = false, awards_done_ = false, upload_running_ = false;
    bool event_pending_ = false;
    std::uint32_t pending_event_ = 0;
    gaddr awards_state_obj_ = 0;
    unsigned awards_steps_ = 0;
    HookEntry awards_state_ = nullptr, award_page_ = nullptr,
              award_car_ = nullptr, award_points_ = nullptr, award_movie_ = nullptr, upload_prepare_ = nullptr;
    static bool online() { return b3native::online::in_online_section(); }
    // the awards' state [C func_003C8A30]: online, entered as the game enters it (its walk started), then walked on
    // one award a VBlank (frame) with no award page prepared, to its own end
    static void awards_state(const b3host::CallArgs& a, b3host::CallResult& r) {
        AfterRace* p = instance();
        if (!online() || a.gpr[1].w[0] != 3) { p->awards_state_(a, r); return; }
        p->awards_quiet_ = true;
        p->awards_state_(a, r);
        const gaddr self = a.gpr[0].w[0] & 0x01FFFFFFu;
        if ((b3host::load<std::uint32_t>(0x01EA2974u) & 0x01FFFFFFu) == self) {
            p->awards_running_ = true;
            p->awards_state_obj_ = self;
            p->awards_steps_ = 0;
        } else {   // (no results: the state left at once)
            p->awards_quiet_ = false;
            p->awards_done_ = true;
        }
    }
    static void quiet(HookEntry next, const b3host::CallArgs& a, b3host::CallResult& r) {
        AfterRace* p = instance();
        if (p->awards_quiet_ && (p->awards_running_ || online())) { r = b3host::CallResult{}; return; }
        next(a, r);
    }
    static void award_page(const b3host::CallArgs& a, b3host::CallResult& r) { quiet(instance()->award_page_, a, r); }
    static void award_car(const b3host::CallArgs& a, b3host::CallResult& r) { quiet(instance()->award_car_, a, r); }
    static void award_points(const b3host::CallArgs& a, b3host::CallResult& r) { quiet(instance()->award_points_, a, r); }
    static void award_movie(const b3host::CallArgs& a, b3host::CallResult& r) { quiet(instance()->award_movie_, a, r); }
    // UPDATE RANKINGS [C func_0034B050 prepares CB3OnlineUploadResultsPage]: online, not prepared -- UploadDirect, then the
    // page's lead-out event 1 (frame)
    static void upload_prepare(const b3host::CallArgs& a, b3host::CallResult& r) {
        AfterRace* p = instance();
        if (!online()) { p->upload_prepare_(a, r); return; }
        p->upload_.start();
        p->upload_running_ = true;
        r = b3host::CallResult{};
        r.v0.w[0] = 1;
        std::fprintf(stderr, "[online-after] UPDATE RANKINGS: no page (the record sent directly)\n");
    }
};

}  // namespace b3native::online_after

#endif
