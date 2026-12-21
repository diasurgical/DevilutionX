#include "engine/render/light_render.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

#include "engine/displacement.hpp"
#include "engine/light_tables.hpp"
#include "engine/lighting_defs.hpp"
#include "engine/point.hpp"
#include "engine/render/overlapped_memset.hpp"
#include "levels/dun_tile.hpp"
#include "levels/dun_tile_data.hpp"
#include "levels/gendung_defs.hpp"
#include "utils/attributes.h"

namespace devilution {

// Height of the sprite on each tile, in quarter tiles. Filled in before the shadow pass.

namespace {

std::vector<uint8_t> LightmapBuffer;

// Divides rounding toward negative infinity, unlike integer division.
constexpr int FloorDiv(int value, int divisor)
{
	return value >= 0 ? value / divisor : (value - divisor + 1) / divisor;
}

bool TileBlocksLight(Point tile)
{
	if (!InDungeonBounds(tile))
		return true;
	return TileHasAny(tile, TileProperties::BlockLight);
}

// Percent of the brightness a shadow keeps: walls bounce part of the light back, sprite shadows
// are deeper (see the Sprite Shadow Bounce option).
constexpr int WallBounce = 35;

/**
 * @brief The light a shadowed spot keeps.
 */
uint8_t ShadowedLevel(uint8_t level, int bounce)
{
	return static_cast<uint8_t>(std::min<int>(LightsMax - 1, LightsMax - (LightsMax - level) * bounce / 100));
}

void RenderFullTile(Point position, uint8_t lightLevel, uint8_t *lightmap, uint16_t pitch)
{
	uint8_t *top = lightmap + ((position.y + 1) * pitch) + position.x - (TILE_WIDTH / 2);
	uint8_t *bottom = top + ((TILE_HEIGHT - 2) * pitch);
	for (int y = 0, w = 4; y < TILE_HEIGHT / 2 - 1; y++, w += 4) {
		const int x = (TILE_WIDTH - w) / 2;
		FillBytesUpTo64(top + x, w, lightLevel);
		FillBytesUpTo64(bottom + x, w, lightLevel);
		top += pitch;
		bottom -= pitch;
	}
	FillBytesUpTo64(top, TILE_WIDTH, lightLevel);
}

int DecrementTowardZero(int num)
{
	return num - ((num >> 31) | 1);
}

// Half-space method for drawing triangles
// Points must be provided using counter-clockwise rotation
// https://web.archive.org/web/20050408192410/http://sw-shader.sourceforge.net/rasterizer.html
void RenderTriangle(Point p1, Point p2, Point p3, uint8_t lightLevel, uint8_t *lightmap, uint16_t pitch, uint16_t scanLines)
{
	// Deltas (points are already 28.4 fixed-point)
	const int dx12 = p1.x - p2.x;
	const int dx23 = p2.x - p3.x;
	const int dx31 = p3.x - p1.x;

	const int dy12 = p1.y - p2.y;
	const int dy23 = p2.y - p3.y;
	const int dy31 = p3.y - p1.y;

	// 24.8 fixed-point deltas
	const int fdx12 = dx12 << 4;
	const int fdx23 = dx23 << 4;
	const int fdx31 = dx31 << 4;

	const int fdy12 = dy12 << 4;
	const int fdy23 = dy23 << 4;
	const int fdy31 = dy31 << 4;

	// Bounding rectangle
	const int minx = std::max((std::min({ p1.x, p2.x, p3.x }) + 0xF) >> 4, 0);
	const int maxx = std::min<int>((std::max({ p1.x, p2.x, p3.x }) + 0xF) >> 4, pitch);
	const int xlen = maxx - minx;
	if (xlen <= 0) return;
	const int miny = std::max((std::min({ p1.y, p2.y, p3.y }) + 0xF) >> 4, 0);
	const int maxy = std::min<int>((std::max({ p1.y, p2.y, p3.y }) + 0xF) >> 4, scanLines);
	if (maxy <= miny) return;

	uint8_t *dst = lightmap + static_cast<ptrdiff_t>(miny * pitch);

	// Half-edge constants
	constexpr auto CalcHalfEdge = [](const Point &p, int dx, int dy) {
		return (dy * p.x) - (dx * p.y) +
		    // Correct for fill convention
		    (dy < 0 || (dy == 0 && dx > 0) ? 1 : 0);
	};
	const int c1 = CalcHalfEdge(p1, dx12, dy12);
	const int c2 = CalcHalfEdge(p2, dx23, dy23);
	const int c3 = CalcHalfEdge(p3, dx31, dy31);

	constexpr auto CalcCy = [](int minx, int miny, int dx, int dy) {
		return (dx * (miny << 4)) - (dy * (minx << 4));
	};

	int cy1 = c1 + CalcCy(minx, miny, dx12, dy12);
	int cy2 = c2 + CalcCy(minx, miny, dx23, dy23);
	int cy3 = c3 + CalcCy(minx, miny, dx31, dy31);

	for (int y = miny; y < maxy; y++) {
		const int cxe1 = cy1 - (fdy12 * xlen);
		const int cxe2 = cy2 - (fdy23 * xlen);
		const int cxe3 = cy3 - (fdy31 * xlen);

		constexpr auto CalcStartX = [](int xlen, int cx, int cxe, int fdy) -> int {
			if (cx > 0) return 0;
			if (cxe <= 0) return xlen;
			return (cx + DecrementTowardZero(fdy)) / fdy;
		};

		const int startx = minx + std::max({
		                       CalcStartX(xlen, cy1, cxe1, fdy12),
		                       CalcStartX(xlen, cy2, cxe2, fdy23),
		                       CalcStartX(xlen, cy3, cxe3, fdy31),
		                   });

		constexpr auto CalcEndX = [](int xlen, int cx, int cxe, int fdy) -> int {
			if (cxe > 0) return xlen;
			if (cx <= 0) return 0;
			return (cx + DecrementTowardZero(fdy)) / fdy;
		};

		const int endx = minx + std::min({
		                     CalcEndX(xlen, cy1, cxe1, fdy12),
		                     CalcEndX(xlen, cy2, cxe2, fdy23),
		                     CalcEndX(xlen, cy3, cxe3, fdy31),
		                 });

		if (startx < endx)
			FillBytesUpTo64(&dst[startx], endx - startx, lightLevel);

		cy1 += fdx12;
		cy2 += fdx23;
		cy3 += fdx31;

		dst += pitch;
	}
}

uint8_t GetLightLevel(const uint8_t tileLights[MAXDUNX][MAXDUNY], Point tile)
{
	const int x = std::clamp(tile.x, 0, MAXDUNX - 1);
	const int y = std::clamp(tile.y, 0, MAXDUNY - 1);
	return tileLights[x][y];
}

// InterpTable[n][d] = ((n << 4) + 8) / d
// n = lightLevel - q1, d = q2 - q1, both in [0, 15].
// Constraint n < d is always guaranteed by the caller (q1 <= lightLevel < q2).
constexpr auto InterpTable = []() constexpr {
	std::array<std::array<uint8_t, 16>, 15> t = {};
	for (int n = 0; n < 15; ++n)
		for (int d = 1; d < 16; ++d)
			t[n][d] = static_cast<uint8_t>((n * 16 + 8) / d);
	return t;
}();

uint8_t Interpolate(int q1, int q2, int lightLevel)
{
	return InterpTable[lightLevel - q1][q2 - q1];
}

void RenderCell(uint8_t quad[4], Point position, uint8_t lightLevel, uint8_t *lightmap, uint16_t pitch, uint16_t scanLines)
{
	const Point center0 = position;
	const Point center1 = position + Displacement { TILE_WIDTH / 2, TILE_HEIGHT / 2 };
	const Point center2 = position + Displacement { 0, TILE_HEIGHT };
	const Point center3 = position + Displacement { -TILE_WIDTH / 2, TILE_HEIGHT / 2 };

	// 28.4 fixed-point coordinates
	constexpr int fpOne = 1 << 4;
	const Point fpCenter0 = center0 * fpOne;
	const Point fpCenter1 = center1 * fpOne;
	const Point fpCenter2 = center2 * fpOne;
	const Point fpCenter3 = center3 * fpOne;

	// Marching squares
	// https://en.wikipedia.org/wiki/Marching_squares
	uint8_t shape = 0;
	shape |= quad[0] <= lightLevel ? 8 : 0;
	shape |= quad[1] <= lightLevel ? 4 : 0;
	shape |= quad[2] <= lightLevel ? 2 : 0;
	shape |= quad[3] <= lightLevel ? 1 : 0;

	switch (shape) {
	// The whole cell is darker than lightLevel
	case 0: break;

	// Fill in the bottom-left corner of the cell
	// In isometric view, only the west tile of the quad is lit
	case 1: {
		const uint8_t bottomFactor = Interpolate(quad[3], quad[2], lightLevel);
		const uint8_t leftFactor = Interpolate(quad[3], quad[0], lightLevel);
		const Point p1 = fpCenter3 + (center2 - center3) * bottomFactor;
		const Point p2 = fpCenter3;
		const Point p3 = fpCenter3 + (center0 - center3) * leftFactor;
		RenderTriangle(p1, p3, p2, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in the bottom-right corner of the cell
	// In isometric view, only the south tile of the quad is lit
	case 2: {
		const uint8_t rightFactor = Interpolate(quad[2], quad[1], lightLevel);
		const uint8_t bottomFactor = Interpolate(quad[2], quad[3], lightLevel);
		const Point p1 = fpCenter2 + (center1 - center2) * rightFactor;
		const Point p2 = fpCenter2;
		const Point p3 = fpCenter2 + (center3 - center2) * bottomFactor;
		RenderTriangle(p1, p3, p2, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in the bottom half of the cell
	// In isometric view, the south and west tiles of the quad are lit
	case 3: {
		const uint8_t rightFactor = Interpolate(quad[2], quad[1], lightLevel);
		const uint8_t leftFactor = Interpolate(quad[3], quad[0], lightLevel);
		const Point p1 = fpCenter2 + (center1 - center2) * rightFactor;
		const Point p2 = fpCenter2;
		const Point p3 = fpCenter3;
		const Point p4 = fpCenter3 + (center1 - center2) * leftFactor;
		RenderTriangle(p1, p4, p2, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p2, p4, p3, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in the top-right corner of the cell
	// In isometric view, only the east tile of the quad is lit
	case 4: {
		const uint8_t topFactor = Interpolate(quad[1], quad[0], lightLevel);
		const uint8_t rightFactor = Interpolate(quad[1], quad[2], lightLevel);
		const Point p1 = fpCenter1 + (center0 - center1) * topFactor;
		const Point p2 = fpCenter1;
		const Point p3 = fpCenter1 + (center2 - center1) * rightFactor;
		RenderTriangle(p1, p3, p2, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in the top-right and bottom-left corners of the cell
	// Use the average of all values in the quad to determine whether to fill in the center
	// In isometric view, the east and west tiles of the quad are lit
	case 5: {
		const uint8_t cell = (quad[0] + quad[1] + quad[2] + quad[3] + 2) / 4;
		const uint8_t topFactor = Interpolate(quad[1], quad[0], lightLevel);
		const uint8_t rightFactor = Interpolate(quad[1], quad[2], lightLevel);
		const uint8_t bottomFactor = Interpolate(quad[3], quad[2], lightLevel);
		const uint8_t leftFactor = Interpolate(quad[3], quad[0], lightLevel);
		const Point p1 = fpCenter1 + (center0 - center1) * topFactor;
		const Point p2 = fpCenter1;
		const Point p3 = fpCenter1 + (center2 - center1) * rightFactor;
		const Point p4 = fpCenter3 + (center2 - center3) * bottomFactor;
		const Point p5 = fpCenter3;
		const Point p6 = fpCenter3 + (center0 - center3) * leftFactor;

		if (cell <= lightLevel) {
			const uint8_t midFactor0 = static_cast<uint8_t>(fpOne - Interpolate(cell, quad[0], lightLevel));
			const uint8_t midFactor2 = static_cast<uint8_t>(fpOne - Interpolate(cell, quad[2], lightLevel));
			const Point p7 = fpCenter0 + (center2 - center0) / 2 * midFactor0;
			const Point p8 = fpCenter2 + (center0 - center2) / 2 * midFactor2;
			RenderTriangle(p1, p7, p2, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p2, p7, p8, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p2, p8, p3, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p4, p8, p5, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p5, p8, p7, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p5, p7, p6, lightLevel, lightmap, pitch, scanLines);
		} else {
			const uint8_t midFactor1 = Interpolate(quad[1], cell, lightLevel);
			const uint8_t midFactor3 = Interpolate(quad[3], cell, lightLevel);
			const Point p7 = fpCenter1 + (center3 - center1) / 2 * midFactor1;
			const Point p8 = fpCenter3 + (center1 - center3) / 2 * midFactor3;
			RenderTriangle(p1, p7, p2, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p2, p7, p3, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p4, p8, p5, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p5, p8, p6, lightLevel, lightmap, pitch, scanLines);
		}
	} break;

	// Fill in the right half of the cell
	// In isometric view, the south and east tiles of the quad are lit
	case 6: {
		const uint8_t topFactor = Interpolate(quad[1], quad[0], lightLevel);
		const uint8_t bottomFactor = Interpolate(quad[2], quad[3], lightLevel);
		const Point p1 = fpCenter1 + (center0 - center1) * topFactor;
		const Point p2 = fpCenter1;
		const Point p3 = fpCenter2;
		const Point p4 = fpCenter2 + (center3 - center2) * bottomFactor;
		RenderTriangle(p1, p4, p2, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p2, p4, p3, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in everything except the top-left corner of the cell
	// In isometric view, the south, east, and west tiles of the quad are lit
	case 7: {
		const uint8_t topFactor = Interpolate(quad[1], quad[0], lightLevel);
		const uint8_t leftFactor = Interpolate(quad[3], quad[0], lightLevel);
		const Point p1 = fpCenter1 + (center0 - center1) * topFactor;
		const Point p2 = fpCenter1;
		const Point p3 = fpCenter2;
		const Point p4 = fpCenter3;
		const Point p5 = fpCenter3 + (center0 - center3) * leftFactor;
		RenderTriangle(p1, p3, p2, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p1, p5, p3, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p3, p5, p4, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in the top-left corner of the cell
	// In isometric view, only the north tile of the quad is lit
	case 8: {
		const uint8_t topFactor = Interpolate(quad[0], quad[1], lightLevel);
		const uint8_t leftFactor = Interpolate(quad[0], quad[3], lightLevel);
		const Point p1 = fpCenter0;
		const Point p2 = fpCenter0 + (center1 - center0) * topFactor;
		const Point p3 = fpCenter0 + (center3 - center0) * leftFactor;
		RenderTriangle(p1, p3, p2, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in the left half of the cell
	// In isometric view, the north and west tiles of the quad are lit
	case 9: {
		const uint8_t topFactor = Interpolate(quad[0], quad[1], lightLevel);
		const uint8_t bottomFactor = Interpolate(quad[3], quad[2], lightLevel);
		const Point p1 = fpCenter0;
		const Point p2 = fpCenter0 + (center1 - center0) * topFactor;
		const Point p3 = fpCenter3 + (center2 - center3) * bottomFactor;
		const Point p4 = fpCenter3;
		RenderTriangle(p1, p3, p2, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p1, p4, p3, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in the top-left and bottom-right corners of the cell
	// Use the average of all values in the quad to determine whether to fill in the center
	// In isometric view, the north and south tiles of the quad are lit
	case 10: {
		const uint8_t cell = (quad[0] + quad[1] + quad[2] + quad[3] + 2) / 4;
		const uint8_t topFactor = Interpolate(quad[0], quad[1], lightLevel);
		const uint8_t rightFactor = Interpolate(quad[2], quad[1], lightLevel);
		const uint8_t bottomFactor = Interpolate(quad[2], quad[3], lightLevel);
		const uint8_t leftFactor = Interpolate(quad[0], quad[3], lightLevel);
		const Point p1 = fpCenter0;
		const Point p2 = fpCenter0 + (center1 - center0) * topFactor;
		const Point p3 = fpCenter2 + (center1 - center2) * rightFactor;
		const Point p4 = fpCenter2;
		const Point p5 = fpCenter2 + (center3 - center2) * bottomFactor;
		const Point p6 = fpCenter0 + (center3 - center0) * leftFactor;

		if (cell <= lightLevel) {
			const uint8_t midFactor1 = static_cast<uint8_t>(fpOne - Interpolate(cell, quad[1], lightLevel));
			const uint8_t midFactor3 = static_cast<uint8_t>(fpOne - Interpolate(cell, quad[3], lightLevel));
			const Point p7 = fpCenter1 + (center3 - center1) / 2 * midFactor1;
			const Point p8 = fpCenter3 + (center1 - center3) / 2 * midFactor3;
			RenderTriangle(p1, p7, p2, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p1, p6, p8, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p1, p8, p7, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p3, p7, p4, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p4, p8, p5, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p4, p7, p8, lightLevel, lightmap, pitch, scanLines);
		} else {
			const uint8_t midFactor0 = Interpolate(quad[0], cell, lightLevel);
			const uint8_t midFactor2 = Interpolate(quad[2], cell, lightLevel);
			const Point p7 = fpCenter0 + (center2 - center0) / 2 * midFactor0;
			const Point p8 = fpCenter2 + (center0 - center2) / 2 * midFactor2;
			RenderTriangle(p1, p7, p2, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p1, p6, p7, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p3, p8, p4, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(p4, p8, p5, lightLevel, lightmap, pitch, scanLines);
		}
	} break;

	// Fill in everything except the top-right corner of the cell
	// In isometric view, the north, south, and west tiles of the quad are lit
	case 11: {
		const uint8_t topFactor = Interpolate(quad[0], quad[1], lightLevel);
		const uint8_t rightFactor = Interpolate(quad[2], quad[1], lightLevel);
		const Point p1 = fpCenter0;
		const Point p2 = fpCenter0 + (center1 - center0) * topFactor;
		const Point p3 = fpCenter2 + (center1 - center2) * rightFactor;
		const Point p4 = fpCenter2;
		const Point p5 = fpCenter3;
		RenderTriangle(p1, p5, p2, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p2, p5, p3, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p3, p5, p4, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in the top half of the cell
	// In isometric view, the north and east tiles of the quad are lit
	case 12: {
		const uint8_t rightFactor = Interpolate(quad[1], quad[2], lightLevel);
		const uint8_t leftFactor = Interpolate(quad[0], quad[3], lightLevel);
		const Point p1 = fpCenter0;
		const Point p2 = fpCenter1;
		const Point p3 = fpCenter1 + (center2 - center1) * rightFactor;
		const Point p4 = fpCenter0 + (center3 - center0) * leftFactor;
		RenderTriangle(p1, p3, p2, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p1, p4, p3, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in everything except the bottom-right corner of the cell
	// In isometric view, the north, east, and west tiles of the quad are lit
	case 13: {
		const uint8_t rightFactor = Interpolate(quad[1], quad[2], lightLevel);
		const uint8_t bottomFactor = Interpolate(quad[3], quad[2], lightLevel);
		const Point p1 = fpCenter0;
		const Point p2 = fpCenter1;
		const Point p3 = fpCenter1 + (center2 - center1) * rightFactor;
		const Point p4 = fpCenter3 + (center2 - center3) * bottomFactor;
		const Point p5 = fpCenter3;
		RenderTriangle(p1, p3, p2, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p1, p4, p3, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p1, p5, p4, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in everything except the bottom-left corner of the cell
	// In isometric view, the north, south, and east tiles of the quad are lit
	case 14: {
		const uint8_t bottomFactor = Interpolate(quad[2], quad[3], lightLevel);
		const uint8_t leftFactor = Interpolate(quad[0], quad[3], lightLevel);
		const Point p1 = fpCenter0;
		const Point p2 = fpCenter1;
		const Point p3 = fpCenter2;
		const Point p4 = fpCenter2 + (center3 - center2) * bottomFactor;
		const Point p5 = fpCenter0 + (center3 - center0) * leftFactor;
		RenderTriangle(p1, p5, p2, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p2, p5, p4, lightLevel, lightmap, pitch, scanLines);
		RenderTriangle(p2, p4, p3, lightLevel, lightmap, pitch, scanLines);
	} break;

	// Fill in the whole cell
	// All four tiles in the quad are lit
	case 15: {
		if (center3.x < 0 || center1.x >= pitch || center0.y < 0 || center2.y >= scanLines) {
			RenderTriangle(fpCenter0, fpCenter2, fpCenter1, lightLevel, lightmap, pitch, scanLines);
			RenderTriangle(fpCenter0, fpCenter3, fpCenter2, lightLevel, lightmap, pitch, scanLines);
		} else {
			// Optimized rendering path if full tile is visible
			RenderFullTile(center0, lightLevel, lightmap, pitch);
		}
	} break;
	}
}

// How much of the player's sight reaches the tiles around a tile: 0 inside the lit area, 2 in
// the dark, 1 on the edge between them, where the shadow falls and pixels are tested one by one.
uint8_t ShadowZone(Point tile, const bool (*tileVisible)[MAXDUNY])
{
	int visible = 0;
	for (int deltaX = -1; deltaX <= 1; deltaX++) {
		for (int deltaY = -1; deltaY <= 1; deltaY++) {
			const Point neighbour { tile.x + deltaX, tile.y + deltaY };
			if (InDungeonBounds(neighbour) && tileVisible[neighbour.x][neighbour.y])
				visible++;
		}
	}
	if (visible == 9)
		return 0;
	if (visible == 0)
		return 2;
	return 1;
}

// The lightmap is drawn in isometric cells, so a pixel maps back to a tile and to a position in
// 1/32 tile units.
Point LightmapPixelPosition(Point tileOrigin, Point bufferOrigin, Point pixel)
{
	const int rowOffset = (pixel.y - bufferOrigin.y) * 2;
	const int columnOffset = pixel.x - bufferOrigin.x;
	return { (tileOrigin.x * 32) + ((rowOffset + columnOffset) / 2), (tileOrigin.y * 32) + ((rowOffset - columnOffset) / 2) };
}

// Which tile a (2 * row + column) or (2 * row - column) coordinate falls in, past the tile at the
// buffer origin. The position is truncated before it is divided, so the ranges are not symmetric
// about the tile: TileIndexBounds is the inverse of TileIndex.
int TileIndex(int coordinate)
{
	return FloorDiv((coordinate / 2) + 16, 32);
}

// The first and the last (2 * row + column) coordinate of the tile at index.
std::pair<int, int> TileIndexBounds(int index)
{
	if (index < 0)
		return { (64 * index) - 33, (64 * index) + 30 };
	return { index == 0 ? -33 : (64 * index) - 32, (64 * index) + 31 };
}

// A wall is a surface, not a position: its face is lit or dark as a whole, the light does not stop
// half way into it. An open tile on the edge takes a line test, and the tests of every second pixel
// of every second row stand in for the pixels around them.
void MarkEdgeRun(uint8_t *maskRow, int begin, int end, int y, Point tile, const LightmapShadows &shadows,
    Point tileOrigin, Point bufferOrigin, bool sampleRow, std::vector<uint8_t> &samples)
{
	const bool wall = TileBlocksLight(tile);
	for (int column = begin; column < end; column++) {
		bool blocked;
		if (wall) {
			blocked = !shadows.tileVisible[tile.x][tile.y];
		} else if (sampleRow && (column & 1) == 0) {
			blocked = IsLightShadowed(shadows.lightPosition, LightmapPixelPosition(tileOrigin, bufferOrigin, { column, y }));
			samples[column / 2] = blocked ? 1 : 0;
		} else {
			blocked = samples[column / 2] != 0;
		}
		if (blocked)
			maskRow[column] = 1;
	}
}

/**
 * @brief Projects a sprite's outline onto the floor from the light.
 *
 * A pixel z above the floor is cast to the light's ground position scaled by how high the light is
 * above the pixel, so the outline stretches away from the light and grows as it gets closer.
 */
void AddSpriteShadows(uint8_t *mask, uint16_t pitch, int height, const LightmapShadows &shadows,
    Point tileOrigin, Point bufferOrigin)
{
	const int lightHeightInPixels = std::max(1, shadows.lightHeight) * 8; // quarter tiles to screen pixels
	for (const SpriteShadow &sprite : shadows.sprites) {
		for (int i = 0; i < sprite.width * sprite.height; i++) {
			const int z = i / sprite.width; // rows are stored bottom row first
			if (sprite.pixels[i] == 0)
				continue;
			const int column = i % sprite.width;
			const int offset = column - sprite.width / 2;
			const int groundX = sprite.base.x + offset / 2;
			const int groundY = sprite.base.y - offset / 2;
			const double scale = static_cast<double>(lightHeightInPixels) / std::max(lightHeightInPixels - z, 1);
			const int shadowX = shadows.lightPosition.x + static_cast<int>((groundX - shadows.lightPosition.x) * scale);
			const int shadowY = shadows.lightPosition.y + static_cast<int>((groundY - shadows.lightPosition.y) * scale);
			const int u = shadowX - tileOrigin.x * 32;
			const int v = shadowY - tileOrigin.y * 32;
			const int x = bufferOrigin.x + u - v;
			const int y = bufferOrigin.y + FloorDiv(u + v, 2);
			if (x < 0 || x >= pitch || y < 0 || y >= height)
				continue;
			mask[static_cast<size_t>(y) * pitch + x] = 1;
		}
	}
}

// Marks the pixels the light's shadow covers. The mask only depends on the light position, the
// view and the visibility mask, so it is kept between frames while nothing moves.
void BuildShadowMask(std::vector<uint8_t> &mask, uint16_t pitch, int height, const LightmapShadows &shadows,
    Point tileOrigin, Point bufferOrigin)
{
	static uint8_t zones[MAXDUNX][MAXDUNY];
	for (int x = 0; x < MAXDUNX; x++) {
		for (int y = 0; y < MAXDUNY; y++)
			zones[x][y] = ShadowZone({ x, y }, shadows.tileVisible);
	}

	mask.assign(static_cast<size_t>(pitch) * height, 0);
	// The edge of sight is blurred over a few pixels anyway, so its line tests are done every
	// second pixel of every second row and shared by the 2 x 2 pixels around the sample.
	static std::vector<uint8_t> sampled;
	static std::vector<uint8_t> sampledAbove;
	sampled.assign((pitch + 1) / 2, 0);
	sampledAbove.assign((pitch + 1) / 2, 0);
	for (int y = 0; y < height; y++) {
		uint8_t *maskRow = mask.data() + static_cast<size_t>(y) * pitch;
		const bool sampleRow = (y & 1) == 0;
		std::vector<uint8_t> &samples = sampleRow ? sampled : sampledAbove;
		const int rowOffset = 2 * (y - bufferOrigin.y);
		for (int x = 0; x < pitch;) {
			// A pixel is in the tile its (2 * row + column) and (2 * row - column) coordinates
			// name: both stay put over a run of pixels along the row.
			const int i = TileIndex(rowOffset + x - bufferOrigin.x);
			const int j = TileIndex(rowOffset - x + bufferOrigin.x);
			const auto [uLowest, uHighest] = TileIndexBounds(i);
			const auto [vLowest, vHighest] = TileIndexBounds(j);
			const int end = std::min<int>(pitch, std::min(uHighest - rowOffset + bufferOrigin.x, bufferOrigin.x + rowOffset - vLowest) + 1);
			const Point tile { tileOrigin.x + i, tileOrigin.y + j };
			const uint8_t zone = InDungeonBounds(tile) ? zones[tile.x][tile.y] : 2;
			if (zone == 2)
				std::memset(maskRow + x, 1, end - x);
			else if (zone == 1)
				MarkEdgeRun(maskRow, x, end, y, tile, shadows, tileOrigin, bufferOrigin, sampleRow, samples);
			x = end;
		}
		if (sampleRow)
			std::swap(sampled, sampledAbove);
	}
}

// Spreads the mask over its neighbouring pixels along each row, so a shadow edge is a gradient
// and not a cut: the result is each pixel's share of the shadow, 0 (none) to 255 (full). The rows
// above and below the buffer are kept as zeros, so the vertical blur needs no bounds check.
void BlurShadowRows(std::vector<uint8_t> &share, const std::vector<uint8_t> &mask, uint16_t pitch, int height, int blur)
{
	share.assign(static_cast<size_t>(pitch) * (height + (2 * blur) + 1), 0);
	for (int y = 0; y < height; y++) {
		const uint8_t *maskRow = mask.data() + static_cast<size_t>(y) * pitch;
		uint8_t *shareRow = share.data() + static_cast<size_t>(y + blur) * pitch;
		int window = 0;
		for (int x = 0; x <= blur && x < pitch; x++)
			window += maskRow[x];
		for (int x = 0; x < pitch; x++) {
			shareRow[x] = static_cast<uint8_t>(window * 255 / (2 * blur + 1));
			if (x + 1 + blur < pitch)
				window += maskRow[x + 1 + blur];
			if (x - blur >= 0)
				window -= maskRow[x - blur];
		}
	}
}

// The share of the shadow a pixel takes: what the blurred mask gives it, or the ramp that deepens
// the shadow past the light's reach.
int RampShadowShare(int pixelShare, int distance, int reach, int rampSpan, unsigned rampScale)
{
	const unsigned over = std::min(static_cast<unsigned>(std::max(0, distance - reach)), static_cast<unsigned>(rampSpan));
	return std::max(pixelShare, static_cast<int>((over * rampScale) >> 16));
}

// The level a shadowed pixel keeps: the light's falloff where the light reaches, darkness past it.
int ShadowKeptLevel(const LightmapShadows &shadows, int distanceSquared, int reach, int bounce)
{
	if (distanceSquared >= (reach * reach))
		return ShadowedLevel(LightsMax, bounce);
	return ShadowedLevel(LightFalloffs[shadows.lightRadius][static_cast<int>(std::sqrt(distanceSquared) / 4)], bounce);
}

// The level every pixel keeps in full shadow: the light's falloff where the light reaches,
// darkness past it. It only changes with the light's position, so it is built with the shadow mask
// and not per frame -- the square root per pixel was most of the cost of applying the shadow.
void BuildShadowLevels(std::vector<uint8_t> &levels, uint16_t pitch, int height, const LightmapShadows &shadows,
    Point tileOrigin, Point bufferOrigin, int bounce)
{
	const int reach = (shadows.lightRadius + 1) * 32; // 1/32 tiles
	levels.resize(static_cast<size_t>(pitch) * height);
	for (int y = 0; y < height; y++) {
		uint8_t *row = levels.data() + static_cast<size_t>(y) * pitch;
		for (int x = 0; x < pitch; x++) {
			const Point position = LightmapPixelPosition(tileOrigin, bufferOrigin, { x, y });
			const int deltaX = position.x - shadows.lightPosition.x;
			const int deltaY = position.y - shadows.lightPosition.y;
			row[x] = static_cast<uint8_t>(ShadowKeptLevel(shadows, (deltaX * deltaX) + (deltaY * deltaY), reach, bounce));
		}
	}
}
/**
 * @brief Spreads every set pixel of the mask over a square of this radius.
 *
 * A sprite outline is thin, and projected thin lines read as separate rays, so the shadow is drawn
 * a little wider.
 */
void DilateShadowMask(std::vector<uint8_t> &mask, uint16_t pitch, int height, int radius)
{
	const std::vector<uint8_t> source = mask;
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < pitch; x++) {
			if (source[static_cast<size_t>(y) * pitch + x] == 0)
				continue;
			for (int row = std::max(0, y - radius); row <= std::min(height - 1, y + radius); row++) {
				for (int column = std::max(0, x - radius); column <= std::min(pitch - 1, x + radius); column++)
					mask[static_cast<size_t>(row) * pitch + column] = 1;
			}
		}
	}
}

// Blurs the rows downwards and shades the lightmap in the same pass: the share of the shadow is
// the window of rows around a pixel, kept as a running sum per column and applied as the rows go
// by. A shadowed pixel keeps part of the brightness the player's light gives it there.
void ApplyShadowShare(uint8_t *lightmap, uint16_t pitch, int height, const std::vector<uint8_t> &rows,
    const std::vector<uint8_t> *levels, const LightmapShadows &shadows, Point tileOrigin, Point bufferOrigin,
    int bounce, int blur, bool ramp)
{
	static std::vector<int> columns;
	static std::vector<uint8_t> pixelShares;
	columns.assign(pitch, 0);
	pixelShares.resize(pitch);
	for (int row = 0; row <= blur; row++) {
		const uint8_t *rowPixels = rows.data() + static_cast<size_t>(row + blur) * pitch;
		for (int x = 0; x < pitch; x++)
			columns[x] += rowPixels[x];
	}
	// The falloff is already flat dark (and so is a shadow) from (radius + 1) * 8 eighths of a tile
	// on: past the reach the distance decides nothing, so it is not measured.
	const int reach = (shadows.lightRadius + 1) * 32; // 1/32 tiles
	// Past the reach the shadow deepens with distance until it covers everything the line of sight is
	// tested over, so the light fades into the shadow instead of ending at that area's edge. The box
	// ends NumLightRadiuses tiles from the light's tile, up to a tile closer from its position.
	const int rampSpan = std::max(1, (static_cast<int>(NumLightRadiuses - 1) * 32) - reach);
	const unsigned rampScale = (255U << 16) / static_cast<unsigned>(rampSpan);
	const int shadowFloor = ShadowedLevel(LightsMax, bounce);
	for (int y = 0; y < height; y++) {
		uint8_t *row = lightmap + static_cast<size_t>(y) * pitch;
		const uint8_t *levelRow = levels != nullptr ? levels->data() + static_cast<size_t>(y) * pitch : nullptr;
		const uint8_t *added = rows.data() + static_cast<size_t>(y + (2 * blur) + 1) * pitch;
		const uint8_t *removed = rows.data() + static_cast<size_t>(y) * pitch;

		// The share of every pixel in the row, and the column sums for the row below.
		for (int x = 0; x < pitch; x++) {
			pixelShares[x] = static_cast<uint8_t>(columns[x] / (2 * blur + 1));
			columns[x] += added[x];
			columns[x] -= removed[x];
		}

		for (int x = 0; x < pitch;) {
			if (pixelShares[x] == 255 && levelRow != nullptr) {
				// In full shadow the pixel is the light's falloff there, with no blending to do.
				int end = x + 1;
				while (end < pitch && pixelShares[end] == 255)
					end++;
				std::memcpy(row + x, levelRow + x, end - x);
				x = end;
				continue;
			}
			// The ramp only darkens, so a pixel already at the shadow's darkness cannot change.
			if (pixelShares[x] == 0 && row[x] >= shadowFloor) {
				x++;
				continue;
			}
			const Point position = LightmapPixelPosition(tileOrigin, bufferOrigin, { x, y });
			const int deltaX = position.x - shadows.lightPosition.x;
			const int deltaY = position.y - shadows.lightPosition.y;
			int share = pixelShares[x];
			if (ramp && share < 255)
				share = RampShadowShare(share, std::max(std::abs(deltaX), std::abs(deltaY)), reach, rampSpan, rampScale);
			if (share == 0) {
				x++;
				continue;
			}
			// Sprite shadows cover too few pixels to be worth a level table: the level is worked
			// out where the mask reaches.
			const int kept = levelRow != nullptr ? levelRow[x] : ShadowKeptLevel(shadows, (deltaX * deltaX) + (deltaY * deltaY), reach, bounce);
			row[x] = static_cast<uint8_t>(row[x] + (((kept - static_cast<int>(row[x])) * share) / 255));
			x++;
		}
	}
}

// Marks the lightmap pixels that the light's shadow covers. The shadow only depends on the light
// position, the view and the visibility mask, so it is kept between frames while nothing moves.
void ApplyShadows(uint8_t *lightmap, uint16_t pitch, int height, const LightmapShadows &shadows,
    Point tileOrigin, Point bufferOrigin)
{
	static std::vector<uint8_t> shadowMask;
	static std::vector<uint8_t> shadowShare;
	static std::vector<uint8_t> shadowLevels;
	static std::vector<uint8_t> spriteMask;
	static std::vector<uint8_t> spriteShare;
	static Point cachedLight;
	static Point cachedTileOrigin;
	static Point cachedBufferOrigin;
	static uint16_t cachedPitch;
	static int cachedHeight;
	static bool cachedVisible[MAXDUNX][MAXDUNY];

	const bool reuse = !shadowMask.empty() && shadows.sprites.empty() && cachedLight == shadows.lightPosition
	    && cachedTileOrigin == tileOrigin && cachedBufferOrigin == bufferOrigin && cachedPitch == pitch
	    && cachedHeight == height && std::memcmp(cachedVisible, shadows.tileVisible, sizeof(cachedVisible)) == 0;
	if (!reuse) {
		BuildShadowMask(shadowMask, pitch, height, shadows, tileOrigin, bufferOrigin);
		BlurShadowRows(shadowShare, shadowMask, pitch, height, 4);
		BuildShadowLevels(shadowLevels, pitch, height, shadows, tileOrigin, bufferOrigin, WallBounce);
		cachedLight = shadows.lightPosition;
		cachedTileOrigin = tileOrigin;
		cachedBufferOrigin = bufferOrigin;
		cachedPitch = pitch;
		cachedHeight = height;
		std::memcpy(cachedVisible, shadows.tileVisible, sizeof(cachedVisible));
	}

	ApplyShadowShare(lightmap, pitch, height, shadowShare, &shadowLevels, shadows, tileOrigin, bufferOrigin, WallBounce, 4, true);
	if (!shadows.sprites.empty()) {
		// A sprite shadow is the sprite's own outline: blurring it would wash out thin shapes, so it
		// is widened instead, keeping the full darkness.
		const int spriteWiden = shadows.spriteWiden;
		const int spriteBlur = shadows.spriteBlur;
		spriteMask.assign(static_cast<size_t>(pitch) * height, 0);
		AddSpriteShadows(spriteMask.data(), pitch, height, shadows, tileOrigin, bufferOrigin);
		DilateShadowMask(spriteMask, pitch, height, std::max(0, spriteWiden));
		// A sprite shadow lies on the floor. On a wall tile it would be bled up the whole wall
		// face, so it stops at the wall instead.
		for (int y = 0; y < height; y++) {
			const int rowOffset = 2 * (y - bufferOrigin.y);
			for (int x = 0; x < pitch; x++) {
				if (spriteMask[static_cast<size_t>(y) * pitch + x] == 0)
					continue;
				const int i = TileIndex(rowOffset + x - bufferOrigin.x);
				const int j = TileIndex(rowOffset - x + bufferOrigin.x);
				if (TileBlocksLight({ tileOrigin.x + i, tileOrigin.y + j }))
					spriteMask[static_cast<size_t>(y) * pitch + x] = 0;
			}
		}
		BlurShadowRows(spriteShare, spriteMask, pitch, height, std::max(0, spriteBlur));
		ApplyShadowShare(lightmap, pitch, height, spriteShare, nullptr, shadows, tileOrigin, bufferOrigin, shadows.spriteBounce, std::max(0, spriteBlur), false);
	}
}
void BuildLightmap(Point tilePosition, Point targetBufferPosition, uint16_t viewportWidth, uint16_t viewportHeight,
    int rows, int columns, const uint8_t tileLights[MAXDUNX][MAXDUNY], uint_fast8_t microTileLen,
    const LightmapShadows *shadows)
{
	// Since light may need to bleed up to the top of wall tiles,
	// expand the buffer space to include the full base diamond of the tallest tile graphics
	const uint16_t bufferHeight = viewportHeight + (TILE_HEIGHT * (microTileLen / 2 + 1));
	rows += microTileLen + 2;

	const size_t totalPixels = static_cast<size_t>(viewportWidth) * bufferHeight;
	LightmapBuffer.resize(totalPixels);

	// Since rendering occurs in cells between quads,
	// expand the rendering space to include tiles outside the viewport
	tilePosition += Displacement(Direction::NorthWest) * 2;
	targetBufferPosition -= Displacement { TILE_WIDTH, TILE_HEIGHT };
	rows += 3;
	columns++;

	// First cell position, used to map lightmap pixels back to tiles.
	const Point tileOrigin = tilePosition;
	const Point bufferOrigin = targetBufferPosition + Displacement { TILE_WIDTH / 2, -TILE_HEIGHT / 2 };

	uint8_t *lightmap = LightmapBuffer.data();
	memset(lightmap, LightsMax, totalPixels);
	for (int i = 0; i < rows; i++) {
		// Seed q3 for the first cell; subsequent cells reuse the previous q1 as q3.
		// (Moving East by {+1,-1} shifts the quad: only the old NE corner (q1) is shared as the new SW corner (q3).)
		uint8_t q3 = GetLightLevel(tileLights, tilePosition + Displacement { 0, 1 });
		for (int j = 0; j < columns; j++, tilePosition += Direction::East, targetBufferPosition.x += TILE_WIDTH) {
			const Point center0 = targetBufferPosition + Displacement { TILE_WIDTH / 2, -TILE_HEIGHT / 2 };

			const uint8_t q0 = GetLightLevel(tileLights, tilePosition);
			const uint8_t q1 = GetLightLevel(tileLights, tilePosition + Displacement { 1, 0 });
			const uint8_t q2 = GetLightLevel(tileLights, tilePosition + Displacement { 1, 1 });
			uint8_t quad[] = { q0, q1, q2, q3 };

			const uint8_t maxLight = std::max({ quad[0], quad[1], quad[2], quad[3] });
			const uint8_t minLight = std::min({ quad[0], quad[1], quad[2], quad[3] });

			// The buffer is pre-filled with LightsMax, so skip cells that are entirely at max darkness.
			// Also cap startLevel to LightsMax-1 to avoid writing a value equal to the initial fill.
			if (minLight < static_cast<uint8_t>(LightsMax)) {
				const uint8_t startLevel = std::min(maxLight, static_cast<uint8_t>(LightsMax - 1));
				for (uint8_t lightLevel = startLevel;; --lightLevel) {
					RenderCell(quad, center0, lightLevel, lightmap, viewportWidth, bufferHeight);
					if (lightLevel == minLight) break;
				}
			}

			q3 = q1;
		}

		// Return to start of row
		tilePosition += Displacement(Direction::West) * columns;
		targetBufferPosition.x -= columns * TILE_WIDTH;

		// Jump to next row
		targetBufferPosition.y += TILE_HEIGHT / 2;
		if ((i & 1) != 0) {
			tilePosition.x++;
			columns--;
			targetBufferPosition.x += TILE_WIDTH / 2;
		} else {
			tilePosition.y++;
			columns++;
			targetBufferPosition.x -= TILE_WIDTH / 2;
		}
	}

	if (shadows != nullptr)
		ApplyShadows(lightmap, viewportWidth, bufferHeight, *shadows, tileOrigin, bufferOrigin);
}

} // namespace

/**
 * @brief Whether a wall blocks the straight line between two positions.
 *
 * The tile the line ends in does not block: a wall there is the surface the light hits.
 */
bool IsLightShadowed(Point from, Point to)
{
	const int deltaX = to.x - from.x;
	const int deltaY = to.y - from.y;
	const int steps = std::max(std::abs(deltaX), std::abs(deltaY));
	if (steps == 0)
		return false;

	const int samples = (steps + 3) / 4; // One sample per 1/8 tile.
	const Point target { FloorDiv(to.x + 16, 32), FloorDiv(to.y + 16, 32) };
	// Stepping is done in 24.8 fixed point so the loop needs no division.
	const int stepX = (deltaX << 8) / samples;
	const int stepY = (deltaY << 8) / samples;
	int x = from.x << 8;
	int y = from.y << 8;
	Point previous { FloorDiv(from.x + 16, 32), FloorDiv(from.y + 16, 32) };
	// The tile a sample falls in only changes when the sample crosses a tile edge, and most samples
	// do not: they are compared against the edges of the tile they are in instead of being sorted
	// into a tile again.
	int lowX = (previous.x * 32) - 16;
	int lowY = (previous.y * 32) - 16;
	for (int i = 1; i < samples; i++) {
		x += stepX;
		y += stepY;
		const int sampleX = x >> 8;
		const int sampleY = y >> 8;
		if (sampleX >= lowX && sampleX < lowX + 32 && sampleY >= lowY && sampleY < lowY + 32)
			continue;
		const Point tile { FloorDiv(sampleX + 16, 32), FloorDiv(sampleY + 16, 32) };
		// Light cannot pass between two diagonally touching walls.
		if (tile.x != previous.x && tile.y != previous.y
		    && TileBlocksLight({ tile.x, previous.y }) && TileBlocksLight({ previous.x, tile.y }))
			return true;
		if (tile == target)
			return false;
		if (TileBlocksLight(tile))
			return true;
		previous = tile;
		lowX = (tile.x * 32) - 16;
		lowY = (tile.y * 32) - 16;
	}
	return false;
}

Lightmap::Lightmap(const uint8_t *outBuffer, uint16_t outPitch,
    std::span<const uint8_t> lightmapBuffer, uint16_t lightmapPitch,
    std::span<const std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables,
    const uint8_t *fullyLitLightTable, const uint8_t *fullyDarkLightTable)
    : outBuffer(outBuffer)
    , outPitch(outPitch)
    , lightmapBuffer(lightmapBuffer)
    , lightmapPitch(lightmapPitch)
    , lightTables(lightTables)
    , fullyLitLightTable_(fullyLitLightTable)
    , fullyDarkLightTable_(fullyDarkLightTable)
{
}

Lightmap Lightmap::build(bool perPixelLighting, Point tilePosition, Point targetBufferPosition,
    int viewportWidth, int viewportHeight, int rows, int columns,
    const uint8_t *outBuffer, uint16_t outPitch,
    std::span<const std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables,
    const uint8_t *fullyLitLightTable, const uint8_t *fullyDarkLightTable,
    const uint8_t tileLights[MAXDUNX][MAXDUNY],
    uint_fast8_t microTileLen,
    const LightmapShadows *shadows)
{
	if (perPixelLighting) {
		BuildLightmap(tilePosition, targetBufferPosition, viewportWidth, viewportHeight, rows, columns, tileLights, microTileLen, shadows);
	}
	return Lightmap(outBuffer, outPitch, LightmapBuffer, viewportWidth, lightTables, fullyLitLightTable, fullyDarkLightTable);
}

Lightmap Lightmap::bleedUp(bool perPixelLighting, const Lightmap &source, Point targetBufferPosition, std::span<uint8_t> lightmapBuffer)
{
	assert(lightmapBuffer.size() >= TILE_WIDTH * TILE_HEIGHT);

	if (!perPixelLighting) return source;

	const int sourceHeight = static_cast<int>(source.lightmapBuffer.size() / source.lightmapPitch);
	const int clipLeft = std::max(0, -targetBufferPosition.x);
	const int clipTop = std::max(0, -(targetBufferPosition.y - TILE_HEIGHT + 1));
	const int clipRight = std::max(0, targetBufferPosition.x + TILE_WIDTH - source.lightmapPitch);
	const int clipBottom = std::max(0, targetBufferPosition.y - sourceHeight + 1);

	// Nothing we can do if the tile is completely outside the bounds of the lightmap
	if (clipLeft + clipRight >= TILE_WIDTH)
		return source;
	if (clipTop + clipBottom >= TILE_HEIGHT)
		return source;

	const uint16_t lightmapPitch = std::max(0, TILE_WIDTH - clipLeft - clipRight);
	const uint16_t lightmapHeight = TILE_HEIGHT - clipTop - clipBottom;

	// Find the left edge of the last row in the tile
	const int outOffset = std::max(0, ((targetBufferPosition.y - clipBottom) * source.outPitch) + targetBufferPosition.x + clipLeft);
	const uint8_t *outLoc = source.outBuffer + outOffset;
	const uint8_t *outBuffer = outLoc - ((lightmapHeight - 1) * source.outPitch);

	// Start copying bytes from the bottom row of the tile
	const uint8_t *src = source.getLightingAt(outLoc);
	uint8_t *dst = lightmapBuffer.data() + ((lightmapHeight - 1) * lightmapPitch);

	int rowCount = clipBottom;
	while (src >= source.lightmapBuffer.data() && dst >= lightmapBuffer.data()) {
		const int bleed = std::max(0, (rowCount - TILE_HEIGHT / 2) * 2);
		const int lightOffset = std::max(bleed, clipLeft) - clipLeft;
		const int lightLength = std::max(0, TILE_WIDTH - clipLeft - std::max(bleed, clipRight) - lightOffset);

		// Bleed pixels up by copying data from the row below this one
		if (rowCount > clipBottom && lightLength < lightmapPitch)
			memcpy(dst, dst + lightmapPitch, lightmapPitch);

		// Copy data from the source lightmap between the top edge of the base diamond
		assert(dst + lightOffset + lightLength <= lightmapBuffer.data() + TILE_WIDTH * TILE_HEIGHT);
		assert(src + lightOffset + lightLength <= source.lightmapBuffer.data() + source.lightmapBuffer.size());
		memcpy(dst + lightOffset, src + lightOffset, lightLength);

		src -= source.lightmapPitch;
		dst -= lightmapPitch;
		rowCount++;
	}

	return Lightmap(outBuffer, source.outPitch,
	    lightmapBuffer, lightmapPitch,
	    source.lightTables, source.fullyLitLightTable_, source.fullyDarkLightTable_);
}

} // namespace devilution
