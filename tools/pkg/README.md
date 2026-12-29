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
- **The same rules for the kind in C:** `system/libs/pkg_kind.c`, used by an install; `shell/copy_test.sh` section 13 compares the two.
- **Sources of every offset:** `research/pkg-install.md`, section 3.
- **Verdicts:** the contract's, plus `contents-not-read` for a disk image, until plan P4a lists its files.
  An encrypted image is reported before the kind (`update-not-supported`, `add-on-not-supported`).
- **Not seen on a real file:** a clear image, a store package, a split package, a PS5 base title or update. Those answers were tested
  only on packages the test builds from the documented layout.
- The limits on what is read into memory (1 MiB of metadata, 16 MiB of icon) are Ariel's own.

# The outer image's reader (`system/libs/pkg_image.c`, `system/pkg_outer.c`)

Opens the encrypted image of a **community** package and reads its files in place: nothing is unpacked or written.
It is in `system/libs/` because `/app0` is served there (`kernel_file.c`) and `ariel-run` already links the only library
it needs, OpenSSL's `libcrypto` (AES-128-XTS, SHA-256, SHA3-256, HMAC). In the image, `pkg-mount` uses it and the next two
(`os/README/storage/disk-images.md`).

```
make -C system pkg_outer && ./system/pkg_outer <file> [--passcode <32 characters>] [--verify] [--files] [--names] [--read]
make -C system check-pkg-image        # test_pkg_image: packages it builds itself, with the controls
```

- **Format and checks:** `research/pkg-image-format.md`, sections 4 to 9. The passcode is 32 zeros unless given; it is
  never searched for. A store package (first block, byte `0x05` = `0x80`) is refused after one read of `0x60` bytes, before any key.
- **`pkg_outer` names no title, id or file:** an outer file is named only when the format fixes its name. Exit: 0
  opened, 1 refused, 2 usage. `verdict opened` is not the contract's `ready`. The last three options: the next section.
- **Each block is checked when it is read**, against its pointer's digest and, on PS5, entry `0x40A`. `--verify` reads
  every block (PS4: every block a file or folder uses).
- **Refused with a reason of its own, because no source settles it:** an inode table of more than one block (over 92
  inodes), 64-bit inodes, an unsigned outer image, a super root other than inode 0, a run of blocks with no digest each,
  a file past double indirect blocks (about 202 GiB). A name over 255 bytes, an inode named twice, a folder over
  16 blocks and inodes that together claim more blocks than the image has: Ariel's own bounds.
