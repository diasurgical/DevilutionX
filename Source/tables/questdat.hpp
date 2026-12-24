#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "engine/point.hpp"
#include "levels/gendung_defs.hpp"
#include "tables/textdat.h"
#include "utils/attributes.h"

namespace devilution {

#define MAXQUESTS 24

/** States of the mushroom quest */
enum {
	QS_INIT,
	QS_TOMESPAWNED,
	QS_TOMEGIVEN,
	QS_MUSHSPAWNED,
	QS_MUSHPICKED,
	QS_MUSHGIVEN,
	QS_BRAINSPAWNED,
	QS_BRAINGIVEN,
};

/** @brief States of the gharbad the week quest for multiplayer sync */
enum {
	QS_GHARBAD_INIT,
	QS_GHARBAD_FIRST_ITEM_READY,
	QS_GHARBAD_FIRST_ITEM_SPAWNED,
	QS_GHARBAD_SECOND_ITEM_NEARLY_DONE,
	QS_GHARBAD_SECOND_ITEM_READY,
	QS_GHARBAD_ATTACKING,
};

/** @brief States of Zhar the Mad quest for multiplayer sync */
enum {
	QS_ZHAR_INIT,
	QS_ZHAR_ITEM_SPAWNED,
	QS_ZHAR_ANGRY,
	QS_ZHAR_ATTACKING,
};

/** @brief States of the Warlord of Blood quest */
enum {
	QS_WARLORD_INIT,
	QS_WARLORD_STEELTOME_READ,
	QS_WARLORD_TALKING,
	/** @brief State only added for multiplayer quests. Doesn't affect vanilla compatibility. */
	QS_WARLORD_ATTACKING,
};

/** @brief States of Lachdanan quest for multiplayer sync */
enum {
	QS_VEIL_INIT,
	QS_VEIL_EARLY_RETURN,
	QS_VEIL_ITEM_SPAWNED,
};

enum quest_state : uint8_t {
	QUEST_NOTAVAIL, // quest did not spawn this game
	QUEST_INIT,     // quest has spawned, waiting to trigger
	QUEST_ACTIVE,   // quest is currently in progress
	QUEST_DONE,     // quest log closed and finished
	QUEST_HIVE_TEASE1 = 7,
	QUEST_HIVE_TEASE2,
	QUEST_HIVE_ACTIVE,
	QUEST_HIVE_DONE,
	QUEST_INVALID = 0xFF,
};

enum quest_id : int8_t {
	Q_ROCK,
	Q_MUSHROOM,
	Q_GARBUD,
	Q_ZHAR,
	Q_VEIL,
	Q_DIABLO,
	Q_BUTCHER,
	Q_LTBANNER,
	Q_BLIND,
	Q_BLOOD,
	Q_ANVIL,
	Q_WARLORD,
	Q_SKELKING,
	Q_PWATER,
	Q_SCHAMB,
	Q_BETRAYER,
	Q_GRAVE,
	Q_FARMER,
	Q_GIRL,
	Q_TRADER,
	Q_DEFILER,
	Q_NAKRUL,
	Q_CORNSTN,
	Q_JERSEY,
	/** Jeddah's head: the mod uses the slot of a quest that was never made. */
	Q_JEDDAH = Q_TRADER,
	/** The preacher's golden cross: takes the slot of a Hellfire quest. */
	Q_CROSS = Q_GIRL,
	Q_INVALID = -1,
};

struct Quest {
	quest_id _qidx;
	quest_state _qactive;
	uint8_t _qlevel;
	Point position;
	dungeon_type _qlvltype;
	_setlevels _qslvl;
	bool _qlog;
	_speech_id _qmsg;
	uint8_t _qvar1;
	uint8_t _qvar2;

	bool IsAvailable() const;
};

struct QuestData {
	uint8_t _qdlvl;
	int8_t _qdmultlvl;
	dungeon_type _qlvlt;
	int8_t questBookOrder;
	uint8_t _qdrnd;
	_setlevels _qslvl;
	bool isSinglePlayerOnly;
	_speech_id _qdmsg;
	std::string _qlstr;
};

extern DVL_API_FOR_TEST Quest Quests[MAXQUESTS];
extern Point ReturnLvlPosition;
extern dungeon_type ReturnLevelType;
extern int ReturnLevel;

bool UseMultiplayerQuests();

/* rdata */
extern std::vector<QuestData> QuestsData;

void LoadQuestData();

} // namespace devilution
