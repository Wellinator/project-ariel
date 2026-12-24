# Import coverage across the titles (Part III, 2026-11-09)

The functions and data objects the titles import that nothing supplies yet, found statically by
`ariel-run --coverage` on every title and joined by `tools/coverage.py`. The subject holds the
approval and progress log, how the list is made, the per-library table with classes A to D, the
batch order, the decisions and the full list of names. Split into parts on 2026-11-23
(`docs/DOC-RULES.md`).

- [Status and progress log](import-coverage/status.md): approval, then every batch, lot and step with the unbound counts and the `private/coverage/unbound*.tsv` it produced.
- [How the list is made](import-coverage/method.md): the command, the control, agreement with the runs, what a static list does not say.
- [The table](import-coverage/table.md): counts per library and class (recount of 2026-11-09), proposed order of the batches, "To decide".
- [Functions, class A](import-coverage/functions-class-a.md): names per library, libSceAgc to libSceUserService, with the lot that supplied them.
- [Functions, class B](import-coverage/functions-class-b.md): names per library, libSceNet to libSceNpTrophy2.
- [Functions, classes C and D](import-coverage/functions-class-c-d.md): the dialogs, then libSceAjm to libSceFont.
