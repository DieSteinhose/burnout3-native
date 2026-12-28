// The native platform's side of RW Audio's IOP executor (boot2 with audio1, 2026-11-06; src/native/rwa_iop.h, audio1's
// src/audio/rwa_iop.cpp): RWA's EE library sends SIF command 0 (0x30-byte packets, sceSifSendCmd) to RWA.IRX on the
// IOP; here they go to the executor, its IOP->EE command-1 replies are queued for the handler the EE registered
// (_RwaRPCSifIntHandler, through sceSifAddCmdHandler(1)) and delivered at the platform's next safe point in interrupt
// context (platform_sif sif_service), its remote-file requests read the disc by name (platform_disc.h), and IOP time
// advances with virtual EE time: one VBlank (4,915,200 EE cycles) = 800 samples at 48 kHz (294.912 MHz / 48 kHz =
// 6,144 cycles per sample).
#include "platform.h"
#include "audio_sink.h"
#include "platform_disc.h"
#include "platform_sif.h"
#include "rwa_iop.h"
#include "../audio/b3route.h"
#include "../audio/spu2_mixer_impl.h"
#include "../audio/spu2_split.h"   // spu2thread: the mixing on a thread of its own (B3_SPU2_SPLIT)
#include "custom_music.h"          // ... Player::apply_add (the custom song added to the frames read)
#include "../audio/spu2_stub_mixer.h"
#include "../audio/sound_contract.h"   // soundc C1: B3NATIVE_SOUND_CONTRACT

#include "b3asset/discfs.h"
#include "b3port/fileio.h"   // UTF-8 paths
#include "b3host/call.h"
#include "b3host/host.h"

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <deque>
#include <vector>
#include <memory>
#include <set>
#include <string>

