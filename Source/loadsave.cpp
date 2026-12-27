/**
 * @file loadsave.cpp
 *
 * Implementation of save game functionality.
 */
#include "all.h"

static BYTE *tbuff ZERO;

static char BLoad()
{
	return *tbuff++;
}

static int WLoad()
{
	int rv = *tbuff++ << 24;
	rv |= *tbuff++ << 16;
	rv |= *tbuff++ << 8;
	rv |= *tbuff++;

	return rv;
}

static int ILoad()
{
	int rv = *tbuff++ << 24;
	rv |= *tbuff++ << 16;
	rv |= *tbuff++ << 8;
	rv |= *tbuff++;

	return rv;
}

static BOOL OLoad()
{
	if (*tbuff++ == TRUE)
		return TRUE;
	else
		return FALSE;
}

static void LoadPlayer(int i)
{
	memcpy(&plr[i], tbuff, sizeof(*plr) - (10 * sizeof(void *)));
	tbuff += sizeof(*plr) - (10 * sizeof(void *)); // omit last 10 pointers
}

static void LoadMonster(int i)
{
	memcpy(&monster[i], tbuff, sizeof(*monster) - (3 * sizeof(void *)));
	tbuff += sizeof(*monster) - (3 * sizeof(void *)); // omit last 3 pointers
	SyncMonsterAnim(i);
}

static void LoadMissile(int i)
{
	memcpy(&missile[i], tbuff, sizeof(*missile));
	tbuff += sizeof(*missile);
}

static void LoadObject(int i)
{
	memcpy(&object[i], tbuff, sizeof(*object));
	tbuff += sizeof(*object);
}

static void LoadItem(int i)
{
	memcpy(&item[i], tbuff, sizeof(*item));
	tbuff += sizeof(*item);
	GetItemFrm(i);
}

static void LoadPremium(int i)
{
	memcpy(&premiumitem[i], tbuff, sizeof(*premiumitem));
	tbuff += sizeof(*premiumitem);
}

static void LoadQuest(int i)
{
	memcpy(&quests[i], tbuff, sizeof(*quests));
	tbuff += sizeof(*quests);
	ReturnLvlX = WLoad();
	ReturnLvlY = WLoad();
	ReturnLvl = WLoad();
	ReturnLvlT = WLoad();
	DoomQuestState = WLoad();
}

static void LoadLighting(int i)
{
	memcpy(&LightList[i], tbuff, sizeof(*LightList));
	tbuff += sizeof(*LightList);
}

static void LoadVision(int i)
{
	memcpy(&VisionList[i], tbuff, sizeof(*VisionList));
	tbuff += sizeof(*VisionList);
}

static void LoadPortal(int i)
{
	memcpy(&portal[i], tbuff, sizeof(*portal));
	tbuff += sizeof(*portal);
}

#if VERSION == 100
PAD_NAMES(loadsave_LoadGame, 0, 0, 9, d)
#elif VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(loadsave_LoadGame, 0, 0, b, 4)
#endif
/**
 * @brief Load game state
 * @param firstflag Can be set to false if we are simply reloading the current game
 */
