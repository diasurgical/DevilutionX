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

	const Point light { Center.x * 32 + 16, Center.y * 32 + 16 };
	EXPECT_FALSE(IsLightShadowed(light, { (Center.x + 2) * 32 + 16, Center.y * 32 + 16 }));
	EXPECT_TRUE(IsLightShadowed(light, { (Center.x + 5) * 32 + 16, Center.y * 32 + 16 }));
	EXPECT_FALSE(IsLightShadowed(light, { (Center.x + 3) * 32 + 16, Center.y * 32 + 16 }))
	    << "A wall is lit by the light it blocks";
}

TEST(LightingTest, LineOfSightPassesDoorway)
{
	ResetDungeon();
	Wall(Center.x + 3, Center.y - 12, Center.y - 1);
	Wall(Center.x + 3, Center.y + 1, Center.y + 12);

	const Point light { Center.x * 32 + 16, Center.y * 32 + 16 };
	EXPECT_FALSE(IsLightShadowed(light, { (Center.x + 5) * 32 + 16, Center.y * 32 + 16 }));
	EXPECT_TRUE(IsLightShadowed(light, { (Center.x + 5) * 32 + 16, (Center.y + 6) * 32 + 16 }));
}

TEST(LightingTest, LineOfSightStopsBetweenDiagonalWalls)
{
	ResetDungeon();
	dPiece[Center.x + 1][Center.y] = 1;
	dPiece[Center.x][Center.y + 1] = 1;

	const Point light { Center.x * 32 + 16, Center.y * 32 + 16 };
	EXPECT_TRUE(IsLightShadowed(light, { (Center.x + 1) * 32 + 16, (Center.y + 1) * 32 + 16 }));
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
	shadows.lightPosition = { Center.x * 32 + 16, Center.y * 32 + 16 };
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

	EXPECT_EQ(lightAt(1), 0) << "The tile in front of the wall is lit";
	EXPECT_EQ(lightAt(5), LightsMax) << "The tile behind the wall is dark";
}

} // namespace
} // namespace devilution
