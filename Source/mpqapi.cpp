/**
 * @file mpqapi.cpp
 *
 * Implementation of functions for creating and editing MPQ files.
 */
#include "all.h"
#include "../3rdParty/Storm/Source/storm.h"
#if VERSION == 100
PAD_NAMES(mpqapi, 0, 0, 0, 6)
#endif

#ifdef HELLFIRE
char gszProgKey[] = APP_NAME;
#else
char gszProgKey[8] = APP_NAME;
#endif
static DWORD sgdwMpqoffset ZERO;
BYTE mpqBuf[4096] ZERO;
static _HASHENTRY *sgpHashTbl ZERO;
/** Has the savegame-file been modified in memory. */
static BOOL save_archive_modified ZERO;
static _BLOCKENTRY *sgpBlockTbl ZERO;
#if VERSION >= 105 && VERSION < 108
// 1.05 and 1.07 have eight bytes here, only the first four are used.
// Not an array: indexing one makes the functions too big for VC5 to inline
static __int64 sghArchives = 0xFFFFFFFF; // INVALID_HANDLE_VALUE
#define sghArchive (*(HANDLE *)&sghArchives)
#else
static HANDLE sghArchive = INVALID_HANDLE_VALUE;
#endif
/** Is the savegame-file currently open. */
static BOOLEAN save_archive_open = 0;

#define INDEX_ENTRIES 2048
#define BLOCK_TABLE_SIZE (INDEX_ENTRIES * sizeof(_BLOCKENTRY))
#define HASH_TABLE_SIZE (INDEX_ENTRIES * sizeof(_HASHENTRY))

//note: 32872 = 32768 + 104 (sizeof(_FILEHEADER))

/* data */

#if VERSION == 100
PAD_NAMES(mpqapi_mpqapi_xor_buf, 0, 0, 2, 9)
#endif
static void mpqapi_xor_buf(char *pbData)
{
	DWORD mask;
	char *pbCurrentData;
	int i;

	mask = 0xF0761AB;
	pbCurrentData = pbData;

#if VERSION < 105
	i = 8;
	while (i--) {
		*pbCurrentData ^= mask;
		pbCurrentData++;
		mask = _rotl(mask, 1);
	}
#else
	for (i = 0; i < 8; i++) {
		*pbCurrentData ^= mask;
		pbCurrentData++;
		mask = _rotl(mask, 1);
	}
#endif
}

