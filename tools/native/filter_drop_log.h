// filter_drop_log.h -- checks only (online_test_clock.h): which of the reliable-message filter's "dropped as older" lines
// are written. A drop whose stamps are kFarApart frames or more apart (a sender's clock not the kept one's: another host,
// or the same one restarted -- the fault the filter's cures are about) is always written; the near ones (a sender's own
// resends overtaken on a slow link, 5 to 60 frames apart, harmless) the first 40, then every 100th, so they cannot use
// up the lines and hide a far one. (No name here is plain near or far: windows.h defines both.) Header-only, no dependencies (tests/test_online_screens.cpp).
#ifndef B3NATIVE_FILTER_DROP_LOG_H
#define B3NATIVE_FILTER_DROP_LOG_H

namespace b3native::filter_drop_log {

constexpr int kFarApart = 300;

inline bool far_apart(int apart) { return apart >= kFarApart || apart <= -kFarApart; }
// `apart`: the new stamp less the kept one, wrap-aware (int16); `near_count`: the near drops so far, this one counted
inline bool written(int apart, unsigned near_count) {
    if (far_apart(apart)) return true;
    return near_count <= 40 || near_count % 100 == 0;
}

}  // namespace b3native::filter_drop_log

#endif
