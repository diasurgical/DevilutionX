#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace devilution::save_sync {

using Files = std::map<std::string, std::string>;
using Hashes = std::map<std::string, std::string>;

constexpr size_t MaxFileSize = 64 * 1024 * 1024;
constexpr size_t MaxSnapshotSize = 256 * 1024 * 1024;
// The limit includes the current generation. Zero retains all generations.
constexpr size_t DefaultServerGenerationLimit = 10;
constexpr size_t MaxServerGenerationLimit = 100;

constexpr bool ValidServerGenerationLimit(size_t limit)
{
	return limit == 0 || (limit >= 2 && limit <= MaxServerGenerationLimit);
}

enum class Status {
	Success,
	NoChanges,
	Pending,
	Conflict,
	Cancelled,
	LocalError,
	ServerError,
	HostKeyRequired,
	HostKeyMismatch,
	AuthenticationFailed,
	ConfigurationError,
	Locked,
	IntegrityError,
	RecoveryRequired,
};

// Informational only: communicated from the worker to the UI without
// affecting synchronization decisions or introducing a dependency on the UI.
enum class SyncPhase {
	Connecting,
	TestingConnection,
	Checking,
	Downloading,
	Uploading,
	Verifying,
	CleaningBackups,
	RecoveringLock,
	Finishing,
};

using SyncProgress = std::atomic<SyncPhase>;

inline void ReportPhase(SyncProgress *progress, SyncPhase phase)
{
	if (progress != nullptr)
		progress->store(phase, std::memory_order_relaxed);
}

// Only stock Diablo, Hellfire and shareware save names, never arbitrary paths.
bool IsSaveName(std::string_view name);
bool IsSnapshotName(std::string_view name);
std::string Hash(std::string_view bytes);
Hashes FileHashes(const Files &files);
std::optional<std::string> EncodeSnapshot(const Files &files);
std::optional<Files> DecodeSnapshot(std::string_view bytes);
std::optional<Files> ReadLocal(const std::filesystem::path &directory);
// For display only. Missing timestamps never affect conflict detection.
std::optional<std::time_t> LatestLocalModification(const std::filesystem::path &directory, const Files &files);

struct Baseline {
	std::string generation;
	Hashes hashes;
};

enum class ConflictChoice { Cancel,
	KeepLocal,
	KeepServer,
	RestoreServer };

struct Conflict {
	// An empty generation with no remote files represents a previously
	// synchronized server whose entire snapshot collection is now missing.
	std::string generation;
	Files remote;
	std::optional<std::time_t> modified = std::nullopt;
};

struct ConflictResolution {
	std::string expectedGeneration;
	ConflictChoice choice;
};

struct Result {
	Status status;
	std::optional<Files> download;
	std::optional<Baseline> baseline;
	// Cleanup is best-effort; do not discard a successfully committed baseline.
	bool cleanupIncomplete = false;
	// An unsuccessful unlock must not discard a verified, committed upload.
	bool lockReleaseIncomplete = false;
	std::optional<Conflict> conflict = std::nullopt;
	// An explicitly recoverable lock observed on the pinned server.
	std::string lockIdentity = {};
};

// All names passed to the backend are generated internally, relative to a
// dedicated server directory. Publish must not replace an existing generation.
class Backend {
public:
	virtual ~Backend() = default;
	virtual Status Lock() = 0;
	virtual bool Unlock() = 0;
	virtual bool List(std::vector<std::string> &names) = 0;
	// Check the immutable snapshot's type/size without transferring its payload.
	virtual bool SnapshotAvailable(const std::string &name, std::optional<size_t> expectedSize = std::nullopt) = 0;
	virtual bool Read(const std::string &name, std::string &bytes, std::optional<std::time_t> *modified = nullptr) = 0;
	// Publish verifies the uploaded bytes before atomic rename and verifies
	// the final regular file and size before reporting success.
	virtual bool Publish(const std::string &name, std::string_view bytes) = 0;
	// Only called while locked, for a verified obsolete committed snapshot.
	virtual bool RemoveSnapshot(const std::string &name) = 0;
};

Result Synchronize(Backend &backend, const Files &local, const std::optional<Baseline> &baseline, bool upload, bool download,
    size_t serverGenerationLimit = DefaultServerGenerationLimit, const std::optional<ConflictResolution> &resolution = std::nullopt, SyncProgress *progress = nullptr);
bool ReadBaseline(const std::filesystem::path &path, std::optional<Baseline> &baseline);
bool WriteBaseline(const std::filesystem::path &path, const Baseline &baseline);
bool WriteStateFile(const std::filesystem::path &path, std::string_view bytes);

// Never called by the network thread. Checks that the complete local set has
// not changed since capture. The backup and recovery marker precede replacement.
using SaveValidator = bool (*)(const std::filesystem::path &path, std::string_view name);
Status Install(const std::filesystem::path &directory, const Files &original, const Files &download, SaveValidator validate = nullptr, bool allowRemoval = false);
// Archive both complete sets, without changing either active set.
bool BackupConflict(const std::filesystem::path &directory, const Files &local, const Files &remote);
bool RecoveryRequired(const std::filesystem::path &directory);

} // namespace devilution::save_sync
