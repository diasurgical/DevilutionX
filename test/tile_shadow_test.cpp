#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include "engine/render/scrollrt.h"
#include "levels/dun_tile.hpp"
#include "levels/trigs.h"

namespace devilution {
namespace {

constexpr int Width = TILE_WIDTH;
constexpr int Height = 96;

std::vector<uint8_t> Mark(TileType type, const std::vector<uint8_t> &src, int col, int rowBase)
{
	std::vector<uint8_t> mask(Width * Height, 0);
	MarkTileFrame(src.data(), type, mask.data(), Width, col, rowBase);
	return mask;
}

/** Whether the pixel at height z and column column is in the mask. */
bool At(const std::vector<uint8_t> &mask, int z, int column)
{
	return mask[static_cast<size_t>(z) * Width + column] != 0;
}

/** Encodes one row of a TransparentSquare: pairs of (opaque run, transparent run). */
void EncodeRow(std::vector<uint8_t> &src, const std::vector<int> &runs)
{
	for (size_t i = 0; i < runs.size(); i += 2) {
		const int opaque = runs[i];
		if (opaque > 0) {
			src.push_back(static_cast<uint8_t>(opaque));
			src.insert(src.end(), opaque, 77);
		}
		if (i + 1 < runs.size() && runs[i + 1] > 0)
			src.push_back(static_cast<uint8_t>(-runs[i + 1]));
	}
}

std::vector<uint8_t> TriangleData()
{
	std::vector<uint8_t> src;
	for (int width = 2; width <= DunFrameWidth; width += 2)
		src.insert(src.end(), width, 1);
	for (int width = DunFrameWidth - 2; width >= 2; width -= 2)
		src.insert(src.end(), width, 1);
	return src;
}

std::vector<uint8_t> TrapezoidData()
{
	std::vector<uint8_t> src;
	for (int width = 2; width <= DunFrameWidth; width += 2)
		src.insert(src.end(), width, 1);
	src.insert(src.end(), 16 * DunFrameWidth, 1);
	return src;
}

TEST(TileShadowTest, BaseDiamondIsFloor)
{
	const std::vector<uint8_t> mask = Mark(TileType::LeftTriangle, TriangleData(), 0, 0);
	EXPECT_TRUE(mask.empty() || std::all_of(mask.begin(), mask.end(), [](uint8_t value) { return value == 0; }));
	const std::vector<uint8_t> right = Mark(TileType::RightTriangle, TriangleData(), DunFrameWidth, 0);
	EXPECT_TRUE(std::all_of(right.begin(), right.end(), [](uint8_t value) { return value == 0; }));
}

TEST(TileShadowTest, LeftTriangleIsRightAligned)
{
	const std::vector<uint8_t> mask = Mark(TileType::LeftTriangle, TriangleData(), 0, DunFrameHeight);
	EXPECT_TRUE(At(mask, 32, 0)); // widest row, leftmost column
	EXPECT_TRUE(At(mask, 2, 30)); // bottom row, x = 30
	EXPECT_TRUE(At(mask, 2, 31));
	EXPECT_FALSE(At(mask, 2, 29));
	EXPECT_TRUE(At(mask, 32, 30)); // top row, x = 30
	EXPECT_FALSE(At(mask, 47, 30));
}

TEST(TileShadowTest, RightTriangleIsLeftAligned)
{
	const std::vector<uint8_t> mask = Mark(TileType::RightTriangle, TriangleData(), DunFrameWidth, DunFrameHeight);
	EXPECT_TRUE(At(mask, 1, 32)); // bottom row, x = 0
	EXPECT_FALSE(At(mask, 0, 32));
	EXPECT_TRUE(At(mask, 31, 63)); // widest row, rightmost column
	EXPECT_FALSE(At(mask, 32, 63));
	EXPECT_TRUE(At(mask, 17, 32)); // row 16, x = 0
}

TEST(TileShadowTest, SquareIsRaisedAboveTheFloor)
{
	const std::vector<uint8_t> mask = Mark(TileType::Square, std::vector<uint8_t>(DunFrameWidth * DunFrameHeight, 0), 0, DunFrameHeight);
	EXPECT_TRUE(At(mask, 17, 0));  // bottom row at the leftmost column, 15 rows of diamond above 0
	EXPECT_TRUE(At(mask, 33, 31)); // top row, rightmost column
	EXPECT_FALSE(At(mask, 16, 0));
}

TEST(TileShadowTest, TransparentSquareKeepsPixelsAboveTheDiamond)
{
	std::vector<uint8_t> src;
	for (int y = 0; y < 20; y++)
		EncodeRow(src, { 0, 32 });
	EncodeRow(src, { 2, 30 }); // row 20: columns 0-1, left of the diamond
	for (int y = 21; y < DunFrameHeight; y++)
		EncodeRow(src, { 0, 32 });
	const std::vector<uint8_t> mask = Mark(TileType::TransparentSquare, src, 0, 0);
	EXPECT_TRUE(At(mask, 5, 0)); // 20 rows up, diamond edge at row 15
	EXPECT_TRUE(At(mask, 5, 1));
	EXPECT_FALSE(At(mask, 4, 0));

	std::vector<uint8_t> floor;
	EncodeRow(floor, { 2, 30 }); // row 0: columns 0-1 are outside the triangle, below it
	for (int y = 1; y < DunFrameHeight; y++)
		EncodeRow(floor, { 0, 32 });
	const std::vector<uint8_t> floorMask = Mark(TileType::TransparentSquare, floor, 0, 0);
	EXPECT_TRUE(std::all_of(floorMask.begin(), floorMask.end(), [](uint8_t value) { return value == 0; }));
}

TEST(TileShadowTest, StairwaysAreExcludedPerLevelType)
{
	const dungeon_type previousLevelType = leveltype;

	leveltype = DTYPE_CATHEDRAL;
	EXPECT_TRUE(IsStairwayPiece(105)); // stairs down from the cathedral
	EXPECT_FALSE(IsStairwayPiece(9));  // low obstacle, not a stairway

	leveltype = DTYPE_CATACOMBS;
	EXPECT_TRUE(IsStairwayPiece(269));
	EXPECT_FALSE(IsStairwayPiece(105)); // the id belongs to another level type

	leveltype = DTYPE_CRYPT;
	EXPECT_TRUE(IsStairwayPiece(124));
	EXPECT_TRUE(IsStairwayPiece(156));

	leveltype = previousLevelType;
}

TEST(TileShadowTest, TrapezoidsHaveAFullUpperHalf)
{
	const std::vector<uint8_t> left = Mark(TileType::LeftTrapezoid, TrapezoidData(), 0, DunFrameHeight);
	EXPECT_TRUE(At(left, 33, 0)); // top rectangle, leftmost column
	EXPECT_TRUE(At(left, 2, 30)); // bottom row
	EXPECT_FALSE(At(left, 2, 29));

	const std::vector<uint8_t> right = Mark(TileType::RightTrapezoid, TrapezoidData(), DunFrameWidth, DunFrameHeight);
	EXPECT_TRUE(At(right, 32, 63)); // top rectangle, rightmost column
	EXPECT_TRUE(At(right, 1, 32));  // bottom row
	EXPECT_FALSE(At(right, 1, 34));
}

} // namespace
} // namespace devilution
