/* chip32.c - see chip32.h. It only reads. From Lysview 2.0 by Zephyre195 */
#include "chip32.h"

enum { DU = 0xFEB00000, DU_BYTES = 0x70000, CLOCKS = 0xE6150000 };
enum { OUTPUTS = 3, PLACES = 8, MIDDLE_W = 768, MIDDLE_H = 1024 };      /* PLACES: of layers on an output, one above the other */
volatile u8 *chip;
static const u32 OUT[OUTPUTS] = { 0, 0x30000, 0x40000 }, GROUP[OUTPUTS] = { 0, 0, 0x40000 }, ORDER[OUTPUTS] = { 0x11020, ORDER_B, 0x51020 };

static int map_layer;                                  /* the layer that was last seen on the driver display */

int planes(plane *p, int tell)
{
  static u32 stopped;
  int n = 0;
  if (!chip) {
    if (!memory_open()) return 0;
    u8 *c = memory_at(CLOCKS, 4096);
    if (!c) return 0;
    stopped = *(volatile u32 *)(c + 0x1C4);            /* MSTPSR7: bits 24, 23, 22: DU0, DU1, DU2 have no clock, and must not be read */
    memory_unmap(c);
    LOG("[screen] clocks %x", stopped);
    if (stopped >> 24 & 1 || !(chip = memory_at(DU, DU_BYTES))) return 0;
  }
  for (int out = 0; out < OUTPUTS; out++) {
    if (stopped >> (24 - out) & 1) continue;
    u32 order = REG(ORDER[out]), t = OUT[out];
    int hidden = 0;
    if (out == 1 && !order) {                          /* the car hides its map while it has none to show. Which one it was, or the one that every IHU 3.2 so far has for it */
      /* shortcut: a car with the small driver display has this layer too, unseen; ask the car which display it has if one turns up */
      hidden = map_layer ? map_layer : REG(0x210) == 640 && REG(0x214) == 480 && REG(0x220) != REG(0x224) ? 2 : 0;
      if (hidden) order = (u32)hidden << (hidden - 1) * 4;
    } else if (out == 1) for (int i = 0; i < PLACES; i++) if (order >> (i * 4) & 15) map_layer = (int)(order >> (i * 4) & 15);
    int w = (int)(REG(t + 0x44) - REG(t + 0x40)), h = (int)(REG(t + 0x4C) - REG(t + 0x48));
    if (tell) LOG("[screen] output %d: %d x %d, control %x, order %x, %x", out, w, h, REG(t), order, REG(GROUP[out] + 0x18));
    for (int i = PLACES - 1; i >= 0 && n < MOST_PLANES; i--) {  /* four bits each: which plane, 0: none. The unit: 50001 for the middle screen, 20 for the other */
      int which = (int)(order >> (i * 4) & 15);
      if (which < 1 || which > PLACES) continue;
      plane q = { .out = out, .n = which, .leads = out < 2, .middle = (w == MIDDLE_W && h == MIDDLE_H) || (w == MIDDLE_H && h == MIDDLE_W), .hidden = hidden != 0 };
      u32 r = GROUP[out] + (u32)q.n * 0x100;
      u32 sx = REG(r + 0x30), sy = REG(r + 0x34), deep;
      q.mode = REG(r); q.format = REG(r + 0x90); q.at = REG(r + 0x20) & ~15u; q.w = (int)REG(r + 0x10); q.h = (int)REG(r + 0x14);
      deep = (q.format & 7) >= 1 && (q.format & 7) <= 3;
      q.stride = REG(r + 4) * (deep ? 4 : 2);          /* counted in dots */
      q.also = REG(r + 0x24) & ~15u;                   /* the second picture: the unit changes from one to the other without a new address */
      q.shown = (int)(REG(GROUP[out] + 8) >> (q.n + 15) & 1);      /* DSSR: which of them is on show */
      q.kind = deep ? ARGB8888 : (q.mode & 3) == 1 ? RGB565 : (q.mode & 3) == 2 ? ARGB1555 : NOT_DRAWN;
      if (q.w < 1 || q.w > MOST_DOTS || q.h < 1 || q.h > MOST_DOTS || q.stride > 8 * MOST_DOTS || sx > 2 * MOST_DOTS || sy > 4 * MOST_DOTS) q.bytes = 0;
      else {
        q.start = (deep ? sy / 2 : sy) * q.stride + sx * (deep ? 4 : 2);
        q.bytes = q.start + q.stride * (u32)(q.h - 1) + (u32)q.w * (deep ? 4 : 2);      /* not a byte more: what comes after is not the picture's */
        if (q.stride < (u32)q.w * (deep ? 4 : 2)) q.kind = NOT_DRAWN;
      }
      if (!memory_is(q.at, q.bytes)) { q.kind = NOT_DRAWN; q.bytes = 0; }
      if (q.also == q.at || !memory_is(q.also, q.bytes)) q.also = 0;
      if (tell) LOG("[screen]   plane %d: %d x %d at %d,%d from %u,%u, row %u, mode %x, format %x, alpha %x, pictures at %x %x %x, on show %d: %s", q.n, q.w, q.h, REG(r + 0x18), REG(r + 0x1C), sx, sy, q.stride,
                    q.mode, q.format, REG(r + 8), REG(r + 0x20), REG(r + 0x24), REG(r + 0x28), q.shown, q.kind ? q.middle ? "the middle screen" : "can be drawn" : "cannot be drawn");
      p[n++] = q;
    }
  }
  return n;
}

int plane_in_use(int layer)
{
  for (int out = 0; out < 2; out++) for (int i = 0; i < PLACES; i++) if ((int)(REG(ORDER[out]) >> (i * 4) & 15) == layer) return 1;      /* the third output has layers of its own */
  return 0;
}
