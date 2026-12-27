/**
 * @file pfile.cpp
 *
 * Implementation of the save game encoding functionality.
 */
#include "all.h"
#include "../3rdParty/Storm/Source/storm.h"
#include "../DiabloUI/diabloui.h"

static const char szGameName[] = "game";
static const char szHeroName[] = "hero";
static const char szPermLevel[] = "perml%02d";
static const char szPermSetLevel[] = "perms%02d";
static const char szTempLevel[] = "templ%02d";
static const char szTempSetLevel[] = "temps%02d";

#ifdef SPAWN
#define PASSWORD_SINGLE "adslhfb1"
#define PASSWORD_MULTI "lshbkfg1"
#else
#define PASSWORD_SINGLE "xrgyrkj1"
#define PASSWORD_MULTI "szqnlsk1"
#endif

/** List of character names for the character selection screen. */
#ifdef HELLFIRE
static char hero_names[MAX_CHARACTERS + 1][PLR_NAME_LEN] = { 0 };
#else
static char hero_names[MAX_CHARACTERS][PLR_NAME_LEN] ZERO;
#endif
BOOL gbValidSaveFile ZERO;
#ifdef HELLFIRE
BOOL gbLoadGame = 0;
#endif

#if VERSION == 100
PAD_NAMES(pfile_pfile_check_available_space, 0, 0, 0, 3)
#endif
static void pfile_check_available_space(char *pszDir)
{
	DWORD SectorsPerCluster;
	char *s;
	BOOL hasSpace;
	DWORD TotalNumberOfClusters, BytesPerSector, NumberOfFreeClusters;

	assert(pszDir);
	s = pszDir;
	while (*s) {
		if (*s++ != '\\')
			continue;
		*s = '\0';
		break;
	}

	hasSpace = GetDiskFreeSpace(pszDir, &SectorsPerCluster, &BytesPerSector, &NumberOfFreeClusters, &TotalNumberOfClusters);
	if (hasSpace) {
		// 10MB is the amount hardcoded in the error dialog
		if ((__int64)SectorsPerCluster * BytesPerSector * NumberOfFreeClusters < (__int64)(10 << 20))
			hasSpace = FALSE;
	}

	if (!hasSpace)
		DiskFreeDlg(pszDir);
}

void pfile_init_save_directory()
{
	DWORD len;
	char Buffer[MAX_PATH];

#if VERSION >= 105
	len = GetWindowsDirectory(Buffer, sizeof(Buffer));
	if (!len)
		goto fail;
	pfile_check_available_space(Buffer);
	len = GetModuleFileName(ghInst, Buffer, sizeof(Buffer));
	if (!len) {
	fail:
		app_fatal("Unable to initialize save directory");
		return;
	}
	pfile_check_available_space(Buffer);
#else
	len = GetWindowsDirectory(Buffer, sizeof(Buffer));
	if (len) {
		pfile_check_available_space(Buffer);
		len = GetModuleFileName(ghInst, Buffer, sizeof(Buffer));
	}

	if (!len)
		app_fatal("Unable to initialize save directory");
	else
		pfile_check_available_space(Buffer);
#endif
}

static char *GetSaveDirectory(char *dst, int dst_size, DWORD save_num)
{
	DWORD dirLen;
	char FileName[MAX_PATH];
	const char *savename;

	assert(dst);
	assert(dst_size >= MAX_PATH);
	// BUGFIX: ignores dst_size and uses MAX_PATH instead
	if (gbMaxPlayers > 1) {
#ifdef SPAWN
		savename = "\\slinfo_%d.drv";
#else
		savename = "\\dlinfo_%d.drv";
#endif
		dirLen = GetWindowsDirectory(dst, MAX_PATH);
	} else {
		char *s;
#ifdef SPAWN
		savename = "\\spawn_%d.sv";
#else
		savename = "\\single_%d.sv";
#endif
		dirLen = GetModuleFileName(ghInst, dst, MAX_PATH);
		s = strrchr(dst, '\\');
		if (s)
			*s = '\0';
	}

	if (!dirLen)
		app_fatal("Unable to get save directory");

	sprintf(FileName, savename, save_num);
	strcat(dst, FileName);
	return _strlwr(dst);
}

