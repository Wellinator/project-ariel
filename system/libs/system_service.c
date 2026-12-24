// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceSystemService, the console's settings and system state as a title sees them
 * (research/libSceSystemService-spec.md). Title A's modules import twenty functions, all
 * here; sceSystemServiceLoadExec ends the title on "exit" and stops on another executable.
 *
 * Sources, evidence level 3, read only: AnyPS5 6c1efc7 core/libs/prx/libSceSystemService (Export.cpp,
 * SystemService.hpp:16-43), the records in core/libs/SceTypes.hpp:2186-2217, and its notes
 * docs/dev/debt/libSceSystemService.md (note :74: values taken on a PS5, firmware 13.40, with a
 * retail title running).
 *
 * Ariel's console state: no system UI overlays the title, nothing runs in the background, no
 * event is pending, the output is SDR (VideoOut, research/libSceVideoOut-spec.md). The settings a
 * person chooses (language, date and time formats) are fixed until the launcher's Settings carry
 * them: English (United States), month-day-year, 12-hour; the time zone is the board's.
 */
#define _GNU_SOURCE
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "frame_ring.h"
#include "process.h"

#define SS_OK                   0
#define SS_ERROR_PARAMETER      ((int)0x80a10003u)
#define SS_ERROR_NO_EVENT       ((int)0x80a10004u)

#define SS_PARAM_LANG           1
#define SS_PARAM_DATE_FORMAT    2
#define SS_PARAM_TIME_FORMAT    3
#define SS_PARAM_TIME_ZONE      4
#define SS_PARAM_SUMMERTIME     5
#define SS_PARAM_SYSTEM_NAME    6
#define SS_PARAM_400            400
#define SS_MAX_SYSTEM_NAME      65

#define SS_LANG_ENGLISH_US      1       /* the PS4 SDK's language numbers (AnyPS5 note :70) */
#define SS_DATE_MMDDYYYY        2       /* 0 YYYYMMDD, 1 DDMMYYYY, 2 MMDDYYYY (note :75) */
#define SS_TIME_12HOUR          0       /* 0 12-hour, 1 24-hour (note :75) */

/* The registry ids 100..111, 200..213 and 300: a retail PS5 (firmware 13.40) answered 0 and wrote
 * 4 bytes for each, measured inside a retail title by remote calls on 2026-10-19 and in a sweep of
 * ids 0..2048 on 2026-10-23 (rank 4, as AnyPS5's note on libSceSystemService reports;
 * research/clean-room/misc.md 3.8). Their meanings are unknown, so every title gets that console's
 * values: 0 unless registry_value names another. */
static bool registry_id(int id)
{
	return (id >= 100 && id <= 111) || (id >= 200 && id <= 213) || id == 300;
}

static int32_t registry_value(int id)
{
	switch (id) {
	case 101: case 209:             return 1;
	case 102:                       return 2;
	case 103: case 107: case 109:   return 100;
	case 104: case 110:             return 0x20202;
	case 210:                       return 71;
	default:                        return 0;
	}
}

struct ss_status {              /* SystemServiceStatus (SceTypes.hpp:2186-2192), 136 bytes */
	int32_t event_num;
	bool is_system_ui_overlaid;
	bool is_in_background_execution;
	bool is_vr_play_area_overlaid;
	uint8_t reserved[127];
};
_Static_assert(sizeof(struct ss_status) == 136, "SystemServiceStatus");

struct ss_safe_area {           /* SystemServiceDisplaySafeAreaInfo (SceTypes.hpp:2199-2202) */
	float ratio;
	uint8_t reserved[128];
};

struct ss_tone_map {            /* SystemServiceHdrToneMapLuminance (SceTypes.hpp:2213-2217) */
	float max_full_frame_tone_map_luminance;
	float max_tone_map_luminance;
	float min_tone_map_luminance;
};

struct ss_player_dialog {       /* SystemServicePlayerDialogParam (SceTypes.hpp:2204-2211), 64 bytes */
	uint64_t size;
	int32_t mode;
	int32_t user_id;
	uint64_t target_account_id;
	uint8_t reserved[40];
};
_Static_assert(sizeof(struct ss_player_dialog) == 64, "SystemServicePlayerDialogParam");

/* SDR output: the tone-map peak and full-frame luminance 100 nits, the minimum 0 (AnyPS5
 * Export.cpp:405-415 with ToneMapLuminance.hpp:6 for a display without HDR) */
