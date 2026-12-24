#!/bin/sh
# SPDX-License-Identifier: MIT
# Project Ariel - power track S7: one snapshot of every process's DRM engine time
# (research/bc250-power-characterization.md, data check 7.2, "no other GPU client").
#
#   sh tests/perf/char_fdinfo.sh OUT
#
# tests/perf/char_case.sh takes one before a case's command (<case>.fd0) and one after every process
# the case started has ended (<case>.fd1); char_judge.py compares the two on the PC. The method is
# the one that found the Steam session's work (tests/perf/README/workloads.md, "The floor and the
# spikes"): /proc/<pid>/fdinfo/<fd>, the kernel's DRM usage-stats keys (drm-driver, drm-client-id,
# drm-engine-gfx, drm-engine-compute; Documentation/gpu/drm-usage-stats.rst). Nothing is written but
# OUT. One line per item, space separated:
#   P <pid> <comm> ok|unreadable|kthread   a process; unreadable: its fdinfo directory could not be
#                                          listed (no permission); kthread: PF_KTHREAD (0x00200000,
#                                          include/linux/sched.h) in /proc/<pid>/stat field 9, a
#                                          kernel thread holds no file and is not listed further
#   U <pid> <fd>                           one fd whose fdinfo could not be read
#   F <pid> <fd> <driver> <client-id> <gfx-ns> <compute-ns>
#                                          one DRM fd; '-' where its fdinfo has no such key
# A process that ends while it is listed is left out (its directory is gone). The comm has every
# character but [A-Za-z0-9._-] replaced by '_'. Exit 0, or 1 when OUT cannot be written.
out=$1
[ -n "$out" ] || { echo "usage: char_fdinfo.sh OUT" >&2; exit 1; }
{
for d in /proc/[0-9]*; do
	pid=${d#/proc/}
	st=$(cat "$d/stat" 2>/dev/null) || continue
	comm=$(cat "$d/comm" 2>/dev/null | tr -c 'A-Za-z0-9._\n-' '_')
	[ -n "$comm" ] || comm=_
	rest=${st##*) }
	# shellcheck disable=SC2086
	set -- $rest
	flags=${7:-0}
	if [ $((flags & 0x00200000)) -ne 0 ]; then
		echo "P $pid $comm kthread"
		continue
	fi
	if ! ls "$d/fdinfo" > /dev/null 2>&1; then
		[ -d "$d" ] && echo "P $pid $comm unreadable"
		continue
	fi
	echo "P $pid $comm ok"
	for f in "$d"/fdinfo/*; do
		[ -e "$f" ] || continue
		fd=${f##*/}
		if ! [ -r "$f" ]; then
			echo "U $pid $fd"
			continue
		fi
		awk -v p="$pid" -v fd="$fd" '
			$1 == "drm-driver:" { drv = $2 }
			$1 == "drm-client-id:" { cid = $2 }
			$1 == "drm-engine-gfx:" { g = $2 }
			$1 == "drm-engine-compute:" { k = $2 }
			END { if (drv != "") printf "F %s %s %s %s %s %s\n", p, fd, drv,
				(cid == "" ? "-" : cid), (g == "" ? "-" : g), (k == "" ? "-" : k) }' "$f" 2>/dev/null
	done
done
} > "$out" || exit 1
exit 0
