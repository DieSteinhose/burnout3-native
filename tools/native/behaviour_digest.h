// behaviour_digest.h -- the behaviour golden's hooks in native_play (architecture audit §4.2; review): the
// game-state digest taken once at the end of each game tick, and the game's sound requests keyed by the same tick.
//
//   B3NATIVE_STATE_DIGEST=<file>   a line per game tick (state_digest.h TickSampler: "r<race> t<tick> v<vblank> all=...")
//   B3NATIVE_SOUND_DIGEST=<file>   a line per sound request ("r<race> t<tick> <name> <a1> <a2> <a3>": the requests and the
//                                  argument rule of sound_digest.h)
//   B3NATIVE_INPUT_DIGEST=<file>   a line per read of the pads ("r<race> t<tick> in <port 1> <port 2>": batch B's item,
//                                  below)
//   B3NATIVE_SAVE_DIGEST=<file>    a line per save the game completed ("<key> save <sha256> <bytes>": the game's own save
//                                  file, BASLUS-21050/BASLUS-21050, read from the card's image at the flush that follows the
//                                  save -- save_store.h g_flush_observer --, a replay's throwaway card included; batch B's
//                                  save item: B1 must hand the same payload over)
//   B3NATIVE_TEST_NUDGE_RANDOM=<race>:<tick>   checks only (tools/golden/mutation_check.sh): one bit of the game's
//                                  random state flipped right after that tick's line -- the next tick's line must differ
//
// The tick: CB3Game::UpdatePostSimulation (0x131F90, B3Game.cpp), wrapped by a bound hook on the hook table's port layer
// as tools/native/time_trace.h does; the line is taken after it returns -- the tick's simulation done, nothing of the
// next begun. The hooks read guest memory only (the nudge, a check, writes one word); nothing else changes.
#ifndef B3NATIVE_BEHAVIOUR_DIGEST_H
#define B3NATIVE_BEHAVIOUR_DIGEST_H

#include "hook_table.h"
#include "platform.h"
#include "save_formats.h"
#include "save_store.h"
#include "sha256.h"
#include "state_digest.h"

#include "b3host/call.h"
#include "b3host/host.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace b3native {

// (d2) the PCM frames written so far to B3NATIVE_AUDIO_RAW (native_play's sound sink adds them): each tick's line carries
// it ("p<frames>", the mechanism's like the VBlank, never compared), so tools/golden/tick_windows.py can cut the PCM at
// the same race-tick windows as the state
inline std::atomic<std::uint64_t> g_pcm_frames_written{0};
// audiocut: where a tick's line cuts the recorded PCM (the "p" word): native_play sets this to the frames the mixer
// has rendered (platform::rendered_frames), the same in every mixing mode; unset (an older build's backport), the
// frames written so far -- equal to it when the mixer runs on the game thread, as every offscreen run of those did
inline std::uint64_t (*g_pcm_position)() = nullptr;

