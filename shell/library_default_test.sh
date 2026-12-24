#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - the launcher's default library (sdk/PROPOSAL-storage-layout.md, option 3A):
# with no --games, ariel_launcher lists the titles of <root>/user/app, <root> by the runtime's rule
# (system/libs/root_rule.h). Run from the repository root after `make -C shell` (shell/Makefile check).
# Each case reads the launcher's own "[library] N titles from DIR" line of a --dump (no device); the
# last cases its "[appdb]" lines and the app.db / appinfo.db it writes (python3's sqlite3 reads them).
# Synthetic titles only: an empty eboot.bin and a param.json with a name, no cover.
set -u
cd "$(dirname "$0")/.."
L=./shell/ariel_launcher
t="$(mktemp -d)"
trap 'rm -rf "$t"' EXIT
bad=0
title() { # root folder name
	mkdir -p "$1/user/app/$2/sce_sys"
	: > "$1/user/app/$2/eboot.bin"
	printf '{"titleId":"%s","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"%s"}}}\n' \
		"$2" "$3" > "$1/user/app/$2/sce_sys/param.json"
}
title "$t/root" TEST00001 "Test One"
title "$t/root" TEST00002 "Test Two"
mkdir -p "$t/root/user/app/NOTATITLE"                  # no eboot.bin: skipped
mkdir -p "$t/empty/user/app" "$t/home"
printf 'Triangle | ./tests/graphics/tri_kms --seconds 30\n' > "$t/nogame.conf"

# case name, expected "[library]" summary (a fixed string), then the command's environment and arguments
check() {
	local name="$1" want="$2"
	shift 2
	local out
	out="$(env "$@" --dump "$t/out.ppm" 2>&1)"
	local rc=$?
	if [ $rc -eq 0 ] && grep -qF -- "$want" <<<"$out"; then
		echo "PASS $name"
	else
		echo "FAIL $name (exit $rc; wanted: $want)"
		grep -F '[library]' <<<"$out" | sed 's/^/    /'
		bad=$((bad + 1))
	fi
}

check "no argument: <ARIEL_ROOT>/user/app" "[library] 2 titles from $t/root/user/app, 2 from shell/titles.conf" \
	ARIEL_ROOT="$t/root" $L
check "no ARIEL_ROOT: <HOME>/ariel-lab/root/user/app" "[library] 0 titles from $t/home/ariel-lab/root/user/app" \
	-u ARIEL_ROOT HOME="$t/home" $L
mkdir -p "$t/home/ariel-lab"
ln -s "$t/root" "$t/home/ariel-lab/root"
check "no ARIEL_ROOT, titles in the home's root" "[library] 2 titles from $t/home/ariel-lab/root/user/app" \
	-u ARIEL_ROOT HOME="$t/home" $L
check "a trailing '/' in ARIEL_ROOT" "[library] 2 titles from $t/root/user/app," \
	ARIEL_ROOT="$t/root/" $L
check "a relative ARIEL_ROOT is ignored" "[library] 2 titles from $t/home/ariel-lab/root/user/app" \
	ARIEL_ROOT=relative/root HOME="$t/home" $L
# controls: the same populated root must not be listed when the default is overridden or empty
check "control: an empty root lists none" "[library] 0 titles from $t/empty/user/app" \
	ARIEL_ROOT="$t/empty" $L
check "control: --no-games lists none" "[library] 0 titles from (--no-games), 2 from shell/titles.conf" \
	ARIEL_ROOT="$t/root" $L --no-games
check "--games wins over the default" "[library] 0 titles from $t/empty/user/app" \
	ARIEL_ROOT="$t/root" $L --games "$t/empty/user/app"
check "default without a \"game =\" line: printed, none listed" \
	"[library] 2 titles in $t/root/user/app not listed: no \"game = <command>\" line" \
	ARIEL_ROOT="$t/root" $L --titles "$t/nogame.conf"
# an explicit --games without a "game =" line stays an error
if env ARIEL_ROOT="$t/root" $L --titles "$t/nogame.conf" --games "$t/root/user/app" --dump "$t/out.ppm" >/dev/null 2>&1; then
	echo "FAIL --games without a \"game =\" line must fail"; bad=$((bad + 1))
else
	echo "PASS --games without a \"game =\" line fails"
fi
if env $L --games "$t/root/user/app" --no-games --dump "$t/out.ppm" >/dev/null 2>&1; then
	echo "FAIL --games with --no-games must fail"; bad=$((bad + 1))
