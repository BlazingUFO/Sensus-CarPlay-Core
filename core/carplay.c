/* carplay.c - the phone's CarPlay picture in full view, from the unit's own programs.
 *
 * The unit's DiPO.exe talks to the iPhone. It tells the phone how large the picture may be, puts the H.264 it gets into shared memory
 * (the "ring"), from where the unit's player takes it, and hands touches on. The menu tells it with one call what is on the screen.
 * So nothing of that is done again here. This
 *   1. writes a larger picture size (the unit has 748 x 480) to where DiPO.exe takes it from when an iPhone connects,
 *   2. makes the menu's call "CarPlay is on the screen" while the app is on the screen, so that the phone sends its picture,
 *   3. reads along in the ring, gives the pictures to a decoder of our own (video.c), and keeps large ones from the unit's player, and
 *   4. tells DiPO.exe where the picture is, and which finger is meant for it.
 * Everything is in memory: when the unit restarts, it is as it was. No file or setting of the unit is changed.
 *
 * All places and names below were read out of the programs of an IHU 3.2, and of a 3.0. Before anything is written, the code of the running
 * DiPO.exe is compared with those by a checksum; with one that is not in BUILDS, this does nothing. */
#include "internal.h"
#include "h264.h"
#include "graph30.h"

volatile int carplay_plane, carplay_lent, carplay_route, carplay_link, carplay_size, carplay_live, carplay_x, carplay_y, carplay_w, carplay_h;
static volatile int wanted, full, new_size, presses, ending;      /* from the page. ending 1: the app is being closed, 2: all is put back */

/* ---- DiPO.exe's memory. It is always loaded at 0x10000 ---- */
enum { CODE = 0x1E000, CODE_BYTES = 0x1A000 };         /* the functions that were read */
typedef struct {
  u32 sum;                                             /* of the code */
  u32 status;                                          /* what the menu last said is on the screen, see SAID_ */
  u32 client;                                          /* -> +settings -> the settings, +0x60: width, height, both in mm, features, pictures a second.
                                                        * -> +told -> what each iPhone is told, +0x10: pictures a second, ?, width, height, both in mm */
  u32 session;                                         /* 3, 4: an iPhone is connected with CarPlay */
  u32 ask_kind;                                        /* what to open on the phone; 0: what was open last */
  u32 screen;                                          /* -> +0x1C: whose the screen is, see OWNER_ */
  u32 input;                                           /* -> +8: the touch thread; +0xC: x, y, w, h of the picture; +0x38: touches are wanted */
  u32 ask, ask_not, stream;                            /* bytes: ask the phone for its screen; but do not; a picture stream runs */
  u32 ui;                                              /* where it has the address of DipoClient.dll's dipo_command_request_ui, for map.c. 0: not known, then there is no map for the driver display */
  u32 settings, told;                                  /* see client */
  u32 other;                                           /* how the menu says that something else is on the screen, see SAID_OTHER */
  u32 phone;                                           /* the screen is the phone's from this owner on */
  u32 fps;                                             /* what the iPhone is asked for */
  const struct older *older;                           /* 0: an IHU 3.2 */
} places;
/* What is different in an IHU 3.0. Its pictures are decoded and shown by the unit's own filters (graph30.c). */
typedef struct older {
  u32 terms;                                           /* offset in what `screen` leads to: how the car has the screen now, see let_go() */
  u32 library, list;                                   /* DiPO.exe's pointer into DipoClient.dll, and how far behind that the list in told_first() is */
} older;
static const older ihu30 = { 8, 0xB810C, 0x1E8E8 };    /* found by kaamo5 (Lysview, https://github.com/kaamo5/lysviewv2.0) */
enum { PLACES = 9 };                                   /* from status to stream: looked for in its code */
static const places BUILDS[] = {
  { 0x4971FD1F, 0xC2ADC, 0xD038C, 0xD0390, 0xD0398, 0xD03A8, 0xD03AC, 0xD03B9, 0xD03BC, 0xD03ED, 0xBF124, 0x3C, 0x2C, 6, 3, 60, 0 },
  { 0x0F5D5C05, 0xC2ACC, 0xD037C, 0xD0380, 0xD0388, 0xD0398, 0xD039C, 0xD03A9, 0xD03AC, 0xD03DD, 0, 0x3C, 0x2C, 6, 3, 60, 0 },      /* found by zengchao0215 (Lysview, pull request 2) */
  { 0xD9E75D0D, 0xBBA60, 0xC9150, 0xC9154, 0xC915C, 0xC916C, 0xC9170, 0xC917D, 0xC9180, 0xC91B1, 0, 0x34, 0x24, 4, 2, 30, &ihu30 },      /* an IHU 3.0, found by kaamo5 */
};
static const places *build = BUILDS;                   /* the one that runs, from known() on */
static const u32 unit_size[6] = { 748, 480, 134, 86, 8, 60 };
static u32 our_size[6] = { FULL_W, FULL_H, 134, 153, 8, 60 };      /* 748 pixels are 134 mm. The last one becomes places.fps */
enum { SAID_CAMERA, SAID_CALL, SAID_MEDIA, SAID_CARPLAY, SAID_OFF, SAID_POPUP };      /* a 3.0 knows only 0 to 4, and 4 is SAID_OTHER there */
#define SAID_OTHER (build->other)
enum { OWNER_CAR = 0, OWNER_LENT, OWNER_PHONE = 3 };   /* 1, 2: lent to the car; 4: the phone's for a while. A 3.0 has 2 for the phone too */

static HANDLE dipo;
static u32 dipo_id;
static HANDLE (*open_process)(DWORD, BOOL, DWORD);
static BOOL (*read_memory)(HANDLE, const void *, void *, DWORD, DWORD *), (*write_memory)(HANDLE, void *, const void *, DWORD, DWORD *);

static int peek(u32 at, void *to, u32 n)
{
  DWORD got = 0;
  return read_memory(dipo, (const void *)at, to, n, &got) && got == n;
}
static u32 word(u32 at) { u32 v = 0; return peek(at, &v, 4) ? v : 0; }
static int poke(u32 at, const void *from, u32 n)
{
  DWORD put = 0;
  if (write_memory(dipo, (void *)at, from, n, &put) && put == n) return 1;
  LOGE("[car] writing %u bytes at %x failed, error %u", n, at, GetLastError());
  return 0;
}
static int poke_word(u32 at, u32 v) { return poke(at, &v, 4); }
int dipo_peek(u32 at, void *to, u32 n) { return peek(at, to, n); }
int dipo_poke(u32 at, const void *from, u32 n) { return poke(at, from, n); }
HANDLE dipo_process(void) { return dipo; }
u32 dipo_ui;

typedef struct { DWORD size, usage, id, heap, module, threads, parent; LONG priority; DWORD flags; wchar_t exe[260]; DWORD base, key; } process_entry;

static int rival;                                      /* Lysview runs: it writes the same places, and does not know of alone() */
/* which programs run: gives DiPO.exe's number, and tells the log who has come and gone */
static u32 programs(void)
{
  static HANDLE (*snapshot)(DWORD, DWORD);
  static BOOL (*done)(HANDLE), (*first)(HANDLE, void *), (*next)(HANDLE, void *);
  static process_entry p;
  static struct { u32 id; int there; wchar_t exe[32]; } have[96];
  static int n, before;
  static const wchar_t name[] = L"dipo.exe", other[] = L"lysview.exe";
  u32 id = 0;
  int i;
  if (!snapshot) {
    HANDLE t = dll_load("toolhelp.dll"), core = dll_load("coredll.dll");
    open_process = dll_function(core, "OpenProcess"); read_memory = dll_function(core, "ReadProcessMemory"); write_memory = dll_function(core, "WriteProcessMemory");
    done = dll_function(t, "CloseToolhelp32Snapshot"); first = dll_function(t, "Process32First"); next = dll_function(t, "Process32Next");
    snapshot = dll_function(t, "CreateToolhelp32Snapshot");
  }
  if (!snapshot || !done || !first || !next || !open_process || !read_memory || !write_memory) return 0;
  HANDLE h = snapshot(2 | 0x40000000, 0);              /* programs, without their heaps */
  if (h == INVALID_HANDLE_VALUE) return 0;
  for (i = 0; i < n; i++) have[i].there = 0;
  rival = 0;
  p.size = sizeof p;
  for (int ok = first(h, &p); ok; ok = next(h, &p)) {
    for (i = 0; name[i] && (p.exe[i] | 32) == (name[i] | 32); i++) ;
    if (!name[i] && !p.exe[i]) id = p.id;
    for (i = 0; other[i] && (p.exe[i] | 32) == (other[i] | 32); i++) ;
    if (!other[i] && !p.exe[i]) rival = 1;
    for (i = 0; i < n && have[i].id != p.id; i++) ;
    if (i == 96) continue;
    if (i == n) {
      n++; have[i].id = p.id;
      for (int k = 0; k < 32; k++) if (!(have[i].exe[k] = k < 31 ? p.exe[k] : 0)) break;
      if (before) LOG("[unit] %S has started", have[i].exe);
    }
    have[i].there = 1;
  }
  done(h);
  for (i = 0; i < n; ) if (have[i].there) i++; else { LOG("[unit] %S has ended", have[i].exe); have[i] = have[--n]; }
  before = 1;
  return id;
}

