/**
 * @file encrypt.cpp
 *
 * Implementation of functions for compression and decompressing MPQ data.
 */
#include "all.h"
#include "../3rdParty/PKWare/pkware.h"
#if HELLFIRE >= 101
PAD_NAMES(encrypt, 7, 0, 0, 0)
#elif VERSION == 100
PAD_NAMES(encrypt, 0, 0, 1, 9)
#endif

DWORD hashtable[5][256] ZERO;

#if VERSION == 100
PAD_NAMES(encrypt_Decrypt, 0, 0, 0, 2)
#endif
void Decrypt(DWORD *castBlock, DWORD size, DWORD key)
{
	DWORD i, seed;

	seed = 0xEEEEEEEE;
	i = size >> 2;
	while (i--) {
		seed += hashtable[4][(key & 0xFF)];
		*castBlock ^= seed + key;
		seed += *castBlock + (seed << 5) + 3;
		castBlock++;
		key = (((key << 0x15) ^ 0xFFE00000) + 0x11111111) | (key >> 0x0B);
	}
}

void Encrypt(DWORD *castBlock, DWORD size, DWORD key)
{
	DWORD seed, i, ch;

	seed = 0xEEEEEEEE;
	i = size >> 2;
	while (i--) {
		ch = *castBlock;
		seed += hashtable[4][(key & 0xFF)];
		*castBlock ^= seed + key;
		castBlock++;
		seed += ch + (seed << 5) + 3;
		key = ((key << 0x15) ^ 0xFFE00000) + 0x11111111 | (key >> 0x0B);
	}
}

#if VERSION == 100
PAD_NAMES(encrypt_Hash, 0, 0, 1, b)
#elif VERSION > 100 && VERSION < 105 && !defined(HELLFIRE)
PAD_NAMES(encrypt_Hash, 0, 0, 0, 5)
#endif
DWORD Hash(const char *s, int type)
{
	char ch;
	DWORD seed1, seed2;

	seed1 = 0x7FED7FED;
	seed2 = 0xEEEEEEEE;
	while (s != NULL && *s) {
		ch = toupper(*s++);
		seed1 = hashtable[type][ch] ^ (seed1 + seed2);
		seed2 += ch + seed1 + (seed2 << 5) + 3;
	}
	return seed1;
}

void InitHash()
{
	DWORD seed, ch;
	int i, j;

	seed = 0x00100001;

	for (i = 0; i < 256; i++) {
		for (j = 0; j < 5; j++) {
			seed = (125 * seed + 3) % 0x2AAAAB;
			ch = (seed & 0xFFFF);
			seed = (125 * seed + 3) % 0x2AAAAB;
			hashtable[j][i] = ch << 16 | (seed & 0xFFFF);
		}
	}
}

static unsigned int __cdecl PkwareBufferRead(char *buf, unsigned int *size, void *param)
{
	TDataInfo *pInfo;
	DWORD sSize;

	pInfo = (TDataInfo *)param;

	sSize = min(*size, pInfo->size - pInfo->srcOffset);

	memcpy(buf, pInfo->srcData + pInfo->srcOffset, sSize);
	pInfo->srcOffset += sSize;

	return sSize;
}

static void __cdecl PkwareBufferWrite(char *buf, unsigned int *size, void *param)
{
	TDataInfo *pInfo;

	pInfo = (TDataInfo *)param;

	memcpy(pInfo->destData + pInfo->destOffset, buf, *size);
	pInfo->destOffset += *size;
}

int PkwareCompress(BYTE *srcData, int size)
{
	BYTE *destData;
	char *ptr;
	unsigned int destSize, type, dsize;
	TDataInfo param;

	ptr = (char *)DiabloAllocPtr(CMP_BUFFER_SIZE);

	destSize = max(2 * 4096, 2U * size);

	destData = (BYTE *)DiabloAllocPtr(destSize);

	param.srcData = srcData;
	param.srcOffset = 0;
	param.destData = destData;
	param.destOffset = 0;
	param.size = size;

	type = 0;
	dsize = 4096;
	implode(PkwareBufferRead, PkwareBufferWrite, ptr, &param, &type, &dsize);

	if (param.destOffset < size) {
		memcpy(srcData, destData, param.destOffset);
		size = param.destOffset;
	}

	mem_free_dbg(ptr);
	mem_free_dbg(destData);

	return size;
}

void PkwareDecompress(BYTE *pbInBuff, int recv_size, int dwMaxBytes)
{
	char *ptr;
	BYTE *pbOutBuff;
	TDataInfo info;

	ptr = (char *)DiabloAllocPtr(CMP_BUFFER_SIZE);
	pbOutBuff = DiabloAllocPtr(dwMaxBytes);

	assert(info.destOffset <= dwMaxBytes);
	info.srcData = pbInBuff;
	info.srcOffset = 0;
	info.destData = pbOutBuff;
	info.destOffset = 0;
	info.size = recv_size;

	explode(PkwareBufferRead, PkwareBufferWrite, ptr, &info);
	memcpy(pbInBuff, pbOutBuff, info.destOffset);
	mem_free_dbg(ptr);
	mem_free_dbg(pbOutBuff);
}
