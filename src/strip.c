/* strip.c - see strip.h. The letters are pictures made beforehand (letters.h), so nothing of the unit is asked for them.
 * A line with writing they lack is drawn by the unit, see words.h. */
#include "strip.h"
#include "cluster.h"
#include <string.h>
#include "words.h"
#include "letters.h"

static u32 back = 0x0A0C12;                            /* behind the letters */
enum { BLUE = 0x1A2444, DARK = 0x0A0C12, INK = 0xFFFFFF, SOFT = 0xB8C0D0, UNDER = 0x06080E, VEIL = 150, FULL = 240, EDGE = 18, NARROW = 10, ROUND = 16, HALF = 214 };
typedef struct { u32 dot[STRIP_H + STRIP_LANES][STRIP_W]; int there, high; } layer;     /* as high as BELOW_H. Colour, and in the top byte how much of it covers the map */
static layer layers[2];                                /* on the map, and below it */
static u32 (*dot)[STRIP_W] = layers[0].dot;            /* the one that is written on */
static int high = STRIP_H;
typedef struct { const letter *l; int n, high; const u8 *shade; int size, stands; } font;      /* the last two as in tools/make-letters.py */
static const font far_font = { large, LARGE_N, LARGE_H, large_shade, 36, 32 }, road_font = { small, SMALL_N, SMALL_H, small_shade, 25, 24 };

static u32 mix(u32 a, u32 b, u32 k)                    /* k of 256 of b */
{
  u32 rb = ((a & 0xFF00FF) * (256 - k) + (b & 0xFF00FF) * k) >> 8 & 0xFF00FF, g = ((a & 0xFF00) * (256 - k) + (b & 0xFF00) * k) >> 8 & 0xFF00;
  return rb | g;
}

static u32 next_code(const char **t)                   /* UTF-8. What is broken becomes a question mark */
{
  const u8 *p = (const u8 *)*t;
  u32 c = *p++;
  int more = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
  if (more < 0) c = '?';
  else if (more) { c &= 0x3Fu >> more; while (more-- > 0) { if ((*p & 0xC0) != 0x80) { c = '?'; break; } c = c << 6 | (*p++ & 0x3F); } }
  *t = (const char *)p;
  return c;
}
static const letter *find(const font *f, u32 c)
{
  int a = 0, b = f->n;                                 /* they are in order */
  while (a < b) { int m = (a + b) / 2; if (f->l[m].code < c) a = m + 1; else b = m; }
  return a < f->n && f->l[a].code == c ? f->l + a : c == '?' ? f->l : find(f, '?');
}
static int length(const font *f, const char *t) { int w = 0; while (*t) w += find(f, next_code(&t))->step; return w; }

static void blot(const u8 *shade, int w, int h, int x, int y, u32 ink)     /* a picture in shades, laid on */
{
  int row = 0;
  for (int r = 0; r < h; r++, row += w) for (int c = 0; c < w; c++) {
    u32 s = shade[(row + c) >> 1] >> ((row + c) & 1) * 4 & 15;
    int ax = x + c, ay = y + r;
    if (!s || ax < 0 || ax >= STRIP_W || ay < 0 || ay >= high) continue;
    u32 k = s * 17 + (s >> 3), old = dot[ay][ax], a = old >> 24;
    a += (255 - a) * k >> 8;
    dot[ay][ax] = a << 24 | mix(old & 0xFFFFFF, ink, k);
  }
}
static void print(const font *f, const char *t, int x, int y, int end, u32 ink)     /* what does not fit ends in three dots */
{
  const letter *dots = find(f, 0x2026);
  int cut = x + length(f, t) > end;
  if (cut) end -= dots->step;
  while (*t) {
    const letter *l = find(f, next_code(&t));
    if (cut && x + l->step > end) { l = dots; t = ""; }
    blot(f->shade + l->at, l->step + 2, f->high, x - 1, y, ink);
    x += l->step;
  }
}

static int ours(const font *f, const char *t) { while (*t) { u32 c = next_code(&t); if (c != '?' && find(f, c)->code != c) return 0; } return 1; }
static int write_line(int line, const font *f, const char *t, int x, int y, int end, u32 ink)     /* 1: the unit has yet to draw it */
{
  int state = ours(f, t) ? WORDS_NEVER : words_ask(line, t, f->size, f->stands, end - x);
  if (state == WORDS_SOON) return 1;
  if (state == WORDS_NEVER) { print(f, t, x, y, end, ink); return 0; }
  const u8 *from = words_shade(line);
  for (int r = 0; r < WORDS_H && y + r < high; r++, from += WORDS_W) for (int c = 0; c < end - x && c < WORDS_W; c++) if (from[c]) {
    u32 k = from[c] + (from[c] >> 7), *to = &dot[y + r][x + c], a = *to >> 24;
    a += (255 - a) * k >> 8;
    *to = a << 24 | mix(*to & 0xFFFFFF, ink, k);
  }
  return 0;
}

