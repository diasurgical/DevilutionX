/**
 * @file appfat.cpp
 *
 * Implementation of error dialogs.
 */
#include "all.h"

#ifndef _FACDD
// VC4.2's ddraw.h calls it _FAC
#define _FACDD _FAC
#endif
#include "../3rdParty/Storm/Source/storm.h"

/** Buffer used by GetErrorStr for its return value */
char sz_error_buf[256] ZERO;
#if VERSION == 105
/** Buffer used by MsgBox for the formatted message */
static char sgszMsgText[256] = { 0 };
#endif
/** Set to true when a fatal error is encountered and the application should shut down. */
static BOOL terminating = 0;
/** Thread id of the last callee to FreeDlg(). */
static int cleanup_thread_id = 0;

#if VERSION >= 105
// delete overloads the delete operator.
void __cdecl operator delete(void *ptr)
{
	if (ptr != NULL) {
#if VERSION == 105
		SMemFree(ptr, "..\\h\\storm.h", 994, 0);
#elif VERSION == 107
		SMemFree(ptr, "p:\\dev\\h\\sapi.h", 673, 0);
#else
		SMemFree(ptr, "delete", -1, 0);
#endif
	}
}

void *__cdecl operator new(size_t size)
{
	return SMemAlloc(size, "new", -1, 0);
}
#endif

#ifdef _DEBUG
static LONG __stdcall BreakFilter(PEXCEPTION_POINTERS pExc)
{
	if (pExc->ExceptionRecord == NULL) {
		return EXCEPTION_CONTINUE_SEARCH;
	}
	if (pExc->ExceptionRecord->ExceptionCode != EXCEPTION_BREAKPOINT) {
		return EXCEPTION_CONTINUE_SEARCH;
	}

	if (((BYTE *)pExc->ContextRecord->Eip)[0] == 0xCC) { // int 3
		pExc->ContextRecord->Eip++;
	}

	return EXCEPTION_CONTINUE_EXECUTION;
}
#endif

#if defined(_DEBUG) || VERSION < 109
void TriggerBreak()
{
#ifdef _DEBUG
	LPTOP_LEVEL_EXCEPTION_FILTER pFilter;

	pFilter = SetUnhandledExceptionFilter(BreakFilter);
#ifdef USE_ASM
	__asm {
		int		3
	}
#else
	__debugbreak();
#endif
	SetUnhandledExceptionFilter(pFilter);
#endif
}
#endif

/**
 * @brief Generate a textual message for DirectDraw error codes
 * @param hError DirectDraw error code
 * @param pszBuffer Buffer for the error message
 * @param dwMaxChars Length of pszBuffer
 */
