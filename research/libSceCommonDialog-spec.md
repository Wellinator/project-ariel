# libSceCommonDialog specification (Part III, 2026-11-07)

Scope: `sceCommonDialogInitialize` (NID `uoUpLGNkygk`), the one libSceCommonDialog function title
A's executable imports; its Unity `PSN.prx` plugin imports the same one; title B none. Code:
`system/libs/common_dialog.c`; board-free checks in `system/test_user`. The author's direction
(2026-11-07): implement directly with the options closest to the PS5, documented here.

Sources, evidence level 3 (`docs/PS5-ALIGNMENT.md`), read, not copied: AnyPS5 `6c1efc7`
`core/libs/prx/libSceCommonDialog/Export.cpp:15-21`, `CommonDialog.hpp:251`,
`docs/dev/debt/libSceCommonDialog.md:43`; Kyty `4733b7e` `source/emulator/src/Dialog.cpp:17-22`.

## The model

The common dialogs (message, keyboard, error and the others) are system UI the console draws over
the title. `sceCommonDialogInitialize` readies that machinery once per process; each dialog
library (`libSceMsgDialog`, `libSceImeDialog`, ... title A imports several) is then used on its
own. Ariel has no dialog renderer yet: initialising succeeds, and each dialog library is a step of
its own when a title opens one.

## Facts used

- `int sceCommonDialogInitialize(void)`.
- The first call returns 0, a second one `0x80B80002` (ALREADY_SYSTEM_INITIALIZED). A third-party
  log from a PS5 (firmware 12.40) records exactly these two answers for two calls, as AnyPS5's note
  reports it; the SDK error name, shadPS4 and SharpProspero give the same value. Kyty (a PS4
  emulator) always returns 0.

## Ariel

An atomic flag: the first call sets it and returns 0, every later call returns `0x80B80002`.

## Open

- A third call's answer (the log covers two). Ariel keeps `0x80B80002`, as AnyPS5 does.

## `ariel-dialog-host`: an Ariel development aid, not a console behaviour

Built 2026-12-11 (title F track). Like `ariel-run --pad-control` (`research/libScePad-spec.md`),
a test aid with no PS5 source; no library changes, and amendment 4's 17A stands: a run with no
page still stops at a dialog's Open. The host gives a run with no launcher (an agent's headless
run) the page the launcher gives every title, and plays the launcher's part on it.

- **What it does.** `shell/ariel_dialog_host.c`: a fresh memfd page (`system/libs/dialog_page.h`)
  made and set up as `launcher.c` `dialog_begin` does, inherited by the command after `--` and
  named in `ARIEL_DIALOG_FD` as `launcher/title.h` `title_spawn` does. A thread polls it every
  10 ms with `launcher/dialog_host.h` and the launcher's kinds (1 to 5): what the launcher refuses
  is refused the same way. Each dialog opened is answered after `--delay-ms` (default 200, Ariel's)
  with `dialog_host.h`'s own pad actions. The default answer is one press of Cross on the dialog as
  it opened. The child runs in the host's process group, so a runner's timeout or Ctrl+C reaches
  both. The host passes SIGTERM and SIGHUP on. It draws nothing, opens no device, and exits with
  the child's status (128 + signal; 127: not run; 2: usage).
- **Answers.** `--msg choose|back|none|N` (kinds 3 and 4: Cross on the focused button, so NO on
  type 4); `--save-sys choose|none|N` (kind 5 mode 3: the first button, OK or YES; 2 is NO; Back
  does nothing there, 15A); `--save-list choose|back|none|name=NAME` (mode 1: the focused row);
  `--text done|cancel|none` (kinds 1 and 2; default none, since Cross on the keyboard types a key;
  done answers with the title's own text). Modes with no button (kind 3 mode 2, type None; kind 5
  mode 5) are closed by the title only. An answer that is "none", or names no button or row, is
  not given: the title waits, as with an idle player. `--title DIR` (default: the command's last
  argument when it is a title's folder) gives the list's record test (`launcher/save_list.h`
  `save_list_has`, the root and title id by the runtime's rules); without it every non-empty name
  is a row.
- **The log**, one stdout line each: `[dialog-host] <dialog> <mode/type>: answered <what>`, for
  example `[dialog-host] savedata mode 3 sys_type 1: answered OK (button 1)`; `...: not answered
  (<why>): the title waits`; `...: refused (end 3), as the launcher`; `...: closed by the title,
  no answer`; at the end `[dialog-host] <program> ended: exit <n>`.
- **On the board.** `ariel hot` swaps only `ariel-run` and `nid_names.tsv`; the host reaches
  `~/ariel-lab/src/shell/ariel-dialog-host` through `python tools/ariel.py test shell-dialog-host`
  from the track's folder. That plan builds it with the image's cross gcc and runs one CPU-only
  case. Any later `ariel test` replaces `~/ariel-lab/src`, so run the plan again first. Then, from
  `~/ariel-lab/src`: `./shell/ariel-dialog-host -- /system/ariel/system/ariel-run --until-trap
  --run-for 240 --pad-control --names /system/ariel/system/libs/nid_names.tsv
  "$HOME/ariel-lab/private/<title>/title"`. A headless title run: announced to the author, one at
  a time.
- **Test:** `shell/dialog_host_run_test.c` (`make -C shell check`): the host with this program
  behind `sh -c` as the title, playing the runtime's side with `dialog_page.h`. It checks the
  answer the title reads, the log line and the exit status for save data mode 3 (types 1 and 2),
  a message type 4, the list (with and without `--title`) and exit codes. Controls: `--save-sys
  none` (no answer: the title's bound passes, "not answered" logged), and the same child without
  the host (no `ARIEL_DIALOG_FD`: no page).
