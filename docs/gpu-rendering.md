# GPU Rendering

DevilutionX draws through a renderer interface with interchangeable backends. The software renderer composes every pixel on the CPU and then copies the finished frame to the display. A GPU backend instead sends textured quads and lets the GPU composite, scale and present them. This helps most on hardware with a slow CPU or a slow path from CPU to display.

| Backend | API | Availability |
|---------|-----|--------------|
| Software | SDL surface | Always built |
| OpenGL 1.x | OpenGL 1.x via SDL | Opt-in at build time |

The software renderer is the fallback for platforms without a GPU and the **reference for correct output**. The OpenGL 1.x backend is the reference for how a GPU backend should be structured.

## Building and Selecting a Backend

Pass `-DDEVILUTIONX_GL1_RENDERER=ON` to CMake to include the OpenGL backend:

```sh
cmake -S. -Bbuild -DCMAKE_BUILD_TYPE=Release -DDEVILUTIONX_GL1_RENDERER=ON
cmake --build build -j $(nproc)
```

See [building.md](building.md) for platform-specific dependencies and [benchmarking.md](benchmarking.md) for measuring performance.

The backend is chosen in the graphics settings, or in `diablo.ini`:

```ini
[Graphics]
# 0 = Auto, 1 = Software, 2 = OpenGL
Renderer=0
# 0 = Vertex, 1 = Tile, 2 = Tile Smooth
Lighting=1
```

`Auto` uses OpenGL if it was compiled in and initializes successfully, and otherwise falls back to software.

## Architecture

All on-screen rendering goes through the abstract `Renderer` interface in `Source/engine/render/renderer.h`. Game code calls, for example, `GetRenderer().DrawClx(position, clx)`, with no surface parameter and no knowledge of the backend's buffers.

### Design Principles

- **Tell, don't ask.** Functions are told what to do by how they are called. They don't inspect runtime state to work out their context.
- **Composing is separate from presenting.** Decoding sprite data into an off-screen buffer and drawing to the display are different operations, not two branches of one function.
- **Callers own the decision.** The caller knows whether it is drawing to the screen or composing off-screen, and calls the matching API.
- **The back buffer is private.** Code that needs an off-screen surface creates its own `OwnedSurface`.
- **Software blitters are low-level primitives.** Functions that write pixels to a `Surface` know nothing about renderers. They are used for off-screen composing and by the software renderer itself.

### Software Cursor

When the hardware cursor is not in use, `CreateSoftwareCursorSurface()` creates an 8-bit indexed surface, which is passed to `GetRenderer().SetCursor(surface, hotpoint)`. The renderer composites it during `EndFrame()`. `SetCursorVisible(bool)` controls visibility.

### OpenGL Frame Lifecycle

The first draw call of a frame calls `EnsureFrameBegun()`, which clears the framebuffer, computes a letterboxed viewport and sets up an orthographic projection in logical game coordinates. `EndFrame()` draws the software cursor, applies the fade overlay, and swaps buffers. The cursor and the overlay are skipped during video playback.

## Texture Strategy

Sprites and dungeon tiles are decoded to RGBA on first use, uploaded as textures and cached:

- **Sprites** are keyed by pixel data pointer and TRN pointer. The contents of a TRN must therefore not change while its address stays the same; use a separate table per variant.
- **Tiles** are keyed by frame data pointer, `TileType`, `MaskType` and light table pointer.

Palette changes are handled in two ways:

- **Palette cycling** (water, lava and similar) increments a generation counter. Cached textures that use animated palette entries are decoded and uploaded again on their next use.
- **Full palette changes** (such as level transitions) clear the cache.

Two details matter when writing a decoder:

- **Every palette index is opaque, including index 0.** Transparency in sprites and tiles comes only from the RLE transparent runs and tile masks.
- **Palette remapping of what is already on screen is approximated.** The software renderer can remap the indices in its back buffer, but a GPU framebuffer has no indices. The OpenGL backend uses multiply blending with tuned colors for effects such as item slot tints and the red pause screen.

## Fade System

The renderer maintains a black overlay with an opacity from 0 (transparent) to 256 (opaque). Game code says what should happen and the backend decides how: OpenGL draws a fullscreen black quad, while the software renderer dims the output palette without modifying `system_palette`.