static void TraceErrorDD(HRESULT hError, char *pszBuffer, DWORD dwMaxChars)
{
	const char *szError;

	switch (hError) {
	case DD_OK:
		szError = "DD_OK";
		break;
	case DDERR_ALREADYINITIALIZED:
		szError = "DDERR_ALREADYINITIALIZED";
		break;
	case DDERR_BLTFASTCANTCLIP:
		szError = "DDERR_BLTFASTCANTCLIP";
		break;
	case DDERR_CANNOTATTACHSURFACE:
		szError = "DDERR_CANNOTATTACHSURFACE";
		break;
	case DDERR_CANNOTDETACHSURFACE:
		szError = "DDERR_CANNOTDETACHSURFACE";
		break;
	case DDERR_CANTCREATEDC:
		szError = "DDERR_CANTCREATEDC";
		break;
	case DDERR_CANTDUPLICATE:
		szError = "DDERR_CANTDUPLICATE";
		break;
	case DDERR_CLIPPERISUSINGHWND:
		szError = "DDERR_CLIPPERISUSINGHWND";
		break;
	case DDERR_COLORKEYNOTSET:
		szError = "DDERR_COLORKEYNOTSET";
		break;
	case DDERR_CURRENTLYNOTAVAIL:
		szError = "DDERR_CURRENTLYNOTAVAIL";
		break;
	case DDERR_DIRECTDRAWALREADYCREATED:
		szError = "DDERR_DIRECTDRAWALREADYCREATED";
		break;
	case DDERR_EXCEPTION:
		szError = "DDERR_EXCEPTION";
		break;
	case DDERR_EXCLUSIVEMODEALREADYSET:
		szError = "DDERR_EXCLUSIVEMODEALREADYSET";
		break;
	case DDERR_GENERIC:
		szError = "DDERR_GENERIC";
		break;
	case DDERR_HEIGHTALIGN:
		szError = "DDERR_HEIGHTALIGN";
		break;
	case DDERR_HWNDALREADYSET:
		szError = "DDERR_HWNDALREADYSET";
		break;
	case DDERR_HWNDSUBCLASSED:
		szError = "DDERR_HWNDSUBCLASSED";
		break;
	case DDERR_IMPLICITLYCREATED:
		szError = "DDERR_IMPLICITLYCREATED";
		break;
	case DDERR_INCOMPATIBLEPRIMARY:
		szError = "DDERR_INCOMPATIBLEPRIMARY";
		break;
	case DDERR_INVALIDCAPS:
		szError = "DDERR_INVALIDCAPS";
		break;
	case DDERR_INVALIDCLIPLIST:
		szError = "DDERR_INVALIDCLIPLIST";
		break;
	case DDERR_INVALIDDIRECTDRAWGUID:
		szError = "DDERR_INVALIDDIRECTDRAWGUID";
		break;
	case DDERR_INVALIDMODE:
		szError = "DDERR_INVALIDMODE";
		break;
	case DDERR_INVALIDOBJECT:
		szError = "DDERR_INVALIDOBJECT";
		break;
	case DDERR_INVALIDPARAMS:
		szError = "DDERR_INVALIDPARAMS";
		break;
	case DDERR_INVALIDPIXELFORMAT:
		szError = "DDERR_INVALIDPIXELFORMAT";
		break;
	case DDERR_INVALIDPOSITION:
		szError = "DDERR_INVALIDPOSITION";
		break;
	case DDERR_INVALIDRECT:
		szError = "DDERR_INVALIDRECT";
		break;
	case DDERR_LOCKEDSURFACES:
		szError = "DDERR_LOCKEDSURFACES";
		break;
	case DDERR_NO3D:
		szError = "DDERR_NO3D";
		break;
	case DDERR_NOALPHAHW:
		szError = "DDERR_NOALPHAHW";
		break;
	case DDERR_NOBLTHW:
		szError = "DDERR_NOBLTHW";
		break;
	case DDERR_NOCLIPLIST:
		szError = "DDERR_NOCLIPLIST";
		break;
	case DDERR_NOCLIPPERATTACHED:
		szError = "DDERR_NOCLIPPERATTACHED";
		break;
	case DDERR_NOCOLORCONVHW:
		szError = "DDERR_NOCOLORCONVHW";
		break;
	case DDERR_NOCOLORKEY:
		szError = "DDERR_NOCOLORKEY";
		break;
	case DDERR_NOCOLORKEYHW:
		szError = "DDERR_NOCOLORKEYHW";
		break;
	case DDERR_NOCOOPERATIVELEVELSET:
		szError = "DDERR_NOCOOPERATIVELEVELSET";
		break;
	case DDERR_NODC:
		szError = "DDERR_NODC";
		break;
	case DDERR_NODDROPSHW:
		szError = "DDERR_NODDROPSHW";
		break;
	case DDERR_NODIRECTDRAWHW:
		szError = "DDERR_NODIRECTDRAWHW";
		break;
	case DDERR_NOEMULATION:
		szError = "DDERR_NOEMULATION";
		break;
	case DDERR_NOEXCLUSIVEMODE:
		szError = "DDERR_NOEXCLUSIVEMODE";
		break;
	case DDERR_NOFLIPHW:
		szError = "DDERR_NOFLIPHW";
		break;
	case DDERR_NOGDI:
		szError = "DDERR_NOGDI";
		break;
	case DDERR_NOHWND:
		szError = "DDERR_NOHWND";
		break;
	case DDERR_NOMIRRORHW:
		szError = "DDERR_NOMIRRORHW";
		break;
	case DDERR_NOOVERLAYDEST:
		szError = "DDERR_NOOVERLAYDEST";
		break;
	case DDERR_NOOVERLAYHW:
		szError = "DDERR_NOOVERLAYHW";
		break;
	case DDERR_NOPALETTEATTACHED:
		szError = "DDERR_NOPALETTEATTACHED";
		break;
	case DDERR_NOPALETTEHW:
		szError = "DDERR_NOPALETTEHW";
		break;
	case DDERR_NORASTEROPHW:
		szError = "DDERR_NORASTEROPHW";
		break;
	case DDERR_NOROTATIONHW:
		szError = "DDERR_NOROTATIONHW";
		break;
	case DDERR_NOSTRETCHHW:
		szError = "DDERR_NOSTRETCHHW";
		break;
	case DDERR_NOT4BITCOLOR:
		szError = "DDERR_NOT4BITCOLOR";
		break;
	case DDERR_NOT4BITCOLORINDEX:
		szError = "DDERR_NOT4BITCOLORINDEX";
		break;
	case DDERR_NOT8BITCOLOR:
		szError = "DDERR_NOT8BITCOLOR";
		break;
	case DDERR_NOTAOVERLAYSURFACE:
		szError = "DDERR_NOTAOVERLAYSURFACE";
		break;
	case DDERR_NOTEXTUREHW:
		szError = "DDERR_NOTEXTUREHW";
		break;
	case DDERR_NOTFLIPPABLE:
		szError = "DDERR_NOTFLIPPABLE";
		break;
	case DDERR_NOTFOUND:
		szError = "DDERR_NOTFOUND";
		break;
	case DDERR_NOTLOCKED:
		szError = "DDERR_NOTLOCKED";
		break;
	case DDERR_NOTPALETTIZED:
		szError = "DDERR_NOTPALETTIZED";
		break;
	case DDERR_NOVSYNCHW:
		szError = "DDERR_NOVSYNCHW";
		break;
	case DDERR_NOZBUFFERHW:
		szError = "DDERR_NOZBUFFERHW";
		break;
	case DDERR_NOZOVERLAYHW:
		szError = "DDERR_NOZOVERLAYHW";
		break;
	case DDERR_OUTOFCAPS:
		szError = "DDERR_OUTOFCAPS";
		break;
	case DDERR_OUTOFMEMORY:
		szError = "DDERR_OUTOFMEMORY";
		break;
	case DDERR_OUTOFVIDEOMEMORY:
		szError = "DDERR_OUTOFVIDEOMEMORY";
		break;
	case DDERR_OVERLAYCANTCLIP:
		szError = "DDERR_OVERLAYCANTCLIP";
		break;
	case DDERR_OVERLAYCOLORKEYONLYONEACTIVE:
		szError = "DDERR_OVERLAYCOLORKEYONLYONEACTIVE";
		break;
	case DDERR_OVERLAYNOTVISIBLE:
		szError = "DDERR_OVERLAYNOTVISIBLE";
		break;
	case DDERR_PALETTEBUSY:
		szError = "DDERR_PALETTEBUSY";
		break;
	case DDERR_PRIMARYSURFACEALREADYEXISTS:
		szError = "DDERR_PRIMARYSURFACEALREADYEXISTS";
		break;
	case DDERR_REGIONTOOSMALL:
		szError = "DDERR_REGIONTOOSMALL";
		break;
	case DDERR_SURFACEALREADYATTACHED:
		szError = "DDERR_SURFACEALREADYATTACHED";
		break;
	case DDERR_SURFACEALREADYDEPENDENT:
		szError = "DDERR_SURFACEALREADYDEPENDENT";
		break;
	case DDERR_SURFACEBUSY:
		szError = "DDERR_SURFACEBUSY";
		break;
	case DDERR_SURFACEISOBSCURED:
		szError = "DDERR_SURFACEISOBSCURED";
		break;
	case DDERR_SURFACELOST:
		szError = "DDERR_SURFACELOST";
		break;
	case DDERR_SURFACENOTATTACHED:
		szError = "DDERR_SURFACENOTATTACHED";
		break;
	case DDERR_TOOBIGHEIGHT:
		szError = "DDERR_TOOBIGHEIGHT";
		break;
	case DDERR_TOOBIGSIZE:
		szError = "DDERR_TOOBIGSIZE";
		break;
	case DDERR_TOOBIGWIDTH:
		szError = "DDERR_TOOBIGWIDTH";
		break;
	case DDERR_UNSUPPORTED:
		szError = "DDERR_UNSUPPORTED";
		break;
	case DDERR_UNSUPPORTEDFORMAT:
		szError = "DDERR_UNSUPPORTEDFORMAT";
		break;
	case DDERR_UNSUPPORTEDMASK:
		szError = "DDERR_UNSUPPORTEDMASK";
		break;
	case DDERR_VERTICALBLANKINPROGRESS:
		szError = "DDERR_VERTICALBLANKINPROGRESS";
		break;
	case DDERR_WASSTILLDRAWING:
		szError = "DDERR_WASSTILLDRAWING";
		break;
	case DDERR_WRONGMODE:
		szError = "DDERR_WRONGMODE";
		break;
	case DDERR_XALIGN:
		szError = "DDERR_XALIGN";
		break;
	case DDERR_CANTLOCKSURFACE:
		szError = "DDERR_CANTLOCKSURFACE";
		break;
	case DDERR_CANTPAGELOCK:
		szError = "DDERR_CANTPAGELOCK";
		break;
	case DDERR_CANTPAGEUNLOCK:
		szError = "DDERR_CANTPAGEUNLOCK";
		break;
	case DDERR_DCALREADYCREATED:
		szError = "DDERR_DCALREADYCREATED";
		break;
	case DDERR_INVALIDSURFACETYPE:
		szError = "DDERR_INVALIDSURFACETYPE";
		break;
	case DDERR_NOMIPMAPHW:
		szError = "DDERR_NOMIPMAPHW";
		break;
	case DDERR_NOTPAGELOCKED:
		szError = "DDERR_NOTPAGELOCKED";
		break;
	default: {
		const char szUnknown[] = "DDERR unknown 0x%x";
		assert(dwMaxChars >= sizeof(szUnknown) + 10);
		sprintf(pszBuffer, szUnknown, hError);
		return;
	}
	}

	strncpy(pszBuffer, szError, dwMaxChars);
}

