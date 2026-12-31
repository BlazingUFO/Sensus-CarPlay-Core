/* map_look.c - what the iPhone's map on the driver display looks like: what was chosen, kept in data\map-look, and the address that asks the iPhone for it.
 * map.c passes it on, inside.c says it to the iPhone.
 *
 * The iPhone draws all of it. The address's path says whether it is the map with the next turn, the map alone ("/map") or the next turn alone
 * ("/instructioncard"). The words come from LIVI (f-io), mib2q-carplay-rgi (luka-dev) and mhi2_altscreen_carplay (harman-f), as klusekP's
 * SensusCarPlay-Source puts them together; the code is our own. */
#include "internal.h"

volatile int dim_looks[MAP_LOOKS];

static int good(int what, int v)
{
  static const signed char LEAST[MAP_LOOKS] = { 0, 0, 0, -ZOOM_MOST }, MOST[MAP_LOOKS] = { SHOWS - 1, CARDS - 1, 1, ZOOM_MOST };
  return what >= 0 && what < MAP_LOOKS && v >= LEAST[what] && v <= MOST[what];
}
static const wchar_t *file(wchar_t *w) { wsprintfW(w, L"%smap-look", core->data); return w; }

void looks_remembered(void)
{
  wchar_t w[300];
  DWORD n = 0;
  signed char *v = has_mark(L"map-look") ? ihu_read_file(file(w), &n) : 0;
  int ok = v && n == MAP_LOOKS;
  for (int i = 0; ok && i < MAP_LOOKS; i++) ok = good(i, v[i]);      /* all or nothing: half a file is none */
  for (int i = 0; ok && i < MAP_LOOKS; i++) dim_looks[i] = v[i];
  if (v) ihu_free(v);
}

void dim_look(int what, int value)
{
  wchar_t w[300];
  signed char v[MAP_LOOKS];
  DWORD put = 0;
  if (!good(what, value) || dim_looks[what] == value) return;
  dim_looks[what] = value;
  for (int i = 0; i < MAP_LOOKS; i++) v[i] = (signed char)dim_looks[i];
  HANDLE h = CreateFileW(file(w), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (h == INVALID_HANDLE_VALUE || !WriteFile(h, v, sizeof v, &put, 0) || put != sizeof v) LOGE("[map] map-look cannot be written, error %u", GetLastError());
  if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
  map_look_new(what != LOOK_ZOOM);
}

/* Without a layout an iPhone puts the turn card in a column at the side while it navigates, and moves the middle of the map away from that (0.10.1, in a car); it
 * keeps room for the column even where no card is shown. So the card is at the top unless something else is chosen. */
void look_address(char *to, u32 room)
{
  static const char *const SHOW[SHOWS] = { "", "/map", "/instructioncard" };
  static const char *const CARD[CARDS] = { "&maneuverLayout=topAligned", "&maneuverLayout=leftAligned", "&maneuverLayout=rightAligned", "" };
  int show = dim_looks[LOOK_SHOW];
  fmt(to, (int)room, "maps:/car/instrumentcluster%s?showETA=%s%s", SHOW[show], dim_looks[LOOK_ARRIVAL] ? "no" : "yes", show == SHOW_CARD ? "" : CARD[show == SHOW_MAP ? CARD_TOP : dim_looks[LOOK_CARD]]);
}
