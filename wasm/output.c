/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* Inverse Burrows-Wheeler transform, run-length decoding and CRC. */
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
static uint8_t bytes[MAX_BLOCK_SIZE + WORD_PADDING];
static struct { uint32_t entry, at, length, next; } pieces[MAX_PIECES];
static unsigned block_length, block_position, repeats, run_written, crc;
static uint8_t repeated;

uint32_t output_crc(void) { return crc_value(crc); }

/* Row i of the sorted rotations ends with byte links[i], and rows that start with the same byte keep that order. So the
   k-th occurrence of a byte leads to the k-th row that starts with it: note each row's number there. */
PHASE void link_block(const struct block *block) {
  uint32_t next[256], total = 0;
  for (unsigned value = 0; value < 256; value++) { next[value] = total; total += block->counts[value]; }
  for (unsigned i = 0; i < block->size; i++) links[next[links[i] & 255]++] |= i << 8;
}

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
      *(unaligned_u64 *)(bytes + position + k) = *(const unaligned_u64 *)(from + k);
    position += length;
  }
  return true;
}

void begin_output(const struct block *block) {
  prepare_crc();
  block_length = block->size;
  block_position = repeats = run_written = 0;
  crc = CRC_START;
  uint32_t entry = links[block->origin];
  if (block_length >= SMALL_BLOCK && walk_pieces(entry >> 8, block_length)) return;
  for (unsigned i = 0; i < block_length; i++) bytes[i] = entry = links[entry >> 8];
}

/* A run is four equal bytes and a count of further ones. `block_position` is always where a run may begin, and
   `run_written` counts its bytes that fitted into the previous output. */
int write_output(unsigned char *output, unsigned capacity, unsigned *length) {
  const uint8_t *in = bytes + block_position, *limit = bytes + block_length;
  unsigned char *out = output, *end = output + capacity;
  int status = 1;
  for (;;) {
    if (repeats) {
      unsigned count = repeats < (unsigned)(end - out) ? repeats : (unsigned)(end - out);
      for (unsigned i = 0; i < count; i += 8) *(unaligned_u64 *)(out + i) = repeated * ONES;
      out += count;
      repeats -= count;
      if (repeats) break;
    }
    while (!run_written && limit - in >= 9 && end - out >= 8) {
      uint64_t equal = equal_neighbours(in);
      if (unlikely(equal & equal >> 8 & equal >> 16)) break;
      *(unaligned_u64 *)out = *(const unaligned_u64 *)in;
      unsigned step = before_last_run(equal);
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
  block_position = in - bytes;
  *length = out - output;
  crc = update_crc(crc, output, *length);
  return status;
}
