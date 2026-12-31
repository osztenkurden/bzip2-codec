/* Block header, Huffman codes and move-to-front list. SPDX-License-Identifier: GPL-3.0
   The table layout and the lookup of long codes follow lbzip2's decode.c. */
#include "decoder.h"

#define LOOKUP_BITS 10
#define BATCH 5 /* codes read per refill */
_Static_assert(GROUP_SIZE % BATCH == 0 && BATCH * LOOKUP_BITS <= 56, "a refill has to cover a batch of short codes");

/* What a code stands for. Bits 0-4 hold its length in the lookup table and are zero in `symbols`. */
#define INDEX_SHIFT 5     /* bits 5-12: move-to-front index, zero for a run digit */
#define DIGIT_SHIFT 13    /* bits 13-14: run digit, 1 or 2 */
#define SPECIAL 0x8000u   /* a code longer than LOOKUP_BITS, whose length is at least bits 0-4 */
#define END 0xE000u       /* end of block */

struct tree {
  uint16_t lookup[1 << LOOKUP_BITS];
  uint32_t end[MAX_CODE_LENGTH + 1];    /* the first 20-bit prefix after all codes of up to k bits */
  uint16_t shorter[MAX_CODE_LENGTH + 2]; /* the number of codes with fewer than k bits */
  uint16_t symbols[MAX_ALPHA_SIZE];     /* ordered by code */
  bool complete;
};
static struct tree trees[MAX_TREES];
static uint8_t selectors[MAX_SELECTORS];

/* Entries 8-255 of the move-to-front list; the first eight live in a register. Moves are rounded up to a few fixed
   lengths, which overwrites what lies below entry 8. */
#define ORDER_SCRATCH 256
static uint8_t order_storage[ORDER_SCRATCH + 256];
#define order (order_storage + ORDER_SCRATCH)

static inline uint64_t read_big_endian(const uint8_t *at) {
  uint64_t x = *(const unaligned_u64 *)at;
  x = x << 32 | x >> 32;
  x = (x & 0x0000ffff0000ffffull) << 16 | (x >> 16 & 0x0000ffff0000ffffull);
  return (x & 0x00ff00ff00ff00ffull) << 8 | (x >> 8 & 0x00ff00ff00ff00ffull);
}

struct bits { unsigned position, limit; bool failed; };
static uint64_t peek(const struct bits *b) { return read_big_endian(input + (b->position >> 3)) << (b->position & 7); }
static unsigned take(struct bits *b, unsigned count) {
  if (count > b->limit - b->position) { b->failed = true; return 0; }
  unsigned value = peek(b) >> (64 - count);
  b->position += count;
  return value;
}

static bool read_tree(struct bits *b, struct tree *tree, unsigned alphabet) {
  uint8_t lengths[MAX_ALPHA_SIZE];
  uint16_t next[MAX_CODE_LENGTH + 2] = {0};
  unsigned length = take(b, 5);
  for (unsigned s = 0; s < alphabet; s++) {
    while (take(b, 1)) {
      length += take(b, 1) ? -1u : 1u;
      if (length < MIN_CODE_LENGTH || length > MAX_CODE_LENGTH) return false;
    }
    if (length < MIN_CODE_LENGTH || length > MAX_CODE_LENGTH || b->failed) return false;
    lengths[s] = length;
    next[length + 1]++;
  }

  tree->end[0] = tree->shorter[0] = tree->shorter[1] = 0;
  for (unsigned k = 1; k <= MAX_CODE_LENGTH; k++) {
    unsigned count = next[k + 1];
    tree->end[k] = tree->end[k - 1] + (count << (MAX_CODE_LENGTH - k));
    if (tree->end[k] > 1u << MAX_CODE_LENGTH) return false;
    tree->shorter[k + 1] = next[k + 1] = next[k] + count;
  }
  /* bzip2 accepts missing codes until one is used. Leave such blocks to the JavaScript decoder. */
  tree->complete = tree->end[MAX_CODE_LENGTH] == 1u << MAX_CODE_LENGTH;
  if (!tree->complete) return true;

  for (unsigned s = 0; s < alphabet; s++)
    tree->symbols[next[lengths[s]]++] =
        s < 2 ? (s + 1) << DIGIT_SHIFT : s == alphabet - 1 ? END : (s - 1) << INDEX_SHIFT;

  uint16_t *entry = tree->lookup, *entries_end = tree->lookup + (1 << LOOKUP_BITS);
  for (unsigned k = 1; k <= LOOKUP_BITS; k++)
    for (unsigned s = tree->shorter[k]; s < tree->shorter[k + 1]; s++)
      for (unsigned repeat = 1u << (LOOKUP_BITS - k); repeat--;) *entry++ = tree->symbols[s] | k;
  for (unsigned k = LOOKUP_BITS + 1; entry < entries_end; entry++) {
    while ((unsigned)(entry - tree->lookup) << (MAX_CODE_LENGTH - LOOKUP_BITS) >= tree->end[k]) k++;
    *entry = SPECIAL | k;
  }
  return true;
}

