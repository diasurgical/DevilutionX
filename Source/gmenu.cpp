/**
 * @file gmenu.cpp
 *
 * Implementation of the in-game navigation and interaction.
 */
#include "all.h"

static BYTE sgbGameSpin;
static BYTE *sgpLogo;
static BYTE *sgpSpinCels;
static BYTE *sgpMenuCels;
static BYTE *sgpSliderCels;
#ifdef HELLFIRE
int sgdwlogoanimtick;
BYTE logoanim_frame;
#endif
static BYTE *sgpBarCels;
#if VERSION == 100
// Declaration order controls which pointer VC4.2 loads first in gmenu_up_down.
static TMenuItem *sgpCurrItem;
static TMenuItem *sgpMenu;
#else
static TMenuItem *sgpMenu;
static TMenuItem *sgpCurrItem;
#endif
static int sgdwMenuItems;
static int sglSpinnerTime;
static BOOLEAN sgbTracking;
/** Maps from font index to bigtgold.cel frame number. */
const BYTE lfontframe[] = {
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 37, 49, 38, 0, 39, 40, 47,
	42, 43, 41, 45, 52, 44, 53, 55, 36, 27,
	28, 29, 30, 31, 32, 33, 34, 35, 51, 50,
	0, 46, 0, 54, 0, 1, 2, 3, 4, 5,
	6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
	16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
	26, 42, 0, 43, 0, 0, 0, 1, 2, 3,
	4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
	14, 15, 16, 17, 18, 19, 20, 21, 22, 23,
	24, 25, 26, 20, 0, 21, 0, 0
};
/** Maps from bigtgold.cel frame number to character width. */
const BYTE lfontkern[] = {
	18, 33, 21, 26, 28, 19, 19, 26, 25, 11,
	12, 25, 19, 34, 28, 32, 20, 32, 28, 20,
	28, 36, 35, 46, 33, 33, 24, 11, 23, 22,
	22, 21, 22, 21, 21, 21, 32, 10, 20, 36,
	31, 17, 13, 12, 13, 18, 16, 11, 20, 21,
	11, 10, 12, 11, 21, 23
};
void (*sgfnMenuUpdateFcn)(TMenuItem *);

#if VERSION == 100
PAD_NAMES(gmenu_gmenu_print_text, 0, 0, 1, 5)
#elif VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(gmenu_gmenu_print_text, 0, 0, 9, f)
#endif
static void gmenu_print_text(int x, int y, const char *pszStr)
{
	BYTE c;

	assert(pszStr);
	while (*pszStr) {
		c = gbFontTransTbl[(BYTE)*pszStr++];
		c = lfontframe[c];
		if (c != 0)
			CelDrawLight(x, y, sgpMenuCels, c, 46);
		x += lfontkern[c] + 2;
	}
}

#if VERSION == 100
PAD_NAMES(gmenu_gmenu_draw_pause, 0, 0, 1, b)
#endif
void gmenu_draw_pause()
{
	if (currlevel != 0)
		RedBack();
	if (!sgpMenu) {
		nLVal = 0;
		gmenu_print_text(316 + PANEL_LEFT, 336, "Pause");
	}
}

void FreeGMenu()
{
	MemFreeDbg(sgpLogo);
	MemFreeDbg(sgpMenuCels);
	MemFreeDbg(sgpSpinCels);
	MemFreeDbg(sgpSliderCels);
	MemFreeDbg(sgpBarCels);
}

