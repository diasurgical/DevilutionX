/**
 * @file init.cpp
 *
 * Implementation of routines for initializing the environment, disable screen saver, load MPQ.
 */
#include "all.h"
#include <shlobj.h>
#include "../3rdParty/Storm/Source/storm.h"
#include "../DiabloUI/diabloui.h"

const char gszAppName[] = GAME_NAME;
#ifdef HELLFIRE
static const char gszClassName[] = "DIABLO";
#endif
static const char szScreenSaveActive[] = "ScreenSaveActive";
char gszVersionNumber[MAX_PATH] = "internal version unknown";
#ifdef HELLFIRE
#if HELLFIRE == 100
char gszProductName[MAX_PATH] = "Hellfire v1.00";
#else
char gszProductName[MAX_PATH] = "Hellfire v1.01";
#endif
#elif VERSION == 100
char gszProductName[MAX_PATH] = "Diablo v1.00";
#elif VERSION == 102
char gszProductName[MAX_PATH] = "Diablo v1.02";
#elif VERSION == 103
char gszProductName[MAX_PATH] = "Diablo v1.03";
#elif VERSION == 104
char gszProductName[MAX_PATH] = "Diablo v1.04";
#elif VERSION == 105
char gszProductName[MAX_PATH] = "Diablo v1.05";
#elif VERSION == 107
char gszProductName[MAX_PATH] = "Diablo v1.07";
#elif VERSION == 108
char gszProductName[MAX_PATH] = "Diablo v1.08";
#else
char gszProductName[MAX_PATH] = "Diablo v1.09";
#endif
_SNETVERSIONDATA gVersion;
/** True if the game is the current active window */
int bActive;
/** Specifies the path to diablo.exe. */
char sgszProgramName[MAX_PATH];
#ifdef HELLFIRE
/** A handle to the hellfire.mpq archive. */
static HANDLE sghellfireArchive;
#else
/** A handle to an unused MPQ archive. */
static HANDLE hfArchive;
#endif
/** Specifies the path to patch_rt.mpq. */
char sgszPatchArchiveName[MAX_PATH];
#if VERSION == 108
/** Specifies the path to the unused MPQ archive. */
char hfArchiveName[MAX_PATH];
#endif
/** A handle to the diabdat.mpq archive. */
HANDLE ghsMainArchive;
/** Specifies the path to diabdat.mpq. */
char sgszMainArchiveName[MAX_PATH];
/** A handle to the patch_rt.mpq archive. */
static HANDLE sghsPatchArchive;
#ifdef HELLFIRE
char hellfire_mpq_name[MAX_PATH];
char hf_monk_mpq_path[MAX_PATH];
#if HELLFIRE >= 101
char hfbard_path[MAX_PATH];
char hfbarb_mpq_name[MAX_PATH];
#endif
char hf_music_mpq_path[MAX_PATH];
char hfvoice_name[MAX_PATH];
char hfopt1_mpq_path[MAX_PATH];
char hfopt2_mpqpath[MAX_PATH];
HANDLE hfmonk_mpqhandle;
#if HELLFIRE >= 101
HANDLE hf_bard_ArchiveHandle;
HANDLE hf_Barb_mpqArchive;
#endif
HANDLE hfmusic_archive;
HANDLE hfvoiceHandle;
HANDLE hf_opt1_mpqhandle;
HANDLE hfopt2_archive;
#endif
/** Specifies whether the MS Office Shortcut Bar was killed. */
BOOL gbMomParent = FALSE;
/** Stores the previous state of the screensaver. */
BOOLEAN gbSaveActive = FALSE;

/** The current input handler function */
WNDPROC CurrentProc;

/* data */

#if VERSION == 100
PAD_NAMES(init_init_run_office, 0, 0, 0, 1)
#endif
static void init_run_office(char *dir)
{
	HANDLE hSearch;
	WIN32_FIND_DATA find;
	char szFirst[MAX_PATH];

	strcpy(szFirst, dir);
	if (szFirst[0] == '\0' || szFirst[strlen(szFirst) - 1] != '\\') {
		strcat(szFirst, "\\*");
	} else {
		strcat(szFirst, "*");
	}
	hSearch = FindFirstFile(szFirst, &find);
	if (hSearch == INVALID_HANDLE_VALUE) {
		return;
	}

	while (1) {
		if (find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			if (strcmp(find.cFileName, ".") != 0 && strcmp(find.cFileName, "..") != 0) {
				char szNext[MAX_PATH] = "";
				if (dir[0] == '\0' || dir[strlen(dir) - 1] != '\\') {
					sprintf(szNext, "%s\\%s\\", dir, find.cFileName);
				} else {
					sprintf(szNext, "%s%s\\", dir, find.cFileName);
				}
				init_run_office(szNext);
			}
		} else if (_strcmpi(find.cFileName, "Microsoft Office Shortcut Bar.lnk") == 0) {
			ShellExecute(GetDesktopWindow(), "open", find.cFileName, "", dir, SW_SHOWNORMAL);
		}
		if (!FindNextFile(hSearch, &find)) {
			break;
		}
	}

	FindClose(hSearch);
}

