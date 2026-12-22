#pragma once

#ifdef DEVILUTIONX_SFTP_SYNC
#include <optional>
#include <string>
#include <string_view>

#include "save_sync/sftp_backend.hpp"

namespace devilution::save_sync {

Settings &GetSettings();
bool SaveSettings();
bool SavePassword(std::string_view password);
void ReloadPassword();
std::string_view StatusText();
std::string LastSuccessfulSync();

// These functions are called on the game's main thread only.
void UiSettings();
ConflictChoice UiConflictChoice(std::string_view localTimestamp, std::string_view serverTimestamp);
bool UiConfirmServerRestore(std::string_view localTimestamp);
enum class LockChoice { Retry,
	Recover,
	Cancel };
LockChoice UiLockedChoice();
void PrepareSettings();
void RunManual(bool testOnly);
// An explicit main-menu action; no credentials or save files are transferred.
std::optional<std::string> DiscoverHostKey();
bool BeforeCharacterSelection();
void OnSaveCompleted(uint64_t errorsBefore);
void Poll();
bool NeedsExitFlush();
void FlushBeforeExit();

} // namespace devilution::save_sync
#endif
