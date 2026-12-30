#pragma once

namespace devilution {

/**
 * @brief Closes the activity and ends the process.
 *
 * No destructors or atexit handlers are run, so anything that needs to be saved must be written before calling this.
 */
void QuitAndroidApp();

} // namespace devilution
