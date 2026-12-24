// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceRandom (the console's random number service).
 *
 * sceRandomGetRandomNumber(buf, size): AnyPS5 6c1efc7 core/libs/prx/libSceRandom/Export.cpp:10-29
 * (level 3): a null buffer or more than 64 bytes answers 0x817C0016; otherwise the bytes come from
 * the host's entropy. Ariel: getrandom. An unwritable buffer (AnyPS5: the same error) is not
 * detected; the title would fault instead.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/random.h>

#include "process.h"

#define RANDOM_ERROR_INVALID ((int)0x817C0016u)
#define RANDOM_MAX_SIZE      64u

int sceRandomGetRandomNumber(void *buf, size_t size)
{
	ARIEL_CALL_HOT("%p, %zu", buf, size);
	if (!buf || size > RANDOM_MAX_SIZE)
		return RANDOM_ERROR_INVALID;
	size_t got = 0;
	while (got < size) {
		ssize_t r = getrandom((uint8_t *)buf + got, size - got, 0);
		if (r > 0)
			got += (size_t)r;
		else if (errno != EINTR)
			ariel_stop("sceRandomGetRandomNumber: getrandom failed\n");
	}
	return 0;
}