int sceSystemServiceGetHdrToneMapLuminance(struct ss_tone_map *l)
{
	ARIEL_CALL("%p", (void *)l);
	if (!l)
		return SS_ERROR_PARAMETER;
	l->max_full_frame_tone_map_luminance = 100.0f;
	l->max_tone_map_luminance = 100.0f;
	l->min_tone_map_luminance = 0.0f;
	return SS_OK;
}

/* no event pending, no background execution (Export.cpp:425-431); is_system_ui_overlaid while the
 * system's menu is over the title (the launcher's status page, frame_ring.h;
 * sdk/PROPOSAL-home-menu-over-title.md 3A, the field's meaning from its name: Kyty and AnyPS5 always
 * answer 0) */
int sceSystemServiceGetStatus(struct ss_status *s)
{
	ARIEL_CALL_HOT("%p", (void *)s);
	if (!s)
		return SS_ERROR_PARAMETER;
	memset(s, 0, sizeof *s);
	s->is_system_ui_overlaid = (ariel_system_flags(g_ariel.system_page) & ARIEL_SYS_UI_OVERLAID) != 0;
	return SS_OK;
}

int sceSystemServiceReceiveEvent(void *ev)
{
	ARIEL_CALL_HOT("%p", ev);
	return ev ? SS_ERROR_NO_EVENT : SS_ERROR_PARAMETER;
}

/* the whole screen is safe: ratio 1 (Export.cpp:392-399) */
int sceSystemServiceGetDisplaySafeAreaInfo(struct ss_safe_area *i)
{
	ARIEL_CALL("%p", (void *)i);
	if (!i)
		return SS_ERROR_PARAMETER;
	memset(i, 0, sizeof *i);
	i->ratio = 1.0f;
	return SS_OK;
}

/* ParamGetInt (Export.cpp:550-568, note :74): 1-5 and 400 the settings, 100-111 / 200-213 / 300 the
 * measured values; every other id and a null pointer PARAMETER without writing (measured) */
int sceSystemServiceParamGetInt(int id, int32_t *v)
{
	ARIEL_CALL("%d, %p", id, (void *)v);
	if (!v)
		return SS_ERROR_PARAMETER;
	time_t now = time(NULL);
	struct tm lt;
	switch (id) {
	case SS_PARAM_LANG:
	case SS_PARAM_400:
		*v = SS_LANG_ENGLISH_US;
		return SS_OK;
	case SS_PARAM_DATE_FORMAT:
		*v = SS_DATE_MMDDYYYY;
		return SS_OK;
	case SS_PARAM_TIME_FORMAT:
		*v = SS_TIME_12HOUR;
		return SS_OK;
	case SS_PARAM_TIME_ZONE:        /* minutes east of UTC, without daylight saving (AnyPS5 HostTimeZone) */
	case SS_PARAM_SUMMERTIME:
		if (!localtime_r(&now, &lt))
			return SS_ERROR_PARAMETER;
		if (id == SS_PARAM_SUMMERTIME)
			*v = lt.tm_isdst > 0;
		else
			*v = (int32_t)(lt.tm_gmtoff / 60) - (lt.tm_isdst > 0 ? 60 : 0);
		return SS_OK;
	}
	if (!registry_id(id))
		return SS_ERROR_PARAMETER;
	*v = registry_value(id);
	return SS_OK;
}

/* ParamGetString: only the system name, into a buffer of at least 65 bytes (Export.cpp:570-579);
 * AnyPS5 answers "PS5", Ariel its own console's name */
int sceSystemServiceParamGetString(int id, char *buf, size_t n)
{
	ARIEL_CALL("%d, %p, %zu", id, (void *)buf, n);
	if (id != SS_PARAM_SYSTEM_NAME || !buf || n < SS_MAX_SYSTEM_NAME)
		return SS_ERROR_PARAMETER;
	memset(buf, 0, n);
	memcpy(buf, "Ariel", 6);
	return SS_OK;
}

/* the calls that ask the system UI for something Ariel has none of yet: success, nothing shown
 * (Export.cpp:388-390, 546-548, 581-583, 592-599, 637-643, 662-668; notes :49, :54) */
