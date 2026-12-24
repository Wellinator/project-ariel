# Workflow: keeping the documents current at the end of every step

Part of [Workflow](../WORKFLOW.md), the how-to of the project.

## Keeping the documents current

At the end of every working step, in the same commit:

| Changed | Update |
|---|---|
| A step or item finished, or a new follow-up found | `TODO.md` |
| A decision approved, or a new open question | `docs/DECISIONS.md` (and the proposal's status line) |
| Something new seen on the board | `docs/BOARD-FACTS.md` |
| A new deviation from the PS5, or new evidence about it | `docs/PS5-ALIGNMENT.md` |
| The order of future work changed | `docs/ROADMAP.md` |
| A phase closes | its `TODO.md` block collapsed into `docs/HISTORY.md`, one line left in `TODO.md` |
| A course review's finding fixed or decided | `docs/REVIEW-<date>.md` (the item marked), `docs/DECISIONS.md` |
| How an area works, its results | the area's `README.md` (`tests/<area>/`, `shell/`, `tools/<tool>/`) |
| A PS5 library's behaviour, its sources and open points (Part III) | `research/<lib>-spec.md` (and `research/import-coverage.md` when the coverage changes) |
| The mini system's plan, layers, memory or cost against the PS5 (Phase 6) | `docs/MINI-SYSTEM.md` |
| Where the project stands changed (a phase, a title, a track) | `TODO/now.md`, `README.md`'s two state bullets, `docs/ROADMAP.md`'s header and contract table |
| What the system UI must respect (renderer, input, scope, brand) | `PRODUCT.md` |
| The system UI's look changed (tokens, components, rules) | `DESIGN.md` (and `.impeccable/design.json`) |

Then rewrite your track's local hand-off (`next_prompt.md` or `next_prompt-ui.md`, [parallel-tracks.md](parallel-tracks.md)) for
the next session: goal, state, what to read, open decisions. It points to these files instead
of repeating them.
