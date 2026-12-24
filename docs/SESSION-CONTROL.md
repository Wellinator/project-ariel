# Session control

Binding rules for every Project Ariel session and every agent it starts. Set by the author on
2026-11-23.

- Read this file at the start of every session, after `CLAUDE.md`.
- Both files apply. Where they overlap and this file is stricter, follow this file.
- "MUST" and "MUST NOT" are hard rules. Do not trade them for speed, convenience or token savings.

## 1. Goal

The BC-250 becomes a mini console that runs PS5 games natively and unmodified, from dumps
the owner made of games they own.

Every decision is judged against these four statements:

| # | Statement | What it means in practice |
|---|---|---|
| G1 | The title does not know it runs on a BC-250. | Ariel MUST answer every call as a PS5 does: same return values, same error codes, same side effects, same ordering. |
| G2 | The BC-250's own hardware is used natively. | GPU, display, audio and memory are driven directly. MUST NOT add a software layer that imitates hardware the board has. |
| G3 | The correct way, not the quick way. | MUST NOT stub a function to get past a stop, invent a value, or return success for work not done. A missing behaviour is a named stop until it is implemented from a source. |
| G4 | Safety before speed. | Optimization is deferred to later versions (section 8). A slower correct result is preferred to a faster uncertain one. |

## 2. Decision rules

1. **Follow the PS5's model.** Pick the design closest to the PS5. Check the claim against
   `docs/PS5-ALIGNMENT.md` (evidence levels); never just assert it.
2. **No unnecessary abstraction.** MUST NOT add a compatibility layer, wrapper or indirection the
   PS5 does not have.
3. **Read the dump's own libraries first.** Before implementing anything a dump's module or
   its `fakelib/` stand-in provides, read how that module behaves: exports, written words, record
   layouts, error paths. Read only: MUST NOT load, execute or copy them. Cite conclusions, not code.
4. **Cite every value.** Each register, opcode, field, layout, size or error code has a source
   (`CLAUDE.md` rule 2). No source means no value: keep or add a named stop.
5. **When in doubt, decide. Do not stall.** Answer two questions in writing, then act on the
   answer:
   - How does the PS5 solve this?
   - What do we lack to do the same?
   Record the decision and its source in the step's spec or proposal.
