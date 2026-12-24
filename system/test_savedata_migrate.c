// SPDX-License-Identifier: MIT
/* test_savedata_migrate: ariel-savedata-migrate (savedata_migrate.c) on a made-up root holding the
 * pre-clean-room layout: the parameters and blocks of a save move into its sce_sys/param.txt, a memory
 * area into slot<N>/, what the new library already wrote wins, a second run and a dry run change
 * nothing, the old files are kept. Built again with SDM_MUTATION 1..5 (system/Makefile), each a
 * broken rule this test must see. */
#define SDM_NO_MAIN
#include "savedata_migrate.c"

static int g_bad, g_checks;

static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		g_bad++;
		printf("[bad] %s: got %lld, want %lld\n", what, got, want);
	}
}

static void put(const char *path, const void *data, size_t n)
{
	char dir[4400];
	snprintf(dir, sizeof dir, "%s", path);
	for (char *s = dir + 1; *s; s++)
		if (*s == '/') {
			*s = 0;
			mkdir(dir, 0755);
			*s = '/';
		}
	const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0 || write(fd, data, n) != (ssize_t)n) {
		printf("[bad] cannot write %s\n", path);
		exit(1);
	}
	close(fd);
}

static long long file_size_of(const char *path)
{
	struct stat st;
	return stat(path, &st) ? -1 : (long long)st.st_size;
}

static struct sd_param param_named(const char *title, int64_t mtime)
{
	struct sd_param p;
	memset(&p, 0, sizeof p);
	snprintf(p.title, sizeof p.title, "%s", title);
	snprintf(p.sub_title, sizeof p.sub_title, "sub %s", title);
	snprintf(p.detail, sizeof p.detail, "detail with %% and a\nline");
	p.user_param = 7;
	p.mtime = mtime;
	p.reserved[3] = 0xab;
	return p;
}

