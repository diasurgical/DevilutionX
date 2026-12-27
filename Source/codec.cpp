/**
 * @file codec.cpp
 *
 * Implementation of save game encryption algorithm.
 */
#include "all.h"

typedef struct CodecSignature {
	DWORD checksum;
	BYTE error;
	BYTE last_chunk_size;
	WORD unused;
} CodecSignature;

#define BLOCKSIZE 64

#if VERSION == 100
PAD_NAMES(codec_j_SHA1Clear, 0, 0, 0, 2)
#endif
static void j_SHA1Clear()
{
	SHA1Clear();
}

static void codec_init_key(int unused, const char *pszPassword)
{
	char digest[SHA1HashSize];
	char *keyInit;
	int n, ch, i;
	char pw[64];
	char key[136]; // last 64 bytes are the SHA1

	srand(0x7058);

	keyInit = key;
	i = sizeof(key);
	while (i--) {
		*keyInit = rand();
		keyInit++;
	}
	ch = 0;
	for (i = 0; i < 64; i++) {
		if (!pszPassword[ch])
			ch = 0;
		pw[i] = pszPassword[ch];
		ch++;
	}
	SHA1Reset(0);
	SHA1Calculate(0, pw, digest);
	SHA1Clear();
	for (i = 0; i < sizeof(key); i++)
		key[i] ^= digest[i % SHA1HashSize];
	ZeroMemory(pw, sizeof(pw));
	ZeroMemory(digest, sizeof(digest));
	for (n = 0; n < 3; n++) {
		SHA1Reset(n);
		SHA1Calculate(n, &key[72], NULL);
	}
	ZeroMemory(key, sizeof(key));
}

int codec_decode(BYTE *pbSrcDst, DWORD size, const char *pszPassword)
{
	char buf[128];
	CodecSignature *sig;

	assert(pbSrcDst);
	assert(pszPassword);
	codec_init_key(0, pszPassword);
	if (size <= sizeof(CodecSignature))
		return 0;
	size -= sizeof(CodecSignature);
	if (size % BLOCKSIZE != 0)
		return 0;
	for (int i = size; i != 0; pbSrcDst += BLOCKSIZE, i -= BLOCKSIZE) {
		char dst[SHA1HashSize];
		memcpy(buf, pbSrcDst, BLOCKSIZE);
		SHA1Result(0, dst);
		for (int j = 0; j < BLOCKSIZE; j++) {
			buf[j] ^= dst[j % SHA1HashSize];
		}
		SHA1Calculate(0, buf, NULL);
		ZeroMemory(dst, sizeof(dst));
		memcpy(pbSrcDst, buf, BLOCKSIZE);
	}

	ZeroMemory(buf, sizeof(buf));
	sig = (CodecSignature *)pbSrcDst;
	if (sig->error > 0) {
		goto error;
	}

	{
		char dst[SHA1HashSize];

		SHA1Result(0, dst);
		if (sig->checksum != *(DWORD *)dst) {
			ZeroMemory(dst, sizeof(dst));
			goto error;
		}
	}

	size += sig->last_chunk_size - BLOCKSIZE;
	j_SHA1Clear();
	return size;
error:
	j_SHA1Clear();
	return 0;
}

DWORD codec_get_encoded_len(DWORD dwSrcBytes)
{
	assert(dwSrcBytes);
	if (dwSrcBytes % BLOCKSIZE != 0)
		dwSrcBytes += BLOCKSIZE - (dwSrcBytes % BLOCKSIZE);
	return dwSrcBytes + sizeof(CodecSignature);
}

void codec_encode(BYTE *pbSrcDst, DWORD size, int size_64, const char *pszPassword)
{
	char buf[128];
	char tmp[SHA1HashSize];
	char dst[SHA1HashSize];
	DWORD chunk;
	DWORD last_chunk;
	CodecSignature *sig;

	assert(pbSrcDst);
	assert(pszPassword);
	if (size_64 != codec_get_encoded_len(size))
		app_fatal("Invalid encode parameters");
	codec_init_key(1, pszPassword);

	last_chunk = 0;
	while (size != 0) {
		chunk = size < BLOCKSIZE ? size : BLOCKSIZE;
		memcpy(buf, pbSrcDst, chunk);
		if (chunk < BLOCKSIZE)
			ZeroMemory(buf + chunk, BLOCKSIZE - chunk);
		SHA1Result(0, dst);
		SHA1Calculate(0, buf, NULL);
		for (int j = 0; j < BLOCKSIZE; j++) {
			buf[j] ^= dst[j % SHA1HashSize];
		}
		ZeroMemory(dst, sizeof(dst));
		memcpy(pbSrcDst, buf, BLOCKSIZE);
		pbSrcDst += BLOCKSIZE;
		size -= chunk;
		last_chunk = chunk;
	}
	ZeroMemory(buf, sizeof(buf));
	SHA1Result(0, tmp);
	sig = (CodecSignature *)pbSrcDst;
	sig->checksum = *(DWORD *)&tmp[0];
	sig->error = 0;
	sig->last_chunk_size = last_chunk;
	sig->unused = 0;
	j_SHA1Clear();
}