namespace b3native::platform {
namespace {

std::unique_ptr<b3audio::Spu2Mixer> g_mixer;
b3audio::MirrorRequest g_mirror;   // mirrorfix: MIRROR MODE's request, given to the mixer whenever it exists
std::atomic<int> g_sound_original{-1};   // audioq: SOUND OUTPUT as last set (-1: not yet; the mixer's own default); soundc C6a: 2 Enhanced
// soundc C6a: B3_SOUND_ENHANCED=1 -- SOUND OUTPUT Enhanced whatever the page says (the checks, A/B clips)
bool sound_enhanced_forced() {
    static const bool on = [] { const char* e = std::getenv("B3_SOUND_ENHANCED"); return e && *e == '1'; }();
    return on;
}
int g_sound_applied = -1;
// mac5 (the Mac's looping DJ voice-over and music): sound-RAM uploads take the IRX's time, 0x18C0 bytes less 0x80 a
// job per channel per IRQ wake-up [docs/audio-irx.md §5], instead of completing at once. With instant uploads the
// 0x47 completion of an op-0x46 upload was ready during the send itself, and a reply delivery point inside
// RwaRPCTransfer (time_check at a clock boundary, the semaphore wait) could run its callback func_002B52C0 (pending = 0)
// before _RwaSPU2WaveUploadFromIOP set _rwaGRwaSPU2WaveIOPUploadPending = 1 after the send [C 0x2B51F0]: the flag
// stuck at 1, every wave renderer's upload waited for ever (_RwaWaveRendererFinishExecute: busy), the stream voices
// looped their rings (replay of mac-report 6d8f0f07: the DJ stream from VBlank 18476, 57 s). On a PS2 the upload
// takes milliseconds, so the flag is always set first. B3_RWA_INSTANT_UPLOAD=1 restores the instant model.
RwaIopOptions product_rwa_options() {
    RwaIopOptions o{};
    const char* e = std::getenv("B3_RWA_INSTANT_UPLOAD");
    if (!(e && *e && *e != '0')) o.upload_bytes_per_irq = 0x18C0 - 0x80;
    return o;
}
std::unique_ptr<RwaIop> g_rwa;
// boot2 (2026-11-07, the restore's 3040 transient): IOP / SPU2 time follows virtual EE time continuously, one sample
// per 6,144 EE cycles (every audio timeline derives from the EE cycle counter), from an anchor (the executor's
// creation); before, 800 samples were added at each VBlank, so a command sent mid-frame saw stream positions up to a
// frame old (RWA's EE refills came a poll late)
std::uint64_t g_anchor_cycles = 0, g_anchor_samples = 0;
// safept (2026-11-18): where a catch-up runs. The clock's time check (the executor's time source) and a VBlank are where
// the port delivers every interrupt, so B3ROUTE's command 6 may be delivered there too (when sif::can_deliver_now).
// Inside a platform row the game called (its cid-0 send, the distortion RPC) the IOP advances, but no handler runs.
enum class At { time_check, vblank, row };
bool route_on();
bool route_held();
bool route_deliver(At at, std::uint64_t iop_target);
b3audio::SoundContract* contract();   // soundc C1 (below)
void contract_next();
constexpr std::uint64_t kRouteSlice = 64;   // samples: B3ROUTE's phases are 128 apart (engfix, RoutePlatform below)
void rwa_catch_up(At at) {
    if (!g_rwa) return;
    // engfix: not again from inside the catch-up (B3ROUTE's command-6 handler runs between slices, and its calls reach
    // the clock's time checks)
    static bool busy = false;
    if (busy) return;
    busy = true;
    struct Done { ~Done() { busy = false; } } done;
    const std::uint64_t c = virtual_cycles();
    const std::uint64_t t = g_anchor_samples + (c > g_anchor_cycles ? (c - g_anchor_cycles) / 6144u : 0u);
    const std::uint64_t slice = route_on() ? kRouteSlice : 0x10000000u;
    for (;;) {
        // safept: a held command 6 is answered here, between slices, or the IOP waits at this boundary for a point
        // that can deliver it (the time source is due at once meanwhile)
        if (route_held() && !route_deliver(at, t)) return;
        if (g_rwa->now() >= t) return;
        const std::uint64_t d = t - g_rwa->now();
        const std::uint32_t step = static_cast<std::uint32_t>(d > slice ? slice : d);
        if (b3audio::SoundContract* k = contract()) k->advance(g_rwa->now(), step);
        g_rwa->advance(step);
        contract_next();
    }
}
std::FILE* rwa_log() {
    static std::FILE* f = [] { const char* e = std::getenv("B3NATIVE_RWA_LOG"); return e && *e ? std::fopen(e, "w") : nullptr; }();
    return f;
}

// soundc (batch C, step C1): B3NATIVE_SOUND_CONTRACT=<file> records the engine's contract with the game -- every input
// (clock advances, commands, B3ROUTE's lists and DMAs) and output (replies and their EE data, B3ROUTE's command 6, the
// disc requests, the next event time) in order (src/audio/sound_contract.h), as text (a race: ~100 MB; gzip it to
// keep it), for tests/test_sound_contract.cpp to replay offline. Only reads; off by default.
b3audio::SoundContract* contract() {
    static b3audio::SoundContract* c = []() -> b3audio::SoundContract* {
        const char* e = std::getenv("B3NATIVE_SOUND_CONTRACT");
        if (!(e && *e)) return nullptr;
        static std::FILE* file = std::fopen(e, "wb");
        if (!file) {
            std::fprintf(stderr, "soundc: B3NATIVE_SOUND_CONTRACT: cannot write %s\n", e);
            return nullptr;
        }
        return new b3audio::SoundContract([](const char* t, std::size_t n) { std::fwrite(t, 1, n, file); });
    }();
    return c;
}
std::uint64_t rwa_now();

struct Platform final : RwaIopPlatform {
    void read_ee(std::uint32_t a, void* dst, std::uint32_t n) override {
        std::memcpy(dst, b3host::host_pointer_checked(a & 0x1FFFFFFFu, n), n);
    }
    void write_ee(std::uint32_t a, const void* src, std::uint32_t n) override {
        if (n == 0x680u)
            if (std::FILE* f = rwa_log()) {   // the 0x14 reply area (the siflog's A lines)
                std::fprintf(f, "A %llu ", (unsigned long long)log_poll);
                for (std::uint32_t k = 0; k < n; ++k) std::fprintf(f, "%02x", static_cast<const std::uint8_t*>(src)[k]);
                std::fprintf(f, "\n");
            }
        if (b3audio::SoundContract* k = contract()) k->write_ee(rwa_now(), a, src, n);
        std::memcpy(b3host::host_pointer_checked(a & 0x1FFFFFFFu, n), src, n);
    }
    void reply(const std::uint32_t packet[12]) override {
        if (std::FILE* f = rwa_log())   // sync1: v= VBlank, c= virtual EE cycles (as the siflog's c=)
            std::fprintf(f, "U %llu %x %x %x t=%llu v=%llu c=%llu\n", (unsigned long long)log_poll, packet[4], packet[9], packet[10],
                         (unsigned long long)(g_rwa ? g_rwa->now() : 0), (unsigned long long)kernel().vblanks,
                         (unsigned long long)virtual_cycles());
        if (b3audio::SoundContract* k = contract()) k->reply(rwa_now(), packet);
        sif::queue_cmd_reply(1, packet, 0x30);
    }
    // the executor's handles are > 0; the disc's from 0
    int file_open(const char* name) override {
        const int h = disc::open(name);
        static std::set<std::string> said;
        if (h < 0 && said.insert(name).second) {   // fsrobust2: said once a name (the IRX then answers the file's reads from its staging buffer as it last was)
            std::printf("rwa: the IOP could not open %s (VBlank %llu): the game's reads of it get no data\n", name,
                        (unsigned long long)kernel().vblanks);
            std::fflush(stdout);
        }
        const int r = h < 0 ? -1 : h + 1;
        if (b3audio::SoundContract* k = contract()) k->file_open(rwa_now(), name, disc::resolve(name), r);
        return r;
    }
    int file_read(int h, void* dst, std::uint32_t n) override {
        const int got = static_cast<int>(disc::read(h - 1, dst, n));
        if (b3audio::SoundContract* k = contract()) k->file_read(rwa_now(), h, n, got, dst);
        return got;
    }
    int file_seek(int h, std::uint32_t pos) override {
        const int r = disc::seek(h - 1, pos, 0) < 0 ? -1 : 0;
        if (b3audio::SoundContract* k = contract()) k->file_seek(rwa_now(), h, pos, r);
        return r;
    }
    void file_close(int h) override {
        if (b3audio::SoundContract* k = contract()) k->file_close(rwa_now(), h);
        disc::close(h - 1);
    }
};

Platform g_platform;
b3audio::AudioSink* g_sink = nullptr;

// engpan (2026-11-18): B3ROUTE.IRX, Criterion's distortion router (docs/audio-b3route.md, src/audio/b3route.h), beside
// the executor as on a PS2 (loaded right after RWA.IRX). CB3SoundESMHigh::Start sends the player car's engine-model
// voices (SetChannels' mask) to core 0's wet bus only; B3ROUTE hands each 256-sample block of that bus to the EE (SIF
// command 6), whose handler (func_002FC530, platform_distortion.cpp) runs the two DSP blocks -- the left channel through
// one, the right through the other -- and mixes them to one mono signal panned by the car's gains (func_002FC820), and
// B3ROUTE plays the result through core 1's sound-data input. Without it (the port before engpan) those voices played
// dry with the engine model's channel pans: the hard-left and hard-right layers apart, bass on one side and the mids /
// highs on the other.
//
// engfix (2026-11-18): the EE's answer must be in B3ROUTE's Fuzzy buffer before the next B / D phase, 128 samples after
// the command (docs/audio-b3route.md §9). Queued for the next safe point (as engpan first did) it often was not: the IOP
// catches up hundreds of samples at a time (the VBlank hook after an idle jump to the VBlank, a command's catch-up), so
// several phases ran in one advance with no EE in between -- 44 % of the Fuzzy writes repeated the previous frame, and
// a second Clean block overwrote the first before the handler read it (blocks dropped and repeated: the engine quiet,
// crackling at the 128-sample seams). Now the command is held here and delivered between IOP slices of at most
// kRouteSlice samples (rwa_catch_up), so every block is answered before its B / D phase.
//
// safept (2026-11-18): engfix delivered it wherever the catch-up ran -- also inside the game's cid-0 send and the
// distortion RPC rows, from the time source with interrupts disabled, and inside another handler -- so the handler and
// its generated helpers could run nested where no interrupt is ever delivered (race: 127 times inside the thread
// manager's VBlank handler, interrupts off). Now only at a point that delivers interrupts (a time check or a VBlank,
// sif::can_deliver_now) and while no ptr_arg window is open on the thread (b3host/call.h PtrArg: host-stack bytes
// copied onto the guest stack and written back after the call; race: 226 deliveries inside the car physics,
// CollideWheels / DoWheelLineCollision, had one open). Elsewhere the IOP stops at the slice boundary after the send and
// waits there (race: 8 samples at most, never past kRouteMaxWait), so the answer still lands at the same IOP time: the
// sound is byte-identical to engfix's (core 0's wet bus and core 1's MEMIN over a whole race).
constexpr std::uint64_t kRouteMaxWait = 800;   // samples (a VBlank): past it, the command is queued and the IOP goes on
struct RoutePlatform final : B3RoutePlatform {
    void write_ee(std::uint32_t a, const void* src, std::uint32_t n) override {
        if (b3audio::SoundContract* k = contract()) k->route_write_ee(rwa_now(), a, src, n);
        b3host::copy_to_guest(a, src, n);
    }
    void send_cmd(const std::uint32_t* packet, std::uint32_t size) override {
        if (b3audio::SoundContract* k = contract()) k->route_cmd(rwa_now(), packet, size);
        if (held) late();   // two sends with no catch-up boundary between them (cannot happen with 64-sample slices)
        std::memcpy(pkt, packet, std::min<std::uint32_t>(size, sizeof pkt));
        pkt_size = std::min<std::uint32_t>(size, sizeof pkt);
        held = true;
    }
    // libsif's dispatch of the command, in interrupt context: now, at a point that delivers interrupts (no handler
    // registered, or the channel closed: queued, and dropped there with a note, as before)
    bool deliver(At at, std::uint64_t iop_target) {
        if (at != At::row && sif::can_deliver_now() && !b3host::detail::windows_open()) {
            held = false;
            ++(at == At::vblank ? stats.at_vblank : stats.at_time_check);
            // perfA (batch A, 2026-12-17): B3NATIVE_ROUTE_LOG=<file>: each delivery's IOP time beside the EE's -- a
            // direct call opens no ptr_arg window, so a delivery can come at an earlier EE point; the IOP waits at its
            // slice boundary either way, so the IOP column stays the same (the check of that claim)
            static std::FILE* route_log = [] { const char* e = std::getenv("B3NATIVE_ROUTE_LOG"); return e && *e ? std::fopen(e, "w") : nullptr; }();
            if (route_log)
                std::fprintf(route_log, "D v=%llu iop=%llu ee=%llu %s\n", (unsigned long long)kernel().vblanks,
                             (unsigned long long)(g_rwa ? g_rwa->now() : 0), (unsigned long long)virtual_cycles(),
                             at == At::vblank ? "vblank" : "time");
            if (!sif::deliver_cmd_now(6, pkt, pkt_size)) sif::queue_cmd_reply(6, pkt, pkt_size);
            return true;
        }
        const std::uint64_t wait = iop_target > g_rwa->now() ? iop_target - g_rwa->now() : 0;
        if (wait > stats.max_wait) stats.max_wait = wait;
        if (wait <= kRouteMaxWait) {
            ++(at == At::row ? stats.waits_row : stats.waits_point);
            return false;
        }
        late();
        return true;
    }
    void late() {   // the old way (engpan): at the next safe point, after the IOP has gone on (a repeated frame)
        held = false;
        ++stats.late;
        sif::queue_cmd_reply(6, pkt, pkt_size);
    }
    std::uint32_t pkt[8] = {};
    std::uint32_t pkt_size = 0;
    bool held = false;
    struct {   // safept: printed with B3_B3ROUTE_STATS=1 (print_route_stats)
        std::uint64_t at_time_check = 0, at_vblank = 0, waits_point = 0, waits_row = 0, late = 0, max_wait = 0;
    } stats;
};
RoutePlatform g_route_platform;
std::unique_ptr<B3Route> g_route;
std::vector<std::vector<std::uint8_t>> g_route_early;   // command lists sent before the executor exists
bool route_enabled() {
    static const bool on = [] { const char* e = std::getenv("B3_B3ROUTE"); return !(e && *e == '0'); }();
    return on;
}
bool route_on() { return g_route != nullptr; }
bool route_held() { return g_route_platform.held; }
bool route_deliver(At at, std::uint64_t iop_target) { return g_route_platform.deliver(at, iop_target); }
void route_call(const std::uint8_t* list, std::uint32_t bytes) {
    if (b3audio::SoundContract* k = contract()) k->route_rpc(rwa_now(), list, bytes);
    g_route->call(B3Route::kRpcId, list, bytes, nullptr, 0);
    contract_next();
}
// safept: B3_B3ROUTE_STATS=1 prints the module's counts and where command 6 was delivered, at exit (stderr)
void print_route_stats() {
    if (!g_route) return;
    const B3RouteStats& r = g_route->stats();
    const auto& p = g_route_platform.stats;
    std::fprintf(stderr,
                 "B3ROUTE sends %llu ee_dmas %llu writes %llu fresh %llu stale %llu skipped_busy %llu | command 6 "
                 "delivered at time checks %llu, VBlanks %llu; waits at a point %llu, in a row %llu; late %llu; max "
                 "wait %llu samples\n",
                 (unsigned long long)r.sends, (unsigned long long)r.ee_dmas, (unsigned long long)r.writes,
                 (unsigned long long)r.writes_fresh, (unsigned long long)r.writes_stale,
                 (unsigned long long)r.skipped_busy, (unsigned long long)p.at_time_check,
                 (unsigned long long)p.at_vblank, (unsigned long long)p.waits_point, (unsigned long long)p.waits_row,
                 (unsigned long long)p.late, (unsigned long long)p.max_wait);
}
// the executor's creation (its first command): B3ROUTE hooks its SPU2 interrupt, then takes any earlier lists
void create_route() {
    if (!route_enabled() || g_route) return;
    if (const char* e = std::getenv("B3_B3ROUTE_STATS"); e && *e == '1') std::atexit(print_route_stats);
    g_route = std::make_unique<B3Route>(g_route_platform, *g_rwa);
    for (const auto& l : g_route_early) route_call(l.data(), static_cast<std::uint32_t>(l.size()));
    g_route_early.clear();
}
std::uint64_t rwa_now() { return g_rwa ? g_rwa->now() : 0; }
// the engine's next event time after an input (written when it changed)
void contract_next() {
    if (b3audio::SoundContract* k = contract(); k && g_rwa) k->next_event(g_rwa->now(), g_rwa->next_event_time());
}
void (*g_music_render)(std::int32_t*, std::size_t) = nullptr;   // set_music_overlay
b3audio::BoostMusic g_custom_boost;   // boostmusic: the custom song's frames (set_music_boost's target)
void (*g_music_after)(const std::int16_t*, std::size_t) = nullptr;
bool (*g_output_current)() = nullptr;                             // set_output_current_hook
b3audio::Spu2SplitMixer* g_split = nullptr;                       // sndthread: the mixer when its thread pushes the frames
// spu2thread: the custom song's share of the frames rendered but not yet read, from frame g_add_from on (2 per frame)
std::deque<std::int32_t> g_add_q;
std::uint64_t g_add_from = 0, g_rendered = 0, g_read = 0;


}  // namespace

void set_sound_output_original(bool original) { set_sound_output(original ? 1 : 0); }
void set_sound_output(int mode) { g_sound_original.store(sound_enhanced_forced() ? 2 : std::clamp(mode, 0, 2)); }

void install_rwa_iop(b3audio::AudioSink* sink) {
    g_sink = sink;
    // boot2 (2026-11-07): the SPU2-equivalent mixer by default -- the stub answered ENVX / NAX reads (RW Audio's voice
    // state, which the EE reads back through replies) unlike an SPU2, so the mixer is part of the game's behaviour,
    // the same with or without a sink. The reverb presets come from the user's LIBSD.IRX (never in the repo).
    const char* m = std::getenv("B3NATIVE_MIXER");
    if (m && std::string(m) == "stub") {
        g_mixer = std::make_unique<b3audio::Spu2StubMixer>();
        stub_note("RW Audio mixer", "B3NATIVE_MIXER=stub: the stub mixer (positions and the clock, no sound)");
    } else {
        g_mixer = b3audio::make_spu2_mixer(g_sink && g_sink->thread_push());   // spu2thread; sndthread: every PC with a live device
        // sndthread (audit §2.1): the thread delivers each VBlank's frames itself -- the custom song's added as the read
        // loop below adds them, the sink's VBlank state as it was at that VBlank's hook (a VBlank of its own each time)
        g_split = dynamic_cast<b3audio::Spu2SplitMixer*>(g_mixer.get());
        if (g_split && g_sink && g_sink->thread_push())
            g_split->set_push([](std::int16_t* lr, std::size_t n, std::uint64_t first, const b3audio::Spu2SplitMixer::Out& o) {
                if (!o.add.empty() && o.add_from >= first && o.add_from - first < n) {
                    const std::size_t off = static_cast<std::size_t>(o.add_from - first);
                    b3music::Player::apply_add(lr + 2 * off, o.add.data(), std::min(o.add.size() / 2, n - off));
                }
                if (g_music_after) g_music_after(lr, n);   // (debugging only: the output's level)
                g_sink->vblank_frames();
                g_sink->push_state(lr, n, o.state);
            });
        else
            g_split = nullptr;
        const std::string libsd = disc::root() + "/IOP/LIBSD.IRX";
        std::vector<std::uint8_t> irx;   // iso1: from the disc folder or the disc image (b3asset/discfs.h)
        if (!b3asset::disc::read_file(b3io::u8path(libsd), irx) || !b3audio::load_libsd_reverb_presets_bytes(irx))
            stub_note("RW Audio mixer", "libsd reverb presets not loaded from " + libsd + ": reverb silent");
    }
    g_mirror.attach(g_mixer.get());   // mirrorfix: a MIRROR MODE asked for before this mixer existed
    sif::set_cmd_sink(0, [](const sif::SentCmd& c) {
        if (!g_rwa) {
            // streamslow: the EA Trax files' headers and song starts read ahead now (the race opens one and reads a song's
            // start at once, in place on the game's thread before)
            disc::warm("tracks\\_EATrax0.rws");
            disc::warm("tracks\\_EATrax1.rws");
            disc::warm("tracks\\_femain.m2v", 2u << 20);   // (the front end's movie: its first 2 MB)
            g_rwa = std::make_unique<RwaIop>(g_platform, *g_mixer, product_rwa_options());
            g_anchor_cycles = virtual_cycles();
            g_anchor_samples = 0;
            if (b3audio::SoundContract* k = contract()) k->options(g_rwa->options().upload_bytes_per_irq, route_enabled());
            create_route();
        }
        rwa_catch_up(At::row);
        std::uint32_t pkt[12];
        std::memcpy(pkt, b3host::host_pointer_checked(c.packet, 0x30), 0x30);
        if (std::FILE* f = rwa_log()) {
            std::fprintf(f, "S %llu %x t=%llu v=%llu c=%llu ", (unsigned long long)log_poll, pkt[4], (unsigned long long)g_rwa->now(), (unsigned long long)kernel().vblanks, (unsigned long long)virtual_cycles());
            for (int k = 0; k < 12; ++k) std::fprintf(f, "%08x", pkt[k]);
            std::fprintf(f, " ");
            if (c.extra && c.extra_size && c.extra_size <= 0x1000u)
                if (const auto* pl = static_cast<const std::uint8_t*>(b3host::host_pointer(c.extra & 0x1FFFFFFFu, c.extra_size)))
                    for (std::uint32_t k = 0; k < c.extra_size; ++k) std::fprintf(f, "%02x", pl[k]);
            std::fprintf(f, "\n");
        }
        if (b3audio::SoundContract* k = contract()) {   // (the payload as send_cmd reads it: none without a source)
            const void* pl = c.extra && c.extra_size ? b3host::host_pointer_checked(c.extra & 0x1FFFFFFFu, c.extra_size) : nullptr;
            k->cmd(g_rwa->now(), pkt, c.extra_dest, pl, pl ? c.extra_size : 0);
        }
        g_rwa->send_cmd(pkt, c.extra, c.extra_dest, c.extra_size);
        contract_next();
    });
    // boot2 (sync1's case: a 0x33 due 4 samples after its command came a VBlank late): the executor's own next event
    // armed on the virtual clock, so it runs at its sample time, not at the next command or VBlank
    set_extra_time_source(
        [] {
            if (!g_rwa) return ~std::uint64_t{0};
            const std::uint64_t t = g_rwa->next_event_time();
            if (t == ~std::uint64_t{0}) return ~std::uint64_t{0};
            if (route_held()) return std::uint64_t{0};   // safept: a held command 6: due at the next time check
            return t <= g_anchor_samples ? g_anchor_cycles : g_anchor_cycles + (t - g_anchor_samples) * 6144u;
        },
        [] { rwa_catch_up(At::time_check); });
    add_vblank_hook([] {
        if (!g_rwa) return;
        int o = g_sound_original.load();
        if (o < 0 && sound_enhanced_forced()) o = 2;   // (soundc C6a: no page to say it)
        if (o != g_sound_applied && o >= 0) {   // audioq: SOUND OUTPUT (soundc C6a: 2 Enhanced)
            g_mixer->set_hard_clip(o == 1);   // (spu2thread: a virtual; the stub ignores it)
            g_mixer->set_enhanced(o == 2);
            g_sound_applied = o;
        }
        rwa_catch_up(At::vblank);
        // the custom soundtrack (custom_music.h; headless too): its share of this VBlank's frames now, in the pieces the
        // reads below take them in when they are all read at once (spu2thread: they may come a VBlank later)
        const std::uint64_t rendered = g_mixer->time_rendered();
        if (g_music_render) {
            if (g_add_q.empty()) g_add_from = g_rendered;
            std::int32_t add[2 * 2048];
            for (std::uint64_t left = rendered - g_rendered; left > 0;) {
                const std::size_t c = static_cast<std::size_t>(std::min<std::uint64_t>(left, 2048));
                g_music_render(add, c);
                if (!g_custom_boost.idle())   // boostmusic: the custom song's frames through the music's filter
                    for (std::size_t f = 0; f < c; ++f) {
                        double l = add[2 * f], r = add[2 * f + 1];
                        g_custom_boost.step(l, r);
                        add[2 * f] = std::int32_t(std::clamp(std::llround(l), -2147483647LL, 2147483647LL));
                        add[2 * f + 1] = std::int32_t(std::clamp(std::llround(r), -2147483647LL, 2147483647LL));
                    }
                g_add_q.insert(g_add_q.end(), add, add + 2 * c);
                left -= c;
            }
        }
        const std::uint64_t own = g_rendered;   // this VBlank's own frames start here
        g_rendered = rendered;
        if (rendered != 0 && rendered != g_rwa->now()) {   // (0: the stub mixer, no sound, keeps no time) audiocut: the invariant rendered_frames() rests on (a review's check) -- the
            // mixer's game-side time is the IOP clock after the catch-up, in every mixing mode; a change that moves it onto
            // the mixing thread fails here (and every check run: B3HOST_FATAL_ABORT=1 aborts)
            static bool said = false;
            if (!said) {
                said = true;
                std::fprintf(stderr, "audiocut: FAIL the mixer's rendered frames (%llu) are not the IOP clock (%llu) at the VBlank: "
                             "the audio item's cut would follow the mixing thread\n", (unsigned long long)rendered,
                             (unsigned long long)g_rwa->now());
            }
            if (const char* e = std::getenv("B3HOST_FATAL_ABORT"); e && *e == '1') std::abort();
        }
        const bool current = g_output_current && g_output_current();
        g_mixer->set_output_current(current);
        if (g_split && !current && g_split->can_post()) {   // sndthread: this VBlank's frames [g_read, rendered) by the thread
            b3audio::Spu2SplitMixer::Out o;
            o.state = g_sink->vblank_state();
            const std::uint64_t n = rendered - std::min(rendered, g_read);
            // (the song's share of them, in one piece, as the read loop below takes it chunk by chunk)
            const std::uint64_t skip = g_read < g_add_from ? std::min<std::uint64_t>(n, g_add_from - g_read) : 0;
            if (!g_add_q.empty() && skip < n) {
                const std::size_t m = static_cast<std::size_t>(std::min<std::uint64_t>(n - skip, g_add_q.size() / 2));
                o.add.assign(g_add_q.begin(), g_add_q.begin() + std::ptrdiff_t(2 * m));
                g_add_q.erase(g_add_q.begin(), g_add_q.begin() + std::ptrdiff_t(2 * m));
                o.add_from = g_read + skip;
                g_add_from = g_read + skip + m;
            }
            g_read = rendered;
            g_split->post_out(std::move(o));
            return;
        }
        std::int16_t buf[2 * 2048];
        for (std::size_t n; (n = g_mixer->read_output(buf, 2048)) > 0;) {
            const std::size_t mark = g_read <= own && own < g_read + n ? static_cast<std::size_t>(own - g_read) : n;   // (n: none here)
            // (frames from before the song was installed have none; the queue's first is frame g_add_from)
            std::size_t skip = g_read < g_add_from ? static_cast<std::size_t>(std::min<std::uint64_t>(n, g_add_from - g_read)) : 0;
            if (!g_add_q.empty() && skip < n) {
                const std::size_t m = std::min(n - skip, g_add_q.size() / 2);
                std::int32_t add[2 * 2048];
                std::copy(g_add_q.begin(), g_add_q.begin() + std::ptrdiff_t(2 * m), add);
                g_add_q.erase(g_add_q.begin(), g_add_q.begin() + std::ptrdiff_t(2 * m));
                b3music::Player::apply_add(buf + 2 * skip, add, m);
                g_add_from = g_read + skip + m;
            }
            g_read += n;
            if (g_music_after) g_music_after(buf, n);
            if (g_sink) {   // (split where this VBlank's own frames begin)
                if (mark > 0) g_sink->push(buf, mark);
                if (mark < n) {
                    g_sink->vblank_frames();
                    g_sink->push(buf + 2 * mark, n - mark);
                }
            }
        }
    });
}

void b3route_rpc(const void* list, std::uint32_t bytes) {
    if (!route_enabled()) return;
    const auto* p = static_cast<const std::uint8_t*>(list);
    if (!g_route) {
        g_route_early.emplace_back(p, p + bytes);
        return;
    }
    rwa_catch_up(At::row);
    route_call(p, bytes);
}

bool b3route_sif_dma(std::uint32_t iop_addr, const void* src, std::uint32_t n) {
    const bool took = g_route && g_route->sif_dma_to_iop(iop_addr, src, n);
    if (g_route)
        if (b3audio::SoundContract* k = contract()) {
            k->route_dma(rwa_now(), iop_addr, src, n, took);
            contract_next();
        }
    return took;
}

int mirror_audio_applied(std::uint64_t* at) { return b3audio::mirror_applied(at); }   // oldbugs (the log)

void set_mirror_audio(bool on) { g_mirror.set(on, g_mixer.get()); }   // oldbugs (MIRROR MODE); mirrorfix: kept for a later mixer

void set_music_boost(std::uint64_t voices, float target) {   // boostmusic
    static std::uint64_t last_voices = 0;
    static float last_target = 0;
    if (g_mixer && (voices != last_voices || target != last_target)) g_mixer->set_music_boost(voices, target);
    last_voices = voices;
    last_target = target;
    g_custom_boost.set_target(target);
}

void set_music_overlay(void (*render)(std::int32_t* add, std::size_t frames), void (*after)(const std::int16_t* lr, std::size_t frames)) {
    g_music_render = render;
    g_music_after = after;
}
void set_output_current_hook(bool (*current)()) { g_output_current = current; }
// audiocut: g_rendered is set only in the VBlank hook (game thread) from time_rendered() after the catch-up -- the
// inline mixer's time or the split / push mixer's control-mixer time, both run by the game thread: the IOP clock as of
// that VBlank in every mode. Keep it a game-side clock: the mixing thread's progress must never reach it.
std::uint64_t rendered_frames() { return g_rendered; }

void drain_sound_at_exit() {
    auto* split = dynamic_cast<b3audio::Spu2SplitMixer*>(g_mixer.get());   // (the thread's pushes, or its lagged reads)
    if (!split || !g_rwa) return;
    std::int16_t buf[2 * 2048];
    for (std::size_t n; (n = split->drain_at_exit(buf, 2048)) > 0;) {   // (the custom song's share added as the read loop adds it)
        const std::size_t skip = g_read < g_add_from ? static_cast<std::size_t>(std::min<std::uint64_t>(n, g_add_from - g_read)) : 0;
        if (!g_add_q.empty() && skip < n) {
            const std::size_t m = std::min(n - skip, g_add_q.size() / 2);
            std::int32_t add[2 * 2048];
            std::copy(g_add_q.begin(), g_add_q.begin() + std::ptrdiff_t(2 * m), add);
            g_add_q.erase(g_add_q.begin(), g_add_q.begin() + std::ptrdiff_t(2 * m));
            b3music::Player::apply_add(buf + 2 * skip, add, m);
            g_add_from = g_read + skip + m;
        }
        g_read += n;
        if (g_music_after) g_music_after(buf, n);
        if (g_sink) g_sink->push(buf, n);
    }
}

}  // namespace b3native::platform
