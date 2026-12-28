// SPDX-License-Identifier: MIT
/*
 * Project Ariel - ariel-run: opens a PS5 title's executable as it is in the dump and runs it
 * natively (sdk/PROPOSAL-title-loader.md, approved 2026-11-07).
 *
 *   ariel-run --load-only [--control wrong-base] [--exec NAME] [--names TSV] TITLE_DIR
 *   ariel-run --until-trap [--run-for SECONDS [--pad-control | --pad-script FILE]] [--display [--fps]] [--flip-rate-cap N] [--title-option ID=VALUE ...] [--log FILE] [--perf-csv FILE] [--dump-shaders DIR] [--profile] [--control data-entry] [--exec NAME] [--names TSV] TITLE_DIR
 *   ariel-run --coverage [--control hide-ariel] [--exec NAME] TITLE_DIR
 *   ariel-run --send SOCKET 'COMMAND'
 *   ariel-run --check-fonts
 *
 * --coverage (Part III, import coverage before play; CPU only): see coverage() below; the
 * table across titles is tools/coverage.py.
 *
 * --check-fonts: each of the system's font files opened where libSceFont opens it and its SHA-256
 * checked (libs/font_files.c), a line for each. Exit 0 when all are right, 1 when not. No title is read.
 *
 * TITLE_DIR holds the executable (eboot.bin unless --exec) and the modules the title ships in
 * sce_module/ (*.prx, *.sprx; a dumper's backup copies such as *.prx.esbak are skipped). Nothing in
 * TITLE_DIR is written. When a module imports libSceLibcInternal (a PS5 system library), a second
 * instance of sce_module/libc.prx is loaded to answer it, by NID. --names: NID<TAB>library<TAB>name lines (system/libs/nid_names.tsv) so the
 * traps print names.
 *
 * Step 3 (--load-only): every file is read (SELF, fake SELF or ELF), its segments mapped at a base
 * the loader picks, relocated, and each import bound: to a module of the title that exports it,
 * else to Ariel's libraries (system/libs), else to a trap that names it. Then the self-checks
 * (module_check: RELATIVE slots, bound slots, the executable's process parameters) and the final
 * protections. Nothing of the title runs. Control: --control wrong-base relocates the executable
 * as if it were loaded one image span higher; the RELATIVE check must see it.
 *
 * Step 4 (--until-trap): the same, then the title runs on this thread until the first import
 * nothing provides, whose library, NID, name and caller (module+offset) are printed:
 * 1. the title's TLS (option 3A, tests/loader/README/steps-1-3.md step 2): this program's only TLS is one aligned
 *    block, whose end must be the thread pointer (checked, refused otherwise); the executable's
 *    PT_TLS image (filesz bytes, the rest zero) is copied to its top, tp - round(memsz, align);
 * 2. the shipped modules' DT_INIT, libc.prx first and then the others in name order, each called
 *    as init(0, NULL, NULL) (Kyty 4733b7e RuntimeLinker.cpp StartAllModules / StartModule, level
 *    3: a PS4 emulator; the PS5's own order and arguments are not measured);
 * 3. the executable's entry, called with rdi = a block {u64 argc = 1, argv[0], NULL} and rsi = an
 *    exit handler (Kyty RuntimeLinker.cpp run_entry and EntryParams; AnyPS5 6c1efc7
 *    docs/dev/ARCHITECTURE.md "Main-module entry registers": the same block shape, and the
 *    console's register contract "not measured").
 * --display (the screen, as root with the graphical session stopped: tests/plans/system-kms.tests):
 * VideoOut scans the title's own display buffers out on the connector (sdk/PROPOSAL-agc-runtime.md
 * 4A, amendment 1); without it the video out is headless (flips on a vblank clock). --fps, with
 * --display: the flips shown on the screen in each second, drawn on the overlay plane in the left
 * black column (sdk/PROPOSAL-overlay-plane.md A; a development aid, off by default).
 * --perf-csv FILE: one row per flip of port 1 (the frame telemetry's records, libs/frame_ring.h,
 * sdk/PROPOSAL-frame-telemetry.md); the summary gives the rows written and any lost. The records
 * go to a ring in shared memory: ARIEL_PERF_FD's (set by the launcher), else this process's own
 * memfd when --perf-csv or --fps asks for one.
 * --flip-rate-cap N (0, 1 or 2; the user's frame-rate cap, sdk/PROPOSAL-frame-rate-cap.md 3A, a
 * deviation the user chooses, off by default): port 1's flips at most every N + 1 vblanks, as if
 * the title had called sceVideoOutSetFlipRate(1, N), a higher rate of the title's own kept
 * (libs/videoout.c flip_rate_turn). The value for the whole run; a cap word (the status page's,
 * a later step) takes its place when set. Another N is a usage error.
 * --title-option ID=VALUE (any number, up to the system's limit for a command line; also with --load-only; sdk/PROPOSAL-title-speed-options.md, a
 * deviation the user chooses): an option of this title's option file, written into its modules in
 * memory after they are read and before they are relocated (loader/option_load.c). An option that does not
 * fit this title is not applied, the reason is an [option] line, and the title starts as it is. The
 * lines are repeated at the run's end. --title-option-dir DIR: another folder of option files than
 * title-options/ beside this program (the tests).
 * --allow-tess: accepted and does nothing: a tessellated draw reaches the GPU in every run since
 * 2026-12-11 (libs/agc_submit.c tess_draw); kept so the commands and plans that give it still run.
 * --dump-shaders DIR: every geometry or hull shader (types 2-7) the title creates is written to DIR
 * (made if missing, 0755) as shader-<seq>-t<type>.hdr (the header as the title passed it, before
 * relocation), .code and .txt (its registers with the program address, specials, user data and
 * semantics), for disassembly off the board (libs/agc_shader.c dump_shader; a diagnostic, off by
 * default).
 * --profile: every 5 s the log gets [profile] lines on where the run's time went in those 5 s: the
 * flips, command buffers and files opened; the process's CPU (user, system), storage and read-call
 * bytes and page faults (/proc/self/stat, /proc/self/io); each busy or running title thread with
 * its CPU share (and where it is with its registers, for the busiest running ones:
 * trap_sample_regs); and the functions
 * with the most time inside them (call_time.c ariel_call_time_interval). The title's main thread
 * is also observed every 100 ms (main_observe: its state, the innermost Ariel function it is in,
 * and where it runs when running), the observations counted by place ("[profile]   main: N x"),
 * and the same function table for its own calls alone ("[profile]   main:   " rows,
 * ariel_call_time_interval_main). A diagnostic, off by default.
 * ARIEL_MAIN_TRACE_MS=N in the environment (5..50, with or without --profile; a diagnostic, off by
 * default): the title's main thread sampled every N ms, each sample logged with its
 * CLOCK_MONOTONIC time and callers ("[main-trace] <ns> <state> <stack>", main_trace). A sample
 * costs about 1.3 ms over its sleep, so with it a tick of the watch thread is longer than 100 ms
 * (about 112 ms at N=10) and everything counted in ticks stretches with it: the 5 s profile
 * interval, the 10 s status line, the PS button's 2 s. A value outside 5..50 turns it off.
 * --run-for SECONDS: a title that reaches its main loop runs with no trap; after SECONDS the run
 * ends itself with a summary (the title's command buffers submitted, the flips shown, Ariel's
 * calls when they are counted: --profile or ARIEL_CALL_TIME=1) and exit 0, so the bench reads
 * "still running" and not a timeout.
 * --log FILE: the full log goes to FILE; the terminal gets a status line every 10 s (seconds,
 * flips, command buffers, files opened and the last one, pad bits seen) and the end of the run
 * (trap, fault, stop, summary). On any --until-trap run the PS (Home) button held 2 s ends the run
 * with the summary and exit 0: the PS button is the system's, not the title's. SIGTERM (the
 * launcher closing the title), SIGINT and SIGHUP do the same: the handler opens the GPU's gates at
 * once (loader/trap.c trap_term_init), the watch thread prints the summary within 100 ms.
 * --pad-control (requires --run-for; sdk/PROPOSAL-scripted-input.md, a development aid): the title's
 * pad reads come from a local channel, /tmp/ariel-ctl-<pid>/sock (an AF_UNIX stream socket in a 0700
 * directory, printed in the log and on the status terminal), driven with
 * `ariel-run --send SOCKET 'COMMAND'` (libs/pad_control.c; the commands: research/libScePad-spec.md).
 * The real controller's input is ignored, except its PS button, which still ends the run. `frame`
 * writes the shown buffer into that directory (frame-<n>.bin / .txt, libs/videoout.c; fetched and
 * made a PNG by `tools/ariel.py frame`). The directory and its frames are removed on every end that
 * prints the summary. --send prints the reply line and exits
 * 0 for `ok ...` / `not-read`, 1 for `error ...`, 2 for `busy`, 3 when there is no socket or reply.
 * --pad-script FILE (requires --run-for; not with --pad-control): the same commands from FILE, one
 * per line (blank lines and # comments skipped), plus `wait <signal> <value> <bound_s>`. The whole
 * file is parsed before the title loads (a bad line: "[error] --pad-script FILE:<line>: <why>",
 * exit 1). No socket: the lines run in order, each after the last one's reply, and each is logged
 * "[pad-script] line <n>: <cmd> -> <reply>". The first reply that is not `ok` stops the script with
 * the pad at rest; the run goes on until --run-for (or `end`). No idle timeout. Frames go to
 * /tmp/ariel-script-<pid>/, which is kept after the run (`tools/ariel.py frames` fetches them).
 * A trap is the expected end of a step-4 run (exit 0, "[stop]"); a fault (SIGSEGV / SIGILL /
 * SIGBUS outside the guards) exits 8 with the faulting code as module+offset; the entry returning
 * exits 5. Control: --control data-entry jumps to the executable's process parameters (a read-only,
 * non-executable page) instead of the entry; the run must end in a fault, not at a clean trap.
 * (A first control, entering one byte past the entry, still ran valid code and ended at a trap:
 * replaced.)
 *
 * Exit: 0 ok (or the control seen), 1 setup / format refused, 3 a check failed (or the control not
 * seen), 4 an unsupported relocation type, 5 the entry returned, 8 a fault.
 * ARIEL_END_FD (set by the launcher, sdk/PROPOSAL-title-end-notice.md): at an abnormal end (a
 * trap, a stop, a fault, exit 1 / 3 / 4 / 5) one end record with Ariel's error code goes to that
 * descriptor (ariel/title_end.h, docs/ERROR-CODES.md); the exit codes stay as above.
 * ARIEL_OPTION_FD (set by the launcher): what became of each --title-option (loader/option_file.h).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <pthread.h>
#include <getopt.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#include "ariel/device.h"
#include "ariel/title_end.h"
#include "build_stamp.h"
#include "font.h"
#include "frame_ring.h"
#include "module.h"
#include "option_load.h"
#include "pad_control.h"
#include "process.h"
#include "trap.h"

#define MAX_MODULES ARIEL_MAX_MODULES
#define TITLE_TLS_BYTES ARIEL_TLS_BLOCK

/* libs/kernel_sanitizer.c, libs/libc_core.c: the application heap of a stub libc.prx's title */
extern void *(*ariel_app_heap)(size_t n);
void *ariel_heap_malloc(size_t n);

