/**
 * @file multi.cpp
 *
 * Implementation of functions for keeping multiplaye games in sync.
 */
#include "all.h"
#include "../3rdParty/Storm/Source/storm.h"
#include "../DiabloUI/diabloui.h"
#if HELLFIRE >= 101
PAD_NAMES(multi, 0, 0, 0, 8)
#endif

/**
 * Specifies the maximum number of players in a game, where 1
 * represents a single player game and 4 represents a multi player game.
 */
BYTE gbMaxPlayers;
#ifdef _DEBUG
DWORD gdwHistTicks;
#endif
BYTE gbActivePlayers;
BOOLEAN gbGameDestroyed;
BOOLEAN gbSelectProvider;
BYTE gbDeltaSender;
BOOLEAN gbSomebodyWonGameKludge;
static int sgnTurnCnt;
static BOOL sgbSentThisCycle;
static DWORD sgdwGameLoops;
WORD sgwPackPlrOffsetTbl[MAX_PLRS];
PkPlayerStruct sgPackPlr[MAX_PLRS];
static BOOLEAN sgbPlayerLeftGameTbl[MAX_PLRS];
DWORD sgdwPlayerLeftReasonTbl[MAX_PLRS];
static BOOLEAN sgbSendDeltaTbl[MAX_PLRS];
_gamedata sgGameInitInfo;
#if VERSION < 103
static BOOLEAN sgbGameJoiner;
#else
static BOOLEAN sgbGameJoiner[MAX_PLRS];
#endif
static BOOLEAN sgbTimeout;
static int sglTimeoutStart;
TBuffer sgLoPriBuf;
TBuffer sgHiPriBuf;
static BOOL sgbNetInited = 0;
#if VERSION >= 108
/** unused */
int multi_unused ZERO;
#endif
#if defined(HELLFIRE) || VERSION >= 105
int player_state[MAX_PLRS] ZERO;
#endif
/**
 * Contains the set of supported event types supported by the multiplayer
 * event handler.
 */
const int event_types[3] = {
	EVENT_TYPE_PLAYER_LEAVE_GAME,
	EVENT_TYPE_PLAYER_CREATE_GAME,
	EVENT_TYPE_PLAYER_MESSAGE
};
char gszGamePass[128];
char gszGameName[128];

#ifdef _DEBUG
void __cdecl dumphist(const char *pszFmt, ...)
{
	static FILE *sgpHistFile = NULL;
	DWORD dwTicks;
	va_list va;

	va_start(va, pszFmt);

	if (sgpHistFile == NULL) {
		sgpHistFile = fopen("c:\\dumphist.txt", "wb");
		if (sgpHistFile == NULL) {
			return;
		}
	}

	dwTicks = GetTickCount();
	fprintf(sgpHistFile, "%4u.%02u  ", (dwTicks - gdwHistTicks) / 1000, (dwTicks - gdwHistTicks) % 1000 / 10);
	vfprintf(sgpHistFile, pszFmt, va);
	fprintf(
	    sgpHistFile,
	    "\r\n          (%d,%d)(%d,%d)(%d,%d)(%d,%d)\r\n",
	    plr[0].plractive,
	    player_state[0],
	    plr[1].plractive,
	    player_state[1],
	    plr[2].plractive,
	    player_state[2],
	    plr[3].plractive,
	    player_state[3]);
	fflush(sgpHistFile);
}
#endif

#if VERSION == 100
PAD_NAMES(multi_buffer_init, 0, 0, 1, 1)
#endif
static void buffer_init(TBuffer *pBuf)
{
	pBuf->dwNextWriteOffset = 0;
	pBuf->bData[0] = 0;
}

// Microsoft VisualC 2-11/net runtime
static int multi_check_pkt_valid(TBuffer *pBuf)
{
	return pBuf->dwNextWriteOffset == 0;
}

static void multi_copy_packet(TBuffer *buf, void *packet, BYTE size)
{
	BYTE *p;

	if (buf->dwNextWriteOffset + size + 2 > 0x1000) {
		return;
	}

	p = &buf->bData[buf->dwNextWriteOffset];
	buf->dwNextWriteOffset += size + 1;
	*p = size;
	p++;
	memcpy(p, packet, size);
	p[size] = 0;
}

static BYTE *multi_recv_packet(TBuffer *pBuf, BYTE *body, DWORD *size)
{
	BYTE *src_ptr;
	BYTE chunk_size;

	if (pBuf->dwNextWriteOffset == 0)
		return body;
	src_ptr = pBuf->bData;
	while (TRUE) {
		chunk_size = *src_ptr;
		if (chunk_size == 0)
			break;
		if (chunk_size > *size)
			break;
		src_ptr++;
		memcpy(body, src_ptr, chunk_size);
		src_ptr += chunk_size;
		body += chunk_size;
		*size -= chunk_size;
	}
	memmove(pBuf->bData, src_ptr, (pBuf->bData - src_ptr) + pBuf->dwNextWriteOffset + 1);
	pBuf->dwNextWriteOffset += (pBuf->bData - src_ptr);
	return body;
}