static HWND init_find_mom_parent()
{
	HWND handle;
	char ClassName[256];

	handle = GetForegroundWindow();
	while (handle) {
		GetClassName(handle, ClassName, 255);
		if (!_strcmpi(ClassName, "MOM Parent"))
			break;
		handle = GetWindow(handle, GW_HWNDNEXT);
	}
	return handle;
}

static void init_kill_mom_parent()
{
	HWND handle;

	handle = init_find_mom_parent();
	if (handle != NULL) {
		PostMessage(handle, WM_CLOSE, 0, 0);
		gbMomParent = TRUE;
	}
}

static void init_await_mom_parent_exit()
{
	DWORD tick;

	tick = GetTickCount();
#if VERSION < 107
	while (init_find_mom_parent() != NULL) {
		Sleep(250);
		if (GetTickCount() - tick > 4000)
			break;
	}
#else
	if (!init_find_mom_parent()) {
		return;
	}
	do {
		Sleep(250);
	} while (GetTickCount() - tick <= 4000 && init_find_mom_parent() != NULL);
#endif
}

static void init_run_office_from_start_menu()
{
	LPITEMIDLIST idl;

	if (!gbMomParent) {
		return;
	}

	gbMomParent = FALSE;
	char szPath[256] = ""; /// BUGFIX: size should be at least 'MAX_PATH'
	idl = NULL;

	if (SHGetSpecialFolderLocation(GetDesktopWindow(), CSIDL_STARTMENU, &idl) == NOERROR) {
		SHGetPathFromIDList(idl, szPath);
		init_run_office(szPath);
	}
}

static void init_disable_screensaver(BOOLEAN disable)
{
	BOOLEAN enabled;
	char Data[16];
	DWORD Type, cbData;
	HKEY phkResult;
	LRESULT success;

	// BUGFIX: this is probably the worst possible way to do this. Alternatives: ExtEscape() with SETPOWERMANAGEMENT,
	// SystemParametersInfo() with SPI_SETSCREENSAVEACTIVE/SPI_SETPOWEROFFACTIVE/SPI_SETLOWPOWERACTIVE

	success = RegOpenKeyEx(HKEY_CURRENT_USER, "Control Panel\\Desktop", 0, KEY_READ | KEY_WRITE, (PHKEY)&phkResult);
	if (success != ERROR_SUCCESS) {
		return;
	}

	if (disable) {
		cbData = 16;
		success = RegQueryValueEx(phkResult, szScreenSaveActive, NULL, &Type, (LPBYTE)Data, &cbData);
		if (success == ERROR_SUCCESS)
			gbSaveActive = Data[0] != '0';
#if VERSION == 105
		Data[0] = '0';
	} else {
		Data[0] = gbSaveActive ? '1' : '0';
	}

#else
		enabled = FALSE;
	} else {
		enabled = gbSaveActive;
	}

	Data[0] = enabled ? '1' : '0';
#endif
	Data[1] = 0;
	RegSetValueEx(phkResult, szScreenSaveActive, NULL, REG_SZ, (const BYTE *)Data, 2);
	RegCloseKey(phkResult);
}

