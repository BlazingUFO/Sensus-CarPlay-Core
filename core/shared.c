/* shared.c - memory that both sides can use: the decoder's pictures are copied into it once (video.c), and the graphics read them from there (screen.c).
 * Handing a picture over to OpenGL is a second copy, on Qt's drawing thread; it took 15 to 19 ms of each picture in a car.
 *
 * The memory is that of display.c's driver display, from the unit's GraphicsLib.dll. EGL makes an image of it, and OpenGL a texture of the image. What
 * the unit's EGL takes for a "native pixmap" was read out of its wsegl_usermem.dll: width, height, format, address for programs; a row is as long as
 * the width. GraphicsLib.dll says the same of its memory, but with format 0, two bytes a dot, though it has four (0.3.3, in a car: other memory was
 * read). screen.c draws test pictures with it before it is used, and compares every dot. If a start ends badly twice while it is new, or it turns
 * out to be slower, it is not tried again. */
#include "internal.h"

enum { TWO_BYTES, FIVE_BITS, FOUR_BYTES };              /* 5:6:5, 1:5:5:5, 8:8:8:8 with blue first */
enum { NATIVE_PIXMAP = 0x30B0, PRESERVED = 0x30D2, NONE = 0x3038 };
static struct { void *display; void *(*make)(void *, void *, unsigned, void *, const int *); unsigned (*end)(void *, void *); } egl;
static piece part[SHARES];
static void *image[SHARES];
static int trying;                                     /* the mark is there */

static void mark(int on) { if (trying != on) keep_mark(L"share-try", trying = on); }

int shared_may(void)                                   /* once for each start, before anything else here */
{
  if (has_mark(L"share-try")) {
    int twice = has_mark(L"share-try-2");
    LOGE("[shared] the last start ended while the graphics' own memory was new: %s", twice ? "for the second time, not used any more" : "not used this time");
    keep_mark(L"share-try", 0); keep_mark(L"share-try-2", !twice);
    if (twice) keep_mark(L"share-bad", 1);
    return SHARE_NO;
  }
  return has_mark(L"share-bad") ? SHARE_NO : has_mark(L"share-good") ? SHARE_GOOD : SHARE_NEW;
}

int shared_begin(void)
{
  static const int keep[] = { PRESERVED, 1, NONE };
  HANDLE dll = dll_load("libEGL.dll");
  void *(*display)(void) = dll_function(dll, "eglGetCurrentDisplay"), *(*find)(const char *) = dll_function(dll, "eglGetProcAddress");
  if (!display || !find) return 0;
  egl.make = find("eglCreateImageKHR"); egl.end = find("eglDestroyImageKHR");      /* not among the library's own names */
  if (!egl.make || !egl.end || !(egl.display = display())) return 0;
  mark(1);
  for (int i = 0; i < SHARES; i++) {
    if (!piece_make(&part[i], SHARE_ROW, SHARE_ALL)) { LOGE("[shared] no memory for picture %d", i); shared_end(); return 0; }
    const u32 *a = part[i].about;
    LOG("[shared] picture %d: %u KB at %x; %u x %u, %u, %x, %x, %x", i, part[i].bytes >> 10, part[i].at, a[0], a[1], a[2], a[3], a[4], a[5]);
    u32 pixmap[4] = { SHARE_ROW / 4, SHARE_ALL, FOUR_BYTES, a[3] };
    if (a[0] != pixmap[0] || a[1] != pixmap[1] || !a[3] || a[3] & 15) { LOG("[shared] that is not what was expected: not used"); shared_end(); return 0; }
    image[i] = egl.make(egl.display, 0, NATIVE_PIXMAP, pixmap, keep);
    if (!image[i]) image[i] = egl.make(egl.display, 0, NATIVE_PIXMAP, pixmap, 0);
    if (!image[i]) { LOG("[shared] EGL makes no image of it"); shared_end(); return 0; }
  }
  return 1;
}

void *shared_image(int which) { return image[which]; }
u8 *shared_memory(int which) { return part[which].va; }
void shared_works(int well)
{
  keep_mark(L"share-good", well); keep_mark(L"share-bad", !well);
  if (well) keep_mark(L"share-try-2", 0);
  mark(0);
}

void shared_end(void)
{
  for (int i = 0; i < SHARES; i++) {
    if (image[i]) egl.end(egl.display, image[i]);
    image[i] = 0;
    piece_end(&part[i]);
  }
  mark(0);
}
