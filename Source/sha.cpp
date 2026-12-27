/**
 * @file sha.cpp
 *
 * Implementation of functionality for calculating X-SHA-1 (a flawed implementation of SHA-1).
 */
#include "all.h"
#if VERSION == 100
PAD_NAMES(sha, 0, 0, 0, 1)
#endif

/**
 *  Define the SHA1 circular left shift macro
 */
#define SHA1CircularShift(bits, word) \
	(((word) << (bits)) | ((word) >> (32 - (bits))))

SHA1Context sgSHA1[3] ZERO;

#if VERSION == 100
PAD_NAMES(sha_SHA1Init, 0, 1, b, 5)
#endif
static void SHA1Init(SHA1Context *context)
{
	context->state[0] = 0x67452301;
	context->state[1] = 0xEFCDAB89;
	context->state[2] = 0x98BADCFE;
	context->state[3] = 0x10325476;
	context->state[4] = 0xC3D2E1F0;
	context->count[0] = 0;
	context->count[1] = 0;
}

// Global Optimizations (/Og) cause the compiler to interpret
// `SHA1CircularShift(5, A)` as `ror edx, 0x1b`, as if A were an unsigned integer.
// This results in save files being incompatible between vanilla and MSVC Release builds.
#if (_MSC_VER >= 1930) && NDEBUG
#pragma optimize("g", off)
#endif

#if HELLFIRE >= 101
PAD_NAMES(sha_SHA1ProcessMessageBlock, 0, 0, 7, 8)
#endif
static void SHA1ProcessMessageBlock(SHA1Context *context)
{
#ifdef HELLFIRE
	int A, B, C, D, E;
	int *buf;
	int i;
	int unused;
	int temp;
	int W[80];

	buf = (int *)context->buffer;
#elif VERSION >= 107
	int W[80];
	int A, B, C, D, E;
	int temp;
	int i;
	int *buf;

	buf = (int *)context->buffer;
#elif VERSION >= 105
	int W[80];
	int temp;
	int i;
	int A, B, C, D, E;
	int *buf;

	buf = (int *)context->buffer;
#else
	int i, temp;
	int W[80];
	int A, B, C, D, E;

	int *buf = (int *)context->buffer;
#endif
	for (i = 0; i < 16; i++)
		W[i] = *buf++;

	for (i = 16; i < 80; i++) {
		W[i] = W[i - 16] ^ W[i - 14] ^ W[i - 8] ^ W[i - 3];
	}

	A = context->state[0];
	B = context->state[1];
	C = context->state[2];
	D = context->state[3];
	E = context->state[4];

	for (i = 0; i < 20; i++) {
		temp = SHA1CircularShift(5, A) + ((B & C) | ((~B) & D)) + E + W[i] + 0x5A827999;
		E = D;
		D = C;
		C = SHA1CircularShift(30, B);
		B = A;
		A = temp;
	}

	for (i = 20; i < 40; i++) {
		temp = SHA1CircularShift(5, A) + (B ^ C ^ D) + E + W[i] + 0x6ED9EBA1;
		E = D;
		D = C;
		C = SHA1CircularShift(30, B);
		B = A;
		A = temp;
	}

	for (i = 40; i < 60; i++) {
		temp = SHA1CircularShift(5, A) + ((B & C) | (B & D) | (C & D)) + E + W[i] + 0x8F1BBCDC;
		E = D;
		D = C;
		C = SHA1CircularShift(30, B);
		B = A;
		A = temp;
	}

	for (i = 60; i < 80; i++) {
		temp = SHA1CircularShift(5, A) + (B ^ C ^ D) + E + W[i] + 0xCA62C1D6;
		E = D;
		D = C;
		C = SHA1CircularShift(30, B);
		B = A;
		A = temp;
	}

	context->state[0] += A;
	context->state[1] += B;
	context->state[2] += C;
	context->state[3] += D;
	context->state[4] += E;

	for (i = 0; i < 80; i++)
		W[i] = 0;
}

#if (_MSC_VER >= 1930) && NDEBUG
#pragma optimize("g", on)
#endif

#if VERSION == 104 && !defined(HELLFIRE)
PAD_NAMES(sha_SHA1Input, 0, 0, 0, 3)
#endif
static void SHA1Input(SHA1Context *context, const char *message_array, int len)
{
	if (context->count[0] + 8 * len < context->count[0])
		context->count[1]++;

	context->count[0] += 8 * len;
	context->count[1] += len >> 29;

	while (len >= 64) {
		memcpy(context->buffer, message_array, sizeof(context->buffer));
		SHA1ProcessMessageBlock(context);
		message_array += 64;
		len -= 64;
	}
}

void SHA1Clear()
{
	ZeroMemory(sgSHA1, sizeof(sgSHA1));
}

void SHA1Result(int n, char Message_Digest[SHA1HashSize])
{
	DWORD *Message_Digest_Block;
	int i;

	if (Message_Digest) {
		Message_Digest_Block = (DWORD *)Message_Digest;
		for (i = 0; i < 5; i++) {
			*Message_Digest_Block = sgSHA1[n].state[i];
			Message_Digest_Block++;
		}
	}
}

void SHA1Calculate(int n, const char *data, char Message_Digest[SHA1HashSize])
{
	SHA1Input(&sgSHA1[n], data, 64);
	if (Message_Digest)
		SHA1Result(n, Message_Digest);
}

void SHA1Reset(int n)
{
	SHA1Init(&sgSHA1[n]);
}
