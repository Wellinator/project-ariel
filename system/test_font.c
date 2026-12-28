// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/font.c, step 1, against research/libSceFont-spec.md. It
 * plays title I's start-up (0x187a2c0, 0x187bb80): the descriptor zeroed from the title's mspace, an
 * interface of four functions over that mspace with 32-bit sizes, the six calls with the title's
 * values, then the title's own use of the descriptor (0x187db09). Every block of the mspace has guard
 * bytes on both sides and starts filled with 0xcd. The library is included, not linked: what it
 * keeps has no reader yet. Run by `make -C system check`; built again with FONT_MUTATION 1, 2 and 3 as its controls.
 */
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "libs/font.c"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* the title's mspace: blocks one after the other in its 8 MiB region, none reused */
#define GUARD 64
static uint8_t g_region[0x800000] __attribute__((aligned(16)));
static struct { uint8_t *p; uint32_t size; int live; } g_blocks[16];
static int g_nblocks, g_wrong_mspace, g_full;
static size_t g_used;
static int g_mspace;            /* its address is the handle */

static void *ms_allocate(void *mspace, uint32_t size)
{
	g_wrong_mspace += mspace != &g_mspace;
	if (g_full || g_nblocks == 16)
		return NULL;
	uint8_t *b = g_region + g_used;
	g_used += (GUARD + (size_t)size + GUARD + 15) & ~(size_t)15;
	memset(b, 0xa5, GUARD);
	memset(b + GUARD, 0xcd, size);
	memset(b + GUARD + size, 0xa5, GUARD);
	g_blocks[g_nblocks].p = b + GUARD;
	g_blocks[g_nblocks].size = size;
	g_blocks[g_nblocks++].live = 1;
	return b + GUARD;
}
static int block_of(const void *p)
{
	for (int i = 0; i < g_nblocks; i++)
		if (g_blocks[i].p == p && g_blocks[i].live)
			return i;
	return -1;
}
static void ms_free(void *mspace, void *p)
{
	g_wrong_mspace += mspace != &g_mspace;
	int i = block_of(p);
	expect("a freed block is the mspace's", i >= 0, 1);
	if (i >= 0)
		g_blocks[i].live = 0;
}
static void *ms_reallocate(void *mspace, void *p, uint32_t size) { (void)mspace; (void)p; (void)size; return NULL; }
static void *ms_allocate_zeroed(void *mspace, uint32_t count, uint32_t size)
{
	void *p = ms_allocate(mspace, count * size);
	return p ? memset(p, 0, count * size) : NULL;
}
static int broken_guards(void)
{
	int n = 0;
	for (int i = 0; i < g_nblocks; i++)
		for (int k = 0; k < GUARD; k++)
			n += (g_blocks[i].p[k - GUARD] != 0xa5) + (g_blocks[i].p[g_blocks[i].size + k] != 0xa5);
	return n;
}

static const struct font_interface g_table = { ms_allocate, ms_free, ms_reallocate, ms_allocate_zeroed };
static struct font_interface g_no_free = { ms_allocate, NULL, ms_reallocate, ms_allocate_zeroed };
static void on_destroy(void *p, void *q) { (void)p; (void)q; }

static uint8_t *g_desc;
static const void *g_selector;
static void *g_lib;
static void *g_other;

static int memory_init(void *desc, const struct font_interface *table, void *arg)
{
	return sceFontMemoryInit(desc, g_region, sizeof g_region, table, &g_mspace, (void *)on_destroy, arg);
}
static int create(const void *selector, uint64_t edition, void **out)
{
	return sceFontCreateLibraryWithEdition((void *)g_desc, selector, edition, out);
}

/* what has no source must stop; each case runs in a child, after the title's sequence */
static const char *const g_stops[] = {
	"MemoryInit with no descriptor stops", "MemoryInit with no interface stops", "MemoryInit with no free stops",
	"MemoryInit with a last argument stops", "SelectLibraryFt(1) stops", "Create on an empty descriptor stops",
	"Create with another selector stops", "Create with another edition stops", "Create with no place for the library stops",
	"Create with no memory left stops", "SupportSystemFonts on no library stops", "SupportSystemFonts a second time stops",
	"SupportExternalFonts with 17 fonts stops", "SupportExternalFonts with other formats stops",
	"SupportExternalFonts a second time stops", "AttachDeviceCacheBuffer with a buffer stops",
	"AttachDeviceCacheBuffer with another size stops", "AttachDeviceCacheBuffer a second time stops",
	"SupportExternalFonts with no fonts stops",
};
static void stop_case(int i)
{
	static uint8_t empty[0x40];
	void *fresh = NULL;
	if (i == 12 || i == 13 || i == 15 || i == 16 || i == 18)   /* judged on a library without the earlier calls */
		create(g_selector, FONT_EDITION, &fresh);
	switch (i) {
	case 0: memory_init(NULL, &g_table, NULL); break;
	case 1: memory_init(empty, NULL, NULL); break;
	case 2: memory_init(empty, &g_no_free, NULL); break;
	case 3: memory_init(empty, &g_table, &g_mspace); break;
	case 4: sceFontSelectLibraryFt(1); break;
	case 5: sceFontCreateLibraryWithEdition((void *)empty, g_selector, FONT_EDITION, &g_other); break;
	case 6: create(NULL, FONT_EDITION, &g_other); break;
	case 7: create(g_selector, FONT_EDITION + 1, &g_other); break;
	case 8: create(g_selector, FONT_EDITION, NULL); break;
	case 9: g_full = 1; create(g_selector, FONT_EDITION, &g_other); break;
	case 10: sceFontSupportSystemFonts(NULL); break;
	case 11: sceFontSupportSystemFonts(g_lib); break;
	case 12: sceFontSupportExternalFonts(fresh, 17, 0x52); break;
	case 13: sceFontSupportExternalFonts(fresh, 16, 0x53); break;
	case 14: sceFontSupportExternalFonts(g_lib, 16, 0x52); break;
	case 15: sceFontAttachDeviceCacheBuffer(fresh, empty, 0x100000); break;
	case 16: sceFontAttachDeviceCacheBuffer(fresh, NULL, 0); break;
	case 17: sceFontAttachDeviceCacheBuffer(g_lib, NULL, 0x100000); break;
	case 18: sceFontSupportExternalFonts(fresh, 0, 0x52); break;
	}
}
static int in_child(int i)      /* the exit status (7 = ariel_stop) */
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
#if FONT_MUTATION == 2
		if (i == 9)     /* the control replaces the allocation this case is about */
			_exit(7);
