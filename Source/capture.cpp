/**
 * @file capture.cpp
 *
 * Implementation of the screenshot function.
 */
#include "all.h"
#if HELLFIRE >= 101
PAD_NAMES(capture, 0, 0, 3, f)
#endif

static const char szScreenFind[] = "screen??.PCX";
static const char szScreenName[] = "screen%02d.PCX";

#if VERSION == 100
PAD_NAMES(capture_CaptureHdr, 0, 0, 0, 9)
#endif
/**
 * @brief Write the PCX-file header
 * @param hFile File handler for the PCX file.
 * @param width Image width
 * @param height Image height
 * @return True on success
 */
static BOOL CaptureHdr(HANDLE hFile, short width, short height)
{
	DWORD lpNumBytes;
	PCXHEADER Buffer;

	memset(&Buffer, 0, sizeof(Buffer));
	Buffer.Manufacturer = 10;
	Buffer.Version = 5;
	Buffer.Encoding = 1;
	Buffer.BitsPerPixel = 8;
	Buffer.Xmax = width - 1;
#if !defined(HELLFIRE) && VERSION < 105
	Buffer.HDpi = width;
#endif
	Buffer.Ymax = height - 1;
#if defined(HELLFIRE) || VERSION >= 105
	Buffer.HDpi = width;
#endif
	Buffer.VDpi = height;
	Buffer.NPlanes = 1;
	Buffer.BytesPerLine = width;

	return WriteFile(hFile, &Buffer, sizeof(Buffer), &lpNumBytes, NULL) && lpNumBytes == sizeof(Buffer);
}

/**
 * @brief Write the current ingame palette to the PCX file
 * @param hFile File handler for the PCX file.
 * @param palette Current palette
 * @return True if successful, else false
 */
static BOOL CapturePal(HANDLE hFile, PALETTEENTRY *palette)
{
	DWORD NumberOfBytesWritten;
	BYTE pcx_palette[1 + 256 * 3];
	int i;

	pcx_palette[0] = 12;
	for (i = 0; i < 256; i++) {
		pcx_palette[1 + 3 * i + 0] = palette[i].peRed;
		pcx_palette[1 + 3 * i + 1] = palette[i].peGreen;
		pcx_palette[1 + 3 * i + 2] = palette[i].peBlue;
	}

	return WriteFile(hFile, pcx_palette, sizeof(pcx_palette), &NumberOfBytesWritten, NULL) && NumberOfBytesWritten == sizeof(pcx_palette);
}

/**
 * @brief RLE compress the pixel data
 * @param src Raw pixel buffer
 * @param dst Output buffer
 * @param width Width of pixel buffer

 * @return Output buffer
 */
static BYTE *CaptureEnc(BYTE *src, BYTE *dst, int width)
{
	int rleLength;

	do {
		BYTE rlePixel = *src;
		*src++;
		rleLength = 1;

		width--;

		while (rlePixel == *src) {
			if (rleLength >= 63)
				break;
			if (!width)
				break;
			rleLength++;

			width--;
			src++;
		}

		if (rleLength > 1 || rlePixel > 0xBF) {
			rleLength |= 0xC0;
			*dst++ = rleLength;
		}

		*dst++ = rlePixel;
	} while (width);

	return dst;
}

#if VERSION == 100
PAD_NAMES(capture_CapturePix, 0, 0, 0, f)
#elif VERSION == 104 && !defined(HELLFIRE)
PAD_NAMES(capture_CapturePix, 0, 0, 0, d)
#endif
/**
 * @brief Write the pixel data to the PCX file
 * @param hFile File handler for the PCX file.
 * @param width Image width
 * @param height Image height
 * @param stride Buffer width
 * @param pixels Raw pixel buffer
 * @return True if successful, else false
 */
static BOOL CapturePix(HANDLE hFile, WORD width, WORD height, WORD stride, BYTE *pixels)
{
	int writeSize;
	DWORD lpNumBytes;
	BYTE *pBuffer, *pBufferEnd;

	pBuffer = (BYTE *)DiabloAllocPtr(2 * width);
	while (height--) {
		pBufferEnd = CaptureEnc(pixels, pBuffer, width);
		pixels += stride;
		writeSize = pBufferEnd - pBuffer;
		if (!WriteFile(hFile, pBuffer, writeSize, &lpNumBytes, NULL))
			return FALSE;
		if (lpNumBytes != writeSize)
			return FALSE;
	}
	mem_free_dbg(pBuffer);
	return TRUE;
}

static HANDLE CaptureFile(char *dst_path)
{
	BOOLEAN num_used[100];
	int free_num, hFind;
	struct _finddata_t finder;

	memset(num_used, FALSE, sizeof(num_used));
	hFind = _findfirst(szScreenFind, &finder);
	if (hFind != -1) {
		do {
			if (isdigit(finder.name[6]) && isdigit(finder.name[7])) {
				free_num = 10 * (finder.name[6] - '0');
				free_num += (finder.name[7] - '0');
				num_used[free_num] = TRUE;
			}
		} while (_findnext(hFind, &finder) == 0);
	}

	for (free_num = 0; free_num < 100; free_num++) {
		if (!num_used[free_num]) {
			sprintf(dst_path, szScreenName, free_num);
			return CreateFile(dst_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		}
	}

	return INVALID_HANDLE_VALUE;
}

/**
 * @brief Make a red version of the given palette and apply it to the screen.
 * @param pal The original palette
 */
static void RedPalette(PALETTEENTRY *pal)
{
	PALETTEENTRY red[256];
	int i;

	for (i = 0; i < 256; i++) {
		red[i].peRed = pal[i].peRed;
		red[i].peGreen = 0;
		red[i].peBlue = 0;
		red[i].peFlags = 0;
	}

	lpDDPal->SetEntries(0, 0, 256, red);
}

/**
 * @brief Save the current screen to a screen??.PCX (00-99) in file if available, then make the screen red for 200ms.

 */
void CaptureScreen()
{
	HANDLE hObject;
	PALETTEENTRY palette[256];
	char FileName[MAX_PATH];
	BOOL success;

	hObject = CaptureFile(FileName);
	if (hObject != INVALID_HANDLE_VALUE) {
		DrawAndBlit();
		lpDDPal->GetEntries(0, 0, 256, palette);
		RedPalette(palette);

		lock_buf(2);
		assert(gpBuffer);
		success = CaptureHdr(hObject, SCREEN_WIDTH, SCREEN_HEIGHT);
		if (success) {
			success = CapturePix(hObject, SCREEN_WIDTH, SCREEN_HEIGHT, BUFFER_WIDTH, &gpBuffer[SCREENXY(0, 0)]);
		}
		if (success) {
			success = CapturePal(hObject, palette);
		}
		unlock_buf(2);
		CloseHandle(hObject);

		if (!success)
			DeleteFile(FileName);

		Sleep(300);
		lpDDPal->SetEntries(0, 0, 256, palette);
	}
}