void init_cleanup(BOOL show_cursor)
{
	pfile_flush_W();
	init_disable_screensaver(FALSE);
	init_run_office_from_start_menu();

	if (ghsMainArchive) {
		SFileCloseArchive(ghsMainArchive);
		ghsMainArchive = NULL;
	}
	if (sghsPatchArchive) {
		SFileCloseArchive(sghsPatchArchive);
		sghsPatchArchive = NULL;
	}
#ifdef HELLFIRE
	if (sghellfireArchive) {
		SFileCloseArchive(sghellfireArchive);
		sghellfireArchive = NULL;
	}
#elif VERSION >= 108
	if (hfArchive) {
		SFileCloseArchive(hfArchive);
		hfArchive = NULL;
	}
#endif
#ifdef HELLFIRE
	if (hfmonk_mpqhandle) {
		SFileCloseArchive(hfmonk_mpqhandle);
		hfmonk_mpqhandle = NULL;
	}
#if HELLFIRE >= 101
	if (hf_bard_ArchiveHandle) {
		SFileCloseArchive(hf_bard_ArchiveHandle);
		hf_bard_ArchiveHandle = NULL;
	}
	if (hf_Barb_mpqArchive) {
		SFileCloseArchive(hf_Barb_mpqArchive);
		hf_Barb_mpqArchive = NULL;
	}
#endif
	if (hfmusic_archive) {
		SFileCloseArchive(hfmusic_archive);
		hfmusic_archive = NULL;
	}
	if (hfvoiceHandle) {
		SFileCloseArchive(hfvoiceHandle);
		hfvoiceHandle = NULL;
	}
	if (hf_opt1_mpqhandle) {
		SFileCloseArchive(hf_opt1_mpqhandle);
		hf_opt1_mpqhandle = NULL;
	}
	if (hfopt2_archive) {
		SFileCloseArchive(hfopt2_archive);
		hfopt2_archive = NULL;
	}
#endif
	UiDestroy();
	effects_cleanup_sfx();
	sound_cleanup();
	NetClose();
	dx_cleanup();
	engine_debug_trap(show_cursor);
	StormDestroy();

	if (show_cursor)
		ShowCursor(TRUE);
}

static void init_strip_trailing_slash(char *path)
{
	char *result;

	result = strrchr(path, '\\');
	if (result) {
		if (!result[1])
			*result = 0;
	}
}

static BOOL init_read_test_file(char *pszPath, const char *pszArchive, int dwPriority, HANDLE *phArchive)
{
	DWORD dwSize;
	char *pszRoot, *pszDrive, szDrive[MAX_PATH];

	dwSize = GetLogicalDriveStrings(sizeof(szDrive), szDrive);
	if (dwSize == 0) {
		return FALSE;
	}
	if (dwSize > sizeof(szDrive)) {
		return FALSE;
	}

	while (*pszArchive == '\\') {
		pszArchive++;
	}

	pszDrive = szDrive;
	while (*pszDrive != '\0') {
		pszRoot = pszDrive;
		while (*pszDrive++ != '\0')
			;
		if (GetDriveType(pszRoot) == DRIVE_CDROM) {
			strcpy(pszPath, pszRoot);
			strcat(pszPath, pszArchive);
			if (SFileOpenArchive(pszPath, dwPriority, FS_CD, phArchive)) {
				return TRUE;
			}
		}
	}

	return FALSE;
}

static HANDLE init_test_access(char *mpq_path, const char *mpq_name, const char *reg_loc, int dwPriority, int fs)
{
	char *last_slash_pos;
	char Filename[MAX_PATH];
	char Buffer[MAX_PATH];
	char archive_path[MAX_PATH];
	HANDLE archive;

	if (!GetCurrentDirectory(sizeof(Buffer), Buffer))
		app_fatal("Can't get program path");
	init_strip_trailing_slash(Buffer);
	if (!SFileSetBasePath(Buffer))
		app_fatal("SFileSetBasePath");
	if (!GetModuleFileName(ghInst, Filename, sizeof(Filename)))
		app_fatal("Can't get program name");
	last_slash_pos = strrchr(Filename, '\\');
	if (last_slash_pos)
		*last_slash_pos = '\0';
	init_strip_trailing_slash(Filename);
	strcpy(mpq_path, Buffer);
	strcat(mpq_path, mpq_name);
	if (SFileOpenArchive(mpq_path, dwPriority, fs, &archive))
		return archive;
	if (strcmp(Filename, Buffer)) {
		strcpy(mpq_path, Filename);
		strcat(mpq_path, mpq_name);
		if (SFileOpenArchive(mpq_path, dwPriority, fs, &archive))
			return archive;
	}
	archive_path[0] = '\0';
	if (reg_loc) {
		if (SRegLoadString("Archives", reg_loc, 0, archive_path, sizeof(archive_path))) {
			init_strip_trailing_slash(archive_path);
			strcpy(mpq_path, archive_path);
			strcat(mpq_path, mpq_name);
			if (SFileOpenArchive(mpq_path, dwPriority, fs, &archive))
				return archive;
		}
	}
	if (fs != FS_PC && init_read_test_file(archive_path, mpq_name, dwPriority, &archive)) {
		strcpy(mpq_path, archive_path);
		return archive;
	}
	return NULL;
}