#ifdef HELLFIRE
static void pfile_get_save_path(char *pszBuf, DWORD dwBufSize, DWORD save_num, BOOL hellfire)
#else
static void pfile_get_save_path(char *pszBuf, DWORD dwBufSize, DWORD save_num)
#endif
{
	const char *fmt;
	DWORD plen;
	char *s;
	char path[MAX_PATH];

#ifdef HELLFIRE
	if (gbMaxPlayers > 1) {
		if (!hellfire)
			fmt = "\\dlinfo_%d.drv";
		else
			fmt = "\\hrinfo_%d.drv";

		plen = GetWindowsDirectory(pszBuf, MAX_PATH);
	} else {
		if (!hellfire)
			fmt = "\\single_%d.sv";
		else
			fmt = "\\single_%d.hsv";
#else
#ifdef SPAWN
	fmt = "\\share_%d.sv";

	if (gbMaxPlayers <= 1)
		fmt = "\\spawn_%d.sv";
#else
	fmt = "\\multi_%d.sv";

	if (gbMaxPlayers <= 1)
		fmt = "\\single_%d.sv";
#endif
#endif

		// BUGFIX: ignores dwBufSize and uses MAX_PATH instead
		plen = GetModuleFileName(ghInst, pszBuf, MAX_PATH);
		s = strrchr(pszBuf, '\\');
		if (s)
			*s = '\0';
#ifdef HELLFIRE
	}
#endif

	if (!plen)
		app_fatal("Unable to get save directory");

	sprintf(path, fmt, save_num);
	strcat(pszBuf, path);
	_strlwr(pszBuf);
}

static DWORD pfile_get_save_num_from_name(const char *name)
{
	DWORD i;

	for (i = 0; i < MAX_CHARACTERS; i++) {
		if (!_strcmpi(hero_names[i], name))
			break;
	}

	return i;
}

static BOOL __stdcall pfile_get_file_name(DWORD lvl, char *dst)
{
	const char *fmt;

	if (gbMaxPlayers > 1) {
		if (lvl)
			return FALSE;
		fmt = szHeroName;
	} else {
		if (lvl < NUMLEVELS)
			fmt = szPermLevel;
		else if (lvl < NUMLEVELS * 2) {
			lvl -= NUMLEVELS;
			fmt = szPermSetLevel;
		} else if (lvl == NUMLEVELS * 2)
			fmt = szGameName;
		else if (lvl == NUMLEVELS * 2 + 1)
			fmt = szHeroName;
		else
			return FALSE;
	}
	sprintf(dst, fmt, lvl);
	return TRUE;
}

#if VERSION == 100
PAD_NAMES(pfile_pfile_read_hero, 0, 0, 1, 5)
#endif
static BOOL pfile_read_hero(HANDLE archive, PkPlayerStruct *pPack)
{
	HANDLE file;
	BOOL decoded;
	DWORD dwlen, nSize;
	BYTE *buf;

	assert(pPack);
	if (!SFileOpenFileEx(archive, szHeroName, 0, &file)) {
		return FALSE;
	} else {
		buf = NULL;
		BOOL ret = FALSE;
		char password[16] = PASSWORD_SINGLE;
		nSize = 16;

		if (gbMaxPlayers > 1)
#if VERSION < 108
			GetComputerName(password, &nSize);
#else
			strcpy(password, PASSWORD_MULTI);
#endif

		dwlen = SFileGetFileSize(file, NULL);
		if (dwlen) {
			DWORD read;
			buf = DiabloAllocPtr(dwlen);
			if (SFileReadFile(file, buf, dwlen, &read, NULL)) {
				assert(read == dwlen);
				decoded = TRUE;
				read = codec_decode(buf, dwlen, password);
#if VERSION >= 108
				if (!read && gbMaxPlayers > 1) {
					GetComputerName(password, &nSize);
					if (SFileSetFilePointer(file, 0, NULL, FILE_BEGIN) || !SFileReadFile(file, buf, dwlen, &read, NULL))
						decoded = FALSE;
					else
						read = codec_decode(buf, dwlen, password);
				}
#endif
				if (decoded && read == sizeof(*pPack)) {
					memcpy(pPack, buf, sizeof(*pPack));
					ret = TRUE;
				}
			}
		}
		if (buf)
			mem_free_dbg(buf);
		SFileCloseFile(file);
		return ret;
	}
}

