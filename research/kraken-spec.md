# Kraken blocks of a PS5 community package: the format

What a decoder needs to unpack one block of `pfs_image.dat`. Written 2026-12-29 by the specification side of a
clean-room pair (`research/clean-room/README.md`): the implementer works from this file and
`research/pkg-image-format.md`, never from section 1's sources. How blocks are found: that file, section 8.7.

**State: complete for every form that has been reported in a PS5 package** (completed 2026-12-29, the same day). The
code lengths (5.3) and the two forms of a half that were missing (6.2, 6.4) are now specified, and most of them were checked
byte for byte on public data (section 9). Still refused: array types 1, 3 and 5, which no source saw in a PS5 package.
Section 10 lists what rests on reading alone, section 11 what is refused.

## 1. Sources and marks

| Mark | Source | Use |
|---|---|---|
| K | `danzig666/far-ps5pkg` `301b052`, `docs/kraken.md` | facts. GPL project; its author says the knowledge goes back to `ooz`, and that he checked over 700,000 blocks of a real package |
| N | same commit, `docs/naps-kraken.md` | facts, the same author |
| R | `computerguy526/nps5-pkgfsd` `b2e6a04`, `docs/kraken-review.md` | facts: limits. A prose review of another GPL decoder |
| G1, G2, G3, G4 | Fabian Giesen's articles on Oodle entropy coding, `fgiesen.wordpress.com`: 2021-07-09 (big picture), 2021-08-30 (Huffman), 2022-04-04 (three streams), 2023-10-29 (six streams) | by one of the format's authors |
| S | decoder sources, only the functions needed: `far-ps5pkg` `301b052` `src/kraken.cpp` (GPL); PPT `2ab6d45` `Compression/KrakenDecoder.cs` (MIT, origin unproven); `powzix/ooz` `0503806` `kraken.cpp` (GPL-3.0-or-later) | facts. "S" alone: they agree. Differences are named |
| D | public data made by the format's own compressor (section 9.2) | byte-exact results; the strongest mark here |
| T | tested here on F5 (`pkg-image-format.md` section 3) with a throwaway decoder, since deleted | a rule marked T was needed for the right result; section 9 has the changes that were tried |
| T= | used on F5, but F5 cannot tell it from the alternative named | weaker than T |
| I | inference of this document | not stated by any source |

K, N, R and S all descend from one line of knowledge: count them as **one** source. D and T are independent of it. **Decoder
source code was opened for this document** (S): only facts of the format were taken, and nothing here
describes how those programs are built. An implementer must not open them. The writer is a language model, which may
have met such code in training. What no source says is marked **not known**.

## 2. Terms and bit order

- **Block:** up to 262,144 bytes unpacked. **Half:** 131,072 bytes, or less for a block's last. **Array:** a run of
  bytes with a header of its own, stored or entropy-coded. **Position:** bytes of the block already written.
- Array headers are big-endian; the two length prefixes inside Huffman data are little-endian [K, T for the 16-bit one].

A bit reader has a **byte direction** (*forward*: from the first byte of its range upwards; *backward*: from the last byte
downwards) and a **bit order in each byte** (*high first*: bit 7 to bit 0; *low first*: bit 0 to bit 7). Going backward changes
the order of the bytes only, not of the bits in a byte [K, T, D].

- **Huffman symbols are read low first** [K, G2, T, D]. Everything else, that is code lengths, offset bits and long lengths, is read high
  first [K, T, D].
- A field of n bits read high first has its first bit as the most significant.
- A reader that passes its end yields zero bits [K]. It must still count them: **bytes used** = bits taken, divided by
  8 and rounded up. Every range is checked after decoding by its bytes used (sections 5.4, 6.4, 6.5).

## 3. Block and halves

Inputs, all from the block table: packed bytes, unpacked size U, first packed size F, kinds of both halves.

