#pragma once

#include <memory>

#ifdef USE_SDL3
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_timer.h>
#else
#include <SDL.h>

#ifdef USE_SDL1
#include "utils/sdl2_to_1_2_backports.h"
#endif
#endif

#include "appfat.h"
#include "utils/attributes.h"
#ifdef __PS2__
#include "platform/ps2/thread_yield.hpp"
#endif

namespace devilution {

namespace this_sdl_thread {
#ifdef USE_SDL3
inline SDL_ThreadID get_id()
#else
inline SDL_threadID get_id()
#endif
{
#if defined(__EMSCRIPTEN__)
	return 1;
#else
	return SDL_GetThreadID(nullptr);
#endif
}

// No-op except where threading is cooperative. There the audio thread runs only
// when something yields, and mixes a single buffer each time, so any unyielded
// stretch longer than one buffer starves the device into playing silence.
inline void yield()
{
#ifdef __DJGPP__ // DOS is cooperative
	SDL_Delay(0);
#elif defined(__PS2__)
	ps2::YieldThread();
#endif
}
} // namespace this_sdl_thread

#if defined(__EMSCRIPTEN__)
class SdlThread final {
public:
	SdlThread(int(SDLCALL *handler)(void *), void *data)
	{
		if (handler != nullptr) handler(data);
	}
	explicit SdlThread(void (*handler)(void))
	{
		if (handler != nullptr) handler();
	}
	SdlThread() = default;
	bool joinable() const
	{
		return false;
	}

#ifdef USE_SDL3
	SDL_ThreadID get_id() const
#else
	SDL_threadID get_id() const
#endif
	{
		return this_sdl_thread::get_id();
	}
	void join()
	{
	}
};
#else

class SdlThread final {
	static int SDLCALL ThreadTranslate(void *ptr);
	static void ThreadDeleter(SDL_Thread *thread);

	std::unique_ptr<SDL_Thread, void (*)(SDL_Thread *)> thread { nullptr, ThreadDeleter };

public:
	SdlThread(int(SDLCALL *handler)(void *), void *data)
#ifdef USE_SDL1
	    : thread(SDL_CreateThread(handler, data), ThreadDeleter)
#else
	    : thread(SDL_CreateThread(handler, nullptr, data), ThreadDeleter)
#endif
	{
		if (thread == nullptr)
			ErrSdl();
	}

	explicit SdlThread(void (*handler)(void))
	    : SdlThread(ThreadTranslate, (void *)handler)
	{
	}

	SdlThread() = default;

	bool joinable() const
	{
		return thread != nullptr;
	}

#ifdef USE_SDL3
	SDL_ThreadID get_id() const
#else
	SDL_threadID get_id() const
#endif
	{
		return SDL_GetThreadID(thread.get());
	}

	void join()
	{
		if (!joinable())
			return;
		if (get_id() == this_sdl_thread::get_id())
			app_fatal("Thread joined from within itself");

		SDL_WaitThread(thread.get(), nullptr);
		thread.release();
	}
};

#endif

} // namespace devilution
