---
version: 1
slug: "site-index-html"
primary_target: "site/index.html"
related_targets: []
---

Scope: the project's one public page on GitHub Pages (`site/index.html`, static HTML/CSS/JS, no
framework, no build step). Mode Operate: the visitor gets ArielOS onto a USB drive, sees what
runs, and reports what does not. One page in the launcher's grammar: top tabs Home, Download,
Compatibility, Install, Source, one section at a time (`site/js/tabs.js`), plus a Report a
problem section reached from the footer and the Compatibility tab. Replaces the download page
that opened with the boot animation (the author, 2026-12-20). Content, behaviour and sources:
`docs/SITE.md`.

Audience and job: a BC-250 owner, or someone about to buy one. In seconds: what ArielOS is, that
it really runs (the launcher's own screens and four games, captured on the board), the newest
daily build and how to put it on a USB drive and boot it. Then: how far each title gets, and a
short path from a saved error report to the right GitHub issue. Secondary: the source.

Truth: every claim has a row in `docs/SITE.md` ("Content inventory", "What's new: the items and
their sources"). Build data comes only from the GitHub API at page load (no version, size or
date written in the page); the compatibility list only from the releases'
`compatibility.json` files, merged by the Pages workflow (the newest line per title wins; each
row names the build it was tested on). "What's new" is the one fixed list, edited
per release (the author, 2026-12-20). Title art appears only inside real captures from the board
(the author, 2026-12-20, "não tem problema usar as imagens dos títulos"); no keys, no game files.
A report the visitor drops is read in the browser and never sent by the page.

## Direction contract

THESIS: the page is the console's Settings. It is laid out the way the launcher is: a lockup top
left, the top tabs, one section at a time, rows on glass with a 1 px surface line. A visitor who
has seen the console recognises it; one who has not learns its grammar before buying in.
Refuses the dev-tool landing (split hero, three feature cards), the release-table download page
and the long scroll of every section at once.

OWN-WORLD: DESIGN.md's Aurora carried to the web: deep-trench ground lit just under the surface,
straight slanted light shafts fading with depth (static), foam ink, tide-dim secondary text,
sea-glass panels and rows with a 1 px surface line, the current tab filled with the surface line,
Noto Sans 400 / 600 only, tabular numerals for sizes and hashes, mint only on focus and the one
primary action in view (the One Mint Rule), rounded captures framed by the surface line. One
intentional addition: the compatibility green `#9BDB7E` beside the HUD's sand, amber and coral
(`impeccable detect` flags it as outside DESIGN.md; the author's choice, 2026-12-20).

STORY: Home: the name, one sentence, the mint Download of the newest build; the launcher's Home,
Library and Settings in a carousel; four games in play on the board; one scene
without and with FSR 3; what's new. Download: the
newest build in full, earlier ones below. Compatibility: four levels, filtered. Install: a trail
of four steps to Play, the warnings where they bite. Report a problem: drop the zip, see the
existing issue or open a filled one. Source: the repository and the licences.

FIRST VIEWPORT: the lockup with the orbit top left and the tagline "Your BC-250, as a small
console." small beside it; the tab pill centred (Home current), the GitHub link top right. Under
them "ArielOS" and the sentence on the left, the mint Download with the build's date, size and
file kind on the right. The carousel's first capture (Home, Minecraft focused) fills the width
below, its names and arrows under it. Under 1080 px the tabs drop to their own row; under 760 px
they scroll with a faded edge and the next capture peeks in.

FORM: dealt structure seed `seed:e6c24d0fc87f4e60`, the author's pick of 2026-12-20, as first
recorded for the boot opening; the structure built is the Settings-style tabbed page (the
author, 2026-12-20).

Signature interaction: the launcher's tabs on the web. A tab shows its section alone, keeps it
in the address (`#install`) so a link opens it, moves focus to the section's heading and the
view to the top; without JavaScript every section is shown in order. Second: the carousel, a
scroll-snapped row moved by swipe, arrow keys or the arrows, its names marking the current
capture, no autoplay; a polite live region says the capture reached, the arrows are
`aria-disabled` at the ends. Third (2026-12-31): the FSR 3
comparison under the games, a line dragged across one scene, close up first, marked as in
development. Reduced motion: transitions off, scrolls jump.

FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance

## States

Builds (Home and Download): loading; ready with an image (mint Download, size, SHA-256 from the
API's digest with Copy, release notes, GPL sources); ready without an image ("Open the newest
build"); none (an empty list or 404 while private: "Follow on GitHub"); limit (60 an hour,
unauthenticated); error. One answer cached in sessionStorage for ten minutes; the releases link
always works, also without JavaScript.

Compatibility: loading; ready (filters with counts, the build and test date in the subtitle);
none ("The compatibility list comes with the next build."); error.

Report a problem: empty (the drop zone); reading; not a report (no code and no title id); a zip
without `report.txt`; unreadable; read (the facts: error, title, title id, version, image) and
then one of: searching; open issues found (Copy the report, Open a new issue anyway); none found
(Open the issue on GitHub, filled); search failed (the same, plus a link to the open issues); a
report too long for the link (it goes to the clipboard, the page says so).

## Open

- Making the repository public and turning Pages on (the author).
- The compatibility list's content (a draft, awaiting the author).
- Whether GitHub pre-fills a form's dropdown from the URL (untested while the repository is
  private).