U of 131,072 or less: one half, all the packed bytes, U bytes out. More: the first half is packed bytes `[0, F)` and gives exactly
131,072; the second is `[F, end)` and gives U − 131,072 [K, N, T].

**Kind of a half** (3 bits):

| Bit | Meaning | Source |
|---|---|---|
| 4 | the half is an LZ half (section 6) | K, N, T |
| 2 | its literals are differences; clear: raw. Only for an LZ half | K, N, T |
| 1 | **not known.** F5: set in all first halves; in second halves, set when stored and clear when LZ. The decoders in S ignore it. Do not act on it | T (observation), S |

**A stored half:** if its packed size equals its unpacked size, the bytes are stored, **whatever its kind** (found by the
review, 2026-12-29: S agrees, one public file has two with bit 4; D). **A half without bit 4** that is smaller [K, N; not in F5] is one array (section 4) that must use all the packed bytes and give exactly the half's size.

Whole stored blocks and blocks of zeros are recognised from the table first (`pkg-image-format.md` 8.7, steps 4 and 5).

**The second half and the first** [K, N; T for all]:

- Its matches, and its difference literals (D), may refer to bytes of the first half. The limit is the start of the block.
- It has no 8 raw bytes at its start (6.1).
- Its recent offsets start again at 8, 8, 8 (6.6). Nothing else is carried over.

## 4. Array header

The first byte: bit 7 = short form, bits 4 to 6 = type.

**Type 0, stored** [K]:

| Bit 7 | Header | Size | F5 |
|---|---|---|---|
| set | 2 bytes, big-endian | the low 12 bits | not seen (S) |
| clear | 3 bytes, big-endian | the low 18 bits; bits 18 and 19 must be 0 (S) | T |

The content follows, unchanged. A size of 0 is a valid empty array (I; not in F5).

**Other types** [K]. Read the header as one big-endian number:

| Bit 7 | Header | Packed size P | Unpacked size D | F5 |
|---|---|---|---|---|
| set | 3 bytes | bits 0-9 | bits 10-19, + P + 1 | not seen; D |
| clear | 5 bytes | bits 0-17 | bits 18-35, + 1 | T |

P counts the bytes after the header. The next array starts right after them. P must be below D (S; the short form cannot
break this).

A short header has bit 7 set, and in two places that bit already means something else: the first byte of a half's literals
array when there is no excess header (6.2), and that of its offset codes array when offsets are not scaled (6.4). A
short header cannot be used there.

| Type | Content | Do |
|---|---|---|
| 0 | stored | decode |
| 2 | Huffman, one group of three streams | decode |
| 4 | Huffman, two groups | decode |
| 1 | tANS | refuse: `kraken-array-tans` |
| 3 | run lengths | refuse: `kraken-array-rle` |
| 5 | made of several arrays | refuse: `kraken-array-multi` |
| 6, 7 | do not exist: every decoder in S calls them damage | refuse as damaged |

Reasons for refusing 1, 3 and 5: K reports none in the packages it decoded, and none was in the 1,682 LZ halves of 9.2. They do exist:
S has code for them, other codecs of the same family use them often, and two tiny Kraken files of unknown making (`kraken-restart*` of
`oozextract`) have type 3. A specification could be written from the same
sources if a package ever needs one. The names are suggestions; each type has its own, so that a report says what is missing.

**Array limits** (unpacked size) in an LZ half of size H: literals and commands, H each; offset codes, the number of commands;
length codes, H / 4 rounded down [K, R, S]. Check the limit before allocating or decoding.

## 5. Huffman arrays (types 2 and 4)

### 5.1 Layout

The P packed bytes hold, in this order [K; T for type 2]:

1. the code lengths (5.3), high first, padded to a whole byte;
2. type 2: one group. Type 4: a 24-bit little-endian length L, a first group of L bytes, then a second group
   with all the remaining bytes. L counts the first group's own 2-byte prefix.

