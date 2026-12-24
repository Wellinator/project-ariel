# Documentation rules

Size and content rules for the project's documents. Set by the author on 2026-11-23. Apply to
every track.

## 1. Scope

- Applies to every Markdown document the project keeps: versioned files (`*.md` in the
  repository) and local ones under `private/` (progress tables, notes, recipes).
- Does not apply to:
  - third-party material (`private/references/`);
  - archives kept only for lookup (`private/handoff-archive/`, `private/*-archive-*.md`);
  - generated files (tool output, dumps).
- Hand-offs (`next_prompt*.md`) have their own, stricter limit: `docs/HANDOFF-RULES.md`.

## 2. The limit

- **A document has at most 500 lines.**
- A change that would take a document past 500 lines MUST split it first (section 3), in the
  same commit.
- Check: `git ls-files '*.md' | xargs wc -l | sort -rn | head`.

## 3. How a document is split

1. **Split by subject, not by line count.** Each part covers one subject a reader looks for (one
   library's function group, one board area, one phase, one year of history).
2. **Keep the original path as the index.** The file at the old path stays and becomes a short
   index: one paragraph on what the subject is, then one line per part with what it holds and
   its link. Links from other files to the old path keep working.
3. **Put the parts beside it**, in a folder named after the document:
   `research/libSceAgc-spec.md` → `research/libSceAgc-spec/<part>.md`;
   `docs/BOARD-FACTS.md` → `docs/BOARD-FACTS/<part>.md`.
   (A folder that already exists for the subject, such as `research/libkernel-spec/`, is used as is.)
4. **Every part stands alone**: a one-line title saying what it covers and a link back to the
   index.
5. **Fix the links.** Links that pointed into a moved section (`file.md`, "Section name") now
   point to the part. Search: `git grep -n "<old file name>"`. In code, only the path text of a
   reference changes: inside a comment, or inside a diagnostic string that cites the document
   (a `_Static_assert` message); no other code. A cited line number is updated to the line in the
   part, or dropped for the section name.
6. **Move text, do not rewrite it**, apart from the sanitizing of section 4. A split is not the
   moment to change what a fact says.
7. **One document per commit**, with the line counts before and after in the message.

## 4. Sanitizing: what is removed

Remove text that informs no future reader:

- **superseded statements**: a status, plan or hypothesis a later line of the same document says
  was replaced, closed or wrong. Keep the later, correct one;
- **duplicates**: the same fact written twice in one document; keep one and, if useful, link it;
- **narration**: how something was found, step by step, when the result is already stated;
- **stale status lines**: "in progress", "next", "not yet" about work that is done, when the done
  state is recorded (in `TODO.md`, the document itself or `docs/HISTORY.md`);
- **empty structure**: headings with nothing under them, placeholder tables.

## 5. Sanitizing: what is never removed

- a measured fact, a board result, a run or log identifier;
- a source citation (`file:line`, commit, reference, Mesa / kernel path);
- a decision with its date and who took it;
- a recorded deviation from the PS5, an open question, a known risk;
- anything another file links to (move it with the link fixed, do not delete it).

When in doubt whether a line informs, keep it. Git keeps what is removed from a versioned file;
a local file under `private/` has no history, so copy it to `private/handoff-archive/` before
removing from it.

## 6. Ownership

- A track splits only the documents it owns (`CLAUDE.md` rule 10). The system UI track owns
  `DESIGN.md`, `PRODUCT.md` and the look of the launcher; main does not split those.
- A shared document that another track edits often (`TODO.md`) is split on `main`. The other
  tracks resolve the move when they next merge `main`.
- Each split is a step: it passes the review gate of `docs/SESSION-CONTROL.md` like any other.
  The reviewer checks that no fact, source or decision was lost and that every link resolves.
