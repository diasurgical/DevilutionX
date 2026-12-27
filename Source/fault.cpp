/**
 * @file fault.cpp
 *
 * Implementation of exception logging functionality.
 */
#include "all.h"

#if VERSION >= 103
static const char szUnknown[] = "*unknown*";

typedef struct STACK_FRAME {
	struct STACK_FRAME *pNext;
	void *pCallRet;
} STACK_FRAME;

int sgFault ZERO;
LPTOP_LEVEL_EXCEPTION_FILTER lpTopLevelExceptionFilter ZERO;
#if VERSION < 105
static char sgszLogFileName[MAX_PATH] ZERO;
static char sgszExceptionName[512] = { 0 };
#endif

#ifndef _MSC_VER
#include <new>
#endif

struct FaultFilter {
	FaultFilter();
};
static LPTOP_LEVEL_EXCEPTION_FILTER fault_reset_filter(void *unused);

static LPTOP_LEVEL_EXCEPTION_FILTER __cdecl fault_cleanup_filter()
{
	return fault_reset_filter(&sgFault);
}

static void fault_init_filter()
{
#ifdef _MSC_VER
	((FaultFilter *)&sgFault)->FaultFilter::FaultFilter();
#else
	new (&sgFault) FaultFilter;
#endif
}

static void fault_cleanup_filter_atexit()
{
	atexit((void(__cdecl *)(void))fault_cleanup_filter);
}

#ifndef _MSC_VER
__attribute__((constructor))
#endif
static void
fault_c_init(void)
{
	fault_init_filter();
	fault_cleanup_filter_atexit();
}

SEG_ALLOCATE(SEGMENT_C_INIT)
_PVFV exception_c_init_funcs[] = { &fault_c_init };

#if VERSION < 105
static void __cdecl fault_printf(HANDLE hFile, const char *pszFmt, ...)
{
	char Buffer[1024];
	DWORD NumberOfBytesWritten, nNumberOfBytesToWrite;
	va_list va;

	va_start(va, pszFmt);
	nNumberOfBytesToWrite = wvsprintf(Buffer, pszFmt, va);
	WriteFile(hFile, Buffer, nNumberOfBytesToWrite, &NumberOfBytesWritten, NULL);
	va_end(va);
}

static BOOL fault_unknown_module(LPCVOID lpAddress, LPSTR lpModuleName, int iMaxLength, int *sectionNum, int *sectionOffset)
{
	MEMORY_BASIC_INFORMATION memInfo;
	PIMAGE_DOS_HEADER dosHeader;
	PIMAGE_NT_HEADERS ntHeader;
	PIMAGE_SECTION_HEADER section;
	DWORD moduleOffset, sectionAddress, sectionEnd;
	DWORD i;

	if (!VirtualQuery(lpAddress, &memInfo, sizeof(memInfo)))
		return FALSE;

	dosHeader = (PIMAGE_DOS_HEADER)memInfo.AllocationBase;
	if (!GetModuleFileName((HMODULE)dosHeader, lpModuleName, iMaxLength))
		return FALSE;

	ntHeader = (PIMAGE_NT_HEADERS)((DWORD)dosHeader + dosHeader->e_lfanew);
	section = IMAGE_FIRST_SECTION(ntHeader);
	moduleOffset = (DWORD)lpAddress - (DWORD)dosHeader;
	for (i = 0; i < ntHeader->FileHeader.NumberOfSections; i++, section++) {
		sectionAddress = section->VirtualAddress;
		sectionEnd = sectionAddress + max(section->SizeOfRawData, section->Misc.VirtualSize);
		if (moduleOffset >= sectionAddress && moduleOffset <= sectionEnd) {
			*sectionNum = i + 1;
			*sectionOffset = moduleOffset - sectionAddress;
			return TRUE;
		}
	}

	return FALSE;
}

