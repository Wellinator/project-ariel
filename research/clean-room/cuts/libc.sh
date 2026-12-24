#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Clean-room cut for research/clean-room/libc.md (libSceLibcInternal: libc_core.c, libc_internal.c,
# libc_stdio.c). Run from the repository root, once, without opening this file. Line numbers are
# against main at 2026-12-21. Private helpers and tables are cut by line range, so the
# markers left in the files carry no old helper name; title-visible functions are cut by name.
# The tool's own output is kept out of sight: only a count per file is printed. On a failure
# nothing is changed in that file; stop and hand the failure to the spec writer, do not look into
# the file.
set -euo pipefail
SPEC=research/clean-room/libc.md

cut() {
	local file=$1
	shift
	local out
	if ! out=$(python -I tools/clean_room_cut.py "$file" "$@" --spec "$SPEC" 2>&1); then
		echo "libc cut: FAILED on $file (nothing changed there); give this to the spec writer" >&2
		exit 1
	fi
	echo "libc cut: $file: $(printf '%s\n' "$out" | grep -c 'lines removed') items removed"
}

cut system/libs/libc_core.c \
	lines:421-441 sceLibcMspaceCreate sceLibcMspaceDestroy lines:499-523 \
	sceLibcMspaceMalloc sceLibcMspaceFree sceLibcMspaceCalloc sceLibcMspaceRealloc \
	sceLibcMspacePosixMemalign sceLibcMspaceMallocUsableSize ariel_heap_stats \
	lines:669-673 ariel_rand ariel_srand \
	ariel_strncasecmp ariel_strlcpy ariel_strlcat \
	lines:750-817 ariel_mbrtowc ariel_mbtowc \
	lines:891-894 ariel_lldiv \
	lines:905-972 \
	ariel_isalnum ariel_isalpha ariel_iscntrl ariel_islower ariel_isprint ariel_ispunct ariel_isspace \
	ariel_isupper ariel_isxdigit ariel_tolower ariel_toupper \
	lines:997-1041 lines:1043-1086 \
	ariel_iswalnum ariel_iswalpha ariel_iswblank ariel_iswcntrl ariel_iswdigit ariel_iswgraph \
	ariel_iswlower ariel_iswprint ariel_iswpunct ariel_iswspace ariel_iswupper ariel_iswxdigit \
	ariel_iswctype ariel_wctype ariel_towlower ariel_towupper ariel_btowc ariel_wctob \
	lines:1154-1183 ariel_localeconv \
	ariel_strcoll ariel_strxfrm ariel_wcscmp ariel_wcsxfrm \
	ariel_mbrlen ariel_mbsrtowcs ariel_wcstombs

cut system/libs/libc_internal.c \
	lines:180-196 ariel_basename \
	lines:587-903

cut system/libs/libc_stdio.c \
	lines:863-926 ariel_strerror ariel_strerror_r
