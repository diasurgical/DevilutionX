#include "utils/display.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#ifdef USE_SDL3
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_video.h>
#else
#include <SDL.h>
#ifdef USE_SDL1
#include "utils/sdl2_to_1_2_backports.h"
#else
#include "utils/sdl2_backports.h"
#endif
#endif

#ifdef __vita__
#include <psp2/power.h>
#endif

#ifdef __3DS__
#include "platform/ctr/display.hpp"
#endif

#ifdef NXDK
#include <hal/video.h>
#endif

#include "DiabloUI/diabloui.h"
#include "config.h"
#include "control/control.hpp"
#include "controls/controller.h"
#ifndef USE_SDL1
#include "controls/devices/game_controller.h"
#endif
#include "controls/devices/joystick.h"
#include "controls/devices/kbcontroller.h"
#include "controls/game_controls.h"
#include "controls/touch/gamepad.h"
#include "engine/backbuffer_state.hpp"
#include "engine/dx.h"
#include "headless_mode.hpp"
#include "options.h"
#include "utils/log.hpp"
#include "utils/sdl_compat.h"
#include "utils/sdl_geometry.h"
#include "utils/sdl_wrap.h"
#include "utils/str_cat.hpp"

#ifdef USE_SDL1
#ifndef SDL1_VIDEO_MODE_BPP
#define SDL1_VIDEO_MODE_BPP 0
#endif
#ifndef SDL1_VIDEO_MODE_FLAGS
#define SDL1_VIDEO_MODE_FLAGS SDL_SWSURFACE
#endif
#endif