#if VERSION == 104 && !defined(HELLFIRE)
PAD_NAMES(multi_NetRecvPlrData, 0, 0, 1, a)
#endif
static void NetRecvPlrData(TPkt *pkt)
{
	assert(pkt);
	pkt->hdr.wCheck = 'ip';
	pkt->hdr.px = plr[myplr]._px;
	pkt->hdr.py = plr[myplr]._py;
	pkt->hdr.targx = plr[myplr]._ptargx;
	pkt->hdr.targy = plr[myplr]._ptargy;
	pkt->hdr.php = plr[myplr]._pHitPoints;
	pkt->hdr.pmhp = plr[myplr]._pMaxHP;
	pkt->hdr.bstr = plr[myplr]._pBaseStr;
	pkt->hdr.bmag = plr[myplr]._pBaseMag;
	pkt->hdr.bdex = plr[myplr]._pBaseDex;
}

void multi_msg_add(BYTE *pbMsg, BYTE bLen)
{
	if (pbMsg && bLen) {
		tmsg_add(pbMsg, bLen);
	}
}

static void multi_send_packet(void *packet, BYTE dwSize)
{
	TPkt pkt;

	assert(sgbNetInited);
	assert(packet);
	assert(dwSize);
	assert(dwSize <= gdwNormalMsgSize - sizeof(TPktHdr));
	NetRecvPlrData(&pkt);
	pkt.hdr.wLen = dwSize + sizeof(pkt.hdr);
	memcpy(pkt.body, packet, dwSize);
	if (!SNetSendMessage(myplr, &pkt.hdr, pkt.hdr.wLen))
		nthread_terminate_game("SNetSendMessage0");
}

void NetSendLoPri(BYTE *pbMsg, BYTE bLen)
{
	assert(sgbNetInited);
	assert(bLen <= gdwNormalMsgSize - sizeof(TPktHdr));
	if (pbMsg && bLen) {
		multi_copy_packet(&sgLoPriBuf, pbMsg, bLen);
		multi_send_packet(pbMsg, bLen);
	}
}

void NetSendHiPri(BYTE *pbMsg, BYTE bLen)
{
	BYTE *hipri_body;
	BYTE *lowpri_body;
	DWORD len;
	TPkt pkt;
	DWORD size;

	assert(sgbNetInited);
	assert(bLen <= gdwNormalMsgSize - sizeof(TPktHdr));
	if (pbMsg && bLen) {
		multi_copy_packet(&sgHiPriBuf, pbMsg, bLen);
		multi_send_packet(pbMsg, bLen);
		assert((DWORD)myplr < MAX_PLRS);
	}
	if (!sgbSentThisCycle) {
		sgbSentThisCycle = TRUE;
		NetRecvPlrData(&pkt);
		size = gdwNormalMsgSize - sizeof(TPktHdr);
		hipri_body = multi_recv_packet(&sgHiPriBuf, pkt.body, &size);
		lowpri_body = multi_recv_packet(&sgLoPriBuf, hipri_body, &size);
		size = sync_all_monsters(lowpri_body, size);
		len = gdwNormalMsgSize - size;
		pkt.hdr.wLen = len;
		if (!SNetSendMessage(-2, &pkt.hdr, len))
			nthread_terminate_game("SNetSendMessage");
	}
}

void multi_send_msg_packet(int pmask, BYTE *src, BYTE len)
{
	DWORD v, p, t;
	TPkt pkt;

	assert(sgbNetInited);
	assert(src);
	assert(len);
	NetRecvPlrData(&pkt);
	t = len + sizeof(pkt.hdr);
	assert(t < gdwNormalMsgSize);
	pkt.hdr.wLen = t;
	memcpy(pkt.body, src, len);
	for (v = 1, p = 0; p < MAX_PLRS; p++, v <<= 1) {
		if (v & pmask) {
			if (!SNetSendMessage(p, &pkt.hdr, t) && DERROR() != STORM_ERROR_INVALID_PLAYER) {
				nthread_terminate_game("SNetSendMessage");
				return;
			}
		}
	}
}

static void multi_mon_seeds()
{
	DWORD l;
	int i;

	sgdwGameLoops++;
	l = _rotr(sgdwGameLoops, 8);
	// BUGFIX: the monster AI seed is updated each logic tick for all monsters, even dead or non-existent ones.
	for (i = 0; i < MAXMONSTERS; i++)
		monster[i]._mAISeed = l + i;
}

static void multi_handle_turn_upper_bit(int pnum)
{
	int i;

	for (i = 0; i < MAX_PLRS; i++) {
#if VERSION < 103
		if (player_state[i] == 1 && i != pnum)
#else
		if (player_state[i] & PS_CONNECTED && i != pnum)
#endif
			break;
	}

	if (myplr == i) {
		sgbSendDeltaTbl[pnum] = TRUE;
	} else if (myplr == pnum) {
		gbDeltaSender = i;
	}
}

static void multi_parse_turn(int pnum, DWORD turn)
{
	if (turn >> 31)
		multi_handle_turn_upper_bit(pnum);
	turn &= 0x7FFFFFFF;
	if (sgnTurnCnt < gdwTurnsInTransit + turn) {
		if (turn >= 0x7FFFFFFF)
			turn &= 0xFFFF;
		sgnTurnCnt = gdwTurnsInTransit + turn;
		turn *= 4;
		sgdwGameLoops = turn * gbGameLoopsPerPacket;
	}
}

