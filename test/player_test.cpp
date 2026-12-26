#include "player_test.h"

#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "cursor.h"
#include "engine/assets.hpp"
#include "game_mode.hpp"
#include "init.hpp"
#include "levels/dun_tile_data.hpp"
#include "monster.h"
#include "options.h"
#include "tables/playerdat.hpp"
#include "utils/fixed_point.hpp"

using namespace devilution;

namespace devilution {
extern bool TestPlayerDoGotHit(Player &player);
extern void TestPlayerUpdateRunOutsideCombatCooldown(Player &player);
extern int8_t TestPlayerWalkAnimationSkippedFrames(const Player &player, Direction dir, bool pmWillBeCalled);
} // namespace devilution

namespace {

class RunOutsideCombat : public testing::Test {
protected:
	void SetUp() override
	{
		MyPlayer = &player_;
		leveltype = DTYPE_CATHEDRAL;
		gbIsMultiplayer = false;
		sgGameInitInfo.bRunInTown = 0;
		sgGameInitInfo.nTickRate = 20;
		GetOptions().Gameplay.runOutsideCombat.SetValue(true);
		player_.position.tile = { 50, 50 };
		player_.destAction = ACTION_NONE;
		player_._pLightRad = 10;
		ActiveMonsterCount = 0;
		monster_ = {};
	}

	void TearDown() override
	{
		for (auto it = originalTileFlags_.rbegin(); it != originalTileFlags_.rend(); ++it) {
			const auto &[position, flags] = *it;
			dFlags[position.x][position.y] = flags;
		}
		monster_ = std::move(originalMonster_);
		ActiveMonsters[0] = originalActiveMonster_;
		ActiveMonsterCount = originalActiveCount_;
		GetOptions().Gameplay.runOutsideCombat.SetValue(originalEnabled_);
		sgGameInitInfo.bRunInTown = originalRunInTown_;
		sgGameInitInfo.nTickRate = originalTickRate_;
		gbIsMultiplayer = originalMultiplayer_;
		leveltype = originalLevelType_;
		MyPlayer = originalPlayer_;
	}

	void SetTileFlags(WorldTilePosition position, DungeonFlag flags)
	{
		auto &tileFlags = dFlags[position.x][position.y];
		originalTileFlags_.emplace_back(position, tileFlags);
		tileFlags = flags;
	}

	void AddMonster(WorldTilePosition position, bool lit = true)
	{
		ActiveMonsters[0] = MonsterIndex;
		ActiveMonsterCount = 1;
		monster_.position.tile = position;
		monster_.position.future = position;
		monster_.hitPoints = Fixed26_6::fromInt(10);
		monster_.mode = MonsterMode::Stand;
		SetTileFlags(position, lit ? DungeonFlag::Lit | DungeonFlag::Visible : DungeonFlag::Visible);
	}

	void UpdateCooldown()
	{
		TestPlayerUpdateRunOutsideCombatCooldown(player_);
	}

	int8_t SkippedFrames(Direction dir = Direction::SouthEast, bool pmWillBeCalled = false)
	{
		return TestPlayerWalkAnimationSkippedFrames(player_, dir, pmWillBeCalled);
	}

