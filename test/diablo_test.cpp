#include <gtest/gtest.h>

#include <string>

#ifdef USE_SDL3
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#elifdef USE_SDL1
#include <SDL_keysym.h>
#else
#include <SDL_keycode.h>
#include <SDL_mouse.h>
#endif

#include "controls/keymapper.hpp"
#include "diablo.h"
#include "game_mode.hpp"
#include "monster.h"
#include "options.h"
#include "player.h"
#include "tables/questdat.hpp"
#include "utils/paths.h"

using namespace devilution;

TEST(Diablo, diablo_pause_game_unpause)
{
	gbIsMultiplayer = false;
	PauseMode = 1;
	diablo_pause_game();
	EXPECT_EQ(PauseMode, 0);
}

namespace {

class ContinueAfterDiablo : public testing::Test {
protected:
	void SetUp() override
	{
		gbIsMultiplayer = false;
		Quests[Q_DIABLO]._qactive = QUEST_ACTIVE;
		GetOptions().Gameplay.continueAfterDiablo.SetValue(false);
	}

	void TearDown() override
	{
		GetOptions().Gameplay.continueAfterDiablo.SetValue(originalOption_);
		Quests[Q_DIABLO]._qactive = originalQuestState_;
		gbIsMultiplayer = originalMultiplayer_;
	}

private:
	const bool originalMultiplayer_ = gbIsMultiplayer;
	const quest_state originalQuestState_ = Quests[Q_DIABLO]._qactive;
	const bool originalOption_ = *GetOptions().Gameplay.continueAfterDiablo;
};

TEST_F(ContinueAfterDiablo, OptInByDefault)
{
	const GameplayOptions options;
	EXPECT_FALSE(*options.continueAfterDiablo);
	EXPECT_TRUE(ShouldEndGameOnDiabloDeath());
}

TEST_F(ContinueAfterDiablo, OriginalEndingWhenDisabled)
{
	EXPECT_TRUE(ShouldProcessPlayers(false));
	EXPECT_FALSE(CompletedSaveRequiresContinuation());
	Quests[Q_DIABLO]._qactive = QUEST_DONE;
	EXPECT_TRUE(ShouldEndGameOnDiabloDeath());
	EXPECT_FALSE(ShouldProcessPlayers(false));
	EXPECT_TRUE(CompletedSaveRequiresContinuation());
}

TEST_F(ContinueAfterDiablo, CompletedSaveRemainsPlayableWhenEnabled)
{
	GetOptions().Gameplay.continueAfterDiablo.SetValue(true);
	EXPECT_FALSE(ShouldEndGameOnDiabloDeath());
	EXPECT_TRUE(ShouldProcessPlayers(false));
	Quests[Q_DIABLO]._qactive = QUEST_DONE;
	EXPECT_TRUE(ShouldProcessPlayers(false));
	EXPECT_FALSE(CompletedSaveRequiresContinuation());
	EXPECT_EQ(Quests[Q_DIABLO]._qactive, QUEST_DONE);
}

TEST_F(ContinueAfterDiablo, MultiplayerUnaffected)
{
	gbIsMultiplayer = true;
	GetOptions().Gameplay.continueAfterDiablo.SetValue(true);
	EXPECT_TRUE(ShouldEndGameOnDiabloDeath());
	Quests[Q_DIABLO]._qactive = QUEST_DONE;
	EXPECT_TRUE(ShouldProcessPlayers(false));
	EXPECT_FALSE(CompletedSaveRequiresContinuation());
	GetOptions().Gameplay.continueAfterDiablo.SetValue(false);
	EXPECT_FALSE(CompletedSaveRequiresContinuation());
}

class ContinueAfterDiabloVictory : public ContinueAfterDiablo {
protected:
	void SetUp() override
	{
		ContinueAfterDiablo::SetUp();
		GetOptions().Gameplay.continueAfterDiablo.SetValue(true);
		Quests[Q_DIABLO]._qactive = QUEST_DONE;
		leveltype = DTYPE_HELL;
		ActiveMonsterCount = 1;
		ActiveMonsters[0] = MonsterIndex;
		LevelMonsterTypes[TypeIndex].type = MT_DIABLO;
		monster_.levelType = TypeIndex;
		monster_.mode = MonsterMode::Death;
		monster_.isInvalid = false;
	}

	void TearDown() override
	{
		monster_.levelType = originalLevelType_;
		monster_.mode = originalMode_;
		monster_.isInvalid = originalInvalid_;
		LevelMonsterTypes[TypeIndex].type = originalMonsterType_;
		ActiveMonsters[0] = originalActiveMonster_;
		ActiveMonsterCount = originalActiveCount_;
		leveltype = originalDungeonType_;
		PauseMode = originalPauseMode_;
		gbProcessPlayers = originalProcessPlayers_;
		gGameLogicStep = originalLogicStep_;
		ContinueAfterDiablo::TearDown();
	}

