# The encrypted image (PFS) of community packages: how to open it

What a reader needs to open the image inside a package made by the community's tools: PS4 "FPKG", and PS5
fake-signed and debug packages. Research of 2026-12-29. The outer image's reader is `system/libs/pkg_image.c` (step P3,
same day), the inner image's `system/libs/pkg_files.c` (P4b); use and limits in `tools/pkg/README.md`. The container around the
image (header, entry table) is in `research/pkg-install.md`, section 3. All offsets are bytes.

## 1. The short answer

- **Yes, with no Sony key.** The image key is computed from the package's content id, a 32-character passcode
  and 16 bytes of the image's superblock, with public algorithms (SHA-256 or SHA3-256, HMAC, AES-128-XTS).
  Community tools use one passcode by default: 32 times the character `0`.
- **Which packages:** PS4 FPKG; PS5 community packages of both kinds, image encrypted or image in clear.
- **A cheap check exists.** Seven digests in the container (entry `0x10`) confirm a passcode with a few
  hashes, before one byte of the image is read.
- **What stays refused:** store packages (their passcode is not public, and every other way to the key needs a
  Sony private key), a community package with an unknown passcode unless the person types it, PS5 `\x7FLIH`
  updates.
- **Tested here** on two public packages, not the author's (section 3): the whole PS4 path down to the inner
  files, and the PS5 path too, since Ariel has its own Kraken decoder (`research/kraken-spec.md`).
- **The blocker for PS5 was Kraken**, not the encryption: no permissive decoder with a proven clean origin was
  found (section 10).

## 2. Sources

Licence as declared by the repository or crate on 2026-12-29, checked for each. "Facts" = facts in our own
words only, no code and no tables.

| Short name | Source, commit | Licence | Use |
|---|---|---|---|
| OR | `videobitva/orbis`, crates `orbis-pkg` and `orbis-pfs` 0.1.0, `13f1294` | MIT OR Apache-2.0 | PS4 image, PFSC. May be used as code; its `keys.rs` embeds private keys: do not copy that file |
| PPT | `pearlxcore/ProsperoPkgTool`, `2ab6d45` | MIT; says "clean-room" | PS5 keys, image, block table, Kraken |
| AM | `amithm3/ps5-fpkg-update-rebuild`, `fb5cc83` | MIT | PS5, encrypted packages |
| KD | `MaddisonM79/kraken-decode` 0.1.2, `99a062d` | MIT; says "clean-room" | codec survey |
| LOP | `maxton/LibOrbisPkg`, `6434772` | LGPL-3.0; embeds key material | facts: PS4 |
| LP | `SvenGDK/LibProsperoPKG`, `f495686` | GPL-3.0; partly from LOP, Kraken part from `ooz` | facts: PS5 |
| AL | `fthdgn-gh/Alembic`, `docs/NOTES.md`, `c8251a3` | GPL-3.0 | facts: tests on real packages and on a console |
| KS | `EchoStretch/kstuff-ng`, `c44d7a0` | GPL-3.0; embeds key material | facts: what a console with that loader accepts |
| PU | `phantomptr/ps5upload`, `e546d8d` | GPL-3.0; cites LP | facts: PS5 keys |
| KM | `quer3q/kraken-mount`, `eb07d39` (part ported from PU and `ps5-dump-forge` `66e78f6`) | GPL-3.0 | facts: PS5 digest rule |
| PW | `itsmemac/Packwright`, `b8206ac` | GPL-3.0; from LP | facts, builder |
| P5 | `metric-vac/P5KG`, `c5a5396` | GPL-3.0 | README lines |
| PI5 | `danzig666/ps5img`, `76b387f` | GPL-3.0 | README lines |

**Independence.** For PS4: OR and LOP (OR credits shadPS4 and the PS4 developer wiki, not LOP). For PS5: PPT and
LP; AL's reader comes from PPT, PU, KM and PW from LP. So "PPT, LP, PU, KM" is two sources, not four.

**Not usable:** `obhq/obliteration` (permissive, but its current tree no longer has the package code);
`qequ/ps4-pkg-unpacker` (says MIT, but bundles LOP, which is LGPL).

**Evidence marks** below: `[n]` = independent sources that agree; `[T]` = also checked here, section 3.

## 3. What was tested here (2026-12-29)

A throwaway Python script, on two files that are public and not the author's. Neither is in the repository.

