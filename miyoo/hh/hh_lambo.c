/* hh_lambo.c: what the shared runtime asks of the game: no static texture region (every texture is in N64 RAM), the
 * stage number for the log lines, test switches. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* gfx_pc.c's static-texel test: empty ranges (no texture lives in the executable) */
char _ftext[1], _fbss[1], __assets_start[1], __assets_end[1];

/* the "stage" in PERF/STALL/HITCH lines (the BK port's map): none yet */
int32_t hh_bk_map(void) { return 0; }
void hh_heap_check(void) {}

/* a test switch read once per name (cached by the literal's address) */
int hh_dbg_env(const char *name)
{
    static const char *names[16];
    static signed char vals[16];
    int i;
    for (i = 0; i < 16 && names[i]; i++)
        if (names[i] == name) return vals[i];
    {
        const char *e = getenv(name);
        int v = e && e[0] && e[0] != '0';
        if (i < 16) { names[i] = name; vals[i] = (signed char)v; }
        return v;
    }
}

/* ------------------------------------------------------------------------------------------------------------------
 * Automobili Lamborghini's own hardware paths. The game never calls osContInit or osPfs*: it stages raw Joybus frames
 * and hands them to its SI routine (0x8007EB80, func_8007F780), and it reads libultra's private VI contexts. These
 * are the same bridges the desktop port has in src/libultra_stubs.c, src/lambo_vi.cpp and src/lambo_main_loop_idle.cpp,
 * on this runtime's memory layout (hh_xram.h). */
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "recomp.h"
#include "lambo_hle.h"
#include "hh_xram.h"
#include "savestate.h"

extern uint16_t hh_pad_buttons;
extern int8_t hh_pad_stick_x, hh_pad_stick_y;
void hh_input_poll(void);
void hh_os_post_event(uint32_t e);
void hhSpinWait(void);
void osViSwapBuffer(void *fb);
void osViBlack(uint8_t on);
const char *hh_plat_save_dir(void);

#define A0 ((uint32_t)ctx->r4)
#define A1 ((uint32_t)ctx->r5)
#define RET(v) (ctx->r2 = (gpr)(int64_t)(int32_t)(v))

/* ---- Controller Pak: a 32 KB image in <save dir>/mempak.mpk ---------------------------------------------------- */
#define PAK_SIZE 0x8000u
#define PAK_BLOCK 32
static uint8_t sPak[PAK_SIZE] SAVESTATE_EXCLUDE; /* the player's saves: a state load never rolls them back */
static int sPakLoaded SAVESTATE_EXCLUDE, sPakDirty SAVESTATE_EXCLUDE;
static unsigned sPakDirtyVi SAVESTATE_EXCLUDE;
extern unsigned int hh_vicount;

/* A fresh pak as the game's osPfsInitPak expects it: ID areas on pages 1, 3, 4 and 6 with their checksums, and two
 * inode tables whose checksum covers the low bytes of slots 5 to 127. The game does not format a blank pak itself. */
static void pak_format(void)
{
    static const uint8_t id_areas[4] = { 1, 3, 4, 6 };
    static const uint8_t serial[8] = { 0x00, 0x05, 0xA1, 0xB0, 0x05, 0x07, 0xC3, 0x39 };
    int a, h, page, slot;
    memset(sPak, 0, sizeof(sPak));
    for (a = 0; a < 4; a++) {
        uint8_t *p = sPak + id_areas[a] * 0x20u;
        uint16_t sum = 0, inv = 0;
        p[0x01] = 0x2A;
        memcpy(p + 0x04, serial, sizeof(serial));
        p[0x19] = 0x01; /* device id */
        p[0x1A] = 0x01; /* one bank */
        for (h = 0; h < 14; h++) {
            const uint16_t d = (uint16_t)(p[h * 2] << 8 | p[h * 2 + 1]);
            sum = (uint16_t)(sum + d);
            inv = (uint16_t)(inv + (uint16_t)~d);
        }
        p[0x1C] = (uint8_t)(sum >> 8); p[0x1D] = (uint8_t)sum;
        p[0x1E] = (uint8_t)(inv >> 8); p[0x1F] = (uint8_t)inv;
    }
    for (page = 1; page <= 2; page++) {
        uint32_t sum = 0;
        for (slot = 0; slot < 128; slot++)
            sPak[0x100 * page + slot * 2 + 1] = 0x03;
        for (slot = 5; slot < 128; slot++)
            sum += sPak[0x100 * page + slot * 2 + 1];
        sPak[0x100 * page + 1] = (uint8_t)sum;
    }
}

