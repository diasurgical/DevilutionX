#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef __linux__
#include <csignal>
#include <sys/resource.h>
#endif

#include "mpq/mpq_reader.hpp"
#include "mpq/mpq_writer.hpp"
#include "utils/file_util.h"
#include "utils/stdcompat/cstddef.hpp"

using namespace devilution;

namespace {

std::string GetTestPath(const char *extension)
{
	const auto *currentTest = ::testing::UnitTest::GetInstance()->current_test_info();
	std::string result = "Test_";
	result.append(currentTest->test_suite_name());
	result += '_';
	result.append(currentTest->name());
	result.append(extension);
	return result;
}

std::vector<byte> ReadAll(const std::string &path)
{
	std::vector<byte> result;
	FILE *file = std::fopen(path.c_str(), "rb");
	if (file == nullptr)
		return result;
	byte buf[4096];
	size_t numRead;
	while ((numRead = std::fread(buf, 1, sizeof(buf), file)) > 0)
		result.insert(result.end(), buf, buf + numRead);
	std::fclose(file);
	return result;
}

void WriteAll(const std::string &path, std::string_view contents)
{
	FILE *file = std::fopen(path.c_str(), "wb");
	ASSERT_NE(file, nullptr);
	ASSERT_EQ(std::fwrite(contents.data(), 1, contents.size(), file), contents.size());
	std::fclose(file);
}

void WriteEntry(MpqWriter &writer, const char *name, std::string_view contents)
{
	ASSERT_TRUE(writer.WriteFile(name, reinterpret_cast<const byte *>(contents.data()), contents.size()));
}

std::optional<MpqArchive> OpenArchive(const std::string &path)
{
	int32_t error = 0;
	return MpqArchive::Open(path.c_str(), error);
}

std::string ReadEntry(MpqArchive &archive, const char *name)
{
	std::size_t size = 0;
	int32_t error = 0;
	auto data = archive.ReadFile(name, size, error);
	if (data == nullptr)
		return "<missing>";
	return std::string(reinterpret_cast<const char *>(data.get()), size);
}

/** Creates a save with a hero and game entry, as written when the player saves the game. */
void CreateSave(const std::string &path)
{
	MpqWriter writer(path);
	WriteEntry(writer, "hero", "hero data");
	WriteEntry(writer, "game", "game data");
}

TEST(MpqWriter, CarriesForwardExistingFiles)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	CreateSave(path);

	{
		MpqWriter writer(path);
		WriteEntry(writer, "templ02", "level data");
	}

	auto archive = OpenArchive(path);
	ASSERT_TRUE(archive.has_value());
	EXPECT_EQ(ReadEntry(*archive, "hero"), "hero data");
	EXPECT_EQ(ReadEntry(*archive, "game"), "game data");
	EXPECT_EQ(ReadEntry(*archive, "templ02"), "level data");
}

TEST(MpqWriter, OverwritesExistingEntry)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	CreateSave(path);

	{
		MpqWriter writer(path);
		WriteEntry(writer, "hero", "new hero data");
	}

	auto archive = OpenArchive(path);
	ASSERT_TRUE(archive.has_value());
	EXPECT_EQ(ReadEntry(*archive, "hero"), "new hero data");
	EXPECT_EQ(ReadEntry(*archive, "game"), "game data");
}

TEST(MpqWriter, WithoutCarryForwardReplacesArchive)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	CreateSave(path);

	{
		MpqWriter writer(path, /*carryForward=*/false);
		WriteEntry(writer, "hero", "new hero data");
	}

	auto archive = OpenArchive(path);
	ASSERT_TRUE(archive.has_value());
	EXPECT_EQ(ReadEntry(*archive, "hero"), "new hero data");
	EXPECT_FALSE(archive->HasFile("game"));
}

TEST(MpqWriter, OriginalIsUntouchedUntilWriterIsClosed)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	CreateSave(path);
	const std::vector<byte> before = ReadAll(path);

	{
		MpqWriter writer(path);
		WriteEntry(writer, "templ02", "level data");

		// If the game crashes at this point, the existing save must still be intact.
		EXPECT_EQ(ReadAll(path), before);
		auto archive = OpenArchive(path);
		ASSERT_TRUE(archive.has_value());
		EXPECT_EQ(ReadEntry(*archive, "hero"), "hero data");
		EXPECT_EQ(ReadEntry(*archive, "game"), "game data");
	}

	EXPECT_NE(ReadAll(path), before);
}

TEST(MpqWriter, DoesNotOverwriteArchiveThatCannotBeOpened)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	// Stands in for a save that can't be read right now, e.g. because of an I/O error.
	WriteAll(path, "not an MPQ archive");
	const std::vector<byte> before = ReadAll(path);

	{
		MpqWriter writer(path);
		EXPECT_FALSE(writer.WriteFile("templ02", reinterpret_cast<const byte *>("x"), 1));
	}

	EXPECT_EQ(ReadAll(path), before);
}

