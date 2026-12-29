// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceFont and libSceFontFt, the system's fonts and text (sdk/PROPOSAL-font.md,
 * research/libSceFont-spec.md). Step 1, the start-up: the memory descriptor, the library object and
 * what it allows. The fonts themselves are font_open.c's.
 *
 * Source: the call sites of titles I and G (rank 2), nothing else. No source gives these calls an error code: one with
 * a value title I does not pass stops by name instead of answering an invented code.
 *
 * Nothing global is kept: the title destroys the mspace that holds these objects without telling the
 * library (0x187a3c0), so whatever Ariel allocates belongs in it, through the title's interface.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "font.h"
#include "process.h"

#if FONT_MUTATION == 2
#include <stdlib.h>
#endif

#define FONT_EXTERNAL_MAX       16u                     /* title I's, 0x187bc2f; title G passes 4 */
#define FONT_EXTERNAL_FORMATS   0x52u                   /* title I's, 0x187bc34, and title G's */
#define FONT_DEVICE_CACHE       0x100000u               /* title I's: 0x187bc49 */

/* what sceFontSelectLibraryFt hands out: its address names the FreeType engine */
static const char g_library_ft[] = "FreeType library";

void ariel_font_stop(const char *fn, const char *what)
{
	char why[256];
	snprintf(why, sizeof why, "%s: %s (no source gives the console's answer; research/libSceFont-spec.md)\n", fn, what);
	ariel_stop(why);
	__builtin_unreachable();
}

struct font_library *ariel_font_library(const char *fn, void *handle)
{
	struct font_library *lib = handle;
	if (!lib || lib->magic != FONT_LIBRARY_MAGIC)
		ariel_font_stop(fn, "not a font library");
	return lib;
}

int sceFontMemoryInit(struct font_memory *memory, void *region, uint32_t region_size,
		      const struct font_interface *interface, void *mspace, void *destroy, void *arg)
{
	ARIEL_CALL("%p, %p, %#x, %p, %p, %p, %p", (void *)memory, region, region_size, (const void *)interface, mspace, destroy, arg);
	if (!memory)
		ariel_font_stop("sceFontMemoryInit", "no descriptor");
	if (!interface || !interface->allocate || !interface->free)
		ariel_font_stop("sceFontMemoryInit", "no memory interface");
	if (arg)
		ariel_font_stop("sceFontMemoryInit", "a last argument that is not 0");
	memory->region = region;
	memory->region_size = region_size;
	memory->mspace = mspace;
	memory->interface = interface;
	memory->destroy = destroy;
#if FONT_MUTATION == 3
	((uint64_t *)memory)[6] = 0;
#endif
	return 0;
}

const void *sceFontSelectLibraryFt(int32_t option)
{
	ARIEL_CALL("%d", option);
	if (option)
		ariel_font_stop("sceFontSelectLibraryFt", "an argument that is not 0");
	return g_library_ft;
}

int sceFontCreateLibraryWithEdition(const struct font_memory *memory, const void *selector, uint64_t edition, void **out)
{
	ARIEL_CALL("%p, %p, %#llx, %p", (const void *)memory, selector, (unsigned long long)edition, (void *)out);
	if (!memory || !memory->interface)
		ariel_font_stop("sceFontCreateLibraryWithEdition", "a descriptor sceFontMemoryInit did not fill");
	if (selector != g_library_ft)
		ariel_font_stop("sceFontCreateLibraryWithEdition", "a selector not from sceFontSelectLibraryFt");
	if (edition != FONT_EDITION)
		ariel_font_stop("sceFontCreateLibraryWithEdition", "an edition other than 0x0700100000000000");
	if (!out)
		ariel_font_stop("sceFontCreateLibraryWithEdition", "no place for the library");
#if FONT_MUTATION == 2
	struct font_library *lib = malloc(sizeof *lib);
#else
	struct font_library *lib = memory->interface->allocate(memory->mspace, sizeof *lib);
#endif
	if (!lib)
		ariel_font_stop("sceFontCreateLibraryWithEdition", "the title's interface has no memory left");
	*lib = (struct font_library){ .magic = FONT_LIBRARY_MAGIC, .memory = memory };
	*out = lib;
	return 0;
}

int sceFontSupportSystemFonts(void *handle)
{
	ARIEL_CALL("%p", handle);
	struct font_library *lib = ariel_font_library("sceFontSupportSystemFonts", handle);
	if (lib->system_fonts)
		ariel_font_stop("sceFontSupportSystemFonts", "a second time");
	lib->system_fonts = 1;
	return 0;
}

/* The first value reads as how many fonts of the title's may be open: title I passes 16, title G 4,
 * with the same formats. sceFontOpenFontMemory keeps to it. */
int sceFontSupportExternalFonts(void *handle, uint32_t max, uint32_t formats)
{
	ARIEL_CALL("%p, %u, %#x", handle, max, formats);
	struct font_library *lib = ariel_font_library("sceFontSupportExternalFonts", handle);
	if (!max || max > FONT_EXTERNAL_MAX || formats != FONT_EXTERNAL_FORMATS)
		ariel_font_stop("sceFontSupportExternalFonts", "a count that is not 1 to 16, or formats other than 0x52");
	if (lib->external_max)
		ariel_font_stop("sceFontSupportExternalFonts", "a second time");
	lib->external_max = max;
	lib->external_formats = formats;
	return 0;
}

/* the size is kept and no memory is taken: what the console puts in the cache is not known */
int sceFontAttachDeviceCacheBuffer(void *handle, void *buffer, uint32_t size)
{
	ARIEL_CALL("%p, %p, %#x", handle, buffer, size);
	struct font_library *lib = ariel_font_library("sceFontAttachDeviceCacheBuffer", handle);
	if (buffer || size != FONT_DEVICE_CACHE)
		ariel_font_stop("sceFontAttachDeviceCacheBuffer", "a buffer of the title's, or a size other than 1 MiB");
	if (lib->device_cache_size)
		ariel_font_stop("sceFontAttachDeviceCacheBuffer", "a second time");
	lib->device_cache_size = size;
	printf("[font] a device cache of %u bytes asked for: accepted, no memory taken for it\n", size);
	return 0;
}
