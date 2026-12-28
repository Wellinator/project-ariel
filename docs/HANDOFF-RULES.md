# Hand-off rules (`next_prompt*.md`)

How a track's hand-off file is written and kept. Set by the author on 2026-11-23. Applies to every
track: `next_prompt.md` (main), `next_prompt-ui.md`, `next_prompt-site.md`,
`next_prompt-title-e.md`, `next_prompt-title-d.md`, `next_prompt-title-f.md`, `next_prompt-title-i.md`,
`next_prompt-power.md`, and any later one.

## 1. What a hand-off is

The hand-off says **what the next session does**, and nothing else. A new session reads it once,
right after `CLAUDE.md` and `docs/SESSION-CONTROL.md`, and starts working.

It is **not**:

- a history of past sessions (that is git, `docs/HISTORY.md` and `private/progress/`);
- documentation (that is `docs/`, `research/`, `sdk/PROPOSAL-*.md`, each area's `README.md`);
- a status report of everything open (that is `TODO.md`).

## 2. Hard limits

- **At most 250 lines.** A hand-off over the limit MUST be cut before the session ends.
- **Language:** PT-BR (`CLAUDE.md` rule 1). The files it links to follow their own rules
  (versioned files are EN-US).
- **Not versioned.** The hand-off lives in the track's folder and is never committed.
- **No secrets.** No board address, user, password or key (they live in `.env` and the files it
  names). No game name or title id outside `private/` paths.

## 3. Rewrite, never append

At the end of every session the hand-off is **rewritten from scratch** for the next session.

- MUST NOT append a new block above or below the old ones.
- MUST NOT keep "ANTES", "SESSÃO N", "ATUALIZAÇÃO" blocks.
- Anything from the old hand-off that is still needed is either still true and short (keep it in
  its section), or detail (move it to a linked document, section 5).
- Before rewriting, copy the old file to `private/handoff-archive/<file>-YYYY-MM-DD.md` if it
  holds anything not recorded elsewhere. The archive is not read by later sessions unless a
  question needs it.

## 4. Structure

Use exactly these sections, in this order. Omit a section only if it would be empty.

```
# <track>: próxima sessão (escrito em YYYY-MM-DD, HEAD <hash>)

## Ler antes
- CLAUDE.md, docs/SESSION-CONTROL.md, docs/WORKFLOW/parallel-tracks.md "Rules for every track",
  <the one or two files the first task needs>

## Estado
<3-10 lines: where the work stands, the last commit, what the last board run showed,
 with the log path. Facts only.>

## Primeira tarefa
<the step to do first, as section 3 phase 1 of docs/SESSION-CONTROL.md wants it:
 the problem in one sentence + acceptance criteria. Links to the facts it needs.>

## Depois
<a short ordered list of the next steps, one line each, each with a link>

## Decisões pendentes do autor
<one line each: the question + the file that holds it. Never treat them as approved.>

## Placa
<how a run is made, in 2-5 lines, linking the recipe; what must not be run unattended;
 the author's manual tests waiting for the next board batch (docs/WORKFLOW/parallel-tracks.md "Board sessions"): branch and
 commit, what each needs (image / ariel hot / ariel test), command, expected, failure>

## Avisos
<only traps that would cost the next session time or safety, one line each>
```

## 5. Detail goes to a linked document

When the next session needs more than a few lines on a subject:

1. Write (or update) a **specific, objective document** on that one subject:
   - versioned and EN-US if it is project knowledge (`docs/`, `research/`, `sdk/`);
   - under `private/` if it names a title, holds game data or is a local tool.
2. Link it from the hand-off with one line saying **when** to read it:
   `- Receita do run: private/work/titleD/board/README.md (ler só antes de rodar na placa)`
3. Do not copy the document's content into the hand-off.

Prefer an existing document over a new one. Create a new one only when no existing file is
about that subject.

## 6. What to write in each line

- **Facts with a pointer**: a commit hash, a log path, a `file:line`, a `TODO.md` item.
- **No reasoning, no narration** of how something was found.
- **No duplicated content**: if `TODO.md` or a proposal says it, link it.
- **Dates absolute** (`2026-11-23`), never "ontem" or "na sessão passada".

## 7. Before the session ends

- [ ] The hand-off was rewritten from scratch, not appended to.
- [ ] It is at most 250 lines (`wc -l next_prompt*.md`).
- [ ] Every link points to a file that exists.
- [ ] The first task has acceptance criteria.
- [ ] Every pending author decision is listed, with its file.
- [ ] No secret, no title name or id outside `private/` paths.