namespace devilution {

extern SDLSurfaceUniquePtr RendererTextureSurface; /** defined in dx.cpp */
SDL_Window *ghMainWnd;

Size forceResolution;

uint16_t gnScreenWidth;
uint16_t gnScreenHeight;
uint16_t gnViewportHeight;

uint16_t GetScreenWidth()
{
	return gnScreenWidth;
}

uint16_t GetScreenHeight()
{
	return gnScreenHeight;
}

uint16_t GetViewportHeight()
{
	return gnViewportHeight;
}

Rectangle UIRectangle;
const Rectangle &GetUIRectangle()
{
	return UIRectangle;
}

namespace {

#if !defined(USE_SDL1) && !defined(PSP) && !defined(__PS2__)
void CalculatePreferredWindowSize(int &width, int &height)
{
	SDL_DisplayMode mode;
#ifdef USE_SDL3
	int numDisplays = 0;
	SDL_DisplayID *displays = SDL_GetDisplays(&numDisplays);
	if (numDisplays <= 0 || displays == nullptr) ErrSdl();
	const SDL_DisplayMode *modePtr = SDL_GetDesktopDisplayMode(displays[0]);
	SDL_free(displays);
	if (modePtr == nullptr) ErrSdl();
	mode = *modePtr;
#else
	if (SDL_GetDesktopDisplayMode(0, &mode) != 0) ErrSdl();
#endif

	if (mode.w < mode.h) {
		std::swap(mode.w, mode.h);
	}

	if (*GetOptions().Graphics.integerScaling) {
		// The factor would be 0 if the resolution exceeds the display, use the display's own resolution in that case.
		const int factor = std::max(std::min(mode.w / width, mode.h / height), 1);
		// The UI needs at least 640x480, even if the display is smaller than that.
		width = std::max(mode.w / factor, 640);
		height = std::max(mode.h / factor, 480);
		return;
	}

	const float wFactor = (float)mode.w / width;
	const float hFactor = (float)mode.h / height;

	if (wFactor > hFactor) {
		width = mode.w * height / mode.h;
	} else {
		height = mode.h * width / mode.w;
	}
}
#endif

#ifndef USE_SDL1
/**
 * @brief Destroys the renderer so that the window surface can be used instead
 */
void FreeRenderer()
{
	if (renderer == nullptr)
		return;

#if defined(_WIN32) && !defined(NXDK)
#ifdef USE_SDL3
	const char *rendererName = SDL_GetRendererName(renderer);
#else
	SDL_RendererInfo rendererInfo {};
	SDL_GetRendererInfo(renderer, &rendererInfo);
	const char *rendererName = rendererInfo.name;
#endif
	const bool wasDirect3D = rendererName != nullptr && std::string_view(rendererName).starts_with("direct3d");
#endif

	texture.reset();
#ifdef PSP
	PspRightTexture.reset();
#endif
	RendererTextureSurface = nullptr;
	SDL_DestroyRenderer(renderer);
	renderer = nullptr;

#if defined(_WIN32) && !defined(NXDK)
	// The direct3d11 driver "poisons" the window so it can't be used by anything else afterwards.
	// On Windows 11 the directx9 VSYNC timer doesn't get recreated properly if the window gets a new renderer later,
	// see https://github.com/libsdl-org/SDL/issues/5099
	if (wasDirect3D) {
		const std::string title = SDL_GetWindowTitle(ghMainWnd);
		const auto flags = SDL_GetWindowFlags(ghMainWnd);
		Rectangle dimensions;

		SDL_GetWindowPosition(ghMainWnd, &dimensions.position.x, &dimensions.position.y);
		SDL_GetWindowSize(ghMainWnd, &dimensions.size.width, &dimensions.size.height);
		SDL_DestroyWindow(ghMainWnd);

#ifdef USE_SDL3
		ghMainWnd = SDL_CreateWindow(title.c_str(), dimensions.size.width, dimensions.size.height, flags);
		if (ghMainWnd == nullptr)
			ErrSdl();
		SDL_SetWindowPosition(ghMainWnd, dimensions.position.x, dimensions.position.y);
		SDL_SetWindowMouseGrab(ghMainWnd, *GetOptions().Gameplay.grabInput);
#else
		ghMainWnd = SDL_CreateWindow(
		    title.c_str(),
		    dimensions.position.x,
		    dimensions.position.y,
		    dimensions.size.width,
		    dimensions.size.height,
		    flags);
		if (ghMainWnd == nullptr)
			ErrSdl();
		SDL_SetWindowGrab(ghMainWnd, *GetOptions().Gameplay.grabInput ? SDL_TRUE : SDL_FALSE);
#endif
	}
#endif
}
#endif

void CalculateUIRectangle()
{
	constexpr Size UISize { 640, 480 };
	UIRectangle = {
		{ (gnScreenWidth - UISize.width) / 2, (gnScreenHeight - UISize.height) / 2 },
		UISize
	};
}

Size GetPreferredWindowSize()
{
	Size windowSize = forceResolution.width != 0 ? forceResolution : *GetOptions().Graphics.resolution;

#ifdef PSP
	// The window always matches the PSP screen.
	// The selected resolution is the logical size that is scaled to fit it.
	AdjustToScreenGeometry(windowSize == PspWidescreenLogicalSize ? PspWidescreenLogicalSize : PspStandardLogicalSize);
	return { PspScreenWidth, PspScreenHeight };
#elif defined(__PS2__)
	// The PS2 gsKit framebuffer is fixed at 640x448 (NTSC).
	// The selected resolution is the logical size scaled into 640x448.
	AdjustToScreenGeometry(windowSize == Ps2WidescreenLogicalSize ? Ps2WidescreenLogicalSize : Ps2StandardLogicalSize);
	return { Ps2ScreenWidth, Ps2ScreenHeight };
#else
#ifndef USE_SDL1
	if (*GetOptions().Graphics.upscale && *GetOptions().Graphics.fitToScreen) {
		CalculatePreferredWindowSize(windowSize.width, windowSize.height);
	}
#endif
	AdjustToScreenGeometry(windowSize);
	return windowSize;
#endif
}

const auto OptionChangeHandlerResolution = (GetOptions().Graphics.resolution.SetValueChangedCallback(ResizeWindow), true);
const auto OptionChangeHandlerFullscreen = (GetOptions().Graphics.fullscreen.SetValueChangedCallback(SetFullscreenMode), true);

void OptionGrabInputChanged()
{
#ifdef USE_SDL3
	if (ghMainWnd != nullptr) {
		SDL_SetWindowMouseGrab(ghMainWnd, *GetOptions().Gameplay.grabInput);
	}
#elif !defined(USE_SDL1)
	if (ghMainWnd != nullptr) {
		SDL_SetWindowGrab(ghMainWnd, *GetOptions().Gameplay.grabInput ? SDL_TRUE : SDL_FALSE);
	}
#else
	SDL_WM_GrabInput(*GetOptions().Gameplay.grabInput ? SDL_GRAB_ON : SDL_GRAB_OFF);
#endif
}
const auto OptionChangeHandlerGrabInput = (GetOptions().Gameplay.grabInput.SetValueChangedCallback(OptionGrabInputChanged), true);

void UpdateAvailableResolutions()
{
#ifndef USE_SDL1
	if ((SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0) {
		// Called before the video subsystem has been initialized, no-op.
		return;
	}
#endif
	GraphicsOptions &graphicsOptions = GetOptions().Graphics;

#ifdef PSP
	// The PSP's physical resolution never changes. Only expose the two
	// supported logical viewports in the Resolution setting.
	graphicsOptions.resolution.setAvailableResolutions({
	    { PspStandardLogicalSize, "640x480 (4:3)" },
	    { PspWidescreenLogicalSize, "848x480 (Widescreen)" },
	});
	return;
#elif defined(__PS2__)
	// The PS2 gsKit output stays fixed at 640x448. Only expose the two
	// GS-friendly (64-pixel aligned) logical resolutions.
	graphicsOptions.resolution.setAvailableResolutions({
	    { Ps2StandardLogicalSize, "640x480 (4:3)" },
	    { Ps2WidescreenLogicalSize, "832x480 (Widescreen)" },
	});
	return;
#endif

	std::vector<Size> sizes;
	const float scaleFactor = GetDpiScalingFactor();

	// Add resolutions
	bool supportsAnyResolution = false;
#ifdef USE_SDL3
	const SDL_DisplayID displayId = SDL_GetDisplayForWindow(ghMainWnd);
	if (displayId == 0) ErrSdl();
	int modeCount;
	SDLUniquePtr<SDL_DisplayMode *> modes { SDL_GetFullscreenDisplayModes(displayId, &modeCount) };
	if (modes == nullptr) return;
	for (SDL_DisplayMode **it = modes.get(), **end = modes.get() + modeCount; it != end; ++it) {
		const SDL_DisplayMode &mode = **it;
		int w = mode.w;
		int h = mode.h;
		if (w < h) std::swap(w, h);
		sizes.emplace_back(Size {
		    static_cast<int>(w * scaleFactor),
		    static_cast<int>(h * scaleFactor) });
	}
	supportsAnyResolution = *GetOptions().Graphics.upscale;
#elif !defined(USE_SDL1)
	int displayModeCount = SDL_GetNumDisplayModes(0);
	for (int i = 0; i < displayModeCount; i++) {
		SDL_DisplayMode mode;
		if (SDL_GetDisplayMode(0, i, &mode) != 0) {
			ErrSdl();
		}
		if (mode.w < mode.h) {
			std::swap(mode.w, mode.h);
		}
		sizes.emplace_back(
		    static_cast<int>(mode.w * scaleFactor),
		    static_cast<int>(mode.h * scaleFactor));
	}
	supportsAnyResolution = *GetOptions().Graphics.upscale;
#else
	auto *modes = SDL_ListModes(nullptr, SDL_FULLSCREEN | SDL_HWPALETTE);
	// SDL_ListModes returns -1 if any resolution is allowed (for example returned on 3DS)
	if (modes == (SDL_Rect **)-1) {
		supportsAnyResolution = true;
	} else if (modes != nullptr) {
		for (size_t i = 0; modes[i] != nullptr; i++) {
			if (modes[i]->w < modes[i]->h) {
				std::swap(modes[i]->w, modes[i]->h);
			}
			sizes.emplace_back(Size {
			    static_cast<int>(modes[i]->w * scaleFactor),
			    static_cast<int>(modes[i]->h * scaleFactor) });
		}
	}
#endif

	if (supportsAnyResolution && sizes.size() == 1) {
		// Attempt to provide sensible options for 4:3 and the native aspect ratio
		const int width = sizes[0].width;
		const int height = sizes[0].height;
		const int commonHeights[] = { 480, 540, 720, 960, 1080, 1440, 2160 };
		for (const int commonHeight : commonHeights) {
			if (commonHeight > height)
				break;
			sizes.emplace_back(commonHeight * 4 / 3, commonHeight);
			if (commonHeight * width % height == 0)
				sizes.emplace_back(commonHeight * width / height, commonHeight);
		}
	}

	const Size configuredSize = *graphicsOptions.resolution;

	// Ensures that the ini specified resolution is present in resolution list even if it doesn't match a monitor resolution (for example if played in window mode)
	sizes.push_back(configuredSize);
	// Ensures that the platform's preferred default resolution is always present
	sizes.emplace_back(DEFAULT_WIDTH, DEFAULT_HEIGHT);
	// Ensures that the vanilla Diablo resolution is present on systems that would support it
	if (supportsAnyResolution)
		sizes.emplace_back(640, 480);

#ifndef USE_SDL1
	if (*graphicsOptions.fitToScreen) {
#ifdef USE_SDL3
		const SDL_DisplayID displayId = SDL_GetDisplayForWindow(ghMainWnd);
		if (displayId == 0) ErrSdl();
		const SDL_DisplayMode *modePtr = SDL_GetDesktopDisplayMode(displayId);
		if (modePtr == nullptr) ErrSdl();
		const SDL_DisplayMode &mode = *modePtr;
#else
		SDL_DisplayMode mode;
		if (SDL_GetDesktopDisplayMode(0, &mode) != 0) ErrSdl();
#endif
		for (auto &size : sizes) {
			if (mode.h == 0) continue;
			// Ensure that the ini specified resolution remains present in the resolution list
			if (size.height == configuredSize.height)
				size.width = configuredSize.width;
			else
				size.width = size.height * mode.w / mode.h;
		}
	}
#endif

#ifndef __3DS__
	// Only display compatible resolutions.
	std::erase_if(sizes, [](const Size &s) { return s.width < 640 || s.height < 480; });
#endif

	// Sort by width then by height
	c_sort(sizes, [](const Size &x, const Size &y) -> bool {
		if (x.width == y.width)
			return x.height > y.height;
		return x.width > y.width;
	});
	// Remove duplicate entries
	sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());

	std::vector<std::pair<Size, std::string>> resolutions;
	for (auto &size : sizes) {
#ifndef USE_SDL1
		if (*graphicsOptions.fitToScreen) {
			resolutions.emplace_back(size, StrCat(size.height, "p"));
			continue;
		}
#endif
		resolutions.emplace_back(size, StrCat(size.width, "x", size.height));
	}
	graphicsOptions.resolution.setAvailableResolutions(std::move(resolutions));
}

#if !defined(USE_SDL1) || defined(__3DS__)
void ResizeWindowAndUpdateResolutionOptions()
{
	ResizeWindow();
#ifndef __3DS__
	UpdateAvailableResolutions();
#endif
}
const auto OptionChangeHandlerFitToScreen = (GetOptions().Graphics.fitToScreen.SetValueChangedCallback(ResizeWindowAndUpdateResolutionOptions), true);
#endif

#if SDL_VERSION_ATLEAST(2, 0, 0)
const auto OptionChangeHandlerUpscale = (GetOptions().Graphics.upscale.SetValueChangedCallback(ResizeWindowAndUpdateResolutionOptions), true);
const auto OptionChangeHandlerScaleQuality = (GetOptions().Graphics.scaleQuality.SetValueChangedCallback(ReinitializeTexture), true);
const auto OptionChangeHandlerIntegerScaling = (GetOptions().Graphics.integerScaling.SetValueChangedCallback(ReinitializeIntegerScale), true);
const auto OptionChangeHandlerVSync = (GetOptions().Graphics.frameRateControl.SetValueChangedCallback(ReinitializeRenderer), true);

struct DisplayModeComparator {
	Size size;
#ifdef USE_SDL3
	SDL_PixelFormat pixelFormat;
#else
	SDL_PixelFormatEnum pixelFormat;
#endif

