#include "utils/file_util.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

#ifdef USE_SDL3
#include <SDL3/SDL_iostream.h>
#else
#include <SDL.h>

#include "utils/sdl_compat.h"
#endif

#include "utils/log.hpp"
#include "utils/stdcompat/filesystem.hpp"

#ifdef USE_SDL1
#include "utils/sdl2_to_1_2_backports.h"
#endif

#ifdef _WIN32
#include <memory>

// Suppress definitions of `min` and `max` macros by <windows.h>:
#define NOMINMAX 1
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifndef DEVILUTIONX_WINDOWS_NO_WCHAR
#include <shlwapi.h>
#endif
#endif

#if _POSIX_C_SOURCE >= 200112L || defined(_BSD_SOURCE) || defined(__APPLE__) || defined(__DJGPP__) || defined(__PS2__)
#define DVL_HAS_POSIX_2001
#endif

#if defined(DVL_HAS_POSIX_2001) && !defined(DEVILUTIONX_WINDOWS_NO_WCHAR)
#include <sys/stat.h>
#include <unistd.h>

#ifndef DVL_HAS_FILESYSTEM
#include <dirent.h>
#endif
#endif

// Platforms where we know that `fsync` is available and does something useful.
#if defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
#define DVL_HAS_FSYNC
#include <fcntl.h>
#include <unistd.h>
#endif

#if defined(__APPLE__) && DARWIN_MAJOR_VERSION >= 9
#include <copyfile.h>
#endif

// We include sys/stat.h for mkdir where available.
#if !defined(DVL_HAS_FILESYSTEM) && defined(__has_include) && !defined(_WIN32)
#if __has_include(<sys/stat.h>)
#include <sys/stat.h>
#endif
#endif

namespace devilution {

#if defined(_WIN32) && !defined(DEVILUTIONX_WINDOWS_NO_WCHAR)
std::unique_ptr<wchar_t[]> ToWideChar(std::string_view path)
{
	constexpr std::uint32_t flags = MB_ERR_INVALID_CHARS;
	const int utf16Size = ::MultiByteToWideChar(CP_UTF8, flags, path.data(), static_cast<int>(path.size()), nullptr, 0);
	if (utf16Size == 0)
		return nullptr;
	std::unique_ptr<wchar_t[]> utf16 { new wchar_t[utf16Size + 1] };
	if (::MultiByteToWideChar(CP_UTF8, flags, path.data(), static_cast<int>(path.size()), &utf16[0], utf16Size) != utf16Size)
		return nullptr;
	utf16[utf16Size] = L'\0';
	return utf16;
}
#endif

std::string_view Dirname(std::string_view path)
{
	while (path.size() > 1 && path.back() == DirectorySeparator)
		path.remove_suffix(1);
	if (path.size() == 1 && path.back() == DirectorySeparator)
		return DIRECTORY_SEPARATOR_STR;
	const size_t sep = path.find_last_of(DIRECTORY_SEPARATOR_STR);
	if (sep == std::string_view::npos)
		return ".";
	return std::string_view { path.data(), sep };
}

#ifdef _WIN32
namespace {
DWORD WindowsGetFileAttributes(const char *path)
{
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	const DWORD attr = ::GetFileAttributesA(path);
#else
	const auto pathUtf16 = ToWideChar(path);
	if (pathUtf16 == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return false;
	}
	const DWORD attr = ::GetFileAttributesW(&pathUtf16[0]);
#endif
	if (attr == INVALID_FILE_ATTRIBUTES) {
		if (::GetLastError() == ERROR_FILE_NOT_FOUND || ::GetLastError() == ERROR_PATH_NOT_FOUND) {
			::SetLastError(ERROR_SUCCESS);
		} else {
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
			LogError("GetFileAttributesA: error code {}", ::GetLastError());
#else
			LogError("GetFileAttributesW: error code {}", ::GetLastError());
#endif
		}
	}
	return attr;
}

#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
bool WindowsFindFile(const char *path)
#else
bool WindowsFindFile(const wchar_t *path)
#endif
{
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	WIN32_FIND_DATAA findFileData;
	HANDLE hFind = FindFirstFileA(path, &findFileData);
#else
	WIN32_FIND_DATAW findFileData;
	HANDLE hFind = FindFirstFileW(path, &findFileData);
#endif
	if (hFind == INVALID_HANDLE_VALUE) {
		return false;
	}
	FindClose(hFind);
	return true;
}

bool WindowsFileExists(const char *path)
{
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	const bool exists = ::GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
#else
	const auto pathUtf16 = ToWideChar(path);
	if (pathUtf16 == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return false;
	}
	const bool exists = ::PathFileExistsW(&pathUtf16[0]);
#endif
	if (exists) {
		return true;
	}
	if (::GetLastError() == ERROR_FILE_NOT_FOUND || ::GetLastError() == ERROR_PATH_NOT_FOUND) {
		::SetLastError(ERROR_SUCCESS);
		return false;
	}
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	LogError("GetFileAttributesA({}): error code {}", path, ::GetLastError());
	return WindowsFindFile(path);
#else
	LogError("PathFileExistsW({}): error code {}", path, ::GetLastError());
	return WindowsFindFile(pathUtf16.get());
#endif
}
} // namespace
#endif

bool FileExists(const char *path)
{
#ifdef _WIN32
	return WindowsFileExists(path);
#elif defined(DVL_HAS_POSIX_2001) && !defined(__ANDROID__) && !defined(_WIN32)
	return ::access(path, F_OK) == 0;
#elif defined(DVL_HAS_FILESYSTEM) && !defined(_WIN32)
	std::error_code ec;
	return std::filesystem::exists(reinterpret_cast<const char8_t *>(path), ec);
#else
	SDL_IOStream *file = SDL_IOFromFile(path, "rb");
	if (file == nullptr) return false;
	SDL_CloseIO(file);
	return true;
#endif
}

bool DirectoryExists(const char *path)
{
#ifdef _WIN32
	const DWORD attr = WindowsGetFileAttributes(path);
	return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
#elif defined(DVL_HAS_FILESYSTEM)
	std::error_code error;
	return std::filesystem::is_directory(reinterpret_cast<const char8_t *>(path), error);
#elif defined(DVL_HAS_POSIX_2001) && !defined(__ANDROID__)
	struct ::stat statResult;
	return ::stat(path, &statResult) == 0 && S_ISDIR(statResult.st_mode);
#endif
}

bool FileExistsAndIsWriteable(const char *path)
{
#ifdef _WIN32
	const DWORD attr = WindowsGetFileAttributes(path);
	return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_READONLY) == 0;
#elif defined(DVL_HAS_POSIX_2001) && !defined(__ANDROID__)
	return ::access(path, W_OK) == 0;
#else
	if (!FileExists(path))
		return false;
	SDL_IOStream *file = SDL_IOFromFile(path, "ab");
	if (file == nullptr) return false;
	SDL_CloseIO(file);
	return true;
#endif
}

