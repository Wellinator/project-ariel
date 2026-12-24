#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Remove named top-level definitions from a C file without showing them (the clean-room rewrite,
research/clean-room/README.md, step 2: the implementer cuts before reading the file).

    python -I tools/clean_room_cut.py FILE NAME [NAME ...] [--spec research/clean-room/<x>.md]

Each NAME is a function definition (`... NAME(...) { ... }`) or a top-level data definition
(`... NAME[...] = { ... };`, `... NAME = ...;`) at file scope. The definition, its return type /
specifier lines and the comment block right above it are replaced by one line
`/* clean-room: NAME removed (<spec>) */`. Prototypes (a declaration ending in `;` with no body)
are kept. Three other forms: `struct:NAME` (a `struct NAME { ... };` definition at file scope),
`define:NAME` (a `#define NAME` line with its continuations), both with the comment block right
above; `lines:A-B` (lines A to B of the file as it is before this run, 1-based inclusive, for a
struct field or loose statements; no comment taken). All spans are found on the original text,
then removed together, so line ranges never shift. Only the names and the line counts are
printed, never the removed text.
Exit 0 when every name was found once; 1 when a name was missing or found more than once (the file
is then left unchanged); 2 on usage errors.
"""
import argparse
import re
import sys

IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")


def scan(text):
    """Yield (pos, char, depth) for code characters outside comments, strings and preprocessor
    lines; depth counts braces, parens and brackets separately as a tuple (brace, paren). Of a
    conditional (#if / #ifdef / #ifndef ... #elif / #else ... #endif) only the first branch is
    read as code, so branches that each open a brace count once."""
    i, n = 0, len(text)
    brace = paren = 0
    line_start = True
    conds = []      # per open conditional: True while its later branches are being skipped
    skip = 0        # how many enclosing conditionals are skipping (code not yielded when > 0)
    while i < n:
        c = text[i]
        if line_start and c in " \t":
            i += 1
            continue
        if line_start and c == "#":
            # a preprocessor line, with its continuations
            j = i
            while i < n and text[i] != "\n":
                if text[i] == "\\" and i + 1 < n and text[i + 1] == "\n":
                    i += 2
                    continue
                i += 1
            d = re.match(r"#\s*(\w+)", text[j:i])
            d = d.group(1) if d else ""
            if d in ("if", "ifdef", "ifndef"):
                conds.append(False)
            elif d in ("elif", "else") and conds:
                if not conds[-1]:
                    conds[-1] = True
                    skip += 1
            elif d == "endif" and conds:
                if conds.pop():
                    skip -= 1
            continue
        if skip:
            if c == "\n":
                line_start = True
                i += 1
                continue
            if text.startswith("/*", i):
                j = text.find("*/", i + 2)
                i = n if j < 0 else j + 2
                continue
            line_start = False
            i += 1
            continue
        line_start = False
        if c == "\n":
            line_start = True
            i += 1
            continue
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            continue
        if text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
            continue
        if c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            i = j + 1
            continue
        yield i, c, brace, paren
        if c == "{":
            brace += 1
        elif c == "}":
            brace -= 1
        elif c == "(":
            paren += 1
        elif c == ")":
            paren -= 1
        i += 1


def find_definitions(text, name):
    """(start, end) spans of NAME's definitions at file scope; end is after `}` or `;`."""
    code = list(scan(text))
    spans = []
    k = 0
    while k < len(code):
        pos, c, brace, paren = code[k]
        if brace == 0 and paren == 0 and (c.isalpha() or c == "_"):
            m = IDENT.match(text, pos)
            word = m.group(0)
            prev_ok = pos == 0 or not (text[pos - 1].isalnum() or text[pos - 1] == "_")
            if word == name and prev_ok:
                end = find_end(code, k + len(word), text)
                if end is not None:
                    spans.append((pos, end))
            # skip the rest of the identifier
            while k < len(code) and code[k][0] < m.end():
                k += 1
            continue
        k += 1
    return spans


def find_end(code, k, text):
    """From just after the name: a function body `( ... ) ... { ... }`, or data `[..] = ... ;` /
    `= ... ;`. None for a prototype or a use."""
    while k < len(code) and code[k][1] in " \t\r\n":
        k += 1
    if k >= len(code):
        return None
    pos, c, brace, paren = code[k]
    if c == "(":
        # the parameter list, then `{` (definition) or `;` / `,` / `)` (prototype or call)
        depth = 0
        while k < len(code):
            pos, c, b, p = code[k]
            if c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
                if depth == 0:
                    k += 1
                    break
            k += 1
        while k < len(code):
            pos, c, b, p = code[k]
            if c == "{":
                return close_brace(code, k)
            if c in ";,)=":
                return None
            k += 1
        return None
    if c in "[=":
        while k < len(code):
            pos, c, b, p = code[k]
            if c == ";" and b == 0 and p == 0:
                return pos + 1
            k += 1
    return None


def close_brace(code, k):
    depth = 0
    while k < len(code):
        pos, c, b, p = code[k]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return pos + 1
        k += 1
    return None


def line_span(text, rng):
    """`A-B` (1-based, inclusive) as a span from the start of line A to the end of line B (its
    newline kept); never extended to comments."""
    m = re.fullmatch(r"(\d+)-(\d+)", rng)
    if not m:
        return None
    a, b = int(m.group(1)), int(m.group(2))
    starts = [0] + [i + 1 for i, c in enumerate(text) if c == "\n"]
    if not (1 <= a <= b <= len(starts)) or starts[a - 1] >= len(text):
        return None
    end = text.find("\n", starts[b - 1])
    end = len(text) if end < 0 else end
    if end > starts[b - 1] and text[end - 1] == "\r":
        end -= 1
    return starts[a - 1], end


def find_define(text, name):
    """Spans of `#define NAME` lines (with their continuations)."""
    spans = []
    for m in re.finditer(r"(?m)^[ \t]*#[ \t]*define[ \t]+" + re.escape(name) + r"\b", text):
        e = m.start()
        while True:
            j = text.find("\n", e)
            if j < 0:
                e = len(text)
                break
            k = j - 1 if j > 0 and text[j - 1] == "\r" else j
            if k > 0 and text[k - 1] == "\\":
                e = j + 1
                continue
            e = k
            break
        spans.append((m.start(), e))
    return spans


def find_struct(text, name):
    """Spans of `struct NAME { ... };` definitions at file scope (to the `;`)."""
    code = list(scan(text))
    spans = []
    for k, (pos, c, brace, paren) in enumerate(code):
        if brace or paren or not text.startswith("struct", pos):
            continue
        if pos and (text[pos - 1].isalnum() or text[pos - 1] == "_"):
            continue
        m = re.compile(r"struct\s+" + re.escape(name) + r"\s*\{").match(text, pos)
        if not m:
            continue
        j = k
        while j < len(code) and code[j][0] < m.end() - 1:
            j += 1
        end = close_brace(code, j)
        if end is None:
            continue
        while j < len(code) and code[j][0] < end:
            j += 1
        while j < len(code) and code[j][1] != ";":
            j += 1
        if j < len(code):
            spans.append((pos, code[j][0] + 1))
    return spans


def extend_start(text, pos):
    """Back from the name to the start of its declaration (specifier lines) and the comment block
    right above it."""
    line = text.rfind("\n", 0, pos) + 1
    # specifier / return-type lines above (`static int`, `__attribute__((...))`)
    while line > 0:
        prev = text.rfind("\n", 0, line - 1) + 1
        s = text[prev:line - 1].strip()
        if not s or s.endswith((";", "}", "*/", "{")) or s.startswith(("#", "//", "/*", "*")):
            break
        line = prev
    # the comment block right above (no blank line between)
    while line > 0:
        prev = text.rfind("\n", 0, line - 1) + 1
        s = text[prev:line - 1].strip()
        if s.endswith("*/") and s.startswith(("/*", "*")):
            # a comment line of its own (a code or #define line with a trailing comment is not)
            j = text.rfind("/*", 0, line - 1)
            if j < 0:
                break
            line = text.rfind("\n", 0, j) + 1
            continue
        if s.startswith("//"):
            line = prev
            continue
        break
    return line


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("file")
    ap.add_argument("names", nargs="+")
    ap.add_argument("--spec", default="research/clean-room/")
    a = ap.parse_args()
    with open(a.file, encoding="utf-8", newline="") as f:
        text = f.read()
    cuts, bad = [], False
    for name in a.names:
        if name.startswith("lines:"):
            span = line_span(text, name[6:])
            if span is None:
                print(f"clean_room_cut: {name}: not a range A-B inside the file")
                bad = True
            else:
                cuts.append((span[0], span[1], name))
            continue
        if name.startswith("define:"):
            spans = find_define(text, name[7:])
        elif name.startswith("struct:"):
            spans = find_struct(text, name[7:])
        else:
            spans = find_definitions(text, name)
        if len(spans) != 1:
            print(f"clean_room_cut: {name}: {len(spans)} definitions found (need exactly 1)")
            bad = True
            continue
        s, e = spans[0]
        cuts.append((extend_start(text, s), e, name))
    if bad:
        print("clean_room_cut: nothing changed")
        return 1
    cuts.sort()
    for (s1, e1, n1), (s2, e2, n2) in zip(cuts, cuts[1:]):
        if s2 < e1:
            print(f"clean_room_cut: {n1} and {n2} overlap: nothing changed")
            return 1
    for s, e, name in reversed(cuts):
        lines = text.count("\n", s, e) + 1
        # a line range may sit inside a block comment: its marker is a // line (no nested /* */)
        mark = (f"// clean-room: {name} removed ({a.spec})" if name.startswith("lines:")
                else f"/* clean-room: {name} removed ({a.spec}) */")
        text = text[:s] + mark + text[e:]
        print(f"clean_room_cut: {name}: {lines} lines removed")
    with open(a.file, "w", encoding="utf-8", newline="") as f:
        f.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
