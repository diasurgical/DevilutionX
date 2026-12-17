#include "engine/render/light_render.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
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

/**
 * @brief The light a shadowed spot keeps: walls bounce part of the light back.
 */
uint8_t ShadowedLevel(uint8_t level)
{
	constexpr int Bounce = 35; // Percent of the brightness a shadow keeps.
	return static_cast<uint8_t>(std::min<int>(LightsMax - 1, LightsMax - (LightsMax - level) * Bounce / 100));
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

	// Marks the lightmap pixels that the light's shadow covers. The shadow only depends on the light
	// position, the view and the visibility mask, so it is kept between frames while nothing moves.
	void ApplyShadows(uint8_t *lightmap, uint16_t pitch, int height, const LightmapShadows &shadows,
	    Point tileOrigin, Point bufferOrigin)
	{
		static std::vector<uint8_t> shadowMask;
		static Point cachedLight;
		static Point cachedTileOrigin;
		static Point cachedBufferOrigin;
		static uint16_t cachedPitch;
		static int cachedHeight;
		static uint8_t cachedRadius;
		static bool cachedVisible[MAXDUNX][MAXDUNY];

		const bool reuse = !shadowMask.empty() && cachedLight == shadows.lightPosition && cachedTileOrigin == tileOrigin
		    && cachedBufferOrigin == bufferOrigin && cachedPitch == pitch && cachedHeight == height
		    && cachedRadius == shadows.lightRadius
		    && std::memcmp(cachedVisible, shadows.tileVisible, sizeof(cachedVisible)) == 0;

		// The light fades out at its reach and beyond it no pixel can be shadowed, so every pass
		// stays inside the box the reach covers instead of walking the whole lightmap.
		const int reach = (shadows.lightRadius + 1) * 32; // In 1/32 tiles, where the falloff ends.
		const int lightX = shadows.lightPosition.x - tileOrigin.x * 32;
		const int lightY = shadows.lightPosition.y - tileOrigin.y * 32;
		const int reachX = (reach * 181 + 127) / 128; // The reach circle's half width in pixels, 1.42 tiles.
		const int reachY = (reach * 181 + 255) / 256; // And its half height, 0.71 tiles.
		const int left = std::max<int>(0, bufferOrigin.x + lightX - lightY - reachX);
		const int right = std::min<int>(pitch - 1, bufferOrigin.x + lightX - lightY + reachX);
		const int top = std::max<int>(0, bufferOrigin.y + (lightX + lightY) / 2 - reachY);
		const int bottom = std::min<int>(height - 1, bufferOrigin.y + (lightX + lightY) / 2 + reachY);
		if (left > right || top > bottom)
			return;
		const int reachSquared = reach * reach;

		if (!reuse) {
			shadowMask.assign(static_cast<size_t>(pitch) * height, 0);

			// Tiles away from the visibility boundary need no per-pixel test: those inside the lit
			// area are visible and those beyond it are dark. Only the boundary band is tested.
			static uint8_t shading[MAXDUNX][MAXDUNY];
			for (int x = 0; x < MAXDUNX; x++) {
				for (int y = 0; y < MAXDUNY; y++) {
					int visible = 0;
					for (int deltaX = -1; deltaX <= 1; deltaX++) {
						for (int deltaY = -1; deltaY <= 1; deltaY++) {
							const Point neighbour { x + deltaX, y + deltaY };
							if (InDungeonBounds(neighbour) && shadows.tileVisible[neighbour.x][neighbour.y])
								visible++;
						}
					}
					shading[x][y] = visible == 9 ? 0 : (visible == 0 ? 2 : 1);
				}
			}

			for (int y = top; y <= bottom; y++) {
				uint8_t *maskRow = shadowMask.data() + static_cast<size_t>(y) * pitch;
				const int rowOffset = (y - bufferOrigin.y) * 2;
				for (int x = left; x <= right; x++) {
					// The lightmap is drawn in isometric cells: recover the tile of the pixel.
					const int columnOffset = x - bufferOrigin.x;
					const Point position { tileOrigin.x * 32 + (rowOffset + columnOffset) / 2,
						tileOrigin.y * 32 + (rowOffset - columnOffset) / 2 };
					const int deltaX = position.x - shadows.lightPosition.x;
					const int deltaY = position.y - shadows.lightPosition.y;
					if (deltaX * deltaX + deltaY * deltaY > reachSquared)
						continue; // Past the light's reach the lightmap is left as the light left it.
					const Point tile { FloorDiv(position.x + 16, 32), FloorDiv(position.y + 16, 32) };
					if (!InDungeonBounds(tile)) {
						maskRow[x] = 1;
						continue;
					}
					const uint8_t shade = shading[tile.x][tile.y];
					// A wall is a surface, not a position: its face is lit or dark as a whole, the light
					// does not stop half way into it.
					const bool shadowed = shade == 1
					    && (TileBlocksLight(tile) ? !shadows.tileVisible[tile.x][tile.y] : IsLightShadowed(shadows.lightPosition, position));
					if (shade == 2 || shadowed)
						maskRow[x] = 1;
				}
			}

			cachedLight = shadows.lightPosition;
			cachedTileOrigin = tileOrigin;
			cachedBufferOrigin = bufferOrigin;
			cachedPitch = pitch;
			cachedHeight = height;
			cachedRadius = shadows.lightRadius;
			std::memcpy(cachedVisible, shadows.tileVisible, sizeof(cachedVisible));
		}

		// The shadow is a bulb's penumbra, not a laser cut: the mask is blurred into a share of the
		// light, and the shadow keeps part of the light its spot already had.
		constexpr int Blur = 4; // Pixels the shadow edge is spread over.
		static std::vector<uint8_t> shadowShare;
		shadowShare.resize(static_cast<size_t>(pitch) * height);
		static std::vector<int> line;
		line.resize(std::max<int>(pitch, height) + 2);
		const int blurLeft = std::max(0, left - Blur);
		const int blurRight = std::min<int>(pitch - 1, right + Blur);
		const int blurTop = std::max(0, top - Blur);
		const int blurBottom = std::min(height - 1, bottom + Blur);
		for (int y = blurTop; y <= blurBottom; y++) {
			const uint8_t *maskRow = shadowMask.data() + static_cast<size_t>(y) * pitch;
			line[blurLeft] = 0;
			for (int x = blurLeft; x <= blurRight; x++)
				line[x + 1] = line[x] + maskRow[x];
			for (int x = blurLeft; x <= blurRight; x++) {
				const int windowLeft = std::max(blurLeft, x - Blur);
				const int windowRight = std::min(blurRight, x + Blur);
				shadowShare[static_cast<size_t>(y) * pitch + x] = static_cast<uint8_t>((line[windowRight + 1] - line[windowLeft]) * 255 / (2 * Blur + 1));
			}
		}
		for (int x = blurLeft; x <= blurRight; x++) {
			line[blurTop] = 0;
			for (int y = blurTop; y <= blurBottom; y++)
				line[y + 1] = line[y] + shadowShare[static_cast<size_t>(y) * pitch + x];
			for (int y = top; y <= bottom; y++) {
				const int windowTop = std::max(blurTop, y - Blur);
				const int windowBottom = std::min(blurBottom, y + Blur);
				shadowShare[static_cast<size_t>(y) * pitch + x] = static_cast<uint8_t>((line[windowBottom + 1] - line[windowTop]) / (2 * Blur + 1));
			}
		}

		for (int y = top; y <= bottom; y++) {
			uint8_t *row = lightmap + y * pitch;
			const int rowOffset = (y - bufferOrigin.y) * 2;
			for (int x = left; x <= right; x++) {
				const int share = shadowShare[static_cast<size_t>(y) * pitch + x];
				if (share == 0)
					continue;
				const int columnOffset = x - bufferOrigin.x;
				const Point position { tileOrigin.x * 32 + (rowOffset + columnOffset) / 2,
					tileOrigin.y * 32 + (rowOffset - columnOffset) / 2 };
				const int deltaX = position.x - shadows.lightPosition.x;
				const int deltaY = position.y - shadows.lightPosition.y;
				// The cone table measures in 1/8 tiles, the positions here in 1/32 tiles.
				const int distance = static_cast<int>(std::sqrt(deltaX * deltaX + deltaY * deltaY) / 4);
				const uint8_t lit = distance < 128 ? LightFalloffs[shadows.lightRadius][distance] : static_cast<uint8_t>(LightsMax);
				const int kept = ShadowedLevel(lit);
				row[x] = static_cast<uint8_t>(row[x] + (kept - static_cast<int>(row[x])) * share / 255);
			}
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
	for (int i = 1; i < samples; i++) {
		x += stepX;
		y += stepY;
		const Point tile { FloorDiv((x >> 8) + 16, 32), FloorDiv((y >> 8) + 16, 32) };
		if (tile == previous)
			continue;
		// Light cannot pass between two diagonally touching walls.
		if (tile.x != previous.x && tile.y != previous.y
		    && TileBlocksLight({ tile.x, previous.y }) && TileBlocksLight({ previous.x, tile.y }))
			return true;
		if (tile == target)
			return false;
		if (TileBlocksLight(tile))
			return true;
		previous = tile;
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
		BuildLightmap(tilePosition, targetBufferPosition, viewportWidth, viewportHeight, rows, columns, tileLights, microTileLen,
		    shadows);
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
