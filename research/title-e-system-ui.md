# Title E: what it needs from the system UI (Part III, 2026-11-24)

Scope: every import of title E whose PS5 behaviour is a screen, a dialog or an overlay the
system draws over the title. The author's decision (2026-11-24): the drawn part of these is the
system UI track's work (`ui` worktree, `next_prompt-ui.md`); the title E track does the rest of
the title's imports meanwhile. Source of the import list: `private/coverage/unbound-titleE.tsv`
recounted on the 2026-11-24 commit (88 functions + 2 data objects unbound), and the rows already landed.

## How a PS5 system dialog works

The title draws nothing. It calls `Initialize`, then `Open` with a parameter, then polls
`UpdateStatus` / `GetStatus` every frame until the status is FINISHED (3), reads the outcome with
`GetResult`, then `Close` / `Terminate`. The console draws the dialog on its own layer above the
title. The status values and common-dialog errors: AnyPS5 5e58891
`core/libs/prx/libSceCommonDialog/CommonDialog.hpp:252-267`.

Two halves, two owners:

- **The library's state machine, errors and result words** (what the title sees): Part III code
  in `system/libs/`, as `research/libSceSigninDialog-spec.md` and
  `research/libSceWebBrowserDialog-spec.md` do. Without a drawn dialog the answer is the class C
  one approved 2026-11-13 (`research/import-coverage/table.md:118-123`).
- **The dialog on the screen and the user's input in it**: the system UI track. When a dialog is
  drawn, its result comes from the user instead of the fixed class C answer.

## The list

| Library | Imports (title E) | What the console shows | State now |
|---|---|---|---|
| libSceSigninDialog | 7 | "Sign in to PSN" | state machine landed (2026-11-23), answers "cancelled"; no drawing |
| libSceWebBrowserDialog | 8 | an in-title web browser; title E uses `OpenForPredeterminedContent`, an allow list of addresses (AnyPS5 `docs/dev/debt/libSceWebBrowserDialog.md:6`) | state machine landed (2026-11-24), answers "cancelled"; no drawing |
| libSceNpAuthAuthorizedAppDialog | 7 | the user authorises the app to use the PSN account with an outside service (AnyPS5 debt note, "Silent stubs") | not started; class C "cancelled" approved 2026-11-24 |
| libSceNpCommerce | 7 of 9: `sceNpCommerceDialog*` | the PlayStation Store inside the title | state machine in `np_commerce.c`, answers "cancelled" (class C, the author 2026-11-24); no drawing |
| libSceNpCommerce | 2 of 9: `Show/HidePsStoreIcon` | the PS Store icon the system draws in a corner | the state kept, 0 answered (the author 2026-11-24, `research/libSceNpCommerce-spec.md`); no drawing |

For the UI track: the PS Store icon's state is `bool ariel_np_commerce_ps_store_icon(int32_t *pos)` (`system/libs/np_commerce.h`, internal, not an SDK API): shown or not, and the last Show's position.
| libSceIme | 7 (`Open`, `Close`, `SetText`, `SetCaret`, `SetTextGeometry`, `GetPanelSize`, `ParamInit`) | the on-screen keyboard over the title's own text field | done on the runtime side (title E track, commit of 2026-11-24, review PASS 2026-11-25): the panel on the dialog page as kind 2, a live text block (`sdk/PROPOSAL-ime-dialog-channel.md` amendment 1, 5A, approved 2026-11-24); the launcher side is the UI track's |
| libSceImeDialog | 6 (`Init`, `Term`, `Abort`, `GetStatus`, `GetResult`, `GetPanelSizeExtended`) | the on-screen keyboard as a full dialog | done (title E track, review PASS 2026-11-24): the request on the dialog page (kind 1), the answer from the launcher's keyboard; no launcher or a refused request is a named stop (`research/libSceImeDialog-spec.md`); serves titles D and F too |
| libSceMsgDialog | 7 | a system message box (OK / Yes-No / progress) | not started; shared with title D; class C "OK pressed" approved |
| libSceSaveDataDialog | 7 | the system's save-data screen (list, "saving", errors) | not started; shared with title D; class C "no item / finished, OK" approved |

Not UI, kept on the title E track: libSceTextToSpeech2 (speech audio), libSceConvertKeycode (a
physical keyboard's key codes), libSceNpTrophy2 `GetTrophyInfoArray` (it reads trophy data), and the network, NP, save-data, AppContent, AudioIn, Rtc, Coredump rows.

## Decided (the author, 2026-11-24)

The title tracks implement the logic of every row above (state machine, errors, result words,
with the approved class C answer while nothing is drawn), so a title runs past these calls in its
tests. The drawing and the user's input are the system UI track's, added later on top of the same
library code. A row with no approved answer stays a named stop (the PS Store icon was one until
the author's decision of 2026-11-24: the state kept, 0 answered).

Open: title E has never run on the board, so which of these it reaches first is not known.
