#!/bin/bash
# SPDX-License-Identifier: MIT
# Project Ariel - the check cache's controls (check_cache.mk, check_cache.py), run by
# `make -C system check` (check-cache). A fixture of three groups in a temporary folder, with the
# real check_cache.mk, check_cache.py, depcc.mk and depcc.sh: alpha (serial, runs ./t_alpha, whose
# rule also builds the mutant t_alpha_m1 with -DMUT; the program's first source, alpha_lib.c,
# includes alpha.h, and alpha_m.h under MUT only, none of them listed by hand), beta (runs ./t_beta, whose source opens beta_data.txt)
# and gamma (fails when gamma.txt holds "fail"). Then the prerequisite check on the real Makefile,
# with one prerequisite taken out. Exit 0 ok, 1 a [bad].
here=$(cd "$(dirname "$0")" && pwd)
fx=$(mktemp -d /tmp/check_cache.XXXXXX)
trap 'rm -rf "$fx"' EXIT
cp "$here/check_cache.mk" "$here/check_cache.py" "$here/depcc.mk" "$here/depcc.sh" "$fx/"
bad=0
fail() { echo "[bad] check cache: $*"; bad=$((bad + 1)); }

cat > "$fx/Makefile" <<'EOF'
MAKEFLAGS += --output-sync=target
CHECK_SERIAL := check-alpha
CHECK_PARALLEL := check-beta check-gamma
include check_cache.mk
.NOTPARALLEL: check-serial
check-serial: $(CHECK_SERIAL)
check-build: t_alpha t_beta
DEP_BINS := t_alpha t_beta
include depcc.mk
$(CHECK_SERIAL) $(CHECK_PARALLEL): check-build
.PHONY: check-serial check-build $(CHECK_SERIAL) $(CHECK_PARALLEL) FORCE
FORCE:
t_alpha: alpha_lib.c t_alpha.c
	$(CC) -o $@ alpha_lib.c t_alpha.c
	$(CC) -DMUT -o t_alpha_m1 alpha_lib.c t_alpha.c
t_beta: t_beta.c
	$(CC) -o $@ t_beta.c
.check/alpha.ok:
	@$(check_begin)
	./t_alpha
	@$(check_end)
.check/beta.ok:
	@$(check_begin)
	./t_beta
	@$(check_end)
.check/gamma.ok:
	@$(check_begin)
	@echo "[gamma] ran"; ! grep -q fail gamma.txt
	@$(check_end)
EOF
printf '#include <stdio.h>\nint alpha_lib(void);\nint main(void) { puts("[alpha] ran"); return alpha_lib(); }\n' > "$fx/t_alpha.c"
printf '#include "alpha.h"\n#ifdef MUT\n#include "alpha_m.h"\n#endif\nint alpha_lib(void) { return 0; }\n' > "$fx/alpha_lib.c"
touch "$fx/alpha.h" "$fx/alpha_m.h" "$fx/unrelated.h"
printf '#include <stdio.h>\nint main(void) { FILE *f = fopen("beta_data.txt", "r"); puts("[beta] ran"); return f ? 0 : 1; }\n' > "$fx/t_beta.c"
echo data > "$fx/beta_data.txt"
echo ok > "$fx/gamma.txt"

# runs `make check` in the fixture (its own make, not this one's jobserver nor its CHECK_FORCE); $out
# holds the output
run() {
	out=$(cd "$fx" && env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL -u CHECK_FORCE make --no-print-directory -j4 -k "$@" 2>&1)
	status=$?
}
# want <control> <ran list> <cached> <failed>: the summary's counts and the groups that ran
want() {
	local n_ran=$(echo $2 | wc -w)
	if ! grep -qx "\[check\] 3 groups: ran $n_ran, cached $3, failed $4, not run 0" <<< "$out"; then
		fail "$1: want ran $n_ran ($2), cached $3, failed $4; got:"; echo "$out" | grep '^\[check\]'
	elif [ -n "$2" ] && ! grep -qx "\[check\] ran: $2" <<< "$out"; then
		fail "$1: want the groups that ran to be '$2'; got:"; echo "$out" | grep '^\[check\] ran'
	else
		echo "[check-cache] $1: ran ${2:-none}, cached $3, failed $4, as it must"
	fi
}

run check; want "cold (no stamp)" "alpha beta gamma" 0 0
run check; want "unchanged" "" 3 0
grep -q '^\[cached\] alpha: passed at [0-9-]* [0-9:]*, inputs unchanged$' <<< "$out" || fail "no [cached] line for alpha"
touch "$fx/t_alpha.c"; run check; want "a test's source touched" "alpha" 2 0
touch "$fx/beta_data.txt"; run check; want "a fixture its source opens touched" "beta" 2 0
echo fail > "$fx/gamma.txt"; run check; want "a group made to fail" "" 2 1
[ $status -ne 0 ] || fail "make exited 0 with a failed group"
[ ! -e "$fx/.check/gamma.ok" ] || fail "the failed group kept a stamp"
run check; want "the failed group, inputs unchanged" "" 2 1
echo ok > "$fx/gamma.txt"; run check; want "the failed group fixed" "gamma" 2 0
sed -i 's|^\t\./t_beta$|\t./t_beta --edited|' "$fx/Makefile"; run check; want "a recipe edited" "beta" 2 0

