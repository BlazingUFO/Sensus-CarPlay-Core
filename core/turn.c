/* turn.c - see turn.h */
#include "turn.h"

int turn_phase;
void turn_to(int next, const char *why)
{
  static const char *const names[] = { "idle", "connecting", "waiting", "ours", "lent" };
  if (next == turn_phase) return;
  LOG("[car] the screen: %s -> %s; %s", names[turn_phase], names[next], why);
  turn_phase = next;
}
const u8 turn_no = 0;
u32 turn_said;
static int lent_to_car(u32 owner) { return owner >= OWNER_LENT && owner < dipo_at->phone; }


/* An iPhone that has connected tells DiPO.exe who has the screen: the car. Until that has come, nothing may be noted or asked: DiPO.exe would take our
 * note back, and have the menu switch to its own CarPlay page at the phone's next word. DiPO.exe keeps something of each such word at input + 0x40: 0, 1
 * or 2. Only its keys use it, and look for 1 and 2. So a 3 put there while the iPhone connects is gone once its first word has come. */
#define NOT_YET 3u
u32 turn_connected;                                  /* since when; 0: it was when the app started, or it has been asked since */
void turn_await_word(void)                           /* at each look, whether or not the page wants the picture just then */
{
  static int put, before = -1;
  if (dipo.session == 4 && before != 4) turn_connected = before >= 0 ? GetTickCount() | 1 : 0;
  before = (int)dipo.session;
  if (dipo.session != 2 && dipo.session != 3) { if (dipo.session != 4) put = 0; return; }
  if (!put && dipo.input && dipo_at->kind->words) put = dipo_poke_word(dipo.input + 0x40, NOT_YET);
}
int turn_word_came(void) { return !dipo.input || dipo_word(dipo.input + 0x40) != NOT_YET; }

void turn_who_has(void)                              /* what the menu said last, and who has the screen */
{
  dipo.status = dipo_word(dipo_at->status); dipo.owner = dipo.screen ? dipo_word(dipo.screen + 0x1C) : 0;
  if (dipo_at->kind->left_over && turn_phase != OURS) dipo_at->kind->left_over();      /* the screen is not left over from a loan while it is ours: that is the camera, whose word comes in a moment */
}

u32 turn_wait_status(u32 v, u32 from)                       /* a call is only noted down; its one thread for all of this comes to it later. Gives v or NOT_TAKEN_IN, or what the menu said meanwhile, if that is not `from` and nothing else would tell of it */
{
  u32 t = GetTickCount();
  for (; GetTickCount() - t < 3000; Sleep(5)) {
    if (v == SAID_CARPLAY && !dipo_at->kind->wiped && lent_to_car(dipo_word(dipo.screen + 0x1C))) return NOT_TAKEN_IN;      /* the camera or a call was quicker: turn_take() goes on from there */
    u32 now = dipo_word(dipo_at->status);
    if (now == v) { LOG("[car] %u taken in after %u ms", v, GetTickCount() - t); return v; }
    if (dipo_at->kind->wiped && now != from) { LOG("[car] the menu said %u just before our %u", now, v); return now; }
  }
  LOGE("[car] %u is not taken in", v);
  return NOT_TAKEN_IN;
}

int turn_car_takes(void)                                    /* the menu says that something else is on the screen; that is news, as CarPlay is noted as what it said last */
{
  if (!dipo_poke_word(dipo_at->status, SAID_CARPLAY) || !menu_say(SAID_OTHER, 0)) return 0;
  u32 now = turn_wait_status(SAID_OTHER, SAID_CARPLAY);
  if (now == SAID_OTHER && dipo_word(dipo_at->status) == SAID_OTHER) dipo_poke_word(dipo_at->status, turn_said);      /* anything else is the menu's own word, and stays. Not taken in yet: it has to be news still when it is */
  if (now != SAID_OTHER && now != NOT_TAKEN_IN) dipo_at->kind->wiped(SAID_OTHER, now);
  return now == SAID_OTHER;
}


/* While the camera, a call or a dark screen has the screen that was ours, it is lent to the car. If the menu says "CarPlay" at the end, DiPO.exe asks
 * the phone, and when that answers, has the menu switch to its own CarPlay page, which ends this app. Nothing done after that word would be sure to
 * come before the answer. But DiPO.exe passes over a word that it has noted already. So "CarPlay" is noted while the screen is still lent: then only
 * another word gives the screen back, and of "CarPlay" there remains the mark at input + 0x38, which stays. Both can be read at any later time. */