| | File | SHA-256 starts |
|---|---|---|
| F4 (PS4) | homebrew release `bucanero/apollo-ps4` v1.0.0, 14,090,240 bytes | `4d8481628a361264` |
| F5 (PS5) | `ProsperoPkgTool.CompatibilityTests/Fixtures/lpp120-mixed.pkg` in PPT, 1,975,830 bytes, made with LP 1.2.0 | `c7c92758f23ceff9` |

| Check | F4 | F5 |
|---|---|---|
| Entry `0x10`: 7 of 7 digests match with the default passcode | yes | yes |
| Control: one passcode character changed | 0 of 7 | 0 of 7 |
| Superblock's own digest (ICV) | matches; wrong passcode: fails | matches (needs no key) |
| Inode table decrypts to the digest the superblock holds | yes; wrong passcode: fails | yes; wrong passcode, swapped keys, tweak bit 47 left out: each fails |
| Every block of the packed inner image against its digest | 200 of 200 | 21 of 21 |
| Every block of the image against entry `0x40A` | not applicable | 28 of 28 |
| Inner image | 11 folders, 82 files, all in range; 73 start with the PNG signature and 4 with the SELF magic | block table read; its walk ends exactly at the declared size (13,238,272); later the same day unpacked whole by `pkg_files.c`: 5 folders, 7 files, all read, and the whole image's digest is that of `kraken-spec.md` 9.1 |

Not exercised by these files: zlib blocks (all 199 blocks of F4 are stored), the "new crypt" variant,
double indirect blocks, folders over one block, repeated blocks without a size (8.7 step 6). A clear PS5 image and gaps: G6, below.

**G6, a PS5 game the author holds** (2026-12-29, with the author's leave; it is not named here), 6.9 GB, read by `pkg_files.c`:

| What it proves | Seen |
|---|---|
| A clear PS5 image with the marker (section 7) opens with no decryption | 301 folders and 1,096 files; every file read whole, 6,894,654,552 bytes, each outer block against its digest. 25,367 stored blocks, 2,056 Kraken, 16 of one byte |
| Gaps (8.7 step 8) | 28, each of exactly 256 KiB and none beginning at a unit's edge. In the table of starts the gap's beginning is marked `0x40`, and the file after it is a start with mark 0. No start inside a gap, no file with a byte in one |
| When its writer leaves one | after 29 or 30 starts in one unit; at most 30 blocks and 32 records begin in a unit |
| One-byte blocks (step 5) | 16, all zeros: fifteen of 262,144 bytes packed in 16, one of 39,128 packed in 8 |
| A block at an earlier one's place | one, stored, by a position record and with its own sizes: not the form of step 6, which it does not prove |
| Zeros after the table | 12: 4 up to a multiple of 8, then 8 |
| Bit 19 | in the last record, and in no other |

## 4. PS4: from the passcode to the clear image (question 1)

`||` joins bytes. BE and LE = big and little endian.

**Step 1, the image key** `[2, T]`

```
K(i) = SHA-256( SHA-256( BE32(i) ) || SHA-256( content id ) || passcode )       i = 0..6
EKPFS = K(1)                                                                    32 bytes
```

- `content id`: the 36 ASCII bytes at container `0x40`, padded with zeros to **48** bytes before hashing.
- `passcode`: 32 ASCII bytes, not hashed and not padded. The final hash runs over 96 bytes.

**Step 2, the image's own keys** `[2, T]`

```
seed  = 16 bytes at superblock + 0x370          (all zeros in LOP's packages and in F4)
k     = HMAC-SHA256( key = EKPFS, message = LE32(1) || seed )
tweak key = k[0..16)      data key = k[16..32)
sign key  = HMAC-SHA256( key = EKPFS, message = LE32(2) || seed )
```

The order is the trap: the **tweak** key comes first.

**"New crypt" variant** `[1: LOP; AL reports it on one real package]`. If the container's image flags (BE64 at
`0x408`) have bit `0x2000000000000000`, EKPFS is replaced by `HMAC-SHA256(EKPFS, seed)` before step 2, for both
the encryption and the signing keys. OR does not know this variant. F4 has the bit clear (`0x80000000000003CC`),
and using the variant on it fails, as expected.

**Step 3, the cipher** `[2, T]`: AES-128-XTS.

