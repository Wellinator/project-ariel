// SPDX-License-Identifier: MIT
/* Test-only stand-ins for the direct-memory calls ampr.c uses. The unit tests exercise the
 * command-buffer and path logic, not the real allocator; production links kernel_direct.c. */
#include <stddef.h>
#include <stdint.h>

const char *ariel_thread_name(void)
{
	return "test";
}

int sceKernelAllocateDirectMemory(int64_t search_start, int64_t search_end, size_t len, size_t alignment,
				  int memory_type, int64_t *phys_addr_out)
{
	(void)search_start; (void)search_end; (void)len; (void)alignment; (void)memory_type; (void)phys_addr_out;
	return -1;
}

int sceKernelAvailableDirectMemorySize(int64_t start, int64_t end, size_t alignment, int64_t *start_out,
				       size_t *size_out)
{
	(void)start; (void)end; (void)alignment; (void)start_out; (void)size_out;
	return -1;
}

int sceKernelReserveVirtualRange(void **addr, size_t len, int flags, size_t alignment)
{
	(void)addr; (void)len; (void)flags; (void)alignment;
	return -1;
}

int sceKernelMapDirectMemory(void **addr, size_t len, int prot, int flags, int64_t direct_memory_start,
			     size_t alignment)
{
	(void)addr; (void)len; (void)prot; (void)flags; (void)direct_memory_start; (void)alignment;
	return -1;
}

int sceKernelMunmap(void *addr, size_t len)
{
	(void)addr; (void)len;
	return -1;
}

int ariel_direct_map_prt(uint64_t va, uint64_t len)
{
	(void)va; (void)len;
	return -1;
}