	static constexpr unsigned MonsterIndex = MaxMonsters - 1;
	static constexpr uint8_t TypeIndex = MaxLvlMTypes - 1;
	Monster &monster_ = Monsters[MonsterIndex];

private:
	const uint8_t originalLevelType_ = monster_.levelType;
	const MonsterMode originalMode_ = monster_.mode;
	const bool originalInvalid_ = monster_.isInvalid;
	const _monster_id originalMonsterType_ = LevelMonsterTypes[TypeIndex].type;
	const unsigned originalActiveMonster_ = ActiveMonsters[0];
	const size_t originalActiveCount_ = ActiveMonsterCount;
	const dungeon_type originalDungeonType_ = leveltype;
	const int originalPauseMode_ = PauseMode;
	const bool originalProcessPlayers_ = gbProcessPlayers;
	const GameLogicStep originalLogicStep_ = gGameLogicStep;
};

TEST_F(ContinueAfterDiabloVictory, OnlyPlaysForDyingDiablo)
{
	EXPECT_TRUE(IsDiabloVictorySequenceActive());
	monster_.mode = MonsterMode::Stand;
	EXPECT_FALSE(IsDiabloVictorySequenceActive());
	monster_.mode = MonsterMode::Death;
	monster_.isInvalid = true;
	EXPECT_FALSE(IsDiabloVictorySequenceActive());
}

TEST_F(ContinueAfterDiabloVictory, CompletedSaveDoesNotReplayVictory)
{
	ActiveMonsterCount = 0;
	EXPECT_FALSE(IsDiabloVictorySequenceActive());
	EXPECT_FALSE(ProcessDiabloVictorySequence());
	EXPECT_TRUE(ShouldProcessPlayers(false));
}

TEST_F(ContinueAfterDiabloVictory, VictorySequenceRespectsPause)
{
	PauseMode = 2;
	gbProcessPlayers = true;
	const int originalTicks = monster_.var1;
	EXPECT_TRUE(ProcessDiabloVictorySequence());
	EXPECT_FALSE(gbProcessPlayers);
	EXPECT_EQ(monster_.var1, originalTicks);
	EXPECT_TRUE(IsDiabloVictorySequenceActive());
}

TEST_F(ContinueAfterDiabloVictory, OriginalEndingDoesNotUseInGameSequence)
{
	GetOptions().Gameplay.continueAfterDiablo.SetValue(false);
	EXPECT_FALSE(IsDiabloVictorySequenceActive());
	GetOptions().Gameplay.continueAfterDiablo.SetValue(true);
	gbIsMultiplayer = true;
	EXPECT_FALSE(IsDiabloVictorySequenceActive());
}

class GameSpeedBindings : public testing::Test {
protected:
	static void SetUpTestSuite()
	{
		InitKeymapActions();
	}

	void SetUp() override
	{
		paths::SetConfigPath(paths::BasePath() + "test/fixtures/keybindings");
		LoadOptions();
		MyPlayer = &player_;
		gbIsMultiplayer = false;
		PauseMode = 0;
		SetGameSpeed(35);
	}

	void TearDown() override
	{
		MyPlayer = nullptr;
		gbIsMultiplayer = false;
		paths::SetConfigPath(originalConfigPath_);
	}

	Player player_ = {};
	const std::string originalConfigPath_ = paths::ConfigPath();
};

// Scroll events are dispatched as virtual keys on SDL2 and SDL3.
#ifndef USE_SDL1
constexpr auto ScrollUpKey = static_cast<SDL_Keycode>(MouseScrollUpButton);
constexpr auto ScrollDownKey = static_cast<SDL_Keycode>(MouseScrollDownButton);
constexpr auto MiddleMouseKey = static_cast<SDL_Keycode>(SDL_BUTTON_MIDDLE | KeymapperMouseButtonMask);

TEST_F(GameSpeedBindings, ConfiguredMouseActions)
{
	KeymapperPress(ScrollUpKey);
	EXPECT_EQ(sgGameInitInfo.nTickRate, 40);
	KeymapperPress(ScrollDownKey);
	EXPECT_EQ(sgGameInitInfo.nTickRate, 35);
	SetGameSpeed(MaxGameSpeed - 2);
	KeymapperPress(ScrollUpKey);
	EXPECT_EQ(sgGameInitInfo.nTickRate, MaxGameSpeed);
	KeymapperPress(MiddleMouseKey);
	EXPECT_EQ(sgGameInitInfo.nTickRate, MinGameSpeed);
	KeymapperPress(ScrollDownKey);
	EXPECT_EQ(sgGameInitInfo.nTickRate, MinGameSpeed);
	EXPECT_EQ(*GetOptions().Gameplay.tickRate, MinGameSpeed);
}

TEST_F(GameSpeedBindings, DisabledInMultiplayer)
{
	gbIsMultiplayer = true;
	for (const SDL_Keycode key : { ScrollUpKey, ScrollDownKey, MiddleMouseKey }) {
		KeymapperPress(key);
		EXPECT_EQ(sgGameInitInfo.nTickRate, 35);
	}
}
#endif

TEST_F(GameSpeedBindings, OptInByDefault)
{
	// No diablo.ini here: load the defaults for a fresh installation.
	paths::SetConfigPath(paths::BasePath() + "test/fixtures");
	LoadOptions();
	const auto &keymapper = GetOptions().Keymapper;
	EXPECT_EQ(keymapper.KeyForAction("QuickSpellPrevious"), MouseScrollUpButton);
	EXPECT_EQ(keymapper.KeyForAction("QuickSpellNext"), MouseScrollDownButton);
	EXPECT_EQ(keymapper.KeyForAction("IncreaseGameSpeed"), SDLK_UNKNOWN);
	EXPECT_EQ(keymapper.KeyForAction("DecreaseGameSpeed"), SDLK_UNKNOWN);
	EXPECT_EQ(keymapper.KeyForAction("ResetGameSpeed"), SDLK_UNKNOWN);
}

} // namespace
