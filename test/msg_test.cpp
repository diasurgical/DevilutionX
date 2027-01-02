#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "engine/assets.hpp"
#include "game_mode.hpp"
#include "items.h"
#include "items/validation.h"
#include "levels/gendung.h"
#include "monster.h"
#include "monsters/validation.hpp"
#include "msg.h"
#include "multi.h"
#include "pack.h"
#include "player.h"
#include "portals/validation.hpp"
#include "quests/validation.hpp"
#include "storm/storm_net.hpp"
#include "tables/itemdat.h"
#include "tables/monstdat.h"
#include "tables/playerdat.hpp"
#include "tables/questdat.hpp"
#include "tables/spelldat.h"
#include "tables/textdat.h"
#include "utils/endian_swap.hpp"
#include "utils/is_of.hpp"
#include "utils/utf8.hpp"

namespace devilution {
namespace {

constexpr size_t RemotePlayer = MAX_PLRS - 1;

class MsgTest : public ::testing::Test {
public:
	static void SetUpTestSuite()
	{
		LoadCoreArchives();
		LoadPlayerDataFiles();
		LoadSpellData();
		LoadItemData();
		LoadQuestData();
		LoadTextData();
	}

	void SetUp() override
	{
		SNetInitializeProvider(SELCONN_LOOPBACK, &sgGameInitInfo);
		Players.clear();
		Players.resize(MAX_PLRS);
		MyPlayerId = 0;
		MyPlayer = &Players[MyPlayerId];
		MyPlayer->plractive = true;
		gbIsMultiplayer = true;
		gbIsHellfire = false;
		gbIsSpawn = false;
		gbBufferMsgs = 0;
		leveltype = DTYPE_TOWN;
		currlevel = 0;
		delta_init();
	}

