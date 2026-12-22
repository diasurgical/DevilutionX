#include "save_sync/sftp_backend.hpp"

#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include <gtest/gtest.h>

namespace devilution::save_sync {
namespace {

std::string Environment(const char *name)
{
	const char *value = std::getenv(name);
	return value != nullptr ? value : "";
}

TEST(SaveSyncSftp, HostKeyFingerprintFormats)
{
	const std::string hex = "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";
	const std::string display = "SHA256:AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8";
	EXPECT_EQ(DisplayHostKey(hex), display);
	EXPECT_EQ(NormalizeHostKey(display), hex);
	EXPECT_EQ(NormalizeHostKey(display + "="), hex);
	EXPECT_EQ(NormalizeHostKey(display.substr(7)), hex);
	EXPECT_EQ(NormalizeHostKey("000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F"), hex);
	EXPECT_FALSE(NormalizeHostKey(""));
	EXPECT_FALSE(NormalizeHostKey("SHA256:invalid"));
	EXPECT_FALSE(NormalizeHostKey(display.substr(0, display.size() - 1) + "9")); // Non-canonical padding bits.
	EXPECT_FALSE(NormalizeHostKey(std::string(64, 'z')));
	EXPECT_TRUE(DisplayHostKey("invalid").empty());
}

TEST(SaveSyncSftp, DefaultServerDirectory)
{
	Settings settings;
	EXPECT_EQ(settings.directory, "/");
	EXPECT_EQ(settings.serverGenerationLimit, DefaultServerGenerationLimit);
	EXPECT_TRUE(ValidServerGenerationLimit(settings.serverGenerationLimit));
	EXPECT_TRUE(ValidServerGenerationLimit(0));
	EXPECT_FALSE(ValidServerGenerationLimit(1));
	EXPECT_FALSE(ValidServerGenerationLimit(MaxServerGenerationLimit + 1));
	EXPECT_FALSE(settings.enabled);
	settings.host = "127.0.0.1";
	settings.username = "dvl-test";
	settings.hostKey = std::string(64, '0');
	EXPECT_TRUE(ValidSettings(settings));
	settings.directory.clear();
	EXPECT_FALSE(ValidSettings(settings));
}

TEST(SaveSyncSftp, HostKeyRequiredBeforeAuthentication)
{
	Settings settings;
	settings.host = "127.0.0.1";
	settings.username = "dvl-test";
	settings.password = "never-sent";
	settings.directory = "/devilutionx-sftp-test-not-used";
	std::atomic<bool> cancel { false };
	EXPECT_EQ(RunSftp(settings, {}, {}, false, false, true, cancel).status, Status::HostKeyRequired);
	EXPECT_EQ(RunSftp(settings, {}, {}, true, true, false, cancel).status, Status::HostKeyRequired);
	EXPECT_EQ(ProbeHostKey("", 22, cancel).status, Status::ConfigurationError);
	EXPECT_EQ(ProbeHostKey("127.0.0.1", 0, cancel).status, Status::ConfigurationError);
	cancel.store(true);
	EXPECT_EQ(ProbeHostKey("127.0.0.1", 2222, cancel).status, Status::Cancelled);
}

// Opt in explicitly. The directory must be newly created and empty, with a
// test-only username. Never configure a real player's server directory here.
TEST(SaveSyncSftp, DisposableLocalServer)
{
	if (Environment("DVL_SFTP_TEST_ALLOW_WRITE") != "yes")
		GTEST_SKIP() << "Set DVL_SFTP_TEST_ALLOW_WRITE=yes for a disposable local SFTP server";
	Settings settings;
	settings.host = Environment("DVL_SFTP_TEST_HOST");
	settings.username = Environment("DVL_SFTP_TEST_USER");
	settings.directory = Environment("DVL_SFTP_TEST_DIRECTORY");
	settings.hostKey = Environment("DVL_SFTP_TEST_HOST_KEY");
	settings.password = Environment("DVL_SFTP_TEST_PASSWORD");
	const std::string port = Environment("DVL_SFTP_TEST_PORT");
	unsigned int parsedPort = 0;
	const auto parsed = std::from_chars(port.data(), port.data() + port.size(), parsedPort);
	ASSERT_TRUE(parsed.ec == std::errc {} && parsed.ptr == port.data() + port.size() && parsedPort > 0 && parsedPort <= 65535);
	settings.port = static_cast<uint16_t>(parsedPort);
	// The integration suite never accesses an external server.
	ASSERT_TRUE(settings.host == "127.0.0.1" || settings.host == "::1" || settings.host == "localhost");
	ASSERT_TRUE(settings.username.starts_with("dvl-test"));
	const auto slash = settings.directory.find_last_of('/');
	ASSERT_TRUE(slash != std::string::npos && std::string_view(settings.directory).substr(slash + 1).starts_with("devilutionx-sftp-test-"));
	ASSERT_TRUE(ValidSettings(settings));
	ASSERT_FALSE(settings.password.empty());

	std::atomic<bool> cancel { false };
	// The discovery operation knows only the host and port, not the credentials.
	const auto probe = ProbeHostKey(settings.host, settings.port, cancel);
	ASSERT_EQ(probe.status, Status::Success);
	EXPECT_EQ(probe.fingerprint, settings.hostKey);
	EXPECT_EQ(NormalizeHostKey(DisplayHostKey(probe.fingerprint)), settings.hostKey);
	Settings untrusted = settings;
	untrusted.hostKey.clear();
	EXPECT_EQ(RunSftp(untrusted, {}, {}, false, false, true, cancel).status, Status::HostKeyRequired);
	// A second connection verifies the accepted pin before authentication.
	untrusted.hostKey = probe.fingerprint;
	ASSERT_EQ(RunSftp(untrusted, {}, {}, false, false, true, cancel).status, Status::Success);
	Settings wrongPin = settings;
	wrongPin.hostKey.front() = wrongPin.hostKey.front() == '0' ? '1' : '0';
	wrongPin.password = "wrong-and-must-not-be-sent";
	EXPECT_EQ(RunSftp(wrongPin, {}, {}, false, false, true, cancel).status, Status::HostKeyMismatch);
	Settings wrongPassword = settings;
	wrongPassword.password += "-invalid-test-password";
	EXPECT_EQ(RunSftp(wrongPassword, {}, {}, false, false, true, cancel).status, Status::AuthenticationFailed);
	// The disposable integration fixture can also provision a client key.
	const std::string privateKey = Environment("DVL_SFTP_TEST_PRIVATE_KEY");
	if (!privateKey.empty()) {
		Settings keySettings = settings;
		keySettings.privateKey = privateKey;
		keySettings.password.clear();
		EXPECT_EQ(RunSftp(keySettings, {}, {}, false, false, true, cancel).status, Status::Success);
		keySettings.privateKey += ".missing";
		EXPECT_EQ(RunSftp(keySettings, {}, {}, false, false, true, cancel).status, Status::AuthenticationFailed);
	}
	cancel.store(true);
	EXPECT_EQ(RunSftp(settings, {}, {}, false, false, true, cancel).status, Status::Cancelled);
	cancel.store(false);

	const auto empty = RunSftp(settings, {}, {}, false, true, false, cancel);
	ASSERT_EQ(empty.status, Status::NoChanges) << "Use a fresh empty test directory";
	ASSERT_TRUE(empty.baseline && empty.baseline->generation.empty());
	if (Environment("DVL_SFTP_TEST_LOCAL_DIRECTORY") == "yes") {
		const auto lock = std::filesystem::path(settings.directory) / "sync-lock";
		ASSERT_TRUE(std::filesystem::create_directory(lock));
		std::filesystem::permissions(lock, std::filesystem::perms::all, std::filesystem::perm_options::replace);
		std::ofstream(lock / "upload", std::ios::binary) << "legacy incomplete upload";
		// A second client must never remove an existing lock automatically.
		const auto legacy = RunSftp(settings, {}, {}, true, true, false, cancel);
		ASSERT_EQ(legacy.status, Status::Locked);
		ASSERT_FALSE(legacy.lockIdentity.empty());
		ASSERT_TRUE(std::filesystem::is_directory(lock));
		EXPECT_EQ(RecoverSftpLock(settings, "not-the-observed-lock", cancel), Status::Locked);
		EXPECT_TRUE(std::filesystem::exists(lock / "upload"));
		ASSERT_EQ(RecoverSftpLock(settings, legacy.lockIdentity, cancel), Status::Success);
		ASSERT_FALSE(std::filesystem::exists(lock));

		// Emulate an abruptly terminated newer client with an owned upload.
		ASSERT_TRUE(std::filesystem::create_directory(lock));
		std::filesystem::permissions(lock, std::filesystem::perms::all, std::filesystem::perm_options::replace);
		const auto ownerA = lock / ("owner-" + std::string(64, 'a'));
		const auto ownerB = lock / ("owner-" + std::string(64, 'b'));
		ASSERT_TRUE(std::filesystem::create_directory(ownerA));
		std::filesystem::permissions(ownerA, std::filesystem::perms::all, std::filesystem::perm_options::replace);
		std::ofstream(ownerA / "upload", std::ios::binary) << "incomplete disposable upload";
		const auto observed = RunSftp(settings, {}, {}, true, true, false, cancel);
		ASSERT_EQ(observed.status, Status::Locked);
		ASSERT_FALSE(observed.lockIdentity.empty());
		// Another owner appeared while the user was reading the dialog.
		std::filesystem::rename(ownerA, ownerB);
		EXPECT_EQ(RecoverSftpLock(settings, observed.lockIdentity, cancel), Status::Locked);
		ASSERT_TRUE(std::filesystem::exists(ownerB / "upload"));
		const auto currentLock = RunSftp(settings, {}, {}, true, true, false, cancel);
		ASSERT_EQ(currentLock.status, Status::Locked);
		ASSERT_FALSE(currentLock.lockIdentity.empty());
		EXPECT_NE(currentLock.lockIdentity, observed.lockIdentity);
		ASSERT_EQ(RecoverSftpLock(settings, currentLock.lockIdentity, cancel), Status::Success);
		ASSERT_FALSE(std::filesystem::exists(lock));
		ASSERT_EQ(RunSftp(settings, {}, {}, false, true, false, cancel).status, Status::NoChanges);

		// Cancel as soon as the server creates the lock, including the
		// window before the mkdir response has reached the client.
		const Files largeSave { { "single_0.sv", std::string(8 * 1024 * 1024, 'x') } };
		Result interrupted { Status::ServerError, {}, {} };
		std::atomic<bool> done { false };
		std::thread transfer([&] {
			interrupted = RunSftp(settings, largeSave, empty.baseline, true, false, false, cancel);
			done.store(true);
		});
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		bool sawLock = false;
		while (!done.load() && std::chrono::steady_clock::now() < deadline) {
			std::error_code ec;
			if (std::filesystem::is_directory(lock, ec)) {
				sawLock = true;
				break;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		cancel.store(true);
		transfer.join();
		cancel.store(false);
		ASSERT_TRUE(sawLock);
		EXPECT_EQ(interrupted.status, Status::Cancelled);
		EXPECT_FALSE(interrupted.lockReleaseIncomplete);
		ASSERT_FALSE(std::filesystem::exists(lock));
		ASSERT_EQ(RunSftp(settings, {}, {}, false, true, false, cancel).status, Status::NoChanges);
	}
	const Files files { { "single_0.sv", "disposable test hero" }, { "stash.sv", "disposable test stash" } };
	const auto upload = RunSftp(settings, files, empty.baseline, true, true, false, cancel);
	ASSERT_EQ(upload.status, Status::Success);
	ASSERT_TRUE(upload.baseline);
	if (Environment("DVL_SFTP_TEST_LOCAL_DIRECTORY") == "yes") {
		const std::filesystem::path directory(settings.directory);
		ASSERT_TRUE(std::filesystem::create_directory(directory / "sync-lock"));
		const auto blocked = RunSftp(settings, {}, {}, false, true, false, cancel);
		ASSERT_EQ(blocked.status, Status::Locked);
		ASSERT_FALSE(blocked.lockIdentity.empty());
		ASSERT_EQ(RecoverSftpLock(settings, blocked.lockIdentity, cancel), Status::Success);
		EXPECT_TRUE(std::filesystem::is_regular_file(directory / upload.baseline->generation));
	}
	const auto download = RunSftp(settings, {}, {}, true, true, false, cancel);
	ASSERT_EQ(download.status, Status::Success);
	ASSERT_TRUE(download.download);
	EXPECT_EQ(*download.download, files);

	Files changed = files;
	changed["single_0.sv"] = "disposable changed hero";
	const auto second = RunSftp(settings, changed, upload.baseline, true, true, false, cancel);
	ASSERT_EQ(second.status, Status::Success);
	ASSERT_TRUE(second.baseline);
	Files conflict = files;
	conflict["stash.sv"] = "disposable conflict";
	EXPECT_EQ(RunSftp(settings, conflict, upload.baseline, true, true, false, cancel).status, Status::Conflict);
	// Exercise the real SFTP deletion path under the exclusive lock.
	settings.serverGenerationLimit = 2;
	Files thirdFiles = changed;
	thirdFiles["stash.sv"] = "disposable third stash";
	const auto third = RunSftp(settings, thirdFiles, second.baseline, true, true, false, cancel);
	ASSERT_EQ(third.status, Status::Success);
	ASSERT_TRUE(third.baseline);
	EXPECT_FALSE(third.cleanupIncomplete);
	// The local container fixture can also verify the server's actual files.
	// External loopback fixtures need not expose their storage as a local path.
	if (Environment("DVL_SFTP_TEST_LOCAL_DIRECTORY") == "yes") {
		const std::filesystem::path directory(settings.directory);
		EXPECT_FALSE(std::filesystem::exists(directory / upload.baseline->generation));
		EXPECT_TRUE(std::filesystem::exists(directory / second.baseline->generation));
		EXPECT_TRUE(std::filesystem::exists(directory / third.baseline->generation));
	}
	const auto offline = RunSftp(settings, files, upload.baseline, false, true, false, cancel);
	ASSERT_EQ(offline.status, Status::Success);
	EXPECT_EQ(offline.download, thirdFiles);
	const auto finalConflict = RunSftp(settings, conflict, upload.baseline, true, true, false, cancel);
	ASSERT_EQ(finalConflict.status, Status::Conflict);
	ASSERT_TRUE(finalConflict.conflict);
	// OpenSSH supplies a modification time for the verified snapshot.
	EXPECT_TRUE(finalConflict.conflict->modified.has_value());
	const ConflictResolution useServer { finalConflict.conflict->generation, ConflictChoice::KeepServer };
	const auto resolved = RunSftp(settings, conflict, upload.baseline, true, true, false, cancel, useServer);
	ASSERT_EQ(resolved.status, Status::Success);
	EXPECT_EQ(resolved.download, thirdFiles);
	// Exercise pipelined transfers with a snapshot comparable in size to
	// an actual collection of saves. Verify exact content across devices.
	Files largeFiles = thirdFiles;
	largeFiles["single_0.sv"].resize(8 * 1024 * 1024);
	for (size_t i = 0; i < largeFiles["single_0.sv"].size(); ++i)
		largeFiles["single_0.sv"][i] = static_cast<char>((i / 32768 + i) % 251);
	const auto largeUpload = RunSftp(settings, largeFiles, third.baseline, true, true, false, cancel);
	ASSERT_EQ(largeUpload.status, Status::Success);
	ASSERT_TRUE(largeUpload.baseline);
	EXPECT_EQ(RunSftp(settings, largeFiles, largeUpload.baseline, true, true, false, cancel).status, Status::NoChanges);
	const auto largeDownload = RunSftp(settings, thirdFiles, third.baseline, false, true, false, cancel);
	ASSERT_EQ(largeDownload.status, Status::Success);
	EXPECT_TRUE(largeDownload.download && *largeDownload.download == largeFiles);
	if (Environment("DVL_SFTP_TEST_LOCAL_DIRECTORY") == "yes") {
		// Only remove the known disposable generations in the local fixture.
		const std::filesystem::path directory(settings.directory);
		ASSERT_TRUE(std::filesystem::remove(directory / third.baseline->generation));
		ASSERT_TRUE(std::filesystem::remove(directory / largeUpload.baseline->generation));
		Files restoredFiles = thirdFiles;
		restoredFiles["single_0.sv"] = "disposable restored hero";
		const auto missing = RunSftp(settings, restoredFiles, largeUpload.baseline, true, true, false, cancel);
		ASSERT_EQ(missing.status, Status::Conflict);
		ASSERT_TRUE(missing.conflict);
		EXPECT_TRUE(missing.conflict->generation.empty());
		EXPECT_FALSE(std::filesystem::exists(directory / largeUpload.baseline->generation));
		const ConflictResolution restore { missing.conflict->generation, ConflictChoice::RestoreServer };
		const auto restored = RunSftp(settings, restoredFiles, largeUpload.baseline, true, true, false, cancel, restore);
		ASSERT_EQ(restored.status, Status::Success);
		ASSERT_TRUE(restored.baseline);
		EXPECT_TRUE(restored.baseline->generation.starts_with("snapshot-0000000000000005-"));
		const auto secondDevice = RunSftp(settings, largeFiles, largeUpload.baseline, false, true, false, cancel);
		ASSERT_EQ(secondDevice.status, Status::Success);
		EXPECT_EQ(secondDevice.download, restoredFiles);
	}
	// Leave the retained disposable test generations for inspection.
}

} // namespace
} // namespace devilution::save_sync
