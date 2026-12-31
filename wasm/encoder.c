/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* Freestanding bzip2 block encoder: collects input into a block, then compresses it. */
#include <string.h>
#include "format.h"
#include "sort.h"

#define INPUT_CAPACITY 65536
#define MAX_RUN 259 /* four bytes and a count of up to 255 more */
/* Leaves room for seven spare selectors within the 18,002 that decoders are sure to accept, see write_block(). */
#define MAX_COLLECTED (MAX_BLOCK_SIZE - 300)
#define OUTPUT_CAPACITY (MAX_BLOCK_SIZE + MAX_BLOCK_SIZE / 6)

static uint8_t input[INPUT_CAPACITY + 16];
/* Everything a worker needs to finish a block, sent as it is up to the block's length. */
static struct {
  uint32_t maximum, length, crc, byte, run; /* the last run so far: its byte and length, zero before a new one */
  uint8_t bytes[MAX_BLOCK_SIZE + 16];
} block;
static uint32_t output_length;
static bool full;

/* The sorter's text while sorting, then the compressed block. */
static _Alignas(16) uint8_t output[OUTPUT_CAPACITY];
/* Sorted rows, then symbols: a row makes at most one, so they never overtake the rows still to be read. */
static _Alignas(16) int32_t rows[MAX_BLOCK_SIZE + SORT_SPACE];
#define symbols ((uint16_t *)rows)

/* ---- Run-length encoding ---- */

/* Take bytes until the block is full. A run of four or more becomes four bytes and a count. */
PHASE static unsigned take_input(const uint8_t *in, unsigned count) {
  const uint8_t *start = in, *end = in + count;
  uint8_t *out = block.bytes + block.length, *limit = block.bytes + block.maximum;
  unsigned run = block.run, byte = block.byte;
  while (in < end) {
    if (!run || *in != byte) {
      /* Nothing to continue: copy whole words up to the next run. */
      run = 0;
      while (end - in >= 9 && limit - out >= 8) {
        uint64_t equal = equal_neighbours(in);
        if (unlikely(equal & equal >> 8 & equal >> 16)) break;
        *(unaligned_u64 *)out = *(const unaligned_u64 *)in;
        unsigned step = before_last_run(equal);
        in += step;
        out += step;
      }
    }
    if (!run || run == MAX_RUN) {
      if (out == limit) { full = true; break; }
      *out++ = byte = *in++;
      run = 1;
    } else if (run < 3) {
      if (out == limit) { full = true; break; }
      *out++ = byte;
      in++;
      run++;
    } else if (run == 3) {
      if (limit - out < 2) { full = true; break; }
      *out++ = byte;
      *out++ = 0;
      in++;
      run = 4;
    } else {
      const uint8_t *stop = end - in > MAX_RUN - (int)run ? in + (MAX_RUN - run) : end, *from = in;
      while (stop - in >= 8 && *(const unaligned_u64 *)in == byte * ONES) in += 8;
      while (in < stop && *in == byte) in++;
      run += in - from;
      out[-1] = run - 4;
    }
  }
  block.length = out - block.bytes;
  block.run = run;
  block.byte = byte;
  return in - start;
}

/* ---- Move-to-front ---- */

static uint32_t frequencies[256];
static unsigned origin; /* the row that holds the block as it was */

/* Turn the last column of the sorted rows into symbols and return their number. Zeroes are written as the digits
   1 and 2 of their count, least significant first. `text` holds the rotated block with its last byte before it. */