/* Two apps on this core must not both write. The first one has this name for as long as it runs; the unit takes it back when the app ends, however it does. */
static int alone(void)
{
  static HANDLE mine;
  if (mine) return 1;
  HANDLE unit = LoadLibraryW(L"coredll.dll");          /* asked for by name: no app that ran in a car has needed it, and an app that needs what is not there does not start */
  void (*clear)(DWORD) = unit ? GetProcAddressW(unit, L"SetLastError") : 0;
  if (!clear) return 1;                                /* an old 183 would look like another app */
  clear(0);
  HANDLE h = CreateMutexW(0, 0, L"CarPlayCoreOwner");
  if (h && GetLastError() == 183) { CloseHandle(h); return 0; }
  mine = h;
  return 1;
}

/* Which build runs, by the checksum of its code. That does not say whether our places are right for it. But its code has the address of each of
 * them, as whole words, wherever it uses one (4 to 19 times each in 4971FD1F). So a build of which one is not there is left alone too. */
static int known(void)
{
  static u32 part[1024];
  u32 sum = 0x811C9DC5u, seen[PLACES] = { 0 };
  const places *b = BUILDS, *end = BUILDS + sizeof BUILDS / sizeof *BUILDS;
  for (int again = 0; again < 2; again++) {
    for (u32 at = CODE; at < CODE + CODE_BYTES; at += sizeof part) {
      if (!peek(at, part, sizeof part)) { LOGE("[car] DiPO.exe cannot be read at %x, error %u", at, GetLastError()); return LINK_CLOSED; }
      for (int i = 0; i < 1024; i++) {
        if (!again) sum = (sum ^ part[i]) * 0x01000193u;
        else for (int k = 0; k < PLACES; k++) seen[k] += part[i] == (&b->status)[k];
      }
    }
    if (again) break;
    while (b < end && b->sum != sum) b++;
    if (b == end) { LOGE("[car] this DiPO.exe is another one: %x. Nothing is changed", sum); return LINK_OTHER; }
  }
  LOG("[car] this DiPO.exe is %x; its code has our places %u %u %u %u %u %u %u %u %u times", sum, seen[0], seen[1], seen[2], seen[3], seen[4], seen[5], seen[6], seen[7], seen[8]);
  for (int k = 0; k < PLACES; k++) if (!seen[k]) { LOGE("[car] it does not use %x. Nothing is changed", (&b->status)[k]); return LINK_OTHER; }
  build = b; dipo_ui = b->ui; our_size[5] = b->fps;
  if (b->older) { LOG("[car] an IHU 3.0: the unit's own filters decode and show the picture"); graph30_check(); video_plane = carplay_plane = 1; }
  return LINK_READY;
}

/* ---- the call that the menu makes. The menu's programs call each other through shared memory: a number of the function and its
 * arguments go into the callee's queue, and two events are set: one for a callee that is in a call already, one that wakes it. After the
 * answer it waits, without a limit, for the first event once more, and does nothing else until then: no iPhone, no touches, no menu.
 * Shared memory of theirs has its size in front, 4 bytes. ---- */
typedef struct { u32 bytes, room, put, got, state, data[4]; } queue;
enum { QUEUE_ROOM = 0x10400, FREE = 0, CALLED = 1, DONE = 4 };      /* 2: it runs, 3: its answer did not fit */
static volatile queue *calls;
static HANDLE calls_lock, calls_event, calls_wake;

static void *shared(const wchar_t *name)               /* only if it is there already */
{
  HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, 0, PAGE_READWRITE, 0, 0x100, name);
  if (h && GetLastError() != 183) { CloseHandle(h); h = 0; }
  void *p = h ? MapViewOfFile(h, 2, 0, 0, 0) : 0;
  if (!p) LOGE("[car] there is no shared memory %S", name);
  return p;
}

static int find_calls(void)
{
  static wchar_t w[80];
  const u8 *list = shared(L"UI_FUNCDB_SHAREDINFO_MEMORY");
  if (!list) return 0;
  list += 4;
  int n = *(const int *)(list + 0x80), i, mine = -1;
  for (i = 0; i < n && i < 40; i++) {
    u32 id = *(const u32 *)(list + 0x2888 + 4 * i);
    if (id == dipo_id) mine = i;
  }
  if (mine >= 0) {
    const wchar_t *wake = (const wchar_t *)(list + 0x1488 + 128 * mine);
    LOG("[car] called as %d: %S, woken by %S", mine, (const wchar_t *)(list + 0x88 + 128 * mine), wake);
    calls_wake = CreateEventW(0, 0, 0, wake);
  }
  UnmapViewOfFile(list - 4);
  if (mine < 0) { LOGE("[car] DiPO.exe is not among the %d programs that can be called", n); return 0; }
  wsprintfW(w, L"UI_FUNCDB_QUEUE_FUNCTION_%02d", mine);
  volatile queue *q = shared(w);
  if (!q) return 0;
  if (q->room != QUEUE_ROOM) { LOGE("[car] its queue has another form: %x %x", q->bytes, q->room); return 0; }
  wsprintfW(w, L"UI_FUNCDB_QUEUE_SYNC_FUNCTION_%02d", mine);
  calls_lock = CreateMutexW(0, 0, w);
  wsprintfW(w, L"UI_FUNCDB_SERVER_FUNCWAIT_%02d", mine);
  calls_event = CreateEventW(0, 0, 0, w);
  if (!calls_lock || !calls_event || !calls_wake) return 0;
  calls = q;
  return 1;
}

/* function 0: what is on the screen now. The menu fills the queue without its lock, so one that has just changed is left alone. */
static int say(u32 what)
{
  if (!calls && !find_calls()) return 0;
  for (int i = 0; i < 100; i++) {
    u32 put = calls->put, state = calls->state;
    Sleep(5);
    if (state != FREE || calls->state != FREE || calls->put != put || WaitForSingleObject(calls_lock, 200)) continue;
    int ours = calls->state == FREE && calls->put == put;
    if (ours) {
      calls->got = 0; calls->data[0] = 0; calls->data[1] = what; calls->put = 8;
      __sync_synchronize();
      calls->state = CALLED;
      SetEvent(calls_event); SetEvent(calls_wake);
    }
    ReleaseMutex(calls_lock);
    if (!ours) continue;
    u32 t = GetTickCount();
    while (calls->state < 3 && GetTickCount() - t < 2000) Sleep(1);
    state = calls->state;
    WaitForSingleObject(calls_lock, 1000);             /* it has the lock until it has cleared the event for the wait after its answer */
    calls->state = FREE;
    ReleaseMutex(calls_lock);
    SetEvent(calls_event);
    if (state == DONE) LOG("[car] said that %u is on the screen, done after %u ms", what, GetTickCount() - t);
    else LOGE("[car] said that %u is on the screen, but no answer: %u", what, state);
    return state == DONE;
  }
  LOGE("[car] its queue does not get free: %u", calls->state);
  return 0;
}

/* ---- what is going on in DiPO.exe ---- */
static struct { u32 settings, told, screen, input, session, status, owner, stream; } is;

/* The first iPhone after the unit's start is told the size in the settings, which is then noted down for all that follow. From then on the
 * settings only scale touches, so they have to be what the connected iPhone has. */
