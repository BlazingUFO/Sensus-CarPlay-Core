/* strip.h - what the app draws on the live map of the driver display: the next turn (a sign, how far, the street, and the lanes if the phone tells them, those
 * to take in white), in place of the phone's own card, which covers the middle of the map. Either on a veil over the map, between the gauges, or
 * below a lower map, there with the song and its cover beside it; or the turn on that lower map and the song alone below. One thread uses it, the one that draws the map. */
#pragma once
#include "unit.h"

enum { STRIP_X = 100, STRIP_Y = 90, STRIP_W = 440, STRIP_H = 84, STRIP_LANES = 46,     /* above it the car shows its red seat belt lamp, over whatever is there (rows 50 to 82, on a photograph) */
       BELOW_Y = 274, BELOW_H = 128 };                 /* where the map ends if the cards are below it, and how high they are. The car's own frame covers the rows from 411 on (on a photograph) */

enum { ART_SMALL = 56, ART_LARGE = 100, ART_POINTS = ART_SMALL * ART_SMALL + ART_LARGE * ART_LARGE };     /* the song's cover, beside the turn and alone: one after the other. blue: in blue cards, else white letters on what is there. art_number: another one for another picture */
typedef struct { int sign, below; const char *distance, *road, *lanes, *title, *artist; const u32 *art; u32 art_number; int blue; } strip_says;      /* sign 0 and "": nothing. below 0: the turn on the map, no song. 1: both below it. 2: the turn on it, the song below */
int  strip_set(const strip_says *s);                   /* 1: it is there now; 0: nothing to say, so it is not */
int  on_arrow(int shape, int x, int y, int w, int h, int thick);     /* 1: the point x, y is on this arrow of a lane, 1 to 9, in w x h points. x, y and thick, half of a stroke: in 1/400 of a point */
void strip_row(int y, u32 *line, int from, int to);     /* lays it over row y of the 640 x 480 points, columns from to to-1 only */