void LoadGame(BOOL firstflag)
{
	int j;
	BYTE *LoadBuff;
	DWORD dwLen;
	int i;
	char szName[MAX_PATH];
	int k;
	int _ViewX, _ViewY, _nummonsters, _numitems, _nummissiles, _nobjects;
	int unused; // VC4.2 needs the extra local for register allocation

	assert(gbMaxPlayers == 1);
	FreeGameMem();
	pfile_remove_temp_files();
	pfile_get_game_name(szName);
	LoadBuff = pfile_read(szName, &dwLen);
	tbuff = LoadBuff;

#ifdef HELLFIRE
	if (ILoad() != 'HELF')
#elif defined(SPAWN)
	if (ILoad() != 'SHAR')
#else
	if (ILoad() != 'RETL')
#endif
		app_fatal("Invalid save file");

	setlevel = OLoad();
	setlvlnum = WLoad();
	currlevel = WLoad();
	leveltype = WLoad();
	_ViewX = WLoad();
	_ViewY = WLoad();
	invflag = OLoad();
	chrflag = OLoad();
	_nummonsters = WLoad();
	_numitems = WLoad();
	_nummissiles = WLoad();
	_nobjects = WLoad();

	for (i = 0; i < NUMLEVELS; i++) {
		glSeedTbl[i] = ILoad();
		gnLevelTypeTbl[i] = WLoad();
	}

	LoadPlayer(myplr);

#ifdef HELLFIRE
	gnDifficulty = plr[myplr].pDifficulty;
	if (gnDifficulty < DIFF_NORMAL || gnDifficulty > DIFF_HELL)
		gnDifficulty = DIFF_NORMAL;
#endif
	for (i = 0; i < MAXQUESTS; i++)
		LoadQuest(i);
	for (i = 0; i < MAXPORTAL; i++)
		LoadPortal(i);

	LoadGameLevel(firstflag, ENTRY_LOAD);
	SyncInitPlr(myplr);
	SyncPlrAnim(myplr);

	ViewX = _ViewX;
	ViewY = _ViewY;
	nummonsters = _nummonsters;
	numitems = _numitems;
	nummissiles = _nummissiles;
	numobjects = _nobjects;

	for (i = 0; i < MAXMONSTERS; i++)
		monstkills[i] = ILoad();

	if (leveltype != DTYPE_TOWN) {
		for (i = 0; i < MAXMONSTERS; i++)
			monstactive[i] = WLoad();
		for (k = 0; k < nummonsters; k++)
			LoadMonster(monstactive[k]);
		for (i = 0; i < MAXMISSILES; i++)
			missileactive[i] = BLoad();
		for (i = 0; i < MAXMISSILES; i++)
			missileavail[i] = BLoad();
		for (j = 0; j < nummissiles; j++)
			LoadMissile(missileactive[j]);
		for (i = 0; i < MAXOBJECTS; i++)
			objectactive[i] = BLoad();
		for (i = 0; i < MAXOBJECTS; i++)
			objectavail[i] = BLoad();
		for (i = 0; i < numobjects; i++)
			LoadObject(objectactive[i]);
		for (i = 0; i < numobjects; i++)
			SyncObjectAnim(objectactive[i]);

		numlights = WLoad();

		for (i = 0; i < MAXLIGHTS; i++)
			lightactive[i] = BLoad();
		for (j = 0; j < numlights; j++)
			LoadLighting(lightactive[j]);

		visionid = WLoad();
		numvision = WLoad();

		for (j = 0; j < numvision; j++)
			LoadVision(j);
	}

	for (i = 0; i < MAXITEMS; i++)
		itemactive[i] = BLoad();
	for (i = 0; i < MAXITEMS; i++)
		itemavail[i] = BLoad();
	for (i = 0; i < numitems; i++)
		LoadItem(itemactive[i]);
	for (i = 0; i < 128; i++)
		UniqueItemFlag[i] = OLoad();

	for (j = 0; j < MAXDUNY; j++) {
		for (i = 0; i < MAXDUNX; i++)
			dLight[i][j] = BLoad();
	}
	for (i = 0; i < MAXDUNY; i++) {
		for (j = 0; j < MAXDUNX; j++)
			dFlags[j][i] = BLoad();
	}
	for (i = 0; i < MAXDUNY; i++) {
		for (j = 0; j < MAXDUNX; j++)
			dPlayer[j][i] = BLoad();
	}
	for (i = 0; i < MAXDUNY; i++) {
		for (j = 0; j < MAXDUNX; j++)
			dItem[j][i] = BLoad();
	}

	if (leveltype != DTYPE_TOWN) {
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				dMonster[j][i] = WLoad();
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				dDead[j][i] = BLoad();
		}
		for (j = 0; j < MAXDUNY; j++) {
			for (i = 0; i < MAXDUNX; i++)
				dObject[i][j] = BLoad();
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				dLight[j][i] = BLoad(); // BUGFIX: dLight got loaded already
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				dSaveLight[j][i] = BLoad();
		}
		for (i = 0; i < DMAXY; i++) {
			for (j = 0; j < DMAXX; j++)
				automapview[j][i] = OLoad();
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				dMissile[j][i] = BLoad();
		}
	}

	numpremium = WLoad();
	premiumlevel = WLoad();

	for (i = 0; i < SMITH_PREMIUM_ITEMS; i++)
		LoadPremium(i);

	automapflag = OLoad();
	AutoMapScale = WLoad();
	mem_free_dbg(LoadBuff);
	AutomapZoomReset();
	ResyncQuests();

	if (leveltype != DTYPE_TOWN)
		ProcessLightList();

	RedoPlayerVision();
	ProcessVisionList();
	missiles_process_charge();
	ResetPal();
	SetCursor_(CURSOR_HAND);
	gbProcessPlayers = TRUE;
}

