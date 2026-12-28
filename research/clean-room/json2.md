# libSceJson2 (`sce::Json`): the behaviour a title sees (clean-room specification)

Title I's rows (2026-12-24) are in [`json2-title-i.md`](json2-title-i.md).

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of `system/libs/json2.c`, **the whole file**. The read-only audit of 2026-12-08 rates its handler,
lookup, assignment, parser and decimal-conversion functions H / M-H (close paraphrase of a
GPL-2.0-only emulator) and sampled the rest; the spec writer compared the unsampled parts on
2026-12-21: the string functions follow the emulator's order of steps (M), the initialisation and
`InitParameter2` rows its check expressions (M), only the object and array storage is Ariel's own
design (L). Most of the file is derived, so all of it goes. This file is the implementer's whole
input: facts with source and rank, never how another implementation is built.

## 0. Rules for the implementer

- Read: this file; `research/clean-room/README.md`; `system/libs/process.h` (`g_ariel.procparam`,
  `ARIEL_CALL`, `ARIEL_CALL_HOT`, `ariel_stop`); `system/test_json2.c`, `system/Makefile`,
  `system/libs/nid_table.c`; RFC 8259 (JSON); the Itanium C++ ABI (public: mangling, `this` first,
  class return through a hidden pointer, `bool` in one byte); ISO C `printf` `%g`.
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0); the removed code in any
  form (`git log -p`, `git show`, `git blame`, `git diff` or an old checkout of `json2.c`);
  `private/license-audit-20261208/`; `research/libSceJson2-spec.md` (it names the emulator's
  internal functions and line numbers step by step).
- Run the cut with `bash research/clean-room/cuts/json2.sh` from the repository root **without
  opening the script**. It empties `json2.c` and prints a line count; it refuses (exit 1) if the
  file changed since this spec. Then write the file from scratch, keeping the name and the SPDX
  line `// SPDX-License-Identifier: MIT`.
