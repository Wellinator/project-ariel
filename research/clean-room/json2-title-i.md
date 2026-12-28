# libSceJson2: title I's rows (2026-12-24)

Continues [`json2.md`](json2.md) (the clean-room specification; its evidence ranks, "spec N" below is its
section N). Library class A. Code: `system/libs/json2.c`; test: `system/test_json2_title_i.c`. Title I is built with
SDK 1.00. Addresses are its `eboot.bin`'s virtual addresses, read statically. Nothing here was measured on a
console, and not run on the board yet.

No GPL source was read for these rows. The implementer had opened `research/libSceJson2-spec.md` (barred by spec 0)
before reading that rule: its first part (object layouts, error codes, memory, the first functions), nothing of the
functions below. The implementer of sections 5 and 6 (2026-12-26) had read that file whole, on the session's order: it says
nothing of `toString` or `Array::iterator`.

## 1. Names

A NID is a hash of the name, so a match confirms the name and the argument types.

| NID | Name |
|---|---|
| `BSmWDIkV4w4` | `Value::set(double)` `_ZN3sce4Json5Value3setEd` |
| `Cxwy7wHq4J0` | `Initializer::initialize(const InitParameter *)` `_ZN3sce4Json11Initializer10initializeEPKNS0_13InitParameterE` |
| `00oCq0RwSAY` | `Initializer::setGlobalNullAccessCallBack(const Value &(*)(ValueType, const Value *, void *), void *)` `_ZN3sce4Json11Initializer27setGlobalNullAccessCallBackEPFRKNS0_5ValueENS0_9ValueTypeEPS3_PvES7_` |
| `fSb2oQTNrgA` | `Value::Value(const Value &)` `_ZN3sce4Json5ValueC1ERKS1_` |
| `wLsJlmgEIaI` | `Value::referValue(const String &)` `_ZN3sce4Json5Value10referValueERKNS0_6StringE` |

`toString` and the iterator's six are in sections 5 and 6.

The third of the table was found by hashing 168168 candidates (class, verb, scope, noun, function type): one match.

## 2. set(double) and initialize(const InitParameter *)

- **`set(double)`**: the old payload released, then a real, through the rules of a constructor's real (spec 5.4,
  6). Called with 0.0 at `0x1893dfa` and `0x18b78fa`, between `set(unsigned long)` and `set(const String &)`, on the
  fourth of six Values. That a non-finite value goes through spec 5.4 as in `Value(double)` is inference; title I
  passes only 0.0.