static void BSave(char v)
{
	*tbuff++ = v;
}

static void WSave(int v)
{
	*tbuff++ = v >> 24;
	*tbuff++ = v >> 16;
	*tbuff++ = v >> 8;
	*tbuff++ = v;
}

static void ISave(int v)
{
	*tbuff++ = v >> 24;
	*tbuff++ = v >> 16;
	*tbuff++ = v >> 8;
	*tbuff++ = v;
}

static void OSave(BOOL v)
{
	if (v != FALSE)
		*tbuff++ = TRUE;
	else
		*tbuff++ = FALSE;
}

static void SavePlayer(int i)
{
	memcpy(tbuff, &plr[i], sizeof(*plr) - (10 * sizeof(void *)));
	tbuff += sizeof(*plr) - (10 * sizeof(void *)); // omit last 10 pointers
}

static void SaveMonster(int i)
{
	memcpy(tbuff, &monster[i], sizeof(*monster) - (3 * sizeof(void *)));
	tbuff += sizeof(*monster) - (3 * sizeof(void *)); // omit last 3 pointers
}

static void SaveMissile(int i)
{
	memcpy(tbuff, &missile[i], sizeof(*missile));
	tbuff += sizeof(*missile);
}

static void SaveObject(int i)
{
	memcpy(tbuff, &object[i], sizeof(*object));
	tbuff += sizeof(*object);
}

static void SaveItem(int i)
{
	memcpy(tbuff, &item[i], sizeof(*item));
	tbuff += sizeof(*item);
}

static void SavePremium(int i)
{
	memcpy(tbuff, &premiumitem[i], sizeof(*premiumitem));
	tbuff += sizeof(*premiumitem);
}

static void SaveQuest(int i)
{
	memcpy(tbuff, &quests[i], sizeof(*quests));
	tbuff += sizeof(*quests);
	WSave(ReturnLvlX);
	WSave(ReturnLvlY);
	WSave(ReturnLvl);
	WSave(ReturnLvlT);
	WSave(DoomQuestState);
}

static void SaveLighting(int i)
{
	memcpy(tbuff, &LightList[i], sizeof(*LightList));
	tbuff += sizeof(*LightList);
}

static void SaveVision(int i)
{
	memcpy(tbuff, &VisionList[i], sizeof(*VisionList));
	tbuff += sizeof(*VisionList);
}

static void SavePortal(int i)
{
	memcpy(tbuff, &portal[i], sizeof(*portal));
	tbuff += sizeof(*portal);
}

