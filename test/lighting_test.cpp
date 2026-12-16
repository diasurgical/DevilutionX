#include <gtest/gtest.h>

#include "engine/light_tables.hpp"
#include "levels/dun_tile.hpp"
#include "levels/dun_tile_data.hpp"
#include "lighting.h"

namespace devilution {
namespace {

const Point Center { 25, 25 };
constexpr int Radius = 8;

// Open floor around Center with everything dark before the light is applied.
void ResetDungeon()
{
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

} // namespace
} // namespace devilution
