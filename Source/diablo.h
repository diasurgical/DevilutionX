/**
 * @file diablo.h
 *
 * Interface of the main game initialization functions.
 */
#ifndef __DIABLO_H__
#define __DIABLO_H__

#if VERSION < 105
// The names before 1.05 (their place in the .bss order)
#define gbLoadGame gbLoad
#define cineflag cinemode
#endif

extern HWND ghMainWnd;
#if defined(PAD_LOADSAVE) && VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(diablo_glSeedTbl, 0, 0, 0, 1)
#endif
extern DWORD glSeedTbl[NUMLEVELS];
#if VERSION == 100
PAD_NAMES(diablo_gnLevelTypeTbl, 0, 0, 0, 1)
#endif
extern int gnLevelTypeTbl[NUMLEVELS];
extern int MouseX;
#if VERSION == 100
PAD_NAMES(diablo_MouseY, 0, 0, 0, c)
#endif
extern int MouseY;
extern BOOL gbRunGame;
extern BOOL gbRunGameResult;
extern BOOL svgamode;
extern BOOL gbProcessPlayers;
extern BOOL gbLoadGame;
extern HINSTANCE ghInst;
extern int DebugMonsters[10];
extern BOOLEAN cineflag;
extern int force_redraw;
extern BOOL visiondebug;
/** unused */
extern BOOL light4flag;
extern BOOL leveldebug;
extern BOOL monstdebug;
/** unused */
extern int debugmonsttypes;
#if VERSION == 100
// for CheckQuests
extern QuestStruct quests[MAXQUESTS];
#endif
extern int PauseMode;
#ifdef HELLFIRE
extern BOOLEAN UseTheoQuest;
extern BOOLEAN UseCowFarmer;
extern BOOLEAN UseNestArt;
extern BOOLEAN UseBardTest;
#if HELLFIRE >= 101
extern BOOLEAN UseBarbarianTest;
#endif
extern BOOLEAN UseMultiTest;
#endif
extern BYTE sgbMouseDown;

void FreeGameMem();
BOOL StartGame(BOOL bNewGame, BOOL bSinglePlayer);
int APIENTRY WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow);
BOOL PressEscKey();
LRESULT CALLBACK DisableInputWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK GM_Game(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
void LoadGameLevel(BOOL firstflag, int lvldir);
void game_loop(BOOL bStartup);
void diablo_color_cyc_logic();
#if VERSION > 100 && VERSION < 105
void alloc_plr();
#endif

/* rdata */

extern BOOL fullscreen;
#ifdef _DEBUG
extern int questdebug;
extern int debug_mode_key_w;
extern int debug_mode_key_inverted_v;
extern int debug_mode_dollar_sign;
extern int debug_mode_key_d;
extern int debug_mode_key_i;
extern int dbgplr;
extern int dbgqst;
extern int dbgmon;
extern int frameflag;
extern int frameend;
extern int framerate;
extern int framestart;
#endif
extern BOOL FriendlyMode;

#endif /* __DIABLO_H__ */