/* the arrows to the right as strokes, in hundredths of their square, y down; those to the left are mirrored */
static const u8 strokes[5][5][4] = {
  { { 50, 94, 50, 14 }, { 50, 14, 34, 30 }, { 50, 14, 66, 30 } },                                              /* straight */
  { { 50, 94, 50, 58 }, { 50, 58, 78, 30 }, { 78, 30, 56, 30 }, { 78, 30, 78, 52 } },                          /* slight */
  { { 50, 94, 50, 44 }, { 50, 44, 88, 44 }, { 88, 44, 72, 28 }, { 88, 44, 72, 60 } },                          /* normal */
  { { 50, 94, 50, 30 }, { 50, 30, 80, 60 }, { 80, 60, 58, 60 }, { 80, 60, 80, 38 } },                          /* sharp */
  { { 40, 94, 40, 24 }, { 40, 24, 76, 24 }, { 76, 24, 76, 62 }, { 76, 62, 60, 46 }, { 76, 62, 92, 46 } } };    /* U-turn */

int on_arrow(int shape, int x, int y, int w, int h, int thick)
{
  if (shape < 1 || shape > 9) return 0;
  if (shape > 1 && shape % 2 == 0) x = 400 * w - x;
  for (int i = 0; i < 5; i++) {
    const u8 *k = strokes[shape / 2][i];
    if (!k[1]) break;
    int ax = k[0] * 4 * w, ay = k[1] * 4 * h, vx = k[2] * 4 * w - ax, vy = k[3] * 4 * h - ay, px = x - ax, py = y - ay, length = vx * vx + vy * vy, along = px * vx + py * vy;
    if (along < 0) { if (px * px + py * py <= thick * thick) return 1; continue; }
    if (along > length) { px -= vx; py -= vy; if (px * px + py * py <= thick * thick) return 1; continue; }
    int64_t off = (int64_t)px * vy - (int64_t)py * vx;
    if (off * off <= (int64_t)(thick * thick) * length) return 1;
  }
  return 0;
}
static void row_of_lanes(const char *t, int x, int end, int y)         /* see AA_EV_LANES */
{
  enum { HIGH = 40 };
  int count = 1;
  for (const char *c = t; *c; c++) count += *c == ' ';
  int wide = (end - x) / count;
  if (wide > 44) wide = 44;
  int w = wide < HIGH ? wide : HIGH;
  for (; *t && x + wide <= end; x += wide) {
    for (int r = 0; r < HIGH; r++) for (int c = 0; c < w; c++) {
      u32 take = 0, other = 0;
      for (int k = 0; k < 16; k++) {                   /* 4 x 4 points of each */
        int gx = (c * 4 + k % 4) * 100, gy = (r * 4 + k / 4) * 100, hit = 0;
        for (const char *a = t; *a && *a != ' '; a++) if (hit < 2 && on_arrow(*a >= 'A' ? *a - 'A' : *a - '0', gx, gy, w, HIGH, w * 24)) hit = *a >= 'A' ? 2 : 1;
        take += hit == 2; other += hit == 1;
      }
      u32 k = take * 16 + other * 6, *to = &dot[y + r][x + (wide - w) / 2 + c];
      if (k) *to = 255u << 24 | mix(*to & 0xFFFFFF, INK, k);
    }
    while (*t && *t != ' ') t++;
    if (*t) t++;
  }
}

static void card(int x, int w, u32 veil)               /* its background, with round corners */
{
  for (int j = 0; j < high; j++) for (int i = 0; i < w; i++) {
    int cx = i < ROUND ? ROUND - i : i >= w - ROUND ? i - (w - ROUND - 1) : 0, cy = j < ROUND ? ROUND - j : j >= high - ROUND ? j - (high - ROUND - 1) : 0;
    dot[j][x + i] = (cx && cy && cx * cx + cy * cy > ROUND * ROUND ? 0 : veil << 24) | back;
  }
}
static int wide_turn(const strip_says *s, int y)       /* in the whole width; 1: some of it is still to come */
{
  int x = EDGE, end = STRIP_W - EDGE, waits = 0;
  if (s->sign) { blot(sign_shade + (s->sign - 1) * SIGN_SIDE * SIGN_SIDE / 2, SIGN_SIDE, SIGN_SIDE, x, y + (STRIP_H - SIGN_SIDE) / 2, INK); x += SIGN_SIDE + 16; }
  if (s->distance[0]) waits |= write_line(0, &far_font, s->distance, x, y + (s->road[0] ? 6 : (STRIP_H - LARGE_H) / 2), end, INK);
  if (s->road[0]) waits |= write_line(1, &road_font, s->road, x, y + (s->distance[0] ? 46 : (STRIP_H - SMALL_H) / 2), end, INK);
  if (s->lanes[0]) row_of_lanes(s->lanes, EDGE, end, y + STRIP_H);
  return waits;
}
static int half_turn(const strip_says *s)              /* in the left half: the street below the sign */
{
  int x = NARROW, end = HALF - NARROW, waits = 0, y = s->lanes[0] ? 0 : 18;
  if (s->sign) { blot(sign_shade + (s->sign - 1) * SIGN_SIDE * SIGN_SIDE / 2, SIGN_SIDE, SIGN_SIDE, x, y, INK); x += SIGN_SIDE + 6; }
  if (s->distance[0]) waits |= write_line(0, &far_font, s->distance, x, y + 10, end, INK);
  if (s->road[0]) waits |= write_line(1, &road_font, s->road, NARROW, y + 56, end, INK);
  if (s->lanes[0]) row_of_lanes(s->lanes, NARROW, end, 87);
  return waits;
}
static int song(const strip_says *s, int x, int w, const u32 *art, int side)     /* the cover, and beside it what plays */
{
  int waits = 0, y = s->artist[0] ? 30 : 48, edge = s->blue ? 14 : 0, right = art ? edge / 3 : edge;
  if (art) {
    if (edge) { x += 6; w -= 6; }
    for (int r = 0; r < side; r++) for (int c = 0; c < side; c++) dot[(BELOW_H - side) / 2 + r][x + c] = 0xFF000000u | (art[r * side + c] & 0xFFFFFF);
    x += side + 8 - edge; w -= side + 8 - edge;
  }
  if (s->title[0]) { waits |= write_line(2, &road_font, s->title, x + edge, y, x + w - right, INK); y += 38; }
  if (s->artist[0]) waits |= write_line(3, &road_font, s->artist, x + edge, y, x + w - right, SOFT);
  return waits;
}

