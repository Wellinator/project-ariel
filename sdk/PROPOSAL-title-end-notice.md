# Proposal: the launcher tells why a title ended (2026-11-13)

Status: **decided 2026-11-13** by the author: 1A (the end record on `ARIEL_END_FD`); 2A kept
simple, with two actions, **Close** and **Details** (the author's "Fechar" and "Detalhes"; the UI
is EN-US), and later a third to send the error log to Ariel's server; **3B**, Ariel's own table of
internal error codes, to help as the project grows (`docs/ERROR-CODES.md`); 4A, no final layout
here, the notice's design is the UI track's.
**Step 1 done 2026-11-13:** `ariel/title_end.h` (codes, record format, parser), `trap.c`
`trap_end_init()` / `trap_end()` from the traps, `ariel_stop()` and the fault handler,
`ariel_run.c` `main()` for exits 1, 3, 4, 5; `system/test_trap` 58 checks (cases 7, the controls
seen). **Steps 2 and 3 done on the CPU 2026-11-13:** the launcher reads the record
(`title.h` `title_end_of()`, `title_test` 8 checks with a control) and shows the notice with
Close and Details (`home.h` `notice_scene()`, `launcher.c`; `--dump-notice` for its reference);
`shell/README.md`, "Why a title ended". The board run (`launcher-games`, a title that stops) is
next.

## Why

A title that stops before its first flip leaves the screen empty, and the only explanation is in
`ariel-run`'s log on the dev PC. The launcher cannot tell that stop from a normal quit: under
`--until-trap` a missing import ends `ariel-run` with exit 0 (`system/loader/ariel_run.c:845`,
`trap_set_exits(0, FAULT_EXIT)`), and so does `ariel_stop()` (`system/loader/trap.c:288`). The
launcher prints only the exit status (`shell/launcher/title.h:155` `title_result()`,
`launcher.c:368`) and draws nothing about it. Seen on 2026-11-13: title H from the launcher, twice,
"ended after 0.25 s: exit 0" and "after 0.85 s: exit 0", nothing on screen, the author asking for
"a boot log" (`docs/BOARD-FACTS/community-and-milestones.md`, "Title H from the launcher"). Adding a channel from
`ariel-run` to the launcher and a message on the system's screen changes the launcher's
contract with a title and the system UI: rule 4.

## Facts

| Fact | Level, source |
|---|---|
| `ariel-run`'s exits: 0 ok (a trap is the expected end of a step-4 run), 1 setup / format refused, 3 a check failed, 4 an unsupported relocation, 5 the entry returned, 8 a fault; the PS button held 2 s ends the run with exit 0 | 1, `system/loader/ariel_run.c:47-58` (the header) |
| A missing import prints `[trap] the title called <lib>:<nid> <name> from <module>+<offset>; nothing provides it yet (title thread "<name>")`; a stop by Ariel prints `[trap] Ariel stops the run (called from ..., in ...): <why>`; both then exit with the trap exit (0 under `--until-trap`) | 1, `system/loader/trap.c:280-290`, `ariel_run.c:843-846`; the lines in `20261113-140618-phase7-kms` |
| The launcher starts a title with `fork` + `execv`, its own process group, the lease as `ARIEL_DISPLAY_FD` in the environment; it reads the end with `waitpid` and formats only "exit N" or "signal N"; Home held 1 s sends `SIGTERM` (shown as "signal 15 (Home)") | 1, `shell/launcher/title.h:96-104`, `:155-164`; `launcher.c:338-368`; `sdk/PROPOSAL-title-launch.md` 2A, 3, 4 |
| The launcher shows "Last played" under the title after a return, and no other trace of how it ended | 1, `shell/launcher/home.h:69` |
| The system UI's design has a toast ("Went back to <mode>", "Another title is refused with a toast"), but the launcher on `main` has no toast code yet | 1, `DESIGN/components.md:64`, `DESIGN/overlays.md:95`; no `toast` in `shell/launcher/*.c, *.h` |
| On the PS5, a game that crashes returns to the system's Home screen with an error and a code; Sony's PS5 error-code list has CE-108255-1, "an error occurred with the game or application". The dialog's exact wording is not verified here | 4: playstation.com, PS5 error codes (ro-ro list); press guides (gamerevolution.com, gamesradar.com) describing it as a crash that returns to Home |
| Closing a game by the user's choice shows no error on the PS5 (the control center's close is a normal end) | 4: the same guides; not measured |

## Options

**1. How the reason reaches the launcher.**