With D symbols in the array, type 2's group gives all D. In type 4 the first group gives the first
`(D + 1) / 2` (rounded down), the second the rest [K; G4 confirms front half and back half]. Both groups use the
same code. The first group, or L, starts on the byte after the last one the code lengths touched, in every form (S; T for the sparse
list, D for all three). The padding bits have no meaning; do not require zeros (I).

### 5.2 From code lengths to codes

- Lengths are 1 to 11 bits [K, G2, S].
- The lengths must fill the code space exactly: the sum of `2^(11 − length)` over all symbols is 2,048 [G2, for a
  valid code]. Refuse any other sum.
- Codes are given in increasing order, shorter lengths first, as in the canonical code of G2: the first code is
  all zeros; the next is the one before plus 1, with zeros added at the right when the length grows.
- **Equal lengths** keep the order in which the symbols were sent [K, S]. In the runs and newer forms that is always the order of
  the symbol's value, as G2 says. Only a sparse list can be sent in another order, and none was found in real data:
  for that case the rule rests on reading alone.
- A code's first bit (the most significant of its canonical value) is the first one read from the stream [G2]. With
  low-first streams, a lookup by the next 11 bits therefore needs the code's bits reversed [D].

### 5.3 How the code lengths are sent

All of it is read high first. `zz(v)` turns a number v ≥ 0 into a signed one: v / 2 when v is even, −(v + 1) / 2 when odd (0, −1, 1, −2, 2, …).
Divisions with ⌊ ⌋ round down. The first two bits select the form [K, S]:

`00` sparse list [T, D]; `01` runs [D]; `10` newer form [D]; `11` invalid (S): refuse as damaged.

**Sparse list** [S]. A count N of 8 bits, then:

- N = 0: invalid.
- N = 1: the symbol, 8 bits, and nothing else: no width field and no length. See "One symbol" below. D (one file).
- N = 2 to 255: a width w of 3 bits, valid from 0 to 4; then N times the symbol (8 bits) and its length − 1 (w bits; none
  when w is 0). A length above 11 is invalid. A symbol sent twice: refuse (I). T for w = 0, D for w = 2.

**Runs** [S, D]. The 256 byte values are covered in order from 0 by *gaps* (values not used) and *runs* (values with a
code), in turn.

1. e, 2 bits: how many low bits each length has.
2. One bit says what comes first: 1 a run, 0 a gap.
3. A gap is a *count*. A run is a *count*, then one *length value* per symbol of the run.
4. It ends when the values covered reach exactly 256, after a gap or after a run. Going past 256 is invalid.

*Count:* z zero bits, a 1 bit, then z + 1 bits holding x. The count is 2^(z+1) − 1 + x. So `10` = 1, `11` = 2, `0100` = 3. It is never 0;
z over 7 is invalid.

*Length value:* q zero bits, a 1 bit, then e bits holding x: v = q × 2^e + x. q over ⌊20 / 2^e⌋ is invalid.
The length comes from v and a running average A, which starts at 32 and goes on through the gaps:

- length = ⌊(A + 2) / 4⌋ + zz(v), and it must be 1 to 11;
- the new A = length + ⌊(3 × A + 2) / 4⌋.

A table of one symbol in this form: two of the decoders in S refuse it and one accepts it. Refuse it.

**Newer form** [S, D]. In this order:

1. e, 2 bits: how many low bits each length has.
2. N − 1, 8 bits: N symbols, 1 to 256.
3. R, the number of *range values*. For N = 256 it is not sent and is 0. Otherwise it is one of M = 2 × min(N, 257 − N) possible values,
   0 to M − 1, in truncated binary: with y the smallest number such that 2^y ≥ M, and u = 2^y − M, the values below u take
   y − 1 bits and the others are sent as value + u in y bits. For M = 2 that is one bit.
4. N + R unary numbers, each a run of zero bits closed by a 1: first one for each symbol, then one for each range value.
5. The low bits of the symbols only, all together: N times e bits. v = unary × 2^e + low bits.
6. The extra bits of the range values, in their order (below).

