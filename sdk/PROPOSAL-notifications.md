# Proposal: notifications, one service and three surfaces (2026-12-22)

Status: **approved 2026-12-22** (the author: "Documente as informações sobre os troféus, e prossiga
para a implementação do sistema de notificações. Os troféus entrarão apenas na próxima versão":
1A-7A; **step 6, trophies, in the next version** after 0.1.0; point 8 changed: the UI session
implements steps 1, 2, 4 and 5, the store included, main keeps step 3, the runtime's side in
`system/`). Written by the UI track at the author's request ("Escreva a proposta A", after the UI
track's comparison of three approaches the same day). **6A amended 2026-12-23** by the author on
step 5's first placement: the list is behind a bell button beside the power button, with an unseen
counter, not a Home menu row nor a page in Settings (below, "Amendment 1").
Not in the first public release's scope (`docs/ROADMAP.md`, "The first public release"); step 1
alone could be, if the author counts the lost results below as a release defect (point 7).

## What is needed

The launcher has one toast: one line, the latest post replacing the one shown, gone 2.4 s after it
was posted (`shell/launcher/home.h:261-275`, `TOAST_MS`; drawn at y 776, centred, opaque,
`home.h:3804-3860`). Five places post into it: a copy's end (`shell/launcher/launcher.c:1110-1114`),
the USB drives' results (`launcher.c:935`, the only one that waits for the toast shown to end:
`toast_up`), a report's end with its notice closed (`launcher.c:1100`), a refused settings write
(`launcher.c:817`), the WGP screen (`wgp->toast`). So:

- a post while another is up replaces it: a copy that ends while a "Saved to ..." is shown erases
  that result before it can be read;
- nothing is kept: a result missed is gone;
- nothing is shown over a running title (`DESIGN/components.md`, "Navigation": a USB result that
  ended under a title waits for the return to the system screens);
- a title's own notification reaches only the run log (`system/libs/kernel_sysinfo.c:69-90`,
  "Ariel has no notification UI yet").

## Facts from the sources

| Fact | Source |
|---|---|
| The PS5's control center holds a **Notifications** entry, beside Home, Switcher, Game Base, Sound, Power and others | `docs/PS5-ALIGNMENT.md:227` (Sony support, "customize the control center") |
| The PS5's system folder holds `notification.db` and `notification2.db`, beside `app.db` and `addcont.db`; their schema is **not known** | `research/appdb-schema.md:188` (file names only, from tools that copy them, S22 (b)) |
| A title asks the system for a notification with `sceKernelSendNotificationRequest(device, request, size, flags)` (libkernel, NID `zl7hupSO0C0`). On the console the library does not look inside the request: it passes it unchanged to a notification descriptor, tries again after EINTR, and answers 0 or the error of the write | `research/clean-room/kernel_sysinfo.md` 2.1 (console note, firmware 13.42 disassembly) |
| The request from `sceSysUtilSendSystemNotificationWithText`: 3120 bytes, a 32-bit kind at 0 (0 or 5 from that sender), the text at 45, NUL-terminated | same, 2.1 (AnyPS5 only, **rank 6**: facts only, no code or table copied) |
| Ariel answers 0 for any request, logs the text at 45 as `[system notification] <text>` and shows nothing | `system/libs/kernel_sysinfo.c:69-90` (decision N1-B) |
| The launcher's overlay plane over a title has **one writer**, the HUD thread: the HUD, the Home menu's layer and the dialogs are drawn there, on the CPUs outside the title's mask 0x1FFF at nice 10, never costing the title | `shell/launcher/hud_live.h:1-40`; the author's rule of 2026-11-17 |
| The homebrew scheduler already marks each registered app as an "installed" event in the launcher's state, "for the UI track's notification" | `shell/launcher/launcher.c:550-560`; `docs/PS5-ALIGNMENT.md:411` (ShadowMountPlus posts its notification, level 4) |
| libSceNpTrophy2 unlocks trophies in the runtime; the unlock callback a title registers is never called | `system/libs/np_trophy2.c:60, 123-137`; `docs/PS5-ALIGNMENT.md:354` |
| The list: PS button, control center, **Notifications**; "your most recent notifications at the top"; one opened by selecting it; the square button deletes the one highlighted; the options button, **Delete All Notifications** | Sony support, "How to check or delete notifications on PS5 consoles", `playstation.com/en-us/support/account/manage-notifications-ps5/`, read 2026-12-22 (level 4) |
| Settings > Notifications: **Allow Pop-Up Notifications** ("see pop-ups for notifications on screen"), **Show Preview**, **Play Sound**, **Haptic Feedback** (only with a vibration level set), **Display Time** ("how long you see a pop-up before it disappears"; its values not stated) | same |
| Pop-ups are set **per type**: each can "turn off automatically while you're playing games, watching videos, during broadcasts, or any combination of the three". The types include **Trophies** ("See when you earn trophies"), Downloads and Copies, Uploads, Messages, Game Invitations, From PlayStation and others | same |
| **Do Not Disturb**: control center, Notifications; mutes all notifications; pop-ups do not appear "until you log out of or restart your PS5 console, or until you turn off Do Not Disturb" (no timer stated) | same |
| A trophy earned: the console has the Trophies notification type above; trophy auto-captures (Settings > Captures and Broadcasts > Auto-captures > Trophies: screenshots, videos, by grade) are a separate setting. The page does not describe the pop-up itself | Sony support, "How to earn trophies on PlayStation consoles", `playstation.com/en-us/support/games/how-to-earn-trophies-on-playstation--consoles/`, read 2026-12-22 (level 4) |
| **No source** for: where on the screen a pop-up appears; the Display Time values; the pop-up's look | neither page states them |