static void fault_call_stack(HANDLE hFile, PCONTEXT ctx)
{
	STACK_FRAME *stackFrame, *oldStackFrame;
	void *instr;

	fault_printf(hFile, "\r\nCall stack:\r\n");
	fault_printf(hFile, "Address\tFrame\t Logical addr\tModule\r\n");
	instr = (void *)ctx->Eip;
	stackFrame = (STACK_FRAME *)ctx->Ebp;
	while (TRUE) {
		char szModuleName[MAX_PATH] = "";
		int sectionNumber = 0;
		int sectionOffset = 0;
		fault_unknown_module(instr, szModuleName, MAX_PATH, &sectionNumber, &sectionOffset);
		fault_printf(hFile, "%08X\t%08X\t%04X:%08X %s\r\n", instr, stackFrame, sectionNumber, sectionOffset, szModuleName);

		instr = stackFrame->pCallRet;
		oldStackFrame = stackFrame;
		stackFrame = stackFrame->pNext;

		if ((DWORD)stackFrame % 4 != 0)
			break;
		if (stackFrame <= oldStackFrame)
			break;
		if (IsBadWritePtr(stackFrame, 8))
			break;
	}
}

static const char *fault_get_error_type(DWORD dwMessageId)
{
	switch (dwMessageId) {
	case EXCEPTION_ACCESS_VIOLATION:
		return "ACCESS_VIOLATION";
	case EXCEPTION_DATATYPE_MISALIGNMENT:
		return "DATATYPE_MISALIGNMENT";
	case EXCEPTION_BREAKPOINT:
		return "BREAKPOINT";
	case EXCEPTION_SINGLE_STEP:
		return "SINGLE_STEP";
	case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
		return "ARRAY_BOUNDS_EXCEEDED";
	case EXCEPTION_FLT_DENORMAL_OPERAND:
		return "FLT_DENORMAL_OPERAND";
	case EXCEPTION_FLT_DIVIDE_BY_ZERO:
		return "FLT_DIVIDE_BY_ZERO";
	case EXCEPTION_FLT_INEXACT_RESULT:
		return "FLT_INEXACT_RESULT";
	case EXCEPTION_FLT_INVALID_OPERATION:
		return "FLT_INVALID_OPERATION";
	case EXCEPTION_FLT_OVERFLOW:
		return "FLT_OVERFLOW";
	case EXCEPTION_FLT_STACK_CHECK:
		return "FLT_STACK_CHECK";
	case EXCEPTION_FLT_UNDERFLOW:
		return "FLT_UNDERFLOW";
	case EXCEPTION_INT_DIVIDE_BY_ZERO:
		return "INT_DIVIDE_BY_ZERO";
	case EXCEPTION_INT_OVERFLOW:
		return "INT_OVERFLOW";
	case EXCEPTION_PRIV_INSTRUCTION:
		return "PRIV_INSTRUCTION";
	case EXCEPTION_IN_PAGE_ERROR:
		return "IN_PAGE_ERROR";
	case EXCEPTION_ILLEGAL_INSTRUCTION:
		return "ILLEGAL_INSTRUCTION";
	case EXCEPTION_NONCONTINUABLE_EXCEPTION:
		return "NONCONTINUABLE_EXCEPTION";
	case EXCEPTION_STACK_OVERFLOW:
		return "STACK_OVERFLOW";
	case EXCEPTION_INVALID_DISPOSITION:
		return "INVALID_DISPOSITION";
	case EXCEPTION_GUARD_PAGE:
		return "GUARD_PAGE";
	case EXCEPTION_INVALID_HANDLE:
		return "INVALID_HANDLE";
	}

	FormatMessage(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, GetModuleHandle("NTDLL.DLL"), dwMessageId, 0, sgszExceptionName, sizeof(sgszExceptionName), NULL);
	return sgszExceptionName;
}