static void pak_path(char *out, size_t n, const char *suffix)
{
    snprintf(out, n, "%s/mempak.mpk%s", hh_plat_save_dir(), suffix);
}

static int pak_read(const char *path)
{
    FILE *f = fopen(path, "rb");
    size_t n;
    if (f == NULL)
        return 0;
    n = fread(sPak, 1, sizeof(sPak), f);
    fclose(f);
    return n == sizeof(sPak);
}

static void pak_load(void)
{
    char path[640], tmp[640];
    if (sPakLoaded)
        return;
    sPakLoaded = 1;
    pak_path(path, sizeof(path), "");
    pak_path(tmp, sizeof(tmp), ".tmp");
    if (pak_read(path))
        return;
    if (pak_read(tmp)) { /* a power cut between the two steps of a rename on vfat */
        rename(tmp, path);
        return;
    }
    pak_format();
}

/* The whole image to a temporary file, synced, then renamed over the old one and the folder synced: a power cut
 * leaves the old save or the new one, never a torn file. */
static void pak_flush(void)
{
    char path[640], tmp[640], dir[640], *slash;
    int fd, ok;
    pak_path(path, sizeof(path), "");
    pak_path(tmp, sizeof(tmp), ".tmp");
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        fprintf(stderr, "[pak] cannot write %s: %s\n", tmp, strerror(errno));
        return;
    }
    ok = write(fd, sPak, sizeof(sPak)) == (ssize_t)sizeof(sPak) && fsync(fd) == 0;
    if (ok)
        ok = rename(tmp, path) == 0 && fsync(fd) == 0;
    close(fd);
    if (!ok) {
        fprintf(stderr, "[pak] saving %s failed: %s\n", path, strerror(errno));
        return;
    }
    snprintf(dir, sizeof(dir), "%s", path);
    if ((slash = strrchr(dir, '/')) != NULL) {
        *slash = 0;
        if ((fd = open(dir, O_RDONLY)) >= 0) {
            fsync(fd);
            close(fd);
        }
    }
    sPakDirty = 0;
}

/* A save is a burst of 32-byte block writes: the file is written once the burst has been quiet for half a second. */
#define PAK_QUIET_VI 30
static void pak_tick(void)
{
    if (sPakDirty && hh_vicount - sPakDirtyVi >= PAK_QUIET_VI)
        pak_flush();
}
void hh_lambo_pak_exit(void)
{
    if (sPakDirty)
        pak_flush();
}

/* ---- Joybus ---------------------------------------------------------------------------------------------------- */
static uint8_t joybus_data_crc(uint32_t addr)
{
    uint8_t crc = 0;
    int i, b;
    for (i = 0; i <= 32; i++)
        for (b = 7; b >= 0; b--) {
            const uint8_t x = (crc & 0x80) ? 0x85 : 0;
            crc = (uint8_t)(crc << 1);
            if (i < 32 && (hh_rd8(addr + i) & (1u << b)))
                crc |= 1;
            crc ^= x;
        }
    return crc;
}

/* Answer a 64-byte PIF command buffer in place, as the PIF does: 0x00 skips a channel, 0xFF pads, 0xFE ends, 0xFD
 * resets a channel, anything else is [tx][rx][command and arguments][response]. Port 1 holds a standard controller
 * with a Controller Pak; ports 2 to 4 hold controllers with nothing in them and no input. */