PHASE static unsigned make_symbols(const uint8_t *text, unsigned size, unsigned original) {
  /* The first eight entries of the list live in a register. */
  static _Alignas(8) uint8_t rest[256 + 8];
  uint64_t front = 0;
  unsigned used = 0;
  for (unsigned value = 0; value < 256; value++) {
    if (!frequencies[value]) continue;
    if (used < 8) front |= (uint64_t)value << used * 8;
    else rest[used - 8] = value;
    used++;
  }

  uint16_t *out = symbols;
  unsigned zeroes = 0;
#define WRITE_ZEROES() for (; zeroes; zeroes = (zeroes - 1) >> 1) *out++ = !(zeroes & 1)
  for (unsigned i = 0; i < size; i++) {
    unsigned row = rows[i];
    if (unlikely(row == original)) origin = i;
    uint8_t value = text[(int)row - 1];
    if (value == (uint8_t)front) { zeroes++; continue; }
    WRITE_ZEROES();
    /* The lowest set bit marks the first byte that equals `value`; a borrow can only set bits above it. */
    uint64_t x = front ^ value * ONES, match = (x - ONES) & ~x & HIGHS;
    if (match) {
      unsigned shift = __builtin_ctzll(match) - 7;
      uint64_t before = (1ull << shift) - 1;
      front = (front & ~(before << 8 | 255)) | (front & before) << 8 | value;
      *out++ = (shift >> 3) + 1;
      continue;
    }
    uint64_t carry = front >> 56;
    front = front << 8 | value;
    for (uint64_t *at = (uint64_t *)rest;; at++) {
      uint64_t word = *at, moved = word << 8 | carry;
      x = word ^ value * ONES;
      match = (x - ONES) & ~x & HIGHS;
      if (match) {
        uint64_t through = match ^ (match - 1); /* all bits up to the matching byte's top one */
        *at = (word & ~through) | (moved & through);
        *out++ = ((uint8_t *)at - rest) + 8 + (__builtin_ctzll(match) >> 3) + 1;
        break;
      }
      *at = moved;
      carry = word >> 56;
    }
  }
  WRITE_ZEROES();
#undef WRITE_ZEROES
  *out++ = used + 1;
  return out - symbols;
}

/* ---- Huffman codes ---- */

/* Longer codes are valid but gain nothing at these sizes, and three of these fit a word with a partial byte. */
#define LONGEST_CODE 17
static struct {
  uint32_t counts[MAX_ALPHA_SIZE + 1];
  uint16_t order[MAX_ALPHA_SIZE]; /* symbols from rare to frequent, kept to start the next sort */
  uint8_t lengths[MAX_ALPHA_SIZE + 1];
  uint32_t codes[MAX_ALPHA_SIZE]; /* the code above five bits of length */
} trees[MAX_TREES];
static uint8_t selectors[MAX_GROUPS + 8];

/* Optimal code lengths by merging the two lightest nodes, then shortened where they exceed `longest`. Every symbol
   needs a code: a higher `scale` makes the unused ones lighter than the used, and their codes longer. Returns the bits
   for the tree and everything it codes. */
static unsigned make_lengths(unsigned t, unsigned alphabet, unsigned scale, unsigned longest, uint8_t *lengths) {
  const uint32_t *counts = trees[t].counts;
  uint16_t *order = trees[t].order;
  uint32_t weight[2 * MAX_ALPHA_SIZE];
  uint16_t parent[2 * MAX_ALPHA_SIZE];
  uint8_t depth[2 * MAX_ALPHA_SIZE];
#define WEIGHT(symbol) (counts[symbol] * scale + 1)
  for (unsigned i = 1; i < alphabet; i++) {
    unsigned symbol = order[i], w = WEIGHT(symbol), k = i;
    for (; k && WEIGHT(order[k - 1]) > w; k--) order[k] = order[k - 1];
    order[k] = symbol;
  }
  for (unsigned i = 0; i < alphabet; i++) weight[i] = WEIGHT(order[i]);
#undef WEIGHT

  unsigned leaf = 0, node = alphabet, next = alphabet, root = 2 * alphabet - 2;
  for (; next <= root; next++) {
    unsigned sum = 0;
    for (unsigned k = 0; k < 2; k++) {
      unsigned lightest = node == next || (leaf < alphabet && weight[leaf] <= weight[node]) ? leaf++ : node++;
      sum += weight[lightest];
      parent[lightest] = next;
    }
    weight[next] = sum;
  }
  unsigned per_length[LONGEST_CODE + 1] = {0};
  depth[root] = 0;
  for (unsigned i = root; i--;) {
    depth[i] = depth[parent[i]] + 1;
    if (i < alphabet) per_length[depth[i] < longest ? depth[i] : longest]++;
  }
  /* Cut codes can overlap. Each step splits a shorter code in two and gives one half to an overlapping one. */
  unsigned space = 0;
  for (unsigned k = 1; k <= longest; k++) space += per_length[k] << (longest - k);
  for (; space > 1u << longest; space--) {
    unsigned k = longest - 1;
    while (!per_length[k]) k--;
    per_length[k]--;
    per_length[k + 1] += 2;
    per_length[longest]--;
  }
  for (unsigned k = longest, i = 0; k; k--)
    for (unsigned n = per_length[k]; n--;) lengths[order[i++]] = k;

  unsigned bits = 5 + alphabet + counts[0] * lengths[0];
  for (unsigned s = 1; s < alphabet; s++) {
    unsigned a = lengths[s - 1], b = lengths[s];
    bits += counts[s] * b + 2 * (a > b ? a - b : b - a);
  }
  return bits;
}

