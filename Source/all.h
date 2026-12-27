/**
 * @file all.h
 *
 * Include all application headers.
 */
#ifndef __ALL_H__
#define __ALL_H__

#ifdef PAD_PRE
#include "padpre.h"
#endif
#include "../types.h"

#ifdef __cplusplus
extern "C" {
#endif
#include "appfat.h"
#include "automap.h"
#include "capture.h"
#include "codec.h"
#include "control.h"
#ifndef PAD_CURSOR_LATE
#include "cursor.h"
#endif
#include "dead.h"
#include "debug.h"
#include "diablo.h"
#include "doom.h"
#include "drlg_l1.h"
#ifdef PAD_CURSOR_LATE
#include "cursor.h"
#endif
#include "drlg_l2.h"
#include "drlg_l3.h"
#include "drlg_l4.h"
#include "dthread.h"
#include "dx.h"
#include "effects.h"
#include "encrypt.h"
#include "engine.h"
#include "error.h"
#include "fault.h"
#include "gamemenu.h"
#include "gendung.h"
#include "gmenu.h"
#include "help.h"
#include "init.h"
#include "interfac.h"
#include "inv.h"
#include "itemdat.h"
#include "items.h"
#include "lighting.h"
#include "loadsave.h"
#include "logging.h"
#include "mainmenu.h"
#include "minitext.h"
#include "misdat.h"
#ifdef PAD_PLAYER_FIRST
#include "player.h"
#endif
#ifndef PAD_MISSILES_LATE
#include "missiles.h"
#else
PAD_NAMES(all_missiles, 0, 4, 0, 7)
#endif
#include "monstdat.h"
#if !defined(PAD_MONSTER_LATE) && !defined(PAD_MONSTER_LAST)
#include "monster.h"
#endif
#include "movie.h"
#include "mpqapi.h"
#include "msg.h"
#include "msgcmd.h"
#include "multi.h"
#include "nthread.h"
#if VERSION == 100
PAD_NAMES(all_objdat, 0, 0, 0, 3)
#elif VERSION == 107 && !defined(PAD_NOGAP)
PAD_NAMES(all_objdat, 0, 0, d, 0)
#elif defined(PAD_PLAYER_GAP)
PAD_NAMES(all_objdat, 0, 3, 2, 1)
#endif
#include "objdat.h"
#ifdef PAD_MONSTER_LATE
#include "monster.h"
#endif
#include "objects.h"
#include "pack.h"
#include "palette.h"
#include "path.h"
#ifdef PAD_PLAYER_GAP
PAD_NAMES(all_player, 0, 0, 5, 1)
#endif
#include "pfile.h"
#ifndef PAD_MONSTER_LAST
#include "player.h"
#endif
#include "plrmsg.h"
#include "portal.h"
#ifdef PAD_MONSTER_LAST
#include "player.h"
#include "monster.h"
#endif
#ifdef PAD_MISSILES_LATE
PAD_NAMES(all_quests, 0, e, 1, 9)
#include "missiles.h"
#endif
#include "quests.h"
#include "restrict.h"
#include "scrollrt.h"
#include "setmaps.h"
#include "sha.h"
#include "sound.h"
#include "spelldat.h"
#include "spells.h"
#include "stores.h"
#include "sync.h"
#include "textdat.h" // check file name
#include "themes.h"
#include "tmsg.h"
#include "town.h"
#include "towners.h"
#include "track.h"
#include "trigs.h"
#include "wave.h"
#include "render.h" // linked last, likely .s/.asm
#ifdef __cplusplus
}
#endif

#if HELLFIRE >= 101
PAD_NAMES(all, 0, 0, 6, 8)
#endif

#endif /* __ALL_H__ */