bool GetFileSize(const char *path, std::uintmax_t *size)
{
#ifdef _WIN32
#if defined(WINVER) && WINVER <= 0x0500 && (!defined(_WIN32_WINNT) || _WIN32_WINNT == 0)
	HANDLE handle = ::CreateFileA(path, GENERIC_READ,
	    FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
	    FILE_ATTRIBUTE_NORMAL, NULL);
	if (handle == INVALID_HANDLE_VALUE) {
		LogError("File not found: {}", GetLastError());
		return false;
	}
	DWORD fileSizeHigh;
	const DWORD fileSizeLow = ::GetFileSize(handle, &fileSizeHigh);
	if (fileSizeLow == INVALID_FILE_SIZE && GetLastError() != NO_ERROR) {
		LogError("GetFileSize failed for {}: {}", path, GetLastError());
		::CloseHandle(handle);
		return false;
	}
	*size = (static_cast<uintmax_t>(fileSizeHigh) << 32) | fileSizeLow;
	::CloseHandle(handle);
	return true;
#else
	WIN32_FILE_ATTRIBUTE_DATA attr;
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	if (!GetFileAttributesExA(path, GetFileExInfoStandard, &attr)) {
		return false;
	}
#else
	const auto pathUtf16 = ToWideChar(path);
	if (pathUtf16 == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return false;
	}
	if (!GetFileAttributesExW(&pathUtf16[0], GetFileExInfoStandard, &attr)) {
		return false;
	}
#endif
	// C4293 in msvc when shifting a 32 bit type by 32 bits.
	*size = static_cast<std::uintmax_t>(attr.nFileSizeHigh) << (sizeof(attr.nFileSizeHigh) * 8) | attr.nFileSizeLow;
	return true;
#endif
#else
	struct ::stat statResult;
	if (::stat(path, &statResult) == -1)
		return false;
	*size = static_cast<uintmax_t>(statResult.st_size);
	return true;
#endif
}