/* The title's static TLS (option 3A). This must stay the only TLS in ariel-run: the executable's
 * TLS block then ends at the thread pointer (checked at start). */
static __thread uint8_t g_title_tls[TITLE_TLS_BYTES] __attribute__((aligned(64), tls_model("local-exec")));

/* Ariel's per-thread state lives at the bottom of the same block, below the title's part (the TLS
 * constraint of research/libkernel-spec/time_process.md: no TLS of ariel-run's own) */
_Static_assert(sizeof(struct ariel_thread) <= ARIEL_THREAD_AREA, "struct ariel_thread outgrew its area");
struct ariel_thread *ariel_thread(void)
{
	return (struct ariel_thread *)(void *)g_title_tls;
}

void ariel_kernel_data_init(void);
int ariel_memory_init(struct ariel_device *d);
int ariel_gpu_image(uint64_t va, uint64_t len);   /* kernel_direct.c */
int ariel_direct_pool_init(void);                 /* kernel_direct.c */

typedef void (*entry_fn)(void *params, void (*exit_fn)(void));

/* the loaded modules, index = module id - 1; g_nmods_loaded grows when the title loads one */
#define RUNTIME_TRAPS 16384
static struct module g_mods[MAX_MODULES];
static unsigned g_nmods_loaded;
static pthread_mutex_t g_load_lock = PTHREAD_MUTEX_INITIALIZER;

static void publish_module(unsigned i)
{
	struct ariel_module *am = &g_ariel.mods[g_mods[i].tls_index];
	am->name = g_mods[i].name;
	am->base = g_mods[i].base;
	am->span = g_mods[i].span;
	am->tls_image = g_mods[i].base + g_mods[i].tls_vaddr;
	am->tls_filesz = g_mods[i].tls_filesz;
	am->tls_memsz = g_mods[i].tls_memsz;
	am->tls_align = g_mods[i].tls_align;
	am->eh_hdr_vaddr = g_mods[i].eh_hdr_vaddr;
	am->eh_hdr_size = g_mods[i].eh_hdr_size;
	am->seg0_vaddr = g_mods[i].seg0_vaddr;
	am->seg0_size = g_mods[i].seg0_size;
	am->init = g_mods[i].init, am->fini = g_mods[i].fini;
	am->nseg = g_mods[i].nseg;
	for (unsigned k = 0; k < g_mods[i].nseg; k++) {
		am->seg_vaddr[k] = g_mods[i].seg_vaddr[k], am->seg_size[k] = g_mods[i].seg_size[k];
		am->seg_prot[k] = g_mods[i].seg_prot[k];
	}
	if (g_mods[i].tls_index > ariel_nmods())     /* the slot above first, then the count (process.h) */
		__atomic_store_n(&g_ariel.nmods, g_mods[i].tls_index, __ATOMIC_RELEASE);
}

/* sceKernelLoadStartModule's loader half (research/libkernel-spec/modules.md): load the module at
 * the Linux path, relocate and bind it, protect it, rebind the earlier modules' slots it now
 * provides, publish its TLS, run DT_INIT(args, argp, NULL). Returns the module id (the handle) or
 * -1; *res gets the init result. A path loaded before returns its first handle (open question:
 * a reference count or a new handle; logged). */
int ariel_load_runtime(const char *path, size_t args, const void *argp, int *res)
{
	pthread_mutex_lock(&g_load_lock);
	const char *slash = strrchr(path, '/');
	const char *base = slash ? slash + 1 : path;
	for (unsigned i = 0; i < g_nmods_loaded; i++)
		if (!strcmp(g_mods[i].name, base)) {
			printf("[load] %s is already loaded (module id %u): the same handle\n", base, i + 1);
			pthread_mutex_unlock(&g_load_lock);
			return (int)i + 1;
		}
	unsigned n = g_nmods_loaded;
	if (n == MAX_MODULES || module_load(&g_mods[n], path, n + 1)) {
		pthread_mutex_unlock(&g_load_lock);
		return -1;
	}
	struct module *m = &g_mods[n];
	trap_add_module(m->name, (uint64_t)(uintptr_t)m->base, m->span);
	int r = module_link(m, g_mods, n + 1);
	module_print(m);
	unsigned fails = r ? 1 : module_check(m, g_mods, n + 1);
	if (!r && !fails && ariel_gpu_image((uint64_t)(uintptr_t)m->base, m->span)) {
		printf("[load] %s: its image cannot be made GPU-visible; not started\n", m->name);
		pthread_mutex_unlock(&g_load_lock);
		return -1;
	}
	if (r || fails || module_protect(m)) {
		printf("[load] %s: %s; not started\n", m->name, r < 0 ? "link error" : r ? "unsupported relocations" :
		       fails ? "a check failed" : "protections refused");
		pthread_mutex_unlock(&g_load_lock);
		return -1;
	}
	for (unsigned i = 0; i < n; i++) {
		int k = module_rebind(&g_mods[i], m);
		if (k > 0)
			printf("[load] %s: %d import slot(s) of %s now bound to it\n", m->name, k, g_mods[i].name);
		else if (k < 0)
			printf("[load] %s: rebinding %s failed\n", m->name, g_mods[i].name);
	}
	publish_module(n);
	g_nmods_loaded = n + 1;
	pthread_mutex_unlock(&g_load_lock);
	int ir = 0;
	if (m->init) {
		printf("[init] %s: DT_INIT at %s+%#" PRIx64 " (args %zu)\n", m->name, m->name, m->init, args);
		ir = ((int (*)(size_t, const void *, void *))(m->base + m->init))(args, argp, NULL);
		printf("[init] %s returned %d\n", m->name, ir);
	}
	if (res)
		*res = ir;
	return (int)n + 1;
}
/* sceKernelDlsym's loader half (research/libkernel-spec/modules.md): the address a title module
 * exports under this NID in any of its export libraries. Handle 0 searches every module in load
 * order (the executable first), skipping the second libc.prx instance that stands in for a system
 * library; handle n searches module id n only. 0 when nothing exports it. */
uint64_t ariel_module_dlsym(int handle, const char *nid)
{
	uint64_t a = 0;
	pthread_mutex_lock(&g_load_lock);
	if (handle == 0) {
		for (unsigned i = 0; i < g_nmods_loaded && !a; i++)
			if (!g_mods[i].serves)
				a = module_find_export(&g_mods[i], NULL, nid);
	} else if (handle > 0 && (unsigned)handle <= g_nmods_loaded) {
		a = module_find_export(&g_mods[handle - 1], NULL, nid);
	}
	pthread_mutex_unlock(&g_load_lock);
	return a;
}

typedef int (*init_fn)(size_t args, const void *argp, void *func);

void ariel_status(const char *msg);     /* trap.c */

static void title_exit(void)
{
	ariel_pad_control_cleanup();
	ariel_status("[exit] the title called the exit handler\n");
	ariel_stop_settle();    /* fix A (trap.h): the GPU buffers handed over carried out first */
	_exit(0);
}

static bool is_module_file(const char *n)
{
	size_t l = strlen(n);
	return (l > 4 && !strcmp(n + l - 4, ".prx")) || (l > 5 && !strcmp(n + l - 5, ".sprx"));
}