static void joybus_answer(uint32_t buf)
{
    int pos = 0, channel = 0;
    pak_load();
    while (pos < 0x40) {
        const unsigned t = hh_rd8(buf + pos);
        int tx, rx, k;
        unsigned cmd;
        uint32_t resp;
        if (t == 0xFE)
            break;
        if (t == 0xFF) { pos++; continue; }
        if (t == 0x00 || t == 0xFD) { pos++; channel++; continue; }
        tx = (int)(t & 0x3F);
        rx = (int)(hh_rd8(buf + pos + 1) & 0x3F);
        if (pos + 2 + tx + rx > 0x40)
            break;
        cmd = hh_rd8(buf + pos + 2);
        hh_wr8(buf + pos + 1, (uint8_t)rx); /* clear stale error bits */
        resp = buf + pos + 2 + tx;
        if (channel >= 4) {
            hh_wr8(buf + pos + 1, (uint8_t)(rx | 0x80));
        } else switch (cmd) {
        case 0x00: case 0xFF: /* status / reset */
            if (rx > 0) hh_wr8(resp, 0x05);
            if (rx > 1) hh_wr8(resp + 1, 0x00);
            if (rx > 2) hh_wr8(resp + 2, channel == 0 ? 0x01 : 0x00); /* bit 0: a pak is present */
            break;
        case 0x01: /* read: buttons high, low, stick x, y */
            if (rx > 0) hh_wr8(resp, channel == 0 ? (uint8_t)(hh_pad_buttons >> 8) : 0);
            if (rx > 1) hh_wr8(resp + 1, channel == 0 ? (uint8_t)hh_pad_buttons : 0);
            if (rx > 2) hh_wr8(resp + 2, channel == 0 ? (uint8_t)hh_pad_stick_x : 0);
            if (rx > 3) hh_wr8(resp + 3, channel == 0 ? (uint8_t)hh_pad_stick_y : 0);
            break;
        case 0x02: /* pak read: 32 bytes and their CRC */
            if (channel == 0 && rx == 33) {
                const unsigned addr = (hh_rd8(buf + pos + 3) << 8 | hh_rd8(buf + pos + 4)) & 0xFFE0u;
                for (k = 0; k < PAK_BLOCK; k++)
                    hh_wr8(resp + k, addr >= 0x8000u ? 0 : sPak[(addr + k) & 0x7FFFu]);
                if (addr >= 0x8000u)
                    hh_wr8(resp + 31, 0x80); /* the bank register's echo */
                hh_wr8(resp + 32, joybus_data_crc(resp));
            } else { /* an empty socket answers zeroes and an inverted CRC */
                for (k = 0; k + 1 < rx; k++)
                    hh_wr8(resp + k, 0);
                if (rx > 0)
                    hh_wr8(resp + rx - 1, 0xFF);
            }
            break;
        case 0x03: { /* pak write: two address bytes, 32 bytes; the answer is their CRC */
            const uint32_t data = buf + pos + 5;
            const uint8_t crc = tx >= 3 ? joybus_data_crc(data) : 0;
            if (channel == 0 && tx >= 3) {
                const unsigned addr = (hh_rd8(buf + pos + 3) << 8 | hh_rd8(buf + pos + 4)) & 0xFFE0u;
                if (addr < 0x8000u) {
                    for (k = 0; k < PAK_BLOCK; k++)
                        sPak[addr + k] = hh_rd8(data + k);
                    sPakDirty = 1;
                    sPakDirtyVi = hh_vicount;
                }
                if (rx > 0) hh_wr8(resp, crc);
            } else if (rx > 0 && tx >= 3) {
                hh_wr8(resp, (uint8_t)(crc ^ 0xFF));
            }
            break;
        }
        default:
            hh_wr8(buf + pos + 1, (uint8_t)(rx | 0x80));
            break;
        }
        pos += 2 + tx + rx;
        channel++;
    }
}