- Data unit ("sector"): `0x1000` bytes. Tweak number = offset in the image / `0x1000`, as a 128-bit LE number.
- **Clear:** the first image block (`0x10000` bytes, sectors 0 to 15), which holds the superblock.
- **Also clear:** one block of zeros that LOP writes and leaves unencrypted (`[1: LOP, T]`; block 4 of F4). No
  inode refers to it. A reader that follows inodes never meets it; one that decrypts everything gets noise there.
- Everything else is encrypted when the superblock's mode has bit `0x4`.

**Whose key:** none of Sony's. Everything above comes from public data and the passcode.

## 5. PS5: only what differs (question 2)

| | PS4 | PS5 | Evidence |
|---|---|---|---|
| Hash in `K(i)` | SHA-256 | SHA3-256 (FIPS 202), same layout, EKPFS = `K(1)` | `[2, T]` |
| Step 2 | direct, or "new crypt" | always two steps: `m = HMAC-SHA256(EKPFS, seed)`, then `k = HMAC-SHA256(m, LE32(1) \|\| seed)`. HMAC stays SHA-256 | `[2, T]` |
| Key order | tweak, data | the same | `[2, T]` |
| XTS data unit | `0x1000` | the whole block, `0x10000` | `[2, T]` |
| Tweak number, blocks of `pfs_image.dat` | sector number | block number in the image | `[2, T]` |
| Tweak number, every other block | sector number | block number OR `0x800000000000` (bit 47): inode table, folders, indirect blocks, path table, `naps_pkg_layout.dat` | `[2, T]` |
| Superblock's place | image block 0 | after the data; first block (`\x7FFIH`), LE64 at `0x20`, is its place in the file | `[2, T]` |
| Clear blocks | the first | the superblock only | `[2, T]` |
| Block digests | HMAC-SHA256 with the sign key | plain SHA3-256 of the clear block, no key | `[2, T]` |

- The image starts at file offset `0x10000` (first block, `0x10`); block numbers count from there `[T]`.
- **An image in clear** has the 16 ASCII bytes `PPRPLAIN-NOAUTH!` in the seed's place (superblock `+0x370`).
  Its mode still says encrypted (`0x0D`), so the mode alone is not enough. `[LP; KS checks it before mounting]`
- PPT states that its derivation was verified byte for byte against a package made by Sony's debug tool.

**Whose key:** none of Sony's.

## 6. The passcode (questions 3 and 4)

### 6.1 The default

32 times ASCII `0` (`0x30`). PS4: LOP's project default. PS5: LP ("usual"), AL, PW, P5, PI5. Both test files
use it `[T]`.

### 6.2 Confirming a passcode without touching the image

Entry `0x10` of the container is not encrypted. It begins:

| Place | Size | Content |
|---|---|---|
| `0x00` | 32 | H(content id padded to 48) |
| `0x20` + 32 × i | 32 | H(`K(i)`) XOR `K(i)`, i = 0..6 |
| `0x100` | rest | RSA blocks: 7 × 256 on PS4, 7 × 384 on PS5 |

H = SHA-256 on PS4, SHA3-256 on PS5 `[PS4: LOP, T; PS5: PPT, KM, T]`. To check a passcode, compute `K(1)` and
compare digest 1 (place `0x40`): this confirms exactly the key the image needs. Cost: five short hashes.
Digest 0 of the entry (`0x00`) tests the content id alone, so a damaged entry can be told from a wrong passcode.

### 6.3 With another passcode

| Way | Needs | Verdict |
|---|---|---|
| The person types the passcode | nothing else | **allowed**: check it as in 6.2 |
| PS4: entry `0x10`, RSA block 3, gives `K(3)`, which opens entry `0x20`, which holds EKPFS under a second RSA key | block 3: a private key whose public half is in Sony's publishing tool. The second: the "fake" key the community made for its packages | **not allowed**: the first private key is Sony's. The community key alone is not enough |
| PS5: entry `0x10` block 0 holds the passcode, entry `0x20` holds EKPFS, both under RSA-3072 | private halves are Sony's | **not allowed**, not looked into |

`K(3)` can also be computed from the passcode, but then EKPFS can be too, and the detour is pointless. That the
"fake" key is the community's own is what LOP and KS indicate; its first publication was not found.

So the two outcomes for an unknown passcode are: ask the person, or refuse. Never search for one.

