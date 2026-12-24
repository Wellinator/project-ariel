#!/bin/sh
# SPDX-License-Identifier: MIT
# Project Ariel - power track S7: one case of tests/plans/perf-char.tests with its instruments
# (research/bc250-power-characterization.md sections 5, 6 and data check 7.2).
#
#   sh tests/perf/char_case.sh FDINFO SAMPLER PAIRS NAME SECONDS [--noclk] [--pairs N GAP_MS DELAY_S]
#      -- CMD [ARGS...]
#
# FDINFO, SAMPLER and PAIRS are the three helpers this script runs, named by the case's own command
# line (the plan gives tests/perf/char_fdinfo.sh ./tests/perf/pc_sample ./tests/perf/pm_sample): on
# ArielOS `ariel test` builds and ships only what a case's command names (tools/ariel.py,
# os_build_targets and os_data_files), so nothing here is run from a path of its own
# (tests/perf/char_deploy.py checks both). In order, from the source folder the runner starts the
# case in (ARIEL_TESTS_DIR set):
#   1. sh FDINFO $ARIEL_TESTS_DIR/NAME.fd0 (7.2: every process's engine time before);
#   2. SECONDS > 0: the sampler beside, SAMPLER [--noclk] --period-ms 10 --seconds SECONDS --out
#      $ARIEL_TESTS_DIR/NAME.pcs in the background, then 1 s for its begin IB;
#   3. CMD ARGS; with --pairs, CMD in the background and, DELAY_S seconds later, PAIRS --pairs N
#      --gap-ms GAP_MS --out $ARIEL_TESTS_DIR/NAME.pms beside it, then CMD waited for;
#   4. the sampler: 1 s more, then SIGTERM (pc_sample sends its end IB and exits 0) and waited for;
#   5. sh FDINFO $ARIEL_TESTS_DIR/NAME.fd1, after every process the case started has ended (so none
#      of them is in either snapshot: a client in them is another process).
# Exit: CMD's code if not 0; else 40 + pm_sample --pairs' code if not 0; else 20 + pc_sample's code if
# not 0; else 0. 1 also for a usage error or a snapshot not written.
fdinfo=$1
sampler=$2
pairs=$3
name=$4
secs=$5
[ -n "$fdinfo" ] && [ -n "$sampler" ] && [ -n "$pairs" ] && [ -n "$name" ] && [ -n "$secs" ] ||
	{ echo "char_case: usage: FDINFO SAMPLER PAIRS NAME SECONDS [options] -- CMD" >&2; exit 1; }
shift 5
noclk=""
pn=""
while [ $# -gt 0 ]; do
	case $1 in
	--noclk) noclk=--noclk; shift ;;
	--pairs) [ $# -ge 4 ] || { echo "char_case: --pairs N GAP_MS DELAY_S" >&2; exit 1; }
		pn=$2; pg=$3; pd=$4; shift 4 ;;
	--) shift; break ;;
	*) echo "char_case: unknown option $1" >&2; exit 1 ;;
	esac
done
[ $# -gt 0 ] || { echo "char_case: no command" >&2; exit 1; }
D=${ARIEL_TESTS_DIR:?ARIEL_TESTS_DIR not set}
sh "$fdinfo" "$D/$name.fd0" || exit 1
sp=""
if [ "$secs" -gt 0 ]; then
	"$sampler" $noclk --period-ms 10 --seconds "$secs" --out "$D/$name.pcs" &
	sp=$!
	sleep 1
fi
pr=0
if [ -n "$pn" ]; then
	"$@" &
	cp=$!
	sleep "$pd"
	"$pairs" --pairs "$pn" --gap-ms "$pg" --out "$D/$name.pms"
	pr=$?
	wait $cp
	r=$?
else
	"$@"
	r=$?
fi
s=0
if [ -n "$sp" ]; then
	sleep 1
	kill -TERM "$sp" 2> /dev/null
	wait "$sp"
	s=$?
fi
sh "$fdinfo" "$D/$name.fd1" || exit 1
echo "char_case: $name: command exit $r, pairs exit $pr, sampler exit $s"
[ "$r" -ne 0 ] && exit "$r"
[ "$pr" -ne 0 ] && exit $((40 + pr))
[ "$s" -ne 0 ] && exit $((20 + s))
exit 0
