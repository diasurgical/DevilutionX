#include "save_sync/snapshot.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <system_error>
#include <utility>

#include <picosha2.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace devilution::save_sync {
namespace {

namespace fs = std::filesystem;
constexpr std::string_view Header = "DVL-SFTP-SNAPSHOT-1\n";
constexpr std::string_view GenerationPrefix = "snapshot-";
constexpr size_t GenerationDigits = 16;
constexpr size_t LocalBackupLimit = 3;
constexpr std::string_view LocalBackupHeader = "DVL-SFTP-LOCAL-BACKUP-1\n";
constexpr const char *LocalBackupMarker = ".complete";

bool HexHash(std::string_view text)
{
	return text.size() == 64 && std::all_of(text.begin(), text.end(), [](char c) {
		return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
	});
}

template <typename T>
bool ParseNumber(std::string_view text, T &number)
{
	const auto result = std::from_chars(text.data(), text.data() + text.size(), number);
	return !text.empty() && result.ec == std::errc {} && result.ptr == text.data() + text.size();
}

std::optional<std::string_view> TakeLine(std::string_view &text)
{
	const size_t newline = text.find('\n');
	if (newline == std::string_view::npos)
		return std::nullopt;
	const auto line = text.substr(0, newline);
	text.remove_prefix(newline + 1);
	return line;
}

std::optional<uint64_t> GenerationNumber(std::string_view name)
{
	if (!name.starts_with(GenerationPrefix) || name.size() != GenerationPrefix.size() + GenerationDigits + 1 + 64
	    || name[GenerationPrefix.size() + GenerationDigits] != '-'
	    || !HexHash(name.substr(name.size() - 64)))
		return std::nullopt;
	uint64_t number = 0;
	if (!ParseNumber(name.substr(GenerationPrefix.size(), GenerationDigits), number) || number == 0)
		return std::nullopt;
	return number;
}

bool VerifySnapshot(Backend &backend, const std::string &name)
{
	std::string bytes;
	return GenerationNumber(name) && backend.Read(name, bytes)
	    && Hash(bytes) == std::string_view(name).substr(name.size() - 64)
	    && DecodeSnapshot(bytes).has_value();
}

// Called only after a successfully committed upload or verified identical
// local/server sets, while still holding the writer lock. The newest two
// generations must be verified before any deletion. Unknown, malformed,
// unreadable or corrupt files are never removed.
bool PruneHistory(Backend &backend, const std::map<uint64_t, std::string> &generations,
    size_t limit, std::string_view alreadyVerified, std::string_view published, SyncProgress *progress)
{
	if (!ValidServerGenerationLimit(limit))
		return false;
	if (limit == 0 || generations.size() <= limit)
		return true;

	ReportPhase(progress, SyncPhase::CleaningBackups);
	auto recent = generations.rbegin();
	for (size_t i = 0; i < 2; ++i, ++recent) {
		if (recent->second != alreadyVerified && recent->second != published && !VerifySnapshot(backend, recent->second))
			return false;
	}
	size_t toRemove = generations.size() - limit;
	for (auto oldest = generations.begin(); toRemove != 0; ++oldest, --toRemove) {
		if (!VerifySnapshot(backend, oldest->second) || !backend.RemoveSnapshot(oldest->second))
			return false;
	}
	return true;
}

bool ContainsAll(const Hashes &files, const Hashes &previous)
{
	return std::all_of(previous.begin(), previous.end(), [&](const auto &entry) {
		return files.find(entry.first) != files.end();
	});
}

bool ReadFile(const fs::path &path, size_t limit, std::string &data)
{
	std::error_code ec;
	if (!fs::is_regular_file(fs::symlink_status(path, ec)) || ec)
		return false;
	const auto size = fs::file_size(path, ec);
	if (ec || size > limit)
		return false;
	std::ifstream input(path, std::ios::binary);
	if (!input)
		return false;
	data.resize(static_cast<size_t>(size));
	input.read(data.data(), static_cast<std::streamsize>(data.size()));
	return input && input.peek() == std::char_traits<char>::eof() && !input.bad();
}

bool SyncPath(const fs::path &path, bool directory = false)
{
#ifdef _WIN32
	if (directory)
		return true; // Directory handles do not support FlushFileBuffers on Windows.
	const HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE)
		return false;
	const bool success = FlushFileBuffers(handle) != FALSE;
	CloseHandle(handle);
	return success;
#else
	const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | (directory ? O_DIRECTORY : 0));
	if (fd < 0)
		return false;
	const bool success = fsync(fd) == 0;
	close(fd);
	return success;
