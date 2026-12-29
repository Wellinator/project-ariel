# Kraken blocks of a PS5 community package: the format

What a decoder needs to unpack one block of `pfs_image.dat`. Written 2026-12-29 by the specification side of a
clean-room pair (`research/clean-room/README.md`): the implementer works from this file and
`research/pkg-image-format.md`, never from section 1's sources. How blocks are found: that file, section 8.7.

**State: not complete.** Everything is specified except how a Huffman array sends its code lengths (section 5.3):
no prose source gives those field widths, and F5 has one such table, of the simplest form. A decoder written from
this file can be finished and tested except for that one function, which refuses until 5.3 is settled. Large
files of real packages are expected to need it.

## 1. Sources and marks

| Mark | Source | Use |
|---|---|---|
| K | `danzig666/far-ps5pkg` `301b052`, `docs/kraken.md` | facts. GPL project; its author says the knowledge goes back to `ooz`, and that he checked over 700,000 blocks of a real package |
| N | same commit, `docs/naps-kraken.md` | facts, the same author |
| R | `computerguy526/nps5-pkgfsd` `b2e6a04`, `docs/kraken-review.md` | facts: limits. A prose review of another GPL decoder |
| G1, G2, G3, G4 | Fabian Giesen's articles on Oodle entropy coding, `fgiesen.wordpress.com`: 2021-07-09 (big picture), 2021-08-30 (Huffman), 2022-04-04 (three streams), 2023-10-29 (six streams) | by one of the format's authors |
| T | tested here on F5 (`pkg-image-format.md` section 3) with a throwaway decoder, since deleted | a rule marked T was needed for the right result; section 9 has the changes that were tried |
| T= | used on F5, but F5 cannot tell it from the alternative named | weaker than T |
| I | inference of this document | not stated by any source |

K, N and R all descend from one line of knowledge: count them as **one** source. No decoder's source code was
opened for this document. The writer is a language model, which may have met such code in training: nothing was
filled in from memory, and what the sources do not say is marked **not known**.

## 2. Terms and bit order

- **Block:** up to 262,144 bytes unpacked. **Half:** 131,072 bytes, or less for a block's last. **Array:** a run of
  bytes with a header of its own, stored or entropy-coded. **Position:** bytes of the block already written.
- Array headers are big-endian; the two length prefixes inside Huffman data are little-endian [K, T for the 16-bit one].

A bit reader has two properties:

| Property | Values |
|---|---|
| Byte direction | *forward*: from the first byte of its range upwards. *Backward*: from the last byte downwards |
| Bit order in each byte | *high first*: bit 7 to bit 0. *Low first*: bit 0 to bit 7 |

Going backward changes the order of the bytes only, not of the bits in a byte [K, T].

- A field of n bits read high first has its first bit as the most significant.
- Refill is the implementer's choice; it is not visible in the format.
- A reader that passes its end yields zero bits [K]. It must still count them: **bytes used** = bits taken, divided by
  8 and rounded up. Every range is checked after decoding by its bytes used (sections 5.4, 6.4, 6.5).

| Data | Bit order | Source |
|---|---|---|
| Huffman code lengths | high first | K, T |
| Huffman symbols | low first | K, G2, T |
| Offset bits, long lengths | high first | K, T |

## 3. Block and halves

Inputs, all from the block table: packed bytes, unpacked size U, first packed size F, kinds of both halves.

| U | Halves |
|---|---|
| 131,072 or less | one: all the packed bytes, U bytes out |
| more | first: packed bytes `[0, F)`, exactly 131,072 out. Second: packed bytes `[F, end)`, U − 131,072 out |

[K, N, T]

**Kind of a half** (3 bits):

| Bit | Meaning | Source |
|---|---|---|
| 4 | the half is an LZ half (section 6) | K, N, T |
| 2 | its literals are differences; clear: raw. Only for an LZ half | K, N, T |
| 1 | **not known.** F5: set in all first halves; in second halves, set when stored and clear when LZ. Do not act on it | T (observation) |

**A half without bit 4** [K, N; not in F5]: if its packed size equals its unpacked size, the bytes are stored.
Otherwise it is one array (section 4) that must use all the packed bytes and give exactly the half's size.