void multi_msg_countdown()
{
	int i;

	for (i = 0; i < MAX_PLRS; i++) {
#if VERSION < 103
		switch (player_state[i]) {
		case 0:
			break;
		case 1:
			assert(glpMsgTbl[i]);
			assert(gdwMsgLenTbl[i] == sizeof(DWORD));
			if (gdwMsgLenTbl[i] == 4)
				multi_parse_turn(i, *(DWORD *)glpMsgTbl[i]);
			break;
		case 2:
			app_fatal("SNET_PS_WAITING");
			break;
		case 3:
			app_fatal("SNET_PS_NOTRESPONDING");
			break;
		default:
			app_fatal("SNET_PS_UNKNOWN");
			break;
		}
#else
		if (player_state[i] & PS_TURN_ARRIVED) {
			assert(glpMsgTbl[i]);
			assert(gdwMsgLenTbl[i] == sizeof(DWORD));
			if (gdwMsgLenTbl[i] == 4)
				multi_parse_turn(i, *(DWORD *)glpMsgTbl[i]);
		}
#endif
	}
}

static void multi_player_left_msg(int pnum, int left)
{
	const char *pszFmt;

	if (plr[pnum].plractive) {
		RemovePlrFromMap(pnum);
		RemovePortalMissile(pnum);
		DeactivatePortal(pnum);
		delta_close_portal(pnum);
		RemovePlrMissiles(pnum);
		if (left) {
			pszFmt = "Player '%s' just left the game";
			switch (sgdwPlayerLeftReasonTbl[pnum]) {
			case LEAVE_DROP:
				pszFmt = "Player '%s' dropped due to timeout";
				break;
			case LEAVE_ENDING:
				pszFmt = "Player '%s' killed Diablo and left the game!";
				gbSomebodyWonGameKludge = TRUE;
				break;
			}
			EventPlrMsg(pszFmt, plr[pnum]._pName);
		}
		plr[pnum].plractive = FALSE;
		plr[pnum]._pName[0] = '\0';
		gbActivePlayers--;
	}
}

#if VERSION == 104 && !defined(HELLFIRE)
PAD_NAMES(multi_multi_clear_left_tbl, 0, 0, 0, b)
#endif
static void multi_clear_left_tbl()
{
	int i;

	for (i = 0; i < MAX_PLRS; i++) {
		if (sgbPlayerLeftGameTbl[i]) {
			if (gbBufferMsgs == 1)
				msg_send_drop_pkt(i, sgdwPlayerLeftReasonTbl[i]);
			else
				multi_player_left_msg(i, 1);

			sgbPlayerLeftGameTbl[i] = FALSE;
			sgdwPlayerLeftReasonTbl[i] = 0;
		}
	}
}

#if VERSION == 100
PAD_NAMES(multi_multi_player_left, 0, 0, 1, 1)
#endif
void multi_player_left(int pnum, int reason)
{
	sgbPlayerLeftGameTbl[pnum] = TRUE;
	sgdwPlayerLeftReasonTbl[pnum] = reason;
	multi_clear_left_tbl();
}

void multi_net_ping()
{
	sgbTimeout = TRUE;
	sglTimeoutStart = GetTickCount();
}

#if VERSION < 103
static void multi_check_drop_player(BOOL bTimeout)
{
	int i, nState;

	for (i = 0; i < MAX_PLRS; i++) {
		nState = player_state[i];
		if (nState != 0 && nState != 1 && (nState != SNET_PS_WAITING || bTimeout)) {
			SNetDropPlayer(i, LEAVE_DROP);
		}
	}
}
#else
static void multi_check_drop_player()
{
	int i;

	for (i = 0; i < MAX_PLRS; i++) {
		if (!(player_state[i] & PS_ACTIVE) && player_state[i] & PS_CONNECTED) {
			SNetDropPlayer(i, LEAVE_DROP);
		}
	}
}
#endif

static void multi_begin_timeout()
{
	int nState, nLowestActive, nLowestPlayer, i;
	BYTE bGroupPlayers, bGroupCount;
	int nTicks;
#if VERSION < 103
	BOOL bTimeout;
#endif

	if (!sgbTimeout) {
		return;
	}
#ifdef _DEBUG
	if (debug_mode_key_i) {
		return;
	}
#endif

	nTicks = GetTickCount() - sglTimeoutStart;
	if (nTicks > 20000) {
		gbRunGame = FALSE;
		return;
	}
	if (nTicks < 10000) {
		return;
	}

#if VERSION < 103
	bTimeout = nTicks >= 15000;
	nLowestActive = -1;
	nLowestPlayer = -1;
	bGroupPlayers = 0;
	bGroupCount = 0;
	for (i = 0; i < MAX_PLRS; i++) {
		nState = player_state[i];
		if (nState != 0) {
			if (nLowestPlayer == -1) {
				nLowestPlayer = i;
			}
			if (nState == SNET_PS_NOTRESPONDING) {
				bGroupCount++;
			} else if (nState == SNET_PS_WAITING && bTimeout) {
				bGroupCount++;
			} else {
				bGroupPlayers++;
				if (nLowestActive == -1) {
					nLowestActive = i;
				}
			}
		}
	}
#else
	nLowestActive = -1;
	nLowestPlayer = -1;
	bGroupPlayers = 0;
	bGroupCount = 0;
	for (i = 0; i < MAX_PLRS; i++) {
		nState = player_state[i];
		if (nState & PS_CONNECTED) {
			if (nLowestPlayer == -1) {
				nLowestPlayer = i;
			}
			if (nState & PS_ACTIVE) {
				bGroupPlayers++;
				if (nLowestActive == -1) {
					nLowestActive = i;
				}
			} else {
				bGroupCount++;
			}
		}
	}
#endif

	assert(bGroupPlayers);
	assert(nLowestActive != -1);
	assert(nLowestPlayer != -1);

#ifdef _DEBUG
	dumphist(
	    "(%d) grp:%d ngrp:%d lowp:%d lowa:%d",
	    myplr,
	    bGroupPlayers,
	    bGroupCount,
	    nLowestPlayer,
	    nLowestActive);
#endif

	if (bGroupPlayers < bGroupCount) {
		gbGameDestroyed = TRUE;
	} else if (bGroupPlayers == bGroupCount) {
		if (nLowestPlayer != nLowestActive) {
			gbGameDestroyed = TRUE;
		} else if (nLowestActive == myplr) {
#if VERSION < 103
			multi_check_drop_player(bTimeout);
#else
			multi_check_drop_player();
#endif
		}
	} else if (nLowestActive == myplr) {
#if VERSION < 103
		multi_check_drop_player(bTimeout);
#else
		multi_check_drop_player();
#endif
	}
}

