#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "save_sync/snapshot.hpp"

namespace devilution::save_sync {

struct Settings {
	bool enabled = false;
	bool autoDownload = true;
	bool autoUpload = true;
	std::string host;
	uint16_t port = 22;
	std::string username;
	std::string directory = "/";
	size_t serverGenerationLimit = DefaultServerGenerationLimit;
	std::string hostKey;    // SHA-256, 64 lowercase hex characters
	std::string password;   // session memory only; never serialized
	std::string privateKey; // optional local key file, password is its passphrase
};

// Stored pins use lowercase hexadecimal; the UI also accepts standard
// OpenSSH SHA256 fingerprints. The probe never authenticates.
std::optional<std::string> NormalizeHostKey(std::string_view fingerprint);
std::string DisplayHostKey(std::string_view fingerprint);

struct HostKeyResult {
	Status status;
	std::string fingerprint;
};

HostKeyResult ProbeHostKey(std::string host, uint16_t port, const std::atomic<bool> &cancel);
bool ValidSettings(const Settings &settings);
std::string EndpointId(const Settings &settings);

// The caller owns cancellation and performs all network work off the UI thread.
Result RunSftp(const Settings &settings, const Files &local, const std::optional<Baseline> &baseline,
    bool upload, bool download, bool testOnly, const std::atomic<bool> &cancel, const std::optional<ConflictResolution> &resolution = std::nullopt, SyncProgress *progress = nullptr);

// Only call after the player confirms that all other clients are closed.
Status RecoverSftpLock(const Settings &settings, std::string_view expectedIdentity, const std::atomic<bool> &cancel, SyncProgress *progress = nullptr);

} // namespace devilution::save_sync
