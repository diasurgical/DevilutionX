/**
 * @file monsters/validation.hpp
 *
 * Interface of functions for validation of monster data.
 */
#pragma once

#include <cstddef>

namespace devilution {

/**
 * @brief Checks whether an enemy ID received over the network can be passed to `decode_enemy`
 * @param monsterId ID of the monster doing the targeting
 * @param enemyId Encoded enemy ID, players come first followed by monsters (see `encode_enemy`)
 */
bool IsEnemyValid(size_t monsterId, size_t enemyId);

} // namespace devilution
