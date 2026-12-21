#include "save_sync/sftp_backend.hpp"

#include <algorithm>
#include <chrono>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include <asio.hpp>
#include <asio_handle_exception.hpp>
#include <libssh2.h>
#include <libssh2_sftp.h>

#ifndef _WIN32
#include <sys/select.h>
#endif

namespace devilution::save_sync {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using asio::ip::tcp;

constexpr std::string_view Base64Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

bool SafeText(std::string_view value)
{
	return std::none_of(value.begin(), value.end(), [](unsigned char ch) { return ch < 32 || ch == 127; });
}

bool ValidHost(std::string_view host, uint16_t port)
{
	return SafeText(host) && !host.empty() && host.size() <= 255 && port != 0;
}

int HexDigit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

constexpr std::string_view HexAlphabet = "0123456789abcdef";
constexpr std::string_view LockName = "sync-lock";

std::string UniqueToken()
{
	// This is an ownership identifier, not a credential. Exclusive remote
	// directory creation also rejects a (very unlikely) name collision.
	std::random_device random;
	std::string seed = std::to_string(Clock::now().time_since_epoch().count());
	for (int i = 0; i < 4; ++i)
		seed += ":" + std::to_string(random());
	return Hash(seed);
}

bool IsOwnerName(std::string_view name)
{
	return name.starts_with("owner-") && name.size() == 70
	    && std::all_of(name.begin() + 6, name.end(), [](char c) { return HexAlphabet.find(c) != std::string_view::npos; });
}

struct LockDescription {
	std::string identity;
	std::string owner; // Empty for the legacy lock layout.
};

class SftpBackend final : public Backend {
public:
	SftpBackend(const Settings &settings, const std::atomic<bool> &cancel, std::chrono::seconds timeout = 120s, SyncProgress *progress = nullptr)
	    : settings_(settings)
	    , cancel_(cancel)
	    , progress_(progress)
	    , socket_(context_)
	    , deadline_(Clock::now() + timeout)
	{
	}

	~SftpBackend() override
	{
		// Try to release protocol resources with a bounded cleanup deadline,
		// then close the transport even when the server stopped responding.
		cleaning_ = true;
		deadline_ = Clock::now() + 2s;
		if (sftp_ != nullptr)
			Retry([&] { return libssh2_sftp_shutdown(sftp_); });
		if (session_ != nullptr)
			Retry([&] { return libssh2_session_disconnect(session_, "Save synchronization complete"); });
		asio::error_code ec;
		socket_.close(ec);
		if (session_ != nullptr) {
			libssh2_session_set_blocking(session_, 1);
			libssh2_session_set_timeout(session_, 1000);
			libssh2_session_free(session_);
		}
	}

	Status Handshake()
	{
		static const int initialized = libssh2_init(0);
		if (initialized != 0)
			return Status::ServerError;

		tcp::resolver resolver(context_);
		asio::error_code error = asio::error::would_block;
		tcp::resolver::results_type endpoints;
		resolver.async_resolve(settings_.host, std::to_string(settings_.port),
		    [&](const asio::error_code &ec, tcp::resolver::results_type results) {
			    error = ec;
			    endpoints = std::move(results);
		    });
		const auto connectDeadline = Clock::now() + 10s;
		while (error == asio::error::would_block && !Stopped() && Clock::now() < connectDeadline) {
			context_.restart();
			context_.run_for(25ms);
		}
		if (error == asio::error::would_block) {
			resolver.cancel();
			context_.restart();
			context_.run();
			return Failure();
		}
		if (error)
			return Failure();

		error = asio::error::would_block;
		asio::async_connect(socket_, endpoints, [&](const asio::error_code &ec, const tcp::endpoint &) {
			error = ec;
		});
		while (error == asio::error::would_block && !Stopped() && Clock::now() < connectDeadline) {
			context_.restart();
			context_.run_for(25ms);
		}
		if (error == asio::error::would_block) {
			socket_.close(error);
			context_.restart();
			context_.run();
			return Failure();
		}
		if (error || Stopped())
			return Failure();
		socket_.non_blocking(true, error);
		if (error)
			return Failure();
		session_ = libssh2_session_init();
		if (session_ == nullptr)
			return Failure();
		libssh2_session_set_blocking(session_, 0);
		if (Retry([&] { return libssh2_session_handshake(session_, socket_.native_handle()); }) != 0)
			return Failure();

		return Stopped() ? Failure() : Status::Success;
	}

