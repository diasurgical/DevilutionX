#include "mpq/mpq_writer.hpp"

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

#include <mpqfs/mpqfs.h>

#include "mpq/mpq_common.hpp"
#include "utils/file_util.h"
#include "utils/log.hpp"
#include "utils/str_cat.hpp"

namespace devilution {

namespace {

// mpqfs_error_message() only describes the general category of failure; for
// I/O errors the specific OS error is only available via errno immediately
// after the failing call, so it's folded in here for diagnostics.
std::string FormatMpqfsError(mpqfs_error_code code)
{
	if (code == MPQFS_ERR_IO) {
		return StrCat(mpqfs_error_message(code), ": ", std::strerror(errno));
	}
	return mpqfs_error_message(code);
}

// Returns the path of the temporary file that a new version of the archive at
// `path` is written to before it replaces the original.
// The extension is replaced with .tmp rather than appended to stay 8.3 compliant.
std::string GetTempPath(const std::string &path)
{
	std::string tmpPath = path;
	const size_t sep = tmpPath.find_last_of("/\\");
	const size_t dot = tmpPath.find_last_of('.');
	if (dot != std::string::npos && (sep == std::string::npos || dot > sep)) {
		tmpPath.resize(dot);
	}
	tmpPath += ".tmp";
	return tmpPath;
}

} // namespace

MpqWriter::MpqWriter(const char *path, bool carryForward)
    : path_(path)
    , tmpPath_(GetTempPath(path_))
{
	const std::string dir = std::string(Dirname(path));
	if (!dir.empty()) {
		RecursivelyCreateDir(dir.c_str());
	}
	LogVerbose("Opening {}", path);

	// The new archive is written to a temporary file and only replaces the
	// original once it has been written successfully (see `Close`).
	// The original is never modified before that point, so a crash or an
	// error while saving cannot destroy an existing save.
	//
	// A leftover temporary file is an incomplete archive from an
	// interrupted save, so it is safe to remove.
	::devilution::RemoveFile(tmpPath_.c_str());
	RestoreInterruptedMove(path);

	mpqfs_archive_t *oldArchive = nullptr;
	std::uintmax_t oldSize = 0;
	if (carryForward && GetFileSize(path, &oldSize) && oldSize > 0) {
		const mpqfs_error_code openCode = mpqfs_open(path, &oldArchive);
		if (openCode != MPQFS_OK) {
			// Writing a new archive now would silently drop every file in the
			// existing one (e.g. the hero), so leave the existing archive alone.
			LogError("Failed to open existing MPQ archive {}, not modifying it: {}", path, FormatMpqfsError(openCode));
			return;
		}
	}

	const mpqfs_error_code code = mpqfs_writer_create(tmpPath_.c_str(), MpqWriterHashTableSize, &writer_);
	if (code != MPQFS_OK) {
		LogError("Failed to write MPQ archive to {}: {}", tmpPath_, FormatMpqfsError(code));
		writer_ = nullptr;
		if (oldArchive != nullptr)
			mpqfs_close(oldArchive);
		::devilution::RemoveFile(tmpPath_.c_str());
		return;
	}

	if (oldArchive != nullptr) {
		const mpqfs_error_code carryForwardCode = mpqfs_writer_carry_forward_all(writer_, oldArchive);
		mpqfs_close(oldArchive);
		if (carryForwardCode != MPQFS_OK) {
			LogError("Failed to carry forward files from existing archive {}, not modifying it: {}", path, FormatMpqfsError(carryForwardCode));
			Discard();
			return;
		}
	}
}

MpqWriter::MpqWriter(MpqWriter &&other) noexcept
    : path_(std::move(other.path_))
    , tmpPath_(std::move(other.tmpPath_))
    , writer_(other.writer_)
#ifdef PSP
    , powerLock_(std::move(other.powerLock_))
#endif
{
	other.writer_ = nullptr;
}

MpqWriter &MpqWriter::operator=(MpqWriter &&other) noexcept
{
	if (this != &other) {
		Discard();
		path_ = std::move(other.path_);
		tmpPath_ = std::move(other.tmpPath_);
		writer_ = other.writer_;
		other.writer_ = nullptr;
#ifdef PSP
		powerLock_ = std::move(other.powerLock_);
#endif
	}
	return *this;
}

MpqWriter::~MpqWriter()
{
	Close();
}

bool MpqWriter::Close()
{
	if (writer_ == nullptr)
		return false;

	LogVerbose("Closing {}", path_);

	const mpqfs_error_code code = mpqfs_writer_close(writer_);
	writer_ = nullptr;
	if (code != MPQFS_OK) {
		LogError("Failed to close MPQ archive {}, keeping the previous version: {}", tmpPath_, FormatMpqfsError(code));
		::devilution::RemoveFile(tmpPath_.c_str());
		return false;
	}

	// The new archive must reach the disk before it replaces the original.
	// Otherwise, a power loss could leave us with neither.
	if (!SyncFile(tmpPath_.c_str()) || !MoveFileOverwrite(tmpPath_.c_str(), path_.c_str())) {
		LogError("Failed to replace MPQ archive {}, keeping the previous version", path_);
		::devilution::RemoveFile(tmpPath_.c_str());
		return false;
	}
	return true;
}

void MpqWriter::Discard()
{
	if (writer_ == nullptr)
		return;
	mpqfs_writer_discard(writer_);
	writer_ = nullptr;
	::devilution::RemoveFile(tmpPath_.c_str());
}

bool MpqWriter::HasFile(std::string_view name) const
{
	if (writer_ == nullptr)
		return false;

	char buf[MaxMpqPathSize];
	if (name.size() >= sizeof(buf))
		return false;
	std::memcpy(buf, name.data(), name.size());
	buf[name.size()] = '\0';

	return mpqfs_writer_has_file(writer_, buf);
}

void MpqWriter::RemoveHashEntry(std::string_view filename)
{
	if (writer_ == nullptr)
		return;

	char buf[MaxMpqPathSize];
	if (filename.size() >= sizeof(buf))
		return;
	std::memcpy(buf, filename.data(), filename.size());
	buf[filename.size()] = '\0';

	// Not found (or already removed) is not an error condition here.
	(void)mpqfs_writer_remove_file(writer_, buf);
}

void MpqWriter::RemoveHashEntries(bool (*fnGetName)(uint8_t, char *))
{
	char pszFileName[MaxMpqPathSize];
	for (uint8_t i = 0; fnGetName(i, pszFileName); i++) {
		RemoveHashEntry(pszFileName);
	}
}

bool MpqWriter::WriteFile(std::string_view filename, const std::byte *data, size_t size)
{
	if (writer_ == nullptr)
		return false;

	char buf[MaxMpqPathSize];
	if (filename.size() >= sizeof(buf))
		return false;
	std::memcpy(buf, filename.data(), filename.size());
	buf[filename.size()] = '\0';

	// Remove any previous entry with this name so that
	// only the latest write is included in the archive.
	(void)mpqfs_writer_remove_file(writer_, buf);

	const mpqfs_error_code code = mpqfs_writer_add_file(writer_, buf, data, size);
	if (code != MPQFS_OK) {
		LogError("Failed to write file '{}' to MPQ {}, keeping the previous version: {}", filename, path_, FormatMpqfsError(code));
		// The previous entry is already gone from the new archive, so it must
		// not replace the original, even if the caller ignores the error.
		Discard();
		return false;
	}
	return true;
}

void MpqWriter::RenameFile(std::string_view name, std::string_view newName)
{
	if (writer_ == nullptr)
		return;

	char oldBuf[MaxMpqPathSize];
	char newBuf[MaxMpqPathSize];
	if (name.size() >= sizeof(oldBuf) || newName.size() >= sizeof(newBuf))
		return;
	std::memcpy(oldBuf, name.data(), name.size());
	oldBuf[name.size()] = '\0';
	std::memcpy(newBuf, newName.data(), newName.size());
	newBuf[newName.size()] = '\0';

	const mpqfs_error_code code = mpqfs_writer_rename_file(writer_, oldBuf, newBuf);
	if (code != MPQFS_OK && code != MPQFS_ERR_FILE_NOT_FOUND) {
		LogError("Failed to rename file '{}' to '{}' in MPQ {}, keeping the previous version: {}", name, newName, path_, FormatMpqfsError(code));
		Discard();
	}
}

} // namespace devilution
