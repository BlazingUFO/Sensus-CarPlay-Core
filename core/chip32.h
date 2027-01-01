/* chip32.h - the display chip of an IHU 3.2 (Renesas R-Car H2, "DU"): which layers are on which of its outputs, and where their pictures are.
 *
 * It has three outputs. Each shows layers ("planes"), and for each plane its registers say where the picture is in memory, how large it is and in which format.
 * The numbers are those of Linux's rcar_du_regs.h. The middle screen is 768 x 1024; what is on another output goes to another screen. */
#pragma once
#include "memory.h"

enum { NOT_DRAWN, RGB565, ARGB1555, ARGB8888 };
enum { MOST_PLANES = 16, MOST_DOTS = 2048 };           /* MOST_DOTS: a side of a layer */
typedef struct {
  int out, n, w, h, kind, middle, shown, hidden;       /* middle: it is the middle screen's; shown: which of its two pictures is on show; hidden: the car does not show it now */
  int leads;                                           /* 1: plane_reg() is for it; the third output has layers of its own */
  u32 at, also, start, stride, bytes, mode, format;    /* also: the other picture; 0: none */
} plane;
int planes(plane *p, int tell);                        /* how many there are, at most MOST_PLANES. tell: into the log too */
int plane_in_use(int layer);                           /* is it on one of the first two outputs? */

/* only after planes() has found something */
extern volatile u8 *chip;
#define REG(at) (*(volatile u32 *)(chip + (at)))
enum { ORDER_B = 0x11024 };                            /* the driver display's order: four bits for each place, a layer's number or 0 */
enum { ROW = 1, WIDE = 4, HIGH = 5, PICTURE_1 = 8 };   /* in plane_reg() */
static inline volatile u32 *plane_reg(int n) { return &REG((u32)n * 0x100); }
