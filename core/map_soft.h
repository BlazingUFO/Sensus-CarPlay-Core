/* map_soft.h - the map for the driver display, decoded on the processor (../h264). For map_video.c, and on its decoder thread only. */
#pragma once
#include "internal.h"
#include "../h264/decoder.h"

int soft_begin(void);                                  /* 0: it cannot be, or is not tried any more: the unit's decoder has to do it */
void soft_end(void);
void soft_anew(void);                                  /* another stream: it may begin as often again */
int soft_on(void);
int soft_give(const u8 *a, u32 an, const u8 *b, u32 bn, u32 ts, u32 types);      /* a picture in two parts. 0: it is broken, and only a whole one helps now. Those before that one are passed over */
int soft_waits(void);                                  /* a picture has not been taken over yet. It stays valid until the next soft_give() */
const soft_picture *soft_taken(void);                  /* that one */
u32 soft_ts(void);                                     /* when it came */
