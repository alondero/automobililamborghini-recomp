/* hh_boot.c: process start. Maps the N64 RAM, loads the cartridge, starts the platform, plays IPL3 (the first MB of
 * the cartridge at the entry point, the boot variables) and runs the cartridge's own entry point, recompiled, on a boot
 * thread; then hands the CPU to the kernel loop (hh_os.c).
 *
 * Memory: N64 RAM at 0x80000000 and again at 0xA0000000 (hh_xram.h): every address the game uses is a host
 * pointer. */
#define _GNU_SOURCE 1 /* REG_EIP */
#include <ultra64.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <ucontext.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#if defined(__GLIBC__)
#include <execinfo.h>
#endif
#include "hh_os.h"
#include "hh_hw.h"
#include "hh_plat.h"
#include "hh_romscreen.h"
#include "savestate.h"

extern char etext[]; /* end of .text */
#define __executable_end_guess etext[0]
#include "hh_xram.h"
#include "lambo_layout.h"
#include "lambo_guest_data.h"
#define HH_DRAM_BASE HH_RDRAM
#define HH_DRAM_SIZE HH_RDRAM_SIZE

const char *hh_card_setup(void); /* hh_card.c: the handheld's log, knobs and ROM */
void hh_card_allow_rebuild(void), hh_card_rebuild_done(void); /* hh_card.c: <data dir>/rebuild */

/* The N64's DRAM (mapped at a fixed address): everything the recompiled game keeps -- the third range of a save state
 * (kit savestate.c). */
int hh_game_extra_range(char **base, size_t *size)
{
    *base = (char *)(uintptr_t)HH_DRAM_BASE;
    *size = HH_DRAM_SIZE;
    return 1;
}

/* The N64 RAM at 0x80000000 (KSEG0) and the same pages at 0xA0000000 (KSEG1): one memfd mapped twice */
static void hh_map_dram(void)
{
    int fd = -1;
    void *p, *q;
#if defined(__NR_memfd_create) || defined(SYS_memfd_create)
    fd = (int)syscall(SYS_memfd_create, "n64ram", 0);
#endif
    if (fd < 0) {
        char tmpl[] = "/tmp/n64ramXXXXXX";
        fd = mkstemp(tmpl);
        if (fd >= 0) unlink(tmpl);
    }
    if (fd < 0 || ftruncate(fd, HH_DRAM_SIZE) != 0) {
        fprintf(stderr, "FATAL: no memory for the N64 RAM: %s\n", strerror(errno));
        exit(1);
    }
    p = mmap((void *)(uintptr_t)HH_DRAM_BASE, HH_DRAM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);
    q = mmap((void *)(uintptr_t)0xA0000000u, HH_DRAM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);
    if (p != (void *)(uintptr_t)HH_DRAM_BASE || q != (void *)(uintptr_t)0xA0000000u) {
        fprintf(stderr, "FATAL: cannot map N64 RAM at 0x%08x / 0xA0000000: %s\n", HH_DRAM_BASE, strerror(errno));
        exit(1);
    }
    close(fd);
}

/* What IPL3 leaves: the first MB of the cartridge after the header copied to the entry point, and the boot variables
 * at 0x80000300 (TV type NTSC, ROM base, cold reset, 4 MB). */
static void hh_ipl3(void)
{
    u32 n = hh_rom_size - 0x1000u < 0x100000u ? hh_rom_size - 0x1000u : 0x100000u;
    hh_xram_put(LAMBO_ENTRY, hh_rom + LAMBO_BOOT_ROM, n);
    hh_xram_put(LAMBO_GUEST_DATA, lambo_guest_data, sizeof(lambo_guest_data)); /* the constants of guest/ */
    hh_wr32(0x80000300u, 1);           /* osTvType: NTSC */
    hh_wr32(0x80000304u, 0);           /* osRomType */
    hh_wr32(0x80000308u, 0xB0000000u); /* osRomBase */
    hh_wr32(0x8000030Cu, 0);           /* osResetType: cold */
    hh_wr32(0x80000310u, 6102);        /* osCicId */
    hh_wr32(0x80000314u, 0);           /* osVersion */
    hh_wr32(0x80000318u, 0x800000u);   /* osMemSize: 8 MB, as the desktop runtime boots it */
}