void gmenu_init_menu()
{
	assert(!sgpLogo);
	sgbGameSpin = 1;
#ifdef HELLFIRE
	logoanim_frame = 1;
#endif
	sgpMenu = NULL;
	sgpCurrItem = NULL;
	sgfnMenuUpdateFcn = NULL;
	sgdwMenuItems = 0;
	sgbTracking = FALSE;
#ifdef HELLFIRE
	sgpLogo = LoadFileInMem("Data\\hf_logo3.CEL", NULL);
#else
	sgpLogo = LoadFileInMem("Data\\Diabsmal.CEL", NULL);
#endif
	sgpMenuCels = LoadFileInMem("Data\\BigTGold.CEL", NULL);
	sgpSpinCels = LoadFileInMem("Data\\PentSpin.CEL", NULL);
	sgpSliderCels = LoadFileInMem("Data\\option.CEL", NULL);
	sgpBarCels = LoadFileInMem("Data\\optbar.CEL", NULL);
}

BOOL gmenu_is_active()
{
	return sgpMenu != NULL;
}

static void gmenu_up_down(BOOL isDown)
{
	int i;

	if (!sgpCurrItem) {
		return;
	}
	sgbTracking = FALSE;
	i = sgdwMenuItems;
	while (i--) {
		if (isDown) {
			sgpCurrItem++;
			if (!sgpCurrItem->fnMenu)
				sgpCurrItem = &sgpMenu[0];
		} else {
			if (sgpCurrItem == sgpMenu)
				sgpCurrItem = &sgpMenu[sgdwMenuItems];
			sgpCurrItem--;
		}
		if ((sgpCurrItem->dwFlags & GMENU_ENABLED) != 0) {
			if (i)
				PlaySFX(IS_TITLEMOV);
			return;
		}
	}
}

void gmenu_set_items(TMenuItem *pItem, void (*gmFunc)(TMenuItem *))
{
	PauseMode = 0;
	sgpMenu = pItem;
	sgbTracking = FALSE;
	sgfnMenuUpdateFcn = gmFunc;
	if (gmFunc) {
		sgfnMenuUpdateFcn(sgpMenu);
		pItem = sgpMenu;
	}
	sgdwMenuItems = 0;
	if (sgpMenu) {
		for (pItem = sgpMenu; pItem->fnMenu; pItem++) {
			sgdwMenuItems++;
		}
	}
	// BUGFIX: OOB access when sgdwMenuItems is 0; should be set to NULL instead.
	sgpCurrItem = &sgpMenu[sgdwMenuItems - 1];
	gmenu_up_down(TRUE);
}

static void gmenu_clear_buffer(int x, int y, DWORD width, int height)
{
	BYTE *i;

	assert(gpBuffer);
	i = gpBuffer + nBuffWTbl[y] + x;
	while (height--) {
		FillMemory(i, width, 205);
		i -= BUFFER_WIDTH;
	}
}

static int gmenu_get_lfont(TMenuItem *pItem)
{
	int i;
	const char *text;
	BYTE c;

	if (pItem->dwFlags & GMENU_SLIDER)
		return 490;
	i = 0;
	text = pItem->pszStr;
	while (*text) {
		c = gbFontTransTbl[(BYTE)*text++];
		i += lfontkern[lfontframe[c]] + 2;
	}
	return i - 2;
}

static void gmenu_draw_menu_item(TMenuItem *pItem, int y)
{
	DWORD w, x, nSteps, step, pos;

	w = gmenu_get_lfont(pItem);
	if (pItem->dwFlags & GMENU_SLIDER) {
		x = 16 + w / 2 + SCREEN_X;
#if VERSION >= 108
		int fillX = x + 2;
		int fillY = y - 2;
#endif
		CelDraw(x + PANEL_LEFT, y - 10, sgpBarCels, 1, 287);
		step = pItem->dwFlags & 0xFFF;
		nSteps = (pItem->dwFlags & 0xFFF000) >> 12;
		if (nSteps < 2)
			nSteps = 2;
		pos = step * 256 / nSteps;
#if VERSION < 108
		gmenu_clear_buffer(x + 2 + PANEL_LEFT, y - 12, pos + 13, 28);
#else
		gmenu_clear_buffer(fillX + PANEL_LEFT, fillY - 10, pos + 13, 28);
#endif
		x += pos;
		CelDraw(x + 2 + PANEL_LEFT, y - 12, sgpSliderCels, 1, 27);
	}
	x = SCREEN_WIDTH / 2 - w / 2 + SCREEN_X;
	nLVal = (pItem->dwFlags & GMENU_ENABLED) ? 0 : 15;
	gmenu_print_text(x, y, pItem->pszStr);
	if (pItem == sgpCurrItem) {
		CelDraw(x - 54, y + 1, sgpSpinCels, sgbGameSpin, 48);
		CelDraw(x + 4 + w, y + 1, sgpSpinCels, sgbGameSpin, 48);
	}
}