/**
 * @brief Generate a textual message for DirectSound error codes
 * @param hError DirectSound error code
 * @param pszBuffer Buffer for the error message
 * @param dwMaxChars Length of pszBuffer
 */
static void TraceErrorDS(HRESULT hError, char *pszBuffer, DWORD dwMaxChars)
{
	const char *szError;

	switch (hError) {
	case DS_OK:
		szError = "DS_OK";
		break;
	case DSERR_ALLOCATED:
		szError = "DSERR_ALLOCATED";
		break;
	case DSERR_ALREADYINITIALIZED:
		szError = "DSERR_ALREADYINITIALIZED";
		break;
	case DSERR_BADFORMAT:
		szError = "DSERR_BADFORMAT";
		break;
	case DSERR_BUFFERLOST:
		szError = "DSERR_BUFFERLOST";
		break;
	case DSERR_CONTROLUNAVAIL:
		szError = "DSERR_CONTROLUNAVAIL";
		break;
	case DSERR_INVALIDCALL:
		szError = "DSERR_INVALIDCALL";
		break;
	case DSERR_INVALIDPARAM:
		szError = "DSERR_INVALIDPARAM";
		break;
	case DSERR_NOAGGREGATION:
		szError = "DSERR_NOAGGREGATION";
		break;
	case DSERR_NODRIVER:
		szError = "DSERR_NODRIVER";
		break;
	case DSERR_OUTOFMEMORY:
		szError = "DSERR_OUTOFMEMORY";
		break;
	case DSERR_PRIOLEVELNEEDED:
		szError = "DSERR_PRIOLEVELNEEDED";
		break;
	case E_NOINTERFACE:
		szError = "E_NOINTERFACE";
		break;
	default: {
		const char szUnknown[] = "DSERR unknown 0x%x";
		assert(dwMaxChars >= sizeof(szUnknown) + 10);
		sprintf(pszBuffer, szUnknown, hError);
		return;
	}
	}

	strncpy(pszBuffer, szError, dwMaxChars);
}