static void pfile_encode_hero(const PkPlayerStruct *pPack)
{
	DWORD packed_len;
	BYTE *packed;
	char password[16] = PASSWORD_SINGLE;

#if VERSION < 108
	DWORD size = 16;
	if (gbMaxPlayers > 1)
		GetComputerName(password, &size);
#else
	if (gbMaxPlayers > 1)
		strcpy(password, PASSWORD_MULTI);
#endif

	packed_len = codec_get_encoded_len(sizeof(*pPack));
	packed = (BYTE *)DiabloAllocPtr(packed_len);
	memcpy(packed, pPack, sizeof(*pPack));
	codec_encode(packed, sizeof(*pPack), packed_len, password);
	mpqapi_write_file(szHeroName, packed, packed_len);
	mem_free_dbg(packed);
}

#if VERSION == 100
/**
 * @brief Strip the items from a multiplayer hero whose save file was changed outside of the game
 * @param showFixedMsg Display a dialog if a save file was corrected
 */
static BOOL pfile_check_save_file(BOOL *showFixedMsg, DWORD save_num)
{
	HANDLE archive;
	char FileName[MAX_PATH];
	PkPlayerStruct pkplr;

	if (gbMaxPlayers == 1)
		return TRUE;

	GetSaveDirectory(FileName, sizeof(FileName), save_num);
	if (mpqapi_check_time(FileName, save_num))
		return TRUE;

	archive = NULL;
	if (!SFileOpenArchive(FileName, 0x7000, FS_PC, &archive))
		return TRUE;
	if (!pfile_read_hero(archive, &pkplr))
		pkplr.pName[0] = '\0';
	else
		ClearPackItems(&pkplr);
	SFileCloseArchive(archive);
	archive = NULL;

	if (pkplr.pName[0] != '\0') {
		if (!OpenMPQ(FileName, TRUE, save_num))
			return FALSE;
		pfile_encode_hero(&pkplr);
		mpqapi_flush_and_close(FileName, TRUE, save_num);
		mpqapi_store_creation_time(FileName, save_num);
	} else {
		mpqapi_set_hidden(FileName, FALSE);
		DeleteFile(FileName);
	}

	if (showFixedMsg != NULL && *showFixedMsg) {
		*showFixedMsg = FALSE;
		UiMessageBoxCallback(ghMainWnd, "A problem with your saved game file has been detected.The file has been fixed, but changes to it may have occurred.", "Diablo", MB_OK);
	}

	return TRUE;
}

static BOOL pfile_open_archive(BOOL update, DWORD save_num)
{
	char FileName[MAX_PATH];

	if (pfile_check_save_file(NULL, save_num)) {
		GetSaveDirectory(FileName, sizeof(FileName), save_num);
		if (OpenMPQ(FileName, gbMaxPlayers > 1, save_num))
			return TRUE;
	}

	if (update && gbMaxPlayers > 1)
		mpqapi_store_default_time(save_num);
	return FALSE;
}
#else
static BOOL pfile_open_archive(BOOL update, DWORD save_num)
{
	char FileName[MAX_PATH];

#ifdef HELLFIRE
	pfile_get_save_path(FileName, sizeof(FileName), save_num, TRUE);
	if (OpenMPQ(FileName, gbMaxPlayers > 1, save_num))
#elif VERSION < 108
	GetSaveDirectory(FileName, sizeof(FileName), save_num);
	if (OpenMPQ(FileName, gbMaxPlayers > 1, save_num))
#else
	pfile_get_save_path(FileName, sizeof(FileName), save_num);
	if (OpenMPQ(FileName, FALSE, save_num))
#endif
		return TRUE;

	if (update && gbMaxPlayers > 1)
		mpqapi_store_default_time(save_num);
	return FALSE;
}
#endif

static void pfile_flush(BOOL is_single_player, DWORD save_num)
{
	char FileName[MAX_PATH];

#ifdef HELLFIRE
	pfile_get_save_path(FileName, sizeof(FileName), save_num, TRUE);
#elif VERSION < 108
	GetSaveDirectory(FileName, sizeof(FileName), save_num);
#else
	pfile_get_save_path(FileName, sizeof(FileName), save_num);
#endif

	mpqapi_flush_and_close(FileName, is_single_player, save_num);
}

/**
 * @param showFixedMsg Display a dialog if a save file was corrected (deprecated)
 */
