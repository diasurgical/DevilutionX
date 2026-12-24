/**
 * @file townerdat.hpp
 *
 * Interface for loading towner data from TSV files.
 */
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/direction.hpp"
#include "levels/gendung.h"
#include "tables/objdat.h"
#include "tables/textdat.h"
#include "towners.h"
#include "utils/attributes.h"

namespace devilution {

/**
 * @brief Data for a single towner entry loaded from TSV.
 */
struct TownerDataEntry {
	_talker_id type; // Parsed from TSV using magic_enum
	std::string name;
	/** Name used in menus such as "Talk to ..."; empty means use `name`. */
	std::string shortName;
	Point position;
	Direction direction;
	uint16_t animWidth;
	std::string animPath;
	uint8_t animFrames;
	int16_t animDelay;
	std::vector<_speech_id> gossipTexts;
	std::vector<uint8_t> animOrder;
};

/** @brief Optional condition of a mod row, written as e.g. `Q_PWATER:QUEST_DONE`. */
struct QuestCondition {
	std::optional<quest_id> quest;
	quest_state state = QUEST_DONE;
	/** Optional third part: the quest's own progress counter. */
	std::optional<uint8_t> progress;

	[[nodiscard]] bool isMet() const;
};

/**
 * @brief What a TOWN_TALKER says once the hero has been to dungeon level `minLevel` or deeper.
 *
 * The row with the highest reached minLevel applies, a later row winning a tie. A row without texts
 * removes the talker from town; TOWN_SCENERY uses `-` to be shown. Talkers without any row always use their gossip texts.
 */
struct TalkerStage {
	std::string shortName;
	uint8_t minLevel;
	QuestCondition condition;
	bool present;
	std::vector<_speech_id> texts;
};

/** Loaded from the optional txtdata/towners/talker_stages.tsv. */
extern std::vector<TalkerStage> TalkerStages;

/** @brief Lines heard (not shown in a text box) when entering town, picked by the same level rule. */
struct TownThought {
	uint8_t minLevel;
	std::vector<_speech_id> texts;
};

/**
 * @brief Something the hero can say to a TOWN_TALKER, and the voiced answer.
 *
 * Offered while the deepest dungeon level visited is within minLevel-maxLevel. A topic with
 * `requires` only shows up after that answer has been heard during the current visit to town.
 */
struct TalkerTopic {
	std::string shortName;
	uint8_t minLevel;
	uint8_t maxLevel;
	QuestCondition condition;
	std::string question;
	_speech_id answer;
	_speech_id requires_;
};

/** Loaded from the optional txtdata/towners/talker_topics.tsv. */
extern std::vector<TalkerTopic> TalkerTopics;

/** Loaded from the optional txtdata/towners/town_thoughts.tsv. */
extern std::vector<TownThought> TownThoughts;

/** Contains the data for all towners loaded from TSV. */
extern DVL_API_FOR_TEST std::vector<TownerDataEntry> TownersDataEntries;

/** Contains the quest dialog table loaded from TSV. Indexed by [towner_type][quest_id]. */
extern std::unordered_map<_talker_id, std::array<_speech_id, MAXQUESTS>> TownerQuestDialogTable;

/**
 * @brief Loads towner data from TSV files.
 *
 * This function loads data from:
 * - txtdata/towners/towners.tsv - Main towner definitions
 * - txtdata/towners/quest_dialog.tsv - Quest dialog mappings
 */
void LoadTownerData();

/**
 * @brief Gets the quest dialog speech ID for a towner and quest combination.
 * @param type The towner type
 * @param quest The quest ID
 * @return The speech ID for the dialog, or TEXT_NONE if not available
 */
_speech_id GetTownerQuestDialog(_talker_id type, quest_id quest);

/**
 * @brief Sets the quest dialog speech ID for a towner and quest combination.
 * @param type The towner type
 * @param quest The quest ID
 * @param speech The speech ID to set
 */
void SetTownerQuestDialog(_talker_id type, quest_id quest, _speech_id speech);

} // namespace devilution
