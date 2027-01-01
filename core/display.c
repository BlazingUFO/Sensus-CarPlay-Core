/* display.c - the driver display: the iPhone's map (map.c) in the place of the car's own behind the wheel, on a thread of its own, until it is not wanted any more. What was
 * there is put back. How that is done is the unit's: display32.c and display30.c, by picture_way.map_show. Nothing here runs before it is asked for. */
#include "car.h"

volatile int display_state;                            /* DISPLAY_... */
unsigned display_drawn, display_ms;                    /* for the log: how often it was drawn, and all the time that took */
void display_crashed(void) { display30_crashed(); display32_crashed(); }

enum { AFTER_ALL = 252 };                              /* the thread: after all that the middle screen needs, Qt's drawing (251) too */
static volatile int wanted;                            /* what display_show was last called with */
static DWORD show_thread(void *what) { display_state = dipo_at->kind->way->map_show(&wanted, (int)what); return 0; }

void display_show(int what)                            /* 0: off, 1: the iPhone's map */
{
  if (!what) { wanted = 0; return; }
  if (display_state > 0) return;
  wanted = what;
  display_state = what;
  HANDLE thread = thread_start("driver display", show_thread, (void *)what, 0, AFTER_ALL);
  if (thread) CloseHandle(thread); else display_state = DISPLAY_NONE;
}