static int size_in(const u32 *v, int n)                /* 1: ours, 0: the unit's, -1: neither */
{
  return !memcmp(v, our_size, 4u * (u32)n) ? 1 : !memcmp(v, unit_size, 4u * (u32)n) ? 0 : -1;
}
static int set_settings(int ours)
{
  const u32 *to = ours ? our_size : unit_size;
  LOG("[car] picture size in the settings: %ux%u", to[0], to[1]);
  log_sync();
  return poke(is.settings, to, sizeof our_size);
}
static int set_told(int ours)
{
  const u32 *to = ours ? our_size : unit_size;
  LOG("[car] the next iPhone is told %ux%u", to[0], to[1]);
  log_sync();
  return poke(is.told + 0x18, to, 16) && poke_word(is.told + 0x10, to[5]);
}

static int told_ours(void) { u32 t[4]; return is.told && peek(is.told + 0x18, t, sizeof t) && size_in(t, 4) == 1; }

static int sizes(void)                                 /* does what the page has asked for; gives carplay_size, or -1: out of reach */
{
  u32 v[6], t[4];
  int wish = new_size, alone = is.session <= 1 || !is.told;      /* no iPhone, or none has been told a size yet, though the first may be connecting */
  if (!is.settings || !peek(is.settings, v, sizeof v)) return 0;
  if (build->older && is.told && peek(is.told + 0x18, t, sizeof t) && size_in(t, 4) < 0) {      /* a 3.0 has not written there yet: it may be anything */
    static u32 unknown;
    if (unknown != is.told) { unknown = is.told; LOGE("[car] what iPhones are told is not a size we know, left alone: %x: %x %x %x %x", is.told, t[0], t[1], t[2], t[3]); }
    new_size = 0;                                      /* no iPhone would get the size that is wished for */
    return size_in(v, 6) > 0 ? 3 : 0;
  }
  int has = size_in(v, 6), next = is.told && peek(is.told + 0x18, t, sizeof t) ? size_in(t, 4) : has;      /* this iPhone, the next one */
  if (has < 0 || next < 0) {
    if (!wish) return 0;
    LOGE("[car] not the size that was expected, left alone: %ux%u, %ux%u mm, %x, %u a second; next %d", v[0], v[1], v[2], v[3], v[4], v[5], next);
    return -1;
  }
  if (wish) {
    if (is.told && next != (wish > 0) && !set_told(wish > 0)) return -1;
    if (is.told || is.session <= 1) new_size = 0;      /* or the first iPhone is just connecting: once more when it is noted down */
    next = wish > 0;
  }
  int to = alone ? next : carplay_w != FULL_W ? has : carplay_h == FULL_H ? 1 : carplay_h == (int)unit_size[1] ? 0 : has;
  if (to != has && !set_settings(to)) return -1;
  return to ? next ? 2 : 3 : next ? 1 : 0;
}

/* ---- the unit's player: its decoder is set up for 748 x 480. See guard() ---- */
enum { ALL, FIRST, NONE };                             /* what it gets of the stream: all; to be seen by the first picture; nothing */
static volatile int player_gets;
static const volatile u32 *guarded;                    /* once the guard runs: how much is in the ring */

/* An iPhone that has connected tells DiPO.exe who has the screen: the car. Until that has come, nothing may be noted or asked: DiPO.exe would take our
 * note back, and have the menu switch to its own CarPlay page at the phone's next word. DiPO.exe keeps something of each such word at input + 0x40: 0, 1
 * or 2. Only its keys use it, and look for 1 and 2. So a 3 put there while the iPhone connects is gone once its first word has come. */
#define NOT_YET 3u
static u32 connected;                                  /* since when; 0: it was when the app started, or it has been asked since */
static void await_word(void)                           /* at each look, whether or not the page wants the picture just then */
{
  static int put, before = -1;
  if (is.session == 4 && before != 4) connected = before >= 0 ? GetTickCount() | 1 : 0;
  before = (int)is.session;
  if (is.session != 2 && is.session != 3) { if (is.session != 4) put = 0; return; }
  if (!put && is.input && !build->older) put = poke_word(is.input + 0x40, NOT_YET);      /* on a 3.0 it is not known whether that place is the same */
}
static int word_came(void) { return !is.input || word(is.input + 0x40) != NOT_YET; }

/* A 3.0's DipoClient.dll makes a new object for each connection and adds it to a list, but tells every iPhone what is in the first one. The client
 * only has the newest, and none while no iPhone is there. The list: 0x56, 1, ...; +0x1C: how many; +0x20 -> they. By kaamo5. */
static u32 told_first(u32 client)
{
  enum { KIND = 0x156, COUNT = 7, ITEMS = 8, WORDS };
  static int said_so;
  u32 list, head[WORDS];
  if (build->older) {
    u32 code = word(build->older->library);
    if (code && peek(code + build->older->list, &list, 4)) {
      if (!list) return 0;
      if (peek(list, head, sizeof head) && (head[0] & 0xFFFF) == KIND) return head[COUNT] ? word(head[ITEMS]) : 0;
    }
    if (!said_so) { said_so = 1; LOGE("[car] the list of what iPhones are told cannot be read (%x, error %u): the size may be wrong after the iPhone was unplugged", code, GetLastError()); }
  }
  return client ? word(client + build->told) : 0;
}

static int look(void)                                  /* 0: DiPO.exe is not there any more */
{
  static u32 told[4] = { 99, 99, 99, 99 };
  u32 client;
  u8 stream = 0;
  if (!peek(build->client, &client, 4)) return 0;
  is.settings = client ? word(client + build->settings) : 0; is.told = told_first(client);
  if (is.settings) is.settings += 0x60;
  is.screen = word(build->screen); is.input = word(build->input);
  is.session = word(build->session); is.status = word(build->status); is.owner = is.screen ? word(is.screen + 0x1C) : 0;
  peek(build->stream, &stream, 1); is.stream = stream;
  u32 turns = build->older ? 0 : word(build->input + 4), route = turns ? word(turns + 8) : 0;      /* DiPOAppAppState: who guides. A route in the car's own navigation ends the iPhone's, and the other way round. Not looked for on a 3.0 */
  if (route <= 2 && (int)route != carplay_route) LOG("[car] a route is guided by %s", !route ? "nobody" : route == 1 ? "the iPhone" : "the car's own navigation, which ends one of the iPhone's");
  if (route <= 2) carplay_route = (int)route;
  if (guarded && !is.stream && (player_gets == ALL || !*guarded)) player_gets = FIRST;
  if (told[0] != is.session || told[1] != is.status || told[2] != is.owner || told[3] != is.stream)
    LOG("[car] iPhone %u, on the screen %u, owner %u, stream %u", told[0] = is.session, told[1] = is.status, told[2] = is.owner, told[3] = is.stream);
  await_word();
  int phone = is.session == 3 || is.session == 4;
  static int refused;                                  /* then the page says that it is out of reach */
  int size = refused ? 0 : sizes();
  if (size < 0) refused = 1;
  if (refused) size = new_size = 0;
  carplay_size = size;
  carplay_link = refused ? LINK_CLOSED : phone ? LINK_PHONE : LINK_READY;
  return 1;
}

/* ---- the picture's place, for touches ---- */
static u32 area_was[4];
static void place_touches(const u32 *a)
{
  u32 v[4], thread = word(is.input + 8);
  if (is.input && peek(is.input + 0xC, v, 16) && memcmp(v, a, 16)) {
    if (!area_was[2]) memcpy(area_was, v, 16);
    LOG("[car] touches: from %u,%u %ux%u to %u,%u %ux%u", v[0], v[1], v[2], v[3], a[0], a[1], a[2], a[3]);
    poke(is.input + 0xC, a, 16);
  }
  if (thread && peek(thread + 0xF0, v, 16) && memcmp(v, a, 16)) poke(thread + 0xF0, a, 16);
}

/* ---- taking the screen for the phone, and giving it back ---- */
/* Who has the screen, for us. One variable, and it changes only in turn_to():
 *   IDLE     not to be shown, or no iPhone
 *   CONNECTING  to be shown, and the iPhone's connection is not complete yet
 *   WAITING  to be shown, and the car has the screen: the phone is asked as soon as the menu says something that allows it
 *   OURS     the phone has the screen and its picture is here
 *   LENT     it was ours, and the car has it for the camera, a call or while the screen is dark
 * IDLE -> CONNECTING -> WAITING -> OURS -> LENT -> WAITING; OURS -> WAITING where the menu takes the screen for good; from all to IDLE at the end.
 * What leads from one to the next is what DiPO.exe has noted. That stays until the next word, so it does not matter when it is read. */