A whole stored block and a block of zeros are recognised from the table before any of this
(`pkg-image-format.md` 8.7, steps 4 and 5) and never reach the decoder.

**The second half and the first** [K, N; T for all]:

- Its matches may start in the first half. The limit is the start of the block.
- Its difference literals may refer to bytes of the first half (I: the same rule; F5 has no such second half).
- It has no 8 raw bytes at its start (6.1).
- Its recent offsets start again at 8, 8, 8 (6.6). Nothing else is carried over.

So the halves are decoded in order into one buffer.

## 4. Array header

The first byte: bit 7 = short form, bits 4 to 6 = type.

**Type 0, stored** [K]:

| Bit 7 | Header | Size | F5 |
|---|---|---|---|
| set | 2 bytes, big-endian | the low 12 bits | not seen |
| clear | 3 bytes, big-endian | the low 18 bits | T |

The content follows, unchanged. A size of 0 is a valid empty array (I; not in F5).

**Other types** [K]. Read the header as one big-endian number:

| Bit 7 | Header | Packed size P | Unpacked size D | F5 |
|---|---|---|---|---|
| set | 3 bytes | bits 0-9 | bits 10-19, + P + 1 | not seen |
| clear | 5 bytes | bits 0-17 | bits 18-35, + 1 | T |

P counts the bytes after the header. The next array starts right after them.

| Type | Content | Do |
|---|---|---|
| 0 | stored | decode |
| 2 | Huffman, one group of three streams | decode |
| 4 | Huffman, two groups | decode |
| 1 | tANS | refuse: `kraken-array-tans` |
| 3 | run lengths | refuse: `kraken-array-rle` |
| 5 | made of several arrays | refuse: `kraken-array-multi` |
| 6, 7 | not known; no source names them | refuse: `kraken-array-unknown` |

Reasons for refusing: K reports that none of types 1, 3 and 5 was in the packages it decoded, its own code for them was never
checked against data, and it does not describe them well enough to write one. The names are suggestions. Each type has
its own, so that a report from a real package says what is missing.

**Array limits** (unpacked size) in an LZ half of size H:

| Array | Limit | Source |
|---|---|---|
| literals | H | K, R |
| commands | H | R |
| offset codes | number of commands | R |
| length codes | H / 4, rounded down | K, R |

Check the limit before allocating or decoding.

## 5. Huffman arrays (types 2 and 4)

### 5.1 Layout

The P packed bytes hold, in this order [K; T for type 2]:

1. the code lengths (5.3), high first, padded to a whole byte;
2. type 2: one group. Type 4: a 24-bit little-endian length L, a first group of L bytes, then a second group
   with all the remaining bytes. L counts the first group's own 2-byte prefix.

With D symbols in the array, type 2's group gives all D. In type 4 the first group gives the first
`(D + 1) / 2` (rounded down), the second the rest [K; G4 confirms front half and back half]. Both groups use the
same code.

That a group starts on the byte after the last one the code lengths touched is T for the sparse list, and assumed (I)
for the other forms.

### 5.2 From code lengths to codes

- Lengths are 1 to 11 bits [K, G2].
- The lengths must fill the code space exactly: the sum of `2^(11 − length)` over all symbols is 2,048 [G2, for a
  valid code]. Refuse any other sum.
- Codes are given in increasing order, shorter lengths first, as in the canonical code of G2: the first code is
  all zeros; the next is the one before plus 1, with zeros added at the right when the length grows.
- **Equal lengths:** K says they keep the order in which the symbols were sent; G2 says the order of the symbol's
  value. These agree when symbols are sent in increasing order. T=: F5's only table is increasing. For a sparse list that is
  not increasing the answer is **not known**: refuse it (`kraken-huffman-order`).
- A code's first bit (the most significant of its canonical value) is the first one read from the stream [G2]. With
  low-first streams, a lookup by the next 11 bits therefore needs the code's bits reversed. Not proven by F5, whose
  codes are one bit long.

### 5.3 How the code lengths are sent: incomplete

The stream is read high first. Its first bits select the form [K]:

