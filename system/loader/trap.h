/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the title loader: what an import binds to when nothing provides it
 * (sdk/PROPOSAL-title-loader.md option 5A: a trap that names the function and stops the title).
 *
 * A function import gets its own stub: mov edi, <index>; movabs rax, <handler>; jmp rax. The
 * handler prints the library and NID (and the name when Ariel knows it) and ends the process with
 * exit 7. A data import gets an address in a PROT_NONE guard region (64 bytes per import): the
 * first access faults, and the SIGSEGV handler names the import from the fault address.
 */
#ifndef ARIEL_LOADER_TRAP_H
#define ARIEL_LOADER_TRAP_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TRAP_EXIT 7
#define FAULT_EXIT 8

int      trap_init(unsigned max_func, unsigned max_data);
/* NID<TAB>library<TAB>name lines (system/libs/nid_names.tsv): names in the trap messages.
 * Returns the number read, -1 if the file cannot be opened. */
int      trap_load_names(const char *tsv);
/* A loaded module, so a trap or a fault names the title's code as module+offset. */
void     trap_add_module(const char *name, uint64_t base, uint64_t span);
/* The exit codes of a trap and of a fault (SIGSEGV / SIGILL / SIGBUS / SIGFPE / SIGTRAP outside
 * the guards). A trap, a stop and a fault name the thread (ariel_thread_name, process.h). */
void     trap_set_exits(int trap_exit, int fault_exit);
/* The end record for the launcher (ariel/title_end.h): trap_end_init reads ARIEL_END_FD (and
 * hides it from the title); trap_end writes the first record only, nothing without the variable.
 * The traps, ariel_stop and the fault handler call it; ariel-run's main for exits 1, 3, 4, 5. */
void     trap_end_init(void);
void     trap_end(unsigned code, const char *subject, const char *detail);
/* The system closes the title (M1, sdk/PROPOSAL-home-menu-over-title.md): SIGTERM (the launcher's
 * Home and Close title), SIGINT and SIGHUP (a terminal) open the GPU's gates at once
 * (ariel_agc_submit_exiting: a process that dies with the CP at a gate leaves the ring to the
 * kernel's timeout and reset) and record the signal; trap_term_signal() gives the first one, 0
 * before any, which ariel-run's watch thread turns into the summary and exit 0. */
int      trap_term_init(void);
/* Whole lines that every end of the run repeats (a trap, a stop, a fault and the title's own exit before they
 * settle the GPU; ariel-run's summary after it, below its first line): what a report must show even when it keeps only the log's last
 * part (the title's options, loader/option_load.c). text is kept, not copied,
 * and may be of any length. */
void     trap_note(const char *text);
void     trap_note_say(void);
/* Fix A (research/teardown-freeze.md): the GPU buffers already handed over carried out before an
 * exit, at most 3 s, one "[settle]" line; ariel_stop, the fault handler and the title's own exits
 * call it (the libraries through a weak reference: their tests do not link trap.c) */
void     ariel_stop_settle(void);
int      trap_term_signal(void);
uint64_t trap_func(const char *lib, const char *nid);
uint64_t trap_data(const char *lib, const char *nid);
int      trap_finalize(void);           /* the stubs become read-execute; installs SIGSEGV handling */
bool     trap_contains(uint64_t addr);  /* a stub or a guard address */
void     trap_summary(void);            /* [traps] lines: distinct trapped imports per library */
unsigned trap_nfunc(void);
unsigned trap_ndata(void);
/* a running thread's code position as module+offset and its callers (SIGPROF; ariel-run's stall
 * report); 0, or -1 when it did not answer */
int      trap_sample(pthread_t host, uintptr_t stack_lo, uintptr_t stack_hi, char *out, size_t n);
/* the same, followed by the 16 general registers at the sample (ariel-run --profile) */
int      trap_sample_regs(pthread_t host, uintptr_t stack_lo, uintptr_t stack_hi, char *out, size_t n);
/* one short key for the place (title code: module+offset; a host function: its symbol, no offset,
 * then " < " the nearest title address on the stack), so samples of one place count together
 * (ariel-run --profile's main-thread samples); *call: the innermost Ariel function the thread is in
 * at the sample when it is the main thread of process.h g_ariel_call_main_tp, else NULL */
int      trap_sample_site(pthread_t host, uintptr_t stack_lo, uintptr_t stack_hi, char *out, size_t n,
                          const char **call);

/* Ariel's own PS5 libraries (system/libs): the address for (library, NID), or 0. */
uint64_t ariel_lib_lookup(const char *lib, const char *nid);
bool     ariel_lib_contains(uint64_t addr);

#endif