/**
 * @brief Returns a formatted error message based on the given error code.
 * @param error_code DirectX error code
 */
const char *GetErrorStr(DWORD error_code)
{
	int size;
	char *chr;
#if VERSION < 104
	BOOL found;
	char szFmt[256];

	found = FALSE;
	if (HRESULT_FACILITY(error_code) == _FACDS) {
		TraceErrorDS(error_code, sz_error_buf, sizeof(sz_error_buf) / sizeof(sz_error_buf[0]));
		found = TRUE;
	} else if (HRESULT_FACILITY(error_code) == _FACDD) {
		TraceErrorDD(error_code, sz_error_buf, sizeof(sz_error_buf) / sizeof(sz_error_buf[0]));
		found = TRUE;
	} else if (error_code & 0x20000000) {
		if (error_code > 0x21050000 && error_code <= 0x2105000A)
			error_code -= 0x21050000 - 30000;
		else if (error_code > 0x21030000 && error_code <= 0x21030003)
			error_code -= 0x21030000 - 31000;
		if (LoadString(ghInst, error_code, sz_error_buf, sizeof(sz_error_buf) / sizeof(sz_error_buf[0]))) {
			found = TRUE;
		} else if (LoadString(ghInst, 1, szFmt, sizeof(szFmt) / sizeof(szFmt[0]))) {
			wsprintf(sz_error_buf, szFmt, error_code);
			found = TRUE;
		}
	}
	if (!found)
		FormatMessage(FORMAT_MESSAGE_FROM_SYSTEM, NULL, error_code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), sz_error_buf, sizeof(sz_error_buf) / sizeof(sz_error_buf[0]), NULL);
#else
	if (HRESULT_FACILITY(error_code) == _FACDS) {
		TraceErrorDS(error_code, sz_error_buf, sizeof(sz_error_buf) / sizeof(sz_error_buf[0]));
	} else if (HRESULT_FACILITY(error_code) == _FACDD) {
		TraceErrorDD(error_code, sz_error_buf, sizeof(sz_error_buf) / sizeof(sz_error_buf[0]));
	} else if (!SErrGetErrorStr(error_code, sz_error_buf, sizeof(sz_error_buf) / sizeof(sz_error_buf[0]))
	    && !FormatMessage(FORMAT_MESSAGE_FROM_SYSTEM, NULL, error_code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), sz_error_buf, sizeof(sz_error_buf) / sizeof(sz_error_buf[0]), NULL)) {
		wsprintf(sz_error_buf, "unknown error 0x%08x", error_code);
	}
