#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

#include <gtest/gtest.h>
#include <sol/sol.hpp>

#include "control/control.hpp"
#include "controls/control_mode.hpp"
#include "cursor.h"
#include "diablo.h"
#include "engine/assets.hpp"
#include "engine/sound.h"
#include "game_mode.hpp"
#include "headless_mode.hpp"
#include "inv.h"
#include "items.h"
#include "lua/lua_event.hpp"
#include "lua/lua_global.hpp"
#include "monster.h"
#include "options.h"
#include "player.h"
#include "storm/storm_net.hpp"
#include "tables/itemdat.h"
#include "utils/paths.h"
#include "utils/str_cat.hpp"
#include "utils/string_or_view.hpp"

namespace devilution {
namespace {

constexpr const char MissingMpqAssetsSkipReason[] = "MPQ assets (spawn.mpq or DIABDAT.MPQ) not found - skipping test suite";

class LuaEventsTest : public ::testing::Test {
public:
	static void SetUpTestSuite()
	{
		savedHeadlessMode_ = HeadlessMode;
		savedIsMultiplayer_ = gbIsMultiplayer;
		LoadCoreArchives();
		LoadGameArchives();
		missingMpqAssets_ = !HaveMainData();
		if (missingMpqAssets_)
			return;

		// Use an empty config and pref folder so that no installed or enabled mods are loaded.
		const std::filesystem::path folder = std::filesystem::path(::testing::TempDir()) / "lua_events_test";
		std::filesystem::remove_all(folder);
		std::filesystem::create_directories(folder);
		paths::SetPrefPath(folder.string());
		paths::SetConfigPath(folder.string());
		InitKeymapActions();
		LoadOptions();
		HeadlessMode = true;
	}

	static void TearDownTestSuite()
	{
		HeadlessMode = savedHeadlessMode_;
		gbIsMultiplayer = savedIsMultiplayer_;
	}

	void SetUp() override
	{
		if (missingMpqAssets_) {
			GTEST_SKIP() << MissingMpqAssetsSkipReason;
		}
		Players.resize(1);
		MyPlayer = &Players[0];
		InspectPlayer = MyPlayer;
		gbIsMultiplayer = false;
		gbSoundOn = false;
		LuaInitialize();
	}