## 7. PS5 community images: clear or encrypted? (question 5)

**Settled: both exist.** The two sources in `research/pkg-install.md` 3.1 describe different tools and dates.

| Image | Made by | Evidence |
|---|---|---|
| Encrypted, passcode | LP up to 2.6.0 | its own change notes; F5 (LP 1.2.0) `[T]` |
| Encrypted, passcode | PPT, PW | their source or documents |
| Encrypted, passcode | Alembic before 2026-11-30, and by option since | AL |
| Encrypted | Sony's publishing tool driven by community wrappers (PI5) | claimed by the wrapper, no output seen |
| Clear, marker | LP 3.0.0 and later | its format document and change notes |
| Clear, marker | PU, `ps5-dump-forge`, P5, Alembic since 2026-11-30 | their source or documents |

**Why the change:** KS mounts only the clear form. It checks the superblock's place, version, magic, mode, block
size and the marker. AL records that on a retail console with it an encrypted image does not mount and a clear one does.

**The author's ten packages** (four PS4, six PS5 add-ons) all open with the default passcode (2026-12-29, with the author's leave):
they are community packages. The add-ons are the encrypted kind (mode `0x0D`, no marker; `research/pkg-install.md` 3.1) and hold no game file.
Which tool made them: **not known**.

### What Ariel's reader does, in this order

1. First block: byte `0x05` is `0x80` → refuse, store package. Magic `\x7FLIH` → refuse, update of changed blocks.
2. PS5 and the marker at superblock `+0x370` → read in clear.
3. Mode without bit `0x4` → read in clear. On PS4 the passcode is still needed, for the digests: they are HMACs with
   the sign key (section 5). The reader refuses such an image when digest 1 does not match.
4. Digest 1 matches the default passcode → decrypt.
5. Otherwise ask for a passcode, check digest 1 → decrypt; if none is given or it fails → refuse
   (`encrypted-image`).

A PS4 store package has no known early mark here: it ends at step 5, which is the right result.

## 8. The file system (question 6)

All numbers are LE. Block size is `0x10000` in every file seen; a reader checks the field and refuses others.

### 8.1 Superblock

| Place | Type | Content |
|---|---|---|
| `0x00` | u64 | version: 1 PS4, 2 PS5 |
| `0x08` | u64 | magic 20130315 (`0x01332A0B`) |
| `0x1C` | u16 | mode: `1` signed, `2` 64-bit inodes, `4` encrypted, `8` always set (LOP: always; AL: names ignore case) |
| `0x20` | u32 | block size |
| `0x30` | u64 | number of inodes |
| `0x38` | u64 | number of blocks (LOP: data blocks; F4: the whole image) |
| `0x40` | u64 | number of blocks of the inode table |
| `0xB8` | 32 bytes | digest of the inode table's first block |
| `0xD8` | u64 | block number of the inode table (F4: 1; F5: 23, the block after the superblock) |
| `0x370` | 16 bytes | seed, or the PS5 marker |
| `0x380` | 32 bytes | ICV, below |

`[2, T]` for the magic, mode, block size, counts, seed and ICV; `0xB8` and `0xD8`: `[AL, PU, T]`.

**ICV:** over superblock bytes `0x000` to `0x5A0`, with `0x380` to `0x3A0` set to zero. PS4: HMAC-SHA256 with the sign
key. PS5: SHA3-256, no key `[T]` for both.

**Super root:** inode 0 in both test files. OR reads its number from `0x48`; LOP writes zero there, and F4 and F5 have
zero `[T]`. Ariel's reader refuses another value.

### 8.2 Inodes

The first `0x64` bytes are common:

| Place | Type | Content |
|---|---|---|
| `0x00` | u16 | mode: `0x8000` file, `0x4000` folder, low bits permissions |
| `0x02` | u16 | links |
| `0x04` | u32 | flags: `0x1` compressed, `0x10` read-only, `0x20000` internal |
| `0x08` | u64 | size in the image |
| `0x10` | u64 | unpacked size when flag `0x1` is set (F4: `0xC80000` stored, `0xC70000` unpacked), else the same as size |
| `0x18` | 4 × u64, 4 × u32 | times: seconds, then nanoseconds |
| `0x48`, `0x4C` | u32 | user, group |
| `0x60` | u32 | number of blocks |

Then the block pointers. The kind follows from the mode:

