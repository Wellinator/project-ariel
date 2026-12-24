# TODO: Part III, the PS5 storage layout on disk and import coverage before play (class D Ngs2, title B loading)

Part of [the index](../part3-storage-coverage-title-e.md); legend in [`TODO.md`](../../TODO.md).

## Part III: AnyPS5 → Ariel mini system
- [x] **The PS5's storage layout on disk** (the author, 2026-11-10: "for familiarity, keep the PS5's
  structure"; as soon as the current lot ends). Today the title sees the PS5's mount names (`/app0`,
  `/data`, `/download0`, `/temp0`, `/savedata<N>`), but the host keeps one folder per title
  (`$XDG_DATA_HOME/ariel/<title id>/`, saves under `savedata/u<user>/<name>/`) and runs titles from
  `~/ariel-lab/games/<folder>/` (`docs/PS5-ALIGNMENT.md`, "Known deviations")
  - [x] Research (2026-11-10): `research/storage-layout-spec.md`. Installed titles at
        `/user/app/<title id>/`, homes at `/user/home/<%08x>/`, saves in `savedata_prospero/` (one
        rank-4 row read only through a search summary, to confirm), saves and download / temporary
        data are file systems the system makes; where those sit on disk, and `/data` for retail
        titles, are gaps
  - [x] Proposal (`sdk/PROPOSAL-storage-layout.md`, approved 2026-11-10, "Prossiga": 1A-7A)
  - [x] The runtime (2026-11-10): `kernel_file.c` / `savedata.c` resolve into `$ARIEL_ROOT`
        (`ariel_root_path()`), `test_files` / `test_savedata` / `test_libc_internal` with controls
  - [x] The library and the move (2026-11-10): the plans' `--games` is `~/ariel-lab/root/user/app`,
        `--auto` takes a path; `tools/remote/storage-move.sh` + its test (synthetic tree, controls)
  - [x] The move on the board (2026-11-10, the author: `storage-move.sh`, then `--apply`).
        `20261110-123906-system`: every `[file]` mount resolves under `~/ariel-lab/root/`; B's
        save found at `user/home/10000000/savedata_prospero/<id>/` ("existed"); H finds its old
        `/data` under `root/data/` (store worker first, stops at `sceNetSocket` as before); A and
        C unchanged. `20261110-124126-phase7` library-dump: 4 titles from `root/user/app`
  - [x] The root under sudo (2026-11-10): the launcher and the screen plans run with sudo, so
        `$HOME` was root's and their saves, `/data` and `/temp0` sat in `/root/ariel-lab/root`
        (launcher `20261110-134706-phase7-kms`: A "did not find the old save"); A's save-data
        memory of the 2026-11-08 screen runs is still in root's old layout
        (`/root/.local/share/ariel/<id>/savedata-memory/`, missed by `storage-move.sh`, no sudo).
        Now `ariel_root_resolve()` takes SUDO_UID's home from the password database and what
        Ariel makes in the tree goes to SUDO_UID:SUDO_GID (`test_files` 286: ownership under
        sudo with a control, the rule's 7 cases). `tools/remote/sudo-tree-move.sh` merges both
        root trees into the owner's root by save units (`--prefer old,home,launcher`; the loser
        kept beside, nothing deleted); its test 0 bad, 2 controls seen
  - [x] The merge on the board (the author, sudo, 2026-11-10): 8 moves, 4 kept, nothing deleted.
        Title A's real progress was a regular save, `savedata1` (+ `restorePoints1`, last
        written 2026-11-09), only in root's old tree: why every headless run had `savedata1-4`
        NOT_FOUND. The whole root is the author's (no file of another owner)
  - [x] The launcher's default library (2026-11-17; option 3A had it, the code never did: the
        launcher read titles only with `--games`, so `ariel run demo`, a bare run and the ArielOS
        image listed none): with no argument it lists `<root>/user/app` by the runtime's rule
        (`system/libs/root_rule.h`, now shared with `kernel_file.c`); `--no-games` for the plans
        that want Triangle and Cube only. `shell/library_default_test.sh` 11/11, the old launcher
        fails 7 (the control). Not yet on screen: `launcher-games` without `--games`
  - [ ] ArielOS (`os` track, `next_prompt-os.md`): the image's `titles.conf` has no `game =` line
        and no `ariel-run`, so the default library is read but nothing is listed (printed)
  - [x] Launcher-games and A: `[savedata] mount3 ... "savedata1" ... -> 0` and the progress loaded.
        Done (`20261111-135530-phase7-kms`, build of 2026-11-11, A 100 s from the launcher, ended by
        Home): `savedata1` mounted `-> 0 ... (existed)`, also `restorePoints1`, written back in
        mode 0x21; the author: the progress loaded (told 2026-11-11). Title H's colours (2026-11-10)
        still not checked on the screen
  - [ ] The author reads `psdevwiki.com/ps5/Save_Data` in a browser: `savedata_prospero` confirmed
        (point 8; one constant in `savedata.c` if not)
  - [ ] Open: whether a retail title's sandbox has `/data` (no source); the console's places for
        download / temporary data and the save images
