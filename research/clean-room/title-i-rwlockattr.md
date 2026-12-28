# Read/write lock attributes: create and destroy (title I)

For an implementer who reads only this file, Ariel's code and the public documents cited. 2026-12-28.
`scePthreadRwlockattrInit` (NID `yOfGg-I1ZII`) and `scePthreadRwlockattrDestroy` (`i2ifZ3fS2fo`), libkernel:
one argument, the address of an 8-byte slot; a 32-bit int result. Settype, Setpshared, the getters and the
POSIX spellings are out of scope and stay named traps.

Sources (ranks: `docs/PS5-ALIGNMENT.md:27-49`). **T** = title I's code, image addresses (rank 2). FreeBSD
release/11.0.0 `lib/libthr/thread/` (rank 3): **F-attr** = `thr_rwlockattr.c`, **F-rw** = `thr_rwlock.c`,
**F-priv** = `thr_private.h`. **P** = POSIX.1-2017, `pthread_rwlockattr_destroy` and `pthread_rwlock_destroy`
(a public standard, unranked). **A** = Ariel's current code, not evidence of the console: `sync.c` =
`system/libs/pthread_sync.c`, lines of the working tree of 2026-12-28 (it had uncommitted edits).

## 1. What the title does (T)

- One call to each, in one function (`0x1b3d090`): Init `0x1b3d0bb`, `scePthreadRwlockInit` `0x1b3d0ce`,
  Destroy `0x1b3d0db`. The lock call receives **the attribute's slot** and a name; nothing sets the attribute
  in between, so it is always a default one. The lock outlives the attribute.
- The slot is on the stack and **not written before Init**: Init must not judge its old value.
- Each result is tested for non-zero only. Non-zero calls a report routine, whose answer decides between a
  software interrupt and going on (after a failed Init too, with the slot as Init left it).
- The only other `scePthreadRwlockInit` call (`0x18a66e1`) passes a null attribute.

## 2. Results, in the order they are decided

Errors are `0x80020000 | errno`, and errno is not set (A, `sync.c:14,68`): EINVAL 22 is `0x80020016`, ENOMEM 12
is `0x8002000C` (`:61,63`). The title confirms only that success is 0.

| Call | Case | Result | Slot after | Source |
|---|---|---|---|---|
| Init | null slot address | EINVAL | none | F-attr:71-72 |
| Init | no memory | ENOMEM | unchanged | F-attr:74-76; P |
| Init | otherwise | 0 | a new non-null handle | F-attr:78-80 |
| Destroy | null slot address | EINVAL | none | F-attr:48-49 |
| Destroy | the slot holds 0 (also: already destroyed) | EINVAL | 0 | F-attr:50-52 |
| Destroy | a live handle | 0 | **0**, Ariel's choice | F-attr:53-54 (result) |
| Destroy | a non-zero value Ariel did not make | EINVAL | unchanged | Ariel's choice |

FreeBSD frees the handle and leaves the old value in the slot (F-attr:53-54): a second Destroy, or one on a value
never initialised, frees a bad pointer. P calls both undefined, lets Destroy leave an invalid value in the slot,
and recommends EINVAL (its rationale). **Ariel's choices** there:
- Zero after Destroy, as mutexattr (`sync.c:159-166`) and condattr (`:784-799`).
- For a foreign value the two differ: mutexattr trusts and frees it (`:161-163`), condattr answers EINVAL
  (`:754-767`, `:786-788`). **Take condattr's.** How live handles are recognised is the implementer's design.

Init over a live handle makes a new object and does not release the old one (F-attr:74-79; undefined in P).

## 3. The attribute in `scePthreadRwlockInit`

- FreeBSD's attribute has one field, process-shared, private by default (F-priv:334-336; F-attr:78). A null
  address, a null handle and a private attribute make the same lock (F-rw:79-84; P agrees for null and default).
- Ariel's function logs the attribute and never reads it (`sync.c:1413-1414`, `:1374-1383`), so it also accepts
  a bad one, unlike cond init (`:836-839`). With the setters trapped every attribute is a default one:
  **do not change it**; a step that adds a setter must. Destroying an attribute never affects its locks (P).

## 4. Internal contract (A)

- Both go in `sync.c` under their sce names, converted by `sce()`, logging with `ARIEL_CALL_HOT`
  (`system/libs/process.h:588`) as `:184-187`. A lock held there sits inside `ariel_defer_begin/end` (`:36-38`).
- `system/libs/nid_table.c`: declarations beside `:139-142`, two `libkernel` rows beside `:803-811`.
  `system/libs/nid_names.tsv:141-142` already has both names.

## 5. Tests to require: a part `rw-attr` of `system/test_sync.c`, in the full run and alone (`:428`, `:629-634`)

1. Init on a slot of non-zero junk: 0, and a new non-null handle.
2. The title's sequence (section 1), then write lock, unlock and destroy of that lock: all 0.
3. After Destroy the slot is 0; Destroy again `0x80020016`; Init on that slot works.
4. Null slot address in both, and Destroy on a slot of 0: `0x80020016`.
5. Destroy on a foreign number (as `:736`): `0x80020016`, slot unchanged.
6. With two live attributes, destroying one leaves the other valid. (ENOMEM is not tested.)

Mutants that must fail there: **RW_MUTATION 5**, Destroy leaves the old value in the slot (test 3); **6**, Destroy
answers 0 for a foreign value without freeing it (test 5). Wired as 1-4 in `system/Makefile`: build loop
(`:111-118`), a run that demands a non-zero exit and a matching `[bad]` line (`:1180-1191`), clean list (`:2470`);
and `.gitignore:195-198`.

## 6. Unknown

The console's slot after Destroy and its answer to a destroyed or foreign handle; whether Sony's attribute has
more than FreeBSD's field (the name Settype suggests a type); whether its lock init refuses a bad attribute.
