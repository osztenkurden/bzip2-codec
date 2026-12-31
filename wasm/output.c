/* Inverse Burrows-Wheeler transform, run-length decoding and CRC. SPDX-License-Identifier: GPL-3.0 */
#include "decoder.h"

/* The block is one long chain through links[], and nearly every step waits for a load from outside the L1 cache.
   Walking several chains at once lets those loads overlap. More chains than this run out of registers. */
#define LANES 8
#define EACH_LANE(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7)
/* An even share of a full block is 112,500 bytes. Rare blocks that need more are walked as one chain. */
#define LANE_CAPACITY (320 * 1024)
#define PIECE_SHIFT 9
#define MAX_PIECES ((MAX_BLOCK_SIZE >> PIECE_SHIFT) + 2)
#define SMALL_BLOCK 4096
/* Entries use 28 bits, so a set top bit can stand for "piece `x & 0xffff` starts here". */
#define START 0x80000000u

static uint8_t lanes[LANES][LANE_CAPACITY];
static uint8_t block[MAX_BLOCK_SIZE + WORD_PADDING];
static struct { uint32_t entry, at, length, next; } pieces[MAX_PIECES];
static unsigned block_length, block_position, repeats, run_written, crc;
static uint8_t repeated;

/* crc_slices[k][x] advances byte x over k more bytes. Entries are byte-swapped to match words as loaded. */
static uint32_t crc_slices[8][256];
static uint32_t swap(uint32_t x) { return x << 24 | (x & 0xff00) << 8 | (x >> 8 & 0xff00) | x >> 24; }
static void prepare_crc(void) {
  if (crc_slices[0][1]) return;
  for (unsigned i = 0; i < 256; i++) {
    uint32_t value = crc_table[i];
    for (unsigned k = 0; k < 8; k++) {
      crc_slices[k][i] = swap(value);
      value = value << 8 ^ crc_table[value >> 24];
    }
  }
}
PHASE static void update_crc(const uint8_t *bytes, unsigned length) {
  uint32_t state = crc;
  for (; length >= 8; length -= 8, bytes += 8) {
    uint64_t x = *(const unaligned_u64 *)bytes ^ state;
#define SLICE(i) crc_slices[7 - (i)][x >> (i) * 8 & 255]
    state = SLICE(0) ^ SLICE(1) ^ SLICE(2) ^ SLICE(3) ^ SLICE(4) ^ SLICE(5) ^ SLICE(6) ^ SLICE(7);
#undef SLICE
  }
  while (length--) state = state >> 8 ^ crc_slices[0][(state ^ *bytes++) & 255];
  crc = state;
}
uint32_t output_crc(void) { return ~swap(crc); }

/* Only the chain's first entry is known, but it can be entered anywhere: cut it into pieces that start at evenly
   spaced entries. Each piece ends where another starts, which gives their order. */
