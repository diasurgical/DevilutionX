/**
 * @file towners.h
 *
 * Interface of functionality for loading and spawning towners.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "engine/clx_sprite.hpp"
#include "items.h"
#include "levels/dun_tile.hpp"
#include "player.h"
#include "quests.h"
#include "utils/attributes.h"

namespace devilution {

struct TalkerTopic;

enum _talker_id : uint8_t {
	TOWN_SMITH,
	TOWN_HEALER,
	TOWN_DEADGUY,
	TOWN_TAVERN,
	TOWN_STORY,
	TOWN_DRUNK,
	TOWN_WITCH,
	TOWN_BMAID,
	TOWN_PEGBOY,
	TOWN_COW,
	TOWN_FARMER,
	TOWN_GIRL,
	TOWN_COWFARM,
	/** Generic NPC without store or quests: cycles through its gossipTexts. */
	TOWN_TALKER,
	/** Decoration that occupies its tile but can't be pointed at. */
	TOWN_SCENERY,
	/** Flat decoration drawn on the floor, below everything else; doesn't occupy its tile. */
	TOWN_GROUND,
	// Note: Enum values are parsed from TSV using magic_enum
	// The actual count is determined dynamically from TSV data
};

// Runtime mappings built from TSV data
extern DVL_API_FOR_TEST std::unordered_map<_talker_id, std::string> TownerLongNames; // Maps towner type enum to display name
extern const std::unordered_map<_talker_id, const char *> TownerShortNames;          // Maps towner type enum to Lua/mod short name

struct TownConfig;
struct TownerDataEntry;

/**
 * @brief Parses a role name ("healer", "smith", "storyteller", ...) used by town NPC definitions.
 * @return The matching towner type, or nullopt for an unknown role.
 */
std::optional<_talker_id> ParseTownerRole(std::string_view role);

/**
 * @brief Maps a mod/Lua short name (e.g. "farnham") to the role string used in town NPC definitions (e.g. "drunk").
 */
std::optional<std::string_view> RoleNameForShortName(std::string_view shortName);

/**
 * @brief Builds the list of towner entries to spawn for a town.
 *
 * Returns the default towners.tsv entries when `config` is null or defines no NPCs. Otherwise returns one
 * entry per NPC definition, based on the first TSV entry of the NPC's role with the provided fields applied.
 * Unknown roles and unknown gossip ids are logged and skipped.
 */
std::vector<TownerDataEntry> ResolveTownerEntries(const TownConfig *config);

/**
 * @brief Translated menu name ("Talk to ...") of the towner with this role, or the towners.tsv default if not spawned.
 */
std::string_view GetTownerShortName(_talker_id type);

/**
 * @brief Translated full name of the spawned towner with this role, or the role's default long name if not spawned.
 */
std::string_view GetTownerFullName(_talker_id type);

/**
 * @brief Remembers which towner (index into Towners) the player is talking to, or clears it.
 */
void SetTalkingTowner(std::optional<size_t> index);

struct Towner {
	OptionalOwnedClxSpriteList ownedAnim;
	OptionalClxSpriteList anim;
	/** Specifies the animation frame sequence. */
	std::span<const uint8_t> animOrder;
	void (*talk)(Player &player, Towner &towner);

	std::string_view name;
	/** Name used in menus such as "Talk to ..."; same as `name` when the data has no short name. */
	std::string_view shortName;

	/** Tile position of NPC */
	Point position;
	/** Randomly chosen topic for discussion (picked when loading into town) */
	_speech_id gossip;
	uint16_t _tAnimWidth;
	/** Tick length of each frame in the current animation */
	int16_t _tAnimDelay;
	/** Increases by one each game tick, counting how close we are to _pAnimDelay */
	int16_t _tAnimCnt;
	/** Number of frames in current animation */
	uint8_t _tAnimLen;
	/** Current frame of animation. */
	uint8_t _tAnimFrame;
	uint8_t _tAnimFrameCnt;
	_talker_id _ttype;

	[[nodiscard]] ClxSprite currentSprite() const
	{
		return (*anim)[_tAnimFrame];
	}
	[[nodiscard]] Displacement getRenderingOffset() const
	{
		return { -CalculateSpriteTileCenterX(_tAnimWidth), 0 };
	}
};

extern DVL_API_FOR_TEST std::vector<Towner> Towners;

/**
 * @brief Returns the number of unique towner types found in TSV data.
 * This is dynamically determined from the loaded towner data.
 */
size_t GetNumTownerTypes();

/**
 * @brief Returns the number of towner instances (actual spawned towners).
 * This is dynamically determined from the loaded towner data.
 */
size_t GetNumTowners();

bool IsTownerPresent(_talker_id npc);
/**
 * @brief Maps from a _talker_id value to a pointer to the Towner object, if they have been initialised
 * @param type enum constant identifying the towner
 * @return Pointer to the Towner or nullptr if they are not available
 */
Towner *GetTowner(_talker_id type);

/**
 * @brief Like GetTowner, but prefers the towner the player is currently talking to when it has this role.
 */
Towner *GetTalkingTowner(_talker_id type);

void InitTowners();
/** @brief Whether the cursor and controller may target this towner. */
inline bool IsTownerSelectable(const Towner &towner)
{
	return towner._ttype != TOWN_SCENERY && towner._ttype != TOWN_GROUND;
}
/** @brief Short name of the TOWN_TALKER the hero is speaking with. */
std::string GetTalkingTalkerName();
Point GetTalkingTalkerPosition();
/** @brief What the hero can currently say to that talker. */
std::vector<const TalkerTopic *> GetTalkerTopics();
/** @brief The topic's question, with {name} replaced by the hero's name. */
std::string GetTalkerQuestion(const TalkerTopic &topic);
void MarkTalkerAnswerHeard(_speech_id answer);
void FreeTownerGFX();
void ProcessTowners();
void TalkToTowner(Player &player, int t);

void UpdateGirlAnimAfterQuestComplete();
void UpdateCowFarmerAnimAfterQuestComplete();

#ifdef _DEBUG
bool DebugTalkToTowner(_talker_id type);
#endif

} // namespace devilution