/* Move entries 8 to index-1 up by one. Few distinct lengths keep the branches predictable. */
static inline void move_up(unsigned index) {
  uint8_t *top = order + index;
#define MOVE(i) *(unaligned_u64 *)(top - 7 - 8 * (i)) = *(const unaligned_u64 *)(top - 8 - 8 * (i));
  MOVE(0) MOVE(1)
  if (index < 24) return;
  MOVE(2) MOVE(3) MOVE(4) MOVE(5)
  if (index < 56) return;
  for (int i = 6; i * 8 + 8 < (int)index; i += 4) { MOVE(i) MOVE(i + 1) MOVE(i + 2) MOVE(i + 3) }
#undef MOVE
}

/* State of read_groups() between calls. */
static struct {
  const uint8_t *next, *stop;
  uint64_t window; /* its top `live` bits are accounted for by `next`; the bits below them are already valid too */
  uint64_t front;  /* entries 0-7 of the move-to-front list, the first in the lowest byte */
  unsigned live, size, shift, group, groups, recent[MAX_TREES];
} reader;
#define REFILL() (window |= read_big_endian(next) >> live, next += (63 - live) >> 3, live |= 56)
#define DROP(count) (window <<= (count), live -= (count))

/* Read up to SLICE groups: 0 at the end of the block, 1 when more follow, -1 on error. A block takes several calls so
   that optimized code can take over during the first one, see PHASE. */
#define SLICE 512
PHASE static int read_groups(struct decoder_state *ds) {
  const uint8_t *next = reader.next;
  uint64_t window = reader.window, front = reader.front;
  unsigned live = reader.live, size = reader.size, shift = reader.shift, *recent = reader.recent;
  unsigned last = reader.groups - reader.group > SLICE ? reader.group + SLICE : reader.groups;
  int status = 1;
  if (reader.group == last) return -1; /* no end of block */
  for (; reader.group < last; reader.group++) {
    unsigned selector = selectors[reader.group], t = recent[selector];
    for (; selector; selector--) recent[selector] = recent[selector - 1];
    recent[0] = t;
    const struct tree *tree = &trees[t];
    if (!tree->complete || next > reader.stop || size > MAX_BLOCK_SIZE) return -1;

    for (unsigned batch = 0; batch < GROUP_SIZE / BATCH; batch++) {
      REFILL();
      /* Unrolled below: one predictable refill, then BATCH codes. */
#define SYMBOL() {                                                                                        \
        unsigned x = tree->lookup[window >> (64 - LOOKUP_BITS)];                                          \
        if (unlikely(x & SPECIAL)) {                                                                      \
          unsigned k = x & 31;                                                                            \
          if (x < END) {                                                                                  \
            unsigned prefix = window >> (64 - MAX_CODE_LENGTH);                                           \
            while (prefix >= tree->end[k]) k++;                                                           \
            x = tree->symbols[tree->shorter[k] + ((prefix - tree->end[k - 1]) >> (MAX_CODE_LENGTH - k))]; \
            REFILL();                                                                                     \
          }                                                                                               \
          DROP(k);                                                                                        \
          if (x >= END) goto finished;                                                                    \
          REFILL();                                                                                       \
        }                                                                                                 \
        DROP(x & 31);                                                                                     \
        unsigned index = x >> INDEX_SHIFT & 255, digit = x >> DIGIT_SHIFT, run = digit != 0;              \
        /* A run digit repeats entry 0, whose move changes nothing, so both kinds share one path. */      \
        shift = run ? shift : 0;                                                                          \
        unsigned count = (digit + !run) << shift;                                                         \
        shift += run;                                                                                     \
        uint8_t value;                                                                                    \
        if (likely(index < 8)) {                                                                          \
          uint64_t before = (1ull << index * 8) - 1;                                                      \
          value = front >> index * 8;                                                                     \
          front = (front & ~(before << 8 | 255)) | (front & before) << 8 | value;                         \
        } else {                                                                                          \
          uint8_t moved = front >> 56;                                                                    \
          value = order[index];                                                                           \
          front = front << 8 | value;                                                                     \
          move_up(index);                                                                                 \
          order[8] = moved;                                                                               \
        }                                                                                                 \
        *(unaligned_u64 *)(links + size) = value * 0x100000001ull;                                        \
        if (unlikely(count > 2)) {                                                                        \
          if (size > MAX_BLOCK_SIZE || count > MAX_BLOCK_SIZE - size) return -1;                          \
          for (unsigned i = 2; i < count; i++) links[size + i] = value;                                   \
        }                                                                                                 \
        size += count;                                                                                    \
        ds->ftab[value] += count;                                                                         \
      }
      SYMBOL() SYMBOL() SYMBOL() SYMBOL() SYMBOL()
    }
  }
  goto save;
