/* tests/pictures_test.c - core/pictures.c on the PC: who holds which picture, and when the decoder gets its buffers back. Built and run by test_pictures.py. */
#include "../core/internal.h"
#include <stdio.h>
#include <stdlib.h>
#undef SetEvent
#undef ihu_alloc
#define SetEvent(e) (wakes++)
#define ihu_alloc(n) memory(n)
static int wakes, no_memory;
static void *memory(size_t n) { return no_memory ? 0 : malloc(n); }
#include "../core/pictures.c"

static int fails;
static void check(const char *what, int ok) { printf("%s %s\n", ok ? "ok    " : "FAILED", what); if (!ok) fails++; }
static pictures p = PICTURES_NONE;
static const u8 *uv;
static int w, h, fresh, which;
static const u8 *take(void) { fresh = which = -9; return pictures_take(&p, &uv, &w, &h, &fresh, &which); }
static int write_one(u32 came) { filling f; return pictures_fill(&p, &f, 748, 856) && pictures_filled(&p, &f, 748, 856, came, came + 5) ? f.no : -1; }

int main(void)
{
  static u8 graphics[OWN][SHARE_ROW * SHARE_ALL], lent[6][16];
  u8 *to[OWN];
  filling f;
  int good = 1;
  for (int i = 0; i < OWN; i++) to[i] = graphics[i];

  check("nothing has come: nothing to draw", !take());
  no_memory = 1; check("no memory: no place for a picture", !pictures_fill(&p, &f, 748, 856)); no_memory = 0;
  int a = write_one(100);
  const u8 *y = take();
  check("the first one is drawn from our own memory, with its colours right behind it", y == p.own[a] && uv == y + 748 * 856 && w == 748 && h == 856 && fresh && which == -1);
  check("it knows its times", p.all[a].came == 100 && p.all[a].ready == 105);
  check("drawn once more it is not fresh", take() == y && !fresh);

  for (u32 i = 0; i < 1000; i++) {                     /* drawn now and then, as it comes */
    int screen = p.who[SCREEN], before = p.who[BEFORE], newest = p.who[NEWEST], is = write_one(i);
    good &= is >= 0 && is < OWN && is != screen && is != before && is != newest;
    if (i % 3) { take(); good &= fresh && p.who[SCREEN] == is; }
  }
  check("never is one written that is the newest, on the screen, or was just now", good);

  pictures_fill(&p, &f, 748, 856);
  check("while one is written it is held", p.who[FILLED] == f.no);
  pictures_share(&p, to, SHARE_ROW, SHARE_ROWS);
  check("the memory changes meanwhile: it is written where it began, in the layout of that place", f.y == p.own[f.no] && f.row == 748 && f.colours == f.y + 748 * 856);
  check("and is not shown", !pictures_filled(&p, &f, 748, 856, 1, 1) && !take() && p.who[FILLED] == NOBODYS);
  a = write_one(1); y = take();
  check("the next one is in the graphics' memory", y == graphics[a] && uv == y + SHARE_ROW * SHARE_ROWS && which == a);
  pictures_fill(&p, &f, 748, 856); pictures_share(&p, 0, 0, 0);
  check("and the same the other way round", f.y == graphics[f.no] && f.colours == f.y + SHARE_ROW * SHARE_ROWS && !pictures_filled(&p, &f, 748, 856, 1, 1));
  pictures_share(&p, to, SHARE_ROW, SHARE_ROWS);
  check("one too large for the graphics' memory goes into our own", pictures_fill(&p, &f, SHARE_ROW + 16, 856) && !p.row && f.y == p.own[f.no] && pictures_filled(&p, &f, SHARE_ROW + 16, 856, 1, 1));
  pictures_share(&p, to, SHARE_ROW, SHARE_ROWS); write_one(1); take();

  check("none is lent before the decoder has any to lend", !pictures_lend(&p, LEND_ONE, p.lent_number) && !pictures_keep(&p, 0, LEND_ONE, 748, 856, 1, 1));
  pictures_lent(&p, 6, 864);
  for (int i = 0; i < 6; i++) p.all[OWN + i].at = lent[i];
  check("nor those of another decoder", !pictures_lend(&p, LEND_ALL, p.lent_number - 1) && pictures_lend(&p, LEND_ONE, p.lent_number));
  check("one is kept to be tried out, and only one", pictures_keep(&p, 2, LEND_ONE, 748, 856, 1, 1) && !pictures_keep(&p, 3, LEND_ONE, 748, 856, 1, 1) && p.who[TRIED] == OWN + 2);
  wakes = 0; pictures_lend(&p, LEND_ALL, p.lent_number);
  check("it goes back once it was tried, and the thread that gives it back is woken", wakes == 1 && pictures_back(&p) == 2 && pictures_back(&p) == NOBODYS);

  int with[6] = { 0 }, oldest = 0; good = 1;           /* 1: the decoder does not have it */
  for (int i = 0; i < 1000; i++) {
    int k = i % 6, n;
    good &= !with[k] && pictures_keep(&p, k, LEND_ALL, 748, 856, (u32)i, (u32)i);
    with[k] = 1;
    if (i % 4) good &= take() == lent[k] && uv == lent[k] + SHARE_ROW * 864 && which == OWN + k;
    while ((n = pictures_back(&p)) >= 0) { good &= with[n] && n + OWN != p.who[NEWEST] && n + OWN != p.who[SCREEN] && n + OWN != p.who[BEFORE]; with[n] = 0; }
    n = 0; for (int j = 0; j < 6; j++) n += with[j];
    if (n > oldest) oldest = n;
  }
  check("lent ones go back once each, when nobody holds them, and never more than three are kept", good && oldest == 3);
  pictures_keep(&p, 1000 % 6, LEND_ALL, 748, 856, 1, 1);      /* a newest one beside that on the screen and the one before */
  pictures_lend(&p, LEND_NONE, p.lent_number);
  int n = 0; while (pictures_back(&p) >= 0) n++;
  check("lending ends: all go back, each once", n == 3 && !take());

  pictures_lend(&p, LEND_ALL, p.lent_number); pictures_keep(&p, 0, LEND_ALL, 748, 856, 1, 1); take(); pictures_keep(&p, 1, LEND_ALL, 748, 856, 1, 1);
  pictures_gone(&p);
  check("the decoder closes: nobody holds its buffers, and none is given back to it", !take() && pictures_back(&p) == NOBODYS && !p.lent && p.who[SCREEN] == NOBODYS);

  p.back_in = p.back_out = ~0u; pictures_lent(&p, 6, 864); pictures_lend(&p, LEND_ALL, p.lent_number);
  pictures_keep(&p, 4, LEND_ALL, 748, 856, 1, 1); pictures_keep(&p, 5, LEND_ALL, 748, 856, 1, 1); pictures_forget(&p);
  check("the counters begin at 0 again: nothing is lost", pictures_back(&p) == 4 && pictures_back(&p) == 5 && pictures_back(&p) == NOBODYS);

  static pictures m = PICTURES_NONE;                   /* the map's */
  pictures_fill(&m, &f, 640, 384); pictures_filled(&m, &f, 640, 384, 1, 1);
  const u8 *l = pictures_look(&m, &uv, &w, &h); int looked = f.no; good = l == m.own[looked];
  for (int i = 0; i < 10; i++) { pictures_fill(&m, &f, 640, 384); good &= f.no != looked; pictures_filled(&m, &f, 640, 384, 1, 1); }
  pictures_forget(&m); pictures_fill(&m, &f, 640, 384);
  check("the map's picture stays as it is while it is looked at, also when the map ends", good && f.no != looked && !pictures_look(&m, &uv, &w, &h));
  return fails != 0;
}