static void fault_write_log(HANDLE hFile, PEXCEPTION_POINTERS ExceptionInfo)
{
	PEXCEPTION_RECORD xcpt;
	char szModuleName[MAX_PATH];
	int sectionNumber, sectionOffset;
	PCONTEXT ctx;

	xcpt = ExceptionInfo->ExceptionRecord;
	fault_printf(hFile, "Exception code: %08X %s\r\n", xcpt->ExceptionCode, fault_get_error_type(xcpt->ExceptionCode));

	fault_unknown_module(xcpt->ExceptionAddress, szModuleName, MAX_PATH, &sectionNumber, &sectionOffset);
	fault_printf(hFile, "Fault address:\t%08X %02X:%08X %s\r\n", xcpt->ExceptionAddress, sectionNumber, sectionOffset, szModuleName);

	ctx = ExceptionInfo->ContextRecord;

	fault_printf(hFile, "\r\nRegisters:\r\n");
	fault_printf(
	    hFile,
	    "EAX:%08X\r\nEBX:%08X\r\nECX:%08X\r\nEDX:%08X\r\nESI:%08X\r\nEDI:%08X\r\n",
	    ctx->Eax,
	    ctx->Ebx,
	    ctx->Ecx,
	    ctx->Edx,
	    ctx->Esi,
	    ctx->Edi);
	fault_printf(hFile, "CS:EIP:%04X:%08X\r\n", ctx->SegCs, ctx->Eip);
	fault_printf(hFile, "SS:ESP:%04X:%08X\tEBP:%08X\r\n", ctx->SegSs, ctx->Esp, ctx->Ebp);
	fault_printf(hFile, "DS:%04X\tES:%04X\tFS:%04X\tGS:%04X\r\n", ctx->SegDs, ctx->SegEs, ctx->SegFs, ctx->SegGs);

	fault_printf(hFile, "Flags:%08X\r\n", ctx->EFlags);
	fault_call_stack(hFile, ctx);

	fault_printf(hFile, "\r\n");
}

LONG __stdcall TopLevelExceptionFilter(PEXCEPTION_POINTERS ExceptionInfo)
{
	HANDLE hFile;
	char *pszName;
	int i;

	for (i = 0; i < 2; i++) {
		hFile = CreateFile(sgszLogFileName, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_FLAG_WRITE_THROUGH, NULL);
		if (hFile != INVALID_HANDLE_VALUE)
			break;
		pszName = strrchr(sgszLogFileName, '\\');
		if (pszName == NULL)
			break;
		char szPath[MAX_PATH] = "c:\\";
		strcat(szPath, pszName);
		strcpy(sgszLogFileName, szPath);
	}

	if (hFile != INVALID_HANDLE_VALUE) {
		SetFilePointer(hFile, 0, NULL, FILE_END);
		fault_write_log(hFile, ExceptionInfo);
		CloseHandle(hFile);
	}

	if (lpTopLevelExceptionFilter)
		return lpTopLevelExceptionFilter(ExceptionInfo);
	return EXCEPTION_CONTINUE_SEARCH;
}

FaultFilter::FaultFilter()
{
	char *pszExt;

	lpTopLevelExceptionFilter = SetUnhandledExceptionFilter((LPTOP_LEVEL_EXCEPTION_FILTER)TopLevelExceptionFilter);
	GetModuleFileName(NULL, sgszLogFileName, sizeof(sgszLogFileName));
	pszExt = strrchr(sgszLogFileName, '.');
	if (pszExt != NULL) {
		pszExt++;
		if (strlen(pszExt) >= 3)
			strcpy(pszExt, "ERR");
	}
	DeleteFile(sgszLogFileName);
}
#else
static void fault_hex_format(BYTE *ptr, DWORD numBytes)
{
	DWORD i, bytesRead;
	const char *fmt;

	while (numBytes > 0) {
		if (numBytes < 16)
			bytesRead = numBytes;
		else
			bytesRead = 16;

		if (IsBadReadPtr(ptr, bytesRead))
			break;

		log_printf("0x%08x: ", ptr);

		for (i = 0; i < 16; ++i) {
			fmt = "%02x ";
			if (i >= bytesRead)
				fmt = "   ";
			log_printf(fmt, ptr[i]);
			if (i % 4 == 3)
				log_printf(" ");
		}

		for (i = 0; i < bytesRead; i++) {
			log_printf("%c", isprint(ptr[i]) ? ptr[i] : '.');
		}

		log_printf("\r\n");
		ptr += bytesRead;
		numBytes -= bytesRead;
	}
	log_printf("\r\n");
}

