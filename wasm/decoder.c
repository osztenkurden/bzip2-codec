/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* Freestanding bzip2 block decoder. */
#include "decoder.h"

#define OUTPUT_CAPACITY (1024 * 1024)
_Alignas(16) unsigned char input[INPUT_CAPACITY + INPUT_PADDING];
_Alignas(16) uint32_t links[MAX_BLOCK_SIZE + LINKS_PADDING];
static unsigned char output[OUTPUT_CAPACITY + WORD_PADDING];
static struct block block;
static unsigned output_length;

EXPORT("input") unsigned char *input_pointer(void) { return input; }
EXPORT("output") unsigned char *output_pointer(void) { return output; }
EXPORT("outputLength") unsigned produced(void) { return output_length; }
EXPORT("endPosition") unsigned end(void) { return block.end; }
EXPORT("crc") unsigned stored_crc(void) { return block.crc; }

EXPORT("start") int start(unsigned length, unsigned offset, unsigned maximum) {
  if (length > INPUT_CAPACITY || offset > 7 || maximum == 0 || maximum > MAX_BLOCK_SIZE) return -1;
  memset(input + length, 0, INPUT_PADDING);
  if (!read_symbols(&block, length, offset, maximum)) return -1;
  link_block(&block);
  begin_output(&block);
  return 0;
}

/* Return 0 when complete, 1 when more output is available, -1 on error. */
EXPORT("emit") int emit_output(unsigned capacity) {
  if (!capacity || capacity > OUTPUT_CAPACITY) return -1;
  int status = write_output(output, capacity, &output_length);
  if (status == 0 && output_crc() != block.crc) return -1;
  return status;
}
