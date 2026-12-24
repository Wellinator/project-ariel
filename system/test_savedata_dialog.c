// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/savedata_dialog.c against research/libSceSaveDataDialog-spec.md.
 * The test plays the launcher on the dialog page (libs/dialog_page.h on a second mapping of the same
 * memfd) with the launcher's own rules (shell/launcher/dialog_host.h, kinds 1 to 5 shown) and its own
 * record test (system/libs/savedata_param.h sd_save_has, the shared reader of a save's metadata, over
 * metadata fixtures in a temporary root), raw answers where a case needs one the rules never write.
 * Checked: the list (mode 1: the request's fields, the player's choice, Back, the empty list, the
 * result record), the progress bar (mode 5: SetValue, Inc and its stop at 100, the bar block, the
 * title's Close), every state rule and error code, Close and Terminate through abort_seq, and the
 * named stops, each in a forked child that must stop at the call under test with the stop it names.
 * Mode 3, the system message (amendment 4, 13A-17A; amendment 5, 25A): the page's fields per type
 * (sys_type, disp_type, sys_value, button_type, new_item, the names), OK, YES and NO pressed on the
 * launcher's rules, the status sequence (and title D's: UpdateStatus only). Modes 1 and 5 as title F
 * builds them (amendment 5, 19A-24A): its list per dispType (newItem with and without its icon,
 * focusPos 0 and 6, itemStyle 1, back 0; a name with no save not a row), a save chosen (param from
 * its metadata, user_param @0x500), the new item row (dirName empty, param untouched), Back; its bar
 * (progBarParam, dirName NULL with dirNameNum 1, SetValue 0..100, its end and the message after it).
 * Titles D's, E's, F's and one more title's requests are replayed byte for byte as their call sites
 * build them (research/libSceSaveDataDialog-spec/mode3-facts.md, modes15-facts.md, the spec's "How
 * the titles call it") and pass the launcher's real rules. Every case runs in its own child (a fresh
 * library); the counts are shared. No case needs DLG_CTL_SAVE_ANY_MODE (the launcher's rules meet
 * every request the library sends since amendments 4 and 5); one uses the launcher's control
 * DLG_CTL2_SAVE_NO_FILTER (a name with no record shown as a row) to show that the library stops on a
 * save chosen without whole parameters. Run by `make -C system check`, also against savedata_dialog.c built
 * with SAVEDATA_DIALOG_MUTATION 1..100, each of which must fail here. Exit 0 = every expectation held.
 */
#define _GNU_SOURCE
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <ftw.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"
#include "dialog_page.h"
#include "../shell/launcher/dialog_host.h"
#include "savedata_param.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

struct counts { int checks, bad; };
static struct counts *g_n;                      /* shared by every child */
static volatile int g_armed;                    /* the child reached the call under test */
static const char *g_want;                      /* the words the stop under test must carry */
void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	if (!g_armed)
		_exit(8);
	_exit(!g_want || strstr(why, g_want) ? 7 : 6);
}

/* the running title's id and the system root (kernel_file.c in the runtime): a test id and a
 * temporary root holding the metadata fixtures */
#define TITLE_ID "PPSA01234"
#define SYS_USER 0x10000001
static char g_root[64];
const char *ariel_title_id(void) { return TITLE_ID; }
int ariel_root_path(char *out, size_t n, const char *console)
{
	const int l = snprintf(out, n, "%s%s", g_root, console);
	return l < 0 || (size_t)l >= n ? -1 : 0;
}

void ariel_ime_dialog_page_setup(void);
int sceSaveDataDialogInitialize(void);
int sceSaveDataDialogOpen(const void *param);
int sceSaveDataDialogUpdateStatus(void);
int sceSaveDataDialogGetStatus(void);
int sceSaveDataDialogGetResult(void *result);
int sceSaveDataDialogClose(const void *param);
int sceSaveDataDialogTerminate(void);
int sceSaveDataDialogProgressBarSetValue(int32_t target, uint32_t rate);
int sceSaveDataDialogProgressBarInc(int32_t target, uint32_t delta);

#define NONE 0
#define INITIALIZED 1
#define RUNNING 2
#define FINISHED 3
/* SaveDataDialog.hpp:7-14 */
#define NOT_INITIALIZED     ((int)0x80B80003u)
#define ALREADY_INITIALIZED ((int)0x80B80004u)
#define NOT_FINISHED        ((int)0x80B80005u)
#define NOT_RUNNING         ((int)0x80B8000Bu)
#define ARG_NULL            ((int)0x80B8000Du)

typedef char name_t[ARIEL_DIALOG_SAVE_NAME];
struct items {                                  /* 0x60 bytes (H's and S's order, title F's writes) */
	int32_t user_id, pad0_;
	const void *title_id;
	const name_t *dir_name;
	uint32_t dir_name_num, pad1_;
	const void *new_item;                   /* @0x20 */
	int32_t focus_pos, pad2_;               /* @0x28 */
	const char *focus_name;                 /* @0x30 */
	int32_t item_style;                     /* @0x38 */
	uint8_t reserved[0x60 - 0x3c];
};
_Static_assert(sizeof(struct items) == 0x60 && offsetof(struct items, item_style) == 0x38, "0x60");
struct new_item {                               /* 0x38 bytes (H, S) */
	const char *title;
	const void *icon;
	uint64_t icon_size;
	uint8_t reserved[32];
};
_Static_assert(sizeof(struct new_item) == 0x38, "0x38");
struct prog_bar {                               /* 0x30 bytes (H, S) */
	uint32_t bar_type, pad_;
	const char *msg;
	int32_t sys_type;
	uint8_t reserved[28];
};
_Static_assert(sizeof(struct prog_bar) == 0x30, "0x30");
struct result {                                 /* 0x48 bytes, as title E zeroes it */
	int32_t mode, result, button_id, pad_;
	name_t *dir_name;
	void *param;
	void *user_data;
	uint8_t reserved[0x48 - 0x28];
};
_Static_assert(sizeof(struct result) == 0x48, "0x48");
struct param { unsigned char b[0x98]; };

static void expect(const char *what, long long got, long long want)
{
	__atomic_add_fetch(&g_n->checks, 1, __ATOMIC_RELAXED);
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		fflush(stdout);
		__atomic_add_fetch(&g_n->bad, 1, __ATOMIC_RELAXED);
	}
}

/* the launcher: a fresh page with its header (or none), passed in ARIEL_DIALOG_FD; its rules with
 * kind 5 shown and the record test of the shared reader (sd_save_has under the test's root) */
static struct ariel_dialog_page *g_l;
static struct dlg_host g_h;
static struct osk g_k;
static bool test_has(void *ctx, int32_t user, const char *name, uint32_t len)
{
	(void)ctx;
	return sd_save_has(g_root, user, TITLE_ID, name, len);
}
static void host2(unsigned shows, unsigned ctl, unsigned ctl2)
{
	dlg_host_init2(&g_h, shows, ctl, ctl2);
	dlg_host_save_has(&g_h, test_has, NULL);
}
static void make_page(int with_header)
{
	int fd = memfd_create("ariel-savedata-dialog-test", 0);
	g_l = fd < 0 ? NULL : ariel_dialog_page_map(fd);
	if (!g_l) {
		printf("[bad] no page\n");
		_exit(9);
	}
	if (with_header)
		ariel_dialog_page_init(g_l);
	char v[16];
	snprintf(v, sizeof v, "%d", fd);
	setenv(ARIEL_DIALOG_FD_ENV, v, 1);
	ariel_ime_dialog_page_setup();
	host2(DLG_SHOWS_ALL | DLG_SHOWS_SAVE, 0, 0);    /* kind 5 not in DLG_SHOWS_ALL: the launcher adds it */
}

static void put32(struct param *p, unsigned at, uint32_t v) { memcpy(p->b + at, &v, 4); }
static void put64(struct param *p, unsigned at, uint64_t v) { memcpy(p->b + at, &v, 8); }
static void putp(struct param *p, unsigned at, const void *v) { memcpy(p->b + at, &v, 8); }

/* a parameter as titles D and E build it (the base's size 0x30 @0, the size 0x98 @0x30, the mode
 * @0x34, the items @0x48), with dispType 2 (LOAD) @0x38 and userData @0x70 */
static struct items g_it;
static name_t g_names[300];
static int g_user_data;
static struct param prm(int32_t mode, int32_t user, uint32_t count)
{
	struct param p;
	memset(&p, 0, sizeof p);
	put64(&p, 0, 0x30);
	put32(&p, 0x2c, 0xC0D1A109u);
	put32(&p, 0x30, 0x98);
	put32(&p, 0x34, (uint32_t)mode);
	put32(&p, 0x38, 2);
	memset(&g_it, 0, sizeof g_it);
	g_it.user_id = user;
	g_it.dir_name = count ? g_names : NULL;
	g_it.dir_name_num = count;
	putp(&p, 0x48, &g_it);
	putp(&p, 0x70, &g_user_data);
	return p;
}
static int open_list(int32_t user, uint32_t count)
{
	struct param p = prm(ARIEL_SAVE_MODE_LIST, user, count);
	return sceSaveDataDialogOpen(&p);
}
static int open_bar(int32_t user)
{
	struct param p = prm(ARIEL_SAVE_MODE_PROGRESS, user, 1);
	return sceSaveDataDialogOpen(&p);
}
static const unsigned char g_close[0x24];       /* title E's close parameter, 0x24 zeroed bytes */

/* every case in its own child; a stop: 7 once armed with the wanted words (wanted only by stop
 * cases), 6 armed with other words, 8 before */