## Options

### 1. The model: who keeps the notifications

| | Model | Note |
|---|---|---|
| **A** (recommended) | One store in the launcher (`shell/launcher/notify.h`, main's): each entry a **source** (system, a title id), a **type** (the console's pop-up types that apply to Ariel: Trophies, Downloads and Copies, the title's own; Ariel's for its system events: USB drives, reports, settings), a **kind** (info, result, error, progress), a **key**, a **title** line and a **text** line, a **time**, a **seen** flag. A post with the key of an entry still in the store **updates it in place** (a USB drive's reading, a copy, a report: one entry going from "reading" to its result, not three). Bounded: the newest N (64, Ariel's bound) kept, the oldest dropped | The system keeps notifications and shows them, as the console's control center entry implies; every poster of today becomes `note_post(key, kind, title, text)` |
| B | Keep the toast and give it a queue only | Fixes the lost results; no list, no title's notifications; a step towards A, not an end |
| C | Each feature draws its own message | What grows today; nothing to look back at |

### 2. Where the store lives

| | Where | Note |
|---|---|---|
| **A** (recommended for now) | The launcher's memory, for the session (lost at a restart) | No format is invented while the console's `notification.db` schema is unknown |
| B | A file under `<root>/system_data/priv/mms/` in Ariel's own text format | Survives a reboot; an Ariel format beside the console's files; replaced if the schema is found |
| C | `notification.db` in the console's schema | Closest, but the schema has no source: wait for one (`research/appdb-schema.md` section 6, its open gaps) |

### 3. A title's notification reaches the launcher

| | Channel | Note |
|---|---|---|
| **A** (recommended) | A small ring in the dialog page (`system/libs/dialog_page.h`, the memfd in `ARIEL_DIALOG_FD`): `sceKernelSendNotificationRequest` copies the text at 45 (cut to the ring's slot, a NUL kept) and the kind at 0 into the next slot, a sequence count after the page's own rule; the launcher reads new slots each turn. The log line stays | The page is already the title-to-system UI channel; one writer (the runtime), one reader (the launcher); the console's libkernel too only hands the request to the system |
| B | A memfd of its own | One more descriptor and mapping per title for a few bytes |
| C | The launcher parses the run log | Fragile; the log is a diagnostic, not a contract |

Requests with no text (fewer than 46 bytes, no NUL) are logged as today and not shown.

### 4. The banner (UI track: look and timing)

| | Rule | Note |
|---|---|---|
| **A** (recommended) | One banner at a time, a queue behind it, an update to the entry shown redraws it in place; each shown for the user's **Display Time** (the console's setting; its choices and default are Ariel's until a source gives them, today's 2.4 s the shortest) and then marked seen; **Show Preview** off shows the type and source without the text. Placed in a screen corner the HUD is not in (the HUD's corner is the user's, `hud_corner`); the place, size and motion are the UI track's in `DESIGN.md` | No result lost; the HUD and the banner never overlap |
| B | Today's toast place (bottom centre), queued | Covers the rows' foot and the hints band; not where a console's pop-ups usually are (no source either way) |

### 5. Over a running title