#endif

	size = strlen(sz_error_buf);

	chr = &sz_error_buf[size - 1];
	while (size-- > 0) {
		chr--;

		if (*chr != '\r' && *chr != '\n')
			break;

		*chr = 0x00;
	}

	return sz_error_buf;
}

/**
 * @brief Returns a formatted error message of the last error.
 */
const char *TraceLastError()
{
	return GetErrorStr(GetLastError());
}

/**
 * @brief Displays an error message box based on the given format string and variable argument list.
 * @param pszFmt Error message format
 * @param va Additional parameters for message format
 */
static void MsgBox(const char *pszFmt, va_list va)
{
#if VERSION == 105
	_vsnprintf(sgszMsgText, sizeof(sgszMsgText), pszFmt, va);
	sgszMsgText[sizeof(sgszMsgText) - 1] = '\0';
	log_dump_computer_info();
	log_printf("%s", sgszMsgText);
	log_printf("\r\n");
	fault_log_stack(NULL);
	log_flush(TRUE);
#else
	char Text[256];

	wvsprintf(Text, pszFmt, va);
#endif
	if (ghMainWnd)
		SetWindowPos(ghMainWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
#if VERSION == 105
	MessageBox(ghMainWnd, sgszMsgText, "ERROR", MB_TASKMODAL | MB_ICONHAND);
#else
	MessageBox(ghMainWnd, Text, "ERROR", MB_TASKMODAL | MB_ICONHAND);
#endif
}

/**
 * @brief Cleans up after a fatal application error.
 */
static void FreeDlg()
{
	if (terminating && cleanup_thread_id != GetCurrentThreadId())
		Sleep(20000);

	terminating = TRUE;
	cleanup_thread_id = GetCurrentThreadId();

	dx_cleanup();

	if (gbMaxPlayers > 1) {
		if (SNetLeaveGame(3))
			Sleep(2000);
	}

	SNetDestroy();
	ShowCursor(TRUE);
}

/**
 * @brief Terminates the game and displays an error message box.
 * @param pszFmt Optional error message.
 * @param ... (see printf)
 */
void __cdecl app_fatal(const char *pszFmt, ...)
{
	va_list va;

	va_start(va, pszFmt);
	FreeDlg();
#if defined(_DEBUG) || VERSION < 109
	TriggerBreak();
#endif

	if (pszFmt)
		MsgBox(pszFmt, va);

	va_end(va);

	init_cleanup(FALSE);
	exit(1);
	ExitProcess(1);
}

/**
 * @brief Displays a warning message box based on the given formatted error message.
 * @param pszFmt Error message format
 * @param ... Additional parameters for message format
 */
void __cdecl DrawDlg(const char *pszFmt, ...)
{
	va_list arglist;
	char text[256];

	assert(pszFmt);
	va_start(arglist, pszFmt);
	wvsprintf(text, pszFmt, arglist);
	va_end(arglist);
	SDrawMessageBox(text, APP_NAME, MB_TASKMODAL | MB_ICONEXCLAMATION);
}

#ifdef _DEBUG
/**
 * @brief Show an error and exit the application.
 * @param nLineNo The line number of the assertion
 * @param pszFile File name where the assertion is located
 * @param pszFail Fail message
 */
void assert_fail(int nLineNo, const char *pszFile, const char *pszFail)
{
	app_fatal("assertion failed (%d:%s)\n%s", nLineNo, pszFile, pszFail);
}
#endif

/**
 * @brief Terminates the game with a DirectDraw assertion message box.
 */
void DDErrMsg(DWORD error_code, int log_line_nr, const char *log_file_path)
{
	const char *msg;

	if (error_code) {
		msg = GetErrorStr(error_code);
		app_fatal("Direct draw error (%s:%d)\n%s", log_file_path, log_line_nr, msg);
	}
}

/**
 * @brief Terminates the game with a DirectSound assertion message box.
 */
void DSErrMsg(DWORD error_code, int log_line_nr, const char *log_file_path)
{
	const char *msg;

	if (error_code) {
		msg = GetErrorStr(error_code);
		app_fatal("Direct sound error (%s:%d)\n%s", log_file_path, log_line_nr, msg);
	}
}

/**
 * @brief Centres the given dialog box.
 */
void center_window(HWND hDlg)
{
	LONG w, h;
	int screenW, screenH;
	tagRECT Rect;
	HDC hdc;

	GetWindowRect(hDlg, &Rect);
	w = Rect.right - Rect.left;
	h = Rect.bottom - Rect.top;
	hdc = GetDC(hDlg);
	screenW = GetDeviceCaps(hdc, HORZRES);
	screenH = GetDeviceCaps(hdc, VERTRES);
	ReleaseDC(hDlg, hdc);

	if (!SetWindowPos(hDlg, HWND_TOP, (screenW - w) / 2, (screenH - h) / 2, 0, 0, SWP_NOZORDER | SWP_NOSIZE)) {
		app_fatal("center_window: %s", TraceLastError());
	}
}

/**
 * @brief Sets the text of the given dialog.
 */
static void TextDlg(HWND hDlg, const char *text)
{
	center_window(hDlg);

	if (text)
		SetDlgItemText(hDlg, 1000, text);
}

/**
 * @brief Callback function which processes messages sent to the given dialog box.
 */
static BOOL CALLBACK FuncDlg(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg) {
	case WM_INITDIALOG:
		TextDlg(hDlg, (char *)lParam);
		break;
	case WM_COMMAND:
		if (LOWORD(wParam) == IDOK) {
			EndDialog(hDlg, TRUE);
		} else if (LOWORD(wParam) == IDCANCEL) {
			EndDialog(hDlg, FALSE);
		}
		break;
	default:
		return FALSE;
	}

	return TRUE;
}

