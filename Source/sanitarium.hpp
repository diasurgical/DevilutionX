/**
 * @file sanitarium.hpp
 *
 * What the Sanitarium mod does to the dungeon: the hospital ward, the visions of it and the preacher's cross.
 * Everything here stays off unless the files of the mod are there.
 */
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

#include "engine/clx_sprite.hpp"
#include "engine/point.hpp"
#include "engine/surface.hpp"
#include "items.h"
#include "monster.h"
#include "objects.h"
#include "tables/itemdat.h"
#include "tables/textdat.h"

namespace devilution {

/** @brief The lights come on once per game; this is saved. */
extern bool LightsHaveComeOn;

/** @brief Level 1 is drawn as a hospital ward when a mod provides the tiles for it. */
bool IsWardLevel();

/** @brief Loads what the visions on the current level need. Must come before the level's own SetDungeonMicros. */
std::expected<void, std::string> LoadVisionGFX();
void FreeVisionGFX();

/** @brief Starts, advances and ends visions. Called once per game tick, before the monsters move. */
void ProcessVisions();
/** @brief Puts the world back at once, for example before saving or leaving the level. */
void StopVision();
/** @brief While the lights flicker and are on, nobody but the hero moves. */
bool AreMonstersFrozen();
/** @brief Killing somebody makes the lights go out. */
void VisionMonsterKilled();

/** @brief Who a monster really is while the lights are on. */
std::optional<ClxSprite> GetVisionSprite(const Monster &monster);
std::string_view GetVisionName(const Monster &monster);
/** @brief The hospital bed that a sarcophagus really is while the lights are on. */
std::optional<ClxSprite> GetVisionSprite(const Object &object);
/** @brief Draws a monster that is crumbling. Returns false if this one isn't. */
bool DrawCrumblingMonster(const Surface &out, Point tileCenter, const Monster &monster, int lightTableIndex);

/** @brief Items and unique items of the mod, by the mapping id in its scripts. */
std::optional<_item_indexes> GetModItem(int32_t mappingId);
std::optional<_unique_items> GetModUniqueItem(int32_t mappingId);

/** @brief The unique monster who stole the cross, or UniqueMonsterType::None. */
UniqueMonsterType GetCrossThief();
void DropCross(Point position);
bool IsStolenCross(_item_indexes item);
/** @brief Keeps the quest's state in step with whether the hero carries the cross. */
void UpdateCrossQuest();
/** @brief Called when a townsperson has given this answer. */
void OnTalkerAnswer(_speech_id answer, Point talker);

#ifdef _DEBUG
void DebugLightsOn();
void DebugCrumble();
std::string DebugWhere();
#endif

} // namespace devilution
