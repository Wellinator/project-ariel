// SPDX-License-Identifier: MIT
/* Project Ariel - ariel_copy: a title copied, moved or deleted between console storage and a USB
 * drive (sdk/PROPOSAL-title-copy.md 2A, 4). A separate program the launcher starts, one at a time;
 * it owns the files, the launcher only draws what it prints.
 *
 *   ariel_copy [--root R] [--usb-write P] [--ext1-write E] copy   <title folder> console|usb<N>|ext1
 *   ariel_copy [--root R] [--usb-write P] [--ext1-write E] move   <title folder> console|usb<N>|ext1
 *   ariel_copy [--root R] [--usb-write P] [--ext1-write E] delete <title folder>
 *   ariel_copy [--root R] nested <title folder>
 *   ariel_copy [--root R] [--usb-write P] [--ext1-write E] [--image-mount M] [--pkg-check C] [--passcode W] [--is <file>] install <image or package file> console|usb<N>|ext1
 *   ariel_copy [--root R] [--usb-write P] [--image-mount M] --is <mount>:<inode>:<size>:<seconds>.<nanoseconds> delete-package <file>
 *   ariel_copy [--root R] [--usb-write P] [--ext1-write E] sweep
 *   delete and move also take --with-nested N (below, "Other games inside")
 *   copy, move, delete and nested also take --at <mount>:<inode> (below, "The folder that was asked about")
 *   install also takes --to <mount>:<file system> (below, "The drive that was asked for")
 *
 * R: the console's tree (default $ARIEL_ROOT, else "/"). Console storage is R/user/app, drive N
 * is R/mnt/usb<N> (os/README/storage/usb.md, "Games on a USB drive"). P: the program that makes a drive
 * writable and read only again, "P <N> begin" / "P <N> end" (default /usr/lib/arielos/usb-write;
 * "none" for a tree with no such mounts, the CPU test).
 * ext1 is the board's SSD, the PS5's M.2 expansion SSD path (sdk/PROPOSAL-nvme-games.md, Amendment 1,
 * step 3b): read at R/mnt/ext1 (always read only), written only at R/run/ariel/ext1-rw, which
 * exists between "E begin" and "E end" (default /usr/lib/arielos/ext1-write, the image's helper:
 * it binds Bazzite's home/ariel there read-write, then gives the copied folders to the user and
 * returns the volume to read only; "none" for the CPU test). Its stderr is this program's.
 *
 * What is copied: the title folder only, under the name of its param.json's titleId. Into a
 * staging folder ".copy-<titleId>" on the target storage (the library and the scanner skip names
 * starting with '.'), every file's length compared with the source's right after it is written
 * (fstat), the target's file system synced (syncfs on the staging folder, opened once) each
 * FLUSH_BYTES written, counted after every 1 MiB chunk (so inside a large file too), and once
 * more at the end, then the staging folder renamed to "<titleId>" (sdk/PROPOSAL-title-copy.md
 * Amendment 1, C1A and C2A: no fsync per file). On console storage a link of
 * that name (a title registered from a drive) is removed first: the real folder takes its place.
 * A name already taken by anything else is refused. "move" then deletes the source; "copy" keeps
 * it. Onto ext1, R/user/app/<titleId> is pointed at R/mnt/ext1/<titleId> when that name is absent
 * or a link (sdk/PROPOSAL-title-copy.md Amendment 2, step 2b; a real folder there is left alone):
 * a link ".copy-<titleId>.link" made beside it and renamed over it, so the name is never missing.
 * A copy does it once the end is ok; a failure there leaves the copy standing: it is said on
 * stderr and the end is still ok (the old target stays listed). A move does it after the SSD is
 * closed and BEFORE the source is deleted (so a title never leaves /user/app): a source on a
 * drive keeps its folder until the link stands; a source on console storage is R/user/app/<titleId>
 * itself, so it is renamed aside (".copy-<titleId>.del") first, the link made in its name, and the
 * folder renamed back when the link fails. A failed link ends the move "io <errno> link
 * user/app/<titleId> (the source kept)", nothing deleted, the copy left on the SSD (the
 * protocol's end line and kinds unchanged).
 *
 * "delete" renames the folder to ".copy-<token>.del" (so a power loss never leaves half a title under
 * its name; the token is random, so the title's own name may be of any length), removes the links in
 * R/user/app that lead to it, then the files. A failed rename leaves the links. On a drive and on ext1
 * that name is made in the storage's top folder, however deep the title was; on console storage beside
 * the title. The folder and the one it is in are opened name by name without following a link, and must be
 * the inodes that were there before the checks (else "io 116", or "io 20" for a link on the way). Every
 * tree this program removes goes by openat / unlinkat with O_NOFOLLOW, never onto another device or
 * another mount of the same one, with at most RM_DEPTH folders open.
 *
 * "install" (sdk/PROPOSAL-pkg-install.md 2C, step P4a-3): a title in an exFAT disk image installed as the PS5 installs a
 * package, kept whole and mounted when it runs, never unpacked. The image is a file in a drive's top folder or in
 * R/data/pkg (4A), which is never changed. M (default /usr/lib/arielos/image-mount; "M <file> install" and "M -u
 * install") mounts it read only at R/mnt/sandbox/pfsmnt/install-app0, where its param.json gives the title id. Then as a
 * copy, into the same staging folder: the files directly in its sce_sys (what the library shows, launcher/library.h and
 * backdrop.h; the PS5 keeps its own copy of them too), unmounted, and the image itself as "app.exfat"
 * (launcher/title_exe.h). So the source may be on the target's own storage. The folder made is a title for every other
 * operation here.
 *
 * A package (.pkg, PS4 or PS5; step P4c) is installed the same way, whole, as "app.pkg", the PS5's own name for it. C (default
 * /usr/lib/arielos/pkg-check, system/pkg_check.c, spoken to by ../system/libs/pkg_check.h) looks inside it with no rights: this
 * program is root and never does. It opens both of the package's images before anything is written, so one that cannot run is
 * refused first; gives the files for sce_sys (the image's and the container's, as the mount shows them; a PS4 title's
 * param.json is made from its param.sfo); checks each 64 KiB block of the image against the package's own digest from the
 * memory the copy goes through, so nothing is read twice; and at the end opens the copy, which must have the same digests and
 * metadata. A block that differs ends "damaged"; a file changed meanwhile "io 116". W: a passcode of 32 characters; when the
 * package opens with no other it is kept beside it, "app.passcode", readable by root only where the file system knows owners.
 * It is on this program's command line, which every process of the system can read while it runs (shell/README.md).
 *
 * The records: before a staging folder or a delete's rename, a link ".copy.rec-<token>" in R/user/app,
 * whose text says what is made and where; dropped once that is gone and synced (the records' comment
 * below). They are how a sweep knows its own. A move's record names its copy too: the source goes only with
 * that copy found whole, in the run and in a sweep.
 *
 * What a delete takes (the author, 2026-12-23: any user content can be removed after a
 * confirmation, which is the launcher's). The title's places: a direct child of R/user/app, and every
 * place the registration takes a title from, read by its own reader (launcher/register.h): its
 * default roots and config.ini's scanpath roots, one folder down (two for the configured roots with
 * scan_depth 2, but not inside a title), and manual.lst's folders. A dot name is no place, nor what a
 * link below /data, /mnt/usb<N> or /mnt/ext1 leads to. In a place the folder goes when its files say
 * it is a title: an eboot.bin and a sce_sys folder; one of the two is enough directly in R/user/app, in a
 * homebrew or etaHEN/games folder and for a manual.lst folder, but not a sce_sys with a param.sfo and no
 * param.json (a save). Its param.json may be missing or damaged (the first line then has "-" for the
 * titleId). A folder that a link in R/user/app leads to goes wherever it stands on console storage, under
 * R/data, on a drive or on ext1, whatever it has. Elsewhere on a drive or on ext1, at any depth, only a
 * folder with an eboot.bin and a readable titleId, as a copy's source. Links and special files inside it
 * are removed themselves, never what they lead to. Never taken: a folder that holds a registration root, that is
 * one no link in R/user/app leads to, or that holds a folder such a link leads to ("outside holds <path>"); one
 * that is, holds or is in the registration's own R/data/shadowmount, and, whatever leads to it, a storage's top
 * folder, R/data, R/data/homebrew and R/data/etaHEN/games ("outside system <path>"). A mount point at or inside it
 * is never crossed: refused before anything is touched ("unsupported <path>"). A "move" is refused for the
 * same reasons, as its source is deleted too. "copy" and "move" of a title under R/data are refused,
 * "outside". Whether two paths are one place, or one is in the other, is asked of the file system (device
 * and inode, both open: levels), never of their text: FAT and exFAT ignore case.
 *
 * Other games inside (a delete never removes a game the confirmation did not name): a folder inside, at any depth,
 * with both an eboot.bin and a sce_sys folder stops a delete and a move, "nested <the first one>", unless
 * --with-nested N says the user was told of N of them; more than N stop it too. With only one mark it is the title's
 * content. A registration root that a link in R/user/app leads to (a game unzipped straight into it) goes only with
 * that option, N 0 or more, as all the folder holds goes: else "scan-root <path>". What "holds" names is
 * refused with the option too. "nested" changes nothing and takes no lock: refused as a delete is, else it prints
 * "root <path>" for such a root and a "nested" line for each of these games, NESTED_MAX at most.
 *
 * The folder that was asked about: --at M:I says which folder the user's question was on, its mount (statx's unique
 * mount id, else its mount id) and its inode (0: not compared, as FAT and exFAT make them up). It is compared once the
 * folder is held open, before anything is looked at: another one at the same path, a drive changed in its slot or a
 * folder put in its place, ends "changed", nothing touched.
 *
 * The drive that was asked for: --to M:F says which storage an install goes to, by its mount (as --at's; usb-write's remount
 * keeps it) or by its file system (statfs(2) f_fsid, for ext1, which its helper mounts anew: launcher/place.h). 0: that one is
 * not compared. The storage's folder is opened once, before its room is read (ext1's: once its helper opened it), compared, and
 * held: all that is written, renamed or removed there goes by that descriptor, never by its path again, for a copy and a move
 * too. With --to the path must also still lead to it once the drive is open and right before the swap. Else, and when an "io"
 * failure finds it so, "target-gone": nothing is left on the drive that was held, and nothing was written on another.
 *
 * The file that was asked for: an install takes delete-package's --is too (below). It is compared once the file is open, before a byte
 * of it is read, and a disk image's again once it is mounted: another file under its name since, or none, is "changed", another mount
 * "source-gone", nothing installed. A package is read from there on by that descriptor; a disk image is opened again by its path for its
 * copy, so one swapped in between is not seen.
 *
 * "delete-package" (sdk/CONTRACT-package-installer.md section 5) deletes the file a package or a disk image was installed from; what
 * was installed from it is a copy and stays. The file is one the Package Installer lists (launcher/pkg_list.h): <root>/mnt/usb<N>/<name>
 * or <root>/data/pkg/<name>, named *.pkg or *.exfat in any case, no dot name. The path is taken by its text, so ".." and a folder below
 * are refused, "usage"; a link, a folder or a pipe there now is another than the one asked about, "changed". Its content is never read. --is, which it needs, is the file the
 * question was on, as the list read it: the mount of its folder and the inode as --at's (0: not compared, FAT and exFAT), its size and its
 * time of change. Its folder is opened without following a link and held, the file too (O_PATH: its inode number is then good on FAT and
 * exFAT, "The same place" below); they are compared before the drive is opened, and again once it is, right before unlinkat on the folder's
 * descriptor. Another file, or none: "changed", nothing deleted. unlinkat takes a name: a file swapped for another between that last look
 * and the call, by a program that writes the same folder, is not seen. A folder that is not there or is on another mount: "source-gone".
 * An NTFS drive, or one whose device is read-only (BLKROGET), is "read-only" and not opened. A run cut in the middle leaves nothing for a
 * sweep: the file is whole or gone. A drive it left open is closed by usb-write's next begin, for any drive, or as the console is turned
 * off. A source is mounted only while its install reads it, under the lock; what an install that was killed left mounted is unmounted
 * first, as the next install does.
 *
 * "sweep" finishes what an interrupted run left, and takes only what is known to be ours: what a record
 * names (a delete's folder and its links; a staging folder with its mark beside it; a move's source, once its
 * copy is seen whole and, onto ext1, the library's link to it is made, else it is put back under its name and
 * said on stderr, or left when part of it had gone), wherever a drive is
 * plugged in now and whatever the configuration says now; and, from the versions with no records, a real
 * folder ".copy-<title id>" or ".copy-<title id>.del" and the link ".copy-<id>.link" as old_own judges
 * them, in the storages' top folders (".del" in a drive's or ext1's registration roots too). Any other
 * ".copy-*" there is left and said on stderr. A record of a drive not plugged in stays. One that cannot be
 * removed does not stop the others: the end is then "io <errno> sweep <path>", the first of them. A copy
 * sweeps its own staging name first; a folder there that is not ours stays, and the staging folder is
 * ".copy-<token>". Only data and the permission bits are copied: no owner, no extended attribute (so no
 * btrfs.* property reaches the SSD; the owner there is ext1-write end's).
 *
 * The output, one line per event on stdout (the protocol, version 1; fields separated by one
 * space, a path always last so it may hold spaces; a newline in a name is printed as '?'):
 *
 *   ariel-copy 1 <op> <titleId or -> <source or ->
 *   total <bytes> <files>                    the regular files' lengths, before any writing
 *   blocks <image blocks> <with no digest>   "install" of a package, after "total": the 64 KiB blocks of its image, and
 *                                            those the package has no digest for, which the copy cannot check (a kind
 *                                            added to version 1, as "why")
 *   state <copying|syncing|swapping|deleting|closing|sweeping>
 *                                            "closing" (added to version 1): a delete's, or a move's delete's, last
 *                                            file is gone; what is left is the links, the sync and the drive's
 *                                            window, which may take seconds. None after a removal that failed.
 *                                            An install's: the title is in its place and that is on the disk, so
 *                                            whatever comes after it, or nothing, the title is installed.
 *                                            A delete-package's: the file is gone, and that is on the disk
 *   progress <bytes done> <bytes total> <file being written, relative to the title folder>
 *                                            at most one each 100 ms, and one at the end
 *   removed <files gone> <files>             after "state deleting" (a kind added to version 1, as "why": "progress"
 *                                            stays bytes): the regular files removed so far of those "total" counted.
 *                                            Files, not bytes: a removal is one unlink each. 0 at the start, then
 *                                            at most one each 100 ms, never fewer than before nor more than <files>;
 *                                            the last is <files> <files> when all is gone, else where it stopped
 *   swept <path>                             a leftover removed
 *   root <path>                              "nested": the folder is a registration root
 *   nested <titleId or -> <path>             "nested": a game inside; the end: "ok <lines printed> <games found>"
 *   name <text>                              "nested": the game of the line before has this name in its param.json
 *                                            (no line: it has none; a kind added to version 1, as "why")
 *   why <text>                               a helper (P, E, M or C) refused or failed: the last line it wrote on
 *                                            stderr, or what was wrong in C's answer, before the end line (a kind added to version 1: a reader
 *                                            that does not know it ignores it, launcher/copy_run.h)
 *   end <status> [detail]                    the last line, always
 *
 * Statuses, and the exit code: ok (0; detail "<bytes> <files>"); every other exits 1:
 *   usage               (exit 2) the command line; detail says what
 *   busy                another ariel_copy holds R/user/app/.copy.lock
 *   not-a-title         no eboot.bin (nor, in an installed folder, app.pkg or app.exfat) or no readable titleId (a param.json that is not a regular file or is
 *                       over 1 MiB is not read); detail says which. A delete in a title's
 *                       place: nothing says it is a title
 *   outside             the folder is not on console storage nor on a drive of R (nor, for a delete,
 *                       in a title's place under R/data); a delete's or a move's detail "holds <path>": a
 *                       registration root or a title of the library; "system <path>": one the console keeps
 *   changed             the folder is not the one --at names; the file is not the one --is names, or is gone (an install's too)
 *   target-gone         install: the storage --to names is not there any more, or another is in its place
 *   nested <path>       a delete or a move: a game inside that --with-nested did not count
 *   scan-root <path>    a delete or a move without --with-nested: the folder is a registration root
 *   same-storage        source and target are the same storage
 *   exists              the target name is taken; detail the path
 *   read-only <fs>      the storage to write is NTFS (never written); delete-package: or its device is read-only
 *   too-large-for-fat32 <file>   a file of 4 GiB or more for a FAT target (the kernel's limit,
 *                       fs/fat/inode.c:1663, s_maxbytes 0xffffffff, Linux 6.18.62)
 *   no-space <needed> <free> [console]   on the target; "console": on console storage, for the record
 *   unsupported <file>  a copy or a move: not a regular file or a directory (a link, a device). A
 *                       delete or a move: a mount point at or inside the folder, its path
 *   unknown-format      install: the file is neither an exFAT image nor a package Ariel knows
 *   damaged             install: the image or package is cut, its file system is refused by the kernel, or a block of the
 *                       package is not what its digest says, before the copy or in its middle
 *   encrypted-store, encrypted-image, incomplete-split, update-not-supported, add-on-not-supported
 *                       install: a package Ariel does not install (sdk/PROPOSAL-pkg-install.md, "The state contract"); the
 *                       reason in "why"
 *   source-gone         the source stopped answering (a drive pulled); with --is: its folder is not the one that names.
 *                       An install whose read from a USB drive fails waits up to 2 s to see whether its device goes (pulled)
 *   cancelled           SIGTERM, SIGINT or SIGHUP; the staging folder removed
 *   io <errno> <what>   anything else (ext1's helper refusing: "io 0 ext1-write begin: exit 1",
 *                       its reason on stderr)
 * On every status but ok the source is untouched and the staging folder removed, except a delete (or
 * a move's delete) ending "io" after "state deleting": part of the title may be gone. SIGSTOP and
 * SIGCONT pause and resume it (the launcher's "paused while playing", proposal 3A).
 *
 * Test hooks, never set by the launcher: ARIEL_COPY_FS="usb0=vfat,usb1=ntfs3,ext1=btrfs" (file system types
 * in place of /proc/self/mounts); ARIEL_COPY_MOUNTS=<file>, read in place of /proc/self/mounts when a
 * delete looks for mount points; ARIEL_COPY_CTL, the tests' controls: "short=<file>" writes that
 * file one byte short (a planted truncation, which the length check must catch), "no-verify"
 * skips the length check, the final syncfs and a drive's fsync (the syncfs each FLUSH_BYTES
 * stays), "keep-link" skips the link's removal before the swap, "slow" sleeps 50 ms per chunk
 * (time for a signal), "free=<bytes>" stands for the target's free space, "count-sync" prints
 * "ariel_copy: syncfs calls <n> fsync calls <m>" on stderr before the end line (the successful
 * syncfs calls of the copy, the final one included, and the drive's fsync of the staging folder),
 * "fail-sync" makes every syncfs fail with EIO (the error's path: "end io 5 sync"),
 * "no-app-link" skips step 2b's link (the tests' control), "fail-link" makes step 2b's rename
 * fail with EIO (its cleanup's test; a move onto ext1: "end io 5 link user/app/<id> (the source
 * kept)"), "link-after-delete" makes a move onto ext1 delete its source first and point the link
 * in finish, the order before step 2b's fix (the tests' control), "fail-fsync" makes a drive's fsync of the staging folder
 * fail with EIO ("end io 5 fsync"), "fail-dirsync" makes the fsync of the target's folder after
 * the swap fail with EIO (a move: "end io 5 fsync <folder> (the source kept)"), "sync-every=<KiB>"
 * stands for FLUSH_BYTES (the image test's kill mid-copy: the staging folder on disk before it).
 * "fail-read=<file>" fails the second read of that file with EIO, "sys-block=<folder>" stands for
 * /sys/dev/block, and "no-pull" does not look there (the end before that look was added).
 * "hold=<offset>" stops the program (SIGSTOP) once, before it reads the package at that offset or past it.
 * "flip=<offset>" changes one byte of the written package, which its second look must see; "no-look" leaves that out, and "no-check" the
 * blocks' check as they are copied.
 * "no-why" prints no "why" line. "one-group" runs the helpers in this program's process group (the tests' control). A delete's lines: "rm-quiet" (none after "state deleting", as before they were added),
 * "rm-each" (one a file, no limit), "rm-linger" (20 ms a file: time to see them). "kill-aside" kills the program (SIGKILL) right after a delete's rename (an interrupted delete, or move),
 * "kill-swapped" right after a copy's swap, before anything is said of it.
 * The delete's and the sweep's controls: "no-data-roots" (no place under R/data known), "deep-data"
 * (any depth below its roots taken), "copy-data" (copy and move take them too), "aside-beside" (a
 * drive's title renamed beside itself), "top-sweep" (only each storage's top folder swept),
 * "no-config" (config.ini and manual.lst not read: the default roots only), "refuse-links" (a link
 * or a special file inside refuses a delete), "need-param" (a delete needs a readable titleId
 * everywhere), "any-folder" (nothing has to say it is a title), "in-title" (a place inside a title
 * taken), "skip-roots" (a folder that is or holds a root, or that the console keeps, taken),
 * "skip-links" (one that holds a linked title), "text-paths" (paths compared as text), "trust-copy" (the sweep takes a
 * move's source without its copy and without the link), "open-any" (a param.json, config.ini or manual.lst opened
 * whatever it is), "skip-mounts" (mount points not looked for), "one-mark" (one mark enough in every
 * place, a save's too), "no-link-place" (a link in R/user/app makes no place), "follow" (links followed and inodes not compared in a removal),
 * "all-open" (a removal holds every level open), "aside-name" (the folder set aside under its own name),
 * "links-first" (the links dropped before the rename), "no-relink" (the sweep leaves a delete's links),
 * "any-at" (--at not compared), "any-to" (--to neither), "any-is" (nor --is), "one-is" (a disk image's not again once mounted), "loose-sweep" (any ".copy-*" taken), "no-mark" (a staging record's name taken with no mark), "stop-on-fail"
 * (the sweep ends at its first failure), "raw-lines" (names printed as they are). Its events:
 * "stop-aside" and "stop-in=<name>" stop the program (SIGSTOP) before a delete opens its folders and before
 * a removal opens a folder of that name, "other-mount=<name>" makes that folder another mount's,
 * "fail-rm=<name>" fails that leftover's removal with EIO, "full-rec" a record's making with ENOSPC. delete-package's: "ro-device" (its
 * drive's device is read-only), "any-type" (NTFS and that not looked at), "any-kind" (a link too), "keep-image" (an install's mount left there), "stop-open"
 * (SIGSTOP once the drive is open, before the last look), "kill-open" and "kill-gone" (SIGKILL there, and right after the file is gone),
 * "fail-gone" (the folder's fsync after it fails with EIO).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <linux/fs.h>
#include <mntent.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../system/libs/pkg_check.h"
#include "launcher/param.h"
#include "launcher/register.h"

#define P            4096
#define CHUNK        (1 << 20)
#define FAT_MAX      0xffffffffull          /* fs/fat/inode.c:1663 (Linux 6.18.62): s_maxbytes */
#define USB_DRIVES   8                      /* /mnt/usb0..7, shell/launcher/register.h */
#define STAGE        ".copy-"
#define NESTED_MAX   64                     /* "nested" lines at most: the launcher's question is a list to read */
/* The target synced each 64 MiB written: sdk/PROPOSAL-title-copy.md Amendment 1, C1A (measured on
 * the board 2026-12-03: the largest budget measured with the per-chunk count; SSD 33 s against
 * 99 s with fsync per file, at most 82 MB pending; pendrive 837 s against 1283-1621 s, 89 MB) */
