# Design system: the Package Installer

Part of [Design System: Ariel system UI](../DESIGN.md), the index that also holds the design tokens (its front matter).

Recorded on 2026-12-29. The author approved the look and the recommendations on the previews (`docs/DECISIONS.md`,
2026-12-29). The words and the rules are in `shell/launcher/pkg_screen.h`, the drawing in `shell/launcher/pkg_draw.h`, its
shapes in `shell/launcher/pkg_shapes.h`; the state is the package track's (`sdk/CONTRACT-package-installer.md`), only read
here. **A text is changed in `pkg_screen.h` and in the contract**, not here: the quotes below are examples. Numbers are the
1080-line design grid.

### Where it is
- Settings > **Debug Settings**, the tenth category > Game > **Package Installer**. Settings' header, sheet and hints stay.
- Settings > Storage, first row: **Installation Location**, its value the place chosen. It opens the choices, which the
  installer's Options open too; back returns to where it was opened from.

### Layout
Settings' own three columns.
- **Left list** (x 96, 380 wide): the label's line at y 185, the first entry at y 244, one entry each 76 px. The sources in the
  drives' order, each with its number of packages at the right (none while it is not known), then, 24 px further, **Queue**,
  only while it has a job. Nine entries fit above the hints; more scroll.
- **Heading** (y 182), over the rows: the source's name, or its path cut to fit; at the right, its status ("Reading", "Not
  answering"), with the warning mark when something is wrong.
- **Rows** (x 520, 720 wide, from y 244): six whole and the seventh fading out. A list longer than that has the position bar.
- **Panel** (x 1288, 536 x 640, Settings' preview sheet): about the row or the source in focus. From the top: the picture
  (192 px; 128 when the text needs the room), the name (Title), one line of facts (Label, dim), the progress bar with what it
  does and the percentage, paragraphs 16 px apart (what matters in ink, the rest dim). At its foot, ending at y 783, up to
  three facts of 40 px over a 1 px rule: where from, where to, the free space.
- **Options** opens under its row, or over it when it would reach the hints: items of 56 px. An item that cannot be used is dim
  and its value says why.
- **A question** takes the rows' place, the safe answer focused; the panel keeps showing what it is about.

### Components
- **Package row** (96 px tall, one each 104 px): Settings' row, taller for a **72 px picture** 12 px inside it (12 px corner). The
  name (Body) at x 624, cut 20 px before the value; the value (Body, dim) at the right. A file's name is cut in its middle, so
  that its end, which tells two files apart, stays. Focus is Settings': the mint fill and the ring, drawn over the next row. A
  row that cannot be installed has a dimmer fill, a dim name and its picture at half strength; it still takes the focus, since
  the panel says why. With no picture, the empty tile with a box. While it is worked on, a 6 px bar 81 px from the row's top,
  from the name to the value's end.
- **Position bar:** how far a list has moved. 4 px wide, round ends, the track in `line` and the part in view in tide-dim, at
  least 32 px of it. Drawn only when something is out of view; it never takes the focus. Beside the rows at x 1258, 616 tall;
  beside the left list at x 494, 700 tall.
- **Padlock disc:** a package that is there but closed to Ariel. A 32 px disc in the ground's colour, 6 px past the picture's
  bottom right corner, with a 20 px padlock in ink; in the panel 56, 12 and 34. Never alone: the row's value and the panel say it
  in words.

### States
| State | What is shown |
|---|---|
| The drive is being read | file names, faint, no values; "Reading" in the heading |
| A game open behind Home | nothing is read until it is closed: no rows, "Paused while a game is open" in the heading; a location not known yet says "Paused" |
| Can be installed | its size; "PS4 · " before it for a PS4 game |
| In the queue | "Next", its place, or "Waiting to delete" |
| Working | "Installing 34%" and the bar; "Checking", "Finishing" and "Deleting" with a segment that moves |
| A title is running | "Paused" |
| Installed | "Installed" |
| Cannot be installed | the reason in a few words; the whole reason in the panel |
| The last try failed | "Failed", or "Interrupted" when the game may be there; the panel says why, with the figures when they are known: "Not enough space on USB drive 2: 48.2 GB needed, 12 GB free." |
| The location is not there | its name and "Not connected"; Change Location offered |
| The location could not be read | "Not read", and "The location could not be read. Choose one.": not an absent drive, whose name would be known |
| No package | where to put one |

A confirm does nothing for half a second after what it would do changed under the focus.

### Notifications
One for each job's end, the package's name as the heading and one short line. The banner's rules are
DESIGN/components.md "Notification banner"; these add two marks (`shell/launcher/notify.h` `enum notif_mark`).

| End | Mark | Line |
|---|---|---|
| Installed | the game's picture, from memory; the download icon until the library holds it | "Installed on the internal SSD" |
| Cancelled | the download icon | "Installation cancelled: nothing was kept" |
| Failed | the warning triangle | "Not installed: " and the reason |
| May be there | the warning triangle | "Interrupted at its end: look in the Library" |
| A file deleted, or not | the download icon; the triangle when it failed | one sentence, no heading |

- The end of an installation waits at most 3 s for the library to be read again, so that its picture comes with it.
- Over a running title and in the bell's panel they read the same: heading, line, mark.
- **A drive plugged in: one banner.** Packages alone: "11 packages on USB drive 1" and, under it, the path of the page. Games
  alone: as before, "3 titles on USB drive 1". Both: "3 games and 11 packages on USB drive 1", one sentence and no path. The banner
  waits at most 5 s for the packages' count, then tells the titles alone, and that mount's packages are not told later.
  Nothing new is said over a running title.
- In the bell's panel, a drive's row begins with what was found, and the type's name stays at the right: the count is the part
  that must not be cut.

### A game Ariel cannot run
A PS4 game can be installed and cannot be started (`shell/launcher/home.h` `title_cannot_run`, the only place that decides).
- **Its page:** Play stays in its place, dim, and never takes the focus, which begins on the next button. Over the buttons,
  "Ariel cannot run PS4 games yet." in ink and, 24 px after it, the facts in dim: "PS4 game · 21.6 GB on the internal SSD".
- **Everywhere a title starts** (Home, the page, the launcher's own starts) it is refused with one notification, the game's name
  and picture over the same sentence; asked again, it is the same notification. On Home and in the
  Library the line under its name is that sentence, before any press. Home shows no "Play" hint for it; the Library's
  is "Select".