else
	echo "PASS --games with --no-games fails"
fi

# The record of plays in the PS5's app.db (launcher/appdb.h, sdk/PROPOSAL-appdb.md step 2): the default library
# opens or makes <root>/system_data/priv/mms/app.db and appinfo.db (Amendment 1, A2: the console's tables, 60 and 88
# columns with the key titleId; the user's table named by ten decimal digits, A1), imports the text record of before
# (ariel-played) once as a start and an end (A8) and renames it, and writes the library's titles (4A, A6's values).
# A title's start and end are not reached here: no title runs in a --dump (no device), and no hook ends one;
# appdb_test covers appdb_start, appdb_end and the Home row's order.
ok() { # case name, then a command that must succeed
	local name="$1"
	shift
	if "$@"; then
		echo "PASS $name"
	else
		echo "FAIL $name"
		bad=$((bad + 1))
	fi
}
has() { grep -qF -- "$2" <<<"$1"; }
# The files' schema and rows as A2, 4A and A6 make them: app.db and appinfo.db, the expected last plays (a JSON object:
# title id -> the imported entry's date, in lastAccessTime, lastPlayedDateOnConsole and lastPlayedDate, its
# lastAccessIndex 1; a title not in it: all NULL)
appdb_rows() {
	python3 -I -c '
import json, sqlite3, sys
a, i = sqlite3.connect(sys.argv[1]), sqlite3.connect(sys.argv[2])
cols = lambda c, t: [r[1] for r in c.execute("PRAGMA table_info(\"%s\")" % t)]
U = "tbl_iconinfo_0268435456"
# table -> its column count, its first and last columns, columns that must be there, its key (the whole listing,
# column by column, is the check of appdb_test)
want = {"tbl_contentinfo": (60, "titleId", "AppInfoJson", ["titleName", "localConceptId", "installStatus",
                                                           "dispLocation", "viewCategory", "lastAccessIndex"]),
        U: (88, "titleId", "emsDeletedFlag", ["titleName", "localConceptId", "lastAccessTime", "lastAccessIndex",
                                              "lastPlayedDate", "lastPlayedDateOnConsole", "playedTimeOnConsole",
                                              "installStatus", "dispLocation", "visible"])}
bad = []
names = sorted(r[0] for r in a.execute("SELECT name FROM sqlite_master WHERE type = ?", ("table",)))
if names != sorted(want):
    bad.append("app.db holds %s" % names)
if [r[0] for r in a.execute("SELECT count(*) FROM sqlite_master WHERE type != ? AND sql IS NOT NULL", ("table",))] != [0]:
    bad.append("app.db holds an index or trigger of its own")
for t, (n, first, last, some) in want.items():
    if t not in names:
        continue
    c = cols(a, t)
    if len(c) != n or c[0] != first or c[-1] != last or [x for x in some if x not in c]:
        bad.append("%s columns %s" % (t, c))
    if [r[1] for r in a.execute("PRAGMA table_info(\"%s\")" % t) if r[5]] != ["titleId"]:
        bad.append("%s: its key is not titleId" % t)
if [r[0] for r in i.execute("SELECT name FROM sqlite_master")] != ["tbl_appinfo"] or \
   cols(i, "tbl_appinfo") != ["titleId", "metaDataId", "key", "val"]:
    bad.append("appinfo.db not 3A")
if not bad:
    c = sorted(a.execute("SELECT titleId, titleName, AppInfoJson, localConceptId, installStatus, dispLocation, "
                         "viewCategory, contentId FROM tbl_contentinfo"))
    if c != [(k, n, "{\"TITLE\":\"%s\"}" % n, "cid:local:" + k, 0, 138, "game", None)
             for k, n in (("TEST00001", "Test One"), ("TEST00002", "Test Two"))]:
        bad.append("tbl_contentinfo %s" % c)
    u = sorted(a.execute("SELECT titleId, titleName, visible, localConceptId, installStatus, dispLocation, "
                         "lastAccessIndex, lastAccessTime, lastPlayedDateOnConsole, lastPlayedDate, "
                         "playedTimeOnConsole FROM " + U))
    last = json.loads(sys.argv[3])
    w = [(k, n, 1, "cid:local:" + k, 2, 138, 1 if k in last else None, last.get(k), last.get(k), last.get(k), None)
         for k, n in (("TEST00001", "Test One"), ("TEST00002", "Test Two"))]
    if u != w:
        bad.append("%s %s" % (U, u))
    p = sorted(i.execute("SELECT titleId, key, val FROM tbl_appinfo"))
    if p != [("TEST00001", "TITLE", "Test One"), ("TEST00002", "TITLE", "Test Two")]:
        bad.append("tbl_appinfo %s" % p)
for b in bad:
    print("    " + b)
sys.exit(1 if bad else 0)
' "$@"
}
mms="$t/rec/system_data/priv/mms"
title "$t/rec" TEST00001 "Test One"
title "$t/rec" TEST00002 "Test Two"
mkdir -p "$mms"
# the text record of before: TEST00002 ended at 1765000000 (2025-12-06 05:46:40 UTC), then a titles.conf line
printf '1765000000 TEST00002\n1765000100 conf:Triangle\n' > "$mms/ariel-played"
last='{"TEST00002": "2025-12-06 05:46:40.000"}'
out="$(env ARIEL_ROOT="$t/rec" $L --dump "$t/out.ppm" 2>&1)"
rc=$?
grep -F '[appdb]' <<<"$out" | sed 's/^/    /'
ok "app.db: the launcher's run ends well (exit $rc)" [ $rc -eq 0 ]
ok "app.db: made with its 3 tables, the user's order by lastAccessIndex, its last play in the two date columns" has "$out" \
	"[appdb] $mms/app.db: app.db made, appinfo.db made, 3 tables made; tbl_iconinfo_0268435456: the order by lastAccessIndex, the last play in lastPlayedDateOnConsole, lastPlayedDate"
