#include "lua/modules/towns.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <sol/sol.hpp>

#include "interfac.h"
#include "levels/gendung_defs.hpp"
#include "levels/town_data.h"
#include "lua/metadoc.hpp"
#include "msg.h"
#include "player.h"
#include "towners.h"
#include "utils/log.hpp"

namespace devilution {

namespace {

std::optional<dungeon_type> ParseWarpGateString(std::string_view w)
{
	if (w == "catacombs")
		return DTYPE_CATACOMBS;
	if (w == "caves")
		return DTYPE_CAVES;
	if (w == "hell")
		return DTYPE_HELL;
	if (w == "nest")
		return DTYPE_NEST;
	if (w == "crypt")
		return DTYPE_CRYPT;
	return std::nullopt;
}

std::optional<uint8_t> LuaRegisterTown(const sol::table &config)
{
	sol::optional<int> townId = config["townId"];
	if (!townId.has_value() || *townId < MinModTownId || *townId > MaxTownId) {
		LogError("registerTown: townId must be in {}..{}", MinModTownId, MaxTownId);
		return std::nullopt;
	}

	TownConfig townConfig;
	townConfig.townId = static_cast<uint8_t>(*townId);
	sol::optional<std::string> name = config["name"];
	townConfig.name = name.value_or("Town");

	if (sol::optional<sol::table> assets = config["assets"]) {
		sol::table t = *assets;
		if (sol::optional<std::string> v = t["dungeonCel"])
			townConfig.assets.dungeonCelPath = *v;
		if (sol::optional<std::string> v = t["megaTile"])
			townConfig.assets.megaTilePath = *v;
		if (sol::optional<std::string> v = t["min"])
			townConfig.assets.pieceMinPath = *v;
		if (sol::optional<std::string> v = t["specialCels"])
			townConfig.assets.specialCelsPath = *v;
		if (sol::optional<std::string> v = t["sol"])
			townConfig.assets.solPath = *v;
		if (sol::optional<std::string> v = t["palette"])
			townConfig.assets.palettePath = *v;
		if (sol::optional<int> v = t["microTileLen"])
			townConfig.assets.microTileLen = static_cast<uint_fast8_t>(*v);
		if (sol::optional<std::string> v = t["loadingScreen"])
			townConfig.assets.loadingScreenPath = *v;
		if (sol::optional<std::string> v = t["dungeonAssets"])
			townConfig.assets.dungeonAssetsDir = *v;
	}

	if (sol::optional<sol::table> bounds = config["bounds"]) {
		if (sol::optional<sol::table> min = (*bounds)["min"]) {
			sol::optional<int> minX = (*min)["x"];
			sol::optional<int> minY = (*min)["y"];
			townConfig.dminPosition = { minX.value_or(10), minY.value_or(10) };
		}
		if (sol::optional<sol::table> max = (*bounds)["max"]) {
			sol::optional<int> maxX = (*max)["x"];
			sol::optional<int> maxY = (*max)["y"];
			townConfig.dmaxPosition = { maxX.value_or(84), maxY.value_or(84) };
		}
	}

	if (sol::optional<sol::table> sectors = config["sectors"]) {
		for (const auto &kv : *sectors) {
			sol::table sector = kv.second.as<sol::table>();
			TownSector s;
			sol::optional<std::string> path = sector["path"];
			s.filePath = path.value_or("");
			sol::optional<int> sx = sector["x"];
			sol::optional<int> sy = sector["y"];
			s.x = sx.value_or(0);
			s.y = sy.value_or(0);
			townConfig.sectors.push_back(s);
		}
	}

	if (sol::optional<sol::table> entries = config["entries"]) {
		for (const auto &kv : *entries) {
			sol::table entry = kv.second.as<sol::table>();
			TownEntryPoint ep;
			sol::optional<std::string> typeStr = entry["type"];
			std::string type = typeStr.value_or("main");
			if (type == "prev")
				ep.entryType = ENTRY_PREV;
			else if (type == "twarpdn")
				ep.entryType = ENTRY_TWARPDN;
			else if (type == "twarpup")
				ep.entryType = ENTRY_TWARPUP;
			else if (type == "townswitch")
				ep.entryType = ENTRY_TOWNSWITCH;
			else
				ep.entryType = ENTRY_MAIN;
			sol::optional<int> ex = entry["x"];
			sol::optional<int> ey = entry["y"];
			sol::optional<int> warpFrom = entry["warpFrom"];
			ep.viewPosition = { ex.value_or(75), ey.value_or(68) };
			ep.warpFromLevel = warpFrom.value_or(-1);
			townConfig.entries.push_back(ep);
		}
	}

	if (sol::optional<sol::table> npcs = config["npcs"]) {
		for (const auto &kv : *npcs) {
			sol::table t = kv.second.as<sol::table>();
			TownNpc npc;
			sol::optional<std::string> role = t["role"];
			if (!role.has_value() || !ParseTownerRole(*role).has_value()) {
				LogError("registerTown: npcs[] has unknown or missing role '{}'", role.value_or(""));
				continue;
			}
			npc.role = *role;
			sol::optional<int> nx = t["x"];
			sol::optional<int> ny = t["y"];
			npc.position = { nx.value_or(0), ny.value_or(0) };
			if (sol::optional<std::string> v = t["name"])
				npc.name = *v;
			if (sol::optional<std::string> v = t["anim"])
				npc.animPath = *v;
			if (sol::optional<int> v = t["frames"])
				npc.animFrames = static_cast<uint8_t>(*v);
			if (sol::optional<int> v = t["delay"])
				npc.animDelay = static_cast<int16_t>(*v);
			if (sol::optional<sol::table> gossip = t["gossip"]) {
				std::vector<std::string> ids;
				for (const auto &g : *gossip)
					ids.push_back(g.second.as<std::string>());
				npc.gossip = std::move(ids);
			}
			townConfig.npcs.push_back(std::move(npc));
		}
	}

	if (sol::optional<sol::table> triggerList = config["triggers"]) {
		for (const auto &kv : *triggerList) {
			sol::table t = kv.second.as<sol::table>();
			TownTrigger tr;
			sol::optional<int> tx = t["x"];
			sol::optional<int> ty = t["y"];
			tr.position = { tx.value_or(0), ty.value_or(0) };
			sol::optional<std::string> kindStr = t["kind"];
			const std::string kind = kindStr.value_or("nextlevel");
			if (kind == "townwarp") {
				tr.msg = WM_DIABTOWNWARP;
				sol::optional<int> lvl = t["level"];
				tr.level = lvl.value_or(0);
				sol::optional<std::string> warpStr = t["warp"];
				if (warpStr.has_value() && !warpStr->empty()) {
					std::optional<dungeon_type> gate = ParseWarpGateString(*warpStr);
					if (!gate.has_value()) {
						LogError("registerTown: unknown triggers[].warp '{}'", *warpStr);
						continue;
					}
					tr.warpGate = gate;
				}
			} else if (kind == "nextlevel") {
				tr.msg = WM_DIABNEXTLVL;
				tr.level = 0;
			} else {
				LogError("registerTown: unknown triggers[].kind '{}', expected nextlevel or townwarp", kind);
				continue;
			}
			if (sol::optional<std::string> entranceName = t["name"])
				tr.name = *entranceName;
			townConfig.triggers.push_back(tr);
		}
	}

	if (sol::optional<sol::table> portals = config["portals"]) {
		size_t slot = 0;
		for (const auto &kv : *portals) {
			if (slot >= NumTownPortalSlots) {
				LogWarn("registerTown: portals list has more than {} entries; ignoring extras", NumTownPortalSlots);
				break;
			}
			sol::table t = kv.second.as<sol::table>();
			sol::optional<int> px = t["x"];
			sol::optional<int> py = t["y"];
			townConfig.portalPositions[slot] = { px.value_or(0), py.value_or(0) };
			++slot;
		}
	}

	GetTownRegistry().RegisterTown(townConfig);
	return townConfig.townId;
}

void LuaTravelToTown(int townId)
{
	if (townId < static_cast<int>(TristramTownId) || townId > MaxTownId) {
		LogError("Town id {} is out of range", townId);
		return;
	}
	const auto id = static_cast<uint8_t>(townId);
	if (!GetTownRegistry().HasTown(id)) {
		LogError("Town id {} is not registered", id);
		return;
	}

	if (gbIsMultiplayer) {
		NetSendCmdTownTravel(0xFFFFFFFF, id);
		return;
	}

	QueueTownSwitch(id);
}

std::optional<uint8_t> LuaGetCurrentTown()
{
	return GetTownRegistry().GetCurrentTown();
}

bool LuaHasTown(int townId)
{
	if (townId < static_cast<int>(TristramTownId) || townId > MaxTownId)
		return false;
	return GetTownRegistry().HasTown(static_cast<uint8_t>(townId));
}

} // namespace

sol::table LuaTownsModule(sol::state_view &lua)
{
	sol::table table = lua.create_table();

	LuaSetDocFn(table, "register", "(config: table) -> integer|nil",
	    "Registers a town from a config table. Returns its town id, or nil if townId is missing or out of range.\n"
	    "Required townId: integer 1..255. Registering the same townId again replaces that town. 0 is reserved for Tristram.\n"
	    "Optional name: display name. Defaults to \"Town\".\n"
	    "Optional assets: { dungeonCel, megaTile, min, specialCels, sol, palette, microTileLen, loadingScreen, dungeonAssets } — paths for the tile gfx/palette.\n"
	    "  microTileLen: sub-tile count per mega-tile (16 for town.cel, 10 for L1/L2/L3/L6 CEL, 12 for L4). Default: 16.\n"
	    "  Omitted path keys keep the Tristram default. On load failure the engine falls back through Tristram's full path chain.\n"
	    "  Omitting palette uses levels\\towndata\\town.pal regardless of other assets.\n"
	    "  loadingScreen: path without extension to the town's loading screen: <path>.cel (640x480), <path>.pal,\n"
	    "  and optionally <path>w.clx for widescreen. Shown on new/loaded games in this town and on arriving in it.\n"
	    "  dungeonAssets: folder that mirrors levels\\ while this town is current, including inside its dungeons.\n"
	    "  With \"levels\\\\mytown\\\\\", levels\\l1data\\l1.cel loads levels\\mytown\\l1data\\l1.cel; missing files load the retail file.\n"
	    "Optional triggers: array of tables with x, y, kind (\"nextlevel\" or \"townwarp\"), and name.\n"
	    "  name is the place name in the entrance prompt, which becomes \"Down to \" followed by name.\n"
	    "  Omit name to keep the default label for that warp.\n"
	    "For townwarp, set level (dungeon level) and warp (\"catacombs\", \"caves\", \"hell\", \"nest\", \"crypt\") for IsWarpOpen gating.\n"
	    "Optional portals: up to four { x, y } tables for town portal spell positions (defaults match Tristram).\n"
	    "Optional npcs: array of tables { role, x, y, name?, anim?, frames?, delay?, gossip? }.\n"
	    "  role selects the behavior: smith, healer, deadguy, tavern, storyteller, drunk, witch, barmaid, boy, cow, farmer, girl, cowfarmer.\n"
	    "  Omitted fields fall back to Tristram's data for that role. gossip is a list of speech ids such as \"TEXT_PEPIN2\".\n"
	    "  A renamed NPC is addressed by its name in menus (\"Talk to ...\"). Without npcs, the default Tristram NPCs are used.",
	    LuaRegisterTown);

	LuaSetDocFn(table, "travel", "(townId: integer)",
	    "Travels to the town with this id.",
	    LuaTravelToTown);

	LuaSetDocFn(table, "current", "() -> integer|nil",
	    "Returns the current town id, or nil if none is set.",
	    LuaGetCurrentTown);

	LuaSetDocFn(table, "exists", "(townId: integer) -> boolean",
	    "Checks if this town id is registered.",
	    LuaHasTown);

	return table;
}

} // namespace devilution
