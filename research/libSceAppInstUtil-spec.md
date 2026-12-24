# libSceAppInstUtil specification (Part III, title H, 2026-11-17)

Scope: the two libSceAppInstUtil functions a homebrew store calls to make the system forget an
app it removed, as Ariel supplies them (`system/libs/app_inst_util.c`,
`sdk/PROPOSAL-homebrew-install.md` option 3A). Title H loads the module by path
(`sceKernelLoadStartModule("/system/common/lib/libSceAppInstUtil.sprx")`) and looks the two up
with `sceKernelDlsym`; it imports nothing else from it. No retail title of the dump uses the
library. Installing is not here: a store's install is its own code plus the system's
registration of the folder (the launcher, `shell/launcher/register.h`, option 2A).

## Sources

- **Title H's source**, `github.com/darkxex/ProsperoStore` tag `v1.000.116` (`22d5a44`, the
  dump's version), `src/platform/ps5/title_registry.cpp:15-43`: load the module, `Initialize`,
  then `AppUnInstall(title id)`; success is 0, any other value is shown as 8 hex digits. Its
  comment at `:79` says the load answers `0x80020063` from the app itself on firmware 12.70, which
  is why the store also has a worker path (`helper/main.cpp`, `unregister`). Level 1 for what H
  does; level 4 for the console.
- **ShadowMountPlus** `3530d8d` (`src/sm_install.c`): resolves `sceAppInstUtilAppInstallTitleDir`
  and, on firmware 12 and later, `sceAppInstUtilAppInstallAll`; reads success as 0 and
  `0x80990002` as "restored". It never calls `AppUnInstall`. Level 4.
- **AnyPS5** `5e58891` (`core/libs/prx/libSceAppInstUtil/Export.cpp:18-28, 97-100`):
  `Initialize` counts references and answers 0; `AppUnInstall` is "not implemented" and answers
  0 without doing anything. Its constants `0x80A30003` (a null argument) and `0x80A31000` (not
  initialised) are used for other functions only. Level 6.
- The NIDs are the hashes of the names (`tools/ps5scan/ps5scan.py` `nid()`, checked by
  `system/check_nids.py`): `sceAppInstUtilInitialize` `540lotO7oHE`,
  `sceAppInstUtilAppUnInstall` `Sx4TTyrQccE`.

## Ariel

| Function | Ariel |
|---|---|
| `sceAppInstUtilInitialize()` | 0; counts the calls |
| `sceAppInstUtilAppUnInstall(id)` | when `<root>/user/app/<id>` is a link whose text names a folder under `<root>/data/` (a registration of a homebrew folder, made by the launcher), the link is removed and the answer is 0. The app's files are not touched (the store removes them itself, before the call). A dangling registration (its folder already gone) is removed the same way |

What has no source is not answered (the rule of no false-positive stubs): Ariel stops the run
naming the case for a call before `Initialize`, a null or malformed id (not four capitals and five
digits), an id with no registration, a real folder at `/user/app/<id>` (a dump: never removed by
this call) and a link that points outside `<root>/data`.

## Checks

`system/test_appinstutil` (in `make -C system check`): 19 checks (the stops, each in a child; a
registration removed with the app's bytes unchanged; a dangling one removed; a second call on
the same id stops). Controls: an `AppUnInstall` that also removes the app's folder fails "folder
kept"; one that answers 0 for an unknown id fails "unknown id stops". Both seen.

## Open

- The answer of a console for an id that is not installed, and for a call before `Initialize`.
- The other functions of the library (install, progress, add-ons): not imported by any title of
  the dump; written when one is, with a source.