- [~] **Import coverage before play** (approved 2026-11-09, `docs/DECISIONS.md`): the next work
  - [x] Coverage mode: `ariel-run --coverage` (every `.prx` / `.sprx` of the title's folder linked as a run
        links them; control `hide-ariel` seen) and `tools/coverage.py` (the titles joined, names, classes;
        `--dlsym LOG` counts failed `sceKernelDlsym`, already logged at run time: title A's 132 are Unity's
        optional plug-in probes, ESRCH is right). 222 names added to `nid_names.tsv`
  - [x] The table: `research/import-coverage/table.md`: 575 functions + 2 data in 49 libraries (A 385, B 100,
        C 468); by class A 277, B 180, C 60, D 58. Approved 2026-11-09 ("Prossiga")
  - [x] Recount with the four titles (2026-11-09, `private/coverage/unbound5.tsv`): 468 functions, A 324,
        B 23, C 362, H 43, no data; by class A 167, B 198, C 60, D 43; 20 more names (H's libSceHttp)
  - [~] Class D, libSceNgs2 (title B's 15, its whole sound): `sdk/PROPOSAL-ngs2.md`, approved
        2026-11-09 (option A, no instruction swallowed; custom racks modelled, amended that day)
    - [x] Step 1: `system/libs/ngs2.c` (system, racks incl. custom, every parameter and command
          classed, the state machine, blocks consumed at the console's rate, silence),
          `research/libSceNgs2-spec.md`, `system/test_ngs2` 99 checks + 7 stopping controls. Board
          `20261109-162840-system`: run-b passes Ngs2 (custom sampler with a filter module,
          mastering, reverb; 182 renders/s) and runs 50 s
    - [x] Step 2 on the CPU: PCM (8 types) and classic VAG read, linear pitch interpolation, port
          volume and matrix, the default maps, mastering into the title's buffers; test_ngs2 113
          checks (sine crossings and level, pitch 2, VAG) + control (a wrong matrix level fails).
          Board `20261109-164747-system`: run-a 45 s without a trap, run-b unchanged (same GFX
          ring hang); B already plays one sampler voice (stereo, 44,100 Hz, a custom filter)
    - [ ] A heard run by the author (screen round): B's sampler voice through the mix
          (`run-b-play`)
  - [x] Title B after Ngs2: with the direct-memory and mapping tables at 16,384 (B outgrew 1,024
        allocations: its allocator reported out of memory) and a null values pointer in
        `sceAgcCbSetShRegisterRangeDirect` reserving the body (B's own wrapper fills it), B runs
        with no trap. The "GPU hang at about 1,536 frames" was the bench's 60 s timeout killing
        the run with the CP at a rendering wait's gate (docs/BOARD-FACTS.md): B ran 150 s
        without one (6,912 buffers). Fixed: `ariel_agc_submit_settle()` closes the queue, the
        `--run-for` / PS-button exit drains it (test_agc_submit + control), run-b `--run-for 45`.
        Board `20261109-170046-system`: run-a and run-b exit 0, dmesg empty
  - [x] Title B's loading was CPU-bound in Ariel: 45.6 s of 120 s in
        `sceKernelMapNamedFlexibleMemory`, 1923 maps of 64 KiB at 23.7 ms each, all in
        `choose_va`'s first fit (one 16 KiB page a step, every mapping scanned at each step;
        `20261110-175533-system`). Now `system/libs/va_fit.h`: the occupied ranges sorted and
        merged once, a blocked candidate jumps to the first candidate past the range in its way
        (the same address: `system/test_va_fit`, 20,312 cases against the old walk, kept in the
        test; control: a jump that ignores the alignment disagrees in 2,433). Board
        `20261110-181241-system`: the map call 0.20 s in all (105 us each), B's flips per 5 s
        221 180 300 300 ... (before 224 119 111 ... 67 180 300), no 5 s window with only the
        loading screen's 6-12 lit pixels (before 10-50 s); A unchanged (2,094 buffers)
  - [ ] Seen in the same table, after the map search: B's `sceAgcDcbSetUcRegistersIndirect` and
        `sceAgcDcbSetCxRegistersIndirect` (5.6 s and 5.5 s, about 8 us a call, 680-690 k calls)
        and A's `sceKernelConvertLocaltimeToUtc` (4.9 s, 145 us a call): cost per call to read
        when the macro goal allows (polish)
