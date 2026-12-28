/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - ariel-run --pad-control: an agent drives the title's pad over a local channel
 * (sdk/PROPOSAL-scripted-input.md, approved 2026-12-02, step 1). A development aid, off by default:
 * no PS5 source describes scripted input (docs/PS5-ALIGNMENT.md). The title reads the same 120-byte
 * records (libs/pad.c); only their source differs, below the title's API.
 *
 * Two parts:
 *   libs/pad.c          the injected state and the hook at the two read sites, before
 *                       ariel_pad_widen (the ariel_pad_inject_* calls);
 *   libs/pad_control.c  the channel: a 0700 directory /tmp/ariel-ctl-<pid>/ with an AF_UNIX
 *                       SOCK_STREAM socket `sock`, one listener thread, the line parser, the
 *                       "held until the title read it" rule, the idle timeout, and the client.
 * The commands and their replies: research/libScePad-spec.md, "--pad-control".
 *
 * --pad-script FILE (the proposal's section 2, "A script"): the same commands read from a file,
 * validated whole before the title loads, run in order by the same thread with no socket, each reply
 * logged; plus `wait`, script only. Research/libScePad-spec.md, "--pad-script".
 */
#ifndef ARIEL_LIBS_PAD_CONTROL_H
#define ARIEL_LIBS_PAD_CONTROL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- libs/pad.c: the injected state ---- */

/* the channel opened: from now on the title's standard pad reads give the injected state (at rest,
 * connected); the real controller's input is read and dropped (its PS button still ends the run) */
void ariel_pad_inject_begin(void);
/* injection off: the real controller's input reaches the title again from the next read; the channel
 * stays open, and the next input command (press, hold, release, stick) begins injection again from
 * rest (pad_control.c execute) */
void ariel_pad_inject_end(void);
bool ariel_pad_inject_active(void);
/* a new state: buttons (ARIEL_PAD_BUTTON_*) and the sticks left x, y, right x, y (0..255). A change
 * is queued as one record (CLOCK_MONOTONIC stamp), as the SDK queue does; returns its sequence
 * number (the current one when nothing changed). watch: in the same step, watch for the first
 * record the title reads (a read note() counts) whose sequence is >= that number */
uint64_t ariel_pad_inject_set(uint32_t buttons, const uint8_t sticks[4], bool watch);
void ariel_pad_inject_get(uint32_t *buttons, uint8_t sticks[4]);
/* true once the watched read happened: the title's record number (note()'s count) and its CLOCK_MONOTONIC
 * time in seconds */
bool ariel_pad_inject_seen(unsigned *record, double *t);
/* the records the title read so far (note()'s count) */
unsigned ariel_pad_reads(void);

/* ---- libs/pad_control.c: the channel ---- */

#define ARIEL_PAD_CONTROL_IDLE_MS      30000u  /* no command for 30 s: the pad back at rest (proposal 4) */
#define ARIEL_PAD_CONTROL_NOT_READ_MS  2000u   /* a press not read in 2 s: `not-read` (proposal 2) */
#define ARIEL_PAD_CONTROL_PRESS_MS     100u    /* press's default ms (proposal 2) */
#define ARIEL_PAD_CONTROL_MAX_MS       10000u  /* the longest press / stick ms taken (Ariel's bound) */
#define ARIEL_PAD_CONTROL_FRAME_MS     5000u   /* `frame`: the reply's bound (Ariel's choice, proposal 3) */
#define ARIEL_PAD_SCRIPT_WAIT_MAX_S    600u    /* --pad-script `wait`: the longest bound_s (Ariel's choice) */
#define ARIEL_PAD_SCRIPT_MAX_BYTES     1048576u /* --pad-script: the largest file taken (Ariel's choice) */

/* --pad-script `wait`: the run's counters, read every 10 ms during a wait */
struct ariel_pad_control_counters {
	long long flips;                /* flips shown on port 1 */
	long long opens;                /* files the title opened */
	int lit;                        /* the last sample's lit count, -1 no sample yet */
	uint64_t sig;                   /* the last sample's signature (lit >= 0) */
};

struct ariel_pad_control_ops {
	/* the run's part of `status`: "t=<s> flips=<n> buffers=<n> opens=<n> lit=<n|->" and,
	 * written apart, the last file opened */
	void (*status)(char *out, size_t n, char *last, size_t last_n);
	/* `end`: the summary and exit 0 (as --run-for); called after the reply was sent */
	void (*end)(void);
	/* `frame` (proposal 3, step 2): ask for a copy of the shown buffer, written into dir (the
	 * channel's 0700 directory) as frame-<n>.bin and frame-<n>.txt. 0 asked (*n its number), -1
	 * refused (why in out: a request still pending names it) */
	int (*frame_ask)(const char *dir, unsigned *n, char *out, size_t out_n);
	/* request n: 0 pending, 1 written (out: the reply's fields), -1 failed (out: why) */
	int (*frame_poll)(unsigned n, char *out, size_t out_n);
	/* how long `frame` waits for its file before an error reply (0: ARIEL_PAD_CONTROL_FRAME_MS); the
	 * request itself stays pending until a flip is sampled */
	unsigned frame_ms;
	/* --pad-script `wait`: the counters now (NULL: `wait` refused) */
	void (*counters)(struct ariel_pad_control_counters *k);
	/* the host reads the system buttons (the launcher, shell/launcher/pad_ctl.h): the name `home` taken,
	 * as ARIEL_PAD_CONTROL_HOME. false (ariel-run): `home` is an unknown button, as before; the PS
	 * button is never part of a title's state (sdk/include/ariel/pad.h:63) */
	bool system_buttons;
	/* who reads the pad, as the log lines name it ("not read by <reader>"): NULL "the title" (ariel-run,
	 * its lines unchanged); the launcher "the launcher" */
	const char *reader;
	/* why the channel opened, appended to its one "listening on" line ("; opened by <opened>"): NULL
	 * nothing appended (ariel-run, its line unchanged); the launcher names its opt-in */
	const char *opened;
};

/* `home` in the injected state (ariel_pad_inject_*): a pseudo-bit, not a button of the record. Not any
 * ARIEL_PAD_BUTTON_* (sdk/include/ariel/pad.h:46-61, 0x2..0x8000 and 0x100000) and not the intercepted
 * bit 0x80000000 (system/libs/pad.c PAD_BUTTON_INTERCEPTED); only taken when ops->system_buttons, and the
 * launcher's wrapper gives it as ARIEL_PAD_SYSTEM_HOME through its system-buttons read, never in a
 * record (Ariel's choice of value) */
#define ARIEL_PAD_CONTROL_HOME 0x40000000u

/* makes the directory and the socket, starts the listener; path gets the socket's path.
 * idle_ms: ARIEL_PAD_CONTROL_IDLE_MS in a run (the tests pass a shorter one). 0 ok, -1 refused
 * (the reason printed) */
int ariel_pad_control_start(const struct ariel_pad_control_ops *ops, unsigned idle_ms, char *path, size_t n);
/* removes the socket, the frame files (frame-*) and the directory (every exit path that prints the
 * summary); a --pad-script run's directory and frames are kept */
/* test_pad only: called inside the cleanup between a pass's unlinks and its rmdir */
extern void (*ariel_pad_control_cleanup_window)(const char *dir);
void ariel_pad_control_cleanup(void);
/* stops the listener thread (waits up to 2 s): test_pad only, to start again in one process; a run
 * never calls it (the listener lives until the process exits) */
void ariel_pad_control_stop(void);

/* --pad-script: the file read and every command line parsed, nothing carried out (before the title
 * loads). 0 ok, -1 refused: err the whole line, "[error] --pad-script FILE:<line>: <why>" */
int ariel_pad_script_load(const char *file, char *err, size_t n);
/* the loaded script started: the 0700 directory /tmp/ariel-script-<pid>/ (kept by the cleanup, with
 * the frames in it), the pad injected at rest, the lines run in order by the listener thread, each
 * after the last one's reply; no socket, no idle timeout. 0 ok, -1 refused (err) */
int ariel_pad_script_start(const struct ariel_pad_control_ops *ops, char *err, size_t n);

/* the client (ariel-run --send): one command, one reply line (without its newline).
 * 0 a reply was read, -1 no socket / no connection / no reply (errno-style reason in reply) */
int ariel_pad_control_request(const char *sock, const char *cmd, char *reply, size_t n);
/* the same on a socket already connected (the fd is not closed); a send refused because the server
 * answered `busy` and closed first still gives `busy` */
int ariel_pad_control_exchange(int fd, const char *cmd, char *reply, size_t n);

#endif
