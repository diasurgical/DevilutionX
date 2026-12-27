/**
 * @file cursor.h
 *
 * Interface of cursor tracking functionality.
 */
#ifndef __CURSOR_H__
#define __CURSOR_H__

// Named for their place in the .bss order
#define pcursmonst gpcursmonst
#define pcursinvitem gPcursinvitem
#define pcursitem sgpcursitem
#define pcurstemp g_pcurstemp
#define pcurs sgPcurs

extern int cursW;
extern int cursH;
extern int pcursmonst;
#if VERSION == 100
PAD_NAMES(cursor_icursW28, 0, 0, 1, d)
#endif
extern int icursW28;
#if VERSION == 100
PAD_NAMES(cursor_icursH28, 0, 0, 0, 3)
#endif
extern int icursH28;
extern BYTE *pCursCels;
#ifdef HELLFIRE
extern BYTE *pCursCels2;
#endif
extern int icursH;
extern char pcursinvitem;
extern int icursW;
extern char pcursitem;
extern char pcursobj;
extern char pcursplr;
#if VERSION == 100
PAD_NAMES(cursor_cursmx, 0, 0, 1, b)
#endif
extern int cursmx;
extern int cursmy;
extern int pcurs;

void InitCursor();
void FreeCursor();
void SetICursor(int i);
void SetCursor_(int i);
void NewCursor(int i);
void InitLevelCursor();
void CheckCursMove();

/* rdata */
#if VERSION == 100
PAD_NAMES(cursor_InvItemWidth, 0, 0, 1, 9)
#endif
extern const int InvItemWidth[];
#if VERSION == 100
#ifdef PAD_MISSILES
PAD_NAMES(cursor_InvItemHeight, 0, 0, 0, f)
#else
PAD_NAMES(cursor_InvItemHeight, 0, 0, 1, 3)
#endif
#endif
extern const int InvItemHeight[];

#endif /* __CURSOR_H__ */