	// Is `a` better than `b`?
#ifdef USE_SDL3
	[[nodiscard]] bool operator()(const SDL_DisplayMode *aPtr, const SDL_DisplayMode *bPtr)
#else
	[[nodiscard]] bool operator()(const SDL_DisplayMode &a, const SDL_DisplayMode &b)
#endif
	{
#ifdef USE_SDL3
		const SDL_DisplayMode &a = *aPtr;
		const SDL_DisplayMode &b = *bPtr;
#endif
		const int dwa = a.w - size.width;
		const int dha = a.h - size.height;
		const int dwb = b.w - size.width;
		const int dhb = b.h - size.height;

		// A mode that fits the target is always better than one that doesn't:
		if (dha >= 0 && dwa >= 0 && (dhb < 0 || dwb < 0)) return true;
		if (dhb >= 0 && dwb >= 0 && (dha < 0 || dwa < 0)) return false;

		// Either both modes fit or they both don't.

		// If they're the same size, prefer one with matching pixel format.
		if (pixelFormat != SDL_PIXELFORMAT_UNKNOWN && a.h == b.h && a.w == b.w) {
			if (a.format != b.format) {
				if (a.format == pixelFormat) return true;
				if (b.format == pixelFormat) return false;
			}
		}

		// Prefer smallest height difference, or width difference if heights are the same.
		return a.h != b.h ? std::abs(dha) < std::abs(dhb)
		                  : std::abs(dwa) < std::abs(dwb);
	}
};

#endif

} // namespace

#if SDL_VERSION_ATLEAST(2, 0, 0)
SDL_DisplayMode GetNearestDisplayMode(Size preferredSize,
#ifdef USE_SDL3
    SDL_PixelFormat preferredPixelFormat
#else
    SDL_PixelFormatEnum preferredPixelFormat
#endif
)
{
	SDL_DisplayMode *nearestDisplayMode = nullptr;
#ifdef USE_SDL3
	const SDL_DisplayID displayId = SDL_GetDisplayForWindow(ghMainWnd);
	if (displayId == 0) ErrSdl();
	int modeCount;
	SDLUniquePtr<SDL_DisplayMode *> modes { SDL_GetFullscreenDisplayModes(displayId, &modeCount) };
	if (modes == nullptr) ErrSdl();
	nearestDisplayMode = *std::min_element(
	    modes.get(), modes.get() + modeCount, DisplayModeComparator { preferredSize, preferredPixelFormat });
#else
	SDL_DisplayMode ownedNearestDisplayMode;
	if (SDL_GetWindowDisplayMode(ghMainWnd, &ownedNearestDisplayMode) != 0) ErrSdl();
	nearestDisplayMode = &ownedNearestDisplayMode;

	const int displayIndex = SDL_GetWindowDisplayIndex(ghMainWnd);
	const int modeCount = SDL_GetNumDisplayModes(displayIndex);

	// First, find the best mode among the modes with the requested pixel format.
	std::vector<SDL_DisplayMode> modes;
	modes.reserve(modeCount);
	for (int modeIndex = 0; modeIndex < modeCount; modeIndex++) {
		SDL_DisplayMode displayMode;
		if (SDL_GetDisplayMode(displayIndex, modeIndex, &displayMode) != 0)
			continue;
		modes.push_back(displayMode);
	}
	if (!modes.empty()) {
		nearestDisplayMode = &*std::min_element(
		    modes.begin(), modes.end(), DisplayModeComparator { preferredSize, preferredPixelFormat });
	}
#endif

	LogVerbose("Nearest display mode to {}x{} is {}x{} {}bpp {}Hz",
	    preferredSize.width, preferredSize.height,
	    nearestDisplayMode->w, nearestDisplayMode->h,
	    SDL_BITSPERPIXEL(nearestDisplayMode->format),
	    nearestDisplayMode->refresh_rate);

	return *nearestDisplayMode;
}
#endif

void AdjustToScreenGeometry(Size windowSize)
{
	gnScreenWidth = windowSize.width;
	gnScreenHeight = windowSize.height;
	CalculateUIRectangle();
	CalculatePanelAreas();
}

float GetDpiScalingFactor()
{
#ifdef USE_SDL3
	const float dispScale = SDL_GetWindowDisplayScale(ghMainWnd);
	if (dispScale == 0.0F) {
		LogError("SDL_GetWindowDisplayScale: {}", SDL_GetError());
		SDL_ClearError();
		return 1.0F;
	}
	return dispScale;
#elif !defined(USE_SDL1)
	if (renderer == nullptr)
		return 1.0F;

	int renderWidth;
	int renderHeight;
	SDL_GetRendererOutputSize(renderer, &renderWidth, &renderHeight);

	int windowWidth;
	int windowHeight;
	SDL_GetWindowSize(ghMainWnd, &windowWidth, &windowHeight);

	const float hfactor = static_cast<float>(renderWidth) / windowWidth;
	const float vhfactor = static_cast<float>(renderHeight) / windowHeight;

	return std::min(hfactor, vhfactor);
#else
	return 1.0F;
#endif
}

#ifdef USE_SDL1
void SetVideoMode(int width, int height, int bpp, uint32_t flags)
{
	Log("Setting video mode {}x{} bpp={} flags=0x{:08X}", width, height, bpp, flags);
	ghMainWnd = SDL_SetVideoMode(width, height, bpp, flags);
	if (ghMainWnd == nullptr) {
		ErrSdl();
	}
	const SDL_Surface *surface = SDL_GetVideoSurface();
	if (surface == nullptr) {
		ErrSdl();
	}
	Log("Video surface is now {}x{} bpp={} flags=0x{:08X}",
	    surface->w, surface->h, surface->format->BitsPerPixel, surface->flags);
}

void SetVideoModeToPrimary(bool fullscreen, int width, int height)
{
	int flags = SDL1_VIDEO_MODE_FLAGS | SDL_HWPALETTE;
	if (fullscreen)
		flags |= SDL_FULLSCREEN;
#ifdef __3DS__
	flags &= ~SDL_FULLSCREEN;
	flags |= Get3DSScalingFlag(*GetOptions().Graphics.fitToScreen, width, height);
#endif
	SetVideoMode(width, height, SDL1_VIDEO_MODE_BPP, flags);
	if (OutputRequiresScaling())
		Log("Using software scaling");
}
#endif

bool IsFullScreen()
{
#ifdef USE_SDL3
	return (SDL_GetWindowFlags(ghMainWnd) & SDL_WINDOW_FULLSCREEN) != 0;
#elif !defined(USE_SDL1)
	return (SDL_GetWindowFlags(ghMainWnd) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_FULLSCREEN_DESKTOP)) != 0;
#else
	return (SDL_GetVideoSurface()->flags & SDL_FULLSCREEN) != 0;
#endif
}

