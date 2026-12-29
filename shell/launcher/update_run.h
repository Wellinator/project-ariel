/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's side of ariel-system-update (sdk/PROPOSAL-system-update.md, point 4, step 5): the system
 * update's state for a screen, the check at start, and "the previous system came back". No drawing. The program's line
 * protocol is the contract (shell/ariel_system_update.c, its header comment); this header follows it. Its process is run by
 * launcher/report_run.h's start, pipe and reap. Host test: shell/update_run_test, against a stand-in.
 *
 * One struct upd_run, one operation at a time, the menu loop its only caller. No call here waits:
 *   upd_init(r)
 *   upd_start(r, op, src, prog, title_open, ctl, err, errn)   check, download or install begun: UPD_F_NONE; or why not, with
 *                     r as it was (UPD_F_TITLE_OPEN: an install with a title open, also one kept behind Home; UPD_F_GOING:
 *                     one goes already; UPD_F_RESTART: installed, only a restart is left; UPD_F_START: err says why).
 *                     src: where a check or a download looks (below); an install takes the file in RAM, whatever src says
 *   upd_poll(r, dir, now, log)   once a turn while upd_going(r): its lines read, r's fields renewed; true on the turn it
 *                     ended. dir and now as upd_look's, which it calls then
 *   upd_cancel(r)     asks it to stop: it ends within about a second, in UPD_DOWNLOADED while a file is in RAM, whatever a
 *                     later check found; with none, in the last state that was no operation and no failure, but for what
 *                     the program said since: after a download's "update" line UPD_AVAILABLE with that version, after a
 *                     min-version or data-version UPD_IDLE. false: nothing goes, or the install is writing
 *                     (upd_can_cancel says it beforehand). true is "asked", not "stopped": one that crosses the
 *                     program's "state installing" or "ready" comes too late, and the operation ends as if not asked
 *   A download removes the earlier file when it begins, so r forgets it then. One that ends "busy" removed nothing: the
 *                     file may still be there, and r does not know it (a new download replaces it)
 *   upd_percent(r)    0 to 100, 100 only with every byte there
 *   upd_fail_text(r, f, out, n)   the sentence of r's failure or of a refusal, in out: the one place that chooses it, by
 *                     r's source; r->detail has the program's own words (English, for a details line and the log, not for
 *                     the headline)
 *   upd_retry(r)      after UPD_FAILED: the operation a "Try Again" starts, with r->from.src, UPD_OP_NONE when trying again
 *                     changes nothing
 *   upd_dismiss(r)    leaves UPD_FAILED for the state a cancel leads to: a file in RAM is UPD_DOWNLOADED again, and its
 *                     install needs no network. false: not in UPD_FAILED
 *   upd_holds(r)      the drive is being written, or may be: no title may be started and no restart or power off offered.
 *                     True while an install goes, and after one that failed until nothing of it writes (r->lost, below).
 *                     Only for an install of the launcher's: an ariel-update or ariel-system-update that somebody runs over
 *                     SSH holds nothing here, but as upd_found and upd_look see its lock
 *   upd_look(r, dir, now)   once a turn: while r->lost, looks once a second whether it has ended; true when it let go
 *   upd_found(r, dir)       once, at the launcher's start: an install that an earlier launcher began still writes: r is as
 *                     after UPD_F_LOST_INSTALL (no version known), true
 *   upd_stop(r)       the launcher ends: a check or a download is told to stop and not waited for (nothing of theirs is on
 *                     a disk; the next download removes what is left in RAM); an install goes on by itself
 *
 * r->from, the source (sdk/PROPOSAL-system-update-usb.md): the network, or a USB drive ("--source usb"), of what the state
 * names, as version and bytes are: of the operation that goes, the answer, the file in RAM, the failure. So a file copied
 * from a drive stays that drive's whatever a check of the network found since, and is again when a cancel or a dismissal
 * leads back to it. drive: the slot of /mnt/usb<N> (the program's line "drive <n>"), -1 none; name: line 2 of its slot file
 * (launcher/usb_state.h), copied when that line comes, so it outlives the drive; "" not known. Nothing starts because a
 * drive was plugged in. A drive that no longer has a version takes back what a drive offered, not what the network did, and
 * the other way round. Before the install of a file from a drive the screen shows UPD_USB_WARNING: there is no signature,
 * and the manifest's hash only proves that the file is whole. The contract for the screen: shell/UPDATE-USB-UI.md.
 *
 * r->at, for a screen (version and bytes are always those of what the state names):
 *   UPD_IDLE         nothing known: offer the check
 *   UPD_CHECKING     the server is asked, or the drives are looked at
 *   UPD_UP_TO_DATE   version: the published one, this system's or a lower one
 *   UPD_AVAILABLE    version, bytes: offer the download
 *   UPD_DOWNLOADING  version, bytes, done: the bar (the server is asked first: done stays 0 meanwhile); the copy from a drive too
 *   UPD_DOWNLOADED   version, bytes: the file in RAM, checked: ask for the confirmation, then the install. Lost at a restart
 *   UPD_INSTALLING   version: the file's. No figure exists (about 20 s for 30 MB were seen: os/README/boot-system.md); r->writing: no cancel now
 *   UPD_INSTALLED    version: starts at the next restart. The last state: nothing else starts after it
 *   UPD_FAILED       fail, fail_op, detail. UPD_F_LOST_INSTALL: the program died while ariel-update wrote, which goes on
 *                    without it, so the result is not known. "Try Again" is busy until that ends, then finds it out; if
 *                    the program had already removed the file, it gives no-file, and the next one is a download (after upd_found none: no source is known).
 *                    Dismissed, it leads to UPD_DOWNLOADED for the same reason, maybe of a file that is gone: the
 *                    install then ends with no-file. A restart shows it too: the new system starts if it was installed
 *
 * r->lost: the drive may still be written with no program of ours to say when that ends. Set after every install that had
 * begun to write and did not end in "installed" or "none", whatever its reason: ariel-update is a shell script, and when it
 * is killed ("io", ended by signal 9) the cp it started writes on. Who writes holds the download folder's lock until its
 * end: ariel_system_update.c open_folder takes flock(LOCK_EX), and the ariel-update it forks keeps the descriptor, as do
 * its children. flock(2): the lock belongs to the open file description, so it goes when the last descriptor is closed,
 * whatever ended the processes. upd_look asks for it (LOCK_SH | LOCK_NB, let go at once) and clears r->lost when it is free
 * or the folder is not there. upd_poll looks on the turn the install ended, so an ordinary failure is never shown as going
 * on: a process lets its files go before its parent can reap it (Linux kernel/exit.c do_exit: exit_files and
 * exit_task_work, then exit_notify). Nothing else clears it, but the program's own "state" line in a download or an
 * install: it has the lock then, so the other one ended. "busy", upd_dismiss and a check leave it.
 *   Our look cannot make a program of ours "busy": it is over before it returns, on the one thread that starts them, and
 *   none is taken while a download or an install goes (a check takes no lock). Somebody who starts one over SSH in those
 *   microseconds is told "busy" and tries again.
 *   A look that fails in another way says nothing: r->lost stays, for UPD_BLIND_NS at most. An ariel-update that never ends
 *   keeps it: the drive may still be written.
 *   At the start (upd_found) the lock may also be a download's, which writes only RAM. A download removes the manifest right
 *   after it takes the lock and writes it again just before its end; an install needs it there until ariel-update ended.
 *   So: locked, with the manifest, is an install. One seen in a download's last moment holds until the next look.
 *
 * While a title is on the screen the menu loop does not turn, so nothing is polled: a download goes on (the program leaves
 * progress lines out when nobody reads them) and its end is seen back on Home.
 *
 * The check at start (upd_auto_turn, each turn): once per start of the board (UPD_MARK, in RAM: a launcher that PID 1 starts
 * again does not ask again), when the launcher is up, the user's setting is on, and the network has had an address for
 * UPD_SETTLE_NS (the DHCP client gives the address first, the route and the name server after it). With no address it waits,
 * and says nothing. The setting is read when the launcher is up: off, or switched off while it waits, ends it until the
 * next start. It is quiet: a failure leaves UPD_IDLE and no word, whatever its reason, and there is no second try. A new
 * version gives one notification (upd_notice), but not for the version that was just tried and gave way to this one: that
 * one stays UPD_AVAILABLE for who looks. A check by hand while it goes takes it over: then its end is shown, not
 * notified. A check of the drives asked for while it goes ends it (killed: it writes nothing) and starts at once. An
 * operation begun by hand before it makes it needless. It asks the network, never a drive.
 *
 * The setting: Settings' kind of row (launcher/hud_opacity.h struct hudset_def, uset_*), a file of one line in the same
 * folder: "update-check" "update-check on|off", on by default (the author, 2026-12-26).
 *
 * "The previous system came back": system/libs/update_state.h (what the boot left, the words, the record). upd_said_write
 * keeps the record and upd_said_forget removes it, each on a thread since they may wait for the disk; the last one asked
 * for wins, whichever thread runs first.
 *
 * launcher.c: the setting read, upd_found, the check at start, upd_look, both notifications, upd_stop; the page Settings > System > System
 * Software (launcher/update_screen.h, its drawing launcher/update_draw.h), whose acts update_act carries out; and while
 * upd_holds, no title starts (play_refused) and Restart and Power off are off (state.pwr_held).
 *
 * Controls (ctl; 0 in the launcher), each a defect the test feeds into the check it belongs to: see the enum.
 */
#ifndef ARIEL_LAUNCHER_UPDATE_RUN_H
#define ARIEL_LAUNCHER_UPDATE_RUN_H

#include <pthread.h>
#include <sys/file.h>

#include "../../system/libs/update_state.h"
#include "../net_address.h"
#include "hud_opacity.h"
#include "report_run.h"
#include "usb_state.h"

#define UPD_PROGRAM   "ariel-system-update"             /* beside the launcher, as ariel_copy is */
#define UPD_MARK      "/run/ariel/update-checked"
#define UPD_SETTLE_NS 5000000000ull                     /* a choice: no source, no measurement */
#define UPD_LOOK_NS   1000000000ull                     /* the address, and a lost install's lock: once a second */
#define UPD_FOLDER    "/run/ariel/update"               /* ariel_system_update.c o_dir, MANIFEST */
#define UPD_MANIFEST  "arielos-update.txt"
#define UPD_SLOTS     "/run/ariel/usb"                  /* usb-mount's slot files (usb_state.h) */
#define UPD_BLIND_NS  120000000000ull                   /* a choice: 6 times the 20 s an install was seen to take */

#define UPD_ON  1u
#define UPD_OFF 2u
static const struct hudset_def upd_set_def = { "update-check", "update-check", "Check for Updates at Start", 2, UPD_ON,
                                               { UPD_ON, UPD_OFF }, { "on", "off" }, { "On", "Off" }, -1 };

/* Shown before the install of a file that came from a drive, always */
#define UPD_USB_WARNING "Use only files from the official ArielOS releases page. The console cannot check who made them."

enum {
	UPD_CTL_OVER_TITLE = 1u << 0,   /* an install starts with a title open */
	UPD_CTL_TWO = 1u << 1,          /* a second operation starts beside the first */
	UPD_CTL_ROUND = 1u << 2,        /* the percent rounded up: 100 before the end */
	UPD_CTL_NO_END = 1u << 3,       /* exit 0 with no end line taken as a good end */
	UPD_CTL_CUT = 1u << 4,          /* a cancel sent while the install writes */
	UPD_CTL_CANCEL_FAILS = 1u << 5, /* a cancel shown as a failure */
	UPD_CTL_NEXT_IS_OLD = 1u << 6,  /* "none ... next" shown as up to date */
	UPD_CTL_SAME_RETRY = 1u << 7,   /* a damaged file installed again instead of downloaded */
	UPD_CTL_LOUD = 1u << 8,         /* the check at start's failure shown */
	UPD_CTL_NAG = 1u << 9,          /* the version that gave way notified */
	UPD_CTL_NO_MARK = 1u << 10,     /* the mark not looked at: a check at every start of the launcher */
	UPD_CTL_NO_SETTLE = 1u << 11,   /* asked as soon as there is an address */
	UPD_CTL_NO_ADDRESS = 1u << 12,  /* asked without one */
	UPD_CTL_ALWAYS = 1u << 13,      /* the setting not looked at */
	UPD_CTL_LOSE_FILE = 1u << 14,   /* a check forgets the file that was downloaded */
	UPD_CTL_LAST_NAME = 1u << 15,   /* the version of the last answer kept, whatever the state names */
	UPD_CTL_HIDE_FILE = 1u << 16,   /* a failure dismissed leads to UPD_IDLE */
	UPD_CTL_SURE = 1u << 17,        /* an install lost while it wrote said to have stopped */
	UPD_CTL_BURY_FILE = 1u << 18,   /* a cancel and a dismissal lead to the last answer, a file in RAM or not */
	UPD_CTL_OLD_BYTES = 1u << 19,   /* "none" keeps the bytes of the version before */
	UPD_CTL_GHOST = 1u << 20,       /* a file that is gone still taken for one in RAM */
	UPD_CTL_LET_GO = 1u << 21,      /* a lost install holds nothing */
	UPD_CTL_FORGET = 1u << 22,      /* the next operation, or a dismissal, forgets the lost install */
	UPD_CTL_STUCK = 1u << 23,       /* the free lock not believed: held for ever */
	UPD_CTL_LOOK_OVER = 1u << 24,   /* the lock looked at while a download goes */
	UPD_CTL_BLIND = 1u << 25,       /* a look that fails holds for ever */
	UPD_CTL_ANY_LOCK = 1u << 26,    /* at the start, a download taken for an install */
	UPD_CTL_ONLY_DEAD = 1u << 27,   /* only the program's own death holds, not ariel-update's */
	UPD_CTL_LATE_LOOK = 1u << 28,   /* no look on the turn the install ended */
	UPD_CTL_NOT_OURS = 1u << 29,    /* our own download's or install's "state" not taken for the lock */
	UPD_CTL_ANY_STATE = 1u << 30,   /* a check's "state" taken for the lock */
};
/* past an int: not in the enum */
#define UPD_CTL_NO_SOURCE  (1ull << 32)  /* the program not told the source */
#define UPD_CTL_LATE_NAME  (1ull << 33)  /* the drive's name read at the end, not when its line comes */
#define UPD_CTL_RELABEL    (1ull << 34)  /* the file in RAM takes the last check's source */
#define UPD_CTL_BACK_LAST  (1ull << 35)  /* a cancel and a dismissal keep the last operation's source */
#define UPD_CTL_FAIL_NET   (1ull << 36)  /* a failure forgets its source */
#define UPD_CTL_ANY_BACK   (1ull << 37)  /* one source's answer takes back what the other offered */
#define UPD_CTL_STALE      (1ull << 38)  /* a version no drive has any more still offered */
#define UPD_CTL_ANY_STATUS (1ull << 39)  /* a status of the other source taken */
#define UPD_CTL_NET_WORDS  (1ull << 40)  /* the network's sentences for a drive */
#define UPD_CTL_TAKE_ANY   (1ull << 41)  /* the check at start taken over by a check of the drives */
#define UPD_CTL_FOUND_NET  (1ull << 42)  /* an install found at the start said to be the network's */
#define UPD_CTL_ZOMBIE     (1ull << 43)  /* the check at start that was ended, never reaped */

enum upd_op { UPD_OP_NONE, UPD_OP_CHECK, UPD_OP_DOWNLOAD, UPD_OP_INSTALL };
static const char *const upd_op_word[] = { "", "check", "download", "install" };

enum upd_at { UPD_IDLE, UPD_CHECKING, UPD_UP_TO_DATE, UPD_AVAILABLE, UPD_DOWNLOADING, UPD_DOWNLOADED, UPD_INSTALLING,
              UPD_INSTALLED, UPD_FAILED };
static const char *const upd_at_word[] = { "idle", "checking", "up to date", "available", "downloading", "downloaded",
                                           "installing", "installed", "failed" };

/* Where a check or a download looks, and where what it found came from */
/* UNKNOWN: only upd_found's, an install that an earlier launcher began */
enum upd_src { UPD_S_NETWORK, UPD_S_USB, UPD_S_UNKNOWN };
struct upd_from { enum upd_src src; int drive; char name[USB_NAME_MAX]; };      /* USB: the slot, -1 none; its name, "" not known */
static const struct upd_from upd_network = { UPD_S_NETWORK, -1, "" };

/* The program's statuses, then the launcher's own */
enum upd_fail { UPD_F_NONE, UPD_F_NETWORK, UPD_F_RESOLVE, UPD_F_SERVER, UPD_F_HTTP, UPD_F_CERTIFICATE, UPD_F_CLOCK, UPD_F_REDIRECT,
                UPD_F_MANIFEST, UPD_F_SIZE, UPD_F_HASH, UPD_F_NOT_EFI, UPD_F_ROOM, UPD_F_BUSY, UPD_F_VERSION, UPD_F_MIN_VERSION,
                UPD_F_DATA_VERSION, UPD_F_NO_FILE, UPD_F_REFUSED, UPD_F_IO, UPD_F_NO_UPDATE,
                UPD_F_NO_MANIFEST, UPD_F_NO_SYSTEM, UPD_F_DRIVE_LOST, UPD_F_LOST, UPD_F_LOST_INSTALL, UPD_F_START,
                UPD_F_TITLE_OPEN, UPD_F_GOING, UPD_F_RESTART, UPD_FAILS };

/* Try again: the same operation; the same, but a download when it was an install (the file is no good, or gone; none when its source is not known); no */
enum upd_again { UPD_R_NO, UPD_R_SAME, UPD_R_FETCH };
/* usb: the sentence when it came from a drive, NULL the same one; '@' is the drive, '$' the file the program names.
 * only: the one source that can end so */
enum upd_only { UPD_ANY, UPD_NET_ONLY, UPD_USB_ONLY };
static const struct upd_fail_def { const char *status, *text; enum upd_again again; enum upd_only only; const char *usb; } upd_fails[UPD_FAILS] = {
	[UPD_F_NONE]         = { "", "", UPD_R_NO, UPD_ANY, NULL },
	[UPD_F_NETWORK]      = { "network", "This console is not connected to the internet. Check the network cable and try again.", UPD_R_SAME, UPD_NET_ONLY, NULL },
	[UPD_F_RESOLVE]      = { "resolve", "The update server was not found. Check the internet connection and try again.", UPD_R_SAME, UPD_NET_ONLY, NULL },
	[UPD_F_SERVER]       = { "server", "The update server is not answering. Try again later.", UPD_R_SAME, UPD_NET_ONLY, NULL },
	[UPD_F_HTTP]         = { "http", "The update server does not have the update right now. Try again later.", UPD_R_SAME, UPD_NET_ONLY, NULL },
	[UPD_F_CERTIFICATE]  = { "certificate", "A secure connection to the update server could not be made. Try again later.", UPD_R_SAME, UPD_NET_ONLY, NULL },
	[UPD_F_CLOCK]        = { "clock", "A secure connection could not be made because the console's date and time look wrong.", UPD_R_NO, UPD_NET_ONLY, NULL },
	[UPD_F_REDIRECT]     = { "redirect", "The update server's answer was not safe to follow. Try again later.", UPD_R_SAME, UPD_NET_ONLY, NULL },
	[UPD_F_MANIFEST]     = { "manifest", "The information about the update is not valid. Try again later.", UPD_R_FETCH, UPD_ANY,
	                         "The file arielos-update.txt on @ is not valid. Copy the update's files to the folder ARIEL/UPDATE again." },
	[UPD_F_SIZE]         = { "size", "The downloaded update is not complete. Download it again.", UPD_R_FETCH, UPD_ANY,
	                         "The system file on @ does not have the right size. Copy the update's files to the drive again." },
	[UPD_F_HASH]         = { "hash", "The downloaded update is damaged. Download it again.", UPD_R_FETCH, UPD_ANY,
	                         "The system file on @ is damaged. Copy the update's files to the drive again." },
	[UPD_F_NOT_EFI]      = { "not-efi", "The published file is not an ArielOS system, so it cannot be installed.", UPD_R_NO, UPD_ANY,
	                         "The system file on @ is not an ArielOS system. Copy the update's files to the drive again." },
	[UPD_F_ROOM]         = { "room", "There is not enough free memory for the download. Close any open game and try again.", UPD_R_SAME, UPD_ANY,
	                         "There is not enough free memory to copy the update. Close any open game and try again." },
	[UPD_F_BUSY]         = { "busy", "Another update is still running. Wait a moment and try again.", UPD_R_SAME, UPD_ANY, NULL },
	[UPD_F_VERSION]      = { "version", "The version of this system could not be read, so it cannot look for updates.", UPD_R_NO, UPD_ANY, NULL },
	[UPD_F_MIN_VERSION]  = { "min-version", "There is a new version, but this one is too old to update to it directly. See the release notes.", UPD_R_NO, UPD_ANY, NULL },
	[UPD_F_DATA_VERSION] = { "data-version", "There is a new version, but this one cannot update to it by itself. See the release notes.", UPD_R_NO, UPD_ANY, NULL },
	[UPD_F_NO_FILE]      = { "no-file", "The downloaded update is no longer there. Download it again.", UPD_R_FETCH, UPD_ANY,
	                         "The copy of the update in the console's memory is no longer there. Connect @ and try again." },
	[UPD_F_REFUSED]      = { "refused", "The update was not installed. The current version still works.", UPD_R_SAME, UPD_ANY, NULL },
	[UPD_F_IO]           = { "io", "The update could not be finished. The current version still works.", UPD_R_SAME, UPD_ANY, NULL },
	[UPD_F_NO_UPDATE]    = { "no-update", "No update was found. Copy arielos-update.txt and the system file to the folder ARIEL/UPDATE of a USB drive and try again.", UPD_R_SAME, UPD_USB_ONLY, NULL },
	[UPD_F_NO_MANIFEST]  = { "no-manifest", "The file arielos-update.txt is missing in the folder ARIEL/UPDATE of @. Copy it there and try again.", UPD_R_SAME, UPD_USB_ONLY, NULL },
	[UPD_F_NO_SYSTEM]    = { "no-system", "$ is missing in the folder ARIEL/UPDATE of @. Copy it there and try again.", UPD_R_SAME, UPD_USB_ONLY, NULL },
	[UPD_F_DRIVE_LOST]   = { "drive-lost", "The update stopped because @ was removed or could not be read. Connect it and try again.", UPD_R_SAME, UPD_USB_ONLY, NULL },
	[UPD_F_LOST]         = { NULL, "The update stopped before its end. The current version still works.", UPD_R_SAME, UPD_ANY, NULL },
	[UPD_F_LOST_INSTALL] = { NULL, "It is not known if the update was installed. The current version still works. If the update was installed, it starts at the next restart.", UPD_R_SAME, UPD_ANY, NULL },
	[UPD_F_START]        = { NULL, "The update could not be started.", UPD_R_NO, UPD_ANY, NULL },
	[UPD_F_TITLE_OPEN]   = { NULL, "Close the open game before you install the update.", UPD_R_NO, UPD_ANY, NULL },
	[UPD_F_GOING]        = { NULL, "An update is already in progress.", UPD_R_NO, UPD_ANY, NULL },
	[UPD_F_RESTART]      = { NULL, "The update is installed. Restart the console to use it.", UPD_R_NO, UPD_ANY, NULL },
};
/* an install finds these in the copy in RAM: the drive's files may be good */
#define UPD_COPY_BAD "The copy of the update in the console's memory is damaged. Connect @ and try again."
/* the same, and a file that is gone, when its source is not known: nothing to fetch it from again */
#define UPD_COPY_GONE "The update in the console's memory is damaged or no longer there. Look for the update again."

struct upd_was { enum upd_at at; char version[32]; unsigned long long bytes; struct upd_from from; };
struct upd_run {
	enum upd_at at;
	enum upd_op op;                 /* the operation that goes (UPD_OP_NONE: none) */
	enum upd_fail fail;             /* UPD_FAILED: why, and of what */
	enum upd_op fail_op;
	char version[32];               /* of what the state names (above), "" not known */
	unsigned long long bytes, done; /* its system file's, 0 not known; those downloaded */
	struct upd_from from;           /* their source (above) */
	char detail[256];               /* the end line's text (a failure's own words) */
	bool writing;                   /* the install: ariel-update works, nothing stops it */
	bool lost;                      /* an install that failed may still write (above) */
	/* the rest is this header's */
	bool quiet, notice;             /* the check at start; it found a version, not told yet */
	struct upd_was back;            /* where a cancel and upd_dismiss lead with no file in RAM; never an operation,
	                                 * UPD_FAILED or UPD_DOWNLOADED */
	char file[32];                  /* the version of the file in RAM, "" none */
	unsigned long long file_bytes;
	struct upd_from file_from;
	const char *slots;              /* UPD_SLOTS; the test's folder */
	char end[512];                  /* the end line, without "end " */
	uint64_t look_ns, blind_ns;     /* lost: the next look; the first of the looks that failed, 0 none */
	struct report_run run;
	pid_t ended;                    /* the check at start that a check of the drives ended, not reaped yet; 0 none */
	uint64_t ctl;
};

static inline void upd_init(struct upd_run *r)
{
	memset(r, 0, sizeof *r);
	report_init(&r->run);
	r->from = r->file_from = r->back.from = upd_network;
	r->slots = UPD_SLOTS;
}

static inline bool upd_going(const struct upd_run *r) { return r->op != UPD_OP_NONE; }
static inline bool upd_holds(const struct upd_run *r) { return r->op == UPD_OP_INSTALL || r->lost; }
/* the screen must show UPD_USB_WARNING before this install: its file is, or may be, a drive's */
static inline bool upd_warns(const struct upd_run *r) { return r->from.src != UPD_S_NETWORK; }
static inline bool upd_can_cancel(const struct upd_run *r)
{
	return upd_going(r) && (!r->writing || (r->ctl & UPD_CTL_CUT)) && !r->run.term;
}

static inline unsigned upd_percent(const struct upd_run *r)
{
	if (!r->bytes || r->done > r->bytes)
		return 0;
	return (unsigned)((r->done * 100u + ((r->ctl & UPD_CTL_ROUND) ? r->bytes - 1 : 0)) / r->bytes);
}

static inline const char *upd_fail_text(const struct upd_run *r, enum upd_fail f, char *out, size_t n)
{
	const bool usb = r->from.src == UPD_S_USB && !(r->ctl & UPD_CTL_NET_WORDS), ram = usb && f == r->fail && r->fail_op == UPD_OP_INSTALL;
	const struct upd_fail_def *d = &upd_fails[f < UPD_FAILS ? f : UPD_F_NONE];
	if (usb && d->only == UPD_NET_ONLY)     /* upd_ended gives a drive none of these */
		d = &upd_fails[UPD_F_IO];
	const char *t = usb && d->usb ? d->usb : d->text;
	if (ram && (f == UPD_F_MANIFEST || f == UPD_F_SIZE || f == UPD_F_HASH || f == UPD_F_NOT_EFI))
		t = UPD_COPY_BAD;
	if (r->from.src == UPD_S_UNKNOWN && f == r->fail && (upd_fails[f].again == UPD_R_FETCH || f == UPD_F_NOT_EFI))
		t = UPD_COPY_GONE;
	/* usb-mount calls a drive with no label "USB drive <N>" */
	const char *const name = r->from.name, *const the = !name[0] ? "the USB drive" : strncmp(name, "USB drive ", 10) ? "the drive " : "";
	const bool file = r->detail[0] && strlen(r->detail) < 40;       /* update_manifest.h file[40] */
	size_t l = 0;
	out[0] = 0;
	for (; *t && l + 1 < n; t++) {
		if (*t == '@')
			snprintf(out + l, n - l, "%s%s", the, name);
		else if (*t == '$')
			snprintf(out + l, n - l, "The %sfile%s%s", file ? "" : "system ", file ? " " : "", file ? r->detail : "");
		else
			snprintf(out + l, n - l, "%c", *t);
		l += strlen(out + l);
	}
	return out;
}

static inline void upd_name(struct upd_run *r, const char *version, unsigned long long bytes)
{
	snprintf(r->version, sizeof r->version, "%.31s", version);
	r->bytes = bytes;
}

static inline void upd_go_back(struct upd_run *r)
{
	const bool file = r->file[0] && !(r->ctl & UPD_CTL_BURY_FILE);
	r->at = file ? UPD_DOWNLOADED : r->back.at;
	if (!(r->ctl & UPD_CTL_LAST_NAME))
		upd_name(r, file ? r->file : r->back.version, file ? r->file_bytes : r->back.bytes);
	if (!(r->ctl & UPD_CTL_BACK_LAST))
		r->from = file ? r->file_from : r->back.from;
}

static inline void upd_file_gone(struct upd_run *r)
{
	if (r->ctl & UPD_CTL_GHOST)
		return;
	r->file[0] = 0;
	r->file_bytes = 0;
	r->file_from = upd_network;
}

/* the operation's process is there: the state from now on */
static inline void upd_begun(struct upd_run *r, enum upd_op op, enum upd_src src, uint64_t ctl)
{
	r->ctl = ctl;
	if (ctl & UPD_CTL_FORGET)
		r->lost = false;
	if (r->at != UPD_FAILED) {              /* after a failure: still the state before it */
		r->back.at = r->at == UPD_DOWNLOADED ? UPD_AVAILABLE : r->at;   /* the file gone, its version is one to download */
		snprintf(r->back.version, sizeof r->back.version, "%.31s", r->version);
		r->back.bytes = r->bytes;
		r->back.from = r->from;
	}
	r->op = op;
	r->at = op == UPD_OP_CHECK ? UPD_CHECKING : op == UPD_OP_DOWNLOAD ? UPD_DOWNLOADING : UPD_INSTALLING;
	r->fail = UPD_F_NONE;
	r->fail_op = UPD_OP_NONE;
	r->detail[0] = r->end[0] = 0;
	r->quiet = r->notice = r->writing = false;
	r->done = 0;
	if (op == UPD_OP_DOWNLOAD)
		upd_file_gone(r);               /* the program removes an earlier one first */
	if (op == UPD_OP_INSTALL && !(ctl & UPD_CTL_LAST_NAME))
		upd_name(r, r->file, r->file_bytes);
	r->from = op == UPD_OP_INSTALL ? r->file_from : upd_network;
	if (op != UPD_OP_INSTALL)
		r->from.src = src;
}

static inline enum upd_fail upd_start(struct upd_run *r, enum upd_op op, enum upd_src src, const char *prog, bool title_open,
                                      uint64_t ctl, char *err, size_t errn)
{
	err[0] = 0;
	if (r->at == UPD_INSTALLED)
		return UPD_F_RESTART;
	const bool over = upd_going(r) && r->quiet && op == UPD_OP_CHECK, usb = src == UPD_S_USB && op != UPD_OP_INSTALL;
	if (over && (!usb || (ctl & UPD_CTL_TAKE_ANY))) {
		r->quiet = false;               /* the check at start goes: the user's from now on */
		return UPD_F_NONE;
	}
	if (upd_going(r) && !over && !(ctl & UPD_CTL_TWO))
		return UPD_F_GOING;
	if (op == UPD_OP_INSTALL && title_open && !(ctl & UPD_CTL_OVER_TITLE))
		return UPD_F_TITLE_OPEN;
	const char *const net[] = { prog, upd_op_word[op], NULL }, *const drive[] = { prog, "--source", "usb", upd_op_word[op], NULL };
	const struct report_run quiet = r->run;
	if (report_start(&r->run, usb && !(ctl & UPD_CTL_NO_SOURCE) ? drive : net, 0, 0, err, errn)) {
		if (over)
			r->run = quiet;
		return UPD_F_START;
	}
	if (over) {                             /* the check at start: it has written nothing and holds no lock, so its end is not waited for */
		if (!quiet.reaped) {
			kill(quiet.pid, SIGKILL);
			r->ended = quiet.pid;
		}
		if (quiet.fd >= 0)
			close(quiet.fd);
		upd_go_back(r);
	}
	r->run.timeout_ms = UINT_MAX;           /* the program has its own limits, and an install must never be cut */
	upd_begun(r, op, src, ctl);
	return UPD_F_NONE;
}

/* r->from.drive's name now: its slot file's, while the drive is mounted */
static inline void upd_drive_name(struct upd_run *r)
{
	char path[PATH_MAX], reason[USB_REASON_MAX], token[USB_TOKEN_MAX];
	snprintf(path, sizeof path, "%s/slot%d", r->slots, r->from.drive);
	if (usb_file_read(path, r->from.name, sizeof r->from.name, reason, sizeof reason, token, sizeof token) != USB_FILE_MOUNTED)
		r->from.name[0] = 0;
}

/* a line of the program (report_run.h's callback) */
typedef void (*upd_log)(const char *line);
struct upd_lines { struct upd_run *r; upd_log log; };
static inline void upd_line(const char *l, void *arg)
{
	const struct upd_lines *a = arg;
	struct upd_run *r = a->r;
	unsigned long long x, y;
	char v[32], tail;
	if (sscanf(l, "progress %llu %llu%c", &x, &y, &tail) == 2) {
		if (y && x <= y) {
			r->done = x;
			r->bytes = y;
		}
		return;                         /* ten a second: not for the log */
	}
	if (a->log)
		a->log(l);
	if (!strncmp(l, "state ", 6) && (r->op != UPD_OP_CHECK ? !(r->ctl & UPD_CTL_NOT_OURS) : (r->ctl & UPD_CTL_ANY_STATE) != 0))
		r->lost = false;                /* it has the folder's lock: the lost one ended */
	if (!strncmp(l, "end ", 4))
		snprintf(r->end, sizeof r->end, "%.500s", l + 4);
	else if (r->from.src == UPD_S_USB && r->op != UPD_OP_INSTALL && !strncmp(l, "drive ", 6) && l[6] >= '0' &&
	         l[6] < '0' + USB_SLOTS && !l[7]) {
		r->from.drive = l[6] - '0';
		if (!(r->ctl & UPD_CTL_LATE_NAME))
			upd_drive_name(r);
	} else if (r->op == UPD_OP_DOWNLOAD && sscanf(l, "update %31s %llu%c", v, &x, &tail) == 2) {
		upd_name(r, v, x);
		r->back.at = UPD_AVAILABLE;     /* the newest answer: maybe not the version the check found */
		memcpy(r->back.version, r->version, sizeof r->back.version);
		r->back.bytes = x;
		r->back.from = r->from;
	} else if (!strcmp(l, "state installing"))
		r->writing = true;
}

static inline void upd_failed(struct upd_run *r, enum upd_fail f)
{
	r->fail = f;
	r->fail_op = r->op;
	r->at = UPD_FAILED;
	if (r->ctl & UPD_CTL_FAIL_NET)
		r->from = upd_network;
}

/* the drive may still be written: held until a look says no */
static inline void upd_lose(struct upd_run *r)
{
	if (r->ctl & UPD_CTL_LET_GO)
		return;
	r->lost = true;
	r->look_ns = r->blind_ns = 0;
}

/* the end line into the state */
static inline void upd_ended(struct upd_run *r)
{
	char w[24] = "", v[32] = "", next[16] = "";
	unsigned long long bytes = 0;
	const int n = sscanf(r->end, "%23s %31s %15s", w, v, next);
	const bool sized = sscanf(next, "%llu", &bytes) == 1;           /* "update" and "ready" */
	const char *const text = strchr(r->end, ' ');
	const enum upd_op op = r->op;
	const bool clean = WIFEXITED(r->run.wstatus) && WEXITSTATUS(r->run.wstatus) == 0;
	snprintf(r->detail, sizeof r->detail, "%.255s", text ? text + 1 : "");
	if ((r->ctl & UPD_CTL_LATE_NAME) && r->from.drive >= 0 && op != UPD_OP_INSTALL)
		upd_drive_name(r);
	if (n < 1 && (r->ctl & UPD_CTL_NO_END) && clean) {
		snprintf(w, sizeof w, "%s", op == UPD_OP_CHECK ? "update" : op == UPD_OP_DOWNLOAD ? "ready" : "installed");
		snprintf(v, sizeof v, "?");
	}
	if (!strcmp(w, "cancelled") && !(r->ctl & UPD_CTL_CANCEL_FAILS)) {
		upd_go_back(r);
	} else if (op == UPD_OP_CHECK && !strcmp(w, "update") && v[0]) {
		upd_name(r, v, bytes);
		r->at = !strcmp(r->file, v) && r->file_bytes == bytes && !(r->ctl & UPD_CTL_LOSE_FILE) ? UPD_DOWNLOADED : UPD_AVAILABLE;
		if (r->at == UPD_DOWNLOADED && (r->ctl & UPD_CTL_RELABEL))
			r->file_from = r->from;
		else if (r->at == UPD_DOWNLOADED)
			r->from = r->file_from;
	} else if (!strcmp(w, "none") && v[0]) {
		upd_name(r, v, (r->ctl & UPD_CTL_OLD_BYTES) ? r->bytes : 0);    /* the line states no size */
		r->at = op == UPD_OP_INSTALL && !strcmp(next, "next") && !(r->ctl & UPD_CTL_NEXT_IS_OLD) ? UPD_INSTALLED : UPD_UP_TO_DATE;
		if (op == UPD_OP_INSTALL)
			upd_file_gone(r);       /* the program removed it */
	} else if (op == UPD_OP_DOWNLOAD && !strcmp(w, "ready") && v[0]) {
		upd_name(r, v, sized ? bytes : r->bytes);
		snprintf(r->file, sizeof r->file, "%s", v);
		r->file_bytes = r->done = r->bytes;
		r->file_from = r->from;
		r->at = UPD_DOWNLOADED;
	} else if (op == UPD_OP_INSTALL && !strcmp(w, "installed") && v[0]) {
		snprintf(r->version, sizeof r->version, "%s", v);
		upd_file_gone(r);
		r->at = UPD_INSTALLED;
	} else {
		enum upd_fail f = w[0] ? UPD_F_IO               /* a word not known here is "anything else" */
		                : op == UPD_OP_INSTALL && r->writing && !(r->ctl & UPD_CTL_SURE) ? UPD_F_LOST_INSTALL : UPD_F_LOST;
		for (unsigned k = 0; k < UPD_FAILS; k++)
			if (w[0] && upd_fails[k].status && !strcmp(w, upd_fails[k].status) &&
			    (upd_fails[k].only != (r->from.src == UPD_S_USB ? UPD_NET_ONLY : UPD_USB_ONLY) || (r->ctl & UPD_CTL_ANY_STATUS)))
				f = (enum upd_fail)k;
		const bool other = (f == UPD_F_MIN_VERSION || f == UPD_F_DATA_VERSION) && v[0];
		const bool none = (f == UPD_F_NO_UPDATE || f == UPD_F_NO_MANIFEST || f == UPD_F_NO_SYSTEM) && !(r->ctl & UPD_CTL_STALE);
		if (other)
			upd_name(r, v, 0);
		if ((other || none) && (r->back.from.src == r->from.src || (r->ctl & UPD_CTL_ANY_BACK)))
			r->back = (struct upd_was){ .from = upd_network };      /* what was known before is no longer what this source has */
		if (op == UPD_OP_INSTALL && (upd_fails[f].again == UPD_R_FETCH || f == UPD_F_NOT_EFI))
			upd_file_gone(r);       /* the program removed it, or never had it */
		upd_failed(r, f);
	}
	if (op == UPD_OP_INSTALL && r->writing && r->at != UPD_INSTALLED && r->at != UPD_UP_TO_DATE &&
	    (r->fail == UPD_F_LOST_INSTALL || !(r->ctl & UPD_CTL_ONLY_DEAD)))
		upd_lose(r);
	r->op = UPD_OP_NONE;
	r->writing = false;
	if (r->quiet && r->at == UPD_FAILED && !(r->ctl & UPD_CTL_LOUD)) {
		upd_go_back(r);                 /* UPD_IDLE: it starts from nothing else */
		r->fail = UPD_F_NONE;
	}
	r->notice = r->quiet && r->at == UPD_AVAILABLE;
	r->quiet = false;
}

/* The folder's lock, never waited for. *manifest: a download's manifest is there (known only when it is held) */
enum upd_lock { UPD_L_FREE, UPD_L_HELD, UPD_L_UNKNOWN };
static inline enum upd_lock upd_lock_of(const char *dir, bool *manifest)
{
	enum upd_lock l = UPD_L_FREE;
	const int fd = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	*manifest = false;
	if (fd < 0)
		return errno == ENOENT ? UPD_L_FREE : UPD_L_UNKNOWN;    /* no folder: nothing was downloaded, nothing writes */
	if (!flock(fd, LOCK_SH | LOCK_NB))
		flock(fd, LOCK_UN);             /* not left to close: a child forked meanwhile has the descriptor until its exec */
	else
		l = errno == EWOULDBLOCK ? UPD_L_HELD : UPD_L_UNKNOWN;
	if (l == UPD_L_HELD)
		*manifest = !faccessat(fd, UPD_MANIFEST, F_OK, 0);
	close(fd);
	return l;
}

static inline bool upd_look(struct upd_run *r, const char *dir, uint64_t now)
{
	bool manifest;
	const bool ours = r->op == UPD_OP_DOWNLOAD || r->op == UPD_OP_INSTALL;  /* it takes the lock itself */
	if (!r->lost || (ours && !(r->ctl & UPD_CTL_LOOK_OVER)) || now < r->look_ns)
		return false;
	r->look_ns = now + UPD_LOOK_NS;
	const enum upd_lock l = upd_lock_of(dir, &manifest);
	if (l != UPD_L_UNKNOWN)
		r->blind_ns = 0;
	else if (!r->blind_ns)
		r->blind_ns = now ? now : 1;
	if (l == UPD_L_HELD || (l == UPD_L_FREE && (r->ctl & UPD_CTL_STUCK)) ||
	    (l == UPD_L_UNKNOWN && (now - r->blind_ns < UPD_BLIND_NS || (r->ctl & UPD_CTL_BLIND))))
		return false;
	r->lost = false;
	return true;
}

/* the check at start that was ended, once it is gone */
static inline void upd_reap(struct upd_run *r)
{
	if (r->ended && !(r->ctl & UPD_CTL_ZOMBIE) && waitpid(r->ended, NULL, WNOHANG))
		r->ended = 0;
}

static inline bool upd_poll(struct upd_run *r, const char *dir, uint64_t now, upd_log log)
{
	struct upd_lines a = { r, log };
	upd_reap(r);
	if (!upd_going(r) || !report_poll(&r->run, upd_line, &a))
		return false;
	upd_ended(r);
	if (!(r->ctl & UPD_CTL_LATE_LOOK))
		upd_look(r, dir, now);
	return true;
}

static inline bool upd_found(struct upd_run *r, const char *dir)
{
	bool manifest;
	if (upd_lock_of(dir, &manifest) != UPD_L_HELD || (!manifest && !(r->ctl & UPD_CTL_ANY_LOCK)))
		return false;
	r->op = UPD_OP_INSTALL;                 /* the failure's operation */
	upd_failed(r, UPD_F_LOST_INSTALL);
	upd_lose(r);
	r->op = UPD_OP_NONE;
	if (!(r->ctl & UPD_CTL_FOUND_NET))
		r->from.src = r->file_from.src = UPD_S_UNKNOWN;
	return true;
}

static inline bool upd_cancel(struct upd_run *r)
{
	return upd_can_cancel(r) && !report_cancel(&r->run);
}

static inline void upd_stop(struct upd_run *r)
{
	upd_cancel(r);
}

static inline enum upd_op upd_retry(const struct upd_run *r)
{
	/* the published file is no system: no use; on a drive it may be another file, to be copied again */
	const enum upd_again a = r->fail == UPD_F_NOT_EFI && r->from.src == UPD_S_USB ? UPD_R_FETCH : upd_fails[r->fail].again;
	if (r->at != UPD_FAILED || a == UPD_R_NO || (a == UPD_R_FETCH && r->from.src == UPD_S_UNKNOWN))
		return UPD_OP_NONE;
	return a == UPD_R_FETCH && r->fail_op == UPD_OP_INSTALL && !(r->ctl & UPD_CTL_SAME_RETRY) ? UPD_OP_DOWNLOAD : r->fail_op;
}

static inline bool upd_dismiss(struct upd_run *r)
{
	if (r->at != UPD_FAILED)
		return false;
	upd_go_back(r);
	if (r->ctl & UPD_CTL_FORGET)
		r->lost = false;
	if (r->ctl & UPD_CTL_HIDE_FILE)
		r->at = UPD_IDLE;
	r->fail = UPD_F_NONE;
	r->fail_op = UPD_OP_NONE;
	r->detail[0] = 0;
	return true;
}

/* The check at start's notification, asked for once: true with its text. came_back: the version that gave way to this
 * system (struct ups_returned; "" none). */
static inline bool upd_notice(struct upd_run *r, const char *came_back, char *out, size_t n)
{
	if (!r->notice)
		return false;
	r->notice = false;
	if (!strcmp(came_back, r->version) && !(r->ctl & UPD_CTL_NAG))
		return false;
	snprintf(out, n, "ArielOS %s is available. To install it, go to Settings > System > System Software.", r->version);
	return true;
}

struct upd_auto { bool done; uint64_t look_ns, since_ns; };

/* One turn. up: the launcher is up (a frame on the screen, the boot screen over); on: the setting. true: begun now. */
static inline bool upd_auto_turn(struct upd_auto *a, struct upd_run *r, bool up, bool on, bool (*address)(void),
                                 const char *mark, const char *prog, uint64_t now, uint64_t ctl)
{
	char err[PATH_MAX + 64];
	if (a->done || !up)
		return false;
	if (r->at != UPD_IDLE || (!on && !(ctl & UPD_CTL_ALWAYS))) {
		a->done = true;
		return false;
	}
	if (now < a->look_ns)
		return false;
	a->look_ns = now + UPD_LOOK_NS;
	if (!access(mark, F_OK) && !(ctl & UPD_CTL_NO_MARK)) {
		a->done = true;
		return false;
	}
	if (!address() && !(ctl & UPD_CTL_NO_ADDRESS)) {
		a->since_ns = 0;
		return false;
	}
	if (!a->since_ns)
		a->since_ns = now ? now : 1;
	if (now - a->since_ns < UPD_SETTLE_NS && !(ctl & (UPD_CTL_NO_SETTLE | UPD_CTL_NO_ADDRESS)))
		return false;
	a->done = true;
	const int fd = open(mark, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);     /* no /run/ariel: once per launcher */
	if (fd >= 0)
		close(fd);
	if (upd_start(r, UPD_OP_CHECK, UPD_S_NETWORK, prog, false, ctl, err, sizeof err))
		return false;
	r->quiet = true;
	return true;
}

/* The record, on a thread of its own: kept (the event was told) or, with e NULL, removed. A write that fails: told again at
 * the next start. A removal that fails or is cut by the restart: the next start with no system-returned removes it. */
struct upd_said { struct ups_returned e; bool keep; unsigned ask; char dir[PATH_MAX]; };
static inline void *upd_said_thread(void *arg)
{
	struct upd_said *s = arg;
	char why[PATH_MAX + 96] = "";
	if (ups_said_do(s->ask, s->keep ? &s->e : NULL, s->dir, why, sizeof why, 0))
		printf("[update] %s not written: %s\n", UPS_SAID_NAME, why);
	free(s);
	return NULL;
}
static inline void upd_said_post(const struct ups_returned *e, const char *data_dir)
{
	struct upd_said *s = calloc(1, sizeof *s);
	pthread_t th;
	if (!s)
		return;
	if (e)
		s->e = *e;
	s->keep = e != NULL;
	s->ask = ups_said_ask();                /* here, on the caller's thread: the order they were asked in */
	snprintf(s->dir, sizeof s->dir, "%s", data_dir);
	if (pthread_create(&th, NULL, upd_said_thread, s))
		free(s);
	else
		pthread_detach(th);
}
static inline void upd_said_write(const struct ups_returned *e, const char *data_dir) { upd_said_post(e, data_dir); }
static inline void upd_said_forget(const char *data_dir) { upd_said_post(NULL, data_dir); }

#endif