	std::string HostKey() const
	{
		size_t keyLength = 0;
		int keyType = 0;
		const char *key = libssh2_session_hostkey(session_, &keyLength, &keyType);
		return key != nullptr && keyLength != 0 ? Hash(std::string_view(key, keyLength)) : std::string {};
	}

	Status Connect()
	{
		const auto connected = Handshake();
		if (connected != Status::Success)
			return connected;
		// Never send credentials until the configured host key is verified.
		if (HostKey() != settings_.hostKey)
			return Status::HostKeyMismatch;

		int authenticated;
		if (settings_.privateKey.empty()) {
			authenticated = Retry([&] {
				return libssh2_userauth_password_ex(session_, settings_.username.c_str(),
				    static_cast<unsigned int>(settings_.username.size()), settings_.password.c_str(),
				    static_cast<unsigned int>(settings_.password.size()), nullptr);
			});
		} else {
			authenticated = Retry([&] {
				return libssh2_userauth_publickey_fromfile_ex(session_, settings_.username.c_str(),
				    static_cast<unsigned int>(settings_.username.size()), nullptr,
				    settings_.privateKey.c_str(), settings_.password.c_str());
			});
		}
		if (authenticated != 0)
			return Stopped() ? Failure() : Status::AuthenticationFailed;
		sftp_ = RetryPointer([&] { return libssh2_sftp_init(session_); });
		return sftp_ != nullptr ? Status::Success : Failure();
	}

	Status Lock() override
	{
		if (Stopped())
			return Failure();
		owner_ = "owner-" + UniqueToken();
		const auto path = Path(LockName);
		// Once mkdir is sent, cancellation must not discard its response:
		// the server may already have created our lock. Finish the request
		// within a short deadline and let Synchronize release it if acquired.
		const int result = RetryCleanup(std::min(deadline_, Clock::now() + 10s), [&] {
			return libssh2_sftp_mkdir_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size()), 0700);
		});
		if (result != 0)
			return Stopped() || result == LIBSSH2_ERROR_TIMEOUT ? Failure() : Status::Locked;