*Lengths:* a running sum Q starts at 30. For each v: length = ⌊Q / 4⌋ + 1 + zz(v), which must be 1 to 11; then Q = Q + zz(v). A valid v is
never above 20 (I, from the limits of a length), so a unary number can be refused early.

*Ranges:* they say which byte values the N lengths belong to, in increasing order. A range value g becomes a number of byte values
with its extra bits x:

| Kind | Extra bits | Number | Largest g |
|---|---|---|---|
| gap | g + 1 | 2^(g+1) − 1 + x | 7 |
| run | g | 2^g + x | 8 |

If R is odd, the first range value is a gap before the first symbol; if even, the symbols start at byte value 0. The rest are pairs: a run, then the gap after it.
The last run is not sent: it is all the symbols still without a value. It must have at least one, and the byte values must not pass 255.

**One symbol** (N = 1; sparse or newer form): the array is that byte D times [S, D for the sparse form]. The sum rule of 5.2 does not
apply, and there is no L and no group. The one real example ends with the code lengths; S does not check for extra bytes, so ignore them (I).

**Vectors.** Made for this document. "Form" says where the form itself was checked; each vector was checked only
against this text, by two readers and an encoder.

| # | Bytes | Bits used | Result (symbol:length) | Form |
|---|---|---|---|---|
| S1 | `00 56 80` | 18 | one symbol, 90 | real |
| S2 | `01 12 08 84 a1 c8 90` | 53 | 65:1 66:2 67:3 68:3 | real |
| S3 | `01 12 24 87 20 88 48` | 53 | 68:3 67:3 65:1 66:2, so 68 is `110` and 67 is `111` | reading |
| R1 | `4a 80 02 02 22 07 e8` | 53 | 0:1 1:2 2:3 3:3 (e = 0; starts with a run, ends with a gap) | real |
| R2 | `50 21 28 30 cd 84 11 81 38` | 71 | 65:2 66:2 67:3 68:3 100:2 (e = 1; starts with a gap) | real |
| R3 | `60 1f f8 a5` | 32 | 254:1 255:1 (e = 2; ends with a run) | real |
| N1 | `80 30 00 08 08 88` | 45 | 0:1 1:2 2:3 3:3 (e = 0, R = 0) | real |
| N2 | `90 46 08 55 04 87 e1 00` | 64 | as R2 (e = 1, R = 3) | real |
| N3 | `80 2a 00 20 08 09 48 40` | 60 | 7:2 8:2 20:1 (R = 3) | real |
| N4 | `8f`, 32 × `ff`, `f0` | 268 | 0 to 255, all 8 (R not sent) | real |
| N5 | `80 0c 16 c0` | 26 | one symbol, 90 | reading |
| X | `c0 00`; `00 00 00`; `00 a8 00 00`; `00 8a 09 0a`; `00 82 0a 08` | | refused: form; count 0; w = 5; sum; symbol twice | |

Whole arrays with S2's table, short header first (all codes: 65 `0`, 66 `10`, 67 `110`, 68 `111`):

- type 2, D = 24, `ABACADAABBAACDAAABACABAA`: `a0 20 0f 01 12 08 84 a1 c8 90 02 00 a6 11 1e 01 06 e1`
- type 4, D = 49, those 24 letters, the same reversed, `A`: `c0 58 1a 01 12 08 84 a1 c8 90 08 00 00 02 00 a6 11 1e 01 06 e1 02 00 e6 08 a2 03 0c b1`

### 5.4 A group of three streams

A group of n symbols, all read low first [K, G3, T, D]:

| Place | Content |
|---|---|
| bytes 0-1 | a: length of stream A in bytes, little-endian |
| 2 to 2 + a | stream A, forward |
| the rest | shared: C forward from its start, B backward from its end |

Symbols come out in turn: A, B, C, A, B, C, … up to n (F5 cannot tell A from B; D does).
After the last symbol: A used exactly a bytes; B and C together used exactly the shared bytes. Otherwise refuse [K, T, D].