finished:
  status = 0;
save:
  reader.next = next;
  reader.window = window;
  reader.front = front;
  reader.live = live;
  reader.size = size;
  reader.shift = shift;
  return status;
}

PHASE bool read_symbols(struct decoder_state *ds, unsigned length, unsigned offset, unsigned maximum,
                        unsigned *stored_crc, unsigned *end) {
  struct bits b = { offset, length * 8, false };
  if (take(&b, 24) != 0x314159 || take(&b, 24) != 0x265359) return false;
  *stored_crc = take(&b, 32);
  ds->rand = take(&b, 1);
  ds->bwt_idx = take(&b, 24);
  if (ds->bwt_idx >= maximum) return false;

  uint64_t front = 0;
  unsigned used = 0, rows = take(&b, 16);
  for (unsigned row = 0; row < 16; row++) {
    unsigned columns = rows & (0x8000u >> row) ? take(&b, 16) : 0;
    for (unsigned column = 0; column < 16; column++) {
      if (!(columns & (0x8000u >> column))) continue;
      uint64_t value = row * 16 + column;
      if (used < 8) front |= value << (used * 8);
      else order[used] = value;
      used++;
    }
  }
  if (!used) return false;

  unsigned tree_count = take(&b, 3), groups = take(&b, 15);
  if (tree_count < MIN_TREES || tree_count > MAX_TREES || !groups) return false;
  for (unsigned group = 0; group < groups; group++) {
    unsigned ones = __builtin_clzll(~peek(&b) | 1);
    if (ones >= tree_count || ones >= b.limit - b.position) return false;
    selectors[group] = ones;
    b.position += ones + 1;
  }
  for (unsigned t = 0; t < tree_count; t++)
    if (!read_tree(&b, &trees[t], used + 2)) return false;
  if (b.failed) return false;
  if (groups > MAX_GROUPS + 1) groups = MAX_GROUPS + 1;

  unsigned skip = b.position & 7;
  reader.next = input + (b.position >> 3) + 7;
  reader.stop = input + length + 8;
  reader.window = read_big_endian(input + (b.position >> 3)) << skip;
  reader.live = 56 - skip;
  reader.front = front;
  reader.size = reader.shift = reader.group = 0;
  reader.groups = groups;
  for (unsigned t = 0; t < tree_count; t++) reader.recent[t] = t;
  memset(ds->ftab, 0, sizeof(ds->ftab));
  int status;
  while ((status = read_groups(ds)) == 1);
  if (status) return false;

  *end = (unsigned)(reader.next - input) * 8 - reader.live;
  ds->block_size = reader.size;
  return reader.size && reader.size <= maximum && ds->bwt_idx < reader.size && *end <= length * 8;
}
