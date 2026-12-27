// mods_apart_rules.h -- gameplay mods (mods_apart.h): the records word's bit of a race kept apart for them (header-only,
// no game state: the bit owners' test includes it)
#ifndef B3NATIVE_MODS_APART_RULES_H
#define B3NATIVE_MODS_APART_RULES_H

#include <cstdint>

namespace b3native {

constexpr std::uint64_t kGameplayModsRecordBit = 1ull << 55;   // src/b3replay/records.h "-gameplay-mods"
// [C CB3MenuChoices::RequestOnlineGameMode 0x30BB70] the online game's stage record (the one- and two-player ones:
// game_option_rules.h kGoOnePlayerStage / kGoTwoPlayerStage)
constexpr std::uint32_t kOnlineStageRecord = 0x0051B088u;

}  // namespace b3native

#endif
