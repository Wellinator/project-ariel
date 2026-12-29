// SPDX-License-Identifier: MIT
/* Project Ariel - the title loader: one loaded PS5 module (module.h). */
#define _GNU_SOURCE
#include "module.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "process.h"
#include "trap.h"

#define DT_OS_SYMTABSZ          0x6100003fll
#define DT_OS_NEEDED_MODULE_1   0x61000045ll
#define DT_OS_EXPORT_LIB_1      0x61000047ll
#define DT_OS_IMPORT_LIB_1      0x61000049ll
#define SCE_ALIGN               0x4000ull   /* the segments' p_align on both titles (observed) */
/* process parameters: u64 size at 0 (at least 0x40), u32 magic 0x4942524f at 8
 * (AnyPS5 6c1efc7 core/libs/prx/libc/src/ApplicationHeap.cpp:173, level 3) */
#define PROCPARAM_MAGIC         0x4942524fu

static const char ID_ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-";

/* Kyty RuntimeLinker.cpp encode_id_64, reversed: 1-3 alphabet digits, most significant first */
static int decode_id(const char *s, size_t n, uint16_t *out)
{
	uint32_t v = 0;
	if (!n || n > 3)
		return -1;
	for (size_t i = 0; i < n; i++) {
		const char *p = strchr(ID_ALPHABET, s[i]);
		if (!p || !s[i])
			return -1;
		v = v * 64 + (uint32_t)(p - ID_ALPHABET);
	}
	*out = (uint16_t)v;
	return 0;
}

/* "<NID>#<lib id>#<module id>": the NID copied out, the library id decoded */
static int split_name(const char *name, char nid[16], uint16_t *lib)
{
	const char *h1 = strchr(name, '#'), *h2 = h1 ? strchr(h1 + 1, '#') : NULL;
	if (!h1 || !h2 || (size_t)(h1 - name) >= 16)
		return -1;
	memcpy(nid, name, (size_t)(h1 - name));
	nid[h1 - name] = 0;
	return decode_id(h1 + 1, (size_t)(h2 - h1 - 1), lib);
}

static const char *lib_name(const struct mod_lib *t, unsigned n, uint16_t id)
{
	for (unsigned i = 0; i < n; i++)
		if (t[i].id == id)
			return t[i].name;
	return NULL;
}

static bool in_image(const struct module *m, uint64_t vaddr, uint64_t size)
{
	return vaddr <= m->span && size <= m->span - vaddr;
}