## 6. An LZ half

H is the half's unpacked size. The packed bytes hold, in this order [K, N, T]:

| # | Part | Section |
|---|---|---|
| 1 | 8 raw bytes, only when the position is 0 | 6.1 |
| 2 | the excess header, 1 or 2 bytes, or absent | 6.2 |
| 3 | array: literals | 4 |
| 4 | array: commands, a byte each | 6.6 |
| 5 | array: offset codes; with scaled offsets, one byte before it and maybe an array after it | 6.4 |
| 6 | array: length codes | 6.3 |
| 7 | offset bits: all bytes up to the last part | 6.4 |
| 8 | long lengths: the last E bytes; absent without an excess header | 6.5 |

### 6.1 The first bytes

At position 0 only, the first 8 bytes are copied to the output. They count towards H. A half at position 0 with H
below 8 has no known form: refuse (I).

### 6.2 The excess header

One byte x [K, N]:

| Bits | Meaning | F5 |
|---|---|---|
| 7 | set: the form described here | T; all 21 halves |
| 6 | must be clear | T |
| 5 | a second byte y follows | never set; S, two decoders agree |
| 0-4 | low bits of E | T |

E = `x & 31`, or with bit 5 set, `32 + ((x & 31) | (y << 5))` (`a3 02` is 99). E must not be larger than what is left of the half.

**Without the excess header** [S, D]: bit 7 of this byte is clear. The byte is then not a header but the first byte of the
literals array. Part 8 does not exist, part 7 runs to the end of the half, and it also holds the long lengths (6.5).
K never saw this form in a PS5 package; all the data of 9.2 has it.

### 6.3 Length codes

Each code is a byte v. Its value is v + 3 for v up to 254, and 255 + (the next long length) + 3 for v = 255
[K, T]. Long lengths are taken in the order of the codes.

### 6.4 Offsets

One offset per code c, in order. The low 4 bits of c are `low`, the high 4 are `high`.

```
n        = high + 4                    number of bits to read
distance = ((2^n + bits) * 16) + low - 248
```

The smallest result is 8 [K, T, D].

- Bits come from two readers on part 7, high first: the 1st, 3rd, 5th… offset from the forward one, the 2nd, 4th, 6th…
  from the backward one [K, T, D].
- After the last offset (and, without the excess header, the last long length), both readers together must have used exactly the bytes of part 7
  [K, T, D].
- `high` = 15 has another form, for distances over 8 MiB: n = low + 4, then `((2^n + bits) * 4096) + 8322816` plus 12 more bits [S, D]. A block is
  256 KiB, so `high` of 11 or more is always out of range (smallest distance 524,040): refuse it (I).

**Scaled offsets** [S; D in part, 9.2]. If the first byte where the offset codes array should start has bit 7 set, it is not
an array header but a scale byte: scale = byte − 127, from 1 to 128. After it come the offset codes array, with its usual header, and,
only when the scale is not 1, one more array, the *low parts*: a byte per offset code, the same number of them exactly. Then for each
code c, with `n = c >> 3` and the same two readers in the same turns:

```
base     = ((8 + (c & 7)) * 2^n) + bits - 8        n bits
distance = base * scale + low part                 low part: 0 to 255, or 0 when the scale is 1
```

- S calls n over 26 invalid. In a 256 KiB block n over 15 is always out of range: refuse it (I).
- This form can give distances from 0 to 7. Refuse 0. Distances of 3 to 7 are real in another codec that shares the form (9.2);
  for Kraken no source says, so accept them, and copy byte by byte.
- PPT treats the low part as signed and gives the result the other sign. That cannot give a valid distance: do not follow it.
- Example: scale byte `82` (scale 3), c = `0d`, bit `1`, low part 2: base = 13 × 2 + 1 − 8 = 19, distance 59.

### 6.5 Long lengths