	void TearDown() override
	{
		if (missingMpqAssets_)
			return;
		LuaShutdown();
	}

protected:
	/** Runs a chunk the way a mod's init.lua runs and returns its result. */
	static sol::object RunLua(std::string_view code)
	{
		sol::state &lua = GetLuaState();
		const sol::environment env = CreateLuaSandbox();
		return SafeCallResult(lua.safe_script(code, env, sol::script_pass_on_error), /*optional=*/false);
	}

private:
	static inline bool missingMpqAssets_ = false;
	static inline bool savedHeadlessMode_ = false;
	static inline bool savedIsMultiplayer_ = false;
};

TEST_F(LuaEventsTest, OnItemUseIsNotCancelledWithoutHandlers)
{
	const Item item {};
	EXPECT_FALSE(lua::OnItemUse(MyPlayer, &item));
}

TEST_F(LuaEventsTest, OnItemUseIsCancelledIfAnyHandlerReturnsTrue)
{
	const sol::table state = RunLua(R"lua(
		local events = require("devilutionx.events")
		local state = { calls = 0 }
		events.OnItemUse.add(function(player, item) return item.IDidx == 42 end)
		events.OnItemUse.add(function(player, item) state.calls = state.calls + 1 end)
		return state
	)lua");

	Item item {};
	item.IDidx = static_cast<_item_indexes>(42);
	EXPECT_TRUE(lua::OnItemUse(MyPlayer, &item));
	item.IDidx = static_cast<_item_indexes>(43);
	EXPECT_FALSE(lua::OnItemUse(MyPlayer, &item));
	// Every handler runs, even after one has cancelled.
	EXPECT_EQ(state.get<int>("calls"), 2);
}

TEST_F(LuaEventsTest, CancelledItemUseDoesNotConsumeTheItem)
{
	Player &player = *MyPlayer;
	player = {};
	player._pMaxHP = player._pMaxHPBase = Fixed26_6::fromInt(100);
	player._pHitPoints = player._pHPBase = Fixed26_6::fromInt(10);
	InitializeItem(player.InvList[0], IDI_HEAL);
	player._pNumInv = 1;
	pcurs = CURSOR_HAND;

	RunLua(R"lua(
		local events = require("devilutionx.events")
		local items = require("devilutionx.items")
		events.OnItemUse.add(function(player, item) return item.IDidx == items.ItemIndex.Heal end)
	)lua");
	EXPECT_TRUE(UseInvItem(INVITEM_INV_FIRST));
	EXPECT_EQ(player._pNumInv, 1);
	EXPECT_EQ(player._pHitPoints, Fixed26_6::fromInt(10));

	// Without a cancelling handler the potion is drunk as usual.
	LuaShutdown();
	LuaInitialize();
	EXPECT_TRUE(UseInvItem(INVITEM_INV_FIRST));
	EXPECT_EQ(player._pNumInv, 0);
}

/** Adds a usable Lua item with no built-in effect, like the soulstone mod does, and removes it again. */
class ScopedModItem {
public:
	explicit ScopedModItem(const std::function<sol::object(std::string_view)> &runLua)
	{
		const sol::object index = runLua(R"lua(
			local items = require("devilutionx.items")
			items.addItemData({
				{
					name          = "Test Stone",
					description   = "Essence of Testing",
					itemType      = items.ItemType.Misc,
					class         = items.ItemClass.Quest,
					equipType     = items.ItemEquipType.Unequipable,
					cursorGraphic = 25,
					usable        = true,
				},
			}, 250000)
			return items.getItemIndex(250000)
		)lua");
		index_ = static_cast<_item_indexes>(index.as<int>());
	}

	~ScopedModItem()
	{
		if (static_cast<size_t>(index_) + 1 == AllItemsList.size()) {
			AllItemsList.pop_back();
		}
		ItemMappingIdsToIndices.erase(250000);
	}

