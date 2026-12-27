/* Even pictures: each one goes up at its own refresh of the panel (included by gfx_sdl12.c only).
 *
 * Kirby 64, Yoshi's Story and Wave Race 64 waited for a picture's time with nanosleep. On the Miyoo Mini every sleep is
 * rounded up to the 10 ms kernel tick (hh_os.c, HH_SPIN_NS), so the flip came 0 to 10 ms late and often missed its
 * refresh: at a steady 30 fps 41 of 151 pictures stayed 1 or 3 refreshes in place of 2 (the owner's log of 2026-12-24:
 * 20.6 / 111 / 19.5 in 5 s; a simulation with 10 ms ticks: 20.7 / 109.7 / 19.5).
 *
 * Here:
 *  - the wait is for refreshes, FBIO_WAITFORVSYNC (Majora's Mask's hh_pace.c, proven on the same Mini), which wakes on
 *    the panel's interrupt and not on the tick. A driver without it: the period from the flips, the wait a sched_yield loop;
 *  - the game's clock is pulled gently onto the panel's (16.73 ms a refresh on the Mini, 0.4% under 60 Hz), so that a
 *    picture's time falls in the middle between two refreshes: 8 ms of room both ways, and no picture lost every 4 s to
 *    the two clocks sliding past each other. The sound's resampler takes the same 0.4% (hh_panel_ppm, hh_audio_sdl.c).
 *
 * LAMBO_PANEL=0: off, the nanosleep as before. Tests on a host without the panel: LAMBO_SIMPANEL=<Hz>: flips and
 * refresh waits end at a simulated panel's refreshes; LAMBO_SIMTICK=1: the old sleep is rounded to 10 ms as on the Mini. */
#include <fcntl.h>
#include <math.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#ifndef FBIO_WAITFORVSYNC
#define FBIO_WAITFORVSYNC _IOW('F', 0x20, uint32_t)
#endif

extern unsigned long long hh_host_ns(void);
extern void hh_os_shift_clock(long ns); /* hh_os.c: the game's clock later by ns (earlier: negative) */
int hh_panel_ppm SAVESTATE_EXCLUDE;     /* the game's clock against 60 Hz while it follows the panel, millionths */

enum { PANEL_OFF, PANEL_VSYNC, PANEL_TIMED, PANEL_SIM };
static int sPanMode SAVESTATE_EXCLUDE = -1;
static int sPanFd SAVESTATE_EXCLUDE = -1;
static double sPanP SAVESTATE_EXCLUDE = 16733000.0; /* ns, the refresh */
static int sPanKnown SAVESTATE_EXCLUDE;             /* the period is measured */
static uint64_t sPanUp SAVESTATE_EXCLUDE;           /* the refresh the last picture went up at (the present thread's) */
static uint64_t sPanUpPub SAVESTATE_EXCLUDE;        /* the same and the period, for the game thread */
static uint32_t sPanPPub SAVESTATE_EXCLUDE;
static uint64_t sPanSim0 SAVESTATE_EXCLUDE;
static double sPanSimP SAVESTATE_EXCLUDE;
static int sPanSimTick SAVESTATE_EXCLUDE, sPanSimOn SAVESTATE_EXCLUDE; /* SimOn: a picture with a time (an unpaced run goes at speed) */
static int sPanSeen SAVESTATE_EXCLUDE, sPanOdd SAVESTATE_EXCLUDE; /* flips checked against the grid, and those off it */