# an input deleted: it leaves the group's input list (.check/recipe/beta.inputs), which is newer
# than the stamp, so beta runs (and fails: its source opens the file); the file back, it runs again
rm "$fx/beta_data.txt"; run check; want "an input deleted" "" 2 1
grep -qx '\[check\] failed: beta' <<< "$out" || fail "an input deleted: beta did not run"
echo data > "$fx/beta_data.txt"; run check; want "the deleted input back" "beta" 2 0

# headers, from the compiler (depcc.mk): one the program's first source includes (with plain -MMD a
# link keeps only the last source's list), one only the -DMUT mutant of the same rule includes,
# one nothing includes; then a header deleted with its include (the empty rules of -MP)
rebuilt() { grep -q 'depcc.sh t_alpha cc -o t_alpha alpha_lib.c' <<< "$out"; }
touch "$fx/alpha.h"; run check; want "a header of the first source touched" "alpha" 2 0
rebuilt || fail "a header of the first source touched: t_alpha was not rebuilt"
touch "$fx/alpha_m.h"; run check; want "a header of the -D mutant touched" "alpha" 2 0
rebuilt || fail "a header of the -D mutant touched: t_alpha was not rebuilt"
touch "$fx/unrelated.h"; run check; want "a header nothing includes touched" "" 3 0
rebuilt && fail "a header nothing includes touched: t_alpha was rebuilt"
sed -i '/alpha_m.h/d; /MUT/d; /endif/d' "$fx/alpha_lib.c"; rm "$fx/alpha_m.h"; run check
want "a header deleted with its include" "alpha" 2 0
[ $status -eq 0 ] || { fail "a header deleted with its include: make failed"; echo "$out" | tail -5; }

# the container's fingerprint (.check/toolchain): written with the compiler's version; a changed
# one (as a new image) reruns every group; unchanged, it is not rewritten (the "unchanged" control)
grep -q '^cc --version: ' "$fx/.check/toolchain" || fail "no compiler version in .check/toolchain"
echo 'an older image' >> "$fx/.check/toolchain"; run check; want "the toolchain fingerprint changed" "alpha beta gamma" 0 0
run check; want "the toolchain fingerprint unchanged" "" 3 0
run check CHECK_FORCE=1; want "CHECK_FORCE=1" "alpha beta gamma" 0 0
run check-alpha
if grep -qx '\[alpha\] ran' <<< "$out" && ! grep -q '^\[cached\]' <<< "$out"; then
	echo "[check-cache] check-alpha named by hand: ran, as it must"
else fail "check-alpha named by hand did not run:"; echo "$out"; fi

# the prerequisite check, on the fixture, then with t_beta taken out of beta's line
if (cd "$fx" && python3 -I -B check_cache.py verify Makefile .check/deps.mk alpha beta gamma > /dev/null); then
	echo "[check-cache] prerequisite check on the fixture: passed"
else fail "the prerequisite check failed on the fixture"; fi
sed -i '/beta.ok:/s/ t_beta\( \|$\)/\1/' "$fx/.check/deps.mk"
if (cd "$fx" && python3 -I -B check_cache.py verify Makefile .check/deps.mk alpha beta gamma | grep -q 't_beta is named in the recipe but not'); then
	echo "[check-cache] control: t_beta taken out of beta's prerequisites, seen"
else fail "control: t_beta taken out of beta's prerequisites was not seen"; fi
# the same control on the real Makefile's prerequisites (test_kmem out of kmem's line)
if [ -f "$here/.check/deps.mk" ]; then
	sed '/kmem.ok:/s/ test_kmem\( \|$\)/\1/' "$here/.check/deps.mk" > "$fx/real_deps.mk"
	if (cd "$here" && python3 -I -B check_cache.py verify Makefile "$fx/real_deps.mk" kmem | grep -q 'test_kmem is named in the recipe but not'); then
		echo "[check-cache] control: test_kmem taken out of the real kmem group's prerequisites, seen"
	else fail "control: test_kmem taken out of the real kmem group's prerequisites was not seen"; fi
	# a path outside this folder is compared whole: ../tools/agc_regdefs.py out of agc's line
	sed '/agc.ok:/s/ \.\.\/tools\/agc_regdefs\.py\( \|$\)/\1/' "$here/.check/deps.mk" > "$fx/real_deps.mk"
	if (cd "$here" && python3 -I -B check_cache.py verify Makefile "$fx/real_deps.mk" agc | grep -q '\.\./tools/agc_regdefs\.py is named in the recipe but not'); then
		echo "[check-cache] control: ../tools/agc_regdefs.py taken out of the real agc group's prerequisites, seen"
	else fail "control: ../tools/agc_regdefs.py taken out of the real agc group's prerequisites was not seen"; fi
else fail "$here/.check/deps.mk is missing (made by make check)"; fi
exit $((bad > 0))