bool CreateDir(const char *path)
{
#ifdef DVL_HAS_FILESYSTEM
	std::error_code error;
	std::filesystem::create_directory(reinterpret_cast<const char8_t *>(path), error);
	if (error) {
		LogError("failed to create directory {}: {}", path, error.message());
		return false;
	}
	return true;
#elif defined(_WIN32)
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	if (::CreateDirectoryA(path, /*lpSecurityAttributes=*/nullptr) != 0)
		return true;
	if (::GetLastError() == ERROR_ALREADY_EXISTS)
		return true;
	LogError("failed to create directory {}", path);
	return false;
#else
	const auto pathUtf16 = ToWideChar(path);
	if (pathUtf16 == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return false;
	}
	if (::CreateDirectoryW(&pathUtf16[0], /*lpSecurityAttributes=*/nullptr) != 0)
		return true;
	if (::GetLastError() == ERROR_ALREADY_EXISTS)
		return true;
	LogError("failed to create directory {}", path);
	return false;
#endif
#else
	const int result = ::mkdir(path, 0777);
	if (result != 0 && errno != EEXIST) {
		LogError("failed to create directory {}", path);
		return false;
	}
	return true;
#endif
}

void RecursivelyCreateDir(const char *path)
{
#ifdef DVL_HAS_FILESYSTEM
	std::error_code error;
	std::filesystem::create_directories(reinterpret_cast<const char8_t *>(path), error);
	if (error) {
		LogError("failed to create directory {}: {}", path, error.message());
	}
#else
	if (DirectoryExists(path))
		return;
	std::vector<std::string> paths;
	std::string cur { path };
	do {
#ifdef __PS2__
		if (cur.empty() || cur.back() == ':' || cur.ends_with(":/"))
			break;
#endif
		paths.push_back(cur);
		std::string_view parent = Dirname(cur);
		if (parent == cur)
			break;
		cur.assign(parent.data(), parent.size());
	} while (!DirectoryExists(cur.c_str()));
	for (auto it = std::rbegin(paths); it != std::rend(paths); ++it) {
		if (!CreateDir(it->c_str()))
			return;
	}
#endif
}

bool ResizeFile(const char *path, std::uintmax_t size)
{
#ifdef _WIN32
#if defined(WINVER) && WINVER <= 0x0500 && (!defined(_WIN32_WINNT) || _WIN32_WINNT == 0)
	if (size > std::numeric_limits<LONG>::max()) {
		return false;
	}
	auto lisize = static_cast<LONG>(size);
#else
	LARGE_INTEGER lisize;
	lisize.QuadPart = static_cast<LONGLONG>(size);
	if (lisize.QuadPart < 0) {
		return false;
	}
#endif
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	HANDLE file = ::CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		LogError("CreateFileA({}) failed: {}", path, ::GetLastError());
		return false;
	}
#else
	const auto pathUtf16 = ToWideChar(path);
	if (pathUtf16 == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return false;
	}
	HANDLE file = ::CreateFileW(&pathUtf16[0], GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		LogError("CreateFileW({}) failed: {}", path, ::GetLastError());
		return false;
	}
#endif
#if defined(WINVER) && WINVER <= 0x0500 && (!defined(_WIN32_WINNT) || _WIN32_WINNT == 0)
	if (::SetFilePointer(file, lisize, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER) {
		LogError("SetFilePointer(file, {}, NULL, FILE_BEGIN) failed: {}", lisize, ::GetLastError());
		::CloseHandle(file);
		return false;
	}
#else
	if (::SetFilePointerEx(file, lisize, NULL, FILE_BEGIN) == 0) {
		LogError("SetFilePointerEx(file, {}, NULL, FILE_BEGIN) failed: {}", size, ::GetLastError());
		::CloseHandle(file);
		return false;
	}
#endif
	if (::SetEndOfFile(file) == 0) {
		LogError("SetEndOfFile failed: {}", ::GetLastError());
		::CloseHandle(file);
		return false;
	}
	::CloseHandle(file);
	return true;
#elif defined(DVL_HAS_POSIX_2001)
	return ::truncate(path, static_cast<off_t>(size)) == 0;
#else
	static_assert(false, "truncate not implemented for the current platform");
#endif
}

void RenameFile(const char *from, const char *to)
{
#ifdef _WIN32
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	::MoveFile(from, to);
#else
	const auto fromUtf16 = ToWideChar(from);
	const auto toUtf16 = ToWideChar(to);
	if (fromUtf16 == nullptr || toUtf16 == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return;
	}
	::MoveFileW(&fromUtf16[0], &toUtf16[0]);
#endif // _WIN32
#elif defined(DVL_HAS_FILESYSTEM)
	std::error_code ec;
	std::filesystem::rename(reinterpret_cast<const char8_t *>(from), reinterpret_cast<const char8_t *>(to), ec);
#else
	::rename(from, to);
#endif
}