#endif
}

bool WriteFile(const fs::path &path, std::string_view data)
{
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	if (!out)
		return false;
	out.write(data.data(), static_cast<std::streamsize>(data.size()));
	out.close();
	return static_cast<bool>(out) && SyncPath(path);
}

bool Replace(const fs::path &source, const fs::path &destination)
{
#ifdef _WIN32
	return MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
	std::error_code ec;
	fs::rename(source, destination, ec);
	return !ec;
#endif
}

bool EnsureDirectory(const fs::path &path)
{
	std::error_code ec;
	fs::create_directories(path, ec);
	return !ec && fs::is_directory(fs::symlink_status(path, ec)) && !ec;
}

bool Exists(const fs::path &path)
{
	std::error_code ec;
	const auto state = fs::symlink_status(path, ec);
	// An inaccessible path is not a safe candidate for writing.
	return fs::exists(state) || (ec && ec != std::errc::no_such_file_or_directory);
}

bool PlainPath(const fs::path &path, fs::file_type type);

std::optional<fs::path> NewBackupDirectory(const fs::path &directory)
{
	const auto state = directory / ".sftp-sync";
	const auto root = state / "backups";
	if (!EnsureDirectory(state) || !PlainPath(state, fs::file_type::directory)
	    || !EnsureDirectory(root) || !PlainPath(root, fs::file_type::directory))
		return std::nullopt;
	const auto timestamp = std::chrono::system_clock::now().time_since_epoch().count();
	for (int i = 0; i < 100; ++i) {
		const auto path = root / (std::to_string(timestamp) + "-" + std::to_string(i));
		std::error_code ec;
		if (fs::create_directory(path, ec))
			return path;
		if (ec)
			return std::nullopt;
	}
	return std::nullopt;
}

bool PlainPath(const fs::path &path, fs::file_type type)
{
	std::error_code ec;
	if (fs::symlink_status(path, ec).type() != type || ec)
		return false;
#ifdef _WIN32
	// Do not traverse or remove Windows junctions or other reparse points.
	const auto attributes = GetFileAttributesW(path.c_str());
	if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
		return false;
#endif
	return true;
}

bool WriteBackupSet(const fs::path &path, const Files &files)
{
	if (!EnsureDirectory(path) || !PlainPath(path, fs::file_type::directory))
		return false;
	for (const auto &[name, data] : files) {
		std::string verify;
		if (!IsSaveName(name) || !WriteFile(path / name, data) || !ReadFile(path / name, MaxFileSize, verify) || verify != data)
			return false;
	}
	return SyncPath(path, true);
}

std::string BackupManifest(const Hashes &local, const std::optional<Hashes> &server)
{
	std::string manifest(LocalBackupHeader);
	for (const auto &[name, hash] : local)
		manifest += name + " " + hash + "\n";
	if (server) {
		manifest += "server/\n";
		for (const auto &[name, hash] : *server)
			manifest += "server/" + name + " " + hash + "\n";
	}
	return manifest;
}

bool SealBackup(const fs::path &backup, const Files &local, const Files *server = nullptr)
{
	// Mark a backup as managed only after every archived file was verified.
	const auto manifest = BackupManifest(FileHashes(local), server == nullptr ? std::nullopt : std::optional<Hashes>(FileHashes(*server)));
	return WriteFile(backup / LocalBackupMarker, manifest) && SyncPath(backup, true)
	    && SyncPath(backup.parent_path(), true) && SyncPath(backup.parent_path().parent_path(), true);
}

using BackupId = std::pair<uint64_t, unsigned>;

std::optional<BackupId> ParseBackupId(std::string_view name)
{
	const auto separator = name.find('-');
	BackupId id;
	if (separator == std::string_view::npos || !ParseNumber(name.substr(0, separator), id.first)
	    || !ParseNumber(name.substr(separator + 1), id.second) || id.second >= 100)
		return std::nullopt;
	return id;
}

struct ManagedBackup {
	BackupId id;
	fs::path path;
	std::vector<fs::path> files;
	bool hasServer = false;
};

