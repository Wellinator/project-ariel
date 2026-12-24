---
version: 1
slug: "shell-launcher-hud-draw-h"
primary_target: "shell/launcher/hud_draw.h"
related_targets: ["shell/launcher/hud.h","shell/launcher/hud_live.h","shell/launcher/hud_bar_draw.h"]
---

Scope: the performance HUD over a running title (shell/launcher/hud_draw.h, model hud.h, thread hud_live.h). Mode: Operate. Audience: the owner at a desk or couch checking pacing, temperature and the clock they chose while playing. Task: read frame rate and the machine's state at a glance without covering the game. Constraints: CPU drawing into the overlay plane, flat quads and one coverage atlas, never costs the title; 1920x1080 and 2560x1080; mint never (focus only).

History: the panel (2026-11-18) and the top bar "C · the edges" (2026-12-18) were both rejected by the author on 2026-12-18: "monochromatic, overloaded, badly positioned, fonts out of harmony". Redesign round 2026-12-18: one design for levels 1-3 (the list returns to 0-3), colour by group plus state, fewer numbers, one corner, a harmonised type table.

Opacity (the author, 2026-12-18): one "HUD opacity" choice for the whole HUD, plate and text together, 5 steps 100 / 80 / 60 / 40 / 20 %; a row under the HUD row in the Home menu (Left/Right, seen over the title at once) and the same value in Settings > Performance, kept for the next title. The author accepts that low steps are hard to read.

## Direction contract
THESIS: the HUD is one small plate of three columns, FRAME, GPU, HEAT, read across like a table; it refuses the label-value chain where every number weighs the same, and the two far corners.
OWN-WORLD: deep-trench plate at .80, 16 px radius, no border; each column headed by a 3 px rule and its name in its group hue (frame #7CC4F4, GPU #B4A2F6, heat #E3CFA2); values foam-ink 24/600, units the same size in 24/400 tide-dim, lead value 40/600, group names 18/600 tracked caps, inline labels 18/400 tide-dim; trace a 2 px frame-blue line over a GPU-lilac area; amber #F2B84B on the temperature within 5 °C of the user's limit, coral #F2726B on the late sample, the late count and the max.
STORY: level 1 fps and temperature in one line; level 2 the three columns (fps, ms, 1% low | gpu %, MHz, CUs | °C, limit); level 3 adds p99 and latency and the frame-time trace across the plate with "N late · max".
FIRST VIEWPORT: plate at (96, 64); columns 220 px wide, 32 px apart, 28 px inside; lead values on one baseline; the trace 724 x 64 under the columns at level 3. Level 1 a 40 px fps plate with °C beside it.
FORM: structure 2 of 7 on the ordered list (three group columns on one plate); seed:460b91c2be39c5bd
FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance
APPROVED SKETCH: .impeccable/mocks/decision/hud2-columns.html (the author's pick on the decision page, 2026-12-18, "Three columns"; renders .impeccable/review/hud2/; mocks outside git). Code-led build.
