#include "platform/psp/power.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <pspkernel.h>
#include <psppower.h>

namespace devilution::psp {

namespace {

struct ReopenableFile {
	std::FILE *fp;
	std::string path;
	// Set if reopening failed. The C library has then released the FILE*.
	bool lost;
};

// Guards everything below. A binary semaphore is used because it works from
// any thread, including the power callback thread, which is not an SDL thread.
SceUID StateLock = -1;

// Number of file reads in progress.
int ActiveIo = 0;

// Set from when the PSP starts to sleep until files have been reopened after it wakes.
bool Sleeping = false;

// Incremented each time the PSP starts to sleep.
uint32_t SleepCount = 0;

std::vector<ReopenableFile> Files;

// How long to wait for in-progress reads to finish before the PSP sleeps.
constexpr int IdleWaitTimeoutMs = 2000;

// How long to wait for the Memory Stick to be readable again after waking.
constexpr int StorageReadyTimeoutMs = 5000;

constexpr int PollIntervalMs = 5;

// If reads have been waiting this long (while the PSP is awake) for files to be
// reopened, assume that the wake-up callback was missed and let them continue.
// They then fail as they would without this module, rather than hang the game.
constexpr int MaxReadWaitMs = 15000;

void Lock()
{
	sceKernelWaitSema(StateLock, 1, nullptr);
}

void Unlock()
{
	sceKernelSignalSema(StateLock, 1);
}

void DelayMs(int ms)
{
	sceKernelDelayThread(static_cast<SceUInt>(ms) * 1000);
}

/** @brief Stops new reads from starting. Must be called with the lock held. */
void BeginSleepLocked()
{
	if (!Sleeping) {
		Sleeping = true;
		++SleepCount;
	}
}

/** @brief Waits (with a timeout) for reads in progress to finish. Must be called without the lock. */
void WaitForIdle()
{
	for (int waitedMs = 0; waitedMs < IdleWaitTimeoutMs; waitedMs += PollIntervalMs) {
		Lock();
		const bool idle = ActiveIo == 0;
		Unlock();
		if (idle)
			return;
		DelayMs(PollIntervalMs);
	}
}

/**
 * @brief Waits for a file to be readable again.
 *
 * The Memory Stick may not be ready immediately after the PSP wakes.
 */
bool WaitUntilReadable(const char *path, int &remainingMs)
{
	while (true) {
		std::FILE *probe = std::fopen(path, "rb");
		if (probe != nullptr) {
			std::fclose(probe);
			return true;
		}
		if (remainingMs <= 0)
			return false;
		DelayMs(100);
		remainingMs -= 100;
	}
}

void OnSuspending()
{
	Lock();
	BeginSleepLocked();
	Unlock();
	// Let reads that already started finish before the PSP sleeps.
	WaitForIdle();
}

void OnResumeComplete()
{
	Lock();
	// Normally already set when the PSP started to sleep.
	BeginSleepLocked();
	Unlock();
	WaitForIdle();

	Lock();
	int remainingMs = StorageReadyTimeoutMs;
	for (ReopenableFile &file : Files) {
		if (file.lost)
			continue;
		// Only call freopen once the file can be opened: if freopen fails, the
		// FILE* is released. If the file cannot be opened, it is left as is and
		// reads from it fail as they would without this module.
		if (!WaitUntilReadable(file.path.c_str(), remainingMs))
			continue;
		if (std::freopen(file.path.c_str(), "rb", file.fp) == nullptr)
			file.lost = true;
	}
	Sleeping = false;
	Unlock();
}

int PowerCallback(int /*unknown*/, int powerInfo, void * /*common*/)
{
	if ((powerInfo & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY)) != 0) {
		OnSuspending();
	} else if ((powerInfo & PSP_POWER_CB_RESUME_COMPLETE) != 0) {
		OnResumeComplete();
	}
	return 0;
}

int PowerCallbackThread(SceSize /*args*/, void * /*argp*/)
{
	const SceUID callbackId = sceKernelCreateCallback("DevilutionX Power", PowerCallback, nullptr);
	if (callbackId < 0)
		return 0;
	if (scePowerRegisterCallback(-1, callbackId) < 0) {
		sceKernelDeleteCallback(callbackId);
		return 0;
	}
	// Sleep forever, processing callbacks.
	sceKernelSleepThreadCB();
	return 0;
}

} // namespace

void InitPowerCallbacks()
{
	if (StateLock >= 0)
		return;

	StateLock = sceKernelCreateSema("DevilutionX IO", 0, 1, 1, nullptr);
	if (StateLock < 0)
		return;

	// Higher priority (lower number) than the main thread so that callbacks
	// are handled promptly.
	const SceUID threadId = sceKernelCreateThread("DevilutionX Power", PowerCallbackThread, 0x11, 0x4000, 0, nullptr);
	if (threadId >= 0)
		sceKernelStartThread(threadId, 0, nullptr);
}

void RegisterReopenableFile(std::FILE *fp, const char *path)
{
	if (StateLock < 0)
		return;
	Lock();
	Files.push_back(ReopenableFile { fp, path, false });
	Unlock();
}

bool UnregisterReopenableFile(std::FILE *fp)
{
	if (StateLock < 0)
		return true;
	bool valid = true;
	Lock();
	const auto it = std::find_if(Files.begin(), Files.end(), [fp](const ReopenableFile &file) { return file.fp == fp; });
	if (it != Files.end()) {
		valid = !it->lost;
		Files.erase(it);
	}
	Unlock();
	return valid;
}

FileIoScope::FileIoScope()
    : sleepCount_(0)
{
	if (StateLock < 0)
		return;
	for (int waitedMs = 0;; waitedMs += PollIntervalMs) {
		Lock();
		if (Sleeping && waitedMs >= MaxReadWaitMs)
			Sleeping = false;
		if (!Sleeping) {
			++ActiveIo;
			sleepCount_ = SleepCount;
			Unlock();
			return;
		}
		Unlock();
		DelayMs(PollIntervalMs);
	}
}

FileIoScope::~FileIoScope()
{
	if (StateLock < 0)
		return;
	Lock();
	--ActiveIo;
	Unlock();
}

bool FileIoScope::SleptDuringIo() const
{
	if (StateLock < 0)
		return false;
	Lock();
	const bool slept = SleepCount != sleepCount_;
	Unlock();
	return slept;
}

PowerLockGuard::PowerLockGuard()
    : locked_(scePowerLock(0) >= 0)
{
}

PowerLockGuard::~PowerLockGuard()
{
	if (locked_)
		scePowerUnlock(0);
}

PowerLockGuard::PowerLockGuard(PowerLockGuard &&other) noexcept
    : locked_(other.locked_)
{
	other.locked_ = false;
}

PowerLockGuard &PowerLockGuard::operator=(PowerLockGuard &&other) noexcept
{
	if (this != &other) {
		if (locked_)
			scePowerUnlock(0);
		locked_ = other.locked_;
		other.locked_ = false;
	}
	return *this;
}

} // namespace devilution::psp