static void *on_layer(int k, int rows) { dot = layers[k].dot; high = layers[k].high = rows; return dot; }

int strip_set(const strip_says *now)
{
  static int waits;
  static struct { int sign, below; char distance[60], road[170], lanes[64], title[170], artist[170]; } was = { -1, 0, "", "", "", "", "" };
  strip_says s = *now;
  if (s.sign < 0 || s.sign >= AA_SIGNS) s.sign = 0;
  static u32 art_was;
  static int blue_was;
  if (!s.below) s.title = s.artist = "";
  if (!s.title[0] && !s.artist[0]) { s.art = 0; s.art_number = 0; }
  if (!waits && s.art_number == art_was && s.blue == blue_was && s.sign == was.sign && s.below == was.below && str_eq(was.distance, s.distance) && str_eq(was.road, s.road) && str_eq(was.lanes, s.lanes) && str_eq(was.title, s.title) && str_eq(was.artist, s.artist)) return layers[0].there || layers[1].there;
  art_was = s.art_number; blue_was = s.blue; back = s.blue ? BLUE : DARK; was.sign = s.sign; was.below = s.below;
  fmt(was.distance, sizeof was.distance, "%s", s.distance); fmt(was.road, sizeof was.road, "%s", s.road); fmt(was.lanes, sizeof was.lanes, "%s", s.lanes);
  fmt(was.title, sizeof was.title, "%s", s.title); fmt(was.artist, sizeof was.artist, "%s", s.artist);
  s.distance = was.distance; s.road = was.road; s.lanes = was.lanes; s.title = was.title; s.artist = was.artist;
  int turn = s.sign || s.distance[0] || s.road[0], plays = s.title[0] || s.artist[0];
  waits = 0;
  layers[0].there = turn && s.below != 1; layers[1].there = plays || (turn && s.below == 1);
  if (layers[0].there) {
    memset(on_layer(0, STRIP_H + (s.lanes[0] ? STRIP_LANES : 0)), 0, sizeof layers[0].dot);
    card(0, STRIP_W, s.blue ? FULL : VEIL);
    waits |= wide_turn(&s, 0);
    turn = 0;
  }
  if (!layers[1].there) return layers[0].there;
  memset(on_layer(1, BELOW_H), 0, sizeof layers[1].dot);
  if (!s.blue) for (int r = 0; r < high; r++) for (int c = 0; c < STRIP_W; c++) dot[r][c] = 0xFF000000u | UNDER;     /* what is there anyway, so that the edges of the letters are mixed once */
  if (turn && plays) {
    if (s.blue) { card(0, HALF, 255); card(STRIP_W - HALF, HALF, 255); }
    waits |= half_turn(&s) | song(&s, STRIP_W - HALF, HALF, s.art, ART_SMALL);
  } else {
    if (s.blue) card(0, STRIP_W, 255);                 /* else there is nothing behind the letters but the dark of the instruments */
    waits |= turn ? wide_turn(&s, !s.lanes[0] ? (BELOW_H - STRIP_H) / 2 : 0) : song(&s, 0, STRIP_W, s.art ? s.art + ART_SMALL * ART_SMALL : 0, ART_LARGE);
  }
  return 1;
}

void strip_row(int y, u32 *line, int from, int to)
{
  int k = y >= BELOW_Y, top = k ? BELOW_Y + 6 : STRIP_Y;
  if (!layers[k].there) return;
  if (k) for (int x = from; x < to; x++) line[x] = 0xFF000000u | UNDER;
  if (y < top || y >= top + layers[k].high) return;
  const u32 *s = layers[k].dot[y - top];
  for (int i = 0, x = STRIP_X; i < STRIP_W; i++, x++) {
    u32 a = s[i] >> 24;
    if (a && x >= from && x < to) line[x] = 0xFF000000u | mix(line[x] & 0xFFFFFF, s[i] & 0xFFFFFF, a + (a >> 7));
  }
}
