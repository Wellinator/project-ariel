// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/nid.c: every row of libs/nid_names.tsv (NID, library,
 * name; the names come from Kyty / AnyPS5 tables and hash checks made with tools/ps5scan) must be
 * the NID ariel_nid computes for its name. Names of 40 bytes or more put the 16-byte suffix across
 * SHA-1's 64-byte block boundary (padding in a second block); they are counted apart.
 * Control: each name against the next row's NID must NOT match (the check sees a wrong pair).
 * Run by `make -C system check` from system/. Exit 0 = all rows held and the control failed.
 */
#include <stdio.h>
#include <string.h>

#include "process.h"

struct ariel_process g_ariel;

int main(void)
{
	FILE *f = fopen("libs/nid_names.tsv", "r");
	if (!f) {
		printf("[fail] libs/nid_names.tsv not found (run from system/)\n");
		return 1;
	}
	static char nid[2048][16], name[2048][128];
	int n = 0;
	char line[512];
	while (n < 2048 && fgets(line, sizeof line, f)) {
		char lib[128];
		if (sscanf(line, "%15[^\t]\t%127[^\t]\t%127[^\t\r\n]", nid[n], lib, name[n]) == 3)
			n++;
	}
	fclose(f);
	int bad = 0, two_blocks = 0, control_hits = 0;
	for (int i = 0; i < n; i++) {
		char c[ARIEL_NID_BYTES];
		ariel_nid(name[i], c);
		if (strcmp(c, nid[i])) {
			printf("[bad] %s: computed %s, table %s\n", name[i], c, nid[i]);
			bad++;
		}
		two_blocks += strlen(name[i]) >= 40;
		if (i + 1 < n && strcmp(nid[i], nid[i + 1]) && !strcmp(c, nid[i + 1]))
			control_hits++;
	}
	int control_ok = control_hits == 0 && n > 1;
	printf("[nid] %d rows, %d wrong (%d names of 40+ bytes: two SHA-1 blocks); control %s\n", n, bad,
	       two_blocks, control_ok ? "failed as it must" : "DID NOT FAIL");
	return bad || !control_ok || n < 900;
}