bool ReadBackupSet(const fs::path &path, Hashes &hashes, std::vector<fs::path> &files, std::optional<Hashes> *server = nullptr)
{
	if (!PlainPath(path, fs::file_type::directory))
		return false;
	std::error_code ec;
	for (fs::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
		const auto entry = it->path();
		const auto utf8 = entry.filename().u8string();
		const std::string name(utf8.begin(), utf8.end());
		if (server != nullptr && name == LocalBackupMarker)
			continue;
		if (server != nullptr && name == "server") {
			server->emplace();
			if (!ReadBackupSet(entry, **server, files))
				return false;
			continue;
		}
		std::string data;
		if (!IsSaveName(name) || !PlainPath(entry, fs::file_type::regular) || !ReadFile(entry, MaxFileSize, data))
			return false;
		hashes.emplace(name, Hash(data));
		files.push_back(entry);
	}
	return !ec;
}

std::optional<ManagedBackup> VerifyManagedBackup(const fs::path &path)
{
	const auto utf8 = path.filename().u8string();
	const auto id = ParseBackupId(std::string(utf8.begin(), utf8.end()));
	std::string manifest;
	if (!id || !PlainPath(path, fs::file_type::directory) || !PlainPath(path / LocalBackupMarker, fs::file_type::regular)
	    || !ReadFile(path / LocalBackupMarker, 128 * 1024, manifest) || !manifest.starts_with(LocalBackupHeader))
		return std::nullopt;
	ManagedBackup backup { *id, path, {}, false };
	Hashes hashes;
	std::optional<Hashes> server;
	if (!ReadBackupSet(path, hashes, backup.files, &server) || manifest != BackupManifest(hashes, server))
		return std::nullopt;
	backup.hasServer = server.has_value();
	return backup;
}

void PruneLocalBackups(const fs::path &directory, const fs::path &newest)
{
	// Never clean up during recovery. Unmarked legacy backups, partial
	// backups, manually modified backups and unknown files are not managed.
	const auto state = directory / ".sftp-sync";
	const auto root = state / "backups";
	if (RecoveryRequired(directory) || !PlainPath(state, fs::file_type::directory) || !PlainPath(root, fs::file_type::directory))
		return;
	std::error_code ec;
	std::vector<fs::path> candidates;
	for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
		if (PlainPath(it->path(), fs::file_type::directory) && PlainPath(it->path() / LocalBackupMarker, fs::file_type::regular))
			candidates.push_back(it->path());
	}
	if (ec || candidates.size() <= LocalBackupLimit)
		return;
	std::vector<ManagedBackup> backups;
	for (const auto &candidate : candidates) {
		if (auto backup = VerifyManagedBackup(candidate))
			backups.push_back(std::move(*backup));
	}
	if (backups.size() <= LocalBackupLimit)
		return;
	std::sort(backups.begin(), backups.end(), [](const ManagedBackup &a, const ManagedBackup &b) { return a.id < b.id; });
	const auto current = std::find_if(backups.begin(), backups.end(), [&](const ManagedBackup &backup) { return backup.path == newest; });
	if (current == backups.end())
		return;
	// Always keep the freshly verified backup even if the device clock moved backwards.
	std::rotate(current, current + 1, backups.end());
	for (size_t i = 0; i < backups.size() - LocalBackupLimit; ++i) {
		const auto &backup = backups[i];
		if (RecoveryRequired(directory) || !PlainPath(backup.path, fs::file_type::directory)
		    || (backup.hasServer && !PlainPath(backup.path / "server", fs::file_type::directory)))
			return;
		// Remove only the specific files verified above. Never recurse and
		// never remove a directory containing additional, unknown content.
		for (const auto &file : backup.files) {
			if (!PlainPath(file, fs::file_type::regular) || !fs::remove(file, ec) || ec)
				return;
		}
		if (backup.hasServer && (!fs::remove(backup.path / "server", ec) || ec))
			return;
		if (!fs::remove(backup.path / LocalBackupMarker, ec) || ec || !fs::remove(backup.path, ec) || ec)
			return;
	}
	SyncPath(root, true);
}

} // namespace

