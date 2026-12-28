#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-test of pkgread.py on packages this test builds itself: no game file is used.

    pkgread_test.py            the checks; exit 0 when all pass
    pkgread_test.py --control  the same checks on the reader with one rule removed at a time: each
                               time the check named for that rule must fail (exit 0 when they do)
"""
import contextlib
import io
import json
import os
import struct
import sys
import tempfile
import types

HERE = os.path.dirname(os.path.abspath(__file__))
READER = os.path.join(HERE, "pkgread.py")
SECRET_NAME, SECRET_ID = "Sample Name", "TEST00000"
CONTENT_ID = "XX0000-TEST00000_00-SAMPLE0000000000"
ICON = b"\x89PNG\r\n\x1a\n" + struct.pack(">I4sII", 13, b"IHDR", 512, 256) + bytes(9)


def sfo(**kv):
    keys, values, rows = b"", b"", b""
    for k, v in sorted(kv.items()):
        raw = struct.pack("<I", v) if isinstance(v, int) else v.encode() + b"\0"
        rows += struct.pack("<HHIII", len(keys), 0x404 if isinstance(v, int) else 0x204, len(raw), len(raw), len(values))
        keys += k.encode() + b"\0"
        values += raw
    at = 20 + len(rows)
    return b"\0PSF" + struct.pack("<IIII", 0x101, at, at + len(keys), len(kv)) + rows + keys + values


def superblock(version, mode, seed=bytes(16), magic=0x01332A0B):
    b = bytearray(0x10000)
    struct.pack_into("<QQ", b, 0, version, magic)
    struct.pack_into("<H", b, 0x1C, mode)
    b[0x370:0x380] = seed
    return bytes(b)


def container(kind, content_type, entries, image, image_size, size, room=0x4000):
    """A header, the entry table at 0x2000, the entries after it. entries: (id, flags, data)."""
    b = bytearray(room)
    b[:4] = b"\x7fCNT"
    struct.pack_into(">I", b, 4, kind)
    struct.pack_into(">IHHI", b, 0x10, len(entries), 0, len(entries), 0x2000)
    struct.pack_into(">QQ", b, 0x20, 0x2000, room - 0x2000)
    b[0x40:0x64] = CONTENT_ID.encode()
    struct.pack_into(">I", b, 0x74, content_type)
    struct.pack_into(">QQ", b, 0x410, image, image_size)
    struct.pack_into(">Q", b, 0x430, size)
    at = 0x2000 + 32 * len(entries)
    for i, (ident, flags, data) in enumerate(entries):
        struct.pack_into(">6I", b, 0x2000 + 32 * i, ident, 0, flags, 0, at, len(data))
        b[at:at + len(data)] = data
        at += len(data) + -len(data) % 16
    assert at <= room and len(b) == room
    return b


def ps4(category="gd", mode=0x9, magic=0x01332A0B, seed=bytes(16), **more):
    p = sfo(CATEGORY=category, TITLE=SECRET_NAME, TITLE_ID=SECRET_ID, VERSION="01.00", APP_TYPE=1, **more)
    c = container(1, 0x1A, [(0x20, 1 << 31, bytes(32)), (0x1000, 0, p), (0x1200, 0, ICON)], 0x4000, 0x10000, 0x14000)
    return c + superblock(1, mode, seed, magic)


def ps5(content_type=0x20, store=0, mode=0xD, seed=b"PPRPLAIN-NOAUTH!", name=SECRET_NAME):
    j = json.dumps({"titleId": SECRET_ID, "contentVersion": "01.002.003",
                    "localizedParameters": {"defaultLanguage": "en-GB", "en-GB": {"titleName": name}}}).encode()
    first = bytearray(0x10000)
    first[:8] = b"\x7fFIH\0" + bytes([store]) + b"\3\0"
    struct.pack_into("<QQQQ", first, 0x10, 0x10000, 0x10000, 0x10000, 0x10000)
    struct.pack_into("<Q", first, 0x58, 0x20000)
    c = container(0x20001, content_type, [(0x401, 1 << 31, bytes(32)), (0x1200, 0, ICON), (0x2000, 0, j)],
                  0x10000, 0x10000, 0x24000)
    return first + superblock(2, mode, seed) + c + b"tail"


def exfat():
    b = bytearray(512 * 4)
    b[:11] = b"\xeb\x76\x90EXFAT   "
    struct.pack_into("<Q", b, 72, 4)
    b[108] = 9
    b[510:512] = b"\x55\xaa"
    return b


def put(b, at, fmt, *v):
    struct.pack_into(fmt, b, at, *v)
    return b


def load(source):
    m = types.ModuleType("pkgread")
    m.__file__ = READER
    exec(compile(source, READER, "exec"), m.__dict__)
    return m


def checks(m):
    """name -> passed."""
    res = {}

    def row(b, name="x.pkg"):
        return m.read_package(io.BytesIO(bytes(b)), len(b), name)

    def is_(what, b, verdict, why="", name="x.pkg", **fields):
        try:
            r = row(b, name)
            res[what] = r["verdict"] == verdict and why in r["why"] and all(r[k] == v for k, v in fields.items())
            if not res[what]:
                print("      got", r["verdict"], "|", r["why"], "|", {k: r[k] for k in fields})
        except Exception as e:  # the reader must answer with a verdict, never fall over
            res[what] = False
            print("      raised", type(e).__name__)

    # the good ones
    is_("PS4 base, clear image", ps4(), "ready", platform="PS4", kind="base", version="01.00", icon="512x256", image="clear")
    is_("PS4 base, encrypted image", ps4(mode=0xD), "encrypted-image", "is encrypted", kind="base", image="encrypted")
    is_("PS4 image without a superblock", ps4(magic=0), "encrypted-image", "store package, or damaged", image="unreadable")
    is_("PS4 update, its own version", ps4("gp", APP_VER="01.32"), "update-not-supported", kind="update", version="01.32")
    is_("PS4 add-on", ps4("ac"), "add-on-not-supported", kind="add-on")
    is_("PS4 unknown category", ps4("zz"), "unknown-format", "a kind of package", kind="unknown")
    is_("PS5 application, marked clear", ps5(), "ready", platform="PS5", kind="base", version="01.002.003",
        icon="512x256", image="clear")
    is_("PS5 application, encrypted image", ps5(seed=b"0123456789abcdef"), "encrypted-image", image="encrypted")
    is_("PS5 add-on", ps5(0x21), "add-on-not-supported", kind="add-on")
    is_("PS5 update, by its flag", put(ps5(), 0x20078, ">I", 0x4A420000), "update-not-supported", kind="update")
    lih = put(bytearray(b"\x7fLIH" + bytes(0x1000)), 0x18, "<Q", 0x1004)
    is_("PS5 update of changed blocks", lih, "update-not-supported", platform="PS5", kind="update")
    is_("PS5 update of changed blocks, cut", lih[:-1], "damaged", "smaller than its package")
    is_("PS5 store package", ps5(store=0x80), "encrypted-store", platform="PS5", kind="base")
    is_("PS5 store package, damaged too", put(ps5(store=0x80), 0x20000, ">I", 0), "encrypted-store")
    is_("exFAT image", exfat(), "contents-not-read", kind="disk image")
    names = [row(b)["private"] for b in (ps4(), ps5())]
    res["names and content ids are read"] = all(
        (p["name"], p["title_id"], p["content_id"]) == (SECRET_NAME, SECRET_ID, CONTENT_ID) for p in names)

    # the refused ones, each for its own reason
    is_("wrong magic", put(ps4(), 0, ">I", 0x7F434E55), "unknown-format", "wrong magic")
    is_("wrong magic of the PS5 container", put(ps5(), 0x20000, ">I", 0), "damaged", "container has the wrong magic")
    is_("cut table", put(ps4(), 0x18, ">I", 0x4000 - 64), "damaged", "entry table is cut")
    is_("cut table, PS5", put(ps5(), 0x20018, ">I", 0x4000 - 64), "damaged", "entry table is cut")
    is_("entry past the end", put(ps4(), 0x2000 + 32 + 0x10, ">I", 0x3FF8), "damaged", "entry 0x1000 ends after")
    is_("entry past the end, PS5", put(ps5(), 0x22000 + 64 + 0x10, ">I", 0x3FF8), "damaged", "entry 0x2000 ends after")
    is_("a container type nobody names", put(ps4(), 4, ">I", 0xDEAD), "unknown-format", "container type 0xdead")
    is_("a container type nobody names, PS5", put(ps5(), 0x20004, ">I", 1), "unknown-format", "container type 0x1 ")
    is_("PS5 image of no size", put(put(ps5(), 0x18, "<Q", 0), 0x20418, ">Q", 0), "damaged", "outside the image")
    is_("PS4 image of no size", put(ps4(), 0x418, ">Q", 0), "damaged", "outside the image")
    is_("PS5 superblock outside the image", put(ps5(), 0x20, "<Q", 0x22000), "damaged", "outside the image")
    is_("PS5 image's place told twice, differently", put(ps5(), 0x10, "<Q", 0x8000), "damaged", "disagree")
    is_("PS5 image's size told twice, differently", put(ps5(), 0x18, "<Q", 0x8000), "damaged", "place or size")
    is_("PS5 image over the first block", put(put(put(ps5(), 0x10, "<Q", 0), 0x20, "<Q", 0), 0x20410, ">Q", 0), "damaged", "image is at 0x0")
    is_("PS5 image too far", put(put(put(ps5(), 0x10, "<Q", 0x20000), 0x20, "<Q", 0x20000), 0x20410, ">Q", 0x20000),
        "damaged", "image is at 0x20000")
    is_("PS5 image into the container", put(put(ps5(), 0x18, "<Q", 0x11000), 0x20418, ">Q", 0x11000), "damaged", "does not end before")
    is_("an image version nobody names", put(ps5(), 0x10000, "<Q", 99), "unknown-format", "image version 99")
    is_("a later part of a split package", bytes(64), "incomplete-split", name="x_1.pkg")
    is_("PS4 image inside the entries", put(ps4(), 0x410, ">Q", 0x2000), "damaged", "inside the entries")
    is_("the PS5's clear mark on a PS4 image", ps4(mode=0xD, seed=b"PPRPLAIN-NOAUTH!"), "encrypted-image")
    # 50 rows that all name the same 900 bytes
    rows = struct.pack("<HHIII", 0, 0x204, 900, 900, 0) * 50
    try:
        m.parse_sfo(b"\0PSF" + struct.pack("<IIII", 0x101, 820, 822, 50) + rows + b"K\0" + bytes(900))
        res["overlapping param.sfo rows"] = False
    except m.Refused as e:
        res["overlapping param.sfo rows"] = "overlap" in e.why
    res["a long param.sfo is read"] = len(m.parse_sfo(sfo(CATEGORY="gd", TITLE="x" * 900))["TITLE"]) == 900
    is_("two entry counts", put(ps4(), 0x16, ">H", 9), "damaged", "counts differ")
    is_("the same entry twice", put(ps4(), 0x2000, ">I", 0x1000), "damaged", "is there twice")
    is_("cut file", ps4()[:-1], "damaged", "smaller than its package")
    is_("cut file named as a part", ps4()[:-1], "incomplete-split", name="x_0.pkg")
    is_("PS5 container alone", ps5()[0x20000:], "incomplete-split")
    is_("PS5 first part alone", ps5()[:0x20000], "incomplete-split", name="x_0.pkg")
    is_("cut header", ps4()[:0x800], "damaged", "header ends after")
    is_("empty file", b"", "unknown-format", "too small")
    is_("a value of byte 5 nobody names", ps5(store=0x40), "unknown-format", "byte 5")
    is_("icon that is not a PNG", put(ps4(), 0x2000 + 64 + 0x10, ">I", 0x2000), "damaged", "not a PNG")
    is_("cut exFAT image", exfat()[:-1], "damaged", "smaller than its exFAT volume")

    # every single byte of the headers and the metadata, broken: a verdict each time, never an exception,
    # and never another kind of package called ready
    broken = wrong = 0
    for good in (ps4(), ps5()):
        start = good.index(b"\x7fCNT")
        spots = [*range(0x100), *range(start, start + 0x480), *range(start + 0x2000, start + 0x2300)]
        was = row(good)
        for at in spots:
            b = bytearray(good)
            b[at] ^= 0xFF
            try:
                r = row(b)
                wrong += r["verdict"] == "ready" and any(r[k] != was[k] for k in ("platform", "kind", "image"))
            except Exception:
                broken += 1
    res["one broken byte never makes it fall over"] = broken == 0
    res["one broken byte never turns it into another ready package"] = wrong == 0

    # what is printed, and where the names may go
    with tempfile.TemporaryDirectory() as tmp:
        private = os.path.join(tmp, "private")
        inp = os.path.join(tmp, SECRET_ID)
        os.makedirs(private)
        os.makedirs(inp)
        for n, b in ((SECRET_ID + ".pkg", ps4()), (SECRET_ID + "-5.pkg", ps5()),
                     (SECRET_ID + "-v.pkg", ps4(APP_VER=SECRET_ID))):
            with open(os.path.join(inp, n), "wb") as o:
                o.write(b)

        def run(*args):
            out = io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
                rc = m.main(list(args), private=private)
            return rc, out.getvalue()

        rc, out = run(inp)
        res["the rows name no title, id or file"] = (rc == 0 and out.count("ready") == 3 and "TEST" not in out
                                                     and SECRET_NAME not in out)
        odd = os.path.join(tmp, "odd.pkg")
        with open(odd, "wb") as o:
            o.write(ps5(name="\ud800"))
        try:
            res["--details takes a name that is not valid text"] = run(odd, "--details", os.path.join(private, "o"))[0] == 0
        except UnicodeError:
            res["--details takes a name that is not valid text"] = False
        gone = os.path.join(inp, SECRET_ID + "-gone.pkg")
        rc, out = run(gone)
        res["a missing file: its error names no file"] = rc == 1 and "ENOENT" in out and "TEST" not in out
        outside = os.path.join(tmp, "elsewhere")
        rc, _ = run(inp, "--details", outside)
        res["--details outside private/ is refused"] = rc == 2 and not os.path.exists(outside)
        d = os.path.join(private, "d")
        rc, out = run(inp, "--details", d)
        with contextlib.suppress(OSError, ValueError):
            with open(os.path.join(d, "1.json"), encoding="utf-8") as f:
                one = json.load(f)
            with open(os.path.join(d, "1-icon.png"), "rb") as f:
                icon = f.read()
            res["--details inside private/ writes name and icon"] = (
                rc == 0 and "TEST" not in out and one["private"]["name"] == SECRET_NAME and icon == ICON)
        res.setdefault("--details inside private/ writes name and icon", False)
    return res


# the rule removed (text -> text), and the check that must see it
MUTANTS = [
    ('raise Refused("unknown-format", "wrong magic: not a package")', 'read_ps4(src, Container(src, 0), base_name, row)',
     "wrong magic"),
    ("if table < body or table + 32 * count > end:", "if False:", "cut table"),
    ("if c.type != TYPE_PS4:", "if False:", "a container type nobody names"),
    ("if not c.image <= superblock <= c.image + c.image_size - 0x380:", "if False:", "PS5 superblock outside the image"),
    (" and c.flags & PATCH_FLAGS", " and False", "PS5 update, by its flag"),
    ("if (image, image_size) != (c.image, c.image_size):", "if False:", "PS5 image's size told twice, differently"),
    ("if image + image_size > at:", "if False:", "PS5 image into the container"),
    ("if image != IMAGE_PS5:", "if False:", "PS5 image over the first block"),
    ("if version != PFS_VERSION[platform]:", "if False:", "an image version nobody names"),
    ("if room < 0:", "if False:", "overlapping param.sfo rows"),
    ("if at + size > end:", "if False:", "entry past the end"),
    (' or platform == "PS5" and b[0x370:0x380] == PLAIN_SEED', "", "PS5 application, marked clear"),
    ('if row["store"]:', "if False:", "PS5 store package"),
    ("if not inside(a.details, private):", "if False:", "--details outside private/ is refused"),
    ('version = row["version"] if re.fullmatch(r"[0-9.]{1,10}", row["version"] or "") else "-"',
     'version = row["version"] or "-"', "the rows name no title, id or file"),
]


def main():
    with open(READER, encoding="utf-8") as f:
        source = f.read()
    if sys.argv[1:] == ["--control"]:
        ok = True
        for old, new, name in MUTANTS:
            assert source.count(old) == 1, "the rule's text moved: " + old
            with contextlib.redirect_stdout(io.StringIO()):
                seen = not checks(load(source.replace(old, new)))[name]
            ok &= seen
            print("%s  without its rule, '%s' %s" % ("PASS" if seen else "FAIL", name, "fails" if seen else "still passes"))
        return 0 if ok else 1
    if sys.argv[1:]:
        print(__doc__)
        return 2
    res = checks(load(source))
    for name, passed in res.items():
        print("%s  %s" % ("PASS" if passed else "FAIL", name))
    print("pkgread_test: %d of %d checks pass" % (sum(res.values()), len(res)))
    return 0 if all(res.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
