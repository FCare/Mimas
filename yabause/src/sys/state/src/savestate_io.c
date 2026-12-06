/*  Sauvegarde d'état de Kronos : primitives de sérialisation (docs/SAVESTATE.md).
    Sans dépendance à l'émulateur : les bancs qui compilent une unité seule (tests/scu,
    tests/scu-dsp) lient ce fichier. */
#include "savestate.h"

#include <stdlib.h>
#include <string.h>

/* Primitives : petit-boutiste, largeur fixe.                                            */

static int io_room(StateIO *io, size_t n) {
  if (io->error) return 0;
  if (io->loading) {
    if (n > io->size - io->pos) { io->error = 1; return 0; }
    return 1;
  }
  if (io->pos + n > io->cap) {
    size_t cap = io->cap ? io->cap * 2 : 1 << 16;
    uint8_t *p;
    while (cap < io->pos + n) cap *= 2;
    p = (uint8_t *)realloc(io->buf, cap);
    if (p == NULL) { io->error = 1; return 0; }
    io->buf = p;
    io->cap = cap;
  }
  return 1;
}

void StateSync8(StateIO *io, uint8_t *v) {
  if (!io_room(io, 1)) { if (io->loading) *v = 0; return; }
  if (io->loading) *v = io->buf[io->pos]; else io->buf[io->pos] = *v;
  io->pos += 1;
}

void StateSync16(StateIO *io, uint16_t *v) {
  uint8_t *p;
  if (!io_room(io, 2)) { if (io->loading) *v = 0; return; }
  p = io->buf + io->pos;
  if (io->loading) *v = (uint16_t)(p[0] | (p[1] << 8));
  else { p[0] = (uint8_t)*v; p[1] = (uint8_t)(*v >> 8); }
  io->pos += 2;
}

void StateSync32(StateIO *io, uint32_t *v) {
  uint8_t *p;
  if (!io_room(io, 4)) { if (io->loading) *v = 0; return; }
  p = io->buf + io->pos;
  if (io->loading) *v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
  else { p[0] = (uint8_t)*v; p[1] = (uint8_t)(*v >> 8); p[2] = (uint8_t)(*v >> 16); p[3] = (uint8_t)(*v >> 24); }
  io->pos += 4;
}

void StateSync64(StateIO *io, uint64_t *v) {
  uint32_t lo = (uint32_t)*v, hi = (uint32_t)(*v >> 32);
  StateSync32(io, &lo);
  StateSync32(io, &hi);
  if (io->loading) *v = (uint64_t)lo | ((uint64_t)hi << 32);
}

void StateSyncBytes(StateIO *io, void *p, size_t n) {
  if (!io_room(io, n)) { if (io->loading) memset(p, 0, n); return; }
  if (io->loading) memcpy(p, io->buf + io->pos, n); else memcpy(io->buf + io->pos, p, n);
  io->pos += n;
}

void StateSyncArray16(StateIO *io, void *p, size_t n) {
  uint16_t *a = (uint16_t *)p;
  size_t i;
  for (i = 0; i < n; i++) StateSync16(io, &a[i]);
}

void StateSyncArray32(StateIO *io, void *p, size_t n) {
  uint32_t *a = (uint32_t *)p;
  size_t i;
  for (i = 0; i < n; i++) StateSync32(io, &a[i]);
}