bool IsSaveName(std::string_view name)
{
	const size_t dot = name.find('.');
	if (dot == std::string_view::npos)
		return false;
	const auto extension = name.substr(dot);
	if (extension != ".sv" && extension != ".hsv")
		return false;
	const auto stem = name.substr(0, dot);
	if (stem == "stash" || stem == "stash_spawn")
		return true;
	for (const std::string_view prefix : { "single_", "multi_", "spawn_", "share_" }) {
		if (!stem.starts_with(prefix))
			continue;
		const auto number = stem.substr(prefix.size());
		return !number.empty() && number.size() <= 2 && number != "99" && (number.size() == 1 || number.front() != '0')
		    && std::all_of(number.begin(), number.end(), [](char c) { return c >= '0' && c <= '9'; });
	}
	return false;
}

std::string Hash(std::string_view bytes)
{
	return picosha2::hash256_hex_string(bytes.begin(), bytes.end());
}

Hashes FileHashes(const Files &files)
{
	Hashes hashes;
	for (const auto &[name, data] : files)
		hashes.emplace(name, Hash(data));
	return hashes;
}

std::optional<std::string> EncodeSnapshot(const Files &files)
{
	std::string bytes(Header);
	for (const auto &[name, data] : files) {
		if (!IsSaveName(name) || data.empty() || data.size() > MaxFileSize)
			return std::nullopt;
		const std::string line = name + " " + std::to_string(data.size()) + " " + Hash(data) + "\n";
		if (bytes.size() + line.size() + data.size() > MaxSnapshotSize)
			return std::nullopt;
		bytes += line;
		bytes += data;
	}
	return bytes;
}

std::optional<Files> DecodeSnapshot(std::string_view bytes)
{
	if (bytes.size() > MaxSnapshotSize || !bytes.starts_with(Header))
		return std::nullopt;
	bytes.remove_prefix(Header.size());
	Files files;
	while (!bytes.empty()) {
		const auto line = TakeLine(bytes);
		if (!line)
			return std::nullopt;
		const size_t first = line->find(' ');
		const size_t last = line->rfind(' ');
		if (first == std::string_view::npos || first == last)
			return std::nullopt;
		const auto name = line->substr(0, first);
		const auto hash = line->substr(last + 1);
		size_t length = 0;
		if (!IsSaveName(name) || !HexHash(hash) || !ParseNumber(line->substr(first + 1, last - first - 1), length)
		    || length == 0 || length > MaxFileSize || length > bytes.size())
			return std::nullopt;
		const auto data = bytes.substr(0, length);
		if (Hash(data) != hash || !files.emplace(name, data).second)
			return std::nullopt;
		bytes.remove_prefix(length);
	}
	return files;
}

std::optional<Files> ReadLocal(const fs::path &directory)
{
	Files files;
	std::error_code ec;
	size_t total = Header.size();
	fs::directory_iterator it(directory, ec);
	if (ec)
		return std::nullopt;
	for (const fs::directory_iterator end; it != end; it.increment(ec)) {
		if (ec)
			return std::nullopt;
		const auto &entry = *it;
		const auto name = entry.path().filename().u8string();
		const std::string filename(name.begin(), name.end());
		if (!IsSaveName(filename))
			continue;
		std::string bytes;
		if (!ReadFile(entry.path(), MaxFileSize, bytes) || bytes.empty())
			return std::nullopt;
		total += bytes.size() + 128;
		if (total > MaxSnapshotSize)
			return std::nullopt;
		files.emplace(filename, std::move(bytes));
	}
	if (ec)
		return std::nullopt;
	return files;
}

bool IsSnapshotName(std::string_view name)
{
	return GenerationNumber(name).has_value();
}

std::optional<std::time_t> LatestLocalModification(const fs::path &directory, const Files &files)
{
	std::optional<fs::file_time_type> latest;
	for (const auto &[name, data] : files) {
		std::error_code ec;
		if (!IsSaveName(name))
			return std::nullopt;
		const auto modified = fs::last_write_time(directory / name, ec);
		if (ec)
			return std::nullopt;
		if (!latest || modified > *latest)
			latest = modified;
	}
	if (!latest)
		return std::nullopt;
	// Filesystem and system clocks may have different epochs. Convert using
	// their current offset at second precision for portability (including NDK).
	using namespace std::chrono;
	const auto fileSeconds = duration_cast<seconds>(latest->time_since_epoch());
	const auto fileNow = duration_cast<seconds>(fs::file_time_type::clock::now().time_since_epoch());
	const auto systemNow = duration_cast<seconds>(system_clock::now().time_since_epoch());
	const auto timestamp = (systemNow + (fileSeconds - fileNow)).count();
	if (!std::in_range<std::time_t>(timestamp))
		return std::nullopt;
	return static_cast<std::time_t>(timestamp);
}

