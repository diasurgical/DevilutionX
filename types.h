/**
 * @file types.h
 *
 * Include OS headers and set compiler state.
 */
#ifndef _TYPES_H
#define _TYPES_H

#define WIN32_LEAN_AND_MEAN
#if HELLFIRE >= 101
#define NOCLIPBOARD
#define NODEFERWINDOWPOS
#define NOMCX
#define NOSCROLL
#endif

#include "resource.h"

#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef HELLFIRE
#ifdef __cplusplus
extern "C" int myplr;
#else
extern int myplr;
#endif
#endif
#include <ddraw.h>
#include <dsound.h>
#include <io.h>
#include <limits.h>
#include <math.h>
#include <time.h>
#include <process.h>
#if VERSION < 105 || VERSION >= 108
#include <shlobj.h>
#endif
#include <shellapi.h>

#ifdef __GNUC__
#include <ctype.h>
// mingw-w64 only defines min/max for C
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#endif

// tell Visual C++ to shut the hell up
#ifdef _MSC_VER
#pragma warning(disable : 4305) // truncation of int
#pragma warning(disable : 4018) // signed/unsigned mismatch
#pragma warning(disable : 4700) // used without having been initialized
#pragma warning(disable : 4244) // conversion loss
#pragma warning(disable : 4146) // negative unsigned
#pragma warning(disable : 4996) // deprecation warning
#pragma warning(disable : 4309) // VC2017: truncation of constant value
#pragma warning(disable : 4267) // VC2017: conversion from 'size_t' to 'char'
#pragma warning(disable : 4302) // VC2017: type cast truncation
#pragma warning(disable : 4334) // VC2017: result of 32-bit shift implicitly converted to 64 bits
#endif

#include "defs.h"
#if VERSION == 107
// The names of the headers 1.05 and 1.07 had before ours, MakefileVC adds each file's own (PAD_HDR)
PAD_NAMES(types, 0, 5, 8, 0)
#ifndef PAD_LOW
PAD_NAMES(types_main, 0, 6, 0, 0)
#endif
#endif
#if (VERSION > 100 && VERSION <= 105 && !defined(HELLFIRE)) || VERSION == 107
#if PAD_HDR & 1
PAD_NAMES(types_1, 0, 0, 0, 1)
#endif
#if PAD_HDR & 2
PAD_NAMES(types_2, 0, 0, 0, 2)
#endif
#if PAD_HDR & 4
PAD_NAMES(types_4, 0, 0, 0, 4)
#endif
#if PAD_HDR & 8
PAD_NAMES(types_8, 0, 0, 0, 8)
#endif
#if PAD_HDR & 16
PAD_NAMES(types_16, 0, 0, 1, 0)
#endif
#if PAD_HDR & 32
PAD_NAMES(types_32, 0, 0, 2, 0)
#endif
#if PAD_HDR & 64
PAD_NAMES(types_64, 0, 0, 4, 0)
#endif
#if PAD_HDR & 128
PAD_NAMES(types_128, 0, 0, 8, 0)
#endif
#if PAD_HDR & 256
PAD_NAMES(types_256, 0, 1, 0, 0)
#endif
#if PAD_HDR & 512
PAD_NAMES(types_512, 0, 2, 0, 0)
#endif
#if PAD_HDR & 1024
PAD_NAMES(types_1024, 0, 4, 0, 0)
#endif
#if PAD_HDR & 2048
PAD_NAMES(types_2048, 0, 8, 0, 0)
#endif
#if PAD_HDR & 4096
PAD_NAMES(types_4096, 1, 0, 0, 0)
#endif
#endif
#include "enums.h"
#include "structs.h"

#if (_MSC_VER >= 800) && (_MSC_VER <= 1200)
#define USE_ASM
#endif

// If defined, use copy protection [Default -> Defined]
#if !defined(_DEBUG) && !defined(SPAWN)
#define COPYPROT
#endif

// If defined, don't reload for debuggers [Default -> Undefined]
// Note that with patch 1.03 the command line was hosed, this is required to pass arguments to the game
#ifdef _DEBUG
#define DEBUGGER
#endif

// If defined, don't fry the CPU [Default -> Undefined]
#ifdef _DEBUG
#define SLEEPFIX
#endif

// If defined, fix palette glitch in Windows Vista+ [Default -> Undefined]
//#define COLORFIX

#endif
