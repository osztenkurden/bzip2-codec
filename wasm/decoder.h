/* Shared by the parts of the block decoder: bridge.c, symbols.c and output.c. SPDX-License-Identifier: GPL-3.0 */
#ifndef DECODER_H
#define DECODER_H
#include <string.h>
#include "vendor/common.h"
#include "vendor/decode.h"

#define INPUT_CAPACITY (4 * 1024 * 1024)
/* Zeroes after the input. Damaged data is noticed once per group of 50 codes, each at most 20 bits long. */
#define INPUT_PADDING 256
/* A group can write this far past a full block before its length is checked. */
#define LINKS_PADDING 128
/* Words are stored whole, so the last one can run past the end. */
#define WORD_PADDING 8

/* V8 first runs a quickly compiled, slow version of a function and changes to the optimized one only when the function
   is entered again. Inlined into one large function, the phases would keep all workers on slow code for longer. */
#define PHASE __attribute__((noinline))

typedef uint64_t __attribute__((aligned(1), may_alias)) unaligned_u64;

extern unsigned char input[INPUT_CAPACITY + INPUT_PADDING];
/* The block: one byte per entry after read_symbols(), and the index of the next entry above it after decode(). */
extern uint32_t links[MAX_BLOCK_SIZE + LINKS_PADDING];

/* Read a block of at most `maximum` bytes into links[], from bit `offset` of the first `length` input bytes. */
bool read_symbols(struct decoder_state *ds, unsigned length, unsigned offset, unsigned maximum, unsigned *stored_crc,
                  unsigned *end);

/* Undo the Burrows-Wheeler transform of links[] after decode(). */
void begin_output(struct decoder_state *ds);
/* Undo the run-length encoding: 0 when complete, 1 when `capacity` bytes were written and more follow, -1 on error. */
int write_output(unsigned char *output, unsigned capacity, unsigned *length);
/* CRC of everything written since begin_output(). */
uint32_t output_crc(void);
#endif