/* The cartridge in big-endian (z64) order. A z64 dump is mapped as is; v64 (byte-swapped)
 * and n64 (word-swapped) dumps are read and put in order. */
static void hh_load_rom(const char *path)
{
    int fd = open(path, O_RDONLY);
    struct stat st;
    u8 *p;
    u32 i, n;
    if (fd < 0 || fstat(fd, &st) != 0 || st.st_size < 0x1000) {
        fprintf(stderr, "FATAL: cannot open the ROM %s: %s\n", path, strerror(errno));
        exit(1);
    }
    n = (u32)st.st_size;
    p = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0);
    if (p == MAP_FAILED) {
        fprintf(stderr, "FATAL: cannot map the ROM %s: %s\n", path, strerror(errno));
        exit(1);
    }
    if (p[0] == 0x80 && p[1] == 0x37) {
        hh_rom = p;
    } else if ((p[0] == 0x37 && p[1] == 0x80) || (p[0] == 0x40 && p[1] == 0x12)) {
        u8 *q = malloc(n);
        int v64 = p[0] == 0x37;
        if (q == NULL) {
            fprintf(stderr, "FATAL: out of memory for the ROM\n");
            exit(1);
        }
        for (i = 0; i + 3 < n; i += 4) {
            if (v64) {
                q[i] = p[i + 1]; q[i + 1] = p[i]; q[i + 2] = p[i + 3]; q[i + 3] = p[i + 2];
            } else {
                q[i] = p[i + 3]; q[i + 1] = p[i + 2]; q[i + 2] = p[i + 1]; q[i + 3] = p[i];
            }
        }
        munmap(p, n);
        hh_rom = q;
    } else {
        fprintf(stderr, "FATAL: %s is not an N64 ROM\n", path);
        exit(1);
    }
    close(fd);
    hh_rom_size = n;
    if (memcmp(hh_rom + 0x20, "LAMBORGHINI", 11) != 0 || hh_rom[0x3E] != 'E') {
        fprintf(stderr, "FATAL: %s is not Automobili Lamborghini (USA)\n", path);
        exit(1);
    }
}

/* gdb cannot ptrace under Rosetta: say where it died, for addr2line. */
static void hh_crash_handler(int sig, siginfo_t *si, void *ucv)
{
    ucontext_t *uc = ucv;
    unsigned long pc = 0, lr = 0, sp = 0;
#if defined(__i386__)
    pc = uc->uc_mcontext.gregs[REG_EIP];
    sp = uc->uc_mcontext.gregs[REG_ESP];
#elif defined(__arm__)
    pc = uc->uc_mcontext.arm_pc;
    lr = uc->uc_mcontext.arm_lr;
    sp = uc->uc_mcontext.arm_sp;
#endif
    fprintf(stderr, "CRASH: signal %d at pc %08lx lr %08lx sp %08lx, address %p\n", sig, pc, lr, sp,
            si->si_addr);
#if defined(__i386__) || defined(__arm__)
    /* a call through a bad pointer: the return address is on top of the stack (i386);
     * on ARM the saved lr values further up the frames */
    if (sp > 0x1000ul) {
        int i;
        fprintf(stderr, "CRASH: stack");
        for (i = 0; i < 4; i++)
            fprintf(stderr, " [%08x]", ((u32 *)sp)[i]);
        fprintf(stderr, "\n");
        /* code addresses further up (return addresses of the callers) */
        for (i = 4; i < 256; i++) {
            u32 w = ((u32 *)sp)[i];
            if (w < (u32)(uintptr_t)&__executable_end_guess && w > 0x10000u)
                fprintf(stderr, "CRASH: stack code [%08x] at +%x\n", w, i * 4);
        }
    }
#endif
    hh_os_dump("crash");
#if defined(TARGET_MIYOO)
    { extern void miyoo_clock_restore(void); miyoo_clock_restore(); } /* a crash skips atexit: the clock back first */
#endif
#if defined(__GLIBC__)
    {
        void *bt[48];
        int n = backtrace(bt, 48);
        backtrace_symbols_fd(bt, n, 2);
    }
#endif
    signal(sig, SIG_DFL);
    raise(sig);
}

/* The device backend's fatal handler (gfx_sdl12.c) unpans the panel, then reports here. */
void hh_crash_handler_chain(int sig, siginfo_t *si, void *uc) { hh_crash_handler(sig, si, uc); }

