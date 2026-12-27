/**
 * @file scrollrt.cpp
 *
 * Implementation of functionality for rendering the dungeons, monsters and calling other render routines.
 */
#include "all.h"
#include "../3rdParty/Storm/Source/storm.h"
#if VERSION == 100
PAD_NAMES(scrollrt, 0, 0, 0, 9)
#endif

// Line numbers of the error reports: SCROLLRT.CPP was 704 lines shorter above DoBlitScreen in 1.00,
// 68 in 1.02-1.05, 52 in Hellfire
#ifdef HELLFIRE
#define SCRL_LINE(l) ((l) - 52)
#elif VERSION == 100
#define SCRL_LINE(l) ((l) - 704)
#elif VERSION < 107
#define SCRL_LINE(l) ((l) - 68)
#else
#define SCRL_LINE(l) (l)
#endif
#ifdef HELLFIRE
#define SCRL_FILE "SCROLLRT.cpp"
#else
#define SCRL_FILE SRC_DIR "SCROLLRT.CPP"
#endif

/** unused */
char sgszRegSig6[128] = "REGISTRATION_BLOCK";
/**
 * Specifies the current light entry.
 */
int nLVal;
/**
 * Specifies the monster_num to render.
 */
int gnMI;
int nBuffWTbl[1024];
BYTE sgSaveBack[8192];
static DWORD sgdwCursX;
/**
 * Lower bound of back buffer.
 */
BYTE *glClipY;
static DWORD sgdwCursY;
/**
 * Specifies the current MIN block of the level CEL file, as used during rendering of the level tiles.
 *
 * frameNum  := block & 0x0FFF
 * frameType := block & 0x7000 >> 12
 */
DWORD gdwPNum;
static DWORD sgdwCursWdt;
static DWORD sgdwCursHgt;
#ifdef HELLFIRE
BOOLEAN AutoMapShowItems = FALSE;
#endif
/**
 * Specifies the type of arches to render.
 */
char gbPartialTrans;
static DWORD sgdwOldX;
/**
 * Specifies whether transparency is active for the current CEL file being decoded.
 */
int nTrans;
/**
 * Specifies the current dungeon piece ID of the level, as used during rendering of the level tiles.
 */
int gnPieceNum;
static DWORD sgdwOldY;
static DWORD sgdwOldWdt;
static DWORD sgdwOldHgt;
/**
 * Describes the surface being rendered.
 */
DDSURFACEDESC sgDDSD;
extern const char sgszUnknownAction[] = "unknown action";
const char *szMonModeAssert[18] = {
	"standing",
	"walking (1)",
	"walking (2)",
	"walking (3)",
	"attacking",
	"getting hit",
	"dying",
	"attacking (special)",
	"fading in",
	"fading out",
	"attacking (ranged)",
	"standing (special)",
	"attacking (special ranged)",
	"delaying",
	"charging",
	"stoned",
	"healing",
	"talking"
};
const char *szPlrModeAssert[12] = {
	"standing",
	"walking (1)",
	"walking (2)",
	"walking (3)",
	"attacking (melee)",
	"attacking (ranged)",
	"blocking",
	"getting hit",
	"dying",
	"casting a spell",
	"changing levels",
	"quitting"
};

void (*DrawPlrProc)(int, int, int, int, int, BYTE *, int, int, int, int);

/* data */

/* used in 1.00 debug */

/**
 * @brief Clear cursor state
 */
void ClearCursor() // CODE_FIX: this was supposed to be in cursor.cpp
{
	sgdwCursWdt = 0;
	sgdwOldWdt = 0;
}

#if VERSION == 100
PAD_NAMES(scrollrt_scrollrt_draw_cursor_back_buffer, 0, 0, 1, d)
#elif VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(scrollrt_scrollrt_draw_cursor_back_buffer, 0, 0, 0, f)
#endif
/**
 * @brief Remove the cursor from the back buffer
 */
static void scrollrt_draw_cursor_back_buffer()
{
	BYTE *dst, *src;
	DWORD i;

	if (sgdwCursWdt == 0) {
		return;
	}

	assert(gpBuffer);
	dst = &gpBuffer[SCREENXY(sgdwCursX, sgdwCursY)];
	src = sgSaveBack;
	i = sgdwCursHgt;
	while (i--) {
		memcpy(dst, src, sgdwCursWdt);
		src += sgdwCursWdt;
		dst += BUFFER_WIDTH;
	}

	sgdwOldX = sgdwCursX;
	sgdwOldY = sgdwCursY;
	sgdwOldWdt = sgdwCursWdt;
	sgdwOldHgt = sgdwCursHgt;
	sgdwCursWdt = 0;
}

#if VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(scrollrt_scrollrt_draw_cursor_item, 0, 0, 1, 7)
#endif
/**
 * @brief Draw the cursor on the back buffer
 */
static void scrollrt_draw_cursor_item()
{
	DWORD i;
	int mx, my, col;
	BYTE *src, *dst;

	assert(! sgdwCursWdt);

	if (pcurs <= CURSOR_NONE || cursW == 0 || cursH == 0) {
		return;
	}

	mx = MouseX - 1;
	if (mx < 0) {
		mx = 0;
	} else if (mx > SCREEN_WIDTH - 1) {
		return;
	}
	my = MouseY - 1;
	if (my < 0) {
		my = 0;
	} else if (my > SCREEN_HEIGHT - 1) {
		return;
	}

	sgdwCursX = mx;
	sgdwCursWdt = mx + cursW + 1;
	if (sgdwCursWdt > SCREEN_WIDTH - 1) {
		sgdwCursWdt = SCREEN_WIDTH - 1;
	}
	sgdwCursX &= ~3;
	sgdwCursWdt |= 3;
	sgdwCursWdt = sgdwCursWdt - sgdwCursX + 1;

	sgdwCursY = my;
	sgdwCursHgt = my + cursH + 1;
	if (sgdwCursHgt > SCREEN_HEIGHT - 1) {
		sgdwCursHgt = SCREEN_HEIGHT - 1;
	}
	sgdwCursHgt = sgdwCursHgt - sgdwCursY + 1;

	assert(sgdwCursWdt * sgdwCursHgt < sizeof sgSaveBack);
	assert(gpBuffer);
	src = &gpBuffer[SCREENXY(sgdwCursX, sgdwCursY)];
	dst = sgSaveBack;

	i = sgdwCursHgt;
	while (i--) {
		memcpy(dst, src, sgdwCursWdt);
		dst += sgdwCursWdt;
		src += BUFFER_WIDTH;
	}

	mx++;
	my++;
	glClipY = &gpBuffer[nBuffWTbl[SCREEN_HEIGHT + SCREEN_Y] - cursW - 2];

	if (pcurs >= CURSOR_FIRSTITEM) {
		col = PAL16_YELLOW + 5;
		if (plr[myplr].HoldItem._iMagical != 0) {
			col = PAL16_BLUE + 5;
		}
		if (!plr[myplr].HoldItem._iStatFlag) {
			col = PAL16_RED + 5;
		}
#ifdef HELLFIRE
		if (pcurs <= 179) {
#endif
			CelBlitOutlineSafe(col, mx + SCREEN_X, my + cursH + SCREEN_Y - 1, pCursCels, pcurs, cursW, 0, 8);
			if (col != PAL16_RED + 5) {
				CelClippedDrawSafe(mx + SCREEN_X, my + cursH + SCREEN_Y - 1, pCursCels, pcurs, cursW, 0, 8);
			} else {
				CelDrawLightRedSafe(mx + SCREEN_X, my + cursH + SCREEN_Y - 1, pCursCels, pcurs, cursW, 0, 8, 1);
			}
#ifdef HELLFIRE
		} else {
			CelBlitOutlineSafe(col, mx + SCREEN_X, my + cursH + SCREEN_Y - 1, pCursCels2, pcurs - 179, cursW, 0, 8);
			if (col != PAL16_RED + 5) {
				CelClippedDrawSafe(mx + SCREEN_X, my + cursH + SCREEN_Y - 1, pCursCels2, pcurs - 179, cursW, 0, 8);
			} else {
				CelDrawLightRedSafe(mx + SCREEN_X, my + cursH + SCREEN_Y - 1, pCursCels2, pcurs - 179, cursW, 0, 8, 1);
			}
		}
#endif
	} else {
		CelClippedDrawSafe(mx + SCREEN_X, my + cursH + SCREEN_Y - 1, pCursCels, pcurs, cursW, 0, 8);
	}
}

#if VERSION == 100
PAD_NAMES(scrollrt_DrawMissile, 0, 0, 0, 1)
#elif VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(scrollrt_DrawMissile, 0, 0, 4, 9)
#endif
/**
 * @brief Render a missile sprites for a given tile
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param sx Back buffer coordinate
 * @param sy Back buffer coordinate
 * @param CelSkip Skip part of sprite, see Cl2Draw
 * @param CelCap  Skip part of sprite, see Cl2Draw
 * @param pre Is the sprite in the background
 */
