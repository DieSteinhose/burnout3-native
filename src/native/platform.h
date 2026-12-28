// platform.h -- the native backend's hand-written tier (docs/standalone.md §8): retail library and runtime functions
// that have a native replacement here rather than in gen/decomp or b3port libm.
// X(name, address, entry) with entry a void(const b3host::CallArgs&, b3host::CallResult&).
#ifndef B3NATIVE_PLATFORM_H
#define B3NATIVE_PLATFORM_H

#include "b3host/host.h"
#include "b3host/native_backend.h"
#include "hw_model.h"
#include "net_addr.h"

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <array>
#include <vector>

namespace b3audio { struct AudioSink; }
namespace b3native::platform {

// The stub log: every platform stub that leaves guest state the game could read different from retail (state retail's
// code would have written, or a value the game reads back) notes it here, so a RAM difference can be traced
// to a stub. `effect` says what retail would have done and where. Printed by the tools; B3NATIVE_STUBLOG=<file> also
// appends it there at exit.
struct StubEvent {
    const char* stub;
    std::string effect;
    unsigned calls;
};
void stub_note(const char* stub, const std::string& effect);
const std::vector<StubEvent>& stub_log();
// A platform stub met a call it does not model (an argument or state retail would handle and the stub cannot): fatal.
[[noreturn]] void stub_unexpected(const char* stub, const std::string& what);
// boot2: B3NATIVE_MAX_VBLANKS reached (the run is ended on purpose after that many virtual VBlanks)
struct VBlankLimit : std::runtime_error {
    std::uint64_t vblanks;
    explicit VBlankLimit(std::uint64_t n) : std::runtime_error("VBlank limit reached after " + std::to_string(n) + " virtual VBlanks"), vblanks(n) {}
};
// exit() reached: the program ends (thrown through native code to the tool that started it).
struct NativeExit : std::runtime_error {
    int code;
    explicit NativeExit(int c) : std::runtime_error("exit(" + std::to_string(c) + ")"), code(c) {}
};

void initialize_cpp_rts(const b3host::CallArgs& a, b3host::CallResult& r);
void crt0_init_cpp(const b3host::CallArgs& a, b3host::CallResult& r);
void flush_cache(const b3host::CallArgs& a, b3host::CallResult& r);
void init_sys(const b3host::CallArgs& a, b3host::CallResult& r);
void exit_(const b3host::CallArgs& a, b3host::CallResult& r);
void load_exec_ps2(const b3host::CallArgs& a, b3host::CallResult& r);   // fe1
// C runtime (src/native/platform_crt.cpp)
void memset_(const b3host::CallArgs&, b3host::CallResult&);
void fabs_(const b3host::CallArgs&, b3host::CallResult&);
void ceil_(const b3host::CallArgs&, b3host::CallResult&);   // online 1
void memcpy_(const b3host::CallArgs&, b3host::CallResult&);
void memmove_(const b3host::CallArgs&, b3host::CallResult&);
void memcmp_(const b3host::CallArgs&, b3host::CallResult&);
void strlen_(const b3host::CallArgs&, b3host::CallResult&);
void strcpy_(const b3host::CallArgs&, b3host::CallResult&);
void strncpy_(const b3host::CallArgs&, b3host::CallResult&);
void strcat_(const b3host::CallArgs&, b3host::CallResult&);
void strncat_(const b3host::CallArgs&, b3host::CallResult&);
void strcmp_(const b3host::CallArgs&, b3host::CallResult&);
void strncmp_(const b3host::CallArgs&, b3host::CallResult&);
void strcasecmp_(const b3host::CallArgs&, b3host::CallResult&);
void strncasecmp_(const b3host::CallArgs&, b3host::CallResult&);   // fb1
void strchr_(const b3host::CallArgs&, b3host::CallResult&);
void strrchr_(const b3host::CallArgs&, b3host::CallResult&);
void strpbrk_(const b3host::CallArgs&, b3host::CallResult&);
void register_global_object(const b3host::CallArgs&, b3host::CallResult&);
void construct_array(const b3host::CallArgs&, b3host::CallResult&);
void muldi3(const b3host::CallArgs&, b3host::CallResult&);
void divdi3(const b3host::CallArgs&, b3host::CallResult&);
void moddi3(const b3host::CallArgs&, b3host::CallResult&);
void udivdi3(const b3host::CallArgs&, b3host::CallResult&);
void umoddi3(const b3host::CallArgs&, b3host::CallResult&);
void strstr_(const b3host::CallArgs&, b3host::CallResult&);
void qsort_(const b3host::CallArgs&, b3host::CallResult&);   // rt1
void strtol_(const b3host::CallArgs&, b3host::CallResult&);   // rt1
void atoi_(const b3host::CallArgs&, b3host::CallResult&);     // rt1
void strtoul_(const b3host::CallArgs&, b3host::CallResult&);   // online 1
void strtok_(const b3host::CallArgs&, b3host::CallResult&);   // online 1
void rand_(const b3host::CallArgs&, b3host::CallResult&);     // rt1
void srand_(const b3host::CallArgs&, b3host::CallResult&);   // online 1
void strupr_(const b3host::CallArgs&, b3host::CallResult&);
// platform_printf.cpp (boot1)
void snprintf_(const b3host::CallArgs&, b3host::CallResult&);
void sprintf_(const b3host::CallArgs&, b3host::CallResult&);
void vsprintf_(const b3host::CallArgs&, b3host::CallResult&);
void printf_(const b3host::CallArgs&, b3host::CallResult&);
void sce_printf_(const b3host::CallArgs&, b3host::CallResult&);
void sinit_(const b3host::CallArgs&, b3host::CallResult&);
void std_(const b3host::CallArgs&, b3host::CallResult&);
// platform_iop.cpp (boot1)
void sif_init_rpc(const b3host::CallArgs&, b3host::CallResult&);
void sif_reboot_iop(const b3host::CallArgs&, b3host::CallResult&);
void sif_sync_iop(const b3host::CallArgs&, b3host::CallResult&);
void sif_load_file_reset(const b3host::CallArgs&, b3host::CallResult&);
// the power-off handler the game registered (sceCdPOffCallback; platform_devices.cpp), for the platform layer; 0 if none
void power_off_handler(b3host::gaddr& func, b3host::gaddr& arg);
void get_thread_id(const b3host::CallArgs&, b3host::CallResult&);
void change_thread_priority(const b3host::CallArgs&, b3host::CallResult&);
// the kernel's INTC handler list as the platform keeps it (for the S5 frame scheduler)
struct IntcHandler {
    std::int32_t id;
    std::uint32_t cause;
    b3host::gaddr handler, argument;
};
std::vector<IntcHandler> intc_handlers();
std::uint32_t intc_mask();
void note_libkernl_timer_handler();   // _InitSys: libkernl's InitTimer registration (id 1)
void add_intc_handler(const b3host::CallArgs&, b3host::CallResult&);
void enable_intc(const b3host::CallArgs&, b3host::CallResult&);
void disable_intc(const b3host::CallArgs&, b3host::CallResult&);
std::uint32_t osd_config_param();
void scf_get_aspect(const b3host::CallArgs&, b3host::CallResult&);
void get_osd_config_param(const b3host::CallArgs&, b3host::CallResult&);
void get_osd_config_param2(const b3host::CallArgs&, b3host::CallResult&);
// the hardware model behind b3hw_* (platform_hw.cpp, boot1)
void install_hw_model(b3host::NativeBackend& nb);
HwModel& hw_model();
// layer_check: B3NATIVE_DMA_LOG's events (platform_hw.cpp): 'd' a DMA completion, 'i' a DMAC callback delivered
void dma_log(char kind, unsigned channel);
KernelModel& kernel();
// boot2: the kernel's interrupt delivery (platform_iop.cpp): one virtual VBlank, one DMAC channel interrupt
void vblank();
void time_check();                 // boot2: deliver the VBlanks virtual EE time has reached
void gate_latched();               // H3: a GIF transfer under the PATH3 mask: the gate's wake-up (platform_iop.cpp)
std::uint64_t virtual_cycles();
// logsched (audit 3.6): the logical schedule -- the clock moves only in waits
// (vblank, idle_step, the busy-wait idle skip); guest code takes no time; DMA completions at the next dispatched call.
// The default from 1.6.0; B3_SCHEDULE=cycle: the cost clock (every release before 1.6.0 -- a replay without a
// `schedule=logical` option plays on it). Chosen once, before the first time event (a replay's OPTS set it first).
bool logical_schedule();
void set_logical_schedule(bool on);
// logsched: the spin guard's bound in VBlanks of work (default 4; B3_SCHEDULE_SPIN; a replay's schedule_spin): a run of
// guest code that long with no wait is a runaway poll -- the clock moves as in a wait
unsigned spin_vblanks();
void set_spin_vblanks(unsigned n);
// logsched: a call that guest code makes in a tight polling loop (FlushCache in RW Audio's `while (!reply)
// FlushCache(0);`): in the logical schedule, the same caller calling again with almost no work between, 8 times in a
// row, is a wait -- the clock jumps to the next event. Nothing in the cycle schedule.
void logical_poll_hint();
// a game thread's loop that would spin on the PS2 until another thread preempts it (no call that waits): under the
// logical schedule, the clock to the next event, counted as a known poll wait (the network thread: platform_netmsg.cpp)
void logical_wait_for_event();
// extreme5: the frame budget's headroom. The guest's work runs at 1 EE cycle per `k` guest instructions from now on
// (1: the PS2's, the default; 2 doubles what a frame holds before it slips a VBlank, as an EE overclock would). The
// virtual EE clock (virtual_cycles, COP0 Count = work_cycles) goes on without a jump; the VBlank grid, the alarms and
// every timed event stay on EE time. Set by native_play at a VBlank (a race with Extreme traffic only).
std::uint64_t work_cycles(std::uint64_t cost);   // a cost count's work in EE cycles (COP0 Count: the time waited left out)
unsigned work_scale();
void set_work_scale(unsigned k);
std::uint64_t next_vblank_start(std::uint64_t t);   // boot2: the first virtual VBlank start at or after t
void arm_virtual_time(b3host::NativeBackend& nb);
void rearm_virtual_time();   // boot2: a new timed event (a delayed SIF completion)
void idle_step();   // boot2: the idle loop's next event (an alarm before the next VBlank, else the VBlank)
// boot2: one extra timed event source on the virtual clock (RW Audio's IOP executor): next_cycles() its next event in EE
// cycles (~0 none), due() run when the clock reaches it
void set_extra_time_source(std::function<std::uint64_t()> next_cycles, std::function<void()> due);
bool skip_to_next_event();   // boot2: native_play's idle hook (rt1): jump to the next pending event; never in proof runs
// boot2: work that runs at every virtual VBlank, after the INTC handlers (RW Audio's IOP time)
std::vector<std::function<void()>>& vblank_hooks();
void add_vblank_hook(std::function<void()> h);
// boot2: RW Audio's IOP executor behind SIF command 0 (platform_rwa.cpp; not in the platform unit tests)
// boot2: the mixer is the SPU2-equivalent one by default (B3NATIVE_MIXER=stub: the old stub, for comparisons), with
// libsd's reverb presets from the install's IOP/LIBSD.IRX; `sink` (audio_sink.h) receives each VBlank's 48 kHz frames
void install_rwa_iop(b3audio::AudioSink* sink = nullptr);
// custom soundtrack (2026-11-10, remaster-features §6; src/native/custom_music.h): a host source mixed into each
// VBlank's rendered 48 kHz frames before they go to the sink (s16 stereo, added in place); null: none (the default)
// The custom soundtrack (custom_soundtrack.h): `render` gives its share of a VBlank's output frames (s16 units, not
// saturated), called when the SPU2 mixer has rendered them, in 2048-frame pieces; the platform adds it (saturated) to
// those frames when the host gets them, then calls `after` with them (debugging). nullptr: none.
void set_music_overlay(void (*render)(std::int32_t* add, std::size_t frames), void (*after)(const std::int16_t* lr, std::size_t frames));
// boostmusic (src/audio/boost_music.h; BOOST MUSIC): the SPU2 voices playing the disc's music (bit 24 core + voice) and
// the boost's target (0..1) for the mixer, the same target for the custom song's frames (set_music_overlay's)
void set_music_boost(std::uint64_t voices, float target);
// oldbugs (MIRROR MODE): the game's sound swapped left / right at the output (its music too), at the output's next silence
void set_mirror_audio(bool on);
// (the log) the swap as the mixer last made it: 1 made, 0 undone, -1 never; *at its output sample
int mirror_audio_applied(std::uint64_t* at);
// spu2thread: whether this VBlank's sound must reach the host this VBlank (the SPU2 mixer's thread is then waited
// for; else the host gets the frames up to the previous VBlank, mixed while the game went on): native_play's, asked
// at the platform's VBlank hook (FAST LOADING's quiet test reads this VBlank's frames on a paced loading screen)
void set_output_current_hook(bool (*current)());
// audiocut (the behaviour golden's audio item): the frames the SPU2 mixer has rendered up to the last VBlank's output
// (game thread) -- the same in every mixing mode (inline, its own thread, a push), where the frames delivered so far
// are not (the thread's are a VBlank later); the audio item cuts the recorded PCM at it
std::uint64_t rendered_frames();
// soundc (the exit drain): at the end of a run, before the sink closes: the frames a mixing thread still holds of the
// last VBlank (its one-VBlank lag) go to the sink, so a run records every frame up to its last VBlank, as the mixer on
// one thread does; and the thread's own pushes are waited for
void drain_sound_at_exit();
// audioq: PC SETTINGS > AUDIO > SOUND OUTPUT: true Original (the SPU2's clamped output), false Clean (the mixer's
// limiter; src/audio/spu2_mixer_impl.h); applied from the next sample (any thread). B3_AUDIO_HARD_CLIP=1 forces Original
void set_sound_output_original(bool original);
// soundc C6a: the same as a mode -- 0 Clean, 1 Original, 2 Enhanced (each voice interpolated by a windowed sinc:
// spu2_split.h set_enhanced; with the mixer on the game thread, B3_SPU2_SPLIT=0, Clean). B3_SOUND_ENHANCED=1 forces 2.
void set_sound_output(int mode);
// boot2 diagnostics: B3NATIVE_RWA_LOG=<file> -- RW Audio's commands and replies in order, `S|U <poll> <op>` (the poll
// as native_boot's poll point counts it: log_poll)
inline std::uint64_t log_poll = 0;
// boot2: the kernel's threads (platform_threads.cpp): interrupt context marks and the preemption point
void isr_enter();
void isr_exit();
int isr_depth();   // boot2: >0 inside a platform-delivered handler (interrupt or alarm)
// vu0: guest instructions retired but not yet charged to the cost counter (the native fallback's running mini); the
// DMAC model's clock is virtual_cycles() + this. Default: none.
std::function<std::uint64_t()>& guest_pending_cycles();
bool dmac_handler_exists(unsigned channel);   // vu0: the kernel's DMAC handler list has one for the channel
// boot2: the kernel's alarms (platform_time.cpp, docs/specs/ee-kernel.md §6.4)
void set_alarm(const b3host::CallArgs&, b3host::CallResult&);
void release_alarm(const b3host::CallArgs&, b3host::CallResult&);
void maybe_preempt();
void time_stats_preempt();   // logsched (dev, B3_TIME_STATS): a preemption switch noted by where it happened
std::int32_t current_thread_id();
// fibersd (platform_threads.cpp): whether the guest threads are fibers (B3_FIBERS); tests set it while only the main
// thread is alive
bool fibers_on();
void set_fibers_for_test(bool on);
bool kernel_signal_sema(std::int32_t id);   // SignalSema for platform code (IOP completions)
void terminate_thread(const b3host::CallArgs&, b3host::CallResult&);
void delete_thread(const b3host::CallArgs&, b3host::CallResult&);
void exit_thread(const b3host::CallArgs&, b3host::CallResult&);
void refer_thread_status(const b3host::CallArgs&, b3host::CallResult&);
bool dmac_interrupt(unsigned channel);
void remove_intc_handler(const b3host::CallArgs&, b3host::CallResult&);
void add_dmac_handler(const b3host::CallArgs&, b3host::CallResult&);
void remove_dmac_handler(const b3host::CallArgs&, b3host::CallResult&);
void enable_dmac(const b3host::CallArgs&, b3host::CallResult&);
void disable_dmac(const b3host::CallArgs&, b3host::CallResult&);
void set_gs_crt(const b3host::CallArgs&, b3host::CallResult&);
void gs_put_imr(const b3host::CallArgs&, b3host::CallResult&);
void sync_dcache(const b3host::CallArgs&, b3host::CallResult&);
void create_sema(const b3host::CallArgs&, b3host::CallResult&);
void vib_set_act_param(const b3host::CallArgs&, b3host::CallResult&);
void lg_kbd_get_led_state(const b3host::CallArgs&, b3host::CallResult&);
void race_car_physics_attribs_release(const b3host::CallArgs&, b3host::CallResult&);
void create_thread(const b3host::CallArgs&, b3host::CallResult&);
void start_thread(const b3host::CallArgs&, b3host::CallResult&);
void floatdisf_(const b3host::CallArgs&, b3host::CallResult&);
void fptoui_(const b3host::CallArgs&, b3host::CallResult&);
// the frame scheduler's first piece (platform_iop.cpp, boot1)
std::uint64_t vblank_count();
void dintr(const b3host::CallArgs&, b3host::CallResult&);
void eintr(const b3host::CallArgs&, b3host::CallResult&);
void wakeup_thread(const b3host::CallArgs&, b3host::CallResult&);
void sleep_thread(const b3host::CallArgs&, b3host::CallResult&);
// platform_malloc.cpp (boot1): newlib's allocator on the guest heap
b3host::gaddr heap_end();
void malloc_(const b3host::CallArgs&, b3host::CallResult&);
void free_(const b3host::CallArgs&, b3host::CallResult&);
void realloc_(const b3host::CallArgs&, b3host::CallResult&);
void calloc_(const b3host::CallArgs&, b3host::CallResult&);
void memalign_(const b3host::CallArgs&, b3host::CallResult&);
void malloc_r_(const b3host::CallArgs&, b3host::CallResult&);
b3host::gaddr platform_malloc_r(std::uint32_t bytes);   // boot2: newlib's _malloc_r on the guest's reent
void free_r_(const b3host::CallArgs&, b3host::CallResult&);
void realloc_r_(const b3host::CallArgs&, b3host::CallResult&);
void calloc_r_(const b3host::CallArgs&, b3host::CallResult&);
void memalign_r_(const b3host::CallArgs&, b3host::CallResult&);
void malloc_trim_r_(const b3host::CallArgs&, b3host::CallResult&);
void malloc_extend_top_(const b3host::CallArgs&, b3host::CallResult&);
void sbrk_(const b3host::CallArgs&, b3host::CallResult&);
void sbrk_r_(const b3host::CallArgs&, b3host::CallResult&);
void malloc_lock_(const b3host::CallArgs&, b3host::CallResult&);
void malloc_unlock_(const b3host::CallArgs&, b3host::CallResult&);
void end_of_heap(const b3host::CallArgs&, b3host::CallResult&);
void errno_(const b3host::CallArgs&, b3host::CallResult&);
// platform_sif.cpp: the SIF command channel (RW Audio's, and the completions the platform delivers), the IOP heap, the module
// loader's answers; the RPC entry points are fatal (no IOP RPC server: S4)
void sif_bind_rpc(const b3host::CallArgs&, b3host::CallResult&);
void sif_call_rpc(const b3host::CallArgs&, b3host::CallResult&);
void sif_check_stat_rpc(const b3host::CallArgs&, b3host::CallResult&);
void sif_init_iop_heap(const b3host::CallArgs&, b3host::CallResult&);
void sif_alloc_sys_memory(const b3host::CallArgs&, b3host::CallResult&);
void sif_free_sys_memory(const b3host::CallArgs&, b3host::CallResult&);
void sif_load_module(const b3host::CallArgs&, b3host::CallResult&);
void sif_search_module_by_name(const b3host::CallArgs&, b3host::CallResult&);
void sif_stop_module(const b3host::CallArgs&, b3host::CallResult&);
void sif_unload_module(const b3host::CallArgs&, b3host::CallResult&);
void sif_add_cmd_handler(const b3host::CallArgs&, b3host::CallResult&);
void sif_remove_cmd_handler(const b3host::CallArgs&, b3host::CallResult&);
void sif_set_cmd_buffer(const b3host::CallArgs&, b3host::CallResult&);
void sif_init_cmd(const b3host::CallArgs&, b3host::CallResult&);
void sif_exit_cmd(const b3host::CallArgs&, b3host::CallResult&);
void sif_send_cmd(const b3host::CallArgs&, b3host::CallResult&);
void sif_dma_stat(const b3host::CallArgs&, b3host::CallResult&);
void wait_sema(const b3host::CallArgs&, b3host::CallResult&);
void poll_sema(const b3host::CallArgs&, b3host::CallResult&);
void signal_sema(const b3host::CallArgs&, b3host::CallResult&);
void delete_sema(const b3host::CallArgs&, b3host::CallResult&);
// moviefeed (2026-12-19): the decode worker's strips a movie picture at guest address `addr` (`n` bytes) was written
// from -- shared, never changed -- and that write's serial; false if the picture there is not such a write (the game
// thread's decoder wrote it, or another size). gameview's feed refers to them instead of reading the picture back.
bool movie_picture(b3host::gaddr addr, std::uint32_t n, std::shared_ptr<const std::vector<std::uint8_t>>* strips,
                   std::uint64_t* serial);
// movie3: the movies' libraries natively (src/native/platform_movie.cpp)
void movie_vibuf_create(const b3host::CallArgs&, b3host::CallResult&);
void movie_vibuf_reset(const b3host::CallArgs&, b3host::CallResult&);
void movie_vibuf_begin_put(const b3host::CallArgs&, b3host::CallResult&);
void movie_vibuf_end_put(const b3host::CallArgs&, b3host::CallResult&);
void movie_vibuf_count(const b3host::CallArgs&, b3host::CallResult&);
void movie_vibuf_add_dma(const b3host::CallArgs&, b3host::CallResult&);
void movie_vibuf_nop(const b3host::CallArgs&, b3host::CallResult&);
void movie_vibuf_delete(const b3host::CallArgs&, b3host::CallResult&);
void movie_mpeg_init(const b3host::CallArgs&, b3host::CallResult&);
void movie_mpeg_create(const b3host::CallArgs&, b3host::CallResult&);
void movie_mpeg_delete(const b3host::CallArgs&, b3host::CallResult&);
void movie_mpeg_reset(const b3host::CallArgs&, b3host::CallResult&);
void movie_mpeg_clear_ref(const b3host::CallArgs&, b3host::CallResult&);
void movie_mpeg_add_callback(const b3host::CallArgs&, b3host::CallResult&);
void movie_mpeg_is_end(const b3host::CallArgs&, b3host::CallResult&);
void movie_mpeg_get_picture(const b3host::CallArgs&, b3host::CallResult&);
// sif-lane: the console's devices at the libraries' entry points (src/native/platform_devices.cpp)
void dev_cd_init(const b3host::CallArgs&, b3host::CallResult&);
void dev_cd_mmode(const b3host::CallArgs&, b3host::CallResult&);
void dev_cd_disk_ready(const b3host::CallArgs&, b3host::CallResult&);
void dev_cd_read_clock(const b3host::CallArgs&, b3host::CallResult&);
void dev_cd_poff_callback(const b3host::CallArgs&, b3host::CallResult&);
void dev_fs_reset(const b3host::CallArgs&, b3host::CallResult&);
void dev_open(const b3host::CallArgs&, b3host::CallResult&);
void dev_read(const b3host::CallArgs&, b3host::CallResult&);
void dev_close(const b3host::CallArgs&, b3host::CallResult&);
void dev_devctl(const b3host::CallArgs&, b3host::CallResult&);
void dev_lg_init(const b3host::CallArgs&, b3host::CallResult&);
void dev_lg_enumerate(const b3host::CallArgs&, b3host::CallResult&);
// sif-lane: libdbc, the pads' and memory cards' device library (src/native/platform_dbc.cpp)
void dbc_row_init(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_get_mod_version(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_end(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_set_work_addr(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_create_socket(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_delete_socket(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_get_dep_number(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_get_connection(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_init_socket(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_reset_socket(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_get_device_status(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_search_port_specific(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_sr_data(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_send_data(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_send_data2(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_send_data3(const b3host::CallArgs&, b3host::CallResult&);
void dbc_row_receive_data(const b3host::CallArgs&, b3host::CallResult&);
// online 0a: EA DirtySock's RPC layer to its IRX, answered as a PS2 with no network (src/native/platform_dirtysock.cpp)
void dirtysock_bind(const b3host::CallArgs&, b3host::CallResult&);
void dirtysock_call(const b3host::CallArgs&, b3host::CallResult&);
void dirtysock_start(const b3host::CallArgs&, b3host::CallResult&);
void dirtysock_stop(const b3host::CallArgs&, b3host::CallResult&);
void dirtysock_sync(const b3host::CallArgs&, b3host::CallResult&);
void dirtysock_done(const b3host::CallArgs&, b3host::CallResult&);
void dirtysock_elapsed(const b3host::CallArgs&, b3host::CallResult&);
void dirtysock_debug_printf(const b3host::CallArgs&, b3host::CallResult&);
// online 0b: the network adaptor and its configuration, `native_play --online` (src/native/platform_netcfg.cpp)
bool online_enabled();
// online 1: `native_play --online-host` (B3NATIVE_ONLINE_HOST=1, which implies --online): the embedded lobby answers the
// DirtySock sessions (src/native/online_lobby.cpp) instead of the refused connect
bool online_host_enabled();
// online on demand (platform_netcfg.cpp): the main menu's ONLINE turns it on (for the run); in / out of the ONLINE section
void online_turn_on();
void online_set_in_section(bool in);
bool online_in_section();
void online_leave();               // (platform_dirtysock.cpp) back on the main menu: out of the section, sockets closed
void online_mapping_stop_bounded(int max_ms);   // (platform_dirtysock.cpp) the router's ports asked off, max_ms at most (an exit without atexit)
void online_game_socket_close();   // (platform_netcfg.cpp)
void online_game_socket_new_address();   // netstep7 (platform_netcfg.cpp): the game socket bound again, its port, on bind_ip()
// netstep7 (platform_dirtysock.cpp; the hotspot report): B3NATIVE_ONLINE_BIND kept to this computer's network address while
// online (`now`: at once, as ONLINE is picked; else every 2 s, once ONLINE was picked); when it changes (home Wi-Fi to a
// phone's hotspot) the link and the game socket are bound again there. A bind given at start (--online-bind, the checks) is
// never changed, and a copy started online from the command line keeps its own
void online_network_check(bool now);
void online_waiting_room();
// online: the short code (platform_dirtysock.cpp; dht.h): this player's; a host looked for by its code (false: not a
// short code, or no link); its state: 1 found (its endpoint, key fingerprint in hex, Name#TAG), 0 looking, -1 not found
std::string online_short_code();
void online_say_long_code();   // the waiting room's Options > LONG CODE
void online_say_in_room(const std::string& text);
// online redesign (the ROOM's chat in place): the waiting room's chat lines as they came (name, text; the last 30), cleared
struct OnlineChatLine { std::string name, text; };
std::vector<OnlineChatLine> online_room_chat();
void online_room_chat_send(const std::string& text);   // a line to the game's players, as the game's own chat sends it
void online_room_chat_clear();
void online_set_friends_only(bool on);   // CREATE GAME's WHO CAN JOIN: Friends only
// FRIENDS (platform_dirtysock.cpp; friends.h): a player by key, with the name and number last seen, and their state (0
// unknown, 1 offline, 2 online, 3 in a game (racing), 4 in a game (hosting: FRIENDS' Join): presence)
struct OnlinePlayer {
    std::array<std::uint8_t, 32> pub{};
    std::string name;
    std::uint16_t number = 0;
    int state = 0;
    bool shared = true;   // (item 8a: false: a friend whose presence id this player does not have yet -- FRIENDS says so)
};
std::vector<OnlinePlayer> online_friends();
std::vector<OnlinePlayer> online_recent_players();   // (not friends already)
bool online_add_friend(const OnlinePlayer& p);
bool online_remove_friend(const std::array<std::uint8_t, 32>& pub);
std::string online_invite(const std::array<std::uint8_t, 32>& pub);   // what the player is told
bool online_probe_code(const std::string& code_text);   // a long code's player looked for (online_find_status)
void online_refresh_friends();                          // FRIENDS opened: the friends looked up again (each once a minute)
void online_set_my_state(std::uint8_t s);               // this copy: 0 in the lobby, 1 hosting, 2 racing (its friends see it)
bool online_host_gone();
// the link still holds the game's host: this copy joined and its host has not gone by the link's own rule (a goodbye, a
// kick, 10 s of silence: online_host_gone), or this copy hosts a game with its link open -- the network's host migration
// (func_0026FAA0's port row) waits on that, not on the game's 1.2 s without a host announce
bool online_link_holds_host();
// the game's own clock for the sealed datagrams (ms), and how long ago the player at this game address (a virtual
// address: its link index) last sent one that opened -- if that was at `not_before` or after; -1 otherwise (none, or
// only older ones). The host migration's port row holds a new host it hears (after the link's host is gone)
std::uint64_t online_game_clock_ms();
std::int64_t online_game_peer_heard_ms(std::uint32_t game_addr, std::uint64_t not_before);
bool online_host_reachable();   // a joiner: its host's copy still heard (the link open, not gone, no "game over" from it)
void online_forget_host_name();   // (a join to a new host starts: the last host's name not used for its words)
bool online_link_failed();       // a host's link opened on no port at all (said on the ONLINE page)
void online_drop_invites();      // out of ONLINE: the waiting invites dropped (a rejoin keeps them)
unsigned online_list_answers();   // game list answers handed to the game so far (a join's list really came)
bool online_host_done();        // a joiner: its host said this game is over, no new one
bool online_host_said_bye();    // [menus hook] a joiner: its host left by its goodbye (not silence alone)
bool online_join_other_host();   // (a pinned code's address answered by another key)
void online_clear_host_done();  // (a new game joined)
void online_set_no_new_game(bool on);   // the host: "no new game" (after a race, to its hub: its players told) / a new game made
void online_vblank();
// the waiting room's players: one by the name the room shows (its key from the players met; state 1: already a friend),
// and the host's KICK (the player put out, its hellos not taken again in this game)
bool online_room_player(const std::string& shown, OnlinePlayer* out);
int online_seat_of_shown(const std::string& shown);   // [menus hook] that room name's link seat (the game's network player's address); -1 none
bool online_player_left(const std::string& shown);   // [menus hook] that room name's player gone from the link (RESULTS: left the race)
bool online_kick(const std::array<std::uint8_t, 32>& pub);   // once a VBlank: the link, the DHT and the lobby served when RpcDone was not called (a race, a load)
void online_set_mods(std::uint64_t hash, const std::string& names);   // this copy's online mod set (b3mod online_mod_set)
void online_note_tuning_edit();                                         // a live tuning edit: a set of its own from now
std::string online_mod_names();      // this copy's own ("" none)
std::string online_mods_refused();   // a joiner refused by its host for another mod set: the host's mod names ("" not)
bool online_game_port_failed();   // (a joiner's game socket bound nowhere -- its port taken and no other: the join refused, its words)
std::string online_version_refused();   // (§7.2: a joiner whose host runs another version: "newer|1.7" / "older|1.5"; "" none)
// twoplayer: what the language settings decide (both copies must match): the game's text, the voices (narration, DJ,
// training pictures), the disc -- each said apart when they differ
void online_set_text_identity(const std::string& language, const std::string& voices, const std::string& disc,
                              const std::string& setting, int voices_setting);   // (and the settings: LANGUAGE, VOICES)
// twoplayer: what this install's text would be (text_parts' hash; 0: cannot) with another LANGUAGE / VOICES
// (tools/native/language_plan.h): a joiner refused for another language takes the host's when it gives the same
void online_set_language_planner(std::function<std::uint64_t(const std::string& setting, int voices)> plan);
void online_set_release(const std::string& release);   // this copy's release ("1.6.0+abc": the part before "+"), said to another version
// public games (2026-12-12; public_games.h): a search (quick: QUICK MATCH, stopping early with an open game;
// sources: PublicGame::kFromDht / kFromLan / kFromFriend bits), its status (0 running, 1 done, -1 none), the games that
// answered, the best to join (QUICK MATCH's pick: an index, -1 none), the search dropped
struct OnlinePublicGame {
    std::string endpoint, fingerprint_hex, name;
    std::array<std::uint8_t, 32> pub{};
    std::uint16_t number = 0;
    int players = 0, max = 0;
    std::uint64_t ping_ms = 0;
    bool joinable = false;
    char why = 0;   // (stage 2: not joinable because -- 'F' full, 'R' Friends only, 'M' other mods, 'S' started, 'V' another version)
    std::uint8_t source = 0;
    std::vector<std::int32_t> params;   // (online redesign: the game's own PARAMS -- [0] / [5] its track's id, [2] its mode)
};
bool online_public_start(bool quick, unsigned sources = 7);
int online_public_status();
bool online_public_unanswered();   // (stage 2: the last search's walk asked and no node answered: the internet unreachable)
std::vector<OnlinePublicGame> online_public_games();
// FIND GAMES: rows that answered as ones that can't be joined, asked again in the search just started (the LAN's ask
// again, every 3 s while the screen is open): their endpoints its candidates, with their sources and keys -- 4 at most
void online_public_reask(const std::vector<OnlinePublicGame>& rows);
// QUICK MATCH's last look, after its "make one?" Yes: its search again (the list asked again, waiting out its 2 s
// limit if it must); the caller ends it on its own clock: online_public_games / online_public_best, then online_public_stop
bool online_public_last_look();
int online_public_best();
int online_public_list();   // FIND GAMES: the open games put in the lobby's list (their count)
bool online_take_listed_join(std::string* endpoint, std::string* fingerprint_hex);   // a listed game chosen: its host
void online_public_stop();
bool online_invites();               // QUICK OPTIONS' INVITES: On, or Off (do-not-disturb: friends' invites dropped)
// a quick exit's last step (std::_Exit skips destructors): the router's ports asked off, waiting `ms` at most
void online_release_router(int ms);
bool online_show_online();           // item 8a: QUICK OPTIONS' SHOW ME ONLINE (friends see this player in ONLINE), On by default
void online_set_show_online(bool on);
void online_set_invites(bool on);   // a joiner whose host quit (its link lost, no answer since): its game and lobby are gone
std::string online_friend_endpoint(const std::array<std::uint8_t, 32>& pub);   // a friend hosting: its link's endpoint ("" not)
void online_set_racing(bool racing);                    // each VBlank: a race driven now (native_play's pad context)
void online_set_race_stage(bool on);                    // each VBlank: in a race's stage (its load to its results; paused too)
bool online_racing();                                    // (§9 phase A: a race driven now)
// stage 4 (the ROOM's READY, menus): a joiner's ready to the host on the reliable channel (the host's own always set);
// the mask, a bit a player index, as the host last relayed it (reset on a join, a leave, a rematch).
// STUB for now (online, 2026-12-16): set_ready does nothing, the mask is the host's bit only -- the link message follows
// stage 6 (menus' messages): a joiner's host's display name ("" when not known); whether the host's kick reached this copy
// (*by: the host; §7: the host's 'k' before it drops the player -- the copy leaves at once, back on its own hub)
std::string online_host_name();
bool online_was_kicked(std::string* by);
void online_room_set_ready(bool ready);
std::uint32_t online_room_ready_mask();
// RESULTS: a joiner's To the room told to its host ('J'), and on the host who has pressed (bit = link index) -- display only
void online_results_set_waiting(bool on);
std::uint32_t online_results_wait_mask();
bool online_take_invite(OnlinePlayer* from, std::string* endpoint);   // an invite waiting (a friend's; at most 3)
bool online_send_invite(const std::array<std::uint8_t, 32>& pub);    // to a friend seen online
// twoplayer (tools/native/two_player.h): TWO-PLAYER MODES' pairing over the hub's link. The host waits (on) with its
// START AT for both boots; a joiner asks the host found by its short code. Status: 0 waiting, 1 go (*out: the restart's
// arguments), -1 failed (*why: "refused", "differs" (another version), "language", "said-no", "busy", "cancelled",
// "clock", "noanswer"; the host waits on). src/native/two_player_pair.h has the protocol.
struct TwoPlayerGo {
    bool host = false;
    std::string peer_ep, peer_key_hex, pin_hex, code;
    int boot_to = 0;
    std::uint16_t port = 0;   // this copy's link port (the restarted link binds it: the routers' mappings kept)
    bool adopt = false;       // a joiner that takes the host's LANGUAGE / VOICES for the session (its install gives the same)
    std::string adopt_setting;
    int adopt_voices = 1;
};
void online_two_player_host(bool on, int boot_to);
bool online_two_player_join(const std::string& endpoint, const std::string& fingerprint_hex, const std::string& code);   // (all twelve symbols)
int online_two_player_status(TwoPlayerGo* out, std::string* why);
std::string online_two_player_code();   // the host: this wait's code, "XXXX-XXXX-YYYY" (its short code and four new symbols)
// the host: a player's request waits for this player's Yes / No -- the player as shown ("Ann#0427"), whether a friend,
// the question's id (decide: an answer to another question than the one up now decides nothing)
bool online_two_player_asking(std::string* shown, bool* is_friend, unsigned* id);
void online_two_player_decide(unsigned id, bool yes);
// the pairing's phase: 0 none, 1 waiting, 2 asking, 3 answered, 4 go, 5 failed (the host's screen follows it)
int online_two_player_phase();
bool online_two_player_told_to_wait();   // a joiner: its host is asking its player
bool online_two_player_adopted(std::string* setting);   // a joiner: joining with the host's LANGUAGE (its code; "" the disc's own)
bool online_found_player(OnlinePlayer* out);            // the player found (its key, name, number)
// RECORDS: per opponent of this player's online races: races together, ahead (this player first), behind
struct OnlineHeadToHead { std::string name; unsigned races = 0, ahead = 0, behind = 0; };
std::vector<OnlineHeadToHead> online_head_to_head();
// onlrecords: RECORDS' view of the race being driven (platform_dirtysock.cpp): note_race once a driven VBlank (online_ui's
// note_race: the race logic's type, the players and their teams latched, for the report when the stage has moved on);
// race_over where online_ui's own race latch ends (kept for the report, a new latch at the next race); Team Crush's
// logic and state once a VBlank while it runs, and once with logic 0 as it is left (its game recorded at each score
// page, one record a game)
struct OnlineRaceCar { std::string name; int team = -1; };   // (another player's car in the race: its name, its +0x1160)
void online_records_note_race(const std::vector<OnlineRaceCar>& others);
void online_records_race_over();
void online_records_launch(int rr_decided);   // (the ROOM: a race to come -- a new latch, whichever way the last race ended)
// Road Rage's outcome as the game decided it, once a VBlank (online_rr_results.h decided(): 0 not decided, 1 BLUE, 2 RED):
// a Road Rage line written before it was decided updated in place, once
void online_records_frame(int rr_decided);
void online_records_team_crush_frame(std::uint32_t logic, std::uint32_t state);   // (logic 0: the rounds left)
// the waiting room's ping: each player linked with this copy (the host: its joiners; a joiner: its host), its name and
// round trip in ms (0: not measured yet)
std::vector<std::pair<std::string, unsigned>> online_pings();
unsigned online_players_worst_rtt(bool* known);   // (the race start's margin: the game's linked players' worst recent round trip)   // (each linked player's worst of its last 8 samples)
void online_start_watch();
std::uint32_t online_loaded_mask(int* players);
// the pre-race screen's data: the host's list of the race's players ('L' n, then id(4) loaded(1) each): sent to the
// joiners on the link's reliable channel when it changes (the number told); a joiner keeps the last one (empty: none)
int online_send_ready_list(const std::string& l);
// menus (§8 stage 5, the pre-race band): the race's players as this copy sees them while the race loads -- each name (the
// network player's), loaded or not (the host's own flags; a joiner: the host's 'L' list), this copy's own; the host's
// wait time-out still to run (-1 not known) and the start, once set (-1 not yet). false: no race's players. Display only.
struct OnlinePrerace {
    struct P { std::string name; bool loaded = false, me = false; };
    std::vector<P> players;
    float timeout_left_s = -1, start_in_s = -1;
};
bool online_prerace(OnlinePrerace* out);
// menus (§8 stage 6, RESULTS): the race's standings as this copy sees them after it finished -- each car's place, finished
// and its time (the finishers list's for a remote finisher), else its lap and the distance into it (metres); this copy's
// own first (its name the caller's). false: no race. Display only (rollback-ready: nothing of a race reads it)
struct OnlineStandings {
    struct P { std::string name; int place = 0; bool finished = false, me = false, left = false, host = false; float time_s = 0; int lap = 0; float into_m = 0; std::uint32_t car = 0; };   // (into_m < 0: not known yet -- no lap length)
    std::vector<P> players;
    int laps = 0;   // the race's laps (0: not known yet -- no one finished)
    bool guessed = false;   // (the finishers list names a car otherwise than the grid: logged -- never expected)
};
bool online_standings(OnlineStandings* out);
bool online_start_reached();   // (menus: the race's start reached -- direct reads, every VBlank)
std::string online_ready_list();
std::string online_ready_text(const std::string& l);   // the pre-race screen: each network player's race-ready flag here (bit = index)   // the race start's time: when it came (a joiner: how early, from the host's message), once a VBlank
// onlinelag: the online service's wall time (the link, the DHT, public games, the lobby's frames) since the last call, ns
std::uint64_t online_service_ns_take();
// a find that ended without the host: any endpoint under its key probed (it was seen, but did not answer)
bool online_find_probed();
bool online_find_dht_silent();   // netstep7: the last find ended with no DHT node answering (online_ui: "the DHT did not answer")
// onlinelag: RpcElapsed calls since the last call
std::uint64_t online_elapsed_calls_take();
// remotecar (step 4): the game's datagrams since the last call, received (out false) or sent: count and bytes
void online_udp_take(bool out, std::uint64_t* count, std::uint64_t* bytes);
// onlinelag: the link's round trips for the log: "Name smoothed/lowest" ms per peer
std::string online_ping_text();
// clocksync (netcode plan step 9): the race frame each copy counts (CB3NetworkManager::muFrameCount 0x004E2A14 less the
// race's base 0x01E654A0, which func_00392040 takes from the counter when that copy's race is set up) lined up with the
// host's. The host, as its race is set up: a 'C' to each joiner's link. A joiner, on it: the base the host's moment means
// here (race_clock.h: its counter then less the host's race frame in the message and the one-way delay, the link's lowest
// round trip to the host / 2 in frames; of a race's 3 messages the least delayed). The host: online_send_race_base(race,
// its race frame now), 3 times. A joiner: online_race_base gives the best so far (its race id, its version: a better one
// changes it); OnlineRace applies it after this copy's own setup, before the race's GO only
void online_send_race_base(std::uint8_t race, std::uint16_t t_host);
bool online_race_base(std::uint8_t* race, std::uint16_t* base, std::uint64_t* version, int* delay_frames, std::uint64_t* rtt_ms,
                      std::uint64_t* heard_vblank);
// pairs proven by the relay (through the host) since the last call: their player indexes (said in the room)
std::vector<unsigned> online_take_relayed();
int online_hosted_players();   // this copy's hosted game's players (0: it hosts none)
bool online_friends_only();
// CREATE GAME's PLAYERS (online redesign): the game's seats, 2 to 6 (the host's frames' MAXSIZE); 6 the game's own
void online_set_max_players(int n);
int online_max_players();   // a line of this player's own in the waiting room's chat
void online_set_game_seats(int n);   // twoplayer: the hosted game's seats now (the room's: GAME SETTINGS), never below its players
// TAKEDOWNS (online RACE): the host's choice for the games it makes (CREATE GAME, GAME SETTINGS; QUICK MATCH and an
// invite's game: Original), sent in the game's record (online_lobby.h kPortEasierTakedowns); the room's rule as this
// copy's game last heard it; the rule its race was launched with (false out of ONLINE)
void online_set_takedowns(bool easier);
// An invite across versions (online_auth.h kInviteShapeSince): the friend invited by a copy of another version is told so,
// and the inviter is answered with the friend's version instead of a silence. kind: 1 this player was invited by `name`
// from another version, 2 `name` (invited by this player) runs another version; newer: the other copy's is the newer;
// release: the other copy's, when it said it ("" not)
struct OnlineVersionNote { int kind = 0; std::string name; bool newer = false; std::string release; };
bool online_take_version_note(OnlineVersionNote* out);
bool online_room_takedowns();
bool online_race_takedowns();
int online_joined_max_players();   // a joiner: the seats of the game it is in, as its host chose them (0: not known)
void online_friends_watched();   // FRIENDS or the ROOM's invite list is open (each frame): its offline friends looked up again, one at a time
// the player's "Name#0427"; a new random number (kept); the one line to show after a clash gave a new number ("" none)
std::string online_display_name();
std::uint16_t online_change_number();
// MY PROFILE (2026-12-12): STREAMER MODE (the short code never drawn on screen; kept in the key file), Get a new
// code (a new salt: the old code finds nobody; the new code's text, "" without a key), the long code (for the clipboard)
bool online_streamer();
int online_max_ping();              // longdist: FIND GAMES' MAX PING (0 any; 100 / 150 / 200 ms), kept in the key file
void online_set_max_ping(int ms);
void online_set_streamer(bool on);
std::string online_new_code();
std::string online_long_code();
std::string online_take_notice();
bool online_find_host(const std::string& code_text);
int online_find_status(std::string* endpoint, std::string* fingerprint_hex, std::string* name);
void online_lobby_chat_message(const b3host::CallArgs&, b3host::CallResult&);   // online (platform_dirtysock.cpp)        // (platform_dirtysock.cpp) the waiting room shown: the host's invite code in its chat
std::int32_t netcfg_search_module(const std::string& name);
bool netcfg_module_known(std::int32_t id);
bool netcfg_bind_rpc(b3host::gaddr client, std::uint32_t sid);
bool netcfg_call_rpc(const b3host::CallArgs& a);
bool netcfg_bound(b3host::gaddr client);
// online 0b: a SIF DMA to ezNetCtl's IOP buffer (the network configuration's properties), taken when online is on
// (sif_set_dma, platform_distortion.cpp, asks before it refuses a transfer)
bool netcfg_sif_dma(std::uint32_t iop_addr);
// online M1b: the game socket's datagram filter (the sender's player index, -1: dropped) and the crash-replay arrival
// callbacks with the packet's offset and lengths checked (platform_netcfg.cpp)
int game_datagram_from(std::uint32_t ip, std::uint16_t port, std::size_t size, std::uint32_t buflen);
void online_replay_header_arrived(const b3host::CallArgs&, b3host::CallResult&);
// hardening (online): the game's own messages from another player checked (platform_netcfg.cpp, game_msg_guard.h)
void online_net_receive_from(const b3host::CallArgs&, b3host::CallResult&);
void online_net_ack(const b3host::CallArgs&, b3host::CallResult&);
void online_net_player_receive(const b3host::CallArgs&, b3host::CallResult&);
void online_nat_arrived_a(const b3host::CallArgs&, b3host::CallResult&);
void online_nat_arrived_b(const b3host::CallArgs&, b3host::CallResult&);
void online_nat_state(const b3host::CallArgs&, b3host::CallResult&);
void online_nat_delivered_a(const b3host::CallArgs&, b3host::CallResult&);
void online_nat_delivered_b(const b3host::CallArgs&, b3host::CallResult&);
void online_register_player_types(const b3host::CallArgs&, b3host::CallResult&);
void online_nat_progress(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_LeaveGameImmediately(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_PrepareRanking(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_KickPlayer(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_UpdateGameParams(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_UpdatePlayerParams(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_JoinLobby(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_BroadcastArbitaryMessage(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_LaunchComplete(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_BroadcastLaunch(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_JoinGame(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_CreateGame(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_DisconnectFromServer(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_ConnectToServer(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_LogInToServer(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_DeletePersona(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_CreatePersona(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_SelectPersona(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_PersonaLoggedInCallback(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_RegisterAccount(const b3host::CallArgs&, b3host::CallResult&);
void online_lobby_CheckGameAttribsHaveArrived(const b3host::CallArgs&, b3host::CallResult&);
void online_net_thread(const b3host::CallArgs&, b3host::CallResult&);
void online_replay_body_arrived(const b3host::CallArgs&, b3host::CallResult&);
// online M4: Party Crash's StartReplay returns CB3OnlineStageLogic::StartReplay's v0, as retail's tail jump (platform_netcfg.cpp)
void online_turn_based_start_replay(const b3host::CallArgs&, b3host::CallResult&);
void online_wait_init_countdown_host(const b3host::CallArgs&, b3host::CallResult&);   // the race start's margin (quick win)
float online_start_margin_s(unsigned* worst_ms);
void online_account_page_check(const b3host::CallArgs&, b3host::CallResult&);   // online M7 (platform_dirtysock.cpp)
std::string online_game_registration(std::uint32_t lan_ip = 0, std::uint16_t lan_port = 0, const online::Addr& v6 = online::Addr());   // (IPv6 step d: and its IPv6 candidate)
// IPv6 step f2: the game socket's IPv6 side bound again -- platform_netcfg.cpp hands its function over when the socket
// opens (platform_dirtysock.cpp calls it when the temporary address rotates; nothing in builds without the game socket)
void online_set_game_v6_rebinder(void (*rebind)(const online::Addr& bind));
void online_set_own_game_v6(const online::Addr& v6);   // IPv6 step d, the host: its game socket's IPv6 candidate for the table   // (netstep7: the socket's own address)   // online (platform_dirtysock.cpp): the game socket's registration with the host
void online_for_all_personas(const b3host::CallArgs&, b3host::CallResult&);     // online M7 (platform_dirtysock.cpp)
void netcfg_netcnfif_init(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_netcnfif_term(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_create_mc2_thread(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_delete_mc2_thread(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_sif_minit_rpc(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_libnet_initialize(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_libnet_terminate(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_libnet_register(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_libnet_unregister(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_libnet_wait_get_address(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_inet_get_interface_list(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_inet_interface_control(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_inet_address2string(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_inet_addr(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_inet_aton(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_terminate(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_swap32(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_swap16(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_socket(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_bind(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_shutdown(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_dnas_init(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_dnas_shutdown(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_dnas_exports(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_dnas_poll(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_dnas_result(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_lgaud_init(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_lgaud_enum_hint(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_lgaud_enumerate(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_lgaud_close(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_gt_malloc(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_gt_free(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_sscanf(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_lobby_conn_callback(const b3host::CallArgs&, b3host::CallResult&);
void sfio_clear_last_operation(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_http_poll(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_lobby_copy_text(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_lobby_leave_game(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_open_lobby_prepare(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_lobby_cb_sele(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_lobby_cb_number(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_lobby_cb_join(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_errno_loc(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_recvfrom(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_sendto(const b3host::CallArgs&, b3host::CallResult&);
void netcfg_insock_set_timeout(const b3host::CallArgs&, b3host::CallResult&);
// S4 of the SIF lane: the game's file system on the disc (src/native/platform_gtfs.cpp)
// audit34: the drive's host work so far -- opens and reads, their wall time (the load-time comparison: native_play's
// loading screens)
struct GtfsStats {
    std::uint64_t opens = 0, reads = 0, bytes = 0, open_ns = 0, read_ns = 0;
    // the files read whole on a worker (preload.h), the game's reads copied from them, and those that waited for it
    std::uint64_t preloaded = 0, preload_bytes = 0, copies = 0, waits = 0, wait_ns = 0;
};
GtfsStats gtfs_stats();
void gtfs_init(const b3host::CallArgs&, b3host::CallResult&);
void gtfs_open(const b3host::CallArgs&, b3host::CallResult&);
void gtfs_close(const b3host::CallArgs&, b3host::CallResult&);
void gtfs_read(const b3host::CallArgs&, b3host::CallResult&);
void gtfs_set_position(const b3host::CallArgs&, b3host::CallResult&);
void gtfs_abort(const b3host::CallArgs&, b3host::CallResult&);
// S4: the sound distortion's IOP side (src/native/platform_distortion.cpp)
void dist_construct(const b3host::CallArgs&, b3host::CallResult&);
void dist_start(const b3host::CallArgs&, b3host::CallResult&);
void dist_stop(const b3host::CallArgs&, b3host::CallResult&);
void dist_update(const b3host::CallArgs&, b3host::CallResult&);
// engpan: the IOP -> EE half -- SIF command 6's handler (func_002FC530), its mono mix _FinalMix (func_002FC820), the DSP
// block's distortion CB3SoundDSPDataBlock::ProcessB2Distortion (all three hand-written asm in retail), and libsif's
// sceSifSetDma / isceSifSetDma (the handler's DMA back into B3ROUTE's Fuzzy buffer)
void dist_cmd6_handler(const b3host::CallArgs&, b3host::CallResult&);
void dist_final_mix(const b3host::CallArgs&, b3host::CallResult&);
void dist_b2_distortion(const b3host::CallArgs&, b3host::CallResult&);
void sif_set_dma(const b3host::CallArgs&, b3host::CallResult&);
// engpan: B3ROUTE.IRX beside RW Audio's executor (platform_rwa.cpp, src/audio/b3route.h): the distortion's RPC command
// list (`bytes` from its count word, server 0x150276), applied at the current IOP time; an EE -> IOP SIF DMA into the
// module's image (false: not B3ROUTE's). B3_B3ROUTE=0 leaves the module out (the port before engpan: the list has no
// receiver, the engine voices play on the dry bus with their channel pans).
void b3route_rpc(const void* list, std::uint32_t bytes);
bool b3route_sif_dma(std::uint32_t iop_addr, const void* src, std::uint32_t n);
}  // namespace b3native::platform

// sif-lane: library functions whose IOP side the platform answers at the library's own entry point (no SIF RPC), ahead
// of the generated rows at the same addresses (native_table.cpp kFirst). X(name, address, entry, result register:
// TableEntry::ret). Each row charges the retail code's virtual time (platform_charge.h). S4: the game's own back ends
// of its IOP modules too -- the file system (GTFSCDVD) and the sound distortion (B3ROUTE).
#define B3NATIVE_FIRST(X) \
    X("Init__19CGtFileSystemPS2DVDFUiP13CGtFilePS2DVDP19CGtFileBufferPS2DVDPCciiiPc", 0x001D3850u, b3native::platform::gtfs_init, 'i') \
    X("Open__13CGtFilePS2DVDFP13CGTFileSystemPCcUi", 0x001D36E0u, b3native::platform::gtfs_open, 'i') \
    X("Close__13CGtFilePS2DVDFv", 0x001D3670u, b3native::platform::gtfs_close, 'n') \
    X("Read__13CGtFilePS2DVDFPvUi", 0x001D3280u, b3native::platform::gtfs_read, 'i') \
    X("SetPosition__13CGtFilePS2DVDFl15EFileMoveMethod", 0x001D30B0u, b3native::platform::gtfs_set_position, 'l') \
    X("Abort__13CGtFilePS2DVDFv", 0x001D2FA0u, b3native::platform::gtfs_abort, 'i') \
    X("Construct__18CB3SoundDistortionFP13RwaSPU2Outputi", 0x002FD0E0u, b3native::platform::dist_construct, 'n') \
    X("StartDistortion__18CB3SoundDistortionFv", 0x002FCFC0u, b3native::platform::dist_start, 'n') \
    X("StopDistortion__18CB3SoundDistortionFv", 0x002FCF00u, b3native::platform::dist_stop, 'n') \
    X("Update__18CB3SoundDistortionFv", 0x002FCA60u, b3native::platform::dist_update, 'n') \
    X("func_002FC530", 0x002FC530u, b3native::platform::dist_cmd6_handler, 'n') \
    X("func_002FC820", 0x002FC820u, b3native::platform::dist_final_mix, 'n') \
    X("ProcessB2Distortion__20CB3SoundDSPDataBlockFPsPs", 0x002FBE20u, b3native::platform::dist_b2_distortion, 'n') \
    X("sceSifSetDma", 0x0010C1E0u, b3native::platform::sif_set_dma, 'i') \
    X("isceSifSetDma", 0x0010C1F0u, b3native::platform::sif_set_dma, 'i') \
    X("sceNetcnfifCreateMc2Thread", 0x00249948u, b3native::platform::netcfg_create_mc2_thread, 'i') /* online 0b: ahead of the native libmc2 one */ \
    X("sceNetcnfifDeleteMc2Thread", 0x002499B0u, b3native::platform::netcfg_delete_mc2_thread, 'n') \
    X("ReplayBodyMessageArrivedCallback__17CB3NetworkManagerFP17CGtNetworkMessageiPv", 0x0026E380u, b3native::platform::online_replay_body_arrived, 'n') /* online M1b: a peer's offset and length checked */ \
    X("func_0026E400", 0x0026E400u, b3native::platform::online_replay_header_arrived, 'n') /* online M1b: a peer's stream length capped */ \
    X("ReceiveFrom__12CGtPS2LibNetFPPvPiPi", 0x0022EC60u, b3native::platform::online_net_receive_from, 'i') /* hardening: a message's address kept for the ack check */ \
    X("func_0022FEF0", 0x0022FEF0u, b3native::platform::online_net_ack, 'n') /* hardening: an ack only from the player it names */ \
    X("func_0022FF90", 0x0022FF90u, b3native::platform::online_net_player_receive, 'n') /* hardening: a message's length, kind and counts checked */ \
    X("func_002319D0", 0x002319D0u, b3native::platform::online_nat_arrived_a, 'n') /* hardening: no NAT entry, nothing written */ \
    X("func_00231AD0", 0x00231AD0u, b3native::platform::online_nat_arrived_b, 'n') \
    X("func_00230EE0", 0x00230EE0u, b3native::platform::online_nat_state, 'i') \
    X("func_00231920", 0x00231920u, b3native::platform::online_nat_delivered_a, 'n') \
    X("func_00231A20", 0x00231A20u, b3native::platform::online_nat_delivered_b, 'n') \
    X("func_00240E20", 0x00240E20u, b3native::platform::online_register_player_types, 'n') /* the null-pointer triage, item 10 */ \
    X("func_00235BB0", 0x00235BB0u, b3native::platform::online_nat_progress, 'i') /* the null-pointer group 6: no other player by that id */ \
    X("LeaveGameImmediately__20CGtLobbyPS2DirtySockFv", 0x00335DE0u, b3native::platform::online_lobby_LeaveGameImmediately, 'n') /* these 20: nothing with the lobby closed (+0x104 clear) */ \
    X("PrepareRanking__20CGtLobbyPS2DirtySockFPc", 0x00336EA0u, b3native::platform::online_lobby_PrepareRanking, 'i') \
    X("KickPlayer__20CGtLobbyPS2DirtySockFPCc16ELobbyKickReason", 0x00337870u, b3native::platform::online_lobby_KickPlayer, 'n') \
    X("UpdateGameParams__20CGtLobbyPS2DirtySockFP24CGtLobbyCreateGameParams", 0x00337D60u, b3native::platform::online_lobby_UpdateGameParams, 'n') \
    X("UpdatePlayerParams__20CGtLobbyPS2DirtySockFP22CGtLobbyJoinGameParams", 0x00337F90u, b3native::platform::online_lobby_UpdatePlayerParams, 'n') \
    X("JoinLobby__20CGtLobbyPS2DirtySockFiPc", 0x00338260u, b3native::platform::online_lobby_JoinLobby, 'i') \
    X("BroadcastArbitaryMessage__20CGtLobbyPS2DirtySockFPvi", 0x00338C70u, b3native::platform::online_lobby_BroadcastArbitaryMessage, 'n') \
    X("LaunchComplete__20CGtLobbyPS2DirtySockFv", 0x00338D60u, b3native::platform::online_lobby_LaunchComplete, 'n') \
    X("BroadcastLaunch__20CGtLobbyPS2DirtySockFv", 0x00338E20u, b3native::platform::online_lobby_BroadcastLaunch, 'n') \
    X("JoinGame__20CGtLobbyPS2DirtySockFP22CGtLobbyJoinGameParams", 0x00339C50u, b3native::platform::online_lobby_JoinGame, 'n') \
    X("CreateGame__20CGtLobbyPS2DirtySockFP24CGtLobbyCreateGameParams", 0x00339F50u, b3native::platform::online_lobby_CreateGame, 'n') \
    X("DisconnectFromServer__20CGtLobbyPS2DirtySockFv", 0x0033A210u, b3native::platform::online_lobby_DisconnectFromServer, 'n') \
    X("ConnectToServer__20CGtLobbyPS2DirtySockFPci", 0x0033A250u, b3native::platform::online_lobby_ConnectToServer, 'n') \
    X("LogInToServer__20CGtLobbyPS2DirtySockFPcPcPv", 0x0033A360u, b3native::platform::online_lobby_LogInToServer, 'n') \
    X("DeletePersona__20CGtLobbyPS2DirtySockFPc", 0x0033A7C0u, b3native::platform::online_lobby_DeletePersona, 'n') \
    X("CreatePersona__20CGtLobbyPS2DirtySockFPc", 0x0033A850u, b3native::platform::online_lobby_CreatePersona, 'n') \
    X("SelectPersona__20CGtLobbyPS2DirtySockFPc", 0x0033A8F0u, b3native::platform::online_lobby_SelectPersona, 'n') \
    X("PersonaLoggedInCallback__20CGtLobbyPS2DirtySockFPQ29DirtySock12LobbyApiRefTPQ29DirtySock12LobbyApiMsgTPv", 0x0033AAB0u, b3native::platform::online_lobby_PersonaLoggedInCallback, 'n') \
    X("RegisterAccount__20CGtLobbyPS2DirtySockFP31CGtDirtySockAccountCreateParams", 0x0033AD10u, b3native::platform::online_lobby_RegisterAccount, 'n') \
    X("CheckGameAttribsHaveArrived__20CGtLobbyPS2DirtySockFv", 0x0033B5B0u, b3native::platform::online_lobby_CheckGameAttribsHaveArrived, 'i') \
    X("func_0022F800", 0x0022F800u, b3native::platform::online_net_thread, 'n') /* the network thread: a wait where it spun (onlinehub's spin guard) */ \
    X("StartReplay__28CB3OnlineTurnBasedCrashLogicFv", 0x00392740u, b3native::platform::online_turn_based_start_replay, 'i') /* online M4: the void draft's tail call's v0 */ \
    X("func_00391820", 0x00391820u, b3native::platform::online_wait_init_countdown_host, 'i') /* online quick win: the host's start margin from the links' round trips, not 5 s */ \
    X("func_0037E440", 0x0037E440u, b3native::platform::online_account_page_check, 'i') /* online M7: CREATE NEW ACCOUNT filled from the player's name and key */ \
    X("ChatMessageCallback__18CB3OnlineLobbyPageFPcPcPv", 0x00316E30u, b3native::platform::online_lobby_chat_message, 'i') /* online: the draft's local ran past guest RAM */ \
    X("ForAllPersonas__25CB3OnlineLoginToLobbyPageFPcPv", 0x0034CD00u, b3native::platform::online_for_all_personas, 'i') /* online M7: the draft's char[16][1] table aborts at a second persona */ \
    X("DirtyDnasInit", 0x0041BE58u, b3native::platform::netcfg_dnas_init, 'i') /* online 0b: ahead of the ea track's C */ \
    X("DirtyDnasShutdown", 0x0041BF90u, b3native::platform::netcfg_dnas_shutdown, 'n') /* online 0b: ahead of the ea track's C */ \
    X("Malloc__9CGtMallocFUi", 0x003BB210u, b3native::platform::netcfg_gt_malloc, 'i') /* online 0b: the draft dlmalloc faults natively */ \
    X("Free__9CGtMallocFPv", 0x003BB1D0u, b3native::platform::netcfg_gt_free, 'n') \
    X("func_00335FD0", 0x00335FD0u, b3native::platform::netcfg_http_poll, 'i') /* online 1: not generated (hand-written in the decomp) */ \
    X("func_00398470", 0x00398470u, b3native::platform::netcfg_open_lobby_prepare, 'i') /* online 1: the generator refuses it (an extern with no address) */ \
    X("func_00338BE0", 0x00338BE0u, b3native::platform::netcfg_lobby_copy_text, 'i') /* online 1: not generated (the second entry of func_00338BD0.cpp) */ \
    X("func_00339AB0", 0x00339AB0u, b3native::platform::netcfg_lobby_leave_game, 'n') /* online 1: not generated (the second entry of func_00339AA0.cpp) */ \
    X("func_00360B00", 0x00360B00u, b3native::platform::sfio_clear_last_operation, 'i') /* online 1: the generator dropped it (a static member store); the login pages' save-file allocator callback */ \
    X("func_0033C670", 0x0033C670u, b3native::platform::netcfg_lobby_conn_callback, 'n') /* online 0b: the matched one checks a four-character code as an address */ \
    X("func_0033A2E0", 0x0033A2E0u, b3native::platform::netcfg_lobby_cb_sele, 'n') \
    X("func_0033AC60", 0x0033AC60u, b3native::platform::netcfg_lobby_cb_number, 'n') \
    X("JoinGameCallback__20CGtLobbyPS2DirtySockFPQ29DirtySock12LobbyApiRefTPQ29DirtySock12LobbyApiMsgTPv", 0x00339E70u, b3native::platform::netcfg_lobby_cb_join, 'n') \
    X("sceCdPOffCallback", 0x0011E858u, b3native::platform::dev_cd_poff_callback, 'i') \
    X("sceCdInit", 0x0011F218u, b3native::platform::dev_cd_init, 'i') \
    X("sceCdDiskReady", 0x0011F6F0u, b3native::platform::dev_cd_disk_ready, 'i') \
    X("sceCdMmode", 0x0011FA48u, b3native::platform::dev_cd_mmode, 'i') \
    X("sceCdReadClock", 0x0011FB18u, b3native::platform::dev_cd_read_clock, 'i') \
    X("sceFsReset", 0x00110238u, b3native::platform::dev_fs_reset, 'i') \
    X("sceOpen", 0x00110270u, b3native::platform::dev_open, 'i') \
    X("sceClose", 0x001104F8u, b3native::platform::dev_close, 'i') \
    X("sceRead", 0x001108B0u, b3native::platform::dev_read, 'i') \
    X("sceDevctl", 0x00112A48u, b3native::platform::dev_devctl, 'i') \
    X("lgDevInit", 0x004438E0u, b3native::platform::dev_lg_init, 'i') \
    X("lgDevEnumerate", 0x00443CC8u, b3native::platform::dev_lg_enumerate, 'i') \
    X("sceDbcGetModVersion", 0x00215F18u, b3native::platform::dbc_row_get_mod_version, 'i') \
    X("sceDbcInit", 0x00215F70u, b3native::platform::dbc_row_init, 'i') \
    X("sceDbcEnd", 0x002161B0u, b3native::platform::dbc_row_end, 'i') \
    X("sceDbcSetWorkAddr", 0x002161F8u, b3native::platform::dbc_row_set_work_addr, 'i') \
    X("sceDbcCreateSocket", 0x00216268u, b3native::platform::dbc_row_create_socket, 'i') \
    X("sceDbcDeleteSocket", 0x00216340u, b3native::platform::dbc_row_delete_socket, 'i') \
    X("sceDbcGetDepNumber", 0x002163C8u, b3native::platform::dbc_row_get_dep_number, 'i') \
    X("sceDbcGetConnection", 0x00216510u, b3native::platform::dbc_row_get_connection, 'i') \
    X("sceDbcInitSocket", 0x00216608u, b3native::platform::dbc_row_init_socket, 'i') \
    X("sceDbcResetSocket", 0x00216678u, b3native::platform::dbc_row_reset_socket, 'i') \
    X("sceDbcGetDeviceStatus", 0x002166E8u, b3native::platform::dbc_row_get_device_status, 'i') \
    X("sceDbcSearchPortSpecific", 0x00216758u, b3native::platform::dbc_row_search_port_specific, 'i') \
    X("sceDbcSRData", 0x002167E0u, b3native::platform::dbc_row_sr_data, 'i') \
    X("sceDbcSendData", 0x00216928u, b3native::platform::dbc_row_send_data, 'i') \
    X("sceDbcSendData2", 0x00216A58u, b3native::platform::dbc_row_send_data2, 'i') \
    X("sceDbcSendData3", 0x00216BB8u, b3native::platform::dbc_row_send_data3, 'i') \
    X("sceDbcReceiveData", 0x00216D20u, b3native::platform::dbc_row_receive_data, 'i')

// movie3: libmpeg (src/libs/sce/libmpeg*.cpp, addresses from the manifest) and ViBuf (src/b3/_unclassified/vibuf_*.cpp,
// matched game code) replaced natively; they take precedence over the generated rows (native_table.cpp kFirst), and
// B3NATIVE_MOVIE_IPU=1 keeps the generated libraries on the emulated IPU instead.
#define B3NATIVE_MOVIE(X) \
    X("sceMpegInit", 0x00109BF8u, b3native::platform::movie_mpeg_init) \
    X("sceMpegCreate", 0x00109CA8u, b3native::platform::movie_mpeg_create) \
    X("sceMpegDelete", 0x00109EB8u, b3native::platform::movie_mpeg_delete) \
    X("sceMpegGetPicture", 0x00109F00u, b3native::platform::movie_mpeg_get_picture) \
    X("sceMpegIsEnd", 0x0010A028u, b3native::platform::movie_mpeg_is_end) \
    X("sceMpegReset", 0x0010A048u, b3native::platform::movie_mpeg_reset) \
    X("sceMpegClearRefBuff", 0x0010A0A8u, b3native::platform::movie_mpeg_clear_ref) \
    X("sceMpegAddCallback", 0x0010A100u, b3native::platform::movie_mpeg_add_callback) \
    X("viBufCount", 0x00325DC0u, b3native::platform::movie_vibuf_count) \
    X("viBufDelete", 0x00325E10u, b3native::platform::movie_vibuf_delete) \
    X("viBufRestartDMA", 0x00325E90u, b3native::platform::movie_vibuf_nop) \
    X("viBufStopDMA", 0x00326220u, b3native::platform::movie_vibuf_nop) \
    X("viBufAddDMA", 0x00326340u, b3native::platform::movie_vibuf_add_dma) \
    X("viBufEndPut", 0x00326610u, b3native::platform::movie_vibuf_end_put) \
    X("viBufBeginPut", 0x00326670u, b3native::platform::movie_vibuf_begin_put) \
    X("viBufReset", 0x00326770u, b3native::platform::movie_vibuf_reset) \
    X("viBufCreate", 0x003268E0u, b3native::platform::movie_vibuf_create)

// [C decomp assembly/asm/runtime/mwrt.s, crt0.s func_00100240] __initialize_cpp_rts(ctor_begin, ctor_end, ...)
// [C decomp sce/libkernl.s 0x10C0A0] FlushCache(mode): syscall 0x64; host memory is coherent, so a no-op.
// [C decomp sce/libkernl.s 0x115108] _InitSys: libkernl's own start-up (crt0); a logged no-op (platform.cpp).
// [C decomp runtime/libc.s 0x1213B8] exit: ends the program (NativeExit); fatal if atexit handlers are registered.
// [C decomp sce/libkernl.s; PS2 SDK sifcmd.h / sifrpc.h] the SIF rows (sceSif*; the semaphores: platform_threads.cpp):
// src/native/platform_sif.cpp, evidence there.
// [C decomp assembly/asm/ea/dirtysock.s] EA DirtySock's RPC layer (RpcBind, the call func_004011E0, RpcStartEE / StopEE /
// Sync / Done / Elapsed, the debug printf): src/native/platform_dirtysock.cpp, a PS2 with no network.
#define B3NATIVE_PLATFORM(X) \
    X("AddIntcHandler", 0x0010BB00u, b3native::platform::add_intc_handler) \
    X("ChangeThreadPriority", 0x0010BCB0u, b3native::platform::change_thread_priority) \
    X("DisableIntc", 0x0010C900u, b3native::platform::disable_intc) \
    X("RemoveIntcHandler", 0x0010BB20u, b3native::platform::remove_intc_handler) \
    X("AddDmacHandler", 0x0010BB30u, b3native::platform::add_dmac_handler) \
    X("AddDmacHandler2", 0x0010BB40u, b3native::platform::add_dmac_handler) /* movie2: the same syscall 0x12 stub [C libkernl.s 0x10BB40]; libmpeg 0x109770 / 0x109A74 */ \
    X("RemoveDmacHandler", 0x0010BB50u, b3native::platform::remove_dmac_handler) \
    X("EnableDmac", 0x0010CA38u, b3native::platform::enable_dmac) \
    X("DisableDmac", 0x0010C9D0u, b3native::platform::disable_dmac) \
    X("SetGsCrt", 0x0010BA20u, b3native::platform::set_gs_crt) \
    X("GsPutIMR", 0x0010C160u, b3native::platform::gs_put_imr) \
    X("SyncDCache", 0x0010C718u, b3native::platform::sync_dcache) \
    X("CreateSema", 0x0010BE20u, b3native::platform::create_sema) \
    X("Release__24CB3RaceCarPhysicsAttribsFv", 0x00254090u, b3native::platform::race_car_physics_attribs_release) /* mac5: j 0x252800 */ \
    X("lgKbdGetLedState", 0x00306668u, b3native::platform::lg_kbd_get_led_state) /* mac5: the profile name keyboard */ \
    X("sceVibSetActParam", 0x00217520u, b3native::platform::vib_set_act_param) /* mac5: the pad's vibration (UpdateVibration) */ \
    X("CreateThread", 0x0010BC20u, b3native::platform::create_thread) \
    X("_StartThread", 0x0010BC40u, b3native::platform::start_thread) \
    X("DeleteThread", 0x0010BC30u, b3native::platform::delete_thread) \
    X("ExitThread", 0x0010BC50u, b3native::platform::exit_thread) \
    X("ExitDeleteThread", 0x0010BC60u, b3native::platform::exit_thread) \
    X("TerminateThread", 0x0010BC70u, b3native::platform::terminate_thread) \
    X("ReferThreadStatus", 0x0010BD20u, b3native::platform::refer_thread_status) \
    X("iReferThreadStatus", 0x0010BD30u, b3native::platform::refer_thread_status) \
    X("iTerminateThread", 0x0010BC80u, b3native::platform::terminate_thread) \
    X("InvalidDCache", 0x0010C858u, b3native::platform::sync_dcache) \
    X("__floatdisf", 0x0012D8D0u, b3native::platform::floatdisf_) \
    X("fptoui", 0x0012DE38u, b3native::platform::fptoui_) \
    X("EnableIntc", 0x0010C968u, b3native::platform::enable_intc) \
    X("GetThreadId", 0x0010BD10u, b3native::platform::get_thread_id) \
    X("SleepThread", 0x0010BD40u, b3native::platform::sleep_thread) \
    X("WakeupThread", 0x0010BD50u, b3native::platform::wakeup_thread) \
    X("SetAlarm", 0x0010BBA0u, b3native::platform::set_alarm) \
    X("ReleaseAlarm", 0x0010BBB0u, b3native::platform::release_alarm) \
    X("iSetAlarm", 0x0010BC00u, b3native::platform::set_alarm) \
    X("iReleaseAlarm", 0x0010BC10u, b3native::platform::release_alarm) \
    X("iWakeupThread", 0x0010CCD0u, b3native::platform::wakeup_thread) \
    X("func_00114E60", 0x00114E60u, b3native::platform::dintr) \
    X("EIntr", 0x00114EB8u, b3native::platform::eintr) \
    X("func_002372F0", 0x002372F0u, b3native::platform::get_thread_id) \
    X("EndOfHeap", 0x0010BE00u, b3native::platform::end_of_heap) \
    X("sbrk", 0x0010C520u, b3native::platform::sbrk_) \
    X("calloc", 0x0011FD98u, b3native::platform::calloc_) \
    X("_calloc_r", 0x0011FE00u, b3native::platform::calloc_r_) \
    X("__errno", 0x001213A8u, b3native::platform::errno_) \
    X("_free_r", 0x00121E88u, b3native::platform::free_r_) \
    X("_malloc_trim_r", 0x00122180u, b3native::platform::malloc_trim_r_) \
    X("memalign", 0x001230A8u, b3native::platform::memalign_) \
    X("_memalign_r", 0x00123110u, b3native::platform::memalign_r_) \
    X("malloc", 0x001232D8u, b3native::platform::malloc_) \
    X("free", 0x00123330u, b3native::platform::free_) \
    X("malloc_extend_top", 0x00123378u, b3native::platform::malloc_extend_top_) \
    X("_malloc_r", 0x001235D0u, b3native::platform::malloc_r_) \
    X("__malloc_lock", 0x00124120u, b3native::platform::malloc_lock_) \
    X("__malloc_unlock", 0x001241A0u, b3native::platform::malloc_unlock_) \
    X("realloc", 0x00125E08u, b3native::platform::realloc_) \
    X("_realloc_r", 0x00125E70u, b3native::platform::realloc_r_) \
    X("_sbrk_r", 0x001265C8u, b3native::platform::sbrk_r_) \
    X("FlushCache", 0x0010C0A0u, b3native::platform::flush_cache) \
    X("sceSifInitRpc", 0x0010E880u, b3native::platform::sif_init_rpc) \
    X("sceSifLoadFileReset", 0x00113708u, b3native::platform::sif_load_file_reset) \
    X("sceSifSyncIop", 0x00114458u, b3native::platform::sif_sync_iop) \
    X("sceSifRebootIop", 0x001144A8u, b3native::platform::sif_reboot_iop) \
    X("_InitSys", 0x00115108u, b3native::platform::init_sys) \
    X("exit", 0x001213B8u, b3native::platform::exit_) \
    X("func_001154C0", 0x001154C0u, b3native::platform::load_exec_ps2)   /* fe1: libkernl LoadExecPS2 (EXTRAS > PLAY NFS:UNDERGROUND 2 DEMO) */ \
    X("std", 0x001217C8u, b3native::platform::std_) \
    X("sceScfGetAspect", 0x0024ACE0u, b3native::platform::scf_get_aspect) \
    X("GetOsdConfigParam", 0x0010BED0u, b3native::platform::get_osd_config_param) \
    X("GetOsdConfigParam2", 0x0010C130u, b3native::platform::get_osd_config_param2) \
    X("__sinit", 0x001219D8u, b3native::platform::sinit_) \
    X("snprintf", 0x00126A18u, b3native::platform::snprintf_) \
    X("sprintf", 0x00126B40u, b3native::platform::sprintf_) \
    X("printf", 0x001252C8u, b3native::platform::printf_) \
    X("scePrintf", 0x0010E048u, b3native::platform::sce_printf_) \
    X("func_00100240", 0x00100240u, b3native::platform::crt0_init_cpp) \
    X("func_00100270", 0x00100270u, b3native::platform::construct_array) \
    X("__initialize_cpp_rts", 0x00100810u, b3native::platform::initialize_cpp_rts) \
    X("__register_global_object", 0x001007F0u, b3native::platform::register_global_object) \
    X("memcmp", 0x00123E10u, b3native::platform::memcmp_) \
    X("memcpy", 0x00123EA8u, b3native::platform::memcpy_) \
    X("memmove", 0x00123F58u, b3native::platform::memmove_) \
    X("memset", 0x00124060u, b3native::platform::memset_) \
    X("ceil", 0x0011D2B0u, b3native::platform::ceil_) /* online 1 */ \
    X("fabs", 0x0011D630u, b3native::platform::fabs_) /* mac5: the Mac run's sound Doppler (CalculateDoppler) */ \
    X("atoi", 0x0011FD30u, b3native::platform::atoi_) \
    X("qsort", 0x00125338u, b3native::platform::qsort_) \
    X("rand", 0x00125D40u, b3native::platform::rand_) \
    X("srand", 0x00125D28u, b3native::platform::srand_) \
    X("strcasecmp", 0x00126DF0u, b3native::platform::strcasecmp_) \
    X("strcat", 0x00126EC8u, b3native::platform::strcat_) \
    X("strchr", 0x00126FF8u, b3native::platform::strchr_) \
    X("strcmp", 0x00127188u, b3native::platform::strcmp_) \
    X("strcpy", 0x001272D0u, b3native::platform::strcpy_) \
    X("strlen", 0x001273E8u, b3native::platform::strlen_) \
    X("strncasecmp", 0x00127520u, b3native::platform::strncasecmp_) \
    X("strncat", 0x001275F8u, b3native::platform::strncat_) \
    X("strncmp", 0x001277A8u, b3native::platform::strncmp_) \
    X("strncpy", 0x00127960u, b3native::platform::strncpy_) \
    X("strpbrk", 0x00127B20u, b3native::platform::strpbrk_) \
    X("strrchr", 0x00127BA8u, b3native::platform::strrchr_) \
    X("strstr", 0x00127BF8u, b3native::platform::strstr_) \
    X("strtol", 0x00128F08u, b3native::platform::strtol_) \
    X("strtoul", 0x00129168u, b3native::platform::strtoul_) \
    X("strtok", 0x00128BE8u, b3native::platform::strtok_) \
    X("func_00129198", 0x00129198u, b3native::platform::strupr_) \
    X("__muldi3", 0x0012BFA0u, b3native::platform::muldi3) \
    X("__divdi3", 0x0012C018u, b3native::platform::divdi3) \
    X("__moddi3", 0x0012C6B0u, b3native::platform::moddi3) \
    X("__udivdi3", 0x0012CD40u, b3native::platform::udivdi3) \
    X("vsprintf", 0x0012BC70u, b3native::platform::vsprintf_) \
    X("__umoddi3", 0x0012D2C0u, b3native::platform::umoddi3) \
    X("RpcBind", 0x004012A8u, b3native::platform::dirtysock_bind)   /* online 0a: DirtySock's RPC layer, no network */ \
    X("func_004011E0", 0x004011E0u, b3native::platform::dirtysock_call) \
    X("RpcStartEE", 0x004016A0u, b3native::platform::dirtysock_start) \
    X("RpcStopEE", 0x00401AE8u, b3native::platform::dirtysock_stop) \
    X("RpcSync", 0x004013D8u, b3native::platform::dirtysock_sync) \
    X("RpcDone", 0x00400F68u, b3native::platform::dirtysock_done) \
    X("RpcElapsed", 0x00401458u, b3native::platform::dirtysock_elapsed) \
    X("func_00400530", 0x00400530u, b3native::platform::dirtysock_debug_printf) \
    X("func_004046F0", 0x004046F0u, b3native::platform::dirtysock_debug_printf)   /* online 0b: LobbyApi's, BuddyApi's and the roster's varargs debug printfs: nothing printed */ \
    X("func_00412798", 0x00412798u, b3native::platform::dirtysock_debug_printf) \
    X("func_00416A48", 0x00416A48u, b3native::platform::dirtysock_debug_printf) \
    X("sceSifMInitRpc", 0x0023A740u, b3native::platform::netcfg_sif_minit_rpc) \
    X("sceInsockInetAddr", 0x002374E8u, b3native::platform::netcfg_insock_inet_addr) \
    X("sceInsockInetAton", 0x00237518u, b3native::platform::netcfg_insock_inet_aton) \
    X("sceInsockTerminate", 0x00238520u, b3native::platform::netcfg_insock_terminate) \
    X("func_002372F8", 0x002372F8u, b3native::platform::netcfg_insock_swap32) \
    X("func_00237320", 0x00237320u, b3native::platform::netcfg_insock_swap16) \
    X("sceInsockSocket", 0x00238618u, b3native::platform::netcfg_insock_socket) \
    X("sceInsockBind", 0x00238760u, b3native::platform::netcfg_insock_bind) \
    X("sceInsockShutdown", 0x00239770u, b3native::platform::netcfg_insock_shutdown) \
    X("_dnasexports", 0x0041BE28u, b3native::platform::netcfg_dnas_exports) \
    X("func_0041BE30", 0x0041BE30u, b3native::platform::netcfg_dnas_poll) \
    X("func_0041BE38", 0x0041BE38u, b3native::platform::netcfg_dnas_result) \
    X("lgAudInit", 0x002E0838u, b3native::platform::netcfg_lgaud_init) \
    X("lgAudEnumHint", 0x002E18F0u, b3native::platform::netcfg_lgaud_enum_hint) \
    X("lgAudEnumerate", 0x002E1960u, b3native::platform::netcfg_lgaud_enumerate) \
    X("lgAudClose", 0x002E1B30u, b3native::platform::netcfg_lgaud_close) \
    X("sscanf", 0x00126BD8u, b3native::platform::netcfg_sscanf) \
    X("__sceInsockErrnoLoc", 0x00237DD0u, b3native::platform::netcfg_insock_errno_loc) \
    X("sceInsockRecvfrom", 0x002395A8u, b3native::platform::netcfg_insock_recvfrom) \
    X("sceInsockSendto", 0x00239438u, b3native::platform::netcfg_insock_sendto) \
    X("sceInsockSetRecvTimeout", 0x00238200u, b3native::platform::netcfg_insock_set_timeout) \
    X("sceNetcnfifInit", 0x00249A90u, b3native::platform::netcfg_netcnfif_init) \
    X("sceNetcnfifTerm", 0x0024A6D8u, b3native::platform::netcfg_netcnfif_term) \
    X("sceInetAddress2String", 0x003D34E8u, b3native::platform::netcfg_inet_address2string) \
    X("sceInetGetInterfaceList", 0x003D3BB8u, b3native::platform::netcfg_inet_get_interface_list) \
    X("sceInetInterfaceControl", 0x003D3C40u, b3native::platform::netcfg_inet_interface_control) \
    X("sceLibnetInitialize", 0x003D4070u, b3native::platform::netcfg_libnet_initialize) \
    X("sceLibnetTerminate", 0x003D4138u, b3native::platform::netcfg_libnet_terminate) \
    X("sceLibnetRegisterHandler", 0x003D41B8u, b3native::platform::netcfg_libnet_register) \
    X("sceLibnetUnregisterHandler", 0x003D41F8u, b3native::platform::netcfg_libnet_unregister) \
    X("sceLibnetWaitGetAddress", 0x003D45F0u, b3native::platform::netcfg_libnet_wait_get_address) \
    X("sceSifBindRpc", 0x0010F018u, b3native::platform::sif_bind_rpc) \
    X("sceSifCallRpc", 0x0010F1E8u, b3native::platform::sif_call_rpc) \
    X("sceSifCheckStatRpc", 0x0010F3E0u, b3native::platform::sif_check_stat_rpc) \
    X("sceSifInitIopHeap", 0x00113028u, b3native::platform::sif_init_iop_heap) \
    X("sceSifAllocSysMemory", 0x00113120u, b3native::platform::sif_alloc_sys_memory) \
    X("sceSifFreeSysMemory", 0x001131A0u, b3native::platform::sif_free_sys_memory) \
    X("sceSifLoadModule", 0x00113F78u, b3native::platform::sif_load_module) \
    X("sceSifSearchModuleByName", 0x00113BE0u, b3native::platform::sif_search_module_by_name) \
    X("sceSifStopModule", 0x00113948u, b3native::platform::sif_stop_module) \
    X("sceSifUnloadModule", 0x00113B50u, b3native::platform::sif_unload_module) \
    X("sceSifAddCmdHandler", 0x0010E408u, b3native::platform::sif_add_cmd_handler) \
    X("sceSifRemoveCmdHandler", 0x0010E480u, b3native::platform::sif_remove_cmd_handler) \
    X("func_0010E7D0", 0x0010E7D0u, b3native::platform::sync_dcache)   /* boot2: libkernl data-cache writeback loop (cache 0x18): one coherent memory */ \
    X("sceSifSetCmdBuffer", 0x0010E3D8u, b3native::platform::sif_set_cmd_buffer) \
    X("sceSifInitCmd", 0x0010E120u, b3native::platform::sif_init_cmd) \
    X("sceSifExitCmd", 0x0010E3A0u, b3native::platform::sif_exit_cmd) \
    X("sceSifSendCmd", 0x0010E608u, b3native::platform::sif_send_cmd) \
    X("isceSifSendCmd", 0x0010E648u, b3native::platform::sif_send_cmd) \
    X("sceSifDmaStat", 0x0010C1C0u, b3native::platform::sif_dma_stat) \
    X("isceSifDmaStat", 0x0010C1D0u, b3native::platform::sif_dma_stat) \
    X("DeleteSema", 0x0010BE30u, b3native::platform::delete_sema) \
    X("SignalSema", 0x0010BE40u, b3native::platform::signal_sema) \
    X("iSignalSema", 0x0010BE50u, b3native::platform::signal_sema) \
    X("WaitSema", 0x0010BE60u, b3native::platform::wait_sema) \
    X("PollSema", 0x0010BE70u, b3native::platform::poll_sema) \
    X("iPollSema", 0x0010BE80u, b3native::platform::poll_sema)

#endif