#define FLUSH_BYTES  (64ull << 20)

/* a storage: -1 console, 0..7 a drive, 8 the SSD (ext1) */
enum { ST_CONSOLE = -1, ST_NONE = -2, ST_EXT1 = USB_DRIVES };

static volatile sig_atomic_t g_cancel;
static char g_root[P], g_app[P];            /* R without a trailing '/', R/user/app */
static const char *g_usbw = "/usr/lib/arielos/usb-write";
static const char *g_ext1w = "/usr/lib/arielos/ext1-write";
static const char *g_imgm = "/usr/lib/arielos/image-mount";
static const char *g_pkgc = "/usr/lib/arielos/pkg-check";
static const char *g_pass;                  /* --passcode, NULL: not given */
static const char *g_ctl = "";
static char g_img_at[P];                    /* install: where the image is mounted, to unmount on every path; "": it is not */
static int g_open_drive = ST_NONE;          /* the drive made writable, to close on every path */
static char g_stage[P];                     /* the staging folder to remove on a failure */
static int g_sfd = -1;                      /* the staging folder, opened once: syncfs's file */
static unsigned long long g_flush = FLUSH_BYTES; /* the budget; ctl "sync-every=<KiB>" */
static unsigned g_syncs, g_fsyncs;         /* syncfs / a drive's fsync calls that succeeded (ctl "count-sync") */
static long g_with_nested = -1;             /* --with-nested: the games inside the user was told of; -1: not given */
static unsigned long long g_at_mnt, g_at_ino;  /* --at: the folder's mount (0: not given) and inode (0: not compared) */
static struct {                             /* --is: the file (mnt 0: not given; ino 0: not compared) */
	unsigned long long mnt, ino, size;
	long long s;
	unsigned long ns;
} g_is;
static unsigned long long g_to_mnt, g_to_fs;   /* --to: the target's mount and file system (0: not compared) */
static char g_link_id[64];                  /* step 2b: the id to point R/user/app at ext1 for */

static void on_signal(int s) { (void)s; g_cancel = 1; }

static bool ctl(const char *name) { return strstr(g_ctl, name) != NULL; }

/* one line of the protocol: a newline in a name is printed as '?', so no name makes a line of its own */
static void line(const char *head, const char *fmt, va_list ap)
{
	char *s;
	if (vasprintf(&s, fmt, ap) < 0)
		s = NULL;
	for (char *p = s; p && (p = strchr(p, '\n')) && !ctl("raw-lines");)
		*p = '?';
	printf("%s%s\n", head, s ? s : "io 12 memory");
	free(s);
	fflush(stdout);                     /* a closed pipe (the launcher gone) is not an error here */
}

static void say(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	line("", fmt, ap);
	va_end(ap);
}

static int64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* another program's words: no control character reaches a terminal or a log */
static void plain(char *b, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (((unsigned char)b[i] < 0x20 && b[i] && b[i] != '\n' && b[i] != '\t') || b[i] == 0x7F)
			b[i] = '?';
}

/* What the helper wrote on its stderr, kept in the memory file fd: passed on to this program's stderr, and
 * after a failure its last line printed as "why <text>", so the launcher can say the reason */
static bool g_why_wait;                     /* install's first line is not printed yet: a "why" waits for it in g_why */
static char g_why[240];

static void why_said(const char *text)
{
	if (g_why_wait)
		snprintf(g_why, sizeof(g_why), "%s", text);
	else if (!ctl("no-why"))
		say("why %s", text);
}

static void helper_said(int fd, bool failed)
{
	char b[2048], last[240] = "";
	size_t n = 0;
	bool fresh = true;                  /* the next byte starts a line */
	off_t at = 0;
	for (ssize_t got; (got = pread(fd, b, sizeof(b), at)) > 0; at += got) {
		plain(b, (size_t)got);
		if (write(STDERR_FILENO, b, (size_t)got) < 0) {
			/* a closed stderr loses the copy only */
		}
		for (ssize_t i = 0; i < got; i++) {
			if (b[i] == '\n') {
				fresh = true;
				continue;
			}
			if (fresh)
				n = 0;
			fresh = false;
			if (n + 1 < sizeof(last)) {
				last[n++] = b[i];
				last[n] = 0;
			}
		}
	}
	if (failed && last[0])
		why_said(last);
}

/* prog a b (b NULL: none) run and waited for, in a process group of its own: a Ctrl-C at a terminal goes to this
 * program's whole group and is this program's to act on; a helper cut in its middle would leave a drive writable or an
 * image mounted. Returns 0, or the program's exit code (1 when it could not run). Its stderr goes to a memory file, not
 * a pipe: a process it leaves behind (its serial line's writer) can neither block it nor be waited for */
static int helper(const char *prog, const char *a, const char *b)
{
	const int said = memfd_create("helper-stderr", MFD_CLOEXEC);        /* none: its stderr is this one's */
	const pid_t p = fork();
	if (p < 0) {
		if (said >= 0)
			close(said);
		return 1;
	}
	if (!p) {
		if (!ctl("one-group"))
			setpgid(0, 0);
		const int nul = open("/dev/null", O_WRONLY);
		if (nul >= 0)
			dup2(nul, 1);       /* its lines are not this protocol's */
		if (said >= 0)
			dup2(said, 2);
		execl(prog, prog, a, b, (char *)NULL);
		_exit(127);
	}
	int st, rc = -1;
	while (rc < 0 && waitpid(p, &st, 0) < 0)
		if (errno != EINTR)
			rc = 1;
	if (rc < 0)
		rc = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
	if (said >= 0) {
		helper_said(said, rc != 0);
		close(said);
	}
	return rc;
}

/* "P <N> begin|end" (a drive) or "E begin|end" (ext1) */
static int usb_write(int drive, const char *what)
{
	const char *prog = drive == ST_EXT1 ? g_ext1w : g_usbw;
	if (!strcmp(prog, "none"))
		return 0;
	char n[8];
	snprintf(n, sizeof(n), "%d", drive);
	return drive == ST_EXT1 ? helper(prog, what, NULL) : helper(prog, n, what);
}

/* install's image, mounted under the name "install" (one run at a time: the lock is held) and unmounted. image_up's
 * return is M's exit code. */
#define INSTALL_NAME "install"
static void image_down(void)
{
	if (g_img_at[0])
		helper(g_imgm, "-u", INSTALL_NAME);
	g_img_at[0] = 0;
}
static int image_up(const char *file)
{
	snprintf(g_img_at, sizeof(g_img_at), "%s/mnt/sandbox/pfsmnt/" INSTALL_NAME "-app0", g_root);
	if (!access(g_img_at, F_OK))        /* left by a run that was killed */
		helper(g_imgm, "-u", INSTALL_NAME);
	g_why[0] = 0;                       /* that one's words are not this mount's */
	const int rc = helper(g_imgm, file, INSTALL_NAME);
	if (rc)
		g_img_at[0] = 0;
	return rc;
}

/* ---- a package: pkg-check, which looks inside it (the program's comment above) ---- */
struct pkg {
	pid_t pid;                          /* 0: not running */
	int fd, ask, say, err;              /* the package; pkg-check's pipes; its stderr, kept in memory (helper_said) */
	bool lost;                          /* it failed: its own words are the reason, */
	const char *wrong;                  /* or this, what was not right in its answer */
	struct stat st;                     /* the package as it was opened */
	struct pkgc_head h;
	struct pkgc_meta m[PKGC_METAS];
};
static struct pkg g_pkg, g_copied;          /* the package; its copy, looked at again */
static char *g_room = MAP_FAILED;           /* the memory shared with both: the copy's buffer */
static int g_room_fd = -1;
enum { PKG_LOST = -1, PKG_CANCELLED = -2, PKG_BAD = -3 };
#define PKG_WORDS (64u << 10)               /* its stderr at most: it may not fill the memory */

static int pkg_lost(struct pkg *p, const char *wrong)
{
	p->lost = true;
	p->wrong = wrong;
	return PKG_LOST;
}

static void pkg_stop(struct pkg *p)
{
	if (!p->pid)
		return;
	kill(p->pid, SIGKILL);              /* it has nothing to finish: it writes no file */
	while (waitpid(p->pid, NULL, 0) < 0 && errno == EINTR)
		;
	if (p->err >= 0) {
		helper_said(p->err, p->lost && !p->wrong);
		close(p->err);
	}
	if (p->wrong)
		why_said(p->wrong);
	close(p->fd), close(p->ask), close(p->say);
	p->pid = 0;
}

/* n bytes of its answer: 0, PKG_LOST, PKG_CANCELLED */
static int pkg_hear(struct pkg *p, void *to, size_t n)
{
	for (char *b = to; n;) {
		struct pollfd f = { .fd = p->say, .events = POLLIN };
		if (g_cancel)
			return PKG_CANCELLED;
		if (poll(&f, 1, 100) <= 0)
			continue;
		const ssize_t r = read(p->say, b, n);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			return pkg_lost(p, NULL);
		b += r;
		n -= (size_t)r;
	}
	return 0;
}