/**
 * @return Always true for singleplayer
 */
int multi_handle_delta()
{
	int i;
	BOOL received;

	assert(sgbNetInited);
	if (gbGameDestroyed) {
		gbRunGame = FALSE;
		return FALSE;
	}

	for (i = 0; i < MAX_PLRS; i++) {
		if (sgbSendDeltaTbl[i]) {
			sgbSendDeltaTbl[i] = FALSE;
			DeltaExportData(i);
		}
	}

	sgnTurnCnt = nthread_send_and_recv_turn(sgnTurnCnt, 1);
	if (!nthread_recv_turns(&received)) {
		multi_begin_timeout();
		return FALSE;
	}

	sgbTimeout = FALSE;
	if (received) {
		if (!sgbSentThisCycle) {
			NetSendHiPri(0, 0);
			sgbSentThisCycle = FALSE;
		} else {
			sgbSentThisCycle = FALSE;
			if (!multi_check_pkt_valid(&sgHiPriBuf))
				NetSendHiPri(0, 0);
		}
	}
	multi_mon_seeds();

	return TRUE;
}

static void multi_handle_all_packets(DWORD pnum, BYTE *pData, int nSize)
{
	int nLen;

	while (nSize != 0) {
		nLen = ParseCmd(pnum, (TCmd *)pData);
#if VERSION >= 104
		if (nLen == 0) {
			break;
		}
#endif
		pData += nLen;
		nSize -= nLen;
	}
}

#if VERSION == 104 && !defined(HELLFIRE)
PAD_NAMES(multi_multi_process_tmsgs, 0, 0, 1, 3)
#endif
static void multi_process_tmsgs()
{
	int cnt;
	TPkt pkt;

	while (cnt = tmsg_get((BYTE *)&pkt, 512)) {
		multi_handle_all_packets(myplr, (BYTE *)&pkt, cnt);
	}
}

