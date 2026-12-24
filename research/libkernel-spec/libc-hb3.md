# Lot hb3: the math rows shared by Hb and Hc (2026-11-19)

Eighteen libSceLibcInternal functions that both homebrew apps Hb and Hc import (the coverage
table `private/games/homebrew/cov2.tsv`, titles "GD,DK"), none reached on the board yet: `acos`,
`asin`, `asinh`, `atan`, `atan2`, `cbrt`, `fmod`, `hypot`, `llroundf`, `modf`, `modff`, `scalbn`,
`scalbnf`, `sinh`, `sqrt`, `sqrtf`, `tan`, `tanf`. Each NID is the hash of its name
(`tools/ps5scan/ps5scan.py`), checked against the coverage table and by `system/check_nids.py`.

## The model: lot libc 1's, approved

`sdk/PROPOSAL-libc-internal.md` (approved A, 2026-11-09) binds a stub `libc.prx`'s math
functions to the host's libm, and `research/libkernel-spec/libc1.md` records the consequence:
FreeBSD's msun does not set errno (`math_errhandling` = `MATH_ERREXCEPT`), glibc's does but in the
host's errno, not the title's, so the title's errno is left alone as on FreeBSD; the last bits of a
result may differ from the console's (`docs/PS5-ALIGNMENT.md`, the stub libc.prx row). Lot hb3 is
the same model with eighteen more rows, no new decision.

## What the console's library is, as far as the sources show

AnyPS5 5e58891 `core/libs/prx/libc/src/Math.cpp` (level 3) writes these functions itself, not by
the host's libm: `sinh` says "Adapted from FreeBSD release/11.4.0 lib/msun/src/e_sinh.c"
(:2888-2890), `acos`, `tan`, `hypot` follow msun's structure (`Math.cpp:1276, 2859, 669`). On top
of msun it adds two things msun does not do:

- `tan` of an infinity sets errno EDOM (`Math.cpp:2867-2869`);
- `acos` outside [-1, 1] calls `_Feraise(0x01)` (`Math.cpp:1287`), a Dinkumware library name.

So the console's math library reads as msun with Sony's (or Dinkumware's) changes; which, and
where else errno is set, is not known. Ariel follows the approved model: the title's errno is not
set by any math row, so `tan(inf)` leaves it alone where AnyPS5 sets EDOM. Recorded, not judged:
a title that reads errno after a math call, and the last-bit results.

## Tests

The rows are direct bindings to the host's functions, as lot 1's; `make -C system check` runs
`system/check_nids.py` (every NID the hash of its name, the function the name; its control: a
wrong name is seen). No behaviour of Ariel's own to test.