static void panel_yield_until(uint64_t t)
{
    uint64_t now;
    while ((now = hh_host_ns()) < t) {
        if (sPanSim0) { struct timespec ts = { 0, (long)(t - now < 1000000u ? t - now : 1000000u) }; nanosleep(&ts, NULL); }
        else if (t - now > 12000000u) { struct timespec ts = { 0, (long)(t - now - 12000000u) }; nanosleep(&ts, NULL); }
        else sched_yield();
    }
}
static void panel_sim_refresh(void)
{
    const uint64_t now = hh_host_ns();
    panel_yield_until(sPanSim0 + (uint64_t)((floor((double)(now - sPanSim0) / sPanSimP) + 1.0) * sPanSimP));
}
/* the old wait; SIMTICK: as the Mini's kernel does it */
static void panel_old_sleep(uint64_t ns)
{
    struct timespec ts = { (time_t)(ns / 1000000000u), (long)(ns % 1000000000u) };
    if (sPanSimTick) {
        const uint64_t due = hh_host_ns() + ns, at = (due / 10000000u + 1u) * 10000000u;
        const uint64_t w = at - hh_host_ns();
        ts.tv_sec = (time_t)(w / 1000000000u); ts.tv_nsec = (long)(w % 1000000000u);
    }
    nanosleep(&ts, NULL);
}

/* the present thread, before its first flip */
static void panel_init(void)
{
    const char *e = getenv(HH_ENV("PANEL")), *s = getenv(HH_ENV("SIMPANEL")), *k = getenv(HH_ENV("SIMTICK"));
    const int on = !(e && e[0] == '0');
    sPanSimTick = k && k[0] == '1';
    if (s && atof(s) > 1.0) { sPanSimP = 1e9 / atof(s); sPanSim0 = hh_host_ns(); }
    if (!on) { sPanMode = PANEL_OFF; port_log_always("panel: off, pictures wait with a sleep\n"); return; }
    if (sPanSim0 && e && e[0] == 't') { sPanMode = PANEL_TIMED; return; } /* PANEL=t (tests): a panel without a refresh wait */
    if (sPanSim0) { sPanP = sPanSimP; sPanKnown = 1; sPanMode = PANEL_SIM; port_log_always("panel: simulated, %.3f ms\n", sPanP / 1e6); return; }
    sPanMode = PANEL_TIMED;
    sPanFd = open("/dev/fb0", O_RDWR);
    if (sPanFd >= 0) {
        /* nine waits: one refresh each on a panel of 50 to 70 Hz. One of them may miss a refresh or two (the game is
         * starting): Majora's Mask's check asked for three good ones in a row and gave up for the session after one miss */
        uint32_t arg = 0; uint64_t t, was = 0; double sum = 0; int good = 0, i;
        for (i = 0; i < 10 && ioctl(sPanFd, FBIO_WAITFORVSYNC, &arg) == 0; i++) {
            t = hh_host_ns();
            if (was && t - was > 14000000u && t - was < 20000000u) { sum += (double)(t - was); good++; }
            was = t;
        }
        if (good >= 6) { sPanP = sum / good; sPanKnown = 1; sPanMode = PANEL_VSYNC; }
        port_log_always("panel: %s, %d of %d waits good, refresh %.3f ms\n", good >= 6 ? "waits for the refresh" : "no refresh wait, timed from the flips",
                        good, i > 0 ? i - 1 : 0, good ? sum / good / 1e6 : 0.0);
        if (good < 6) { close(sPanFd); sPanFd = -1; }
    } else port_log_always("panel: no /dev/fb0, timed from the flips\n");
}

/* the present thread, before the flip: until the refresh before the first one after slot (host ns; 0: at once). The flip
 * itself waits for the next refresh. */
static void panel_wait(uint64_t slot)
{
    uint64_t now;
    double n, room;
    int woke = 0;
    if (sPanMode < 0) panel_init();
    sPanSimOn = sPanSim0 && slot;
    now = hh_host_ns();
    if (!slot || slot <= now || slot - now > 100000000u) return;
    if (sPanMode == PANEL_OFF) { panel_old_sleep(slot - now); return; }
    if (!sPanKnown || !sPanUp || slot < sPanUp || slot - sPanUp > 1000000000u) { panel_yield_until(slot); return; }
    n = ceil((double)(slot - sPanUp) / sPanP); /* the picture's refresh, counted from the last picture's */
    if (sPanMode == PANEL_TIMED) { panel_yield_until(sPanUp + (uint64_t)((n - 0.5) * sPanP)); return; }
    while (n > 1.0) {
        /* a wait that has just returned stands on a refresh or, woken late, after it */
        room = (n - 1.0) * sPanP - (double)(int64_t)(hh_host_ns() - sPanUp);
        if (room <= (woke ? sPanP / 4 : 0.0)) return;
        if (sPanMode == PANEL_SIM) panel_sim_refresh();
        else { uint32_t arg = 0; if (ioctl(sPanFd, FBIO_WAITFORVSYNC, &arg) != 0) { sPanMode = PANEL_TIMED; return; } }
        if (++woke > 8) return;
    }
}

