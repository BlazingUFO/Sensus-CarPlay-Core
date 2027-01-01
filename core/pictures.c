/* pictures.c - see pictures.h */
#include "pictures.h"

static int held(const pictures *p, int no)
{
  for (int i = 0; i < HOLDERS; i++) if (p->who[i] == no) return 1;
  return 0;
}
void pictures_hold(pictures *p, int holder, int no)
{
  int had = p->who[holder];
  p->who[holder] = no;
  if (had < OWN || held(p, had)) return;
  p->back[p->back_in++ % BACKS] = had - OWN;
  SetEvent(p->news);
}
void pictures_forget(pictures *p) { for (int i = NEWEST; i <= BEFORE; i++) pictures_hold(p, i, NOBODYS); }

static void is_whole(pictures *p, int no, int w, int h, u32 came, u32 now)
{
  p->w = w; p->h = h; p->fresh = 1;
  p->all[no].came = came; p->all[no].ready = now;
  pictures_hold(p, NEWEST, no);
}

/* ---- writing ---- */
int pictures_fill(pictures *p, filling *f, int w, int h)
{
  u32 need = (u32)(w * h * 3 / 2);
  if (p->row && (w > p->row || h > p->rows)) pictures_share(p, 0, 0, 0);
  if (!p->row && p->own_bytes < need) {
    pictures_forget(p); pictures_hold(p, LOOKED, NOBODYS);
    p->own_bytes = need;
    for (int i = 0; i < OWN; i++) {                    /* the old ones are left: one may be on its way to the screen */
      p->all[i].at = p->own[i] = ihu_alloc(need);
      if (!p->own[i]) p->own_bytes = 0;
    }
    if (!p->own_bytes) return 0;
  }
  int no = 0;
  while (held(p, no)) no++;                            /* NEWEST, SCREEN and BEFORE, or NEWEST and LOOKED: one of the four is always free */
  pictures_hold(p, FILLED, no);
  f->no = no; f->changes = p->changes; f->row = p->row ? p->row : w;
  f->y = p->all[no].at; f->colours = f->y + f->row * (p->row ? p->rows : h);
  return 1;
}
int pictures_filled(pictures *p, const filling *f, int w, int h, u32 came, u32 now)
{
  int good = f->changes == p->changes;
  if (good) is_whole(p, f->no, w, h, came, now);
  pictures_hold(p, FILLED, NOBODYS);
  return good;
}

/* ---- reading ---- */
const u8 *pictures_take(pictures *p, const u8 **uv, int *w, int *h, int *fresh, int *which)
{
  int no = p->who[NEWEST];
  if (no < 0) return 0;
  *fresh = p->fresh || p->who[SCREEN] != no; p->fresh = 0;
  *w = p->w; *h = p->h;
  if (p->who[SCREEN] != no) { pictures_hold(p, BEFORE, p->who[SCREEN]); pictures_hold(p, SCREEN, no); }
  const u8 *y = p->all[no].at;
  *uv = y + (no >= OWN ? SHARE_ROW * p->lent_rows : p->row ? p->row * p->rows : p->w * p->h);
  *which = no >= OWN || p->row ? no : -1;
  return y;
}
const u8 *pictures_look(pictures *p, const u8 **uv, int *w, int *h)
{
  int no = p->who[NEWEST];
  if (no < 0) return 0;
  pictures_hold(p, LOOKED, no);
  *w = p->w; *h = p->h; *uv = p->all[no].at + p->w * p->h;
  return p->all[no].at;
}
void pictures_share(pictures *p, u8 *const *to, int row, int rows)
{
  if (!to && !p->row) return;
  for (int i = 0; i < OWN; i++) p->all[i].at = to ? to[i] : p->own[i];
  p->row = to ? row : 0; p->rows = rows;
  pictures_forget(p); p->changes++;
}

/* ---- the decoder's own buffers ---- */
void pictures_lent(pictures *p, int many, int rows) { pictures_gone(p); p->lent = many; p->lent_rows = rows; p->lent_number++; }
void pictures_gone(pictures *p)
{
  for (int i = 0; i < HOLDERS; i++) if (p->who[i] >= OWN) p->who[i] = NOBODYS;      /* not pictures_hold(): there is no decoder to give it back to */
  p->lend = LEND_NONE; p->lent = 0;
  p->back_out = p->back_in;
}
int pictures_lend(pictures *p, int how, u32 number)
{
  if (!p->lent || number != p->lent_number) return 0;
  pictures_hold(p, TRIED, NOBODYS);
  if (how != LEND_ALL && p->who[NEWEST] >= OWN) pictures_forget(p);
  p->lend = how;
  return 1;
}
int pictures_keep(pictures *p, int i, int how, int w, int h, u32 came, u32 now)
{
  if (i < 0 || i >= p->lent || p->lend != how) return 0;
  if (how == LEND_ALL) { is_whole(p, OWN + i, w, h, came, now); return 1; }
  if (how != LEND_ONE || p->who[TRIED] >= 0) return 0;
  pictures_hold(p, TRIED, OWN + i);
  return 1;
}
int pictures_back(pictures *p) { return p->back_out == p->back_in ? NOBODYS : p->back[p->back_out++ % BACKS]; }
