#include "save_sync/service.hpp"

#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <sstream>
#include <thread>

#include "DiabloUI/diabloui.h"
#include "DiabloUI/selok.h"
#include "engine/demomode.h"
#include "game_mode.hpp"
#include "headless_mode.hpp"
#include "mpq/mpq_reader.hpp"
#include "mpq/mpq_writer.hpp"
#include "save_sync/credentials.hpp"
#include "utils/language.h"
#include "utils/paths.h"

namespace devilution::save_sync {
namespace {

namespace fs = std::filesystem;

fs::path SaveDirectory()
{
	const std::string &path = paths::PrefPath();
	return path.empty() ? fs::path(".") : fs::path(std::u8string(path.begin(), path.end()));
}

fs::path StateDirectory()
{
	return SaveDirectory() / ".sftp-sync";
}

fs::path BaselinePath(const Settings &settings)
{
	return StateDirectory() / (EndpointId(settings) + ".baseline");
}

bool ValidateSave(const fs::path &path, std::string_view name)
{
	const auto utf8 = path.u8string();
	const std::string filename(utf8.begin(), utf8.end());
	auto archive = MpqArchive::Open(filename.c_str());
	if (!archive)
		return false;
	const auto readable = [&](std::string_view member) {
		const size_t size = archive->GetFileSize(member);
		if (size == 0 || size > MaxFileSize)
			return false;
		size_t length = 0;
		int32_t error = 0;
		const auto data = archive->ReadFile(member, length, error);
		return data != nullptr && error == 0 && length != 0;
	};
	if (name.starts_with("stash")) {
		const bool hasSingle = archive->HasFile("spstashitems");
		const bool hasMulti = archive->HasFile("mpstashitems");
		return (hasSingle || hasMulti) && (!hasSingle || readable("spstashitems")) && (!hasMulti || readable("mpstashitems"));
	}
	return readable("hero");
}

std::optional<Files> ReadGameSaves()
{
	const auto directory = SaveDirectory();
	auto files = ReadLocal(directory);
	if (files) {
		for (const auto &[name, bytes] : *files) {
			if (!ValidateSave(directory / name, name))
				return std::nullopt;
		}
	}
	return files;
}

struct State {
	Settings settings;
	std::thread worker;
	std::atomic<bool> cancel { false };
	std::atomic<bool> done { true };
	SyncProgress phase { SyncPhase::Connecting };
	Files original;
	std::optional<std::time_t> originalModified;
	std::optional<Files> pending;
	Result result { Status::NoChanges, {}, {} };
	Status lastStatus = Status::NoChanges;
	bool testOnly = false;
	bool probeOnly = false;
	bool captureConflict = false;
	bool resolving = false;
	struct ConflictDetails {
		Files local;
		Conflict server;
		std::optional<std::time_t> localModified;
	};
	std::optional<ConflictDetails> conflict;
	bool cleanupIncomplete = false;
	bool lockReleaseIncomplete = false;
	std::string lockIdentity;
	std::string discoveredHostKey;
	bool hasResult = false;
	std::string endpoint;
	std::string loadedEndpoint;

