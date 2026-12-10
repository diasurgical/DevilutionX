#pragma once

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace devilution {

#if defined(_WIN32) || defined(__DJGPP__)
constexpr char DirectorySeparator = '\\';
#define DIRECTORY_SEPARATOR_STR "\\"
#else
constexpr char DirectorySeparator = '/';
#define DIRECTORY_SEPARATOR_STR "/"
#endif

bool FileExists(const char *path);

inline bool FileExists(const std::string &str)
{
	return FileExists(str.c_str());
}

bool DirectoryExists(const char *path);

inline bool DirectoryExists(const std::string &str)
{
	return DirectoryExists(str.c_str());
}

std::string_view Dirname(std::string_view path);
bool FileExistsAndIsWriteable(const char *path);
bool GetFileSize(const char *path, std::uintmax_t *size);

/**
 * @brief Creates a single directory (non-recursively).
 *
 * @return True if the directory already existed or has been created successfully.
 */
bool CreateDir(const char *path);

void RecursivelyCreateDir(const char *path);
bool ResizeFile(const char *path, std::uintmax_t size);
void RenameFile(const char *from, const char *to);
void CopyFileOverwrite(const char *from, const char *to);

/**
 * @brief Moves a file, replacing the destination if it exists.
 *
 * Where the platform supports it (POSIX, Windows NT), the destination is replaced atomically:
 * it always refers to either the old or the new file, even if the process is interrupted.
 * Elsewhere, the destination is kept as a backup until the move is complete.
 * Call `RestoreInterruptedMove` before reading the file to recover from an interruption.
 *
 * @return True if the file was moved. If not, the destination is left as it was.
 */
bool MoveFileOverwrite(const char *from, const char *to);

/**
 * @brief Restores a file from its backup if `MoveFileOverwrite` was interrupted while replacing it.
 *
 * @return True if the file was missing and has been restored.
 */
bool RestoreInterruptedMove(const char *path);

/** @brief Removes a file along with any backup that `RestoreInterruptedMove` could restore it from. */
void RemoveFileAndBackup(const char *path);

/**
 * @brief Flushes a file to the storage device, so that it survives a power loss.
 *
 * Does nothing on platforms without support for this.
 *
 * @return False if the file could not be written to the device.
 */
bool SyncFile(const char *path);

void RemoveFile(const char *path);
FILE *OpenFile(const char *path, const char *mode);

#if defined(_WIN32) && !defined(DEVILUTIONX_WINDOWS_NO_WCHAR)
std::unique_ptr<wchar_t[]> ToWideChar(std::string_view path);
#endif

std::vector<std::string> ListDirectories(const char *path);
std::vector<std::string> ListFiles(const char *path);

} // namespace devilution
