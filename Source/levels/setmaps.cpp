#include "levels/setmaps.h"

#include <cstdint>
#include <expected>
#include <vector>

#ifdef _DEBUG
#include "debug.h"
#endif
#include "engine/load_file.hpp"
#include "engine/palette.h"
#include "engine/random.hpp"
#include "levels/drlg_l1.h"
#include "levels/drlg_l2.h"
#include "levels/drlg_l3.h"
#include "levels/drlg_l4.h"
#include "levels/gendung.h"
#include "levels/trigs.h"
#include "monster.h"
#include "msg.h"
#include "objects.h"
#include "quests.h"
#include "tables/monstdat.h"
#include "tables/objdat.h"
#include "utils/endian_swap.hpp"
#include "utils/language.h"
#include "utils/status_macros.hpp"

namespace devilution {

/** Maps from quest level to quest level names. */
const char *const QuestLevelNames[] = {
	"",
	N_("Skeleton King's Lair"),
	N_("Chamber of Bone"),
	N_("Jeddah's Pumpkin Patch"),
	N_("Poisoned Water Supply"),
	N_("Archbishop Lazarus' Lair"),
	N_("Church Arena"),
	N_("Hell Arena"),
	N_("Circle of Life Arena"),
};

namespace {

void AddSKingObjs()
{
	constexpr WorldTileRectangle SmallSecretRoom { { 20, 7 }, { 3, 3 } };
	ObjectAtPosition({ 64, 34 }).InitializeLoadedObject(SmallSecretRoom, 1);

	constexpr WorldTileRectangle Gate { { 20, 14 }, { 1, 2 } };
	ObjectAtPosition({ 64, 59 }).InitializeLoadedObject(Gate, 2);

	constexpr WorldTileRectangle LargeSecretRoom { { 8, 1 }, { 7, 10 } };
	ObjectAtPosition({ 27, 37 }).InitializeLoadedObject(LargeSecretRoom, 3);
	ObjectAtPosition({ 46, 35 }).InitializeLoadedObject(LargeSecretRoom, 3);
	ObjectAtPosition({ 49, 53 }).InitializeLoadedObject(LargeSecretRoom, 3);
	ObjectAtPosition({ 27, 53 }).InitializeLoadedObject(LargeSecretRoom, 3);
}

void AddSChamObjs()
{
	ObjectAtPosition({ 37, 30 }).InitializeLoadedObject({ { 17, 0 }, { 4, 5 } }, 1);
	ObjectAtPosition({ 37, 46 }).InitializeLoadedObject({ { 13, 0 }, { 3, 5 } }, 2);
}

void AddVileObjs()
{
	ObjectAtPosition({ 26, 45 }).InitializeLoadedObject({ { 1, 1 }, { 8, 9 } }, 1);
	ObjectAtPosition({ 45, 46 }).InitializeLoadedObject({ { 11, 1 }, { 9, 9 } }, 2);
	ObjectAtPosition({ 35, 36 }).InitializeLoadedObject({ { 7, 11 }, { 6, 7 } }, 3);
}

void SetMapTransparency(const char *path)
{
	auto dunData = LoadFileInMem<uint16_t>(path);
	LoadTransparency(dunData.get());
}

std::expected<void, std::string> LoadCustomMap(const char *path, Point viewPosition)
{
	switch (setlvltype) {
	case DTYPE_CATHEDRAL:
	case DTYPE_CRYPT:
		RETURN_IF_ERROR(LoadL1Dungeon(path, viewPosition));
		break;
	case DTYPE_CATACOMBS:
		RETURN_IF_ERROR(LoadL2Dungeon(path, viewPosition));
		break;
	case DTYPE_CAVES:
	case DTYPE_NEST:
		RETURN_IF_ERROR(LoadL3Dungeon(path, viewPosition));
		break;
	case DTYPE_HELL:
		RETURN_IF_ERROR(LoadL4Dungeon(path, viewPosition));
		break;
	case DTYPE_TOWN:
	case DTYPE_NONE:
		break;
	}
	LoadRndLvlPal(setlvltype);
	return {};
}

std::expected<void, std::string> LoadArenaMap(const char *path, Point viewPosition, Point exitTrigger)
{
	RETURN_IF_ERROR(LoadCustomMap(path, viewPosition));
	trigflag = false;
	numtrigs = 1;
	trigs[0].position = exitTrigger;
	trigs[0]._tmsg = WM_DIABRTNLVL;
	return {};
}

/** Written by tools/pumpkin.py: size, positions, crows, then a layer of pieces and one of darkness. */
std::expected<void, std::string> LoadPumpkinPatch()
{
	const auto data = LoadFileInMem<uint16_t>("levels\\pumpkin\\patch.map");
	const uint16_t *next = data.get();
	const auto readNumber = [&next]() { return static_cast<int>(Swap16LE(*next++)); };
	const auto readPosition = [&readNumber]() {
		const int x = readNumber();
		const int y = readNumber();
		return Point(0, 0).megaToWorld() + Displacement { x, y };
	};
	const int width = readNumber();
	const int height = readNumber();
	const WorldTileSize size(static_cast<WorldTileCoord>(width), static_cast<WorldTileCoord>(height));
	const Point entry = readPosition();
	const Point exit = readPosition();
	const Point jeddah = readPosition();
	const Point scarecrow = readPosition();
	std::vector<Point> crows(readNumber());
	for (Point &crow : crows)
		crow = readPosition();

	PlacePaintedMap(next, next + (width * height), size);
	ViewPosition = entry;
	trigflag = false;
	numtrigs = 1;
	trigs[0].position = exit;
	trigs[0]._tmsg = WM_DIABRTNLVL;

	constexpr uint16_t EmptyMap[2] = { 0, 0 };
	RETURN_IF_ERROR(SetMapObjects(EmptyMap, 0, 0));      // forgets the objects of the level we came from
	RETURN_IF_ERROR(SetMapMonsters(EmptyMap, { 0, 0 })); // reserves the golems
	// The types are always the same, in the same order: the remains on the ground refer to them by number
	ASSIGN_OR_RETURN(const size_t ghostType, AddMonsterType(GetModMonsterId("MT_SANITARIUM_JEDDAH"), PLACE_SPECIAL));
	if (Quests[Q_JEDDAH]._qactive != QUEST_DONE)
		AddMonster(jeddah, Direction::South, ghostType, true);
	ASSIGN_OR_RETURN(const size_t scarecrowType, AddMonsterType(GetModMonsterId("MT_SANITARIUM_SCARECROW"), PLACE_SPECIAL));
	AddMonster(scarecrow, Direction::South, scarecrowType, true);
	ASSIGN_OR_RETURN(const size_t crowType, AddMonsterType(GetModMonsterId("MT_SANITARIUM_CROW"), PLACE_SPECIAL));
	for (const Point crow : crows)
		AddMonster(crow, static_cast<Direction>(GenerateRnd(8)), crowType, true);

	LoadPaletteAndInitBlending("levels\\pumpkin\\patch.pal");
	return {};
}

} // namespace

std::expected<void, std::string> LoadSetMap()
{
	switch (setlvlnum) {
	case SL_SKELKING:
		if (Quests[Q_SKELKING]._qactive == QUEST_INIT) {
			Quests[Q_SKELKING]._qactive = QUEST_ACTIVE;
			Quests[Q_SKELKING]._qvar1 = 1;
			NetSendCmdQuest(true, Quests[Q_SKELKING]);
		}
		LoadPreL1Dungeon("levels\\l1data\\sklkng1.dun");
		RETURN_IF_ERROR(LoadL1Dungeon("levels\\l1data\\sklkng2.dun", { 83, 44 }));
		SetMapTransparency("levels\\l1data\\sklkngt.dun");
		LoadPaletteAndInitBlending("levels\\l1data\\l1_2.pal");
		AddSKingObjs();
		InitSKingTriggers();
		break;
	case SL_BONECHAMB:
		LoadPreL2Dungeon("levels\\l2data\\bonecha2.dun");
		RETURN_IF_ERROR(LoadL2Dungeon("levels\\l2data\\bonecha1.dun", { 70, 40 }));
		SetMapTransparency("levels\\l2data\\bonechat.dun");
		LoadPaletteAndInitBlending("levels\\l2data\\l2_2.pal");
		AddSChamObjs();
		InitSChambTriggers();
		break;
	case SL_MAZE:
		RETURN_IF_ERROR(LoadPumpkinPatch());
		break;
	case SL_POISONWATER:
		if (Quests[Q_PWATER]._qactive == QUEST_INIT)
			Quests[Q_PWATER]._qactive = QUEST_ACTIVE;
		RETURN_IF_ERROR(LoadL3Dungeon("levels\\l3data\\foulwatr.dun", { 31, 83 }));
		LoadPaletteAndInitBlending("levels\\l3data\\l3pfoul.pal");
		InitPWaterTriggers();
		break;
	case SL_VILEBETRAYER:
		if (Quests[Q_BETRAYER]._qactive == QUEST_DONE) {
			Quests[Q_BETRAYER]._qvar2 = 4;
		} else if (Quests[Q_BETRAYER]._qactive == QUEST_ACTIVE) {
			Quests[Q_BETRAYER]._qvar2 = 3;
		}
		LoadPreL1Dungeon("levels\\l1data\\vile1.dun");
		RETURN_IF_ERROR(LoadL1Dungeon("levels\\l1data\\vile2.dun", { 35, 36 }));
		SetMapTransparency("levels\\l1data\\vile1.dun");
		LoadPaletteAndInitBlending("levels\\l1data\\l1_2.pal");
		AddVileObjs();
		InitNoTriggers();
		break;
	case SL_ARENA_CHURCH:
		RETURN_IF_ERROR(LoadArenaMap("arena\\church.dun", { 29, 22 }, { 28, 20 }));
		break;
	case SL_ARENA_HELL:
		RETURN_IF_ERROR(LoadArenaMap("arena\\hell.dun", { 34, 26 }, { 33, 26 }));
		break;
	case SL_ARENA_CIRCLE_OF_LIFE:
		RETURN_IF_ERROR(LoadArenaMap("arena\\circle_of_death.dun", { 30, 26 }, { 29, 26 }));
		break;
	case SL_NONE:
#ifdef _DEBUG
		RETURN_IF_ERROR(LoadCustomMap(TestMapPath.c_str(), ViewPosition));
		InitNoTriggers();
#endif
		break;
	}
	return {};
}

} // namespace devilution
