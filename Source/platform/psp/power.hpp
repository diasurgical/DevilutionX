/**
 * @file platform/psp/power.hpp
 *
 * Sleep mode (suspend/resume) support for the PSP.
 *
 * File handles on the Memory Stick become invalid when the PSP sleeps. This
 * module registers a power callback that:
 *   - On suspend, stops new reads from starting and waits for reads already
 *     in progress to finish.
 *   - On resume, reopens every registered file in place (the FILE* pointers
 *     stay the same), then lets reads continue.
 */
#pragma once

#include <cstdint>
#include <cstdio>

namespace devilution::psp {

/** @brief Starts the power callback thread. Call once at startup. */
void InitPowerCallbacks();

/**
 * @brief Registers a read-only file to be reopened in place after the PSP wakes.
 *
 * Callers must always seek before reading because the file position is reset
 * on reopen.
 */
void RegisterReopenableFile(std::FILE *fp, const char *path);

/**
 * @brief Stops reopening a file.
 *
 * @return false if the file could not be reopened after a wake-up. The FILE*
 * has then already been released by the C library and must not be closed again.
 */
bool UnregisterReopenableFile(std::FILE *fp);

/**
 * @brief Marks a file read as in progress.
 *
 * While the PSP is asleep (or getting ready to sleep, or reopening files after
 * waking), the constructor blocks until the files are usable again.
 */
class FileIoScope {
public:
	FileIoScope();
	~FileIoScope();

	FileIoScope(const FileIoScope &) = delete;
	FileIoScope &operator=(const FileIoScope &) = delete;

	/** @brief Whether the PSP started to sleep while this scope was active. */
	[[nodiscard]] bool SleptDuringIo() const;

private:
	uint32_t sleepCount_;
};

/**
 * @brief Defers sleep while alive, e.g. during a save.
 *
 * If the power switch is used while locked, the PSP goes to sleep as soon as
 * the lock is released.
 */
class PowerLockGuard {
public:
	PowerLockGuard();
	~PowerLockGuard();

	PowerLockGuard(PowerLockGuard &&other) noexcept;
	PowerLockGuard &operator=(PowerLockGuard &&other) noexcept;

	PowerLockGuard(const PowerLockGuard &) = delete;
	PowerLockGuard &operator=(const PowerLockGuard &) = delete;

private:
	bool locked_;
};

} // namespace devilution::psp
