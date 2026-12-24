#pragma once

#include <expected>
#include <string>
#include <string_view>

#include "sound_effect_enums.h"

namespace devilution {

/**
 * @brief Registers IDs of rows in effects.tsv that follow the hardcoded ones, so mods can add sounds.
 */
void LoadAdditionalSfxIds();

std::expected<SfxID, std::string> ParseSfxId(std::string_view value);

} // namespace devilution