		// The unique subdirectory fences a previous worker after a user
		// moves an abandoned lock aside. Its upload path cannot resolve to
		// the next worker's temporary file, and it cannot unlock that worker.
		const auto ownerPath = Path(OwnerDirectory());
		if (RetryCleanup(Clock::now() + 5s, [&] {
			    return libssh2_sftp_mkdir_ex(sftp_, ownerPath.c_str(), static_cast<unsigned int>(ownerPath.size()), 0700);
		    })
		    != 0) {
			RetryCleanup(Clock::now() + 3s, [&] { return libssh2_sftp_rmdir_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size())); });
			return Failure();
		}
		// If cancelled immediately after acquiring the lock, Synchronize
		// will fail its next operation and still execute Unlock.
		if (!cancel_.load() && !OwnsLock()) {
			Unlock();
			return Status::Locked;
		}
		return Status::Success;
	}

	bool Unlock() override
	{
		// Even on cancellation, try to clean our own temporary file and lock.
		cleaning_ = true;
		deadline_ = Clock::now() + 3s;
		if (owner_.empty())
			return false;
		const auto temp = Path(OwnerDirectory() + "/upload");
		Retry([&] { return libssh2_sftp_unlink_ex(sftp_, temp.c_str(), static_cast<unsigned int>(temp.size())); });
		const auto owned = Path(OwnerDirectory());
		// Never remove the shared root unless our exact owner directory
		// was removed first. A new owner makes the root nonempty.
		if (Retry([&] { return libssh2_sftp_rmdir_ex(sftp_, owned.c_str(), static_cast<unsigned int>(owned.size())); }) != 0)
			return false;
		const auto lock = Path(LockName);
		return Retry([&] { return libssh2_sftp_rmdir_ex(sftp_, lock.c_str(), static_cast<unsigned int>(lock.size())); }) == 0;
	}

	bool List(std::vector<std::string> &names) override
	{
		return ListDirectory(settings_.directory, names);
	}

	std::optional<LockDescription> DescribeLock()
	{
		LIBSSH2_SFTP_ATTRIBUTES attributes {};
		if (!Stat(Path(LockName), attributes) || !IsDirectory(attributes))
			return std::nullopt;
		std::vector<std::string> entries;
		if (!ListDirectory(Path(LockName), entries) || entries.size() > 1)
			return std::nullopt;
		LockDescription lock;
		std::string identity = AttributeIdentity(attributes);
		std::string uploadDirectory(LockName);
		if (!entries.empty() && IsOwnerName(entries.front())) {
			lock.owner = entries.front();
			uploadDirectory += "/" + lock.owner;
			if (!Stat(Path(uploadDirectory), attributes) || !IsDirectory(attributes))
				return std::nullopt;
			identity += "\n" + lock.owner + "\n" + AttributeIdentity(attributes);
			entries.clear();
			if (!ListDirectory(Path(uploadDirectory), entries) || entries.size() > 1)
				return std::nullopt;
		}
		// Recover only the recognized legacy or owner-specific layout.
		if (!entries.empty()) {
			if (entries.front() != "upload" || !Stat(Path(uploadDirectory + "/upload"), attributes) || !IsRegular(attributes))
				return std::nullopt;
			identity += "\nupload\n" + AttributeIdentity(attributes);
		}
		lock.identity = Hash(identity);
		return lock;
	}

	Status RecoverLock(std::string_view expectedIdentity)
	{
		const auto observed = DescribeLock();
		if (!observed || observed->identity != expectedIdentity)
			return Stopped() ? Failure() : Status::Locked;
		if (Stopped())
			return Failure();
		const std::string abandoned = "sync-lock-abandoned-" + UniqueToken();
		const auto source = Path(LockName);
		const auto destination = Path(abandoned);
		// Move the exact observed lock aside before cleanup. Never rename
		// or delete a committed snapshot, and never request overwrite.
		if (RetryCleanup(std::min(deadline_, Clock::now() + 10s), [&] {
			    return libssh2_sftp_rename_ex(sftp_, source.c_str(), static_cast<unsigned int>(source.size()), destination.c_str(), static_cast<unsigned int>(destination.size()), 0);
		    })
		    != 0)
			return Failure();
		// Best-effort cleanup of only the known uncommitted upload. If
		// cleanup fails, the unique abandoned directory cannot block sync.
		cleaning_ = true;
		deadline_ = Clock::now() + 3s;
		const auto owned = observed->owner.empty() ? destination : Path(abandoned + "/" + observed->owner);
		LIBSSH2_SFTP_ATTRIBUTES attributes {};
		const auto temp = owned + "/upload";
		if (Stat(owned, attributes) && IsDirectory(attributes) && Stat(temp, attributes) && IsRegular(attributes))
			Retry([&] { return libssh2_sftp_unlink_ex(sftp_, temp.c_str(), static_cast<unsigned int>(temp.size())); });
		if (!observed->owner.empty())
			Retry([&] { return libssh2_sftp_rmdir_ex(sftp_, owned.c_str(), static_cast<unsigned int>(owned.size())); });
		Retry([&] { return libssh2_sftp_rmdir_ex(sftp_, destination.c_str(), static_cast<unsigned int>(destination.size())); });
		return Status::Success;
	}

	bool ListDirectory(const std::string &directory, std::vector<std::string> &names)
	{
		const auto handle = RetryPointer([&] {
			return libssh2_sftp_open_ex(sftp_, directory.c_str(),
			    static_cast<unsigned int>(directory.size()), 0, 0, LIBSSH2_SFTP_OPENDIR);
		});
		if (handle == nullptr)
			return false;
		char buffer[1024];
		bool success = true;
		while (true) {
			LIBSSH2_SFTP_ATTRIBUTES attributes {};
			const auto len = Retry([&] { return libssh2_sftp_readdir_ex(handle, buffer, sizeof(buffer), nullptr, 0, &attributes); });
			if (len == 0)
				break;
			if (len < 0 || static_cast<size_t>(len) >= sizeof(buffer) || names.size() >= 100000) {
				success = false;
				break;
			}
			const std::string_view name(buffer, static_cast<size_t>(len));
			if (name != "." && name != "..")
				names.emplace_back(name);
		}
		return Close(handle) && success;
	}

	bool SnapshotAvailable(const std::string &name, std::optional<size_t> expectedSize) override
	{
		LIBSSH2_SFTP_ATTRIBUTES attributes {};
		return IsSnapshotName(name) && Stat(Path(name), attributes) && IsRegular(attributes)
		    && (attributes.flags & LIBSSH2_SFTP_ATTR_SIZE) && attributes.filesize > 0
		    && attributes.filesize <= MaxSnapshotSize && (!expectedSize || attributes.filesize == *expectedSize);
	}

	bool Read(const std::string &name, std::string &bytes, std::optional<std::time_t> *modified = nullptr) override
	{
		if (modified != nullptr)
			modified->reset();
		const auto path = Path(name);
		// Reject symlinks and oversized files before opening them.
		LIBSSH2_SFTP_ATTRIBUTES attributes {};
		if (Retry([&] {
			    return libssh2_sftp_stat_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size()), LIBSSH2_SFTP_LSTAT, &attributes);
		    }) != 0
		    || !(attributes.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS)
		    || !LIBSSH2_SFTP_S_ISREG(attributes.permissions)
		    || !(attributes.flags & LIBSSH2_SFTP_ATTR_SIZE) || attributes.filesize > MaxSnapshotSize)
			return false;
		if (modified != nullptr && (attributes.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) && std::in_range<std::time_t>(attributes.mtime))
			*modified = static_cast<std::time_t>(attributes.mtime);
		const auto handle = Open(path, LIBSSH2_FXF_READ);
		if (handle == nullptr)
			return false;
		bytes.clear();
		bytes.reserve(static_cast<size_t>(attributes.filesize));
		// Allow libssh2 to pipeline multiple SFTP requests over high-latency
		// links rather than waiting for each individual 32 KiB packet.
		std::vector<char> buffer(512 * 1024);
		bool success = true;
		while (true) {
			const auto len = Retry([&] { return libssh2_sftp_read(handle, buffer.data(), buffer.size()); });
			if (len == 0)
				break;
			if (len < 0 || bytes.size() + static_cast<size_t>(len) > MaxSnapshotSize) {
				success = false;
				break;
			}
			bytes.append(buffer.data(), static_cast<size_t>(len));
		}
		return Close(handle) && success && bytes.size() == attributes.filesize;
	}

	bool Publish(const std::string &name, std::string_view bytes) override
	{
		if (!OwnsLock())
			return false;
		const auto upload = OwnerDirectory() + "/upload";
		const auto temp = Path(upload);
		const auto handle = Open(temp, LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_EXCL);
		if (handle == nullptr)
			return false;
		const auto expectedHash = Hash(bytes);
		const auto expectedSize = bytes.size();
		bool success = true;
		while (!bytes.empty()) {
			// libssh2 may send more bytes than it has acknowledged. Keep
			// the backing buffer unchanged and advance only by its return value.
			const auto len = Retry([&] { return libssh2_sftp_write(handle, bytes.data(), std::min<size_t>(bytes.size(), 512 * 1024)); });
			if (len <= 0) {
				success = false;
				break;
			}
			bytes.remove_prefix(static_cast<size_t>(len));
		}
		if (!Close(handle) || !success)
			return false;
		ReportPhase(progress_, SyncPhase::Verifying);
		std::string check;
		if (!Read(upload, check) || Hash(check) != expectedHash || !OwnsLock())
			return false;
		const auto final = Path(name);
		// Same filesystem, destination does not exist. Never request overwrite.
		if (Retry([&] {
			    return libssh2_sftp_rename_ex(sftp_, temp.c_str(), static_cast<unsigned int>(temp.size()),
			        final.c_str(), static_cast<unsigned int>(final.size()), 0);
		    })
		    != 0)
			return false;
		// The data was verified before the rename. Once committed, finish
		// checking the destination even if cancellation arrives meanwhile.
		LIBSSH2_SFTP_ATTRIBUTES attributes {};
		return RetryCleanup(Clock::now() + 3s, [&] {
			return libssh2_sftp_stat_ex(sftp_, final.c_str(), static_cast<unsigned int>(final.size()), LIBSSH2_SFTP_LSTAT, &attributes);
		}) == 0
		    && IsRegular(attributes) && (attributes.flags & LIBSSH2_SFTP_ATTR_SIZE) && attributes.filesize == expectedSize;
	}

	bool RemoveSnapshot(const std::string &name) override
	{
		// Defense in depth: no arbitrary path, symlink, directory or
		// unrelated file may be removed by the retention policy.
		if (!IsSnapshotName(name) || !OwnsLock())
			return false;
		const auto path = Path(name);
		LIBSSH2_SFTP_ATTRIBUTES attributes {};
		if (Retry([&] {
			    return libssh2_sftp_stat_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size()), LIBSSH2_SFTP_LSTAT, &attributes);
		    }) != 0
		    || !(attributes.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS)
		    || !LIBSSH2_SFTP_S_ISREG(attributes.permissions))
			return false;
		return Retry([&] {
			return libssh2_sftp_unlink_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size()));
		}) == 0;
	}

