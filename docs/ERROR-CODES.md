# Ariel's error codes

Why a title ended, as the launcher shows it (`sdk/PROPOSAL-title-end-notice.md`, decided
2026-11-13). Ariel's own codes: nothing here imitates the console's `CE-` codes. The table in code
is `sdk/include/ariel/title_end.h` (`ariel_end_table`); this file and that table change together.

## Rules

- A code is `AR-` and three digits. The hundreds are the class: **1** the title could not be
  loaded, **2** Ariel stopped it, **3** it crashed or ended the wrong way.
- A code never changes its meaning. A new cause gets a new code, never a reused one.
- A normal end has no code: the title's exit handler, `--run-for` elapsed, the PS button, Home
  held 1 s in the launcher. The launcher shows nothing for those, as the PS5 shows nothing for a
  game closed by the user.
- The record that carries a code: one line, `AR-<code>` TAB subject TAB detail, written once to
  `ARIEL_END_FD` by `ariel-run` (`system/loader/trap.c` `trap_end()`). The exit codes of
  `ariel-run` do not change.

## The table

| Code | Summary (the notice's first line) | Subject (the second line) | Set by |
|---|---|---|---|
| AR-101 | The title could not be loaded | `ariel-run exit 1` | `ariel_run.c` `main()`: setup or format refused |
| AR-102 | The title failed a load check | `ariel-run exit 3` | `ariel_run.c` `main()`: a self-check failed |
| AR-103 | The title needs a relocation Ariel does not support | `ariel-run exit 4` | `ariel_run.c` `main()` |
| AR-201 | The title called a function Ariel does not have yet | library and function, `libSceNet sceNetSocket` | `trap.c` `trap_handler()` |
| AR-202 | The title used data Ariel does not have yet | library and name | `trap.c` `on_fault()`, a guard address |
| AR-203 | Ariel stopped the title | the reason `ariel_stop()` was given | `trap.c` `ariel_stop()` |
| AR-301 | The title crashed | the signal and the place, `SIGSEGV at eboot.bin+0x1234` | `trap.c` `on_fault()` |
| AR-302 | The title ended unexpectedly | `ariel-run exit 5`: the entry returned | `ariel_run.c` `main()` |
| AR-303 | The title was ended by a signal | the signal, when not Home | the launcher (`shell/launcher/title.h`), no record |
| AR-304 | The title ended with an error | the exit status | the launcher, a nonzero exit with no record |

## Later

- AR-203 covers every `ariel_stop()` reason today; reasons that come back often get their own
  codes in the 2xx range.
- Sending the log to Ariel's server ("Send report") is planned, not designed.