bool SpawnWindow(const char *lpWindowName)
{
#ifdef __vita__
	scePowerSetArmClockFrequency(444);
#endif
#ifdef NXDK
	{
		Size windowSize = forceResolution.width != 0 ? forceResolution : *GetOptions().Graphics.resolution;
		VIDEO_MODE xmode;
		void *p = nullptr;
		while (XVideoListModes(&xmode, 0, 0, &p)) {
			if (windowSize.width >= xmode.width && windowSize.height == xmode.height)
				break;
		}
		XVideoSetMode(xmode.width, xmode.height, xmode.bpp, xmode.refresh);
	}
#endif

#ifdef USE_SDL3
	SDL_SetAppMetadataProperty(SDL_PROP_APP_METADATA_NAME_STRING, PROJECT_NAME);
	SDL_SetAppMetadataProperty(SDL_PROP_APP_METADATA_VERSION_STRING, PROJECT_VERSION);
	SDL_SetAppMetadataProperty(SDL_PROP_APP_METADATA_IDENTIFIER_STRING, "org.diasurgical.devilutionx");
	SDL_SetAppMetadataProperty(SDL_PROP_APP_METADATA_URL_STRING, "https://devilutionx.com");
	SDL_SetAppMetadataProperty(SDL_PROP_APP_METADATA_TYPE_STRING, "game");

	SDL_SetHint(SDL_HINT_RETURN_KEY_HIDES_IME, "1");
#endif
#if SDL_VERSION_ATLEAST(2, 0, 4) && !defined(USE_SDL3)
	SDL_SetHint(SDL_HINT_IME_INTERNAL_EDITING, "1");
#endif
#if SDL_VERSION_ATLEAST(2, 0, 6) && defined(__vita__)
	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
#endif
#if SDL_VERSION_ATLEAST(2, 0, 10)
	SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
#endif
#ifdef USE_SDL3
	SDL_SetHint(SDL_HINT_GAMECONTROLLER_SENSOR_FUSION, "0");
#elif SDL_VERSION_ATLEAST(2, 0, 2)
	SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
#endif
#if SDL_VERSION_ATLEAST(2, 0, 12) && !defined(USE_SDL3)
	SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
#endif
#if defined(USE_SDL3) && defined(__DJGPP__)
	SDL_SetHint(SDL_HINT_DOS_ALLOW_DIRECT_FRAMEBUFFER, "1");
#endif
#ifdef __PS2__
	SDL_SetHint(SDL_HINT_PS2_DYNAMIC_VSYNC, "1");
#endif

	int initFlags = SDL_INIT_VIDEO | SDL_INIT_JOYSTICK;
#ifndef NOSOUND
	initFlags |= SDL_INIT_AUDIO;
#endif
#ifndef USE_SDL1
#ifdef USE_SDL3
	initFlags |= SDL_INIT_GAMEPAD;
#else
	initFlags |= SDL_INIT_GAMECONTROLLER;
#endif

	SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
#endif
	if (
#ifdef USE_SDL3
	    !SDL_Init(initFlags)
#else
	    SDL_Init(initFlags) <= -1
#endif
	) {
		ErrSdl();
	}
	RegisterCustomEvents();

#ifndef USE_SDL1
	if (GetOptions().Controller.szMapping[0] != '\0') {
#ifdef USE_SDL3
		SDL_AddGamepadMapping(GetOptions().Controller.szMapping);
#else
		SDL_GameControllerAddMapping(GetOptions().Controller.szMapping);
#endif
	}
#endif

#ifdef USE_SDL1
	// On SDL 1, there are no ADDED/REMOVED events.
	// Always try to initialize the first joystick.
	Joystick::Add(0);
#ifdef __SWITCH__
	// TODO: There is a bug in SDL2 on Switch where it does not report controllers on startup (Jan 1, 2020)
	GameController::Add(0);
#endif
#endif

	Size windowSize = GetPreferredWindowSize();

#ifdef USE_SDL1
	SDL_WM_SetCaption(lpWindowName, WINDOW_ICON_NAME);
	SetVideoModeToPrimary(*GetOptions().Graphics.fullscreen, windowSize.width, windowSize.height);
	if (*GetOptions().Gameplay.grabInput)
		SDL_WM_GrabInput(SDL_GRAB_ON);
	atexit(SDL_VideoQuit); // Without this video mode is not restored after fullscreen.
#else
#ifdef USE_SDL3
	SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
#else
	int flags = SDL_WINDOW_ALLOW_HIGHDPI;
#endif
#ifdef __PS2__
	// Keep the SDL window at 640x448 to match gsKit's NTSC framebuffer.
	// Passing SDL_WINDOW_FULLSCREEN_DESKTOP would override the height to 480.
	flags = 0;
#else
	if (*GetOptions().Graphics.upscale) {
		if (*GetOptions().Graphics.fullscreen) {
#ifdef USE_SDL3
			flags |= SDL_WINDOW_FULLSCREEN;
#else
			flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
#endif
		}
		flags |= SDL_WINDOW_RESIZABLE;
	} else if (*GetOptions().Graphics.fullscreen) {
		flags |= SDL_WINDOW_FULLSCREEN;
	}
#endif

#ifdef USE_SDL3
	if (*GetOptions().Graphics.upscale) {
		if (!SDL_CreateWindowAndRenderer(lpWindowName, windowSize.width, windowSize.height, flags, &ghMainWnd, &renderer)) ErrSdl();
	} else {
		ghMainWnd = SDL_CreateWindow(lpWindowName, windowSize.width, windowSize.height, flags);
	}
#else
	ghMainWnd = SDL_CreateWindow(lpWindowName, SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, windowSize.width, windowSize.height, flags);
#endif

#if defined(DEVILUTIONX_DISPLAY_PIXELFORMAT)
	SDL_DisplayMode nearestDisplayMode = GetNearestDisplayMode(windowSize, DEVILUTIONX_DISPLAY_PIXELFORMAT);
#if USE_SDL3
	if (!SDL_SetWindowFullscreenMode(ghMainWnd, &nearestDisplayMode)) ErrSdl();
#else
	if (SDL_SetWindowDisplayMode(ghMainWnd, &nearestDisplayMode) != 0) ErrSdl();
#endif
#endif

// Note: https://github.com/libsdl-org/SDL/issues/962
// This is a solution to a problem related to SDL mouse grab.
// See https://github.com/diasurgical/devilutionX/issues/4251
#ifdef USE_SDL3
	if (ghMainWnd != nullptr) {
		SDL_SetWindowMouseGrab(ghMainWnd, *GetOptions().Gameplay.grabInput);
	}
#else
	if (ghMainWnd != nullptr) {
		SDL_SetWindowGrab(ghMainWnd, *GetOptions().Gameplay.grabInput ? SDL_TRUE : SDL_FALSE);
	}
#endif

#endif
	if (ghMainWnd == nullptr) {
		ErrSdl();
	}

	int refreshRate = 60;
#ifndef USE_SDL1
#ifdef USE_SDL3
	const SDL_DisplayID displayId = SDL_GetDisplayForWindow(ghMainWnd);
	if (displayId == 0) ErrSdl();
	const SDL_DisplayMode *displayMode = SDL_GetCurrentDisplayMode(displayId);
	if (displayMode == nullptr) ErrSdl();
	if (displayMode->refresh_rate != 0.F) {
		refreshRate = static_cast<int>(displayMode->refresh_rate);
	}
#else
	SDL_DisplayMode mode;
	SDL_GetDisplayMode(0, 0, &mode);
	if (mode.refresh_rate != 0) {
		refreshRate = mode.refresh_rate;
	}
#endif
#endif
	refreshDelay = 1000000 / refreshRate;

	ReinitializeRenderer();

	if (ghMainWnd != nullptr) {
		UpdateAvailableResolutions();
		return true;
	}

	return false;
}