private:
	bool Stat(const std::string &path, LIBSSH2_SFTP_ATTRIBUTES &attributes)
	{
		attributes = {};
		return Retry([&] { return libssh2_sftp_stat_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size()), LIBSSH2_SFTP_LSTAT, &attributes); }) == 0;
	}

	static bool IsDirectory(const LIBSSH2_SFTP_ATTRIBUTES &attributes)
	{
		return (attributes.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) && LIBSSH2_SFTP_S_ISDIR(attributes.permissions);
	}

	static bool IsRegular(const LIBSSH2_SFTP_ATTRIBUTES &attributes)
	{
		return (attributes.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) && LIBSSH2_SFTP_S_ISREG(attributes.permissions);
	}

	static std::string AttributeIdentity(const LIBSSH2_SFTP_ATTRIBUTES &attributes)
	{
		// Ignore access time: inspecting a directory may update it.
		return std::to_string(attributes.flags) + ":" + std::to_string(attributes.permissions) + ":"
		    + std::to_string(attributes.filesize) + ":" + std::to_string(attributes.mtime);
	}

	std::string OwnerDirectory() const
	{
		return std::string(LockName) + "/" + owner_;
	}

	bool OwnsLock()
	{
		std::vector<std::string> names;
		return !owner_.empty() && ListDirectory(Path(LockName), names) && names.size() == 1 && names.front() == owner_;
	}

	bool Stopped() const
	{
		return (!cleaning_ && cancel_.load()) || Clock::now() >= deadline_;
	}

	Status Failure() const
	{
		return cancel_.load() ? Status::Cancelled : Status::ServerError;
	}

	void WaitForSocket()
	{
		const int directions = libssh2_session_block_directions(session_);
		const bool read = (directions & LIBSSH2_SESSION_BLOCK_INBOUND) != 0;
		const bool write = (directions & LIBSSH2_SESSION_BLOCK_OUTBOUND) != 0;
		if ((!read && !write) || !socket_.is_open()) {
			std::this_thread::sleep_for(1ms);
			return;
		}
		const auto fd = socket_.native_handle();
#ifndef _WIN32
		if (fd >= FD_SETSIZE) {
			std::this_thread::sleep_for(1ms);
			return;
		}
#endif
		fd_set reads, writes;
		FD_ZERO(&reads);
		FD_ZERO(&writes);
		if (read)
			FD_SET(fd, &reads);
		if (write)
			FD_SET(fd, &writes);
		// Wake promptly when data arrives, but check for cancellation at
		// least every 25 ms rather than blocking on the network indefinitely.
		timeval timeout { 0, 25000 };
#ifdef _WIN32
		const int ready = ::select(0, read ? &reads : nullptr, write ? &writes : nullptr, nullptr, &timeout);
#else
		const int ready = ::select(fd + 1, read ? &reads : nullptr, write ? &writes : nullptr, nullptr, &timeout);
#endif
		if (ready < 0)
			std::this_thread::sleep_for(1ms);
	}

	template <typename F>
	auto Retry(F &&call) -> decltype(call())
	{
		while (!Stopped()) {
			const auto result = call();
			if (result != LIBSSH2_ERROR_EAGAIN)
				return result;
			WaitForSocket();
		}
		return static_cast<decltype(call())>(LIBSSH2_ERROR_TIMEOUT);
	}

	template <typename F>
	auto RetryPointer(F &&call) -> decltype(call())
	{
		while (!Stopped()) {
			auto *result = call();
			if (result != nullptr || libssh2_session_last_errno(session_) != LIBSSH2_ERROR_EAGAIN)
				return result;
			WaitForSocket();
		}
		return nullptr;
	}

	std::string Path(std::string_view name) const
	{
		return settings_.directory + (settings_.directory.back() == '/' ? "" : "/") + std::string(name);
	}

	LIBSSH2_SFTP_HANDLE *Open(const std::string &path, unsigned long flags)
	{
		return RetryPointer([&] {
			return libssh2_sftp_open_ex(sftp_, path.c_str(), static_cast<unsigned int>(path.size()), flags, 0600, LIBSSH2_SFTP_OPENFILE);
		});
	}

	bool Close(LIBSSH2_SFTP_HANDLE *handle)
	{
		// Close an already opened handle even when its transfer was cancelled.
		return RetryCleanup(Clock::now() + 3s, [&] { return libssh2_sftp_close_handle(handle); }) == 0;
	}

	template <typename F>
	auto RetryCleanup(Clock::time_point deadline, F &&call) -> decltype(call())
	{
		const auto previousDeadline = deadline_;
		const bool previousCleaning = cleaning_;
		deadline_ = deadline;
		cleaning_ = true;
		const auto result = Retry(std::forward<F>(call));
		cleaning_ = previousCleaning;
		deadline_ = previousDeadline;
		return result;
	}

	const Settings &settings_;
	const std::atomic<bool> &cancel_;
	SyncProgress *progress_;
	asio::io_context context_;
	tcp::socket socket_;
	Clock::time_point deadline_;
	bool cleaning_ = false;
	std::string owner_;
	LIBSSH2_SESSION *session_ = nullptr;
	LIBSSH2_SFTP *sftp_ = nullptr;
};

} // namespace

