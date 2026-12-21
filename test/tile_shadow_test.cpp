#include <array>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include "engine/render/scrollrt.h"
#include "levels/dun_tile.hpp"

namespace devilution {
namespace {

using Mask = std::array<std::array<uint8_t, DunFrameWidth>, DunFrameHeight>;

Mask Mark(TileType type, const std::vector<uint8_t> &src)
{
	Mask mask {};
	MarkTileFrame(src.data(), type, &mask[0][0], DunFrameWidth, 0, 0);
	return mask;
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

TEST(TileShadowTest, SquareIsAllOpaque)
{
	const Mask mask = Mark(TileType::Square, std::vector<uint8_t>(DunFrameWidth * DunFrameHeight, 0));
	for (const auto &row : mask)
		for (uint8_t pixel : row)
			EXPECT_EQ(pixel, 1);
}

TEST(TileShadowTest, TransparentSquareKeepsItsRuns)
{
	std::vector<uint8_t> src;
	EncodeRow(src, { 4, 28 }); // bottom row: columns 0-3
	for (int y = 1; y < DunFrameHeight - 1; y++)
		EncodeRow(src, { 0, 32 });
	EncodeRow(src, { 16, 16 }); // top row: columns 0-15
	const Mask mask = Mark(TileType::TransparentSquare, src);
	EXPECT_EQ(mask[0][3], 1);
	EXPECT_EQ(mask[0][4], 0);
	EXPECT_EQ(mask[15][30], 0);
	EXPECT_EQ(mask[DunFrameHeight - 1][15], 1);
	EXPECT_EQ(mask[DunFrameHeight - 1][16], 0);
}

TEST(TileShadowTest, LeftTriangleIsRightAligned)
{
	const Mask mask = Mark(TileType::LeftTriangle, TriangleData());
	EXPECT_EQ(mask[0][30], 1);
	EXPECT_EQ(mask[0][29], 0);
	EXPECT_EQ(mask[0][0], 0);
	EXPECT_EQ(mask[15][0], 1); // full width at the middle
	EXPECT_EQ(mask[16][0], 0);
	EXPECT_EQ(mask[16][2], 1);
	EXPECT_EQ(mask[30][30], 1);
	EXPECT_EQ(mask[30][29], 0);
	EXPECT_EQ(mask[31][30], 0); // a triangle is one row short
}

TEST(TileShadowTest, RightTriangleIsLeftAligned)
{
	const Mask mask = Mark(TileType::RightTriangle, TriangleData());
	EXPECT_EQ(mask[0][0], 1);
	EXPECT_EQ(mask[0][1], 1);
	EXPECT_EQ(mask[0][2], 0);
	EXPECT_EQ(mask[15][31], 1);
	EXPECT_EQ(mask[16][0], 1);
	EXPECT_EQ(mask[16][29], 1);
	EXPECT_EQ(mask[16][30], 0);
	EXPECT_EQ(mask[30][0], 1);
	EXPECT_EQ(mask[30][1], 1);
	EXPECT_EQ(mask[31][0], 0);
}

TEST(TileShadowTest, TrapezoidsHaveAFullUpperHalf)
{
	const Mask left = Mark(TileType::LeftTrapezoid, TrapezoidData());
	EXPECT_EQ(left[0][30], 1);
	EXPECT_EQ(left[0][0], 0);
	EXPECT_EQ(left[15][0], 1);
	EXPECT_EQ(left[16][31], 1);
	EXPECT_EQ(left[31][0], 1);

	const Mask right = Mark(TileType::RightTrapezoid, TrapezoidData());
	EXPECT_EQ(right[0][0], 1);
	EXPECT_EQ(right[0][31], 0);
	EXPECT_EQ(right[16][31], 1);
	EXPECT_EQ(right[31][0], 1);
}

} // namespace
} // namespace devilution