static void fault_unknown_module(LPCVOID lpAddress, LPSTR lpModuleName, int iMaxLength, int *sectionNum, int *sectionOffset)
{
	MEMORY_BASIC_INFORMATION memInfo;
	PIMAGE_DOS_HEADER dosHeader;
	LONG ntOffset;
	PIMAGE_NT_HEADERS ntHeader;
	PIMAGE_SECTION_HEADER section;
	DWORD numSections, moduleOffset, sectionAddress, sectionEnd;
	int i;

	lstrcpyn(lpModuleName, szUnknown, iMaxLength);
	*sectionNum = 0;
	*sectionOffset = 0;

	if (!VirtualQuery(lpAddress, &memInfo, sizeof(memInfo)))
		return;

	dosHeader = (PIMAGE_DOS_HEADER)memInfo.AllocationBase;
	if (!memInfo.AllocationBase)
		dosHeader = (PIMAGE_DOS_HEADER)GetModuleHandle(0);

	if (!GetModuleFileName((HMODULE)dosHeader, lpModuleName, iMaxLength)) {
		lstrcpyn(lpModuleName, szUnknown, iMaxLength);
		return;
	}

	if (dosHeader && dosHeader->e_magic == IMAGE_DOS_SIGNATURE) {
		ntOffset = dosHeader->e_lfanew;
		if (ntOffset) {
			ntHeader = (PIMAGE_NT_HEADERS)((DWORD)dosHeader + ntOffset);
			if (ntHeader->Signature == IMAGE_NT_SIGNATURE) {
				section = IMAGE_FIRST_SECTION(ntHeader);
				numSections = ntHeader->FileHeader.NumberOfSections;
				moduleOffset = (BYTE *)lpAddress - (BYTE *)dosHeader;
				for (i = 0; i < numSections; i++, section++) {
					sectionAddress = section->VirtualAddress;
					sectionEnd = sectionAddress + max(section->SizeOfRawData, section->Misc.VirtualSize);
					if (moduleOffset >= sectionAddress && moduleOffset <= sectionEnd) {
						*sectionNum = i + 1;
						*sectionOffset = moduleOffset - sectionAddress;
						return;
					}
				}
			}
		}
	}
}

static void fault_call_stack(void *instr, STACK_FRAME *stackFrame)
{
	STACK_FRAME *oldStackFrame;
	char szModuleName[MAX_PATH];
	int sectionNumber, sectionOffset;

	log_printf("Call stack:\r\nAddress  Frame    Logical addr  Module\r\n");
	while (TRUE) {
		fault_unknown_module(instr, szModuleName, MAX_PATH, &sectionNumber, &sectionOffset);
		log_printf("%08X %08X %04X:%08X %s\r\n", instr, stackFrame, sectionNumber, sectionOffset, szModuleName);

		if (IsBadWritePtr(stackFrame, 8))
			break;

		instr = stackFrame->pCallRet;
		oldStackFrame = stackFrame;
		stackFrame = stackFrame->pNext;

		if ((DWORD)stackFrame % 4 != 0)
			break;
		if (stackFrame <= oldStackFrame)
			break;
		if (IsBadWritePtr(stackFrame, 8))
			break;
	}

	log_printf("\r\n");
}

