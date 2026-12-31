#ifndef STRING_H
#define STRING_H
#include <stddef.h>
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
static inline void *memchr(const void *at, int value, size_t size) {
  for (const unsigned char *p = at; size--; p++) if (*p == (unsigned char)value) return (void *)p;
  return 0;
}
#endif
