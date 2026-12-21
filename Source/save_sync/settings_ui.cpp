#include "save_sync/service.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <memory>
#include <string>
#include <vector>

#include "DiabloUI/diabloui.h"
#include "DiabloUI/scrollbar.h"
#include "DiabloUI/selok.h"
#include "DiabloUI/ui_item.h"
#include "engine/render/text_render.hpp"
#include "save_sync/credentials.hpp"
#include "utils/language.h"
#include "utils/sdl_compat.h"
#include "utils/sdl_geometry.h"
#include "utils/str_cat.hpp"

namespace devilution::save_sync {
namespace {

enum class Action {
	Enable,
	Host,
	Port,
	Username,
	Password,
	Key,
	Directory,
	HostKey,
	DiscoverKey,
	Download,
	Upload,
	Retention,
	Test,
	Sync,
	Last,
	Status,
	Back,
};

bool finished = false;
bool accepted = false;
size_t selection = 0;

void Selected(size_t index)
{
	selection = index;
	accepted = true;
	finished = true;
}

void Escaped()
{
	accepted = false;
	finished = true;
}

void CleanUi()
{
	UiInitList_clear();
	ArtBackground = std::nullopt;
	ArtBackgroundWidescreen = std::nullopt;
}

void Message(std::string_view message)
{
	const std::string text(message);
	UiSelOkDialog(_("Save synchronization").data(), text.c_str(), false);
	UiInitList_clear();
}

std::optional<std::string> Edit(std::string_view title, std::string_view current, size_t limit, bool password = false)
{
	std::array<char, 1025> buffer {};
	std::copy_n(current.begin(), std::min(current.size(), limit), buffer.begin());
	std::vector<std::unique_ptr<UiItemBase>> items;
	UiLoadBlackBackground();
	UiAddBackground(&items);
	UiAddLogo(&items);
	const auto pos = GetUIRectangle().position;
	items.push_back(std::make_unique<UiArtText>(title.data(), MakeSdlRect(pos.x + 24, pos.y + 180, 592, 40),
	    UiFlags::FontSize24 | UiFlags::ColorUiSilver | UiFlags::AlignCenter));
	items.push_back(std::make_unique<UiEdit>(title, buffer.data(), limit, true,
	    MakeSdlRect(pos.x + 40, pos.y + 260, 560, 40), UiFlags::FontSize24 | UiFlags::ColorUiGold, password));
	items.push_back(std::make_unique<UiArtTextButton>(_("OK"), UiFocusNavigationSelect,
	    MakeSdlRect(pos.x + 110, pos.y + 410, 180, 35), UiFlags::FontSize30 | UiFlags::ColorUiGold | UiFlags::AlignCenter));
	items.push_back(std::make_unique<UiArtTextButton>(_("Cancel"), UiFocusNavigationEsc,
	    MakeSdlRect(pos.x + 350, pos.y + 410, 180, 35), UiFlags::FontSize30 | UiFlags::ColorUiGold | UiFlags::AlignCenter));
	finished = false;
	accepted = false;
	if (password)
		SetSecretInput(true);
	UiInitList(nullptr, Selected, Escaped, items);
	auto suppressSecretCopy = [password](SDL_Event &event) {
		return password && event.type == SDL_EVENT_KEY_DOWN
		    && (SDLC_EventKey(event) == SDLK_C || SDLC_EventKey(event) == SDLK_X);
	};
	while (!finished) {
		UiClearScreen();
		UiPollAndRender(std::optional<tl::function_ref<bool(SDL_Event &)>> { suppressSecretCopy });
	}
	CleanUi();
	if (password)
		SetSecretInput(false);
	std::optional<std::string> result;
	if (accepted)
		result = buffer.data();
	if (password) {
		volatile char *bytes = buffer.data();
		for (size_t i = 0; i < buffer.size(); ++i)
			bytes[i] = 0;
	}
	return result;
}

bool ConfirmHostKey(std::string_view fingerprint)
{
	const auto &settings = GetSettings();
	const std::string endpoint = WordWrapString(StrCat(settings.host, ":", std::to_string(settings.port)), 580, GameFont12);
	const std::string display = DisplayHostKey(fingerprint);
	const std::string warning = WordWrapString(_("First connection: the server's identity is not verified. An attacker could impersonate it. Compare the fingerprint with a trusted source, or accept this risk."), 570, GameFont12);
	std::vector<std::unique_ptr<UiListItem>> rows;
	std::vector<std::unique_ptr<UiItemBase>> items;
	UiLoadBlackBackground();
	UiAddBackground(&items);
	UiAddLogo(&items);
	const auto pos = GetUIRectangle().position;
	const auto centered = UiFlags::AlignCenter | UiFlags::ColorUiSilver;
	items.push_back(std::make_unique<UiArtText>(_("Trust server host key?").data(), MakeSdlRect(pos.x + 24, pos.y + 160, 592, 35),
	    centered | UiFlags::FontSize24));
	items.push_back(std::make_unique<UiArtText>(endpoint.c_str(), MakeSdlRect(pos.x + 24, pos.y + 205, 592, 52),
	    centered | UiFlags::FontSize12));
	items.push_back(std::make_unique<UiArtText>(display.c_str(), MakeSdlRect(pos.x + 24, pos.y + 265, 592, 35),
	    centered | UiFlags::FontSize12));
	items.push_back(std::make_unique<UiArtText>(warning.c_str(), MakeSdlRect(pos.x + 35, pos.y + 310, 570, 65),
	    centered | UiFlags::FontSize12));
	// Cancel is the initial selection. Escape and closing this dialog never trust a key.
	rows.push_back(std::make_unique<UiListItem>(_("Cancel"), 0));
	rows.push_back(std::make_unique<UiListItem>(_("Trust this host key"), 1));
	items.push_back(std::make_unique<UiList>(rows, 2, pos.x + 120, pos.y + 386, 400, 30, UiFlags::FontSize24 | UiFlags::ColorUiGold | UiFlags::AlignCenter));
	finished = false;
	accepted = false;
	UiInitList(nullptr, Selected, Escaped, items, false);
	while (!finished) {
		UiClearScreen();
		UiPollAndRender();
	}
	CleanUi();
	return accepted && rows[selection]->m_value == 1;
}

// Do not replace an existing pin with one retrieved from the network. A
// changed key must be verified independently and edited deliberately.
bool EnsureHostKey()
{
	auto &settings = GetSettings();
	if (!settings.hostKey.empty())
		return true;
	auto fingerprint = DiscoverHostKey();
	if (!fingerprint || !ConfirmHostKey(*fingerprint))
		return false;
	settings.hostKey = std::move(*fingerprint);
	if (!SaveSettings()) {
		settings.hostKey.clear();
		Message(_("Unable to read or write local save synchronization data."));
		return false;
	}
	// The password is bound to the complete endpoint, including this pin.
	ReloadPassword();
	return true;
}

bool EditPassword()
{
	if (auto value = Edit(_("Password / key passphrase"), {}, 512, true)) {
		if (!SavePassword(*value))
			Message(_("Credential not saved securely. It is available for this session only."));
		std::fill(value->begin(), value->end(), '\0');
		return true;
	}
	return false;
}

std::string SettingRow(std::string_view name, std::string_view value)
{
	// Long paths and fingerprints are editable in the separate input screen.
	size_t length = std::min<size_t>(value.size(), 25);
	while (length < value.size() && length != 0 && (static_cast<unsigned char>(value[length]) & 0xC0) == 0x80)
		--length;
	const auto display = std::string(value.substr(0, length)) + (length < value.size() ? "..." : "");
	return StrCat(name, ": ", display);
}

std::string_view OnOff(bool value)
{
	return value ? _("On") : _("Off");
}

} // namespace

ConflictChoice UiConflictChoice(std::string_view localTimestamp, std::string_view serverTimestamp)
{
	const std::string localTime(localTimestamp);
	const std::string serverTime(serverTimestamp);
	const std::string warning = WordWrapString(_("Choose the entire save set, including the shared stash. Both sets are backed up first. Files absent from the chosen set will no longer be active."), 570, GameFont12);
	std::vector<std::unique_ptr<UiListItem>> rows;
	std::vector<std::unique_ptr<UiItemBase>> items;
	UiLoadBlackBackground();
	UiAddBackground(&items);
	UiAddLogo(&items);
	const auto pos = GetUIRectangle().position;
	const auto centered = UiFlags::AlignCenter | UiFlags::ColorUiSilver;
	items.push_back(std::make_unique<UiArtText>(_("Save conflict").data(), MakeSdlRect(pos.x + 24, pos.y + 160, 592, 35), centered | UiFlags::FontSize24));
	items.push_back(std::make_unique<UiArtText>(_("Local: last modified").data(), MakeSdlRect(pos.x + 24, pos.y + 200, 288, 25), centered | UiFlags::FontSize12));
	items.push_back(std::make_unique<UiArtText>(_("Server: snapshot time").data(), MakeSdlRect(pos.x + 328, pos.y + 200, 288, 25), centered | UiFlags::FontSize12));
	items.push_back(std::make_unique<UiArtText>(localTime.c_str(), MakeSdlRect(pos.x + 24, pos.y + 229, 288, 35), centered | UiFlags::FontSize24));
	items.push_back(std::make_unique<UiArtText>(serverTime.c_str(), MakeSdlRect(pos.x + 328, pos.y + 229, 288, 35), centered | UiFlags::FontSize24));
	items.push_back(std::make_unique<UiArtText>(warning.c_str(), MakeSdlRect(pos.x + 35, pos.y + 271, 570, 62), centered | UiFlags::FontSize12));
	// Cancel is the initial focus. No resolution on escape or window close.
	rows.push_back(std::make_unique<UiListItem>(_("Cancel"), static_cast<int>(ConflictChoice::Cancel)));
	rows.push_back(std::make_unique<UiListItem>(_("Keep local version"), static_cast<int>(ConflictChoice::KeepLocal)));
	rows.push_back(std::make_unique<UiListItem>(_("Use server version"), static_cast<int>(ConflictChoice::KeepServer)));
	items.push_back(std::make_unique<UiList>(rows, 3, pos.x + 35, pos.y + 339, 570, 34, UiFlags::FontSize24 | UiFlags::ColorUiGold | UiFlags::AlignCenter));
	finished = false;
	accepted = false;
	UiInitList(nullptr, Selected, Escaped, items, false);
	while (!finished) {
		UiClearScreen();
		UiPollAndRender();
	}
	CleanUi();
	return accepted ? static_cast<ConflictChoice>(rows[selection]->m_value) : ConflictChoice::Cancel;
}

bool UiConfirmServerRestore(std::string_view localTimestamp)
{
	const std::string localTime(localTimestamp);
	const std::string warning = WordWrapString(_("Upload all local saves, including the shared stash? Only continue on the device with your latest saves."), 570, GameFont12);
	std::vector<std::unique_ptr<UiListItem>> rows;
	std::vector<std::unique_ptr<UiItemBase>> items;
	UiLoadBlackBackground();
	UiAddBackground(&items);
	UiAddLogo(&items);
	const auto pos = GetUIRectangle().position;
	const auto centered = UiFlags::AlignCenter | UiFlags::ColorUiSilver;
	items.push_back(std::make_unique<UiArtText>(_("No server saves found").data(), MakeSdlRect(pos.x + 24, pos.y + 160, 592, 35), centered | UiFlags::FontSize24));
	items.push_back(std::make_unique<UiArtText>(_("Local: last modified").data(), MakeSdlRect(pos.x + 24, pos.y + 205, 592, 25), centered | UiFlags::FontSize12));
	items.push_back(std::make_unique<UiArtText>(localTime.c_str(), MakeSdlRect(pos.x + 24, pos.y + 234, 592, 35), centered | UiFlags::FontSize24));
	items.push_back(std::make_unique<UiArtText>(warning.c_str(), MakeSdlRect(pos.x + 35, pos.y + 275, 570, 62), centered | UiFlags::FontSize12));
	// Only a deliberate selection may repopulate the server.
	rows.push_back(std::make_unique<UiListItem>(_("Cancel"), 0));
	rows.push_back(std::make_unique<UiListItem>(_("Upload local saves"), 1));
	items.push_back(std::make_unique<UiList>(rows, 2, pos.x + 35, pos.y + 350, 570, 34, UiFlags::FontSize24 | UiFlags::ColorUiGold | UiFlags::AlignCenter));
	finished = false;
	accepted = false;
	UiInitList(nullptr, Selected, Escaped, items, false);
	while (!finished) {
		UiClearScreen();
		UiPollAndRender();
	}
	CleanUi();
	return accepted && rows[selection]->m_value == 1;
}

LockChoice UiLockedChoice()
{
	const std::string warning = WordWrapString(_("Game closed unexpectedly, or another device is syncing. Only release if DevilutionX is closed on all other devices."), 540, GameFont24);
	std::vector<std::unique_ptr<UiListItem>> rows;
	std::vector<std::unique_ptr<UiItemBase>> items;
	UiLoadBlackBackground();
	UiAddBackground(&items);
	UiAddLogo(&items);
	const auto pos = GetUIRectangle().position;
	const auto centered = UiFlags::AlignCenter | UiFlags::ColorUiSilver;
	items.push_back(std::make_unique<UiArtText>(_("Synchronization locked").data(), MakeSdlRect(pos.x + 24, pos.y + 160, 592, 35), centered | UiFlags::FontSize24));
	items.push_back(std::make_unique<UiArtText>(warning.c_str(), MakeSdlRect(pos.x + 50, pos.y + 208, 540, 122), centered | UiFlags::FontSize24));
	// Retrying is harmless and is the initial focus. Escape cancels.
	rows.push_back(std::make_unique<UiListItem>(_("Retry synchronization"), static_cast<int>(LockChoice::Retry)));
	rows.push_back(std::make_unique<UiListItem>(_("Release lock"), static_cast<int>(LockChoice::Recover)));
	rows.push_back(std::make_unique<UiListItem>(_("Cancel"), static_cast<int>(LockChoice::Cancel)));
	items.push_back(std::make_unique<UiList>(rows, 3, pos.x + 35, pos.y + 339, 570, 34, UiFlags::FontSize24 | UiFlags::ColorUiGold | UiFlags::AlignCenter));
	finished = false;
	accepted = false;
	UiInitList(nullptr, Selected, Escaped, items, false);
	while (!finished) {
		UiClearScreen();
		UiPollAndRender();
	}
	CleanUi();
	return accepted ? static_cast<LockChoice>(rows[selection]->m_value) : LockChoice::Cancel;
}

void UiSettings()
{
	PrepareSettings();
	auto &settings = GetSettings();
	size_t focus = 0;
	while (true) {
		Poll();
		std::vector<std::unique_ptr<UiListItem>> rows;
		std::vector<std::unique_ptr<UiItemBase>> items;
		const auto add = [&](Action action, std::string label) {
			rows.push_back(std::make_unique<UiListItem>(std::move(label), static_cast<int>(action), UiFlags::ColorUiGold));
		};
		add(Action::Enable, SettingRow(_("Enable save synchronization"), OnOff(settings.enabled)));
		add(Action::Host, SettingRow(_("SFTP server"), settings.host));
		add(Action::Port, SettingRow(_("Port"), std::to_string(settings.port)));
		add(Action::Username, SettingRow(_("Username"), settings.username));
		add(Action::Directory, SettingRow(_("Server directory"), settings.directory));
		add(Action::DiscoverKey, std::string(settings.hostKey.empty() ? _("Retrieve server host key") : _("Show trusted host key")));
		add(Action::HostKey, SettingRow(_("Trusted host key (SHA-256)"), settings.hostKey.empty() ? _("Not set") : _("Set")));
		add(Action::Password, SettingRow(_("Password / key passphrase"), settings.password.empty() ? _("Not set") : _("Set")));
		add(Action::Key, SettingRow(_("SSH private key file"), settings.privateKey.empty() ? _("Not set") : _("Set")));
		add(Action::Download, SettingRow(_("Automatically download"), OnOff(settings.autoDownload)));
		add(Action::Upload, SettingRow(_("Automatically upload"), OnOff(settings.autoUpload)));
		add(Action::Retention, SettingRow(_("Server generations to keep"), settings.serverGenerationLimit == 0 ? std::string(_("Unlimited")) : std::to_string(settings.serverGenerationLimit)));
		add(Action::Test, std::string(_("Test connection")));
		add(Action::Sync, std::string(_("Synchronize now")));
		add(Action::Last, std::string(_("Last successful synchronization")));
		add(Action::Status, std::string(_("Synchronization status")));
		add(Action::Back, std::string(_("Previous Menu")));

		UiLoadBlackBackground();
		LoadScrollBar();
		UiAddBackground(&items);
		UiAddLogo(&items);
		const auto pos = GetUIRectangle().position;
		items.push_back(std::make_unique<UiArtText>(_("Save synchronization").data(), MakeSdlRect(pos.x + 24, pos.y + 161, 592, 35),
		    UiFlags::FontSize30 | UiFlags::ColorUiSilver | UiFlags::AlignCenter));
		items.push_back(std::make_unique<UiList>(rows, 8, pos.x + 35, pos.y + 205, 535, 26, UiFlags::FontSize24 | UiFlags::AlignCenter));
		items.push_back(std::make_unique<UiScrollbar>((*ArtScrollBarBackground)[0], (*ArtScrollBarThumb)[0],
		    *ArtScrollBarArrow, MakeSdlRect(pos.x + 580, pos.y + 205, 25, 208)));
		items.push_back(std::make_unique<UiArtText>(_("Conflicts stop automatic overwrites.").data(),
		    MakeSdlRect(pos.x + 24, pos.y + 432, 592, 35), UiFlags::FontSize12 | UiFlags::ColorUiSilver | UiFlags::AlignCenter));
		finished = false;
		accepted = false;
		UiInitList(nullptr, Selected, Escaped, items, true, nullptr, nullptr, focus);
		while (!finished) {
			UiClearScreen();
			UiPollAndRender();
		}
		CleanUi();
		UnloadScrollBar();
		if (!accepted || static_cast<Action>(rows[selection]->m_value) == Action::Back)
			return;
		focus = selection;
		const auto editField = [&](std::string &field, std::string_view name, size_t limit) {
			if (auto value = Edit(name, field, limit))
				field = std::move(*value);
		};
		switch (static_cast<Action>(rows[selection]->m_value)) {
		case Action::Enable:
			settings.enabled = !settings.enabled;
			break;
		case Action::Host: {
			const auto oldHost = settings.host;
			editField(settings.host, _("SFTP server"), 255);
			if (oldHost != settings.host)
				settings.hostKey.clear();
			break;
		}
		case Action::Port:
			if (auto value = Edit(_("Port"), std::to_string(settings.port), 5)) {
				unsigned int port;
				const auto parsed = std::from_chars(value->data(), value->data() + value->size(), port);
				if (parsed.ec == std::errc {} && parsed.ptr == value->data() + value->size() && port > 0 && port <= 65535) {
					if (settings.port != port)
						settings.hostKey.clear();
					settings.port = static_cast<uint16_t>(port);
				} else {
					Message(_("Invalid SFTP port."));
				}
			}
			break;
		case Action::Username:
			editField(settings.username, _("Username"), 255);
			break;
		case Action::Password:
			if (EnsureHostKey())
				EditPassword();
			break;
		case Action::Key:
			editField(settings.privateKey, _("SSH private key file"), 1024);
			break;
		case Action::Directory:
			editField(settings.directory, _("Server directory"), 1024);
			break;
		case Action::DiscoverKey:
			if (settings.hostKey.empty()) {
				if (EnsureHostKey())
					Message(_("Host key saved. Enter your password and test the connection."));
			} else {
				Message(DisplayHostKey(settings.hostKey));
			}
			break;
		case Action::HostKey:
			if (auto value = Edit(_("Trusted host key (SHA-256)"), DisplayHostKey(settings.hostKey), 64)) {
				if (value->empty()) {
					settings.hostKey.clear();
				} else if (auto normalized = NormalizeHostKey(*value)) {
					settings.hostKey = std::move(*normalized);
				} else {
					Message(_("Invalid SSH host key fingerprint."));
				}
			}
			break;
		case Action::Download:
			settings.autoDownload = !settings.autoDownload;
			break;
		case Action::Upload:
			settings.autoUpload = !settings.autoUpload;
			break;
		case Action::Retention:
			if (auto value = Edit(_("Generations (0 = unlimited)"), std::to_string(settings.serverGenerationLimit), 3)) {
				size_t limit = 0;
				const auto parsed = std::from_chars(value->data(), value->data() + value->size(), limit);
				if (parsed.ec == std::errc {} && parsed.ptr == value->data() + value->size() && ValidServerGenerationLimit(limit)) {
					const bool reducesHistory = limit != 0 && (settings.serverGenerationLimit == 0 || limit < settings.serverGenerationLimit);
					settings.serverGenerationLimit = limit;
					if (reducesHistory)
						Message(_("Older server backups will be removed after successful synchronization."));
				} else {
					Message(_("Enter 2 to 100 generations, or 0 to keep all."));
				}
			}
			break;
		case Action::Test:
			if (EnsureHostKey() && (!settings.password.empty() || !settings.privateKey.empty() || EditPassword()))
				RunManual(true);
			break;
		case Action::Sync:
			if (settings.hostKey.empty())
				Message(_("No trusted SSH host key. Test the connection to set it up."));
			else
				RunManual(false);
			break;
		case Action::Last:
			Message(LastSuccessfulSync());
			break;
		case Action::Status:
			Poll();
			Message(StatusText());
			break;
		default:
			break;
		}
		if (static_cast<Action>(rows[focus]->m_value) <= Action::Retention) {
			ReloadPassword();
			if (!SaveSettings())
				Message(_("Unable to read or write local save synchronization data."));
		}
	}
}

} // namespace devilution::save_sync
