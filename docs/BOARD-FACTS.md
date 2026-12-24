# Board facts: what was measured and observed on the BC-250

Facts from real runs, with the run that showed them. Reports are in `captures/<run>/report.md`
(local, not versioned). Details and method are in the README of each phase. Add to the part that
holds the subject whenever a run shows something that is not written in a source; never put an
assumption here. The facts live in the parts below (split by subject, `docs/DOC-RULES.md`).

- [`docs/BOARD-FACTS/machine-and-clock.md`](BOARD-FACTS/machine-and-clock.md): The machine (GPU, CPU, memory, display, OS, Mesa) and the GPU clock (governor, states, locks).
- [`docs/BOARD-FACTS/hardware-memory-raster.md`](BOARD-FACTS/hardware-memory-raster.md): Observed hardware behaviour, first half: memory and caches, surfaces, rasterizer, color and depth values.
- [`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`](BOARD-FACTS/hardware-ngg-cp-shaders.md): Observed hardware behaviour, second half: the NGG vertex stage, command processor, shader compilers, system.
- [`docs/BOARD-FACTS/input-and-display.md`](BOARD-FACTS/input-and-display.md): Input devices, the page flip's EBUSY, display handover by a DRM lease, the system overlay beside a leased title's flips.
- [`docs/BOARD-FACTS/scanout-formats.md`](BOARD-FACTS/scanout-formats.md): Scanout formats and title A's display buffers.
- [`docs/BOARD-FACTS/sound-titles-image.md`](BOARD-FACTS/sound-titles-image.md): Sound devices, the folder of titles, the image's hardware, its first three board boots, and the board booting ArielOS by itself (since 2026-11-25).
- [`docs/BOARD-FACTS/community-and-milestones.md`](BOARD-FACTS/community-and-milestones.md): What the community documents (not measured on this board), board runs that mark each milestone.
