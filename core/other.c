/* other.c - a DiPO.exe that is not in BUILDS (dipo.c): reads from its code what a row for it needs, to be reported by its owner. Nothing is written, and nothing found here is used.
 *
 * So far builds of one kind had the same code, and only their data had moved, all by the same amount. So two things are looked for:
 *   by how much the nine places of a build that we know have to be moved for its code to have all of them;
 *   a sum of the code that does not depend on where the rest of the program lies. If it is that of a build that we know, the code is the same, and the places are right.
 * tools/read_dipo.py makes the same sum from a file. */
#include "other.h"

enum { PROGRAM = 0x10000, PROGRAM_END = 0x100000 };    /* a word from here on is taken for an address in it; 4971FD1F ends at 0xD5800 */
enum { MOST_MOVED = 0x20000, WORDS = (PROGRAM_END - PROGRAM) / 32, PART = 1024, PARTS = CODE_BYTES / (PART * 4) };
enum { UI_USED = 0x257D8 };                            /* where the code of 4971FD1F has car_places.ui */
struct carplay_other carplay_other;
static u32 has[WORDS];                                 /* a bit for each address that the code has as a word */

static int fits(const u32 *place, int moved)
{
  for (int i = 0; i < PLACES; i++) {
    u32 at = place[i] + (u32)moved - PROGRAM;
    if (at >= PROGRAM_END - PROGRAM || !(has[at / 32] >> at % 32 & 1)) return 0;
  }
  return 1;
}

/* A word without what depends on where things lie: an address, and how far a jump out of the code that is read goes */
static u32 bare(u32 word, u32 at)
{
  if (word - PROGRAM < PROGRAM_END - PROGRAM) return 0;
  if ((word & 0x0E000000) != 0x0A000000) return word;  /* no b or bl */
  u32 to = at + 8 + (u32)((int)(word << 8) >> 6);
  return to - CODE < CODE_BYTES ? word : word & 0xFF000000;
}

void other_read(const car_places *builds, int count)
{
  static u32 part[PART], sums[PARTS];
  u32 code = SUM_BEGIN;
  const car_places *like = 0;
  int moved = 0, found = 0;
  for (int i = 0; i < WORDS; i++) has[i] = 0;
  for (int k = 0; k < PARTS; k++) {
    u32 at = CODE + (u32)k * sizeof part;
    if (!dipo_peek(at, part, sizeof part)) { LOGE("[other] DiPO.exe cannot be read at %x, error %u", at, GetLastError()); return; }
    sums[k] = SUM_BEGIN;
    for (u32 i = 0; i < PART; i++) {
      u32 address = part[i] - PROGRAM, word = bare(part[i], at + 4 * i);
      if (address < PROGRAM_END - PROGRAM) has[address / 32] |= 1u << address % 32;
      code = sum_add(code, word); sums[k] = sum_add(sums[k], word);
    }
  }
  for (const car_places *b = builds; b < builds + count; b++)
    for (int m = -MOST_MOVED; m <= MOST_MOVED; m += 4) {
      if (!fits(&b->status, m) || (like && like->kind == b->kind && like->status + (u32)moved == b->status + (u32)m)) continue;      /* builds of one kind lead to the same places */
      if (!found++) { like = b; moved = m; }
    }
  if (found != 1) { like = 0; moved = 0; }             /* more than one: none of them is to be trusted */
  carplay_other.like = like ? like->sum : 0; carplay_other.moved = moved; carplay_other.code = code;
  carplay_other.ui = like && like->ui ? dipo_word(UI_USED) : 0;
  LOG("[other] to be reported: like %x, moved by %d, ui %x, code %x; %d ways to move the places", carplay_other.like, moved, carplay_other.ui, code, found);
  for (int k = 0; k < PARTS; k++) LOG("[other] code at %x: %x", CODE + k * (int)sizeof part, sums[k]);
}