/* The bits a tree itself takes matter in well-compressed blocks: try a few ways to save them. */
static void make_final_lengths(unsigned t, unsigned alphabet) {
  static const uint8_t scales[] = {16, 1, 4, 1}, limits[] = {17, 17, 15, 12};
  uint8_t lengths[MAX_ALPHA_SIZE];
  unsigned least = ~0u;
  for (unsigned i = 0; i < sizeof(scales); i++) {
    unsigned bits = make_lengths(t, alphabet, scales[i], limits[i], lengths);
    if (bits < least) { least = bits; memcpy(trees[t].lengths, lengths, alphabet); }
  }
}

/* Give every group of 50 symbols the tree that codes it shortest, and count what each tree codes. Lengths of all six
   trees are added at once: a group takes at most 1000 bits, which fits ten. Returns the total. */
PHASE static unsigned choose_trees(unsigned groups, unsigned every, unsigned tree_count, unsigned alphabet) {
  uint64_t costs[MAX_ALPHA_SIZE + 1];
  for (unsigned s = 0; s <= alphabet; s++) {
    uint64_t packed = 0;
    for (unsigned t = tree_count; t--;) packed = packed << 10 | trees[t].lengths[s];
    costs[s] = packed;
  }
  for (unsigned t = 0; t < tree_count; t++) memset(trees[t].counts, 0, sizeof(trees[t].counts));
  unsigned total = 0;
  for (unsigned group = 0; group < groups; group += every) {
    const uint16_t *at = symbols + group * GROUP_SIZE;
    uint64_t sum = 0;
    for (unsigned i = 0; i < GROUP_SIZE; i++) sum += costs[at[i]];
    unsigned best = 0, cost = sum & 1023;
    for (unsigned t = 1; t < tree_count; t++) {
      unsigned other = sum >> t * 10 & 1023;
      best = other < cost ? t : best;
      cost = other < cost ? other : cost;
    }
    total += cost;
    selectors[group] = best;
    uint32_t *counts = trees[best].counts;
    for (unsigned i = 0; i < GROUP_SIZE; i++) counts[at[i]]++;
  }
  return total;
}

