// game_words_seen.h -- onlscreens (W3): Road Rage's end word online, as the game picked it. Its finished event
// (CB3MenuFinishedEvent::SetFinishedOnlineRoadRage, func_00430210) chooses the heading from this player's result and team:
// YOU WON / YOU LOST (876 / 877), Timed Out (620), RETIRED (858) or RESULTS (900), and looks it up first, before its two
// other lines. end_word_hook.h marks the call; the string lookup's hook (date_format.h, the game's func_00271A00) keeps
// the first id looked up inside it -- no other page's lookup; the pre-race band clears it.
#ifndef B3NATIVE_GAME_WORDS_SEEN_H
#define B3NATIVE_GAME_WORDS_SEEN_H

#include <atomic>
#include <cstdint>

namespace b3native::game_words {

inline std::atomic<std::uint32_t>& end_word() {
    static std::atomic<std::uint32_t> w{0};
    return w;
}
// 1 while the finished event picks its words, 2 once its first (the heading) is kept; 0 outside it
inline std::atomic<int>& picking() {
    static std::atomic<int> p{0};
    return p;
}
inline void seen(std::uint32_t id) {
    int one = 1;
    if (picking().compare_exchange_strong(one, 2)) end_word().store(id);
}

}  // namespace b3native::game_words

#endif
