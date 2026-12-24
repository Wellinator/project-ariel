/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's --seconds rule (launcher/run_end.h, sdk/PROPOSAL-boot-to-launcher.md
 * 2A), CPU only:
 *   - 0 is accepted and means no end; a title's time added to "no end" keeps it no end;
 *   - more than 0 up to 3600 accepted, the end start + S; a title's time moves it;
 *   - negative, more than 3600 and NaN refused.
 * Control: the plain add the launcher used before (t_end += title time) applied to "no end" wraps
 * to a past end, and the check below sees it.
 */
#include <math.h>
#include <stdio.h>

#include "launcher/run_end.h"

static int fails;
static void check(int ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]" : "[FAIL]", what);
	fails += !ok;
}

/* "the menu is still on" at now, as the launcher's loop asks it */
static int on_at(uint64_t end, uint64_t now) { return now < end; }

int main(void)
{
	const uint64_t start = 5000000000ull, title = 120000000000ull;     /* 5 s, a 120 s title */

	check(run_seconds_ok(0), "--seconds 0 accepted");
	check(run_seconds_ok(30) && run_seconds_ok(3600) && run_seconds_ok(0.5), "--seconds 30, 3600, 0.5 accepted");
	check(!run_seconds_ok(-1) && !run_seconds_ok(3600.5) && !run_seconds_ok(NAN), "--seconds -1, 3600.5, NaN refused");

	uint64_t e = run_end_ns(start, 0);
	check(e == RUN_END_NEVER && on_at(e, UINT64_MAX - 1), "--seconds 0: no end");
	e = run_end_later(e, title);
	check(e == RUN_END_NEVER, "--seconds 0: a title's time keeps it no end");

	e = run_end_ns(start, 30);
	check(e == start + 30000000000ull && on_at(e, start + 29999999999ull) && !on_at(e, start + 30000000000ull),
	      "--seconds 30: the end 30 s after the start");
	check(run_end_later(e, title) == e + title, "--seconds 30: a title's time moves the end by that time");

	/* the control: the old plain add on "no end" */
	/* (the return from the title at 125 s, the next frame at 200 s: the plain add's end is about
	 * 120 s of the clock, already past, so the menu would quit right after the title) */
	const uint64_t wrapped = RUN_END_NEVER + title, later = 200000000000ull;
	check(!on_at(wrapped, later) && on_at(run_end_later(RUN_END_NEVER, title), later),
	      "control: the plain add on no end wraps to a past end (seen), the saturating one does not");

	printf("run_end_test: %d failure(s)\n", fails);
	return fails != 0;
}