int turn_ours_to_come;                               /* our own "CarPlay" is still on its way to DiPO.exe: the next mark is that one's */
static u32 lent_word;                                  /* what the menu said */
u32 turn_lent_over;
int turn_is_lent(void) { return lent_to_car(dipo.owner); }
void turn_lend(void)
{
  turn_to(LENT, "the car needs it for a while"); lent_word = dipo.status; carplay_lent = 1; turn_ours_to_come = 0;
  if (dipo.input) dipo_poke_word(dipo.input + 0x38, 0);         /* DiPO.exe does the same, but only after it has noted the word: until then the mark is an old one */
  LOG("[car] the screen is lent; \"CarPlay\" is noted meanwhile: %d", dipo_poke_word(dipo_at->status, SAID_CARPLAY));
}

/* As the screen is already noted as the phone's, DiPO.exe asks the phone but does not ask the menu to switch to its own CarPlay page,
 * which would end this one. Then its note of what the menu said is put back, so that the menu's next word counts as news. */
static u8 it_asks;                                     /* 0: the phone has the screen already, and DiPO.exe only gets the touches ready with our word */
static int take_notes(void)                            /* see menu_say(): all that DiPO.exe is to find when it comes to our word */
{
  if (dipo_word(dipo_at->status) != turn_said || dipo_word(dipo.screen + 0x1C) != dipo.owner || menu_unheard(turn_said)) return SAY_NOT;      /* what carplay_look() saw may be 40 ms old, and the camera's word would be lost */
  return dipo_poke_word(dipo.screen + 0x1C, OWNER_PHONE) && dipo_poke_word(dipo_at->ask_kind, 0) && dipo_poke(dipo_at->ask_not, &turn_no, 1) && dipo_poke(dipo_at->ask, &it_asks, 1) ? SAY_DONE : SAY_FAILED;
}
int turn_take(u32 no_after, int back)                /* TAKE_... see car.allow */
{
  turn_said = dipo.status;
  if (!dipo.screen) return TAKE_FAILED;
  u32 had = dipo.owner;
  int may = dipo_at->kind->allow ? dipo_at->kind->allow(no_after, back) : TAKE_DONE;
  if (may != TAKE_DONE && may != TAKE_HAS) return may;
  it_asks = may != TAKE_HAS;
  if (!it_asks) had = OWNER_PHONE;
  LOG(it_asks ? "[car] asking the phone for its screen; the menu said %u" : "[car] the phone has its screen already; the menu said %u", turn_said);
  log_sync();
  int done = menu_say(SAID_CARPLAY, take_notes);
  if (done != SAY_DONE) {
    if (done == SAY_FAILED) dipo_poke(dipo_at->ask, &turn_no, 1);
    if (dipo_word(dipo.screen + 0x1C) == OWNER_PHONE) dipo_poke_word(dipo.screen + 0x1C, had);      /* allow() may have noted it, too */
    return done == SAY_NOT ? TAKE_AGAIN : TAKE_FAILED;
  }
  turn_to(OURS, "the phone has been asked");
  return dipo_at->kind->taken(turn_wait_status(SAID_CARPLAY, turn_said));
}

void turn_give_back(void)
{
  if (turn_phase != OURS) return;
  turn_to(WAITING, "it is given back");
  dipo.status = dipo_word(dipo_at->status); dipo.owner = dipo_word(dipo.screen + 0x1C);
  LOG("[car] giving the screen back; the menu said %u, owner %u", dipo.status, dipo.owner);
  if (dipo.status != turn_said) return;                       /* the menu has done it */
  dipo_poke(dipo_at->ask, &turn_no, 1);                                   /* if it has not asked yet, it must not: the phone's answer would bring up the unit's own CarPlay */
  if (dipo.owner >= dipo_at->phone) turn_car_takes();
}