/* The game's SI routine (a1 = the PIF buffer). The SI event completes at once. The controller-probe routine that
 * sets the mode, the count and the menu buffer's read frames is not recompiled (it touches SI registers), so they
 * are staged here on every call, as on desktop. */
void func_8007F780(uint8_t *rdram, recomp_context *ctx)
{
    const uint32_t buf = A1;
    int c;
    hh_input_poll();
    hh_wr32(0x80110F08u, 0);   /* the accessory in port 1 is a Controller Pak, not a Rumble Pak */
    hh_wr8(0x8011C680u, 0x01); /* mode */
    hh_wr8(0x8011C681u, 0x04); /* controllers */
    for (c = 0; c < 4; c++) {
        const uint32_t s = 0x8011C640u + (uint32_t)c * 8;
        hh_wr32(s, 0xFF010401u);
        hh_wr32(s + 4, 0);
    }
    joybus_answer(buf);
    hh_os_post_event(5 /* OS_EVENT_SI */);
    RET(0);
}

/* ---- rumble: the Mini has no motor. The request wrappers keep the game's own flags as the ROM bodies do. -------- */
void func_8006A7A0(uint8_t *rdram, recomp_context *ctx)
{
    const uint32_t ch = A0;
    if (ch < 4) hh_wr32(0x80110F18u + ch * 4, 1);
    RET(0);
}
void func_8006A82C(uint8_t *rdram, recomp_context *ctx)
{
    const uint32_t ch = A0;
    if (ch < 4) hh_wr32(0x80110F18u + ch * 4, 0);
    RET(0);
}
void func_8006A8B4(uint8_t *rdram, recomp_context *ctx)
{
    const uint32_t ch = A0;
    uint32_t intensity = A1;
    if (intensity >= 0x51u) intensity = 0x50u;
    ctx->r5 = intensity;
    if (ch < 4) hh_wr32(0x80110F28u + ch * 4, intensity);
}

/* The per-frame motor engine (0x80069D10), as the ROM runs it but without its Rumble Pak-present gate (port 1 holds a
 * Controller Pak). It points the SI event at its own queue while it works and back at the controller queue when it
 * is done: the pad is only read while that last registration stands, so the calls stay even with no motor. */
void func_8007AF60(uint8_t *rdram, recomp_context *ctx); /* the ROM's osMotorInit, recompiled */
void func_8006A910(uint8_t *rdram, recomp_context *ctx)
{
    uint32_t ch;
    ctx->r4 = 5;
    ctx->r5 = (gpr)(int32_t)0x80112658u;
    ctx->r6 = (gpr)(int32_t)hh_rd32(0x80112670u);
    hle_osSetEventMesg(rdram, ctx);
    for (ch = 0; ch < 4; ch++) {
        const uint32_t request = 0x80110F28u + ch * 4, active = 0x80110F18u + ch * 4, accum = 0x80110F38u + ch * 4;
        const uint32_t req = hh_rd32(request), motor = hh_rd32(active);
        if (req == 0)
            continue;
        if (req >= 0x47u) {
            if (!motor) { ctx->r4 = ch; func_8006A7A0(rdram, ctx); }
        } else if (req < 6u) {
            ctx->r4 = (gpr)(int32_t)hh_rd32(0x80110D60u);
            ctx->r5 = (gpr)(int32_t)(0x80110D68u + ch * 104u);
            ctx->r6 = ch;
            func_8007AF60(rdram, ctx);
            ctx->r4 = ch;
            func_8006A82C(rdram, ctx);
            hh_wr32(request, 0);
        } else {
            const uint32_t acc = hh_rd32(accum);
            if (acc >= 0x100u) {
                hh_wr32(accum, acc - 0x100u);
                if (!motor) { ctx->r4 = ch; func_8006A7A0(rdram, ctx); }
            } else {
                hh_wr32(accum, acc + ((req * req * req) >> 9) + 4u);
                if (motor) { ctx->r4 = ch; func_8006A82C(rdram, ctx); }
            }
        }
    }
    ctx->r4 = 5;
    ctx->r5 = (gpr)(int32_t)0x80098278u;
    ctx->r6 = 0x10E1;
    hle_osSetEventMesg(rdram, ctx);
}
void func_8007AC78(uint8_t *rdram, recomp_context *ctx) { RET(0); }
void func_8007AB10(uint8_t *rdram, recomp_context *ctx) { RET(0); }