static int by_name(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

static int setup_tls(const struct module *exe)
{
	uintptr_t tp, fs0;
	__asm__ volatile("mov %%fs:0, %0" : "=r"(fs0));
	tp = (uintptr_t)__builtin_thread_pointer();
	uintptr_t end = (uintptr_t)&g_title_tls[TITLE_TLS_BYTES];
	if (fs0 != tp || end != tp) {
		printf("[tls] refused: %%fs:0 %#" PRIxPTR ", thread pointer %#" PRIxPTR ", the loader's block ends at %#" PRIxPTR
		       " (it must end at the thread pointer)\n", fs0, tp, end);
		return -1;
	}
	uint64_t align = exe->tls_align ? exe->tls_align : 1;
	uint64_t size = (exe->tls_memsz + align - 1) / align * align;
	if (size > TITLE_TLS_BYTES - ARIEL_THREAD_AREA || exe->tls_filesz > exe->tls_memsz) {
		printf("[tls] refused: the title's TLS (%#" PRIx64 " bytes, align %#" PRIx64 ") does not fit\n",
		       exe->tls_memsz, exe->tls_align);
		return -1;
	}
	g_ariel.title_tls_size = size;
	ariel_title_tls_init();     /* the same copy every thread Ariel starts makes (pthread_thread.c) */
	printf("[tls] thread pointer %#" PRIxPTR " = %%fs:0 = the end of the loader's block; the title's %#" PRIx64
	       " bytes at tp - %#" PRIx64 "\n", tp, exe->tls_memsz, size);
	return 0;
}

unsigned ariel_agc_submit_buffers(void);
int ariel_videoout_flips(int handle);
void ariel_videoout_flip_rate_cap_option(int n);
void ariel_videoout_flip_rate_cap_word(const _Atomic uint32_t *w);
void ariel_agc_submit_report_targets(void);
void ariel_videoout_report(void);
void ariel_agc_submit_report_time(void);
void ariel_agc_submit_report_tess(void);
void ariel_agc_prim_state_report(void);
void ariel_pad_report(void);

unsigned ariel_file_opens(char *last, size_t n);
bool ariel_pad_home(uint32_t *seen);
void ariel_status(const char *msg);
extern int g_status_fd;

static uint64_t mono_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}
static uint64_t g_start_ms;

/* the dialog page (libs/dialog_page.h, sdk/PROPOSAL-ime-dialog-channel.md): libSceImeDialog reads
 * ARIEL_DIALOG_FD once and unsets it, as perf_init does ARIEL_PERF_FD (libs/ime_dialog.c) */
void ariel_ime_dialog_page_setup(void);

/* ---- frame telemetry's ring and CSV (sdk/PROPOSAL-frame-telemetry.md 2A; libs/frame_ring.h) ----
 * The ring of port 1's flip records lives in shared memory when someone reads it: the launcher's
 * (ARIEL_PERF_FD), or this process's own memfd for --perf-csv / --fps. --perf-csv FILE: a thread
 * drains the ring every 200 ms (it holds 1024 records, 17 s at 60 Hz) into FILE, one row per
 * record, flushed each time; the summary drains the rest. A trap's end leaves the rows up to the
 * last drain. */
void ariel_videoout_frame_ring(struct ariel_frame_ring *ring);
void ariel_videoout_held_early(void);
static struct ariel_frame_ring *g_perf_ring;
static FILE *g_perf_csv;
static const char *g_perf_csv_path;
static pthread_mutex_t g_perf_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_perf_next, g_perf_lost, g_perf_rows;

static int perf_init(const char *csv, bool fps)
{
	const char *v = getenv(ARIEL_PERF_FD_ENV);
	int fd = -1;
	const char *whose = "the launcher's";
	if (v && *v) {
		char *e;
		long l = strtol(v, &e, 10);
		unsetenv(ARIEL_PERF_FD_ENV);    /* not the title's to see */
		if (*e || l < 0 || l > 65535 || fcntl((int)l, F_SETFD, FD_CLOEXEC)) {
			printf("[perf] %s=%s is not an open descriptor: no shared ring\n", ARIEL_PERF_FD_ENV, v);
		} else {
			fd = (int)l;
		}
	} else if (csv || fps) {
		fd = memfd_create("ariel-perf", MFD_CLOEXEC);
		whose = "its own";
		if (fd < 0)
			printf("[perf] memfd_create: %s: no shared ring\n", strerror(errno));
	}
	if (fd >= 0) {
		g_perf_ring = ariel_frame_ring_map(fd);
		if (!g_perf_ring)
			printf("[perf] the ring cannot be mapped from %s memfd (%s)\n", whose, strerror(errno));
		else {
			ariel_videoout_frame_ring(g_perf_ring);
			if (v && *v) {          /* the launcher's block: its system status page too */
				g_ariel.system_page = g_perf_ring;
				ariel_videoout_held_early();    /* the hold answered while the title loads */
				/* the user's frame-rate cap: the launcher's word, read at each flip, wins over
				 * --flip-rate-cap from the first flip on (sdk/PROPOSAL-frame-rate-cap.md 3A); not
				 * for this process's own memfd, where the option stands */
				ariel_videoout_flip_rate_cap_word(ariel_system_rate_cap_word(g_perf_ring));
				printf("[perf] the frame-rate cap: the launcher's status page word (rate %u now), "
				       "read at each flip\n", __atomic_load_n(&g_perf_ring->rate_cap, __ATOMIC_ACQUIRE));
			}
			printf("[perf] port 1's flip records in %s shared ring (%zu bytes, %u records)\n", whose,
			       sizeof *g_perf_ring, ARIEL_FRAME_RING_N);
		}
	}
	if (!csv)
		return 0;
	if (!g_perf_ring) {
		fprintf(stderr, "[error] --perf-csv %s: no ring to read\n", csv);
		return -1;
	}
	g_perf_csv = fopen(csv, "we");
	if (!g_perf_csv) {
		fprintf(stderr, "[error] --perf-csv %s: cannot open\n", csv);
		return -1;
	}
	g_perf_csv_path = csv;
	fputs(ARIEL_FRAME_CSV_HEADER, g_perf_csv);
	fflush(g_perf_csv);
	return 0;
}

static void perf_drain(void)
{
	static struct ariel_frame_rec buf[256];
	pthread_mutex_lock(&g_perf_lock);
	if (g_perf_csv) {
		for (unsigned n; (n = ariel_frame_drain(g_perf_ring, &g_perf_next, buf, 256u, &g_perf_lost));) {
			for (unsigned i = 0; i < n; i++)
				ariel_frame_csv_row(g_perf_csv, &buf[i]);
			g_perf_rows += n;
		}
		fflush(g_perf_csv);
	}
	pthread_mutex_unlock(&g_perf_lock);
}

static void *perf_csv_thread(void *arg)
{
	(void)arg;
	for (;;) {
		usleep(200000);
		perf_drain();
	}
	return NULL;
}

static void perf_report(void)
{
	perf_drain();
	pthread_mutex_lock(&g_perf_lock);
	if (g_perf_csv)
		printf("[run] --perf-csv %s: %llu row(s), %llu record(s) overwritten before they were read\n",
		       g_perf_csv_path, (unsigned long long)g_perf_rows, (unsigned long long)g_perf_lost);
	pthread_mutex_unlock(&g_perf_lock);
}

/* the summary (the log; its first line also on the terminal with --log), then exit 0 */
static void summary_exit(const char *why)
{
	char line[512];
	ariel_pad_control_cleanup();    /* --pad-control: the socket and its directory */
	/* the GPU buffers already queued are carried out first: an exit with the CP at a rendering
	 * wait's gate leaves it waiting for good, and the kernel resets the ring (board
	 * 20261109-164747-system, title B killed by the bench's timeout) */
	unsigned left = ariel_agc_submit_settle(3000000000ull);
	if (left) {
		snprintf(line, sizeof line, "[run] %u queued GPU buffer(s) not carried out (waited 3 s at most)\n", left);
		ariel_status(line);
	}
	char calls[96] = "the calls into Ariel's libraries not counted (--profile or ARIEL_CALL_TIME=1)";
	if (ariel_call_timed())
		snprintf(calls, sizeof calls, "%llu call(s) into Ariel's libraries", (unsigned long long)g_ariel.calls);
	snprintf(line, sizeof line, "[run] %s after %llu s with no trap: %u command buffer(s) submitted, %d flip(s) "
		 "shown on port 1, %s\n", why,
		 (unsigned long long)((mono_ms() - g_start_ms) / 1000u), ariel_agc_submit_buffers(), ariel_videoout_flips(1),
		 calls);
	ariel_status(line);
	trap_note_say();                        /* the title's options (loader/option_load.c) */
	ariel_agc_submit_report_queues();       /* W4-a: the held buffers, every queue's state */
	ariel_videoout_report();
	perf_report();
	ariel_agc_submit_report_time();
	ariel_call_time_report();
	ariel_direct_report();
	ariel_pad_report();
	ariel_agc_prim_state_report();
	ariel_agc_submit_report_tess();
	ariel_agc_submit_report_targets();
	fflush(stdout);
	_exit(0);
}

/* --pad-control: the run's part of `status` (t as the [status] line's), and `end` */
int ariel_videoout_last_sample(uint64_t *sig);
static void control_status(char *out, size_t n, char *last, size_t last_n)
{
	uint64_t sig;
	int lit = ariel_videoout_last_sample(&sig);
	char lits[16] = "-", sigs[24] = "-";
	if (lit >= 0) {
		snprintf(lits, sizeof lits, "%d", lit);
		snprintf(sigs, sizeof sigs, "%016" PRIx64, sig);
	}
	unsigned opens = ariel_file_opens(last, last_n);
	snprintf(out, n, "t=%.1f flips=%d buffers=%u opens=%u lit=%s sig=%s", (double)(mono_ms() - g_start_ms) / 1e3,
		 ariel_videoout_flips(1), ariel_agc_submit_buffers(), opens, lits, sigs);
}

static void control_end(void)
{
	summary_exit("the --pad-control / --pad-script end command ended the run");
}

/* --pad-script `wait`: the counters status gives, every 10 ms during a wait (a mutex each) */
static void control_counters(struct ariel_pad_control_counters *k)
{
	char last[1];
	k->flips = ariel_videoout_flips(1);
	k->opens = ariel_file_opens(last, sizeof last);
	k->lit = ariel_videoout_last_sample(&k->sig);
}