void CopyFileOverwrite(const char *from, const char *to)
{
#ifdef _WIN32
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	if (!::CopyFile(from, to, /*bFailIfExists=*/false)) {
		LogError("Failed to copy {} to {}", from, to);
	}
#else
	const auto fromUtf16 = ToWideChar(from);
	const auto toUtf16 = ToWideChar(to);
	if (fromUtf16 == nullptr || toUtf16 == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return;
	}
	if (!::CopyFileW(&fromUtf16[0], &toUtf16[0], /*bFailIfExists=*/false)) {
		LogError("Failed to copy {} to {}", from, to);
	}
#endif // _WIN32
#elif defined(__APPLE__) && DARWIN_MAJOR_VERSION >= 9
	::copyfile(from, to, nullptr, COPYFILE_ALL);
#elif defined(DVL_HAS_FILESYSTEM) && !defined(__NEWLIB__)
	// newlib is 3DS and Switch
	std::error_code error;
	std::filesystem::copy_file(reinterpret_cast<const char8_t *>(from), reinterpret_cast<const char8_t *>(to), std::filesystem::copy_options::overwrite_existing, error);
	if (error) {
		LogError("Failed to copy {} to {}: {}", from, to, error.message());
	}
#else
	FILE *infile = OpenFile(from, "rb");
	if (infile == nullptr) {
		LogError("Failed to open {} for reading: {}", from, std::strerror(errno));
		return;
	}
	FILE *outfile = OpenFile(to, "wb");
	if (outfile == nullptr) {
		LogError("Failed to open {} for writing: {}", to, std::strerror(errno));
		std::fclose(infile);
		return;
	}
	char buffer[4096];
	size_t numRead;
	while ((numRead = std::fread(buffer, sizeof(char), sizeof(buffer), infile)) > 0) {
		if (std::fwrite(buffer, sizeof(char), numRead, outfile) != numRead) {
			LogError("Write failed {}: {}", to, std::strerror(errno));
			break;
		}
	}
	std::fclose(infile);
	std::fclose(outfile);
#endif
}