void multi_process_network_packets()
{
	int dx, dy;
	TPktHdr *pkt;
	DWORD dwMsgSize;
	DWORD dwID;
	BOOL cond;
	char *data;

	multi_clear_left_tbl();
	multi_process_tmsgs();
	while (SNetReceiveMessage((int *)&dwID, &data, (int *)&dwMsgSize)) {
#if VERSION > 100
		dwRecCount++;
#endif
		multi_clear_left_tbl();
		pkt = (TPktHdr *)data;
		if (dwMsgSize < sizeof(TPktHdr))
			continue;
		if (dwID >= MAX_PLRS)
			continue;
		if (pkt->wCheck != 'ip')
			continue;
		if (pkt->wLen != dwMsgSize)
			continue;
		plr[dwID]._pownerx = pkt->px;
		plr[dwID]._pownery = pkt->py;
		if (dwID != myplr) {
			// ASSERT: gbBufferMsgs != BUFFER_PROCESS (2)
			plr[dwID]._pHitPoints = pkt->php;
			plr[dwID]._pMaxHP = pkt->pmhp;
#if VERSION < 105
			plr[dwID]._pBaseStr = pkt->bstr;
			plr[dwID]._pBaseMag = pkt->bmag;
			plr[dwID]._pBaseDex = pkt->bdex;
			if (gbBufferMsgs != 1 && plr[dwID].plractive && plr[dwID]._pHitPoints != 0) {
#else
			cond = gbBufferMsgs == 1;
			plr[dwID]._pBaseStr = pkt->bstr;
			plr[dwID]._pBaseMag = pkt->bmag;
			plr[dwID]._pBaseDex = pkt->bdex;
			if (!cond && plr[dwID].plractive && plr[dwID]._pHitPoints != 0) {
#endif
				if (currlevel == plr[dwID].plrlevel && !plr[dwID]._pLvlChanging) {
					dx = abs(plr[dwID]._px - pkt->px);
					dy = abs(plr[dwID]._py - pkt->py);
					if ((dx > 3 || dy > 3) && dPlayer[pkt->px][pkt->py] == 0) {
						FixPlrWalkTags(dwID);
						plr[dwID]._poldx = plr[dwID]._px;
						plr[dwID]._poldy = plr[dwID]._py;
						FixPlrWalkTags(dwID);
						plr[dwID]._px = pkt->px;
						plr[dwID]._py = pkt->py;
						plr[dwID]._pfutx = pkt->px;
						plr[dwID]._pfuty = pkt->py;
						dPlayer[plr[dwID]._px][plr[dwID]._py] = dwID + 1;
					}
					dx = abs(plr[dwID]._pfutx - plr[dwID]._px);
					dy = abs(plr[dwID]._pfuty - plr[dwID]._py);
					if (dx > 1 || dy > 1) {
						plr[dwID]._pfutx = plr[dwID]._px;
						plr[dwID]._pfuty = plr[dwID]._py;
					}
					MakePlrPath(dwID, pkt->targx, pkt->targy, TRUE);
				} else {
					plr[dwID]._px = pkt->px;
					plr[dwID]._py = pkt->py;
					plr[dwID]._pfutx = pkt->px;
					plr[dwID]._pfuty = pkt->py;
					plr[dwID]._ptargx = pkt->targx;
					plr[dwID]._ptargy = pkt->targy;
				}
			}
		}
		multi_handle_all_packets(dwID, (BYTE *)(pkt + 1), dwMsgSize - sizeof(TPktHdr));
	}
	if (DERROR() != STORM_ERROR_NO_MESSAGES_WAITING)
		nthread_terminate_game("SNetReceiveMsg");
}

#if VERSION == 100
PAD_NAMES(multi_multi_send_zero_packet, 0, 0, 0, 9)
#endif
void multi_send_zero_packet(int pnum, BYTE bCmd, BYTE *pbSrc, DWORD dwLen)
{
	DWORD dwOffset, dwBody, dwMsg;
	TPkt pkt;
	TCmdPlrInfoHdr *p;

	assert(pnum != myplr);
	assert(pbSrc);
	assert(dwLen <= 0x0ffff);

	dwOffset = 0;

	while (dwLen != 0) {
		pkt.hdr.wCheck = 'ip';
		pkt.hdr.px = 0;
		pkt.hdr.py = 0;
		pkt.hdr.targx = 0;
		pkt.hdr.targy = 0;
		pkt.hdr.php = 0;
		pkt.hdr.pmhp = 0;
		pkt.hdr.bstr = 0;
		pkt.hdr.bmag = 0;
		pkt.hdr.bdex = 0;
		p = (TCmdPlrInfoHdr *)pkt.body;
		p->bCmd = bCmd;
		p->wOffset = dwOffset;
		dwBody = gdwLargestMsgSize - sizeof(pkt.hdr) - sizeof(*p);
		dwBody = min(dwLen, dwBody);
		assert(dwBody <= 0x0ffff);
		p->wBytes = dwBody;
		memcpy(&pkt.body[sizeof(*p)], pbSrc, p->wBytes);
		dwMsg = sizeof(pkt.hdr);
		dwMsg += sizeof(*p);
		dwMsg += p->wBytes;
		pkt.hdr.wLen = dwMsg;
		if (!SNetSendMessage(pnum, &pkt, dwMsg)) {
			nthread_terminate_game("SNetSendMessage2");
			return;
		}
#if 0
		if((DWORD)pnum >= MAX_PLRS) {
			if(myplr != 0) {
				debug_plr_tbl[0]++;
			}
			if(myplr != 1) {
				debug_plr_tbl[1]++;
			}
			if(myplr != 2) {
				debug_plr_tbl[2]++;
			}
			if(myplr != 3) {
				debug_plr_tbl[3]++;
			}
		} else {
			debug_plr_tbl[pnum]++;
		}
#endif
		pbSrc += p->wBytes;
		dwLen -= p->wBytes;
		dwOffset += p->wBytes;
	}
}

#if VERSION < 103
void multi_send_pinfo(int pnum, char cmd)
#else
static void multi_send_pinfo(int pnum, char cmd)
#endif
{
	PkPlayerStruct pkplr;

#if VERSION < 107
	PackPlayer(&pkplr, myplr);
#else
	PackPlayer(&pkplr, myplr, TRUE);
#endif
#if VERSION < 103
	multi_send_zero_packet(pnum, cmd, (BYTE *)&pkplr, sizeof(pkplr));
#else
	dthread_send_delta(pnum, cmd, &pkplr, sizeof(pkplr));
#endif
}

static int InitLevelType(int l)
{
	if (l == 0)
		return DTYPE_TOWN;
	if (l >= 1 && l <= 4)
		return DTYPE_CATHEDRAL;
	if (l >= 5 && l <= 8)
		return DTYPE_CATACOMBS;
	if (l >= 9 && l <= 12)
		return DTYPE_CAVES;

#ifdef HELLFIRE
	if (l >= 13 && l <= 16)
		return DTYPE_HELL;
	if (l >= 21 && l <= 24)
		return DTYPE_CATHEDRAL; // Crypt
	if (l >= 17 && l <= 20)
		return DTYPE_CAVES; // Hive

	return DTYPE_CATHEDRAL;
#else
	return DTYPE_HELL;
#endif
}

static void SetupLocalCoords()
{
	int x, y;

	if (!leveldebug || gbMaxPlayers > 1) {
		currlevel = 0;
		leveltype = DTYPE_TOWN;
		setlevel = FALSE;
	}
	x = 75;
	y = 68;
#ifdef _DEBUG
	if (debug_mode_key_inverted_v || debug_mode_key_d) {
		x = 49;
		y = 23;
	}
#endif
	x += plrxoff[myplr];
	y += plryoff[myplr];
	plr[myplr]._px = x;
	plr[myplr]._py = y;
	plr[myplr]._pfutx = x;
	plr[myplr]._pfuty = y;
	plr[myplr]._ptargx = x;
	plr[myplr]._ptargy = y;
	plr[myplr].plrlevel = currlevel;
	plr[myplr]._pLvlChanging = TRUE;
	plr[myplr].pLvlLoad = 0;
	plr[myplr]._pmode = PM_NEWLVL;
	plr[myplr].destAction = ACTION_NONE;
}

static BOOL multi_upgrade(BOOL *pfExitProgram)
{
	BOOL result;
	int status;

	SNetPerformUpgrade((LPDWORD)&status);
	switch ((DWORD)status) {
	case 0:
		return TRUE;
	case 1:
		return TRUE;
	case 2:
		*pfExitProgram = TRUE;
		break;
	case -1:
		DrawDlg("Network upgrade failed");
		break;
	}
	return FALSE;
}

static void __stdcall multi_handle_events(_SNETEVENT *pEvt)
{
	DWORD LeftReason;
	_gamedata *gameData;

	switch (pEvt->eventid) {
	case EVENT_TYPE_PLAYER_CREATE_GAME:
		gameData = (_gamedata *)pEvt->data;
		sgGameInitInfo.dwSeed = gameData->dwSeed;
		sgGameInitInfo.bDiff = gameData->bDiff;
#if VERSION < 103
		sgbGameJoiner = TRUE;
#else
		sgbGameJoiner[pEvt->playerid] = TRUE;
#endif
		break;
	case EVENT_TYPE_PLAYER_LEAVE_GAME:
		sgbPlayerLeftGameTbl[pEvt->playerid] = TRUE;
#if VERSION >= 103
		sgbGameJoiner[pEvt->playerid] = FALSE;
#endif

		LeftReason = 0;
		if (pEvt->data && pEvt->databytes >= sizeof(DWORD))
			LeftReason = *(DWORD *)pEvt->data;
		sgdwPlayerLeftReasonTbl[pEvt->playerid] = LeftReason;
		if (LeftReason == LEAVE_ENDING)
			gbSomebodyWonGameKludge = TRUE;

		sgbSendDeltaTbl[pEvt->playerid] = FALSE;
		dthread_remove_player(pEvt->playerid);

		if (gbDeltaSender == pEvt->playerid)
			gbDeltaSender = MAX_PLRS;
		break;
	case EVENT_TYPE_PLAYER_MESSAGE:
		ErrorPlrMsg((char *)pEvt->data);
		break;
	}
}

static void multi_event_handler(BOOL add)
{
	DWORD i;
	BOOL(STORMAPI * fn)
	(int, SEVTHANDLER);

	if (add)
		fn = SNetRegisterEventHandler;
	else
		fn = SNetUnregisterEventHandler;

	for (i = 0; i < 3; i++) {
		if (!fn(event_types[i], multi_handle_events) && add) {
			app_fatal("SNetRegisterEventHandler:\n%s", TraceLastError());
		}
	}
}

void NetClose()
{
	if (!sgbNetInited) {
		return;
	}

	sgbNetInited = FALSE;
	nthread_cleanup();
	dthread_cleanup();
	tmsg_cleanup();
	multi_event_handler(FALSE);
	SNetLeaveGame(3);
#if VERSION >= 105
	msgcmd_cmd_cleanup();
#endif
	if (gbMaxPlayers > 1)
		Sleep(2000);
}

#if VERSION >= 105
static BOOL multi_init_single(_SNETPROGRAMDATA *client_info, _SNETPLAYERDATA *user_info, _SNETUIDATA *ui_info)
{
	int unused;

	if (!SNetInitializeProvider(0, client_info, user_info, ui_info, &gVersion)) {
		DERROR();
		return FALSE;
	}

	unused = 0;
	if (!SNetCreateGame("local", "local", "local", 0, (char *)&sgGameInitInfo, sizeof(sgGameInitInfo), 1, "local", "local", &unused)) {
		app_fatal("SNetCreateGame1:\n%s", TraceLastError());
	}

	myplr = 0;
	gbMaxPlayers = 1;

	return TRUE;
}
#endif

BOOL NetInit(BOOL bSinglePlayer, BOOL *pfExitProgram)
{
	int i;
	_SNETPROGRAMDATA ProgramData;
	_SNETUIDATA UiData;
	_SNETPLAYERDATA plrdata;
	unsigned int len;
#if VERSION < 105
	char desc[128];
#if VERSION < 103
	char criteria[128];
#endif
	BOOL first;
	int type;
#if VERSION >= 103
	int unused;
#endif
#endif

	assert(pfExitProgram);
	while (1) {
		*pfExitProgram = FALSE;
#if VERSION < 105
		ZeroMemory(desc, sizeof(desc));
#if VERSION < 103
		ZeroMemory(criteria, sizeof(criteria));
#endif
		if (!bSinglePlayer) {
			_uiheroinfo uihero;

			myplr = 0;
			pfile_read_player_from_save();
			game_2_ui_player(plr, &uihero, gbValidSaveFile);
			if (!UiCreatePlayerDescription(&uihero, GAME_ID, desc))
				return FALSE;
#if VERSION < 103
			UiCreateGameCriteria(&uihero, criteria);
#endif
		}
#endif
		SetRndSeed(0);
		sgGameInitInfo.dwSeed = time(NULL);
		sgGameInitInfo.bDiff = gnDifficulty;
		ZeroMemory(&ProgramData, sizeof(ProgramData));
		ProgramData.size = sizeof(ProgramData);
		ProgramData.programname = PROGRAM_NAME;
		ProgramData.programdescription = gszVersionNumber;
		ProgramData.programid = GAME_ID;
		ProgramData.versionid = GAME_VERSION;
		ProgramData.maxplayers = MAX_PLRS;
		ProgramData.initdata = &sgGameInitInfo;
		ProgramData.initdatabytes = sizeof(sgGameInitInfo);
#if VERSION < 103
		ProgramData.reserved2 = criteria;
#else
		ProgramData.optcategorybits = 15;
#endif
#if VERSION >= 107
		ProgramData.lcid = 1033; /* LANG_ENGLISH */
#endif
		ZeroMemory(&plrdata, sizeof(plrdata));
		plrdata.size = sizeof(plrdata);
#if VERSION < 105
		plrdata.playername = gszHero;
		plrdata.playerdescription = desc;
#endif
		ZeroMemory(&UiData, sizeof(UiData));
		UiData.size = sizeof(UiData);
		UiData.parentwindow = SDrawGetFrameWindow(NULL);
		UiData.artcallback = (void (*)())UiArtCallback;
		UiData.createcallback = (void (*)())UiCreateGameCallback;
		UiData.drawdesccallback = (void (*)())UiDrawDescCallback;
		UiData.messageboxcallback = (void (*)())UiMessageBoxCallback;
		UiData.soundcallback = (void (*)())UiSoundCallback;
		UiData.authcallback = (void (*)())UiAuthCallback;
		UiData.getdatacallback = (void (*)())UiGetDataCallback;
#if VERSION >= 103
		UiData.categorycallback = (void (*)())UiCategoryCallback;
#endif
#if VERSION >= 105
		UiData.selectnamecallback = mainmenu_select_hero_dialog;
		UiData.changenamecallback = (void (*)())mainmenu_change_name;
		UiData.profilebitmapcallback = (void (*)())UiProfileDraw;
		UiData.profilecallback = (void (*)())UiProfileCallback;
		UiData.profilefields = UiProfileGetString();
#endif
#if VERSION < 103
		sgbGameJoiner = FALSE;
#else
		ZeroMemory(sgbGameJoiner, sizeof(sgbGameJoiner));
#endif
		gbGameDestroyed = FALSE;
		ZeroMemory(sgbPlayerLeftGameTbl, sizeof(sgbPlayerLeftGameTbl));
		ZeroMemory(sgdwPlayerLeftReasonTbl, sizeof(sgdwPlayerLeftReasonTbl));
		ZeroMemory(sgbSendDeltaTbl, sizeof(sgbSendDeltaTbl));
		ZeroMemory(plr, sizeof(*plr) * MAX_PLRS);
		ZeroMemory(sgwPackPlrOffsetTbl, sizeof(sgwPackPlrOffsetTbl));
		SNetSetBasePlayer(0);
#if VERSION < 105
		if (bSinglePlayer) {
			if (!SNetInitializeProvider(0, &ProgramData, &plrdata, &UiData, &gVersion)) {
				app_fatal("SNetInitializeProvider:\n%s", TraceLastError());
			}

#if VERSION < 103
			int playerId = 0;
			if (!SNetCreateGame("local", "local", "local", (char *)&sgGameInitInfo, sizeof(sgGameInitInfo), 1, "local", "local", &playerId)) {
#else
			unused = 0;
			if (!SNetCreateGame("local", "local", "local", 0, (char *)&sgGameInitInfo, sizeof(sgGameInitInfo), 1, "local", "local", &unused)) {
#endif
				app_fatal("SNetCreateGame1:\n%s", TraceLastError());
			}

#if VERSION < 103
			assert(playerId == 0);
#else
			assert(unused == 0);
#endif
			myplr = 0;
			gbMaxPlayers = 1;
		} else {
			int playerId;

			if (gbSelectProvider) {
				first = TRUE;
				while (1) {
					if (UiSelectProvider(0, &ProgramData, &plrdata, &UiData, &gVersion, &type))
						break;
					if (!first)
						return FALSE;
					if (DERROR() != STORM_ERROR_REQUIRES_UPGRADE)
						return FALSE;
					if (!multi_upgrade(pfExitProgram))
						return FALSE;
					first = FALSE;
				}
			}

			multi_event_handler(TRUE);
			if (!UiSelectGame(1, &ProgramData, &plrdata, &UiData, &gVersion, &playerId)) {
				assert(!*pfExitProgram);
				return FALSE;
			}
			if ((DWORD)playerId >= MAX_PLRS)
				return FALSE;
			myplr = playerId;
			gbMaxPlayers = MAX_PLRS;
		}
#else
		if (bSinglePlayer) {
			if (!multi_init_single(&ProgramData, &plrdata, &UiData))
				return FALSE;
		} else {
			if (!multi_init_multi(&ProgramData, &plrdata, &UiData, pfExitProgram))
				return FALSE;
		}
#endif
#ifdef _DEBUG
		gdwHistTicks = GetTickCount();
		dumphist("(%d) new game started", myplr);
#endif
		sgbNetInited = TRUE;
		sgbTimeout = FALSE;
		delta_init();
		InitPlrMsg();
		buffer_init(&sgHiPriBuf);
		buffer_init(&sgLoPriBuf);
		sgbSentThisCycle = FALSE;
		sync_init();
#if VERSION < 103
		nthread_start(sgbGameJoiner);
#else
		nthread_start(sgbGameJoiner[myplr]);
#endif
		dthread_start();
		tmsg_start();
		sgdwGameLoops = 0;
		sgnTurnCnt = 0;
		gbDeltaSender = myplr;
		gbSomebodyWonGameKludge = FALSE;
#if VERSION < 105
		pfile_read_player_from_save();
#endif
#if VERSION >= 103
		nthread_send_and_recv_turn(0, 0);
#endif
		SetupLocalCoords();
		multi_send_pinfo(-2, CMD_SEND_PLRINFO);
		plr[myplr].plractive = TRUE;
		gbActivePlayers = 1;
#if VERSION < 103
		if (sgbGameJoiner == FALSE || msg_wait_resync())
#else
		if (sgbGameJoiner[myplr] == FALSE || msg_wait_resync())
#endif
			break;
		NetClose();
#if VERSION < 103
		return FALSE;
#else
		gbSelectProvider = FALSE;
#endif
	}
	gnDifficulty = sgGameInitInfo.bDiff;
	SetRndSeed(sgGameInitInfo.dwSeed);

	for (i = 0; i < NUMLEVELS; i++) {
		glSeedTbl[i] = GetRndSeed();
		gnLevelTypeTbl[i] = InitLevelType(i);
	}
	if (!SNetGetGameInfo(GAMEINFO_NAME, gszGameName, 128, &len))
		nthread_terminate_game("SNetGetGameInfo1");
	if (!SNetGetGameInfo(GAMEINFO_PASSWORD, gszGamePass, 128, &len))
		nthread_terminate_game("SNetGetGameInfo2");

	return TRUE;
}

#if VERSION >= 103
static BOOL multi_init_multi(_SNETPROGRAMDATA *client_info, _SNETPLAYERDATA *user_info, _SNETUIDATA *ui_info, BOOL *pfExitProgram)
{
	BOOL first;
	int playerId;
	int type;

	for (first = TRUE;; first = FALSE) {
		type = 0x00;
		if (gbSelectProvider) {
			if (!UiSelectProvider(0, client_info, user_info, ui_info, &gVersion, &type)
			    && (!first || DERROR() != STORM_ERROR_REQUIRES_UPGRADE || !multi_upgrade(pfExitProgram))) {
				return FALSE;
			}
#ifndef HELLFIRE
			if (type == 'BNET')
				plr[0].pBattleNet = 1;
#endif
		}

		multi_event_handler(TRUE);
		if (UiSelectGame(1, client_info, user_info, ui_info, &gVersion, &playerId))
			break;

		gbSelectProvider = TRUE;
	}

	if ((DWORD)playerId >= MAX_PLRS) {
		return FALSE;
	} else {
		myplr = playerId;
		gbMaxPlayers = MAX_PLRS;

		pfile_read_player_from_save();

#ifndef HELLFIRE
		if (type == 'BNET')
			plr[myplr].pBattleNet = 1;
#endif

		return TRUE;
	}
}
#endif

void recv_plrinfo(int pnum, TCmdPlrInfoHdr *p, BOOL recv)
{
	if (myplr == pnum) {
		return;
	}
	assert((DWORD)pnum < MAX_PLRS);

	if (sgwPackPlrOffsetTbl[pnum] != p->wOffset) {
		sgwPackPlrOffsetTbl[pnum] = 0;
		if (p->wOffset != 0) {
			return;
		}
	}
	if (!recv && sgwPackPlrOffsetTbl[pnum] == 0) {
		multi_send_pinfo(pnum, CMD_ACK_PLRINFO);
	}

	memcpy((char *)&sgPackPlr[pnum] + p->wOffset, &p[1], p->wBytes); /* todo: cast? */
	sgwPackPlrOffsetTbl[pnum] += p->wBytes;
	if (sgwPackPlrOffsetTbl[pnum] != sizeof(*sgPackPlr)) {
		return;
	}

	sgwPackPlrOffsetTbl[pnum] = 0;
	multi_player_left_msg(pnum, 0);
	plr[pnum]._pGFXLoad = 0;
	UnPackPlayer(&sgPackPlr[pnum], pnum, TRUE);

	if (!recv) {
#ifdef _DEBUG
		dumphist("(%d) received all %d plrinfo", myplr, pnum);
#endif
		return;
	}

	plr[pnum].plractive = TRUE;
	gbActivePlayers++;

#if VERSION < 103
	EventPlrMsg("Player '%s' (level %d) is already in the game", plr[pnum]._pName, plr[pnum]._pLevel);
#else
	EventPlrMsg(sgbGameJoiner[pnum] != FALSE ? "Player '%s' (level %d) just joined the game" : "Player '%s' (level %d) is already in the game", plr[pnum]._pName, plr[pnum]._pLevel);
#endif

	LoadPlrGFX(pnum, PFILE_STAND);
	SyncInitPlr(pnum);

	if (plr[pnum].plrlevel == currlevel) {
		if (plr[pnum]._pHitPoints >> 6 > 0) {
			StartStand(pnum, 0);
		} else {
			plr[pnum]._pgfxnum = 0;
			LoadPlrGFX(pnum, PFILE_DEATH);
			plr[pnum]._pmode = PM_DEATH;
			NewPlrAnim(pnum, plr[pnum]._pDAnim[DIR_S], plr[pnum]._pDFrames, 1, plr[pnum]._pDWidth);
			plr[pnum]._pAnimFrame = plr[pnum]._pAnimLen - 1;
			plr[pnum]._pVar8 = 2 * plr[pnum]._pAnimLen;
			dFlags[plr[pnum]._px][plr[pnum]._py] |= BFLAG_DEAD_PLAYER;
		}
	}
#ifdef _DEBUG
	dumphist("(%d) making %d active -- recv_plrinfo", myplr, pnum);
#endif
}
