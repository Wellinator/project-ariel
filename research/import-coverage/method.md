# Import coverage: how the list is made: `ariel-run --coverage`, `tools/coverage.py`, the control and the limits

Part of [import-coverage](../import-coverage.md).

## How the list is made

`ariel-run --coverage TITLE_DIR` (CPU only, nothing of the title runs) loads the executable and
every `.prx` / `.sprx` under the title's folder, the modules the title loads later with
`sceKernelLoadStartModule` included (title A: its Unity user code, its PS5 utility module and five
plug-ins), and links them together the way a run links them: an import goes to a module of the
title that exports it, else to Ariel's libraries (`system/libs/nid_table.c`), else to a trap. Each
import that reaches the trap step is listed once with its library, NID, number of import slots and
the modules that import it. Two folders are not the title's modules and are skipped: `fakelib/` (a
dumper's stand-ins for system libraries, which Ariel supplies itself) and `sce_sys/` (the
system's own files). `tools/coverage.py` runs it on each title and joins the lists; names come from
`system/libs/nid_names.tsv`, then from hashing every identifier of the AnyPS5 `6c1efc7` and Kyty
`4733b7e` sources (`tools/ps5scan` `nid()`): 222 new names were found that way and added to the
table, so the traps print them too. 568 of the 575 functions are named.

Commands (Docker, on the PC, over `private/games`):

```
python3 -I tools/coverage.py --candidates private/references --tsv private/coverage/unbound.tsv \
    A=<title A folder> B=<title B folder> C=<title C folder>
./system/ariel-run --coverage --control hide-ariel <title folder>
```

**Control.** `--control hide-ariel` treats the first import Ariel supplies as supplied by nothing;
the list must show it. Run on title B: `libkernel f7uOxY9mM1U (provided by Ariel) hidden: listed`
(the data object `__stack_chk_guard`), exit 0. Without the control that NID is absent from the
list.

**Agreement with what the runs saw.** Title B: 100 functions + 1 data object, the 101 imports the
last step counted by hand (37 libSceAgc, 15 Ngs2, ...). Title A: 385 + 2, where the loader's
`[traps]` line counts 291 + 2 for the modules loaded at start: the other 94 come from the modules
it loads later. Title C's first trap, libkernel `n1-v6FgU7MQ`, is now named:
`sceKernelConfiguredFlexibleMemorySize`.

**What the list does not say.** It is static: an import in the list may never be called (title A
imports 104 libSceAgc functions nobody supplies and still draws its frames: the paths that call
them have not run). It does not see `sceKernelDlsym` lookups, which ask by name at run time. Those
are already logged (`[load] dlsym ... not exported; ESRCH`); `tools/coverage.py --dlsym LOG`
counts them. Title A's launcher run `20261109-123313-phase7-kms`: 132 failed calls, 10 names, all
of them Unity asking each native plug-in for optional entry points (`UnityPluginLoad`,
`UnityRenderEvent`, ..., 16 each; `UnitySetEventQueue` 3, `scriptingGetMem` 1). The plug-ins do
not export them, so ESRCH is the right answer: nothing to supply.
