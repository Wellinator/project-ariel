# The launcher's scan scheduler (`shell/launcher/register.h`): clean-room specification

Status: written 2026-12-22 on `cr-lot5`, step 1 of the clean-room rewrite
(`research/clean-room/README.md`) of what the audit of 2026-12-22 found derived from ShadowMountPlus
(GPL-3.0): the scheduler (`reg_sched_*`), the file's header comment, and `shell/reg_sched_test.c`.
**The file belongs to the UI track**, which runs the cut and writes the code when it takes this. This
file is the implementer's whole input. It holds facts only.

## 0. Rules for the implementer

- Run the cut first, once, from the repository root, **without opening the script**: `bash
  research/clean-room/cuts/lot5.sh register`. It touches the two files here and nothing else, prints
  file names and counts, and refuses (exit 1, nothing changed) when a block changed since this spec.
  Tried on a copy 2026-12-22: exit 0, a second run refused.
- Read: this file; `research/clean-room/README.md`; what remains of `register.h`;
  `shell/launcher/usb_reg.h`, `usb_state.h`, `launcher.c` (its uses); `shell/usb_state_test.c`,
  `usb_reg_test.c`, `reg_usb_test.c`, `register_test.sh`; `shell/Makefile`; `inotify(7)`.
- Do **not** read: ShadowMountPlus; `private/references/`; `private/license-audit*`; the removed code
  in any form (`git log -p`, `git show`, `git blame`, `git diff` across the cut, an old checkout,
  another worktree's copy); the tables of `sdk/PROPOSAL-homebrew-install.md` that walk through its
  source. The approved rules of that proposal are restated here.
- **Choose a structure of your own on purpose** (README, "Lessons").
- "SMP" is ShadowMountPlus at `3530d8d`, the program that does this on a jailbroken console (rank 4 for
  what a store or its user sees there). The rules were approved as options A1 and A2 on 2026-11-18.

## 1. The cut

| File | What goes | Lines |
|---|---|---|
| `shell/launcher/register.h` | the header comment (2-44); the scheduler with its comment, constants, type and functions (465-561) | 140 of 742 |
| `shell/reg_sched_test.c` | everything but the licence line | 267 of 268 |

Kept: the configuration, the scans, the lost-source rule, the folder watches (`reg_watch_*`) and
`reg_live_*`. They were compared: the watches are built on inotify with a table of Ariel's own, and
SMP's are kqueue descriptors in a tree. One kept branch, in `reg_watch_drain`, handles the parent of a
missing root and its comment names an SMP function: the effect is the same, the code is not. Reword
that comment.

## 2. The rules

A **root** is one of the configured scan folders. A **change** is anything the watches report in a
root. Times are `CLOCK_MONOTONIC` nanoseconds passed in by the caller; the scheduler never reads a
clock. `wait_s` (default 10) and `interval_s` (default 15) come from `struct reg_cfg`.

1. A change makes its root due `wait_s` seconds later. Another change before that puts it off: `wait_s`
   after the latest one. This lets a store finish writing before the folder is read.
2. A change marked *immediate* (the root's own folder removed or moved; a drive newly mounted) makes
   the root due at once. It never postpones a root due earlier. An ordinary change after it puts the
   root off again (rule 1).
3. A root that is due is scanned alone, **also while a title runs**: this is how an app a store
   installs appears without closing the store.
4. After a root's scan it is quiet, unless the scan found a folder still changing: then it is due again
   `wait_s` after the scan.
5. All roots are scanned (a **full** scan) every `interval_s`, counted from the end of the last one, or
   from the start.
6. While a title runs, on the screen or kept behind Home, full scans are suspended. When it ends one is
   due at once, whatever time had passed.
7. A full scan covers every root, so it clears all pending changes. If it found a folder still
   changing, the next is due after `wait_s` when that is sooner than `interval_s`.
8. When several things are due, the full scan comes first, then the root due for the longest time.
9. A root index out of range is ignored.

Rules 1 to 7: SMP and the approval. In rule 8, that the full scan is first follows from rule 7 (it
makes the root scans needless); the order among roots is fairness, Ariel's choice.

## 3. The interface other files use

Header-only C, `static inline`. These names stay, because `usb_reg.h`, `usb_state_test.c` and the kept
part of the file use them; `REG_MAX_ROOTS` and `struct reg_cfg` are kept.

| Name | Meaning |
|---|---|
| `struct reg_sched` | the state; a member of `struct reg_live`; no other file reads its fields (checked), so they are yours |
| `enum reg_due { REG_DUE_NONE, REG_DUE_FULL, REG_DUE_ROOT }` | what is due; `REG_DUE_NONE` is 0 |
| `void reg_sched_init(struct reg_sched *, const struct reg_cfg *, uint64_t now, unsigned ctl)` | a start with nothing pending; also called again on a used state |
| `void reg_sched_change(struct reg_sched *, const struct reg_cfg *, unsigned root, uint64_t now, bool immediate)` | rules 1, 2 |
| `void reg_sched_title(struct reg_sched *, bool active, uint64_t now)` | rule 6; called every turn with the present state, so repeated calls with the same value must change nothing |
| `enum reg_due reg_sched_due(const struct reg_sched *, unsigned nroots, uint64_t now, unsigned *root)` | rule 8; `*root` only for `REG_DUE_ROOT`; changes nothing |
| `void reg_sched_full_done(struct reg_sched *, const struct reg_cfg *, uint64_t now, bool unstable)` | rules 5, 7 |
| `void reg_sched_root_done(struct reg_sched *, const struct reg_cfg *, unsigned root, uint64_t now, bool unstable)` | rule 4 |

`usb_state_test.c` calls `full_done` with no title running; `reg_live_step` calls `reg_sched_title`
before `reg_sched_due` on every turn. A full scan ending while a title runs cannot happen in the
launcher (one thread); if it is called so, the next turn's `reg_sched_title` must suspend it again.

Test switches, bits of `ctl`, 0 in the launcher: `REG_CTL_NO_EVENTS` 1 (changes ignored),
`REG_CTL_NO_RETRY` 2 (rules 4 and 7 without the second look), `REG_CTL_NO_SUSPEND` 4 (rule 6 off). Bits
8 to 64 belong to the configuration's switches, in the same file. Only `reg_sched_test.c` uses these
three.

## 4. The header comment

Write it anew: what the file does (titles in the homebrew folders become entries of the library by a
symbolic link `<root>/user/app/<title id>` to the folder; it writes only that link and never replaces a
real folder), what the user's files may say, and where the rules come from. It may name SMP as the
program whose configuration files and folder list are followed, without walking through its source.
Facts it should hold, all visible in the kept code:

- `/data/shadowmount/config.ini`, `key=value`: `scanpath` (repeatable; the first replaces the default
  list), `scan_depth` 1 or 2, `recursive_scan` true meaning depth 2, `scan_interval_seconds` 1 to 3600,
  `stability_wait_seconds` 0 to 3600; other keys ignored. `/data/shadowmount/manual.lst`: one folder a
  line.
- The 29 default roots and their order; `/mnt/ext0` left out, as the console's USB storage that Ariel
  mounts as `/mnt/usb<N>`. Only `/data`, `/mnt/usb0` to `7` and `/mnt/ext1` are read.
- A title folder has a regular `sce_sys/param.json` and an `eboot.bin`; it is stable when `sce_sys` has
  not changed for the wait.
- A registration whose folder is gone is dropped before a scan, so the title can come back from another
  drive.

## 5. Tests (`shell/reg_sched_test.c`)

The program, its place in `shell/Makefile` (built from this one file, run by `check`) and its exit
codes (0 good, 1 not) stay; it needs no device and writes only in a temporary folder that it removes.
Two parts, with cases, times and names of your own.

**A made-up clock.** Prove each rule of section 2, at the instant before and at the instant: rule 1
with two and with many changes; rule 2 before, after and between ordinary ones; 3 with a title on; 4
both ways; 5 over several intervals; 6 with the title shorter and longer than the interval, and the
repeated calls; 7 with the wait shorter and longer than the interval, and with pending changes; 8 with
three roots due; 9. Waits and intervals other than the defaults, a wait of 0 included. A useful form:
the same random events given to the scheduler and to a plain model that keeps the whole list of events,
answers compared at every step.

**Real folders**, through `reg_live_init` and `reg_live_step`, with a short wait and a full scan far
away: an app written while a title runs is linked by a root scan, not before the wait; the same under a
root that did not exist at the start; a root's folder removed is acted on at once. Bound the time and
print it.

Each of the three `ctl` switches must make its checks fail. **Real mutants**
(`-DREG_SCHED_MUTATION=n`), each required to fail: a later change not putting the root off; an
immediate change postponing an earlier time; a full scan leaving pending roots; no full scan when a
title ends; the root due last taken first; the second look `interval_s` later.

Then `usb_state_test`, `usb_reg_test`, `reg_usb_test` and `register_test.sh` unchanged. Nothing changes
for the user, so there is no picture to approve.

## 6. To decide (recommendation first)

- **R1. Behaviour: recommend no change.** The rules are the approved ones and were run on the board
  with title H.
- **R2. After an immediate change, an ordinary one puts the root off (rule 2).** This is today's
  behaviour. A drive's own folder events, read after its mount was told, can so move its first scan
  `wait_s` later. **Recommend keeping it** and letting `usb_reg_test` judge the drive's case, as it
  does now.
- **R3. The kept code's citations of SMP's lines** (configuration, scans) are true and describe facts.
  **Recommend leaving them to the final sweep.**
- **R4. The proposal** (`sdk/PROPOSAL-homebrew-install.md`) retells SMP's source by line. **Recommend
  rewording it in the final sweep**; not done here.

**Decided 2026-12-22 (the main session): R1-R4 as recommended.** The cut has been run (this commit): the
implementer starts from the tree as it is.
