#include <gtest/gtest.h>

#include "engine/light_tables.hpp"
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

} // namespace
} // namespace devilution
