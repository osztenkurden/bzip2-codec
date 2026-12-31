/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* Limits of the bzip2 format and helpers shared by the encoder and the decoder. */
#ifndef FORMAT_H
#define FORMAT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_BLOCK_SIZE 900000
#define GROUP_SIZE 50                        /* symbols per selector */
#define MIN_TREES 2
#define MAX_TREES 6
#define MIN_CODE_LENGTH 1
#define MAX_CODE_LENGTH 20
#define MAX_ALPHA_SIZE 258                   /* two run digits, 255 move-to-front indices and the end of block */
#define MAX_SELECTORS 32767                  /* the field has 15 bits */
#define MAX_GROUPS (MAX_BLOCK_SIZE / GROUP_SIZE + 1) /* with the end-of-block symbol */

#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define EXPORT(name) __attribute__((export_name(name)))
/* V8 first runs a quickly compiled, slow version of a function and changes to the optimized one only when the function
   is entered again. Inlined into one large function, the phases would keep all workers on slow code for longer. */
#define PHASE __attribute__((noinline))

typedef uint64_t __attribute__((aligned(1), may_alias)) unaligned_u64;
#define ONES 0x0101010101010101ull
#define HIGHS 0x8080808080808080ull

static inline uint64_t swap_bytes(uint64_t x) {
  x = x << 32 | x >> 32;
  x = (x & 0x0000ffff0000ffffull) << 16 | (x >> 16 & 0x0000ffff0000ffffull);
  return (x & 0x00ff00ff00ff00ffull) << 8 | (x >> 8 & 0x00ff00ff00ff00ffull);
}
/* The top bit of each byte of `word` that equals the byte after it in memory. Reads nine bytes. */
static inline uint64_t equal_neighbours(const uint8_t *at) {
  uint64_t difference = *(const unaligned_u64 *)at ^ *(const unaligned_u64 *)(at + 1);
  return ~(((difference & ~HIGHS) + ~HIGHS) | difference | ~HIGHS);
}
/* Given equal_neighbours() without three set bits in a row, the bytes up to the last that differs from its successor:
   the equal ones after it may start a run. */
static inline unsigned before_last_run(uint64_t equal) { return 8 - (__builtin_clzll(~equal & HIGHS) >> 3); }

/* CRC-32 with polynomial 0x04c11db7, most significant bit first. The state is kept byte-swapped, which makes it the
   low half of a word as loaded from memory. crc_slices[k][x] advances byte x over k more bytes. */
#define CRC_START 0xffffffffu
static uint32_t crc_slices[8][256];
static void prepare_crc(void) {
  if (crc_slices[0][1]) return;
  for (unsigned byte = 0; byte < 256; byte++) {
    uint32_t value = byte << 24;
    for (unsigned k = 0; k < 8; k++) {
      for (unsigned bit = 0; bit < 8; bit++) value = value << 1 ^ (value >> 31 ? 0x04c11db7 : 0);
      crc_slices[k][byte] = __builtin_bswap32(value);
    }
  }
}
PHASE static uint32_t update_crc(uint32_t state, const uint8_t *bytes, unsigned length) {
  for (; length >= 8; length -= 8, bytes += 8) {
    uint64_t x = *(const unaligned_u64 *)bytes ^ state;
#define SLICE(i) crc_slices[7 - (i)][x >> (i) * 8 & 255]
    state = SLICE(0) ^ SLICE(1) ^ SLICE(2) ^ SLICE(3) ^ SLICE(4) ^ SLICE(5) ^ SLICE(6) ^ SLICE(7);
#undef SLICE
  }
  while (length--) state = state >> 8 ^ crc_slices[0][(state ^ *bytes++) & 255];
  return state;
}
static inline uint32_t crc_value(uint32_t state) { return ~__builtin_bswap32(state); }
#endif
