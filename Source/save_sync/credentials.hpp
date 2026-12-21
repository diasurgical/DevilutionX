#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace devilution::save_sync {

// Passwords/passphrases are never written to the game's configuration.
// A platform without a credential store can use session-only credentials.
std::optional<std::string> LoadSecret(const std::string &id);
bool StoreSecret(const std::string &id, std::string_view secret);
void SetSecretInput(bool enabled);

} // namespace devilution::save_sync