int module_load(struct module *m, const char *path, unsigned tls_index)
{
	memset(m, 0, sizeof *m);
	const char *slash = strrchr(path, '/');
	snprintf(m->name, sizeof m->name, "%s", slash ? slash + 1 : path);
	if (ps5_image_open(&m->im, path))
		return -1;
	const struct ps5_image *im = &m->im;
	if (im->eh->e_type != ET_SCE_DYNEXEC && im->eh->e_type != ET_SCE_DYNAMIC) {
		fprintf(stderr, "[error] %s: e_type %#x is neither ET_DYNEXEC nor ET_DYNAMIC\n", m->name, im->eh->e_type);
		return -1;
	}
	m->exec = im->eh->e_type == ET_SCE_DYNEXEC;
	m->tls_index = tls_index;

	/* the span of the loadable segments */
	uint64_t end = 0;
	for (unsigned i = 0; i < im->phnum; i++) {
		const Elf64_Phdr *p = &im->ph[i];
		if (p->p_type == PT_LOAD && p->p_vaddr + p->p_memsz > end)
			end = p->p_vaddr + p->p_memsz;
		if (p->p_type == PT_TLS)
			m->tls_vaddr = p->p_vaddr, m->tls_filesz = p->p_filesz, m->tls_memsz = p->p_memsz, m->tls_align = p->p_align;
		if (p->p_type == PT_SCE_PROCPARAM)
			m->procparam = p->p_vaddr;
		if (p->p_type == 0x6474e550)    /* PT_GNU_EH_FRAME (elf.h); A's modules carry it */
			m->eh_hdr_vaddr = p->p_vaddr, m->eh_hdr_size = p->p_memsz;
		if (p->p_type == PT_LOAD && !m->seg0_size)
			m->seg0_vaddr = p->p_vaddr, m->seg0_size = p->p_memsz;
		if (p->p_type == PT_LOAD && p->p_memsz && m->nseg < MOD_MAX_SEGS) {
			m->seg_vaddr[m->nseg] = p->p_vaddr, m->seg_size[m->nseg] = p->p_memsz;
			m->seg_prot[m->nseg++] = (int)(p->p_flags & 7);   /* PF_X 1, PF_W 2, PF_R 4 */
		}
	}
	m->span = (end + SCE_ALIGN - 1) & ~(SCE_ALIGN - 1);
	if (!m->span) {
		fprintf(stderr, "[error] %s: no PT_LOAD\n", m->name);
		return -1;
	}
	/* reserve span + alignment, keep a SCE_ALIGN-aligned window */
	uint8_t *r = mmap(NULL, m->span + SCE_ALIGN, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (r == MAP_FAILED) {
		perror("[error] reserve");
		return -1;
	}
	uintptr_t b = ((uintptr_t)r + SCE_ALIGN - 1) & ~(uintptr_t)(SCE_ALIGN - 1);
	if (b > (uintptr_t)r)
		munmap(r, b - (uintptr_t)r);
	uintptr_t tail = (uintptr_t)r + m->span + SCE_ALIGN;
	if (tail > b + m->span)
		munmap((void *)(b + m->span), tail - (b + m->span));
	m->base = (uint8_t *)b;

	for (unsigned i = 0; i < im->phnum; i++) {
		const Elf64_Phdr *p = &im->ph[i];
		if (p->p_type != PT_LOAD)
			continue;
		if (p->p_filesz > p->p_memsz || !in_image(m, p->p_vaddr, p->p_memsz)) {
			fprintf(stderr, "[error] %s: PT_LOAD %u outside the image\n", m->name, i);
			return -1;
		}
		if (!p->p_filesz)
			continue;
		int bad;
		const uint8_t *src = ps5_image_seg(im, i, &bad);
		if (!src) {
			fprintf(stderr, "[error] %s: PT_LOAD %u: %s\n", m->name, i,
				bad ? "the file entry is not plaintext (compressed or encrypted): refused" : "no bytes in the file");
			return -1;
		}
		memcpy(m->base + p->p_vaddr, src, p->p_filesz);   /* the rest of p_memsz stays zero */
	}

	/* the dynamic section, read in the loaded image */
	const Elf64_Dyn *dyn = NULL;
	uint64_t ndyn = 0;
	for (unsigned i = 0; i < im->phnum; i++)
		if (im->ph[i].p_type == PT_DYNAMIC && in_image(m, im->ph[i].p_vaddr, im->ph[i].p_memsz))
			dyn = (const Elf64_Dyn *)(m->base + im->ph[i].p_vaddr), ndyn = im->ph[i].p_memsz / sizeof *dyn;
	if (!dyn) {
		fprintf(stderr, "[error] %s: no PT_DYNAMIC inside the image\n", m->name);
		return -1;
	}
	uint64_t strtab = 0, symtab = 0, symsz = 0, rela = 0, relasz = 0, jmprel = 0, pltrelsz = 0;
	for (uint64_t i = 0; i < ndyn && dyn[i].d_tag != DT_NULL; i++) {
		int64_t t = dyn[i].d_tag;
		uint64_t v = dyn[i].d_un.d_val;
		switch (t) {
		case DT_STRTAB: strtab = v; break;
		case DT_STRSZ: m->strsz = v; break;
		case DT_SYMTAB: symtab = v; break;
		case DT_OS_SYMTABSZ: symsz = v; break;
		case DT_RELA: rela = v; break;
		case DT_RELASZ: relasz = v; break;
		case DT_JMPREL: jmprel = v; break;
		case DT_PLTRELSZ: pltrelsz = v; break;
		case DT_INIT: m->init = v; break;
		case DT_FINI: m->fini = v; break;
		default: break;
		}
	}
	if (!strtab || !in_image(m, strtab, m->strsz) || !symtab || !in_image(m, symtab, symsz) ||
	    (relasz && !in_image(m, rela, relasz)) || (pltrelsz && !in_image(m, jmprel, pltrelsz))) {
		fprintf(stderr, "[error] %s: dynamic tables missing or outside the image\n", m->name);
		return -1;
	}
	m->strtab = (const char *)(m->base + strtab);
	m->sym = (const Elf64_Sym *)(m->base + symtab), m->nsym = (unsigned)(symsz / sizeof(Elf64_Sym));
	m->rela = (const Elf64_Rela *)(m->base + rela), m->nrela = (unsigned)(relasz / sizeof(Elf64_Rela));
	m->jmprel = (const Elf64_Rela *)(m->base + jmprel), m->njmprel = (unsigned)(pltrelsz / sizeof(Elf64_Rela));
	for (uint64_t i = 0; i < ndyn && dyn[i].d_tag != DT_NULL; i++) {
		int64_t t = dyn[i].d_tag;
		uint64_t v = dyn[i].d_un.d_val;
		struct mod_lib l = { (uint16_t)(v >> 48), NULL };
		if ((v & 0xffffffff) < m->strsz)
			l.name = m->strtab + (v & 0xffffffff);
		if (t == DT_OS_IMPORT_LIB_1 && m->nimp < MOD_MAX_LIBS)
			m->imp[m->nimp++] = l;
		else if (t == DT_OS_EXPORT_LIB_1 && m->nexp < MOD_MAX_LIBS)
			m->exp[m->nexp++] = l;
	}
	return 0;
}

int module_load_internal(struct module *m, const char *path, unsigned tls_index)
{
	if (module_load(m, path, tls_index))
		return -1;
	char file[sizeof m->name];
	memcpy(file, m->name, sizeof file);
	snprintf(m->name, sizeof m->name, "libSceLibcInternal=%.100s", file);
	m->serves = "libSceLibcInternal";
	m->own_nid = "959qrazPIrg";     /* sceKernelGetProcParam */
	m->own_addr = (uint64_t)(uintptr_t)ariel_libc_internal_proc_param;
	return 0;
}

static int export_cmp(const void *a, const void *b)
{
	const struct mod_export *x = a, *y = b;
	int c = strcmp(x->nid, y->nid);
	return c ? c : (x->sym > y->sym) - (x->sym < y->sym);
}

/* the module's defined global / weak symbols with a NID name, sorted by NID then symbol index
 * (made once: a title's dynamic loads looked every import up by a scan of every symbol of every
 * module, 19 s of title A's start, 20261108-142952-system) */
static pthread_mutex_t g_ex_lock = PTHREAD_MUTEX_INITIALIZER;

static void make_exports(struct module *m)
{
	pthread_mutex_lock(&g_ex_lock);
	if (!m->ex_made) {
		m->ex = m->nsym ? calloc(m->nsym, sizeof *m->ex) : NULL;
		m->nex = 0;
		for (unsigned i = 1; m->ex && i < m->nsym; i++) {
			const Elf64_Sym *s = &m->sym[i];
			unsigned bind = ELF64_ST_BIND(s->st_info);
			if (s->st_shndx == SHN_UNDEF || (bind != STB_GLOBAL && bind != STB_WEAK) || s->st_name >= m->strsz)
				continue;
			if (m->stub_funcs && ELF64_ST_TYPE(s->st_info) == STT_FUNC)
				continue;
			struct mod_export *e = &m->ex[m->nex];
			if (split_name(m->strtab + s->st_name, e->nid, &e->lib))
				continue;
			e->sym = i;
			m->nex++;
		}
		if (m->nex)
			qsort(m->ex, m->nex, sizeof *m->ex, export_cmp);
		__atomic_store_n(&m->ex_made, true, __ATOMIC_RELEASE);
	}
	pthread_mutex_unlock(&g_ex_lock);
}

static int u64_cmp(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return (x > y) - (x < y);
}

unsigned module_shared_funcs(const struct module *m, unsigned *nfunc, uint64_t *addr)
{
	uint64_t *v = m->nsym ? malloc(m->nsym * sizeof *v) : NULL;
	unsigned n = 0, best = 0;
	*addr = 0;
	for (unsigned i = 1; v && i < m->nsym; i++) {
		const Elf64_Sym *s = &m->sym[i];
		unsigned bind = ELF64_ST_BIND(s->st_info);
		char nid[16];
		uint16_t id;
		if (s->st_shndx == SHN_UNDEF || (bind != STB_GLOBAL && bind != STB_WEAK) ||
		    ELF64_ST_TYPE(s->st_info) != STT_FUNC || s->st_name >= m->strsz ||
		    split_name(m->strtab + s->st_name, nid, &id))
			continue;
		v[n++] = s->st_value;
	}
	if (n)
		qsort(v, n, sizeof *v, u64_cmp);
	for (unsigned i = 0, j; i < n; i = j) {
		for (j = i; j < n && v[j] == v[i]; j++)
			;
		if (j - i > best) {
			best = j - i;
			*addr = v[i];
		}
	}
	free(v);
	*nfunc = n;
	return best;
}

bool module_is_stub(unsigned shared, unsigned nfunc)
{
	return nfunc >= 64 && shared * 2 > nfunc;
}

uint64_t module_find_export(const struct module *m, const char *lib, const char *nid)
{
	if (m->serves && lib && strcmp(m->serves, lib))
		return 0;
	if (!__atomic_load_n(&m->ex_made, __ATOMIC_ACQUIRE))
		make_exports((struct module *)m);
	/* the first entry of the NID's run, then in symbol order: the first match a scan of the
	 * symbol table would find */
	size_t lo = 0, hi = m->nex;
	while (lo < hi) {
		size_t mid = (lo + hi) / 2;
		if (strcmp(m->ex[mid].nid, nid) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	for (size_t i = lo; i < m->nex && !strcmp(m->ex[i].nid, nid); i++) {
		const char *l = lib_name(m->exp, m->nexp, m->ex[i].lib);
		if (l && (m->serves || !lib || !strcmp(l, lib)))
			return (uint64_t)(uintptr_t)(m->base + m->sym[m->ex[i].sym].st_value);
	}
	return 0;
}

void (*module_unbound_hook)(const struct module *m, const char *lib, const char *nid, bool data);
bool module_hide_first_ariel;
char module_hidden_lib[64], module_hidden_nid[16];

/* S for symbol index 'si' of module m; *is_import set for an undefined symbol */
static uint64_t resolve(struct module *m, struct module *all, unsigned nall, unsigned si, bool *is_import)
{
	*is_import = false;
	if (si >= m->nsym)
		return 0;
	const Elf64_Sym *s = &m->sym[si];
	if (s->st_shndx != SHN_UNDEF)
		return (uint64_t)(uintptr_t)(m->base + s->st_value);
	*is_import = true;
	char nid[16];
	uint16_t id;
	if (s->st_name >= m->strsz || split_name(m->strtab + s->st_name, nid, &id))
		return 0;
	const char *lib = lib_name(m->imp, m->nimp, id);
	if (!lib)
		return 0;
	if (m->own_nid && !strcmp(m->own_nid, nid) && !strcmp(lib, "libkernel")) {
		m->c.from_ariel++;
		return m->own_addr;
	}
	for (unsigned k = 0; k < nall; k++) {
		uint64_t a = &all[k] == m ? 0 : module_find_export(&all[k], lib, nid);
		if (a) {
			m->c.from_modules++;
			return a;
		}
	}
	uint64_t a = ariel_lib_lookup(lib, nid);
	if (a && module_hide_first_ariel && !module_hidden_nid[0]) {
		snprintf(module_hidden_lib, sizeof module_hidden_lib, "%s", lib);
		snprintf(module_hidden_nid, sizeof module_hidden_nid, "%s", nid);
	}
	if (a && module_hidden_nid[0] && !strcmp(module_hidden_nid, nid) && !strcmp(module_hidden_lib, lib))
		a = 0;
	if (a) {
		m->c.from_ariel++;
		return a;
	}
	if (module_unbound_hook)
		module_unbound_hook(m, lib, nid, ELF64_ST_TYPE(s->st_info) == STT_OBJECT);
	if (ELF64_ST_TYPE(s->st_info) == STT_OBJECT) {
		m->c.trapped_data++;
		return trap_data(lib, nid);
	}
	m->c.trapped_func++;
	return trap_func(lib, nid);
}

static int apply(struct module *m, struct module *all, unsigned nall, const Elf64_Rela *r, unsigned n)
{
	for (unsigned i = 0; i < n; i++) {
		uint32_t type = ELF64_R_TYPE(r[i].r_info);
		unsigned si = (unsigned)ELF64_R_SYM(r[i].r_info);
		if (!in_image(m, r[i].r_offset, 8)) {
			fprintf(stderr, "[error] %s: relocation %u writes outside the image\n", m->name, i);
			return -1;
		}
		uint64_t *P = (uint64_t *)(m->base + r[i].r_offset);
		bool imp;
		uint64_t S;
		switch (type) {
		case R_X86_64_RELATIVE:
			*P = (uint64_t)(uintptr_t)m->base + m->load_shift + (uint64_t)r[i].r_addend;
			break;
		case R_X86_64_64:
			S = resolve(m, all, nall, si, &imp);
			if (imp)
				m->c.imports++;
			*P = S + (uint64_t)r[i].r_addend;
			break;
		case R_X86_64_GLOB_DAT:
		case R_X86_64_JUMP_SLOT:
			S = resolve(m, all, nall, si, &imp);
			if (imp)
				m->c.imports++;
			*P = S;
			break;
		case R_X86_64_DTPMOD64:
			*P = m->tls_index;
			break;
		case R_X86_64_DTPOFF64:
			*P = (si < m->nsym ? m->sym[si].st_value : 0) + (uint64_t)r[i].r_addend;
			break;
		default:
			m->c.rel_unsupported++;
			continue;
		}
		if (type < sizeof m->c.rel / sizeof m->c.rel[0])
			m->c.rel[type]++;
	}
	return 0;
}

int module_link(struct module *m, struct module *all, unsigned nall)
{
	m->stage = MOD_LINKED;
	if (apply(m, all, nall, m->rela, m->nrela) || apply(m, all, nall, m->jmprel, m->njmprel))
		return -1;
	return m->c.rel_unsupported ? 1 : 0;
}

static bool in_any(const struct module *all, unsigned nall, uint64_t a)
{
	for (unsigned k = 0; k < nall; k++)
		if (a >= (uint64_t)(uintptr_t)all[k].base && a < (uint64_t)(uintptr_t)all[k].base + all[k].span)
			return true;
	return trap_contains(a) || ariel_lib_contains(a);
}

static void check_table(const struct module *m, const struct module *all, unsigned nall, const Elf64_Rela *r,
			unsigned n, unsigned *rel_ok, unsigned *rel_n, unsigned *bound_ok, unsigned *bound_n)
{
	for (unsigned i = 0; i < n; i++) {
		uint32_t type = ELF64_R_TYPE(r[i].r_info);
		uint64_t v = *(const uint64_t *)(m->base + r[i].r_offset);
		if (type == R_X86_64_RELATIVE) {
			(*rel_n)++;
			*rel_ok += v == (uint64_t)(uintptr_t)m->base + (uint64_t)r[i].r_addend &&
				   (uint64_t)r[i].r_addend < m->span;
		} else if (type == R_X86_64_GLOB_DAT || type == R_X86_64_JUMP_SLOT) {
			(*bound_n)++;
			*bound_ok += in_any(all, nall, v) || (m->own_nid && v == m->own_addr);
		}
	}
}

unsigned module_check(const struct module *m, const struct module *all, unsigned nall)
{
	unsigned rel_ok = 0, rel_n = 0, bound_ok = 0, bound_n = 0, fail = 0;
	check_table(m, all, nall, m->rela, m->nrela, &rel_ok, &rel_n, &bound_ok, &bound_n);
	check_table(m, all, nall, m->jmprel, m->njmprel, &rel_ok, &rel_n, &bound_ok, &bound_n);
	printf("[check] %s: RELATIVE slots holding base + addend inside the image: %u of %u; "
	       "GLOB_DAT / JUMP_SLOT slots pointing into a module, Ariel or a trap: %u of %u\n",
	       m->name, rel_ok, rel_n, bound_ok, bound_n);
	fail += rel_ok != rel_n;
	fail += bound_ok != bound_n;
	if (m->exec) {
		if (!m->procparam || !in_image(m, m->procparam, 12)) {
			printf("[check] %s: no process parameters in the image\n", m->name);
			fail++;
		} else {
			uint64_t size;
			uint32_t magic;
			memcpy(&size, m->base + m->procparam, 8);
			memcpy(&magic, m->base + m->procparam + 8, 4);
			bool ok = size >= 0x40 && magic == PROCPARAM_MAGIC;
			printf("[check] %s: process parameters at vaddr %#" PRIx64 ": size %#" PRIx64 ", magic %08x (%s)\n",
			       m->name, m->procparam, size, magic, ok ? "the expected 0x4942524f" : "WRONG");
			fail += !ok;
		}
	}
	return fail;
}

/* The final protections, per 4 KiB host page: the union of every PT_LOAD that touches the page.
 * Segments are not page-aligned to each other: title A's libc.prx has its read-only dynamic data
 * (flags 0) start at 0x19cf40, inside the last page of the writable .bss before it; protecting
 * segment by segment made that .bss page read-only (a SIGSEGV in libc.prx's init,
 * 20261107-144142-system). */
int module_protect(struct module *m)
{
	m->stage = MOD_PROTECTED;
	uint64_t pages = (m->span + 0xfff) >> 12;
	uint8_t *pp = calloc(pages ? pages : 1, 1);
	if (!pp)
		return -1;
	for (unsigned i = 0; i < m->im.phnum; i++) {
		const Elf64_Phdr *p = &m->im.ph[i];
		if (p->p_type != PT_LOAD || !p->p_memsz)
			continue;
		int prot = (p->p_flags & PF_R ? PROT_READ : 0) | (p->p_flags & PF_W ? PROT_WRITE : 0) |
			   (p->p_flags & PF_X ? PROT_EXEC | PROT_READ : 0);
		if (!prot)
			prot = PROT_READ;   /* the dynamic data: the loader keeps reading it */
		uint64_t lo = p->p_vaddr >> 12, hi = (p->p_vaddr + p->p_memsz + 0xfff) >> 12;
		for (uint64_t k = lo; k < hi && k < pages; k++)
			pp[k] |= (uint8_t)prot;
	}
	int rc = 0;
	for (uint64_t k = 0; k < pages && !rc;) {
		uint64_t e = k;
		while (e < pages && pp[e] == pp[k])
			e++;
		if (pp[k] && mprotect(m->base + (k << 12), (e - k) << 12, pp[k])) {
			perror("[error] mprotect");
			rc = -1;
		}
		k = e;
	}
	free(pp);
	return rc;
}

int module_rebind(struct module *m, const struct module *from)
{
	int count = 0, opened = 0;
	const Elf64_Rela *tabs[2] = { m->rela, m->jmprel };
	unsigned ns[2] = { m->nrela, m->njmprel };
	for (int t = 0; t < 2; t++)
		for (unsigned i = 0; i < ns[t]; i++) {
			const Elf64_Rela *r = &tabs[t][i];
			uint32_t type = ELF64_R_TYPE(r->r_info);
			unsigned si = (unsigned)ELF64_R_SYM(r->r_info);
			if ((type != R_X86_64_GLOB_DAT && type != R_X86_64_JUMP_SLOT && type != R_X86_64_64) || si >= m->nsym ||
			    m->sym[si].st_shndx != SHN_UNDEF || m->sym[si].st_name >= m->strsz)
				continue;
			char nid[16];
			uint16_t id;
			if (split_name(m->strtab + m->sym[si].st_name, nid, &id))
				continue;
			const char *lib = lib_name(m->imp, m->nimp, id);
			uint64_t a = lib ? module_find_export(from, lib, nid) : 0;
			if (!a)
				continue;
			if (!opened) {      /* every page writable for the rewrite; module_protect restores */
				if (mprotect(m->base, m->span, PROT_READ | PROT_WRITE | PROT_EXEC))
					return -1;
				opened = 1;
			}
			uint64_t *P = (uint64_t *)(m->base + r->r_offset);
			*P = a + (type == R_X86_64_64 ? (uint64_t)r->r_addend : 0);
			count++;
		}
	if (opened && module_protect(m))
		return -1;
	return count;
}

void module_print(const struct module *m)
{
	unsigned nload = 0;
	for (unsigned i = 0; i < m->im.phnum; i++)
		nload += m->im.ph[i].p_type == PT_LOAD;
	printf("[module] %s: %s, %s, base %p, span %#" PRIx64 ", %u PT_LOAD, entry %#" PRIx64
	       ", TLS %#" PRIx64 " bytes (align %#" PRIx64 ", module id %u)\n", m->name, m->im.kind,
	       m->exec ? "ET_DYNEXEC" : "ET_DYNAMIC", (void *)m->base, m->span, nload, (uint64_t)m->im.eh->e_entry,
	       m->tls_memsz, m->tls_align, m->tls_index);
	printf("[dyn] %s: %u symbols, %u RELA + %u JMPREL entries, %u import libraries, %u export libraries\n",
	       m->name, m->nsym, m->nrela, m->njmprel, m->nimp, m->nexp);
	const struct mod_counts *c = &m->c;
	printf("[reloc] %s: RELATIVE %u, 64 %u, GLOB_DAT %u, JUMP_SLOT %u, DTPMOD64 %u, DTPOFF64 %u; unsupported %u\n",
	       m->name, c->rel[R_X86_64_RELATIVE], c->rel[R_X86_64_64], c->rel[R_X86_64_GLOB_DAT],
	       c->rel[R_X86_64_JUMP_SLOT], c->rel[R_X86_64_DTPMOD64], c->rel[R_X86_64_DTPOFF64], c->rel_unsupported);
	printf("[bind] %s: %u import slots: %u from the title's modules, %u from Ariel, %u to function traps, "
	       "%u to data traps\n", m->name, c->imports, c->from_modules, c->from_ariel, c->trapped_func, c->trapped_data);
}
