/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the APR command buffer shared by libSceAmpr (ampr.c, which records) and libkernel
 * (kernel_apr.c, which runs it). research/libkernel-spec/apr.md.
 *
 * The object the title owns (0x18 bytes, its sce::Ampr::CommandBuffer) has the layout of AnyPS5
 * 6c1efc7 core/libs/prx/libkernel/Apr/include/AprCommandBuffer.hpp:17-35 (level 3): type, recording
 * flags, the write offset, the command count, the bound memory's size and base. The
 * stand-in module of title D's dump (level 4) reads the same offsets and keeps the same two flags in the
 * byte at +2.
 *
 * The records inside the bound memory are private to Ariel's two system libraries (on the console
 * they are private to Sony's): the bytes are Ariel's own, the SIZES are not. A title sizes its
 * memory with sceAmprMeasureCommandSize* or for the console's records outright (title D binds 0x100
 * bytes), so each record added in lot 7 has the size the stand-in module measures for the same
 * arguments (it replaces the console's library under titles that sized their memory for it; AnyPS5
 * states that its own records exceed the console's, docs/dev/debt/libSceAmpr.md:14). ReadFile and
 * WriteKernelEventQueue keep the sizes of lots 1 and 6 (32 and 24 bytes; the stand-in measures 20
 * or 24 and 20, AnyPS5 40 and 40): the sources disagree, see apr.md, "Lot 7".
 *
 * Every record starts with a 32-bit head: opcode in bits 5:0 (APR_OP_*: Ariel's own numbers,
 * grouped by what a command does), the record's length in 32-bit words in bits 10:6, and 21 bits of
 * the record's own in bits 31:11 ("own" below). The words after the head are w1, w2, ...
 */
#ifndef ARIEL_LIBS_APR_CMD_H
#define ARIEL_LIBS_APR_CMD_H

#include <stddef.h>
#include <stdint.h>

struct apr_cmdbuf {
	uint16_t type;          /* 0 generic, 1 APR */
	uint16_t recording;     /* APR_REC_* */
	uint32_t offset;        /* bytes recorded */
	uint32_t num_commands;
	uint32_t size;          /* bytes bound */
	uint8_t *base;
};
_Static_assert(sizeof(struct apr_cmdbuf) == 0x18, "the title reserves 0x18 bytes");
_Static_assert(offsetof(struct apr_cmdbuf, base) == 0x10, "AnyPS5 AprCommandBuffer.hpp:32");

/* recording flags (AprCommandBuffer.hpp:34-35; the stand-in's bits 0 and 1 of the byte at +2) */
#define APR_REC_SCATTER_GATHER 1 /* a read was recorded: gather and scatter reads may follow */
#define APR_REC_MAP_ACTIVE 2     /* between MapBegin and MapEnd */

/* The record numbers: private to Ariel, 6 bits, in groups of eight. 0 is not one, so zeroed memory
 * is not a record */
enum {
	/* hold the run */
	APR_OP_WAIT_ON_COUNTER = 0x08,
	APR_OP_WAIT_ON_ADDRESS,
	/* change a counter, signal a queue */
	APR_OP_WRITE_COUNTER = 0x10,
	APR_OP_WRITE_KERNEL_EVENT_QUEUE,
	/* store into the title's memory */
	APR_OP_WRITE_ADDRESS = 0x18,
	APR_OP_WRITE_ADDRESS_FROM_COUNTER,
	APR_OP_WRITE_ADDRESS_FROM_COUNTER_PAIR,
	APR_OP_WRITE_ADDRESS_FROM_TIME_COUNTER,
	/* read files */
	APR_OP_READ_FILE = 0x20,
	APR_OP_READ_FILE_SCATTER,
	APR_OP_READ_FILE_GATHER,
	APR_OP_READ_FILE_GATHER_SCATTER,
	APR_OP_RESET_GATHER_SCATTER_STATE,
	/* map memory */
	APR_OP_MAP_BEGIN = 0x28,
	APR_OP_MAP_DIRECT_BEGIN,
	APR_OP_MAP_END,
	/* AMM commands (title F): records private to Ariel, sizes 3, 4 and 3 words. The compact
	 * encoding (v1): page numbers address >> 14 and size >> 14 (each <= 0x3C0000000, 34 bits;
	 * high 2 bits in own) and the protection in own; see ampr.c */
	APR_OP_AMM_MAP_AS_PRT = 0x38,
	APR_OP_AMM_ALLOCATE_PA_FOR_PRT,
	APR_OP_AMM_UNMAP_TO_PRT,
	/* nothing to run */
	APR_OP_PUSH_MARKER = 0x30,
	APR_OP_POP_MARKER,
	APR_OP_SET_MARKER,
	APR_OP_NOP,
};

#define APR_HEAD_W(op, words, own) ((uint32_t)(op) | (uint32_t)(words) << 6 | (uint32_t)(own) << 11)
#define APR_HEAD(op, type) APR_HEAD_W(op, sizeof(type) / 4, 0)
#define APR_OP(head) ((head) & 0x3F)
#define APR_WORDS(head) (((head) >> 6) & 0x1F)
#define APR_OWN(head) ((head) >> 11)
#define APR_MAX_WORDS 16        /* the longest record: a marker or a Nop of 64 bytes */

struct apr_read_file {
	uint32_t head;          /* APR_HEAD(APR_OP_READ_FILE, ...): 8 words */
	uint32_t file_id;
	uint64_t dst, size, offset;
};
_Static_assert(sizeof(struct apr_read_file) == 32, "8 words");

struct apr_write_equeue {
	uint32_t head;          /* APR_HEAD(APR_OP_WRITE_KERNEL_EVENT_QUEUE, ...): 6 words */
	int32_t ident;
	uint64_t equeue, data;
};
_Static_assert(sizeof(struct apr_write_equeue) == 24, "6 words");

/*
 * The records of lot 7. Sizes in words; "a" is an address libSceAmpr accepted: not null, a multiple
 * of 8, at most APR_ADDRESS_MAX, so a >> 3 fits 45 bits: own bits 15:3 hold a >> 35 and w1 holds
 * (uint32_t)(a >> 3). The low three own bits are the record's.
 *
 * WRITE_ADDRESS                   2, 3 or 4: own bit 0 at_start, bits 2:1 value & 3; a;
 *                                 w2 = (uint32_t)(value >> 2), w3 = value >> 34
 * WRITE_ADDRESS_FROM_TIME_COUNTER 2: own bit 0 at_start; a
 * WRITE_ADDRESS_FROM_COUNTER,     2: own bit 0 at_start, bits 2:1 the counter (0 to 3); a
 * ..._FROM_COUNTER_PAIR           3: own bit 0 at_start; a; w2 the counter (for the pair, the first)
 * WAIT_ON_ADDRESS                 2, 3 or 4: own bits 2:0 compare; a; w2, w3 the reference, low
 *                                 word first (absent words are zero)
 * WRITE_COUNTER                   own bit 0 at_start, bits 7:1 counter;
 *                                 1: own bits 19:8 the value, access 1 (32 bits), operation 0 (store)
 *                                 2 or 3: own bits 10:8 access, bits 13:11 operation; w1, w2 the
 *                                 value cut to the field's width, low word first
 * WAIT_ON_COUNTER                 own bits 7:0 counter, bits 10:8 compare;
 *                                 1: own bits 18:11 the reference, access 1, no mask
 *                                 else own bits 13:11 access, bit 14 a mask is given;
 *                                 2: w1 the reference, or reference | mask << 16 with a mask
 *                                 3: w1, w2 the reference, or w1 reference, w2 mask with a mask
 *                                 5: w1, w2 the reference, w3, w4 the mask
 * NOP                             1 to 16: own bits 3:0 the type ConstructNop was given; the
 *                                 payload words follow
 * SET_MARKER, PUSH_MARKER         2 to 16: own bit 0 a colour follows the head, bit 1 the record
 *                                 continues the text of the one before; the text, zero padded
 * POP_MARKER                      1
 * READ_FILE_GATHER                2: own the offset (up to 0x3FFFF); w1 size - 1
 *                                 3: own the offset >> 32; w1 size - 1, w2 (uint32_t)offset
 * READ_FILE_SCATTER               3: own dst >> 32; w1 (uint32_t)dst, w2 size - 1
 * READ_FILE_GATHER_SCATTER        4 or 5: as SCATTER, then w3 (uint32_t)offset, w4 offset >> 32
 * RESET_GATHER_SCATTER_STATE      1
 * MAP_BEGIN                       3: own bits 1:0 (address >> 14) >> 32, bits 3:2 (size >> 14) >> 32;
 *                                 w1 (uint32_t)(address >> 14), w2 (uint32_t)(size >> 14)
 * MAP_DIRECT_BEGIN                4: as MAP_BEGIN, then w3 (uint32_t)(offset >> 14), own bits 20:4
 *                                 (offset >> 14) >> 32
 * MAP_END                         1
 *
 * The two map records do not carry the memory type and the protection: the 12 and 16 bytes the
 * stand-in measures do not hold them next to two or three page numbers, and nothing runs these
 * records yet (kernel_apr.c stops the run on them). The call trace has both values.
 */
#define APR_ADDRESS_MAX 0xEFFFFFFFFFF8ull       /* the stand-in's bound for every written or waited address */
#define APR_USER_LIMIT 0xF00000000000ull        /* AnyPS5 Export.cpp:179: where a read's destination ends */
#define APR_OWN_AT_START 1u

#define APR_ADDR_OWN(a, low3) ((uint32_t)((uint64_t)(a) >> 35) << 3 | (uint32_t)(low3))
#define APR_ADDR_W1(a) ((uint32_t)((uint64_t)(a) >> 3))

static inline uint64_t apr_addr(uint32_t head, uint32_t w1)
{
	return ((uint64_t)(APR_OWN(head) >> 3 & 0x1FFF) << 32 | w1) << 3;
}

/* 1 when b was made an AMM command buffer (sceAmprAmmCommandBufferConstructor) and not destroyed
 * since: ampr.c keeps the set, as the stand-in module does; kernel_apr.c's submit stops on one */
int ampr_is_amm_buffer(const struct apr_cmdbuf *b);

/* AMM execution (ampr.c / kernel_apr.c): the three AMM records and the synchronous runner. */
int ariel_amm_map_as_prt(uint64_t address, uint64_t size);
int ariel_amm_allocate_pa_for_prt(uint64_t address, uint64_t size, int32_t type, int32_t protection);
int ariel_amm_unmap_to_prt(uint64_t address, uint64_t size);
int ariel_apr_run_amm(const void *bytes, uint32_t len, uint32_t priority);

#endif
