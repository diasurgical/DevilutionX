/**
 * @file mpq/mpq_writer.hpp
 *
 * Interface of functions for creating and editing MPQ files.
 */
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "mpq/mpq_common.hpp"
#include "utils/logged_fstream.hpp"
#include "utils/stdcompat/cstddef.hpp"

namespace devilution {
class MpqWriter {
public:
	explicit MpqWriter(const char *path, bool carryForward = true);
	explicit MpqWriter(const std::string &path, bool carryForward = true)
	    : MpqWriter(path.c_str(), carryForward)
	{
	}
	MpqWriter(const MpqWriter &) = delete;
	MpqWriter &operator=(const MpqWriter &) = delete;
	~MpqWriter();

	bool HasFile(const char *name) const;

	void RemoveHashEntry(const char *filename);
	void RemoveHashEntries(bool (*fnGetName)(uint8_t, char *));

	/**
	 * @brief Adds a file to the archive, replacing any existing file with the same name.
	 *
	 * If writing fails, all pending changes are discarded, any further writes
	 * fail, and the existing archive is left untouched.
	 */
	bool WriteFile(const char *filename, const byte *data, size_t size);
	void RenameFile(const char *name, const char *newName);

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
	bool Open(bool carryForward);

	/** Closes the writer without saving, leaving the existing archive untouched. */
	void Discard();

	bool IsValidMpqHeader(MpqFileHeader *hdr) const;
	uint32_t GetHashIndex(uint32_t index, uint32_t hashA, uint32_t hashB) const;
	uint32_t FetchHandle(const char *filename) const;

	bool ReadMPQHeader(MpqFileHeader *hdr);
	MpqBlockEntry *AddFile(const char *filename, MpqBlockEntry *block, uint32_t blockIndex);
	bool WriteFileContents(const char *filename, const byte *fileData, size_t fileSize, MpqBlockEntry *block);

	// Returns an unused entry in the block entry table.
	MpqBlockEntry *NewBlock(uint32_t *blockIndex = nullptr);

	// Marks space at `blockOffset` of size `blockSize` as free (unused) space.
	void AllocBlock(uint32_t blockOffset, uint32_t blockSize);

	// Returns the file offset that is followed by empty space of at least the given size.
	uint32_t FindFreeBlock(uint32_t size);

	bool WriteHeaderAndTables();
	bool WriteHeader();
	bool WriteBlockTable();
	bool WriteHashTable();
	void InitDefaultMpqHeader(MpqFileHeader *hdr);

	/** The temporary file, only open while there is something to save. */
	LoggedFStream stream_;
	/** Path of the archive. Only replaced once the new version has been fully written. */
	std::string name_;
	/** Path of the temporary file the new version of the archive is written to. */
	std::string tmpName_;
	std::uintmax_t size_ {};
	std::unique_ptr<MpqHashEntry[]> hashTable_;
	std::unique_ptr<MpqBlockEntry[]> blockTable_;

// Amiga cannot Seekp beyond EOF.
// See https://github.com/bebbo/libnix/issues/30
#ifndef __AMIGA__
#define CAN_SEEKP_BEYOND_EOF
#endif

#ifndef CAN_SEEKP_BEYOND_EOF
	long streamBegin_;
#endif
};

} // namespace devilution
