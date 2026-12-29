# The package reader (`pkgread.py`)

Reads PS4 and PS5 package files (`.pkg`) on the PC: system, kind, version, icon, whether the image is
encrypted, and the verdict of `sdk/PROPOSAL-pkg-install.md` ("The state contract"). It also recognises an
exFAT disk image by its boot sector. Read only: no key is used, nothing is decrypted or installed.

```
python -I tools/pkg/pkgread.py <file or folder>...
python -I tools/pkg/pkgread.py <file or folder>... --details private/work/pkg/details
python -I tools/pkg/pkgread_test.py             # 56 checks on packages it builds itself
python -I tools/pkg/pkgread_test.py --control   # one rule removed at a time: its check must fail
```

- **The rows name no file, title or id**, only a number in the sorted list. Names, ids and icons are
  written only with `--details`, and only into a folder inside `private/`.
- **Exit code:** 0 every file was read (a refused store or encrypted package included), 1 a file is
  damaged, incomplete, unknown or unreadable, 2 usage.
- **Sources of every offset:** `research/pkg-install.md`, section 3.
- **Verdicts:** the contract's, plus `contents-not-read` for a disk image, until plan P4a lists its files.
  An encrypted image is reported before the kind (`update-not-supported`, `add-on-not-supported`).
- **Not seen on a real file:** a clear image, a store package, a split package, a PS5 base title or update. Those answers were tested
  only on packages the test builds from the documented layout.
- The limits on what is read into memory (1 MiB of metadata, 16 MiB of icon) are Ariel's own.

# The outer image's reader (`system/libs/pkg_image.c`, `system/pkg_outer.c`)

Opens the encrypted image of a **community** package and reads its files in place: nothing is unpacked or written.
It is in `system/libs/` because `/app0` is served there (`kernel_file.c`) and `ariel-run` already links the only library
it needs, OpenSSL's `libcrypto` (AES-128-XTS, SHA-256, SHA3-256, HMAC). No program of the image uses it yet.

```
make -C system pkg_outer && ./system/pkg_outer <file> [--passcode <32 characters>] [--verify]
make -C system check-pkg-image        # test_pkg_image: packages it builds itself, with the controls
```

- **Format and checks:** `research/pkg-image-format.md`, sections 4 to 9. The passcode is 32 zeros unless given; it is
  never searched for. A store package (first block, byte `0x05` = `0x80`) is refused after one read of `0x60` bytes, before any key.
- **`pkg_outer` names no title, id or file:** an outer file is named only when the format fixes its name. Exit: 0
  opened, 1 refused, 2 usage. `verdict opened` is not the contract's `ready`: the inner image is not read.
- **Each block is checked when it is read**, against its pointer's digest and, on PS5, entry `0x40A`. `--verify` reads
  every block (PS4: every block a file or folder uses).
- **Refused with a reason of its own, because no source settles it:** an inode table of more than one block (over 92
  inodes), 64-bit inodes, an unsigned outer image, a super root other than inode 0, a run of blocks with no digest each,
  a file past double indirect blocks (about 202 GiB). A name over 255 bytes, an inode named twice, a folder over
  16 blocks and inodes that together claim more blocks than the image has: Ariel's own bounds.
- **Two public packages** (F4 and F5 of the document's section 3), by hand on 2026-12-29: both open with the default
  passcode and are refused with one character changed. `--verify`: F4 205 of 207 blocks (the other two are the superblock, which has
  its own digest, and the zero block no inode uses), F5 28 of 28.
- **Not seen on a real file:** a clear image, new crypt, indirect blocks past the first level, a folder over one block. The test covers
  them on packages written from the same document, so it cannot see a mistake of the document.