Result Synchronize(Backend &backend, const Files &local, const std::optional<Baseline> &baseline, bool upload, bool download,
    size_t serverGenerationLimit, const std::optional<ConflictResolution> &resolution, SyncProgress *progress)
{
	ReportPhase(progress, SyncPhase::Checking);
	const Status lock = backend.Lock();
	if (lock != Status::Success)
		return { lock, {}, {} };

	Result result = [&]() -> Result {
		std::vector<std::string> names;
		if (!backend.List(names))
			return { Status::ServerError, {}, {} };
		std::string latest;
		std::map<uint64_t, std::string> seen;
		uint64_t generation = 0;
		for (const auto &name : names) {
			if (!name.starts_with(GenerationPrefix))
				continue;
			const auto number = GenerationNumber(name);
			if (!number || !seen.emplace(*number, name).second)
				return { Status::IntegrityError, {}, {} };
			if (*number > generation) {
				generation = *number;
				latest = name;
			}
		}

		const auto localHashes = FileHashes(local);
		// A baseline is written only after verifying a complete generation.
		// Its filename contains the snapshot SHA-256 and is immutable. If the
		// server still lists exactly that generation, reuse the confirmed
		// hashes instead of downloading the whole collection again. Always
		// fetch real bytes before replacing local saves or resolving conflicts.
		const bool knownRemote = !resolution && baseline && baseline->generation == latest
		    && (!latest.empty() || baseline->hashes.empty()) && ContainsAll(localHashes, baseline->hashes);
		Files remote;
		Hashes remoteHashes;
		std::string_view verifiedLatest;
		std::optional<std::time_t> remoteModified;
		if (knownRemote) {
			if (!latest.empty()) {
				std::optional<size_t> expectedSize;
				if (localHashes == baseline->hashes) {
					// The exact wire size includes the header, file names,
					// decimal lengths, hashes, separators and payload bytes.
					expectedSize = Header.size();
					for (const auto &[name, data] : local)
						*expectedSize += name.size() + std::to_string(data.size()).size() + 67 + data.size();
				}
				if (!backend.SnapshotAvailable(latest, expectedSize))
					return { Status::IntegrityError, {}, {} };
			}
			remoteHashes = baseline->hashes;
		} else if (!latest.empty()) {
			ReportPhase(progress, SyncPhase::Downloading);
			std::string bytes;
			if (!backend.Read(latest, bytes, &remoteModified))
				return { Status::ServerError, {}, {} };
			ReportPhase(progress, SyncPhase::Verifying);
			if (Hash(bytes) != latest.substr(latest.size() - 64))
				return { Status::IntegrityError, {}, {} };
			auto decoded = DecodeSnapshot(bytes);
			if (!decoded)
				return { Status::IntegrityError, {}, {} };
			remote = std::move(*decoded);
			remoteHashes = FileHashes(remote);
			verifiedLatest = latest;
		}

		const auto previousGeneration = baseline ? GenerationNumber(baseline->generation) : std::nullopt;
		const bool missingServer = latest.empty() && previousGeneration.has_value() && !local.empty();
		const auto conflict = [&]() -> Result {
			// A previously synchronized but now empty server can be restored
			// explicitly from a nonempty local collection; never automatically.
			if (missingServer)
				return { Status::Conflict, {}, {}, false, false, Conflict { {}, {} } };
			// Otherwise interactive replacement requires both complete sets.
			if (latest.empty() || local.empty() || remote.empty())
				return { Status::Conflict, {}, {} };
			return { Status::Conflict, {}, {}, false, false, Conflict { latest, std::move(remote), remoteModified } };
		};
		if (resolution) {
			if (resolution->choice == ConflictChoice::RestoreServer) {
				// Never apply this choice to a server that has been repopulated
				// since the dialog was shown. Retain the local generation floor
				// so devices that knew this generation can sync normally again.
				if (!missingServer || !resolution->expectedGeneration.empty())
					return conflict();
				if (!upload)
					return { Status::ConfigurationError, {}, {} };
				generation = *previousGeneration;
			} else {
				// The choice is bound to the exact verified server generation.
				// Another client's intervening upload requires a new decision.
				if (latest != resolution->expectedGeneration || latest.empty() || local.empty() || remote.empty())
					return conflict();
				if (resolution->choice == ConflictChoice::KeepServer)
					return download ? Result { Status::Success, std::move(remote), Baseline { latest, remoteHashes } } : Result { Status::ConfigurationError, {}, {} };
				if (resolution->choice != ConflictChoice::KeepLocal || !upload)
					return { Status::ConfigurationError, {}, {} };
			}
		} else if (baseline) {
			if ((!baseline->generation.empty() && (!previousGeneration || *previousGeneration > generation || (*previousGeneration == generation && baseline->generation != latest)))
			    || !ContainsAll(localHashes, baseline->hashes) || !ContainsAll(remoteHashes, baseline->hashes))
				return conflict();
		}
		if (localHashes == remoteHashes) {
			// A read-only client must never delete server backups. An identical
			// upload-enabled sync can finish cleanup after a previous failure.
			const bool cleanupIncomplete = !resolution && upload && !PruneHistory(backend, seen, serverGenerationLimit, verifiedLatest, {}, progress);
			return { Status::NoChanges, {}, Baseline { latest, localHashes }, cleanupIncomplete };
		}

		const bool localChanged = baseline ? localHashes != baseline->hashes : !local.empty();
		const bool remoteChanged = baseline ? remoteHashes != baseline->hashes : !remote.empty();
		// Treat the entire collection as one unit. Independent slot changes can
		// still be related by stash transfers; do not silently merge them.
		if (!resolution && localChanged && remoteChanged)
			return conflict();
		if (!resolution && remoteChanged) {
			if (!download)
				return { Status::Pending, {}, {} };
			return { Status::Success, std::move(remote), Baseline { latest, remoteHashes } };
		}
		if (!upload)
			return { Status::Pending, {}, {} };
		if (!resolution && !ContainsAll(localHashes, remoteHashes))
			return conflict();

		ReportPhase(progress, SyncPhase::Uploading);
		auto bytes = EncodeSnapshot(local);
		if (!bytes || generation >= 9999999999999999ULL)
			return { Status::LocalError, {}, {} };
		std::string digits = std::to_string(generation + 1);
		digits.insert(0, GenerationDigits - digits.size(), '0');
		const std::string next = std::string(GenerationPrefix) + digits + "-" + Hash(*bytes);
		if (!backend.Publish(next, *bytes))
			return { Status::ServerError, {}, {} };
		seen.emplace(generation + 1, next);
		// Publish verified the temporary payload and atomically renamed it,
		// then checked its type and size at the final path. Do not fetch it
		// a second time. Pruning still verifies any other retained/expired
		// generation that has not already been read during this sync.
		// Never prune server history as part of an explicit conflict resolution.
		const bool cleanupIncomplete = !resolution && !PruneHistory(backend, seen, serverGenerationLimit, verifiedLatest, next, progress);
		return { Status::Success, {}, Baseline { next, localHashes }, cleanupIncomplete };
	}();

	ReportPhase(progress, SyncPhase::Finishing);
	result.lockReleaseIncomplete = !backend.Unlock();
	return result;
}