	static constexpr unsigned MonsterIndex = MaxMonsters - 1;
	Player player_ = {};
	Monster &monster_ = Monsters[MonsterIndex];

private:
	std::vector<std::pair<WorldTilePosition, DungeonFlag>> originalTileFlags_;
	Monster originalMonster_ = std::move(monster_);
	const unsigned originalActiveMonster_ = ActiveMonsters[0];
	const size_t originalActiveCount_ = ActiveMonsterCount;
	const bool originalEnabled_ = *GetOptions().Gameplay.runOutsideCombat;
	const uint8_t originalRunInTown_ = sgGameInitInfo.bRunInTown;
	const uint8_t originalTickRate_ = sgGameInitInfo.nTickRate;
	const bool originalMultiplayer_ = gbIsMultiplayer;
	const dungeon_type originalLevelType_ = leveltype;
	Player *const originalPlayer_ = MyPlayer;
};

TEST_F(RunOutsideCombat, DisabledByDefault)
{
	const GameplayOptions defaults;
	EXPECT_FALSE(*defaults.runOutsideCombat);
	GetOptions().Gameplay.runOutsideCombat.SetValue(false);
	EXPECT_EQ(SkippedFrames(), -2);
	EXPECT_EQ(SkippedFrames(Direction::SouthEast, true), -1);
}

TEST_F(RunOutsideCombat, DungeonRunIsSlowerThanTownRun)
{
	EXPECT_EQ(SkippedFrames(), 0);
	EXPECT_EQ(SkippedFrames(Direction::SouthEast, true), 1);
	leveltype = DTYPE_TOWN;
	EXPECT_EQ(SkippedFrames(), -2);
	sgGameInitInfo.bRunInTown = 1;
	GetOptions().Gameplay.runOutsideCombat.SetValue(false);
	EXPECT_EQ(SkippedFrames(), 2);
	EXPECT_EQ(SkippedFrames(Direction::SouthEast, true), 3);
}

TEST_F(RunOutsideCombat, WalkingAnimationRequiresFewerGameTicks)
{
	const auto ticksToFinishStep = [this](bool pmWillBeCalled) {
		AnimationInfo animation = {};
		animation.setNewAnimation(std::nullopt, 8, 1, AnimationDistributionFlags::ProcessAnimationPending, SkippedFrames(Direction::SouthEast, pmWillBeCalled));
		int ticks = 0;
		while (!animation.isLastFrame() && ticks < 16) {
			animation.processAnimation();
			++ticks;
		}
		return ticks;
	};
	EXPECT_EQ(ticksToFinishStep(false), 7);
	EXPECT_EQ(ticksToFinishStep(true), 6);
	AddMonster({ 55, 55 });
	EXPECT_EQ(ticksToFinishStep(false), 9);
	EXPECT_EQ(ticksToFinishStep(true), 8);
}

TEST_F(RunOutsideCombat, DirectionChangesPreserveRunningInEmptyDungeon)
{
	player_._pdir = Direction::South;
	for (const Direction direction : { Direction::North, Direction::South, Direction::East, Direction::West, Direction::NorthEast, Direction::SouthWest, Direction::NorthWest, Direction::SouthEast }) {
		UpdateCooldown();
		EXPECT_EQ(player_.runOutsideCombatCooldown, 0);
		EXPECT_EQ(SkippedFrames(direction), 0);
		EXPECT_EQ(SkippedFrames(direction, true), 1);

		// Complete the step and change direction at the next tile.
		player_.position.tile = player_.position.tile + direction;
		player_._pdir = direction;
	}
}

TEST_F(RunOutsideCombat, MultiplayerAndOtherPlayersUseNormalSpeed)
{
	gbIsMultiplayer = true;
	EXPECT_EQ(SkippedFrames(), -2);
	gbIsMultiplayer = false;
	const Player otherPlayer = {};
	EXPECT_EQ(TestPlayerWalkAnimationSkippedFrames(otherPlayer, Direction::SouthEast, false), -2);
}

TEST_F(RunOutsideCombat, SlowsBeforeEnteringMonsterRadius)
{
	AddMonster({ 63, 50 });
	EXPECT_EQ(SkippedFrames(), -2);
	EXPECT_EQ(SkippedFrames(Direction::NorthWest), 0);
	AddMonster({ 62, 50 });
	EXPECT_EQ(SkippedFrames(Direction::NorthWest), -2);
	AddMonster({ 64, 50 });
	EXPECT_EQ(SkippedFrames(), 0);
	// An undisplayed reserved tile must not reveal where the monster will move.
	monster_.position.future = { 63, 50 };
	EXPECT_EQ(SkippedFrames(), 0);
}

TEST_F(RunOutsideCombat, UnseenMonsterDoesNotRevealItsPresence)
{
	AddMonster({ 55, 55 }, false);
	EXPECT_EQ(SkippedFrames(), 0);
	monster_.activeForTicks = 255;
	UpdateCooldown();
	EXPECT_EQ(SkippedFrames(), 0);

	// After it becomes visible, the player slows down.
	SetTileFlags(monster_.position.tile, DungeonFlag::Lit | DungeonFlag::Visible);
	EXPECT_EQ(SkippedFrames(), -2);
}

TEST_F(RunOutsideCombat, RecentSightContactBlocksRunningTemporarily)
{
	AddMonster({ 55, 55 });
	UpdateCooldown();
	EXPECT_EQ(player_.runOutsideCombatCooldown, 60);

	SetTileFlags(monster_.position.tile, DungeonFlag::None);
	monster_.activeForTicks = 255;
	for (int i = 0; i < 59; ++i) {
		UpdateCooldown();
		EXPECT_EQ(SkippedFrames(), -2);
	}
	UpdateCooldown();
	EXPECT_EQ(SkippedFrames(), 0);
	// The cooldown must not depend on the AI state of the now unseen monster.
	EXPECT_EQ(monster_.activeForTicks, 255);
}

TEST_F(RunOutsideCombat, RecentCombatBlocksRunningTemporarily)
{
	NotifyPlayerMonsterCombat(player_);
	EXPECT_EQ(SkippedFrames(), -2);
	for (int i = 0; i < 60; ++i)
		UpdateCooldown();
	EXPECT_EQ(SkippedFrames(), 0);

	NotifyPlayerMonsterCombat(player_);
	EXPECT_EQ(SkippedFrames(), -2);
	GetOptions().Gameplay.runOutsideCombat.SetValue(false);
	UpdateCooldown();
	EXPECT_EQ(player_.runOutsideCombatCooldown, 0);
}

TEST_F(RunOutsideCombat, BreakingObjectsAndEnvironmentalHitsDoNotStartCooldown)
{
	for (const PLR_MODE mode : { PM_ATTACK, PM_RATTACK, PM_SPELL, PM_GOTHIT, PM_BLOCK }) {
		player_._pmode = mode;
		UpdateCooldown();
		EXPECT_EQ(player_.runOutsideCombatCooldown, 0);
	}
	for (const action_id action : { ACTION_OPERATE, ACTION_DISARM, ACTION_ATTACK, ACTION_RATTACK, ACTION_SPELL, ACTION_SPELLWALL }) {
		player_.destAction = action;
		EXPECT_EQ(SkippedFrames(), 0);
	}

	// An object interaction must not cancel an existing monster combat cooldown.
	NotifyPlayerMonsterCombat(player_);
	player_._pmode = PM_ATTACK;
	player_.destAction = ACTION_OPERATE;
	UpdateCooldown();
	EXPECT_EQ(player_.runOutsideCombatCooldown, 59);
	EXPECT_EQ(SkippedFrames(), -2);
}

TEST_F(RunOutsideCombat, DeadAndFriendlyMonstersDoNotBlockRunning)
{
	AddMonster({ 51, 50 });
	EXPECT_EQ(SkippedFrames(), -2);
	monster_.hitPoints = Fixed26_6::fromInt(0);
	EXPECT_EQ(SkippedFrames(), 0);
	monster_.hitPoints = Fixed26_6::fromInt(10);
	monster_.mode = MonsterMode::Death;
	EXPECT_EQ(SkippedFrames(), 0);
	monster_.mode = MonsterMode::Stand;
	monster_.isInvalid = true;
	EXPECT_EQ(SkippedFrames(), 0);
	monster_.isInvalid = false;
	monster_.flags = MFLAG_GOLEM;
	EXPECT_EQ(SkippedFrames(), 0);
	monster_.flags |= MFLAG_BERSERK;
	EXPECT_EQ(SkippedFrames(), -2);
}

TEST_F(RunOutsideCombat, HiddenMonstersDoNotBlockRunningButPetrifiedMonstersDo)
{
	AddMonster({ 55, 55 });
	monster_.flags = MFLAG_HIDDEN;
	monster_.activeForTicks = 255;
	UpdateCooldown();
	EXPECT_EQ(SkippedFrames(), 0);
	monster_.flags = 0;
	monster_.mode = MonsterMode::Petrified;
	EXPECT_EQ(SkippedFrames(), -2);
}

TEST_F(RunOutsideCombat, InfravisionCanRevealMonstersInDarkness)
{
	const WorldTilePosition position { 55, 55 };
	AddMonster(position, false);
	const uint16_t originalPiece = dPiece[position.x][position.y];
	const TileProperties originalProperties = SOLData[0];
	dPiece[position.x][position.y] = 0;
	SOLData[0] = TileProperties::None;

	EXPECT_EQ(SkippedFrames(), 0);
	player_._pInfraFlag = true;
	EXPECT_EQ(SkippedFrames(), -2);
	SOLData[0] = TileProperties::Solid;
	EXPECT_EQ(SkippedFrames(), 0);

	SOLData[0] = originalProperties;
	dPiece[position.x][position.y] = originalPiece;
}

TEST_F(RunOutsideCombat, LargerLightRadiusExtendsSafetyRadius)
{
	AddMonster({ 64, 50 });
	EXPECT_EQ(SkippedFrames(), 0);
	player_._pLightRad = 13;
	EXPECT_EQ(SkippedFrames(), -2);
}

TEST_F(RunOutsideCombat, QueuedCombatActionsUseNormalSpeed)
{
	player_.destAction = ACTION_ATTACKMON;
	EXPECT_EQ(SkippedFrames(), -2);
	player_.destAction = ACTION_SPELLMON;
	EXPECT_EQ(SkippedFrames(), -2);
	player_.destAction = ACTION_PICKUPITEM;
	EXPECT_EQ(SkippedFrames(), 0);
}

} // namespace