enum { IDLE, CONNECTING, WAITING, OURS, LENT };
static int phase;
static void turn_to(int next)
{
  static const char *const names[] = { "idle", "connecting", "waiting", "ours", "lent" };
  if (next == phase) return;
  LOG("[car] the screen: %s -> %s", names[phase], names[next]);
  phase = next;
}
static const u8 no = 0;
static u32 said;                                       /* what the menu itself said last */

#define NOT_TAKEN_IN 0xFFFFFFFFu
static u32 wait_status(u32 v, u32 from)                /* a call is only noted down; its one thread for all of this comes to it later. Gives v or NOT_TAKEN_IN. On a 3.0 also what the menu said meanwhile, if that is not `from` */
{
  u32 t = GetTickCount();
  for (; GetTickCount() - t < 3000; Sleep(5)) {
    u32 owner = v == SAID_CARPLAY && !build->older ? word(is.screen + 0x1C) : OWNER_CAR;
    if (owner == 1 || owner == 2) break;               /* the camera or a call was quicker: take() goes on from there */
    u32 now = word(build->status);
    if (now == v) { LOG("[car] %u taken in after %u ms", v, GetTickCount() - t); return v; }
    if (build->older && now != from) { LOG("[car] the menu said %u just before our %u", now, v); return now; }
  }
  LOGE("[car] %u is not taken in", v);
  return NOT_TAKEN_IN;
}

/* What the menu says right before we do is noted down first, and ours then wipes it out. If it was the camera, nobody would know any more that it is on:
 * so the menu's word is put back once ours has been taken in. On a 3.0, where the camera has the same video surface as our picture. */
static void menu_was_first(u32 ours, u32 menu)
{
  enum { LATE_MS = 1000 };
  if (!build->older) return;
  for (u32 t = GetTickCount(); GetTickCount() - t < LATE_MS; Sleep(5)) {
    if (word(build->status) != ours) continue;
    LOG("[car] the menu's %u is put back", menu);
    poke_word(build->status, menu);
    return;
  }
}

static int car_takes(void)                             /* the menu says that something else is on the screen; that is news, as CarPlay is noted as what it said last */
{
  if (!poke_word(build->status, SAID_CARPLAY) || !say(SAID_OTHER)) return 0;
  u32 now = wait_status(SAID_OTHER, SAID_CARPLAY);
  if (now == SAID_OTHER && word(build->status) == SAID_OTHER) poke_word(build->status, said);      /* anything else is the menu's own word, and stays. Not taken in yet: it has to be news still when it is */
  if (now != SAID_OTHER && now != NOT_TAKEN_IN) menu_was_first(SAID_OTHER, now);
  return now == SAID_OTHER;
}

/* A 3.0 tells each new iPhone that the car has the screen and that it may never take it. Only when the car takes the screen back from the unit's
 * own CarPlay does it say "you may, if the user wants it". Until then the phone answers our question with "the car has the screen". So the car is
 * made to take the screen back once before we ask. By kaamo5. */
static int let_go(void)                                /* 0: it failed, and the phone would refuse */
{
  enum { TAKE = 1, NEVER = 1000, ANSWER_MS = 500 };
  u32 t[5];                                            /* what the car did last, how urgent, and who may do when: take, borrow, end a loan */
  if (!is.screen || is.owner != OWNER_CAR) return 1;
  if (!peek(is.screen + build->older->terms, t, sizeof t)) return 0;
  LOG("[car] the car has the screen: %u, %u, taking %u, borrowing %u, ending %u", t[0], t[1], t[2], t[3], t[4]);
  if (t[0] == TAKE && t[2] != NEVER) return 1;         /* after a refusal it is not TAKE */
  if (!poke_word(is.screen + 0x1C, OWNER_PHONE)) return 0;
  if (!car_takes()) {                                  /* all as it was, so that nothing happens when it is taken in late */
    if (word(is.screen + 0x1C) == OWNER_PHONE) poke_word(is.screen + 0x1C, OWNER_CAR);
    if (word(build->status) == SAID_CARPLAY) poke_word(build->status, said);
    return 0;
  }
  Sleep(ANSWER_MS);                                    /* the phone's answer to that must not come after our question */
  if (!peek(is.screen + build->older->terms, t, sizeof t)) return 0;
  LOG("[car] the phone may take it now: %u, %u, taking %u; owner %u", t[0], t[1], t[2], word(is.screen + 0x1C));
  if (t[2] != NEVER) return 1;                         /* 500 in a car, six times of six */
  LOGE("[car] it still may not: something came in between, the camera for one, and is not noted any more. Not asked again without a tap");
  return 0;
}

/* While the camera, a call or a dark screen has the screen that was ours, it is lent to the car. If the menu says "CarPlay" at the end, DiPO.exe asks
 * the phone, and when that answers, has the menu switch to its own CarPlay page, which ends this app. Nothing done after that word would be sure to
 * come before the answer. But DiPO.exe passes over a word that it has noted already. So "CarPlay" is noted while the screen is still lent: then only
 * another word gives the screen back, and of "CarPlay" there remains the mark at input + 0x38, which stays. Both can be read at any later time. */
static u32 lent_word, lent_over;                       /* what the menu said; since when it is over */
static int is_lent(void) { return !build->older && (is.owner == 1 || is.owner == 2); }      /* not on a 3.0, where 2 is the phone, and where nobody has read whether "CarPlay" does the same */
static void lend(void)
{
  turn_to(LENT); lent_word = is.status; carplay_lent = 1;
  if (is.input) poke_word(is.input + 0x38, 0);         /* DiPO.exe does the same, but only after it has noted the word: until then the mark is an old one */
  LOG("[car] the screen is lent; \"CarPlay\" is noted meanwhile: %d", poke_word(build->status, SAID_CARPLAY));
}

static int taken_older(u32 in)                         /* the end of take() on a 3.0. in: what wait_status() gave */
{
  if (in == SAID_CARPLAY && word(is.screen + 0x1C) == OWNER_LENT) in = SAID_CAMERA;      /* both came at once. A call lends it too, and is waited for in the same way */
  if (in == NOT_TAKEN_IN) return 0;
  if (in != SAID_CARPLAY) { menu_was_first(SAID_CARPLAY, in); turn_to(WAITING); return 1; }      /* the car has the screen */
  poke_word(build->status, said);
  is.status = said;
  return 1;
}

/* As the screen is already noted as the phone's, DiPO.exe asks the phone but does not ask the menu to switch to its own CarPlay page,
 * which would end this one. Then its note of what the menu said is put back, so that the menu's next word counts as news. */
static int take(void)                                  /* 0: it failed. 1, and still WAITING, on a 3.0: the menu has said something else, and worker() begins anew */
{
  static const u8 yes = 1;
  said = is.status;
  if (build->older) {
    if (word(build->status) != said) return 1;         /* that was up to 250 ms old. let_go() writes there, and the camera's word must not be lost */
    int may = let_go();
    if (ending || word(build->status) != said) return 1;
    if (!may) return 0;
  }
  LOG("[car] asking the phone for its screen; the menu said %u", said);
  log_sync();
  if (!is.screen || !poke_word(is.screen + 0x1C, OWNER_PHONE)) return 0;
  if (!poke_word(build->ask_kind, 0) || !poke(build->ask_not, &no, 1) || !poke(build->ask, &yes, 1) || !say(SAID_CARPLAY)) { poke(build->ask, &no, 1); poke_word(is.screen + 0x1C, is.owner); return 0; }
  turn_to(OURS);
  u32 in = wait_status(SAID_CARPLAY, said);
  if (build->older) return taken_older(in);
  if (in == SAID_CARPLAY) poke_word(build->status, said);
  /* The camera or a call may have come in between. Its word may be the one that was just written over, but who has the screen was noted before that. */
  is.status = word(build->status); is.owner = word(is.screen + 0x1C);
  if (is_lent()) {
    if (is.status == said || is.status == SAID_CARPLAY) is.status = is.owner == 2 ? SAID_CAMERA : SAID_OFF;
    LOG("[car] the car took the screen at the same moment");
    lend();
    return 1;
  }
  return in == SAID_CARPLAY;
}

static void give_back(void)
{
  if (phase != OURS) return;
  turn_to(WAITING);
  is.status = word(build->status); is.owner = word(is.screen + 0x1C);
  LOG("[car] giving the screen back; the menu said %u, owner %u", is.status, is.owner);
  if (is.status != said) return;                       /* the menu has done it */
  poke(build->ask, &no, 1);                                   /* if it has not asked yet, it must not: the phone's answer would bring up the unit's own CarPlay */
  if (is.owner >= build->phone) car_takes();
}

