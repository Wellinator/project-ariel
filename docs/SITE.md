# The project website

The site track's document (branch `site`, folder `D:\BC-250\Project Ariel-site`). The site is
one static page, `site/index.html` (HTML, CSS, a little JavaScript; no framework, no build step),
served by GitHub Pages. Its design brief, with the direction contract, is
`.impeccable/surfaces/site-index-html.md`; the visual system it adapts is `DESIGN.md` (the UI
track's, not rewritten here).

Status (2026-12-23): served once the repository is public and Pages is on, both the author's steps
("Requests to other tracks"). The tabbed page below replaced a four-page draft and a single download
page (the author, 2026-12-20).

## The page

Mode Operate: the visitor gets ArielOS onto a USB drive, sees what runs, and reports what does
not. One page in the launcher's grammar: the official lockup with the orbit top left
(`shell/design/brand/ariel-lockup.svg`, inlined) with the tagline "Your BC-250, as a small
console." small beside it, a GitHub link top right, and the launcher's top tabs:

| Tab | What it holds |
|---|---|
| Home | "ArielOS", one sentence, the newest build's mint Download; the launcher carousel; "In game, on the board"; the FSR 3 comparison; "What's new" |
| Download | the builds: the newest on one glass panel, earlier ones listed |
| Compatibility | how far each title gets, four levels, filters, a link to Report a problem |
| Install | a vertical trail of four steps and a Play end node; "Good to know" beside it |
| Source | the repository, the MIT licence and THIRD-PARTY.md, Noto Sans under the OFL |

**Report a problem** is a fifth section, not a tab: reached from the footer and from the
Compatibility tab (`#report`).

The tabs (`site/js/tabs.js`): one section shown at a time; the current tab filled with the
surface line, ink text, as the launcher draws a current tab (`DESIGN/components.md`, "Current,
not focused"); mint stays for focus. The address keeps the section (`#install`), so a link
opens one; a click replaces the hash (`history.replaceState`), a hash change shows its section,
moves focus to its heading and scrolls to the top. Without JavaScript every section is shown one
under the other. Under 760 px the five tabs scroll in a row whose right edge fades, the current
tab kept in view.

## Home

- **The hero.** `h1` "ArielOS", the sentence "Boots the BC-250 straight into a console launcher.
  Write it to a USB drive, power on, play the games you own.", and beside it the newest build's
  Download (`site/js/release.js`, `latest()`): mint while there is an image, its date, size and
  file kind under it and a link to all builds; otherwise a glass pill "Follow on GitHub"
  (no build), "Builds on GitHub" (error or limit) or "Open the newest build" (a build without an
  image).
- **The carousel "Inside the launcher"** (`site/js/tour.js`): Home, Library and Settings
  captured on the board. A scroll-snapped track (swipe, trackpad, arrow keys on the focused
  track), the three names with one line each under it, previous / next arrows; the scroll
  position decides the current name. No autoplay. Accessibility: `aria-roledescription`
  carousel / slide, the arrows use `aria-disabled` at the ends (not `disabled`, so focus stays),
  a polite live region says the slide reached after a user move, the slides off screen are
  `aria-hidden`. Under 760 px the next capture peeks in (columns of 86 %), the arrows and the
  descriptions hide, and the cropped captures are served. Reduced motion: the scroll jumps.
- **"In game, on the board"**: Minecraft, Resident Evil 4, Hollow Knight: Silksong and Dead
  Cells, two by two (one column on a phone), each frame drawn by the board at the game's own
  1920 x 1080, with a link to the Compatibility tab. A title that reaches only its menu
  is not featured, and the Home capture has Minecraft focused (the author, 2026-12-20).
- **"From 720p to 4K with FSR 3"** (`site/js/compare.js`; the author, 2026-12-31): one scene of
  Astro's Playroom without and with FSR 3, a line dragged between the two. The line is a native
  range input over the picture, so the mouse, touch (a vertical swipe still scrolls the page) and
  the arrow keys come with it. "Close up" (first) shows a part of the 4K picture at its own
  pixels, where the difference is seen; "Whole picture" shows it all, made smaller. Under 760 px
  the close up is a square cut around Astro. Each half's name is cut with its half, so it never
  lies over the other picture. Without JavaScript the close up stays split in the middle. The text says
  it is in development and in no release: change it when a release has it.
- **"What's new"**: a fixed list written in the HTML, edited by hand for each release (the
  author, 2026-12-20, chose fixed over the release notes); eight items, sources below.

### What's new: the items and their sources

| Item on the page | Commits | Checked on the board |
|---|---|---|
| Sony controllers over USB: DualShock 4 with touch pad click and Create; DualSense "in, not yet tried" | 2026-12-19 | DualShock 4 passed 2026-12-19; DualSense never tried |
| More USB gamepads through the SDL controller database | 2026-12-20 | no |
| Frame limiter: 30 or 20 fps from the Home menu or the title's Options | 2026-12-20 | seen on the board 2026-12-24 (the author) |
| Error reports: save a report to the USB drive when a game stops with an error | 2026-12-19 | passed 2026-12-19, image of the same day |
| USB loading sign: a pulsing USB icon, then a message | 2026-12-19 | seen on the board 2026-12-24 (the author) |
| Performance HUD: three sizes, four corners, opacity | 2026-12-18, 2026-12-19 | seen on the board 2026-12-24 (the author) |
| GPU clock and temperature limit rows in Settings > Advanced, with a risk warning | 2026-12-18 | not recorded |
| About in Settings > System: version, credits, licences | 2026-12-19 | seen on the board 2026-12-24 (the author) |

The items not checked on the board are listed for the author to confirm ("Requests to other
tracks").

## The download

The Download tab and the Home button are filled at page load from the GitHub API, so a new
build appears with no change to the page (`site/js/release.js`). Every published
release, pre-release or not, is listed; the Home button's line says "Release", or "Daily build" for a
`daily-*` tag (until 0.1.0 every one was called a daily build).

- One request, `GET https://api.github.com/repos/Wellinator/project-ariel/releases?per_page=10`,
  `Accept: application/vnd.github+json`; drafts are never visible to it and are filtered anyway.
- The image is the first asset whose name ends in `.img`, `.raw` or `.iso`, optionally `.xz`,
  `.gz`, `.zst` or `.zip`. Its SHA-256 is the asset's `digest` field (GitHub computes it for
  every uploaded asset). The GPL sources are the first other asset whose name holds `source`,
  `gpl` or `legal`.
- **The newest build**, on one glass panel: a "Latest" chip and the date, the tag as its name,
  the size and file kind (`.img.xz`), the mint Download, links to the release notes (the
  release's page) and the GPL sources, and the full SHA-256 with a Copy control (the clipboard,
  or the hash selected when there is none; a live region says which).
- **Earlier builds**: up to four more, one line each (name, date, size, Notes, Download), and a
  link to all builds on GitHub.
- **States**: loading ("Checking GitHub for builds."); ready; none (an empty list, or 404 while
  the repository is private: "Follow on GitHub"); limit (403 or 429 with
  `x-ratelimit-remaining: 0`; GitHub allows 60 unauthenticated requests an hour per address);
  error. One answer (slimmed to the fields used) is kept in `sessionStorage` for ten minutes.
  The releases link is static, so it works in every state and without JavaScript.

What a build needs for the page to show it fully: a published (not draft) release on
`Wellinator/project-ariel`, the image attached as `<name>.img.xz`, the GPL source bundle
attached beside it (the page says every build carries it: a requirement on whoever makes the
release, site track decision 2026-11-18), and a `compatibility.json` with the titles tested on that build, when any were
("Compatibility"). Tags are `v<version>` (Semantic Versioning, `docs/DECISIONS.md` 2026-12-20;
the first public release is `v0.1.0`); the page shows any tag as it is. The test answers use
`daily-YYYY-MM-DD`, which the page treats the same way.

## Compatibility

Four levels, as the page's legend defines them (`site/index.html`, `#compat`):

| Level (`level`) | Label | Meaning | Colour |
|---|---|---|---|
| `playable` | Playable | plays from start to end without a serious problem | green `#9BDB7E` |
| `ingame` | In-game | gets into the game; it has problems, or was not played to the end | sand `#E3CFA2` |
| `menu` | Menu | reaches the title's menus, not the game | amber `#F2B84B` |
| `nothing` | Doesn't start | stops before its first screen | red `#F2726B` |

The lower three are the HUD's colours (`DESIGN.md` front matter `hud-heat`, `hud-held-2`,
`hud-held-3`; `DESIGN/foundations.md`, "The performance HUD's colours"). The green is a new site
colour, intentional (the author, 2026-12-20); `impeccable detect` flags it as outside
`DESIGN.md`. Mint stays focus only. Each level also has a meter of four bars, as many filled as
the level, so the colour is never the only signal.

The data (`site/js/compat.js`): additive, one `compatibility.json` per release holding only the
titles tested on that build (the author, 2026-12-20: "sim, pode mudar", over one full list per
release). Release asset
downloads carry no CORS header (checked 2026-12-20 with curl: the API's asset redirect has
`Access-Control-Allow-Origin`, the release-assets host it leads to does not), so a browser
cannot read the files from GitHub. The Pages workflow therefore merges every release's
`compatibility.json`, oldest first, the newest line per title winning (the key: the id, else the
title), into one `site/compatibility.json` before the upload, and the page reads it same-origin.
Each row shows the build and the date it was last tested on, so an old result reads as old; a
title retested with a new level is just listed again in the newer release. A release's file:

```json
{ "build": "<tag>", "tested": "YYYY-MM-DD",
  "titles": [ { "title": "...", "id": "PPSA00000", "level": "playable|ingame|menu|nothing", "note": "..." } ] }
```

`build` defaults to the release's tag and `tested` to its publication date; a line may carry its
own. The merged file is `{"titles": [ ... ]}` with `build` and `tested` on every line. A file that
is not JSON, or a line without a name or a known level, is skipped with a workflow warning (the
merge checked on 2026-12-20 with three sample files: a newer line won, a bad file and a bad line
were skipped).

The list is sorted by level, then by title; filter buttons with counts (`aria-pressed`) show one
level; the subtitle names the build and the test date. States: loading; ready; none (404 or no
valid title: "The compatibility list comes with the next build."); error. The list's content is
not decided: a draft exists, awaiting the author.

## Install

A vertical trail, four numbered steps and a Play end node, the line running node to node; the
warnings sit inline in the step they belong to; "Good to know" (No games inside, Early software,
Other builds) is beside the trail from 1200 px up and under it below. The "Not a PS5" item was
removed (the author, 2026-12-20: some BC-250 boards can unlock compute units and clocks); the
same claim is still in `README.md`, "What Ariel is not" ("Requests to other tracks").

## Report a problem

`site/js/report.js`, section `#report`:

1. The visitor drops the report zip from `ARIEL-REPORTS` on the USB drive, or its `report.txt`
   (a file input under the drop zone, so the keyboard and a click work too). The file is read
   in the browser only: a minimal zip reader (the end of central directory, the central
   directory, the local header; `report.txt` stored, or deflated through
   `DecompressionStream("deflate-raw")`).
2. `report.txt`'s `key: value` head is parsed: `code`, `summary`, `title id`, `title name`,
   `title version`, `image commit` (written by `shell/ariel_report.c`, `field()` calls around
   lines 1715-1758). Values the writer uses for "missing" (`not in param.json`, `not found ...`,
   `unknown-title`) are treated as empty. A file with neither code nor title id is refused.
3. With a title id (`[A-Z]{4}\d{5}`) and a code, the page asks GitHub's search API
   (unauthenticated, 10 requests a minute: GitHub's REST docs, "Search", rate limit) for open
   issues holding both. If there are some, it lists them with "Copy the report" and "Open a new
   issue anyway"; if there are none, it offers "Open the issue on GitHub"; if the search fails,
   it says so and adds a link to the open issues.
4. The issue link opens the form pre-filled by URL: `template=title-compat.yml` (or
   `bug-report.yml` without a title id), title `[Title] <id> · <code> · <name>` (or
   `[Problem] <code> · <summary>`), `title_id`, `title_version`, `error_code`, `image`, and
   `report` as a ```` ```text ```` block. A link over about 7000 characters puts the report in
   the clipboard instead and says so. The zip itself stays a manual drag into the form: GitHub
   takes no attachment by URL.

Not verified yet: whether GitHub pre-fills a dropdown from the URL (the repository is private,
so the forms could not be tried from outside). Local tests use `?search=<saved answer>` on
localhost only.

### The issue forms and the duplicate check (`.github/`)

- `.github/ISSUE_TEMPLATE/` came from `main` (2026-12-20) and was changed here: the intro links
  to the site's Report a problem page; the Title compatibility title pattern is
  `[Title] PPSA00000 · AR-000 · `; the report field asks for report.txt's text, then the zip
  dragged in.
- `.github/workflows/issue-duplicates.yml`: on `issues: opened` with the `title-compat` label,
  it reads the form's Title id and Error code (or the issue title), searches open issues with
  both, and when there are others comments with the list and adds `possible-duplicate`. It never
  closes an issue: a person decides.

## Publishing

`.github/workflows/pages.yml` uploads `site/` to Pages on a push to `main` that touches `site/`
or the workflow, when a release is published or edited, and by hand. Before the upload it takes
every non-draft release's `compatibility.json` (`gh api --paginate`) and merges them into
`site/compatibility.json` ("Compatibility"); without any the tab says the list comes with the next
build. A build without a new list needs no deploy: the Download tab
reads the API in the browser.

The author's one-time steps: make the repository public, then Settings > Pages > Source: GitHub
Actions. GitHub Pages on a private repository needs a paid plan, and even then the page's
anonymous API calls would see no release: the page needs the repository public.

### Local testing

Serve a copy of `site/` with `python -m http.server`, with saved answers in a `mock/` folder
beside it (not versioned): several builds, no build, a compatibility list, a search answer, a
sample report zip. The overrides work only on `localhost` / `127.0.0.1`: `?api=` (release.js),
`?compat=` (compat.js), `?search=` (report.js). Desktop widths are captured with headless
Chrome; phones through an iframe harness, since headless Chrome will not lay out below about
500 px.

## Content inventory: every claim and its source

| Claim on the page | Source |
|---|---|
| ArielOS boots the AMD BC-250 straight into a launcher; write it to a USB drive, power on, play the games you own | `README.md`, "What is Ariel?" |
| The launcher's screens: titles in one row, the last played first; Library a grid; Settings rows explained beside them | the captures ("Images"); `DESIGN.md` |
| Four titles in game on the board | the frames ("Images"), 2026-12-20 |
| FSR 3 makes a 3840 x 2160 picture from Astro's Playroom at 1280 x 720 on the board (set by the `render-size` patch; the game's own size is 3840 x 2160); in development, in no release | the pair ("Images"), 2026-12-31, chosen by the author; the frame generation track's `TODO/frame-gen.md`, step 8 |
| What's new, eight items | "What's new: the items and their sources", above |
| The first public release is 0.1.0 | `docs/RELEASE-NOTES-0.1.0.md`; until it, "daily builds only" (the author, 2026-12-20) |
| The compatibility levels and the list | the author, 2026-12-20; the list from `compatibility.json` |
| Write the image with Rufus (DD mode if asked) or balenaEtcher; both take the `.img.xz` as it is; the whole drive is erased | `os/README/board.md`, "Booting the board", step 2 |
| Check the SHA-256 with `Get-FileHash` or `sha256sum` | `os/README/board.md`, step 1 |
| Boot from the drive with the firmware's boot menu or boot order | `os/README/board.md`, step 5; `os/README/hardware.md` |
| The first boot gives the rest of the drive to a games partition; the board's own SSD is left as it is | `os/README/storage/games-and-live-disk.md`, "The live disk's games partition"; `os/README/board.md`, "Nothing on the board's NVMe changes" |
| `ARIEL-GAMES` takes one folder per game with its `eboot.bin` and `sce_sys/param.json`, written by a PC | `os/README/storage/games-and-live-disk.md` |
| Games can also sit on a second USB drive in exFAT, FAT32 or NTFS | `README.md`, "What works today"; `os/README/storage/usb.md` |
| If Windows offers to format a partition, Cancel: it is `ARIEL-DATA`, which holds the saves | `os/README/board.md`, step 3; `games-and-live-disk.md` |
| You need the board with its power supply, a monitor, a USB gamepad and a USB drive | `os/README/board.md`, step 5; `README.md` |
| No games, keys or console firmware, never; games you own and dumped from your own console | `README.md`, "What Ariel is not" |
| A few PS5 titles run from the launcher unmodified; others brought up one missing library at a time | `README.md`, "What works today" |
| The launcher saves a report to `ARIEL-REPORTS`; its fields | `shell/ariel_report.c`; 2026-12-19 |
| MIT; a few files keep their own licence; each build carries the GPL sources of the image's kernel and packages | `LICENSE`, `THIRD-PARTY.md`; site track decision 2026-11-18 |
| Noto Sans under the SIL Open Font License | `site/fonts/OFL.txt` ("Images") |
| Not affiliated with AMD or Sony Interactive Entertainment | site track decision, 2026-11-19 (a disclaimer) |

Words the site never uses: the "compositor" claim the author ruled out (2026-11-18), any claim
of speed or compatibility beyond this table and the compatibility list.

## Images

Real captures from the board, title art included (the author, 2026-12-20: "não tem problema usar
as imagens dos títulos"; it replaces the rule of 2026-11-18, only the SDK's own titles). The art
belongs to its owners and the captions say so; the games are the author's own dumps. No game
files, dumps or keys. Every raster carries its origin in a `.webp.json` sidecar beside it.

| File | Origin |
|---|---|
| `site/img/home-{1280,2560}.webp`, `library-...`, `settings-...` | Launcher frames from the BC-250's 2560 x 1080 monitor, 2026-12-20, ArielOS image of 2026-12-19, taken through the launcher's pad-control channel (`python tools/ariel.py frame ... --scale 2560x1080`; `docs/WORKFLOW/development-aids.md`): Home with Minecraft focused (frame 1), Library (frame 4), Settings > Display (frame 5). WebP via ffmpeg libwebp quality 84, 1280 wide (Lanczos) and 2560. The PNGs stay in `private/frames/nav/site-shots/` |
| `site/img/{home,library,settings}-crop-{780,1180}.webp` | The same frames cropped for screens under 760 px: Home x 370-1550, y 20-890; Library and Settings x 390-1630, y 30-944 |
| `site/img/play-{minecraft,re4,silksong,deadcells}-{960,1920}.webp` | Frames of the four titles running on the board, 2026-12-20, through a headless `ariel-run` with `--pad-control` (`python tools/ariel.py frame ... --scale 1920x1080`), at the games' 1920 x 1080: Minecraft in a Survival world, Resident Evil 4 on the night trail, Silksong in the moss forest, Dead Cells in the first dungeon. WebP quality 82, 960 and 1920 wide. The PNGs stay in `private/frames/nav/site-ingame/` |
| `site/img/fsr3-{off,on}-{close-1312,close-720,whole-960,whole-1920}.webp` | Two frames of Astro's Playroom read from the title's 3840 x 2160 display buffers on the board, 2026-12-31, 2.7 s apart in one run, the game set to 1280 x 720 by the `render-size` patch (its own size is 3840 x 2160): `off`, that picture with the game's own anti-aliasing, enlarged; `on`, FSR 3's upscaler. `close-1312`: 1312 x 738 at x 1062, y 1109; `close-720`: 720 x 720 at x 1560, y 1300; both unscaled. `whole-*`: scaled (Lanczos). No sharpening or other edit. WebP quality 84. The PNGs stay in `private/frames/frame-gen/site2/` |
| `site/img/favicon.svg` | `shell/design/brand/ariel-mark-small.svg`, copied |
| The inlined lockup in `site/index.html` | `shell/design/brand/ariel-lockup.svg` |
| `site/fonts/NotoSans-Regular-latin.woff2`, `NotoSans-SemiBold-latin.woff2` | `pyftsubset` (fontTools) of `/usr/share/fonts/google-noto/NotoSans-{Regular,SemiBold}.ttf` in `ariel-dev:f44` (package `google-noto-sans-fonts` 20251201-2.fc44, the launcher atlas's font), Latin-1 plus punctuation, features kern, liga, tnum, lnum; licence `site/fonts/OFL.txt` from `github.com/notofonts/latin-greek-cyrillic` |

## Web adaptation of the design system

Carried over from `DESIGN.md`: the Aurora tokens (deep trench, abyss, foam ink, tide dim, sea
glass, the surface line), Noto Sans 400 / 600, the radii, the straight slanted light shafts
fading with depth (static on the web), the launcher's top tabs (the current tab in the surface
line), and the One Mint Rule (`DESIGN/foundations.md`). Not carried over: the 1920 x 1080 grid,
the 28 px floor, the pad hints (TV rules), and the boot animation (the page no longer opens
with it, 2026-12-20). The web's own: fluid from 390 px up, a 16 px body floor and web type
sizes, mouse, touch and keyboard first with a visible 3 px mint focus ring, tabular numerals for
sizes and hashes, mint also on the fill of the one primary action in view (the Home and Download
buttons while there is an image, the Report page's main action), the compatibility green
("Compatibility"). Reduced motion: transitions off, carousel scrolls jump.

## Requests to other tracks

Versioned here, to land on `main` with the site:

1. **main, `shell/ariel_report.c`:** make the error report text-only, or at least keep
   `report.txt`'s head stable as `key: value` lines (`code`, `title id`, `title name`,
   `title version`, `image commit`): `site/js/report.js` and `issue-duplicates.yml` parse them.
   Say in `shell/ariel_report.c` that the format is read by `site/js/report.js`.
2. **main, `README.md`, "What Ariel is not":** the "24 compute units against the PS5's 36"
   claim is wrong for boards with unlocked compute units (the author, 2026-12-20).
3. **main (optional):** a pre-filled issue link inside the report (a `.url` file), and a QR code
   on the error screen (drawn by the UI track).
4. **main, `docs/MINI-SYSTEM.md`:** line 168 says the 40 CU unlock is "untested on this board",
   while `docs/BOARD-FACTS/community-and-milestones.md` (lines 13-14, 48-53) records the author
   running 40 CUs on this board outside Ariel and an Ariel init with 40 CUs; one of them needs
   correcting.
5. **The author:** make the repository public and set Pages' source to GitHub Actions; attach
   the GPL sources and `compatibility.json` to each build; confirm the
   compatibility list; confirm the What's new items
   not checked on the board.
