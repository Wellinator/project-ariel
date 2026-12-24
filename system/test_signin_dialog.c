// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/signin_dialog.c against research/clean-room/lot4.md 3: the
 * grid of every call in every status the library can be in, the result record, a parameter
 * that points at nothing, two titles' own call sequences and a race for Initialize. Run by `make -C system check`, which also builds the library
 * with SIGNIN_MUTATION 1 to 8 (its header) and requires this test to fail against each. Exit 0 =
 * every expectation held.
 */
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceSigninDialogInitialize(void);
int sceSigninDialogOpen(const void *param);
int sceSigninDialogGetStatus(void);
int sceSigninDialogUpdateStatus(void);
int sceSigninDialogGetResult(void *result);
int sceSigninDialogClose(void);
int sceSigninDialogTerminate(void);

#define NOT_INIT ((int)0x81350001)
#define INIT     ((int)0x81350002)
#define PARAM    ((int)0x81350003)
#define STATE    ((int)0x81350005)
enum { NONE = 0, READY = 1, DONE = 3 };         /* the statuses a title reads; 2, running, never comes */

static int g_bad, g_checks;
static void expect(const char *what, const char *where, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s, %s: got %#llx, want %#llx\n", where, what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* the record inside a larger block: 12 bytes before it (it is int32-aligned, no more) and 23 after,
 * each byte its own value, never one the record gets (0 or 1) */
enum { BEFORE = 12, RECORD = 16, AFTER = 23 };
static _Alignas(16) uint8_t g_mem[BEFORE + RECORD + AFTER];
static uint8_t mark(int i) { return (uint8_t)(0x40 + i); }
static void mem_fill(void)
{
	for (int i = 0; i < (int)sizeof g_mem; i++)
		g_mem[i] = mark(i);
}

/* bytes of [from, to) that no longer hold their mark */
static int mem_changed(int from, int to)
{
	int n = 0;
	for (int i = from; i < to; i++)
		n += g_mem[i] != mark(i);
	return n;
}

/* the ways to stand in a status */
enum { AT_NONE, AT_READY, AT_OPENED, AT_CLOSED, PLACES };
static const char *const k_place[PLACES] = { "not initialised", "initialised", "finished by Open", "finished by Close" };
static void stand(int place)
{
	uint8_t param = 0x5a;
	sceSigninDialogTerminate();
	expect("the way there starts at none", k_place[place], sceSigninDialogGetStatus(), NONE);
	if (place != AT_NONE)
		expect("Initialize", k_place[place], sceSigninDialogInitialize(), 0);
	if (place == AT_OPENED)
		expect("Open", k_place[place], sceSigninDialogOpen(&param), 0);
	if (place == AT_CLOSED)
		expect("Close", k_place[place], sceSigninDialogClose(), 0);
}

static int open_it(void) { uint8_t param = 0; return sceSigninDialogOpen(&param); }
static int open_null(void) { return sceSigninDialogOpen(NULL); }
static int result_it(void) { return sceSigninDialogGetResult(g_mem + BEFORE); }
static int result_null(void) { return sceSigninDialogGetResult(NULL); }

/* the grid: what each call answers in each place, and the status it leaves */
struct cell { int answer, status; };
static const struct {
	const char *name;
	int (*call)(void);
	struct cell at[PLACES];         /* not initialised, initialised, finished by Open, by Close */
} k_grid[] = {
	{ "Terminate", sceSigninDialogTerminate, { { NOT_INIT, NONE }, { 0, NONE }, { 0, NONE }, { 0, NONE } } },
	{ "GetResult", result_it, { { NOT_INIT, NONE }, { STATE, READY }, { 0, DONE }, { 0, DONE } } },
	{ "GetResult(null)", result_null, { { NOT_INIT, NONE }, { STATE, READY }, { PARAM, DONE }, { PARAM, DONE } } },
	{ "Close", sceSigninDialogClose, { { NOT_INIT, NONE }, { 0, DONE }, { 0, DONE }, { 0, DONE } } },
	{ "UpdateStatus", sceSigninDialogUpdateStatus, { { NONE, NONE }, { READY, READY }, { DONE, DONE }, { DONE, DONE } } },
	{ "GetStatus", sceSigninDialogGetStatus, { { NONE, NONE }, { READY, READY }, { DONE, DONE }, { DONE, DONE } } },
	{ "Open(null)", open_null, { { NOT_INIT, NONE }, { PARAM, READY }, { PARAM, DONE }, { PARAM, DONE } } },
	{ "Open", open_it, { { NOT_INIT, NONE }, { 0, DONE }, { 0, DONE }, { 0, DONE } } },
	{ "Initialize", sceSigninDialogInitialize, { { 0, READY }, { INIT, READY }, { INIT, DONE }, { INIT, DONE } } },
};

/* the record after a GetResult that answered 0: cancelled (1), little-endian, then 12 zeros */
static void expect_cancelled(const char *where)
{
	int32_t word;
	memcpy(&word, g_mem + BEFORE, sizeof word);
	expect("the result word", where, word, 1);
	int rest = 0;
	for (int i = 4; i < RECORD; i++)
		rest += g_mem[BEFORE + i] != 0;
	expect("bytes 4 to 15 not zero", where, rest, 0);
}

static void grid(void)
{
	for (size_t c = 0; c < sizeof k_grid / sizeof *k_grid; c++)
		for (int place = 0; place < PLACES; place++) {
			char what[64];
			stand(place);
			mem_fill();
			expect(k_grid[c].name, k_place[place], k_grid[c].call(), k_grid[c].at[place].answer);
			snprintf(what, sizeof what, "the status after %s", k_grid[c].name);
			expect(what, k_place[place], sceSigninDialogGetStatus(), k_grid[c].at[place].status);
			int written = k_grid[c].call == result_it && k_grid[c].at[place].answer == 0;
			if (written)
				expect_cancelled(k_place[place]);
			else
				expect("record bytes changed", k_grid[c].name, mem_changed(BEFORE, BEFORE + RECORD), 0);
			expect("bytes changed before the record", k_grid[c].name, mem_changed(0, BEFORE), 0);
			expect("bytes changed after the record", k_grid[c].name, mem_changed(BEFORE + RECORD, sizeof g_mem), 0);
		}
}

/* Open(param) in a child standing in `place`: the signal that ended the child, -1 when Open came back
 * with `want`, -2 for anything else */
static int open_in_child(int place, const void *param, int want)
{
	int st = 0;
	fflush(stdout);
	pid_t c = fork();
	if (c == 0) {
		const struct rlimit no_core = { 0, 0 };
		setrlimit(RLIMIT_CORE, &no_core);
		stand(place);
		_exit(sceSigninDialogOpen(param) == want ? 0 : 1);
	}
	if (c < 0 || waitpid(c, &st, 0) != c)
		return -2;
	return WIFSIGNALED(st) ? WTERMSIG(st) : WIFEXITED(st) && WEXITSTATUS(st) == 0 ? -1 : -2;
}

/* Open reads its parameter: one that points at nothing faults in the title's call, once the status
 * lets the open go on */
static void unmapped_parameter(void)
{
	static const char where[] = "unmapped parameter";
	const size_t page = (size_t)sysconf(_SC_PAGESIZE);
	void *mem = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	expect("a page", where, mem != MAP_FAILED, 1);
	if (mem == MAP_FAILED)
		return;
	expect("Open, the page readable (the control)", where, open_in_child(AT_READY, mem, 0), -1);
	expect("the page closed", where, mprotect(mem, page, PROT_NONE), 0);
	expect("Open faults", where, open_in_child(AT_READY, mem, 0), SIGSEGV);
	expect("Open, finished before, faults", where, open_in_child(AT_OPENED, mem, 0), SIGSEGV);
	expect("Open before Initialize: the status first", where, open_in_child(AT_NONE, mem, NOT_INIT), -1);
	munmap(mem, page);
}

/* the two titles' sequences in Ariel's logs, each twice: the second is a full cycle after a Terminate */
static void titles(void)
{
	stand(AT_NONE);
	for (int round = 0; round < 2; round++) {
		const char *where = round ? "title E, again" : "title E";
		mem_fill();
		expect("Initialize", where, sceSigninDialogInitialize(), 0);
		expect("UpdateStatus", where, sceSigninDialogUpdateStatus(), READY);
		expect("Open", where, open_it(), 0);
		expect("UpdateStatus after it", where, sceSigninDialogUpdateStatus(), DONE);
		expect("GetResult", where, result_it(), 0);
		expect_cancelled(where);
		expect("Terminate", where, sceSigninDialogTerminate(), 0);
	}
	for (int round = 0; round < 2; round++) {
		const char *where = round ? "title F, again" : "title F";
		expect("Initialize", where, sceSigninDialogInitialize(), 0);
		expect("Open", where, open_it(), 0);
		expect("UpdateStatus", where, sceSigninDialogUpdateStatus(), DONE);
		expect("Terminate", where, sceSigninDialogTerminate(), 0);
	}
}

/* Initialize from two threads let go together: one gets it, one is told it is done */
#define RACES 200
static pthread_barrier_t g_gate;
static void *racer(void *answers)
{
	for (int i = 0; i < RACES; i++) {
		pthread_barrier_wait(&g_gate);
		((int *)answers)[i] = sceSigninDialogInitialize();
		pthread_barrier_wait(&g_gate);
	}
	return NULL;
}

static void race(void)
{
	static int answer[2][RACES];
	pthread_t th[2];
	int split = 0;
	stand(AT_NONE);
	pthread_barrier_init(&g_gate, NULL, 3);
	for (int k = 0; k < 2; k++)
		if (pthread_create(&th[k], NULL, racer, answer[k])) {
			printf("[bad] race: no thread\n");
			_exit(1);
		}
	for (int i = 0; i < RACES; i++) {
		pthread_barrier_wait(&g_gate);  /* go */
		pthread_barrier_wait(&g_gate);  /* both are back */
		int a = answer[0][i], b = answer[1][i];
		split += (a == 0 && b == INIT) || (a == INIT && b == 0);
		sceSigninDialogTerminate();
	}
	for (int k = 0; k < 2; k++)
		pthread_join(th[k], NULL);
	expect("rounds with one 0 and one ALREADY_INITIALIZED", "two threads", split, RACES);
}

int main(void)
{
	grid();
	unmapped_parameter();
	titles();
	race();
	printf("[signin] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
