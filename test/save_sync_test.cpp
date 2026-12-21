#include "save_sync/snapshot.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace devilution::save_sync {
namespace {

namespace fs = std::filesystem;

class MemoryBackend : public Backend {
public:
	void ObservePhase()
	{
		if (progress != nullptr)
			observedPhases.push_back(progress->load());
	}

	Status Lock() override
	{
		ObservePhase();
		if (failure != Status::Success)
			return failure;
		if (locked)
			return Status::Locked;
		locked = true;
		return Status::Success;
	}

	bool Unlock() override
	{
		ObservePhase();
		if (interruptUnlock)
			return false;
		locked = false;
		return true;
	}

	bool List(std::vector<std::string> &names) override
	{
		for (const auto &[name, data] : committed)
			names.push_back(name);
		return true;
	}

	bool SnapshotAvailable(const std::string &name, std::optional<size_t> expectedSize) override
	{
		const auto it = committed.find(name);
		return it != committed.end() && !it->second.empty() && it->second.size() <= MaxSnapshotSize
		    && (!expectedSize || it->second.size() == *expectedSize);
	}

	bool Read(const std::string &name, std::string &bytes, std::optional<std::time_t> *modified = nullptr) override
	{
		ObservePhase();
		++readCount;
		if (modified != nullptr)
			*modified = modificationTime;
		const auto it = committed.find(name);
		if (it == committed.end())
			return false;
		bytes = it->second;
		if (interruptRead) {
			bytes.resize(bytes.size() / 2);
			return false;
		}
		if (corruptRead)
			bytes.back() ^= 1;
		return true;
	}

	bool Publish(const std::string &name, std::string_view bytes) override
	{
		ObservePhase();
		if (interruptWrite) {
			temporary = std::string(bytes.substr(0, bytes.size() / 2));
			return false;
		}
		return committed.emplace(name, bytes).second;
	}

	bool RemoveSnapshot(const std::string &name) override
	{
		ObservePhase();
		EXPECT_TRUE(locked);
		EXPECT_TRUE(IsSnapshotName(name));
		if (interruptRemove)
			return false;
		return committed.erase(name) == 1;
	}