| Kind | Used by | Inode size | 12 direct, then 5 indirect |
|---|---|---|---|
| unsigned, 32-bit | PS4 inner image | `0xA8` | u32 each, from `0x64` |
| signed, 32-bit | PS4 and PS5 outer image | `0x2C8` | (32-byte digest, u32) each, from `0x64`; indirect from `0x214` |
| signed, 64-bit | the superblock's copy at `0x50` | `0x310` | (32-byte digest, u64) each, from `0x68` |

`[2, T]`. An inode never crosses a block: each block holds `floor(0x10000 / inode size)`, the rest is unused
(LOP, OR). The outer images tested have few inodes, so only the inner PS4 table was near this rule (93 of 390).

### 8.3 From an inode to its blocks

1. `direct[1] == 0xFFFFFFFF`: the blocks follow each other from `direct[0]` `[2, T]` (5 inodes of F4's inner image).
2. Otherwise the 12 direct pointers, then `indirect[0]`: a block of pointers in the inode's own form (4 bytes
   unsigned; 36 bytes signed, 1,820 per block) `[2, T]`.
3. `indirect[1]`: a block of such blocks `[2]`, not tested. A signed file needs it above 12 + 1,820 blocks
   (about 114 MiB), so **almost every game does**. PPT follows up to five levels.

### 8.4 Folders

A folder's blocks hold rows: u32 inode, u32 type (2 file, 3 folder, 4 `.`, 5 `..`), u32 name length, u32 row size,
name `[2, T]`. Row size = (name length + 17) rounded up to 8; a block's last row may be longer, to the block's end, when
under 16 bytes were left (observed 2026-12-30 on one PS4 package, title Q: 64 for 56; no source says it). Row size 0 ends **that block**; reading goes on with
the folder's next block (LP and OR; PPT stops at the first zero: a folder over 64 KiB must be tested).

A reader refuses: a row past the block's end, a name with `/` or `\0`, `..` as a name of type 2 or 3, a folder met
twice, an inode number past the count.

### 8.5 The outer image

- Super root → a path table (`flat_path_table` on PS4, `inode_flat_path_table` on PS5; not needed to read) and
  the folder `uroot`.
- PS4: `uroot` holds one file, `pfs_image.dat`: a PFSC container (8.6).
- PS5: `uroot` holds `pfs_image.dat` (packed blocks) and `naps_pkg_layout.dat` (where each one is, 8.7).

### 8.6 PS4: PFSC and the inner image

| Place | Type | Content |
|---|---|---|
| `0x00` | 4 bytes | `PFSC` |
| `0x08` | u32 | 6 in community packages (LOP, F4); 2 reported in others. Accept both |
| `0x0C`, `0x10` | u32, u64 | block size, twice (`0x10000`) |
| `0x18` | u64 | place of the offset table (F4: `0x400`) |
| `0x20` | u64 | place of the data |
| `0x28` | u64 | unpacked length |

The table has (unpacked length / block size) + 1 u64 offsets, from the start of the PFSC file. The length of block
n is `offset[n+1] - offset[n]`: equal to the block size = stored; smaller = a **zlib** stream (RFC 1950) that
unpacks to exactly one block; larger = a block of zeros `[2; stored: T]`.

The unpacked result is a second PFS: version 1, mode `0x8`, not signed, not encrypted, unsigned inodes, inode
table from block 1 `[2, T]`. Its `uroot` is the title's folder. **`param.sfo` and the icons are not in it**: they
are entries of the container (F4 still has a `sce_sys` folder inside, with other files).

### 8.7 PS5: `naps_pkg_layout.dat`

Layout from PPT (MIT), agreeing with LP; read whole on F5 `[2, T]`, except where marked. Records are bit fields of
LE numbers.

**Header, two u64:**

| Bits | Content |
|---|---|
| first, 0-23 | number of starts − 1 |
| first, 24-25 | codec: 2 = Kraken. PPT writes 0 when it stores every block; Ariel refuses that (`layout-form`), no such file was held |
| first, 26-27 | number of keys − 1 |
| first, 28-31 | number of shuffle patterns |
| first, 32-55 | number of 256 KiB units of the unpacked image |
| second, 0-23 | number of 64 KiB blocks of the packed image |
| second, 24-47 | number of records − 2 |