/* Returns the number of trees and leaves the size of all coded symbols in `bits`. */
static unsigned make_trees(unsigned count, unsigned alphabet, unsigned *bits) {
  unsigned groups = (count + GROUP_SIZE - 1) / GROUP_SIZE;
  unsigned tree_count = count < 200 ? 2 : count < 600 ? 3 : count < 1200 ? 4 : count < 2400 ? 5 : 6;
  /* An extra symbol without cost fills the last group. */
  for (unsigned i = count; i < groups * GROUP_SIZE; i++) symbols[i] = alphabet;

  /* Start with trees that each prefer an equal share of the symbols, by value: small ones follow regular text. */
  uint32_t *counts = trees[0].counts;
  memset(counts, 0, sizeof(trees[0].counts));
  for (unsigned i = 0; i < count; i++) counts[symbols[i]]++;
  for (unsigned t = 0, s = 0, left = count; t < tree_count; t++) {
    unsigned share = left / (tree_count - t), taken = 0, from = s;
    while (s < alphabet && (taken < share || s == from)) taken += counts[s++];
    left -= taken;
    for (unsigned k = 0; k < alphabet; k++) {
      trees[t].lengths[k] = k >= from && k < s ? 1 : 15;
      trees[t].order[k] = k;
    }
    trees[t].lengths[alphabet] = 0;
  }
  /* Early passes look at a part of the groups, which is faster and no worse. */
  static const uint8_t strides[] = {4, 4, 4, 2, 2, 2, 1, 1};
  for (unsigned pass = 0; pass < sizeof(strides); pass++) {
    choose_trees(groups, groups > 256 ? strides[pass] : 1, tree_count, alphabet);
    for (unsigned t = 0; t < tree_count; t++) {
      if (pass + 2 < sizeof(strides)) make_lengths(t, alphabet, 16, LONGEST_CODE, trees[t].lengths);
      else make_final_lengths(t, alphabet);
    }
  }
  *bits = choose_trees(groups, 1, tree_count, alphabet);
  return tree_count;
}

/* ---- Output ---- */

struct writer { uint8_t *at; uint64_t bits; unsigned count; };
/* flush() leaves up to 7 bits and stores up to 64. */
static inline void put(struct writer *w, unsigned count, uint64_t value) { w->bits = w->bits << count | value; w->count += count; }
static inline void flush(struct writer *w) {
  *(unaligned_u64 *)w->at = swap_bytes(w->bits << 1 << (63 - w->count));
  w->at += w->count >> 3;
  w->count &= 7;
}

PHASE static uint8_t *write_symbols(struct writer w, unsigned groups, unsigned count) {
  const uint16_t *at = symbols;
  for (unsigned group = 0; group < groups; group++) {
    const uint32_t *codes = trees[selectors[group]].codes;
    const uint16_t *end = group + 1 < groups ? at + GROUP_SIZE : symbols + count;
#define PUT() { uint32_t code = codes[*at++]; put(&w, code & 31, code >> 5); }
    for (; end - at >= 3;) { PUT() PUT() PUT() flush(&w); }
    while (at < end) { PUT() flush(&w); }
#undef PUT
  }
  return w.at;
}

static unsigned write_block(uint32_t crc, unsigned count) {
  unsigned bits, alphabet = symbols[count - 1] + 1, groups = (count + GROUP_SIZE - 1) / GROUP_SIZE;
  unsigned tree_count = make_trees(count, alphabet, &bits);

  /* Selectors name trees by their place in a move-to-front list, written in unary. */
  uint8_t places[MAX_TREES] = {0, 1, 2, 3, 4, 5};
  for (unsigned group = 0; group < groups; group++) {
    unsigned t = selectors[group], place = 0, previous = t;
    while (places[place] != t) { unsigned x = places[place]; places[place++] = previous; previous = x; }
    places[place] = previous;
    output[OUTPUT_CAPACITY - MAX_GROUPS + group] = place;
    bits += place + 1;
  }
  uint32_t rows_used = 0;
  uint16_t columns[16] = {0};
  for (unsigned value = 0; value < 256; value++)
    if (frequencies[value]) { columns[value >> 4] |= 0x8000 >> (value & 15); rows_used |= 0x8000 >> (value >> 4); }
  bits += 48 + 32 + 1 + 24 + 16 + 16 * __builtin_popcount(rows_used) + 3 + 15;
  for (unsigned t = 0; t < tree_count; t++) {
    const uint8_t *lengths = trees[t].lengths;
    bits += 5 + alphabet;
    for (unsigned s = 1; s < alphabet; s++) bits += 2 * (lengths[s] > lengths[s - 1] ? lengths[s] - lengths[s - 1] : lengths[s - 1] - lengths[s]);
  }
  /* Blocks need not end at a byte, but then the next one would have to be shifted. Decoders ignore selectors that no
     group uses, and repeating the last one takes a single bit. */
  unsigned spare = -bits & 7;

  struct writer w = { output, 0, 0 };
  put(&w, 48, 0x314159265359); flush(&w);
  put(&w, 32, crc); flush(&w);
  put(&w, 25, origin); put(&w, 16, rows_used); flush(&w);
  for (unsigned row = 0; row < 16; row++) if (columns[row]) { put(&w, 16, columns[row]); flush(&w); }
  put(&w, 3, tree_count); put(&w, 15, groups + spare); flush(&w);
  for (unsigned group = 0; group < groups; group++) {
    unsigned place = output[OUTPUT_CAPACITY - MAX_GROUPS + group];
    put(&w, place + 1, (2u << place) - 2);
    flush(&w);
  }
  put(&w, spare, 0); flush(&w);
  for (unsigned t = 0; t < tree_count; t++) {
    const uint8_t *lengths = trees[t].lengths;
    unsigned length = lengths[0], code = 0;
    put(&w, 5, length);
    for (unsigned s = 0; s < alphabet; s++) {
      for (; length < lengths[s]; length++) { put(&w, 2, 2); flush(&w); }
      for (; length > lengths[s]; length--) { put(&w, 2, 3); flush(&w); }
      put(&w, 1, 0); flush(&w);
    }
    /* Codes of one length are consecutive, in the order of their symbols. */
    for (unsigned k = 1; k <= LONGEST_CODE; k++, code <<= 1)
      for (unsigned s = 0; s < alphabet; s++) if (lengths[s] == k) trees[t].codes[s] = code++ << 5 | k;
  }
  return write_symbols(w, groups, count) - output;
}