static HANDLE pfile_open_save_archive(BOOL *showFixedMsg, DWORD save_num)
{
	char SrcStr[MAX_PATH];
	HANDLE archive;

#if VERSION == 100
	if (!pfile_check_save_file(showFixedMsg, save_num))
		return NULL;
#endif
#ifdef HELLFIRE
	pfile_get_save_path(SrcStr, sizeof(SrcStr), save_num, TRUE);
#elif VERSION < 108
	GetSaveDirectory(SrcStr, sizeof(SrcStr), save_num);
#else
	pfile_get_save_path(SrcStr, sizeof(SrcStr), save_num);
#endif
	if (SFileOpenArchive(SrcStr, 0x7000, FS_PC, &archive))
		return archive;
	return NULL;
}

static void pfile_SFileCloseArchive(HANDLE hsArchive)
{
	SFileCloseArchive(hsArchive);
}

static BOOL pfile_archive_contains_game(HANDLE hsArchive, DWORD save_num)
{
	HANDLE file;

#ifdef HELLFIRE
	DWORD read, size;
	BOOL ret = FALSE;
	gbLoadGame = FALSE;
#endif

	assert(save_num < MAX_CHARACTERS);
	if (gbMaxPlayers != 1)
		return FALSE;

	if (!SFileOpenFileEx(hsArchive, szGameName, 0, &file))
		return FALSE;

#ifdef HELLFIRE
	DWORD dwlen = SFileGetFileSize(file, NULL);
	if (!dwlen)
		app_fatal("Invalid save file");

	BYTE *ptr = DiabloAllocPtr(dwlen + 8);
	BYTE *buf = ptr + 4;

	if (SFileReadFile(file, buf, dwlen, &read, NULL)) {
		if (read == dwlen) {
			char password[16] = PASSWORD_SINGLE;
			size = 16;
			if (gbMaxPlayers > 1)
				GetComputerName(password, &size);
			gbLoadGame = TRUE;
			if (codec_decode(buf, dwlen, password)) {
				int magic = *buf << 24;
				buf++;
				magic |= *buf << 16;
				buf++;
				magic |= *buf << 8;
				buf++;
				magic |= *buf;
				if (magic == 'HELF') {
					ret = TRUE;
				}
			}
		}
	}

	if (ptr)
		mem_free_dbg(ptr);
	SFileCloseFile(file);
	return ret;
#else
	SFileCloseFile(file);
	return TRUE;
#endif
}

void pfile_write_hero()
{
	DWORD save_num;
	PkPlayerStruct pkplr;

	assert(myplr >= 0 && myplr < MAX_PLRS);
	save_num = pfile_get_save_num_from_name(plr[myplr]._pName);
	if (pfile_open_archive(TRUE, save_num)) {
#if VERSION < 107
		PackPlayer(&pkplr, myplr);
#else
		PackPlayer(&pkplr, myplr, gbMaxPlayers == 1);
#endif
		pfile_encode_hero(&pkplr);
		pfile_flush(gbMaxPlayers == 1, save_num);
	}
}

#if VERSION >= 105
BOOL pfile_create_player_description(char *dst, DWORD len)
{
	char desc[128];
	_uiheroinfo uihero;

	myplr = 0;
	pfile_read_player_from_save();
	game_2_ui_player(plr, &uihero, gbValidSaveFile);
	UiSetupPlayerInfo(gszHero, &uihero, GAME_ID);

	if (dst != NULL && len) {
		if (UiCreatePlayerDescription(&uihero, GAME_ID, desc) == 0)
			return FALSE;
		SStrCopy(dst, desc, len);
	}
	return TRUE;
}

BOOL pfile_rename_hero(const char *name_1, const char *name_2)
{
	int i;
	DWORD save_num;
	_uiheroinfo uihero;
#if VERSION < 108

#if VERSION >= 107
	if (pfile_get_save_num_from_name(name_2) != MAX_CHARACTERS)
		return FALSE;

	for (i = 0;; i++) {
		if (i == MAX_PLRS)
			return FALSE;
		if (!_strcmpi(name_1, plr[i]._pName))
			break;
	}
#else
	for (i = 0; i < MAX_PLRS; i++) {
		if (!_strcmpi(name_1, plr[i]._pName))
			break;
	}
	if (i == MAX_PLRS)
		return FALSE;
#endif
#else
	BOOL found = FALSE;

	if (pfile_get_save_num_from_name(name_2) == MAX_CHARACTERS) {
		for (i = 0; i != MAX_PLRS; i++) {
			if (!_strcmpi(name_1, plr[i]._pName)) {
				found = TRUE;
				break;
			}
		}
	}

	if (!found)
		return FALSE;
#endif
	save_num = pfile_get_save_num_from_name(name_1);
#if VERSION >= 107
	if (save_num == MAX_CHARACTERS)
		return FALSE;
#endif

	SStrCopy(hero_names[save_num], name_2, PLR_NAME_LEN);
	SStrCopy(plr[i]._pName, name_2, PLR_NAME_LEN);
	if (!_strcmpi(gszHero, name_1))
		SStrCopy(gszHero, name_2, sizeof(gszHero));
	game_2_ui_player(plr, &uihero, gbValidSaveFile);
	UiSetupPlayerInfo(gszHero, &uihero, GAME_ID);
	pfile_write_hero();
	return TRUE;
}
#endif