#if VERSION == 100
PAD_NAMES(loadsave_SaveGame, 0, 0, b, 8)
#elif VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(loadsave_SaveGame, 0, 0, 7, 8)
#endif
void SaveGame()
{
	int i, j;
	BYTE *SaveBuff;
	char szName[MAX_PATH];
#if VERSION != 100
	DWORD dwLen;
#endif

	assert(gbMaxPlayers == 1);
	SaveBuff = DiabloAllocPtr(codec_get_encoded_len(FILEBUFF));
	tbuff = SaveBuff;

#ifdef HELLFIRE
	ISave('HELF');
#elif defined(SPAWN)
	ISave('SHAR');
#else
	ISave('RETL');
#endif
	OSave(setlevel);
	WSave(setlvlnum);
	WSave(currlevel);
	WSave(leveltype);
	WSave(ViewX);
	WSave(ViewY);
	OSave(invflag);
	OSave(chrflag);
	WSave(nummonsters);
	WSave(numitems);
	WSave(nummissiles);
	WSave(numobjects);

	for (i = 0; i < NUMLEVELS; i++) {
		ISave(glSeedTbl[i]);
		WSave(gnLevelTypeTbl[i]);
	}

#ifdef HELLFIRE
	plr[myplr].pDifficulty = gnDifficulty;
#endif
	SavePlayer(myplr);

	for (i = 0; i < MAXQUESTS; i++)
		SaveQuest(i);
	for (i = 0; i < MAXPORTAL; i++)
		SavePortal(i);
	for (i = 0; i < MAXMONSTERS; i++)
		ISave(monstkills[i]);

	if (leveltype != DTYPE_TOWN) {
		for (i = 0; i < MAXMONSTERS; i++)
			WSave(monstactive[i]);
		for (j = 0; j < nummonsters; j++)
			SaveMonster(monstactive[j]);
		for (i = 0; i < MAXMISSILES; i++)
			BSave(missileactive[i]);
		for (i = 0; i < MAXMISSILES; i++)
			BSave(missileavail[i]);
		for (i = 0; i < nummissiles; i++)
			SaveMissile(missileactive[i]);
		for (i = 0; i < MAXOBJECTS; i++)
			BSave(objectactive[i]);
		for (i = 0; i < MAXOBJECTS; i++)
			BSave(objectavail[i]);
		for (j = 0; j < numobjects; j++)
			SaveObject(objectactive[j]);

		WSave(numlights);

		for (i = 0; i < MAXLIGHTS; i++)
			BSave(lightactive[i]);
		for (i = 0; i < numlights; i++)
			SaveLighting(lightactive[i]);

		WSave(visionid);
		WSave(numvision);

		for (i = 0; i < numvision; i++)
			SaveVision(i);
	}

	for (i = 0; i < MAXITEMS; i++)
		BSave(itemactive[i]);
	for (i = 0; i < MAXITEMS; i++)
		BSave(itemavail[i]);
	for (j = 0; j < numitems; j++)
		SaveItem(itemactive[j]);
	for (i = 0; i < 128; i++)
		OSave(UniqueItemFlag[i]);

	for (i = 0; i < MAXDUNY; i++) {
		for (j = 0; j < MAXDUNX; j++)
			BSave(dLight[j][i]);
	}
	for (i = 0; i < MAXDUNY; i++) {
		for (j = 0; j < MAXDUNX; j++)
			BSave(dFlags[j][i] & ~(BFLAG_MISSILE | BFLAG_VISIBLE | BFLAG_DEAD_PLAYER));
	}
	for (i = 0; i < MAXDUNY; i++) {
		for (j = 0; j < MAXDUNX; j++)
			BSave(dPlayer[j][i]);
	}
	for (i = 0; i < MAXDUNY; i++) {
		for (j = 0; j < MAXDUNX; j++)
			BSave(dItem[j][i]);
	}

#if VERSION == 100
	DWORD dwLen; // VC4.2 needs it declared here for register allocation
#endif
	if (leveltype != DTYPE_TOWN) {
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				WSave(dMonster[j][i]);
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				BSave(dDead[j][i]);
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				BSave(dObject[j][i]);
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				BSave(dLight[j][i]); // BUGFIX: dLight got saved already
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				BSave(dSaveLight[j][i]);
		}
		for (i = 0; i < DMAXY; i++) {
			for (j = 0; j < DMAXX; j++)
				OSave(automapview[j][i]);
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				BSave(dMissile[j][i]);
		}
	}

	WSave(numpremium);
	WSave(premiumlevel);

	for (i = 0; i < SMITH_PREMIUM_ITEMS; i++)
		SavePremium(i);

	OSave(automapflag);
	WSave(AutoMapScale);
	pfile_get_game_name(szName);