/* `frame`: libs/videoout.c's request (a copy of the shown buffer by the flip worker, written by its
 * writer thread into the channel's directory; sdk/PROPOSAL-scripted-input.md step 2) */
int ariel_videoout_frame_ask(const char *dir, unsigned *n, char *why, size_t why_n);
int ariel_videoout_frame_poll(unsigned n, char *out, size_t out_n);

static const struct ariel_pad_control_ops g_control_ops = { control_status, control_end, ariel_videoout_frame_ask,
							    ariel_videoout_frame_poll, 0, control_counters,
							    false /* `home` refused: the PS button ends the run */,
							    NULL /* "the title" */, NULL /* no opt-in named */ };

/* --send: one command to a --pad-control run; the reply on stdout */
static int send_main(const char *sock, const char *cmd)
{
	char reply[1024];
	if (ariel_pad_control_request(sock, cmd, reply, sizeof reply)) {
		fprintf(stderr, "[error] --send: %s\n", reply);
		return 3;
	}
	printf("%s\n", reply);
	return !strncmp(reply, "ok", 2) || !strcmp(reply, "not-read") ? 0 : !strcmp(reply, "busy") ? 2 : 1;
}

/* --run-for: the summary after the time */
static void *run_for(void *arg)
{
	sleep((unsigned)(uintptr_t)arg);
	summary_exit("the title ran its --run-for time");
	return NULL;
}

/* the stall report: when no flip came in the last 10 s, each title thread that used CPU in that
 * time or is running now: its CPU share (from /proc/self/task/<tid>/stat utime + stime), its
 * state, and for a running one where it is (trap_sample) */
void ariel_threads_each(void (*cb)(void *arg, const char *name, int ltid, pthread_t host, uintptr_t stack_lo,
				   uintptr_t stack_hi), void *arg);
#define CPU_SLOTS 256
static struct { int ltid; unsigned long ticks; } g_cpu[CPU_SLOTS];

static bool task_stat(int ltid, char *state, unsigned long *ticks)
{
	char path[64], buf[1024];
	snprintf(path, sizeof path, "/proc/self/task/%d/stat", ltid);
	FILE *f = fopen(path, "r");
	if (!f)
		return false;
	size_t r = fread(buf, 1, sizeof buf - 1, f);
	fclose(f);
	buf[r] = 0;
	const char *p = strrchr(buf, ')');      /* the name may hold spaces; the fields follow it */
	unsigned long ut = 0, st = 0;
	if (!p || sscanf(p + 2, "%c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", state, &ut, &st) != 3)
		return false;
	*ticks = ut + st;
	return true;
}

/* the CPU table brought up to date, nothing printed */
static void cpu_refresh(void *arg, const char *name, int ltid, pthread_t host, uintptr_t lo, uintptr_t hi)
{
	(void)arg, (void)name, (void)host, (void)lo, (void)hi;
	char state;
	unsigned long ticks;
	if (!task_stat(ltid, &state, &ticks))
		return;
	for (int i = 0; i < CPU_SLOTS; i++)
		if (g_cpu[i].ltid == ltid || !g_cpu[i].ltid) {
			g_cpu[i].ltid = ltid;
			g_cpu[i].ticks = ticks;
			return;
		}
}

static void stall_one(void *arg, const char *name, int ltid, pthread_t host, uintptr_t lo, uintptr_t hi)
{
	unsigned *shown = arg;
	char state = '?';
	unsigned long ticks = 0, before = 0;
	if (!task_stat(ltid, &state, &ticks))
		return;
	int slot = -1;
	for (int i = 0; i < CPU_SLOTS && slot < 0; i++)
		if (g_cpu[i].ltid == ltid || !g_cpu[i].ltid)
			slot = i;
	if (slot >= 0) {
		before = g_cpu[slot].ltid ? g_cpu[slot].ticks : ticks;
		g_cpu[slot].ltid = ltid;
		g_cpu[slot].ticks = ticks;
	}
	long hz = sysconf(_SC_CLK_TCK);
	unsigned pct = hz > 0 ? (unsigned)((ticks - before) * 100u / ((unsigned long)hz * 10u)) : 0;
	if (pct < 2 && state != 'R')
		return;
	char where[1200] = "";
	if (state == 'R' && trap_sample(host, lo, hi, where, sizeof where))
		snprintf(where, sizeof where, "(no sample)");
	char line[1400];
	snprintf(line, sizeof line, "[status]   thread \"%.32s\" (tid %d) %c, %u%% CPU in the last 10 s%s%s\n", name, ltid,
		 state, pct, where[0] ? ", at " : "", where);
	ariel_status(line);
	(*shown)++;
}

/* --profile: every 5 s, where the run's time went in those 5 s (the log). Its own per-thread table
 * (the stall report keeps g_cpu); only the watch thread runs it. */
static bool g_profile;
static struct { int ltid; unsigned long ticks; } g_prof_cpu[CPU_SLOTS];
struct prof_totals { unsigned long utime, stime, minflt, majflt; unsigned long long rchar, read_bytes; bool io; };
struct prof_threads { unsigned long ms; unsigned shown, idle, sampled; };

static bool prof_proc(struct prof_totals *t)
{
	char buf[1024];
	FILE *f = fopen("/proc/self/stat", "r");
	if (!f)
		return false;
	size_t r = fread(buf, 1, sizeof buf - 1, f);
	fclose(f);
	buf[r] = 0;
	const char *p = strrchr(buf, ')');      /* fields 3 on follow the name (proc(5)) */
	/* 3 state, 4 ppid, 5 pgrp, 6 session, 7 tty_nr, 8 tpgid, 9 flags, 10 minflt, 11 cminflt,
	 * 12 majflt, 13 cmajflt, 14 utime, 15 stime */
	if (!p || sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %lu %*u %lu %*u %lu %lu", &t->minflt, &t->majflt,
			 &t->utime, &t->stime) != 4)
		return false;
	t->io = false;
	f = fopen("/proc/self/io", "r");
	if (f) {
		char line[128];
		unsigned found = 0;
		while (fgets(line, sizeof line, f)) {
			if (sscanf(line, "rchar: %llu", &t->rchar) == 1)
				found |= 1;
			else if (sscanf(line, "read_bytes: %llu", &t->read_bytes) == 1)
				found |= 2;
		}
		fclose(f);
		t->io = found == 3;
	}
	return true;
}

static void prof_thread(void *arg, const char *name, int ltid, pthread_t host, uintptr_t lo, uintptr_t hi)
{
	struct prof_threads *pt = arg;
	char state = '?';
	unsigned long ticks = 0, before = 0;
	if (!task_stat(ltid, &state, &ticks))
		return;
	int slot = -1;
	for (int i = 0; i < CPU_SLOTS && slot < 0; i++)
		if (g_prof_cpu[i].ltid == ltid || !g_prof_cpu[i].ltid)
			slot = i;
	if (slot >= 0) {
		before = g_prof_cpu[slot].ltid ? g_prof_cpu[slot].ticks : 0;   /* a new thread: since its start */
		g_prof_cpu[slot].ltid = ltid;
		g_prof_cpu[slot].ticks = ticks;
	} else {
		before = ticks;                 /* the table is full: no share to give */
	}
	long hz = sysconf(_SC_CLK_TCK);
	unsigned pct = hz > 0 && pt->ms ? (unsigned)((ticks - before) * 100000u / ((unsigned long)hz * pt->ms)) : 0;
	if (pct < 2 && state != 'R') {
		pt->idle++;
		return;
	}
	char where[2600] = "";        /* 8 frames x 160, 4 stack words, 16 registers: ~2.1 KB at most */
	if (state == 'R' && pct >= 20 && pt->sampled < 4) {
		pt->sampled++;
		if (trap_sample_regs(host, lo, hi, where, sizeof where))
			snprintf(where, sizeof where, "(no sample)");
	}
	printf("[profile]   thread \"%.32s\" (tid %d) %c, %u%% CPU%s%s\n", name, ltid, state, pct,
	       where[0] ? ", at " : "", where);
	pt->shown++;
}

/* --profile: the title's main thread observed at each 100 ms tick of the watch thread. One key per
 * observation: its state (/proc/self/task/<tid>/stat), the innermost Ariel function it is inside,
 * and, when it is running, where (trap_sample_site, SIGPROF: the 5 s samples' signal). A thread
 * the kernel reports not running is not signalled, its Ariel function read from process.h
 * g_ariel_call_main_cur; the state can change between the read and the signal, so a call that
 * just began to wait can still be interrupted (SA_RESTART restarts most waits, not epoll_wait,
 * select or sigtimedwait: signal(7)), a known limit of the diagnostic, ten times a second.
 * Counted per interval; profile_tick prints them. */
#define MAIN_KEYS 64
static struct { char key[256]; unsigned n; } g_main_keys[MAIN_KEYS];
static unsigned g_main_nkeys, g_main_seen, g_main_other;
static struct { int ltid; pthread_t host; uintptr_t lo, hi; } g_main_th;

static void main_find(void *arg, const char *name, int ltid, pthread_t host, uintptr_t lo, uintptr_t hi)
{
	(void)arg;
	if (!strcmp(name, "(main)") && !g_main_th.ltid)
		g_main_th.ltid = ltid, g_main_th.host = host, g_main_th.lo = lo, g_main_th.hi = hi;
}