ok "app.db: the record of before imported (1 title, the conf: line dropped)" has "$out" \
	"[appdb] the record of before: $mms/ariel-played: 1 titles imported in its order, 1 conf: entries dropped, 0 malformed lines; renamed .imported"
ok "app.db: the library's rows written (2 titles, titles.conf's lines left out)" has "$out" \
	"[appdb] the library's rows: 2 titles, "
ok "app.db: ariel-played renamed .imported" [ ! -e "$mms/ariel-played" -a -f "$mms/ariel-played.imported" ]
ok "app.db: A2's schema, 4A's rows with A6's values, the imported start and last play" appdb_rows "$mms/app.db" "$mms/appinfo.db" "$last"
out="$(env ARIEL_ROOT="$t/rec" $L --dump "$t/out.ppm" 2>&1)"
ok "app.db: opened again unchanged, nothing to import, no row added" eval \
	'has "$out" "[appdb] $mms/app.db: app.db opened, appinfo.db opened, 0 tables made;" &&
	 has "$out" "[appdb] the record of before: $mms/ariel-played: none" &&
	 has "$out" "[appdb] the library'"'"'s rows: 2 titles, 0 rows added, 0 names set again"'
ok "app.db: the same rows after a second start" appdb_rows "$mms/app.db" "$mms/appinfo.db" "$last"
# controls: the rows' check sees a column a writer added (2A) and a last play that is not there; --no-games and
# --games open, read and write nothing (the record of before left in place)
cp "$mms/app.db" "$t/altered.db"
python3 -I -c 'import sqlite3, sys; sqlite3.connect(sys.argv[1]).execute("ALTER TABLE tbl_iconinfo_0268435456 ADD COLUMN extra TEXT")' \
	"$t/altered.db"
ok "control: a column added to the user's table is seen" eval '! appdb_rows "$t/altered.db" "$mms/appinfo.db" "$last"'
ok "control: a last play not written is seen" eval '! appdb_rows "$mms/app.db" "$mms/appinfo.db" "{}"'
for args in "--no-games" "--games $t/empty/user/app"; do
	mkdir -p "$t/off/system_data/priv/mms"
	printf '1765000000 TEST00002\n' > "$t/off/system_data/priv/mms/ariel-played"
	out="$(env ARIEL_ROOT="$t/off" $L $args --dump "$t/out.ppm" 2>&1)"
	ok "control: $args: no [appdb] line, no app.db, ariel-played kept" eval \
		'! has "$out" "[appdb]" && [ ! -e "$t/off/system_data/priv/mms/app.db" -a -f "$t/off/system_data/priv/mms/ariel-played" ]'
	rm -rf "$t/off"
done
echo "library_default_test: $bad bad"
[ $bad -eq 0 ]