| Method | Effect |
|--------|--------|
| `BlackOutScreen()` | Makes the overlay fully opaque immediately. |
| `StartFadeIn(fr)` | Fades the overlay out to reveal the scene. Does nothing if the overlay is not active. |
| `StartFadeOut(fr)` | Fades the overlay in to black, where it stays. |
| `IsFading()` | True while a fade is in progress. |
| `IsBlackedOut()` | True while the overlay is active, including during a fade. |
| `GetFadeLevel()` | Current overlay opacity. |

A full fade takes `(256 × 50) / (fr × 3)` ms, so a speed of 8 takes about 533 ms. A speed of 0 is instant.

The overlay is applied on every `EndFrame()` and stays active until a fade-in completes, so a frame can't flash through between a fade-out and the next fade-in. Starting a fade while another is running continues from the current opacity.

```cpp
// Blocking fade-out.
GetRenderer().StartFadeOut(8);
while (GetRenderer().IsFading()) {
	RedrawScene();
	GetRenderer().EndFrame();
}

// Fade in after loading. The normal game loop advances the fade.
GetRenderer().BlackOutScreen();
// ... load level ...
GetRenderer().StartFadeIn(8);
```

## Lighting

### Lighting Modes

| Mode | Backends | Tiles | Sprites |
|------|----------|-------|---------|
| `Vertex` | OpenGL | One brightness per tile | One brightness per sprite |
| `Tile` (default) | Software, OpenGL | Light table applied per pixel | Light table applied per pixel |
| `TileSmooth` | Software | Light level interpolated per pixel | Light level interpolated per pixel |

Each backend reports what it supports through `SupportsLightingMode()`, and the settings menu only lists those modes.

### Light Tables

The game has 16 light levels, from 0 (fully lit) to 15 (black). Rather than multiplying colors by a brightness, the original lighting remaps palette indices: `LightTables` holds one 256-entry table per level, and each table shifts colors toward the dark end of their ramp in the palette.

| Index range | Ramps | Entries per ramp | Peak luminance | Usage |
|-------------|-------|------------------|----------------|-------|
| 0 | – | – | 0% | Black |
| 1–15 | 1 | 15 | ~50% | Dungeon |
| 16–127 | 7 | 16 | ~50% | Dungeon |
| 128–159 | 4 | 8 | 100% | Global (sprites, UI, effects) |
| 160–239 | 5 | 16 | 100% | Global |
| 240–254 | 1 | 15 | 100% | Global (grey) |
| 255 | – | – | 100% | White |

Luminance figures were measured on the cathedral palette.

`MakeLightTable()` shifts each index by `level * rampSize / 16` positions, and anything shifted past the end of its ramp becomes black. Dark colors therefore disappear first and the scene loses contrast as it darkens. A plain brightness multiplier does not reproduce this.

### Tile Mode

The OpenGL backend applies the light table while decoding, before converting the palette index to RGBA. This matches the software renderer's per-pixel lighting. The cost is one cached texture for each light level a sprite or tile is seen at.

### Vertex Mode

Textures are uploaded fully lit and darkened with the vertex color, so one texture serves every light level. The brightness for each level comes from `SpriteLightBrightness` and `TileLightBrightness` in `gl1_renderer.cpp`. These were derived from the cathedral palette's light tables:

- **Sprites** use an average over the global ramps.
- **Tiles** use a least-squares best fit over the dungeon ramps (indices 1–127).

They are separate because the two parts of the palette have different ramp structures and brightness ranges.

A single brightness can't reproduce the loss of contrast or the hue shifts of the light tables, so `Vertex` looks more uniform than `Tile`. The light radius is the same.

## Glossary

- **CLX**: The game's sprite format, with RLE-compressed 8-bit indexed pixels and transparency.
- **TRN**: A 256-byte table mapping palette indices to other palette indices, used for monster color variants, infravision, stone curse and similar effects.
- **Light table**: A TRN that darkens colors. There is one per light level, stored in `LightTables`.
- **MaskType**: Which part of a dungeon tile is drawn transparently.
- **Palette generation**: A counter incremented by palette cycling, used to detect outdated textures.