static char *fault_get_error_type(DWORD dwMessageId, LPSTR lpString1, DWORD nSize)
{
	const char *s;

	switch (dwMessageId) {
#if VERSION == 105
	case EXCEPTION_DATATYPE_MISALIGNMENT:
		s = "DATATYPE_MISALIGNMENT";
		break;
	case EXCEPTION_BREAKPOINT:
		s = "BREAKPOINT";
		break;
	case EXCEPTION_SINGLE_STEP:
		s = "SINGLE_STEP";
		break;
	case EXCEPTION_GUARD_PAGE:
		s = "GUARD_PAGE";
		break;
	case EXCEPTION_ACCESS_VIOLATION:
		s = "ACCESS_VIOLATION";
		break;
	case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
		s = "ARRAY_BOUNDS_EXCEEDED";
		break;
	case EXCEPTION_FLT_DENORMAL_OPERAND:
		s = "FLT_DENORMAL_OPERAND";
		break;
	case EXCEPTION_FLT_DIVIDE_BY_ZERO:
		s = "FLT_DIVIDE_BY_ZERO";
		break;
	case EXCEPTION_FLT_INEXACT_RESULT:
		s = "FLT_INEXACT_RESULT";
		break;
	case EXCEPTION_FLT_INVALID_OPERATION:
		s = "FLT_INVALID_OPERATION";
		break;
	case EXCEPTION_FLT_OVERFLOW:
		s = "FLT_OVERFLOW";
		break;
	case EXCEPTION_FLT_STACK_CHECK:
		s = "FLT_STACK_CHECK";
		break;
	case EXCEPTION_FLT_UNDERFLOW:
		s = "FLT_UNDERFLOW";
		break;
	case EXCEPTION_INT_DIVIDE_BY_ZERO:
		s = "INT_DIVIDE_BY_ZERO";
		break;
	case EXCEPTION_INT_OVERFLOW:
		s = "INT_OVERFLOW";
		break;
	case EXCEPTION_PRIV_INSTRUCTION:
		s = "PRIV_INSTRUCTION";
		break;
	case EXCEPTION_IN_PAGE_ERROR:
		s = "IN_PAGE_ERROR";
		break;
	case EXCEPTION_ILLEGAL_INSTRUCTION:
		s = "ILLEGAL_INSTRUCTION";
		break;
	case EXCEPTION_NONCONTINUABLE_EXCEPTION:
		s = "NONCONTINUABLE_EXCEPTION";
		break;
	case EXCEPTION_STACK_OVERFLOW:
		s = "STACK_OVERFLOW";
		break;
	case EXCEPTION_INVALID_DISPOSITION:
		s = "INVALID_DISPOSITION";
		break;
	case EXCEPTION_INVALID_HANDLE:
		s = "INVALID_HANDLE";
		break;
#else
	case EXCEPTION_STACK_OVERFLOW:
		s = "STACK_OVERFLOW";
		break;
#if VERSION < 108
	case EXCEPTION_FLT_DENORMAL_OPERAND:
		s = "FLT_DENORMAL_OPERAND";
		break;
#endif
	case EXCEPTION_FLT_DIVIDE_BY_ZERO:
		s = "FLT_DIVIDE_BY_ZERO";
		break;
	case EXCEPTION_FLT_INEXACT_RESULT:
		s = "FLT_INEXACT_RESULT";
		break;
	case EXCEPTION_FLT_INVALID_OPERATION:
		s = "FLT_INVALID_OPERATION";
		break;
	case EXCEPTION_FLT_OVERFLOW:
		s = "FLT_OVERFLOW";
		break;
	case EXCEPTION_FLT_STACK_CHECK:
		s = "FLT_STACK_CHECK";
		break;
	case EXCEPTION_FLT_UNDERFLOW:
		s = "FLT_UNDERFLOW";
		break;
	case EXCEPTION_INT_DIVIDE_BY_ZERO:
		s = "INT_DIVIDE_BY_ZERO";
		break;
	case EXCEPTION_INT_OVERFLOW:
		s = "INT_OVERFLOW";
		break;
	case EXCEPTION_PRIV_INSTRUCTION:
		s = "PRIV_INSTRUCTION";
		break;
#if VERSION >= 108
	case EXCEPTION_FLT_DENORMAL_OPERAND:
		s = "FLT_DENORMAL_OPERAND";
		break;
#endif
	case EXCEPTION_INVALID_HANDLE:
		s = "INVALID_HANDLE";
		break;
	case EXCEPTION_ILLEGAL_INSTRUCTION:
		s = "ILLEGAL_INSTRUCTION";
		break;
	case EXCEPTION_NONCONTINUABLE_EXCEPTION:
		s = "NONCONTINUABLE_EXCEPTION";
		break;
	case EXCEPTION_INVALID_DISPOSITION:
		s = "INVALID_DISPOSITION";
		break;
	case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
		s = "ARRAY_BOUNDS_EXCEEDED";
		break;
	case EXCEPTION_IN_PAGE_ERROR:
		s = "IN_PAGE_ERROR";
		break;
	case EXCEPTION_GUARD_PAGE:
		s = "GUARD_PAGE";
		break;
	case EXCEPTION_DATATYPE_MISALIGNMENT:
		s = "DATATYPE_MISALIGNMENT";
		break;
	case EXCEPTION_BREAKPOINT:
		s = "BREAKPOINT";
		break;
	case EXCEPTION_SINGLE_STEP:
		s = "SINGLE_STEP";
		break;
	case EXCEPTION_ACCESS_VIOLATION:
		s = "ACCESS_VIOLATION";
		break;
#endif
	default:
		if (FormatMessage(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, (LPCVOID)GetModuleHandle("NTDLL.DLL"), dwMessageId, 0, lpString1, nSize, NULL)) {
			return lpString1;
		}
		s = szUnknown;
		break;
	}
	lstrcpyn(lpString1, s, nSize);
	return lpString1;
}