/* ---- audio ----------------------------------------------------------------------------------------------------- */
/* alSynAddPlayer (0x8007F3F0): the ROM body, except that the new client's first dispatch waits four audio frames.
 * The SFX player's constructor links its handler before it primes its first event; with cooperative threads the
 * handler could otherwise run in between. */
void func_8007FFF0(uint8_t *rdram, recomp_context *ctx)
{
    const uint32_t synth = A0, client = A1;
    const int32_t cur = (int32_t)hh_rd32(synth + 0x20), rate = (int32_t)hh_rd32(synth + 0x44);
    int32_t defer = (int32_t)(((int64_t)rate * 64000) / 1000000);
    if (defer <= 0) defer = 4096;
    hh_wr32(client + 0x10, (uint32_t)(cur + defer));
    hh_wr32(client, hh_rd32(synth));
    hh_wr32(synth, client);
}

/* The sound player's state (0x80078B20), polled in a busy loop at boot: wait for the next event first, so the audio
 * thread that changes it can run. */
void func_80079720(uint8_t *rdram, recomp_context *ctx)
{
    hhSpinWait();
    RET(hh_rd32(A0 + 0x2C));
}

/* ---- the boot thread's main loop and the video interface ------------------------------------------------------- */
#define LAMBO_RETRACE_Q    0x80098788u
#define LAMBO_CONTROLLER_Q 0x80098240u
void hh_lambo_main_loop_idle(void)
{
    if ((int32_t)hh_rd32(LAMBO_RETRACE_Q + 8) > 0 || (int32_t)hh_rd32(LAMBO_CONTROLLER_Q + 8) > 0)
        return;
    hhSpinWait();
}

static int in_ram(uint32_t a, uint32_t size) { return a >= 0x80000000u && a <= 0x80800000u - size && (a & 3) == 0; }

/* Each retrace: __osViNext becomes __osViCurr, as __osViSwapContext does. The game's scheduler holds the next frame
 * until both name the same frame buffer. */
extern int gfx_vi_gamma; /* gfx_soft.c: the presenters gamma correct the frame */
void hh_lambo_vi_retrace(void)
{
    const uint32_t curr = hh_rd32(0x8008D1A0u), next = hh_rd32(0x8008D1A4u);
    uint32_t off, fb;
    pak_tick();
    { /* LAMBO_WATCH=<hex address> (tests): log each retrace at which that word of N64 RAM changed */
        static uint32_t addr = 1, last;
        if (addr == 1) { const char *e = getenv("LAMBO_WATCH"); addr = e ? (uint32_t)strtoul(e, NULL, 16) : 0; }
        if (addr != 0 && hh_rd32(addr) != last) {
            last = hh_rd32(addr);
            fprintf(stderr, "[watch] vi %u: %08X = %08X %08X\n", hh_vicount, (unsigned)addr, (unsigned)last, (unsigned)hh_rd32(addr + 4));
        }
    }
    if (!in_ram(curr, 0x30) || !in_ram(next, 0x30))
        return;
    for (off = 0; off < 0x30; off += 4)
        hh_wr32(curr + off, hh_rd32(next + off));
    fb = hh_rd32(next + 4);
    if (in_ram(fb, 4))
        osViSwapBuffer((void *)(uintptr_t)fb);
    osViBlack((hh_rd16(next) & 0x20) != 0);
    gfx_vi_gamma = (hh_rd32(next + 0x0C) & 0x8u) != 0; /* OSViContext.control, VI_CTRL_GAMMA_ON */
}