int RunBlockTest(int frames, ItemSpecialEffect flags)
{
	devilution::Player &player = Players[0];

	player._pHFrames = frames;
	player._pIFlags = flags;
	// StartPlrHit compares damage (a 6 bit fixed point value) to character level to determine if the player shrugs off the hit.
	// We don't initialise player so this comparison can't be relied on, instead we use forcehit to ensure the player enters hit mode
	StartPlrHit(player, Fixed26_6::fromInt(0), true);

	int i = 1;
	for (; i < 100; i++) {
		TestPlayerDoGotHit(player);
		if (player._pmode != PM_GOTHIT)
			break;
		player.AnimInfo.currentFrame++;
	}

	return i;
}

constexpr ItemSpecialEffect Normal = ItemSpecialEffect::None;
constexpr ItemSpecialEffect Balance = ItemSpecialEffect::FastHitRecovery;
constexpr ItemSpecialEffect Stability = ItemSpecialEffect::FasterHitRecovery;
constexpr ItemSpecialEffect Harmony = ItemSpecialEffect::FastestHitRecovery;
constexpr ItemSpecialEffect BalanceStability = Balance | Stability;
constexpr ItemSpecialEffect BalanceHarmony = Balance | Harmony;
constexpr ItemSpecialEffect StabilityHarmony = Stability | Harmony;

