/* map.c - the phone's second, small picture: the map that Android Auto draws for a driver display, as a still for src/dim.c.
 * It is decoded here with h264bsd, on the processor, so that the car's own decoder stays the big picture's alone. The phone sends
 * the next picture only after the last one has been acknowledged, and that is how it is held to two a second, or fewer on a slow
 * unit: a ninth of one core's time at most. With the switch off, none of this is started and the phone hears nothing of it.
 * Live (driver_display_map = 3, not tried in a car) it goes to plane.c instead, as fast as the phone draws and half of a core allows. */
#include "unit.h"

void *h264bsdAlloc(void);
u32 h264bsdInit(void *s, u32 no_reordering), h264bsdDecode(void *s, u8 *p, u32 n, u32 id, u32 *used), h264bsdPicWidth(void *s), h264bsdPicHeight(void *s);
u8 *h264bsdNextOutputPicture(void *s, u32 *id, u32 *idr, u32 *bad);
void h264bsdShutdown(void *s), h264bsdFree(void *s);
enum { D_READY, D_PICTURE, D_HEADERS, D_ERROR, D_SETTINGS_ERROR, D_NO_MEMORY };

#define QUEUE_MOST (1024 * 1024u)
#define PACE 400                                       /* ms between two pictures at the least */
typedef struct part { struct part *next; u32 n; int config; u8 data[4]; } part;

static lock lk;
static HANDLE work;
static part *first, *last;
static u32 waiting;                                    /* bytes in the queue */
static int lost;                                       /* pictures are left out until the next whole one */
static volatile int stream, on;                        /* stream: counts the beginnings and ends */
static u8 bmp[MAP_BYTES];                              /* the newest picture */
static int ready, fresh;
static u8 settings_of[256];                            /* the stream's settings, for a decoder that starts anew */
static u32 settings_n;
static volatile int drawing;                           /* plane.c has the display */

static void drop_all(void)                             /* with the lock */
{
  while (first) { part *p = first; first = p->next; ihu_free(p); }
  last = 0; waiting = 0;
}

/* ---- from the phone's thread ---- */
static int whole(const u8 *p, u32 n)                   /* the settings, or a picture that needs no other */
{
  for (u32 i = 0; i + 3 < n && i < 200; i++) if (!p[i] && !p[i + 1] && p[i + 2] == 1) { int t = p[i + 3] & 31; if (t == 5 || t == 7) return 1; if (t == 1) return 0; }
  return 0;
}

void map_push(const u8 *p, u32 n, int config)
{
  int told = 0;
  if (!work) return;
  part *q = n && n < QUEUE_MOST ? ihu_alloc(sizeof(part) + n) : 0;
  if (q) { q->n = n; q->config = config; memcpy(q->data, p, n); }
  lock_in(&lk);
  if (config && n <= sizeof settings_of) { memcpy(settings_of, p, n); settings_n = n; }
  if (lost && q && whole(p, n)) lost = 0;
  if (!on || lost || !q || waiting + n > QUEUE_MOST) {
    if (on && !lost) { lost = 1; told = 1; }
    if (q) ihu_free(q);
    q = 0;
  } else { if (last) last->next = q; else first = q; last = q; waiting += n; }
  lock_out(&lk);
  if (told) LOGE("[map] a picture of %u bytes is left out, and those until the next whole one", n);
  SetEvent(work);
}

