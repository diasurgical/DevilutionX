#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "engine/lighting_defs.hpp"
#include "engine/point.hpp"
#include "levels/gendung_defs.hpp"

namespace devilution {

/**
 * @brief A sprite whose outline is cast on the floor: its opaque pixels projected from the light.
 */
struct SpriteShadow {
	/** @brief Floor position under the sprite's bottom centre, in 1/32 tile units. */
	Point base;
	/** @brief Sprite width in pixels; the sprite is centred on the base. */
	int width;
	/** @brief Sprite height in pixels. */
	int height;
	/** @brief One byte per pixel, bottom row first: 1 = opaque. */
	const uint8_t *pixels;
};

/**
 * @brief Inputs for the per-pixel shadow test applied to the lightmap.
 */
struct LightmapShadows {
	/** @brief Light position, in 1/32 tile units. */
	Point lightPosition;
	/** @brief Light radius, the index into the falloff table. */
	uint8_t lightRadius;
	/** @brief Tiles reached by the tile-level visibility mask. */
	const bool (*tileVisible)[MAXDUNY];
	/** @brief Sprites whose outline is cast on the floor. */
	std::span<const SpriteShadow> sprites;
	/** @brief Height of the light above the floor, in quarter tiles. */
	int lightHeight = 16;
	/** @brief Pixels the sprite shadow edge is softened over. */
	int spriteBlur = 4;
	/** @brief Pixels the sprite shadow outline is widened by. */
	int spriteWiden = 2;
	/** @brief Percent of the light a sprite shadow keeps. */
	int spriteBounce = 15;
};

/**
 * @brief Whether a wall blocks the straight line between two positions.
 *
 * The tile the line ends in does not block: a wall there is the surface the light hits.
 *
 * @param from Position in 1/32 tile units.
 * @param to Position in 1/32 tile units.
 */
bool IsLightShadowed(Point from, Point to);

class Lightmap {
public:
	explicit Lightmap(const uint8_t *outBuffer, std::span<const uint8_t> lightmapBuffer, uint16_t pitch,
	    std::span<const std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables,
	    const uint8_t *fullyLitLightTable, const uint8_t *fullyDarkLightTable)
	    : Lightmap(outBuffer, pitch, lightmapBuffer, pitch, lightTables, fullyLitLightTable, fullyDarkLightTable)
	{
	}

	explicit Lightmap(const uint8_t *outBuffer, uint16_t outPitch,
	    std::span<const uint8_t> lightmapBuffer, uint16_t lightmapPitch,
	    std::span<const std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables,
	    const uint8_t *fullyLitLightTable, const uint8_t *fullyDarkLightTable);

	[[nodiscard]] uint8_t adjustColor(uint8_t color, uint8_t lightLevel) const
	{
		return lightTables[lightLevel][color];
	}

	const uint8_t *getLightingAt(const uint8_t *outLoc) const
	{
		const ptrdiff_t outDist = outLoc - outBuffer;
		const ptrdiff_t rowOffset = outDist % outPitch;

		if (outDist < 0) {
			// In order to support "bleed up" for wall tiles,
			// reuse the first row whenever outLoc is out of bounds
			const int modOffset = rowOffset < 0 ? outPitch : 0;
			return lightmapBuffer.data() + rowOffset + modOffset;
		}

		const ptrdiff_t row = outDist / outPitch;
		return lightmapBuffer.data() + row * lightmapPitch + rowOffset;
	}

	[[nodiscard]] bool isFullyLitLightTable(const uint8_t *lightTable) const { return lightTable == fullyLitLightTable_; }
	[[nodiscard]] bool isFullyDarkLightTable(const uint8_t *lightTable) const { return lightTable == fullyDarkLightTable_; }

	static Lightmap build(bool perPixelLighting, Point tilePosition, Point targetBufferPosition,
	    int viewportWidth, int viewportHeight, int rows, int columns,
	    const uint8_t *outBuffer, uint16_t outPitch,
	    std::span<const std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables,
	    const uint8_t *fullyLitLightTable, const uint8_t *fullyDarkLightTable,
	    const uint8_t tileLights[MAXDUNX][MAXDUNY],
	    uint_fast8_t microTileLen,
	    const LightmapShadows *shadows = nullptr);

	static Lightmap bleedUp(bool perPixelLighting, const Lightmap &source, Point targetBufferPosition, std::span<uint8_t> lightmapBuffer);

private:
	const uint8_t *outBuffer;
	const uint16_t outPitch;

	std::span<const uint8_t> lightmapBuffer;
	const uint16_t lightmapPitch;

	std::span<const std::array<uint8_t, LightTableSize>, NumLightingLevels> lightTables;
	const uint8_t *fullyLitLightTable_;
	const uint8_t *fullyDarkLightTable_;
};

} // namespace devilution