static void main_observe(void)
{
	if (!g_main_th.ltid)
		ariel_threads_each(main_find, NULL);
	char state = '?';
	unsigned long ticks;
	if (!g_main_th.ltid || !task_stat(g_main_th.ltid, &state, &ticks))
		return;
	char site[200] = "", key[256];
	const char *call = NULL;
	if (state == 'R') {
		if (trap_sample_site(g_main_th.host, g_main_th.lo, g_main_th.hi, site, sizeof site, &call))
			snprintf(site, sizeof site, "(no sample)");
	} else {
		const struct ariel_call_stat *c = __atomic_load_n(&g_ariel_call_main_cur, __ATOMIC_RELAXED);
		call = c ? c->name : NULL;
	}
	snprintf(key, sizeof key, "%c in %s%s%s", state, call ? call : "no Ariel function", site[0] ? ", at " : "", site);
	g_main_seen++;
	for (unsigned i = 0; i < g_main_nkeys; i++)
		if (!strcmp(g_main_keys[i].key, key)) {
			g_main_keys[i].n++;
			return;
		}
	if (g_main_nkeys < MAIN_KEYS) {
		snprintf(g_main_keys[g_main_nkeys].key, sizeof g_main_keys[0].key, "%s", key);
		g_main_keys[g_main_nkeys++].n = 1;
	} else {
		g_main_other++;
	}
}

/* ARIEL_MAIN_TRACE_MS=N (5..50; a diagnostic, off by default, with or without --profile, whose
 * per-call timing weighs on what the samples show; the tick it runs in then lasts longer than
 * 100 ms, see the file's header): the watch thread samples the main thread every N ms and logs each sample
 * with its CLOCK_MONOTONIC time (the perf CSV's clock) and its callers, "[main-trace] <ns> <state>
 * <stack>": what the main thread runs inside one long frame. The same thread takes every sample,
 * so the SIGPROF hand-over is never shared. */
static unsigned g_main_trace_ms;

static void main_trace(void)
{
	char state = '?', where[2600];
	unsigned long ticks;
	if (!g_main_th.ltid)
		ariel_threads_each(main_find, NULL);
	if (!g_main_th.ltid || !task_stat(g_main_th.ltid, &state, &ticks))
		return;
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	if (state != 'R' || trap_sample(g_main_th.host, g_main_th.lo, g_main_th.hi, where, sizeof where))
		where[0] = 0;
	printf("[main-trace] %llu %c %s\n", (unsigned long long)t.tv_sec * 1000000000ull + (unsigned long long)t.tv_nsec,
	       state, where);
}

static int by_count(const void *a, const void *b)
{
	const typeof(g_main_keys[0]) *x = a, *y = b;
	return x->n < y->n ? 1 : x->n > y->n ? -1 : strcmp(x->key, y->key);
}

/* the interval's main-thread observations, most first, then a new interval */
static void main_report(void)
{
	qsort(g_main_keys, g_main_nkeys, sizeof g_main_keys[0], by_count);
	printf("[profile]   main thread: %u observation(s) (one each 100 ms), %u place(s)%s; the %u most:\n", g_main_seen,
	       g_main_nkeys + (g_main_other ? 1 : 0), g_main_other ? " (the table full: the rest as \"other\")" : "",
	       g_main_nkeys < 12 ? g_main_nkeys : 12);
	for (unsigned i = 0; i < g_main_nkeys && i < 12; i++)
		printf("[profile]   main: %4u x %s\n", g_main_keys[i].n, g_main_keys[i].key);
	if (g_main_other)
		printf("[profile]   main: %4u x other places\n", g_main_other);
	g_main_nkeys = g_main_seen = g_main_other = 0;
}

static void profile_tick(void)
{
	static struct prof_totals last;
	static unsigned last_flips, last_buffers, last_opens;
	static uint64_t last_ms;
	if (!last_ms)
		last_ms = g_start_ms;   /* the first interval: since the start */
	uint64_t now = mono_ms();
	unsigned long ms = (unsigned long)(now - last_ms);
	char lastname[256];
	unsigned opens = ariel_file_opens(lastname, sizeof lastname);
	unsigned flips = (unsigned)ariel_videoout_flips(1), buffers = ariel_agc_submit_buffers();
	struct prof_totals t = { 0 };
	bool ok = prof_proc(&t);
	long hz = sysconf(_SC_CLK_TCK);
	double u = ok && hz > 0 ? (double)(t.utime - last.utime) / hz : 0;
	double sy = ok && hz > 0 ? (double)(t.stime - last.stime) / hz : 0;
	char io[160];
	if (ok && t.io)
		snprintf(io, sizeof io, "storage read +%.1f MB (read_bytes), read calls +%.1f MB (rchar)",
			 (t.read_bytes - last.read_bytes) / 1e6, (t.rchar - last.rchar) / 1e6);
	else
		snprintf(io, sizeof io, "io n/a");
	printf("[profile] %llu s: +%u flips, +%u command buffers, +%u files opened; process CPU user %.2f s, system %.2f s "
	       "(%.2f cores busy); %s; major faults +%lu, minor faults +%lu\n",
	       (unsigned long long)((now - g_start_ms) / 1000u), flips - last_flips, buffers - last_buffers, opens - last_opens,
	       u, sy, ms ? (u + sy) * 1000.0 / ms : 0.0, io, ok ? t.majflt - last.majflt : 0ul,
	       ok ? t.minflt - last.minflt : 0ul);
	struct prof_threads pt = { ms, 0, 0, 0 };
	ariel_threads_each(prof_thread, &pt);
	printf("[profile]   %u other title thread(s) idle (under 2%% CPU and not running)\n", pt.idle);
	main_report();
	ariel_call_time_interval("[profile]   ", 10);
	ariel_call_time_interval_main("[profile]   main: ", 10);
	fflush(stdout);
	if (ok) {
		if (!t.io)
			t.rchar = last.rchar, t.read_bytes = last.read_bytes;
		last = t;
	}
	last_flips = flips, last_buffers = buffers, last_opens = opens, last_ms = now;
}

/* --log: every 10 s a status line on the terminal (the full log goes to the file); and, on any run
 * with a controller, the PS (Home) button held 2 s ends the run with the summary: the PS button is
 * the system's, never the title's (sdk/include/ariel/pad.h), as on the console */
static void *watch(void *arg)
{
	(void)arg;
	unsigned last_flips = 0, held_ms = 0;
	for (unsigned tick = 1;; tick++) {
		if (g_main_trace_ms) {
			for (unsigned ms = g_main_trace_ms; ms < 100u; ms += g_main_trace_ms) {
				struct timespec part = { 0, (long)g_main_trace_ms * 1000000 };
				nanosleep(&part, NULL);
				main_trace();
			}
			struct timespec rest = { 0, (long)(100u - (99u / g_main_trace_ms) * g_main_trace_ms) * 1000000 };
			nanosleep(&rest, NULL);
		} else {
			struct timespec ts = { 0, 100000000 };
			nanosleep(&ts, NULL);
		}
		uint32_t seen = 0;
		held_ms = ariel_pad_home(&seen) ? held_ms + 100u : 0u;
		if (held_ms >= 2000u)
			summary_exit("the PS button ended the run");
		int sig = trap_term_signal();   /* the gates were opened in the handler already */
		if (sig)
			summary_exit(sig == SIGTERM ? "the system closed the title (SIGTERM)" :
				     sig == SIGINT ? "the run was interrupted (SIGINT)" : "the terminal went away (SIGHUP)");
		if (g_profile) {
			main_observe();
			if (!(tick % 50u))
				profile_tick();
		}
		if (g_status_fd < 0 || tick % 100u)
			continue;
		char last[256], line[640];
		unsigned opens = ariel_file_opens(last, sizeof last);
		unsigned flips = (unsigned)ariel_videoout_flips(1);
		snprintf(line, sizeof line, "[status] %4llu s: %u flips (%u in the last 10 s), %u command buffers, %u files "
			 "opened (last %.120s), pad bits seen %#x; hold PS 2 s to end\n",
			 (unsigned long long)((mono_ms() - g_start_ms) / 1000u), flips, flips - last_flips,
			 ariel_agc_submit_buffers(), opens, last[0] ? last : "-", seen);
		ariel_status(line);
		/* the CPU table is kept current every 10 s, so a stall's shares cover its last 10 s */
		unsigned shown = 0;
		if (flips && flips == last_flips) {
			ariel_status("[status]   no flip in the last 10 s: the title's busy or running threads:\n");
			ariel_threads_each(stall_one, &shown);
			if (!shown)
				ariel_status("[status]   none (every thread waits)\n");
		} else {
			ariel_threads_each(cpu_refresh, NULL);
		}
		last_flips = flips;
	}
	return NULL;
}

/* ---- --coverage: every import of every module the title ships, linked as the loader links ---- */
struct cover_entry {
	char lib[64], nid[16];
	bool data;
	uint64_t mods;          /* bit i: g_mods[i] imports it */
	unsigned slots;
};
static struct cover_entry *g_cover;
static unsigned g_ncover, g_maxcover;

static void cover_unbound(const struct module *m, const char *lib, const char *nid, bool data)
{
	unsigned mi = (unsigned)(m - g_mods), i;
	for (i = 0; i < g_ncover; i++)
		if (!strcmp(g_cover[i].nid, nid) && !strcmp(g_cover[i].lib, lib) && g_cover[i].data == data)
			break;
	if (i == g_ncover) {
		if (g_ncover == g_maxcover) {
			unsigned cap = g_maxcover ? g_maxcover * 2 : 1024;
			struct cover_entry *t = realloc(g_cover, cap * sizeof *t);
			if (!t)
				return;
			g_cover = t, g_maxcover = cap;
		}
		memset(&g_cover[i], 0, sizeof g_cover[i]);
		snprintf(g_cover[i].lib, sizeof g_cover[i].lib, "%s", lib);
		snprintf(g_cover[i].nid, sizeof g_cover[i].nid, "%s", nid);
		g_cover[i].data = data;
		g_ncover++;
	}
	g_cover[i].mods |= 1ull << (mi & 63);
	g_cover[i].slots++;
}

