#include "lua/modules/game.hpp"

#include <string_view>
#include <type_traits>

#include <magic_enum/magic_enum.hpp>
#include <sol/sol.hpp>

#include "engine/point.hpp"
#include "engine/sound.h"
#include "lua/metadoc.hpp"
#include "missiles.h"
#include "monster.h"
#include "tables/questdat.hpp"
#include "tables/spelldat.h"
#include "utils/log.hpp"

namespace devilution {

namespace {

void RegisterQuestIDEnum(sol::state_view &lua)
{
	sol::table enumTable = lua.create_table();
	for (const quest_id quest : magic_enum::enum_values<quest_id>()) {
		std::string_view name = magic_enum::enum_name(quest);
		if (quest == Q_INVALID || !name.starts_with("Q_"))
			continue;
		name.remove_prefix(2);
		enumTable[name] = static_cast<int>(quest);
	}
	lua["QuestID"] = enumTable;
}

void RegisterMissileIDEnum(sol::state_view &lua)
{
	sol::table enumTable = lua.create_table();
	for (const MissileID missile : magic_enum::enum_values<MissileID>()) {
		enumTable[magic_enum::enum_name(missile)] = static_cast<int>(missile);
	}
	lua["MissileID"] = enumTable;
}

void AddMissileEffect(int missileId, Point position)
{
	if (!magic_enum::enum_contains<MissileID>(static_cast<std::underlying_type_t<MissileID>>(missileId))) {
		LogError("game.addMissile: invalid missile id {}", missileId);
		return;
	}
	AddMissile(position, position, Direction::South, static_cast<MissileID>(missileId), TARGET_MONSTERS, -1, 0, 0);
}

bool IsQuestDone(int quest)
{
	return quest >= 0 && quest < MAXQUESTS && Quests[quest]._qactive == QUEST_DONE;
}

void EndGame()
{
	// PrepDoEnding restores the sound state saved when Diablo's ending sequence starts.
	sgbSaveSoundOn = gbSoundOn;
	PrepDoEnding();
}

} // namespace

sol::table LuaGameModule(sol::state_view &lua)
{
	RegisterQuestIDEnum(lua);
	RegisterMissileIDEnum(lua);
	sol::table table = lua.create_table();
	LuaSetDocFn(table, "isQuestDone", "(quest: QuestID) -> boolean",
	    "Whether the given quest has been completed.",
	    IsQuestDone);
	LuaSetDocFn(table, "endGame", "()",
	    "Ends the game with the victory ending, as when Diablo is defeated. In multiplayer, other players see the ending when they next enter level 16.",
	    EndGame);
	LuaSetDocFn(table, "addMissile", "(missileId: MissileID, position: Point)",
	    "Spawns a missile with no caster at position. Only meant for visual effects that do not need a caster (e.g. MissileID.ResurrectBeam).",
	    AddMissileEffect);
	table["QuestID"] = lua["QuestID"];
	table["MissileID"] = lua["MissileID"];
	return table;
}

} // namespace devilution