/* With -fstack-protector (debug builds): name the function whose frame was smashed --
 * the unwinder cannot walk a smashed stack. */
void __stack_chk_fail(void)
{
    fprintf(stderr, "CRASH: stack smashed in the function at %p\n", __builtin_return_address(0));
    hh_os_dump("stack smash");
    _exit(134);
}

static void hh_install_crash_handler(void)
{
    static u8 altstack[64 << 10];
    stack_t ss;
    struct sigaction sa;
    int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
    unsigned i;
    ss.ss_sp = altstack;
    ss.ss_size = sizeof(altstack);
    ss.ss_flags = 0;
    sigaltstack(&ss, NULL);
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = hh_crash_handler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    for (i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++)
        sigaction(sigs[i], &sa, NULL);
    /* LAMBO_WATCHDOG=<seconds>: report where the process is after that long (hangs) */
    if (getenv("LAMBO_WATCHDOG") != NULL) {
        sigaction(SIGALRM, &sa, NULL);
        alarm((unsigned)atoi(getenv("LAMBO_WATCHDOG")));
    }
}

int main(int argc, char **argv)
{
    const char *rom = getenv("LAMBO_ROM");
    char path[512];
    (void)argc;
    setvbuf(stdout, NULL, _IOLBF, 0);
    savestate_parse_args(argc, argv); /* --loadStateFile <path>: an resume relaunch (port/kit) */
#ifdef TARGET_HANDHELD
    hh_card_allow_rebuild(); /* the game's own start (not the bench's parent) may redo the first start's job */
    rom = hh_card_setup(); /* the log, debug.cfg, the ROM (hh_card.c); its first-start screen
                            * (hh_romscreen.c) stays up through the tables' fill, below */
#endif
    {
        extern const uint32_t port_build_stamp;
        extern const char port_build_version[], port_build_release[];
        printf("SESSION lambo %s version %s build %08X\n", port_build_release, port_build_version, (unsigned)port_build_stamp);
        fflush(stdout);
    }
    { /* kit k1.6: nice -10 before any thread or child exists, so all inherit it (an OS helper script
       * stole a frame every 2 s); after the card setup so the log has the line and
       * debug.cfg's prio= (LAMBO_PRIO) counts. LAMBO_PRIO=0: off. */
        extern void hh_game_priority(void);
        hh_game_priority();
    }
#if defined(TARGET_MIYOO)
    { /* the Mini's CPU clock (kit miyoo_clock.c): 1500 MHz (Mini) / 1800 MHz (Mini Plus, the user's pick), below Onion's
       * own ceilings, unless debug.cfg's cpuclock= (LAMBO_CPUCLOCK) says otherwise, 0 = leave it; put back at exit
       * (port_request_exit, atexit, the crash handler) */
        extern int miyoo_clock_boost_to(int mhz);
        (void)miyoo_clock_boost_to(-1);
    }
#endif
    hh_install_crash_handler();
    hh_map_dram();
    hh_load_rom(rom ? rom : HH_DEFAULT_ROM);
    hh_romscreen_finish(); /* the first-start screen: "Done", then black; SDL stays up for hh_plat_init */
#ifdef TARGET_HANDHELD
    hh_card_rebuild_done(); /* a rebuild request worked: its file is removed */
#endif
    { extern void hh_lambo_pak_exit(void); atexit(hh_lambo_pak_exit); } /* the Controller Pak image (hh_lambo.c) */
    hh_plat_init();
    savestate_boot_prompt(); /* RESUME GAME / NEW GAME when an auto save is on the card (the screen is up) */
    hh_os_init(getenv("LAMBO_NOPACE") == NULL);
    hh_ipl3();
    { /* the N64's boot: the cartridge's entry point (recompiled) on a boot thread; it clears its bss, sets its own
       * stack and starts the game's threads. The OSThread for it sits in low RAM nothing else uses. */
        extern void hh_os_create_thread(OSThread *t, OSId id, u32 entry, u32 arg, u32 sp, OSPri pri);
        OSThread *bootThread = (OSThread *)(uintptr_t)0x80000100u;
        hh_os_create_thread(bootThread, 99, LAMBO_ENTRY, 0, 0x80000100u, 0x7F);
        osStartThread(bootThread);
    }
    hh_os_run();
}
