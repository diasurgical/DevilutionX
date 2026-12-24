/**
 * @file sanitarium.cpp
 *
 * What the Sanitarium mod does to the dungeon: the hospital ward, the visions of it and the preacher's cross.
 */
#include "sanitarium.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <utility>

#ifdef USE_SDL3
#include <SDL3/SDL_timer.h>
#else
#include <SDL.h>
#endif

#include "effects.h"
#include "engine/assets.hpp"
#include "engine/load_cel.hpp"
#include "engine/load_cl2.hpp"
#include "engine/load_file.hpp"
#include "engine/palette.h"
#include "engine/render/clx_render.hpp"
#include "engine/light_tables.hpp"
#include "engine/sound.h"
#include "headless_mode.hpp"
#include "inv.h"
#include "items.h"
#include "levels/dun_tile_data.hpp"
#include "levels/gendung.h"
#include "levels/tile_properties.hpp"
#include "lighting.h"
#include "minitext.h"
#include "multi.h"
#include "options.h"
#include "parse_sfx_id.hpp"
#include "player.h"
#include "quests.h"
#include "stores.h"
#include "utils/language.h"
#include "utils/palette_blending.hpp"
#include "utils/status_macros.hpp"
#include "utils/str_cat.hpp"

namespace devilution {

bool LightsHaveComeOn = false;

namespace {

constexpr int32_t CrossId = 1400003;            // CROSS_ID in tools/sanitarium_dungeon.py
constexpr int32_t StaffId = 1400004;            // STAFF_ID there
constexpr std::string_view ThiefName = "Pocket the Thief"; // THIEF there

enum class Folk : uint8_t {
	Patient,
	Orderly,
};

struct Step {
	int ticks;
	bool lit;
};
/** The tubes catch once, go out, then stay on while the doctor speaks; at the end they flicker out. */
constexpr std::array<Step, 6> LightSteps { { { 3, true }, { 11, false }, { 165, true }, { 3, false }, { 3, true }, { 2, false } } };

constexpr int CrumbleFall = 16; // ticks until the monster has fallen off
constexpr int CrumbleHold = 14;
constexpr int CrumbleReturn = 14;
constexpr int CrumblePause = 20 * 90; // at least this long between two of them

std::unique_ptr<std::byte[]> OtherCels; // the ward's tiles, or the cathedral's while the lights are on
std::array<SDL_Color, 256> DungeonPalette;
OptionalOwnedClxSpriteSheet PatientStand;
OptionalOwnedClxSpriteSheet PatientCower;
OptionalOwnedClxSpriteSheet OrderlyStand;
OptionalOwnedClxSpriteList BedSprites;

int Ticks;
int LightStep = -1; // index into LightSteps, -1 when nothing is going on
int LightStepTicks;
bool Lit;
bool SomebodyDied;
int TicksUntilLights;
std::array<Fixed26_6, MaxMonsters> LifeBefore;
std::array<int, MaxMonsters> CowerSince;

int CrumblingMonster = -1;
int CrumbleTicks;
int TicksUntilCrumble;

/** Visions must not disturb the game's own random numbers. */
uint32_t VisionRandom(uint32_t limit)
{
	static uint32_t state = SDL_GetTicks() | 1;
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return state % limit;
}

uint32_t Noise(uint32_t value)
{
	value = (value ^ 61) ^ (value >> 16);
	value *= 9;
	value ^= value >> 4;
	value *= 0x27D4EB2D;
	return value ^ (value >> 15);
}

void PlayModSound(std::string_view name)
{
	if (const auto sfx = ParseSfxId(name); sfx.has_value())
		PlaySFX(*sfx);
}

void StopModSound(std::string_view name)
{
	if (const auto sfx = ParseSfxId(name); sfx.has_value())
		StopSFX(*sfx);
}

bool CanHaveVision(const Monster &monster)
{
	return !monster.isInvalid && monster.hitPoints > Fixed26_6::fromInt(0)
	    && !monster.isPlayerMinion()
	    && (monster.flags & MFLAG_HIDDEN) == 0
	    && IsNoneOf(monster.mode, MonsterMode::Death, MonsterMode::Petrified)
	    && monster.talkMsg == TEXT_NONE
	    && monster.type().type != MT_DIABLO
	    && monster.activeForTicks != 0
	    && IsTileVisible(monster.position.tile)
	    && monster.position.tile.WalkingDistance(MyPlayer->position.tile) <= 8;
}

bool IsQuietMoment()
{
	return !qtextflag && !MyPlayer->hasNoLife() && MyPlayer->_pmode != PM_DEATH && MyPlayer->_pmode != PM_NEWLVL;
}

void ShowWorld(bool lit)
{
	if (Lit == lit)
		return;
	Lit = lit;
	std::swap(pDungeonCels, OtherCels);
	if (lit) {
		DungeonPalette = logical_palette;
		LoadPaletteAndInitBlending("levels\\ward\\lit.pal");
	} else if (!HeadlessMode) {
		logical_palette = DungeonPalette;
		GenerateBlendedLookupTable(logical_palette.data());
	}
	if (!HeadlessMode)
		UpdateSystemPalette(logical_palette);
	BrightLights = lit;
	MakeLightTable();
	ClearClxDrawCache();
	ChangeLightRadius(MyPlayer->lightId, lit ? 15 : MyPlayer->_pLightRad);
}

void StartLights()
{
	LightsHaveComeOn = true;
	SomebodyDied = false;
	LightStep = 0;
	LightStepTicks = 0;
	CrumblingMonster = -1;
	for (size_t i = 0; i < MaxMonsters; i++) {
		LifeBefore[i] = Monsters[i].hitPoints;
		CowerSince[i] = -1;
	}
	music_mute();
	PlayModSound("sanitarium_lights_on");
	ShowWorld(LightSteps[0].lit);
}

void ProcessLights()
{
	if (SomebodyDied) {
		StopVision();
		PlayModSound("sanitarium_lights_out");
		return;
	}
	for (size_t i = 0; i < ActiveMonsterCount; i++) {
		const unsigned id = ActiveMonsters[i];
		if (CowerSince[id] < 0 && Monsters[id].hitPoints < LifeBefore[id])
			CowerSince[id] = Ticks;
	}
	if (++LightStepTicks < LightSteps[LightStep].ticks)
		return;
	LightStepTicks = 0;
	if (++LightStep == static_cast<int>(LightSteps.size())) {
		StopVision();
		return;
	}
	ShowWorld(LightSteps[LightStep].lit);
	if (LightStep == 2)
		PlayModSound("text_sanitarium_1218"); // "Now, Max, don't get all excited..."
	if (LightStep == 3)
		PlayModSound("sanitarium_lights_out");
}

void PickCrumblingMonster()
{
	std::array<int, MaxMonsters> candidates;
	size_t count = 0;
	for (size_t i = 0; i < ActiveMonsterCount; i++) {
		if (CanHaveVision(Monsters[ActiveMonsters[i]]))
			candidates[count++] = static_cast<int>(ActiveMonsters[i]);
	}
	if (count == 0)
		return;
	CrumblingMonster = candidates[VisionRandom(static_cast<uint32_t>(count))];
	CrumbleTicks = 0;
	TicksUntilCrumble = CrumblePause + static_cast<int>(VisionRandom(20 * 60));
	PlayModSound("sanitarium_crumble");
}

Folk GetFolk(const Monster &monster)
{
	return Noise(static_cast<uint32_t>(monster.getId()) + 5) % 3 == 0 ? Folk::Orderly : Folk::Patient;
}

ClxSprite GetPerson(const Monster &monster)
{
	const auto direction = static_cast<size_t>(monster.direction);
	const auto id = static_cast<int>(monster.getId());
	if (GetFolk(monster) == Folk::Patient && Lit && CowerSince[id] >= 0) {
		const ClxSpriteList frames = (*PatientCower)[direction];
		return frames[std::min<size_t>((Ticks - CowerSince[id]) / 2, frames.numSprites() - 1)];
	}
	const ClxSpriteList frames = (GetFolk(monster) == Folk::Patient ? *PatientStand : *OrderlyStand)[direction];
	return frames[((Ticks / 3) + id * 5) % frames.numSprites()];
}

void DrawLit(const Surface &out, Point position, ClxSprite sprite, int lightTableIndex)
{
	if (lightTableIndex != 0)
		ClxDrawTRN(out, position, sprite, LightTables[lightTableIndex].data());
	else
		ClxDraw(out, position, sprite);
}

/** How much of the monster has fallen off, from 0 to 100. */
int GetCrumbleProgress()
{
	if (CrumbleTicks < CrumbleFall)
		return CrumbleTicks * 100 / CrumbleFall;
	const int back = CrumbleTicks - CrumbleFall - CrumbleHold;
	return back <= 0 ? 100 : std::max(0, 100 - (back * 100 / CrumbleReturn));
}

bool HasVisions()
{
	return PatientStand.has_value() && PatientCower.has_value() && OrderlyStand.has_value();
}

} // namespace

bool IsWardLevel()
{
	return leveltype == DTYPE_CATHEDRAL && currlevel == 1 && !setlevel && FindAsset("levels\\ward\\l1.cel").ok();
}

std::expected<void, std::string> LoadVisionGFX()
{
	FreeVisionGFX();
	if (HeadlessMode || leveltype == DTYPE_TOWN || gbIsMultiplayer || !FindAsset("monsters\\sanitarium\\patientn.cl2").ok())
		return {};
	constexpr uint16_t PersonWidth = 96;
	PatientStand = LoadCl2Sheet("monsters\\sanitarium\\patientn", PersonWidth);
	PatientCower = LoadCl2Sheet("monsters\\sanitarium\\patienth", PersonWidth);
	OrderlyStand = LoadCl2Sheet("monsters\\sanitarium\\orderlyn", PersonWidth);
	TicksUntilCrumble = 20 * 25 + static_cast<int>(VisionRandom(20 * 60));

	// The ward's tiles have the same layout as the cathedral's, so any of its levels can change into it
	if (leveltype == DTYPE_CATHEDRAL && !setlevel && currlevel >= 2 && currlevel <= 4) {
		ASSIGN_OR_RETURN(OtherCels, LoadFileInMemWithStatus("levels\\ward\\l1.cel"));
		SetDungeonMicros(OtherCels, MicroTileLen);
		ASSIGN_OR_RETURN(BedSprites, LoadCelWithStatus("levels\\ward\\bed", 128));
		TicksUntilLights = 60 + static_cast<int>(VisionRandom(300));
	}
	return {};
}

void FreeVisionGFX()
{
	if (LightStep >= 0) {
		music_unmute();
		StopModSound("sanitarium_lights_on");
	}
	LightStep = -1;
	Lit = false;
	BrightLights = false;
	CrumblingMonster = -1;
	OtherCels = nullptr;
	PatientStand = std::nullopt;
	PatientCower = std::nullopt;
	OrderlyStand = std::nullopt;
	BedSprites = std::nullopt;
}

void ProcessVisions()
{
	if (leveltype == DTYPE_TOWN || !HasVisions())
		return;
	Ticks++;
	if (LightStep >= 0) {
		ProcessLights();
		return;
	}
	if (CrumblingMonster >= 0) {
		const Monster &monster = Monsters[CrumblingMonster];
		if (++CrumbleTicks >= CrumbleFall + CrumbleHold + CrumbleReturn || monster.isInvalid || monster.hitPoints <= Fixed26_6::fromInt(0))
			CrumblingMonster = -1;
		return;
	}
	if (!*GetOptions().Gameplay.visions || !IsQuietMoment())
		return;

	if (!LightsHaveComeOn && OtherCels != nullptr) {
		size_t near = 0;
		for (size_t i = 0; i < ActiveMonsterCount; i++) {
			if (CanHaveVision(Monsters[ActiveMonsters[i]]))
				near++;
		}
		if (near >= 2 && --TicksUntilLights <= 0)
			StartLights();
		return;
	}
	// The first sight of the truth is the big one; those who missed it get the small ones further down
	if (!LightsHaveComeOn && currlevel <= 4)
		return;
	if (TicksUntilCrumble > 0)
		TicksUntilCrumble--;
	else
		PickCrumblingMonster();
}

void StopVision()
{
	CrumblingMonster = -1;
	if (LightStep < 0)
		return;
	LightStep = -1;
	ShowWorld(false);
	StopModSound("sanitarium_lights_on");
	if (const auto voice = ParseSfxId("text_sanitarium_1218"); voice.has_value() && effect_is_playing(*voice))
		stream_stop();
	music_unmute();
}

bool AreMonstersFrozen()
{
	return LightStep >= 0;
}

void VisionMonsterKilled()
{
	if (LightStep >= 0)
		SomebodyDied = true;
}

std::optional<ClxSprite> GetVisionSprite(const Monster &monster)
{
	if (!Lit || monster.isPlayerMinion() || monster.mode == MonsterMode::Death)
		return std::nullopt;
	return GetPerson(monster);
}

std::string_view GetVisionName(const Monster &monster)
{
	if (!Lit || monster.isPlayerMinion() || monster.mode == MonsterMode::Death)
		return {};
	return GetFolk(monster) == Folk::Patient ? _("Patient") : _("Orderly");
}

std::optional<ClxSprite> GetVisionSprite(const Object &object)
{
	if (!Lit || object._otype != OBJ_SARC || !BedSprites.has_value())
		return std::nullopt;
	const ClxSpriteList frames = *BedSprites;
	return frames[std::clamp<int>(object._oAnimFrame - 1, 0, static_cast<int>(frames.numSprites()) - 1)];
}

bool DrawCrumblingMonster(const Surface &out, Point tileCenter, const Monster &monster, int lightTableIndex)
{
	if (static_cast<int>(monster.getId()) != CrumblingMonster || !HasVisions())
		return false;

	const ClxSprite shell = monster.animInfo.currentSprite();
	const ClxSprite person = GetPerson(monster);
	const Point shellPosition = tileCenter + monster.getRenderingOffset(shell);
	const Point personPosition = tileCenter + monster.getRenderingOffset(person);
	const int progress = GetCrumbleProgress();
	const int edge = tileCenter.y - 88 + (progress * 112 / 100);
	const int left = std::min(shellPosition.x, personPosition.x);
	const int right = std::max(shellPosition.x + static_cast<int>(shell.width()), personPosition.x + static_cast<int>(person.width()));

	static const std::array<uint8_t, 256> Glow = [] {
		std::array<uint8_t, 256> table;
		table.fill(PAL16_GRAY + 1);
		return table;
	}();

	// Narrow columns, each cut at its own height: the person above the edge, the monster still below it
	constexpr int Column = 2;
	for (int x = left; x < right; x += Column) {
		if (x < 0 || x + Column > out.w())
			continue;
		const uint32_t noise = Noise(static_cast<uint32_t>((x - left) / 4)) % 15 + Noise(static_cast<uint32_t>(x - left) + 999) % 4;
		const int cut = std::clamp(edge - static_cast<int>(noise), 0, out.h());
		if (cut > 0)
			DrawLit(out.subregion(x, 0, Column, cut), personPosition - Displacement { x, 0 }, person, lightTableIndex);
		if (cut < out.h())
			DrawLit(out.subregion(x, cut, Column, out.h() - cut), shellPosition - Displacement { x, cut }, shell, lightTableIndex);
		if (progress > 0 && progress < 100 && cut > 0 && cut < out.h())
			ClxDrawTRN(out.subregion(x, cut - 1, Column, 2), shellPosition - Displacement { x, cut - 1 }, shell, Glow.data());
	}

	// Flakes of the monster on their way down
	if (progress > 0 && progress < 100) {
		for (uint32_t i = 0; i < 70; i++) {
			const uint32_t random = Noise(i * 131 + static_cast<uint32_t>(CrumbleTicks / 2) * 7919);
			const int fromX = shellPosition.x + static_cast<int>(random % shell.width());
			const int fromY = edge - 4 - static_cast<int>((random >> 8) % 34);
			const int x = fromX + static_cast<int>((random >> 14) % 15) - 7;
			const int y = std::min(fromY + 8 + static_cast<int>((random >> 18) % 34) + (CrumbleTicks % 2) * 3, tileCenter.y - 6);
			if (x < 0 || y < 0 || x + 2 > out.w() || y + 2 > out.h())
				continue;
			DrawLit(out.subregion(x, y, 2, 2), shellPosition - Displacement { fromX, fromY }, shell, lightTableIndex);
		}
	}
	return true;
}

std::optional<_item_indexes> GetModItem(int32_t mappingId)
{
	const auto it = ItemMappingIdsToIndices.find(mappingId);
	if (it == ItemMappingIdsToIndices.end())
		return std::nullopt;
	return static_cast<_item_indexes>(it->second);
}

std::optional<_unique_items> GetModUniqueItem(int32_t mappingId)
{
	const auto it = UniqueItemMappingIdsToIndices.find(mappingId);
	if (it == UniqueItemMappingIdsToIndices.end())
		return std::nullopt;
	return static_cast<_unique_items>(it->second);
}

UniqueMonsterType GetCrossThief()
{
	for (size_t i = 0; i < UniqueMonstersData.size(); i++) {
		if (UniqueMonstersData[i].mName == ThiefName)
			return static_cast<UniqueMonsterType>(i);
	}
	return UniqueMonsterType::None;
}

void DropCross(Point position)
{
	const std::optional<_item_indexes> cross = GetModItem(CrossId);
	if (!cross)
		return;
	const std::optional<Point> spot = FindClosestValidPosition(ItemSpaceOk, position, 1, 10);
	SpawnRewardItem(*cross, spot.value_or(position), false);
}

bool IsStolenCross(_item_indexes item)
{
	return GetModItem(CrossId) == item;
}

void UpdateCrossQuest()
{
	Quest &quest = Quests[Q_CROSS];
	const std::optional<_item_indexes> cross = GetModItem(CrossId);
	if (!cross || IsNoneOf(quest._qactive, QUEST_INIT, QUEST_ACTIVE) || quest._qvar1 == QS_CROSS_RETURNED)
		return;
	const bool carried = HasInventoryItemWithId(*MyPlayer, *cross);
	if (carried && quest._qactive == QUEST_INIT) {
		quest._qactive = QUEST_ACTIVE;
		quest._qlog = true;
	}
	quest._qvar1 = carried ? QS_CROSS_FOUND : QS_CROSS_MISSING;
}

void OnTalkerAnswer(_speech_id answer, Point talker)
{
	Quest &quest = Quests[Q_CROSS];
	const std::optional<_item_indexes> cross = GetModItem(CrossId);
	if (!cross)
		return;
	const auto is = [answer](std::string_view id) { return ParseSpeechId(id).value_or(TEXT_NONE) == answer; };
	if (is("TEXT_SANITARIUM_1113") && quest._qactive == QUEST_INIT) {
		quest._qactive = QUEST_ACTIVE;
		quest._qlog = true;
		UpdateCrossQuest();
	} else if (is("TEXT_SANITARIUM_1130") && quest._qactive == QUEST_ACTIVE && quest._qvar1 == QS_CROSS_FOUND) {
		if (RemoveInventoryItemById(*MyPlayer, *cross))
			quest._qvar1 = QS_CROSS_RETURNED;
	} else if (is("TEXT_SANITARIUM_1133") && quest._qactive == QUEST_ACTIVE && quest._qvar1 == QS_CROSS_RETURNED) {
		quest._qactive = QUEST_DONE;
		if (const std::optional<_unique_items> staff = GetModUniqueItem(StaffId); staff) {
			if (Item *item = SpawnUnique(*staff, talker + Direction::South, std::nullopt, false); item != nullptr)
				item->_iIdentified = true;
		}
	}
}

#ifdef _DEBUG
void DebugLightsOn()
{
	if (OtherCels != nullptr && LightStep < 0)
		StartLights();
}

std::string DebugWhere()
{
	std::string result = StrCat("seen=", LightsHaveComeOn ? 1 : 0, " step=", LightStep, " crumbling=", CrumblingMonster, " monsters=", ActiveMonsterCount);
	for (size_t i = 0; i < ActiveMonsterCount; i++) {
		const Monster &monster = Monsters[ActiveMonsters[i]];
		if (monster.isUnique() && monster.uniqueType == GetCrossThief())
			StrAppend(result, " thief=", monster.position.tile.x, ",", monster.position.tile.y);
	}
	for (int i = 0; i < ActiveObjectCount; i++) {
		const Object &object = Objects[ActiveObjects[i]];
		if (object._otype == OBJ_SARC)
			StrAppend(result, " bed=", object.position.x, ",", object.position.y);
	}
	for (int i = 0; i < ActiveItemCount; i++) {
		const Item &item = Items[ActiveItems[i]];
		StrAppend(result, " item=", item.position.x, ",", item.position.y, ":", std::string_view(item._iName));
	}
	return result;
}

void DebugCrumble()
{
	if (LightStep < 0)
		PickCrumblingMonster();
}
#endif

} // namespace devilution
