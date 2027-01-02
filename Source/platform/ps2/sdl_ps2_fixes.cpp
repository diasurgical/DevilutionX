#include "platform/ps2/thread_yield.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <SDL_thread.h>
#include <SDL_timer.h>
#include <audsrv.h>
#include <kernel.h>
#include <reent.h>
#include <sys/stat.h>

struct GSGLOBAL;

namespace {

constexpr size_t MinPs2ThreadStackSize = 64 * 1024;
constexpr int MaxPs2GsOneshotPoolSize = 256 * 1024;
constexpr int MaxPs2GsPersistentPoolSize = 64 * 1024;
constexpr s32 Ps2MainThreadPriority = 50;  // Matches SDL_THREAD_PRIORITY_NORMAL
constexpr s32 Ps2AudioThreadPriority = 16; // Matches SDL_THREAD_PRIORITY_TIME_CRITICAL

s32 gIoSema = -1;
volatile s32 gIoOwner = -1;
int gIoDepth = 0;

void EnsureIoSema() noexcept
{
	if (gIoSema >= 0) {
		return;
	}
	ee_sema_t sema {};
	sema.init_count = 1;
	sema.max_count = 1;
	gIoSema = CreateSema(&sema);
}

// PS2SDK's fio/fileXio/usbhdfsd SIF RPC layer is not thread-safe when two EE
// threads (main thread loading lazy SFX/saves and priority-16 SDL audio thread
// streaming music from the same MPQ on mass0:) issue file I/O concurrently.
// Serialize all newlib file syscalls with a re-entrant EE kernel semaphore.
class Ps2IoLock final {
public:
	Ps2IoLock() noexcept
	{
		if (gIoSema < 0) {
			return;
		}
		const s32 tid = GetThreadId();
		if (gIoOwner == tid) {
			++gIoDepth;
			acquired_ = true;
			return;
		}
		WaitSema(gIoSema);
		gIoOwner = tid;
		gIoDepth = 1;
		acquired_ = true;
	}

	~Ps2IoLock() noexcept
	{
		if (!acquired_) {
			return;
		}
		if (--gIoDepth == 0) {
			gIoOwner = -1;
			SignalSema(gIoSema);
		}
	}

private:
	bool acquired_ = false;
};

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
	EnsureIoSema();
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
int __real__open_r(struct _reent *r, const char *file, int flags, int mode);
_ssize_t __real__read_r(struct _reent *r, int fd, void *ptr, size_t len);
_ssize_t __real__write_r(struct _reent *r, int fd, const void *ptr, size_t len);
_off_t __real__lseek_r(struct _reent *r, int fd, _off_t ptr, int dir);
int __real__close_r(struct _reent *r, int fd);
int __real__stat_r(struct _reent *r, const char *file, struct stat *st);
int __real__fstat_r(struct _reent *r, int fd, struct stat *st);
int __real__unlink_r(struct _reent *r, const char *name);
int __real__rename_r(struct _reent *r, const char *oldname, const char *newname);

// PS2SDK's blocking audsrv_wait_audio() RPC can deadlock indefinitely on IOP
// queue_sema under heavy USB/DMA load, freezing SPU2 into a looping buffer.
// Poll audsrv_available() with short sleeps and a bounded timeout instead.
__attribute__((used)) int __wrap_audsrv_wait_audio(int bytes)
{
	const Uint32 start = SDL_GetTicks();
	while (audsrv_available() < bytes) {
		if (SDL_GetTicks() - start >= 200) {
			break;
		}
		SDL_Delay(2);
	}
	return 0;
}

__attribute__((used)) int __wrap__open_r(struct _reent *r, const char *file, int flags, int mode)
{
	const Ps2IoLock lock;
	return __real__open_r(r, file, flags, mode);
}

__attribute__((used)) _ssize_t __wrap__read_r(struct _reent *r, int fd, void *ptr, size_t len)
{
	const Ps2IoLock lock;
	return __real__read_r(r, fd, ptr, len);
}

__attribute__((used)) _ssize_t __wrap__write_r(struct _reent *r, int fd, const void *ptr, size_t len)
{
	const Ps2IoLock lock;
	return __real__write_r(r, fd, ptr, len);
}

__attribute__((used)) _off_t __wrap__lseek_r(struct _reent *r, int fd, _off_t ptr, int dir)
{
	const Ps2IoLock lock;
	return __real__lseek_r(r, fd, ptr, dir);
}

__attribute__((used)) int __wrap__close_r(struct _reent *r, int fd)
{
	const Ps2IoLock lock;
	return __real__close_r(r, fd);
}

__attribute__((used)) int __wrap__stat_r(struct _reent *r, const char *file, struct stat *st)
{
	const Ps2IoLock lock;
	return __real__stat_r(r, file, st);
}

__attribute__((used)) int __wrap__fstat_r(struct _reent *r, int fd, struct stat *st)
{
	const Ps2IoLock lock;
	return __real__fstat_r(r, fd, st);
}

__attribute__((used)) int __wrap__unlink_r(struct _reent *r, const char *name)
{
	const Ps2IoLock lock;
	return __real__unlink_r(r, name);
}

__attribute__((used)) int __wrap__rename_r(struct _reent *r, const char *oldname, const char *newname)
{
	const Ps2IoLock lock;
	return __real__rename_r(r, oldname, newname);
}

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
