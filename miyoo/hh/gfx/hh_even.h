/* Even pictures (included by gfx_sdl12.c only; the same file in every game that has it; hh_panel.h does the waiting).
 *
 * A game begins a picture at a retrace, one, two or three after the one before, and holds that well. But each went up as soon
 * as it was drawn, at the next refresh of the panel or the one after as its drawing took 14 ms or 18, and so stayed up for 1, 2
 * or 3 refreshes by turns at an even 30 a second. Now a picture goes up a fixed number of refreshes after the retrace it was
 * begun at, and is up for exactly the step the game made, be that 1, 2 or 3:
 *  - two refreshes after; one, for the shorter delay, where the drawing leaves room (sWait = 120 pictures in a row under 17 ms),
 *    until four take over 19 ms. If that comes within 600 pictures, the next try waits for twice as many, up to 960;
 *  - one at once where the game makes one every refresh (28 of the last 32): two would have the game wait for the panel;
 *  - three where the game itself is at a step of three (24 of the last 32) and two are not enough;
 *  - a picture that misses its refresh goes up at the next one; the one after it is counted from its own retrace, so nothing
 *    carries on. None is ever left out: at 60 a second, where every refresh is taken, one that came late would hold all after
 *    it a refresh back, so the game's clock then goes 17 ms later, half a millisecond a picture (even_due).
 * A game that hands its pictures over at the retrace itself (HH_EVEN 2: Dr. Mario 64) has only the panel's 59.77 Hz against the
 * game's 60 to even out: its pictures go up 14 ms after their retrace, always, where they would take 6 to 23 by turns.
 *
 * LAMBO_PANEL=0: every picture as soon as it is ready. HH_EVEN 0 (GoldenEye): only the count of how long each
 * stayed up, for the log's SHOWN line (hh_gfx.c); it runs either way. */
unsigned hh_shown[4] SAVESTATE_EXCLUDE; /* pictures up for 1, 2, 3, more refreshes */
static uint64_t sPresSlot SAVESTATE_EXCLUDE; /* the host time (ns) the picture handed over is due on the panel; 0 = at once */
extern unsigned long long hh_host_ns(void);

#if HH_EVEN
#include "hh_panel.h"
extern unsigned int hh_vicount;
extern uint64_t hh_vi_host_ns(unsigned v); /* hh_os.c: the host time of a retrace; 0 unpaced */
static int sPresEven SAVESTATE_EXCLUDE = -1;
static uint64_t sUpSlot SAVESTATE_EXCLUDE; /* the present thread's */
static int sBehind SAVESTATE_EXCLUDE;      /* pictures in a row that went up a refresh or more after their own */
#endif

#if HH_EVEN == 1
static unsigned sFrom SAVESTATE_EXCLUDE; /* the retrace the picture was begun at */
static int sBegun SAVESTATE_EXCLUDE;
static int sAfter SAVESTATE_EXCLUDE = 2, sEarly SAVESTATE_EXCLUDE, sGood SAVESTATE_EXCLUDE, sLate SAVESTATE_EXCLUDE;
static int sWait SAVESTATE_EXCLUDE = 120, sSince SAVESTATE_EXCLUDE;
static uint32_t sSlow SAVESTATE_EXCLUDE, sFast SAVESTATE_EXCLUDE; /* the last 32 pictures: a step of three or more, a step of one */