constexpr int Warrior = 6;
constexpr int Rogue = 7;
constexpr int Sorcerer = 8;

struct BlockTestCase {
	int expectedRecoveryFrame;
	int maxRecoveryFrame;
	ItemSpecialEffect itemFlags;
};

BlockTestCase BlockData[] = {
	{ 6, Warrior, Normal },
	{ 7, Rogue, Normal },
	{ 8, Sorcerer, Normal },

	{ 5, Warrior, Balance },
	{ 6, Rogue, Balance },
	{ 7, Sorcerer, Balance },

	{ 4, Warrior, Stability },
	{ 5, Rogue, Stability },
	{ 6, Sorcerer, Stability },

	{ 3, Warrior, Harmony },
	{ 4, Rogue, Harmony },
	{ 5, Sorcerer, Harmony },

	{ 4, Warrior, BalanceStability },
	{ 5, Rogue, BalanceStability },
	{ 6, Sorcerer, BalanceStability },

	{ 3, Warrior, BalanceHarmony },
	{ 4, Rogue, BalanceHarmony },
	{ 5, Sorcerer, BalanceHarmony },

	{ 3, Warrior, StabilityHarmony },
	{ 4, Rogue, StabilityHarmony },
	{ 5, Sorcerer, StabilityHarmony },
};

