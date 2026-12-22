#include "race_world.h"

/* Recovered USA asset unpacker, func_80068390, runtime 0x80067790..0x80068B10
 * (ROM 0x68390..0x69710). It unpacks a track or its pictures from ROM to RAM.
 * The format is the one of the DOS packer DIET: a 17-byte header, then flag
 * bits in little-endian halfwords between the literal and offset bytes.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define page ((const u8 *)0x80110948u)      /* one part of the packed data */
#define PAGE_BYTES 1024
#define HEADER_BYTES 17
#define LAST_BIT 0x80000000u                /* marks the end of the 16 flag bits */

void func_80008E08(u32 rom, u32 target, u32 size);

typedef struct {
    u32 rom;                /* of the next page */
    s32 at;                 /* in this page */
    u32 bits;
    u8 *target;
    s32 written, limit;     /* a limit of 0 or less means none */
} Stream;

static void load_page(Stream *stream) {
    func_80008E08(stream->rom, (u32)page, PAGE_BYTES);
    stream->rom += PAGE_BYTES;
    stream->at = 0;
}

static u32 next_byte(Stream *stream) {
    const u32 value = page[stream->at];
    if (++stream->at == PAGE_BYTES) load_page(stream);
    return value;
}

/* The next flag halfword is read as soon as the last bit of this one is used. */
static s32 next_bit(Stream *stream) {
    const s32 bit = (s32)(stream->bits & 1);
    stream->bits >>= 1;
    if (stream->bits & (LAST_BIT >> 16)) {
        const u32 low = next_byte(stream);
        stream->bits = LAST_BIT | low | next_byte(stream) << 8;
    }
    return bit;
}

static s32 shift_in(s32 value, Stream *stream) {
    return (s32)((u32)value << 1) | next_bit(stream);
}

/* Nonzero when the requested size is complete. */
static s32 put(Stream *stream, u8 value) {
    stream->target[stream->written] = value;
    ++stream->written;
    return stream->limit > 0 && stream->written == stream->limit;
}

static s32 match_length(Stream *stream) {
    s32 length = 2;
    for (s32 i = 0; i < 4; ++i) {
        ++length;                                       /* 3 to 6 */
        if (next_bit(stream)) return length;
    }
    if (next_bit(stream)) return length + 1 + next_bit(stream);     /* 7 or 8 */
    if (next_bit(stream)) return (s32)next_byte(stream) + 17;       /* 17 to 272 */
    length = 0;
    for (s32 i = 0; i < 3; ++i) length = shift_in(length, stream);
    return length + 9;                                  /* 9 to 16 */
}

/* Copies an earlier part of the output. Nonzero at the end of the data. */
static s32 copy_match(Stream *stream) {
    const s32 far = next_bit(stream);
    const u32 low = next_byte(stream);
    s32 high = -1, length = 2;                          /* offsets are negative */
    if (far) {
        high = shift_in(high, stream);
        if (!next_bit(stream)) {
            s32 step = 2;
            for (s32 i = 0; i < 3 && !next_bit(stream); ++i) {
                high = shift_in(high, stream);
                step += step;
            }
            high -= step;
        }
        length = match_length(stream);
    } else if (next_bit(stream)) {
        for (s32 i = 0; i < 3; ++i) high = shift_in(high, stream);
        --high;
    } else if (low == 0xff) {
        return 1;
    }
    const s32 offset = (s16)((u32)high << 8 | low);
    do {
        if (put(stream, stream->target[stream->written + offset])) return 1;
    } while (--length != 0);
    return 0;
}

/* Returns the number of bytes written. */
__attribute__((section(".recomp_patch")))
s32 func_80068390(u32 rom, u32 target, s32 limit) {
    Stream stream = {.rom = rom, .target = (u8 *)target, .limit = limit};
    load_page(&stream);
    if (page[4] == 0x9d && page[5] == 0x89 && page[6] == 'd' && page[7] == 'l') stream.at = HEADER_BYTES;
    stream.bits = LAST_BIT | page[stream.at] | (u32)page[stream.at + 1] << 8;
    stream.at += 2;
    for (;;) {
        if (next_bit(&stream)) {
            const u8 value = page[stream.at++];
            if (put(&stream, value)) break;
            if (stream.at == PAGE_BYTES) load_page(&stream);
        } else if (copy_match(&stream)) {
            break;
        }
    }
    return stream.written;
}