**Then, in order:** 8 bytes per packed block (empty in LP's files); 8 per shuffle pattern; 6 per start (u40 place
in the unpacked image, u8 mark: `0x40` = a gap begins, or the end); 10 per group of 8 units, `(units + 8) >> 3` groups (u24 number of the
first record, 7 × u8 distances from it); padding to 8; 9 per record.

**Observed in F5, G6 and six add-ons the author holds (2026-12-29); PPT documents the same** (`pkg_files.c` accepts this and refuses other values):

- Zeros after the last record: up to a multiple of 8, then 8 more in every file here (14 bytes in F5, 11 in the add-ons, 12 in G6). PPT
  reports 0, 8 or 12 more, so the reader takes any number up to 12 past that multiple.
- The group table's record for a unit is the first block that **starts** in it or later; for units past the end, the last record.
- The first record is a position. The one before the last record has 0 as its 64 KiB block number, not its place.
- Bit 19 is set in the last record and in no other.
- The zeros between the last file and the superblock are blocks of step 5 too, all at one packed place `[PPT]`.

**Record, 72 bits.** Bit 18 tells the kind:

| Block (bit 18 = 0) | | Position (bit 18 = 1) | |
|---|---|---|---|
| 0-17 | packed place, modulo 256 KiB | 0-17 | end of the block before, modulo 256 KiB |
| 20-37 | unpacked place, modulo 256 KiB | 20-47 | packed 64 KiB block number |
| 38-54 | packed size of the first 128 KiB, − 1 | 48-49 | key number |
| 55-57, 58-60 | kind of the first and second half | 50-71 | packed place / 256 KiB |
| 61-66 | predictor (0) | | |
| 67 | PPT's own "stored" mark; AL: a console refuses it | | |
| 68-71 | shuffle pattern | | |

**The walk:**