std::optional<std::string> NormalizeHostKey(std::string_view fingerprint)
{
	std::string hex;
	hex.reserve(64);
	if (fingerprint.size() == 64) {
		for (char c : fingerprint) {
			const int digit = HexDigit(c);
			if (digit < 0)
				return std::nullopt;
			hex += HexAlphabet[digit];
		}
		return hex;
	}

	if (fingerprint.starts_with("SHA256:"))
		fingerprint.remove_prefix(7);
	if (fingerprint.size() == 44 && fingerprint.back() == '=')
		fingerprint.remove_suffix(1);
	if (fingerprint.size() != 43)
		return std::nullopt;

	uint32_t buffer = 0;
	int bits = 0;
	for (char c : fingerprint) {
		const auto digit = Base64Alphabet.find(c);
		if (digit == std::string_view::npos)
			return std::nullopt;
		buffer = (buffer << 6) | static_cast<uint32_t>(digit);
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			const auto byte = (buffer >> bits) & 0xFF;
			hex += HexAlphabet[byte >> 4];
			hex += HexAlphabet[byte & 0xF];
		}
	}
	// The unused two bits of a SHA-256 base64 fingerprint must be zero.
	if (hex.size() != 64 || (buffer & 3) != 0)
		return std::nullopt;
	return hex;
}

