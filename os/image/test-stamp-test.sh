#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The controls of os/image/test-stamp.sh (the skip of `os/build.sh test`) on a scratch git worktree
# shaped like the repository's inputs, in a temporary folder (os/build.sh selftest, 22). No build
# volume, no QEMU. The base: an image built from the scratch tree and passed is skipped; each
# control changes one thing, and the skip must not happen (or, for a file the test does not
# exercise, must still happen). ARIEL_TEST_STAMP points at another copy of the script (a mutation).
set -uo pipefail

ts="${ARIEL_TEST_STAMP:-$(dirname "$0")/test-stamp.sh}"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
bad=0; n=0
ok()   { n=$((n+1)); echo "PASS test-stamp: $1"; }
fail() { n=$((n+1)); bad=$((bad+1)); echo "FAIL test-stamp: $1"; }

builder=sha256:aaaa

r="$t/tree"
mkdir -p "$r"
git -C "$r" init -q && git -C "$r" config core.autocrlf false
for f in os/init/init.c os/image/qemu-test.sh os/br2-external/configs/arielos_defconfig \
         os/br2-external/patches/linux/0001-a.patch os/kernel/arielos.fragment \
         os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/bringup \
         sdk/src/pm4.c shell/launcher/launcher.c tests/graphics/Makefile tests/perf/alu.c \
         tests/compute/wgp.c tools/fontc/fontc.c tools/asb_pack.py tools/texc/tex_pattern.h \
         system/libs/frame_ring.h system/libs/pad_control.c system/libs/nid_table.c \
         system/libs/font_files.c system/loader/option_file.c system/title-options/T.json \
         system/Makefile tools/ariel.py docs/WORKFLOW.md os/README/build.md sdk/PROPOSAL-x.md; do
    mkdir -p "$r/$(dirname "$f")"; echo "$f" > "$r/$f"
done
printf 'PAD_CTL_SRC := ../system/libs/pad_control.c\n' > "$r/shell/Makefile"
printf 'out/\n*.o\n' > "$r/.gitignore"
git -C "$r" add -A && git -C "$r" -c user.name=t -c user.email=t@t commit -qm base

cur()    { bash "$ts" inputs "$r" "${1:-$builder}"; }
built="$(cur)"
stamp="$(bash "$ts" stamp "$built")"
decision() { bash "$ts" decide "$stamp" "$(cur "${1:-$builder}")" "$built" | cut -d: -f1; }

[ "$(cur)" = "$built" ] && ok "the inputs' hash is stable" || fail "the inputs' hash changed with nothing changed"
[ "$(decision)" = skip ] && ok "the image built from this tree and passed: skip" || fail "the base was not skipped"

# Controls: one input changed, the skip must not happen. Each restores the file after.
for f in os/init/init.c os/image/qemu-test.sh os/br2-external/configs/arielos_defconfig \
         os/br2-external/patches/linux/0001-a.patch os/kernel/arielos.fragment \
         os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/bringup \
         sdk/src/pm4.c shell/launcher/launcher.c tests/graphics/Makefile tests/perf/alu.c \
         tests/compute/wgp.c tools/fontc/fontc.c tools/asb_pack.py tools/texc/tex_pattern.h \
         system/libs/frame_ring.h system/libs/pad_control.c \
         system/libs/font_files.c system/loader/option_file.c system/title-options/T.json; do
    cp "$r/$f" "$t/keep"; echo changed >> "$r/$f"
    [ "$(decision)" = run ] && ok "control: $f changed: run" || fail "control: $f changed, still skipped"
    cp "$t/keep" "$r/$f"
done
[ "$(decision)" = skip ] && ok "every input restored: skip again" || fail "the restored tree was not skipped"

# Files the test does not exercise: still skipped.
for f in system/libs/nid_table.c system/Makefile tools/ariel.py docs/WORKFLOW.md os/README/build.md sdk/PROPOSAL-x.md; do
    cp "$r/$f" "$t/keep"; echo changed >> "$r/$f"
    [ "$(decision)" = skip ] && ok "$f changed (not exercised): skip" || fail "$f (not exercised) forced a run"
    cp "$t/keep" "$r/$f"
done
mkdir -p "$r/shell/out"; echo x > "$r/shell/out/junk"; echo x > "$r/shell/a.o"
[ "$(decision)" = skip ] && ok "files git ignores (out/, *.o) under shell/: skip" || fail "an ignored file forced a run"
rm -rf "$r/shell/out" "$r/shell/a.o"

# Controls: a new untracked input, a deleted tracked input, the builder image, the image, the records.
echo new > "$r/os/init/new.c"
[ "$(decision)" = run ] && ok "control: an untracked new file in os/init: run" || fail "control: an untracked input file was skipped"
rm "$r/os/init/new.c"
mv "$r/sdk/src/pm4.c" "$t/keep"
[ "$(decision)" = run ] && ok "control: a tracked input deleted from the worktree: run" || fail "control: a deleted input was skipped"
mv "$t/keep" "$r/sdk/src/pm4.c"
[ "$(decision sha256:bbbb)" = run ] && ok "control: another builder image: run" || fail "control: another builder image was skipped"
d="$(bash "$ts" decide "" "$(cur)" "$built" | cut -d: -f1)"
[ "$d" = run ] && ok "control: no PASS stamp: run" || fail "control: no stamp was skipped"
d="$(bash "$ts" decide "$stamp" "$(cur)" "" | cut -d: -f1)"
[ "$d" = run ] && ok "control: an image with no inputs record (old or failed build): run" || fail "control: an image with no record was skipped"
[ -z "$(bash "$ts" stamp "")" ] && ok "control: no inputs record, no stamp written" || fail "control: a stamp was written without an inputs record"
echo changed >> "$r/shell/launcher/launcher.c"
d="$(bash "$ts" decide "$stamp" "$(cur)" "$(cur)" | cut -d: -f1)"
[ "$d" = run ] && ok "control: an image rebuilt from a changed tree, the stamp of the old one: run" || fail "control: a rebuilt image with the old stamp was skipped"
git -C "$r" checkout -q -- shell/launcher/launcher.c

# Mutation: a copy of the script whose list misses os/ must skip an os/init change (the control
# above sees the list).
sed "s#printf '%s\\\\n' os #printf '%s\\\\n' #" "$ts" > "$t/mut.sh"
if grep -q "printf '%s\\\\n' ':(exclude)os/README'" "$t/mut.sh"; then
    built_m="$(bash "$t/mut.sh" inputs "$r" "$builder")"; echo changed >> "$r/os/init/init.c"
    d="$(bash "$t/mut.sh" decide "$built_m" "$(bash "$t/mut.sh" inputs "$r" "$builder")" "$built_m" | cut -d: -f1)"
    [ "$d" = skip ] && ok "control: the script with os/ cut from its list skips an os/init change (the list is what the controls test)" \
        || fail "control: the mutated script did not skip"
    git -C "$r" checkout -q -- os/init/init.c
else fail "control: the mutation did not apply (the list's first line changed?)"; fi

echo "test-stamp-test: $n checks, $bad failure(s)"
[ "$bad" -eq 0 ]