	void TearDown() override
	{
		delta_init();
		gbBufferMsgs = 0;
		gbIsMultiplayer = false;
	}
};

/** Parses a message from a buffer of the exact size, so that ASAN detects any read past the end. */
size_t Parse(const std::vector<uint8_t> &data)
{
	const std::unique_ptr<uint8_t[]> buffer { new uint8_t[data.size()] };
	std::copy(data.begin(), data.end(), buffer.get());
	return ParseCmd(RemotePlayer, reinterpret_cast<const TCmd *>(buffer.get()), data.size());
}

template <typename T>
std::vector<uint8_t> ToBytes(const T &value)
{
	const auto *bytes = reinterpret_cast<const uint8_t *>(&value);
	return { bytes, bytes + sizeof(value) };
}

std::vector<uint8_t> MakePlrInfoMessage(_cmd_id cmd, uint16_t offset, uint16_t claimedSize, const std::vector<uint8_t> &payload)
{
	TCmdPlrInfoHdr header;
	header.bCmd = cmd;
	header.wOffset = Swap16LE(offset);
	header.wBytes = Swap16LE(claimedSize);
	std::vector<uint8_t> message = ToBytes(header);
	message.insert(message.end(), payload.begin(), payload.end());
	return message;
}

/** Sends uncompressed level data in the same way as a remote player does. */
void ImportDelta(_cmd_id cmd, std::vector<uint8_t> data)
{
	data.insert(data.begin(), 0); // not compressed
	for (size_t offset = 0; offset < data.size();) {
		const size_t size = std::min<size_t>(400, data.size() - offset);
		const std::vector<uint8_t> chunk { data.begin() + offset, data.begin() + offset + size };
		const std::vector<uint8_t> message = MakePlrInfoMessage(cmd, offset, size, chunk);
		ASSERT_EQ(Parse(message), message.size());
		offset += size;
	}
	const std::vector<uint8_t> end = MakePlrInfoMessage(CMD_DLEVEL_END, 0, 1, { 0 });
	ASSERT_EQ(Parse(end), end.size());
}

TCmdPItem MakeGoldDelta(_cmd_id state, uint8_t x, uint8_t y, uint32_t seed)
{
	TCmdPItem item {};
	item.bCmd = state;
	item.x = x;
	item.y = y;
	item.def.wIndx = static_cast<_item_indexes>(Swap16LE(IDI_GOLD));
	item.def.dwSeed = Swap32LE(seed);
	item.item.wValue = Swap16LE(10);
	return item;
}

TEST_F(MsgTest, TruncatedMessagesAreDiscarded)
{
	for (const uint8_t bufferMsgs : { 0, 1 }) {
		gbBufferMsgs = bufferMsgs;
		for (int cmd = 0; cmd < NUM_CMDS; cmd++) {
			// Only the command itself is received. Single byte messages are valid, so skip those.
			if (IsAnyOf(cmd, CMD_CHEAT_EXPERIENCE, CMD_DEBUG, CMD_DEACTIVATEPORTAL, CMD_FRIENDLYMODE, CMD_RETOWN, CMD_SETSHIELD,
			        CMD_REMSHIELD, CMD_NAKRUL, CMD_OPENHIVE, CMD_OPENGRAVE, CMD_PLRALIVE, CMD_STRING))
				continue;
			SCOPED_TRACE(cmd);
			const size_t size = Parse({ static_cast<uint8_t>(cmd) });
			EXPECT_LE(size, 1U);
		}
	}
}

TEST_F(MsgTest, TruncatedByOneByte)
{
	TCmdQuest quest {};
	quest.bCmd = CMD_SYNCQUEST;
	std::vector<uint8_t> message = ToBytes(quest);
	message.pop_back();
	EXPECT_EQ(Parse(message), message.size());

	TCmdPItem item = MakeGoldDelta(CMD_DROPITEM, 10, 10, 1);
	message = ToBytes(item);
	message.pop_back();
	EXPECT_EQ(Parse(message), message.size());
}

TEST_F(MsgTest, VariableSizeLongerThanPacket)
{
	for (const uint8_t bufferMsgs : { 0, 1 }) {
		gbBufferMsgs = bufferMsgs;
		for (const _cmd_id cmd : { CMD_SEND_PLRINFO, CMD_ACK_PLRINFO, CMD_DLEVEL, CMD_DLEVEL_JUNK, CMD_DLEVEL_END }) {
			for (const uint16_t claimedSize : { 11, 40000, 65535 }) {
				SCOPED_TRACE(static_cast<int>(cmd));
				const std::vector<uint8_t> message = MakePlrInfoMessage(cmd, 0, claimedSize, std::vector<uint8_t>(10));
				EXPECT_EQ(Parse(message), message.size());
			}
		}

		TSyncHeader sync {};
		sync.bCmd = CMD_SYNCDATA;
		sync.wLen = Swap16LE(sizeof(TSyncMonster));
		const std::vector<uint8_t> message = ToBytes(sync);
		EXPECT_EQ(Parse(message), message.size());
	}
}

TEST_F(MsgTest, EnormousMessageIsNotBuffered)
{
	gbBufferMsgs = 1;
	const std::vector<uint8_t> message = MakePlrInfoMessage(CMD_SEND_PLRINFO, 0, 40000, std::vector<uint8_t>(40000));
	EXPECT_EQ(Parse(message), message.size());
}

TEST_F(MsgTest, PlayerInfoLargerThanBuffer)
{
	const auto size = static_cast<uint16_t>(sizeof(PlayerNetPack) + 1);
	std::vector<uint8_t> message = MakePlrInfoMessage(CMD_ACK_PLRINFO, 0, size, std::vector<uint8_t>(size));
	EXPECT_EQ(Parse(message), message.size());
	EXPECT_EQ(sgwPackPlrOffsetTbl[RemotePlayer], 0);

	// A valid first part followed by one that goes past the end
	message = MakePlrInfoMessage(CMD_ACK_PLRINFO, 0, 100, std::vector<uint8_t>(100));
	EXPECT_EQ(Parse(message), message.size());
	EXPECT_EQ(sgwPackPlrOffsetTbl[RemotePlayer], 100);
	message = MakePlrInfoMessage(CMD_ACK_PLRINFO, 100, size - 100, std::vector<uint8_t>(size - 100));
	EXPECT_EQ(Parse(message), message.size());
	EXPECT_EQ(sgwPackPlrOffsetTbl[RemotePlayer], 0);
}

TEST_F(MsgTest, StringSize)
{
	gbBufferMsgs = 2; // don't display the message
	EXPECT_EQ(Parse({ CMD_STRING }), 1U);
	EXPECT_EQ(Parse({ CMD_STRING, 'a', 'b', '\0' }), 4U);
	EXPECT_EQ(Parse({ CMD_STRING, 'a', 'b', '\0', CMD_DEBUG }), 4U);
	EXPECT_EQ(Parse({ CMD_STRING, 'a', 'b' }), 3U);

	std::vector<uint8_t> message(200, 'a');
	message[0] = CMD_STRING;
	EXPECT_EQ(Parse(message), 1U + MAX_SEND_STR_LEN);
}

TEST_F(MsgTest, ChangeSpellLevel)
{
	TCmdParam2 message;
	message.bCmd = CMD_CHANGE_SPELL_LEVEL;
	message.wParam1 = Swap16LE(static_cast<uint16_t>(SpellID::Firebolt));
	message.wParam2 = Swap16LE(3);
	EXPECT_EQ(Parse(ToBytes(message)), sizeof(message));
	EXPECT_EQ(Players[RemotePlayer]._pSplLvl[static_cast<size_t>(SpellID::Firebolt)], 3);

	for (const uint16_t spell : { 0, 64, 255, 256, 65535 }) {
		message.wParam1 = Swap16LE(spell);
		EXPECT_EQ(Parse(ToBytes(message)), sizeof(message));
	}
}

TEST_F(MsgTest, BufferedMessagesAreReplayed)
{
	TCmdParam2 message;
	message.bCmd = CMD_CHANGE_SPELL_LEVEL;
	message.wParam1 = Swap16LE(static_cast<uint16_t>(SpellID::Firebolt));
	message.wParam2 = Swap16LE(3);

	// Only messages from valid players are replayed
	CopyUtf8(Players[RemotePlayer]._pName, "Remote", sizeof(Players[RemotePlayer]._pName));

	gbBufferMsgs = 1;
	EXPECT_EQ(Parse(ToBytes(message)), sizeof(message));
	message.wParam1 = Swap16LE(static_cast<uint16_t>(SpellID::Healing));
	EXPECT_EQ(Parse(ToBytes(message)), sizeof(message));
	run_delta_info();

	EXPECT_EQ(Players[RemotePlayer]._pSplLvl[static_cast<size_t>(SpellID::Firebolt)], 3);
	EXPECT_EQ(Players[RemotePlayer]._pSplLvl[static_cast<size_t>(SpellID::Healing)], 3);
}

TEST_F(MsgTest, SyncQuestWithInvalidQuest)
{
	TCmdQuest message {};
	message.bCmd = CMD_SYNCQUEST;
	message.qstate = QUEST_ACTIVE;
	for (const int8_t quest : { -128, -1, MAXQUESTS, 127 }) {
		message.q = quest;
		EXPECT_EQ(Parse(ToBytes(message)), sizeof(message));
	}
}

TEST_F(MsgTest, ObjectOutOfBounds)
{
	for (const _cmd_id cmd : { CMD_OPENDOOR, CMD_CLOSEDOOR, CMD_OPERATEOBJ, CMD_BREAKOBJ }) {
		const TCmdLoc message { cmd, 255, 255 };
		EXPECT_EQ(Parse(ToBytes(message)), sizeof(message));
	}
}

TEST_F(MsgTest, ItemDeltaValidation)
{
	EXPECT_TRUE(IsItemDeltaValid(MakeGoldDelta(TCmdPItem::DroppedItem, 10, 10, 1)));
	EXPECT_FALSE(IsItemDeltaValid(MakeGoldDelta(TCmdPItem::DroppedItem, 200, 10, 1)));
	EXPECT_FALSE(IsItemDeltaValid(MakeGoldDelta(CMD_PUTITEM, 10, 10, 1)));

	TCmdPItem item = MakeGoldDelta(TCmdPItem::DroppedItem, 10, 10, 1);
	item.def.wIndx = static_cast<_item_indexes>(Swap16LE(static_cast<uint16_t>(AllItemsList.size())));
	EXPECT_FALSE(IsItemDeltaValid(item));

	// Items picked up from the dungeon floor have to stay picked up for joining players
	item = MakeGoldDelta(TCmdPItem::PickedUpItem, 10, 10, 1);
	item.def.wIndx = static_cast<_item_indexes>(Swap16LE(IDI_HEAL));
	item.def.wCI = Swap16LE(CF_PREGEN | 2);
	EXPECT_TRUE(IsItemDeltaValid(item));
	item.bCmd = TCmdPItem::FloorItem;
	EXPECT_TRUE(IsItemDeltaValid(item));
	item.bCmd = TCmdPItem::DroppedItem;
	EXPECT_FALSE(IsItemDeltaValid(item));
}

TEST_F(MsgTest, PortalDeltaValidation)
{
	EXPECT_TRUE(IsPortalDeltaValid({ 20, 20 }, 3, DTYPE_CATHEDRAL, false));
	EXPECT_TRUE(IsPortalDeltaValid({ 20, 20 }, 16, DTYPE_HELL, false));
	EXPECT_FALSE(IsPortalDeltaValid({ 200, 20 }, 3, DTYPE_CATHEDRAL, false));
	EXPECT_FALSE(IsPortalDeltaValid({ 20, 20 }, 3, DTYPE_HELL, false));
	EXPECT_FALSE(IsPortalDeltaValid({ 20, 20 }, 200, DTYPE_NONE, false));

	// Quests aren't initialized at this point in a real game either
	EXPECT_TRUE(IsPortalDeltaValid({ 20, 20 }, SL_SKELKING, DTYPE_CATHEDRAL, true));
	EXPECT_TRUE(IsPortalDeltaValid({ 20, 20 }, SL_VILEBETRAYER, DTYPE_CATHEDRAL, true));
	EXPECT_TRUE(IsPortalDeltaValid({ 20, 20 }, SL_ARENA_HELL, DTYPE_HELL, true));
	EXPECT_FALSE(IsPortalDeltaValid({ 20, 20 }, SL_SKELKING, DTYPE_HELL, true));
	EXPECT_FALSE(IsPortalDeltaValid({ 20, 20 }, 200, DTYPE_CATHEDRAL, true));
}

TEST_F(MsgTest, QuestDeltaValidation)
{
	for (int i = 0; i < MAXQUESTS; i++)
		EXPECT_TRUE(IsQuestDeltaValid(static_cast<quest_id>(i), QUEST_INIT, 0, QuestsData[i]._qdmsg));
	EXPECT_TRUE(IsQuestDeltaValid(Q_JERSEY, QUEST_HIVE_ACTIVE, 1, TEXT_JERSEY4));
	EXPECT_TRUE(IsQuestDeltaValid(Q_FARMER, QUEST_HIVE_DONE, 1, TEXT_FARMER1));
	EXPECT_FALSE(IsQuestDeltaValid(Q_BUTCHER, QUEST_HIVE_DONE, 1, TEXT_BUTCH9));
	EXPECT_FALSE(IsQuestDeltaValid(Q_BUTCHER, static_cast<quest_state>(5), 1, TEXT_BUTCH9));
	EXPECT_FALSE(IsQuestDeltaValid(Q_BUTCHER, QUEST_ACTIVE, 2, TEXT_BUTCH9));
	EXPECT_FALSE(IsQuestDeltaValid(Q_BUTCHER, QUEST_ACTIVE, 1, -1));
	EXPECT_FALSE(IsQuestDeltaValid(Q_BUTCHER, QUEST_ACTIVE, 1, static_cast<int16_t>(Speeches.size())));
}

TEST_F(MsgTest, EnemyValidation)
{
	// Monsters are numbered first, followed by players
	EXPECT_TRUE(IsEnemyValid(10, MaxMonsters));
	EXPECT_FALSE(IsEnemyValid(10, MaxMonsters + 1)); // not in the game
	EXPECT_FALSE(IsEnemyValid(10, MaxMonsters + MAX_PLRS));
	Monsters[20].hitPoints = Fixed26_6::fromInt(1);
	Monsters[10].hitPoints = Fixed26_6::fromInt(1);
	EXPECT_TRUE(IsEnemyValid(10, 20));
	EXPECT_FALSE(IsEnemyValid(10, 10));
	Monsters[20].hitPoints = {};
	EXPECT_FALSE(IsEnemyValid(10, 20));
	Monsters[10].hitPoints = {};
}

TEST_F(MsgTest, MoreDroppedItemsThanFitOnLevel)
{
	constexpr int DeltaItems = MAXITEMS * 2;
	std::vector<uint8_t> data { 0 }; // town
	for (int i = 0; i < DeltaItems; i++) {
		const std::vector<uint8_t> item = ToBytes(MakeGoldDelta(TCmdPItem::DroppedItem, 20 + i % 40, 20 + i / 40, i));
		data.insert(data.end(), item.begin(), item.end());
	}
	data.push_back(0);                                      // objects
	data.insert(data.end(), MaxMonsters, uint8_t { 0xFF }); // monsters
	ImportDelta(CMD_DLEVEL, data);

	for (int i = 0; i < MAXITEMS; i++)
		ActiveItems[i] = i;
	ActiveItemCount = 0;
	memset(dItem, 0, sizeof(dItem));
	DeltaLoadLevel();
	EXPECT_EQ(ActiveItemCount, MAXITEMS);
	ActiveItemCount = 0;
	memset(dItem, 0, sizeof(dItem));
}

TEST_F(MsgTest, MonsterDeltaOutOfBounds)
{
	std::vector<uint8_t> data { 1 }; // level
	data.insert(data.end(), MAXITEMS * 2, uint8_t { 0xFF });
	data.push_back(0);
	// x, y, enemy, active, hit points, who hit
	const std::vector<uint8_t> monster { 200, 200, 255, 255, 64, 0, 0, 0, 0 };
	for (size_t i = 0; i < MaxMonsters; i++)
		data.insert(data.end(), monster.begin(), monster.end());
	ImportDelta(CMD_DLEVEL, data);

	Monsters[10].position.tile = { 30, 30 };
	leveltype = DTYPE_CATHEDRAL;
	MyPlayer->plrlevel = 1;
	DeltaLoadLevel();
	EXPECT_EQ(Monsters[10].position.tile, Point(30, 30));
}

TEST_F(MsgTest, SpawnMonsterWithInvalidIds)
{
	Players[RemotePlayer].plrlevel = 1;
	TCmdSpawnMonster message {};
	message.bCmd = CMD_SPAWNMONSTER;
	message.x = 30;
	message.y = 30;
	message.dir = Direction::South;

	message.monsterId = Swap16LE(static_cast<uint16_t>(MaxMonsters));
	EXPECT_EQ(Parse(ToBytes(message)), sizeof(message));

	message.monsterId = Swap16LE(10);
	message.typeIndex = Swap16LE(static_cast<uint16_t>(MaxLvlMTypes));
	EXPECT_EQ(Parse(ToBytes(message)), sizeof(message));

	message.typeIndex = 0;
	message.x = 255;
	EXPECT_EQ(Parse(ToBytes(message)), sizeof(message));

	// None of the messages may have ended up in the delta
	Monsters[10].position.tile = { 20, 20 };
	leveltype = DTYPE_CATHEDRAL;
	MyPlayer->plrlevel = 1;
	DeltaLoadLevel();
	EXPECT_EQ(Monsters[10].position.tile, Point(20, 20));
}

TEST_F(MsgTest, DamageToInvalidPlayer)
{
	TCmdDamage message {};
	message.bCmd = CMD_PLRDAMAGE;
	message.bPlr = 255;
	EXPECT_EQ(Parse(ToBytes(message)), sizeof(message));
}

} // namespace
} // namespace devilution