/* LENT, after each look() */
static void lent_look(u32 now)
{
  int marked = is.input && word(is.input + 0x38) == 1;
  if (is_lent() && is.status != SAID_CARPLAY) { lend(); return; }      /* a call during the camera, or the like */
  if (is_lent() && !marked) { is.status = lent_word; return; }
  turn_to(WAITING); carplay_lent = 2; lent_over = now;
  LOG("[car] no longer lent; the menu says %u, owner %u, \"CarPlay\" %d", is.status, is.owner, marked);
  if (is_lent()) { if (say(SAID_OTHER)) wait_status(SAID_OTHER, SAID_CARPLAY); }       /* it said "CarPlay", which was passed over: the car takes the screen, then the phone is asked as ever */
  else if (is.status == SAID_CARPLAY && !marked) poke_word(build->status, SAID_OTHER);      /* our note came just after the menu's word */
  is.status = word(build->status); is.owner = word(is.screen + 0x1C);
}

/* the app ends meanwhile: DiPO.exe is to take in the menu's next word, or the one that it passed over */
static void lent_end(void)
{
  if (phase == LENT && word(build->status) == SAID_CARPLAY) {
    int marked = is.input && word(is.input + 0x38) == 1;
    poke_word(build->status, lent_word);
    if (marked) say(SAID_CARPLAY);
  }
  carplay_lent = 0;
}

/* ---- the ring. A record is its length, the data, and zeros up to a multiple of 4; it goes on at the start of the data where it does not
 * fit. Each picture is two records: 8 bytes of time, then H.264. The writer moves `put` on after the length and after the data. */
#define RING 0x70800u
typedef struct { u32 magic, put, got, used, readers, stop; u8 data[RING]; } ring_map;      /* stop: the reader is to end, once it is empty */
static volatile ring_map *ring;
static HANDLE ring_lock, ring_event;
static u8 *picture;
static u32 at, seen, was_behind;                       /* where we are; `put` a round ago: what is before it has surely arrived in memory */
static u32 first_seen, got_before, got_moved;
static int begun, need_key, lost;
static struct { u32 pictures, bytes, keys, most, freed; } count;
static u32 keys_all;
u32 carplay_keys(void) { return keys_all; }
static u32 came;                                       /* when the last picture did */
static h264_sps stream_is;

/* The unit's player is set up for 748 x 480 and its decoder fails with anything larger. So larger pictures are taken out before it sees them,
 * and it goes on waiting for its first one, as it does while nothing moves on the phone. Of the threads that wait for the ring's event only the
 * most urgent one is woken: this one. Two signals are not for it and are given back: "stop", for which the player is waited for, and pictures of
 * the unit's own size. read_ring() finds the pictures all the same, as it goes by `put` only. This runs from an iPhone's connection on, as the
 * unit's own CarPlay page may be the one that asks for the pictures. */
static struct { u32 hidden, slipped; } gate;

static int first_is_large(void)                        /* at `got`: 8 bytes of time with their length, a picture's length, its first unit's length, that unit */
{
  u8 b[64];
  h264_sps s;
  for (u32 i = 0; i < sizeof b; i++) b[i] = ring->data[(ring->got + 16 + i) % RING];
  u32 n = (u32)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3];
  return h264_read_sps(&s, b + 4, n < 60 ? n : 60) && (s.width > (int)unit_size[0] || s.height > (int)unit_size[1]);
}

static DWORD guard(void *unused)
{
  u32 left = 0;                                        /* where `got` was put last */
  (void)unused;
  touch_stack(2);
  for (;;) {
    if (player_gets == ALL) { Sleep(20); continue; }
    DWORD r = WaitForSingleObject(ring_event, 100);
    if (r && r != 258) { LOGE("[ring] its event cannot be waited for: %x", r); player_gets = ALL; continue; }
    r = WaitForSingleObject(ring_lock, 1000);
    if (r && r != 0x80) continue;                      /* 0x80: ours, though another program ended with it */
    if (ring->used) {
      if (player_gets == FIRST) player_gets = !ring->stop && first_is_large() ? NONE : ALL;
      if (player_gets == NONE && ring->got != left) gate.slipped++;
      if (player_gets == NONE && *(volatile u32 *)(ring->data + ring->got % RING) == 8) { ring->got = ring->put; ring->used = 0; gate.hidden++; }
    }
    left = ring->got;
    int others = ring->used || ring->stop;
    if (others) SetEvent(ring_event);
    ReleaseMutex(ring_lock);
    if (others) Sleep(10);                             /* so that it is the other one that waits now */
  }
  return 0;
}

static int open_ring(void)
{
  if (!ring) {
    volatile ring_map *r = shared(L"DIPOQUEUEMEM");
    if (!r) return 0;
    if (r->magic != 0x11435612) { LOGE("[ring] another form: %x", r->magic); return 0; }
    ring_lock = CreateMutexW(0, 0, L"DIPOQUEUELOCK"); ring_event = CreateEventW(0, 0, 0, L"DIPOQUEUEEVENT");
    if (!(picture = ihu_alloc(RING)) || !ring_lock || !ring_event) return 0;
    ring = r;
    if (thread_start("guard", guard, 0, 0, 100)) guarded = &r->used;
  }
  at = seen = ring->put; was_behind = 0;
  got_before = ring->got; got_moved = GetTickCount();
  begun = 0; first_seen = 0; need_key = 1; lost = 0;
  LOG("[ring] open: put %u, got %u, used %u, %u open it", ring->put, ring->got, ring->used, ring->readers);
  return 1;
}

/* The phone sends each unit with its length in front, 4 bytes, the highest first. The decoder wants start codes, which are as long. */
void set_start_codes(u8 *p, u32 n)
{
  static const u8 code[4] = { 0, 0, 0, 1 };
  u32 i, k;
#define UNIT_BYTES (k = (u32)p[i] << 24 | p[i + 1] << 16 | p[i + 2] << 8 | p[i + 3])
  for (i = 0; n - i > 4 && UNIT_BYTES && k <= n - i - 4; i += 4 + k) ;
  if (i != n) return;                                  /* those are no lengths */
  for (i = 0; i < n; i += 4 + k) { UNIT_BYTES; memcpy(p + i, code, 4); }
}

static void show_picture(u32 n, u32 now)
{
  static int odd;
  h264_info i;
  set_start_codes(picture, n);
  h264_look(&i, picture, n);
  if (!i.starts || i.bad) { if (odd++ < 5) { char h[80]; LOGE("[ring] %u bytes that are no H.264: %s", n, hex_text(h, sizeof h, picture, n, 16)); } return; }
  count.pictures++; count.bytes += n; came = now;
  if (n > count.most) count.most = n;
  if (build->older && is.status == SAID_CAMERA) return;      /* no decoder is opened beside the camera there: it has the same video surface */
  if (i.sps) {
    h264_sps s;
    char h[200];
    LOG("[ring] settings in %u bytes, units %x: %s", n, i.types, hex_text(h, sizeof h, i.sps, i.sps_bytes, 40));
    if (!h264_read_sps(&s, i.sps, i.sps_bytes) || s.width > FULL_W || s.height > FULL_H) { LOGE("[ring] a picture of %dx%d cannot be shown", s.width, s.height); return; }
    if (s.width != stream_is.width || s.height != stream_is.height || !carplay_w) {
      stream_is = s;
      LOG("[ring] the phone sends %dx%d, profile %d, level %d", s.width, s.height, s.profile, s.level);
      int block = build->older ? 0 : 15;               /* whole blocks, of which the last ones are cut off. A 3.0's filters are told the size as it is */
      video_start((s.width + block) & ~block, (s.height + block) & ~block, 0, 0, s.width, s.height);
      carplay_x = FULL_X + (FULL_W - s.width) / 2; carplay_y = FULL_Y + (FULL_H - s.height) / 2; carplay_h = s.height; carplay_w = s.width;
    }
    need_key = 0;
  }
  if (i.types & 1 << 5) { count.keys++; keys_all++; }
  if (need_key) return;                                /* nothing to begin with yet */
  video_push(picture, n, now, i.body == ~0u);          /* settings alone go in front of the next picture */
}

/* How long the unit's player has to have left the ring alone before it is emptied. Once is enough to know it, and a 3.0's has been ended by us: a moving
 * map fills the ring within a second there (96 % were seen). */