#endif
		stop_case(i);
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

int main(void)
{
	/* 0x187a2c0: the descriptor, 1 x 0x40 zeroed, from the same mspace */
	g_desc = ms_allocate_zeroed(&g_mspace, 1, 0x40);
	expect("MemoryInit", memory_init(g_desc, &g_table, NULL), 0);
	void *at10, *at18;
	memcpy(&at10, g_desc + 0x10, 8);
	memcpy(&at18, g_desc + 0x18, 8);
	expect("the mspace at +0x10", at10 == &g_mspace, 1);
	expect("the interface at +0x18", at18 == &g_table, 1);
	expect("MemoryInit allocates nothing", g_nblocks, 1);
	uint8_t raw[0x40];      /* not zeroed: whatever is written shows */
	memset(raw, 0x5c, sizeof raw);
	memory_init(raw, &g_table, NULL);
	int written = 0;
	for (int i = 0x28; i < 0x40; i++)
		written += raw[i] != 0x5c;
	expect("the descriptor from +0x28 is untouched", written, 0);

	/* 0x187bb80: the rest, the library's word zeroed before, as the title's */
	void *word[3] = { &g_mspace, NULL, &g_mspace };
	g_selector = sceFontSelectLibraryFt(0);
	expect("SelectLibraryFt answers a pointer", g_selector != NULL, 1);
	expect("CreateLibraryWithEdition", create(g_selector, 0x0700100000000000ull, &word[1]), 0);
	g_lib = word[1];
	expect("only the library's word is written", g_lib && word[0] == &g_mspace && word[2] == &g_mspace, 1);
	int block = block_of(g_lib);
	expect("the library is one block of the title's interface", block == 1 && g_nblocks == 2, 1);
	struct font_library *lib = g_lib;
	expect("a new library allows nothing", lib->system_fonts | lib->external_max | lib->external_formats | lib->device_cache_size, 0);
	expect("the library keeps the descriptor", (void *)lib->memory == g_desc, 1);
	int blocks = g_nblocks;
	expect("SupportSystemFonts", sceFontSupportSystemFonts(g_lib), 0);
	expect("SupportExternalFonts", sceFontSupportExternalFonts(g_lib, 0x10, 0x52), 0);
	expect("AttachDeviceCacheBuffer", sceFontAttachDeviceCacheBuffer(g_lib, NULL, 0x100000), 0);
	expect("the system fonts are allowed", lib->system_fonts, 1);
	expect("the external fonts are allowed", lib->external_max == 16 && lib->external_formats == 0x52, 1);
	expect("the cache's size is kept", lib->device_cache_size, 0x100000);
	expect("the three calls allocate nothing", g_nblocks, blocks);
	expect("guard bytes broken", broken_guards(), 0);
	void *four = NULL;      /* title G's count */
	create(g_selector, FONT_EDITION, &four);
	expect("SupportExternalFonts with title G's 4", sceFontSupportExternalFonts(four, 4, 0x52), 0);
	expect("the count is kept", ((struct font_library *)four)->external_max, 4);
	if (block_of(four) >= 0)        /* control 2 takes it from malloc */
		ms_free(&g_mspace, four);

	for (int i = 0; i < (int)(sizeof g_stops / sizeof g_stops[0]); i++)
		expect(g_stops[i], in_child(i), 7);

	/* 0x187db09: the title allocates and frees through the descriptor itself */
	if (at18 == &g_table) {
		void *(*const *fn)(void *, uint32_t) = at18;
		void *p = fn[0](at10, 0x38);
		expect("the title's own allocation", block_of(p) >= 0, 1);
		((void (*const *)(void *, void *))at18)[1](at10, p);
	}
	if (block >= 0)         /* what the interface gave, the interface takes back */
		ms_free(&g_mspace, g_lib);
	int live = 0;
	for (int i = 0; i < g_nblocks; i++)
		live += g_blocks[i].live;
	expect("only the descriptor is left", live, 1);
	expect("every call passed the title's mspace", g_wrong_mspace, 0);
	printf("[font] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad != 0;
}
