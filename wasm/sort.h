/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SORT_H
#define SORT_H
#include <stdint.h>
/* Entries the sorter needs after the rows. */
#define SORT_SPACE 6144
/* Sort all rotations of `bytes`. `text` receives a rotation of it (and needs 16 bytes more), `rows` where in `text`
   each sorted one starts, `frequencies` how often each byte occurs. Returns where `bytes` itself starts in `text`. */
unsigned sort_rotations(const uint8_t *bytes, uint8_t *text, int32_t *rows, unsigned size, uint32_t *frequencies);
#endif
