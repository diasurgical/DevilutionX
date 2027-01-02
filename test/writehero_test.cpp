#include "player_test.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <picosha2.h>

#include "cursor.h"
#include "engine/assets.hpp"
#include "game_mode.hpp"
#include "init.hpp"
#include "loadsave.h"
#include "mods/mod_identity.h"
#include "pack.h"
#include "pfile.h"
#include "tables/playerdat.hpp"
#include "utils/endian_swap.hpp"
#include "utils/file_util.h"
#include "utils/paths.h"

namespace devilution {
namespace {

constexpr int SpellDatVanilla[] = {
	0, 1, 1, 4, 5, -1, 3, 3, 6, -1, 7, 6, 8, 9,
	8, 9, -1, -1, -1, -1, 3, 11, -1, 14, -1, -1,
	-1, -1, -1, 8, 1, 1, -1, 2, 1, 14, 9
};

void SwapLE(ItemPack &pack)
{
	pack.iSeed = Swap32LE(pack.iSeed);
	pack.iCreateInfo = Swap16LE(pack.iCreateInfo);
	pack.idx = Swap16LE(pack.idx);
	pack.wValue = Swap16LE(pack.wValue);
	pack.dwBuff = Swap32LE(pack.dwBuff);
}

void SwapLE(PlayerPack &player)
{
	player.dwLowDateTime = Swap32LE(player.dwLowDateTime);
	player.dwHighDateTime = Swap32LE(player.dwHighDateTime);
	player.pExperience = Swap32LE(player.pExperience);
	player.pGold = Swap32LE(player.pGold);
	player.pHPBase = Swap32LE(player.pHPBase);
	player.pMaxHPBase = Swap32LE(player.pMaxHPBase);
	player.pManaBase = Swap32LE(player.pManaBase);
	player.pMaxManaBase = Swap32LE(player.pMaxManaBase);
	player.pMemSpells = Swap64LE(player.pMemSpells);
	for (ItemPack &item : player.InvBody) {
		SwapLE(item);
	}
	for (ItemPack &item : player.InvList) {
		SwapLE(item);
	}
	for (ItemPack &item : player.SpdList) {
		SwapLE(item);
	}
	player.wReflections = Swap16LE(player.wReflections);
	player.pDiabloKillLevel = Swap32LE(player.pDiabloKillLevel);
	player.pDifficulty = Swap32LE(player.pDifficulty);
	player.pDamAcFlags = Swap32LE(player.pDamAcFlags);
}

void PackItemUnique(ItemPack *id, int idx)
{
	id->idx = idx;
	id->iCreateInfo = 0x2DE;
	id->bId = 1 + 2 * ITEM_QUALITY_UNIQUE;
	id->bDur = 40;
	id->bMDur = 40;
	id->bCh = 0;
	id->bMCh = 0;
	id->iSeed = 0x1C0C44B0;
}

void PackItemStaff(ItemPack *id)
{
	id->idx = 150;
	id->iCreateInfo = 0x2010;
	id->bId = 1 + 2 * ITEM_QUALITY_MAGIC;
	id->bDur = 75;
	id->bMDur = 75;
	id->bCh = 12;
	id->bMCh = 12;
	id->iSeed = 0x2A15243F;
}

void PackItemBow(ItemPack *id)
{
	id->idx = 145;
	id->iCreateInfo = 0x0814;
	id->bId = 1 + 2 * ITEM_QUALITY_MAGIC;
	id->bDur = 60;
	id->bMDur = 60;
	id->bCh = 0;
	id->bMCh = 0;
	id->iSeed = 0x449D8992;
}

void PackItemSword(ItemPack *id)
{
	id->idx = 122;
	id->iCreateInfo = 0x081E;
	id->bId = 1 + 2 * ITEM_QUALITY_MAGIC;
	id->bDur = 60;
	id->bMDur = 60;
	id->bCh = 0;
	id->bMCh = 0;
	id->iSeed = 0x680FAC02;
}

void PackItemRing1(ItemPack *id)
{
	id->idx = 153;
	id->iCreateInfo = 0xDE;
	id->bId = 1 + 2 * ITEM_QUALITY_MAGIC;
	id->bDur = 0;
	id->bMDur = 0;
	id->bCh = 0;
	id->bMCh = 0;
	id->iSeed = 0x5B41AFA8;
}

void PackItemRing2(ItemPack *id)
{
	id->idx = 153;
	id->iCreateInfo = 0xDE;
	id->bId = 1 + 2 * ITEM_QUALITY_MAGIC;
	id->bDur = 0;
	id->bMDur = 0;
	id->bCh = 0;
	id->bMCh = 0;
	id->iSeed = 0x1E41FEFC;
}

void PackItemAmulet(ItemPack *id)
{
	id->idx = 155;
	id->iCreateInfo = 0xDE;
	id->bId = 1 + 2 * ITEM_QUALITY_MAGIC;
	id->bDur = 0;
	id->bMDur = 0;
	id->bCh = 0;
	id->bMCh = 0;
	id->iSeed = 0x70A0383A;
}

void PackItemArmor(ItemPack *id)
{
	id->idx = 70;
	id->iCreateInfo = 0xDE;
	id->bId = 1 + 2 * ITEM_QUALITY_MAGIC;
	id->bDur = 90;
	id->bMDur = 90;
	id->bCh = 0;
	id->bMCh = 0;
	id->iSeed = 0x63AAC49B;
}

void PackItemFullRejuv(ItemPack *id, int i)
{
	const uint32_t seeds[] = { 0x7C253335, 0x3EEFBFF8, 0x76AFB1A9, 0x38EB45FE, 0x1154E197, 0x5964B644, 0x76B58BEB, 0x002A6E5A };
	id->idx = ItemMiscIdIdx(IMISC_FULLREJUV);
	id->iSeed = seeds[i];
	id->iCreateInfo = 0;
	id->bId = 2 * ITEM_QUALITY_NORMAL;
	id->bDur = 0;
	id->bMDur = 0;
	id->bCh = 0;
	id->bMCh = 0;
}

int PrepareInvSlot(PlayerPack *pPack, int pos, int size, int start = 0)
{
	static char ret = 0;
	if (start)
		ret = 0;
	++ret;
	if (size == 0) {
		pPack->InvGrid[pos] = ret;
	} else if (size == 1) {
		pPack->InvGrid[pos] = ret;
		pPack->InvGrid[pos - 10] = -ret;
		pPack->InvGrid[pos - 20] = -ret;
	} else if (size == 2) {
		pPack->InvGrid[pos] = ret;
		pPack->InvGrid[pos + 1] = -ret;
		pPack->InvGrid[pos - 10] = -ret;
		pPack->InvGrid[pos - 10 + 1] = -ret;
		pPack->InvGrid[pos - 20] = -ret;
		pPack->InvGrid[pos - 20 + 1] = -ret;
	} else if (size == 3) {
		pPack->InvGrid[pos] = ret;
		pPack->InvGrid[pos + 1] = -ret;
		pPack->InvGrid[pos - 10] = -ret;
		pPack->InvGrid[pos - 10 + 1] = -ret;
	} else {
		abort();
	}
	return ret - 1;
}

void PackPlayerTest(PlayerPack *pPack)
{
	memset(pPack, 0, 0x4F2);
	pPack->destAction = -1;
	pPack->destParam1 = 0;
	pPack->destParam2 = 0;
	pPack->plrlevel = 0;
	pPack->pExperience = 1583495809;
	pPack->pLevel = 50;
	pPack->px = 75;
	pPack->py = 68;
	pPack->targx = 75;
	pPack->targy = 68;
	pPack->pGold = 0;
	pPack->pStatPts = 0;
	pPack->pDiabloKillLevel = 3;
	for (auto i = 0; i < 40; i++)
		pPack->InvList[i].idx = -1;
	for (auto i = 0; i < 7; i++)
		pPack->InvBody[i].idx = -1;
	for (auto i = 0; i < MaxBeltItems; i++)
		PackItemFullRejuv(pPack->SpdList + i, i);
	for (auto i = 1; i < 37; i++) {
		if (SpellDatVanilla[i] != -1) {
			pPack->pMemSpells |= 1ULL << (i - 1);
			pPack->pSplLvl[i] = 15;
		}
	}
	for (auto i = 0; i < 7; i++)
		pPack->InvBody[i].idx = -1;
	strcpy(pPack->pName, "TestPlayer");
	pPack->pClass = static_cast<uint8_t>(HeroClass::Rogue);
	pPack->pBaseStr = 20 + 35;
	pPack->pBaseMag = 15 + 55;
	pPack->pBaseDex = 30 + 220;
	pPack->pBaseVit = 20 + 60;
	pPack->pHPBase = ((20 + 10) << 6) + ((20 + 10) << 5) + 48 * 128 + (60 << 6);
	pPack->pMaxHPBase = pPack->pHPBase;
	pPack->pManaBase = (15 << 6) + (15 << 5) + 48 * 128 + (55 << 6);
	pPack->pMaxManaBase = pPack->pManaBase;

	PackItemUnique(pPack->InvBody + INVLOC_HEAD, 52);
	PackItemRing1(pPack->InvBody + INVLOC_RING_LEFT);
	PackItemRing2(pPack->InvBody + INVLOC_RING_RIGHT);
	PackItemAmulet(pPack->InvBody + INVLOC_AMULET);
	PackItemArmor(pPack->InvBody + INVLOC_CHEST);
	PackItemBow(pPack->InvBody + INVLOC_HAND_LEFT);

	PackItemStaff(pPack->InvList + PrepareInvSlot(pPack, 28, 2, 1));
	PackItemSword(pPack->InvList + PrepareInvSlot(pPack, 20, 1));

	pPack->_pNumInv = 2;

	SwapLE(*pPack);
}

void AssertPlayer(Player &player)
{
	ASSERT_EQ(CountU8(player._pSplLvl, 64), 23);
	ASSERT_EQ(Count8(player.InvGrid, InventoryGridCells), 9);
	ASSERT_EQ(CountItems(player.InvBody, NUM_INVLOC), 6);
	ASSERT_EQ(CountItems(player.InvList, InventoryGridCells), 2);
	ASSERT_EQ(CountItems(player.SpdList, MaxBeltItems), 8);
	ASSERT_EQ(CountItems(&player.HoldItem, 1), 0);

	ASSERT_EQ(player.position.tile.x, 75);
	ASSERT_EQ(player.position.tile.y, 68);
	ASSERT_EQ(player.position.future.x, 75);
	ASSERT_EQ(player.position.future.y, 68);
	ASSERT_EQ(player.plrlevel, 0);
	ASSERT_EQ(player.destAction, -1);
	ASSERT_STREQ(player._pName, "TestPlayer");
	ASSERT_EQ(player._pClass, HeroClass::Rogue);
	ASSERT_EQ(player._pBaseStr, 55);
	ASSERT_EQ(player._pStrength, 124);
	ASSERT_EQ(player._pBaseMag, 70);
	ASSERT_EQ(player._pMagic, 80);
	ASSERT_EQ(player._pBaseDex, 250);
	ASSERT_EQ(player._pDexterity, 281);
	ASSERT_EQ(player._pBaseVit, 80);
	ASSERT_EQ(player._pVitality, 90);
	ASSERT_EQ(player.getCharacterLevel(), 50);
	ASSERT_EQ(player._pStatPts, 0);
	ASSERT_EQ(player._pExperience, 1583495809);
	ASSERT_EQ(player._pGold, 0);
	ASSERT_EQ(player._pMaxHPBase.raw(), 12864);
	ASSERT_EQ(player._pHPBase.raw(), 12864);
	ASSERT_EQ(player.getBaseToBlock(), 20);
	ASSERT_EQ(player._pMaxManaBase.raw(), 11104);
	ASSERT_EQ(player._pManaBase.raw(), 11104);
	ASSERT_EQ(player._pMemSpells, 66309357295);
	ASSERT_EQ(player._pNumInv, 2);
	ASSERT_EQ(player.wReflections, 0);
	ASSERT_EQ(player.pTownWarps, 0);
	ASSERT_EQ(player.pDungMsgs, 0);
	ASSERT_EQ(player.pDungMsgs2, 0);
	ASSERT_EQ(player.pLvlLoad, 0);
	ASSERT_EQ(player.pDiabloKillLevel, 3);
	ASSERT_EQ(player.pManaShield, 0);
	ASSERT_EQ(player.pDamAcFlags, ItemSpecialEffectHf::None);

	ASSERT_EQ(player._pmode, 0);
	ASSERT_EQ(Count8(player.walkpath, MaxPathLengthPlayer), MaxPathLengthPlayer);
	ASSERT_EQ(player._pgfxnum, 36);
	ASSERT_EQ(player.AnimInfo.ticksPerFrame, 4);
	ASSERT_EQ(player.AnimInfo.tickCounterOfCurrentFrame, 1);
	ASSERT_EQ(player.AnimInfo.numberOfFrames, 20);
	ASSERT_EQ(player.AnimInfo.currentFrame, 0);
	ASSERT_EQ(player.queuedSpell.spellId, SpellID::Invalid);
	ASSERT_EQ(player.queuedSpell.spellType, SpellType::Invalid);
	ASSERT_EQ(player.queuedSpell.spellFrom, 0);
	ASSERT_EQ(player.inventorySpell, SpellID::Null);
	ASSERT_EQ(player._pRSpell, SpellID::Invalid);
	ASSERT_EQ(player._pRSplType, SpellType::Invalid);
	ASSERT_EQ(player._pSBkSpell, SpellID::Invalid);
	ASSERT_EQ(player._pAblSpells, 134217728);
	ASSERT_EQ(player._pScrlSpells, 0);
	ASSERT_EQ(player._pSpellFlags, SpellFlag::None);
	ASSERT_TRUE(player.UsesRangedWeapon());
	ASSERT_EQ(player._pBlockFlag, 0);
	ASSERT_EQ(player._pLightRad, 11);
	ASSERT_EQ(player._pDamageMod, 101);
	ASSERT_EQ(player._pHitPoints.raw(), 16640);
	ASSERT_EQ(player._pMaxHP.raw(), 16640);
	ASSERT_EQ(player._pMana.raw(), 14624);
	ASSERT_EQ(player._pMaxMana.raw(), 14624);
	ASSERT_EQ(player.getNextExperienceThreshold(), 1583495809);
	ASSERT_EQ(player._pMagResist, 75);
	ASSERT_EQ(player._pFireResist, 16);
	ASSERT_EQ(player._pLghtResist, 75);
	ASSERT_EQ(CountBool(player._pLvlVisited, NUMLEVELS), 0);
	ASSERT_EQ(CountBool(player._pSLvlVisited, NUMLEVELS), 0);
	ASSERT_EQ(player._pNFrames, 20);
	ASSERT_EQ(player._pWFrames, 8);
	ASSERT_EQ(player._pAFrames, 0);
	ASSERT_EQ(player._pAFNum, 0);
	ASSERT_EQ(player._pSFrames, 16);
	ASSERT_EQ(player._pSFNum, 12);
	ASSERT_EQ(player._pHFrames, 0);
	ASSERT_EQ(player._pDFrames, 20);
	ASSERT_EQ(player._pBFrames, 0);
	ASSERT_EQ(player._pIMinDam, 1);
	ASSERT_EQ(player._pIMaxDam, 14);
	ASSERT_EQ(player._pIAC, 115);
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
	ASSERT_EQ(player.pOriginalCathedral, 0);
}

TEST(Writehero, pfile_write_hero)
{
	LoadCoreArchives();
	LoadGameArchives();

	// The tests need spawn.mpq or diabdat.mpq
	if (!HaveMainData()) {
		GTEST_SKIP() << "MPQ assets (spawn.mpq or DIABDAT.MPQ) not found - skipping test";
	}

	const std::string savePath = paths::BasePath() + "multi_0.sv";
	paths::SetPrefPath(paths::BasePath());
	RemoveFile(savePath.c_str());

	gbVanilla = true;
	gbIsHellfire = false;
	gbIsSpawn = false;
	gbIsMultiplayer = true;
	gbIsHellfireSaveGame = false;
	leveltype = DTYPE_TOWN;
	giNumberOfLevels = 17;

	Players.resize(1);
	MyPlayerId = 0;
	MyPlayer = &Players[MyPlayerId];

	LoadSpellData();
	LoadPlayerDataFiles();
	LoadMonsterData();
	LoadItemData();
	_uiheroinfo info {};
	info.heroclass = HeroClass::Rogue;
	pfile_ui_save_create(&info);
	PlayerPack pks;
	PackPlayerTest(&pks);
	UnPackPlayer(pks, *MyPlayer);
	AssertPlayer(Players[0]);
	pfile_write_hero();

	uintmax_t fileSize;
	ASSERT_TRUE(GetFileSize(savePath.c_str(), &fileSize));
	const size_t size = static_cast<size_t>(fileSize);
	FILE *f = OpenFile(savePath.c_str(), "rb");
	ASSERT_TRUE(f != nullptr);
	const std::unique_ptr<char[]> data { new char[size] };
	ASSERT_EQ(std::fread(data.get(), size, 1, f), 1);
	std::fclose(f);

	std::vector<unsigned char> s(picosha2::k_digest_size);
	picosha2::hash256(data.get(), data.get() + size, s.begin(), s.end());
	// The hash changed because the MpqWriter now delegates to mpqfs_writer
	// which creates fresh archives (no in-place block management) and may
	// produce a different on-disk layout.  The file content is identical;
	// only the binary representation differs.
	// To regenerate: run this test, let it fail, and update the hash below.
	EXPECT_EQ(picosha2::bytes_to_hex_string(s.begin(), s.end()),
	    "e206d9233785e12fa222fe1550489ec2de19eaba99d6b5fee173c91f55af494b");
}

#ifndef UNPACKED_MPQS
ModIdentifier MakeMod(std::string_view name, uint8_t hashByte, bool whitelisted, std::string_view displayName = {}, std::string_view version = {})
{
	ModIdentifier mod;
	mod.name = std::string(name);
	mod.hash.fill(hashByte);
	mod.whitelisted = whitelisted;
	mod.manifest.name = std::string(displayName);
	mod.manifest.version = std::string(version);
	// Keep the save name the same no matter which mods are active
	mod.manifest.saveExtension = "tst";
	return mod;
}

/** @brief Reads the decoded "mods" file of the current save, or nothing if there isn't one. */
std::optional<std::string> ReadSavedMods()
{
	std::optional<SaveReader> archive = OpenSaveArchive(0);
	if (!archive)
		return std::nullopt;
	size_t size = 0;
	const std::unique_ptr<std::byte[]> data = ReadArchive(*archive, "mods", &size);
	if (data == nullptr)
		return std::nullopt;
	return std::string(reinterpret_cast<const char *>(data.get()), size);
}

TEST(Writehero, RecordsActiveModsInMultiplayerSaves)
{
	LoadCoreArchives();
	LoadGameArchives();

	// The tests need spawn.mpq or diabdat.mpq
	if (!HaveMainData()) {
		GTEST_SKIP() << "MPQ assets (spawn.mpq or DIABDAT.MPQ) not found - skipping test";
	}

	// Use a separate folder, as tests can run at the same time and share temporary file names
	const std::string saveDir = paths::BasePath() + "Test_Writehero_mods" DIRECTORY_SEPARATOR_STR;
	paths::SetPrefPath(saveDir);
	gbVanilla = false;
	gbIsHellfire = false;
	gbIsSpawn = false;
	gbIsMultiplayer = true;
	gbIsHellfireSaveGame = false;
	leveltype = DTYPE_TOWN;
	giNumberOfLevels = 17;

	Players.resize(1);
	MyPlayerId = 0;
	MyPlayer = &Players[MyPlayerId];

	LoadSpellData();
	LoadPlayerDataFiles();
	LoadMonsterData();
	LoadItemData();

	const std::string multiPath = saveDir + "multi_0.tst";
	const std::string singlePath = saveDir + "single_0.tst";
	RemoveFile(multiPath.c_str());
	RemoveFile(singlePath.c_str());

	const ModIdentifier builtin = MakeMod("clock", 0, /*whitelisted=*/true);
	const ModIdentifier first = MakeMod("zeta", 0xAB, /*whitelisted=*/false, "Zeta Mod", "1.2");
	const ModIdentifier second = MakeMod("alpha", 0x01, /*whitelisted=*/false);

	using namespace std::string_literals;
	const std::string firstEntry = std::string(32, '\xAB') + "\x04zeta\x08Zeta Mod\x03"s + "1.2"s;
	const std::string secondEntry = std::string(32, '\x01') + "\x05"s + "alpha\0\0"s;

	_uiheroinfo info {};
	info.heroclass = HeroClass::Rogue;

	// A new character is stamped right away: in load order and without whitelisted mods
	ActiveModIdentifiers = { first, builtin, second };
	ASSERT_TRUE(pfile_ui_save_create(&info));
	EXPECT_EQ(ReadSavedMods(), "\0\x02\0"s + firstEntry + secondEntry);

	// The hero can be used with the same mods, but not without them or in another order
	EXPECT_TRUE(CheckSavedMods(0).has_value());
	const auto getProblem = [](std::vector<ModIdentifier> mods) {
		ActiveModIdentifiers = std::move(mods);
		const std::expected<void, std::string> result = CheckSavedMods(0);
		return result.has_value() ? std::string() : result.error();
	};
	const std::string intro = "This hero can't be used with the current mods:\n";
	EXPECT_EQ(getProblem({ first }), intro + "alpha is not enabled");
	EXPECT_EQ(getProblem({ second }), intro + "Zeta Mod 1.2 is not enabled");
	EXPECT_EQ(getProblem({ second, builtin, first }), "This hero needs its mods in this order: Zeta Mod 1.2, alpha");

	// The hash is only mentioned if the version is the same
	const ModIdentifier otherVersion = MakeMod("zeta", 0xCD, /*whitelisted=*/false, "Zeta Mod", "1.3");
	EXPECT_EQ(getProblem({ otherVersion, second }), intro + "Zeta Mod 1.2 is needed, but Zeta Mod 1.3 is enabled");
	const ModIdentifier otherFile = MakeMod("zeta", 0xCD, /*whitelisted=*/false, "Zeta Mod", "1.2");
	EXPECT_EQ(getProblem({ otherFile, second }), intro + "Zeta Mod 1.2 is a different file (abababab is needed, but cdcdcdcd is enabled)");

	ActiveModIdentifiers = { second, builtin, first };

	// Saving updates the list
	ASSERT_TRUE(pfile_write_hero());
	EXPECT_EQ(ReadSavedMods(), "\0\x02\0"s + secondEntry + firstEntry);

	// Having no relevant mods is recorded as an empty list
	ActiveModIdentifiers = { builtin };
	ASSERT_TRUE(pfile_write_hero());
	EXPECT_EQ(ReadSavedMods(), "\0\0\0"s);

	// Mods can be added to a hero without any
	ActiveModIdentifiers = { first };
	EXPECT_TRUE(CheckSavedMods(0).has_value());

	// Heroes from before the mods were recorded are accepted
	gbVanilla = true;
	ASSERT_TRUE(pfile_write_hero());
	gbVanilla = false;
	EXPECT_EQ(ReadSavedMods(), std::nullopt);
	EXPECT_TRUE(CheckSavedMods(0).has_value());

	// Single player saves are not tracked
	gbIsMultiplayer = false;
	ActiveModIdentifiers = { first };
	ASSERT_TRUE(pfile_ui_save_create(&info));
	ASSERT_TRUE(FileExists(singlePath.c_str()));
	EXPECT_EQ(ReadSavedMods(), std::nullopt);

	ActiveModIdentifiers.clear();
	RemoveFile(multiPath.c_str());
	RemoveFile(singlePath.c_str());
}
#endif

} // namespace
} // namespace devilution