6. **Escalate only these to the author** (they are the author's by `CLAUDE.md`):
   - a change to the SDK API (write `sdk/PROPOSAL-<topic>.md`, wait for approval);
   - a board run that needs the screen or sudo. A run that may hang the board (a GPU state never
     run on gfx1013, a ring hang risk, a title run) is announced to the author in one line, not
     asked: the board is on a smart plug the author power-cycles remotely, so a freeze is
     recovered by telling the author "the board froze, power-cycle it" (the author, 2026-12-11:
     never ask whether they are at the board or can reset it);
   - a change to the board's firmware settings (CMOS, carve-out).

## 3. Step lifecycle

A step is one problem, small enough to build and test on its own. Follow these phases in order.

1. **State the step.** Write down, before any work:
   - the problem, in one sentence;
   - the acceptance criteria: observable results, each one checkable by someone who did not do
     the work.
2. **Claim.** Before implementing a missing import, claim its library
   (`python -I tools/claims.py claim <lib> [--nids ...]`). A refused claim means another track
   holds it: MUST NOT touch it; pick other work.
3. **Find the PS5 behaviour.** Sources, the dump's libraries (rule 2.3), the title's call sites.
4. **Implement** with a test and a control that proves the test sees the defect.
5. **Check regressions** (section 6).
6. **Commit** the working step (`CLAUDE.md` rule 6). Never amend, reset or rebase.
7. **Review gate** (section 5). A fail goes back to phase 4, fixed with a new commit.
8. **Mark it done** only after a pass:
   - update `TODO.md` and the progress table; rewrite the hand-off as `docs/HANDOFF-RULES.md`
     says (at most 250 lines);
   - release the claim with the commit hash.

**A step that has not passed the review gate is not done**, whatever its tests say.

## 4. Subagents

- **One task per subagent.** One question or one change, with an explicit stop condition.
- **At most two in parallel**, only when they cannot disturb each other: different files,
  different libraries, and never both using the board.
- **The brief carries the data.** Give exact log lines, addresses and `file:line`. Do not point at
  whole documents. Tell it what it MUST NOT read or change.
- **No exploration beyond the task.** No reading "to complete the picture".
- **Short report**, in the shape the brief asks for.
- **The main session owns the documents**: `TODO.md`, the hand-off and the progress table are
  updated by the main session, once per step. Small checks are done by the main session directly.

Brief template:

```
Task: <one sentence>
Context: <the exact facts needed: log lines, addresses, file:line>
Do: <the steps>
Do not: <files, libraries, actions that are out of scope>
Stop when: <condition>, or after <limit>
Report: <fields>, at most <N> lines
```

## 5. Review gate

The reviewer is a separate agent, **skeptical and agnostic**. Its job is to find what is wrong
or missing.

**Give the reviewer only:**

- the step as stated in phase 1;
- its acceptance criteria;
- this file;
- where the evidence is: test commands, log paths, board results.

**MUST NOT give the reviewer:**

- the diff or the implementation;
- the reasoning, the design notes, or how the work was done;
- any opinion on whether it passes.

The reviewer may inspect the repository and run the checks itself.

Reviewer brief template:

```
You review one step of Project Ariel. Assume it may be wrong. Read docs/SESSION-CONTROL.md first.
Step: <as stated>
Acceptance criteria: <list>
Evidence: <commands to run, log paths, board results>
Answer:
1. Does the result meet each criterion? Verify; do not trust the evidence's own claims.
2. Does it hold against G1-G4 and section 2: closest to the PS5, native hardware, no stub,
   no invented value, no silent success, no unnecessary abstraction?
3. Any regression (section 6)?
4. What is missing or unproven?
Verdict: PASS or FAIL, then the reasons, one line each.
```

## 6. Regression check

Every step (the forced check once at the end of the day, rule 6 of the parallel tracks excepted):

- [ ] Before the review, the step's targeted tests pass; `make -j8 -k -C system check
  CHECK_FORCE=1` (every group run, none cached, in the dev container) passes once at the end of the
  day, before the day's passed steps land, except for a fix that changes what runs on the board,
  which runs it for its own landing (the author, 2026-12-11; `docs/WORKFLOW/parallel-tracks.md`,
  "Rules for every track" 1, 2 and 6).
- [ ] Every title the step can affect is run again where the board allows.
- [ ] Each rerun is compared with that title's last run. It is a regression if the title:
  - stops earlier;
  - gains a `refused` or `not supported` line;
  - gains a kernel (dmesg) message;
  - stops making calls it made before.
- [ ] The step's report says what was not rerun, and why.

**Few tests, chosen to find the fault** (the author, 2026-12-22: "politica de testes reduzidos e
assertivos"), for the main session, its agents and reviewers:

- While working and in a review, run only the targets that cover the changed files, once on the final
  tree. A small fix runs the one test it touches. A whole `system` or `shell` check runs only at the
  landing or at the end of the day.
- A reviewer reads the implementer's log when it is of the commit under review, and runs again only what
  it doubts. The main session does not run a third time a tree that has not changed since.
- A new rule needs one check and one control that fails. More mutants only where a silent error would
  damage a title's data, memory or picture.
- Repeated or loaded runs only for a failure somebody has seen, at most 10.
- One heavy run at a time per session; reports give results, not logs.

## 7. Board safety

- One test at a time. Read each result before starting the next.
- The board is shared by every track (`docs/WORKFLOW/parallel-tracks.md`, "Board sessions"): unattended runs
  from the track's folder on `main`'s image when the board is free (no batch running, no other
  track's swap stamp), `ariel hot --restore` after; the author's manual tests and every new
  image wait for the next batch, one image built from one commit. A track never puts its own image on the board.
- Read the kernel log after every run. A GPU ring timeout or reset ends the sequence: no further
  run until the cause is understood.
- A run that may leave the GPU waiting or hang it is announced to the author, never held for
  their presence: the smart plug recovers a freeze (rule 2.6; the author, 2026-12-11). Still ask
  the board-using tracks first, one run at a time, and read the kernel log after.

## 8. Optimizations

An optimization opportunity seen during a step:

- is **not** done now;
- is appended as one line to `docs/OPTIMIZATION-BACKLOG.md`: `- YYYY-MM-DD | where | what`.

That file is append-only during sessions. **Do not read it.** Append without opening it, for
example:

```
printf '%s\n' '- 2026-11-23 | kernel_direct.c | <what>' >> docs/OPTIMIZATION-BACKLOG.md
```

It is read and matured in a later phase, on the author's request.