/* hh_gfx.c, the game thread: a picture's drawing begins (the first of its tasks) */
void hh_even_begin(void) {
    static unsigned was SAVESTATE_EXCLUDE;
    if (sBegun && hh_vicount - sFrom < 12) return;
    sFrom = hh_vicount; sBegun = 1;
    sSlow = sSlow << 1 | (sFrom - was >= 3);
    sFast = sFast << 1 | (sFrom - was <= 1);
    was = sFrom;
}
/* the picture is drawn: when it is due */
static uint64_t even_slot(void) {
    static const unsigned over[2] = { 19000000u, 35500000u }, under[2] = { 17000000u, 33500000u };
    const uint64_t now = hh_host_ns(), from = sBegun ? hh_vi_host_ns(sFrom) : 0;
    const int most = __builtin_popcount(sSlow) >= 24 ? 3 : 2;
    sBegun = 0;
    if (!from || now < from || now - from > 200000000u) return 0; /* (unpaced, a load, a state) */
    const uint64_t took = now - from;
    if (sAfter > most) { sAfter = most; sEarly = sGood = sLate = 0; }
    if (sAfter > 1 && __builtin_popcount(sFast) >= 28) { sAfter = 1; sEarly = sGood = sLate = 0; }
    if (sSince < 100000) sSince++;
    if (sAfter < 3 && took > over[sAfter - 1]) {
        sGood = 0;
        if (++sLate >= 4 && sAfter < most && __builtin_popcount(sFast) < 28) { sAfter++; sEarly = sLate = 0; sWait = sSince >= 600 ? 120 : sWait < 480 ? sWait * 2 : 960; }
    } else if (++sGood >= sWait) sLate = 0;
    if (sAfter > 1) {
        if (took > over[sAfter - 2]) sEarly = 0;
        else if (took < under[sAfter - 2] && ++sEarly >= sWait) { sAfter--; sEarly = sGood = sLate = 0; sSince = 0; }
    }
    return hh_vi_host_ns(sFrom + (unsigned)sAfter);
}
#elif HH_EVEN == 2
static uint64_t even_slot(void) {
    const uint64_t now = hh_host_ns(), next = hh_vi_host_ns(hh_vicount + 1), r = 1000000000u / 60u;
    if (!next || next > now + 4 * r || now > next + 4 * r) return 0;
    uint64_t at = next; /* the retrace just passed */
    while (at > now) at -= r;
    while (now - at >= r) at += r;
    return now - at < 4000000u ? at + 14000000u - r / 2 : 0; /* (panel_follow puts the refresh half a one after the slot) */
}
#endif

/* the game thread, handing a picture over */
static void even_due(void) {
#if HH_EVEN
    if (sPresEven < 0) { const char *e = getenv(HH_ENV("PANEL")); sPresEven = !(e && e[0] == '0'); }
    sPresSlot = sPresEven ? even_slot() : 0;
    static int some SAVESTATE_EXCLUDE, left SAVESTATE_EXCLUDE; /* at most 40 half milliseconds (one refresh is 33) in 600 pictures */
    if (++some >= 600) some = left = 0;
    if (sPresSlot && hh_panel_ppm != 0 && __atomic_load_n(&sBehind, __ATOMIC_RELAXED) >= 8 && left < 40) { left++; hh_os_shift_clock(500000); }
    else if (sPresSlot) panel_follow(sPresSlot);
    else hh_panel_ppm = 0; /* the game's clock is not held to the panel's then */
#endif
}
/* the present thread, before the flip and after it */
static void even_wait(uint64_t slot) {
#if HH_EVEN
    sUpSlot = slot;
    if (slot || sPanMode < 0) panel_wait(slot); /* ready early, it goes up at its own refresh */
#else
    (void)slot;
#endif
}
static void even_up(void) {
    static uint64_t was SAVESTATE_EXCLUDE;
    uint64_t t;
#if HH_EVEN
    if (sPresEven > 0) {
        panel_up();
        __atomic_store_n(&sBehind, sUpSlot && sPanUp > sUpSlot + (uint64_t)sPanP ? sBehind + 1 : 0, __ATOMIC_RELAXED);
    }
    else if (sPanSim0) panel_sim_refresh(); /* (tests: the old way on the same panel) */
#endif
    t = hh_host_ns();
    if (was) {
        const unsigned ms = (unsigned)((t - was) / 1000000u);
        hh_shown[ms < 25 ? 0 : ms < 42 ? 1 : ms < 59 ? 2 : 3]++;
    }
    was = t;
}
