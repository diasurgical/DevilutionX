/**
 * @file monsters/validation.cpp
 *
 * Implementation of functions for validation of monster data.
 */

#include "monsters/validation.hpp"

#include <cstddef>

#include "monster.h"
#include "player.h"

namespace devilution {

bool IsEnemyValid(size_t monsterId, size_t enemyId)
{
	if (enemyId < MAX_PLRS)
		return enemyId < Players.size() && Players[enemyId].plractive;

	enemyId -= MAX_PLRS;
	if (enemyId >= MaxMonsters)
		return false;
	if (enemyId == monsterId)
		return false;

	return Monsters[enemyId].hitPoints > 0;
}

} // namespace devilution