namespace {

/**
 * @brief Moves a file, replacing the destination if the platform supports doing so in one step.
 */
bool TryMoveFile(const char *from, const char *to)
{
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	// `MoveFileEx` is not available on all targets that use the ANSI API (e.g. Windows 9x).
	// `MoveFile` fails if the destination exists.
	if (::MoveFileA(from, to) == 0) {
		LogError("Failed to move {} to {}: error code {}", from, to, ::GetLastError());
		return false;
	}
	return true;
#elif defined(_WIN32)
	const auto fromUtf16 = ToWideChar(from);
	const auto toUtf16 = ToWideChar(to);
	if (fromUtf16 == nullptr || toUtf16 == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return false;
	}
	if (::MoveFileExW(&fromUtf16[0], &toUtf16[0], MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
		LogError("Failed to move {} to {}: error code {}", from, to, ::GetLastError());
		return false;
	}
	return true;
#elif defined(DVL_HAS_FILESYSTEM)
	std::error_code error;
	std::filesystem::rename(reinterpret_cast<const char8_t *>(from), reinterpret_cast<const char8_t *>(to), error);
	if (error) {
		LogError("Failed to move {} to {}: {}", from, to, error.message());
		return false;
	}
	return true;
#else
	if (std::rename(from, to) != 0) {
		LogError("Failed to move {} to {}: {}", from, to, std::strerror(errno));
		return false;
	}
	return true;
#endif
}

/**
 * Replace the first character of the file name rather than adding to it to stay 8.3 compliant.
 * The extension is left alone because it can be the only difference between two files,
 * e.g. the saves of Diablo (.sv), Hellfire (.hsv), and mods.
 */
std::string GetMoveBackupPath(const char *path)
{
	std::string result = path;
	// The colon is for paths directly on a volume, e.g. `PROGDIR:spawn_0.sv` on Amiga.
	const size_t sep = result.find_last_of("/\\:");
	const size_t nameBegin = sep == std::string::npos ? 0 : sep + 1;
	if (nameBegin < result.size())
		result[nameBegin] = '~';
	return result;
}

} // namespace

bool MoveFileOverwrite(const char *from, const char *to)
{
	if (!FileExists(from)) {
		LogError("Failed to move {} to {}: source does not exist", from, to);
		return false;
	}
#if defined(DEVILUTIONX_WINDOWS_NO_WCHAR) || defined(__3DS__)
	// Known to fail if the destination exists, so don't log an error for every overwrite.
	const bool canReplace = !FileExists(to);
#else
	constexpr bool canReplace = true;
#endif
	if (canReplace && TryMoveFile(from, to))
		return true;
	if (!FileExists(to))
		return false;

	// Some platforms refuse to replace an existing file. Move it out of the way first,
	// so that there is a complete file on disk at every point.
	// See `RestoreInterruptedMove` for what happens if we get interrupted.
	const std::string backup = GetMoveBackupPath(to);
	RemoveFile(backup.c_str());
	if (!TryMoveFile(to, backup.c_str()))
		return false;
	if (!TryMoveFile(from, to)) {
		TryMoveFile(backup.c_str(), to);
		return false;
	}
	RemoveFile(backup.c_str());
	return true;
}

bool RestoreInterruptedMove(const char *path)
{
	const std::string backup = GetMoveBackupPath(path);
	if (!FileExists(backup.c_str()) || FileExists(path))
		return false;
	LogWarn("Restoring {} from {}", path, backup);
	return TryMoveFile(backup.c_str(), path);
}

/**
 * @brief It first removes any backup, so that an interruption can't bring the file back.
 */
void RemoveFileAndBackup(const char *path)
{
	RemoveFile(GetMoveBackupPath(path).c_str());
	RemoveFile(path);
}

bool SyncFile(const char *path)
{
#if defined(_WIN32) && !defined(NXDK)
	// Other programs, such as virus scanners, may have the file open.
	constexpr DWORD shareMode = FILE_SHARE_READ | FILE_SHARE_WRITE;
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	HANDLE file = ::CreateFileA(path, GENERIC_WRITE, shareMode, nullptr, OPEN_EXISTING, 0, nullptr);
#else
	const auto pathUtf16 = ToWideChar(path);
	if (pathUtf16 == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return false;
	}
	HANDLE file = ::CreateFileW(&pathUtf16[0], GENERIC_WRITE, shareMode, nullptr, OPEN_EXISTING, 0, nullptr);
#endif
	if (file == INVALID_HANDLE_VALUE) {
		LogError("Failed to open {} for flushing: error code {}", path, ::GetLastError());
		return false;
	}
	const bool ok = ::FlushFileBuffers(file) != 0;
	if (!ok)
		LogError("Failed to flush {}: error code {}", path, ::GetLastError());
	::CloseHandle(file);
	return ok;
#elif defined(DVL_HAS_FSYNC)
	const int fd = ::open(path, O_RDWR);
	if (fd == -1) {
		LogError("Failed to open {} for flushing: {}", path, std::strerror(errno));
		return false;
	}
	bool ok = false;
#ifdef F_FULLFSYNC
	// On Apple platforms, `fsync` does not flush the drive's own cache.
	ok = ::fcntl(fd, F_FULLFSYNC) != -1;
#endif
	// Some filesystems do not support flushing, which is not a failure to write the file.
	ok = ok || ::fsync(fd) == 0 || errno == EINVAL || errno == ENOTSUP || errno == ENOSYS;
	if (!ok)
		LogError("Failed to flush {}: {}", path, std::strerror(errno));
	::close(fd);
	return ok;
#else
	return true;
#endif
}

void RemoveFile(const char *path)
{
#ifdef DEVILUTIONX_WINDOWS_NO_WCHAR
	::DeleteFileA(path);
#elif defined(_WIN32)
	const auto pathUtf16 = ToWideChar(path);
	if (pathUtf16 == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return;
	}
	::DeleteFileW(&pathUtf16[0]);
#else
	std::string name { path };
	std::replace(name.begin(), name.end(), '\\', '/');
	FILE *f = fopen(name.c_str(), "r+");
	if (f != nullptr) {
		fclose(f);
		remove(name.c_str());
		f = nullptr;
		LogVerbose("Removed file: {}", name);
	} else {
		LogVerbose("Failed to remove file: {}", name);
	}
#endif
}

FILE *OpenFile(const char *path, const char *mode)
{
#if defined(_WIN32) && !defined(DEVILUTIONX_WINDOWS_NO_WCHAR)
	std::unique_ptr<wchar_t[]> pathUtf16;
	std::unique_ptr<wchar_t[]> modeUtf16;
	if ((pathUtf16 = ToWideChar(path)) == nullptr
	    || (modeUtf16 = ToWideChar(mode)) == nullptr) {
		LogError("UTF-8 -> UTF-16 conversion error code {}", ::GetLastError());
		return {};
	}
	return _wfopen(pathUtf16.get(), modeUtf16.get());
#else
	return std::fopen(path, mode);
#endif
}

std::vector<std::string> ListDirectories(const char *path)
{
	std::vector<std::string> dirs;
#ifdef DVL_HAS_FILESYSTEM
	std::error_code ec;
	for (const auto &entry : std::filesystem::directory_iterator(reinterpret_cast<const char8_t *>(path), ec)) {
		if (!entry.is_directory())
			continue;
		std::u8string filename = entry.path().filename().u8string();
		dirs.emplace_back(filename.begin(), filename.end());
	}
#elif defined(_WIN32)
	WIN32_FIND_DATAA findData;
	// Construct the search path by appending the directory separator and wildcard.
	std::string searchPath = std::string(path) + DIRECTORY_SEPARATOR_STR + "*";
	HANDLE hFind = FindFirstFileA(searchPath.c_str(), &findData);
	if (hFind == INVALID_HANDLE_VALUE)
		return dirs;
	do {
		std::string folder = findData.cFileName;
		// Skip the special entries "." and ".."
		if (folder == "." || folder == "..")
			continue;
		if (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			dirs.push_back(folder);
	} while (FindNextFileA(hFind, &findData));
	FindClose(hFind);
#elif defined(DVL_HAS_POSIX_2001)
	DIR *d = ::opendir(path);
	if (d != nullptr) {
		struct dirent *dir;
		while ((dir = ::readdir(d)) != nullptr) {
			const std::string_view name = dir->d_name;
			if (name == "." || name == "..") continue;
			if (dir->d_type == DT_UNKNOWN) {
				std::string fullPath(path);
				if (!fullPath.empty() && fullPath.back() != DirectorySeparator && fullPath.back() != ':')
					fullPath += DirectorySeparator;
				fullPath += name;
				if (!DirectoryExists(fullPath.c_str())) continue;
			} else if (dir->d_type != DT_DIR) {
				continue;
			}
			dirs.emplace_back(name);
		}
		::closedir(d);
	}
#else
	static_assert(false, "ListDirectories not implemented for the current platform");
#endif
	return dirs;
}

std::vector<std::string> ListFiles(const char *path)
{
	std::vector<std::string> files;
#ifdef DVL_HAS_FILESYSTEM
	std::error_code ec;
	for (const auto &entry : std::filesystem::directory_iterator(reinterpret_cast<const char8_t *>(path), ec)) {
		if (!entry.is_regular_file())
			continue;
		std::u8string filename = entry.path().filename().u8string();
		files.emplace_back(filename.begin(), filename.end());
	}
#elif defined(_WIN32)
	WIN32_FIND_DATAA findData;
	// Construct the search path by appending the directory separator and wildcard.
	std::string searchPath = std::string(path) + DIRECTORY_SEPARATOR_STR + "*";
	HANDLE hFind = FindFirstFileA(searchPath.c_str(), &findData);
	if (hFind == INVALID_HANDLE_VALUE)
		return files;
	do {
		std::string file = findData.cFileName;
		// Skip the special entries "." and ".."
		if (file == "." || file == "..")
			continue;
		if (!(findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
			files.push_back(file);
	} while (FindNextFileA(hFind, &findData));
	FindClose(hFind);
#elif defined(DVL_HAS_POSIX_2001)
	DIR *d = ::opendir(path);
	if (d != nullptr) {
		struct dirent *dir;
		while ((dir = ::readdir(d)) != nullptr) {
			const std::string_view name = dir->d_name;
			if (name == "." || name == "..") continue;
			if (dir->d_type == DT_UNKNOWN) {
				std::string fullPath(path);
				if (!fullPath.empty() && fullPath.back() != DirectorySeparator && fullPath.back() != ':')
					fullPath += DirectorySeparator;
				fullPath += name;
				struct ::stat statResult;
				if (::stat(fullPath.c_str(), &statResult) != 0 || !S_ISREG(statResult.st_mode)) continue;
			} else if (dir->d_type != DT_REG) {
				continue;
			}
			files.emplace_back(name);
		}
		::closedir(d);
	}
#else
	static_assert(false, "ListFiles not implemented for the current platform");
#endif
	return files;
}

} // namespace devilution
