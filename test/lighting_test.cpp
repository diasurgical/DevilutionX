#include <cstdio>
#include <vector>

#include <gtest/gtest.h>

#include "engine/light_tables.hpp"
#include "engine/render/light_render.hpp"
#include "levels/dun_tile.hpp"
#include "levels/dun_tile_data.hpp"
#include "lighting.h"
#include "options.h"

namespace devilution {
namespace {

const Point Center { 25, 25 };
constexpr int Radius = 8;

// Open floor around Center with everything dark before the light is applied.
void ResetDungeon()
{
	GetOptions().Graphics.perPixelLighting.SetValue(true);
	GetOptions().Graphics.lineOfSightLighting.SetValue(true);
	leveltype = DTYPE_CATHEDRAL;
	MakeLightTable();
	SOLData[0] = TileProperties::None;
	SOLData[1] = TileProperties::Solid | TileProperties::BlockLight;
	for (int x = Center.x - 16; x <= Center.x + 16; ++x) {
		for (int y = Center.y - 16; y <= Center.y + 16; ++y) {
			dPiece[x][y] = 0;
			dLight[x][y] = LightsMax;
			dPreLight[x][y] = LightsMax;
		}
	}
}

void Wall(int x, int fromY, int toY)
{
	for (int y = fromY; y <= toY; ++y)
		dPiece[x][y] = 1;
}

uint8_t LightAt(int deltaX, int deltaY)
{
	return dLight[Center.x + deltaX][Center.y + deltaY];
}

TEST(LightingTest, LightDoesNotPassWalls)
{
	ResetDungeon();
	Wall(Center.x + 3, Center.y - 12, Center.y + 12);
	DoLighting(Center, Radius, {});

	EXPECT_LT(LightAt(2, 0), LightsMax) << "The tile in front of the wall is lit";
	EXPECT_EQ(LightAt(4, 0), LightsMax) << "The tile behind the wall stays dark";
}

TEST(LightingTest, LightPassesDoorway)
{
	ResetDungeon();
	Wall(Center.x + 3, Center.y - 12, Center.y - 1);
	Wall(Center.x + 3, Center.y + 1, Center.y + 12);
	DoLighting(Center, Radius, {});

	EXPECT_LT(LightAt(4, 0), LightsMax) << "Light reaches the tile behind the doorway";
	EXPECT_EQ(LightAt(4, 6), LightsMax) << "Light still does not reach behind the wall";
}

TEST(LightingTest, OpenAreaIsUnchanged)
{
	ResetDungeon();
	DoLighting(Center, Radius, {});

	for (int deltaX = -4; deltaX <= 4; ++deltaX) {
		for (int deltaY = -4; deltaY <= 4; ++deltaY) {
			EXPECT_LT(LightAt(deltaX, deltaY), LightsMax) << "Open floor at " << deltaX << ", " << deltaY << " is lit";
		}
	}
}

TEST(LightingTest, WallCornerIsLit)
{
	ResetDungeon();
	// Ring of walls around the floor at Center +- 4.
	for (int i = -5; i <= 5; ++i) {
		dPiece[Center.x - 5][Center.y + i] = 1;
		dPiece[Center.x + 5][Center.y + i] = 1;
		dPiece[Center.x + i][Center.y - 5] = 1;
		dPiece[Center.x + i][Center.y + 5] = 1;
	}
	DoLighting(Center, Radius, {});

	EXPECT_LT(LightAt(0, 0), LightsMax) << "The light's own tile is lit";
	EXPECT_LT(LightAt(-5, -5), LightsMax) << "The wall corner tile is lit";
}

TEST(LightingTest, OptionOffRestoresLightThroughWalls)
{
	ResetDungeon();
	Wall(Center.x + 3, Center.y - 12, Center.y + 12);
	GetOptions().Graphics.lineOfSightLighting.SetValue(false);
	DoLighting(Center, Radius, {});
	GetOptions().Graphics.lineOfSightLighting.SetValue(true);

	EXPECT_LT(LightAt(4, 0), LightsMax) << "With the option off the light passes the wall as it used to";
}

TEST(LightingTest, LineOfSightIsBlockedByWalls)
{
	ResetDungeon();
	Wall(Center.x + 3, Center.y - 12, Center.y + 12);

	const Point light { Center.x * 32, Center.y * 32 };
	EXPECT_FALSE(IsLightShadowed(light, { (Center.x + 2) * 32, Center.y * 32 }));
	EXPECT_TRUE(IsLightShadowed(light, { (Center.x + 5) * 32, Center.y * 32 }));
	EXPECT_FALSE(IsLightShadowed(light, { (Center.x + 3) * 32, Center.y * 32 }))
	    << "A wall is lit by the light it blocks";
}

TEST(LightingTest, LineOfSightPassesDoorway)
{
	ResetDungeon();
	Wall(Center.x + 3, Center.y - 12, Center.y - 1);
	Wall(Center.x + 3, Center.y + 1, Center.y + 12);

	const Point light { Center.x * 32, Center.y * 32 };
	EXPECT_FALSE(IsLightShadowed(light, { (Center.x + 5) * 32, Center.y * 32 }));
	EXPECT_TRUE(IsLightShadowed(light, { (Center.x + 5) * 32, (Center.y + 6) * 32 }));
}

TEST(LightingTest, LineOfSightStopsBetweenDiagonalWalls)
{
	ResetDungeon();
	dPiece[Center.x + 1][Center.y] = 1;
	dPiece[Center.x][Center.y + 1] = 1;

	const Point light { Center.x * 32, Center.y * 32 };
	EXPECT_TRUE(IsLightShadowed(light, { (Center.x + 1) * 32, (Center.y + 1) * 32 }));
}

TEST(LightingTest, LightSubTilePositionNormalisesNegativeOffsets)
{
	const Point position = LightSubTilePosition({ 10, 20 }, { -4, 2 });
	EXPECT_EQ(position.x, 9 * 32 + 16);
	EXPECT_EQ(position.y, 20 * 32 + 8);
}

// Pixels on the far side of a wall lose their light in the lightmap; pixels in front keep it.
TEST(LightingTest, LightmapIsShadowedPerPixel)
{
	ResetDungeon();
	Wall(Center.x + 3, Center.y - 12, Center.y + 12);
	for (int x = Center.x - 16; x <= Center.x + 16; ++x) {
		for (int y = Center.y - 16; y <= Center.y + 16; ++y) {
			dLight[x][y] = 0;
			dFlags[x][y] = x <= Center.x + 3 ? DungeonFlag::Lit : DungeonFlag::None;
		}
	}

	bool tileVisible[MAXDUNX][MAXDUNY] = {};
	for (int x = Center.x - 16; x <= Center.x + 16; ++x) {
		for (int y = Center.y - 16; y <= Center.y + 16; ++y) {
			tileVisible[x][y] = IsTileLit({ x, y });
		}
	}
	LightmapShadows shadows;
	shadows.lightPosition = { Center.x * 32, Center.y * 32 };
	shadows.lightRadius = 10;
	shadows.tileVisible = tileVisible;

	constexpr int Width = 256;
	constexpr int Height = 200;
	std::vector<uint8_t> outBuffer(Width * (Height + 64), 0);
	uint8_t tileLights[MAXDUNX][MAXDUNY] = {};
	const Point tileOrigin = Center;
	const Point bufferOrigin { 64, 80 };
	// build() shifts its inputs by two tiles and one buffer tile before building cells.
	std::array<std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables {};
	const Lightmap lightmap = Lightmap::build(/*perPixelLighting=*/true,
	    Point { tileOrigin.x + 2, tileOrigin.y }, Point { bufferOrigin.x + 32, bufferOrigin.y + 48 },
	    Width, Height, 24, 12, outBuffer.data(), Width, lightTables, nullptr, nullptr, tileLights, 4, &shadows);

	// One tile east is 32 pixels right and 16 down.
	const auto lightAt = [&](int deltaX) {
		const Point pixel { bufferOrigin.x + deltaX * 32, bufferOrigin.y + deltaX * 16 };
		return lightmap.getLightingAt(outBuffer.data() + pixel.y * Width + pixel.x)[0];
	};

	const uint8_t lit = lightAt(1);
	const uint8_t shadowed = lightAt(5);
	EXPECT_EQ(lit, 0) << "The tile in front of the wall is lit";
	EXPECT_GT(shadowed, lit) << "The tile behind the wall is shadowed";
	EXPECT_LT(shadowed, LightsMax) << "A shadow keeps some of the light: it is not black";

	// Across the edge of the shadow the level is a gradient, not a cut.
	int distinct = 0;
	uint8_t previous = 0;
	for (int x = bufferOrigin.x + 2 * 32; x <= bufferOrigin.x + 5 * 32; x++) {
		const int y = bufferOrigin.y + 3 * 16;
		const uint8_t level = lightmap.getLightingAt(outBuffer.data() + y * Width + x)[0];
		if (level != previous) {
			distinct++;
			previous = level;
		}
	}
	EXPECT_GT(distinct, 3) << "The shadow edge is soft";
}

// A wall is a surface the light hits, not something it stops in: the wall's own face must stay lit
// even though the tiles behind it are in shadow.
TEST(LightingTest, WallTileIsLitAcrossItsFace)
{
	const Point origin { 20, 20 };
	leveltype = DTYPE_CATHEDRAL;
	MakeLightTable();
	SOLData[0] = TileProperties::None;
	SOLData[1] = TileProperties::Solid | TileProperties::BlockLight;
	for (int x = origin.x - 2; x <= origin.x + 25; x++) {
		for (int y = origin.y - 2; y <= origin.y + 25; ++y) {
			const bool floor = x >= origin.x && x <= origin.x + 23 && y >= origin.y && y <= origin.y + 23;
			dPiece[x][y] = floor ? 0 : 1;
			dLight[x][y] = LightsMax;
			dPreLight[x][y] = LightsMax;
			dFlags[x][y] = DungeonFlag::None;
		}
	}
	for (int y = origin.y + 7; y <= origin.y + 12; ++y)
		dPiece[origin.x + 9][y] = 1;
	const Point player { origin.x + 6, origin.y + 10 };
	DoLighting(player, 10, {}, false);
	DoVision(player, 10, MAP_EXP_NONE, true);

	bool tileVisible[MAXDUNX][MAXDUNY] = {};
	LightmapShadows shadows;
	shadows.lightPosition = LightSubTilePosition(player, { 0, 0 });
	shadows.lightRadius = 10;
	shadows.tileVisible = tileVisible;
	for (int x = origin.x - 4; x <= origin.x + 27; x++)
		for (int y = origin.y - 4; y <= origin.y + 27; y++)
			tileVisible[x][y] = !IsLightShadowed(shadows.lightPosition, { x * 32, y * 32 });
	for (int x = origin.x - 4; x <= origin.x + 27; x++) {
		for (int y = origin.y - 4; y <= origin.y + 27; y++) {
			if (!TileHasAny({ x, y }, TileProperties::BlockLight))
				continue;
			for (int deltaX = -1; deltaX <= 1 && !tileVisible[x][y]; deltaX++) {
				for (int deltaY = -1; deltaY <= 1; deltaY++) {
					const Point neighbour { x + deltaX, y + deltaY };
					if (InDungeonBounds(neighbour) && !TileHasAny(neighbour, TileProperties::BlockLight) && tileVisible[neighbour.x][neighbour.y]) {
						tileVisible[x][y] = true;
						break;
					}
				}
			}
		}
	}

	constexpr int Width = 640;
	constexpr int Height = 400;
	std::vector<uint8_t> outBuffer(Width * (Height + 128), 0);
	uint8_t tileLights[MAXDUNX][MAXDUNY] = {};
	for (int x = 0; x < MAXDUNX; x++)
		for (int y = 0; y < MAXDUNY; y++)
			tileLights[x][y] = dLight[x][y];
	std::array<std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables {};
	const Point tileOrigin { player.x, player.y };
	const Point bufferOrigin { 320, 200 };
	const Lightmap lightmap = Lightmap::build(true,
	    Point { tileOrigin.x + 2, tileOrigin.y }, Point { bufferOrigin.x + 32, bufferOrigin.y + 48 },
	    Width, Height, 30, 30, outBuffer.data(), Width, lightTables, nullptr, nullptr, tileLights, 4, &shadows);

	// The wall tile next to the player: its own diamond has to be lit at the tile's level.
	const Point wall { origin.x + 9, origin.y + 10 };
	const Displacement delta = wall - tileOrigin;
	const Point box { bufferOrigin.x + delta.deltaX * 32 - delta.deltaY * 32 - 32,
		bufferOrigin.y + delta.deltaX * 16 + delta.deltaY * 16 - 16 };
	int dark = 0;
	for (int row = 0; row < TILE_HEIGHT; row++) {
		const int halfWidth = row <= TILE_HEIGHT / 2 ? row * 2 : (TILE_HEIGHT - row) * 2;
		for (int x = box.x + TILE_WIDTH / 2 - halfWidth + 1; x < box.x + TILE_WIDTH / 2 + halfWidth; x++) {
			if (lightmap.getLightingAt(outBuffer.data() + (box.y + row) * Width + x)[0] >= LightsMax)
				dark++;
		}
	}
	EXPECT_EQ(dark, 0) << "Shadowed pixels inside the wall's face";
}


// The light fades into the shadow instead of ending at an edge: past the light's reach the shading
// deepens with distance until it covers everything the line of sight is tested over.
TEST(LightingTest, LightFadesIntoShadowPastItsReach)
{
	const Point origin { 25, 25 };
	leveltype = DTYPE_CATHEDRAL;
	MakeLightTable();
	SOLData[0] = TileProperties::None;
	SOLData[1] = TileProperties::Solid | TileProperties::BlockLight;
	for (int x = origin.x - 2; x <= origin.x + 30; ++x) {
		for (int y = origin.y - 2; y <= origin.y + 30; ++y)
			dPiece[x][y] = 0;
	}

	bool tileVisible[MAXDUNX][MAXDUNY];
	for (int x = 0; x < MAXDUNX; ++x) {
		for (int y = 0; y < MAXDUNY; ++y)
			tileVisible[x][y] = true; // everything is in line of sight
	}
	LightmapShadows shadows;
	shadows.lightPosition = { origin.x * 32, origin.y * 32 };
	shadows.lightRadius = 10;
	shadows.tileVisible = tileVisible;

	constexpr int Width = 640;
	constexpr int Height = 400;
	std::vector<uint8_t> outBuffer(Width * (Height + 64), 0);
	uint8_t tileLights[MAXDUNX][MAXDUNY] = {}; // fully lit floor
	const Point bufferOrigin { 64, 80 };
	std::array<std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables {};
	const Lightmap lightmap = Lightmap::build(/*perPixelLighting=*/true,
	    Point { origin.x + 2, origin.y }, Point { bufferOrigin.x + 32, bufferOrigin.y + 48 },
	    Width, Height, 48, 48, outBuffer.data(), Width, lightTables, nullptr, nullptr, tileLights, 4, &shadows);

	// One tile east is 32 pixels right and 16 down.
	const auto levelAt = [&](int tilesEast) {
		const Point pixel { bufferOrigin.x + tilesEast * 32, bufferOrigin.y + tilesEast * 16 };
		return lightmap.getLightingAt(outBuffer.data() + pixel.y * Width + pixel.x)[0];
	};

	EXPECT_EQ(levelAt(10), 0) << "Inside the light's reach nothing is shadowed";
	const uint8_t at13 = levelAt(13);
	const uint8_t at15 = levelAt(15);
	EXPECT_GT(at13, 0) << "The shadow reaches in past the light's reach";
	EXPECT_LT(at13, at15) << "The shading deepens with distance";
	EXPECT_EQ(at15, levelAt(16)) << "No step where the line of sighted area ends";
}

} // namespace
} // namespace devilution