1. After a position record, packed place = `(bits 50-71) << 18 | (bits 0-17 of the next block record)`.
2. Unpacked size = ((next block's unpacked place − this − 1) mod 256 KiB) + 1. The last block record only ends
   the list.
3. Packed size = (bits 0-17 of the **next record, whichever kind** − this packed place) mod 256 KiB.
4. Stored: the packed size equals the unpacked one, first kind 1, second kind 1 if over 128 KiB (else 0). A full
   256 KiB block gives a packed size of **0** here; advance by 256 KiB. Leaving this out put the walk on wrong
   bytes in the test.
5. First kind 1, packed size 16 (8 without a second half), first size 8: a block of **one byte repeated**. Its 8 bytes are a Kraken
   array of one symbol, which names the byte. PPT says native readers give zeros for this shape whatever it names, and its writer packs any
   other byte as matches. **Ariel gives the byte it names**, since 2026-12-29 (refused before). Seen in a PS5 game of 108 GB, on the board: 18,849
   such blocks, 18,843 of them zero and 6 naming `0xFF`: six in a row in the middle of one file (1.5 MB), the 16 bytes before the first and the
   16 after the last all `0xFF`, both from blocks of other kinds. For 300 zero blocks of that game the same look gave zeros at all 391 edges. So the game's data there
   is `0xFF`; what a console reads was not seen. In F5, G6 and a third game every one is zero.
6. Packed size 0 that is not stored: the same data as an earlier block at that packed place, the **latest** one `[PPT]`. That block's kinds
   and first size are used; the repeat's own may differ (PPT's test has one that does) and are not looked at. PPT also takes a shorter
   repeat, as the beginning of the block; Ariel refuses another unpacked size (`repeat`). No real file with this form was held.
7. Else Kraken. Kind bits: `4` = matches present, `2` = literals stored as differences `[2]`.
8. The unpacked sizes must add up to the last start. Where they fall short, whole units of 256 KiB were left out: a **gap**, counted
   from the end of the block before it, not from a unit's edge `[G6, PPT]`. The group table tells where the blocks go on, and
   that place must be a start. The gap's own beginning is a start marked `0x40` in G6; PPT's writer names no start there, so
   neither the start nor its mark is required. A start inside a gap must be marked and at a whole unit from its beginning (PPT reads such tables). **A gap reads as zeros**, as
   in PPT's reader; the package has no bytes for it. Anything else that does not add up is refused (`gap`).

**How many blocks begin in a unit:** PPT's writer leaves a gap after 28 files in the first unit and 30 in later ones, G6's after 29 or 30.
Ariel refuses 256 records or more in a unit (`unit-blocks`): one read then has bounded work. A distance in the group table is a u8, so
no writer can put more than 255 in the first seven units of a group together.

PPT keeps four readings of this table for different writers and picks the one that fits. A shuffled block
(bits 68-71 not 0) is refused by PPT; LP can undo it. Ariel: refuse, with its own reason.

**The unpacked PS5 image** (PPT, LP; `[T]` on F5): PFS version 2, mode `0x18` in F5 (bit `0x10` has no source); its superblock is not at the
start but at the next-to-last start of the table (`0xC00000` in F5); the inode table is the block after it (F5: `0xD8` says so too); inodes
of `0xA8` bytes whose u64 at `0x60` is the file's **place in bytes** in the unpacked image, not a block count; the
same folder rows. PPT writes the rows of a folder over 64 KiB without a break at each block; Ariel reads each block as LP's and PS4's, and refuses that form (`inner-row`). Files are contiguous. `param.json` and the icons are container entries.

## 9. How a reader proves it opened an image

Run in this order; each one stops the open with its own reason.

| # | Check | Proves | PS4 | PS5 |
|---|---|---|---|---|
| 1 | digest 1 of entry `0x10` | the passcode and the derivation | yes | yes (not for a clear image) |
| 2 | ICV | the superblock is whole; on PS4 also the sign key | yes | integrity only |
| 3 | digest of the inode table's block, superblock `0xB8` | cipher, key order, tweak rule | yes | yes |
| 4 | digest of each block when it is read (inode or indirect block) | that block | yes | yes |
| 5 | entry `0x40A`: SHA3-256 of each 64 KiB block of the clear image, each digest with its **bytes reversed**; one per block, from the entry's start, in block order, the superblock's included | every block, no inode needed | no | yes |
| 6 | block walk ends at the declared size; every unpacked block has its exact length | the unpacking | PFSC, zlib checksum | block table |
| 7 | inner superblock's magic; `uroot` found; every file in range | the inner image | yes | yes |
| 8 | test packages only: SHA-256 of each file against its source | everything | yes | yes |

An image may be damaged where nobody reads: a full check is 4 or 5 over all blocks, offered as "verify".
PS4 also has key-free digests: container `0x440` = SHA-256 of the whole stored image, `0x460` = of its first bytes
(length: BE32 at `0x438`) `[AL, T]`.

**Controls** (the check must fail; those marked T did here):

| Change | Must fail at |
|---|---|
| one passcode character `T` | 1; if forced past it, 2 on PS4 (the sign key is wrong too), 3 on PS5 |
| tweak and data keys swapped (PS5 `T`) | 3 |
| PS5: bit 47 left out `T` | 3 |
| PS4: the "new crypt" step applied when its bit is clear `T` | 2, 3 |
| one byte flipped in a data block | 4 or 5, that block only |
| one byte flipped in the superblock | 2 |
| one character of the marker changed in a clear PS5 image | 2; with the digest recomputed, 3 |
| first block's byte `0x05` set to `0x80` | refused before any key is computed |

## 10. Kraken decoders (question 6)

The PS5 inner image needs Oodle **Kraken** blocks without their usual header: up to two halves of 128 KiB, the
kinds and sizes coming from the block table.

| Decoder | Declared licence | Finding |
|---|---|---|
| PPT, `Compression/KrakenDecoder.cs` | MIT, says clean-room | fits this block form. Only raw and Huffman-coded arrays; others return "unsupported". The origin claim cannot be checked from the repository |
| KD | MIT, says clean-room | decodes **Mermaid**, not Kraken: not enough |
| crate `oozextract` 0.5.8 (`f787688`) | MIT on crates.io | its README says it is ported from a fork of `ooz`: do not use |
| `powzix/ooz` | GPL-3.0-or-later (the header of `kraken.cpp`; no licence file) | GPL: not usable in the MIT code |
| LP, and PW after it | GPL-3.0 | translated from `ooz`: not even as a reference for code |

So: **one permissive candidate, origin unproven.** Given the project's clean-room rule (`docs/DECISIONS.md`,
2026-12-08), using it is a decision for the author. The alternative is our own decoder, from a written
description of the format; no complete permissive one was found.

**Added the same day, after the author pointed at existing converters:**