std::string DisplayHostKey(std::string_view fingerprint)
{
	const auto hex = NormalizeHostKey(fingerprint);
	if (!hex)
		return {};
	std::string display = "SHA256:";
	uint32_t buffer = 0;
	int bits = 0;
	for (size_t i = 0; i < hex->size(); i += 2) {
		buffer = (buffer << 8) | static_cast<uint32_t>((HexDigit((*hex)[i]) << 4) | HexDigit((*hex)[i + 1]));
		bits += 8;
		while (bits >= 6) {
			bits -= 6;
			display += Base64Alphabet[(buffer >> bits) & 63];
		}
	}
	if (bits != 0)
		display += Base64Alphabet[(buffer << (6 - bits)) & 63];
	return display;
}

HostKeyResult ProbeHostKey(std::string host, uint16_t port, const std::atomic<bool> &cancel)
{
	if (cancel.load())
		return { Status::Cancelled, {} };
	if (!ValidHost(host, port))
		return { Status::ConfigurationError, {} };
	// Construct fresh settings with no username, secret, or private key.
	// Only the SSH handshake is performed, never password/key authentication.
	Settings settings;
	settings.host = std::move(host);
	settings.port = port;
	SftpBackend backend(settings, cancel, 15s);
	const auto status = backend.Handshake();
	if (status != Status::Success)
		return { status, {} };
	const auto fingerprint = backend.HostKey();
	if (cancel.load())
		return { Status::Cancelled, {} };
	if (fingerprint.empty())
		return { Status::ServerError, {} };
	return { Status::Success, fingerprint };
}