#if !defined(HELLFIRE) && VERSION < 105
	dwLen = tbuff - SaveBuff;
	pfile_write_save_file(szName, SaveBuff, dwLen, codec_get_encoded_len(dwLen));
#else
	dwLen = codec_get_encoded_len(tbuff - SaveBuff);
	pfile_write_save_file(szName, SaveBuff, tbuff - SaveBuff, dwLen);
#endif
	mem_free_dbg(SaveBuff);
	gbValidSaveFile = TRUE;
	pfile_rename_temp_to_perm();
	pfile_write_hero();
}

#if VERSION == 100
PAD_NAMES(loadsave_SaveLevel, 0, 0, 6, 7)
#elif VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(loadsave_SaveLevel, 0, 0, 8, b)
#endif
void SaveLevel()
{
	BYTE *SaveBuff;
	char szName[MAX_PATH];
#if VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
	int j, i;
	int unused, unused2, unused3, unused4, unused5, unused6, unused7, unused8; // VC4.2 needs the extra locals for register allocation
	DWORD dwLen;
#else
	DWORD dwLen;
	int j, i;
#endif

	assert(gbMaxPlayers == 1);
	if (currlevel == 0)
		glSeedTbl[0] = GetRndSeed();

	SaveBuff = DiabloAllocPtr(codec_get_encoded_len(FILEBUFF));
	tbuff = SaveBuff;

	if (leveltype != DTYPE_TOWN) {
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				BSave(dDead[j][i]);
		}
	}

	WSave(nummonsters);
	WSave(numitems);
	WSave(numobjects);

	if (leveltype != DTYPE_TOWN) {
		for (i = 0; i < MAXMONSTERS; i++)
			WSave(monstactive[i]);
		for (i = 0; i < nummonsters; i++)
			SaveMonster(monstactive[i]);
		for (i = 0; i < MAXOBJECTS; i++)
			BSave(objectactive[i]);
		for (i = 0; i < MAXOBJECTS; i++)
			BSave(objectavail[i]);
		for (i = 0; i < numobjects; i++)
			SaveObject(objectactive[i]);
	}

	for (i = 0; i < MAXITEMS; i++)
		BSave(itemactive[i]);
	for (i = 0; i < MAXITEMS; i++)
		BSave(itemavail[i]);
	for (j = 0; j < numitems; j++)
		SaveItem(itemactive[j]);

	for (j = 0; j < MAXDUNY; j++) {
		for (i = 0; i < MAXDUNX; i++)
			BSave(dFlags[i][j] & ~(BFLAG_MISSILE | BFLAG_VISIBLE | BFLAG_DEAD_PLAYER));
	}
	for (j = 0; j < MAXDUNY; j++) {
		for (i = 0; i < MAXDUNX; i++)
			BSave(dItem[i][j]);
	}

	if (leveltype != DTYPE_TOWN) {
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				WSave(dMonster[j][i]);
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				BSave(dObject[j][i]);
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				BSave(dLight[j][i]);
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				BSave(dSaveLight[j][i]);
		}
		for (i = 0; i < DMAXY; i++) {
			for (j = 0; j < DMAXX; j++)
				OSave(automapview[j][i]);
		}
		for (i = 0; i < MAXDUNY; i++) {
			for (j = 0; j < MAXDUNX; j++)
				BSave(dMissile[j][i]);
		}
	}

	assert(FILEBUFF >= tbuff - SaveBuff);
	GetTempLevelNames(szName);
#if !defined(HELLFIRE) && VERSION < 105
	dwLen = tbuff - SaveBuff;
	pfile_write_save_file(szName, SaveBuff, dwLen, codec_get_encoded_len(dwLen));