class BehaviourDigest {
public:
    static constexpr b3host::gaddr kTickEnd = 0x00131F90u;   // CB3Game::UpdatePostSimulation
    // (f, review: what the player feels) CGtInputDevicePS2DualShock::UpdateVibration: each pad's vibration as the
    // game keeps it -- +0x42 / +0x44 the large and small motors sent, +0x43 / +0x45 wanted, +0x46 on -- read after each
    // call; the tick's line carries them as "rumble=<hash>" (pads in the order first seen; the RPC that carries them, and
    // whether a device answers, are the mechanism's)
    static constexpr b3host::gaddr kVibration = 0x00217070u;
    // (input, batch B: architecture audit 3.3 -- "the byte stream per tick must stay identical") what the game reads of
    // its pads, after CGtInputManagerPS2Pad2::Update (0x214A80) has read both ports: per port the device type the
    // manager found (+0x210), the raw 32-byte pad slot scePad2Read filled (+0x218; the slot batch B writes directly) and
    // the bound device's own state (CGtInputDevicePS2DualShock at +0x200: +0x4 its state, +0x8 connected, +0xA / +0x26
    // the 28 buttons now and before, +0x48 the 28 control values GetControlValue (0x217310) hands the game; the
    // vibration bytes between are rumble's). Read from the game's own objects, however the report reached them
    // (the pad model or a direct feed), so the item is the same in both; "-" for a port without a device.
    static constexpr b3host::gaddr kInputUpdate = 0x00214A80u;
    // (f2, review: the game's own replay as a summary) CB3ReplayFrame::ArchiveDrivingControls (0x154D20) and
    // CB3CrashReplayFrame's (0x154BD0): the driving controls the game stores for its replay, each frame -- what it took
    // from the pads and the AI, as it understood them; the tick's line carries the hash of those archived in it
    // ("replay=<hash>"; the CDrivingControls block's first 0x20 bytes, by content)
    static constexpr b3host::gaddr kArchive = 0x00154D20u, kArchiveCrash = 0x00154BD0u;
    // the sound requests (g, review: what the game asks of its sound engine -- the contract once the PCM is
    // compared by a tolerance): a voice started (its parameters by content), stopped, its pitch and volume each update,
    // an engine sound model and a race car's sounds asked for, a music stream's file chosen and stopped. A voice or a
    // stream is named by the order it was first seen ("v<n>", "s<n>"), never by its address. Not here: which real
    // voice a sound got, RW Audio's IOP commands, the stream's buffer refills (the mechanism's).
    enum class Kind { kStart, kStop, kUpdate, kEsm, kRaceCar, kStream, kStreamStop };
    struct Request { b3host::gaddr address; const char* name; Kind kind; };
    static const std::vector<Request>& requests() {
        static const std::vector<Request> r = {
            {0x00387A90u, "voice", Kind::kStart},        // CGtSoundVirtualVoice::Start(const CGtSoundVoiceParams*)
            {0x00387A40u, "stop", Kind::kStop},          // CGtSoundVirtualVoice::Stop()
            {0x00388080u, "update", Kind::kUpdate},      // CGtSoundVirtualVoice::Update(float, float, float, float)
            {0x002FAE90u, "esm", Kind::kEsm},            // CB3SoundESMManager::RequestESM(bool)
            {0x002EEFE0u, "racecar", Kind::kRaceCar},    // CB3SoundRaceCarManager::RequestRaceCar(EB3RaceCarType)
            {0x00386790u, "stream", Kind::kStream},      // CGtSoundStream::AttachMedia(const char*): the music's file
            {0x00386240u, "streamstop", Kind::kStreamStop}};   // CGtSoundStream::Stop()
        return r;
    }
    static bool requested() {
        for (const char* n : {"B3NATIVE_STATE_DIGEST", "B3NATIVE_SOUND_DIGEST", "B3NATIVE_INPUT_DIGEST", "B3NATIVE_SAVE_DIGEST", "B3NATIVE_TEST_NUDGE_RANDOM"})
            if (const char* e = std::getenv(n); e && *e) return true;
        return false;
    }