- **A. An end record on a descriptor the launcher hands over.** The launcher opens a pipe and puts
  its write end in the child's environment, the way it already passes the lease
  (`ARIEL_END_FD`, beside `ARIEL_DISPLAY_FD`). At every end it knows, `ariel-run` writes one
  line: the kind (missing import, stop, fault, entry returned, run-for elapsed, PS button), and
  for a missing import the library and function name, for a stop the reason, for a fault the
  signal and module + offset. The launcher reads it after `waitpid`. Exit codes do not change,
  so the bench's plans keep reading exit 0 as "the expected stop". Without the variable nothing
  is written (the bench, `ariel-run` run by hand).
- **B. Distinct exit codes only** (a missing import exits, say, 6 when launched by the
  launcher): the launcher knows the kind, not which function. Every plan line that expects 0
  must learn the launcher case.
- **C. The launcher reads the child's stdout** and looks for the `[trap]` line: the log text
  becomes an interface, and the full log no longer reaches the terminal as it does now.

**2. What the launcher shows.**

- **A. A notice on Home, the PS5's grammar:** a title that ended by a trap, a stop, a fault or
  its entry returning brings the launcher back with a notice over Home: the title's name, what
  happened in one line ("Stopped: libSceNet sceNetSocket is not in Ariel yet", "Stopped by
  Ariel: <reason>", "Crashed: <signal> at <module>+<offset>"), the time it ran, and one action
  to dismiss it. A Home close, the run-for end and a normal quit show nothing, as on the PS5.
- **B. A toast:** the same line, gone after a few seconds, no action.
- **C. A boot log on screen:** `ariel-run`'s log lines drawn while the title starts, until its
  first flip. Not the PS5's way (the console shows no log); useful only as a developer option.

**3. A code with the message.**

- **A. No numeric code:** the kind and the reason in words. Ariel's reasons are its own (which
  library is missing), so a CE-style code would be an imitation with nothing behind it.
- **B. Ariel's own numeric code per kind**, in the message and the log.

**4. Who builds what.** The launcher's look belongs to the system UI track (`DESIGN.md`,
`next_prompt-ui.md`), the channel to this track.

- **A. Split:** this track does option 1 (the record, written and read) and the launcher's log
  line, and keeps the last end in the launcher's state with the plainest drawing in the existing
  grammar (Body text where the toast goes); the UI track designs the notice itself, as a step in
  its hand-off.
- **B. All on this track,** the UI track adjusting it later.

## Recommendation

**1A, 2A, 3A, 4A.** 1A keeps the bench's exits and the log as they are, and is the same mechanism
the launcher already uses for the display. 2A is the PS5's: an error with the title's end comes
back on Home, a normal close shows nothing. 3A invents nothing. 4A keeps each track in its own
files; the notice's look is a design question the UI track answers. 2C stays out of this
proposal: if the author wants a boot log, it comes later as a developer setting (a deviation, to
record in `docs/PS5-ALIGNMENT.md`).

## Steps and checks

1. **The end record** (`system/loader`, CPU): one writer, called from the missing-import trap,
   `ariel_stop()`, the fault handler, the entry returning, the run-for end and the PS button; one
   line, written once (the first end wins, as the first `[trap]` does now), async-signal-safe
   (`write(2)` of a prepared buffer). Test (`system/test_trap` or a new `test_end_record`): each
   kind in a forked child, the record read back field by field. Control: a child that ends with
   the variable unset writes nothing; a record from the wrong kind fails the check.
2. **The launcher reads it** (`shell/launcher/title.h`, `title_test`): the pipe made before
   `fork`, the read end non-blocking after `waitpid`, the log line "[title] <name> ended after N
   s: stopped at libSceNet sceNetSocket (missing import)"; no record = today's line. Test with a
   fake child per kind, and the control (a child that writes a record but exits by `SIGTERM`
   from Home: Home wins, no notice).
3. **The notice on Home** (4A: the plain drawing here; the design in the UI track's hand-off).
   CPU: `ui_layout_test` places it; board: `tests/plans/shell-kms.tests` `launcher-games`, title H
   (stops at `sceNetSocket`: the notice shows), title A closed with Home (no notice). Visual
   question.
4. **Docs:** `docs/PS5-ALIGNMENT.md` (the end record against the PS5's crash report, the
   notice), `shell/README.md`, `system/README.md` or the `ariel_run.c` header (the new
   variable), `TODO.md`, this status.

## To decide

1. The reason by **an end record on a descriptor** (`ARIEL_END_FD`, **A**), exit codes (B), or
   reading stdout (C)?
2. A **notice on Home** for an abnormal end, nothing for a close (**A**), a toast (B), or a boot
   log (C)?
3. **No numeric code** (**A**) or Ariel's own codes (B)?
4. **Split** with the UI track (**A**) or all here (B)?
