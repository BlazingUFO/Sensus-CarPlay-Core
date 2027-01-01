/* memory.c - see memory.h. From Lysview 2.0 by Zephyre195 */
#include "memory.h"

#define SELF ((HANDLE)0x42)                            /* this program, for ReadProcessMemory: a page that is not there is an error then, not a crash */
enum { RAM = 0x40000000, MOST_BYTES = 8 << 20 };       /* the unit's 2 GB: up to 0xC0000000. The layers begin at 80100000 */
#define RAM_END 0xC0000000u
enum { MAP = 1, UNMAP };                               /* what PhysicalMemory.dll does */

/* ---- the memory of the unit, through the library its own video renderer uses; not cached ---- */
static HANDLE memory;
static BOOL (*library)(HANDLE, DWORD, void *, DWORD, void *, DWORD, DWORD *);

/* Two threads want pieces: that of the driver display, and Qt's drawing thread, once for shared.c. GraphicsLib.dll is not known to bear two calls at once, so this is
 * held while it is called. Nothing else waits for it */
static lock memory_lock;
void pieces_lock(void) { lock_in(&memory_lock); }
void pieces_unlock(void) { lock_out(&memory_lock); }
void pieces_init(void) { lock_init(&memory_lock); }

int memory_open(void)
{
  if (memory) return 1;
  HANDLE core = dll_load("coredll.dll");
  HANDLE (*load)(const wchar_t *) = dll_function(core, "LoadKernelLibrary");
  library = dll_function(core, "KernelLibIoControl");
  HANDLE m = load && library ? load(L"PhysicalMemory.dll") : 0;
  if (!m || m == INVALID_HANDLE_VALUE) { LOGE("[layer] the unit's memory cannot be had, error %u", GetLastError()); return 0; }
  memory = m;
  return 1;
}
u8 *memory_at(u32 at, u32 bytes)
{
  u32 where[2] = { at, bytes }, va = 0;
  if (!library(memory, MAP, where, sizeof where, &va, sizeof va, 0) || !va) { LOGE("[layer] %x cannot be had, error %u", at, GetLastError()); return 0; }
  return (u8 *)va;
}
void memory_unmap(u8 *va)
{
  u32 where[2] = { (u32)va, 0 };
  library(memory, UNMAP, where, sizeof where, 0, 0, 0);
}
u8 *memory_map(u32 at, u32 bytes)                      /* for display30.c. Asked through Windows whether it can be read: memory that is not there is an answer then, not a crash */
{
  u32 one;
  DWORD got = 0;
  BOOL (*look)(HANDLE, const void *, void *, DWORD, DWORD *) = dll_function(dll_load("coredll.dll"), "ReadProcessMemory");
  u8 *va = look && memory_open() ? memory_at(at, bytes) : 0;
  if (va && look(SELF, va, &one, 4, &got) && look(SELF, va + bytes - 4, &one, 4, &got)) return va;
  if (va) { LOGE("[layer] %x cannot be read, error %u", at, GetLastError()); memory_unmap(va); }
  return 0;
}
int memory_is(u32 at, u32 bytes) { return !(at & 15) && bytes && bytes <= MOST_BYTES && at >= RAM && at < RAM_END && bytes <= RAM_END - at; }

/* ---- the library: surfaces that are on no screen, a row a multiple of 64 bytes, four bytes a dot, in one piece ---- */
static struct { void *(*make)(int, int, u32 *), *(*end)(void *); u32 (*where)(void *); } gfx;
void *piece_of(u32 stride, u32 all, u32 *at, u32 *about)      /* about: six words, a "native pixmap" for the unit's EGL */
{
  enum { ROWS_OF = 64, PAGE = 4096 };
  static enum { NOT_ASKED, NOT_THERE, THERE } is;
  if (is == NOT_THERE || stride % ROWS_OF) return 0;
  if (is == NOT_ASKED) {
    is = NOT_THERE;
    if (has_mark(L"memory-try")) { LOGE("[screen] an earlier start ended while it asked the unit for memory: not asked again"); return 0; }
    HANDLE g = dll_load("GraphicsLib.dll");
    if (!g) return 0;
    gfx.make = dll_function(g, "NGFX_CreatePixmapSurface"); gfx.end = dll_function(g, "NGFX_DeletePixmapSurface"); gfx.where = dll_function(g, "?GetCurrent3DRenderAddress@NSurface@@QAAKXZ");
    if (!gfx.make || !gfx.end || !gfx.where) return 0;
    is = THERE;
  }
  keep_mark(L"memory-try", 1);
  void *piece = gfx.make((int)(stride / 4), (int)((all + stride - 1) / stride), about);
  *at = piece ? gfx.where(piece) : 0;
  if (piece && (!memory_is(*at, all) || *at % PAGE)) { LOG("[screen] the unit's memory at %x cannot be used", *at); gfx.end(piece); piece = 0; }
  keep_mark(L"memory-try", 0);
  return piece;
}
void piece_drop(void *it) { gfx.end(it); }
int piece_make(piece *p, u32 stride, u32 rows)
{
  return dll_load("libomxr_core.dll") && piece_make_any(p, stride, rows);      /* not on an IHU 3.0: its graphics are not known */
}
int piece_make_any(piece *p, u32 stride, u32 rows)
{
  memset(p, 0, sizeof *p);
  lock_in(&memory_lock);
  if (memory_open() && (p->it = piece_of(stride, stride * rows, &p->at, p->about))) {
    p->bytes = stride * rows;
    if (!(p->va = memory_at(p->at, p->bytes))) { gfx.end(p->it); p->it = 0; }
  }
  lock_out(&memory_lock);
  return p->it != 0;
}
void piece_end(piece *p)
{
  if (!p->it) return;
  lock_in(&memory_lock);
  memory_unmap(p->va); gfx.end(p->it);
  lock_out(&memory_lock);
  memset(p, 0, sizeof *p);
}