void DrawMissile(int x, int y, int sx, int sy, int CelSkip, int CelCap, BOOL pre)
{
	MissileStruct *m;
	int i, mx, my;

	if (dMissile[x][y] == -1) {
		for (i = 0; i < nummissiles; i++) {
			assert(missileactive[i] < MAXMISSILES);
#if VERSION > 100
			if (missileactive[i] >= MAXMISSILES)
				break;
#endif
#ifdef HELLFIRE
			if (missileactive[i] < 0)
				break;
#endif
			m = &missile[missileactive[i]];
			if (m->_mix == x && m->_miy == y && m->_miPreFlag == pre && m->_miDrawFlag) {
#if VERSION == 100
				if (!m->_miAnimData)
					app_fatal("Draw Missile type %d: NULL Cel Buffer", m->_mitype);
				if (m->_miAnimFrame < 1 || *(DWORD *)m->_miAnimData > 50 || m->_miAnimFrame > *(int *)m->_miAnimData)
					app_fatal("Draw Missile: frame %d of %d, missile type==%d", m->_miAnimFrame, *(DWORD *)m->_miAnimData, m->_mitype);
#else
				if (!m->_miAnimData) {
					return;
				}
				if (m->_miAnimFrame < 1 || *(DWORD *)m->_miAnimData > 50 || m->_miAnimFrame > *(int *)m->_miAnimData) {
					return;
				}
#endif
				mx = sx + m->_mixoff - m->_miAnimWidth2;
				my = sy + m->_miyoff;
				if (m->_miUniqTrans)
					Cl2DrawLightTbl(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap, m->_miUniqTrans + 3);
				else if (m->_miLightFlag)
					Cl2DrawLight(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap);
				else
					Cl2Draw(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap);
			}
		}
	} else {
		m = &missile[dMissile[x][y] - 1];
#if VERSION < 107
		if (m->_miPreFlag == pre) {
#else
		if (m->_miPreFlag == pre && m->_miDrawFlag) {
#endif
#if VERSION == 100
			if (!m->_miAnimData)
				app_fatal("Draw Missile 2 type %d: NULL Cel Buffer", m->_mitype);
			if (m->_miAnimFrame < 1 || *(DWORD *)m->_miAnimData > 50 || m->_miAnimFrame > *(int *)m->_miAnimData)
				app_fatal("Draw Missile 2: frame %d of %d, missile type==%d", m->_miAnimFrame, *(DWORD *)m->_miAnimData, m->_mitype);
#else
			if (!m->_miAnimData) {
				return;
			}
			if (m->_miAnimFrame < 1 || *(DWORD *)m->_miAnimData > 50 || m->_miAnimFrame > *(int *)m->_miAnimData) {
				return;
			}
#endif
			mx = sx + m->_mixoff - m->_miAnimWidth2;
			my = sy + m->_miyoff;
			if (m->_miUniqTrans)
				Cl2DrawLightTbl(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap, m->_miUniqTrans + 3);
			else if (m->_miLightFlag)
				Cl2DrawLight(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap);
			else
				Cl2Draw(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap);
		}
	}
}

/**
 * @brief Render a missile sprite, check for overdraw on lower screen
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param sx Back buffer coordinate
 * @param sy Back buffer coordinate
 * @param CelSkip Skip part of sprite, see Cl2Draw
 * @param CelCap  Skip part of sprite, see Cl2Draw
 * @param pre Is the sprite in the background
 */
void DrawClippedMissile(int x, int y, int sx, int sy, int CelSkip, int CelCap, BOOL pre)
{
	int mx, my, i;
	MissileStruct *m;

	if (dMissile[x][y] == -1) {
		for (i = 0; i < nummissiles; i++) {
			assert(missileactive[i] < MAXMISSILES);
#if VERSION > 100
			if (missileactive[i] >= MAXMISSILES)
				break;
#endif
#ifdef HELLFIRE
			if (missileactive[i] < 0)
				break;
#endif
			m = &missile[missileactive[i]];
			if (m->_mix == x && m->_miy == y && m->_miPreFlag == pre && m->_miDrawFlag) {
#if VERSION == 100
				if (!m->_miAnimData)
					app_fatal("Draw Missile type %d Clipped: NULL Cel Buffer", m->_mitype);
				if (m->_miAnimFrame < 1 || *(DWORD *)m->_miAnimData > 50 || m->_miAnimFrame > *(int *)m->_miAnimData)
					app_fatal("Draw Clipped Missile: frame %d of %d, missile type==%d", m->_miAnimFrame, *(DWORD *)m->_miAnimData, m->_mitype);
#else
				if (!m->_miAnimData) {
					return;
				}
				if (m->_miAnimFrame < 1 || *(DWORD *)m->_miAnimData > 50 || m->_miAnimFrame > *(int *)m->_miAnimData) {
					return;
				}
#endif
				mx = sx + m->_mixoff - m->_miAnimWidth2;
				my = sy + m->_miyoff;
				if (m->_miUniqTrans)
					Cl2DrawLightTblSafe(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap, m->_miUniqTrans + 3);
				else if (m->_miLightFlag)
					Cl2DrawLightSafe(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap);
				else
					Cl2DrawSafe(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap);
			}
		}
	} else {
		m = &missile[dMissile[x][y] - 1];
#if VERSION < 107
		if (m->_miPreFlag == pre) {
#else
		if (m->_miPreFlag == pre && m->_miDrawFlag) {
#endif
#if VERSION == 100
			if (!m->_miAnimData)
				app_fatal("Draw Missile 2 type %d Clipped: NULL Cel Buffer", m->_mitype);
			if (m->_miAnimFrame < 1 || *(DWORD *)m->_miAnimData > 50 || m->_miAnimFrame > *(int *)m->_miAnimData)
				app_fatal("Draw Clipped Missile 2: frame %d of %d, missile type==%d", m->_miAnimFrame, *(DWORD *)m->_miAnimData, m->_mitype);
#else
			if (!m->_miAnimData) {
				return;
			}
			if (m->_miAnimFrame < 1 || *(DWORD *)m->_miAnimData > 50 || m->_miAnimFrame > *(int *)m->_miAnimData) {
				return;
			}
#endif
			mx = sx + m->_mixoff - m->_miAnimWidth2;
			my = sy + m->_miyoff;
			if (m->_miUniqTrans)
				Cl2DrawLightTblSafe(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap, m->_miUniqTrans + 3);
			else if (m->_miLightFlag)
				Cl2DrawLightSafe(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap);
			else
				Cl2DrawSafe(mx, my, m->_miAnimData, m->_miAnimFrame, m->_miAnimWidth, CelSkip, CelCap);
		}
	}
}

#if VERSION == 100
PAD_NAMES(scrollrt_DrawMonster, 0, 0, 4, 6)
#endif
/**
 * @brief Render a monster sprite
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param mx Back buffer coordinate
 * @param my Back buffer coordinate
 * @param CelSkip Skip part of sprite, see Cl2Draw
 * @param CelCap  Skip part of sprite, see Cl2Draw
 */
static void DrawMonster(int x, int y, int mx, int my, int m, int CelSkip, int CelCap)
{
	char trans;

#if VERSION == 100
	if ((DWORD)m >= MAXMONSTERS)
		app_fatal("Draw Monster: tried to draw illegal monster %d", m);
	if (!monster[m]._mAnimData)
		app_fatal("Draw Monster \"%s\": NULL Cel Buffer", monster[m].mName);
	if (monster[m]._mAnimFrame < 1 || *(DWORD *)monster[m]._mAnimData > 50 || monster[m]._mAnimFrame > *(int *)monster[m]._mAnimData) {
		const char *szMode;
		if ((DWORD)monster[m]._mmode <= 17)
			szMode = szMonModeAssert[monster[m]._mmode];
		else
			szMode = sgszUnknownAction;
		app_fatal(
		    "Draw Monster \"%s\" %s: facing %d, frame %d of %d",
		    monster[m].mName,
		    szMode,
		    monster[m]._mdir,
		    monster[m]._mAnimFrame,
		    *(DWORD *)monster[m]._mAnimData);
	}
#else
	if ((DWORD)m >= MAXMONSTERS) {
		return;
	}

	if (!monster[m]._mAnimData) {
		return;
	}

	if (monster[m]._mAnimFrame < 1 || *(DWORD *)monster[m]._mAnimData > 50 || monster[m]._mAnimFrame > *(int *)monster[m]._mAnimData) {
		return;
	}
#endif

	if (!(dFlags[x][y] & BFLAG_LIT)) {
		Cl2DrawLightTbl(mx, my, monster[m]._mAnimData, monster[m]._mAnimFrame, monster[m].MType->width, CelSkip, CelCap, 1);
	} else {
		trans = 0;
		if (monster[m]._uniqtype)
			trans = monster[m]._uniqtrans + 4;
		if (monster[m]._mmode == MM_STONE)
			trans = 2;
		if (plr[myplr]._pInfraFlag && nLVal > 8)
			trans = 1;
		if (trans)
			Cl2DrawLightTbl(mx, my, monster[m]._mAnimData, monster[m]._mAnimFrame, monster[m].MType->width, CelSkip, CelCap, trans);
		else
			Cl2DrawLight(mx, my, monster[m]._mAnimData, monster[m]._mAnimFrame, monster[m].MType->width, CelSkip, CelCap);
	}
}

/**
 * @brief Render a monster sprite, check for overdraw on lower screen
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param mx Back buffer coordinate
 * @param my Back buffer coordinate
 * @param CelSkip Skip part of sprite, see Cl2Draw
 * @param CelCap  Skip part of sprite, see Cl2Draw
 */
static void DrawClippedMonster(int x, int y, int mx, int my, int m, int CelSkip, int CelCap)
{
	char trans;

#if VERSION == 100
	if ((DWORD)m >= MAXMONSTERS)
		app_fatal("Draw Monster Clipped: tried to draw illegal monster %d", m);
	if (!monster[m]._mAnimData)
		app_fatal("Draw Monster \"%s\" Clipped: NULL Cel Buffer", monster[m].mName);
	if (monster[m]._mAnimFrame < 1 || *(DWORD *)monster[m]._mAnimData > 50 || monster[m]._mAnimFrame > *(int *)monster[m]._mAnimData) {
		const char *szMode;
		if ((DWORD)monster[m]._mmode <= 17)
			szMode = szMonModeAssert[monster[m]._mmode];
		else
			szMode = sgszUnknownAction;
		app_fatal(
		    "Draw Monster \"%s\" %s Clipped: facing %d, frame %d of %d",
		    monster[m].mName,
		    szMode,
		    monster[m]._mdir,
		    monster[m]._mAnimFrame,
		    *(DWORD *)monster[m]._mAnimData);
	}
#else
	if ((DWORD)m >= MAXMONSTERS) {
		return;
	}

	if (!monster[m]._mAnimData) {
		return;
	}

	if (monster[m]._mAnimFrame < 1 || *(DWORD *)monster[m]._mAnimData > 50 || monster[m]._mAnimFrame > *(int *)monster[m]._mAnimData) {
		return;
	}
#endif

	if (!(dFlags[x][y] & BFLAG_LIT)) {
		Cl2DrawLightTblSafe(mx, my, monster[m]._mAnimData, monster[m]._mAnimFrame, monster[m].MType->width, CelSkip, CelCap, 1);
	} else {
		trans = 0;
		if (monster[m]._uniqtype)
			trans = monster[m]._uniqtrans + 4;
		if (monster[m]._mmode == MM_STONE)
			trans = 2;
		if (plr[myplr]._pInfraFlag && nLVal > 8)
			trans = 1;
		if (trans)
			Cl2DrawLightTblSafe(mx, my, monster[m]._mAnimData, monster[m]._mAnimFrame, monster[m].MType->width, CelSkip, CelCap, trans);
		else
			Cl2DrawLightSafe(mx, my, monster[m]._mAnimData, monster[m]._mAnimFrame, monster[m].MType->width, CelSkip, CelCap);
	}
}

/**
 * @brief Render a player sprite
 * @param pnum Player id
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param px Back buffer coordinate
 * @param py Back buffer coordinate
 * @param pCelBuff sprite buffer
 * @param nCel frame
 * @param nWidth width
 * @param CelSkip Skip part of sprite, see Cl2Draw
 * @param CelCap  Skip part of sprite, see Cl2Draw
 */
static void DrawPlayer(int pnum, int x, int y, int px, int py, BYTE *pCelBuff, int nCel, int nWidth, int CelSkip, int CelCap)
{
	int l;

	if (dFlags[x][y] & BFLAG_LIT || plr[myplr]._pInfraFlag || !setlevel && currlevel == 0) {
#if VERSION == 100
		if (!pCelBuff)
			app_fatal("Drawing player %d \"%s\": NULL Cel Buffer", pnum, plr[pnum]._pName);
		if (nCel < 1 || *(DWORD *)pCelBuff > 50 || nCel > *(int *)pCelBuff) {
			const char *szMode;
			if ((DWORD)plr[pnum]._pmode <= PM_QUIT)
				szMode = szPlrModeAssert[plr[pnum]._pmode];
			else
				szMode = sgszUnknownAction;
			app_fatal(
			    "Drawing player %d \"%s\" %s: facing %d, frame %d of %d",
			    pnum,
			    plr[pnum]._pName,
			    szMode,
			    plr[pnum]._pdir,
			    nCel,
			    *(DWORD *)pCelBuff);
		}
#else
		if (!pCelBuff) {
			return;
		}
		if (nCel < 1 || *(DWORD *)pCelBuff > 50 || nCel > *(int *)pCelBuff) {
			return;
		}
#endif
		if (pnum == pcursplr)
			Cl2DrawOutline(165, px, py, pCelBuff, nCel, nWidth, CelSkip, CelCap);
		if (pnum == myplr) {
			Cl2Draw(px, py, pCelBuff, nCel, nWidth, CelSkip, CelCap);
#if VERSION >= 107
			if (plr[pnum].pManaShield)
				Cl2Draw(
				    px + plr[pnum]._pAnimWidth2 - misfiledata[MFILE_MANASHLD].mAnimWidth2[0],
				    py,
				    misfiledata[MFILE_MANASHLD].mAnimData[0],
				    1,
				    misfiledata[MFILE_MANASHLD].mAnimWidth[0],
				    CelSkip,
				    CelCap);
#endif
		} else if (!(dFlags[x][y] & BFLAG_LIT) || plr[myplr]._pInfraFlag && nLVal > 8) {
			Cl2DrawLightTbl(px, py, pCelBuff, nCel, nWidth, CelSkip, CelCap, 1);
#if VERSION >= 107
			if (plr[pnum].pManaShield)
				Cl2DrawLightTbl(
				    px + plr[pnum]._pAnimWidth2 - misfiledata[MFILE_MANASHLD].mAnimWidth2[0],
				    py,
				    misfiledata[MFILE_MANASHLD].mAnimData[0],
				    1,
				    misfiledata[MFILE_MANASHLD].mAnimWidth[0],
				    CelSkip,
				    CelCap,
				    1);
#endif
		} else {
			l = nLVal;
			nLVal = nLVal < 5 ? 0 : nLVal - 5;
			Cl2DrawLight(px, py, pCelBuff, nCel, nWidth, CelSkip, CelCap);
#if VERSION >= 107
			if (plr[pnum].pManaShield)
				Cl2DrawLight(
				    px + plr[pnum]._pAnimWidth2 - misfiledata[MFILE_MANASHLD].mAnimWidth2[0],
				    py,
				    misfiledata[MFILE_MANASHLD].mAnimData[0],
				    1,
				    misfiledata[MFILE_MANASHLD].mAnimWidth[0],
				    CelSkip,
				    CelCap);
#endif
			nLVal = l;
		}
	}
}

#if VERSION == 100
PAD_NAMES(scrollrt_DrawClippedPlayer, 0, 0, 0, 4)
#endif
/**
 * @brief Render a monster sprite, check for overdraw on lower screen
 * @param pnum Player id
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param px Back buffer coordinate
 * @param py Back buffer coordinate
 * @param pCelBuff sprite buffer
 * @param nCel frame
 * @param nWidth width
 * @param CelSkip Skip part of sprite, see Cl2Draw
 * @param CelCap  Skip part of sprite, see Cl2Draw
 */
static void DrawClippedPlayer(int pnum, int x, int y, int px, int py, BYTE *pCelBuff, int nCel, int nWidth, int CelSkip, int CelCap)
{
	int l;

	if (dFlags[x][y] & BFLAG_LIT || plr[myplr]._pInfraFlag) {
#if VERSION == 100
		if (!pCelBuff)
			app_fatal("Drawing player %d \"%s\" clipped: NULL Cel Buffer", pnum, plr[pnum]._pName);
		if (nCel < 1 || *(DWORD *)pCelBuff > 50 || nCel > *(int *)pCelBuff) {
			const char *szMode;
			if ((DWORD)plr[pnum]._pmode <= PM_QUIT)
				szMode = szPlrModeAssert[plr[pnum]._pmode];
			else
				szMode = sgszUnknownAction;
			app_fatal(
			    "Drawing player %d \"%s\" %s clipped: facing %d, frame %d of %d",
			    pnum,
			    plr[pnum]._pName,
			    szMode,
			    plr[pnum]._pdir,
			    nCel,
			    *(DWORD *)pCelBuff);
		}
#else
		if (!pCelBuff) {
			return;
		}
		if (nCel < 1 || *(DWORD *)pCelBuff > 50 || nCel > *(int *)pCelBuff) {
			return;
		}
#endif
		if (pnum == pcursplr)
			Cl2DrawOutlineSafe(165, px, py, pCelBuff, nCel, nWidth, CelSkip, CelCap);
		if (pnum == myplr) {
			Cl2DrawSafe(px, py, pCelBuff, nCel, nWidth, CelSkip, CelCap);
#if VERSION >= 107
			if (plr[pnum].pManaShield)
				Cl2DrawSafe(
				    px + plr[pnum]._pAnimWidth2 - misfiledata[MFILE_MANASHLD].mAnimWidth2[0],
				    py,
				    misfiledata[MFILE_MANASHLD].mAnimData[0],
				    1,
				    misfiledata[MFILE_MANASHLD].mAnimWidth[0],
				    CelSkip,
				    CelCap);
#endif
		} else if (!(dFlags[x][y] & BFLAG_LIT) || plr[myplr]._pInfraFlag && nLVal > 8) {
			Cl2DrawLightTblSafe(px, py, pCelBuff, nCel, nWidth, CelSkip, CelCap, 1);
#if VERSION >= 107
			if (plr[pnum].pManaShield)
				Cl2DrawLightTblSafe(
				    px + plr[pnum]._pAnimWidth2 - misfiledata[MFILE_MANASHLD].mAnimWidth2[0],
				    py,
				    misfiledata[MFILE_MANASHLD].mAnimData[0],
				    1,
				    misfiledata[MFILE_MANASHLD].mAnimWidth[0],
				    CelSkip,
				    CelCap,
				    1);
#endif
		} else {
			l = nLVal;
			nLVal = nLVal < 5 ? 0 : nLVal - 5;
			Cl2DrawLightSafe(px, py, pCelBuff, nCel, nWidth, CelSkip, CelCap);
#if VERSION >= 107
			if (plr[pnum].pManaShield)
				Cl2DrawLightSafe(
				    px + plr[pnum]._pAnimWidth2 - misfiledata[MFILE_MANASHLD].mAnimWidth2[0],
				    py,
				    misfiledata[MFILE_MANASHLD].mAnimData[0],
				    1,
				    misfiledata[MFILE_MANASHLD].mAnimWidth[0],
				    CelSkip,
				    CelCap);
#endif
			nLVal = l;
		}
	}
}

/**
 * @brief Render a player sprite
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param sx Back buffer coordinate
 * @param sy Back buffer coordinate
 * @param CelSkip Skip part of sprite, see Cl2Draw
 * @param CelCap  Skip part of sprite, see Cl2Draw
 * @param clipped check for overdraw on lower screen
 */
void DrawDeadPlayer(int x, int y, int sx, int sy, int CelSkip, int CelCap, BOOL clipped)
{
	int i;
	PlayerStruct *p;

	DrawPlrProc = clipped ? DrawClippedPlayer : DrawPlayer;

	dFlags[x][y] &= ~BFLAG_DEAD_PLAYER;

	for (i = 0; i < MAX_PLRS; i++) {
		p = &plr[i];
		if (p->plractive && p->_pHitPoints == 0 && p->plrlevel == (BYTE)currlevel && p->_px == x && p->_py == y) {
#if VERSION == 100
			if (!p->_pAnimData)
				app_fatal("Drawing dead player %d \"%s\": NULL Cel Buffer", i, p->_pName);
			if (p->_pAnimFrame < 1 || *(DWORD *)p->_pAnimData > 50 || p->_pAnimFrame > *(int *)p->_pAnimData)
				app_fatal("Drawing dead player %d \"%s\": facing %d, frame %d of %d", i, p->_pName, p->_pdir, p->_pAnimFrame, *(DWORD *)p->_pAnimData);
#else
			if (!p->_pAnimData) {
				break;
			}
			if (p->_pAnimFrame < 1 || *(DWORD *)p->_pAnimData > 50 || p->_pAnimFrame > *(int *)p->_pAnimData) {
				break;
			}
#endif
			dFlags[x][y] |= BFLAG_DEAD_PLAYER;
			DrawPlrProc(i, x, y, sx + p->_pxoff - p->_pAnimWidth2, sy + p->_pyoff, p->_pAnimData, p->_pAnimFrame, p->_pAnimWidth, CelSkip, CelCap);
		}
	}
}

#if VERSION == 100
PAD_NAMES(scrollrt_DrawObject, 0, 0, 1, 3)
#elif VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(scrollrt_DrawObject, 0, 0, 4, 3)
#endif
/**
 * @brief Render an object sprite
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param ox Back buffer coordinate
 * @param oy Back buffer coordinate
 * @param pre Is the sprite in the background
 * @param CelSkip Skip part of sprite, see Cl2Draw
 * @param CelCap  Skip part of sprite, see Cl2Draw
 */
static void DrawObject(int x, int y, int ox, int oy, BOOL pre, int CelSkip, int CelCap)
{
	int sx, sy;
	int xx;
	char bv;
	int yy;

	if (dObject[x][y] > 0) {
		bv = dObject[x][y] - 1;
		if (object[bv]._oPreFlag != pre)
			return;
		sx = ox - object[bv]._oAnimWidth2;
		sy = oy;
	} else {
		bv = -(dObject[x][y] + 1);
		if (object[bv]._oPreFlag != pre)
			return;
		xx = object[bv]._ox - x;
		yy = object[bv]._oy - y;
		sx = (xx << 5) + ox - object[bv]._oAnimWidth2 - (yy << 5);
		sy = oy + (yy << 4) + (xx << 4);
		CelSkip = 0;
		CelCap = 8;
	}

	assert((unsigned char)bv < MAXOBJECTS);
#if VERSION == 100
	if (!object[bv]._oAnimData)
		app_fatal("Draw Object type %d: NULL Cel Buffer", object[bv]._otype);
	if (object[bv]._oAnimFrame < 1 || *(DWORD *)object[bv]._oAnimData > 50 || object[bv]._oAnimFrame > *(int *)object[bv]._oAnimData)
		app_fatal("Draw Object: frame %d of %d, object type==%d", object[bv]._oAnimFrame, *(DWORD *)object[bv]._oAnimData, object[bv]._otype);
#else
#ifdef HELLFIRE
	if (bv >= MAXOBJECTS)
		return;
	if (bv < 0)
		return;
#else
	if ((BYTE)bv >= MAXOBJECTS)
		return;
#endif

	if (!object[bv]._oAnimData) {
		return;
	}

	if (object[bv]._oAnimFrame < 1 || *(DWORD *)object[bv]._oAnimData > 50 || object[bv]._oAnimFrame > *(int *)object[bv]._oAnimData) {
		return;
	}
#endif

	if (bv == pcursobj)
		CelBlitOutline(194, sx, sy, object[bv]._oAnimData, object[bv]._oAnimFrame, object[bv]._oAnimWidth, CelSkip, CelCap);
	if (object[bv]._oLight) {
		CelClippedDrawLight(sx, sy, object[bv]._oAnimData, object[bv]._oAnimFrame, object[bv]._oAnimWidth, CelSkip, CelCap);
	} else {
		assert(object[bv]._oAnimData);
#if VERSION != 100
		if (object[bv]._oAnimData) // BUGFIX: _oAnimData was already checked, this is redundant
#endif
			CelClippedDraw(sx, sy, object[bv]._oAnimData, object[bv]._oAnimFrame, object[bv]._oAnimWidth, CelSkip, CelCap);
	}
}

/**
 * @brief Render an object sprite, check for overdraw on lower screen
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param ox Back buffer coordinate
 * @param oy Back buffer coordinate
 * @param pre Is the sprite in the background
 * @param CelSkip Skip part of sprite, see Cl2Draw
 * @param CelCap  Skip part of sprite, see Cl2Draw
 */
static void DrawClippedObject(int x, int y, int ox, int oy, BOOL pre, int CelSkip, int CelCap)
{
	int sx, sy, xx, yy;
	char bv;

	if (dObject[x][y] > 0) {
		bv = dObject[x][y] - 1;
		if (object[bv]._oPreFlag != pre)
			return;
		sx = ox - object[bv]._oAnimWidth2;
		sy = oy;
	} else {
		bv = -(dObject[x][y] + 1);
		if (object[bv]._oPreFlag != pre)
			return;
		xx = object[bv]._ox - x;
		yy = object[bv]._oy - y;
		sx = (xx << 5) + ox - object[bv]._oAnimWidth2 - (yy << 5);
		sy = oy + (yy << 4) + (xx << 4);
		CelSkip = 0;
		CelCap = 8;
	}

	assert((unsigned char)bv < MAXOBJECTS);
#if VERSION == 100
	if (!object[bv]._oAnimData)
		app_fatal("Draw Object type %d Clipped: NULL Cel Buffer", object[bv]._otype);
	if (object[bv]._oAnimFrame < 1 || *(DWORD *)object[bv]._oAnimData > 50 || object[bv]._oAnimFrame > *(int *)object[bv]._oAnimData)
		app_fatal("Draw Clipped Object: frame %d of %d, object type==%d", object[bv]._oAnimFrame, *(DWORD *)object[bv]._oAnimData, object[bv]._otype);
#else
#ifdef HELLFIRE
	if (bv >= MAXOBJECTS)
#else
	if ((BYTE)bv >= MAXOBJECTS)
#endif
		return;

	if (!object[bv]._oAnimData) {
		return;
	}

	if (object[bv]._oAnimFrame < 1 || *(DWORD *)object[bv]._oAnimData > 50 || object[bv]._oAnimFrame > *(int *)object[bv]._oAnimData) {
		return;
	}
#endif

	if (bv == pcursobj)
		CelBlitOutlineSafe(194, sx, sy, object[bv]._oAnimData, object[bv]._oAnimFrame, object[bv]._oAnimWidth, CelSkip, CelCap);
	if (object[bv]._oLight)
		CelDrawLightSafe(sx, sy, object[bv]._oAnimData, object[bv]._oAnimFrame, object[bv]._oAnimWidth, CelSkip, CelCap);
	else
		CelClippedDrawSafe(sx, sy, object[bv]._oAnimData, object[bv]._oAnimFrame, object[bv]._oAnimWidth, CelSkip, CelCap);
}

static void scrollrt_draw_clipped_dungeon(BYTE *pBuff, int sx, int sy, int dx, int dy, BOOL eflag);

/**
 * This variant checks for of screen element on the lower screen
 * This function it self causes rendering issues since it will render on top of objects on the other side of walls
 * @brief Re render tile to workaround sorting issues with players walking east/west
 * @param pBuff Pointer to output buffer at location sx,sy
 * @param y dPiece coordinate
 * @param x dPiece coordinate
 * @param sx Back buffer coordinate
 * @param sy Back buffer coordinate
 */
static void scrollrt_draw_clipped_e_flag(BYTE *pBuff, int x, int y, int sx, int sy)
{
	int i;
	BYTE *dst;
	int lti_old, cta_old, lpi_old;
	MICROS *pMap;

	lti_old = nLVal;
	cta_old = nTrans;
	lpi_old = gnPieceNum;

	gnPieceNum = dPiece[x][y];
	nLVal = dLight[x][y];
	nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
	pMap = &dPiece_iso[IsometricCoord(x, y)];

	dst = pBuff;
	gbPartialTrans = 1;
	gdwPNum = pMap->mt[0];
	if (gdwPNum != 0) {
		drawLowerScreen(dst);
	}
	gbPartialTrans = 2;
	gdwPNum = pMap->mt[1];
	if (gdwPNum != 0) {
		drawLowerScreen(dst + TILE_WIDTH / 2);
	}

	dst = pBuff;
	gbPartialTrans = 0;
	for (i = 2; i < MicroTileLen; i += 2) {
		dst -= BUFFER_WIDTH * TILE_HEIGHT;
		gdwPNum = pMap->mt[i];
		if (gdwPNum != 0) {
			drawLowerScreen(dst);
		}
		gdwPNum = pMap->mt[i + 1];
		if (gdwPNum != 0) {
			drawLowerScreen(dst + TILE_WIDTH / 2);
		}
	}

	scrollrt_draw_clipped_dungeon(pBuff, x, y, sx, sy, FALSE);

	nLVal = lti_old;
	nTrans = cta_old;
	gnPieceNum = lpi_old;
}

/**
 * @brief Render object sprites
 * @param pBuff where to render to with sx,sy already applied
 * @param sx dPiece coordinate
 * @param sy dPiece coordinate
 * @param dx Back buffer coordinate
 * @param dy Back buffer coordinate
 * @param eflag Should the sorting workaround be applied
 */
static void scrollrt_draw_clipped_dungeon(BYTE *pBuff, int sx, int sy, int dx, int dy, BOOL eflag)
{
	DeadStruct *pDeadGuy;
	char bFlag, bDead, bObj, bItem, bPlr, bArch, bMap, negPlr, dd;
	int nMon, negMon, px, py;

	assert((DWORD)sx < MAXDUNX);
	assert((DWORD)sy < MAXDUNY);
	bFlag = dFlags[sx][sy];
	bDead = dDead[sx][sy];
	bObj = dObject[sx][sy];
	bItem = dItem[sx][sy];
	bPlr = dPlayer[sx][sy];
	bArch = dSpecial[sx][sy];
	bMap = dTransVal[sx][sy];
	nMon = dMonster[sx][sy];

	assert((DWORD)(sy-1) < MAXDUNY);
	negPlr = dPlayer[sx][sy - 1];
	negMon = dMonster[sx][sy - 1];

	if (visiondebug && bFlag & BFLAG_LIT) {
		CelClippedBlitSafe(pBuff, pSquareCel, 1, 64, 0, 8);
	}
	if (MissilePreFlag && bFlag & BFLAG_MISSILE) {
		DrawClippedMissile(sx, sy, dx, dy, 0, 8, TRUE);
	}
	if (nLVal < lightmax) {
		if (bDead != 0) {
			do {
				pDeadGuy = &dead[(bDead & 0x1F) - 1];
				dd = (bDead >> 5) & 7;
				px = dx - pDeadGuy->_deadWidth2;
				assert(pDeadGuy->_deadData[dd] != NULL);
#if VERSION != 100
				if (pDeadGuy->_deadData[dd] == NULL)
					break;
#endif
				if (pDeadGuy->_deadFrame < 1 || *(DWORD *)pDeadGuy->_deadData[dd] > 50 || pDeadGuy->_deadFrame > *(int *)pDeadGuy->_deadData[dd]) {
#if VERSION == 100
					app_fatal("Clipped dead sub: frame %d of %d, deadnum==%d", pDeadGuy->_deadFrame, *(DWORD *)pDeadGuy->_deadData[dd], (bDead & 0x1F) - 1);
#else
					break;
#endif
				}
				if (pDeadGuy->_deadtrans != 0) {
					Cl2DrawLightTblSafe(px, dy, pDeadGuy->_deadData[dd], pDeadGuy->_deadFrame, pDeadGuy->_deadWidth, 0, 8, pDeadGuy->_deadtrans);
				} else {
					Cl2DrawLightSafe(px, dy, pDeadGuy->_deadData[dd], pDeadGuy->_deadFrame, pDeadGuy->_deadWidth, 0, 8);
				}
			} while (0);
		}
		if (bObj != 0) {
			DrawClippedObject(sx, sy, dx, dy, TRUE, 0, 8);
		}
	}
	if (bItem != 0) {
		do {
			ItemStruct *pItem;

			pItem = &item[bItem - 1];
			if (!pItem->_iPostDraw) {
				assert((unsigned char)bItem <= MAXITEMS);
#if VERSION != 100
#ifdef HELLFIRE
				if (bItem > MAXITEMS || bItem < 0)
#else
				if ((BYTE)bItem > MAXITEMS)
#endif
					break;
#endif
				if (pItem->_iAnimData == NULL) {
#if VERSION == 100
					app_fatal("Draw Item \"%s\" Clipped 1: NULL Cel Buffer", pItem->_iIName);
#else
					break;
#endif
				}
				if (pItem->_iAnimFrame < 1 || *(DWORD *)pItem->_iAnimData > 50 || pItem->_iAnimFrame > *(int *)pItem->_iAnimData) {
#if VERSION == 100
					app_fatal("Draw Clipped \"%s\" Item: frame %d of %d, item type==%d", pItem->_iIName, pItem->_iAnimFrame, *(DWORD *)pItem->_iAnimData, pItem->_itype);
#else
					break;
#endif
				}
				px = dx - pItem->_iAnimWidth2;
				if (bItem - 1 == pcursitem
#ifdef HELLFIRE
				    || AutoMapShowItems == TRUE
#endif
				) {
					CelBlitOutlineSafe(181, px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, 0, 8);
				}
				CelDrawLightSafe(px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, 0, 8);
			}
		} while (0);
	}
	if (bFlag & BFLAG_PLAYERLR) {
		do {
			int p;
			PlayerStruct *pPlayer;

			p = -(negPlr + 1);
			if ((DWORD)p >= MAX_PLRS) {
#if VERSION == 100
				app_fatal("draw player clipped: tried to draw illegal player %d", p);
#else
				break;
#endif
			}
			pPlayer = &plr[p];
			px = dx + pPlayer->_pxoff - pPlayer->_pAnimWidth2;
			py = dy + pPlayer->_pyoff;
			DrawClippedPlayer(p, sx, sy - 1, px, py, pPlayer->_pAnimData, pPlayer->_pAnimFrame, pPlayer->_pAnimWidth, 0, 8);
			if (eflag && pPlayer->_peflag != 0) {
				if (pPlayer->_peflag == 2) {
					scrollrt_draw_clipped_e_flag(pBuff - (BUFFER_WIDTH * TILE_HEIGHT / 2 + TILE_WIDTH + TILE_WIDTH / 2), sx - 2, sy + 1, dx - (TILE_WIDTH + TILE_WIDTH / 2), dy - TILE_HEIGHT / 2);
				}
				scrollrt_draw_clipped_e_flag(pBuff - TILE_WIDTH, sx - 1, sy + 1, dx - TILE_WIDTH, dy);
			}
		} while (0);
	}
	if (bFlag & BFLAG_MONSTLR && (bFlag & BFLAG_LIT || plr[myplr]._pInfraFlag) && negMon < 0) {
		do {
			MonsterStruct *pMonster;

			gnMI = -(negMon + 1);
			if ((DWORD)gnMI >= MAXMONSTERS) {
#if VERSION == 100
				app_fatal("Draw Monster Clipped: tried to draw illegal monster %d", gnMI);
#else
				break;
#endif
			}
			pMonster = &monster[gnMI];
			if (!(pMonster->_mFlags & MFLAG_HIDDEN)) {
				if (pMonster->MType == NULL) {
#if VERSION == 100
					app_fatal("Draw Monster \"%s\" Clipped: uninitialized monster", pMonster->mName);
#else
					break;
#endif
				}
				px = dx + pMonster->_mxoff - pMonster->MType->width2;
				py = dy + pMonster->_myoff;
				if (gnMI == pcursmonst) {
					Cl2DrawOutlineSafe(233, px, py, pMonster->_mAnimData, pMonster->_mAnimFrame, pMonster->MType->width, 0, 8);
				}
				DrawClippedMonster(sx, sy, px, py, gnMI, 0, 8);
				if (eflag && pMonster->_meflag) {
					scrollrt_draw_clipped_e_flag(pBuff - TILE_WIDTH, sx - 1, sy + 1, dx - TILE_WIDTH, dy);
				}
			}
		} while (0);
	}
	if (bFlag & BFLAG_DEAD_PLAYER) {
		DrawDeadPlayer(sx, sy, dx, dy, 0, 8, TRUE);
	}
	if (bPlr > 0) {
		do {
			int p;
			PlayerStruct *pPlayer;

			p = bPlr - 1;
			if ((DWORD)p >= MAX_PLRS) {
#if VERSION == 100
				app_fatal("draw player clipped: tried to draw illegal player %d", p);
#else
				break;
#endif
			}
			pPlayer = &plr[p];
			px = dx + pPlayer->_pxoff - pPlayer->_pAnimWidth2;
			py = dy + pPlayer->_pyoff;
			DrawClippedPlayer(bPlr - 1, sx, sy, px, py, pPlayer->_pAnimData, pPlayer->_pAnimFrame, pPlayer->_pAnimWidth, 0, 8);
			if (eflag && pPlayer->_peflag != 0) {
				if (pPlayer->_peflag == 2) {
					scrollrt_draw_clipped_e_flag(pBuff - (BUFFER_WIDTH * TILE_HEIGHT / 2 + TILE_WIDTH + TILE_WIDTH / 2), sx - 2, sy + 1, dx - (TILE_WIDTH + TILE_WIDTH / 2), dy - TILE_HEIGHT / 2);
				}
				scrollrt_draw_clipped_e_flag(pBuff - TILE_WIDTH, sx - 1, sy + 1, dx - TILE_WIDTH, dy);
			}
		} while (0);
	}
	if (nMon > 0 && (bFlag & BFLAG_LIT || plr[myplr]._pInfraFlag)) {
		do {
			MonsterStruct *pMonster;

			gnMI = nMon - 1;
			if ((DWORD)gnMI >= MAXMONSTERS) {
#if VERSION == 100
				app_fatal("Draw Monster Clipped: tried to draw illegal monster %d", gnMI);
#else
				break;
#endif
			}
			pMonster = &monster[gnMI];
			if (!(pMonster->_mFlags & MFLAG_HIDDEN)) {
				if (pMonster->MType == NULL) {
#if VERSION == 100
					app_fatal("Draw Monster \"%s\" Clipped: uninitialized monster", pMonster->mName);
#else
					break;
#endif
				}
				px = dx + pMonster->_mxoff - pMonster->MType->width2;
				py = dy + pMonster->_myoff;
				if (gnMI == pcursmonst) {
					Cl2DrawOutlineSafe(233, px, py, pMonster->_mAnimData, pMonster->_mAnimFrame, pMonster->MType->width, 0, 8);
				}
				DrawClippedMonster(sx, sy, px, py, gnMI, 0, 8);
				if (eflag && pMonster->_meflag) {
					scrollrt_draw_clipped_e_flag(pBuff - TILE_WIDTH, sx - 1, sy + 1, dx - TILE_WIDTH, dy);
				}
			}
		} while (0);
	}
	if (bFlag & BFLAG_MISSILE) {
		DrawClippedMissile(sx, sy, dx, dy, 0, 8, FALSE);
	}
	if (bObj != 0 && nLVal < lightmax) {
		DrawClippedObject(sx, sy, dx, dy, FALSE, 0, 8);
	}
	if (bItem != 0) {
		do {
			ItemStruct *pItem;

			pItem = &item[bItem - 1];
			if (pItem->_iPostDraw) {
				assert((unsigned char)bItem <= MAXITEMS);
#if VERSION != 100
#ifdef HELLFIRE
				if (bItem > MAXITEMS || bItem < 0)
#else
				if ((BYTE)bItem > MAXITEMS)
#endif
					break;
#endif
				if (pItem->_iAnimData == NULL) {
#if VERSION == 100
					app_fatal("Draw Item \"%s\" Clipped 2: NULL Cel Buffer", pItem->_iIName);
#else
					break;
#endif
				}
				if (pItem->_iAnimFrame < 1 || *(DWORD *)pItem->_iAnimData > 50 || pItem->_iAnimFrame > *(int *)pItem->_iAnimData) {
#if VERSION == 100
					app_fatal("Draw Clipped \"%s\" Item 2: frame %d of %d, item type==%d", pItem->_iIName, pItem->_iAnimFrame, *(DWORD *)pItem->_iAnimData, pItem->_itype);
#else
					break;
#endif
				}
				px = dx - pItem->_iAnimWidth2;
				if (bItem - 1 == pcursitem
#ifdef HELLFIRE
				    || AutoMapShowItems == TRUE
#endif
				) {
					CelBlitOutlineSafe(181, px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, 0, 8);
				}
				CelDrawLightSafe(px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, 0, 8);
			}
		} while (0);
	}
	if (bArch != 0) {
		nTrans = TransList[bMap];
		CelClippedBlitLightTransSafe(pBuff, pSpecialCels, bArch, 64, 0, 8);
	}
}

#if VERSION == 100
PAD_NAMES(scrollrt_scrollrt_draw_lower, 0, 0, 5, 5)
#elif VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(scrollrt_scrollrt_draw_lower, 0, 0, 9, 3)
#endif
/**
 * @brief Render a row of tiles
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param sx Back buffer coordinate
 * @param sy Back buffer coordinate
 * @param chunks tile width of row
 * @param eflag is it an even (0) or odd (1) row
 */
static void scrollrt_draw_lower(int x, int y, int sx, int sy, int chunks, BOOL eflag)
{
	int i, j;
	BYTE *dst;
	MICROS *pMap;

	assert(gpBuffer);

	pMap = &dPiece_iso[IsometricCoord(x, y)];

	if (eflag) {
		if ((DWORD)y < MAXDUNY && (DWORD)x < MAXDUNX) {
			gnPieceNum = dPiece[x][y];
			nLVal = dLight[x][y];
			if (gnPieceNum != 0) {
				dst = &gpBuffer[sx + TILE_WIDTH / 2 + nBuffWTbl[sy]];
				nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
				gbPartialTrans = 2;
				gdwPNum = pMap->mt[1];
				if (gdwPNum != 0) {
					drawLowerScreen(dst);
				}
				gbPartialTrans = 0;
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				gdwPNum = pMap->mt[3];
				if (gdwPNum != 0) {
					drawLowerScreen(dst);
				}
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				gdwPNum = pMap->mt[5];
				if (gdwPNum != 0) {
					drawLowerScreen(dst);
				}
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				gdwPNum = pMap->mt[7];
				if (gdwPNum != 0) {
					drawLowerScreen(dst);
				}
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				gdwPNum = pMap->mt[9];
				if (gdwPNum != 0) {
					drawLowerScreen(dst);
				}
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				gdwPNum = pMap->mt[11];
				if (gdwPNum != 0 && leveltype == DTYPE_HELL) {
					drawLowerScreen(dst);
				}
				scrollrt_draw_clipped_dungeon(&gpBuffer[sx + nBuffWTbl[sy]], x, y, sx, sy, FALSE);
			} else {
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				world_draw_black_tile(dst);
			}
		}
		x++;
		y--;
		sx += TILE_WIDTH;
		pMap++;
		chunks--;
	}

	j = chunks;
	while (j-- != 0) {
		if (y < 0 || x >= MAXDUNX) {
			break;
		}
		if (y < MAXDUNY && x >= 0) {
			gnPieceNum = dPiece[x][y];
			nLVal = dLight[x][y];
			if (gnPieceNum == 0) {
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				world_draw_black_tile(dst);
			} else {
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
				gbPartialTrans = 1;
				gdwPNum = pMap->mt[0];
				if (gdwPNum != 0) {
					drawLowerScreen(dst);
				}
				gbPartialTrans = 2;
				gdwPNum = pMap->mt[1];
				if (gdwPNum != 0) {
					drawLowerScreen(dst + TILE_WIDTH / 2);
				}
				gbPartialTrans = 0;
				for (i = 2; i < MicroTileLen; i += 2) {
					dst -= BUFFER_WIDTH * TILE_HEIGHT;
					gdwPNum = pMap->mt[i];
					if (gdwPNum != 0) {
						drawLowerScreen(dst);
					}
					gdwPNum = pMap->mt[i + 1];
					if (gdwPNum != 0) {
						drawLowerScreen(dst + TILE_WIDTH / 2);
					}
				}
				scrollrt_draw_clipped_dungeon(&gpBuffer[sx + nBuffWTbl[sy]], x, y, sx, sy, TRUE);
			}
		}
		x++;
		y--;
		sx += TILE_WIDTH;
		pMap++;
	}

	if (eflag && (DWORD)y < MAXDUNY && (DWORD)x < MAXDUNX) {
		gnPieceNum = dPiece[x][y];
		nLVal = dLight[x][y];
		if (gnPieceNum == 0) {
			dst = &gpBuffer[sx + nBuffWTbl[sy]];
			world_draw_black_tile(dst);
		} else {
			dst = &gpBuffer[sx + nBuffWTbl[sy]];
			nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
			gbPartialTrans = 1;
			gdwPNum = pMap->mt[0];
			if (gdwPNum != 0) {
				drawLowerScreen(dst);
			}
			gbPartialTrans = 0;
			dst -= BUFFER_WIDTH * TILE_HEIGHT;
			gdwPNum = pMap->mt[2];
			if (gdwPNum != 0) {
				drawLowerScreen(dst);
			}
			dst -= BUFFER_WIDTH * TILE_HEIGHT;
			gdwPNum = pMap->mt[4];
			if (gdwPNum != 0) {
				drawLowerScreen(dst);
			}
			dst -= BUFFER_WIDTH * TILE_HEIGHT;
			gdwPNum = pMap->mt[6];
			if (gdwPNum != 0) {
				drawLowerScreen(dst);
			}
			dst -= BUFFER_WIDTH * TILE_HEIGHT;
			gdwPNum = pMap->mt[8];
			if (gdwPNum != 0) {
				drawLowerScreen(dst);
			}
			dst -= BUFFER_WIDTH * TILE_HEIGHT;
			gdwPNum = pMap->mt[10];
			if (gdwPNum != 0 && leveltype == DTYPE_HELL) {
				drawLowerScreen(dst);
			}
			scrollrt_draw_clipped_dungeon(&gpBuffer[sx + nBuffWTbl[sy]], x, y, sx, sy, FALSE);
		}
	}
}

static void scrollrt_draw_clipped_dungeon_2(BYTE *pBuff, int sx, int sy, int row, int CelSkip, int dx, int dy, BOOL eflag);

/**
 * This variant checks for of screen element on the lower screen
 * This function it self causes rendering issues since it will render on top of objects on the other side of walls
 * @brief Re render tile to workaround sorting issues with players walking east/west
 * @param pBuff Pointer to output buffer at location sx,sy
 * @param y dPiece coordinate
 * @param x dPiece coordinate
 * @param row The current row being rendered
 * @param CelSkip chunks of cell to skip
 * @param sx Back buffer coordinate
 * @param sy Back buffer coordinate
 */
static void scrollrt_draw_clipped_e_flag_2(BYTE *pBuff, int x, int y, int row, int CelSkip, int sx, int sy)
{
	int lti_old, cta_old, lpi_old;
	BYTE *dst;
	MICROS *pMap;

	lti_old = nLVal;
	cta_old = nTrans;
	lpi_old = gnPieceNum;

	gnPieceNum = dPiece[x][y];
	nLVal = dLight[x][y];
	dst = &pBuff[BUFFER_WIDTH * TILE_HEIGHT * row];
	nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
	pMap = &dPiece_iso[IsometricCoord(x, y)];

	switch (row) {
	case 0:
		gdwPNum = pMap->mt[2];
		if (gdwPNum != 0) {
			drawLowerScreen(dst);
		}
		gdwPNum = pMap->mt[3];
		if (gdwPNum != 0) {
			drawLowerScreen(dst + TILE_WIDTH / 2);
		}
	case 1:
		dst -= BUFFER_WIDTH * TILE_HEIGHT;
		gdwPNum = pMap->mt[4];
		if (gdwPNum != 0) {
			drawLowerScreen(dst);
		}
		gdwPNum = pMap->mt[5];
		if (gdwPNum != 0) {
			drawLowerScreen(dst + TILE_WIDTH / 2);
		}
	case 2:
		dst -= BUFFER_WIDTH * TILE_HEIGHT;
		gdwPNum = pMap->mt[6];
		if (gdwPNum != 0) {
			drawLowerScreen(dst);
		}
		gdwPNum = pMap->mt[7];
		if (gdwPNum != 0) {
			drawLowerScreen(dst + TILE_WIDTH / 2);
		}
	case 3:
		dst -= BUFFER_WIDTH * TILE_HEIGHT;
		gdwPNum = pMap->mt[8];
		if (gdwPNum != 0) {
			drawLowerScreen(dst);
		}
		gdwPNum = pMap->mt[9];
		if (gdwPNum != 0) {
			drawLowerScreen(dst + TILE_WIDTH / 2);
		}
		break;
	}

	if (CelSkip < 8) {
		scrollrt_draw_clipped_dungeon_2(pBuff, x, y, row, CelSkip, sx, sy, FALSE);
	}

	nLVal = lti_old;
	nTrans = cta_old;
	gnPieceNum = lpi_old;
}

/**
 * This variant checks for of screen element on the lower screen
 * @brief Render object sprites, skip offscreen parts for lower screen
 * @param pBuff where to render to with sx,sy already applied
 * @param sx dPiece coordinate
 * @param sy dPiece coordinate
 * @param row The current row being rendered
 * @param CelSkip chunks of cell to skip
 * @param dx Back buffer coordinate
 * @param dy Back buffer coordinate
 * @param eflag Should the sorting workaround be applied
 */
static void scrollrt_draw_clipped_dungeon_2(BYTE *pBuff, int sx, int sy, int row, int CelSkip, int dx, int dy, BOOL eflag)
{
	DeadStruct *pDeadGuy;
	char bFlag, bDead, bObj, bItem, bPlr, bArch, bMap, negPlr, dd;
	int nMon, negMon, px, py;

	assert((DWORD)sx < MAXDUNX);
	assert((DWORD)sy < MAXDUNY);
	bFlag = dFlags[sx][sy];
	bDead = dDead[sx][sy];
	bObj = dObject[sx][sy];
	bItem = dItem[sx][sy];
	bPlr = dPlayer[sx][sy];
	bArch = dSpecial[sx][sy];
	bMap = dTransVal[sx][sy];
	nMon = dMonster[sx][sy];

	assert((DWORD)(sy-1) < MAXDUNY);
	negPlr = dPlayer[sx][sy - 1];
	negMon = dMonster[sx][sy - 1];

	if (visiondebug && bFlag & BFLAG_LIT) {
		CelClippedBlitSafe(pBuff, pSquareCel, 1, 64, CelSkip, 8);
	}
	if (MissilePreFlag && bFlag & BFLAG_MISSILE) {
		DrawClippedMissile(sx, sy, dx, dy, CelSkip, 8, TRUE);
	}
	if (nLVal < lightmax) {
		if (bDead != 0) {
			do {
				pDeadGuy = &dead[(bDead & 0x1F) - 1];
				dd = (bDead >> 5) & 7;
				px = dx - pDeadGuy->_deadWidth2;
				assert(pDeadGuy->_deadData[dd] != NULL);
#if VERSION != 100
				if (pDeadGuy->_deadData[dd] == NULL)
					break;
#endif
				if (pDeadGuy->_deadFrame < 1 || *(DWORD *)pDeadGuy->_deadData[dd] > 50 || pDeadGuy->_deadFrame > *(int *)pDeadGuy->_deadData[dd]) {
#if VERSION == 100
					app_fatal("Clipped dead sub2: frame %d of %d, deadnum==%d", pDeadGuy->_deadFrame, *(DWORD *)pDeadGuy->_deadData[dd], (bDead & 0x1F) - 1);
#else
					break;
#endif
				}
				if (pDeadGuy->_deadtrans != 0) {
					Cl2DrawLightTblSafe(px, dy, pDeadGuy->_deadData[dd], pDeadGuy->_deadFrame, pDeadGuy->_deadWidth, CelSkip, 8, pDeadGuy->_deadtrans);
				} else {
					Cl2DrawLightSafe(px, dy, pDeadGuy->_deadData[dd], pDeadGuy->_deadFrame, pDeadGuy->_deadWidth, CelSkip, 8);
				}
			} while (0);
		}
		if (bObj != 0) {
			DrawClippedObject(sx, sy, dx, dy, TRUE, CelSkip, 8);
		}
	}
	if (bItem != 0) {
		do {
			ItemStruct *pItem;

			pItem = &item[bItem - 1];
			if (!pItem->_iPostDraw) {
				assert((unsigned char)bItem <= MAXITEMS);
#if VERSION != 100
#ifdef HELLFIRE
				if (bItem > MAXITEMS || bItem < 0)
#else
				if ((BYTE)bItem > MAXITEMS)
#endif
					break;
#endif
				if (pItem->_iAnimData == NULL) {
#if VERSION == 100
					app_fatal("Draw Item \"%s\" Clipped 3: NULL Cel Buffer", pItem->_iIName);
#else
					break;
#endif
				}
				if (pItem->_iAnimFrame < 1 || *(DWORD *)pItem->_iAnimData > 50 || pItem->_iAnimFrame > *(int *)pItem->_iAnimData) {
#if VERSION == 100
					app_fatal("Draw Clipped \"%s\" Item 3: frame %d of %d, item type==%d", pItem->_iIName, pItem->_iAnimFrame, *(DWORD *)pItem->_iAnimData, pItem->_itype);
#else
					break;
#endif
				}
				px = dx - pItem->_iAnimWidth2;
				if (bItem - 1 == pcursitem
#ifdef HELLFIRE
				    || AutoMapShowItems == TRUE
#endif
				) {
					CelBlitOutlineSafe(181, px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, CelSkip, 8);
				}
				CelDrawLightSafe(px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, CelSkip, 8);
			}
		} while (0);
	}
	if (bFlag & BFLAG_PLAYERLR) {
		do {
			int p;
			PlayerStruct *pPlayer;

			p = -(negPlr + 1);
#ifdef HELLFIRE
			if (p >= MAX_PLRS) {
#else
			if ((DWORD)p >= MAX_PLRS) {
#endif
#if VERSION == 100
				app_fatal("draw player clipped: tried to draw illegal player %d", p);
#else
				break;
#endif
			}
			pPlayer = &plr[p];
			px = dx + pPlayer->_pxoff - pPlayer->_pAnimWidth2;
			py = dy + pPlayer->_pyoff;
			DrawClippedPlayer(p, sx, sy - 1, px, py, pPlayer->_pAnimData, pPlayer->_pAnimFrame, pPlayer->_pAnimWidth, CelSkip, 8);
			if (eflag && pPlayer->_peflag != 0) {
				if (pPlayer->_peflag == 2) {
					scrollrt_draw_clipped_e_flag_2(pBuff - (BUFFER_WIDTH * TILE_HEIGHT / 2 + TILE_WIDTH + TILE_WIDTH / 2), sx - 2, sy + 1, row, CelSkip, dx - (TILE_WIDTH + TILE_WIDTH / 2), dy - TILE_HEIGHT / 2);
				}
				scrollrt_draw_clipped_e_flag_2(pBuff - TILE_WIDTH, sx - 1, sy + 1, row, CelSkip, dx - TILE_WIDTH, dy);
			}
		} while (0);
	}
	if (bFlag & BFLAG_MONSTLR && (bFlag & BFLAG_LIT || plr[myplr]._pInfraFlag) && negMon < 0) {
		do {
			MonsterStruct *pMonster;

			gnMI = -(negMon + 1);
#ifdef HELLFIRE
			if (gnMI >= MAXMONSTERS) {
#else
			if ((DWORD)gnMI >= MAXMONSTERS) {
#endif
#if VERSION == 100
				app_fatal("Draw Monster Clipped: tried to draw illegal monster %d", gnMI);
#else
				break;
#endif
			}
			pMonster = &monster[gnMI];
			if (!(pMonster->_mFlags & MFLAG_HIDDEN)) {
				if (pMonster->MType == NULL) {
#if VERSION == 100
					app_fatal("Draw Monster \"%s\" Clipped: uninitialized monster", pMonster->mName);
#else
					break;
#endif
				}
				px = dx + pMonster->_mxoff - pMonster->MType->width2;
				py = dy + pMonster->_myoff;
				if (gnMI == pcursmonst) {
					Cl2DrawOutlineSafe(233, px, py, pMonster->_mAnimData, pMonster->_mAnimFrame, pMonster->MType->width, CelSkip, 8);
				}
				DrawClippedMonster(sx, sy, px, py, gnMI, CelSkip, 8);
				if (eflag && !pMonster->_meflag) {
					scrollrt_draw_clipped_e_flag_2(pBuff - TILE_WIDTH, sx - 1, sy + 1, row, CelSkip, dx - TILE_WIDTH, dy);
				}
			}
		} while (0);
	}
	if (bFlag & BFLAG_DEAD_PLAYER) {
		DrawDeadPlayer(sx, sy, dx, dy, CelSkip, 8, TRUE);
	}
	if (bPlr > 0) {
		do {
			int p;
			PlayerStruct *pPlayer;

			p = bPlr - 1;
			if ((DWORD)p >= MAX_PLRS) {
#if VERSION == 100
				app_fatal("draw player clipped: tried to draw illegal player %d", p);
#else
				break;
#endif
			}
			pPlayer = &plr[p];
			px = dx + pPlayer->_pxoff - pPlayer->_pAnimWidth2;
			py = dy + pPlayer->_pyoff;
			DrawClippedPlayer(p, sx, sy, px, py, pPlayer->_pAnimData, pPlayer->_pAnimFrame, pPlayer->_pAnimWidth, CelSkip, 8);
			if (eflag && pPlayer->_peflag != 0) {
				if (pPlayer->_peflag == 2) {
					scrollrt_draw_clipped_e_flag_2(pBuff - (BUFFER_WIDTH * TILE_HEIGHT / 2 + TILE_WIDTH + TILE_WIDTH / 2), sx - 2, sy + 1, row, CelSkip, dx - (TILE_WIDTH + TILE_WIDTH / 2), dy - TILE_HEIGHT / 2);
				}
				scrollrt_draw_clipped_e_flag_2(pBuff - TILE_WIDTH, sx - 1, sy + 1, row, CelSkip, dx - TILE_WIDTH, dy);
			}
		} while (0);
	}
	if (nMon > 0 && (bFlag & BFLAG_LIT || plr[myplr]._pInfraFlag)) {
		do {
			MonsterStruct *pMonster;

			gnMI = nMon - 1;
			if ((DWORD)gnMI >= MAXMONSTERS) {
#if VERSION == 100
				app_fatal("Draw Monster Clipped: tried to draw illegal monster %d", gnMI);
#else
				break;
#endif
			}
			pMonster = &monster[gnMI];
			if (!(pMonster->_mFlags & MFLAG_HIDDEN)) {
				if (pMonster->MType == NULL) {
#if VERSION == 100
					app_fatal("Draw Monster \"%s\" Clipped: uninitialized monster", pMonster->mName);
#else
					break;
#endif
				}
				px = dx + pMonster->_mxoff - pMonster->MType->width2;
				py = dy + pMonster->_myoff;
				if (gnMI == pcursmonst) {
					Cl2DrawOutlineSafe(233, px, py, pMonster->_mAnimData, pMonster->_mAnimFrame, pMonster->MType->width, CelSkip, 8);
				}
				DrawClippedMonster(sx, sy, px, py, gnMI, CelSkip, 8);
				if (eflag && !pMonster->_meflag) {
					scrollrt_draw_clipped_e_flag_2(pBuff - TILE_WIDTH, sx - 1, sy + 1, row, CelSkip, dx - TILE_WIDTH, dy);
				}
			}
		} while (0);
	}
	if (bFlag & BFLAG_MISSILE) {
		DrawClippedMissile(sx, sy, dx, dy, CelSkip, 8, FALSE);
	}
	if (bObj != 0 && nLVal < lightmax) {
		DrawClippedObject(sx, sy, dx, dy, FALSE, CelSkip, 8);
	}
	if (bItem != 0) {
		do {
			ItemStruct *pItem;

			pItem = &item[bItem - 1];
			if (pItem->_iPostDraw) {
				assert((unsigned char)bItem <= MAXITEMS);
#if VERSION != 100
#ifdef HELLFIRE
				if (bItem > MAXITEMS || bItem < 0)
#else
				if ((BYTE)bItem > MAXITEMS)
#endif
					break;
#endif
				if (pItem->_iAnimData == NULL) {
#if VERSION == 100
					app_fatal("Draw Item \"%s\" Clipped 4: NULL Cel Buffer", pItem->_iIName);
#else
					break;
#endif
				}
				if (pItem->_iAnimFrame < 1 || *(DWORD *)pItem->_iAnimData > 50 || pItem->_iAnimFrame > *(int *)pItem->_iAnimData) {
#if VERSION == 100
					app_fatal("Draw Clipped \"%s\" Item 4: frame %d of %d, item type==%d", pItem->_iIName, pItem->_iAnimFrame, *(DWORD *)pItem->_iAnimData, pItem->_itype);
#else
					break;
#endif
				}
				px = dx - pItem->_iAnimWidth2;
				if (bItem - 1 == pcursitem
#ifdef HELLFIRE
				    || AutoMapShowItems == TRUE
#endif
				) {
					CelBlitOutlineSafe(181, px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, CelSkip, 8);
				}
				CelDrawLightSafe(px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, CelSkip, 8);
			}
		} while (0);
	}
	if (bArch != 0) {
		nTrans = TransList[bMap];
		CelClippedBlitLightTransSafe(pBuff, pSpecialCels, bArch, 64, CelSkip, 8);
	}
}

#if VERSION == 100
PAD_NAMES(scrollrt_scrollrt_draw_lower_2, 0, 0, 2, d)
#endif
/**
 * @brief Render a row of tile, checking for overdrawing on lower part of screen
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param sx Back buffer coordinate
 * @param sy Back buffer coordinate
 * @param chunks tile width of row
 * @param row current row being rendered
 * @param eflag is it an even (0) or odd (1) row
 */
static void scrollrt_draw_lower_2(int x, int y, int sx, int sy, int chunks, int row, BOOL eflag)
{
	int i, j, CelSkip;
	BYTE *dst;
	MICROS *pMap;

	assert(gpBuffer);

	pMap = &dPiece_iso[IsometricCoord(x, y)];
	CelSkip = 2 * row + 2;

	if (eflag) {
		if (y >= 0 && y < MAXDUNY && x >= 0 && x < MAXDUNX) {
			gnPieceNum = dPiece[x][y];
			nLVal = dLight[x][y];
			if (gnPieceNum != 0) {
				dst = &gpBuffer[sx - (BUFFER_WIDTH * TILE_HEIGHT - 32) + nBuffWTbl[sy]];
				nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
				for (i = 0; i < (MicroTileLen >> 1) - 1; i++) {
					if (row <= i) {
						gdwPNum = pMap->mt[2 * i + 3];
						if (gdwPNum != 0) {
							drawLowerScreen(dst);
						}
					}
					dst -= BUFFER_WIDTH * TILE_HEIGHT;
				}
				if (CelSkip < 8) {
					dst = &gpBuffer[sx + nBuffWTbl[sy] - BUFFER_WIDTH * TILE_HEIGHT / 2 * CelSkip];
					scrollrt_draw_clipped_dungeon_2(dst, x, y, row, CelSkip, sx, sy, FALSE);
				}
			}
		}
		x++;
		y--;
		sx += TILE_WIDTH;
		chunks--;
		pMap++;
	}

	j = chunks;
	while (j-- != 0) {
		if (x >= MAXDUNX || y < 0) {
			break;
		}
		if (y < MAXDUNY && x >= 0) {
			gnPieceNum = dPiece[x][y];
			nLVal = dLight[x][y];
			if (gnPieceNum != 0) {
				dst = &gpBuffer[sx - BUFFER_WIDTH * TILE_HEIGHT + nBuffWTbl[sy]];
				nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
				i = 0;
				while (i < (MicroTileLen >> 1) - 1) {
					if (row <= i) {
						gdwPNum = pMap->mt[2 * i + 2];
						if (gdwPNum != 0) {
							drawLowerScreen(dst);
						}
						gdwPNum = pMap->mt[2 * i + 3];
						if (gdwPNum != 0) {
							drawLowerScreen(dst + TILE_WIDTH / 2);
						}
					}
					i++;
					dst -= BUFFER_WIDTH * TILE_HEIGHT;
				}
				if (CelSkip < 8) {
					dst = &gpBuffer[sx + nBuffWTbl[sy] - BUFFER_WIDTH * TILE_HEIGHT * (row + 1)];
					scrollrt_draw_clipped_dungeon_2(dst, x, y, row, CelSkip, sx, sy, TRUE);
				}
			}
		}
		x++;
		y--;
		sx += TILE_WIDTH;
		pMap++;
	}

	if (eflag) {
		if ((DWORD)y < MAXDUNY && (DWORD)x < MAXDUNX) {
			gnPieceNum = dPiece[x][y];
			nLVal = dLight[x][y];
			if (gnPieceNum != 0) {
				dst = &gpBuffer[sx - BUFFER_WIDTH * TILE_HEIGHT + nBuffWTbl[sy]];
				nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
				for (i = 0; i < (MicroTileLen >> 1) - 1; i++) {
					if (row <= i) {
						gdwPNum = pMap->mt[2 * i + 2];
						if (gdwPNum != 0) {
							drawLowerScreen(dst);
						}
					}
					dst -= BUFFER_WIDTH * TILE_HEIGHT;
				}
				if (CelSkip < 8) {
					dst = &gpBuffer[sx + nBuffWTbl[sy] - BUFFER_WIDTH * TILE_HEIGHT / 2 * CelSkip];
					scrollrt_draw_clipped_dungeon_2(dst, x, y, row, CelSkip, sx, sy, FALSE);
				}
			}
		}
	}
}

static void scrollrt_draw_dungeon(BYTE *pBuff, int sx, int sy, int row, int CelCap, int dx, int dy, BOOL eflag);

/**
 * This variant checks for of screen element on the upper screen
 * This function it self causes rendering issues since it will render on top of objects on the other side of walls
 * @brief Re render tile to workaround sorting issues with players walking east/west
 * @param pBuff Pointer to output buffer at location sx,sy
 * @param y dPiece coordinate
 * @param x dPiece coordinate
 * @param row The current row being rendered
 * @param CelCap chunks of cell to skip
 * @param sx Back buffer coordinate
 * @param sy Back buffer coordinate
 */
static void scrollrt_draw_e_flag(BYTE *pBuff, int x, int y, int row, int CelCap, int sx, int sy)
{
	BYTE *dst;
	int i, lti_old, cta_old, lpi_old;
	MICROS *pMap;

	lti_old = nLVal;
	cta_old = nTrans;
	lpi_old = gnPieceNum;

	gnPieceNum = dPiece[x][y];
	nLVal = dLight[x][y];
	dst = pBuff;
	nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
	pMap = &dPiece_iso[IsometricCoord(x, y)];

	gbPartialTrans = 1;
	gdwPNum = pMap->mt[0];
	if (gdwPNum != 0) {
		drawUpperScreen(dst);
	}
	gbPartialTrans = 2;
	gdwPNum = pMap->mt[1];
	if (gdwPNum != 0) {
		drawUpperScreen(dst + TILE_WIDTH / 2);
	}

	gbPartialTrans = 0;
	for (i = 1; i < (MicroTileLen >> 1) - 1; i++) {
		dst -= BUFFER_WIDTH * TILE_HEIGHT;
		if (row >= i) {
			gdwPNum = pMap->mt[2 * i];
			if (gdwPNum != 0) {
				drawUpperScreen(dst);
			}
			gdwPNum = pMap->mt[2 * i + 1];
			if (gdwPNum != 0) {
				drawUpperScreen(dst + TILE_WIDTH / 2);
			}
		}
	}

	scrollrt_draw_dungeon(pBuff, x, y, row, CelCap, sx, sy, FALSE);

	nLVal = lti_old;
	nTrans = cta_old;
	gnPieceNum = lpi_old;
}

#if VERSION == 100
PAD_NAMES(scrollrt_scrollrt_draw_dungeon, 0, 0, 0, b)
#elif VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(scrollrt_scrollrt_draw_dungeon, 0, 0, 0, 3)
#endif
/**
 * @brief Render object sprites, skip offscreen parts for upper screen
 * @param pBuff where to render to with sx,sx already applied
 * @param sx dPiece coordinate
 * @param sy dPiece coordinate
 * @param row The current row being rendered
 * @param CelCap chunks of cell to skip
 * @param dx Back buffer coordinate
 * @param dy Back buffer coordinate
 * @param eflag Should the sorting workaround be applied
 */
static void scrollrt_draw_dungeon(BYTE *pBuff, int sx, int sy, int row, int CelCap, int dx, int dy, BOOL eflag)
{
	DeadStruct *pDeadGuy;
	char bFlag, bDead, bObj, bItem, bPlr, bArch, bMap, negPlr, dd;
	int nMon, negMon, px, py;

	assert((DWORD)sx < MAXDUNX);
	assert((DWORD)sy < MAXDUNY);
	bFlag = dFlags[sx][sy];
	bDead = dDead[sx][sy];
	bObj = dObject[sx][sy];
	bItem = dItem[sx][sy];
	bPlr = dPlayer[sx][sy];
	bArch = dSpecial[sx][sy];
	bMap = dTransVal[sx][sy];
	nMon = dMonster[sx][sy];

	assert((DWORD)(sy-1) < MAXDUNY);
	negPlr = dPlayer[sx][sy - 1];
	negMon = dMonster[sx][sy - 1];

	if (visiondebug && bFlag & BFLAG_LIT) {
		CelClippedBlit(pBuff, pSquareCel, 1, 64, 0, CelCap);
	}
	if (MissilePreFlag && bFlag & BFLAG_MISSILE) {
		DrawMissile(sx, sy, dx, dy, 0, CelCap, TRUE);
	}

	if (nLVal < lightmax) {
		if (bDead != 0) {
			do {
				pDeadGuy = &dead[(bDead & 0x1F) - 1];
				dd = (bDead >> 5) & 7;
				px = dx - pDeadGuy->_deadWidth2;
				assert(pDeadGuy->_deadData[dd] != NULL);
#if VERSION != 100
				if (pDeadGuy->_deadData[dd] == NULL)
					break;
#endif
				if (pDeadGuy->_deadFrame < 1 || *(DWORD *)pDeadGuy->_deadData[dd] > 50 || pDeadGuy->_deadFrame > *(int *)pDeadGuy->_deadData[dd]) {
#if VERSION == 100
					app_fatal("Unclipped dead: frame %d of %d, deadnum==%d", pDeadGuy->_deadFrame, *(DWORD *)pDeadGuy->_deadData[dd], (bDead & 0x1F) - 1);
#else
					break;
#endif
				}
				if (pDeadGuy->_deadtrans != 0) {
					Cl2DrawLightTbl(px, dy, pDeadGuy->_deadData[dd], pDeadGuy->_deadFrame, pDeadGuy->_deadWidth, 0, CelCap, pDeadGuy->_deadtrans);
				} else {
					Cl2DrawLight(px, dy, pDeadGuy->_deadData[dd], pDeadGuy->_deadFrame, pDeadGuy->_deadWidth, 0, CelCap);
				}
			} while (0);
		}
		if (bObj != 0) {
			DrawObject(sx, sy, dx, dy, TRUE, 0, CelCap);
		}
	}
	if (bItem != 0) {
		do {
			ItemStruct *pItem;

			pItem = &item[bItem - 1];
			if (!pItem->_iPostDraw) {
				assert((unsigned char)bItem <= MAXITEMS);
#if VERSION != 100
#ifdef HELLFIRE
				if (bItem > MAXITEMS || bItem < 0)
#else
				if ((BYTE)bItem > MAXITEMS)
#endif
					break;
#endif
				if (pItem->_iAnimData == NULL) {
#if VERSION == 100
					app_fatal("Draw Item \"%s\" 1: NULL Cel Buffer", pItem->_iIName);
#else
					break;
#endif
				}
				if (pItem->_iAnimFrame < 1 || *(DWORD *)pItem->_iAnimData > 50 || pItem->_iAnimFrame > *(int *)pItem->_iAnimData) {
#if VERSION == 100
					app_fatal("Draw \"%s\" Item 1: frame %d of %d, item type==%d", pItem->_iIName, pItem->_iAnimFrame, *(DWORD *)pItem->_iAnimData, pItem->_itype);
#else
					break;
#endif
				}
				px = dx - pItem->_iAnimWidth2;
				if (bItem - 1 == pcursitem
#ifdef HELLFIRE
				    || AutoMapShowItems == TRUE
#endif
				) {
					CelBlitOutline(181, px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, 0, CelCap);
				}
				CelClippedDrawLight(px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, 0, CelCap);
			}
		} while (0);
	}
	if (bFlag & BFLAG_PLAYERLR) {
		do {
			int p;
			PlayerStruct *pPlayer;

			p = -(negPlr + 1);
#ifdef HELLFIRE
			if (p >= MAX_PLRS) {
#else
			if ((DWORD)p >= MAX_PLRS) {
#endif
#if VERSION == 100
				app_fatal("draw player: tried to draw illegal player %d", p);
#else
				break;
#endif
			}
			pPlayer = &plr[p];
			px = dx + pPlayer->_pxoff - pPlayer->_pAnimWidth2;
			py = dy + pPlayer->_pyoff;
			DrawPlayer(p, sx, sy - 1, px, py, pPlayer->_pAnimData, pPlayer->_pAnimFrame, pPlayer->_pAnimWidth, 0, CelCap);
			if (eflag && pPlayer->_peflag != 0) {
				if (pPlayer->_peflag == 2) {
					scrollrt_draw_e_flag(pBuff - (BUFFER_WIDTH * TILE_HEIGHT / 2 + TILE_WIDTH + TILE_WIDTH / 2), sx - 2, sy + 1, row, CelCap, dx - (TILE_WIDTH + TILE_WIDTH / 2), dy - TILE_HEIGHT / 2);
				}
				scrollrt_draw_e_flag(pBuff - TILE_WIDTH, sx - 1, sy + 1, row, CelCap, dx - TILE_WIDTH, dy);
			}
		} while (0);
	}
	if (bFlag & BFLAG_MONSTLR && (bFlag & BFLAG_LIT || plr[myplr]._pInfraFlag) && negMon < 0) {
		do {
			MonsterStruct *pMonster;

			gnMI = -(negMon + 1);
#ifdef HELLFIRE
			if (gnMI >= MAXMONSTERS) {
#else
			if ((DWORD)gnMI >= MAXMONSTERS) {
#endif
#if VERSION == 100
				app_fatal("Draw Monster: tried to draw illegal monster %d", gnMI);
#else
				break;
#endif
			}
			pMonster = &monster[gnMI];
			if (!(pMonster->_mFlags & MFLAG_HIDDEN)) {
				if (pMonster->MType == NULL) {
#if VERSION == 100
					app_fatal("Draw Monster \"%s\": uninitialized monster", pMonster->mName);
#else
					break;
#endif
				}
				px = dx + pMonster->_mxoff - pMonster->MType->width2;
				py = dy + pMonster->_myoff;
				if (gnMI == pcursmonst) {
					Cl2DrawOutline(233, px, py, pMonster->_mAnimData, pMonster->_mAnimFrame, pMonster->MType->width, 0, CelCap);
				}
				DrawMonster(sx, sy, px, py, gnMI, 0, CelCap);
				if (eflag && !pMonster->_meflag) {
					scrollrt_draw_e_flag(pBuff - TILE_WIDTH, sx - 1, sy + 1, row, CelCap, dx - TILE_WIDTH, dy);
				}
			}
		} while (0);
	}
	if (bFlag & BFLAG_DEAD_PLAYER) {
		DrawDeadPlayer(sx, sy, dx, dy, 0, CelCap, FALSE);
	}
	if (bPlr > 0) {
		do {
			int p;
			PlayerStruct *pPlayer;

			p = bPlr - 1;
#ifdef HELLFIRE
			if (p >= MAX_PLRS) {
#else
			if ((DWORD)p >= MAX_PLRS) {
#endif
#if VERSION == 100
				app_fatal("draw player: tried to draw illegal player %d", p);
#else
				break;
#endif
			}
			pPlayer = &plr[p];
			px = dx + pPlayer->_pxoff - pPlayer->_pAnimWidth2;
			py = dy + pPlayer->_pyoff;
			DrawPlayer(p, sx, sy, px, py, pPlayer->_pAnimData, pPlayer->_pAnimFrame, pPlayer->_pAnimWidth, 0, CelCap);
			if (eflag && pPlayer->_peflag != 0) {
				if (pPlayer->_peflag == 2) {
					scrollrt_draw_e_flag(pBuff - (BUFFER_WIDTH * TILE_HEIGHT / 2 + TILE_WIDTH + TILE_WIDTH / 2), sx - 2, sy + 1, row, CelCap, dx - (TILE_WIDTH + TILE_WIDTH / 2), dy - TILE_HEIGHT / 2);
				}
				scrollrt_draw_e_flag(pBuff - TILE_WIDTH, sx - 1, sy + 1, row, CelCap, dx - TILE_WIDTH, dy);
			}
		} while (0);
	}
	if (nMon > 0 && (bFlag & BFLAG_LIT || plr[myplr]._pInfraFlag)) {
		do {
			MonsterStruct *pMonster;

			gnMI = nMon - 1;
			if ((DWORD)gnMI >= MAXMONSTERS) {
#if VERSION == 100
				app_fatal("Draw Monster: tried to draw illegal monster %d", gnMI);
#else
				break;
#endif
			}
			pMonster = &monster[gnMI];
			if (!(pMonster->_mFlags & MFLAG_HIDDEN)) {
				if (pMonster->MType == NULL) {
#if VERSION == 100
					app_fatal("Draw Monster \"%s\": uninitialized monster", pMonster->mName);
#else
					break;
#endif
				}
				px = dx + pMonster->_mxoff - pMonster->MType->width2;
				py = dy + pMonster->_myoff;
				if (gnMI == pcursmonst) {
					Cl2DrawOutline(233, px, py, pMonster->_mAnimData, pMonster->_mAnimFrame, pMonster->MType->width, 0, CelCap);
				}
				DrawMonster(sx, sy, px, py, gnMI, 0, CelCap);
				if (eflag && !pMonster->_meflag) {
					scrollrt_draw_e_flag(pBuff - TILE_WIDTH, sx - 1, sy + 1, row, CelCap, dx - TILE_WIDTH, dy);
				}
			}
		} while (0);
	}
	if (bFlag & BFLAG_MISSILE) {
		DrawMissile(sx, sy, dx, dy, 0, CelCap, FALSE);
	}
	if (bObj != 0 && nLVal < lightmax) {
		DrawObject(sx, sy, dx, dy, FALSE, 0, CelCap);
	}
	if (bItem != 0) {
		do {
			ItemStruct *pItem;

			pItem = &item[bItem - 1];
			if (pItem->_iPostDraw) {
				assert((unsigned char)bItem <= MAXITEMS);
#if VERSION != 100
#ifdef HELLFIRE
				if (bItem > MAXITEMS || bItem < 0)
#else
				if ((BYTE)bItem > MAXITEMS)
#endif
					break;
#endif
				if (pItem->_iAnimData == NULL) {
#if VERSION == 100
					app_fatal("Draw Item \"%s\" 2: NULL Cel Buffer", pItem->_iIName);
#else
					break;
#endif
				}
				if (pItem->_iAnimFrame < 1 || *(DWORD *)pItem->_iAnimData > 50 || pItem->_iAnimFrame > *(int *)pItem->_iAnimData) {
#if VERSION == 100
					app_fatal("Draw \"%s\" Item 2: frame %d of %d, item type==%d", pItem->_iIName, pItem->_iAnimFrame, *(DWORD *)pItem->_iAnimData, pItem->_itype);
#else
					break;
#endif
				}
				px = dx - pItem->_iAnimWidth2;
				if (bItem - 1 == pcursitem
#ifdef HELLFIRE
				    || AutoMapShowItems == TRUE
#endif
				) {
					CelBlitOutline(181, px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, 0, CelCap);
				}
				CelClippedDrawLight(px, dy, pItem->_iAnimData, pItem->_iAnimFrame, pItem->_iAnimWidth, 0, CelCap);
			}
		} while (0);
	}
	if (bArch != 0) {
		nTrans = TransList[bMap];
		CelClippedBlitLightTrans(pBuff, pSpecialCels, bArch, 64, 0, CelCap);
	}
}

#if VERSION == 100
PAD_NAMES(scrollrt_scrollrt_draw_upper, 0, 0, 2, 9)
#elif VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(scrollrt_scrollrt_draw_upper, 0, 0, a, a)
#endif
/**
 * @brief Render a row of tile, checking for overdrawing on upper part of screen
 * @param x dPiece coordinate
 * @param y dPiece coordinate
 * @param sx Back buffer coordinate
 * @param sy Back buffer coordinate
 * @param chunks tile width of row
 * @param row current row being rendered
 * @param eflag is it an even (0) or odd (1) row
 */
static void scrollrt_draw_upper(int x, int y, int sx, int sy, int chunks, int row, BOOL eflag)
{
	int i, j, CelCap;
	BYTE *dst;
	MICROS *pMap;

	assert(gpBuffer);

	pMap = &dPiece_iso[IsometricCoord(x, y)];
	CelCap = 2 * row + 2;
	if (CelCap > 8) {
		CelCap = 8;
	}

	if (eflag) {
		if (y >= 0 && y < MAXDUNY && x >= 0 && x < MAXDUNX) {
			gnPieceNum = dPiece[x][y];
			nLVal = dLight[x][y];
			if (gnPieceNum != 0) {
				dst = &gpBuffer[sx + TILE_HEIGHT + nBuffWTbl[sy]];
				nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
				if (row >= 0) {
					gdwPNum = pMap->mt[1];
					if (gdwPNum != 0) {
						gbPartialTrans = 2;
						drawUpperScreen(dst);
						gbPartialTrans = 0;
					}
				}
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				if (row >= 1) {
					gdwPNum = pMap->mt[3];
					if (gdwPNum != 0) {
						drawUpperScreen(dst);
					}
				}
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				if (row >= 2) {
					gdwPNum = pMap->mt[5];
					if (gdwPNum != 0) {
						drawUpperScreen(dst);
					}
				}
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				if (row >= 3) {
					gdwPNum = pMap->mt[7];
					if (gdwPNum != 0) {
						drawUpperScreen(dst);
					}
				}
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				scrollrt_draw_dungeon(dst, x, y, row, CelCap, sx, sy, FALSE);
			} else {
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				world_draw_black_tile(dst);
			}
		}
		x++;
		y--;
		sx += TILE_WIDTH;
		chunks--;
		pMap++;
	}

	for (j = 0; j < chunks; j++) {
		if (y >= 0 && y < MAXDUNY && x >= 0 && x < MAXDUNX) {
			gnPieceNum = dPiece[x][y];
			nLVal = dLight[x][y];
			if (gnPieceNum != 0) {
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
				gbPartialTrans = 1;
				gdwPNum = pMap->mt[0];
				if (gdwPNum != 0) {
					drawUpperScreen(dst);
				}
				gbPartialTrans = 2;
				gdwPNum = pMap->mt[1];
				if (gdwPNum != 0) {
					drawUpperScreen(dst + TILE_HEIGHT);
				}
				gbPartialTrans = 0;
				for (i = 1; i < (MicroTileLen >> 1) - 1; i++) {
					dst -= BUFFER_WIDTH * TILE_HEIGHT;
					if (row >= i) {
						gdwPNum = pMap->mt[2 * i];
						if (gdwPNum != 0) {
							drawUpperScreen(dst);
						}
						gdwPNum = pMap->mt[2 * i + 1];
						if (gdwPNum != 0) {
							drawUpperScreen(dst + TILE_HEIGHT);
						}
					}
				}
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				scrollrt_draw_dungeon(dst, x, y, row, CelCap, sx, sy, TRUE);
			} else {
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				world_draw_black_tile(dst);
			}
		}
		x++;
		y--;
		sx += TILE_WIDTH;
		pMap++;
	}

	if (eflag) {
		if (y >= 0 && y < MAXDUNY && x >= 0 && x < MAXDUNX) {
			gnPieceNum = dPiece[x][y];
			nLVal = dLight[x][y];
			if (gnPieceNum != 0) {
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				nTrans = (BYTE)(nTransTable[gnPieceNum] & TransList[dTransVal[x][y]]);
				gbPartialTrans = 1;
				if (row >= 0) {
					gdwPNum = pMap->mt[0];
					if (gdwPNum != 0) {
						drawUpperScreen(dst);
					}
				}
				gbPartialTrans = 0;
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				if (row >= 1) {
					gdwPNum = pMap->mt[2];
					if (gdwPNum != 0) {
						drawUpperScreen(dst);
					}
				}
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				if (row >= 2) {
					gdwPNum = pMap->mt[4];
					if (gdwPNum != 0) {
						drawUpperScreen(dst);
					}
				}
				dst -= BUFFER_WIDTH * TILE_HEIGHT;
				if (row >= 3) {
					gdwPNum = pMap->mt[6];
					if (gdwPNum != 0) {
						drawUpperScreen(dst);
					}
				}
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				scrollrt_draw_dungeon(dst, x, y, row, CelCap, sx, sy, FALSE);
			} else {
				dst = &gpBuffer[sx + nBuffWTbl[sy]];
				world_draw_black_tile(dst);
			}
		}
	}
}

/**
 * @brief Configure render and process screen rows
 * @param x Center of view in dPiece coordinate
 * @param y Center of view in dPiece coordinate
 */
static void DrawGame(int x, int y)
{
	int i, sx, sy, chunks, blocks;

	ViewDX = SCREEN_WIDTH;
	ViewDY = VIEWPORT_HEIGHT;
	ViewBX = SCREEN_WIDTH / TILE_WIDTH;
	ViewBY = VIEWPORT_HEIGHT / TILE_HEIGHT;

	sx = ScrollInfo._sxoff + SCREEN_X;
	sy = ScrollInfo._syoff + SCREEN_Y + (TILE_HEIGHT / 2 - 1);
	x -= SCREEN_WIDTH / TILE_WIDTH;
	y--;
	chunks = SCREEN_WIDTH / TILE_WIDTH;
	blocks = 8;

	if (chrflag || questlog) {
		x += 2;
		y -= 2;
		sx += (SCREEN_WIDTH / 2) - TILE_WIDTH / 2;
		chunks = (SCREEN_WIDTH / TILE_WIDTH) - 4;
	}
	if (invflag || sbookflag) {
		x += 2;
		y -= 2;
		sx -= TILE_WIDTH / 2;
		chunks = (SCREEN_WIDTH / TILE_WIDTH) - 4;
	}

	switch (ScrollInfo._sdir) {
	case SDIR_NE:
		chunks++;
	case SDIR_N:
		sy -= TILE_HEIGHT;
		x--;
		y--;
#ifndef HELLFIRE
		blocks++;
#endif
		break;
	case SDIR_SE:
		blocks++;
	case SDIR_E:
		chunks++;
		break;
	case SDIR_S:
		blocks++;
		break;
	case SDIR_SW:
		blocks++;
	case SDIR_W:
		sx -= TILE_WIDTH;
		x--;
		y++;
		chunks++;
		break;
	case SDIR_NW:
		sx -= TILE_WIDTH;
		sy -= TILE_HEIGHT;
		x -= 2;
		chunks++;
		blocks++;
		break;
	}

	assert(gpBuffer);
	glClipY = &gpBuffer[nBuffWTbl[0 + SCREEN_Y]];
	for (i = 0; i < 4; i++) {
		scrollrt_draw_upper(x, y, sx, sy, chunks, i, FALSE);
		y++;
		sx -= TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
		scrollrt_draw_upper(x, y, sx, sy, chunks, i, TRUE);
		x++;
		sx += TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
	}
	assert(gpBuffer);
	glClipY = &gpBuffer[nBuffWTbl[VIEWPORT_HEIGHT + SCREEN_Y]];
	for (i = 0; i < blocks; i++) {
		scrollrt_draw_lower(x, y, sx, sy, chunks, FALSE);
		y++;
		sx -= TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
		scrollrt_draw_lower(x, y, sx, sy, chunks, TRUE);
		x++;
		sx += TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
	}
	gbPartialTrans = 0;
	for (i = 0; i < 4; i++) {
		scrollrt_draw_lower_2(x, y, sx, sy, chunks, i, FALSE);
		y++;
		sx -= TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
		scrollrt_draw_lower_2(x, y, sx, sy, chunks, i, TRUE);
		x++;
		sx += TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
	}
}

/**
 * @brief Configure render for zoomed view and process screen rows
 * @param x Center of view in dPiece coordinate
 * @param y Center of view in dPiece coordinate
 */
static void DrawZoom(int x, int y)
{
	int nSrcOff, blocks, i, sx, sy, chunks, wdt, nDstOff;

	ViewDX = ZOOM_WIDTH;
	ViewDY = ZOOM_HEIGHT - TILE_HEIGHT;
	ViewBX = ZOOM_WIDTH / TILE_WIDTH;
	ViewBY = (ZOOM_HEIGHT - TILE_HEIGHT) / TILE_HEIGHT;

	sx = ScrollInfo._sxoff + SCREEN_X;
	sy = ScrollInfo._syoff + SCREEN_Y - (TILE_HEIGHT / 2 + 1);
	x -= ZOOM_WIDTH / TILE_WIDTH;
	y--;
	chunks = ZOOM_WIDTH / TILE_WIDTH;
	blocks = 3;

	switch (ScrollInfo._sdir) {
	case SDIR_NE:
		chunks++;
	case SDIR_N:
		sy -= TILE_HEIGHT;
		x--;
		y--;
		blocks++;
		break;
	case SDIR_SE:
		blocks++;
	case SDIR_E:
		chunks++;
		break;
	case SDIR_S:
		blocks++;
		break;
	case SDIR_SW:
		blocks++;
	case SDIR_W:
		sx -= TILE_WIDTH;
		x--;
		y++;
		chunks++;
		break;
	case SDIR_NW:
		sx -= TILE_WIDTH;
		sy -= TILE_HEIGHT;
		x -= 2;
		chunks++;
		blocks++;
		break;
	}

	assert(gpBuffer);
	glClipY = &gpBuffer[nBuffWTbl[-(TILE_HEIGHT / 2 + 1) + SCREEN_Y]];
	for (i = 0; i < 4; i++) {
		scrollrt_draw_upper(x, y, sx, sy, chunks, i, FALSE);
		y++;
		sx -= TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
		scrollrt_draw_upper(x, y, sx, sy, chunks, i, TRUE);
		x++;
		sx += TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
	}
	assert(gpBuffer);
	glClipY = &gpBuffer[nBuffWTbl[(VIEWPORT_HEIGHT - TILE_HEIGHT) / 2 + SCREEN_Y]];
	for (i = 0; i < blocks; i++) {
		scrollrt_draw_lower(x, y, sx, sy, chunks, FALSE);
		y++;
		sx -= TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
		scrollrt_draw_lower(x, y, sx, sy, chunks, TRUE);
		x++;
		sx += TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
	}
	gbPartialTrans = 0;
	for (i = 0; i < 4; i++) {
		scrollrt_draw_lower_2(x, y, sx, sy, chunks, i, FALSE);
		y++;
		sx -= TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
		scrollrt_draw_lower_2(x, y, sx, sy, chunks, i, TRUE);
		x++;
		sx += TILE_WIDTH / 2;
		sy += TILE_HEIGHT / 2;
	}

	if (chrflag || questlog) {
		nSrcOff = SCREENXY(TILE_WIDTH / 2 + SPANEL_WIDTH / 4, VIEWPORT_HEIGHT / 2 - (TILE_HEIGHT / 2 + 1));
		nDstOff = SCREENXY(SPANEL_WIDTH, VIEWPORT_HEIGHT - 2);
		wdt = (SCREEN_WIDTH - SPANEL_WIDTH) / 2;
	} else if (invflag || sbookflag) {
		nSrcOff = SCREENXY(TILE_WIDTH / 2 + SPANEL_WIDTH / 4, VIEWPORT_HEIGHT / 2 - (TILE_HEIGHT / 2 + 1));
		nDstOff = SCREENXY(0, VIEWPORT_HEIGHT - 2);
		wdt = (SCREEN_WIDTH - SPANEL_WIDTH) / 2;
	} else {
		nSrcOff = SCREENXY(TILE_WIDTH / 2, VIEWPORT_HEIGHT / 2 - (TILE_HEIGHT / 2 + 1));
		nDstOff = SCREENXY(0, VIEWPORT_HEIGHT - 2);
		wdt = SCREEN_WIDTH / 2;
	}

	assert(gpBuffer);

#ifdef USE_ASM
	__asm {
		mov		esi, gpBuffer
		mov		edx, nDstOff
		mov		edi, esi
		mov		ecx, nSrcOff
		add		edi, edx
		add		esi, ecx
		mov		ebx, edi
		add		ebx, BUFFER_WIDTH
		mov		edx, (VIEWPORT_HEIGHT / 2)
	label1:
		mov		ecx, wdt
	label2:
		mov		al, [esi]
		inc		esi
		mov		ah, al
		mov		[edi], ax
		mov		[ebx], ax
		add		edi, 2
		add		ebx, 2
		dec		ecx
		jnz		label2
		mov		eax, BUFFER_WIDTH
		add		eax, wdt
		sub		esi, eax
		add		eax, eax
		sub		ebx, eax
		sub		edi, eax
		dec		edx
		jnz		label1
	}
#else
	int hgt;
	BYTE *src, *dst1, *dst2;

	src = &gpBuffer[nSrcOff];
	dst1 = &gpBuffer[nDstOff];
	dst2 = &gpBuffer[nDstOff + BUFFER_WIDTH];

	for (hgt = VIEWPORT_HEIGHT / 2; hgt != 0; hgt--, src -= BUFFER_WIDTH + wdt, dst1 -= 2 * (BUFFER_WIDTH + wdt), dst2 -= 2 * (BUFFER_WIDTH + wdt)) {
		for (i = wdt; i != 0; i--) {
			*dst1++ = *src;
			*dst1++ = *src;
			*dst2++ = *src;
			*dst2++ = *src;
			src++;
		}
	}
#endif
}

/**
 * @brief Start rendering of screen, town variation
 * @param StartX Center of view in dPiece coordinate
 * @param StartY Center of view in dPiece coordinate
 */
void DrawView(int StartX, int StartY)
{
	assert(gpBuffer);
	if (svgamode) {
		DrawGame(StartX, StartY);
	} else {
		DrawZoom(StartX, StartY);
	}
	if (automapflag) {
		DrawAutomap();
	}
	if (invflag) {
		DrawInv();
	} else if (sbookflag) {
		DrawSpellBook();
	}

	DrawDurIcon();

	if (chrflag) {
		DrawChr();
	} else if (questlog) {
		DrawQuestLog();
	} else if (plr[myplr]._pStatPts != 0 && !spselflag) {
		DrawLevelUpIcon();
	}
	if (uitemflag) {
		DrawUniqueInfo();
	}
	if (qtextflag) {
		DrawQText();
	}
	if (spselflag) {
		DrawSpellList();
	}
	if (dropGoldFlag) {
		DrawGoldSplit(dropGoldValue);
	}
	if (helpflag) {
		DrawHelp();
	}
	if (msgflag) {
		DrawDiabloMsg();
	}
	if (deathflag) {
		RedBack();
	} else if (PauseMode != 0) {
		gmenu_draw_pause();
	}

	DrawPlrMsg();
	gmenu_draw();
	doom_draw();
	DrawInfoBox();
	DrawLifeFlask();
	DrawManaFlask();
}

/**
 * @brief Render the whole screen black
 */
void ClearScreenBuffer()
{
	lock_buf(3);

	assert(gpBuffer);

#ifdef USE_ASM
	__asm {
		mov		edi, gpBuffer
		add		edi, SCREENXY(0, 0)
		mov		edx, SCREEN_HEIGHT
		xor		eax, eax
	zeroline:
		mov		ecx, SCREEN_WIDTH / 4
		rep stosd
		add		edi, BUFFER_WIDTH - SCREEN_WIDTH
		dec		edx
		jnz		zeroline
	}
#else
	int i;
	BYTE *dst;

	dst = &gpBuffer[SCREENXY(0, 0)];

	for (i = 0; i < SCREEN_HEIGHT; i++, dst += BUFFER_WIDTH) {
		memset(dst, 0, SCREEN_WIDTH);
	}
#endif

	unlock_buf(3);
}

#ifdef _DEBUG
/**
 * @brief Scroll the screen when mouse is close to the edge
 */
void ScrollView()
{
	BOOL scroll;

	if (pcurs >= CURSOR_FIRSTITEM)
		return;

	scroll = FALSE;

	if (MouseX < 20) {
		if (dmaxy - 1 <= ViewY || dminx >= ViewX) {
			if (dmaxy - 1 > ViewY) {
				ViewY++;
				scroll = TRUE;
			}
			if (dminx < ViewX) {
				ViewX--;
				scroll = TRUE;
			}
		} else {
			ViewY++;
			ViewX--;
			scroll = TRUE;
		}
	}
	if (MouseX > SCREEN_WIDTH - 20) {
		if (dmaxx - 1 <= ViewX || dminy >= ViewY) {
			if (dmaxx - 1 > ViewX) {
				ViewX++;
				scroll = TRUE;
			}
			if (dminy < ViewY) {
				ViewY--;
				scroll = TRUE;
			}
		} else {
			ViewY--;
			ViewX++;
			scroll = TRUE;
		}
	}
	if (MouseY < 20) {
		if (dminy >= ViewY || dminx >= ViewX) {
			if (dminy < ViewY) {
				ViewY--;
				scroll = TRUE;
			}
			if (dminx < ViewX) {
				ViewX--;
				scroll = TRUE;
			}
		} else {
			ViewX--;
			ViewY--;
			scroll = TRUE;
		}
	}
	if (MouseY > SCREEN_HEIGHT - 20) {
		if (dmaxy - 1 <= ViewY || dmaxx - 1 <= ViewX) {
			if (dmaxy - 1 > ViewY) {
				ViewY++;
				scroll = TRUE;
			}
			if (dmaxx - 1 > ViewX) {
				ViewX++;
				scroll = TRUE;
			}
		} else {
			ViewX++;
			ViewY++;
			scroll = TRUE;
		}
	}

	if (scroll)
		ScrollInfo._sdir = SDIR_NONE;
}

/**
 * @brief Initialize the FPS meter
 */
void EnableFrameCount()
{
	frameflag = frameflag == 0;
	framestart = GetTickCount();
}

/**
 * @brief Display the current average FPS over 1 sec
 */
static void DrawFPS()
{
	DWORD tc, frames;
	char String[12];
	HDC hdc;

	if (frameflag && bActive) {
		frameend++;
		tc = GetTickCount();
		frames = tc - framestart;
		if (tc - framestart >= 1000) {
			framestart = tc;
			framerate = 1000 * frameend / frames;
			frameend = 0;
		}
		if (framerate > 99)
			framerate = 99;
		wsprintf(String, "%2d", framerate);
		if (!lpDDSPrimary->GetDC(&hdc)) {
			TextOut(hdc, 0, 400, String, strlen(String));
			lpDDSPrimary->ReleaseDC(hdc);
		}
	}
}
#endif

/**
 * @brief Update part of the screen from the back buffer
 * @param dwX Back buffer coordinate
 * @param dwY Back buffer coordinate
 * @param dwWdt Back buffer coordinate
 * @param dwHgt Back buffer coordinate
 */
static void DoBlitScreen(DWORD dwX, DWORD dwY, DWORD dwWdt, DWORD dwHgt)
{
	int nSrcOff, nDstOff, nSrcWdt, nDstWdt;
	DWORD dwTicks;
	HRESULT hDDVal;
	RECT SrcRect;

	assert(!(dwX & 3));
	assert(!(dwWdt & 3));

	if (lpDDSBackBuf != NULL) {
		SrcRect.left = dwX + SCREEN_X;
		SrcRect.top = dwY + SCREEN_Y;
		SrcRect.right = SrcRect.left + dwWdt - 1;
		SrcRect.bottom = SrcRect.top + dwHgt - 1;
		assert(! gpBuffer);
		dwTicks = GetTickCount();
		while (1) {
			hDDVal = lpDDSPrimary->BltFast(dwX, dwY, lpDDSBackBuf, &SrcRect, DDBLTFAST_WAIT);
			if (hDDVal == DD_OK) {
				break;
			}
			if (dwTicks - GetTickCount() > 5000) {
				break;
			}
			Sleep(1);
			if (hDDVal == DDERR_SURFACELOST) {
				return;
			}
			if (hDDVal != DDERR_WASSTILLDRAWING && hDDVal != DDERR_SURFACEBUSY) {
				break;
			}
		}
		if (hDDVal != DDERR_SURFACELOST
		    && hDDVal != DDERR_WASSTILLDRAWING
		    && hDDVal != DDERR_SURFACEBUSY
		    && hDDVal != DD_OK) {
			DDErrMsg(hDDVal, SCRL_LINE(3596), SCRL_FILE);
		}
	} else {
		nSrcOff = SCREENXY(dwX, dwY);
		nDstOff = dwX * (SCREEN_BPP / 8) + dwY * sgDDSD.lPitch;
		nSrcWdt = BUFFER_WIDTH - dwWdt;
		nDstWdt = sgDDSD.lPitch - dwWdt * (SCREEN_BPP / 8);
		dwWdt >>= 2;

		lock_buf(6);

		assert(gpBuffer);

#if defined(USE_ASM) && !defined(RGBMODE)
		__asm {
			mov		esi, gpBuffer
			mov		edi, sgDDSD.lpSurface
			add		esi, nSrcOff
			add		edi, nDstOff
			mov		eax, nSrcWdt
			mov		ebx, nDstWdt
			mov		edx, dwHgt
		blitline:
			mov		ecx, dwWdt
			rep movsd
			add		esi, eax
			add		edi, ebx
			dec		edx
			jnz		blitline
		}
#else
		int wdt, hgt;
		BYTE *src, *dst;

		src = &gpBuffer[nSrcOff];
		dst = (BYTE *)sgDDSD.lpSurface + nDstOff;

		for (hgt = 0; hgt < dwHgt; hgt++, src += nSrcWdt, dst += nDstWdt) {
			for (wdt = 0; wdt < 4 * dwWdt; wdt++) {
#ifndef RGBMODE
				*dst++ = *src++;
#else
				PALETTEENTRY pal = sgCurr[*src++];
				dst[0] = pal.peBlue;
				dst[1] = pal.peGreen;
				dst[2] = pal.peRed;
				dst += 4;
#endif
			}
		}
#endif

		unlock_buf(6);
	}
}

/**
 * @brief Check render pipeline and blit individual screen parts
 * @param dwHgt Section of screen to update from top to bottom
 * @param draw_desc Render info box
 * @param draw_hp Render health bar
 * @param draw_mana Render mana bar
 * @param draw_sbar Render belt
 * @param draw_btn Render panel buttons
 */
static void DrawMain(int dwHgt, BOOL draw_desc, BOOL draw_hp, BOOL draw_mana, BOOL draw_sbar, BOOL draw_btn)
{
	int ysize;
	DWORD dwTicks;
	BOOL retry;
	HRESULT hDDVal;

	ysize = dwHgt;

	if (!bActive || lpDDSPrimary == NULL) {
		return;
	}

	if (lpDDSPrimary->IsLost() == DDERR_SURFACELOST) {
		if (lpDDSPrimary->Restore() != DD_OK) {
			return;
		}
		ResetPal();
		ysize = SCREEN_HEIGHT;
	}

	if (lpDDSBackBuf == NULL) {
		retry = TRUE;
		dwTicks = GetTickCount();
		while (1) {
			sgDDSD.dwSize = sizeof(sgDDSD);
			hDDVal = lpDDSPrimary->Lock(NULL, &sgDDSD, DDLOCK_WRITEONLY | DDLOCK_WAIT, NULL);
			if (hDDVal == DD_OK) {
				break;
			}
			if (dwTicks - GetTickCount() > 5000) {
				break;
			}
			Sleep(1);
			if (hDDVal == DDERR_SURFACELOST) {
				return;
			}
			if (hDDVal != DDERR_WASSTILLDRAWING && hDDVal != DDERR_SURFACEBUSY) {
				if (!retry || hDDVal != DDERR_GENERIC) {
					break;
				}
				retry = FALSE;
				j_dx_reinit();
				ysize = SCREEN_HEIGHT;
				dwTicks = GetTickCount();
			}
		}
		if (hDDVal == DDERR_SURFACELOST
		    || hDDVal == DDERR_WASSTILLDRAWING
		    || hDDVal == DDERR_SURFACEBUSY) {
			return;
		}
		if (hDDVal != DD_OK) {
			DDErrMsg(hDDVal, SCRL_LINE(3707), SCRL_FILE);
		}
	}

	assert(ysize >= 0 && ysize <= 480); // SCREEN_HEIGHT

	if (ysize > 0) {
		DoBlitScreen(0, 0, SCREEN_WIDTH, ysize);
	}
	if (ysize < SCREEN_HEIGHT) {
		if (draw_sbar) {
			DoBlitScreen(PANEL_LEFT + 204, PANEL_TOP + 5, 232, 28);
		}
		if (draw_desc) {
			DoBlitScreen(PANEL_LEFT + 176, PANEL_TOP + 46, 288, 60);
		}
		if (draw_mana) {
			DoBlitScreen(PANEL_LEFT + 460, PANEL_TOP, 88, 72);
			DoBlitScreen(PANEL_LEFT + 564, PANEL_TOP + 64, 56, 56);
		}
		if (draw_hp) {
			DoBlitScreen(PANEL_LEFT + 96, PANEL_TOP, 88, 72);
		}
		if (draw_btn) {
			DoBlitScreen(PANEL_LEFT + 8, PANEL_TOP + 5, 72, 119);
			DoBlitScreen(PANEL_LEFT + 556, PANEL_TOP + 5, 72, 48);
			if (gbMaxPlayers > 1) {
				DoBlitScreen(PANEL_LEFT + 84, PANEL_TOP + 91, 36, 32);
				DoBlitScreen(PANEL_LEFT + 524, PANEL_TOP + 91, 36, 32);
			}
		}
		if (sgdwOldWdt != 0) {
			DoBlitScreen(sgdwOldX, sgdwOldY, sgdwOldWdt, sgdwOldHgt);
		}
		if (sgdwCursWdt != 0) {
			DoBlitScreen(sgdwCursX, sgdwCursY, sgdwCursWdt, sgdwCursHgt);
		}
	}

	if (lpDDSBackBuf == NULL) {
		hDDVal = lpDDSPrimary->Unlock(NULL);
		if (hDDVal != DDERR_SURFACELOST && hDDVal != DD_OK) {
			DDErrMsg(hDDVal, SCRL_LINE(3779), SCRL_FILE);
		}
	}

#ifdef _DEBUG
	DrawFPS();
#endif
}

#if VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
// Filler: scrollrt_draw_game_screen only matches when the code before it uses ten more of the numbers VC4.2
// counts through the whole file (see monster_unused). Nothing calls this, so the linker drops it.
void scrollrt_unused()
{
	int i, j;

	for (j = 0; j < MAXDUNY; j++) {
		for (i = 0; i < MAXDUNX; i++)
			dFlags[i][j] = 0;
	}
	for (j = 0; j < MAXDUNY; j++) {
		for (i = 0; i < MAXDUNX; i++)
			dFlags[i][j] = 0;
	}
}
#endif

/**
 * @brief Redraw screen
 * @param draw_cursor
 */
void scrollrt_draw_game_screen(BOOL draw_cursor)
{
	int hgt;

	if (force_redraw == 255) {
		force_redraw = 0;
		hgt = SCREEN_HEIGHT;
	} else {
		hgt = 0;
	}

	if (draw_cursor) {
		lock_buf(0);
		scrollrt_draw_cursor_item();
		unlock_buf(0);
	}

	DrawMain(hgt, FALSE, FALSE, FALSE, FALSE, FALSE);

	if (draw_cursor) {
		lock_buf(0);
		scrollrt_draw_cursor_back_buffer();
		unlock_buf(0);
	}
}

/**
 * @brief Render the game
 */
void DrawAndBlit()
{
	BOOL ddsdesc;
	int hgt;
	BOOL ctrlPan;

	if (!gbRunGame) {
		return;
	}

	if (force_redraw == 255) {
		drawhpflag = TRUE;
		drawmanaflag = TRUE;
		drawbtnflag = TRUE;
		drawsbarflag = TRUE;
		ddsdesc = FALSE;
		ctrlPan = TRUE;
		hgt = SCREEN_HEIGHT;
	} else if (force_redraw == 1) {
		ddsdesc = TRUE;
		ctrlPan = FALSE;
		hgt = VIEWPORT_HEIGHT;
	} else {
		return;
	}

	force_redraw = 0;

	lock_buf(0);
	if (leveltype != DTYPE_TOWN) {
		DrawView(ViewX, ViewY);
	} else {
		T_DrawView(ViewX, ViewY);
	}
	if (ctrlPan) {
		DrawCtrlPan();
	}
	if (drawhpflag) {
		UpdateLifeFlask();
	}
	if (drawmanaflag) {
		UpdateManaFlask();
	}
	if (drawbtnflag) {
		DrawCtrlBtns();
	}
	if (drawsbarflag) {
		DrawInvBelt();
	}
	if (talkflag) {
		DrawTalkPan();
		hgt = SCREEN_HEIGHT;
	}
	scrollrt_draw_cursor_item();
	unlock_buf(0);

	DrawMain(hgt, ddsdesc, drawhpflag, drawmanaflag, drawsbarflag, drawbtnflag);

	lock_buf(0);
	scrollrt_draw_cursor_back_buffer();
	unlock_buf(0);

	drawhpflag = FALSE;
	drawmanaflag = FALSE;
	drawbtnflag = FALSE;
	drawsbarflag = FALSE;
}