- **Two public packages** (F4 and F5 of the document's section 3), by hand on 2026-12-29: both open with the default
  passcode and are refused with one character changed. `--verify`: F4 205 of 207 blocks (the other two are the superblock, which has
  its own digest, and the zero block no inode uses), F5 28 of 28.
- **Not seen on a real file:** a clear PS4 image, new crypt, indirect blocks past the first level, a folder over one block. The test covers
  them on packages written from the same document, so it cannot see a mistake of the document.

# The game's files (`system/libs/pkg_files.c`)

Lists and reads the files inside `pfs_image.dat`, in place: PS4 (PFSC, zlib) and PS5 (`naps_pkg_layout.dat`, Kraken). `/app0` meets it
through `pkg-mount`: one index opened once and shared, one reader per thread, any byte range, only the touched blocks unpacked.

```
./system/pkg_outer <file> --files     # counts only: files, folders, bytes, blocks of each sort. No name
./system/pkg_outer <file> --names     # the game's paths and sizes too, only when asked for
./system/pkg_outer <file> --read      # reads every file to its end
make -C system check-pkg-files        # test_pkg_files: PS4 and PS5 packages it builds itself, hostile ones, controls
```

- **Needs zlib** (`-lz`), for PS4 only. The image already has it (zlib 1.3.2, `BR2_PACKAGE_ZLIB`); the dev container has zlib-ng's
  compatible one.
- **Paths** answer as `/app0` does today (`kernel_file.c`): each part exact first, then the one name equal but for ASCII case; two
  such names are no answer. Lookup is a binary search in each folder.
- **Memory:** the block table stays as the file has it. For 216 GB in 824,000 blocks and 286,000 files: 16 MB of names (measured) and 9 to 16 MB
  of table on PS5, 26 MB on PS4 (computed); some 70 MB more while it opens (computed). Each reader: 2.8 MB on PS5, 0.6 MB on PS4.
- **Checked at the open:** the whole block table, in one walk; then the inodes and folders. Files that together claim more than the image holds are
  refused, and so is an open that unpacks and copies more than 2 GiB plus the image's size, or reads more than 4,096 outer blocks and 4 for each the
  image has, or a unit of 256 KiB where 256 records or more begin (Ariel's own bounds; known writers put at most 32 there).
- **Gaps** of the PS5 table read as zeros. Where they may be: the document, 8.7 step 8.
- **Refused, each with its name:** a shuffled block, more than one key, a predictor, any bit no source names, a hole the starts do not
  bound, a one-byte block that is not zeros, a repeat of a block of another size, an inner file marked compressed, bytes after a zlib stream, an inode named twice.
- **The two public packages,** by hand on 2026-12-29: F4 11 folders and 82 files, 199 stored blocks; F5 5 folders and 7 files, 7 stored, 11 Kraken and 36
  one-byte blocks. Every file reads. The counts include the image's own tables; the game's are 9 and 81, 3 and 4.
- **Speed, one thread,** i7-7700K under WSL2, 356 MB of libraries packed by the test (2.9 to 1; PS4 2.6 to 1): 371 MB/s of output on PS5, 387 on PS4. PS5: 67% of the
  time in the decoder and copies, 30% in the digests, 2% in decryption. Not measured on the board.
- **A PS5 game of 6.9 GB** (G6 of the document), the same day: clear with the marker, 301 folders and 1,096 files, all read (6,894,654,552 bytes); 28 gaps, none inside a file.
- **Not seen on a real file:** zlib blocks, repeated blocks without a size, indirect blocks, folders over one block.

# The Kraken decoder (`system/libs/kraken.c`)

Unpacks one block of a PS5 package's `pfs_image.dat` into the caller's buffer, from the sizes and kinds its block table gives.
`pkg_files.c` reads that table and calls it. Written from `research/kraken-spec.md` alone (clean room).

```
make -C system check-kraken                 # test_kraken: blocks it encodes itself, hostile input, the controls
./system/test_kraken --speed <file>...      # packs the files with the test's encoder, times the decoder on one thread
```

- **Refused, each with its name:** array types 1, 3 and 5 (`kraken-array-tans`, `-rle`, `-multi`), half kinds 0, 2 and 3, and every
  bound of the specification's section 8. A half's commands are all checked before any of its matches is copied.
- **A damaged block can still unpack to wrong bytes of the right size:** the format has no checksum. The outer image's
  digests are the check (`pkg_image.h`).
- **Memory:** about 1.3 MiB per thread, the caller's; no other state, no allocation.
- **Real data, by hand on 2026-12-29:** the 11 Kraken blocks of F5, opened through `pkg_image.c`: exact sizes, the four digests
  of the specification's section 9.1 and that of the whole unpacked image (`ad1c7795…`), the inner superblock at `0xC00000`.
  F5 has only the sparse list, three streams, one-byte excess headers and plain offsets; the other forms were run only on blocks of the test's encoder,
  which shares the document with the decoder.
- **Speed, one thread,** i7-7700K under WSL2 with other work running, gcc 16 `-O2`, blocks of the test's encoder (greedy matches,
  raw literals): about 560 MB/s of output on `research/*.md` (2.75 to 1), 330 to 510 MB/s on 24 MB of gcc's `cc1` (2.23 to 1).
  Not measured on the board, and not a claim about games.