bool ReadBaseline(const fs::path &path, std::optional<Baseline> &baseline)
{
	baseline.reset();
	if (!Exists(path))
		return true;
	std::string bytes;
	if (!ReadFile(path, 128 * 1024, bytes))
		return false;
	std::string_view remaining(bytes);
	const auto generation = TakeLine(remaining);
	if (!generation || (!generation->empty() && !GenerationNumber(*generation)))
		return false;
	Baseline parsed { std::string(*generation), {} };
	while (!remaining.empty()) {
		const auto line = TakeLine(remaining);
		if (!line)
			return false;
		const auto space = line->find(' ');
		if (space == std::string_view::npos)
			return false;
		const auto name = line->substr(0, space);
		const auto hash = line->substr(space + 1);
		if (!IsSaveName(name) || !HexHash(hash) || !parsed.hashes.emplace(name, hash).second)
			return false;
	}
	baseline = std::move(parsed);
	return true;
}

bool WriteBaseline(const fs::path &path, const Baseline &baseline)
{
	std::string bytes = baseline.generation + "\n";
	for (const auto &[name, hash] : baseline.hashes)
		bytes += name + " " + hash + "\n";
	return WriteStateFile(path, bytes);
}

bool WriteStateFile(const fs::path &path, std::string_view bytes)
{
	if (!EnsureDirectory(path.parent_path()))
		return false;
	auto temporary = path;
	temporary += ".new";
	if (Exists(temporary))
		return false;
	return WriteFile(temporary, bytes) && Replace(temporary, path) && SyncPath(path.parent_path(), true);
}

