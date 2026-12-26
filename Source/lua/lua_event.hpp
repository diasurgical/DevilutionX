#pragma once

#include <cstdint>
#include <string_view>

namespace devilution {

struct Item;
struct Player;
struct Monster;

namespace lua {

void MonsterDataLoaded();
void UniqueMonsterDataLoaded();
void ItemDataLoaded();
void UniqueItemDataLoaded();
void PlayerDataLoaded();

void StoreOpened(std::string_view name);

void OnMonsterTakeDamage(const Monster *monster, int damage, int damageType);
/**
 * @brief Called once when a monster is killed, after experience and loot are handed out.
 * @param sendmsg true on the client that owns the kill (the one that syncs it to other players).
 * @return true if a handler cancelled the monster's scripted death sequence (e.g. Diablo's ending).
 */
bool OnMonsterDeath(const Monster *monster, bool sendmsg);
/**
 * @brief Called while a dying monster is on the last frame of its death animation, before it becomes a corpse.
 * @return true if a handler keeps the monster on the map instead of turning it into a corpse.
 */
bool OnMonsterDeathFinished(const Monster *monster);

void OnPlayerGainExperience(const Player *player, uint32_t exp);
void OnPlayerTakeDamage(const Player *player, int damage, int damageType);

/**
 * @brief Called when the local player uses an item.
 * @return true if a handler cancelled the default use behaviour.
 */
bool OnItemUse(const Player *player, const Item *item);

void LoadModsComplete();
void GameDrawComplete();
void GameStart();

} // namespace lua

} // namespace devilution