int main(void)
{
	char root[] = "/tmp/sdm_testXXXXXX", t[4400], save[4400];
	if (!mkdtemp(root))
		return 1;
	const char *home = "user/home/10000000";

	/* save A: old parameters and blocks, no new metadata */
	struct sd_param pa = param_named("A", 1700000000);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero/PPSA00001/SAVE_A/data.bin", root, home);
	put(t, "x", 1);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero/PPSA00001/SAVE_A.param", root, home);
	put(t, &pa, sizeof pa);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero/PPSA00001/SAVE_A.blocks", root, home);
	put(t, "48\n", 3);
	/* save B: the new library already wrote its parameters (an RDONLY mount wrote only blocks is C) */
	struct sd_param pb_old = param_named("B old", 1), pb_new = param_named("B new", 2);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero/PPSA00001/SAVE_B.param", root, home);
	put(t, &pb_old, sizeof pb_old);
	struct sd_meta mb = {.p = pb_new, .has_param = true};
	snprintf(save, sizeof save, "%s/%s/savedata_prospero/PPSA00001/SAVE_B", root, home);
	mkdir(save, 0755);
	if (sdm_write_meta(save, &mb))
		return 1;
	/* save C: a param.txt with only blocks (written by an RDONLY mount), the old parameters beside it */
	struct sd_param pc = param_named("C", 3);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero/PPSA00001/SAVE_C.param", root, home);
	put(t, &pc, sizeof pc);
	struct sd_meta mc = {.blocks = 96, .has_blocks = true};
	snprintf(save, sizeof save, "%s/%s/savedata_prospero/PPSA00001/SAVE_C", root, home);
	mkdir(save, 0755);
	if (sdm_write_meta(save, &mc))
		return 1;
	/* save D: an old parameter file of the wrong size is not taken */
	snprintf(t, sizeof t, "%s/%s/savedata_prospero/PPSA00001/SAVE_D/x", root, home);
	put(t, "x", 1);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero/PPSA00001/SAVE_D.param", root, home);
	char big[1400] = {0};
	put(t, big, sizeof big);
	/* memory slot 0: old bytes and parameters; slot 1: the new library already has memory.bin */
	struct sd_param pm = param_named("M", 4);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero_memory/PPSA00001/slot0.bin", root, home);
	put(t, "0123456789", 10);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero_memory/PPSA00001/slot0.param", root, home);
	put(t, &pm, sizeof pm);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero_memory/PPSA00001/slot1.bin", root, home);
	put(t, "old", 3);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero_memory/PPSA00001/slot1/memory.bin", root, home);
	put(t, "newer", 5);

	/* a dry run writes nothing */
	struct sdm_count c = sdm_run(root, true);
	expect("dry run: saves it would migrate (A, C)", c.saves, 2);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero/PPSA00001/SAVE_A/" SD_META_FILE, root, home);
	expect("dry run: SAVE_A has no param.txt", file_size_of(t), -1);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero_memory/PPSA00001/slot0", root, home);
	expect("dry run: no slot0 folder", file_size_of(t), -1);

	c = sdm_run(root, false);
	expect("run: saves migrated (A, C)", c.saves, 2);
	expect("run: memory areas migrated (slot0)", c.memories, 1);
	expect("run: errors", c.errors, 0);

	struct sd_meta m;
	snprintf(save, sizeof save, "%s/%s/savedata_prospero/PPSA00001/SAVE_A", root, home);
	expect("A: param.txt reads", sd_meta_read(save, &m), 0);
	expect("A: parameters present", m.has_param, 1);
	expect("A: the old parameters, byte for byte", memcmp(&m.p, &pa, sizeof pa), 0);
	expect("A: blocks present", m.has_blocks, 1);
	expect("A: blocks 48", (long long)m.blocks, 48);
	expect("A: sd_save_has sees it",
	       sd_save_has(root, 0x10000000, "PPSA00001", "SAVE_A", 6), 1);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero/PPSA00001/SAVE_A.param", root, home);
	expect("A: the old .param kept", file_size_of(t), 1328);

	snprintf(save, sizeof save, "%s/%s/savedata_prospero/PPSA00001/SAVE_B", root, home);
	expect("B: param.txt reads", sd_meta_read(save, &m), 0);
	expect("B: the new library's parameters win", memcmp(&m.p, &pb_new, sizeof pb_new), 0);

	snprintf(save, sizeof save, "%s/%s/savedata_prospero/PPSA00001/SAVE_C", root, home);
	expect("C: param.txt reads", sd_meta_read(save, &m), 0);
	expect("C: the old parameters merged in", memcmp(&m.p, &pc, sizeof pc), 0);
	expect("C: the new blocks kept (96)", (long long)m.blocks, 96);

	snprintf(save, sizeof save, "%s/%s/savedata_prospero/PPSA00001/SAVE_D", root, home);
	expect("D: a 1400-byte .param is not taken (no param.txt)", sd_meta_read(save, &m), -1);

	snprintf(t, sizeof t, "%s/%s/savedata_prospero_memory/PPSA00001/slot0/memory.bin", root, home);
	expect("slot0: memory.bin has the old 10 bytes", file_size_of(t), 10);
	snprintf(save, sizeof save, "%s/%s/savedata_prospero_memory/PPSA00001/slot0", root, home);
	expect("slot0: param.txt reads", sd_meta_read(save, &m), 0);
	expect("slot0: the old parameters", memcmp(&m.p, &pm, sizeof pm), 0);
	expect("slot0: no blocks line", m.has_blocks, 0);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero_memory/PPSA00001/slot1/memory.bin", root, home);
	expect("slot1: the new memory.bin is not replaced", file_size_of(t), 5);
	snprintf(t, sizeof t, "%s/%s/savedata_prospero_memory/PPSA00001/slot0.bin", root, home);
	expect("slot0: the old slot0.bin kept", file_size_of(t), 10);

	c = sdm_run(root, false);
	expect("second run: nothing migrated", c.saves + c.memories, 0);
	expect("second run: errors", c.errors, 0);

	printf("[savedata_migrate] %d checks, %d bad\n", g_checks, g_bad);
	char cmd[128];
	snprintf(cmd, sizeof cmd, "rm -rf %s", root);
	if (system(cmd))
		g_bad++;
	return g_bad ? 1 : 0;
}
