## What this changes

<!-- The change, and the issue or the approved proposal (sdk/PROPOSAL-<topic>.md) it implements. -->

## How it was checked

<!-- The test, its result and the control seen failing (the deliberate defect the test catches). -->

## Checklist

- [ ] No game files, dumps, keys, firmware, extracted shaders or frames of a title, and no code or data copied from a GPL project.
- [ ] Every register, packet, ioctl, field and layout is cited at its use (Mesa, the kernel, LLVM, libdrm, or the library's `research/` spec).
- [ ] A change to `sdk/include/ariel/` or another contract has an approved proposal.
- [ ] Each new test has a control, seen failing.
- [ ] `make -j8 -k -C system check CHECK_FORCE=1` and `ariel check` passed.
- [ ] The documents are updated in the same change (`docs/WORKFLOW/keeping-documents-current.md`).
- [ ] Third-party material has its row in `THIRD-PARTY.md` and its licence text.

## Not tested on the board

<!-- What this change runs on the board that you could not test there, or "nothing". -->