enum { IDLE_MS = 1000, IDLE_AGAIN_MS = 100 };
static void read_ring(u32 now)
{
  u32 end = seen, behind = (ring->put - at + RING) % RING;
  seen = ring->put;
  __sync_synchronize();
  if (behind < was_behind) { LOGE("[ring] overtaken by the writer"); at = seen; was_behind = 0; lost = 1; return; }
  if (ring->got != got_before || !ring->used) { got_before = ring->got; got_moved = now; if (first_seen) begun = 1; }
  if (!begun) {                                        /* the unit's player goes first: it gets its decoder before we ask for one */
    was_behind = behind;
    if (behind && !first_seen) { first_seen = now; got_moved = now; LOG("[ring] something comes"); }
    if (!first_seen || now - first_seen < 2000) return;
    LOG("[ring] the unit's player has taken nothing for two seconds");
    begun = 1;
  }
  while (video_room() > 1) {
    if (at == RING && end != RING) at = 0;
    if (at == end || at + 4 == end) break;             /* nothing, or only its length */
    u32 n = *(volatile u32 *)(ring->data + at), from = at + 4, part = RING - from;
    if (!n || n > RING - 8) { LOGE("[ring] a length of %x at %u", n, at); at = seen; lost = 1; break; }
    if (n < part) part = n;
    copy_fast(picture, (const void *)(ring->data + from), part);
    copy_fast(picture + part, (const void *)ring->data, n - part);
    u32 next = part < n ? ((n + 3) & ~3u) - part : from + ((n + 3) & ~3u);
    if ((ring->put - at + RING) % RING < behind) { LOGE("[ring] overtaken by the writer while reading"); at = ring->put; lost = 1; break; }
    behind = (ring->put - next + RING) % RING;
    at = next;
    if (n != 8) show_picture(n, now);
  }
  was_behind = (ring->put - at + RING) % RING;
  if (ring->used > RING / 2 && now - got_moved > (build->older && (count.freed || graph30_alone()) ? IDLE_AGAIN_MS : IDLE_MS) && was_behind < RING / 4 && !WaitForSingleObject(ring_lock, 20)) {
    ring->got = ring->put; ring->used = 0;             /* the unit's player does not read: the writer would wait for it, half a second for each picture */
    SetEvent(ring_event);
    ReleaseMutex(ring_lock);
    if (!count.freed++) LOG("[ring] the unit's player does not read any more: the ring is emptied for it");
    got_moved = now;
  }
}

static u32 free_memory(void)                           /* in MB, of the whole unit */
{
  static void (*status)(u32 *);
  u32 m[8] = { sizeof m };
  if (!status) status = dll_function(dll_load("coredll.dll"), "GlobalMemoryStatus");
  if (status) status(m);
  return m[3] >> 20;
}

/* ---- the full size is set as soon as the unit has started the app, as the iPhone connects at about the same time. data\\full-try is there for
 * the first minute of that: if a start finds it, the last one ended badly, and this one leaves the size alone. ---- */
