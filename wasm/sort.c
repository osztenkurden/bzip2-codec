/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* bzip2 sorts the rotations of a block, libsais the suffixes of a text. Both orders agree when the text is the
   smallest of its own rotations: a suffix that is the beginning of another one goes first, and what follows it in its
   rotation is the start of the text, which nothing in the other one can be smaller than. */
#include <string.h>
#include "format.h"
#include "sort.h"
#include "libsais.h"

/* Where the smallest rotation starts, with two candidates that race each other. Takes at most 3 * size steps. */
PHASE static unsigned race(const uint8_t *text, unsigned size) {
  unsigned a = 0, b = 1, same = 0;
  while (a < size && b < size && same < size) {
    unsigned x = a + same, y = b + same;
    uint8_t p = text[x < size ? x : x - size], q = text[y < size ? y : y - size];
    if (p == q) { same++; continue; }
    /* None of the bytes compared can start a smaller rotation than the winner's. */
    if (p > q) a += same + 1; else b += same + 1;
    if (a == b) b++;
    same = 0;
  }
  return a < b ? a : b;
}

/* Nearly always the first eight bytes decide. `text` has to continue with its own beginning. */
PHASE static unsigned smallest_rotation(const uint8_t *text, unsigned size) {
  uint64_t key = swap_bytes(*(const unaligned_u64 *)text), least = key;
  unsigned start = 0, ties = 0;
  for (unsigned i = 1; i < size; i++) {
    key = key << 8 | text[i + 7];
    if (unlikely(key <= least)) {
      ties = key == least ? ties + 1 : 0;
      if (key < least) { least = key; start = i; }
    }
  }
  if (!ties) return start;
  /* Compare the few others with the best so far, unless they turn out to be alike for long. */
  unsigned budget = size;
  key = swap_bytes(*(const unaligned_u64 *)(text + start));
  for (unsigned i = start + 1; ties; i++) {
    key = key << 8 | text[i + 7];
    if (key != least) continue;
    ties--;
    unsigned x = start + 8, y = i + 8;
    for (;; x++, y++) {
      if (!budget--) return race(text, size);
      if (x >= size) x -= size;
      if (y >= size) y -= size;
      if (text[x] != text[y]) break;
    }
    if (text[y] < text[x]) start = i;
  }
  return start;
}

unsigned sort_rotations(const uint8_t *bytes, uint8_t *text, int32_t *rows, unsigned size, uint32_t *frequencies) {
  memcpy(text, bytes, size);
  for (unsigned i = 0; i < 8; i++) text[size + i] = text[i];
  unsigned start = smallest_rotation(text, size);
  memcpy(text, bytes + start, size - start);
  memcpy(text + size - start, bytes, start);
  if (libsais(text, rows, size, SORT_SPACE, (int32_t *)frequencies)) __builtin_trap();
  return start ? size - start : 0;
}