static BOOL mpqapi_reg_load_modification_time(char *dst, int size)
{
	char *pszDst;
	char *pbData;
	DWORD nbytes_read;

	ZeroMemory(dst, size);
	pszDst = dst;
#ifdef SPAWN
	if (!SRegLoadData(gszProgKey, "Audio Playback ", 0, (BYTE *)pszDst, size, &nbytes_read)) {
#else
	if (!SRegLoadData(gszProgKey, "Video Player ", 0, (BYTE *)pszDst, size, &nbytes_read)) {
#endif
		return FALSE;
	}

	if (nbytes_read != size)
		return FALSE;

	for (; size >= 8u; size -= 8) {
		pbData = pszDst;
		pszDst += 8;
		mpqapi_xor_buf(pbData);
	}

	return TRUE;
}

static BOOLEAN mpqapi_reg_store_modification_time(char *pbData, DWORD dwLen)
{
	char *pbDataToXor;
	DWORD i;
	char *pbCurrentData;

	assert(gbMaxPlayers != 1);
	pbCurrentData = pbData;
	for (i = dwLen; i >= 8; i -= 8) {
		pbDataToXor = pbCurrentData;
		pbCurrentData += 8;
		mpqapi_xor_buf(pbDataToXor);
	}

#if VERSION == 100
#ifdef SPAWN
	return SRegSaveData(gszProgKey, "Audio Playback ", 8, (BYTE *)pbData, dwLen);
#else
	return SRegSaveData(gszProgKey, "Video Player ", 8, (BYTE *)pbData, dwLen);
#endif
#else
#ifdef SPAWN
	return SRegSaveData(gszProgKey, "Audio Playback ", 0, (BYTE *)pbData, dwLen);
#else
	return SRegSaveData(gszProgKey, "Video Player ", 0, (BYTE *)pbData, dwLen);
#endif
#endif
}

#if VERSION == 100
PAD_NAMES(mpqapi_mpqapi_set_hidden, 0, 0, 0, 5)
#endif
BOOL mpqapi_set_hidden(const char *pszArchive, BOOL hidden)
{
	DWORD dwFileAttributes;
	DWORD dwFileAttributesToSet;

	assert(pszArchive);
	dwFileAttributes = GetFileAttributes(pszArchive);
	if (dwFileAttributes == INVALID_FILE_ATTRIBUTES)
		return GetLastError() == ERROR_FILE_NOT_FOUND;
	dwFileAttributesToSet = hidden ? FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_HIDDEN : 0;
	if (dwFileAttributes == dwFileAttributesToSet)
		return TRUE;
	else
		return SetFileAttributes(pszArchive, dwFileAttributesToSet);
}

#if VERSION == 100
PAD_NAMES(mpqapi_mpqapi_time_equal, 0, 0, 0, 1)
#endif
#if VERSION == 100
static BOOL mpqapi_time_equal(const FILETIME *pTime, const char *pbData)
{
	return memcmp(pTime, pbData, sizeof(FILETIME)) == 0;
}

/**
 * @brief Check the archive's creation and modification time against the ones stored in the registry
 */
BOOL mpqapi_check_time(const char *pszArchive, DWORD dwChar)
{
	HANDLE handle;
	struct _WIN32_FIND_DATAA FindFileData;
	char dst[160];

	if (mpqapi_reg_load_modification_time(dst, sizeof(dst))) {
		handle = FindFirstFile(pszArchive, &FindFileData);
		if (handle != INVALID_HANDLE_VALUE) {
			FindClose(handle);
			dwChar *= 16;
			if (mpqapi_time_equal(&FindFileData.ftCreationTime, &dst[dwChar])
			    && mpqapi_time_equal(&FindFileData.ftLastWriteTime, &dst[dwChar + 8]))
				return TRUE;
		}
	}

	return FALSE;
}
#endif

void mpqapi_store_default_time(DWORD dwChar)
{
#if VERSION == 100
	DWORD idx;
	char dst[160];

	if (gbMaxPlayers == 1) {
		return;
	}

	assert(dwChar < MAX_CHARACTERS);
	idx = 16 * dwChar;
	mpqapi_reg_load_modification_time(dst, sizeof(dst));
	*(DWORD *)&dst[idx + 4] = 0x78341348; // dwHighDateTime
	mpqapi_reg_store_modification_time(dst, sizeof(dst));
#endif
}

static void mpqapi_store_modified_time(const char *pszArchive, DWORD dwChar)
{
	HANDLE handle;
	struct _WIN32_FIND_DATAA FindFileData;
	char dst[160];

	assert(pszArchive);
	assert(dwChar < MAX_CHARACTERS);
	if (gbMaxPlayers != 1) {
		mpqapi_reg_load_modification_time(dst, 160);
		handle = FindFirstFile(pszArchive, &FindFileData);
		if (handle != INVALID_HANDLE_VALUE) {
			FindClose(handle);
			*((FILETIME *)(dst) + dwChar * 2 + 1) = FindFileData.ftLastWriteTime;
			mpqapi_reg_store_modification_time(dst, 160);
		}
	}
}

void mpqapi_store_creation_time(const char *pszArchive, DWORD dwChar)
{
	HANDLE handle;
	struct _WIN32_FIND_DATAA FindFileData;
	char dst[160];

	assert(pszArchive);
	assert(dwChar < MAX_CHARACTERS);
	if (gbMaxPlayers != 1) {
		mpqapi_reg_load_modification_time(dst, 160);
		handle = FindFirstFile(pszArchive, &FindFileData);
		if (handle != INVALID_HANDLE_VALUE) {
			FindClose(handle);
			*((FILETIME *)(dst) + dwChar * 2) = FindFileData.ftCreationTime;
			mpqapi_reg_store_modification_time(dst, 160);
		}
	}
}

static _BLOCKENTRY *mpqapi_new_block(int *block_index)
{
	_BLOCKENTRY *blockEntry = sgpBlockTbl;

	for (DWORD i = 0; i < INDEX_ENTRIES; i++, blockEntry++) {
		if (blockEntry->offset != 0)
			continue;
		if (blockEntry->sizealloc != 0)
			continue;
		if (blockEntry->flags != 0)
			continue;
		if (blockEntry->sizefile != 0)
			continue;

		if (block_index)
			*block_index = i;

		return blockEntry;
	}

	app_fatal("Out of free block entries");
	return NULL;
}

static void mpqapi_alloc_block(int block_offset, int block_size)
{
	_BLOCKENTRY *block;
	int i;

	block = sgpBlockTbl;
	i = INDEX_ENTRIES;
	while (i-- != 0) {
		if (block->offset && !block->flags && !block->sizefile) {
			if (block->offset + block->sizealloc == block_offset) {
				block_offset = block->offset;
				goto merge;
			}
			if (block_offset + block_size == block->offset) {
			merge:
				block_size += block->sizealloc;
				ZeroMemory(block, sizeof(_BLOCKENTRY));
				mpqapi_alloc_block(block_offset, block_size);
				return;
			}
		}
		block++;
	}
	if (block_offset + block_size > sgdwMpqoffset) {
		app_fatal("MPQ free list error");
	}
	if (block_offset + block_size == sgdwMpqoffset) {
		sgdwMpqoffset = block_offset;
	} else {
		block = mpqapi_new_block(NULL);
		block->offset = block_offset;
		block->sizealloc = block_size;
		block->sizefile = 0;
		block->flags = 0;
	}
}

static int mpqapi_find_free_block(int size, DWORD *block_size)
{
	int result;

	_BLOCKENTRY *pBlockTbl = sgpBlockTbl;
	for (int i = INDEX_ENTRIES; i--; pBlockTbl++) {
		if (pBlockTbl->offset == 0)
			continue;
		if (pBlockTbl->flags != 0)
			continue;
		if (pBlockTbl->sizefile != 0)
			continue;
		if ((DWORD)pBlockTbl->sizealloc < size)
			continue;

		result = pBlockTbl->offset;
		*block_size = size;
		pBlockTbl->offset += size;
		pBlockTbl->sizealloc -= size;

		if (pBlockTbl->sizealloc == 0)
			ZeroMemory(pBlockTbl, sizeof(*pBlockTbl));

		return result;
	}

	*block_size = size;
	result = sgdwMpqoffset;
	sgdwMpqoffset += size;
	return result;
}

static int mpqapi_get_hash_index(int index, int hash_a, int hash_b, int locale)
{
	DWORD idx, i;

	i = INDEX_ENTRIES;
	for (idx = index & 0x7FF; sgpHashTbl[idx].block != -1; idx = (idx + 1) & 0x7FF) {
		if (i-- == 0)
			break;
		if (sgpHashTbl[idx].hashcheck[0] != hash_a)
			continue;
		if (sgpHashTbl[idx].hashcheck[1] != hash_b)
			continue;
		if (sgpHashTbl[idx].lcid != locale)
			continue;
		if (sgpHashTbl[idx].block == -2)
			continue;

		return idx;
	}

	return -1;
}

#if VERSION == 104 && !defined(HELLFIRE)
PAD_NAMES(mpqapi_WriteMPQHeader, 0, 0, 1, a)
#endif
static BOOL WriteMPQHeader()
{
	_FILEHEADER fhdr;
	DWORD NumberOfBytesWritten;

	ZeroMemory(&fhdr, sizeof(fhdr));
	fhdr.signature = '\x1AQPM';
	fhdr.headersize = 32;
	fhdr.filesize = GetFileSize(sghArchive, 0);
	fhdr.version = 0;
	fhdr.sectorsizeid = 3;
	fhdr.hashoffset = 32872;
	fhdr.blockoffset = 104;
	fhdr.hashcount = INDEX_ENTRIES;
	fhdr.blockcount = INDEX_ENTRIES;

	if (SetFilePointer(sghArchive, 0, NULL, FILE_BEGIN) == -1)
		return FALSE;
	if (!WriteFile(sghArchive, &fhdr, sizeof(fhdr), &NumberOfBytesWritten, 0))
		return FALSE;

	return NumberOfBytesWritten == 104;
}

static BOOL mpqapi_write_block_table()
{
	BOOL success;
	DWORD NumberOfBytesWritten;

	if (SetFilePointer(sghArchive, 104, NULL, FILE_BEGIN) == -1)
		return FALSE;

	Encrypt((DWORD *)sgpBlockTbl, BLOCK_TABLE_SIZE, Hash("(block table)", 3));
	success = WriteFile(sghArchive, sgpBlockTbl, BLOCK_TABLE_SIZE, &NumberOfBytesWritten, 0);
	Decrypt((DWORD *)sgpBlockTbl, BLOCK_TABLE_SIZE, Hash("(block table)", 3));
	return success && NumberOfBytesWritten == BLOCK_TABLE_SIZE;
}

static BOOL mpqapi_write_hash_table()
{
	BOOL success;
	DWORD NumberOfBytesWritten;

	if (SetFilePointer(sghArchive, 32872, NULL, FILE_BEGIN) == -1)
		return FALSE;

	Encrypt((DWORD *)sgpHashTbl, HASH_TABLE_SIZE, Hash("(hash table)", 3));
	success = WriteFile(sghArchive, sgpHashTbl, HASH_TABLE_SIZE, &NumberOfBytesWritten, 0);
	Decrypt((DWORD *)sgpHashTbl, HASH_TABLE_SIZE, Hash("(hash table)", 3));
	return success && NumberOfBytesWritten == HASH_TABLE_SIZE;
}

static BOOL mpqapi_can_seek()
{
	return SetFilePointer(sghArchive, sgdwMpqoffset, NULL, FILE_BEGIN) == -1 ? FALSE : SetEndOfFile(sghArchive);
}

#if VERSION == 100
PAD_NAMES(mpqapi_ParseMPQHeader, 0, 0, 0, 1)
#endif
static BOOL ParseMPQHeader(_FILEHEADER *pHdr, DWORD *pdwNextFileStart)
{
	DWORD size;
	DWORD NumberOfBytesRead;
	BOOL fail;

	assert(pHdr);
	assert(pdwNextFileStart);
	size = GetFileSize(sghArchive, 0);
	*pdwNextFileStart = size;

	if (size == -1)
		fail = TRUE;
	else if (size < sizeof(*pHdr))
		fail = TRUE;
	else if (!ReadFile(sghArchive, pHdr, sizeof(*pHdr), &NumberOfBytesRead, NULL))
		fail = TRUE;
	else if (NumberOfBytesRead != 104)
		fail = TRUE;
	else if (pHdr->signature != '\x1AQPM')
		fail = TRUE;
	else if (pHdr->headersize != 32)
		fail = TRUE;
	else if (pHdr->version > 0)
		fail = TRUE;
	else if (pHdr->sectorsizeid != 3)
		fail = TRUE;
	else if (pHdr->filesize != size)
		fail = TRUE;
	else if (pHdr->hashoffset != 32872)
		fail = TRUE;
	else if (pHdr->blockoffset != 104)
		fail = TRUE;
	else if (pHdr->hashcount != INDEX_ENTRIES)
		fail = TRUE;
	else if (pHdr->blockcount != INDEX_ENTRIES)
		fail = TRUE;
	else
		fail = FALSE;

	if (fail) {
		if (SetFilePointer(sghArchive, 0, NULL, FILE_BEGIN) == -1)
			return FALSE;
		if (!SetEndOfFile(sghArchive))
			return FALSE;

		ZeroMemory(pHdr, sizeof(*pHdr));
		pHdr->signature = '\x1AQPM';
		pHdr->headersize = 32;
		pHdr->sectorsizeid = 3;
		pHdr->version = 0;
		*pdwNextFileStart = 0x10068;
		save_archive_modified = TRUE;
		save_archive_open = TRUE;
	}

	return TRUE;
}

static int FetchHandle(const char *pszName)
{
	return mpqapi_get_hash_index(Hash(pszName, 0), Hash(pszName, 1), Hash(pszName, 2), 0);
}

static void mpqapi_remove_hash_entry(const char *pszName)
{
	_HASHENTRY *pHashTbl;
	_BLOCKENTRY *blockEntry;
	int hIdx, block_offset, block_size;

	hIdx = FetchHandle(pszName);
	if (hIdx != -1) {
		pHashTbl = &sgpHashTbl[hIdx];
		blockEntry = &sgpBlockTbl[pHashTbl->block];
		pHashTbl->block = -2;
		block_offset = blockEntry->offset;
		block_size = blockEntry->sizealloc;
		ZeroMemory(blockEntry, sizeof(*blockEntry));
		mpqapi_alloc_block(block_offset, block_size);
		save_archive_modified = TRUE;
	}
}

void j_mpqapi_remove_hash_entry(const char *pszName)
{
	assert(sghArchive != INVALID_HANDLE_VALUE);
	assert(pszName);
	mpqapi_remove_hash_entry(pszName);
}

void mpqapi_remove_hash_entries(BOOL(__stdcall *fnGetName)(DWORD, char *))
{
	DWORD dwIndex, i;
	char pszFileName[MAX_PATH];

	assert(sghArchive != INVALID_HANDLE_VALUE);
	assert(fnGetName);
	dwIndex = 1;
	for (i = fnGetName(0, pszFileName); i; i = fnGetName(dwIndex++, pszFileName)) {
		mpqapi_remove_hash_entry(pszFileName);
	}
}

static _BLOCKENTRY *mpqapi_add_file(const char *pszName, _BLOCKENTRY *pBlk, int block_index)
{
	int h1, h2, h3;
	int i, hIdx;

	h1 = Hash(pszName, 0);
	h2 = Hash(pszName, 1);
	h3 = Hash(pszName, 2);
	if (mpqapi_get_hash_index(h1, h2, h3, 0) != -1)
		app_fatal("Hash collision between \"%s\" and existing file\n", pszName);
	hIdx = h1 & 0x7FF;
	i = INDEX_ENTRIES;
	while (i--) {
		if (sgpHashTbl[hIdx].block == -1 || sgpHashTbl[hIdx].block == -2)
			break;
		hIdx = (hIdx + 1) & 0x7FF;
	}
	if (i < 0)
		app_fatal("Out of hash space");
	if (!pBlk)
		pBlk = mpqapi_new_block(&block_index);

	sgpHashTbl[hIdx].hashcheck[0] = h2;
	sgpHashTbl[hIdx].hashcheck[1] = h3;
	sgpHashTbl[hIdx].lcid = 0;
	sgpHashTbl[hIdx].block = block_index;

	return pBlk;
}

static BOOL mpqapi_write_file_contents(const char *pszName, const BYTE *pbData, DWORD dwLen, _BLOCKENTRY *pBlk)
{
	DWORD *sectoroffsettable;
	DWORD destsize, num_bytes, block_size, nNumberOfBytesToWrite;
	const char *tmp;
	int i, j;

	while ((tmp = strchr(pszName, ':'))) {
		pszName = tmp + 1;
	}
	while ((tmp = strchr(pszName, '\\'))) {
		pszName = tmp + 1;
	}
	Hash(pszName, 3);
	num_bytes = (dwLen + 4095) >> 12;
	nNumberOfBytesToWrite = 4 * num_bytes + 4;
	block_size = dwLen + nNumberOfBytesToWrite;
	pBlk->offset = mpqapi_find_free_block(block_size, &pBlk->sizealloc);
	pBlk->sizefile = dwLen;
	pBlk->flags = 0x80000100;
	if (SetFilePointer(sghArchive, pBlk->offset, NULL, FILE_BEGIN) == (DWORD)-1)
		return FALSE;
	j = 0;
	destsize = 0;
	sectoroffsettable = NULL;
	while (dwLen != 0) {
		DWORD len;
		for (i = 0; i < 4096; i++)
			mpqBuf[i] -= 86;
		len = dwLen < 4096 ? dwLen : 4096;
		memcpy(mpqBuf, pbData, len);
		pbData += len;
		len = PkwareCompress(mpqBuf, len);
		if (j == 0) {
			nNumberOfBytesToWrite = 4 * num_bytes + 4;
			sectoroffsettable = (DWORD *)DiabloAllocPtr(nNumberOfBytesToWrite);
			ZeroMemory(sectoroffsettable, nNumberOfBytesToWrite);
			if (!WriteFile(sghArchive, sectoroffsettable, nNumberOfBytesToWrite, &nNumberOfBytesToWrite, 0)) {
				goto on_error;
			}
			destsize += nNumberOfBytesToWrite;
		}
		assert(sectoroffsettable);
		sectoroffsettable[j] = destsize;
		if (!WriteFile(sghArchive, mpqBuf, len, &len, NULL)) {
			goto on_error;
		}
		j++;
		if (dwLen > 4096)
			dwLen -= 4096;
		else
			dwLen = 0;
		destsize += len;
	}

	assert(sectoroffsettable);
	sectoroffsettable[j] = destsize;
	if (SetFilePointer(sghArchive, -destsize, NULL, FILE_CURRENT) == (DWORD)-1) {
		goto on_error;
	}

	if (!WriteFile(sghArchive, sectoroffsettable, nNumberOfBytesToWrite, &nNumberOfBytesToWrite, 0)) {
		goto on_error;
	}

	if (SetFilePointer(sghArchive, destsize - nNumberOfBytesToWrite, NULL, FILE_CURRENT) == (DWORD)-1) {
		goto on_error;
	}

	mem_free_dbg(sectoroffsettable);
	assert(destsize <= pBlk->sizealloc);
	if (destsize < pBlk->sizealloc) {
		block_size = pBlk->sizealloc - destsize;
		if (block_size >= 1024) {
			pBlk->sizealloc = destsize;
			mpqapi_alloc_block(pBlk->sizealloc + pBlk->offset, block_size);
		}
	}
	return TRUE;
on_error:
	if (sectoroffsettable)
		mem_free_dbg(sectoroffsettable);
	return FALSE;
}

BOOL mpqapi_write_file(const char *pszName, const BYTE *pbData, DWORD dwLen)
{
	_BLOCKENTRY *blockEntry;

	assert(sghArchive != INVALID_HANDLE_VALUE);
	assert(pszName);
	assert(pbData);
	assert(dwLen);
	save_archive_modified = TRUE;
	mpqapi_remove_hash_entry(pszName);
	blockEntry = mpqapi_add_file(pszName, 0, 0);
	if (!mpqapi_write_file_contents(pszName, pbData, dwLen, blockEntry)) {
		mpqapi_remove_hash_entry(pszName);
		return FALSE;
	}
	return TRUE;
}

void mpqapi_rename(char *pszOld, char *pszNew)
{
	int index, block;
	_HASHENTRY *hashEntry;
	_BLOCKENTRY *blockEntry;

	assert(sghArchive != INVALID_HANDLE_VALUE);
	assert(pszOld);
	assert(pszNew);
	index = FetchHandle(pszOld);
	if (index != -1) {
		hashEntry = &sgpHashTbl[index];
		block = hashEntry->block;
		blockEntry = &sgpBlockTbl[block];
		hashEntry->block = -2;
		mpqapi_add_file(pszNew, blockEntry, block);
		save_archive_modified = TRUE;
	}
}

BOOL mpqapi_has_file(const char *pszName)
{
	assert(sghArchive != INVALID_HANDLE_VALUE);
	assert(pszName);
	return FetchHandle(pszName) != -1;
}

static void CloseMPQ(const char *pszArchive, BOOL bFree, DWORD dwChar)
{
	if (bFree) {
		MemFreeDbg(sgpBlockTbl);
		MemFreeDbg(sgpHashTbl);
	}
	if (sghArchive != INVALID_HANDLE_VALUE) {
		CloseHandle(sghArchive);
		sghArchive = INVALID_HANDLE_VALUE;
	}
	if (save_archive_modified) {
		save_archive_modified = FALSE;
		mpqapi_store_modified_time(pszArchive, dwChar);
	}
	if (save_archive_open) {
		save_archive_open = FALSE;
		mpqapi_store_creation_time(pszArchive, dwChar);
	}
}

#if VERSION == 104 && !defined(HELLFIRE)
PAD_NAMES(mpqapi_OpenMPQ, 0, 0, 1, 6)
#endif
BOOL OpenMPQ(const char *pszArchive, BOOL hidden, DWORD dwChar)
{
	DWORD key, dwTemp;
	_FILEHEADER fhdr;
	DWORD dwFlagsAndAttributes, dwCreateFlags;

	assert(pszArchive);
	assert(sghArchive == INVALID_HANDLE_VALUE);
	InitHash();
	if (!mpqapi_set_hidden(pszArchive, hidden)) {
		return FALSE;
	}
	dwFlagsAndAttributes = gbMaxPlayers > 1 ? FILE_FLAG_WRITE_THROUGH : 0;
	save_archive_open = FALSE;
	sghArchive = CreateFile(pszArchive, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, dwFlagsAndAttributes, NULL);
	if (sghArchive == INVALID_HANDLE_VALUE) {
		dwCreateFlags = dwFlagsAndAttributes | (hidden ? FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_HIDDEN : 0);
		sghArchive = CreateFile(pszArchive, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, dwCreateFlags, NULL);
		if (sghArchive == INVALID_HANDLE_VALUE)
			return FALSE;
		save_archive_open = TRUE;
		save_archive_modified = TRUE;
	}
	if (sgpBlockTbl == NULL || sgpHashTbl == NULL) {
		ZeroMemory(&fhdr, sizeof(fhdr));
		// The compiler drops this test, but it counts when registers are handed out
		if (dwFlagsAndAttributes)
			dwCreateFlags = 0;
		if (ParseMPQHeader(&fhdr, &sgdwMpqoffset) == FALSE) {
			goto on_error;
		}
		assert(!sgpBlockTbl);
		sgpBlockTbl = (_BLOCKENTRY *)DiabloAllocPtr(BLOCK_TABLE_SIZE);
		ZeroMemory(sgpBlockTbl, BLOCK_TABLE_SIZE);
		if (fhdr.blockcount) {
			assert(fhdr.blockcount == INDEX_ENTRIES);
			assert(fhdr.blockoffset == BLOCK_TBL_OFFSET);
			if (SetFilePointer(sghArchive, 104, NULL, FILE_BEGIN) == -1)
				goto on_error;
			if (!ReadFile(sghArchive, sgpBlockTbl, BLOCK_TABLE_SIZE, &dwTemp, NULL))
				goto on_error;
			assert(BLOCK_TABLE_SIZE == dwTemp);
			key = Hash("(block table)", 3);
			Decrypt((DWORD *)sgpBlockTbl, BLOCK_TABLE_SIZE, key);
		}
		assert(!sgpHashTbl);
		sgpHashTbl = (_HASHENTRY *)DiabloAllocPtr(HASH_TABLE_SIZE);
		FillMemory(sgpHashTbl, HASH_TABLE_SIZE, 255);
		if (fhdr.hashcount) {
			assert(fhdr.hashcount == INDEX_ENTRIES);
			assert(fhdr.hashoffset == HASH_TBL_OFFSET);
			if (SetFilePointer(sghArchive, 32872, NULL, FILE_BEGIN) == -1)
				goto on_error;
			if (!ReadFile(sghArchive, sgpHashTbl, HASH_TABLE_SIZE, &dwTemp, NULL))
				goto on_error;
			assert(HASH_TABLE_SIZE == dwTemp);
			key = Hash("(hash table)", 3);
			Decrypt((DWORD *)sgpHashTbl, HASH_TABLE_SIZE, key);
		}
		return TRUE;
	}
	return TRUE;
on_error:
	CloseMPQ(pszArchive, TRUE, dwChar);
	return FALSE;
}

BOOL mpqapi_flush_and_close(const char *pszArchive, BOOL bFree, DWORD dwChar)
{
	BOOL ret;

	if (sghArchive == INVALID_HANDLE_VALUE)
		ret = TRUE;
	else if (!save_archive_modified)
		ret = TRUE;
	else if (!mpqapi_can_seek())
		ret = FALSE;
	else if (!WriteMPQHeader())
		ret = FALSE;
	else if (!mpqapi_write_block_table())
		ret = FALSE;
	else if (!mpqapi_write_hash_table())
		ret = FALSE;
	else
		ret = TRUE;
	CloseMPQ(pszArchive, bFree, dwChar);
	return ret;
}
