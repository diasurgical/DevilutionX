#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "mpq/mpq_reader.hpp"
#include "mpq/mpq_writer.hpp"
#include "utils/file_util.h"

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

std::vector<std::byte> ReadAll(const std::string &path)
{
	std::vector<std::byte> result;
	FILE *file = std::fopen(path.c_str(), "rb");
	if (file == nullptr)
		return result;
	std::byte buf[4096];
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

void WriteEntry(MpqWriter &writer, std::string_view name, std::string_view contents)
{
	ASSERT_TRUE(writer.WriteFile(name, reinterpret_cast<const std::byte *>(contents.data()), contents.size()));
}

std::string ReadEntry(MpqArchive &archive, std::string_view name)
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

	auto archive = MpqArchive::Open(path.c_str());
	ASSERT_TRUE(archive.has_value()) << archive.error();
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

	auto archive = MpqArchive::Open(path.c_str());
	ASSERT_TRUE(archive.has_value()) << archive.error();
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

	auto archive = MpqArchive::Open(path.c_str());
	ASSERT_TRUE(archive.has_value()) << archive.error();
	EXPECT_EQ(ReadEntry(*archive, "hero"), "new hero data");
	EXPECT_FALSE(archive->HasFile("game"));
}

TEST(MpqWriter, OriginalIsUntouchedUntilWriterIsClosed)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	CreateSave(path);
	const std::vector<std::byte> before = ReadAll(path);

	{
		MpqWriter writer(path);
		WriteEntry(writer, "templ02", "level data");

		// If the game crashes at this point, the existing save must still be intact.
		EXPECT_EQ(ReadAll(path), before);
		auto archive = MpqArchive::Open(path.c_str());
		ASSERT_TRUE(archive.has_value()) << archive.error();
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
	const std::vector<std::byte> before = ReadAll(path);

	{
		MpqWriter writer(path);
		EXPECT_FALSE(writer.WriteFile("templ02", reinterpret_cast<const std::byte *>("x"), 1));
	}

	EXPECT_EQ(ReadAll(path), before);
}

TEST(MpqWriter, FailedWriteKeepsOriginal)
{
	const std::string path = GetTestPath(".sv");
	const std::string tmpPath = GetTestPath(".tmp");
	RemoveFile(path.c_str());
	CreateSave(path);
	const std::vector<std::byte> before = ReadAll(path);

	{
		MpqWriter writer(path);
		WriteEntry(writer, "game", "new game data");
		// Null data with a non-zero size makes mpqfs reject the file. This stands
		// in for any failure to add a file, e.g. because the disk is full.
		EXPECT_FALSE(writer.WriteFile("hero", nullptr, 1));
		// The callers don't check for errors and carry on with the next file.
		EXPECT_FALSE(writer.WriteFile("hotkeys", reinterpret_cast<const std::byte *>("x"), 1));
		EXPECT_FALSE(writer.Close());
	}

	EXPECT_EQ(ReadAll(path), before);
	EXPECT_FALSE(FileExists(tmpPath.c_str()));
}

TEST(MpqWriter, CloseReplacesOriginal)
{
	const std::string path = GetTestPath(".sv");
	RemoveFile(path.c_str());
	CreateSave(path);

	MpqWriter writer(path);
	WriteEntry(writer, "hero", "new hero data");
	EXPECT_TRUE(writer.Close());

	auto archive = MpqArchive::Open(path.c_str());
	ASSERT_TRUE(archive.has_value()) << archive.error();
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
	auto archive = MpqArchive::Open(path.c_str());
	ASSERT_TRUE(archive.has_value()) << archive.error();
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
	auto archive = MpqArchive::Open(path.c_str());
	ASSERT_TRUE(archive.has_value()) << archive.error();
	EXPECT_EQ(ReadEntry(*archive, "hero"), "hero data");
}

TEST(MpqWriter, MoveAssignmentDiscardsPendingWrites)
{
	const std::string path = GetTestPath(".sv");
	const std::string otherPath = GetTestPath("_Other.sv");
	RemoveFile(path.c_str());
	RemoveFile(otherPath.c_str());
	CreateSave(path);
	const std::vector<std::byte> before = ReadAll(path);

	{
		MpqWriter writer(path);
		WriteEntry(writer, "templ02", "level data");
		writer = MpqWriter(otherPath);
	}

	EXPECT_EQ(ReadAll(path), before);
	EXPECT_TRUE(FileExists(otherPath.c_str()));
}

} // namespace