/* ---- the picture ---- */
static void le(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static u8 clip(int v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }

/* the square in the middle, each point the mean of SHRINK x SHRINK; returns whether there is anything on it */
static int take(const u8 *y, u32 w, u32 h)
{
  static u8 next[MAP_BYTES];
  const u8 *u = y + w * h, *v = u + w * h / 4;
  u32 x0 = (w - MAP_VIEW) / 2, y0 = (h - MAP_VIEW) / 2, lit = 0, moved = 0;
  enum { SHRINK = MAP_VIEW / MAP_SIDE };
  if (w < MAP_VIEW || h < MAP_VIEW) return -1;
  next[0] = 'B'; next[1] = 'M'; le(next + 2, MAP_BYTES); le(next + 6, 0); le(next + 10, 54);
  le(next + 14, 40); le(next + 18, MAP_SIDE); le(next + 22, MAP_SIDE); le(next + 26, 1 | 24 << 16); le(next + 30, 0); le(next + 34, MAP_BYTES - 54); le(next + 38, 2835); le(next + 42, 2835); le(next + 46, 0); le(next + 50, 0);
  for (u32 r = 0; r < MAP_SIDE; r++) {
    u8 *q = next + 54 + (MAP_SIDE - 1 - r) * MAP_SIDE * 3;
    const u8 *was = bmp + (q - next);
    for (u32 c = 0; c < MAP_SIDE; c++, q += 3, was += 3) {
      u32 px = x0 + c * SHRINK, py = y0 + r * SHRINK, sy = 0, su = 0, sv = 0;
      for (u32 j = 0; j < SHRINK; j++) { const u8 *a = y + (py + j) * w + px; for (u32 i = 0; i < SHRINK; i++) sy += a[i]; }
      for (u32 j = 0; j < SHRINK / 2; j++) for (u32 i = 0; i < SHRINK / 2; i++) { u32 at = (py / 2 + j) * (w / 2) + px / 2 + i; su += u[at]; sv += v[at]; }
      int l = 298 * ((int)(sy / (SHRINK * SHRINK)) - 16) + 128, b = (int)(su / (SHRINK * SHRINK / 4)) - 128, d = (int)(sv / (SHRINK * SHRINK / 4)) - 128;
      q[0] = clip((l + 516 * b) >> 8); q[1] = clip((l - 100 * b - 208 * d) >> 8); q[2] = clip((l + 409 * d) >> 8);
      lit += q[0] > 24 || q[1] > 24 || q[2] > 24;
      for (int k = 0; k < 3; k++) moved += (u32)(q[k] > was[k] ? q[k] - was[k] : was[k] - q[k]);
    }
  }
  int any = lit > MAP_SIDE * MAP_SIDE / 50;            /* before the phone draws, and if it draws no map, all is black */
  lock_in(&lk);
  if (any && (!ready || moved > MAP_SIDE * MAP_SIDE * 3)) { memcpy(bmp, next, sizeof bmp); fresh = 1; }     /* else the car would get the same once more */
  ready = any;
  lock_out(&lk);
  return any;
}

/* before the phone draws, and if it draws no map, all is black */
static int lit(const u8 *y, u32 w, u32 h)
{
  u32 n = 0, all = 0;
  for (u32 r = 8; r < h; r += 16) for (u32 c = 8; c < w; c += 16) { all++; n += y[r * w + c] > 36; }
  return n > all / 50;
}

/* 1: on the driver display, 0: there is nothing to draw, -1: not this way */
static int live(const u8 *y, u32 w, u32 h)
{
  if (g_set.map != MAP_LIVE || !session_map_wide()) { if (drawing) { plane_close(); drawing = 0; } return -1; }
  int any = lit(y, w, h), was = drawing;
  drawing = any && plane_draw(y, (int)w, (int)h);
  if (was && !any) plane_close();
  if (drawing) { lock_in(&lk); ready = 0; lock_out(&lk); }      /* the cover stays beside it */
  return drawing ? 1 : any ? -1 : 0;
}

void map_end(void)                                     /* the app closes: wipe the display, but do not hang on a driver that does not answer */
{
  map_start(0);
  for (int i = 0; i < 100 && drawing; i++) Sleep(10);
}

int map_shown(void) { return ready; }
int map_take(u8 *to)                                   /* 1: a new one */
{
  if (!work) return 0;
  lock_in(&lk);
  int r = ready && fresh;
  if (r) { memcpy(to, bmp, sizeof bmp); fresh = 0; }
  lock_out(&lk);
  return r;
}

/* ---- the thread ---- */
static DWORD map_thread(void *unused)
{
  void *dec = 0;
  int seen = -1, bad = 0, empty = -1, off = 0;         /* off: it does not work in this session */
  u32 pictures = 0, due = 0, owed = 0, most = 0, again_at = 0;
  (void)unused;
  touch_stack(40);
  for (;;) {
    u32 now = GetTickCount();
    if (owed && (int)(now - due) >= 0) { session_map_done((int)owed); owed = 0; }
    lock_in(&lk);
    part *p = first;
    if (seen != stream) p = 0;
    if (p) { first = p->next; if (!first) last = 0; waiting -= p->n; }
    lock_out(&lk);
    if (seen != stream) {
      seen = stream;
      if (dec) { LOG("[map] ended after %u pictures, the slowest took %u ms", pictures, most); h264bsdShutdown(dec); h264bsdFree(dec); dec = 0; }
      plane_close(); plane_forget(); drawing = 0;
      pictures = owed = most = 0; bad = off = 0; empty = -1; due = GetTickCount();
      continue;
    }
    if (!p) { WaitForSingleObject(work, owed ? (due - now < PACE * 10 ? due - now : 1) : 1000); continue; }
    owed++;
    if (!dec && !off) {
      dec = h264bsdAlloc();
      if (!dec || h264bsdInit(dec, 1)) { LOGE("[map] no memory for its decoder"); if (dec) h264bsdFree(dec); dec = 0; off = 1; }
      else if (!p->config) {
        static u8 s[256];
        lock_in(&lk); u32 n = settings_n, a = 0, k; memcpy(s, settings_of, n); lock_out(&lk);
        for (int turns = 0; a < n && turns < 8; turns++) { k = 0; if (h264bsdDecode(dec, s + a, n - a, 0, &k) >= D_ERROR || !k) break; a += k; }
      }
    }
    u32 at = 0, t = GetTickCount(), used = 0;
    int got = 0, wrong = 0;
    if (p->config) { char h[120]; LOG("[map] the stream's settings, %u bytes: %s", p->n, hex_text(h, sizeof h, p->data, p->n, 24)); }
    for (int turns = 0; dec && at < p->n && turns < 400; turns++) {
      u32 r = h264bsdDecode(dec, p->data + at, p->n - at, pictures, &used);
      if (r == D_PICTURE) got = 1;
      else if (r >= D_ERROR) { wrong = (int)r; if (r == D_NO_MEMORY || !used) break; }
      at += used;
    }
    ihu_free(p);
    if (dec && got) {
      u32 id, idr, holes;
      u8 *y, *newest = 0;
      while ((y = h264bsdNextOutputPicture(dec, &id, &idr, &holes)) != 0) newest = y;
      u32 decoded = GetTickCount() - t;
      int any = newest ? live(newest, h264bsdPicWidth(dec) * 16, h264bsdPicHeight(dec) * 16) : 0;
      if (any < 0) any = take(newest, h264bsdPicWidth(dec) * 16, h264bsdPicHeight(dec) * 16);
      if (any != empty) { empty = any; LOG("[map] %ux%u: %s", h264bsdPicWidth(dec) * 16, h264bsdPicHeight(dec) * 16, any > 0 ? "there is a map" : any ? "too small" : "nothing is drawn on it"); }
      t = GetTickCount() - t;
      if (t > most) most = t;
      if (pictures++ < 3 || pictures % 200 == 0) LOG("[map] picture %u took %u ms", pictures, t);
      if (drawing) due = GetTickCount() + decoded;      /* the wait for the display costs nothing */
      else due = GetTickCount() + (t * 8 < PACE ? PACE : t * 8 > 3000 ? 3000 : t * 8);
      if (!wrong) bad = 0;
    }
    if (wrong && !off) {
      if (bad++ < 5) LOGE("[map] the decoder reports error %d", wrong);
      if (wrong == D_NO_MEMORY || bad > 20) {
        LOGE("[map] it is given up for this session");
        off = 1; h264bsdShutdown(dec); h264bsdFree(dec); dec = 0; plane_close(); drawing = 0;
        lock_in(&lk); ready = 0; lock_out(&lk);
        session_map(0);
      } else if (GetTickCount() - again_at > 5000) { again_at = GetTickCount(); session_map_again(); }
    }
    if (!got) due = GetTickCount();
  }
  return 0;
}

void map_start(int start)                              /* a stream begins or ends */
{
  if (start && !work) {
    lock_init(&lk);
    work = CreateEventW(0, 0, 0, 0);
    if (!work || !thread_start("map", map_thread, 0, 0, 252)) { work = 0; return; }
  }
  if (!work || (!start && !on)) return;
  lock_in(&lk);
  drop_all();
  on = start; ready = fresh = lost = 0; stream++;
  lock_out(&lk);
  SetEvent(work);
}
