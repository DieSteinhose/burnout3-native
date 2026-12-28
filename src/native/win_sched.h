// src/native/win_sched.h (winpace, 2026-12-16; Nova's stutter 2): a thread in a Multimedia Class Scheduler Service
// task on Windows. winpower (native_play) puts the game thread in MMCSS "Games" and opts the process out of power
// throttling; the thread that feeds the sound -- the mixing thread (spu2_split, on PCs with 4 or fewer hardware threads)
// -- joins "Audio" here, so it keeps its share of the CPU when the machine is busy or saving power (SDL's own WASAPI
// device thread is "Pro Audio" already). avrt.dll looked up at run time (no import an older Windows would miss); a
// refusal leaves the thread as it was. Left when the scope ends. B3_WINPOWER=0 (as winpower): not joined. Not used off
// Windows; the game's sound is the same either way (only when it is mixed can change).
#ifndef B3_NATIVE_WIN_SCHED_H
#define B3_NATIVE_WIN_SCHED_H

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdlib>
#include <cstring>

namespace b3native::winsched {

// The calling thread in MMCSS task `task` ("Audio", "Games") for the scope's life; is_on(): Windows took it.
class MmcssScope {
public:
    explicit MmcssScope(const wchar_t* task) {
        if (const char* e = std::getenv("B3_WINPOWER"); e && std::strcmp(e, "0") == 0) return;
        avrt_ = LoadLibraryW(L"avrt.dll");
        if (!avrt_) return;
        using Set = HANDLE(WINAPI*)(LPCWSTR, LPDWORD);
        auto set = reinterpret_cast<Set>(reinterpret_cast<void*>(GetProcAddress(avrt_, "AvSetMmThreadCharacteristicsW")));
        revert_ = reinterpret_cast<void*>(GetProcAddress(avrt_, "AvRevertMmThreadCharacteristics"));
        DWORD index = 0;
        if (set && revert_) h_ = set(task, &index);
        if (!h_) { FreeLibrary(avrt_); avrt_ = nullptr; }
    }
    ~MmcssScope() {
        if (h_) reinterpret_cast<BOOL(WINAPI*)(HANDLE)>(revert_)(h_);
        if (avrt_) FreeLibrary(avrt_);
    }
    MmcssScope(const MmcssScope&) = delete;
    MmcssScope& operator=(const MmcssScope&) = delete;
    bool is_on() const { return h_ != nullptr; }

private:
    HMODULE avrt_ = nullptr;
    HANDLE h_ = nullptr;
    void* revert_ = nullptr;
};

}  // namespace b3native::winsched
#endif  // _WIN32

#endif
