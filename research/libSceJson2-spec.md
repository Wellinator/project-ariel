# libSceJson2 specification (Part III step 5, 2026-11-07)

Scope: the libSceJson2 functions title A's modules reach, as Ariel supplies them
(`system/libs/json2.c`). libSceJson2 is a C++ API (`sce::Json`): the title holds its objects in its
own memory (on the stack, in its heap), so every size and offset the title can see has to match
the console. Title A's modules import 54 distinct functions: its `PSN.prx` plug-in 27, the
system's `libSceNpCppWebApi.prx` (in A's `sce_module`) 37, among them `Parser::parse`,
`Value::serialize` and `Array`. Ariel supplies PSN.prx's 27; the WebApi module is not called yet.
The names come from hashing AnyPS5's identifiers (`tools/ps5scan` `nid()`), now in
`system/libs/nid_names.tsv`.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceJson2/include/Api.hpp`, `Export.cpp`, its note
`docs/dev/debt/libSceJson2.md`; layouts read from the firmware module, a few behaviours measured
on a retail PS5 on 13.60). Kyty `4733b7e` has no libSceJson2. Nothing here was measured on a PS5 by
this project. Title A's own code (PSN.prx, below) confirms the sizes it relies on.

## What the title sees

| Object | Size | Layout | Source |
|---|---|---|---|
| `Value` | 32 | parent +0, auxiliary +8, payload +16 (8 bytes: bool, int64, uint64, double or a pointer to a String / Array / Object handle), reserved +24, type +28 | Api.hpp; Export.cpp:70-73 |
| `String`, `Array`, `Object` | 8 | one pointer to library storage | Export.cpp:73 |
| `Object::iterator`, `Array::iterator` | 8 | one pointer | Export.cpp:74 |
| `Pair` (what `Object::iterator::operator*` returns) | 48 | key (String) +0, reserved +8, value +0x10 | Api.hpp; Export.cpp:75 |
| `Initializer` | 1 used | byte 0 is 1 while this Initializer owns the initialisation | Export.cpp:2565, :1577 |
| `InitParameter2` | 0x28 | allocator +0, user data +8, file buffer size +0x10, special-float format +0x18 (default 2), reserved | Export.cpp:3207-3212 |
| `MemAllocator` | 8 | a C++ class the title derives from: vtable slots 0-1 destructors, 2 `allocate(this, size, user)`, 3 `free(this, memory, user)`, 4 `notifyError(this, error, size, user)` | Export.cpp:214-240, :2554-2558 |
| `String`'s storage (`Text`) | 24 | characters, length (u32), capacity (u32), reserved | Api.hpp; Export.cpp:42 |

Value types (Api.hpp): 0 null, 1 boolean, 2 integer, 3 unsigned integer, 4 real, 5 string,
6 array, 7 object. Error codes (Export.cpp:33-38): `0x80848101` parse, `0x80848102` out of memory,
`0x80848110` not initialised, `0x80848111` already initialised, `0x80848114` special float,
`0x80848120` invalid argument.

**Title A's PSN.prx**, read at `+0x2ee20..0x2ee99` and `+0x2ecb0..0x2edda`: it allocates a 0x30-byte
state, constructs an Initializer at +0x20 (8 bytes up to the next member) and a MemAllocator at
+0x28, then stores its own vtable over it (`+0x2ee78`); it builds an InitParameter2 on its stack
(0x28 bytes, the next local starts there), sets the allocator and a file buffer of 0x200, and calls
`initialize` only after creating its network pool and initialising SSL and HTTP. A MemAllocator
of 8 bytes and an Initializer of at most 8 bytes agree with AnyPS5.

## Memory

All of the library's memory comes from the title's MemAllocator, as on the console:
`initialize` takes the 24-byte allocation context (allocator, user data, file buffer size) from
it first (Export.cpp:1552-1561), and every String text, handle and object entry after that. A
failed allocation after initialisation calls the allocator's `notifyError(0x80848102, size)`
(Export.cpp:221-227); `initialize`'s own failure answers `0x80848102` without a notification.

## Functions

- **Initializer** `C1`: byte 0 = 0. `initialize(const InitParameter2 *)`: `0x80848111` when the
  library is initialised or this Initializer's byte is set; `0x80848120` for a null parameter, a
  null allocator or a special-float format above 2; else the context is allocated and the byte
  becomes 1. `D1` terminates: frees the context and clears the byte when this Initializer owns
  the initialisation (AnyPS5's `terminate` answers `0x80848110` otherwise, which a destructor drops).
- **InitParameter2** `C1` zeros the 0x28 bytes and sets the format to 2; `setAllocator(allocator,
  user)` and `setFileBufferSize(size)` store their fields.
- **MemAllocator** `C2` points the object at an abstract vtable (its slots stop the run, as a
  pure virtual call); `D2` does nothing.
- **String** `C1(const char *)` (null = empty), `C1(const String &)`, `D1`, `c_str()`. An empty text
  shares one static `""` and allocates only the 24-byte Text (Export.cpp:451-458).
- **Value** `C1(const String &)` (a string value; a String without storage leaves it null,
  Export.cpp:2961), `D1`, `operator=(const Value &)` (a deep copy; the parent stays),
  `getString()` (another type answers the shared empty string, no allocation: Export.cpp:3070 with
  no global handler installed, and PSN.prx imports none of the handler setters; with a
  handler set on the root: "Title F's rows", below).
- **Object** `C1()`, `C1(const Object &)` (deep), `D1`, `operator[](const String &)` (finds the key
  or inserts it with a null value whose parent is the owning Value; no storage or a key without
  storage answers the shared null value: Export.cpp:1997-2015), `size()`, `begin()`, `end()`.
  Keys are ordered by `strcmp`, the console's tree order (Export.cpp:824-835). `begin` / `end`
  return the iterator through a hidden result pointer, the Itanium C++ ABI for a class with a
  destructor.
- **Object::iterator** `D1`, `operator++`, `operator*` (the Pair), `operator!=`.

## Deviations (also in `docs/PS5-ALIGNMENT.md`)

- Inside its opaque storage Ariel keeps its own layout: an object is a sorted list, where the
  console keeps a red-black tree (ObjectLink of 104 bytes, Export.cpp:722-733); an iterator holds
  the entry itself, where the console allocates an 8-byte state for each. The title sees the same
  sizes, Pair layout and order; it sees fewer, smaller allocations from its allocator.
- The shared null values (empty String, null Value) are static in Ariel; the console allocates
  them, and a fallback Value and two kernel mutexes, from the title's allocator at `initialize`
  (Export.cpp:1565-1574).
- An array is a list in Ariel's own storage too (lot 7, below); `Array::back` on an empty array
  stops the run, where the console's answer is not a Value (AnyPS5 returns the address 16).

## Test (`system/test_json2.c`, 48 checks, in `make -C system check`)

A MemAllocator laid out as a C++ compiler would (vtable first, slots 2/3/4), recording every live
block and filling new blocks with `0xcd`. Checked: InitParameter2's fields and size (byte 0x28
untouched), the vtable store, `initialize`'s answers (null, format 3, allocator out of memory,
twice, from a second Initializer), the one block it takes and the user data it passes; Strings
and their copies; a string Value (type at +28); an Object filled out of order walks in `strcmp`
order with the values read at Pair+0x10, a repeated key is one entry, a copy survives its
original; `getString` on null allocates nothing; self-assignment; every block freed, no foreign
or double free; terminate from a non-owner keeps the library; terminate and initialise again.
Controls: a String left undestroyed must show up as live blocks; the walk must differ from the
insertion order.

## On the board

- `20261107-202913-system` (`run-a`): PSN.prx constructs its Initializer, MemAllocator and
  InitParameter2, then stops at libSceNet `sceNetPoolCreate` from `PSN.prx+0x2ed01`, before
  `initialize`.
- `20261107-203606-system` (`run-a`): after the network initialisers, the title's
  `libSceNpCppWebApi.prx` calls `setAllocator`, `setFileBufferSize(0x200)` and `initialize`, which
  takes its context from the title's allocator and returns; the title goes on to libSceNpGameIntent.
  The String / Value / Object calls are so far only tested off the board.

## Lot 7: the rest of titles A and C (implemented 2026-11-10, `json2.c`, test `test_json2` 103)

Titles A and C carry Sony's `libSceNpCppWebApi.prx` in their `sce_module`, which imports 27 more;
title C's eboot adds `Initializer::terminate` and shares `Parser::parse`, `Value::serialize`,
`Value()`, `String()` and `operator[](const char *)`. The signatures follow the mangled names (the
Itanium ABI: `this` first, `bool` / `long` / `size_t` / `double` as written). Sources as above
(AnyPS5 `Export.cpp`, read for behaviour; no code taken).
- **Array**: an 8-byte handle to Ariel's list (ordered; the console keeps a list, `ArrayLink`).
  `push_back(const Value &)` appends a deep copy whose parent is the Value holding the array
  (no storage stops the run); `size()`; `back()` (no storage: the shared null value; empty: stop).
- **Value** `C1()`, `C1(bool)`, `C1(long)`, `C1(double)`, `C1(const char *)` (null = ""),
  `C1(const Object &)` (a deep copy; an Object without storage leaves null). `set(ValueType)`:
  the same type changes nothing; another empties the value into that type (`Export.cpp:1402-1420`);
  a type above 7 stops the run. `getType`. `getBoolean`, `getInteger` (an unsigned integer gives
  the same 64 bits, `:3045-3049`), `getReal`, `getArray`, `getObject` answer a pointer into the
  value, or to a shared default (false, 0, 0.0, an empty array or object) for another type, with
  no handler installed. `operator[](const char *) const` (a missing key or another type: the shared
  null value) and `operator[](size_t) const` (an array's element, an object's member in key order,
  else null; `:3084-3097`). `referArray` / `referObject` turn a null value into an empty one; on
  another type AnyPS5 throws and Ariel stops the run.
- **Object** `clear()` (the storage stays) and `operator=(const Object &)` (deep; built before
  the old entries go). **String** `C1()`, `operator=` (nothing when both share a Text or the
  source has none, `:2681-2684`), `length()`. **Initializer** `terminate()`: `0x80848110` unless
  initialised and owned by this Initializer; the destructor calls it and drops the answer.
- **Real numbers**: `InitParameter2`'s special-float format decides a non-finite real
  (`:1743-1783`): 0 the string `"nan"` / `"inf"` / `"-inf"`, 1 null, 2 (default) the real kept and
  serialised as the bare lowercase token. Finite reals serialise as `%.17g` (AnyPS5 uses
  `to_chars` general with 17 digits, the same text; its note: wider equivalence unverified).
- **Value::serialize(String &)** appends to the String (`0x80848110` when not initialised): null,
  true / false, signed and unsigned in decimal, strings quoted with the quote, backslash, slash
  and the five control characters b f n r t escaped by name, other bytes below 0x20 and 0x7f as
  a `u00XX` escape (the serialiser's own table, `:2203-2222`), a string by its stored length and a
  key by its C string, arrays and objects with no spaces, members in key order.
- **Parser::parse(Value &, const char *, size_t)**: `0x80848101` for a size of 0 or text that is
  not JSON, `0x80848102` when the title's allocator fails; a null text with a size stops the run
  (AnyPS5 throws). Only the first value is read; what follows is not looked at. Whitespace is
  space, tab, LF, CR; depth 512 (a 513th level is refused). The destination is mutated: a parse
  into an existing object or array adds to it, a string is appended to, a repeated key reuses its
  entry, a failed parse keeps what it admitted (AnyPS5's debt note, from the module's code).
  Strings: RFC 8259 escapes, a surrogate pair as one code point in UTF-8, a lone surrogate refused,
  U+0000 dropped, a raw byte below 0x20 refused. A number with no fraction or exponent is an
  integer when it starts with `-`, an unsigned integer otherwise, a real when it overflows 64 bits;
  reals use the module's conversion as AnyPS5 reads it (from the code at `0x7750`): integer digits
  by multiply-add, each fraction digit divided by a growing power of ten, the exponent by repeated
  scaling. It is not correctly rounded, on purpose: `0.102` gives `0.10200000000000001`, and a
  19-digit integer that overflows rounds at each step.
- Deviations: the parser measures a string before it takes its memory, so a failed string leaves
  the value as it was, where the console keeps the decoded prefix; number tokens take no memory
  from the title's allocator (the console's do). Both only change what a title sees after a
  failure or in its allocator's call count.
- Test (`test_json2`, 103): one document with every type parsed, read through the getters and
  lookups (parents, `INT64_MIN`, `2^64-1`, the overflow to a real, U+0000) and serialised to the
  exact text; a second parse into the same object; ten malformed texts, size 0, depth 513 refused
  and 512 taken; building with every constructor, `push_back`, `set`, `refer*`, Object copy and
  clear, String copy onto itself; serialize appends; every block back to the allocator, no foreign
  or double free; terminate from a non-owner. Controls: the correctly rounded `0.102` is seen as
  different; the two earlier ones. Not run on the board yet.

## Title F's rows (2026-12-02, `json2.c`, test `test_json2` 177)

Title F's eboot imports 23 more (`private/coverage/unbound-titleF-named.tsv`). Source: **AnyPS5
`1891347`** (the newest copy, the head on 2026-12-01), `core/libs/prx/libSceJson2/Export.cpp`,
`include/Api.hpp` and `docs/dev/debt/libSceJson2.md`, read for behaviour (level 3; no code or table
taken). Line numbers in this section are that copy's. The NIDs were checked by hashing the names.

**Two models by SDK.** The module reads the executable's compiled SDK version
(`PT_SCE_PROCPARAM` +0x10, what `sceKernelGetCompiledSdkVersion` answers; the debt note, line 3) and
keeps per-Value handlers in an auxiliary record from 6.00 on, or in 5.508.7..5.50.ffff
(`Export.cpp:396-411`); below, a global map and 24-byte records (`:906-1028`, `:1805-1818`) that
AnyPS5 itself leaves partly unimplemented. Title F carries 0x09590001 at +0x10 (0x05000033 at +0x14,
the PS5 SDK), so the first model. Ariel implements only it: below it, the four setters stop the run,
naming the version.

**Handlers are per root Value, not global.** A setter works on a Value with no parent (else
`0x80848104`, `:1806`, `:3855`), after `initialize` (else `0x80848110`, `:1812`, `:3859`). The first
one allocates, from the title's allocator, the 72-byte auxiliary at Value+8: null access callback +0
and its context +8, a fallback null Value +16 (32 bytes, allocated next, parent the root), records of
the type mismatch +24, special-float +32 and element access failure +40 handlers, 24 reserved bytes
zero (`:82-96`, `:1218-1232`); each handler's 16-byte record {callback, context} is allocated once
and rewritten after (`:1819-1828`). A failed fallback keeps the auxiliary and answers `0x80848102`.
The null access callback lives in the auxiliary itself (`:3853-3867`). A null callback is stored and
never called. Every operation reads the handlers of the root of the value it works on (`:1124-1158`);
the global handlers of `Initializer`'s setters (`:1831-1843`) take part too, but no title imports
those setters, so in Ariel they are never set. `~Value` frees the three records, the fallback and the
auxiliary in that order (`:1187-1216`); `operator=` keeps the destination's handlers; copies carry
none. `setSpecialFloatHandler` answers `0x80848113` when the special-float format is off (`:1813`),
which never happens after `InitParameter2`'s `initialize` (`:1627`, Ariel's only path).

**Who calls them.** A handler call holds one lock and a flag: a call made inside a handler calls no
handler and answers as if none were set (`CallbackScope`, `:203-210`).
- The typed getters (`getBoolean`, `getInteger`, `getUInteger`, `getReal`, `getString`, `getArray`,
  `getObject`; `Typed`, `:1695-1742`, `:3605-3631`): a value of the asked type (an integer and an
  unsigned integer count as one) is read as it is. Otherwise, while initialised: a null value goes to
  the null access callback `(type, parent, context)`, else the type mismatch handler `(type, value,
  parent, context)`; the Value they return is read the same way (a wrong type gives the default).
  No handler: the shared default of the type, as before.
- `operator bool` (`:3884-3905`): a non-boolean asks the type mismatch handler `(1, value, parent,
  context)` first, read as a boolean; else null false, numbers not zero (a NaN is true), a string not
  empty, arrays and objects true; another type stops the run (AnyPS5 throws).
- Failed lookups (`MissingElement`, `:1744-1761`): `operator[](const char *)` and `getValue(const
  String &)` (`LookupKey`, `:1763-1802`, `:3639-3645`, `:3667`): a key missing from an object
  `0x80848115`, a key in another type `0x80848117`; `operator[](size_t)` and `getValue(size_t)`
  (`:3646-3659`, `:3666`): an index past the end `0x80848116`, an index into another type
  `0x80848118`. While initialised the element access failure handler gets `(error, key String or
  NULL, address of the index or NULL, parent, value, context)`, except for the root's fallback and
  the shared null; the answer is the root's fallback when the root has an auxiliary, else the shared
  null. A key String with no storage answers the module's null value without a handler. Before
  `initialize`, a failed key lookup on a value with no auxiliary answers no Value (NULL); an index
  lookup still answers the shared null.
- Special floats: a non-finite real assigned while initialised (a constructor, `Parser::parse`) goes
  to the special-float handler with function type 1 and no error flag (`AssignReal`, `:1860-1882`);
  `serialize` gives it a non-finite real with function type 0 and an error flag: set, the call fails
  with `0x80848114` (`:2327-2335`; what was appended stays). The handler builds a Value through the
  hidden result pointer (`Api.hpp:79`); the module copies it, destroys the handler's, and uses the
  copy (`RecoverSpecial`, `:1438-1448`). With no handler, the format rules of lot 7 stand.

**The other rows.** `InitParameter2::setSpecialFloatFormatType` stores the value at +0x18 as given
(`:3823-3827`; `initialize` refuses above 2). `Array()` / `~Array()` (`:2997-3001`, `:3015-3019`).
`Value(ValueType)` (`:3661-3665`; a type above 7 stops, as `set`), `Value(unsigned long)`
(`:3433-3438`), `Value(const Array &)` (a deep copy; no storage leaves null, `:3467-3476`).
`set(bool)`, `set(long)`, `set(unsigned long)` (`:3531-3545`). `set(const String &)`, `set(const
Array &)`, `set(const Object &)` (`:3562-3595`, `AssignPayload` `:1372-1422`): a source without
storage changes nothing; a value of the same type keeps its handle and takes a copy of the text or
entries; a value of another type that holds the source in its tree is assigned through a temporary.
`count()` (`:3632-3637`). `referValue(size_t)`: the element or member, or NULL, no handler
(`:3668-3680`). `String::operator==(const char *)`: false for NULL, else a byte compare to the first
NUL (`:2935`, `:2004-2010`).

**Deviations** (also in `docs/PS5-ALIGNMENT.md`): the parser makes no auxiliary on the root it
parses into, where the module does (`PrepareValueAdmission`, `:2284-2291`, `:2621-2690`: a failed
lookup on a parsed root then answers that root's fallback even without handlers); Ariel makes it at
the first setter. A copied non-finite real (`operator=`, `push_back`, collection copies) does not
reach the special-float handler (the module's copies go through `AssignReal`, `:1395`).
`operator[](const char *)` builds its key String on the stack, the module in the title's allocator.

**Test** (`test_json2`, 103 before, 177 now): every row with exact answers, the auxiliary's bytes
and block count, each handler's arguments, the reentry rule, all four element errors, the fallback,
both special-float function types and `0x80848114`, the null callback, `0x80848104` / `0x80848110`,
the lookups after terminate, and every block back. New controls: the handler's (value, parent) order
swapped, and the shared null where the fallback is due, must both be seen as different. Four mutants
of `json2.c` built by hand (arguments swapped, no fallback, the error flag ignored, a record not
freed) each failed the test (3, 5, 1 and 5 checks). Not run on the board.

## Title I's rows (2026-12-24, 2026-12-26)

`set(double)`, `initialize(const InitParameter *)`, the global null-access callback, `Value(const Value &)`,
`referValue(const String &)`, `toString` (a string Value only; every other type is a named stop) and the six functions of
`Array::iterator`: [`clean-room/json2-title-i.md`](clean-room/json2-title-i.md), test `test_json2_title_i`.
