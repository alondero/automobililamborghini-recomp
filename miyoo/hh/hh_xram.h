/* hh_xram.h: N64 RAM as the static recompiler keeps it at 0x80000000 (and the same pages at 0xA0000000), each
 * 32-bit word in host order: the N64's halfword at addr sits at host address addr ^ 2, its byte at addr ^ 3. A
 * physical address (below 0x20000000) is the KSEG0 one. */
#ifndef HH_XRAM_H
#define HH_XRAM_H
#include <stdint.h>
#include <string.h>

#define HH_RDRAM 0x80000000u
/* The game is told of 8 MB. Above them are the constants of the guest sources (guest/patches.ld) and the enlarged race
 * field they use (docs/race-fields.md): its tables at 0x80900000 and 64 car records at 0x80910000. */
#define HH_RDRAM_SIZE 0x00924000u

static inline uintptr_t hh_xa(uint32_t a) { return (uintptr_t)(a < 0x20000000u ? (a | 0x80000000u) : a); }
static inline uint32_t hh_rd32(uint32_t a) { return *(volatile uint32_t *)hh_xa(a); }
static inline void hh_wr32(uint32_t a, uint32_t v) { *(volatile uint32_t *)hh_xa(a) = v; }
static inline uint16_t hh_rd16(uint32_t a) { return *(volatile uint16_t *)hh_xa(a ^ 2); }
static inline void hh_wr16(uint32_t a, uint16_t v) { *(volatile uint16_t *)hh_xa(a ^ 2) = v; }
static inline uint8_t hh_rd8(uint32_t a) { return *(volatile uint8_t *)hh_xa(a ^ 3); }
static inline void hh_wr8(uint32_t a, uint8_t v) { *(volatile uint8_t *)hh_xa(a ^ 3) = v; }

/* n bytes in N64 (big-endian) order from host memory into N64 RAM, and back */
static inline void hh_xram_put(uint32_t a, const void *src, uint32_t n)
{
    const uint8_t *s = (const uint8_t *)src;
    while (n && (a & 3)) { hh_wr8(a++, *s++); n--; }
    while (n >= 4) {
        hh_wr32(a, (uint32_t)s[0] << 24 | (uint32_t)s[1] << 16 | (uint32_t)s[2] << 8 | s[3]);
        a += 4; s += 4; n -= 4;
    }
    while (n) { hh_wr8(a++, *s++); n--; }
}
static inline void hh_xram_get(void *dst, uint32_t a, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    while (n && (a & 3)) { *d++ = hh_rd8(a++); n--; }
    while (n >= 4) {
        uint32_t w = hh_rd32(a);
        d[0] = (uint8_t)(w >> 24); d[1] = (uint8_t)(w >> 16); d[2] = (uint8_t)(w >> 8); d[3] = (uint8_t)w;
        a += 4; d += 4; n -= 4;
    }
    while (n) { *d++ = hh_rd8(a++); n--; }
}
#endif
