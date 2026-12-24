/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - when the launcher's menu ends (sdk/PROPOSAL-boot-to-launcher.md, 2A).
 *
 * --seconds S: the menu ends S seconds after it starts, the titles' time not counted (each
 * return from a title moves the end by the title's time). --seconds 0: no end, the launcher runs
 * until SIGTERM / SIGINT, the form PID 1 starts on the image. RUN_END_NEVER is the "no end"
 * value; moving it keeps it (a saturating add), so a title's time never wraps it into a past end.
 */
#ifndef ARIEL_LAUNCHER_RUN_END_H
#define ARIEL_LAUNCHER_RUN_END_H

#include <stdbool.h>
#include <stdint.h>

#define RUN_END_NEVER   UINT64_MAX
#define RUN_SECONDS_MAX 3600.0

/* --seconds' range: 0 (no end) or more than 0 up to an hour */
static inline bool run_seconds_ok(double s) { return s == 0 || (s > 0 && s <= RUN_SECONDS_MAX); }

/* the end in the clock of ariel_now_ns(): RUN_END_NEVER for 0 */
static inline uint64_t run_end_ns(uint64_t start_ns, double seconds)
{
	return seconds == 0 ? RUN_END_NEVER : start_ns + (uint64_t)(seconds * 1e9);
}

/* the end moved later by by_ns (a title's time), saturating at RUN_END_NEVER */
static inline uint64_t run_end_later(uint64_t end_ns, uint64_t by_ns)
{
	return end_ns > RUN_END_NEVER - by_ns ? RUN_END_NEVER : end_ns + by_ns;
}

#endif