static void init_get_file_info()
{
	DWORD dwLen;
	void *pBlock;
	unsigned int uBytes;
	DWORD dwHandle;
	VS_FIXEDFILEINFO *lpBuffer;

	if (GetModuleFileName(ghInst, sgszProgramName, sizeof(sgszProgramName))) {
		dwLen = GetFileVersionInfoSize(sgszProgramName, &dwHandle);
		if (dwLen) {
			pBlock = DiabloAllocPtr(dwLen);
			if (GetFileVersionInfo(sgszProgramName, 0, dwLen, pBlock)) {
				if (VerQueryValue(pBlock, "\\", (LPVOID *)&lpBuffer, &uBytes)) {
					assert(uBytes >= sizeof(VS_FIXEDFILEINFO));
					sprintf(
					    gszVersionNumber,
					    "version %d.%d.%d.%d",
					    lpBuffer->dwProductVersionMS >> 16,
					    lpBuffer->dwProductVersionMS & 0xFFFF,
					    lpBuffer->dwProductVersionLS >> 16,
					    lpBuffer->dwProductVersionLS & 0xFFFF);
				}
			}
			mem_free_dbg(pBlock);
		}
	}
}

static void init_archives()
{
	HANDLE fh;
	ZeroMemory(&gVersion, sizeof(gVersion));
	gVersion.size = sizeof(gVersion);
	gVersion.versionstring = gszVersionNumber;
	gVersion.executablefile = sgszProgramName;
	gVersion.originalarchivefile = sgszMainArchiveName;
	gVersion.patcharchivefile = sgszPatchArchiveName;
	init_get_file_info();
#ifdef COPYPROT
	while (1) {
#endif
#ifdef SPAWN
		ghsMainArchive = init_test_access(sgszMainArchiveName, "\\spawn.mpq", "DiabloSpawn", 1000, FS_PC);
#else
#ifdef COPYPROT
	ghsMainArchive = init_test_access(sgszMainArchiveName, "\\diabdat.mpq", "DiabloCD", 1000, FS_CD);
#else
	ghsMainArchive = init_test_access(sgszMainArchiveName, "\\diabdat.mpq", "DiabloCD", 1000, FS_PC);
#endif
#endif
#ifdef COPYPROT
		if (ghsMainArchive != NULL)
			break;
		int result;
		UiCopyProtError(&result);
		if (result == COPYPROT_CANCEL)
			FileErrDlg("diabdat.mpq");
	}
#endif
	if (!WOpenFile("ui_art\\title.pcx", &fh, TRUE))
#ifdef SPAWN
		FileErrDlg("Main program archive: spawn.mpq");
#else
		FileErrDlg("Main program archive: diabdat.mpq");
#endif
	WCloseFile(fh);
#ifdef SPAWN
	sghsPatchArchive = init_test_access(sgszPatchArchiveName, "\\patch_sh.mpq", "DiabloSpawn", 2000, FS_PC);
#else
	sghsPatchArchive = init_test_access(sgszPatchArchiveName, "\\patch_rt.mpq", "DiabloInstall", 2000, FS_PC);
#endif
#ifdef HELLFIRE
	sghellfireArchive = init_test_access(hellfire_mpq_name, "\\hellfire.mpq", "DiabloInstall", 8000, FS_PC);
	hfmonk_mpqhandle = init_test_access(hf_monk_mpq_path, "\\hfmonk.mpq", "DiabloInstall", 8100, FS_PC);
#if HELLFIRE >= 101
	hf_bard_ArchiveHandle = init_test_access(hfbard_path, "\\hfbard.mpq", "DiabloInstall", 8110, FS_PC);
	hf_Barb_mpqArchive = init_test_access(hfbarb_mpq_name, "\\hfbarb.mpq", "DiabloInstall", 8120, FS_PC);
#endif
	hfmusic_archive = init_test_access(hf_music_mpq_path, "\\hfmusic.mpq", "DiabloInstall", 8200, FS_PC);
	hfvoiceHandle = init_test_access(hfvoice_name, "\\hfvoice.mpq", "DiabloInstall", 8500, FS_PC);
	hf_opt1_mpqhandle = init_test_access(hfopt1_mpq_path, "\\hfopt1.mpq", "DiabloInstall", 8600, FS_PC);
	hfopt2_archive = init_test_access(hfopt2_mpqpath, "\\hfopt2.mpq", "DiabloInstall", 8610, FS_PC);
#endif
}