| First bits | Form | State |
|---|---|---|
| `0`, `0` | sparse list | one field is ambiguous |
| `0`, `1` | runs | field widths **not known** |
| `1`, `0` | newer form | field widths **not known** |
| `1`, `1` | no source names it | refuse |

**Sparse list.** In order: a count of symbols, a field giving the width of the lengths, then per symbol its value and its
length [K].

- The count has 8 bits (T; R's limit of 255 agrees).
- The value has 8 bits (T).
- The width field is **ambiguous**. Two readings give the same result on F5:
  (a) 3 bits hold w, and each length is sent as length − 1 in w bits;
  (b) 2 bits hold w − 1, and each length is sent as length − 1 in w bits.
  F5's bits: `00 00000010 00000000000 11111000 000` = form, count 2, eleven zero bits, value 248, padding. The eleven
  zeros are the width field, the value 0 and, in (b), its length. That the lengths are sent minus 1 is I: both symbols
  must have length 1 (5.2) and the bits are zero.
- **Rule until settled:** accept a list when both readings are valid (values distinct and increasing, 5.2's sum
  exact) **and** give the same symbols, lengths and next byte. Otherwise refuse (`kraken-huffman-sparse`). F5's table passes.
- Count 1: the array is that byte D times [K]. Whether the width field is present, and what follows, is **not known**: refuse.
- Count 0: **not known**: refuse.

**Runs.** Known [K]: gaps of unused byte values alternate with runs of used ones; the counts are in an
Exp-Golomb code; each length is a signed difference, in zigzag form, from a running average, in Exp-Golomb with
0 to 3 extra bits. R adds that a run is never empty and that reading ends at value 256.
**Missing:** whether a gap or a run comes first and how that is told; the order of the Exp-Golomb count (its k) for
gaps and runs, and any constant added; where the 0 to 3 is sent; the zigzag's sign rule; the average's start value,
weights and rounding.

**Newer form.** Known [K]: a count of symbols; a number of "range" values in a truncated binary code; one unary
value per symbol, with optional extra low bits; each length is a zigzag difference from a running sum; the range
values then say which byte values are used: an optional leading gap, then pairs (run, gap). R adds: fewer than
128 ranges, and the count of symbols plus range values stays within its buffers.
**Missing:** the widths of the count and of the extra-bit field; the limit the truncated binary code uses; whether zeros
or ones make the unary part; whether low bits follow each value or come after all of them; the start and scaling of
the running sum; how the ranges are coded and how the leading gap is marked.

**How to settle it, for the main session to choose:**

1. The author allows the specification side to read one permissive source for this function alone. The candidate, PPT
   (MIT), says it is clean-room, but its origin is unproven (`pkg-image-format.md` section 10).
2. Work it out from data. The checks are strong: the code space must be exact (5.2), the next two bytes must
   be a possible A length, and three streams must end on exact bytes (5.4). It needs many tables, from a package the author
   allows to be read; F5 has none of these two forms.
3. A better prose description. None was found (section 11).

### 5.4 A group of three streams

A group of n symbols, all read low first [K, G3, T]:

| Place | Content |
|---|---|
| bytes 0-1 | a: length of stream A in bytes, little-endian |
| 2 to 2 + a | stream A, forward |
| the rest | shared: C forward from its start, B backward from its end |

Symbols come out in turn: A, B, C, A, B, C, … up to n; symbol i comes from stream i mod 3. T= for the names of A and B:
F5 gives the same bytes with the two exchanged. K states the order, and G3's numbering of the streams agrees.

After the last symbol: A used exactly a bytes; B and C together used exactly the shared bytes. Otherwise refuse [K, T].

## 6. An LZ half

H is the half's unpacked size. The packed bytes hold, in this order [K, N, T]:

| # | Part | Section |
|---|---|---|
| 1 | 8 raw bytes, only when the position is 0 | 6.1 |
| 2 | the excess header, 1 or 2 bytes | 6.2 |
| 3 | array: literals | 4 |
| 4 | array: commands, a byte each | 6.6 |
| 5 | array: offset codes | 6.4 |
| 6 | array: length codes | 6.3 |
| 7 | offset bits: all bytes up to the last part | 6.4 |
| 8 | long lengths: the last E bytes | 6.5 |

### 6.1 The first bytes

At position 0 only, the first 8 bytes are copied to the output. They count towards H. A half at position 0 with H
below 8 has no known form: refuse (I).

### 6.2 The excess header

One byte x [K, N]:

| Bits | Meaning | F5 |
|---|---|---|
| 7 | set: the form described here | T; all 21 halves |
| 6 | must be clear | T |
| 5 | a second byte y follows | never set |
| 0-4 | low bits of E | T |

E = `x & 31`, or with bit 5 set, `32 + ((x & 31) | (y << 5))`. E must not be larger than what is left of the half.

Bit 7 clear means the half has no last part and its long lengths are mixed with the offset bits. K describes that form
in outline and never saw it in a PS5 package. Refuse it: `kraken-no-excess`.

The first byte of the offset codes array with bit 7 set means another form, with scaled offsets. The sources
name it but do not describe it. Refuse it: `kraken-scaled-offsets`. So the short array header of section 4 cannot
appear there.

### 6.3 Length codes

Each code is a byte v. Its value is v + 3 for v up to 254, and 255 + (the next long length) + 3 for v = 255
[K, T]. Long lengths are taken in the order of the codes.

### 6.4 Offsets

One offset per code c, in order. The low 4 bits of c are `low`, the high 4 are `high`.

```
n        = high + 4                    number of bits to read
distance = ((2^n + bits) * 16) + low - 248
```

[K, T for n = 4, 5, 6, 12 and 13]. The smallest result is 8.

- Bits come from two readers on part 7, high first: the 1st, 3rd, 5th… offset from the forward one, the 2nd, 4th, 6th…
  from the backward one [K, T].
- After the last offset, both readers together must have used exactly the bytes of part 7 [K, T].
- `high` = 15 has a longer form for distances over 8 MiB [K]. A block is 256 KiB, so `high` of 11 or more is always
  out of range (smallest distance 524,040): refuse it (I). No read is then longer than 14 bits.

### 6.5 Long lengths

Two readers on part 8, high first: the 1st, 3rd… value from the forward one, the 2nd, 4th… from the backward one
[K, T].

One value: count the zero bits before the first 1; call it z. The number made of that 1 and the next z + 6
bits, minus 64, is the value [K, T]. With z = 0 this is 7 bits and gives 0 to 63.

- z over 11 is always out of range (the value is at least 262,144 − 64): refuse it at the 12th zero (I).
  This also stops the search for a 1 in a range that is all zeros.
- After the last value both readers together must have used exactly E bytes [K, T]. With no code 255, E is 0 (I).

### 6.6 Commands

State at the start of each half: three recent offsets, most recent first, all 8 [K for the value; T].

| Bits of the command | Field | Meaning |
|---|---|---|
| 0-1 | literals | 0 to 2: that many. 3: the next length value |
| 2-5 | match | 0 to 14: that number + 2. 15: 14 + the next length value |
| 6-7 | offset | 0 to 2: that recent offset. 3: the next one of 6.4 |

[K, T for all]. For each command, in this order:

1. Take the literal count, and write the literals (6.7) with the recent offset **as it was before this command**.
2. Take the match length. When one command takes two length values, the literals' comes first.
3. Choose the offset and move it to the front. A new one pushes the oldest out; a recent one moves to the front and those
   that were before it move back one place.
4. Copy the match: each byte from `position − offset`, in order, so a match longer than its offset repeats the bytes
   it has just written.

After the last command, the literals that are left are written, by the same rule as in step 1. They must end the half
exactly [K, T]. In F5 all 21 halves end with 8 such literals. Whether a valid half always does is **not known**: do not require it.

### 6.7 Literals

- Raw: the byte itself.
- Differences: the byte plus the output byte at `position − (most recent offset)`, modulo 256 [K, N, T]. Byte by byte: a
  run longer than the offset uses bytes the same run wrote.

A half with no commands is legal (I): only literals.

## 7. The end of a half and of a block

All of these hold, or the block is refused [K, T]:

- the output is exactly H bytes longer;
- every literal, offset and length value was used, and none was missing;
- parts 7 and 8 were used exactly (6.4, 6.5), and every Huffman group too (5.4);
- the block's halves give U bytes.

**There is no checksum.** A changed literal byte decodes to a wrong output of the right size [K; seen here: of 400
damaged blocks, 272 were refused and 128 gave wrong or equal bytes of the right size]. Integrity comes from the outer image's
digests (`pkg-image-format.md` section 9, checks 4 and 5): check them before unpacking.

## 8. Bounds for hostile input

Use sizes that cannot wrap (add in 64 bits, or compare with what is left).

| # | Before | Check |
|---|---|---|
| 1 | anything | U is 1 to 262,144; packed size is above 0 and below U; the output buffer holds U |
| 2 | splitting | U over 131,072: F is above 0 and below the packed size |
| 3 | 8 raw bytes | 8 bytes in the input; H at least 8 |
| 4 | excess header | 1 byte, and the second when bit 5 is set; E fits in what is left |
| 5 | array header | its 2, 3 or 5 bytes lie before part 8 |
| 6 | array content | its packed size lies before part 8; its unpacked size is within section 4's limit |
| 7 | code lengths | reading stays inside the array's P bytes; count, values, lengths and sum as in 5.2 and 5.3; no value twice |
| 8 | type 4 | 3 bytes for L; L at least 2 and within what is left; 2 bytes left for the second group |
| 9 | group | 2 bytes for a; a within the group |
| 10 | offset | `high` below 11; one code for each command that asks for one |
| 11 | long length | z at most 11; a count of values equal to the count of codes 255 |
| 12 | literal run | within the literals left **and** the half's space left |
| 13 | match | offset at least 8 and at most the position; length within the half's space left |
| 14 | difference literals | the recent offset is at most the position. It holds by itself after 13, and at the start of the block because of the 8 raw bytes; assert it |
| 15 | length value | one is left when a command asks for it |

Notes:

- A wide copy (8 or 16 bytes at once) must not write past the half, nor read past the literals, and must give the byte-by-byte
  result when the offset is smaller than the copy's width. The smallest offset is 8.
- The work is bounded: each command writes at least 2 bytes, each symbol gives one byte, and no loop runs on a count taken from the
  input that was not checked first. There is no recursion once type 5 is refused.
- Memory: the arrays of a half are at most H + H + H + H/4 bytes, and offsets and lengths held as 32-bit numbers
  at most 4 × H and 4 × H/4 (I, from section 4). R found the same order in another decoder.
- "Packed size below U" in 1: an equal size is a stored block. A larger one has no known meaning.

## 9. What F5 proved

F5 has 11 Kraken blocks: 10 with two halves and one with one, 21 LZ halves. Eight blocks are the same bytes repeated, so
**4 different blocks, 7 different halves**.

- All 11 give their exact size; the whole unpacked image is 13,238,272 bytes (`0xCA0000`), as the table says.
- The 2 MiB unpacked from the eight equal blocks (`0x20323A` to `0x40323A`) hold `(31 × i) mod 256` at every i.
- The inner superblock is at `0xC00000`: version 2, magic 20130315, mode `0x18`, block size `0x10000`, 12 inodes. Its five
  folders parse, 19 rows, every inode number in range: `inode_flat_path_table`, `apr_flat_path_table`,
  `afid_to_ino_table`, `uroot`, and under it `data`, `sce_sys` (`keystone`, `pfs-version.dat`, `about/right.sprx`) and
  `payload.bin` of 8 MiB at `0x323A`. Places and sizes in the inodes match the starts in the block table.
- Nothing in the sources' rules had to be corrected by the data.

**Vectors** (SHA-256):

| Block at | Packed | U | Kinds, F | Packed digest | Unpacked digest |
|---|---|---|---|---|---|
| `0x20323A` | 100 | 262,144 | 7, 4, 71 | `47b3f6cf05deb197…` | `1d5f3d1b4e60e759d96b7c7bc439f2b475fda84391af7c5a0e8a06aa95549f74` |
| `0xC00000` | 493 | 262,144 | 5, 4, 249 | `0a68bfa30bcf9f1c…` | `9078f51f2e388ab801d4cfecf6e2cf04ed7e1ac8f76f493de8176714445d466b` |
| `0xC40000` | 217 | 262,144 | 5, 4, 114 | `2dd284c4547294b4…` | `6f9a1a7b70455e2ec0e055471bf0983fe68d4e2ead46027f9078916318dcc4bc` |
| `0xC80000` | 149 | 131,072 | 5, 0, 149 | `1398cb6b3109c2e1…` | `6d6f9d7a209033766f77ee3be49357f4f391732cabf500a009729f957907cc58` |

Whole unpacked image: `ad1c7795f0d41483c55d7695eb1e6eec17dd27d9fe9af98daa6721e5916af474`.

**Rules changed on purpose,** over the 11 blocks (same bytes / other bytes / refused):

| Change | Result |
|---|---|
| Huffman symbols read high first | 3 / 8 / 0 |
| symbols taken A, C, B | 3 / 8 / 0 |
| symbols taken B, A, C | 11 / 0 / 0: F5 cannot tell |
| equal lengths by value instead of by order sent | 11 / 0 / 0: F5 cannot tell |
| width field of 5.3 read as (b) | 11 / 0 / 0: F5 cannot tell |
| first offset from the backward reader | 8 / 0 / 3 |
| first long length from the backward reader | 0 / 2 / 9 |
| length value + 2, or + 4 | 0 / 0 / 11 each |
| match's length value before the literals' | 0 / 0 / 11 |
| recent offset not moved to the front | 9 / 2 / 0 |
| recent offsets kept from half to half | 10 / 1 / 0 |
| difference literals with the command's new offset | 3 / 0 / 8 |
| difference literals taken as raw | 3 / 8 / 0 |
| last literals taken as raw | 3 / 8 / 0 |
| 8 raw bytes at both halves | 1 / 0 / 10 |

"Other bytes" with no refusal is why a test compares digests, not only sizes. These changes are also good
controls for the implementer's test.

## 10. What F5 does not exercise

| Path | Known from |
|---|---|
| Huffman type 4 | K, G4 |
| Huffman codes over 1 bit; code lengths in the runs form and the newer form | K in outline (5.3) |
| Short array headers (2 and 3 bytes), empty arrays | K; empty: I |
| Huffman on commands, offset codes or length codes | K: any array may use any type |
| Two-byte excess header | K |
| A half that is not LZ inside a Kraken block; a block with kinds of both sorts | K, N |
| Difference literals in a second half | K, N |
| Offsets with n = 7 to 11 and 14 | K |
| Half sizes other than 131,072 | K, N |
| Refused forms: types 1, 3, 5, 6, 7, no excess, scaled offsets | none in F5 |

A test for these needs blocks made by hand from this document (stored arrays, short headers, an excess of 32 or more,
type 4 with the table F5 has), which prove the code against this document, not the document against a real
packer.

## 11. Not known

| Point | What is missing | Effect until settled |
|---|---|---|
| Code lengths, runs form and newer form | field widths and constants (5.3) | such arrays are refused; most compressed game data is expected to have them (I: K saw Huffman types 2 and 4 in real packages and says both schemes exist, not how often) |
| Sparse list | width field; form with one symbol; order when not increasing | accepted only where the readings agree |
| Kind bit 1 | meaning | ignored |
| Array types 6 and 7 | everything | refused |
| Smallest H of a half at position 0; whether 8 last literals are required | no source | H under 8 refused; last literals not required |
| Forms without excess, scaled offsets, types 1, 3 and 5 | full description | refused; K saw none in 714,461 blocks |

**Read for this document:** K, N, R; G1 to G4; Giesen's "Reading bits in far too many ways, part 2" (2018-02-20);
Charles Bloom's blog, search pages for Kraken, Huffman and code lengths (general methods, no field of this format);
the descriptions, not the code, of pull requests `aseel-707/AnyPS5` 78 and `theintonerzero/fenji` 262 and the note
`oodle-kraken-tools.md` of `PSBrew/MkPFS` (they name parts of `ooz`; no fact here comes from them).
**Seen in search results, not opened:** source pages of `ooz` ports on docs.rs and GitHub.
