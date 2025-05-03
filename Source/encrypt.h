/**
 * @file encrypt.h
 *
 * Interface of functions for compression and decompressing MPQ data.
 */
#pragma once

#include <cstdint>

#include "utils/stdcompat/cstddef.hpp"

namespace devilution {

struct TDataInfo {
	byte *srcData;
	uint32_t srcOffset;
	uint32_t srcSize;
	byte *destData;
	uint32_t destOffset;
	size_t destSize;
	bool error;
};

void Decrypt(uint32_t *castBlock, uint32_t size, uint32_t key);
void Encrypt(uint32_t *castBlock, uint32_t size, uint32_t key);
uint32_t Hash(const char *s, int type);
uint32_t PkwareCompress(byte *srcData, uint32_t size);
uint32_t PkwareDecompress(byte *inBuff, uint32_t recvSize, size_t maxBytes);

} // namespace devilution