void init_create_window(int nCmdShow)
{
	int nWidth, nHeight;
	HWND hWnd;
	WNDCLASSEXA wcex;

	init_kill_mom_parent();
	pfile_init_save_directory();
	ZeroMemory(&wcex, sizeof(wcex));
	wcex.cbSize = sizeof(wcex);
	wcex.style = CS_HREDRAW | CS_VREDRAW;
	wcex.lpfnWndProc = WindowProc;
	wcex.hInstance = ghInst;
	wcex.hIcon = LoadIcon(ghInst, MAKEINTRESOURCE(IDI_ICON1));
	wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
	wcex.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	wcex.lpszMenuName = gszAppName;
#ifdef HELLFIRE
	wcex.lpszClassName = gszClassName;
#else
	wcex.lpszClassName = gszAppName;
#endif
	wcex.hIconSm = (HICON)LoadImage(ghInst, MAKEINTRESOURCE(IDI_ICON1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
	if (!RegisterClassEx(&wcex))
		app_fatal("Unable to register window class");
	if (GetSystemMetrics(SM_CXSCREEN) < SCREEN_WIDTH)
		nWidth = SCREEN_WIDTH;
	else
		nWidth = GetSystemMetrics(SM_CXSCREEN);
	if (GetSystemMetrics(SM_CYSCREEN) < SCREEN_HEIGHT)
		nHeight = SCREEN_HEIGHT;
	else
		nHeight = GetSystemMetrics(SM_CYSCREEN);
#ifdef HELLFIRE
	hWnd = CreateWindowEx(0, gszClassName, gszAppName, WS_POPUP, 0, 0, nWidth, nHeight, NULL, NULL, ghInst, NULL);
#else
	hWnd = CreateWindowEx(0, gszAppName, gszAppName, WS_POPUP, 0, 0, nWidth, nHeight, NULL, NULL, ghInst, NULL);
#endif
	if (!hWnd)
		app_fatal("Unable to create main window");
	ShowWindow(hWnd, SW_SHOWNORMAL); // nCmdShow used only in beta: ShowWindow(hWnd, nCmdShow)
	UpdateWindow(hWnd);
	init_await_mom_parent_exit();
	dx_init(hWnd);
	BlackPalette();
	snd_init(hWnd);
	init_archives();
	init_disable_screensaver(TRUE);
}

static void init_activate_window(HWND hWnd, BOOL bActivate)
{
	LONG dwNewLong;

	bActive = bActivate;
	UiAppActivate(bActivate);
	dwNewLong = GetWindowLong(hWnd, GWL_STYLE);

	if (bActive && fullscreen)
		dwNewLong &= ~WS_SYSMENU;
	else
		dwNewLong |= WS_SYSMENU;

	SetWindowLong(hWnd, GWL_STYLE, dwNewLong);

	if (bActive) {
		force_redraw = 255;
		ResetPal();
	}
}

LRESULT __stdcall MainWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
	switch (Msg) {
	case WM_ERASEBKGND:
		return 0;
	case WM_CREATE:
		ghMainWnd = hWnd;
		break;
	case WM_DESTROY:
		init_cleanup(TRUE);
		ghMainWnd = NULL;
		PostQuitMessage(0);
		break;
	case WM_PAINT:
		force_redraw = 255;
		break;
	case WM_CLOSE:
		return 0;
	case WM_ACTIVATEAPP:
		init_activate_window(hWnd, wParam);
		break;
#ifdef _DEBUG
	case WM_SYSKEYUP:
		if (wParam == VK_RETURN) {
			fullscreen = !fullscreen;
			dx_reinit();
			return 0;
		}
		break;
#endif
	case WM_QUERYNEWPALETTE:
		SDrawRealizePalette();
		return 1;
	case WM_PALETTECHANGED:
#if VERSION == 100
		if (bActive && (HWND)wParam != hWnd)
#else
		if ((HWND)wParam != hWnd)
#endif
			SDrawRealizePalette();
		break;
	}

	return DefWindowProc(hWnd, Msg, wParam, lParam);
}

LRESULT __stdcall WindowProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
	if (CurrentProc)
		return CurrentProc(hWnd, Msg, wParam, lParam);

	return MainWndProc(hWnd, Msg, wParam, lParam);
}

WNDPROC SetWindowProc(WNDPROC NewProc)
{
	WNDPROC OldProc;

	OldProc = CurrentProc;
	CurrentProc = NewProc;
	return OldProc;
}