/* ---- Exports ---- */

EXPORT("init") int init(unsigned size) {
  if (!size || size > MAX_BLOCK_SIZE) return -1;
  prepare_crc();
  block.maximum = size < MAX_COLLECTED ? size : MAX_COLLECTED;
  block.length = block.run = block.byte = output_length = 0;
  block.crc = CRC_START;
  full = false;
  return 0;
}
EXPORT("input") uint8_t *input_pointer(void) { return input; }
EXPORT("ready") unsigned block_ready(void) { return full; }
EXPORT("output") uint8_t *output_pointer(void) { return output; }
EXPORT("crc") unsigned block_crc(void) { return crc_value(block.crc); }
EXPORT("snapshot") void *snapshot_pointer(void) { return &block; }
EXPORT("snapshotCapacity") unsigned snapshot_capacity(void) { return offsetof(__typeof__(block), bytes) + MAX_BLOCK_SIZE; }

EXPORT("save") int save_block(void) {
  if (!block.length || output_length) return -1;
  return offsetof(__typeof__(block), bytes) + block.length;
}
/* Continue with a block that was copied to snapshot() from another instance. */
EXPORT("restore") int restore_block(unsigned length) {
  if (!block.length || block.maximum > MAX_COLLECTED || block.length > block.maximum || block.run > MAX_RUN ||
      length != offsetof(__typeof__(block), bytes) + block.length) return -1;
  prepare_crc();
  output_length = 0;
  full = true;
  return 0;
}

/* Returns the number of bytes taken, fewer than `length` only once the block is full. */
EXPORT("collect") int collect_input(unsigned offset, unsigned length) {
  if (!block.maximum || full || output_length || offset > INPUT_CAPACITY || length > INPUT_CAPACITY - offset) return -1;
  unsigned taken = take_input(input + offset, length);
  block.crc = update_crc(block.crc, input + offset, taken);
  return taken;
}

/* Returns the number of bytes written to output(): whole bytes, so blocks can be joined as they are. */
EXPORT("encode") int encode_block(void) {
  if (!block.length || output_length) return -1;
  unsigned size = block.length;
  uint8_t *text = output + 16;
  unsigned original = sort_rotations(block.bytes, text, rows, size, frequencies);
  text[-1] = text[size - 1];
  unsigned count = make_symbols(text, size, original);
  return output_length = write_block(crc_value(block.crc), count);
}