static int cover_cmp(const void *a, const void *b)
{
	const struct cover_entry *x = a, *y = b;
	int c = strcmp(x->lib, y->lib);
	return c ? c : strcmp(x->nid, y->nid);
}

/* the module files under dir, recursively (sorted paths); a dumper's stand-ins for system
 * libraries (fakelib/) and the system's own files (sce_sys/) are not the title's modules */
static void cover_walk(const char *dir, char **out, unsigned *n, unsigned max)
{
	DIR *d = opendir(dir);
	if (!d)
		return;
	for (struct dirent *e; (e = readdir(d));) {
		if (e->d_name[0] == '.' || !strcmp(e->d_name, "fakelib") || !strcmp(e->d_name, "sce_sys"))
			continue;
		char p[4096];
		snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
		if (e->d_type == DT_DIR)
			cover_walk(p, out, n, max);
		else if (is_module_file(e->d_name) && *n < max)
			out[(*n)++] = strdup(p);
		else if (is_module_file(e->d_name))
			printf("[cover] %s: more than %u module files, not loaded\n", p, max);
	}
	closedir(d);
}

/* The title's libc.prx: a stub library (sdk/PROPOSAL-libc-internal.md, option A, approved
 * 2026-11-09) when more than half of its function exports share one address. Then its function
 * exports are offered to no import and no second instance stands in for libSceLibcInternal:
 * Ariel's libraries answer libSceLibcInternal and libc, else a trap. Returns true for a stub. */
static bool stub_libc(struct module *m)
{
	unsigned nfunc, shared;
	uint64_t at;
	shared = module_shared_funcs(m, &nfunc, &at);
	bool stub = module_is_stub(shared, nfunc);
	printf("[check] libc.prx: %u of %u function exports at one address (%s+%#" PRIx64 "): %s\n", shared,
	       nfunc, m->name, at, stub ? "a stub library; Ariel answers libSceLibcInternal and libc" : "a real libc");
	m->stub_funcs = stub;
	return stub;
}

/* --coverage (CPU only, nothing of the title runs): the executable and every .prx / .sprx under
 * TITLE_DIR, including the ones the title loads later (sceKernelLoadStartModule), are loaded and
 * linked together as the loader links them: a module of the title first, then Ariel's libraries,
 * else a trap. Each import nothing provides is printed once as
 *   [unbound] func|data <library> <NID> slots=<n> by=<module>,<module>...
 * then a count per library. Control (--control hide-ariel): the first import Ariel provides is
 * treated as provided by nothing; the list must show it. Exit 0, 3 when the control is not seen,
 * 1 on a setup error. */
static int coverage(const char *dir, const char *exec_name, bool hide)
{
	char path[8192], *files[MAX_MODULES];
	unsigned nf = 0, n = 0;
	snprintf(path, sizeof path, "%s/%s", dir, exec_name);
	if (module_load(&g_mods[n], path, 1))
		return 1;
	n++;
	cover_walk(dir, files, &nf, MAX_MODULES - 2);
	qsort(files, nf, sizeof *files, by_name);
	/* the title's libc.prx first (as a run loads it); its path ends in sce_module/libc.prx */
	int libc = -1;
	for (unsigned i = 0; i < nf; i++) {
		size_t l = strlen(files[i]);
		if (l >= 20 && !strcmp(files[i] + l - 20, "/sce_module/libc.prx"))
			libc = (int)i;
	}
	if (libc > 0) {
		char *t = files[libc];
		memmove(&files[1], &files[0], (size_t)libc * sizeof *files);
		files[0] = t;
		libc = 0;
	}
	for (unsigned i = 0; i < nf; i++) {
		if (module_load(&g_mods[n], files[i], n + 1))
			return 1;
		n++;
	}
	bool wants_internal = false, stub = libc == 0 && stub_libc(&g_mods[1]);
	for (unsigned i = 0; i < n; i++)
		for (unsigned k = 0; k < g_mods[i].nimp; k++)
			wants_internal |= g_mods[i].imp[k].name && !strcmp(g_mods[i].imp[k].name, "libSceLibcInternal");
	if (wants_internal && libc == 0 && !stub && n < MAX_MODULES) {
		if (module_load_internal(&g_mods[n], files[0], n + 1))
			return 1;
		n++;
	}
	printf("[cover] %s: the executable and %u module file(s):", dir, nf);
	for (unsigned i = 1; i < n; i++)
		printf(" %s", g_mods[i].name);
	printf("\n");
	unsigned max_imports = 0;
	for (unsigned i = 0; i < n; i++)
		max_imports += g_mods[i].nsym;
	if (trap_init(max_imports, max_imports))
		return 1;
	module_unbound_hook = cover_unbound;
	module_hide_first_ariel = hide;
	unsigned imports = 0, from_mods = 0, from_ariel = 0;
	for (unsigned i = 0; i < n; i++) {
		if (module_link(&g_mods[i], g_mods, n) < 0)
			return 1;
		imports += g_mods[i].c.imports;
		from_mods += g_mods[i].c.from_modules;
		from_ariel += g_mods[i].c.from_ariel;
	}
	qsort(g_cover, g_ncover, sizeof *g_cover, cover_cmp);
	unsigned nfunc = 0, ndata = 0;
	for (unsigned i = 0; i < g_ncover; i++) {
		const struct cover_entry *e = &g_cover[i];
		if (e->data) ndata++; else nfunc++;
		printf("[unbound] %s %s %s slots=%u by=", e->data ? "data" : "func", e->lib, e->nid, e->slots);
		for (unsigned k = 0, first = 1; k < n && k < 64; k++)
			if (e->mods >> k & 1) {
				printf("%s%s", first ? "" : ",", g_mods[k].name);
				first = 0;
			}
		printf("\n");
	}
	printf("[cover] %u import slots: %u bound to the title's modules, %u to Ariel; %u functions and %u data "
	       "objects nothing provides, by library:\n", imports, from_mods, from_ariel, nfunc, ndata);
	for (unsigned i = 0; i < g_ncover;) {
		unsigned j = i, f = 0, d = 0;
		for (; j < g_ncover && !strcmp(g_cover[j].lib, g_cover[i].lib); j++)
			if (g_cover[j].data) d++; else f++;
		printf("  %4u + %3u  %s\n", f, d, g_cover[i].lib);
		i = j;
	}
	if (hide) {
		bool seen = false;
		for (unsigned i = 0; i < g_ncover && module_hidden_nid[0]; i++)
			seen |= !strcmp(g_cover[i].nid, module_hidden_nid) && !strcmp(g_cover[i].lib, module_hidden_lib);
		printf("[control] hide-ariel: %s %s (provided by Ariel) hidden: %s\n", module_hidden_lib,
		       module_hidden_nid[0] ? module_hidden_nid : "(none)", seen ? "listed" : "NOT SEEN");
		return seen ? 0 : 3;
	}
	return 0;
}

static int run_main(int argc, char **argv);

/* The end record (ariel/title_end.h) for the exits main returns; the traps, ariel_stop and the
 * fault handler write their own (trap.c). 0 is a normal end or a control seen: no record. */
int main(int argc, char **argv)
{
	trap_end_init();
	const int r = run_main(argc, argv);
	ariel_pad_control_cleanup();    /* a run that ends before the summary (exit 1, 3, 4, 5) */
	static const struct { int exit; unsigned code; const char *subject; } ends[] = {
		{ 1, ARIEL_END_LOAD_REFUSED, "ariel-run exit 1: setup or format refused" },
		{ 3, ARIEL_END_LOAD_CHECK, "ariel-run exit 3: a load check failed" },
		{ 4, ARIEL_END_LOAD_RELOC, "ariel-run exit 4: an unsupported relocation" },
		{ 5, ARIEL_END_ENTRY_RETURNED, "ariel-run exit 5: the title's entry returned" },
	};
	for (unsigned i = 0; i < sizeof ends / sizeof ends[0]; i++)
		if (r == ends[i].exit) {
			fflush(stdout);
			trap_note_say();
			trap_end(ends[i].code, ends[i].subject, "the log's last [error] / [check] / [return] lines tell why");
		}
	return r;
}