#ifndef USE_SDL1
void ReinitializeTexture()
{
	if (texture)
		texture.reset();
#ifdef PSP
	if (PspRightTexture)
		PspRightTexture.reset();
#endif

	if (renderer == nullptr)
		return;

#ifdef USE_SDL3
	if (!SDL_SetDefaultTextureScaleMode(renderer,
	        *GetOptions().Graphics.scaleQuality == ScalingQuality::NearestPixel
	            ? SDL_SCALEMODE_PIXELART
	            : SDL_SCALEMODE_LINEAR)) {
		Log("SDL_SetDefaultTextureScaleMode: {}", SDL_GetError());
		SDL_ClearError();
	}
	texture = SDLWrap::CreateTexture(renderer, DEVILUTIONX_DISPLAY_TEXTURE_FORMAT, SDL_TEXTUREACCESS_STREAMING, gnScreenWidth, gnScreenHeight);
#else
	auto quality = StrCat(static_cast<int>(*GetOptions().Graphics.scaleQuality));
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, quality.c_str());
#ifdef PSP
	// The PSP GPU cannot use textures wider than 512 pixels, so wider screens use two textures.
	const int firstTextureWidth = std::min<int>(gnScreenWidth, PspFirstTextureWidth);
	texture = SDLWrap::CreateTexture(renderer, DEVILUTIONX_DISPLAY_TEXTURE_FORMAT, SDL_TEXTUREACCESS_STREAMING, firstTextureWidth, gnScreenHeight);
	if (gnScreenWidth > PspFirstTextureWidth)
		PspRightTexture = SDLWrap::CreateTexture(renderer, DEVILUTIONX_DISPLAY_TEXTURE_FORMAT, SDL_TEXTUREACCESS_STREAMING, gnScreenWidth - PspFirstTextureWidth, gnScreenHeight);
