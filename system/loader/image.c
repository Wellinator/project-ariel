// SPDX-License-Identifier: MIT
/* Project Ariel - the title loader: reading a PS5 executable or module file (image.h). */
#include "image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint8_t MAGIC_PS5[4] = { 0x54, 0x14, 0xf5, 0xee };
static const uint8_t MAGIC_PS4[4] = { 0x4f, 0x15, 0x3d, 0x1d };

int ps5_image_open(struct ps5_image *im, const char *path)
{
	memset(im, 0, sizeof *im);
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return -1;
	}
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (n < 64 || !(im->data = malloc((size_t)n)) || fread(im->data, 1, (size_t)n, f) != (size_t)n) {
		fprintf(stderr, "[error] %s: cannot read\n", path);
		fclose(f);
		free(im->data);
		im->data = NULL;
		return -1;
	}
	fclose(f);
	im->size = (size_t)n;
	if (!memcmp(im->data, MAGIC_PS5, 4) || !memcmp(im->data, MAGIC_PS4, 4)) {
		im->kind = !memcmp(im->data, MAGIC_PS5, 4) ? "SELF (PS5)" : "SELF (PS4 magic)";
		uint16_t ns;
		memcpy(&ns, im->data + 24, 2);
		im->nsegs = ns;
		im->segs = (const struct ps5_seg *)(im->data + 32);
		im->ehdr_off = 32 + 32 * (size_t)ns;
	} else {
		im->kind = "ELF";
		im->ehdr_off = 0;
	}
	if (im->ehdr_off + sizeof(Elf64_Ehdr) > im->size || memcmp(im->data + im->ehdr_off, ELFMAG, SELFMAG)) {
		fprintf(stderr, "[error] %s: no ELF header where the %s puts it\n", path, im->kind);
		return -1;
	}
	im->eh = (const Elf64_Ehdr *)(im->data + im->ehdr_off);
	if (im->eh->e_ident[EI_CLASS] != ELFCLASS64 || im->eh->e_machine != EM_X86_64 ||
	    im->eh->e_phentsize != sizeof(Elf64_Phdr) ||
	    im->ehdr_off + im->eh->e_phoff + (size_t)im->eh->e_phnum * sizeof(Elf64_Phdr) > im->size) {
		fprintf(stderr, "[error] %s: not an x86-64 ELF64 with a readable program header table\n", path);
		return -1;
	}
	im->ph = (const Elf64_Phdr *)(im->data + im->ehdr_off + im->eh->e_phoff);
	im->phnum = im->eh->e_phnum;
	return 0;
}

void ps5_image_close(struct ps5_image *im)
{
	free(im->data);
	memset(im, 0, sizeof *im);
}

const uint8_t *ps5_image_seg(const struct ps5_image *im, unsigned pid, int *bad)
{
	*bad = 0;
	const Elf64_Phdr *p = &im->ph[pid];
	if (!im->segs) {
		if (p->p_offset + p->p_filesz > im->size)
			return NULL;
		return im->data + p->p_offset;
	}
	for (unsigned k = 0; k < im->nsegs; k++) {
		const struct ps5_seg *s = &im->segs[k];
		if (!(s->props & 0x800) || ((s->props >> 20) & 0xfff) != pid)
			continue;
		if (s->csz != s->usz || s->off + s->csz > im->size || s->csz < p->p_filesz) {
			*bad = 1;
			return NULL;
		}
		return im->data + s->off;
	}
	return NULL;
}