void gmenu_draw()
{
	TMenuItem *i;
	int y;
	DWORD ticks;

	if (sgpMenu) {
		if (sgfnMenuUpdateFcn)
			sgfnMenuUpdateFcn(sgpMenu);
#ifdef HELLFIRE
		ticks = GetTickCount();
		if ((int)(ticks - sgdwlogoanimtick) > 25) {
			logoanim_frame++;
			if (logoanim_frame > 16)
				logoanim_frame = 1;
			sgdwlogoanimtick = ticks;
		}
		CelDraw((SCREEN_WIDTH - 430) / 2 + SCREEN_X, 102 + SCREEN_Y, sgpLogo, logoanim_frame, 430);
#else
		CelDraw((SCREEN_WIDTH - 296) / 2 + SCREEN_X, 102 + SCREEN_Y, sgpLogo, 1, 296);
#endif
		y = 160 + SCREEN_Y;
		i = sgpMenu;
		while (i->fnMenu) {
			gmenu_draw_menu_item(i, y);
			y += 45;
			i++;
		}

#ifndef HELLFIRE
		ticks = GetTickCount();
#endif
		if ((int)(ticks - sglSpinnerTime) > 25) { // BUGFIX: thould be 50ms
			sgbGameSpin++;
			if (sgbGameSpin == 9)
				sgbGameSpin = 1;
			sglSpinnerTime = ticks;
		}
	}
}

static void gmenu_left_right(BOOL isRight)
{
	int step, steps;

	if (!(sgpCurrItem->dwFlags & GMENU_SLIDER))
		return;

	step = sgpCurrItem->dwFlags & 0xFFF;
	steps = (int)(sgpCurrItem->dwFlags & 0xFFF000) >> 12;
	if (isRight) {
		if (step == steps)
			return;
		step++;
	} else {
		if (step == 0)
			return;
		step--;
	}
	sgpCurrItem->dwFlags &= 0xFFFFF000;
	sgpCurrItem->dwFlags |= step;
	sgpCurrItem->fnMenu(FALSE);
}

BOOL gmenu_presskeys(int vkey)
{
	if (!sgpMenu)
		return FALSE;
	assert(sgpCurrItem);
	switch (vkey) {
	case VK_SPACE:
		return FALSE;
	case VK_LEFT:
		gmenu_left_right(FALSE);
		break;
	case VK_RIGHT:
		gmenu_left_right(TRUE);
		break;
	case VK_UP:
		gmenu_up_down(FALSE);
		break;
	case VK_DOWN:
		gmenu_up_down(TRUE);
		break;
	case VK_RETURN:
		assert(sgpCurrItem);
		if ((sgpCurrItem->dwFlags & GMENU_ENABLED) != 0) {
			PlaySFX(IS_TITLEMOV);
			sgpCurrItem->fnMenu(TRUE);
		}
		break;
	case VK_ESCAPE:
		PlaySFX(IS_TITLEMOV);
		gmenu_set_items(NULL, NULL);
		break;
	}
	return TRUE;
}

static BOOLEAN gmenu_get_mouse_slider(int *plOffset)
{
	assert(plOffset);
	*plOffset = 282;
	if (MouseX < 282 + PANEL_LEFT) {
		*plOffset = 0;
		return FALSE;
	}
	if (MouseX > 538 + PANEL_LEFT) {
		*plOffset = 256;
		return FALSE;
	}
	*plOffset = MouseX - 282 - PANEL_LEFT;
	return TRUE;
}

