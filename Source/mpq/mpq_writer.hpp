/**
 * @file mpq/mpq_writer.hpp
 *
 * Interface of functions for creating and editing MPQ files.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#ifdef PSP
#include "platform/psp/power.hpp"
#endif

// Forward-declare so that we can avoid exposing mpqfs.h to all consumers.
struct mpqfs_writer;
typedef struct mpqfs_writer mpqfs_writer_t;

namespace devilution {

constexpr uint32_t MpqWriterHashTableSize = 2048;

class MpqWriter {
public:
	explicit MpqWriter(const char *path, bool carryForward = true);
	explicit MpqWriter(const std::string &path, bool carryForward = true)
	    : MpqWriter(path.c_str(), carryForward)
	{
	}
	MpqWriter(MpqWriter &&other) noexcept;
	MpqWriter &operator=(MpqWriter &&other) noexcept;
	~MpqWriter();

	MpqWriter(const MpqWriter &) = delete;
	MpqWriter &operator=(const MpqWriter &) = delete;

	bool HasFile(std::string_view name) const;
	void RemoveHashEntry(std::string_view filename);
	void RemoveHashEntries(bool (*fnGetName)(uint8_t, char *));
	/**
	 * @brief Adds a file to the archive, replacing any existing file with the same name.
	 *
	 * If writing fails, all pending changes are discarded, any further writes
	 * fail, and the existing archive is left untouched.
	 */
	bool WriteFile(std::string_view filename, const std::byte *data, size_t size);
	void RenameFile(std::string_view name, std::string_view newName);

	/**
	 * @brief Finishes writing the archive and replaces the existing one with it.
	 *
	 * Called by the destructor, call it explicitly to find out if the archive has been saved.
	 * The writer can't be used afterwards.
	 *
	 * @return False if anything went wrong since the writer was created, in which
	 * case the existing archive is left untouched.
	 */
	bool Close();

private:
	/** Releases the writer without writing anything, leaving the existing archive untouched. */
	void Discard();

	/** Path of the archive. Only replaced once the new version has been fully written. */
	std::string path_;
	/** Path of the temporary file the new version of the archive is written to. */
	std::string tmpPath_;
	mpqfs_writer_t *writer_ = nullptr;
#ifdef PSP
	// Defers sleep mode until the archive has been fully written:
	// members are constructed before the constructor body runs and
	// destroyed after the destructor body has closed the archive.
	psp::PowerLockGuard powerLock_;
#endif
};

} // namespace devilution
