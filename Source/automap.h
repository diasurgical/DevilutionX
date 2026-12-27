/**
 * @file automap.h
 *
 * Interface of the in-game map overlay.
 */
#ifndef __AUTOMAP_H__
#define __AUTOMAP_H__

// Named for their place in the .bss order
#define AutoMapX automapX
#define AutoMapY automapY
#define AmShiftTab sgAmShifttab
#define AutoMapScale autoMapScale
#define AutoMapXOfs AutoMapXofs
#define AutoMapYOfs AutoMapYofs
#define AmLine64 Amline64
#define AmLine32 Amline32
#define AmLine16 Amline16
#define AmLine8 Amline8
#define AmLine4 Amline4

extern BOOL automapflag;
extern BOOLEAN automapview[DMAXX][DMAXY];
extern int AutoMapScale;

void InitAutomapOnce();
void InitAutomap();
void StartAutomap();
void AutomapUp();
void AutomapDown();
void AutomapLeft();
void AutomapRight();
void AutomapZoomIn();
void AutomapZoomOut();
#if VERSION == 100
#ifdef PAD_MONSTER
// MAI_SnotSpil needs setpc_x declared before setpc_w.
extern int setpc_x;
#else
// AddPedistal and AddSCambBook need setpc_w declared ahead of DrawAutomap.
extern int setpc_w;
#endif
#endif
void DrawAutomap();
void SetAutomapView(int x, int y);
void AutomapZoomReset();

#endif /* __AUTOMAP_H__ */
