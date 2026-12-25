#include "platform/ps2/thread_yield.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <SDL_thread.h>
#include <kernel.h>

struct GSGLOBAL;

namespace {

constexpr size_t MinPs2ThreadStackSize = 64 * 1024;
constexpr int MaxPs2GsOneshotPoolSize = 256 * 1024;
constexpr int MaxPs2GsPersistentPoolSize = 64 * 1024;
constexpr s32 Ps2MainThreadPriority = 50;  // Matches SDL_THREAD_PRIORITY_NORMAL
constexpr s32 Ps2AudioThreadPriority = 16; // Matches SDL_THREAD_PRIORITY_TIME_CRITICAL

void EnsureMainThreadNormalPriority()
{
	ee_thread_status_t status;
	const s32 thid = GetThreadId();
	if (ReferThreadStatus(thid, &status) > 0 && status.current_priority < Ps2MainThreadPriority) {
		ChangeThreadPriority(thid, Ps2MainThreadPriority);
	}
}

// PS2 BIOS / homebrew loaders start the main thread at priority 1 (the highest
// user priority), while SDL2's audio thread runs at priority 16 and worker threads
// run at 32-50. On the PS2's strictly priority-based EE kernel, a priority-1 main
// thread starves SDL's audio thread (causing SPU2 ring-buffer looping) and blocks
// lower-priority worker threads. Lowering the main thread to normal priority (50)
// lets the audio thread preempt cleanly whenever audsrv needs the next buffer.
__attribute__((constructor, used)) void InitPs2ThreadPriority()
{
	EnsureMainThreadNormalPriority();
}

struct Ps2AudioThreadArgs {
	SDL_ThreadFunction fn;
	void *data;
};

int SDLCALL Ps2AudioThreadEntry(void *rawArgs)
{
	auto *args = static_cast<Ps2AudioThreadArgs *>(rawArgs);
	const SDL_ThreadFunction fn = args->fn;
	void *data = args->data;
	delete args;

	// SDL 2.32's PS2AUDIO_ThreadInit checks `ReferThreadStatus(...) == 0`,
	// which is always false on PS2SDK (ReferThreadStatus returns the thread
	// state > 0 on success). Set audio thread priority explicitly here so
	// audsrv is always scheduled ahead of the main loop.
	ChangeThreadPriority(GetThreadId(), Ps2AudioThreadPriority);

	return fn(data);
}

} // namespace

extern "C" {

SDL_Thread *__real_SDL_CreateThreadInternal(SDL_ThreadFunction fn, const char *name, size_t stacksize, void *data);
GSGLOBAL *__real_gsKit_init_global_custom(int osAllocSize, int perAllocSize);

// SDL 2.32's PS2 thread backend defaults stacksize == 0 to 0x1800 (6 KiB),
// which overflows immediately inside SDL_audiolib / dr_wav / dr_mp3 / mpqfs
// (dr_wav IMA ADPCM alone uses >8 KiB of stack; dr_mp3 uses >32 KiB).
__attribute__((used)) SDL_Thread *__wrap_SDL_CreateThreadInternal(SDL_ThreadFunction fn, const char *name, size_t stacksize, void *data)
{
	EnsureMainThreadNormalPriority();

	if (stacksize < MinPs2ThreadStackSize) {
		stacksize = MinPs2ThreadStackSize;
	}

	if (name != nullptr && std::strncmp(name, "SDLAudio", 8) == 0) {
		auto *args = new Ps2AudioThreadArgs { fn, data };
		SDL_Thread *thread = __real_SDL_CreateThreadInternal(Ps2AudioThreadEntry, name, stacksize, args);
		if (thread == nullptr) {
			delete args;
		}
		return thread;
	}

	return __real_SDL_CreateThreadInternal(fn, name, stacksize, data);
}

// SDL 2.32's PS2 gsKit renderer requests 2 * 2 MiB + 256 KiB = 4.25 MiB of EE RAM
// for its render queues. DevilutionX draws a single fullscreen textured quad per
// frame, so capping the queues saves ~3.7 MiB of RAM on the 32 MiB PS2.
__attribute__((used)) GSGLOBAL *__wrap_gsKit_init_global_custom(int osAllocSize, int perAllocSize)
{
	if (osAllocSize > MaxPs2GsOneshotPoolSize) {
		osAllocSize = MaxPs2GsOneshotPoolSize;
	}
	if (perAllocSize > MaxPs2GsPersistentPoolSize) {
		perAllocSize = MaxPs2GsPersistentPoolSize;
	}
	return __real_gsKit_init_global_custom(osAllocSize, perAllocSize);
}

} // extern "C"

namespace devilution::ps2 {

void YieldThread() noexcept
{
	ee_thread_status_t status;
	if (ReferThreadStatus(GetThreadId(), &status) > 0) {
		RotateThreadReadyQueue(status.current_priority);
	}
}

} // namespace devilution::ps2