Two readers on part 8, high first: the 1st, 3rd… value from the forward one, the 2nd, 4th… from the backward one
[K, T].

Without the excess header the two readers are those of part 7 [S, D]. Before any offset, the backward one gives the number of
long lengths: z zero bits, a 1, then z bits holding x; the number is 2^z + x − 1. It must equal the count of codes 255.
Then come all the offsets, then the long lengths, whose turns start again at the forward reader.

One value: count the zero bits before the first 1; call it z. The number made of that 1 and the next z + 6
bits, minus 64, is the value [K, T]. With z = 0 this is 7 bits and gives 0 to 63.

- z over 11 is always out of range (the value is at least 262,144 − 64): refuse it at the 12th zero (I).
- After the last value both readers together must have used exactly E bytes [K, T] (without the excess header: 6.4). With no code 255, E is 0 (I).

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
exactly [K, T]. Do not expect 8 of them: all of F5 has 8, but 718 of the 1,682 LZ halves of 9.2 have another number [D].

### 6.7 Literals

Raw: the byte itself. Differences: the byte plus the output byte at `position − (most recent offset)`, modulo 256 [K, N, T].
Byte by byte: a run longer than the offset uses bytes the same run wrote. A half with no commands is legal (I): only literals.

## 7. The end of a half and of a block

All of these hold, or the block is refused [K, T]:

the output is exactly H bytes longer; every literal, offset and length value was used, and none was missing; parts 7 and 8 were used exactly
(6.4, 6.5), and every Huffman group too (5.4); the block's halves give U bytes.

**There is no checksum.** A changed literal byte decodes to a wrong output of the right size [K; seen here: of 400
damaged blocks, 272 were refused and 128 gave wrong or equal bytes of the right size]. Integrity comes from the outer image's
digests (`pkg-image-format.md` section 9, checks 4 and 5): check them before unpacking.

## 8. Bounds for hostile input

Use sizes that cannot wrap (add in 64 bits, or compare with what is left).

| # | Before | Check |
|---|---|---|
| 1 | anything | U is 1 to 262,144; packed size is above 0 and below U (equal is a stored block, larger has no known meaning); the output buffer holds U |
| 2 | splitting | U over 131,072: F is above 0 and below the packed size |
| 3 | 8 raw bytes | 8 bytes in the input; H at least 8 |
| 4 | excess header | 1 byte, and the second when bit 5 is set; E fits in what is left |
| 5 | array header | its 2, 3 or 5 bytes lie before part 8 |
| 6 | array content | its packed size lies before part 8; its unpacked size is within section 4's limit |
| 7 | code lengths | reading stays inside the array's P bytes; counts, unary runs, values, lengths and sum as in 5.2 and 5.3; no value twice |
| 8 | type 4 | 3 bytes for L; L at least 2 and within what is left; 2 bytes left for the second group |
| 9 | group | 2 bytes for a; a within the group |
| 10 | offset | `high` below 11, or n at most 15 when scaled; one code for each command that asks for one |
| 11 | long length | z at most 11; a count of values equal to the count of codes 255 |
| 12 | literal run | within the literals left **and** the half's space left |
| 13 | match | offset at least 1 and at most the position (at least 8 comes by itself unless scaled); length within the half's space left |
| 14 | difference literals | the recent offset is at most the position. It holds by itself after 13, and at the start of the block because of the 8 raw bytes; assert it |
| 15 | length value | one is left when a command asks for it |

Notes:

- A wide copy (8 or 16 bytes at once) must not write past the half, nor read past the literals, and must give the byte-by-byte
  result when the offset is smaller than the copy's width. The smallest offset is 8, or 1 with scaled offsets.
- The work is bounded: each command writes at least 2 bytes, each symbol gives one byte, and no loop runs on a count taken from the
  input that was not checked first. There is no recursion once type 5 is refused.
