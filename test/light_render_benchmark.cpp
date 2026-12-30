#include <array>
#include <cstddef>
#include <cstdio>

#include <benchmark/benchmark.h>

#include "engine/lighting_defs.hpp"
#include "engine/render/light_render.hpp"
#include "engine/surface.hpp"
#include "levels/gendung_defs.hpp"
#include "utils/log.hpp"
#include "utils/paths.h"
#include "utils/sdl_wrap.h"

namespace devilution {
namespace {

void BM_BuildLightmap(benchmark::State &state)
{
	const std::string benchmarkDataPath = paths::BasePath() + "test/fixtures/light_render_benchmark/dLight.dmp";
	FILE *lightFile = std::fopen(benchmarkDataPath.c_str(), "rb");
	uint8_t dLight[MAXDUNX][MAXDUNY];
	std::array<std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables;
	if (lightFile != nullptr) {
		if (std::fread(&dLight[0][0], sizeof(uint8_t) * MAXDUNX * MAXDUNY, 1, lightFile) != 1) {
			std::perror("Failed to read dLight.dmp");
			exit(1);
		}
		std::fclose(lightFile);
	}

	const SDLSurfaceUniquePtr sdl_surface = SDLWrap::CreateRGBSurfaceWithFormat(
	    /*flags=*/0, /*width=*/640, /*height=*/480, /*depth=*/8, SDL_PIXELFORMAT_INDEX8);
	if (sdl_surface == nullptr) {
		std::fprintf(stderr, "Failed to create SDL Surface: %s\n", SDL_GetError());
		exit(1);
	}
	const Surface out = Surface(sdl_surface.get());

	const Point tilePosition { 48, 44 };
	const Point targetBufferPosition { 0, -17 };
	const int viewportWidth = 640;
	const int viewportHeight = 352;
	const int rows = 25;
	const int columns = 10;
	const uint8_t *outBuffer = out.at(0, 0);
	const uint16_t outPitch = out.pitch();

	for (auto _ : state) {
		const Lightmap lightmap = Lightmap::build(/*perPixelLighting=*/true,
		    tilePosition, targetBufferPosition,
		    viewportWidth, viewportHeight, rows, columns,
		    outBuffer, outPitch, lightTables, lightTables[0].data(), lightTables.back().data(),
		    dLight, /*microTileLen=*/10);

		uint8_t lightLevel = *lightmap.getLightingAt(outBuffer + outPitch * 120 + 120);
		benchmark::DoNotOptimize(lightLevel);
	}
	state.SetBytesProcessed(state.iterations() * viewportWidth * viewportHeight);
	state.SetItemsProcessed(state.iterations() * rows * columns);
}

// The per-pixel shadow pass with a light that stays put (the mask is reused) or moves every
// iteration (the mask is rebuilt), as it is when the hero stands still and when he walks.
void BM_BuildLightmapShadows(benchmark::State &state)
{
	const std::string benchmarkDataPath = paths::BasePath() + "test/fixtures/light_render_benchmark/dLight.dmp";
	FILE *lightFile = std::fopen(benchmarkDataPath.c_str(), "rb");
	uint8_t dLight[MAXDUNX][MAXDUNY];
	std::array<std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables;
	if (lightFile != nullptr) {
		if (std::fread(&dLight[0][0], sizeof(uint8_t) * MAXDUNX * MAXDUNY, 1, lightFile) != 1) {
			std::perror("Failed to read dLight.dmp");
			exit(1);
		}
		std::fclose(lightFile);
	}

	const SDLSurfaceUniquePtr sdl_surface = SDLWrap::CreateRGBSurfaceWithFormat(
	    /*flags=*/0, /*width=*/640, /*height=*/480, /*depth=*/8, SDL_PIXELFORMAT_INDEX8);
	if (sdl_surface == nullptr) {
		std::fprintf(stderr, "Failed to create SDL Surface: %s\n", SDL_GetError());
		exit(1);
	}
	const Surface out = Surface(sdl_surface.get());

	const Point tilePosition { 48, 44 };
	const Point targetBufferPosition { 0, -17 };
	const int viewportWidth = 640;
	const int viewportHeight = 352;
	const int rows = 25;
	const int columns = 10;
	const uint8_t *outBuffer = out.at(0, 0);
	const uint16_t outPitch = out.pitch();

	static bool tileVisible[MAXDUNX][MAXDUNY];
	for (int x = 0; x < MAXDUNX; x++) {
		for (int y = 0; y < MAXDUNY; y++)
			tileVisible[x][y] = std::abs(x - tilePosition.x) <= 8 && std::abs(y - tilePosition.y) <= 8;
	}
	LightmapShadows shadows;
	shadows.lightPosition = { tilePosition.x * 32 + 16, tilePosition.y * 32 + 16 };
	shadows.lightRadius = 7;
	shadows.tileVisible = tileVisible;

	const int step = state.range(0);
	for (auto _ : state) {
		shadows.lightPosition.x += step;
		const Lightmap lightmap = Lightmap::build(/*perPixelLighting=*/true,
		    tilePosition, targetBufferPosition,
		    viewportWidth, viewportHeight, rows, columns,
		    outBuffer, outPitch, lightTables, lightTables[0].data(), lightTables.back().data(),
		    dLight, /*microTileLen=*/10, &shadows);

		uint8_t lightLevel = *lightmap.getLightingAt(outBuffer + outPitch * 120 + 120);
		benchmark::DoNotOptimize(lightLevel);
	}
	if (step > 0)
		shadows.lightPosition.x = tilePosition.x * 32 + 16;
	state.SetBytesProcessed(state.iterations() * viewportWidth * viewportHeight);
	state.SetItemsProcessed(state.iterations() * rows * columns);
}

// Arg(0): the light stays put, so the shadow mask is reused. Arg(1): it moves every iteration,
// so the mask is rebuilt, as it is while the hero walks.
BENCHMARK(BM_BuildLightmapShadows)->Arg(0)->Arg(1);
BENCHMARK(BM_BuildLightmap);

} // namespace
} // namespace devilution
