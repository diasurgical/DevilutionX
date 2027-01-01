#pragma once

#include <array>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/point.hpp"
#include "interfac.h"
#include "levels/gendung_defs.hpp"

namespace devilution {

/** @brief Town id reserved for Tristram. */
inline constexpr uint8_t TristramTownId = 0;

/** @brief Inclusive range of town ids mods may register. */
inline constexpr int MinModTownId = 1;
inline constexpr int MaxTownId = 255;

/** @brief Town portal spell anchor slots; must match MAXPORTAL in portal.h. */
inline constexpr size_t NumTownPortalSlots = 4;

/** @brief Legacy positions for town portal missiles (one per player slot). */
inline constexpr std::array<Point, NumTownPortalSlots> DefaultTristramPortalPositions = { {
	Point { 57, 40 },
	Point { 59, 40 },
	Point { 61, 40 },
	Point { 63, 40 },
} };

/**
 * @brief World position for the town portal missile / portal entry for player slot `portalIndex`.
 */
Point GetPortalTownPosition(size_t portalIndex);

/**
 * @brief Represents a town sector (map piece)
 */
struct TownSector {
	std::string filePath;
	int x, y;
};

/**
 * @brief Represents a town entry/spawn point
 */
struct TownEntryPoint {
	lvl_entry entryType;
	Point viewPosition;
	int warpFromLevel; // Source level for ENTRY_TWARPUP (-1 for any)
};

/**
 * @brief An NPC placed in a town.
 *
 * `role` selects the built-in behavior (see ParseTownerRole in towners.h). Optional fields that are
 * left unset fall back to the Tristram towners.tsv row for that role.
 */
struct TownNpc {
	std::string role; // e.g. "healer", "smith", "storyteller"
	Point position;
	std::optional<std::string> name;
	std::optional<std::string> animPath;
	std::optional<uint8_t> animFrames;
	std::optional<int16_t> animDelay;
	/** Speech ids by enum name, e.g. "TEXT_PEPIN2". */
	std::optional<std::vector<std::string>> gossip;
};

/**
 * @brief Dungeon entrance / town warp trigger (see InitTownTriggers)
 */
struct TownTrigger {
	Point position;
	interface_mode msg;
	/** For WM_DIABTOWNWARP; unused for other message types */
	int level = 0;
	/** If set, trigger is only active when IsWarpOpen(*warpGate) */
	std::optional<dungeon_type> warpGate;
	/**
	 * Place name shown on the entrance prompt ("Down to {name}").
	 * Empty keeps the default label for this warp.
	 */
	std::string name;
};

/**
 * @brief Paths for town tile graphics: dungeon CEL, mega TIL, special CELs, SOL, and palette.
 *
 * Defaults match Tristram (Hellfire `nlevels\\` where applicable). On load failure, the engine
 * retries Tristram’s defaults, then the retail (vanilla Diablo) fallbacks via
 * LoadTownAssetWithFallback. Lua `assets` only sets the instance fields; the retail
 * chain is not configurable.
 */
struct TownAssets {
	std::string dungeonCelPath = R"(nlevels\towndata\town.cel)";
	std::string megaTilePath = R"(nlevels\towndata\town.til)";
	/** @brief Piece/min data for SetDungeonMicros (mega-tile → micro CEL frames). */
	std::string pieceMinPath = R"(nlevels\towndata\town.min)";
	std::string specialCelsPath = R"(levels\towndata\towns)";
	std::string solPath = R"(nlevels\towndata\town.sol)";
	std::string palettePath = R"(levels\towndata\town.pal)";
	/**
	 * @brief Sub-tile count per mega-tile for SetDungeonMicros.
	 * Must match the CEL and MIN format: 16 for town.cel/min, 10 for L1/l2/l3/l6, 12 for L4.
	 */
	uint_fast8_t microTileLen = 16;
	/**
	 * @brief The town's own loading screen, without extension: `<path>.cel` (640x480) and
	 * `<path>.pal`, and optionally `<path>w.clx` for widescreen. Empty uses the stock screens.
	 */
	std::string loadingScreenPath;
	/**
	 * @brief Folder that mirrors `levels\` for dungeon files while this town is current, including
	 * inside its dungeons. With `levels\mytown\`, `levels\l1data\l1.cel` loads
	 * `levels\mytown\l1data\l1.cel` when that file exists, and the retail file otherwise.
	 * Empty keeps every retail file.
	 */
	std::string dungeonAssetsDir;

	/** @brief Retail (DIABDAT.MPQ) fallback paths for vanilla Diablo (no Hellfire nlevels). */
	static constexpr char RetailDungeonCel[] = R"(levels\towndata\town.cel)";
	static constexpr char RetailMegaTile[] = R"(levels\towndata\town.til)";
	static constexpr char RetailPieceMin[] = R"(levels\towndata\town.min)";
	static constexpr char RetailSol[] = R"(levels\towndata\town.sol)";
};

/**
 * @brief Loads a town asset with a 3-tier fallback: activePath → hellfireFallback → retailFallback.
 *
 * Skips hellfireFallback if it matches activePath. Skips retailFallback if nullptr.
 * The `load` callable must accept `const char*` and return a type with `.has_value()`.
 */
template <typename LoadFn>
auto LoadTownAssetWithFallback(
    const std::string &activePath,
    const char *hellfireFallback,
    const char *retailFallback,
    LoadFn &&load) -> decltype(load(static_cast<const char *>(nullptr)))
{
	auto result = load(activePath.c_str());
	if (result.has_value())
		return result;
	if (activePath != hellfireFallback) {
		result = load(hellfireFallback);
		if (result.has_value())
			return result;
	}
	if (retailFallback != nullptr)
		return load(retailFallback);
	return result;
}

/**
 * @brief Complete configuration for a town
 */
struct TownConfig {
	std::string name;
	/** @brief Stable town id. Each value maps to one town. 0 is Tristram. */
	uint8_t townId = TristramTownId;
	Point dminPosition = { 10, 10 };
	Point dmaxPosition = { 84, 84 };
	TownAssets assets;
	std::vector<TownSector> sectors;
	std::vector<TownEntryPoint> entries;
	std::vector<TownTrigger> triggers;
	/** When empty, the default towners.tsv NPCs are used. */
	std::vector<TownNpc> npcs;
	std::array<Point, NumTownPortalSlots> portalPositions = DefaultTristramPortalPositions;

	/**
	 * @brief Gets the spawn point for a given entry type and warp source
	 */
	Point GetEntryPoint(lvl_entry entry, int warpFrom = -1) const;
};

/**
 * @brief Registry for managing multiple town configurations
 */
class TownRegistry {
private:
	std::unordered_map<uint8_t, TownConfig> towns;
	std::optional<uint8_t> currentTownId;

public:
	/** @brief Registers or replaces the town stored at config.townId. */
	void RegisterTown(const TownConfig &config);
	const TownConfig &GetTown(uint8_t townId) const;
	TownConfig &GetTown(uint8_t townId);
	bool HasTown(uint8_t townId) const;
	void SetCurrentTown(uint8_t townId);
	const std::optional<uint8_t> &GetCurrentTown() const;
};

TownRegistry &GetTownRegistry();

/**
 * @brief Returns the current town config, or nullptr if no town is set / registered.
 */
const TownConfig *GetCurrentTownConfig();

/**
 * @brief Town used for DTYPE_TOWN tile loading (CEL/TIL/SOL/palette): current town if registered, else Tristram.
 */
const TownConfig &GetActiveTownConfigForTileLoad();

void InitializeTristram();

} // namespace devilution
