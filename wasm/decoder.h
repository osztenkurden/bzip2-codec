/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* Shared by the parts of the block decoder: decoder.c, symbols.c and output.c. */
#ifndef DECODER_H
#define DECODER_H
#include <string.h>
#include "format.h"

#define INPUT_CAPACITY (4 * 1024 * 1024)
/* Zeroes after the input. Damaged data is noticed once per group of 50 codes, each at most 20 bits long. */
#define INPUT_PADDING 256
/* A group can write this far past a full block before its length is checked. */
#define LINKS_PADDING 128
/* Words are stored whole, so the last one can run past the end. */
#define WORD_PADDING 8

extern unsigned char input[INPUT_CAPACITY + INPUT_PADDING];
/* The block: one byte per entry after read_symbols(), and the index of the next entry above it after link_block(). */
extern uint32_t links[MAX_BLOCK_SIZE + LINKS_PADDING];

struct block {
  uint32_t counts[256];  /* how often each byte occurs */
  uint32_t size, origin;  /* the row of the sorted rotations that holds the block itself */
  uint32_t crc, end;     /* as stored, and the bit after the block */
};

/* Read a block of at most `maximum` bytes into links[], from bit `offset` of the first `length` input bytes. */
bool read_symbols(struct block *block, unsigned length, unsigned offset, unsigned maximum);

/* Prepare links[] for the inverse Burrows-Wheeler transform. */
void link_block(const struct block *block);
/* Undo the transform. */
void begin_output(const struct block *block);
/* Undo the run-length encoding: 0 when complete, 1 when `capacity` bytes were written and more follow, -1 on error. */
int write_output(unsigned char *output, unsigned capacity, unsigned *length);
/* CRC of everything written since begin_output(). */
uint32_t output_crc(void);
#endif