- Memory: the arrays of a half are at most H + H + H + H/4 bytes, and offsets and lengths held as 32-bit numbers
  at most 4 × H and 4 × H/4 (I, from section 4). R found the same order in another decoder.

## 9. What the data proved

### 9.1 F5

F5 has 11 Kraken blocks, 21 LZ halves. Eight blocks are the same bytes repeated, so **4 different blocks, 7 different halves**.
All 11 give their exact size, and the whole unpacked image is 13,238,272 bytes (`0xCA0000`), as the table says. The 2 MiB from the eight
equal blocks hold `(31 × i) mod 256` at every i; the inner superblock, its inodes and all five folders parse, with places and sizes that match the block table.
The decoder of 9.2 gives the same digests.

**Vectors** (SHA-256):

| Block at | Packed | U | Kinds, F | Packed digest | Unpacked digest |
|---|---|---|---|---|---|
| `0x20323A` | 100 | 262,144 | 7, 4, 71 | `47b3f6cf05deb197…` | `1d5f3d1b4e60e759d96b7c7bc439f2b475fda84391af7c5a0e8a06aa95549f74` |
| `0xC00000` | 493 | 262,144 | 5, 4, 249 | `0a68bfa30bcf9f1c…` | `9078f51f2e388ab801d4cfecf6e2cf04ed7e1ac8f76f493de8176714445d466b` |
| `0xC40000` | 217 | 262,144 | 5, 4, 114 | `2dd284c4547294b4…` | `6f9a1a7b70455e2ec0e055471bf0983fe68d4e2ead46027f9078916318dcc4bc` |
| `0xC80000` | 149 | 131,072 | 5, 0, 149 | `1398cb6b3109c2e1…` | `6d6f9d7a209033766f77ee3be49357f4f391732cabf500a009729f957907cc58` |

Whole unpacked image: `ad1c7795f0d41483c55d7695eb1e6eec17dd27d9fe9af98daa6721e5916af474`.

**Rules changed on purpose,** over the 11 blocks (same bytes / other bytes / refused). Good controls for the implementer's test:

Huffman symbols high first, or taken A, C, B; difference literals, or only the last ones, taken as raw: 3 / 8 / 0 each. First offset from
the backward reader: 8 / 0 / 3. First long length from it: 0 / 2 / 9. Length value + 2 or + 4, or the match's length value before the
literals': 0 / 0 / 11 each. Recent offset not moved to the front: 9 / 2 / 0. Recent offsets kept from half to half: 10 / 1 / 0.
Difference literals with the command's new offset: 3 / 0 / 8. 8 raw bytes at both halves: 1 / 0 / 10.

"Other bytes" with no refusal is why a test compares digests, not only sizes.

### 9.2 Public files made by the format's own compressor

A second throwaway decoder, an encoder of the code-length forms, and, from the final wording of 5.3 alone, a second reader of those forms; all
deleted. "Exact" = every byte equals the original file.

| Data | Licence | LZ halves | Exact |
|---|---|---|---|
| 12 `testdata/*.kraken` of `powzix/ooz` `0503806`: the Silesia corpus (texts, programs, databases, images; originals from its own site) | repository GPL-3.0-or-later; the corpus page states no licence for each file | 1,621 | 1,621: 211,938,580 bytes |
| `tests/image.bin`, `text.bin` of `domdfcoding/kraken-decompressor` `aee7ddc`: a photograph of an old painting, a filler text | repository GPL-3.0 | 61 | 61 |
| `single-symbol-huffman.kraken` of `lvlvllvlvllvlvl/oozextract` `f787688`, 21 bytes, no LZ half; who made it is not known | crate says MIT | 0 | its 100 bytes |

What they exercised:

| Form | Arrays |
|---|---|
| sparse list | 2: one with w = 2 in increasing order, one with one symbol |
| runs | 6,038: e = 0, 1, 2 in 2,674, 3,046, 318; 3,743 start with a run and 2,295 with a gap; 2,868 end with a run and 3,170 with a gap |
| newer form | 145: e = 0, 1, 2 in 84, 38, 23; 74 with a leading gap, 71 without |
| type 4 | 100 |
| halves without the excess header | all 1,682, of which 920 have long lengths |