BOOL gmenu_on_mouse_move()
{
	int step, nSteps;

	assert(sgpCurrItem);
	if (!sgbTracking)
		return FALSE;
	gmenu_get_mouse_slider(&step);
	nSteps = (int)(sgpCurrItem->dwFlags & 0xFFF000) >> 12;
	step *= nSteps;
	step /= 256;

	sgpCurrItem->dwFlags &= 0xFFFFF000;
	sgpCurrItem->dwFlags |= step;
	sgpCurrItem->fnMenu(FALSE);
	return TRUE;
}

BOOL gmenu_left_mouse(BOOL isDown)
{
	TMenuItem *pItem;
	DWORD i, w;
	int dummy;

	if (!isDown) {
		if (!sgbTracking) {
			return FALSE;
		}
		sgbTracking = FALSE;
		return TRUE;
	}

	if (!sgpMenu) {
		return FALSE;
	}
	if (MouseY >= PANEL_TOP) {
		return FALSE;
	}
	if (MouseY - 117 < 0) {
		return TRUE;
	}
	i = (MouseY - 117) / 45;
	if (i >= sgdwMenuItems) {
		return TRUE;
	}
	pItem = &sgpMenu[i];
	if (!(sgpMenu[i].dwFlags & GMENU_ENABLED)) {
		return TRUE;
	}
	w = gmenu_get_lfont(pItem);
	if (MouseX < SCREEN_WIDTH / 2 - w / 2) {
		return TRUE;
	}
	if (MouseX > SCREEN_WIDTH / 2 + w / 2) {
		return TRUE;
	}
	sgpCurrItem = pItem;
	PlaySFX(IS_TITLEMOV);
	if (pItem->dwFlags & GMENU_SLIDER) {
		sgbTracking = gmenu_get_mouse_slider(&dummy);
		gmenu_on_mouse_move();
	} else {
		sgpCurrItem->fnMenu(TRUE);
	}
	return TRUE;
}

void gmenu_enable(TMenuItem *pMenuItem, BOOL enable)
{
	assert(pMenuItem);
	if (enable)
		pMenuItem->dwFlags |= GMENU_ENABLED;
	else
		pMenuItem->dwFlags &= ~GMENU_ENABLED;
}

/**
 * @brief Set the TMenuItem slider position based on the given value
 */
void gmenu_slider_set(TMenuItem *pItem, int min, int max, int value)
{
	int nSteps;

	assert(pItem);
	nSteps = (int)(pItem->dwFlags & 0xFFF000) >> 12;
	if (nSteps < 2)
		nSteps = 2;
	value -= min;
	value *= nSteps;
	value += (max - min - 1) / 2;
	value /= max - min;
	pItem->dwFlags &= 0xFFFFF000;
	pItem->dwFlags |= value;
}

/**
 * @brief Get the current value for the slider
 */
int gmenu_slider_get(TMenuItem *pItem, int min, int max)
{
	int nSteps, step;

	assert(pItem);
	step = pItem->dwFlags & 0xFFF;
	nSteps = (int)(pItem->dwFlags & 0xFFF000) >> 12;
	if (nSteps < 2)
		nSteps = 2;
	return min + (step * (max - min) + (nSteps - 1) / 2) / nSteps;
}

/**
 * @brief Set the number of steps for the slider
 */
void gmenu_slider_steps(TMenuItem *pItem, int steps)
{
	assert(pItem);
	assert((DWORD)steps >= MIN_SLIDER_TICKS && (DWORD)steps <= MAX_SLIDER_TICKS);
	pItem->dwFlags &= 0xFF000FFF;
	pItem->dwFlags |= (steps << 12) & 0xFFF000;
}