#else
	texture = SDLWrap::CreateTexture(renderer, DEVILUTIONX_DISPLAY_TEXTURE_FORMAT, SDL_TEXTUREACCESS_STREAMING, gnScreenWidth, gnScreenHeight);
#ifdef __PS2__
	// SDL2's PS2 gsKit backend forwards vertex RGBA directly into GS_RGBAQ without
	// halving for the GS's 0x80 = 1.0x texture modulation scale, making default
	// 0xFF textures render at 2x brightness. Modulate by 0x80 for exact 1.0x color.
	SDL_SetTextureColorMod(texture.get(), 0x80, 0x80, 0x80);
	SDL_SetTextureAlphaMod(texture.get(), 0x80);
	SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_NONE);
#endif
#endif
#endif
}

void ReinitializeIntegerScale()
{
	if (*GetOptions().Graphics.fitToScreen) {
		ResizeWindow();
		return;
	}
	if (renderer == nullptr) return;

#ifdef USE_SDL3
	int w, h;
	SDL_RendererLogicalPresentation mode;
	if (!SDL_GetRenderLogicalPresentation(renderer, &w, &h, &mode)) ErrSdl();
	const SDL_RendererLogicalPresentation newMode = *GetOptions().Graphics.integerScaling
	    ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
	    : SDL_LOGICAL_PRESENTATION_LETTERBOX;
	if (mode != newMode) SDL_SetRenderLogicalPresentation(renderer, w, h, newMode);
#else
	if (SDL_RenderSetIntegerScale(renderer, *GetOptions().Graphics.integerScaling ? SDL_TRUE : SDL_FALSE) < 0) {
		ErrSdl();
	}
#endif
}
#endif

