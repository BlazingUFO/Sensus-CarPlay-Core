/* memory.h - the unit's own memory: a place in it, and pieces that its graphics can read too. */
#pragma once
#include "internal.h"

int memory_open(void);                                 /* 0: it cannot be had */
int memory_is(u32 at, u32 bytes);                      /* may a picture of that many bytes be there at all? */
u8 *memory_at(u32 at, u32 bytes);                      /* after memory_open(): that place, for us to read and write, not cached; 0: it cannot be had */
u8 *memory_map(u32 at, u32 bytes);                     /* the same, opened if need be, and tried out */
void memory_unmap(u8 *va);

typedef struct { void *it; u8 *va; u32 at, bytes, about[8]; } piece;      /* ours, not cached; where it is; what the unit's EGL wants to know of it */
int piece_make(piece *p, u32 stride, u32 rows);        /* stride: a multiple of 64. For the graphics, so only on an IHU 3.2 */
int piece_make_any(piece *p, u32 stride, u32 rows);    /* on any unit */
void piece_end(piece *p);
/* What those are made of, for display32.c, which also wants to do without. Between pieces_lock() and pieces_unlock() */
void pieces_lock(void), pieces_unlock(void);
void *piece_of(u32 stride, u32 all, u32 *at, u32 *about);
void piece_drop(void *it);
