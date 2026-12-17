/**
 * @file mpq/mpq_io_guard.hpp
 *
 * Wraps reads from MPQ archives so that platforms with a sleep mode can
 * reopen archive files after waking (see platform/psp/power.hpp).
 */
#pragma once

#include <mpqfs/mpqfs.h>

#ifdef PSP
#include "platform/psp/power.hpp"
#endif

namespace devilution {

#ifdef PSP
using MpqIoScope = psp::FileIoScope;
#else
struct MpqIoScope {
	[[nodiscard]] bool SleptDuringIo() const { return false; }
};
#endif

/**
 * @brief Runs an MPQ read, retrying once if it failed because the system went
 * to sleep while it was in progress.
 */
template <typename Fn>
mpqfs_error_code RunMpqIo(Fn &&fn)
{
	for (int attempt = 0;; ++attempt) {
		MpqIoScope scope;
		const mpqfs_error_code code = fn();
		if (code == MPQFS_OK || attempt != 0 || !scope.SleptDuringIo())
			return code;
	}
}

} // namespace devilution
