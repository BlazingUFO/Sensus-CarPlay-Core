/* round.c - see round.h. All lengths below are in sixths of a point, so three-by-three points are sampled for a smooth edge
 * without any floating point (the unit has no libm). The sine table is a quarter circle, the rest by symmetry.
 * Coordinates stay in 32-bit ints (the unit has no 64-bit divide either); only the distance test below multiplies in 64 bits,
 * and it never divides there - the "point to segment" compare is cross-multiplied instead. */
#include "round.h"

static const short SIN_Q[91] = {
  0,18,36,54,71,89,107,125,143,160,178,195,213,
  230,248,265,282,299,316,333,350,367,384,400,416,433,
  449,465,481,496,512,527,543,558,573,587,602,616,630,
  644,658,672,685,698,711,724,737,749,761,773,784,796,
  807,818,828,839,849,859,868,878,887,896,904,912,920,
  928,935,943,949,956,962,968,974,979,984,989,994,998,
  1002,1005,1008,1011,1014,1016,1018,1020,1022,1023,1023,1024,1024,
};
static int isin(int d) { d %= 360; if (d < 0) d += 360; if (d <= 90) return SIN_Q[d]; if (d <= 180) return SIN_Q[180 - d]; if (d <= 270) return -SIN_Q[d - 180]; return -SIN_Q[360 - d]; }
static int icos(int d) { return isin(d + 90); }

int round_bearing(int cw, int angle)
{
  if (angle < 1 || angle > 360) return -1;
  int b = cw ? angle - 180 : 180 - angle;
  b %= 360; if (b < 0) b += 360;
  return b;
}

#define SS 6                                           /* the span sampled, in sixths of a point */
typedef long long ll;

/* Is the point (px,py) within the half-width whose square is hs2 of the segment a-b? All in sixths; no division. */
static int on_seg(int px, int py, int ax, int ay, int bx, int by, ll hs2)
{
  int abx = bx - ax, aby = by - ay, apx = px - ax, apy = py - ay;
  ll t = (ll)apx * abx + (ll)apy * aby;
  ll ap2 = (ll)apx * apx + (ll)apy * apy;
  if (t <= 0) return ap2 <= hs2;
  ll ab2 = (ll)abx * abx + (ll)aby * aby;
  if (t >= ab2) { int bpx = px - bx, bpy = py - by; return (ll)bpx * bpx + (ll)bpy * bpy <= hs2; }
  /* the perpendicular part: ap2 - t*t/ab2 <= hs2, cross-multiplied by ab2 so nothing is divided */
  return ap2 * ab2 - t * t <= hs2 * ab2;
}

/* The two barbs of an arrowhead at a tip that points along dir (each part times 1024), each 30 degrees back from it. */
static void barbs(int tipx, int tipy, int dirx, int diry, int len, int seg[][4], int *k)
{
  const int c = 887, s = 512;                          /* cos 30, sin 30, times 1024 */
  int bx = -dirx, by = -diry;
  int p1x = tipx + (bx * c - by * s) / 1024 * len / 1024, p1y = tipy + (bx * s + by * c) / 1024 * len / 1024;
  int p2x = tipx + (bx * c + by * s) / 1024 * len / 1024, p2y = tipy + (-bx * s + by * c) / 1024 * len / 1024;
  seg[*k][0] = tipx; seg[*k][1] = tipy; seg[*k][2] = p1x; seg[*k][3] = p1y; (*k)++;
  seg[*k][0] = tipx; seg[*k][1] = tipy; seg[*k][2] = p2x; seg[*k][3] = p2y; (*k)++;
}

void round_icon(unsigned char *to, int side, int cw, int bearing)
{
  int N = side;
  int cx = (N / 2) * SS + SS / 2, cy = (N * 7 / 16) * SS;                /* a little above the middle, room for the way in */
  int R = (N * 7 / 24) * SS, hs = (N * 3 / 40) * SS;                     /* ring radius and half the line's width */
  if (hs < SS * 3 / 2) hs = SS * 3 / 2;
  if (bearing < 0) bearing = 0;                                         /* not known: straight ahead */
  int dx = isin(bearing), dy = -icos(bearing);                         /* out of the ring at the exit; the screen's y goes down */
  int seg[10][4], k = 0;
  int ry0 = cy + R;                                                    /* the bottom of the ring */
  seg[k][0] = cx; seg[k][1] = N * SS - SS; seg[k][2] = cx; seg[k][3] = ry0; k++;               /* the way in, from the bottom */
  int rx = cx + R * dx / 1024, ry = cy + R * dy / 1024;                /* where the exit leaves the ring */
  int outer = R + N * SS * 5 / 24;
  int ox = cx + outer * dx / 1024, oy = cy + outer * dy / 1024;        /* the end of the exit road */
  seg[k][0] = rx; seg[k][1] = ry; seg[k][2] = ox; seg[k][3] = oy; k++; /* the exit road */
  barbs(ox, oy, dx, dy, N * SS * 5 / 24, seg, &k);                     /* its arrowhead */
  int tdir = cw ? 1 : -1;                                              /* which way the ring turns, shown at the top */
  int tx = cx, ty = cy - R, chx = cx + tdir * N * SS * 4 / 24;
  seg[k][0] = tx; seg[k][1] = ty; seg[k][2] = chx; seg[k][3] = ty; k++;
  barbs(chx, ty, tdir * 1024, 0, N * SS * 3 / 24, seg, &k);

  ll in2 = (ll)(R - hs) * (R - hs), out2 = (ll)(R + hs) * (R + hs), hs2 = (ll)hs * hs;
  for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
    int hit = 0;
    for (int sy = 1; sy < SS; sy += 2) for (int sx = 1; sx < SS; sx += 2) {
      int px = x * SS + sx, py = y * SS + sy;
      ll dc = (ll)(px - cx) * (px - cx) + (ll)(py - cy) * (py - cy);
      int on = dc >= in2 && dc <= out2;                                /* the ring itself */
      for (int i = 0; !on && i < k; i++) on = on_seg(px, py, seg[i][0], seg[i][1], seg[i][2], seg[i][3], hs2);
      if (on) hit++;
    }
    to[y * N + x] = (unsigned char)(hit * 255 / 9);
  }
}