	[[nodiscard]] _item_indexes index() const { return index_; }

private:
	_item_indexes index_;
};

TEST_F(LuaEventsTest, UsableModItemShowsDescriptionAndUseHint)
{
	const ScopedModItem modItem(RunLua);
	Item item;
	InitializeItem(item, modItem.index());
	item._iIdentified = true;

	const ControlTypes savedControlMode = ControlMode;
	ControlMode = ControlTypes::KeyboardAndMouse;
	HeadlessMode = false;
	InfoString = StringOrView {};
	FloatingInfoString = StringOrView {};
	PrintItemDetails(item);
	HeadlessMode = true;
	ControlMode = savedControlMode;

	const std::string text = StrCat(InfoString.str(), FloatingInfoString.str());
	EXPECT_NE(text.find("Essence of Testing"), std::string::npos) << text;
	EXPECT_NE(text.find("Right-click to use"), std::string::npos) << text;
}

TEST_F(LuaEventsTest, ModItemIsConsumedWhenItsUseIsNotCancelled)
{
	// Removing an item from the belt notifies the other players.
	SNetInitializeProvider(SELCONN_LOOPBACK, nullptr);
	const ScopedModItem modItem(RunLua);
	Player &player = *MyPlayer;
	player = {};
	InitializeItem(player.InvList[0], modItem.index());
	player._pNumInv = 1;
	InitializeItem(player.SpdList[0], modItem.index());
	pcurs = CURSOR_HAND;

	const sol::table state = RunLua(R"lua(
		local events = require("devilutionx.events")
		local state = { uses = 0 }
		events.OnItemUse.add(function(player, item)
			state.uses = state.uses + 1
			return false
		end)
		return state
	)lua");

	EXPECT_TRUE(UseInvItem(INVITEM_INV_FIRST));
	EXPECT_EQ(player._pNumInv, 0);
	EXPECT_TRUE(UseInvItem(INVITEM_BELT_FIRST));
	EXPECT_TRUE(player.SpdList[0].isEmpty());
	EXPECT_EQ(state.get<int>("uses"), 2);
}

TEST_F(LuaEventsTest, MonsterDeathEventsAreNotCancelledWithoutHandlers)
{
	const Monster monster {};
	EXPECT_FALSE(lua::OnMonsterDeath(&monster, true));
	EXPECT_FALSE(lua::OnMonsterDeathFinished(&monster));
}

TEST_F(LuaEventsTest, MonsterDeathEventsPropagateHandlerResults)
{
	const sol::table state = RunLua(R"lua(
		local events = require("devilutionx.events")
		local state = { sendmsg = nil }
		events.OnMonsterDeath.add(function(monster, sendmsg)
			state.sendmsg = sendmsg
			return sendmsg
		end)
		events.OnMonsterDeathFinished.add(function(monster) return true end)
		return state
	)lua");

	const Monster monster {};
	EXPECT_TRUE(lua::OnMonsterDeath(&monster, true));
	EXPECT_TRUE(state.get<bool>("sendmsg"));
	EXPECT_FALSE(lua::OnMonsterDeath(&monster, false));
	EXPECT_FALSE(state.get<bool>("sendmsg"));
	EXPECT_TRUE(lua::OnMonsterDeathFinished(&monster));
}

/** Returns a Lua function that calls monster:setSprite on the wounded townsman sprite with any extra arguments. */
sol::function DeadguySetSprite(const std::function<sol::object(std::string_view)> &runLua)
{
	return runLua(R"lua(
		return function(monster, ...) monster:setSprite("towners\\butch\\deadguy", 96, ...) end
	)lua");
}

TEST_F(LuaEventsTest, MonsterSetSpriteWithOneFrameStaysOnTheFirstFrame)
{
	Monster monster {};
	DeadguySetSprite(RunLua)(&monster, 1);
	ASSERT_TRUE(monster.animInfo.sprites.has_value());
	EXPECT_EQ(monster.animInfo.numberOfFrames, 1);
	for (int i = 0; i < 10; i++) {
		monster.animInfo.processAnimation();
	}
	EXPECT_EQ(monster.animInfo.currentFrame, 0);
}

TEST_F(LuaEventsTest, MonsterSetSpritePlaysAllFramesByDefault)
{
	const sol::function setSprite = DeadguySetSprite(RunLua);
	Monster monster {};
	setSprite(&monster);
	ASSERT_TRUE(monster.animInfo.sprites.has_value());
	EXPECT_EQ(monster.animInfo.numberOfFrames, static_cast<int8_t>(monster.animInfo.sprites->numSprites()));
	EXPECT_GT(monster.animInfo.numberOfFrames, 1);
	EXPECT_EQ(monster.animInfo.ticksPerFrame, 1);

	setSprite(&monster, sol::lua_nil, 3);
	EXPECT_EQ(monster.animInfo.ticksPerFrame, 3);
}

TEST_F(LuaEventsTest, MonsterSetSpriteDoesNotRestartTheSameAnimation)
{
	RunLua(R"lua(
		local events = require("devilutionx.events")
		events.OnMonsterDeathFinished.add(function(monster)
			monster:setSprite("towners\\butch\\deadguy", 96)
			return true
		end)
	)lua");

	Monster monster {};
	EXPECT_TRUE(lua::OnMonsterDeathFinished(&monster));
	ASSERT_TRUE(monster.animInfo.sprites.has_value());
	monster.animInfo.processAnimation();
	EXPECT_EQ(monster.animInfo.currentFrame, 1);
	EXPECT_TRUE(lua::OnMonsterDeathFinished(&monster));
	EXPECT_EQ(monster.animInfo.currentFrame, 1);
}

} // namespace
} // namespace devilution