enum { SETTLE_MS = 60000 };
static u32 trying;                                     /* since when; 0: not */
static const wchar_t *kept(wchar_t *w, const wchar_t *name) { wsprintfW(w, L"%s%s", core->data, name); return w; }      /* from several threads: the room is the caller's */
static int there(const wchar_t *name) { wchar_t w[300]; return GetFileAttributesW(kept(w, name)) != 0xFFFFFFFFu; }
static void no_mark(const wchar_t *name) { wchar_t w[300]; DeleteFileW(kept(w, name)); }
static int leave_mark(const wchar_t *name)
{
  wchar_t w[300];
  HANDLE h = CreateFileW(kept(w, name), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (h == INVALID_HANDLE_VALUE) { LOGE("[car] %S cannot be written, error %u", name, GetLastError()); return 0; }
  CloseHandle(h);
  return 1;
}
int has_mark(const wchar_t *name) { return there(name); }
void keep_mark(const wchar_t *name, int on) { if (on) leave_mark(name); else no_mark(name); }

/* the map for the driver display: whether it was on, and whether the unit went down with it (map.c) */
void map_mark(int rate) { keep_mark(L"dim-30", rate == 30); keep_mark(L"dim-60", rate == 60); }
void map_trying(int on) { if (on) leave_mark(L"map-try"); else { no_mark(L"map-try"); no_mark(L"map-try-2"); } }
void map_asking(int on) { static int is; if (is != on) keep_mark(L"key-try", is = on); }
static void map_remembered(void)
{
  if (there(L"key-try")) { LOGE("[map] the last start ended while the iPhone was asked for a whole picture of the map: not asked any more"); no_mark(L"key-try"); leave_mark(L"key-bad"); }
  int rate = there(L"dim-60") ? 60 : there(L"dim-30") ? 30 : 0;
  dim_chip = there(L"map-chip");                       /* up to 0.3.0 the page had a choice, in dim-chip: not read any more */
  if (there(L"soft-try")) { LOGE("[map] the last start ended while the processor's decoder began: the unit's own is used"); no_mark(L"soft-try"); dim_chip = 1; leave_mark(L"map-chip"); }
  if (!rate) return;
  if (there(L"map-try-2") && there(L"map-try")) { LOGE("[map] twice the unit went down while the iPhone connected: it is left off"); map_trying(0); map_mark(0); dim_state = DIM_GIVEN_UP; return; }
  if (there(L"map-try")) { LOG("[map] the unit went down while the iPhone connected"); leave_mark(L"map-try-2"); no_mark(L"map-try"); }
  LOG("[map] it was on, %d a second", rate);
  map_was_on(rate);
}

static void first_size(void)
{
  if (there(L"full-try")) { LOG("[car] the last start ended within a minute, so the size is left alone this time"); no_mark(L"full-try"); return; }
  if (!leave_mark(L"full-try")) return;
  trying = GetTickCount() | 1;                         /* perhaps one ahead of the clock */
  new_size = 1;
}

/* ---- the picture's place on the video plane of a 3.0, which has to be known before the first picture can come: from the page's thread, when the app's
 * place changes, and from ours, when the picture's does ---- */
static lock placing;
static void place_plane(void)
{
  static int x, y, w, h;
  if (!carplay_plane) return;
  lock_in(&placing);
  int to_w = full == PLACE_FULL && carplay_live > 0 && !ending ? carplay_w : 0, to_h = to_w ? carplay_h : 0, to_x = to_w ? carplay_x : 0, to_y = to_w ? carplay_y : 0;
  if (to_x != x || to_y != y || to_w != w || to_h != h) graph30_place(x = to_x, y = to_y, w = to_w, h = to_h);
  lock_out(&placing);
}
static u32 on_screen(void) { return carplay_plane ? video_pictures : screen_drawn; }      /* how many pictures have been: the video plane draws by itself */

/* ---- the thread that does all this ---- */
static void end_live(int how)
{
  LOG("[car] end (%d): %u pictures, %u key pictures, %u kB, the largest %u bytes, emptied %u times; decoded %u, drawn %u", how, count.pictures, count.keys, count.bytes >> 10, count.most, count.freed, video_pictures, on_screen());
  if (gate.hidden) LOG("[ring] the unit's player: %u pictures kept from it, %u times it was faster", gate.hidden, gate.slipped);
  gate.hidden = gate.slipped = 0;
  lent_end(); give_back();
  if (area_was[2]) place_touches(area_was);
  if (carplay_plane) { carplay_w = 0; place_plane(); }      /* before the filters go: an opening one would still put the picture up */
  video_stop();
  carplay_w = 0; memset(&stream_is, 0, sizeof stream_is); memset(&count, 0, sizeof count);
  turn_to(IDLE);
  carplay_live = how;
}

/* how many pictures a second come, are decoded and are drawn, every five seconds: whether the decoder and the screen keep up */
static void speed(u32 now)
{
  static u32 from, came_then, decoded_then, drawn_then;
  static int least;
  int room = video_room();
  u32 t = now - from;
  if (!from || t > 8000 || count.pictures < came_then) { from = now | 1; came_then = count.pictures; decoded_then = video_pictures; drawn_then = on_screen(); least = room; return; }
  if (room < least) least = room;
  if (t < 5000) return;
  LOG("[speed] a second: %u came, %u decoded, %u drawn; the decoder's queue had at least %d places free", (count.pictures - came_then) * 1000 / t, (video_pictures - decoded_then) * 1000 / t, (on_screen() - drawn_then) * 1000 / t, least);
  dim_watch((count.pictures - came_then) * 1000 / t, (video_pictures - decoded_then) * 1000 / t, (on_screen() - drawn_then) * 1000 / t);
  from = now | 1; came_then = count.pictures; decoded_then = video_pictures; drawn_then = on_screen(); least = room;
}

/* OURS and LENT: whether DiPO.exe has noted another word of the menu's; it does so after it has done what belongs to it. The menu's call goes through
 * memory that is open here too: only after a call is there anything to read in DiPO.exe */
static int menu_news(u32 now)
{
  static u32 last_call, called;
  if (calls && calls->data[1] != last_call) { last_call = calls->data[1]; called = now | 1; }
  if (!called) return 0;
  if ((int)(now - called) > 100) called = 0;
  return word(build->status) != (phase == OURS ? said : SAID_CARPLAY);
}

enum { SILENT_MS = 3000, FIRST_PICTURE_MS = 8000, OPENING_MOST_MS = 30000 };      /* pictures come and none is decoded; on a 3.0 longer for the first one, as graph30.c gives a silent decoder up itself; and an opening one is waited for */
static __attribute__((noinline)) void put_back(void)   /* the app ends: the unit gets its own size. noinline: in worker() it would cost each round something */
{
  int size = carplay_size;
  if ((!size && !build->older) || !look()) return;
  if (build->older ? told_ours() : is.told != 0) set_told(0);      /* a 3.0 tells the next one so even if none is there now */
  if (size && is.settings) set_settings(0);
  log_sync();
}

static DWORD worker(void *unused)
{
  u32 looked = 0, listed = 0, changed = 0, since = 0, tries = 0, decoded = 0, decoded_at = 0, given = 0, reported = 0;
  static u32 asked_at;                                 /* static: rarely needed, and the loop is short of registers */
  int ready = 0;
  (void)unused;
  touch_stack(8);
  for (;; Sleep(ready ? 4 : 100)) {
    u32 now = GetTickCount();
    if (trying && (ending || (int)(now - trying) > SETTLE_MS)) { trying = 0; no_mark(L"full-try"); }
    if (ending) {                                      /* the unit's own CarPlay page comes next, perhaps: it needs the unit's size */
      if (ready) put_back();
      map_trying(0); map_asking(0);                    /* an orderly end: the unit did not go down */
      if (phase >= WAITING) end_live(LIVE_NO);
      ending = 2;                                      /* not before: carplay_end() then waits for the decoder, which end_live() stops */
      return 0;
    }
    if (ready && now - listed > 2000) { listed = now; programs(); }
    int go = wanted && full;
    if (go && carplay_plane) go = full == PLACE_FULL;      /* the video plane is only used in full view */
    if (phase && carplay_plane) { video_beat(); place_plane(); }
    int news = phase >= OURS && ready && menu_news(now);
    if (news || now - looked >= (phase || !ready ? 40u : 250u)) {
      looked = now;
      if (carplay_plane) graph30_tidy();
      static u32 searched;
      if (!ready) {
        if (searched && now - searched < 2000) continue;
        searched = now | 1;
        if ((carplay_link < 0 && carplay_link != LINK_RIVAL) || !(dipo_id = programs())) continue;
        if (rival || !alone()) { if (carplay_link != LINK_RIVAL) LOG("[car] another app shows CarPlay in this way already: nothing is changed"); carplay_link = LINK_RIVAL; continue; }
        dipo = open_process(0, 0, dipo_id);
        if (!dipo) dipo = open_process(0x1F0FFF, 0, dipo_id);
        LOG("[car] DiPO.exe is process %x, handle %x, error %u", dipo_id, (u32)dipo, dipo ? 0 : GetLastError());
        carplay_link = dipo ? known() : LINK_CLOSED;
        ready = carplay_link > 0;
        continue;
      }
      if (!look()) {
        LOGE("[car] DiPO.exe has ended");
        map_gone();
        calls = 0; ready = 0; area_was[2] = 0; player_gets = ALL; carplay_link = LINK_NONE; carplay_size = 0;      /* its handle stays open: the other thread may be using it */
        if (phase >= WAITING) { turn_to(WAITING); end_live(LIVE_NO); }      /* there is nobody to give it back to */
        continue;
      }
    }
    if (!ready) continue;
    map_beat(now, (int)is.session);
    static int opened;
    if (!opened && carplay_link == LINK_PHONE) { opened = 1; open_ring(); }
    if (phase < WAITING) {
      if (!go) { if (phase) turn_to(IDLE); if (carplay_live > 0) carplay_live = LIVE_NO; continue; }
      /* An iPhone that is still connecting (3) is not asked yet: its connection then takes the screen anew, and DiPO.exe has the menu switch to its
       * own CarPlay page, which ends this app (seen once in a car). The same after it has connected (4), three of eight times in cars, until its first
       * word has come: see await_word. That it was asked a second after connecting has always been well in cars, so it is not asked before that either.
       * After 5 seconds it is asked all the same. */
      static u32 connecting;
      if (carplay_link != LINK_PHONE) { if (phase) turn_to(IDLE); connecting = 0; if (carplay_live > 0) carplay_live = LIVE_NO; continue; }
      if (is.session != 4) {
        if (!connecting) { connecting = now | 1; LOG("[car] the iPhone is still connecting: it is asked after that"); }
        turn_to(CONNECTING); carplay_live = LIVE_ASKED;
        if ((int)(now - connecting) < 5000) continue;
      } else if (connected) {
        u32 t = now - connected;
        if ((int)t < 1000 || (t < 5000 && !word_came())) { turn_to(CONNECTING); carplay_live = LIVE_ASKED; continue; }
        LOG("[car] connected for %u ms; the iPhone's first word has come: %d", t, word_came());
      }
      connecting = connected = 0;
      LOG("[car] CarPlay is to be shown; size %d", carplay_size);
      tries = 0; changed = now - 1000;
      if (carplay_plane) video_failed = 0;             /* a failure of the last try does not end this one */
      carplay_live = LIVE_ASKED;
      if (!open_ring()) { wanted = 0; end_live(LIVE_NO_RING); continue; }
      turn_to(WAITING);
    }
    if (!go || carplay_link != LINK_PHONE) { LOG("[car] %s", !wanted ? "stopped" : !full ? "not on the screen any more" : "the iPhone is gone"); end_live(LIVE_NO); continue; }

    if (phase == OURS && is.status != said) {          /* the menu shows something else: a call, the camera, a message. It has taken the screen back itself */
      LOG("[car] the menu now says %u, it said %u", is.status, said);
      tries = 0; changed = now;
      if (is_lent()) lend(); else turn_to(WAITING);
      if (carplay_plane) { video_stop(); carplay_w = 0; need_key = 1; carplay_live = LIVE_ASKED; }      /* the picture is away before the camera comes, and new filters are made for it afterwards */
    } else if (phase == LENT && looked == now) {
      lent_look(now);
      if (phase != LENT) { tries = 0; changed = now; }
    }
    if (carplay_lent == 2 && now - lent_over > 3000) carplay_lent = 0;
    int covered = carplay_plane && graph30_covered();  /* the camera, though the menu may say nothing of it: nothing is asked of the phone or the menu meanwhile */
    if (covered) changed = now;
    /* if the menu said "CarPlay" last and this page is there all the same for three seconds, that is out of date */
    if (phase == WAITING && (is.status == SAID_MEDIA || is.status == SAID_OTHER ? now - changed > 500 : is.status == SAID_CARPLAY && full == PLACE_FULL && now - changed > 3000)) {
      if (tries++ >= 3 || !take()) { LOGE("[car] given up after %u tries", tries); int how = tries > 3 ? LIVE_NO_PICTURE : LIVE_NO_ANSWER; wanted = 0; end_live(how); continue; }
      if (phase == WAITING) { tries = 0; looked = 0; changed = GetTickCount(); continue; }      /* a 3.0: the menu spoke meanwhile. That was no try, and its word is looked at first */
      since = decoded_at = asked_at = GetTickCount(); decoded = video_pictures; need_key = 1; lost = 0; given = count.pictures;
      continue;
    }
    if (is.status == SAID_CAMERA || is.status == SAID_CALL) changed = now;      /* half a second after it ends */
    read_ring(now);
    if (phase != OURS) continue;
    if (covered) { since = decoded_at = now; decoded = video_pictures; given = count.pictures; continue; }
    if (carplay_plane && video_opening && now - asked_at < OPENING_MOST_MS) { since = decoded_at = now; given = count.pictures; }
    speed(now);

    if (video_pictures != decoded) { decoded = video_pictures; decoded_at = now; given = count.pictures; carplay_live = LIVE_YES; if (now - since > 20000) tries = 0; }
    if (carplay_w) {
      const u32 a[4] = { (u32)carplay_x, (u32)carplay_y, (u32)carplay_w, (u32)carplay_h };
      if (looked == now) { place_touches(a); if (is.input && !word(is.input + 0x38)) poke_word(is.input + 0x38, 1); }
    }
    if (now - reported > (now - since < 20000 ? 1000u : 10000u)) {
      reported = now;
      LOGD("[ring] %u pictures, %u kB, the largest %u; decoded %u, drawn %u; used %u, %u kept from the unit's player; %u MB free", count.pictures, count.bytes >> 10, count.most, video_pictures, on_screen(), ring->used, gate.hidden, free_memory());
    }
    if (video_failed) { wanted = 0; end_live(LIVE_NO_DECODER); continue; }
    if (is.owner == OWNER_CAR && decoded_at != since && now - since > 1500) { LOG("[car] the phone has given the screen back"); wanted = 0; end_live(LIVE_NO); continue; }
    /* it begins anew where a key picture is needed: the phone sends one only at the start */
    const char *why = lost ? "a piece is missing" : decoded_at != since && !is.stream && is.owner == OWNER_PHONE ? "the stream has ended, though nobody else wants the screen" : decoded_at == since && now - since > 12000 ? "no picture came"
      : carplay_plane && carplay_w && graph30_wants_key() && now - decoded_at > (tries > 1 ? 3000u : 300u) ? "the decoder waits for a whole picture"
      : count.pictures - given > 20 && now - decoded_at > (carplay_plane && decoded_at == since ? FIRST_PICTURE_MS : SILENT_MS) ? "pictures come, but none can be decoded" : 0;
    if (why) {
      LOGE("[car] once more: %s; the last picture came %u ms ago, %u MB free", why, now - came, free_memory());
      if (count.pictures - given > 20 && now - decoded_at > SILENT_MS) video_sorted = 1;      /* perhaps it is that */
      if (carplay_plane) video_stop();                 /* what still waits for the decoder is of the old stream */
      give_back(); changed = now; carplay_w = 0; carplay_live = LIVE_ASKED;
    }
  }
  return 0;
}

/* ---- fingers. DiPO.exe gets all touches itself, keeps the last 60 of them, and passes on those of one finger: which, the menu tells it, by the
 * number of the finger and the time from when it counts. We take both from what it keeps. ---- */
typedef struct { u32 finger, time, down, x, y; } touch;

/* IPILib needs its one IPI_ExternalInterface in the process and does not look whether it is there; without it the program ends at the first tap. */
static int (*finger_call(void))(BYTE, const u32 *, u32)
{
  static u32 room[512];                                /* 0x600 bytes are enough for it */
  HANDLE ipi = dll_load("IPILib.dll");
  void *(*have)(void) = dll_function(ipi, "?GetInstance@IPI_ExternalInterface@@KAPAV1@XZ");
  void (*make)(void *) = dll_function(ipi, "??_FIPI_ExternalInterface@@QAAXXZ");
  int (*name)(BYTE, const u32 *, u32) = dll_function(ipi, "?NotifyTouchEvent@IPI_DiPO@@SA?AW4IPI_RESULT@@EPAKK@Z");
  if (!have || !make || !name) return 0;
  log_sync();
  if (!have()) make(room);
  LOG("[touch] IPILib's object: %x", (u32)have());
  return have() ? name : 0;
}

/* The times are the lowest 16 bits of the unit's clock and begin anew every 65.5 seconds: here they are made whole. Compared as they
 * are, no touch arrives any more after that. */
static u32 whole(u32 time) { u32 now = GetTickCount() + 1000; return now - (u16)(now - time); }
static int apart(u32 a, u32 b) { int d = (int)(a - b); return d < 0 ? -d : d; }

/* A touch is passed on when the page says that it was pressed. The unit does not tell the page of every swipe, so one that begins on the
 * picture is passed on without that; a tap is not, as it may be meant for something of the unit's over the picture. */
static DWORD fingers(void *unused)
{
  static touch t[64];
  int (*name_finger)(BYTE, const u32 *, u32) = 0;
  int done = 0, waits = 0, named = 0, tried = 0, mode = PLACE_NONE;
  u32 before = 0, named_at = 0;
  (void)unused;
  touch_stack(4);
  for (;; Sleep(carplay_live == LIVE_YES ? 8 : 200)) {
    u32 k[4] = { 0 }, thread, now = GetTickCount();
    int n = 0, i, from = -1;
    if (full != mode) { mode = full; done = presses; waits = 0; before = now | 1; }      /* what was touched in the other place is not for this one */
    if (carplay_live == LIVE_YES && !tried++) name_finger = finger_call();
    if (carplay_live != LIVE_YES || !name_finger) { waits = 0; done = presses; continue; }
    if (full != PLACE_FULL) { waits = 0; done = presses; continue; }      /* in the tile a tap is for the page, and a swipe for the unit */
    int pressed = done != presses;
    thread = word(is.input + 8);
    if (thread && peek(thread + 0x100, k, 16) && !k[0]) {
      n = (int)(k[3] - k[2]) / (int)sizeof(touch);
      if (n < 1 || n > 64 || !peek(k[2], t, (u32)n * sizeof(touch))) n = 0;
    }
    if (k[0]) { done = presses; waits = 0; continue; } /* one is being passed on, and all further ones of that number */
    for (i = n - 1; i >= 0 && t[i].finger == t[n - 1].finger && (!before || (int)(whole(t[i].time) - before) > 0); i--) {
      if (t[i].down) from = i; else if (from >= 0) break;      /* the touch before, of the same number */
    }
    if (from >= 0 && (int)(now - whole(t[from].time)) > 1500) from = -1;      /* an old one, that was not for the picture */
    int swipe = 0;
    if (from >= 0 && !pressed && now - named_at > 100) {       /* until then DiPO.exe may still have what was just passed on */
      const touch *f = &t[from];
      for (i = from + 1; i < n; i++) if (t[i].down && apart(t[i].x, f->x) + apart(t[i].y, f->y) > 24) swipe = 1;
      /* what is outside the picture is kept as "up, in its corner": this one came in from there */
      if (from && !f[-1].down && f[-1].x == (u32)carplay_x && f[-1].y == (u32)carplay_y && whole(f->time) - whole(f[-1].time) < 60) swipe = 0;
    }
    if (from < 0 || (!pressed && !swipe)) {
      if (pressed && ++waits > 50) {
        LOGD("[touch] a press that DiPO.exe does not have; %d kept, the last one %u ms ago, clock %u", n, n ? now - whole(t[n - 1].time) : 0, now);
        done = presses; waits = 0;
      }
      continue;
    }
    before = whole(t[n - 1].time); named_at = now; done = presses; waits = 0;
    if (!named++) log_sync();
    /* shortcut: of a touch during which the 16 bits begin anew, what came after that and before this call is left out; matters once in thousands */
    int e = name_finger(1, &t[from].finger, t[from].time);
    LOGD("[touch] finger %u from %u at %u,%u: %d; %d kept%s", t[from].finger, t[from].time, t[from].x, t[from].y, e, n, swipe ? "; a swipe that the page was not told of" : "");
  }
  return 0;
}

void carplay_start(void) { lock_init(&placing); pieces_init(); map_remembered(); first_size(); thread_start("carplay", worker, 0, 128 * 1024, 249); thread_start("fingers", fingers, 0, 0, 249); }
void carplay_resize(void) { new_size = 1; }
void carplay_show(int on) { if (on && carplay_live < 0) carplay_live = LIVE_NO; wanted = on; }
void carplay_on(int place) { full = place; place_plane(); }
void carplay_press(void) { presses++; }
void carplay_end(void)
{
  display_show(0);                                     /* the driver display is the car's again */
  ending = 1;
  place_plane();                                       /* the picture goes at once */
  int most = carplay_plane ? 550 : 100;                /* a 3.0: 11 seconds, as DiPO.exe can take five for a call, twice */
  for (int i = 0; i < most && (ending != 2 || display_state > 0); i++) Sleep(20);
  screen_end();
  video_closed(); map_closed();                        /* not before the car's decoder is free again, and a 3.0's display as it was */
}
