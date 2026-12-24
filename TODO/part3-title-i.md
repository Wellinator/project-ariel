# TODO: Part III: title I, coverage and first steps

Part of the TODO index: [`TODO.md`](../TODO.md). Title I is a platform game built with SDK 1.00, the author's own
dump, added on 2026-12-23 for the ray tracing question (which game it is: `private/` only). Its track:
`docs/WORKFLOW/parallel-tracks.md`, "Parallel tracks".

## What is known (2026-12-23)

- **First run** (the author, from the launcher, image of 2026-12-23): it loads, its entry runs, and it stops after 2 s,
  before the first frame, at libkernel `scePthreadAttrSetstack` (NID `Bvn74vj6oLo`; the name's SHA-1 gives the NID, with
  `scePthreadAttrInit` as the control). The POSIX `pthread_attr_setstack` exists in Ariel, the `sce` name does not.
- **Coverage** (`tools/coverage.py`): 160 functions in 21 libraries with nothing behind them; which of them the title
  calls is not known. libSceFont 52, libSceVoiceChat 19, libSceRudp 13, libSceAmpr 13, libSceJson2 12, libSceJobManager 7,
  libScePlayerInvitationDialog 6, libkernel 5, libSceFiber 5, libScePngDec 5, libSceJpegDec, libSceJpegEnc and
  libScePngEnc 4 each, libSceAudioIn, libSceAvPlayer and libSceFontFt 2 each, libSceAgc, libSceNetCtl,
  libSceNpSessionSignaling, libSceRemoteplay and libSceRtc 1 each.
- **Hardware ray tracing:** 54 aligned dwords in the executable have the form of `image_bvh_intersect_ray` or
  `image_bvh64_intersect_ray` (under one is expected by chance in its 73 MB; title G has none). Presence only: a
  disassembly of the programs that hold them, and whether they run in play, are open.

## Steps

- [x] The track opened, the first stop named (2026-12-23)
- [ ] Take title G's reviewed work first (`title-g` of 2026-12-16: libkernel `scePthreadAttrSetguardsize` and the rwlock
      attribute; the classes of libSceFiber, libSceFont and others; `tools/shader_bvh_scan.py`): merge the branch, solve
      its conflicts with `main`, run its targeted tests
- [ ] `scePthreadAttrSetstack` and libkernel's other missing functions, from a source
- [ ] The programs that hold the ray tracing instructions: which they are, their node format and descriptor (T#) as the
      executable builds them, against Mesa's gfx10.3 BVH encoding
- [ ] The classes of the libraries without one (libSceVoiceChat, libSceRudp, libSceJobManager, libSceRemoteplay, the PNG
      and JPEG encoders), in `docs/DECISIONS.md` and `tools/coverage.py`
- [ ] The libraries in the order the runs show them
- [ ] Ray tracing on the board: the first BVH dispatch alone, with its fence and the kernel log read (title F's stall
      with ray tracing on was the flat apertures, closed 2026-12-24 with kernel patch 0007,
      `TODO/part3-title-f.md`; the scan found no flat store into them in this title's programs)
