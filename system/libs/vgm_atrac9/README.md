# vgmstream's ATRAC9 decoder (vendored)

libSceAjm (`system/libs/ajm.c`) decodes ATRAC9 block configurations 6 and 7 (mono and dual mono
"vibration", ATRAC9 v3.03: the controller's haptics stream) with this decoder; every other
configuration stays on LibAtrac9 (`system/libs/libatrac9/`). See
`research/libSceAjm-spec/behaviour-codecs.md`, "ATRAC9", and `THIRD-PARTY.md`.

- Source: vgmstream, `https://github.com/vgmstream/vgmstream`, commit
  `cd98dc3337de202a7bf641a3e6e718546f1ecb99` (2026-12-08, "Merge pull request #2089"). The
  decoder is vgmstream's own, reversed from Sony's libSceSnds (its header says so,
  `atrac9_dec.c:8-22`).
- Licence: ISC, `COPYING` here (vgmstream's `COPYING`, copied unchanged). The source files carry no
  licence header of their own; `COPYING` covers them.
- Files, from vgmstream's tree:

| Here | vgmstream path | Blob at `cd98dc3` | Changed |
|---|---|---|---|
| `atrac9_dec.c` | `src/coding/libs/atrac9_dec.c` | `a4e22d4` | include line |
| `atrac9_dec.h` | `src/coding/libs/atrac9_dec.h` | `a4dde25` | no |
| `atrac9_internal.c` | `src/coding/libs/atrac9_internal.c` | `c584c4c` | no |
| `atrac9_internal.h` | `src/coding/libs/atrac9_internal.h` | `fd20c8a` | include line |
| `atrac9_internal_data.h` | `src/coding/libs/atrac9_internal_data.h` | `0adb32a` | no |
| `bitstream_msb.h` | `src/util/bitstream_msb.h` | `b279eab` | one loop variable's type |
| `COPYING` | `COPYING` | | no |

## Ariel's changes

Each changed line is marked "Ariel:"; nothing of the decoding is changed.

- The include of `bitstream_msb.h`: vgmstream's `"../../util/bitstream_msb.h"` becomes
  `"bitstream_msb.h"` (this folder), in `atrac9_dec.c` and `atrac9_internal.h`.
- `bitstream_msb.h`, `bm_put`: the loop variable `int i` becomes `uint32_t i` (GCC's
  `-Wsign-compare` under `-Wextra`); the same values for every bit count `bm_put` takes (at most
  32), and the decoder never writes bits.

The files build with Ariel's flags (`-std=gnu11 -Wall -Wextra -Wno-unused-parameter -O2`) without a warning; `system/Makefile` compiles them with
LibAtrac9's sources (`ATRAC9_SRC`) into every program that links `libs/ajm.c`, with hidden
visibility in `ariel-run`.
