#pragma once

#include <array>

namespace devilution {

struct QuickMessage {
	/** Config variable names for quick message */
	const char *const key;
	/** Default quick message */
	const char *const message;
};

extern std::array<QuickMessage, 10> QuickMessages;

/** Default texts in Hellfire for the first quick messages, the rest are the same as in Diablo */
extern const std::array<const char *, 4> QuickMessagesHellfire;

} // namespace devilution