#else
	dwLen = codec_get_encoded_len(tbuff - SaveBuff);
	pfile_write_save_file(szName, SaveBuff, tbuff - SaveBuff, dwLen);
#endif
	mem_free_dbg(SaveBuff);

	if (!setlevel)
		plr[myplr]._pLvlVisited[currlevel] = TRUE;
	else
		plr[myplr]._pSLvlVisited[setlvlnum] = TRUE;
}

#if VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(loadsave_LoadLevel, 0, 0, 5, a)
#endif
void LoadLevel()
{
	BYTE *LoadBuff;
	char szName[MAX_PATH];
	DWORD dwLen;
	int i, ii, j;

	GetPermLevelNames(szName);
	LoadBuff = pfile_read(szName, &dwLen);
	tbuff = LoadBuff;

	if (leveltype != DTYPE_TOWN) {
		for (ii = 0; ii < MAXDUNY; ii++) {
			for (i = 0; i < MAXDUNX; i++)
				dDead[i][ii] = BLoad();
		}
		SyncUniqDead();
	}

	nummonsters = WLoad();
	i = WLoad(); // the original reads one count into a local
	numitems = i;
	numobjects = WLoad();

	if (leveltype != DTYPE_TOWN) {
		for (i = 0; i < MAXMONSTERS; i++)
			monstactive[i] = WLoad();
		for (ii = 0; ii < nummonsters; ii++)
			LoadMonster(monstactive[ii]);
		for (i = 0; i < MAXOBJECTS; i++)
			objectactive[i] = BLoad();
		for (i = 0; i < MAXOBJECTS; i++)
			objectavail[i] = BLoad();
		for (i = 0; i < numobjects; i++)
			LoadObject(objectactive[i]);
		for (i = 0; i < numobjects; i++)
			SyncObjectAnim(objectactive[i]);
	}

	for (i = 0; i < MAXITEMS; i++)
		itemactive[i] = BLoad();
	for (i = 0; i < MAXITEMS; i++)
		itemavail[i] = BLoad();
	for (i = 0; i < numitems; i++)
		LoadItem(itemactive[i]);

	for (j = 0; j < MAXDUNY; j++) {
		for (i = 0; i < MAXDUNX; i++)
			dFlags[i][j] = BLoad();
	}
	for (j = 0; j < MAXDUNY; j++) {
		for (i = 0; i < MAXDUNX; i++)
			dItem[i][j] = BLoad();
	}

	if (leveltype != DTYPE_TOWN) {
		for (j = 0; j < MAXDUNY; j++) {
			for (i = 0; i < MAXDUNX; i++)
				dMonster[i][j] = WLoad();
		}
		for (j = 0; j < MAXDUNY; j++) {
			for (i = 0; i < MAXDUNX; i++)
				dObject[i][j] = BLoad();
		}
		for (j = 0; j < MAXDUNY; j++) {
			for (i = 0; i < MAXDUNX; i++)
				dLight[i][j] = BLoad();
		}
		for (j = 0; j < MAXDUNY; j++) {
			for (i = 0; i < MAXDUNX; i++)
				dSaveLight[i][j] = BLoad();
		}
		for (j = 0; j < DMAXY; j++) {
			for (i = 0; i < DMAXX; i++)
				automapview[i][j] = OLoad();
		}
		for (j = 0; j < MAXDUNY; j++) {
			for (i = 0; i < MAXDUNX; i++)
				dMissile[i][j] = 0; /// BUGFIX: supposed to load saved missiles with "BLoad()"?
		}
	}

	AutomapZoomReset();
	ResyncQuests();
	SyncPortals();
	dolighting = TRUE;

	for (i = 0; i < MAX_PLRS; i++) {
		if (plr[i].plractive && currlevel == plr[i].plrlevel)
			LightList[plr[i]._plid]._lunflag = TRUE;
	}

	mem_free_dbg(LoadBuff);
}