LONG __stdcall TopLevelExceptionFilter(PEXCEPTION_POINTERS ExceptionInfo)
{
	PEXCEPTION_RECORD xcpt;
	char szExceptionNameBuf[MAX_PATH];
	char szModuleName[MAX_PATH];
	char *pszExceptionName;
	int sectionNumber, sectionOffset;
	PCONTEXT ctx;

	log_dump_computer_info();
	xcpt = ExceptionInfo->ExceptionRecord;
	pszExceptionName = fault_get_error_type(ExceptionInfo->ExceptionRecord->ExceptionCode, szExceptionNameBuf, sizeof(szExceptionNameBuf));
	log_printf("Exception code: %08X %s\r\n", xcpt->ExceptionCode, pszExceptionName);

	fault_unknown_module(xcpt->ExceptionAddress, szModuleName, MAX_PATH, &sectionNumber, &sectionOffset);
	log_printf("Fault address:\t%08X %02X:%08X %s\r\n", xcpt->ExceptionAddress, sectionNumber, sectionOffset, szModuleName);

	ctx = ExceptionInfo->ContextRecord;

	log_printf("\r\nRegisters:\r\n");
	log_printf(
	    "EAX:%08X\r\nEBX:%08X\r\nECX:%08X\r\nEDX:%08X\r\nESI:%08X\r\nEDI:%08X\r\n",
	    ctx->Eax,
	    ctx->Ebx,
	    ctx->Ecx,
	    ctx->Edx,
	    ctx->Esi,
	    ctx->Edi);
	log_printf("CS:EIP:%04X:%08X\r\n", ctx->SegCs, ctx->Eip);
	log_printf("SS:ESP:%04X:%08X EBP:%08X\r\n", ctx->SegSs, ctx->Esp, ctx->Ebp);
	log_printf("DS:%04X ES:%04X FS:%04X GS:%04X\r\n", ctx->SegDs, ctx->SegEs, ctx->SegFs, ctx->SegGs);

	log_printf("Flags:%08X\r\n", ctx->EFlags);
	fault_call_stack((void *)ctx->Eip, (STACK_FRAME *)ctx->Ebp);

	log_printf("Stack bytes:\r\n");
	fault_hex_format((BYTE *)ctx->Esp, 768);

	log_printf("Code bytes:\r\n");
	fault_hex_format((BYTE *)ctx->Eip, 16);

	log_printf("\r\n");
	log_flush(TRUE);

	if (lpTopLevelExceptionFilter)
		return lpTopLevelExceptionFilter(ExceptionInfo);
	return EXCEPTION_CONTINUE_SEARCH;
}

FaultFilter::FaultFilter()
{
	lpTopLevelExceptionFilter = SetUnhandledExceptionFilter((LPTOP_LEVEL_EXCEPTION_FILTER)TopLevelExceptionFilter);
}

#endif

static LPTOP_LEVEL_EXCEPTION_FILTER fault_reset_filter(void *unused)
{
	return SetUnhandledExceptionFilter(lpTopLevelExceptionFilter);
}

LPTOP_LEVEL_EXCEPTION_FILTER fault_get_filter()
{
	return lpTopLevelExceptionFilter;
}

#if VERSION == 105
/**
 * @brief Logs the call stack and the stack bytes of the caller
 * @param pszMsg Message to log first, or NULL
 */
void fault_log_stack(const char *pszMsg)
{
	DWORD dwEip, dwEbp, dwEsp;

	if (pszMsg)
		log_printf("%s", pszMsg);

	__asm {
		call next
	next:
		pop dwEip
		push ebp
		pop dwEbp
		push esp
		pop dwEsp
	}

	fault_call_stack((void *)dwEip, (STACK_FRAME *)dwEbp);
	log_printf("Stack bytes:\r\n");
	fault_hex_format((BYTE *)dwEsp, 768);
	log_printf("\r\n");
	log_flush(TRUE);
}
#endif
#endif
