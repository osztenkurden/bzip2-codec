/* Freestanding block decoder with lbzip2's inverse transform setup. SPDX-License-Identifier: GPL-3.0 */
#include "decoder.h"

#define EXPORT(name) __attribute__((export_name(name)))
#define OUTPUT_CAPACITY (1024 * 1024)
_Alignas(16) unsigned char input[INPUT_CAPACITY + INPUT_PADDING];
_Alignas(16) uint32_t links[MAX_BLOCK_SIZE + LINKS_PADDING];
static unsigned char output[OUTPUT_CAPACITY + WORD_PADDING];
static struct decoder_state decoder = { .tt = links };
static unsigned end_position, output_length, expected_crc;

void *memcpy(void *dst, const void *src, size_t n) {
  unsigned char *d = dst; const unsigned char *s = src;
  for (size_t i = 0; i < n; i++) d[i] = s[i];
  return dst;
}
void *memset(void *dst, int value, size_t n) {
  unsigned char *d = dst;
  for (size_t i = 0; i < n; i++) d[i] = value;
  return dst;
}
_Noreturn void abort(void) { __builtin_trap(); }

EXPORT("input") unsigned char *input_pointer(void) { return input; }
EXPORT("output") unsigned char *output_pointer(void) { return output; }
EXPORT("outputLength") unsigned produced(void) { return output_length; }
EXPORT("endPosition") unsigned end(void) { return end_position; }
EXPORT("crc") unsigned stored_crc(void) { return expected_crc; }

PHASE static void link_block(void) { decode(&decoder); }

EXPORT("start") int start(unsigned length, unsigned offset, unsigned maximum) {
  if (length > INPUT_CAPACITY || offset > 7 || maximum == 0 || maximum > MAX_BLOCK_SIZE) return -1;
  memset(input + length, 0, INPUT_PADDING);
  if (!read_symbols(&decoder, length, offset, maximum, &expected_crc, &end_position)) return -1;
  link_block();
  begin_output(&decoder);
  return 0;
}

/* Return 0 when complete, 1 when more output is available, -1 on error. */
EXPORT("emit") int emit_output(unsigned capacity) {
  if (!capacity || capacity > OUTPUT_CAPACITY) return -1;
  int status = write_output(output, capacity, &output_length);
  if (status == 0 && output_crc() != expected_crc) return -1;
  return status;
}