static void run_case(const char *what, void (*body)(void), int want_stop)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		g_armed = 0;
		g_want = NULL;
		strcpy(g_names[0], "SAVE0");
		g_names[1][0] = 0;              /* an empty name: not a row */
		strcpy(g_names[2], "SAVE2");
		strcpy(g_names[3], "SAVE3");
		make_page(1);
		body();
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	char w[200];
	snprintf(w, sizeof w, "%s: %s", what, want_stop ? "stops at the call under test, with its words" :
		 "runs with no stop");
	expect(w, WIFEXITED(st) ? WEXITSTATUS(st) : -1, want_stop ? 7 : 0);
}
#define ARM(words) (g_want = (words), g_armed = 1)

static struct result fresh_result(name_t *buf)
{
	struct result r;
	memset(&r, 0xa5, sizeof r);
	r.dir_name = buf;
	r.param = NULL;
	if (buf)
		memset(*buf, 0xa5, sizeof *buf);
	return r;
}
static int all_bytes(const void *p, size_t n, unsigned char v)
{
	for (size_t i = 0; i < n; i++)
		if (((const unsigned char *)p)[i] != v)
			return 0;
	return 1;
}
/* the metadata fixtures: SAVE0, SAVE2, SAVE3 (g_fix[0], [2], [3]), each its own texts, mtime and
 * user_param @0x500 = 10 + its number, the record as the shared reader gives it back */
static unsigned char g_fix[4][1328];
static uint32_t user_param(const void *p)
{
	uint32_t v;
	memcpy(&v, (const unsigned char *)p + offsetof(struct sd_param, user_param), 4);
	return v;
}

/* --------------------------------------- the cases --------------------------------------- */