#if VERSION == 100
PAD_NAMES(appfat_ErrDlg, 0, 0, 0, 1)
#endif
/**
 * @brief Terminates the game and displays an error dialog box based on the given dialog_id.
 */
void ErrDlg(int dialog_id, DWORD error_code, const char *log_file_path, int log_line_nr)
{
	const char *size;
	LPARAM dwInitParam[128];

	FreeDlg();

	size = strrchr(log_file_path, '\\');
	if (size)
		log_file_path = size + 1;

	wsprintf((LPSTR)dwInitParam, "%s\nat: %s line %d", GetErrorStr(error_code), log_file_path, log_line_nr);
	if (DialogBoxParam(ghInst, MAKEINTRESOURCE(dialog_id), ghMainWnd, (DLGPROC)FuncDlg, (LPARAM)dwInitParam) == -1)
		app_fatal("ErrDlg: %d", dialog_id);

	app_fatal(NULL);
}

#ifndef HELLFIRE
/**
 * @brief Displays a warning dialog box based on the given dialog_id and error code.
 */
void ErrOkDlg(int dialog_id, DWORD error_code, const char *log_file_path, int log_line_nr)
{
	const char *size;
	LPARAM dwInitParam[128];

	size = strrchr(log_file_path, '\\');
	if (size)
		log_file_path = size + 1;

	wsprintf((LPSTR)dwInitParam, "%s\nat: %s line %d", GetErrorStr(error_code), log_file_path, log_line_nr);
	DialogBoxParam(ghInst, MAKEINTRESOURCE(dialog_id), ghMainWnd, (DLGPROC)FuncDlg, (LPARAM)dwInitParam);
}
#endif

/**
 * @brief Terminates the game with a file not found error dialog.
 */
void FileErrDlg(const char *error)
{
	FreeDlg();

	if (!error)
		error = "";

	if (DialogBoxParam(ghInst, MAKEINTRESOURCE(IDD_DIALOG3), ghMainWnd, (DLGPROC)FuncDlg, (LPARAM)error) == -1)
		app_fatal("FileErrDlg");

	app_fatal(NULL);
}

/**
 * @brief Terminates the game with an out of disk space error dialog.
 */
void DiskFreeDlg(const char *error)
{
	FreeDlg();

	if (DialogBoxParam(ghInst, MAKEINTRESOURCE(IDD_DIALOG7), ghMainWnd, (DLGPROC)FuncDlg, (LPARAM)error) == -1)
		app_fatal("DiskFreeDlg");

	app_fatal(NULL);
}

/**
 * @brief Terminates the game with an insert CD error dialog.
 */
#if VERSION == 100
void InsertCDDlg()
#else
BOOL InsertCDDlg()
#endif
{
	int nResult;

	ShowCursor(TRUE);

	nResult = DialogBoxParam(ghInst, MAKEINTRESOURCE(IDD_DIALOG9), ghMainWnd, (DLGPROC)FuncDlg, (LPARAM) "");
	if (nResult == -1)
		app_fatal("InsertCDDlg");

	ShowCursor(FALSE);

#if VERSION != 100
	return nResult == IDOK;
#endif
}

#ifndef HELLFIRE
/**
 * @brief Terminates the game with a read-only directory error dialog.
 */
void DirErrorDlg(const char *error)
{
	FreeDlg();

	if (DialogBoxParam(ghInst, MAKEINTRESOURCE(IDD_DIALOG11), ghMainWnd, (DLGPROC)FuncDlg, (LPARAM)error) == -1)
		app_fatal("DirErrorDlg");

	app_fatal(NULL);
}
#endif