TEST(Player, PM_DoGotHit)
{
	LoadCoreArchives();
	LoadGameArchives();
	if (!HaveMainData()) {
		GTEST_SKIP() << "MPQ assets (spawn.mpq or DIABDAT.MPQ) not found - skipping test";
	}
	LoadPlayerDataFiles();

	Players.resize(1);
	MyPlayer = &Players[0];
	for (size_t i = 0; i < sizeof(BlockData) / sizeof(*BlockData); i++) {
		EXPECT_EQ(BlockData[i].expectedRecoveryFrame, RunBlockTest(BlockData[i].maxRecoveryFrame, BlockData[i].itemFlags));
	}
}

static void AssertPlayer(devilution::Player &player)
{
	ASSERT_EQ(CountU8(player._pSplLvl, 64), 0);
	ASSERT_EQ(Count8(player.InvGrid, InventoryGridCells), 1);
	ASSERT_EQ(CountItems(player.InvBody, NUM_INVLOC), 1);
	ASSERT_EQ(CountItems(player.InvList, InventoryGridCells), 1);
	ASSERT_EQ(CountItems(player.SpdList, MaxBeltItems), 2);
	ASSERT_EQ(CountItems(&player.HoldItem, 1), 0);

	ASSERT_EQ(player.position.tile.x, 0);
	ASSERT_EQ(player.position.tile.y, 0);
	ASSERT_EQ(player.position.future.x, 0);
	ASSERT_EQ(player.position.future.y, 0);
	ASSERT_EQ(player.plrlevel, 0);
	ASSERT_EQ(player.destAction, 0);
	ASSERT_STREQ(player._pName, "");
	ASSERT_EQ(player._pClass, HeroClass::Rogue);
	ASSERT_EQ(player._pBaseStr, 20);
	ASSERT_EQ(player._pStrength, 20);
	ASSERT_EQ(player._pBaseMag, 15);
	ASSERT_EQ(player._pMagic, 15);
	ASSERT_EQ(player._pBaseDex, 30);
	ASSERT_EQ(player._pDexterity, 30);
	ASSERT_EQ(player._pBaseVit, 20);
	ASSERT_EQ(player._pVitality, 20);
	ASSERT_EQ(player.getCharacterLevel(), 1);
	ASSERT_EQ(player._pStatPts, 0);
	ASSERT_EQ(player._pExperience, 0);
	ASSERT_EQ(player._pGold, 100);
	ASSERT_EQ(player._pMaxHPBase.raw(), 2880);
	ASSERT_EQ(player._pHPBase.raw(), 2880);
	ASSERT_EQ(player.getBaseToBlock(), 20);
	ASSERT_EQ(player._pMaxManaBase.raw(), 1440);
	ASSERT_EQ(player._pManaBase.raw(), 1440);
	ASSERT_EQ(player._pMemSpells, 0);
	ASSERT_EQ(player._pNumInv, 1);
	ASSERT_EQ(player.wReflections, 0);
	ASSERT_EQ(player.pTownWarps, 0);
	ASSERT_EQ(player.pDungMsgs, 0);
	ASSERT_EQ(player.pDungMsgs2, 0);
	ASSERT_EQ(player.pLvlLoad, 0);
	ASSERT_EQ(player.pDiabloKillLevel, 0);
	ASSERT_EQ(player.pManaShield, 0);
	ASSERT_EQ(player.pDamAcFlags, ItemSpecialEffectHf::None);

	ASSERT_EQ(player._pmode, 0);
	ASSERT_EQ(Count8(player.walkpath, MaxPathLengthPlayer), 0);
	ASSERT_EQ(player.queuedSpell.spellId, SpellID::Null);
	ASSERT_EQ(player.queuedSpell.spellType, SpellType::Skill);
	ASSERT_EQ(player.queuedSpell.spellFrom, 0);
	ASSERT_EQ(player.inventorySpell, SpellID::Null);
	ASSERT_EQ(player._pRSpell, SpellID::TrapDisarm);
	ASSERT_EQ(player._pRSplType, SpellType::Skill);
	ASSERT_EQ(player._pSBkSpell, SpellID::Null);
	ASSERT_EQ(player._pAblSpells, 134217728);
	ASSERT_EQ(player._pScrlSpells, 0);
	ASSERT_EQ(player._pSpellFlags, SpellFlag::None);
	ASSERT_EQ(player._pBlockFlag, 0);
	ASSERT_EQ(player._pLightRad, 10);
	ASSERT_EQ(player._pDamageMod, 0);
	ASSERT_EQ(player._pHitPoints.raw(), 2880);
	ASSERT_EQ(player._pMaxHP.raw(), 2880);
	ASSERT_EQ(player._pMana.raw(), 1440);
	ASSERT_EQ(player._pMaxMana.raw(), 1440);
	ASSERT_EQ(player.getNextExperienceThreshold(), 2000);
	ASSERT_EQ(player._pMagResist, 0);
	ASSERT_EQ(player._pFireResist, 0);
	ASSERT_EQ(player._pLghtResist, 0);
	ASSERT_EQ(CountBool(player._pLvlVisited, NUMLEVELS), 0);
	ASSERT_EQ(CountBool(player._pSLvlVisited, NUMLEVELS), 0);
	// This test case uses a Rogue, starting loadout is a short bow with damage 1-4
	ASSERT_EQ(player._pIMinDam, 1);
	ASSERT_EQ(player._pIMaxDam, 4);
	ASSERT_EQ(player._pIAC, 0);
	ASSERT_EQ(player._pIBonusDam, 0);
	ASSERT_EQ(player._pIBonusToHit, 0);
	ASSERT_EQ(player._pIBonusAC, 0);
	ASSERT_EQ(player._pIBonusDamMod, 0);
	ASSERT_EQ(player._pISpells, 0);
	ASSERT_EQ(player._pIFlags, ItemSpecialEffect::None);
	ASSERT_EQ(player._pIGetHit, 0);
	ASSERT_EQ(player._pISplLvlAdd, 0);
	ASSERT_EQ(player._pIEnAc, 0);
	ASSERT_EQ(player._pIFMinDam, 0);
	ASSERT_EQ(player._pIFMaxDam, 0);
	ASSERT_EQ(player._pILMinDam, 0);
	ASSERT_EQ(player._pILMaxDam, 0);
}

TEST(Player, CreatePlayer)
{
	LoadCoreArchives();
	LoadGameArchives();

	// The tests need spawn.mpq or diabdat.mpq
	if (!HaveMainData()) {
		GTEST_SKIP() << "MPQ assets (spawn.mpq or DIABDAT.MPQ) not found - skipping test";
	}

	LoadPlayerDataFiles();
	LoadMonsterData();
	LoadItemData();
	Players.resize(1);
	CreatePlayer(Players[0], HeroClass::Rogue);
	AssertPlayer(Players[0]);
}
