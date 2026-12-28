# Phase 3: graphics pipeline

Goal of the phase: a textured cube with depth, drawn by the SDK with PM4 written by
the game, no Vulkan. Step 1 is one flat-colored triangle, no depth, no descriptors.

PS5 model: the game owns the full graphics state (context registers) and the shader
binaries; a draw is a handful of packets. Here that means GFX10 context registers
written directly, shaders compiled offline by `tools/shaderc` (ACO, RADV's compiler).

The record is split by subject; the parts are in `README/`:

- [`README/steps-1-3.md`](README/steps-1-3.md): step 1 (one triangle), step 2 (resource descriptors), step 3 (depth).
- [`README/steps-4-5-cube.md`](README/steps-4-5-cube.md): step 4 (varyings, texture in the PS, depth as a texture), step 5 (the textured cube, offscreen and on screen, the review after 5c).
- [`README/canonical-va-ngg.md`](README/canonical-va-ngg.md): canonical addresses, the NGG vertex stage (shaderc, `.asb` v6, the board).
- [`README/blend-mips.md`](README/blend-mips.md): blending; mip levels and tiled textures (descriptors, `tools/texc`, implicit LOD, the font atlas shape).
- [`README/htile.md`](README/htile.md): HTILE (CPU and board), the occlusion count packets, and "After the cube" (why the legacy VS came first, the order of work).