/* the present thread, after the flip: when the picture went up, and the period */
static void panel_up(void)
{
    uint64_t t;
    if (sPanSimOn) panel_sim_refresh(); /* (PANEL=0 too: the old way on the same panel) */
    t = hh_host_ns();
    if (sPanUp && t - sPanUp < 150000000u && sPanMode != PANEL_SIM) {
        const double dt = (double)(t - sPanUp), n = floor(dt / sPanP + 0.5), p = n >= 1.0 ? dt / n : 0.0;
        const int near_ = n >= 1.0 && fabs(dt - n * sPanP) < 1500000.0;
        if (near_ && p > 14000000.0 && p < 20000000.0) sPanP += (p - sPanP) / (sPanSeen < 64 ? 8.0 : 64.0);
        sPanSeen++; if (!near_) sPanOdd++;
        if (sPanMode == PANEL_TIMED && !sPanKnown && sPanSeen >= 64 && sPanOdd < 16) { sPanKnown = 1; port_log_always("panel: refresh %.3f ms by the flips\n", sPanP / 1e6); }
        if (sPanSeen >= 256) {
            if (sPanOdd > 128 && sPanMode != PANEL_OFF) { /* the flips do not come up on this grid: no grid, each picture at its time */
                port_log_always("panel: %d of %d flips off the refresh, not followed\n", sPanOdd, sPanSeen);
                sPanMode = PANEL_TIMED; sPanKnown = 0; sPanP = 16733000.0;
            }
            sPanSeen = 64; sPanOdd = 0;
        }
    }
    /* A thread wakes late by 0 to a few ms, never early: the refresh itself is where the earliest ones point. So the grid
     * goes back at once to a flip ahead of it, and forward only by a 32nd of the way (the clocks' own drift). */
    if (sPanUp && sPanKnown && t - sPanUp < 1000000000u) {
        const uint64_t g = sPanUp + (uint64_t)(floor((double)(t - sPanUp) / sPanP + 0.25) * sPanP);
        const int64_t late = (int64_t)(t - g);
        t = late <= 0 ? t : g + (uint64_t)late / 32u;
    }
    sPanUp = t;
    __atomic_store_n(&sPanPPub, sPanKnown && sPanMode > PANEL_OFF ? (uint32_t)sPanP : 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&sPanUpPub, t, __ATOMIC_RELEASE);
}

/* the game thread, handing a picture over: the game's clock an eighth of the way (half a millisecond at most) to where the
 * picture's time falls midway between two refreshes */
static void panel_follow(uint64_t slot)
{
    const uint64_t up = __atomic_load_n(&sPanUpPub, __ATOMIC_ACQUIRE);
    const double p = (double)__atomic_load_n(&sPanPPub, __ATOMIC_RELAXED);
    double e;
    if (p <= 0.0 || fabs(p - 16666667.0) > 300000.0) { hh_panel_ppm = 0; return; } /* not a 60 Hz panel: the game keeps its speed */
    hh_panel_ppm = (int)((16666667.0 / p - 1.0) * 1e6);
    if (!slot || !up || slot < up || slot - up > 1000000000u) return;
    e = (fmod((double)(slot - up), p) - p / 2) / 8;
    if (e > 500000.0) e = 500000.0;
    if (e < -500000.0) e = -500000.0;
    hh_os_shift_clock((long)-e);
}