bool ValidSettings(const Settings &settings)
{
	return ValidHost(settings.host, settings.port) && SafeText(settings.username) && SafeText(settings.directory) && SafeText(settings.privateKey)
	    && !settings.username.empty() && settings.username.size() <= 255
	    && !settings.directory.empty() && settings.directory.size() <= 1024 && settings.privateKey.size() <= 1024
	    && settings.hostKey.size() == 64
	    && std::all_of(settings.hostKey.begin(), settings.hostKey.end(), [](char c) {
		       return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
	       });
}

std::string EndpointId(const Settings &settings)
{
	return Hash(settings.host + "\n" + std::to_string(settings.port) + "\n" + settings.username + "\n" + settings.directory + "\n" + settings.hostKey);
}

Result RunSftp(const Settings &settings, const Files &local, const std::optional<Baseline> &baseline,
    bool upload, bool download, bool testOnly, const std::atomic<bool> &cancel, const std::optional<ConflictResolution> &resolution, SyncProgress *progress)
{
	if (cancel.load())
		return { Status::Cancelled, {}, {} };
	if (settings.hostKey.empty())
		return { Status::HostKeyRequired, {}, {} };
	if (!ValidSettings(settings))
		return { Status::ConfigurationError, {}, {} };
	ReportPhase(progress, SyncPhase::Connecting);
	SftpBackend backend(settings, cancel, 120s, progress);
	const Status connected = backend.Connect();
	if (connected != Status::Success)
		return { connected, {}, {} };
	if (testOnly) {
		ReportPhase(progress, SyncPhase::TestingConnection);
		std::vector<std::string> names;
		return { backend.List(names) ? Status::Success : Status::ServerError, {}, {} };
	}
	auto result = Synchronize(backend, local, baseline, upload, download, settings.serverGenerationLimit, resolution, progress);
	if (result.status == Status::Locked && !cancel.load()) {
		if (const auto lock = backend.DescribeLock())
			result.lockIdentity = lock->identity;
	}
	// A cancellation cannot undo an upload already verified and published.
	// Persist its baseline even when cancellation arrived during lock cleanup;
	// never install a cancelled download.
	if (cancel.load() && (result.download || !result.baseline))
		return { Status::Cancelled, {}, {}, false, result.lockReleaseIncomplete };
	return result;
}

Status RecoverSftpLock(const Settings &settings, std::string_view expectedIdentity, const std::atomic<bool> &cancel, SyncProgress *progress)
{
	if (cancel.load())
		return Status::Cancelled;
	if (settings.hostKey.empty())
		return Status::HostKeyRequired;
	if (!ValidSettings(settings) || expectedIdentity.empty())
		return Status::ConfigurationError;
	ReportPhase(progress, SyncPhase::Connecting);
	SftpBackend backend(settings, cancel, 20s);
	const auto connected = backend.Connect();
	if (connected != Status::Success)
		return connected;
	ReportPhase(progress, SyncPhase::RecoveringLock);
	return backend.RecoverLock(expectedIdentity);
}

} // namespace devilution::save_sync