- A written description exists: `danzig666/far-ps5pkg` `301b052`, `docs/kraken.md` and `docs/naps-kraken.md` (GPL
  project, facts only; its author says the format knowledge goes back to `ooz`, so the description is not
  independent). It reports that no block of the packages it decoded used the array types PPT refuses.
- A read-only server of a package's files, in place, as a program of its own: `computerguy526/nps5-pkgfsd` `b2e6a04`
  (GPL-3.0-or-later, decoder vendored from another GPL project; clear PS5 images only). A GPL program beside the
  MIT code, talked to through a pipe and shipped with its source, is the other way to have a decoder.
- `desstannsoftware/ps5-pkg-folderizer` is not open source: "All Rights Reserved", and its licence forbids reverse
  engineering. Only its public notes were read.

A PS5 package with only stored blocks and zero blocks needs no Kraken for its files, but F5's file-system tables
were Kraken-packed too, so a reader without it opens only packages stored throughout (AL makes such ones).

## 11. Tools to build test packages (question 7)

| Tool | Licence | Platform | Read | Only claimed |
|---|---|---|---|---|
| PPT `img_create` | MIT | PS5; .NET 10, Windows documented | the source of its keys, image and table; carries public RSA halves only; encrypted, stored or Kraken | the build was not run here; its README says never tested on a console |
| PPT fixture F5 | MIT repository | PS5, ready made | opened here | the recipe of its 8 MiB test file |
| PW | GPL-3.0 | PS5; Windows, Linux, macOS | its key document: ships no private keys | the rest |
| Alembic | GPL-3.0 | PS5, clear or encrypted, stored | its notes | packages launched on a console |
| P5 | GPL-3.0 | PS5, clear; Windows, Linux | README lines; the repository embeds key files | the rest |
| LOP `PkgTool pkg_build` | LGPL-3.0 | PS4; .NET | the image writer: stored PFSC only, never zlib | the build was not run here |

- **PS5:** PPT for encrypted images, Alembic for clear ones. Running a GPL tool to make a test file puts nothing of
  it in the repository.
- **PS4:** LOP is the only open builder found, and its source embeds key material, so it was not downloaded. F4 or any public
  homebrew release covers reading. The missing cases (zlib, new crypt, double indirect) are best made by a
  small writer of our own in the test, which needs no signature: the reader checks none of Sony's.

## 12. Not proven yet

| Point | State | The test that proves it |
|---|---|---|
| A PS5 folder over one block | as PS4's, our own reading; the reader passes on images our test writes. Over 390 inodes: G6 has 1,397 | a real package with one |
| What a console gives for a gap's bytes | the reader gives zeros, as PPT's; no file of G6 has a byte in one | a title that reads there: none expected |
| A one-byte block that names a byte other than zero | PPT: zeros; the format: that byte; refused | a real package with one |
| Whether real packages use array types PPT's decoder refuses | not known | count unsupported blocks over a whole package |
| PS4 zlib blocks | 2 sources; the reader passes on our own, and refuses bytes left after a stream | a PFSC of our own with stored, zlib and zero blocks |
| "New crypt" on PS4 | 1 source, 1 real package by AL | a package with the flag: checks 2 and 3; then the same with the step left out |
| Double indirect blocks | 2 sources; the reader passes on an image our own test writes, from this same document | an outer file over 114 MiB: check 4 on every block |
| Superblock's place of an inode table over one block | LOP writes these pointers 36 bytes apart, the 64-bit form is 40; PPT reads other places | an outer image with over 92 inodes. Not expected with 4 or 5 inodes |
| Folder over 64 KiB | sources differ, PPT's PS5 rows cross blocks (8.7) | an inner image with 3,000 files in a folder: all listed |
| A block table with codec 0 (all stored) | PPT writes it; refused | a package PPT made that way |
| Repeated blocks without a size, shuffled blocks | PPT, LP; the first are read (8.7 step 6), the second refused | one package of each |
| Images made by Sony's debug tool | PPT's and PI5's claims | a homebrew package made with it, if one is ever held |
| The author's ten packages: the tool that made them | not known (the passcode is the default one, section 7) | not needed |
| First publication of the "fake" PS4 key | not found | not needed: the reader never uses it |

**Not read:** the PS4/PS5 developer wiki (HTTP 403 again), shadPS4's removed package code, MkPFS, OpenOrbis' own
tool, KD's format document, most of PPT's Kraken decoder body, most of PU.