#ifdef __linux__
TEST(MpqWriter, FailedWriteKeepsOriginal)
{
	const std::string path = GetTestPath(".sv");
	const std::string tmpPath = GetTestPath(".tmp");
	RemoveFile(path.c_str());
	CreateSave(path);
	const std::vector<byte> before = ReadAll(path);

	// Data that does not compress, so that it ends up being written as is.
	std::vector<byte> data(256 * 1024);
	uint32_t state = 1;
	for (byte &value : data) {
		state = state * 1103515245 + 12345;
		value = static_cast<byte>(state >> 16);
	}

	{
		MpqWriter writer(path);
		WriteEntry(writer, "game", "new game data");

		// Stands in for the disk being full.
		rlimit oldLimit;
		ASSERT_EQ(getrlimit(RLIMIT_FSIZE, &oldLimit), 0);
		const auto oldHandler = std::signal(SIGXFSZ, SIG_IGN);
		rlimit limit = oldLimit;
		limit.rlim_cur = 128 * 1024;
		ASSERT_EQ(setrlimit(RLIMIT_FSIZE, &limit), 0);
		const bool written = writer.WriteFile("hero", data.data(), data.size());
		setrlimit(RLIMIT_FSIZE, &oldLimit);
		std::signal(SIGXFSZ, oldHandler);
		EXPECT_FALSE(written);

		// The callers don't check for errors and carry on with the next file.
		EXPECT_FALSE(writer.WriteFile("hotkeys", data.data(), 1));
		EXPECT_FALSE(writer.HasFile("game"));
		EXPECT_FALSE(writer.Close());
	}

	EXPECT_EQ(ReadAll(path), before);
	EXPECT_FALSE(FileExists(tmpPath.c_str()));
}
#endif

/** Adds a level to a save that has been tampered with and checks that nothing has been lost. */
void CheckSaveIsUsable(const std::string &path)
{
	{
		MpqWriter writer(path);
		WriteEntry(writer, "templ02", "level data");
		EXPECT_TRUE(writer.Close());
	}
	auto archive = OpenArchive(path);
	ASSERT_TRUE(archive.has_value());
	EXPECT_EQ(ReadEntry(*archive, "hero"), "hero data");
	EXPECT_EQ(ReadEntry(*archive, "game"), "game data");
	EXPECT_EQ(ReadEntry(*archive, "templ02"), "level data");
}

/** Checks that a save that can't be used is left alone. */
void CheckSaveIsNotModified(const std::string &path)
{
	const std::vector<byte> before = ReadAll(path);
	{
		MpqWriter writer(path);
		EXPECT_FALSE(writer.WriteFile("templ02", reinterpret_cast<const byte *>("x"), 1));
		EXPECT_FALSE(writer.Close());
	}
	EXPECT_EQ(ReadAll(path), before);
}

// Versions up to 1.5.5 could leave a file that is larger than its header says if they were
// interrupted while saving, and then replaced it with an empty archive on the next save.
TEST(MpqWriter, KeepsFilesWhenArchiveHasTrailingData)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	CreateSave(path);
	std::uintmax_t size;
	ASSERT_TRUE(GetFileSize(path.c_str(), &size));
	ASSERT_TRUE(ResizeFile(path.c_str(), size + 5000));
	CheckSaveIsUsable(path);
}

TEST(MpqWriter, KeepsFilesWhenArchiveIsMissingPadding)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	CreateSave(path);
	std::vector<byte> data = ReadAll(path);
	// Claim that the file is supposed to be a little larger than it is.
	const uint32_t size = static_cast<uint32_t>(data.size()) + 1000;
	for (int i = 0; i < 4; i++)
		data[8 + i] = static_cast<byte>(size >> (8 * i));
	WriteAll(path, { reinterpret_cast<const char *>(data.data()), data.size() });
	CheckSaveIsUsable(path);
}

TEST(MpqWriter, DoesNotModifyTruncatedArchive)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	{
		MpqWriter writer(path);
		const std::vector<byte> data(100);
		for (int i = 0; i < 100; i++)
			ASSERT_TRUE(writer.WriteFile(("file" + std::to_string(i)).c_str(), data.data(), data.size()));
	}
	std::uintmax_t size;
	ASSERT_TRUE(GetFileSize(path.c_str(), &size));
	ASSERT_TRUE(ResizeFile(path.c_str(), size - 1024));
	CheckSaveIsNotModified(path);
}

// Development versions of 1.6 placed the tables at a different offset.
TEST(MpqWriter, DoesNotModifyArchiveWithDifferentLayout)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	CreateSave(path);
	std::vector<byte> data = ReadAll(path);
	data[20] = static_cast<byte>(32); // blockEntriesOffset
	WriteAll(path, { reinterpret_cast<const char *>(data.data()), data.size() });
	CheckSaveIsNotModified(path);
}

TEST(MpqWriter, CloseReplacesOriginal)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	CreateSave(path);

	MpqWriter writer(path);
	WriteEntry(writer, "hero", "new hero data");
	EXPECT_TRUE(writer.Close());

	auto archive = OpenArchive(path);
	ASSERT_TRUE(archive.has_value());
	EXPECT_EQ(ReadEntry(*archive, "hero"), "new hero data");
	EXPECT_EQ(ReadEntry(*archive, "game"), "game data");
}

TEST(MpqWriter, RemovesStaleTempFile)
{
	const std::string path = GetTestPath(".sv");
	const std::string tmpPath = GetTestPath(".tmp");
	RemoveFile(path.c_str());
	CreateSave(path);
	WriteAll(tmpPath, "left over from an interrupted save");

	{
		MpqWriter writer(path);
		WriteEntry(writer, "templ02", "level data");
	}

	EXPECT_FALSE(FileExists(tmpPath.c_str()));
	auto archive = OpenArchive(path);
	ASSERT_TRUE(archive.has_value());
	EXPECT_EQ(ReadEntry(*archive, "hero"), "hero data");
	EXPECT_EQ(ReadEntry(*archive, "templ02"), "level data");
}

TEST(MpqWriter, CreatesNewArchive)
{
	const std::string path = GetTestPath(".sv");
	const std::string tmpPath = GetTestPath(".tmp");
	RemoveFile(path.c_str());

	CreateSave(path);

	EXPECT_FALSE(FileExists(tmpPath.c_str()));
	auto archive = OpenArchive(path);
	ASSERT_TRUE(archive.has_value());
	EXPECT_EQ(ReadEntry(*archive, "hero"), "hero data");
}

} // namespace
