/**
 * @file setmaps.cpp
 *
 * Interface of functionality for the special quest dungeons.
 */
#pragma once

#include "engine.h"
#include "engine/point.hpp"
#include "levels/gendung.h"
#include "objects.h"

namespace devilution {

/**
 * @brief Get the tile type used to render the given arena level
 */
inline dungeon_type GetArenaLevelType(_setlevels arenaLevel)
{
	switch (arenaLevel) {
	case SL_ARENA_CHURCH:
		return DTYPE_CATHEDRAL;
	case SL_ARENA_HELL:
	case SL_ARENA_CIRCLE_OF_LIFE:
		return DTYPE_HELL;
	default:
		return DTYPE_NONE;
	}
}

/**
 * @brief Load a quest map, the given map is specified via the global setlvlnum
 */
void LoadSetMap();

/* rdata */
extern const char *const QuestLevelNames[];

} // namespace devilution