	std::map<std::string, std::string> committed;
	SyncProgress *progress = nullptr;
	std::vector<SyncPhase> observedPhases;
	std::string temporary;
	std::optional<std::time_t> modificationTime;
	size_t readCount = 0;
	Status failure = Status::Success;
	bool locked = false;
	bool interruptRead = false;
	bool interruptWrite = false;
	bool interruptRemove = false;
	bool interruptUnlock = false;
	bool corruptRead = false;
};

const Files FirstSave {
	{ "single_0.sv", "test warrior" },
	{ "multi_1.hsv", "test hellfire multiplayer character" },
	{ "stash.sv", "test stash items" },
};

TEST(SaveSync, AllowedNamesAreStrict)
{
	for (const std::string_view name : { "single_0.sv", "multi_98.hsv", "spawn_1.sv", "share_2.sv", "stash.hsv", "stash_spawn.sv" })
		EXPECT_TRUE(IsSaveName(name)) << name;
	for (const std::string_view name : { "../single_0.sv", "single_00.sv", "multi_99.sv", "multi_100.sv", "demo_0_reference_single_0.sv",
	         "single_0.tmp", "single_1.mod", "diablo.ini", "DIABDAT.MPQ", "credentials", "stash.sv.exe", "C:\\stash.sv" })
		EXPECT_FALSE(IsSaveName(name)) << name;
}

TEST(SaveSync, SnapshotRoundTripAndIntegrity)
{
	EXPECT_EQ(Hash("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	Files files = FirstSave;
	files["single_0.sv"] = std::string("bytes\0\n", 7);
	auto bytes = EncodeSnapshot(files);
	ASSERT_TRUE(bytes);
	EXPECT_EQ(DecodeSnapshot(*bytes), files);
	bytes->back() ^= 1;
	EXPECT_FALSE(DecodeSnapshot(*bytes));
	EXPECT_FALSE(DecodeSnapshot("DVL-SFTP-SNAPSHOT-1\n../bad 1 invalid\nx"));
}

TEST(SaveSync, InitialUploadThenDownloadOnAnotherDevice)
{
	MemoryBackend backend;
	const auto upload = Synchronize(backend, FirstSave, {}, true, true);
	ASSERT_EQ(upload.status, Status::Success);
	ASSERT_TRUE(upload.baseline);
	EXPECT_EQ(backend.committed.size(), 1);
	const auto download = Synchronize(backend, {}, {}, true, true);
	ASSERT_EQ(download.status, Status::Success);
	ASSERT_TRUE(download.download);
	EXPECT_EQ(*download.download, FirstSave);
	EXPECT_EQ(download.baseline->generation, upload.baseline->generation);
	EXPECT_EQ(Synchronize(backend, FirstSave, upload.baseline, true, true).status, Status::NoChanges);
}

TEST(SaveSync, GenerationCounterContinuesPastFourDigits)
{
	MemoryBackend backend;
	const auto payload = EncodeSnapshot(FirstSave);
	ASSERT_TRUE(payload);
	const std::string name = "snapshot-0000000000009999-" + Hash(*payload);
	backend.committed.emplace(name, *payload);
	const auto initial = Synchronize(backend, {}, {}, false, true);
	ASSERT_EQ(initial.status, Status::Success);
	ASSERT_TRUE(initial.baseline);
	Files changed = FirstSave;
	changed["stash.sv"] = "updated stash";
	const auto uploaded = Synchronize(backend, changed, initial.baseline, true, false);
	ASSERT_EQ(uploaded.status, Status::Success);
	ASSERT_TRUE(uploaded.baseline);
	EXPECT_TRUE(uploaded.baseline->generation.starts_with("snapshot-0000000000010000-"));
	EXPECT_EQ(Synchronize(backend, {}, {}, false, true).download, changed);
}

TEST(SaveSync, ExhaustedGenerationCounterNeverWrapsOrOverwrites)
{
	MemoryBackend backend;
	const auto payload = EncodeSnapshot(FirstSave);
	ASSERT_TRUE(payload);
	const std::string name = "snapshot-9999999999999999-" + Hash(*payload);
	backend.committed.emplace(name, *payload);
	const auto initial = Synchronize(backend, {}, {}, false, true);
	ASSERT_EQ(initial.status, Status::Success);
	ASSERT_TRUE(initial.baseline);
	Files changed = FirstSave;
	changed["stash.sv"] = "updated stash";
	EXPECT_EQ(Synchronize(backend, changed, initial.baseline, true, false).status, Status::LocalError);
	EXPECT_EQ(backend.committed.size(), 1);
	EXPECT_EQ(backend.committed.at(name), *payload);
	EXPECT_FALSE(backend.locked);
	EXPECT_EQ(Synchronize(backend, FirstSave, initial.baseline, true, true).status, Status::NoChanges);
}

TEST(SaveSync, PreviouslyVerifiedGenerationAvoidsRedundantTransfers)
{
	MemoryBackend backend;
	const auto initial = Synchronize(backend, FirstSave, {}, true, true);
	ASSERT_TRUE(initial.baseline);
	EXPECT_EQ(backend.readCount, 0);
	EXPECT_EQ(Synchronize(backend, FirstSave, initial.baseline, true, true).status, Status::NoChanges);
	EXPECT_EQ(backend.readCount, 0);
	// An unchanged local copy must reject an obviously truncated remote file.
	const auto original = backend.committed.at(initial.baseline->generation);
	backend.committed[initial.baseline->generation].pop_back();
	const auto truncated = Synchronize(backend, FirstSave, initial.baseline, true, true);
	EXPECT_EQ(truncated.status, Status::IntegrityError);
	EXPECT_FALSE(truncated.download);
	EXPECT_EQ(backend.readCount, 0);
	backend.committed[initial.baseline->generation] = original;
	Files changed = FirstSave;
	changed["stash.sv"] = "new stash";
	const auto uploaded = Synchronize(backend, changed, initial.baseline, true, true);
	ASSERT_EQ(uploaded.status, Status::Success);
	EXPECT_EQ(backend.readCount, 0);
	// A different generation still requires a fully verified download.
	const auto download = Synchronize(backend, FirstSave, initial.baseline, false, true);
	EXPECT_EQ(download.status, Status::Success);
	EXPECT_EQ(download.download, changed);
	EXPECT_EQ(backend.readCount, 1);
	// A same-name, same-size corruption must still be detected by any
	// device that needs the remote data for installation.
	ASSERT_TRUE(uploaded.baseline);
	backend.committed[uploaded.baseline->generation].back() ^= 1;
	const auto corrupt = Synchronize(backend, FirstSave, initial.baseline, false, true);
	EXPECT_EQ(corrupt.status, Status::IntegrityError);
	EXPECT_FALSE(corrupt.download);
	EXPECT_EQ(backend.readCount, 2);
}

TEST(SaveSync, ProgressReportsActualTransferAndCleanupPhases)
{
	MemoryBackend backend;
	SyncProgress progress { SyncPhase::Connecting };
	backend.progress = &progress;
	const auto initial = Synchronize(backend, FirstSave, {}, true, true, 2, std::nullopt, &progress);
	ASSERT_TRUE(initial.baseline);
	EXPECT_EQ(backend.observedPhases, (std::vector { SyncPhase::Checking, SyncPhase::Uploading, SyncPhase::Finishing }));
	backend.observedPhases.clear();
	EXPECT_EQ(Synchronize(backend, FirstSave, initial.baseline, true, true, 2, std::nullopt, &progress).status, Status::NoChanges);
	EXPECT_EQ(backend.observedPhases, (std::vector { SyncPhase::Checking, SyncPhase::Finishing }));
	backend.observedPhases.clear();
	EXPECT_EQ(Synchronize(backend, {}, {}, false, true, 2, std::nullopt, &progress).download, FirstSave);
	EXPECT_EQ(backend.observedPhases, (std::vector { SyncPhase::Checking, SyncPhase::Downloading, SyncPhase::Finishing }));
	Files changed = FirstSave;
	changed["stash.sv"] = "second stash";
	const auto second = Synchronize(backend, changed, initial.baseline, true, true, 2, std::nullopt, &progress);
	ASSERT_TRUE(second.baseline);
	backend.observedPhases.clear();
	changed["stash.sv"] = "third stash";
	const auto third = Synchronize(backend, changed, second.baseline, true, true, 2, std::nullopt, &progress);
	ASSERT_EQ(third.status, Status::Success);
	EXPECT_FALSE(third.cleanupIncomplete);
	// Pruning verifies the second and first snapshots, then removes the first.
	EXPECT_EQ(backend.observedPhases, (std::vector { SyncPhase::Checking, SyncPhase::Uploading, SyncPhase::CleaningBackups, SyncPhase::CleaningBackups, SyncPhase::CleaningBackups, SyncPhase::Finishing }));
}

TEST(SaveSync, OfflineChangesAndSharedStashAreOneGeneration)
{
	MemoryBackend backend;
	const auto initial = Synchronize(backend, FirstSave, {}, true, true);
	ASSERT_TRUE(initial.baseline);
	Files changed = FirstSave;
	changed["single_0.sv"] = "hero acquired an item";
	changed["stash.sv"] = "item removed from stash";
	backend.failure = Status::ServerError;
	EXPECT_EQ(Synchronize(backend, changed, initial.baseline, true, false).status, Status::ServerError);
	EXPECT_EQ(backend.committed.size(), 1);
	backend.failure = Status::Success;
	const auto uploaded = Synchronize(backend, changed, initial.baseline, true, false);
	ASSERT_EQ(uploaded.status, Status::Success);
	EXPECT_EQ(backend.committed.size(), 2);
	const auto download = Synchronize(backend, FirstSave, initial.baseline, true, true);
	ASSERT_TRUE(download.download);
	EXPECT_EQ(*download.download, changed);
}

TEST(SaveSync, RemoteOnlyChangeCannotBeOverwrittenByUploadOnly)
{
	MemoryBackend backend;
	const auto initial = Synchronize(backend, FirstSave, {}, true, true);
	Files changed = FirstSave;
	changed["stash.sv"] = "new stash";
	ASSERT_EQ(Synchronize(backend, changed, initial.baseline, true, true).status, Status::Success);
	const auto result = Synchronize(backend, FirstSave, initial.baseline, true, false);
	EXPECT_EQ(result.status, Status::Pending);
	EXPECT_FALSE(result.baseline);
	EXPECT_EQ(backend.committed.size(), 2);
}

TEST(SaveSync, ConflictingDeviceChangesDoNotMergeEvenWhenDisjoint)
{
	MemoryBackend backend;
	const auto initial = Synchronize(backend, FirstSave, {}, true, true);
	Files a = FirstSave;
	Files b = FirstSave;
	a["single_0.sv"] = "device A";
	b["stash.sv"] = "device B";
	ASSERT_EQ(Synchronize(backend, a, initial.baseline, true, true).status, Status::Success);
	const auto conflict = Synchronize(backend, b, initial.baseline, true, true);
	EXPECT_EQ(conflict.status, Status::Conflict);
	EXPECT_FALSE(conflict.download);
	EXPECT_FALSE(conflict.baseline);
	EXPECT_EQ(backend.committed.size(), 2);
	EXPECT_EQ(Synchronize(backend, b, {}, true, true).status, Status::Conflict);
}

TEST(SaveSync, ExplicitConflictChoiceIsBoundToServerGeneration)
{
	MemoryBackend backend;
	const auto initial = Synchronize(backend, FirstSave, {}, true, true);
	ASSERT_TRUE(initial.baseline);
	Files server = FirstSave;
	server["stash.sv"] = "server stash";
	const auto second = Synchronize(backend, server, initial.baseline, true, true);
	ASSERT_TRUE(second.baseline);
	Files phone = FirstSave;
	phone["single_0.sv"] = "phone warrior";
	phone["single_1.sv"] = "phone-only character";
	backend.modificationTime = 1700000000;
	const auto conflict = Synchronize(backend, phone, initial.baseline, true, true);
	ASSERT_EQ(conflict.status, Status::Conflict);
	ASSERT_TRUE(conflict.conflict);
	EXPECT_EQ(conflict.conflict->remote, server);
	EXPECT_EQ(conflict.conflict->modified, backend.modificationTime);
	// Missing timestamps are not errors and do not resolve conflicts.
	backend.modificationTime.reset();
	const auto noTime = Synchronize(backend, phone, initial.baseline, true, true);
	ASSERT_EQ(noTime.status, Status::Conflict);
	ASSERT_TRUE(noTime.conflict);
	EXPECT_FALSE(noTime.conflict->modified);
	const ConflictResolution useServer { conflict.conflict->generation, ConflictChoice::KeepServer };
	const auto chosen = Synchronize(backend, phone, initial.baseline, true, true, 2, useServer);
	ASSERT_EQ(chosen.status, Status::Success);
	EXPECT_EQ(chosen.download, server);
	EXPECT_EQ(backend.committed.size(), 2);
	server["stash.sv"] = "newer server change";
	const auto third = Synchronize(backend, server, second.baseline, true, true, 0);
	ASSERT_TRUE(third.baseline);
	const auto stale = Synchronize(backend, phone, initial.baseline, true, true, 2, useServer);
	EXPECT_EQ(stale.status, Status::Conflict);
	EXPECT_FALSE(stale.download);
	EXPECT_EQ(backend.committed.size(), 3);
	const ConflictResolution keepPhone { third.baseline->generation, ConflictChoice::KeepLocal };
	const auto resolved = Synchronize(backend, phone, initial.baseline, true, true, 2, keepPhone);
	ASSERT_EQ(resolved.status, Status::Success);
	ASSERT_TRUE(resolved.baseline);
	// Retain the previous generations on explicit resolution, even at limit 2.
	EXPECT_EQ(backend.committed.size(), 4);
	EXPECT_EQ(Synchronize(backend, phone, resolved.baseline, false, true).status, Status::NoChanges);
}

TEST(SaveSync, DeletionIsAlwaysProtected)
{
	MemoryBackend backend;
	const auto initial = Synchronize(backend, FirstSave, {}, true, true);
	Files removed = FirstSave;
	removed.erase("single_0.sv");
	EXPECT_EQ(Synchronize(backend, removed, initial.baseline, true, true).status, Status::Conflict);
	EXPECT_EQ(backend.committed.size(), 1);
	backend.committed.clear();
	EXPECT_EQ(Synchronize(backend, FirstSave, initial.baseline, true, true).status, Status::Conflict);
}

TEST(SaveSync, MissingServerRequiresExplicitRestoreAndContinuesGeneration)
{
	MemoryBackend backend;
	const auto first = Synchronize(backend, FirstSave, {}, true, true);
	ASSERT_TRUE(first.baseline);
	Files secondFiles = FirstSave;
	secondFiles["stash.sv"] = "second stash";
	const auto second = Synchronize(backend, secondFiles, first.baseline, true, true);
	ASSERT_TRUE(second.baseline);
	backend.committed.clear();
	backend.committed["unrelated.txt"] = "untouched";

	Files latestLocal = secondFiles;
	latestLocal["single_0.sv"] = "offline progress";
	const auto missing = Synchronize(backend, latestLocal, second.baseline, true, true);
	ASSERT_EQ(missing.status, Status::Conflict);
	ASSERT_TRUE(missing.conflict);
	EXPECT_TRUE(missing.conflict->generation.empty());
	EXPECT_TRUE(missing.conflict->remote.empty());
	EXPECT_FALSE(missing.download);
	EXPECT_FALSE(missing.baseline);
	EXPECT_EQ(backend.committed.size(), 1);

	const ConflictResolution restore { missing.conflict->generation, ConflictChoice::RestoreServer };
	EXPECT_EQ(Synchronize(backend, latestLocal, second.baseline, false, true, 2, restore).status, Status::ConfigurationError);
	EXPECT_EQ(backend.committed.size(), 1);
	// An interrupted recovery must not publish a baseline or change the server.
	backend.interruptWrite = true;
	const auto interrupted = Synchronize(backend, latestLocal, second.baseline, true, true, 2, restore);
	EXPECT_EQ(interrupted.status, Status::ServerError);
	EXPECT_FALSE(interrupted.baseline);
	EXPECT_EQ(backend.committed.size(), 1);
	backend.interruptWrite = false;

	const auto restored = Synchronize(backend, latestLocal, second.baseline, true, true, 2, restore);
	ASSERT_EQ(restored.status, Status::Success);
	ASSERT_TRUE(restored.baseline);
	EXPECT_TRUE(restored.baseline->generation.starts_with("snapshot-0000000000000003-"));
	EXPECT_FALSE(restored.download);
	EXPECT_EQ(backend.committed.size(), 2);
	EXPECT_EQ(backend.committed.at("unrelated.txt"), "untouched");
	// A second device sharing the previous baseline can receive the restored set.
	const auto download = Synchronize(backend, secondFiles, second.baseline, false, true);
	ASSERT_EQ(download.status, Status::Success);
	EXPECT_EQ(download.download, latestLocal);
	Files otherOffline = secondFiles;
	otherOffline["stash.sv"] = "another device's stash";
	EXPECT_EQ(Synchronize(backend, otherOffline, second.baseline, true, true).status, Status::Conflict);
}

TEST(SaveSync, RestoreServerRejectsStaleConfirmationAndInvalidSnapshots)
{
	MemoryBackend backend;
	const auto initial = Synchronize(backend, FirstSave, {}, true, true);
	ASSERT_TRUE(initial.baseline);
	backend.committed.clear();
	const auto missing = Synchronize(backend, FirstSave, initial.baseline, true, true);
	ASSERT_TRUE(missing.conflict);
	const ConflictResolution restore { missing.conflict->generation, ConflictChoice::RestoreServer };
	const auto noLocal = Synchronize(backend, {}, initial.baseline, true, true);
	EXPECT_EQ(noLocal.status, Status::Conflict);
	EXPECT_FALSE(noLocal.conflict);
	EXPECT_EQ(Synchronize(backend, {}, initial.baseline, true, true, 2, restore).status, Status::Conflict);
	EXPECT_EQ(Synchronize(backend, FirstSave, {}, true, true, 2, restore).status, Status::Conflict);
	EXPECT_TRUE(backend.committed.empty());

	backend.committed["snapshot-invalid"] = "not a snapshot";
	EXPECT_EQ(Synchronize(backend, FirstSave, initial.baseline, true, true, 2, restore).status, Status::IntegrityError);
	EXPECT_EQ(backend.committed.size(), 1);
	backend.committed.clear();

	// Another device uploads while the dialog is open. Do not publish a
	// second version, even if there is a valid explicit restore choice.
	Files other = FirstSave;
	other["stash.sv"] = "new server stash";
	const auto repopulated = Synchronize(backend, other, {}, true, true);
	ASSERT_TRUE(repopulated.baseline);
	const auto serverBefore = backend.committed;
	const auto stale = Synchronize(backend, FirstSave, initial.baseline, true, true, 2, restore);
	EXPECT_EQ(stale.status, Status::Conflict);
	EXPECT_FALSE(stale.download);
	EXPECT_FALSE(stale.baseline);
	EXPECT_EQ(backend.committed, serverBefore);
}

TEST(SaveSync, FailedTransferNeverPublishesOrInstalls)
{
	MemoryBackend backend;
	const auto initial = Synchronize(backend, FirstSave, {}, true, true);
	Files changed = FirstSave;
	changed["stash.sv"] = "changed";
	backend.interruptWrite = true;
	EXPECT_EQ(Synchronize(backend, changed, initial.baseline, true, true).status, Status::ServerError);
	EXPECT_FALSE(backend.temporary.empty());
	EXPECT_EQ(backend.committed.size(), 1);
	EXPECT_FALSE(backend.locked);
	backend.interruptWrite = false;
	backend.interruptRead = true;
	auto result = Synchronize(backend, {}, {}, true, true);
	EXPECT_EQ(result.status, Status::ServerError);
	EXPECT_FALSE(result.download);
	backend.interruptRead = false;
	backend.corruptRead = true;
	result = Synchronize(backend, {}, {}, true, true);
	EXPECT_EQ(result.status, Status::IntegrityError);
	EXPECT_FALSE(result.download);
}

TEST(SaveSync, RetentionKeepsNewestAndDetectsOfflineConflicts)
{
	MemoryBackend backend;
	backend.committed["unrelated.txt"] = "untouched";
	const auto first = Synchronize(backend, FirstSave, {}, true, true, 2);
	ASSERT_EQ(first.status, Status::Success);
	ASSERT_TRUE(first.baseline);

	Files secondFiles = FirstSave;
	secondFiles["stash.sv"] = "second stash";
	const auto second = Synchronize(backend, secondFiles, first.baseline, true, true, 2);
	ASSERT_EQ(second.status, Status::Success);
	ASSERT_TRUE(second.baseline);

	Files thirdFiles = secondFiles;
	thirdFiles["single_0.sv"] = "third hero";
	const auto third = Synchronize(backend, thirdFiles, second.baseline, true, true, 2);
	ASSERT_EQ(third.status, Status::Success);
	ASSERT_TRUE(third.baseline);
	EXPECT_FALSE(third.cleanupIncomplete);
	EXPECT_EQ(backend.committed.size(), 3); // Two generations and unrelated.txt.
	EXPECT_EQ(backend.committed.count(first.baseline->generation), 0);
	EXPECT_EQ(backend.committed.count(second.baseline->generation), 1);
	EXPECT_EQ(backend.committed.count(third.baseline->generation), 1);
	EXPECT_EQ(backend.committed.at("unrelated.txt"), "untouched");

	// The offline device has its original baseline hashes even when
	// that server generation is no longer retained.
	const auto download = Synchronize(backend, FirstSave, first.baseline, false, true, 2);
	ASSERT_EQ(download.status, Status::Success);
	EXPECT_EQ(download.download, thirdFiles);
	Files offline = FirstSave;
	offline["single_0.sv"] = "different offline hero";
	EXPECT_EQ(Synchronize(backend, offline, first.baseline, true, true, 2).status, Status::Conflict);
	EXPECT_EQ(backend.committed.size(), 3);
}

TEST(SaveSync, RetentionRunsOnlyAfterVerifiedSuccessfulSync)
{
	MemoryBackend backend;
	const auto first = Synchronize(backend, FirstSave, {}, true, true, 0);
	ASSERT_TRUE(first.baseline);
	Files secondFiles = FirstSave;
	secondFiles["stash.sv"] = "second stash";
	const auto second = Synchronize(backend, secondFiles, first.baseline, true, true, 0);
	ASSERT_TRUE(second.baseline);
	Files thirdFiles = secondFiles;
	thirdFiles["stash.sv"] = "third stash";
	const auto third = Synchronize(backend, thirdFiles, second.baseline, true, true, 0);
	ASSERT_TRUE(third.baseline);
	ASSERT_EQ(backend.committed.size(), 3); // Unlimited policy.
	Files fourthFiles = thirdFiles;
	fourthFiles["stash.sv"] = "fourth stash";
	backend.interruptWrite = true;
	EXPECT_EQ(Synchronize(backend, fourthFiles, third.baseline, true, true, 2).status, Status::ServerError);
	EXPECT_EQ(backend.committed.size(), 3);
	backend.interruptWrite = false;

	EXPECT_EQ(Synchronize(backend, fourthFiles, first.baseline, true, true, 2).status, Status::Conflict);
	EXPECT_EQ(backend.committed.size(), 3);
	EXPECT_EQ(Synchronize(backend, thirdFiles, third.baseline, false, true, 2).status, Status::NoChanges);
	EXPECT_EQ(backend.committed.size(), 3);
	const auto cleanup = Synchronize(backend, thirdFiles, third.baseline, true, true, 2);
	EXPECT_EQ(cleanup.status, Status::NoChanges);
	EXPECT_FALSE(cleanup.cleanupIncomplete);
	EXPECT_EQ(backend.committed.size(), 2);
	EXPECT_EQ(backend.committed.count(third.baseline->generation), 1);
}

TEST(SaveSync, RetentionCleanupFailureDoesNotLoseSuccessfulUpload)
{
	MemoryBackend backend;
	const auto first = Synchronize(backend, FirstSave, {}, true, true, 2);
	ASSERT_TRUE(first.baseline);
	Files secondFiles = FirstSave;
	secondFiles["stash.sv"] = "second stash";
	const auto second = Synchronize(backend, secondFiles, first.baseline, true, true, 2);
	ASSERT_TRUE(second.baseline);
	Files thirdFiles = secondFiles;
	thirdFiles["stash.sv"] = "third stash";
	backend.interruptRemove = true;
	const auto third = Synchronize(backend, thirdFiles, second.baseline, true, true, 2);
	EXPECT_EQ(third.status, Status::Success);
	ASSERT_TRUE(third.baseline);
	EXPECT_TRUE(third.cleanupIncomplete);
	EXPECT_EQ(backend.committed.size(), 3);
	EXPECT_EQ(backend.committed.count(third.baseline->generation), 1);

	backend.interruptRemove = false;
	const auto retry = Synchronize(backend, thirdFiles, third.baseline, true, true, 2);
	EXPECT_EQ(retry.status, Status::NoChanges);
	EXPECT_FALSE(retry.cleanupIncomplete);
	EXPECT_EQ(backend.committed.size(), 2);
}

TEST(SaveSync, RetentionPreservesHistoryOnIntegrityFailure)
{
	MemoryBackend backend;
	const auto first = Synchronize(backend, FirstSave, {}, true, true, 0);
	ASSERT_TRUE(first.baseline);
	Files secondFiles = FirstSave;
	secondFiles["stash.sv"] = "second stash";
	const auto second = Synchronize(backend, secondFiles, first.baseline, true, true, 0);
	ASSERT_TRUE(second.baseline);
	Files thirdFiles = secondFiles;
	thirdFiles["stash.sv"] = "third stash";
	const auto third = Synchronize(backend, thirdFiles, second.baseline, true, true, 0);
	ASSERT_TRUE(third.baseline);
	const auto savedSecond = backend.committed.at(second.baseline->generation);
	backend.committed[second.baseline->generation] = "corrupt recent backup";
	const auto recentFailure = Synchronize(backend, thirdFiles, third.baseline, true, true, 2);
	EXPECT_EQ(recentFailure.status, Status::NoChanges);
	EXPECT_TRUE(recentFailure.cleanupIncomplete);
	EXPECT_EQ(backend.committed.size(), 3);

	backend.committed[second.baseline->generation] = savedSecond;
	backend.committed[first.baseline->generation] = "corrupt old backup";
	const auto oldFailure = Synchronize(backend, thirdFiles, third.baseline, true, true, 2);
	EXPECT_EQ(oldFailure.status, Status::NoChanges);
	EXPECT_TRUE(oldFailure.cleanupIncomplete);
	EXPECT_EQ(backend.committed.size(), 3);
}

TEST(SaveSync, LockPreventsConcurrentWriters)
{
	MemoryBackend backend;
	backend.locked = true;
	EXPECT_EQ(Synchronize(backend, FirstSave, {}, true, true).status, Status::Locked);
	EXPECT_TRUE(backend.locked);
	EXPECT_TRUE(backend.committed.empty());
}

TEST(SaveSync, FailedUnlockPreservesPublishedBaseline)
{
	MemoryBackend backend;
	const auto initial = Synchronize(backend, FirstSave, {}, true, true);
	ASSERT_TRUE(initial.baseline);
	Files changed = FirstSave;
	changed["single_0.sv"] = "saved just before quitting";
	backend.interruptUnlock = true;
	const auto result = Synchronize(backend, changed, initial.baseline, true, false);
	ASSERT_EQ(result.status, Status::Success);
	ASSERT_TRUE(result.baseline);
	EXPECT_TRUE(result.lockReleaseIncomplete);
	EXPECT_TRUE(backend.locked);
	EXPECT_EQ(backend.committed.size(), 2);
	EXPECT_EQ(Synchronize(backend, changed, result.baseline, true, true).status, Status::Locked);
	// An administrator confirmed this lock is abandoned and recovered it.
	backend.interruptUnlock = false;
	backend.locked = false;
	changed["stash.sv"] = "a later local save";
	const auto retry = Synchronize(backend, changed, result.baseline, true, false);
	EXPECT_EQ(retry.status, Status::Success);
	EXPECT_FALSE(retry.lockReleaseIncomplete);
	EXPECT_FALSE(backend.locked);
	EXPECT_EQ(backend.committed.size(), 3);
}

TEST(SaveSync, BackendFailuresDoNotChangeLocalOrRemote)
{
	MemoryBackend backend;
	for (const auto failure : { Status::AuthenticationFailed, Status::HostKeyMismatch, Status::ServerError, Status::Cancelled }) {
		backend.failure = failure;
		const auto result = Synchronize(backend, FirstSave, {}, true, true);
		EXPECT_EQ(result.status, failure);
		EXPECT_FALSE(result.download);
		EXPECT_FALSE(result.baseline);
		EXPECT_TRUE(backend.committed.empty());
	}
}

class LocalSaveSyncTest : public testing::Test {
protected:
	void SetUp() override
	{
		const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
		const auto root = fs::temp_directory_path();
		for (int i = 0; i < 100; ++i) {
			const auto candidate = root / ("devilutionx-sftp-test-" + std::to_string(stamp) + "-" + std::to_string(i));
			std::error_code ec;
			if (fs::create_directory(candidate, ec)) {
				directory = candidate;
				return;
			}
		}
		FAIL() << "Unable to create isolated test directory";
	}

	void TearDown() override
	{
		if (!directory.empty()) {
			std::error_code ec;
			fs::remove_all(directory, ec);
		}
	}

	fs::path directory;
};

TEST_F(LocalSaveSyncTest, DownloadBacksUpOriginalAndPersistsBaseline)
{
	ASSERT_EQ(Install(directory, {}, FirstSave), Status::Success);
	EXPECT_EQ(ReadLocal(directory), FirstSave);
	Files changed = FirstSave;
	changed["stash.sv"] = "downloaded stash";
	ASSERT_EQ(Install(directory, FirstSave, changed), Status::Success);
	EXPECT_EQ(ReadLocal(directory), changed);
	bool found = false;
	for (const auto &entry : fs::directory_iterator(directory / ".sftp-sync" / "backups")) {
		if (ReadLocal(entry.path()) == FirstSave)
			found = true;
	}
	EXPECT_TRUE(found);
	const auto state = directory / ".sftp-sync" / "test.baseline";
	MemoryBackend backend;
	const auto result = Synchronize(backend, changed, {}, true, true);
	ASSERT_TRUE(result.baseline);
	ASSERT_TRUE(WriteBaseline(state, *result.baseline));
	std::optional<Baseline> loaded;
	ASSERT_TRUE(ReadBaseline(state, loaded));
	ASSERT_TRUE(loaded);
	EXPECT_EQ(loaded->generation, result.baseline->generation);
	EXPECT_EQ(loaded->hashes, result.baseline->hashes);
}

TEST_F(LocalSaveSyncTest, RestoreCompletePreviousSetFromBackup)
{
	ASSERT_EQ(Install(directory, {}, FirstSave), Status::Success);
	Files changed = FirstSave;
	changed["stash.sv"] = "new stash";
	changed["single_0.sv"] = "changed warrior";
	ASSERT_EQ(Install(directory, FirstSave, changed), Status::Success);
	std::optional<Files> restored;
	for (const auto &entry : fs::directory_iterator(directory / ".sftp-sync" / "backups")) {
		auto backup = ReadLocal(entry.path());
		if (backup == FirstSave) {
			restored = std::move(backup);
			break;
		}
	}
	ASSERT_TRUE(restored);
	ASSERT_EQ(Install(directory, changed, *restored), Status::Success);
	EXPECT_EQ(ReadLocal(directory), FirstSave);
}

TEST_F(LocalSaveSyncTest, LocalChangeSinceCaptureAndRecoveryMarkerPreventInstall)
{
	ASSERT_EQ(Install(directory, {}, FirstSave), Status::Success);
	std::ofstream(directory / "stash.sv", std::ios::binary | std::ios::trunc) << "local changes";
	const auto before = ReadLocal(directory);
	ASSERT_TRUE(before);
	EXPECT_EQ(Install(directory, FirstSave, FirstSave), Status::Conflict);
	EXPECT_EQ(ReadLocal(directory), before);
	ASSERT_TRUE(fs::create_directory(directory / ".sftp-sync" / "transaction"));
	EXPECT_TRUE(RecoveryRequired(directory));
	EXPECT_EQ(Install(directory, *before, FirstSave), Status::RecoveryRequired);
	EXPECT_EQ(ReadLocal(directory), before);
}

TEST_F(LocalSaveSyncTest, NonSaveFilesAreIgnoredAndNeverDeleted)
{
	std::ofstream(directory / "diablo.ini") << "test settings";
	std::ofstream(directory / "DIABDAT.MPQ") << "test data";
	std::ofstream(directory / "single_0.tmp") << "unfinished local save";
	ASSERT_EQ(Install(directory, {}, FirstSave), Status::Success);
	EXPECT_EQ(ReadLocal(directory), FirstSave);
	EXPECT_TRUE(fs::exists(directory / "diablo.ini"));
	EXPECT_TRUE(fs::exists(directory / "DIABDAT.MPQ"));
	EXPECT_TRUE(fs::exists(directory / "single_0.tmp"));
}

TEST_F(LocalSaveSyncTest, ExplicitServerChoicePreservesBothSetsAndRemovesOnlyAbsentSave)
{
	ASSERT_EQ(Install(directory, {}, FirstSave), Status::Success);
	std::ofstream(directory / "diablo.ini") << "keep settings";
	Files server = FirstSave;
	server.erase("multi_1.hsv");
	server["stash.sv"] = "server version";
	EXPECT_EQ(ReadLocal(directory), FirstSave);
	EXPECT_EQ(Install(directory, FirstSave, server), Status::Conflict);
	ASSERT_EQ(Install(directory, FirstSave, server, nullptr, true), Status::Success);
	EXPECT_EQ(ReadLocal(directory), server);
	EXPECT_TRUE(fs::exists(directory / "diablo.ini"));
	const auto root = directory / ".sftp-sync" / "backups";
	size_t count = 0;
	bool found = false;
	for (const auto &entry : fs::directory_iterator(root)) {
		++count;
		if (fs::is_directory(entry.path() / "server")) {
			found = true;
			EXPECT_EQ(ReadLocal(entry.path()), FirstSave);
			EXPECT_EQ(ReadLocal(entry.path() / "server"), server);
		}
	}
	EXPECT_TRUE(found);
	EXPECT_EQ(count, 2); // Initial download plus one conflict-resolution backup.
}

TEST_F(LocalSaveSyncTest, LocalRetentionSharesThreeEventsBetweenDownloadsAndConflicts)
{
	ASSERT_EQ(Install(directory, {}, FirstSave), Status::Success);
	Files current = FirstSave;
	std::vector<Files> previous;
	for (int i = 0; i < 5; ++i) {
		previous.push_back(current);
		Files next = current;
		next["stash.sv"] = "stash version " + std::to_string(i);
		ASSERT_EQ(Install(directory, current, next), Status::Success);
		current = std::move(next);
	}
	const auto root = directory / ".sftp-sync" / "backups";
	size_t count = 0;
	for (const auto &entry : fs::directory_iterator(root)) {
		++count;
		const auto saved = ReadLocal(entry.path());
		EXPECT_TRUE(saved == previous[2] || saved == previous[3] || saved == previous[4]);
	}
	EXPECT_EQ(count, 3);
	Files remote = current;
	remote["single_0.sv"] = "remote conflicting hero";
	ASSERT_TRUE(BackupConflict(directory, current, remote));
	count = 0;
	bool found = false;
	for (const auto &entry : fs::directory_iterator(root)) {
		++count;
		const auto saved = ReadLocal(entry.path());
		EXPECT_TRUE(saved == previous[3] || saved == previous[4] || saved == current);
		if (fs::is_directory(entry.path() / "server")) {
			found = true;
			EXPECT_EQ(saved, current);
			EXPECT_EQ(ReadLocal(entry.path() / "server"), remote);
		}
	}
	EXPECT_TRUE(found);
	EXPECT_EQ(count, 3);
	EXPECT_EQ(ReadLocal(directory), current);
}

TEST_F(LocalSaveSyncTest, LocalRetentionNeverRemovesUnmanagedOrRecoveryBackups)
{
	ASSERT_EQ(Install(directory, {}, FirstSave), Status::Success);
	const auto root = directory / ".sftp-sync" / "backups";
	const auto legacy = root / "1-0";
	ASSERT_TRUE(fs::create_directory(legacy));
	std::ofstream(legacy / "single_0.sv") << "legacy save";
	// A previously managed directory with unexpected content is no longer
	// safe to remove automatically, even if its completion marker remains.
	fs::path altered;
	for (const auto &entry : fs::directory_iterator(root)) {
		if (fs::exists(entry.path() / ".complete"))
			altered = entry.path();
	}
	ASSERT_FALSE(altered.empty());
	std::ofstream(altered / "notes.txt") << "user data";
	ASSERT_TRUE(BackupConflict(directory, FirstSave, FirstSave));
	fs::path modifiedBackup;
	for (const auto &entry : fs::directory_iterator(root)) {
		if (fs::exists(entry.path() / "server"))
			modifiedBackup = entry.path();
	}
	ASSERT_FALSE(modifiedBackup.empty());
	std::ofstream(modifiedBackup / "single_0.sv", std::ios::binary | std::ios::trunc) << "modified backup";
	Files current = FirstSave;
	for (int i = 0; i < 5; ++i) {
		Files next = current;
		next["stash.sv"] = "test " + std::to_string(i);
		ASSERT_EQ(Install(directory, current, next), Status::Success);
		current = std::move(next);
	}
	EXPECT_TRUE(fs::exists(legacy / "single_0.sv"));
	EXPECT_TRUE(fs::exists(altered / "notes.txt"));
	EXPECT_TRUE(fs::exists(modifiedBackup / "single_0.sv"));
	const auto transaction = directory / ".sftp-sync" / "transaction";
	ASSERT_TRUE(fs::create_directory(transaction));
	const auto before = ReadLocal(directory);
	EXPECT_FALSE(BackupConflict(directory, current, FirstSave));
	EXPECT_EQ(Install(directory, current, FirstSave), Status::RecoveryRequired);
	EXPECT_EQ(ReadLocal(directory), before);
	EXPECT_TRUE(fs::exists(legacy / "single_0.sv"));
	EXPECT_TRUE(fs::exists(altered / "notes.txt"));
	EXPECT_TRUE(fs::exists(modifiedBackup / "single_0.sv"));
}

TEST_F(LocalSaveSyncTest, ConflictDisplayUsesLatestRelevantLocalModification)
{
	using namespace std::chrono;
	ASSERT_EQ(Install(directory, {}, FirstSave), Status::Success);
	const auto fileNow = fs::file_time_type::clock::now();
	const auto expected = system_clock::to_time_t(system_clock::now() - hours(1));
	for (const auto &[name, data] : FirstSave)
		fs::last_write_time(directory / name, fileNow - hours(2));
	fs::last_write_time(directory / "stash.sv", fileNow - hours(1));
	std::ofstream(directory / "diablo.ini") << "not a save";
	const auto modified = LatestLocalModification(directory, FirstSave);
	ASSERT_TRUE(modified);
	EXPECT_GE(*modified, expected - 5);
	EXPECT_LE(*modified, expected + 5);
	EXPECT_FALSE(LatestLocalModification(directory, {}));
	Files missing = FirstSave;
	missing["single_1.sv"] = "not on disk";
	EXPECT_FALSE(LatestLocalModification(directory, missing));
}

} // namespace
} // namespace devilution::save_sync
