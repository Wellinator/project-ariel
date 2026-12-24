# Part III: running a PS5 title's executable on the board

The course (`docs/DECISIONS.md`, 2026-11-07): Ariel opens the title's executable itself, as the
PS5's kernel and dynamic linker do. A loader maps the SELF's segments, binds each import by NID
to Ariel's own libraries (or to the modules the title ships in `sce_module/`) and jumps to the
entry point; the code runs natively on the BC-250's Zen 2. Nothing is converted on disk: the dump
stays as it is. AnyPS5 and Kyty stay references (level 3), read, not linked
(`research/III-anyps5-arch.md`). The design is proposed in `sdk/PROPOSAL-title-loader.md`.

The record is split by step, in order:

- [Steps 1 to 3](README/steps-1-3.md): one address for the CPU and the GPU, the title's TLS in the loader's own block, `ariel-run` loading only (2026-11-07).
- [Step 4](README/step-4.md): the title's code runs, up to the first missing function (2026-11-07, started).
- [Step 5](README/step-5.md): the graphics libraries, up to the first frame (2026-11-07, started).