    bool install(HookTable& hooks) {
        if (const char* e = std::getenv("B3NATIVE_STATE_DIGEST"); e && *e && !(state_ = open(e))) return false;
        if (const char* e = std::getenv("B3NATIVE_SOUND_DIGEST"); e && *e && !(sound_ = open(e))) return false;
        if (const char* e = std::getenv("B3NATIVE_INPUT_DIGEST"); e && *e && !(input_ = open(e))) return false;
        if (const char* e = std::getenv("B3NATIVE_SAVE_DIGEST"); e && *e) {   // the save item: told by the card's flush
            if (!(saves_ = open(e))) return false;
            saves_self() = this;
            save::g_flush_observer = &on_flush;
        }
        if (const char* e = std::getenv("B3NATIVE_TEST_NUDGE_RANDOM"); e && *e) {
            if (std::sscanf(e, "%u:%u", &nudge_race_, &nudge_tick_) != 2) { std::fprintf(stderr, "behaviour_digest: B3NATIVE_TEST_NUDGE_RANDOM=<race>:<tick>\n"); return false; }
            nudge_ = true;
        }
        std::vector<Hook> set;
        slots_.reserve(5 + requests().size());   // the bound hooks keep a pointer to their slot: never reallocated (the tick, rumble, the two archives, the input, the requests)
        if (!hooks.has_row(kTickEnd)) { std::fprintf(stderr, "behaviour_digest: %08X has no native entry\n", kTickEnd); return false; }
        slots_.push_back({kTickEnd, "tick", this});
        set.push_back(bind_hook(kTickEnd, HookLayer::kPort, &on_tick, &slots_.back()));
        if (state_ && hooks.has_row(kVibration)) {
            slots_.push_back({kVibration, "rumble", this});
            set.push_back(bind_hook(kVibration, HookLayer::kPort, &on_vibration, &slots_.back()));
        }
        for (const b3host::gaddr at : {kArchive, kArchiveCrash})
            if (state_ && hooks.has_row(at)) {
                slots_.push_back({at, "replay", this});
                set.push_back(bind_hook(at, HookLayer::kPort, &on_archive, &slots_.back()));
            }
        if (input_) {
            if (!hooks.has_row(kInputUpdate)) { std::fprintf(stderr, "behaviour_digest: %08X has no native entry\n", kInputUpdate); return false; }
            slots_.push_back({kInputUpdate, "input", this});
            set.push_back(bind_hook(kInputUpdate, HookLayer::kPort, &on_input, &slots_.back()));
        }
        if (sound_)
            for (const Request& q : requests()) {
                if (!hooks.has_row(q.address)) { std::fprintf(stderr, "behaviour_digest: %08X (%s) has no native entry: not recorded\n", q.address, q.name); continue; }
                slots_.push_back({q.address, q.name, this, q.kind});
                set.push_back(bind_hook(q.address, HookLayer::kPort, &on_request, &slots_.back()));
            }
        if (slots_.size() > slots_.capacity() || slots_.capacity() < 5 + requests().size()) { std::fprintf(stderr, "behaviour_digest: the slots moved\n"); return false; }
        std::string error;
        if (!hooks.install("port:behaviour_digest", set, &error)) { std::fprintf(stderr, "behaviour_digest: %s\n", error.c_str()); return false; }
        std::fprintf(stderr, "behaviour_digest: the tick hooked%s%s%s\n", state_ ? ", the state digest on" : "", sound_ ? ", the sound requests on" : "",
                     input_ ? ", the pad input on" : "");
        return true;
    }
    ~BehaviourDigest() {
        if (saves_self() == this) {
            save::g_flush_observer = nullptr;
            saves_self() = nullptr;
        }
        for (std::FILE* f : {state_, sound_, input_, saves_})
            if (f) std::fclose(f);
    }
private:
    struct Slot {
        b3host::gaddr address;
        const char* name;
        BehaviourDigest* self;
        Kind kind = Kind::kStart;
    };
    // an object named by the order first seen (a voice, a stream: "v3"); 0 for none
    static unsigned name_of(std::vector<std::uint32_t>& seen, std::uint32_t obj, bool add) {
        for (std::size_t k = 0; k < seen.size(); ++k) if (seen[k] == obj) return unsigned(k + 1);
        if (!add || seen.size() >= 4096) return 0;
        seen.push_back(obj);
        return unsigned(seen.size());
    }
    // (stackfree: nothing is read through a pointer an argument carries -- a block passed by pointer may be a stack copy,
    // whose unread bytes and whose address follow the stack's layout, not the game: perf's guard run, batch A's direct
    // calls. Only the fields the game function itself reads, by value; an object it names (a wave) by the order first seen.)
    // CGtSoundVirtualVoice::Start (0x387A90) reads of its CGtSoundVoiceParams: +0x0 the position and +0xC the velocity
    // (two RwV3d), +0x18 the wave (CGtSoundWave*: named w<n>), +0x1C the volume, +0x24 the pitch, +0x34, +0x38, +0x3C,
    // +0x40 the start position, +0x44 the category and +0x45 the loop (bytes); +0x20, +0x28, +0x2C..+0x33, +0x46 unread.
    std::uint32_t voice_inputs(std::uint32_t at) {
        std::uint32_t w[0x48 / 4] = {};
        if (!reader()(at, w, sizeof w)) return 0;
        state_digest::Hasher h;
        for (unsigned i = 0; i < 6; ++i) h.u32(w[i]);                      // +0x0 .. +0x17
        h.u32(name_of(waves_, w[0x18 / 4], true));                         // the wave, by the order first seen
        for (unsigned o : {0x1Cu, 0x24u, 0x34u, 0x38u, 0x3Cu, 0x40u}) h.u32(w[o / 4]);
        h.u32(w[0x44 / 4] & 0xFFFFu);                                      // +0x44, +0x45 (little-endian: the low half)
        const std::uint64_t v = h.value();
        return static_cast<std::uint32_t>(v ^ (v >> 32));
    }
    static std::FILE* open(const char* path) {
        std::FILE* f = std::fopen(path, "wb");
        if (!f) std::fprintf(stderr, "behaviour_digest: cannot open %s\n", path);
        else std::setvbuf(f, nullptr, _IOFBF, 1 << 16);
        return f;
    }
    static const state_digest::Read& reader() {
        static const state_digest::Read rd = [](std::uint32_t at, void* out, std::uint32_t n) {
            if (at >= state_digest::kRamEnd || n > state_digest::kRamEnd - at) return false;
            b3host::copy_from_guest(out, at, n);
            return true;
        };
        return rd;
    }
    static void on_tick(const b3host::CallArgs& a, b3host::CallResult& r, void* user, HookEntry next) {
        next(a, r);
        BehaviourDigest& d = *static_cast<Slot*>(user)->self;
        std::string line = d.sampler_.tick(reader(), platform::vblank_count());
        const std::size_t sp = line.find(" all=");   // (d2: the PCM frames so far, after the VBlank)
        if (sp != std::string::npos) line.insert(sp, " p" + std::to_string(g_pcm_position ? g_pcm_position() : g_pcm_frames_written.load()));
        state_digest::Hasher rh;   // (f) the pads' vibration
        for (const auto& [pad, bytes] : d.rumble_) rh.bytes(bytes.data(), bytes.size());
        char rb[40];
        std::snprintf(rb, sizeof rb, " rumble=%016llx", static_cast<unsigned long long>(rh.value()));
        line += rb;
        std::snprintf(rb, sizeof rb, " replay=%016llx", static_cast<unsigned long long>(d.replay_.value()));   // (f2)
        line += rb;
        d.replay_ = state_digest::Hasher{};
        if (d.state_) std::fprintf(d.state_, "%s\n", line.c_str());
        if (d.nudge_ && d.sampler_.racing() && d.sampler_.race() == d.nudge_race_ && d.sampler_.ticks() == d.nudge_tick_) {
            d.nudge_ = false;
            const b3host::gaddr w = state_digest::kRandom + 4;
            b3host::store<std::uint32_t>(w, b3host::load<std::uint32_t>(w) ^ 1u);
            std::fprintf(stderr, "behaviour_digest: the random state nudged after race %u tick %u (a check)\n", d.nudge_race_, d.nudge_tick_);
        }
    }
    static void on_input(const b3host::CallArgs& a, b3host::CallResult& r, void* user, HookEntry next) {
        BehaviourDigest& d = *static_cast<Slot*>(user)->self;
        next(a, r);   // (after the read: what the game then holds)
        const std::uint32_t m = a.gpr[0].w[0] & 0x01FFFFFFu;
        std::string l = d.sampler_.next_key() + " in";
        for (std::uint32_t port = 0; port < 2; ++port) {
            std::uint32_t dev = 0, type = 0;
            std::uint8_t slot[32] = {};
            if (!reader()(m + 0x200u + 4u * port, &dev, 4) || !reader()(m + 0x210u + 4u * port, &type, 4) ||
                !reader()(m + 0x218u + 32u * port, slot, sizeof slot)) { l += " ?"; continue; }
            dev &= 0x01FFFFFFu;
            if (dev < 0x00100000u) { l += " -"; continue; }
            std::uint8_t head[0x42 - 0x4] = {}, values[0xB8 - 0x48] = {};
            if (!reader()(dev + 0x4u, head, sizeof head) || !reader()(dev + 0x48u, values, sizeof values)) { l += " ?"; continue; }
            state_digest::Hasher h;
            h.u32(type);
            h.bytes(slot, sizeof slot);
            h.bytes(head, sizeof head);
            h.bytes(values, sizeof values);
            char b[24];
            std::snprintf(b, sizeof b, " %016llx", static_cast<unsigned long long>(h.value()));
            l += b;
        }
        std::fprintf(d.input_, "%s\n", l.c_str());
    }
    static void on_vibration(const b3host::CallArgs& a, b3host::CallResult& r, void* user, HookEntry next) {
        next(a, r);
        BehaviourDigest& d = *static_cast<Slot*>(user)->self;
        const std::uint32_t self = a.gpr[0].w[0];
        if (self < 0x00100000u || self >= state_digest::kRamEnd - 0x48u) return;
        std::size_t k = 0;
        while (k < d.rumble_.size() && d.rumble_[k].first != self) ++k;
        if (k == d.rumble_.size()) {
            if (d.rumble_.size() >= 4) return;
            d.rumble_.push_back({self, {}});
        }
        b3host::copy_from_guest(d.rumble_[k].second.data(), self + 0x42u, 5);
    }
    static void on_archive(const b3host::CallArgs& a, b3host::CallResult& r, void* user, HookEntry next) {
        const Slot& s = *static_cast<Slot*>(user);
        next(a, r);
        // (stackfree: what the game keeps -- the replay frame's bytes after the call: CB3ReplayFrame 3, CB3CrashReplayFrame 8
        // (+0x3 the brake, +0x4 a word); the controls block itself (often a stack copy, 7 pad bytes) is not read)
        std::uint8_t f[8] = {};
        const std::uint32_t n = s.address == kArchiveCrash ? 8u : 3u;
        if (!reader()(a.gpr[0].w[0], f, n)) return;
        s.self->replay_.bytes(f, n);
    }
    static void on_request(const b3host::CallArgs& a, b3host::CallResult& r, void* user, HookEntry next) {
        const Slot& s = *static_cast<Slot*>(user);
        BehaviourDigest& d = *s.self;
        // (the tick the request falls in: the one after the last line, which has not ended yet)
        std::string l = d.sampler_.next_key() + " " + s.name;
        char b[96];
        const std::uint32_t self = a.gpr[0].w[0], a1 = a.gpr[1].w[0];
        switch (s.kind) {
            case Kind::kStart:
                std::snprintf(b, sizeof b, " v%u %08X", name_of(d.voices_, self, true), d.voice_inputs(a1));
                break;
            case Kind::kStop:
                std::snprintf(b, sizeof b, " v%u", name_of(d.voices_, self, false));
                break;
            case Kind::kUpdate:
                std::snprintf(b, sizeof b, " v%u %08X %08X %08X %08X", name_of(d.voices_, self, false), a.fpr[0], a.fpr[1], a.fpr[2], a.fpr[3]);
                break;
            case Kind::kEsm:
            case Kind::kRaceCar:
                std::snprintf(b, sizeof b, " %08X", a1);
                break;
            case Kind::kStream: {
                // (stackfree: the file name as a string, up to its NUL -- the name itself, whatever buffer holds it)
                char name[64] = {};
                if (a1 >= 0x00100000u && a1 < state_digest::kRamEnd - sizeof name) b3host::copy_from_guest(name, a1, sizeof name - 1);
                for (char& c : name) if (c && (c < 0x21 || c > 0x7E)) c = '_';
                std::snprintf(b, sizeof b, " s%u %s", name_of(d.streams_, self, true), name[0] ? name : "-");
                break;
            }
            case Kind::kStreamStop:
                std::snprintf(b, sizeof b, " s%u", name_of(d.streams_, self, false));
                break;
        }
        l += b;
        next(a, r);
        std::fprintf(d.sound_, "%s\n", l.c_str());
    }
    state_digest::TickSampler sampler_;
    std::vector<Slot> slots_;
    std::FILE* state_ = nullptr;
    std::FILE* saves_ = nullptr;                 // B3NATIVE_SAVE_DIGEST
    std::uint64_t saves_writes_ = ~std::uint64_t(0);   // (the card's write count of the save told last: a retried flush once)
    static BehaviourDigest*& saves_self() { static BehaviourDigest* p = nullptr; return p; }
    // the save item (save_store.h g_flush_observer, the game's thread): the game's save file in the card's image, hashed
    static void on_flush(const std::uint8_t* image, std::size_t size, std::uint64_t writes) {
        BehaviourDigest* d = saves_self();
        if (!d || !d->saves_ || writes == d->saves_writes_) return;
        d->saves_writes_ = writes;
        std::string l = d->sampler_.next_key() + " save";
        std::string why;
        const auto dirs = save::read_card_image(image, size, &why);
        const save::CardFile* game = nullptr;
        if (dirs)
            for (const save::CardSaveDirectory& dir : *dirs)
                if (dir.name == "BASLUS-21050")
                    for (const save::CardFile& f : dir.files)
                        if (f.name == "BASLUS-21050") game = &f;
        if (!game) l += dirs ? " - (no BASLUS-21050 file)" : " ? (" + why + ")";
        else {
            const auto h = sha256(game->content.data(), game->content.size());
            static const char* hex = "0123456789abcdef";
            l += ' ';
            for (const std::uint8_t b : h) { l += hex[b >> 4]; l += hex[b & 15]; }
            l += " " + std::to_string(game->content.size());
        }
        std::fprintf(d->saves_, "%s\n", l.c_str());
        std::fflush(d->saves_);
    }
    std::FILE* sound_ = nullptr;
    std::FILE* input_ = nullptr;   // (input, batch B)
    bool nudge_ = false;
    std::vector<std::pair<std::uint32_t, std::array<std::uint8_t, 5>>> rumble_;   // (f: per pad device object, first seen first)
    std::vector<std::uint32_t> voices_, streams_, waves_;   // (g: named by the order first seen; stackfree: the waves too)
    state_digest::Hasher replay_;                     // (f2: the controls archived in this tick)
    unsigned nudge_race_ = 0, nudge_tick_ = 0;
};

}  // namespace b3native

#endif
