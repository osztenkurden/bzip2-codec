/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* The few C library functions the codec needs, as there is no library to link with. */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "format.h"

void *memcpy(void *to, const void *from, size_t size) {
  uint8_t *d = to;
  const uint8_t *s = from;
  for (; size >= 8; size -= 8, d += 8, s += 8) *(unaligned_u64 *)d = *(const unaligned_u64 *)s;
  while (size--) *d++ = *s++;
  return to;
}
void *memmove(void *to, const void *from, size_t size) {
  if ((uintptr_t)to - (uintptr_t)from >= size) return memcpy(to, from, size);
  uint8_t *d = to;
  const uint8_t *s = from;
  while (size >= 8) { size -= 8; *(unaligned_u64 *)(d + size) = *(const unaligned_u64 *)(s + size); }
  while (size--) d[size] = s[size];
  return to;
}
void *memset(void *to, int value, size_t size) {
  uint8_t *d = to;
  for (; size >= 8; size -= 8, d += 8) *(unaligned_u64 *)d = (uint8_t)value * ONES;
  while (size--) *d++ = value;
  return to;
}

/* libsais asks for its counters at the start of a sort and frees everything at the end. */
static _Alignas(16) uint8_t heap[64 * 1024];
static size_t heap_used, heap_blocks;
void *malloc(size_t size) {
  size = (size + 15) & ~(size_t)15;
  if (size > sizeof(heap) - heap_used) return 0;
  void *block = heap + heap_used;
  heap_used += size;
  heap_blocks++;
  return block;
}
void free(void *block) {
  if (block && !--heap_blocks) heap_used = 0;
}