- **`InitParameter`** is 0x18 bytes: allocator +0, user data +8, file buffer size +0x10 (rank 2: `0x1892462` to
  `0x1892475` store {allocator, 0, 0x1400} at rbp-0x38, and the stack's guard word is at rbp-0x20). They are
  InitParameter2's first three fields. No byte past 0x18 is read.
- **`initialize`** follows the rules and error codes of the InitParameter2 form (spec 4.1). Inference: same class,
  same method name. The special-float format, which this block cannot give, is 2, the library's default (spec 6);
  also inference, seen only with non-finite reals. The title ignores the answer.

## 3. The global null-access callback

**What the title shows (rank 2).** `0x18924c9` passes (Initializer, `0x18924f0`, a 0xc8-byte object) right after
`initialize`; the answer is not read. The object holds six Values from +8: false, -1, 2^64-1, 0.0, "" and null.
The callback(type, parent, object) calls `getType()` on the parent **without a null check**, prints both types, and
answers the address of Value `type - 1` for types 1 to 5, else the null one. So the type is the one the getter asked
for, in the order of spec 2, and the answer is read through the same getter.

**What Ariel does.** Title I is built with SDK 1.00, while spec 5 is the model of SDK 6.00 and spec 2.5 says older
SDKs use another one: that the callback rules below hold for title I is an inference too.

| Point | Behaviour | Strength |
|---|---|---|
| Stored, and called by a typed getter on a null Value | as the per-Value callback (spec 5.2), asked type and context included | the name, the matching callback type and the title's code; that the same getters call it is inference |
| `operator bool` | does not call it, as for the per-Value one | inference from spec 4.6 (rank 4 there) |
| The root has a callback of its own | that one is called, not the global | inference from "global" |
| A type-mismatch handler is also set | the null access first | the order of spec 5.2 (rank 4), extended |
| The parent argument | the null Value's parent | as spec 5.2 |
| A null Value with **no** parent (a root, or the answer of a failed lookup) | the run stops by name | no source; the title's callback would read address 0x1c |
| Not initialised, or another Initializer | `0x80848110`, nothing stored | inference from `terminate` (spec 4.1) |
| `terminate` | forgets the callback | inference: library state (spec 3) |

The stop is reachable: `0x1896fb6`, for one, reads a member with `operator[](const char *)` then `getString()`
with no check of its type between them, so a missing key there would meet it. By direct calls these are the
network's responses, which an offline console does not get.

## 4. Value(const Value &) and referValue(const String &)

- **Copy**: a Value with no parent and no handlers, holding a deep copy as `operator=` makes it (spec 4.5; its
  non-finite reals by spec 9 D4). That the handlers are not copied is rank 4 for `operator=` only.
- **`referValue(key)`**: the object's member with that key, else a null pointer, with no handler, as the index form
  (spec 4.5, rank 6). Rank 2 for the null pointer: `0x18927d0` and `0x1893390` are "has this key" functions that
  answer `result != 0`. A Value that is not an object, or a key with no storage: null, by the same rule (inference).

## 5. Value::toString(String &) const (2026-12-26)

`_ZNK3sce4Json5Value8toStringERNS0_6StringE` (`Ncel8t2Rrpc`), title I's eleventh stop, on its first JSON document.

**Sources.**
- **vita-headers** `include/psp2/json.h` (MIT, read 2026-12-26), a reverse-engineered header of the PS Vita's library with
  the same classes, so weaker than the title's code: `void toString(String &s) const`, "Sets s to be a string
  representation of the value"; `serialize` beside it answers an `int` and gives "JSON format".
- **Title I (rank 2).** One class writes `{"level": ..., "loadFromStart": ...}` with `serialize`, wraps that text with
  `Value(const char *)` (`0x171e8a0` to `0x171e9f4`), and reads such a Value with `toString` then `Parser::parse` and
  `operator[]("level")` (`0x171ed47`, `0x171e591`, `0x171e610`). A quoted answer would parse as a string and
  have no key. When the text is not JSON the class uses it as the level's name itself (`0x171e6cc`). `0x15ea2a1` to `0x15ea2e2` build
  `"data/" + toString + "/odx/" + ...`, a file path.
- No dump at hand carries a libSceJson2 module, and no other title at hand imports the function.

**How the title uses it.** Four wrappers (`0x1893164`, `0x1893258`, `0x1893854`, `0x1893948`): an empty String, `toString`,
`c_str`, `strlen`, a copy into its own C++ string, then `~String`. No result is read (the function is void) and nothing is
kept. The wrappers' 178 direct callers use the text for names, paths and hashes. The wrappers of the typed getters check the
type and assert; these do not.

| Value | Answer | Strength |
|---|---|---|
| string | its characters: no quotes, no escapes, the stored length; UTF-8 bytes as they are | rank 2, above |
| null, boolean, integer, unsigned, real, array, object | the run stops, naming the type | no source for the text |

- `out` is replaced, not added to: the header's "Sets"; the title only passes an empty String. Its new characters come
  from the title's allocator, as every String's (spec 2.2), and are the caller's to free with `~String`. When that memory
  fails, or before `initialize`, `out` stays as it was: inference, the function has no answer to give.
- **The null stop is reachable**: 43 of the 153 direct callers of `0x1893220` test for null just before it; others read a
  member first (`0x1692b85`, `0x182e0ae`, `0x167c17b`), so a missing key there would meet it. The
  stop prints the type and the payload. Whether the global null-access callback takes part has no source either.

## 6. Array::iterator (2026-12-26)

`begin` (`bcH5EnFE2xY`), `end` (`WXF2ihRF+B8`), `~iterator` (`9yLjn46Ypfs`), `operator++` (`w5+VCznos5E`), `operator*`
(`wcgr5mte7T8`), `operator!=(const iterator &)` (`5AZPp99ogrc`). The title's two loops
(`0x1897082` to `0x1897242`, `0x1897560` to `0x1897608`) read network answers, which an offline console does not get.

- **ABI (rank 2):** `begin` and `end` take the hidden result pointer first, then the Array; the two iterators of the first
  loop are 8 bytes apart (rsp+0x18, rsp+0x10). `*` answers a `Value *`, `!=` a byte. Each is destroyed once.
- **Behaviour:** the elements in order, `end` past the last, as `Object::iterator` (spec 4.3) and vita-headers' comments. `++`
  answers `this`, as `Object::iterator` (inference: the title does not read it). An Array with no storage (what `getArray`
  gives for another type) has `begin` equal to `end`. `*` at the end stops the run, `++` there stays, as for Objects.
- **Ariel's storage:** each element carries a link to the next, so an iterator stays valid across `push_back` (spec 2.2). The
  console allocates a state per iterator; Ariel does not (spec 9 D2, the same deviation as for Objects).

## 7. Test

`test_json2_title_i`: 63 checks, the title's sequence and callback rebuilt (its callback reads the parent's type as
the title's does), the word after `InitParameter` filled with a guard value. Controls, `JSON2_MUTATION`, each failing
its own row's checks only: 1 the global callback never called; 2 the format read past the block; 3 `set(double)`
storing an integer; 4 the copy keeping the source's parent; 5 `referValue` answering the shared null Value; 6 `toString`
giving the serialised text; 7 `++` going straight to the end.

## 8. Open

The text `toString` gives for every type but string. What the console passes as the parent when there is none; the
answers and precedence marked inference above.