| | Rule | Note |
|---|---|---|
| **A** (recommended) | The HUD thread draws the banner in its layer (the plane's one writer), composed like the HUD under the Home menu; same CPUs, same nice, nothing on the title's GPU queues, dropped updates rather than a wait (`hud_live.h`). The console's settings decide what pops up: **Allow Pop-Up Notifications**, each type's "turn off while playing games" (the video and broadcast cases have no counterpart in Ariel yet) and **Do Not Disturb** from the Notifications entry, kept until the user turns it off or the console restarts (Ariel has no log-out). A notification not popped up still goes to the list | The console's own settings (Sony support, read 2026-12-22); the HUD rule keeps the cost on the system's side |
| B | Nothing over a title; held until the system screens come back (today's USB rule, extended) | No cost at all; a title's own notification would show only after the title ends |

The defaults (every type on, Do Not Disturb off) are not stated by the page: Ariel's. Play Sound and Haptic Feedback wait for the audio and the pads' rumble on the system side.

### 6. The list

| | Where | Note |
|---|---|---|
| **A** (recommended) | A "Notifications" row in the Home menu over a title (the control center's entry) and the same page reachable from the system screens (the UI track picks the place in the existing grammar); newest first, one opened by selecting it, Square deletes the one focused, Options then "Delete All Notifications", Do Not Disturb at its head; unseen ones marked (Ariel's) | The console's control center entry and its buttons (Sony support, read 2026-12-22) |
| B | Only on the system screens | Simpler; nothing to look back at during a game |

6A's place is amended (2026-12-23, "Amendment 1" below): a bell button, not a Home menu row nor a page.

### 7. Order against the release

| | | Note |
|---|---|---|
| **A** (recommended) | Step 1 (the store with the queue, today's posters moved, the toast drawn as now) before the release if the author counts the lost results as a defect; the rest after it | Step 1 changes no look and no API outside the launcher |
| B | All after the release | Today's toast stays as it is in 0.1.0 |

### 8. Who writes what

Main: `notify.h` (the store and its rules: keys, kinds, bound, seen), the dialog page's ring and
the runtime's post (3A), the trophy post (step 6). UI track: the banner and the list's drawing,
the queue's timing and placement (`DESIGN.md`, `PRODUCT.md`), Settings > Notifications' rows. Today's
posters move to `note_post` in the step that makes the store (main, with a note to the UI track for
the UI-owned files among them, `usb_sign.h` the first).

## Recommendation

1A, 2A, 3A, 4A, 5A, 6A, 7A, ownership as in point 8. The PS5 part is the console's own model (the
system keeps notifications and lists them in its control center; a title asks for one through
libkernel and the system shows it; the settings, Do Not Disturb and the list's buttons as Sony's
support page gives them, read 2026-12-22); the place, the Display Time values and the look have no
source and are Ariel's.

## Steps

1. **CPU, the store (main).** `shell/launcher/notify.h` with 1A; the five posters moved to it; the
   toast draws the store's current banner, its look unchanged. `notify_test`: two posts within
   2.4 s both shown, one after the other; a keyed update in place (USB reading then result: one
   entry); the bound (65 posts keep the newest 64); seen after its time. Controls: the old
   replacement (the second post erases the first) fails the first case; a key ignored (two
   entries) fails the second.
2. **The banner (UI track).** Its component in `DESIGN.md`, the corner rule against the HUD's,
   previews for the author before the commit (`captures/notify/`).
3. **A title's notification (main).** The dialog page's ring (3A), `sceKernelSendNotificationRequest`
   posting to it; `dialog_test` cases: a request with text reaches the launcher's store once, one
   with no text does not, a wrapped ring loses the oldest only; control: the sequence count not
   checked reads a torn slot. Before it: the console's on-screen behaviour read from a source, or
   marked Ariel's.
4. **Over a title (UI track).** The banner in the HUD thread's layer (5A); CPU test of the
   composition with the HUD and the menu; the board in the author's batch (a title that sends a
   notification, the HUD on, the banner and the HUD apart, no change in the title's frame times
   beyond the HUD's own noise).
5. **The list (UI track).** The Home menu's row and the page (6A); `pad_ctl` navigation.
6. **Trophies (main).** A notification of type Trophies on each unlock (the console's type "See when
   you earn trophies", level 4; the trophy's name and grade from the title's package,
   `np_trophy2.c`), so the same settings, Do Not Disturb and list apply. The pop-up's content
   beyond the name and grade has no source: Ariel's. Auto-captures stay out (no capture exists).
7. **Persistence** only if 2B or 2C is chosen.

## To decide

1. The model: **A** one keyed store in the launcher; B a queued toast only; C per feature.
2. Where it lives: **A** memory, for the session; B Ariel's file; C wait for `notification.db`'s schema.
3. A title's notification: **A** a ring in the dialog page; B its own memfd; C the run log.
4. The banner: **A** one at a time, queued, in a corner apart from the HUD; B today's place, queued.
5. Over a title: **A** drawn by the HUD thread, under the console's settings (pop-ups on / off, per type "off while playing games", Do Not Disturb); B held until the title ends.
6. The list: **A** in the Home menu over a title and on the system screens; B system screens only.
7. Release: **A** step 1 before 0.1.0 if the lost results count as a defect; B all after.
8. Ownership as in point 8.

## Amendment 1 (2026-12-23): the list behind a bell, not a row

Step 5's first placement followed 6A as written: a "Notifications" row in the Home menu and a
"Notification list" category in Settings. The author turned both down before they were committed:
the primary menus grow too much. In their place, the author's: a bell button beside the power
button with an unseen counter, which expands the list in a panel when pressed. On the system
screens the bell is on the bar, left of the power button; over a title it is in the Home menu, in
the same corner (Up from Resume). The banner's Home cue opens the bell's panel on its notification
in every place: the bar's with no title open, the Home menu's over Home with a title kept open and
over a title. The list's rules (newest first, Do Not Disturb at its head, Square, Options then
"Delete All Notifications", the unseen mark) are 6A's, unchanged; the Home menu's seven rows and
Settings' nine categories are unchanged. No source gives the console's place for the list in
these terms beyond the control center's entry (point 6): the bell, its counter and the panel are
Ariel's look (`DESIGN/components.md` "Notification bell", `DESIGN/screens.md` "The notification
list").
