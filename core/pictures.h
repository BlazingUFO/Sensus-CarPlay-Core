/* pictures.h - decoded pictures on their way to the screen, and who holds which of them. video.c and map_video.c have one store each.
 *
 * A picture is a number. 0 to OWN - 1 are memory that the decoder's pictures are copied into: the store's own, or the graphics' (shared.c). From OWN on they are the
 * decoder's own buffers, lent to the graphics without a copy (video_lend).
 *
 * `who` is the only place that says what a picture is in use for, and only pictures_hold() changes it. One that nobody holds is free: one of the first may be written again,
 * and one of the decoder's goes into `back`, from where the thread that takes its pictures gives it back to the decoder.
 *   FILLED   it is being written. The writer's -> NEWEST
 *   NEWEST   the last one that is whole. It stays that while it is on the screen, until the next one is whole
 *   SCREEN   the drawing thread has it -> BEFORE, with the next one
 *   BEFORE   it was on the screen until just now, and the graphics may still read it
 *   LOOKED   the driver display's thread reads it (pictures_look)
 *   TRIED    one of the decoder's, kept for the drawing thread to try out (LEND_ONE)
 * Nothing in here locks or waits: who calls has the lock of his decoder. What is in a picture that one holds may be read or written without it. */
#pragma once
#include "internal.h"

enum { NEWEST, SCREEN, BEFORE, LOOKED, TRIED, FILLED, HOLDERS };
enum { NOBODYS = -1, OWN = SHARES, PICTURES = OWN + MOST_LENT, BACKS = 64 };      /* BACKS: a power of two, and more than can be on their way */
typedef struct {
  struct { u8 *at; u32 came, ready; } all[PICTURES];   /* where it is; when it came from the phone, and when it was ready to be drawn */
  int who[HOLDERS];                                    /* a picture's number, or NOBODYS */
  int w, h, fresh;                                     /* of NEWEST; fresh: it has not been taken yet */
  int row, rows;                                       /* how it lies in the graphics' memory; 0: in our own, without gaps */
  u32 changes;                                         /* between those two */
  u8 *own[OWN];
  u32 own_bytes;
  int lend, lent, lent_rows;                           /* LEND_...; how many the decoder has, 0: they cannot be lent */
  u32 lent_number;
  int back[BACKS];
  u32 back_in, back_out;
  HANDLE news;                                         /* set when there is something in `back` */
} pictures;
#define PICTURES_NONE { .who = { NOBODYS, NOBODYS, NOBODYS, NOBODYS, NOBODYS, NOBODYS } }

void pictures_hold(pictures *p, int holder, int no);   /* instead of what it held */
void pictures_forget(pictures *p);                     /* none is to be shown any more. Who is reading or writing one goes on */

/* writing one: fill, then without the lock the picture, then filled */
typedef struct { int no, row; u32 changes; u8 *y, *colours; } filling;
int pictures_fill(pictures *p, filling *f, int w, int h);      /* 0: no memory */
int pictures_filled(pictures *p, const filling *f, int w, int h, u32 came, u32 now);      /* 1: it is the newest; 0: the pictures lie elsewhere since then, so it is of no use */

const u8 *pictures_take(pictures *p, const u8 **uv, int *w, int *h, int *fresh, int *which);      /* video_take */
const u8 *pictures_look(pictures *p, const u8 **uv, int *w, int *h);      /* map_look */
void pictures_share(pictures *p, u8 *const *to, int row, int rows);      /* video_share */

/* the decoder's own buffers */
void pictures_lent(pictures *p, int many, int rows);   /* a new decoder: so many can be lent, the address of each is in all[OWN + i].at. 0: none */
void pictures_gone(pictures *p);                       /* the decoder is about to close: nobody holds one of them any more, and none goes back */
int pictures_lend(pictures *p, int how, u32 number);   /* video_lend */
int pictures_keep(pictures *p, int i, int how, int w, int h, u32 came, u32 now);      /* its buffer i has a picture. 1: it stays, as `how` is what is wanted */
int pictures_back(pictures *p);                        /* the next one that the decoder gets back; NOBODYS: none */