PHASE static bool walk_pieces(uint32_t first, unsigned size) {
  unsigned count = ((size - 1) >> PIECE_SHIFT) + 1, first_piece = first >> PIECE_SHIFT;
  for (unsigned i = 0; i < count; i++) {
    pieces[i].entry = links[i << PIECE_SHIFT];
    links[i << PIECE_SHIFT] = START | i;
  }
  if (first & ((1u << PIECE_SHIFT) - 1)) {
    first_piece = count++;
    pieces[first_piece].entry = links[first];
    links[first] = START | first_piece;
  }

  /* Lanes advance in step, so `column` is the position in each of them. Idle ones circle in an extra entry. */
  const uint32_t idle = size << 8;
  links[size] = idle;
  uint32_t current[LANES];
  unsigned started = 0, active = 0, column = 0;
#define BEGIN(lane, entry_)                             \
  if (started < count) {                                \
    current[lane] = started;                            \
    entry_ = pieces[started].entry;                     \
    lanes[lane][column] = entry_;                       \
    pieces[started++].at = (uint32_t)&lanes[lane][column]; \
    active++;                                           \
  } else entry_ = idle;
#define LOAD(lane) uint32_t entry##lane; BEGIN(lane, entry##lane)
#define STEP(lane) entry##lane = links[entry##lane >> 8]; lanes[lane][column] = entry##lane;
#define ANY(lane) | entry##lane
#define TURN(lane)                                                              \
  if (entry##lane & START) {                                                    \
    uint32_t piece = current[lane];                                             \
    pieces[piece].length = (uint32_t)&lanes[lane][column] - pieces[piece].at;   \
    pieces[piece].next = entry##lane & 0xffff;                                  \
    active--;                                                                   \
    BEGIN(lane, entry##lane)                                                    \
  }
  EACH_LANE(LOAD)
  while (active && ++column < LANE_CAPACITY - WORD_PADDING) {
    EACH_LANE(STEP)
    if (unlikely((0 EACH_LANE(ANY)) & START)) { EACH_LANE(TURN) }
  }

  if (active) {
    for (unsigned i = 0; i < count; i++) links[i == first_piece ? first : i << PIECE_SHIFT] = pieces[i].entry;
    return false;
  }
  /* A block that repeats itself is several equal chains, and this one comes round more than once. */
  unsigned position = 0;
  for (unsigned i = first_piece; position < size; i = pieces[i].next) {
    const uint8_t *from = (const uint8_t *)pieces[i].at;
    unsigned length = pieces[i].length < size - position ? pieces[i].length : size - position;
    for (unsigned k = 0; k < length; k += 8)
      *(unaligned_u64 *)(block + position + k) = *(const unaligned_u64 *)(from + k);
    position += length;
  }
  return true;
}

void begin_output(struct decoder_state *ds) {
  prepare_crc();
  block_length = ds->block_size;
  block_position = repeats = run_written = 0;
  crc = ~0u;
  uint32_t entry = ds->rle_index;
  /* decode() leaves a derandomized block in order already. */
  if (!ds->rand && block_length >= SMALL_BLOCK && walk_pieces(entry >> 8, block_length)) return;
  for (unsigned i = 0; i < block_length; i++) block[i] = entry = links[entry >> 8];
}

/* A run is four equal bytes and a count of further ones. `block_position` is always where a run may begin, and
   `run_written` counts its bytes that fitted into the previous output. */
int write_output(unsigned char *output, unsigned capacity, unsigned *length) {
  const uint64_t ones = 0x0101010101010101ull;
  const uint8_t *in = block + block_position, *limit = block + block_length;
  unsigned char *out = output, *end = output + capacity;
  int status = 1;
  for (;;) {
    if (repeats) {
      unsigned count = repeats < (unsigned)(end - out) ? repeats : (unsigned)(end - out);
      for (unsigned i = 0; i < count; i += 8) *(unaligned_u64 *)(out + i) = repeated * ones;
      out += count;
      repeats -= count;
      if (repeats) break;
    }
    while (!run_written && limit - in >= 9 && end - out >= 8) {
      uint64_t word = *(const unaligned_u64 *)in, difference = word ^ *(const unaligned_u64 *)(in + 1);
      /* The top bit of each byte that equals the one after it. Three in a row are a run. */
      uint64_t equal = ~(((difference & 127 * ones) + 127 * ones) | difference | 127 * ones);
      /* unlikely() takes a long, which has 32 bits here. */
      if (unlikely((equal & equal >> 8 & equal >> 16) != 0)) break;
      *(unaligned_u64 *)out = word;
      /* Stop after the last byte that differs from its successor: equal ones may start a run. */
      unsigned step = 8 - (__builtin_clzll(~equal & 128 * ones) >> 3);
      in += step;
      out += step;
    }
    if (in == limit) { status = 0; break; }

    unsigned run = 1;
    while (run < 4 && in + run < limit && in[run] == *in) run++;
    if (run - run_written > (unsigned)(end - out)) {
      run_written += end - out;
      while (out < end) *out++ = *in;
      break;
    }
    if (run == 4 && in + 4 == limit) return -1;
    for (; run_written < run; run_written++) *out++ = *in;
    run_written = 0;
    if (run == 4) { repeated = *in; repeats = in[4]; in++; }
    in += run;
  }
  block_position = in - block;
  *length = out - output;
  update_crc(output, *length);
  return status;
}