Controls: A starting at 33 leaves 106 of the 1,621 halves; Q starting at 34 leaves none of the 60 in `image.bin`. Equal lengths by value
changes nothing, as 5.2 expects.

**Scaled offsets and short headers** were not in any Kraken file found. The Leviathan files of the same `testdata` use the same arrays and
offset coding in another command layout. 30 of their halves use only what this file describes, and all 30 came out exact: 24 with scale 1,
1 with scale 128 and low parts up to 127, 5 not scaled; 9 of the 30 have short headers. Their other halves use array types 1, 3 and 5 or literal layouts not described here.

**The encoder:** 4,000 random tables of 2 to 256 symbols, sent in every form that can hold them with e = 0 to 3: 39,482 code-length
streams, all read back the same by both readers, at the same bit. This proves this text consistent, not true.

**No PS5 package** with these forms was found that is public and free to distribute: F5 remains the only one, and it has only the sparse list.

To read those files: an uncompressed size (4 or 8 bytes, little-endian; `KARK` first in the second row), then blocks of up to 256 KiB: `8c 06` or `0c 06`,
3 bytes big-endian (packed size − 1 in the low 18 bits), then each half behind 3 bytes big-endian: bit 23 LZ, bits 19-22 literals (0 differences, 1 raw), low 19
bits packed size. Matches reach back through the whole file.

## 10. What no real data exercises

| Path | Known from |
|---|---|
| Two-byte excess header; a stored array with a 2-byte header; empty arrays | S, K; empty: I |
| Sparse list not in increasing order; w other than 0 and 2 | S |
| e = 3, in both forms; one symbol in the newer form | S |
| Scaled offsets inside a Kraken half: the place of the scale byte and of the low parts; scales other than 1 and 128 | S; Leviathan for the arithmetic |
| A half that is not LZ inside a block with kinds; a block with kinds of both sorts | K, N, S |
| The excess header together with the runs form, the newer form or type 4 | I: the parts are independent. K's packages had both |

## 11. Not known, or refused

| Point | Do the sources answer? | What a decoder does |
|---|---|---|
| Code lengths, all forms (5.3); order of equal lengths (5.2); start of the first group (5.1); half without the excess header, two-byte excess (6.2); short headers (4); scaled offsets (6.4) | yes, except distances under 8 in Kraken | decode |
| Array types 6 and 7 | yes: invalid | refuse as damaged |
| Array types 1, 3 and 5 | S has code for them; not described here | refuse, each with its name (4) |
| Kind bit 1 | no: S ignores it. PPT has an option to restart the second half as if at position 0, but nothing in the block table sets it | ignore it |
| Kinds 0, 2 and 3 (0 is normal for a second half that does not exist) | no: PPT refuses them in one reader and reads them as not LZ in another | refuse (I) |
| Smallest H of a half at position 0 | no | H under 8 refused |

**Implementer's choice** (limits of the programs in S, not of the format): at least 13 packed bytes in an LZ half; at most 512 long lengths in a half (131,072 / 258
gives 508); at most 12 zeros in a long length and 18 in their number; at most 8 nested arrays.

**Read:** K, N, R; S: array headers, code lengths, Huffman groups, the parts of a half, offsets, lengths and commands, and how PPT and
`far-ps5pkg` map the kind bits; for 9.2 also the framing and the Leviathan half in `ooz`; G1 to G4; Giesen's "Reading bits in far too many ways, part 2"
(2018-02-20); Charles Bloom's blog (nothing used); the descriptions of pull requests `aseel-707/AnyPS5` 78 and `theintonerzero/fenji` 262 and a
note of `PSBrew/MkPFS` (nothing used).
**Not opened:** the source of `oozextract` and of the other `ooz` ports.