	~State()
	{
		cancel.store(true);
		if (worker.joinable())
			worker.join();
	}
};

State &GetState()
{
	static State state;
	static const bool loaded = [&] {
		std::ifstream in(StateDirectory() / "settings", std::ios::binary);
		Settings settings;
		unsigned int port = 22;
		if (in >> settings.enabled >> settings.autoDownload >> settings.autoUpload
		        >> std::quoted(settings.host) >> port >> std::quoted(settings.username)
		        >> std::quoted(settings.directory) >> std::quoted(settings.hostKey) >> std::quoted(settings.privateKey)
		    && port > 0 && port <= 65535) {
			settings.port = static_cast<uint16_t>(port);
			// Older settings files omit the retention field. Use the new
			// default, but never prune based on a malformed explicit limit.
			in >> std::ws;
			if (!in.eof()) {
				size_t limit = 0;
				settings.serverGenerationLimit = 0;
				if (in >> limit && ValidServerGenerationLimit(limit)) {
					in >> std::ws;
					if (in.eof())
						settings.serverGenerationLimit = limit;
				}
			}
			state.settings = std::move(settings);
		}
		state.loadedEndpoint = EndpointId(state.settings);
		if (ValidSettings(state.settings)) {
			if (auto secret = LoadSecret(state.loadedEndpoint))
				state.settings.password = std::move(*secret);
		}
		return true;
	}();
	(void)loaded;
	return state;
}

bool InTestMode()
{
	return demo::IsRunning() || demo::IsRecording() || HeadlessMode;
}

std::string_view Message(Status status, bool cleanupIncomplete = false, bool lockReleaseIncomplete = false)
{
	if (lockReleaseIncomplete) {
		if (status == Status::Success || status == Status::NoChanges)
			return _("Saves synchronized, but the SFTP lock could not be released.");
		return _("SFTP lock could not be released. Check the sync-lock directory on the server.");
	}
	if (cleanupIncomplete && (status == Status::Success || status == Status::NoChanges))
		return _("Saves synchronized. Server backup cleanup could not be completed.");
	switch (status) {
	case Status::Success:
		return _("Save synchronization successful.");
	case Status::NoChanges:
		return _("Save sets are identical.");
	case Status::Pending:
		return _("Save changes are pending.");
	case Status::Conflict:
		return _("Save conflict. Neither version was overwritten.");
	case Status::Cancelled:
		return _("Save synchronization cancelled.");
	case Status::LocalError:
		return _("Unable to read or write local save synchronization data.");
	case Status::ServerError:
		return _("SFTP connection or transfer failed.");
	case Status::HostKeyRequired:
		return _("No trusted SSH host key. Test the connection to set it up.");
	case Status::HostKeyMismatch:
		return _("SSH host key does not match. Connection refused.");
	case Status::AuthenticationFailed:
		return _("SFTP authentication failed.");
	case Status::ConfigurationError:
		return _("Check the SFTP settings and trusted host key.");
	case Status::Locked:
		return _("SFTP directory locked or not writable.");
	case Status::IntegrityError:
		return _("Server snapshot failed integrity verification.");
	case Status::RecoveryRequired:
		return _("Save recovery required. See the synchronization documentation.");
	}
	return _("Save synchronization failed.");
}

void ShowStatus(Status status)
{
	const auto &state = GetState();
	const std::string message(Message(status, state.cleanupIncomplete, state.lockReleaseIncomplete));
	UiSelOkDialog(_("Save synchronization").data(), message.c_str(), false);
	UiInitList_clear();
}

bool Start(Files files, bool upload, bool download, bool testOnly, bool captureConflict = false, std::optional<ConflictResolution> resolution = std::nullopt,
    std::optional<std::string> recoverLock = std::nullopt)
{
	auto &state = GetState();
	if (state.worker.joinable())
		return false;
	state.conflict.reset();
	state.lockIdentity.clear();
	if (RecoveryRequired(SaveDirectory()) && !testOnly) {
		state.lastStatus = Status::RecoveryRequired;
		state.hasResult = true;
		return false;
	}
	std::optional<Baseline> baseline;
	if (!testOnly && !ReadBaseline(BaselinePath(state.settings), baseline)) {
		state.lastStatus = Status::LocalError;
		state.hasResult = true;
		return false;
	}
	state.original = std::move(files);
	state.originalModified = captureConflict ? LatestLocalModification(SaveDirectory(), state.original) : std::nullopt;
	state.testOnly = testOnly;
	state.probeOnly = false;
	state.captureConflict = captureConflict;
	state.resolving = resolution.has_value();
	state.discoveredHostKey.clear();
	state.endpoint = EndpointId(state.settings);
	state.cancel.store(false);
	ReportPhase(&state.phase, SyncPhase::Connecting);
	state.done.store(false);
	state.worker = std::thread([&state, settings = state.settings, baseline = std::move(baseline), upload, download, testOnly, resolution = std::move(resolution), recoverLock = std::move(recoverLock)] {
		if (recoverLock)
			state.result = { RecoverSftpLock(settings, *recoverLock, state.cancel, &state.phase), {}, {} };
		else
			state.result = RunSftp(settings, state.original, baseline, upload, download, testOnly, state.cancel, resolution, &state.phase);
		state.done.store(true);
	});
	return true;
}

bool CaptureAndStart(bool upload, bool download, bool testOnly)
{
	auto &state = GetState();
	if (testOnly)
		return Start({}, false, false, true);
	auto files = ReadGameSaves();
	if (!files) {
		state.lastStatus = Status::LocalError;
		state.hasResult = true;
		return false;
	}
	return Start(std::move(*files), upload, download, false, true);
}

bool RecordSuccess()
{
	// A timestamp is for display only; never used in conflict decisions.
	return WriteStateFile(StateDirectory() / (GetState().endpoint + ".last"),
	    std::to_string(std::chrono::system_clock::to_time_t(std::chrono::system_clock::now())));
}

void Finish()
{
	auto &state = GetState();
	if (!state.worker.joinable() || !state.done.load())
		return;
	state.worker.join();
	auto result = std::move(state.result);
	if (state.cancel.load() && (result.download || !result.baseline))
		result = { Status::Cancelled, {}, {}, false, result.lockReleaseIncomplete };
	if (state.endpoint != EndpointId(state.settings))
		result = { Status::Cancelled, {}, {} };
	if (result.status != Status::Success)
		state.discoveredHostKey.clear();
	if (result.download) {
		// Downloads are requested only from the main menu's modal dialog.
		// Cancellation leaves files untouched even if the transfer completed.
		result.status = Install(SaveDirectory(), state.original, *result.download, ValidateSave, state.resolving);
	}
	if ((result.status == Status::Success || result.status == Status::NoChanges) && result.baseline) {
		if (!WriteBaseline(BaselinePath(state.settings), *result.baseline) || !RecordSuccess())
			result.status = Status::LocalError;
	}
	if (state.captureConflict && result.conflict && result.status == Status::Conflict && !result.lockReleaseIncomplete)
		state.conflict = State::ConflictDetails { std::move(state.original), std::move(*result.conflict), state.originalModified };
	state.original.clear();
	state.lastStatus = result.status;
	state.cleanupIncomplete = result.cleanupIncomplete;
	state.lockReleaseIncomplete = result.lockReleaseIncomplete;
	state.lockIdentity = std::move(result.lockIdentity);
	state.hasResult = true;
}

int Progress()
{
	return GetState().done.load() ? 100 : 50;
}

std::string_view ProgressText()
{
	const auto &state = GetState();
	if (state.cancel.load())
		return _("Cancelling synchronization...");
	if (state.done.load())
		return _("Finishing synchronization...");
	switch (state.phase.load(std::memory_order_relaxed)) {
	case SyncPhase::Connecting:
		return _("Connecting to SFTP server...");
	case SyncPhase::TestingConnection:
		return _("Testing SFTP connection...");
	case SyncPhase::Checking:
		return _("Checking for save updates...");
	case SyncPhase::Downloading:
		return _("Downloading saves...");
	case SyncPhase::Uploading:
		return _("Uploading saves...");
	case SyncPhase::Verifying:
		return _("Verifying save data...");
	case SyncPhase::CleaningBackups:
		return _("Cleaning up server backups...");
	case SyncPhase::RecoveringLock:
		return _("Recovering sync lock...");
	case SyncPhase::Finishing:
		return _("Finishing synchronization...");
	}
	return _("Synchronizing saves...");
}

void RequestCancellation()
{
	auto &state = GetState();
	if (!state.done.load())
		state.cancel.store(true);
}

bool Wait()
{
	auto &state = GetState();
	if (!state.worker.joinable())
		return true;
	if (!state.done.load()) {
		UiInitList_clear();
		// A cancel request must still let the worker finish releasing its
		// remote lock before the user can leave or start another sync.
		UiProgressDialog(Progress, RequestCancellation, ProgressText);
	}
	const bool cancelled = state.cancel.load();
	Finish();
	return !cancelled;
}

bool IsFailure(Status status)
{
	return status != Status::Success && status != Status::NoChanges && status != Status::Pending;
}

bool ResolveLocked(bool upload, bool download)
{
	auto &state = GetState();
	while (state.lastStatus == Status::Locked && !state.lockIdentity.empty()) {
		const auto choice = UiLockedChoice();
		if (choice == LockChoice::Cancel)
			return false;
		if (choice == LockChoice::Recover) {
			// Use the exact lock identity seen during the failed attempt.
			// Recovery itself never installs or publishes save files.
			const std::string identity = state.lockIdentity;
			if (!Start({}, false, false, false, false, std::nullopt, identity))
				return true;
			if (!Wait())
				return false;
			if (state.lastStatus != Status::Success && state.lastStatus != Status::Locked)
				return true;
		}
		// If the lock changed meanwhile, the recovery operation leaves it
		// alone. Retry normally and show a fresh dialog if still locked.
		if (!CaptureAndStart(upload, download, false))
			return true;
		if (!Wait())
			return false;
	}
	return true;
}

std::string FormatTimestamp(std::optional<std::time_t> timestamp, std::string_view fallback)
{
	if (!timestamp)
		return std::string(fallback);
	std::tm time {};
#ifdef _WIN32
	if (localtime_s(&time, &*timestamp) != 0)
		return std::string(fallback);
#else
	if (localtime_r(&*timestamp, &time) == nullptr)
		return std::string(fallback);
#endif
	std::ostringstream out;
	out << std::put_time(&time, "%Y-%m-%d %H:%M");
	return out.str();
}

void ResolveConflict()
{
	auto &state = GetState();
	if (!state.conflict) {
		ShowStatus(state.lastStatus);
		return;
	}
	auto details = std::move(*state.conflict);
	state.conflict.reset();
	const auto localTimestamp = FormatTimestamp(details.localModified, _("Time unknown"));
	const auto choice = details.server.generation.empty()
	    ? (UiConfirmServerRestore(localTimestamp) ? ConflictChoice::RestoreServer : ConflictChoice::Cancel)
	    : UiConflictChoice(localTimestamp, FormatTimestamp(details.server.modified, _("Time unknown")));
	if (choice == ConflictChoice::Cancel)
		return;
	// Recheck the local set before backing up or publishing; the remote
	// generation will be checked again under a fresh exclusive server lock.
	auto current = ReadGameSaves();
	if (!current || *current != details.local) {
		ShowStatus(Status::Conflict);
		return;
	}
	// A server choice archives both verified sets within Install instead,
	// after the generation recheck, so one choice creates only one backup.
	if (choice == ConflictChoice::KeepLocal && !BackupConflict(SaveDirectory(), details.local, details.server.remote)) {
		state.lastStatus = Status::LocalError;
		ShowStatus(state.lastStatus);
		return;
	}
	// An existing conflicting server set is backed up as described above.
	// Restoring a missing server does not overwrite local or remote saves.
	const ConflictResolution resolution { std::move(details.server.generation), choice };
	if (Start(std::move(*current), true, true, false, false, resolution) && !Wait())
		return;
	ShowStatus(state.lastStatus);
}

} // namespace

Settings &GetSettings()
{
	return GetState().settings;
}

bool SaveSettings()
{
	const auto &settings = GetSettings();
	// Never include the password/passphrase in this file.
	std::ostringstream out;
	out << settings.enabled << ' ' << settings.autoDownload << ' ' << settings.autoUpload << '\n'
	    << std::quoted(settings.host) << ' ' << settings.port << ' ' << std::quoted(settings.username) << '\n'
	    << std::quoted(settings.directory) << '\n'
	    << std::quoted(settings.hostKey) << '\n'
	    << std::quoted(settings.privateKey) << '\n'
	    << settings.serverGenerationLimit << '\n';
	return WriteStateFile(StateDirectory() / "settings", out.str());
}

void ReloadPassword()
{
	auto &state = GetState();
	const auto endpoint = EndpointId(state.settings);
	if (endpoint == state.loadedEndpoint)
		return;
	state.loadedEndpoint = endpoint;
	state.settings.password.clear();
	if (ValidSettings(state.settings)) {
		if (auto secret = LoadSecret(endpoint))
			state.settings.password = std::move(*secret);
	}
}

bool SavePassword(std::string_view password)
{
	auto &settings = GetSettings();
	settings.password = password;
	return ValidSettings(settings) && StoreSecret(EndpointId(settings), password);
}

std::string_view StatusText()
{
	const auto &state = GetState();
	if (state.worker.joinable() && !state.done.load())
		return ProgressText();
	if (!state.hasResult)
		return _("Not synchronized in this session");
	if (state.probeOnly && state.lastStatus == Status::Success)
		return _("SSH host key retrieved.");
	if (state.testOnly && state.lastStatus == Status::Success)
		return _("SFTP connection successful.");
	return Message(state.lastStatus, state.cleanupIncomplete, state.lockReleaseIncomplete);
}

std::string LastSuccessfulSync()
{
	std::ifstream in(StateDirectory() / (EndpointId(GetSettings()) + ".last"));
	std::time_t timestamp;
	if (!(in >> timestamp))
		return std::string(_("Never"));
	return FormatTimestamp(timestamp, _("Never"));
}

bool BeforeCharacterSelection()
{
	if (InTestMode())
		return true;
	if (RecoveryRequired(SaveDirectory())) {
		ShowStatus(Status::RecoveryRequired);
		return false;
	}
	auto &state = GetState();
	if (!state.settings.enabled || (!state.settings.autoDownload && !state.settings.autoUpload))
		return true;
	if (!Wait())
		return true; // Cancellation permits normal offline play.
	state.pending.reset();
	if (CaptureAndStart(state.settings.autoUpload, state.settings.autoDownload, false))
		Wait();
	if (!ResolveLocked(state.settings.autoUpload, state.settings.autoDownload))
		return !RecoveryRequired(SaveDirectory());
	if (state.lastStatus == Status::Conflict)
		ResolveConflict();
	else if (IsFailure(state.lastStatus) && state.lastStatus != Status::Cancelled)
		ShowStatus(state.lastStatus);
	return !RecoveryRequired(SaveDirectory());
}

void OnSaveCompleted(uint64_t errorsBefore)
{
	if (InTestMode())
		return;
	auto &state = GetState();
	if (!state.settings.enabled || !state.settings.autoUpload || RecoveryRequired(SaveDirectory()))
		return;
	if (MpqWriter::ErrorCount() != errorsBefore) {
		state.pending.reset();
		state.lastStatus = Status::LocalError;
		state.hasResult = true;
		return;
	}
	// Capture only on the main thread, after both MPQ writers have closed.
	// Keep at most one waiting immutable set, replacing it with newer saves.
	auto files = ReadGameSaves();
	if (!files) {
		// Do not queue an earlier capture after a newer save failed validation.
		state.pending.reset();
		state.lastStatus = Status::LocalError;
		state.hasResult = true;
		return;
	}
	state.pending = std::move(*files);
	Poll();
}

void Poll()
{
	if (InTestMode())
		return;
	auto &state = GetState();
	Finish();
	if (!state.worker.joinable() && state.pending && state.settings.enabled && state.settings.autoUpload) {
		auto files = std::move(*state.pending);
		state.pending.reset();
		Start(std::move(files), true, false, false);
	}
}

bool NeedsExitFlush()
{
	if (InTestMode())
		return false;
	auto &state = GetState();
	return state.worker.joinable()
	    || (state.settings.enabled && (state.pending.has_value() || (state.hasResult && (IsFailure(state.lastStatus) || state.lastStatus == Status::Pending || state.cleanupIncomplete || state.lockReleaseIncomplete))));
}

void FlushBeforeExit()
{
	if (!NeedsExitFlush())
		return;
	auto &state = GetState();
	if (!Wait()) {
		if (state.lockReleaseIncomplete)
			ShowStatus(state.lastStatus);
		return;
	}
	Poll();
	if (!Wait()) {
		if (state.lockReleaseIncomplete)
			ShowStatus(state.lastStatus);
		return;
	}
	if (IsFailure(state.lastStatus) || state.lastStatus == Status::Pending || state.cleanupIncomplete || state.lockReleaseIncomplete)
		ShowStatus(state.lastStatus);
}

void PrepareSettings()
{
	if (Wait()) {
		Poll();
		Wait();
	}
	GetState().pending.reset();
}

std::optional<std::string> DiscoverHostKey()
{
	auto &state = GetState();
	if (!Wait())
		return std::nullopt;
	state.pending.reset();
	state.original.clear();
	state.testOnly = false;
	state.probeOnly = true;
	state.endpoint = EndpointId(state.settings);
	state.discoveredHostKey.clear();
	state.cancel.store(false);
	ReportPhase(&state.phase, SyncPhase::Connecting);
	state.done.store(false);
	state.worker = std::thread([&state, host = state.settings.host, port = state.settings.port] {
		auto probe = ProbeHostKey(host, port, state.cancel);
		state.discoveredHostKey = std::move(probe.fingerprint);
		state.result = { probe.status, {}, {} };
		state.done.store(true);
	});
	if (!Wait())
		return std::nullopt;
	if (state.lastStatus != Status::Success) {
		ShowStatus(state.lastStatus);
		return std::nullopt;
	}
	return std::move(state.discoveredHostKey);
}

void RunManual(bool testOnly)
{
	auto &state = GetState();
	if (!Wait())
		return;
	state.pending.reset();
	if (CaptureAndStart(true, true, testOnly) && !Wait())
		return;
	if (!testOnly && !ResolveLocked(true, true))
		return;
	if (testOnly && state.lastStatus == Status::Success)
		UiSelOkDialog(_("Save synchronization").data(), _("SFTP connection successful.").data(), false);
	else if (!testOnly && state.lastStatus == Status::Conflict)
		ResolveConflict();
	else
		ShowStatus(state.lastStatus);
}

} // namespace devilution::save_sync