bool RecoveryRequired(const fs::path &directory)
{
	return Exists(directory / ".sftp-sync" / "transaction");
}

bool BackupConflict(const fs::path &directory, const Files &local, const Files &remote)
{
	if (RecoveryRequired(directory))
		return false;
	const auto backup = NewBackupDirectory(directory);
	if (!backup)
		return false;
	if (!WriteBackupSet(*backup, local) || !WriteBackupSet(*backup / "server", remote) || !SealBackup(*backup, local, &remote))
		return false;
	PruneLocalBackups(directory, *backup);
	return true;
}

Status Install(const fs::path &directory, const Files &original, const Files &download, SaveValidator validate, bool allowRemoval)
{
	if (RecoveryRequired(directory))
		return Status::RecoveryRequired;
	const auto current = ReadLocal(directory);
	if (!current || *current != original)
		return Status::Conflict;
	if (!allowRemoval && !ContainsAll(FileHashes(download), FileHashes(original)))
		return Status::Conflict;
	const auto backup = NewBackupDirectory(directory);
	if (!backup)
		return Status::LocalError;
	if (!WriteBackupSet(*backup, original))
		return Status::LocalError;
	// An explicit server choice archives both sets in a single backup event.
	if (allowRemoval && !WriteBackupSet(*backup / "server", download))
		return Status::LocalError;
	const auto incoming = *backup / "incoming";
	if (!EnsureDirectory(incoming))
		return Status::LocalError;
	for (const auto &[name, data] : download) {
		if (!IsSaveName(name) || !WriteFile(incoming / name, data))
			return Status::LocalError;
		std::string verify;
		if (!ReadFile(incoming / name, MaxFileSize, verify) || verify != data || (validate != nullptr && !validate(incoming / name, name)))
			return Status::IntegrityError;
	}
	if (!SyncPath(incoming, true) || !SyncPath(*backup, true) || !SyncPath(backup->parent_path(), true))
		return Status::LocalError;
	// Recheck after staging: the caller may have another local process writing saves.
	const auto beforeInstall = ReadLocal(directory);
	if (!beforeInstall || *beforeInstall != original)
		return Status::Conflict;
	if (!SealBackup(*backup, original, allowRemoval ? &download : nullptr))
		return Status::LocalError;
	const auto transaction = directory / ".sftp-sync" / "transaction";
	std::error_code ec;
	if (!fs::create_directory(transaction, ec))
		return Status::RecoveryRequired;
	if (!WriteFile(transaction / "backup.txt", backup->filename().string())
	    || !SyncPath(transaction, true) || !SyncPath(transaction.parent_path(), true))
		return Status::RecoveryRequired;
	// The transaction marker is retained until every replace succeeds.
	// A crash or I/O error leaves the original set intact in backups/.
	for (const auto &[name, data] : download) {
		if (!Replace(incoming / name, directory / name))
			return Status::RecoveryRequired;
	}
	// Only the explicitly selected server set may omit local files. The
	// complete original set is already backed up and recovery is journaled.
	if (allowRemoval) {
		for (const auto &[name, data] : original) {
			if (!download.contains(name) && (!IsSaveName(name) || !fs::remove(directory / name, ec) || ec))
				return Status::RecoveryRequired;
		}
	}
	if (!SyncPath(directory, true) || !SyncPath(incoming, true))
		return Status::RecoveryRequired;
	fs::remove(transaction / "backup.txt", ec);
	if (ec || !fs::remove(transaction, ec) || !SyncPath(transaction.parent_path(), true))
		return Status::RecoveryRequired;
	if (fs::remove(incoming, ec) && !ec)
		PruneLocalBackups(directory, *backup);
	return Status::Success;
}

} // namespace devilution::save_sync