void ReinitializeRenderer()
{
	if (ghMainWnd == nullptr)
		return;

#ifdef USE_SDL1
	const SDL_Surface *surface = SDL_GetVideoSurface();
	if (surface == nullptr) {
		ErrSdl();
	}
	AdjustToScreenGeometry(Size(surface->w, surface->h));
#else

	if (*GetOptions().Graphics.upscale) {
		// We don't recreate the renderer, because this can result in a freezing (not refreshing) rendering
		if (renderer == nullptr) {
#if defined(USE_SDL3) || SDL_VERSION_ATLEAST(2, 28, 0)
			// A renderer can't be created while the window still has a surface from when upscaling was disabled
			SDL_DestroyWindowSurface(ghMainWnd);
#endif
#ifdef USE_SDL3
			renderer = SDL_CreateRenderer(ghMainWnd, nullptr);
#else
#if defined(PSP) || defined(__PS2__)
#ifdef __PS2__
			// Use interrupt-driven VSync semaphore instead of gsKit_vsync_wait()'s
			// busy-wait spin loop so the EE audio thread and IOP RPCs are not starved.
			SDL_SetHint(SDL_HINT_PS2_DYNAMIC_VSYNC, "1");
#endif
			renderer = SDL_CreateRenderer(ghMainWnd, -1, SDL_RENDERER_ACCELERATED);
#else
			renderer = SDL_CreateRenderer(ghMainWnd, -1, 0);
#endif
#endif
			if (renderer == nullptr) {
				ErrSdl();
			}
		}

#ifdef USE_SDL3
		SDL_SetRenderVSync(renderer, *GetOptions().Graphics.frameRateControl == FrameRateControl::VerticalSync ? 1 : 0);
#elif SDL_VERSION_ATLEAST(2, 0, 18)
		SDL_RenderSetVSync(renderer, *GetOptions().Graphics.frameRateControl == FrameRateControl::VerticalSync ? 1 : 0);
#endif

#ifdef USE_SDL3
		if (!SDL_SetRenderLogicalPresentation(renderer, gnScreenWidth, gnScreenHeight,
		        *GetOptions().Graphics.integerScaling
		            ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
		            : SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
			ErrSdl();
		}
#else
#if !defined(__PS2__)
		if (SDL_RenderSetIntegerScale(renderer, *GetOptions().Graphics.integerScaling ? SDL_TRUE : SDL_FALSE) < 0) {
			ErrSdl();
		}

		if (SDL_RenderSetLogicalSize(renderer, gnScreenWidth, gnScreenHeight) <= -1) {
			ErrSdl();
		}
#endif
#endif

#if defined(PSP) || defined(__PS2__)
		// Do not keep both viewport sizes in memory during a menu change.
		RendererTextureSurface = nullptr;
#endif
		ReinitializeTexture();

#ifdef USE_SDL3
		RendererTextureSurface = SDLSurfaceUniquePtr { SDL_CreateSurface(gnScreenWidth, gnScreenHeight, texture->format) };
		if (RendererTextureSurface == nullptr) ErrSdl();
#else
		Uint32 format;
		if (SDL_QueryTexture(texture.get(), &format, nullptr, nullptr, nullptr) < 0) ErrSdl();
		RendererTextureSurface = SDLWrap::CreateRGBSurfaceWithFormat(0, gnScreenWidth, gnScreenHeight, SDL_BITSPERPIXEL(format), format);
#endif
	} else {
		FreeRenderer();

		Size windowSize = {};
		SDL_GetWindowSize(ghMainWnd, &windowSize.width, &windowSize.height);
		AdjustToScreenGeometry(windowSize);
	}
#endif
}

void SetFullscreenMode()
{
#ifdef USE_SDL1
	Uint32 flags = ghMainWnd->flags ^ SDL_FULLSCREEN;
	if (*GetOptions().Graphics.fullscreen) {
		flags |= SDL_FULLSCREEN;
	}
	ghMainWnd = SDL_SetVideoMode(0, 0, 0, flags);
	if (ghMainWnd == NULL) {
		ErrSdl();
	}
#else
	// When switching from windowed to "true fullscreen",
	// update the display mode of the window before changing the
	// fullscreen mode so that the display mode only has to change once
	if (*GetOptions().Graphics.fullscreen && !*GetOptions().Graphics.upscale) {
		const Size windowSize = GetPreferredWindowSize();
#if defined(DEVILUTIONX_DISPLAY_PIXELFORMAT)
		const SDL_DisplayMode displayMode = GetNearestDisplayMode(windowSize, DEVILUTIONX_DISPLAY_PIXELFORMAT);
#else
		const SDL_DisplayMode displayMode = GetNearestDisplayMode(windowSize);
#endif
#ifdef USE_SDL3
		if (!SDL_SetWindowFullscreenMode(ghMainWnd, &displayMode)) ErrSdl();
#else
		if (SDL_SetWindowDisplayMode(ghMainWnd, &displayMode) != 0) ErrSdl();
#endif
	}

#if USE_SDL3
	if (!SDL_SetWindowFullscreen(ghMainWnd, *GetOptions().Graphics.fullscreen)) ErrSdl();
#else
	const Uint32 flags = *GetOptions().Graphics.upscale ? SDL_WINDOW_FULLSCREEN_DESKTOP : SDL_WINDOW_FULLSCREEN;
	if (SDL_SetWindowFullscreen(ghMainWnd, *GetOptions().Graphics.fullscreen ? flags : 0) != 0) ErrSdl();
#endif

	if (!*GetOptions().Graphics.fullscreen) {
		SDL_RestoreWindow(ghMainWnd); // Avoid window being maximized before resizing
		const Size windowSize = GetPreferredWindowSize();
		SDL_SetWindowSize(ghMainWnd, windowSize.width, windowSize.height);
	}
	if (!*GetOptions().Graphics.upscale) {
		// Because "true fullscreen" is locked into specific resolutions based on the modes
		// supported by the display, the resolution may have changed when fullscreen was toggled
		ReinitializeRenderer();
		CreateBackBuffer();
	}
	InitializeVirtualGamepad();
#endif
	RedrawEverything();
}

void ResizeWindow()
{
	if (ghMainWnd == nullptr)
		return;

#ifdef __PS2__
	GetPreferredWindowSize();
	ReinitializeRenderer();
	CreateBackBuffer();
	RedrawEverything();
	return;
#endif

	const Size windowSize = GetPreferredWindowSize();

#ifdef USE_SDL1
	SetVideoModeToPrimary(*GetOptions().Graphics.fullscreen, windowSize.width, windowSize.height);
#else
	// For "true fullscreen" windows, the window resizes automatically based on the display mode
	const bool trueFullscreen = *GetOptions().Graphics.fullscreen && !*GetOptions().Graphics.upscale;
	if (trueFullscreen) {
#if defined(DEVILUTIONX_DISPLAY_PIXELFORMAT)
		const SDL_DisplayMode displayMode = GetNearestDisplayMode(windowSize, DEVILUTIONX_DISPLAY_PIXELFORMAT);
#else
		const SDL_DisplayMode displayMode = GetNearestDisplayMode(windowSize);
#endif
#ifdef USE_SDL3
		if (!SDL_SetWindowFullscreenMode(ghMainWnd, &displayMode)) ErrSdl();
#else
		if (SDL_SetWindowDisplayMode(ghMainWnd, &displayMode) != 0) ErrSdl();
#endif
	}

	// Handle switching between "fake fullscreen" and "true fullscreen" when upscale is toggled
	const bool upscaleChanged = *GetOptions().Graphics.upscale != (renderer != nullptr);
#ifdef USE_SDL3
	// Go back to using the desktop resolution when in fullscreen
	if (upscaleChanged && *GetOptions().Graphics.upscale && !SDL_SetWindowFullscreenMode(ghMainWnd, nullptr)) ErrSdl();
#endif
	if (upscaleChanged && *GetOptions().Graphics.fullscreen) {
#ifdef USE_SDL3
		if (!SDL_SetWindowFullscreen(ghMainWnd, *GetOptions().Graphics.fullscreen)) ErrSdl();
#else
		const Uint32 flags = *GetOptions().Graphics.upscale ? SDL_WINDOW_FULLSCREEN_DESKTOP : SDL_WINDOW_FULLSCREEN;
		if (SDL_SetWindowFullscreen(ghMainWnd, flags) != 0) ErrSdl();
#endif
		if (!*GetOptions().Graphics.fullscreen)
			SDL_RestoreWindow(ghMainWnd); // Avoid window being maximized before resizing
	}

	if (!trueFullscreen)
		SDL_SetWindowSize(ghMainWnd, windowSize.width, windowSize.height);
#endif

	ReinitializeRenderer();

#ifndef USE_SDL1
#ifdef USE_SDL3
	SDL_SetWindowResizable(ghMainWnd, renderer != nullptr);
#else
	SDL_SetWindowResizable(ghMainWnd, renderer != nullptr ? SDL_TRUE : SDL_FALSE);
#endif
	InitializeVirtualGamepad();
#endif

	CreateBackBuffer();
	RedrawEverything();
}

SDL_Surface *GetOutputSurface()
{
#ifdef USE_SDL1
	SDL_Surface *ret = SDL_GetVideoSurface();
	if (ret == nullptr)
		ErrSdl();
	return ret;
#else
	if (renderer != nullptr)
		return RendererTextureSurface.get();
	SDL_Surface *ret = SDL_GetWindowSurface(ghMainWnd);
	if (ret == nullptr)
		ErrSdl();
	return ret;
#endif
}

bool OutputRequiresScaling()
{
#ifdef USE_SDL1
	if (HeadlessMode)
		return false;
	return gnScreenWidth != GetOutputSurface()->w || gnScreenHeight != GetOutputSurface()->h;
#else // SDL2, scaling handled by renderer.
	return false;
#endif
}

void ScaleOutputRect(SDL_Rect *rect)
{
	if (!OutputRequiresScaling())
		return;
	const SDL_Surface *surface = GetOutputSurface();
	rect->x = rect->x * surface->w / gnScreenWidth;
	rect->y = rect->y * surface->h / gnScreenHeight;
	rect->w = rect->w * surface->w / gnScreenWidth;
	rect->h = rect->h * surface->h / gnScreenHeight;
}

#ifdef USE_SDL1
namespace {

SDLSurfaceUniquePtr CreateScaledSurface(SDL_Surface *src)
{
	SDL_Rect stretched_rect = MakeSdlRect(0, 0, src->w, src->h);
	ScaleOutputRect(&stretched_rect);
	SDLSurfaceUniquePtr stretched = SDLWrap::CreateRGBSurface(
	    SDL_SWSURFACE, stretched_rect.w, stretched_rect.h, src->format->BitsPerPixel,
	    src->format->Rmask, src->format->Gmask, src->format->Bmask, src->format->Amask);
	if (SDL_HasColorKey(src)) {
		SDL_SetColorKey(stretched.get(), SDL_SRCCOLORKEY, src->format->colorkey);
		if (src->format->palette != NULL)
			SDL_SetPalette(stretched.get(), SDL_LOGPAL, src->format->palette->colors, 0, src->format->palette->ncolors);
	}
	if (SDL_SoftStretch((src), NULL, stretched.get(), &stretched_rect) < 0)
		ErrSdl();
	return stretched;
}

} // namespace
#endif // USE_SDL1

SDLSurfaceUniquePtr ScaleSurfaceToOutput(SDLSurfaceUniquePtr surface)
{
#ifdef USE_SDL1
	if (OutputRequiresScaling())
		return CreateScaledSurface(surface.get());
#endif
	return surface;
}

} // namespace devilution