- Ranks (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"): 2 Sony's code in the author's dump
  (title A's `PSN.prx`, title F's `eboot.bin`, read statically); 4 firmware disassembly as an
  emulator's note reports it (AnyPS5's `docs/dev/debt/libSceJson2.md`, which cites addresses in
  the firmware's `libSceJson2.sprx` it inspected, and "reference-backed" cases it ran against that
  module); 6 one emulator alone (AnyPS5's code; no other emulator has libSceJson2). Nothing was
  measured on a PS5 by the project, nor on the board.

## 1. The cut

The whole file (`cuts/json2.sh`, tried on a copy 2026-12-21: exit 0, 2167 lines, file empty):
every function of section 4 is rewritten, plus whatever the new design needs.

## 2. Common facts

- **ABI.** C++ methods of `sce::Json` classes, exported under their Itanium mangled names (section
  4). `this` is the first argument. A method returning a class with a non-trivial destructor
  (`Object::iterator`, `Value` from a special-float handler) returns it through a hidden pointer
  passed first, before `this`, and returns that pointer. `bool` results and arguments are one byte.
  References are pointers. `size_t`, `long`, `unsigned long` are 64 bits; `ValueType` and the other
  enums are 32-bit `int`.
- **Value types** (`ValueType`, AnyPS5, rank 6; the order matches the typed getters' names): 0 null,
  1 boolean, 2 integer (signed 64), 3 unsigned integer, 4 real (double), 5 string, 6 array,
  7 object.
- **Error codes** (AnyPS5, rank 6 for the values; rank 4 where the note cites the firmware for the
  rule using them): `0x80848101` parse error; `0x80848102` out of memory; `0x80848104` a handler
  set on a Value that has a parent (rank 4, setters at `0x39c0`, `0x3b00`, `0x3e90`, `0x3fa0`);
  `0x80848110` not initialised; `0x80848111` already initialised; `0x80848114` special float in
  serialisation; `0x80848115` key missing from an object, `0x80848116` index past an array's or
  object's end, `0x80848117` key looked up in a non-object, `0x80848118` index into a
  non-collection (rank 4, `0x2c70`, `0x4e80`, `0x5070`); `0x80848120` invalid argument.

### 2.1 What the title holds (sizes and offsets it can see)

| Object | Size | Layout | Source |
|---|---|---|---|
| `Value` | 32 | parent `Value *` +0, auxiliary pointer +8 (section 5), payload +16 (8 bytes: the boolean in its first byte, the int64, the uint64, the double, or a pointer to an 8-byte String / Array / Object handle), 4 reserved bytes +24, type `int32` +28 | rank 4 (the note presents this layout as one found by inspection) |
| `String`, `Array`, `Object` | 8 | one pointer to library storage; null = "no storage" | rank 4 |
| `Object::iterator` | 8 | one pointer | rank 4 |
| `Pair` (what `Object::iterator::operator*` returns) | 48 | key `String` +0, 8 reserved bytes +8, value `Value` +0x10 | rank 4 (the firmware's tree node holds the pair at +48 of 104 bytes) |
| `Initializer` | 1 used | byte 0 is 1 while this Initializer owns the initialisation | rank 4 (initializer at `0x920`); title A's `PSN.prx` gives it 8 bytes (rank 2) |
| `InitParameter2` | 0x28 | allocator +0, user data +8, file buffer size (u64) +0x10, special-float format (`int32`) +0x18, reserved to 0x28 | AnyPS5 rank 6; `PSN.prx` builds it in 0x28 bytes of stack (rank 2) |
| `MemAllocator` | 8 | a C++ class the title derives from: its vtable pointer | `PSN.prx` stores its own vtable over it (`+0x2ee78`, rank 2) |

The title's allocator (a `MemAllocator` subclass) is called through its vtable: slot 2
`void *allocate(this, size_t size, void *user)`, slot 3 `void free(this, void *memory, void *user)`,
slot 4 `void notifyError(this, int error, size_t size, void *user)` (slots 0-1 the destructors)
(AnyPS5 rank 6; title A's allocator fills these slots, rank 2). `user` is the user data given to
`setAllocator`.

### 2.2 Memory

- After `initialize`, **all** of the library's memory comes from the title's allocator (rank 4):
  the handles, a String's header and its text, the entries of arrays and objects, and what an
  iterator holds. Never `malloc`. Each String / Array / Object handle a Value
  owns is its own 8-byte allocation (rank 4).
- A failed allocation after `initialize` calls `notifyError(0x80848102, the size asked)` once, and
  the operation answers or behaves as out of memory (AnyPS5, rank 6). `initialize`'s own failed
  allocation answers `0x80848102` without a notification.
- While not initialised (before `initialize`, after `terminate`) the allocator is never called: an
  allocation fails silently and a release does nothing (Ariel's choice; the console's answer there
  is undefined, AnyPS5's note: its probes faulted).
- **Stable addresses.** A member's `Pair` / `Value` and an array element's `Value` stay at the same
  address until that entry is removed or its collection is cleared, assigned or destroyed;
  inserting or appending other entries moves nothing, and an iterator stays valid across such
  insertions (the firmware keeps one allocated node per entry, rank 4; titles keep the
  `Value &` that `operator[]` returns). How Ariel stores entries is otherwise **implementer's
  choice** (sizes of its nodes, list or tree): the title sees only the handle sizes, the Pair
  layout, the order, and the sizes and counts of allocator calls (section 9 D2).

### 2.3 Parents and roots

- Each Value inside a collection has as `parent` the Value whose payload is that collection; a
  collection not held by a Value (an `Object` or `Array` the title constructed itself) gives its
  members a null parent. Copying a collection into a Value (constructors, `operator=`, `set`,
  `push_back`, parse) sets the copied children's parents to the receiving Value; nested levels keep
  their own holders (AnyPS5 rank 6; note "parent links" in reference-backed parse cases, rank 4).
- The **root** of a Value: follow `parent` until a Value with none. The handlers of section 5 are
  those of the root of the Value an operation works on (rank 4).

### 2.4 Shared defaults

What a getter answers for another type with no handler, and what a failed lookup answers with no
fallback, are library-owned values: false, 0 (signed), 0 (unsigned), 0.0, an empty String, an empty
Array, an empty Object, a null Value. The console allocates the String / Array / Object defaults,
a module fallback null Value and two mutexes from the title's allocator at `initialize` (rank 4,
"module defaults are allocated during initialization"); Ariel keeps them static (a known deviation,
`docs/PS5-ALIGNMENT.md`; section 9 D2). The title must never be able to free them.

### 2.5 The compiled-SDK model

The module keeps per-Value handlers in a 72-byte auxiliary record (section 5) for an executable
whose compiled SDK version (`PT_SCE_PROCPARAM` +0x10, what `sceKernelGetCompiledSdkVersion`
answers; Ariel: `g_ariel.procparam`) is 6.00 or later; below, a different model (24-byte records
and a global map) (rank 4: the 24-byte allocation is in the module's code at `0x3280`).
Title F carries 0x09590001 (rank 2). Ariel implements only the first model: the four handler
setters stop the run (`ariel_stop`, naming the setter and the version) when the version is below
it or there is no procparam. Boundary: section 9 D1.

## 3. Initialisation state

Library-wide: initialised or not; the allocator, its user data, the file buffer size; the
special-float format (2 when not initialised). Calls may come from several threads: that state is
read and changed under a lock (AnyPS5 locks every entry, rank 6; how: **implementer's choice**).

## 4. The methods (library libSceJson2; NIDs as in `nid_table.c`)

### 4.1 Initializer, InitParameter2, MemAllocator

- `Initializer::Initializer()` `_ZN3sce4Json11InitializerC1Ev` (`cK6bYHf-Q5E`): byte 0 = 0.
- `int Initializer::initialize(const InitParameter2 *p)`
  `_ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E` (`IXW-z8pggfg`). The first failing
  rule answers (rank 4, read in the module at `0x920` and `0x12b0`-`0x13f7`): the library already
  initialised, or this Initializer's byte set, `0x80848111`; `p` null, its allocator null, or its
  format (read as unsigned 32-bit) above 2, `0x80848120`; the 24-byte context allocation
  (`allocate(24, user)`, the first call to the title's allocator) failing, `0x80848102`. Success:
  the state of section 3 recorded (the format from +0x18), byte 0 = 1, answers 0. A failure may
  print one line (wording **implementer's choice**). Title A's `libSceNpCppWebApi.prx` calls it
  after `setAllocator` and `setFileBufferSize(0x200)` (board run `20261107-203606-system`).
- `int Initializer::terminate()` `_ZN3sce4Json11Initializer9terminateEv` (`PR5k1penBLM`):
  `0x80848110` unless initialised and this Initializer's byte is set (a second Initializer cannot
  end the first one's initialisation); else the context goes back through `free`, the state
  returns to "not initialised" (format 2), byte 0 = 0, answers 0 (AnyPS5 rank 6; the owner rule
  rank 4). Initialising again afterwards works.
- `Initializer::~Initializer()` `_ZN3sce4Json11InitializerD1Ev` (`RujUxbr3haM`): `terminate()`, its
  answer dropped.
- `InitParameter2::InitParameter2()` `_ZN3sce4Json14InitParameter2C1Ev` (`WSOuge5IsCg`): the 0x28
  bytes zero, then the format 2. Writes nothing past 0x28.
- `void setAllocator(MemAllocator *, void *user)` `_ZN3sce4Json14InitParameter212setAllocatorEPNS0_12MemAllocatorEPv`
  (`I2QC8PYhJWY`): +0 and +8. `void setFileBufferSize(size_t)`
  `_ZN3sce4Json14InitParameter217setFileBufferSizeEm` (`Eu95jmqn5Rw`): +0x10.
  `void setSpecialFloatFormatType(int)`
  `_ZN3sce4Json14InitParameter225setSpecialFloatFormatTypeENS0_22SpecialFloatFormatTypeE`
  (`WVZBP4IyM+E`): +0x18 as given, no check (`initialize` refuses above 2).
- `MemAllocator::MemAllocator()` `_ZN3sce4Json12MemAllocatorC2Ev` (`-hJRce8wn1U`): stores a vtable
  pointer of the abstract class in the object's first 8 bytes; a call through any of slots 0-5 of
  it stops the run ("pure virtual call"); the title's derived constructor then overwrites the
  pointer. The table's shape: **implementer's choice**. `~MemAllocator()` `_ZN3sce4Json12MemAllocatorD2Ev` (`OcAgPxcq5Vk`): nothing.

### 4.2 String

An empty String owns its 24-byte text header and no character block; `c_str()` then answers `""`.
A non-empty one owns a header and `length + 1` bytes holding the characters and a NUL (rank 4:
"string headers and characters" from the allocator; the header's size 24, AnyPS5 rank 6, title
visible only as an allocation size). The length is 32-bit (rank 6).

- `String()` `_ZN3sce4Json6StringC1Ev` (`qSmqLXXCPas`); `String(const char *)` `_ZN3sce4Json6StringC1EPKc`
  (`9KUZFjI1IxA`; null means `""`); `String(const String &)` `_ZN3sce4Json6StringC1ERKS1_`
  (`0CAesfH963Q`; a copy with its own characters; a source with no storage: section 9 D5);
  `~String()` `_ZN3sce4Json6StringD1Ev` (`cG1VE2HMl6c`, frees what it owns).
- `const char *c_str() const` `_ZNK3sce4Json6String5c_strEv` (`L1KAkYWml-M`); no storage: `""`.
  `size_t length() const` `_ZNK3sce4Json6String6lengthEv` (`EUH+EmT-v9E`); no storage: 0.
- `String &operator=(const String &)` `_ZN3sce4Json6StringaSERKS1_` (`cn9svYGWKDQ`): the source's
  characters copied in; nothing when both share one header or the source has no storage (AnyPS5,
  rank 6); self-assignment and a source that is this String's own characters work. Returns `this`.
- `bool operator==(const char *) const` `_ZNK3sce4Json6StringeqEPKc` (`VbFjEs--uiA`): false for
  null, else whether `c_str()` and the argument are equal as C strings (AnyPS5, rank 6).

### 4.3 Object and Object::iterator

Members are kept in ascending key order, keys compared byte by byte as unsigned characters up to
the first NUL (C `strcmp` order; the firmware keeps a red-black tree by that comparison, rank 4,
"ordered object keys"); keys are unique.

- `Object()` `_ZN3sce4Json6ObjectC1Ev` (`OJPTonqdg0I`): empty storage. `Object(const Object &)`
  `_ZN3sce4Json6ObjectC1ERKS1_` (`a+W7HHlwpBs`): a deep copy (members' parent null). `~Object()`
  `_ZN3sce4Json6ObjectD1Ev` (`5JmzZt8twAo`): members and storage released.
- `void clear()` `_ZN3sce4Json6Object5clearEv` (`oH8aBmLU+fc`): no members; the storage stays.
- `Object &operator=(const Object &)` `_ZN3sce4Json6ObjectaSERKS1_` (`urOpESTBZmo`): a deep copy
  replacing the members; the new members' parent is the Value holding this object (null for a
  standalone one); self-assignment or a source with no storage changes nothing; a source inside
  this object's own tree gives the source's contents as they were (rank 4, "assigning a descendant
  snapshots its payload before releasing its owner").
- `Value &operator[](const String &key)` `_ZN3sce4Json6ObjectixERKNS0_6StringE` (`ERuf9y0DY84`): the
  member with that key, or a new member (key copied, null Value, parent as above) inserted in
  order. No storage, a key with no storage, or an allocation failure: the shared null Value of 2.4
  (rank 6). Title A's `PSN.prx` imports it.
- `size_t size() const` `_ZNK3sce4Json6Object4sizeEv` (`fSGHm9RjN5U`); no storage: 0.
- `iterator begin() const` `_ZNK3sce4Json6Object5beginEv` (`xhAcaIwnrgk`), `iterator end() const`
  `_ZNK3sce4Json6Object3endEv` (`ivMCitpSQNk`): hidden result pointer first (2); the first member
  and the past-the-end position; with no storage `begin` equals `end`.
- `~iterator()` `_ZN3sce4Json6Object8iteratorD1Ev` (`hoINmSMlYjI`): nothing the title sees.
  `iterator &operator++()` `_ZN3sce4Json6Object8iteratorppEv` (`DlWmn2ZQuWY`): the next member in
  key order, returns `this`. `Pair &operator*() const` `_ZNK3sce4Json6Object8iteratordeEv`
  (`ZCd6IYoD3Bc`): the member's Pair (2.1); an iterator with no position stops the run. `bool
  operator!=(const iterator &) const` `_ZNK3sce4Json6Object8iteratorneERKS2_` (`+isUKw4zud4`).

### 4.4 Array

Elements in insertion order.

- `Array()` `_ZN3sce4Json5ArrayC1Ev` (`JP-PtKMiI1E`): empty storage. `~Array()`
  `_ZN3sce4Json5ArrayD1Ev` (`HJ8GpRT1aiw`): elements and storage released.
- `void push_back(const Value &)` `_ZN3sce4Json5Array9push_backERKNS0_5ValueE` (`zQtLRTqceMY`): a deep
  copy appended, parent the Value holding the array; on an allocation failure the array is as
  before. No storage: section 9 D6.
- `size_t size() const` `_ZNK3sce4Json5Array4sizeEv` (`rQGJeNjOuUk`).
- `const Value &back() const` `_ZNK3sce4Json5Array4backEv` (`bAM9Qwofus0`): the last element; no
  storage: the shared null Value (rank 6); empty: stop the run (the console answers the address of
  its list sentinel's unused Value, rank 6: not a value a title can use).

### 4.5 Value: construction, assignment, type

- Below, `...` stands for `_ZN3sce4Json5Value` (`_ZNK3sce4Json5Value` for the const methods).
- Constructors (all start from 32 zero bytes: no parent, no auxiliary): `Value()`
  `_ZN3sce4Json5ValueC1Ev` (`qBMjqyBn3OM`) null; `Value(bool)` `...C1Eb` (`UeuWT+yNdCQ`);
  `Value(long)` `...C1El` (`0lLK8+kDqmE`); `Value(unsigned long)` `...C1Em` (`x4AUdbhpRB0`);
  `Value(double)` `...C1Ed` (`sOmU4vnx3s0`, a non-finite one by section 6); `Value(const char *)`
  `...C1EPKc` (`b9V6fmppLXY`, null means `""`); `Value(const String &)` `...C1ERKNS0_6StringE`
  (`sZIoMRGO+jk`); `Value(const Array &)` `...C1ERKNS0_5ArrayE` (`iZeYfOxtMRg`); `Value(const Object &)`
  `...C1ERKNS0_6ObjectE` (`3xUXnmUkXfo`): deep copies, children's parent this Value; a source with no
  storage leaves the Value null (rank 4, "a missing source header is ignored"). `Value(ValueType)`
  `...C1ENS0_9ValueTypeE` (`CbrT3dwDILo`): an empty value of that type (empty string, array,
  object; 0, false); a type above 7 stops the run (AnyPS5 throws, rank 6).
- `~Value()` `_ZN3sce4Json5ValueD1Ev` (`WTtYf+cNnXI`): the payload released (recursively), then the
  auxiliary of section 5, in the module's order (rank 4): the handler records of type mismatch,
  special float and element access failure, then the fallback Value and its payload, then the
  72-byte record.
- `Value &operator=(const Value &)` `_ZN3sce4Json5ValueaSERKS1_` (`4zrm6VrgIAw`): a deep copy of the
  source's type and payload; this Value keeps its parent and its own auxiliary (handlers); the
  source's handlers are not copied (rank 4, for the SDK 6.00 model); self-assignment and a source
  inside this Value's tree work (rank 4). Children's parent: this Value. A non-finite real source:
  section 9 D4.
- `void set(ValueType)` `_ZN3sce4Json5Value3setENS0_9ValueTypeE` (`IKQimvG9Wqs`): the same type
  changes nothing (a collection keeps its entries); another releases the payload and makes an
  empty value of that type; above 7 stops the run. The `set` family returns nothing (rank 4).
- `void set(bool)` `...3setEb` (`5yHuiWXo2gg`), `set(long)` `...3setEl` (`QxVVYhP-mvg`),
  `set(unsigned long)` `...3setEm` (`SIe1ZmW7e7s`): that type and value.
- `void set(const String &)` `...3setERKNS0_6StringE` (`6l3Bv2gysNc`), `set(const Array &)`
  `...3setERKNS0_5ArrayE` (`195ad-jAsTU`), `set(const Object &)` `...3setERKNS0_6ObjectE`
  (`dFCphqnd+a4`): a source with no storage changes nothing; a Value already of that type keeps its
  8-byte handle (same address) and takes a copy of the text or entries; another type changes type
  first and only then takes the text or the entries (rank 4); a source
  living inside this Value's own tree (its member's String, for example) gives the source's
  contents as they were (rank 4). Children's parent: this Value.
- `ValueType getType() const` `_ZNK3sce4Json5Value7getTypeEv` (`SHtAad20YYM`): the type at +28.
- `size_t count() const` `_ZNK3sce4Json5Value5countEv` (`RBw+4NukeGQ`): an array's or object's size,
  else 0.
- `Array &referArray()` `_ZN3sce4Json5Value10referArrayEv` (`nM5XqdeXFPw`), `Object &referObject()`
  `_ZN3sce4Json5Value11referObjectEv` (`-NxEk7XLkDY`): a null Value becomes an empty array / object
  first; the answer is the Value's own handle; another type stops the run (AnyPS5 throws, rank 6).
- `Value *referValue(size_t)` `_ZN3sce4Json5Value10referValueEm` (`gLzCc67aTbw`): an array's element
  or an object's member in key order at that index, else null; no handler, no error (rank 6).

### 4.6 Value: reading

- Typed getters, each `const T &f() const` (a pointer in the ABI): `getBoolean`
  `_ZNK3sce4Json5Value10getBooleanEv` (`zTwZdI8AZ5Y`), `getInteger` `...10getIntegerEv`
  (`DIxvoy7Ngvk`), `getUInteger` `...11getUIntegerEv` (`sn4HNCtNRzY`), `getReal` `...7getRealEv`
  (`3qrge7L-AU4`), `getString` `...9getStringEv` (`epJ6x2LV0kU`), `getArray` `...8getArrayEv`
  (`ONT8As5R1ug`), `getObject` `...9getObjectEv` (`IlsmvBtMkak`). A Value of the asked type: a
  pointer into it (the payload for scalars, the handle for the rest); `getInteger` and
  `getUInteger` also take the other integer type and answer its same 64 bits (rank 6). Another
  type: section 5.2, else the shared default of 2.4 (no allocation: `getString` on null allocates
  nothing, `test_json2`).
- `bool operator bool() const` `_ZNK3sce4Json5ValuecvbEv` (`a-aMMUXqrN0`): a boolean: its value.
  Another type: the type-mismatch handler first (5.2); with none: null false; integer or unsigned
  non-zero; real not equal to 0.0 (NaN is true); string non-empty; array and object true; any other
  type stops the run (AnyPS5 throws, rank 6) (rank 4: in the module, at `0x2100`, the root's own
  mismatch handler comes before any conversion).
- `const Value &operator[](const char *key) const` `_ZNK3sce4Json5ValueixEPKc` (`HwDt5lD9Bfo`) and
  `const Value &getValue(const String &) const` `_ZNK3sce4Json5Value8getValueERKNS0_6StringE`
  (`MsMOdxWfbwQ`): the member with that key; failures in 5.3. A null `key` means `""` (Ariel's
  choice). The console builds the key String in the title's allocator (rank 4, "C-string key
  construction"); Ariel may build it without allocating (section 9 D2). A null `String &` stops the
  run.
- `const Value &operator[](size_t) const` `_ZNK3sce4Json5ValueixEm` (`XlWbvieLj2M`) and
  `getValue(size_t) const` `_ZNK3sce4Json5Value8getValueEm` (`0YqYAoO-+Uo`, the same): an array's
  element or an object's member in key order; failures in 5.3.

### 4.7 Value::serialize and Parser::parse

- `int Value::serialize(String &out)` `_ZN3sce4Json5Value9serializeERNS0_6StringE` (`R7FDWtcN6f8`):
  appends section 7's text to `out` (what was there stays); 0, `0x80848110` when not initialised,
  `0x80848114` (5.4), `0x80848102` when `out` cannot grow. `int Parser::parse(Value &out, const char
  *text, size_t size)` `_ZN3sce4Json6Parser5parseERNS0_5ValueEPKcm` (`S5JxQnoGF3E`, static): section 8.

## 5. Handlers (SDK 6.00 model)

### 5.1 The auxiliary record and the setters

- A root Value's handlers live in a 72-byte record from the title's allocator, its address at
  Value+8 (rank 4, `0x3280`): +0 null-access callback, +8 its context, +16 pointer to a fallback
  null Value (32 bytes, allocated right after the record, zero, its parent the root), +24 / +32 /
  +40 pointers to the 16-byte {callback, context} records of the type-mismatch, special-float and
  element-access-failure handlers (null until set), +48..71 zero.
- Setters, each `int f(Value *this, callback, void *context)`:
  `setNullAccessCallBack` `_ZN3sce4Json5Value21setNullAccessCallBackEPFRKS1_NS0_9ValueTypeEPS2_PvES6_`
  (`Xbl-LYVFNEE`), `setTypeMismatchHandler`
  `_ZN3sce4Json5Value22setTypeMismatchHandlerEPFRKS1_NS0_9ValueTypeEPS2_S5_PvES6_` (`ukQodCmg99s`),
  `setSpecialFloatHandler`
  `_ZN3sce4Json5Value22setSpecialFloatHandlerEPFKS1_NS0_12FunctionTypeEdPS2_PvPbES5_`
  (`bJWBpvGCIJU`), `setElementAccessFailureHandler`
  `_ZN3sce4Json5Value30setElementAccessFailureHandlerEPFviPKNS0_6StringEPKmPKS1_S8_PvES9_`
  (`6tTbrt1O1SY`). Title F's `eboot.bin` imports all four (rank 2).
- Order, the first failing answers: a parent `0x80848104` (rank 4); the SDK model (2.5, stop); not
  initialised `0x80848110` (AnyPS5, rank 6); the record made on first use: its 72 bytes failing
  `0x80848102` with nothing kept; the fallback failing `0x80848102` with the record kept and its
  fallback null (a later setter reuses the record and does not retry the fallback, rank 4); then
  the null-access pair is written into the record itself, or the handler's 16-byte record is
  allocated on its first setting (failure `0x80848102`) and rewritten on later ones (no new
  block). Answers 0. A null callback is stored and never called.

### 5.2 Who calls the getters' handlers

Handlers are consulted only while initialised and when no handler call is in progress anywhere in
the process: a library call made from inside a handler behaves as if none were set (rank 4,
"reentry suppression"; "the shared callback guard"). At most one handler runs at a time; another
thread needing one waits for it (**implementer's choice** how).

For a typed getter on a Value of another type, with the root's record (rank 4 for the order
"null access, else type mismatch"):

| The Value | Null-access callback set | Type-mismatch handler set | Answer |
|---|---|---|---|
| null | yes | either | read through the same getter from the Value the callback returns: `const Value &cb(ValueType asked, Value *parent_of_the_value, void *context)` |
| null | no | yes | as below |
| any other | (ignored) | yes | read through the same getter from `const Value &h(ValueType asked, Value *the_value, Value *its_parent, void *context)` |
| any | no | no | the shared default |

"Read through the same getter": the returned Value's payload if it has the asked type (integer and
unsigned counting as one for those two getters), else the shared default (no second handler call:
the first is still in progress). `operator bool` calls only the type-mismatch handler (asked type
1) and answers the returned Value's boolean, false if it is not a boolean.

### 5.3 Failed lookups

- Errors: a key missing from an object `0x80848115`; an index past an array's or object's end
  `0x80848116`; a key looked up in anything but an object `0x80848117`; an index into anything but
  an array or object `0x80848118` (rank 4).
- The element-access-failure handler, `void h(int error, const String *key, const size_t *index,
  const Value *parent, const Value *value, void *context)`: `key` the looked-up String (null for an
  index), `index` the address of the index (null for a key), `parent` the looked-up Value's parent,
  `value` the looked-up Value (rank 4, "error/index/source/parent ABI"). Called while initialised,
  no handler in progress, and the looked-up Value is neither its root's fallback nor the shared
  null Value.
- The answer: the root's fallback when the root has a record with a fallback, else the shared null
  Value (rank 4).
- A key String with no storage: the shared null Value with no handler (rank 6). Before
  `initialize` (and after `terminate`): a failed key lookup on a Value whose root has no record
  answers a null reference (address 0); an index lookup the shared null Value (rank 4 for the
  fallback selection, the console's module fallback not existing then; `test_json2` "terminated").

### 5.4 Special floats

- `const Value h(FunctionType function, double x, Value *parent, void *context, bool *error)`,
  called with the hidden result pointer first: `(Value *result, int function, double x, Value
  *parent, void *context, bool *error)`; the handler constructs a Value at `result`. `function` is
  0 or 1 and `error` may be null (rank 4).
- Assigning a non-finite real (a constructor, `Parser::parse`) while initialised: the root's
  special-float handler, function 1, `error` null; the Value becomes a deep copy of the handler's
  Value, which the library then destroys. With no handler: section 6.
- Serialising a non-finite real: the root's handler, function 0, `error` pointing at a false byte;
  set to true, `serialize` answers `0x80848114` (the text appended so far stays); else the
  handler's Value is serialised in its place. With no handler: section 7.

## 6. Reals: the special-float format

`InitParameter2` +0x18 (rank 4 for the three modes; the tokens AnyPS5, rank 6): a non-finite real
assigned while initialised with no handler becomes, by format, 0: the string `"nan"`, `"inf"` or
`"-inf"`; 1: null; 2 (the default): the real kept. Not initialised: the real kept.

## 7. Serialisation text

No whitespace anywhere. `null`, `true`, `false`; integers in decimal (`-` for negatives), unsigned
in decimal; a finite real as C `printf("%.17g")` gives it (`0.1` is `0.10000000000000001`, `1.5` is
`1.5`; AnyPS5, rank 6: section 9 D3); a non-finite real with no handler as the bare token `nan`,
`inf` or `-inf`; a string quoted with its stored length; an array `[a,b]`; an object `{"k":v,...}`
in key order, each key quoted from its C string, so a NUL byte ends a key but not a string value
(rank 4). Inside quotes: `"` `\` `/` as `\"` `\\` `\/`; bytes 0x08 0x0C 0x0A 0x0D 0x09 as `\b` `\f`
`\n` `\r` `\t`; other bytes below 0x20, and 0x7F, as `\u00XX` with lowercase hex; every other byte
as it is (AnyPS5, rank 6: section 9 D3). Example (`test_json2`):
`[true,-3,0.10000000000000001,"q\"\\\u0001\u007f",-inf,nan]`.

## 8. Parsing

- `size` 0: `0x80848101`. `text` null with a size: stop the run (AnyPS5 throws, rank 4 for "null
  text with nonzero size throws"). Only the bytes `text[0..size)` are read; a NUL byte there is an ordinary byte (Ariel's choice).
- Grammar: RFC 8259 values. Whitespace (space, tab, LF, CR) may precede the value and surround
  tokens. Only the first value is read; what follows it is not looked at (`" {...} trailing"`
  parses). Anything else answers `0x80848101`. Nesting: 512 levels of arrays / objects accepted,
  the 513th opening refused (AnyPS5, rank 6: section 9 D3).
- Strings: the RFC 8259 escapes; `\uXXXX` with a high surrogate must be followed by `\uXXXX` with a
  low one (the pair one code point); a lone low surrogate is refused; a decoded U+0000 is dropped
  (rank 4, "decoded Unicode zero is discarded"); code points written as UTF-8; a raw byte below 0x20
  is refused; other raw bytes copied as they are.
- Numbers (RFC 8259 grammar: `-`, digits, optional `.digits`, optional `e`/`E` with optional sign
  and digits; `-` alone, `1.`, `1e` refused; leading zeros: section 9 D3). With no fraction and no
  exponent: with `-`, a signed integer when it fits (down to INT64_MIN), else a real; without, an
  unsigned integer when it fits (up to 2^64 - 1), else a real (AnyPS5, rank 6; an overflowing
  decimal goes to whichever real conversion is configured, rank 4). A real goes through section 6.
- **The real conversion is the firmware's, not correctly rounded** (rank 4, read in the module at
  `0x7750`), in IEEE double, every operation rounded on its own (no fused
  multiply-add): the integer digits accumulated as value x 10 + digit; the k-th fraction digit d
  added as d / 10^k, with 10^k itself built by repeated x 10; the decimal exponent applied as that
  many single multiplications (or divisions, for a negative exponent) by 10, stopping early once
  the value is 0 or infinite; the exponent counted in 32 bits (section 9 D3); the sign applied to
  the result. Required results: `0.102` serialises as `0.10200000000000001` (the correctly
  rounded conversion gives `0.10199999999999999`: the test's control); `-9223372036854775809` as
  `-9.2233720368547779e+18`.
- The destination is changed in place (rank 4, read in the module at `0x5d30`, `0x6840` and
  `0x6940`): an array or object parsed into a Value already of
  that type keeps its entries and adds to them; a string parsed into a string Value is appended to
  it; a repeated key reuses its member (the later value parsed into it); a scalar replaces the
  value; an incomplete literal (`tru`) leaves the value as it was; a failed parse keeps what it
  admitted. A failed string: section 9 D7.
- An allocation failure answers `0x80848102` (it wins over a parse error). Callers: title C's
  `eboot.bin`, title A's `libSceNpCppWebApi.prx`.

## 9. Constants, choices, and what needs a decision

Sourced (ranks above): 2.1 and 5.1 layouts, error codes, value types, vtable slots, format 2, the
24-byte context, the decimal conversion, U+0000 dropped, key order. **Implementer's choice:** the storage of objects and arrays and its node sizes (2.2), the lock
structure, log wording, the vtable shape of `MemAllocator`, what `~Object` / `~Array` leave in the
handle, building the `operator[](const char *)` key without allocating.

**Needs a source or Ariel's own choice** (the main session decides; recommendation first):

- **D1. The compiled-SDK boundary.** Rank 4 says "below application SDK 6"; AnyPS5's code also
  treats 0x05508700..0x0550FFFF as the new model (rank 6, no stated source). Recommend: the new
  model from 0x06000000 or inside that window (unchanged; no known title is in the window), the
  stop below.
- **D2. Allocation pattern.** The console allocates the defaults, a module fallback and two
  mutexes at `initialize`, allocates an 8-byte iterator state per iterator and the
  `operator[](const char *)` key, and takes allocator memory for number tokens (rank 4); the old
  file did none of those (`docs/PS5-ALIGNMENT.md` row). Recommend keeping the deviation (a title
  sees only call counts and sizes; the test "initialize: one block from the title" pins it).
- **D3. AnyPS5-only parser and serialiser constants (rank 6):** nesting limit 512; `%.17g`
  formatting ("broader formatting equivalence remains unverified", the note); the escape set with
  `\/` and `\u007f`; the 32-bit exponent counter (`1e4294967296` gives 1.0); leading zeros
  (`007`) accepted. Recommend keeping all five (unchanged; no other source).
- **D4. A copied non-finite real** (`operator=`, `push_back`, collection copies). AnyPS5 says the
  module's copies go through the special-float rules (rank 6); the old file copied the real as is.
  Recommend following AnyPS5 (closest to the console as described; add a test).
- **D5. `String(const String &)` from a String with no storage.** AnyPS5 leaves the copy without
  storage (rank 6); the old file made an empty String. Recommend AnyPS5's.
- **D6. `Array::push_back` on an array with no storage.** AnyPS5 does nothing (rank 6); the old
  file stopped the run. Recommend AnyPS5's (a no-op).
- **D7. A string that fails to parse.** The console appends the decoded prefix (rank 4); the old
  file left the value unchanged. Recommend the console's.
- **D8. Before `initialize`.** Typed getters and lookups answer the static defaults (the console's
  do not exist yet). Recommend that (Ariel's choice; no title reads JSON before initialising).

## 10. Internal contract

The 78 exports of section 4, bound in `system/libs/nid_table.c` (declared `void name(void)` near
lines 382 and 411; rows near 1569-1648): names and NIDs must not change. Reads `g_ariel.procparam`
(`process.h`) at +0x10; calls `ariel_stop` for the stops above; every export begins with
`ARIEL_CALL_HOT` (String, Value, Object, Array, Parser) or `ARIEL_CALL` (initialisation, setters).
Nothing else in `system/` uses `json2.c` (searched 2026-12-21); no shared globals. Build:
`test_json2` from `test_json2.c` and `libs/json2.c` only; the file is in `ariel-run`'s loader list.

## 11. Tests (`system/test_json2.c`, board-free, `make -C system check`; audited clean as code)

- The test has its own layouts and an allocator that records live blocks, fills new ones with 0xcd
  and counts foreign / double frees and notifications. Stand as requirements: InitParameter2's bytes; the vtable store; `initialize`'s answers (null,
  format 3, allocator out of memory without notification, twice, a second Initializer); Strings and
  copies; Value(String) type at +28; Object order, repeated key, deep copy; `getString` on null
  allocates nothing; every block back, no foreign or double free; the parsed document (types,
  parents, INT64_MIN, 2^64-1, overflow to real, U+0000 dropped, lookups, defaults); the exact
  serialised text; parse into the same object; the ten malformed texts and size 0; the 0.102
  conversion and its control; building with every constructor, `push_back`, `set`, `refer*`, clear,
  copies, appending `serialize`; title F's rows (setters, auxiliary bytes and block counts, handler
  arguments and order and their two controls, reentry, all four element errors, the fallback, both
  special-float function types and `0x80848114`, the null callback, `0x80848104` / `0x80848110`,
  lookups after terminate); terminate rules; the leaked-String and insertion-order controls.
- Pin AnyPS5-only behaviour (change if section 9 decides so): depth 512 / 513 (D3); the
  serialisation escapes and `%.17g` texts (D3); "initialize: one block from the title" (D2).
- Worth adding: D4, D6 and D7 if decided; a stable `Value &` from `Object::operator[]` across 100
  later insertions (2.2); an iterator taken before insertions still walking in order.

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** every recommendation of the "To decide" / "Needs a source" sections is taken as written (rtc: R1 local time through libkernel's conversions, R2, R3, R4, the lenient RFC 3339 parsing; json2: D1-D8 as recommended, the AnyPS5-only constants kept and cited as single-emulator facts, rank 6).
