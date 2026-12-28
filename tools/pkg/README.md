# The package reader (`pkgread.py`)

Reads PS4 and PS5 package files (`.pkg`) on the PC: system, kind, version, icon, whether the image is
encrypted, and the verdict of `sdk/PROPOSAL-pkg-install.md` ("The state contract"). It also recognises an
exFAT disk image by its boot sector. Read only: no key is used, nothing is decrypted or installed.

```
python -I tools/pkg/pkgread.py <file or folder>...
python -I tools/pkg/pkgread.py <file or folder>... --details private/work/pkg/details
python -I tools/pkg/pkgread_test.py             # 35 checks on packages it builds itself
python -I tools/pkg/pkgread_test.py --control   # one rule removed at a time: its check must fail
```

- **The rows name no file, title or id**, only a number in the sorted list. Names, ids and icons are
  written only with `--details`, and only into a folder inside `private/`.
- **Exit code:** 0 every file was read (a refused store or encrypted package included), 1 a file is
  damaged, incomplete, unknown or unreadable, 2 usage.
- **Sources of every offset:** `research/pkg-install.md`, section 3.
- **Verdicts:** the contract's, plus `contents-not-read` for a disk image, until plan P4a lists its files.
  An encrypted image is reported before the kind (`update-not-supported`, `add-on-not-supported`).
- **Not told apart yet:** a PS5 update from a PS5 base title (kind `application`); no source read says how.
- **Not seen on a real file:** a clear image, a store package, a split package. Those answers were tested
  only on packages the test builds from the documented layout.
- The limits on what is read into memory (1 MiB of metadata, 16 MiB of icon) are Ariel's own.