#if !defined(HELLFIRE) || HELLFIRE == 101
/*
 * unused: stand-ins for code of the original build. LINK sorts the COMDATs for
 * /OPT:ICF by size with an unstable qsort, so the count and sizes of these
 * (100 bytes; Diablo: 80, 100, 23, 8, 8, 55; Diablo 1.05: 16, 16, 64, 64, 16, 64, 16, 64, 16, 80; Diablo 1.07: 59, 51, 58, 80, 9;
 * Diablo 1.08: 5, 49, 5, 42, 57, 27; Spawn 1.08: 55, 61, 9, 29, 55; Hellfire 1.01: 22, 14, 56, 9, 60, 34) pick the
 * copy of each set of identical functions that survives.
 */
#ifdef HELLFIRE
extern "C" int zzdummy0(int a) { int x = a; x -= a << 17; x ^= x >> 22; x ^= x >> 26; return x; }
extern "C" int zzdummy1(int a) { int x = a; x ^= 0x37b25c5; x ^= x >> 8; return x; }
extern "C" int zzdummy2(int a) { int x = a; x = x * 0x30791735; x ^= 0x699cdb83; x = x * 0x3b + a; x = x * 0x46676ad5; x ^= x >> 5; x ^= 0x1b; x ^= x >> 18; x ^= 0x1777b00d; x += 0x22; return x; }
extern "C" int zzdummy3(int a) { int x = a; x = x * 0x69cf9ac9; return x; }
extern "C" int zzdummy4(int a) { int x = a; x -= a << 24; x ^= x >> 23; x ^= x >> 7; x ^= 0x6d; x -= a << 1; x -= a << 26; x ^= x >> 27; x ^= 0x64291145; x = x * 0xc + a; return x; }
extern "C" int zzdummy5(int a) { int x = a; x ^= 0x30; x -= a << 21; x = x * 0x2c61c5eb; x ^= x >> 15; x ^= x >> 16; return x; }
#elif defined(SPAWN) && VERSION == 108
extern "C" int zzdummy0(int a) { int x = a; x ^= x >> 28; x = x * 0x29845668; x -= a << 4; x -= a << 10; x += 0x6d; x ^= x >> 23; x = x * 0xc; x ^= x >> 2; x ^= x >> 1; return x; }
extern "C" int zzdummy1(int a) { int x = a; x ^= x >> 5; x ^= x >> 17; x ^= x >> 4; x = x * 0xb7c9606; x -= a << 14; x -= a << 17; x ^= 0x3b2dbe35; x = x * 0x2f + a; x = x * 0x1d2b787c; return x; }
extern "C" int zzdummy2(int a) { int x = a; x = x * 0x57fd83b; return x; }
extern "C" int zzdummy3(int a) { int x = a; x ^= 0x6f0661d; x = x * 0x20 + a; x -= a << 10; x ^= x >> 7; return x; }
extern "C" int zzdummy4(int a) { int x = a; x ^= x >> 7; x ^= x >> 6; x ^= x >> 24; x = x * 0x1dc18798; x = x * 0x2d; x ^= 0x33; x -= a << 18; x = x * 0x39d75e1a; x -= a << 17; x += 0x4c; return x; }
#elif VERSION == 105
extern "C" int zzdummy0(int a) { int x = a; x ^= 0x1e; return x; }
extern "C" int zzdummy1(int a) { int x = a; x ^= 0xa; return x; }
extern "C" int zzdummy2(int a) { int x = a; x -= a << 23; x ^= x >> 13; x -= a << 13; x = x * 0x46659d23; return x; }
extern "C" int zzdummy3(int a) { int x = a; x ^= 0x49bdeda9; x -= a << 14; x = x * 0x4354a2b7; x = x * 0x3d + a; x ^= x >> 30; return x; }
extern "C" int zzdummy4(int a) { int x = a; x ^= 0x6f; return x; }
extern "C" int zzdummy5(int a) { int x = a; x ^= x >> 28; x = x * 0x49 + a; x += 0x5e8811b9; x = x * 0x62 + a; x += 0x5a; x -= a << 18; return x; }
extern "C" int zzdummy6(int a) { int x = a; x += 0x63; return x; }
extern "C" int zzdummy7(int a) { int x = a; x += 0x5ec6d173; x += 0x2e7bfc41; x ^= 0x102246a5; x -= a << 24; x = x * 0x6a + a; x -= a << 16; return x; }
extern "C" int zzdummy8(int a) { int x = a; x += 0x51; return x; }
extern "C" int zzdummy9(int a) { int x = a; x -= a << 9; x = x * 0x3e + a; x ^= x >> 7; x ^= x >> 13; x -= a << 25; x = x * 0x1a + a; x = x * 0x32; return x; }
#elif VERSION == 107
extern "C" int zzdummy0(int a) { int x = a; x -= a << 13; x ^= x >> 28; x ^= 0x1ee887cd; x ^= x >> 19; x = x * 0x62 + a; x -= a << 13; x ^= 0x55; x += 0x20237c81; x -= a << 5; x ^= x >> 27; return x; }
extern "C" int zzdummy1(int a) { int x = a; x -= a << 3; x += 0x704a01d9; x ^= 0x7e070e55; x += 0x46f328f7; x ^= x >> 12; x -= a << 2; x = x * 0x1ae9fd37; x ^= 0x62c46c39; return x; }
extern "C" int zzdummy2(int a) { int x = a; x ^= 0x423e93d3; x ^= x >> 17; x ^= x >> 29; x = x * 0x73; x -= a << 24; x ^= x >> 5; x ^= 0x297d844d; x -= a << 21; x = x * 0x1abbf163; return x; }
extern "C" int zzdummy3(int a) { int x = a; x += 0x366a1f19; x ^= x >> 3; x ^= x >> 13; x ^= 0x5f; x ^= x >> 30; x = x * 0x3 + a; x ^= x >> 4; x ^= 0x34ee133f; x = x * 0x2c + a; x += 0x29fb1ec7; x = x * 0x55 + a; x ^= 0x5fed6e0d; x ^= x >> 16; return x; }
extern "C" int zzdummy4(int a) { int x = a; x = x * 0x627834f; return x; }
#elif VERSION == 108
extern "C" int zzdummy0(int a) { int x = a; x = x * 3 + 0x3; return x; }
extern "C" int zzdummy1(int a) { int x = a; x ^= x >> 9; x ^= x >> 22; x ^= 0x252c311d; x ^= x >> 24; x = x * 0x22 + a; x ^= x >> 8; x -= a << 15; x ^= 0xee994fc; return x; }
extern "C" int zzdummy2(int a) { int x = a; x = x * 3 + 0x4; return x; }
extern "C" int zzdummy3(int a) { int x = a; x -= a << 14; x -= a << 16; x ^= x >> 14; x ^= x >> 30; x = x * 0x18; x ^= x >> 6; return x; }
extern "C" int zzdummy4(int a) { int x = a; x ^= 0xc88450a; x = x * 0x4e + a; x = x * 0x63 + a; x ^= x >> 10; x ^= x >> 25; x = x * 0x62 + a; x = x * 0x15e8554d; x -= a << 16; return x; }
extern "C" int zzdummy5(int a) { int x = a; x = x * 0x5 + a; x -= a << 19; x ^= x >> 2; x ^= x >> 14; return x; }
#elif defined(SPAWN)
extern "C" int zzdummy6(int a) { int x = a; x ^= 0x70d4f9b1; x -= a << 26; x += 0x1f41a57f; x ^= x >> 28; x = x * 0x70; x -= a << 8; x ^= x >> 26; x = x * 0x70523769 + a; x -= a << 10; x ^= 0x1f9a9d69; x -= a << 28; x ^= x >> 2; x += 0x4b; x = x * 0x29; x += 0x6d; x -= a << 8; x = x * 0x584cbe01; return x; }
#else
extern "C" int zzdummy0(int a) { int x = a; x = x * 0x46 + a; x -= a << 5; x ^= x >> 30; x ^= 0x50e63c05; x ^= 0x38; x ^= x >> 21; x -= a << 23; x -= a << 30; x = x * 0x7e7418cf; x -= a << 4; x ^= x >> 8; x = x * 0x63fc8bd + a; x -= a << 12; return x; }
extern "C" int zzdummy1(int a) { int x = a; x ^= 0x7c7df8b9; x += 0x5c; x ^= x >> 28; x = x * 0x5e + a; x = x * 0x14 + a; x = x * 0x38132f2b + a; x ^= 0x2b; x = x * 0x153f4f27; x += 0x2501fbc5; x ^= x >> 21; x ^= 0x1d; x += 0x63; x = x * 0x8; x ^= 0x4f; x = x * 0x32; x ^= x >> 11; x -= a << 5; x += 0x3d559777; x = x * 0x3f0af159 + a; return x; }
extern "C" int zzdummy2(int a) { int x = a; x ^= x >> 3; x = x * 0x4fe4ab87 + a; x ^= x >> 22; return x; }
extern "C" int zzdummy3(int a) { int x = a; x ^= x >> 15; return x; }
extern "C" int zzdummy4(int a) { int x = a; x ^= x >> 23; return x; }
extern "C" int zzdummy5(int a) { int x = a; x -= a << 6; x ^= x >> 23; x += 0x779c9cb9; x = x * 0x67; x ^= 0x6a; x ^= x >> 18; x ^= x >> 11; x ^= x >> 18; x -= a << 18; return x; }
#endif
#endif