int sceSystemServiceHideSplashScreen(void) { ARIEL_CALL(""); return SS_OK; }
int sceSystemServicePowerTick(void) { ARIEL_CALL_HOT(""); return SS_OK; }
int sceSystemServiceDisableNoticeScreenSkipFlagAutoSet(void) { ARIEL_CALL(""); return SS_OK; }
int sceSystemServiceSetNoticeScreenSkipFlag(void) { ARIEL_CALL(""); return SS_OK; }
int sceSystemServiceDisableMusicPlayer(void) { ARIEL_CALL(""); return SS_OK; }
int sceSystemServiceReenableMusicPlayer(void) { ARIEL_CALL(""); return SS_OK; }
int sceSystemServiceShowControllerSettings(void) { ARIEL_CALL(""); return SS_OK; }
int sceSystemServiceOpenChallengeActivity(void) { ARIEL_CALL(""); return SS_OK; }
int sceSystemServiceOpenTournamentOccurrence(const void *p) { ARIEL_CALL("%p", p); return SS_OK; }
int sceSystemServiceReportAbnormalTermination(const void *info)
{
	ARIEL_CALL("%p", info);
	printf("[system] the title reports an abnormal termination\n");
	return SS_OK;
}

int sceSystemServiceGetNoticeScreenSkipFlag(bool *v)
{
	ARIEL_CALL("%p", (void *)v);
	if (!v)
		return SS_ERROR_PARAMETER;
	*v = false;
	return SS_OK;
}

/* the player dialog's parameter: size 64, user -1, the rest zero (Export.cpp:601-606); a null
 * pointer is thrown at there (unmeasured): the run stops. Launching it: PARAMETER for null,
 * else success with nothing shown (note :54). */
void sceSystemServiceInitializePlayerDialogParam(struct ss_player_dialog *p)
{
	ARIEL_CALL("%p", (void *)p);
	if (!p)
		ariel_stop("sceSystemServiceInitializePlayerDialogParam: a null parameter (not measured)\n");
	memset(p, 0, sizeof *p);
	p->size = sizeof *p;
	p->user_id = -1;
}

int sceSystemServiceLaunchPlayerDialog(const void *p)
{
	ARIEL_CALL("%p", p);
	return p ? SS_OK : SS_ERROR_PARAMETER;
}

void ariel_status(const char *msg);     /* a line the bench reads, flushed */
/* trap.c (fix A, research/teardown-freeze.md): the GPU buffers already handed over carried out
 * before the exit, at most 3 s; weak: this file's tests do not link trap.c */
void ariel_stop_settle(void) __attribute__((weak));

/* LoadExec(path, argv): the title asks the console to end it and start an executable in its
 * place (AnyPS5 Export.cpp:374-386, level 3; its note: the list holds only arguments, a first
 * entry becomes the whole argv). A null or empty path PARAMETER. "exit" ends the title: the shell
 * closes it, so neither the title's atexit handlers nor its streams run (AnyPS5 ends it without the
 * handlers); title H quits this way (eboot+0xbb9d3, "exit" and a null list). Any other path is a
 * new executable: title A builds "/app0/<name>" and an argument list (eboot+0x67f61a), title C
 * passes an argument list and its first entry as the path (eboot+0x18c48). Starting it needs
 * ariel-run to replace itself with a run of that executable, which it cannot do yet: the run
 * stops, named, with the path and the arguments. */
int sceSystemServiceLoadExec(const char *path, const char *const *argv)
{
	ARIEL_CALL("%p, %p", (const void *)path, (const void *)argv);
	if (!path || !*path)
		return SS_ERROR_PARAMETER;
	if (!strcmp(path, "exit")) {
		ariel_status("[exit] the title asked LoadExec(\"exit\"); the run ends\n");
		if (ariel_stop_settle)
			ariel_stop_settle();
		_exit(0);
	}
	char msg[1024];
	int n = snprintf(msg, sizeof msg, "sceSystemServiceLoadExec(\"%.256s\"): starting another "
	                 "executable is not supported yet; arguments:", path);
	for (int i = 0; argv && argv[i] && i < 8 && n > 0 && (size_t)n < sizeof msg; i++)
		n += snprintf(msg + n, sizeof msg - n, " \"%.64s\"", argv[i]);
	if (n > 0 && (size_t)n < sizeof msg - 1)
		snprintf(msg + n, sizeof msg - n, "%s\n", argv ? "" : " (none)");
	else
		msg[sizeof msg - 2] = '\n', msg[sizeof msg - 1] = 0;
	ariel_stop(msg);
	return SS_ERROR_PARAMETER;      /* not reached */
}