/* takes fd, the package, open; 0: p->h is its answer (h.ready: it can be installed) */
static int pkg_start(struct pkg *p, int fd, const char *name)
{
	int in[2] = { -1, -1 }, out[2] = { -1, -1 };
	char pass[PKGC_PASSCODE] = "";
	p->fd = fd;
	p->lost = false, p->wrong = NULL;
	const pid_t me = getpid();
	p->err = memfd_create("pkg-check-stderr", MFD_CLOEXEC);     /* none: its stderr is this one's */
	if (fstat(fd, &p->st) || (g_room_fd < 0 && ((g_room_fd = memfd_create("pkg-room", MFD_CLOEXEC)) < 0 || ftruncate(g_room_fd, PKGC_ROOM))) ||
	    (g_room == MAP_FAILED && (g_room = mmap(NULL, PKGC_ROOM, PROT_READ | PROT_WRITE, MAP_SHARED, g_room_fd, 0)) == MAP_FAILED) ||
	    pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC) || (p->pid = fork()) < 0) {
		char b[160];
		snprintf(b, sizeof(b), "pkg-check: it could not be started: %s", strerror(errno));
		why_said(b);
		close(fd), close(in[0]), close(in[1]), close(out[0]), close(out[1]);
		if (p->err >= 0)
			close(p->err);
		p->pid = 0;
		return PKG_LOST;
	}
	if (!p->pid) {
		setpgid(0, 0);              /* a Ctrl-C is this program's to act on (helper) */
		prctl(PR_SET_PDEATHSIG, SIGKILL);       /* killed, this program leaves none, not even one in a loop; pkg-check asks again after its change of user */
		if (getppid() != me)
			_exit(127);
		const int from[] = { in[0], out[1], fd, g_room_fd }, to[] = { 0, 1, 3, 4 };
		int high[4];
		for (int i = 0; i < 4; i++)
			high[i] = fcntl(from[i], F_DUPFD_CLOEXEC, 10);
		for (int i = 0; i < 4; i++)
			if (high[i] < 0 || dup2(high[i], to[i]) < 0)
				_exit(127);
		if (p->err >= 0)
			dup2(p->err, 2);
		setrlimit(RLIMIT_FSIZE, &(struct rlimit){ PKG_WORDS, PKG_WORDS });      /* that file is all it can write to */
		execl(g_pkgc, g_pkgc, name, (char *)NULL);
		dprintf(2, "pkg-check: it could not run: %s\n", strerror(errno));
		_exit(127);
	}
	close(in[0]), close(out[1]);
	p->ask = in[1], p->say = out[0];
	if (g_pass)
		memcpy(pass, g_pass, sizeof(pass));
	int rc = write(p->ask, pass, sizeof(pass)) == sizeof(pass) ? pkg_hear(p, &p->h, sizeof(p->h)) : pkg_lost(p, NULL);
	if (!rc && (p->h.word != PKGC_WORD || p->h.nmeta > PKGC_METAS))
		rc = pkg_lost(p, "pkg-check: not an answer of this version");
	p->h.verdict[sizeof(p->h.verdict) - 1] = p->h.why[sizeof(p->h.why) - 1] = 0;
	plain(p->h.why, sizeof(p->h.why));
	for (uint32_t i = 0; !rc && i < p->h.nmeta; i++) {
		char *const nm = p->m[i].name;
		rc = pkg_hear(p, &p->m[i], sizeof(p->m[i]));
		/* it gives file names to a program that is root: only ones that stay in the folder, one file each on any
		 * drive (case ignored), and of a size that pkg-check itself would take */
		nm[sizeof(p->m[i].name) - 1] = 0;
		if (!rc && (!nm[0] || nm[0] == '.' || nm[strspn(nm, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-")]))
			rc = pkg_lost(p, "pkg-check: it named a file outside sce_sys");
		for (uint32_t k = 0; !rc && k < i; k++)
			if (!strcasecmp(p->m[k].name, nm))
				rc = pkg_lost(p, "pkg-check: it named one file twice");
		if (!rc && p->m[i].size > PKGC_LARGEST)
			rc = pkg_lost(p, "pkg-check: a file of sce_sys over 32 MiB");
	}
	return rc;
}

static bool pkg_ask(struct pkg *p, uint32_t op, uint32_t meta, uint64_t at, uint32_t n)
{
	const struct pkgc_ask a = { .op = op, .meta = meta, .n = n, .at = at };
	if (write(p->ask, &a, sizeof(a)) == sizeof(a))
		return true;
	pkg_lost(p, NULL);
	return false;
}
/* 0, PKG_LOST, PKG_CANCELLED, or PKG_BAD with its reason in why */
static int pkg_answer(struct pkg *p, char *why, size_t n)
{
	struct pkgc_say s;
	const int rc = pkg_hear(p, &s, sizeof(s));
	if (!rc && !s.ok) {
		s.why[sizeof(s.why) - 1] = 0;
		plain(s.why, sizeof(s.why));
		snprintf(why, n, "%s", s.why);
	}
	return rc ? rc : s.ok ? 0 : PKG_BAD;
}

/* the file is a package, or is named as one: 1, 0, -1 with errno set. An exFAT image is one whatever its name */
static int is_package(int fd, const char *name)
{
	char b[12] = "";
	const size_t l = strlen(name);
	if (pread(fd, b, 11, 0) < 0)
		return -1;
	if (!memcmp(b + 3, "EXFAT   ", 8))
		return 0;
	return !memcmp(b, "\x7f" "CNT", 4) || !memcmp(b, "\x7f" "FIH", 4) || !memcmp(b, "\x7f" "LIH", 4) ||
	       (l > 4 && !strcasecmp(name + l - 4, ".pkg"));
}

/* the folder a storage is read at */
static void storage_dir(int st, char *out)
{
	if (st == ST_CONSOLE)
		snprintf(out, P, "%s", g_app);
	else if (st == ST_EXT1)
		snprintf(out, P, "%s/mnt/ext1", g_root);
	else
		snprintf(out, P, "%s/mnt/usb%d", g_root, st);
}

/* the folder a storage is written at: ext1's exists only while its helper holds it open */
static void write_dir(int st, char *out)
{
	if (st == ST_EXT1)
		snprintf(out, P, "%s/run/ariel/ext1-rw", g_root);
	else
		storage_dir(st, out);
}

/* A drive written to disk before its helper's "end". Not sync(2), which waits for every drive there is, one that does not
 * answer too. */
static void drive_sync(int st)
{
	char dir[P];
	write_dir(st, dir);
	const int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd >= 0) {
		syncfs(fd);
		close(fd);
	}
}

/* ---- folders by descriptor: a removal never follows a link nor crosses a mount ---- */
#define DIR_FLAGS (O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)

static int g_fd[8];                         /* folders held open, closed before a drive's "end" (finish) */
static unsigned g_fds;

/* a folder and the path it was opened by (for the messages, and for the names on it) */
struct dir {
	const char *path;
	int fd;
};
static struct dir g_dir = { NULL, -1 };     /* the source, held open while anything is compared with it */

static int hold(int fd)
{
	if (fd >= 0 && g_fds < sizeof(g_fd) / sizeof(g_fd[0]))
		g_fd[g_fds++] = fd;
	return fd;
}

static void let_go(void)
{
	while (g_fds)
		close(g_fd[--g_fds]);
	g_dir.fd = -1;
}

/* the value of the test control "<key><value>" is this name */
static bool ctl_is(const char *key, const char *name)
{
	const char *v = strstr(g_ctl, key);
	if (!v)
		return false;
	v += strlen(key);
	const size_t n = strcspn(v, ",");
	return strlen(name) == n && !strncmp(v, name, n);
}

/* the folder rel below fd (closed), opened name by name: a link anywhere on the way is refused */
static int walk_from(int fd, const char *rel)
{
	for (const char *s = rel; fd >= 0 && *(s += strspn(s, "/"));) {
		char name[NAME_MAX + 1];
		const size_t l = strcspn(s, "/");
		int next = -1;
		if (l > NAME_MAX) {
			errno = ENAMETOOLONG;
		} else {
			memcpy(name, s, l);
			name[l] = 0;
			next = openat(fd, name, DIR_FLAGS);
		}
		const int e = errno;
		close(fd);
		errno = e;
		fd = next;
		s += l;
	}
	return fd;
}

/* the same from the top, for a resolved path */
static int open_walk(const char *path)
{
	if (ctl("follow"))
		return open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	return walk_from(open("/", DIR_FLAGS), path);
}

/* the same for a path that may have links (a storage's top folder, the console's own): resolved first */
static int open_real(const char *path)
{
	char real[P];
	return realpath(path, real) ? open_walk(real) : -1;
}

static bool is_dir_at(int at, const char *name)
{
	struct stat st;
	return !fstatat(at, name, &st, AT_SYMLINK_NOFOLLOW) && S_ISDIR(st.st_mode);
}

/* the mount a descriptor is on. A bind mount of the same file system has the same st_dev, so only
 * this tells it (statx(2) STATX_MNT_ID, Linux 5.8) */
static bool mount_id(int fd, uint64_t *id)
{
	struct statx x;
	if (statx(fd, "", AT_EMPTY_PATH, STATX_MNT_ID, &x) || !(x.stx_mask & STATX_MNT_ID))
		return false;
	*id = x.stx_mnt_id;
	return true;
}

/* the inode a descriptor is of and its mount's identity, as the launcher's place.h copy_mount_of reads it */
static bool place_id(int fd, struct statx *x)
{
#ifdef STATX_MNT_ID_UNIQUE
	const unsigned unique = STATX_MNT_ID_UNIQUE;
#else
	const unsigned unique = 0x4000u;    /* include/uapi/linux/stat.h, Linux 6.8 */
#endif
	if (statx(fd, "", AT_EMPTY_PATH, STATX_INO | unique, x))
		return false;
	return (x->stx_mask & unique) || (!statx(fd, "", AT_EMPTY_PATH, STATX_INO | STATX_MNT_ID, x) && (x->stx_mask & STATX_MNT_ID));
}

/* --at: the folder held open is the one named (the launcher's place.h copy_place_of reads the same two) */
static bool at_same(int fd)
{
	struct statx x;
	if (!g_at_mnt || ctl("any-at"))
		return true;
	return place_id(fd, &x) && x.stx_mnt_id == g_at_mnt && (!g_at_ino || x.stx_ino == g_at_ino);
}

/* ---- the same place: by device and inode, never by a path's text ----
 * FAT and exFAT ignore case, a folder may be mounted twice, and realpath keeps the caller's spelling. Both
 * folders stay open while they are compared: FAT and exFAT make a number up when they read an inode
 * (iunique), and until it leaves memory find it again by its place on the disk, whatever the spelling
 * (fs/fat/inode.c:600-608, fs/exfat/inode.c:680-688). An open folder keeps the ones above it in memory:
 * each dentry holds its parent (fs/dcache.c:1779). All Linux 6.18.62 */
#define LOOK_FLAGS (O_PATH | O_DIRECTORY | O_CLOEXEC)
enum { NOT_BELOW = -1, UNKNOWN = -2 };

static bool same_inode(const struct stat *a, const struct stat *b)
{
	return a->st_dev == b->st_dev && a->st_ino == b->st_ino;
}

/* ---- the target's folder, opened once and held: what is made there goes by it ---- */
static int g_to = -1;                       /* closed before its drive's "end" */
static char g_to_path[P];

static void target_close(void)
{
	if (g_to >= 0)
		close(g_to);
	g_to = -1;
}

/* --to was given, and the target's path does not lead to the folder held any more. (Held, its mount keeps its number.) */
static bool target_gone(void)
{
	struct stat a, b;
	uint64_t ma, mb;
	if ((!g_to_mnt && !g_to_fs) || g_to < 0 || ctl("any-to"))
		return false;
	const int fd = open(g_to_path, LOOK_FLAGS);
	const bool same = fd >= 0 && !fstat(fd, &a) && !fstat(g_to, &b) && same_inode(&a, &b) && mount_id(fd, &ma) &&
	                  mount_id(g_to, &mb) && ma == mb;
	if (fd >= 0)
		close(fd);
	return !same;
}

/* the folder held is the storage --to names */
static bool to_same(void)
{
	struct statx x;
	struct statfs fs;
	uint64_t id;
	if (ctl("any-to"))
		return true;
	if (g_to_mnt && (!place_id(g_to, &x) || x.stx_mnt_id != g_to_mnt))
		return false;
	_Static_assert(sizeof(id) == sizeof(fs.f_fsid), "f_fsid is 64 bits");
	if (!g_to_fs)
		return true;
	if (fstatfs(g_to, &fs))
		return false;
	memcpy(&id, &fs.f_fsid, sizeof(id));
	return id == g_to_fs;
}

static int finish(const char *fmt, ...);

/* 0, or 1 and the end said */
static int target_open(const char *dir)
{
	snprintf(g_to_path, sizeof(g_to_path), "%s", dir);
	g_to = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (g_to < 0 && !((g_to_mnt || g_to_fs) && (errno == ENOENT || errno == ENOTDIR)))
		return finish("io %d %s", errno, dir);
	return g_to < 0 || !to_same() ? finish("target-gone") : 0;
}

/* a storage's top folder, to work in: the target's is the one held */
static int top_open(const char *dir)
{
	return g_to >= 0 ? openat(g_to, ".", DIR_FLAGS) : open_real(dir);
}

/* how many folders p is below base: 0 the same one, NOT_BELOW, or UNKNOWN with errno set */
static int levels(struct dir p, struct dir base)
{
	if (ctl("text-paths")) {
		int n = 0;
		if (!reg_under(p.path, base.path))
			return NOT_BELOW;
		for (const char *s = p.path + strlen(base.path); *s; s++)
			n += *s == '/';
		return n;
	}
	struct stat want, now, was = { 0 };
	uint64_t mnt, was_mnt = 0;
	if (fstat(base.fd, &want))
		return UNKNOWN;
	int fd = openat(p.fd, ".", LOOK_FLAGS), r = UNKNOWN;
	for (int n = 0; fd >= 0 && !fstat(fd, &now) && mount_id(fd, &mnt); n++) {
		if (same_inode(&now, &want)) {
			r = n;
			break;
		}
		/* the top's ".." is itself (the mount too: a folder may be mounted right below itself) */
		if (n && same_inode(&now, &was) && mnt == was_mnt) {
			r = NOT_BELOW;
			break;
		}
		was = now;
		was_mnt = mnt;
		const int up = openat(fd, "..", LOOK_FLAGS), e = errno;
		close(fd);
		errno = e;
		fd = up;
	}
	const int e = errno;
	if (fd >= 0)
		close(fd);
	errno = e;
	return r;
}

/* levels, base given by its path; one that is not there holds nothing */
static int levels_path(struct dir p, const char *base)
{
	const struct dir b = { base, open(base, LOOK_FLAGS) };
	if (b.fd < 0)
		return errno == ENOENT || errno == ENOTDIR ? NOT_BELOW : UNKNOWN;
	const int n = levels(p, b), e = errno;
	close(b.fd);
	errno = e;
	return n;
}

/* the same with the folder below given by its path */
static int path_levels(const char *path, struct dir base)
{
	const struct dir p = { path, open(path, LOOK_FLAGS) };
	if (p.fd < 0)
		return errno == ENOENT || errno == ENOTDIR || errno == ELOOP ? NOT_BELOW : UNKNOWN;
	const int n = levels(p, base), e = errno;
	close(p.fd);
	errno = e;
	return n;
}

/* the path's last n names */
static const char *last_names(const char *path, int n)
{
	const char *s = path + strlen(path);
	while (n-- > 0 && s > path)
		while (s > path && *--s != '/') {
		}
	return *s == '/' ? s + 1 : s;
}

/* two paths of folders that are there lead to the same one */
static bool same_place(const char *a, const char *b)
{
	const struct dir d = { a, open(a, LOOK_FLAGS) };
	const bool same = d.fd >= 0 && !levels_path(d, b);
	if (d.fd >= 0)
		close(d.fd);
	return same;
}

/* two paths, of which neither need be there, name the same entry: the same name in the same folder */
static bool same_entry(const char *a, const char *b)
{
	const char *an = strrchr(a, '/'), *bn = strrchr(b, '/');
	if (!strcmp(a, b))
		return true;
	if (!an || !bn || strcmp(an, bn) || ctl("text-paths"))
		return false;
	char up[P], other[P];
	snprintf(up, sizeof(up), "%.*s/", (int)(an - a), a);
	snprintf(other, sizeof(other), "%.*s/", (int)(bn - b), b);
	return same_place(up, other);
}

/* which storage a folder is on; *direct: it is a direct child of its top folder */
static int storage_of(struct dir src, bool *direct)
{
	char d[P], rd[P];
	for (int st = ST_CONSOLE; st <= ST_EXT1; st++) {
		storage_dir(st, d);
		const int n = realpath(d, rd) ? levels_path(src, rd) : NOT_BELOW;
		if (n > 0) {
			*direct = n == 1;
			return st;
		}
	}
	return ST_NONE;
}

/* ---- where a title's folder may stand: the registration's roots and folders ---- */
enum place_kind {
	PL_ROOT,                            /* a root: titles below it, to depth */
	PL_MANUAL,                          /* a manual.lst folder: the title itself */
};
static struct place {
	enum place_kind kind;
	int st;                             /* ST_CONSOLE: under R/data */
	unsigned depth;
	bool straight;                      /* no link on the way below /data, /mnt/usb<N> or /mnt/ext1 */
	char rel[REG_PATH];                 /* the path below that folder: "" or "/a/b" */
	char real[P];                       /* resolved */
} g_place[2 * REG_MAX_ROOTS + REG_MAX_MANUAL];
static unsigned g_places;

/* the folder a storage's places are below */
static void place_base(int st, char *out)
{
	if (st == ST_CONSOLE)
		snprintf(out, P, "%s/data", g_root);
	else
		storage_dir(st, out);
}

/* console: a path reg_in_tree took, so under /data, /mnt/usb<N> or /mnt/ext1. Absent: not kept */
static void place_add(enum place_kind kind, const char *console, unsigned depth)
{
	struct place *p = &g_place[g_places];
	const bool data = reg_under(console, "/data");
	*p = (struct place){ .kind = kind, .depth = depth,
	                     .st = data ? ST_CONSOLE : reg_under(console, "/mnt/ext1") ? ST_EXT1 : console[8] - '0' };
	size_t n = 0;
	for (const char *s = console + (data ? strlen("/data") : strlen("/mnt/ext1")); *s;) {
		s += strspn(s, "/");
		const size_t l = strcspn(s, "/");
		if (l && !(l == 1 && *s == '.'))
			n += (size_t)snprintf(p->rel + n, sizeof(p->rel) - n, "/%.*s", (int)l, s);
		s += l;
	}
	char base[P], rb[P], host[P * 2];
	place_base(p->st, base);
	if (!realpath(base, rb))
		return;
	snprintf(host, sizeof(host), "%s%s", rb, p->rel);
	if (!realpath(host, p->real))
		return;
	const int fd = walk_from(open(rb, DIR_FLAGS), p->rel);
	p->straight = fd >= 0;
	if (fd >= 0)
		close(fd);
	g_places++;
}

/* The roots and folders the launcher registers titles from, by its own reader, and the default roots
 * whatever the configuration (a title registered before it changed). The reader prints what it skips
 * on stdout, which is the protocol's here: sent to stderr. */
static void places_load(void)
{
	static struct reg_cfg cfg, def;
	fflush(stdout);
	const int out = dup(1);
	dup2(2, 1);
	reg_config_ctl(&cfg, g_root, false, 0, 0, ctl("open-any") ? REG_CTL_OPEN_ANY : 0);
	fflush(stdout);
	dup2(out, 1);
	close(out);
	reg_default_roots(&def);
	for (unsigned i = 0; i < cfg.nroots && !ctl("no-config"); i++)
		place_add(PL_ROOT, cfg.roots[i], cfg.depth);
	for (unsigned i = 0; i < def.nroots; i++)
		place_add(PL_ROOT, def.roots[i], 1);
	for (unsigned i = 0; i < cfg.nmanual && !ctl("no-config"); i++)
		place_add(PL_MANUAL, cfg.manual[i], 0);
}

static void title_id(const char *folder, char *id, size_t n, char *why, size_t wn);

/* where a folder stands, and so what must say it is a title */
enum { AT_NONE, AT_BOTH, AT_ONE };          /* no place; eboot.bin and sce_sys; either (title_evidence) */

/* a folder stands where the registration takes a title from (reg_scan_root_only: no dot
 * name, a second folder down only below one that is not a title itself). AT_ONE: a manual.lst folder, or
 * directly in a homebrew or etaHEN/games folder, which hold nothing but titles */
static int in_place(struct dir src)
{
	int hit = AT_NONE;
	for (unsigned i = 0; i < g_places; i++) {
		const struct place *p = &g_place[i];
		if (!p->straight || (p->st == ST_CONSOLE && ctl("no-data-roots")))
			continue;
		const int n = levels_path(src, p->real);
		if (p->kind == PL_MANUAL) {
			if (!n && strncasecmp(last_names(src.path, 1), STAGE, strlen(STAGE)))
				return AT_ONE;
			continue;
		}
		if (n <= 0)
			continue;
		const char *one = last_names(src.path, n), *two = last_names(src.path, 1);
		if (*one == '.')
			continue;
		if (n == 1 && (!strcmp(p->rel, "/homebrew") || !strcmp(p->rel, "/etaHEN/games") || ctl("one-mark")))
			return AT_ONE;
		if (n == 1 || (p->st == ST_CONSOLE && ctl("deep-data"))) {
			hit = AT_BOTH;
			continue;
		}
		if (n > 2 || p->depth < 2 || *two == '.')
			continue;
		char up[P], id[64], why[256];
		snprintf(up, sizeof(up), "%.*s", (int)(two - 1 - src.path), src.path);
		title_id(up, id, sizeof(id), why, sizeof(why));
		if (!id[0] || ctl("in-title"))
			hit = AT_BOTH;
	}
	return hit;
}

static bool has_eboot(const char *folder)
{
	char p[P + 32];
	struct stat st;
	snprintf(p, sizeof(p), "%s/%s", folder, title_exe_name(folder));
	return !lstat(p, &st) && !S_ISDIR(st.st_mode);
}

static bool has_sce_sys(const char *folder)
{
	char p[P + 32];
	struct stat st;
	snprintf(p, sizeof(p), "%s/sce_sys", folder);
	return !lstat(p, &st) && S_ISDIR(st.st_mode);
}

static bool has_param(const char *folder, const char *kind)
{
	char p[P + 32];
	struct stat st;
	snprintf(p, sizeof(p), "%s/sce_sys/param.%s", folder, kind);
	return !lstat(p, &st);
}

/* a link in R/user/app (no dot name) that leads to the folder (inside: to a folder strictly below it), where
 * in to: 1, 0 none, -1 with errno set when one of them cannot be followed (a drive that fails) */
static int app_link(struct dir src, bool inside, char *to)
{
	DIR *d = opendir(g_app);
	if (!d)
		return errno == ENOENT ? 0 : -1;
	int hit = 0;
	while (!hit) {
		errno = 0;
		const struct dirent *e = readdir(d);
		if (!e) {
			hit = errno ? -1 : 0;
			break;
		}
		char p[P + 300];
		struct stat st;
		snprintf(p, sizeof(p), "%s/%s", g_app, e->d_name);
		if (e->d_name[0] == '.' || lstat(p, &st) || !S_ISLNK(st.st_mode))
			continue;
		const int n = path_levels(realpath(p, to) ? to : p, src);
		hit = n == UNKNOWN ? -1 : inside ? n > 0 : n == 0;
	}
	const int e = errno;
	closedir(d);
	errno = e;
	return hit;
}

/* the folder's own files say it is a title and not another folder of the user's. AT_ONE: one of the two,
 * but a sce_sys with a param.sfo and no param.json is a save's */
static bool title_evidence(const char *real, int place)
{
	const bool eboot = has_eboot(real), sys = has_sce_sys(real);
	if (ctl("any-folder") || (eboot && sys))
		return true;
	return place == AT_ONE && (eboot || (sys && (!has_param(real, "sfo") || has_param(real, "json") || ctl("one-mark"))));
}

/* a folder that never goes, whatever link leads to it: a storage's top, R/data and its two homebrew folders. 1, 0,
 * or -1 with errno set */
static int fixed_folder(struct dir src)
{
	static const char *const data[] = { "/data", "/data/homebrew", "/data/etaHEN/games" };
	const int nd = sizeof(data) / sizeof(data[0]);
	int n = NOT_BELOW;
	for (int i = 0; i < nd + ST_EXT1 - ST_CONSOLE + 1 && n && n != UNKNOWN && !ctl("skip-roots"); i++) {
		char p[P * 2];
		if (i < nd)
			snprintf(p, sizeof(p), "%s%s", g_root, data[i]);
		else
			storage_dir(i - nd + ST_CONSOLE, p);
		n = levels_path(src, p);
	}
	return n == UNKNOWN ? -1 : !n;
}

/* What stops a folder's removal, its path in to: a HELD_*, 0 nothing, -1 with errno set when that cannot be told.
 *   HELD_HOLDS   a registration root in it, or it is one and no title (no link leads to it); a folder in it that a link
 *                in R/user/app leads to: a title of its own in the library, deleted by itself first;
 *   HELD_SYSTEM  the registration's own R/data/shadowmount: the folder is it, holds it or is in it;
 *   HELD_ROOT    it is a root and a title of the library, and holds none of the above: --with-nested takes it.
 * So a title of the library can go, with that option at most, unless it holds a root, a mount or another of them, or is
 * a folder the console keeps (fixed_folder). The games in it that no link leads to: visit_nested */
enum { HELD_HOLDS = 1, HELD_ROOT, HELD_SYSTEM };
static const char *const held_word[] = { "", "outside holds", "scan-root", "outside system" };

static int holds(struct dir src, bool linked, char *to)
{
	char own[P], root[P] = "";
	for (unsigned i = 0; i < g_places && !ctl("skip-roots"); i++) {
		const struct place *p = &g_place[i];
		const int n = p->kind == PL_ROOT ? path_levels(p->real, src) : NOT_BELOW;
		if (n == UNKNOWN)
			return -1;
		if (n >= 0)
			snprintf(!n && linked ? root : to, P, "%s", p->real);
		if (n > 0 || (!n && !linked))
			return HELD_HOLDS;
	}
	snprintf(own, sizeof(own), "%s/data/shadowmount", g_root);
	if (!ctl("skip-roots") && realpath(own, to)) {
		const int in = path_levels(to, src), out = levels_path(src, to);
		if (in == UNKNOWN || out == UNKNOWN)
			return -1;
		if (in >= 0 || out >= 0)
			return HELD_SYSTEM;
	}
	const int in = ctl("skip-links") ? 0 : app_link(src, true, to);
	if (in || !root[0])
		return in < 0 ? -1 : in ? HELD_HOLDS : 0;
	snprintf(to, P, "%s", root);
	return HELD_ROOT;
}

/* the mount point is the folder or is in it. Its own text says so, or the folder it is made in is there; the
 * folder itself: the same inode on the same mount (a bind mount of it elsewhere is another mount) */
static bool mount_at(struct dir src, const char *mnt)
{
	if (reg_under(mnt, src.path))
		return true;
	const char *name = strrchr(mnt, '/');
	if (ctl("text-paths") || !name)
		return false;
	struct stat a, b;
	uint64_t ma, mb;
	const int fd = open(mnt, O_PATH | O_CLOEXEC);
	const bool same = fd >= 0 && !fstat(fd, &a) && !fstat(src.fd, &b) && same_inode(&a, &b) &&
	                  mount_id(fd, &ma) && mount_id(src.fd, &mb) && ma == mb;
	if (fd >= 0)
		close(fd);
	char up[P];
	snprintf(up, sizeof(up), "%.*s/", (int)(name - mnt), mnt);
	return same || path_levels(up, src) >= 0;
}

/* a mount point at or below the folder, in at: 1, 0 none, -1 the mounts cannot be read */
static int mount_inside(struct dir src, char *at)
{
	const char *file = getenv("ARIEL_COPY_MOUNTS");
	FILE *m = setmntent(file ? file : "/proc/self/mounts", "r");
	if (!m)
		return -1;
	int hit = 0;
	struct mntent *e;
	while (!hit && (e = getmntent(m)))
		if (mount_at(src, e->mnt_dir)) {
			snprintf(at, P, "%s", e->mnt_dir);
			hit = 1;
		}
	endmntent(m);
	return hit;
}

/* the storage's file system type: the test's override, else the mount that holds its folder */
static void fs_type(int st, char *out, size_t n)
{
	snprintf(out, n, "?");
	char key[16], dir[P], rd[P];
	snprintf(key, sizeof(key), st == ST_CONSOLE ? "console=" : st == ST_EXT1 ? "ext1=" : "usb%d=", st);
	const char *o = getenv("ARIEL_COPY_FS"), *hit = o ? strstr(o, key) : NULL;
	if (hit) {
		snprintf(out, n, "%.*s", (int)strcspn(hit + strlen(key), ","), hit + strlen(key));
		return;
	}
	storage_dir(st, dir);
	if (!realpath(dir, rd))
		return;
	FILE *m = setmntent("/proc/self/mounts", "r");
	if (!m)
		return;
	size_t best = 0;
	struct mntent *e;
	while ((e = getmntent(m))) {
		const size_t l = strlen(e->mnt_dir);
		const bool under = !strncmp(rd, e->mnt_dir, l) && (rd[l] == 0 || rd[l] == '/' || l == 1);
		if (under && l >= best) {
			best = l;
			snprintf(out, n, "%s", e->mnt_type);
		}
	}
	endmntent(m);
}

static bool is_ntfs(const char *t) { return !strncmp(t, "ntfs", 4) || !strcmp(t, "fuseblk"); }
static bool is_fat(const char *t) { return !strcmp(t, "vfat") || !strcmp(t, "msdos"); }

/* ---- a removal ---- */
#define RM_DEPTH  24                        /* a removal's open folders at most; deeper ones are moved up */


/* what a delete says of itself while it goes ("removed"); off: a sweep's, or a staging folder's removal */
static struct {
	bool on;
	unsigned long long done, total, said;
	int64_t last;
} G;

static void gone_say(void)
{
	const unsigned long long n = G.done < G.total ? G.done : G.total;      /* files added meanwhile: not counted */
	G.last = now_ms();
	if (G.said == n)
		return;
	G.said = n;
	say("removed %llu %llu", n, G.total);
}

static void gone_start(unsigned long long files)
{
	if (ctl("rm-quiet"))
		return;
	G.on = true;
	G.done = 0;
	G.total = files;
	G.said = ~0ull;
	gone_say();
}

static void gone_file(void)
{
	if (!G.on)
		return;
	G.done++;
	if (ctl("rm-linger"))
		usleep(20000);
	if (now_ms() - G.last >= 100 || ctl("rm-each"))
		gone_say();
}

/* the removal is over; all: nothing is left of it */
static void gone_end(bool all)
{
	if (!G.on)
		return;
	if (all)
		G.done = G.total;
	gone_say();
	G.on = false;
	if (all)
		say("state closing");
}

struct rm {
	int root;                           /* the folder being removed */
	dev_t dev;
	uint64_t mnt;
	unsigned long seq;
};

static int rm_open(int at, const char *name, const struct rm *r)
{
	const int fd = openat(at, name, ctl("follow") ? DIR_FLAGS & ~O_NOFOLLOW : DIR_FLAGS);
	if (fd < 0)
		return -1;
	struct stat st;
	uint64_t m;
	if (fstat(fd, &st) || st.st_dev != r->dev || !mount_id(fd, &m) || m != r->mnt || ctl_is("other-mount=", name)) {
		close(fd);
		errno = EXDEV;
		return -1;
	}
	return fd;
}

static int rm_dir(int fd, unsigned depth, struct rm *r);

static int rm_entry(int at, const char *name, unsigned depth, struct rm *r)
{
	struct stat st;
	if (fstatat(at, name, &st, AT_SYMLINK_NOFOLLOW))
		return errno == ENOENT ? 0 : -1;
	if (!S_ISDIR(st.st_mode)) {
		if (unlinkat(at, name, 0))
			return -1;
		if (S_ISREG(st.st_mode))        /* as "total" counts them */
			gone_file();
		return 0;
	}
	/* too deep: moved to the top of the folder being removed, whose next pass takes it */
	while (depth >= RM_DEPTH && !ctl("all-open")) {
		char up[40];
		snprintf(up, sizeof(up), STAGE "up-%lu", r->seq++);
		if (!renameat(at, name, r->root, up))
			return 0;
		if (errno != ENOTEMPTY && errno != EEXIST && errno != ENOTDIR)
			return -1;
	}
	if (ctl_is("stop-in=", name))
		raise(SIGSTOP);
	const int fd = rm_open(at, name, r);
	if (fd < 0)                         /* no folder any more: the link or file now there goes itself */
		return errno == ENOTDIR || errno == ELOOP ? unlinkat(at, name, 0) : -1;
	return rm_dir(fd, depth + 1, r) ? -1 : unlinkat(at, name, AT_REMOVEDIR);
}

/* what a folder holds removed, in passes until one finds nothing; fd is closed */
static int rm_dir(int fd, unsigned depth, struct rm *r)
{
	DIR *d = fdopendir(fd);
	if (!d) {
		const int e = errno;
		close(fd);
		errno = e;
		return -1;
	}
	int rc = 0;
	for (bool again = true; again && !rc;) {
		again = false;
		rewinddir(d);
		for (;;) {
			errno = 0;
			const struct dirent *e = readdir(d);
			if (!e) {
				rc = errno ? -1 : 0;
				break;
			}
			if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
				continue;
			again = true;
			if ((rc = rm_entry(fd, e->d_name, depth, r)))
				break;
		}
	}
	const int e = errno;
	closedir(d);
	errno = e;
	return rc;
}

/* name in the folder at, with all it holds, removed; absent: 0. ino: the inode it must have (0: any) */
static int rm_at(int at, const char *name, ino_t ino)
{
	struct stat st, top;
	if (fstatat(at, name, &st, AT_SYMLINK_NOFOLLOW))
		return errno == ENOENT ? 0 : -1;
	if (ino && st.st_ino != ino && !ctl("follow")) {
		errno = ESTALE;
		return -1;
	}
	if (ctl_is("fail-rm=", name)) {
		errno = EIO;
		return -1;
	}
	if (!S_ISDIR(st.st_mode))
		return unlinkat(at, name, 0);
	struct rm r = { .seq = 0 };
	if (fstat(at, &top) || !mount_id(at, &r.mnt)) {
		errno = EXDEV;
		return -1;
	}
	r.dev = top.st_dev;
	r.root = rm_open(at, name, &r);
	if (r.root < 0 || rm_dir(r.root, 0, &r))
		return -1;
	return unlinkat(at, name, AT_REMOVEDIR);
}

/* ---- the records: what this program made and has not finished with ----
 * A record is a link in R/user/app, ".copy.rec-<token>", made and synced before the folder it is
 * about; its text (never followed) says what: "<stage|del|move> <console|usb|ext1> <the rest>".
 * The token, 16 random hex digits, is in the name of what is made on the storage, so a drive plugged in
 * later, in any slot, is known by it:
 *   stage  a staging folder of that name, beside the empty folder ".copy-<token>.mark"
 *   del    a title set aside as ".copy-<token>.del", from that path; its links in R/user/app go
 *   move   the same, a move's source: "<the target's console|usb|ext1> <titleId> <files> <bytes> <n> <path>",
 *          the files and bytes copied, and the first n bytes of the path its storage's folder. It is
 *          removed only with its copy found whole (sweep_moved) */
#define REC    ".copy.rec-"
#define TOKEN  16

struct rec {
	char token[TOKEN + 1];
	char kind;                          /* 's', 'd', 'm' */
	int st, to;                         /* ST_CONSOLE, ST_EXT1, 0 for any drive; to: a move's target */
	bool found;                         /* what it names is on a storage seen by this sweep */
	char id[64];                        /* a move's: the name of its copy */
	unsigned long long files, bytes;
	size_t base;
	char text[P];
};
static struct rec *g_rec;
static unsigned g_recs;
static bool g_rec_full;                     /* a record not made: console storage is full */

static int rec_class(int st) { return st == ST_CONSOLE || st == ST_EXT1 ? st : 0; }
static const char *rec_storage(int st) { return st == ST_CONSOLE ? "console" : st == ST_EXT1 ? "ext1" : "usb"; }

static int fsync_dir(const char *dir);

static void rec_drop(const char *token)
{
	char p[P + 64];
	snprintf(p, sizeof(p), "%s/" REC "%s", g_app, token);
	unlink(p);
}

/* TOKEN random hex digits; false with errno set */
static bool new_token(char *token)
{
	unsigned char b[TOKEN / 2];
	if (getrandom(b, sizeof(b), 0) != (ssize_t)sizeof(b))
		return false;
	for (unsigned i = 0; i < sizeof(b); i++)
		snprintf(token + 2 * i, 3, "%02x", b[i]);
	return true;
}

/* 0 and the new token, or -1 with errno set and nothing left */
static int rec_make(const char *kind, int st, const char *text, char *token)
{
	if (!new_token(token))
		return -1;
	char p[P + 64], body[P + 256];
	snprintf(p, sizeof(p), "%s/" REC "%s", g_app, token);
	snprintf(body, sizeof(body), "%s %s %s", kind, rec_storage(st), text);
	if (ctl("full-rec") ? (errno = ENOSPC, 1) : symlink(body, p)) {
		g_rec_full = errno == ENOSPC;
		return -1;
	}
	if (fsync_dir(g_app)) {
		const int e = errno;
		unlink(p);
		g_rec_full = e == ENOSPC;
		errno = e;
		return -1;
	}
	return 0;
}

/* a storage's word in a record, or ST_NONE */
static int rec_word(const char *w)
{
	return !strcmp(w, "console") ? ST_CONSOLE : !strcmp(w, "ext1") ? ST_EXT1 : !strcmp(w, "usb") ? 0 : ST_NONE;
}

static bool rec_parse(struct rec *r, const char *body)
{
	char kind[8], st[8];
	int n = 0;
	if (sscanf(body, "%7s %7s%n", kind, st, &n) != 2 || body[n] != ' ' || (r->st = rec_word(st)) == ST_NONE)
		return false;
	const char *text = body + n + 1;
	r->kind = kind[0];
	r->to = ST_NONE;
	r->found = false;
	if (!strcmp(kind, "move")) {
		if (sscanf(text, "%7s %63s %llu %llu %zu%n", st, r->id, &r->files, &r->bytes, &r->base, &n) != 5 ||
		    text[n] != ' ' || (r->to = rec_word(st)) == ST_NONE || strchr(r->id, '/') || r->id[0] == '.')
			return false;
		text += n + 1;
		if (r->base >= strlen(text) || text[r->base] != '/')
			return false;
	} else if (!strcmp(kind, "stage")) {
		snprintf(r->text, sizeof(r->text), "%s", text);
		return !strncmp(text, STAGE, strlen(STAGE)) && !strchr(text, '/');
	} else if (strcmp(kind, "del")) {
		return false;
	}
	snprintf(r->text, sizeof(r->text), "%s", text);
	return text[0] == '/' && strrchr(text, '/')[1];
}

static void recs_load(void)
{
	DIR *d = opendir(g_app);
	if (!d)
		return;
	const struct dirent *e;
	while ((e = readdir(d))) {
		const char *t = e->d_name + strlen(REC);
		if (strncmp(e->d_name, REC, strlen(REC)) || strlen(t) != TOKEN || strspn(t, "0123456789abcdef") != TOKEN)
			continue;
		char p[P + 300], body[P];
		snprintf(p, sizeof(p), "%s/%s", g_app, e->d_name);
		const ssize_t n = readlink(p, body, sizeof(body) - 1);
		if (n <= 0)
			continue;
		body[n] = 0;
		struct rec *more = realloc(g_rec, (g_recs + 1) * sizeof(*more));
		if (!more)
			break;
		g_rec = more;
		memcpy(g_rec[g_recs].token, t, TOKEN + 1);
		if (rec_parse(&g_rec[g_recs], body))
			g_recs++;
	}
	closedir(d);
}

/* ---- the links in R/user/app that lead to a title ----
 * While the title is in its place they are known by where they lead (links_load), and dropped after it
 * is gone if they still say the same. A sweep has only the record's path, whose folder is gone: a link then
 * leads there when its text, followed link by link, names the same entry of the same folder (same_entry) */
static struct link {
	char name[NAME_MAX + 1], text[P];
} *g_link;
static unsigned g_links;
static char g_link_real[P];                 /* the title's path as the first of them spells it */

static ssize_t link_text(const char *name, char *text)
{
	char p[P + 300];
	snprintf(p, sizeof(p), "%s/%s", g_app, name);
	const ssize_t n = readlink(p, text, P - 1);
	text[n > 0 ? n : 0] = 0;
	return n;
}

static void links_load(struct dir src)
{
	DIR *d = opendir(g_app);
	const struct dirent *e;
	while (d && (e = readdir(d))) {
		char p[P + 300], to[P];
		struct link l;
		if (e->d_name[0] == '.' || link_text(e->d_name, l.text) <= 0)
			continue;
		snprintf(p, sizeof(p), "%s/%s", g_app, e->d_name);
		if (!realpath(p, to) || path_levels(to, src) != 0)
			continue;
		struct link *more = realloc(g_link, (g_links + 1) * sizeof(*more));
		if (!more)
			break;
		snprintf(l.name, sizeof(l.name), "%s", e->d_name);
		g_link = more;
		g_link[g_links++] = l;
		if (!g_link_real[0])
			snprintf(g_link_real, sizeof(g_link_real), "%s", to);
	}
	if (d)
		closedir(d);
}

static void links_drop(void)
{
	for (unsigned i = 0; i < g_links; i++) {
		char now[P], p[P + 300];
		snprintf(p, sizeof(p), "%s/%s", g_app, g_link[i].name);
		if (link_text(g_link[i].name, now) > 0 && !strcmp(now, g_link[i].text))
			unlink(p);
	}
	fsync_dir(g_app);
}

static bool link_leads(const char *link, const char *real)
{
	char at[P * 2], text[P], next[P * 3];
	snprintf(at, sizeof(at), "%s", link);
	for (int hop = 0; hop < 16; hop++) {
		ssize_t n = readlink(at, text, sizeof(text) - 1);
		if (n <= 0)
			return false;
		while (n > 1 && (text[n - 1] == '/' || (n > 2 && text[n - 1] == '.' && text[n - 2] == '/')))
			n--;
		text[n] = 0;
		if (text[0] == '/')
			snprintf(next, sizeof(next), "%s", text);
		else
			snprintf(next, sizeof(next), "%.*s/%s", (int)(strrchr(at, '/') - at), at, text);
		if (same_entry(next, real))
			return true;
		char *slash = strrchr(next, '/'), up[P];
		const char *name = slash + 1;
		*slash = 0;
		if (realpath(next[0] ? next : "/", up))
			snprintf(at, sizeof(at), "%s/%s", strcmp(up, "/") ? up : "", name);
		else
			snprintf(at, sizeof(at), "%.*s/%s", P, next, name);
	}
	return false;
}

/* a sweep's: the links in R/user/app that lead to the path, whose folder is gone, removed */
static void links_drop_to(const char *real)
{
	DIR *d = opendir(g_app);
	if (!d)
		return;
	const struct dirent *e;
	while ((e = readdir(d))) {
		char p[P + 300];
		struct stat st;
		snprintf(p, sizeof(p), "%s/%s", g_app, e->d_name);
		if (e->d_name[0] != '.' && !lstat(p, &st) && S_ISLNK(st.st_mode) && link_leads(p, real))
			unlink(p);
	}
	closedir(d);
	fsync_dir(g_app);
}

/* ---- the sweep ---- */
static char g_fail[P * 2];                  /* the first leftover that could not be removed: the end's text */

static void sweep_failed(const char *dir, const char *name)
{
	const int e = errno;
	fprintf(stderr, "ariel_copy: %s/%s could not be removed: %s\n", dir, name, strerror(e));
	if (!g_fail[0])
		snprintf(g_fail, sizeof(g_fail), "io %d sweep %s/%s", e, dir, name);
	errno = e;
}

enum { OLD_STAGE = 1, OLD_DEL = 2, OLD_LINK = 4 };

/* A leftover with no record, of the versions before the records (2026-12-23), where that version made it:
 * a real folder ".copy-<title id>" or ".copy-<title id>.del", the id of the registration's exact form,
 * that is empty or has a title's eboot.bin or sce_sys (and no other titleId); or its link
 * ".copy-<id>.link" with the exact text it writes. Anything else is not known to be ours */
static bool old_own(int at, const char *dir, const char *name, unsigned kinds)
{
	const char *id = name + strlen(STAGE), *dot = strrchr(id, '.');
	char plain[64], p[P * 2], want[P + 80], got[P + 80];
	struct stat st;
	if (fstatat(at, name, &st, AT_SYMLINK_NOFOLLOW))
		return false;
	if ((kinds & OLD_LINK) && S_ISLNK(st.st_mode) && dot && !strcmp(dot, ".link")) {
		const ssize_t n = readlinkat(at, name, got, sizeof(got) - 1);
		snprintf(want, sizeof(want), "%s/mnt/ext1/%.*s", g_root, (int)(dot - id), id);
		return n > 0 && (got[n] = 0, !strcmp(got, want));
	}
	const bool del = dot && !strcmp(dot, ".del");
	if (!S_ISDIR(st.st_mode) || !(kinds & (del ? OLD_DEL : OLD_STAGE)))
		return false;
	snprintf(plain, sizeof(plain), "%.*s", (int)(del ? dot - id : (ssize_t)strlen(id)), id);
	if (!reg_title_id_ok(plain))
		return false;
	const int fd = openat(at, name, DIR_FLAGS);
	DIR *d = fd < 0 ? NULL : fdopendir(fd);
	if (!d) {
		if (fd >= 0)
			close(fd);
		return false;
	}
	unsigned n = 0;
	const struct dirent *e;
	errno = 0;
	while ((e = readdir(d)))
		n += strcmp(e->d_name, ".") && strcmp(e->d_name, "..");
	const bool read = !errno;
	closedir(d);
	if (!read || !n)
		return read;
	char other[64], why[256];
	snprintf(p, sizeof(p), "%s/%s", dir, name);
	title_id(p, other, sizeof(other), why, sizeof(why));
	return other[0] ? !strcmp(other, plain) : has_eboot(p) || has_sce_sys(p);
}

/* a name a record's own part of the sweep deals with */
static bool rec_name(int at, const char *name)
{
	for (unsigned i = 0; i < g_recs; i++) {
		const struct rec *r = &g_rec[i];
		char mark[64];
		snprintf(mark, sizeof(mark), STAGE "%s.%s", r->token, r->kind == 's' ? "mark" : "del");
		if (!strcmp(name, mark) || (r->kind == 's' && !strcmp(name, r->text) && is_dir_at(at, mark)))
			return true;
	}
	return false;
}

/* one folder's leftovers with no record. only: that name alone. look: counted, and what is not known
 * to be ours said on stderr; else removed. The count, or -1 when one could not be removed */
static int sweep_names(int at, const char *dir, unsigned kinds, const char *only, bool look)
{
	const int fd = openat(at, ".", DIR_FLAGS);
	DIR *d = fd < 0 ? NULL : fdopendir(fd);
	if (!d) {
		if (fd >= 0)
			close(fd);
		return 0;
	}
	int n = 0;
	bool bad = false;
	const struct dirent *e;
	while ((e = readdir(d))) {
		if (strncmp(e->d_name, STAGE, strlen(STAGE)) || (only && strcmp(e->d_name, only)) || rec_name(at, e->d_name))
			continue;
		if (!ctl("loose-sweep") && !old_own(at, dir, e->d_name, kinds)) {
			if (look)
				fprintf(stderr, "ariel_copy: left alone, not known to be its own: %s/%s\n", dir, e->d_name);
			continue;
		}
		if (!look && rm_at(at, e->d_name, 0)) {
			sweep_failed(dir, e->d_name);
			bad = true;
			continue;
		}
		if (!look)
			say("swept %s/%s", dir, e->d_name);
		n++;
	}
	closedir(d);
	return bad ? -1 : n;
}

/* a title set aside by a run that did not end: its links, then its files, then the record */
static int sweep_aside(int at, const char *dir, const struct rec *r)
{
	char aside[64];
	struct stat st;
	snprintf(aside, sizeof(aside), STAGE "%s.del", r->token);
	/* moved from console storage onto ext1: the links to its name now lead to the copy */
	const bool links = r->kind == 'd' || r->st != ST_CONSOLE || r->to != ST_EXT1;
	if (links && lstat(r->text, &st) && errno == ENOENT && !ctl("no-relink"))
		links_drop_to(r->text);
	if (rm_at(at, aside, 0)) {
		sweep_failed(dir, aside);
		return -1;
	}
	say("swept %s/%s", dir, aside);
	if (!fsync(at))
		rec_drop(r->token);
	return 1;
}

static int point_app_link(const char *id, char *why, size_t wn);

struct sum {
	unsigned long long files, bytes;
};

/* the regular files of the folder a counted; b (-1: not asked): each is there too, of the same length, and each
 * folder. false: not so, or not known, or something a move never copies (a link, a device) */
static bool tree_in(int a, int b, struct sum *s, int depth)
{
	const int fd = depth < 100 ? openat(a, ".", DIR_FLAGS) : -1;
	DIR *d = fd < 0 ? NULL : fdopendir(fd);
	if (!d) {
		if (fd >= 0)
			close(fd);
		return false;
	}
	bool ok = true;
	while (ok) {
		errno = 0;
		const struct dirent *e = readdir(d);
		if (!e) {
			ok = !errno;
			break;
		}
		/* "up-": what a removal cut short had moved up from too deep (rm_entry) */
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") ||
		    (!depth && !strncmp(e->d_name, STAGE "up-", strlen(STAGE "up-"))))
			continue;
		struct stat x, y;
		if (fstatat(a, e->d_name, &x, AT_SYMLINK_NOFOLLOW) || (b >= 0 && fstatat(b, e->d_name, &y, AT_SYMLINK_NOFOLLOW))) {
			ok = false;
		} else if (S_ISREG(x.st_mode)) {
			s->files++;
			s->bytes += (unsigned long long)x.st_size;
			ok = b < 0 || (S_ISREG(y.st_mode) && y.st_size == x.st_size);
		} else {
			const int in = openat(a, e->d_name, DIR_FLAGS), to = b < 0 ? -1 : openat(b, e->d_name, DIR_FLAGS);
			ok = in >= 0 && (b < 0 || to >= 0) && tree_in(in, to, s, depth + 1);
			if (in >= 0)
				close(in);
			if (to >= 0)
				close(to);
		}
	}
	closedir(d);
	return ok;
}

/* a move's copy is on its target (a drive: in any slot) and whole: all that is left of the source is in it,
 * file by file, and it has at least the files and the bytes that were copied */
static bool copy_whole(const struct rec *r, int aside)
{
	const int last = r->to ? r->to : USB_DRIVES - 1;
	bool ok = false;
	for (int st = r->to; st <= last && !ok; st++) {
		char dir[P];
		storage_dir(st, dir);
		const int top = open_real(dir), copy = top < 0 ? -1 : openat(top, r->id, DIR_FLAGS);
		struct sum in = { 0 }, all = { 0 };
		ok = copy >= 0 && tree_in(aside, copy, &in, 0) && tree_in(copy, -1, &all, 0) &&
		     all.files >= r->files && all.bytes >= r->bytes;
		if (copy >= 0)
			close(copy);
		if (top >= 0)
			close(top);
	}
	return ok;
}

/* a move's source back under its name (never over another), and in the library if nothing has its titleId's
 * name there: the link the move had made to a copy on ext1 is not one. 0, or -1 with errno set */
static int put_back(int at, int st, const struct rec *r)
{
	char aside[64], up[P], name[P + 80], text[P], view[P], want[P + 80];
	const char *rel = r->text + r->base, *own = strrchr(rel, '/') + 1;
	struct stat s;
	snprintf(aside, sizeof(aside), STAGE "%s.del", r->token);
	snprintf(up, sizeof(up), "%.*s", (int)(own - 1 - rel), rel);
	const int to = walk_from(openat(at, ".", DIR_FLAGS), up);
	if (to < 0)
		return -1;
	snprintf(name, sizeof(name), "%s/%s", g_app, r->id);
	storage_dir(ST_EXT1, view);
	snprintf(want, sizeof(want), "%s/%s", view, r->id);
	const bool ours = r->to == ST_EXT1 && link_text(r->id, text) > 0 && !strcmp(text, want);
	const bool first = ours && st == ST_CONSOLE && !strcmp(own, r->id);     /* it has the source's own name */
	if (first)
		unlink(name);
	int rc = renameat2(at, aside, to, own, RENAME_NOREPLACE);
	if (!rc && (fsync(to) || fsync(at)))
		rc = -1;
	const int e = errno;
	close(to);
	if (!rc && ours && !first)
		unlink(name);
	if (!rc && st != ST_CONSOLE && lstat(name, &s) && errno == ENOENT) {
		storage_dir(st, view);
		snprintf(want, sizeof(want), "%.*s%s", (int)strnlen(view, P / 2), view, rel);
		if (symlink(want, name))
			fprintf(stderr, "ariel_copy: no link to %s: %s\n", want, strerror(errno));
	}
	fsync_dir(g_app);
	errno = e;
	return rc;
}

/* a move's source set aside, its removal not ended. Removed only with its copy found whole and, onto ext1, the
 * library's link to it made; else put back under its name. With part of it removed already it is not put
 * back (half a title): it waits, with its record, for its copy to be seen */
static int sweep_moved(int at, const char *dir, int st, const struct rec *r)
{
	char aside[64], why[P * 2] = "its copy is not there, or not whole";
	struct sum left = { 0 };
	snprintf(aside, sizeof(aside), STAGE "%s.del", r->token);
	const int fd = openat(at, aside, DIR_FLAGS);
	const bool known = fd >= 0 && tree_in(fd, -1, &left, 0);
	bool ok = ctl("trust-copy") || (fd >= 0 && copy_whole(r, fd));
	if (fd >= 0)
		close(fd);
	if (ok && r->to == ST_EXT1 && !ctl("trust-copy") && point_app_link(r->id, why, sizeof(why)))
		ok = false;
	if (ok)
		return sweep_aside(at, dir, r);
	if (!known || left.files != r->files || left.bytes != r->bytes) {
		fprintf(stderr, "ariel_copy: left alone, the rest of a moved title: %s/%s: %s\n", dir, aside, why);
		return 0;
	}
	if (put_back(at, st, r)) {
		fprintf(stderr, "ariel_copy: left alone, a moved title: %s/%s: %s; not put back as %s: %s\n", dir, aside, why,
		        r->text + r->base, strerror(errno));
		return 0;
	}
	fprintf(stderr, "ariel_copy: put back, a moved title: %s%s: %s\n", dir, r->text + r->base, why);
	rec_drop(r->token);
	return 1;
}

/* the records of a storage where nothing they name was found (a drive not plugged in, or never again): kept, as it may
 * come back, and said in one line a sweep */
static void recs_waiting(void)
{
	const struct rec *first = NULL;
	unsigned n = 0;
	for (unsigned i = 0; i < g_recs; i++)
		if (g_rec[i].st != ST_CONSOLE && !g_rec[i].found && !n++)
			first = &g_rec[i];
	if (n)
		fprintf(stderr, "ariel_copy: %u record%s kept for a drive that is not here, the first " REC "%s: %s\n", n,
		        n > 1 ? "s" : "", first->token, first->text);
}

static int sweep_set_aside(int at, const char *dir, int st, const struct rec *r)
{
	return r->kind == 'm' ? sweep_moved(at, dir, st, r) : sweep_aside(at, dir, r);
}

/* a storage's top folder (dir), as sweep_names; a record's folders are known by its token */
static int sweep_top(int st, const char *dir, const char *only, bool look)
{
	const int at = top_open(dir);
	if (at < 0)
		return 0;
	int n = 0;
	bool bad = false;
	for (unsigned i = 0; i < g_recs; i++) {
		struct rec *r = &g_rec[i];
		char mark[64];
		if (r->st != rec_class(st))
			continue;
		if (r->kind != 's') {
			snprintf(mark, sizeof(mark), STAGE "%s.del", r->token);
			if (only || st == ST_CONSOLE || !is_dir_at(at, mark))
				continue;
			r->found = true;
			const int k = look ? 1 : sweep_set_aside(at, dir, st, r);
			bad |= k < 0;
			n += k > 0;
			continue;
		}
		if (only && strcmp(only, r->text))
			continue;
		snprintf(mark, sizeof(mark), STAGE "%s.mark", r->token);
		const bool there = is_dir_at(at, r->text);
		if (!is_dir_at(at, mark) && !(there && ctl("no-mark"))) {
			if (st == ST_CONSOLE && !look)
				rec_drop(r->token); /* always here: nothing was made, or all of it is gone */
			continue;
		}
		r->found = true;
		n++;
		if (look)
			continue;
		if (rm_at(at, r->text, 0) || (unlinkat(at, mark, AT_REMOVEDIR) && errno != ENOENT)) {
			sweep_failed(dir, r->text);
			bad = true;
			continue;
		}
		say("swept %s/%s", dir, there ? r->text : mark);
		if (!fsync(at))
			rec_drop(r->token);
	}
	const int k = sweep_names(at, dir, OLD_STAGE | OLD_DEL | (st == ST_CONSOLE ? OLD_LINK : 0), only, look);
	close(at);
	return bad || k < 0 ? -1 : n + k;
}

/* a storage's leftovers. look: whether there is one, nothing removed. -1: one could not be removed */
static int sweep_storage(int st, bool look)
{
	char dir[P], base[P], rb[P];
	if (look)
		storage_dir(st, dir);
	else
		write_dir(st, dir);         /* ext1: seen on its view, removed through its helper */
	int all = sweep_top(st, dir, NULL, look);
	bool bad = all < 0;
	/* console storage: where each record's title stood, whatever the configuration says now */
	for (unsigned i = 0; i < g_recs && st == ST_CONSOLE; i++) {
		const struct rec *r = &g_rec[i];
		if (r->kind == 's' || r->st != ST_CONSOLE)
			continue;
		char up[P], aside[64];
		snprintf(up, sizeof(up), "%.*s", (int)(strrchr(r->text, '/') - r->text), r->text);
		snprintf(aside, sizeof(aside), STAGE "%s.del", r->token);
		if (ctl("top-sweep") && strcmp(up, g_app))
			continue;
		const int at = open_walk(up);
		if (at < 0 && errno != ENOENT) {
			if (look)
				fprintf(stderr, "ariel_copy: left alone, no way to it without a link: %s/%s\n", up, aside);
			continue;
		}
		if (at < 0 || !is_dir_at(at, aside)) {
			if (!look)
				rec_drop(r->token); /* the rename never happened, or all is gone */
		} else {
			const int k = look ? 1 : sweep_set_aside(at, up, st, r);
			bad |= k < 0;
			all += k;
		}
		if (at >= 0)
			close(at);
	}
	/* a drive's and ext1's homebrew folders: the version before set a title aside beside itself. Under
	 * R/data it deleted nothing, so a name there is only said */
	place_base(st, base);
	if (st != ST_CONSOLE)
		snprintf(base, sizeof(base), "%s", dir);
	for (unsigned i = 0; i < g_places && !ctl("top-sweep") && realpath(base, rb); i++) {
		const struct place *p = &g_place[i];
		if (p->st != st || !p->straight || p->kind != PL_ROOT || (st != ST_CONSOLE && !p->rel[0]))
			continue;
		bool seen = false;
		for (unsigned j = 0; j < i && !seen; j++)
			seen = g_place[j].kind == PL_ROOT && same_place(g_place[j].real, p->real);
		if (seen)
			continue;
		snprintf(dir, sizeof(dir), "%s%s", rb, p->rel);
		const int at = open_walk(dir);
		if (at < 0)
			continue;
		const int k = sweep_names(at, dir, st == ST_CONSOLE ? 0 : OLD_DEL, NULL, look);
		close(at);
		bad |= k < 0;
		all += k;
	}
	return bad ? -1 : all;
}

/* ---- the staging folder: a record and a mark first ---- */
static int g_top = -1;                      /* the target's folder, while a staging folder may be in it */
static char g_stage_name[80], g_token[TOKEN + 1];

/* the staging folder is no more (removed, or renamed to the title): its mark goes, then, once that is
 * on the disk, its record. gone false (a drive pulled): both stay for a later sweep */
static void stage_done(bool gone)
{
	char mark[64];
	snprintf(mark, sizeof(mark), STAGE "%s.mark", g_token);
	if (g_token[0] && gone && (!unlinkat(g_top, mark, AT_REMOVEDIR) || errno == ENOENT) && !fsync(g_top))
		rec_drop(g_token);
	g_token[0] = 0;
	if (g_top >= 0)
		close(g_top);
	g_top = -1;
}

/* ".copy-<id>" made in dir; a folder of that name not known to be ours stays, ".copy-<token>" then.
 * 0, or -1 with errno set and nothing left */
static int stage_make(int st, const char *dir, const char *id)
{
	struct stat s;
	char mark[64];
	if ((g_top = top_open(dir)) < 0)
		return -1;
	snprintf(g_stage_name, sizeof(g_stage_name), STAGE "%s", id);
	if (!fstatat(g_top, g_stage_name, &s, AT_SYMLINK_NOFOLLOW) && !new_token(g_stage_name + strlen(STAGE)))
		return -1;
	if (rec_make("stage", st, g_stage_name, g_token)) {
		g_token[0] = 0;
		return -1;
	}
	snprintf(mark, sizeof(mark), STAGE "%s.mark", g_token);
	if (mkdirat(g_top, mark, 0755) || fsync(g_top) || mkdirat(g_top, g_stage_name, 0755)) {
		const int e = errno;
		stage_done(true);
		errno = e;
		return -1;
	}
	return 0;
}

/* the target's file system synced through the staging folder's descriptor, opened once when the
 * copy starts: syncfs reports a write-back error recorded on the file system since that open or
 * the last syncfs on it (fs/sync.c:149-166 errseq_check_and_advance(&sb->s_wb_err, &f_sb_err),
 * the sample taken at open in fs/open.c:914, Linux 6.18.62), so no error between two calls is
 * lost. 0, or -1 with errno set */
static int fsync_dir(const char *dir);

static int target_sync(void)
{
	if (ctl("fail-sync")) {
		errno = EIO;
		return -1;
	}
	if (syncfs(g_sfd))
		return -1;
	g_syncs++;
	return 0;
}

/* step 2b (sdk/PROPOSAL-title-copy.md Amendment 2): R/user/app/<id> pointed at the SSD's copy as
 * it is read, R/mnt/ext1/<id>, when that name is absent or a link (any target); a real folder is
 * left alone. The new link is made under a dot name beside it, then renamed over the name:
 * rename(2) replaces the link itself (it never follows the last component), so the name always
 * resolves to the old or the new folder. Returns 0, or -1 with errno set and the reason in why */
static int point_app_link(const char *id, char *why, size_t wn)
{
	char name[P + 80], tmp[P + 80], target[P + 80], view[P];
	storage_dir(ST_EXT1, view);
	snprintf(name, sizeof(name), "%s/%s", g_app, id);
	snprintf(tmp, sizeof(tmp), "%s/" STAGE "%s.link", g_app, id);
	snprintf(target, sizeof(target), "%s/%s", view, id);
	struct stat st;
	int e;
	if (lstat(name, &st)) {
		if ((e = errno) != ENOENT) {
			snprintf(why, wn, "stat %s: %s", name, strerror(e));
			errno = e;
			return -1;
		}
	} else if (!S_ISLNK(st.st_mode)) {
		return 0;                   /* a console copy (a real folder, a file): kept */
	}
	/* a name taken by no link of ours is not removed */
	const bool other = !lstat(tmp, &st) && !S_ISLNK(st.st_mode);
	if (other ? (errno = S_ISDIR(st.st_mode) ? EISDIR : EEXIST, 1) : unlink(tmp) && errno != ENOENT) {
		e = errno;
		snprintf(why, wn, "unlink %s: %s", tmp, strerror(e));
		errno = e;
		return -1;
	}
	if (symlink(target, tmp)) {
		e = errno;
		snprintf(why, wn, "symlink %s: %s", tmp, strerror(e));
		errno = e;
		return -1;
	}
	if (ctl("fail-link") ? (errno = EIO, 1) : rename(tmp, name)) {
		e = errno;
		snprintf(why, wn, "rename %s: %s", tmp, strerror(e));
		unlink(tmp);
		errno = e;
		return -1;
	}
	fsync_dir(g_app);
	return 0;
}

/* ---- the end: clean up, close the drive, print the last line ---- */
static int finish(const char *fmt, ...)
{
	const bool ok = !strncmp(fmt, "ok", 2), gone = !strncmp(fmt, "io ", 3) && target_gone();
	/* the staging folder's descriptor closed first, on every way out: held open it keeps the
	 * drive's read-only remount busy (a removed folder still open) and ext1's writable bind mount
	 * in use, so the helper's "end" would fail */
	if (g_sfd >= 0) {
		close(g_sfd);
		g_sfd = -1;
	}
	image_down();
	pkg_stop(&g_pkg);
	pkg_stop(&g_copied);
	if (g_top >= 0)
		stage_done(!ok && g_stage[0] && !rm_at(g_top, g_stage_name, 0));
	let_go();
	target_close();
	if (g_open_drive != ST_NONE) {
		drive_sync(g_open_drive);
		const bool ext1 = g_open_drive == ST_EXT1;
		const int r = usb_write(g_open_drive, "end");
		g_open_drive = ST_NONE;
		if (r && ok) {
			say("end io 0 %s end: exit %d", ext1 ? "ext1-write" : "usb-write", r);
			return 1;
		}
	}
	/* the copy stands on the SSD: a failure to point the link is not the data's, so it is said
	 * on stderr and the end stays ok (the protocol's lines unchanged, shell/README.md) */
	char why[P * 2];
	if (ok && g_link_id[0] && !ctl("no-app-link") && point_app_link(g_link_id, why, sizeof(why)))
		fprintf(stderr, "ariel_copy: the link user/app/%s not pointed at ext1: %s\n", g_link_id, why);
	if (ctl("count-sync"))
		fprintf(stderr, "ariel_copy: syncfs calls %u fsync calls %u\n", g_syncs, g_fsyncs);
	if (gone) {
		say("end target-gone");
		return 1;
	}
	va_list ap;
	va_start(ap, fmt);
	line("end ", fmt, ap);
	va_end(ap);
	return ok ? 0 : 1;
}

/* 0, or 1 with the end's text in why */
static int try_drive(int st, char *why, size_t n)
{
	if (st < 0 || st == g_open_drive)
		return 0;
	const int r = usb_write(st, "begin");
	if (r && st == ST_EXT1)
		snprintf(why, n, "io 0 ext1-write begin: exit %d", r);
	else if (r)
		snprintf(why, n, "io 0 usb-write %d begin: exit %d", st, r);
	else
		g_open_drive = st;
	return r ? 1 : 0;
}

static int open_drive(int st)
{
	char why[64];
	if (!try_drive(st, why, sizeof(why)))
		return 0;
	return target_gone() ? finish("target-gone") : finish("%s", why);
}

/* a path on ext1's read-only view as the same path in its writable folder (the helper open) */
static void ext1_writable(const char *real, char *out, size_t n)
{
	char view[P], rv[P], wd[P];
	storage_dir(ST_EXT1, view);
	write_dir(ST_EXT1, wd);
	const size_t l = realpath(view, rv) ? strlen(rv) : 0;
	if (l && !strncmp(real, rv, l) && real[l] == '/')
		snprintf(out, n, "%s%s", wd, real + l);
	else
		snprintf(out, n, "%s", real);
}

/* ---- the source's walk: sizes, then the copy ---- */
static struct {
	const char *src;                    /* resolved source folder (install: where its image is mounted) */
	const char *image;                  /* install: the image or package file (NULL: not an install) */
	const char *as;                     /* install: its name in the title's folder */
	const char *id;                     /* its titleId ("": none, a delete only) */
	bool del;                           /* a delete's walk: links and special files taken */
	bool list;                          /* "nested": the games inside printed, none refused */
	long nested;                        /* the games inside found */
	size_t src_len;
	char dst[P];                        /* the staging folder */
	unsigned long long total, files, dirs, largest, need, done, block;
	unsigned long long pending;         /* bytes written since the last syncfs */
	char largest_file[P], bad[P], what[P + 64];
	int err;                            /* errno of the failure, 0 none */
	bool copying, src_side;
	int64_t last;
	char *buf;
} W;

static int walk_fail(int e, bool src_side, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(W.what, sizeof(W.what), fmt, ap);
	va_end(ap);
	W.err = e ? e : EIO;
	W.src_side = src_side;
	return -1;
}

/* a file of a title's folder, to read: a regular file only, and never waited for (a pipe's open waits for a
 * writer). Its fd and its state in st, or -1 with errno set (EINVAL: not a regular file). Looked at before it
 * is opened, as opening a device may do something by itself, and again once open */
static int open_file(const char *path, struct stat *st, int flags)
{
	const bool any = ctl("open-any");
	if (fstatat(AT_FDCWD, path, st, flags & O_NOFOLLOW ? AT_SYMLINK_NOFOLLOW : 0))
		return -1;
	int fd = -1;
	errno = EINVAL;
	if (any || S_ISREG(st->st_mode))
		fd = open(path, O_RDONLY | O_NOCTTY | O_CLOEXEC | flags | (any ? 0 : O_NONBLOCK));
	if (fd >= 0 && !any && (fstat(fd, st) || !S_ISREG(st->st_mode))) {
		close(fd);
		errno = EINVAL;
		return -1;
	}
	return fd;
}

/* the last piece's answer. A file that changed since it was opened is said as that, whatever its bytes are now */
static int pkg_checked(struct pkg *p)
{
	struct stat now;
	const int rc = pkg_answer(p, W.what, sizeof(W.what));
	if (rc == PKG_CANCELLED)
		return -2;
	if (rc == PKG_LOST)
		return walk_fail(EIO, false, "pkg-check stopped");
	if (fstat(p->fd, &now))
		return walk_fail(errno, true, "read " TITLE_PACKAGE);
	if (now.st_size != p->st.st_size || now.st_mtim.tv_sec != p->st.st_mtim.tv_sec || now.st_mtim.tv_nsec != p->st.st_mtim.tv_nsec)
		return walk_fail(ESTALE, false, "the package changed while it was copied");
	return rc ? -5 : 0;
}

static int copy_file(const char *from, const char *rel, const struct stat *st)
{
	char to[P * 2];
	snprintf(to, sizeof(to), "%s/%s", W.dst, rel);
	struct stat now;
	/* a package: the file pkg-check has open, never another of that name */
	struct pkg *const pkg = g_pkg.pid && from == W.image ? &g_pkg : NULL;
	const bool chk = pkg && !ctl("no-check");
	const int in = pkg ? fcntl(pkg->fd, F_DUPFD_CLOEXEC, 3) : open_file(from, &now, O_NOFOLLOW);
	if (in < 0)
		return walk_fail(errno, true, "open %s", rel);
	const int out = open(to, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, st->st_mode & 0777);
	if (out < 0) {
		const int e = errno;
		close(in);
		return walk_fail(e, false, "create %s", rel);
	}
	char key[P + 16];
	snprintf(key, sizeof(key), "short=%s", rel);
	const bool cut = ctl(key);          /* the control: this file written one byte short */
	const char *const stop = pkg ? strstr(g_ctl, "hold=") : NULL;
	unsigned long long wrote = 0, at = 0, hold_at = stop ? strtoull(stop + 5, NULL, 10) : ULLONG_MAX;
	int rc = 0;
	for (;;) {
		if (at >= hold_at) {
			hold_at = ULLONG_MAX;
			raise(SIGSTOP);
		}
		if (g_cancel) {
			rc = -2;
			break;
		}
		const ssize_t r = at && ctl_is("fail-read=", rel) ? (errno = EIO, -1) : pkg ? pread(in, W.buf, CHUNK, (off_t)at) : read(in, W.buf, CHUNK);
		if (r < 0 && errno == EINTR)
			continue;
		if (r < 0) {
			rc = walk_fail(errno, true, "read %s", rel);
			break;
		}
		/* checked by pkg-check while it is written here */
		if (chk && !pkg_ask(pkg, PKGC_DATA, 0, at, (uint32_t)r)) {
			rc = walk_fail(EIO, false, "pkg-check stopped");
			break;
		}
		at += (unsigned long long)r;
		if (!r) {
			rc = chk ? pkg_checked(pkg) : 0;
			break;
		}
		size_t len = (size_t)r;
		if (cut && wrote + len == (unsigned long long)st->st_size && len)
			len--;
		for (size_t off = 0; off < len;) {
			const ssize_t w = write(out, W.buf + off, len - off);
			if (w < 0 && errno == EINTR)
				continue;
			if (w < 0) {
				rc = walk_fail(errno, false, "write %s", rel);
				break;
			}
			off += (size_t)w;
		}
		if (!rc && chk)
			rc = pkg_checked(pkg);
		if (rc)
			break;
		wrote += len;
		W.done += (unsigned long long)r;
		/* C1A: the budget counted after every chunk, across files and inside one */
		W.pending += len;
		if (W.pending >= g_flush) {
			if (target_sync()) {
				rc = walk_fail(errno, false, "sync");
				break;
			}
			W.pending = 0;
		}
		if (ctl("slow"))
			usleep(50000);
		const int64_t t = now_ms();
		if (t - W.last >= 100) {
			W.last = t;
			say("progress %llu %llu %s", W.done, W.total, rel);
		}
	}
	/* C2A: the length from the written file's inode, with no flush of its own (the write-back's
	 * errors are syncfs's to report) */
	if (!rc && !ctl("no-verify")) {
		struct stat o;
		if (fstat(out, &o))
			rc = walk_fail(errno, false, "stat %s", rel);
		else if (o.st_size != st->st_size)
			rc = walk_fail(EIO, false, "%s is %lld bytes, the source %lld", rel,
			               (long long)o.st_size, (long long)st->st_size);
	}
	close(in);
	if (close(out) && !rc)
		rc = walk_fail(errno, false, "close %s", rel);
	return rc;
}

/* what title_id read last, and whether it could */
static struct param_info g_param;
static bool g_param_ok;

/* the walk before a delete, a move and for "nested": the games inside, folders with both an eboot.bin and a sce_sys */
static int visit_nested(const char *path, const struct stat *st, int flag, struct FTW *fw)
{
	if (g_cancel)
		return -2;
	if (flag == FTW_DNR || flag == FTW_NS)
		return walk_fail(errno, true, "read %s", fw->level ? path + W.src_len + 1 : "");
	if (flag != FTW_D || !fw->level || !has_eboot(path) || !has_sce_sys(path))
		return 0;
	W.nested++;
	if (W.nested == 1)
		snprintf(W.bad, sizeof(W.bad), "%s", path);
	if (!W.list)
		return W.nested > (g_with_nested > 0 ? g_with_nested : 0) ? -4 : 0;
	if (W.nested <= NESTED_MAX) {
		char id[64], why[256];
		title_id(path, id, sizeof(id), why, sizeof(why));
		say("nested %s %s", id[0] ? id : "-", path);
		const char *name = g_param_ok ? param_name(&g_param) : NULL;
		if (name && name[0])
			say("name %s", name);
	}
	return 0;
}

/* a sum that stops at the largest length a file may have, never past it: sizes that a drive or pkg-check says could wrap
 * it to a small one, and the space check would pass. A delete goes on: its total is only shown */
static void add_size(unsigned long long *sum, unsigned long long n)
{
	*sum = n > LLONG_MAX - *sum ? LLONG_MAX : *sum + n;
}

static int count_file(const char *rel, unsigned long long size)
{
	W.files++;
	add_size(&W.total, size);
	add_size(&W.need, (size + W.block - 1) / W.block * W.block);
	if (size >= W.largest) {
		W.largest = size;
		snprintf(W.largest_file, sizeof(W.largest_file), "%s", rel);
	}
	return 0;
}

static int visit(const char *path, const struct stat *st, int flag, struct FTW *fw)
{
	const char *rel = path == W.image ? W.as : path[W.src_len] ? path + W.src_len + 1 : "";
	if (g_cancel)
		return -2;
	if (flag == FTW_DNR || flag == FTW_NS)
		return walk_fail(errno, true, "read %s", rel);
	if (flag == FTW_D) {
		if (!W.copying) {
			W.dirs++;
			return 0;
		}
		char to[P * 2];
		snprintf(to, sizeof(to), "%s/%s", W.dst, rel);
		if (rel[0] && mkdir(to, 0755))
			return walk_fail(errno, false, "mkdir %s", rel);
		return 0;
	}
	if (flag != FTW_F || !S_ISREG(st->st_mode)) {
		if (W.del && !ctl("refuse-links"))
			return 0;           /* removed itself (rm_entry), no length to count */
		snprintf(W.bad, sizeof(W.bad), "%s", rel);
		return -3;
	}
	if (W.copying)
		return copy_file(path, rel, st);
	return count_file(rel, (unsigned long long)st->st_size);
}

/* install's two passes (as visit's: the sizes, then the copy): the files directly in the image's sce_sys, then the image,
 * which is unmounted first. A folder in sce_sys and anything but a regular file is not taken: the title reads its own
 * from the mounted image */
static int visit_image(void)
{
	char sys[P + 32], to[P + 32], p[P * 2], rel[300];
	struct stat st;
	snprintf(sys, sizeof(sys), "%s/sce_sys", W.src);
	snprintf(to, sizeof(to), "%s/sce_sys", W.dst);
	if (W.copying && mkdir(to, 0755))
		return walk_fail(errno, false, "mkdir sce_sys");
	W.dirs += 2;
	DIR *d = opendir(sys);
	if (!d)
		return walk_fail(errno, true, "read sce_sys");
	int rc = 0;
	const struct dirent *e;
	while (!rc && (errno = 0, e = readdir(d))) {
		snprintf(p, sizeof(p), "%s/%s", sys, e->d_name);
		snprintf(rel, sizeof(rel), "sce_sys/%s", e->d_name);
		if (lstat(p, &st))
			rc = walk_fail(errno, true, "read %s", rel);
		else if (S_ISREG(st.st_mode))
			rc = W.copying ? copy_file(p, rel, &st) : visit(p, &st, FTW_F, NULL);
	}
	if (!rc && errno)
		rc = walk_fail(errno, true, "read sce_sys");
	closedir(d);
	if (rc)
		return rc;
	if (W.copying)
		image_down();
	if (lstat(W.image, &st))
		return walk_fail(errno, true, "read " TITLE_IMAGE);
	return W.copying ? copy_file(W.image, TITLE_IMAGE, &st) : visit(W.image, &st, FTW_F, NULL);
}

/* a small file of the title's folder: n bytes of b, or (b NULL) metadata i from pkg-check */
static int write_small(const char *rel, mode_t mode, const char *b, uint32_t i, uint64_t n)
{
	char to[P * 2], why[256];
	snprintf(to, sizeof(to), "%s/%s", W.dst, rel);
	const int out = open(to, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
	if (out < 0)
		return walk_fail(errno, false, "create %s", rel);
	int rc = 0;
	for (uint64_t at = 0; !rc && at < n;) {
		const uint32_t part = n - at < PKGC_ROOM ? (uint32_t)(n - at) : PKGC_ROOM;
		if (!b) {
			const int a = pkg_ask(&g_pkg, PKGC_META, i, at, part) ? pkg_answer(&g_pkg, why, sizeof(why)) : PKG_LOST;
			if (a)
				rc = a == PKG_CANCELLED ? -2 : walk_fail(EIO, true, "read %s", rel);
		}
		for (uint32_t off = 0; !rc && off < part;) {
			const ssize_t w = write(out, (b ? b + at : g_room) + off, part - off);
			if (w < 0 && errno != EINTR)
				rc = walk_fail(errno, false, "write %s", rel);
			else if (w > 0)
				off += (uint32_t)w;
		}
		at += part;
		W.done += part;
		W.pending += part;
	}
	if (close(out) && !rc)
		rc = walk_fail(errno, false, "close %s", rel);
	return rc;
}

/* the same two passes for a package: its files for sce_sys, its passcode when it needs one, the package. Then the copy is
 * looked at as the package was: what a mount will read of it before its first file is what was checked */
static int visit_package(void)
{
	char p[P * 2], rel[96];
	W.dirs += 2;
	if (W.copying) {
		snprintf(p, sizeof(p), "%s/sce_sys", W.dst);
		if (mkdir(p, 0755))
			return walk_fail(errno, false, "mkdir sce_sys");
	}
	int rc = 0;
	for (uint32_t i = 0; !rc && i < g_pkg.h.nmeta; i++) {
		snprintf(rel, sizeof(rel), "sce_sys/%s", g_pkg.m[i].name);
		rc = W.copying ? write_small(rel, 0644, NULL, i, g_pkg.m[i].size) : count_file(rel, g_pkg.m[i].size);
	}
	if (!rc && g_pkg.h.passcode)
		rc = W.copying ? write_small(TITLE_PASSCODE, 0600, g_pass, 0, PKGC_PASSCODE) : count_file(TITLE_PASSCODE, PKGC_PASSCODE);
	if (rc)
		return rc;
	if (!W.copying)
		return count_file(TITLE_PACKAGE, (unsigned long long)g_pkg.st.st_size);
	rc = copy_file(W.image, TITLE_PACKAGE, &g_pkg.st);
	if (rc)
		return rc;
	snprintf(p, sizeof(p), "%s/" TITLE_PACKAGE, W.dst);
	if (strstr(g_ctl, "flip=")) {
		const off_t at = strtoll(strstr(g_ctl, "flip=") + 5, NULL, 10);
		const int f = open(p, O_RDWR | O_CLOEXEC);
		char c;
		if (f < 0 || pread(f, &c, 1, at) != 1 || (c ^= 64, pwrite(f, &c, 1, at)) != 1)
			return walk_fail(errno, false, "flip");
		close(f);
	}
	if (ctl("no-look"))
		return 0;
	const int fd = open(p, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return walk_fail(errno, false, "open the copy");
	rc = pkg_start(&g_copied, fd, TITLE_PACKAGE);
	const bool same = !rc && g_copied.h.ready && !memcmp(g_copied.h.print, g_pkg.h.print, sizeof(g_pkg.h.print));
	pkg_stop(&g_copied);
	return rc == PKG_CANCELLED ? -2 : same ? 0 : walk_fail(EIO, false, "the copy is not the package that was checked");
}

/* where an installable file may be (4A): directly in a drive's top folder (its number) or in R/data/pkg (ST_CONSOLE);
 * else ST_NONE */
static int install_place(const char *file)
{
	char up[P], at[P], real[P];
	snprintf(up, sizeof(up), "%.*s", (int)(strrchr(file, '/') - file), file);
	for (int st = 0; st <= USB_DRIVES; st++) {
		if (st < USB_DRIVES)
			storage_dir(st, at);
		else
			snprintf(at, sizeof(at), "%s/data/pkg", g_root);
		if (realpath(at, real) && !strcmp(up, real))
			return st < USB_DRIVES ? st : ST_CONSOLE;
	}
	return ST_NONE;
}

/* An install's source pulled. Its reads fail before the kernel takes the device away (on the board 100 ms before, 2026-12-30),
 * and until then its folder still answers from memory. Linux 6.18.62: a buffered read, as exFAT's and FAT's are
 * (fs/exfat/file.c:704, fs/fat/file.c:205), gives EIO whatever the device said (mm/filemap.c:2469); ENODEV is a device
 * offline (block/blk-core.c:151), ENXIO one that is gone (block/bdev.c:1043). st_dev is the file system's device
 * (fs/stat.c:88), and /sys/dev/block/<major>:<minor> goes with it (del_gendisk, block/genhd.c:734 and 757; device_del,
 * drivers/base/core.c:3943), mounted or not. */
#define PULL_MS 2000
static char g_src_dev[P];                   /* that entry; "": not a drive's, or it has none (btrfs, tmpfs, overlay: major 0) */

static void source_device(const char *file)
{
	struct stat st;
	const char *v = strstr(g_ctl, "sys-block=");
	v = v ? v + 10 : "/sys/dev/block";
	if (stat(file, &st))
		return;
	snprintf(g_src_dev, sizeof(g_src_dev), "%.*s/%u:%u", (int)strcspn(v, ","), v, major(st.st_dev), minor(st.st_dev));
	if (access(g_src_dev, F_OK))
		g_src_dev[0] = 0;
}

/* a read of the source failed with e: is its device gone, or does it go now? */
static bool pulled(int e)
{
	if (!g_src_dev[0] || (e != EIO && e != ENODEV && e != ENXIO) || ctl("no-pull"))
		return false;
	for (const int64_t end = now_ms() + PULL_MS; !g_cancel; usleep(50000)) {
		const bool last = now_ms() >= end;
		if (access(g_src_dev, F_OK) && errno == ENOENT)
			return true;
		if (last)
			break;
	}
	return false;
}

/* a walk's failure as the last line */
static int walk_end(int rc)
{
	if (rc == -2 || g_cancel)
		return finish("cancelled");
	if (rc == -3)
		return finish("unsupported %s", W.bad);
	if (rc == -4)
		return finish("nested %s", W.bad);
	if (rc == -5) {
		if (!ctl("no-why"))
			say("why pkg-check: %s", W.what);
		return finish("damaged");
	}
	if (!W.err)                         /* nftw itself failed (a folder gone under it) */
		walk_fail(errno, true, "walk the title folder");
	/* a drive pulled: the read fails and the title's own executable is no longer there (a delete of
	 * a folder that may never have had one: the folder) */
	char eb[P + 16];
	if (W.image)
		snprintf(eb, sizeof(eb), "%s", W.image);
	else
		snprintf(eb, sizeof(eb), "%s%s%s", W.src, W.id[0] ? "/" : "", W.id[0] ? title_exe_name(W.src) : "");
	if (W.src_side && (access(eb, R_OK) || (W.image && pulled(W.err))))
		return finish("source-gone");
	if (g_cancel)                       /* during that wait */
		return finish("cancelled");
	if (W.err == ENOSPC)
		return finish("no-space %llu 0", W.total - W.done);
	return finish("io %d %s", W.err, W.what);
}

static int fsync_dir(const char *dir)
{
	const int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	const int r = fsync(fd);
	close(fd);
	return r;
}

static void title_id_of(const char *json, size_t len, char *id, size_t n, char *why, size_t wn);

/* the title's id from its param.json; "" and a reason on failure */
static void title_id(const char *folder, char *id, size_t n, char *why, size_t wn)
{
	id[0] = 0;
	g_param_ok = false;
	char p[P + 32];
	snprintf(p, sizeof(p), "%s/%s", folder, title_exe_name(folder));
	if (access(p, F_OK)) {
		snprintf(why, wn, "no eboot.bin");
		return;
	}
	snprintf(p, sizeof(p), "%s/sce_sys/param.json", folder);
	static char json[1 << 20];
	struct stat st;
	const int fd = open_file(p, &st, 0);
	if (fd < 0) {
		snprintf(why, wn, "sce_sys/param.json: %s", errno == EINVAL ? "not a regular file" : strerror(errno));
		return;
	}
	size_t len = 0;
	ssize_t got = st.st_size > (off_t)sizeof(json) ? -1 : 1;
	while (got > 0 && len < sizeof(json))
		if ((got = read(fd, json + len, sizeof(json) - len)) > 0)
			len += (size_t)got;
	close(fd);
	title_id_of(got < 0 ? NULL : json, len, id, n, why, wn);
}

/* the same from the bytes of a param.json (NULL: they could not be read) */
static void title_id_of(const char *json, size_t len, char *id, size_t n, char *why, size_t wn)
{
	id[0] = 0;
	g_param_ok = false;
	char err[128] = "over 1 MiB, or not readable";
	if (!json || param_parse(json, len, &g_param, err, sizeof(err))) {
		snprintf(why, wn, "sce_sys/param.json: %s", err);
		return;
	}
	g_param_ok = true;
	const size_t l = strlen(g_param.title_id);
	bool ok = l >= 1 && l < 64 && g_param.title_id[0] != '.';
	for (size_t i = 0; ok && i < l; i++) {
		const char c = g_param.title_id[i];
		ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
	}
	if (!ok) {
		snprintf(why, wn, "titleId not a plain name");
		return;
	}
	snprintf(id, n, "%s", g_param.title_id);
}

/* a package opened and looked at, and its title's id. 0: g_pkg.h says whether it can be installed; PKG_LOST, PKG_CANCELLED */
static int package_begin(int fd, const char *name, char *id, size_t n, char *why, size_t wn)
{
	int rc = pkg_start(&g_pkg, fd, name);
	if (rc || !g_pkg.h.ready) {
		if (rc == PKG_LOST)
			pkg_stop(&g_pkg);
		else if (!rc)
			snprintf(g_why, sizeof(g_why), "pkg-check: %s", g_pkg.h.why);
		return rc;
	}
	snprintf(why, wn, "no " TITLE_EXE);
	uint32_t i = 0;
	while (i < g_pkg.h.nmeta && strcmp(g_pkg.m[i].name, "param.json"))
		i++;
	if (!g_pkg.h.eboot)
		return 0;
	snprintf(why, wn, "sce_sys/param.json: %s", strerror(ENOENT));
	if (i == g_pkg.h.nmeta)
		return 0;
	const bool fits = g_pkg.m[i].size <= PKGC_ROOM;
	char no[256];
	if (fits && (rc = pkg_ask(&g_pkg, PKGC_META, i, 0, (uint32_t)g_pkg.m[i].size) ? pkg_answer(&g_pkg, no, sizeof(no)) : PKG_LOST) && rc != PKG_BAD)
		return rc;
	static char json[PKGC_ROOM];        /* parsed here, not in the memory pkg-check can still write to */
	if (fits)
		memcpy(json, g_room, (size_t)g_pkg.m[i].size);
	title_id_of(fits && !rc ? json : NULL, (size_t)g_pkg.m[i].size, id, n, why, wn);
	return 0;
}

/* a package that is not installed: the end, in the state contract's words */
static int package_refused(int rc, const char *real)
{
	static const char *const words[] = { "encrypted-store", "encrypted-image", "damaged", "incomplete-split", "unknown-format",
	                                     "update-not-supported", "add-on-not-supported" };
	if (rc)
		return finish("io 0 pkg-check stopped");
	for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++)
		if (!strcmp(g_pkg.h.verdict, words[i]))
			return finish("%s", words[i]);
	if (access(real, R_OK) || pulled(g_pkg.h.sys))
		return finish("source-gone");
	return g_cancel ? finish("cancelled") : finish("io %d read the package", (int)g_pkg.h.sys);
}

/* the source's folder and the one it is in, as they were before anything was checked, and held open until its
 * removal ends (the same place, above: only then is a FAT or exFAT inode number good). ext1's are let go
 * before its helper opens it, which unmounts the view (btrfs keeps its numbers). 0, or -1 with errno set */
static struct stat g_src, g_src_up;

static int source_pin(const char *real)
{
	char up[P];
	const char *name = strrchr(real, '/') + 1;
	snprintf(up, sizeof(up), "%.*s", (int)(name - 1 - real), real);
	const int a = hold(open_walk(up)), b = a < 0 ? -1 : hold(openat(a, name, DIR_FLAGS));
	if (b < 0 || fstat(a, &g_src_up) || fstat(b, &g_src))
		return -1;
	g_dir = (struct dir){ real, b };
	return 0;
}

/* the same inode as the one checked (ext1: seen through another mount, so not its device number) */
static bool as_checked(const struct stat *now, const struct stat *then, int st)
{
	return ctl("follow") || (then->st_ino && now->st_ino == then->st_ino &&
	                         (st == ST_EXT1 || now->st_dev == then->st_dev));
}

/* a title folder deleted (the source of a move, or "delete"): renamed aside, then removed, both by the
 * descriptors of the folders checked. Aside: ".copy-<token>.del", its record made first, in the top
 * folder of a drive or of ext1 (the same file system, where a sweep looks whatever the title's depth),
 * beside the title on console storage. A delete's links in R/user/app go after the rename, so a failed one
 * leaves the title in the library; a power loss between the two is the next sweep's (sweep_aside).
 * mv: a move, whose copy stands on mv->to under the name mv->id. Its record says so, and a sweep takes the
 * source only with that copy whole (sweep_moved); its links go last, so a source put back is still in the
 * library. mv->link (onto ext1, step 2b of sdk/PROPOSAL-title-copy.md Amendment 2): R/user/app/<id>
 * pointed at the SSD's copy before anything is deleted, so a title never leaves /user/app. A
 * source on a drive: the link pointed first (links_drop then spares it: it says something else).
 * A source on console storage is R/user/app/<id> itself (a move from R/data is
 * refused in main, so none comes here with a link): renamed aside first (the name now
 * absent), the link made, and on a failure the folder renamed back. A failed link ends
 * "io <errno> link user/app/<id> (the source kept)" with the source in place */
struct moved {
	int to;
	const char *id;
	bool link;
};

static int delete_title(const char *real, int st, unsigned long long total, unsigned long long files,
                        const struct moved *mv)
{
	char type[32];
	fs_type(st, type, sizeof(type));
	if (st >= 0 && is_ntfs(type))
		return finish("read-only %s", type);
	char dir[P], top[P], aside[P], token[TOKEN + 1], why[P * 2], text[P + 160];
	const char *link_id = mv && mv->link ? mv->id : NULL;
	links_load(g_dir);
	/* the record's path: on a drive as the library's link spells it, so that a sweep finds that link */
	const char *path = st >= 0 && st < USB_DRIVES && g_link_real[0] ? g_link_real : real;
	if (mv) {
		char view[P], rv[P];
		storage_dir(st, view);
		const size_t n = realpath(view, rv) ? strlen(rv) : 0;
		if (!n || !reg_under(path, rv))
			path = real;
		if (!n || !reg_under(path, rv))
			return finish("io %d %s is not below %s (the source kept)", EXDEV, real, view);
		snprintf(text, sizeof(text), "%s %s %llu %llu %zu %s", rec_storage(mv->to), mv->id, files, total, n, path);
	} else {
		snprintf(text, sizeof(text), "%s", path);
	}
	/* on ext1 the same folder through its writable path (the view resolved before it opens) */
	if (st == ST_EXT1) {
		ext1_writable(real, dir, sizeof(dir));
		let_go();
	} else {
		snprintf(dir, sizeof(dir), "%s", real);
	}
	if (open_drive(st))
		return 1;
	char *name = strrchr(dir, '/');
	*name++ = 0;
	if (ctl("stop-aside"))
		raise(SIGSTOP);
	write_dir(st, top);
	const int from = hold(open_walk(dir));
	/* nothing opened after a failure: errno is that failure's */
	const int to = from < 0 || st == ST_CONSOLE || ctl("aside-beside") ? from : hold(open_real(top));
	struct stat up, now;
	if (from < 0 || to < 0 || fstat(from, &up) || fstatat(from, name, &now, AT_SYMLINK_NOFOLLOW))
		return finish("io %d open %s", errno, name);
	if (!as_checked(&up, &g_src_up, st) || !as_checked(&now, &g_src, st) || !S_ISDIR(now.st_mode))
		return finish("io %d %s is not the folder that was checked", ESTALE, name);
	say("state deleting");
	gone_start(files);
	if (link_id && st != ST_CONSOLE && point_app_link(link_id, why, sizeof(why))) {
		const int e = errno;
		fprintf(stderr, "ariel_copy: the link user/app/%s not pointed at ext1: %s\n", link_id, why);
		return finish("io %d link user/app/%s (the source kept)", e, link_id);
	}
	/* the console's own name is the link's: other links to it then resolve to the SSD's copy */
	const bool links = !(link_id && st == ST_CONSOLE);
	if (rec_make(mv ? "move" : "del", st, text, token)) {
		/* a full console storage is what a delete is for: it goes on, and only an interrupted one
		 * would leave a folder no sweep takes. A move without its record could lose the title */
		if (mv)
			return finish("io %d record %s (the source kept)", errno, name);
		if (errno != ENOSPC)
			return finish("io %d record %s", errno, name);
		fprintf(stderr, "ariel_copy: no record of %s: %s\n", name, strerror(ENOSPC));
	}
	snprintf(aside, sizeof(aside), STAGE "%s.del", ctl("aside-name") ? name : token);
	if (links && ctl("links-first"))
		links_drop();
	if (renameat(from, name, to, aside)) {
		const int e = errno;
		rec_drop(token);
		return finish("io %d rename %s aside", e, name);
	}
	if (fstatat(to, aside, &now, AT_SYMLINK_NOFOLLOW) || !as_checked(&now, &g_src, st)) {
		rec_drop(token);            /* swapped in between: not ours to remove, whatever happens next */
		renameat(to, aside, from, name);
		return finish("io %d %s is not the folder that was checked", ESTALE, name);
	}
	if (ctl("kill-aside"))
		raise(SIGKILL);
	if (fsync(to) || fsync(from))
		return finish("io %d fsync %s aside", errno, name);
	if (link_id && st == ST_CONSOLE && point_app_link(link_id, why, sizeof(why))) {
		const int e = errno;
		fprintf(stderr, "ariel_copy: the link user/app/%s not pointed at ext1: %s\n", link_id, why);
		if (renameat(to, aside, from, name))    /* the record stays: the next sweep puts it back */
			return finish("io %d rename %s back", errno, name);
		fsync(from);
		rec_drop(token);
		return finish("io %d link user/app/%s (the source kept)", e, link_id);
	}
	if (links && !mv)
		links_drop();
	const int rm = rm_at(to, aside, now.st_ino), rm_errno = errno;
	gone_end(!rm);
	if (rm)
		return finish("io %d remove %s", rm_errno, name);
	if (links && mv)
		links_drop();
	if (!fsync(to))
		rec_drop(token);
	return finish("ok %llu %llu", total, files);
}

/* ---- a package's file deleted (the program's comment, "delete-package") ---- */

/* the source a file is in and one of whose files it is, by the path's text: ST_CONSOLE, a drive, or ST_NONE. The names are those of
 * launcher/pkg_list.h pkg_named. root: as it was given, the launcher's paths begin with that one */
static int package_source(const char *file, const char *root)
{
	const char *const name = strrchr(file, '/'), *const dot = strrchr(file, '.');
	if (!name || name[1] == '.' || !dot || dot < name || (strcasecmp(dot, ".pkg") && strcasecmp(dot, ".exfat")))
		return ST_NONE;
	for (int k = 0; k < 2; k++) {
		const char *const r = k ? g_root : root;
		size_t l = strlen(r);
		while (l && r[l - 1] == '/')
			l--;
		const char *const s = file + l;
		if (strncmp(file, r, l) || name - s != 9)       /* both folders' length: nothing below them */
			continue;
		if (!strncmp(s, "/data/pkg", 9))
			return ST_CONSOLE;
		if (!strncmp(s, "/mnt/usb", 8) && s[8] >= '0' && s[8] < '0' + USB_DRIVES)
			return s[8] - '0';
	}
	return ST_NONE;
}

/* that source's folder, itself no link */
static int source_open(int st)
{
	char up[P], name[8] = "pkg";
	snprintf(up, sizeof(up), "%s/%s", g_root, st == ST_CONSOLE ? "data" : "mnt");
	if (st != ST_CONSOLE)
		snprintf(name, sizeof(name), "usb%d", st);
	const int at = open_real(up), fd = at < 0 ? -1 : openat(at, name, DIR_FLAGS), e = errno;
	if (at >= 0)
		close(at);
	errno = e;
	return fd;
}

/* the descriptor is on the mount --is names */
static bool is_mount(int fd)
{
	struct statx x;
	return ctl("any-is") || (place_id(fd, &x) && x.stx_mnt_id == g_is.mnt);
}

/* the source is still that one, whatever is held */
static bool source_there(int st)
{
	const int fd = source_open(st);
	const bool there = fd >= 0 && is_mount(fd);
	if (fd >= 0)
		close(fd);
	return there;
}

static bool is_file(const struct stat *st)
{
	return ctl("any-is") || ((!g_is.ino || st->st_ino == g_is.ino) && (unsigned long long)st->st_size == g_is.size &&
	                         st->st_mtim.tv_sec == g_is.s && (unsigned long)st->st_mtim.tv_nsec == g_is.ns);
}

/* the drive's device takes no writes (BLKROGET, include/uapi/linux/fs.h), as launcher/pkg_place.h asks it */
static bool device_locked(int st)
{
	char dir[P], rd[P], dev[P] = "";
	int ro = 0;
	storage_dir(st, dir);
	FILE *m = realpath(dir, rd) ? setmntent("/proc/self/mounts", "r") : NULL;
	for (const struct mntent *e; m && (e = getmntent(m));)
		if (!strcmp(e->mnt_dir, rd))
			snprintf(dev, sizeof(dev), "%s", e->mnt_fsname);
	if (m)
		endmntent(m);
	const int fd = dev[0] == '/' ? open(dev, O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
	if (fd >= 0 && ioctl(fd, BLKROGET, &ro))
		ro = 0;                     /* not a device */
	if (fd >= 0)
		close(fd);
	return ro || ctl("ro-device");
}

/* an install's file, open: is it the one --is names? NULL, or the end's word */
static const char *not_asked(int fd)
{
	struct stat st;
	if (!g_is.mnt)
		return NULL;
	if (!is_mount(fd))
		return "source-gone";
	return fstat(fd, &st) || !is_file(&st) ? "changed" : NULL;
}

static int delete_package(const char *file, int st)
{
	const char *const name = strrchr(file, '/') + 1;
	char lock[P + 32], type[32];
	struct stat was, now;
	say("ariel-copy 1 delete-package - %s", file);
	snprintf(lock, sizeof(lock), "%s/.copy.lock", g_app);
	const int lfd = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
	if (lfd < 0)
		return finish("io %d %s", errno, lock);
	if (flock(lfd, LOCK_EX | LOCK_NB))
		return finish("busy");
	fs_type(st, type, sizeof(type));
	if (st != ST_CONSOLE && (is_ntfs(type) || device_locked(st)) && !ctl("any-type"))
		return finish("read-only %s", type);
	const int dir = hold(source_open(st));
	if (dir < 0 && errno != ENOENT && errno != ENOTDIR && errno != ELOOP)
		return finish("io %d open the folder of %s", errno, name);
	if (dir < 0 || !is_mount(dir))
		return finish("source-gone");
	const int fd = hold(openat(dir, name, O_PATH | O_NOFOLLOW | O_CLOEXEC));
	if (fd < 0 || fstat(fd, &was))
		return errno == ENOENT ? finish("changed") : finish("io %d open %s", errno, name);
	if (!S_ISREG(was.st_mode) && !ctl("any-kind"))
		return finish("changed");
	if (!is_file(&was) || !is_mount(fd))
		return finish("changed");
	say("total %llu 1", (unsigned long long)was.st_size);
	snprintf(g_img_at, sizeof(g_img_at), "%s/mnt/sandbox/pfsmnt/" INSTALL_NAME "-app0", g_root);
	if (access(g_img_at, F_OK) || ctl("keep-image"))
		g_img_at[0] = 0;
	image_down();                       /* a killed install's: it may be this file */
	if (st != ST_CONSOLE && open_drive(st))
		return 1;
	if (ctl("stop-open"))
		raise(SIGSTOP);
	if (ctl("kill-open"))
		raise(SIGKILL);
	if (g_cancel)
		return finish("cancelled");
	if (!source_there(st))
		return finish("source-gone");
	if (fstatat(dir, name, &now, AT_SYMLINK_NOFOLLOW))
		return errno == ENOENT ? finish("changed") : finish("io %d look at %s", errno, name);
	if (!ctl("any-is") && (!same_inode(&now, &was) || !is_file(&now)))
		return finish("changed");
	say("state deleting");
	if (unlinkat(dir, name, 0)) {
		const int e = errno;
		return source_there(st) ? finish("io %d remove %s", e, name) : finish("source-gone");
	}
	if (ctl("kill-gone"))
		raise(SIGKILL);
	if (ctl("fail-gone") ? (errno = EIO, 1) : fsync(dir))
		return finish("io %d fsync the folder of %s", errno, name);
	say("state closing");
	return finish("ok %llu 1", (unsigned long long)was.st_size);
}

#define USAGE "copy|move <title folder> console|usb<N>|ext1, install <image or package file> console|usb<N>|ext1, delete|nested <title folder>, --is <file> delete-package <file>, sweep"

static int usage(const char *why)
{
	say("ariel-copy 1 - - -");
	say("end usage %s", why);
	return 2;
}

int main(int argc, char **argv)
{
	const char *root = getenv("ARIEL_ROOT");
	g_ctl = getenv("ARIEL_COPY_CTL") ? getenv("ARIEL_COPY_CTL") : "";
	if (strstr(g_ctl, "sync-every="))
		g_flush = strtoull(strstr(g_ctl, "sync-every=") + 11, NULL, 10) << 10;
	if (!g_flush)
		g_flush = 1;
	int a = 1;
	for (; a + 1 < argc && !strncmp(argv[a], "--", 2); a += 2) {
		unsigned with;
		int used = 0;
		if (!strcmp(argv[a], "--root"))
			root = argv[a + 1];
		else if (!strcmp(argv[a], "--usb-write"))
			g_usbw = argv[a + 1];
		else if (!strcmp(argv[a], "--ext1-write"))
			g_ext1w = argv[a + 1];
		else if (!strcmp(argv[a], "--image-mount"))
			g_imgm = argv[a + 1];
		else if (!strcmp(argv[a], "--pkg-check"))
			g_pkgc = argv[a + 1];
		else if (!strcmp(argv[a], "--passcode"))
			g_pass = argv[a + 1];
		else if (!strcmp(argv[a], "--with-nested") && reg_u32(argv[a + 1], 0, 1000000, &with))
			g_with_nested = with;
		else if (!strcmp(argv[a], "--at") && sscanf(argv[a + 1], "%llu:%llu%n", &g_at_mnt, &g_at_ino, &used) == 2 &&
		         g_at_mnt && !argv[a + 1][used])
			continue;
		else if (!strcmp(argv[a], "--to") && sscanf(argv[a + 1], "%llu:%llu%n", &g_to_mnt, &g_to_fs, &used) == 2 &&
		         (g_to_mnt || g_to_fs) && !argv[a + 1][used])
			continue;
		else if (!strcmp(argv[a], "--is") &&
		         sscanf(argv[a + 1], "%llu:%llu:%llu:%lld.%lu%n", &g_is.mnt, &g_is.ino, &g_is.size, &g_is.s, &g_is.ns, &used) == 5 &&
		         g_is.mnt && !argv[a + 1][used])
			continue;
		else
			return usage("unknown option");
	}
	if (a >= argc)
		return usage(USAGE);
	const char *op = argv[a++];
	/* "nested" is a delete's checks and its walk, with nothing done */
	const bool copy = !strcmp(op, "copy"), move = !strcmp(op, "move"), list = !strcmp(op, "nested"),
	           del = list || !strcmp(op, "delete"), sweep = !strcmp(op, "sweep"),
	           inst = !strcmp(op, "install"), file = !strcmp(op, "delete-package");
	if (!(copy || move || del || sweep || inst || file) || argc - a != (sweep ? 0 : del || file ? 1 : 2))
		return usage(USAGE);
	if (!root || !root[0])
		root = "/";
	if (!realpath(root, g_root))
		return usage("the root does not exist");
	if (!strcmp(g_root, "/"))
		g_root[0] = 0;
	/* every path built below is the root or the title folder plus a name: bounded here, so none
	 * is ever cut short (a cut path given to a removal would name another folder); the root by
	 * launcher/register.h's own limit */
	if (strlen(g_root) >= REG_PATH || (!sweep && strlen(argv[a]) > 2048))
		return usage("a path too long");
	snprintf(g_app, sizeof(g_app), "%s/user/app", g_root);

	struct sigaction sa = { .sa_handler = on_signal };
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	/* the source and its id, for the first line */
	char real[P] = "", id[64] = "", why[256] = "";
	int from = ST_NONE, to = ST_NONE;
	bool direct = false;
	int pinned = 0;                     /* why the source is not a folder to work on */
	int lfd = -1, img = 0;
	char lock[P + 32];
	snprintf(lock, sizeof(lock), "%s/.copy.lock", g_app);
	if (inst && g_at_mnt)
		return usage("--at names a title's folder, not an image");
	if (!inst && (g_to_mnt || g_to_fs))
		return usage("--to is install's");
	bool form = !g_pass || (inst && strlen(g_pass) == PKGC_PASSCODE);
	for (const char *c = g_pass; form && c && *c; c++)
		form = (unsigned char)*c < 0x80;
	if (!form)
		return usage("--passcode is install's: 32 ASCII characters");
	if ((g_is.mnt && !file && !inst) || (file && (!g_is.mnt || g_at_mnt || g_with_nested >= 0)))
		return usage("--is is install's and delete-package's, which needs it and no other of its kind");
	if (file) {
		const int st = package_source(argv[a], root);
		return st == ST_NONE ? usage("not a .pkg or .exfat file of a drive's top folder or of /data/pkg") : delete_package(argv[a], st);
	}
	int pkg = 0, pkg_rc = 0;
	if (inst) {
		/* the lock first: the id is in the image, and its mount is one for every run */
		const bool there = realpath(argv[a], real);
		const int e = errno, at = there ? install_place(real) : ST_NONE;
		const bool here = at != ST_NONE;
		if (at >= 0)
			source_device(real);
		const bool held = here && ((lfd = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600)) < 0 || flock(lfd, LOCK_EX | LOCK_NB));
		const int le = errno;
		const int fd = here && !held ? open(real, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY) : -1;
		struct stat fst;
		const char *other = fd >= 0 ? not_asked(fd) : NULL;
		g_why_wait = true;
		if (other)
			close(fd);
		else if (fd >= 0 && !fstat(fd, &fst) && S_ISREG(fst.st_mode) && (pkg = is_package(fd, strrchr(real, '/') + 1)) > 0) {
			pkg_rc = package_begin(fd, strrchr(real, '/') + 1, id, sizeof(id), why, sizeof(why));
		} else if (fd >= 0) {
			close(fd);
			pkg = 0;                    /* one that cannot be read: image-mount says how */
		}
		if (pkg || other)
			;
		else if (here && !held && !(img = image_up(real)) && g_is.mnt && !ctl("one-is") && (lstat(real, &fst) || !is_file(&fst)))
			other = "changed";
		else if (here && !held && !img && !strcmp(title_exe_name(g_img_at), TITLE_EXE))
			title_id(g_img_at, id, sizeof(id), why, sizeof(why));
		else if (!img)                      /* an image in the image is no title */
			snprintf(why, sizeof(why), "no " TITLE_EXE);
		g_why_wait = false;
		say("ariel-copy 1 install %s %s", id[0] ? id : "-", there ? real : argv[a]);
		if (g_why[0] && !ctl("no-why"))
			say("why %s", g_why);
		if (g_cancel)
			return finish("cancelled");
		if (!there && e == ENOENT && g_is.mnt) {
			const int st = package_source(argv[a], root);
			return finish(st != ST_NONE && source_there(st) ? "changed" : "source-gone");
		}
		if (!there)
			return e == ENOENT ? finish("source-gone") : finish("io %d %s", e, argv[a]);
		if (!here)
			return finish("outside");
		if (held)
			return lfd < 0 ? finish("io %d %s", le, lock) : finish("busy");
		if (other)
			return finish("%s", other);
		if (pkg && (pkg_rc || !g_pkg.h.ready))
			return package_refused(pkg_rc, real);
		if (g_pass && !pkg)
			return finish("usage --passcode is for a package");
		if (img)
			return img == 2 ? finish("unknown-format") : img == 3 ? finish("damaged") :
			                  finish("io 0 image-mount: exit %d", img);
		if (!id[0])
			return finish("not-a-title %s", why);
		if (strlen(id) > 32)                /* image-mount's names, when the title starts */
			return finish("not-a-title titleId longer than 32");
	} else if (!sweep) {
		if (!realpath(argv[a], real)) {
			say("ariel-copy 1 %s - %s", op, argv[a]);
			say("end not-a-title %s", strerror(errno));
			return 1;
		}
		if (source_pin(real))               /* before anything is checked */
			pinned = errno;
		else
			from = storage_of(g_dir, &direct);
		title_id(real, id, sizeof(id), why, sizeof(why));
	}
	if (!inst)
		say("ariel-copy 1 %s %s %s", op, id[0] ? id : "-", sweep ? "-" : real);
	if (pinned)
		return finish("not-a-title %s", strerror(pinned));
	if (!sweep && !inst && !at_same(g_dir.fd))
		return finish("changed");
	int place = AT_NONE;                /* a title's place, where a delete needs no readable titleId */
	int linked = 0;                     /* a link in R/user/app leads to it: a title, wherever it stands */
	if (del || move || sweep || ctl("copy-data"))
		places_load();
	char held[P];
	if ((del || move) && !ctl("no-link-place")) {
		if ((linked = app_link(g_dir, false, held)) < 0)
			return finish("io %d follow the links in user/app", errno);
		const int fixed = linked ? fixed_folder(g_dir) : 0;
		if (fixed)
			return fixed < 0 ? finish("io %d compare the folder with the storages", errno) :
			                   finish("%s %s", held_word[HELD_SYSTEM], real);
	}
	if (del || ctl("copy-data")) {
		char data[P], to_real[P];
		place = in_place(g_dir);
		if (from == ST_CONSOLE && direct && strrchr(real, '/')[1] != '.')
			place = AT_ONE;
		/* under R/data: a delete only (a copy or a move stays "outside") */
		snprintf(data, sizeof(data), "%s/data", g_root);
		if (from == ST_NONE && (place || linked) && realpath(data, to_real) && levels_path(g_dir, to_real) > 0)
			from = ST_CONSOLE;
		direct |= from == ST_CONSOLE && (place || linked);
	}
	const bool out = from == ST_NONE || (from == ST_CONSOLE && !direct);
	if (del && out)
		return finish("outside");
	/* a move's source is deleted too, so what stops a delete stops it */
	const int h = del || (move && !out) ? holds(g_dir, linked, held) : 0;
	if (h < 0)
		return finish("io %d compare the folder with the roots and the links in user/app", errno);
	if (h && !(h == HELD_ROOT && (list || g_with_nested >= 0)))
		return finish("%s %s", held_word[h], held);
	if (h && list)
		say("root %s", held);
	if (!sweep && !inst && !id[0] && (move || (!place && !linked) || ctl("need-param")))
		return finish("not-a-title %s", why);
	if (del && !id[0] && !linked && !title_evidence(real, place))
		return finish("not-a-title no %s, no link in user/app",
		              place == AT_ONE ? "eboot.bin, no sce_sys" : "eboot.bin and sce_sys");
	if (!sweep && !inst && out)
		return finish("outside");
	if (copy || move || inst) {
		const char *t = argv[a + 1];
		if (!strcmp(t, "console"))
			to = ST_CONSOLE;
		else if (!strncmp(t, "usb", 3) && t[3] >= '0' && t[3] < '0' + USB_DRIVES && !t[4])
			to = t[3] - '0';
		else if (!strcmp(t, "ext1"))
			to = ST_EXT1;
		else
			return finish("usage the target is console, usb<N> or ext1");
		if (to == from)                     /* an install's from is none: it may be installed where it is */
			return finish("same-storage");
	}

	/* one at a time */
	if (!inst)
		lfd = list ? -1 : open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
	if (lfd < 0 && !list)
		return finish("io %d %s", errno, lock);
	if (!list && !inst && flock(lfd, LOCK_EX | LOCK_NB))
		return finish("busy");

	recs_load();
	if (sweep) {
		say("state sweeping");
		/* one that cannot be removed does not stop the others: the end names the first */
		for (int st = ST_CONSOLE; st <= ST_EXT1 && !(g_fail[0] && ctl("stop-on-fail")); st++) {
			char type[32], begin[64];
			fs_type(st, type, sizeof(type));
			if (st >= 0 && is_ntfs(type))
				continue;
			const int seen = sweep_storage(st, true);
			if (!seen && st != ST_CONSOLE)
				continue;
			if (try_drive(st, begin, sizeof(begin))) {
				if (!g_fail[0])
					snprintf(g_fail, sizeof(g_fail), "%s", begin);
				continue;
			}
			sweep_storage(st, false);
			if (g_open_drive != ST_NONE) {
				drive_sync(g_open_drive);
				usb_write(g_open_drive, "end");
				g_open_drive = ST_NONE;
			}
		}
		recs_waiting();
		if (g_fail[0])
			return finish("%s", g_fail);
		return finish("ok 0 0");
	}

	W.src = inst ? g_img_at : real;
	W.image = inst ? real : NULL;
	W.as = g_pkg.pid ? TITLE_PACKAGE : TITLE_IMAGE;
	W.id = id;
	W.del = del;
	W.list = list;
	W.src_len = strlen(W.src);
	int rc = 0;
	/* what stops a removal, before any storage is opened */
	if ((del || move) && !ctl("skip-mounts")) {
		char at[P];
		const int m = mount_inside(g_dir, at);
		if (m)
			return m < 0 ? finish("io %d the mounts", errno) : finish("unsupported %s", at);
	}
	if ((del || move) && (rc = nftw(real, visit_nested, 32, FTW_PHYS | FTW_MOUNT)))
		return walk_end(rc);
	if (list)
		return finish("ok %ld %ld", W.nested < NESTED_MAX ? W.nested : NESTED_MAX, W.nested);

	/* the source's sizes */
	char tdir[P] = "", type[32] = "?";
	struct statvfs vfs = { .f_frsize = 4096 };
	if (copy || move || inst) {
		write_dir(to, tdir);
		fs_type(to, type, sizeof(type));
		if (to != ST_EXT1 && target_open(tdir))
			return 1;
		if (to >= 0 && is_ntfs(type))
			return finish("read-only %s", type);
		/* ext1's folder to write exists only once its helper opened it: opened here, before
		 * its free space is read; every refusal below closes it again (finish) */
		if (to == ST_EXT1 && (open_drive(to) || target_open(tdir)))
			return 1;
		if (fstatvfs(g_to, &vfs))
			return finish("io %d %s", errno, tdir);
	}
	W.block = vfs.f_frsize ? vfs.f_frsize : 4096;
	rc = g_pkg.pid ? visit_package() : inst ? visit_image() : nftw(real, visit, 32, FTW_PHYS | FTW_MOUNT);
	if (rc)
		return walk_end(rc);
	say("total %llu %llu", W.total, W.files);
	if (g_pkg.pid)
		say("blocks %u %u", g_pkg.h.image_blocks, g_pkg.h.unchecked);
	if (del)
		return delete_title(real, from, W.total, W.files, NULL);

	if (is_fat(type) && W.largest > FAT_MAX)
		return finish("too-large-for-fat32 %s", W.largest_file);
	const unsigned long long need = W.need + (W.dirs + 2) * W.block; /* the staging folder, its mark */
	unsigned long long avail = (unsigned long long)vfs.f_bavail * vfs.f_frsize;
	if (strstr(g_ctl, "free="))
		avail = strtoull(strstr(g_ctl, "free=") + 5, NULL, 10);
	if (need > avail)
		return finish("no-space %llu %llu", need, avail);

	/* the target name */
	char final[P * 2], stage_name[80];
	snprintf(final, sizeof(final), "%s/%s", tdir, id);
	snprintf(stage_name, sizeof(stage_name), STAGE "%s", id);
	struct stat fst;
	const bool taken = !fstatat(g_to, id, &fst, AT_SYMLINK_NOFOLLOW);
	const bool link = taken && S_ISLNK(fst.st_mode) && to == ST_CONSOLE;
	if (taken && !link)
		return finish("exists %s", final);

	if (open_drive(to))
		return 1;
	if (target_gone())
		return finish("target-gone");
	if (sweep_top(to, tdir, stage_name, false) < 0)
		return finish("%s", g_fail);
	if (stage_make(to, tdir, id)) {
		if (errno != ENOSPC)
			return finish("io %d mkdir %s", errno, stage_name);
		/* the record's place is console storage, whatever the target: the third field says so */
		if (g_rec_full)
			return finish("no-space %lu 0 console", statvfs(g_app, &vfs) ? 4096ul : (unsigned long)vfs.f_frsize);
		return finish("no-space %llu 0", need);
	}
	snprintf(stage_name, sizeof(stage_name), "%s", g_stage_name);
	snprintf(g_stage, sizeof(g_stage), "%s/%s", tdir, stage_name);
	g_sfd = openat(g_top, g_stage_name, DIR_FLAGS);
	if (g_sfd < 0)
		return finish("io %d open %s", errno, stage_name);
	snprintf(W.dst, sizeof(W.dst), "/proc/self/fd/%d", g_sfd);     /* open until the swap */
	_Static_assert(CHUNK == PKGC_ROOM, "a piece of the copy: the memory shared with pkg-check");
	W.buf = g_pkg.pid ? g_room : malloc(CHUNK);
	if (!W.buf)
		return finish("io %d memory", ENOMEM);
	say("state copying");
	W.copying = true;
	W.last = now_ms();
	rc = g_pkg.pid ? visit_package() : inst ? visit_image() : nftw(real, visit, 32, FTW_PHYS | FTW_MOUNT);
	if (rc)
		return walk_end(rc);
	say("progress %llu %llu -", W.done, W.total);

	say("state syncing");
	if (!ctl("no-verify") && target_sync())
		return finish("io %d sync", errno);
	/* a drive (FAT, exFAT): their syncfs ends in sync_blockdev with no device cache flush (no
	 * sync_fs: fs/sync.c:30-71, Linux 6.18.62), so one fsync of the staging folder asks for it: a
	 * directory's fsync is fat_file_fsync (fs/fat/dir.c:903) / exfat_file_fsync
	 * (fs/exfat/dir.c:300), each ending in blkdev_issue_flush (fs/fat/file.c:199,
	 * fs/exfat/file.c:587). Before the swap, so a move never deletes its source ahead of it
	 * (sdk/PROPOSAL-title-copy.md Amendment 1, "What does not change") */
	if (to >= 0 && to < USB_DRIVES && !ctl("no-verify")) {
		if (ctl("fail-fsync") ? (errno = EIO, 1) : fsync(g_sfd))
			return finish("io %d fsync", errno);
		g_fsyncs++;
	}
	if (g_cancel)
		return finish("cancelled");

	if (target_gone())
		return finish("target-gone");
	say("state swapping");
	if (link && !ctl("keep-link") && unlinkat(g_to, id, 0))
		return finish("io %d unlink the link %s", errno, id);
	if (renameat(g_top, g_stage_name, g_to, id))
		return finish("io %d rename %s to %s", errno, stage_name, id);
	if (ctl("kill-swapped"))
		raise(SIGKILL);
	g_stage[0] = 0;                     /* from here the copy stands */
	close(g_sfd);
	g_sfd = -1;
	/* the rename's directory entries made durable (on FAT the only flush of them). A move stops
	 * here when it fails: the copy stands under its final name, the source is not deleted (a
	 * power loss could leave only the staging folder, which the sweep removes). A plain copy keeps
	 * its source whatever happens, so at worst the copy is lost, never the title: its result is
	 * not judged */
	const int dsync = ctl("fail-dirsync") ? (errno = EIO, -1) : fsync(g_to), derr = errno;
	if (inst && !dsync)
		say("state closing");
	stage_done(true);
	if (dsync && move)
		return finish("io %d fsync %s (the source kept)", derr, tdir);
	/* step 2b for a copy: done by finish once the end is ok (a failure said on stderr only); for
	 * a move by delete_title, before the source goes (ctl "link-after-delete", the tests' control,
	 * restores the old order: delete, then finish's link) */
	const bool late = ctl("link-after-delete");
	if (to == ST_EXT1 && (!move || late))
		snprintf(g_link_id, sizeof(g_link_id), "%s", id);

	if (!move)
		return finish("ok %llu %llu", W.total, W.files);
	/* the target's drive closed (read only again) before the source goes */
	target_close();
	if (g_open_drive != ST_NONE) {
		drive_sync(g_open_drive);
		const bool ext1 = g_open_drive == ST_EXT1;
		const int r = usb_write(g_open_drive, "end");
		g_open_drive = ST_NONE;
		if (r)
			return finish("io 0 %s end: exit %d (the source kept)", ext1 ? "ext1-write" : "usb-write", r);
	}
	const struct moved mv = { to, id, to == ST_EXT1 && !late && !ctl("no-app-link") };
	return delete_title(real, from, W.total, W.files, &mv);
}