/* mode 1: the list, the player chooses the second row */
static void c_list(void)
{
	expect("UpdateStatus before Initialize", sceSaveDataDialogUpdateStatus(), NONE);
	expect("Initialize", sceSaveDataDialogInitialize(), 0);
	expect("UpdateStatus initialized", sceSaveDataDialogUpdateStatus(), INITIALIZED);
	expect("Open, mode 1", open_list(0x1234, 4), 0);
	expect("UpdateStatus running", sceSaveDataDialogUpdateStatus(), RUNNING);
	expect("the launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("kind 5", g_h.kind, ARIEL_DLG_KIND_SAVE);
	expect("user", g_h.user, 0x1234);
	expect("mode 1", g_h.mode, ARIEL_SAVE_MODE_LIST);
	expect("disp_type 2 as given", g_h.disp_type, 2);
	expect("save_count as given", g_h.save_count, 4);
	expect("name 0", strcmp(g_h.save_names[0], "SAVE0"), 0);
	expect("name 1 empty", g_h.save_names[1][0], 0);
	expect("name 3", strcmp(g_h.save_names[3], "SAVE3"), 0);
	expect("three rows (the empty name is none)", g_h.save_rows, 3);
	expect("still running", sceSaveDataDialogGetStatus(), RUNNING);
	name_t buf;
	struct result r = fresh_result(&buf);
	expect("GetResult while running", sceSaveDataDialogGetResult(&r), NOT_FINISHED);
	dlg_host_save_act(&g_h, g_l, DLG_MSG_NEXT);
	expect("the player chooses SAVE2", dlg_host_save_act(&g_h, g_l, DLG_MSG_CHOOSE), 1);
	expect("GetStatus takes the answer", sceSaveDataDialogGetStatus(), FINISHED);
	expect("UpdateStatus finished", sceSaveDataDialogUpdateStatus(), FINISHED);
	expect("GetResult", sceSaveDataDialogGetResult(&r), 0);
	expect("result mode", r.mode, ARIEL_SAVE_MODE_LIST);
	expect("result OK", r.result, 0);
	expect("buttonId OK", r.button_id, 1);
	expect("the chosen name", strcmp(buf, "SAVE2"), 0);
	expect("the name's tail zeroed", buf[31], 0);
	expect("userData given back", (long long)(uintptr_t)r.user_data, (long long)(uintptr_t)&g_user_data);
	expect("the record's tail untouched", r.reserved[0], 0xa5);
	/* no dirName buffer: the rest still filled */
	struct result r2 = fresh_result(NULL);
	expect("GetResult, no dirName", sceSaveDataDialogGetResult(&r2), 0);
	expect("its buttonId", r2.button_id, 1);
	expect("Close when finished", sceSaveDataDialogClose(g_close), NOT_RUNNING);
	/* again, from finished: a new request */
	const uint32_t seq1 = g_h.cur;
	expect("Open from finished", open_list(0x5678, 1), 0);
	expect("the launcher opens the second", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("a new request", g_h.cur != seq1, 1);
	expect("second user", g_h.user, 0x5678);
	expect("one name", g_h.save_count, 1);
	expect("the player chooses SAVE0", dlg_host_save_act(&g_h, g_l, DLG_MSG_CHOOSE), 1);
	r = fresh_result(&buf);
	expect("GetResult, second", sceSaveDataDialogGetResult(&r), 0);
	expect("second name", strcmp(buf, "SAVE0"), 0);
	expect("Terminate", sceSaveDataDialogTerminate(), 0);
	expect("UpdateStatus after Terminate", sceSaveDataDialogUpdateStatus(), NONE);
	expect("Initialize again", sceSaveDataDialogInitialize(), 0);
}

/* mode 1, Back: result 1 (canceled), buttonId 0, the buffer zeroed */
static void c_back(void)
{
	sceSaveDataDialogInitialize();
	open_list(1, 4);
	dlg_host_poll(&g_h, g_l, &g_k);
	expect("Back ends it", dlg_host_save_act(&g_h, g_l, DLG_MSG_BACK), 1);
	name_t buf;
	struct result r = fresh_result(&buf);
	expect("GetResult after Back", sceSaveDataDialogGetResult(&r), 0);
	expect("result canceled", r.result, 1);
	expect("buttonId 0", r.button_id, 0);
	for (unsigned i = 0; i < sizeof buf; i++)
		if (buf[i]) {
			expect("the buffer zeroed after Back", i, -1);
			break;
		}
}

/* mode 1, an empty list: the OK row, result OK, no name */
static void c_empty(void)
{
	sceSaveDataDialogInitialize();
	expect("Open, no names", open_list(1, 0), 0);
	expect("the launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("no names", g_h.save_count, 0);
	expect("OK on the empty list", dlg_host_save_act(&g_h, g_l, DLG_MSG_CHOOSE), 1);
	name_t buf;
	struct result r = fresh_result(&buf);
	expect("GetResult", sceSaveDataDialogGetResult(&r), 0);
	expect("result OK", r.result, 0);
	expect("buttonId 1", r.button_id, 1);
	expect("no name", buf[0], 0);
}

static uint32_t page_rate(uint32_t *req)
{
	uint32_t seq = 0, rate = 0, n = 0;
	uint8_t b[ARIEL_DIALOG_MSG_MAX];
	if (!ariel_dialog_bar_read(g_l, &seq, req, &rate, b, &n))
		return 0xdead;
	return rate;
}

/* mode 5: the bar, moved by SetValue and Inc, closed by the title */
static void c_bar(void)
{
	sceSaveDataDialogInitialize();
	expect("Open, mode 5", open_bar(7), 0);
	expect("the launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("mode 5", g_h.mode, ARIEL_SAVE_MODE_PROGRESS);
	expect("user", g_h.user, 7);
	const uint32_t seq = g_h.cur;
	uint32_t req = 0;
	expect("SetValue 30", sceSaveDataDialogProgressBarSetValue(0, 30), 0);
	expect("the bar block's rate", page_rate(&req), 30);
	expect("the bar block's request", req, seq);
	dlg_host_poll(&g_h, g_l, &g_k);
	expect("the launcher shows 30", g_h.bar_rate, 30);
	expect("Inc 50", sceSaveDataDialogProgressBarInc(0, 50), 0);
	expect("80", page_rate(&req), 80);
	expect("Inc 50 again", sceSaveDataDialogProgressBarInc(0, 50), 0);
	expect("stops at 100", page_rate(&req), 100);
	expect("SetValue 100", sceSaveDataDialogProgressBarSetValue(0, 100), 0);
	expect("SetValue 0", sceSaveDataDialogProgressBarSetValue(0, 0), 0);
	expect("0", page_rate(&req), 0);
	dlg_host_poll(&g_h, g_l, &g_k);
	expect("the launcher shows 0", g_h.bar_rate, 0);
	expect("still running (never answered)", sceSaveDataDialogUpdateStatus(), RUNNING);
	expect("Close", sceSaveDataDialogClose(g_close), 0);
	expect("abort_seq", __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE), seq);
	expect("the launcher closes it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_CLOSED);
	expect("finished after Close", sceSaveDataDialogUpdateStatus(), FINISHED);
	expect("SetValue after Close", sceSaveDataDialogProgressBarSetValue(0, 1), NOT_RUNNING);
	expect("Inc after Close", sceSaveDataDialogProgressBarInc(0, 1), NOT_RUNNING);
	expect("Close twice", sceSaveDataDialogClose(g_close), NOT_RUNNING);
	/* a new bar starts at 0 */
	open_bar(7);
	dlg_host_poll(&g_h, g_l, &g_k);
	expect("Inc 5 on a new bar", sceSaveDataDialogProgressBarInc(0, 5), 0);
	expect("5", page_rate(&req), 5);
	const uint32_t seq2 = g_h.cur;
	expect("Terminate while running", sceSaveDataDialogTerminate(), 0);
	expect("Terminate aborts", __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE), seq2);
}

/* the title closes a list (Close while running) */
static void c_close_list(void)
{
	sceSaveDataDialogInitialize();
	expect("Close when initialized", sceSaveDataDialogClose(g_close), NOT_RUNNING);
	open_list(1, 2);
	dlg_host_poll(&g_h, g_l, &g_k);
	const uint32_t seq = g_h.cur;
	expect("Close while running", sceSaveDataDialogClose(g_close), 0);
	expect("abort_seq", __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE), seq);
	expect("the launcher closes it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_CLOSED);
	expect("finished", sceSaveDataDialogGetStatus(), FINISHED);
}

static void c_errors(void)
{
	name_t buf;
	struct result r = fresh_result(&buf);
	expect("Open before Initialize", open_list(1, 1), NOT_INITIALIZED);
	expect("Open NULL before Initialize", sceSaveDataDialogOpen(NULL), NOT_INITIALIZED);
	expect("GetResult before Initialize", sceSaveDataDialogGetResult(&r), NOT_INITIALIZED);
	expect("GetResult NULL before Initialize", sceSaveDataDialogGetResult(NULL), NOT_INITIALIZED);
	expect("Close before Initialize", sceSaveDataDialogClose(g_close), NOT_RUNNING);
	expect("SetValue before Initialize", sceSaveDataDialogProgressBarSetValue(0, 1), NOT_RUNNING);
	expect("Inc before Initialize", sceSaveDataDialogProgressBarInc(0, 1), NOT_RUNNING);
	expect("Terminate before Initialize", sceSaveDataDialogTerminate(), NOT_INITIALIZED);
	expect("GetStatus before Initialize", sceSaveDataDialogGetStatus(), NONE);
	expect("no request before Initialize", g_l->req_seq, 0);
	expect("Initialize", sceSaveDataDialogInitialize(), 0);
	expect("Initialize twice", sceSaveDataDialogInitialize(), ALREADY_INITIALIZED);
	expect("Open NULL", sceSaveDataDialogOpen(NULL), ARG_NULL);
	expect("no request on NULL", g_l->req_seq, 0);
	expect("GetResult NULL", sceSaveDataDialogGetResult(NULL), ARG_NULL);
	expect("GetResult initialized", sceSaveDataDialogGetResult(&r), NOT_FINISHED);
	expect("SetValue initialized", sceSaveDataDialogProgressBarSetValue(0, 1), NOT_RUNNING);
	expect("Open", open_list(1, 1), 0);
	expect("GetResult running", sceSaveDataDialogGetResult(&r), NOT_FINISHED);
	expect("the buffer untouched", (unsigned char)buf[0], 0xa5);
	expect("Terminate", sceSaveDataDialogTerminate(), 0);
	expect("Terminate twice", sceSaveDataDialogTerminate(), NOT_INITIALIZED);
}

/* ------------------------------------- the named stops ------------------------------------- */

static int g_mode, g_var;
static void s_no_page(void)
{
	make_page(0);
	sceSaveDataDialogInitialize();
	ARM("no launcher draws");
	open_list(1, 1);
}
/* one more title's mode 4 request (not D nor E; the spec, "Also read"): errorCodeParam @0x60 (the
 * code @0), one name, a zero animParam */
static void s_other_mode4(void)
{
	sceSaveDataDialogInitialize();
	struct param p = prm(4, 1, 1);
	put32(&p, 0x38, 1);
	static uint8_t anim[0x28];
	static int32_t code[4] = { (int32_t)0x809F0001u };
	putp(&p, 0x40, anim);
	putp(&p, 0x60, code);
	ARM("mode 4 (an error code dialog");
	sceSaveDataDialogOpen(&p);
}
static void s_mode2(void)
{
	sceSaveDataDialogInitialize();
	struct param p = prm(2, 1, 1);
	ARM("mode 2");
	sceSaveDataDialogOpen(&p);
}
/* dispType g_var (0 or 4) on mode g_mode (1 or 5) */
static void s_disp(void)
{
	sceSaveDataDialogInitialize();
	struct param p = prm(g_mode, 1, 1);
	put32(&p, 0x38, (uint32_t)g_var);
	static char want[48];
	snprintf(want, sizeof want, "dispType %d on mode %d", g_var, g_mode);
	ARM(want);
	sceSaveDataDialogOpen(&p);
}
static void s_size(void)
{
	sceSaveDataDialogInitialize();
	struct param p = prm(1, 1, 1);
	put32(&p, 0x30, 0x78);
	ARM("parameter size");
	sceSaveDataDialogOpen(&p);
}
/* a sub-parameter no title read sets on mode g_mode (1 or 5) */
static int g_sub_at;
static void s_sub(void)
{
	sceSaveDataDialogInitialize();
	struct param p = prm(g_mode, 1, 1);
	static uint8_t blob[0x100];
	putp(&p, (unsigned)g_sub_at, blob);
	static char want[48];
	snprintf(want, sizeof want, "mode %d with %s (@0x%x)", g_mode, g_sub_at == 0x50 ? "userMsgParam" :
		 g_sub_at == 0x58 ? "sysMsgParam" : g_sub_at == 0x60 ? "errorCodeParam" : g_sub_at == 0x68 ?
		 "progBarParam" : "wizardParam", g_sub_at);
	ARM(want);
	sceSaveDataDialogOpen(&p);
}
static void s_tail(void)
{
	sceSaveDataDialogInitialize();
	struct param p = prm(1, 1, 1);
	p.b[0x97] = 1;
	ARM("@0x88..0x97");
	sceSaveDataDialogOpen(&p);
}
static void s_items_null(void)
{
	sceSaveDataDialogInitialize();
	struct param p = prm(1, 1, 1);
	putp(&p, 0x48, NULL);
	ARM("NULL items");
	sceSaveDataDialogOpen(&p);
}
/* another title's titleId on mode g_mode (1 or 5) */
static void s_title_id(void)
{
	sceSaveDataDialogInitialize();
	struct param p = prm(g_mode, 1, 1);
	g_it.title_id = "ABCD12345";
	ARM("titleId \"ABCD12345\" is not this title's");
	sceSaveDataDialogOpen(&p);
}
static void s_items_reserved(void)
{
	sceSaveDataDialogInitialize();
	struct param p = prm(1, 1, 1);
	g_it.reserved[0] = 1;
	ARM("the items' @0x3c");
	sceSaveDataDialogOpen(&p);
}
static void s_dirname_null(void)
{
	sceSaveDataDialogInitialize();
	struct param p = prm(1, 1, 2);
	g_it.dir_name = NULL;
	ARM("NULL dirName");
	sceSaveDataDialogOpen(&p);
}
static void s_second_open(void)
{
	sceSaveDataDialogInitialize();
	open_list(1, 1);
	ARM("second Open");
	open_list(1, 1);
}
static void s_page_busy(void)
{
	sceSaveDataDialogInitialize();
	ariel_dialog_request_msg(g_l, ARIEL_DLG_KIND_MESSAGE, 0, 1, 0, 0, (const uint8_t *)"x", 1);
	ARM("another request");
	open_list(1, 1);
}
/* more than 256 names: the count goes as given, the launcher refuses, the next call stops */
static void s_too_many(void)
{
	sceSaveDataDialogInitialize();
	open_list(1, 257);
	expect("the launcher refuses 257", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_REFUSED);
	ARM("refused");
	sceSaveDataDialogUpdateStatus();
}
static void s_refused(void)
{
	sceSaveDataDialogInitialize();
	host2(DLG_SHOWS_KEYBOARD, 0, 0);        /* a launcher whose rules show only the keyboards */
	open_list(1, 1);
	expect("the launcher refuses", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_REFUSED);
	ARM("refused");
	sceSaveDataDialogGetStatus();
}
static void s_bar_answered(void)
{
	sceSaveDataDialogInitialize();
	open_bar(1);
	ariel_dialog_answer_save(g_l, g_l->req_seq, ARIEL_DLG_END_OK, NULL, 0);
	ARM("broken launcher");
	sceSaveDataDialogUpdateStatus();
}
static void s_ok_button(void)
{
	sceSaveDataDialogInitialize();
	open_list(1, 1);
	ariel_dialog_answer_button(g_l, g_l->req_seq, ARIEL_DLG_END_OK, 2);
	ARM("button 2 with OK");
	sceSaveDataDialogUpdateStatus();
}
static void s_cancel_button(void)
{
	sceSaveDataDialogInitialize();
	open_list(1, 1);
	ariel_dialog_answer_button(g_l, g_l->req_seq, ARIEL_DLG_END_CANCELED, 1);
	ARM("with a cancel");
	sceSaveDataDialogUpdateStatus();
}
static void s_unknown_end(void)
{
	sceSaveDataDialogInitialize();
	open_list(1, 1);
	ariel_dialog_answer_button(g_l, g_l->req_seq, 2, 0);
	ARM("does not know");
	sceSaveDataDialogUpdateStatus();
}
static void s_closed_result(void)
{
	sceSaveDataDialogInitialize();
	open_bar(1);
	sceSaveDataDialogClose(g_close);
	struct result r = fresh_result(NULL);
	ARM("the title closed");
	sceSaveDataDialogGetResult(&r);
}
static void s_close_null(void)
{
	sceSaveDataDialogInitialize();
	open_bar(1);
	ARM("NULL close parameter");
	sceSaveDataDialogClose(NULL);
}
static void s_bar_on_list(void)
{
	sceSaveDataDialogInitialize();
	open_list(1, 1);
	ARM("not a progress bar");
	sceSaveDataDialogProgressBarSetValue(0, 1);
}
static void s_bar_target(void)
{
	sceSaveDataDialogInitialize();
	open_bar(1);
	ARM("target 1");
	sceSaveDataDialogProgressBarInc(1, 1);
}
static void s_bar_value(void)
{
	sceSaveDataDialogInitialize();
	open_bar(1);
	ARM("above 100");
	sceSaveDataDialogProgressBarSetValue(0, 101);
}
static void s_bar_delta(void)
{
	sceSaveDataDialogInitialize();
	open_bar(1);
	ARM("above 100");
	sceSaveDataDialogProgressBarInc(0, 101);
}

/* ------------------------------- mode 3, the system message ------------------------------- */

/* the sub-parameters as the titles build them (mode3-facts.md section 3, modes15-facts.md section
 * 2; the spec, "How the titles call it"): animParam 0x28 bytes, optionParam 0x24 bytes, sysMsgParam
 * 0x30 bytes, newItem 0x38 bytes, progBarParam 0x30 bytes, title F's icon */
static uint8_t g_anim[0x28], g_opt[0x24], g_sysm[0x30];
static struct new_item g_new;
static struct prog_bar g_bar;
static const unsigned char g_icon[64] = { 0x89, 'P', 'N', 'G' };
static const char g_own_id[16] = TITLE_ID;     /* title F: its 10-byte id in a 16-byte buffer */
static int g_type, g_disp, g_btn;

/* mode 3: the parameter's base as prm, dispType @0x38, sysMsgParam @0x58 (type @0, value @8) */
static struct param sysp(int32_t type, int32_t disp, uint64_t value, uint32_t count)
{
	struct param p = prm(3, SYS_USER, count);
	put32(&p, 0x38, (uint32_t)disp);
	memset(g_sysm, 0, sizeof g_sysm);
	memcpy(g_sysm, &type, 4);
	memcpy(g_sysm + 8, &value, 8);
	putp(&p, 0x58, g_sysm);
	memset(g_anim, 0, sizeof g_anim);
	memset(g_opt, 0, sizeof g_opt);
	return p;
}
/* title F's one constructor (T-F): every field zeroed, then animParam -> 0x28 zero bytes, items with
 * the user, titleId -> its own id, itemStyle 1 @0x38, optionParam -> 0x24 bytes with back 1
 * (DISABLE) and @4 0; its userData 0. The mode's own fields follow. */
static void f_common(struct param *p, int32_t disp)
{
	put32(p, 0x38, (uint32_t)disp);
	memset(g_anim, 0, sizeof g_anim);
	memset(g_opt, 0, sizeof g_opt);
	putp(p, 0x40, g_anim);
	g_it.title_id = g_own_id;
	g_it.item_style = 1;
	g_opt[0] = 1;
	putp(p, 0x78, g_opt);
	putp(p, 0x70, NULL);
}
/* title F's newItem: the block zeroed, iconBuf and iconSize its package's PNG when the file opened
 * (icon 1), else NULL and 0; title NULL */
static void f_new_item(int icon)
{
	memset(&g_new, 0, sizeof g_new);
	if (icon) {
		g_new.icon = g_icon;
		g_new.icon_size = sizeof g_icon;
	}
	g_it.new_item = &g_new;
}
/* title F's system message (the set mode of mode 3: sysMsgParam with the type, value 0) */
static struct param f_param(int32_t type, int32_t disp, uint32_t count)
{
	struct param p = sysp(type, disp, 0, count);
	f_common(&p, disp);
	return p;
}
/* title F's list (modes15-facts.md section 3): mode 1, dispType 1..3, back 0, its names (EXTRA, a
 * name it formats with no save on disk, first; then SAVE0 and SAVE2), newItem on dispType 1 when
 * new_item (with its icon when icon), focusPos 6 with focus's name when focus, else 0 */
static struct param f_list(int32_t disp, int new_item, int icon, const char *focus)
{
	strcpy(g_names[0], "EXTRA");
	strcpy(g_names[1], "SAVE0");
	strcpy(g_names[2], "SAVE2");
	struct param p = prm(ARIEL_SAVE_MODE_LIST, SYS_USER, 3);
	f_common(&p, disp);
	g_opt[0] = 0;                           /* the list alone sets back ENABLE */
	if (new_item)
		f_new_item(icon);
	if (focus) {
		g_it.focus_pos = ARIEL_SAVE_FOCUS_DIRNAME;
		g_it.focus_name = focus;
	}
	return p;
}
/* title F's bar (modes15-facts.md section 4): mode 5, dispType 1..3, progBarParam barType 0, msg
 * NULL, sysMsgType 1; dirName NULL and dirNameNum 1 for a save not yet written (named 0), else the
 * slot's name SAVE0; newItem when its icon loaded (new_item); back 1 */
static struct param f_bar(int32_t disp, int named, int new_item)
{
	struct param p = prm(ARIEL_SAVE_MODE_PROGRESS, SYS_USER, 1);
	f_common(&p, disp);
	if (!named)
		g_it.dir_name = NULL;
	if (new_item)
		f_new_item(1);
	memset(&g_bar, 0, sizeof g_bar);
	g_bar.sys_type = 1;
	putp(&p, 0x68, &g_bar);
	return p;
}
/* title D (T-D): mode 3, dispType 1, a zeroed 0x28-byte block @0x40, items with the user, type 4
 * value 0; the 0x98 bytes zeroed first (userData 0) */
static struct param d_param(void)
{
	struct param p = sysp(4, 1, 0, 0);
	putp(&p, 0x40, g_anim);
	putp(&p, 0x70, NULL);
	return p;
}
/* title E (T-E): mode 3, dispType 1, the type and value from its caller, items with the user, no
 * animParam */
static struct param e_param(int32_t type, uint64_t value)
{
	struct param p = sysp(type, 1, value, 0);
	putp(&p, 0x70, NULL);
	return p;
}
/* one more title (the spec, "Also read"): dispType 1, a zeroed 0x28-byte block @0x40, one name,
 * type 8 with a value from its own record, optionParam with @0 = 1 */
static struct param other_param(uint64_t value)
{
	struct param p = sysp(8, 1, value, 1);
	putp(&p, 0x40, g_anim);
	g_opt[0] = 1;
	putp(&p, 0x78, g_opt);
	putp(&p, 0x70, NULL);
	return p;
}

/* the launcher's raw answer to the request on the page (a broken launcher) */
static void sys_answer(uint32_t end, uint32_t button)
{
	ariel_dialog_answer_button(g_l, g_l->req_seq, end, button);
}
/* the player presses the first button (OK, YES) or the second (NO) on the launcher's rules */
static void press(const char *who, int second)
{
	char w[96];
	if (second)
		dlg_host_save_act(&g_h, g_l, DLG_MSG_NEXT);
	snprintf(w, sizeof w, "%s: the launcher answers the press", who);
	expect(w, dlg_host_save_act(&g_h, g_l, DLG_MSG_CHOOSE), 1);
}
/* the request as the launcher's rules took it: the page's fields of amendments 4 and 5 */
struct want_req {
	uint32_t mode, sys_type, disp, buttons, count, new_item, style;
	uint64_t value;
};
static void expect_req(const char *who, struct want_req q)
{
	char w[160];
	snprintf(w, sizeof w, "%s: the launcher opens it", who);
	expect(w, dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	snprintf(w, sizeof w, "%s: kind 5", who);
	expect(w, g_h.kind, ARIEL_DLG_KIND_SAVE);
	snprintf(w, sizeof w, "%s: mode", who);
	expect(w, g_h.mode, q.mode);
	snprintf(w, sizeof w, "%s: user", who);
	expect(w, g_h.user, SYS_USER);
	snprintf(w, sizeof w, "%s: save_count", who);
	expect(w, g_h.save_count, q.count);
	snprintf(w, sizeof w, "%s: sys_type", who);
	expect(w, g_h.sys_type, q.sys_type);
	snprintf(w, sizeof w, "%s: disp_type", who);
	expect(w, g_h.disp_type, q.disp);
	snprintf(w, sizeof w, "%s: sys_value", who);
	expect(w, (long long)g_h.sys_value, (long long)q.value);
	snprintf(w, sizeof w, "%s: button_type", who);
	expect(w, g_h.button_type, q.buttons);
	snprintf(w, sizeof w, "%s: new_item", who);
	expect(w, g_h.new_item, q.new_item);
	snprintf(w, sizeof w, "%s: item_style", who);
	expect(w, g_h.item_style, q.style);
}

/* a one-button type (g_type: 1, 4, 6, 7, 8): the status sequence, OK -> result 0, buttonId 1 */
static void c_sys_one(void)
{
	expect("Initialize", sceSaveDataDialogInitialize(), 0);
	expect("initialized", sceSaveDataDialogUpdateStatus(), INITIALIZED);
	struct param p = sysp(g_type, 2, 0x100000002Aull, 0);
	expect("Open, mode 3", sceSaveDataDialogOpen(&p), 0);
	expect("running", sceSaveDataDialogUpdateStatus(), RUNNING);
	expect_req("one button", (struct want_req){ 3, (uint32_t)g_type, 2, ARIEL_MSG_BUTTONS_OK, 0, 0, 0,
						    0x100000002Aull });
	expect("one button shown", g_h.buttons, 1);
	name_t buf;
	struct result r = fresh_result(&buf);
	static unsigned char details[1328];
	memset(details, 0xa5, sizeof details);
	r.param = details;
	expect("GetResult while running", sceSaveDataDialogGetResult(&r), NOT_FINISHED);
	expect("still running", sceSaveDataDialogGetStatus(), RUNNING);
	press("OK", 0);
	expect("finished on OK", sceSaveDataDialogUpdateStatus(), FINISHED);
	expect("GetResult", sceSaveDataDialogGetResult(&r), 0);
	expect("result mode 3", r.mode, 3);
	expect("OK: result 0 (14A)", r.result, 0);
	expect("OK: buttonId 1 (14A)", r.button_id, 1);
	expect("no name: dirName zeroed", all_bytes(buf, sizeof buf, 0), 1);
	expect("no name: param left as given", all_bytes(details, sizeof details, 0xa5), 1);
	expect("userData given back", (long long)(uintptr_t)r.user_data, (long long)(uintptr_t)&g_user_data);
	expect("Terminate", sceSaveDataDialogTerminate(), 0);
	expect("none", sceSaveDataDialogUpdateStatus(), NONE);
}

/* CONFIRM (type 2, g_disp): YES/NO buttons; g_btn 1 YES -> 0, 1; 2 NO -> 0, 2 */
static void c_sys_confirm(void)
{
	sceSaveDataDialogInitialize();
	struct param p = sysp(2, g_disp, 0, 0);
	expect("Open, CONFIRM", sceSaveDataDialogOpen(&p), 0);
	expect_req("CONFIRM", (struct want_req){ 3, 2, (uint32_t)g_disp, ARIEL_MSG_BUTTONS_YES_NO, 0, 0, 0, 0 });
	expect("YES and NO shown", g_h.buttons, 2);
	press(g_btn == 1 ? "YES" : "NO", g_btn == 2);
	expect("finished", sceSaveDataDialogGetStatus(), FINISHED);
	struct result r = fresh_result(NULL);
	expect("GetResult", sceSaveDataDialogGetResult(&r), 0);
	expect("result 0 (14A)", r.result, 0);
	expect("buttonId as pressed (14A)", r.button_id, g_btn);
}

/* title F's OVERWRITE (type 3, saving over SAVE0, 25A): YES/NO; g_btn 1 YES, 2 NO; its newItem
 * (the icon loaded) and its name; dirName the name, param SAVE0's */
static void c_sys_overwrite(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(3, 1, 1);
	f_new_item(1);
	expect("Open, OVERWRITE", sceSaveDataDialogOpen(&p), 0);
	expect_req("OVERWRITE", (struct want_req){ 3, 3, 1, ARIEL_MSG_BUTTONS_YES_NO, 1, 1, 1, 0 });
	expect("YES and NO shown", g_h.buttons, 2);
	press(g_btn == 1 ? "YES" : "NO", g_btn == 2);
	name_t buf;
	struct result r = fresh_result(&buf);
	static unsigned char details[1328];
	r.param = details;
	expect("GetResult", sceSaveDataDialogGetResult(&r), 0);
	expect("result 0 (14A)", r.result, 0);
	expect("buttonId as pressed: F proceeds on 1 only", r.button_id, g_btn);
	expect("dirName the first item's", strcmp(buf, "SAVE0"), 0);
	expect("param from SAVE0's metadata", memcmp(details, g_fix[0], sizeof details), 0);
}

/* title F's messages with its newItem set (25A; g_type 2, 4 or 7 on g_disp; the common fill: one
 * name, the slot's) */
static void c_sys_new_item(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(g_type, g_disp, 1);
	f_new_item(1);
	expect("Open, newItem set", sceSaveDataDialogOpen(&p), 0);
	expect_req("newItem on a message", (struct want_req){ 3, (uint32_t)g_type, (uint32_t)g_disp,
		   g_type == 2 ? ARIEL_MSG_BUTTONS_YES_NO : ARIEL_MSG_BUTTONS_OK, 1, 1, 1, 0 });
	press("first button", 0);
	struct result r = fresh_result(NULL);
	expect("GetResult", sceSaveDataDialogGetResult(&r), 0);
	expect("result 0", r.result, 0);
	expect("buttonId 1", r.button_id, 1);
}

/* title D's way, its request byte for byte: UpdateStatus until 3, never GetResult, Terminate */
static void c_sys_d(void)
{
	expect("Initialize", sceSaveDataDialogInitialize(), 0);
	struct param p = d_param();
	expect("Open, D's NOSPACE", sceSaveDataDialogOpen(&p), 0);
	expect_req("D", (struct want_req){ 3, 4, 1, ARIEL_MSG_BUTTONS_OK, 0, 0, 0, 0 });
	for (int i = 0; i < 3; i++)
		expect("D polls: running", sceSaveDataDialogUpdateStatus(), RUNNING);
	press("D's OK", 0);
	expect("D polls: finished", sceSaveDataDialogUpdateStatus(), FINISHED);
	expect("Terminate", sceSaveDataDialogTerminate(), 0);
	expect("none", sceSaveDataDialogUpdateStatus(), NONE);
	expect("Initialize again (D mounts again)", sceSaveDataDialogInitialize(), 0);
}

/* title E's request (g_type 4 or 6, a value from its caller), its GetResult into a zeroed 0x48-byte
 * record (dirName and param NULL), `result` @4 read */
static void c_sys_e(void)
{
	sceSaveDataDialogInitialize();
	struct param p = e_param(g_type, 0x77);
	expect("Open, E's message", sceSaveDataDialogOpen(&p), 0);
	expect_req("E", (struct want_req){ 3, (uint32_t)g_type, 1, ARIEL_MSG_BUTTONS_OK, 0, 0, 0, 0x77 });
	expect("E's GetStatus: running", sceSaveDataDialogGetStatus(), RUNNING);
	press("E's OK", 0);
	expect("E's GetStatus: finished", sceSaveDataDialogGetStatus(), FINISHED);
	struct result r;
	memset(&r, 0, sizeof r);
	expect("GetResult", sceSaveDataDialogGetResult(&r), 0);
	int32_t at4;
	memcpy(&at4, (const unsigned char *)&r + 4, 4);
	expect("E reads result @4: 0", at4, 0);
	expect("buttonId 1", r.button_id, 1);
	expect("mode 3", r.mode, 3);
	expect("the record's tail untouched", all_bytes(r.reserved, sizeof r.reserved, 0), 1);
	expect("Close when finished (E's Close)", sceSaveDataDialogClose(g_close), NOT_RUNNING);
	expect("Terminate", sceSaveDataDialogTerminate(), 0);
}

/* title F's NODATA (run seventeenth's stop) answered: polls every call until 3, GetResult < 0 only,
 * dirName zeroed, param untouched */
static void c_sys_f_nodata(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	expect("Open, F's NODATA", sceSaveDataDialogOpen(&p), 0);
	expect_req("F NODATA", (struct want_req){ 3, 1, 2, ARIEL_MSG_BUTTONS_OK, 0, 0, 1, 0 });
	expect("running", sceSaveDataDialogUpdateStatus(), RUNNING);
	press("F's OK", 0);
	expect("finished", sceSaveDataDialogUpdateStatus(), FINISHED);
	name_t buf;
	struct result r = fresh_result(&buf);
	static unsigned char details[1328];
	memset(details, 0xa5, sizeof details);
	r.param = details;
	expect("GetResult >= 0", sceSaveDataDialogGetResult(&r), 0);
	expect("dirName zeroed", all_bytes(buf, sizeof buf, 0), 1);
	expect("param untouched", all_bytes(details, sizeof details, 0xa5), 1);
	expect("userData 0 as given", (long long)(uintptr_t)r.user_data, 0);
	expect("Terminate", sceSaveDataDialogTerminate(), 0);
}

/* title F's CONFIRM after a choice (one name), YES: buttonId @8 1 and result @4 0 proceed; dirName
 * the name, param from SAVE0's metadata */
static void c_sys_f_confirm(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(2, 3, 1);
	expect("Open, F's CONFIRM", sceSaveDataDialogOpen(&p), 0);
	expect_req("F CONFIRM", (struct want_req){ 3, 2, 3, ARIEL_MSG_BUTTONS_YES_NO, 1, 0, 1, 0 });
	expect("the name on the page", strcmp(g_h.save_names[0], "SAVE0"), 0);
	press("F's YES", 0);
	name_t buf;
	struct result r = fresh_result(&buf);
	static unsigned char details[1328];
	memset(details, 0xa5, sizeof details);
	r.param = details;
	expect("GetResult", sceSaveDataDialogGetResult(&r), 0);
	expect("YES: result 0", r.result, 0);
	expect("YES: buttonId 1", r.button_id, 1);
	expect("dirName the first item's", strcmp(buf, "SAVE0"), 0);
	expect("dirName's tail zeroed", all_bytes(buf + 6, sizeof buf - 6, 0), 1);
	expect("param from SAVE0's metadata, whole", memcmp(details, g_fix[0], sizeof details), 0);
}

/* one more title's NOSPACE_CONTINUABLE: type 8, its value, one name carried; dirName the name */
static void c_sys_other(void)
{
	sceSaveDataDialogInitialize();
	struct param p = other_param(0x1234);
	expect("Open, type 8", sceSaveDataDialogOpen(&p), 0);
	expect_req("other", (struct want_req){ 3, 8, 1, ARIEL_MSG_BUTTONS_OK, 1, 0, 0, 0x1234 });
	press("its OK", 0);
	name_t buf;
	struct result r = fresh_result(&buf);
	expect("GetResult", sceSaveDataDialogGetResult(&r), 0);
	expect("result 0", r.result, 0);
	expect("buttonId 1", r.button_id, 1);
	expect("dirName the name", strcmp(buf, "SAVE0"), 0);
}

/* the title closes a system message while it is up: abort_seq, FINISHED */
static void c_sys_close(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(7, 1, 0);
	sceSaveDataDialogOpen(&p);
	expect("the launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	const uint32_t seq = g_h.cur;
	expect("Close while up", sceSaveDataDialogClose(g_close), 0);
	expect("abort_seq", __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE), seq);
	expect("the launcher closes it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_CLOSED);
	expect("finished", sceSaveDataDialogUpdateStatus(), FINISHED);
}

/* a launcher that does not show kind 5 refuses title F's NODATA: the library stops on the refusal */
static void s_sys_refused(void)
{
	sceSaveDataDialogInitialize();
	host2(DLG_SHOWS_KEYBOARD, 0, 0);
	struct param p = f_param(1, 2, 0);
	expect("Open sends it", sceSaveDataDialogOpen(&p), 0);
	expect("the launcher refuses", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_REFUSED);
	ARM("refused; mode 3");
	sceSaveDataDialogUpdateStatus();
}
static void s_sys_type(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(g_type, 1, 0);
	static char want[64];
	snprintf(want, sizeof want, "system message type %d", g_type);
	ARM(want);
	sceSaveDataDialogOpen(&p);
}
static void s_sys_disp(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, g_disp, 0);
	static char want[64];
	snprintf(want, sizeof want, "dispType %d on a system message", g_disp);
	ARM(want);
	sceSaveDataDialogOpen(&p);
}
static void s_sys_null(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	putp(&p, 0x58, NULL);
	ARM("NULL sysMsgParam");
	sceSaveDataDialogOpen(&p);
}
static void s_sys_reserved(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	g_sysm[0x2f] = 1;
	ARM("sysMsgParam's reserved @0x2f");
	sceSaveDataDialogOpen(&p);
}
static void s_sys_anim(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	g_anim[0x27] = 1;
	ARM("animParam's @0x27");
	sceSaveDataDialogOpen(&p);
}
static void s_sys_opt4(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	g_opt[4] = 1;
	ARM("optionParam's @4 = 1");
	sceSaveDataDialogOpen(&p);
}
static void s_sys_opt_byte(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	g_opt[0x23] = 1;
	ARM("optionParam's @0x23");
	sceSaveDataDialogOpen(&p);
}
static void s_sys_back2(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	g_opt[0] = 2;
	ARM("back 2");
	sceSaveDataDialogOpen(&p);
}
static void s_sys_other_title(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	static const char other[12] = "PPSA99999";
	g_it.title_id = other;
	ARM("not this title's");
	sceSaveDataDialogOpen(&p);
}
static void s_sys_style(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	g_it.item_style = 3;
	ARM("itemStyle 3");
	sceSaveDataDialogOpen(&p);
}
static void s_sys_items_byte(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	g_it.pad1_ = 1;                         /* @0x1c, the padding after dirNameNum */
	ARM("items' @0x1c");
	sceSaveDataDialogOpen(&p);
}
static void s_sys_sub(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	static uint8_t blob[0x100];
	putp(&p, (unsigned)g_sub_at, blob);
	static char want[48];
	snprintf(want, sizeof want, "mode 3 with %s", g_sub_at == 0x50 ? "userMsgParam (@0x50)" : g_sub_at == 0x60 ?
		 "errorCodeParam (@0x60)" : g_sub_at == 0x68 ? "progBarParam (@0x68)" : "wizardParam (@0x80)");
	ARM(want);
	sceSaveDataDialogOpen(&p);
}
static void s_sys_no_page(void)
{
	make_page(0);
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	ARM("no launcher draws");
	sceSaveDataDialogOpen(&p);
}
/* a broken answer: g_type the message's type, g_btn the button (0: a cancel) */
static void s_sys_answer(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(g_type, 1, 0);
	sceSaveDataDialogOpen(&p);
	sys_answer(g_btn ? ARIEL_DLG_END_OK : ARIEL_DLG_END_CANCELED, (uint32_t)g_btn);
	static char want[64];
	if (g_btn)
		snprintf(want, sizeof want, "button %d to system message type %d", g_btn, g_type);
	else
		snprintf(want, sizeof want, "a cancel to system message type %d", g_type);
	ARM(want);
	sceSaveDataDialogUpdateStatus();
}
static void s_sys_closed_result(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_param(1, 2, 0);
	sceSaveDataDialogOpen(&p);
	sceSaveDataDialogClose(g_close);
	struct result r = fresh_result(NULL);
	ARM("the title closed");
	sceSaveDataDialogGetResult(&r);
}
/* a named save with no metadata (g_type 0: "NOPE") or metadata without whole parameters (1: "SHORT") */
static void s_sys_param(void)
{
	sceSaveDataDialogInitialize();
	strcpy(g_names[0], g_type ? "SHORT" : "NOPE");
	struct param p = f_param(2, 1, 1);
	sceSaveDataDialogOpen(&p);
	sys_answer(ARIEL_DLG_END_OK, 1);
	struct result r = fresh_result(NULL);
	static unsigned char details[1328];
	r.param = details;
	ARM(g_type ? "SHORT\"'s metadata holds no whole parameters" : "NOPE\" the message names, which has no metadata");
	sceSaveDataDialogGetResult(&r);
}

/* a name that is not a save's (libSceSaveData's rule): g_type 0 "../ESC" (one level above the
 * title's folder, where ESC's metadata waits), 1 32 bytes with no NUL, 2 empty, 3 "..", 4
 * "a\b"; on the second name (g_btn 1) too */
static void s_sys_name(void)
{
	sceSaveDataDialogInitialize();
	static const char *const bad[] = { "../ESC", NULL, "", "..", "a\\b" };
	strcpy(g_names[1], "SAVE2");
	name_t *n = &g_names[g_btn];
	if (bad[g_type])
		strcpy(*n, bad[g_type]);
	else
		memset(*n, 'x', sizeof *n);
	struct param p = f_param(2, 1, 2);
	static char want[64];
	snprintf(want, sizeof want, "dirName[%d] \"", g_btn);
	ARM(want);
	sceSaveDataDialogOpen(&p);
}

/* ------------------------- modes 1 and 5 as title F builds them ------------------------- */

/* title F's list (amendment 5): the page's fields, the rows (EXTRA, with no save, not a row: 23A),
 * the initial focus, then the player's act and GetResult with title F's dirName and param buffers */
struct list_case {
	const char *what;
	int disp, new_item, icon;
	const char *focus;
	int back;                       /* Back, else the focused row chosen */
	int chosen;                     /* the save chosen (0, 2), -1 the new item row */
};
static const struct list_case g_lists[] = {
	{ "save, newItem with its icon, focus 0: the new item", 1, 1, 1, NULL, 0, -1 },
	{ "save, newItem without its icon, focus 6 SAVE2", 1, 1, 0, "SAVE2", 0, 2 },
	{ "save, newItem, focus 6 SAVE0", 1, 1, 1, "SAVE0", 0, 0 },
	{ "load, focus 0: SAVE0", 2, 0, 0, NULL, 0, 0 },
	{ "delete, focus 6 SAVE2", 3, 0, 0, "SAVE2", 0, 2 },
	{ "load, Back", 2, 0, 0, NULL, 1, -1 },
	{ "save, newItem, focus 6 on a name with no save: the first row", 1, 1, 1, "EXTRA", 0, -1 },
};
static void c_f_list(void)
{
	const struct list_case *c = &g_lists[g_var];
	expect("Initialize", sceSaveDataDialogInitialize(), 0);
	struct param p = f_list(c->disp, c->new_item, c->icon, c->focus);
	expect("Open, F's list", sceSaveDataDialogOpen(&p), 0);
	expect_req("F list", (struct want_req){ 1, 0, (uint32_t)c->disp, ARIEL_MSG_BUTTONS_OK, 3,
		   (uint32_t)c->new_item, 1, 0 });
	expect("focus_pos", g_h.focus_pos, c->focus ? ARIEL_SAVE_FOCUS_DIRNAME : ARIEL_SAVE_FOCUS_LISTHEAD);
	expect("focus_name", strncmp(g_h.focus_name, c->focus ? c->focus : "", sizeof g_h.focus_name), 0);
	expect("names as given", strcmp(g_h.save_names[0], "EXTRA") || strcmp(g_h.save_names[2], "SAVE2"), 0);
	const unsigned extra = c->new_item ? 1u : 0u;
	expect("rows: the new item, then the saves (EXTRA has no save: not a row, 23A)", g_h.save_rows, extra + 2);
	expect("row 0 the new item row when asked", dlg_host_save_is_new(&g_h, 0), c->new_item);
	uint32_t len = 0;
	const char *r0 = dlg_host_save_name(&g_h, extra, &len);
	expect("the first save row SAVE0", r0 && len == 5 && !memcmp(r0, "SAVE0", 5), 1);
	const unsigned focus = c->focus && !strcmp(c->focus, "SAVE2") ? extra + 1 :
			       c->focus && !strcmp(c->focus, "SAVE0") ? extra : 0;
	expect("the initial focus (21A)", g_h.save_focus, focus);
	expect("running", sceSaveDataDialogUpdateStatus(), RUNNING);
	expect("the player acts", dlg_host_save_act(&g_h, g_l, c->back ? DLG_MSG_BACK : DLG_MSG_CHOOSE), 1);
	expect("finished", sceSaveDataDialogUpdateStatus(), FINISHED);
	name_t buf;
	struct result r = fresh_result(&buf);
	static unsigned char details[1328];
	memset(details, 0xa5, sizeof details);
	r.param = details;
	expect("GetResult", sceSaveDataDialogGetResult(&r), 0);
	expect("mode 1", r.mode, 1);
	expect("result: 1 on Back, else 0", r.result, c->back ? 1 : 0);
	expect("buttonId: 0 on Back, else 1", r.button_id, c->back ? 0 : 1);
	if (c->chosen >= 0) {
		char name[16];
		snprintf(name, sizeof name, "SAVE%d", c->chosen);
		expect("dirName the chosen save", strcmp(buf, name), 0);
		expect("param from its metadata, whole (24A)", memcmp(details, g_fix[c->chosen], sizeof details), 0);
		expect("user_param @0x500, what F reads", user_param(details), 10 + c->chosen);
	} else {
		expect("no save: dirName zeroed (20A)", all_bytes(buf, sizeof buf, 0), 1);
		expect("no save: param untouched (20A, S)", all_bytes(details, sizeof details, 0xa5), 1);
	}
	expect("userData 0 as given", (long long)(uintptr_t)r.user_data, 0);
	expect("Terminate", sceSaveDataDialogTerminate(), 0);
}

/* title F's bar (amendment 5, 19A): g_var 0 a save not yet written (dirName NULL, dirNameNum 1,
 * newItem; SetValue 0, 1, 50, 62, 75, 100), 1 a load of SAVE0 (1, 100), 2 a delete of SAVE0 (none);
 * F's end (Close, UpdateStatus until not 2, Terminate) and the FINISHED message it opens next */
static void c_f_bar(void)
{
	static const int disps[] = { 1, 2, 3 };
	const int disp = disps[g_var];
	expect("Initialize", sceSaveDataDialogInitialize(), 0);
	struct param p = f_bar(disp, g_var != 0, g_var == 0);
	expect("Open, F's bar", sceSaveDataDialogOpen(&p), 0);
	expect_req("F bar", (struct want_req){ 5, 0, (uint32_t)disp, ARIEL_MSG_BUTTONS_OK, g_var ? 1 : 0,
		   g_var == 0, 1, 0 });
	expect("focus_pos 0", g_h.focus_pos, 0);
	if (g_var == 0)
		expect("no save shown: the new item instead", g_h.save_pv == -1 && g_h.save_pv_new, 1);
	else
		expect("the save shown: SAVE0", g_h.save_pv, 0);
	static const uint32_t save[] = { 0, 1, 50, 62, 75, 100 }, load[] = { 1, 100 };
	const uint32_t *v = g_var == 0 ? save : load;
	const unsigned n = g_var == 0 ? 6 : g_var == 1 ? 2 : 0;
	uint32_t req = 0;
	for (unsigned i = 0; i < n; i++) {
		sceSaveDataDialogUpdateStatus();        /* F polls before each SetValue */
		expect("SetValue", sceSaveDataDialogProgressBarSetValue(0, v[i]), 0);
		expect("the bar block's rate", page_rate(&req), v[i]);
		expect("the bar block's request", req, g_h.cur);
		dlg_host_poll(&g_h, g_l, &g_k);
		expect("the launcher shows it", g_h.bar_rate, v[i]);
	}
	/* F's close routine */
	expect("Close", sceSaveDataDialogClose(g_close), 0);
	expect("UpdateStatus: not 2", sceSaveDataDialogUpdateStatus(), FINISHED);
	expect("Terminate", sceSaveDataDialogTerminate(), 0);
	expect("the launcher closes the bar", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_CLOSED);
	/* FINISHED through F's show routine: Initialize, Open */
	expect("Initialize again", sceSaveDataDialogInitialize(), 0);
	struct param q = f_param(7, disp, 1);
	if (g_var == 0)
		f_new_item(1);
	expect("Open, F's FINISHED", sceSaveDataDialogOpen(&q), 0);
	expect_req("F FINISHED", (struct want_req){ 3, 7, (uint32_t)disp, ARIEL_MSG_BUTTONS_OK, 1, g_var == 0, 1, 0 });
	press("F's OK", 0);
	expect("finished", sceSaveDataDialogUpdateStatus(), FINISHED);
	struct result r = fresh_result(NULL);
	expect("GetResult >= 0", sceSaveDataDialogGetResult(&r), 0);
	expect("Terminate", sceSaveDataDialogTerminate(), 0);
}

/* a list's request the library stops on (g_var: which) */
static void s_list(void)
{
	sceSaveDataDialogInitialize();
	struct param p;
	const char *want = NULL;
	switch (g_var) {
	case 0: p = f_list(2, 0, 0, NULL); g_opt[0] = 1; want = "back 1 (DISABLE) on a list"; break;
	case 1: p = f_list(1, 1, 1, NULL); g_new.title = "New"; want = "newItem's title set"; break;
	case 2: p = f_list(2, 1, 1, NULL); want = "newItem on a list of dispType 2"; break;
	case 3: p = f_list(1, 1, 1, NULL); g_new.icon_size = 0; want = "newItem's iconBuf set with iconSize 0"; break;
	case 4: p = f_list(1, 1, 0, NULL); g_new.icon_size = 5; want = "newItem's iconBuf NULL with iconSize 5"; break;
	case 5: p = f_list(1, 1, 1, NULL); g_new.reserved[31] = 1; want = "newItem's @0x37"; break;
	case 6: p = f_list(2, 0, 0, NULL); g_it.focus_pos = 6; want = "NULL focusPosDirName"; break;
	case 7: p = f_list(2, 0, 0, "../ESC"); want = "focusPosDirName \"../ESC\" is not a save's name"; break;
	case 8:
		p = f_list(2, 0, 0, NULL);
		g_it.focus_name = "SAVE0";
		want = "focusPosDirName set (@0x30) with focusPos 0";
		break;
	case 9: p = f_list(2, 0, 0, NULL); g_it.item_style = 3; want = "itemStyle 3"; break;
	case 10: p = f_list(2, 0, 0, NULL); g_it.pad2_ = 1; want = "the items' @0x2c"; break;
	default: { /* focusPos 1..5 */
		p = f_list(2, 0, 0, NULL);
		g_it.focus_pos = g_var - 10;
		static char w[48];
		snprintf(w, sizeof w, "focusPos %d on a list", g_var - 10);
		want = w;
	} }
	ARM(want);
	sceSaveDataDialogOpen(&p);
}
#define S_LIST_CASES 16
/* a bar's request the library stops on (g_var: which); 6, 7: focusPos 6 on a bar and on a message */
static void s_bar(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_bar(1, 1, 1);
	const char *want = NULL;
	switch (g_var) {
	case 0: g_bar.msg = "Saving"; want = "progBarParam's msg set"; break;
	case 1: g_bar.sys_type = 0; want = "progBarParam's sysMsgType 0"; break;
	case 2: g_bar.sys_type = 2; want = "progBarParam's sysMsgType 2"; break;
	case 3: g_bar.bar_type = 1; want = "progBarParam's barType 1"; break;
	case 4: g_bar.reserved[27] = 1; want = "progBarParam's @0x2f"; break;
	case 5: g_bar.pad_ = 1; want = "progBarParam's @0x4"; break;
	case 6: g_it.focus_pos = 6; g_it.focus_name = "SAVE0"; want = "focusPos 6 on mode 5"; break;
	default: p = f_param(7, 1, 1); g_it.focus_pos = 6; g_it.focus_name = "SAVE0"; want = "focusPos 6 on mode 3"; break;
	}
	ARM(want);
	sceSaveDataDialogOpen(&p);
}
#define S_BAR_CASES 8
/* a save with no metadata chosen: a launcher whose control shows names with no record as rows
 * (DLG_CTL2_SAVE_NO_FILTER) lets the player choose EXTRA; the library stops at GetResult (24A) */
static void s_list_no_param(void)
{
	sceSaveDataDialogInitialize();
	host2(DLG_SHOWS_ALL | DLG_SHOWS_SAVE, 0, DLG_CTL2_SAVE_NO_FILTER);
	struct param p = f_list(2, 0, 0, NULL);
	sceSaveDataDialogOpen(&p);
	expect("the control's launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("the control shows EXTRA as a row (the real rules do not)", g_h.save_rows, 3);
	expect("the player chooses EXTRA", dlg_host_save_act(&g_h, g_l, DLG_MSG_CHOOSE), 1);
	struct result r = fresh_result(NULL);
	static unsigned char details[1328];
	r.param = details;
	ARM("\"EXTRA\" chosen on the list, which has no metadata");
	sceSaveDataDialogGetResult(&r);
}
/* a launcher answering a name that breaks the save name rule ("../ESC": ESC's metadata waits one
 * level above the title's folder): a broken launcher, before any file is read */
static void s_list_escape(void)
{
	sceSaveDataDialogInitialize();
	struct param p = f_list(2, 0, 0, NULL);
	sceSaveDataDialogOpen(&p);
	ariel_dialog_answer_save(g_l, g_l->req_seq, ARIEL_DLG_END_OK, "../ESC", 6);
	ARM("answered \"../ESC\", not a save's name");
	sceSaveDataDialogUpdateStatus();
}

/* the metadata fixtures under a temporary root (<save>/sce_sys/param.txt, savedata_param.h): SAVE0,
 * SAVE2, SAVE3 whole for each user the cases use; SHORT a title only and NOPE none for SYS_USER; ESC
 * one level above SYS_USER's title folder */
static int mkdir_p(char *path)
{
	for (char *s = path + 1; *s; s++)
		if (*s == '/') {
			*s = 0;
			if (mkdir(path, 0700) && access(path, F_OK))
				return -1;
			*s = '/';
		}
	return mkdir(path, 0700) && access(path, F_OK) ? -1 : 0;
}
/* a save's metadata file <dir>/<name>/sce_sys/param.txt holding m (savedata_param.h's writer) */
static int write_meta(const char *dir, const char *name, const struct sd_meta *m)
{
	char path[256], text[8192];
	const size_t n = sd_meta_format(text, sizeof text, m);
	snprintf(path, sizeof path, "%s/%s/" SD_META_DIR, dir, name);
	if (!n || mkdir_p(path))
		return -1;
	snprintf(path, sizeof path, "%s/%s/" SD_META_FILE, dir, name);
	const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0)
		return -1;
	const int ok = write(fd, text, n) == (ssize_t)n;
	close(fd);
	return ok ? 0 : -1;
}
static int make_fixtures(void)
{
	strcpy(g_root, "/tmp/ariel-sddtest-XXXXXX");
	if (!mkdtemp(g_root))
		return -1;
	struct sd_meta fm[4];
	for (int k = 0; k < 4; k++) {
		memset(&fm[k], 0, sizeof fm[k]);
		snprintf(fm[k].p.title, sizeof fm[k].p.title, "Save %d", k);
		snprintf(fm[k].p.sub_title, sizeof fm[k].p.sub_title, "Chapter %d", k + 1);
		snprintf(fm[k].p.detail, sizeof fm[k].p.detail, "Detail of save %d: 100%% done\nline two", k);
		fm[k].p.user_param = 10u + (uint32_t)k;
		fm[k].p.mtime = 1794944400 + k;
		fm[k].has_param = true;
		fm[k].blocks = 48;
		fm[k].has_blocks = true;
		memcpy(g_fix[k], &fm[k].p, sizeof g_fix[k]);
	}
	static const int32_t users[] = { SYS_USER, 0x1234, 0x5678, 1, 7 };
	char dir[200];
	for (unsigned u = 0; u < sizeof users / sizeof users[0]; u++) {
		snprintf(dir, sizeof dir, "%s/user/home/%08x/savedata_prospero/%s", g_root, (unsigned)users[u], TITLE_ID);
		if (mkdir_p(dir) || write_meta(dir, "SAVE0", &fm[0]) || write_meta(dir, "SAVE2", &fm[2]) ||
		    write_meta(dir, "SAVE3", &fm[3]))
			return -1;
	}
	snprintf(dir, sizeof dir, "%s/user/home/%08x/savedata_prospero/%s", g_root, (unsigned)SYS_USER, TITLE_ID);
	struct sd_meta part = fm[0];
	part.has_param = false;         /* blocks only: a save never given parameters */
	if (write_meta(dir, "SHORT", &part))
		return -1;
	*strrchr(dir, '/') = 0;                 /* one level above the title's folder */
	return write_meta(dir, "ESC", &fm[0]);
}
static int rm_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
	return remove(path);
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	g_n = mmap(NULL, sizeof *g_n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_n == MAP_FAILED)
		return 9;
	if (make_fixtures()) {
		printf("[bad] no metadata fixtures under /tmp\n");
		return 9;
	}
	char w[128];
	run_case("mode 1, the list", c_list, 0);
	run_case("mode 1, Back", c_back, 0);
	run_case("mode 1, the empty list", c_empty, 0);
	run_case("mode 5, the bar", c_bar, 0);
	run_case("the title closes a list", c_close_list, 0);
	run_case("the error codes", c_errors, 0);
	run_case("no page", s_no_page, 1);
	run_case("one more title's mode 4", s_other_mode4, 1);
	run_case("mode 2", s_mode2, 1);
	for (g_mode = 1; g_mode <= 5; g_mode += 4)
		for (g_var = 0; g_var <= 4; g_var += 4) {
			snprintf(w, sizeof w, "dispType %d on mode %d", g_var, g_mode);
			run_case(w, s_disp, 1);
		}
	run_case("size 0x78", s_size, 1);
	static const int subs[] = { 0x50, 0x58, 0x60, 0x68, 0x80 };
	for (g_mode = 1; g_mode <= 5; g_mode += 4)
		for (unsigned i = 0; i < sizeof subs / sizeof subs[0]; i++) {
			g_sub_at = subs[i];
			if (g_mode == 5 && g_sub_at == 0x68)
				continue;               /* the bar's own */
			snprintf(w, sizeof w, "mode %d, a sub-parameter @%#x set", g_mode, subs[i]);
			run_case(w, s_sub, 1);
		}
	run_case("the parameter's tail", s_tail, 1);
	run_case("NULL items", s_items_null, 1);
	for (g_mode = 1; g_mode <= 5; g_mode += 4) {
		snprintf(w, sizeof w, "mode %d, another title's titleId", g_mode);
		run_case(w, s_title_id, 1);
	}
	run_case("the items' reserved bytes", s_items_reserved, 1);
	run_case("dirNameNum with a NULL dirName on a list", s_dirname_null, 1);
	run_case("a second Open while running", s_second_open, 1);
	run_case("the page carries another request", s_page_busy, 1);
	run_case("257 names", s_too_many, 1);
	run_case("refused", s_refused, 1);
	run_case("a bar answered", s_bar_answered, 1);
	run_case("OK with button 2", s_ok_button, 1);
	run_case("a cancel with button 1", s_cancel_button, 1);
	run_case("an unknown end", s_unknown_end, 1);
	run_case("the result of a closed dialog", s_closed_result, 1);
	run_case("Close NULL", s_close_null, 1);
	run_case("a bar call on a list", s_bar_on_list, 1);
	run_case("a bar call on target 1", s_bar_target, 1);
	run_case("SetValue 101", s_bar_value, 1);
	run_case("Inc 101", s_bar_delta, 1);
	/* mode 3 (amendment 4, 25A) */
	static const int one[] = { 1, 4, 6, 7, 8 };
	for (unsigned i = 0; i < sizeof one / sizeof one[0]; i++) {
		g_type = one[i];
		snprintf(w, sizeof w, "mode 3, type %d, OK", g_type);
		run_case(w, c_sys_one, 0);
	}
	for (g_disp = 1; g_disp <= 3; g_disp++)
		for (g_btn = 1; g_btn <= 2; g_btn++) {
			snprintf(w, sizeof w, "mode 3, CONFIRM dispType %d, %s", g_disp, g_btn == 1 ? "YES" : "NO");
			run_case(w, c_sys_confirm, 0);
		}
	for (g_btn = 1; g_btn <= 2; g_btn++) {
		snprintf(w, sizeof w, "title F's OVERWRITE, %s", g_btn == 1 ? "YES" : "NO");
		run_case(w, c_sys_overwrite, 0);
	}
	static const int new_types[][2] = { { 2, 1 }, { 4, 1 }, { 7, 1 }, { 7, 2 }, { 7, 3 } };
	for (unsigned i = 0; i < sizeof new_types / sizeof new_types[0]; i++) {
		g_type = new_types[i][0];
		g_disp = new_types[i][1];
		snprintf(w, sizeof w, "title F's type %d, dispType %d, with its newItem", g_type, g_disp);
		run_case(w, c_sys_new_item, 0);
	}
	run_case("title D's NOSPACE, its way", c_sys_d, 0);
	g_type = 4;
	run_case("title E's NOSPACE", c_sys_e, 0);
	g_type = 6;
	run_case("title E's FILE_CORRUPTED", c_sys_e, 0);
	run_case("title F's NODATA", c_sys_f_nodata, 0);
	run_case("title F's CONFIRM with a name", c_sys_f_confirm, 0);
	run_case("one more title's NOSPACE_CONTINUABLE", c_sys_other, 0);
	run_case("the title closes a system message", c_sys_close, 0);
	run_case("title F's NODATA refused by a launcher not showing kind 5", s_sys_refused, 1);
	static const int stopped[] = { 0, 5, 9, 10, 11, 12, 13, 14, 15, -1 };
	for (unsigned i = 0; i < sizeof stopped / sizeof stopped[0]; i++) {
		g_type = stopped[i];
		snprintf(w, sizeof w, "system message type %d", g_type);
		run_case(w, s_sys_type, 1);
	}
	g_disp = 0;
	run_case("mode 3, dispType 0", s_sys_disp, 1);
	g_disp = 4;
	run_case("mode 3, dispType 4", s_sys_disp, 1);
	run_case("mode 3, NULL sysMsgParam", s_sys_null, 1);
	run_case("mode 3, sysMsgParam's reserved byte", s_sys_reserved, 1);
	run_case("mode 3, a non-zero animParam byte", s_sys_anim, 1);
	run_case("mode 3, optionParam @4", s_sys_opt4, 1);
	run_case("mode 3, optionParam's other byte", s_sys_opt_byte, 1);
	run_case("mode 3, back 2", s_sys_back2, 1);
	run_case("mode 3, another title's titleId", s_sys_other_title, 1);
	run_case("mode 3, itemStyle 3", s_sys_style, 1);
	run_case("mode 3, an items byte beside itemStyle", s_sys_items_byte, 1);
	static const int sys_subs[] = { 0x50, 0x60, 0x68, 0x80 };
	for (unsigned i = 0; i < sizeof sys_subs / sizeof sys_subs[0]; i++) {
		g_sub_at = sys_subs[i];
		snprintf(w, sizeof w, "mode 3 with the sub-parameter @%#x", g_sub_at);
		run_case(w, s_sys_sub, 1);
	}
	run_case("mode 3, no page (17A)", s_sys_no_page, 1);
	g_type = 1, g_btn = 2;
	run_case("NODATA answered button 2", s_sys_answer, 1);
	g_type = 2, g_btn = 3;
	run_case("CONFIRM answered button 3", s_sys_answer, 1);
	g_type = 3, g_btn = 3;
	run_case("OVERWRITE answered button 3", s_sys_answer, 1);
	g_type = 1, g_btn = 0;
	run_case("NODATA answered with a cancel", s_sys_answer, 1);
	g_type = 2, g_btn = 0;
	run_case("CONFIRM answered with a cancel", s_sys_answer, 1);
	run_case("the result of a closed system message", s_sys_closed_result, 1);
	g_type = 0;
	run_case("GetResult, a named save with no metadata", s_sys_param, 1);
	g_type = 1;
	run_case("GetResult, metadata without whole parameters", s_sys_param, 1);
	for (g_btn = 0; g_btn <= 1; g_btn++)
		for (g_type = 0; g_type <= 4; g_type++) {
			static const char *const what[] = { "../ESC", "32 bytes with no NUL", "empty", "..", "a backslash" };
			snprintf(w, sizeof w, "mode 3, name %d %s: not a save's name", g_btn, what[g_type]);
			run_case(w, s_sys_name, 1);
		}
	/* modes 1 and 5 as title F builds them (amendment 5) */
	for (g_var = 0; g_var < (int)(sizeof g_lists / sizeof g_lists[0]); g_var++) {
		snprintf(w, sizeof w, "title F's list: %s", g_lists[g_var].what);
		run_case(w, c_f_list, 0);
	}
	for (g_var = 0; g_var < 3; g_var++) {
		snprintf(w, sizeof w, "title F's bar, %s", g_var == 0 ? "a new save" : g_var == 1 ? "a load" : "a delete");
		run_case(w, c_f_bar, 0);
	}
	for (g_var = 0; g_var < S_LIST_CASES; g_var++) {
		snprintf(w, sizeof w, "title F's list, stop %d", g_var);
		run_case(w, s_list, 1);
	}
	for (g_var = 0; g_var < S_BAR_CASES; g_var++) {
		snprintf(w, sizeof w, "title F's bar, stop %d", g_var);
		run_case(w, s_bar, 1);
	}
	run_case("a list's save chosen with no metadata (the launcher's control)", s_list_no_param, 1);
	run_case("a list answered a name that is not a save's", s_list_escape, 1);
	nftw(g_root, rm_entry, 16, FTW_DEPTH | FTW_PHYS);
	printf("[savedata_dialog] %d checks, %d bad\n", g_n->checks, g_n->bad);
	return g_n->bad ? 1 : 0;
}