static int run_main(int argc, char **argv)
{
	const char *exec_name = "eboot.bin", *ctl = "", *names = NULL, *log = NULL, *perf_csv = NULL;
	bool load_only = false, until_trap = false, cover = false, pad_control = false;
	const char *send_sock = NULL, *pad_script = NULL, *option_dir = NULL;
	bool options = false;
	unsigned run_seconds = 0;
	int flip_rate_cap = 0;
	bool flip_rate_cap_bad = false;
	g_start_ms = mono_ms();
	static const struct option opts[] = {
		{ "load-only", no_argument, 0, 'l' }, { "until-trap", no_argument, 0, 'u' },
		{ "control", required_argument, 0, 'c' }, { "exec", required_argument, 0, 'e' },
		{ "names", required_argument, 0, 'n' }, { "run-for", required_argument, 0, 'r' }, { "display", no_argument, 0, 'D' },
		{ "log", required_argument, 0, 'L' }, { "fps", no_argument, 0, 'F' },
		{ "perf-csv", required_argument, 0, 'P' }, { "allow-tess", no_argument, 0, 'T' },
		{ "dump-shaders", required_argument, 0, 'H' },
		{ "profile", no_argument, 0, 'p' }, { "coverage", no_argument, 0, 'C' },
		{ "pad-control", no_argument, 0, 'K' }, { "send", required_argument, 0, 'S' },
		{ "pad-script", required_argument, 0, 'X' }, { "flip-rate-cap", required_argument, 0, 'R' },
		{ "title-option", required_argument, 0, 'O' }, { "title-option-dir", required_argument, 0, 'Q' },
		{ "check-fonts", no_argument, 0, 'N' },
		{ 0, 0, 0, 0 } };
	for (int o; (o = getopt_long(argc, argv, "", opts, NULL)) != -1;) {
		switch (o) {
		case 'l': load_only = true; break;
		case 'u': until_trap = true; break;
		case 'c': ctl = optarg; break;
		case 'e': exec_name = optarg; break;
		case 'n': names = optarg; break;
		case 'r': run_seconds = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'D': g_ariel.display = true; break;
		case 'L': log = optarg; break;
		case 'F': g_ariel.fps = true; break;
		case 'P': perf_csv = optarg; break;
		case 'T': break;  /* --allow-tess: no effect since 2026-12-11 */
		case 'H': g_ariel.dump_shaders = optarg; break;
		case 'p': g_profile = true; break;
		case 'C': cover = true; break;
		case 'K': pad_control = true; break;
		case 'S': send_sock = optarg; break;
		case 'X': pad_script = optarg; break;
		case 'O':
			options = true;
			if (option_load_arg(optarg)) {
				fprintf(stderr, "[error] --title-option: out of memory\n");
				return 1;
			}
			break;
		case 'Q': option_dir = optarg; break;
		case 'N':
			setvbuf(stdout, NULL, _IOLBF, 0);
			return ariel_font_files_check() ? 1 : 0;
		case 'R':       /* 0, 1 or 2, nothing else */
			flip_rate_cap = optarg[0] >= '0' && optarg[0] <= '2' && !optarg[1] ? optarg[0] - '0' : 0;
			flip_rate_cap_bad = !(optarg[0] >= '0' && optarg[0] <= '2' && !optarg[1]);
			break;
		default: return 1;
		}
	}
	if (send_sock) {
		if (optind != argc - 1 || load_only || until_trap || cover || pad_control || pad_script) {
			fprintf(stderr, "usage: %s --send SOCKET 'COMMAND'\n", argv[0]);
			return 1;
		}
		return send_main(send_sock, argv[optind]);
	}
	if (pad_control && (!until_trap || !run_seconds)) {
		/* sdk/PROPOSAL-scripted-input.md 4: a forgotten run still ends */
		fprintf(stderr, "[error] --pad-control requires --until-trap and --run-for SECONDS\n");
		return 1;
	}
	if (pad_script && pad_control) {
		fprintf(stderr, "usage: %s --pad-control and --pad-script FILE are exclusive\n", argv[0]);
		return 1;
	}
	if (pad_script && (!until_trap || !run_seconds)) {
		fprintf(stderr, "[error] --pad-script requires --until-trap and --run-for SECONDS\n");
		return 1;
	}
	if (pad_script) {       /* the whole file parsed before anything loads */
		char err[512];
		if (ariel_pad_script_load(pad_script, err, sizeof err)) {
			fprintf(stderr, "%s\n", err);
			return 1;
		}
	}
	if (cover) {
		const bool hide = !strcmp(ctl, "hide-ariel");
		if (optind != argc - 1 || load_only || until_trap || (*ctl && !hide) || log || run_seconds || g_ariel.display ||
		    g_ariel.dump_shaders || perf_csv || g_profile || options || option_dir) {
			fprintf(stderr, "usage: %s --coverage [--control hide-ariel] [--exec NAME] TITLE_DIR\n", argv[0]);
			return 1;
		}
		setvbuf(stdout, NULL, _IOLBF, 0);
		return coverage(argv[optind], exec_name, hide);
	}
	if (log) {
		/* the full log to the file; this process's stdout was the terminal: kept for the status */
		int lf = open(log, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
		g_status_fd = lf < 0 ? -1 : dup(1);
		if (lf < 0 || g_status_fd < 0 || dup2(lf, 1) < 0) {
			fprintf(stderr, "[error] --log %s: cannot open\n", log);
			return 1;
		}
		close(lf);
		char line[600];
		snprintf(line, sizeof line, "[status] the full log is %s; a status line every 10 s\n", log);
		(void)!write(g_status_fd, line, strlen(line));
	}
	const bool wrong_base = !strcmp(ctl, "wrong-base"), bad_entry = !strcmp(ctl, "data-entry");
	if (optind != argc - 1 || load_only == until_trap || (*ctl && !(wrong_base && load_only) && !(bad_entry && until_trap)) ||
	    ((run_seconds || g_ariel.display || perf_csv || g_ariel.dump_shaders || g_profile || flip_rate_cap) &&
	     !until_trap) || flip_rate_cap_bad) {
		fprintf(stderr, "usage: %s --load-only [--control wrong-base] | --until-trap [--run-for SECONDS] [--display [--fps]]\n"
			"       [--flip-rate-cap 0|1|2] [--title-option ID=VALUE ...] [--title-option-dir DIR] [--log FILE] [--perf-csv FILE] [--dump-shaders DIR] [--profile] [--pad-control | --pad-script FILE (with --run-for)]"
			"       [--control data-entry] [--exec NAME] [--names TSV] TITLE_DIR\n", argv[0]);
		return 1;
	}
	{
		/* the log's first line: the commits this run comes from (libs/build_stamp.h) */
		char stamp[ARIEL_STAMP_LINE];
		ariel_stamp_line_now(stamp, sizeof stamp);
		printf("[ariel] %s\n", stamp);
		fflush(stdout);
	}
	/* the user's frame-rate cap, before the title starts (sdk/PROPOSAL-frame-rate-cap.md 3A) */
	ariel_videoout_flip_rate_cap_option(flip_rate_cap);
	if (flip_rate_cap)
		printf("[videoout] frame-rate cap: rate %d (a flip at most every %d vblanks), the user's\n", flip_rate_cap,
		       flip_rate_cap + 1);
	/* --profile: this thread runs the title's entry, so it is the title's main thread; its Ariel
	 * calls are also counted apart from here on (process.h) */
	if (getenv("ARIEL_MAIN_TRACE_MS")) {
		int ms = atoi(getenv("ARIEL_MAIN_TRACE_MS"));
		g_main_trace_ms = ms >= 5 && ms <= 50 ? (unsigned)ms : 0;
	}
	if (g_profile)
		__atomic_store_n(&g_ariel_call_main_tp, __builtin_thread_pointer(), __ATOMIC_RELAXED);
	/* the per-call count and time (process.h): on with --profile or ARIEL_CALL_TIME=1, before any
	 * Ariel call of the title's; off, a hot call writes nothing shared */
	const char *call_time = getenv("ARIEL_CALL_TIME");
	if (g_profile || (call_time && !strcmp(call_time, "1")))
		__atomic_store_n(&g_ariel_call_timing, 1, __ATOMIC_RELAXED);
	if (g_ariel.dump_shaders && mkdir(g_ariel.dump_shaders, 0755) != 0 && errno != EEXIST) {
		fprintf(stderr, "[error] --dump-shaders %s: cannot make the folder: %s\n", g_ariel.dump_shaders, strerror(errno));
		return 1;
	}
	if (until_trap)
		ariel_ime_dialog_page_setup();
	if (until_trap && perf_init(perf_csv, g_ariel.fps && g_ariel.display))
		return 1;
	if (perf_csv) {
		pthread_t t;
		if (pthread_create(&t, NULL, perf_csv_thread, NULL) || pthread_detach(t)) {
			fprintf(stderr, "[error] --perf-csv: the drain thread cannot be started\n");
			return 1;
		}
	}
	if (run_seconds) {
		pthread_t t;
		if (pthread_create(&t, NULL, run_for, (void *)(uintptr_t)run_seconds) || pthread_detach(t)) {
			fprintf(stderr, "[error] --run-for: the timer thread cannot be started\n");
			return 1;
		}
	}
	if (until_trap) {
		pthread_t t;
		if (pthread_create(&t, NULL, watch, NULL) || pthread_detach(t)) {
			fprintf(stderr, "[error] the watch thread cannot be started\n");
			return 1;
		}
		if (trap_term_init()) {
			fprintf(stderr, "[error] the close handler (SIGTERM, SIGINT, SIGHUP) cannot be installed\n");
			return 1;
		}
	}
	const char *dir = argv[optind];
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (pad_control) {
		char sock[128], line[320];
		if (ariel_pad_control_start(&g_control_ops, ARIEL_PAD_CONTROL_IDLE_MS, sock, sizeof sock))
			return 1;
		snprintf(line, sizeof line, "[status] --pad-control: ariel-run --send %s '<command>'\n", sock);
		ariel_status(line);
	}
	if (pad_script) {
		char err[512], line[600];
		if (ariel_pad_script_start(&g_control_ops, err, sizeof err)) {
			snprintf(line, sizeof line, "%s\n", err);
			ariel_status(line);
			return 1;
		}
		snprintf(line, sizeof line, "[status] --pad-script %s: running; frames kept in /tmp/ariel-script-%d/\n",
			 pad_script, (int)getpid());
		ariel_status(line);
	}
	if (names) {
		int nn = trap_load_names(names);
		if (nn < 0)
			fprintf(stderr, "[warn] %s: cannot read; the traps print NIDs only\n", names);
	}

	struct module *mods = g_mods;
	unsigned n = 0;
	char path[8192];
	snprintf(path, sizeof path, "%s/%s", dir, exec_name);
	if (module_load(&mods[n], path, 1))
		return 1;
	if (!mods[0].exec) {
		fprintf(stderr, "[error] %s is not an executable (ET_DYNEXEC)\n", path);
		return 1;
	}
	n++;

	/* the title's own modules: libc.prx first, then the others in name order */
	char sub[4096], *mnames[MAX_MODULES];
	unsigned nn = 0;
	snprintf(sub, sizeof sub, "%s/sce_module", dir);
	DIR *d = opendir(sub);
	if (d) {
		for (struct dirent *e; (e = readdir(d)) && nn < MAX_MODULES - 1;)
			if (is_module_file(e->d_name))
				mnames[nn++] = strdup(e->d_name);
		closedir(d);
	}
	qsort(mnames, nn, sizeof *mnames, by_name);
	for (unsigned i = 1; i < nn; i++)
		if (!strcmp(mnames[i], "libc.prx")) {
			char *t = mnames[i];
			memmove(&mnames[1], &mnames[0], i * sizeof *mnames);
			mnames[0] = t;
		}
	for (unsigned i = 0; i < nn; i++) {
		snprintf(path, sizeof path, "%s/%s", sub, mnames[i]);
		if (module_load(&mods[n], path, n + 1))
			return 1;
		n++;
	}
	printf("[title] %s: the executable and %u module(s) from sce_module/\n", dir, n - 1);

	/* libSceLibcInternal is a system library on the PS5, not in the dump: when a module imports it,
	 * a second instance of the title's own libc.prx stands in for it (docs/DECISIONS.md 2026-11-07;
	 * title A's modules import 38 of its symbols, 37 exported by libc.prx under the same NIDs) */
	unsigned internal = 0;
	bool wants_internal = false, has_libc = nn && !strcmp(mnames[0], "libc.prx");
	bool stub = has_libc && stub_libc(&mods[1]);
	for (unsigned i = 0; i < n; i++)
		for (unsigned k = 0; k < mods[i].nimp; k++)
			wants_internal |= mods[i].imp[k].name && !strcmp(mods[i].imp[k].name, "libSceLibcInternal");
	if (stub)
		ariel_app_heap = ariel_heap_malloc;     /* Ariel's heap is the title's (libs/libc_core.c) */
	if (wants_internal && stub) {
		printf("[title] libSceLibcInternal: Ariel's (the title's libc.prx is a stub; no second instance)\n");
		ariel_libc_stdio_init();       /* __stdinp / __stdoutp / __stderrp, __srget (libs/libc_stdio.c) */
	} else if (wants_internal && has_libc && n < MAX_MODULES) {
		snprintf(path, sizeof path, "%s/libc.prx", sub);
		if (module_load_internal(&mods[n], path, n + 1))
			return 1;
		internal = n++;
		printf("[title] libSceLibcInternal: a second instance of libc.prx (module id %u)\n", internal + 1);
		/* its __stdinp / __stdoutp / __stderrp: Ariel's pointers, aimed at this instance's FILE
		 * objects (libs/libc_internal.c) */
		static const char *const file_names[3] = { "_Stdin", "_Stdout", "_Stderr" };
		void *files[3];
		for (int k = 0; k < 3; k++) {
			char id[ARIEL_NID_BYTES];
			ariel_nid(file_names[k], id);
			uint64_t a = module_find_export(&mods[internal], NULL, id);
			files[k] = (void *)(uintptr_t)a;
			printf("[check] libSceLibcInternal: %s %s at %s+%#" PRIx64 "\n", file_names[k],
			       a ? "exported" : "NOT exported (its stream pointer stays null)", mods[internal].name,
			       a ? a - (uint64_t)(uintptr_t)mods[internal].base : 0);
		}
		ariel_libc_internal_streams(files[0], files[1], files[2]);
		/* its fgetc, for __srget (libs/libc_internal.c) */
		char fgetc_id[ARIEL_NID_BYTES];
		ariel_nid("fgetc", fgetc_id);
		uint64_t fa = module_find_export(&mods[internal], NULL, fgetc_id);
		ariel_libc_internal_fgetc((void *)(uintptr_t)fa);
		printf("[check] libSceLibcInternal: fgetc %s\n", fa ? "exported (__srget calls it)" :
		       "NOT exported (__srget stops the run)");
	} else if (wants_internal) {
		printf("[title] libSceLibcInternal is imported but there is no libc.prx to stand in for it\n");
	}

	/* the user's options: every module of the start is copied, none is relocated yet (at any later
	 * place option_load.c applies none) */
	option_load_apply(option_dir, dir, exec_name, mods, n);

	unsigned max_imports = 0;
	for (unsigned i = 0; i < n; i++) {
		max_imports += mods[i].nsym;
		trap_add_module(mods[i].name, (uint64_t)(uintptr_t)mods[i].base, mods[i].span);
	}
	/* room for the traps of modules loaded while the title runs (sceKernelLoadStartModule) */
	if (trap_init(max_imports + RUNTIME_TRAPS, max_imports + RUNTIME_TRAPS))
		return 1;
	if (wrong_base)
		mods[0].load_shift = mods[0].span;

	int unsupported = 0;
	for (unsigned i = 0; i < n; i++) {
		int r = module_link(&mods[i], mods, n);
		if (r < 0)
			return 1;
		unsupported |= r;
	}
	unsigned fails = 0;
	for (unsigned i = 0; i < n; i++) {
		module_print(&mods[i]);
		fails += module_check(&mods[i], mods, n);
	}
	trap_summary();
	if (trap_finalize())
		return 1;
	for (unsigned i = 0; i < n; i++)
		if (module_protect(&mods[i]))
			return 1;

	if (wrong_base) {
		printf("[control] wrong-base: %s\n", fails ? "the checks see the misplaced relocation" : "NOT SEEN");
		return fails ? 0 : 3;
	}
	if (unsupported) {
		printf("[fail] unsupported relocation types\n");
		return 4;
	}
	if (fails) {
		printf("[fail] %u check(s) failed\n", fails);
		return 3;
	}
	if (load_only) {
		printf("[ok] loaded, relocated and bound: %u module(s); nothing of the title ran\n", n);
		return 0;
	}

	/* step 4: run until the first import nothing provides */
	g_ariel.exe_base = mods[0].base;
	ariel_kernel_data_init();
	static struct ariel_device dev;
	/* --display: the card node (the framebuffers are GEM handles of the device that owns the BOs);
	 * the render node otherwise */
	if (ariel_device_open(&dev, NULL, !g_ariel.display) || ariel_memory_init(&dev))
		return 1;
	g_ariel.dev = &dev;
	/* the title's images become GPU-visible at their own addresses (the PS5's one address space:
	 * a title's shaders may live in its executable), then their protections again */
	for (unsigned i = 0; i < n; i++)
		if (ariel_gpu_image((uint64_t)(uintptr_t)mods[i].base, mods[i].span) || module_protect(&mods[i])) {
			printf("[error] %s: the image cannot be made GPU-visible\n", mods[i].name);
			return 1;
		}
	printf("[title] %u module image(s) GPU-visible at their own addresses (GTT, always valid)\n", n);
	/* the direct-memory pool before any title code runs (sdk/PROPOSAL-direct-memory-pool.md S4): the
	 * size the title is told is fixed and backed now, the images' GTT counted (the console's budget
	 * exists from the process's start) */
	if (ariel_direct_pool_init()) {
		printf("[error] the direct-memory pool cannot be made\n");
		return 1;
	}
	g_ariel.procparam = mods[0].base + mods[0].procparam;
	g_ariel.app0_dir = dir;
	for (unsigned i = 0; i < n; i++)
		publish_module(i);
	g_nmods_loaded = n;
	if (setup_tls(&mods[0]) || ariel_threads_init_main())
		return 1;
	if (bad_entry) {
		printf("[control] data-entry: jumping to the process parameters; the run must end in a fault\n");
		trap_set_exits(3, 0);
	} else {
		trap_set_exits(0, FAULT_EXIT);
		printf("[stop] the run ends at the first import nothing provides (expected), printed as [trap]\n");
	}
	/* DT_INIT order: the title's libc.prx (its registrations with libkernel are the process's), the
	 * libSceLibcInternal instance before any module that imports it, then the others. The PS5's
	 * order between a system library and the title's modules is not measured. */
	unsigned order[MAX_MODULES], no = 0;
	if (n > 1)
		order[no++] = 1;
	if (internal)
		order[no++] = internal;
	for (unsigned i = 2; i < n; i++)
		if (i != internal)
			order[no++] = i;
	for (unsigned oi = 0; oi < no && !bad_entry; oi++) {
		unsigned i = order[oi];
		if (!mods[i].init)
			continue;
		printf("[init] %s: DT_INIT at %s+%#" PRIx64 "\n", mods[i].name, mods[i].name, mods[i].init);
		int r = ((init_fn)(mods[i].base + mods[i].init))(0, NULL, NULL);
		printf("[init] %s returned %d\n", mods[i].name, r);
	}
	static const char *argv0 = "eboot.bin";
	static struct {
		uint64_t argc;
		const char *argv[3];
	} params;
	params.argc = 1;
	params.argv[0] = argv0;
	uint64_t entry = bad_entry ? mods[0].procparam : mods[0].im.eh->e_entry;
	printf("[entry] %s+%#" PRIx64 "\n", mods[0].name, entry);
	((entry_fn)(mods[0].base + entry))(&params, title_exit);
	printf("[return] the title's entry returned\n");
	return bad_entry ? 0 : 5;
}