void pfile_flush_W()
{
	pfile_flush(TRUE, pfile_get_save_num_from_name(plr[myplr]._pName));
}

static char pfile_get_player_class(unsigned int player_class_nr)
{
	char pc_class;

	if (player_class_nr == UI_WARRIOR)
		pc_class = PC_WARRIOR;
	else if (player_class_nr == UI_ROGUE)
		pc_class = PC_ROGUE;
#ifdef HELLFIRE
	else if (player_class_nr == 3)
		pc_class = PC_MONK;
	else if (player_class_nr == 4)
		pc_class = PC_BARD;
#if HELLFIRE >= 101
	else if (player_class_nr == 5)
		pc_class = PC_BARBARIAN;
#endif
#endif
	else
		pc_class = PC_SORCERER;
	return pc_class;
}

static BYTE game_2_ui_class(const PlayerStruct *p)
{
	BYTE uiclass;
	if (p->_pClass == PC_WARRIOR)
		uiclass = UI_WARRIOR;
	else if (p->_pClass == PC_ROGUE)
		uiclass = UI_ROGUE;
#ifdef HELLFIRE
	else if (p->_pClass == PC_MONK)
		uiclass = UI_MONK;
	else if (p->_pClass == PC_BARD)
		uiclass = UI_BARD;
#if HELLFIRE >= 101
	else if (p->_pClass == PC_BARBARIAN)
		uiclass = UI_BARBARIAN;
#endif
#endif
	else
		uiclass = UI_SORCERER;

	return uiclass;
}

void game_2_ui_player(const PlayerStruct *p, _uiheroinfo *heroinfo, BOOL bHasSaveFile)
{
	ZeroMemory(heroinfo, sizeof(*heroinfo));
	strncpy(heroinfo->name, p->_pName, sizeof(heroinfo->name) - 1);
	heroinfo->name[sizeof(heroinfo->name) - 1] = '\0';
	heroinfo->level = p->_pLevel;
	heroinfo->heroclass = game_2_ui_class(p);
	heroinfo->strength = p->_pStrength;
	heroinfo->magic = p->_pMagic;
	heroinfo->dexterity = p->_pDexterity;
	heroinfo->vitality = p->_pVitality;
	heroinfo->gold = p->_pGold;
	heroinfo->hassaved = bHasSaveFile;
	heroinfo->herorank = p->pDiabloKillLevel;
#ifdef SPAWN
	heroinfo->spawned = TRUE;
#else
	heroinfo->spawned = FALSE;
#endif
}