/* The menu said "CarPlay" at the end of the loan, which was passed over: the car takes the screen, and then the phone is asked as ever */
static int not_on_again(void) { return dipo_word(dipo_at->status) != SAID_CARPLAY || menu_unheard(SAID_CARPLAY) ? SAY_NOT : SAY_DONE; }      /* the camera may be on once more, and our word would wipe that out */
static u32 not_before;                                 /* the menu has just said something else, which DiPO.exe is to note first; 0: no */
static int loan_ends(void)                             /* 0: DiPO.exe could not be told, or the menu has just said something else */
{
  int wipes = dipo_at->kind->wiped != 0;
  int done = menu_say(SAID_OTHER, wipes ? not_on_again : 0);
  if (done == SAY_NOT) not_before = (GetTickCount() + NOTED_MS) | 1;
  if (done != SAY_DONE) return 0;
  u32 now = turn_wait_status(SAID_OTHER, SAID_CARPLAY);
  if (wipes && now != SAID_OTHER && now != NOT_TAKEN_IN) dipo_at->kind->wiped(SAID_OTHER, now);
  return 1;
}

/* The iPhone's connection can end and come back while the camera or a call has the screen (seen in a car by mazzarin, Mjolnir 0.1.30). DiPO.exe notes the car as the owner then, though the camera is still there, and the
 * "CarPlay" at its end would bring up the car's own page, which ends this app. So a loan goes on until the menu says something else, with an iPhone or without: its last word is still in the queue's memory. */
int turn_without_phone;                              /* it was away during the loan: it may be too soon to ask it afterwards */
int turn_loan_stays(void)                            /* LENT, and the iPhone is away: turn_lent_look() finds out when the loan is over. 0: it could not */
{
  if (carplay_ending || menu_word() < 0) return 0;
  if (!turn_without_phone) LOG("[car] the iPhone is gone; the screen stays lent until the menu says something else");
  turn_without_phone = 1;
  return 1;
}

/* LENT, after each carplay_look() */
void turn_lent_look(u32 now)
{
  int marked = dipo.input && dipo_word(dipo.input + 0x38) == 1, w = menu_word();
  if (marked && turn_ours_to_come) { turn_ours_to_come = marked = 0; dipo_poke_word(dipo.input + 0x38, 0); }
  if (turn_is_lent() && dipo.status != SAID_CARPLAY) { turn_lend(); return; }      /* a call during the camera, or the like */
  if (dipo.owner == OWNER_CAR && dipo.status == SAID_CARPLAY && !marked && w >= 0 && w <= SAID_CALL) {      /* another session has begun or ended */
    dipo_poke_word(dipo.screen + 0x1C, dipo.owner = dipo_at->phone - 1); dipo.status = lent_word;
    return;
  }
  if (not_before && (int)(now - not_before) >= 0) not_before = 0;
  static int ended;                                    /* at the last look, too: by now DiPO.exe has come to it */
  int ends = turn_without_phone && !turn_ours_to_come && w > SAID_CALL, over = marked || (ends && ended);      /* without an iPhone DiPO.exe leaves no mark, and one may have come since */
  ended = ends;
  if (turn_is_lent() && (!over || not_before)) { dipo.status = lent_word; return; }
  turn_to(WAITING, "the loan is over");
  carplay_lent = 2; turn_lent_over = now;
  LOG("[car] no longer lent; the menu says %u, owner %u, \"CarPlay\" %d", dipo.status, dipo.owner, marked);
  if (turn_is_lent()) { if (!loan_ends()) { turn_to(LENT, "the car could not be told"); carplay_lent = 1; dipo.status = lent_word; return; } }      /* the menu's "CarPlay" still has to be passed over: at the next look */
  else if (dipo.status == SAID_CARPLAY && !marked) dipo_poke_word(dipo_at->status, SAID_OTHER);      /* our note came just after the menu's word */
  turn_who_has();
}

/* the app ends meanwhile: DiPO.exe is to take in the menu's next word, or the one that it passed over */
void turn_lent_end(void)
{
  if (turn_phase == LENT && dipo_word(dipo_at->status) == SAID_CARPLAY) {
    int marked = dipo.input && dipo_word(dipo.input + 0x38) == 1;
    dipo_poke_word(dipo_at->status, lent_word);
    if (marked) menu_say(SAID_CARPLAY, 0);
  }
  carplay_lent = 0;
}

int turn_news(u32 now) { return menu_spoke(now) && dipo_word(dipo_at->status) != (turn_phase == OURS ? turn_said : SAID_CARPLAY); }
