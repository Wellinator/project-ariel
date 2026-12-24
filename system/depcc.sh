#!/bin/sh
# SPDX-License-Identifier: MIT
# Project Ariel - one compile with its header dependencies recorded (system/depcc.mk).
#   sh depcc.sh <make target> <cc> <args>...
# Runs <cc> <args> with gcc's DEPENDENCIES_OUTPUT="<file> <make target>": each source of the
# command appends its non-system headers (-MMD's list) to <file>, .dep/<make target>/<output>.d.
# -MMD -MF is not used because in a link from several sources gcc keeps only the last source's
# list (gcc 16.2.1 in ariel-dev:f44, seen 2026-12-17: `gcc -MMD -MP -o p a.c b.c` wrote a p.d with b.c's
# headers only); the variable (GCC manual, "Environment Variables") appends: both lists, seen with
# the same gcc.
# After a successful compile, an empty rule for each header (as -MP), so a deleted header does not
# stop make. Each output (a mutant built by the same rule with -D flags too) has its own file.
target=$1
shift
out=a.out
prev=
for a in "$@"; do
	[ "$prev" = -o ] && out=$a
	prev=$a
done
dir=.dep/$target
mkdir -p "$dir" || exit 1
dep=$dir/$(basename "$out").d
rm -f "$dep"
DEPENDENCIES_OUTPUT="$dep $target" "$@"
status=$?
if [ $status -ne 0 ]; then
	rm -f "$dep"
	exit $status
fi
[ -f "$dep" ] || exit 0
sed -e 's/^[^:]*://' -e 's/\\$//' "$dep" | tr ' ' '\n' | grep -v -e '^$' -e '\.c$' | sort -u | sed 's/$/:/' > "$dep.mp" &&
	cat "$dep.mp" >> "$dep" && rm -f "$dep.mp"