BOOL __stdcall pfile_ui_set_hero_infos(BOOL(__stdcall *ui_add_hero_info)(_uiheroinfo *))
{
	DWORD i, save_num;
	char FileName[MAX_PATH];
	char NewFileName[MAX_PATH];
	BOOL showFixedMsg;

	ZeroMemory(hero_names, sizeof(hero_names));
#if VERSION >= 108
	if (gbMaxPlayers > 1) {
		for (i = 0, save_num = 0; i < MAX_CHARACTERS && save_num < MAX_CHARACTERS; i++) {
			struct _OFSTRUCT ReOpenBuff;
			const char *s;

			GetSaveDirectory(FileName, sizeof(FileName), i);
			s = strrchr(FileName, '\\') + 1;
			if (s == (const char *)1)
				continue;
			if (OpenFile(FileName, &ReOpenBuff, OF_EXIST) == HFILE_ERROR)
				continue;
			if (!SRegLoadString("Diablo\\Converted", s, 0, NewFileName, sizeof(NewFileName))) {
				while (save_num < MAX_CHARACTERS) {
					pfile_get_save_path(NewFileName, sizeof(NewFileName), save_num++);
					if (OpenFile(NewFileName, &ReOpenBuff, OF_EXIST) == HFILE_ERROR) {
						if (CopyFile(FileName, NewFileName, TRUE)) {
							DWORD attrib;
							SRegSaveString("Diablo\\Converted", s, 0, NewFileName);
							attrib = GetFileAttributes(NewFileName);
							if (attrib != INVALID_FILE_ATTRIBUTES) {
								attrib &= ~(FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
								SetFileAttributes(NewFileName, attrib);
							}
						}
						break;
					}
				}
			}
		}
	}
#endif

	showFixedMsg = TRUE;
	for (i = 0; i < MAX_CHARACTERS; i++) {
		PkPlayerStruct pkplr;
		HANDLE archive = pfile_open_save_archive(&showFixedMsg, i);
		if (archive) {
			BOOL loaded = pfile_read_hero(archive, &pkplr);
			if (loaded) {
				_uiheroinfo uihero;
				strcpy(hero_names[i], pkplr.pName);
				UnPackPlayer(&pkplr, 0, FALSE);
				game_2_ui_player(plr, &uihero, pfile_archive_contains_game(archive, i));
				ui_add_hero_info(&uihero);
			}
			pfile_SFileCloseArchive(archive);
		}
	}

	return TRUE;
}

#if VERSION == 100
PAD_NAMES(pfile_pfile_ui_set_class_stats, 0, 0, 0, c)
#elif VERSION == 104 && !defined(HELLFIRE)
PAD_NAMES(pfile_pfile_ui_set_class_stats, 0, 0, 1, 8)
#endif
BOOL __stdcall pfile_ui_set_class_stats(unsigned int player_class_nr, _uidefaultstats *class_stats)
{
	int c;

	c = pfile_get_player_class(player_class_nr);
	class_stats->strength = StrengthTbl[c];
	class_stats->magic = MagicTbl[c];
	class_stats->dexterity = DexterityTbl[c];
	class_stats->vitality = VitalityTbl[c];
	return TRUE;
}

BOOL __stdcall pfile_ui_save_create(_uiheroinfo *heroinfo)
{
	DWORD save_num;
	PkPlayerStruct pkplr;

	save_num = pfile_get_save_num_from_name(heroinfo->name);
#ifdef HELLFIRE
	if (save_num >= MAX_CHARACTERS) {
#else
	if (save_num == MAX_CHARACTERS) {
#endif
		for (save_num = 0; save_num < MAX_CHARACTERS; save_num++) {
			if (!hero_names[save_num][0])
				break;
		}
	}
#ifdef HELLFIRE
	if (save_num >= MAX_CHARACTERS)
#else
	if (save_num == MAX_CHARACTERS)
#endif
		return FALSE;
	if (!pfile_open_archive(FALSE, save_num))
		return FALSE;
	mpqapi_remove_hash_entries(pfile_get_file_name);
	strncpy(hero_names[save_num], heroinfo->name, PLR_NAME_LEN);
	hero_names[save_num][PLR_NAME_LEN - 1] = '\0';
	CreatePlayer(0, pfile_get_player_class(heroinfo->heroclass));
	strncpy(plr[0]._pName, heroinfo->name, PLR_NAME_LEN);
	plr[0]._pName[PLR_NAME_LEN - 1] = '\0';
#if VERSION < 107
	PackPlayer(&pkplr, 0);
#else
	PackPlayer(&pkplr, 0, TRUE);
#endif
	pfile_encode_hero(&pkplr);
	game_2_ui_player(&plr[0], heroinfo, FALSE);
	pfile_flush(TRUE, save_num);
	return TRUE;
}

BOOL __stdcall pfile_delete_save(_uiheroinfo *hero_info)
{
	DWORD save_num;
	char FileName[MAX_PATH];

	save_num = pfile_get_save_num_from_name(hero_info->name);
	if (save_num < MAX_CHARACTERS) {
		hero_names[save_num][0] = '\0';
#ifdef HELLFIRE
		pfile_get_save_path(FileName, sizeof(FileName), save_num, TRUE);
#elif VERSION < 108
		GetSaveDirectory(FileName, sizeof(FileName), save_num);
#else
		pfile_get_save_path(FileName, sizeof(FileName), save_num);
#endif
		DeleteFile(FileName);
	}
	return TRUE;
}

void pfile_read_player_from_save()
{
	DWORD save_num;
	HANDLE archive;
	PkPlayerStruct pkplr;

	assert(myplr >= 0 && myplr < MAX_PLRS);
	save_num = pfile_get_save_num_from_name(gszHero);
	assert(save_num != MAX_CHARACTERS);
	archive = pfile_open_save_archive(NULL, save_num);
	if (archive == NULL)
		app_fatal("Unable to open archive");
	if (!pfile_read_hero(archive, &pkplr))
		app_fatal("Unable to load character");

	UnPackPlayer(&pkplr, myplr, FALSE);
	gbValidSaveFile = pfile_archive_contains_game(archive, save_num);
	pfile_SFileCloseArchive(archive);
}

void GetTempLevelNames(char *szTemp)
{
	// BUGFIX: function call has no purpose
	pfile_get_save_num_from_name(plr[myplr]._pName);
	if (setlevel)
		sprintf(szTemp, szTempSetLevel, setlvlnum);
	else
		sprintf(szTemp, szTempLevel, currlevel);
}

void GetPermLevelNames(char *szPerm)
{
	DWORD save_num;
	BOOL has_file;

	save_num = pfile_get_save_num_from_name(plr[myplr]._pName);
	assert(save_num < MAX_CHARACTERS);
	assert(gbMaxPlayers == 1);
	GetTempLevelNames(szPerm);
	if (!pfile_open_archive(FALSE, save_num))
		app_fatal("Unable to read to save file archive");

	has_file = mpqapi_has_file(szPerm);
	pfile_flush(TRUE, save_num);
	if (!has_file) {
		if (setlevel)
			sprintf(szPerm, szPermSetLevel, setlvlnum);
		else
			sprintf(szPerm, szPermLevel, currlevel);
	}
}

void pfile_get_game_name(char *dst)
{
	DWORD save_num = pfile_get_save_num_from_name(plr[myplr]._pName);
	assert(save_num < MAX_CHARACTERS);
	assert(gbMaxPlayers == 1);
	strcpy(dst, szGameName);
}

static BOOL __stdcall GetPermSaveNames(DWORD dwIndex, char *szPerm)
{
	const char *fmt;

	assert(gbMaxPlayers == 1);
	if (dwIndex < NUMLEVELS)
		fmt = szPermLevel;
	else if (dwIndex < NUMLEVELS * 2) {
		dwIndex -= NUMLEVELS;
		fmt = szPermSetLevel;
	} else
		return FALSE;

	sprintf(szPerm, fmt, dwIndex);
	return TRUE;
}

static BOOL __stdcall GetTempSaveNames(DWORD dwIndex, char *szTemp)
{
	const char *fmt;

	assert(gbMaxPlayers == 1);
	if (dwIndex < NUMLEVELS)
		fmt = szTempLevel;
	else if (dwIndex < NUMLEVELS * 2) {
		dwIndex -= NUMLEVELS;
		fmt = szTempSetLevel;
	} else
		return FALSE;

	sprintf(szTemp, fmt, dwIndex);
	return TRUE;
}

void pfile_remove_temp_files()
{
	if (gbMaxPlayers <= 1) {
		DWORD save_num = pfile_get_save_num_from_name(plr[myplr]._pName);
		assert(save_num < MAX_CHARACTERS);
		if (!pfile_open_archive(FALSE, save_num))
			app_fatal("Unable to write to save file archive");
		mpqapi_remove_hash_entries(GetTempSaveNames);
		pfile_flush(TRUE, save_num);
	}
}

void pfile_rename_temp_to_perm()
{
	DWORD dwChar, dwIndex;
	BOOL bResult;
	char szTemp[MAX_PATH];
	char szPerm[MAX_PATH];

	dwChar = pfile_get_save_num_from_name(plr[myplr]._pName);
	assert(dwChar < MAX_CHARACTERS);
	assert(gbMaxPlayers == 1);
	if (!pfile_open_archive(FALSE, dwChar))
		app_fatal("Unable to write to save file archive");

	dwIndex = 0;
	while (GetTempSaveNames(dwIndex, szTemp)) {
		bResult = GetPermSaveNames(dwIndex, szPerm);
		assert(bResult);
		dwIndex++;
		if (mpqapi_has_file(szTemp)) {
			if (mpqapi_has_file(szPerm))
				j_mpqapi_remove_hash_entry(szPerm);
			mpqapi_rename(szTemp, szPerm);
		}
	}
	assert(!GetPermSaveNames(dwIndex, szPerm)); // the call stays in release builds
	pfile_flush(TRUE, dwChar);
}

void pfile_write_save_file(const char *pszName, BYTE *pbData, DWORD dwLen, DWORD qwLen)
{
	DWORD save_num;
#if VERSION >= 108
	char FileName[MAX_PATH];

	pfile_strcpy(FileName, pszName);
#endif
	assert(pszName);
	assert(pbData);
	assert(dwLen);
	assert(gbMaxPlayers == 1);
	save_num = pfile_get_save_num_from_name(plr[myplr]._pName);
	assert(save_num < MAX_CHARACTERS);
	{
		char password[16] = PASSWORD_SINGLE;
#if VERSION < 108
		DWORD size = 16;
		if (gbMaxPlayers > 1)
			GetComputerName(password, &size);
#else
		if (gbMaxPlayers > 1)
			strcpy(password, PASSWORD_MULTI);
#endif

		codec_encode(pbData, dwLen, qwLen, password);
	}
	if (!pfile_open_archive(FALSE, save_num))
#if VERSION < 108
		app_fatal("Unable to write to save file archive");
	mpqapi_write_file(pszName, pbData, qwLen);
#else
		app_fatal("Unable to write to save file archive");
	mpqapi_write_file(FileName, pbData, qwLen);
#endif
	pfile_flush(TRUE, save_num);
}

void pfile_strcpy(char *dst, const char *src)
{
	strcpy(dst, src);
}

BYTE *pfile_read(const char *pszName, DWORD *pdwLen)
{
	DWORD save_num, nread;
	char FileName[MAX_PATH];
	HANDLE archive, save;
	BYTE *buf;

#if VERSION >= 108
	pfile_strcpy(FileName, pszName);
#endif
	assert(pszName);
	assert(pdwLen);
	assert(gbMaxPlayers == 1);
	save_num = pfile_get_save_num_from_name(plr[myplr]._pName);
	assert(save_num < MAX_CHARACTERS);
	archive = pfile_open_save_archive(NULL, save_num);
	if (archive == NULL)
		app_fatal("Unable to open save file archive");

#if VERSION < 108
	if (!SFileOpenFileEx(archive, pszName, 0, &save))
#else
	if (!SFileOpenFileEx(archive, FileName, 0, &save))
#endif
		app_fatal("Unable to open save file");

	*pdwLen = SFileGetFileSize(save, NULL);
	if (*pdwLen == 0)
		app_fatal("Invalid save file");

	buf = DiabloAllocPtr(*pdwLen);
	if (!SFileReadFile(save, buf, *pdwLen, &nread, NULL))
		app_fatal("Unable to read save file");
	assert(nread == *pdwLen);
	SFileCloseFile(save);
	pfile_SFileCloseArchive(archive);

	char password[16] = PASSWORD_SINGLE;
	DWORD nSize = 16;

	if (gbMaxPlayers > 1)
#if VERSION < 108
		GetComputerName(password, &nSize);
#else
		strcpy(password, PASSWORD_MULTI);
#endif

	*pdwLen = codec_decode(buf, *pdwLen, password);
#if VERSION >= 108
	if (*pdwLen == 0 && gbMaxPlayers > 1) {
		// BUGFIX: *pdwLen has already been overwritten with zero and the savefile has been closed
		// there is no way this can work correctly
		GetComputerName(password, &nSize);
		if (SFileSetFilePointer(save, 0, NULL, FILE_BEGIN))
			app_fatal("Unable to read save file");

		if (!SFileReadFile(save, buf, *pdwLen, &nread, NULL))
			app_fatal("Unable to read save file");
		*pdwLen = codec_decode(buf, *pdwLen, password);
	}
#endif
	if (*pdwLen == 0)
		app_fatal("Invalid save file");
	return buf;
}

void pfile_update(BOOL force_save)
{
	// BUGFIX: these tick values should be treated as unsigned to handle overflows correctly
	static int save_prev_tc = 0;

	if (gbMaxPlayers != 1) {
		int tick = GetTickCount();
		if (force_save || tick - save_prev_tc > 60000) {
			save_prev_tc = tick;
			pfile_write_hero();
		}
	}
}
